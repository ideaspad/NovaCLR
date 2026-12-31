#include "il/transfer.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using novaclr::Error;
using novaclr::Failure;
using novaclr::il::Code;
using novaclr::il::ManagedInput;
using novaclr::ir::Kind;
using novaclr::ir::Op;
using V = novaclr::ir::ValueType;
using Body = std::vector<std::uint8_t>;
using Word = std::uint64_t;

constexpr V i32{Kind::I32, 1};
constexpr V i64{Kind::I64, 2};
constexpr V f32{Kind::F32, 3};
constexpr V f64{Kind::F64, 4};
constexpr V native{Kind::NativeInt, 5};

void check(bool ok, const char* reason) {
    if (!ok) {
        std::fprintf(stderr, "%s\n", reason);
        std::exit(1);
    }
}

novaclr::ir::CheckedMethod verify(const Body& body, std::vector<V> arguments = {},
                                  std::vector<V> locals = {}, V result = i32) {
    ManagedInput input;
    input.arguments = arguments;
    input.locals = locals;
    input.result = result;
    input.primitive = [](void*, std::uint8_t code) {
        return code == 0x0c ? f32.type : code == 0x0d ? f64.type : 0u;
    };
    input.describe = [](void*, std::uint32_t id) {
        return id == f32.type ? f32 : id == f64.type ? f64 : id == i64.type ? i64 : i32;
    };
    input.element = [](void*, std::uint32_t id) {
        return id == 11 ? f32 : id == 12 ? f64 : id == 13 ? i64 : i32;
    };
    return novaclr::il::verify({{body.data(), static_cast<std::uint32_t>(body.size())},
                                static_cast<std::uint32_t>(arguments.size()),
                                static_cast<std::uint32_t>(locals.size()),
                                4, true, true, nullptr, nullptr, &input});
}

void reject(const Body& body, std::vector<V> arguments, std::uint32_t offset,
            Error error = Error::BadImage) {
    try {
        verify(body, arguments);
    } catch (const Failure& failure) {
        check(failure.code == error && failure.il_offset == offset, failure.reason);
        return;
    }
    check(false, "invalid floating IL was accepted");
}

auto step(Code code, std::vector<V> stack) {
    novaclr::il::Decoded instruction{};
    instruction.code = code;
    return novaclr::il::transfer({}, instruction, stack, nullptr, nullptr);
}

void verify_widths() {
    check(step(Code::Add, {f32, f32}).op == Op::AddF32, "single add");
    check(step(Code::Div, {f64, f32}).op == Op::DivF64F32, "mixed division");
    const auto rem = step(Code::Rem, {f32, f64});
    check(rem.pop == 2 && rem.output.kind == Kind::F64 && rem.op == Op::RemF32F64,
          "mixed precision remainder");
    const auto comparison = step(Code::CgtUn, {f64, f32});
    check(comparison.output.kind == Kind::I32 && comparison.op == Op::CgtUnF64F32,
          "unordered comparison");
    check(step(Code::ConvRUn, {native}).op == Op::U64ToF64 &&
          step(Code::ConvRUn, {i32}).op == Op::U32ToF64 &&
          step(Code::ConvR4, {i64}).op == Op::I64ToF32 &&
          step(Code::ConvR8, {f32}).op == Op::F32ToF64 &&
          step(Code::ConvR4, {f64}).op == Op::F64ToF32, "source conversion width");
    check(step(Code::ConvU1, {f64}).op == Op::F64ToU8 &&
          step(Code::ConvI2, {f32}).op == Op::F32ToI16 &&
          step(Code::ConvU4, {f64}).op == Op::F64ToU32 &&
          step(Code::ConvI8, {f32}).op == Op::F32ToI64 &&
          step(Code::ConvU, {f32}).op == Op::F32ToU64 &&
          step(Code::ConvI, {f64}).output.kind == Kind::NativeInt, "target conversion width");

    const auto method = verify({0x23, 0x78, 0x56, 0x34, 0x12, 0xef, 0xcd, 0xf8, 0x7f, 0x2a},
                               {}, {}, f64);
    const auto& first = method.instructions.front();
    check(first.op == Op::ConstF64 && first.y == 0x12345678 && first.z == 0x7ff8cdef,
          "NaN literal payload changed");
    check(method.sites.size() == 1 && method.sites[0].roots.empty() &&
          method.sites[0].op == novaclr::ir::ManagedOp::Return, "floating roots or return");
}

