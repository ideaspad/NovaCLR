#include "vm/typed/list_value.h"
#include "vm/typed/linked_list_add.h"
#include "vm/typed/int_map.h"
#include "vm/typed/linq.h"
#include "vm/typed/grouping.h"
#include "vm/typed/dynamic_bind.h"
#include "vm/typed/queryable.h"

#include "interp/arithmetic.h"
#include "vm/typed/array_bind.h"
#include "vm/typed/delegate_bind.h"
#include "vm/typed/span_bind.h"
#include <algorithm>
#include <atomic>
#include <iterator>
#include <map>
#include <unordered_set>
#include <utility>

namespace novaclr::vm::typed {
namespace {

constexpr Type list_type{Kind::IntList};
constexpr Type iterator_type{Kind::IntListEnumerator};
using Op = ListOp;

// Token zero is the ordering comparer already shared with span operations.
// Equality has a separate verified type and singleton identity.
constexpr Type equality_comparer{Kind::IntComparer, 1};
constexpr uint32_t equality_identity = 2;

bool owner(const Module& module, uint32_t row, bool iterator, bool closed_int = false) {
    if (!row || row > module.tables.count(27)) return false;
    Shape s(module, module.tables.blob(module.tables.get(27, row, 0)));
    uint32_t ref = 0;
    return s.take({0x15, static_cast<uint8_t>(iterator ? 0x11 : 0x12)}) &&
           s.type_ref(ref) && list_type_ref(module, ref, iterator) &&
           (s.end({1, 8}) || (closed_int && s.end({1, 0x13, 0})));
}

// MemberRef signatures use !0 even for a closed Int32 owner. Preserve the
// distinction between an index (I), an element (T) and a Boolean (B).
struct Entry {
    const char* name;
    Op op;
    char result;
    std::string_view arguments;
};

constexpr Entry entries[] = {
    {".ctor", Op::Construct, 'V', ""},
    {".ctor", Op::CapacityCtor, 'V', "I"},
    {".ctor", Op::SourceCtor, 'V', "S"},
    {"get_Count", Op::Count, 'I', ""},
    {"get_Capacity", Op::Capacity, 'I', ""},
    {"set_Capacity", Op::SetCapacity, 'V', "I"},
    {"EnsureCapacity", Op::EnsureCapacity, 'I', "I"},
    {"TrimExcess", Op::Trim, 'V', ""},
    {"get_Item", Op::Item, 'T', "I"},
    {"set_Item", Op::SetItem, 'V', "IT"},
    {"Add", Op::Add, 'V', "T"},
    {"AddRange", Op::AddRange, 'V', "S"},
    {"Insert", Op::Insert, 'V', "IT"},
    {"InsertRange", Op::InsertRange, 'V', "IS"},
    {"Remove", Op::Remove, 'B', "T"},
    {"RemoveAt", Op::RemoveAt, 'V', "I"},
    {"RemoveRange", Op::RemoveRange, 'V', "II"},
    {"Clear", Op::Clear, 'V', ""},
    {"Contains", Op::Contains, 'B', "T"},
    {"IndexOf", Op::IndexOf, 'I', "T"},
    {"IndexOf", Op::IndexOf, 'I', "TI"},
    {"IndexOf", Op::IndexOf, 'I', "TII"},
    {"LastIndexOf", Op::LastIndexOf, 'I', "T"},
    {"LastIndexOf", Op::LastIndexOf, 'I', "TI"},
    {"LastIndexOf", Op::LastIndexOf, 'I', "TII"},
    {"GetRange", Op::GetRange, 'L', "II"},
    {"Slice", Op::Slice, 'L', "II"},
    {"ToArray", Op::ToArray, 'A', ""},
    {"CopyTo", Op::CopyTo, 'V', "A"},
    {"CopyTo", Op::CopyTo, 'V', "AI"},
    {"CopyTo", Op::CopyTo, 'V', "IAII"},
    {"Reverse", Op::Reverse, 'V', ""},
    {"Reverse", Op::Reverse, 'V', "II"},
    {"Sort", Op::Sort, 'V', ""},
    {"Sort", Op::Sort, 'V', "D"},
    {"Sort", Op::Sort, 'V', "IID"},
    {"BinarySearch", Op::BinarySearch, 'I', "T"},
    {"BinarySearch", Op::BinarySearch, 'I', "TD"},
    {"BinarySearch", Op::BinarySearch, 'I', "IITD"},
    {"GetEnumerator", Op::GetEnumerator, 'E', ""},
    {"MoveNext", Op::MoveNext, 'B', ""},
    {"get_Current", Op::Current, 'T', ""},
    {"Dispose", Op::Dispose, 'V', ""}
};

bool match(const Module& module, Shape& shape, char tag, Type& type) {
    type = {Kind::I32};
    switch (tag) {
    case 'V': type = {}; return shape.take({1});
    case 'I': return shape.take({8});
    case 'T': return shape.take({0x13, 0});
    case 'U': return shape.take({0x13, 1});
    case 'O': type = {Kind::ByRef}; return shape.take({0x10, 0x13, 1});
    case 'D': case 'Q':
        type = tag == 'D' ? Type{Kind::IntComparer} : equality_comparer;
        return shape.take({0x15, 0x12}) &&
               shape.runtime(tag == 'D' ? "IComparer`1" : "IEqualityComparer`1", "System.Collections.Generic") &&
               shape.take({1, 0x13, 0});
    case 'R': type = {Kind::ByRef}; return shape.take({0x10, 0x13, 0});
    case 'B': return shape.take({2});
    case 'A': type = {Kind::Array}; return shape.take({0x1d, 0x13, 0});
    case 'S': case 'C':
        type = tag == 'S' ? Type{Kind::IntEnumerable} : Type{Kind::Null};
        return shape.take({0x15, 0x12}) &&
               shape.runtime(tag == 'S' ? "IEnumerable`1" : "IComparer`1", "System.Collections.Generic") &&
               shape.take({1, 0x13, 0});
    case 'L': case 'E': {
        uint32_t ref = 0;
        type = tag == 'E' ? iterator_type : list_type;
        return shape.take({0x15, static_cast<uint8_t>(tag == 'E' ? 0x11 : 0x12)}) && shape.type_ref(ref) &&
               list_type_ref(module, ref, tag == 'E') && shape.take({1, 0x13, 0});
    }
    default: return false;
    }
}

#include "vm/typed/readonly_builder.inc"

struct CallbackEntry {
    const char* name;
    Op op;
    char result;
    const char* family = "Predicate`1";
};

constexpr CallbackEntry callbacks[] = {
    {"Exists", Op::Exists, 'B'}, {"Find", Op::Find, 'T'}, {"FindAll", Op::FindAll, 'L'},
    {"FindLast", Op::FindLast, 'T'}, {"FindIndex", Op::FindIndex, 'I'},
    {"FindLastIndex", Op::FindLastIndex, 'I'}, {"TrueForAll", Op::TrueForAll, 'B'},
    {"RemoveAll", Op::RemoveAll, 'I'}, {"ForEach", Op::ForEach, 'V', "Action`1"},
    {"ConvertAll", Op::ConvertAll, 'L', "Converter`2"}, {"Sort", Op::CompareSort, 'V', "Comparison`1"}
};

bool callback_member(const BindingRequest& request, Call& result) {
    for (const auto& entry : callbacks) {
        if (entry.name != request.name) continue;
        const bool convert = entry.op == Op::ConvertAll;
        const bool ranged = entry.op == Op::FindIndex || entry.op == Op::FindLastIndex;
        if (request.instantiated != convert || request.method_arity != (convert ? 1u : 0u)) continue;
        for (uint8_t count = 1; count <= (ranged ? 3 : 1); ++count) {
            auto shape = request.shape;
            Signature sig{{}, {}, true};
            if (convert) {
                uint32_t ref = 0;
                if (!shape.take({0x30, 1, 1, 0x15, 0x12}) || !shape.type_ref(ref) ||
                    !list_type_ref(request.module, ref, false) || !shape.take({1, 0x1e, 0})) continue;
                sig.result = list_type;
            } else if (!shape.take({0x20, count}) || !match(request.module, shape, entry.result, sig.result)) {
                continue;
            }
            if ((count >= 2 && !shape.take({8})) || (count == 3 && !shape.take({8})) ||
                !shape.take({0x15, 0x12}) || !shape.runtime(entry.family)) continue;
            if (convert ? !shape.end({2, 0x13, 0, 0x1e, 0}) : !shape.end({1, 0x13, 0})) continue;
            auto callback = int_delegate_spec(request.module, entry.family);
            if (callback.kind == Kind::Void) callback = {Kind::Null};
            sig.parameters.assign(count - 1, {Kind::I32});
            sig.parameters.push_back(callback);
            result = {std::move(sig), list_type, request.token, Builtin::IntList, static_cast<uint32_t>(entry.op)};
            return true;
        }
    }
    return false;
}

Number integer(int32_t value) { return {Kind::I32, static_cast<uint32_t>(value)}; }
[[noreturn]] void range_error() { throw StorageError{6, "System.ArgumentOutOfRangeException"}; }
[[noreturn]] void argument_error() { throw StorageError{6, "System.ArgumentException"}; }
[[noreturn]] void null_argument() { throw StorageError{6, "System.ArgumentNullException"}; }
[[noreturn]] void no_instance() { throw StorageError{6, "System.NullReferenceException"}; }
[[noreturn]] void exhausted() { throw StorageError{7, "list storage limit"}; }

constexpr uint32_t item_limit = 1u << 20;
constexpr uint32_t list_limit = IntLists::list_limit;

// borrowed_view uses keys below 2^34 for arrays, stack and byte storage.
// A nested invocation can reuse a list id, but never an array key.
uint64_t next_array_key() {
    static std::atomic<uint64_t> next{uint64_t{1} << 34};
    auto key = next.load(std::memory_order_relaxed);
    for (;;) {
        if (key == UINT64_MAX) exhausted();
        if (next.compare_exchange_weak(key, key + 1, std::memory_order_relaxed)) return key;
    }
}

}  // namespace

namespace {

// Match the original MethodSpec declaration. A literal Int32 (I), a
// substituted source element (T) and a second method argument (U) differ
// even when the verified invocation projects all three to an Int32 slot.
struct Terminal {
    const char* name;
    LinqOp op;
    uint8_t arity;
    char result;
    std::string_view parameters;
};

constexpr Terminal terminals[] = {
    {"Sequence", LinqOp::Sequence, 1, 'S', "TTT"},
    {"InfiniteSequence", LinqOp::InfiniteSequence, 1, 'S', "TT"},
    {"Join", LinqOp::Join, 4, 'w', "SYabj"},
    {"Join", LinqOp::Join, 4, 'w', "SYabje"},
    {"LeftJoin", LinqOp::LeftJoin, 4, 'w', "SYabj"},
    {"LeftJoin", LinqOp::LeftJoin, 4, 'w', "SYabje"},
    {"RightJoin", LinqOp::RightJoin, 4, 'w', "SYabj"},
    {"RightJoin", LinqOp::RightJoin, 4, 'w', "SYabje"},
    {"DistinctBy", LinqOp::DistinctBy, 2, 'S', "SK"},
    {"DistinctBy", LinqOp::DistinctBy, 2, 'S', "SKN"},
    {"UnionBy", LinqOp::UnionBy, 2, 'S', "SSK"},
    {"UnionBy", LinqOp::UnionBy, 2, 'S', "SSKN"},
    {"IntersectBy", LinqOp::IntersectBy, 2, 'S', "SYK"},
    {"IntersectBy", LinqOp::IntersectBy, 2, 'S', "SYKN"},
    {"ExceptBy", LinqOp::ExceptBy, 2, 'S', "SYK"},
    {"ExceptBy", LinqOp::ExceptBy, 2, 'S', "SYKN"},
    {"Where", LinqOp::WhereIndexed, 1, 'S', "SH"},
    {"Select", LinqOp::SelectIndexed, 2, 'Y', "SG"},
    {"TakeWhile", LinqOp::TakeWhileIndexed, 1, 'S', "SH"},
    {"SkipWhile", LinqOp::SkipWhileIndexed, 1, 'S', "SH"},
    {"Zip", LinqOp::Zip, 3, 'M', "SYg"},
    {"Append", LinqOp::Append, 1, 'S', "ST"},
    {"Prepend", LinqOp::Prepend, 1, 'S', "ST"},
    {"Concat", LinqOp::Concat, 1, 'S', "SS"},
    {"Reverse", LinqOp::Reverse, 1, 'S', "S"},
    {"Reverse", LinqOp::Reverse, 1, 'S', "J"},
    {"DefaultIfEmpty", LinqOp::DefaultIfEmpty, 1, 'S', "S"},
    {"DefaultIfEmpty", LinqOp::DefaultIfEmpty, 1, 'S', "ST"},
    {"TakeLast", LinqOp::TakeLast, 1, 'S', "SI"},
    {"SkipLast", LinqOp::SkipLast, 1, 'S', "SI"},
    {"TakeWhile", LinqOp::TakeWhile, 1, 'S', "SP"},
    {"SkipWhile", LinqOp::SkipWhile, 1, 'S', "SP"},
    {"Order", LinqOp::Order, 1, 'O', "S"},
    {"Order", LinqOp::Order, 1, 'O', "SC"},
    {"OrderDescending", LinqOp::OrderDescending, 1, 'O', "S"},
    {"OrderDescending", LinqOp::OrderDescending, 1, 'O', "SC"},
    {"OrderBy", LinqOp::OrderBy, 2, 'O', "SK"},
    {"OrderBy", LinqOp::OrderBy, 2, 'O', "SKQ"},
    {"OrderByDescending", LinqOp::OrderByDescending, 2, 'O', "SK"},
    {"OrderByDescending", LinqOp::OrderByDescending, 2, 'O', "SKQ"},
    {"ThenBy", LinqOp::ThenBy, 2, 'O', "OK"},
    {"ThenBy", LinqOp::ThenBy, 2, 'O', "OKQ"},
    {"ThenByDescending", LinqOp::ThenByDescending, 2, 'O', "OK"},
    {"ThenByDescending", LinqOp::ThenByDescending, 2, 'O', "OKQ"},
    {"AsEnumerable", LinqOp::AsEnumerable, 1, 'S', "S"},
    {"Empty", LinqOp::Empty, 1, 'S', ""},
    {"Repeat", LinqOp::Repeat, 1, 'S', "TI"},
    {"Where", LinqOp::Where, 1, 'S', "SP"},
    {"Select", LinqOp::Select, 2, 'Y', "SK"},
    {"Take", LinqOp::Take, 1, 'S', "SI"},
    {"Skip", LinqOp::Skip, 1, 'S', "SI"},
    {"Distinct", LinqOp::Distinct, 1, 'S', "S"},
    {"Distinct", LinqOp::Distinct, 1, 'S', "SE"},
    {"Union", LinqOp::Union, 1, 'S', "SS"},
    {"Union", LinqOp::Union, 1, 'S', "SSE"},
    {"Intersect", LinqOp::Intersect, 1, 'S', "SS"},
    {"Intersect", LinqOp::Intersect, 1, 'S', "SSE"},
    {"Except", LinqOp::Except, 1, 'S', "SS"},
    {"Except", LinqOp::Except, 1, 'S', "SSE"},
    {"ToList", LinqOp::ToList, 1, 'L', "S"},
    {"First", LinqOp::FirstMatch, 1, 'T', "SP"},
    {"Last", LinqOp::LastMatch, 1, 'T', "SP"},
    {"Single", LinqOp::SingleMatch, 1, 'T', "SP"},
    {"FirstOrDefault", LinqOp::FirstMatchOrDefault, 1, 'T', "SP"},
    {"FirstOrDefault", LinqOp::FirstMatchOrDefault, 1, 'T', "SPT"},
    {"LastOrDefault", LinqOp::LastMatchOrDefault, 1, 'T', "SP"},
    {"LastOrDefault", LinqOp::LastMatchOrDefault, 1, 'T', "SPT"},
    {"SingleOrDefault", LinqOp::SingleMatchOrDefault, 1, 'T', "SP"},
    {"SingleOrDefault", LinqOp::SingleMatchOrDefault, 1, 'T', "SPT"},
    {"Any", LinqOp::AnyMatch, 1, 'B', "SP"},
    {"All", LinqOp::All, 1, 'B', "SP"},
    {"Count", LinqOp::CountMatch, 1, 'I', "SP"},
    {"LongCount", LinqOp::LongCountMatch, 1, 'W', "SP"},
    {"ElementAt", LinqOp::ElementAt, 1, 'T', "SX"},
    {"ElementAtOrDefault", LinqOp::ElementAtOrDefault, 1, 'T', "SX"},
    {"Contains", LinqOp::Contains, 1, 'B', "STE"},
    {"SequenceEqual", LinqOp::SequenceEqual, 1, 'B', "SSE"},
    {"Min", LinqOp::Min, 1, 'T', "SC"},
    {"Max", LinqOp::Max, 1, 'T', "SC"},
    {"Sum", LinqOp::SumSelect, 1, 'I', "SF"},
    {"Average", LinqOp::AverageSelect, 1, 'D', "SF"},
    {"Min", LinqOp::MinSelect, 1, 'I', "SF"},
    {"Max", LinqOp::MaxSelect, 1, 'I', "SF"},
    {"Min", LinqOp::MinSelect, 2, 'U', "SK"},
    {"Max", LinqOp::MaxSelect, 2, 'U', "SK"},
    {"MinBy", LinqOp::MinBy, 2, 'T', "SK"},
    {"MaxBy", LinqOp::MaxBy, 2, 'T', "SK"},
    {"MinBy", LinqOp::MinBy, 2, 'T', "SKQ"},
    {"MaxBy", LinqOp::MaxBy, 2, 'T', "SKQ"},
    {"Aggregate", LinqOp::Aggregate, 1, 'T', "SA"},
    {"Aggregate", LinqOp::AggregateSeed, 2, 'U', "SUR"},
    {"Aggregate", LinqOp::AggregateResult, 3, 'V', "SURZ"}
};

Type function_type(const Module& module, bool binary, bool predicate) {
    const auto& tables = module.tables;
    for (uint32_t row = 1; row <= tables.count(27); ++row) {
        Shape shape(module, tables.blob(tables.get(27, row, 0)));
        if (!shape.take({0x15, 0x12}) || !shape.runtime(binary ? "Func`3" : "Func`2")) continue;
        const auto result = static_cast<uint8_t>(predicate ? 2 : 8);
        if (binary ? shape.end({3, 8, 8, result}) : shape.end({2, 8, result})) {
            return {Kind::Delegate, 0x1b000000u | row};
        }
    }
    return {Kind::Null};
}

bool terminal_part(const Module& module, Shape& sig, char tag, Type& type) {
    constexpr auto ns = "System.Collections.Generic";
    type = {Kind::I32};
    switch (tag) {
    case 'I': return sig.take({8});
    case 'B': return sig.take({2});
    case 'W': type = {Kind::I64}; return sig.take({10});
    case 'D': type = {Kind::F64}; return sig.take({13});
    case 'T': case 'U': case 'V': return sig.take({0x1e, static_cast<uint8_t>(tag - 'T')});
    case 'X': type = {Kind::IndexValue}; return sig.take({0x11}) && sig.runtime("Index");
    case 'J': type = {Kind::Array}; return sig.take({0x1d, 0x1e, 0});
    case 'O': {
        uint32_t ref = 0;
        type = {Kind::IntOrdered};
        return sig.take({0x15, 0x12}) && sig.type_ref(ref) &&
               assembly_type_ref(module, ref & 0xffffffu, "IOrderedEnumerable`1", "System.Linq",
                   "System.Linq, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0") &&
               sig.take({1, 0x1e, 0});
    }
    case 'a': case 'b':
        type = function_type(module, false, false);
        return sig.take({0x15, 0x12}) && sig.runtime("Func`2") &&
               sig.take({2, 0x1e, static_cast<uint8_t>(tag == 'b'), 0x1e, 2});
    case 'j':
        type = function_type(module, true, false);
        return sig.take({0x15, 0x12}) && sig.runtime("Func`3") &&
               sig.take({3, 0x1e, 0, 0x1e, 1, 0x1e, 3});
    case 'e':
        type = {Kind::Null};
        return sig.take({0x15, 0x12}) && sig.runtime("IEqualityComparer`1", ns) && sig.take({1, 0x1e, 2});
    case 'w':
        type = {Kind::IntEnumerable};
        return sig.take({0x15, 0x12}) && sig.runtime("IEnumerable`1", ns) && sig.take({1, 0x1e, 3});
    case 'S': case 'Y': case 'M':
        type = {Kind::IntEnumerable};
        return sig.take({0x15, 0x12}) && sig.runtime("IEnumerable`1", ns) &&
               sig.take({1, 0x1e, static_cast<uint8_t>(tag == 'M' ? 2 : tag == 'Y')});
    case 'E': case 'C': case 'Q': case 'N':
        type = {Kind::Null};
        return sig.take({0x15, 0x12}) && sig.runtime(tag == 'E' || tag == 'N' ? "IEqualityComparer`1" : "IComparer`1", ns) &&
               sig.take({1, 0x1e, static_cast<uint8_t>(tag == 'Q' || tag == 'N')});
    case 'L': {
        uint32_t ref = 0;
        type = list_type;
        return sig.take({0x15, 0x12}) && sig.type_ref(ref) && list_type_ref(module, ref, false) &&
               sig.take({1, 0x1e, 0});
    }
    case 'G': case 'H': case 'g':
        if (!sig.take({0x15, 0x12}) || !sig.runtime("Func`3") || !sig.take({3, 0x1e, 0})) return false;
        type = function_type(module, true, tag == 'H');
        if (tag == 'g') return sig.take({0x1e, 1, 0x1e, 2});
        return tag == 'G' ? sig.take({8, 0x1e, 1}) : sig.take({8, 2});
    case 'A': case 'R':
        if (!sig.take({0x15, 0x12}) || !sig.runtime("Func`3")) return false;
        type = function_type(module, true, false);
        return tag == 'A' ? sig.take({3, 0x1e, 0, 0x1e, 0, 0x1e, 0})
                          : sig.take({3, 0x1e, 1, 0x1e, 0, 0x1e, 1});
    case 'P': case 'F': case 'K': case 'Z':
        if (!sig.take({0x15, 0x12}) || !sig.runtime("Func`2") ||
            !sig.take({2, 0x1e, static_cast<uint8_t>(tag == 'Z')})) return false;
        type = function_type(module, false, tag == 'P');
        if (tag == 'P' || tag == 'F') return sig.take({static_cast<uint8_t>(tag == 'P' ? 2 : 8)});
        return sig.take({0x1e, static_cast<uint8_t>(tag == 'Z' ? 2 : 1)});
    default: return false;
    }
}

#include "vm/typed/async_query_bind.inc"
#include "vm/typed/parallel_query_bind.inc"

#include "vm/typed/queryable_bind.inc"

}  // namespace

#include "vm/typed/immutable_array_bind.inc"

#include "vm/typed/grouping_bind.inc"

bool bind_linq_value(const BindingRequest& request, Call& result) {
    if (bind_async_query(request, result)) return true;
    if (bind_parallel_query(request, result)) return true;
    if (bind_immutable_array(request, result)) return true;
    if (bind_grouping(request, result)) return true;
    if (bind_queryable(request, result)) return true;
    constexpr std::string_view assembly =
        "System.Linq, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if ((request.parent & 7) != 1 ||
        !assembly_type_ref(request.module, request.parent >> 3, "Enumerable", "System.Linq", assembly)) return false;
    if (!request.instantiated) {
        auto shape = request.shape;
        if (request.name != "Range" || request.method_arity || !shape.take({0, 2, 0x15, 0x12}) ||
            !shape.runtime("IEnumerable`1", "System.Collections.Generic") || !shape.end({1, 8, 8, 8})) return false;
        result = {{{Kind::IntEnumerable}, {{Kind::I32}, {Kind::I32}}, false}, {}, request.token,
                  Builtin::LinqArray, static_cast<uint32_t>(LinqOp::Range)};
        return true;
    }
    for (const auto& method : terminals) {
        if (method.name != request.name || method.arity != request.method_arity) continue;
        auto shape = request.shape;
        Signature signature{};
        if (!shape.take({0x10, method.arity, static_cast<uint8_t>(method.parameters.size())}) ||
            !terminal_part(request.module, shape, method.result, signature.result)) continue;
        for (const auto tag : method.parameters) {
            Type type;
            if (!terminal_part(request.module, shape, tag, type)) break;
            signature.parameters.push_back(type);
        }
        if (signature.parameters.size() != method.parameters.size() || !shape.end()) continue;
        result = {std::move(signature), {}, request.token, Builtin::LinqArray, static_cast<uint32_t>(method.op)};
        return true;
    }
    return false;
}

