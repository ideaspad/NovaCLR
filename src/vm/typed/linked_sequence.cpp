#include "vm/typed/linked_sequence.h"

#include "metadata/linked_generic.h"
#include "metadata/generic_constraints.h"
#include "metadata/user_string.h"
#include "vm/typed/array_statics.h"
#include "vm/typed/linked_conversion.h"
#include "vm/typed/linked_list_item.h"
#include "vm/typed/linked_list_capacity.h"
#include "vm/typed/linked_time_comparer.h"
#include "vm/typed/runtime_helper.h"
#include "vm/typed/linked_list_span.h"
#include "vm/typed/linked_span.h"
#include "vm/typed/linked_method_spec.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/list_interface.h"
#include "vm/typed/list_value.h"
#include "vm/typed/local_method_spec.h"
#include "vm/typed/numbers.h"
#include "vm/typed/static_interface_target.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <exception>
#include <utility>
#ifdef NOVACLR_NUMERICS_AVX2
#include <immintrin.h>
#endif

namespace novaclr::vm::typed {
namespace {

using E = metadata::ElementType;
using metadata::ParseError;
using metadata::TypeNode;

// This profile admits the inspected implementation images, never a reference
// assembly or an arbitrary same-name replacement. Method numbers and offsets
// still come from the bound metadata of those images.
bool version(const Image& image, std::string_view hash) {
    if (hash.size() != 2 * image.sha256.size()) return false;
    constexpr char digits[] = "0123456789abcdef";
    size_t p = 0;
    for (const auto b : image.sha256)
        if (hash[p++] != digits[b >> 4] || hash[p++] != digits[b & 15]) return false;
    return true;
}

enum class Operation {
    None, Local, Scalar, NumericLeaf, Conversion, Truncate, TrySpan, Unreachable,
    FromHandle, TypeEqual, GetEnumerator, Current, MoveNext, Dispose, Invoke,
    Length, Item, SpanCast, Reference, Offset, Supported, Accelerated, Count,
    VectorZero, Broadcast, Load, Add, Xor, And, Or, Different, Lane,
    NewOverflow, NewArgumentNull, OptionalBody, Presence, Payload, InitNullable,
    ProjectedCall, NewIterator, NewSmallIterator, Clone, ThreadId, LookupSwitch,
    IteratorState, IteratorThread, IteratorCurrent, IteratorSource, IteratorSelector, IteratorPredicate, IteratorCursor,
    ArraySource, IteratorInput, ListInterface, ConcreteList, EmptyArray, SizeSwitch,
    IteratorOverride, NewClosure, CaptureFirst, CaptureSecond, BindClosure, FunctionTarget,
    BoxList, ListCall, ListConstruct, ListCursor, ListItems, ListSize, ListVersion,
    CursorSource, CursorVersion, CursorIndex, CursorCurrent, Resource, NewInvalidOperation,
    ResourceKeys, ResourceManager, NewManager, GetString, InitElement,
    IndexGetter, IndexField, ArrayBounds, NewRangeError, CollectionCount, CollectionItem,
    QueueNew, QueueCall, QueueMemory, QueueCopy, QueueLayout,
    EndpointIterator, EndpointDispatch, EndpointOverride, FilterSpan, SpanRead, SpanLength, SpanReference, SpanOffset,
    SpanConvert, SpanConstruct, SpanData, SpanInit,
    ExcludedIterator, IndexedInput, IndexDispatch, IndexedCall, ListIndex, ArrayAccess, AsArray, FirstField, LimitField,
    ContainsCollection, ContainsIterator, ContainsCollectionDispatch, ContainsIteratorDispatch,
    ContainsOverride, ContainsCollectionUser, ArraySearch, ListContains, SpanIndexOf,
    SpanSlice, SpanSliceCtor, ValueTypeQuery, ValueTypeField, DefaultComparer, ComparerEquals,
    TruncateU32, ListEnumeratorDispose, MathMin, IsBitwise, SpanHelpersIndex,
    SliceIterator, SliceList, SliceDispatch, SliceOverride, NewSkipTakeList, NewSkipTakeEnum,
    NewRange, NewRepeat, SkipTakeMin, SkipTakeMax, SkipTakeHelper
};

const Method& projection_method(const Module& module, uint32_t owner, std::string_view name);
bool projection_signature(const TypeNode& slot, const TypeNode& actual, uint32_t parameter);

struct Body;
struct Edge {
    Operation op = Operation::None;
    const Method* method = nullptr;
    const Body* local = nullptr;
    const ir::Program* scalar = nullptr;
    const Function* leaf = nullptr;
    uint32_t tag = 0;
    std::u16string literal;
};

struct Body {
    Function fn;
    LinkedArguments arguments;
    std::vector<Edge> edges;
    bool complete = false;
    bool count_input = false;
    bool any_input = false;
    bool count_output = false;
    bool element_output = false;
    bool found_output = false;
    bool resource_catch = false;
};

struct IteratorBodies {
    const Body* open = nullptr;
    const Body* current = nullptr;
    const Body* dispose = nullptr;
    const Body* move = nullptr;
    const Body* clone = nullptr;
    const Body* fused_move = nullptr;
    const Body* fused_clone = nullptr;
    const Body* small_move = nullptr;
    const Body* small_clone = nullptr;
    const Body* nested_move = nullptr;
    const Body* nested_clone = nullptr;
    const Body* nested_dispose = nullptr;
    const Body* list_move = nullptr;
    const Body* list_clone = nullptr;
    const Body* list_fused_move = nullptr;
    const Body* list_fused_clone = nullptr;
    std::map<uint32_t, Edge> overrides;
};

// Only this wrapper's matching helper can borrow its Boolean result local.
std::string_view lookup_helper(std::string_view wrapper) {
    if (wrapper == "First" || wrapper == "FirstOrDefault") return "TryGetFirst";
    if (wrapper == "Single" || wrapper == "SingleOrDefault") return "TryGetSingle";
    if (wrapper == "Last" || wrapper == "LastOrDefault") return "TryGetLast";
    return {};
}

// Only the matching overload may forward the wrapper's Boolean byref.
std::string_view non_iterator_lookup(std::string_view helper) {
    if (helper == "TryGetFirst") return "TryGetFirstNonIterator";
    if (helper == "TryGetLast") return "TryGetLastNonIterator";
    return {};
}

Operation service(const Method& target) {
    // The signature, assembly scope, generic arity and calling convention
    // were resolved before reaching this table. These are VM boundaries.
    const auto& owner = target.type;
    const auto& name = target.name;
    using Op = Operation;
    if (owner == "System.Type") {
        if (name == "GetTypeFromHandle") return Op::FromHandle;
        if (name == "op_Equality") return Op::TypeEqual;
    }
    if (owner == "System.Collections.Generic.IEnumerable`1" && name == "GetEnumerator") return Op::GetEnumerator;
    if (owner == "System.Collections.Generic.IEnumerator`1" && name == "get_Current") return Op::Current;
    if (owner == "System.Collections.IEnumerator" && name == "MoveNext") return Op::MoveNext;
    if (owner == "System.IDisposable" && name == "Dispose") return Op::Dispose;
    if (owner == "System.Func`2" && name == "Invoke") return Op::Invoke;
    if (owner == "System.ReadOnlySpan`1") {
        if (name == "get_Length") return Op::Length;
        if (name == "get_Item") return Op::Item;
    }
    if (owner == "System.Runtime.CompilerServices.Unsafe") {
        if (name == "BitCast") return Op::SpanCast;
        if (name == "Add") return Op::Offset;
    }
    if (owner == "System.Runtime.InteropServices.MemoryMarshal" && name == "GetReference") return Op::Reference;
    if (owner == "System.Numerics.Vector") {
        if (name == "get_IsHardwareAccelerated") return Op::Accelerated;
        if (name == "LoadUnsafe") return Op::Load;
    }
    if (owner == "System.Numerics.Vector`1") {
        if (name == "get_IsSupported") return Op::Supported;
        if (name == "get_Count") return Op::Count;
        if (name == "get_Zero") return Op::VectorZero;
        if (name == ".ctor") return Op::Broadcast;
        if (name == "op_Addition") return Op::Add;
        if (name == "op_ExclusiveOr") return Op::Xor;
        if (name == "op_BitwiseAnd") return Op::And;
        if (name == "op_BitwiseOr") return Op::Or;
        if (name == "op_Inequality") return Op::Different;
        if (name == "get_Item") return Op::Lane;
    }
    if (owner == "System.OverflowException" && name == ".ctor") return Op::NewOverflow;
    if (owner == "System.ArgumentNullException" && name == ".ctor") return Op::NewArgumentNull;
    throw ParseError{5, target.signature_offset, "unsupported sequence service"};
}

}  // namespace

// Share the immutable program with the caller's plan. The execution owns the
// actual array and delegate roots. Keep cursor state across enumerations, but
// never retain borrowed references into callback frames.
struct SequenceProjection {
    std::shared_ptr<const LinkedSequence::Graph> program;
    std::shared_ptr<SequenceProjection> upstream;
    const ManagedCalls* registry = nullptr;
    uint32_t length = 0;
    bool empty = false;
    struct Closure {
        uint64_t first = 0;
        uint64_t second = 0;
        bool predicate = false;
        const Body* target = nullptr;
        std::shared_ptr<const LinkedSequence::Graph> program;
    };
    // Handles refer to positions in the rooted query or to immutable, managed
    // display-class values. No activation or invocation adapter escapes.
    static constexpr uint64_t combined = uint64_t{1} << 32;
    std::vector<Closure> closures;
    std::vector<bool> predicates;
    uint32_t list_id = 0;
    bool user_source = false;
    bool user_list = false;
    bool passthrough = false;
    bool partition_returned = false;
    SequencePartition created_partition{};
    using Enumerator = LinkedListCursor::Fields;
    struct Fields {
        bool small = false;
        bool source = false;
        uint32_t owner = 0;
        uint64_t predicate = 0;
        uint64_t selector = 0;
        bool nested = false;
        bool list = false;
        Enumerator enumerator;
        uint32_t cursor = 0;
        uint32_t thread = 0;
        uint32_t state = 0;
        OptionalInteger current;
        int32_t min_index = 0;
        int32_t max_index = 0;
        bool skip_take_list = false;
        bool skip_take_enum = false;
        bool fused_upstream = false;
    } initial;

    bool matches_callbacks(const SequenceInput& input, bool numeric = false) const {
        const auto external = input.listeners.size();
        if (!external) {
            // Direct callers can supply a single delegate of each kind.
            bool filter = false, map = false;
            for (bool predicate : predicates) {
                auto& used = predicate ? filter : map;
                if (used || (predicate ? !input.predicate : !input.optional_selector)) return false;
                used = true;
            }
            return true;
        }
        // Only the final wide or nullable mapping lives outside IntQueries.
        if (external + size_t(numeric) != predicates.size() ||
            (numeric && (predicates.back() || !input.optional_selector))) return false;
        for (size_t i = 0; i < external; ++i) {
            const auto& listener = input.listeners[i];
            if (!listener.invoke || listener.predicate != predicates[i]) return false;
        }
        return true;
    }

    bool matches_source(const SequenceInput& input) const {
        if (user_source)
            return !list_id && !input.list.identity &&
                   (user_list ? (input.collection_count && input.collection_item)
                              : static_cast<bool>(input.enumerate));
        if (input.list.identity != list_id) return false;
        if (list_id) return input.list.count && input.list.version && input.list.item;
        return input.array_item && length == input.array_length;
    }
};

struct LinkedSequence::Graph {
    const Module& linq;
    const Module& core;
    const metadata::AssemblyCatalog& catalog;
    metadata::MethodSignatureReader source;
    metadata::MethodSignatureReader target;
    metadata::UserStringHeap strings;
    std::deque<Body> nodes;
    // Projection dependencies include a bounded CoreLib subgraph shared by
    // all source shapes. Keep the LINQ budget independent of its bodies.
    std::deque<Body> projection_core;
    std::deque<Body> projection_combinators;
    std::map<uint32_t, ir::Program> scalars;
    std::map<uint32_t, Function> scalar_origins;
    std::unique_ptr<LinkedConversion> conversion;
    std::unique_ptr<LinkedScalarConversion> accumulator;
    std::unique_ptr<LinkedScalarConversion> quotient_operand;
    std::unique_ptr<LinkedIntegerConversion> truncation;
    std::unique_ptr<LinkedTrySpan> span;
    size_t cost = 0;
    E element_type = E::I4;
    bool selector = false;
    bool nullable = false;
    bool projects = false;
    bool predicate = false;
    // A predicate can count Int32 elements into an Int64 accumulator.
    // Its input, projection and enumerator remain closed over Int32.
    bool long_count = false;
    bool extremum = false;
    bool average = false;
    bool resource_statics = false;
    bool size_switch = false;
    std::unique_ptr<LinkedListSpan> filter_span;
    const Method* endpoint_slot = nullptr;
    const Body* span_endpoint = nullptr;
    bool value_lookup = false;
    bool count_lookup = false;
    bool contains_lookup = false;
    bool skip_op = false;
    bool take_op = false;
    Kind index_kind = Kind::Void;
    struct ContainsPlan;
    struct SlicePlan;
    std::unique_ptr<ContainsPlan> contains_plan;
    std::unique_ptr<SlicePlan> slice_plan;
    bool is_slice() const noexcept { return skip_op || take_op; }
    struct IndexSlots {
        const Method* declaration = nullptr;
        Edge array;
        Edge range;
        Edge repeat;
        Edge list;
    };
    struct IndexAccess {
        IndexSlots count;
        IndexSlots item;
        uint32_t list_rid = 0;
        std::unique_ptr<LinkedListItem> reader;
    };
    std::unique_ptr<IndexAccess> indexes;
    struct TailQueue {
        uint32_t owner = 0;
        std::deque<Body> methods;
        ListCapacityBoundary move;
        const Method* copy = nullptr;
    };
    std::unique_ptr<TailQueue> tail;
    IteratorBodies iterator;
    struct ListSlots {
        const Method* caller = nullptr;
        const Body* open = nullptr;
        const Body* move = nullptr;
        const Body* current = nullptr;
        const Body* dispose = nullptr;
    } direct;

    bool verified_core() const {
        return version(core.image, "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28") &&
               linked_core_module(core);
    }

    // No System.Linq dependency is needed to execute a concrete value
    // enumerator. The only defining image in this graph is CoreLib.
    bool value_cursor = false;
    Graph(const Module& library, uint32_t owner, const metadata::AssemblyCatalog& registry);
    void bind_list_slots(uint32_t owner);
    const Body& cursor_body(uint32_t operation) const;

