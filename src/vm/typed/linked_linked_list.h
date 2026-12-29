#ifndef NOVACLR_VM_TYPED_LINKED_LINKED_LIST_H
#define NOVACLR_VM_TYPED_LINKED_LINKED_LIST_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/network_option.h"
#include "vm/typed/plan.h"
#include "vm/typed/storage.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

// Private GC storage tags for LinkedList<T> and LinkedListNode<T> (T in {Int32, String}).
// Outside all metadata tables, boxed kind tags (0xff00xxxx), weak wrappers (0xa5),
// and closed/array identities.
inline constexpr uint32_t linked_list_int_tag    = 0xa6000001u;
inline constexpr uint32_t linked_list_string_tag = 0xa6000002u;
inline constexpr uint32_t linked_node_int_tag    = 0xa6000003u;
inline constexpr uint32_t linked_node_string_tag = 0xa6000004u;

inline constexpr std::string_view linked_list_collections_identity =
    "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

inline constexpr bool linked_list_element_tag(uint32_t token) noexcept {
    return token == 8u || token == 14u;
}

inline constexpr bool linked_list_reference_type(Type type) noexcept {
    return (type.kind == Kind::LinkedList || type.kind == Kind::LinkedListNode) &&
           linked_list_element_tag(type.token);
}

inline constexpr bool linked_list_enumerator_type(Type type) noexcept {
    return type.kind == Kind::LinkedListEnumerator && linked_list_element_tag(type.token);
}

inline constexpr uint32_t linked_list_gc_tag(Kind kind, uint32_t element) noexcept {
    if (kind == Kind::LinkedList) {
        return element == 8u ? linked_list_int_tag : element == 14u ? linked_list_string_tag : 0u;
    }
    if (kind == Kind::LinkedListNode) {
        return element == 8u ? linked_node_int_tag : element == 14u ? linked_node_string_tag : 0u;
    }
    return 0u;
}

inline constexpr bool is_linked_list_gc_tag(uint32_t tag) noexcept {
    return tag == linked_list_int_tag || tag == linked_list_string_tag;
}

inline constexpr bool is_linked_node_gc_tag(uint32_t tag) noexcept {
    return tag == linked_node_int_tag || tag == linked_node_string_tag;
}

inline constexpr bool is_linked_list_any_tag(uint32_t tag) noexcept {
    return is_linked_list_gc_tag(tag) || is_linked_node_gc_tag(tag);
}

inline bool linked_list_type_ref(const Module& module, uint32_t token, Kind& kind) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if ((token >> 24) != 1 || !row || row > t.count(1)) return false;
    const auto name = t.string(t.get(1, row, 1));
    const auto ns = t.string(t.get(1, row, 2));
    if (ns.empty() && name == "Enumerator") {
        const auto scope = t.get(1, row, 0);
        if ((scope & 3u) != 3u) return false;
        if (!assembly_type_ref(module, scope >> 2, "LinkedList`1", "System.Collections.Generic",
                               linked_list_collections_identity)) return false;
        kind = Kind::LinkedListEnumerator;
        return true;
    }
    if (assembly_type_ref(module, row, "LinkedList`1", "System.Collections.Generic",
                          linked_list_collections_identity)) {
        kind = Kind::LinkedList;
        return true;
    }
    if (assembly_type_ref(module, row, "LinkedListNode`1", "System.Collections.Generic",
                          linked_list_collections_identity)) {
        kind = Kind::LinkedListNode;
        return true;
    }
    return false;
}

// Real GC-heap backing for LinkedList<T> and LinkedListNode<T>.
// LinkedList<T> layout:   [0]=head(Ref), [RefSlot]=count(i32), [RefSlot+4]=version(i32).
// LinkedListNode<T> layout: [0]=list(Ref), [RefSlot]=next(Ref), [2*RefSlot]=prev(Ref), [3*RefSlot]=item(i32/StringPool id).
// All reference slots participate in gc::Heap marking, generational write barriers,
// WeakReference observation, and cyclic garbage reclamation.
class LinkedListStorage final {
public:
    static constexpr std::size_t ref_size = sizeof(gc::RefSlot);
    static constexpr std::size_t list_head_off    = 0;
    static constexpr std::size_t list_count_off   = ref_size;
    static constexpr std::size_t list_version_off = ref_size + 4;
    static constexpr std::size_t list_size        = ref_size + 8;

