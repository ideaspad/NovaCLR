#ifndef NOVACLR_VM_TYPED_LINKED_HASH_SET_H
#define NOVACLR_VM_TYPED_LINKED_HASH_SET_H

#include "vm/typed/list_value.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

// Verified closed .NET 10.0.14 CoreLib IL graph for System.Collections.Generic.HashSet<T>
// (closed over Int32 and String), resolved through the System.Collections facade forwarder.
struct LinkedHashSet {
    enum Target : uint8_t {
        // Public HashSet<T> entries
        Ctor,
        CtorComparer,
        CtorCapacity,
        CtorSource,
        CtorSourceComparer,
        CtorCapacityComparer,
        ICollectionAdd,
        Clear,
        Contains,
        Remove,
        Count,
        Capacity,
        ICollectionIsReadOnly,
        GetEnumerator,
        Add,
        TryGetValue,
        UnionWith,
        IntersectWith,
        ExceptWith,
        SymmetricExceptWith,
        IsSubsetOf,
        IsProperSubsetOf,
        IsSupersetOf,
        IsProperSupersetOf,
        Overlaps,
        SetEquals,
        CopyToArray,
        CopyToIndex,
        CopyToCount,
        Comparer,
        EnsureCapacity,
        TrimExcess,
        TrimExcessCapacity,

        // HashSet<T>.Enumerator entries
        EnumCtor,
        EnumMoveNext,
        EnumCurrent,
        EnumDispose,

        // Internal HashSet<T> helpers
        ConstructFrom,
        FindItemIndex,
        GetBucketRef,
        EffectiveComparer,
        ResizeDefault,
        ResizeExplicit,
        Initialize,
        AddIfNotPresent,
        IsSubsetSameComparer,
        IntersectSameComparer,
        IntersectEnumerable,
        SymmetricUnique,
        SymmetricEnumerable,
        CheckUniqueAndUnfound,
        ComparersEqual,
        EffectiveComparersEqual,

        // CoreLib HashHelpers
        GetPrimes,
        IsPrime,
        GetPrime,
        ExpandPrime,
        GetFastModMultiplier,
        FastMod,

        // CoreLib BitHelper
        BitHelperCtor,
        BitHelperMarkBit,
        BitHelperIsMarked,
        BitHelperToIntArrayLength,

        // CoreLib Type / Equality / String / Numeric helpers (real IL)
        ObjectCtor,
        ObjectEquals,
        TypeFromHandle,
        TypeIsValueType,
        TypeOpEquality,
        RuntimeTypeIsValueTypeImpl,
        GetNativeTypeHandle,
        TypeHandleCtor,
        TypeHandleIsTypeDesc,
        TypeHandleAsMethodTable,
        MethodTableIsValueType,
        GCKeepAlive,
        UnsafeNullRef,
        EqDefault,
        GenericEqEquals,
        IntEquals,
        IntGetHashCode,
        IntIsNegative,
        IntCompareTo,
        NonRandGetStringComparer,
        NonRandEquals,
        NonRandGetHashCode,
        NonRandUnderlying,
        InternalStrUnderlying,
        StringGetNonRandHash,
        BitOpsRotateLeft,

        // CoreLib ThrowHelper / ArgumentOutOfRangeException / SR helpers (real IL)
        ThrowArgNull,
        ThrowArgOutOfRange,
        ThrowArg,
        GetArg,
        ThrowConcurrent,
        ThrowEnumVersion,
        GetArgName,
        GetResString,
        ThrowIfNegative,
        ThrowNegative,
        ThrowIfLessThan,
        ThrowLess,
        SrHTCapacityOverflow,
        SrConcurrent,
        SrEnumVersion,
        SrMustBeNonNegative,
        SrMustBeGreaterOrEqual,
        SrArrayPlusOffTooSmall,

        // Audited VM / runtime service boundaries (never mislabeled as IL)
        FirstService,
        SvcUnsafeAsRef = FirstService,
        SvcCreateSpan,
        SvcIsRefOrContainsRef,
        SvcArrayClearAll,
        SvcArrayClearRange,
        SvcArrayCopy,
        SvcArrayClone,
        SvcStringEquals,
        SvcStringLength,
        SvcStringComparerOrdinal,
        SvcStringComparerOrdinalIgnoreCase,
        SvcSpanCtor,
        SvcSpanImplicitArray,
        SvcSpanSlice,
        SvcSpanClear,
        SvcSpanLength,
        SvcSpanItem,
        SvcSpanToRo,
        SvcRoSpanLength,
        SvcRoSpanItem,
        SvcTupleCtor,
        SvcSrGetResourceString,
        SvcSrFormat2,
        SvcSrFormat3,
        SvcNewArgNull,
        SvcNewArgOutOfRange1,
        SvcNewArgOutOfRange3,
        SvcNewArg,
        SvcNewInvalidOp,
        SvcMathSqrt,
        SvcSeqGetEnumerator,
        SvcSeqMoveNext,
        SvcSeqCurrent,
        SvcSeqDispose,
        SvcSeqCount,
        SvcUnavailable,
        Size
    };

