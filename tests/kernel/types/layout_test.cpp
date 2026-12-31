#include "types/managed_layout.h"

#include "base/kernel.h"

#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

using novaclr::Error;
using novaclr::Failure;
using novaclr::types::LayoutRule;
using novaclr::types::LayoutTarget;
using novaclr::types::ManagedLayout;
using novaclr::types::StorageKind;
using Offsets = std::vector<std::uint32_t>;

constexpr LayoutTarget x64{8, 8};

void require(bool condition, int line) {
    if (!condition) {
        throw line;
    }
}

template <class Action>
void reject(Error expected, Action action, int line) {
    try {
        action();
    } catch (const Failure& failure) {
        require(failure.code == expected && failure.reason && *failure.reason, line);
        return;
    }
    throw line;
}

void test_managed_sequential() {
    const auto byte = ManagedLayout::primitive(x64, StorageKind::Byte);
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);
    const auto wide = ManagedLayout::primitive(x64, StorageKind::Int64);
    // Independent Windows x64 .NET 10.0.14 observation, kernel-contracts.md T3.
    const auto mixed = ManagedLayout::aggregate(x64, {&byte, &ref, &byte});
    require(mixed.rule() == LayoutRule::Auto && mixed.size_bytes() == 16, __LINE__);
    require(mixed.field_offsets() == Offsets{8, 0, 9}, __LINE__);
    require(mixed.reference_offsets() == Offsets{0} && mixed.array_bytes(2, 32) == 32, __LINE__);

    // DESIGN-019 section 6.1 hand derivations. A managed reference suppresses Pack.
    const auto packed = ManagedLayout::aggregate(x64, {&byte, &ref, &byte}, LayoutRule::Sequential, 1);
    require(packed.size_bytes() == 16 && packed.alignment_bytes() == 8, __LINE__);
    require(packed.field_offsets() == Offsets{8, 0, 9}, __LINE__);
    const auto plain = ManagedLayout::aggregate(x64, {&byte, &wide, &byte});
    require(plain.size_bytes() == 24 && plain.field_offsets() == Offsets{0, 8, 16}, __LINE__);
    const auto tight = ManagedLayout::aggregate(x64, {&byte, &wide, &byte}, LayoutRule::Sequential, 1);
    require(tight.size_bytes() == 10 && tight.alignment_bytes() == 1, __LINE__);
    require(tight.field_offsets() == Offsets{0, 1, 9} && tight.reference_offsets().empty(), __LINE__);
    const auto outer = ManagedLayout::aggregate(x64, {&byte, &mixed});
    require(outer.size_bytes() == 24 && outer.reference_offsets() == Offsets{8}, __LINE__);
    require(outer.size_bytes() + outer.reference_offsets()[0] == 32, __LINE__);
}

ManagedLayout make_record() {
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);
    const auto native_word = ManagedLayout::primitive(x64, StorageKind::NativeInt);
    const auto inner = ManagedLayout::aggregate(x64, {&ref, &ref});
    return ManagedLayout::aggregate(x64, {&inner, &native_word, &ref, &inner, &ref}, LayoutRule::Auto,
                                    0, StorageKind::ObjectData);
}

void test_complete_map() {
    const auto data = make_record(); // no input descriptor survives
    require(data.size_bytes() == 56 && data.kind() == StorageKind::ObjectData, __LINE__);
    require(data.field_offsets() == Offsets{24, 16, 0, 40, 8}, __LINE__);
    require(data.reference_offsets() == Offsets{0, 8, 24, 32, 40, 48}, __LINE__);
    reject(Error::BadArgument, [&] { data.array_bytes(1, 1024); }, __LINE__);
    reject(Error::BadArgument, [&] { ManagedLayout::aggregate(x64, {&data}); }, __LINE__);
    const auto empty = ManagedLayout::aggregate(x64, {});
    require(empty.size_bytes() == 1 && empty.reference_offsets().empty(), __LINE__);
    const auto empty_class = ManagedLayout::aggregate(x64, {}, LayoutRule::Auto, 0, StorageKind::ObjectData);
    require(empty_class.size_bytes() == 0 && empty_class.field_offsets().empty(), __LINE__);
}

void test_inline_array() {
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);
    const auto byte = ManagedLayout::primitive(x64, StorageKind::Byte);
    const auto token = ManagedLayout::primitive(x64, StorageKind::Int16);
    const auto element = ManagedLayout::aggregate(x64, {&byte, &ref, &byte});
    const auto single = ManagedLayout::inline_array(element, 1);
    const auto objects = ManagedLayout::inline_array(ref, 3);
    require(objects.rule() == LayoutRule::Auto && objects.size_bytes() == 24 &&
            objects.field_offsets() == Offsets{0} && objects.reference_offsets() == Offsets{0, 8, 16}, __LINE__);
    require(single.size_bytes() == 16 && single.field_offsets() == Offsets{0}, __LINE__);
    const auto triple = ManagedLayout::inline_array(element, 3);
    require(triple.field_offsets() == Offsets{0} && triple.size_bytes() == 48, __LINE__);
    require(triple.reference_offsets() == Offsets{0, 16, 32}, __LINE__);
    const auto nested = ManagedLayout::aggregate(x64, {&triple, &ref});
    require(nested.reference_offsets() == Offsets{0, 8, 24, 40}, __LINE__);
    require(nested.array_bytes(2, 112) == 112, __LINE__);
    reject(Error::BadImage, [&] { ManagedLayout::inline_array(token, 0); }, __LINE__);
    reject(Error::LimitExceeded, [&] { ManagedLayout::inline_array(token, UINT32_MAX); }, __LINE__);
    reject(Error::LimitExceeded, [&] { ManagedLayout::inline_array(ref, 65536); }, __LINE__);
    const auto large = ManagedLayout::inline_array(token, 32768);
    reject(Error::Unsupported, [&] { large.array_bytes(1, UINT32_MAX); }, __LINE__);
    require(ManagedLayout::inline_array(token, 2).size_bytes() == 4, __LINE__);
}

