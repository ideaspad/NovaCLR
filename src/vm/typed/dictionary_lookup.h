#ifndef NOVACLR_VM_TYPED_DICTIONARY_LOOKUP_H
#define NOVACLR_VM_TYPED_DICTIONARY_LOOKUP_H

#include "vm/typed/pair_collection.h"

namespace novaclr::vm::typed {

// The closed default Int32 comparer is the only comparer admitted by
// Dictionary<Int32,Int32> storage. The verifier retains the original
// MemberRef, receiver and writable byref contract for each public call.
struct DictionaryLookup {
    enum Target : uint8_t {
        TryGet, Contains, KeyContains, Item, Find, Bucket, FastMod, FromHandle, ValueType, Hash, IntHash,
        DefaultComparer, Equal, NullEntry, NullValue, IsNull, Missing, MissingError, MissingText,
        Concurrent, ConcurrentText, ValueTypeImpl, GetNative, NativeCtor, Descriptor, AsTable, TableValueType,
        KeepAlive, ReadOnlyContains, ReadOnlyItem, ReadOnlyTryGet,
        AsRef, AsPointer, Resource, Format, NewKey, NewInvalid, Size
    };
    enum Field : uint8_t {
        None, Buckets, Entries, Comparer, Multiplier, EntryHash, EntryKey, EntryNext, EntryValue,
        RuntimeClass, Native, Address, Flags, Dictionary
    };
    static constexpr uint32_t value_category = 0x40000;
    struct Body {
        Function fn;
        std::vector<Field> fields;
        std::vector<Target> calls;
        std::u16string literal;
    };
    std::array<Body, Size> bodies;
    PairCollection equality;
    const Module* module = nullptr;
    uint32_t integer = 0;
    uint32_t value_type = 0;
    size_t bytes = 0;
    size_t literal_units = 0;

    static Target entry(const Call& call) {
        if (call.builtin != Builtin::IntMap) return Size;
        const auto op = static_cast<MapOp>(call.id);
        if (call.owner == Type{Kind::IntMap, map_hash + 3} && op == MapOp::ContainsKey) return KeyContains;
        if (call.owner == Type{Kind::IntMap, map_wrapper}) {
            if (op == MapOp::TryGet) return ReadOnlyTryGet;
            if (op == MapOp::ContainsKey) return ReadOnlyContains;
            if (op == MapOp::Lookup) return ReadOnlyItem;
        }
        if (call.owner != Type{Kind::IntMap, map_hash}) return Size;
        if (op == MapOp::TryGet) return TryGet;
        if (op == MapOp::ContainsKey) return Contains;
        if (op == MapOp::Lookup) return Item;
        return Size;
    }
};

}  // namespace novaclr::vm::typed
#endif
