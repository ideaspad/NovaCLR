#include "il/facts.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {

using novaclr::il::branch_taken;
using novaclr::il::fold;
using novaclr::ir::Fact;
using novaclr::ir::FactKind;
using novaclr::ir::Op;
using std::uint32_t;

void check(bool ok, const char* name) {
    if (!ok) {
        std::fprintf(stderr, "fact check failed: %s\n", name);
        std::exit(1);
    }
}

constexpr Fact i32(uint32_t value) {
    return {FactKind::I32, value};
}

constexpr Fact native(uint32_t value) {
    return {FactKind::NativeUInt32, value};
}

void wrapping_and_width() {
    constexpr Fact min = i32(0x80000000u);
    constexpr Fact max = i32(0x7fffffffu);
    constexpr Fact minus_one = i32(UINT32_MAX);
    check(fold(Op::Add, max, i32(1)) == min, "i4 add wraps");
    check(fold(Op::Sub, min, i32(1)) == max, "i4 subtract wraps");
    check(fold(Op::Neg, min) == min, "negate minimum");
    check(fold(Op::Not, min) == max, "complement");
    check(fold(Op::Mul, i32(65537), i32(65537)) == i32(131073), "low product");
    check(fold(Op::Shl, i32(1), minus_one) == min, "masked negative count");
    check(fold(Op::Shr, min, i32(63)) == minus_one, "signed shift");
    check(fold(Op::ShrUn, min, i32(63)) == i32(1), "unsigned shift");
    check(fold(Op::ConvU1, minus_one) == i32(255), "unsigned byte");
    check(fold(Op::ConvI1, i32(255)) == minus_one, "signed byte");
    check(fold(Op::ConvU2, minus_one) == i32(65535), "unsigned short");
    check(fold(Op::ConvI2, i32(65535)) == minus_one, "signed short");
    check(fold(Op::ConvI, minus_one) == Fact{}, "native signed high bits outside domain");
    check(fold(Op::ConvU, minus_one) == native(UINT32_MAX), "native unsigned extension");
    check(fold(Op::ConvI4, native(UINT32_MAX)) == minus_one, "native to i4");
    check(fold(Op::Add64, native(UINT32_MAX), native(1)) == Fact{}, "native carry");
    check(fold(Op::Sub64, native(0), native(1)) == Fact{}, "native borrow");
    check(fold(Op::Mul64, native(65536), native(65536)) == Fact{}, "native product high bits");
    check(fold(Op::Mul64, native(65535), native(65537)) == native(UINT32_MAX), "native product");
    check(fold(Op::Managed, max, i32(1)) == Fact{}, "no folding a throwing site");
    check(fold(Op::And64, native(10), native(2)) == native(2), "native mask");
    check(fold(Op::Shl64, native(1), i32(32)) == Fact{}, "high half retained outside domain");
    check(fold(Op::Shl64, native(2), minus_one) == native(0), "wrapped left shift");
    check(fold(Op::Shl64, native(3), i32(66)) == native(12), "masked wide shift");
    check(fold(Op::Shr64, native(UINT32_MAX), i32(31)) == native(1), "native sign bit known clear");
    check(fold(Op::ShrUn64, native(UINT32_MAX), i32(32)) == native(0), "logical wide shift");
    check(fold(Op::AddNativeI32, native(5), i32(3)) == native(8), "mixed native add");
    check(fold(Op::AddNativeI32, native(5), minus_one) == native(4), "mixed native add negative");
    check(fold(Op::AddNativeI32, native(0x80000005u), min) == native(5), "mixed native add min i32");
    check(fold(Op::AddNativeI32, native(UINT32_MAX), i32(1)) == Fact{}, "mixed add carry");
    check(fold(Op::AddNativeI32, native(0), minus_one) == Fact{}, "mixed add negative result");
    check(fold(Op::AddNativeI32, native(5), min) == Fact{}, "mixed add min i32 borrow");
    check(fold(Op::AddNativeI32, native(0), native(0)) == Fact{}, "invalid mixed addition");
    check(fold(Op::SubNativeI32, native(1), minus_one) == native(2), "sign extension of i4");
    check(fold(Op::SubNativeI32, native(UINT32_MAX), minus_one) == Fact{}, "mixed carry");
    check(fold(Op::SubNativeI32, native(0), i32(1)) == Fact{}, "mixed negative result");
    check(fold(Op::SubNativeI32, native(0), native(0)) == Fact{}, "invalid mixed subtraction");
    check(fold(Op::RemUn64, native(UINT32_MAX), native(4)) == native(3), "unsigned remainder");
    check(fold(Op::RemUn64, native(1), native(0)) == Fact{}, "no zero-divisor proof");
    check(fold(Op::RemUn64, native(1), Fact{}) == Fact{}, "unknown divisor");
}

void conservative_evidence() {
    constexpr Fact missing{};
    constexpr Fact array{FactKind::Array, 0};
    constexpr Fact nonnull{FactKind::NonNull, 0};
    constexpr Fact null{FactKind::Null, 0};
    check(branch_taken(Op::Brtrue, array) == true, "empty array is not null");
    check(branch_taken(Op::Brfalse, null) == true, "null branch");
    check(branch_taken(Op::Brfalse, nonnull) == false, "non-null fallthrough");
    for (const auto ref : {array, nonnull, Fact{FactKind::Type, 5}}) {
        check(!branch_taken(Op::Beq, ref, ref).has_value(), "no object identity evidence");
        check(fold(Op::Ceq, ref, ref) == missing, "no reference equality value");
        check(fold(Op::ConvI4, ref) == missing, "reference is not its length or type id");
    }
    check(!branch_taken(Op::Brtrue, {FactKind::TypeToken, 7}), "tokens are not references");
    check(!branch_taken(Op::Brtrue, missing), "unknown truth");
    check(!branch_taken(Op::BltUn, i32(0), native(1)), "mismatched widths");
    check(!branch_taken(Op::Bge, native(0), native(1)), "no signed native lowering");
    check(fold(Op::Sub, i32(1), missing) == missing, "unknown RHS");
    check(fold(Op::And, missing, i32(0)) == missing, "no unsupported type assumption");
}