void test_model32() {
    // Synthetic target parameters, not execution evidence for x86 or Wasm.
    constexpr LayoutTarget narrow{4, 4};
    const auto ref = ManagedLayout::primitive(narrow, StorageKind::Reference);
    const auto num = ManagedLayout::primitive(narrow, StorageKind::Int32);
    const auto byte = ManagedLayout::primitive(narrow, StorageKind::Byte);
    const auto wide = ManagedLayout::primitive(narrow, StorageKind::Int64);
    require(ref.array_bytes(4, 16) == 16 && num.size_bytes() == 4, __LINE__);
    require(ref.reference_offsets() == Offsets{0} && num.reference_offsets().empty(), __LINE__);
    const auto mixed = ManagedLayout::aggregate(narrow, {&byte, &ref, &byte});
    require(mixed.size_bytes() == 8 && mixed.field_offsets() == Offsets{4, 0, 5}, __LINE__);
    const auto numeric = ManagedLayout::aggregate(narrow, {&byte, &wide});
    require(numeric.size_bytes() == 12 && numeric.field_offsets() == Offsets{0, 4}, __LINE__);
    constexpr LayoutTarget aligned{4, 8};
    const auto b = ManagedLayout::primitive(aligned, StorageKind::Byte);
    const auto i = ManagedLayout::primitive(aligned, StorageKind::Int64);
    const auto other = ManagedLayout::aggregate(aligned, {&b, &i});
    require(other.size_bytes() == 16 && other.field_offsets() == Offsets{0, 8}, __LINE__);
    reject(Error::BadArgument, [&] { ManagedLayout::aggregate(aligned, {&byte, &i}); }, __LINE__);
    reject(Error::Unsupported, [&] { ManagedLayout::aggregate(aligned, {&b, &i}, LayoutRule::Auto); }, __LINE__);
}

void test_limits_and_recovery() {
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);
    const auto opaque = ManagedLayout::sized_block(x64, 37);
    require(opaque.size_bytes() == 37 && opaque.alignment_bytes() == 1 && opaque.field_offsets().empty() &&
            opaque.reference_offsets().empty() && opaque.array_bytes(2, 74) == 74, __LINE__);
    reject(Error::BadImage, [] { ManagedLayout::sized_block(x64, 0); }, __LINE__);
    reject(Error::LimitExceeded, [] { ManagedLayout::sized_block(x64, 1u << 20); }, __LINE__);
    reject(Error::Unsupported, [] { ManagedLayout::primitive({16, 8}, StorageKind::NativeInt); }, __LINE__);
    reject(Error::BadArgument, [] { ManagedLayout::primitive(x64, StorageKind::Value); }, __LINE__);
    reject(Error::BadArgument, [] { ManagedLayout::aggregate(x64, {nullptr}); }, __LINE__);
    reject(Error::BadImage, [&] { ManagedLayout::aggregate(x64, {&ref}, LayoutRule::Sequential, 3); }, __LINE__);
    reject(Error::Unsupported, [&] { ManagedLayout::aggregate(x64, {&ref}, LayoutRule::Explicit); }, __LINE__);
    reject(Error::LimitExceeded, [&] { ref.array_bytes(UINT32_MAX / 8 + 1, UINT32_MAX); }, __LINE__);
    reject(Error::LimitExceeded, [&] { ref.array_bytes(4, 31); }, __LINE__);
    const auto pair = ManagedLayout::aggregate(x64, {&ref, &ref});
    const std::vector<const ManagedLayout*> repeated(32768, &pair);
    reject(Error::LimitExceeded, [&] { ManagedLayout::aggregate(x64, repeated); }, __LINE__);
    const auto byte = ManagedLayout::primitive(x64, StorageKind::Byte);
    const auto block = ManagedLayout::inline_array(byte, 1u << 19);
    reject(Error::LimitExceeded, [&] { ManagedLayout::aggregate(x64, {&block, &block}); }, __LINE__);
    const auto odd = ManagedLayout::inline_array(byte, (1u << 20) - 9);
    reject(Error::LimitExceeded, [&] { ManagedLayout::aggregate(x64, {&ref, &odd}); }, __LINE__);
    const std::vector<const ManagedLayout*> many(65536, &byte);
    reject(Error::LimitExceeded, [&] { ManagedLayout::aggregate(x64, many); }, __LINE__);
    require(ref.array_bytes(0, 0) == 0 && ref.array_bytes(4, 32) == 32, __LINE__);
    require(ManagedLayout::aggregate(x64, {&ref}).reference_offsets() == Offsets{0}, __LINE__);
}

