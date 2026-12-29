// Dedicated .NET 10.0.14 System.Linq.dll + System.Private.CoreLib.dll IL binder
// and interpreter for Enumerable.{Min,Max}(IEnumerable<int>), Aggregate (2/3/4-arg),
// Reverse (IEnumerable<int> & int[]), SkipWhile (2-arg & indexed), and
// TakeWhile (2-arg & indexed).
//
// Included with NOVACLR_LINQ_EXTRA_BIND by managed_calls.cpp and with
// NOVACLR_LINQ_EXTRA_RUN inside Execution by execute.cpp.

#ifdef NOVACLR_LINQ_EXTRA_BIND

#include "metadata/generic_constraints.h"
#include "metadata/linked_generic.h"
#include "metadata/method_identity.h"
#include "metadata/user_string.h"
#include "vm/typed/linked_method_spec.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/local_method_spec.h"
#include "vm/typed/static_interface_target.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <exception>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {
namespace linq_extra_detail {

using E = metadata::ElementType;
using metadata::ParseError;
using metadata::TypeNode;

constexpr uint32_t rid_mask = 0x00ffffffu;
constexpr std::string_view linq_assembly =
    "System.Linq, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view linq_sha256 =
    "1c6886fb239a6af59da0dc1561d9f010e2e983a1e826d6e8f8a61f7ea42a3af1";
constexpr std::string_view core_sha256 =
    "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";

inline bool match_sha256(const Image& image, std::string_view hex) {
    if (hex.size() != 2 * image.sha256.size()) return false;
    constexpr char digits[] = "0123456789abcdef";
    size_t p = 0;
    for (const auto b : image.sha256) {
        if (hex[p++] != digits[b >> 4] || hex[p++] != digits[b & 15]) return false;
    }
    return true;
}

inline const Method& find_linq_method(const Module& linq, uint32_t owner, std::string_view name,
                                      uint32_t param_count = UINT32_MAX) {
    const auto& t = linq.tables;
    const auto rid = owner & rid_mask;
    const auto first = t.get(2, rid, 5);
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const Method* found = nullptr;
    for (auto row = first; row < end; ++row) {
        const auto& m = linq.image.methods.at(row - 1);
        if (m.name != name) continue;
        if (param_count != UINT32_MAX && m.parameter_count != param_count) continue;
        if (found) throw ParseError{5, m.signature_offset, "ambiguous System.Linq helper"};
        found = &m;
    }
    if (!found) throw ParseError{5, 0, "missing System.Linq helper"};
    return *found;
}

enum class Op : uint8_t {
    None,
    LocalCall,
    CoreLeaf,
    TrySpan,
    Unreachable,
    // CoreLib / runtime services
    ObjectCtor,
    ThreadId,
    LookupSwitch,
    FromHandle,
    NewManager,
    GetString,
    NewArgumentNull,
    NewInvalidOperation,
    NewOverflow,
    NewNotSupported,
    NewOutOfMemory,
    ArrayEmpty,
    ArrayMaxLength,
    ArrayReverse,
    ArrayClear,
    GcAllocArray,
    IsRefOrContainsRefs,
    MathMinI64,
    MathMaxI64,
    Vector128Accel,
    // Span / ReadOnlySpan / InlineArray / ArrayPool services
    SpanFromArray,
    RoSpanFromArray,
    RoSpanFromSpan,
    SpanLength,
    SpanItem,
    SpanSlice1,
    SpanSlice2,
    SpanCopyTo,
    RoSpanLength,
    RoSpanIsEmpty,
    RoSpanItem,
    RoSpanSlice1,
    RoSpanSlice2,
    RoSpanCopyTo,
    UnsafeAsRef,
    UnsafeAs,
    CreateSpan,
    CreateRoSpan,
    ArrayPoolShared,
    ArrayPoolRent,
    ArrayPoolReturn,
    // Sequence interface & delegate services
    GetEnumerator,
    MoveNext,
    Current,
    Dispose,
    CollectionCount,
    CollectionCopyTo,
    Func1Invoke,
    Func2Invoke,
    // Local System.Linq object/struct operations
    NewReverseIter,
    NewStateMachine,
    NewBuilder,
    IterCall,        // call / callvirt on ReverseIterator / Iterator / StateMachine / Builder
    IterToArray,     // virtual Iterator<T>::ToArray (dispatches on ReverseIterator)
    IterClone,       // virtual Iterator<T>::Clone (dispatches on ReverseIterator)
    IterDisposeVirt, // virtual Iterator<T>::Dispose (dispatches on ReverseIterator)
    // Static & instance fields
    SizeSwitchField,
    ResourceKeysField,
    ResourceManagerField,
    StringEmptyField,
    IterStateField,
    IterThreadField,
    IterCurrentField,
    IterIndexField,
    IterParamSourceField,
    IterSourceField,
    IterParamPredField,
    IterPredField,
    IterBufferField,
    IterInnerField,
    BuilderSegmentsField,
    BuilderSegCountField,
    BuilderFinishedField,
    BuilderCurrentCountField,
    BuilderFirstSegField,
    BuilderCurSegField,
    // Type tests & initobj
    IsInstArray,
    IsInstIterator,
    IsInstCollection,
    InitInline8,
    InitInline27,
    InitElement,
};

struct Body;
struct Edge {
    Op op = Op::None;
    const Method* method = nullptr;
    const Body* local = nullptr;
    const Function* leaf = nullptr;
    uint32_t tag = 0;
    std::u16string literal;
};

struct Body {
    Function fn;
    LinkedArguments arguments;
    std::vector<Edge> edges;
    bool complete = false;
    bool resource_catch = false;
    bool is_core = false;
};

// Builder struct state living in a frame local during <ToArray>g__EnumerableToArray|324_0.
struct BuilderState {
    uint32_t segments_buf = 0; // scratch buf of 27 int32_t buffer IDs
    int32_t segments_count = 0;
    int32_t count_finished = 0;
    int32_t count_current = 0;
    uint32_t first_buf = 0;
    uint32_t first_off = 0;
    uint32_t first_len = 0;
    uint32_t cur_buf = 0;
    uint32_t cur_off = 0;
    uint32_t cur_len = 0;
};

enum class SlotTag : uint8_t {
    Empty,
    I32,
    I64,
    Native,
    Source,       // LinqExtraHandle (enum / array / list / user object / extra iter)
    Delegate,     // LinqExtraHandle (Kind::Delegate)
    ExtraObj,     // std::shared_ptr<LinqExtraObject>
    Cursor,       // inner enumerator (either extra_obj or external cursor)
    Array,        // buf_id (managed_array_tag | storage_id, or scratch buf_id, or 0 for null)
    Span,         // { buf_id, off, len }
    ElemRef,      // { buf_id, idx }
    LocalAddr,    // local index in current frame
    ArgAddr,      // argument index in current frame
    BuilderRef,   // builder index in Run::builders
    Inline8Ref,   // scratch buf_id of InlineArray8<int>
    Inline27Ref,  // scratch buf_id of InlineArray27<int[]>
    String,       // const std::u16string*
    Handle,       // metadata token
    Type,         // metadata token
    Manager,      // resource type token
    ArrayPool,    // singleton ArrayPool<int>.Shared
    Exception,    // 0=Overflow, 1=ArgumentNull, 2=InvalidOperation, 3=NotSupported, 4=OutOfMemory
};

struct Slot {
    SlotTag tag = SlotTag::Empty;
    uint64_t bits = 0;
    uint32_t a = 0;
    uint32_t b = 0;
    LinqExtraHandle handle{};
    std::shared_ptr<LinqExtraObject> obj;
    std::shared_ptr<LinqExtraCursor> cursor;
    const std::u16string* text = nullptr;

    static Slot i32(int32_t v) {
        Slot s;
        s.tag = SlotTag::I32;
        s.bits = static_cast<uint32_t>(v);
        return s;
    }
    static Slot i64(int64_t v) {
        Slot s;
        s.tag = SlotTag::I64;
        s.bits = static_cast<uint64_t>(v);
        return s;
    }
    static Slot native(uint64_t v) {
        Slot s;
        s.tag = SlotTag::Native;
        s.bits = v;
        return s;
    }
    static Slot source(LinqExtraHandle h) {
        Slot s;
        s.tag = SlotTag::Source;
        s.bits = h.bits;
        s.handle = h;
        return s;
    }
    static Slot delegate(LinqExtraHandle h) {
        Slot s;
        s.tag = SlotTag::Delegate;
        s.bits = h.bits;
        s.handle = h;
        return s;
    }
    static Slot array(uint32_t buf_id) {
        Slot s;
        s.tag = SlotTag::Array;
        s.bits = buf_id;
        return s;
    }
    static Slot span(uint32_t buf_id, uint32_t off, uint32_t len) {
        Slot s;
        s.tag = SlotTag::Span;
        s.bits = buf_id;
        s.a = off;
        s.b = len;
        return s;
    }
    static Slot elem_ref(uint32_t buf_id, uint32_t idx) {
        Slot s;
        s.tag = SlotTag::ElemRef;
        s.bits = buf_id;
        s.a = idx;
        return s;
    }
    static Slot extra_obj(std::shared_ptr<LinqExtraObject> o) {
        Slot s;
        s.tag = SlotTag::ExtraObj;
        s.bits = o ? 1u : 0u;
        s.obj = std::move(o);
        return s;
    }
};

constexpr uint32_t managed_array_tag = 0x80000000u;
constexpr uint32_t borrowed_span_tag = 0x40000000u;

struct Frame {
    const Image& image;
    const Method& method;
    std::vector<Slot> locals;
    std::vector<Slot> stack;
    uint32_t il = 0;

    explicit Frame(const Function& fn)
        : image(*fn.origin), method(*fn.method), locals(fn.method->local_count) {}

    [[noreturn]] void fail(int32_t status, const char* reason) const {
        throw ir::Error{status, method.token, il, reason, &image};
    }
    void require(bool ok, const char* reason = "invalid linked LINQ state") const {
        if (!ok) fail(3, reason);
    }
    void push(Slot s) {
        require(stack.size() < method.max_stack + 4u, "LINQ stack overflow");
        stack.push_back(std::move(s));
    }
    Slot take() {
        require(!stack.empty(), "LINQ stack underflow");
        Slot s = std::move(stack.back());
        stack.pop_back();
        return s;
    }
    Slot pop(SlotTag expected) {
        Slot s = take();
        require(s.tag == expected, "LINQ operand mismatch");
        return s;
    }
    int32_t i4() {
        Slot s = take();
        require(s.tag == SlotTag::I32 || s.tag == SlotTag::Native, "expected I32");
        return static_cast<int32_t>(static_cast<uint32_t>(s.bits));
    }
    int64_t i8() {
        Slot s = pop(SlotTag::I64);
        return static_cast<int64_t>(s.bits);
    }
    Slot& local(uint32_t idx) {
        require(idx < locals.size(), "local index out of range");
        return locals[idx];
    }
};

}  // namespace linq_extra_detail

struct LinkedLinqExtra::Graph {
    static constexpr uint32_t rid_mask = linq_extra_detail::rid_mask;
    using Body = linq_extra_detail::Body;
    using Edge = linq_extra_detail::Edge;
    using Op = linq_extra_detail::Op;
    using E = metadata::ElementType;
    using ParseError = metadata::ParseError;
    using TypeNode = metadata::TypeNode;

    const Module& linq;
    const Module& core;
    const metadata::AssemblyCatalog& catalog;
    metadata::MethodSignatureReader source;
    metadata::MethodSignatureReader target;
    metadata::UserStringHeap strings;
    Entry entry;
    std::deque<Body> nodes;
    std::map<uint32_t, Function> core_leaves;
    std::unique_ptr<LinkedTrySpan> try_span;
    size_t cost = 0;
    bool uses_statics = false;

    // Key bound bodies for deferred iterators and ToArray dispatch.
    uint32_t iter_type_def = 0;
    uint32_t base_iter_type_def = 0;
    const Body* iter_get_enum = nullptr;
    const Body* iter_move_next = nullptr;
    const Body* iter_current = nullptr;
    const Body* iter_dispose = nullptr;
    const Body* iter_clone = nullptr;
    const Body* iter_to_array = nullptr;
    const Body* base_iter_dispose = nullptr;
    std::vector<TypeNode> min_max_arguments;
    const Body* min_max_compare = nullptr; // MinCalc<int>::Compare or MaxCalc<int>::Compare
    const Method* array_reverse_method = nullptr;
    const Method* icoll_count_method = nullptr;
    const Method* icoll_copy_to_method = nullptr;
    const Method* ienum_open_method = nullptr;
    const Method* ienum_move_method = nullptr;
    const Method* ienum_curr_method = nullptr;
    const Method* idisp_dispose_method = nullptr;

    Graph(const Module& assembly, const Method& root_method, const Module& library,
          const metadata::AssemblyCatalog& registry, Entry kind)
        : linq(assembly), core(library), catalog(registry), source(linq.pe, linq.tables),
          target(core.pe, core.tables), strings(linq.pe), entry(kind) {
        if (!linq_extra_detail::match_sha256(linq.image, linq_extra_detail::linq_sha256) ||
            !linq_extra_detail::match_sha256(core.image, linq_extra_detail::core_sha256) ||
            !linked_core_module(core)) {
            throw ParseError{5, 0, "unverified System.Linq/CoreLib implementation package"};
        }
        const auto sig = source.read(root_method.token);
        const auto& slots = sig.signature.children;
        verify_root_signature(root_method, sig, slots);

        LinkedArguments root_scope;
        switch (entry) {
        case Entry::MinInt:
        case Entry::MaxInt:
            break;
        case Entry::Aggregate:
        case Entry::ReverseEnumerable:
        case Entry::ReverseArray:
        case Entry::SkipWhile:
        case Entry::SkipWhileIndexed:
        case Entry::TakeWhile:
        case Entry::TakeWhileIndexed:
            root_scope.method = {static_cast<uint8_t>(E::I4)};
            break;
        case Entry::AggregateSeed:
            root_scope.method = {static_cast<uint8_t>(E::I4), static_cast<uint8_t>(E::I4)};
            break;
        case Entry::AggregateResult:
            root_scope.method = {static_cast<uint8_t>(E::I4), static_cast<uint8_t>(E::I4),
                                 static_cast<uint8_t>(E::I4)};
            break;
        }
        build(root_method, root_scope, 1);

        if (is_deferred(entry)) {
            if (!iter_type_def) throw ParseError{5, root_method.signature_offset, "missing LINQ iterator type"};
            bind_deferred_iterator();
        }
    }

    bool named_core(uint32_t token, std::string_view expected) const {
        if ((token >> 24) != 1u) return false;
        const auto path = metadata::read_reference_path(linq.tables, token);
        if (path.type != expected) return false;
        const auto resolved = catalog.resolve(*catalog.find(linq.pe, linq.tables), path.assembly_ref, path.type);
        return resolved.module == catalog.find(core.pe, core.tables);
    }

    bool generic_core(const TypeNode& type, std::string_view name, size_t count, E kind) const {
        return type.kind == E::GenericInst && type.children.size() == count + 1 &&
               type.children.front().kind == kind && named_core(type.children.front().type_token, name);
    }

    static bool mvar(const TypeNode& n, uint32_t idx) { return n.kind == E::MethodVar && n.variable == idx; }

    void verify_root_signature(const Method& m, const metadata::MethodSignatureTree& sig,
                               const std::vector<TypeNode>& s) const {
        constexpr std::string_view ienum = "System.Collections.Generic.IEnumerable`1";
        switch (entry) {
        case Entry::MinInt:
        case Entry::MaxInt:
            if (sig.generic_arity != 0 || sig.signature.calling_convention != 0 || s.size() != 2 ||
                s[0].kind != E::I4 || !generic_core(s[1], ienum, 1, E::Class) || s[1].children[1].kind != E::I4)
                throw ParseError{5, m.signature_offset, "invalid Min/Max signature"};
            break;
        case Entry::Aggregate:
            if (sig.generic_arity != 1 || sig.signature.calling_convention != 0x10 || s.size() != 3 ||
                !mvar(s[0], 0) || !generic_core(s[1], ienum, 1, E::Class) || !mvar(s[1].children[1], 0) ||
                !generic_core(s[2], "System.Func`3", 3, E::Class) ||
                !mvar(s[2].children[1], 0) || !mvar(s[2].children[2], 0) || !mvar(s[2].children[3], 0))
                throw ParseError{5, m.signature_offset, "invalid Aggregate(2) signature"};
            break;
        case Entry::AggregateSeed:
            if (sig.generic_arity != 2 || sig.signature.calling_convention != 0x10 || s.size() != 4 ||
                !mvar(s[0], 1) || !generic_core(s[1], ienum, 1, E::Class) || !mvar(s[1].children[1], 0) ||
                !mvar(s[2], 1) || !generic_core(s[3], "System.Func`3", 3, E::Class) ||
                !mvar(s[3].children[1], 1) || !mvar(s[3].children[2], 0) || !mvar(s[3].children[3], 1))
                throw ParseError{5, m.signature_offset, "invalid Aggregate(3) signature"};
            break;
        case Entry::AggregateResult:
            if (sig.generic_arity != 3 || sig.signature.calling_convention != 0x10 || s.size() != 5 ||
                !mvar(s[0], 2) || !generic_core(s[1], ienum, 1, E::Class) || !mvar(s[1].children[1], 0) ||
                !mvar(s[2], 1) || !generic_core(s[3], "System.Func`3", 3, E::Class) ||
                !mvar(s[3].children[1], 1) || !mvar(s[3].children[2], 0) || !mvar(s[3].children[3], 1) ||
                !generic_core(s[4], "System.Func`2", 2, E::Class) ||
                !mvar(s[4].children[1], 1) || !mvar(s[4].children[2], 2))
                throw ParseError{5, m.signature_offset, "invalid Aggregate(4) signature"};
            break;
        case Entry::ReverseEnumerable:
            if (sig.generic_arity != 1 || sig.signature.calling_convention != 0x10 || s.size() != 2 ||
                !generic_core(s[0], ienum, 1, E::Class) || !mvar(s[0].children[1], 0) ||
                !generic_core(s[1], ienum, 1, E::Class) || !mvar(s[1].children[1], 0))
                throw ParseError{5, m.signature_offset, "invalid Reverse(IEnumerable) signature"};
            break;
        case Entry::ReverseArray:
            if (sig.generic_arity != 1 || sig.signature.calling_convention != 0x10 || s.size() != 2 ||
                !generic_core(s[0], ienum, 1, E::Class) || !mvar(s[0].children[1], 0) ||
                s[1].kind != E::SzArray || s[1].children.size() != 1 || !mvar(s[1].children[0], 0))
                throw ParseError{5, m.signature_offset, "invalid Reverse(T[]) signature"};
            break;
        case Entry::SkipWhile:
        case Entry::TakeWhile:
            if (sig.generic_arity != 1 || sig.signature.calling_convention != 0x10 || s.size() != 3 ||
                !generic_core(s[0], ienum, 1, E::Class) || !mvar(s[0].children[1], 0) ||
                !generic_core(s[1], ienum, 1, E::Class) || !mvar(s[1].children[1], 0) ||
                !generic_core(s[2], "System.Func`2", 2, E::Class) ||
                !mvar(s[2].children[1], 0) || s[2].children[2].kind != E::Boolean)
                throw ParseError{5, m.signature_offset, "invalid SkipWhile/TakeWhile signature"};
            break;
        case Entry::SkipWhileIndexed:
        case Entry::TakeWhileIndexed:
            if (sig.generic_arity != 1 || sig.signature.calling_convention != 0x10 || s.size() != 3 ||
                !generic_core(s[0], ienum, 1, E::Class) || !mvar(s[0].children[1], 0) ||
                !generic_core(s[1], ienum, 1, E::Class) || !mvar(s[1].children[1], 0) ||
                !generic_core(s[2], "System.Func`3", 3, E::Class) ||
                !mvar(s[2].children[1], 0) || s[2].children[2].kind != E::I4 ||
                s[2].children[3].kind != E::Boolean)
                throw ParseError{5, m.signature_offset, "invalid indexed SkipWhile/TakeWhile signature"};
            break;
        }
    }

