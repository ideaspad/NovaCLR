// Included by linked_scalar.cpp. The accepted body family comes from the
// inspected implementation image. MemberRefs are still resolved in the
// original caller's scope, before any scalar stack types are projected.
#include "vm/typed/linked_span_order.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/generic.h"
#include "vm/typed/numbers.h"

namespace novaclr::vm::typed {
namespace span_order {

using metadata::ParseError;
using E = metadata::ElementType;

constexpr std::string_view memory_identity =
    "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";

constexpr std::array<std::string_view, 14> names{
    "", "", "Boolean", "Char", "SByte", "", "Int16", "UInt16", "Int32", "UInt32", "Int64", "UInt64", "Single", "Double"
};

bool bitwise(uint8_t tag) { return tag >= 2 && tag <= 11; }

// The bitwise overloads use Byte / Int16 / Int32 / Int64 for the
// comparison. The caller's original signedness still controls its view.
uint8_t comparison_tag(uint8_t tag) {
    if (!bitwise(tag)) return 0;
    if (tag == 2 || tag == 4 || tag == 5) return 5;
    if (tag == 3 || tag == 6 || tag == 7) return 6;
    return tag == 8 || tag == 9 ? 8 : 10;
}

uint32_t width(uint8_t tag) {
    if (tag == 3 || tag == 6 || tag == 7) return 2;
    if (tag == 8 || tag == 9 || tag == 12) return 4;
    return tag == 10 || tag == 11 || tag == 13 ? 8 : 1;
}

Kind numeric(uint8_t tag) {
    if (tag == 12) return Kind::F32;
    if (tag == 13) return Kind::F64;
    return tag == 10 || tag == 11 ? Kind::I64 : Kind::I32;
}

Type view_type(bool writable, uint8_t tag) {
    if (tag == 3) return {writable ? Kind::CharSpan : Kind::ReadOnlyCharSpan};
    if (!writable && tag == 5) return {Kind::ReadOnlyByteSpan};
    if (tag == 8 || tag == 9) return {writable ? Kind::Span : Kind::ReadOnlySpan, tag == 9 ? 9u : 0u};
    if (tag == 12) return {writable ? Kind::SingleSpan : Kind::ReadOnlySingleSpan};
    return {writable ? Kind::NumericSpan : Kind::ReadOnlyNumericSpan, tag};
}

bool boolean(std::string_view name) {
    return name == "SequenceEqual" || name == "StartsWith" || name == "EndsWith" || name == "Contains";
}

bool candidate(std::string_view name, uint8_t tag, bool pair) {
    if (name == "SequenceCompareTo") return pair;
    if ((name == "StartsWith" || name == "EndsWith") && !pair) return true;
    if (bitwise(tag) && pair && (name == "IndexOf" || name == "LastIndexOf")) return tag == 3 || width(tag) >= 4;
    if (name == "SequenceEqual" || name == "StartsWith" || name == "EndsWith") return pair;
    if (name == "Contains" || name == "Count") return !pair;
    return name == "IndexOf" || name == "LastIndexOf";
}

bool inspected(const Image& image) {
    constexpr std::string_view hash = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
    constexpr char digits[] = "0123456789abcdef";
    size_t i = 0;
    for (auto byte : image.sha256)
        if (hash[i++] != digits[byte >> 4] || hash[i++] != digits[byte & 15]) return false;
    return true;
}

constexpr uint32_t mask = 0x00ffffffu;

bool definition(const Module& core, uint32_t token, std::string_view name) {
    const auto rid = token & mask;
    const auto& t = core.tables;
    return (token >> 24) == 2 && rid && rid <= t.count(2) &&
           t.string(t.get(2, rid, 1)) == name && t.string(t.get(2, rid, 2)) == "System";
}

bool method_variable(const metadata::TypeNode& arg) {
    return arg.kind == E::MethodVar && !arg.variable && arg.children.empty();
}

bool view_parameter(const Module& core, const metadata::TypeNode& arg, bool writable) {
    return arg.kind == E::GenericInst && arg.children.size() == 2 && arg.children[0].kind == E::ValueType &&
           definition(core, arg.children[0].type_token, writable ? "Span`1" : "ReadOnlySpan`1") &&
           method_variable(arg.children[1]);
}

const Method& entry(const Module& core, uint32_t owner, const SpanOrderRequest& req) {
    if (!linked_core_module(core) || !inspected(core.image) || !definition(core, owner, "MemoryExtensions"))
        throw ParseError{5, 0, "unrecognized span extension module"};
    const auto& sig_args = req.signature.parameters;
    const bool bytes = req.tag == 5 && !req.writable &&
        (req.pair ? req.name == "SequenceEqual" || req.name == "StartsWith" : req.name == "IndexOf");
    if (req.tag >= names.size() || (names[req.tag].empty() && !bytes) || !candidate(req.name, req.tag, req.pair) ||
        req.signature.instance || req.signature.result != Type{Kind::I32} || sig_args.size() != 2 ||
        sig_args[0] != view_type(req.writable, req.tag) ||
        sig_args[1] != (req.pair ? view_type(false, req.tag) : Type{numeric(req.tag)}))
        throw ParseError{5, 0, "invalid closed span extension signature"};
    const Method* found = nullptr;
    const auto& t = core.tables;
    const auto row = owner & mask;
    const auto end = row < t.count(2) ? t.get(2, row + 1, 5) : t.count(6) + 1;
    for (uint32_t i = t.get(2, row, 5); i < end; ++i) {
        const auto& m = core.image.methods.at(i - 1);
        if (m.name != req.name || (m.flags & 0x17u) != 0x16u || m.parameter_count != 2 || !m.il_size)
            continue;
        const auto sig = metadata::read_method_signature(core.pe, t, m.token);
        const auto& slots = sig.signature.children;
        if (sig.generic_arity != 1 || sig.signature.calling_convention != 0x10 || slots.size() != 3 ||
            slots[0].kind != (boolean(req.name) ? E::Boolean : E::I4) ||
            !view_parameter(core, slots[1], req.writable) ||
            !(req.pair ? view_parameter(core, slots[2], false) : method_variable(slots[2]))) continue;
        if (found) throw ParseError{4, m.signature_offset, "ambiguous span extension"};
        found = &m;
    }
    if (!found) throw ParseError{5, 0, "no matching span extension definition"};
    return *found;
}

enum class Op { Body, Dead, Bitwise, Add, Same, Less, Cast, Reinterpret, HardwareUnavailable,
                AsBytes, AddBytes, SameBytes, ReadUnaligned, NewArgument, Resource, AsChar };
struct Body;
struct Edge {
    Op kind = Op::Dead;
    const Method* target = nullptr;
    const Body* child = nullptr;
    uint32_t token = 0;
    const char* exception = nullptr;
};

struct Body {
    Function function;
    std::vector<Edge> edges;
    bool complete = false;
};

}  // namespace span_order

bool span_order_request(const Module& source, const Function& caller, uint32_t token, SpanOrderRequest& request) {
    using namespace span_order;
    if (token >> 24 != 43 || !caller.method) return false;
    const auto& t = source.tables;
    const auto scope = metadata::method_definition_scope(t, caller.method->token);
    const auto spec = metadata::read_method_spec(source.pe, t, token, scope);
    const auto ref = spec.method_token;
    if (ref >> 24 != 10 || spec.arguments.size() != 1 || !spec.arguments[0].children.empty()) return false;
    auto actual = spec.arguments.front();
    if (actual.kind == E::Var || actual.kind == E::MethodVar) {
        const auto& slots = actual.kind == E::Var ? caller.declaring_arguments : caller.method_arguments;
        if (scope.method_arity != caller.method_arguments.size() ||
            scope.type_arity != caller.declaring_arguments.size() || actual.variable >= slots.size()) return false;
        actual = generic_argument_node(source, slots.at(actual.variable));
    }
    const auto tag = static_cast<uint8_t>(actual.kind);
    if (tag >= names.size() || names[tag].empty()) return false;
    const auto rid = ref & mask;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7) != 1 || !assembly_type_ref(source, parent >> 3, "MemoryExtensions", "System", memory_identity))
        return false;
    const auto name = t.string(t.get(10, rid, 1));
    Shape sig(source, t.blob(t.get(10, rid, 2)));
    const uint8_t result = boolean(name) ? 2 : 8;
    if (!sig.take({0x10, 1, 2, result, 0x15, 0x11})) return false;
    const bool writable = sig.runtime("Span`1");
    if (!writable && !sig.runtime("ReadOnlySpan`1")) return false;
    if (!sig.take({1, 0x1e, 0})) return false;
    const bool pair = sig.take({0x15, 0x11});
    if (pair && (!sig.runtime("ReadOnlySpan`1") || !sig.take({1}))) return false;
    if (!sig.end({0x1e, 0}) || !candidate(name, tag, pair) || (!pair && writable &&
        (name == "StartsWith" || name == "EndsWith"))) return false;
    const auto other = pair ? view_type(false, tag) : Type{numeric(tag)};
    request = {{{Kind::I32}, {view_type(writable, tag), other}, false}, tag, pair, writable, name};
    return true;
}

