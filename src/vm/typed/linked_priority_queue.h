#ifndef NOVACLR_VM_TYPED_LINKED_PRIORITY_QUEUE_H
#define NOVACLR_VM_TYPED_LINKED_PRIORITY_QUEUE_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/plan.h"
#include "vm/typed/value_comparer_type.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {

inline constexpr std::string_view pq_collections_identity =
    "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view pq_core_identity =
    "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0";
inline constexpr std::string_view pq_runtime_identity =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view pq_generic_ns = "System.Collections.Generic";

enum class PqElemTag : uint8_t {
    None = 0,
    I32 = 1,
    U32 = 2,
    I64 = 3,
    U64 = 4,
    F32 = 5,
    F64 = 6,
    String = 7,
    Object = 8,
};

inline constexpr PqElemTag pq_tag_from_cli(uint8_t cli) noexcept {
    switch (cli) {
    case 0x08: return PqElemTag::I32;
    case 0x09: return PqElemTag::U32;
    case 0x0a: return PqElemTag::I64;
    case 0x0b: return PqElemTag::U64;
    case 0x0c: return PqElemTag::F32;
    case 0x0d: return PqElemTag::F64;
    case 0x0e: return PqElemTag::String;
    case 0x1c: return PqElemTag::Object;
    default: return PqElemTag::None;
    }
}

inline constexpr uint8_t pq_cli_from_tag(PqElemTag tag) noexcept {
    switch (tag) {
    case PqElemTag::I32: return 0x08;
    case PqElemTag::U32: return 0x09;
    case PqElemTag::I64: return 0x0a;
    case PqElemTag::U64: return 0x0b;
    case PqElemTag::F32: return 0x0c;
    case PqElemTag::F64: return 0x0d;
    case PqElemTag::String: return 0x0e;
    case PqElemTag::Object: return 0x1c;
    default: return 0;
    }
}

inline constexpr bool pq_is_reference(PqElemTag tag) noexcept {
    return tag == PqElemTag::String || tag == PqElemTag::Object;
}

inline constexpr bool pq_is_supported_priority(PqElemTag tag) noexcept {
    return tag != PqElemTag::None && tag != PqElemTag::Object;
}

inline constexpr Type pq_stack_type(PqElemTag tag) noexcept {
    switch (tag) {
    case PqElemTag::I32:
    case PqElemTag::U32: return {Kind::I32};
    case PqElemTag::I64:
    case PqElemTag::U64: return {Kind::I64};
    case PqElemTag::F32: return {Kind::F32};
    case PqElemTag::F64: return {Kind::F64};
    case PqElemTag::String: return {Kind::String};
    case PqElemTag::Object: return {Kind::Object};
    default: return {};
    }
}

inline constexpr Type pq_byref_type(PqElemTag tag) noexcept {
    switch (tag) {
    case PqElemTag::I32: return {Kind::ByRef, 0};
    case PqElemTag::U32: return {Kind::ByRef, 9};
    case PqElemTag::I64:
    case PqElemTag::U64: return {Kind::NativeAddress, 0};
    case PqElemTag::F32: return {Kind::NativeAddress, 12};
    case PqElemTag::F64: return {Kind::NativeAddress, 13};
    case PqElemTag::String: return {Kind::ReferenceAddress, 0};
    case PqElemTag::Object: return {Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)};
    default: return {};
    }
}

inline constexpr Type pq_extra_comparer_interface(uint8_t cli) noexcept {
    if (cli == 0x0c || cli == 0x0d || cli == 0x0e)
        return {Kind::IntComparer, 0x80000000u | (static_cast<uint32_t>(cli) << 1)};
    return {};
}

inline constexpr uint8_t pq_extra_comparer_cli(Type type) noexcept {
    if (type.kind != Kind::IntComparer || !(type.token & 0x80000000u) || (type.token & 1u)) return 0;
    const auto cli = static_cast<uint8_t>((type.token & 0x7fffffffu) >> 1);
    return (cli == 0x0c || cli == 0x0d || cli == 0x0e) ? cli : 0;
}

inline Type pq_comparer_interface(PqElemTag prio) noexcept {
    const auto cli = pq_cli_from_tag(prio);
    if (cli >= 4 && cli <= 11) {
        const auto base = integer_order_type(cli);
        return base != Type{} ? order_interface_type(base) : Type{};
    }
    return pq_extra_comparer_interface(cli);
}

inline constexpr uint32_t pq_type_token(PqElemTag elem, PqElemTag prio, uint8_t subkind = 0) noexcept {
    return static_cast<uint32_t>(elem) |
           (static_cast<uint32_t>(prio) << 4) |
           (static_cast<uint32_t>(subkind) << 8);
}

