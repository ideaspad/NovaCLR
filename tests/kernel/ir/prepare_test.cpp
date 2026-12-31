#include "base/kernel.h"
#include "il/verify.h"
#include "metadata/cli_image.h"
#include "prepare/scalar.h"
#include "runtime/scalar_backend.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr;

void check(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

std::vector<std::uint8_t> read_fixture(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = file.tellg();
    check(length > 0 && length <= UINT32_MAX, "invalid fixture length");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(bytes.data()), length);
    check(file.good(), "cannot read fixture");
    return bytes;
}

struct Trace {
    std::uint32_t count = 0;
    bool matches = true;
};

void trace_wrap(void* user, std::uint32_t pc, std::uint32_t il_offset) noexcept {
    auto& trace = *static_cast<Trace*>(user);
    // Wrap has four one-byte CIL operations and no wide slot operands.
    trace.matches = trace.matches && trace.count == pc && trace.count == il_offset;
    ++trace.count;
}

void large_frame() {
    // ECMA-335 III: ldloc.s 128, ret. The extra evaluation slot puts
    // this verified frame above the small-frame storage threshold.
    constexpr std::uint8_t body[] = {0x11, 128, 0x2a};
    const auto checked = il::verify({{body, sizeof(body)}, 0, 129, 1, true});
    const runtime::ScalarProgram program{0x06000001, 0, interp::encode(checked)};
    check(runtime::invoke_scalar(program, nullptr, 0, 2) == 0, "large frame initialization");
}

void run(const char* path) {
    // docs/examples/kernel/KernelCases.cs compiled by reference.ps1.
    auto bytes = read_fixture(path);
    const Bytes input{bytes.data(), static_cast<std::uint32_t>(bytes.size())};
    const metadata::CliImage image(input);
    const auto wrap = image.resolve_i32("Nova.Tests.KernelCases", "Wrap", "i32(i32)");
    const auto first = image.scalar_body(wrap).file_offset;
    check(bytes.at(first) == 0x02, "unexpected fixture, expected ldarg.0");
    bytes.at(first) = 0x58; // add on an empty stack, only in the second image
    const metadata::CliImage invalid(input);

    runtime::ScalarMetrics metrics;
    const auto program = runtime::prepare_scalar(image, wrap, &metrics);
    check(program.token == wrap && program.argument_count == 1, "bad entry identity");
    check(metrics.preparations == 1 && metrics.invocations == 0 && metrics.blocks == 1,
          "preparation must not execute a frame");
    check(metrics.ir_bytes != 0 && metrics.code_bytes == 32 && metrics.side_table_bytes >= 16,
          "incorrect scalar size report");
    check(runtime::retained_bytes(program) >= metrics.code_bytes + metrics.side_table_bytes,
          "capacity omits a side table");

    const auto checked = prepare::verify_scalar(image, wrap);
    interp::verify_encoding(checked, program.code);
    try {
        (void)runtime::prepare_scalar(invalid, wrap, &metrics);
        check(false, "same token in the damaged image reused checked code");
    } catch (const Failure& failure) {
        check(failure.code == Error::BadImage && failure.token == wrap &&
              failure.il_offset == 0 && failure.steps == 0, "wrong verification fault");
    }
    check(metrics.preparations == 2 && metrics.invocations == 0, "rejection entered code");

    // Unwind has an i32 entry signature but also declares EH clauses. R1
    // must reject it before the verifier attempts scalar-only instruction flow.
    const auto unwind = image.resolve_i32("Nova.Tests.KernelCases", "Unwind", "i32(i32)");
    try {
        (void)runtime::prepare_scalar(image, unwind, &metrics);
        check(false, "entry requiring exception support was published");
    } catch (const Failure& failure) {
        check(failure.code == Error::Unsupported && failure.token == unwind &&
              failure.il_offset == unknown_offset, "wrong eligibility rejection");
    }
    check(metrics.preparations == 3 && metrics.invocations == 0, "unsupported body entered code");

    const std::int32_t arg = INT32_MAX;
    Trace trace;
    metrics.trace = trace_wrap;
    metrics.user = &trace;
    try {
        (void)runtime::invoke_scalar(program, &arg, 1, 3, &metrics);
        check(false, "ret executed after budget was exhausted");
    } catch (const Failure& failure) {
        check(failure.code == Error::LimitExceeded && failure.token == wrap &&
              failure.il_offset == 3 && failure.steps == 3, "wrong stop position");
    }
    check(trace.count == 3 && trace.matches, "trace charged the rejected ret");
    trace = {};
    check(runtime::invoke_scalar(program, &arg, 1, 4, &metrics) == INT32_MIN, "wrap or retry");
    check(trace.count == 4 && trace.matches, "wrong successful trace");
    check(metrics.invocations == 2 && metrics.instructions == 7, "bad cumulative counts");
    check(metrics.verify_ns == 0 && metrics.encode_ns == 0 && metrics.execute_ns == 0,
          "timing must be opt-in");

    try {
        (void)runtime::invoke_scalar(program, &arg, 1, 1);
        check(false, "uninstrumented limit ignored");
    } catch (const Failure& failure) {
        check(failure.token == wrap && failure.steps == 1 && failure.il_offset == 1,
              "uninstrumented failure lost its location");
    }
    metrics.measure_time = true;
    metrics.trace = nullptr;
    const auto clamp = image.resolve_i32("Nova.Tests.KernelCases", "Clamp", "i32(i32)");
    const auto branch = runtime::prepare_scalar(image, clamp, &metrics);
    check(metrics.blocks > 1 && runtime::invoke_scalar(branch, &arg, 1, 20, &metrics) == 10,
          "timed preparation or branch");

    // Cold/unreachable structural error after ret must still fail scalar verification.
    auto cold_bytes = read_fixture(path);
    const auto clamp_body = image.scalar_body(clamp);
    check(clamp_body.il.size >= 6, "Clamp too small for cold error check");
    auto* cil = cold_bytes.data() + clamp_body.file_offset;
    std::fill_n(cil, clamp_body.il.size, std::uint8_t{0});
    cil[0] = 0x16; // ldc.i4.0
    cil[1] = 0x2a; // ret
    cil[2] = 0xfe;
    cil[3] = 0x19; // no.nullcheck prefix in unreachable tail
    cil[4] = 0x04;
    cil[5] = 0x94; // ldelem.i4 (valid ECMA target, outside .NET 10 profile)
    const metadata::CliImage cold_image({cold_bytes.data(), static_cast<std::uint32_t>(cold_bytes.size())});
    try {
        (void)prepare::verify_scalar(cold_image, clamp);
        check(false, "unreachable invalid prefix passed scalar verification");
    } catch (const Failure& failure) {
        check(failure.code == Error::Unsupported && failure.token == clamp &&
              failure.il_offset == 2 && failure.steps == 0,
              "wrong cold unreachable prefix diagnostic");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected path to KernelCases.dll");
        run(argv[1]);
        large_frame();
        std::puts("scalar preparation OK");
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "unexpected VM failure: %s\n", failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "test failed: %s\n", error.what());
    }
    return 1;
}