void bounds() {
    using novaclr::ir::meet_fact;
    using novaclr::ir::widen_fact;
    const auto nonnegative = meet_fact(Fact{FactKind::I32AtLeast, 0}, i32(100));
    check(nonnegative == Fact{FactKind::I32AtLeast, 0}, "integer lower bound");
    check(meet_fact(i32(0), i32(0x7fffffffu)) == Fact{FactKind::I32AtLeast, 0},
          "[0, INT32_MAX] canonicalizes to I32AtLeast(0)");
    check(meet_fact(i32(100), i32(0)) == Fact{FactKind::BelowUnsigned, 101},
          "exact bounded interval [0, 101)");
    check(branch_taken(Op::Bge, nonnegative, i32(0)) == true, "signed nonnegative");
    check(branch_taken(Op::Bgt, i32(0), nonnegative) == false, "reversed comparison");
    check(!branch_taken(Op::Bgt, nonnegative, i32(0)).has_value(), "possible equality");
    check(!branch_taken(Op::BgeUn, nonnegative, i32(0)).has_value(), "signed to unsigned inference");
    check(!branch_taken(Op::Beq, nonnegative, i32(1)).has_value(), "possible one");
    check(!branch_taken(Op::Bge, meet_fact(nonnegative, i32(UINT32_MAX)), i32(0)).has_value(),
          "late negative predecessor");
    check(fold(Op::Add, nonnegative, i32(1)) == Fact{}, "overflowing arithmetic must lose bound");

    // Exact bounded nonnegative intervals preserve both lower bound (high_bits) and upper bound (bits).
    const auto b2 = meet_fact(i32(1), i32(0));
    check(b2 == Fact{FactKind::BelowUnsigned, 2}, "small pair [0,1] -> BelowUnsigned(2)");
    check(meet_fact(i32(0), i32(1)) == b2, "BelowUnsigned join commutative");
    const auto b3 = meet_fact(i32(0), i32(2));
    check(b3 == Fact{FactKind::BelowUnsigned, 3}, "small pair [0,2] -> BelowUnsigned(3)");
    check(branch_taken(Op::BltUn, b3, i32(3)) == true &&
          !branch_taken(Op::BltUn, b3, i32(2)).has_value(), "BelowUnsigned(3) proves < 3 only");
    const auto pos12 = meet_fact(i32(1), i32(2));
    check((pos12 == Fact{FactKind::BelowUnsigned, 3, 0, 0, 0, 0, 1}),
          "1 join 2 preserves [1, 3)");
    check(branch_taken(Op::Bge, pos12, i32(1)) == true &&
          branch_taken(Op::Bgt, pos12, i32(0)) == true &&
          branch_taken(Op::Ble, pos12, i32(0)) == false &&
          branch_taken(Op::Beq, pos12, i32(0)) == false &&
          branch_taken(Op::BneUn, pos12, i32(0)) == true &&
          branch_taken(Op::Brtrue, pos12) == true &&
          branch_taken(Op::BltUn, pos12, i32(3)) == true &&
          !branch_taken(Op::BltUn, pos12, i32(2)).has_value(),
          "[1, 3) proves both >= 1 (nonzero) and < 3");
    // Associative call-order independence: (1 ^ 2) ^ 100 == 1 ^ (2 ^ 100) == [1, 101).
    const auto ord_a = meet_fact(meet_fact(i32(1), i32(2)), i32(100));
    const auto ord_b = meet_fact(i32(1), meet_fact(i32(2), i32(100)));
    check(ord_a == ord_b && (ord_a == Fact{FactKind::BelowUnsigned, 101, 0, 0, 0, 0, 1}) &&
          branch_taken(Op::Bgt, ord_a, i32(0)) == true &&
          branch_taken(Op::BltUn, ord_a, i32(101)) == true,
          "associative positive interval 1 ^ 2 ^ 100 == [1, 101)");
    // Subsumption exactness: 0 ^ BelowUnsigned(5) == BelowUnsigned(5).
    check(meet_fact(i32(0), Fact{FactKind::BelowUnsigned, 5}) == Fact{FactKind::BelowUnsigned, 5} &&
          meet_fact(Fact{FactKind::BelowUnsigned, 5}, i32(4)) == Fact{FactKind::BelowUnsigned, 5} &&
          meet_fact(Fact{FactKind::BelowUnsigned, 3}, Fact{FactKind::BelowUnsigned, 5}) ==
              Fact{FactKind::BelowUnsigned, 5},
          "subsumed BelowUnsigned(5) never widens");
    const auto b24 = meet_fact(i32(2), i32(3));
    check((b24 == Fact{FactKind::BelowUnsigned, 4, 0, 0, 0, 0, 2}),
          "Vector4 Create lanes [2,3] -> [2, 4)");
    check(branch_taken(Op::BltUn, b24, i32(4)) == true &&
          branch_taken(Op::Bge, b24, i32(2)) == true &&
          !branch_taken(Op::BltUn, b24, i32(3)).has_value(), "[2, 4) proves >= 2 and < 4");
    // Associative multi-site merge (Quaternion::op_Multiply 0,1,2,3 -> BelowUnsigned(4)).
    const auto q_join = meet_fact(meet_fact(meet_fact(i32(0), i32(1)), i32(2)), i32(3));
    check(q_join == Fact{FactKind::BelowUnsigned, 4}, "Quaternion 0..3 -> BelowUnsigned(4)");
    check(meet_fact(b2, i32(2)) == Fact{FactKind::BelowUnsigned, 3}, "BelowUnsigned(2) join 2 -> 3");
    check(meet_fact(q_join, i32(3)) == Fact{FactKind::BelowUnsigned, 4}, "BelowUnsigned(4) join 3 idempotent");
    // OOB lane (4 on Vector128<float>) produces [0, 5) and never proves < 4.
    const auto oob4 = meet_fact(q_join, i32(4));
    check(oob4 == Fact{FactKind::BelowUnsigned, 5}, "OOB 4 widens to [0, 5)");
    check(!branch_taken(Op::BltUn, oob4, i32(4)).has_value() &&
          branch_taken(Op::BltUn, oob4, i32(5)) == true, "BelowUnsigned(5) rejects < 4, proves < 5");
    const auto b16 = meet_fact(oob4, i32(15));
    check(b16 == Fact{FactKind::BelowUnsigned, 16}, "Vector128<byte> 0..15 -> BelowUnsigned(16)");
    check(branch_taken(Op::BltUn, b16, i32(16)) == true, "BelowUnsigned(16) proves < 16");
    check(meet_fact(b16, i32(16)) == Fact{FactKind::BelowUnsigned, 17}, "[0, 16) join 16 -> [0, 17)");
    check((meet_fact(i32(15), i32(16)) == Fact{FactKind::BelowUnsigned, 17, 0, 0, 0, 0, 15}),
          "I32(15) join I32(16) -> [15, 17)");
    check(meet_fact(q_join, i32(UINT32_MAX)) == Fact{FactKind::I32AtLeast, UINT32_MAX},
          "negative lane -1 breaks BelowUnsigned into I32AtLeast(-1)");
    check(meet_fact(q_join, nonnegative) == Fact{FactKind::I32AtLeast, 0},
          "BelowUnsigned join I32AtLeast(0) -> I32AtLeast(0)");
    check(meet_fact(pos12, Fact{FactKind::I32AtLeast, 1}) == Fact{FactKind::I32AtLeast, 1},
          "[1, 3) join I32AtLeast(1) -> I32AtLeast(1)");
    // Loop widening drops rising upper bound cleanly while preserving positive lower bound.
    check(widen_fact(pos12, Fact{FactKind::BelowUnsigned, 4, 0, 0, 0, 0, 1}) ==
              Fact{FactKind::I32AtLeast, 1},
          "widen_fact preserves lower bound on growing [1, 4)");
    check(widen_fact(q_join, q_join) == q_join, "widen_fact does not widen stable interval");
    // Preserve shared length_key and order_key across bounded interval join (same_length accepts BelowUnsigned).
    const auto len_joined = meet_fact(Fact{FactKind::I32, 0, 0, 0, 7, 1}, Fact{FactKind::I32, 1, 0, 0, 7, 1});
    check((len_joined == Fact{FactKind::BelowUnsigned, 2, 0, 0, 7, 1, 0}) &&
          branch_taken(Op::Beq, len_joined, len_joined) == true &&
          fold(Op::Sub, len_joined, len_joined) == i32(0),
          "shared length_key survives bounded join and proves same_length");
    check((meet_fact(Fact{FactKind::I32, 0, 0, 0, 0, 2}, Fact{FactKind::I32, 1, 0, 0, 0, 2}) ==
           Fact{FactKind::BelowUnsigned, 2, 0, 0, 0, 2}), "shared order_key survives BelowUnsigned join");
    // Pinned CoreLib Array.Fill<T>(T[], T, int, int) compares start to length
    // at IL_000d and count to length-start at IL_001a. Neither check is a
    // signed comparison or a wrapped start+count comparison.
    struct Range { uint32_t length, start, count; bool first, valid; };
    constexpr Range ranges[] = {
        {4, 1, 2, true, true}, {4, 4, 0, true, true}, {0, 0, 0, true, true},
        {4, 5, 0, false, false}, {4, UINT32_MAX, 1, false, false},
        {4, 1, UINT32_MAX, true, false}, {4, 4, 1, true, false},
        {INT32_MAX, 1, INT32_MAX, true, false}
    };
    for (const auto& row : ranges) {
        const auto length = fold(Op::ConvI4, native(row.length));
        const auto start = i32(row.start);
        const auto first = branch_taken(Op::BleUn, start, length);
        check(first == row.first, "start within length");
        if (row.first) {
            const auto available = fold(Op::Sub, length, start);
            check(branch_taken(Op::BleUn, i32(row.count), available) == row.valid, "count within rest");
        }
    }
    constexpr Fact negative = i32(UINT32_MAX);
    check(branch_taken(Op::Blt, negative, i32(1)) == true, "signed negative");
    check(branch_taken(Op::BltUn, negative, i32(1)) == false, "unsigned negative");
    check(fold(Op::Cgt, negative, i32(1)) == i32(0), "signed order");
    check(fold(Op::CgtUn, negative, i32(1)) == i32(1), "unsigned order");
    check(branch_taken(Op::Bge, negative, negative) == true, "equal signed boundary");
    check(branch_taken(Op::BgtUn, negative, negative) == false, "equal unsigned boundary");

    // Singleton intervals and upper-boundary BelowUnsigned comparisons.
    constexpr Fact at_max{FactKind::I32AtLeast, 0x7fffffffu};
    check(branch_taken(Op::Beq, at_max, i32(0x7fffffffu)) == true &&
          branch_taken(Op::Ble, at_max, i32(0x7fffffffu)) == true &&
          branch_taken(Op::Bgt, at_max, i32(0x7fffffffu)) == false &&
          branch_taken(Op::BneUn, at_max, i32(0x7fffffffu)) == false,
          "INT32_MAX singleton interval");
    constexpr Fact below5{FactKind::BelowUnsigned, 5};
    check(branch_taken(Op::Ble, below5, i32(4)) == true &&
          branch_taken(Op::Bgt, below5, i32(4)) == false &&
          branch_taken(Op::BleUn, below5, i32(4)) == true &&
          branch_taken(Op::BgtUn, below5, i32(4)) == false &&
          !branch_taken(Op::Blt, below5, i32(4)).has_value() &&
          !branch_taken(Op::Beq, below5, i32(4)).has_value(),
          "BelowUnsigned inclusive upper boundary");
    constexpr Fact only_zero{FactKind::BelowUnsigned, 1};
    check(branch_taken(Op::Beq, only_zero, i32(0)) == true &&
          branch_taken(Op::BneUn, only_zero, i32(0)) == false,
          "BelowUnsigned(1) singleton zero");
    constexpr Fact wide_below{FactKind::BelowUnsigned, 0x90000000u};
    check(branch_taken(Op::BleUn, wide_below, i32(0x8fffffffu)) == true &&
          branch_taken(Op::BgtUn, wide_below, i32(0x8fffffffu)) == false &&
          !branch_taken(Op::Ble, wide_below, i32(0x8fffffffu)).has_value(),
          "BelowUnsigned crossing sign bit must stay unsigned-only");

    // Nonnegative ranked scalars fold both signed and unsigned comparisons & C* ops.
    constexpr Fact r1{FactKind::I32AtLeast, 0, 0, 0, 0, 1};
    constexpr Fact r2{FactKind::BelowUnsigned, 100, 0, 0, 0, 2};
    check(branch_taken(Op::Blt, r1, r2) == true &&
          branch_taken(Op::BltUn, r1, r2) == true &&
          branch_taken(Op::Bge, r1, r2) == false &&
          branch_taken(Op::BgeUn, r1, r2) == false &&
          fold(Op::Clt, r1, r2) == i32(1) &&
          fold(Op::CltUn, r1, r2) == i32(1) &&
          fold(Op::Ceq, r1, r2) == i32(0),
          "nonnegative order_key signed + unsigned");

    // Native ranked scalars (NativeLength vs nonnegative NativeUInt32) fold order, refusing sign-bit & width mismatch.
    constexpr Fact n1{FactKind::NativeLength, 0, 0, 0, 0, 1};
    constexpr Fact n2{FactKind::NativeUInt32, 4, 0, 0, 1, 2};
    constexpr Fact n_hi{FactKind::NativeUInt32, 0x80000000u, 0, 0, 0, 2};
    check(branch_taken(Op::BltUn, n1, n2) == true &&
          branch_taken(Op::BgeUn, n1, n2) == false &&
          branch_taken(Op::BgtUn, n2, n1) == true &&
          branch_taken(Op::BleUn, n2, n1) == false &&
          branch_taken(Op::Beq, n1, n2) == false &&
          branch_taken(Op::BneUn, n1, n2) == true &&
          branch_taken(Op::Blt, n1, n2) == true &&
          branch_taken(Op::Bge, n1, n2) == false &&
          fold(Op::ConvU, n2) == n2 &&
          fold(Op::ConvI, n2) == n2,
          "native ranked order between NativeLength and nonnegative NativeUInt32");
    check(!branch_taken(Op::BltUn, n1, n_hi).has_value() &&
          !branch_taken(Op::Blt, n1, n_hi).has_value() &&
          !branch_taken(Op::BltUn, r1, n2).has_value() &&
          !branch_taken(Op::BgeUn, r1, n2).has_value(),
          "native ranked must reject sign-bit NativeUInt32 and i32/native width mismatch");

    // Arbitrary-sign ranked scalars fold ONLY unsigned + equality, never signed!
    constexpr Fact u1{FactKind::I32AtLeast, 0x80000000u, 0, 0, 0, 1};
    constexpr Fact u2{FactKind::I32AtLeast, 0x80000000u, 0, 0, 0, 2};
    check(branch_taken(Op::BltUn, u1, u2) == true &&
          branch_taken(Op::BgeUn, u1, u2) == false &&
          branch_taken(Op::Beq, u1, u2) == false &&
          branch_taken(Op::BneUn, u1, u2) == true &&
          fold(Op::CltUn, u1, u2) == i32(1) &&
          fold(Op::CgtUn, u2, u1) == i32(1) &&
          !branch_taken(Op::Blt, u1, u2).has_value() &&
          !branch_taken(Op::Bge, u1, u2).has_value() &&
          !branch_taken(Op::Bgt, u2, u1).has_value() &&
          !branch_taken(Op::Ble, u1, u2).has_value() &&
          fold(Op::Clt, u1, u2) == Fact{} &&
          fold(Op::Cgt, u2, u1) == Fact{},
          "unsigned-only order_key must not justify signed order");

    // fold_length must not treat a NonNull carrying a FieldId in bits as an array length.
    constexpr Fact field_ref{FactKind::NonNull, 42, 0, 0, 0, 2};
    constexpr Fact array_ref{FactKind::NonNull, 0, 0, 0, 0, 2};
    check(novaclr::il::fold_length(field_ref) == Fact{}, "field-keyed NonNull is not array length");
    check(novaclr::il::fold_length(array_ref) == Fact{FactKind::NativeLength, 0, 0, 0, 0, 2},
          "array-keyed NonNull folds ldlen");

    // meet_fact on field-keyed NonNull must preserve matching FieldId and drop order/length keys on mismatch.
    constexpr Fact field_ref_a{FactKind::NonNull, 42, 0, 7, 1, 2};
    constexpr Fact field_ref_a_other_type{FactKind::NonNull, 42, 0, 8, 1, 2};
    constexpr Fact field_ref_b{FactKind::NonNull, 99, 0, 7, 1, 2};
    constexpr Fact str_lit_rel{FactKind::StringLiteral, 5, 0, 0, 1, 2};
    constexpr Fact fresh_rel{FactKind::Fresh, 1, 0, 7, 1, 2};
    check(meet_fact(field_ref_a, field_ref_a_other_type) == Fact{FactKind::NonNull, 42, 0, 0, 1, 2},
          "meet_fact preserves matching FieldId and relations across differing object_type");
    check(meet_fact(field_ref_a, field_ref_b) == Fact{FactKind::NonNull, 0, 0, 7, 0, 0},
          "meet_fact drops order/length keys on mismatched FieldId");
    check(meet_fact(field_ref_a, str_lit_rel) == Fact{FactKind::NonNull, 0, 0, 0, 0, 0},
          "meet_fact drops order/length keys when joining FieldId NonNull with StringLiteral");
    check(meet_fact(field_ref_a, array_ref) == Fact{FactKind::NonNull, 0, 0, 0, 0, 0},
          "meet_fact drops order/length keys when joining FieldId NonNull with bits=0 NonNull");
    check(meet_fact(fresh_rel, array_ref) == Fact{FactKind::NonNull, 0, 0, 0, 0, 0},
          "meet_fact drops order/length keys when joining Fresh with bits=0 NonNull");
    check(meet_fact(str_lit_rel, array_ref) == Fact{FactKind::NonNull, 0, 0, 0, 0, 2},
          "meet_fact preserves shared order_key across StringLiteral and bits=0 NonNull");

    // BelowUnsigned narrows soundly across ConvU1/ConvU2/ConvI1/ConvI2/ConvI4.
    check(fold(Op::ConvU2, Fact{FactKind::BelowUnsigned, 256}) == Fact{FactKind::BelowUnsigned, 256} &&
          fold(Op::ConvU2, Fact{FactKind::BelowUnsigned, 100000}) == Fact{FactKind::BelowUnsigned, 0x10000u} &&
          fold(Op::ConvU1, Fact{FactKind::BelowUnsigned, 1000}) == Fact{FactKind::BelowUnsigned, 0x100u} &&
          fold(Op::ConvU1, Fact{FactKind::BelowUnsigned, 1}) == i32(0) &&
          fold(Op::ConvI1, Fact{FactKind::BelowUnsigned, 128}) == Fact{FactKind::BelowUnsigned, 128} &&
          fold(Op::ConvI1, Fact{FactKind::BelowUnsigned, 129}) == Fact{} &&
          fold(Op::ConvI2, Fact{FactKind::BelowUnsigned, 0x8000u}) == Fact{FactKind::BelowUnsigned, 0x8000u} &&
          fold(Op::ConvI2, Fact{FactKind::BelowUnsigned, 0x8001u}) == Fact{} &&
          fold(Op::ConvI4, Fact{FactKind::BelowUnsigned, 256}) == Fact{FactKind::BelowUnsigned, 256},
          "BelowUnsigned narrow conversions");
    check(fold(Op::ConvU1, Fact{}) == Fact{FactKind::BelowUnsigned, 0x100u} &&
          fold(Op::ConvU2, Fact{}) == Fact{FactKind::BelowUnsigned, 0x10000u} &&
          fold(Op::ConvU1, nonnegative) == Fact{FactKind::BelowUnsigned, 0x100u} &&
          fold(Op::ConvU2, Fact{FactKind::I32AtLeast, 0x80000000u}) == Fact{FactKind::BelowUnsigned, 0x10000u} &&
          fold(Op::ConvU1, Fact{FactKind::NonNull}) == Fact{} &&
          fold(Op::ConvU2, Fact{FactKind::Type, 5}) == Fact{},
          "ConvU1/ConvU2 scalar bounds and reference refusal");

    // fold(Clt/Cgt/Ceq) on intervals without order_key (e.g. Int32.IsNegative).
    check(fold(Op::Clt, nonnegative, i32(0)) == i32(0) &&
          fold(Op::Clt, meet_fact(nonnegative, negative), i32(0)) == Fact{},
          "interval clt folding");

    // Unsigned bitwise range proofs: ShrUn, And, Xor, Or (+ strict negatives).
    constexpr Fact missing{};
    constexpr Fact below32{FactKind::BelowUnsigned, 32};
    constexpr Fact below64{FactKind::BelowUnsigned, 64};
    check(fold(Op::ShrUn, missing, i32(27)) == below32 &&
          fold(Op::ShrUn, missing, i32(1)) == Fact{FactKind::BelowUnsigned, 0x80000000u} &&
          fold(Op::ShrUn, missing, i32(31)) == Fact{FactKind::BelowUnsigned, 2} &&
          fold(Op::ShrUn, below64, i32(2)) == Fact{FactKind::BelowUnsigned, 16} &&
          fold(Op::ShrUn, Fact{FactKind::BelowUnsigned, 4}, i32(2)) == i32(0) &&
          fold(Op::ShrUn, below32, i32(0)) == below32 &&
          fold(Op::ShrUn, only_zero, i32(0)) == i32(0),
          "ShrUn BelowUnsigned range bounds");
    check(fold(Op::ShrUn, missing, i32(0)) == missing &&
          fold(Op::ShrUn, missing, i32(32)) == missing &&
          fold(Op::ShrUn, missing, i32(59)) == missing &&
          fold(Op::ShrUn, native(100), i32(2)) == missing &&
          fold(Op::ShrUn, missing, missing) == missing,
          "ShrUn conservative negatives");

    check(fold(Op::And, missing, i32(31)) == below32 &&
          fold(Op::And, i32(31), missing) == below32 &&
          fold(Op::And, missing, i32(0x7fffffffu)) == Fact{FactKind::BelowUnsigned, 0x80000000u} &&
          fold(Op::And, Fact{FactKind::BelowUnsigned, 16}, i32(31)) == Fact{FactKind::BelowUnsigned, 16} &&
          fold(Op::And, below64, i32(31)) == below32 &&
          fold(Op::And, i32(31), below64) == below32 &&
          fold(Op::And, below32, Fact{FactKind::BelowUnsigned, 10}) == Fact{FactKind::BelowUnsigned, 10} &&
          fold(Op::And, below32, i32(0)) == i32(0) &&
          fold(Op::And, below32, i32(0xffffffffu)) == below32,
          "And BelowUnsigned range bounds");
    check(fold(Op::And, missing, i32(0)) == missing &&
          fold(Op::And, i32(0), missing) == missing &&
          fold(Op::And, missing, i32(0x80000000u)) == missing &&
          fold(Op::And, missing, i32(0xffffffffu)) == missing &&
          fold(Op::And, native(10), i32(31)) == missing,
          "And conservative negatives");

    check(fold(Op::Xor, i32(31), below32) == below32 &&
          fold(Op::Xor, below32, i32(31)) == below32 &&
          fold(Op::Xor, i32(63), below64) == below64 &&
          fold(Op::Or, below5, i32(2)) == Fact{FactKind::BelowUnsigned, 8} &&
          fold(Op::Xor, only_zero, i32(0)) == i32(0),
          "Xor/Or BelowUnsigned range bounds");
    check(fold(Op::Xor, below32, missing) == missing &&
          fold(Op::Xor, below32, i32(0x80000000u)) == missing &&
          fold(Op::Xor, Fact{FactKind::BelowUnsigned, 0x80000001u}, i32(1)) == missing &&
          fold(Op::Or, below32, missing) == missing,
          "Xor/Or conservative negatives");
}