void verify_merges() {
    // Branches supply a declared Single and an anonymous arithmetic Single.
    const Body join{2, 0x2d, 3, 3, 0x2b, 2, 3, 0x65, 0x69, 0x2a};
    check(verify(join, {i32, f32}).instructions.at(6).op == Op::F32ToI32,
          "single merge lost its width");
    check(verify(join, {i32, f64}).instructions.at(6).op == Op::F64ToI32,
          "double merge lost its width");

    // The value is discarded at the join. The verifier must still check all
    // predecessors, including the cold predecessor of a constant branch.
    Body mismatch{2, 0x2d, 3, 3, 0x2b, 1, 4, 0x26, 0x16, 0x2a};
    reject(mismatch, {i32, f32, f64}, 7, Error::Unsupported);
    reject(mismatch, {i32, f32, {Kind::F32, 99}}, 7);
    mismatch[0] = 0x17;
    reject(mismatch, {i32, f32, i32}, 7);
    reject({2, 3, 0x58, 0x2a}, {f32, i32}, 2); // add
    reject({2, 3, 0x5c, 0x2a}, {f32, f32}, 2); // div.un
    reject({2, 3, 0x5f, 0x2a}, {f32, f32}, 2); // and
    reject({2, 3, 0xd6, 0x2a}, {f64, f64}, 2); // add.ovf
    reject({2, 0x76, 0x2a}, {f32}, 1); // conv.r.un of float
    reject({2, 0x2d, 0, 0x16, 0x2a}, {f64}, 1); // brtrue
    reject({2, 0x2a}, {f32}, 1); // return type mismatch
    reject({2, 0x10, 1, 0x16, 0x2a}, {f64, f32}, 1, Error::Unsupported);
    reject({2, 0x10, 1, 0x16, 0x2a}, {f32, {Kind::F32, 99}}, 1);
}

void verify_storage() {
    const V singles{Kind::Ref, 11};
    const V doubles{Kind::Ref, 12};
    const V address{Kind::ByRef, f64.type};
    const auto array = verify({2, 0x16, 3, 0xa0, 2, 0x16, 0x98, 0x69, 0x2a}, {singles, f32});
    const auto indirect = verify({2, 3, 0x57, 2, 0x4f, 0x69, 0x2a}, {address, f64});
    const auto access = [](const auto& method, novaclr::ir::ManagedOp op, V type) {
        for (const auto& site : method.sites) {
            if (site.op == op) {
                check(site.binding.value == type, "untyped floating storage");
                if (op == novaclr::ir::ManagedOp::LoadElement ||
                    op == novaclr::ir::ManagedOp::LoadIndirect) {
                    check(site.result == type, "incorrect floating read result");
                }
                return;
            }
        }
        check(false, "missing storage site");
    };
    access(array, novaclr::ir::ManagedOp::StoreElement, f32);
    access(array, novaclr::ir::ManagedOp::LoadElement, f32);
    access(indirect, novaclr::ir::ManagedOp::StoreIndirect, f64);
    access(indirect, novaclr::ir::ManagedOp::LoadIndirect, f64);
    reject({2, 0x16, 0x98, 0x69, 0x2a}, {doubles}, 2, Error::Unsupported);
    reject({2, 0x16, 0x99, 0x69, 0x2a}, {{Kind::Ref, 13}}, 2, Error::Unsupported);
    reject({2, 0x16, 0x94, 0x2a}, {singles}, 2, Error::Unsupported);
    reject({2, 0x16, 3, 0xa1, 0x16, 0x2a}, {doubles, f32}, 3, Error::Unsupported);
    reject({2, 0x4e, 0x69, 0x2a}, {{Kind::ByRef, i32.type}}, 1, Error::Unsupported);
    reject({2, 3, 0x57, 0x16, 0x2a}, {address, i64}, 2);
}