// Pull one item at a time. Acquisition of the next source belongs to
// MoveNext, so an early exit never touches a later Concat or a skipped tail.
namespace {
using Query = linq::IntQuery;

// Each traversal gets a fresh index and key dictionary. For ExceptBy and
// IntersectBy the second input supplies keys, not elements to be projected.
class ProjectionCursor final : public linq::IntEnumerator {
public:
    ProjectionCursor(LinqOp op, IntQueries::Source source, IntQueries::Source second,
                     IntQueries::Projection callback, gc::Heap& heap)
        : op_(op), source_(std::move(source)), second_(std::move(second)), callback_(std::move(callback)) {
        if (op_ <= LinqOp::ExceptBy) keys_ = std::make_unique<collections::IntDictionary>(heap);
    }

    bool move_next() override {
        if (closed_) return false;
        if (!active_) {
            if (op_ == LinqOp::IntersectBy || op_ == LinqOp::ExceptBy) {
                second_().for_each([this](int32_t n) {
                    keys_->try_add(n, 0);
                    return true;
                });
            }
            input_ = std::make_unique<Query>(source_());
            active_ = input_->enumerate();
            if (op_ == LinqOp::Zip) {
                other_ = std::make_unique<Query>(second_());
                right_ = other_->enumerate();
            }
        }
        while (active_->move_next()) {
            const auto n = active_->current();
            if (keys_) {
                const auto key = callback_(n, 0);
                int32_t ignored;
                const bool keep = op_ == LinqOp::IntersectBy
                    ? keys_->remove(key, ignored) : keys_->try_add(key, 0);
                if (!keep) continue;
            } else if (right_) {
                if (!right_->move_next()) break;
                current_ = callback_(n, right_->current());
                return true;
            } else if (!done_skipping_) {
                if (index_ == INT32_MAX) throw StorageError{6, "System.OverflowException"};
                const auto projected = callback_(n, ++index_);
                if (op_ == LinqOp::SelectIndexed) {
                    current_ = projected;
                    return true;
                }
                if (op_ == LinqOp::TakeWhileIndexed && !projected) break;
                if (op_ == LinqOp::WhereIndexed && !projected) continue;
                if (op_ == LinqOp::SkipWhileIndexed) {
                    if (projected) continue;
                    done_skipping_ = true;
                }
            }
            current_ = n;
            return true;
        }
        if (op_ == LinqOp::UnionBy && second_) {
            auto prior = std::move(active_);
            prior->dispose();
            source_ = std::move(second_);
            second_ = {};
            return move_next();
        }
        dispose();
        return false;
    }