    Graph(const Module& assembly, const Method& method, const Module& library,
          const metadata::AssemblyCatalog& registry, ProjectionElement projected)
        : linq(assembly), core(library), catalog(registry), source(linq.pe, linq.tables),
          target(core.pe, core.tables), strings(linq.pe) {
        if (!version(linq.image, "1c6886fb239a6af59da0dc1561d9f010e2e983a1e826d6e8f8a61f7ea42a3af1") ||
            !verified_core())
            throw ParseError{5, 0, "unverified sequence implementation package"};
        const auto root = source.read(method.token);
        const auto& slots = root.signature.children;
        const auto generic = [&](const TypeNode& type, std::string_view name, size_t count, E kind) {
            return type.kind == E::GenericInst && type.children.size() == count + 1 &&
                   type.children.front().kind == kind && named(type.children.front().type_token, name);
        };
        const auto number = [&](const TypeNode& type) {
            if (generic(type, "System.Nullable`1", 1, E::ValueType)) return type.children[1].kind;
            return type.kind;
        };
        if (slots.size() < 2 || !generic(slots[1], "System.Collections.Generic.IEnumerable`1", 1, E::Class))
            throw ParseError{5, method.signature_offset, "unsupported sequence input"};
        const auto variable = [](const TypeNode& node, uint32_t index) {
            return node.kind == E::MethodVar && node.variable == index;
        };
        if (method.name == "Contains" && slots.size() == 3) {
            if (root.generic_arity != 1 || root.signature.calling_convention != 0x10 ||
                slots[0].kind != E::Boolean || !variable(slots[1].children[1], 0) || !variable(slots[2], 0))
                throw ParseError{5, method.signature_offset, "invalid sequence Contains signature"};
            bind_contains(method);
            return;
        }
        if ((method.name == "Skip" || method.name == "Take") && slots.size() == 3 && slots[2].kind == E::I4) {
            if (root.generic_arity != 1 || root.signature.calling_convention != 0x10 ||
                !generic(slots[0], "System.Collections.Generic.IEnumerable`1", 1, E::Class) ||
                !variable(slots[0].children[1], 0) || !variable(slots[1].children[1], 0))
                throw ParseError{5, method.signature_offset, "invalid sequence Skip/Take signature"};
            bind_slice(method, method.name == "Skip");
            return;
        }
        if (((method.name == "Count" || method.name == "Any") && slots.size() == 2) ||
            method.name == "TryGetNonEnumeratedCount") {
            const bool probe = method.name == "TryGetNonEnumeratedCount";
            if (root.generic_arity != 1 || root.signature.calling_convention != 0x10 ||
                !variable(slots[1].children[1], 0) || slots[0].kind != (method.name == "Count" ? E::I4 : E::Boolean) ||
                (probe && (slots.size() != 3 || slots[2].kind != E::ByRef || slots[2].children.size() != 1 ||
                           slots[2].children[0].kind != E::I4)))
                throw ParseError{5, method.signature_offset, "invalid collection count signature"};
            count_lookup = true;
            build(method, {{}, {tag()}}, 1);
            if (!indexes || !indexes->count.declaration || indexes->item.declaration ||
                (method.name == "Any" && !size_switch))
                throw ParseError{5, method.signature_offset, "missing collection count slot"};
            return;
        }
        if (method.name == "ElementAt" || method.name == "ElementAtOrDefault") {
            if (root.generic_arity != 1 || root.signature.calling_convention != 0x10 || slots.size() != 3 ||
                !variable(slots[0], 0) || !variable(slots[1].children[1], 0) ||
                (slots[2].kind != E::I4 && (slots[2].kind != E::ValueType ||
                                             !named(slots[2].type_token, "System.Index"))))
                throw ParseError{5, method.signature_offset, "invalid sequence index"};
            index_kind = slots[2].kind == E::I4 ? Kind::I32 : Kind::IndexValue;
            build(method, {{}, {tag()}}, 1);
            if (!indexes || !indexes->reader || (index_kind == Kind::IndexValue && (!tail || !tail->copy)) ||
                ((index_kind == Kind::IndexValue || method.name == "ElementAtOrDefault") &&
                 !indexes->count.declaration))
                throw ParseError{5, method.signature_offset, "incomplete element access"};
            return;
        }
        long_count = method.name == "LongCount";
        if (long_count && slots.size() == 2) {
            if (root.generic_arity != 1 || root.signature.calling_convention != 0x10 ||
                !variable(slots[1].children[1], 0) || slots[0].kind != E::I8)
                throw ParseError{5, method.signature_offset, "invalid LongCount signature"};
            build(method, {{}, {tag()}}, 1);
            bind_list_source(nodes.front(), 2);
            return;
        }
        const auto helper = lookup_helper(method.name);
        const bool lookup = !helper.empty();
        if (lookup && (slots.size() == 2 || (slots.size() == 3 && variable(slots[2], 0)))) {
            if (root.generic_arity != 1 || root.signature.calling_convention != 0x10 ||
                !variable(slots[0], 0) || !variable(slots[1].children[1], 0) ||
                (slots.size() == 3 && method.name != "FirstOrDefault" &&
                 method.name != "LastOrDefault" && method.name != "SingleOrDefault"))
                throw ParseError{5, method.signature_offset, "invalid sequence value lookup"};
            value_lookup = true;
            build(method, {{}, {tag()}}, 1);
            if (!indexes) throw ParseError{5, method.signature_offset, "missing lookup interfaces"};
            return;
        }
        const bool terminal = lookup || long_count || method.name == "Any" || method.name == "All" ||
                              method.name == "Count";
        if (method.name == "Where" || terminal || projected.scalar != E::Void) {
            predicate = method.name == "Where" || terminal;
            const auto arity = predicate ? 1u : 2u;
            const bool fallback = (method.name == "FirstOrDefault" || method.name == "SingleOrDefault" ||
                                   method.name == "LastOrDefault") && slots.size() == 4 && variable(slots[3], 0);
            if (root.generic_arity != arity || root.signature.calling_convention != 0x10 ||
                (slots.size() != 3 && !fallback) ||
                !variable(slots[1].children[1], 0) || !generic(slots[2], "System.Func`2", 2, E::Class) ||
                !variable(slots[2].children[1], 0))
                throw ParseError{5, method.signature_offset, "invalid sequence callback"};
            const auto& result = slots[2].children[2];
            if (predicate) {
                if (projected.scalar != E::Void || projected.nullable || result.kind != E::Boolean)
                    throw ParseError{5, method.signature_offset, "invalid sequence predicate"};
            } else if (method.name != "Select" || !variable(result, 1) ||
                       (projected.scalar != E::I4 && projected.scalar != E::I8)) {
                throw ParseError{5, method.signature_offset, "invalid projection result"};
            }
            selector = true;
            if (terminal) {
                const auto expected = long_count ? E::I8 : method.name == "Count" ? E::I4 : E::Boolean;
                if (lookup ? !variable(slots[0], 0) : slots[0].kind != expected)
                    throw ParseError{5, method.signature_offset, "invalid predicate terminal"};
                build(method, {{}, {static_cast<uint8_t>(E::I4)}}, 1);
                if (long_count) bind_list_source(nodes.front(), 2);
                return;
            }
            if (!generic(slots[0], "System.Collections.Generic.IEnumerable`1", 1, E::Class) ||
                !variable(slots[0].children[1], arity - 1))
                throw ParseError{5, method.signature_offset, "invalid projection signature"};
            projects = true;
            nullable = projected.nullable;
            element_type = predicate ? E::I4 : projected.scalar;
            build_projection(linq, method, 1);
            bind_iterator();
            return;
        }
        if (method.name == "Average") {
            if (root.generic_arity != 1 || root.signature.calling_convention != 0x10 || slots.size() != 3 ||
                number(slots[0]) != E::R8 || !variable(slots[1].children[1], 0) ||
                !generic(slots[2], "System.Func`2", 2, E::Class) || !variable(slots[2].children[1], 0))
                throw ParseError{5, method.signature_offset, "invalid integer average selector"};
            const auto& projected_type = slots[2].children[2];
            nullable = slots[0].kind == E::GenericInst;
            element_type = number(projected_type);
            if (nullable != (projected_type.kind == E::GenericInst) ||
                (element_type != E::I4 && element_type != E::I8))
                throw ParseError{5, method.signature_offset, "invalid average selector result"};
            average = selector = true;
            build(method, {{}, {static_cast<uint8_t>(E::I4)}}, 1);
            return;
        }
        extremum = method.name == "Min" || method.name == "Max";
        element_type = number(slots[0]);
        nullable = slots[0].kind == E::GenericInst;
        if (element_type != E::I4 && element_type != E::I8 &&
            (!extremum || nullable || floating_selector() == Kind::Void))
            throw ParseError{5, method.signature_offset, "unsupported sequence result"};
        const auto& item = slots[1].children[1];
        if (root.generic_arity == 1 && root.signature.calling_convention == 0x10 && slots.size() == 3 &&
            item.kind == E::MethodVar && !item.variable && generic(slots[2], "System.Func`2", 2, E::Class) &&
            slots[2].children[1].kind == E::MethodVar && !slots[2].children[1].variable &&
            slots[2].children[2].kind == slots[0].kind && number(slots[2].children[2]) == element_type &&
            !(extremum && nullable)) {
            selector = true;
            build(method, {{}, {static_cast<uint8_t>(E::I4)}}, 1);
            return;
        }
        if (extremum || root.generic_arity || root.signature.calling_convention || slots.size() != 2 ||
            item.kind != slots[0].kind || number(item) != element_type)
            throw ParseError{5, method.signature_offset, "unsupported sequence signature"};
        build(method, {}, 1);
    }

    bool wide() const noexcept { return element_type == E::I8; }
    Kind floating_selector() const noexcept {
        return element_type == E::R4 ? Kind::F32 : element_type == E::R8 ? Kind::F64 : Kind::Void;
    }
    uint8_t tag() const noexcept { return static_cast<uint8_t>(element_type); }

    bool named(uint32_t token, std::string_view expected) const {
        if (token >> 24 != 1) return false;
        const auto path = metadata::read_reference_path(linq.tables, token);
        if (path.type != expected) return false;
        const auto resolved = catalog.resolve(*catalog.find(linq.pe, linq.tables), path.assembly_ref, path.type);
        return resolved.module == catalog.find(core.pe, core.tables);
    }

    uint32_t element(const Body& body, uint32_t token) const {
        if (named(token, "System.Int32")) return 8;
        if (named(token, "System.Int64")) return 10;
        if (token >> 24 == 27) {
            const auto slot = metadata::read_type_spec(linq.pe, linq.tables, token,
                                                       source.method_scope(body.fn.method->token)).type;
            if (slot.kind == E::MethodVar && slot.variable < body.arguments.method.size())
                return body.arguments.method[slot.variable];
            if (slot.kind == E::Var && slot.variable < body.arguments.declaring.size())
                return body.arguments.declaring[slot.variable];
        }
        throw ParseError{5, body.fn.method->signature_offset, "unsupported sequence type"};
    }

    // Bind instance fields through the closed Nullable<T> receiver.
    // The published methods read or write those fields in their own IL.
    Operation optional_field(uint32_t owner, const Instruction& ins) const {
        const auto& tables = core.tables;
        const auto rid = ins.operand & 0xffffffu;
        if (ins.operand >> 24 != 10)
            throw ParseError{5, 0, "expected nullable field reference"};
        const auto parent = tables.get(10, rid, 0);
        if ((parent & 7u) != 4) throw ParseError{5, 0, "expected constructed nullable field"};
        const auto spec = metadata::read_type_spec(core.pe, tables, 0x1b000000u | (parent >> 3), {1, 0});
        const auto& args = spec.type.children;
        if (spec.type.kind != E::GenericInst || args.size() != 2 || args[0].kind != E::ValueType ||
            args[0].type_token != owner || args[1].kind != E::Var || args[1].variable)
            throw ParseError{5, 0, "invalid nullable field owner"};

        const auto row = owner & 0xffffffu;
        const auto end = row == tables.count(2) ? tables.count(4) + 1 : tables.get(2, row + 1, 4);
        const auto name = tables.string(tables.get(10, rid, 1));
        const auto signature = tables.blob(tables.get(10, rid, 2));
        for (auto i = tables.get(2, row, 4); i < end; ++i) {
            if (name != tables.string(tables.get(4, i, 1))) continue;
            const auto field = 0x04000000u | i;
            const auto definition = tables.blob(tables.get(4, i, 2));
            const auto& bytes = core.image.bytes;
            if (core.owners.at(field) != owner || (tables.get(4, i, 0) & 0x10u) ||
                definition.size != signature.size ||
                std::memcmp(bytes.data() + definition.offset, bytes.data() + signature.offset, definition.size))
                throw ParseError{5, signature.offset, "invalid nullable field signature"};
            const auto type = target.read_field(field).type;
            if (name == "hasValue" && type.kind == E::Boolean) return Operation::Presence;
            if (name == "value" && type.kind == E::Var && !type.variable) return Operation::Payload;
        }
        throw ParseError{5, signature.offset, "unknown nullable field"};
    }

    // A nullable Average reads Nullable<TSelector> but constructs and
    // initializes Nullable<TResult>. Retain the actual MethodSpec variable.
    E optional_type(const Body& body, uint32_t token, bool result) const {
        const auto& caller = *body.fn.method;
        if (!nullable || token >> 24 != 27)
            throw ParseError{5, caller.signature_offset, "expected constructed nullable type"};
        const auto spec = metadata::read_type_spec(linq.pe, linq.tables, token, source.method_scope(caller.token));
        const auto& parts = spec.type.children;
        const auto type = average && result ? E::R8 : element_type;
        if (spec.type.kind != E::GenericInst || parts.size() != 2 || parts[0].kind != E::ValueType ||
            !named(parts[0].type_token, "System.Nullable`1") || parts[1].kind != E::MethodVar ||
            (average && parts[1].variable != (result ? 3u : 1u)) ||
            parts[1].variable >= body.arguments.method.size() ||
            body.arguments.method[parts[1].variable] != static_cast<uint8_t>(type))
            throw ParseError{5, caller.signature_offset, "incorrect nullable closure"};
        return type;
    }

    const Body& optional_body(const Method& method, bool construct, E payload) {
        const auto owner = core.owners.at(method.token);
        const auto signature = target.read(method.token);
        const auto& slots = signature.signature.children;
        const bool getter = !construct && slots.size() == 1 &&
            ((method.name == "get_HasValue" && slots[0].kind == E::Boolean) ||
             (method.name == "GetValueOrDefault" && slots[0].kind == E::Var && !slots[0].variable));
        const bool ctor = construct && method.name == ".ctor" && slots.size() == 2 &&
                          slots[0].kind == E::Void && slots[1].kind == E::Var && !slots[1].variable;
        if (!nullable || (!getter && !ctor) || signature.generic_arity || (method.flags & 0x10u) ||
            signature.signature.calling_convention != 0x20 ||
            method.parameter_count != (construct ? 1u : 0u) || !method.rva || !method.il_size ||
            method.il_size > 64 || method.max_stack > 8 || method.local_count || method.has_sections ||
            (method.impl_flags & ~0x0348u) || target.type_arity(owner) != 1)
            throw ParseError{5, method.signature_offset, "invalid nullable access"};
        TypeNode argument;
        argument.kind = payload;
        metadata::validate_generic_constraints(core.pe, core.tables, owner, {argument});
        if (nodes.size() >= 32) throw ParseError{7, method.il_offset, "sequence body limit"};
        auto& body = nodes.emplace_back();
        auto& fn = body.fn;
        fn.method = &method;
        fn.owner = owner;
        fn.origin = &core.image;
        body.arguments.declaring.push_back(static_cast<uint8_t>(payload));
        decode(core, fn);
        if (fn.code.empty() || fn.code.back().op != 0x2a)
            throw ParseError{5, method.il_offset, "missing nullable return"};
        body.edges.resize(fn.code.size());
        // Keep the generic payload distinct from the Boolean stack value
        // even when T is Int32. The two fields cannot substitute for one another.
        enum class Part { Receiver, Presence, Payload };
        std::vector<Part> stack;
        for (size_t i = 0; i < fn.code.size(); ++i) {
            const auto& ins = fn.code[i];
            const auto require = [&](bool valid) {
                if (!valid) throw ParseError{5, method.il_offset + ins.il, "invalid nullable instruction"};
            };
            require(!ins.read_only && !ins.is_volatile && !ins.tail && !ins.alignment &&
                    !ins.implementation && !ins.constraint);
            switch (ins.op) {
            case 0x02: stack.push_back(Part::Receiver); break;
            case 0x03: require(ctor); stack.push_back(Part::Payload); break;
            case 0x17: require(ctor); stack.push_back(Part::Presence); break;
            case 0x7b: case 0x7d: {
                require((ins.op == 0x7d) == ctor);
                auto& field = body.edges[i].op;
                field = optional_field(owner, ins);
                const auto part = field == Operation::Presence ? Part::Presence : Part::Payload;
                if (ctor) {
                    require(!stack.empty() && stack.back() == part);
                    stack.pop_back();
                }
                require(!stack.empty() && stack.back() == Part::Receiver);
                stack.pop_back();
                if (!ctor) stack.push_back(part);
                break;
            }
            case 0x2a:
                require(i + 1 == fn.code.size());
                if (ctor) require(stack.empty());
                else require(stack.size() == 1 &&
                             stack.back() == (slots[0].kind == E::Boolean ? Part::Presence : Part::Payload));
                break;
            default: require(false);
            }
            require(stack.size() <= method.max_stack);
        }
        cost += method.il_size;
        body.complete = true;
        return body;
    }

    // The typed decoder also admits binary integer comparisons returning
    // Boolean. Preserve the signed operand width and the CoreLib MethodDef.
    void prepare_numeric_leaf(Function& fn, const Method& method, E operand) const {
        const auto signature = target.read(method.token);
        const auto& shape = signature.signature.children;
        const bool predicate_nan = extremum && floating_selector() != Kind::Void && method.name == "IsNaN";
        if (signature.generic_arity || signature.signature.calling_convention || !linked_static_body(method) ||
            method.parameter_count > 2 || shape.size() != method.parameter_count + 1u ||
            shape.front().kind != (extremum ? E::Boolean : operand) ||
            ((extremum || average) && method.parameter_count != (predicate_nan ? 1u : 2u)) ||
            !std::all_of(shape.begin() + 1, shape.end(), [&](const TypeNode& n) { return n.kind == operand; }) ||
            method.local_count || method.il_size > 64 || method.max_stack > 8)
            throw ParseError{5, method.signature_offset, "unexpected numeric leaf signature"};
        fn.method = &method;
        fn.origin = &core.image;
        fn.owner = core.owners.at(method.token);
        const auto width = operand == E::R4 ? Kind::F32 : operand == E::R8 ? Kind::F64 :
                           operand == E::I8 ? Kind::I64 : Kind::I32;
        fn.signature.parameters.assign(method.parameter_count, Type{width});
        fn.signature.result = Type{extremum ? Kind::I32 : width};
        decode(core, fn);
        decode_handlers(core, fn);
        if (fn.code.empty() || !fn.handlers.empty() || fn.code.back().op != 0x2a)
            throw ParseError{5, method.il_offset, "invalid numeric leaf"};
        std::vector<E> stack;
        for (const auto& ins : fn.code) {
            const auto require = [&](bool ok) {
                if (!ok) throw ParseError{5, method.il_offset + ins.il, "unsupported numeric leaf instruction"};
            };
            require(!ins.is_volatile && !ins.read_only && !ins.tail && !ins.alignment &&
                    !ins.implementation && !ins.constraint);
            switch (ins.op) {
            case 0x02: case 0x03:
                require(ins.operand < method.parameter_count);
                stack.push_back(operand);
                break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
            case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20: stack.push_back(E::I4); break;
            case 0x21: stack.push_back(E::I8); break;
            case 0x6a:
                require(!stack.empty() && stack.back() == E::I4);
                stack.back() = E::I8;
                break;
            case 0xfe01: {
                // IsNaN compares the floating argument with itself, then
                // compares that CLI Int32 predicate with an Int32 constant.
                require(predicate_nan && stack.size() >= 2);
                const auto rhs = stack.back();
                stack.pop_back();
                require((stack.back() == operand && rhs == operand) ||
                        (stack.back() == E::Boolean && rhs == E::I4));
                stack.back() = E::Boolean;
                break;
            }
            case 0x5b: case 0xd6: case 0xfe02: case 0xfe04:
                require(!predicate_nan && (ins.op == 0x5b) == (average && operand == E::R8) &&
                        extremum == (ins.op == 0xfe02 || ins.op == 0xfe04) &&
                        stack.size() >= 2 && stack.back() == operand);
                stack.pop_back();
                require(stack.back() == operand);
                if (extremum) stack.back() = E::Boolean;
                break;
            case 0x2a:
                require(&ins == &fn.code.back() && stack.size() == 1 && stack.front() == shape.front().kind);
                break;
            default: require(false);
            }
            require(stack.size() <= method.max_stack);
        }
    }