void test_explicit_and_inherited() {
    const auto byte = ManagedLayout::primitive(x64, StorageKind::Byte);
    const auto i32 = ManagedLayout::primitive(x64, StorageKind::Int32);
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);
    const auto sparse = ManagedLayout::explicit_value(x64, {&i32, &i32}, {16, 4}, 0, 24);
    require(sparse.size_bytes() == 24 && sparse.field_offsets() == Offsets{16, 4}, __LINE__);
    const auto union_value = ManagedLayout::explicit_value(x64, {&i32, &byte}, {0, 1}, 0, 0);
    require(union_value.size_bytes() == 4 && union_value.reference_offsets().empty(), __LINE__);
    const auto mixed = ManagedLayout::explicit_value(x64, {&ref, &byte}, {8, 0}, 0, 0);
    require(mixed.size_bytes() == 16 && mixed.reference_offsets() == Offsets{8}, __LINE__);
    reject(Error::BadImage, [&] { ManagedLayout::explicit_value(x64, {&ref}, {4}, 0, 0); }, __LINE__);
    reject(Error::BadImage, [&] { ManagedLayout::explicit_value(x64, {&ref, &i32}, {8, 5}, 1, 0); }, __LINE__);
    reject(Error::BadImage, [&] { ManagedLayout::explicit_value(x64, {&byte, &mixed}, {15, 0}, 0, 0); }, __LINE__);
    reject(Error::Unsupported, [&] { ManagedLayout::explicit_value(x64, {&ref, &ref}, {8, 8}, 0, 0); }, __LINE__);
    reject(Error::LimitExceeded, [&] { ManagedLayout::explicit_value(x64, {&byte}, {UINT32_MAX}, 0, 0); }, __LINE__);
    reject(Error::BadImage, [&] { ManagedLayout::explicit_value(x64, {&byte}, {}, 0, 0); }, __LINE__);
    const auto base = ManagedLayout::aggregate(x64, {&ref}, LayoutRule::Auto, 0, StorageKind::ObjectData);
    const auto child = ManagedLayout::derived_class(base, {&i32, &ref});
    require(child.size_bytes() == 20 && child.field_offsets() == Offsets{16, 8}, __LINE__);
    require(child.reference_offsets() == Offsets{0, 8}, __LINE__);
    const auto tail = ManagedLayout::derived_class(child, {&byte});
    require(tail.size_bytes() == 21 && tail.field_offsets() == Offsets{20} &&
            tail.reference_offsets() == Offsets{0, 8}, __LINE__);
    const auto grandchild = ManagedLayout::derived_class(child, {});
    require(grandchild.size_bytes() == 20 && grandchild.reference_offsets() == Offsets{0, 8}, __LINE__);
}

void test_inherited_tail() {
    // Payload offsets independently observed in InheritedReference.cs.
    const auto byte = ManagedLayout::primitive(x64, StorageKind::Byte);
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);
    const auto i16 = ManagedLayout::primitive(x64, StorageKind::Int16);
    const auto i32 = ManagedLayout::primitive(x64, StorageKind::Int32);
    const auto i64 = ManagedLayout::primitive(x64, StorageKind::Int64);
    const auto word = ManagedLayout::primitive(x64, StorageKind::NativeInt);
    const auto pair = ManagedLayout::aggregate(x64, {&byte, &ref, &ref});
    const auto header = ManagedLayout::aggregate(x64, {&byte, &ref}, LayoutRule::Auto, 0, StorageKind::ObjectData);
    const auto empty = ManagedLayout::derived_class(header, {});
    const auto record = ManagedLayout::derived_class(empty, {&ref, &i64, &i32, &i16, &byte, &byte, &pair, &ref});
    require(record.field_offsets() == Offsets{16, 32, 12, 10, 9, 40, 48, 24}, __LINE__);
    require(record.size_bytes() == 72 && record.reference_offsets() == Offsets{0, 16, 24, 48, 56}, __LINE__);
    const auto leaf = ManagedLayout::derived_class(record, {&byte, &word, &ref});
    require(leaf.field_offsets() == Offsets{88, 80, 72} && leaf.size_bytes() == 89 &&
            leaf.reference_offsets() == Offsets{0, 16, 24, 48, 56, 72}, __LINE__);
    const auto small = ManagedLayout::derived_class(header, {&i16, &ref});
    require(small.field_offsets() == Offsets{24, 16} && small.size_bytes() == 26, __LINE__);
    const auto run = ManagedLayout::derived_class(header, {&ref, &byte, &byte, &byte, &byte, &byte, &byte, &byte, &byte});
    require(run.field_offsets() == Offsets{16, 9, 10, 11, 12, 13, 14, 15, 24}, __LINE__);
    const auto cell = ManagedLayout::explicit_value(x64, {&ref, &i32, &byte}, {0, 8, 9}, 0, 16);
    const auto container = ManagedLayout::derived_class(header, {&cell, &i16, &byte});
    require(container.field_offsets() == Offsets{16, 10, 9} && container.reference_offsets() == Offsets{0, 16},
            __LINE__);
    const auto padded = ManagedLayout::aggregate(x64, {&i32, &byte}, LayoutRule::Sequential, 0, StorageKind::ObjectData);
    require(ManagedLayout::derived_class(padded, {&byte}).field_offsets() == Offsets{8}, __LINE__);
    const auto large = ManagedLayout::sized_block(x64, (1u << 20) - 1);
    const auto full = ManagedLayout::aggregate(x64, {&large}, LayoutRule::Auto, 0, StorageKind::ObjectData);
    reject(Error::LimitExceeded, [&] { ManagedLayout::derived_class(full, {&byte, &ref}); }, __LINE__);
    reject(Error::LimitExceeded, [&] { ManagedLayout::derived_class(full, {&ref}); }, __LINE__);
    const auto roots = ManagedLayout::inline_array(ref, 65535);
    reject(Error::LimitExceeded, [&] { ManagedLayout::derived_class(header, {&roots}); }, __LINE__);
}