struct LinkedSpanOrder::Graph {
    using Body = span_order::Body;
    using Edge = span_order::Edge;
    using Op = span_order::Op;
    const Module& core;
    SpanOrderRequest request;
    std::deque<Body> bodies;
    std::deque<Body> resource_getters;
    size_t cost = 0;
    size_t frames = 0;
    uint32_t element = 0;
    const Method* compare = nullptr;
    const Method* equal = nullptr;
    uint8_t search = 0;
    bool byte_comparison = false;
    const Method* scalar_equality = nullptr;
    const Method* scalar_equals = nullptr;
    const Method* negation = nullptr;
    uint32_t negator = 0;
    std::vector<std::u16string> literals;

    bool ordinal() const {
        return request.strings() && request.name == "CompareOrdinal";
    }

    bool substring() const {
        return request.strings() && request.pair && request.name == "Contains";
    }

    bool char_sequence() const {
        return !request.strings() && request.tag == 3 && request.pair &&
               (request.name == "SequenceCompareTo" || request.name == "IndexOf" || request.name == "LastIndexOf");
    }

    bool char_search() const {
        return substring() || (char_sequence() && request.name != "SequenceCompareTo");
    }

    bool char_helper(const Method& method) const {
        return char_sequence() && method.type == "System.SpanHelpers" && method.name == request.name &&
               method.flags == 0x96 && !method.impl_flags &&
               signature(core.image, method) == Bytes{0, 4, 8, 0x10, 3, 8, 0x10, 3, 8};
    }