    void bind_deferred_iterator() {
        LinkedArguments scope;
        scope.declaring = {static_cast<uint8_t>(E::I4)};
        if (entry == Entry::ReverseEnumerable || entry == Entry::ReverseArray) {
            const auto base_coded = linq.tables.get(2, iter_type_def & rid_mask, 3);
            if ((base_coded & 3u) != 2u) throw ParseError{5, 0, "expected ReverseIterator base TypeSpec"};
            const auto base_spec = metadata::read_type_spec(linq.pe, linq.tables,
                                                            0x1b000000u | (base_coded >> 2), {1, 0});
            if (base_spec.type.kind != E::GenericInst || base_spec.type.children.size() != 2 ||
                base_spec.type.children[0].kind != E::Class ||
                (base_spec.type.children[0].type_token >> 24) != 2u) {
                throw ParseError{5, 0, "invalid ReverseIterator base"};
            }
            base_iter_type_def = base_spec.type.children[0].type_token;
            iter_get_enum = &build(linq_extra_detail::find_linq_method(linq, base_iter_type_def, "GetEnumerator", 0),
                                   scope, 2);
            iter_move_next = &build(linq_extra_detail::find_linq_method(linq, iter_type_def, "MoveNext", 0), scope, 2);
            iter_current = &build(linq_extra_detail::find_linq_method(linq, base_iter_type_def, "get_Current", 0),
                                  scope, 2);
            iter_dispose = &build(linq_extra_detail::find_linq_method(linq, iter_type_def, "Dispose", 0), scope, 2);
            iter_clone = &build(linq_extra_detail::find_linq_method(linq, iter_type_def, "Clone", 0), scope, 2);
            iter_to_array = &build(linq_extra_detail::find_linq_method(linq, iter_type_def, "ToArray", 0), scope, 2);
            base_iter_dispose = &build(linq_extra_detail::find_linq_method(linq, base_iter_type_def, "Dispose", 0),
                                       scope, 2);
        } else {
            iter_get_enum = &build(linq_extra_detail::find_linq_method(
                linq, iter_type_def, "System.Collections.Generic.IEnumerable<TSource>.GetEnumerator", 0), scope, 2);
            iter_move_next = &build(linq_extra_detail::find_linq_method(linq, iter_type_def, "MoveNext", 0), scope, 2);
            iter_current = &build(linq_extra_detail::find_linq_method(
                linq, iter_type_def, "System.Collections.Generic.IEnumerator<TSource>.get_Current", 0), scope, 2);
            iter_dispose = &build(linq_extra_detail::find_linq_method(
                linq, iter_type_def, "System.IDisposable.Dispose", 0), scope, 2);
        }
    }