void test_inherited_32(LayoutTarget narrow) {
    const auto byte = ManagedLayout::primitive(narrow, StorageKind::Byte);
    const auto ref = ManagedLayout::primitive(narrow, StorageKind::Reference);
    const auto i16 = ManagedLayout::primitive(narrow, StorageKind::Int16);
    const auto word = ManagedLayout::primitive(narrow, StorageKind::NativeInt);
    const auto pair = ManagedLayout::aggregate(narrow, {&byte, &ref, &ref});
    const auto parent = ManagedLayout::aggregate(narrow, {&byte, &ref}, LayoutRule::Auto, 0, StorageKind::ObjectData);
    const auto child = ManagedLayout::derived_class(parent, {&word, &byte, &pair, &ref, &i16});
    require(child.field_offsets() == Offsets{12, 5, 16, 8, 6} && child.size_bytes() == 28, __LINE__);
    require(child.reference_offsets() == Offsets{0, 8, 16, 20} && child.alignment_bytes() == 4, __LINE__);
    const auto foreign = ManagedLayout::primitive(x64, StorageKind::Reference);
    reject(Error::BadArgument, [&] { ManagedLayout::derived_class(parent, {&foreign}); }, __LINE__);
    // Win-x86 places Bits in WideChild at 8. A model with only a 4-byte
    // primitive alignment would place it at 4, overwriting no roots but
    // exposing the wrong field identity to a byte-offset operation.
    const auto base = ManagedLayout::aggregate(narrow, {&ref}, LayoutRule::Auto, 0, StorageKind::ObjectData);
    const auto wide = ManagedLayout::primitive(narrow, StorageKind::Int64);
    reject(Error::Unsupported, [&] { ManagedLayout::derived_class(base, {&wide, &ref, &byte}); }, __LINE__);
}

void test_sequential_hierarchy(LayoutTarget target) {
    const auto byte = ManagedLayout::primitive(target, StorageKind::Byte);
    const auto i32 = ManagedLayout::primitive(target, StorageKind::Int32);
    const auto wide = ManagedLayout::primitive(target, StorageKind::Int64);
    const auto ref = ManagedLayout::primitive(target, StorageKind::Reference);
    const auto native = ManagedLayout::primitive(target, StorageKind::NativeInt);
    const auto seq = LayoutRule::Sequential;
    const auto object = StorageKind::ObjectData;
    const auto prefix = ManagedLayout::aggregate(target, {&byte, &i32, &byte}, seq, 1, object);
    const auto detail = ManagedLayout::derived_class(prefix, {&byte, &wide, &i32}, seq, 0);
    const auto more = ManagedLayout::derived_class(detail, {&byte, &i32}, seq, 2);
    require(prefix.size_bytes() == 6 && prefix.field_offsets() == Offsets{0, 1, 5}, __LINE__);
    require(detail.rule() == seq && detail.field_offsets() == Offsets{6, 8, 16}, __LINE__);
    const auto end = target.align64_bytes == 8 ? 24u : 20u;
    require(detail.size_bytes() == end && detail.alignment_bytes() == target.align64_bytes, __LINE__);
    require(more.rule() == seq && more.field_offsets() == Offsets{end, end + 2} &&
            more.size_bytes() == end + 6 && more.alignment_bytes() == 2, __LINE__);
    const auto row = ManagedLayout::aggregate(target, {&byte, &native, &wide});
    const auto nested = ManagedLayout::aggregate(target, {&byte, &row, &byte}, seq, 2);
    const auto p = target.pointer_bytes;
    require(row.size_bytes() == 2 * p + 8 && row.field_offsets() == Offsets{0, p, 2 * p}, __LINE__);
    require(nested.field_offsets() == Offsets{0, 2, row.size_bytes() + 2} &&
            nested.array_bytes(2, 100) == 2 * (row.size_bytes() + 4), __LINE__);
    const auto refs = ManagedLayout::aggregate(target, {&byte, &ref, &byte}, seq, 1, object);
    const auto child = ManagedLayout::derived_class(refs, {&i32, &byte}, seq, 1);
    require(child.rule() == LayoutRule::Auto && child.reference_offsets() == Offsets{0}, __LINE__);
    require(child.field_offsets() == Offsets{p + 4, p + 2}, __LINE__);
    const auto from_seq = ManagedLayout::derived_class(prefix, {&byte, &ref}, seq, 1);
    require(from_seq.rule() == LayoutRule::Auto && from_seq.field_offsets() == Offsets{6, 8} &&
            from_seq.reference_offsets() == Offsets{8}, __LINE__);
    reject(Error::BadImage, [&] { ManagedLayout::derived_class(prefix, {&wide}, seq, 3); }, __LINE__);
    reject(Error::Unsupported, [&] {
        ManagedLayout::derived_class(prefix, {&wide}, LayoutRule::Explicit, 0);
    }, __LINE__);
    if (p == 4) {
        reject(Error::Unsupported, [&] {
            ManagedLayout::derived_class(refs, {&byte, &wide, &i32}, seq, 1);
        }, __LINE__);
    } else {
        const auto switched = ManagedLayout::derived_class(refs, {&byte, &wide, &i32}, seq, 1);
        require(switched.field_offsets() == Offsets{10, 16, 24}, __LINE__);
        const auto tail = ManagedLayout::derived_class(switched, {&byte, &i32}, seq, 2);
        require(tail.field_offsets() == Offsets{32, 28} && tail.reference_offsets() == Offsets{0}, __LINE__);
    }
    if (target.align64_bytes > p) {
        // Pack must not make a GC-containing auto layout appear to support
        // unproven wide alignment, even inside an enclosing packed struct.
        reject(Error::Unsupported, [&] {
            ManagedLayout::aggregate(target, {&byte, &ref, &wide}, seq, 1);
        }, __LINE__);
    } else {
        const auto with_root = ManagedLayout::aggregate(target, {&byte, &ref, &wide}, seq, 1);
        const auto outer = ManagedLayout::aggregate(target, {&byte, &with_root, &byte}, seq, 2);
        const auto slot = p == 8 ? 0u : 8u;
        const auto stride = p == 8 ? 32u : 20u;
        require(outer.rule() == LayoutRule::Auto && outer.alignment_bytes() == p &&
                outer.field_offsets() == Offsets{0, p, 1}, __LINE__);
        require(outer.reference_offsets() == Offsets{p + slot} &&
                outer.array_bytes(3, 100) == 3 * stride, __LINE__);
    }
}

