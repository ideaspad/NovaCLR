#ifndef NOVACLR_VM_TYPED_LINKED_LINQ_EXTRA_H
#define NOVACLR_VM_TYPED_LINKED_LINQ_EXTRA_H

#include "vm/linq/query.h"
#include "vm/typed/linked_sequence.h"
#include "vm/typed/linked_try_span.h"
#include "vm/typed/linq.h"
#include "vm/typed/local_int_cursor.h"
#include "vm/typed/plan.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace novaclr::metadata {
class AssemblyCatalog;
}

namespace novaclr::vm {
class ManagedCalls;
}

namespace novaclr::vm::typed {

// Compact managed handle passed between Execution and LinkedLinqExtra without
// exposing Execution's private Value representation.
struct LinqExtraHandle {
    Kind kind = Kind::Void;
    uint32_t bits = 0;

    bool is_null() const noexcept { return bits == 0; }
};

struct LinqExtraObject;

// Abstract cursor for an inner source owned by a live LinkedLinqExtra iterator.
// Concrete user cursors keep only managed IDs (rooted via append_roots) and
// never retain LIFO CallbackRoots across MoveNext boundaries.
struct LinqExtraCursor {
    virtual ~LinqExtraCursor() = default;
    virtual bool move_next(const SequenceServiceSite* site) = 0;
    virtual int32_t current(const SequenceServiceSite* site) = 0;
    virtual void dispose(const SequenceServiceSite* site) = 0;
    virtual void append_roots(std::vector<uint64_t>& roots, std::set<uint32_t>& delegates,
                              std::set<uint32_t>& lists) const {
        (void)roots;
        (void)delegates;
        (void)lists;
    }
};

// Each activation enumerates the live locals and evaluation stack until
// normal completion or exception unwinding restores its predecessor.
struct LinqExtraRoots {
    virtual ~LinqExtraRoots() = default;
    virtual void append(std::vector<uint64_t>& roots, std::set<uint32_t>& delegates,
                        std::set<uint32_t>& lists) const = 0;
    const LinqExtraRoots* previous = nullptr;
};

// Host callbacks supplied for the duration of a single LinkedLinqExtra IL step.
// Never stored inside immutable graphs or persisted past the active call.
struct LinqExtraHost {
    const LinqExtraRoots** roots = nullptr;
    std::function<SpanSource(LinqExtraHandle)> span_source;
    std::function<const SpanView&(LinqExtraHandle, SpanSource)> borrow_span;
    std::function<int32_t(uint32_t)> array_length;
    std::function<int32_t(uint32_t, int32_t)> array_get;
    std::function<void(uint32_t, int32_t, int32_t)> array_set;
    std::function<uint32_t(int32_t)> alloc_array;
    std::function<uint32_t()> empty_array;
    std::function<bool(LinqExtraHandle)> is_collection;
    std::function<int32_t(LinqExtraHandle, const SequenceServiceSite*)> collection_count;
    std::function<void(LinqExtraHandle, uint32_t, int32_t, const SequenceServiceSite*)> collection_copy_to;
    std::function<int32_t(LinqExtraHandle, int32_t, const SequenceServiceSite*)> invoke_func1;
    std::function<int32_t(LinqExtraHandle, int32_t, int32_t, const SequenceServiceSite*)> invoke_func2;
    std::function<std::shared_ptr<LinqExtraObject>(LinqExtraHandle)> find_iterator;
    std::function<std::shared_ptr<LinqExtraCursor>(LinqExtraHandle, const SequenceServiceSite*)> open_cursor;
    std::function<std::optional<bool>(const std::u16string&)> lookup_switch;
    std::function<uint32_t()> thread_id;
    std::function<void(const Function*)> activation;
    std::function<void(const SequenceException&)> raise;
    SequenceStatics* statics = nullptr;
    LinkedSequence::Audit audit = nullptr;
};

// Executes verified .NET 10.0.14 System.Linq.dll + System.Private.CoreLib.dll IL
// for Enumerable.{Min,Max}(IEnumerable<int>), Aggregate (2/3/4-arg),
// Reverse (IEnumerable<int> & int[]), SkipWhile (2-arg & indexed), and
// TakeWhile (2-arg & indexed).
class LinkedLinqExtra final {
public:
    enum class Entry : uint8_t {
        MinInt = 1,
        MaxInt,
        Aggregate,
        AggregateSeed,
        AggregateResult,
        ReverseEnumerable,
        ReverseArray,
        SkipWhile,
        SkipWhileIndexed,
        TakeWhile,
        TakeWhileIndexed,
    };