inline constexpr PqElemTag pq_token_elem(uint32_t tok) noexcept {
    return static_cast<PqElemTag>(tok & 0x0fu);
}

inline constexpr PqElemTag pq_token_prio(uint32_t tok) noexcept {
    return static_cast<PqElemTag>((tok >> 4) & 0x0fu);
}

inline constexpr uint8_t pq_token_subkind(uint32_t tok) noexcept {
    return static_cast<uint8_t>((tok >> 8) & 0x0fu);
}

inline bool pq_valid_type(Type type) noexcept {
    if (type.kind != Kind::LinkedPriorityQueue) return false;
    if ((type.token & ~0x0fffu) != 0) return false;
    const auto elem = pq_token_elem(type.token);
    const auto prio = pq_token_prio(type.token);
    const auto sub = pq_token_subkind(type.token);
    return elem != PqElemTag::None && static_cast<uint8_t>(elem) <= 8 &&
           pq_is_supported_priority(prio) && sub <= 1;
}

inline bool pq_type_ref(const Module& module, uint32_t token, uint8_t& subkind) {
    const auto& t = module.tables;
    auto row = token & 0xffffffu;
    if ((token >> 24) != 1 || !row || row > t.count(1)) return false;
    if (assembly_type_ref(module, row, "PriorityQueue`2", pq_generic_ns, pq_collections_identity)) {
        subkind = 0;
        return true;
    }
    const auto scope = t.get(1, row, 0);
    if ((scope & 3u) == 3 && t.string(t.get(1, row, 1)) == "UnorderedItemsCollection" &&
        t.string(t.get(1, row, 2)).empty() &&
        assembly_type_ref(module, scope >> 2, "PriorityQueue`2", pq_generic_ns, pq_collections_identity)) {
        subkind = 1;
        return true;
    }
    return false;
}

// Parse closed TypeSpec for PriorityQueue<TElement, TPriority> or UnorderedItemsCollection.
inline Type pq_parse_type_spec(const Module& module, uint32_t spec_row) {
    const auto& t = module.tables;
    if (!spec_row || spec_row > t.count(27)) return {};
    Shape s(module, t.blob(t.get(27, spec_row, 0)));
    uint32_t ref = 0;
    if (!s.take({0x15, 0x12}) || !s.type_ref(ref)) return {};
    uint8_t sub = 0;
    if (!pq_type_ref(module, ref, sub) || !s.take({2})) return {};
    if (s.remaining() != 2) return {};
    const auto blob = t.blob(t.get(27, spec_row, 0));
    const auto* data = module.image.bytes.data() + blob.offset + blob.size - 2;
    const auto elem = pq_tag_from_cli(data[0]);
    const auto prio = pq_tag_from_cli(data[1]);
    if (elem == PqElemTag::None || !pq_is_supported_priority(prio)) return {};
    return {Kind::LinkedPriorityQueue, pq_type_token(elem, prio, sub)};
}

// Check if a caller MemberRef targets System.Collections!PriorityQueue`2 (or nested UnorderedItemsCollection).
inline bool pq_is_member_call(const Module& module, uint32_t token) {
    if ((token >> 24) != 10) return false;
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if (!row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4u) return false;
    const auto spec_row = parent >> 3;
    if (!spec_row || spec_row > t.count(27)) return false;
    Shape s(module, t.blob(t.get(27, spec_row, 0)));
    uint32_t ref = 0;
    uint8_t sub = 0;
    return s.take({0x15, 0x12}) && s.type_ref(ref) && pq_type_ref(module, ref, sub);
}

enum class PqOp : uint32_t {
    None = 0,
    Ctor0,
    CtorCap,
    CtorCmp,
    CtorCapCmp,
    GetCount,
    GetCapacity,
    GetComparer,
    GetUnorderedItems,
    Enqueue,
    Peek,
    Dequeue,
    DequeueEnqueue,
    TryDequeue,
    TryPeek,
    EnqueueDequeue,
    Clear,
    EnsureCapacity,
    TrimExcess,
    UnorderedGetCount,
};

// Verified IL graph spanning System.Collections.dll and System.Private.CoreLib.dll.
struct LinkedPriorityQueue {
    enum class Img : uint8_t { Collections = 0, Core = 1 };

