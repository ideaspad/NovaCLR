#include "emit.h"

#include "aot/managed_ir.h"
#include "base/kernel.h"
#include "il/verify.h"

#include <fstream>
#include <iostream>

namespace {

using namespace novaclr;

il::Binding bind(void*, ir::Op op, std::uint32_t token, std::uint32_t offset) {
    if (op == ir::Op::Call && token == 0x06000001) return {21, 1, true};
    if (op == ir::Op::Call && token == 0x06000002) return {22, 0, false};
    if ((op == ir::Op::StoreStatic || op == ir::Op::LoadStatic) && token == 0x04000001) {
        return {31};
    }
    throw Failure{Error::ResolutionFailed, "Unknown test binding", unknown_offset, offset, token};
}

void require(bool valid) {
    if (!valid) {
        throw Failure{Error::InternalError, "Managed AOT test invariant failed"};
    }
}

template<std::size_t Size>
ir::CheckedMethod checked(const std::uint8_t (&code)[Size], const il::ManagedInput& types) {
    return il::verify({{code, Size}, static_cast<std::uint32_t>(types.arguments.size()), 0,
                       2, true, types.result.kind != ir::Kind::Void, nullptr, nullptr, &types});
}

void managed_segments(std::ostream& out) {
    constexpr ir::ValueType object{ir::Kind::Ref, 7};
    constexpr ir::ValueType i32{ir::Kind::I32, 8};
    il::ManagedInput types{};
    types.arguments = {object};
    types.result = object;
    const auto identity = checked({0x02, 0x2a}, types);
    require(identity.sites.size() == 2 && identity.sites[1].op == ir::ManagedOp::Return);
    require(identity.sites[1].roots.size() == 2);
    auto changed = identity;
    changed.sites[1].binding.writes_receiver = true;
    require(aot::describe_managed_ir(changed) != aot::describe_managed_ir(identity));
    changed = identity;
    changed.sites[1].roots.pop_back();
    require(aot::describe_managed_ir(changed) != aot::describe_managed_ir(identity));
    changed.sites[1].roots[0].slot = identity.slot_count;
    try {
        (void)aot::emit_mixed_cpp(changed, 4);
        require(false);
    } catch (const Failure& failure) {
        require(failure.code == Error::BadImage && failure.il_offset == 1);
    }
    out << aot::emit_mixed_cpp(identity, 4);
    // Test the full word when the low half of a non-null reference is zero.
    types.result = i32;
    out << aot::emit_mixed_cpp(checked({0x02, 0x2c, 2, 0x17, 0x2a, 0x16, 0x2a}, types), 5);

    types = {};
    types.exception_type = 7;
    types.regions = {{1, 0, 2, 6, 3, 2}};
    // try { throw null; } filter { pop; 1; endfilter } handler { pop; leave } ret
    const auto filter = checked({0x14, 0x7a, 0x26, 0x17, 0xfe, 0x11, 0x26, 0xde, 0, 0x2a}, types);
    const auto gates = aot::managed_resume_points(filter);
    require(gates.at(2) && gates.at(5) && gates.at(7) && !gates.at(4));
    auto bad_filter = filter;
    bad_filter.regions[0].handler_offset = 5; // middle of endfilter
    try {
        (void)aot::describe_managed_ir(bad_filter);
        require(false);
    } catch (const Failure& failure) {
        require(failure.code == Error::BadImage && failure.il_offset == 5);
    }
    out << aot::emit_mixed_cpp(filter, 6);
    types.regions = {{2, 0, 2, 2, 1, 0}};
    out << aot::emit_mixed_cpp(checked({0xde, 1, 0xdc, 0x2a}, types), 7);

    types = {};
    types.arguments = {i32};
    types.result = i32;
    // (nuint)((nint)x + (nint)1) > 0. Sign extension and wrap both matter.
    out << aot::emit_mixed_cpp(checked({0x02, 0xd3, 0x17, 0xd3, 0x58, 0x16, 0xd3, 0xfe, 3, 0x2a}, types), 8);
    // (nuint)(-~(nint)x) > (nuint)uint.MaxValue. Truncating the result loses the high bits.
    out << aot::emit_mixed_cpp(checked({0x02, 0xd3, 0x66, 0x65, 0x15, 0xe0, 0xfe, 3, 0x2a}, types), 9);
    // Compare the same i32 twice, once zero-extended and once sign-extended.
    out << aot::emit_mixed_cpp(checked({0x02, 0x6e, 0x02, 0x6a, 0xfe, 2, 0x2a}, types), 10);
    out << aot::emit_mixed_cpp(checked({0x02, 0x6e, 0x02, 0x6a, 0x30, 2, 0x16, 0x2a, 0x17, 0x2a}, types), 11);

    // Relative table entries 2,4,2 share the base at IL_0012. Only live
    // targets may be resumed when a selector was proven at method entry.
    constexpr std::uint8_t choose[]{2, 0x45, 3, 0, 0, 0, 2, 0, 0, 0, 4, 0, 0, 0, 2, 0, 0, 0,
                                    0x16, 0x2a, 0x17, 0x2a, 0x18, 0x2a};
    const auto dynamic = checked(choose, types);
    const auto resume = aot::managed_resume_points(dynamic);
    require(resume.at(2) && resume.at(4) && resume.at(6) && !resume.at(3));
    auto reordered = dynamic;
    reordered.sites[0].switch_targets = {22, 20, 20};
    require(aot::describe_managed_ir(reordered) != aot::describe_managed_ir(dynamic));
    out << aot::emit_mixed_cpp(dynamic, 12);
    types.argument_facts = {{ir::FactKind::I32, 1}};
    const auto selected = checked(choose, types);
    require(selected.instructions.at(2).il_offset == 22);
    out << aot::emit_mixed_cpp(selected, 13);
    types.argument_facts = {{ir::FactKind::I32, UINT32_MAX}};
    const auto otherwise = checked(choose, types);
    require(otherwise.instructions.at(2).il_offset == 18);
    out << aot::emit_mixed_cpp(otherwise, 14);
    types.argument_facts.clear();
    types.arguments = {{ir::Kind::NativeInt, 0}};
    out << aot::emit_mixed_cpp(checked({2, 0x1c, 0x64, 0x17, 0x59, 0x1f, 64, 0xd3,
                                         0x5e, 0x69, 0x2a}, types), 15);
    types.arguments = {i32};
    out << aot::emit_mixed_cpp(checked({2, 0xd3, 0x1f, 65, 0x62, 0x1f, 63, 0x63,
                                         0x69, 0x2a}, types), 16);

    // ConstI64 (ldc.i8) and Move64 (64-bit floating slot move) must preserve full 64-bit words.
    constexpr ir::ValueType i64{ir::Kind::I64, 9};
    constexpr ir::ValueType f64{ir::Kind::F64, 10};
    types.arguments = {i64};
    types.result = i64;
    // ldarg.0; ldc.i8 0x1122334455667788; xor; ret
    out << aot::emit_mixed_cpp(
        checked({0x02, 0x21, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0x61, 0x2a}, types), 17);
    types.arguments = {f64};
    types.result = f64;
    // ldarg.0; dup; pop; ret -> emits Move64 without touching FPU arithmetic.
    const auto moved = checked({0x02, 0x25, 0x26, 0x2a}, types);
    require(moved.instructions.at(0).op == ir::Op::Move64);
    out << aot::emit_mixed_cpp(moved, 18);

    // AddNativeI32: ldarg.0 (nint); ldarg.1 (i32); add; ret (nint)
    types.arguments = {{ir::Kind::NativeInt, 0}, i32};
    types.result = {ir::Kind::NativeInt, 0};
    const auto add_native = checked({0x02, 0x03, 0x58, 0x2a}, types);
    require(add_native.instructions.at(2).op == ir::Op::AddNativeI32);
    out << aot::emit_mixed_cpp(add_native, 19);
    types.arguments = {f64};
    types.result = f64;

    // Floating-point arithmetic and literals must reject cleanly as Unsupported, not InternalError.
    const auto expect_unsupported = [](const ir::CheckedMethod& method, std::uint32_t il) {
        try {
            (void)aot::emit_mixed_cpp(method, 99);
            require(false);
        } catch (const Failure& failure) {
            require(failure.code == Error::Unsupported && failure.il_offset == il);
        }
    };
    expect_unsupported(checked({0x23, 0, 0, 0, 0, 0, 0, 0xf0, 0x3f, 0x2a}, types), 0);
    expect_unsupported(checked({0x02, 0x02, 0x58, 0x2a}, types), 2);
}

}  // namespace

