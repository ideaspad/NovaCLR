Kind LinkedListItem::array_kind(uint8_t element) {
    switch (static_cast<E>(element)) {
    case E::Boolean: return Kind::BooleanArray;
    case E::I1: return Kind::I8Array;
    case E::U1: return Kind::ByteArray;
    case E::Char: return Kind::CharArray;
    case E::I2: return Kind::I16Array;
    case E::U2: return Kind::U16Array;
    case E::I4: return Kind::Array;
    case E::U4: return Kind::U32Array;
    case E::R4: return Kind::SingleArray;
    case E::I8: return Kind::LongArray;
    case E::U8: return Kind::ULongArray;
    case E::R8: return Kind::DoubleArray;
    case E::String: return Kind::StringArray;
    default: return Kind::Void;
    }
}

bool LinkedListItem::bitwise_element(uint8_t element) {
    // The primitive CLI range Boolean through UInt64 excludes Single and
    // Double, whose Equals semantics differ for signed zero and NaN.
    return element >= static_cast<uint8_t>(E::Boolean) && element <= static_cast<uint8_t>(E::U8);
}

bool LinkedListItem::search_element(uint8_t element) {
    return bitwise_element(element) || TimeComparerRequest::floating_equality(element).kind != Kind::Void;
}

// Closed graph for supported List<T> and Array<T> calls. Keep every
// comparison and branch in CoreLib IL, including the two constrained calls.
// Capability queries, layout queries, managed byref operations and dispatch
// to the caller's delegate use VM services. This profile reports no SIMD.
struct LinkedListItem::Search {
    enum Part : uint8_t {
        Contains, Remove, Index, Start, Slice, GetCount, RemoveRange, Reverse, ReverseRange,
        Exists, TrueForAll, Find, FindLast, FindIndex, FindStart, FindSlice, RemoveAll,
        WholeArray, ArrayStart, ArraySlice,
        ReverseArray, ReverseSegment, ReverseSpan, ReverseLane, ReverseInner,
        EndianI4, EndianI8, EndianU4, EndianU8, RotateLeft, RotateRight,
        Span, Policy, Packed, Scalar, Equal, Negator, ComparerIndex, FloatEquals, IsNaN, Parts,
        Erase, Shift, DefaultComparer, BadIndex, BadStart, BadCount, BadStrictStart, BadStrictIndex, BadNegative,
        BadEnums, BadWindow, BadLength, BadArray,
        Read4, Read8, Write4, Write8, Invoke, HasReferences, Bits, First, As, Offset,
        NativeOffset, SignedOffset, Decrement, AddressLess, Cast, Sse, Vector, VectorWide, Avx2, Invalid
    };
    enum class KindOf : uint8_t { Empty, List, Array, Byref, Integer, Wide, Element, Native, Match, Local, Floating, Comparer, Box };
    using K = KindOf;
    struct Word {
        K kind = K::Empty;
        uint64_t value = 0;
        bool known = false;
    };
    using Arguments = std::array<Word, 5>;
    struct Edge {
        Part part = Invalid;
        const Method* target = nullptr;
        const LinkedListItem* fault = nullptr;
        uint32_t arg = 0, resource = 0;
    };
    struct Node {
        Function body;
        std::vector<Edge> edges;
        bool sealed = false;
    };
    std::array<Node, Parts> nodes{};
    std::vector<std::unique_ptr<LinkedListItem>> faults;
    std::unique_ptr<LinkedListItem> erase;
    std::unique_ptr<ArrayMove> shift;
    std::unique_ptr<LinkedTimeDefault> comparer;
    Part root = Invalid;
    uint32_t size_field = 0, items_field = 0, version_field = 0;
    // The MethodSpec retains T even when the size-dispatch IL reinterprets
    // its storage through Byte, Char, Int32 or Int64 byrefs.
    E element = E::I4;
    E lane = E::I4;
    bool references = false;
    uint32_t width() const {
        return lane == E::U1 ? 1u : lane == E::Char ? 2u : lane == E::I4 ? 4u : 8u;
    }

    // A 16-bit array has char storage. Search casts it to Int16 byrefs,
    // whereas Reverse dispatches to its Char overload.
    E comparison_type() const { return lane == E::Char ? E::I2 : lane; }
    bool floating() const { return element == E::R4 || element == E::R8; }
    Kind floating_kind() const { return element == E::R4 ? Kind::F32 : Kind::F64; }
    K needle() const { return floating() ? K::Floating : lane == E::I8 ? K::Wide : K::Integer; }

    bool backwards = false;
    const Method* invoke = nullptr;

    bool predicate() const { return root >= Exists && root <= RemoveAll; }
    static bool reverses(Part id) {
        return id == Reverse || id == ReverseRange || (id >= ReverseArray && id <= ReverseInner);
    }
    const char* index_name() const { return backwards ? "LastIndexOf" : "IndexOf"; }
    const char* span_name() const { return backwards ? "LastIndexOfValueType" : "IndexOfValueType"; }
    const char* find_index_name() const { return backwards ? "FindLastIndex" : "FindIndex"; }

