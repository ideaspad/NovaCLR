#ifndef NOVACLR_VM_TYPED_LINKED_SEQUENCE_H
#define NOVACLR_VM_TYPED_LINKED_SEQUENCE_H

#include "metadata/type_spec.h"
#include "vm/linq/query.h"
#include "vm/typed/linked_try_span.h"
#include "vm/typed/span_bind.h"

#include <optional>
#include <vector>

namespace novaclr::vm::typed {

class IntLists;
class Storage;
struct Plan;
class ArrayStatics;

struct SequenceException {
    ir::Error error;
    std::u16string parameter;
    std::u16string message{};
};

// The service may synchronously re-enter a verified user method. Keep its
// actual IL call site on this invocation, separate from nested enumerations.
struct SequenceServiceSite {
    const Image* image = nullptr;
    const Method* method = nullptr;
    const Instruction* instruction = nullptr;
};

// Keep wide payloads out of the Int32-only query and SpanView adapters.
// Borrowed readers retain a caller-owned, rooted array for this invocation.
struct LongSequenceView {
    uint32_t length = 0;
    std::function<uint64_t(uint32_t)> get;
};

class LongSequenceEnumerator {
public:
    virtual ~LongSequenceEnumerator() = default;
    virtual bool move_next() = 0;
    virtual uint64_t current() const = 0;
    virtual void dispose() = 0;
};

// Nullable<T> needs an independent presence bit even at full Int64 width.
using OptionalInteger = std::optional<uint64_t>;
class OptionalSequenceEnumerator {
public:
    virtual ~OptionalSequenceEnumerator() = default;
    virtual bool move_next() = 0;
    virtual OptionalInteger current() const = 0;
    virtual void dispose() = 0;
};

struct SequenceProjection;
struct ProjectionElement {
    metadata::ElementType scalar = metadata::ElementType::Void;
    bool nullable = false;
};
struct SequenceStatics {
    std::optional<bool> size_optimized;
    bool empty_initialized[4]{};
    std::optional<bool> use_resource_keys;
    uint32_t resource_manager_type = 0;
};

// The invocation owns the rooted list. The cursor stores an identity and
// reacquires each field from the same list after callbacks and reallocation.
struct SequenceList {
    uint32_t identity = 0;
    std::function<uint32_t()> version;
    std::function<int32_t()> count;
    std::function<int32_t(int32_t)> item;
    // The invocation owns this arena. A checked List<T> indexer must
    // reacquire the list and its array after every predicate callback.
    const IntLists* storage = nullptr;
};

// Immutable fields on the existing Range and Repeat sources. Count and
// indexed access execute in the respective closed LINQ iterator bodies.
struct SequencePartition {
    bool repeat;
    uint32_t first;
    uint32_t end_or_count;
};

// One invocation of a closed integer IEnumerable<T> operation. The caller holds
// the managed root and owns any borrowed view until invoke() returns.
struct SequenceInput {
    bool is_null = false;
    SpanSource source = SpanSource::Other;
    std::function<const SpanView&(SpanSource)> borrow;
    linq::IntQuery::Factory enumerate;
    // Run the caller's first pass with the throwing managed chain intact.
    // A returning observer leaves propagation to the standalone invoker.
    std::function<void(const SequenceException&)> raise;
    // Register logical managed activations for callbacks. A null function
    // closes the most recent activation, including during an unwind.
    std::function<void(const Function*)> activation;
    SequenceServiceSite* callback_site = nullptr;
    std::function<const LongSequenceView&(SpanSource)> borrow_long;
    std::function<std::unique_ptr<LongSequenceEnumerator>()> enumerate_long;
    // Empty represents a managed null delegate. The IL checks the source
    // and selector independently, in that order, before enumeration.
    std::function<int32_t(int32_t)> selector;
    // A filter and its downstream projection can both call Func at distinct
    // IL sites. The terminal predicate (if any) occupies the selector slot.
    std::function<int32_t(int32_t)> predicate;
    // Query nodes keep the actual managed delegates alive. Rebuild these
    // borrowed invocation adapters in source order for this call only.
    struct Listener {
        bool predicate;
        std::function<int32_t(int32_t)> invoke;
    };
    std::vector<Listener> listeners;
    std::function<OptionalInteger(int32_t)> optional_selector;
    std::function<std::unique_ptr<OptionalSequenceEnumerator>()> enumerate_optional;
    // The caller roots the backing array and delegate throughout execution.
    std::shared_ptr<SequenceProjection> projection;
    std::shared_ptr<SequenceProjection> upstream;
    std::function<int32_t(uint32_t)> array_item;
    uint32_t array_length = 0;
    SequenceList list;
    SequenceStatics* statics = nullptr;
    std::function<std::optional<bool>(const std::u16string&)> lookup_switch;
    std::function<uint32_t()> thread_id;
    std::optional<int32_t> default_value;
    // The encoded System.Index value is opaque until the two original
    // CoreLib readers execute. A signed I4 follows its own overload.
    std::optional<uint32_t> index;
    std::optional<SequencePartition> partition;
    // A sealed user ICollection<int> may have an observable Count getter.
    // Bind its slot up front but invoke it only at the managed callvirt.
    std::function<int32_t()> collection_count;
    // A user IList<int> can observe any signed index, including one
    // outside Count. Only the managed overload decides when to read it.
    std::function<int32_t(int32_t)> collection_item;
    // Public TryGetNonEnumeratedCount writes its managed byref at stind.i4.
    // The caller owns the address and roots for this invocation.
    std::function<void(int32_t)> store_count;
    // Value operand for Enumerable.Contains or count for Skip / Take.
    std::optional<int32_t> argument;
    // Sealed user ICollection<int>.Contains(int), invoked only at callvirt.
    std::function<int32_t(int32_t)> collection_contains;
    // Borrowed backing stores for closed CoreLib search / comparer helpers.
    uint32_t array_id = 0;
    IntLists* list_store = nullptr;
    Storage* array_store = nullptr;
    const Plan* caller_plan = nullptr;
    ArrayStatics* array_statics = nullptr;
};

class LinkedSequence final {
public:
    using Audit = void (*)(const Image&, const Method&, uint32_t il, uint32_t member,
                           const Image&, const Method&, const char* event);

