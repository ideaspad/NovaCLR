// Included by linked_scalar.cpp. Binds and validates original .NET 10.0.14
// CoreLib IL for System.BitConverter byte[] / Span<byte> / ReadOnlySpan<byte>
// GetBytes, TryWriteBytes, To* readers, and ToString formatting overloads.
#include "vm/typed/linked_bit_converter.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

namespace novaclr::vm::typed {
namespace bc_il {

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

struct ScalarInfo {
    std::string_view reader;
    uint8_t tag;
    Kind kind;
    BitValueKind bkind;
    uint32_t width;
    std::string_view named_type = {};

    bool take(Shape& sig) const {
        return sig.take({tag}) && (named_type.empty() || sig.runtime(named_type));
    }
};

constexpr ScalarInfo scalars[] = {
    {"ToBoolean", 2, Kind::I32, BitValueKind::Bool, 1},
    {"ToChar", 3, Kind::I32, BitValueKind::Char, 2},
    {"ToInt16", 6, Kind::I32, BitValueKind::Int16, 2},
    {"ToUInt16", 7, Kind::I32, BitValueKind::UInt16, 2},
    {"ToInt32", 8, Kind::I32, BitValueKind::Int32, 4},
    {"ToUInt32", 9, Kind::I32, BitValueKind::UInt32, 4},
    {"ToInt64", 10, Kind::I64, BitValueKind::Int64, 8},
    {"ToUInt64", 11, Kind::I64, BitValueKind::UInt64, 8},
    {"ToSingle", 12, Kind::F32, BitValueKind::Single, 4},
    {"ToDouble", 13, Kind::F64, BitValueKind::Double, 8},
    {"ToHalf", 0x11, Kind::HalfBits, BitValueKind::Half, 2, "Half"},
    {"ToInt128", 0x11, Kind::Int128Bits, BitValueKind::Int128, 16, "Int128"},
    {"ToUInt128", 0x11, Kind::UInt128Bits, BitValueKind::UInt128, 16, "UInt128"},
};

enum class Op : uint8_t {
    Dead,
    Body,
    UnsafeWrite,
    UnsafeRead,
    UnsafeBitCastI32ToF32,
    UnsafeBitCastI64ToF64,
    UnsafeAddByte,
    UnsafeAddChar,
    GetArrayDataRef,
    FastAllocateStringInternal,
    ResourceString,
    FormatTwo,
    FormatThree,
    NewArgNull,
    NewArgOutOfRange1,
    NewArgOutOfRange2,
    NewArgOutOfRange3,
    NewArg2
};

enum class FieldOp : uint8_t {
    None,
    HalfValue,
    StringEmpty,
    StringFirstChar,
    StringLength,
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
    BitValueKind access = BitValueKind::None;
    const Method* target = nullptr;
    const Body* child = nullptr;
    uint32_t token = 0;
};

struct Body {
    Function function;
    std::vector<Edge> edges;
    bool complete = false;
};

BitValueKind node_value_kind(const metadata::TypeNode& node,
                             uint32_t half_type, uint32_t i128_type, uint32_t u128_type) {
    switch (node.kind) {
    case E::U1: return BitValueKind::Bool;
    case E::Char: return BitValueKind::Char;
    case E::I2: return BitValueKind::Int16;
    case E::U2: return BitValueKind::UInt16;
    case E::I4: return BitValueKind::Int32;
    case E::U4: return BitValueKind::UInt32;
    case E::I8: return BitValueKind::Int64;
    case E::U8: return BitValueKind::UInt64;
    case E::R4: return BitValueKind::Single;
    case E::R8: return BitValueKind::Double;
    case E::ValueType:
        if (node.type_token == half_type) return BitValueKind::Half;
        if (node.type_token == i128_type) return BitValueKind::Int128;
        if (node.type_token == u128_type) return BitValueKind::UInt128;
        return BitValueKind::None;
    default: return BitValueKind::None;
    }
}

}  // namespace bc_il

bool linked_bit_converter_candidate(const metadata::MemberIdentity& ref) {
    if (ref.type != "System.BitConverter" ||
        (ref.assembly != bc_il::runtime_identity && ref.assembly != bc_il::core_identity)) return false;
    const auto& n = ref.name;
    if (n == "GetBytes" || n == "TryWriteBytes" || n == "ToString") return true;
    for (const auto& s : bc_il::scalars) {
        if (n == s.reader) return true;
    }
    return false;
}

bool linked_bit_converter_request(const Module& source, uint32_t token, BitConverterRequest& request) {
    if ((token >> 24) != 10) return false;
    const auto& t = source.tables;
    const auto rid = token & bc_il::mask;
    if (!rid || rid > t.count(10)) return false;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(source, parent >> 3, "BitConverter")) return false;
    const auto name = t.string(t.get(10, rid, 1));
    const auto blob = t.blob(t.get(10, rid, 2));
    Shape sig(source, blob);
    const Type i32{Kind::I32}, arr{Kind::ByteArray}, text{Kind::String};
    const Type ro_bytes{Kind::ReadOnlyByteSpan}, rw_bytes{Kind::ByteSpan};
    if (name == "ToString") {
        if (sig.end({0, 1, 14, 0x1d, 5})) {
            request = {{text, {arr}, false}, name, BitValueKind::None, 4};
            return true;
        }
        if (sig.end({0, 2, 14, 0x1d, 5, 8})) {
            request = {{text, {arr, i32}, false}, name, BitValueKind::None, 4};
            return true;
        }
        if (sig.end({0, 3, 14, 0x1d, 5, 8, 8})) {
            request = {{text, {arr, i32, i32}, false}, name, BitValueKind::None, 4};
            return true;
        }
        return false;
    }
    for (const auto& sc : bc_il::scalars) {
        if (name == "GetBytes") {
            auto s = sig;
            if (s.take({0, 1, 0x1d, 5}) && sc.take(s) && s.end()) {
                request = {{arr, {{sc.kind}}, false}, name, sc.bkind, 0};
                return true;
            }
        } else if (name == "TryWriteBytes") {
            auto s = sig;
            if (s.take({0, 2, 2}) && bc_il::match_span_byte(s, true) && sc.take(s) && s.end()) {
                request = {{i32, {rw_bytes, {sc.kind}}, false}, name, sc.bkind, 1};
                return true;
            }
        } else if (name == sc.reader) {
            auto s1 = sig;
            if (s1.take({0, 1}) && sc.take(s1) && bc_il::match_span_byte(s1, false) && s1.end()) {
                request = {{{sc.kind}, {ro_bytes}, false}, name, sc.bkind, 3};
                return true;
            }
            auto s2 = sig;
            if (s2.take({0, 2}) && sc.take(s2) && s2.end({0x1d, 5, 8})) {
                request = {{{sc.kind}, {arr, i32}, false}, name, sc.bkind, 2};
                return true;
            }
            return false;
        }
    }
    return false;
}