void test_inherited_and_explicit_audit() {
    const auto byte = ManagedLayout::primitive(x64, StorageKind::Byte);
    const auto i16 = ManagedLayout::primitive(x64, StorageKind::Int16);
    const auto i32 = ManagedLayout::primitive(x64, StorageKind::Int32);
    const auto i64 = ManagedLayout::primitive(x64, StorageKind::Int64);
    const auto word = ManagedLayout::primitive(x64, StorageKind::NativeInt);
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);
    const auto pair16 = ManagedLayout::aggregate(x64, {&byte, &ref});
    const auto bytes2 = ManagedLayout::aggregate(x64, {&byte, &byte});
    const auto auto_base9 = ManagedLayout::aggregate(x64, {&ref, &byte}, LayoutRule::Auto, 0, StorageKind::ObjectData);
    const auto auto_base10 = ManagedLayout::aggregate(x64, {&ref, &i16}, LayoutRule::Auto, 0, StorageKind::ObjectData);
    const auto auto_base12 = ManagedLayout::aggregate(x64, {&ref, &i32}, LayoutRule::Auto, 0, StorageKind::ObjectData);
    const auto auto_base13 = ManagedLayout::aggregate(x64, {&ref, &i32, &byte}, LayoutRule::Auto, 0, StorageKind::ObjectData);

    // Independently verified against Windows x64 .NET 10.0.14 CoreCLR.
    const auto child_a = ManagedLayout::derived_class(auto_base9, {&pair16, &byte});
    require(child_a.field_offsets() == Offsets{16, 9} && child_a.reference_offsets() == Offsets{0, 16} &&
            child_a.size_bytes() == 32, __LINE__);
    const auto child_b2 = ManagedLayout::derived_class(auto_base9, {&pair16, &i32, &i16, &byte});
    require(child_b2.field_offsets() == Offsets{16, 12, 10, 9} && child_b2.size_bytes() == 32, __LINE__);
    const auto child_c = ManagedLayout::derived_class(auto_base12, {&ref, &byte, &i16});
    require(child_c.field_offsets() == Offsets{16, 14, 12} && child_c.reference_offsets() == Offsets{0, 16}, __LINE__);
    const auto child_c2 = ManagedLayout::derived_class(auto_base12, {&ref, &byte, &byte, &i16});
    require(child_c2.field_offsets() == Offsets{16, 14, 15, 12} && child_c2.size_bytes() == 24, __LINE__);
    const auto child_e = ManagedLayout::derived_class(auto_base9, {&ref, &byte, &byte, &byte, &i16});
    require(child_e.field_offsets() == Offsets{16, 9, 12, 13, 10} && child_e.size_bytes() == 24, __LINE__);
    const auto child_sv = ManagedLayout::derived_class(auto_base12, {&pair16, &byte, &i32});
    require(child_sv.field_offsets() == Offsets{24, 16, 12} && child_sv.reference_offsets() == Offsets{0, 24}, __LINE__);
    const auto child_t = ManagedLayout::derived_class(auto_base13, {&ref, &i16});
    require(child_t.field_offsets() == Offsets{16, 24} && child_t.size_bytes() == 26, __LINE__);
    const auto child_u = ManagedLayout::derived_class(auto_base10, {&ref, &i32});
    require(child_u.field_offsets() == Offsets{16, 24} && child_u.size_bytes() == 28, __LINE__);
    const auto child_v = ManagedLayout::derived_class(auto_base9, {&bytes2, &ref});
    require(child_v.field_offsets() == Offsets{24, 16} && child_v.size_bytes() == 26, __LINE__);

    // Sequential parent commits its aligned size; Auto child may only fill
    // after parent->size_bytes_ (never inside Sequential parent padding).
    const auto seq5 = ManagedLayout::aggregate(x64, {&i32, &byte}, LayoutRule::Sequential, 1, StorageKind::ObjectData);
    const auto auto_from_seq5 = ManagedLayout::derived_class(seq5, {&ref, &byte});
    require(auto_from_seq5.field_offsets() == Offsets{8, 5} && auto_from_seq5.reference_offsets() == Offsets{8}, __LINE__);
    const auto seq4 = ManagedLayout::aggregate(x64, {&i32}, LayoutRule::Sequential, 0, StorageKind::ObjectData);
    const auto auto_from_seq4 = ManagedLayout::derived_class(seq4, {&byte, &ref});
    require(auto_from_seq4.field_offsets() == Offsets{4, 8} && auto_from_seq4.reference_offsets() == Offsets{8}, __LINE__);
    const auto seq16 = ManagedLayout::aggregate(x64, {&i64, &byte}, LayoutRule::Sequential, 0, StorageKind::ObjectData);
    const auto auto_from_seq16 = ManagedLayout::derived_class(seq16, {&byte});
    require(seq16.size_bytes() == 16 && auto_from_seq16.field_offsets() == Offsets{16}, __LINE__);
    const auto seq_ref = ManagedLayout::aggregate(x64, {&ref, &byte}, LayoutRule::Sequential, 0, StorageKind::ObjectData);
    const auto seq_from_ref = ManagedLayout::derived_class(seq_ref, {&byte, &i32}, LayoutRule::Sequential, 0);
    require(seq_from_ref.rule() == LayoutRule::Auto && seq_from_ref.field_offsets() == Offsets{9, 12} &&
            seq_from_ref.reference_offsets() == Offsets{0}, __LINE__);

    // Explicit value with references rounds stride to pointer alignment even
    // when declared_size is smaller or unaligned (.NET 10.0.14 parity).
    const auto exp_ref10 = ManagedLayout::explicit_value(x64, {&ref}, {0}, 0, 10);
    require(exp_ref10.size_bytes() == 16 && exp_ref10.alignment_bytes() == 8 &&
            exp_ref10.reference_offsets() == Offsets{0} && exp_ref10.array_bytes(2, 32) == 32, __LINE__);
    const auto exp_ref10b = ManagedLayout::explicit_value(x64, {&ref, &byte}, {0, 8}, 0, 10);
    require(exp_ref10b.size_bytes() == 16 && exp_ref10b.reference_offsets() == Offsets{0}, __LINE__);
    const auto exp_ref17 = ManagedLayout::explicit_value(x64, {&ref, &ref, &byte}, {0, 8, 16}, 0, 17);
    require(exp_ref17.size_bytes() == 24 && exp_ref17.reference_offsets() == Offsets{0, 8}, __LINE__);
    const auto exp_ref_p1 = ManagedLayout::explicit_value(x64, {&ref, &byte}, {0, 8}, 1, 9);
    require(exp_ref_p1.size_bytes() == 16 && exp_ref_p1.alignment_bytes() == 8 &&
            exp_ref_p1.reference_offsets() == Offsets{0}, __LINE__);
    const auto exp_int1 = ManagedLayout::explicit_value(x64, {&i32, &byte}, {0, 4}, 0, 1);
    require(exp_int1.size_bytes() == 5 && exp_int1.reference_offsets().empty() &&
            exp_int1.array_bytes(2, 10) == 10, __LINE__);

    // Explicit overlap boundaries: non-ref adjacent to ref is valid; any
    // byte intersecting any reference slot is rejected.
    const auto adjacent = ManagedLayout::explicit_value(x64, {&byte, &ref}, {7, 8}, 0, 0);
    require(adjacent.size_bytes() == 16 && adjacent.reference_offsets() == Offsets{8}, __LINE__);
    const auto nested_safe = ManagedLayout::explicit_value(x64, {&pair16, &byte}, {0, 8}, 0, 0);
    require(nested_safe.size_bytes() == 16 && nested_safe.reference_offsets() == Offsets{0}, __LINE__);
    reject(Error::BadImage, [&] { ManagedLayout::explicit_value(x64, {&ref, &byte}, {0, 7}, 0, 0); }, __LINE__);
    reject(Error::BadImage, [&] { ManagedLayout::explicit_value(x64, {&i64, &ref}, {4, 8}, 0, 0); }, __LINE__);
    reject(Error::BadImage, [&] { ManagedLayout::explicit_value(x64, {&pair16, &ref}, {0, 8}, 0, 0); }, __LINE__);
    reject(Error::LimitExceeded, [&] {
        ManagedLayout::explicit_value(x64, {&ref}, {0}, 0, (1u << 20) - 1);
    }, __LINE__);
    constexpr LayoutTarget aligned32{4, 8};
    const auto ref32 = ManagedLayout::primitive(aligned32, StorageKind::Reference);
    const auto i64_32 = ManagedLayout::primitive(aligned32, StorageKind::Int64);
    reject(Error::Unsupported, [&] {
        ManagedLayout::explicit_value(aligned32, {&ref32, &i64_32}, {0, 4}, 0, 12);
    }, __LINE__);

    // Pointer-sized integers (NativeInt / Int64 on x64; NativeInt / Int32 on
    // 32-bit) must never enter GC reference maps even at identical width.
    const auto ints_only = ManagedLayout::aggregate(x64, {&word, &i64, &word}, LayoutRule::Auto, 0, StorageKind::ObjectData);
    const auto derived_mix = ManagedLayout::derived_class(ints_only, {&word, &ref, &i64});
    require(ints_only.reference_offsets().empty() && derived_mix.reference_offsets() == Offsets{24} &&
            derived_mix.field_offsets() == Offsets{32, 24, 40}, __LINE__);
    const auto exp_mix = ManagedLayout::explicit_value(x64, {&word, &ref, &i64}, {0, 8, 16}, 0, 24);
    require(exp_mix.reference_offsets() == Offsets{8}, __LINE__);
    constexpr LayoutTarget narrow32{4, 4};
    const auto word32 = ManagedLayout::primitive(narrow32, StorageKind::NativeInt);
    const auto i32_32 = ManagedLayout::primitive(narrow32, StorageKind::Int32);
    const auto r32 = ManagedLayout::primitive(narrow32, StorageKind::Reference);
    const auto mix32 = ManagedLayout::aggregate(narrow32, {&word32, &r32, &i32_32}, LayoutRule::Auto, 0, StorageKind::ObjectData);
    require(mix32.reference_offsets() == Offsets{0} && mix32.field_offsets() == Offsets{4, 0, 8}, __LINE__);
}