    // ValueType.Equals already holds two byte addresses. Bind the same
    // inspected helper directly without synthesizing MemoryExtensions IL.
    Graph(const Module& module, const Method& first, ByteEquality) : core(module) {
        if (!linked_core_module(core) || !span_order::inspected(core.image) ||
            !span_order::definition(core, core.owners.at(first.token), "SpanHelpers") ||
            &definition(core.image, first.token) != &first || first.type != "System.SpanHelpers" ||
            first.name != "SequenceEqual" || first.flags != 0x96 || first.impl_flags || first.has_sections ||
            first.parameter_count != 3 || first.calling_convention ||
            signature(core.image, first) != Bytes{0,3,2,0x10,5,0x10,5,0x19})
            throw metadata::ParseError{5, first.signature_offset, "invalid byte equality helper"};
        request = {{}, 5, true, false, first.name};
        byte_comparison = true;
        build(first, 0);
    }

    // A non-generic String declaration calls the same SpanHelpers methods
    // as MemoryExtensions. Keep the original reference until IL takes
    // _firstChar's address. In particular null and "" are distinct here.
    Graph(const Module& module, const Method& first) : core(module) {
        const auto sig = signature(core.image, first);
        if (!linked_core_module(core) || !span_order::inspected(core.image) || first.type != "System.String" ||
            !span_order::definition(core, core.owners.at(first.token), "String") ||
            &definition(core.image, first.token) != &first || !string_order_shape(first.name, sig) ||
            first.impl_flags || first.has_sections || first.calling_convention != sig[0] ||
            (first.local_count && (sig != Bytes{0x20, 3, 8, 3, 8, 8} || first.local_count > 2)) ||
            first.parameter_count != sig[1] || (first.flags & 0x17u) != (sig[0] ? 6u : 0x16u))
            throw metadata::ParseError{5, first.signature_offset, "invalid String comparison definition"};
        const bool instance = sig[0] != 0;
        const bool pair = sig.back() == 0x0e;
        const Type text{Kind::String};
        Signature shape{{Kind::I32}, std::vector<Type>(sig[1], pair ? text : Type{Kind::I32}), instance};
        request = {std::move(shape), 3, pair, false, first.name};
        byte_comparison = pair;
        // Substring search needs both the Int16 candidate scan and the
        // byte comparison of the remaining code units.
        if (!pair || substring()) {
            search = span_order::comparison_tag(request.tag);
            bind_operators();
            element = core.owners.at(scalar_equality->token);
        }
        build(first, 0);
        bodies.front().function.signature = request.signature;
    }

    Graph(const Module& module, uint32_t owner, const SpanOrderRequest& req) : core(module), request(req) {
        const auto& first = span_order::entry(core, owner, request);
        const auto element_name = req.tag == 5 ? std::string_view("Byte") : span_order::names[req.tag];
        const auto& t = core.tables;
        for (uint32_t i = 1; i <= t.count(2); ++i) {
            if (!span_order::definition(core, 0x02000000u | i, element_name)) continue;
            element = 0x02000000u | i;
            const auto end = i < t.count(2) ? t.get(2, i + 1, 5) : t.count(6) + 1;
            for (uint32_t j = t.get(2, i, 5); j < end; ++j) {
                const auto& m = core.image.methods.at(j - 1);
                if (m.name != "CompareTo" && m.name != "Equals") continue;
                const uint8_t result = m.name == "Equals" ? 2 : 8;
                Shape sig(core, t.blob(t.get(6, j, 4)));
                if (!sig.end({0x20, 1, result, req.tag}) || (m.flags & 0x17u) != 0x06u) continue;
                auto& selected = m.name == "Equals" ? equal : compare;
                if (selected) throw metadata::ParseError{4, m.signature_offset, "ambiguous closed comparison"};
                selected = &m;
            }
            break;
        }
        if (!element || !compare || !equal) throw metadata::ParseError{5, 0, "unavailable closed comparison"};
        byte_comparison = span_order::bitwise(req.tag) && req.pair &&
            (req.name == "SequenceEqual" || req.name == "StartsWith" || req.name == "EndsWith" || char_sequence());
        if (char_search() || (!req.pair && (req.name == "IndexOf" || req.name == "LastIndexOf" ||
                                            req.name == "Contains" || req.name == "Count")))
            search = span_order::comparison_tag(req.tag);
        if (search && req.name == "Count") {
            const auto canonical = search == 5 ? std::string_view("Byte") : span_order::names[search];
            for (uint32_t i = 1; i <= t.count(2); ++i) {
                if (!span_order::definition(core, 0x02000000u | i, canonical)) continue;
                for (auto j = t.get(2, i, 5); j < t.get(2, i + 1, 5); ++j) {
                    const auto& m = core.image.methods.at(j - 1);
                    if (m.name != "Equals" || !Shape(core, t.blob(t.get(6, j, 4))).end({0x20, 1, 2, search})) continue;
                    if (scalar_equals) throw metadata::ParseError{4, m.signature_offset, "ambiguous search equality"};
                    scalar_equals = &m;
                }
                break;
            }
            if (!scalar_equals) throw metadata::ParseError{5, 0, "missing search equality"};
        } else if (search) bind_operators();
        build(first, 0);
        bodies.front().function.signature = request.signature;
    }

