#ifndef NOVACLR_VM_TYPED_LINKED_SORTED_SET_H
#define NOVACLR_VM_TYPED_LINKED_SORTED_SET_H

#include "metadata/image.h"
#include "vm/typed/plan.h"
#include "vm/typed/storage.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {

// Private GC storage tags for System.Collections.Generic.SortedSet<T>,
// SortedSet<T>.TreeSubSet, SortedSet<T>.Node, SortedSet<T>+<Reverse>d__84,
// and internal Stack<Node> / Stack<(Node, Node)> backing arrays (T in {Int32, String}).
inline constexpr uint32_t sorted_set_int_tag = 0xa7000001u;
inline constexpr uint32_t sorted_set_string_tag = 0xa7000002u;
inline constexpr uint32_t sorted_subset_int_tag = 0xa7000003u;
inline constexpr uint32_t sorted_subset_string_tag = 0xa7000004u;
inline constexpr uint32_t sorted_node_int_tag = 0xa7000005u;
inline constexpr uint32_t sorted_node_string_tag = 0xa7000006u;
inline constexpr uint32_t sorted_rev_int_tag = 0xa7000007u;
inline constexpr uint32_t sorted_rev_string_tag = 0xa7000008u;
inline constexpr uint32_t sorted_node_stack_tag = 0xa7000009u;
inline constexpr uint32_t sorted_node_array_tag = 0xa700000au;
inline constexpr uint32_t sorted_pair_stack_tag = 0xa700000bu;
inline constexpr uint32_t sorted_pair_array_tag = 0xa700000cu;
inline constexpr uint32_t sorted_boxed_enum_int_tag = 0xa700000du;
inline constexpr uint32_t sorted_boxed_enum_string_tag = 0xa700000eu;

inline bool is_sorted_set_base_gc_tag(uint32_t tag) noexcept {
    return tag == sorted_set_int_tag || tag == sorted_set_string_tag;
}

inline bool is_sorted_subset_gc_tag(uint32_t tag) noexcept {
    return tag == sorted_subset_int_tag || tag == sorted_subset_string_tag;
}

inline bool is_sorted_set_gc_tag(uint32_t tag) noexcept {
    return is_sorted_set_base_gc_tag(tag) || is_sorted_subset_gc_tag(tag);
}

inline bool is_sorted_node_gc_tag(uint32_t tag) noexcept {
    return tag == sorted_node_int_tag || tag == sorted_node_string_tag;
}

inline bool is_sorted_rev_gc_tag(uint32_t tag) noexcept {
    return tag == sorted_rev_int_tag || tag == sorted_rev_string_tag;
}

inline bool is_sorted_boxed_enum_gc_tag(uint32_t tag) noexcept {
    return tag == sorted_boxed_enum_int_tag || tag == sorted_boxed_enum_string_tag;
}

inline bool is_sorted_any_gc_tag(uint32_t tag) noexcept {
    return tag >= sorted_set_int_tag && tag <= sorted_boxed_enum_string_tag;
}

inline uint8_t sorted_set_tag_element(uint32_t tag) noexcept {
    switch (tag) {
    case sorted_set_int_tag:
    case sorted_subset_int_tag:
    case sorted_node_int_tag:
    case sorted_rev_int_tag:
    case sorted_boxed_enum_int_tag:
        return 8u;
    case sorted_set_string_tag:
    case sorted_subset_string_tag:
    case sorted_node_string_tag:
    case sorted_rev_string_tag:
    case sorted_boxed_enum_string_tag:
        return 14u;
    default:
        return 0u;
    }
}

inline bool sorted_set_type(Type type) noexcept {
    return type == Type{Kind::IntSortedSet} || type == Type{Kind::SortedSet, 14u};
}

inline uint8_t sorted_set_type_element(Type type) noexcept {
    if (type == Type{Kind::IntSortedSet}) return 8u;
    if (type == Type{Kind::SortedSet, 14u}) return 14u;
    return 0u;
}

inline bool sorted_set_enumerator_type(Type type) noexcept {
    return (type.kind == Kind::IntListEnumerator && type.token == 4u) ||
           type == Type{Kind::SortedSetEnumerator, 14u};
}

