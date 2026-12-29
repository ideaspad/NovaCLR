// The same public handles are reused across partial, complete and ambiguous loads.
#include "host/context.h"
#include "host/invoke.h"
#include "novaclr.h"
#include "vm/managed_calls.h"
#include "vm/registry.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {
using namespace novaclr;

void check(bool condition, int line) {
    if (condition) return;
    char diagnostic[1024]{};
    uint32_t bytes = sizeof(diagnostic);
    novaclr_diagnostic(diagnostic, bytes, &bytes);
    std::fprintf(stderr, "failed line %d: %s\n", line, diagnostic);
    std::exit(1);
}
#define CHECK(condition) check((condition), __LINE__)

std::vector<uint8_t> read_file(const char* path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), {}};
}

uint64_t load(uint64_t context, const std::vector<uint8_t>& bytes) {
    uint64_t handle = 0;
    CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    CHECK(!novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &handle) && handle);
    return handle;
}

std::string diagnostic() {
    char message[1024]{};
    uint32_t size = sizeof(message);
    CHECK(!novaclr_diagnostic(message, size, &size));
    return message;
}

struct Observer {
    std::array<const metadata::Method*, 5> frames{};
    unsigned calls = 0;

    static void enter(void* data, const metadata::Method& method, uint32_t depth) noexcept {
        auto& observer = *static_cast<Observer*>(data);
        CHECK(depth && depth <= observer.frames.size());
        observer.frames.at(depth - 1) = &method;
    }

    static void call(void* data, const metadata::Method&, const ir::Instruction& ins,
                     const metadata::Method&) noexcept {
        auto& observer = *static_cast<Observer*>(data);
        ++observer.calls;
        CHECK(ins.op == ir::Op::Call);
        CHECK((ins.immediate >> 24) == (observer.calls == 4 ? 6u : 10u));
    }
};

constexpr int32_t sentinel = 0x13579bdf;

void check_missing(uint64_t context, uint64_t method) {
    const int32_t arg = -7;
    int32_t value = sentinel;
    CHECK(novaclr_invoke_i32(context, method, &arg, 1, &value) == 5 && value == sentinel);
    CHECK(!host::cached_program(method));
}

void check_identity(const char* caller, const char* facade, const char* core) {
    uint64_t context = 0, method = 0;
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &context));
    const auto assembly = load(context, read_file(caller));
    CHECK(!novaclr_resolve(context, assembly, "Entry", "Absolute", "i32(i32)", &method));
    load(context, read_file(core));
    check_missing(context, method);

    // Change only the CoreLib AssemblyRef version in a private copy of the
    // facade. The real CoreLib is present and its simple name still matches.
    auto bytes = read_file(facade);
    const metadata::PeView pe(bytes);
    const metadata::Tables tables(pe);
    unsigned changed = 0;
    for (uint32_t rid = 1; rid <= tables.count(35); ++rid) {
        if (tables.string(tables.get(35, rid, 6)) != "System.Private.CoreLib") continue;
        CHECK(tables.get(35, rid, 0) == 10);
        bytes.at(tables.offset(35, rid, 0)) = 9;
        ++changed;
    }
    CHECK(changed == 1);
    load(context, bytes);
    check_missing(context, method);
    CHECK(!novaclr_destroy(context));
}

