#ifndef NOVACLR_VM_TYPED_LINQ_H
#define NOVACLR_VM_TYPED_LINQ_H

#include <cstdint>

namespace novaclr::vm::typed {

// Deferred operators and terminals over checked Int32 sequences. The call signature
// distinguishes values, explicit fallbacks, indices, comparers and callbacks.
enum class LinqOp : uint32_t {
    First = 1, Last, Single, Count, Any, Sum, FirstOrDefault, LastOrDefault, SingleOrDefault,
    Contains, ElementAt, ElementAtOrDefault, Min, Max,
    LongCount, Average, SequenceEqual, ToArray, TryGetNonEnumeratedCount,
    ToList, FirstMatch, LastMatch, SingleMatch, FirstMatchOrDefault,
    LastMatchOrDefault, SingleMatchOrDefault, CountMatch, LongCountMatch,
    AnyMatch, All, MinSelect, MaxSelect, SumSelect, AverageSelect, MinBy, MaxBy,
    Aggregate, AggregateSeed, AggregateResult,
    AsEnumerable, Empty, Range, Repeat, Sequence, InfiniteSequence, TakeRange, Where, Select, Take, Skip,
    Distinct, Union, Intersect, Except,
    Append, Prepend, Concat, Reverse, DefaultIfEmpty, TakeLast, SkipLast,
    TakeWhile, SkipWhile,
    DistinctBy, UnionBy, IntersectBy, ExceptBy,
    SelectIndexed, WhereIndexed, TakeWhileIndexed, SkipWhileIndexed, Zip,
    Join, LeftJoin, RightJoin,
    Order, OrderDescending, OrderBy, OrderByDescending,
    ThenBy, ThenByDescending, CheckedEnumerable,
    // Non-generic terminals on checked Int64 arrays only.
    LongSum, LongMin, LongMax, LongAverage,
    NumericSelect, NumericSum, NumericAverage, NumericMax, NumericMin,
    AsyncOpen, AsyncCurrent, AsyncMove, AsyncDispose,
    ParallelAs, ParallelOrdered, ParallelUnordered, ParallelDegree, ParallelCancel
};

}  // namespace novaclr::vm::typed

#endif