    size_t bytes() const {
        size_t total = erase ? erase->bytes() : 0;
        if (shift) total += shift->bytes();
        if (comparer) total += comparer->bytes();
        for (const auto& node : nodes) if (node.body.method) total += node.body.method->il_size;
        for (const auto& plan : faults) {
            if (plan) for (const auto& fn : plan->functions_) if (fn.method) total += fn.method->il_size;
        }
        return total;
    }

    Arguments parameters(Part part) const {
        Arguments args{};
        const auto put = [&](std::initializer_list<K> kinds) {
            size_t index = 0;
            for (K kind : kinds) args.at(index++).kind = kind;
        };
        switch (part) {
        case Contains: case Index: put({K::List, needle()}); break;
        case Start: put({K::List, needle(), K::Integer}); break;
        case Slice: put({K::List, needle(), K::Integer, K::Integer}); break;
        case Remove: case Erase: put({K::List, K::Integer}); break;
        case RemoveRange: case ReverseRange: put({K::List, K::Integer, K::Integer}); break;
        case GetCount: case Reverse: put({K::List}); break;
        case Exists: case TrueForAll: case Find: case FindLast: case FindIndex: case RemoveAll:
            put({K::List, K::Match}); break;
        case FindStart: put({K::List, K::Integer, K::Match}); break;
        case FindSlice: put({K::List, K::Integer, K::Integer, K::Match}); break;
        case Invoke: put({K::Match, K::Integer}); break;
        case BadEnums: put({K::Integer, K::Integer}); break;
        case HasReferences: case BadStrictStart: case BadStrictIndex: case BadNegative: break;
        case EndianI4: case EndianU4: put({K::Integer}); break;
        case EndianI8: case EndianU8: put({K::Wide}); break;
        case RotateLeft: case RotateRight: put({K::Integer, K::Integer}); break;
        case Read4: case Read8: put({K::Byref}); break;
        case Write4: put({K::Byref, K::Integer}); break;
        case Write8: put({K::Byref, K::Wide}); break;
        case ReverseArray: put({K::Array}); break;
        case ReverseSegment: put({K::Array, K::Integer, K::Integer}); break;
        case ReverseSpan: case ReverseLane: case ReverseInner: put({K::Byref, K::Native}); break;
        case WholeArray: put({K::Array, needle()}); break;
        case ArrayStart: put({K::Array, needle(), K::Integer}); break;
        case ArraySlice: put({K::Array, needle(), K::Integer, K::Integer}); break;
        case Span: case Policy: case Scalar: put({K::Byref, needle(), K::Integer}); break;
        case Equal: put({needle(), needle()}); break;
        case Cast: put({needle()}); break;
        case DefaultComparer: break;
        case ComparerIndex: put({K::Comparer, K::Array, K::Floating, K::Integer, K::Integer}); break;
        case FloatEquals: put({K::Byref, K::Floating}); break;
        case IsNaN: put({K::Floating}); break;
        case Negator: case BadArray: case BadWindow: put({K::Integer}); break;
        case First: put({K::Array}); break;
        case As: put({K::Byref}); break;
        case AddressLess: put({K::Byref, K::Byref}); break;
        case Offset: case Decrement: put({K::Byref, K::Integer}); break;
        case NativeOffset: case SignedOffset: put({K::Byref, K::Native}); break;
        case BadLength: case Avx2: case VectorWide:
        case Packed: case BadIndex: case BadStart: case BadCount: case Bits: case Sse: case Vector: break;
        default: throw metadata::ParseError{5, 0, "unknown search call"};
        }
        return args;
    }

    struct Binder;
    struct Execution;
    Search(const Module& core, LinkedListItem& list, const LinkedTarget& closed, Type callback = {});
};

#include "vm/typed/linked_search_binding.inc"
#include "vm/typed/linked_search_run.inc"

LinkedListItem::LinkedListItem(const Module& core, const LinkedTarget& closed, Type callback) {
    require((callback.kind == Kind::Delegate && callback.token >> 24 == 27 && (callback.token & mask)) ||
            callback == Type{Kind::Null}, "invalid list predicate type");
    search_ = std::make_shared<Search>(core, *this, closed, callback);
}

bool LinkedListItem::predicate() const { return search_ && search_->predicate(); }