    const Body& build(const Method& method, const LinkedArguments& scope, uint32_t depth);
    void bind(Body& body, size_t index, uint32_t depth);
    const Body& build_projection(const Module& module, const Method& method, uint32_t depth);
    void bind_iterator();
    void bind_list_source(const Body& body, uint32_t depth);
    void check_element(Body& body) const;
    bool bind_count_guard(Body& body, size_t index) const;
    void bind_queue(Body& body, size_t index);
    const Body& queue_body(const Method& method);
    void queue_dependency(Body& body, size_t index);
    void check_count_return(const Body& body, size_t end) const;
    void bind_tail_guard(Body& body, size_t index) const;
    bool bind_element_override(Body& body, size_t index) const;
    const Body& index_accessor(const Method& method);
    void bind_input_test(Body& body, size_t index);
    bool bind_iterator_guard(Body& body, size_t index);
    void bind_endpoint_overrides(const Method& method, Edge& edge, const Edge& fallback);
    void bind_inherited_last(const Method& slot, const Edge& fallback);
    const Body& endpoint_override(const Method& method);
    bool select_accessor(Body& body, size_t index);
    void filter_span_call(Body& node, size_t index, bool list, bool convert);
    bool endpoint_span_signature(const Method& method) const;
    const Body& span_conversion(const Method& method, bool list, bool ctor);
    const Body& span_reader(const Method& method);
    void bind_index(Body& body, size_t index);
    const Body& array_accessor(const Method& slot);
    const Body& partition_accessor(const Method& slot, bool repeat);
    const Body& partition_body(const Method& method, bool repeat);
    void bind_truncation(Edge& edge, const Method& method, size_t at);
    void bind_resource_field(Body& node, size_t index, uint32_t depth);
    void bind_overrides(const Method& slot, Edge& edge, uint32_t depth);
    bool combine_method(Body& node, size_t index, uint32_t depth);
    void list_call(Body& node, size_t index, uint32_t depth);
    void projection_call(Body& node, size_t index, uint32_t depth);
    void projection_field(const Module& module, Body& node, size_t index, uint32_t depth);
    void ensure_comparer_plans();
    const Body& build_math_min();
    const Body& build_contains_value_type();
    const Body& build_sz_contains(const Method& icoll_slot);
    const Body& build_range_contains();
    const Body& build_repeat_contains();
    bool bind_comparer_call(Body& node, size_t index);
    const Body& build_span_slice(const Method& method, bool ctor);
    const Body& build_memory_index_of(const Method& method);
    const Body& build_contains_iterate(const Method& method);
    const Body& build_skip_take_contains(const Method& method);
    const Body& build_contains_override(const Method& method);
    void bind_contains(const Method& method);
    const Body& build_slice_body(const Method& method, uint32_t depth);
    void bind_slice_overrides(const Method& slot, Edge& edge, uint32_t depth);
    void bind_slice(const Method& method, bool skip);
};

const Body& LinkedSequence::Graph::build(const Method& method, const LinkedArguments& scope, uint32_t depth) {
    if (depth > 8 || nodes.size() >= 32 || method.il_size > 4096 || method.local_count > 16 || method.max_stack > 16)
        throw ParseError{7, method.il_offset, "sequence body limit"};
    const bool initializer = method.type == "System.SR" && method.name == ".cctor" &&
                             method.flags == 0x1891u && !method.impl_flags && method.il_size &&
                             !method.parameter_count && !method.calling_convention;
    const bool forwarded = value_lookup && depth == 3 &&
                           method.name == non_iterator_lookup(lookup_helper(nodes.front().fn.method->name));
    const bool found = (predicate || value_lookup) && !projects && method.type == "System.Linq.Enumerable" &&
                       (forwarded || (depth == 2 && method.name == lookup_helper(nodes.front().fn.method->name)));
    const bool fallback = depth == 1 && !projects && ((predicate && method.parameter_count == 3) ||
                                                      (value_lookup && method.parameter_count == 2));
    const bool lookup = index_kind != Kind::Void && method.type == "System.Linq.Enumerable";
    const bool counting = count_lookup && depth == 1;
    if ((!initializer && !linked_static_body(method)) ||
        method.parameter_count > (found || fallback || lookup ? 3u : selector || counting ? 2u : 1u))
        throw ParseError{5, method.signature_offset, "unsupported sequence method"};
    for (const auto& prior : nodes) {
        if (prior.fn.method == &method && prior.arguments == scope) {
            if (prior.complete) return prior;
            throw ParseError{5, method.il_offset, "cyclic sequence graph"};
        }
    }
    auto& node = nodes.emplace_back();
    auto& fn = node.fn;
    fn.method = &method;
    fn.origin = &linq.image;
    node.arguments = scope;
    if (lookup) check_element(node);
    if (counting) node.count_output = method.parameter_count == 2;
    node.count_input = counting || node.count_output;
    node.any_input = counting && method.name == "Any";
    if (found) {
        // A lookup borrows the wrapper's Boolean. Its result, source and
        // optional predicate must match the closed public signature.
        const auto root = source.read(nodes.front().fn.method->token);
        const auto helper = source.read(method.token);
        const auto& slots = helper.signature.children;
        if (scope.method.size() != 1 || scope.method.front() != tag() ||
            helper.signature.calling_convention != 0x10 || helper.generic_arity != 1 ||
            slots.size() != (value_lookup ? 3u : 4u) || slots.back().kind != E::ByRef ||
            slots.back().children.size() != 1 || slots.back().children[0].kind != E::Boolean)
            throw ParseError{5, method.signature_offset, "invalid lookup result address"};
        for (size_t i = 0; i + 1 < slots.size(); ++i) {
            if (!projection_signature(root.signature.children.at(i), slots[i], 0))
                throw ParseError{5, method.signature_offset, "wrong lookup helper signature"};
        }
        node.found_output = true;
    }
    decode(linq, fn);
    decode_handlers(linq, fn);
    if (!fn.handlers.empty()) {
        const auto& h = fn.handlers.front();
        node.resource_catch = h.catch_type && method.type == "System.SR" && method.name == "GetResourceString" &&
                              named(h.catch_type, "System.Resources.MissingManifestResourceException");
        if (fn.handlers.size() != 1 || h.fault || (h.catch_type && !node.resource_catch) || h.filter != UINT32_MAX ||
            h.end != h.handler || h.handler_end <= h.handler || h.handler_end >= fn.code.size() ||
            fn.code[h.handler_end - 1].op != (node.resource_catch ? 0xdeu : 0xdcu))
            throw ParseError{5, method.il_offset, "unsupported sequence cleanup"};
    }
    cost += method.il_size;
    node.edges.resize(fn.code.size());
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation ||
            (ins.constraint && ins.op != 0x28))
            throw ParseError{5, method.il_offset + ins.il, "unsupported sequence prefix"};
        auto& edge = node.edges[i];
        switch (ins.op) {
        case 0x28: case 0x6f: case 0x73:
            bind(node, i, depth);
            break;
        case 0x2e:
            if (!found || !value_lookup || method.name != "TryGetSingle")
                throw ParseError{5, method.il_offset + ins.il, "unexpected lookup comparison"};
            break;
        case 0x75: case 0x2f:
            if ((lookup || counting) && ins.op == 0x75) {
                bind_input_test(node, i);
                break;
            }
            if (!found || (method.name != "TryGetLast" && (!value_lookup || ins.op != 0x75)))
                throw ParseError{5, method.il_offset + ins.il, "unexpected indexed sequence operation"};
            if (ins.op == 0x75) bind_input_test(node, i);
            break;
        case 0x04: case 0x52:
            if (node.element_output && ins.op == 0x04) break;
            if (!node.found_output && (ins.op != 0x04 || !fallback || method.parameter_count != 3))
                throw ParseError{5, method.il_offset + ins.il, "invalid sequence argument access"};
            break;
        case 0x33:
            if (!node.element_output) throw ParseError{5, method.il_offset + ins.il, "invalid tail comparison"};
            break;
        case 0x81:
            if (!node.element_output || element(node, ins.operand) != tag())
                throw ParseError{5, method.il_offset + ins.il, "invalid tail element store"};
            break;
        case 0xfe15:
            if (average && nullable && method.name == "Average" && scope.method.size() == 4) {
                optional_type(node, ins.operand, true);
                edge.op = Operation::InitNullable;
                break;
            }
            if ((!node.found_output && !node.element_output) || element(node, ins.operand) != tag())
                throw ParseError{5, method.il_offset + ins.il, "invalid default element"};
            edge.op = Operation::InitElement;
            break;
        case 0x10:
            if (!lookup || method.name != "TryGetElementAtNonIterator" || ins.operand != 1)
                throw ParseError{5, method.il_offset + ins.il, "invalid mutable sequence argument"};
            break;
        case 0x54:
            if (!node.count_output) throw ParseError{5, method.il_offset + ins.il, "invalid count store"};
            break;
        case 0xfe03:
            if (!node.any_input || !i || fn.code[i - 1].op != 0x16)
                throw ParseError{5, method.il_offset + ins.il, "unexpected presence comparison"};
            break;
        case 0x1c: case 0xfe05:
            if (!lookup) throw ParseError{5, method.il_offset + ins.il, "unexpected element instruction"};
            break;
        case 0x14: case 0x25: case 0x26:
            if ((lookup && ins.op != 0x14) || (node.any_input && ins.op == 0x26)) break;
            if (method.type != "System.SR")
                throw ParseError{5, method.il_offset + ins.il, "unexpected resource operation"};
            break;
        case 0xd0: case 0x71: case 0x8c: case 0xa5:
            if (ins.op == 0xd0 && method.type == "System.SR" && method.name == "get_ResourceManager") {
                if (ins.operand >> 24 != 2 || !linq.classes.count(ins.operand))
                    throw ParseError{5, method.il_offset + ins.il, "invalid resource type"};
                edge.tag = ins.operand;
                break;
            }
            edge.tag = element(node, ins.operand);
            break;
        case 0x72:
            edge.literal = strings.read(ins.operand, method.il_offset + ins.il + 1, 256);
            break;
        case 0x80: case 0x7e: {
            const auto row = ins.operand & 0xffffffu;
            if (method.type == "System.SR") {
                bind_resource_field(node, i, depth);
                break;
            }
            if (ins.op == 0x80) throw ParseError{5, method.il_offset + ins.il, "unexpected sequence field store"};
            const auto owner = linq.tables.get(10, row, 0);
            if ((ins.operand >> 24) != 10 || (owner & 7u) != 1 ||
                !named(0x01000000u | (owner >> 3), "System.String") ||
                linq.tables.string(linq.tables.get(10, row, 1)) != "Empty" ||
                source.read_field(ins.operand).type.kind != E::String)
                throw ParseError{5, method.il_offset + ins.il, "unsupported static field"};
            break;
        }
        case 0x02: case 0x03: case 0x06: case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d:
        case 0x0f: case 0x11: case 0x12: case 0x13: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
        case 0x1f: case 0x2a: case 0x2b: case 0x2c: case 0x2d: case 0x31: case 0x32: case 0x34: case 0x37:
        case 0x38: case 0x39: case 0x44: case 0x45: case 0x58: case 0x59: case 0x5a: case 0x7a:
        case 0xd3: case 0xdc: case 0xde: break;
        case 0x3a:
            if (!average || !nullable || method.name != "Average" || scope.method.size() != 4)
                throw ParseError{5, method.il_offset + ins.il, "unexpected sequence branch"};
            break;
        case 0x6a: case 0xd6:
            if (average && ins.op == 0x6a && method.name == "Average" && scope.method.size() == 4) break;
            if (counting && !node.count_output && ins.op == 0xd6) break;
            if (long_count && depth == 1) break;
            if (!predicate || projects || ins.op != 0xd6 || method.name != "Count")
                throw ParseError{5, method.il_offset + ins.il, "unexpected count operation"};
            break;
        default: throw ParseError{5, method.il_offset + ins.il, "unsupported sequence instruction"};
        }
        const auto count_distance = node.count_output || node.any_input ? 3u : 1u;
        if (node.count_input && ins.op == 0x2a && i >= count_distance &&
            node.edges[i - count_distance].op == Operation::IndexDispatch)
            check_count_return(node, i);
    }
    node.complete = true;
    return node;
}

void LinkedSequence::Graph::bind(Body& body, size_t index, uint32_t depth) {
    const auto& fn = body.fn;
    const auto& caller = *fn.method;
    const auto& ins = fn.code[index];
    auto& edge = body.edges[index];
    const auto at = caller.il_offset + ins.il;
    const auto scope = source.method_scope(caller.token);
    uint32_t member = ins.operand;
    if (member >> 24 == 43) {
        const auto spec = metadata::read_method_spec(linq.pe, linq.tables, member, scope);
        member = spec.method_token;
        if (member >> 24 == 6) {
            // Omit a different integer specialization only behind a verified
            // typeof(T) == typeof(U) guard with no other incoming edge.
            const auto other = wide() ? E::I4 : E::I8;
            if (spec.arguments.size() == 1 && spec.arguments[0].kind == other) {
                if (index < 8 || body.arguments.method != std::vector<uint8_t>{tag(), tag()} ||
                    fn.code[index - 8].op != 0xd0 || body.edges[index - 8].tag != tag() ||
                    body.edges[index - 7].op != Operation::FromHandle ||
                    fn.code[index - 6].op != 0xd0 || body.edges[index - 6].tag != static_cast<uint8_t>(other) ||
                    body.edges[index - 5].op != Operation::FromHandle ||
                    body.edges[index - 4].op != Operation::TypeEqual ||
                    fn.code[index - 3].op != 0x2c || fn.code[index - 3].target <= index ||
                    !fn.handlers.empty())
                    throw ParseError{5, at, "unproven generic branch"};
                const auto end = fn.code[index - 3].target;
                for (const auto& op : fn.code) {
                    if ((op.target > index - 8 && op.target < end) || !op.targets.empty())
                        throw ParseError{5, at, "unexpected generic branch entry"};
                }
                edge.op = Operation::Unreachable;
                return;
            }
            const bool projected = selector && !predicate && body.arguments.method.size() == 1;
            // Keep the source, selector, accumulator and return types distinct
            // when closing MethodSpecs for numeric terminals.
            const auto closed = (extremum || average) && projected
                ? local_scalar_spec(linq, caller, ins.operand, body.arguments)
                : local_integer_spec(linq, caller, ins.operand, element_type, body.arguments,
                                     projected ? E::I4 : E::Void);
            if (average && (!projected || !closed.arguments.declaring.empty() ||
                            closed.arguments.method != std::vector<uint8_t>{static_cast<uint8_t>(E::I4), tag(),
                                static_cast<uint8_t>(E::I8), static_cast<uint8_t>(E::R8)} ||
                            closed.method->type != caller.type || closed.method->name != caller.name))
                throw ParseError{5, at, "invalid integer average specialization"};
            if (extremum && (!projected || !closed.arguments.declaring.empty() ||
                             closed.arguments.method != std::vector<uint8_t>{static_cast<uint8_t>(E::I4), tag()} ||
                             closed.method->type != caller.type ||
                             closed.method->name != caller.name + (floating_selector() == Kind::Void ? "Integer" : "Float")))
                throw ParseError{5, at, "invalid extremum selector specialization"};
            edge.method = closed.method;
            if (index_kind != Kind::Void && edge.method->name == "TryGetElementFromEnd")
                bind_tail_guard(body, index);
            if (edge.method->name == "TryGetSpan") {
                if (span) throw ParseError{5, at, "duplicate span conversion"};
                span = std::make_unique<LinkedTrySpan>(linq, core, caller, ins.operand, body.arguments);
                cost += span->target().il_size;
                edge.op = Operation::TrySpan;
                return;
            }
            edge.op = Operation::Local;
            edge.local = &build(*closed.method, closed.arguments, depth + 1);
            if (projected && (average || (!nullable && (extremum || wide()))))
                bind_list_source(*edge.local, depth + 2);
            return;
        }
    }
    if (member >> 24 == 6) {
        const auto& child = linq.image.methods.at((member & 0xffffffu) - 1);
        if (child.token != member || ins.op != 0x28 || !linked_module_access(child, child.type == caller.type))
            throw ParseError{5, at, "invalid local sequence call"};
        edge.op = Operation::Local;
        edge.method = &child;
        if ((body.any_input || (value_lookup && body.found_output && caller.name == "TryGetFirst")) &&
            child.name == "get_IsSizeOptimized") {
            // Any, First and Where read the same Enumerable static. Use its real
            // getter and type initializer even without a projection object.
            const auto sig = source.read(member);
            if (child.type != caller.type || !linked_static_body(child) || sig.generic_arity ||
                sig.signature.calling_convention || sig.signature.children.size() != 1 ||
                sig.signature.children.front().kind != E::Boolean)
                throw ParseError{5, at, "invalid sequence optimization switch"};
            size_switch = true;
            edge.local = &build_projection(linq, child, depth + 1);
        } else edge.local = &build(child, {}, depth + 1);
        return;
    }
    if (ins.constraint) {
        const auto receiver = static_cast<E>(element(body, ins.constraint));
        if (average ? receiver != E::I8 && receiver != E::R8 : receiver != element_type)
            throw ParseError{5, at, "wrong constrained receiver"};
        const auto call = linked_method_spec(linq, caller, ins.operand, body.arguments, catalog);
        const bool floating_order = extremum && floating_selector() != Kind::Void;
        if (extremum && !floating_order &&
            (call.declaring_arguments.size() != 3 || call.declaring_arguments[0].kind != element_type ||
             call.declaring_arguments[1].kind != element_type || call.declaring_arguments[2].kind != E::Boolean ||
             !call.arguments.empty()))
            throw ParseError{5, at, "invalid constrained integer comparison"};
        const auto resolved = floating_order ? floating_order_target(core, call, receiver) :
                              extremum ? integer_operator_target(core, call) :
                              static_interface_target(core, call, receiver);
        if (floating_order && !resolved.arguments.empty())
            throw ParseError{5, at, "open floating selector operator"};
        const auto& method = *resolved.method;
        edge.method = &method;
        if (average) {
            const auto& slot = core.image.methods.at((call.method_token & 0xffffffu) - 1);
            const bool convert = !call.arguments.empty();
            const bool floating = receiver == E::R8;
            if (call.declaring_arguments.size() != (convert ? 1u : 3u) ||
                !std::all_of(call.declaring_arguments.begin(), call.declaring_arguments.end(),
                             [&](const TypeNode& t) { return t.kind == receiver; }))
                throw ParseError{5, at, "invalid average operator arguments"};
            if (convert) {
                const auto from = floating ? E::I8 : element_type;
                if (slot.type != "System.Numerics.INumberBase`1" || slot.name != "CreateChecked" ||
                    call.arguments.size() != 1 || call.arguments.front().kind != from ||
                    !resolved.arguments.declaring.empty() ||
                    resolved.arguments.method != std::vector<uint8_t>{static_cast<uint8_t>(from)})
                    throw ParseError{5, at, "invalid average conversion"};
                auto& plan = floating ? quotient_operand : accumulator;
                if (!plan) {
                    plan = std::make_unique<LinkedScalarConversion>(core, from, receiver);
                    auto& origin = scalar_origins[method.token];
                    origin.method = &method;
                    origin.origin = &core.image;
                    cost += plan->bytes();
                }
                if (&plan->method() != edge.method) throw ParseError{5, at, "wrong checked conversion target"};
                edge.op = Operation::Conversion;
                edge.tag = static_cast<uint8_t>(receiver);
                return;
            }
            if (!resolved.arguments.empty() ||
                slot.type != (floating ? "System.Numerics.IDivisionOperators`3"
                                       : "System.Numerics.IAdditionOperators`3") ||
                slot.name != (floating ? "op_Division" : "op_CheckedAddition"))
                throw ParseError{5, at, "invalid average operator"};
        }
        if (!resolved.arguments.empty() && method.name == "CreateTruncating") {
            // The final conversion is a different CoreLib body from the
            // checked conversion inside the loop, even for identical types.
            validate_same_type_interface_target(core, resolved, element_type, "CreateTruncating");
            bind_truncation(edge, method, at);
        } else if (!resolved.arguments.empty()) {
            if (!conversion) {
                conversion = std::make_unique<LinkedConversion>(core, resolved);
                cost += conversion->bytes();
            }
            edge.op = Operation::Conversion;
        } else if (wide() || extremum || average) {
            auto [it, inserted] = scalar_origins.try_emplace(method.token);
            if (inserted) {
                prepare_numeric_leaf(it->second, method, receiver);
                cost += method.il_size;
            }
            edge.op = Operation::NumericLeaf;
            edge.leaf = &it->second;
        } else {
            if (!method.supported || (method.signature != "i32()" && method.signature != "i32(i32,i32)"))
                throw ParseError{5, at, "unexpected scalar operation"};
            auto it = scalars.find(method.token);
            if (it == scalars.end()) {
                it = scalars.emplace(method.token, ir::compile(core.image, method)).first;
                auto& origin = scalar_origins[method.token];
                origin.method = &method;
                origin.origin = &core.image;
                cost += method.il_size;
            }
            edge.scalar = &it->second;
            edge.op = Operation::Scalar;
        }
        return;
    }
    if (body.found_output && !non_iterator_lookup(caller.name).empty() && bind_iterator_guard(body, index)) return;
    if (body.count_input && (edge.op == Operation::Unreachable || bind_count_guard(body, index))) return;
    if (index_kind != Kind::Void && bind_element_override(body, index)) return;
    const auto binding = metadata::resolve_method_identity(source, member, target, catalog, scope);
    const auto& method = core.image.methods.at((binding.method_token & 0xffffffu) - 1);
    if (binding.target_mvid != core.image.mvid || binding.declaring_module != catalog.find(core.pe, core.tables) ||
        method.token != binding.method_token || (method.flags & 7u) != 6u)
        throw ParseError{5, at, "wrong sequence service declaration"};
    edge.method = &method;
    if (body.element_output && method.type == "System.Collections.Generic.Queue`1") {
        bind_queue(body, index);
        return;
    }
    if (nullable && method.type == "System.Nullable`1") {
        if (ins.op != 0x28 && ins.op != 0x73)
            throw ParseError{5, at, "invalid nullable call kind"};
        const auto parent = linq.tables.get(10, member & 0xffffffu, 0);
        if ((parent & 7u) != 4) throw ParseError{5, at, "expected nullable type specification"};
        const bool construct = ins.op == 0x73;
        const auto payload = optional_type(body, 0x1b000000u | (parent >> 3), construct);
        edge.op = Operation::OptionalBody;
        edge.local = &optional_body(method, construct, payload);
        return;
    }
    // The resource helpers run in the declaring assembly. Only the same
    // manager, configuration and exception boundaries as normal VM calls
    // are supplied here, after MemberRef resolution against the pinned core.
    const auto signature = [&](std::initializer_list<uint8_t> bytes) {
        const auto sig = linq.tables.blob(linq.tables.get(10, member & 0xffffffu, 2));
        return sig.size == bytes.size() &&
               !std::memcmp(linq.image.bytes.data() + sig.offset, bytes.begin(), bytes.size());
    };
    if (caller.type == "System.SR" && method.type == "System.AppContext" && ins.op == 0x28 &&
        method.name == "TryGetSwitch" && signature({0, 2, 2, 14, 16, 2})) {
        edge.op = Operation::LookupSwitch;
        return;
    }
    if (caller.type == "System.SR" && method.type == "System.Resources.ResourceManager") {
        if (ins.op == 0x73 && method.name == ".ctor" && method.parameter_count == 1) {
            const auto sig = source.read(member);
            const auto& args = sig.signature.children;
            if (sig.signature.calling_convention != 0x20 || args.size() != 2 || args[0].kind != E::Void ||
                args[1].kind != E::Class || !named(args[1].type_token, "System.Type"))
                throw ParseError{5, at, "invalid resource manager signature"};
            edge.op = Operation::NewManager;
        } else if (ins.op == 0x6f && method.name == "GetString" && signature({0x20, 1, 14, 14})) {
            edge.op = Operation::GetString;
        } else throw ParseError{5, at, "invalid resource manager call"};
        return;
    }
    if (caller.type == "System.Linq.ThrowHelper" && method.type == "System.InvalidOperationException" &&
        method.name == ".ctor" && ins.op == 0x73 && signature({0x20, 1, 1, 14})) {
        edge.op = Operation::NewInvalidOperation;
        return;
    }
    if (index_kind != Kind::Void && caller.type == "System.Linq.ThrowHelper" &&
        method.type == "System.ArgumentOutOfRangeException" && method.name == ".ctor" &&
        ins.op == 0x73 && signature({0x20, 1, 1, 14})) {
        edge.op = Operation::NewRangeError;
        return;
    }
    if (index_kind == Kind::IndexValue && method.type == "System.Index" && ins.op == 0x28 &&
        &caller == nodes.front().fn.method) {
        edge.local = &index_accessor(method);
        edge.op = Operation::IndexGetter;
        return;
    }
    if ((body.count_input || index_kind != Kind::Void ||
         (body.found_output && (value_lookup || caller.name == "TryGetLast"))) &&
        (method.type == "System.Collections.Generic.ICollection`1" ||
         method.type == "System.Collections.Generic.IList`1")) {
        bind_index(body, index);
        return;
    }
    edge.op = service(method);
    if (edge.op == Operation::Invoke && (!selector || ins.op != 0x6f || method.parameter_count != 1))
        throw ParseError{5, at, "invalid sequence delegate call"};
}



