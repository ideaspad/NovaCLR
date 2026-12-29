// Included by linked_scalar.cpp. Binds and validates original .NET 10.0.14
// CoreLib IL for System.Guid constructors, serialization, comparison, equality,
// relational operators, Version/Variant, AllBitsSet, and GetHashCode.
#include "vm/typed/linked_guid.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

namespace novaclr::vm::typed {
namespace guid_il {

using metadata::ParseError;
using E = metadata::ElementType;

constexpr std::string_view runtime_identity =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view core_identity =
    "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0";

constexpr uint32_t mask = 0x00ffffffu;

bool inspected(const Image& image) {
    constexpr std::string_view hash = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
    constexpr char digits[] = "0123456789abcdef";
    size_t i = 0;
    for (auto byte : image.sha256) {
        if (hash[i++] != digits[byte >> 4] || hash[i++] != digits[byte & 15]) return false;
    }
    return true;
}

bool named(const Module& core, uint32_t token, std::string_view name, std::string_view space = "System") {
    const auto rid = token & mask;
    const auto& t = core.tables;
    return (token >> 24) == 2 && rid && rid <= t.count(2) &&
           t.string(t.get(2, rid, 1)) == name && t.string(t.get(2, rid, 2)) == space;
}

uint32_t system_type(const Module& core, std::string_view name, std::string_view space = "System") {
    uint32_t found = 0;
    for (const auto& entry : core.classes) {
        if (entry.second.enclosing || entry.second.generic || !named(core, entry.first, name, space)) continue;
        if (found) throw ParseError{4, 0, "ambiguous CoreLib type"};
        found = entry.first;
    }
    if (!found) throw ParseError{5, 0, "missing CoreLib type"};
    return found;
}

bool match_span_byte(Shape& sig, bool writable) {
    return sig.take({0x15, 0x11}) && sig.runtime(writable ? "Span`1" : "ReadOnlySpan`1") && sig.take({1, 5});
}

void skip_in_modifier(Shape& sig, const Module& core) {
    auto copy = sig;
    uint32_t tok = 0;
    if (copy.take({0x1f}) && copy.type_def(tok) &&
        named(core, tok, "InAttribute", "System.Runtime.InteropServices")) {
        sig.commit(copy);
    }
}

enum class Op : uint8_t {
    Dead,
    Body,
    UnsafeAsRefInt,
    UnsafeAsRefGuid,
    UnsafeAddInt,
    UnsafeAsGuidToByte,
    UnsafeReadGuid,
    UnsafeWriteGuid,
    IsReferenceOrContains,
    GetArrayDataRef,
    Vector128Unavailable,
    ResourceString,
    FormatString,
    NewArgumentException,
    NewArgumentNullException
};

enum class FieldOp : uint8_t {
    None,
    GuidA, GuidB, GuidC, GuidD, GuidE, GuidF, GuidG, GuidH, GuidI, GuidJ, GuidK,
    IsLittleEndian,
    SpanReference,
    SpanLength,
    TypeField,
    NativeField,
    AddressField,
    TableFlags
};

struct Body;

struct Edge {
    Op kind = Op::Dead;
    FieldOp field = FieldOp::None;
    const Method* target = nullptr;
    const Body* child = nullptr;
    uint32_t token = 0;
};

struct Body {
    Function function;
    std::vector<Edge> edges;
    bool complete = false;
};

}  // namespace guid_il

bool linked_guid_candidate(const metadata::MemberIdentity& ref) {
    if (ref.type != "System.Guid" ||
        (ref.assembly != guid_il::runtime_identity && ref.assembly != guid_il::core_identity)) return false;
    const auto& n = ref.name;
    const auto& s = ref.signature;
    if (n == ".ctor") {
        // String constructor stays on its existing path; all byte/span/component constructors use CoreLib IL.
        if (s.size() < 3 || s[0] != 0x20 || s[2] != 1) return false;
        if (s == std::vector<uint8_t>{0x20, 1, 1, 0x0e}) return false;
        return s[1] == 1 || s[1] == 2 || s[1] == 4 || s[1] == 11;
    }
    return n == "get_AllBitsSet" || n == "get_Variant" || n == "get_Version" ||
           n == "ToByteArray" || n == "TryWriteBytes" ||
           n == "GetHashCode" || n == "Equals" || n == "CompareTo" ||
           n == "op_Equality" || n == "op_Inequality" ||
           n == "op_LessThan" || n == "op_LessThanOrEqual" ||
           n == "op_GreaterThan" || n == "op_GreaterThanOrEqual";
}

bool linked_guid_request(const Module& source, uint32_t token, GuidRequest& request) {
    if ((token >> 24) != 10) return false;
    const auto& t = source.tables;
    const auto rid = token & guid_il::mask;
    if (!rid || rid > t.count(10)) return false;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(source, parent >> 3, "Guid")) return false;
    const auto name = t.string(t.get(10, rid, 1));
    const auto blob = t.blob(t.get(10, rid, 2));
    Shape sig(source, blob);
    const Type guid_t{Kind::GuidValue}, i32{Kind::I32}, obj{Kind::Object};
    const Type arr{Kind::ByteArray}, ro_bytes{Kind::ReadOnlyByteSpan}, rw_bytes{Kind::ByteSpan}, byref{Kind::ByRef};
    const auto accept = [&](Type ret, std::initializer_list<Type> params, bool inst, bool ctor = false) {
        request = {{ret, params, inst}, name, ctor, false};
        return true;
    };
    if (name == ".ctor") {
        if (sig.end({0x20, 1, 1, 0x1d, 5})) return accept({}, {arr}, true, true);
        if (auto s = sig; s.take({0x20, 1, 1}) && guid_il::match_span_byte(s, false) && s.end())
            return accept({}, {ro_bytes}, true, true);
        if (auto s = sig; s.take({0x20, 2, 1}) && guid_il::match_span_byte(s, false) && s.end({2}))
            return accept({}, {ro_bytes, i32}, true, true);
        if (sig.end({0x20, 4, 1, 8, 6, 6, 0x1d, 5}))
            return accept({}, {i32, i32, i32, arr}, true, true);
        if (sig.end({0x20, 11, 1, 8, 6, 6, 5, 5, 5, 5, 5, 5, 5, 5}) ||
            sig.end({0x20, 11, 1, 9, 7, 7, 5, 5, 5, 5, 5, 5, 5, 5}))
            return accept({}, {i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32}, true, true);
        return false;
    }
    if (name == "get_AllBitsSet") {
        return sig.take({0, 0, 0x11}) && sig.runtime("Guid") && sig.end() && accept(guid_t, {}, false);
    }
    if (name == "get_Variant" || name == "get_Version" || name == "GetHashCode") {
        return sig.end({0x20, 0, 8}) && accept(i32, {}, true);
    }
    if (name == "ToByteArray") {
        Shape s = sig;
        if (s.end({0x20, 0, 0x1d, 5})) return accept(arr, {}, true);
        return sig.end({0x20, 1, 0x1d, 5, 2}) && accept(arr, {i32}, true);
    }
    if (name == "TryWriteBytes") {
        Shape s = sig;
        if (s.take({0x20, 1, 2}) && guid_il::match_span_byte(s, true) && s.end())
            return accept(i32, {rw_bytes}, true);
        return sig.take({0x20, 3, 2}) && guid_il::match_span_byte(sig, true) && sig.end({2, 0x10, 8}) &&
               accept(i32, {rw_bytes, i32, byref}, true);
    }
    if (name == "Equals" || name == "CompareTo") {
        const uint8_t ret = name == "Equals" ? 2u : 8u;
        Shape s = sig;
        if (s.end({0x20, 1, ret, 0x1c})) return accept(i32, {obj}, true);
        return sig.take({0x20, 1, ret, 0x11}) && sig.runtime("Guid") && sig.end() && accept(i32, {guid_t}, true);
    }
    if (name == "op_Equality" || name == "op_Inequality" ||
        name == "op_LessThan" || name == "op_LessThanOrEqual" ||
        name == "op_GreaterThan" || name == "op_GreaterThanOrEqual") {
        return sig.take({0, 2, 2, 0x11}) && sig.runtime("Guid") && sig.take({0x11}) && sig.runtime("Guid") &&
               sig.end() && accept(i32, {guid_t, guid_t}, false);
    }
    return false;
}