    const Method& member(const Instruction& ins, uint32_t token) const;
    void bind_operators();
    const Method* constrained(const Instruction& ins, uint32_t row) const;
    const Body& build(const Method& method, size_t depth);
    Edge bind(const Method& caller, const Instruction& ins, size_t depth);
};

// Resolve static abstract interface slots through the closed implementing
// type's MethodImpl table. The vector forms are distinct slots and cannot
// be substituted for their scalar overloads.
void LinkedSpanOrder::Graph::bind_operators() {
    using namespace span_order;
    const auto& t = core.tables;
    const auto type = search == 5 ? std::string_view("Byte") : names[search];
    for (uint32_t i = 1; i <= t.count(25); ++i) {
        const auto owner = t.get(25, i, 0);
        const bool scalar = definition(core, 0x02000000u | owner, type);
        if (!scalar && t.string(t.get(2, owner, 1)) != "DontNegate`1") continue;
        const auto decl = t.get(25, i, 2);
        const auto body = t.get(25, i, 1);
        if (!(decl & 1) || (body & 1)) continue;
        const auto name = t.string(t.get(10, decl >> 1, 1));
        if (name != (scalar ? "op_Equality" : "NegateIfNeeded")) continue;
        const auto& target = core.image.methods.at((body >> 1) - 1);
        if (!(target.flags & 0x10)) continue;
        Shape sig(core, t.blob(t.get(6, body >> 1, 4)));
        if (scalar ? !sig.end({0, 2, 2, search, search}) : !sig.end({0, 1, 2, 2})) continue;
        auto& slot = scalar ? scalar_equality : negation;
        if (slot) throw ParseError{4, target.signature_offset, "ambiguous scalar operator slot"};
        slot = &target;
        if (!scalar) negator = 0x02000000u | owner;
    }
    if (!scalar_equality || !negation) throw ParseError{5, 0, "unresolved scalar search slots"};
}

const Method* LinkedSpanOrder::Graph::constrained(const Instruction& ins, uint32_t row) const {
    using namespace span_order;
    if (!search || ins.op != 0x28) return nullptr;
    const auto& t = core.tables;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 4) return nullptr;
    const auto receiver = metadata::read_type_spec(core.pe, t, ins.constraint, {0, 2});
    const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {0, 2});
    const auto& parts = spec.type.children;
    if (spec.type.kind != E::GenericInst || parts.size() < 2 || parts[0].kind != E::Class ||
        !method_variable(parts[1]) || receiver.type.kind != E::MethodVar) return nullptr;
    const auto type = parts[0].type_token & mask;
    const auto name = t.string(t.get(10, row, 1));
    const auto owner = t.string(t.get(2, type, 1));
    Shape sig(core, t.blob(t.get(10, row, 2)));
    if (name == "op_Equality" && owner == "IEqualityOperators`3" && t.string(t.get(2, type, 2)) == "System.Numerics" &&
        !receiver.type.variable && parts.size() == 4 && method_variable(parts[2]) && parts[3].kind == E::Boolean &&
        sig.end({0, 2, 0x13, 2, 0x13, 0, 0x13, 1})) return scalar_equality;
    if (name == "NegateIfNeeded" && owner == "INegator`1" && receiver.type.variable == 1 && parts.size() == 2 &&
        sig.end({0, 1, 2, 2})) return negation;
    return nullptr;
}