    enum class FieldId : uint8_t {
        None = 0,
        PqNodes,
        PqComparer,
        PqSize,
        PqVersion,
        PqUnorderedItems,
        UnorderedQueue,
        SrUsingResourceKeys,
        SrResourceManager,
        TupleItem1,
        TupleItem2,
        CoreEmptyArrayValue,
        CoreComparerDefault,
        CoreComparisonDelegate,
        CoreRawArrayData,
        CoreRawArrayLength,
        CoreMtComponentSize,
        CoreMtBaseSize,
        CoreMtFlags,
        CoreTypeHandleAddr,
        CoreSrUsingResourceKeys,
    };

    enum class ServiceId : uint8_t {
        None = 0,
        AppContextTryGetSwitch,
        ResourceManagerCtor,
        ResourceManagerGetString,
        CoreSrGetResourceString,
        TypeGetTypeFromHandle,
        RuntimeHelpersIsRefOrContainsRefs,
        MemoryMarshalGetArrayDataRef,
        BufferMemmove,
        RuntimeHelpersGetMethodTable,
        UnsafeAs,
        UnsafeAddByteOffset,
        SpanHelpersClearWithRefs,
        SpanHelpersClearWithoutRefs,
        RuntimeTypeGetNativeTypeHandle,
        GcKeepAlive,
        StringFormat2,
        StringCompare3,
        InvalidOpCtorMsg,
        ArgOutOfRangeCtorParamValMsg,
        ArgNullCtorParam,
        ArgExceptionCtorMsg,
        ComparisonInvoke,
        IComparerCompare,
        ThrowHelperArgNull,
        ThrowHelperArgOutOfRange,
        ThrowHelperIndexOutOfRange,
        InlineArrayElementRef,
        InlineArrayAsReadOnlySpan,
        StringJoinSpan,
        MethodTableMultiDimRank,
        UnsafeAdd,
        TypeIsSubclassOf,
    };

    struct CallTarget {
        Img target_img = Img::Collections;
        uint32_t target_token = 0;        // MethodDef in target_img
        ServiceId service = ServiceId::None;
        bool is_virtual_comparer = false; // IComparer<TPriority>::Compare (custom/default/callback)
        bool is_default_comparer = false; // Comparer<TPriority>::Compare (GenericComparer<TPriority>)
        bool is_constrained_compare_to = false;
        bool is_constrained_is_negative = false;
        bool is_type_is_value_type_impl = false;
        uint8_t arg_count = 0;            // explicit args + this (total stack pops; for newobj excludes this)
        bool has_return = false;
        bool is_instance = false;
    };

    struct EhClause {
        uint32_t kind = 0; // 0 = catch, 2 = finally
        uint32_t try_begin = 0;
        uint32_t try_end = 0;
        uint32_t handler_begin = 0;
        uint32_t handler_end = 0;
        std::string catch_type;
    };

    struct Body {
        Img img = Img::Collections;
        const Method* method = nullptr;
        uint32_t owner_type = 0;
        uint32_t local_count = 0;
        uint32_t total_args = 0; // including this
        bool has_return = false;
        bool is_instance = false;
        std::vector<Instruction> code;
        std::vector<EhClause> handlers;
        std::map<uint32_t, CallTarget> calls;   // key = instruction index
        std::map<uint32_t, FieldId> fields;     // key = instruction index
        std::map<uint32_t, std::u16string> strings; // key = instruction index (ldstr)
        std::map<uint32_t, uint8_t> token_tags; // key = instruction index (ldtoken/box/initobj/etc.)
        // token_tags: 1=TElement, 2=TPriority, 3=ValueTuple<TElement,TPriority>, 4=FxResources.SR, 5=CoreSR, 6=ValueType, 7=Int32
    };

    const Module* collections = nullptr;
    const Module* core = nullptr;
    const Module* runtime = nullptr;
    uint32_t collections_sr_resource_td = 0;
    uint32_t core_sr_resource_td = 0;
    uint32_t collections_sr_cctor = 0;
    uint32_t core_sr_cctor = 0;

    // Resolved MethodDef tokens in System.Collections.dll
    uint32_t pq_typedef = 0;
    uint32_t unordered_typedef = 0;
    std::array<uint32_t, 20> entry_methods{}; // indexed by PqOp

    // Keyed by (uint8_t(Img) << 32) | MethodDef token
    std::map<uint64_t, Body> bodies;

    // Resolved CoreLib helper MethodDef tokens for virtual/generic dispatch
    uint32_t core_generic_comparer_compare = 0;
    uint32_t core_comparison_comparer_compare = 0;
    uint32_t core_icomparer_compare = 0;
    uint32_t core_comparison_invoke = 0;
    uint32_t core_runtime_type_is_value_type_impl = 0;
    uint32_t core_int32_is_negative = 0;
    std::array<uint32_t, 9> core_compare_to{}; // indexed by PqElemTag