struct LinkedGuid::Graph {
    using Body = guid_il::Body;
    using Edge = guid_il::Edge;
    using Op = guid_il::Op;
    using FieldOp = guid_il::FieldOp;
    const Module& core;
    GuidRequest request;
    uint32_t guid_type = 0;
    uint32_t byte_type = 0;
    uint32_t byte_type_id = 0;
    std::deque<Body> bodies;
    std::vector<std::u16string> literals;
    size_t cost = 0;
    size_t frames = 0;

    Graph(const Module& module, const Method& first, const GuidRequest& req) : core(module), request(req) {
        if (!linked_core_module(core) || !guid_il::inspected(core.image))
            throw metadata::ParseError{5, 0, "unrecognized Guid CoreLib module"};
        guid_type = guid_il::system_type(core, "Guid");
        byte_type = guid_il::system_type(core, "Byte");
        const auto& guid_class = core.classes.at(guid_type);
        const auto guid_attrs = core.tables.get(2, guid_type & guid_il::mask, 0);
        if (guid_attrs != 0x102109u || !guid_il::named(core, guid_class.base, "ValueType"))
            throw metadata::ParseError{5, 0, "unexpected System.Guid layout"};
        verify_guid_fields();
        if (!guid_il::named(core, core.classes.at(byte_type).base, "ValueType"))
            throw metadata::ParseError{5, 0, "unexpected System.Byte layout"};
        byte_type_id = (byte_type & guid_il::mask) << 2;
        if (&definition(core.image, first.token) != &first || core.owners.at(first.token) != guid_type ||
            first.type != "System.Guid" || first.name != request.name || first.has_sections ||
            !first.il_size || first.calling_convention != (request.signature.instance ? 0x20u : 0u) ||
            first.parameter_count != request.signature.parameters.size())
            throw metadata::ParseError{5, first.signature_offset, "invalid System.Guid entry definition"};
        if (request.constrained && (first.flags != 0xc6u || first.impl_flags))
            throw metadata::ParseError{5, first.signature_offset, "invalid constrained Guid override"};
        build(first, 0);
        bodies.front().function.signature = request.signature;
    }