const Method& LinkedSpanOrder::Graph::member(const Instruction& ins, uint32_t token) const {
    using namespace span_order;
    const auto& t = core.tables;
    const auto row = token & mask;
    if (token >> 24 == 6 && row && row <= core.image.methods.size() && !ins.constraint)
        return core.image.methods.at(row - 1);
    if (token >> 24 != 10 || !row || row > t.count(10))
        throw ParseError{5, 0, "invalid internal span reference"};
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 4) throw ParseError{5, 0, "expected constructed owner"};
    const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {1, 1});
    const auto& parts = spec.type.children;
    if (spec.type.kind != E::GenericInst || parts.size() != 2 || parts[1].variable ||
        (parts[1].kind != E::Var && !method_variable(parts[1])))
        throw ParseError{5, 0, "invalid internal span construction"};
    const auto type = parts[0].type_token;
    const auto name = t.string(t.get(10, row, 1));
    const auto sig = t.blob(t.get(10, row, 2));
    if (ins.constraint) {
        const auto receiver = metadata::read_type_spec(core.pe, t, ins.constraint, {0, 1});
        if (ins.op != 0x6f || !method_variable(receiver.type) || !method_variable(parts[1]) ||
            parts[0].kind != E::Class)
            throw ParseError{5, sig.offset, "invalid constrained span receiver"};
        if (definition(core, type, "IComparable`1") && name == "CompareTo" &&
            Shape(core, sig).end({0x20, 1, 8, 0x13, 0})) return *compare;
        if (definition(core, type, "IEquatable`1") && name == "Equals" &&
            Shape(core, sig).end({0x20, 1, 2, 0x13, 0})) return *equal;
        throw ParseError{5, sig.offset, "unresolved constrained span member"};
    }
    if (parts[0].kind != E::ValueType ||
        (!definition(core, type, "ReadOnlySpan`1") && !definition(core, type, "Span`1")))
        throw ParseError{5, sig.offset, "invalid span member owner"};
    const auto* bytes = core.image.bytes.data();
    const auto rid = type & mask;
    const Method* found = nullptr;
    for (auto i = t.get(2, rid, 5); i < t.get(2, rid + 1, 5); ++i) {
        const auto& method = core.image.methods.at(i - 1);
        if (method.name != name || method.signature_size != sig.size ||
            !std::equal(bytes + sig.offset, bytes + sig.offset + sig.size, bytes + method.signature_offset)) continue;
        if (found) throw ParseError{4, sig.offset, "ambiguous span edge"};
        found = &method;
    }
    if (!found) throw ParseError{5, sig.offset, "unavailable generic span member"};
    return *found;
}