    const Body& build(const Method& method, const LinkedArguments& scope, uint32_t depth) {
        if (depth > 12 || nodes.size() >= 64 || method.il_size > 4096 || method.local_count > 24 ||
            method.max_stack > 16) {
            throw ParseError{7, method.il_offset, "LINQ extra body limit"};
        }
        for (const auto& prior : nodes) {
            if (prior.fn.method == &method && prior.arguments == scope) {
                return prior;
            }
        }
        if (!method.rva || !method.il_size || (method.impl_flags & ~0x0348u)) {
            throw ParseError{5, method.signature_offset, "unsupported LINQ extra method body"};
        }
        auto& node = nodes.emplace_back();
        auto& fn = node.fn;
        fn.method = &method;
        fn.owner = linq.owners.at(method.token);
        fn.origin = &linq.image;
        node.arguments = scope;
        decode(linq, fn);
        decode_handlers(linq, fn);
        if (!fn.handlers.empty()) {
            const auto& h = fn.handlers.front();
            node.resource_catch = h.catch_type && method.type == "System.SR" &&
                                  method.name == "GetResourceString" &&
                                  named_core(h.catch_type, "System.Resources.MissingManifestResourceException");
            if (fn.handlers.size() != 1 || (h.catch_type && !node.resource_catch) || h.filter != UINT32_MAX ||
                h.end != h.handler || h.handler_end <= h.handler || h.handler_end > fn.code.size()) {
                throw ParseError{5, method.il_offset, "unsupported LINQ extra EH handler"};
            }
            const auto tail = fn.code[h.handler_end - 1].op;
            if (node.resource_catch ? (tail != 0xdeu && tail != 0xddu) : tail != 0xdcu) {
                throw ParseError{5, method.il_offset, "invalid LINQ extra handler terminator"};
            }
        }
        cost += method.il_size;
        node.edges.resize(fn.code.size());
        node.complete = true;

        for (size_t i = 0; i < fn.code.size(); ++i) {
            const auto& ins = fn.code[i];
            const auto at = method.il_offset + ins.il;
            if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation ||
                (ins.constraint && ins.op != 0x28)) {
                throw ParseError{5, at, "unsupported LINQ extra prefix"};
            }
            auto& edge = node.edges[i];
            switch (ins.op) {
            case 0x28: case 0x6f: case 0x73:
                bind_call(node, i, depth);
                break;
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x80:
                bind_field(node, i, depth);
                break;
            case 0x75:
                bind_isinst(node, i);
                break;
            case 0xfe15:
                bind_initobj(node, i);
                break;
            case 0x72:
                edge.literal = strings.read(ins.operand, at + 1, 256);
                break;
            case 0xd0:
                if (method.type == "System.SR" && method.name == "get_ResourceManager" &&
                    (ins.operand >> 24) == 2u && linq.classes.count(ins.operand)) {
                    edge.tag = ins.operand;
                } else {
                    throw ParseError{5, at, "unsupported ldtoken in LINQ extra"};
                }
                break;
            case 0x71: case 0x81: case 0x8d: case 0xa3:
                // ldobj / stobj / newarr / ldelem over Int32 (method or type generic param)
                edge.tag = static_cast<uint32_t>(E::I4);
                break;
            case 0x00: // nop
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0x0f: case 0x10:
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d:
            case 0x11: case 0x12: case 0x13:
            case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
            case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
            case 0x25: case 0x26: case 0x2a:
            case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32:
            case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
            case 0x38: case 0x39: case 0x3a: case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f:
            case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45:
            case 0x50: case 0x51: // ldind.ref / stind.ref
            case 0x58: case 0x59: case 0x5a: case 0x69: case 0x6a: case 0x7a: case 0x8e:
            case 0xd6: case 0xdc: case 0xdd: case 0xde:
            case 0xfe01:
                break;
            default:
                throw ParseError{5, at, "unsupported LINQ extra opcode"};
            }
        }
        return node;
    }

    uint32_t resolve_linq_member_ref(const Body& body, uint32_t token, std::string_view& name_out,
                                     uint32_t& owner_def_out) const {
        const auto& t = linq.tables;
        const auto rid = token & rid_mask;
        if ((token >> 24) != 10u || !rid || rid > t.count(10)) return 0;
        const auto parent = t.get(10, rid, 0);
        name_out = t.string(t.get(10, rid, 1));
        if ((parent & 7u) != 4u) return 0;
        const auto spec_tok = 0x1b000000u | (parent >> 3);
        const auto spec = metadata::read_type_spec(linq.pe, t, spec_tok,
                                                   source.method_scope(body.fn.method->token));
        if (spec.type.kind != E::GenericInst || spec.type.children.empty()) return 0;
        const auto head = spec.type.children[0].type_token;
        if ((head >> 24) != 2u) return 0;
        owner_def_out = head;
        return spec_tok;
    }

    void prepare_core_compare_leaf(Function& fn, const Method& method) const {
        const auto sig = target.read(method.token);
        const auto& s = sig.signature.children;
        if (sig.generic_arity || sig.signature.calling_convention || !linked_static_body(method) ||
            method.parameter_count != 2 || s.size() != 3 || s[0].kind != E::Boolean ||
            s[1].kind != E::I4 || s[2].kind != E::I4 || method.local_count || method.il_size > 64 ||
            method.max_stack > 8) {
            throw ParseError{5, method.signature_offset, "unexpected CoreLib comparison leaf"};
        }
        fn.method = &method;
        fn.origin = &core.image;
        fn.owner = core.owners.at(method.token);
        fn.signature = {{Kind::I32}, {{Kind::I32}, {Kind::I32}}, false};
        decode(core, fn);
        decode_handlers(core, fn);
        if (fn.code.empty() || !fn.handlers.empty() || fn.code.back().op != 0x2a) {
            throw ParseError{5, method.il_offset, "invalid CoreLib comparison leaf"};
        }
        for (const auto& ins : fn.code) {
            if (ins.op != 0x02 && ins.op != 0x03 && ins.op != 0xfe02 && ins.op != 0xfe04 && ins.op != 0x2a) {
                throw ParseError{5, method.il_offset + ins.il, "unsupported CoreLib comparison opcode"};
            }
        }
    }

    void bind_isinst(Body& body, size_t index) {
        const auto& ins = body.fn.code[index];
        const auto at = body.fn.method->il_offset + ins.il;
        if ((ins.operand >> 24) != 27u) throw ParseError{5, at, "expected TypeSpec in isinst"};
        const auto spec = metadata::read_type_spec(linq.pe, linq.tables, ins.operand,
                                                   source.method_scope(body.fn.method->token));
        auto& edge = body.edges[index];
        if (spec.type.kind == E::SzArray) {
            edge.op = Op::IsInstArray;
            return;
        }
        if (spec.type.kind == E::GenericInst && spec.type.children.size() == 2) {
            const auto head = spec.type.children[0].type_token;
            if ((head >> 24) == 2u) {
                const auto name = linq.tables.string(linq.tables.get(2, head & rid_mask, 1));
                if (name == "Iterator`1") {
                    edge.op = Op::IsInstIterator;
                    return;
                }
            } else if (named_core(head, "System.Collections.Generic.ICollection`1")) {
                edge.op = Op::IsInstCollection;
                return;
            }
        }
        throw ParseError{5, at, "unsupported isinst target in LINQ extra"};
    }

    void bind_initobj(Body& body, size_t index) {
        const auto& ins = body.fn.code[index];
        const auto at = body.fn.method->il_offset + ins.il;
        if ((ins.operand >> 24) != 27u) throw ParseError{5, at, "expected TypeSpec in initobj"};
        const auto spec = metadata::read_type_spec(linq.pe, linq.tables, ins.operand,
                                                   source.method_scope(body.fn.method->token));
        auto& edge = body.edges[index];
        if (spec.type.kind == E::Var || spec.type.kind == E::MethodVar) {
            edge.op = Op::InitElement;
            return;
        }
        if (spec.type.kind == E::GenericInst && spec.type.children.size() == 2 &&
            (spec.type.children[0].type_token >> 24) == 2u) {
            const auto name = linq.tables.string(linq.tables.get(2, spec.type.children[0].type_token & rid_mask, 1));
            const auto owner = linq.classes.at(spec.type.children[0].type_token).enclosing;
            if (!owner || linq.tables.string(linq.tables.get(2, owner & rid_mask, 1)) != "SegmentedArrayBuilder`1")
                throw ParseError{5, at, "unexpected inline buffer owner"};
            if (name == "ScratchBuffer") {
                edge.op = Op::InitInline8;
                return;
            }
            if (name == "Arrays") {
                edge.op = Op::InitInline27;
                return;
            }
        }
        throw ParseError{5, at, "unsupported initobj target in LINQ extra"};
    }

    void bind_field(Body& body, size_t index, uint32_t depth) {
        const auto& ins = body.fn.code[index];
        const auto& caller = *body.fn.method;
        const auto at = caller.il_offset + ins.il;
        auto& edge = body.edges[index];
        const auto tok = ins.operand;
        if ((tok >> 24) == 4u) {
            const auto rid = tok & rid_mask;
            const auto name = linq.tables.string(linq.tables.get(4, rid, 1));
            const auto owner = linq.owners.at(tok);
            if (caller.type == "System.SR") {
                if (name == "s_usingResourceKeys") {
                    uses_statics = true;
                    edge.op = Op::ResourceKeysField;
                    if (ins.op == 0x7e) {
                        edge.method = &linq_extra_detail::find_linq_method(linq, owner, ".cctor", 0);
                        edge.local = &build(*edge.method, {}, depth + 1);
                    }
                    return;
                }
                if (name == "s_resourceManager") {
                    uses_statics = true;
                    edge.op = Op::ResourceManagerField;
                    return;
                }
            }
            if (caller.type == "System.Linq.Enumerable" && name == "<IsSizeOptimized>k__BackingField") {
                uses_statics = true;
                edge.op = Op::SizeSwitchField;
                if (ins.op == 0x7e) {
                    edge.method = &linq_extra_detail::find_linq_method(linq, owner, ".cctor", 0);
                    edge.local = &build(*edge.method, {}, depth + 1);
                }
                return;
            }
            throw ParseError{5, at, "unsupported LINQ extra FieldDef"};
        }
        if ((tok >> 24) == 10u) {
            const auto rid = tok & rid_mask;
            const auto parent = linq.tables.get(10, rid, 0);
            const auto name = linq.tables.string(linq.tables.get(10, rid, 1));
            if ((parent & 7u) == 1u && named_core(0x01000000u | (parent >> 3), "System.String") &&
                name == "Empty" && ins.op == 0x7e) {
                edge.op = Op::StringEmptyField;
                return;
            }
            std::string_view fname;
            uint32_t fowner = 0;
            if (resolve_linq_member_ref(body, tok, fname, fowner)) {
                const auto tname = linq.tables.string(linq.tables.get(2, fowner & rid_mask, 1));
                if (tname == "SegmentedArrayBuilder`1") {
                    if (fname == "_segments") edge.op = Op::BuilderSegmentsField;
                    else if (fname == "_segmentsCount") edge.op = Op::BuilderSegCountField;
                    else if (fname == "_countInFinishedSegments") edge.op = Op::BuilderFinishedField;
                    else if (fname == "_countInCurrentSegment") edge.op = Op::BuilderCurrentCountField;
                    else if (fname == "_firstSegment") edge.op = Op::BuilderFirstSegField;
                    else if (fname == "_currentSegment") edge.op = Op::BuilderCurSegField;
                    else throw ParseError{5, at, "unknown SegmentedArrayBuilder field"};
                    return;
                }
                if (fname == "_state" || fname == "<>1__state") { edge.op = Op::IterStateField; return; }
                if (fname == "_threadId" || fname == "<>l__initialThreadId") { edge.op = Op::IterThreadField; return; }
                if (fname == "_current" || fname == "<>2__current") { edge.op = Op::IterCurrentField; return; }
                if (fname == "<index>5__2") { edge.op = Op::IterIndexField; return; }
                if (fname == "<>3__source") { edge.op = Op::IterParamSourceField; return; }
                if (fname == "_source" || fname == "source") { edge.op = Op::IterSourceField; return; }
                if (fname == "<>3__predicate") { edge.op = Op::IterParamPredField; return; }
                if (fname == "predicate") { edge.op = Op::IterPredField; return; }
                if (fname == "_buffer") { edge.op = Op::IterBufferField; return; }
                if (fname == "<e>5__2" || fname == "<>7__wrap1" || fname == "<>7__wrap2") {
                    edge.op = Op::IterInnerField;
                    return;
                }
            }
        }
        throw ParseError{5, at, "unsupported LINQ extra field access"};
    }

    void bind_call(Body& body, size_t index, uint32_t depth) {
        const auto& fn = body.fn;
        const auto& caller = *fn.method;
        const auto& ins = fn.code[index];
        auto& edge = body.edges[index];
        const auto at = caller.il_offset + ins.il;
        const auto scope = source.method_scope(caller.token);
        uint32_t member = ins.operand;

        // 1. Constrained static interface calls (IMinMaxCalc::Compare and IComparisonOperators::op_*)
        if (ins.constraint) {
            if (caller.name == "MinMaxInteger") {
                std::string_view mname;
                uint32_t owner_def = 0;
                if (!resolve_linq_member_ref(body, member, mname, owner_def) || mname != "Compare") {
                    throw ParseError{5, at, "unexpected MinMaxInteger constrained call"};
                }
                const auto mr_sig = source.read(member, {source.type_arity(owner_def), 0});
                if (mr_sig.signature.children.size() == 3 && mr_sig.signature.children[0].kind == E::Boolean) {
                    if (!min_max_compare) throw ParseError{5, at, "missing MinMax comparer target"};
                    edge.op = Op::LocalCall;
                    edge.method = min_max_compare->fn.method;
                    edge.local = min_max_compare;
                    return;
                }
                // Vector128/256/512 Compare branches are guarded by Vector128.IsHardwareAccelerated == false.
                edge.op = Op::Unreachable;
                return;
            }
            if (caller.name == "Compare" &&
                (caller.type == "System.Linq.Enumerable+MinCalc`1" ||
                 caller.type == "System.Linq.Enumerable+MaxCalc`1" ||
                 caller.type == "MinCalc`1" || caller.type == "MaxCalc`1")) {
                const auto call = linked_method_spec(linq, caller, member, body.arguments, catalog);
                const auto resolved = integer_operator_target(core, call);
                if (!resolved.arguments.empty()) {
                    throw ParseError{5, at, "open comparison operator target"};
                }
                const auto& cm = *resolved.method;
                auto [it, inserted] = core_leaves.try_emplace(cm.token);
                if (inserted) {
                    prepare_core_compare_leaf(it->second, cm);
                    cost += cm.il_size;
                }
                edge.op = Op::CoreLeaf;
                edge.method = &cm;
                edge.leaf = &it->second;
                return;
            }
            throw ParseError{5, at, "unsupported constrained call in LINQ extra"};
        }

        // 2. MethodSpec (table 43)
        if ((member >> 24) == 43u) {
            const auto spec = metadata::read_method_spec(linq.pe, linq.tables, member, scope);
            const auto base_tok = spec.method_token;
            if ((base_tok >> 24) == 6u) {
                const auto& callee = linq.image.methods.at((base_tok & rid_mask) - 1);
                edge.method = &callee;
                if (callee.name == "MinMaxInteger") {
                    if (spec.arguments.size() != 2 || spec.arguments[0].kind != E::I4 ||
                        spec.arguments[1].kind != E::GenericInst || spec.arguments[1].children.size() != 2 ||
                        (spec.arguments[1].children[0].type_token >> 24) != 2u ||
                        spec.arguments[1].children[1].kind != E::I4) {
                        throw ParseError{5, at, "invalid MinMaxInteger MethodSpec"};
                    }
                    min_max_arguments = spec.arguments;
                    const auto calc_def = spec.arguments[1].children[0].type_token;
                    const auto calc_name = linq.tables.string(linq.tables.get(2, calc_def & rid_mask, 1));
                    if (entry == Entry::MinInt ? calc_name != "MinCalc`1" : calc_name != "MaxCalc`1") {
                        throw ParseError{5, at, "mismatched MinCalc/MaxCalc type"};
                    }
                    // Find scalar bool Compare(T, T) on MinCalc`1 / MaxCalc`1
                    const auto& t = linq.tables;
                    const auto rid = calc_def & rid_mask;
                    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
                    const Method* cmp = nullptr;
                    for (auto r = t.get(2, rid, 5); r < end; ++r) {
                        const auto& m = linq.image.methods.at(r - 1);
                        if (m.name != "Compare" || m.parameter_count != 2) continue;
                        const auto ms = source.read(m.token);
                        if (ms.signature.children.size() == 3 && ms.signature.children[0].kind == E::Boolean) {
                            cmp = &m;
                            break;
                        }
                    }
                    if (!cmp) throw ParseError{5, at, "missing scalar MinMax Compare"};
                    LinkedArguments calc_scope;
                    calc_scope.declaring = {static_cast<uint8_t>(E::I4)};
                    min_max_compare = &build(*cmp, calc_scope, depth + 1);
                    LinkedArguments mm_scope;
                    mm_scope.method = {static_cast<uint8_t>(E::I4)};
                    edge.op = Op::LocalCall;
                    edge.local = &build(callee, mm_scope, depth + 1);
                    return;
                }
                if (callee.name == "TryGetSpan") {
                    if (!try_span) {
                        if (caller.name == "MinMaxInteger") {
                            try_span = std::make_unique<LinkedTrySpan>(linq, core, caller, ins.operand,
                                                                     min_max_arguments);
                        } else if (body.arguments.method.size() == 3) {
                            std::vector<TypeNode> arguments(3);
                            for (size_t slot = 0; slot < arguments.size(); ++slot)
                                arguments[slot].kind = static_cast<E>(body.arguments.method[slot]);
                            metadata::validate_generic_method_constraints(linq.pe, linq.tables, caller.token,
                                                                          {}, arguments);
                            try_span = std::make_unique<LinkedTrySpan>(linq, core, caller, ins.operand, arguments);
                        } else {
                            try_span = std::make_unique<LinkedTrySpan>(linq, core, caller, ins.operand, body.arguments);
                        }
                        cost += try_span->target().il_size;
                    }
                    edge.op = Op::TrySpan;
                    return;
                }
                if (callee.name == "InlineArrayAsSpan" || callee.name == "InlineArrayAsReadOnlySpan") {
                    LinkedArguments ia_scope;
                    ia_scope.method = {static_cast<uint8_t>(E::I4), static_cast<uint8_t>(E::I4)};
                    edge.op = Op::LocalCall;
                    edge.local = &build(callee, ia_scope, depth + 1);
                    return;
                }
                // Local generic helper on Enumerable: IsEmptyArray, SkipWhileIterator, TakeWhileIterator,
                // ToArray, ICollectionToArray, <ToArray>g__EnumerableToArray|324_0
                LinkedArguments child_scope;
                child_scope.method = {static_cast<uint8_t>(E::I4)};
                edge.op = Op::LocalCall;
                edge.local = &build(callee, child_scope, depth + 1);
                return;
            }
            member = base_tok;
        }

        // 3. Local MethodDef (table 6) in System.Linq.dll
        if ((member >> 24) == 6u) {
            const auto& callee = linq.image.methods.at((member & rid_mask) - 1);
            if (callee.token != member || ins.op != 0x28) {
                throw ParseError{5, at, "invalid local LINQ call"};
            }
            edge.op = Op::LocalCall;
            edge.method = &callee;
            edge.local = &build(callee, {}, depth + 1);
            return;
        }

        // 4. Local generic-owner MemberRef in System.Linq.dll (ReverseIterator, Iterator, StateMachine, Builder)
        std::string_view local_name;
        uint32_t local_owner = 0;
        if (resolve_linq_member_ref(body, member, local_name, local_owner)) {
            const auto tname = linq.tables.string(linq.tables.get(2, local_owner & rid_mask, 1));
            const auto mr_sig = source.read(member, {source.type_arity(local_owner), 0});
            const auto pcount = mr_sig.signature.children.empty()
                ? 0u : static_cast<uint32_t>(mr_sig.signature.children.size() - 1u);
            const auto& callee = linq_extra_detail::find_linq_method(linq, local_owner, local_name, pcount);
            edge.method = &callee;
            if (tname == "Iterator`1") {
                if (local_name == "ToArray") {
                    edge.op = Op::IterToArray;
                    return;
                }
                if (local_name == "Clone") {
                    edge.op = Op::IterClone;
                    return;
                }
                if (local_name == "Dispose" && ins.op == 0x6f) {
                    edge.op = Op::IterDisposeVirt;
                    return;
                }
            }
            if (ins.op == 0x73) {
                if (tname == "ReverseIterator`1") {
                    if (!iter_type_def) iter_type_def = local_owner;
                    edge.op = Op::NewReverseIter;
                } else if (tname.find("SkipWhileIterator") != std::string_view::npos ||
                           tname.find("TakeWhileIterator") != std::string_view::npos) {
                    if (!iter_type_def) iter_type_def = local_owner;
                    edge.op = Op::NewStateMachine;
                } else {
                    throw ParseError{5, at, "unexpected newobj in LINQ extra"};
                }
            } else {
                edge.op = Op::IterCall;
            }
            LinkedArguments sub_scope;
            sub_scope.declaring = {static_cast<uint8_t>(E::I4)};
            edge.local = &build(callee, sub_scope, depth + 1);
            return;
        }

        // 5. External CoreLib service call
        const auto binding = metadata::resolve_method_identity(source, member, target, catalog, scope);
        const auto& method = core.image.methods.at((binding.method_token & rid_mask) - 1);
        if (binding.target_mvid != core.image.mvid ||
            binding.declaring_module != catalog.find(core.pe, core.tables) ||
            method.token != binding.method_token) {
            throw ParseError{5, at, "wrong CoreLib service target in LINQ extra"};
        }
        edge.method = &method;
        edge.op = classify_service(body, ins, method);
    }

    Op classify_service(const Body& body, const Instruction& ins, const Method& m) {
        const auto& owner = m.type;
        const auto& name = m.name;
        const auto at = body.fn.method->il_offset + ins.il;

        // Vector128/256/512 SIMD path in MinMaxInteger: IsHardwareAccelerated returns 0,
        // so all vector body helpers are unreachable dead code guarded by brfalse.
        if (owner == "System.Runtime.Intrinsics.Vector128" && name == "get_IsHardwareAccelerated")
            return Op::Vector128Accel;
        if (owner == "System.Runtime.Intrinsics.Vector128" || owner == "System.Runtime.Intrinsics.Vector128`1" ||
            owner == "System.Runtime.Intrinsics.Vector256" || owner == "System.Runtime.Intrinsics.Vector256`1" ||
            owner == "System.Runtime.Intrinsics.Vector512" || owner == "System.Runtime.Intrinsics.Vector512`1" ||
            (owner == "System.Runtime.InteropServices.MemoryMarshal" && name == "GetReference") ||
            (owner == "System.Runtime.CompilerServices.Unsafe" &&
             (name == "Add" || name == "IsAddressLessThan"))) {
            return Op::Unreachable;
        }

        if (owner == "System.Object" && name == ".ctor") return Op::ObjectCtor;
        if (owner == "System.Environment" && name == "get_CurrentManagedThreadId") return Op::ThreadId;
        if (owner == "System.AppContext" && name == "TryGetSwitch") return Op::LookupSwitch;
        if (owner == "System.Type" && name == "GetTypeFromHandle") return Op::FromHandle;
        if (owner == "System.Resources.ResourceManager") {
            if (name == ".ctor") return Op::NewManager;
            if (name == "GetString") return Op::GetString;
        }
        if (owner == "System.ArgumentNullException" && name == ".ctor") return Op::NewArgumentNull;
        if (owner == "System.InvalidOperationException" && name == ".ctor") return Op::NewInvalidOperation;
        if (owner == "System.OverflowException" && name == ".ctor") return Op::NewOverflow;
        if (owner == "System.NotSupportedException" && name == ".ctor") return Op::NewNotSupported;
        if (owner == "System.OutOfMemoryException" && name == ".ctor") return Op::NewOutOfMemory;

        if (owner == "System.Array") {
            if (name == "Empty") return Op::ArrayEmpty;
            if (name == "get_MaxLength") return Op::ArrayMaxLength;
            if (name == "Reverse") { array_reverse_method = &m; return Op::ArrayReverse; }
            if (name == "Clear") return Op::ArrayClear;
        }
        if (owner == "System.GC" && name == "AllocateUninitializedArray") return Op::GcAllocArray;
        if (owner == "System.Runtime.CompilerServices.RuntimeHelpers" &&
            name == "IsReferenceOrContainsReferences") return Op::IsRefOrContainsRefs;
        if (owner == "System.Math") {
            if (name == "Min") return Op::MathMinI64;
            if (name == "Max") return Op::MathMaxI64;
        }
        if (owner == "System.Runtime.CompilerServices.Unsafe") {
            if (name == "AsRef") return Op::UnsafeAsRef;
            if (name == "As") return Op::UnsafeAs;
        }
        if (owner == "System.Runtime.InteropServices.MemoryMarshal") {
            if (name == "CreateSpan") return Op::CreateSpan;
            if (name == "CreateReadOnlySpan") return Op::CreateRoSpan;
        }
        if (owner == "System.Buffers.ArrayPool`1") {
            if (name == "get_Shared") return Op::ArrayPoolShared;
            if (name == "Rent") return Op::ArrayPoolRent;
            if (name == "Return") return Op::ArrayPoolReturn;
        }
        if (owner == "System.Span`1") {
            if (name == "op_Implicit") {
                const auto sig = target.read(m.token);
                if (!sig.signature.children.empty() && sig.signature.children[0].kind == E::GenericInst) {
                    const auto head = sig.signature.children[0].children[0].type_token;
                    const auto rname = core.tables.string(core.tables.get(2, head & rid_mask, 1));
                    return rname == "ReadOnlySpan`1" ? Op::RoSpanFromSpan : Op::SpanFromArray;
                }
            }
            if (name == "get_Length") return Op::SpanLength;
            if (name == "get_Item") return Op::SpanItem;
            if (name == "Slice") return m.parameter_count == 1 ? Op::SpanSlice1 : Op::SpanSlice2;
            if (name == "CopyTo") return Op::SpanCopyTo;
        }
        if (owner == "System.ReadOnlySpan`1") {
            if (name == "op_Implicit") return Op::RoSpanFromArray;
            if (name == "get_Length") return Op::RoSpanLength;
            if (name == "get_IsEmpty") return Op::RoSpanIsEmpty;
            if (name == "get_Item") return Op::RoSpanItem;
            if (name == "Slice") return m.parameter_count == 1 ? Op::RoSpanSlice1 : Op::RoSpanSlice2;
            if (name == "CopyTo") return Op::RoSpanCopyTo;
        }
        if (owner == "System.Collections.Generic.IEnumerable`1" && name == "GetEnumerator") {
            ienum_open_method = &m;
            return Op::GetEnumerator;
        }
        if (owner == "System.Collections.IEnumerator" && name == "MoveNext") {
            ienum_move_method = &m;
            return Op::MoveNext;
        }
        if (owner == "System.Collections.Generic.IEnumerator`1" && name == "get_Current") {
            ienum_curr_method = &m;
            return Op::Current;
        }
        if (owner == "System.IDisposable" && name == "Dispose") {
            idisp_dispose_method = &m;
            return Op::Dispose;
        }
        if (owner == "System.Collections.Generic.ICollection`1") {
            if (name == "get_Count") { icoll_count_method = &m; return Op::CollectionCount; }
            if (name == "CopyTo") { icoll_copy_to_method = &m; return Op::CollectionCopyTo; }
        }
        if (owner == "System.Func`2" && name == "Invoke") return Op::Func1Invoke;
        if (owner == "System.Func`3" && name == "Invoke") return Op::Func2Invoke;

        throw ParseError{5, at, "unsupported CoreLib service in LINQ extra"};
    }
};

namespace linq_extra_detail {

struct Runner {
    struct Activation {
        const LinqExtraHost& host;
        Activation(const LinqExtraHost& h, const Function& fn) : host(h) {
            if (host.activation) host.activation(&fn);
        }
        ~Activation() {
            if (host.activation) host.activation(nullptr);
        }
        Activation(const Activation&) = delete;
        Activation& operator=(const Activation&) = delete;
    };

    const LinkedLinqExtra::Graph& graph;
    LinqExtraHost& host;
    uint64_t& fuel;
    const SpanView* borrowed = nullptr;
    std::vector<std::vector<int32_t>> scratch; // 1-based scratch buffers (InlineArray8/27 + ArrayPool)
    std::vector<BuilderState> builders;        // 1-based SegmentedArrayBuilder instances
    std::u16string resource;

    Runner(const LinkedLinqExtra::Graph& g, LinqExtraHost& h, uint64_t& budget)
        : graph(g), host(h), fuel(budget) {}

    [[noreturn]] void raise(const SequenceException& ex) const {
        if (host.raise) host.raise(ex);
        throw ex;
    }

    uint32_t alloc_scratch(size_t count) {
        if (scratch.size() >= 256 || count > (1u << 20)) {
            throw ir::Error{7, 0, 0, "LINQ scratch buffer limit", &graph.linq.image};
        }
        scratch.emplace_back(count, 0);
        return static_cast<uint32_t>(scratch.size());
    }

    uint32_t buf_length(uint32_t buf_id, const Frame& f) const {
        if (buf_id == borrowed_span_tag) {
            f.require(borrowed != nullptr, "missing borrowed span");
            return borrowed->length;
        }
        if (buf_id & managed_array_tag) {
            return static_cast<uint32_t>(host.array_length(buf_id & ~managed_array_tag));
        }
        f.require(buf_id > 0 && buf_id <= scratch.size(), "invalid scratch buffer");
        return static_cast<uint32_t>(scratch[buf_id - 1].size());
    }

    int32_t buf_get(uint32_t buf_id, uint32_t idx, const Frame& f) const {
        if (buf_id == borrowed_span_tag) {
            f.require(borrowed != nullptr && idx < borrowed->length, "span read OOB");
            return borrowed->get(idx);
        }
        if (buf_id & managed_array_tag) {
            return host.array_get(buf_id & ~managed_array_tag, static_cast<int32_t>(idx));
        }
        f.require(buf_id > 0 && buf_id <= scratch.size() && idx < scratch[buf_id - 1].size(),
                  "scratch read OOB");
        return scratch[buf_id - 1][idx];
    }

    void buf_set(uint32_t buf_id, uint32_t idx, int32_t value, const Frame& f) {
        if (buf_id & managed_array_tag) {
            host.array_set(buf_id & ~managed_array_tag, static_cast<int32_t>(idx), value);
            return;
        }
        f.require(buf_id > 0 && buf_id <= scratch.size() && idx < scratch[buf_id - 1].size(),
                  "scratch write OOB");
        scratch[buf_id - 1][idx] = value;
    }