    void verify_guid_fields() const {
        struct ExpectedField { std::string_view name; uint8_t tag; };
        constexpr ExpectedField expected[] = {
            {"_a", 8}, {"_b", 6}, {"_c", 6},
            {"_d", 5}, {"_e", 5}, {"_f", 5}, {"_g", 5},
            {"_h", 5}, {"_i", 5}, {"_j", 5}, {"_k", 5},
        };
        const auto& t = core.tables;
        const auto row = guid_type & guid_il::mask;
        const auto start = t.get(2, row, 4);
        const auto end = row < t.count(2) ? t.get(2, row + 1, 4) : t.count(4) + 1;
        size_t seen = 0;
        for (uint32_t i = start; i < end; ++i) {
            const auto flags = t.get(4, i, 0);
            if (flags & 0x10u) continue; // skip static Empty
            if (seen >= std::size(expected))
                throw metadata::ParseError{5, 0, "unexpected extra System.Guid field"};
            const auto name = t.string(t.get(4, i, 1));
            const auto sig = blob(core, 4, i, 2);
            if (flags != 0x21u || name != expected[seen].name || sig != Bytes{6, expected[seen].tag})
                throw metadata::ParseError{5, 0, "unexpected System.Guid field signature"};
            ++seen;
        }
        if (seen != std::size(expected))
            throw metadata::ParseError{5, 0, "incomplete System.Guid field layout"};
    }