// GC-heap backing storage for SortedSet<T>, TreeSubSet, Node, <Reverse>d__84,
// and Stack<Node> / Stack<(Node, Node)>. All child/tree/stack pointers live on
// gc::Heap with real write barriers and reference offset maps so GC.Collect()
// roots live trees, sub-views, enumerators, and reverse iterators, and
// physically reclaims removed/cleared nodes and unreachable trees/strings.
class SortedSetStorage {
public:
    // SortedSet<T>: [0]=root(Ref), [RefSlot]=count(i32), [RefSlot+4]=version(i32), [RefSlot+8]=comparer(u32)
    static constexpr uint32_t kSetRoot = 0u;
    static constexpr uint32_t kSetCount = static_cast<uint32_t>(sizeof(gc::RefSlot));
    static constexpr uint32_t kSetVersion = kSetCount + 4u;
    static constexpr uint32_t kSetComparer = kSetCount + 8u;
    static constexpr uint32_t kSetSize = kSetCount + 16u;

    // TreeSubSet<T> extends SortedSet<T>:
    //   [0..kSetSize) = base SortedSet<T> fields
    //   [kSetSize] = _underlying(Ref)
    //   [kSetSize+RefSlot] = _min(u32), +4=_max(u32), +8=_countVersion(i32), +12=flags(bit0=lBound, bit1=uBound)
    static constexpr uint32_t kSubUnderlying = kSetSize;
    static constexpr uint32_t kSubMin = kSubUnderlying + static_cast<uint32_t>(sizeof(gc::RefSlot));
    static constexpr uint32_t kSubMax = kSubMin + 4u;
    static constexpr uint32_t kSubCountVer = kSubMin + 8u;
    static constexpr uint32_t kSubFlags = kSubMin + 12u;
    static constexpr uint32_t kSubSize = kSubMin + 16u;

    // Node<T>: [0]=left(Ref), [RefSlot]=right(Ref), [2*RefSlot]=item(u32), [2*RefSlot+4]=color(u32)
    static constexpr uint32_t kNodeLeft = 0u;
    static constexpr uint32_t kNodeRight = static_cast<uint32_t>(sizeof(gc::RefSlot));
    static constexpr uint32_t kNodeItem = 2u * static_cast<uint32_t>(sizeof(gc::RefSlot));
    static constexpr uint32_t kNodeColor = kNodeItem + 4u;
    static constexpr uint32_t kNodeSize = kNodeItem + 8u;

    // <Reverse>d__84<T>:
    //   [0]=<>4__this(Ref), [RefSlot]=<e>._tree(Ref), [2*RefSlot]=<e>._stack(Ref), [3*RefSlot]=<e>._current(Ref)
    //   [4*RefSlot]=<>1__state(i32), +4=<>l__initialThreadId(i32), +8=<>2__current(u32),
    //   +12=<e>._version(i32), +16=<e>._reverse(u32)
    static constexpr uint32_t kRevThis = 0u;
    static constexpr uint32_t kRevEnumTree = static_cast<uint32_t>(sizeof(gc::RefSlot));
    static constexpr uint32_t kRevEnumStack = 2u * static_cast<uint32_t>(sizeof(gc::RefSlot));
    static constexpr uint32_t kRevEnumCurrent = 3u * static_cast<uint32_t>(sizeof(gc::RefSlot));
    static constexpr uint32_t kRevState = 4u * static_cast<uint32_t>(sizeof(gc::RefSlot));
    static constexpr uint32_t kRevThreadId = kRevState + 4u;
    static constexpr uint32_t kRevCurrent = kRevState + 8u;
    static constexpr uint32_t kRevEnumVersion = kRevState + 12u;
    static constexpr uint32_t kRevEnumReverse = kRevState + 16u;
    static constexpr uint32_t kRevSize = kRevState + 24u;

    // Stack<Node> / Stack<(Node, Node)>: [0]=_array(Ref), [RefSlot]=_size(i32), [RefSlot+4]=_version(i32)
    static constexpr uint32_t kStackArray = 0u;
    static constexpr uint32_t kStackSizeField = static_cast<uint32_t>(sizeof(gc::RefSlot));
    static constexpr uint32_t kStackVersion = kStackSizeField + 4u;
    static constexpr uint32_t kStackObjSize = kStackSizeField + 8u;