// Test the plan builder after metadata parsing. Pad a private copy of the
// local IL without changing the referenced libraries or the call signature.
// Branch past a dense, valid switch table so its bytes count against the
// program budget without first exhausting the independent verifier work limit.
void check_program_bytes(uint64_t context, uint64_t method, bool typed) {
    const metadata::Image* caller = nullptr;
    const metadata::Method* entry = nullptr;
    vm::Registry* registry = nullptr;
    CHECK(!host::find_method(context, method, caller, entry));
    CHECK(!host::get_registry(context, registry));
    vm::typed::ModuleIndex original;
    const auto plan = original.compile(*caller, *entry, registry->loaded_images());
    CHECK(plan.methods.size() == 1 && plan.linked_calls.size() == (typed ? 1u : 0u));
    CHECK(plan.external.size() == (typed ? 0u : 1u));
    size_t external = 0;
    if (typed) {
        external = plan.linked_calls.begin()->second->bytes();
    } else {
        for (const auto& fn : plan.external.begin()->second->program().functions) {
            external += fn.method->il_size;
        }
    }
    const auto& code = plan.methods.at(plan.entry).code;
    CHECK(code.size() == 3 && code[1].op == 0x28 && !entry->has_sections && entry->max_stack);
    constexpr size_t limit = 1024 * 1024;
    CHECK(external > 1 && entry->il_size + external + 11 < limit);
    for (size_t excess : {0u, 1u}) {
        metadata::Image copy = *caller;
        auto& body = copy.methods.at((entry->token & 0xffffffu) - 1);
        const auto padding = limit + excess - external - body.il_size;
        body.il_offset = copy.bytes.size();
        body.il_size += padding;
        copy.bytes.resize(body.il_offset + padding, 0);
        auto* prefix = copy.bytes.data() + body.il_offset;
        prefix[0] = 0x38; // br to the original first instruction
        prefix[5] = 0x16; // ldc.i4.0
        prefix[6] = 0x45; // switch with zero displacements
        const auto count = (padding - 11) / 4;
        for (unsigned i = 0; i < 4; ++i) {
            prefix[1 + i] = static_cast<uint8_t>((padding - 5) >> (8 * i));
            prefix[7 + i] = static_cast<uint8_t>(count >> (8 * i));
        }
        const auto start = caller->bytes.begin() + entry->il_offset;
        copy.bytes.insert(copy.bytes.end(), start, start + entry->il_size);
        auto images = registry->loaded_images();
        for (auto& image : images) {
            if (image == caller) image = &copy;
        }
        vm::typed::ModuleIndex index;
        try {
            const auto padded = index.compile(copy, body, images);
            if (excess) std::fprintf(stderr, "accepted oversized program, linked=%d\n", typed);
            CHECK(!excess && padded.methods.size() == 1);
        } catch (const ir::Error& error) {
            CHECK(excess && error.status == 7 && error.token == entry->token);
            CHECK(error.il_offset == padding + code[1].il);
            CHECK(std::string(error.reason) == "external IL limit");
        }
    }
}

void check_linked_plan(uint64_t context, uint64_t method) {
    const metadata::Image* image = nullptr;
    const metadata::Method* entry = nullptr;
    vm::Registry* registry = nullptr;
    CHECK(!host::find_method(context, method, image, entry));
    CHECK(!host::get_registry(context, registry));
    vm::typed::ModuleIndex index;
    auto plan = index.compile(*image, *entry, registry->loaded_images());
    const auto& fn = plan.methods.at(plan.entry);
    CHECK(fn.code.size() == 3 && fn.code[1].op == 0x28);
    const auto member = fn.code[1].operand;
    CHECK(plan.external.empty() && plan.linked_calls.size() == 1);
    CHECK(plan.linked_calls.count(member) && plan.linked_calls.at(member));
    CHECK(plan.calls.at(member).builtin == vm::typed::Builtin::None);
    const auto& root = plan.linked_calls.at(member)->root();
    CHECK(root.module && root.module->image.assembly_name == "System.Private.CoreLib");
    CHECK(root.function.method && root.function.method->type == "System.Math");
    CHECK(root.function.method->name == "Abs" && root.function.method->token == 0x06000632);
    CHECK(root.edges.count(0x0c) && root.edges.at(0x0c).kind == vm::typed::LinkedKind::Call);
    const auto* helper = root.edges.at(0x0c).target;
    CHECK(helper && helper->module == root.module && helper->function.method);
    CHECK(helper->function.method->name == "ThrowNegateTwosCompOverflow");

    const vm::typed::Module module(*image);
    const auto reject = [&](const vm::typed::Plan& altered) {
        try {
            vm::typed::verify(module, altered, fn);
        } catch (const ir::Error& error) {
            CHECK(error.status == 3 && error.token == entry->token && error.il_offset == fn.code[1].il);
            return;
        }
        CHECK(false);
    };
    auto altered = plan;
    altered.linked_calls.at(member).reset();
    reject(altered);
    altered = plan;
    altered.calls.at(member).builtin = vm::typed::Builtin::Integer;
    reject(altered);

    // The exact same images in another index must not validate a borrowed graph.
    vm::typed::ModuleIndex other;
    plan.dependencies = other.managed(registry->loaded_images());
    reject(plan);
}

