#include "bcl/net10/stack_span.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#if !defined(_WIN32) || !defined(_M_X64) || defined(_M_ARM64EC)
#error TEST-051 requires a Windows x64 candidate
#endif

namespace {
using namespace novaclr;
using Index = std::uint32_t;

void require(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

struct Input {
    std::vector<std::uint8_t> data;

    explicit Input(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const std::streamoff size = file.tellg();
        require(size > 0 && size <= UINT32_MAX, "invalid image size");
        data.resize(static_cast<std::size_t>(size));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(data.data()), size);
        require(file.good(), "image read failed");
    }

    Bytes bytes() const { return {data.data(), static_cast<Index>(data.size())}; }
};

// Reconstruct the grant from the original IL and the published sites.
// A change in provenance invalidates this proof before execution.
void validate_proof(const types::InstantiationTable& table, types::MethodId entry,
                    const ir::CheckedMethod& original) {
    auto checked = original;
    ir::ManagedSite* allocation = nullptr;
    ir::ManagedSite* constructor = nullptr;
    ir::ManagedSite* getter = nullptr;
    for (auto& site : checked.sites) {
        if (site.op == ir::ManagedOp::LocalAlloc) allocation = &site;
        if (site.op == ir::ManagedOp::NewObject) constructor = &site;
        if (site.op == ir::ManagedOp::Call && site.count == 1) getter = &site;
    }
    require(allocation && constructor && getter, "incomplete window test");
    const auto valid = [&]() {
        return bcl::net10::valid_stack_window(table, entry, checked, *allocation);
    };
    require(valid(), "original window rejected");
    checked.init_locals = !checked.init_locals;
    require(!valid(), "initialization mismatch accepted");
    checked.init_locals = !checked.init_locals;
    allocation->result.readonly_byref = true;
    require(!valid(), "readonly allocation accepted");
    allocation->result.readonly_byref = false;
    ++allocation->il_offset;
    require(!valid(), "displaced allocation accepted");
    --allocation->il_offset;
    constructor->binding.constructor = false;
    require(!valid(), "non-constructor accepted");
    constructor->binding.constructor = true;
    getter->binding.host_callback = true;
    require(!valid(), "host callback accepted");
    getter->binding.host_callback = false;
    getter->binding.transfer = ir::CallTransfer::Tail;
    require(!valid(), "frame replacing query accepted");
    getter->binding.transfer = ir::CallTransfer::Normal;
    require(valid(), "restored window rejected");
    for (auto& site : checked.sites) {
        if (site.op != ir::ManagedOp::Call || site.count != 2) continue;
        require(site.input_facts.size() == 2, "missing index facts");
        ++site.input_facts[0].bits;
        require(!valid(), "stale length fact accepted");
        --site.input_facts[0].bits;
        ++site.input_facts[1].bits;
        require(!valid(), "stale element bound accepted");
        --site.input_facts[1].bits;
        site.result.readonly_byref = true;
        require(!valid(), "mismatched view permission accepted");
        site.result.readonly_byref = false;
        require(valid(), "restored indexed window rejected");
    }
}

void validate_transfer(const types::InstantiationTable& table, types::MethodId entry,
                       const ir::CheckedMethod& original) {
    auto checked = original;
    ir::ManagedSite* allocation = nullptr;
    ir::ManagedSite* call = nullptr;
    for (auto& site : checked.sites) {
        if (site.op == ir::ManagedOp::LocalAlloc) allocation = &site;
        if (site.op == ir::ManagedOp::Call && !site.binding.parameters.empty() &&
            site.binding.parameters.back().kind == ir::Kind::Value) call = &site;
    }
    require(allocation && call && !call->input_facts.empty(), "missing transfer");
    const auto valid = [&] {
        return bcl::net10::valid_stack_window(table, entry, checked, *allocation);
    };
    require(valid(), "original transfer rejected");
    ++call->input_facts.back().bits;
    require(!valid(), "stale transfer length accepted");
    --call->input_facts.back().bits;
    const auto span = call->binding.parameters.back().type;
    call->binding.parameters.back().type = 0;
    require(!valid(), "untyped descriptor accepted");
    call->binding.parameters.back().type = span;
    const auto target = call->binding.symbol;
    call->binding.symbol = entry;
    require(!valid(), "wrong callee accepted");
    call->binding.symbol = target;
    call->binding.transfer = ir::CallTransfer::Tail;
    require(!valid(), "invalid caller lifetime accepted");
    call->binding.transfer = ir::CallTransfer::Normal;
    call->binding.host_callback = true;
    require(!valid(), "host transfer accepted");
    call->binding.host_callback = false;
    require(valid(), "restored transfer rejected");
}

void run(const types::BindingScope& scope, const char* name, Index limit, int expected,
         Index peak, Index allocations, bool exception = false, std::int32_t input = 7) {
    const auto token = scope.image(0).resolve_i32("MemoryProbes.FrameWindows", name, "i32(i32)");
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    runtime::CallLimits limits;
    limits.max_localloc_bytes = limit;
    runtime::CallStatus status;
    interp::Execution execution{10000};
    const auto entry = table.entry({0, token});
    try {
        const auto plan = prepare::plan_managed(table, entry);
        const bool transferred = std::string(name) == "ViaCall" || std::string(name) == "ReadThenWrite" ||
                                 std::string(name) == "AlternateUser";
        if (transferred || std::string(name) == "MetadataOnly" || std::string(name) == "Content") {
            const auto item = std::find_if(plan.methods.begin(), plan.methods.end(),
                                           [entry](const auto& method) { return method.id == entry; });
            require(item != plan.methods.end(), "entry method missing");
            if (transferred) validate_transfer(table, entry, item->checked);
            else validate_proof(table, entry, item->checked);
        }
        const auto program = runtime::compile_calls(plan, statics);
        const auto actual = runtime::invoke_calls(program, statics, &input, 1, execution, limits, &status, &services);
        require(expected >= 0 && actual == expected && !status.faulted, "unexpected success or value");
        require(status.stress_collections > 0 && status.handlers == (exception ? 1u : 0u),
                "collection/handler evidence mismatch");
    } catch (const Failure& failure) {
        std::printf("%s limit=%u token=%08X IL=%04X steps=%llu %s\n", name, limit,
                    failure.token, failure.il_offset, static_cast<unsigned long long>(failure.steps),
                    failure.reason);
        if (expected == -2) {
            require(failure.code == Error::Unsupported && !execution.executed &&
                    failure.token == token, "unsupported window did not fail preflight");
            return;
        }
        if (expected != -1) throw;
        require(failure.code == Error::LimitExceeded && failure.steps == execution.executed &&
                failure.steps && failure.image_index == 0, "wrong local allocation limit outcome");
        const auto bytes = scope.image(0).body(failure.token).il;
        require(bytes.size > 1 && failure.il_offset < bytes.size - 1 &&
                bytes.data[failure.il_offset] == 0xfe && bytes.data[failure.il_offset + 1] == 0x0f,
                "budget rejected at another instruction");
    }
    std::printf("%s limit=%u peak=%u allocations=%llu\n", name, limit, status.peak_localloc_bytes,
                static_cast<unsigned long long>(status.local_allocations));
    require(status.peak_localloc_bytes == peak && status.local_allocations == allocations,
            "live frame accounting mismatch");
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        require(argc == 3, "expected frame windows and framework paths");
        const std::filesystem::path framework(argv[2]);
        const loader::FrameworkInput core(Input(framework / L"System.Private.CoreLib.dll").bytes(), "win-x64");
        const loader::FrameworkInput runtime(Input(framework / L"System.Runtime.dll").bytes(), "win-x64");
        const metadata::CliImage image(Input{argv[1]}.bytes());
        const types::BindingScope scope({&image, &core.image(), &runtime.image()}, {&core, &runtime});
        run(scope, "Letters", 26, 20, 26, 1);
        run(scope, "Letters", 25, -1, 0, 0);
        run(scope, "Bytes", 37, 31, 37, 2);
        run(scope, "Bytes", 36, -1, 11, 1);
        run(scope, "Twice", 26, 40, 26, 2);
        run(scope, "Recover", 26, 20, 26, 2, true);
        run(scope, "Variable", 1000, -2, 0, 0);
        run(scope, "MetadataOnly", 9, 16, 9, 1);
        run(scope, "MetadataOnly", 8, -1, 0, 0);
        run(scope, "Branched", 0, 1, 0, 0, false, -1);
        run(scope, "Branched", 12, 12, 12, 1, false, 2);
        run(scope, "Branched", 12, 13, 12, 1);
        run(scope, "Either", 15, 15, 15, 1);
        run(scope, "Either", 15, 15, 15, 1, false, 0);
        run(scope, "Content", 9, 16, 9, 1);
        run(scope, "Character", 26, 20, 26, 1);
        run(scope, "Character", 26, 79, 26, 1, false, 0x10042);
        run(scope, "BothWays", 16, 25, 16, 1);
        run(scope, "BothWays", 16, 10, 16, 1, false, 0);
        run(scope, "OneWay", 16, -2, 0, 0);
        run(scope, "Separate", 9, 49, 9, 1);
        run(scope, "Separate", 9, 44, 9, 1, false, 258);
        run(scope, "OtherIndex", 18, -2, 0, 0);
        run(scope, "InitialValue", 9, 7, 9, 1);
        run(scope, "ViaCall", 12, 47, 12, 1);
        run(scope, "ViaCall", 12, 12, 12, 1, false, 2);
        run(scope, "ReadThenWrite", 12, 16, 12, 1);
        run(scope, "ReadThenWrite", 12, 18, 12, 1, false, 265);
        run(scope, "MissingPrior", 12, -2, 0, 0);
        run(scope, "NotEveryExit", 12, -2, 0, 0);
        run(scope, "UnknownRelay", 12, -2, 0, 0);
        run(scope, "NormalOnly", 16, 7, 16, 1);
        run(scope, "NormalOnly", 16, 41, 16, 1, true, -1);
        run(scope, "AlternateUser", 9, 9, 9, 1);
        run(scope, "AlternateUser", 9, 0, 9, 1, false, 0);
        run(scope, "JoinCall", 12, 7, 12, 1);
        run(scope, "JoinCall", 12, 31, 12, 1, false, 1);
        run(scope, "MissedCall", 12, -2, 0, 0);
        run(scope, "Reassigned", 12, -2, 0, 0);
        return 0;
    } catch (const Failure& f) {
        std::fprintf(stderr, "failure %s at %08X IL %x\n", f.reason, f.token, f.il_offset);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "failure %s\n", e.what());
    }
    return 2;
}