    // Node[] / (Node, Node)[]: [0]=length(u32), [kArrHeader + slot*RefSlot]=Ref
    static constexpr uint32_t kArrHeader = static_cast<uint32_t>(sizeof(gc::RefSlot));

    static uint32_t allocate_set(Storage& s, uint8_t elem) {
        const uint32_t tag = elem == 14u ? sorted_set_string_tag : sorted_set_int_tag;
        s.charge(384);
        return s.publish(s.heap_.allocate(kSetSize, {kSetRoot}), tag);
    }

    static uint32_t allocate_subset(Storage& s, uint8_t elem) {
        const uint32_t tag = elem == 14u ? sorted_subset_string_tag : sorted_subset_int_tag;
        s.charge(384);
        return s.publish(s.heap_.allocate(kSubSize, {kSetRoot, kSubUnderlying}), tag);
    }

    static uint32_t allocate_node(Storage& s, uint8_t elem) {
        const uint32_t tag = elem == 14u ? sorted_node_string_tag : sorted_node_int_tag;
        s.charge(128);
        return s.publish(s.heap_.allocate(kNodeSize, {kNodeLeft, kNodeRight}), tag);
    }

    // Boxed SortedSet<T>+Enumerator:
    //   [0]=_tree(Ref), [RefSlot]=_stack(Ref), [2*RefSlot]=_current(Ref),
    //   [3*RefSlot]=_version(i32), [3*RefSlot+4]=_reverse(u32)
    static constexpr uint32_t kBoxEnumTree = 0u;
    static constexpr uint32_t kBoxEnumStack = static_cast<uint32_t>(sizeof(gc::RefSlot));
    static constexpr uint32_t kBoxEnumCurrent = 2u * static_cast<uint32_t>(sizeof(gc::RefSlot));
    static constexpr uint32_t kBoxEnumVersion = 3u * static_cast<uint32_t>(sizeof(gc::RefSlot));
    static constexpr uint32_t kBoxEnumReverse = kBoxEnumVersion + 4u;
    static constexpr uint32_t kBoxEnumSize = kBoxEnumVersion + 8u;

    static uint32_t allocate_boxed_enum(Storage& s, uint8_t elem) {
        const uint32_t tag = elem == 14u ? sorted_boxed_enum_string_tag : sorted_boxed_enum_int_tag;
        s.charge(192);
        return s.publish(s.heap_.allocate(kBoxEnumSize, {kBoxEnumTree, kBoxEnumStack, kBoxEnumCurrent}), tag);
    }

    static uint32_t allocate_reverse(Storage& s, uint8_t elem) {
        const uint32_t tag = elem == 14u ? sorted_rev_string_tag : sorted_rev_int_tag;
        s.charge(256);
        return s.publish(s.heap_.allocate(kRevSize, {kRevThis, kRevEnumTree, kRevEnumStack, kRevEnumCurrent}), tag);
    }

    static uint32_t allocate_node_stack(Storage& s, bool pair = false) {
        s.charge(128);
        return s.publish(s.heap_.allocate(kStackObjSize, {kStackArray}),
                         pair ? sorted_pair_stack_tag : sorted_node_stack_tag);
    }

    static uint32_t allocate_node_array(Storage& s, int32_t len, bool pair = false) {
        if (len < 0 || len > 524288) throw StorageError{7, "SortedSet node stack array limit"};
        const std::size_t slots = static_cast<std::size_t>(len) * (pair ? 2u : 1u);
        const std::size_t bytes = kArrHeader + slots * sizeof(gc::RefSlot);
        s.charge(128 + bytes);
        std::vector<uint32_t> refs;
        refs.reserve(slots);
        for (std::size_t i = 0; i < slots; ++i)
            refs.push_back(kArrHeader + static_cast<uint32_t>(i * sizeof(gc::RefSlot)));
        const auto id = s.publish(s.heap_.allocate(bytes, std::move(refs)),
                                  pair ? sorted_pair_array_tag : sorted_node_array_tag);
        write_u32(s, id, 0u, static_cast<uint32_t>(len));
        return id;
    }