void check_absolute(uint64_t context, uint64_t method) {
    check_linked_plan(context, method);
    // Three instructions in Entry.Absolute and eleven in Math.Abs(-7).
    const auto invoke = [&](uint32_t depth, uint64_t budget, int32_t status) {
        const int32_t arg = -7;
        int32_t value = sentinel;
        interp::Options options;
        options.max_depth = depth;
        options.budget = budget;
        CHECK(host::invoke(context, method, &arg, 1, &value, options) == status);
        CHECK(value == (status ? sentinel : 7));
        CHECK(!host::cached_program(method));
    };
    invoke(1, 14, 7);
    invoke(2, 13, 7);
    invoke(2, 14, 0);
    const int32_t args[]{-7, INT32_MIN};
    int32_t result[]{sentinel, sentinel};
    CHECK(novaclr_invoke_i32(context, method, args + 1, 1, result) == 6 && result[0] == sentinel);
    CHECK(novaclr_invoke_i32_batch(context, method, args, 1, 2, result) == 6);
    CHECK(result[0] == sentinel && result[1] == sentinel);
    const auto message = diagnostic();
    CHECK(message.find("row=1") != std::string::npos);
    CHECK(message.find("System.OverflowException") != std::string::npos);
    CHECK(message.find("System.Private.CoreLib.dll!System.Math.ThrowNegateTwosCompOverflow") != std::string::npos);
    CHECK(message.find("IL_000A") != std::string::npos);
    invoke(2, 14, 0);
}

void check_mixed_limits(uint64_t context, uint64_t caller) {
    // In 10.0.14 each positive Fork uses 11 instructions and the leaf uses 6.
    // With Entry and Middle, x=61 takes 64 live frames and 3+4+61*11+6 steps.
    // Repeating the call reuses depth but must consume the remaining budget.
    struct Case {
        const char* name;
        int32_t arg, expected;
        uint32_t depth, budget;
        const char* depth_method;
        const char* depth_il;
        const char* return_il;
    };
    constexpr Case cases[]{
        {"Depth", 61, 66, 64, 684, "Tail.dll!Third.Calc.Fork", "IL_0007", "IL_0006"},
        {"DepthTwice", 61, 132, 64, 1368, "Tail.dll!Third.Calc.Fork", "IL_0007", "IL_000D"},
        // Local enters a second caller frame before crossing to scalar and wide methods.
        {"Local", -7, 88, 6, 83, "System.Private.CoreLib.dll!System.Int32.Sign", "IL_0001", "IL_000D"},
        // The filter calls both backends while the throwing frames are still live.
        {"Filter", INT32_MIN, 3, 9, 92, "System.Private.CoreLib.dll!System.Int32.Sign", "IL_0001", "IL_003B"},
        {"ForeignEh", INT32_MIN, 13, 6, 46,
         "System.Private.CoreLib.dll!System.Math.ThrowNegateTwosCompOverflow", "IL_0000", "IL_000D"},
    };
    for (const auto& row : cases) {
        uint64_t method = 0;
        CHECK(!novaclr_resolve(context, caller, "Entry", row.name, "i32(i32)", &method));
        const auto invoke = [&](int32_t arg, uint32_t depth, uint32_t budget, int32_t status) {
            int32_t value = sentinel;
            interp::Options options;
            options.max_depth = depth;
            options.budget = budget;
            CHECK(host::invoke(context, method, &arg, 1, &value, options) == status);
            CHECK(value == (status ? sentinel : row.expected));
        };
        const auto depth_failure = [&](int32_t arg, uint32_t depth) {
            invoke(arg, depth, row.budget + 100, 7);
            const auto message = diagnostic();
            CHECK(message.find(row.depth_method) != std::string::npos);
            CHECK(message.find(row.depth_il) != std::string::npos);
        };
        depth_failure(row.arg, row.depth - 1);
        if (row.depth == 64) depth_failure(row.arg + 1, 64); // 65 frames with ample fuel.
        invoke(row.arg, row.depth, row.budget - 1, 7);
        const auto message = diagnostic();
        CHECK(message.find(std::string("Client.dll!Entry.") + row.name + "]") != std::string::npos);
        CHECK(message.find(row.return_il) != std::string::npos);
        invoke(row.arg, row.depth, row.budget, 0);
    }
}
}