struct LinkedBitConverter::Graph {
    using Body = bc_il::Body;
    using Edge = bc_il::Edge;
    using Op = bc_il::Op;
    using FieldOp = bc_il::FieldOp;

    const Module& core;
    BitConverterRequest request;
    uint32_t bc_type = 0;
    uint32_t byte_type = 0;
    uint32_t char_type = 0;
    uint32_t string_type = 0;
    uint32_t int32_type = 0;
    uint32_t half_type = 0;
    uint32_t i128_type = 0;
    uint32_t u128_type = 0;
    uint32_t byte_type_id = 0;
    uint32_t string_type_id = 0;
    std::deque<Body> bodies;
    std::vector<std::u16string> literals;
    size_t cost = 0;
    size_t frames = 0;

    Graph(const Module& module, const Method& first, const BitConverterRequest& req)
        : core(module), request(req) {
        if (!linked_core_module(core) || !bc_il::inspected(core.image))
            throw metadata::ParseError{5, 0, "unrecognized BitConverter CoreLib module"};
        bc_type = bc_il::system_type(core, "BitConverter");
        byte_type = bc_il::system_type(core, "Byte");
        char_type = bc_il::system_type(core, "Char");
        string_type = bc_il::system_type(core, "String");
        int32_type = bc_il::system_type(core, "Int32");
        half_type = bc_il::system_type(core, "Half");
        i128_type = bc_il::system_type(core, "Int128");
        u128_type = bc_il::system_type(core, "UInt128");
        if (!bc_il::named(core, core.classes.at(byte_type).base, "ValueType") ||
            !bc_il::named(core, core.classes.at(half_type).base, "ValueType") ||
            !bc_il::named(core, core.classes.at(string_type).base, "Object"))
            throw metadata::ParseError{5, 0, "unexpected BitConverter CoreLib type layout"};
        byte_type_id = (byte_type & bc_il::mask) << 2;
        string_type_id = (string_type & bc_il::mask) << 2;
        if (&definition(core.image, first.token) != &first || core.owners.at(first.token) != bc_type ||
            first.type != "System.BitConverter" || first.name != request.name || first.has_sections ||
            !first.il_size || first.calling_convention != 0u ||
            first.parameter_count != request.signature.parameters.size() ||
            (first.flags & 0x17u) != 0x16u)
            throw metadata::ParseError{5, first.signature_offset, "invalid System.BitConverter entry definition"};
        build(first, 0);
        bodies.front().function.signature = request.signature;
    }