    static uint32_t read_ref(const Storage& s, uint32_t obj, uint32_t off) {
        gc::Ref v = 0;
        if (!s.heap_.read_ref(obj, off, v)) throw StorageError{3, "invalid SortedSet ref read"};
        return static_cast<uint32_t>(v);
    }

    static void write_ref(Storage& s, uint32_t obj, uint32_t off, uint32_t val) {
        if (!s.heap_.write_ref(obj, off, val)) throw StorageError{3, "invalid SortedSet ref write"};
    }

    static uint32_t read_u32(const Storage& s, uint32_t obj, uint32_t off) {
        int32_t v = 0;
        if (!s.heap_.read_i32(obj, off, v)) throw StorageError{3, "invalid SortedSet scalar read"};
        return static_cast<uint32_t>(v);
    }

    static void write_u32(Storage& s, uint32_t obj, uint32_t off, uint32_t val) {
        if (!s.heap_.write_i32(obj, off, static_cast<int32_t>(val)))
            throw StorageError{3, "invalid SortedSet scalar write"};
    }

    static int32_t node_array_len(const Storage& s, uint32_t arr) {
        const auto tag = s.type(arr);
        if (tag != sorted_node_array_tag && tag != sorted_pair_array_tag)
            throw StorageError{3, "invalid Node array"};
        return static_cast<int32_t>(read_u32(s, arr, 0u));
    }

    static uint32_t node_array_get(const Storage& s, uint32_t arr, int32_t idx) {
        if (s.type(arr) != sorted_node_array_tag) throw StorageError{3, "invalid Node array"};
        const auto len = static_cast<int32_t>(read_u32(s, arr, 0u));
        if (idx < 0 || idx >= len) throw StorageError{6, "System.IndexOutOfRangeException"};
        return read_ref(s, arr, kArrHeader + static_cast<uint32_t>(idx) * static_cast<uint32_t>(sizeof(gc::RefSlot)));
    }

    static void node_array_set(Storage& s, uint32_t arr, int32_t idx, uint32_t node) {
        if (s.type(arr) != sorted_node_array_tag) throw StorageError{3, "invalid Node array"};
        const auto len = static_cast<int32_t>(read_u32(s, arr, 0u));
        if (idx < 0 || idx >= len) throw StorageError{6, "System.IndexOutOfRangeException"};
        write_ref(s, arr, kArrHeader + static_cast<uint32_t>(idx) * static_cast<uint32_t>(sizeof(gc::RefSlot)), node);
    }

    static std::pair<uint32_t, uint32_t> pair_array_get(const Storage& s, uint32_t arr, int32_t idx) {
        if (s.type(arr) != sorted_pair_array_tag) throw StorageError{3, "invalid Node pair array"};
        const auto len = static_cast<int32_t>(read_u32(s, arr, 0u));
        if (idx < 0 || idx >= len) throw StorageError{6, "System.IndexOutOfRangeException"};
        const uint32_t base = kArrHeader + static_cast<uint32_t>(idx) * 2u * static_cast<uint32_t>(sizeof(gc::RefSlot));
        return {read_ref(s, arr, base), read_ref(s, arr, base + static_cast<uint32_t>(sizeof(gc::RefSlot)))};
    }

    static void pair_array_set(Storage& s, uint32_t arr, int32_t idx, uint32_t n1, uint32_t n2) {
        if (s.type(arr) != sorted_pair_array_tag) throw StorageError{3, "invalid Node pair array"};
        const auto len = static_cast<int32_t>(read_u32(s, arr, 0u));
        if (idx < 0 || idx >= len) throw StorageError{6, "System.IndexOutOfRangeException"};
        const uint32_t base = kArrHeader + static_cast<uint32_t>(idx) * 2u * static_cast<uint32_t>(sizeof(gc::RefSlot));
        write_ref(s, arr, base, n1);
        write_ref(s, arr, base + static_cast<uint32_t>(sizeof(gc::RefSlot)), n2);
    }

    static uint32_t read_node_item_for_roots(const Storage& s, uint32_t node) {
        return read_u32(s, node, kNodeItem);
    }

    static uint32_t read_sub_min_for_roots(const Storage& s, uint32_t sub) {
        return read_u32(s, sub, kSubMin);
    }