#include "vm/typed/linked_projection.inc"
#include "vm/typed/linked_list_value_cursor.inc"
#include "vm/typed/sequence_resources.inc"
#include "vm/typed/sequence_indexed.inc"
#include "vm/typed/sequence_first_where.inc"
#include "vm/typed/sequence_first_select.inc"
#include "vm/typed/sequence_element_at.inc"
#include "vm/typed/sequence_queue.inc"
#include "vm/typed/sequence_partition.inc"
#include "vm/typed/sequence_contains.inc"
#include "vm/typed/sequence_skip_take.inc"

namespace {

enum class Tag {
    Empty, Integer, Wide, Single, Real, Native, Span, SpanAddress, Address, Local, BooleanAddress, IntegerAddress,
    IndexValue, IndexAddress, Source, Cursor, Handle, Manager, Queue, QueueAddress, QueueArray,
    Type, Vector, Box, String, Exception, Selector, Predicate, Terminal, Optional, OptionalReal, Receiver,
    Iterator, CurrentAddress, EmptyArray, ListValue, ListAddress, ListArray, ListCurrent, Closure, Function,
    Comparer, NativeHandle, NativeHandleAddress, MethodTablePtr
};

struct Slot {
    Tag kind = Tag::Empty;
    uint64_t bits = 0;
    const std::u16string* text = nullptr;
    std::array<int32_t, 8> lanes{};
    bool present = false;

    static Slot optional(OptionalInteger value) {
        Slot result{Tag::Optional, value.value_or(0)};
        result.present = value.has_value();
        return result;
    }
};

struct SequenceFrame {
    const Method& method;
    const Image& image;
    uint32_t il = 0;
    std::vector<Slot> locals;
    std::vector<Slot> stack;
    Slot* found = nullptr;

    explicit SequenceFrame(const Function& fn)
        : method(*fn.method), image(*fn.origin), locals(method.local_count) {
        stack.reserve(method.max_stack);
    }

    [[noreturn]] void fail(int32_t status, const char* why) const {
        throw ir::Error{status, method.token, il, why, &image};
    }

    void require(bool yes) const {
        if (!yes) fail(3, "invalid closed sequence frame");
    }

    void push(const Slot& value) {
        require(stack.size() < method.max_stack && value.kind != Tag::Empty);
        stack.push_back(value);
    }

    void number(int32_t value) { push({Tag::Integer, static_cast<uint32_t>(value)}); }

    Slot take() {
        require(!stack.empty());
        const auto s = stack.back();
        stack.pop_back();
        return s;
    }

    Slot pop(Tag expected) {
        const auto s = take();
        require(s.kind == expected);
        return s;
    }

    Slot& local(uint64_t index) {
        require(index < locals.size());
        return locals[static_cast<size_t>(index)];
    }

    Slot& destination() { return local(pop(Tag::Local).bits); }
    int32_t i4() { return static_cast<int32_t>(pop(Tag::Integer).bits); }

    void arithmetic(uint32_t op) {
        const auto right = take();
        const auto left = take();
        // The Int64 count increments with plain add. The sum executes a
        // separate constrained call whose CoreLib body contains add.ovf.
        if (op == 0x58 && left.kind == Tag::Wide && right.kind == Tag::Wide) {
            push({Tag::Wide, left.bits + right.bits});
            return;
        }
        const auto kind = left.kind == right.kind ? left.kind : Tag::Native;
        const auto bits = [&](const Slot& s) {
            require(s.kind == Tag::Native || s.kind == Tag::Integer);
            return s.kind == kind ? static_cast<uintptr_t>(s.bits)
                                  : static_cast<uintptr_t>(static_cast<int32_t>(s.bits));
        };
        const auto lhs = bits(left);
        const auto rhs = bits(right);
        const auto value = op == 0x58 ? lhs + rhs : op == 0x59 ? lhs - rhs : lhs * rhs;
        push({kind, kind == Tag::Integer ? static_cast<uint32_t>(value) : value});
    }
};

}  // namespace

struct LinkedSequence::Run {
    struct Activation {
        const SequenceInput& input;
        Activation(const SequenceInput& owner, const Function& body) : input(owner) {
            if (input.activation) input.activation(&body);
        }
        ~Activation() { if (input.activation) input.activation(nullptr); }
        Activation(const Activation&) = delete;
        Activation& operator=(const Activation&) = delete;
    };

    [[noreturn]] void raise(const SequenceException& fault) const {
        if (input.raise) input.raise(fault);
        throw fault;
    }

    const Graph& graph;
    const SequenceInput& input;
    uint64_t& fuel;
    Audit audit;
    const SpanView* view = nullptr;
    const LongSequenceView* long_view = nullptr;
    std::unique_ptr<linq::IntEnumerator> cursor;
    std::unique_ptr<LongSequenceEnumerator> long_cursor;
    std::unique_ptr<OptionalSequenceEnumerator> optional_cursor;
    SequenceProjection* projection = nullptr;
    SequenceProjection::Fields clone{};
    uint32_t current_iterator = 0;
    SpanView array_span{};
    bool empty_span = false;
    bool boxed_list = false;
    // The same inner iterator can participate in separate outer enumerations.
    // Only its reusable fields survive. Each consumer owns its own clone and
    // activation, and charges the same instruction budget and call depth.
    std::unique_ptr<Run> inner;
    SequenceProjection::Enumerator temporary;
    SequenceProjection::Closure building;
    std::u16string resource{};
    SequencePartition new_partition{};
    bool created_partition = false;

    Tag number_tag() const noexcept {
        if (graph.floating_selector() == Kind::F32) return Tag::Single;
        if (graph.floating_selector() == Kind::F64) return Tag::Real;
        return graph.wide() ? Tag::Wide : Tag::Integer;
    }

    Tag payload_tag(const Body& body) const noexcept {
        return body.arguments.declaring.size() == 1 &&
               body.arguments.declaring.front() == static_cast<uint8_t>(E::R8) ? Tag::Real : number_tag();
    }
    bool borrowed() const noexcept { return view || long_view || empty_span; }
    uint32_t length() const noexcept { return long_view ? long_view->length : view ? view->length : 0; }
    bool opened() const noexcept {
        return boxed_list || cursor || long_cursor || optional_cursor || current_iterator || (inner && inner->opened());
    }

    uint64_t read(SequenceFrame& f, uint64_t index) const {
        f.require(index < length());
        const auto offset = static_cast<uint32_t>(index);
        return long_view ? long_view->get(offset) : static_cast<uint32_t>(view->get(offset));
    }

    void resource_static(SequenceFrame& f, const Instruction& ins, const Edge& edge, uint32_t depth) {
        f.require(input.statics && f.method.type == "System.SR");
        auto& state = *input.statics;
        if (edge.op == Operation::ResourceManager) {
            if (ins.op == 0x7e) f.push({Tag::Manager, state.resource_manager_type});
            else state.resource_manager_type = static_cast<uint32_t>(f.pop(Tag::Manager).bits);
            return;
        }
        if (ins.op == 0x80) {
            state.use_resource_keys = f.i4() != 0;
            return;
        }
        if (!state.use_resource_keys.has_value()) {
            f.require(edge.local && edge.method && depth > 0);
            const auto record = [&](const char* event) {
                if (audit) audit(f.image, f.method, ins.il, ins.operand, f.image, *edge.method, event);
            };
            record("enter");
            try {
                const auto result = run(*edge.local, {}, depth - 1);
                f.require(result.kind == Tag::Empty && state.use_resource_keys.has_value());
                record("return");
            } catch (...) {
                record("unwind");
                throw;
            }
        }
        f.number(*state.use_resource_keys);
    }

    uint64_t address_offset(SequenceFrame& f) const {
        const auto delta = f.pop(Tag::Native).bits;
        const auto start = f.pop(Tag::Address).bits;
        f.require(start <= length() && delta <= length() - start &&
                  (delta < length() - start || f.method.name == "Slice"));
        return start + delta;
    }

    void service(SequenceFrame& f, Operation op) {
        using Op = Operation;
        switch (op) {
        case Op::FromHandle: f.push({Tag::Type, f.pop(Tag::Handle).bits}); return;
        case Op::TypeEqual: {
            const auto rhs = f.pop(Tag::Type).bits;
            f.number(f.pop(Tag::Type).bits == rhs);
            return;
        }
        case Op::Invoke: {
            const auto value = f.i4();
            const auto fn = f.take();
            f.require(fn.bits != 0);
            if ((fn.kind == Tag::Predicate || fn.kind == Tag::Selector) && fn.bits <= input.listeners.size()) {
                const auto& listener = input.listeners[static_cast<size_t>(fn.bits - 1)];
                f.require(listener.predicate == (fn.kind == Tag::Predicate));
                f.number(listener.invoke(value));
            } else if (fn.kind == Tag::Predicate) {
                f.require(projection && input.predicate);
                f.number(input.predicate(value));
            } else if (fn.kind == Tag::Selector || (fn.kind == Tag::Terminal && graph.nullable)) {
                f.require(static_cast<bool>(input.optional_selector));
                const auto item = input.optional_selector(value);
                f.require(graph.nullable || item.has_value());
                f.push(graph.nullable ? Slot::optional(item) : Slot{number_tag(), *item});
            } else if (fn.kind == Tag::Terminal &&
                       (graph.wide() || graph.floating_selector() != Kind::Void)) {
                f.require(graph.selector && !graph.nullable && input.optional_selector);
                const auto result = input.optional_selector(value);
                f.require(result.has_value());
                f.push({number_tag(), *result});
            } else {
                f.require(fn.kind == Tag::Terminal && input.selector);
                f.number(input.selector(value));
            }
            return;
        }
        case Op::ThreadId:
            f.require(static_cast<bool>(input.thread_id));
            f.push({Tag::Integer, input.thread_id()});
            return;
        case Op::LookupSwitch: {
            auto& value = f.destination();
            const auto name = f.pop(Tag::String).text;
            f.require(name && input.lookup_switch);
            const auto found = input.lookup_switch(*name);
            value = {Tag::Integer, found.value_or(false) ? 1u : 0u};
            f.number(found.has_value());
            return;
        }
        case Op::CollectionCount:
            f.require(input.collection_count && f.pop(Tag::Source).bits != 0);
            f.number(input.collection_count());
            return;
        case Op::CollectionItem: {
            const auto index = f.i4();
            f.require(input.collection_item && f.pop(Tag::Source).bits != 0);
            f.number(input.collection_item(index));
            return;
        }
        case Op::ContainsCollectionUser: {
            const auto value = f.i4();
            f.require(input.collection_contains && f.pop(Tag::Source).bits != 0);
            f.number(input.collection_contains(value));
            return;
        }
        case Op::IsBitwise: f.number(1); return;
        case Op::GetEnumerator:
            // An Array.Empty result has no iterator or selector. Its zero
            // length source supplies the same empty array cursor service.
            if (projection && (current_iterator || projection->empty)) {
                f.require(!cursor && f.pop(Tag::Source).bits && input.enumerate);
                cursor = input.enumerate();
                f.push({Tag::Cursor, cursor ? 1u : 0u});
                return;
            }
            f.require(f.pop(Tag::Source).bits && !opened());
            if (graph.nullable && !graph.selector) {
                f.require(static_cast<bool>(input.enumerate_optional));
                optional_cursor = input.enumerate_optional();
            } else if (graph.wide() && !graph.selector) {
                f.require(static_cast<bool>(input.enumerate_long));
                long_cursor = input.enumerate_long();
            } else {
                f.require(static_cast<bool>(input.enumerate));
                cursor = input.enumerate();
            }
            f.push({Tag::Cursor, opened() ? 1u : 0u});
            return;
        case Op::Current: case Op::MoveNext: case Op::Dispose:
            if (!f.pop(Tag::Cursor).bits || (!optional_cursor && !long_cursor && !cursor)) {
                if (audit) audit(f.image, f.method, f.il, 0, f.image, f.method, "throw");
                raise({{6, f.method.token, f.il, "System.NullReferenceException", &f.image}, {}});
            }
            if (op == Op::Current) {
                if (optional_cursor) f.push(Slot::optional(optional_cursor->current()));
                else if (long_cursor) f.push({Tag::Wide, long_cursor->current()});
                else f.number(cursor->current());
            } else if (op == Op::MoveNext) {
                if (optional_cursor) f.number(optional_cursor->move_next());
                else f.number(long_cursor ? long_cursor->move_next() : cursor->move_next());
            } else if (optional_cursor) {
                auto closing = std::move(optional_cursor);
                closing->dispose();
            } else if (long_cursor) {
                auto closing = std::move(long_cursor);
                closing->dispose();
            } else if (projection && current_iterator) {
                cursor->dispose();
                cursor.reset();
            } else {
                auto closing = std::move(cursor);
                closing->dispose();
            }
            return;
        case Op::Length: {
            const auto address = f.take();
            f.require(borrowed() && (address.kind == Tag::SpanAddress ||
                (address.kind == Tag::Local && f.local(address.bits).kind == Tag::Span)));
            const auto len = address.kind == Tag::SpanAddress
                ? (address.bits || address.lanes[0] ? address.bits : length())
                : (f.local(address.bits).bits || f.local(address.bits).lanes[0]
                       ? f.local(address.bits).bits : length());
            f.number(static_cast<int32_t>(len));
            return;
        }
        case Op::Item: {
            const auto index = f.i4();
            f.require(borrowed() && f.destination().kind == Tag::Span && static_cast<uint32_t>(index) < length());
            f.push({Tag::Address, static_cast<uint32_t>(index)});
            return;
        }
        case Op::AsArray:
            f.require((input.source == SpanSource::Array || (projection && projection->empty)) &&
                      (input.array_item || input.array_store));
            f.push(f.pop(Tag::Source));
            return;
        case Op::SpanData:
            // Borrow the rooted source's accessors for this invocation.
            // The managed reference is an offset, never a host address.
            f.require(projection && !projection->initial.list && input.array_item && !borrowed() &&
                      input.array_length <= INT32_MAX && f.pop(Tag::Source).bits == 1);
            array_span.length = input.array_length;
            array_span.get = input.array_item;
            view = &array_span;
            f.push({Tag::Address});
            return;
        case Op::SpanOffset: f.push({Tag::Address, address_offset(f)}); return;
        case Op::SpanCast: {
            const auto s = f.take();
            f.require(s.kind == Tag::Span || s.kind == Tag::Address || s.kind == Tag::Integer);
            f.push(s);
            return;
        }
        case Op::Reference: {
            const auto sp = f.pop(Tag::Span);
            f.push({Tag::Address, static_cast<uint32_t>(sp.lanes[0])});
            return;
        }
        case Op::Supported: f.number(1); return;
        case Op::NewManager: {
            const auto token = f.pop(Tag::Type).bits;
            f.require((token >> 24) == 2 && graph.linq.classes.count(static_cast<uint32_t>(token)));
            f.push({Tag::Manager, token});
            return;
        }
        case Op::GetString: {
            const auto* key = f.pop(Tag::String).text;
            const auto type = static_cast<uint32_t>(f.pop(Tag::Manager).bits);
            f.require(key && type && input.statics && input.statics->resource_manager_type == type);
            resource = linked_resource(graph.linq, type, *key);
            f.push({Tag::String, 0, &resource});
            return;
        }
        case Op::BindClosure: bind_closure(f); return;
        case Op::Resource: {
            const auto* key = f.pop(Tag::String).text;
            f.require(key != nullptr);
            resource = linked_resource(graph.core, *key);
            f.push({Tag::String, 0, &resource});
            return;
        }
        case Op::NewInvalidOperation:
            f.push({Tag::Exception, 2, f.pop(Tag::String).text});
            return;
        case Op::NewOverflow: f.push({Tag::Exception}); return;
        case Op::NewArgumentNull: f.push({Tag::Exception, 1, f.pop(Tag::String).text}); return;
        case Op::NewRangeError: f.push({Tag::Exception, 3, f.pop(Tag::String).text}); return;
#ifdef NOVACLR_NUMERICS_AVX2
        case Op::Accelerated: f.number(1); return;
        case Op::Count: f.number(graph.wide() ? 4 : 8); return;
        default: vector_operation(f, op); return;
#else
        case Op::Accelerated: f.number(0); return;
        case Op::Count: f.number(graph.wide() ? 2 : 4); return;
        default: f.fail(5, "unavailable sequence service");
#endif
        }
    }

#ifdef NOVACLR_NUMERICS_AVX2
    void vector_operation(SequenceFrame& f, Operation op) const {
        using Op = Operation;
        const auto vector = [](__m256i value) {
            Slot s{Tag::Vector};
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(s.lanes.data()), value);
            return s;
        };
        const auto take = [&]() {
            const auto s = f.pop(Tag::Vector);
            return _mm256_loadu_si256(reinterpret_cast<const __m256i*>(s.lanes.data()));
        };
        switch (op) {
        case Op::VectorZero: f.push(vector(_mm256_setzero_si256())); return;
        case Op::Broadcast: {
            const auto value = f.pop(number_tag()).bits;
            f.destination() = vector(graph.wide() ? _mm256_set1_epi64x(static_cast<int64_t>(value))
                                                   : _mm256_set1_epi32(static_cast<int32_t>(value)));
            return;
        }
        case Op::Lane: {
            const auto index = f.i4();
            const auto& local = f.destination();
            f.require(local.kind == Tag::Vector && static_cast<uint32_t>(index) < (graph.wide() ? 4u : 8u));
            if (graph.wide()) {
                uint64_t bits;
                std::memcpy(&bits, local.lanes.data() + 2 * index, sizeof(bits));
                f.push({Tag::Wide, bits});
            } else {
                f.number(local.lanes[index]);
            }
            return;
        }
        case Op::Load: case Op::Offset: {
            const auto index = address_offset(f);
            if (op == Op::Offset) f.push({Tag::Address, index});
            else {
                Slot values{Tag::Vector};
                const auto width = graph.wide() ? 4u : 8u;
                f.require(length() - index >= width);
                for (uint32_t j = 0; j < width; ++j) {
                    const auto bits = read(f, index + j);
                    if (graph.wide()) std::memcpy(values.lanes.data() + 2 * j, &bits, sizeof(bits));
                    else values.lanes[j] = static_cast<int32_t>(bits);
                }
                f.push(values);
            }
            return;
        }
        case Op::Add: case Op::Xor: case Op::And: case Op::Or: case Op::Different: {
            const auto right = take();
            const auto left = take();
            if (op == Op::Add) f.push(vector(graph.wide() ? _mm256_add_epi64(left, right)
                                                           : _mm256_add_epi32(left, right)));
            else if (op == Op::Xor) f.push(vector(_mm256_xor_si256(left, right)));
            else if (op == Op::And) f.push(vector(_mm256_and_si256(left, right)));
            else if (op == Op::Or) f.push(vector(_mm256_or_si256(left, right)));
            else {
                const auto diff = _mm256_xor_si256(left, right);
                f.number(!_mm256_testz_si256(diff, diff));
            }
            return;
        }
        default: f.fail(5, "unsupported sequence service");
        }
    }