void cfg_length_refinement() {
    using novaclr::il::Code;
    using novaclr::il::Decoded;
    using novaclr::il::LengthSource;
    using novaclr::il::refine_field_arguments;
    using novaclr::ir::CheckedMethod;
    using novaclr::ir::Kind;
    using novaclr::ir::ManagedOp;
    using novaclr::ir::ManagedSite;
    using novaclr::ir::ValueType;

    static constexpr uint32_t str_len_field = 77;
    static constexpr uint32_t get_len_sym = 101;
    static constexpr uint32_t get_chars_sym = 102;
    static constexpr uint32_t mut_get_len_sym = 103;
    static constexpr uint32_t mut_len_field = 88;
    static constexpr uint32_t side_effect_sym = 104;

    const auto query = [](void*, const ManagedSite& site) -> std::optional<LengthSource> {
        if (site.op == ManagedOp::ArrayLength) return LengthSource{0, true, true};
        if (site.op == ManagedOp::CallVirt && site.binding.symbol == get_len_sym) {
            return LengthSource{str_len_field, true, true};
        }
        if (site.op == ManagedOp::CallVirt && site.binding.symbol == mut_get_len_sym) {
            return LengthSource{mut_len_field, false, false};
        }
        return std::nullopt;
    };

    const auto make_get_len = [](uint32_t il, uint32_t slot, uint32_t sym = get_len_sym) {
        ManagedSite s{};
        s.op = ManagedOp::CallVirt;
        s.il_offset = il;
        s.source = slot;
        s.count = 1;
        s.destination = slot;
        s.result = {Kind::I32, 8};
        s.binding.symbol = sym;
        s.binding.owner = {Kind::Ref, 14};
        s.binding.value = {Kind::I32, 8};
        s.input_facts = {{}};
        return s;
    };
    const auto make_get_chars = [](uint32_t il, uint32_t base_slot) {
        ManagedSite s{};
        s.op = ManagedOp::CallVirt;
        s.il_offset = il;
        s.source = base_slot;
        s.count = 2;
        s.destination = base_slot;
        s.result = {Kind::I32, 3};
        s.binding.symbol = get_chars_sym;
        s.binding.owner = {Kind::Ref, 14};
        s.binding.parameters = {{Kind::I32, 8}};
        s.binding.value = {Kind::I32, 3};
        s.input_facts = {{}, {}};
        return s;
    };
    const auto make_copy = [](uint32_t il, uint32_t src, uint32_t dst) {
        ManagedSite s{};
        s.op = ManagedOp::Copy;
        s.il_offset = il;
        s.source = src;
        s.count = 1;
        s.destination = dst;
        s.result = {Kind::Ref, 14};
        return s;
    };

    // 1. Release MessageUnit shape: ldarg.0; ldloc.0; callvirt get_Length; blt.un IL_call;
    //    ldc.i4 -1; ret; IL_call: ldloc.0; ldarg.0; callvirt get_Chars; ret
    {
        // arg0 = index (slot 0), loc0 = text (slot 1), stack = slots 2, 3
        std::vector<Decoded> code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::Ldloc, 1, 0, 2, 0, {}, {}}, {Code::Callvirt, 2, get_len_sym, 7, 0, {}, {}},
            {Code::BltUn, 7, 11, 9, 0, {}, {}}, {Code::LdcI4, 9, UINT32_MAX, 10, 0, {}, {}}, {Code::Ret, 10, 0, 11, 0, {}, {}},
            {Code::Ldloc, 11, 0, 12, 0, {}, {}}, {Code::Ldarg, 12, 0, 13, 0, {}, {}}, {Code::Callvirt, 13, get_chars_sym, 18, 0, {}, {}},
            {Code::Ret, 18, 0, 19, 0, {}, {}}
        };
        CheckedMethod m{};
        m.argument_count = 1; m.local_count = 1; m.slot_count = 4;
        m.sites = {make_copy(1, 1, 3), make_get_len(2, 3), make_copy(11, 1, 2), make_get_chars(13, 2)};
        m.instructions = {
            {Op::Move, 2, 0, 0, 0}, {Op::Managed, 1, 0, 1, 1}, {Op::Managed, 3, 1, 1, 2},
            {Op::BltUn, 2, 3, 6, 7},
            {Op::ConstI32, 2, UINT32_MAX, 0, 9}, {Op::Ret, 2, 0, 0, 10},
            {Op::Managed, 1, 2, 1, 11}, {Op::Move, 3, 0, 0, 12}, {Op::Managed, 2, 3, 2, 13},
            {Op::Ret, 2, 0, 0, 18}
        };
        m.blocks = {{0, 4, 0}, {4, 2, 0}, {6, 4, 0}};
        refine_field_arguments(code, m, true, nullptr, query);
        const auto& facts = m.sites[3].input_facts;
        check(facts[0] == Fact{FactKind::NonNull, str_len_field, 0, 0, 0, 2} &&
              facts[1] == Fact{FactKind::I32AtLeast, 0, 0, 0, 0, 1},
              "Release blt.un taken-edge length relation");
    }

    // 2. Debug MessageUnit shape: clt.un; ldc.i4.0; ceq; stloc.1; ldloc.1; brfalse IL_call
    {
        // arg0=0, loc0(text)=1, loc1(flag)=2, stack=3,4
        std::vector<Decoded> code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::Ldloc, 1, 0, 2, 0, {}, {}}, {Code::Callvirt, 2, get_len_sym, 7, 0, {}, {}},
            {Code::CltUn, 7, 0, 9, 0, {}, {}}, {Code::LdcI4, 9, 0, 10, 0, {}, {}}, {Code::Ceq, 10, 0, 12, 0, {}, {}},
            {Code::Stloc, 12, 1, 13, 0, {}, {}}, {Code::Ldloc, 13, 1, 14, 0, {}, {}}, {Code::Brfalse, 14, 18, 16, 0, {}, {}},
            {Code::LdcI4, 16, UINT32_MAX, 17, 0, {}, {}}, {Code::Ret, 17, 0, 18, 0, {}, {}},
            {Code::Ldloc, 18, 0, 19, 0, {}, {}}, {Code::Ldarg, 19, 0, 20, 0, {}, {}}, {Code::Callvirt, 20, get_chars_sym, 25, 0, {}, {}},
            {Code::Ret, 25, 0, 26, 0, {}, {}}
        };
        CheckedMethod m{};
        m.argument_count = 1; m.local_count = 2; m.slot_count = 5;
        m.sites = {make_copy(1, 1, 4), make_get_len(2, 4), make_copy(18, 1, 3), make_get_chars(20, 3)};
        m.instructions = {
            {Op::Move, 3, 0, 0, 0}, {Op::Managed, 1, 0, 1, 1}, {Op::Managed, 4, 1, 1, 2},
            {Op::CltUn, 3, 3, 4, 7}, {Op::ConstI32, 4, 0, 0, 9}, {Op::Ceq, 3, 3, 4, 10},
            {Op::Move, 2, 3, 0, 12}, {Op::Move, 3, 2, 0, 13}, {Op::Brfalse, 3, 0, 11, 14},
            {Op::ConstI32, 3, UINT32_MAX, 0, 16}, {Op::Ret, 3, 0, 0, 17},
            {Op::Managed, 1, 2, 1, 18}, {Op::Move, 4, 0, 0, 19}, {Op::Managed, 3, 3, 2, 20},
            {Op::Ret, 3, 0, 0, 25}
        };
        m.blocks = {{0, 9, 0}, {9, 2, 0}, {11, 4, 0}};
        refine_field_arguments(code, m, true, nullptr, query);
        const auto& facts = m.sites[3].input_facts;
        check(facts[0] == Fact{FactKind::NonNull, str_len_field, 0, 0, 0, 2} &&
              facts[1] == Fact{FactKind::I32AtLeast, 0, 0, 0, 0, 1},
              "Debug clt.un + ceq 0 + stloc + brfalse length relation");
    }

    // 3. Negative: rebinding index via starg after check MUST invalidate!
    {
        std::vector<Decoded> code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::Ldloc, 1, 0, 2, 0, {}, {}}, {Code::Callvirt, 2, get_len_sym, 7, 0, {}, {}},
            {Code::BltUn, 7, 11, 9, 0, {}, {}}, {Code::LdcI4, 9, UINT32_MAX, 10, 0, {}, {}}, {Code::Ret, 10, 0, 11, 0, {}, {}},
            {Code::LdcI4, 11, 99, 12, 0, {}, {}}, {Code::Starg, 12, 0, 13, 0, {}, {}},
            {Code::Ldloc, 13, 0, 14, 0, {}, {}}, {Code::Ldarg, 14, 0, 15, 0, {}, {}}, {Code::Callvirt, 15, get_chars_sym, 20, 0, {}, {}},
            {Code::Ret, 20, 0, 21, 0, {}, {}}
        };
        CheckedMethod m{};
        m.argument_count = 1; m.local_count = 1; m.slot_count = 4;
        m.sites = {make_copy(1, 1, 3), make_get_len(2, 3), make_copy(13, 1, 2), make_get_chars(15, 2)};
        m.instructions = {
            {Op::Move, 2, 0, 0, 0}, {Op::Managed, 1, 0, 1, 1}, {Op::Managed, 3, 1, 1, 2},
            {Op::BltUn, 2, 3, 6, 7},
            {Op::ConstI32, 2, UINT32_MAX, 0, 9}, {Op::Ret, 2, 0, 0, 10},
            {Op::ConstI32, 2, 99, 0, 11}, {Op::Move, 0, 2, 0, 12},
            {Op::Managed, 1, 2, 1, 13}, {Op::Move, 3, 0, 0, 14}, {Op::Managed, 2, 3, 2, 15},
            {Op::Ret, 2, 0, 0, 20}
        };
        m.blocks = {{0, 4, 0}, {4, 2, 0}, {6, 6, 0}};
        refine_field_arguments(code, m, true, nullptr, query);
        check(!m.sites[3].input_facts[0].order_key && !m.sites[3].input_facts[1].order_key,
              "starg after guard must invalidate length relation");
    }

    // 4. Negative: mutable field with intervening call MUST invalidate!
    {
        ManagedSite side{};
        side.op = ManagedOp::Call;
        side.il_offset = 11;
        side.source = 2;
        side.count = 0;
        side.binding.symbol = side_effect_sym;
        std::vector<Decoded> code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::Ldloc, 1, 0, 2, 0, {}, {}}, {Code::Callvirt, 2, mut_get_len_sym, 7, 0, {}, {}},
            {Code::BltUn, 7, 11, 9, 0, {}, {}}, {Code::LdcI4, 9, UINT32_MAX, 10, 0, {}, {}}, {Code::Ret, 10, 0, 11, 0, {}, {}},
            {Code::Call, 11, side_effect_sym, 16, 0, {}, {}},
            {Code::Ldloc, 16, 0, 17, 0, {}, {}}, {Code::Ldarg, 17, 0, 18, 0, {}, {}}, {Code::Callvirt, 18, get_chars_sym, 23, 0, {}, {}},
            {Code::Ret, 23, 0, 24, 0, {}, {}}
        };
        CheckedMethod m{};
        m.argument_count = 1; m.local_count = 1; m.slot_count = 4;
        m.sites = {make_copy(1, 1, 3), make_get_len(2, 3, mut_get_len_sym), side,
                   make_copy(16, 1, 2), make_get_chars(18, 2)};
        m.instructions = {
            {Op::Move, 2, 0, 0, 0}, {Op::Managed, 1, 0, 1, 1}, {Op::Managed, 3, 1, 1, 2},
            {Op::BltUn, 2, 3, 6, 7},
            {Op::ConstI32, 2, UINT32_MAX, 0, 9}, {Op::Ret, 2, 0, 0, 10},
            {Op::Managed, 2, 2, 0, 11},
            {Op::Managed, 1, 3, 1, 16}, {Op::Move, 3, 0, 0, 17}, {Op::Managed, 2, 4, 2, 18},
            {Op::Ret, 2, 0, 0, 23}
        };
        m.blocks = {{0, 4, 0}, {4, 2, 0}, {6, 5, 0}};
        refine_field_arguments(code, m, true, nullptr, query);
        check(!m.sites[4].input_facts[0].order_key && !m.sites[4].input_facts[1].order_key,
              "call must invalidate non-immutable field length relation");
    }

    // 5. Negative: wrong comparison (<=u instead of <u via bgt.un fallthrough) MUST NOT prove below!
    {
        std::vector<Decoded> code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::Ldloc, 1, 0, 2, 0, {}, {}}, {Code::Callvirt, 2, get_len_sym, 7, 0, {}, {}},
            {Code::BgtUn, 7, 15, 9, 0, {}, {}},
            {Code::Ldloc, 9, 0, 10, 0, {}, {}}, {Code::Ldarg, 10, 0, 11, 0, {}, {}}, {Code::Callvirt, 11, get_chars_sym, 16, 0, {}, {}},
            {Code::Ret, 16, 0, 17, 0, {}, {}}, {Code::LdcI4, 15, UINT32_MAX, 16, 0, {}, {}}, {Code::Ret, 16, 0, 17, 0, {}, {}}
        };
        // Keep il_offsets strictly increasing in code:
        code[8] = {Code::LdcI4, 17, UINT32_MAX, 18, 0, {}, {}};
        code[9] = {Code::Ret, 18, 0, 19, 0, {}, {}};
        code[3].operand = 17;
        CheckedMethod m{};
        m.argument_count = 1; m.local_count = 1; m.slot_count = 4;
        m.sites = {make_copy(1, 1, 3), make_get_len(2, 3), make_copy(9, 1, 2), make_get_chars(11, 2)};
        m.instructions = {
            {Op::Move, 2, 0, 0, 0}, {Op::Managed, 1, 0, 1, 1}, {Op::Managed, 3, 1, 1, 2},
            {Op::BgtUn, 2, 3, 8, 7},
            {Op::Managed, 1, 2, 1, 9}, {Op::Move, 3, 0, 0, 10}, {Op::Managed, 2, 3, 2, 11},
            {Op::Ret, 2, 0, 0, 16},
            {Op::ConstI32, 2, UINT32_MAX, 0, 17}, {Op::Ret, 2, 0, 0, 18}
        };
        m.blocks = {{0, 4, 0}, {4, 4, 0}, {8, 2, 0}};
        refine_field_arguments(code, m, true, nullptr, query);
        check(!m.sites[3].input_facts[0].order_key && !m.sites[3].input_facts[1].order_key,
              "<=u guard must not prove strict <u");
    }

    // 6. Negative: unchecked predecessor merging with checked block MUST kill relation!
    {
        // arg0=index(0), arg1=skip(1), loc0=text(2), stack=3,4
        std::vector<Decoded> code = {
            {Code::Ldarg, 0, 1, 1, 0, {}, {}}, {Code::Brtrue, 1, 14, 3, 0, {}, {}},
            {Code::Ldarg, 3, 0, 4, 0, {}, {}}, {Code::Ldloc, 4, 0, 5, 0, {}, {}}, {Code::Callvirt, 5, get_len_sym, 10, 0, {}, {}},
            {Code::BltUn, 10, 14, 12, 0, {}, {}}, {Code::LdcI4, 12, UINT32_MAX, 13, 0, {}, {}}, {Code::Ret, 13, 0, 14, 0, {}, {}},
            {Code::Ldloc, 14, 0, 15, 0, {}, {}}, {Code::Ldarg, 15, 0, 16, 0, {}, {}}, {Code::Callvirt, 16, get_chars_sym, 21, 0, {}, {}},
            {Code::Ret, 21, 0, 22, 0, {}, {}}
        };
        CheckedMethod m{};
        m.argument_count = 2; m.local_count = 1; m.slot_count = 5;
        m.sites = {make_copy(4, 2, 4), make_get_len(5, 4), make_copy(14, 2, 3), make_get_chars(16, 3)};
        m.instructions = {
            {Op::Move, 3, 1, 0, 0}, {Op::Brtrue, 3, 0, 8, 1},
            {Op::Move, 3, 0, 0, 3}, {Op::Managed, 2, 0, 1, 4}, {Op::Managed, 4, 1, 1, 5},
            {Op::BltUn, 3, 4, 8, 10},
            {Op::ConstI32, 3, UINT32_MAX, 0, 12}, {Op::Ret, 3, 0, 0, 13},
            {Op::Managed, 2, 2, 1, 14}, {Op::Move, 4, 0, 0, 15}, {Op::Managed, 3, 3, 2, 16},
            {Op::Ret, 3, 0, 0, 21}
        };
        m.blocks = {{0, 2, 0}, {2, 4, 0}, {6, 2, 0}, {8, 4, 0}};
        refine_field_arguments(code, m, true, nullptr, query);
        check(!m.sites[3].input_facts[0].order_key && !m.sites[3].input_facts[1].order_key,
              "unchecked merge predecessor must kill length relation");
    }

    // 7. Positive: array ldlen + conv.i4 + bge.un fallthrough!
    {
        ManagedSite ldlen{};
        ldlen.op = ManagedOp::ArrayLength;
        ldlen.il_offset = 2;
        ldlen.source = 3;
        ldlen.count = 1;
        ldlen.destination = 3;
        ldlen.result = {Kind::NativeInt, 24};
        std::vector<Decoded> code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::Ldloc, 1, 0, 2, 0, {}, {}}, {Code::Ldlen, 2, 0, 3, 0, {}, {}},
            {Code::ConvI4, 3, 0, 4, 0, {}, {}}, {Code::BgeUn, 4, 15, 6, 0, {}, {}},
            {Code::Ldloc, 6, 0, 7, 0, {}, {}}, {Code::Ldarg, 7, 0, 8, 0, {}, {}}, {Code::Callvirt, 8, get_chars_sym, 13, 0, {}, {}},
            {Code::Ret, 13, 0, 14, 0, {}, {}}, {Code::LdcI4, 15, UINT32_MAX, 16, 0, {}, {}}, {Code::Ret, 16, 0, 17, 0, {}, {}}
        };
        CheckedMethod m{};
        m.argument_count = 1; m.local_count = 1; m.slot_count = 4;
        m.sites = {make_copy(1, 1, 3), ldlen, make_copy(6, 1, 2), make_get_chars(8, 2)};
        m.instructions = {
            {Op::Move, 2, 0, 0, 0}, {Op::Managed, 1, 0, 1, 1}, {Op::Managed, 3, 1, 1, 2},
            {Op::ConvI4, 3, 3, 0, 3}, {Op::BgeUn, 2, 3, 9, 4},
            {Op::Managed, 1, 2, 1, 6}, {Op::Move, 3, 0, 0, 7}, {Op::Managed, 2, 3, 2, 8},
            {Op::Ret, 2, 0, 0, 13},
            {Op::ConstI32, 2, UINT32_MAX, 0, 15}, {Op::Ret, 2, 0, 0, 16}
        };
        m.blocks = {{0, 5, 0}, {5, 4, 0}, {9, 2, 0}};
        refine_field_arguments(code, m, true, nullptr, query);
        const auto& facts = m.sites[3].input_facts;
        check(facts[0] == Fact{FactKind::NonNull, 0, 0, 0, 0, 2} &&
              facts[1] == Fact{FactKind::I32AtLeast, 0, 0, 0, 0, 1},
              "array ldlen + conv.i4 fallthrough length relation");
    }

    // 8. Positive: signed two-step guard (index >= 0 && index < text.Length) + negative without index >= 0.
    {
        std::vector<Decoded> code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::LdcI4, 1, 0, 2, 0, {}, {}}, {Code::Blt, 2, 18, 4, 0, {}, {}},
            {Code::Ldarg, 4, 0, 5, 0, {}, {}}, {Code::Ldloc, 5, 0, 6, 0, {}, {}}, {Code::Callvirt, 6, get_len_sym, 11, 0, {}, {}},
            {Code::Bge, 11, 18, 13, 0, {}, {}},
            {Code::Ldloc, 13, 0, 14, 0, {}, {}}, {Code::Ldarg, 14, 0, 15, 0, {}, {}}, {Code::Callvirt, 15, get_chars_sym, 20, 0, {}, {}},
            {Code::Ret, 20, 0, 21, 0, {}, {}}, {Code::LdcI4, 21, UINT32_MAX, 22, 0, {}, {}}, {Code::Ret, 22, 0, 23, 0, {}, {}}
        };
        code[2].operand = 21;
        code[6].operand = 21;
        CheckedMethod m{};
        m.argument_count = 1; m.local_count = 1; m.slot_count = 4;
        m.sites = {make_copy(5, 1, 3), make_get_len(6, 3), make_copy(13, 1, 2), make_get_chars(15, 2)};
        m.instructions = {
            {Op::Move, 2, 0, 0, 0}, {Op::ConstI32, 3, 0, 0, 1}, {Op::Blt, 2, 3, 11, 2},
            {Op::Move, 2, 0, 0, 4}, {Op::Managed, 1, 0, 1, 5}, {Op::Managed, 3, 1, 1, 6},
            {Op::Bge, 2, 3, 11, 11},
            {Op::Managed, 1, 2, 1, 13}, {Op::Move, 3, 0, 0, 14}, {Op::Managed, 2, 3, 2, 15},
            {Op::Ret, 2, 0, 0, 20},
            {Op::ConstI32, 2, UINT32_MAX, 0, 21}, {Op::Ret, 2, 0, 0, 22}
        };
        m.blocks = {{0, 3, 0}, {3, 4, 0}, {7, 4, 0}, {11, 2, 0}};
        refine_field_arguments(code, m, true, nullptr, query);
        check(m.sites[3].input_facts[0] == Fact{FactKind::NonNull, str_len_field, 0, 0, 0, 2} &&
              m.sites[3].input_facts[1] == Fact{FactKind::I32AtLeast, 0, 0, 0, 0, 1},
              "signed two-step nonnegative + upper bound");

        // Without the index >= 0 check, signed index < len must NOT prove unsigned < len!
        std::vector<Decoded> bad_code(code.begin() + 3, code.end());
        CheckedMethod bad{};
        bad.argument_count = 1; bad.local_count = 1; bad.slot_count = 4;
        bad.sites = {make_copy(5, 1, 3), make_get_len(6, 3), make_copy(13, 1, 2), make_get_chars(15, 2)};
        bad.instructions = {
            {Op::Move, 2, 0, 0, 4}, {Op::Managed, 1, 0, 1, 5}, {Op::Managed, 3, 1, 1, 6},
            {Op::Bge, 2, 3, 8, 11},
            {Op::Managed, 1, 2, 1, 13}, {Op::Move, 3, 0, 0, 14}, {Op::Managed, 2, 3, 2, 15},
            {Op::Ret, 2, 0, 0, 20},
            {Op::ConstI32, 2, UINT32_MAX, 0, 21}, {Op::Ret, 2, 0, 0, 22}
        };
        bad.blocks = {{0, 4, 0}, {4, 4, 0}, {8, 2, 0}};
        refine_field_arguments(bad_code, bad, true, nullptr, query);
        check(!bad.sites[3].input_facts[0].order_key && !bad.sites[3].input_facts[1].order_key,
              "signed < without index >= 0 must not prove unsigned <");
    }

    // 9. Multi-hop entry_facts forwarding through a wrapper + negative on exposed slot.
    {
        // arg0=text(0), arg1=index(1), stack=2,3
        std::vector<Decoded> code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::Ldarg, 1, 1, 2, 0, {}, {}},
            {Code::Callvirt, 2, get_chars_sym, 7, 0, {}, {}}, {Code::Ret, 7, 0, 8, 0, {}, {}}
        };
        CheckedMethod m{};
        m.argument_count = 2; m.local_count = 0; m.slot_count = 4;
        m.sites = {make_copy(0, 0, 2), make_get_chars(2, 2)};
        m.instructions = {
            {Op::Managed, 0, 0, 1, 0}, {Op::Move, 3, 1, 0, 1},
            {Op::Managed, 2, 1, 2, 2}, {Op::Ret, 2, 0, 0, 7}
        };
        m.blocks = {{0, 4, 0}};
        const std::vector<Fact> entry = {
            {FactKind::NonNull, str_len_field, 0, 0, 0, 2},
            {FactKind::I32AtLeast, 0, 0, 0, 0, 1}
        };
        refine_field_arguments(code, m, true, nullptr, query, &entry);
        check(m.sites[1].input_facts[0] == Fact{FactKind::NonNull, str_len_field, 0, 0, 0, 2} &&
              m.sites[1].input_facts[1] == Fact{FactKind::I32AtLeast, 0, 0, 0, 0, 1},
              "wrapper forwards entry length relation");

        // If arg1 has ldarga anywhere in the method, it must not be tracked!
        code.push_back({Code::Ldarga, 8, 1, 10, 0, {}, {}});
        m.sites[1].input_facts = {{}, {}};
        refine_field_arguments(code, m, true, nullptr, query, &entry);
        check(!m.sites[1].input_facts[0].order_key && !m.sites[1].input_facts[1].order_key,
              "exposed arg must not forward length relation");
    }

    // 10. C# Debug short-circuit || merge (`if (index < 0 || index >= text.Length) return -1; return text[index];`)
    //     and negative (wrong short-circuit constant 0 instead of 1).
    {
        // arg0=index(0), loc0=text(1), loc1=bool(2), stack=3,4
        // B0: ldarg.0; ldc.i4.0; blt.s B2
        // B1: ldarg.0; ldloc.0; callvirt get_Length; clt; ldc.i4.0; ceq; br.s B3
        // B2: ldc.i4.1 (falls into B3)
        // B3: stloc.1; ldloc.1; brfalse.s B5
        // B4: ldc.i4.m1; ret
        // B5: ldloc.0; ldarg.0; callvirt get_Chars; ret
        const std::vector<Decoded> code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::LdcI4, 1, 0, 2, 0, {}, {}}, {Code::Blt, 2, 16, 4, 0, {}, {}},
            {Code::Ldarg, 4, 0, 5, 0, {}, {}}, {Code::Ldloc, 5, 0, 6, 0, {}, {}}, {Code::Callvirt, 6, get_len_sym, 11, 0, {}, {}},
            {Code::Clt, 11, 0, 13, 0, {}, {}}, {Code::LdcI4, 13, 0, 14, 0, {}, {}}, {Code::Ceq, 14, 0, 15, 0, {}, {}}, {Code::Br, 15, 17, 16, 0, {}, {}},
            {Code::LdcI4, 16, 1, 17, 0, {}, {}},
            {Code::Stloc, 17, 1, 18, 0, {}, {}}, {Code::Ldloc, 18, 1, 19, 0, {}, {}}, {Code::Brfalse, 19, 23, 21, 0, {}, {}},
            {Code::LdcI4, 21, UINT32_MAX, 22, 0, {}, {}}, {Code::Ret, 22, 0, 23, 0, {}, {}},
            {Code::Ldloc, 23, 0, 24, 0, {}, {}}, {Code::Ldarg, 24, 0, 25, 0, {}, {}}, {Code::Callvirt, 25, get_chars_sym, 30, 0, {}, {}},
            {Code::Ret, 30, 0, 31, 0, {}, {}}
        };
        CheckedMethod m{};
        m.argument_count = 1; m.local_count = 2; m.slot_count = 5;
        m.sites = {make_copy(5, 1, 4), make_get_len(6, 4), make_copy(23, 1, 3), make_get_chars(25, 3)};
        m.instructions = {
            {Op::Move, 3, 0, 0, 0}, {Op::ConstI32, 4, 0, 0, 1}, {Op::Blt, 3, 4, 10, 2},
            {Op::Move, 3, 0, 0, 4}, {Op::Managed, 1, 0, 1, 5}, {Op::Managed, 4, 1, 1, 6},
            {Op::Clt, 3, 3, 4, 11}, {Op::ConstI32, 4, 0, 0, 13}, {Op::Ceq, 3, 3, 4, 14}, {Op::Br, 0, 0, 11, 15},
            {Op::ConstI32, 3, 1, 0, 16},
            {Op::Move, 2, 3, 0, 17}, {Op::Move, 3, 2, 0, 18}, {Op::Brfalse, 3, 0, 16, 19},
            {Op::ConstI32, 3, UINT32_MAX, 0, 21}, {Op::Ret, 3, 0, 0, 22},
            {Op::Managed, 1, 2, 1, 23}, {Op::Move, 4, 0, 0, 24}, {Op::Managed, 3, 3, 2, 25},
            {Op::Ret, 3, 0, 0, 30}
        };
        m.blocks = {{0, 3, 0}, {3, 7, 0}, {10, 1, 0}, {11, 3, 0}, {14, 2, 0}, {16, 4, 0}};
        refine_field_arguments(code, m, true, nullptr, query);
        check(m.sites[3].input_facts[0] == Fact{FactKind::NonNull, str_len_field, 0, 0, 0, 2} &&
              m.sites[3].input_facts[1] == Fact{FactKind::I32AtLeast, 0, 0, 0, 0, 1},
              "debug short-circuit || signed guard proves length relation");

        // Negative: B2 pushes 0 (allowing false branch without upper-bound check!) must NOT prove relation!
        auto bad = m;
        bad.sites[3].input_facts = {{}, {}};
        bad.instructions[10].y = 0; // ldc.i4.0 instead of ldc.i4.1
        refine_field_arguments(code, bad, true, nullptr, query);
        check(!bad.sites[3].input_facts[0].order_key && !bad.sites[3].input_facts[1].order_key,
              "short-circuit constant 0 on || merge must not prove length relation");
    }

    // 11. Length == 1 -> [0] on depth-1 reference field receiver (NumberFormatInfo shape) + negatives.
    {
        static constexpr uint32_t neg_sign_field = 205;
        const auto make_load_ref = [](uint32_t il, uint32_t slot, uint32_t field_id) {
            ManagedSite s{};
            s.op = ManagedOp::LoadField;
            s.il_offset = il;
            s.source = slot;
            s.count = 1;
            s.destination = slot;
            s.result = {Kind::Ref, 14};
            s.binding.symbol = field_id;
            s.binding.owner = {Kind::Ref, 50};
            s.binding.value = {Kind::Ref, 14};
            return s;
        };
        // arg0 = this (0), loc0 = bool (1), stack = 2, 3
        // B0: ldarg.0; ldfld _neg; callvirt get_Length; ldc.i4.1; ceq; stloc.0; ldloc.0 (ConvU1); brfalse B2
        // B1: ldarg.0; ldfld _neg; ldc.i4.0; callvirt get_Chars; ret
        // B2: ldc.i4.0; ret
        const std::vector<Decoded> code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::Ldfld, 1, neg_sign_field, 6, 0, {}, {}},
            {Code::Callvirt, 6, get_len_sym, 11, 0, {}, {}}, {Code::LdcI4, 11, 1, 12, 0, {}, {}},
            {Code::Ceq, 12, 0, 14, 0, {}, {}}, {Code::Stloc, 14, 0, 15, 0, {}, {}},
            {Code::Ldloc, 15, 0, 16, 0, {}, {}}, {Code::Brfalse, 16, 30, 18, 0, {}, {}},
            {Code::Ldarg, 18, 0, 19, 0, {}, {}}, {Code::Ldfld, 19, neg_sign_field, 24, 0, {}, {}},
            {Code::LdcI4, 24, 0, 25, 0, {}, {}}, {Code::Callvirt, 25, get_chars_sym, 30, 0, {}, {}},
            {Code::Ret, 30, 0, 31, 0, {}, {}},
            {Code::LdcI4, 31, 0, 32, 0, {}, {}}, {Code::Ret, 32, 0, 33, 0, {}, {}}
        };
        auto base_code = code;
        base_code[7].operand = 31;
        CheckedMethod m{};
        m.argument_count = 1; m.local_count = 1; m.slot_count = 4;
        m.sites = {
            make_copy(0, 0, 2), make_load_ref(1, 2, neg_sign_field), make_get_len(6, 2),
            make_copy(18, 0, 2), make_load_ref(19, 2, neg_sign_field), make_get_chars(25, 2)
        };
        m.sites[5].input_facts = {{FactKind::MaybeReference, 0, 0, 14}, {FactKind::I32, 0}};
        m.instructions = {
            {Op::Managed, 0, 0, 1, 0}, {Op::Managed, 2, 1, 1, 1},
            {Op::Managed, 2, 2, 1, 6}, {Op::ConstI32, 3, 1, 0, 11},
            {Op::Ceq, 2, 2, 3, 12}, {Op::Move, 1, 2, 0, 14},
            {Op::ConvU1, 2, 1, 0, 15}, {Op::Brfalse, 2, 0, 13, 16},
            {Op::Managed, 0, 3, 1, 18}, {Op::Managed, 2, 4, 1, 19},
            {Op::ConstI32, 3, 0, 0, 24}, {Op::Managed, 2, 5, 2, 25},
            {Op::Ret, 2, 0, 0, 30},
            {Op::ConstI32, 2, 0, 0, 31}, {Op::Ret, 2, 0, 0, 32}
        };
        m.blocks = {{0, 8, 0}, {8, 5, 0}, {13, 2, 0}};
        refine_field_arguments(base_code, m, true, nullptr, query);
        check(m.sites[5].input_facts[0] == Fact{FactKind::NonNull, str_len_field, 0, 14, 0, 2} &&
              m.sites[5].input_facts[1] == Fact{FactKind::I32, 0, 0, 0, 0, 1},
              "Length == 1 -> [0] on depth-1 ref field must prove bounds");

        // Negative 1: index == 1 on Length == 1 must NOT prove bounds!
        auto bad_idx = m;
        bad_idx.sites[5].input_facts = {{FactKind::MaybeReference, 0, 0, 14}, {FactKind::I32, 1}};
        bad_idx.instructions[10].y = 1;
        refine_field_arguments(base_code, bad_idx, true, nullptr, query);
        check(!bad_idx.sites[5].input_facts[0].order_key && !bad_idx.sites[5].input_facts[1].order_key,
              "index 1 on Length == 1 must not prove bounds");

        // Negative 2: Length == 0 must NOT prove [0]!
        auto bad_zero = m;
        bad_zero.sites[5].input_facts = {{FactKind::MaybeReference, 0, 0, 14}, {FactKind::I32, 0}};
        bad_zero.instructions[3].y = 0;
        refine_field_arguments(base_code, bad_zero, true, nullptr, query);
        check(!bad_zero.sites[5].input_facts[0].order_key && !bad_zero.sites[5].input_facts[1].order_key,
              "Length == 0 must not prove [0]");

        // Negative 3: Length != 1 (brtrue instead of brfalse) must NOT prove [0]!
        auto bad_ne = m;
        bad_ne.sites[5].input_facts = {{FactKind::MaybeReference, 0, 0, 14}, {FactKind::I32, 0}};
        bad_ne.instructions[7].op = Op::Brtrue;
        refine_field_arguments(base_code, bad_ne, true, nullptr, query);
        check(!bad_ne.sites[5].input_facts[0].order_key && !bad_ne.sites[5].input_facts[1].order_key,
              "Length != 1 must not prove [0]");

        // Negative 4: intervening side-effecting call invalidates depth-1 ref field!
        ManagedSite effect{};
        effect.op = ManagedOp::Call;
        effect.il_offset = 17;
        effect.source = 2;
        effect.count = 0;
        effect.result = {Kind::Void, 0};
        effect.binding.symbol = side_effect_sym;
        auto bad_call_code = base_code;
        bad_call_code[7].operand = 36;
        bad_call_code.insert(bad_call_code.begin() + 8, {Code::Call, 17, side_effect_sym, 18, 0, {}, {}});
        // Adjust trailing offsets cleanly: use separate clean sequence.
        const std::vector<Decoded> call_code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::Ldfld, 1, neg_sign_field, 6, 0, {}, {}},
            {Code::Callvirt, 6, get_len_sym, 11, 0, {}, {}}, {Code::LdcI4, 11, 1, 12, 0, {}, {}},
            {Code::Ceq, 12, 0, 14, 0, {}, {}}, {Code::Brfalse, 14, 34, 16, 0, {}, {}},
            {Code::Call, 16, side_effect_sym, 21, 0, {}, {}},
            {Code::Ldarg, 21, 0, 22, 0, {}, {}}, {Code::Ldfld, 22, neg_sign_field, 27, 0, {}, {}},
            {Code::LdcI4, 27, 0, 28, 0, {}, {}}, {Code::Callvirt, 28, get_chars_sym, 33, 0, {}, {}},
            {Code::Ret, 33, 0, 34, 0, {}, {}},
            {Code::LdcI4, 34, 0, 35, 0, {}, {}}, {Code::Ret, 35, 0, 36, 0, {}, {}}
        };
        effect.il_offset = 16;
        CheckedMethod bad_call{};
        bad_call.argument_count = 1; bad_call.local_count = 0; bad_call.slot_count = 4;
        bad_call.sites = {
            make_copy(0, 0, 1), make_load_ref(1, 1, neg_sign_field), make_get_len(6, 1),
            effect,
            make_copy(21, 0, 1), make_load_ref(22, 1, neg_sign_field), make_get_chars(28, 1)
        };
        bad_call.sites[6].input_facts = {{FactKind::MaybeReference, 0, 0, 14}, {FactKind::I32, 0}};
        bad_call.instructions = {
            {Op::Managed, 0, 0, 1, 0}, {Op::Managed, 1, 1, 1, 1},
            {Op::Managed, 1, 2, 1, 6}, {Op::ConstI32, 2, 1, 0, 11},
            {Op::Ceq, 1, 1, 2, 12}, {Op::Brfalse, 1, 0, 12, 14},
            {Op::Managed, 1, 3, 0, 16},
            {Op::Managed, 0, 4, 1, 21}, {Op::Managed, 1, 5, 1, 22},
            {Op::ConstI32, 2, 0, 0, 27}, {Op::Managed, 1, 6, 2, 28},
            {Op::Ret, 1, 0, 0, 33},
            {Op::ConstI32, 1, 0, 0, 34}, {Op::Ret, 1, 0, 0, 35}
        };
        bad_call.blocks = {{0, 6, 0}, {6, 6, 0}, {12, 2, 0}};
        refine_field_arguments(call_code, bad_call, true, nullptr, query);
        check(!bad_call.sites[6].input_facts[0].order_key && !bad_call.sites[6].input_facts[1].order_key,
              "intervening call must invalidate depth-1 ref field Length == 1 fact");

        // Positive: intervening pure read-only AddressLoad preserves depth-1 ref field Length == 1 fact.
        CheckedMethod ro_load = bad_call;
        ro_load.sites[3] = {};
        ro_load.sites[3].op = ManagedOp::AddressLoad;
        ro_load.sites[3].source = 1;
        ro_load.sites[3].destination = 1;
        ro_load.sites[3].count = 1;
        ro_load.sites[3].result = {Kind::I32, 0};
        ro_load.sites[3].il_offset = 16;
        ro_load.sites[6].input_facts = {{FactKind::MaybeReference, 0, 0, 14}, {FactKind::I32, 0}};
        refine_field_arguments(call_code, ro_load, true, nullptr, query);
        check(ro_load.sites[6].input_facts[0] == Fact{FactKind::NonNull, str_len_field, 0, 14, 0, 2} &&
              ro_load.sites[6].input_facts[1] == Fact{FactKind::I32, 0, 0, 0, 0, 1},
              "intervening AddressLoad must preserve depth-1 ref field Length == 1 fact");
    }

    // 12. Reverse countdown loop (`for (int i = s.Length - 1; i >= 0; i--) s[i]`) + negatives.
    {
        // arg0 = s (0), loc0 = i (1), stack = 2, 3
        // B0: ldarg.0; callvirt get_Length; ldc.i4.1; sub; stloc.0; br B2
        // B1: ldarg.0; ldloc.0; callvirt get_Chars; pop; ldloc.0; ldc.i4.1; sub; stloc.0
        // B2: ldloc.0; ldc.i4.0; bge B1
        // B3: ldc.i4.0; ret
        const std::vector<Decoded> code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::Callvirt, 1, get_len_sym, 6, 0, {}, {}}, {Code::LdcI4, 6, 1, 7, 0, {}, {}},
            {Code::Sub, 7, 0, 8, 0, {}, {}}, {Code::Stloc, 8, 0, 9, 0, {}, {}}, {Code::Br, 9, 24, 11, 0, {}, {}},
            {Code::Ldarg, 11, 0, 12, 0, {}, {}}, {Code::Ldloc, 12, 0, 13, 0, {}, {}}, {Code::Callvirt, 13, get_chars_sym, 18, 0, {}, {}},
            {Code::Pop, 18, 0, 19, 0, {}, {}}, {Code::Ldloc, 19, 0, 20, 0, {}, {}}, {Code::LdcI4, 20, 1, 21, 0, {}, {}},
            {Code::Sub, 21, 0, 22, 0, {}, {}}, {Code::Stloc, 22, 0, 24, 0, {}, {}},
            {Code::Ldloc, 24, 0, 25, 0, {}, {}}, {Code::LdcI4, 25, 0, 26, 0, {}, {}}, {Code::Bge, 26, 11, 28, 0, {}, {}},
            {Code::LdcI4, 28, 0, 29, 0, {}, {}}, {Code::Ret, 29, 0, 30, 0, {}, {}}
        };
        CheckedMethod m{};
        m.argument_count = 1; m.local_count = 1; m.slot_count = 4;
        m.sites = {make_copy(0, 0, 2), make_get_len(1, 2), make_copy(11, 0, 2), make_get_chars(13, 2)};
        m.instructions = {
            {Op::Managed, 0, 0, 1, 0}, {Op::Managed, 2, 1, 1, 1}, {Op::ConstI32, 3, 1, 0, 6},
            {Op::Sub, 2, 2, 3, 7}, {Op::Move, 1, 2, 0, 8}, {Op::Br, 0, 0, 14, 9},
            {Op::Managed, 0, 2, 1, 11}, {Op::Move, 3, 1, 0, 12}, {Op::Managed, 2, 3, 2, 13},
            {Op::Nop, 0, 0, 0, 18}, {Op::Move, 2, 1, 0, 19}, {Op::ConstI32, 3, 1, 0, 20},
            {Op::Sub, 2, 2, 3, 21}, {Op::Move, 1, 2, 0, 22},
            {Op::Move, 2, 1, 0, 24}, {Op::ConstI32, 3, 0, 0, 25}, {Op::Bge, 2, 3, 6, 26},
            {Op::ConstI32, 2, 0, 0, 28}, {Op::Ret, 2, 0, 0, 29}
        };
        m.blocks = {{0, 6, 0}, {6, 8, 0}, {14, 3, 0}, {17, 2, 0}};
        refine_field_arguments(code, m, true, nullptr, query);
        check(m.sites[3].input_facts[0] == Fact{FactKind::NonNull, str_len_field, 0, 0, 0, 2} &&
              m.sites[3].input_facts[1] == Fact{FactKind::I32AtLeast, 0, 0, 0, 0, 1},
              "reverse countdown loop must prove bounds");

        // Negative 1: wrong lower bound `i >= -1` must NOT prove bounds!
        auto bad_low = m;
        bad_low.sites[3].input_facts = {{}, {}};
        bad_low.instructions[15].y = UINT32_MAX;
        refine_field_arguments(code, bad_low, true, nullptr, query);
        check(!bad_low.sites[3].input_facts[0].order_key && !bad_low.sites[3].input_facts[1].order_key,
              "reverse loop with i >= -1 must not prove bounds");

        // Negative 2: incrementing (`i++`) instead of decrementing breaks signed_below!
        auto bad_inc = m;
        bad_inc.sites[3].input_facts = {{}, {}};
        bad_inc.instructions[12].op = Op::Add;
        refine_field_arguments(code, bad_inc, true, nullptr, query);
        check(!bad_inc.sites[3].input_facts[0].order_key && !bad_inc.sites[3].input_facts[1].order_key,
              "reverse loop with i++ must not prove bounds");
    }

    // 13. Forward step-2 loop: safe when max_value <= INT32_MAX - 1 (String), rejected at INT32_MAX!
    {
        const auto bounded_query = [](void*, const ManagedSite& site) -> std::optional<LengthSource> {
            if (site.op == ManagedOp::CallVirt && site.binding.symbol == get_len_sym) {
                return LengthSource{str_len_field, true, true, 0x3fffffdfu};
            }
            return std::nullopt;
        };
        // arg0 = s (0), loc0 = i (1), stack = 2, 3
        // B0: ldc.i4.0; stloc.0; br B2
        // B1: ldarg.0; ldloc.0; callvirt get_Chars; pop; ldloc.0; ldc.i4.2; add; stloc.0
        // B2: ldloc.0; ldarg.0; callvirt get_Length; blt B1
        // B3: ldc.i4.0; ret
        const std::vector<Decoded> code = {
            {Code::LdcI4, 0, 0, 1, 0, {}, {}}, {Code::Stloc, 1, 0, 2, 0, {}, {}}, {Code::Br, 2, 17, 4, 0, {}, {}},
            {Code::Ldarg, 4, 0, 5, 0, {}, {}}, {Code::Ldloc, 5, 0, 6, 0, {}, {}}, {Code::Callvirt, 6, get_chars_sym, 11, 0, {}, {}},
            {Code::Pop, 11, 0, 12, 0, {}, {}}, {Code::Ldloc, 12, 0, 13, 0, {}, {}}, {Code::LdcI4, 13, 2, 14, 0, {}, {}},
            {Code::Add, 14, 0, 15, 0, {}, {}}, {Code::Stloc, 15, 0, 17, 0, {}, {}},
            {Code::Ldloc, 17, 0, 18, 0, {}, {}}, {Code::Ldarg, 18, 0, 19, 0, {}, {}}, {Code::Callvirt, 19, get_len_sym, 24, 0, {}, {}},
            {Code::Blt, 24, 4, 26, 0, {}, {}},
            {Code::LdcI4, 26, 0, 27, 0, {}, {}}, {Code::Ret, 27, 0, 28, 0, {}, {}}
        };
        CheckedMethod m{};
        m.argument_count = 1; m.local_count = 1; m.slot_count = 4;
        m.sites = {make_copy(4, 0, 2), make_get_chars(6, 2), make_copy(18, 0, 3), make_get_len(19, 3)};
        m.instructions = {
            {Op::ConstI32, 2, 0, 0, 0}, {Op::Move, 1, 2, 0, 1}, {Op::Br, 0, 0, 11, 2},
            {Op::Managed, 0, 0, 1, 4}, {Op::Move, 3, 1, 0, 5}, {Op::Managed, 2, 1, 2, 6},
            {Op::Nop, 0, 0, 0, 11}, {Op::Move, 2, 1, 0, 12}, {Op::ConstI32, 3, 2, 0, 13},
            {Op::Add, 2, 2, 3, 14}, {Op::Move, 1, 2, 0, 15},
            {Op::Move, 2, 1, 0, 17}, {Op::Managed, 0, 2, 1, 18}, {Op::Managed, 3, 3, 1, 19},
            {Op::Blt, 2, 3, 3, 24},
            {Op::ConstI32, 2, 0, 0, 26}, {Op::Ret, 2, 0, 0, 27}
        };
        m.blocks = {{0, 3, 0}, {3, 8, 0}, {11, 4, 0}, {15, 2, 0}};
        refine_field_arguments(code, m, true, nullptr, bounded_query);
        check(m.sites[1].input_facts[0] == Fact{FactKind::NonNull, str_len_field, 0, 0, 0, 2} &&
              m.sites[1].input_facts[1] == Fact{FactKind::I32AtLeast, 0, 0, 0, 0, 1},
              "bounded string step-2 loop must prove bounds");

        // Negative: unbounded INT32_MAX length with step 2 can overflow int32!
        auto bad_step2 = m;
        bad_step2.sites[1].input_facts = {{}, {}};
        refine_field_arguments(code, bad_step2, true, nullptr, query);
        check(!bad_step2.sites[1].input_facts[0].order_key && !bad_step2.sites[1].input_facts[1].order_key,
              "step-2 loop with INT32_MAX upper bound must not assume non-overflow");

        // Positive: step 1 NEVER overflows even at INT32_MAX!
        auto ok_step1 = m;
        ok_step1.sites[1].input_facts = {{}, {}};
        ok_step1.instructions[8].y = 1;
        refine_field_arguments(code, ok_step1, true, nullptr, query);
        check(ok_step1.sites[1].input_facts[0] == Fact{FactKind::NonNull, str_len_field, 0, 0, 0, 2} &&
              ok_step1.sites[1].input_facts[1] == Fact{FactKind::I32AtLeast, 0, 0, 0, 0, 1},
              "step-1 loop at INT32_MAX upper bound must prove bounds");
    }

    // 14. Negative regression (#281 Finding 1): incoming entry_facts with signed user field != 0
    //     (e.g. box.Count = -1 and i = INT32_MAX, so (uint)i < (uint)box.Count) MUST NOT infer
    //     that i + 1 is nonnegative (it wraps to INT32_MIN)!
    {
        // arg0 = box (0), arg1 = i (1), loc0 = j (2), stack = 3, 4
        // ldarg.1; ldc.i4.1; add; stloc.0; ldarg.0; ldloc.0; callvirt get_Chars; ret
        const std::vector<Decoded> code = {
            {Code::Ldarg, 0, 1, 1, 0, {}, {}}, {Code::LdcI4, 1, 1, 2, 0, {}, {}}, {Code::Add, 2, 0, 3, 0, {}, {}},
            {Code::Stloc, 3, 0, 4, 0, {}, {}}, {Code::Ldarg, 4, 0, 5, 0, {}, {}}, {Code::Ldloc, 5, 0, 6, 0, {}, {}},
            {Code::Callvirt, 6, get_chars_sym, 11, 0, {}, {}}, {Code::Ret, 11, 0, 12, 0, {}, {}}
        };
        CheckedMethod m{};
        m.argument_count = 2; m.local_count = 1; m.slot_count = 5;
        m.sites = {make_copy(4, 0, 3), make_get_chars(6, 3)};
        m.instructions = {
            {Op::Move, 3, 1, 0, 0}, {Op::ConstI32, 4, 1, 0, 1}, {Op::Add, 3, 3, 4, 2},
            {Op::Move, 2, 3, 0, 3}, {Op::Managed, 0, 0, 1, 4}, {Op::Move, 4, 2, 0, 5},
            {Op::Managed, 3, 1, 2, 6}, {Op::Ret, 3, 0, 0, 11}
        };
        m.blocks = {{0, 8, 0}};
        const std::vector<Fact> entry = {
            {FactKind::NonNull, mut_len_field, 0, 0, 0, 2},
            {FactKind::I32, INT32_MAX, 0, 0, 0, 1}
        };
        refine_field_arguments(code, m, true, nullptr, query, &entry);
        check(m.sites[1].input_facts[1].kind == FactKind::Unknown,
              "signed field != 0 entry relation must not prove i + 1 nonnegative");

        // Contrast: array length (field == 0) IS guaranteed nonnegative (<= INT32_MAX),
        // so i < array.Length with i >= 0 DOES prove i + 1 >= 0!
        auto arr_ok = m;
        arr_ok.sites[1].input_facts = {{}, {}};
        const std::vector<Fact> arr_entry = {
            {FactKind::NonNull, 0, 0, 0, 0, 2},
            {FactKind::I32AtLeast, 0, 0, 0, 0, 1}
        };
        refine_field_arguments(code, arr_ok, true, nullptr, query, &arr_entry);
        check(arr_ok.sites[1].input_facts[1] == Fact{FactKind::I32AtLeast, 0},
              "array length entry relation proves i + 1 nonnegative");
    }

    // 15. NewObject constructor argument propagation (e.g. guarded `if (n >= 0) new Span(ptr, n)`).
    {
        // arg0 = ptr (0), arg1 = n (1), stack = 2, 3
        // B0: ldarg.1; ldc.i4.0; blt B2
        // B1: ldarg.0; ldarg.1; newobj Span::.ctor(void*, int32); pop; ldc.i4.1; ret
        // B2: ldc.i4.0; ret
        ManagedSite ctor{};
        ctor.op = ManagedOp::NewObject;
        ctor.il_offset = 6;
        ctor.source = 2;
        ctor.count = 2;
        ctor.destination = 2;
        ctor.result = {Kind::Value, 90};
        ctor.binding.symbol = 900;
        ctor.binding.constructor = true;
        ctor.binding.owner = {Kind::Value, 90};
        ctor.binding.parameters = {{Kind::ByRef, 8}, {Kind::I32, 8}};
        ctor.binding.value = {Kind::Value, 90};
        ctor.input_facts = {{}, {}};
        const std::vector<Decoded> code = {
            {Code::Ldarg, 0, 1, 1, 0, {}, {}}, {Code::LdcI4, 1, 0, 2, 0, {}, {}}, {Code::Blt, 2, 14, 4, 0, {}, {}},
            {Code::Ldarg, 4, 0, 5, 0, {}, {}}, {Code::Ldarg, 5, 1, 6, 0, {}, {}}, {Code::Newobj, 6, 900, 11, 0, {}, {}},
            {Code::Pop, 11, 0, 12, 0, {}, {}}, {Code::LdcI4, 12, 1, 13, 0, {}, {}}, {Code::Ret, 13, 0, 14, 0, {}, {}},
            {Code::LdcI4, 14, 0, 15, 0, {}, {}}, {Code::Ret, 15, 0, 16, 0, {}, {}}
        };
        CheckedMethod m{};
        m.argument_count = 2; m.local_count = 0; m.slot_count = 4;
        m.sites = {make_copy(4, 0, 2), ctor};
        m.instructions = {
            {Op::Move, 2, 1, 0, 0}, {Op::ConstI32, 3, 0, 0, 1}, {Op::Blt, 2, 3, 9, 2},
            {Op::Managed, 0, 0, 1, 4}, {Op::Move, 3, 1, 0, 5}, {Op::Managed, 2, 1, 2, 6},
            {Op::Nop, 0, 0, 0, 11}, {Op::ConstI32, 2, 1, 0, 12}, {Op::Ret, 2, 0, 0, 13},
            {Op::ConstI32, 2, 0, 0, 14}, {Op::Ret, 2, 0, 0, 15}
        };
        m.blocks = {{0, 3, 0}, {3, 6, 0}, {9, 2, 0}};
        refine_field_arguments(code, m, true, nullptr, query);
        check(m.sites[1].input_facts[1] == Fact{FactKind::I32AtLeast, 0},
              "guarded NewObject must receive nonnegative argument fact");

        // Negative: unguarded branch (bge instead of blt -> n < 0 on fallthrough) must NOT propagate I32AtLeast(0).
        auto bad = m;
        bad.sites[1].input_facts = {{}, {}};
        bad.instructions[2].op = Op::Bge;
        refine_field_arguments(code, bad, true, nullptr, query);
        check(bad.sites[1].input_facts[1].kind == FactKind::Unknown,
              "unguarded NewObject must not receive nonnegative argument fact");
    }

    // 16. `if (s.Length != 0) s[s.Length - 1]` (direct SubLenConst + stloc) + strict negatives.
    {
        // arg0 = s (0), stack = 1, 2, 3
        // B0: ldarg.0; callvirt get_Length; brfalse B2
        // B1: ldarg.0; dup; callvirt get_Length; ldc.i4.1; sub; callvirt get_Chars; ret
        // B2: ldc.i4.0; ret
        const std::vector<Decoded> code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::Callvirt, 1, get_len_sym, 6, 0, {}, {}}, {Code::Brfalse, 6, 20, 8, 0, {}, {}},
            {Code::Ldarg, 8, 0, 9, 0, {}, {}}, {Code::Dup, 9, 0, 10, 0, {}, {}}, {Code::Callvirt, 10, get_len_sym, 15, 0, {}, {}},
            {Code::LdcI4, 15, 1, 16, 0, {}, {}}, {Code::Sub, 16, 0, 17, 0, {}, {}}, {Code::Callvirt, 17, get_chars_sym, 22, 0, {}, {}},
            {Code::Ret, 22, 0, 23, 0, {}, {}},
            {Code::LdcI4, 23, 0, 24, 0, {}, {}}, {Code::Ret, 24, 0, 25, 0, {}, {}}
        };
        CheckedMethod m{};
        m.argument_count = 1; m.local_count = 0; m.slot_count = 4;
        m.sites = {make_copy(0, 0, 1), make_get_len(1, 1),
                   make_copy(8, 0, 1), make_get_len(10, 2), make_get_chars(17, 1)};
        m.instructions = {
            {Op::Managed, 0, 0, 1, 0}, {Op::Managed, 1, 1, 1, 1}, {Op::Brfalse, 1, 0, 10, 6},
            {Op::Managed, 0, 2, 1, 8}, {Op::Move, 2, 1, 0, 9}, {Op::Managed, 2, 3, 1, 10},
            {Op::ConstI32, 3, 1, 0, 15}, {Op::Sub, 2, 2, 3, 16}, {Op::Managed, 1, 4, 2, 17},
            {Op::Ret, 1, 0, 0, 22},
            {Op::ConstI32, 1, 0, 0, 23}, {Op::Ret, 1, 0, 0, 24}
        };
        m.blocks = {{0, 3, 0}, {3, 7, 0}, {10, 2, 0}};
        refine_field_arguments(code, m, true, nullptr, query);
        check(m.sites[4].input_facts[0] == Fact{FactKind::NonNull, str_len_field, 0, 0, 0, 2} &&
              m.sites[4].input_facts[1] == Fact{FactKind::I32AtLeast, 0, 0, 0, 0, 1},
              "if (s.Length != 0) s[s.Length - 1] must prove bounds");

        // Negative 1: s[s.Length - 2] when only s.Length != 0 (min_len == 1 < 2) must NOT prove bounds.
        auto bad_k = m;
        bad_k.sites[4].input_facts = {{}, {}};
        bad_k.instructions[6].y = 2;
        refine_field_arguments(code, bad_k, true, nullptr, query);
        check(!bad_k.sites[4].input_facts[0].order_key && !bad_k.sites[4].input_facts[1].order_key,
              "s.Length != 0 must not prove s[s.Length - 2]");

        // Negative 2: brtrue (s.Length == 0 on fallthrough) must NOT prove bounds.
        auto bad_br = m;
        bad_br.sites[4].input_facts = {{}, {}};
        bad_br.instructions[2].op = Op::Brtrue;
        refine_field_arguments(code, bad_br, true, nullptr, query);
        check(!bad_br.sites[4].input_facts[0].order_key && !bad_br.sites[4].input_facts[1].order_key,
              "s.Length == 0 fallthrough must not prove s[s.Length - 1]");

        // Negative 3: signed field (nonnegative == false) with `f != 0` could be -1 -> f - 1 == -2!
        const auto signed_query = [](void*, const ManagedSite& site) -> std::optional<LengthSource> {
            if (site.op == ManagedOp::CallVirt && site.binding.symbol == get_len_sym) {
                return LengthSource{str_len_field, true, false, INT32_MAX};
            }
            return std::nullopt;
        };
        auto bad_signed = m;
        bad_signed.sites[4].input_facts = {{}, {}};
        refine_field_arguments(code, bad_signed, true, nullptr, signed_query);
        check(!bad_signed.sites[4].input_facts[0].order_key && !bad_signed.sites[4].input_facts[1].order_key,
              "signed field != 0 must not prove [f - 1]");
    }

    // 17. Reverse countdown bounded by nonnegative variable (`end = s.Length - 1; while (end >= start) { s[end]; end--; }`)
    //     + Debug materialized `clt; ldc.i4.0; ceq; brtrue` + strict negatives.
    {
        // arg0 = s (0), arg1 = start (1), loc0 = end (2), stack = 3, 4
        // B0: ldarg.0; callvirt get_Length; ldc.i4.1; sub; stloc.0; br B2
        // B1: ldarg.0; ldloc.0; callvirt get_Chars; pop; ldloc.0; ldc.i4.1; sub; stloc.0
        // B2: ldloc.0; ldarg.1; bge B1
        // B3: ldc.i4.0; ret
        const std::vector<Decoded> code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::Callvirt, 1, get_len_sym, 6, 0, {}, {}}, {Code::LdcI4, 6, 1, 7, 0, {}, {}},
            {Code::Sub, 7, 0, 8, 0, {}, {}}, {Code::Stloc, 8, 0, 9, 0, {}, {}}, {Code::Br, 9, 24, 11, 0, {}, {}},
            {Code::Ldarg, 11, 0, 12, 0, {}, {}}, {Code::Ldloc, 12, 0, 13, 0, {}, {}}, {Code::Callvirt, 13, get_chars_sym, 18, 0, {}, {}},
            {Code::Pop, 18, 0, 19, 0, {}, {}}, {Code::Ldloc, 19, 0, 20, 0, {}, {}}, {Code::LdcI4, 20, 1, 21, 0, {}, {}},
            {Code::Sub, 21, 0, 22, 0, {}, {}}, {Code::Stloc, 22, 0, 24, 0, {}, {}},
            {Code::Ldloc, 24, 0, 25, 0, {}, {}}, {Code::Ldarg, 25, 1, 26, 0, {}, {}}, {Code::Bge, 26, 11, 28, 0, {}, {}},
            {Code::LdcI4, 28, 0, 29, 0, {}, {}}, {Code::Ret, 29, 0, 30, 0, {}, {}}
        };
        CheckedMethod m{};
        m.argument_count = 2; m.local_count = 1; m.slot_count = 5;
        m.sites = {make_copy(0, 0, 3), make_get_len(1, 3), make_copy(11, 0, 3), make_get_chars(13, 3)};
        m.instructions = {
            {Op::Managed, 0, 0, 1, 0}, {Op::Managed, 3, 1, 1, 1}, {Op::ConstI32, 4, 1, 0, 6},
            {Op::Sub, 3, 3, 4, 7}, {Op::Move, 2, 3, 0, 8}, {Op::Br, 0, 0, 14, 9},
            {Op::Managed, 0, 2, 1, 11}, {Op::Move, 4, 2, 0, 12}, {Op::Managed, 3, 3, 2, 13},
            {Op::Nop, 0, 0, 0, 18}, {Op::Move, 3, 2, 0, 19}, {Op::ConstI32, 4, 1, 0, 20},
            {Op::Sub, 3, 3, 4, 21}, {Op::Move, 2, 3, 0, 22},
            {Op::Move, 3, 2, 0, 24}, {Op::Move, 4, 1, 0, 25}, {Op::Bge, 3, 4, 6, 26},
            {Op::ConstI32, 3, 0, 0, 28}, {Op::Ret, 3, 0, 0, 29}
        };
        m.blocks = {{0, 6, 0}, {6, 8, 0}, {14, 3, 0}, {17, 2, 0}};

        // Positive: start >= 0 at entry -> end >= start >= 0 proves 0 <= end < s.Length!
        const std::vector<Fact> nonneg_start = {{}, {FactKind::I32AtLeast, 0}};
        auto ok = m;
        refine_field_arguments(code, ok, true, nullptr, query, &nonneg_start);
        check(ok.sites[3].input_facts[0] == Fact{FactKind::NonNull, str_len_field, 0, 0, 0, 2} &&
              ok.sites[3].input_facts[1] == Fact{FactKind::I32AtLeast, 0, 0, 0, 0, 1},
              "reverse countdown end >= start (start >= 0) must prove bounds");

        // Negative 1: start unknown (could be -1) must NOT prove bounds!
        auto bad_start = m;
        refine_field_arguments(code, bad_start, true, nullptr, query);
        check(!bad_start.sites[3].input_facts[0].order_key && !bad_start.sites[3].input_facts[1].order_key,
              "reverse countdown end >= unknown start must not prove bounds");

        // Negative 2: unsigned bge.un (`(uint)end >= (uint)start`) allows end == -1 >=u 0 -> must NOT prove!
        auto bad_unsigned = m;
        bad_unsigned.instructions[16].op = Op::BgeUn;
        refine_field_arguments(code, bad_unsigned, true, nullptr, query, &nonneg_start);
        check(!bad_unsigned.sites[3].input_facts[0].order_key && !bad_unsigned.sites[3].input_facts[1].order_key,
              "unsigned bge.un end >=u start must not prove end >= 0");

        // Positive (Debug materialized `clt; ldc.i4.0; ceq; brtrue` for `end >= start`):
        const std::vector<Decoded> dbg_code = {
            {Code::Ldarg, 0, 0, 1, 0, {}, {}}, {Code::Callvirt, 1, get_len_sym, 6, 0, {}, {}}, {Code::LdcI4, 6, 1, 7, 0, {}, {}},
            {Code::Sub, 7, 0, 8, 0, {}, {}}, {Code::Stloc, 8, 0, 9, 0, {}, {}}, {Code::Br, 9, 24, 11, 0, {}, {}},
            {Code::Ldarg, 11, 0, 12, 0, {}, {}}, {Code::Ldloc, 12, 0, 13, 0, {}, {}}, {Code::Callvirt, 13, get_chars_sym, 18, 0, {}, {}},
            {Code::Pop, 18, 0, 19, 0, {}, {}}, {Code::Ldloc, 19, 0, 20, 0, {}, {}}, {Code::LdcI4, 20, 1, 21, 0, {}, {}},
            {Code::Sub, 21, 0, 22, 0, {}, {}}, {Code::Stloc, 22, 0, 24, 0, {}, {}},
            {Code::Ldloc, 24, 0, 25, 0, {}, {}}, {Code::Ldarg, 25, 1, 26, 0, {}, {}}, {Code::Clt, 26, 0, 28, 0, {}, {}},
            {Code::LdcI4, 28, 0, 29, 0, {}, {}}, {Code::Ceq, 29, 0, 31, 0, {}, {}}, {Code::Brtrue, 31, 11, 33, 0, {}, {}},
            {Code::LdcI4, 33, 0, 34, 0, {}, {}}, {Code::Ret, 34, 0, 35, 0, {}, {}}
        };
        CheckedMethod dbg{};
        dbg.argument_count = 2; dbg.local_count = 1; dbg.slot_count = 5;
        dbg.sites = m.sites;
        dbg.instructions = {
            {Op::Managed, 0, 0, 1, 0}, {Op::Managed, 3, 1, 1, 1}, {Op::ConstI32, 4, 1, 0, 6},
            {Op::Sub, 3, 3, 4, 7}, {Op::Move, 2, 3, 0, 8}, {Op::Br, 0, 0, 14, 9},
            {Op::Managed, 0, 2, 1, 11}, {Op::Move, 4, 2, 0, 12}, {Op::Managed, 3, 3, 2, 13},
            {Op::Nop, 0, 0, 0, 18}, {Op::Move, 3, 2, 0, 19}, {Op::ConstI32, 4, 1, 0, 20},
            {Op::Sub, 3, 3, 4, 21}, {Op::Move, 2, 3, 0, 22},
            {Op::Move, 3, 2, 0, 24}, {Op::Move, 4, 1, 0, 25}, {Op::Clt, 3, 3, 4, 26},
            {Op::ConstI32, 4, 0, 0, 28}, {Op::Ceq, 3, 3, 4, 29}, {Op::Brtrue, 3, 0, 6, 31},
            {Op::ConstI32, 3, 0, 0, 33}, {Op::Ret, 3, 0, 0, 34}
        };
        dbg.blocks = {{0, 6, 0}, {6, 8, 0}, {14, 6, 0}, {20, 2, 0}};
        refine_field_arguments(dbg_code, dbg, true, nullptr, query, &nonneg_start);
        check(dbg.sites[3].input_facts[0] == Fact{FactKind::NonNull, str_len_field, 0, 0, 0, 2} &&
              dbg.sites[3].input_facts[1] == Fact{FactKind::I32AtLeast, 0, 0, 0, 0, 1},
              "Debug clt+ceq0+brtrue reverse countdown end >= start (start >= 0) must prove bounds");
    }
}