int main(int argc, char** argv) {
    if (argc != 6) return 2;
    check_identity(argv[1], argv[4], argv[5]);
    uint64_t context = 0;
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &context));
    const auto caller = load(context, read_file(argv[1]));
    const auto resolve = [&](const char* name) {
        uint64_t method = 0;
        CHECK(!novaclr_resolve(context, caller, "Entry", name, "i32(i32)", &method));
        return method;
    };
    const auto chain = resolve("Chain");
    const auto typed = resolve("TypedChain");
    const auto loop = resolve("Loop");
    const auto absolute = resolve("Absolute");
    const auto fallback = resolve("WithFallback");
    const auto increment = resolve("Increment");
    const auto read = resolve("Read");
    const auto invoke = [&](uint64_t method, uint32_t depth, uint64_t budget,
                            int32_t status, Observer* observer = nullptr) {
        const int32_t input = 3;
        int32_t value = sentinel;
        interp::Options options;
        options.max_depth = depth;
        options.budget = budget;
        if (observer) {
            options.user = observer;
            options.on_enter = Observer::enter;
            options.on_call = Observer::call;
        }
        const auto actual = host::invoke(context, method, &input, 1, &value, options);
        if (actual != status) {
            std::fprintf(stderr, "depth=%u budget=%llu got %d expected %d\n", depth,
                         static_cast<unsigned long long>(budget), actual, status);
        }
        CHECK(actual == status);
        CHECK(value == (status ? sentinel : method == loop ? 3 : 8));
    };
    const int32_t arg = -7;
    int32_t value = sentinel;
    // Int32.PopCount is still a legacy binding. Abs requires the original body.
    CHECK(!novaclr_invoke_i32(context, fallback, &arg, 1, &value) && value == 30);
    CHECK(host::cached_program(fallback) && !host::cached_program(fallback)->linked);
    for (int i = 2; i < 6; ++i) {
        check_missing(context, absolute);
        invoke(chain, 5, 100, 5);
        invoke(typed, 5, 100, 5);
        CHECK(!host::cached_program(chain));
        load(context, read_file(argv[i]));
        CHECK(!host::cached_program(fallback));
        if (i == 4) {
            // A supplied facade with a missing target is not an absent binding.
            check_missing(context, fallback);
        }
    }
    CHECK(!novaclr_invoke_i32(context, fallback, &arg, 1, &value) && value == 30);
    check_absolute(context, absolute);
    check_mixed_limits(context, caller);
    check_program_bytes(context, absolute, true);
    check_program_bytes(context, chain, false);
    value = sentinel;
    CHECK(novaclr_invoke_i32(context, increment, &arg, 1, &value) == 7 && value == sentinel);
    CHECK(!novaclr_invoke_i32(context, read, &arg, 1, &value) && value == 1);
    // Chain=3, Middle.Map=5, Tail.Map=3, Int32.Sign=3, Math.Sign=9.
    // TypedChain creates and reads an array, adding seven instructions.
    for (auto method : {chain, typed}) {
        const auto budget = method == chain ? 23u : 30u;
        invoke(method, 4, budget, 7);
        invoke(method, 5, budget - 1, 7);
        invoke(method, 5, budget, 0);
        invoke(method, 5, 1, 7);
    }
    Observer observer;
    invoke(chain, 5, 23, 0, &observer);
    const auto* program = host::cached_program(chain);
    CHECK(program && program->linked && program->functions.size() == 5);
    CHECK(observer.calls == 4);
    for (size_t i = 0; i < observer.frames.size(); ++i) {
        CHECK(observer.frames[i] == program->functions[i].method);
    }
    CHECK(observer.frames[1]->token == observer.frames[2]->token);
    CHECK(program->functions[1].image != program->functions[2].image);
    CHECK(observer.frames[3]->type == "System.Int32" && observer.frames[4]->type == "System.Math");
    CHECK(observer.frames[4]->name == "Sign");
    invoke(loop, 5, 100, 7);
    invoke(loop, 6, 100, 0);
    CHECK(host::cached_program(loop)->functions.size() == 3);
    const int32_t args[]{3, -1};
    int32_t results[]{sentinel, sentinel};
    CHECK(novaclr_invoke_i32_batch(context, loop, args, 1, 2, results) == 7);
    CHECK(results[0] == sentinel && results[1] == sentinel);
    const auto message = diagnostic();
    CHECK(message.find("row=1") != std::string::npos);
    CHECK(message.find("Tail.dll!Third.Calc.Loop") != std::string::npos);
    load(context, read_file(argv[3])); // Duplicate Tail.dll after warming the entire graph.
    CHECK(!host::cached_program(chain) && !host::cached_program(loop));
    invoke(chain, 5, 23, 5);
    invoke(typed, 5, 30, 5);
    // Cache invalidation must not reset typed statics or replay earlier writes.
    value = sentinel;
    CHECK(novaclr_invoke_i32(context, increment, &arg, 1, &value) == 5 && value == sentinel);
    CHECK(!novaclr_invoke_i32(context, read, &arg, 1, &value) && value == 1);
    load(context, read_file(argv[5]));
    check_missing(context, absolute);
    CHECK(!novaclr_destroy(context));
    std::puts("PASS shared depth 5, exact budgets 23/30, recursive graph, batch rollback, late load and ambiguity");
    std::puts("PASS linked Abs depth 2, budget 14, overflow origin, identity, owner and legacy PopCount fallback");
    std::puts("PASS mixed depths 64/65, budgets 684/1368/83/92/46 and first failure sites");
    std::puts("PASS shared local and external IL at 1048576 bytes, refusal at 1048577 on both graphs");
}