#endif

    void checked_add(SequenceFrame& f) {
        const auto type = graph.long_count ? Kind::I64 : Kind::I32;
        const auto tag = graph.long_count ? Tag::Wide : Tag::Integer;
        const Number right{type, f.pop(tag).bits};
        const Number left{type, f.pop(tag).bits};
        try {
            f.push({tag, numeric_binary(0xd6, left, right).bits});
        } catch (const StorageError& error) {
            if (error.status != 6) f.fail(error.status, error.reason);
            if (audit) audit(f.image, f.method, f.il, 0, f.image, f.method, "throw");
            raise({{6, f.method.token, f.il, error.reason, &f.image}, {}});
        }
    }

    void numeric_leaf(SequenceFrame& caller, const Instruction& call, const Function& fn) {
        const auto& method = *fn.method;
        std::array<Number, 2> args{};
        const auto slot = [](Kind kind) {
            return kind == Kind::F32 ? Tag::Single : kind == Kind::F64 ? Tag::Real :
                   kind == Kind::I64 ? Tag::Wide : Tag::Integer;
        };
        for (auto i = method.parameter_count; i; --i) {
            const auto width = fn.signature.parameters[i - 1].kind;
            args[i - 1] = {width, caller.pop(slot(width)).bits};
        }
        std::array<Number, 8> stack{};
        size_t top = 0;
        const Activation active(input, fn);
        for (const auto& ins : fn.code) {
            if (!fuel) throw ir::Error{7, method.token, ins.il, "sequence instruction budget", fn.origin};
            --fuel;
            try {
                switch (ins.op) {
                case 0x02: case 0x03: stack[top++] = args[ins.operand]; break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
                case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                    stack[top++] = numeric_constant(0x20, ins.operand);
                    break;
                case 0x21: stack[top++] = numeric_constant(ins.op, ins.wide); break;
                case 0x6a: stack[top - 1] = numeric_unary(ins.op, stack[top - 1]); break;
                case 0x5b: case 0xd6: case 0xfe01: case 0xfe02: case 0xfe04:
                    stack[top - 2] = numeric_binary(ins.op, stack[top - 2], stack[top - 1]);
                    --top;
                    break;
                case 0x2a:
                    caller.require(top == 1 && stack.front().kind == fn.signature.result.kind);
                    caller.push({slot(fn.signature.result.kind), stack.front().bits});
                    return;
                default: caller.fail(5, "unsupported numeric leaf instruction");
                }
            } catch (const StorageError& fault) {
                const ir::Error error{fault.status, method.token, ins.il, fault.reason, fn.origin,
                                      &caller.image, caller.method.token, call.il};
                if (error.status != 6) throw error;
                if (audit) audit(*fn.origin, method, ins.il, 0, *fn.origin, method, "throw");
                raise({error, {}});
            }
        }
        caller.fail(3, "numeric leaf fell through");
    }