    int32_t current() const override { return current_; }

    void dispose() override {
        closed_ = true;
        if (right_) {
            auto cursor = std::move(right_);
            cursor->dispose();
        }
        if (active_) {
            auto cursor = std::move(active_);
            cursor->dispose();
        }
    }

private:
    LinqOp op_;
    IntQueries::Source source_, second_;
    IntQueries::Projection callback_;
    std::unique_ptr<Query> input_, other_;
    std::unique_ptr<linq::IntEnumerator> active_, right_;
    std::unique_ptr<collections::IntDictionary> keys_;
    int32_t current_ = 0;
    int32_t index_ = -1;
    bool done_skipping_ = false;
    bool closed_ = false;
};

// A finite sequence stops before passing the inclusive endpoint, even if
// Int32 addition would wrap. InfiniteSequence instead wraps on each step.
class ProgressionCursor final : public linq::IntEnumerator {
public:
    ProgressionCursor(int32_t start, int32_t step, int32_t end, bool infinite)
        : current_(start), step_(step), end_(end), infinite_(infinite) {}

    bool move_next() override {
        if (closed_) return false;
        if (count_ != 0) {
            const int64_t next = int64_t{current_} + step_;
            if (!infinite_ && (step_ > 0 ? next > end_ : next < end_)) {
                dispose();
                return false;
            }
            current_ = interp::signed_bits(static_cast<uint32_t>(next));
        }
        if (++count_ > (1u << 20)) throw StorageError{7, "generated sequence limit"};
        return true;
    }

    int32_t current() const override { return current_; }
    void dispose() override { closed_ = true; }

private:
    int32_t current_, step_, end_;
    bool infinite_;
    bool closed_ = false;
    uint32_t count_ = 0;
};

// Start the driving sequence first. Only after it yields an item may the
// lookup side run. Equal keys preserve insertion order, including duplicates.
class JoinCursor final : public linq::IntEnumerator {
public:
    JoinCursor(LinqOp op, IntQueries::Source driver, IntQueries::Source lookup,
               Query::Selector driving_key, Query::Selector lookup_key, IntQueries::Projection project)
        : op_(op), driver_(std::move(driver)), lookup_(std::move(lookup)),
          driving_key_(std::move(driving_key)), lookup_key_(std::move(lookup_key)), project_(std::move(project)) {}

    bool move_next() override {
        if (closed_) return false;
        if (!active_) {
            input_ = std::make_unique<Query>(driver_());
            active_ = input_->enumerate();
            if (!active_->move_next()) return finish();
            size_t count = 0;
            lookup_().for_each([&](int32_t item) {
                if (++count > (1u << 20)) throw StorageError{7, "LINQ join lookup limit"};
                groups_[lookup_key_(item)].push_back(item);
                return true;
            });
            if (groups_.empty() && op_ == LinqOp::Join) return finish();
        } else if (matches_ && position_ < matches_->size()) {
            return emit((*matches_)[position_++]);
        } else if (!active_->move_next()) {
            return finish();
        }
        do {
            item_ = active_->current();
            const auto found = groups_.find(driving_key_(item_));
            if (found != groups_.end()) {
                matches_ = &found->second;
                position_ = 1;
                return emit(matches_->front());
            }
            if (op_ != LinqOp::Join) return emit(0);
        } while (active_->move_next());
        return finish();
    }

    int32_t current() const override { return current_; }

    void dispose() override {
        closed_ = true;
        if (active_) {
            auto cursor = std::move(active_);
            cursor->dispose();
        }
    }

private:
    bool finish() {
        dispose();
        return false;
    }

    bool emit(int32_t other) {
        current_ = op_ == LinqOp::RightJoin ? project_(other, item_) : project_(item_, other);
        return true;
    }

    LinqOp op_;
    IntQueries::Source driver_, lookup_;
    Query::Selector driving_key_, lookup_key_;
    IntQueries::Projection project_;
    std::unique_ptr<Query> input_;
    std::unique_ptr<linq::IntEnumerator> active_;
    std::map<int32_t, std::vector<int32_t>> groups_;
    const std::vector<int32_t>* matches_ = nullptr;
    size_t position_ = 0;
    int32_t item_ = 0, current_ = 0;
    bool closed_ = false;
};

class SequenceCursor final : public linq::IntEnumerator {
public:
    SequenceCursor(LinqOp op, Query input, Query::Selector callback, int32_t value,
                   std::function<Query()> next)
        : op_(op), input_(std::move(input)), callback_(std::move(callback)),
          value_(value), next_(std::move(next)) {}

    SequenceCursor(Query input, std::vector<IntQueries::SortKey> keys)
        : op_(LinqOp::OrderBy), input_(std::move(input)), value_(0), keys_(std::move(keys)) {}

    bool move_next() override {
        if (finished_) return false;
        const bool first = !started_;
        started_ = true;
        if (first && op_ == LinqOp::Prepend) return emit(value_);
        if (op_ == LinqOp::Reverse || op_ >= LinqOp::Order || op_ == LinqOp::TakeLast) {
            if (first) buffer();
            if (items_.empty()) return false;
            const auto n = items_.front();
            items_.pop_front();
            return emit(n);
        }
        if (!active_) active_ = input_.enumerate();
        while (active_->move_next()) {
            const auto n = active_->current();
            if (op_ == LinqOp::TakeWhile && !callback_(n)) {
                dispose();
                return false;
            }
            if (op_ == LinqOp::SkipWhile && skipping_) {
                if (callback_(n)) continue;
                skipping_ = false;
            }
            if (op_ == LinqOp::SkipLast && value_ > 0) {
                if (items_.size() == static_cast<size_t>(value_)) {
                    current_ = items_.front();
                    items_.pop_front();
                    items_.push_back(n);
                    return true;
                }
                push(n);
                continue;
            }
            return emit(n);
        }
        dispose();
        if (next_) {
            input_ = next_();
            next_ = {};
            finished_ = false;
            return move_next();
        }
        return (op_ == LinqOp::Append || (first && op_ == LinqOp::DefaultIfEmpty)) && emit(value_);
    }

    int32_t current() const override { return current_; }

    void dispose() override {
        finished_ = true;
        if (active_) {
            auto current = std::move(active_);
            current->dispose();
        }
    }

private:
    bool emit(int32_t n) {
        current_ = n;
        return true;
    }

    void push(int32_t n) {
        if (items_.size() >= item_limit) exhausted();
        items_.push_back(n);
    }

    void buffer() {
        input_.for_each([&](int32_t n) {
            if (op_ == LinqOp::TakeLast && items_.size() == static_cast<size_t>(value_)) items_.pop_front();
            push(n);
            return true;
        });
        if (op_ == LinqOp::TakeLast) return;
        if (op_ == LinqOp::Reverse) {
            std::reverse(items_.begin(), items_.end());
            return;
        }
        if (keys_.size() == 1 && !keys_.front().selector) {
            std::sort(items_.begin(), items_.end());
            if (keys_.front().descending) std::reverse(items_.begin(), items_.end());
            return;
        }
        // Compute the whole primary column before invoking any secondary
        // selector. Sort indices so equal keys keep their source order.
        if (keys_.empty() || items_.size() > item_limit / keys_.size()) exhausted();
        std::vector<std::vector<int32_t>> columns(keys_.size());
        for (size_t i = 0; i < keys_.size(); ++i) {
            columns[i].reserve(items_.size());
            const auto& project = keys_[i].selector;
            for (auto n : items_) columns[i].push_back(project ? project(n) : n);
        }
        std::vector<size_t> order;
        order.reserve(items_.size());
        for (size_t i = 0; i < items_.size(); ++i) order.push_back(i);
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            for (size_t i = 0; i < keys_.size(); ++i) {
                const auto x = columns[i][a], y = columns[i][b];
                if (x != y) return keys_[i].descending ? x > y : x < y;
            }
            return false;
        });
        const auto unsorted = std::move(items_);
        items_.clear();
        for (auto i : order) items_.push_back(unsorted[i]);
    }

    LinqOp op_;
    Query input_;
    Query::Selector callback_;
    int32_t value_;
    std::function<Query()> next_;
    std::vector<IntQueries::SortKey> keys_;
    std::unique_ptr<linq::IntEnumerator> active_;
    std::deque<int32_t> items_;
    int32_t current_ = 0;
    bool started_ = false;
    bool finished_ = false;
    bool skipping_ = true;
};
}  // namespace

linq::IntQuery IntQueries::sequence(int32_t start, int32_t step, int32_t end, bool infinite) {
    return Query([start, step, end, infinite] {
        return std::make_unique<ProgressionCursor>(start, step, end, infinite);
    });
}