    Slot& resolve_addr(Frame& f, std::vector<Slot>& args, const Slot& addr) {
        if (addr.tag == SlotTag::LocalAddr) return f.local(static_cast<uint32_t>(addr.bits));
        f.require(addr.tag == SlotTag::ArgAddr && addr.bits < args.size(), "invalid address slot");
        return args[static_cast<size_t>(addr.bits)];
    }

    BuilderState& get_builder(Frame& f, std::vector<Slot>& args, const Slot& addr) {
        if (addr.tag == SlotTag::BuilderRef) {
            f.require(addr.bits > 0 && addr.bits <= builders.size(), "invalid builder ref");
            return builders[static_cast<size_t>(addr.bits - 1)];
        }
        auto& loc = resolve_addr(f, args, addr);
        if (loc.tag == SlotTag::Empty) {
            builders.emplace_back();
            loc.tag = SlotTag::BuilderRef;
            loc.bits = builders.size();
        }
        f.require(loc.tag == SlotTag::BuilderRef && loc.bits > 0 && loc.bits <= builders.size(),
                  "expected builder local");
        return builders[static_cast<size_t>(loc.bits - 1)];
    }

    int32_t run_core_leaf(Frame& f, const Instruction& ins, const Function& leaf) {
        const auto right = f.i4();
        const auto left = f.i4();
        const Activation active(host, leaf);
        std::vector<int32_t> st;
        for (const auto& op : leaf.code) {
            if (!fuel) f.fail(7, "LINQ instruction budget");
            --fuel;
            switch (op.op) {
            case 0x02: st.push_back(left); break;
            case 0x03: st.push_back(right); break;
            case 0xfe02: {
                const auto b = st.back(); st.pop_back();
                const auto a = st.back(); st.pop_back();
                st.push_back(a > b ? 1 : 0);
                break;
            }
            case 0xfe04: {
                const auto b = st.back(); st.pop_back();
                const auto a = st.back(); st.pop_back();
                st.push_back(a < b ? 1 : 0);
                break;
            }
            case 0x2a:
                f.require(st.size() == 1, "invalid core leaf return");
                return st.back();
            default:
                f.fail(5, "unsupported core leaf op");
            }
        }
        (void)ins;
        f.fail(3, "core leaf fell through");
    }

    void run_static_field(Frame& f, const Instruction& ins, const Edge& edge, uint32_t depth) {
        auto* st = host.statics;
        f.require(st != nullptr, "missing sequence statics");
        if (edge.op == Op::ResourceManagerField) {
            if (ins.op == 0x7e) {
                Slot s;
                s.tag = SlotTag::Manager;
                s.bits = st->resource_manager_type;
                f.push(s);
            } else {
                st->resource_manager_type = static_cast<uint32_t>(f.pop(SlotTag::Manager).bits);
            }
            return;
        }
        if (edge.op == Op::ResourceKeysField) {
            if (ins.op == 0x80) {
                st->use_resource_keys = f.i4() != 0;
                return;
            }
            if (!st->use_resource_keys.has_value()) {
                f.require(edge.local && edge.method && depth > 1, "missing SR.cctor");
                if (host.audit) host.audit(f.image, f.method, ins.il, ins.operand, f.image, *edge.method, "enter");
                try {
                    run(*edge.local, {}, depth - 1);
                    if (host.audit) host.audit(f.image, f.method, ins.il, ins.operand, f.image, *edge.method, "return");
                } catch (...) {
                    if (host.audit) host.audit(f.image, f.method, ins.il, ins.operand, f.image, *edge.method, "unwind");
                    throw;
                }
            }
            f.push(Slot::i32(st->use_resource_keys.value_or(false) ? 1 : 0));
            return;
        }
        if (edge.op == Op::SizeSwitchField) {
            if (ins.op == 0x80) {
                st->size_optimized = f.i4() != 0;
                return;
            }
            if (!st->size_optimized.has_value()) {
                f.require(edge.local && edge.method && depth > 1, "missing Enumerable.cctor");
                if (host.audit) host.audit(f.image, f.method, ins.il, ins.operand, f.image, *edge.method, "enter");
                try {
                    run(*edge.local, {}, depth - 1);
                    if (host.audit) host.audit(f.image, f.method, ins.il, ins.operand, f.image, *edge.method, "return");
                } catch (...) {
                    if (host.audit) host.audit(f.image, f.method, ins.il, ins.operand, f.image, *edge.method, "unwind");
                    throw;
                }
            }
            f.push(Slot::i32(st->size_optimized.value_or(false) ? 1 : 0));
            return;
        }
        f.fail(5, "unsupported static field");
    }

    void run_instance_field(Frame& f, std::vector<Slot>& args, const Instruction& ins, const Edge& edge) {
        const auto op = ins.op;
        // Builder fields
        if (edge.op >= Op::BuilderSegmentsField && edge.op <= Op::BuilderCurSegField) {
            if (op == 0x7c) {
                const auto recv = f.take();
                auto& b = get_builder(f, args, recv);
                if (edge.op == Op::BuilderSegmentsField) {
                    if (!b.segments_buf) b.segments_buf = alloc_scratch(27);
                    Slot s;
                    s.tag = SlotTag::Inline27Ref;
                    s.bits = b.segments_buf;
                    f.push(s);
                    return;
                }
                if (edge.op == Op::BuilderCurSegField) {
                    // Address of _currentSegment Span<int>
                    Slot s;
                    s.tag = SlotTag::BuilderRef;
                    s.bits = recv.tag == SlotTag::BuilderRef ? recv.bits
                             : resolve_addr(f, args, recv).bits;
                    s.a = 1; // _currentSegment marker
                    f.push(s);
                    return;
                }
                f.fail(5, "unsupported builder ldflda");
            }
            if (op == 0x7d) {
                const auto val = f.take();
                const auto recv = f.take();
                auto& b = get_builder(f, args, recv);
                switch (edge.op) {
                case Op::BuilderSegCountField: b.segments_count = static_cast<int32_t>(val.bits); break;
                case Op::BuilderFinishedField: b.count_finished = static_cast<int32_t>(val.bits); break;
                case Op::BuilderCurrentCountField: b.count_current = static_cast<int32_t>(val.bits); break;
                case Op::BuilderFirstSegField:
                    f.require(val.tag == SlotTag::Span, "expected span for _firstSegment");
                    b.first_buf = static_cast<uint32_t>(val.bits);
                    b.first_off = val.a;
                    b.first_len = val.b;
                    break;
                case Op::BuilderCurSegField:
                    f.require(val.tag == SlotTag::Span, "expected span for _currentSegment");
                    b.cur_buf = static_cast<uint32_t>(val.bits);
                    b.cur_off = val.a;
                    b.cur_len = val.b;
                    break;
                default: f.fail(5, "unsupported builder stfld");
                }
                return;
            }
            // ldfld
            const auto recv = f.take();
            auto& b = get_builder(f, args, recv);
            switch (edge.op) {
            case Op::BuilderSegCountField: f.push(Slot::i32(b.segments_count)); break;
            case Op::BuilderFinishedField: f.push(Slot::i32(b.count_finished)); break;
            case Op::BuilderCurrentCountField: f.push(Slot::i32(b.count_current)); break;
            case Op::BuilderFirstSegField: f.push(Slot::span(b.first_buf, b.first_off, b.first_len)); break;
            case Op::BuilderCurSegField: f.push(Slot::span(b.cur_buf, b.cur_off, b.cur_len)); break;
            default: f.fail(5, "unsupported builder ldfld");
            }
            return;
        }

        // Iterator / StateMachine object fields
        if (op == 0x7c) {
            const auto recv = f.pop(SlotTag::ExtraObj);
            f.require(recv.obj != nullptr && edge.op == Op::IterCurrentField, "expected _current ldflda");
            Slot s;
            s.tag = SlotTag::ExtraObj;
            s.obj = recv.obj;
            s.a = 1; // _current address marker for initobj
            f.push(s);
            return;
        }
        if (op == 0x7d) {
            const auto val = f.take();
            const auto recv = f.pop(SlotTag::ExtraObj);
            f.require(recv.obj != nullptr, "null iterator receiver");
            auto& o = *recv.obj;
            switch (edge.op) {
            case Op::IterStateField: o.state = static_cast<int32_t>(val.bits); break;
            case Op::IterThreadField: o.thread_id = static_cast<int32_t>(val.bits); break;
            case Op::IterCurrentField: o.current = static_cast<int32_t>(val.bits); break;
            case Op::IterIndexField: o.index = static_cast<int32_t>(val.bits); break;
            case Op::IterParamSourceField: o.param_source = val.handle; break;
            case Op::IterSourceField: o.source = val.handle; break;
            case Op::IterParamPredField: o.param_predicate = val.handle; break;
            case Op::IterPredField: o.predicate = val.handle; break;
            case Op::IterBufferField:
                if (val.bits == 0) o.buffer_array = 0;
                else {
                    f.require(val.tag == SlotTag::Array && (val.bits & managed_array_tag) != 0,
                              "expected managed array for _buffer");
                    o.buffer_array = static_cast<uint32_t>(val.bits) & ~managed_array_tag;
                }
                break;
            case Op::IterInnerField:
                if (val.tag == SlotTag::Cursor) {
                    o.inner_cursor = val.cursor;
                    o.inner_extra = val.obj;
                } else {
                    f.require(val.bits == 0, "expected null or cursor");
                    o.inner_cursor.reset();
                    o.inner_extra.reset();
                }
                break;
            default: f.fail(5, "unsupported iterator stfld");
            }
            return;
        }
        // ldfld
        const auto recv = f.pop(SlotTag::ExtraObj);
        f.require(recv.obj != nullptr, "null iterator receiver");
        const auto& o = *recv.obj;
        switch (edge.op) {
        case Op::IterStateField: f.push(Slot::i32(o.state)); break;
        case Op::IterThreadField: f.push(Slot::i32(o.thread_id)); break;
        case Op::IterCurrentField: f.push(Slot::i32(o.current)); break;
        case Op::IterIndexField: f.push(Slot::i32(o.index)); break;
        case Op::IterParamSourceField: f.push(Slot::source(o.param_source)); break;
        case Op::IterSourceField: f.push(Slot::source(o.source)); break;
        case Op::IterParamPredField: f.push(Slot::delegate(o.param_predicate)); break;
        case Op::IterPredField: f.push(Slot::delegate(o.predicate)); break;
        case Op::IterBufferField:
            f.push(Slot::array(o.buffer_array ? (managed_array_tag | o.buffer_array) : 0u));
            break;
        case Op::IterInnerField: {
            Slot s;
            s.tag = SlotTag::Cursor;
            s.cursor = o.inner_cursor;
            s.obj = o.inner_extra;
            s.bits = (s.cursor || s.obj) ? 1u : 0u;
            f.push(std::move(s));
            break;
        }
        default: f.fail(5, "unsupported iterator ldfld");
        }
    }

    Slot read_span_from_addr(Frame& f, std::vector<Slot>& args, const Slot& addr) {
        if (addr.tag == SlotTag::BuilderRef && addr.a == 1) {
            const auto& b = builders.at(static_cast<size_t>(addr.bits - 1));
            return Slot::span(b.cur_buf, b.cur_off, b.cur_len);
        }
        const auto& s = resolve_addr(f, args, addr);
        f.require(s.tag == SlotTag::Span, "expected span at address");
        return s;
    }