    FieldOp classify_field(const Method& caller, const Instruction& ins) const {
        const auto table = ins.operand >> 24;
        const auto row = ins.operand & guid_il::mask;
        const auto& t = core.tables;
        if (table == 4) {
            if (!row || row > t.count(4)) throw metadata::ParseError{5, ins.il, "invalid Guid field token"};
            const auto owner = core.owners.at(ins.operand);
            const auto flags = t.get(4, row, 0);
            const auto name = t.string(t.get(4, row, 1));
            const auto sig = blob(core, 4, row, 2);
            if (ins.op == 0x7e) {
                if (!guid_il::named(core, owner, "BitConverter") ||
                    t.get(2, owner & guid_il::mask, 0) != 0x100181u ||
                    flags != 0x36u || name != "IsLittleEndian" || sig != Bytes{6, 2})
                    throw metadata::ParseError{5, ins.il, "invalid static field in Guid IL"};
                return FieldOp::IsLittleEndian;
            }
            if (owner == guid_type && flags == 0x21u) {
                if (name == "_a" && sig == Bytes{6, 8}) return FieldOp::GuidA;
                if (name == "_b" && sig == Bytes{6, 6}) return FieldOp::GuidB;
                if (name == "_c" && sig == Bytes{6, 6}) return FieldOp::GuidC;
                if (name == "_d" && sig == Bytes{6, 5}) return FieldOp::GuidD;
                if (name == "_e" && sig == Bytes{6, 5}) return FieldOp::GuidE;
                if (name == "_f" && sig == Bytes{6, 5}) return FieldOp::GuidF;
                if (name == "_g" && sig == Bytes{6, 5}) return FieldOp::GuidG;
                if (name == "_h" && sig == Bytes{6, 5}) return FieldOp::GuidH;
                if (name == "_i" && sig == Bytes{6, 5}) return FieldOp::GuidI;
                if (name == "_j" && sig == Bytes{6, 5}) return FieldOp::GuidJ;
                if (name == "_k" && sig == Bytes{6, 5}) return FieldOp::GuidK;
            }
            constexpr auto ns = "System.Runtime.CompilerServices";
            Shape s(core, t.blob(t.get(4, row, 2)));
            uint32_t type = 0;
            if (name == "m_type" && flags == 3u && guid_il::named(core, owner, "RuntimeTypeHandle") &&
                s.take({6, 0x12}) && s.type_def(type) && guid_il::named(core, type, "RuntimeType") && s.end() &&
                ins.op == 0x7b && caller.name == "GetTypeFromHandle") return FieldOp::TypeField;
            if (name == "m_handle" && flags == 3u && guid_il::named(core, owner, "RuntimeType") &&
                s.end({6, 0x18}) && ins.op == 0x7b && caller.name == "GetNativeTypeHandle")
                return FieldOp::NativeField;
            if (name == "m_asTAddr" && flags == 0x21u && guid_il::named(core, owner, "TypeHandle", ns) &&
                s.end({6, 0x0f, 1}) && owner == core.owners.at(caller.token))
                return FieldOp::AddressField;
            if (name == "Flags" && flags == 1u && guid_il::named(core, owner, "MethodTable", ns) &&
                s.end({6, 9}) && ins.op == 0x7b && caller.name == "get_IsValueType")
                return FieldOp::TableFlags;
            throw metadata::ParseError{5, ins.il, "unsupported field in Guid IL"};
        }
        if (table == 10) {
            if (!row || row > t.count(10)) throw metadata::ParseError{5, ins.il, "invalid span field MemberRef"};
            const auto name = t.string(t.get(10, row, 1));
            if (name == "_reference") return FieldOp::SpanReference;
            if (name == "_length") return FieldOp::SpanLength;
        }
        throw metadata::ParseError{5, ins.il, "unsupported field operand in Guid IL"};
    }

