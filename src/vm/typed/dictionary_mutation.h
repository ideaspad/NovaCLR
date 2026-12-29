#ifndef NOVACLR_VM_TYPED_DICTIONARY_MUTATION_H
#define NOVACLR_VM_TYPED_DICTIONARY_MUTATION_H

#include "vm/typed/dictionary_lookup.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

// Execute Dictionary<Int32,Int32> constructors, mutations, sizing and value
// queries from the verified .NET 10.0.14 System.Private.CoreLib IL while
// keeping MapState synchronized with DictionaryLookup, DictionaryCursor and
// legacy collection projections.
struct DictionaryMutation {
    enum Target : uint8_t {
        CtorEmpty, CtorCapacity, CtorComparer, CtorCapComparer,
        Count, Capacity, GetComparer,
        Add, SetItem, TryAdd, Remove, RemoveOut, Clear,
        EnsureCapacity, TrimExcess, TrimExcessCap, ContainsValue,
        ObjectCtor, Initialize, TryInsert, Resize, ResizeFull, CopyEntries,
        Primes, IsPrime, GetPrime, ExpandPrime, FastModMult,
        SpanItem, SpanLength,
        ArrayClear1, ArrayClear3, ArrayCopy3, NativeLength, ArrayDataRef,
        MtContainsGc, MtAreSame, MtIsSzArray,
        TypeEqual, FromHandle,
        ThrowOutOfRange, ArgumentName, ThrowDuplicate, GetDuplicate, DuplicateText, OverflowText,
        LookupValueType, LookupBucket, LookupDefaultComparer, LookupEqual, LookupIntHash, LookupConcurrent,
        CreateSpan, UnsafeAdd, IsRefOrContains, MathSqrt,
        GetMethodTable, UnsafeAs, UnsafeAddByteOffset, ClearWithoutRefs, Memmove,
        Resource, Format, NewArgException, NewOutOfRange,
        Size
    };
    enum Field : uint8_t {
        None,
        Buckets, Entries, Multiplier, CountField, FreeList, FreeCount, Version, Comparer,
        EntryHash, EntryNext, EntryKey, EntryValue,
        RuntimeClass,
        SpanRef, SpanLengthField,
        RawDataField, RawArrayLength, RawArrayData,
        MtComponentSize, MtFlags, MtBaseSize
    };
    struct Body {
        Function fn;
        std::vector<Field> fields;
        std::vector<Target> calls;
    };
    std::array<Body, Size> bodies;
    std::map<uint32_t, std::u16string> literals;
    std::vector<int32_t> primes;
    const Module* module = nullptr;
    uint32_t integer = 0;
    uint32_t string_type = 0;
    uint32_t runtime_type = 0;
    uint32_t intptr_type = 0;
    uint32_t entry_spec = 0;
    size_t bytes = 0;
    size_t literal_units = 0;

    static constexpr bool is_constructor(Target target) {
        return target >= CtorEmpty && target <= CtorCapComparer;
    }

    static Target entry(const Call& call) {
        if (call.builtin != Builtin::IntMap || call.owner != Type{Kind::IntMap, map_hash}) return Size;
        const auto op = static_cast<MapOp>(call.id);
        const auto& params = call.signature.parameters;
        switch (op) {
        case MapOp::Construct:
            if (params.empty()) return CtorEmpty;
            if (params.size() == 1 && params[0].kind == Kind::I32) return CtorCapacity;
            if (params.size() == 1 && params[0].kind == Kind::IntComparer) return CtorComparer;
            if (params.size() == 2 && params[0].kind == Kind::I32 && params[1].kind == Kind::IntComparer)
                return CtorCapComparer;
            return Size;
        case MapOp::Count: return Count;
        case MapOp::Capacity: return Capacity;
        case MapOp::Comparer: return GetComparer;
        case MapOp::Add: return Add;
        case MapOp::Assign: return SetItem;
        case MapOp::TryAdd: return TryAdd;
        case MapOp::Remove: return params.size() == 2 ? RemoveOut : Remove;
        case MapOp::Clear: return Clear;
        case MapOp::Ensure: return EnsureCapacity;
        case MapOp::Trim: return params.empty() ? TrimExcess : TrimExcessCap;
        case MapOp::ContainsValue: return ContainsValue;
        default: return Size;
        }
    }
};

}  // namespace novaclr::vm::typed
#endif