    void run_call(Frame& f, std::vector<Slot>& args, const Instruction& ins, const Edge& edge, uint32_t depth) {
        f.require(edge.op != Op::Unreachable && edge.method != nullptr, "unresolved LINQ extra call");
        const auto& callee = *edge.method;
        const auto call_il = ins.il + (ins.constraint ? 6u : 0u);

        // Helper for recording enter/return/unwind on nested managed IL calls.
        const auto audit_enter = [&](const Image& to_img, const Method& to_m) {
            if (host.audit) host.audit(f.image, f.method, call_il, ins.operand, to_img, to_m, "enter");
        };
        const auto audit_exit = [&](const Image& to_img, const Method& to_m, bool failed) {
            if (host.audit) host.audit(f.image, f.method, call_il, ins.operand, to_img, to_m,
                                       failed ? "unwind" : "return");
        };
        const auto audit_service = [&]() {
            if (host.audit) host.audit(f.image, f.method, call_il, ins.operand, graph.core.image, callee, "service");
        };

        // 1. CoreLib comparison leaf (Int32::op_LessThan / op_GreaterThan)
        if (edge.op == Op::CoreLeaf) {
            f.require(edge.leaf != nullptr, "missing core leaf");
            audit_enter(graph.core.image, callee);
            try {
                const auto res = run_core_leaf(f, ins, *edge.leaf);
                audit_exit(graph.core.image, callee, false);
                f.push(Slot::i32(res));
            } catch (...) {
                audit_exit(graph.core.image, callee, true);
                throw;
            }
            return;
        }

        // 2. Enumerable::TryGetSpan<int> (reuses verified LinkedTrySpan)
        if (edge.op == Op::TrySpan) {
            f.require(graph.try_span != nullptr, "missing TryGetSpan graph");
            const auto out_addr = f.take();
            const auto src = f.pop(SlotTag::Source);
            f.require(!src.handle.is_null(), "null TryGetSpan source");
            const auto kind = host.span_source(src.handle);
            const SpanView* staged = nullptr;
            audit_enter(graph.linq.image, callee);
            bool ok = false;
            try {
                const auto borrow = [&](SpanSource s) {
                    f.require(s == kind, "span source mismatch");
                    staged = &host.borrow_span(src.handle, s);
                };
                const auto report = [&](const Instruction& at, const Method& svc) {
                    if (host.audit) host.audit(graph.linq.image, callee, at.il, at.operand,
                                               graph.core.image, svc, "service");
                };
                ok = graph.try_span->run(kind, fuel, borrow, report);
                audit_exit(graph.linq.image, callee, false);
            } catch (...) {
                audit_exit(graph.linq.image, callee, true);
                throw;
            }
            auto& dest = resolve_addr(f, args, out_addr);
            if (ok) {
                f.require(staged != nullptr, "TryGetSpan returned true without borrow");
                borrowed = staged;
                dest = Slot::span(borrowed_span_tag, 0, borrowed->length);
            } else {
                dest = Slot::span(0, 0, 0);
            }
            f.push(Slot::i32(ok ? 1 : 0));
            return;
        }

        // 3. Direct nested System.Linq.dll IL call (static or instance)
        if (edge.op == Op::LocalCall || edge.op == Op::IterCall || edge.op == Op::IterClone ||
            edge.op == Op::IterDisposeVirt || edge.op == Op::IterToArray) {
            const Body* target_body = edge.local;
            const Method* target_method = &callee;
            std::vector<Slot> call_args;
            if (edge.op == Op::IterToArray) {
                const auto recv = f.pop(SlotTag::Source);
                auto extra = host.find_iterator(recv.handle);
                f.require(extra && extra->graph && extra->graph->iter_to_array, "missing Iterator.ToArray");
                target_body = extra->graph->iter_to_array;
                target_method = target_body->fn.method;
                call_args.push_back(Slot::extra_obj(std::move(extra)));
            } else if (edge.op == Op::IterClone) {
                const auto recv = f.pop(SlotTag::ExtraObj);
                f.require(recv.obj && recv.obj->graph && recv.obj->graph->iter_clone, "missing Iterator.Clone");
                target_body = recv.obj->graph->iter_clone;
                target_method = target_body->fn.method;
                call_args.push_back(recv);
            } else if (edge.op == Op::IterDisposeVirt) {
                const auto recv = f.pop(SlotTag::ExtraObj);
                f.require(recv.obj && recv.obj->graph && recv.obj->graph->iter_dispose, "missing Iterator.Dispose");
                target_body = recv.obj->graph->iter_dispose;
                target_method = target_body->fn.method;
                call_args.push_back(recv);
            } else {
                const bool instance = (callee.flags & 0x10u) == 0;
                const uint32_t total = callee.parameter_count + (instance ? 1u : 0u);
                call_args.resize(total);
                for (uint32_t i = total; i > 0; --i) call_args[i - 1] = f.take();
                // For Builder methods receiving a local address to SegmentedArrayBuilder<int>,
                // materialize the BuilderRef index in the caller frame so the callee shares it.
                if (instance && !call_args.empty() &&
                    (call_args[0].tag == SlotTag::LocalAddr || call_args[0].tag == SlotTag::ArgAddr)) {
                    auto& b_slot = resolve_addr(f, args, call_args[0]);
                    if (b_slot.tag == SlotTag::Empty) {
                        builders.emplace_back();
                        b_slot.tag = SlotTag::BuilderRef;
                        b_slot.bits = builders.size();
                    }
                    if (b_slot.tag == SlotTag::BuilderRef) {
                        call_args[0] = b_slot;
                    }
                }
                // For InlineArrayAsSpan / InlineArrayAsReadOnlySpan: arg 0 may be LocalAddr to InlineArray8<int>
                if (!instance && !call_args.empty() && call_args[0].tag == SlotTag::LocalAddr) {
                    const auto& loc = f.local(static_cast<uint32_t>(call_args[0].bits));
                    if (loc.tag == SlotTag::Inline8Ref) call_args[0] = loc;
                }
            }
            f.require(target_body != nullptr && target_method != nullptr, "missing nested LINQ body");
            audit_enter(*target_body->fn.origin, *target_method);
            Slot ret;
            try {
                // If entering another Graph's method (e.g. Reverse().Reverse() calling inner ReverseIterator::ToArray),
                // run with that object's Graph so all its edges resolve cleanly.
                if (edge.op == Op::IterToArray && call_args[0].obj->graph.get() != &graph) {
                    Runner nested(*call_args[0].obj->graph, host, fuel);
                    ret = nested.run(*target_body, std::move(call_args), depth - 1);
                } else {
                    ret = run(*target_body, std::move(call_args), depth - 1);
                }
                audit_exit(*target_body->fn.origin, *target_method, false);
            } catch (...) {
                audit_exit(*target_body->fn.origin, *target_method, true);
                throw;
            }
            if (ret.tag != SlotTag::Empty) f.push(std::move(ret));
            return;
        }

        // 4. newobj on ReverseIterator`1 or compiler-generated SkipWhile/TakeWhile state machine
        if (edge.op == Op::NewReverseIter || edge.op == Op::NewStateMachine) {
            f.require(edge.local != nullptr, "missing iterator ctor body");
            const auto arg = f.take();
            auto obj = std::make_shared<LinqExtraObject>();
            if (edge.op == Op::NewReverseIter) {
                obj->kind = LinqExtraObject::Kind::ReverseIterator;
            } else {
                switch (graph.entry) {
                case LinkedLinqExtra::Entry::SkipWhile:
                    obj->kind = LinqExtraObject::Kind::SkipWhileIterator; break;
                case LinkedLinqExtra::Entry::SkipWhileIndexed:
                    obj->kind = LinqExtraObject::Kind::SkipWhileIndexedIterator; break;
                case LinkedLinqExtra::Entry::TakeWhile:
                    obj->kind = LinqExtraObject::Kind::TakeWhileIterator; break;
                case LinkedLinqExtra::Entry::TakeWhileIndexed:
                    obj->kind = LinqExtraObject::Kind::TakeWhileIndexedIterator; break;
                default:
                    f.fail(3, "unexpected state machine entry");
                }
            }
            const auto receiver = Slot::extra_obj(obj);
            audit_enter(graph.linq.image, callee);
            try {
                run(*edge.local, {receiver, arg}, depth - 1);
                audit_exit(graph.linq.image, callee, false);
            } catch (...) {
                audit_exit(graph.linq.image, callee, true);
                throw;
            }
            f.push(receiver);
            return;
        }

        // 5. Nested LinkedLinqExtra iterator dispatch on IEnumerable<T>/IEnumerator<T>/IDisposable
        if (edge.op == Op::GetEnumerator) {
            const auto src = f.pop(SlotTag::Source);
            if (src.handle.is_null()) {
                raise({{6, f.method.token, ins.il, "System.NullReferenceException", &f.image}, {}});
            }
            if (auto extra = host.find_iterator(src.handle)) {
                f.require(extra->graph && extra->graph->iter_get_enum, "missing nested GetEnumerator");
                const auto& m = *extra->graph->iter_get_enum->fn.method;
                audit_enter(extra->graph->linq.image, m);
                Slot res;
                try {
                    Runner nested(*extra->graph, host, fuel);
                    res = nested.run(*extra->graph->iter_get_enum, {Slot::extra_obj(extra)}, depth - 1);
                    audit_exit(extra->graph->linq.image, m, false);
                } catch (...) {
                    audit_exit(extra->graph->linq.image, m, true);
                    throw;
                }
                f.require(res.tag == SlotTag::ExtraObj && res.obj != nullptr, "invalid nested enumerator");
                if (!res.obj->graph) res.obj->graph = extra->graph;
                Slot c;
                c.tag = SlotTag::Cursor;
                c.obj = std::move(res.obj);
                c.bits = 1;
                f.push(std::move(c));
                return;
            }
            audit_service();
            SequenceServiceSite site{&f.image, &f.method, &ins};
            auto cur = host.open_cursor(src.handle, &site);
            Slot c;
            c.tag = SlotTag::Cursor;
            c.cursor = std::move(cur);
            c.bits = c.cursor ? 1u : 0u;
            f.push(std::move(c));
            return;
        }
        if (edge.op == Op::MoveNext || edge.op == Op::Current || edge.op == Op::Dispose) {
            const auto c = f.pop(SlotTag::Cursor);
            if (!c.bits || (!c.obj && !c.cursor)) {
                raise({{6, f.method.token, ins.il, "System.NullReferenceException", &f.image}, {}});
            }
            if (c.obj) {
                f.require(c.obj->graph != nullptr, "missing nested iterator graph");
                const Body* target_body = edge.op == Op::MoveNext ? c.obj->graph->iter_move_next
                                        : edge.op == Op::Current  ? c.obj->graph->iter_current
                                                                  : c.obj->graph->iter_dispose;
                f.require(target_body != nullptr, "missing nested iterator method");
                const auto& m = *target_body->fn.method;
                audit_enter(c.obj->graph->linq.image, m);
                Slot res;
                try {
                    Runner nested(*c.obj->graph, host, fuel);
                    res = nested.run(*target_body, {Slot::extra_obj(c.obj)}, depth - 1);
                    audit_exit(c.obj->graph->linq.image, m, false);
                } catch (...) {
                    audit_exit(c.obj->graph->linq.image, m, true);
                    throw;
                }
                if (edge.op != Op::Dispose) f.push(std::move(res));
                return;
            }
            audit_service();
            SequenceServiceSite site{&f.image, &f.method, &ins};
            if (edge.op == Op::MoveNext) f.push(Slot::i32(c.cursor->move_next(&site) ? 1 : 0));
            else if (edge.op == Op::Current) f.push(Slot::i32(c.cursor->current(&site)));
            else c.cursor->dispose(&site);
            return;
        }

        // 6. CoreLib services (record "service" event and execute service semantics)
        audit_service();
        SequenceServiceSite site{&f.image, &f.method, &ins};
        switch (edge.op) {
        case Op::ObjectCtor:
            f.take();
            return;
        case Op::ThreadId:
            f.push(Slot::i32(static_cast<int32_t>(host.thread_id())));
            return;
        case Op::LookupSwitch: {
            const auto out_addr = f.take();
            const auto name = f.pop(SlotTag::String);
            f.require(name.text != nullptr, "missing switch name");
            const auto found = host.lookup_switch(*name.text);
            resolve_addr(f, args, out_addr) = Slot::i32(found.value_or(false) ? 1 : 0);
            f.push(Slot::i32(found.has_value() ? 1 : 0));
            return;
        }
        case Op::FromHandle: {
            const auto h = f.pop(SlotTag::Handle);
            Slot s;
            s.tag = SlotTag::Type;
            s.bits = h.bits;
            f.push(s);
            return;
        }
        case Op::NewManager: {
            const auto t = f.pop(SlotTag::Type);
            f.require((t.bits >> 24) == 2u && graph.linq.classes.count(static_cast<uint32_t>(t.bits)),
                      "invalid resource manager type");
            Slot s;
            s.tag = SlotTag::Manager;
            s.bits = t.bits;
            f.push(s);
            return;
        }
        case Op::GetString: {
            const auto key = f.pop(SlotTag::String);
            const auto mgr = f.pop(SlotTag::Manager);
            f.require(key.text != nullptr && mgr.bits != 0, "invalid resource lookup");
            resource = linked_resource(graph.linq, static_cast<uint32_t>(mgr.bits), *key.text);
            Slot s;
            s.tag = SlotTag::String;
            s.text = &resource;
            f.push(s);
            return;
        }
        case Op::NewArgumentNull: {
            const auto param = f.pop(SlotTag::String);
            Slot s;
            s.tag = SlotTag::Exception;
            s.bits = 1;
            s.text = param.text;
            f.push(s);
            return;
        }
        case Op::NewInvalidOperation: {
            const auto msg = f.pop(SlotTag::String);
            Slot s;
            s.tag = SlotTag::Exception;
            s.bits = 2;
            s.text = msg.text;
            f.push(s);
            return;
        }
        case Op::NewOverflow: {
            Slot s; s.tag = SlotTag::Exception; s.bits = 0; f.push(s); return;
        }
        case Op::NewNotSupported: {
            Slot s; s.tag = SlotTag::Exception; s.bits = 3; f.push(s); return;
        }
        case Op::NewOutOfMemory: {
            Slot s; s.tag = SlotTag::Exception; s.bits = 4; f.push(s); return;
        }
        case Op::Vector128Accel:
            f.push(Slot::i32(0));
            return;
        case Op::ArrayEmpty:
            f.push(Slot::array(managed_array_tag | host.empty_array()));
            return;
        case Op::ArrayMaxLength:
            f.push(Slot::i32(0x7fffffc7));
            return;
        case Op::ArrayReverse: {
            const auto arr = f.pop(SlotTag::Array);
            if (!arr.bits) raise({{6, f.method.token, ins.il, "System.ArgumentNullException", &f.image}, u"array"});
            const auto len = buf_length(static_cast<uint32_t>(arr.bits), f);
            for (uint32_t lo = 0, hi = len; lo + 1 < hi; ++lo, --hi) {
                const auto a = buf_get(static_cast<uint32_t>(arr.bits), lo, f);
                const auto b = buf_get(static_cast<uint32_t>(arr.bits), hi - 1, f);
                buf_set(static_cast<uint32_t>(arr.bits), lo, b, f);
                buf_set(static_cast<uint32_t>(arr.bits), hi - 1, a, f);
            }
            return;
        }
        case Op::ArrayClear: {
            if (callee.parameter_count == 3) {
                const auto len = f.i4();
                const auto idx = f.i4();
                const auto arr = f.pop(SlotTag::Array);
                for (int32_t k = 0; k < len; ++k)
                    buf_set(static_cast<uint32_t>(arr.bits), static_cast<uint32_t>(idx + k), 0, f);
            } else {
                const auto arr = f.pop(SlotTag::Array);
                const auto len = buf_length(static_cast<uint32_t>(arr.bits), f);
                for (uint32_t k = 0; k < len; ++k) buf_set(static_cast<uint32_t>(arr.bits), k, 0, f);
            }
            return;
        }
        case Op::GcAllocArray: {
            (void)f.i4(); // pinned flag
            const auto len = f.i4();
            f.push(Slot::array(managed_array_tag | host.alloc_array(len)));
            return;
        }
        case Op::IsRefOrContainsRefs:
            f.push(Slot::i32(0)); // Int32 is unmanaged
            return;
        case Op::MathMinI64: {
            const auto b = f.i8();
            const auto a = f.i8();
            f.push(Slot::i64(a < b ? a : b));
            return;
        }
        case Op::MathMaxI64: {
            const auto b = f.i8();
            const auto a = f.i8();
            f.push(Slot::i64(a > b ? a : b));
            return;
        }
        case Op::SpanFromArray:
        case Op::RoSpanFromArray: {
            const auto arr = f.pop(SlotTag::Array);
            const auto id = static_cast<uint32_t>(arr.bits);
            const auto len = id ? buf_length(id, f) : 0u;
            f.push(Slot::span(id, 0, len));
            return;
        }
        case Op::RoSpanFromSpan:
            f.push(f.pop(SlotTag::Span));
            return;
        case Op::SpanLength:
        case Op::RoSpanLength: {
            const auto sp = read_span_from_addr(f, args, f.take());
            f.push(Slot::i32(static_cast<int32_t>(sp.b)));
            return;
        }
        case Op::RoSpanIsEmpty: {
            const auto sp = read_span_from_addr(f, args, f.take());
            f.push(Slot::i32(sp.b == 0 ? 1 : 0));
            return;
        }
        case Op::SpanItem:
        case Op::RoSpanItem: {
            const auto idx = static_cast<uint32_t>(f.i4());
            const auto sp = read_span_from_addr(f, args, f.take());
            f.require(idx < sp.b, "span indexer OOB");
            f.push(Slot::elem_ref(static_cast<uint32_t>(sp.bits), sp.a + idx));
            return;
        }
        case Op::SpanSlice1:
        case Op::RoSpanSlice1: {
            const auto start = static_cast<uint32_t>(f.i4());
            const auto sp = read_span_from_addr(f, args, f.take());
            f.require(start <= sp.b, "span slice OOB");
            f.push(Slot::span(static_cast<uint32_t>(sp.bits), sp.a + start, sp.b - start));
            return;
        }
        case Op::SpanSlice2:
        case Op::RoSpanSlice2: {
            const auto len = static_cast<uint32_t>(f.i4());
            const auto start = static_cast<uint32_t>(f.i4());
            const auto sp = read_span_from_addr(f, args, f.take());
            f.require(start <= sp.b && len <= sp.b - start, "span slice(2) OOB");
            f.push(Slot::span(static_cast<uint32_t>(sp.bits), sp.a + start, len));
            return;
        }
        case Op::SpanCopyTo:
        case Op::RoSpanCopyTo: {
            const auto dst = f.pop(SlotTag::Span);
            const auto src = read_span_from_addr(f, args, f.take());
            f.require(src.b <= dst.b, "span CopyTo destination too short");
            for (uint32_t k = 0; k < src.b; ++k) {
                const auto v = buf_get(static_cast<uint32_t>(src.bits), src.a + k, f);
                buf_set(static_cast<uint32_t>(dst.bits), dst.a + k, v, f);
            }
            return;
        }
        case Op::UnsafeAsRef:
        case Op::UnsafeAs:
            return; // pass-through reference token on top of stack
        case Op::CreateSpan:
        case Op::CreateRoSpan: {
            const auto len = static_cast<uint32_t>(f.i4());
            const auto ref = f.take();
            f.require(ref.tag == SlotTag::Inline8Ref || ref.tag == SlotTag::Inline27Ref,
                      "expected inline array ref");
            f.push(Slot::span(static_cast<uint32_t>(ref.bits), 0, len));
            return;
        }
        case Op::ArrayPoolShared: {
            Slot s; s.tag = SlotTag::ArrayPool; s.bits = 1; f.push(s); return;
        }
        case Op::ArrayPoolRent: {
            const auto len = f.i4();
            f.pop(SlotTag::ArrayPool);
            f.require(len >= 0, "negative ArrayPool.Rent");
            f.push(Slot::array(alloc_scratch(static_cast<size_t>(len))));
            return;
        }
        case Op::ArrayPoolReturn: {
            (void)f.i4(); // clearArray
            const auto arr = f.pop(SlotTag::Array);
            f.pop(SlotTag::ArrayPool);
            if (arr.bits > 0 && arr.bits <= scratch.size()) {
                scratch[static_cast<size_t>(arr.bits - 1)].clear();
            }
            return;
        }
        case Op::CollectionCount: {
            const auto src = f.pop(SlotTag::Source);
            f.push(Slot::i32(host.collection_count(src.handle, &site)));
            return;
        }
        case Op::CollectionCopyTo: {
            const auto idx = f.i4();
            const auto dst = f.pop(SlotTag::Array);
            const auto src = f.pop(SlotTag::Source);
            f.require((dst.bits & managed_array_tag) != 0, "expected managed array for CopyTo");
            host.collection_copy_to(src.handle, static_cast<uint32_t>(dst.bits) & ~managed_array_tag, idx, &site);
            return;
        }
        case Op::Func1Invoke: {
            const auto a = f.i4();
            const auto fn = f.pop(SlotTag::Delegate);
            f.require(!fn.handle.is_null(), "null Func<int,T>");
            f.push(Slot::i32(host.invoke_func1(fn.handle, a, &site)));
            return;
        }
        case Op::Func2Invoke: {
            const auto b = f.i4();
            const auto a = f.i4();
            const auto fn = f.pop(SlotTag::Delegate);
            f.require(!fn.handle.is_null(), "null Func<int,int,T>");
            f.push(Slot::i32(host.invoke_func2(fn.handle, a, b, &site)));
            return;
        }
        default:
            f.fail(5, "unhandled LINQ extra service");
        }
    }

    struct ActiveRoots final : LinqExtraRoots {
        const LinqExtraRoots** head;
        const Frame& frame;
        const std::vector<Slot>& arguments;

        ActiveRoots(const LinqExtraHost& services, const Frame& executing, const std::vector<Slot>& values)
            : head(services.roots), frame(executing), arguments(values) {
            if (head) {
                previous = *head;
                *head = this;
            }
        }

        ~ActiveRoots() override { if (head) *head = previous; }
        ActiveRoots(const ActiveRoots&) = delete;
        ActiveRoots& operator=(const ActiveRoots&) = delete;

        void append(std::vector<uint64_t>& roots, std::set<uint32_t>& delegates,
                    std::set<uint32_t>& lists) const override {
            const auto retain = [&](const Slot& slot) {
                if (slot.obj) slot.obj->append_roots(roots, delegates, lists);
                if (slot.cursor) slot.cursor->append_roots(roots, delegates, lists);
                if ((slot.tag == SlotTag::Array || slot.tag == SlotTag::Span || slot.tag == SlotTag::ElemRef)
                    && (slot.bits & managed_array_tag)) {
                    roots.push_back(static_cast<uint32_t>(slot.bits) & ~managed_array_tag);
                }
                const auto id = slot.handle.bits;
                if (!id) return;
                switch (slot.handle.kind) {
                case Kind::Array: case Kind::Object: roots.push_back(id); break;
                case Kind::IntList: lists.insert(id); break;
                case Kind::Delegate: delegates.insert(id); break;
                default: break;
                }
            };
            for (const auto& slot : arguments) retain(slot);
            for (const auto& slot : frame.locals) retain(slot);
            for (const auto& slot : frame.stack) retain(slot);
        }
    };