    const Method& find_method(uint32_t owner_type, std::string_view name, const Bytes& sig) const {
        const auto& t = core.tables;
        const auto rid = owner_type & bc_il::mask;
        const auto end = rid < t.count(2) ? t.get(2, rid + 1, 5) : t.count(6) + 1;
        const Method* found = nullptr;
        for (uint32_t i = t.get(2, rid, 5); i < end; ++i) {
            const auto& m = core.image.methods.at(i - 1);
            if (m.name != name || signature(core.image, m) != sig) continue;
            if (found) throw metadata::ParseError{4, m.signature_offset, "ambiguous CoreLib method"};
            found = &m;
        }
        if (!found) throw metadata::ParseError{5, 0, "missing CoreLib method"};
        return *found;
    }

    const Method& virtual_override(const Method& slot, std::string_view expected_name,
                                   uint32_t expected_flags) const {
        const auto owner = bc_il::system_type(core, "RuntimeType");
        const auto info = core.classes.at(owner).base;
        if (!bc_il::named(core, info, "TypeInfo", "System.Reflection") ||
            core.classes.at(info).base != core.owners.at(slot.token))
            throw metadata::ParseError{5, 0, "invalid RuntimeType hierarchy"};
        const auto& t = core.tables;
        const auto want_sig = signature(core.image, slot);
        const Method* found = nullptr;
        for (const auto type : {info, owner}) {
            const auto rid = type & bc_il::mask;
            const auto end = rid < t.count(2) ? t.get(2, rid + 1, 5) : t.count(6) + 1;
            for (uint32_t i = t.get(2, rid, 5); i < end; ++i) {
                const auto& m = core.image.methods.at(i - 1);
                if (m.name != expected_name || signature(core.image, m) != want_sig) continue;
                if (found || type != owner || m.flags != expected_flags || m.impl_flags)
                    throw metadata::ParseError{5, m.signature_offset, "invalid RuntimeType override"};
                found = &m;
            }
        }
        if (!found) throw metadata::ParseError{5, 0, "missing RuntimeType override"};
        return *found;
    }