LinkedSpanOrder::Graph::Edge LinkedSpanOrder::Graph::bind(const Method& caller, const Instruction& ins, size_t depth) {
    using namespace span_order;
    uint32_t token = ins.operand;
    bool closes_t = false;
    bool cast = false;
    bool as_bytes = false;
    bool as_char = false;
    uint8_t byte_access = 0;
    bool search_helper = false;
    const bool chars = char_helper(caller);
    const bool text_search = char_search() && caller.type == "System.SpanHelpers";
    if (token >> 24 == 43) {
        const auto spec = metadata::read_method_spec(core.pe, core.tables, token, {1, 2});
        token = spec.method_token;
        if (spec.arguments.empty() || spec.arguments.size() > 2) return {};
        const auto& arg = spec.arguments.front();
        closes_t = (arg.kind == E::Var || arg.kind == E::MethodVar) && !arg.variable;
        if (spec.arguments.size() == 2) {
            const bool utf16 = static_cast<uint8_t>(arg.kind) == 3 && request.tag == 3 &&
                (chars || (request.strings() && caller.type == "System.String") ||
                 (caller.type == "System.SpanHelpers" && caller.name == "IndexOfChar") ||
                 (text_search && (caller.name == "IndexOf" || caller.name == "NonPackedIndexOfChar")));
            const auto& other = spec.arguments[1];
            const bool negated = other.kind == E::GenericInst && other.children.size() == 2 &&
                                 other.children[0].type_token == negator;
            if (text_search && caller.name == "NonPackedIndexOfChar" &&
                static_cast<uint8_t>(arg.kind) == search && negated &&
                static_cast<uint8_t>(other.children[1].kind) == search) {
                search_helper = true;
            } else {
                if ((!search && !byte_comparison) || (!method_variable(arg) && !utf16)) return {};
                as_bytes = byte_comparison && static_cast<uint8_t>(other.kind) == 5;
                as_char = char_sequence() && caller.type == "System.MemoryExtensions" &&
                          method_variable(arg) && static_cast<uint8_t>(other.kind) == request.tag;
                cast = as_bytes || as_char || (search && static_cast<uint8_t>(other.kind) == search);
                if (utf16) {
                    if (!cast) return {};
                    closes_t = true;
                }
                search_helper = (other.kind == E::MethodVar && other.variable == 1) ||
                    (negated && method_variable(other.children[1]));
                if (!cast && !search_helper) return {};
            }
        } else if (!closes_t) {
            const auto kind = static_cast<uint8_t>(arg.kind);
            if (kind == request.tag &&
                (chars || (text_search && caller.name == "IndexOf") ||
                 (request.ranged() && caller.type == "System.String" && caller.name == request.name)))
                closes_t = true;
            else if (search && kind == search) search_helper = true;
            else if (byte_comparison) byte_access = kind;
            else return {};
        }
    }
    if (token >> 24 == 10 && (search || byte_comparison)) {
        const auto row = token & mask;
        if (ins.constraint && ins.op == 0x28) {
            const auto* callee = constrained(ins, row);
            if (!callee) return {};
            return {Op::Body, callee, &build(*callee, depth + 1)};
        }
        const auto name = core.tables.string(core.tables.get(10, row, 1));
        if (name != "get_Length" && name != "get_Item" && name != ".ctor" && name != "op_Implicit" &&
            name != "Equals" && name != "CompareTo") return {};
    }
    const auto& open = member(ins, token);
    const auto& method = &open == equal && scalar_equals && caller.name == "CountValueType" ? *scalar_equals : open;
    const auto& owner = method.type;
    const auto& name = method.name;
    Edge edge;
    edge.target = &method;
    // Runtime-supplied intrinsics have no usable managed implementation.
    // All ordinary methods, including the span accessors and type operations,
    // must execute decoded IL. Non-taken specializations remain uncallable.
    if (owner == "System.Runtime.CompilerServices.Unsafe" && byte_comparison && (byte_access || as_bytes)) {
        if (as_bytes && name == "As") edge.kind = Op::AsBytes;
        if (byte_access == 5 && name == "AreSame") edge.kind = Op::SameBytes;
        if (byte_access == 5 && name == "AddByteOffset") edge.kind = Op::AddBytes;
        if ((byte_access == 7 || byte_access == 9 || byte_access == 0x19 || (chars && byte_access == 8)) &&
            name == "ReadUnaligned") {
            edge.kind = Op::ReadUnaligned;
            edge.token = byte_access == 0x19 ? sizeof(uintptr_t) : width(byte_access);
        }
        return edge;
    }
    if (owner == "System.Runtime.CompilerServices.Unsafe" && closes_t) {
        if (cast && name == "BitCast") edge.kind = Op::Cast;
        if (cast && name == "As") {
            if (as_char) {
                if (signature(core.image, method) != Bytes{0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}) return {};
                edge.kind = Op::AsChar;
            } else edge.kind = Op::Reinterpret;
        }
        if (name == "Add") edge.kind = Op::Add;
        if (name == "AreSame") edge.kind = Op::Same;
        if (name == "IsAddressLessThan") edge.kind = Op::Less;
        return edge;
    }
    if (owner == "System.Runtime.CompilerServices.RuntimeHelpers" && closes_t && name == "IsBitwiseEquatable") {
        edge.kind = Op::Bitwise;
        return edge;
    }
    // Report the same scalar ISA profile to generic and fixed-size vectors.
    if (chars && owner == "System.Numerics.Vector" && name == "get_IsHardwareAccelerated" &&
        method.flags == 0x896 && !method.impl_flags && signature(core.image, method) == Bytes{0, 0, 2}) {
        edge.kind = Op::HardwareUnavailable;
        return edge;
    }
    if ((search || byte_comparison) &&
                  ((owner == "System.Runtime.Intrinsics.Vector128" && name == "get_IsHardwareAccelerated") ||
                   (owner == "System.Runtime.Intrinsics.X86.Sse2" && name == "get_IsSupported"))) {
        edge.kind = Op::HardwareUnavailable;
        return edge;
    }
    const bool integer = search && (
        (owner == "System.PackedSpanHelpers" && name == "get_PackedIndexOfIsSupported") ||
        (owner == "System.SpanHelpers" && search_helper &&
         (name == "IndexOfValueType" || name == "LastIndexOfValueType" || name == "ContainsValueType" ||
          name == "CountValueType" || name == "NonPackedIndexOfValueType")) ||
        (owner == "System.SpanHelpers" && closes_t && name == "NonPackedContainsValueType"));
    // Char is bitwise equatable and has a dedicated two-byte specialization.
    // Keep the fallback SpanHelpers<T> edge dead, as with the other non-taken
    // widths. The MemoryExtensions IL still selects the path at execution.
    const bool generic_helper = owner == "System.SpanHelpers" && closes_t && !char_sequence();
    const bool allowed = (owner == "System.Type" && (name == "GetTypeFromHandle" || name == "op_Equality")) ||
        (owner == "System.Runtime.InteropServices.MemoryMarshal" && closes_t && name == "GetReference") ||
        (owner == "System.Span`1" && name == "op_Implicit") ||
        (owner == "System.ReadOnlySpan`1" && (name == ".ctor" || name == "get_Item" || name == "get_Length")) ||
        (owner == "System.MemoryExtensions" && closes_t && name == request.name) ||
        (generic_helper && (name == "SequenceCompareTo" || name == "SequenceEqual" ||
          name == "Contains" || name == "Count" || name == "IndexOf" || name == "LastIndexOf")) ||
        char_helper(method) ||
        (&method == compare || &method == equal || &method == scalar_equals) ||
        (byte_comparison && owner == "System.SpanHelpers" && !closes_t &&
         (name == "SequenceEqual" || name == "LoadUShort" || name == "LoadUInt" || name == "LoadNUInt")) ||
        (owner == "System.Int32" && name == "CompareTo") ||
        ((owner == "System.Single" || owner == "System.Double") && name == "IsNaN");
    const bool text = request.strings() &&
        ((owner == "System.String" && (name == "Equals" || name == "EqualsHelper" || name == "get_Length" ||
                                      name == "GetRawStringDataAsUInt8")) ||
         (search && owner == "System.SpanHelpers" && name == "IndexOfChar"));
    if (text && name == "get_Length") {
        LinkedSignature layout;
        if (!string_method_signature(core, method, layout))
            throw ParseError{5, method.signature_offset, "invalid String layout"};
    }
    const bool scan = char_search() && owner == "System.SpanHelpers" &&
        (name == "IndexOfChar" || name == "NonPackedIndexOfChar") &&
        method.flags == 0x93 && method.impl_flags == 0x100 &&
        signature(core.image, method) == Bytes{0, 3, 8, 0x10, 3, 3, 8};
    const bool find = substring() &&
        ((owner == "System.SpanHelpers" && name == "IndexOf") ||
         (owner == "System.Runtime.CompilerServices.RuntimeHelpers" && name == "IsKnownConstant" &&
          signature(core.image, method) == Bytes{0, 1, 2, 14}));
    // The two-argument overloads compute their third argument in IL.
    const bool range = request.ranged() && caller.type == "System.String" && owner == caller.type &&
        name == request.name && ins.op == 0x28 && signature(core.image, method) == Bytes{0x20, 3, 8, 3, 8, 8};
    const bool helper = owner == "System.ThrowHelper" &&
        ((substring() && (name == "ThrowArgumentNullException" || name == "GetArgumentName")) ||
         (request.ranged() && (name == "ThrowArgumentOutOfRangeException" ||
          name == "GetArgumentOutOfRangeException" || name == "GetArgumentName" || name == "GetResourceString")));
    if (helper) {
        LinkedSignature slots;
        if (ins.op != 0x28 || !argument_helper_signature(core, method, slots))
            throw ParseError{5, method.signature_offset, "invalid String search throw helper"};
    }
    const bool getter = request.ranged() && caller.type == "System.ThrowHelper" &&
        caller.name == "GetResourceString" && owner == "System.SR" && name.rfind("get_", 0) == 0;
    if (getter && (ins.op != 0x28 || method.impl_flags || method.local_count || method.has_sections ||
                   (method.flags & 0x0817u) != 0x0813u || signature(core.image, method) != Bytes{0, 0, 14}))
        throw ParseError{5, method.signature_offset, "invalid String search resource accessor"};
    if (request.ranged() && caller.type == "System.SR" && owner == caller.type && name == "GetResourceString") {
        LinkedEdge lookup;
        if (ins.op != 0x28 || !service(lookup, method, ins.op, signature(core.image, method), {}, caller) ||
            lookup.kind != LinkedKind::Resource)
            throw ParseError{5, method.signature_offset, "invalid String search resource lookup"};
        edge.kind = Op::Resource;
        return edge;
    }
    const bool null_ctor = substring() && caller.name == "ThrowArgumentNullException" &&
                           owner == "System.ArgumentNullException";
    const bool range_ctor = request.ranged() && caller.name == "GetArgumentOutOfRangeException" &&
                            owner == "System.ArgumentOutOfRangeException";
    if ((null_ctor || range_ctor) && caller.type == "System.ThrowHelper" && ins.op == 0x73 && name == ".ctor") {
        LinkedEdge ctor;
        if (!service(ctor, method, ins.op, signature(core.image, method), {}, caller) ||
            ctor.kind != LinkedKind::Construct || !ctor.exception ||
            ctor.signature.parameters.size() != (range_ctor ? 2u : 1u))
            throw ParseError{5, method.signature_offset, "invalid String search exception"};
        edge.kind = Op::NewArgument;
        edge.exception = ctor.exception;
        return edge;
    }
    const bool compare_text = ordinal() &&
        ((owner == "System.String" && name == "CompareOrdinalHelper") ||
         (owner == "System.Math" && name == "Min" && signature(core.image, method) == Bytes{0, 2, 8, 8, 8}));
    if (allowed || integer || text || scan || find || range || helper || getter || compare_text) {
        edge.kind = Op::Body;
        edge.child = &build(method, depth + 1);
    }
    return edge;
}