    Slot run(const Body& node, std::vector<Slot> args, uint32_t depth) {
        const auto& fn = node.fn;
        Frame f(fn);
        if (!depth) f.fail(7, "LINQ extra call depth limit");
        const Activation active(host, fn);
        const ActiveRoots live(host, f, args);
        uint32_t pc = 0, resume = 0;
        std::exception_ptr pending;

        const auto in_try = [&] {
            if (fn.handlers.empty()) return false;
            const auto& h = fn.handlers.front();
            return pc > h.begin && pc <= h.end;
        };

        while (pc < fn.code.size()) {
            const auto& edge = node.edges[pc];
            const auto& ins = fn.code[pc++];
            f.il = ins.il;
            if (edge.op == Op::Unreachable) f.fail(5, "excluded LINQ extra branch");
            if (!fuel) f.fail(7, "LINQ extra instruction budget");
            --fuel;
            const auto arg = ins.operand;
            const auto op = ins.op;

            switch (op) {
            case 0x00: break; // nop
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                f.require(arg < args.size(), "ldarg out of range");
                f.push(args[arg]);
                break;
            case 0x0f: {
                f.require(arg < args.size(), "ldarga out of range");
                Slot s; s.tag = SlotTag::ArgAddr; s.bits = arg; f.push(s);
                break;
            }
            case 0x10:
                f.require(arg < args.size(), "starg out of range");
                args[arg] = f.take();
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                f.push(f.local(arg));
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                f.local(arg) = f.take();
                break;
            case 0x12: {
                Slot s; s.tag = SlotTag::LocalAddr; s.bits = arg; f.push(s);
                break;
            }
            case 0x14: {
                Slot s; s.tag = SlotTag::I32; s.bits = 0; f.push(s);
                break;
            }
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
            case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                f.push(Slot::i32(static_cast<int32_t>(arg)));
                break;
            case 0x25: {
                const auto v = f.take();
                f.push(v);
                f.push(v);
                break;
            }
            case 0x26:
                f.take();
                break;
            case 0x72: {
                Slot s; s.tag = SlotTag::String; s.text = &edge.literal; f.push(s);
                break;
            }
            case 0xd0: {
                Slot s; s.tag = SlotTag::Handle; s.bits = edge.tag; f.push(s);
                break;
            }
            case 0x7e: case 0x80:
                if (edge.op == Op::StringEmptyField) {
                    static const std::u16string empty_str;
                    Slot s; s.tag = SlotTag::String; s.text = &empty_str; f.push(s);
                } else {
                    run_static_field(f, ins, edge, depth);
                }
                break;
            case 0x7b: case 0x7c: case 0x7d:
                run_instance_field(f, args, ins, edge);
                break;
            case 0x75: {
                const auto val = f.take();
                if (edge.op == Op::IsInstArray) {
                    if (val.tag == SlotTag::Source && val.handle.kind == Kind::Array && val.handle.bits != 0) {
                        f.push(Slot::array(managed_array_tag | val.handle.bits));
                    } else if (val.tag == SlotTag::Array && val.bits != 0) {
                        f.push(val);
                    } else {
                        f.push(Slot::array(0));
                    }
                } else if (edge.op == Op::IsInstIterator) {
                    const auto extra = (val.tag == SlotTag::Source && !val.handle.is_null())
                                       ? host.find_iterator(val.handle) : nullptr;
                    const bool is_iter = extra && extra->kind == LinqExtraObject::Kind::ReverseIterator;
                    f.push(is_iter ? val : Slot::source({}));
                } else if (edge.op == Op::IsInstCollection) {
                    const bool is_coll = val.tag == SlotTag::Source && !val.handle.is_null() &&
                                         host.is_collection(val.handle);
                    f.push(is_coll ? val : Slot::source({}));
                } else {
                    f.fail(5, "unsupported isinst");
                }
                break;
            }
            case 0xfe15: {
                const auto addr = f.take();
                if (edge.op == Op::InitInline8) {
                    auto& loc = resolve_addr(f, args, addr);
                    loc.tag = SlotTag::Inline8Ref;
                    loc.bits = alloc_scratch(8);
                } else if (edge.op == Op::InitInline27) {
                    f.require(addr.tag == SlotTag::Inline27Ref, "expected Inline27Ref");
                    auto& vec = scratch.at(static_cast<size_t>(addr.bits - 1));
                    std::fill(vec.begin(), vec.end(), 0);
                } else if (edge.op == Op::InitElement) {
                    if (addr.tag == SlotTag::ExtraObj && addr.obj && addr.a == 1) {
                        addr.obj->current = 0;
                    } else {
                        resolve_addr(f, args, addr) = Slot::i32(0);
                    }
                } else {
                    f.fail(5, "unsupported initobj");
                }
                break;
            }
            case 0x8d: {
                const auto len = f.i4();
                f.push(Slot::array(managed_array_tag | host.alloc_array(len)));
                break;
            }
            case 0x8e: {
                const auto arr = f.take();
                uint32_t len = 0;
                if (arr.tag == SlotTag::Source) {
                    f.require(arr.handle.kind == Kind::Array && arr.handle.bits != 0, "expected array for ldlen");
                    len = static_cast<uint32_t>(host.array_length(arr.handle.bits));
                } else {
                    f.require(arr.tag == SlotTag::Array && arr.bits != 0, "expected array for ldlen");
                    len = buf_length(static_cast<uint32_t>(arr.bits), f);
                }
                f.push(Slot::native(len));
                break;
            }
            case 0x69: {
                const auto v = f.take();
                f.push(Slot::i32(static_cast<int32_t>(static_cast<uint32_t>(v.bits))));
                break;
            }
            case 0x6a:
                f.push(Slot::i64(static_cast<int64_t>(f.i4())));
                break;
            case 0x71: {
                const auto ref = f.pop(SlotTag::ElemRef);
                f.push(Slot::i32(buf_get(static_cast<uint32_t>(ref.bits), ref.a, f)));
                break;
            }
            case 0x81: {
                const auto val = f.i4();
                const auto ref = f.pop(SlotTag::ElemRef);
                buf_set(static_cast<uint32_t>(ref.bits), ref.a, val, f);
                break;
            }
            case 0x50: { // ldind.ref (loads int[] buffer id from InlineArray27 slot)
                const auto ref = f.pop(SlotTag::ElemRef);
                f.push(Slot::array(static_cast<uint32_t>(buf_get(static_cast<uint32_t>(ref.bits), ref.a, f))));
                break;
            }
            case 0x51: { // stind.ref (stores int[] buffer id into InlineArray27 slot)
                const auto arr = f.pop(SlotTag::Array);
                const auto ref = f.pop(SlotTag::ElemRef);
                buf_set(static_cast<uint32_t>(ref.bits), ref.a, static_cast<int32_t>(arr.bits), f);
                break;
            }
            case 0xa3: { // ldelem
                const auto idx = static_cast<uint32_t>(f.i4());
                const auto arr = f.pop(SlotTag::Array);
                f.require(arr.bits != 0, "null ldelem");
                f.push(Slot::i32(buf_get(static_cast<uint32_t>(arr.bits), idx, f)));
                break;
            }
            case 0x58: case 0x59: case 0x5a: {
                const auto r = f.take();
                const auto l = f.take();
                if (l.tag == SlotTag::I64 && r.tag == SlotTag::I64) {
                    const auto a = static_cast<int64_t>(l.bits);
                    const auto b = static_cast<int64_t>(r.bits);
                    const auto res = op == 0x58 ? a + b : op == 0x59 ? a - b : a * b;
                    f.push(Slot::i64(res));
                } else {
                    const auto a = static_cast<uint32_t>(l.bits);
                    const auto b = static_cast<uint32_t>(r.bits);
                    const auto res = op == 0x58 ? a + b : op == 0x59 ? a - b : a * b;
                    f.push(Slot::i32(static_cast<int32_t>(res)));
                }
                break;
            }
            case 0xfe01: { // ceq
                const auto r = f.take();
                const auto l = f.take();
                f.push(Slot::i32(static_cast<uint32_t>(l.bits) == static_cast<uint32_t>(r.bits) ? 1 : 0));
                break;
            }
            case 0x2b: case 0x38:
                pc = ins.target;
                break;
            case 0x2c: case 0x2d: case 0x39: case 0x3a: {
                const auto v = f.take();
                const bool nz = (v.tag == SlotTag::Source || v.tag == SlotTag::Delegate)
                    ? !v.handle.is_null()
                    : (v.tag == SlotTag::String ? (v.text != nullptr) : (v.bits != 0));
                if (nz == (op == 0x2d || op == 0x3a)) pc = ins.target;
                break;
            }
            case 0x2e: case 0x3b: { // beq
                const auto r = f.i4(); const auto l = f.i4();
                if (l == r) pc = ins.target;
                break;
            }
            case 0x2f: case 0x3c: { // bge
                const auto r = f.i4(); const auto l = f.i4();
                if (l >= r) pc = ins.target;
                break;
            }
            case 0x30: case 0x3d: { // bgt
                const auto r = f.i4(); const auto l = f.i4();
                if (l > r) pc = ins.target;
                break;
            }
            case 0x31: case 0x3e: { // ble
                const auto r = f.i4(); const auto l = f.i4();
                if (l <= r) pc = ins.target;
                break;
            }
            case 0x32: case 0x3f: { // blt
                const auto r = f.i4(); const auto l = f.i4();
                if (l < r) pc = ins.target;
                break;
            }
            case 0x33: case 0x40: { // bne.un
                const auto r = static_cast<uint32_t>(f.i4());
                const auto l = static_cast<uint32_t>(f.i4());
                if (l != r) pc = ins.target;
                break;
            }
            case 0x34: case 0x41: { // bge.un
                const auto r = static_cast<uint32_t>(f.i4());
                const auto l = static_cast<uint32_t>(f.i4());
                if (l >= r) pc = ins.target;
                break;
            }
            case 0x35: case 0x42: { // bgt.un
                const auto r = static_cast<uint32_t>(f.i4());
                const auto l = static_cast<uint32_t>(f.i4());
                if (l > r) pc = ins.target;
                break;
            }
            case 0x36: case 0x43: { // ble.un
                const auto r = static_cast<uint32_t>(f.i4());
                const auto l = static_cast<uint32_t>(f.i4());
                if (l <= r) pc = ins.target;
                break;
            }
            case 0x37: case 0x44: { // blt.un
                const auto r = static_cast<uint32_t>(f.i4());
                const auto l = static_cast<uint32_t>(f.i4());
                if (l < r) pc = ins.target;
                break;
            }
            case 0x45: { // switch
                const auto key = static_cast<uint32_t>(f.i4());
                if (key < ins.targets.size()) pc = ins.targets[key];
                break;
            }
            case 0xdd: case 0xde: { // leave / leave.s
                f.stack.clear();
                if (!fn.handlers.empty()) {
                    const auto& h = fn.handlers.front();
                    if (node.resource_catch || h.fault) {
                        // Catch or Fault: normal leave skips the handler completely.
                        pc = ins.target;
                        break;
                    }
                    if (in_try()) {
                        f.require(!pending, "nested pending exception on leave");
                        resume = ins.target;
                        pc = h.handler;
                        break;
                    }
                }
                pc = ins.target;
                break;
            }
            case 0xdc: { // endfinally / endfault
                f.require(!fn.handlers.empty() && pc == fn.handlers.front().handler_end && f.stack.empty(),
                          "invalid endfinally");
                if (pending) std::rethrow_exception(pending);
                f.require(!fn.handlers.front().fault, "endfault without pending exception");
                pc = resume;
                break;
            }
            case 0x7a: case 0xd6: case 0x28: case 0x6f: case 0x73:
                try {
                    if (op == 0x7a) {
                        const auto ex = f.pop(SlotTag::Exception);
                        const char* reason = ex.bits == 4 ? "System.OutOfMemoryException" :
                                             ex.bits == 3 ? "System.NotSupportedException" :
                                             ex.bits == 2 ? "System.InvalidOperationException" :
                                             ex.bits == 1 ? "System.ArgumentNullException" :
                                                            "System.OverflowException";
                        if (host.audit) host.audit(f.image, f.method, ins.il, 0, f.image, f.method, "throw");
                        if (ex.bits == 2 && ex.text) {
                            raise({{6, f.method.token, ins.il, reason, &f.image}, {}, *ex.text});
                        }
                        raise({{6, f.method.token, ins.il, reason, &f.image},
                               ex.text ? *ex.text : std::u16string{}});
                    } else if (op == 0xd6) {
                        const auto b = f.i4();
                        const auto a = f.i4();
                        const int64_t sum = int64_t{a} + int64_t{b};
                        if (sum < INT32_MIN || sum > INT32_MAX) {
                            if (host.audit) host.audit(f.image, f.method, ins.il, 0, f.image, f.method, "throw");
                            raise({{6, f.method.token, ins.il, "System.OverflowException", &f.image}, {}});
                        }
                        f.push(Slot::i32(static_cast<int32_t>(sum)));
                    } else {
                        run_call(f, args, ins, edge, depth);
                    }
                } catch (const StorageError& error) {
                    if (!in_try()) throw;
                    if (node.resource_catch) {
                        if (edge.op != Op::GetString || error.status != 6 || !error.reason ||
                            std::string_view(error.reason) != "System.Resources.MissingManifestResourceException") {
                            throw;
                        }
                        if (host.audit) host.audit(f.image, f.method, ins.il, 0, f.image, f.method, "throw");
                        f.stack.clear();
                        Slot ex; ex.tag = SlotTag::Exception; f.push(ex);
                        pc = fn.handlers.front().handler;
                        break;
                    }
                    pending = std::current_exception();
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
                    pc = fn.handlers.front().handler;
                }
                break;
            case 0x2a:
                f.require(f.stack.size() <= 1 && !pending && !in_try(), "invalid return state");
                return f.stack.empty() ? Slot{} : f.take();
            default:
                f.fail(5, "unsupported instruction in LINQ extra runner");
            }
        }
        f.fail(3, "LINQ extra method fell through");
    }
};

}  // namespace linq_extra_detail

void LinqExtraObject::append_roots(std::vector<uint64_t>& roots, std::set<uint32_t>& delegates,
                                   std::set<uint32_t>& lists) const {
    const auto trace_handle = [&](LinqExtraHandle h) {
        if (!h.bits) return;
        if (h.kind == novaclr::vm::typed::Kind::Object || h.kind == novaclr::vm::typed::Kind::Array) roots.push_back(h.bits);
        else if (h.kind == novaclr::vm::typed::Kind::Delegate) delegates.insert(h.bits);
        else if (h.kind == novaclr::vm::typed::Kind::IntList) lists.insert(h.bits);
    };
    trace_handle(param_source);
    trace_handle(source);
    trace_handle(param_predicate);
    trace_handle(predicate);
    if (buffer_array) roots.push_back(buffer_array);
    if (inner_cursor) inner_cursor->append_roots(roots, delegates, lists);
    if (inner_extra) inner_extra->append_roots(roots, delegates, lists);
}

bool LinkedLinqExtra::match(const Module& source, uint32_t token, const Call& call, Entry& out) {
    if (call.builtin != Builtin::LinqArray || call.signature.instance || call.owner != Type{}) return false;
    const bool generic = (token >> 24) == 43u;
    uint32_t member = token;
    if (generic) {
        const auto base = source.tables.get(43, token & linq_extra_detail::rid_mask, 0);
        if (!(base & 1u)) return false;
        member = 0x0a000000u | (base >> 1);
    } else if ((token >> 24) != 10u) {
        return false;
    }
    metadata::MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        ref.type != "System.Linq.Enumerable" || ref.assembly != linq_extra_detail::linq_assembly) {
        return false;
    }
    const auto op = static_cast<LinqOp>(call.id);
    const auto& p = call.signature.parameters;
    switch (op) {
    case LinqOp::Min:
        if (!generic && ref.name == "Min" && p.size() == 1 && p[0] == Type{Kind::IntEnumerable} &&
            call.signature.result == Type{Kind::I32}) {
            out = Entry::MinInt;
            return true;
        }
        return false;
    case LinqOp::Max:
        if (!generic && ref.name == "Max" && p.size() == 1 && p[0] == Type{Kind::IntEnumerable} &&
            call.signature.result == Type{Kind::I32}) {
            out = Entry::MaxInt;
            return true;
        }
        return false;
    case LinqOp::Aggregate:
        if (generic && ref.name == "Aggregate" && p.size() == 2 && p[0] == Type{Kind::IntEnumerable} &&
            call.signature.result == Type{Kind::I32}) {
            out = Entry::Aggregate;
            return true;
        }
        return false;
    case LinqOp::AggregateSeed:
        if (generic && ref.name == "Aggregate" && p.size() == 3 && p[0] == Type{Kind::IntEnumerable} &&
            p[1] == Type{Kind::I32} && call.signature.result == Type{Kind::I32}) {
            out = Entry::AggregateSeed;
            return true;
        }
        return false;
    case LinqOp::AggregateResult:
        if (generic && ref.name == "Aggregate" && p.size() == 4 && p[0] == Type{Kind::IntEnumerable} &&
            p[1] == Type{Kind::I32} && call.signature.result == Type{Kind::I32}) {
            out = Entry::AggregateResult;
            return true;
        }
        return false;
    case LinqOp::Reverse:
        if (generic && ref.name == "Reverse" && p.size() == 1 &&
            call.signature.result == Type{Kind::IntEnumerable}) {
            if (p[0] == Type{Kind::IntEnumerable}) { out = Entry::ReverseEnumerable; return true; }
            if (p[0] == Type{Kind::Array}) { out = Entry::ReverseArray; return true; }
        }
        return false;
    case LinqOp::SkipWhile:
        if (generic && ref.name == "SkipWhile" && p.size() == 2 && p[0] == Type{Kind::IntEnumerable} &&
            call.signature.result == Type{Kind::IntEnumerable}) {
            out = Entry::SkipWhile;
            return true;
        }
        return false;
    case LinqOp::SkipWhileIndexed:
        if (generic && ref.name == "SkipWhile" && p.size() == 2 && p[0] == Type{Kind::IntEnumerable} &&
            call.signature.result == Type{Kind::IntEnumerable}) {
            out = Entry::SkipWhileIndexed;
            return true;
        }
        return false;
    case LinqOp::TakeWhile:
        if (generic && ref.name == "TakeWhile" && p.size() == 2 && p[0] == Type{Kind::IntEnumerable} &&
            call.signature.result == Type{Kind::IntEnumerable}) {
            out = Entry::TakeWhile;
            return true;
        }
        return false;
    case LinqOp::TakeWhileIndexed:
        if (generic && ref.name == "TakeWhile" && p.size() == 2 && p[0] == Type{Kind::IntEnumerable} &&
            call.signature.result == Type{Kind::IntEnumerable}) {
            out = Entry::TakeWhileIndexed;
            return true;
        }
        return false;
    default:
        return false;
    }
}