    const Method& resolve_span_member(uint32_t token) const {
        const auto& t = core.tables;
        const auto row = token & guid_il::mask;
        if (!row || row > t.count(10)) throw metadata::ParseError{5, 0, "invalid span MemberRef"};
        const auto parent = t.get(10, row, 0);
        if ((parent & 7u) != 4u) throw metadata::ParseError{5, 0, "expected TypeSpec parent"};
        const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {1, 1});
        const auto& parts = spec.type.children;
        if (spec.type.kind != guid_il::E::GenericInst || parts.size() != 2 || parts[0].kind != guid_il::E::ValueType)
            throw metadata::ParseError{5, 0, "invalid constructed span owner"};
        const auto type = parts[0].type_token;
        if (!guid_il::named(core, type, "ReadOnlySpan`1") && !guid_il::named(core, type, "Span`1"))
            throw metadata::ParseError{5, 0, "unexpected constructed owner in Guid IL"};
        const auto name = t.string(t.get(10, row, 1));
        const auto sig = t.blob(t.get(10, row, 2));
        const auto* bytes = core.image.bytes.data();
        const auto rid = type & guid_il::mask;
        const auto end = rid < t.count(2) ? t.get(2, rid + 1, 5) : t.count(6) + 1;
        const Method* found = nullptr;
        for (uint32_t i = t.get(2, rid, 5); i < end; ++i) {
            const auto& m = core.image.methods.at(i - 1);
            if (m.name != name || m.signature_size != sig.size ||
                !std::equal(bytes + sig.offset, bytes + sig.offset + sig.size, bytes + m.signature_offset)) continue;
            if (found) throw metadata::ParseError{4, sig.offset, "ambiguous span member in Guid IL"};
            found = &m;
        }
        if (!found) throw metadata::ParseError{5, sig.offset, "unresolved span member in Guid IL"};
        return *found;
    }

    const Method& value_type_override(const Method& slot) const {
        const auto owner = guid_il::system_type(core, "RuntimeType");
        const auto info = core.classes.at(owner).base;
        if (!guid_il::named(core, info, "TypeInfo", "System.Reflection") ||
            core.classes.at(info).base != core.owners.at(slot.token))
            throw metadata::ParseError{5, 0, "invalid RuntimeType hierarchy"};
        const auto& t = core.tables;
        const Method* found = nullptr;
        for (const auto type : {info, owner}) {
            const auto rid = type & guid_il::mask;
            const auto end = rid < t.count(2) ? t.get(2, rid + 1, 5) : t.count(6) + 1;
            for (uint32_t i = t.get(2, rid, 5); i < end; ++i) {
                const auto& m = core.image.methods.at(i - 1);
                if (m.name != slot.name || !Shape(core, {m.signature_offset, m.signature_size}).end({0x20, 0, 2}))
                    continue;
                if (found || type != owner || m.flags != 0xc4u || m.impl_flags)
                    throw metadata::ParseError{5, m.signature_offset, "invalid IsValueTypeImpl override"};
                found = &m;
            }
        }
        if (!found) throw metadata::ParseError{5, 0, "missing IsValueTypeImpl override"};
        return *found;
    }

    Edge bind(const Method& caller, const Instruction& ins, size_t depth) {
        using E = guid_il::E;
        const auto& t = core.tables;
        uint32_t token = ins.operand;
        if ((token >> 24) == 43) {
            const auto spec = metadata::read_method_spec(core.pe, t, token, {1, 2});
            if ((spec.method_token >> 24) != 6) return {};
            const auto row = spec.method_token & guid_il::mask;
            if (!row || row > core.image.methods.size()) return {};
            const auto& m = core.image.methods.at(row - 1);
            const auto& owner = m.type;
            const auto& name = m.name;
            const auto sig = signature(core.image, m);
            Edge edge;
            edge.target = &m;
            if (owner == "System.Runtime.CompilerServices.Unsafe" &&
                m.flags == 0x96u && m.impl_flags == 0x100u && m.calling_convention == 0x10u) {
                Shape us(core, {m.signature_offset, m.signature_size});
                if (name == "AsRef" && spec.arguments.size() == 1 && us.take({0x10, 1, 1, 0x10, 0x1e, 0})) {
                    guid_il::skip_in_modifier(us, core);
                    if (us.end({0x10, 0x1e, 0})) {
                        const auto& arg = spec.arguments[0];
                        if (arg.kind == E::I4) { edge.kind = Op::UnsafeAsRefInt; return edge; }
                        if ((arg.kind == E::Var && !arg.variable) ||
                            (arg.kind == E::ValueType && arg.type_token == guid_type)) {
                            edge.kind = Op::UnsafeAsRefGuid;
                            return edge;
                        }
                    }
                }
                if (name == "Add" && spec.arguments.size() == 1 && spec.arguments[0].kind == E::I4 &&
                    sig == Bytes{0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8}) {
                    edge.kind = Op::UnsafeAddInt;
                    return edge;
                }
                if (name == "As" && spec.arguments.size() == 2 &&
                    spec.arguments[0].kind == E::MethodVar && !spec.arguments[0].variable &&
                    spec.arguments[1].kind == E::U1 &&
                    sig == Bytes{0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}) {
                    edge.kind = Op::UnsafeAsGuidToByte;
                    return edge;
                }
                if (Shape rs(core, {m.signature_offset, m.signature_size});
                    name == "ReadUnaligned" && spec.arguments.size() == 1 &&
                    spec.arguments[0].kind == E::MethodVar && !spec.arguments[0].variable &&
                    rs.take({0x10, 1, 1, 0x1e, 0})) {
                    guid_il::skip_in_modifier(rs, core);
                    if (rs.end({0x10, 5})) {
                        edge.kind = Op::UnsafeReadGuid;
                        return edge;
                    }
                }
                if (name == "WriteUnaligned" && spec.arguments.size() == 1 &&
                    spec.arguments[0].kind == E::MethodVar && !spec.arguments[0].variable &&
                    sig == Bytes{0x10, 1, 2, 1, 0x10, 5, 0x1e, 0}) {
                    edge.kind = Op::UnsafeWriteGuid;
                    return edge;
                }
                return {};
            }
            if (owner == "System.Runtime.CompilerServices.RuntimeHelpers" &&
                name == "IsReferenceOrContainsReferences" && spec.arguments.size() == 1 &&
                spec.arguments[0].kind == E::MethodVar && !spec.arguments[0].variable &&
                sig == Bytes{0x10, 1, 0, 2}) {
                edge.kind = Op::IsReferenceOrContains;
                return edge;
            }
            if (owner == "System.Runtime.InteropServices.MemoryMarshal") {
                if (name == "GetArrayDataReference" && spec.arguments.size() == 1 &&
                    spec.arguments[0].kind == E::Var && !spec.arguments[0].variable &&
                    sig == Bytes{0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0}) {
                    edge.kind = Op::GetArrayDataRef;
                    return edge;
                }
                if (spec.arguments.size() == 1) {
                    const auto& arg = spec.arguments[0];
                    const bool is_guid = arg.kind == E::ValueType && arg.type_token == guid_type;
                    const bool is_byte = arg.kind == E::U1;
                    const bool is_mvar = arg.kind == E::MethodVar && !arg.variable;
                    if ((name == "Read" && is_guid) || (name == "Write" && is_guid) ||
                        (name == "AsBytes" && is_guid) ||
                        (name == "GetReference" && (is_byte || is_mvar))) {
                        edge.kind = Op::Body;
                        edge.child = &build(m, depth + 1);
                        return edge;
                    }
                }
            }
            return {};
        }
        if ((token >> 24) == 10) {
            const auto row = token & guid_il::mask;
            if (!row || row > t.count(10)) return {};
            const auto parent = t.get(10, row, 0);
            if ((parent & 7u) == 4u) {
                const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {1, 1});
                const auto& parts = spec.type.children;
                if (spec.type.kind == E::GenericInst && parts.size() == 2 && parts[0].kind == E::ValueType &&
                    guid_il::named(core, parts[0].type_token, "Vector128`1", "System.Runtime.Intrinsics")) {
                    // Dead SIMD branch inside EqualsCore.
                    return {};
                }
            }
            const auto& m = resolve_span_member(token);
            const auto& n = m.name;
            if (n == ".ctor" || n == "get_Length" || n == "op_Implicit") {
                return {Op::Body, FieldOp::None, &m, &build(m, depth + 1), 0};
            }
            return {};
        }
        if ((token >> 24) != 6) return {};
        const auto row = token & guid_il::mask;
        if (!row || row > core.image.methods.size()) return {};
        const auto& m = core.image.methods.at(row - 1);
        const auto& owner = m.type;
        const auto& name = m.name;
        const auto sig = signature(core.image, m);
        Edge edge;
        edge.target = &m;

        // Genuine VM services.
        if (owner == "System.Runtime.Intrinsics.Vector128" && name == "get_IsHardwareAccelerated" &&
            m.flags == 0x896u && !m.impl_flags && sig == Bytes{0, 0, 2}) {
            edge.kind = Op::Vector128Unavailable;
            return edge;
        }
        if (owner == "System.SR" && name == "GetResourceString" && caller.type == "System.SR" &&
            m.flags == 0x93u && !m.impl_flags && sig == Bytes{0, 1, 0x0e, 0x0e}) {
            edge.kind = Op::ResourceString;
            return edge;
        }
        if (owner == "System.SR" && name == "Format" && caller.type == "System.Guid" &&
            m.flags == 0x93u && !m.impl_flags && sig == Bytes{0, 2, 0x0e, 0x0e, 0x1c}) {
            edge.kind = Op::FormatString;
            return edge;
        }
        if (ins.op == 0x73 && name == ".ctor" && owner == "System.ArgumentException" &&
            sig == Bytes{0x20, 2, 1, 0x0e, 0x0e}) {
            edge.kind = Op::NewArgumentException;
            return edge;
        }
        if (ins.op == 0x73 && name == ".ctor" && owner == "System.ArgumentNullException" &&
            sig == Bytes{0x20, 1, 1, 0x0e}) {
            edge.kind = Op::NewArgumentNullException;
            return edge;
        }

        // Original CoreLib managed IL bodies.
        if (owner == "System.Guid" &&
            (name == ".ctor" || name == "EqualsCore" || name == "GetResult" ||
             name == "CompareTo" || name == "ThrowGuidArrayCtorArgumentException")) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        if (owner == "System.Buffers.Binary.BinaryPrimitives" && name == "ReverseEndianness" &&
            m.flags == 0x96u && (sig == Bytes{0, 1, 8, 8} || sig == Bytes{0, 1, 9, 9} ||
                                 sig == Bytes{0, 1, 6, 6} || sig == Bytes{0, 1, 7, 7})) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        if (owner == "System.Numerics.BitOperations" && (name == "RotateLeft" || name == "RotateRight") &&
            m.flags == 0x96u && sig == Bytes{0, 2, 9, 9, 8}) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        if (owner == "System.ArgumentNullException" &&
            ((name == "ThrowIfNull" && m.flags == 0x96u && sig == Bytes{0, 2, 1, 0x1c, 0x0e}) ||
             (name == "Throw" && m.flags == 0x93u && sig == Bytes{0, 1, 1, 0x0e}))) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        if (owner == "System.SR" &&
            (name == "get_Arg_GuidArrayCtor" || name == "get_Arg_MustBeGuid") &&
            m.flags == 0x893u && !m.impl_flags && sig == Bytes{0, 0, 0x0e}) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        // Span<byte>..ctor(byte[]) checks typeof(byte).IsValueType via original CoreLib IL.
        constexpr auto cs_ns = "System.Runtime.CompilerServices";
        Shape s(core, {m.signature_offset, m.signature_size});
        uint32_t type = 0;
        if (owner == "System.Type" && name == "GetTypeFromHandle" && m.flags == 0x96u && !m.impl_flags &&
            s.take({0, 1, 0x12}) && s.type_def(type) && guid_il::named(core, type, "Type") &&
            s.take({0x11}) && s.type_def(type) && guid_il::named(core, type, "RuntimeTypeHandle") && s.end()) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        if ((owner == "System.Type" || owner == "System.Runtime.CompilerServices.MethodTable") &&
            name == "get_IsValueType" && m.flags == 0x886u && !m.impl_flags && sig == Bytes{0x20, 0, 2}) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        if (ins.op == 0x6f && owner == "System.Type" && name == "IsValueTypeImpl" &&
            m.flags == 0x1c4u && !m.impl_flags && sig == Bytes{0x20, 0, 2}) {
            const auto& impl = value_type_override(m);
            edge.kind = Op::Body;
            edge.target = &impl;
            edge.child = &build(impl, depth + 1);
            return edge;
        }
        if (owner == "System.RuntimeType" && name == "GetNativeTypeHandle" && m.flags == 0x83u && !m.impl_flags &&
            s.take({0x20, 0, 0x11}) && s.type_def(type) && guid_il::named(core, type, "TypeHandle", cs_ns) && s.end()) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        if (owner == "System.Runtime.CompilerServices.TypeHandle" && m.impl_flags == 0x100u) {
            if ((name == ".ctor" && m.flags == 0x1886u && sig == Bytes{0x20, 1, 1, 0x0f, 1}) ||
                (name == "get_IsTypeDesc" && m.flags == 0x886u && sig == Bytes{0x20, 0, 2}) ||
                (name == "AsMethodTable" && m.flags == 0x86u && s.take({0x20, 0, 0x0f, 0x11}) &&
                 s.type_def(type) && guid_il::named(core, type, "MethodTable", cs_ns) && s.end())) {
                edge.kind = Op::Body;
                edge.child = &build(m, depth + 1);
                return edge;
            }
        }
        if (owner == "System.GC" && name == "KeepAlive" && m.flags == 0x96u && m.impl_flags == 8u &&
            sig == Bytes{0, 1, 1, 0x1c}) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        // Unreachable guard/error helpers (ThrowInvalidTypeWithPointersNotSupported,
        // ThrowArgumentOutOfRangeException, ThrowArrayTypeMismatchException, Object.GetType,
        // Type.op_Inequality, Type.IsSubclassOf) remain Op::Dead.
        return {};
    }

    const Body& build(const Method& method, size_t depth) {
        if (depth > 12 || bodies.size() >= 32 || method.il_size > 4096 || method.max_stack > 16 ||
            method.local_count > 8 || method.parameter_count > 12)
            throw metadata::ParseError{7, method.il_offset, "Guid graph body limit"};
        for (const auto& existing : bodies) {
            if (existing.function.method != &method) continue;
            if (existing.complete) return existing;
            throw metadata::ParseError{5, method.il_offset, "recursive Guid edge"};
        }
        if (cost + method.il_size > 1024 * 1024)
            throw metadata::ParseError{7, method.il_offset, "typed dependency graph limit"};
        auto& body = bodies.emplace_back();
        auto& fn = body.function;
        fn.method = &method;
        fn.origin = &core.image;
        fn.owner = core.owners.at(method.token);
        decode(core, fn);
        decode_handlers(core, fn);
        if (!method.il_size || !fn.handlers.empty())
            throw metadata::ParseError{5, method.il_offset, "invalid Guid body"};
        cost += method.il_size;
        frames += size_t{method.max_stack + method.local_count + method.parameter_count + 1u} * 32;
        body.edges.resize(fn.code.size());
        for (size_t i = 0; i < fn.code.size(); ++i) {
            const auto& ins = fn.code[i];
            auto& edge = body.edges[i];
            if (ins.tail || ins.alignment || ins.read_only || ins.is_volatile || ins.implementation || ins.constraint)
                throw metadata::ParseError{5, method.il_offset + ins.il, "invalid Guid prefix"};
            if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) {
                edge = bind(method, ins, depth);
            } else if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d || ins.op == 0x7e) {
                edge.field = classify_field(method, ins);
                if (ins.op == 0x7c && edge.field != FieldOp::GuidA)
                    throw metadata::ParseError{5, method.il_offset + ins.il, "invalid Guid field address"};
            } else if (ins.op == 0x72) {
                literals.push_back(metadata::UserStringHeap(core.pe).read(
                    ins.operand, method.il_offset + ins.il + 1, 1024));
                edge.token = static_cast<uint32_t>(literals.size());
            } else if (ins.op == 0x75 || ins.op == 0xa5) {
                if (ins.operand != guid_type)
                    throw metadata::ParseError{5, method.il_offset + ins.il, "invalid Guid cast operand"};
                edge.token = guid_type;
            } else if (ins.op == 0x8d) {
                if (ins.operand != byte_type)
                    throw metadata::ParseError{5, method.il_offset + ins.il, "invalid Guid newarr operand"};
                edge.token = byte_type;
            } else if (ins.op == 0x71 || ins.op == 0x81) {
                if (ins.operand == guid_type) {
                    edge.token = guid_type;
                } else {
                    const auto type = metadata::read_type_spec(core.pe, core.tables, ins.operand, {1, 1});
                    if (type.type.kind != guid_il::E::MethodVar || type.type.variable)
                        throw metadata::ParseError{5, method.il_offset + ins.il, "invalid Guid object operand"};
                    edge.token = guid_type;
                }
            } else if (ins.op == 0xfe1c) {
                const auto type = metadata::read_type_spec(core.pe, core.tables, ins.operand, {1, 1});
                if (type.type.kind != guid_il::E::MethodVar || type.type.variable)
                    throw metadata::ParseError{5, method.il_offset + ins.il, "invalid Guid sizeof operand"};
                edge.token = 16;
            } else if (ins.op == 0xfe15) {
                const auto type = metadata::read_type_spec(core.pe, core.tables, ins.operand, {1, 1});
                if (type.type.kind != guid_il::E::GenericInst || type.type.children.size() != 2 ||
                    type.type.children[0].kind != guid_il::E::ValueType ||
                    (!guid_il::named(core, type.type.children[0].type_token, "ReadOnlySpan`1") &&
                     !guid_il::named(core, type.type.children[0].type_token, "Span`1")))
                    throw metadata::ParseError{5, method.il_offset + ins.il, "invalid Guid initobj operand"};
                edge.token = 1;
            } else if (ins.op == 0xd0) {
                if ((ins.operand >> 24) == 2) {
                    edge.token = 0; // dead branch token (e.g. ValueType in IsValueTypeImpl)
                } else {
                    const auto type = metadata::read_type_spec(core.pe, core.tables, ins.operand, {1, 1});
                    if (type.type.kind == guid_il::E::Var && !type.type.variable &&
                        method.type == "System.Span`1" && method.name == ".ctor") {
                        edge.token = byte_type_id;
                    } else {
                        edge.token = 0; // dead branch token (e.g. T or T[])
                    }
                }
            }
        }
        body.complete = true;
        return body;
    }
};

LinkedGuid::LinkedGuid(const Module& core, const Method& method, const GuidRequest& request)
    : graph_(std::make_shared<Graph>(core, method, request)) {}

const GuidRequest& LinkedGuid::request() const { return graph_->request; }
const Function& LinkedGuid::root() const { return graph_->bodies.front().function; }
bool LinkedGuid::is_ctor() const { return graph_->request.is_ctor; }
size_t LinkedGuid::bytes() const { return graph_->cost; }
size_t LinkedGuid::frame_bytes() const { return graph_->frames; }

LinkedGraph::LinkedGraph(const ManagedCalls* owner, const Image& source, uint32_t member,
                         const Function& caller, std::shared_ptr<const LinkedGuid> guid)
    : owner_(owner), source_(&source), member_(member), constructed_(false),
      bytes_(guid->bytes()), frame_bytes_(guid->frame_bytes()), guid_(std::move(guid)) {
    auto& body = functions_.emplace_back();
    body.function = guid_->root();
    body.scope.image = body.function.origin;
    body.scope.entry = body.function.method->token;
    (void)caller;
}

}  // namespace novaclr::vm::typed