void run(const Body& body, std::uint32_t expected, std::vector<V> locals = {},
         bool expect_fold = false, std::vector<V> arguments = {},
         std::vector<Word> input_words = {}) {
    const auto method = verify(body, arguments, locals);
    if (expect_fold) {
        check(method.proofs.size() == 1, "expected single floating constant fold");
    } else {
        check(method.proofs.empty(), "unexpected floating constant fold");
    }
    const auto code = novaclr::interp::encode(method);
    std::vector<Word> slots(code.slot_count);
    for (std::size_t i = 0; i < input_words.size(); ++i) {
        slots.at(i) = input_words[i];
    }
    std::uint32_t pc = 0;
    novaclr::interp::Execution execution{64};
    const auto instruction = novaclr::interp::resume(code, slots.data(), pc, execution);
    check(instruction.op == Op::Ret && slots.at(instruction.x) == expected,
          "floating IL execution mismatch");
}

void verify_execution() {
    // ldc.r8 1.5, stloc.0, ldloc.0, dup, add, conv.i4, ret
    run({0x23, 0, 0, 0, 0, 0, 0, 0xf8, 0x3f, 0x0a, 6, 0x25, 0x58, 0x69, 0x2a}, 3, {f64});
    // ldc.r4 1, ldc.r8 2, sub, conv.i4, ret
    run({0x22, 0, 0, 0x80, 0x3f, 0x23, 0, 0, 0, 0, 0, 0, 0, 0x40, 0x59, 0x69, 0x2a},
        UINT32_MAX);
    // An unordered branch must be taken for NaN. An ordered one must not.
    // Constant ldc.r4 operands fold statically; verify both the proof and the
    // un-folded dynamic slot-machine execution via ldarg.0/ldarg.1.
    Body branch{0x22, 0, 0, 0xc0, 0x7f, 0x22, 0, 0, 0, 0, 0x36, 2, 0x16, 0x2a, 0x17, 0x2a};
    const auto folded_un = verify(branch);
    check(folded_un.proofs.size() == 1 && folded_un.proofs[0].op == Op::BleUnF32 &&
          folded_un.proofs[0].taken, "expected constant BleUnF32 taken fold");
    run(branch, 1, {}, true);
    branch[10] = 0x31;
    const auto folded_ord = verify(branch);
    check(folded_ord.proofs.size() == 1 && folded_ord.proofs[0].op == Op::BleF32 &&
          !folded_ord.proofs[0].taken, "expected constant BleF32 not-taken fold");
    run(branch, 0, {}, true);
    Body dyn_branch{0x02, 0x03, 0x36, 2, 0x16, 0x2a, 0x17, 0x2a};
    run(dyn_branch, 1, {}, false, {f32, f32}, {0x7fc00000u, 0u});
    dyn_branch[2] = 0x31;
    run(dyn_branch, 0, {}, false, {f32, f32}, {0x7fc00000u, 0u});
    // ldc.i8 2^32, conv.r.un, ldc.r8 2^32, ceq
    run({0x21, 0, 0, 0, 0, 1, 0, 0, 0, 0x76, 0x23, 0, 0, 0, 0, 0, 0, 0xf0, 0x41,
         0xfe, 1, 0x2a}, 1);
    // Unsigned 2^63 + 2^39 + 1 rounds up to the next Single. An intermediate
    // Double would lose the 1, then the tie would round down to 2^63.
    const Body round{0x21, 1, 0, 0, 0, 0x80, 0, 0, 0x80, 0x76, 0x6b,
                     0x22, 1, 0, 0, 0x5f, 0xfe, 1, 0x2a};
    const auto method = verify(round);
    check(method.instructions.at(1).op == Op::U64ToF32 &&
          method.instructions.at(2).op == Op::Nop &&
          method.instructions.at(2).il_offset == 10, "unsigned conversion lost precision or IL");
    run(round, 1);
}

}  // namespace

int main() {
    try {
        verify_widths();
        verify_merges();
        verify_storage();
        verify_execution();
        std::puts("Floating IL transfer OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Unexpected IL %u: %s\n", failure.il_offset, failure.reason);
        return 1;
    }
}