linq::IntQuery IntQueries::joined(LinqOp op, Source outer, Source inner,
                                    Query::Selector outer_key, Query::Selector inner_key, Projection result) {
    if (op == LinqOp::RightJoin) {
        std::swap(outer, inner);
        std::swap(outer_key, inner_key);
    }
    return Query([op, outer = std::move(outer), inner = std::move(inner),
                  outer_key = std::move(outer_key), inner_key = std::move(inner_key), result = std::move(result)] {
        return std::make_unique<JoinCursor>(op, outer, inner, outer_key, inner_key, result);
    });
}

linq::IntQuery IntQueries::ordered(Query input, std::vector<SortKey> keys) {
    return Query([input = std::move(input), keys = std::move(keys)] {
        return std::make_unique<SequenceCursor>(input, keys);
    });
}

linq::IntQuery IntQueries::extend(LinqOp op, Query input, Query::Selector callback,
                                  int32_t value, std::function<Query()> next) {
    if (op == LinqOp::TakeLast || op == LinqOp::SkipLast) {
        int32_t count = 0;
        if (input.try_get_non_enumerated_count(count)) {
            const auto split = std::max(0, count - value);
            input = op == LinqOp::TakeLast ? input.skip(split) : input.take(split);
            // The from-end iterator still has no cheap non-enumerated count.
            value = 0;
            op = LinqOp::SkipLast;
        }
    }
    return Query([op, input = std::move(input), callback = std::move(callback),
                  value, next = std::move(next)] {
        return std::make_unique<SequenceCursor>(op, input, callback, value, next);
    });
}

linq::IntQuery IntQueries::projected(LinqOp op, Source source, Source second,
                                      Projection callback, gc::Heap& heap) {
    return Query([op, source = std::move(source), second = std::move(second),
                  callback = std::move(callback), &heap] {
        return std::make_unique<ProjectionCursor>(op, source, second, callback, heap);
    });
}

uint32_t IntQueries::create(LinqOp op, Number source, Number argument, Number second,
                            Number outer_key, Number inner_key) {
    Node node{op, source, argument, second, outer_key, inner_key, 1, 1};
    for (const auto input : {source, argument, second}) {
        if (input.kind != Kind::IntEnumerable) continue;
        const auto child = get(static_cast<uint32_t>(input.bits));
        node.depth = std::max(node.depth, child.depth + 1);
        node.work += child.work;
    }
    // Reusing the same plan as both sides of Union can grow traversal
    // exponentially while the number of distinct handles stays small.
    if (nodes_.size() >= 4096 || node.depth > 32 || node.work > 512) {
        throw StorageError{7, "deferred LINQ plan limit"};
    }
    nodes_.push_back(node);
    return static_cast<uint32_t>(nodes_.size());
}

bool IntQueries::collection(uint32_t id) const {
    // IList partitions, Range and Repeat implement ICollection<int>.
    // A cheap Count alone (e.g. Select) does not imply a bulk CopyTo.
    auto node = get(id);
    while (node.op == LinqOp::Take || node.op == LinqOp::Skip) {
        if (node.source.kind == Kind::Array || node.source.kind == Kind::IntList) return true;
        if (node.source.kind != Kind::IntEnumerable) return false;
        node = get(static_cast<uint32_t>(node.source.bits));
    }
    return node.op == LinqOp::Range || node.op == LinqOp::Repeat;
}

void IntQueries::append_roots(std::vector<uint64_t>& roots, std::set<uint32_t>& delegates,
                              std::set<uint32_t>& lists, uint32_t id) const {
    if (!id) return;
    const auto node = get(id);
    for (const auto input : {node.source, node.argument, node.second, node.outer_key, node.inner_key}) {
        const auto ref = static_cast<uint32_t>(input.bits);
        if (!ref) continue;
        if (input.kind == Kind::IntEnumerable) append_roots(roots, delegates, lists, ref);
        if (input.kind == Kind::IntList) lists.insert(ref);
        if (input.kind == Kind::Array || input.kind == Kind::Object) roots.push_back(ref);
        if (input.kind == Kind::Delegate) delegates.insert(ref);
    }
}

int32_t IntLists::length(uint32_t id) const {
    return static_cast<int32_t>(lists_.at(id - 1).size());
}

int32_t IntLists::item(uint32_t id, int32_t index) const {
    const auto& list = lists_.at(id - 1);
    if (index < 0 || static_cast<size_t>(index) >= list.size()) range_error();
    return list.data[index];
}

const std::vector<int32_t>& IntLists::items(uint32_t id) const {
    return items(id, 8);
}

const std::vector<int32_t>& IntLists::items(uint32_t id, uint8_t element) const {
    if (!id || id > lists_.size()) throw StorageError{3, "invalid array owner"};
    const auto& list = lists_.at(id - 1);
    const auto words = closed_list_words(element);
    if (!words || !list.array_backed || list.element != element || list.data.size() != list.capacity ||
        list.capacity % words || list.count > list.capacity / words)
        throw StorageError{3, "invalid list array"};
    return list.data;
}

SpanView IntLists::read_span(uint32_t id, int32_t offset, int32_t count) const {
    items(id);
    const auto size = length(id);
    if (offset < 0 || offset > size || count < 0 || count > size - offset) {
        range_error();
    }
    const auto& list = lists_.at(id - 1);
    if (!list.array_key) list.array_key = next_array_key();
    SpanView view;
    view.storage = list.array_key;
    view.byte_offset = static_cast<uint64_t>(offset) * sizeof(int32_t);
    view.length = static_cast<uint32_t>(count);
    // No vector or element address survives a safepoint. Capacity changes
    // can replace the backing array without invalidating list enumerators.
    view.get = [this, id, offset, count, key = list.array_key, snapshot = list.version](uint32_t index) {
        if (index >= static_cast<uint32_t>(count)) {
            throw StorageError{6, "System.IndexOutOfRangeException"};
        }
        const auto& current = lists_.at(id - 1);
        if (current.version != snapshot || current.array_key != key) {
            throw StorageError{6, "System.InvalidOperationException"};
        }
        return item(id, offset + static_cast<int32_t>(index));
    };
    view.set = [](uint32_t, int32_t) { throw StorageError{3, "readonly list span"}; };
    return view;
}

SpanView IntLists::array_span(uint32_t id, int32_t offset, int32_t count, bool read_only) {
    items(id);
    auto& list = lists_.at(id - 1);
    const auto size = static_cast<int32_t>(list.count);
    if (offset < 0 || offset > size || count < 0 || count > size - offset) range_error();
    if (!list.array_key) list.array_key = next_array_key();
    SpanView view;
    view.storage = list.array_key;
    view.byte_offset = static_cast<uint64_t>(offset) * sizeof(int32_t);
    view.length = static_cast<uint32_t>(count);
    const auto element = [this, id, offset, limit = view.length, key = view.storage,
                          backing = list.views.acquire(allocated_)](uint32_t index) -> int32_t& {
        if (backing->owner.expired()) throw StorageError{3, "expired list array"};
        if (index >= limit) throw StorageError{6, "System.IndexOutOfRangeException"};
        const auto at = static_cast<uint32_t>(offset) + index;
        if (backing->detached) return backing->retired.at(at);
        auto& current = lists_.at(id - 1);
        if (current.array_key != key) throw StorageError{3, "untracked list replacement"};
        return current.data.at(at);
    };
    view.get = [element](uint32_t index) { return element(index); };
    view.set = [element, read_only](uint32_t index, int32_t value) {
        if (read_only) throw StorageError{3, "readonly list span"};
        element(index) = value;
    };
    return view;
}

Number IntLists::materialize(std::vector<int32_t> values, bool array_backed) {
    const auto count = static_cast<uint32_t>(values.size());
    return create(std::move(values), count, array_backed);
}

namespace {

Type iterator_spec(const Module& module, uint32_t row) {
    const auto& t = module.tables;
    if (!row || row > t.count(27)) return {};
    Shape spec(module, t.blob(t.get(27, row, 0)));
    uint32_t token = 0;
    if (!spec.take({0x15, 0x11}) || !spec.type_ref(token) || !spec.end({1, 8})) return {};
    if (list_type_ref(module, token, true)) return iterator_type;
    return iterator_ref(module, token);
}

Type string_iterator_spec(const Module& module, uint32_t row) {
    const auto& t = module.tables;
    if (!row || row > t.count(27)) return {};
    Shape spec(module, t.blob(t.get(27, row, 0)));
    uint32_t token = 0;
    if (!spec.take({0x15, 0x11}) || !spec.type_ref(token) || !spec.end({1, 0x0e})) return {};
    if (iterator_ref(module, token) == container_iterator(Kind::IntHashSet)) return string_hash_iterator;
    return {};
}

bool bind_entry(const BindingRequest& request, bool iterator, Call& result) {
    for (const auto& entry : entries) {
        if (iterator != (entry.op > Op::GetEnumerator) || entry.name != request.name) continue;
        auto shape = request.shape;
        Signature sig{{}, {}, true};
        if (!shape.take({0x20, static_cast<uint8_t>(entry.arguments.size())}) ||
            !match(request.module, shape, entry.result, sig.result)) continue;
        for (const auto tag : entry.arguments) {
            Type type;
            if (!match(request.module, shape, tag, type)) break;
            sig.parameters.push_back(type);
        }
        if (sig.parameters.size() != entry.arguments.size() || !shape.end()) continue;
        result = {std::move(sig), iterator ? iterator_type : list_type, request.token,
                  Builtin::IntList, static_cast<uint32_t>(entry.op)};
        return true;
    }
    return false;
}

bool bind_dispose(const Module& module, uint32_t token, Type iterator, Call& result) {
    const auto row = token & 0xffffffu;
    const auto& t = module.tables;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 1 || !runtime_type(module, parent >> 3, "IDisposable") ||
        t.string(t.get(10, row, 1)) != "Dispose" ||
        !Shape(module, t.blob(t.get(10, row, 2))).end({0x20, 0, 1})) return false;
    result = {{{}, {}, true}, iterator, token, Builtin::IntList, static_cast<uint32_t>(Op::Dispose)};
    return true;
}

bool bind_int_comparer(const BindingRequest& request, uint32_t token, Call& result) {
    constexpr auto assembly =
        "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    constexpr auto ns = "System.Collections.Generic";
    const auto row = token & 0xffffffu;
    const auto& module = request.module;
    auto sig = request.shape;
    if (request.name == "Compare" &&
        (assembly_type_ref(module, row, "Comparer`1", ns, assembly) || runtime_type(module, row, "IComparer`1", ns)) &&
        sig.end({0x20, 2, 8, 0x13, 0, 0x13, 0})) {
        result = {{{Kind::I32}, {{Kind::I32}, {Kind::I32}}, true}, {Kind::IntComparer}, request.token,
                  Builtin::IntList, static_cast<uint32_t>(Op::CompareInt)};
        return true;
    }
    const bool concrete = assembly_type_ref(module, row, "EqualityComparer`1", ns, assembly);
    if (!concrete && !runtime_type(module, row, "IEqualityComparer`1", ns)) return false;
    uint32_t returned = 0;
    if (concrete && request.name == "get_Default" && sig.take({0, 0, 0x15, 0x12}) &&
        sig.type_ref(returned) && returned == token && sig.end({1, 0x13, 0})) {
        result = {{equality_comparer, {}, false}, {}, request.token, Builtin::IntList,
                  static_cast<uint32_t>(Op::DefaultEquality)};
    } else if (request.name == "Equals" && sig.end({0x20, 2, 2, 0x13, 0, 0x13, 0})) {
        result = {{{Kind::I32}, {{Kind::I32}, {Kind::I32}}, true}, equality_comparer, request.token,
                  Builtin::IntList, static_cast<uint32_t>(Op::EqualInt)};
    } else if (request.name == "GetHashCode" && sig.end({0x20, 1, 8, 0x13, 0})) {
        result = {{{Kind::I32}, {{Kind::I32}}, true}, equality_comparer, request.token,
                  Builtin::IntList, static_cast<uint32_t>(Op::HashInt)};
    } else {
        return false;
    }
    return true;
}

#include "vm/typed/immutable_bind.inc"

