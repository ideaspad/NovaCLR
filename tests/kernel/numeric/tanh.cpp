#include "bcl/net10/managed_services.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <array>
#include <cerrno>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>

#if defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace {

using namespace novaclr;
using bcl::net10::Service;
using std::uint32_t;
using std::uint64_t;

void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

struct File {
    std::vector<std::uint8_t> bytes;
    explicit File(const char* path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const std::streamoff length = file.tellg();
        check(length > 0 && length <= UINT32_MAX, "bad input length");
        bytes.resize(static_cast<std::size_t>(length));
        file.seekg(0);
        check(!!file.read(reinterpret_cast<char*>(bytes.data()), length), "bad input");
    }
    Bytes view() const { return {bytes.data(), static_cast<uint32_t>(bytes.size())}; }
};

struct Prefix {
    std::array<uint32_t, 6> offsets{};
    unsigned count = 0;
    static void trace(void* user, uint32_t, uint32_t il) noexcept {
        auto& prefix = *static_cast<Prefix*>(user);
        if (prefix.count < prefix.offsets.size()) prefix.offsets[prefix.count] = il;
        ++prefix.count;
    }
};

// Replay each budget in a fresh scope. The native service has no independent
// entry, charge, managed body, or exception path on this pinned declaration.
void budget(const types::BindingScope& scope, uint32_t limit) {
    constexpr std::array<uint32_t, 6> expected{0, 9, 14, 23, 28, 30};
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    const auto id = scope.image(0).resolve_i32("Runtime_88451", "TestEntryPoint", "i32()");
    const auto plan = prepare::plan_managed(table, table.entry({0, id}));
    const auto program = runtime::compile_calls(plan, state);
    const auto& code = program.entry().code;
    const auto call = interp::decode(code, interp::pc_for_il(code, 9));
    check(call.op == ir::Op::Managed && code.sites.at(call.y).binding.service ==
          static_cast<uint32_t>(Service::MathTanh), "unconfirmed Tanh site");
    Prefix prefix;
    interp::Execution execution{limit};
    execution.user = &prefix;
    execution.trace = Prefix::trace;
    runtime::CallStatus status;
    try {
        const auto result = runtime::invoke_calls(program, state, nullptr, 0, execution, {}, &status, &services);
        check(limit == expected.size() && result == 100 && !status.faulted, "wrong upstream result");
    } catch (const Failure& f) {
        // An empty invocation is rejected before a frame has an IL location.
        check(limit < expected.size() && f.code == Error::LimitExceeded &&
              f.il_offset == (limit ? expected[limit] : unknown_offset) && f.steps == limit,
              "wrong first refused instruction");
    }
    check(prefix.count == limit && execution.executed == limit && execution.remaining == 0,
          "Tanh ledger mismatch");
    for (unsigned i = 0; i < limit; ++i) check(prefix.offsets[i] == expected[i], "wrong trace prefix");
}

void raw(const types::BindingScope& scope) {
    using namespace bcl::net10;
    const types::Definition target{1, 0x0600062d};
    check(classify_service(scope, target) == Service::MathTanh, "declaration mismatch");
    try {
        classify_service(scope, target, ServiceGrant{Service::ArrayData});
        check(false, "wrong service grant accepted");
    } catch (const Failure& f) {
        check(f.code == Error::Unsupported, "wrong grant error");
    }
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack(1, 2);
    vm::ManagedValues values(stack, heap.heap());
    stack.enter({1, 0x06000001, 2, 0}, nullptr, 0);
    values.push();
    ir::ManagedSite site{};
    site.op = ir::ManagedOp::Call;
    site.binding.service = static_cast<uint32_t>(Service::MathTanh);
    site.binding.value = site.result = {ir::Kind::F64, table.primitive(0x0d)};
    site.count = 1;
    site.binding.parameters = {{ir::Kind::F32, table.primitive(0x0c)}};
    values.set_bits(0, 17);
    try {
        execute_service(site, values, heap, layouts);
        check(false, "bad parameter type accepted");
    } catch (const Failure& f) {
        check(f.code == Error::InternalError && values.load_bits(0) == 17, "invalid service effects");
    }
    site.binding.parameters[0] = site.result;
    std::ifstream inputs("inputs.txt");
    uint64_t bits = 0;
    unsigned count = 0;
    while (inputs >> std::hex >> bits) {
        values.set_bits(0, bits);
#if defined(_M_X64) || defined(__x86_64__)
        const auto saved = _mm_getcsr();
        _mm_setcsr(0xdfc0u);
#endif
        errno = EDOM;
        execute_service(site, values, heap, layouts);
        const int after_errno = errno;
#if defined(_M_X64) || defined(__x86_64__)
        const auto after = _mm_getcsr();
        _mm_setcsr(saved);
        check(after == 0xdfc0u, "changed caller FP state");
#endif
        check(after_errno == EDOM, "changed caller errno");
        std::cout << std::hex << std::setfill('0') << std::setw(16) << bits << ' '
                  << std::setw(16) << values.load_bits(0) << '\n';
        ++count;
    }
    check(inputs.eof() && count == 36, "incomplete raw inputs");
}

}  // namespace

int main() {
    try {
        const metadata::CliImage dll(File("Runtime_88451.dll").view());
        const loader::FrameworkInput core(File("System.Private.CoreLib.dll").view(), "win-x64");
        const loader::FrameworkInput runtime(File("System.Runtime.dll").view(), "win-x64");
        const types::BindingScope scope({&dll, &core.image(), &runtime.image()}, {&core, &runtime});
        raw(scope);
        for (uint32_t limit = 0; limit <= 6; ++limit) budget(scope, limit);
    } catch (const Failure& f) {
        std::cerr << f.reason << " IL " << f.il_offset << '\n';
        return 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