    static constexpr std::size_t node_list_off = 0;
    static constexpr std::size_t node_next_off = ref_size;
    static constexpr std::size_t node_prev_off = 2 * ref_size;
    static constexpr std::size_t node_item_off = 3 * ref_size;
    static constexpr std::size_t node_size     = 3 * ref_size + 4;

    static uint32_t allocate_list(Storage& storage, uint32_t element) {
        const auto tag = linked_list_gc_tag(Kind::LinkedList, element);
        if (!tag) throw StorageError{3, "invalid LinkedList element tag"};
        storage.charge(384 + list_size + sizeof(uint32_t));
        return storage.publish(storage.heap_.allocate(list_size, {0u}), tag);
    }

    static uint32_t allocate_node(Storage& storage, uint32_t element) {
        const auto tag = linked_list_gc_tag(Kind::LinkedListNode, element);
        if (!tag) throw StorageError{3, "invalid LinkedListNode element tag"};
        storage.charge(384 + node_size + 3 * sizeof(uint32_t));
        return storage.publish(
            storage.heap_.allocate(node_size, {
                static_cast<uint32_t>(node_list_off),
                static_cast<uint32_t>(node_next_off),
                static_cast<uint32_t>(node_prev_off),
            }),
            tag);
    }

    static void check_list(const Storage& storage, uint32_t ref, uint32_t element) {
        if (!ref) throw StorageError{6, "System.NullReferenceException"};
        if (storage.type(ref) != linked_list_gc_tag(Kind::LinkedList, element))
            throw StorageError{3, "invalid LinkedList storage tag"};
    }

    static void check_node(const Storage& storage, uint32_t ref, uint32_t element) {
        if (!ref) throw StorageError{6, "System.NullReferenceException"};
        if (storage.type(ref) != linked_list_gc_tag(Kind::LinkedListNode, element))
            throw StorageError{3, "invalid LinkedListNode storage tag"};
    }

    static uint32_t read_ref(const Storage& storage, uint32_t owner, std::size_t offset) {
        gc::Ref ref = 0;
        if (!storage.heap_.read_ref(owner, offset, ref) || ref > UINT32_MAX)
            throw StorageError{3, "invalid LinkedList reference read"};
        return static_cast<uint32_t>(ref);
    }

    static void write_ref(Storage& storage, uint32_t owner, std::size_t offset, uint32_t target) {
        if (!storage.heap_.write_ref(owner, offset, target))
            throw StorageError{3, "invalid LinkedList reference write"};
    }

    static uint32_t read_u32(const Storage& storage, uint32_t owner, std::size_t offset) {
        int32_t value = 0;
        if (!storage.heap_.read_i32(owner, offset, value))
            throw StorageError{3, "invalid LinkedList scalar read"};
        return static_cast<uint32_t>(value);
    }

    static void write_u32(Storage& storage, uint32_t owner, std::size_t offset, uint32_t bits) {
        const auto value = static_cast<int32_t>(bits);
        if (!storage.heap_.write_i32(owner, offset, value))
            throw StorageError{3, "invalid LinkedList scalar write"};
    }