void test_fixed_vectors() {
    const auto byte = ManagedLayout::primitive(x64, StorageKind::Byte);
    const auto i64 = ManagedLayout::primitive(x64, StorageKind::Int64);
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);
    const auto v64 = ManagedLayout::fixed_vector(x64, {&i64}, 8);
    const auto v128 = ManagedLayout::fixed_vector(x64, {&v64, &v64}, 16);
    const auto v256 = ManagedLayout::fixed_vector(x64, {&v128, &v128}, 32);
    const auto v512 = ManagedLayout::fixed_vector(x64, {&v256, &v256}, 64);
    require(v64.size_bytes() == 8 && v64.alignment_bytes() == 8 && v64.field_offsets() == Offsets{0}, __LINE__);
    require(v128.size_bytes() == 16 && v128.alignment_bytes() == 16 && v128.field_offsets() == Offsets{0, 8}, __LINE__);
    require(v256.size_bytes() == 32 && v256.alignment_bytes() == 32 && v256.field_offsets() == Offsets{0, 16}, __LINE__);
    require(v512.size_bytes() == 64 && v512.alignment_bytes() == 64 && v512.field_offsets() == Offsets{0, 32}, __LINE__);

    const auto with256 = ManagedLayout::aggregate(x64, {&byte, &v256});
    require(with256.size_bytes() == 64 && with256.alignment_bytes() == 32 &&
            with256.field_offsets() == Offsets{0, 32}, __LINE__);
    const auto with512 = ManagedLayout::aggregate(x64, {&byte, &v512});
    require(with512.size_bytes() == 128 && with512.alignment_bytes() == 64 &&
            with512.field_offsets() == Offsets{0, 64}, __LINE__);
    const auto pack8 = ManagedLayout::aggregate(x64, {&byte, &v512}, LayoutRule::Sequential, 8);
    require(pack8.size_bytes() == 72 && pack8.alignment_bytes() == 8 && pack8.field_offsets() == Offsets{0, 8}, __LINE__);
    const auto pack1 = ManagedLayout::aggregate(x64, {&byte, &v512}, LayoutRule::Sequential, 1);
    require(pack1.size_bytes() == 65 && pack1.alignment_bytes() == 1 && pack1.field_offsets() == Offsets{0, 1}, __LINE__);

    reject(Error::Unsupported, [&] { ManagedLayout::fixed_vector(x64, {&v64, &v64, &v64, &v64}, 32); }, __LINE__);
    reject(Error::Unsupported, [&] { ManagedLayout::fixed_vector(x64, {&v512, &v512}, 128); }, __LINE__);
    reject(Error::Unsupported, [&] { ManagedLayout::fixed_vector(x64, {&ref, &ref}, 16); }, __LINE__);
    reject(Error::Unsupported, [&] { ManagedLayout::aggregate(x64, {&v256}, LayoutRule::Auto); }, __LINE__);
    reject(Error::Unsupported, [&] { ManagedLayout::aggregate(x64, {&v512}, LayoutRule::Sequential, 0, StorageKind::ObjectData); }, __LINE__);
    reject(Error::Unsupported, [&] { ManagedLayout::explicit_value(x64, {&v256}, {0}, 0, 32); }, __LINE__);
}