    const Method& entry() const noexcept;
    const Image& image() const noexcept;
    size_t bytes() const noexcept;
    bool matches(const ManagedCalls* registry, const Image& source, uint32_t member) const noexcept;
    // Integer selector width can differ from the terminal result type.
    bool wide() const noexcept;
    bool returns_double() const noexcept;
    Kind floating_selector() const noexcept;
    bool has_selector() const noexcept;
    bool takes_default() const noexcept;
    Kind index_kind() const noexcept;
    bool counts() const noexcept;
    bool checks_presence() const noexcept;
    bool long_count() const noexcept;
    bool writes_count() const noexcept;
    bool uses_statics() const noexcept;
    bool indexed() const noexcept;
    bool nullable() const noexcept;
    bool projects() const noexcept;
    bool has_predicate() const noexcept;
    bool is_contains() const noexcept;
    bool is_skip() const noexcept;
    bool is_take() const noexcept;
    bool is_slice() const noexcept;
    bool accepts_filter(const SequenceProjection& source) const noexcept;
    bool accepts_first(const SequenceProjection& source) const noexcept;
    bool single_lookup() const noexcept;
    bool accepts_single(const SequenceProjection& source) const noexcept;
    bool accepts_contains(const SequenceProjection& source) const noexcept;
    bool accepts_slice(const SequenceProjection& source) const noexcept;
    static bool projection_empty(const SequenceProjection& result) noexcept;
    static bool projection_passthrough(const SequenceProjection& result) noexcept;
    static bool projection_skip_take_list(const SequenceProjection& result) noexcept;
    static bool projection_partition(const SequenceProjection& result, SequencePartition& out) noexcept;
    SpanView list_filter_span(IntLists& lists, uint32_t id, uint64_t& fuel) const;
    std::shared_ptr<SequenceProjection> project(const SequenceInput& input, uint64_t& fuel,
                                                uint32_t depth, Audit audit) const;
    OptionalInteger invoke_optional(const SequenceInput& input, uint64_t& fuel, uint32_t depth, Audit audit) const;
    uint64_t invoke_bits(const SequenceInput& input, uint64_t& fuel, uint32_t depth, Audit audit) const;
    int32_t invoke(const SequenceInput& input, uint64_t& fuel, uint32_t depth, Audit audit) const;

private:
    friend class novaclr::vm::ManagedCalls;
    friend struct SequenceProjection;
    friend class LinkedListCursor;
    struct Graph;
    struct Run;
    LinkedSequence(const ManagedCalls* registry, const Image& source, uint32_t member,
                   const Module& linq, const Method& root, const Module& core,
                   const metadata::AssemblyCatalog& catalog, ProjectionElement projected);
    const ManagedCalls* registry_;
    const Image* source_;
    uint32_t member_;
    std::shared_ptr<const Graph> graph_;
};

// Direct List<Int32>.Enumerator calls use the same CoreLib bodies and
// interpreter as sequence projections. Only the value fields cross calls.
// The list handle itself belongs to the caller's invocation.
class LinkedListCursor final {
public:
    struct Fields {
        uint32_t version = 0;
        uint32_t index = 0;
        uint32_t current = 0;
        bool source = false;
    };

    static bool accepts(const Call& call);
    const Method& entry(uint32_t operation) const;
    const Image& image() const noexcept;
    size_t bytes() const noexcept;
    uint32_t invoke(uint32_t operation, Fields& fields, const SequenceInput& input,
                    uint64_t& fuel, uint32_t depth, LinkedSequence::Audit audit) const;

private:
    friend class novaclr::vm::ManagedCalls;
    LinkedListCursor(const Module& core, uint32_t owner, const metadata::AssemblyCatalog& catalog);
    std::shared_ptr<const LinkedSequence::Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