    enum Field : uint8_t {
        None,
        Buckets,
        Entries,
        FastModMultiplier,
        SetCount,
        FreeList,
        FreeCount,
        SetVersion,
        ComparerField,
        EntryHash,
        EntryNext,
        EntryValue,
        EnumSet,
        EnumVersion,
        EnumIndex,
        EnumCurrentField,
        BitSpan,
        TupleItem1,
        TupleItem2,
        EqDefaultField,
        NonRandWrappedDefault,
        NonRandWrappedOrdinal,
        NonRandWrappedOrdinalIgnoreCase,
        NonRandUnderlyingField,
        StringFirstChar,
        RuntimeClass,
        NativeHandle,
        HandleAddress,
        MethodTableFlags,
        PrimesData
    };

    enum TypeTag : uint8_t {
        TagNone,
        TagT,
        TagInt32,
        TagString,
        TagValueType,
        TagRuntimeType,
        TagHashSet,
        TagEntry,
        TagEntryArray,
        TagIntArray,
        TagICollection,
        TagIEqualityComparer,
        TagNonRandComparer,
        TagInternalStringComparer,
        TagEnumerator
    };

    static constexpr uint32_t value_category = 0x40000u;

    struct Site {
        Target call = Size;
        Field field = None;
        TypeTag type = TagNone;
        uint8_t flags = 0;  // bit 0: constrained call, bit 1: static String EqualityComparer<string>
    };

    struct Body {
        Function fn;
        std::vector<Site> sites;
        std::map<size_t, std::u16string> literals;
        uint32_t param_count = 0;  // total stack args incl. `this` (excluding newobj `this`)
        bool returns = false;
        bool is_ctor = false;
    };

    std::array<Body, Size> bodies;
    std::vector<int32_t> primes;
    const Module* module = nullptr;
    uint32_t integer_type = 0;
    uint32_t string_type = 0;
    uint32_t value_type = 0;
    uint32_t runtime_type = 0;
    size_t bytes = 0;
    size_t literal_units = 0;

    static bool is_hash_set_owner(Type owner) {
        return owner == Type{Kind::IntHashSet} || owner == string_hash_set_type;
    }

    static bool is_hash_iterator_owner(Type owner) {
        return owner == container_iterator(Kind::IntHashSet) || owner == string_hash_iterator;
    }

    static bool is_string_call(const Call& call) {
        return call.owner == string_hash_set_type || call.owner == string_hash_iterator;
    }

    static Target entry(const Call& call) {
        // Enumerable.ToHashSet shares SourceCtor's operand layout, but is a
        // static projection. Only instance members have a HashSet call target.
        if (call.builtin != Builtin::IntList || !call.signature.instance) return Size;
        const auto op = static_cast<ListOp>(call.id);
        if (is_hash_iterator_owner(call.owner)) {
            switch (op) {
            case ListOp::MoveNext: return EnumMoveNext;
            case ListOp::Current: return EnumCurrent;
            case ListOp::Dispose: return EnumDispose;
            default: return Size;
            }
        }
        if (!is_hash_set_owner(call.owner)) return Size;
        const auto arity = call.signature.parameters.size();
        switch (op) {
        case ListOp::Construct:
            return arity == 0 ? Ctor : arity == 1 ? CtorComparer : Size;
        case ListOp::CapacityCtor:
            return arity == 1 ? CtorCapacity : arity == 2 ? CtorCapacityComparer : Size;
        case ListOp::SourceCtor:
            return arity == 1 ? CtorSource : arity == 2 ? CtorSourceComparer : Size;
        case ListOp::Clear: return Clear;
        case ListOp::Contains: return Contains;
        case ListOp::Remove: return Remove;
        case ListOp::Count: return Count;
        case ListOp::Capacity: return Capacity;
        case ListOp::GetEnumerator: return GetEnumerator;
        case ListOp::Add: return Add;
        case ListOp::TryGetValue: return TryGetValue;
        case ListOp::Union: return UnionWith;
        case ListOp::Intersect: return IntersectWith;
        case ListOp::Except: return ExceptWith;
        case ListOp::SymmetricExcept: return SymmetricExceptWith;
        case ListOp::IsSubset: return IsSubsetOf;
        case ListOp::IsProperSubset: return IsProperSubsetOf;
        case ListOp::IsSuperset: return IsSupersetOf;
        case ListOp::IsProperSuperset: return IsProperSupersetOf;
        case ListOp::Overlaps: return Overlaps;
        case ListOp::SetEquals: return SetEquals;
        case ListOp::CopyTo:
            return arity == 1 ? CopyToArray : arity == 2 ? CopyToIndex : arity == 3 ? CopyToCount : Size;
        case ListOp::Comparer: return Comparer;
        case ListOp::EnsureCapacity: return EnsureCapacity;
        case ListOp::Trim: return TrimExcess;
        case ListOp::SetCapacity: return TrimExcessCapacity;
        default: return Size;
        }
    }
};

}  // namespace novaclr::vm::typed
#endif