LinkedListItem::Search::Search(const Module& core, LinkedListItem& list, const LinkedTarget& closed, Type callback) {
    require(linked_core_module(core) && closed.image == &core.image && !closed.inherited && closed.method &&
            &definition(core, closed.method->token) == closed.method, "foreign search method");
    const auto& method = *closed.method;
    const bool array = method.type == "System.Array";
    if (array) {
        const auto& args = closed.arguments;
        require(args.declaring.empty() && args.method.size() == 1 && args.enum_types.empty() &&
                array_kind(args.method[0]) != Kind::Void &&
                (method.name == "Reverse" || search_element(args.method[0])), "invalid array closure");
        element = static_cast<E>(args.method[0]);
        metadata::TypeNode type;
        type.kind = element;
        require(query_reference_layout(core, type, references), "unknown array element layout");
        switch (element) {
        case E::Boolean: case E::I1: case E::U1: lane = E::U1; break;
        case E::Char: case E::I2: case E::U2: lane = E::Char; break;
        case E::I4: case E::U4: case E::R4: lane = E::I4; break;
        case E::I8: case E::U8: case E::R8: lane = E::I8; break;
        default: require(references, "unknown array primitive"); lane = element; break;
        }
    } else {
        const auto& args = closed.arguments;
        require(args.method.empty() && args.enum_types.empty() && args.declaring.size() == 1,
                "invalid list search closure");
        element = static_cast<E>(args.declaring.front());
        require(element == E::I4 || (floating() && callback == Type{} &&
                (method.name == "Contains" || method.name == "IndexOf" || method.name == "LastIndexOf")),
                "unsupported list search element");
        lane = element == E::R8 ? E::I8 : E::I4;
    }
    backwards = method.name == "LastIndexOf" || method.name == "FindLastIndex";
    if (callback.kind != Kind::Void) {
        require(!array, "array predicate outside list graph");
        root = method.name == "Exists" ? Exists : method.name == "TrueForAll" ? TrueForAll :
               method.name == "RemoveAll" ? RemoveAll : method.name == "Find" ? Find :
               method.name == "FindLast" ? FindLast : method.parameter_count == 1 ? FindIndex :
               method.parameter_count == 2 ? FindStart : FindSlice;
    } else if (method.name == "Reverse") {
        if (array) root = method.parameter_count == 1 ? ReverseArray : ReverseSegment;
        else root = method.parameter_count == 0 ? Reverse : ReverseRange;
    } else if (array) root = method.parameter_count == 2 ? WholeArray : method.parameter_count == 3 ? ArrayStart : ArraySlice;
    else if (method.name == "RemoveRange") root = RemoveRange;
    else root = method.name == "Contains" ? Contains : method.name == "Remove" ? Remove :
                method.parameter_count == 1 ? Index : method.parameter_count == 2 ? Start : Slice;
    metadata::TypeNode type;
    type.kind = element;
    const auto owner = core.owners.at(method.token);
    if (!array) metadata::validate_generic_constraints(core.pe, core.tables, owner, {type});
    Binder binder{core, core.tables, *this, metadata::MethodSignatureReader(core.pe, core.tables)};
    binder.bind(root, method);
    if (reverses(root)) {
        require(nodes[ReverseSpan].sealed && nodes[ReverseLane].sealed != references && nodes[ReverseInner].sealed &&
                (array || (nodes[ReverseRange].sealed && nodes[ReverseSegment].sealed && size_field &&
                           items_field && version_field)), "incomplete reverse graph");
        list.access_ = Access::Reverse;
    } else if (root == RemoveRange) {
        require(shift && size_field && items_field && version_field, "incomplete range removal graph");
        const auto& edges = nodes[root].edges;
        for (const auto part : {BadNegative, BadEnums, BadWindow, HasReferences, Shift}) {
            require(std::count_if(edges.begin(), edges.end(), [part](const Edge& edge) {
                return edge.part == part;
            }) == 1, "missing range removal dependency");
        }
    } else if (predicate()) require(invoke, "missing verified predicate dispatch");
    else if (floating()) require(comparer && nodes[ComparerIndex].sealed && nodes[FloatEquals].sealed &&
                                  nodes[IsNaN].sealed, "incomplete floating search graph");
    else require(nodes[Scalar].sealed && nodes[Equal].sealed && nodes[Negator].sealed &&
            (root != Remove || erase), "incomplete scalar search graph");
    if (root == Remove || root == RemoveAll || root == RemoveRange) list.access_ = Access::Remove;
    list.body_.method = &method;
    list.body_.origin = &core.image;
    list.body_.owner = owner;
    list.body_.signature = {{Kind::I32}, std::vector<Type>(method.parameter_count, Type{Kind::I32}), !array};
    if (root == RemoveRange || reverses(root)) list.body_.signature.result = {};
    if (array) {
        list.body_.signature.parameters[0] = {array_kind(static_cast<uint8_t>(element))};
        if (!reverses(root) && floating()) list.body_.signature.parameters[1] = {floating_kind()};
        else if (!reverses(root) && needle() == K::Wide) list.body_.signature.parameters[1] = {Kind::I64};
    }
    if (!array && floating()) list.body_.signature.parameters.at(0) = {floating_kind()};
    if (predicate()) list.body_.signature.parameters.back() = callback;
}

const LinkedListItem* LinkedListItem::failure(const Method* method) const {
    if (!method) return nullptr;
    if (search_) {
        const LinkedListItem* found = nullptr;
        for (const auto& fault : search_->faults) {
            if (!fault->failure(method)) continue;
            // Reused ThrowHelper overloads have no unique parameter or
            // resource. Callers can obtain the executed edge from execute_search.
            if (found && (found->parameter() != fault->parameter() || found->message() != fault->message() ||
                          found->null_parameter() != fault->null_parameter())) return nullptr;
            found = fault.get();
        }
        return found || !search_->erase ? found : search_->erase->failure(method);
    }
    return helper_ == method || null_helper_ == method ? this : nullptr;
}