    static uint32_t list_head(const Storage& s, uint32_t ref, uint32_t el) {
        check_list(s, ref, el);
        return read_ref(s, ref, list_head_off);
    }
    static void set_list_head(Storage& s, uint32_t ref, uint32_t el, uint32_t node) {
        check_list(s, ref, el);
        if (node) check_node(s, node, el);
        write_ref(s, ref, list_head_off, node);
    }
    static uint32_t list_count(const Storage& s, uint32_t ref, uint32_t el) {
        check_list(s, ref, el);
        return read_u32(s, ref, list_count_off);
    }
    static void set_list_count(Storage& s, uint32_t ref, uint32_t el, uint32_t val) {
        check_list(s, ref, el);
        write_u32(s, ref, list_count_off, val);
    }
    static uint32_t list_version(const Storage& s, uint32_t ref, uint32_t el) {
        check_list(s, ref, el);
        return read_u32(s, ref, list_version_off);
    }
    static void set_list_version(Storage& s, uint32_t ref, uint32_t el, uint32_t val) {
        check_list(s, ref, el);
        write_u32(s, ref, list_version_off, val);
    }

    static uint32_t node_list(const Storage& s, uint32_t ref, uint32_t el) {
        check_node(s, ref, el);
        return read_ref(s, ref, node_list_off);
    }
    static void set_node_list(Storage& s, uint32_t ref, uint32_t el, uint32_t list) {
        check_node(s, ref, el);
        if (list) check_list(s, list, el);
        write_ref(s, ref, node_list_off, list);
    }
    static uint32_t node_next(const Storage& s, uint32_t ref, uint32_t el) {
        check_node(s, ref, el);
        return read_ref(s, ref, node_next_off);
    }
    static void set_node_next(Storage& s, uint32_t ref, uint32_t el, uint32_t node) {
        check_node(s, ref, el);
        if (node) check_node(s, node, el);
        write_ref(s, ref, node_next_off, node);
    }
    static uint32_t node_prev(const Storage& s, uint32_t ref, uint32_t el) {
        check_node(s, ref, el);
        return read_ref(s, ref, node_prev_off);
    }
    static void set_node_prev(Storage& s, uint32_t ref, uint32_t el, uint32_t node) {
        check_node(s, ref, el);
        if (node) check_node(s, node, el);
        write_ref(s, ref, node_prev_off, node);
    }
    static uint32_t node_item(const Storage& s, uint32_t ref, uint32_t el) {
        check_node(s, ref, el);
        return read_u32(s, ref, node_item_off);
    }
    static void set_node_item(Storage& s, uint32_t ref, uint32_t el, uint32_t bits) {
        check_node(s, ref, el);
        write_u32(s, ref, node_item_off, bits);
    }
};

// Verified closed .NET 10.0.14 System.Collections.dll + System.Private.CoreLib.dll
// IL graph for System.Collections.Generic.LinkedList<T>, LinkedListNode<T>,
// and LinkedList<T>.Enumerator (T in {Int32 (8), String (14)}).
struct LinkedLinkedList {
    enum Target : uint8_t {
        // Public LinkedList<T> entries (System.Collections.dll)
        ListCtor, ListCtorEnumerable,
        GetCount, GetFirst, GetLast,
        AddFirstValue, AddFirstNode,
        AddLastValue, AddLastNode,
        AddBeforeValue, AddBeforeNode,
        AddAfterValue, AddAfterNode,
        Clear, Contains, CopyTo, Find, FindLast, GetEnumerator,
        RemoveValue, RemoveNode, RemoveFirst, RemoveLast,
        // Internal LinkedList<T> helpers (System.Collections.dll)
        InternalInsertNodeBefore, InternalInsertNodeToEmptyList,
        InternalRemoveNode, ValidateNewNode, ValidateNode,
        // LinkedListNode<T> (System.Collections.dll)
        NodeCtorValue, NodeCtorInternal,
        NodeGetList, NodeGetNext, NodeGetPrevious,
        NodeGetValue, NodeSetValue, NodeInvalidate,
        // LinkedList<T>.Enumerator (System.Collections.dll)
        EnumCtor, EnumGetCurrent, EnumMoveNext, EnumDispose,
        // System.SR (System.Collections.dll)
        SrUsingResourceKeys, SrGetResourceManager, SrGetResourceString,
        SrLinkedListEmpty, SrLinkedListNodeIsAttached, SrExternalLinkedListNode,
        SrBiggerThanCollection, SrInsufficientSpace, SrEnumFailedVersion,
        // System.Private.CoreLib.dll real IL bodies
        CoreObjectCtor,
        CoreArgNullThrowIfNull, CoreArgNullThrow,
        CoreArgOorThrowIfNegative, CoreArgOorThrowNegative, CoreIntIsNegative,
        CoreSrMustBeNonNegative, CoreSrUsingResourceKeys, CoreSrGetResourceString,
        CoreEqDefault, CoreEqEquals, CoreItemEquals,
        // Terminal service leaves (runtime/resource/exception/string intrinsics)
        FirstService,
        ServiceTypeGetTypeFromHandle = FirstService,
        ServiceResourceManagerCtor,
        ServiceResourceManagerGetString,
        ServiceCoreInternalResource,
        ServiceCoreSrFormat2,
        ServiceNewInvalidOp,
        ServiceNewArgNull,
        ServiceNewArg,
        ServiceNewArgOor3,
        ServiceStringLength,
        ServiceStringEqualsHelper,
        ServiceEnumOpen,
        ServiceEnumMoveNext,
        ServiceEnumCurrent,
        ServiceEnumDispose,
        Size
    };