int main() {
    // Each operation is verified by the production scalar front end. The test
    // supplies the signature facts that would normally come from a call plan.
    constexpr std::uint8_t value[]{
        0x02, 0x17, 0x58,          // ldarg.0, ldc.i4.1, add
        0x28, 1, 0, 0, 6,         // call int32 F(int32)
        0x80, 1, 0, 0, 4,         // stsfld int32 S
        0x7e, 1, 0, 0, 4,         // ldsfld int32 S
        0x17, 0x63, 0x2a          // ldc.i4.1, shr, ret
    };
    constexpr std::uint8_t empty[]{0x28, 2, 0, 0, 6, 0x2a}; // call void G(), ret
    constexpr std::uint8_t loop[]{0x2b, 0xfe}; // br.s IL_0000
    try {
        const auto a = il::verify({{value, sizeof(value)}, 1, 0, 2, false, true, nullptr, bind});
        const auto b = il::verify({{empty, sizeof(empty)}, 0, 0, 0, false, false, nullptr, bind});
        const auto c = il::verify({{loop, sizeof(loop)}, 0, 0, 0, false, false});
        std::ofstream out("segments.cpp");
        out << aot::emit_mixed_cpp(a, 1) << aot::emit_mixed_cpp(b, 2) << aot::emit_mixed_cpp(c, 3);
        managed_segments(out);
        out.close();
        return out ? 0 : 1;
    } catch (const Failure& error) {
        std::cerr << error.reason << " IL=" << error.il_offset << '\n';
        return 1;
    }
}
