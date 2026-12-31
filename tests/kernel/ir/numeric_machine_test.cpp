#include "interp/slot_code.h"
#include "interp/slot_machine.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {

using namespace novaclr;
using ir::Kind;
using ir::Numeric;
using ir::Op;
using interp::NumericFault;
using std::uint32_t;
using std::uint64_t;

void require(bool condition, const char* label) {
    if (!condition) {
        std::fprintf(stderr, "numeric failure: %s\n", label);
        std::exit(1);
    }
}

void expect(Numeric op, Kind source, uint64_t left, uint64_t right, uint64_t result,
            NumericFault fault = NumericFault::None) {
    const auto actual = interp::numeric(op, source, left, right);
    if (actual.bits != result || actual.fault != fault) {
        std::fprintf(stderr, "op %u source %u\n", static_cast<unsigned>(op), static_cast<unsigned>(source));
        require(false, "numeric result or fault");
    }
}

void integer_cases() {
    for (const auto source : {Kind::I32, Kind::I64, Kind::NativeInt}) {
        const uint64_t max =
            (source == Kind::I32 || (source == Kind::NativeInt && sizeof(std::uintptr_t) == 4))
                ? UINT32_MAX
                : UINT64_MAX;
        const uint64_t min = (max >> 1) + 1;
        expect(Numeric::Div, source, max - 6, 3, max - 1);
        expect(Numeric::Div, source, 7, max - 2, max - 1);
        expect(Numeric::Div, source, min, 1, min);
        expect(Numeric::Div, source, min, min, 1);
        expect(Numeric::Rem, source, max - 6, 3, max);
        expect(Numeric::Rem, source, 7, max - 2, 1);
        expect(Numeric::Rem, source, min, 1, 0);
        expect(Numeric::DivUn, source, max, min, 1);
        expect(Numeric::RemUn, source, max, min, min - 1);
        for (const auto op : {Numeric::Div, Numeric::Rem, Numeric::DivUn, Numeric::RemUn}) {
            expect(op, source, min, 0, 0, NumericFault::DivideByZero);
            expect(op, source, 0, 0, 0, NumericFault::DivideByZero);
        }
        for (const auto op : {Numeric::Div, Numeric::Rem}) {
            expect(op, source, min, max, 0, NumericFault::Overflow);
        }
        expect(Numeric::AddOvfUn, source, min, min - 1, max);
        expect(Numeric::AddOvfUn, source, max, 1, 0, NumericFault::Overflow);
        expect(Numeric::SubOvfUn, source, min, min, 0);
        expect(Numeric::SubOvfUn, source, min - 1, min, 0, NumericFault::Overflow);
        expect(Numeric::MulOvfUn, source, 0, max, 0);
        expect(Numeric::MulOvfUn, source, min - 1, 2, max - 1);
        expect(Numeric::MulOvfUn, source, 2, min, 0, NumericFault::Overflow);
    }
    // ECMA-335 III.1.5: mul.ovf.un(NativeInt, I32) zero-extends the 32-bit operand.
    expect(Numeric::MulOvfUnNativeI32, Kind::NativeInt, 0, UINT64_MAX, 0);
    expect(Numeric::MulOvfUnNativeI32, Kind::NativeInt, 1, UINT32_MAX, UINT32_MAX);
    expect(Numeric::MulOvfUnNativeI32, Kind::NativeInt, 1, UINT64_C(0xdeadbeef00000004), 4);
    expect(Numeric::MulOvfUnNativeI32, Kind::NativeInt, 2, UINT32_MAX,
           sizeof(std::uintptr_t) == 8 ? UINT64_C(0x1fffffffe) : 0,
           sizeof(std::uintptr_t) == 8 ? NumericFault::None : NumericFault::Overflow);
    expect(Numeric::MulOvfUnNativeI32, Kind::NativeInt, 1, 0x80000000u, 0x80000000u);
    if constexpr (sizeof(std::uintptr_t) == 8) {
        expect(Numeric::MulOvfUnNativeI32, Kind::NativeInt, UINT64_C(0x100000001), UINT32_MAX, UINT64_MAX);
        expect(Numeric::MulOvfUnNativeI32, Kind::NativeInt, UINT64_C(0x100000002), UINT32_MAX, 0,
               NumericFault::Overflow);
        expect(Numeric::MulOvfUnNativeI32, Kind::NativeInt, UINT64_C(0x8000000000000000), 2, 0,
               NumericFault::Overflow);
    }
    for (const auto bad_source : {Kind::I32, Kind::I64, Kind::F32, Kind::F64}) {
        bool rejected = false;
        try {
            (void)interp::numeric(Numeric::MulOvfUnNativeI32, bad_source, 1, 2);
        } catch (const Failure& f) {
            rejected = f.code == Error::InternalError;
        }
        require(rejected, "MulOvfUnNativeI32 must reject non-NativeInt source");
    }
}