bool bind_linear(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity) return false;
    const auto row = request.parent >> 3;
    const auto& t = request.module.tables;
    if (!row || row > t.count(27)) return false;
    Shape spec(request.module, t.blob(t.get(27, row, 0)));
    auto iterator = iterator_spec(request.module, row);
    if (iterator.kind == Kind::Void) iterator = string_iterator_spec(request.module, row);
    if (iterator.kind == Kind::IntListEnumerator && iterator.token) {
        const bool is_string = iterator == string_hash_iterator;
        if (!is_string && iterator.token > static_cast<uint32_t>(IteratorFamily::Sorted)) return false;
        Op op;
        Type returned;
        if (request.name == "MoveNext" && request.shape.end({0x20, 0, 2})) {
            op = Op::MoveNext;
            returned = {Kind::I32};
        } else if (request.name == "get_Current" && request.shape.end({0x20, 0, 0x13, 0})) {
            op = Op::Current;
            returned = is_string ? Type{Kind::String} : Type{Kind::I32};
        } else if (request.name == "Dispose" && request.shape.end({0x20, 0, 1})) {
            op = Op::Dispose;
        } else {
            return false;
        }
        result = {{returned, {}, true}, iterator, request.token, Builtin::IntList, static_cast<uint32_t>(op)};
        return true;
    }
    uint32_t token = 0;
    if (!spec.take({0x15, 0x12}) || !spec.type_ref(token)) return false;
    auto str_spec = spec;
    auto int_spec = spec;
    if (int_spec.end({1, 8}) && bind_int_comparer(request, token, result)) return true;
    const bool string_hash = str_spec.end({1, 0x0e}) &&
        linear_container_kind(request.module, token) == Kind::IntHashSet;
    const auto kind = string_hash ? Kind::IntHashSet :
        spec.end({1, 8}) ? linear_container_kind(request.module, token) :
        spec.end({2, 8, 8}) && sorted_list_ref(request.module, token) ? Kind::IntSortedList : Kind::Void;
    if (!list_container(kind)) return false;
    if (immutable_kind(kind)) return false;
    if (request.name == "GetEnumerator") {
        const auto returned = string_hash ? string_hash_iterator : container_iterator(kind);
        const auto expected = container_iterator(kind);
        auto sig = request.shape;
        uint32_t inner = 0;
        if (returned.kind == Kind::Void || !sig.take({0x20, 0, 0x15, 0x11}) ||
            !sig.type_ref(inner) || iterator_ref(request.module, inner) != expected ||
            !sig.end({1, 0x13, 0})) return false;
        result = {{returned, {}, true}, string_hash ? string_hash_set_type : Type{kind}, request.token,
                  Builtin::IntList, static_cast<uint32_t>(Op::GetEnumerator)};
        return true;
    }
    const bool queue = kind == Kind::IntQueue;
    const Entry members[] = {
        {".ctor", Op::Construct, 'V', ""},
        {".ctor", Op::CapacityCtor, 'V', "I"},
        {".ctor", Op::SourceCtor, 'V', "S"},
        {"get_Count", Op::Count, 'I', ""},
        {"get_Capacity", Op::Capacity, 'I', ""},
        {"Clear", Op::Clear, 'V', ""},
        {"Contains", Op::Contains, 'B', "T"},
        {"CopyTo", Op::CopyTo, 'V', "AI"},
        {"EnsureCapacity", Op::EnsureCapacity, 'I', "I"},
        {"TrimExcess", Op::Trim, 'V', ""},
        {"TrimExcess", Op::SetCapacity, 'V', "I"},
        {"ToArray", Op::ToArray, 'A', ""},
        {"Peek", Op::Peek, 'T', ""},
        {"TryPeek", Op::TryPeek, 'B', "R"},
        {queue ? "Enqueue" : "Push", Op::Add, 'V', "T"},
        {queue ? "Dequeue" : "Pop", Op::TakeItem, 'T', ""},
        {queue ? "TryDequeue" : "TryPop", Op::TryTakeItem, 'B', "R"}
    };
    constexpr Entry sorted[] = {
        {".ctor", Op::Construct, 'V', ""},
        {".ctor", Op::CapacityCtor, 'V', "I"},
        {".ctor", Op::Construct, 'V', "D"},
        {".ctor", Op::CapacityCtor, 'V', "ID"},
        {"get_Comparer", Op::Comparer, 'D', ""},
        {"get_Count", Op::Count, 'I', ""},
        {"get_Capacity", Op::Capacity, 'I', ""},
        {"set_Capacity", Op::SetCapacity, 'V', "I"},
        {"TrimExcess", Op::Trim, 'V', ""},
        {"Add", Op::Add, 'V', "TU"},
        {"Remove", Op::Remove, 'B', "T"},
        {"RemoveAt", Op::RemoveAt, 'V', "I"},
        {"Clear", Op::Clear, 'V', ""},
        {"get_Item", Op::Item, 'U', "T"},
        {"set_Item", Op::SetItem, 'V', "TU"},
        {"ContainsKey", Op::ContainsKey, 'B', "T"},
        {"ContainsValue", Op::ContainsValue, 'B', "U"},
        {"GetKeyAtIndex", Op::KeyAt, 'T', "I"},
        {"GetValueAtIndex", Op::ValueAt, 'U', "I"},
        {"SetValueAtIndex", Op::SetValueAt, 'V', "IU"},
        {"IndexOfKey", Op::IndexOfKey, 'I', "T"},
        {"IndexOfValue", Op::IndexOfValue, 'I', "U"},
        {"TryGetValue", Op::TryGetValue, 'B', "TO"}
    };
    constexpr Entry collection[] = {
        {".ctor", Op::Construct, 'V', ""},
        {"get_Count", Op::Count, 'I', ""},
        {"get_Item", Op::Item, 'T', "I"},
        {"set_Item", Op::SetItem, 'V', "IT"},
        {"Add", Op::Add, 'V', "T"},
        {"Clear", Op::Clear, 'V', ""},
        {"Contains", Op::Contains, 'B', "T"},
        {"CopyTo", Op::CopyTo, 'V', "AI"},
        {"IndexOf", Op::IndexOf, 'I', "T"},
        {"Insert", Op::Insert, 'V', "IT"},
        {"Remove", Op::Remove, 'B', "T"},
        {"RemoveAt", Op::RemoveAt, 'V', "I"}
    };
    constexpr Entry sets[] = {
        {".ctor", Op::Construct, 'V', ""},
        {".ctor", Op::SourceCtor, 'V', "S"},
        {"get_Count", Op::Count, 'I', ""},
        {"Add", Op::Add, 'B', "T"},
        {"Clear", Op::Clear, 'V', ""},
        {"Contains", Op::Contains, 'B', "T"},
        {"Remove", Op::Remove, 'B', "T"},
        {"CopyTo", Op::CopyTo, 'V', "A"},
        {"CopyTo", Op::CopyTo, 'V', "AI"},
        {"CopyTo", Op::CopyTo, 'V', "AII"},
        {"TryGetValue", Op::TryGetValue, 'B', "TR"},
        {"UnionWith", Op::Union, 'V', "S"},
        {"ExceptWith", Op::Except, 'V', "S"},
        {"IntersectWith", Op::Intersect, 'V', "S"},
        {"SymmetricExceptWith", Op::SymmetricExcept, 'V', "S"},
        {"IsSubsetOf", Op::IsSubset, 'B', "S"},
        {"IsSupersetOf", Op::IsSuperset, 'B', "S"},
        {"IsProperSubsetOf", Op::IsProperSubset, 'B', "S"},
        {"IsProperSupersetOf", Op::IsProperSuperset, 'B', "S"},
        {"Overlaps", Op::Overlaps, 'B', "S"},
        {"SetEquals", Op::SetEquals, 'B', "S"}
    };
    constexpr Entry ordered[] = {
        {".ctor", Op::Construct, 'V', "D"},
        {".ctor", Op::SourceCtor, 'V', "SD"},
        {"get_Comparer", Op::Comparer, 'D', ""},
        {"get_Min", Op::Minimum, 'T', ""},
        {"get_Max", Op::Maximum, 'T', ""}
    };
    constexpr Entry hashed[] = {
        {".ctor", Op::Construct, 'V', "Q"},
        {".ctor", Op::CapacityCtor, 'V', "IQ"},
        {".ctor", Op::SourceCtor, 'V', "SQ"},
        {"get_Comparer", Op::Comparer, 'Q', ""},
        {".ctor", Op::CapacityCtor, 'V', "I"},
        {"get_Capacity", Op::Capacity, 'I', ""},
        {"EnsureCapacity", Op::EnsureCapacity, 'I', "I"},
        {"TrimExcess", Op::Trim, 'V', ""},
        {"TrimExcess", Op::SetCapacity, 'V', "I"}
    };
    constexpr Entry string_hashed[] = {
        {".ctor", Op::CapacityCtor, 'V', "I"},
        {"get_Capacity", Op::Capacity, 'I', ""},
        {"EnsureCapacity", Op::EnsureCapacity, 'I', "I"},
        {"TrimExcess", Op::Trim, 'V', ""},
        {"TrimExcess", Op::SetCapacity, 'V', "I"}
    };
    const auto match_part = [&](Shape& shape, char tag, Type& type) {
        if (!string_hash) return match(request.module, shape, tag, type);
        switch (tag) {
        case 'T': type = {Kind::String}; return shape.take({0x13, 0});
        case 'R': type = {Kind::ReferenceAddress}; return shape.take({0x10, 0x13, 0});
        case 'A': type = {Kind::StringArray}; return shape.take({0x1d, 0x13, 0});
        case 'S':
            type = {Kind::StringList};
            return shape.take({0x15, 0x12}) && shape.runtime("IEnumerable`1", "System.Collections.Generic") &&
                   shape.take({1, 0x13, 0});
        default: return match(request.module, shape, tag, type);
        }
    };
    const auto bind = [&](const auto& candidates) {
        for (const auto& entry : candidates) {
            if (entry.name != request.name) continue;
            auto shape = request.shape;
            Signature sig{{}, {}, true};
            if (!shape.take({0x20, static_cast<uint8_t>(entry.arguments.size())}) ||
                !match_part(shape, entry.result, sig.result)) continue;
            for (const auto tag : entry.arguments) {
                Type type;
                if (!match_part(shape, tag, type)) break;
                sig.parameters.push_back(type);
            }
            if (sig.parameters.size() != entry.arguments.size() || !shape.end()) continue;
            result = {std::move(sig), string_hash ? string_hash_set_type : Type{kind}, request.token,
                      Builtin::IntList, static_cast<uint32_t>(entry.op)};
            return true;
        }
        return false;
    };
    if (string_hash) return bind(sets) || bind(string_hashed);
    if (kind == Kind::IntSortedList) return bind(sorted);
    if (kind == Kind::IntCollection) return bind(collection);
    if (kind == Kind::IntSortedSet) return bind(sets) || bind(ordered);
    if (kind == Kind::IntHashSet) return bind(sets) || bind(hashed);
    return bind(members);
}

}  // namespace

#include "persistent_int.inc"