    static uint32_t read_sub_max_for_roots(const Storage& s, uint32_t sub) {
        return read_u32(s, sub, kSubMax);
    }

    static uint32_t read_rev_current_for_roots(const Storage& s, uint32_t rev) {
        return read_u32(s, rev, kRevCurrent);
    }

    template<class Visit>
    static void visit_gc_references(const Storage& s, uint32_t id, uint32_t tag, Visit visit) {
        const auto edge = [&](uint32_t off) {
            if (const auto child = read_ref(s, id, off)) visit(child);
        };
        if (is_sorted_set_base_gc_tag(tag)) {
            edge(kSetRoot);
        } else if (is_sorted_subset_gc_tag(tag)) {
            edge(kSetRoot);
            edge(kSubUnderlying);
        } else if (is_sorted_node_gc_tag(tag)) {
            edge(kNodeLeft);
            edge(kNodeRight);
        } else if (is_sorted_rev_gc_tag(tag)) {
            edge(kRevThis);
            edge(kRevEnumTree);
            edge(kRevEnumStack);
            edge(kRevEnumCurrent);
        } else if (is_sorted_boxed_enum_gc_tag(tag)) {
            edge(kBoxEnumTree);
            edge(kBoxEnumStack);
            edge(kBoxEnumCurrent);
        } else if (tag == sorted_node_stack_tag || tag == sorted_pair_stack_tag) {
            edge(kStackArray);
        } else if (tag == sorted_node_array_tag || tag == sorted_pair_array_tag) {
            const auto len = static_cast<uint32_t>(node_array_len(s, id));
            const uint32_t slots = len * (tag == sorted_pair_array_tag ? 2u : 1u);
            for (uint32_t i = 0; i < slots; ++i) {
                edge(kArrHeader + i * static_cast<uint32_t>(sizeof(gc::RefSlot)));
            }
        }
    }
};

struct LinkedSortedSetSite {
    uint8_t element = 0;          // 8 = Int32, 14 = String
    uint16_t entry = 0;           // LinkedSortedSet::Body index
    bool construct = false;       // true for newobj SortedSet<T>::.ctor(...)
    bool constrained_dispose = false;
    bool rev_interface = false;   // true for IEnumerable<string>::GetEnumerator / IEnumerator<string>::get_Current
    uint32_t call_token = 0;
    Call call;
};

struct LinkedSortedSetGraph;