uint32_t LinkedLinqExtra::resolve_copy_to(const Module& module, uint32_t owner) {
    const auto kind = local_cursor::range_kind(module, owner);
    if (kind != local_cursor::Range::Collection && kind != local_cursor::Range::List) return 0;
    const auto& t = module.tables;
    const auto rid = owner & linq_extra_detail::rid_mask;
    uint32_t explicit_token = 0;
    for (uint32_t i = 1; i <= t.count(25); ++i) {
        if (t.get(25, i, 0) != rid) continue;
        const auto decl = t.get(25, i, 2);
        if (!(decl & 1u)) continue;
        const auto mrid = decl >> 1;
        const auto parent = t.get(10, mrid, 0);
        if ((parent & 7u) != 4u || t.string(t.get(10, mrid, 1)) != "CopyTo") continue;
        Shape face(module, t.blob(t.get(27, parent >> 3, 0)));
        if (!local_cursor::int_interface(face, "ICollection`1", 8)) continue;
        const auto body = t.get(25, i, 1);
        const auto row = body >> 1;
        if ((body & 1u) || !row || row > t.count(6)) return 0;
        const auto& method = module.image.methods.at(row - 1);
        Shape dsig(module, t.blob(t.get(10, mrid, 2)));
        Shape msig(module, t.blob(t.get(6, row, 4)));
        if (method.token != (0x06000000u | row) || module.owners.at(method.token) != owner ||
            method.impl_flags || !method.il_size || method.parameter_count != 2 ||
            method.calling_convention != 0x20 || method.flags != 0x1e1u ||
            !dsig.end({0x20, 2, 1, 0x1d, 0x13, 0, 8}) || !msig.end({0x20, 2, 1, 0x1d, 8, 8})) {
            return 0;
        }
        if (explicit_token) return 0;
        explicit_token = method.token;
    }
    if (explicit_token) return explicit_token;
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    uint32_t pub_token = 0;
    for (auto row = t.get(2, rid, 5); row < end; ++row) {
        const auto& method = module.image.methods.at(row - 1);
        if ((method.flags & 0x2457u) != 0x46u || method.calling_convention != 0x20 ||
            method.impl_flags || !method.il_size || method.name != "CopyTo" || method.parameter_count != 2) {
            continue;
        }
        Shape msig(module, t.blob(t.get(6, row, 4)));
        if (!msig.end({0x20, 2, 1, 0x1d, 8, 8})) continue;
        if (pub_token) return 0;
        pub_token = method.token;
    }
    return pub_token;
}

uint32_t LinkedLinqExtra::find_copy_to(const Plan& plan, uint32_t owner) {
    if ((owner >> 24) != 2u) return 0;
    const auto it = plan.overrides.find(copy_to_key_tag | (owner & linq_extra_detail::rid_mask));
    if (it == plan.overrides.end()) return 0;
    const auto slot = it->second.find(0);
    return slot == it->second.end() ? 0u : slot->second;
}

bool LinkedLinqExtra::verified_copy_to(const Module& module, const Plan& plan, uint32_t owner) {
    const auto token = find_copy_to(plan, owner);
    if (!token || token != resolve_copy_to(module, owner)) return false;
    const auto fn = plan.methods.find(token);
    if (fn == plan.methods.end() || fn->second.owner != owner ||
        fn->second.method != &module.image.methods.at((token & linq_extra_detail::rid_mask) - 1)) {
        return false;
    }
    const auto& sig = fn->second.signature;
    return sig.instance && sig.result == Type{} && sig.parameters.size() == 2 &&
           sig.parameters[0] == Type{Kind::Array} && sig.parameters[1] == Type{Kind::I32};
}

bool LinkedLinqExtra::verified_user_source(const Module& module, const Plan& plan, uint32_t owner, Entry entry) {
    if ((owner >> 24) != 2u) return false;
    const auto kind = local_cursor::range_kind(module, owner);
    if (kind == local_cursor::Range::Unknown) return false;
    if (entry == Entry::ReverseEnumerable &&
        (kind == local_cursor::Range::Collection || kind == local_cursor::Range::List)) {
        return local_cursor::counted_source(module, plan, owner) && verified_copy_to(module, plan, owner);
    }
    if (entry == Entry::ReverseArray) return false;
    return local_cursor::enumeration_source(module, plan, owner);
}

LinkedLinqExtra::LinkedLinqExtra(const ManagedCalls* registry, const Image& source, uint32_t member,
                                 Entry entry, const Module& linq, const Method& root, const Module& core,
                                 const metadata::AssemblyCatalog& catalog)
    : registry_(registry), source_(&source), member_(member), entry_(entry),
      graph_(std::make_shared<Graph>(linq, root, core, catalog, entry)) {}

LinkedLinqExtra::Entry LinkedLinqExtra::entry_kind() const noexcept { return entry_; }
const Method& LinkedLinqExtra::entry() const noexcept { return *graph_->nodes.front().fn.method; }
const Image& LinkedLinqExtra::image() const noexcept { return graph_->linq.image; }
size_t LinkedLinqExtra::bytes() const noexcept { return graph_->cost; }
bool LinkedLinqExtra::matches(const ManagedCalls* registry, const Image& source, uint32_t member) const noexcept {
    return registry == registry_ && &source == source_ && member == member_;
}
bool LinkedLinqExtra::uses_statics() const noexcept { return graph_->uses_statics; }

int32_t LinkedLinqExtra::invoke_terminal(const std::vector<LinqExtraHandle>& args, int32_t seed,
                                         LinqExtraHost& host, uint64_t& fuel, uint32_t depth) const {
    using linq_extra_detail::Runner;
    using linq_extra_detail::Slot;
    using linq_extra_detail::SlotTag;
    std::vector<Slot> call_args;
    switch (entry_) {
    case Entry::MinInt:
    case Entry::MaxInt:
        call_args = {Slot::source(args.at(0))};
        break;
    case Entry::Aggregate:
        call_args = {Slot::source(args.at(0)), Slot::delegate(args.at(1))};
        break;
    case Entry::AggregateSeed:
        call_args = {Slot::source(args.at(0)), Slot::i32(seed), Slot::delegate(args.at(2))};
        break;
    case Entry::AggregateResult:
        call_args = {Slot::source(args.at(0)), Slot::i32(seed), Slot::delegate(args.at(2)),
                     Slot::delegate(args.at(3))};
        break;
    default:
        throw ir::Error{3, entry().token, 0, "not a terminal LINQ extra entry", &image()};
    }
    Runner runner(*graph_, host, fuel);
    const auto result = runner.run(graph_->nodes.front(), std::move(call_args), depth);
    if (result.tag != SlotTag::I32) {
        throw ir::Error{3, entry().token, 0, "invalid LINQ extra terminal result", &image()};
    }
    return static_cast<int32_t>(static_cast<uint32_t>(result.bits));
}

std::shared_ptr<LinqExtraObject> LinkedLinqExtra::invoke_deferred(const std::vector<LinqExtraHandle>& args,
                                                                  LinqExtraHost& host, uint64_t& fuel,
                                                                  uint32_t depth) const {
    using linq_extra_detail::Runner;
    using linq_extra_detail::Slot;
    using linq_extra_detail::SlotTag;
    std::vector<Slot> call_args;
    if (entry_ == Entry::ReverseEnumerable || entry_ == Entry::ReverseArray) {
        call_args = {Slot::source(args.at(0))};
    } else {
        call_args = {Slot::source(args.at(0)), Slot::delegate(args.at(1))};
    }
    Runner runner(*graph_, host, fuel);
    const auto result = runner.run(graph_->nodes.front(), std::move(call_args), depth);
    if (result.tag == SlotTag::Array) {
        auto empty = std::make_shared<LinqExtraObject>();
        empty->kind = LinqExtraObject::Kind::EmptyArray;
        empty->graph = graph_;
        return empty;
    }
    if (result.tag != SlotTag::ExtraObj || !result.obj) {
        throw ir::Error{3, entry().token, 0, "invalid LINQ extra deferred result", &image()};
    }
    result.obj->graph = graph_;
    return result.obj;
}

std::shared_ptr<LinqExtraObject> LinkedLinqExtra::iter_get_enumerator(
    const std::shared_ptr<LinqExtraObject>& self, LinqExtraHost& host,
    uint64_t& fuel, uint32_t depth, const SequenceServiceSite* caller_site) {
    using linq_extra_detail::Runner;
    using linq_extra_detail::Slot;
    using linq_extra_detail::SlotTag;
    if (!self || !self->graph || !self->graph->iter_get_enum) {
        throw ir::Error{3, 0, 0, "invalid LINQ extra iterator"};
    }
    const auto& g = *self->graph;
    const auto& body = *g.iter_get_enum;
    const auto& m = *body.fn.method;
    const bool audited = host.audit && caller_site && caller_site->instruction;
    if (audited) {
        host.audit(*caller_site->image, *caller_site->method, caller_site->instruction->il,
                   caller_site->instruction->operand, g.linq.image, m, "enter");
    }
    Slot result;
    try {
        Runner runner(g, host, fuel);
        result = runner.run(body, {Slot::extra_obj(self)}, depth);
        if (audited) {
            host.audit(*caller_site->image, *caller_site->method, caller_site->instruction->il,
                       caller_site->instruction->operand, g.linq.image, m, "return");
        }
    } catch (...) {
        if (audited) {
            host.audit(*caller_site->image, *caller_site->method, caller_site->instruction->il,
                       caller_site->instruction->operand, g.linq.image, m, "unwind");
        }
        throw;
    }
    if (result.tag != SlotTag::ExtraObj || !result.obj) {
        throw ir::Error{3, m.token, 0, "invalid iterator GetEnumerator result", &g.linq.image};
    }
    if (!result.obj->graph) result.obj->graph = self->graph;
    return result.obj;
}

bool LinkedLinqExtra::iter_move_next(const std::shared_ptr<LinqExtraObject>& self, LinqExtraHost& host,
                                     uint64_t& fuel, uint32_t depth, const SequenceServiceSite* caller_site) {
    using linq_extra_detail::Runner;
    using linq_extra_detail::Slot;
    using linq_extra_detail::SlotTag;
    if (!self || !self->graph || !self->graph->iter_move_next) {
        throw ir::Error{3, 0, 0, "invalid LINQ extra iterator"};
    }
    const auto& g = *self->graph;
    const auto& body = *g.iter_move_next;
    const auto& m = *body.fn.method;
    const bool audited = host.audit && caller_site && caller_site->instruction;
    if (audited) {
        host.audit(*caller_site->image, *caller_site->method, caller_site->instruction->il,
                   caller_site->instruction->operand, g.linq.image, m, "enter");
    }
    Slot result;
    try {
        Runner runner(g, host, fuel);
        result = runner.run(body, {Slot::extra_obj(self)}, depth);
        if (audited) {
            host.audit(*caller_site->image, *caller_site->method, caller_site->instruction->il,
                       caller_site->instruction->operand, g.linq.image, m, "return");
        }
    } catch (...) {
        if (audited) {
            host.audit(*caller_site->image, *caller_site->method, caller_site->instruction->il,
                       caller_site->instruction->operand, g.linq.image, m, "unwind");
        }
        throw;
    }
    if (result.tag != SlotTag::I32) {
        throw ir::Error{3, m.token, 0, "invalid iterator MoveNext result", &g.linq.image};
    }
    return result.bits != 0;
}

int32_t LinkedLinqExtra::iter_current(const std::shared_ptr<LinqExtraObject>& self, LinqExtraHost& host,
                                      uint64_t& fuel, uint32_t depth, const SequenceServiceSite* caller_site) {
    using linq_extra_detail::Runner;
    using linq_extra_detail::Slot;
    using linq_extra_detail::SlotTag;
    if (!self || !self->graph || !self->graph->iter_current) {
        throw ir::Error{3, 0, 0, "invalid LINQ extra iterator"};
    }
    const auto& g = *self->graph;
    const auto& body = *g.iter_current;
    const auto& m = *body.fn.method;
    const bool audited = host.audit && caller_site && caller_site->instruction;
    if (audited) {
        host.audit(*caller_site->image, *caller_site->method, caller_site->instruction->il,
                   caller_site->instruction->operand, g.linq.image, m, "enter");
    }
    Slot result;
    try {
        Runner runner(g, host, fuel);
        result = runner.run(body, {Slot::extra_obj(self)}, depth);
        if (audited) {
            host.audit(*caller_site->image, *caller_site->method, caller_site->instruction->il,
                       caller_site->instruction->operand, g.linq.image, m, "return");
        }
    } catch (...) {
        if (audited) {
            host.audit(*caller_site->image, *caller_site->method, caller_site->instruction->il,
                       caller_site->instruction->operand, g.linq.image, m, "unwind");
        }
        throw;
    }
    if (result.tag != SlotTag::I32) {
        throw ir::Error{3, m.token, 0, "invalid iterator Current result", &g.linq.image};
    }
    return static_cast<int32_t>(static_cast<uint32_t>(result.bits));
}

void LinkedLinqExtra::iter_dispose(const std::shared_ptr<LinqExtraObject>& self, LinqExtraHost& host,
                                   uint64_t& fuel, uint32_t depth, const SequenceServiceSite* caller_site) {
    using linq_extra_detail::Runner;
    using linq_extra_detail::Slot;
    if (!self || !self->graph || !self->graph->iter_dispose) {
        throw ir::Error{3, 0, 0, "invalid LINQ extra iterator"};
    }
    const auto& g = *self->graph;
    const auto& body = *g.iter_dispose;
    const auto& m = *body.fn.method;
    const bool audited = host.audit && caller_site && caller_site->instruction;
    if (audited) {
        host.audit(*caller_site->image, *caller_site->method, caller_site->instruction->il,
                   caller_site->instruction->operand, g.linq.image, m, "enter");
    }
    try {
        Runner runner(g, host, fuel);
        runner.run(body, {Slot::extra_obj(self)}, depth);
        if (audited) {
            host.audit(*caller_site->image, *caller_site->method, caller_site->instruction->il,
                       caller_site->instruction->operand, g.linq.image, m, "return");
        }
    } catch (...) {
        if (audited) {
            host.audit(*caller_site->image, *caller_site->method, caller_site->instruction->il,
                       caller_site->instruction->operand, g.linq.image, m, "unwind");
        }
        throw;
    }
}

}  // namespace novaclr::vm::typed

namespace novaclr::vm {

const typed::LinkedLinqExtra* ManagedCalls::linq_extra(const metadata::Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->linq_extra_calls.find({&source, token});
    return found == index_->linq_extra_calls.end() ? nullptr : found->second.get();
}

const typed::LinkedLinqExtra* ManagedCalls::bind_linq_extra(const typed::Module& source, uint32_t token,
                                                            const typed::Call& call) {
    typed::LinkedLinqExtra::Entry entry{};
    if (!typed::LinkedLinqExtra::match(source, token, call, entry)) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    // Bare-load standalone compatibility: only activate when System.Linq is loaded.
    if (!index.catalog.has_simple_name("System.Linq")) return nullptr;

    const auto key = std::make_pair(&source.image, token);
    if (const auto found = index.linq_extra_calls.find(key); found != index.linq_extra_calls.end()) {
        return found->second.get();
    }

    const bool generic = (token >> 24) == 43u;
    uint32_t member = token;
    if (generic) {
        const auto base = source.tables.get(43, token & 0xffffffu, 0);
        if (!(base & 1u)) throw ParseError{5, 0, "invalid LINQ extra MethodSpec"};
        member = 0x0a000000u | (base >> 1);
    }
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref)) {
        throw ParseError{5, 0, "unreadable LINQ extra MemberRef"};
    }
    const auto& from = *index.by_image.at(&source.image);
    const auto type = index.catalog.resolve(ref.assembly, ref.type);
    const auto& linq = *index.modules.at(type.module);
    const auto& core = *index.modules.at(index.catalog.bind(core_identity));
    const auto selected = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                             linq.signatures(), index.catalog);
    if (generic) {
        const auto closed = metadata::close_method_hierarchy(from.pe, from.tables, token, linq.pe,
                                                             linq.tables, {}, {}, index.catalog);
        const size_t expected_arity =
            entry == typed::LinkedLinqExtra::Entry::AggregateSeed ? 2u :
            entry == typed::LinkedLinqExtra::Entry::AggregateResult ? 3u : 1u;
        if (closed.origin.token != token || closed.origin.mvid != source.image.mvid ||
            closed.target_mvid != linq.image.mvid || closed.target_assembly != linq.image.assembly_identity ||
            closed.referenced_module != type.module || closed.declaring_module != type.module ||
            closed.declaring_type != selected.declaring_type || closed.method_token != selected.method_token ||
            !closed.declaring_arguments.empty() || closed.arguments.size() != expected_arity) {
            throw ParseError{5, 0, "unsupported LINQ extra method instantiation"};
        }
        for (const auto& arg : closed.arguments) {
            if (arg.kind != metadata::ElementType::I4) {
                throw ParseError{5, 0, "unsupported LINQ extra type argument"};
            }
        }
    }
    if (selected.referenced_module != type.module || selected.declaring_module != type.module ||
        selected.declaring_type != (0x02000000u | type.type_rid) ||
        selected.target_mvid != linq.image.mvid || linq.module_init || core.module_init) {
        throw ParseError{5, 0, "invalid linked LINQ extra module"};
    }
    const auto& method = linq.image.methods.at((selected.method_token & 0xffffffu) - 1);
    if (method.token != selected.method_token || method.type != ref.type || method.name != ref.name ||
        generic != ((method.calling_convention & 0x10u) != 0) ||
        (method.flags & 0x17u) != 0x16u || linq.needs_init(method)) {
        throw ParseError{5, method.signature_offset, "invalid linked LINQ extra entry"};
    }
    auto graph = std::unique_ptr<typed::LinkedLinqExtra>(
        new typed::LinkedLinqExtra(this, source.image, token, entry, linq.view(), method, core.view(), index.catalog));
    return index.linq_extra_calls.emplace(key, std::move(graph)).first->second.get();
}

}  // namespace novaclr::vm