    enum Field : uint8_t {
        NoField,
        ListHead, ListCount, ListVersion,
        NodeList, NodeNext, NodePrev, NodeItem,
        EnumList, EnumNode, EnumVersion, EnumCurrent, EnumIndex,
        ColSrUsingKeys, ColSrManager,
        CoreSrUsingKeys, CoreEqDefaultField,
    };

    struct Body {
        Function fn;
        std::vector<Field> fields;
        std::vector<Target> calls;
        const Image* image = nullptr;
    };

    using Site = struct LinkedLinkedListSite;

    uint8_t element = 0; // 8 (Int32) or 14 (String)
    const Image* collections_image = nullptr;
    const Module* collections_module = nullptr;
    const Image* core_image = nullptr;
    const Module* core_module = nullptr;
    uint32_t fx_sr_type = 0; // FxResources.System.Collections.SR TypeDef in System.Collections.dll
    std::array<Body, Size> bodies;
    std::map<uint32_t, std::u16string> collections_literals;
    std::map<uint32_t, std::u16string> core_literals;
    size_t literal_units = 0;
    size_t bytes = 0;

    static constexpr bool public_entry(Target target) noexcept {
        switch (target) {
        case ListCtor: case ListCtorEnumerable:
        case GetCount: case GetFirst: case GetLast:
        case AddFirstValue: case AddFirstNode:
        case AddLastValue: case AddLastNode:
        case AddBeforeValue: case AddBeforeNode:
        case AddAfterValue: case AddAfterNode:
        case Clear: case Contains: case CopyTo: case Find: case FindLast: case GetEnumerator:
        case RemoveValue: case RemoveNode: case RemoveFirst: case RemoveLast:
        case NodeCtorValue: case NodeGetList: case NodeGetNext: case NodeGetPrevious:
        case NodeGetValue: case NodeSetValue:
        case EnumGetCurrent: case EnumMoveNext: case EnumDispose:
            return true;
        default:
            return false;
        }
    }

    static constexpr bool is_constructor(Target target) noexcept {
        return target == ListCtor || target == ListCtorEnumerable || target == NodeCtorValue;
    }

    static constexpr bool is_enumerator_entry(Target target) noexcept {
        return target == EnumGetCurrent || target == EnumMoveNext || target == EnumDispose;
    }
};

struct LinkedLinkedListSite {
    const LinkedLinkedList* graph = nullptr;
    LinkedLinkedList::Target entry = LinkedLinkedList::Size;
    Call call;
    bool construct = false;
    bool constrained = false;
    uint32_t constraint = 0;
};

}  // namespace novaclr::vm::typed

#endif