    // Non-TypeDef key namespace inside Plan::overrides for sealed user
    // ICollection<int>.CopyTo(int[], int) slots, keeping local_cursor::find
    // and local_cursor::verified invariants completely untouched.
    static constexpr uint32_t copy_to_key_tag = 0x40000000u;

    static bool match(const Module& source, uint32_t token, const Call& call, Entry& out);
    static bool is_deferred(Entry entry) noexcept { return entry >= Entry::ReverseEnumerable; }
    static bool is_terminal(Entry entry) noexcept {
        return entry >= Entry::MinInt && entry <= Entry::AggregateResult;
    }

    static uint32_t resolve_copy_to(const Module& module, uint32_t owner);
    static uint32_t find_copy_to(const Plan& plan, uint32_t owner);
    static bool verified_copy_to(const Module& module, const Plan& plan, uint32_t owner);
    static bool verified_user_source(const Module& module, const Plan& plan, uint32_t owner, Entry entry);

    Entry entry_kind() const noexcept;
    const Method& entry() const noexcept;
    const Image& image() const noexcept;
    size_t bytes() const noexcept;
    bool matches(const ManagedCalls* registry, const Image& source, uint32_t member) const noexcept;
    bool uses_statics() const noexcept;

    // Terminal invocation (MinInt, MaxInt, Aggregate, AggregateSeed, AggregateResult).
    int32_t invoke_terminal(const std::vector<LinqExtraHandle>& args, int32_t seed,
                            LinqExtraHost& host, uint64_t& fuel, uint32_t depth) const;

    // Deferred producer invocation (Reverse*, SkipWhile*, TakeWhile*).
    // Returns an object whose empty_array flag is true if IsEmptyArray/ldlen
    // short-circuited directly to Array.Empty<int>().
    std::shared_ptr<LinqExtraObject> invoke_deferred(const std::vector<LinqExtraHandle>& args,
                                                     LinqExtraHost& host, uint64_t& fuel,
                                                     uint32_t depth) const;

    // Run deferred iterator protocol methods in real System.Linq.dll IL.
    static std::shared_ptr<LinqExtraObject> iter_get_enumerator(
        const std::shared_ptr<LinqExtraObject>& self, LinqExtraHost& host,
        uint64_t& fuel, uint32_t depth, const SequenceServiceSite* caller_site);
    static bool iter_move_next(const std::shared_ptr<LinqExtraObject>& self, LinqExtraHost& host,
                               uint64_t& fuel, uint32_t depth, const SequenceServiceSite* caller_site);
    static int32_t iter_current(const std::shared_ptr<LinqExtraObject>& self, LinqExtraHost& host,
                                uint64_t& fuel, uint32_t depth, const SequenceServiceSite* caller_site);
    static void iter_dispose(const std::shared_ptr<LinqExtraObject>& self, LinqExtraHost& host,
                             uint64_t& fuel, uint32_t depth, const SequenceServiceSite* caller_site);

    struct Graph;

private:
    friend class novaclr::vm::ManagedCalls;
    friend struct LinqExtraObject;

    LinkedLinqExtra(const ManagedCalls* registry, const Image& source, uint32_t member, Entry entry,
                    const Module& linq, const Method& root, const Module& core,
                    const metadata::AssemblyCatalog& catalog);

    const ManagedCalls* registry_;
    const Image* source_;
    uint32_t member_;
    Entry entry_;
    std::shared_ptr<const Graph> graph_;
};

// Runtime state of a System.Linq.dll ReverseIterator<int> or compiler-generated
// <SkipWhileIterator>d__* / <TakeWhileIterator>d__* instance.
struct LinqExtraObject {
    enum class Kind : uint8_t {
        EmptyArray,
        ReverseIterator,
        SkipWhileIterator,
        SkipWhileIndexedIterator,
        TakeWhileIterator,
        TakeWhileIndexedIterator,
    };

    Kind kind = Kind::EmptyArray;
    std::shared_ptr<const LinkedLinqExtra::Graph> graph;
    int32_t state = 0;
    int32_t thread_id = 0;
    int32_t current = 0;
    int32_t index = 0;
    LinqExtraHandle param_source{};
    LinqExtraHandle source{};
    LinqExtraHandle param_predicate{};
    LinqExtraHandle predicate{};
    uint32_t buffer_array = 0;
    std::shared_ptr<LinqExtraCursor> inner_cursor;
    std::shared_ptr<LinqExtraObject> inner_extra;

    void append_roots(std::vector<uint64_t>& roots, std::set<uint32_t>& delegates,
                      std::set<uint32_t>& lists) const;
};

}  // namespace novaclr::vm::typed

#endif