class LinkedSortedSet {
public:
    enum Body : uint16_t {
        // --- System.Collections.dll: SortedSet<T> (56) ---
        SetCtorDefault = 0,
        SetCtorComparer,
        SetCtorEnumerable,
        SetCtorEnumerableComparer,
        SetAddAllElements,
        SetRemoveAllElements,
        SetContainsAllElements,
        SetInOrderTreeWalk,
        SetBreadthFirstTreeWalk,
        SetGetCount,
        SetGetComparer,
        SetVersionCheck,
        SetTotalCount,
        SetIsWithinRange,
        SetAdd,
        SetAddIfNotPresent,
        SetRemove,
        SetDoRemove,
        SetClear,
        SetContains,
        SetCopyTo1,
        SetCopyTo2,
        SetCopyTo3,
        SetGetEnumerator,
        SetInterfaceGetEnumerator,
        SetInsertionBalance,
        SetReplaceChildOrRoot,
        SetReplaceNode,
        SetFindNode,
        SetInternalIndexOf,
        SetFindRange,
        SetHasEqualComparer,
        SetUnionWith,
        SetConstructRootFromSortedArray,
        SetIntersectWith,
        SetIntersectWithEnumerable,
        SetExceptWith,
        SetSymmetricExceptWith,
        SetSymmetricExceptWithSameSet,
        SetSymmetricExceptWithSameArr,
        SetIsSubsetOf,
        SetIsSubsetOfSame,
        SetIsProperSubsetOf,
        SetIsSupersetOf,
        SetIsProperSupersetOf,
        SetSetEquals,
        SetOverlaps,
        SetCheckUniqueAndUnfound,
        SetGetMin,
        SetGetMinInternal,
        SetGetMax,
        SetGetMaxInternal,
        SetReverse,
        SetGetViewBetween,
        SetTryGetValue,
        SetLog2,
        // --- System.Collections.dll: SortedSet<T>+Node (29) ---
        NodeCtor,
        NodeIsNonNullRed,
        NodeIsNullOrBlack,
        NodeGetItem,
        NodeSetItem,
        NodeGetLeft,
        NodeSetLeft,
        NodeGetRight,
        NodeSetRight,
        NodeGetColor,
        NodeSetColor,
        NodeGetIsBlack,
        NodeGetIsRed,
        NodeGetIs2Node,
        NodeGetIs4Node,
        NodeColorBlack,
        NodeColorRed,
        NodeDeepClone,
        NodeGetRotation,
        NodeGetSibling,
        NodeShallowClone,
        NodeSplit4Node,
        NodeRotate,
        NodeRotateLeft,
        NodeRotateLeftRight,
        NodeRotateRight,
        NodeRotateRightLeft,
        NodeMerge2Nodes,
        NodeReplaceChild,
        // --- System.Collections.dll: SortedSet<T>+Enumerator (7) ---
        EnumCtor1,
        EnumCtor2,
        EnumInitialize,
        EnumMoveNext,
        EnumDispose,
        EnumGetCurrent,
        EnumReset,
        // --- System.Collections.dll: SortedSet<T>+TreeSubSet (17) ---
        SubCtor,
        SubAddIfNotPresent,
        SubContains,
        SubDoRemove,
        SubClear,
        SubIsWithinRange,
        SubGetMinInternal,
        SubGetMaxInternal,
        SubInOrderTreeWalk,
        SubBreadthFirstTreeWalk,
        SubFindNode,
        SubInternalIndexOf,
        SubVersionCheck,
        SubVersionCheckImpl,
        SubTotalCount,
        SubGetViewBetween,
        SubVersionCheckPredicate,
        // --- System.Collections.dll: display classes & <Reverse>d__84 (9) ---
        DispClearCtor,
        DispClearInvoke,
        DispCopyToCtor,
        DispCopyToInvoke,
        RevCtor,
        RevDispose,
        RevMoveNext,
        RevGetCurrent,
        RevGetEnumerator,
        // --- System.Collections.dll: BitHelper, EnumerableHelpers, Stack<T>, SR (21) ---
        BitHelperCtor,
        BitHelperMarkBit,
        BitHelperIsMarked,
        BitHelperToIntArrayLength,
        EnumHelpersToArray,
        StackCtorCap,
        StackGetCount,
        StackClear,
        StackPop,
        StackTryPop,
        StackPush,
        StackPushWithResize,
        StackGrow,
        StackThrowForEmpty,
        SrUsingResourceKeys,
        SrGetResourceString,
        SrArrayPlusOffTooSmall,
        SrEnumOpCantHappen,
        SrEnumFailedVersion,
        SrLowerGreaterThanUpper,
        SrEmptyStack,
        // --- System.Private.CoreLib.dll: real BCL IL bodies (14) ---
        CoreArgNullThrowIfNull,
        CoreArgNullThrow,
        CoreArgOutOfRangeThrowIfNegative,
        CoreArgOutOfRangeThrowNegative,
        CoreIntIsNegative,
        CoreSrUsingResourceKeys,
        CoreSrFormat3,
        CoreSrMustBeNonNegative,
        CoreBitOpsLog2,
        CoreBitOpsLog2Fallback,
        CoreBitOpsGetLog2DeBruijn,
        CoreGenericComparerCompare,
        CoreGenericComparerEquals,
        CoreItemCompareTo,