bool bind_list_value(const BindingRequest& request, Call& result) {
    if (bind_immutable_list(request, result)) return true;
    if (persistent::bind(request, result)) return true;
    if ((request.parent & 7u) == 1 && request.instantiated && request.method_arity == 1 &&
        request.method_argument_tag == 8 &&
        assembly_type_ref(request.module, request.parent >> 3, "CollectionExtensions", "System.Collections.Generic",
            "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0")) {
        const bool insert = request.name == "InsertRange";
        const bool copy = request.name == "CopyTo";
        if (!insert && !copy && request.name != "AddRange") return false;
        // Match the declaration's method variable in both List<!!0> and the span.
        auto sig = request.shape;
        uint32_t ref = 0;
        if (!sig.take({0x10, 1, static_cast<uint8_t>(insert ? 3 : 2), 1, 0x15, 0x12}) ||
            !sig.type_ref(ref) || !list_type_ref(request.module, ref, false) ||
            !sig.take({1, 0x1e, 0}) || (insert && !sig.take({8})) ||
            !sig.take({0x15, 0x11}) || !sig.runtime(copy ? "Span`1" : "ReadOnlySpan`1") ||
            !sig.end({1, 0x1e, 0})) return false;
        Signature signature{{}, {list_type}, false};
        if (insert) signature.parameters.push_back({Kind::I32});
        signature.parameters.push_back({copy ? Kind::Span : Kind::ReadOnlySpan});
        const auto op = copy ? Op::CopyToSpan : insert ? Op::InsertSpan : Op::AddSpan;
        result = {std::move(signature), list_type, request.token, Builtin::IntList, static_cast<uint32_t>(op)};
        return true;
    }
    if ((request.parent & 7u) != 4) return false;
    if (bind_readonly_builder(request, result)) return true;
    if (bind_linear(request, result)) return true;
    const bool iterator = owner(request.module, request.parent >> 3, true);
    if (!iterator && !owner(request.module, request.parent >> 3, false)) return false;
    if (!iterator && callback_member(request, result)) return true;
    if (request.instantiated || request.method_arity) return false;
    if (!iterator && request.name == "AsReadOnly") {
        auto shape = request.shape;
        if (!shape.take({0x20, 0, 0x15, 0x12}) ||
            !shape.runtime("ReadOnlyCollection`1", "System.Collections.ObjectModel") ||
            !shape.end({1, 0x13, 0})) return false;
        result = {{{Kind::ReadOnlyArray}, {}, true}, list_type, request.token, Builtin::IntList,
                  static_cast<uint32_t>(Op::AsReadOnly)};
        return true;
    }
    return bind_entry(request, iterator, result);
}

bool bind_constrained_list(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto row = token & 0xffffffu;
    const auto& t = module.tables;
    if (constraint >> 24 != 0x1b || token >> 24 != 10 || !row || row > t.count(10)) return false;
    auto iterator = iterator_spec(module, constraint & 0xffffffu);
    if (iterator.kind == Kind::Void) iterator = string_iterator_spec(module, constraint & 0xffffffu);
    if (iterator.token == static_cast<uint32_t>(IteratorFamily::PersistentQueue) ||
        iterator.token == static_cast<uint32_t>(IteratorFamily::PersistentStack)) return false;
    if (iterator.kind == Kind::Void) return false;
    return bind_dispose(module, token, iterator, result);
}

bool bind_imported_list_cursor(const Module& module, const Function& fn, uint32_t token,
                               uint32_t constraint, Call& result) {
    const auto row = token & 0xffffffu;
    const auto& t = module.tables;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    // Only the declaring type's !0 can close a List<T> or its nested
    // Enumerator here. Keep the MemberRef's original open signature.
    const bool closed = fn.declaring_arguments.size() == 1 && fn.declaring_arguments.front() == Type{Kind::I32};
    if (constraint)
        return constraint >> 24 == 27 && owner(module, constraint & 0xffffffu, true, closed) &&
               bind_dispose(module, token, iterator_type, result);
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4) return false;
    const auto name = t.string(t.get(10, row, 1));
    const bool iterator = name != "GetEnumerator";
    if (!owner(module, parent >> 3, iterator, closed)) return false;
    const BindingRequest request{module, token, fn.method->token, parent, name,
                                 Shape(module, t.blob(t.get(10, row, 2))), false, true};
    return bind_entry(request, iterator, result);
}

Number IntLists::create(std::vector<int32_t> values, uint32_t capacity, bool array_backed) {
    if (lists_.size() >= list_limit || capacity > item_limit - allocated_) exhausted();
    const auto count = array_backed ? static_cast<uint32_t>(values.size()) : 0u;
    if (count > capacity) throw StorageError{3, "invalid initial array length"};
    if (array_backed) values.resize(capacity);
    else values.reserve(capacity);
    lists_.push_back({std::move(values), capacity, 0, 0, count, {}, {}, {}, {}});
    lists_.back().array_backed = array_backed;
    allocated_ += capacity;
    return {Kind::IntList, static_cast<uint32_t>(lists_.size())};
}

void IntLists::reserve(List& list, uint32_t capacity) {
    if (capacity < list.size()) range_error();
    if (list.array_backed && capacity == list.capacity) return;
    auto credit = ListArrayViews::credit(&list.views, list.capacity);
    if (capacity > item_limit - allocated_ + credit) exhausted();
    if (list.array_backed) {
        std::vector<int32_t> next(capacity);
        std::copy_n(list.data.begin(), list.count, next.begin());
        credit = ListArrayViews::replace(&list.views, list.data, next);
        list.array_key = 0;
    } else if (capacity < list.capacity) {
        std::vector<int32_t> next;
        next.reserve(capacity);
        next.assign(list.data.begin(), list.data.end());
        list.data.swap(next);
    } else {
        list.data.reserve(capacity);
    }
    if (capacity != list.capacity) std::vector<int32_t>{}.swap(list.builder_spare);
    allocated_ = allocated_ - credit + capacity;
    list.capacity = capacity;
}

void IntLists::ensure(List& list, uint32_t required) {
    if (required > list.capacity) {
        reserve(list, std::max(required, list.capacity ? list.capacity * 2 : 4u));
    }
}

void IntLists::List::insert(size_t offset, const int32_t* first, size_t amount) {
    if (!array_backed) {
        data.insert(data.begin() + offset, first, first + amount);
        return;
    }
    if (offset > count || count > data.size() || amount > data.size() - count)
        throw StorageError{3, "invalid list insertion"};
    std::move_backward(data.begin() + offset, data.begin() + count, data.begin() + count + amount);
    std::copy_n(first, amount, data.begin() + offset);
    count += static_cast<uint32_t>(amount);
}

void IntLists::List::erase(size_t offset, size_t amount) {
    if (!amount) return;
    if (!array_backed) {
        data.erase(data.begin() + offset, data.begin() + offset + amount);
        return;
    }
    if (offset > count || count > data.size() || amount > count - offset)
        throw StorageError{3, "invalid list removal"};
    // For Int32, Remove and Clear leave the unused tail intact.
    std::move(data.begin() + offset + amount, data.begin() + count, data.begin() + offset);
    count -= static_cast<uint32_t>(amount);
}

void IntLists::insert_range(uint32_t id, int32_t index, const std::vector<int32_t>& values) {
    auto& list = lists_.at(id - 1);
    if (index < 0 || static_cast<size_t>(index) > list.size()) range_error();
    if (values.empty()) return;
    if (values.size() > item_limit - list.size()) exhausted();
    ensure(list, static_cast<uint32_t>(list.size() + values.size()));
    list.insert(index, values.data(), values.size());
    ++list.version;
}

uint32_t IntLists::allocate_floating(uint8_t element) {
    if (closed_list_kind(element) == Kind::Void) throw StorageError{3, "invalid list element"};
    const auto id = create({}, 0, true);
    lists_.back().element = element;
    return static_cast<uint32_t>(id.bits);
}

uint32_t IntLists::allocate_int_sorted_list() {
    const auto id = create({}, 0, true);
    lists_.back().element = 8;
    return static_cast<uint32_t>(id.bits);
}

IntLists::SortedIntStorage IntLists::sorted_int_storage(uint32_t id) {
    if (!id || id > lists_.size()) throw StorageError{3, "invalid sorted list owner"};
    auto& list = lists_[id - 1];
    if (!list.array_backed || list.element != 8) throw StorageError{3, "wrong sorted list storage"};
    return {list.data, list.mapped, list.count, list.capacity, list.version, allocated_, item_limit};
}

ListAddStorage IntLists::add_storage(uint32_t id) {
    return add_storage(id, 8);
}

uint32_t IntLists::allocate_int_queue() {
    auto created = create({}, 0);
    lists_.back().head = 0;
    lists_.back().count = 0;
    return static_cast<uint32_t>(created.bits);
}

IntLists::QueueIntStorage IntLists::queue_storage(uint32_t id) {
    if (!id || id > lists_.size()) throw StorageError{3, "invalid linked Queue owner"};
    auto& list = lists_[id - 1];
    if (list.array_backed || list.element != 8 || list.data.size() != list.capacity ||
        list.count > list.capacity)
        throw StorageError{3, "wrong Queue<Int32> storage"};
    return {list.data, list.head, list.count, list.capacity, list.version, allocated_, item_limit};
}

ListAddStorage IntLists::add_storage(uint32_t id, uint8_t element) {
    if (!id || id > lists_.size()) throw StorageError{3, "invalid linked Add owner"};
    auto& list = lists_[id - 1];
    if (!list.array_backed || list.element != element) throw StorageError{3, "wrong list Add storage"};
    return {list.data, list.count, list.capacity, list.version, list.array_key, allocated_, item_limit, true,
            &list.views, element};
}

uint32_t IntLists::allocate_stack() {
    const auto id = create({}, 0, false);
    return static_cast<uint32_t>(id.bits);
}

ListAddStorage IntLists::stack_storage(uint32_t id) {
    if (!id || id > lists_.size()) throw StorageError{3, "invalid linked Stack owner"};
    auto& list = lists_[id - 1];
    if (list.array_backed || list.head != 0 || list.data.size() != list.capacity || list.count > list.capacity)
        throw StorageError{3, "wrong Stack storage"};
    return {list.data, list.count, list.capacity, list.version, list.array_key, allocated_, item_limit, false,
            nullptr, 8};
}

uint32_t IntLists::version(uint32_t id) const {
    if (!id) no_instance();
    return lists_.at(id - 1).version;
}

void IntLists::transfer(ListOp op, uint32_t id, int32_t index, const SpanView& view) {
    if (!id) null_argument();
    const auto& list = lists_.at(id - 1);
    if (op == Op::CopyToSpan) {
        if (list.size() > view.length) argument_error();
        for (uint32_t i = 0; i < list.size(); ++i) view.set(i, list.data[i]);
        return;
    }
    if (op == Op::AddSpan) index = static_cast<int32_t>(list.size());
    if (index < 0 || static_cast<size_t>(index) > list.size()) range_error();
    if (view.length > item_limit - list.size()) exhausted();
    // Finish borrowing the caller's elements before growing or shifting list storage.
    std::vector<int32_t> values;
    values.reserve(view.length);
    for (uint32_t i = 0; i < view.length; ++i) values.push_back(view.get(i));
    insert_range(id, index, values);
}

uint32_t IntLists::start_iterator(IteratorFamily family) {
    if (family != IteratorFamily::Sorted) return 0;
    // Copied SortedSet enumerators share the traversal stack, but each
    // value slot retains its own Current. Here the shared state is an
    // index into sorted storage guarded by the collection version.
    if (sorted_positions_.size() >= item_limit) exhausted();
    sorted_positions_.push_back(0);
    return static_cast<uint32_t>(sorted_positions_.size());
}

bool IntLists::advance(IteratorFamily family, uint32_t id, uint32_t snapshot, uint32_t& position,
                       uint32_t& current) {
    if (!id) no_instance();
    if (family == IteratorFamily::List) return move_next(id, snapshot, position, current);
    const auto& list = lists_.at(id - 1);
    if (list.version != snapshot) throw StorageError{6, "System.InvalidOperationException"};
    if (family == IteratorFamily::Hash) {
        if (list.hash.active) {
            if (list.hash.entries) {
                while (position < static_cast<uint32_t>(list.hash.entry_count)) {
                    const auto& e = (*list.hash.entries)[position++];
                    if (e.next >= -1) {
                        current = e.value;
                        return true;
                    }
                }
            }
            current = 0;
            return false;
        }
        // Removal does not invalidate a HashSet enumerator. Its cursor is
        // the next slot number, not an index into the packed live values.
        const auto it = std::lower_bound(list.slots.begin(), list.slots.end(), position);
        if (it != list.slots.end()) {
            current = static_cast<uint32_t>(list.data[it - list.slots.begin()]);
            position = *it + 1;
            return true;
        }
    } else if (family == IteratorFamily::Sorted) {
        auto& next = sorted_positions_.at(position - 1);
        if (next < list.count) {
            current = static_cast<uint32_t>(list.data[next++]);
            return true;
        }
    } else if (family == IteratorFamily::Queue || family == IteratorFamily::Stack) {
        if (position < list.count) {
            const auto kind = family == IteratorFamily::Queue ? Kind::IntQueue : Kind::IntStack;
            current = static_cast<uint32_t>(linear_item(kind, id, static_cast<int32_t>(position++)));
            return true;
        }
    } else {
        throw StorageError{5, "unsupported collection iterator"};
    }
    current = 0;
    return false;
}