#endif  // NOVACLR_LINQ_EXTRA_BIND

#ifdef NOVACLR_LINQ_EXTRA_RUN

    // Deferred LinkedLinqExtra iterator instances keyed by IntQueries handle ID.
    // Active raw pointers keep temporary/in-flight iterators and user cursors
    // GC-rooted across GC.Collect() without nesting LIFO CallbackRoots.
    std::map<uint32_t, std::shared_ptr<LinqExtraObject>> linq_extra_iterators_;
    std::vector<const LinqExtraObject*> active_linq_extra_objects_;
    const LinqExtraRoots* active_linq_extra_roots_ = nullptr;

    void append_linq_extra_roots(std::vector<uint64_t>& roots, std::set<uint32_t>& delegates,
                                 std::set<uint32_t>& lists, uint32_t id) const {
        const auto found = linq_extra_iterators_.find(id);
        if (found != linq_extra_iterators_.end() && found->second) {
            found->second->append_roots(roots, delegates, lists);
        }
    }

    void append_active_linq_extra_roots(std::vector<uint64_t>& roots, std::set<uint32_t>& delegates,
                                        std::set<uint32_t>& lists) const {
        for (const auto* obj : active_linq_extra_objects_) {
            if (obj) obj->append_roots(roots, delegates, lists);
        }
        for (auto* frame = active_linq_extra_roots_; frame; frame = frame->previous) {
            frame->append(roots, delegates, lists);
        }
    }

    // LIFO-safe sealed user cursor wrapper: holds only managed IDs rooted via
    // append_roots(), pushing short-lived CallbackRoots only around each call.
    struct LinqExtraUserCursor final : LinqExtraCursor {
        Execution& vm;
        Location site;
        const local_cursor::Targets& methods;
        uint32_t source_obj = 0;
        uint32_t enum_obj = 0;
        bool disposed = false;

        LinqExtraUserCursor(Execution& exec, Location loc, const local_cursor::Targets& slots,
                            uint32_t src, uint32_t expected_type, const SequenceServiceSite* service)
            : vm(exec), site(loc), methods(slots), source_obj(src) {
            Value opened;
            {
                Storage::CallbackRoot src_root(vm.storage_, source_obj);
                opened = vm.sequence_callback(methods.at(local_cursor::Open),
                                              {Value{source_obj, Kind::Object}}, site, service);
            }
            site.nonnull(opened);
            if (opened.kind != Kind::Object || vm.storage_.type(opened.bits) != expected_type) {
                site.error(3, "invalid local enumerator result");
            }
            enum_obj = opened.bits;
        }

        bool move_next(const SequenceServiceSite* service) override {
            Storage::CallbackRoot src_root(vm.storage_, source_obj);
            Storage::CallbackRoot enum_root(vm.storage_, enum_obj);
            return vm.sequence_callback(methods.at(local_cursor::Move),
                                        {Value{enum_obj, Kind::Object}}, site, service).integer() != 0;
        }

        int32_t current(const SequenceServiceSite* service) override {
            Storage::CallbackRoot src_root(vm.storage_, source_obj);
            Storage::CallbackRoot enum_root(vm.storage_, enum_obj);
            const auto value = vm.sequence_callback(methods.at(local_cursor::Current),
                                                    {Value{enum_obj, Kind::Object}}, site, service);
            if (value.kind != Kind::I32) site.error(3, "invalid Int32 enumerator result");
            return value.integer();
        }

        void dispose(const SequenceServiceSite* service) override {
            if (disposed) return;
            disposed = true;
            Storage::CallbackRoot src_root(vm.storage_, source_obj);
            Storage::CallbackRoot enum_root(vm.storage_, enum_obj);
            vm.sequence_callback(methods.at(local_cursor::Dispose),
                                 {Value{enum_obj, Kind::Object}}, site, service);
        }

        void append_roots(std::vector<uint64_t>& roots, std::set<uint32_t>&,
                          std::set<uint32_t>&) const override {
            if (source_obj) roots.push_back(source_obj);
            if (enum_obj) roots.push_back(enum_obj);
        }
    };

    struct LinqExtraQueryCursor final : LinqExtraCursor {
        std::unique_ptr<linq::IntEnumerator> inner;
        explicit LinqExtraQueryCursor(std::unique_ptr<linq::IntEnumerator> e) : inner(std::move(e)) {}
        bool move_next(const SequenceServiceSite*) override { return inner->move_next(); }
        int32_t current(const SequenceServiceSite*) override { return inner->current(); }
        void dispose(const SequenceServiceSite*) override { inner->dispose(); }
    };

    struct LinqExtraHostScope {
        LinqExtraHost host;
        std::deque<IntReadSpan> array_views;
        std::deque<SpanView> list_views;
    };

    std::shared_ptr<LinqExtraHostScope> make_linq_extra_host(Location site) {
        auto scope = std::make_shared<LinqExtraHostScope>();
        auto& h = scope->host;
        auto* raw_scope = scope.get();
        h.roots = &active_linq_extra_roots_;

        h.span_source = [](LinqExtraHandle src) {
            if (src.kind == Kind::Array) return SpanSource::Array;
            if (src.kind == Kind::IntList) return SpanSource::List;
            return SpanSource::Other;
        };
        h.borrow_span = [this, raw_scope, site](LinqExtraHandle src, SpanSource kind) -> const SpanView& {
            if (kind == SpanSource::List) {
                if (src.kind != Kind::IntList || !src.bits) site.error(3, "invalid list span source");
                raw_scope->list_views.push_back(int_lists_.array_span(src.bits, 0, int_lists_.length(src.bits), true));
                return raw_scope->list_views.back();
            }
            if (kind != SpanSource::Array || src.kind != Kind::Array || !src.bits) {
                site.error(3, "invalid array span source");
            }
            raw_scope->array_views.emplace_back(storage_, int_lists_, src.kind, src.bits);
            return raw_scope->array_views.back().view();
        };
        h.array_length = [this](uint32_t id) { return storage_.length(id); };
        h.array_get = [this](uint32_t id, int32_t idx) { return storage_.element(id, idx); };
        h.array_set = [this](uint32_t id, int32_t idx, int32_t val) { storage_.set_element(id, idx, val); };
        h.alloc_array = [this, site](int32_t len) -> uint32_t {
            if (len < 0) site.error(6, "System.OverflowException");
            if (len > (1 << 20)) site.error(7, "LINQ array allocation limit");
            return len ? storage_.array(len) : storage_.empty_array();
        };
        h.empty_array = [this]() { return storage_.empty_array(); };
        h.is_collection = [this](LinqExtraHandle src) {
            if (!src.bits) return false;
            if (src.kind == Kind::Array || src.kind == Kind::IntList) return true;
            if (src.kind == Kind::Object) {
                const auto owner = storage_.type(src.bits);
                const auto* slots = local_cursor::find(plan_, owner);
                return slots && slots->count(local_cursor::Count) &&
                       LinkedLinqExtra::find_copy_to(plan_, owner) != 0;
            }
            return false;
        };
        h.collection_count = [this, site](LinqExtraHandle src, const SequenceServiceSite* service) -> int32_t {
            if (src.kind == Kind::Array) return storage_.length(src.bits);
            if (src.kind == Kind::IntList) return int_lists_.length(src.bits);
            if (src.kind == Kind::Object && src.bits) {
                const auto owner = storage_.type(src.bits);
                const auto* slots = local_cursor::find(plan_, owner);
                if (!slots || !slots->count(local_cursor::Count)) site.error(3, "unbound collection Count");
                Storage::CallbackRoot root(storage_, src.bits);
                const auto val = sequence_callback(slots->at(local_cursor::Count),
                                                   {Value{src.bits, Kind::Object}}, site, service);
                if (val.kind != Kind::I32) site.error(3, "wrong collection count");
                return val.integer();
            }
            site.error(3, "invalid collection receiver");
        };
        h.collection_copy_to = [this, site](LinqExtraHandle src, uint32_t dst_arr, int32_t idx,
                                            const SequenceServiceSite* service) {
            if (src.kind == Kind::Array) {
                const auto len = storage_.length(src.bits);
                for (int32_t i = 0; i < len; ++i)
                    storage_.set_element(dst_arr, idx + i, storage_.element(src.bits, i));
                return;
            }
            if (src.kind == Kind::IntList) {
                const auto len = int_lists_.length(src.bits);
                for (int32_t i = 0; i < len; ++i)
                    storage_.set_element(dst_arr, idx + i, int_lists_.item(src.bits, i));
                return;
            }
            if (src.kind == Kind::Object && src.bits) {
                const auto owner = storage_.type(src.bits);
                const auto copy_tok = LinkedLinqExtra::find_copy_to(plan_, owner);
                if (!copy_tok) site.error(3, "unbound collection CopyTo");
                Storage::CallbackRoot src_root(storage_, src.bits);
                Storage::CallbackRoot dst_root(storage_, dst_arr);
                sequence_callback(copy_tok,
                                  {Value{src.bits, Kind::Object}, Value{dst_arr, Kind::Array}, Value::number(idx)},
                                  site, service);
                return;
            }
            site.error(3, "invalid collection CopyTo receiver");
        };
        h.invoke_func1 = [this, site](LinqExtraHandle fn, int32_t a, const SequenceServiceSite* service) -> int32_t {
            const auto res = invoke_delegate(Value{fn.bits, Kind::Delegate}, {Value::number(a)}, site, service);
            if (res.kind != Kind::I32) site.error(3, "invalid Func<int,T> result");
            return res.integer();
        };
        h.invoke_func2 = [this, site](LinqExtraHandle fn, int32_t a, int32_t b,
                                      const SequenceServiceSite* service) -> int32_t {
            const auto res = invoke_delegate(Value{fn.bits, Kind::Delegate},
                                             {Value::number(a), Value::number(b)}, site, service);
            if (res.kind != Kind::I32) site.error(3, "invalid Func<int,int,T> result");
            return res.integer();
        };
        h.find_iterator = [this](LinqExtraHandle src) -> std::shared_ptr<LinqExtraObject> {
            if (src.kind != Kind::IntEnumerable || !src.bits) return nullptr;
            const auto found = linq_extra_iterators_.find(src.bits);
            return found == linq_extra_iterators_.end() ? nullptr : found->second;
        };
        h.open_cursor = [this, site](LinqExtraHandle src,
                                     const SequenceServiceSite* service) -> std::shared_ptr<LinqExtraCursor> {
            if (src.kind == Kind::Object) {
                if (!src.bits) site.error(6, "System.NullReferenceException");
                const auto type = storage_.type(src.bits);
                const auto* targets = local_cursor::find(plan_, type);
                if (!targets || !targets->count(local_cursor::Open)) site.error(5, "unbound local enumerable");
                const auto& open = plan_.methods.at(targets->at(local_cursor::Open));
                const auto res_type = open.signature.result;
                if (res_type.kind != Kind::Object || !res_type.token) site.error(3, "invalid iterator signature");
                return std::make_shared<LinqExtraUserCursor>(*this, site, *targets, src.bits, res_type.token, service);
            }
            Value v{src.bits, src.kind};
            return std::make_shared<LinqExtraQueryCursor>(sequence_query(sequence_source(v, site), site, service).enumerate());
        };
        h.lookup_switch = [this](const std::u16string& name) { return lookup_switch(name); };
        h.thread_id = []() { return AppDomainState::managed_thread_id(); };
        h.statics = &heap_.sequence_statics;
        SequenceInput services;
        sequence_services(services, site);
        h.activation = std::move(services.activation);
        h.raise = std::move(services.raise);
#ifdef NOVACLR_BCL_AUDIT
        h.audit = sequence_edge;
#endif
        return scope;
    }

    // Adapter exposing a LinkedLinqExtra deferred iterator as a standard
    // linq::IntQuery so any downstream consumer (Sum, Any, All, First, ToArray,
    // List<int>, etc.) executes the real System.Linq.dll iterator IL.
    linq::IntQuery linq_extra_query(uint32_t id, Location site,
                                    const SequenceServiceSite* service = nullptr) {
        const auto found = linq_extra_iterators_.find(id);
        if (found == linq_extra_iterators_.end() || !found->second) {
            site.error(3, "missing LINQ extra iterator");
        }
        auto initial = found->second;
        return linq::IntQuery([this, initial, site, service]() -> std::unique_ptr<linq::IntEnumerator> {
            struct Adapter final : linq::IntEnumerator {
                Execution& vm;
                std::shared_ptr<LinqExtraHostScope> scope;
                std::shared_ptr<LinqExtraObject> active;
                const SequenceServiceSite* service_site;

                Adapter(Execution& exec, std::shared_ptr<LinqExtraObject> init,
                        Location loc, const SequenceServiceSite* svc)
                    : vm(exec), scope(vm.make_linq_extra_host(loc)), service_site(svc) {
                    const auto depth = vm.depth_ - static_cast<uint32_t>(vm.frames_.size());
                    active = LinkedLinqExtra::iter_get_enumerator(init, scope->host, vm.remaining_, depth, service_site);
                    vm.active_linq_extra_objects_.push_back(active.get());
                }

                ~Adapter() override {
                    if (!vm.active_linq_extra_objects_.empty() &&
                        vm.active_linq_extra_objects_.back() == active.get()) {
                        vm.active_linq_extra_objects_.pop_back();
                    } else {
                        auto& v = vm.active_linq_extra_objects_;
                        v.erase(std::remove(v.begin(), v.end(), active.get()), v.end());
                    }
                }

                bool move_next() override {
                    const auto depth = vm.depth_ - static_cast<uint32_t>(vm.frames_.size());
                    return LinkedLinqExtra::iter_move_next(active, scope->host, vm.remaining_, depth, service_site);
                }

                int32_t current() const override {
                    const auto depth = vm.depth_ - static_cast<uint32_t>(vm.frames_.size());
                    return LinkedLinqExtra::iter_current(active, scope->host, vm.remaining_, depth, service_site);
                }

                void dispose() override {
                    const auto depth = vm.depth_ - static_cast<uint32_t>(vm.frames_.size());
                    LinkedLinqExtra::iter_dispose(active, scope->host, vm.remaining_, depth, service_site);
                }
            };
            return std::make_unique<Adapter>(*this, initial, site, service);
        });
    }

    void linq_extra_call(Frame& frame, const Instruction& ins, Location site,
                         const LinkedLinqExtra& graph, const std::vector<Value>& args) {
        if (frames_.size() >= depth_) site.error(7, "sequence call depth limit");
        if (args.size() != graph.entry().parameter_count || args.empty()) {
            site.error(3, "invalid LINQ extra call");
        }
        CallbackFrame operation(callbacks_, {}, args);
        std::vector<LinqExtraHandle> handles;
        handles.reserve(args.size());
        for (const auto& a : args) handles.push_back({a.kind, a.bits});
        const int32_t seed = (graph.entry_kind() == LinkedLinqExtra::Entry::AggregateSeed ||
                              graph.entry_kind() == LinkedLinqExtra::Entry::AggregateResult)
                             ? args.at(1).integer() : 0;

        auto scope = make_linq_extra_host(site);
#ifdef NOVACLR_BCL_AUDIT
        const auto& root = graph.entry();
        linked_event(frame, ins, graph.image(), root, "enter");
        const auto finish = [&](const char* event, uint32_t status) {
            linked_event(frame, ins, graph.image(), root, event);
            priority_trace(root.type.c_str(), root.name.c_str(), site.token, ins.il, status, root.token);
        };
#else
        (void)ins;
#endif
        const auto depth = depth_ - static_cast<uint32_t>(frames_.size());
        try {
            if (LinkedLinqExtra::is_terminal(graph.entry_kind())) {
                const auto result = graph.invoke_terminal(handles, seed, scope->host, remaining_, depth);
#ifdef NOVACLR_BCL_AUDIT
                finish("return", 0x20000u);
#endif
                frame.stack.push_back(Value::number(result));
                return;
            }
            auto obj = graph.invoke_deferred(handles, scope->host, remaining_, depth);
#ifdef NOVACLR_BCL_AUDIT
            finish("return", 0x20000u);
#endif
            if (obj->kind == LinqExtraObject::Kind::EmptyArray) {
                frame.stack.push_back({storage_.empty_array(), Kind::Array});
                return;
            }
            LinqOp qop = LinqOp::Reverse;
            switch (graph.entry_kind()) {
            case LinkedLinqExtra::Entry::ReverseEnumerable:
            case LinkedLinqExtra::Entry::ReverseArray: qop = LinqOp::Reverse; break;
            case LinkedLinqExtra::Entry::SkipWhile: qop = LinqOp::SkipWhile; break;
            case LinkedLinqExtra::Entry::SkipWhileIndexed: qop = LinqOp::SkipWhileIndexed; break;
            case LinkedLinqExtra::Entry::TakeWhile: qop = LinqOp::TakeWhile; break;
            case LinkedLinqExtra::Entry::TakeWhileIndexed: qop = LinqOp::TakeWhileIndexed; break;
            default: site.error(3, "unexpected deferred LINQ extra kind");
            }
            const auto id = int_queries_.create(qop, args[0].numeric(),
                                                args.size() > 1 ? args[1].numeric() : Number{});
            linq_extra_iterators_.emplace(id, std::move(obj));
            frame.stack.push_back({id, Kind::IntEnumerable});
        } catch (const linq::QueryError& error) {
#ifdef NOVACLR_BCL_AUDIT
            finish("unwind", 0x20001u);
#endif
            site.error(6, error.type);
        } catch (...) {
#ifdef NOVACLR_BCL_AUDIT
            finish("unwind", 0x20001u);
#endif
            throw;
        }
    }

#endif  // NOVACLR_LINQ_EXTRA_RUN