#include "vm/typed/sequence_queue_execute.inc"
#include "vm/typed/sequence_closures.inc"
#include "vm/typed/projection_execute.inc"

    void child(SequenceFrame& f, const Instruction& ins, const Edge& edge, uint32_t depth) {
        if (depth < 2) f.fail(7, "sequence call depth limit");
        const auto& method = *edge.method;
        if (edge.op == Operation::QueueNew || edge.op == Operation::QueueCall) {
            queue_child(f, edge, depth);
            return;
        }
        if (edge.op == Operation::NewClosure) {
            new_closure(f, edge, depth);
            return;
        }
        if (edge.op == Operation::ListCall || edge.op == Operation::ListConstruct) {
            list_child(f, edge, depth);
            return;
        }
        if (edge.op == Operation::ProjectedCall || edge.op == Operation::NewIterator ||
            edge.op == Operation::NewSmallIterator) {
            projected_child(f, edge, depth);
            return;
        }
        if (edge.op == Operation::ListIndex) {
            list_index(f, ins, edge, depth);
            return;
        }
        if (edge.op == Operation::ArraySearch || edge.op == Operation::ListContains ||
            edge.op == Operation::SpanHelpersIndex) {
            f.require(graph.contains_plan && input.list_store && input.array_store);
            interp::Options options;
            options.budget = fuel;
            options.max_depth = depth - 1;
            LinkedListItem::Trace trace;
            interp::Result result{};
            const LinkedListItem* plan_item = nullptr;
            if (edge.op == Operation::ArraySearch) {
                const auto count = f.i4();
                const auto start = f.i4();
                const auto value = static_cast<uint32_t>(f.i4());
                f.require(f.pop(Tag::Source).bits != 0 && input.array_id != 0);
                plan_item = graph.contains_plan->array_index_of.get();
                result = plan_item->execute_search(*input.list_store, *input.array_store, input.array_id,
                                                   value, start, count, options, audit ? &trace : nullptr);
            } else if (edge.op == Operation::ListContains) {
                const auto value = static_cast<uint32_t>(f.i4());
                f.require(f.pop(Tag::Source).bits != 0 && input.list.identity != 0);
                plan_item = graph.contains_plan->list_contains.get();
                result = plan_item->execute_search(*input.list_store, *input.array_store, input.list.identity,
                                                   value, 0, 0, options, audit ? &trace : nullptr);
            } else {
                const auto count = f.i4();
                const auto value = static_cast<uint32_t>(f.i4());
                const auto offset = static_cast<uint32_t>(f.pop(Tag::Address).bits);
                plan_item = graph.contains_plan->array_index_of.get();
                const bool is_list = input.source == SpanSource::List;
                result = plan_item->execute_span_index_of(
                    is_list ? input.list_store : nullptr, is_list ? nullptr : input.array_store,
                    is_list ? input.list.identity : input.array_id, offset, value, count, options,
                    audit ? &trace : nullptr);
            }
            f.require(result.steps <= fuel);
            fuel -= result.steps;
            if (audit) {
                const auto& image = plan_item->image();
                for (size_t i = 0; i < trace.used; ++i) {
                    const auto& ev = trace.at(i);
                    audit(image, *ev.caller, ev.site->il, ev.site->operand, image, *ev.callee, ev.event);
                }
            }
            if (result.status) {
                const ir::Error error{result.status, result.method ? result.method->token : method.token,
                                      result.il_offset, result.reason, result.image ? result.image : &plan_item->image(),
                                      &f.image, f.method.token, ins.il};
                if (error.status != 6) throw error;
                raise({error, {}});
            }
            f.number(result.value);
            return;
        }
        if (edge.op == Operation::DefaultComparer || edge.op == Operation::ComparerEquals) {
            f.require(graph.contains_plan && input.caller_plan && input.array_statics);
            LinkedTimeDefault::Trace nested;
            if (edge.op == Operation::DefaultComparer) {
                const auto& getter = *graph.contains_plan->default_comparer;
                const auto identity = getter.type().token + 1u;
                auto& field = input.array_statics->field(getter.image(), getter.field_key());
                f.require(!field.id || (field.kind == Kind::IntComparer && field.id == identity));
                getter.invoke(*input.caller_plan, field.id != 0, fuel, depth - 1, audit ? &nested : nullptr);
                if (audit) {
                    for (const auto& ev : nested)
                        audit(getter.image(), *ev.caller, ev.site->il, ev.site->operand,
                              getter.image(), *ev.callee, ev.kind);
                }
                field.id = identity;
                field.kind = Kind::IntComparer;
                f.push({Tag::Comparer, identity});
            } else {
                const auto y = static_cast<uint32_t>(f.i4());
                const auto x = static_cast<uint32_t>(f.i4());
                f.require(f.pop(Tag::Comparer).bits != 0);
                const auto& eq = *graph.contains_plan->comparer_equals;
                const auto ans = eq.apply_scalar(*input.caller_plan, {x, y}, fuel, depth - 1,
                                                 audit ? &nested : nullptr);
                if (audit) {
                    for (const auto& ev : nested)
                        audit(eq.image(), *ev.caller, ev.site->il, ev.site->operand,
                              eq.image(), *ev.callee, ev.kind);
                }
                f.number(ans != 0);
            }
            return;
        }
        if (edge.op == Operation::TruncateU32) {
            f.require(graph.contains_plan && graph.contains_plan->truncate_u32);
            interp::Options options;
            options.budget = fuel;
            options.max_depth = depth - 1;
            uint64_t converted = 0;
            const auto result = graph.contains_plan->truncate_u32->execute_bits(
                E::I4, f.pop(Tag::Integer).bits, converted, options);
            f.require(result.steps <= fuel && !result.status);
            fuel -= result.steps;
            f.push({Tag::Integer, static_cast<uint32_t>(converted)});
            return;
        }
        if (edge.op == Operation::ValueTypeQuery) {
            f.require(edge.local);
            if (ins.op == 0x73) {
                const auto ptr = f.pop(Tag::Native);
                Slot created{Tag::NativeHandle};
                const auto res = run(*edge.local, {{{Tag::NativeHandleAddress}, ptr}}, depth - 1, &created);
                f.require(res.kind == Tag::Empty);
                f.push(created);
                return;
            }
            const bool instance = !(method.flags & 0x10u);
            std::array<Slot, 4> args{};
            for (auto i = method.parameter_count; i; --i) args[i - (instance ? 0u : 1u)] = f.take();
            if (instance) {
                auto rec = f.take();
                if (rec.kind == Tag::Local) {
                    const auto& loc = f.local(rec.bits);
                    f.require(loc.kind == Tag::NativeHandle);
                    rec = {Tag::NativeHandleAddress, loc.bits};
                }
                args[0] = rec;
            }
            const auto res = run(*edge.local, args, depth - 1);
            if (res.kind != Tag::Empty) f.push(res);
            return;
        }
        if (edge.op == Operation::MathMin) {
            const auto b = f.pop(Tag::Integer);
            const auto a = f.pop(Tag::Integer);
            const auto res = run(*edge.local, {{a, b}}, depth - 1);
            f.require(res.kind == Tag::Integer);
            f.push(res);
            return;
        }
        if (edge.op == Operation::SpanSlice) {
            const auto count = f.pop(Tag::Integer);
            const auto start = f.pop(Tag::Integer);
            const auto& sp = f.destination();
            f.require(sp.kind == Tag::Span);
            Slot addr{Tag::SpanAddress, sp.bits};
            addr.lanes[0] = sp.lanes[0];
            const auto res = run(*edge.local, {{addr, start, count}}, depth - 1);
            f.require(res.kind == Tag::Span);
            f.push(res);
            return;
        }
        if (edge.op == Operation::SpanSliceCtor) {
            const auto count = f.pop(Tag::Integer);
            const auto ref = f.pop(Tag::Address);
            Slot created{Tag::Span};
            const auto res = run(*edge.local, {{{Tag::SpanAddress}, ref, count}}, depth - 1, &created);
            f.require(res.kind == Tag::Empty && created.present);
            f.push(created);
            return;
        }
        if (edge.op == Operation::SpanIndexOf) {
            const auto cmp = f.take();
            const auto val = f.pop(Tag::Integer);
            const auto sp = f.pop(Tag::Span);
            const auto res = run(*edge.local, {{sp, val, cmp}}, depth - 1);
            f.require(res.kind == Tag::Integer);
            f.push(res);
            return;
        }
        if (edge.op == Operation::ContainsOverride) {
            const auto val = f.pop(Tag::Integer);
            const auto obj = f.take();
            f.require(edge.local && (obj.kind == Tag::Iterator || obj.kind == Tag::Source) && obj.bits != 0);
            const auto res = run(*edge.local, {{obj, val}}, depth - 1);
            f.require(res.kind == Tag::Integer);
            f.push(res);
            return;
        }
        if (edge.op == Operation::ListEnumeratorDispose) {
            const auto loc = f.pop(Tag::Local).bits;
            f.require(f.local(loc).kind == Tag::ListValue && edge.local);
            const auto res = run(*edge.local, {{{Tag::ListAddress, 0}}}, depth - 1);
            f.require(res.kind == Tag::Empty);
            return;
        }
        if (edge.op == Operation::SkipTakeHelper) {
            f.require(edge.local);
            const bool instance = !(method.flags & 0x10u);
            std::array<Slot, 4> args{};
            for (auto i = method.parameter_count; i; --i) args[i - (instance ? 0u : 1u)] = f.take();
            if (instance) args[0] = f.pop(Tag::Iterator);
            const auto res = run(*edge.local, args, depth - 1);
            if (res.kind != Tag::Empty) f.push(res);
            return;
        }
        if (edge.op == Operation::SliceOverride) {
            const auto count = f.pop(Tag::Integer);
            const auto obj = f.pop(Tag::Iterator);
            f.require(edge.local && obj.bits != 0);
            const auto res = run(*edge.local, {{obj, count}}, depth - 1);
            f.push(res);
            return;
        }
        if (edge.op == Operation::NewSkipTakeList || edge.op == Operation::NewSkipTakeEnum) {
            f.require(projection && edge.local && method.parameter_count <= 4);
            std::array<Slot, 5> args{};
            for (auto i = method.parameter_count; i; --i) args[i] = f.take();
            const auto id = projection->initial.source ? 2u : 1u;
            auto& object = fields(f, id);
            f.require(!object.source);
            object.owner = edge.local->fn.owner;
            object.skip_take_list = edge.op == Operation::NewSkipTakeList;
            object.skip_take_enum = edge.op == Operation::NewSkipTakeEnum;
            object.list = input.list.identity != 0 && object.skip_take_list;
            args[0] = {Tag::Iterator, id};
            const auto res = run5(*edge.local, args, depth - 1);
            f.require(res.kind == Tag::Empty);
            f.push(args[0]);
            return;
        }
        if (edge.op == Operation::NewRange || edge.op == Operation::NewRepeat) {
            f.require(edge.local && method.parameter_count == 2);
            const auto arg2 = f.pop(Tag::Integer);
            const auto arg1 = f.pop(Tag::Integer);
            created_partition = true;
            new_partition = {edge.op == Operation::NewRepeat, 0u, 0u};
            const auto res = run(*edge.local, {{{Tag::Iterator, 5}, arg1, arg2}}, depth - 1);
            f.require(res.kind == Tag::Empty);
            f.push({Tag::Iterator, 5});
            return;
        }
        if (edge.op == Operation::EndpointOverride) {
            // Forward the wrapper's original Boolean address through the
            // virtual call. The receiver is the query, not a fresh cursor.
            f.require(projection && !projection->empty && f.found && graph.endpoint_slot &&
                      f.method.name == graph.endpoint_slot->name && edge.local && edge.local->found_output);
            const auto found = f.pop(Tag::BooleanAddress);
            auto object = f.pop(Tag::Iterator);
            f.require(object.bits == 1 && f.found->kind == Tag::Empty);
            if (projection->initial.small) {
                // The inherited body forwards this as an IEnumerable<T>.
                f.require(edge.method == graph.endpoint_slot && edge.local->fn.method == edge.method &&
                          f.method.name == "TryGetLast");
                object.kind = Tag::Source;
            } else f.require(edge.local->fn.owner == projection->initial.owner);
            const auto result = run(*edge.local, {{object, found}}, depth - 1, nullptr, f.found);
            f.require(f.found->kind == Tag::Integer && result.kind == Tag::Integer);
            f.push(result);
            return;
        }
        if (edge.op == Operation::FilterSpan) {
            f.require(graph.filter_span && projection && projection->initial.list && bound_list() &&
                      input.borrow && !borrowed() && f.pop(Tag::Source).bits == 1);
            const Activation active(input, graph.filter_span->function());
            view = &input.borrow(SpanSource::List);
            f.require(view->get && view->element_size == 4 && view->length <= INT32_MAX);
            f.push({Tag::Span, view->length});
            return;
        }
        if (edge.op == Operation::SpanConvert) {
            f.require((in_endpoint_override(f) || in_contains_override(f)) && edge.local && ins.op == 0x28);
            const auto arg = f.pop(projection->initial.list ? Tag::Span : Tag::Source);
            const auto value = run(*edge.local, {{arg}}, depth - 1);
            f.require(value.kind == Tag::Span && view && value.bits == length());
            f.push(value);
            return;
        }
        if (edge.op == Operation::SpanConstruct) {
            f.require(edge.local && ins.op == 0x73 && projection);
            const bool list = projection->initial.list;
            const auto count = list ? f.pop(Tag::Integer) : Slot{};
            const auto source = f.pop(list ? Tag::Address : Tag::Source);
            Slot value{Tag::Span};
            const auto result = run(*edge.local, {{{Tag::SpanAddress}, source, count}}, depth - 1, &value);
            f.require(result.kind == Tag::Empty && value.present && view && value.bits == length());
            f.push(value);
            return;
        }
        if (edge.op == Operation::SpanRead) {
            f.require(view && edge.local && edge.local->fn.origin == &graph.core.image);
            const auto item = method.parameter_count != 0;
            const auto index = item ? f.pop(Tag::Integer) : Slot{};
            // The reverse loop takes the address of its span argument.
            // Forward scans address a local copy instead.
            if (graph.span_endpoint && graph.span_endpoint->fn.method == &f.method && f.method.name == "TryGetLast") {
                f.require(f.pop(Tag::SpanAddress).bits == length());
            } else {
                const auto& span = f.destination();
                f.require(span.kind == Tag::Span && span.bits == length());
            }
            const auto result = run(*edge.local, {{{Tag::SpanAddress}, index}}, depth - 1);
            f.require(result.kind == (item ? Tag::Address : Tag::Integer));
            f.push(result);
            return;
        }
        if (edge.op == Operation::IndexGetter) {
            const auto value = run(*edge.local, {{f.pop(Tag::IndexAddress)}}, depth - 1);
            f.require(value.kind == Tag::Integer);
            f.push(value);
            return;
        }
        if (edge.op == Operation::IndexedCall) {
            std::array<Slot, 4> arguments{};
            if (method.parameter_count) arguments[1] = f.pop(Tag::Integer);
            arguments[0] = f.take();
            f.require((arguments[0].kind == Tag::Source || arguments[0].kind == Tag::Iterator) && arguments[0].bits);
            const auto value = run(*edge.local, arguments, depth - 1);
            f.require(value.kind == Tag::Integer);
            f.push(value);
            return;
        }
        if (edge.op == Operation::OptionalBody) {
            const bool construct = ins.op == 0x73;
            const auto payload = payload_tag(*edge.local);
            Slot created{payload == Tag::Real ? Tag::OptionalReal : Tag::Optional};
            auto& receiver = construct ? created : f.destination();
            f.require(receiver.kind == created.kind);
            std::array<Slot, 4> arguments{{{Tag::Receiver}, {}}};
            if (construct) arguments[1] = f.pop(payload);
            const auto result = run(*edge.local, arguments, depth - 1, &receiver);
            f.require(construct ? result.kind == Tag::Empty : result.kind != Tag::Empty);
            f.push(construct ? created : result);
            return;
        }
        if (edge.op == Operation::Local) {
            std::array<Slot, 4> arguments{};
            for (auto i = method.parameter_count; i; --i) arguments[i - 1] = f.take();
            Slot* output = nullptr;
            if (edge.local->count_output || edge.local->element_output) {
                auto& address = arguments.at(method.parameter_count - 1);
                f.require(address.kind == Tag::Local && !f.found);
                output = &f.local(address.bits);
                f.require(output->kind == Tag::Empty);
                address = {Tag::IntegerAddress};
            } else if (edge.local->found_output) {
                auto& address = arguments.at(method.parameter_count - 1);
                if (address.kind == Tag::BooleanAddress) {
                    // Forward only the wrapper's original Boolean address.
                    const bool fused = edge.local == graph.span_endpoint && in_endpoint_override(f) &&
                        arguments[0].kind == Tag::Span && arguments[1].kind == Tag::Predicate &&
                        arguments[2].kind == Tag::Selector && view && arguments[0].bits == length();
                    f.require(f.found &&
                              (fused || (graph.value_lookup && method.name == non_iterator_lookup(f.method.name)) ||
                               (f.method.name == "TryGetElementAt" && method.name == "TryGetElementAtNonIterator")));
                    output = f.found;
                } else {
                    f.require(address.kind == Tag::Local && !f.found);
                    output = &f.local(address.bits);
                    address = {Tag::BooleanAddress};
                }
                f.require(output->kind == Tag::Empty || output->kind == Tag::Integer);
            }
            // This borrow ends before the caller advances. Nested delegate
            // invocations receive their own independent frame and locals.
            const auto result = run(*edge.local, arguments, depth - 1, nullptr, output);
            if (output) f.require(output->kind == Tag::Integer && result.kind == Tag::Integer);
            if (result.kind != Tag::Empty) f.push(result);
            return;
        }
        if (edge.op == Operation::TrySpan) {
            auto& out = f.destination();
            f.require(f.pop(Tag::Source).bits && !borrowed());
            const auto& try_span = (graph.contains_lookup && graph.contains_plan && graph.contains_plan->skip_take_span)
                ? *graph.contains_plan->skip_take_span : *graph.span;
            // TryGetSpan observes the result of Select. An iterator has no
            // span, but Array.Empty<TResult>() supplies a zero-length span
            // even when TResult and the input array have different widths.
            const bool backing_list = graph.contains_lookup && projection && projection->initial.skip_take_list;
            const auto source = !projection || backing_list ? input.source :
                                projection->empty ? SpanSource::Array : SpanSource::Other;
            const auto borrow = [&](SpanSource owner) {
                f.require(!borrowed() && owner == source);
                if (projection && !backing_list) {
                    f.require(projection->empty && !projection->length && owner == SpanSource::Array);
                    empty_span = true;
                    return;
                }
                if (graph.wide()) {
                    f.require(static_cast<bool>(input.borrow_long));
                    long_view = &input.borrow_long(owner);
                    f.require(long_view->get && long_view->length <= INT32_MAX);
                } else {
                    f.require(static_cast<bool>(input.borrow));
                    view = &input.borrow(owner);
                    f.require(view->get && view->element_size == 4 && view->length <= INT32_MAX);
                }
            };
            const auto report = [&](const Instruction& at, const Method& service_method) {
                if (audit) audit(f.image, method, at.il, at.operand, graph.core.image, service_method, "service");
            };
            const bool ok = try_span.run(source, fuel, borrow, report);
            f.require(ok == borrowed());
            out = ok ? Slot{Tag::Span, length()} : Slot{Tag::Empty};
            f.number(ok);
            return;
        }
        if (edge.op == Operation::NumericLeaf) {
            f.require((graph.wide() || graph.extremum || graph.average) && edge.leaf);
            numeric_leaf(f, ins, *edge.leaf);
            return;
        }
        interp::Options options;
        options.budget = fuel;
        options.max_depth = depth - 1;
        interp::Result result;
        uint64_t converted = 0;
        if (edge.op == Operation::Truncate) {
            result = graph.truncation->execute_bits(graph.element_type, f.pop(number_tag()).bits, converted, options);
        } else if (edge.op == Operation::Conversion && graph.average) {
            const bool floating = edge.tag == static_cast<uint8_t>(E::R8);
            const auto& plan = floating ? graph.quotient_operand : graph.accumulator;
            f.require(plan && &plan->method() == &method);
            result = plan->execute_bits(floating ? E::I8 : graph.element_type,
                                        f.pop(floating ? Tag::Wide : number_tag()).bits, converted, options);
        } else if (edge.op == Operation::Conversion) {
            result = graph.conversion->execute_bits(graph.element_type, f.pop(number_tag()).bits, converted, options);
        } else {
            f.require(edge.scalar && method.parameter_count <= 2);
            int32_t args[2]{};
            for (auto i = method.parameter_count; i; --i) args[i - 1] = f.i4();
            result = interp::execute(*edge.scalar, args, method.parameter_count, options);
        }
        f.require(result.steps <= fuel);
        fuel -= result.steps;
        if (result.status) {
            const auto& owner = graph.core.image;
            const ir::Error error{result.status, method.token, result.il_offset, result.reason, &owner,
                                  &f.image, f.method.token, ins.il};
            if (error.status != 6) throw error;
            if (audit) audit(owner, method, error.il_offset, 0, owner, method, "throw");
            const Activation throwing(input, graph.scalar_origins.at(method.token));
            raise({error, {}});
        }
        if (edge.op == Operation::Conversion && graph.average)
            f.push({edge.tag == static_cast<uint8_t>(E::R8) ? Tag::Real : Tag::Wide, converted});
        else if (edge.op == Operation::Conversion || edge.op == Operation::Truncate)
            f.push({number_tag(), converted});
        else f.number(result.value);
    }

    void call(SequenceFrame& f, const Instruction& ins, const Edge& edge, uint32_t depth) {
        using Op = Operation;
        if (projection && !projection->empty && virtual_projection(f, ins, edge, depth)) return;
        if (!projection && input.source == SpanSource::List && &f.method == graph.direct.caller &&
            list_interface(f, ins, edge.op, depth)) return;
        if (!edge.method || edge.op == Op::Unreachable) f.fail(5, "unresolved sequence call");
        if (edge.op == Op::QueueCopy) {
            queue_copy(f, ins, depth);
            return;
        }
        if (edge.op == Op::ArrayBounds) {
            array_bounds(f, ins, edge, depth);
            return;
        }
        const bool projected = edge.op == Op::QueueNew || edge.op == Op::QueueCall ||
                               edge.op == Op::ProjectedCall || edge.op == Op::NewIterator ||
                               edge.op == Op::NewSmallIterator || edge.op == Op::ListCall ||
                               edge.op == Op::ListConstruct || edge.op == Op::NewClosure ||
                               edge.op == Op::IndexedCall || edge.op == Op::ContainsOverride ||
                               edge.op == Op::SliceOverride || edge.op == Op::SkipTakeHelper ||
                               edge.op == Op::NewSkipTakeList || edge.op == Op::NewSkipTakeEnum ||
                               edge.op == Op::NewRange || edge.op == Op::NewRepeat ||
                               edge.op == Op::SpanIndexOf || edge.op == Op::SpanSlice ||
                               edge.op == Op::SpanSliceCtor || edge.op == Op::ValueTypeQuery ||
                               edge.op == Op::MathMin || edge.op == Op::ListEnumeratorDispose;
        const bool local = edge.op == Op::Local || edge.op == Op::TrySpan || edge.op == Op::EndpointOverride;
        const auto& owner = projected ? *edge.local->fn.origin : local ? graph.linq.image : graph.core.image;
        const auto record = [&](const char* event) {
            if (audit) audit(f.image, f.method, ins.il, ins.operand, owner, *edge.method, event);
        };
        if (!local && !projected && edge.op != Op::Conversion && edge.op != Op::Truncate &&
            edge.op != Op::TruncateU32 && edge.op != Op::ArraySearch && edge.op != Op::ListContains &&
            edge.op != Op::SpanHelpersIndex && edge.op != Op::DefaultComparer && edge.op != Op::ComparerEquals &&
            edge.op != Op::Scalar && edge.op != Op::NumericLeaf && edge.op != Op::OptionalBody &&
            edge.op != Op::ListIndex && edge.op != Op::IndexGetter &&
            edge.op != Op::FilterSpan && edge.op != Op::SpanRead &&
            edge.op != Op::SpanConvert && edge.op != Op::SpanConstruct) {
            record("service");
            if (edge.op == Op::QueueLayout) {
                f.number(static_cast<int32_t>(edge.tag));
                return;
            }
            if (edge.op == Op::Invoke && invoke_closure(f, ins, depth)) return;
            if (input.callback_site) *input.callback_site = {&f.image, &f.method, &ins};
            service(f, edge.op);
            return;
        }
        record("enter");
        try {
            child(f, ins, edge, depth);
            record("return");
        } catch (...) {
            record("unwind");
            throw;
        }
    }

    Slot run(const Body& node, std::array<Slot, 4> arguments, uint32_t depth,
             Slot* receiver = nullptr, Slot* output = nullptr) {
        return run5(node, {arguments[0], arguments[1], arguments[2], arguments[3], {}}, depth, receiver, output);
    }

    Slot run5(const Body& node, std::array<Slot, 5> arguments, uint32_t depth,
              Slot* receiver = nullptr, Slot* output = nullptr) {
        const auto& fn = node.fn;
        SequenceFrame f(fn);
        f.found = output;
        if (!depth) f.fail(7, "sequence call depth limit");
        const Activation active(input, fn);
        uint32_t pc = 0, resume = 0;
        std::exception_ptr pending;
        const auto active_handler = [&]() -> const Handler* {
            for (const auto& h : fn.handlers) {
                if (pc > h.begin && pc <= h.end) return &h;
            }
            return nullptr;
        };
        const auto in_try = [&] { return active_handler() != nullptr; };
        const auto in_handler = [&]() -> const Handler* {
            for (const auto& h : fn.handlers) {
                if (pc > h.handler && pc <= h.handler_end) return &h;
            }
            return nullptr;
        };
        while (pc < fn.code.size()) {
            const auto& edge = node.edges[pc];
            const auto& ins = fn.code[pc++];
            f.il = ins.il;
            if (edge.op == Operation::Unreachable) f.fail(5, "excluded sequence branch");
            if (!fuel) f.fail(7, "sequence instruction budget");
            --fuel;
            const auto arg = ins.operand;
            const auto op = ins.op;
            if (edge.op == Operation::QueueMemory) {
                queue_memory(f, op, edge.tag);
                continue;
            }
            switch (op) {
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                f.require(arg < arguments.size() && arg < f.method.parameter_count +
                          ((f.method.flags & 0x10u) ? 0u : 1u));
                f.push(arguments[arg]);
                break;
            case 0x7b: case 0x7c: case 0x7d: {
                if (edge.op == Operation::SpanLength || edge.op == Operation::SpanReference) {
                    f.require(&f.image == &graph.core.image && view);
                    const bool size = edge.op == Operation::SpanLength;
                    if (op == 0x7d) {
                        f.require(receiver && receiver->kind == Tag::Span && receiver->present == size);
                        if (size) receiver->bits = f.pop(Tag::Integer).bits;
                        else {
                            const auto off = f.pop(Tag::Address).bits;
                            f.require(off <= length());
                            receiver->lanes[0] = static_cast<int32_t>(off);
                            receiver->present = true;
                        }
                        f.pop(Tag::SpanAddress);
                    } else {
                        f.require(op == 0x7b);
                        if (size && f.method.name == "op_Implicit") {
                            const auto sp = f.pop(Tag::Span);
                            f.require(sp.bits == length());
                            f.number(static_cast<int32_t>(length()));
                        } else {
                            const auto addr = f.pop(Tag::SpanAddress);
                            if (size) f.number(static_cast<int32_t>(addr.bits ? addr.bits : length()));
                            else f.push({Tag::Address, static_cast<uint32_t>(addr.lanes[0])});
                        }
                    }
                    break;
                }
                if (edge.op == Operation::ValueTypeField) {
                    if (edge.tag == 1) {
                        f.require(op == 0x7b);
                        f.pop(Tag::Type);
                        f.push({Tag::Native, 0x100u});  // aligned MethodTable handle (low 2 bits == 0)
                    } else if (edge.tag == 2) {
                        if (op == 0x7d) {
                            const auto ptr = f.pop(Tag::Native).bits;
                            f.pop(Tag::NativeHandleAddress);
                            f.require(receiver && receiver->kind == Tag::NativeHandle);
                            receiver->bits = ptr;
                        } else {
                            const auto addr = f.pop(Tag::NativeHandleAddress);
                            f.push({f.method.name == "AsMethodTable" ? Tag::MethodTablePtr : Tag::Native, addr.bits});
                        }
                    } else {
                        f.require(op == 0x7b && edge.tag == 3);
                        f.pop(Tag::MethodTablePtr);
                        f.push({Tag::Integer, 0x40000u});  // Int32 MethodTable value-type category
                    }
                    break;
                }
                if (edge.op == Operation::IndexField) {
                    f.require(op == 0x7b);
                    f.push({Tag::Integer, f.pop(Tag::IndexAddress).bits});
                    break;
                }
                if (edge.op == Operation::FirstField || edge.op == Operation::LimitField) {
                    if (op == 0x7d) {
                        const auto val = f.pop(Tag::Integer).bits;
                        f.require(created_partition && f.pop(Tag::Iterator).bits == 5);
                        if (edge.op == Operation::FirstField) new_partition.first = static_cast<uint32_t>(val);
                        else new_partition.end_or_count = static_cast<uint32_t>(val);
                        break;
                    }
                    const auto rec = f.take();
                    f.require(op == 0x7b && input.partition &&
                              (rec.kind == Tag::Source || rec.kind == Tag::Iterator) && rec.bits);
                    f.push({Tag::Integer, edge.op == Operation::FirstField ?
                        input.partition->first : input.partition->end_or_count});
                    break;
                }
                if ((projection || bound_list()) && !receiver) {
                    if (edge.op == Operation::CaptureFirst || edge.op == Operation::CaptureSecond)
                        capture_field(f, op, edge.op);
                    else if (&f.image == &graph.core.image) list_field(f, op, edge.op);
                    else iterator_field(f, op, edge.op);
                    break;
                }
                const auto payload = payload_tag(node);
                f.require(receiver && receiver->kind == (payload == Tag::Real ? Tag::OptionalReal : Tag::Optional) &&
                          (edge.op == Operation::Presence || edge.op == Operation::Payload));
                const bool presence = edge.op == Operation::Presence;
                if (op == 0x7b) {
                    f.pop(Tag::Receiver);
                    if (presence) f.number(receiver->present);
                    else f.push({payload, receiver->bits});
                } else {
                    const auto value = f.pop(presence ? Tag::Integer : payload);
                    f.pop(Tag::Receiver);
                    if (presence) receiver->present = value.bits != 0;
                    else receiver->bits = value.bits;
                }
                break;
            }
            case 0x10:
                f.require(arg < arguments.size() && arguments[arg].kind == Tag::Integer);
                arguments[arg] = f.pop(Tag::Integer);
                break;
            case 0x0f:
                if (arg < arguments.size() && arguments[arg].kind == Tag::IndexValue) {
                    f.push({Tag::IndexAddress, arguments[arg].bits});
                    break;
                }
                f.require(!arg && arguments[0].kind == Tag::Span);
                {
                    Slot addr{Tag::SpanAddress, arguments[0].bits};
                    addr.lanes[0] = arguments[0].lanes[0];
                    f.push(addr);
                }
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                f.push(f.local(arg)); break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                f.local(arg) = f.take(); break;
            case 0x12: f.push({Tag::Local, arg}); break;
            case 0x54: case 0x81: {
                const auto value = f.pop(Tag::Integer);
                f.pop(Tag::IntegerAddress);
                f.require((op == 0x54 ? node.count_output : node.element_output) && output);
                *output = value;
                if (graph.count_lookup && node.count_output) {
                    f.require(&node == &graph.nodes.front() && input.store_count);
                    input.store_count(static_cast<int32_t>(value.bits));
                }
                break;
            }
            case 0x52: {
                const auto value = static_cast<uint8_t>(f.i4());
                f.pop(Tag::BooleanAddress);
                f.require(node.found_output && output);
                *output = {Tag::Integer, value};
                break;
            }
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1c: case 0x1e: case 0x1f: case 0x20:
                f.number(static_cast<int32_t>(arg)); break;
            case 0x7e: case 0x80:
                if (edge.op == Operation::ResourceKeys || edge.op == Operation::ResourceManager) {
                    resource_static(f, ins, edge, depth);
                    break;
                }
                if (edge.op == Operation::SizeSwitch || edge.op == Operation::EmptyArray) {
                    projection_static(f, ins, edge, depth);
                    break;
                }
                f.require(op == 0x7e);
                [[fallthrough]];
            case 0x72: f.push({Tag::String, 0, &edge.literal}); break;
            case 0xfe15:
                if (edge.op == Operation::InitNullable) {
                    f.destination() = {Tag::OptionalReal};
                    break;
                }
                if (edge.op == Operation::SpanInit) {
                    f.require(receiver && receiver->kind == Tag::Span && !borrowed());
                    f.pop(Tag::SpanAddress);
                    *receiver = {Tag::Span};
                    break;
                }
                if (edge.op == Operation::InitElement) {
                    if (node.element_output) {
                        f.pop(Tag::IntegerAddress);
                        f.require(output != nullptr);
                        *output = {Tag::Integer};
                        break;
                    }
                    f.require(node.found_output);
                    f.destination() = {number_tag()};
                    break;
                }
                [[fallthrough]];
            case 0x14: case 0x25:
                if (op == 0x25 && (node.found_output || graph.is_slice() || graph.contains_lookup)) {
                    const auto copy = graph.is_slice() || graph.contains_lookup ? f.take() :
                        f.pop(edge.op == Operation::ArraySource ? Tag::Source : Tag::Integer);
                    f.push(copy);
                    f.push(copy);
                    break;
                }
                if (op == 0x14 && f.method.name != "Dispose" &&
                    (graph.contains_lookup || graph.is_slice())) {
                    f.push({Tag::Iterator, 0});
                    break;
                }
                if (f.method.type == "System.SR") {
                    if (op == 0x14) f.push({Tag::String});
                    else {
                        const auto manager = f.pop(Tag::Manager);
                        f.push(manager);
                        f.push(manager);
                    }
                    break;
                }
                [[fallthrough]];
            case 0x75: case 0x8d: case 0x8e: case 0xa3: case 0x69:
                if (edge.op == Operation::ContainsCollection) {
                    const auto obj = f.pop(Tag::Source);
                    const bool is_array = (!projection && input.source == SpanSource::Array) ||
                                          (projection && projection->empty);
                    const bool is_list = !projection && input.source == SpanSource::List;
                    const bool is_skip_take_list = projection && projection->initial.skip_take_list &&
                                                   !projection->initial.selector;
                    const bool ok = obj.bits && (is_array || is_list || input.partition ||
                                                 input.collection_contains || is_skip_take_list);
                    f.push({is_skip_take_list ? Tag::Iterator : Tag::Source, ok ? obj.bits : 0u});
                } else if (edge.op == Operation::ContainsIterator) {
                    const auto obj = f.pop(Tag::Source);
                    const bool ok = obj.bits && projection && !projection->empty &&
                                    !(projection->initial.skip_take_list && !projection->initial.selector);
                    f.push({Tag::Iterator, ok ? obj.bits : 0u});
                } else if (edge.op == Operation::SliceIterator) {
                    const auto obj = f.pop(Tag::Source);
                    const bool ok = obj.bits && (input.partition.has_value() || (input.upstream && !input.upstream->empty));
                    f.push({Tag::Iterator, ok ? 3u : 0u});
                } else if (edge.op == Operation::SliceList) {
                    const auto obj = f.pop(Tag::Source);
                    const bool ok = obj.bits && !input.upstream && !input.partition &&
                                    (input.source == SpanSource::Array || input.source == SpanSource::List ||
                                     (input.collection_count && input.collection_item));
                    f.push({Tag::Source, ok ? obj.bits : 0u});
                } else if (op == 0x75 && edge.op == Operation::ArraySource && graph.is_slice()) {
                    const auto obj = f.pop(Tag::Source);
                    const bool ok = obj.bits && !input.upstream && !input.partition &&
                                    input.source == SpanSource::Array;
                    f.push({Tag::Source, ok ? obj.bits : 0u});
                } else if (edge.op == Operation::EndpointIterator) {
                    const auto source = f.pop(Tag::Source);
                    f.push({Tag::Iterator, projection && !projection->empty ? source.bits : 0u});
                } else if (edge.op == Operation::ExcludedIterator || edge.op == Operation::IndexedInput) {
                    // The dispatcher excludes ordered sources. A linked filter is an
                    // iterator, except that an empty result can be Array.Empty<T>().
                    const auto object = f.pop(Tag::Source);
                    const bool array = projection ? projection->empty : input.source == SpanSource::Array;
                    const bool list = !projection && input.source == SpanSource::List;
                    // The probe tests ICollection<T>. The integer overloads
                    // separately test IList<T> before reading either slot.
                    const bool collection = node.count_input ? input.collection_count != nullptr
                                                              : input.collection_item != nullptr;
                    const bool indexed = edge.op == Operation::IndexedInput &&
                                         (array || list || input.partition || collection);
                    f.push({Tag::Source, indexed ? object.bits : 0u});
                } else projection_instruction(f, op, edge.op);
                break;
            case 0x26: f.take(); break;
            case 0xfe06:
                f.require(edge.op == Operation::FunctionTarget && edge.local && projection);
                building.target = edge.local;
                f.push({Tag::Function, edge.method->token});
                break;
            case 0xd0: f.push({Tag::Handle, edge.tag}); break;
            case 0x8c:
                if (edge.op == Operation::BoxList) {
                    f.require(bound_list() && !boxed_list && temporary.source);
                    f.pop(Tag::ListValue);
                    f.push({Tag::Cursor, 1});
                    break;
                }
                f.require(edge.tag == graph.tag());
                f.push({Tag::Box, f.pop(number_tag()).bits});
                break;
            case 0xa5:
                f.require(edge.tag == graph.tag());
                f.push({number_tag(), f.pop(Tag::Box).bits});
                break;
            case 0x6a:
                f.push({Tag::Wide, numeric_unary(op, {Kind::I32, f.pop(Tag::Integer).bits}).bits});
                break;
            case 0x6e: f.push({Tag::Wide, static_cast<uint32_t>(f.i4())}); break;
            case 0xe0: f.push({Tag::Native, f.pop(Tag::Integer).bits}); break;
            case 0xd3: f.push({Tag::Native, static_cast<uintptr_t>(f.i4())}); break;
            case 0x71:
                f.require(edge.tag == graph.tag());
                f.push({number_tag(), read(f, f.pop(Tag::Address).bits)});
                break;
            case 0x66: f.number(~f.i4()); break;
            case 0xfe1c: f.number(4); break;
            case 0x5f: {
                const auto right = f.take();
                const auto left = f.take();
                f.require(left.kind == right.kind && (left.kind == Tag::Integer || left.kind == Tag::Native));
                f.push({left.kind, left.kind == Tag::Integer
                            ? static_cast<uint32_t>(left.bits & right.bits) : (left.bits & right.bits)});
                break;
            }
            case 0xfe01: case 0xfe03: case 0xfe04: case 0xfe05: {
                if (op == 0xfe03) {
                    const auto right = f.take();
                    const auto left = f.take();
                    f.require(left.kind == right.kind && (left.kind == Tag::Integer || left.kind == Tag::Native));
                    f.number(left.kind == Tag::Native ? left.bits > right.bits :
                             static_cast<uint32_t>(left.bits) > static_cast<uint32_t>(right.bits));
                    break;
                }
                const auto right = f.i4();
                const auto left = f.i4();
                f.number(op == 0xfe01 ? left == right :
                         op == 0xfe04 ? left < right : static_cast<uint32_t>(left) < static_cast<uint32_t>(right));
                break;
            }
            case 0x58: case 0x59: case 0x5a: f.arithmetic(op); break;
            case 0x2b: case 0x38: pc = ins.target; break;
            case 0x2c: case 0x2d: case 0x39: case 0x3a: {
                const auto test = f.take();
                f.require(test.kind == Tag::Source || test.kind == Tag::Selector || test.kind == Tag::Iterator ||
                          test.kind == Tag::Predicate || test.kind == Tag::Terminal ||
                          test.kind == Tag::Integer || test.kind == Tag::Cursor || test.kind == Tag::Native ||
                          test.kind == Tag::Manager || test.kind == Tag::Comparer);
                if ((test.bits != 0) == (op == 0x2d || op == 0x3a)) pc = ins.target;
                break;
            }
            case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33:
            case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f: case 0x40: {
                if ((op == 0x31 || op == 0x3e) && !f.stack.empty() && f.stack.back().kind == Tag::Wide) {
                    const auto right = static_cast<int64_t>(f.pop(Tag::Wide).bits);
                    const auto left = static_cast<int64_t>(f.pop(Tag::Wide).bits);
                    if (left <= right) pc = ins.target;
                    break;
                }
                const auto right = f.i4();
                const auto left = f.i4();
                const bool take = (op == 0x2e || op == 0x3b) ? left == right :
                                  (op == 0x2f || op == 0x3c) ? left >= right :
                                  (op == 0x30 || op == 0x3d) ? left > right :
                                  (op == 0x31 || op == 0x3e) ? left <= right :
                                  (op == 0x33 || op == 0x40) ? left != right : left < right;
                if (take) pc = ins.target;
                break;
            }
            case 0x34: case 0x35: case 0x36: case 0x37: case 0x41: case 0x42: case 0x43: case 0x44: {
                // A span loop or Slice check can use unsigned Int32, Wide, or Native indices.
                const auto kind = !f.stack.empty() &&
                    (f.stack.back().kind == Tag::Integer || f.stack.back().kind == Tag::Wide)
                    ? f.stack.back().kind : Tag::Native;
                const auto right = f.pop(kind).bits;
                const auto left = f.pop(kind).bits;
                const bool take = (op == 0x34 || op == 0x41) ? left >= right :
                                  (op == 0x35 || op == 0x42) ? left > right :
                                  (op == 0x36 || op == 0x43) ? left <= right : left < right;
                if (take) pc = ins.target;
                break;
            }
            case 0x45: {
                const auto key = static_cast<uint32_t>(f.i4());
                if (key < ins.targets.size()) pc = ins.targets[key];
                break;
            }
            case 0xde:
                if (node.resource_catch) {
                    const auto& handler = fn.handlers.front();
                    f.require((in_try() || (pc > handler.handler && pc <= handler.handler_end)) &&
                              ins.target >= handler.handler_end);
                    f.stack.clear();
                    pc = ins.target;
                    break;
                }
                {
                    const auto* h = active_handler();
                    f.require(h && !pending);
                    f.stack.clear();
                    resume = ins.target;
                    pc = h->handler;
                }
                break;
            case 0xdc:
                {
                    const auto* h = in_handler();
                    f.require(h && pc == h->handler_end && f.stack.empty());
                    if (pending) std::rethrow_exception(pending);
                    pc = resume;
                }
                break;
            case 0x7a: {
                const auto value = f.pop(Tag::Exception);
                const char* reason = value.bits == 3 ? "System.ArgumentOutOfRangeException" :
                                     value.bits == 2 ? "System.InvalidOperationException" :
                                     value.bits ? "System.ArgumentNullException" : "System.OverflowException";
                if (audit) audit(f.image, f.method, ins.il, 0, f.image, f.method, "throw");
                if (value.bits == 2 && value.text) {
                    raise({{6, f.method.token, ins.il, reason, &f.image}, {}, *value.text});
                }
                raise({{6, f.method.token, ins.il, reason, &f.image},
                       value.text ? *value.text : std::u16string{}});
            }
            case 0xd6: case 0x28: case 0x6f: case 0x73:
                try {
                    if (op == 0xd6) checked_add(f);
                    else if (edge.op == Operation::ContainsCollectionDispatch) {
                        const auto& plan = *graph.contains_plan;
                        if (input.collection_contains) {
                            Edge slot{Operation::ContainsCollectionUser, edge.method};
                            call(f, ins, slot, depth);
                        } else if (projection && projection->initial.skip_take_list && !projection->initial.selector) {
                            if (!plan.skip_take_list_contains)
                                f.fail(5, "missing SkipTake Contains dependency");
                            Edge slot{Operation::ContainsOverride, plan.skip_take_list_contains->fn.method,
                                      plan.skip_take_list_contains};
                            call(f, ins, slot, depth);
                        } else if (input.partition) {
                            const auto* body = input.partition->repeat ? plan.repeat_contains : plan.range_contains;
                            Edge slot{Operation::ContainsOverride, body->fn.method, body};
                            call(f, ins, slot, depth);
                        } else if (!projection && input.source == SpanSource::List) {
                            Edge slot{Operation::ListContains, &plan.list_contains->target()};
                            call(f, ins, slot, depth);
                        } else {
                            Edge slot{Operation::ContainsOverride, plan.sz_contains->fn.method, plan.sz_contains};
                            call(f, ins, slot, depth);
                        }
                    } else if (edge.op == Operation::ContainsIteratorDispatch) {
                        f.require(projection && !projection->empty && graph.contains_plan);
                        const auto target = graph.contains_plan->overrides.find(projection->initial.owner);
                        f.require(target != graph.contains_plan->overrides.end());
                        if (!target->second.local)
                            f.fail(5, projection->initial.predicate && projection->initial.selector
                                          ? "missing filter span dependency" : "missing List Contains dependency");
                        call(f, ins, target->second, depth);
                    } else if (edge.op == Operation::SliceDispatch) {
                        f.require(graph.slice_plan != nullptr);
                        uint32_t owner_tok = 0;
                        if (input.partition) {
                            const auto enumerable = graph.linq.owners.at(graph.nodes.front().fn.method->token);
                            owner_tok = nested_iterator(graph.linq, enumerable,
                                                        input.partition->repeat ? "RepeatIterator`1" : "RangeIterator`1");
                        } else {
                            f.require(input.upstream != nullptr);
                            owner_tok = input.upstream->initial.owner;
                        }
                        const auto target = graph.slice_plan->overrides.find(owner_tok);
                        f.require(target != graph.slice_plan->overrides.end() && target->second.local);
                        call(f, ins, target->second, depth);
                    } else if (edge.op == Operation::IndexDispatch && input.collection_count) {
                        const auto& idx = (projection && !graph.indexes) ? *projection->program->indexes : *graph.indexes;
                        const auto& accessor = edge.tag ? idx.item : idx.count;
                        f.require(edge.method == accessor.declaration &&
                                  (node.count_input ? !edge.tag : input.collection_item != nullptr));
                        Edge slot;
                        slot.op = edge.tag ? Operation::CollectionItem : Operation::CollectionCount;
                        slot.method = edge.method;
                        call(f, ins, slot, depth);
                    } else if (edge.op == Operation::IndexDispatch) {
                        const auto& idx = (projection && !graph.indexes) ? *projection->program->indexes : *graph.indexes;
                        const auto& slots = edge.tag ? idx.item : idx.count;
                        const auto& actual = (!projection || projection->initial.skip_take_list) &&
                            input.source == SpanSource::List ? slots.list :
                            !input.partition ? slots.array :
                            input.partition->repeat ? slots.repeat : slots.range;
                        call(f, ins, actual, depth);
                    } else if (edge.op == Operation::EndpointDispatch) {
                        f.require(projection && !projection->empty && !input.upstream &&
                                  edge.method == graph.endpoint_slot);
                        const auto target = graph.iterator.overrides.find(projection->initial.owner);
                        f.require(target != graph.iterator.overrides.end() &&
                                  target->second.op == Op::EndpointOverride);
                        call(f, ins, target->second, depth);
                    } else if (edge.op == Operation::IteratorOverride) {
                        f.require(input.upstream != nullptr);
                        const auto target = graph.iterator.overrides.find(input.upstream->initial.owner);
                        f.require(target != graph.iterator.overrides.end());
                        call(f, ins, target->second, depth);
                    } else call(f, ins, edge, depth);
                } catch (const StorageError& error) {
                    if (!in_try()) throw;
                    if (!node.resource_catch) {
                        pending = std::current_exception();
                    } else {
                        if (edge.op != Operation::GetString || error.status != 6 || !error.reason ||
                            std::string_view(error.reason) != "System.Resources.MissingManifestResourceException")
                            throw;
                        if (audit) audit(f.image, f.method, ins.il, 0, f.image, f.method, "throw");
                        f.stack.clear();
                        f.push({Tag::Exception});
                        pc = fn.handlers.front().handler;
                    }
                } catch (const ir::Error& error) {
                    if (node.resource_catch || error.status != 6 || !in_try()) throw;
                    pending = std::current_exception();
                } catch (const std::bad_alloc&) {
                    throw;
                } catch (...) {
                    if (node.resource_catch || !in_try()) throw;
                    pending = std::current_exception();
                }
                if (pending && in_try()) {
                    f.stack.clear();
                    pc = active_handler()->handler;
                }
                break;
            case 0x2a:
                f.require(f.stack.size() <= 1 && !pending && !in_try());
                return f.stack.empty() ? Slot{} : f.take();
            default: f.fail(5, "unsupported closed instruction");
            }
        }
        f.fail(3, "sequence method fell through");
    }
};