    const Method& resolve_span_member(uint32_t token) const {
        const auto& t = core.tables;
        const auto row = token & bc_il::mask;
        if (!row || row > t.count(10)) throw metadata::ParseError{5, 0, "invalid span MemberRef"};
        const auto parent = t.get(10, row, 0);
        if ((parent & 7u) != 4u) throw metadata::ParseError{5, 0, "expected TypeSpec parent"};
        const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {1, 1});
        const auto& parts = spec.type.children;
        if (spec.type.kind != bc_il::E::GenericInst || parts.size() != 2 || parts[0].kind != bc_il::E::ValueType)
            throw metadata::ParseError{5, 0, "invalid constructed span owner"};
        const auto type = parts[0].type_token;
        if (!bc_il::named(core, type, "ReadOnlySpan`1") && !bc_il::named(core, type, "Span`1"))
            throw metadata::ParseError{5, 0, "unexpected constructed span owner"};
        const auto name = t.string(t.get(10, row, 1));
        const auto sig = t.blob(t.get(10, row, 2));
        const auto* bytes = core.image.bytes.data();
        const auto rid = type & bc_il::mask;
        const auto end = rid < t.count(2) ? t.get(2, rid + 1, 5) : t.count(6) + 1;
        const Method* found = nullptr;
        for (uint32_t i = t.get(2, rid, 5); i < end; ++i) {
            const auto& m = core.image.methods.at(i - 1);
            if (m.name != name || m.signature_size != sig.size ||
                !std::equal(bytes + sig.offset, bytes + sig.offset + sig.size, bytes + m.signature_offset)) continue;
            if (found) throw metadata::ParseError{4, sig.offset, "ambiguous span member"};
            found = &m;
        }
        if (!found) throw metadata::ParseError{5, sig.offset, "unresolved span member"};
        return *found;
    }

    FieldOp classify_field(const Method& caller, const Instruction& ins) const {
        const auto table = ins.operand >> 24;
        const auto row = ins.operand & bc_il::mask;
        const auto& t = core.tables;
        if (table == 4) {
            if (!row || row > t.count(4)) throw metadata::ParseError{5, ins.il, "invalid field token"};
            const auto owner = core.owners.at(ins.operand);
            const auto flags = t.get(4, row, 0);
            const auto name = t.string(t.get(4, row, 1));
            const auto sig = blob(core, 4, row, 2);
            if (ins.op == 0x7e) {
                if (owner == string_type && flags == 0x36u && name == "Empty" && sig == Bytes{6, 0x0e})
                    return FieldOp::StringEmpty;
                throw metadata::ParseError{5, ins.il, "unsupported static field in BitConverter IL"};
            }
            if (owner == half_type && name == "_value" && sig == Bytes{6, 7} && ins.op == 0x7d &&
                caller.type == "System.Half" && caller.name == ".ctor")
                return FieldOp::HalfValue;
            if (owner == string_type && name == "_firstChar" && sig == Bytes{6, 3} && ins.op == 0x7c &&
                caller.type == "System.String" && caller.name == "GetRawStringData")
                return FieldOp::StringFirstChar;
            if (owner == string_type && name == "_stringLength" && sig == Bytes{6, 8} && ins.op == 0x7b &&
                caller.type == "System.String" && caller.name == "get_Length")
                return FieldOp::StringLength;
            constexpr auto ns = "System.Runtime.CompilerServices";
            Shape s(core, t.blob(t.get(4, row, 2)));
            uint32_t type = 0;
            if (name == "m_type" && flags == 3u && bc_il::named(core, owner, "RuntimeTypeHandle") &&
                s.take({6, 0x12}) && s.type_def(type) && bc_il::named(core, type, "RuntimeType") && s.end())
                return FieldOp::TypeField;
            if (name == "m_handle" && flags == 3u && bc_il::named(core, owner, "RuntimeType") &&
                s.end({6, 0x18}) && ins.op == 0x7b)
                return FieldOp::NativeField;
            if (name == "m_asTAddr" && flags == 0x21u && bc_il::named(core, owner, "TypeHandle", ns) &&
                s.end({6, 0x0f, 1}) && owner == core.owners.at(caller.token))
                return FieldOp::AddressField;
            if (name == "Flags" && flags == 1u && bc_il::named(core, owner, "MethodTable", ns) &&
                s.end({6, 9}) && ins.op == 0x7b && caller.name == "get_IsValueType")
                return FieldOp::TableFlags;
            throw metadata::ParseError{5, ins.il, "unsupported field in BitConverter IL"};
        }
        if (table == 10) {
            if (!row || row > t.count(10)) throw metadata::ParseError{5, ins.il, "invalid span field MemberRef"};
            const auto name = t.string(t.get(10, row, 1));
            if (name == "_reference") return FieldOp::SpanReference;
            if (name == "_length") return FieldOp::SpanLength;
        }
        throw metadata::ParseError{5, ins.il, "unsupported field operand in BitConverter IL"};
    }

    Edge bind(const Method& caller, const Instruction& ins, size_t depth) {
        using E = bc_il::E;
        const auto& t = core.tables;
        const uint32_t token = ins.operand;
        if (ins.constraint) {
            if ((token >> 24) != 10 || (ins.constraint >> 24) != 27) return {};
            const auto cspec = metadata::read_type_spec(core.pe, t, ins.constraint, {0, 1});
            if (cspec.type.kind != E::MethodVar || cspec.type.variable) return {};
            const auto row = token & bc_il::mask;
            if (!row || row > t.count(10)) return {};
            const auto name = t.string(t.get(10, row, 1));
            if (caller.type == "System.ArgumentOutOfRangeException") {
                if (caller.name == "ThrowIfNegative" && ins.op == 0x28 && name == "IsNegative") {
                    const auto& target = find_method(int32_type, "IsNegative", {0, 1, 2, 8});
                    return {Op::Body, FieldOp::None, BitValueKind::None, &target, &build(target, depth + 1), 0};
                }
                if (caller.name == "ThrowIfGreaterThan" && ins.op == 0x6f && name == "CompareTo") {
                    const auto& target = find_method(int32_type, "CompareTo", {0x20, 1, 8, 8});
                    return {Op::Body, FieldOp::None, BitValueKind::None, &target, &build(target, depth + 1), 0};
                }
            }
            return {};
        }
        if ((token >> 24) == 43) {
            const auto spec = metadata::read_method_spec(core.pe, t, token, {1, 2});
            if ((spec.method_token >> 24) != 6) return {};
            const auto row = spec.method_token & bc_il::mask;
            if (!row || row > core.image.methods.size()) return {};
            const auto& m = core.image.methods.at(row - 1);
            const auto& owner = m.type;
            const auto& name = m.name;
            const auto sig = signature(core.image, m);
            Edge edge;
            edge.target = &m;

            if (owner == "System.Runtime.CompilerServices.Unsafe" &&
                m.flags == 0x96u && m.impl_flags == 0x100u && m.calling_convention == 0x10u) {
                if (name == "WriteUnaligned" && spec.arguments.size() == 1 &&
                    sig == Bytes{0x10, 1, 2, 1, 0x10, 5, 0x1e, 0}) {
                    const auto bk = bc_il::node_value_kind(spec.arguments[0], half_type, i128_type, u128_type);
                    if (bk != BitValueKind::None) {
                        edge.kind = Op::UnsafeWrite;
                        edge.access = bk;
                        return edge;
                    }
                }
                if (Shape rs(core, {m.signature_offset, m.signature_size});
                    name == "ReadUnaligned" && spec.arguments.size() == 1 && rs.take({0x10, 1, 1, 0x1e, 0})) {
                    bc_il::skip_in_modifier(rs, core);
                    if (rs.end({0x10, 5})) {
                        const auto bk = bc_il::node_value_kind(spec.arguments[0], half_type, i128_type, u128_type);
                        if (bk != BitValueKind::None) {
                            edge.kind = Op::UnsafeRead;
                            edge.access = bk;
                            return edge;
                        }
                    }
                }
                if (name == "BitCast" && spec.arguments.size() == 2 &&
                    sig == Bytes{0x10, 2, 1, 0x1e, 1, 0x1e, 0}) {
                    if (spec.arguments[0].kind == E::I4 && spec.arguments[1].kind == E::R4) {
                        edge.kind = Op::UnsafeBitCastI32ToF32;
                        return edge;
                    }
                    if (spec.arguments[0].kind == E::I8 && spec.arguments[1].kind == E::R8) {
                        edge.kind = Op::UnsafeBitCastI64ToF64;
                        return edge;
                    }
                }
                if (name == "Add" && spec.arguments.size() == 1 &&
                    spec.arguments[0].kind == E::Var && !spec.arguments[0].variable &&
                    (sig == Bytes{0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18} ||
                     sig == Bytes{0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19})) {
                    edge.kind = caller.type == "System.Span`1" ? Op::UnsafeAddChar : Op::UnsafeAddByte;
                    return edge;
                }
                return {};
            }
            if (owner == "System.Runtime.InteropServices.MemoryMarshal") {
                if (name == "GetArrayDataReference" && spec.arguments.size() == 1 &&
                    spec.arguments[0].kind == E::Var && !spec.arguments[0].variable &&
                    sig == Bytes{0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0}) {
                    edge.kind = Op::GetArrayDataRef;
                    return edge;
                }
                if (name == "GetReference" && spec.arguments.size() == 1 && spec.arguments[0].kind == E::U1) {
                    edge.kind = Op::Body;
                    edge.child = &build(m, depth + 1);
                    return edge;
                }
            }
            if (owner == "System.ArgumentOutOfRangeException" && spec.arguments.size() == 1 &&
                ((name == "ThrowIfNegative" && spec.arguments[0].kind == E::I4) ||
                 (name == "ThrowIfGreaterThan" && spec.arguments[0].kind == E::I4) ||
                 (name == "ThrowNegative" && spec.arguments[0].kind == E::MethodVar && !spec.arguments[0].variable) ||
                 (name == "ThrowGreater" && spec.arguments[0].kind == E::MethodVar && !spec.arguments[0].variable))) {
                edge.kind = Op::Body;
                edge.child = &build(m, depth + 1);
                return edge;
            }
            if (owner == "System.Runtime.CompilerServices.TypeHandle" && name == "TypeHandleOf" &&
                spec.arguments.size() == 1 && spec.arguments[0].kind == E::String) {
                edge.kind = Op::Body;
                edge.child = &build(m, depth + 1);
                return edge;
            }
            return {};
        }
        if ((token >> 24) == 10) {
            const auto& m = resolve_span_member(token);
            const auto& n = m.name;
            if (n == ".ctor" || n == "get_Length" || n == "get_Item" || n == "op_Implicit") {
                return {Op::Body, FieldOp::None, BitValueKind::None, &m, &build(m, depth + 1), 0};
            }
            return {};
        }
        if ((token >> 24) != 6) return {};
        const auto row = token & bc_il::mask;
        if (!row || row > core.image.methods.size()) return {};
        const auto& m = core.image.methods.at(row - 1);
        const auto& owner = m.type;
        const auto& name = m.name;
        const auto sig = signature(core.image, m);
        Edge edge;
        edge.target = &m;

        // Genuine VM services.
        if (owner == "System.String" && name == "FastAllocateString" &&
            m.flags == 0x93u && m.impl_flags == 0x1000u && !m.rva && m.parameter_count == 2) {
            edge.kind = Op::FastAllocateStringInternal;
            return edge;
        }
        if (owner == "System.SR" && name == "GetResourceString" && caller.type == "System.SR" &&
            m.flags == 0x93u && !m.impl_flags && sig == Bytes{0, 1, 0x0e, 0x0e}) {
            edge.kind = Op::ResourceString;
            return edge;
        }
        if (owner == "System.SR" && name == "Format" && caller.type == "System.ArgumentOutOfRangeException" &&
            m.flags == 0x93u && !m.impl_flags) {
            if (sig == Bytes{0, 3, 0x0e, 0x0e, 0x1c, 0x1c}) {
                edge.kind = Op::FormatTwo;
                return edge;
            }
            if (sig == Bytes{0, 4, 0x0e, 0x0e, 0x1c, 0x1c, 0x1c}) {
                edge.kind = Op::FormatThree;
                return edge;
            }
        }
        if (ins.op == 0x73 && name == ".ctor") {
            if (owner == "System.ArgumentNullException" && sig == Bytes{0x20, 1, 1, 0x0e}) {
                edge.kind = Op::NewArgNull;
                return edge;
            }
            if (owner == "System.ArgumentOutOfRangeException") {
                if (sig == Bytes{0x20, 1, 1, 0x0e}) { edge.kind = Op::NewArgOutOfRange1; return edge; }
                if (sig == Bytes{0x20, 2, 1, 0x0e, 0x0e}) { edge.kind = Op::NewArgOutOfRange2; return edge; }
                if (sig == Bytes{0x20, 3, 1, 0x0e, 0x1c, 0x0e}) { edge.kind = Op::NewArgOutOfRange3; return edge; }
            }
            if (owner == "System.ArgumentException" && sig == Bytes{0x20, 2, 1, 0x0e, 0x0e}) {
                edge.kind = Op::NewArg2;
                return edge;
            }
        }

        // Original CoreLib IL bodies.
        if (owner == "System.BitConverter" &&
            (name == "TryWriteBytes" || name == "ToInt16" || name == "ToInt32" || name == "ToInt64" ||
             name == "ToString" || name == "Int16BitsToHalf" || name == "Int32BitsToSingle" ||
             name == "Int64BitsToDouble")) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        if (owner == "System.Half" && name == ".ctor" && sig == Bytes{0x20, 1, 1, 7}) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        if (owner == "System.HexConverter" && name == "ToCharUpper" && sig == Bytes{0, 1, 3, 8}) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        if (owner == "System.String" &&
            ((name == "FastAllocateString" && m.flags == 0x93u && !m.impl_flags && sig == Bytes{0, 1, 0x0e, 0x18}) ||
             (name == "GetRawStringData" && m.flags == 0x83u && !m.impl_flags && sig == Bytes{0x20, 0, 0x10, 3}) ||
             (name == "get_Length" && m.flags == 0x886u && !m.impl_flags && sig == Bytes{0x20, 0, 8}))) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        if (owner == "System.ThrowHelper" &&
            ((name == "ThrowArgumentNullException" && m.parameter_count == 1) ||
             (name == "ThrowArgumentOutOfRangeException" && (m.parameter_count == 1 || m.parameter_count == 2)) ||
             (name == "ThrowArgumentException" && m.parameter_count == 2) ||
             name == "GetArgumentName" || name == "GetResourceString" ||
             name == "GetArgumentOutOfRangeException" || name == "GetArgumentException")) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        if (owner == "System.SR" && m.flags == 0x893u && !m.impl_flags && sig == Bytes{0, 0, 0x0e} &&
            (name == "get_ArgumentOutOfRange_IndexMustBeLess" ||
             name == "get_Arg_ByteArrayTooSmallForValue" ||
             name == "get_ArgumentOutOfRange_Generic_MustBeNonNegative" ||
             name == "get_ArgumentOutOfRange_Generic_MustBeLessOrEqual")) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        constexpr auto cs_ns = "System.Runtime.CompilerServices";
        Shape s(core, {m.signature_offset, m.signature_size});
        uint32_t type = 0;
        if (owner == "System.Type" && name == "GetTypeFromHandle" && m.flags == 0x96u && !m.impl_flags &&
            s.take({0, 1, 0x12}) && s.type_def(type) && bc_il::named(core, type, "Type") &&
            s.take({0x11}) && s.type_def(type) && bc_il::named(core, type, "RuntimeTypeHandle") && s.end()) {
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
            const auto& impl = virtual_override(m, "IsValueTypeImpl", 0xc4u);
            edge.kind = Op::Body;
            edge.target = &impl;
            edge.child = &build(impl, depth + 1);
            return edge;
        }
        if (ins.op == 0x6f && owner == "System.Type" && name == "get_TypeHandle" &&
            m.flags == 0x9c6u && !m.impl_flags) {
            const auto& impl = virtual_override(m, "get_TypeHandle", 0x8c6u);
            edge.kind = Op::Body;
            edge.target = &impl;
            edge.child = &build(impl, depth + 1);
            return edge;
        }
        if (owner == "System.RuntimeType" && name == "GetNativeTypeHandle" && m.flags == 0x83u && !m.impl_flags &&
            s.take({0x20, 0, 0x11}) && s.type_def(type) && bc_il::named(core, type, "TypeHandle", cs_ns) && s.end()) {
            edge.kind = Op::Body;
            edge.child = &build(m, depth + 1);
            return edge;
        }
        if (owner == "System.RuntimeTypeHandle" && !m.impl_flags) {
            if ((name == ".ctor" && m.flags == 0x1883u) ||
                (name == "ToIntPtr" && m.flags == 0x96u) ||
                (name == "get_Value" && m.flags == 0x886u && sig == Bytes{0x20, 0, 0x18})) {
                edge.kind = Op::Body;
                edge.child = &build(m, depth + 1);
                return edge;
            }
        }
        if (owner == "System.Runtime.CompilerServices.TypeHandle" && m.impl_flags == 0x100u) {
            if ((name == ".ctor" && m.flags == 0x1886u && sig == Bytes{0x20, 1, 1, 0x0f, 1}) ||
                (name == "get_IsTypeDesc" && m.flags == 0x886u && sig == Bytes{0x20, 0, 2}) ||
                (name == "AsMethodTable" && m.flags == 0x86u && s.take({0x20, 0, 0x0f, 0x11}) &&
                 s.type_def(type) && bc_il::named(core, type, "MethodTable", cs_ns) && s.end())) {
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
        // Unreachable guard/error helpers and unused GetResourceString arms stay Op::Dead.
        return {};
    }

    const Body& build(const Method& method, size_t depth) {
        if (depth > 14 || bodies.size() >= 64 || method.il_size > 4096 || method.max_stack > 16 ||
            method.local_count > 8 || method.parameter_count > 8)
            throw metadata::ParseError{7, method.il_offset, "BitConverter graph body limit"};
        for (const auto& existing : bodies) {
            if (existing.function.method != &method) continue;
            if (existing.complete) return existing;
            throw metadata::ParseError{5, method.il_offset, "recursive BitConverter edge"};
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
            throw metadata::ParseError{5, method.il_offset, "invalid BitConverter body"};
        cost += method.il_size;
        frames += size_t{method.max_stack + method.local_count + method.parameter_count + 1u} * 32;
        body.edges.resize(fn.code.size());
        for (size_t i = 0; i < fn.code.size(); ++i) {
            const auto& ins = fn.code[i];
            auto& edge = body.edges[i];
            if (ins.tail || ins.alignment || ins.read_only || ins.is_volatile || ins.implementation)
                throw metadata::ParseError{5, method.il_offset + ins.il, "invalid BitConverter prefix"};
            if (ins.constraint && (ins.op != 0x28 && ins.op != 0x6f))
                throw metadata::ParseError{5, method.il_offset + ins.il, "invalid BitConverter constraint"};
            if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) {
                edge = bind(method, ins, depth);
            } else if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d || ins.op == 0x7e) {
                edge.field = classify_field(method, ins);
            } else if (ins.op == 0x72) {
                literals.push_back(metadata::UserStringHeap(core.pe).read(
                    ins.operand, method.il_offset + ins.il + 1, 1024));
                edge.token = static_cast<uint32_t>(literals.size());
            } else if (ins.op == 0x8d || ins.op == 0x8f) {
                if (ins.operand != byte_type)
                    throw metadata::ParseError{5, method.il_offset + ins.il, "invalid BitConverter byte element operand"};
                edge.token = byte_type;
            } else if (ins.op == 0x8c) {
                const auto type = metadata::read_type_spec(core.pe, core.tables, ins.operand, {1, 1});
                if (type.type.kind != bc_il::E::MethodVar || type.type.variable)
                    throw metadata::ParseError{5, method.il_offset + ins.il, "invalid BitConverter box operand"};
                edge.token = int32_type;
            } else if (ins.op == 0xfe1c) {
                if (ins.operand != half_type)
                    throw metadata::ParseError{5, method.il_offset + ins.il, "invalid BitConverter sizeof operand"};
                edge.token = 2;
            } else if (ins.op == 0xfe15) {
                const auto type = metadata::read_type_spec(core.pe, core.tables, ins.operand, {1, 1});
                if (type.type.kind != bc_il::E::GenericInst || type.type.children.size() != 2 ||
                    type.type.children[0].kind != bc_il::E::ValueType ||
                    (!bc_il::named(core, type.type.children[0].type_token, "ReadOnlySpan`1") &&
                     !bc_il::named(core, type.type.children[0].type_token, "Span`1")))
                    throw metadata::ParseError{5, method.il_offset + ins.il, "invalid BitConverter initobj operand"};
                edge.token = 1;
            } else if (ins.op == 0xd0) {
                if ((ins.operand >> 24) == 2) {
                    edge.token = 0; // dead branch token (e.g. ValueType)
                } else {
                    const auto type = metadata::read_type_spec(core.pe, core.tables, ins.operand, {1, 1});
                    if (type.type.kind == bc_il::E::Var && !type.type.variable &&
                        method.type == "System.Span`1" && method.name == ".ctor") {
                        edge.token = byte_type_id;
                    } else if (type.type.kind == bc_il::E::MethodVar && !type.type.variable &&
                               method.type == "System.Runtime.CompilerServices.TypeHandle" &&
                               method.name == "TypeHandleOf") {
                        edge.token = string_type_id;
                    } else {
                        edge.token = 0;
                    }
                }
            }
        }
        body.complete = true;
        return body;
    }
};

LinkedBitConverter::LinkedBitConverter(const Module& core, const Method& method, const BitConverterRequest& request)
    : graph_(std::make_shared<Graph>(core, method, request)) {}

const BitConverterRequest& LinkedBitConverter::request() const { return graph_->request; }
const Function& LinkedBitConverter::root() const { return graph_->bodies.front().function; }
size_t LinkedBitConverter::bytes() const { return graph_->cost; }
size_t LinkedBitConverter::frame_bytes() const { return graph_->frames; }

LinkedGraph::LinkedGraph(const ManagedCalls* owner, const Image& source, uint32_t member,
                         const Function& caller, std::shared_ptr<const LinkedBitConverter> bc)
    : owner_(owner), source_(&source), member_(member), constructed_(false),
      bytes_(bc->bytes()), frame_bytes_(bc->frame_bytes()), bit_converter_(std::move(bc)) {
    auto& body = functions_.emplace_back();
    body.function = bit_converter_->root();
    body.scope.image = body.function.origin;
    body.scope.entry = body.function.method->token;
    (void)caller;
}

}  // namespace novaclr::vm::typed