const LinkedSpanOrder::Graph::Body& LinkedSpanOrder::Graph::build(const Method& method, size_t depth) {
    using namespace span_order;
    if (depth > 12 || bodies.size() > 24 || method.il_size > 4096 || method.max_stack > 16 ||
        method.local_count > (char_search() && method.type == "System.SpanHelpers" &&
                              (method.name == "IndexOf" || method.name == "LastIndexOf") ? 40u : 16u) ||
        method.parameter_count > 5)
        throw ParseError{7, method.il_offset, "span extension body limit"};
    // A resource switch has many independent getter bodies. Keep them out
    // of the span algorithm's bounded recursive closure. Charge all decoded
    // bytes and frames, including untaken cases, to the enclosing plan.
    const bool resource = request.ranged() && method.type == "System.SR";
    auto& group = resource ? resource_getters : bodies;
    for (const auto& old : group) {
        if (old.function.method != &method) continue;
        if (old.complete) return old;
        throw ParseError{5, method.il_offset, "recursive span extension edge"};
    }
    if (bodies.size() + resource_getters.size() >= 128 || cost + method.il_size > 1024 * 1024)
        throw ParseError{7, method.il_offset, "typed dependency graph limit"};
    auto& body = group.emplace_back();
    auto& fn = body.function;
    fn.method = &method;
    fn.origin = &core.image;
    fn.owner = core.owners.at(method.token);
    decode(core, fn);
    decode_handlers(core, fn);
    if (!method.il_size || !fn.handlers.empty()) throw ParseError{5, method.il_offset, "invalid span extension body"};
    cost += method.il_size;
    frames += size_t{method.max_stack + method.local_count + method.parameter_count + 1u} * 32;
    body.edges.resize(fn.code.size());
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = body.edges[i];
        if (ins.tail || ins.alignment || ins.read_only || ins.is_volatile || ins.implementation ||
            (ins.constraint && ins.op != 0x6f && !(search && ins.op == 0x28)))
            throw ParseError{5, method.il_offset + ins.il, "invalid span extension prefix"};
        if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) {
            edge = bind(method, ins, depth);
        } else if (ins.op == 0x72 &&
                   (resource || ((substring() || request.ranged()) && method.type == "System.ThrowHelper" &&
                    (method.name == "GetArgumentName" || method.name == "GetResourceString")))) {
            literals.push_back(metadata::UserStringHeap(core.pe).read(ins.operand, method.il_offset + ins.il + 1, 1024));
            edge.token = static_cast<uint32_t>(literals.size());
        } else if (request.strings() && method.type == "System.String" &&
                   (ins.op == 0x7b || ins.op == 0x7c)) {
            const auto rid = ins.operand & mask;
            const bool first = ordinal() && method.name == "CompareOrdinal" && ins.op == 0x7b;
            const bool data = ins.op == 0x7c || first;
            if (ins.operand >> 24 != 4 || core.owners.at(ins.operand) != fn.owner ||
                core.tables.get(4, rid, 0) != (data ? 0x81u : 0xa1u) ||
                core.tables.string(core.tables.get(4, rid, 1)) != (data ? "_firstChar" : "_stringLength") ||
                blob(core, 4, rid, 2) != (data ? Bytes{6, 3} : Bytes{6, 8}))
                throw ParseError{5, method.il_offset + ins.il, "invalid String comparison field"};
            edge.token = first ? 6 : data ? 5 : 4;
        } else if (ins.op == 0x7b || ins.op == 0x7d) {
            const auto table = ins.operand >> 24;
            const auto row = ins.operand & mask;
            const auto name = core.tables.string(core.tables.get(table, row, 1));
            if (name == "_reference") edge.token = 1;
            else if (name == "_length") edge.token = 2;
            else if (method.type == "System.Type" && method.name == "GetTypeFromHandle" && table == 4)
                edge.token = 3;
            else throw ParseError{5, method.il_offset + ins.il, "invalid span extension field"};
        } else if (ins.op == 0xd0 || ins.op == 0x71 || ins.op == 0x8c || ins.op == 0xfe15 || ins.op == 0xfe1c) {
            if (ins.operand >> 24 == 2 && ins.op == 0xd0) edge.token = ins.operand;
            else {
                const auto type = metadata::read_type_spec(core.pe, core.tables, ins.operand, {0, 2});
                if (search && ins.op == 0xd0 && !method_variable(type.type)) continue;
                if (!method_variable(type.type))
                    throw ParseError{5, method.il_offset + ins.il, "invalid closed element"};
                edge.token = element;
            }
        }
    }
    body.complete = true;
    return body;
}