uint32_t LinkedListCursor::invoke(uint32_t operation, Fields& fields, const SequenceInput& input,
                                  uint64_t& fuel, uint32_t depth, LinkedSequence::Audit audit) const {
    const auto& body = graph_->cursor_body(operation);
    const bool open = &body == graph_->direct.open;
    const bool dispose = &body == graph_->direct.dispose;
    const auto fail = [&] {
        throw ir::Error{3, body.fn.method->token, 0, "invalid list value cursor", body.fn.origin};
    };
    if (input.source != SpanSource::List || input.projection || input.upstream ||
        !input.list.count || !input.list.version || !input.list.item ||
        (!open && fields.source != (input.list.identity != 0))) fail();
    LinkedSequence::Run runner{*graph_, input, fuel, audit, nullptr, nullptr, {}, {}, {}};
    if (!open) runner.temporary = fields;
    const Slot receiver = open ? Slot{Tag::Source, input.list.identity} : Slot{Tag::ListAddress};
    const auto result = runner.run(body, {{receiver}}, depth);
    if (result.kind != (open ? Tag::ListValue : dispose ? Tag::Empty : Tag::Integer) ||
        runner.temporary.source != (input.list.identity != 0)) fail();
    fields = runner.temporary;
    return static_cast<uint32_t>(result.bits);
}