        // --- Verified terminal service / runtime leaves ---
        FirstService,
        SvcObjectCtor = FirstService,
        SvcObjectGetType,
        SvcTypeOpEquality,
        SvcComparerDefault,
        SvcStringCompare,
        SvcStringFormat3,
        SvcStringJoin,
        SvcInlineArrayElemRef,
        SvcInlineArrayAsRoSpan,
        SvcCoreSrGetResourceString,
        SvcResourceManagerGet,
        SvcResourceManagerGetString,
        SvcArgNullCtor,
        SvcArgOutOfRangeCtorParam,
        SvcArgOutOfRangeCtorActual,
        SvcArgExceptionCtorMsg,
        SvcArgExceptionCtorMsgParam,
        SvcInvalidOpCtorMsg,
        SvcRuntimeHelpersIsRef,
        SvcArrayEmpty,
        SvcArrayResize,
        SvcArrayClear,
        SvcArrayGetMaxLength,
        SvcArraySort,
        SvcLzcntIsSupported,
        SvcLzcntLeadingZeroCount,
        SvcX86BaseIsSupported,
        SvcX86BaseBitScanReverse,
        SvcRoSpanByteCtor,
        SvcRoSpanByteGetItem,
        SvcSpanIntCtor,
        SvcSpanIntFromArray,
        SvcSpanIntSlice,
        SvcSpanIntClear,
        SvcSpanIntGetLength,
        SvcSpanIntGetItem,
        SvcSpanIntToRoSpan,
        SvcRoSpanIntGetLength,
        SvcRoSpanIntGetItem,
        SvcEnvCurrentThreadId,
        SvcValueTupleCtor,
        SvcDelegateCtor,
        SvcDelegateInvoke,
        SvcListCtor0,
        SvcListCtorCap,
        SvcListAdd,
        SvcListGetCount,
        SvcListGetItem,
        SvcListRemoveAt,
        SvcListGetEnum,
        SvcListEnumMoveNext,
        SvcListEnumCurrent,
        SvcListEnumDispose,
        SvcQueueCtor0,
        SvcQueueEnqueue,
        SvcQueueDequeue,
        SvcQueueGetCount,
        SvcEnumerableGetEnum,
        SvcEnumeratorMoveNext,
        SvcEnumeratorCurrent,
        SvcDisposableDispose,
        SvcCollectionGetCount,
        SvcCollectionCopyTo,
        SvcNonGenCollectionGetCount,
        Size
    };

    enum FieldSlot : uint8_t {
        NoField = 0,
        SetRoot,
        SetComparer,
        SetCount,
        SetVersion,
        SubUnderlying,
        SubMin,
        SubMax,
        SubCountVersion,
        SubLBoundActive,
        SubUBoundActive,
        NodeItem,
        NodeLeft,
        NodeRight,
        NodeColor,
        EnumTree,
        EnumVersion,
        EnumStack,
        EnumCurrent,
        EnumReverse,
        ElemUniqueCount,
        ElemUnfoundCount,
        DispClearToRemove,
        DispCopyIndex,
        DispCopyCount,
        DispCopyArray,
        RevState,
        RevCurrent,
        RevThreadId,
        RevThis,
        RevEnum,
        BitHelperSpan,
        StackArray,
        StackSize,
        StackVersion,
        TupleItem1,
        TupleItem2,
        SrUsingKeys,
        CoreSrUsingKeys,
        Log2DeBruijnRva,
    };

    enum TypeSlot : uint8_t {
        NoType = 0,
        TypeItem,
        TypeInt32,
        TypeSortedSet,
        TypeTreeSubSet,
        TypeEnumerator,
        TypeListEnumerator,
        TypeICollectionGeneric,
        TypeICollectionNonGen,
        TypeIComparableGeneric,
        TypeINumberBaseGeneric,
        TypeInlineArray3,
        TypeNodePair,
    };

    struct CompiledBody {
        Function fn;
        const metadata::Image* image = nullptr;
        const metadata::Method* service_method = nullptr;
        uint16_t local_count = 0;
        uint16_t arg_count = 0;
        uint16_t max_stack = 0;
        bool has_return = false;
        std::vector<uint16_t> calls;
        std::vector<FieldSlot> fields;
        std::vector<TypeSlot> types;
        std::map<uint32_t, std::u16string> strings;
    };

    using Graph = LinkedSortedSetGraph;
    using Site = LinkedSortedSetSite;
};

struct LinkedSortedSetGraph {
    uint8_t element = 0;
    const metadata::Image* collections_image = nullptr;
    const metadata::Image* corelib_image = nullptr;
    const Module* collections_module = nullptr;
    const Module* corelib_module = nullptr;
    uint32_t collections_fx_sr_type = 0;
    std::array<uint8_t, 32> log2_debruijn{};
    std::array<LinkedSortedSet::CompiledBody, LinkedSortedSet::Size> bodies;
};

}  // namespace novaclr::vm::typed

#endif