    size_t total_il_bytes = 0;

    static constexpr uint64_t body_key(Img img, uint32_t token) noexcept {
        return (static_cast<uint64_t>(img) << 32) | token;
    }
    const Body* find_body(Img img, uint32_t token) const noexcept {
        const auto it = bodies.find(body_key(img, token));
        return it == bodies.end() ? nullptr : &it->second;
    }
};

struct LinkedPriorityQueueSite {
    const LinkedPriorityQueue* graph = nullptr;
    PqOp op = PqOp::None;
    PqElemTag elem = PqElemTag::None;
    PqElemTag prio = PqElemTag::None;
    Type owner;
    Signature signature;
    uint32_t id = 0; // static_cast<uint32_t>(op)
    uint32_t entry_method = 0;
    bool is_ctor = false;
    bool has_out_params = false;
};

// Runtime heap state for PriorityQueue<TElement, TPriority> instances inside one Execution.
struct LinkedPriorityQueueState {
    struct Cell {
        uint64_t bits = 0;
        uint32_t aux = 0;   // delegate handle for ComparisonComparer, or StringComparer mode
        uint32_t aux2 = 0;  // factory token for ComparisonComparer
        uint8_t kind = 0;   // 0=raw/scalar, 1=string, 2=object, 3=default_comparer, 4=comparison_comparer, 5=string_comparer
    };

    struct NodePair {
        Cell elem;
        Cell prio;
    };

    struct NodeArray {
        PqElemTag elem_tag = PqElemTag::None;
        PqElemTag prio_tag = PqElemTag::None;
        std::vector<NodePair> items;
    };

    struct QueueObj {
        PqElemTag elem_tag = PqElemTag::None;
        PqElemTag prio_tag = PqElemTag::None;
        uint32_t nodes_id = 0;     // 1-based into arrays
        Cell comparer{};           // null (kind=0,bits=0) or comparer Cell
        int32_t size = 0;
        int32_t version = 0;
        uint32_t unordered_id = 0; // 1-based into unordered_views
    };

    struct UnorderedView {
        uint32_t queue_id = 0;
    };

    std::vector<QueueObj> queues;
    std::vector<NodeArray> arrays;
    std::vector<UnorderedView> unordered_views;
    std::map<std::pair<uint8_t, uint8_t>, uint32_t> empty_arrays; // (elem, prio) -> 1-based array id

    // SR static state (per execution)
    bool collections_sr_cctor_done = false;
    bool collections_sr_using_keys = false;
    uint32_t collections_sr_rm = 0;
    bool core_sr_using_keys = false;

    static constexpr uint32_t max_queues = 4096;
    static constexpr uint32_t max_arrays = 16384;
    static constexpr uint32_t max_elements = 1048576;
    size_t total_allocated_elements = 0;

    uint32_t alloc_queue(PqElemTag elem, PqElemTag prio) {
        if (queues.size() >= max_queues) return 0;
        queues.push_back(QueueObj{elem, prio, 0, {}, 0, 0, 0});
        return static_cast<uint32_t>(queues.size());
    }

    uint32_t alloc_array(PqElemTag elem, PqElemTag prio, uint32_t length) {
        if (arrays.size() >= max_arrays || length > max_elements ||
            total_allocated_elements + length > max_elements * 4) return 0;
        arrays.push_back(NodeArray{elem, prio, std::vector<NodePair>(length)});
        total_allocated_elements += length;
        return static_cast<uint32_t>(arrays.size());
    }

    uint32_t empty_array(PqElemTag elem, PqElemTag prio) {
        const auto key = std::make_pair(static_cast<uint8_t>(elem), static_cast<uint8_t>(prio));
        const auto it = empty_arrays.find(key);
        if (it != empty_arrays.end()) return it->second;
        const auto id = alloc_array(elem, prio, 0);
        if (id) empty_arrays.emplace(key, id);
        return id;
    }

    uint32_t alloc_unordered(uint32_t queue_id) {
        if (unordered_views.size() >= max_queues) return 0;
        unordered_views.push_back(UnorderedView{queue_id});
        return static_cast<uint32_t>(unordered_views.size());
    }
};

// Active interpreter frame root scanner so GC.Collect() during user IComparer callbacks roots live values.
struct LinkedPriorityQueueRootScope {
    std::vector<uint32_t> queue_ids;
    std::vector<uint32_t> array_ids;
    std::vector<uint32_t> string_ids;
    std::vector<uint32_t> object_ids;
    std::vector<uint32_t> delegate_ids;
};

}  // namespace novaclr::vm::typed

#endif
