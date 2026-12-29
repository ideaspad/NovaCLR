#ifndef NOVACLR_VM_TYPED_SPAN_BIND_H
#define NOVACLR_VM_TYPED_SPAN_BIND_H

#include <cstdint>
#include <functional>
#include <vector>

namespace novaclr::vm::typed {

struct Module;
struct BindingRequest;
struct Call;
bool bind_spans(const BindingRequest& request, Call& result);
bool bind_constrained_interval(const Module& module, uint32_t token, uint32_t constraint, Call& result);
bool memory_extensions_owner(const BindingRequest& request);

enum class SpanOp : uint32_t {
    Empty = 1, ToArray, AsSpan, Equal, NotEqual, Clear, Fill, CopyTo, TryCopyTo,
    Reverse, Sort, SortPairs, BinarySearch, NullComparison, Replace, Overlaps, OverlapOffset,
    CommonPrefixLength, SequenceEqual, SequenceCompareTo, StartsWith, EndsWith,
    Trim, TrimStart, TrimEnd, Count, CountAny, Contains, IndexOf, LastIndexOf,
    ContainsAny, IndexOfAny, LastIndexOfAny,
    ContainsAnyExcept, IndexOfAnyExcept, LastIndexOfAnyExcept,
    ContainsAnyInRange, IndexOfAnyInRange, LastIndexOfAnyInRange,
    ContainsAnyExceptInRange, IndexOfAnyExceptInRange, LastIndexOfAnyExceptInRange,
    Pinnable, IndexCtor, IndexStart, IndexEnd, FromStart, FromEnd, IndexValue,
    IsFromEnd, GetOffset, IndexHash, RangeCtor, RangeAll, StartAt, EndAt,
    RangeStart, RangeEnd, ValueEquals, ValueText, SliceFromIndex, SliceFromRange,
    NullSearchValues, OffsetAndLength, NullReplaceValues, DefaultComparer, SpanText, UnsupportedObjectMethod,
    ValueObjectEquals, RangeHash,
    // Keep the retired byref constructor's audit operand 0x47 unused.
    GetEnumerator = 0x48, EnumeratorMoveNext, EnumeratorCurrent
};

// Nonnegative indices are encoded directly. From-end indices carry the
// bitwise complement, so ^0 remains distinct from 0 on an empty array.
constexpr uint32_t index_offset(uint32_t index, uint32_t length) {
    return index > INT32_MAX ? length - ~index : index;
}

// Views borrow managed storage for one call only. The storage key includes
// the backing kind. An absent second view has no getter, even an empty
// supplied span has a getter. No host pointer represents a managed address.
struct SpanView {
    uint64_t storage = 0;
    uint64_t byte_offset = 0;
    uint32_t length = 0;
    uint32_t element_size = 4;
    std::function<int32_t(uint32_t)> get;
    std::function<void(uint32_t, int32_t)> set;
};

struct SpanResult {
    int32_t value = 0;
    uint32_t start = 0;
    uint32_t count = 0;
    int32_t offset = 0;
};

// The interpreter handles Empty and ToArray directly. A returned slice is
// relative to the first view, preserving its storage and mutability.
SpanResult run_span(SpanOp op, const SpanView& first, const SpanView& second,
                    const std::vector<int32_t>& numbers, uint32_t method, uint32_t il);

}  // namespace novaclr::vm::typed

#endif