bool IntLists::move_next(uint32_t id, uint32_t snapshot, uint32_t& position, uint32_t& current) const {
    if (version(id) != snapshot) throw StorageError{6, "System.InvalidOperationException"};
    const auto& list = lists_.at(id - 1);
    if (position < list.size()) {
        current = static_cast<uint32_t>(list.data[position++]);
        return true;
    }
    current = 0;
    return false;
}

Number IntLists::read_only(Storage& storage, const Call& call, uint32_t receiver, const std::vector<Number>& args) {
    Op op;
    switch (static_cast<ArrayOp>(call.id)) {
    case ArrayOp::Length: op = Op::Count; break;
    case ArrayOp::Item: op = Op::Item; break;
    case ArrayOp::Contains: op = Op::Contains; break;
    case ArrayOp::IndexOf: op = Op::IndexOf; break;
    case ArrayOp::CopyTo: op = Op::CopyTo; break;
    default: throw StorageError{5, "unsupported read-only list operation"};
    }
    Call target{};
    target.id = static_cast<uint32_t>(op);
    return invoke(storage, target, unwrap(receiver), args);
}

Number IntLists::invoke_callback(Storage& storage, uint32_t id, ListOp op, const std::vector<Number>& args,
                                 const std::function<int32_t(int32_t, int32_t)>& invoke) {
    if (!id) no_instance();
    auto& list = lists_.at(id - 1);
    auto& data = list.data;
    const auto size = static_cast<int32_t>(list.size());
    const auto arg = [&](size_t i) { return interp::signed_bits(static_cast<uint32_t>(args.at(i).bits)); };
    const bool backwards = op == Op::FindLast || op == Op::FindLastIndex;
    if (op != Op::FindIndex && !args.back().bits) null_argument();
    const auto start = args.size() >= 2 ? arg(0) : (backwards ? size - 1 : 0);
    if (backwards ? (size ? start < 0 || start >= size : start != -1) : (start < 0 || start > size)) {
        range_error();
    }
    const auto available = backwards ? start + 1 : size - start;
    const auto count = args.size() == 3 ? arg(1) : available;
    if (count < 0 || count > available) range_error();
    if (!args.back().bits) null_argument();

    const auto initial = list.version;
    const auto apply = [&](int32_t a, int32_t b) {
        const auto result = invoke(a, b);
        // No references into the contiguous buffer survive managed code.
        // ForEach detects mutation by version even on the last element.
        if (initial != list.version) {
            if (op == Op::ForEach) throw StorageError{6, "System.InvalidOperationException"};
            throw StorageError{5, "unsupported list mutation in callback"};
        }
        return result;
    };
    if (op == Op::CompareSort) {
        sort_with_callback(storage, data, size, apply);
        ++list.version;
        return {Kind::Void, 0};
    }

    std::vector<int32_t> output;
    if (op == Op::ConvertAll) output.reserve(list.size());
    int32_t kept = 0;
    for (int32_t step = 0; step < count; ++step) {
        const auto index = backwards ? start - step : start + step;
        const auto value = apply(data[index], 0);
        switch (op) {
        case Op::Exists: if (value) return integer(1); break;
        case Op::Find: case Op::FindLast: if (value) return integer(data[index]); break;
        case Op::FindIndex: case Op::FindLastIndex: if (value) return integer(index); break;
        case Op::TrueForAll: if (!value) return integer(0); break;
        case Op::ForEach: break;
        case Op::RemoveAll:
            if (!value) data[kept++] = data[index];
            break;
        case Op::FindAll: if (value) output.push_back(data[index]); break;
        case Op::ConvertAll: output.push_back(value); break;
        default: throw StorageError{3, "invalid list callback operation"};
        }
    }
    switch (op) {
    case Op::Exists: case Op::Find: case Op::FindLast: return integer(0);
    case Op::FindIndex: case Op::FindLastIndex: return integer(-1);
    case Op::TrueForAll: return integer(1);
    case Op::ForEach: return {Kind::Void, 0};
    case Op::RemoveAll:
        if (kept != size) {
            list.erase(kept, size - kept);
            ++list.version;
        }
        return integer(size - kept);
    case Op::FindAll: {
        uint32_t capacity = 0;
        while (capacity < output.size()) capacity = capacity ? capacity * 2 : 4;
        return create(std::move(output), capacity, list.array_backed);
    }
    case Op::ConvertAll: return create(std::move(output), size, list.array_backed);
    default: throw StorageError{3, "invalid list callback result"};
    }
}

#include "vm/typed/set_value.inc"
#include "vm/typed/immutable_array_value.inc"

uint32_t map_capacity(uint32_t minimum) { return hash_capacity(minimum); }
Type map_delegate_type(const Module& module, bool binary) { return function_type(module, binary, false); }
#include "vm/typed/sorted_list.inc"
#include "vm/typed/immutable_list.inc"

uint32_t IntLists::create_hash_table(bool is_string) {
    if (lists_.size() >= list_limit) exhausted();
    lists_.push_back({});
    auto& list = lists_.back();
    list.hash.active = true;
    list.hash.is_string = is_string;
    return static_cast<uint32_t>(lists_.size());
}

void IntLists::ensure_hash_table(uint32_t id) {
    if (!id || id > lists_.size()) no_instance();
    auto& list = lists_[id - 1];
    if (list.hash.active) return;
    const uint32_t old_cap = list.capacity;
    const uint32_t size = old_cap ? hash_capacity(old_cap) : (list.count ? hash_capacity(list.count) : 0u);
    if (size) {
        hash_charge(old_cap, size * 2u);
        list.hash.buckets = std::make_shared<std::vector<int32_t>>(size, 0);
        list.hash.entries = std::make_shared<std::vector<HashEntry>>(size);
        const uint64_t mult = UINT64_MAX / static_cast<uint64_t>(size) + 1u;
        list.hash.fast_mod_multiplier = mult;
        int32_t n = 0;
        for (uint32_t i = 0; i < list.count; ++i) {
            const int32_t v = list.data[i];
            const uint32_t h = static_cast<uint32_t>(v);
            const uint32_t b = static_cast<uint32_t>(((((mult * h) >> 32) + 1u) * size) >> 32);
            auto& entry = (*list.hash.entries)[static_cast<size_t>(n)];
            entry.hash_code = v;
            entry.next = (*list.hash.buckets)[b] - 1;
            entry.value = h;
            (*list.hash.buckets)[b] = n + 1;
            ++n;
        }
        list.hash.entry_count = n;
    } else if (old_cap) {
        hash_charge(old_cap, 0);
    }
    list.hash.free_list = -1;
    list.hash.free_count = 0;
    list.hash.active = true;
    list.data.clear();
    list.positions.clear();
    list.slots.clear();
    list.free_slots.clear();
    list.capacity = 0;
    list.count = 0;
}

IntLists::HashTable& IntLists::hash_table(uint32_t id) {
    if (!id || id > lists_.size()) no_instance();
    auto& h = lists_[id - 1].hash;
    if (!h.active) throw StorageError{3, "uninitialized HashSet table"};
    return h;
}

const IntLists::HashTable& IntLists::hash_table(uint32_t id) const {
    if (!id || id > lists_.size()) no_instance();
    const auto& h = lists_[id - 1].hash;
    if (!h.active) throw StorageError{3, "uninitialized HashSet table"};
    return h;
}

uint32_t& IntLists::hash_version(uint32_t id) {
    if (!id || id > lists_.size()) no_instance();
    return lists_[id - 1].version;
}

void IntLists::hash_charge(uint32_t old_words, uint32_t new_words) {
    if (old_words > allocated_) throw StorageError{3, "invalid HashSet allocation credit"};
    if (new_words > item_limit - (allocated_ - old_words)) exhausted();
    allocated_ = allocated_ - old_words + new_words;
}

int32_t IntLists::linear_length(uint32_t id) const {
    const auto& list = lists_.at(id - 1);
    if (list.hash.active) return list.hash.entry_count - list.hash.free_count;
    return static_cast<int32_t>(list.count);
}

int32_t IntLists::linear_item(Kind kind, uint32_t id, int32_t index) const {
    const auto& buffer = lists_.at(id - 1);
    if (buffer.hash.active) {
        if (index < 0 || !buffer.hash.entries) range_error();
        int32_t seen = 0;
        for (int32_t i = 0; i < buffer.hash.entry_count; ++i) {
            const auto& e = (*buffer.hash.entries)[static_cast<size_t>(i)];
            if (e.next >= -1) {
                if (seen == index) return interp::signed_bits(e.value);
                ++seen;
            }
        }
        range_error();
    }
    const auto i = static_cast<uint32_t>(index);
    if (i >= buffer.count) range_error();
    if (immutable_kind(kind)) return buffer.data[i];
    if (int_set_kind(kind) || kind == Kind::IntCollection) return buffer.data[i];
    return buffer.data[kind == Kind::IntQueue ? (buffer.head + i) % buffer.capacity : buffer.count - 1 - i];
}

Number IntLists::from_sequence(Kind kind, std::vector<int32_t> values, bool collection) {
    if (values.size() > item_limit) exhausted();
    const auto count = static_cast<uint32_t>(values.size());
    if (int_set_kind(kind)) {
        const bool hash = kind == Kind::IntHashSet;
        auto result = create({}, hash && collection && count ? hash_capacity(count) : 0);
        auto& set = lists_.back();
        for (const auto value : values) set_add(set, hash, value);
        if (hash && set.count && set.capacity / set.count > 3) set_trim(set, set.count);
        result.kind = kind;
        return result;
    }
    uint32_t capacity = count;
    if (!collection && count) {
        capacity = 4;
        while (capacity < count) capacity *= 2;
    }
    auto result = create(std::move(values), capacity);
    auto& buffer = lists_.back();
    buffer.count = count;
    buffer.data.resize(capacity);
    result.kind = kind;
    return result;
}