void test_fully_covered() {
    const auto byte = ManagedLayout::primitive(x64, StorageKind::Byte);
    const auto i16 = ManagedLayout::primitive(x64, StorageKind::Int16);
    const auto i32 = ManagedLayout::primitive(x64, StorageKind::Int32);
    const auto i64 = ManagedLayout::primitive(x64, StorageKind::Int64);
    const auto word = ManagedLayout::primitive(x64, StorageKind::NativeInt);
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);

    // Primitives cover all of their bytes.
    require(byte.fully_covered() && i16.fully_covered() && i32.fully_covered() &&
            i64.fully_covered() && word.fully_covered() && ref.fully_covered(), __LINE__);

    // Decimal-shaped sequential struct (4 + 4 + 8 = 16, align 8) and
    // DecCalc-shaped explicit overlapping struct (4 + 4 + 4 + 4 + overlapping 8 = 16, align 8).
    const auto decimal_shape = ManagedLayout::aggregate(x64, {&i32, &i32, &i64});
    const auto deccalc_shape = ManagedLayout::explicit_value(
        x64, {&i32, &i32, &i32, &i32, &i64}, {0, 4, 8, 12, 8}, 0, 0);
    require(decimal_shape.size_bytes() == 16 && decimal_shape.alignment_bytes() == 8 &&
            decimal_shape.fully_covered() && decimal_shape.reference_offsets().empty(), __LINE__);
    require(deccalc_shape.size_bytes() == 16 && deccalc_shape.alignment_bytes() == 8 &&
            deccalc_shape.fully_covered() && deccalc_shape.reference_offsets().empty(), __LINE__);

    // Pack=1 without gaps is fully covered; internal or trailing padding is not.
    const auto pack1 = ManagedLayout::aggregate(x64, {&byte, &i32}, LayoutRule::Sequential, 1);
    const auto pad_mid = ManagedLayout::aggregate(x64, {&byte, &i32});
    const auto pad_tail = ManagedLayout::aggregate(x64, {&i32, &byte});
    const auto nested_pad = ManagedLayout::aggregate(x64, {&pad_tail, &i32});
    const auto nested_packed = ManagedLayout::aggregate(x64, {&decimal_shape, &i64});
    require(pack1.size_bytes() == 5 && pack1.fully_covered(), __LINE__);
    require(pad_mid.size_bytes() == 8 && !pad_mid.fully_covered(), __LINE__);
    require(pad_tail.size_bytes() == 8 && !pad_tail.fully_covered(), __LINE__);
    require(nested_pad.size_bytes() == 12 && !nested_pad.fully_covered(), __LINE__);
    require(nested_packed.size_bytes() == 24 && nested_packed.fully_covered(), __LINE__);

    // Empty structs and opaque sized blocks have no field coverage.
    const auto empty_val = ManagedLayout::aggregate(x64, {});
    const auto nested_empty = ManagedLayout::aggregate(x64, {&empty_val, &byte});
    const auto opaque = ManagedLayout::sized_block(x64, 16);
    require(empty_val.size_bytes() == 1 && !empty_val.fully_covered(), __LINE__);
    require(!nested_empty.fully_covered() && !opaque.fully_covered(), __LINE__);

    // Explicit holes, trailing declared size, alignment tail padding (Buf12-shaped),
    // empty explicit, and overlapping padded fields must all report false.
    const auto exp_hole = ManagedLayout::explicit_value(x64, {&i32, &i32}, {0, 8}, 0, 0);
    const auto exp_tail = ManagedLayout::explicit_value(x64, {&i32, &i32}, {0, 4}, 0, 16);
    const auto exp_buf12 = ManagedLayout::explicit_value(
        x64, {&i32, &i32, &i32, &i64, &i64}, {0, 4, 8, 0, 4}, 0, 0);
    const auto exp_overlap_pad = ManagedLayout::explicit_value(x64, {&pad_tail, &i64}, {0, 0}, 0, 0);
    const auto exp_empty = ManagedLayout::explicit_value(x64, {}, {}, 0, 8);
    require(!exp_hole.fully_covered() && !exp_tail.fully_covered(), __LINE__);
    require(exp_buf12.size_bytes() == 16 && !exp_buf12.fully_covered(), __LINE__);
    require(!exp_overlap_pad.fully_covered() && !exp_empty.fully_covered(), __LINE__);

    // Vectors, inline arrays, and class inheritance coverage.
    const auto v64 = ManagedLayout::fixed_vector(x64, {&i64}, 8);
    const auto v128 = ManagedLayout::fixed_vector(x64, {&v64, &v64}, 16);
    require(v64.fully_covered() && v128.fully_covered(), __LINE__);
    require(ManagedLayout::inline_array(i32, 4).fully_covered(), __LINE__);
    require(!ManagedLayout::inline_array(pad_tail, 2).fully_covered(), __LINE__);

    const auto empty_cls = ManagedLayout::aggregate(x64, {}, LayoutRule::Auto, 0, StorageKind::ObjectData);
    const auto seq_base = ManagedLayout::aggregate(x64, {&i32, &i32}, LayoutRule::Sequential, 0, StorageKind::ObjectData);
    const auto seq_child = ManagedLayout::derived_class(seq_base, {&i64}, LayoutRule::Sequential, 0);
    const auto pad_base = ManagedLayout::aggregate(x64, {&i32, &byte}, LayoutRule::Sequential, 0, StorageKind::ObjectData);
    const auto pad_child = ManagedLayout::derived_class(pad_base, {&byte}, LayoutRule::Sequential, 0);
    require(!empty_cls.fully_covered() && seq_base.fully_covered() && seq_child.fully_covered(), __LINE__);
    require(!pad_base.fully_covered() && !pad_child.fully_covered(), __LINE__);
}

}  // namespace

int main() {
    try {
        test_managed_sequential();
        test_complete_map();
        test_inline_array();
        test_model32();
        test_limits_and_recovery();
        test_explicit_and_inherited();
        test_inherited_tail();
        test_inherited_32({4, 4});
        test_inherited_32({4, 8});
        test_sequential_hierarchy({4, 4});
        test_sequential_hierarchy({4, 8});
        test_sequential_hierarchy(x64);
        test_inherited_and_explicit_audit();
        test_fixed_vectors();
        test_fully_covered();
    } catch (int line) {
        std::fprintf(stderr, "layout assertion failed at line %d\n", line);
        return 1;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "unexpected layout failure: %s\n", failure.reason);
        return 1;
    }
    std::puts("Managed layout component OK: T3 / O1-O2 subset, x64 and synthetic 32-bit");
    return 0;
}