void exhaustive_meet_lattice() {
    using novaclr::ir::meet_fact;
    using novaclr::ir::valid_below_unsigned;
    using novaclr::ir::widen_fact;
    constexpr uint32_t sign = 0x80000000u;

    std::vector<Fact> universe;
    universe.push_back(Fact{});
    for (const uint32_t v : {0u, 1u, 2u, 3u, 4u, 5u, 7u, 8u, 15u, 16u, 17u, 100u,
                             0x7ffffffeu, 0x7fffffffu, 0x80000000u, 0x80000001u,
                             0x80000005u, 0x90000000u, 0xfffffffdu, 0xfffffffeu, 0xffffffffu}) {
        universe.push_back(i32(v));
    }
    for (const uint32_t lo : {0x80000000u, 0x80000005u, 0xfffffffdu, 0xfffffffeu, 0xffffffffu,
                              0u, 1u, 2u, 3u, 4u, 5u, 15u, 16u, 100u, 0x7fffffffu}) {
        universe.push_back(Fact{FactKind::I32AtLeast, lo});
    }
    for (const uint32_t hi : {1u, 2u, 3u, 4u, 5u, 8u, 15u, 16u, 17u, 100u,
                              0x7fffffffu, 0x80000000u, 0x80000001u, 0x90000000u, 0xffffffffu}) {
        universe.push_back(Fact{FactKind::BelowUnsigned, hi});
    }
    const struct { uint32_t lo, hi; } bounded[] = {
        {1, 3}, {1, 4}, {2, 4}, {1, 5}, {1, 16}, {1, 17}, {1, 101}, {5, 100},
        {0x80000005u, 0x90000000u}, {0xfffffffdu, 0xffffffffu}
    };
    for (const auto& b : bounded) {
        universe.push_back(Fact{FactKind::BelowUnsigned, b.hi, 0, 0, 0, 0, b.lo});
    }

    // Exact symbolic subset check gamma(a) <= gamma(b) over all 2^32 uint32 values.
    struct Range { uint32_t lo, hi; };
    const auto decompose = [&](Fact f) -> std::vector<Range> {
        if (f.kind == FactKind::Unknown) return {{0u, UINT32_MAX}};
        if (f.kind == FactKind::I32) return {{f.bits, f.bits}};
        uint32_t l = 0;
        std::uint64_t u = 0;
        if (f.kind == FactKind::I32AtLeast) {
            l = f.bits;
            u = f.bits < sign ? UINT64_C(0x80000000) : UINT64_C(0x100000000);
        } else if (valid_below_unsigned(f)) {
            l = f.bits <= sign ? f.high_bits : (f.high_bits ? f.high_bits : sign);
            u = f.bits;
        } else {
            return {{0u, UINT32_MAX}};
        }
        std::vector<Range> out;
        const uint32_t lo_pos = l < sign ? l : 0u;
        const uint32_t hi_pos = static_cast<uint32_t>(u - 1u < (sign - 1u) ? u - 1u : (sign - 1u));
        if (lo_pos <= hi_pos) out.push_back({lo_pos, hi_pos});
        if (l >= sign && u > sign) {
            const uint32_t hi_neg = static_cast<uint32_t>(u - 1u < UINT32_MAX ? u - 1u : UINT32_MAX);
            if (l <= hi_neg) {
                if (!out.empty() && l == out.back().hi + 1u) out.back().hi = hi_neg;
                else out.push_back({l, hi_neg});
            }
        }
        return out;
    };
    const auto subset = [&](Fact a, Fact b) -> bool {
        const auto ra = decompose(a);
        const auto rb = decompose(b);
        for (const auto& pa : ra) {
            bool covered = false;
            for (const auto& pb : rb) {
                if (pb.lo <= pa.lo && pa.hi <= pb.hi) {
                    covered = true;
                    break;
                }
            }
            if (!covered) return false;
        }
        return true;
    };

    std::size_t sound_fail = 0, idem_fail = 0, comm_fail = 0, assoc_fail = 0;
    std::size_t mono_fail = 0, sub_weak = 0, osc_fail = 0;
    const std::size_t n = universe.size();

    for (std::size_t i = 0; i < n; ++i) {
        if (!(meet_fact(universe[i], universe[i]) == universe[i])) ++idem_fail;
    }
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < n; ++j) {
            const Fact ab = meet_fact(universe[i], universe[j]);
            const Fact ba = meet_fact(universe[j], universe[i]);
            if (!subset(universe[i], ab) || !subset(universe[j], ab)) ++sound_fail;
            if (!(ab == ba)) ++comm_fail;
            if (subset(universe[i], universe[j]) && !subset(ab, universe[j])) ++sub_weak;
            for (std::size_t k = 0; k < n; ++k) {
                const Fact lhs = meet_fact(ab, universe[k]);
                const Fact rhs = meet_fact(universe[i], meet_fact(universe[j], universe[k]));
                if (!(lhs == rhs)) ++assoc_fail;
            }
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < n; ++j) {
            if (!subset(universe[i], universe[j])) continue;
            for (std::size_t k = 0; k < n; ++k) {
                if (!subset(meet_fact(universe[i], universe[k]), meet_fact(universe[j], universe[k]))) {
                    ++mono_fail;
                }
            }
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        Fact cur = universe[i];
        std::vector<Fact> seen{cur};
        for (std::size_t j = 0; j < n; ++j) {
            const Fact next = meet_fact(cur, universe[j]);
            if (!(next == cur)) {
                for (const auto& prev : seen) {
                    if (prev == next) ++osc_fail;
                }
                seen.push_back(next);
                cur = next;
            }
        }
    }
    check(sound_fail == 0 && idem_fail == 0 && comm_fail == 0 && assoc_fail == 0 &&
          mono_fail == 0 && sub_weak == 0 && osc_fail == 0,
          "exhaustive meet_fact lattice axioms failed");

    // Verify Add(..., 1) loop widening converges in <= 8 steps for both 0-based and 1-based counters.
    for (const uint32_t start : {0u, 1u, 15u}) {
        Fact x = i32(start);
        bool converged = false;
        for (unsigned iter = 0; iter < 8u; ++iter) {
            const Fact step = fold(Op::Add, x, i32(1));
            Fact next = meet_fact(x, step);
            if (iter >= 3u) next = widen_fact(x, next);
            if (next == x) {
                converged = true;
                break;
            }
            x = next;
        }
        check(converged, "loop widening with Add(..., 1) must converge");
    }
}

}  // namespace

int main() {
    wrapping_and_width();
    conservative_evidence();
    bounds();
    exhaustive_meet_lattice();
    cfg_length_refinement();
    std::puts("facts: integer wrapping, exact native widths, unknown values, bounds and CFG relations passed");
    return 0;
}