LinkedSequence::LinkedSequence(const ManagedCalls* registry, const Image& source, uint32_t member,
                               const Module& linq, const Method& root, const Module& core,
                               const metadata::AssemblyCatalog& catalog, ProjectionElement projected)
    : registry_(registry), source_(&source), member_(member),
      graph_(std::make_shared<Graph>(linq, root, core, catalog, projected)) {}

const Method& LinkedSequence::entry() const noexcept { return *graph_->nodes.front().fn.method; }
const Image& LinkedSequence::image() const noexcept { return graph_->linq.image; }
size_t LinkedSequence::bytes() const noexcept { return graph_->cost; }

bool LinkedSequence::matches(const ManagedCalls* registry, const Image& source, uint32_t member) const noexcept {
    return registry == registry_ && &source == source_ && member == member_;
}

bool LinkedSequence::wide() const noexcept { return graph_->wide() || graph_->long_count; }
bool LinkedSequence::returns_double() const noexcept { return graph_->average || floating_selector() == Kind::F64; }
Kind LinkedSequence::floating_selector() const noexcept { return graph_->floating_selector(); }
bool LinkedSequence::has_selector() const noexcept { return graph_->selector; }
Kind LinkedSequence::index_kind() const noexcept { return graph_->index_kind; }
bool LinkedSequence::counts() const noexcept { return graph_->count_lookup; }
bool LinkedSequence::checks_presence() const noexcept { return graph_->nodes.front().any_input; }
bool LinkedSequence::long_count() const noexcept { return graph_->long_count; }
bool LinkedSequence::writes_count() const noexcept { return graph_->nodes.front().count_output; }
bool LinkedSequence::takes_default() const noexcept {
    return graph_->value_lookup ? entry().parameter_count == 2 : entry().parameter_count == 3;
}
bool LinkedSequence::uses_statics() const noexcept {
    return projects() || graph_->resource_statics || graph_->size_switch || graph_->tail != nullptr;
}
bool LinkedSequence::indexed() const noexcept { return graph_->indexes != nullptr; }
bool LinkedSequence::is_contains() const noexcept { return graph_->contains_lookup; }
bool LinkedSequence::is_skip() const noexcept { return graph_->skip_op; }
bool LinkedSequence::is_take() const noexcept { return graph_->take_op; }
bool LinkedSequence::is_slice() const noexcept { return graph_->is_slice(); }
bool LinkedSequence::projection_empty(const SequenceProjection& result) noexcept { return result.empty; }
bool LinkedSequence::projection_passthrough(const SequenceProjection& result) noexcept { return result.passthrough; }
bool LinkedSequence::projection_skip_take_list(const SequenceProjection& result) noexcept {
    return result.initial.skip_take_list;
}
bool LinkedSequence::projection_partition(const SequenceProjection& result, SequencePartition& out) noexcept {
    if (!result.partition_returned) return false;
    out = result.created_partition;
    return true;
}

bool LinkedSequence::accepts_contains(const SequenceProjection& source) const noexcept {
    const auto& prior = source.program;
    if (!graph_->contains_lookup || !graph_->contains_plan || !prior || !prior->projects ||
        prior->wide() || prior->nullable || source.registry != registry_ || &prior->linq.image != &image())
        return false;
    const auto& fields = source.initial;
    if (source.empty) return !source.list_id && !source.length;
    if (!fields.source) return false;
    if (fields.skip_take_list && !fields.selector) return true;
    if (fields.small) return prior->iterator.small_move && fields.owner == prior->iterator.small_move->fn.owner;
    return graph_->contains_plan->overrides.count(fields.owner) != 0;
}

bool LinkedSequence::accepts_slice(const SequenceProjection& source) const noexcept {
    const auto& prior = source.program;
    if (!graph_->is_slice() || !graph_->slice_plan || !prior || !prior->projects ||
        prior->wide() || prior->nullable || source.registry != registry_ || &prior->linq.image != &image())
        return false;
    if (source.empty) return true;
    return source.initial.source && graph_->slice_plan->overrides.count(source.initial.owner) != 0;
}

uint64_t LinkedSequence::invoke_bits(const SequenceInput& input, uint64_t& fuel, uint32_t depth, Audit audit) const {
    if (nullable()) throw ir::Error{3, entry().token, 0, "expected non-nullable sequence", &image()};
    return invoke_optional(input, fuel, depth, audit).value();
}

bool LinkedSequence::nullable() const noexcept { return graph_->nullable; }
bool LinkedSequence::projects() const noexcept { return graph_->projects; }

bool LinkedSequence::has_predicate() const noexcept { return graph_->predicate; }

bool LinkedSequence::accepts_first(const SequenceProjection& source) const noexcept {
    const auto& prior = source.program;
    // Last has the same verified receiver contract as First, but does
    // not consult IsSizeOptimized before testing Iterator<T>.
    if (!graph_->endpoint_slot || !graph_->value_lookup || !prior || !prior->projects ||
        prior->wide() || prior->nullable || source.registry != registry_ || &prior->linq.image != &image())
        return false;
    const auto& fields = source.initial;
    if (source.empty) return !source.list_id && !source.length;
    if (!fields.source || (prior->predicate ? !fields.predicate || fields.selector : !fields.selector))
        return false;
    if (fields.small)
        return prior->iterator.small_move && fields.owner == prior->iterator.small_move->fn.owner &&
               (graph_->size_switch || graph_->iterator.overrides.count(fields.owner));
    return graph_->iterator.overrides.count(fields.owner) != 0;
}

bool LinkedSequence::single_lookup() const noexcept {
    return graph_->value_lookup && lookup_helper(entry().name) == "TryGetSingle";
}

bool LinkedSequence::accepts_single(const SequenceProjection& source) const noexcept {
    const auto& prior = source.program;
    if (!single_lookup() || !prior || !prior->projects || prior->wide() || prior->nullable ||
        source.registry != registry_ || &prior->linq.image != &image())
        return false;
    const auto& fields = source.initial;
    if (source.empty) return !source.list_id && !source.length;
    if (!fields.source || (prior->predicate ? !fields.predicate || fields.selector : !fields.selector))
        return false;
    if (fields.small) return prior->iterator.small_move && fields.owner == prior->iterator.small_move->fn.owner;
    return true;
}

SpanView LinkedSequence::list_filter_span(IntLists& lists, uint32_t id, uint64_t& fuel) const {
    if (!id || !graph_->filter_span) throw ir::Error{3, entry().token, 0, "invalid filter list", &image()};
    return graph_->filter_span->execute(lists, id, fuel);
}

bool LinkedSequence::accepts_filter(const SequenceProjection& source) const noexcept {
    const auto& prior = source.program;
    if (!projects() || !prior || !prior->projects || prior->wide() || prior->nullable ||
        source.registry != registry_ || &prior->linq.image != &image())
        return false;
    if (graph_->is_slice()) return accepts_slice(source);
    const auto& fields = source.initial;
    if (source.empty) return true;
    if (!fields.source || !graph_->iterator.overrides.count(fields.owner)) return false;
    if (!fields.small) return true;
    const auto* move = prior->iterator.small_move;
    return has_predicate() && prior->predicate && fields.predicate && !fields.selector &&
           !fields.list && !fields.nested && move && fields.owner == move->fn.owner;
}

std::shared_ptr<SequenceProjection> LinkedSequence::project(const SequenceInput& input, uint64_t& fuel,
                                                            uint32_t depth, Audit audit) const {
    if (graph_->is_slice()) {
        const bool user_list = input.collection_count && input.collection_item;
        const bool user_enum = !user_list && static_cast<bool>(input.enumerate) &&
                               input.source == SpanSource::Other && !input.partition && !input.upstream;
        if (!input.argument.has_value() || input.projection ||
            (input.upstream && (!accepts_slice(*input.upstream) || input.is_null ||
                                !input.upstream->matches_callbacks(input) ||
                                !input.upstream->matches_source(input))) ||
            (!input.upstream && !input.partition && !input.is_null &&
             input.source != SpanSource::Array && input.source != SpanSource::List && !user_list && !user_enum))
            throw ir::Error{3, entry().token, 0, "wrong slice source", &image()};
        auto result = std::make_shared<SequenceProjection>();
        result->program = graph_;
        result->registry = registry_;
        if (input.upstream) {
            result->length = input.upstream->length;
            result->list_id = input.upstream->list_id;
            result->user_source = input.upstream->user_source;
            result->user_list = input.upstream->user_list;
            result->closures = input.upstream->closures;
            result->predicates = input.upstream->predicates;
        } else {
            result->length = input.array_length;
            result->list_id = input.list.identity;
            result->user_source = user_list || user_enum;
            result->user_list = user_list;
        }
        Run runner{*graph_, input, fuel, audit, nullptr, nullptr, {}, {}, {}};
        runner.projection = result.get();
        const auto answer = runner.run(graph_->nodes.front(),
            {{{Tag::Source, input.is_null ? 0u : 1u}, {Tag::Integer, static_cast<uint32_t>(*input.argument)}}}, depth);
        if (answer.kind == Tag::EmptyArray) {
            result->empty = true;
            return result;
        }
        if ((answer.kind == Tag::Iterator && answer.bits == 3) ||
            (answer.kind == Tag::Source && answer.bits == 1)) {
            result->passthrough = true;
            return result;
        }
        if (answer.kind == Tag::Iterator && answer.bits == 5 && runner.created_partition) {
            result->partition_returned = true;
            result->created_partition = runner.new_partition;
            return result;
        }
        const auto& fields = result->initial;
        if (answer.kind != Tag::Iterator || answer.bits != 1 || !fields.source ||
            (!fields.skip_take_list && !fields.skip_take_enum))
            throw ir::Error{3, entry().token, 0, "invalid slice result", &image()};
        if (fields.skip_take_enum && fields.nested && input.upstream)
            result->upstream = fields.fused_upstream ? input.upstream->upstream : input.upstream;
        return result;
    }
    if (!projects() || input.projection ||
        (input.upstream ? !accepts_filter(*input.upstream) || input.is_null ||
                          (input.upstream->initial.small &&
                           (!input.statics || !input.statics->size_optimized.value_or(false))) ||
                          !input.upstream->matches_callbacks(input) ||
                          !input.upstream->matches_source(input)
                        : !input.is_null && input.source != SpanSource::Array && input.source != SpanSource::List))
        throw ir::Error{3, entry().token, 0, "wrong projection source", &image()};
    auto result = std::make_shared<SequenceProjection>();
    result->program = graph_;
    result->registry = registry_;
    result->length = input.array_length;
    result->list_id = input.list.identity;
    if (input.upstream) {
        result->user_source = input.upstream->user_source;
        result->user_list = input.upstream->user_list;
    }
    if (!input.upstream && !input.is_null && ((input.source == SpanSource::List) != (result->list_id != 0) ||
        (result->list_id && !result->matches_source(input))))
        throw ir::Error{3, entry().token, 0, "wrong projection list", &image()};
    if (input.upstream) {
        result->closures = input.upstream->closures;
        result->predicates = input.upstream->predicates;
    }
    result->predicates.push_back(has_predicate());
    Run runner{*graph_, input, fuel, audit, nullptr, nullptr, {}, {}, {}};
    runner.projection = result.get();
    const auto ordinal = result->predicates.size();
    const auto fn = has_predicate() ? Slot{Tag::Predicate, input.predicate ? ordinal : 0u}
                                    : Slot{Tag::Selector, input.optional_selector ? ordinal : 0u};
    const auto answer = runner.run(graph_->nodes.front(), {{{Tag::Source, input.is_null ? 0u : 1u}, fn}}, depth);
    result->empty = answer.kind == Tag::EmptyArray;
    const auto& fields = result->initial;
    // Where on a projection wraps that exact receiver. Overrides that
    // combine operators preserve the receiver's source, including a wrapper's
    // own predecessor. The original constructor determines the concrete class.
    const auto parent = input.upstream.get();
    if (parent && parent->initial.small && (!fields.small || fields.owner != parent->initial.owner))
        throw ir::Error{3, entry().token, 0, "wrong compact Where result", &image()};
    const bool wraps = has_predicate() && parent &&
                       (parent->initial.selector || parent->initial.skip_take_list || parent->initial.skip_take_enum);
    if (parent) result->upstream = wraps ? input.upstream : parent->upstream;
    const bool filter = has_predicate() || (parent && parent->initial.predicate);
    if (result->empty ? input.array_length != 0 || result->list_id != 0 : answer.kind != Tag::Iterator ||
        answer.bits != 1 || !fields.source || bool(fields.selector) == has_predicate() ||
        fields.nested != bool(result->upstream) || bool(fields.predicate) != filter ||
        fields.list != (result->list_id && !fields.small && !fields.nested))
        throw ir::Error{3, entry().token, 0, "invalid projection result", &image()};
    return result;
}

OptionalInteger LinkedSequence::invoke_optional(const SequenceInput& input, uint64_t& fuel,
                                                 uint32_t depth, Audit audit) const {
    Run runner{*graph_, input, fuel, audit, nullptr, nullptr, {}, {}, {}};
    if (projects()) throw ir::Error{3, entry().token, 0, "projection requires an iterator result", &image()};
    if (input.projection) {
        const auto& program = input.projection->program;
        // A terminal selector receives Int32 from the upstream iterator,
        // independent of the width of its own return value.
        const bool wide_input = graph_->wide() && !has_selector();
        const bool nullable_input = nullable() && !has_selector();
        if ((has_selector() && nullable() && !returns_double()) ||
            !program || !program->projects || program->wide() != wide_input ||
            program->nullable != nullable_input ||
            input.projection->registry != registry_ || &program->linq.image != &image() ||
            !input.projection->matches_source(input) || input.is_null ||
            !input.projection->matches_callbacks(input, wide_input || nullable_input))
            throw ir::Error{3, entry().token, 0, "wrong sequence projection", &image()};
        runner.projection = input.projection.get();
    }
    const bool projected = nullable() || graph_->wide() || floating_selector() != Kind::Void;
    const bool has_delegate = projected ? static_cast<bool>(input.optional_selector) : static_cast<bool>(input.selector);
    if (writes_count() != static_cast<bool>(input.store_count) ||
        (counts() && (input.collection_item || input.projection || input.upstream ||
                      (input.partition && (!checks_presence() || input.is_null || input.list.identity ||
                                           input.source != SpanSource::Other)) ||
                      (!input.is_null && !input.partition && input.source == SpanSource::Other &&
                       !input.collection_count && !input.enumerate))))
        throw ir::Error{3, entry().token, 0, "invalid sequence count input", &image()};
    if (input.collection_item && (!input.collection_count || input.enumerate))
        throw ir::Error{3, entry().token, 0, "invalid list accessors", &image()};
    if (input.collection_count && (input.is_null || input.partition ||
        input.source != SpanSource::Other || input.list.identity ||
        (!counts() && !is_contains() && !input.projection &&
         ((index_kind() == Kind::Void && !single_lookup()) ||
          (single_lookup() ? !input.collection_item || input.enumerate
                           : !input.enumerate && !input.collection_item)))))
        throw ir::Error{3, entry().token, 0, "invalid collection cursor", &image()};
    if (input.argument.has_value() != is_contains())
        throw ir::Error{3, entry().token, 0, "invalid sequence value argument", &image()};
    if (is_contains() && input.projection && (!accepts_contains(*input.projection) || !input.statics ||
        (input.projection->initial.small && !input.statics->size_optimized.value_or(false))))
        throw ir::Error{3, entry().token, 0, "unexpected Contains iterator", &image()};
    if (input.index.has_value() != (index_kind() != Kind::Void) ||
        (index_kind() == Kind::IndexValue && !input.is_null && !input.partition &&
         input.source != SpanSource::Array && input.source != SpanSource::List &&
         (input.source != SpanSource::Other || (!input.enumerate && !input.collection_item))))
        throw ir::Error{3, entry().token, 0, "invalid indexed source", &image()};
    if ((input.index && (input.projection || input.upstream)) ||
        (graph_->value_lookup && (input.upstream ||
         (input.partition && (!single_lookup() || input.projection || input.is_null ||
                              input.source != SpanSource::Other)) ||
         (input.projection && ((!accepts_first(*input.projection) && !accepts_single(*input.projection)) ||
                               !input.statics ||
                               (input.projection->initial.small &&
                                !input.statics->size_optimized.value_or(false)))))))
        throw ir::Error{3, entry().token, 0, "unexpected iterator lookup", &image()};
    if (graph_->value_lookup && graph_->endpoint_slot && input.projection && input.projection->initial.list) {
        const auto& fields = input.projection->initial;
        if (!graph_->iterator.overrides.at(fields.owner).local)
            throw ir::Error{5, entry().token, 0, fields.predicate ? "missing filter span dependency" :
                                                                  "missing List Select dependency", &image()};
    }
    if (input.default_value.has_value() != takes_default())
        throw ir::Error{3, entry().token, 0, "invalid sequence default value", &image()};
    std::array<Slot, 4> arguments{{{Tag::Source, input.is_null ? 0u : 1u},
                                   {nullable() && !returns_double() ? Tag::Selector : Tag::Terminal,
                                    has_delegate ? 1u : 0u}}};
    if (input.argument)
        arguments[1] = {Tag::Integer, static_cast<uint32_t>(*input.argument)};
    if (input.index)
        arguments[1] = {index_kind() == Kind::I32 ? Tag::Integer : Tag::IndexValue, *input.index};
    if (input.default_value)
        arguments[entry().parameter_count - 1] = {Tag::Integer, static_cast<uint32_t>(*input.default_value)};
    Slot count;
    if (writes_count()) arguments[1] = {Tag::IntegerAddress};
    const auto result = runner.run(graph_->nodes.front(), arguments, depth, nullptr, writes_count() ? &count : nullptr);
    const auto expected = returns_double() ? (nullable() ? Tag::OptionalReal : Tag::Real) :
                          nullable() ? Tag::Optional : wide() ? Tag::Wide : runner.number_tag();
    if ((writes_count() && (count.kind != Tag::Integer || result.bits > 1)) ||
        (checks_presence() && result.bits > 1) ||
        result.kind != expected || runner.opened())
        throw ir::Error{3, entry().token, 0, "invalid sequence result", &image()};
    if (nullable() && !result.present) return {};
    return result.bits;
}

int32_t LinkedSequence::invoke(const SequenceInput& input, uint64_t& fuel, uint32_t depth, Audit audit) const {
    if (wide() || returns_double() || floating_selector() != Kind::Void)
        throw ir::Error{3, entry().token, 0, "expected Int32 sequence", &image()};
    return static_cast<int32_t>(invoke_bits(input, fuel, depth, audit));
}

}  // namespace novaclr::vm::typed