void conversions() {
    struct Target {
        Numeric signed_input, unsigned_input;
        uint64_t maximum;
        bool sign;
    };
    constexpr Target cases[] = {
        {Numeric::ConvOvfI1, Numeric::ConvOvfI1Un, INT8_MAX, true},
        {Numeric::ConvOvfU1, Numeric::ConvOvfU1Un, UINT8_MAX, false},
        {Numeric::ConvOvfI2, Numeric::ConvOvfI2Un, INT16_MAX, true},
        {Numeric::ConvOvfU2, Numeric::ConvOvfU2Un, UINT16_MAX, false},
        {Numeric::ConvOvfI4, Numeric::ConvOvfI4Un, INT32_MAX, true},
        {Numeric::ConvOvfU4, Numeric::ConvOvfU4Un, UINT32_MAX, false},
        {Numeric::ConvOvfI8, Numeric::ConvOvfI8Un, INT64_MAX, true},
        {Numeric::ConvOvfU8, Numeric::ConvOvfU8Un, UINT64_MAX, false},
        {Numeric::ConvOvfI, Numeric::ConvOvfIUn, INTPTR_MAX, true},
        {Numeric::ConvOvfU, Numeric::ConvOvfUUn, UINTPTR_MAX, false}
    };
    for (const auto& c : cases) {
        const auto max = c.maximum;
        expect(c.unsigned_input, Kind::I64, max, 0, max);
        if (max != UINT64_MAX) {
            expect(c.unsigned_input, Kind::I64, max + 1, 0, 0, NumericFault::Overflow);
        }
        if (c.sign) {
            const uint64_t minimum = UINT64_MAX - max;
            const auto canonical = max <= INT32_MAX ? static_cast<uint32_t>(minimum) : minimum;
            expect(c.signed_input, Kind::I64, minimum, 0, canonical);
            if (max < INT64_MAX) {
                expect(c.signed_input, Kind::I64, minimum - 1, 0, 0, NumericFault::Overflow);
            }
        } else {
            expect(c.signed_input, Kind::I64, UINT64_MAX, 0, 0, NumericFault::Overflow);
        }
        for (const auto op : {c.signed_input, c.unsigned_input}) {
            expect(op, Kind::F32, 0xbf400000, 0, 0);
            expect(op, Kind::F64, 0xbfe8000000000000ull, 0, 0);
            expect(op, Kind::F32, 0x7fc00000, 0, 0, NumericFault::Overflow);
            expect(op, Kind::F64, 0xfff0000000000000ull, 0, 0, NumericFault::Overflow);
        }
    }
    expect(Numeric::ConvOvfI8, Kind::I32, UINT32_MAX, 0, UINT64_MAX);
    expect(Numeric::ConvOvfI8Un, Kind::I32, UINT32_MAX, 0, UINT32_MAX);
    expect(Numeric::ConvOvfI1, Kind::F32, 0xc300c000, 0, 0xffffff80);
    expect(Numeric::ConvOvfU1, Kind::F32, 0x43800000, 0, 0, NumericFault::Overflow);
    expect(Numeric::ConvOvfU8, Kind::F64, 0x43efffffffffffffull, 0, 0xfffffffffffff800ull);
    expect(Numeric::ConvOvfU8, Kind::F64, 0x43f0000000000000ull, 0, 0, NumericFault::Overflow);
    expect(Numeric::ConvOvfI8, Kind::F64, 0xc3e0000000000000ull, 0, 0x8000000000000000ull);
    expect(Numeric::ConvOvfI8, Kind::F64, 0xc3e0000000000001ull, 0, 0, NumericFault::Overflow);
    expect(Numeric::ConvOvfI8, Kind::F64, 0x43e0000000000000ull, 0, 0, NumericFault::Overflow);
    expect(Numeric::Ckfinite, Kind::F32, 0x80000000, 0, 0x80000000);
    expect(Numeric::Ckfinite, Kind::F64, 1, 0, 1);
    expect(Numeric::Ckfinite, Kind::F32, 0x7f800000, 0, 0, NumericFault::Overflow);
    expect(Numeric::Ckfinite, Kind::F64, 0x7ff0000000000001ull, 0, 0, NumericFault::Overflow);
}

// The potentially throwing operation returns to the VM exactly once. Refusal
// before admission cannot observe its arithmetic fault or change an input.
void handoff() {
    ir::CheckedMethod method;
    method.slot_count = 2;
    method.instructions = {
        {Op::ConstI32, 0, 99, 0, 3}, {Op::Managed, 0, 0, 2, 6}, {Op::Ret, 0, 0, 0, 7}
    };
    ir::ManagedSite site{};
    site.op = ir::ManagedOp::Numeric;
    site.il_offset = 6;
    site.count = 2;
    site.binding.numeric = Numeric::Div;
    site.binding.value.kind = Kind::I32;
    site.result.kind = Kind::I32;
    method.sites.push_back(site);
    const auto code = interp::encode(method);
    for (const auto limit : {1u, 2u}) {
        uint32_t pc = 0;
        uint64_t slots[] = {100, 0};
        interp::Execution execution{limit};
        try {
            const auto instruction = interp::resume(code, slots, pc, execution);
            require(limit == 2 && instruction.op == Op::Managed && pc == 1, "charged handoff");
            const auto& binding = code.sites.at(instruction.y).binding;
            const auto result = interp::numeric(binding.numeric, binding.value.kind, slots[0], slots[1]);
            require(result.fault == NumericFault::DivideByZero, "preserve arithmetic fault");
        } catch (const Failure& f) {
            require(limit == 1 && f.code == Error::LimitExceeded && f.steps == 1 &&
                    f.il_offset == 6, "refused before arithmetic");
        }
        require(execution.executed == limit && slots[0] == 99 && slots[1] == 0,
                "no extra charge or write");
    }
}

}  // namespace

int main() {
    integer_cases();
    conversions();
    handoff();
    std::puts("checked numeric widths, conversions and fault prefixes passed");
}