Number IntLists::linear(Kind kind, ListOp op, Storage& storage, uint32_t receiver, const std::vector<Number>& args) {
    if (kind == Kind::IntSortedList) return sorted_list(op, receiver, args);
    if (int_set_kind(kind)) return set_member(kind, op, storage, receiver, args);
    if (kind == Kind::IntCollection) {
        // Collection<int> delegates to an ordinary mutable list. Its live
        // count is maintained by list mutations, even when the array has
        // spare slots. Reading a member must not change that count.
        Call call{};
        call.owner = {Kind::IntList};
        call.id = static_cast<uint32_t>(op);
        auto value = invoke(storage, call, receiver, args);
        if (op == Op::Construct) value.kind = kind;
        return value;
    }
    const auto at = [&](size_t i) { return interp::signed_bits(static_cast<uint32_t>(args.at(i).bits)); };
    if (op == Op::Construct || op == Op::CapacityCtor) {
        const auto capacity = op == Op::Construct ? 0 : at(0);
        if (capacity < 0) range_error();
        auto created = create({}, static_cast<uint32_t>(capacity));
        lists_.back().data.resize(capacity);
        created.kind = kind;
        return created;
    }
    if (!receiver) no_instance();
    auto& buffer = lists_.at(receiver - 1);
    const auto count = buffer.count;
    const bool queue = kind == Kind::IntQueue;
    const auto item = [&](uint32_t i) {
        return linear_item(kind, receiver, static_cast<int32_t>(i));
    };
    const auto resize = [&](uint32_t capacity) {
        if (capacity < count) range_error();
        if (capacity == buffer.capacity) return;
        if (capacity > item_limit - allocated_ + buffer.capacity) exhausted();
        std::vector<int32_t> next(capacity);
        for (uint32_t i = 0; i < count; ++i) next[i] = buffer.data[(buffer.head + i) % buffer.capacity];
        buffer.data.swap(next);
        allocated_ = allocated_ - buffer.capacity + capacity;
        buffer.head = 0;
        buffer.capacity = capacity;
        // Queue.SetCapacity invalidates its enumerators. Stack capacity
        // changes leave the enumeration order and the version intact.
        if (queue) ++buffer.version;
    };
    const auto grow = [&](uint32_t required) {
        if (required <= buffer.capacity) return;
        const auto minimum = queue ? buffer.capacity + 4 : 4u;
        resize(std::max(required, std::max(minimum, buffer.capacity * 2)));
    };
    switch (op) {
    case Op::Count: return integer(count);
    case Op::Capacity: return integer(buffer.capacity);
    case Op::EnsureCapacity:
        if (at(0) < 0) range_error();
        grow(static_cast<uint32_t>(at(0)));
        return integer(buffer.capacity);
    case Op::Trim:
        if (count < buffer.capacity * 9 / 10) resize(count);
        break;
    case Op::SetCapacity:
        if (at(0) < 0) range_error();
        resize(static_cast<uint32_t>(at(0)));
        break;
    case Op::Add:
        grow(count + 1);
        buffer.data[(buffer.head + count) % buffer.capacity] = at(0);
        ++buffer.count;
        ++buffer.version;
        break;
    case Op::Clear:
        buffer.head = buffer.count = 0;
        ++buffer.version;
        break;
    case Op::Contains:
        for (uint32_t i = 0; i < count; ++i) if (item(i) == at(0)) return integer(1);
        return integer(0);
    case Op::TryPeek: case Op::TryTakeItem: case Op::Peek: case Op::TakeItem: {
        if (!count) {
            if (op == Op::TryPeek || op == Op::TryTakeItem) return {Kind::Null, 0};
            throw StorageError{6, "System.InvalidOperationException"};
        }
        const auto value = item(0);
        if (op == Op::TakeItem || op == Op::TryTakeItem) {
            if (queue) buffer.head = (buffer.head + 1) % buffer.capacity;
            --buffer.count;
            ++buffer.version;
        }
        return integer(value);
    }
    case Op::CopyTo: case Op::ToArray: {
        const bool copy = op == Op::CopyTo;
        if (!copy && !count) return {Kind::Array, storage.empty_array()};
        const auto id = copy ? static_cast<uint32_t>(args.at(0).bits) : storage.array(count);
        if (!id) null_argument();
        const int32_t dest = copy ? at(1) : 0;
        const auto length = storage.length(id);
        if (dest < 0 || dest > length) range_error();
        if (static_cast<uint32_t>(length - dest) < count) argument_error();
        for (uint32_t i = 0; i < count; ++i) storage.set_element(id, dest + static_cast<int32_t>(i), item(i));
        return copy ? Number{} : Number{Kind::Array, id};
    }
    default: throw StorageError{5, "unsupported stack or queue operation"};
    }
    return {};
}

Number IntLists::invoke(Storage& storage, const Call& call, uint32_t receiver, const std::vector<Number>& args) {
    const auto op = static_cast<Op>(call.id);
    const auto at = [&](size_t i) { return interp::signed_bits(static_cast<uint32_t>(args.at(i).bits)); };
    if (op == Op::DefaultEquality) return {Kind::IntComparer, equality_identity};
    if (op == Op::CompareInt || op == Op::EqualInt || op == Op::HashInt) {
        if (!receiver) no_instance();
        if (receiver != (op == Op::CompareInt ? 1u : equality_identity))
            throw StorageError{5, "unsupported integer comparer"};
        if (op == Op::HashInt) return integer(at(0));
        if (op == Op::EqualInt) return integer(at(0) == at(1));
        return integer((at(0) > at(1)) - (at(0) < at(1)));
    }
    const auto sequence = [&](Number source) -> std::vector<int32_t> {
        const auto id = static_cast<uint32_t>(source.bits);
        if (!id) null_argument();
        if (source.kind == Kind::IntList) {
            const auto& input = lists_.at(id - 1);
            return {input.data.begin(), input.data.begin() + input.size()};
        }
        if (source.kind != Kind::Array) throw StorageError{5, "unsupported list source"};
        const auto length = storage.length(id);
        if (static_cast<uint32_t>(length) > item_limit) exhausted();
        std::vector<int32_t> values;
        values.reserve(length);
        for (int32_t i = 0; i < length; ++i) values.push_back(storage.element(id, i));
        return values;
    };
    const bool builder = call.owner.kind == Kind::ReadOnlyBuilder;
    if (op == Op::Construct) return create({}, 0, !builder);
    if (op == Op::CapacityCtor) {
        if (at(0) < 0) range_error();
        return create({}, at(0), !builder);
    }
    if (op == Op::SourceCtor) {
        auto values = sequence(args.at(0));
        const auto size = static_cast<uint32_t>(values.size());
        return create(std::move(values), size, !builder);
    }
    if (!receiver) no_instance();
    auto& list = lists_.at(receiver - 1);
    auto& data = list.data;
    const int32_t size = static_cast<int32_t>(list.size());
    const auto index = [&](int32_t i) {
        if (i < 0 || i >= size) range_error();
        return i;
    };
    const auto window = [&](int32_t first, int32_t count) {
        if (first < 0 || count < 0) range_error();
        if (first > size || count > size - first) argument_error();
    };
    if (builder && (op == Op::Item || op == Op::SetItem) && at(0) < 0)
        throw StorageError{6, "System.IndexOutOfRangeException"};
    switch (op) {
    case Op::FreezeBuilder: {
        // The empty view is a singleton and leaves spare capacity untouched.
        if (!size && empty_builder_view_) return {Kind::ReadOnlyArray, empty_builder_view_};
        if (wrappers_.size() >= 65536) exhausted();
        const auto target = static_cast<uint32_t>(create({}, 0).bits);
        wrappers_.push_back(target);
        const auto handle = wrapper_tag | static_cast<uint32_t>(wrappers_.size());
        if (!size) {
            empty_builder_view_ = handle;
        } else {
            // Transfer the allocation and its budget to the immutable backing
            // list. All aliases of the builder now see the reset mutable list.
            if (list.capacity != data.size()) reserve(list, size);
            auto& snapshot = lists_.at(target - 1);
            snapshot.data.swap(data);
            std::swap(snapshot.capacity, list.capacity);
            ++list.version;
        }
        return {Kind::ReadOnlyArray, handle};
    }
    case Op::AsReadOnly:
        if (wrappers_.size() >= 65536) exhausted();
        wrappers_.push_back(receiver);
        return {Kind::ReadOnlyArray, wrapper_tag | static_cast<uint32_t>(wrappers_.size())};
    case Op::Count: return integer(size);
    case Op::Capacity: return integer(list.capacity);
    case Op::SetCapacity:
        if (at(0) < 0) range_error();
        reserve(list, at(0));
        break;
    case Op::EnsureCapacity:
        if (at(0) < 0) range_error();
        ensure(list, at(0));
        return integer(list.capacity);
    case Op::Trim:
        if (list.size() < list.capacity * 9 / 10) reserve(list, size);
        break;
    case Op::Item: return integer(data[index(at(0))]);
    case Op::SetItem:
        data[index(at(0))] = at(1);
        ++list.version;
        break;
    case Op::Insert: case Op::Add: {
        const auto i = op == Op::Add ? size : at(0);
        if (i < 0 || i > size) range_error();
        ensure(list, size + 1);
        const auto value = at(args.size() - 1);
        list.insert(i, &value, 1);
        if (builder && data.size() + list.builder_spare.size() > list.capacity)
            list.builder_spare.pop_back();
        ++list.version;
        break;
    }
    case Op::InsertRange: case Op::AddRange: {
        if (!args.back().bits) null_argument();
        const auto i = op == Op::AddRange ? size : at(0);
        if (i < 0 || i > size) range_error();
        // Materialize before growth. A list is a valid source for itself.
        insert_range(receiver, i, sequence(args.back()));
        break;
    }
    case Op::Clear:
        list.erase(0, size);
        ++list.version;
        break;
    case Op::RemoveAt:
        list.erase(index(at(0)), 1);
        ++list.version;
        break;
    case Op::RemoveRange:
        window(at(0), at(1));
        if (at(1)) {
            list.erase(at(0), at(1));
            ++list.version;
        }
        break;
    case Op::Contains: case Op::Remove: {
        const auto found = std::find(data.begin(), data.begin() + size, at(0));
        if (found == data.begin() + size) return integer(0);
        if (op == Op::Remove) {
            list.erase(found - data.begin(), 1);
            ++list.version;
        }
        return integer(1);
    }
    case Op::IndexOf: {
        const auto start = args.size() > 1 ? at(1) : 0;
        if (start < 0 || start > size) range_error();
        const auto count = args.size() > 2 ? at(2) : size - start;
        if (count < 0 || count > size - start) range_error();
        for (int32_t i = start; i < start + count; ++i) if (data[i] == at(0)) return integer(i);
        return integer(-1);
    }
    case Op::LastIndexOf: {
        const auto start = args.size() > 1 ? at(1) : size - 1;
        // The two-argument overload validates start before delegating.
        // The three-argument overload returns immediately on an empty list.
        if (args.size() == 2 && start >= size) range_error();
        if (!size) return integer(-1);
        if (start < 0 || start >= size) range_error();
        const auto count = args.size() > 2 ? at(2) : start + 1;
        if (count < 0 || count > start + 1) range_error();
        for (int32_t i = start; i > start - count; --i) if (data[i] == at(0)) return integer(i);
        return integer(-1);
    }
    case Op::GetRange: case Op::Slice:
        window(at(0), at(1));
        return create({data.begin() + at(0), data.begin() + at(0) + at(1)}, at(1), list.array_backed);
    case Op::ToArray: {
        if (!size && call.owner.kind == Kind::ReadOnlyBuilder) return {Kind::Array, storage.array(0)};
        if (!size && empty_) return {Kind::Array, empty_};
        const auto id = storage.array(size);
        for (int32_t i = 0; i < size; ++i) storage.set_element(id, i, data[i]);
        if (!size) empty_ = id;
        return {Kind::Array, id};
    }
    case Op::CopyTo: {
        const bool slice = args.size() == 4;
        const auto start = slice ? at(0) : 0;
        const auto id = static_cast<uint32_t>(args.at(slice ? 1 : 0).bits);
        const auto dest = slice ? at(2) : args.size() == 2 ? at(1) : 0;
        const auto count = slice ? at(3) : size;
        if (int64_t{size} - start < count) argument_error();
        if (!id) null_argument();
        if (start < 0 || dest < 0 || count < 0) range_error();
        if (storage.length(id) - dest < count) argument_error();
        for (int32_t i = 0; i < count; ++i) storage.set_element(id, dest + i, data[start + i]);
        break;
    }
    case Op::Sort: case Op::Reverse: {
        const bool range = args.size() >= 2;
        const auto start = range ? at(0) : 0;
        const auto count = range ? at(1) : size;
        if (builder && op == Op::Reverse) {
            if (start < 0 || count < 0) range_error();
            const auto capacity = static_cast<int32_t>(list.capacity);
            if (start > capacity || count > capacity - start) argument_error();
            if (start + count > size) {
                list.builder_spare.resize(capacity - size);
                const auto slot = [&](int32_t i) -> int32_t& {
                    return i < size ? data[i] : list.builder_spare[capacity - i - 1];
                };
                for (int32_t i = 0; i < count / 2; ++i)
                    std::swap(slot(start + i), slot(start + count - i - 1));
                ++list.version;
                break;
            }
        }
        window(start, count);
        const auto first = data.begin() + start;
        if (op == Op::Sort) std::sort(first, first + count);
        else std::reverse(first, first + count);
        ++list.version;
        break;
    }
    case Op::BinarySearch: {
        const bool range = args.size() == 4;
        auto lo = range ? at(0) : 0;
        const auto count = range ? at(1) : size;
        window(lo, count);
        auto hi = lo + count - 1;
        const auto needle = at(range ? 2 : 0);
        while (lo <= hi) {
            const auto mid = lo + (hi - lo) / 2;
            if (data[mid] == needle) return integer(mid);
            if (data[mid] < needle) lo = mid + 1;
            else hi = mid - 1;
        }
        return integer(~lo);
    }
    case Op::GetEnumerator: return {Kind::IntListEnumerator, receiver};
    default: throw StorageError{5, "unsupported list operation"};
    }
    return {Kind::Void, 0};
}

}  // namespace novaclr::vm::typed
