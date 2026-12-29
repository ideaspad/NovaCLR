#include "novaclr.h"

#include "metadata/image.h"
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"
#include "vm/typed/plan.h"

#include <cstdint>
#include <cstdio>
#include <exception>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace metadata = novaclr::metadata;
namespace typed = novaclr::vm::typed;

void require(bool condition, const char* label) {
    if (!condition) throw std::runtime_error(label);
}

std::vector<std::uint8_t> read_bytes(const char* path) {
    std::ifstream file(path, std::ios::ate | std::ios::binary);
    const auto size = static_cast<std::streamoff>(file.tellg());
    require(size > 0 && size <= 64 * 1024 * 1024, "invalid image size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    require(static_cast<bool>(file.read(reinterpret_cast<char*>(bytes.data()), size)), "short image read");
    return bytes;
}

metadata::Image load_meta(const char* path) {
    const auto bytes = read_bytes(path);
    return metadata::parse_image(bytes.data(), bytes.size());
}

std::uint64_t abi_load(std::uint64_t ctx, const char* path) {
    const auto bytes = read_bytes(path);
    std::uint64_t image = 0;
    require(novaclr_load(ctx, bytes.data(), static_cast<std::uint32_t>(bytes.size()), &image) == 0 && image != 0,
            "novaclr_load failed");
    return image;
}

std::uint64_t abi_resolve(std::uint64_t ctx, std::uint64_t image, const char* name) {
    std::uint64_t method = 0;
    require(novaclr_resolve(ctx, image, "Entry", name, "i32(i32)", &method) == 0 && method != 0, name);
    return method;
}

void abi_check(std::uint64_t ctx, std::uint64_t method, std::int32_t x, std::int32_t expected_status,
               std::int32_t expected_value, const char* label) {
    constexpr std::int32_t sentinel = 0x365421;
    std::int32_t out = sentinel;
    const auto status = novaclr_invoke_i32(ctx, method, &x, 1, &out);
    if (status != expected_status || out != (expected_status ? sentinel : expected_value)) {
        std::fprintf(stderr, "%s: status=%d (expected %d) out=%d (expected %d)\n",
                     label, status, expected_status, out, expected_status ? sentinel : expected_value);
        throw std::runtime_error(label);
    }
}

template<class F>
void expect_verify_reject(F fn, const char* label) {
    try {
        fn();
    } catch (const novaclr::ir::Error& error) {
        if (error.status == 3) return;
        std::fprintf(stderr, "%s: unexpected status=%d reason=%s\n", label, error.status, error.reason);
        throw;
    }
    throw std::runtime_error(std::string("accepted invalid plan: ") + label);
}

void check_abi_lifecycle(char** argv) {
    // argv: [1]=RuntimeServices.dll [2]=System.Runtime.dll [3]=System.Runtime.InteropServices.dll
    //       [4]=System.Private.CoreLib.dll [5]=ReadOnlyCalls.dll [6]=OtherQueries.dll
    const char* app_path = argv[1];
    const char* runtime_path = argv[2];
    const char* interop_path = argv[3];
    const char* core_path = argv[4];
    const char* orig_path = argv[5];
    const char* renamed_path = argv[6];

    std::uint64_t ctx = 0;
    require(novaclr_create(NOVACLR_ABI_V1, &ctx) == 0, "create ctx");
    const auto app = abi_load(ctx, app_path);
    const auto jit_bytes = abi_resolve(ctx, app, "JitRawBytes");
    const auto jit_methods = abi_resolve(ctx, app, "JitRawMethods");
    const auto com_clean = abi_resolve(ctx, app, "ComCleanup");
    const auto com_bool = abi_resolve(ctx, app, "ComBoolean");
    const auto combined = abi_resolve(ctx, app, "Combined");
    const auto jit_consistent = abi_resolve(ctx, app, "JitConsistent");

    // 1. Without any framework assemblies: all three refuse cleanly with status=5 and sentinel intact.
    abi_check(ctx, jit_bytes, 0, 5, 0, "no-fw JitRawBytes");
    abi_check(ctx, jit_methods, 1, 5, 0, "no-fw JitRawMethods");
    abi_check(ctx, com_clean, 42, 5, 0, "no-fw ComCleanup");

    // 2. Load System.Runtime only (missing CoreLib): still refuses with status=5.
    abi_load(ctx, runtime_path);
    abi_check(ctx, jit_bytes, 0, 5, 0, "runtime-only JitRawBytes");
    abi_check(ctx, jit_methods, 1, 5, 0, "runtime-only JitRawMethods");
    abi_check(ctx, com_clean, 42, 5, 0, "runtime-only ComCleanup");

    // 3. Load CoreLib (still missing InteropServices): JitInfo recovers and returns 0, Marshal still refuses!
    abi_load(ctx, core_path);
    for (const std::int32_t x : {0, 1, -1, std::numeric_limits<std::int32_t>::min(),
                                 std::numeric_limits<std::int32_t>::max()}) {
        abi_check(ctx, jit_bytes, x, 0, 0, "partial JitRawBytes");
        abi_check(ctx, jit_methods, x, 0, 0, "partial JitRawMethods");
        abi_check(ctx, jit_consistent, x, 0, x, "partial JitConsistent");
    }
    abi_check(ctx, com_clean, 42, 5, 0, "missing-interop ComCleanup");
    abi_check(ctx, com_bool, 0, 5, 0, "missing-interop ComBoolean");
    abi_check(ctx, combined, -7, 5, 0, "missing-interop Combined");

    // 4. Incremental load of System.Runtime.InteropServices: Marshal recovers in the same context!
    abi_load(ctx, interop_path);
    for (const std::int32_t x : {0, 1, -1, std::numeric_limits<std::int32_t>::min(),
                                 std::numeric_limits<std::int32_t>::max()}) {
        abi_check(ctx, com_clean, x, 0, x, "recovered ComCleanup");
        abi_check(ctx, com_bool, x, 0, 0, "recovered ComBoolean");
        abi_check(ctx, jit_bytes, x, 0, 0, "recovered JitRawBytes");
        abi_check(ctx, jit_methods, x, 0, 0, "recovered JitRawMethods");
    }
    abi_check(ctx, combined, -7, 0, -1, "recovered Combined(-7)");
    abi_check(ctx, combined, 0, 0, 0, "recovered Combined(0)");
    abi_check(ctx, combined, 9, 0, 1, "recovered Combined(9)");

    // 5. Batch execution across both JitInfo and Marshal.
    const std::int32_t inputs[5] = {0, 1, -1, std::numeric_limits<std::int32_t>::min(),
                                    std::numeric_limits<std::int32_t>::max()};
    std::int32_t results[5] = {9, 9, 9, 9, 9};
    require(novaclr_invoke_i32_batch(ctx, jit_bytes, inputs, 1, 5, results) == 0, "batch jit_bytes");
    for (int i = 0; i < 5; ++i) require(results[i] == 0, "batch jit_bytes value");
    require(novaclr_invoke_i32_batch(ctx, com_clean, inputs, 1, 5, results) == 0, "batch com_clean");
    for (int i = 0; i < 5; ++i) require(results[i] == inputs[i], "batch com_clean value");

    // 6. Cross-assembly execution with archived ReadOnlyCalls.dll and OtherQueries.dll in the same context.
    const auto orig = abi_load(ctx, orig_path);
    const auto renamed = abi_load(ctx, renamed_path);
    abi_check(ctx, abi_resolve(ctx, orig, "Bytes"), 17, 0, 17, "archived Bytes");
    abi_check(ctx, abi_resolve(ctx, orig, "Methods"), -19, 0, -19, "archived Methods");
    abi_check(ctx, abi_resolve(ctx, orig, "ComAvailable"), 5, 0, 0, "archived ComAvailable");
    abi_check(ctx, abi_resolve(ctx, orig, "ExitRead"), 0, 0, 0, "archived ExitRead");
    abi_check(ctx, abi_resolve(ctx, renamed, "Volume"), 23, 0, 23, "archived Volume");
    abi_check(ctx, abi_resolve(ctx, renamed, "Count"), -29, 0, -29, "archived Count");
    abi_check(ctx, abi_resolve(ctx, renamed, "Present"), 7, 0, 0, "archived Present");
    abi_check(ctx, abi_resolve(ctx, renamed, "State"), 0, 0, 0, "archived State");

    require(novaclr_destroy(ctx) == 0, "destroy ctx");

    // 7. Stale handle refusal + fresh context isolation with reverse load order.
    std::uint64_t next = 0;
    require(novaclr_create(NOVACLR_ABI_V1, &next) == 0 && next != ctx, "create next ctx");
    abi_load(next, core_path);
    abi_load(next, interop_path);
    abi_load(next, runtime_path);
    const auto fresh = abi_load(next, app_path);
    abi_check(next, jit_bytes, 0, 2, 0, "stale handle refusal");
    abi_check(next, abi_resolve(next, fresh, "JitRawBytes"), 1, 0, 0, "fresh JitRawBytes");
    abi_check(next, abi_resolve(next, fresh, "JitRawMethods"), 0, 0, 0, "fresh JitRawMethods");
    abi_check(next, abi_resolve(next, fresh, "ComBoolean"), 0, 0, 0, "fresh ComBoolean");
    require(novaclr_destroy(next) == 0, "destroy next ctx");
}

void check_verifier_and_executor_mutations(char** argv) {
    const auto app = load_meta(argv[1]);
    const auto runtime = load_meta(argv[2]);
    const auto interop = load_meta(argv[3]);
    const auto core = load_meta(argv[4]);

    typed::ModuleIndex index;
    const auto compile = [&](const char* name) {
        const metadata::Method* method = nullptr;
        require(metadata::resolve_method(app, "Entry", name, "i32(i32)", method) == 0, name);
        return index.compile(app, *method, {&app, &runtime, &interop, &core});
    };

    auto bytes_plan = compile("JitRawBytes");
    auto methods_plan = compile("JitRawMethods");
    auto com_plan = compile("ComBoolean");

    const typed::Module module(app);
    require(bytes_plan.calls.size() == 1 && methods_plan.calls.size() == 1 && com_plan.calls.size() == 1,
            "single service call per probe");
    require(bytes_plan.linked_calls.empty() && methods_plan.linked_calls.empty() && com_plan.linked_calls.empty(),
            "InternalCalls must not enter linked_calls");
    require(bytes_plan.external.empty() && methods_plan.external.empty() && com_plan.external.empty(),
            "InternalCalls must not enter scalar external graphs");

    auto& bytes_call = bytes_plan.calls.begin()->second;
    auto& methods_call = methods_plan.calls.begin()->second;
    auto& com_call = com_plan.calls.begin()->second;
    require(bytes_call.builtin == typed::Builtin::LinkedJitInfo && bytes_call.id == 0x06004D49u,
            "GetCompiledILBytes binding");
    require(methods_call.builtin == typed::Builtin::LinkedJitInfo && methods_call.id == 0x06004D4Au,
            "GetCompiledMethodCount binding");
    require(com_call.builtin == typed::Builtin::LinkedMarshalCleanup && com_call.id == 0x06007AFAu,
            "AreComObjectsAvailableForCleanup binding");

    const auto check_jit = [&](typed::Plan& plan, const std::uint32_t other_id, const char* tag) {
        auto& call = plan.calls.begin()->second;
        const auto saved_call = call;
        const auto saved_deps = plan.dependencies;
        auto& fn = plan.methods.at(plan.entry);
        const auto verify = [&] { typed::verify(module, plan, fn); };
        verify();

        call.builtin = typed::Builtin::LinkedMarshalCleanup;
        expect_verify_reject(verify, (std::string(tag) + " swap builtin to Marshal").c_str());
        call = saved_call;

        call.builtin = typed::Builtin::LinkedExitCode;
        expect_verify_reject(verify, (std::string(tag) + " swap builtin to ExitCode").c_str());
        call = saved_call;

        call.id = other_id; // Swap 06004D49 <-> 06004D4A!
        expect_verify_reject(verify, (std::string(tag) + " swap sibling MethodDef").c_str());
        call = saved_call;

        ++call.id;
        expect_verify_reject(verify, (std::string(tag) + " increment MethodDef").c_str());
        call = saved_call;

        call.signature.result = {typed::Kind::I32};
        expect_verify_reject(verify, (std::string(tag) + " narrow result").c_str());
        call = saved_call;

        call.signature.parameters.clear();
        expect_verify_reject(verify, (std::string(tag) + " drop parameter").c_str());
        call = saved_call;

        call.signature.instance = true;
        expect_verify_reject(verify, (std::string(tag) + " instance flag").c_str());
        call = saved_call;

        call.owner = {typed::Kind::Object};
        expect_verify_reject(verify, (std::string(tag) + " non-empty owner").c_str());
        call = saved_call;

        call.specialization = 1;
        expect_verify_reject(verify, (std::string(tag) + " non-zero specialization").c_str());
        call = saved_call;

        ++call.method;
        expect_verify_reject(verify, (std::string(tag) + " altered member token").c_str());
        call = saved_call;

        plan.dependencies.reset();
        expect_verify_reject(verify, (std::string(tag) + " dropped dependencies").c_str());
        plan.dependencies = saved_deps;

        for (auto& ins : fn.code) {
            if (ins.op == 0x28 && ins.operand == saved_call.method) {
                ins.op = 0x6f;
                expect_verify_reject(verify, (std::string(tag) + " callvirt opcode").c_str());
                ins.op = 0x28;
                break;
            }
        }
        verify();

        // Defense-in-depth: executor rejects a tampered call even if verify is bypassed.
        typed::StaticState state;
        std::int32_t x = 1;
        require(typed::execute(plan, &x, 1, 10000, 64, &state) == 0, tag);
        call.id = other_id;
        expect_verify_reject([&] { typed::execute(plan, &x, 1, 10000, 64, &state); },
                             (std::string(tag) + " execute swapped MethodDef").c_str());
        call = saved_call;
    };

    check_jit(bytes_plan, 0x06004D4Au, "GetCompiledILBytes");
    check_jit(methods_plan, 0x06004D49u, "GetCompiledMethodCount");

    // Mutations on Marshal.AreComObjectsAvailableForCleanup.
    {
        auto& call = com_plan.calls.begin()->second;
        const auto saved_call = call;
        const auto saved_deps = com_plan.dependencies;
        auto& fn = com_plan.methods.at(com_plan.entry);
        const auto verify = [&] { typed::verify(module, com_plan, fn); };
        verify();

        call.builtin = typed::Builtin::LinkedJitInfo;
        expect_verify_reject(verify, "Marshal swap builtin to JitInfo");
        call = saved_call;

        call.builtin = typed::Builtin::LinkedCurrentManagedThreadId;
        expect_verify_reject(verify, "Marshal swap builtin to ThreadId");
        call = saved_call;

        ++call.id;
        expect_verify_reject(verify, "Marshal increment MethodDef");
        call = saved_call;

        call.signature.result = {typed::Kind::I64};
        expect_verify_reject(verify, "Marshal widen result");
        call = saved_call;

        call.signature.parameters.push_back({typed::Kind::I32});
        expect_verify_reject(verify, "Marshal extra parameter");
        call = saved_call;

        call.signature.instance = true;
        expect_verify_reject(verify, "Marshal instance flag");
        call = saved_call;

        com_plan.dependencies.reset();
        expect_verify_reject(verify, "Marshal dropped dependencies");
        com_plan.dependencies = saved_deps;

        for (auto& ins : fn.code) {
            if (ins.op == 0x28 && ins.operand == saved_call.method) {
                ins.op = 0x6f;
                expect_verify_reject(verify, "Marshal callvirt opcode");
                ins.op = 0x28;
                break;
            }
        }
        verify();

        typed::StaticState state;
        std::int32_t x = 0;
        require(typed::execute(com_plan, &x, 1, 10000, 64, &state) == 0, "Marshal execute");
        ++call.id;
        expect_verify_reject([&] { typed::execute(com_plan, &x, 1, 10000, 64, &state); },
                             "Marshal execute altered MethodDef");
        call = saved_call;
    }

    // Verify instruction budget is still enforced.
    {
        typed::StaticState state;
        std::int32_t x = 0;
        try {
            typed::execute(bytes_plan, &x, 1, 1, 64, &state);
            throw std::runtime_error("skipped instruction budget");
        } catch (const novaclr::ir::Error& error) {
            require(error.status == 7, "expected status=7 on instruction budget");
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 7) {
        std::fprintf(stderr, "usage: icall_services_context RuntimeServices.dll System.Runtime.dll "
                             "System.Runtime.InteropServices.dll System.Private.CoreLib.dll "
                             "ReadOnlyCalls.dll OtherQueries.dll\n");
        return 2;
    }
    try {
        check_abi_lifecycle(argv);
        check_verifier_and_executor_mutations(argv);
        std::puts("PASS JitInfo/Marshal ABI lifecycle, partial-load recovery, cross-image sharing, "
                  "35 verifier/executor tamper refusals and budget checks");
        return 0;
    } catch (const novaclr::ir::Error& error) {
        std::fprintf(stderr, "status=%d token=%08X IL_%04X %s\n",
                     error.status, error.token, error.il_offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