LinkedSpanOrder::LinkedSpanOrder(const Module& module, const Method& method)
    : graph_(std::make_shared<Graph>(module, method)) {}

LinkedSpanOrder::LinkedSpanOrder(const Module& module, const Method& method, ByteEquality direct)
    : graph_(std::make_shared<Graph>(module, method, direct)) {}

LinkedSpanOrder::LinkedSpanOrder(const Module& module, uint32_t owner, const SpanOrderRequest& request)
    : graph_(std::make_shared<Graph>(module, owner, request)) {}

const SpanOrderRequest& LinkedSpanOrder::request() const { return graph_->request; }
const Function& LinkedSpanOrder::root() const { return graph_->bodies.front().function; }
size_t LinkedSpanOrder::bytes() const { return graph_->cost; }
size_t LinkedSpanOrder::frame_bytes() const { return graph_->frames; }

LinkedGraph::LinkedGraph(const ManagedCalls* owner, const Image& source, uint32_t member,
                         const Function& caller, std::shared_ptr<const LinkedSpanOrder> order)
    : owner_(owner), source_(&source), member_(member), constructed_(!order->request().strings()),
      bytes_(order->bytes()), frame_bytes_(order->frame_bytes()), span_order_(std::move(order)) {
    auto& body = functions_.emplace_back();
    body.function = span_order_->root();
    if (constructed_) {
        method_arguments_ = caller.method_arguments;
        declaring_arguments_ = caller.declaring_arguments;
        body.arguments.method = {span_order_->request().tag};
    } else if (body.function.signature.instance) {
        body.receiver = {Kind::String};
    }
    body.scope.image = body.function.origin;
    body.scope.entry = body.function.method->token;
}

}  // namespace novaclr::vm::typed
