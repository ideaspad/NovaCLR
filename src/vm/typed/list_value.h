#ifndef NOVACLR_VM_TYPED_LIST_VALUE_H
#define NOVACLR_VM_TYPED_LIST_VALUE_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/immutable_array.h"
#include "vm/typed/linq.h"
#include "vm/typed/list_array_views.h"
#include "vm/typed/storage.h"
#include "vm/typed/persistent_int.h"
#include "vm/typed/numbers.h"
#include "vm/linq/query.h"

#include <deque>
#include <functional>
#include <memory>
#include <set>
#include <unordered_map>

namespace novaclr::vm::typed {

struct SpanView;
struct ListAddStorage;

// Deferred plans retain only VM handles. Each terminal rebuilds its query
// with the current list bounds and a fresh enumerator, never a frame address.
class IntQueries final {
public:
    struct Node {
        LinqOp op;
        Number source;
        Number argument;
        Number second;
        Number outer_key;
        Number inner_key;
        uint32_t depth;
        uint32_t work;
    };
    uint32_t create(LinqOp op, Number source, Number argument, Number second = {},
                    Number outer_key = {}, Number inner_key = {});
    using Source = std::function<linq::IntQuery()>;
    using Projection = std::function<int32_t(int32_t, int32_t)>;
    static linq::IntQuery projected(LinqOp op, Source source, Source second,
                                    Projection callback, gc::Heap& heap);
    static linq::IntQuery sequence(int32_t start, int32_t step, int32_t end, bool infinite);
    static linq::IntQuery joined(LinqOp op, Source outer, Source inner,
                                 linq::IntQuery::Selector outer_key, linq::IntQuery::Selector inner_key,
                                 Projection result);
    Node get(uint32_t id) const { return nodes_.at(id - 1); }
    bool collection(uint32_t id) const;
    struct SortKey {
        linq::IntQuery::Selector selector;
        bool descending;
    };
    static linq::IntQuery ordered(linq::IntQuery input, std::vector<SortKey> keys);
    static linq::IntQuery extend(LinqOp op, linq::IntQuery input, linq::IntQuery::Selector callback,
                                 int32_t value, std::function<linq::IntQuery()> next);
    // A live query retains each delegate, including static methods whose
    // loader lifetime does not depend on a target object.
    // List handles are local to this invocation. Only the owning frame
    // can translate them to the live field identities in its GC heap.
    void append_roots(std::vector<uint64_t>& roots, std::set<uint32_t>& delegates,
                      std::set<uint32_t>& lists, uint32_t id) const;
private:
    std::vector<Node> nodes_;
};

inline bool list_type_ref(const Module& module, uint32_t token, bool iterator) {
    auto row = token & 0xffffffu;
    const auto& t = module.tables;
    if (token >> 24 != 1 || !row || row > t.count(1)) return false;
    if (iterator) {
        const auto scope = t.get(1, row, 0);
        if ((scope & 3) != 3 || t.string(t.get(1, row, 1)) != "Enumerator" ||
            !t.string(t.get(1, row, 2)).empty()) return false;
        row = scope >> 2;
    }
    return assembly_type_ref(module, row, "List`1", "System.Collections.Generic",
        "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
}

inline bool floating_list(Type type) {
    return type == Type{Kind::SingleList} || type == Type{Kind::DoubleList};
}

inline Kind floating_list_kind(uint8_t element) {
    return element == 12 ? Kind::SingleList : element == 13 ? Kind::DoubleList : Kind::Void;
}

inline Kind closed_list_kind(uint8_t element) {
    switch (element) {
    case 9: return Kind::U32List;
    case 10: return Kind::I64List;
    case 11: return Kind::U64List;
    case 12: return Kind::SingleList;
    case 13: return Kind::DoubleList;
    case 14: return Kind::TextList;
    default: return Kind::Void;
    }
}

inline bool closed_list(Type type) {
    return type == Type{Kind::SingleList} || type == Type{Kind::DoubleList} ||
           type == Type{Kind::U32List} || type == Type{Kind::I64List} ||
           type == Type{Kind::U64List} || type == Type{Kind::TextList};
}

inline Kind closed_list_value_kind(uint8_t element) {
    switch (element) {
    case 8: case 9: return Kind::I32;
    case 10: case 11: return Kind::I64;
    case 12: return Kind::F32;
    case 13: return Kind::F64;
    case 14: return Kind::String;
    default: return Kind::Void;
    }
}

inline uint32_t closed_list_words(uint8_t element) {
    switch (element) {
    case 8: case 9: case 12: return 1u;
    case 10: case 11: case 13: return 2u;
    case 14: return static_cast<uint32_t>(sizeof(uintptr_t) / sizeof(int32_t));
    default: return 0u;
    }
}

inline bool queue_type_ref(const Module& module, uint32_t token) {
    return token >> 24 == 1 && assembly_type_ref(module, token & 0xffffffu, "Queue`1",
        "System.Collections.Generic",
        "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
}

inline bool ref_queue(Type type) {
    return type == Type{Kind::StringQueue} || type == Type{Kind::ObjectQueue};
}

inline bool any_queue(Type type) {
    return type == Type{Kind::IntQueue} || ref_queue(type);
}

inline Kind queue_kind(uint8_t element) {
    return element == 8 ? Kind::IntQueue : element == 14 ? Kind::StringQueue :
           element == 28 ? Kind::ObjectQueue : Kind::Void;
}

// Authenticate the concrete Queue<T> TypeSpec independently of the stack.
inline uint8_t queue_element(const Module& module, uint32_t member) {
    const auto& t = module.tables;
    const auto row = member & 0xffffffu;
    if (member >> 24 != 10 || !row || row > t.count(10)) return 0;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return 0;
    Shape type(module, t.blob(t.get(27, parent >> 3, 0)));
    uint32_t owner = 0;
    if (!type.take({0x15, 0x12}) || !type.type_ref(owner) || !queue_type_ref(module, owner)) return 0;
    return type.end({1, 8}) ? 8 : type.end({1, 14}) ? 14 : type.end({1, 28}) ? 28 : 0;
}

// Authenticate the concrete TypeSpec independently of the resolved method.
// A stack operand is never evidence of the declaring type.
inline uint8_t closed_list_element(const Module& module, uint32_t member) {
    const auto& t = module.tables;
    const auto row = member & 0xffffffu;
    if (member >> 24 != 10 || !row || row > t.count(10)) return 0;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return 0;
    Shape type(module, t.blob(t.get(27, parent >> 3, 0)));
    uint32_t owner = 0;
    if (!type.take({0x15, 0x12}) || !type.type_ref(owner) || !list_type_ref(module, owner, false)) return 0;
    for (uint8_t tag : {uint8_t{9}, uint8_t{10}, uint8_t{11}, uint8_t{12}, uint8_t{13}, uint8_t{14}}) {
        if (type.end({1, tag})) return tag;
    }
    return 0;
}

inline uint8_t floating_list_element(const Module& module, uint32_t member) {
    const auto element = closed_list_element(module, member);
    return element == 12 || element == 13 ? element : 0;
}

inline constexpr auto immutable_assembly =
    "System.Collections.Immutable, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

inline bool immutable_kind(Kind kind) {
    return kind == Kind::IntImmutableList || kind == Kind::IntImmutableBuilder;
}

inline Kind immutable_list_kind(const Module& module, uint32_t token) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if ((token >> 24) != 1 || !row || row > t.count(1)) return Kind::Void;
    constexpr auto ns = "System.Collections.Immutable";
    if (assembly_type_ref(module, row, "ImmutableList`1", ns, immutable_assembly)) return Kind::IntImmutableList;
    const auto scope = t.get(1, row, 0);
    if ((scope & 3u) == 3 && t.string(t.get(1, row, 1)) == "Builder" && t.string(t.get(1, row, 2)).empty() &&
        assembly_type_ref(module, scope >> 2, "ImmutableList`1", ns, immutable_assembly)) return Kind::IntImmutableBuilder;
    return Kind::Void;
}

inline bool readonly_builder_ref(const Module& module, uint32_t token) {
    return token >> 24 == 1 && assembly_type_ref(module, token & 0xffffffu, "ReadOnlyCollectionBuilder`1",
        "System.Runtime.CompilerServices",
        "System.Linq.Expressions, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
}

inline Kind linear_container_kind(const Module& module, uint32_t token) {
    if ((token >> 24) != 1) return Kind::Void;
    const auto row = token & 0xffffffu;
    constexpr auto assembly =
        "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    constexpr auto ns = "System.Collections.Generic";
    if (assembly_type_ref(module, row, "Stack`1", ns, assembly)) return Kind::IntStack;
    if (assembly_type_ref(module, row, "Queue`1", ns, assembly)) return Kind::IntQueue;
    if (assembly_type_ref(module, row, "HashSet`1", ns, assembly)) return Kind::IntHashSet;
    if (assembly_type_ref(module, row, "SortedSet`1", ns, assembly)) return Kind::IntSortedSet;
    if (runtime_type(module, row, "Collection`1", "System.Collections.ObjectModel")) return Kind::IntCollection;
    return immutable_list_kind(module, token);
}

inline bool int_set_kind(Kind kind) {
    return kind == Kind::IntHashSet || kind == Kind::IntSortedSet;
}

inline bool linear_container(Kind kind) {
    if (immutable_kind(kind)) return true;
    return kind == Kind::IntStack || kind == Kind::IntQueue || int_set_kind(kind) || kind == Kind::IntCollection;
}

// A sorted map shares the per-invocation store but its enumerated element
// is a key/value pair. Never allow it to pass as IEnumerable<int>.
inline bool stack_type_ref(const Module& module, uint32_t token) {
    return (token >> 24) == 1 &&
        assembly_type_ref(module, token & 0xffffffu, "Stack`1", "System.Collections.Generic",
            "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
}

inline uint8_t stack_element_tag(const Module& module, uint32_t member) {
    const auto& t = module.tables;
    const auto row = member & 0xffffffu;
    if ((member >> 24) != 10 || !row || row > t.count(10)) return 0;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return 0;
    Shape type(module, t.blob(t.get(27, parent >> 3, 0)));
    uint32_t owner = 0;
    if (!type.take({0x15, 0x12}) || !type.type_ref(owner) || !stack_type_ref(module, owner)) return 0;
    if (type.end({1, 8})) return 8;
    if (type.end({1, 10})) return 10;
    if (type.end({1, 14})) return 14;
    if (type.end({1, 28})) return 28;
    return 0;
}

inline Type stack_type(uint8_t element) {
    return {Kind::IntStack, element == 8 ? 0u : static_cast<uint32_t>(element)};
}

inline bool stack_value_type(Type type) {
    return type.kind == Kind::IntStack &&
           (type.token == 0 || type.token == 10 || type.token == 14 || type.token == 28);
}

inline bool linear_int_container(Type type) {
    return !type.token && linear_container(type.kind);
}

inline bool list_container(Kind kind) {
    return linear_container(kind) || kind == Kind::IntSortedList || persistent::container(kind);
}

inline bool sorted_list_kind(Kind kind) {
    return kind == Kind::IntSortedList || kind == Kind::IntStringSortedList || kind == Kind::StringIntSortedList;
}

// Token zero retains List<int>.Enumerator. Other enumerators share its
// storage layout, but are never assignable to one another.
enum class IteratorFamily : uint32_t { List, Stack, Queue, Hash, Sorted,
    PersistentQueue, PersistentStack, PersistentHash, PersistentSorted,
    StringHash,
};

inline constexpr Type string_hash_set_type{Kind::StringList, 1};
inline constexpr Type string_hash_iterator{Kind::IntListEnumerator,
                                           static_cast<uint32_t>(IteratorFamily::StringHash)};

inline bool string_hash_set(Type t) { return t == string_hash_set_type; }

inline Type container_iterator(Kind kind) {
    using Family = IteratorFamily;
    switch (kind) {
    case Kind::IntStack: return {Kind::IntListEnumerator, static_cast<uint32_t>(Family::Stack)};
    case Kind::IntQueue: return {Kind::IntListEnumerator, static_cast<uint32_t>(Family::Queue)};
    case Kind::IntHashSet: return {Kind::IntListEnumerator, static_cast<uint32_t>(Family::Hash)};
    case Kind::IntSortedSet: return {Kind::IntListEnumerator, static_cast<uint32_t>(Family::Sorted)};
    default: return {};
    }
}

inline Type iterator_ref(const Module& module, uint32_t token) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if ((token >> 24) != 1 || !row || row > t.count(1)) return {};
    const auto scope = t.get(1, row, 0);
    if ((scope & 3u) != 3 || t.string(t.get(1, row, 1)) != "Enumerator" ||
        !t.string(t.get(1, row, 2)).empty()) return {};
    const auto inner = persistent::iterator(module, token);
    if (inner.kind != Kind::Void) return inner;
    return container_iterator(linear_container_kind(module, 0x01000000u | (scope >> 2)));
}

inline bool sorted_list_ref(const Module& module, uint32_t token) {
    return (token >> 24) == 1 &&
        assembly_type_ref(module, token & 0xffffffu, "SortedList`2", "System.Collections.Generic",
            "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
}

enum class ListOp : uint32_t {
    Construct = 1, CapacityCtor, SourceCtor, Count, Capacity, SetCapacity, EnsureCapacity, Trim,
    Item, SetItem, Add, AddRange, Insert, InsertRange, Remove, RemoveAt, RemoveRange, Clear,
    Contains, IndexOf, LastIndexOf, GetRange, Slice, ToArray, CopyTo, Reverse, Sort, BinarySearch,
    GetEnumerator, Current, MoveNext, Dispose, AsReadOnly, AddSpan, InsertSpan, CopyToSpan,
    Peek, TryPeek, TakeItem, TryTakeItem,
    DefaultEquality, CompareInt, EqualInt, HashInt,
    Exists, Find, FindAll, FindLast, FindIndex, FindLastIndex, TrueForAll,
    RemoveAll, ForEach, ConvertAll, CompareSort,
    Minimum, Maximum, TryGetValue, Union, Except, Intersect, SymmetricExcept,
    IsSubset, IsSuperset, IsProperSubset, IsProperSuperset, Overlaps, SetEquals,
    KeyAt, ValueAt, SetValueAt, IndexOfKey, IndexOfValue, ContainsKey, ContainsValue, Comparer,
    SingleItem, ToBuilder, Snapshot, IsEmpty, Replace, RemoveSequence,
    FreezeBuilder,
    LinkedAdd, // Sealed List<Int32> append and capacity plans, never a native operation.
    LinkedSpan, // Checked CoreLib CollectionsMarshal.AsSpan<Int32> IL.
    LinkedItem, // Sealed List<Int32> item and mutation plans.
    LinkedStack, // Verified System.Collections.Generic.Stack<T> IL.
    LinkedQueue, // Sealed Queue<T> CoreLib IL plans, never a native operation.
    LinkedSortedList, // Checked System.Collections + CoreLib SortedList<TKey, TValue> IL.
};

inline bool set_sequence_op(ListOp op) {
    return op >= ListOp::Union && op <= ListOp::SetEquals;
}

inline bool list_accepts_array(uint32_t id) {
    if (persistent::operation(id)) return true;
    const auto op = static_cast<ListOp>(id);
    return op == ListOp::SourceCtor || op == ListOp::AddRange || op == ListOp::InsertRange;
}

bool bind_list_value(const BindingRequest& request, Call& result);
bool bind_imported_list_cursor(const Module& module, const Function& fn, uint32_t token,
                               uint32_t constraint, Call& result);
bool bind_linq_value(const BindingRequest& request, Call& result);
bool bind_constrained_list(const Module& module, uint32_t token, uint32_t constraint, Call& result);

// Each invocation owns independent lists of scalar elements. Enumerators
// snapshot the version, position and Current in their own value slots.
class IntLists final {
    friend class ListFields;
public:
    static constexpr uint32_t list_limit = 4096;
    // A live array projection belongs to this invocation and its budget.
    IntLists() = default;
    IntLists(const IntLists&) = delete;
    IntLists& operator=(const IntLists&) = delete;
    persistent::Collections snapshots;
    Number invoke(Storage& storage, const Call& call, uint32_t receiver,
                  const std::vector<Number>& args);
    Number invoke_callback(Storage& storage, uint32_t id, ListOp op, const std::vector<Number>& args,
                           const std::function<int32_t(int32_t, int32_t)>& invoke);
    static constexpr uint32_t wrapper_tag = 0x80000000u;
    uint32_t unwrap(uint32_t id) const { return wrappers_.at((id ^ wrapper_tag) - 1); }
    Number read_only(Storage& storage, const Call& call, uint32_t receiver, const std::vector<Number>& args);
    // Only verified CoreLib list writers may consume this projection.
    // Keep the list alive and do not invoke user code while it is borrowed.
    ListAddStorage add_storage(uint32_t id);
    struct QueueIntStorage {
        std::vector<int32_t>& data;
        uint32_t& head;
        uint32_t& count;
        uint32_t& capacity;
        uint32_t& version;
        uint32_t& allocated;
        uint32_t item_limit;
    };
    uint32_t allocate_int_queue();
    QueueIntStorage queue_storage(uint32_t id);
    // Capacity and allocation charges are in physical 32-bit words. Count
    // is in logical T elements. Only verified IL can consume these buffers.
    uint32_t allocate_floating(uint8_t element);
    struct SortedIntStorage {
        std::vector<int32_t>& keys;
        std::vector<int32_t>& values;
        uint32_t& count;
        uint32_t& capacity;
        uint32_t& version;
        uint32_t& allocated;
        uint32_t item_limit;
    };
    uint32_t allocate_int_sorted_list();
    SortedIntStorage sorted_int_storage(uint32_t id);
    ListAddStorage add_storage(uint32_t id, uint8_t element);
    uint32_t allocate_stack();
    ListAddStorage stack_storage(uint32_t id);
    const std::vector<int32_t>& items(uint32_t id, uint8_t element) const;
    uint32_t version(uint32_t id) const;
    int32_t length(uint32_t id) const;
    int32_t item(uint32_t id, int32_t index) const;
    int32_t linear_length(uint32_t id) const;
    int32_t linear_item(Kind kind, uint32_t id, int32_t index) const;
    Number materialize(std::vector<int32_t> values, bool array_backed = false);
    // A read-only borrow. No mutation, callback or managed safepoint may
    // intervene between the field load and the consuming array instruction.
    const std::vector<int32_t>& items(uint32_t id) const;
    // Single-operation read lease over the active prefix. The caller keeps
    // this invocation alive. Reacquire after any mutation or array replacement,
    // including a capacity change that is later reversed.
    SpanView read_span(uint32_t id, int32_t offset, int32_t count) const;
    // Projection of a checked region of _items for managed span constructors.
    // Unlike read_span, the window retains its original array after replacement.
    SpanView array_span(uint32_t id, int32_t offset, int32_t count, bool read_only);
    // Metadata-only reads and empty slices cannot probe the first element.
    bool current_span(uint32_t id, uint32_t snapshot, uint64_t key) const noexcept {
        if (!id || id > lists_.size() || !key) return false;
        const auto& list = lists_[id - 1];
        return list.array_backed && list.version == snapshot && list.array_key == key;
    }
    uint32_t immutable_empty();
    uint32_t immutable_storage(Storage& storage, uint32_t id);
    const auto& immutable_views() const { return immutable_views_; }
    int32_t immutable_item(Storage& storage, uint32_t id, int32_t index) const;
    Number immutable_array(Storage& storage, const Call& call, uint32_t receiver, const std::vector<Number>& args,
                           const std::function<std::vector<int32_t>(size_t)>& source,
                           const std::function<SpanView(size_t)>& span,
                           const std::function<int32_t(size_t, int32_t, int32_t)>& callback);
    Number linear(Kind kind, ListOp op, Storage& storage, uint32_t receiver,
                  const std::vector<Number>& args);
    Number from_sequence(Kind kind, std::vector<int32_t> values, bool collection);
    Number copy_hash(uint32_t source);
    // Real .NET 10.0.14 HashSet<T> storage fields executed by LinkedHashSet IL.
    struct HashEntry {
        int32_t hash_code = 0;
        int32_t next = 0;
        uint32_t value = 0;
    };
    struct HashTable {
        bool active = false;
        bool is_string = false;
        uint32_t comparer = 0;
        std::shared_ptr<std::vector<int32_t>> buckets;
        std::shared_ptr<std::vector<HashEntry>> entries;
        uint64_t fast_mod_multiplier = 0;
        int32_t entry_count = 0;
        int32_t free_list = -1;
        int32_t free_count = 0;
    };
    uint32_t create_hash_table(bool is_string);
    void ensure_hash_table(uint32_t id);
    HashTable& hash_table(uint32_t id);
    const HashTable& hash_table(uint32_t id) const;
    uint32_t& hash_version(uint32_t id);
    void hash_charge(uint32_t old_words, uint32_t new_words);
    bool is_string_hash(uint32_t id) const noexcept {
        return id && id <= lists_.size() && lists_[id - 1].hash.active && lists_[id - 1].hash.is_string;
    }
    // The compact store retains the original entry indices and the free-list
    // stack. Expose their two field values without maintaining another count.
    std::pair<uint32_t, uint32_t> hash_fields(uint32_t receiver) const {
        const auto& set = lists_.at(receiver - 1);
        if (set.hash.active) {
            return {static_cast<uint32_t>(set.hash.entry_count),
                    static_cast<uint32_t>(set.hash.free_count)};
        }
        if (set.array_backed || set.slots.size() != set.count || set.positions.size() != set.count ||
            set.count + set.free_slots.size() > set.capacity)
            throw StorageError{3, "inconsistent set slot storage"};
        const auto free_count = static_cast<uint32_t>(set.free_slots.size());
        return {set.count + free_count, free_count};
    }
    // The existing compact store retains real entry indices, including holes
    // left by removals. AddIfNotPresent writes the index even for a duplicate.
    int32_t hash_entry(uint32_t receiver, int32_t value) const {
        const auto& set = lists_.at(receiver - 1);
        const auto found = set.positions.find(value);
        if (found == set.positions.end()) return -1;
        if (found->second >= set.capacity || found->second > INT32_MAX)
            throw StorageError{3, "invalid set entry index"};
        return static_cast<int32_t>(found->second);
    }
    bool hash_insert(uint32_t receiver, int32_t value, int32_t& entry) {
        const auto inserted = set_add(lists_.at(receiver - 1), true, value);
        entry = hash_entry(receiver, value);
        if (entry < 0) throw StorageError{3, "missing set entry after insertion"};
        return inserted;
    }
    Number immutable(Storage& storage, const Call& call, uint32_t receiver, const std::vector<Number>& args,
                     const std::function<std::vector<int32_t>(size_t)>& sequence,
                     const std::function<int32_t(int32_t, int32_t)>& callback);
    Number set_operation(Kind kind, ListOp op, uint32_t receiver, const std::vector<int32_t>& values,
                         uint32_t hash_source, uint32_t sorted_source);
    void insert_range(uint32_t id, int32_t index, const std::vector<int32_t>& values);
    void transfer(ListOp op, uint32_t id, int32_t index, const SpanView& view);
    bool move_next(uint32_t id, uint32_t version, uint32_t& position, uint32_t& current) const;
    uint32_t start_iterator(IteratorFamily family);
    bool advance(IteratorFamily family, uint32_t id, uint32_t version, uint32_t& position, uint32_t& current);
    uint32_t empty_array() const noexcept { return empty_; }

private:
    struct List {
        std::vector<int32_t> data;
        uint32_t capacity = 0;
        uint32_t version = 0;
        // Stack / queue buffers are sized to capacity. Only the live ring
        // [head, head + count) participates in reads and copies.
        uint32_t head = 0;
        uint32_t count = 0;
        // HashSet enumerates occupied slots in increasing index order. A
        // removal frees its index for the next insertion, in LIFO order.
        std::unordered_map<int32_t, uint32_t> positions;
        std::vector<uint32_t> slots;
        std::vector<uint32_t> free_slots;
        HashTable hash;
        std::vector<int32_t> mapped;
        uint32_t snapshot = 0;
        uint32_t snapshot_version = 0;
        // Builder.Reverse may touch spare capacity. Only allocate this tail
        // on demand, in reverse order so appending drops the last slot.
        std::vector<int32_t> builder_spare{};
        // List<int> owns a zero-initialized array. Only [0, count) is live.
        // Packed builders and the other collection families keep their
        // existing representations and use data.size() for list operations.
        bool array_backed = false;
        uint8_t element = 8;
        // Assigned on first borrow. A replacement array has no key yet.
        mutable uint64_t array_key = 0;
        ListArrayViews views{};
        size_t size() const { return array_backed ? count : data.size(); }
        void erase(size_t offset, size_t amount);
        void insert(size_t offset, const int32_t* first, size_t amount);
    };
    Number create(std::vector<int32_t> values, uint32_t capacity, bool array_backed = false);
    void reserve(List& list, uint32_t capacity);
    void ensure(List& list, uint32_t required);
    Number set_member(Kind kind, ListOp op, Storage& storage, uint32_t receiver,
                      const std::vector<Number>& args);
    bool set_add(List& list, bool hash, int32_t value);
    bool set_remove(List& list, bool hash, int32_t value);
    void set_trim(List& list, uint32_t capacity);
    Number sorted_list(ListOp op, uint32_t receiver, const std::vector<Number>& args);
    // A managed callback can allocate another list. Keep each List stable.
    std::deque<List> lists_;
    std::vector<uint32_t> sorted_positions_;
    std::vector<uint32_t> wrappers_;
    uint32_t allocated_ = 0;
    uint32_t immutable_array_empty_ = 0;
    std::unordered_map<uint32_t, uint32_t> immutable_views_;
    uint32_t empty_ = 0;
    uint32_t immutable_empty_ = 0;
    uint32_t empty_builder_view_ = 0;
};

}  // namespace novaclr::vm::typed
#endif
