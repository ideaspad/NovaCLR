#include "vm/typed/linked_scalar.h"
#include "vm/typed/dispatch_capture.h"
#include "vm/typed/enum_bind.h"
#include "vm/typed/linked_composite.h"
#include "vm/typed/mixed_tuple.h"
#include "vm/typed/linked_time_comparer.h"
#include "vm/typed/linked_integer_closure.h"
#include "vm/typed/enum_bind.h"
#include "vm/typed/value_layout.h"
#include "vm/typed/linked_text_move.h"
#include "vm/typed/byte_sequence.h"
#include "vm/typed/linked_builder_append.h"
#include "vm/typed/linked_byte_move.h"
#include "vm/typed/linked_string_construction.h"
#include "vm/typed/linked_string_edit.h"
#include "vm/typed/char_span.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/linked_format.h"

#include "metadata/field_data.h"
#include "metadata/generic_constraints.h"
#include "metadata/type_spec.h"
#include "metadata/unsafe_accessor.h"
#include "metadata/user_string.h"
#include "vm/typed/checked_reference.h"
#include "vm/typed/custom_exception.h"
#include "vm/typed/frame_map.h"
#include "vm/typed/exception_extra.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/calendar_types.h"
#include "vm/typed/atomic_access.h"
#include "vm/typed/sync_primitive.h"
#include "vm/typed/indirect.h"
#include "vm/typed/generic_number.h"
#include "vm/typed/wide_members.h"
#include "vm/typed/io_reader.h"
#include "vm/typed/linked_method_spec.h"
#include "vm/typed/static_interface_target.h"
#include "vm/typed/strings.h"
#include "vm/typed/linked_span.h"
#include "vm/typed/linked_span_order.h"
#include "vm/typed/linked_string_casing.h"
#include "vm/typed/linked_stream_array.h"
#include "vm/typed/linked_span_transfer.h"
#include "vm/typed/linked_xml.h"

#include <algorithm>
#include <array>
#include <set>
#include <tuple>
#include <utility>

namespace novaclr::vm::typed {
namespace {

using metadata::MemberIdentity;
using metadata::ParseError;
using Bytes = std::vector<uint8_t>;

[[noreturn]] void unsupported(const char* reason) {
    throw ParseError{5, 0, reason};
}

namespace convertible {
bool request(std::string_view name, const LinkedSignature& slots);
bool box(const LinkedFunction& body, uint32_t token, LinkedEdge& edge);
}

// Only the migration surface is selected from platform images. Application
// dependencies can freely compose the verified scalar subset.
bool family(std::string_view type, std::string_view name, const LinkedSignature& sig) {
    if (type == "System.AppDomain" && name == "GetCurrentThreadId")
        return !sig.signature.instance && sig.parameters.empty() && sig.result == 8;
    if (type == "System.Convert" && convertible::request(name, sig)) return true;
    // Convert's integral result overloads may delegate to another overload or
    // branch to a private throwing helper. Keep all range checks in CoreLib.
    if (type == "System.Convert" && !sig.signature.instance && sig.parameters.size() == 1 &&
        sig.parameters.front() >= 3 && sig.parameters.front() <= 13 && sig.result >= 3 && sig.result <= 11 &&
        (sig.result != 3 || sig.parameters.front() <= 11)) {
        constexpr std::array<std::string_view, 9> conversions = {
            "ToChar", "ToSByte", "ToByte", "ToInt16", "ToUInt16",
            "ToInt32", "ToUInt32", "ToInt64", "ToUInt64"
        };
        return name == conversions[sig.result - 3];
    }
    if (linked_half_operator(type, name))
        return !sig.signature.instance && !sig.parameters.empty() &&
               sig.signature.parameters == std::vector<Type>(sig.parameters.size(), Type{Kind::HalfBits});
    if (const auto tag = linked_wrapped_result(type, name)) {
        const auto kind = type == "System.Half" ? Kind::HalfBits : Kind::NFloatBits;
        return !sig.signature.instance && sig.result == tag && sig.parameters == Bytes{0x11} &&
               sig.signature.parameters.size() == 1 && sig.signature.parameters.front() == Type{kind};
    }
    if (type == "System.Decimal" || sig.result == 0x11 ||
        (type == "System.Math" && name == "Sign" && sig.parameters.size() == 1 && sig.parameters[0] == 0x11))
        return linked_decimal_family(type, name, sig);
    constexpr std::array<std::string_view, 10> names = {
        "System.SByte", "System.Byte", "System.Int16", "System.UInt16", "System.Int32",
        "System.UInt32", "System.Int64", "System.UInt64", "System.Single", "System.Double"
    };
    const auto tag = sig.result;
    const auto native_integer = [&](uint8_t value) {
        return (value == 24 && type == "System.IntPtr") || (value == 25 && type == "System.UIntPtr");
    };
    // Select Int32 overloads separately. Native CLI tags stay distinct from
    // fixed-width tags even if their evaluation kinds coincide.
    const auto integer = [&](uint8_t value) {
        if (value == 24 || value == 25)
            return type == "System.Math" || native_integer(value);
        return value >= 4 && value <= 11 && value != 8 &&
               (type == "System.Math" || type == names[value - 4]);
    };
    // Char and UInt16 share an evaluation stack kind but require distinct CLI tags.
    if (type == "System.Char" && tag == 2) {
        const auto count = sig.parameters.size();
        if (!std::all_of(sig.parameters.begin(), sig.parameters.end(),
                         [](uint8_t p) { return p == 3; })) return false;
        if (name == "IsBetween") return count == 3;
        if (name == "IsSurrogatePair") return count == 2;
        return count == 1 && (name == "IsAscii" || name == "IsAsciiDigit" ||
               name == "IsAsciiHexDigit" || name == "IsAsciiHexDigitLower" || name == "IsAsciiHexDigitUpper" ||
               name == "IsAsciiLetter" || name == "IsAsciiLetterLower" ||
               name == "IsAsciiLetterUpper" || name == "IsAsciiLetterOrDigit" ||
               name == "IsDigit" || name == "IsUpper" || name == "IsLower" ||
               name == "IsLetter" || name == "IsLetterOrDigit" || name == "IsNumber" ||
               name == "IsPunctuation" || name == "IsSeparator" || name == "IsSymbol" ||
               name == "IsControl" || name == "IsWhiteSpace" || name == "IsHighSurrogate" ||
               name == "IsLowSurrogate" || name == "IsSurrogate");
    }
    if (sig.parameters.size() == 1) {
        const auto from = sig.parameters.front();
        if (name == "PopCount" || name == "LeadingZeroCount" || name == "Log2" || name == "TrailingZeroCount") {
            // Keep direct BitOperations(UInt32) and Int32 IR bindings. Wide
            // overloads and wrappers can call the UInt32 body inside CoreLib.
            if (type == "System.Numerics.BitOperations") {
                const bool signed_trailing = name == "TrailingZeroCount" && (from == 8 || from == 10 || from == 24);
                return tag == 8 && (from == 11 || from == 25 || signed_trailing);
            }
            return type != "System.Math" && tag == from && integer(from);
        }
        if (tag == 2 && type == "System.Numerics.BitOperations" && name == "IsPow2")
            return (from >= 8 && from <= 11) || from == 24 || from == 25;
        if (tag == 2 && native_integer(from))
            return name == "IsPow2" || name == "IsEvenInteger" || name == "IsOddInteger" ||
                   (from == 24 && (name == "IsNegative" || name == "IsPositive"));
        if (name == "ILogB" && (from == 12 || from == 13))
            return tag == 8 && (type == names[from - 4] || type == (from == 12 ? "System.MathF" : "System.Math"));
        if (name == "Sign" && (from == 12 || from == 13))
            return tag == 8 && (type == names[from - 4] || type == "System.Math" ||
                                (from == 12 && type == "System.MathF"));
        if (name == "Sign")
            return tag == 8 && integer(from) && (type != "System.Math" || !(from & 1));
        if (tag == 2 && from >= 4 && from <= 11 && type == names[from - 4]) {
            return name == "IsPow2" || name == "IsEvenInteger" || name == "IsOddInteger" ||
                   (!(from & 1) && (name == "IsNegative" || name == "IsPositive"));
        }
        if (tag == 2 && ((type == "System.Single" && from == 12) ||
                         (type == "System.Double" && from == 13))) {
            return name == "IsNaN" || name == "IsNegative" || name == "IsPositive" ||
                   name == "IsFinite" || name == "IsInfinity" || name == "IsNegativeInfinity" ||
                   name == "IsPositiveInfinity" || name == "IsNormal" || name == "IsSubnormal" ||
                   name == "IsRealNumber" || name == "IsPow2" || linked_integrality_parameter(type, name) == from;
        }
        if (from == tag && (tag == 12 || tag == 13)) {
            const bool number = type == names[tag - 4];
            if (name == "DegreesToRadians" || name == "RadiansToDegrees") return number;
            if (name == "BitIncrement" || name == "BitDecrement" || name == "Round" || name == "Truncate")
                return number || type == (tag == 12 ? "System.MathF" : "System.Math");
        }
        if (type == "System.BitConverter") {
            return (name == "SingleToInt32Bits" && from == 12 && tag == 8) ||
                   (name == "SingleToUInt32Bits" && from == 12 && tag == 9) ||
                   (name == "UInt32BitsToSingle" && from == 9 && tag == 12) ||
                   (name == "DoubleToInt64Bits" && from == 13 && tag == 10) ||
                   (name == "DoubleToUInt64Bits" && from == 13 && tag == 11) ||
                   (name == "UInt64BitsToDouble" && from == 11 && tag == 13);
        }
    }
    if (name == "IEEERemainder" || name == "Ieee754Remainder") {
        if ((tag != 12 && tag != 13) || sig.parameters != Bytes{tag, tag}) return false;
        if (name == "Ieee754Remainder") return type == names[tag - 4];
        return type == (tag == 12 ? "System.MathF" : "System.Math");
    }
    if (name == "ScaleB" && !sig.signature.instance && (tag == 12 || tag == 13) &&
        sig.parameters == Bytes{tag, 8}) {
        return type == names[tag - 4] || type == (tag == 12 ? "System.MathF" : "System.Math");
    }
    if (name == "Round" && (tag == 12 || tag == 13) &&
        (sig.parameters == Bytes{tag, 8} || sig.parameters == Bytes{tag, 0x11} ||
         sig.parameters == Bytes{tag, 8, 0x11}))
        return type == names[tag - 4] || type == (tag == 12 ? "System.MathF" : "System.Math");
    if (name == "RotateLeft" || name == "RotateRight") {
        // Rotation counts are Int32 for every width, including UIntPtr.
        if (sig.parameters != Bytes{tag, 8}) return false;
        if (type == "System.Numerics.BitOperations") return tag == 9 || tag == 11 || tag == 0x19;
        if (type == "System.Int32") return tag == 8;
        return type != "System.Math" && integer(tag);
    }
    if (name == "BigMul") {
        // The integer wrappers and their Math callees share signatures, not owners.
        if (tag == 10 && sig.parameters == Bytes{8, 8}) return type == "System.Int32" || type == "System.Math";
        if (tag == 11 && sig.parameters == Bytes{9, 9}) return type == "System.UInt32" || type == "System.Math";
        return type == "System.Math" && tag == 11 && sig.parameters == Bytes{11, 11, 0x10};
    }

    if (name == "ClampNative" || name == "MinNative" || name == "MaxNative" ||
        name == "MinNumber" || name == "MaxNumber") {
        return ((tag == 12 && type == "System.Single") || (tag == 13 && type == "System.Double")) &&
               sig.parameters == Bytes(name == "ClampNative" ? 3 : 2, tag);
    }
    if (name == "MinMagnitude" || name == "MaxMagnitude" ||
        name == "MinMagnitudeNumber" || name == "MaxMagnitudeNumber") {
        if (sig.parameters != Bytes{tag, tag}) return false;
        if ((tag == 24 && native_integer(tag)) ||
            ((tag == 4 || tag == 6 || tag == 8 || tag == 10) && type == names[tag - 4]))
            return name == "MinMagnitude" || name == "MaxMagnitude";
        if ((tag == 12 && type == "System.Single") || (tag == 13 && type == "System.Double")) return true;
        // Only the non-Number overloads have corresponding Math and MathF roots.
        return (name == "MinMagnitude" || name == "MaxMagnitude") &&
               ((tag == 12 && type == "System.MathF") || (tag == 13 && type == "System.Math"));
    }
    const bool extrema = name == "Min" || name == "Max";
    const size_t count = name == "Abs" ? 1 : name == "Clamp" ? 3 : (name == "CopySign" || extrema) ? 2 : 0;
    if (!count || sig.parameters.size() != count ||
        !std::all_of(sig.parameters.begin(), sig.parameters.end(),
            [tag](uint8_t param) { return param == tag; })) return false;
    if (extrema) {
        if (integer(tag)) return true;
        if (tag == 12) return type == "System.Math" || type == "System.MathF" || type == "System.Single";
        return tag == 13 && (type == "System.Math" || type == "System.Double");
    }
    const bool sign = tag == 4 || tag == 6 || tag == 8 || tag == 10 || tag == 12 ||
                      tag == 13 || tag == 24;
    if (count != 3 && !sign) return false;
    if (type == "System.Math") return tag >= 4 && (count != 2 || tag == 13);
    if (type == "System.MathF") return tag == 12 && count != 3;
    if (tag == 24 || tag == 25) return type == (tag == 24 ? "System.IntPtr" : "System.UIntPtr");
    return tag >= 4 && tag <= 13 && names[tag - 4] == type;
}

Bytes blob(const Module& module, size_t table, uint32_t row, size_t column) {
    const auto& tables = module.tables;
    if (!row || row > tables.count(table)) throw ParseError{3, 0, "invalid external signature row"};
    const auto range = tables.blob(tables.get(table, row, column));
    metadata::ByteReader(module.image.bytes).require(range.offset, range.size, "invalid external signature");
    const auto* data = module.image.bytes.data() + range.offset;
    return {data, data + range.size};
}

Bytes signature(const Image& image, const Method& method) {
    metadata::ByteReader(image.bytes).require(method.signature_offset, method.signature_size,
                                              "invalid method signature range");
    const auto* data = image.bytes.data() + method.signature_offset;
    return {data, data + method.signature_size};
}

const Method& definition(const Image& image, uint32_t token) {
    const auto row = token & 0xffffffu;
    if ((token >> 24) != 6 || !row || row > image.methods.size())
        throw ParseError{3, 0, "invalid external MethodDef"};
    return image.methods[row - 1];
}

// CoreLib value types use metadata tokens scoped to their own image. The
// backing VM value remains immutable. Field operations create a new value
// on a write, using the declared storage shape rather than a native offset.
bool wide_owner(std::string_view owner) {
    return owner == "System.Int128" || owner == "System.UInt128";
}

// Re-read the concrete signature in the defining image. A VALUETYPE tag
// alone cannot distinguish the two 128-bit receivers or their field tokens.
bool wide_order_signature(const Module& module, const Method& method, LinkedSignature& result) {
    if (!wide_owner(method.type) || !linked_static_body(method) || method.local_count ||
        method.local_signature || method.has_sections || !linked_core_module(module)) return false;
    const auto owner = module.owners.at(method.token);
    const auto kind = method.type == "System.Int128" ? Kind::Int128Bits : Kind::UInt128Bits;
    const auto prefix = method.name.rfind('.');
    const bool explicit_slot = prefix != std::string::npos;
    const auto name = std::string_view(method.name).substr(explicit_slot ? prefix + 1 : 0);
    const auto* member = generic_number::integer_projection(name, kind);
    if (!member) return false;
    if (explicit_slot) {
        const auto face = member->owner.substr(0, member->owner.find('`'));
        const auto expected = "System.Numerics." + std::string(face) + "<" + method.type + ">";
        if (std::string_view(method.name).substr(0, prefix) != expected) return false;
    }
    const auto flags = (explicit_slot ? 0x91u : 0x96u) | (name.substr(0, 3) == "op_" ? 0x800u : 0u);
    if (method.flags != flags) return false;
    LinkedWideLayout layout;
    layout.layout(module, owner);
    if (layout.kind != kind) return false;
    const auto count = static_cast<uint8_t>(member->signature.size() - 1);
    const bool predicate = member->signature.front() == 'b' || metadata::numeric_comparison(member->owner);
    Shape signature(module, {method.signature_offset, method.signature_size});
    if (method.parameter_count != count || !signature.take({0, count})) return false;
    if (predicate && !signature.take({2})) return false;
    for (unsigned i = predicate ? 1 : 0; i <= count; ++i) {
        uint32_t token = 0;
        if (!signature.take({0x11}) || !signature.type_def(token) || token != owner) return false;
    }
    if (!signature.end()) return false;
    result = {{{predicate ? Kind::I32 : kind}, std::vector<Type>(count, Type{kind}), false},
              static_cast<uint8_t>(predicate ? 2 : 0x11), Bytes(count, 0x11)};
    return true;
}

bool decimal_definition(const Module& module, uint32_t token) {
    const auto rid = token & 0xffffffu;
    const auto& tables = module.tables;
    if (token >> 24 != 2 || !rid || rid > tables.count(2) ||
        tables.string(tables.get(2, rid, 1)) != "Decimal" ||
        tables.string(tables.get(2, rid, 2)) != "System" ||
        !linked_core_module(module)) return false;
    // Public, sequential, sealed, BeforeFieldInit. Reject a different base,
    // layout or set of instance fields even in an image with the right name.
    if ((tables.get(2, rid, 0) & 0x10013fu) != 0x100109u) return false;
    const auto base = tables.get(2, rid, 3);
    if ((base & 3u) || !(base >> 2) || (base >> 2) > tables.count(2) ||
        tables.string(tables.get(2, base >> 2, 1)) != "ValueType" ||
        tables.string(tables.get(2, base >> 2, 2)) != "System") return false;
    constexpr std::array<std::string_view, 3> names = {"_flags", "_hi32", "_lo64"};
    constexpr std::array<uint8_t, 3> tags = {8, 9, 11};
    const auto end = rid == tables.count(2) ? tables.count(4) + 1 : tables.get(2, rid + 1, 4);
    size_t index = 0;
    for (auto field = tables.get(2, rid, 4); field < end; ++field) {
        const auto attrs = tables.get(4, field, 0);
        if (attrs & 0x10u) continue;
        if (index == names.size() || attrs != 0x21u ||
            tables.string(tables.get(4, field, 1)) != names[index] ||
            blob(module, 4, field, 2) != Bytes{6, tags[index]}) return false;
        ++index;
    }
    return index == names.size();
}

bool decimal_owner(const LinkedFunction& body) {
    if (!body.module || !body.function.method || body.function.origin != &body.module->image ||
        body.scope.image != &body.module->image) return false;
    const auto& module = *body.module;
    const auto& fn = body.function;
    const auto owner = module.owners.find(fn.method->token);
    return fn.method->type == "System.Decimal" && owner != module.owners.end() && owner->second == fn.owner &&
        decimal_definition(module, fn.owner);
}

// Only the declaring CoreLib type can read its closed, immutable value
// fields. FieldRVA, literals, reference slots and writable statics never
// acquire storage through this path. Validate the compressed owner token.
bool decimal_static_field(const Module& module, uint32_t owner, uint32_t token) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    const auto field = module.owners.find(token);
    if (token >> 24 != 4 || !row || row > t.count(4) || field == module.owners.end() ||
        field->second != owner || (t.get(4, row, 0) != 0x36 && t.get(4, row, 0) != 0x31)) return false;
    Shape sig(module, t.blob(t.get(4, row, 2)));
    uint32_t type = 0;
    return sig.take({6, 0x11}) && sig.type_def(type) && type == owner && sig.end();
}

bool decimal_static_access(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& module = *body.module;
    const auto& fn = body.function;
    if (!decimal_owner(body) || !decimal_static_field(module, fn.owner, ins.operand)) return false;
    const auto& cls = module.classes.at(fn.owner);
    if (cls.generic || cls.enclosing || !cls.initializer || body.receiver != Type{} ||
        (ins.op == 0x80) != (fn.method->token == cls.initializer)) return false;
    edge.field = LinkedField::DecimalStatic;
    if (ins.op == 0x80) {
        edge.kind = LinkedKind::StoreField;
        edge.signature.parameters = {{Kind::Decimal}};
    } else {
        edge.kind = LinkedKind::LoadField;
        edge.signature.result = {Kind::Decimal};
    }
    return true;
}

// CoreLib refers to its own Decimal by TypeDef. Accept only value slots owned
// by that checked definition, never addresses or a same-named external type.
bool decimal_locals(const LinkedFunction& body, std::vector<Type>& locals) {
    if (!decimal_owner(body)) return false;
    const auto& module = *body.module;
    const auto& method = *body.function.method;
    const auto& tables = module.tables;
    const auto rid = method.local_signature & 0xffffffu;
    if ((method.local_signature >> 24) != 17 || !rid || rid > tables.count(17)) return false;
    const auto range = tables.blob(tables.get(17, rid, 0));
    const auto nodes = metadata::decode_local_signature_tree(
        module.image.bytes.data() + range.offset, range.size, range.offset,
        {tables.count(2), tables.count(1), 0, 0});
    if (nodes.size() != method.local_count) return false;
    for (const auto& node : nodes) {
        if (node.kind != metadata::ElementType::ValueType || node.type_token != body.function.owner)
            return false;
    }
    locals.assign(nodes.size(), Type{Kind::Decimal});
    return true;
}

// A closed argument is bound in the caller's own image. The compressed
// TypeDefOrRef cannot be replaced with a matching name or a bare 0x11 tag.
bool decimal_argument(const Module& module, const Bytes& args) {
    if (args.size() < 4 || args[0] != 0x0a || args[1] != 1 || args[2] != 0x11) return false;
    size_t pos = 3;
    const auto coded = metadata::accessor::compressed(metadata::ByteReader(args), pos);
    if (pos != args.size() || (coded & 3u) || (coded >> 2) > 0xffffffu) return false;
    const auto token = 0x02000000u | (coded >> 2);
    const auto found = module.classes.find(token);
    return found != module.classes.end() && !found->second.generic && !found->second.enclosing &&
           decimal_definition(module, token);
}

// Char comparison receives a readonly managed pointer. The CLI Char tag
// matters even when the verifier projects the parameter to the I4 stack.
bool char_comparison(std::string_view name, const Bytes& sig) {
    return (name == "Equals" && sig == Bytes{0x20, 1, 2, 3}) ||
           (name == "CompareTo" && sig == Bytes{0x20, 1, 8, 3});
}

bool char_owner(const Module& module, const Method& method) {
    const auto& type = module.classes.at(module.owners.at(method.token));
    if (type.generic || type.enclosing || type.attributes != 0x102109u || type.base >> 24 != 2) return false;
    const auto& t = module.tables;
    const auto base = type.base & 0xffffffu;
    if (!base || base > t.count(2) || t.string(t.get(2, base, 1)) != "ValueType" ||
        t.string(t.get(2, base, 2)) != "System") return false;
    return true;
}

bool invariant_char_shape(std::string_view name, const Bytes& sig) {
    return (name == "ToLowerInvariant" || name == "ToUpperInvariant") && sig == Bytes{0, 1, 3, 3};
}

bool indexed_char_unit(std::string_view name) {
    return name == "IsDigit" || name == "IsLetterOrDigit" || name == "IsNumber" ||
           name == "IsPunctuation" || name == "IsSeparator" || name == "IsSymbol";
}

bool indexed_char_mask(std::string_view name) {
    return name == "IsLetter" || name == "IsUpper" || name == "IsLower";
}

bool indexed_char_shape(std::string_view name, const Bytes& sig) {
    return (indexed_char_unit(name) || indexed_char_mask(name) ||
            name == "IsWhiteSpace" || name == "IsControl" || name == "IsSurrogate" ||
            name == "IsHighSurrogate" || name == "IsLowSurrogate" || name == "IsSurrogatePair") &&
           sig == Bytes{0, 2, 2, 0x0e, 8};
}

bool utf32_signature(const Module&, const Method&, LinkedSignature&);

bool indexed_char_signature(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.name == "ConvertToUtf32") return utf32_signature(module, method, result);
    if (method.type == "System.Char" && method.parameter_count == 1 &&
        invariant_char_shape(method.name, signature(module.image, method))) {
        if (method.flags != 0x96u || method.impl_flags || !method.il_size || method.has_sections ||
            method.local_count || method.local_signature || method.calling_convention ||
            !linked_core_module(module) || !char_owner(module, method)) return false;
        result = {{{Kind::I32}, {{Kind::I32}}, false}, 3, {3}};
        return true;
    }
    if (method.type != "System.Char" || method.flags != 0x96u || method.impl_flags ||
        !method.il_size || method.has_sections || method.calling_convention || method.parameter_count != 2 ||
        !linked_core_module(module) || !char_owner(module, method) ||
        !indexed_char_shape(method.name, signature(module.image, method))) return false;
    if (indexed_char_mask(method.name)) return linked_span_signature(module, method, result);
    if (indexed_char_unit(method.name)) {
        if (method.local_count != 1 || method.local_signature >> 24 != 0x11 ||
            blob(module, 17, method.local_signature & 0xffffffu, 0) != Bytes{7, 1, 3}) return false;
    } else if (method.local_count) return false;
    result = {{{Kind::I32}, {{Kind::String}, {Kind::I32}}, false}, 2, {0x0e, 8}};
    return true;
}

bool char_signature(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.type != "System.Char" || method.flags != 0x1e6u || method.impl_flags ||
        !method.il_size || method.local_count || method.has_sections ||
        method.calling_convention != 0x20 || method.parameter_count != 1 || !linked_core_module(module))
        return false;
    const auto sig = signature(module.image, method);
    if (!char_comparison(method.name, sig)) return false;
    if (!char_owner(module, method)) return false;
    result = {{{Kind::I32}, {{Kind::I32}}, true}, sig[2], {3}};
    return true;
}

#include "vm/typed/linked_stream_copy.inc"
#include "vm/typed/linked_stream_span.inc"
#include "vm/typed/linked_stream_async.inc"
#include "vm/typed/linked_stream_tasks.inc"
#include "vm/typed/linked_stream_task_slots.inc"
#include "vm/typed/linked_stream_memory.inc"

uint8_t stream_result(std::string_view name) {
    if (name == "TryGetBuffer") return 2;
    if (name == "ReadAsync") return 0x15;
    if (name == "WriteAsync" || name == "CopyToAsync" || name == "FlushAsync") return 0x12;
    if (name == "Flush") return 1;
    if (name == "GetBuffer" || name == "ToArray") return 0x1d;
    if (name == "ReadExactly") return 1;
    if (name == "ReadAtLeast") return 8;
    if (name == "set_Position" || name == "set_Capacity" || name == "SetLength" ||
        name == "Write" || name == "WriteByte" || name == "WriteTo" || name == "CopyTo") return 1;
    if (name == "get_CanRead" || name == "get_CanSeek" || name == "get_CanWrite") return 2;
    if (name == "get_Length" || name == "get_Position" || name == "Seek") return 10;
    if (name == "get_Capacity" || name == "ReadByte" || name == "Read") return 8;
    return 0;
}

// No native offsets are involved. Only instance state with a matching
// CoreLib owner, flags and CLI storage type may enter the field projection.
bool stream_signature(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.type == "System.IO.Stream+SyncStream")
        return sync_stream_signature(module, method, result);
    if (method.type != "System.IO.MemoryStream" && method.type != "System.IO.Stream")
        return null_stream_signature(module, method, result);
    if (method.name == "FlushAsync") return stream_async::flush_root(module, method, result);
    if (method.name == "CopyToAsync") return stream_async::copy_root(module, method, result);
    if (method.name == "ReadAsync" || method.name == "WriteAsync")
        return stream_async::root(module, method, result);
    if (method.type == "System.IO.Stream")
        return stream_read_signature(module, method, result) ||
            (method.name != "ValidateCopyToArguments" && stream_base_signature(module, method, result));
    if ((method.name == "Read" || method.name == "Write") && method.parameter_count == 1)
        return stream_span_signature(module, method, result);
    const bool read_byte = method.name == "ReadByte";
    const bool read_array = method.name == "Read";
    const bool length = method.name == "SetLength";
    const bool setter = method.name == "set_Position" || length;
    const bool seek = method.name == "Seek";
    const bool core = method.name == "SeekCore";
    const bool copy = method.name == "CopyTo";
    const bool expose = method.name == "GetBuffer";
    const bool segment = method.name == "TryGetBuffer";
    const bool snapshot = method.name == "ToArray";
    const bool transfer = method.name == "WriteTo" || copy;
    const bool advance = method.name == "InternalEmulateRead";
    const bool write_byte = method.name == "WriteByte";
    const bool write_array = method.name == "Write";
    const bool writing = write_byte || write_array;
    const bool allocate = method.name == "EnsureCapacity";
    const bool resize = method.name == "set_Capacity";
    const bool helper = method.name == "EnsureNotClosed" || method.name == "EnsureWriteable";
    const auto parameters = read_array || write_array ? 3u : seek || core || copy ? 2u :
        setter || write_byte || allocate || resize || transfer || advance || segment ? 1u : 0u;
    const auto locals = writing || snapshot ? 3u : read_array || seek || copy ? 2u :
        read_byte || core || allocate || resize || length || advance ? 1u : 0u;
    if (method.type != "System.IO.MemoryStream" || method.impl_flags || method.calling_convention != 0x20 ||
        method.parameter_count != parameters || method.local_count != locals ||
        method.has_sections || !method.il_size || !linked_core_module(module)) return false;
    const uint8_t tag = helper || resize ? 1 : allocate ? 2 : core ? 10 : advance ? 8 : stream_result(method.name);
    const auto flags = advance ? 0x0083u : copy ? 0x00c6u : (transfer || expose || snapshot || segment) ? 0x01c6u :
        helper || core || allocate ? 0x0081u :
        read_byte || read_array || writing || seek || length || method.name == "Flush" ? 0x00c6u :
        method.name == "get_Capacity" || resize ? 0x09c6u : 0x08c6u;
    if (!tag || method.flags != flags) return false;
    if (snapshot) {
        const auto local = method.local_signature & 0xffffffu;
        const auto& t = module.tables;
        if (method.local_signature >> 24 != 17 || !local || local > t.count(17)) return false;
        Shape sig(module, t.blob(t.get(17, local, 0)));
        uint32_t span = 0;
        if (!sig.take({7, 3, 8, 0x1d, 5}) || !stream_byte_view(sig, false, span)) return false;
    } else if (locals && (method.local_signature >> 24 != 0x11 ||
        blob(module, 17, method.local_signature & 0xffffffu, 0) !=
            (writing ? Bytes{7, 3, 8, 2, 8} : resize ? Bytes{7, 1, 0x1d, 5} :
             seek ? Bytes{7, 2, 10, 8} : read_array || copy ? Bytes{7, 2, 8, 8} : Bytes{7, 1, 8}))) return false;
    if (segment) {
        uint32_t element = 0;
        if (!stream_segment_parameter(module, method, element)) return false;
    } else if (expose || snapshot) {
        if ((expose && method.local_signature) || signature(module.image, method) != Bytes{0x20, 0, 0x1d, 5})
            return false;
    } else if (transfer) {
        using E = metadata::ElementType;
        const auto sig = metadata::read_method_signature(module.pe, module.tables, method.token);
        const auto& slots = sig.signature.children;
        if (sig.generic_arity || slots.size() != parameters + 1 || slots[0].kind != E::Void ||
            (copy && slots[2].kind != E::I4) || slots[1].kind != E::Class || !slots[1].children.empty() ||
            slots[1].type_token != module.classes.at(module.owners.at(method.token)).base) return false;
    } else if (seek) {
        using E = metadata::ElementType;
        const auto sig = metadata::read_method_signature(module.pe, module.tables, method.token);
        const auto& slots = sig.signature.children;
        if (sig.generic_arity || slots.size() != 3 || slots[0].kind != E::I8 || slots[1].kind != E::I8 ||
            slots[2].kind != E::ValueType || !slots[2].children.empty() ||
            linked_enum_tag(module, slots[2].type_token) != 8) return false;
        const auto& t = module.tables;
        const auto row = slots[2].type_token & 0xffffffu;
        if (t.string(t.get(2, row, 1)) != "SeekOrigin" || t.string(t.get(2, row, 2)) != "System.IO")
            return false;
    } else {
        const auto raw = read_array || write_array ? Bytes{0x20, 3, tag, 0x1d, 5, 8, 8} :
            write_byte ? Bytes{0x20, 1, 1, 5} : allocate || resize || advance ? Bytes{0x20, 1, tag, 8} :
            setter ? Bytes{0x20, 1, 1, 10} : core ? Bytes{0x20, 2, 10, 10, 8} : Bytes{0x20, 0, tag};
        if (signature(module.image, method) != raw) return false;
    }
    const auto owner = module.owners.at(method.token);
    const auto& type = module.classes.at(owner);
    const auto& t = module.tables;
    const auto base = type.base & 0xffffffu;
    if (type.generic || type.enclosing || type.attributes != 0x100001u || type.base >> 24 != 2 ||
        !base || base > t.count(2) || t.string(t.get(2, base, 1)) != "Stream" ||
        t.string(t.get(2, base, 2)) != "System.IO") return false;
    const auto kind = expose || snapshot ? Kind::ByteArray : tag == 1 ? Kind::Void : tag == 10 ? Kind::I64 : Kind::I32;
    result = {{{kind}, {}, true}, tag, {}};
    if (segment) {
        result.signature.parameters = {{Kind::ByteSegmentAddress}};
        result.parameters = {0x10};
        result.out_parameters = 1;
    } else if (transfer) {
        result.signature.parameters = {io_record::stream_type};
        result.parameters = {0x12};
        if (copy) {
            result.signature.parameters.push_back({Kind::I32});
            result.parameters.push_back(8);
        }
    } else if (seek || core) {
        result.signature.parameters = {{Kind::I64}, {Kind::I32}};
        result.parameters = {10, static_cast<uint8_t>(seek ? 0x11 : 8)};
    } else if (write_byte || allocate || resize || advance) {
        result.signature.parameters = {{Kind::I32}};
        result.parameters.push_back(write_byte ? 5 : 8);
    } else if (read_array || write_array) {
        result.signature.parameters = {{Kind::ByteArray}, {Kind::I32}, {Kind::I32}};
        result.parameters = {0x1d, 8, 8};
    } else if (setter) {
        result.signature.parameters.push_back({Kind::I64});
        result.parameters.push_back(10);
    }
    return true;
}

bool stream_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& module = *body.module;
    const auto& method = *body.function.method;
    if ((ins.op != 0x7b && ins.op != 0x7d) || !valid_linked_internal(body) || ins.il > method.il_size ||
        method.il_size - ins.il < 5 ||
        metadata::ByteReader(module.image.bytes).read32(method.il_offset + ins.il + 1) != ins.operand)
        return false;
    const auto& t = module.tables;
    const auto rid = ins.operand & 0xffffffu;
    const auto field = t.string(t.get(4, rid, 1));
    const auto& name = method.name;
    if (body.sync_stream_receiver() || body.sync_initializer()) return sync_stream_field(body, ins, edge);
    const bool reading = name == "ReadByte" || name == "Read" || name == "InternalEmulateRead";
    const bool writing = body.changes_length();
    const bool resize = body.capacity_setter();
    const bool segment = body.stream_segment();
    if (field == "_isOpen" && (name == "get_CanRead" || name == "get_CanSeek" || name == "EnsureNotClosed"))
        edge.field = LinkedField::StreamOpen;
    else if (field == "_writable" && name == "get_CanWrite") edge.field = LinkedField::StreamWritable;
    else if (field == "_origin" && (body.length_setter() || body.stream_transfer() || body.stream_snapshot() ||
                                    segment || name == "Seek" || name == "SeekCore" ||
                                    name == "get_Position" || name == "set_Position" ||
                                    name == "get_Length" || name == "get_Capacity"))
        edge.field = LinkedField::StreamOrigin;
    else if (field == "_position" && (name == "Seek" || name == "SeekCore" ||
                                      name == "get_Position" || name == "CopyTo" || body.async_copy_override() ||
                                      reading || writing ||
                                      (name == "set_Position" && ins.op == 0x7d)))
        edge.field = LinkedField::StreamPosition;
    else if (field == "_length" && (name == "get_Length" || name == "Seek" || reading ||
                                    writing || resize || body.stream_transfer() || body.stream_snapshot() || segment))
        edge.field = LinkedField::StreamLength;
    else if (field == "_buffer" && (reading || writing || resize || body.stream_transfer() ||
                                    body.exposes_buffer() || body.stream_snapshot() || segment))
        edge.field = LinkedField::StreamBuffer;
    else if (field == "_capacity" && (name == "get_Capacity" || name == "EnsureCapacity" ||
                                      body.stream_writer() || resize))
        edge.field = LinkedField::StreamCapacity;
    else if (field == "_exposable" && (body.exposes_buffer() || segment) && ins.op == 0x7b)
        edge.field = LinkedField::StreamExposable;
    else if (field == "_expandable" && resize) edge.field = LinkedField::StreamExpandable;
    else return false;
    const uint8_t tag = edge.field == LinkedField::StreamOpen || edge.field == LinkedField::StreamWritable ||
        edge.field == LinkedField::StreamExpandable || edge.field == LinkedField::StreamExposable ? 2 : 8;
    const auto flags = edge.field == LinkedField::StreamOrigin || edge.field == LinkedField::StreamExposable
        ? 0x21u : 1u;
    const bool array = edge.field == LinkedField::StreamBuffer;
    if (t.get(4, rid, 0) != flags ||
        blob(module, 4, rid, 2) != (array ? Bytes{6, 0x1d, 5} : Bytes{6, tag})) return false;
    const auto row = body.function.owner & 0xffffffu;
    const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    if (ins.operand >> 24 != 4 || rid < t.get(2, row, 4) || rid >= end) return false;
    for (auto i = t.get(2, row, 4); i < end; ++i) {
        if (i != rid && t.string(t.get(4, i, 1)) == field) return false;
    }
    if (ins.op == 0x7d) {
        if (!(edge.field == LinkedField::StreamPosition &&
              (reading || writing || name == "set_Position" || name == "SeekCore")) &&
            !(writing && edge.field == LinkedField::StreamLength) &&
            !(resize && (array || edge.field == LinkedField::StreamCapacity))) return false;
        edge.kind = LinkedKind::StoreField;
        edge.signature = {{}, {body.receiver, {array ? Kind::ByteArray : Kind::I32}}, false};
    } else {
        edge.kind = LinkedKind::LoadField;
        edge.signature = {{array ? Kind::ByteArray : Kind::I32}, {body.receiver}, false};
    }
    return true;
}

bool string_order_shape(std::string_view name, const Bytes& sig) {
    return (name == "CompareOrdinal" && sig == Bytes{0, 2, 8, 0x0e, 0x0e}) ||
           ((name == "Equals" || name == "op_Equality" || name == "op_Inequality") &&
            sig == Bytes{0, 2, 2, 0x0e, 0x0e}) ||
           ((name == "Equals" || name == "Contains") && sig == Bytes{0x20, 1, 2, 0x0e}) ||
           (name == "Contains" && sig == Bytes{0x20, 1, 2, 3}) ||
           ((name == "IndexOf" || name == "LastIndexOf") &&
            (sig == Bytes{0x20, 1, 8, 3} || sig == Bytes{0x20, 2, 8, 3, 8} ||
             sig == Bytes{0x20, 3, 8, 3, 8, 8}));
}

bool string_trim_shape(std::string_view name, const Bytes& signature) {
    return (name == "Trim" || name == "TrimStart" || name == "TrimEnd") &&
           (signature == Bytes{0x20, 0, 14} || signature == Bytes{0x20, 1, 14, 3} ||
            signature == Bytes{0x20, 1, 14, 0x1d, 3});
}

bool string_instance_shape(std::string_view name, const Bytes& signature) {
    return string_trim_shape(name, signature) || (name == "get_Length" && signature == Bytes{0x20, 0, 8}) ||
           (name == "get_Chars" && signature == Bytes{0x20, 1, 3, 8}) ||
           ((name == "StartsWith" || name == "EndsWith") && signature == Bytes{0x20, 1, 2, 3});
}

bool string_static_shape(std::string_view name, const Bytes& signature) {
    return ((name == "IsNullOrEmpty" || name == "IsNullOrWhiteSpace") && signature == Bytes{0, 1, 2, 14}) ||
           ((name == "Intern" || name == "IsInterned") && signature == Bytes{0, 1, 14, 14});
}

// Keep ordinary application graphs scalar. A verified framework method
// returning a string literal needs the internal String slot and its own #US heap.
bool xml_literal_result(const Module& module, const Method& method) {
    return method.type == "System.Xml.XmlConvert" && method.name == "ToString" &&
           method.flags == 0x96u && !method.impl_flags && !method.local_count && !method.has_sections &&
           signature(module.image, method) == Bytes{0, 1, 14, 2} &&
           metadata::token_identity(module.pe, module.tables) == xml_private_identity;
}

bool xml_literal_reader(const Module& module, const Method& method) {
    return method.type == "System.Xml.XmlCharType" && method.name == "IsPubidChar" &&
           linked_static_body(method) && !method.local_count && !method.has_sections &&
           signature(module.image, method) == Bytes{0, 1, 2, 3} &&
           metadata::token_identity(module.pe, module.tables) == xml_private_identity;
}

uint8_t enum_tag(const Module&, uint32_t, bool internal);

// Keep the enum tag in the linked signature. Its Int32 evaluation slot is
// available only after resolving this module's private System.Text.TrimType.
bool trim_mode(const Module& module, const Bytes& sig, bool character) {
    const Bytes prefix = character ? Bytes{0x20, 3, 14, 0x0f, 3, 8, 0x11} : Bytes{0x20, 1, 14, 0x11};
    if (sig.size() <= prefix.size() || !std::equal(prefix.begin(), prefix.end(), sig.begin())) return false;
    size_t pos = prefix.size();
    const auto coded = metadata::accessor::compressed(metadata::ByteReader(sig), pos);
    const auto rid = coded >> 2;
    const auto& t = module.tables;
    return pos == sig.size() && !(coded & 3u) && rid && rid <= t.count(2) &&
           t.string(t.get(2, rid, 1)) == "TrimType" && t.string(t.get(2, rid, 2)) == "System.Text" &&
           t.get(2, rid, 0) == 0x100u && enum_tag(module, 0x02000000u | rid, true) == 8;
}

// String has VM-owned storage. Validate the complete pair of instance fields
// on the sealed CoreLib declaration before permitting a length or UTF-16 read.
bool string_method_signature(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.type != "System.String" || method.impl_flags || !method.il_size ||
        method.has_sections || !linked_core_module(module)) return false;
    const auto sig = signature(module.image, method);
    const bool predicate = string_static_shape(method.name, sig);
    const bool trim = string_trim_shape(method.name, sig);
    const bool trim_array = trim && sig == Bytes{0x20, 1, 14, 0x1d, 3};
    const bool whitespace = method.name == "TrimWhiteSpaceHelper" && trim_mode(module, sig, false);
    const bool character = method.name == "TrimHelper" && trim_mode(module, sig, true);
    const bool create = method.name == "CreateTrimmedString" && sig == Bytes{0x20, 2, 14, 8, 8};
    if ((!predicate && !whitespace && !character && !create && !string_instance_shape(method.name, sig)) ||
        method.calling_convention != sig[0] || method.parameter_count != sig[1] ||
        method.flags != (predicate ? 0x96u : whitespace || character || create ? 0x81u :
                         trim || sig[2] == 2 ? 0x86u : 0x886u))
        return false;
    if (character) {
        if (method.local_count != 6 || method.local_signature >> 24 != 0x11 ||
            blob(module, 17, method.local_signature & 0xffffffu, 0) != Bytes{7, 6, 8, 8, 8, 3, 8, 3}) return false;
    } else if (trim_array) {
        if (method.local_count != 2 || method.local_signature >> 24 != 0x11 ||
            blob(module, 17, method.local_signature & 0xffffffu, 0) != Bytes{7, 2, 0x0f, 3, 0x45, 0x10, 3})
            return false;
    } else if (whitespace) {
        if (method.local_count != 2 || method.local_signature >> 24 != 0x11 ||
            blob(module, 17, method.local_signature & 0xffffffu, 0) != Bytes{7, 2, 8, 8}) return false;
    } else if (method.name == "EndsWith") {
        // The native-size offset local must not alias an ordinary UInt64.
        if (method.local_count != 2 || method.local_signature >> 24 != 0x11 ||
            blob(module, 17, method.local_signature & 0xffffffu, 0) != Bytes{7, 2, 8, 0x19}) return false;
    } else if (create || method.name == "IsNullOrWhiteSpace") {
        if (method.local_count != 1 || method.local_signature >> 24 != 0x11 ||
            blob(module, 17, method.local_signature & 0xffffffu, 0) != Bytes{7, 1, 8}) return false;
    } else if (method.local_count) return false;
    const auto owner = module.owners.at(method.token);
    const auto& type = module.classes.at(owner);
    if (type.generic || type.enclosing || type.attributes != 0x102101u || type.base >> 24 != 2) return false;
    const auto& tables = module.tables;
    const auto base = type.base & 0xffffffu;
    const auto rid = owner & 0xffffffu;
    if (!base || base > tables.count(2) || tables.string(tables.get(2, base, 1)) != "Object" ||
        tables.string(tables.get(2, base, 2)) != "System") return false;
    const auto end = rid == tables.count(2) ? tables.count(4) + 1 : tables.get(2, rid + 1, 4);
    size_t index = 0;
    for (auto field = tables.get(2, rid, 4); field < end; ++field) {
        const auto attrs = tables.get(4, field, 0);
        if (attrs & 0x10u) continue;
        if (index >= 2 || attrs != (index ? 0x81u : 0xa1u) ||
            tables.string(tables.get(4, field, 1)) != (index ? "_firstChar" : "_stringLength") ||
            blob(module, 4, field, 2) != (index ? Bytes{6, 3} : Bytes{6, 8})) return false;
        ++index;
    }
    if (index != 2) return false;
    if (character)
        result = {{{Kind::String}, {linked_trim_pointer, {Kind::I32}, {Kind::I32}}, true}, 14, {0x0f, 8, 0x11}};
    else if (trim_array) result = {{{Kind::String}, {{Kind::CharArray}}, true}, 14, {0x1d}};
    else if (trim && sig[1]) result = {{{Kind::String}, {{Kind::I32}}, true}, 14, {3}};
    else if (trim) result = {{{Kind::String}, {}, true}, 14, {}};
    else if (whitespace) result = {{{Kind::String}, {{Kind::I32}}, true}, 14, {0x11}};
    else if (create) result = {{{Kind::String}, {{Kind::I32}, {Kind::I32}}, true}, 14, {8, 8}};
    else if (predicate && sig[2] == 14) {
        // Only this wrapper can borrow its own argument. The guard, managed
        // constructor and QCall are resolved independently at their call sites.
        const metadata::ByteReader il(module.image.bytes);
        const auto at = method.il_offset;
        if (method.local_signature || method.il_size != 25 || il.read8(at) != 2 || il.read8(at + 1) != 0x72 ||
            il.read8(at + 6) != 0x28 || il.read8(at + 11) != 0x0f || il.read8(at + 12) ||
            il.read8(at + 13) != 0x73 || il.read8(at + 18) != 0x28 ||
            il.read8(at + 23) != 2 || il.read8(at + 24) != 0x2a) return false;
        result = {{{Kind::String}, {{Kind::String}}, false}, 14, {14}};
    } else if (predicate) result = {{{Kind::I32}, {{Kind::String}}, false}, 2, {0x0e}};
    else if (sig[1]) result = {{{Kind::I32}, {{Kind::I32}}, true}, sig[2], {sig[3]}};
    else result = {{{Kind::I32}, {}, true}, 8, {}};
    return true;
}

#include "vm/typed/linked_builder.inc"

// The sealed class can call its own methods. Validated character readers
// can use its public getters in the same module, retaining callvirt's null check.
bool direct_string_callvirt(const LinkedFunction& caller, const Method& target) {
    LinkedSignature slots;
    if ((target.flags & 0x40u) || !string_method_signature(*caller.module, target, slots) ||
        !slots.signature.instance || slots.result == 14) return false;
    if (caller.function.owner == caller.module->owners.at(target.token)) return true;
    const auto* source = caller.function.method;
    if (!source || (target.name != "get_Length" && target.name != "get_Chars")) return false;
    return (indexed_char_signature(*caller.module, *source, slots) && slots.parameters == Bytes{0x0e, 8}) ||
        (source->name == "ReadRuneFromString" && linked_rune_signature(*caller.module, *source, slots)) ||
        (source->parameter_count == 2 &&
         (source->name == "GetUnicodeCategory" || source->name == "GetCodePointFromString" ||
          linked_char_numeric_tag(source->type, source->name)) &&
         linked_span_signature(*caller.module, *source, slots) && slots.parameters == Bytes{0x0e, 8});
}

#include "vm/typed/linked_json_fields.inc"

#include "vm/typed/linked_time.inc"

// Nested callvirt instructions in the framework can reference a Stream
// declaration. Retain that operand for tracing and select the override only
// on the verified source or destination receiver of this graph.
const Method* stream_override(const LinkedFunction& body, const Method& slot) {
    if ((!body.stream_receiver() && !body.copy_validator()) || !body.function.method || !body.module) return nullptr;
    const auto& module = *body.module;
    const auto& caller = body.function.method->name;
    const bool base_method = body.function.method->type == "System.IO.Stream";
    const auto base = base_method ? body.function.owner : module.classes.at(body.function.owner).base;
    if (body.sync_stream_receiver()) return sync_stream_override(body, slot, base);
    const bool read = body.stream_read_loop() && slot.name == "Read" && slot.parameter_count == 1;
    const bool write = !base_method && body.stream_transfer() && slot.name == "Write";
    const bool copy = base_method && caller == "CopyTo" && slot.name == "CopyTo" && slot.parameter_count == 2;
    const bool properties = caller == "GetCopyBufferSize" && (slot.name == "get_CanSeek" ||
        slot.name == "get_Length" || slot.name == "get_Position");
    const bool check = body.copy_validator() && (slot.name == "get_CanWrite" || slot.name == "get_CanRead");
    const bool async = base_method && body.task_stream() && slot.name == caller &&
                       slot.parameter_count == (body.async_flush() ? 1u : body.async_copy() ? 3u : 4u);
    if (body.synchronized_flush() && async && !body.task_override()) {
        LinkedSignature checked;
        return module.owners.at(slot.token) == base && stream_async::flush_root(module, slot, checked)
            ? &slot : nullptr;
    }
    if (body.synchronized_buffer() && body.async_memory() && async) {
        LinkedSignature checked;
        return module.owners.at(slot.token) == base && stream_async::inherited_buffer(module, slot, checked)
            ? &slot : nullptr;
    }
    const bool flush = body.async_flush() && body.task_override() && slot.name == "Flush" && !slot.parameter_count;
    const bool sink = body.stream_route == StreamRoute::NullSink;
    const bool async_sink = sink && body.async_copy_override() && stream_async::write_slot(module, slot);
    const bool use_null = body.stream_route == StreamRoute::NullSource || (sink && (write || check || async_sink));
    const auto owner = use_null ? null_stream_implementation(module, base) :
        base_method ? stream_implementation(module, base) : body.function.owner;
    if (!owner) return nullptr;
    const bool sync_span = body.async_memory() && slot.parameter_count == 1;
    const bool sync = body.async_override() && (slot.parameter_count == 3 || sync_span) &&
                      slot.name == (caller == "ReadAsync" ? "Read" : "Write");
    const bool inherited = async || async_sink || flush || sync || read || copy || properties || check || write ||
                           (caller == "EnsureWriteable" && slot.name == "get_CanWrite") ||
                           (body.capacity_setter() && slot.name == "get_Length");
    const bool declared = (caller == "EnsureCapacity" && slot.name == "set_Capacity") ||
                          (body.capacity_setter() && slot.name == "get_Capacity");
    if (!inherited && !declared) return nullptr;
    const bool concrete = copy || read || async || async_sink || (sync && sync_span);
    const auto flags = concrete ? 0x1c6u : (write || sync || flush) ? 0x05c6u : 0x0dc6u;
    if (!valid_linked_internal(body) || module.owners.at(slot.token) != (inherited ? base : owner) ||
        (inherited && (slot.type != "System.IO.Stream" || slot.flags != flags || slot.impl_flags ||
                       (slot.il_size != 0) != concrete || module.classes.at(base).attributes != 0x100081u)))
        return nullptr;
    const auto* selected = matching_stream_slot(module, owner, slot);
    LinkedSignature checked;
    if (!selected || (declared && selected != &slot) || !stream_signature(module, *selected, checked)) return nullptr;
    return selected;
}

bool json_span_init(const LinkedFunction&, const Instruction&);

bool current_thread_field(const LinkedFunction&, const Instruction&, LinkedEdge&);
bool thread_state_field(const LinkedFunction&, const Instruction&, LinkedEdge&);

namespace rounding {
bool value_edge(const LinkedFunction&, const Instruction&, LinkedEdge&);
}

namespace linked_wide_int {
bool field_or_value_edge(const LinkedFunction&, const Instruction&, LinkedEdge&);
}

bool exception_init_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge);

// Read access is limited to verified field projections. Only a constructor
// can initialize its own receiver.
bool value_edge(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    if (!body.module || !body.function.method || body.function.origin != &body.module->image ||
        body.scope.image != body.function.origin) return false;
    const auto& module = *body.module;
    const auto owner = body.function.owner;
    if (body.string_handle_ctor()) {
        const auto field = module.tables.get(2, owner & 0xffffffu, 4);
        if (ins.op != 0x7d || ins.il != 7 || !valid_linked_internal(body) ||
            ins.operand != (0x04000000u | field) ||
            metadata::ByteReader(module.image.bytes).read32(body.function.method->il_offset + 8) != ins.operand)
            return false;
        edge.kind = LinkedKind::StoreField;
        edge.field = LinkedField::StringHandlePointer;
        edge.signature = {{}, {body.receiver, {Kind::NativeAddress, owner}}, false};
        return true;
    }
    if (body.stream_segment() && (ins.op == 0x81 || ins.op == 0xfe15)) {
        uint32_t type = 0;
        if (!valid_linked_internal(body) || body.slots.out_parameters != 1 ||
            !stream_segment_operand(body, ins.operand, type)) return false;
        edge.kind = ins.op == 0x81 ? LinkedKind::StoreValue : LinkedKind::InitializeValue;
        edge.signature.parameters = {{Kind::ByteSegmentAddress}};
        if (ins.op == 0x81) edge.signature.parameters.push_back({Kind::ByteSegment});
        return true;
    }
    if (body.json_span_empty()) {
        if (!valid_linked_internal(body)) return false;
        const auto& m = *body.function.method;
        const auto at = m.il_offset + ins.il;
        const metadata::ByteReader bytes(module.image.bytes, {m.il_offset, m.il_size});
        if (ins.il >= m.il_size) return false;
        if (ins.op == 0xfe15) {
            if (m.il_size - ins.il < 6 || bytes.read8(at) != 0xfe || bytes.read8(at + 1) != 0x15 ||
                bytes.read32(at + 2) != ins.operand || !json_span_init(body, ins)) return false;
            edge.kind = LinkedKind::StoreValue;
            edge.signature = {{}, {{Kind::ByteSpanAddress}}, false};
        } else {
            if (bytes.read8(at) != ins.op || (ins.op != 0x06 &&
                (ins.op != 0x12 || ins.operand || m.il_size - ins.il < 2 || bytes.read8(at + 1)))) return false;
            edge.kind = LinkedKind::LoadValue;
            edge.signature.result = {ins.op == 0x06 ? Kind::ReadOnlyByteSpan : Kind::ByteSpanAddress};
        }
        return true;
    }
    if (body.enum_error() || body.type_from_handle()) return rounding::value_edge(body, ins, edge);
    if (body.exception_initializer()) return exception_init_field(body, ins, edge);
    if (body.json_receiver()) return json_field(body, ins, edge);
    if (body.wide_int_call() && !(body.time_ctor() && body.receiver == linked_int128_address) &&
        !body.time_static())
        return linked_wide_int::field_or_value_edge(body, ins, edge);
    if (ins.op == 0x8c) {
        if (body.json_token_error()) {
            uint32_t exception = 0, token = 0;
            if (!valid_linked_internal(body) || !json_token_factory(module, *body.function.method, exception, token) ||
                ins.operand != token) return false;
            edge.kind = LinkedKind::Box;
            edge.element = 5;
            edge.signature = {{Kind::Object}, {{Kind::I32}}, false};
            return true;
        }
        if (body.function.method->type == "System.Convert" && convertible::request(body.function.method->name, body.slots))
            return convertible::box(body, ins.operand, edge);
        // Concrete integer boxes can reach the resource formatter or an
        // exception. Closed generic formatter boxes have a separate lifetime.
        constexpr linked_time::Projection integer{"System.Int32", Kind::I32, Kind::Void,
            0x102109, "m_value", 0x21, 8, LinkedField::None};
        constexpr linked_time::Projection wide{"System.Int64", Kind::I64, Kind::Void,
            0x102109, "m_value", 0x21, 10, LinkedField::None};
        if (!linked_core_module(module)) return false;
        const auto& entry = linked_time::named(module, ins.operand, "Int64") ? wide : integer;
        if (!linked_time::storage(module, ins.operand, entry)) return false;
        edge.kind = LinkedKind::Box;
        edge.signature = {{Kind::Object}, {{entry.value}}, false};
        return true;
    }
    if (body.time_receiver() || body.time_static() || body.time_interval_factory() || body.time_tuple_ctor() ||
        (body.function.method->type == "System.DateTime" && body.function.method->name == "GetYear"))
        return linked_time::field(body, ins, edge);
    if (body.function.method->type == "System.Text.Rune" &&
        body.function.signature.result != linked_byte_span) {
        if (!valid_linked_internal(body)) return false;
        const Type address{Kind::RuneAddress};
        if (ins.op == 0x71 && (body.rune_encoder() || body.rune_equals_typed()) && body.function.signature.instance) {
            if (ins.operand != owner || body.slots.result != 2) return false;
            edge.kind = LinkedKind::LoadValue;
            edge.signature = {{Kind::Rune}, {address}, false};
            return true;
        }
        if (ins.op == 0x81 || ins.op == 0xfe15) {
            if (ins.operand != owner || !body.slots.out_parameters || body.rune_encoder()) return false;
            edge.kind = ins.op == 0x81 ? LinkedKind::StoreValue : LinkedKind::InitializeValue;
            edge.signature.parameters = {address};
            if (ins.op == 0x81) edge.signature.parameters.push_back({Kind::Rune});
            return true;
        }
        if ((ins.op != 0x7b && ins.op != 0x7d) ||
            ins.operand != (0x04000000u | module.tables.get(2, owner & 0xffffffu, 4)) ||
            (ins.op == 0x7d) != body.rune_ctor()) return false;
        edge.field = LinkedField::RuneValue;
        if (ins.op == 0x7d) {
            edge.kind = LinkedKind::StoreField;
            edge.signature = {{}, {address, {Kind::I32}}, false};
        } else {
            edge.kind = LinkedKind::LoadField;
            edge.signature = {{Kind::I32}, {body.function.signature.instance ? address : Type{Kind::Rune}}, false};
        }
        return true;
    }
    if (ins.op == 0x7e && body.trim_helper() && body.function.method->name == "CreateTrimmedString") {
        const auto& t = module.tables;
        const auto rid = owner & 0xffffffu;
        if (ins.operand >> 24 != 4 || !valid_linked_internal(body)) return false;
        const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
        bool found = false;
        for (auto row = t.get(2, rid, 4); row < end; ++row) {
            if (t.string(t.get(4, row, 1)) != "Empty") continue;
            if (found || (0x04000000u | row) != ins.operand || t.get(4, row, 0) != 0x36u ||
                blob(module, 4, row, 2) != Bytes{6, 14}) return false;
            found = true;
        }
        if (!found) return false;
        edge.kind = LinkedKind::LoadField;
        edge.field = LinkedField::StringEmpty;
        edge.signature.result = {Kind::String};
        return true;
    }
    if (body.thread_state_frame()) return thread_state_field(body, ins, edge);
    if (body.current_thread() || body.current_thread(true)) return current_thread_field(body, ins, edge);
    if (ins.op == 0x80) return decimal_static_access(body, ins, edge);
    if (ins.op == 0x7e && body.function.method->type == "System.Decimal") {
        const auto field = module.owners.find(ins.operand);
        if (field != module.owners.end() && field->second == owner)
            return decimal_static_access(body, ins, edge);
    }
    if (ins.op == 0x7e || (ins.op == 0x7b && body.function.signature.result == linked_byte_reference))
        return linked_byte_field(body, ins, edge);
    if (ins.op == 0x7f || ins.op == 0x73)
        return linked_byte_table_edge(body, ins, edge);
    if (ins.op == 0xd0) {
        LinkedSignature expected;
        if (!linked_span_signature(module, *body.function.method, expected) ||
            expected.signature.result.kind != Kind::LinkedU32Span || ins.operand >> 24 != 4)
            return false;
        edge.kind = LinkedKind::FieldToken;
        const auto element = expected.signature.result.token;
        edge.signature.result = {Kind::FieldHandle, element};
        // The pinned getters expose 16 Double or 7 Single elements. Verify
        // their full FieldRVA extents. All scale factors come from those bytes.
        if (element == 13) {
            const auto data = metadata::read_core_u64_bytes(module.pe, module.tables, ins.operand, 16);
            const metadata::ByteReader words(data);
            for (size_t i = 0; i < data.size(); i += 4) edge.data.push_back(words.read32(i));
        } else {
            edge.data = metadata::read_core_u32_data(module.pe, module.tables, ins.operand);
            if (element == 12 && edge.data.size() != 7) return false;
        }
        return !edge.data.empty();
    }
    if (linked_thread_receiver(body)) {
        const auto& method = *body.function.method;
        const auto& tables = module.tables;
        const auto row = ins.operand & 0xffffffu;
        if (ins.op != 0x7b || ins.operand >> 24 != 4 || !row || row > tables.count(4) ||
            !valid_linked_internal(body) || ins.il > method.il_size || method.il_size - ins.il < 5 ||
            metadata::ByteReader(module.image.bytes).read32(method.il_offset + ins.il + 1) != ins.operand ||
            module.owners.at(ins.operand) != owner || tables.get(4, row, 0) != 1 ||
            tables.string(tables.get(4, row, 1)) != "_managedThreadId" || blob(module, 4, row, 2) != Bytes{6, 8})
            return false;
        edge.kind = LinkedKind::LoadField;
        edge.field = LinkedField::ManagedThreadId;
        edge.signature = {{Kind::I32}, {body.receiver}, false};
        return true;
    }
    if (body.builder_receiver()) return builder_field(body, ins, edge);
    if (body.calendar_receiver()) {
        const auto& method = *body.function.method;
        const auto& tables = module.tables;
        const auto row = ins.operand & 0xffffffu;
        if (ins.op != 0x7b || ins.operand >> 24 != 4 || !row || row > tables.count(4) ||
            method.name != "get_IsReadOnly" || !valid_linked_internal(body) ||
            ins.il > method.il_size || method.il_size - ins.il < 5 ||
            metadata::ByteReader(module.image.bytes).read32(method.il_offset + ins.il + 1) != ins.operand ||
            module.owners.at(ins.operand) != owner || tables.get(4, row, 0) != 1 ||
            tables.string(tables.get(4, row, 1)) != "_isReadOnly" || blob(module, 4, row, 2) != Bytes{6, 2})
            return false;
        edge.kind = LinkedKind::LoadField;
        edge.field = LinkedField::CalendarReadOnly;
        edge.signature = {{Kind::I32}, {body.receiver}, false};
        return true;
    }
    if (body.list_receiver()) {
        const auto& method = *body.function.method;
        if (ins.op != 0x7b || !linked_list_reader(module, method) ||
            ins.il > method.il_size || method.il_size - ins.il < 5 ||
            metadata::ByteReader(module.image.bytes).read32(method.il_offset + ins.il + 1) != ins.operand)
            return false;
        const auto field = method.name == "get_Capacity" ? LinkedField::ListItems : LinkedField::ListSize;
        if (!linked_list_load(module, method, ins.il, field)) return false;
        edge.kind = LinkedKind::LoadField;
        edge.field = field;
        edge.signature = {{field == LinkedField::ListItems ? Kind::LinkedI32Array : Kind::I32},
                          {{Kind::IntList}}, false};
        return true;
    }
    if ((ins.op == 0x7b || ins.op == 0x7d) && ins.operand >> 24 == 10) return linked_span_field(body, ins, edge);
    const Type address{Kind::DecimalAddress};
    const Type value{Kind::Decimal};
    const Type integer{Kind::I32};
    if (ins.op == 0x71 || ins.op == 0x81) {
        if (ins.operand != owner || body.slots.parameters.size() != 2 || !linked_value_ctor(body))
            return false;
        if (ins.op == 0x71) {
            edge.kind = LinkedKind::LoadValue;
            edge.signature = {value, {address}, false};
        } else {
            edge.kind = LinkedKind::StoreValue;
            edge.signature = {{}, {address, value}, false};
        }
        return true;
    }
    if (ins.op != 0x7b && ins.op != 0x7d && !(ins.op == 0x7c && body.string_data_reader())) return false;
    const auto field = module.owners.find(ins.operand);
    const auto rid = ins.operand & 0xffffffu;
    const auto& tables = module.tables;
    if (ins.operand >> 24 != 4 || field == module.owners.end()) return false;
    const auto& method = *body.function.method;
    if (wide_owner(method.type)) {
        if (ins.op != 0x7b || owner != field->second || !valid_linked_internal(body)) return false;
        LinkedWideLayout layout;
        layout.layout(module, owner);
        if (ins.operand == layout.low) edge.field = LinkedField::WideLower;
        else if (ins.operand == layout.high) edge.field = LinkedField::WideUpper;
        else return false;
        edge.kind = LinkedKind::LoadField;
        edge.signature = {{Kind::I64}, {{layout.kind}}, false};
        return true;
    }
    const bool half_bits = method.type == "System.BitConverter" &&
        (method.name == "HalfToUInt16Bits" || method.name == "HalfToInt16Bits");
    const bool half = method.type == "System.Half" || half_bits;
    if (half || method.type == "System.Runtime.InteropServices.NFloat") {
        // Only the validated, immutable payload of the exact declaring type
        // can be read. No borrow or writable receiver crosses this boundary.
        const uint8_t tag = half ? 7 : sizeof(void*) == 8 ? 13 : 12;
        if (ins.op != 0x7b || !valid_linked_internal(body)) return false;
        // The BitConverter helper reads an assembly-visible field of its
        // validated Half argument, never a field on the static class.
        const auto receiver = half_bits ?
            linked_value_parameter(signature(module.image, method), body.slots.result) : owner;
        if (receiver != field->second ||
            tables.get(4, rid, 0) != (half ? 0x23u : 0x21u) || tables.string(tables.get(4, rid, 1)) != "_value" ||
            blob(module, 4, rid, 2) != Bytes{6, tag}) return false;
        edge.kind = LinkedKind::LoadField;
        edge.field = half ? LinkedField::HalfValue : LinkedField::NFloatValue;
        const Type source = body.exponent_reader() ? body.receiver : Type{half ? Kind::HalfBits : Kind::NFloatBits};
        edge.signature = {{half ? Kind::I32 : tag == 13 ? Kind::F64 : Kind::F32}, {source}, false};
        return true;
    }
    if (body.stream_receiver() || body.sync_initializer())
        return owner == field->second && stream_field(body, ins, edge);
    if (body.receiver == Type{Kind::String}) {
        const bool borrow = ins.op == 0x7c;
        const bool first = body.string_char_test() || (body.trim_entry() && body.function.method->name == "Trim");
        if ((!borrow && ins.op != 0x7b) || owner != field->second || !valid_linked_internal(body) ||
            tables.string(tables.get(4, rid, 1)) != (borrow || first ? "_firstChar" : "_stringLength")) return false;
        edge.field = borrow ? LinkedField::StringData : first ? LinkedField::StringFirstChar : LinkedField::StringLength;
        edge.kind = LinkedKind::LoadField;
        edge.signature = {borrow ? linked_char_reference : integer, {body.receiver}, false};
        return true;
    }
    if (!decimal_definition(module, field->second)) return false;
    const auto name = tables.string(tables.get(4, rid, 1));
    if (name == "_flags") edge.field = LinkedField::DecimalFlags;
    else if (name == "_hi32") edge.field = LinkedField::DecimalHigh;
    else if (name == "_lo64") edge.field = LinkedField::DecimalLow64;
    else return false;
    if (tables.get(4, rid, 0) != 0x21u) return false;
    if (ins.op == 0x7b) {
        const bool nested = owner != field->second;
        if (nested) {
            const auto cls = module.classes.find(owner);
            if (cls == module.classes.end() || cls->second.enclosing != field->second ||
                edge.field != LinkedField::DecimalFlags || !valid_linked_internal(body)) return false;
        } else if (!decimal_owner(body)) return false;
        const bool byref = nested || body.receiver == address;
        if (edge.field != LinkedField::DecimalFlags && (!byref || !valid_linked_internal(body))) return false;
        edge.kind = LinkedKind::LoadField;
        edge.signature = {edge.field == LinkedField::DecimalLow64 ? Type{Kind::I64} : integer,
                          {byref ? address : value}, false};
    } else {
        if (field->second != owner || !linked_value_ctor(body) ||
            (body.slots.parameters.size() == 2 && edge.field != LinkedField::DecimalFlags))
            return false;
        const auto width = edge.field == LinkedField::DecimalLow64 ? Type{Kind::I64} : integer;
        edge.kind = LinkedKind::StoreField;
        edge.signature = {{}, {address, width}, false};
    }
    return true;
}

bool primitive(Kind kind) {
    switch (kind) {
    case Kind::Decimal: case Kind::I32: case Kind::I64: case Kind::F32: case Kind::F64:
    case Kind::Character: case Kind::Boolean: case Kind::I8: case Kind::U8:
    case Kind::I16: case Kind::U16: case Kind::U32: case Kind::U64: return true;
    default: return false;
    }
}

// A named enum's size comes from the one instance field on its own
// TypeDef. Do not turn that enum into a primitive generic argument.
uint8_t enum_tag(const Module& module, uint32_t token, bool internal = false) {
    const auto& tables = module.tables;
    const auto rid = token & 0xffffffu;
    const auto owner = module.classes.find(token);
    if (token >> 24 != 2 || !rid || rid > tables.count(2) || owner == module.classes.end() ||
        owner->second.generic || owner->second.enclosing ||
        (tables.get(2, rid, 0) & 0x1bfu) != (internal ? 0x100u : 0x101u)) return 0;
    const auto base = tables.get(2, rid, 3);
    if ((base & 3u) == 0) {
        const auto parent = base >> 2;
        if (!linked_core_module(module) || !parent || parent > tables.count(2) ||
            tables.string(tables.get(2, parent, 1)) != "Enum" ||
            tables.string(tables.get(2, parent, 2)) != "System") return 0;
    } else if ((base & 3u) != 1 || !runtime_type(module, base >> 2, "Enum")) return 0;
    const auto first = tables.get(2, rid, 4);
    const auto end = rid == tables.count(2) ? tables.count(4) + 1 : tables.get(2, rid + 1, 4);
    if (!first || first >= end || end > tables.count(4) + 1 ||
        tables.get(4, first, 0) != 0x606 || tables.string(tables.get(4, first, 1)) != "value__")
        return 0;
    if (end - first > 4096) throw ParseError{7, 0, "linked enum field limit"};
    for (auto row = first + 1; row < end; ++row) {
        if (!(tables.get(4, row, 0) & 0x10u)) return 0;
    }
    const auto field = tables.blob(tables.get(4, first, 2));
    if (field.size != 2) return 0;
    const auto* bytes = module.image.bytes.data() + field.offset;
    if (bytes[0] != 6 || bytes[1] < 4 || bytes[1] > 11) return 0;
    return bytes[1];
}

uint8_t calendar_clock_result(std::string_view name) {
    if (name == "GetHour" || name == "GetMinute" || name == "GetSecond") return 8;
    return name == "GetMilliseconds" ? 13 : 0;
}

// One named slot, either the enum result or the by-value DateTime parameter.
uint32_t calendar_value_rid(const Bytes& sig, uint32_t tag, uint8_t clock) {
    if (sig.size() < (clock ? 5u : 4u) || sig[0] != 0x20 || sig[1] != (clock ? 1 : 0) ||
        (clock && sig[2] != clock) || sig[clock ? 3 : 2] != 0x11) return 0;
    size_t pos = clock ? 4 : 3;
    const auto coded = metadata::accessor::compressed(metadata::ByteReader(sig), pos);
    if (pos != sig.size() || (coded & 3u) != tag || (coded >> 2) > 0xffffffu) return 0;
    return coded >> 2;
}

Type calendar_method(const Module& module, const Method& method, LinkedSignature& slots) {
    const auto clock = calendar_clock_result(method.name);
    const auto readonly = method.name == "get_IsReadOnly";
    const auto algorithm = method.name == "get_AlgorithmType";
    if ((!clock && !readonly && !algorithm) || method.impl_flags || method.calling_convention != 0x20 ||
        method.parameter_count != (clock ? 1u : 0u) || !method.il_size || method.local_count ||
        method.has_sections || !linked_core_module(module)) return {};
    const auto system = calendars::identity(method.type);
    const bool slot = system == calendars::Base;
    if (system >= calendars::Count || calendars::lunisolar(system) || (!algorithm && !slot) ||
        method.flags != (clock ? 0x1c6u : readonly ? 0x886u : slot ? 0x9c6u : 0x8c6u)) return {};
    const auto& owner = module.classes.at(module.owners.at(method.token));
    const auto& tables = module.tables;
    const auto base = owner.base & 0xffffffu;
    if (owner.generic || owner.enclosing || owner.base >> 24 != 2 || !base || base > tables.count(2) ||
        owner.attributes != (slot || system == calendars::EastAsian ? 0x100081u : 0x100001u) ||
        tables.string(tables.get(2, base, 1)) != (slot ? "Object" : "Calendar") ||
        tables.string(tables.get(2, base, 2)) != (slot ? "System" : "System.Globalization")) return {};
    const auto sig = signature(module.image, method);
    if (readonly) {
        if (sig != Bytes{0x20, 0, 2}) return {};
        slots = {{{Kind::I32}, {}, true}, 2, {}};
    } else if (clock) {
        const auto rid = calendar_value_rid(sig, 0, clock);
        if (!rid || !linked_time::storage(module, 0x02000000u | rid, *linked_time::layout("System.DateTime")))
            return {};
        slots = {{{clock == 13 ? Kind::F64 : Kind::I32}, {{Kind::DateTime}}, true}, clock, {0x11}};
    } else {
        const auto rid = calendar_value_rid(sig, 0, 0);
        if (!rid || rid > tables.count(2) ||
            tables.string(tables.get(2, rid, 1)) != "CalendarAlgorithmType" ||
            tables.string(tables.get(2, rid, 2)) != "System.Globalization" ||
            enum_tag(module, 0x02000000u | rid) != 8) return {};
        slots = {{{Kind::I32}, {}, true}, 8, {}};
    }
    return {Kind::CalendarReference, system};
}

// Methods here are linked only within their defining CoreLib. Names in
// signatures belong to the actual TypeDef table of that image.
bool local_system_type(const Module& module, uint32_t token, std::string_view name) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    const auto type = module.classes.find(token);
    return token >> 24 == 2 && row && row <= t.count(2) && type != module.classes.end() &&
        !type->second.generic && !type->second.enclosing &&
        t.string(t.get(2, row, 1)) == name && t.string(t.get(2, row, 2)) == "System";
}

#include "vm/typed/linked_exception_init.inc"

bool utf32_shape(const Bytes& sig) {
    return sig == Bytes{0, 2, 8, 3, 3} || sig == Bytes{0, 2, 8, 0x0e, 8};
}

bool utf32_signature(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.type != "System.Char" || method.name != "ConvertToUtf32" ||
        method.flags != 0x96u || method.impl_flags || method.calling_convention || method.has_sections ||
        !method.il_size || method.parameter_count != 2 || method.local_signature >> 24 != 17 ||
        !linked_core_module(module) || !char_owner(module, method)) return false;
    const auto sig = signature(module.image, method);
    if (!utf32_shape(sig)) return false;
    const auto locals = blob(module, 17, method.local_signature & 0xffffffu, 0);
    if (sig[3] == 3) {
        if (method.local_count != 2 || locals != Bytes{7, 2, 9, 9}) return false;
        result = {{{Kind::I32}, {{Kind::I32}, {Kind::I32}}, false}, 8, {3, 3}};
    } else {
        if (method.local_count != 3 || locals != Bytes{7, 3, 8, 2, 8}) return false;
        result = {{{Kind::I32}, {{Kind::String}, {Kind::I32}}, false}, 8, {0x0e, 8}};
    }
    return true;
}

// ThrowHelper's switches execute the original IL. The two enums have the
// same stack width but distinct declarations and opposite orders in the
// argument and range exception factories.
bool argument_helper_signature(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.type != "System.ThrowHelper" || method.impl_flags || !method.il_size ||
        method.has_sections || method.local_count || method.local_signature || method.calling_convention ||
        method.parameter_count > 2 || !linked_core_module(module)) return false;
    const auto& owner = module.classes.at(module.owners.at(method.token));
    if (owner.generic || owner.enclosing || (owner.attributes & 0x1bfu) != 0x180u ||
        !local_system_type(module, owner.base, "Object")) return false;
    const auto& name = method.name;
    const bool arg = name == "GetArgumentName";
    const bool resource = name == "GetResourceString";
    const bool range = name == "GetArgumentOutOfRangeException";
    const bool argument = name == "GetArgumentException";
    const bool zero_args = name == "ThrowArgumentOutOfRange_IndexMustBeLessException" ||
                           name == "ThrowArgumentException_DestinationTooShort" ||
                           name == "ThrowValueArgumentOutOfRange_NeedNonNegNumException";
    const bool scalar = name == "ThrowArgumentException_CannotExtractScalar" ||
                        name == "ThrowArgumentException_Arg_CannotBeNaN";
    const bool null = name == "ThrowArgumentNullException";
    const bool bounds = name == "ThrowArgumentOutOfRangeException";
    if ((!arg && !resource && !range && !argument && !zero_args && !scalar && !null && !bounds) ||
        method.flags != (arg || resource || range || argument ? 0x91u : 0x93u)) return false;
    const auto bytes = signature(module.image, method);
    if (bytes.size() < 3 || bytes.size() > 17 || bytes.front()) return false;
    const auto& tables = module.tables;
    const auto tree = metadata::decode_method_signature_tree(bytes.data(), bytes.size(), 0,
        {tables.count(2), tables.count(1), 0, 0}, metadata::MethodSignatureKind::Definition);
    const auto& nodes = tree.signature.children;
    if (tree.generic_arity || nodes.size() != 1u + method.parameter_count ||
        tree.signature.required_parameter_count != method.parameter_count) return false;
    using Element = metadata::ElementType;
    const auto& ret = nodes.front();
    if (argument || range) {
        if (ret.kind != Element::Class ||
            !local_system_type(module, ret.type_token, range ? "ArgumentOutOfRangeException" : "ArgumentException") ||
            module.classes.at(ret.type_token).attributes != 0x102001u ||
            !local_system_type(module, module.classes.at(ret.type_token).base,
                               range ? "ArgumentException" : "SystemException")) return false;
    } else if (ret.kind != (arg || resource ? Element::String : Element::Void)) return false;
    const auto count = method.parameter_count;
    if (zero_args ? count != 0 : argument || range ? count != 2 : bounds ? count != 1 && count != 2 : count != 1)
        return false;
    for (size_t i = 1; i < nodes.size(); ++i) {
        const auto token = nodes[i].type_token;
        const bool is_resource = resource || (count == 2 && (argument ? i == 1 : i == 2));
        if (nodes[i].kind != Element::ValueType || enum_tag(module, token, true) != 8 ||
            !local_system_type(module, token, is_resource ? "ExceptionResource" : "ExceptionArgument")) return false;
    }
    const auto kind = argument || range ? Kind::Exception : arg || resource ? Kind::String : Kind::Void;
    result = {{{kind}, std::vector<Type>(count, Type{Kind::I32}), false},
              static_cast<uint8_t>(ret.kind), Bytes(count, 0x11)};
    return true;
}

bool valid_enum_slots(const LinkedModules& bindings, const LinkedArguments& args) {
    if (args.enum_types.empty()) {
        const auto scalar = [](const auto& tags) {
            return std::none_of(tags.begin(), tags.end(), [](uint8_t tag) {
                return linked_record_arity(tag) || tag == linked_composite;
            });
        };
        return scalar(args.declaring) && scalar(args.method);
    }
    const auto boundary = args.declaring.size();
    if (args.enum_types.size() != boundary + args.method.size()) return false;
    bool found = false;
    for (size_t i = 0; i < args.enum_types.size(); ++i) {
        const auto& definition = args.enum_types[i];
        const auto expected = i < boundary ? args.declaring[i] : args.method[i - boundary];
        if (!definition.token && !definition.image && !linked_record_arity(expected) &&
            expected != linked_composite) continue;
        const auto tag = bindings.enum_storage(definition);
        if (!tag || tag != metadata::record_shape::definition(expected)) return false;
        found = true;
    }
    return found;
}

// All tokens belong to the callee, including in a nested closed call.
uint32_t linked_width(const Module& module, const LinkedArguments& args, uint32_t token) {
    if (token >> 24 == 2) return checked_reference::width(enum_tag(module, token));
    if (token >> 24 == 1) {
        const auto rid = token & 0xffffffu;
        return runtime_type(module, rid, "IntPtr") || runtime_type(module, rid, "UIntPtr")
            ? sizeof(void*) : 0;
    }
    if (args.empty() || (token >> 24) != 27) return 0;
    const metadata::GenericScope scope{static_cast<uint32_t>(args.declaring.size()),
                                       static_cast<uint32_t>(args.method.size())};
    const auto spec = metadata::read_type_spec(module.pe, module.tables, token, scope);
    const auto& type = spec.type;
    if (type.kind != metadata::ElementType::Var && type.kind != metadata::ElementType::MethodVar)
        return 0;
    const auto& tags = type.kind == metadata::ElementType::Var ? args.declaring : args.method;
    if (tags.at(type.variable) == linked_wide_span_tag) return 4;
    return checked_reference::width(tags.at(type.variable));
}

// Keep the IL offset and one instruction of fuel per folded sizeof.
void fold_size(const Module& module, const LinkedArguments& args, Instruction& ins) {
    const auto width = linked_width(module, args, ins.operand);
    if (!width) unsupported("unsupported linked sizeof storage type");
    ins.op = 0x20; // ldc.i4
    ins.operand = width;
}

bool scalar_op(uint32_t op) {
    return op <= 0x0e || op == 0x10 || op == 0x11 || (op >= 0x13 && op <= 0x26) ||
        (op >= 0x2a && op <= 0x45) || (op >= 0x58 && op <= 0x6e) || op == 0x76 ||
        op == 0x7a || (op >= 0x82 && op <= 0x8b) || (op >= 0xb3 && op <= 0xba) ||
        (op >= 0xd1 && op <= 0xe0 && op != 0xdf) || (op >= 0xfe01 && op <= 0xfe05) ||
        op == 0xfe09 || op == 0xfe0b || op == 0xfe0c || op == 0xfe0e || op == 0xfe1a;
}

// Catch clauses and isinst operands use tokens in the callee image.
// Only project the framework hierarchy understood by the shared EH matcher.
void project_exception(LinkedFunction& body, uint32_t token) {
    const auto& module = *body.module;
    if (catch_all(module, token)) {
        body.scope.types[token] = {Kind::Object};
        return;
    }
    const auto* name = framework_exception_name(module, token);
    if (!name) unsupported("unsupported foreign exception type");
    body.scope.exceptions.emplace(token, name);
    body.scope.types[token] = {Kind::Exception, token};
}

void prepare_handlers(LinkedFunction& body) {
    auto& fn = body.function;
    const auto& module = *body.module;
    if (!fn.method->has_sections) return;
    decode_handlers(module, fn);
    for (const auto& handler : fn.handlers) {
        if (handler.catch_type) project_exception(body, handler.catch_type);
    }
}

// Prove the hardware block has a single entrance. Decoding already checked
// all branch boundaries, including those in the discarded block. The VM has
// no hardware backend for these operations. Keep both executed instructions for accounting.
void fold_capability(Function& fn, size_t pc) {
    if (!fn.handlers.empty() || pc + 1 >= fn.code.size()) unsupported("unsupported capability use");
    auto& branch = fn.code[pc + 1];
    if ((branch.op != 0x2c && branch.op != 0x39) || branch.target <= pc + 2)
        unsupported("expected forward capability guard");
    const auto enters = [&](uint32_t target) { return target > pc && target < branch.target; };
    for (size_t i = 0; i < fn.code.size(); ++i) {
        if (i > pc && i < branch.target) continue;
        const auto& ins = fn.code[i];
        if (enters(ins.target) || std::any_of(ins.targets.begin(), ins.targets.end(), enters))
            unsupported("control flow enters a guarded hardware block");
    }
    branch.op = 0x38;
    for (size_t i = pc + 2; i < branch.target; ++i) {
        const auto offset = fn.code[i].il;
        fn.code[i] = {};
        fn.code[i].il = offset;
    }
}

// Project the internal enum and exception declarations in this exact
// CoreLib. The TypeDef identity remains significant even for two I4 enums.
bool core_slot(const Module& module, const metadata::TypeNode& node, std::string_view name,
               uint32_t attributes) {
    const auto row = node.type_token & 0xffffffu;
    const auto& t = module.tables;
    return node.type_token >> 24 == 2 && row && row <= t.count(2) && node.children.empty() &&
        t.get(2, row, 0) == attributes && t.string(t.get(2, row, 1)) == name &&
        t.string(t.get(2, row, 2)) == "System" &&
        !module.classes.at(node.type_token).generic && !module.classes.at(node.type_token).enclosing;
}

bool buffer_helper(const Module& module, const Method& method, LinkedSignature& result) {
    if ((method.type != "System.IO.Stream" && method.type != "System.ThrowHelper") ||
        method.calling_convention || !method.il_size || method.local_count || method.has_sections ||
        !linked_core_module(module)) return false;
    const auto& owner = module.classes.at(module.owners.at(method.token));
    if (owner.generic || owner.enclosing) return false;
    if (method.type == "System.IO.Stream") {
        if (method.name == "ValidateReadAtLeastArguments") {
            if (owner.attributes != 0x100081 || method.flags != 0x91 || method.impl_flags ||
                method.parameter_count != 2 || signature(module.image, method) != Bytes{0, 2, 1, 8, 8})
                return false;
            result = {{{}, {{Kind::I32}, {Kind::I32}}, false}, 1, {8, 8}};
            return true;
        }
        if (owner.attributes != 0x100081 || method.name != "ValidateBufferArguments" ||
            method.flags != 0x94 || method.impl_flags != 0x100 || method.parameter_count != 3 ||
            signature(module.image, method) != Bytes{0, 3, 1, 0x1d, 5, 8, 8}) return false;
        result = {{{Kind::Void}, {{Kind::ByteArray}, {Kind::I32}, {Kind::I32}}, false}, 1, {0x1d, 8, 8}};
        return true;
    }
    if (owner.attributes != 0x100180 || method.impl_flags) return false;
    using E = metadata::ElementType;
    const auto sig = metadata::read_method_signature(module.pe, module.tables, method.token);
    const auto& slots = sig.signature.children;
    const auto& name = method.name;
    if (name == "ThrowEndOfFileException" || name == "CreateEndOfFileException" ||
        name == "ThrowNotSupportedException_UnreadableStream" ||
        name == "ThrowNotSupportedException_UnwritableStream") {
        const bool create = name == "CreateEndOfFileException";
        if (sig.generic_arity || method.flags != 0x93 || method.parameter_count || slots.size() != 1 ||
            (create ? slots[0].kind != E::Class || !core_slot(module, slots[0], "Exception", 0x102001) :
                      slots[0].kind != E::Void)) return false;
        result = {{{create ? Kind::Exception : Kind::Void}, {}, false}, static_cast<uint8_t>(slots[0].kind), {}};
        return true;
    }
    const bool label = name == "GetArgumentName" || name == "GetResourceString";
    const bool create = name == "GetArgumentOutOfRangeException";
    const bool pair = create || name == "ThrowArgumentOutOfRangeException";
    if ((!label && !pair && name != "ThrowArgumentNullException") || sig.generic_arity ||
        method.flags != (create || label ? 0x91 : 0x93) || method.parameter_count != (pair ? 2u : 1u) ||
        slots.size() != (pair ? 3u : 2u)) return false;
    for (size_t i = 1; i < slots.size(); ++i) {
        const bool resource = i == 2 || name == "GetResourceString";
        if (slots[i].kind != E::ValueType ||
            !core_slot(module, slots[i], resource ? "ExceptionResource" : "ExceptionArgument", 0x100) ||
            enum_tag(module, slots[i].type_token, true) != 8) return false;
    }
    if (slots[0].kind != (create ? E::Class : label ? E::String : E::Void) ||
        (create && !core_slot(module, slots[0], "ArgumentOutOfRangeException", 0x102001))) return false;
    const auto kind = create ? Kind::Exception : label ? Kind::String : Kind::Void;
    result = {{{kind}, std::vector<Type>(method.parameter_count, Type{Kind::I32}), false},
              static_cast<uint8_t>(slots[0].kind), Bytes(method.parameter_count, 0x11)};
    return true;
}

// Stream.ValidateBufferArguments is family static. Restrict this protected
// edge to a direct, verified override owner and the original declaration.
bool buffer_access(const LinkedFunction& body, const Method& method) {
    if (method.type != "System.IO.Stream" || !valid_linked_internal(body)) return false;
    const auto& module = *body.module;
    LinkedSignature checked;
    if (module.classes.at(body.function.owner).base != module.owners.at(method.token)) return false;
    if (body.async_copy_override() || (body.stream_transfer() && body.function.method->name == "CopyTo"))
        return method.name == "ValidateCopyToArguments" && stream_base_signature(module, method, checked);
    return (body.array_transfer() || body.async_override()) && method.name == "ValidateBufferArguments" &&
           buffer_helper(module, method, checked);
}

// Bind only the byte[] pair consumed by the pre-existing bounded Buffer
// operation. This edge is a service and never counts as a managed entry.
bool buffer_copy(const LinkedFunction& body, const Method& method, LinkedEdge& edge) {
    if ((!body.array_transfer() && !body.capacity_setter()) ||
        method.type != "System.Buffer" || method.name != "BlockCopy" ||
        method.flags != 0x96 || method.impl_flags || method.calling_convention || !method.il_size ||
        method.parameter_count != 5 || !linked_core_module(*body.module)) return false;
    const auto& module = *body.module;
    const auto& owner = module.classes.at(module.owners.at(method.token));
    if (owner.attributes != 0x100181 || owner.generic || owner.enclosing) return false;
    using E = metadata::ElementType;
    const auto sig = metadata::read_method_signature(module.pe, module.tables, method.token);
    const auto& slots = sig.signature.children;
    if (sig.generic_arity || slots.size() != 6 || slots[0].kind != E::Void ||
        slots[1].kind != E::Class || slots[2].kind != E::I4 || slots[3].kind != E::Class ||
        slots[4].kind != E::I4 || slots[5].kind != E::I4 || slots[1].type_token != slots[3].type_token ||
        !core_slot(module, slots[1], "Array", 0x102081) || !core_slot(module, slots[3], "Array", 0x102081))
        return false;
    edge.kind = LinkedKind::CopyBytes;
    edge.signature = {{Kind::Void}, {{Kind::ByteArray}, {Kind::I32}, {Kind::ByteArray}, {Kind::I32}, {Kind::I32}}, false};
    edge.service = &method;
    return true;
}

// Array.Clear inspects a raw method table and clears a native byte range.
// Only SZARRAY U1 enters this adapter. The receiver's bounds are checked
// separately before touching the VM pool. Empty<byte> uses its empty handle.
bool byte_array_service(const LinkedFunction& body, const Method& method, const Bytes& args, LinkedEdge& edge) {
    if ((!body.changes_length() && !body.capacity_setter()) || method.type != "System.Array" ||
        method.flags != 0x96 || method.impl_flags || !method.il_size || !linked_core_module(*body.module))
        return false;
    const auto& module = *body.module;
    const auto& owner = module.classes.at(module.owners.at(method.token));
    if (owner.attributes != 0x102081 || owner.generic || owner.enclosing) return false;
    if (method.name == "Clear" && body.changes_length() && args.empty() && method.parameter_count == 3 &&
        !method.calling_convention) {
        using E = metadata::ElementType;
        const auto sig = metadata::read_method_signature(module.pe, module.tables, method.token);
        const auto& slots = sig.signature.children;
        if (sig.generic_arity || slots.size() != 4 || slots[0].kind != E::Void ||
            slots[1].kind != E::Class || !core_slot(module, slots[1], "Array", 0x102081) ||
            slots[1].type_token != module.owners.at(method.token) || slots[2].kind != E::I4 ||
            slots[3].kind != E::I4) return false;
        edge.kind = LinkedKind::ClearBytes;
        edge.signature = {{}, {{Kind::ByteArray}, {Kind::I32}, {Kind::I32}}, false};
    } else if (method.name == "Empty" && body.capacity_setter() && args == Bytes{0x0a, 1, 5} &&
               !method.parameter_count && method.calling_convention == 0x10 &&
               signature(module.image, method) == Bytes{0x10, 1, 0, 0x1d, 0x1e, 0}) {
        edge.kind = LinkedKind::EmptyBytes;
        edge.signature = {{Kind::ByteArray}, {}, false};
    } else return false;
    edge.service = &method;
    return true;
}

// A nested ThrowX<!!0> closes in the caller's CoreLib scope. A direct call
// from another helper instead gets its scalar from that helper's MethodSpec.
bool range_guard(const Module& module, const Method& method) {
    if (method.type != "System.ArgumentOutOfRangeException" || method.impl_flags || !method.il_size ||
        method.local_count || method.has_sections || method.calling_convention != 0x10 ||
        method.parameter_count != 2 || signature(module.image, method) != Bytes{0x10, 1, 2, 1, 0x1e, 0, 14})
        return false;
    const auto& name = method.name;
    return ((name == "ThrowIfNegative" || name == "ThrowIfNegativeOrZero" || name == "ThrowIfZero") &&
            method.flags == 0x96) ||
           ((name == "ThrowNegative" || name == "ThrowNegativeOrZero" || name == "ThrowZero") &&
            method.flags == 0x91);
}

uint8_t guard_tag(const LinkedFunction& body) {
    const auto& tags = body.slots.parameters;
    return tags.size() == 2 && linked_range_integer(tags[0]) && tags[1] == 14 ? tags[0] : 0;
}

uint8_t number_guard_call(const LinkedFunction& body, const Instruction& ins, const Method& method) {
    if (ins.op != 0x28 || ins.constraint || ins.operand >> 24 != 43 ||
        !range_guard(*body.module, method)) return 0;
    LinkedArguments arguments;
    const auto& caller = *body.function.method;
    if (range_guard(*body.module, caller)) {
        const auto tag = guard_tag(body);
        if (!tag || linked_range_helper(caller.name) != method.name ||
            blob(*body.module, 43, ins.operand & 0xffffffu, 1) != Bytes{0x0a, 1, 0x1e, 0}) return 0;
        arguments.method = {tag};
    } else if (method.flags != 0x96) {
        return 0;
    }
    const auto target = local_scalar_spec(*body.module, caller, ins.operand, arguments);
    if (target.image != &body.module->image || target.method != &method ||
        !target.arguments.declaring.empty() || target.arguments.method.size() != 1 ||
        !target.arguments.enum_types.empty()) return 0;
    const auto tag = target.arguments.method.front();
    return linked_range_integer(tag) ? tag : 0;
}

// The constrained. prefix names the caller's actual, while the MemberRef
// names an interface slot. Rebind both before selecting its MethodImpl.
const Method& number_predicate(const LinkedFunction& body, const Instruction& ins) {
    const auto& module = *body.module;
    const auto& caller = *body.function.method;
    const auto tag = guard_tag(body);
    if (!tag || !linked_core_module(module) || !range_guard(module, caller) ||
        body.slots.parameters != Bytes{tag, 14} || ins.op != 0x28 || ins.operand >> 24 != 10 ||
        ins.constraint >> 24 != 27 || blob(module, 27, ins.constraint & 0xffffffu, 0) != Bytes{0x1e, 0})
        unsupported("invalid constrained numeric guard");
    metadata::TypeNode actual;
    actual.kind = static_cast<metadata::ElementType>(tag);
    metadata::validate_generic_method_constraints(module.pe, module.tables, caller.token, {}, {actual});
    auto declaration = metadata::close_method_spec(module.pe, module.tables, ins.operand, {}, {actual});
    // A local closure has only its source identity. The declaration and the
    // implementing value type must both belong to that very same CoreLib.
    if (declaration.origin.mvid != module.image.mvid || declaration.origin.token != ins.operand ||
        declaration.referenced_type != declaration.declaring_type || !declaration.arguments.empty() ||
        declaration.declaring_arguments.size() != 1 || declaration.declaring_arguments.front().kind != actual.kind)
        unsupported("invalid local numeric declaration");
    declaration.target_mvid = declaration.origin.mvid;
    declaration.target_assembly = module.image.assembly_identity;
    const auto& slot = definition(module.image, declaration.method_token);
    const bool zero = slot.name == "IsZero";
    // ThrowIfNegativeOrZero checks negativity first and short-circuits.
    const auto& code = body.function.code;
    const auto first = std::find_if(code.begin(), code.end(), [](const Instruction& item) {
        return item.op == 0x28 && item.constraint;
    });
    const bool expect_zero = caller.name == "ThrowIfZero" ||
        (caller.name == "ThrowIfNegativeOrZero" && first != code.end() && first->il < ins.il);
    if (!body.range_check() || first == code.end() || zero != expect_zero)
        unsupported("wrong numeric guard predicate");
    if (slot.type != "System.Numerics.INumberBase`1" || (!zero && slot.name != "IsNegative") ||
        signature(module.image, slot) != Bytes{0, 1, 2, 0x13, 0})
        unsupported("invalid constrained numeric slot");
    const auto target = static_interface_target(module, declaration, actual.kind);
    const auto* integer = TimeComparerRequest::integer_name(tag);
    // Unsigned types implement IsNegative explicitly, like IsZero on all four types.
    const bool explicit_slot = zero || (tag & 1);
    const auto expected = explicit_slot ?
        std::string("System.Numerics.INumberBase<") + integer + ">." + slot.name : slot.name;
    if (!target.method || target.image != &module.image || !target.arguments.empty() ||
        target.method->type != integer || target.method->name != expected ||
        target.method->flags != (explicit_slot ? 0x91 : 0x96) || target.method->impl_flags ||
        signature(module.image, *target.method) != Bytes{0, 1, 2, tag})
        unsupported("unsupported constrained numeric target");
    return *target.method;
}

#include "vm/typed/linked_round.inc"
#include "vm/typed/linked_monitor.inc"
#include "vm/typed/linked_monitor_timeout.inc"
#include "vm/typed/linked_monitor_transition.inc"

bool range_thrower_signature(const Module& module, const Method& method, LinkedSignature& result) {
    uint32_t bound = 0;
    if (method.type != "System.ThrowHelper" || method.name != "ThrowArgumentOutOfRange_Range" ||
        method.parameter_count != 4 || !timeout_declaration(module, method, 0x93, 0x10) ||
        !timeout_class(module, module.owners.at(method.token), "System", "ThrowHelper", 0x100180) ||
        !timeout_generic(module, method, bound) || bound) return false;
    const auto sig = signature(module.image, method);
    return sig == Bytes{0x10, 1, 4, 1, 14, 0x1e, 0, 0x1e, 0, 0x1e, 0} && linked_signature(sig, 10, true, result);
}

bool unix_range_call(const LinkedFunction& body, const Instruction& ins, const Method& method) {
    if (!body.unix_time_factory() || ins.op != 0x28 || ins.constraint || ins.operand >> 24 != 43 ||
        method.type != "System.ThrowHelper" || method.name != "ThrowArgumentOutOfRange_Range") return false;
    const auto target = local_scalar_spec(*body.module, *body.function.method, ins.operand, {});
    return target.image == &body.module->image && target.method == &method &&
           target.arguments == LinkedArguments{{}, {10}};
}
#include "vm/typed/linked_current_thread.inc"
#include "vm/typed/linked_thread_state.inc"
#include "vm/typed/linked_thread_schedule.inc"
// Resolve the exact InterfaceImpl + MethodImpl pair. Each caller separately
// validates the interface declaration and the concrete method's signature.
const Method* explicit_box_method(const Module& module, const Method& slot, uint32_t owner) {
    const auto& t = module.tables;
    const auto row = slot.token & 0xffffffu;
    const auto iface = module.owners.at(slot.token);
    const auto rid = owner & 0xffffffu;
    bool declared = false;
    for (uint32_t i = 1; i <= t.count(9); ++i) {
        if (t.get(9, i, 0) != rid || t.get(9, i, 1) != ((iface & 0xffffffu) << 2)) continue;
        if (declared) return nullptr;
        declared = true;
    }
    if (!declared) return nullptr;

    const Method* selected = nullptr;
    for (uint32_t i = 1; i <= t.count(25); ++i) {
        if (t.get(25, i, 0) != rid) continue;
        const auto declaration = t.get(25, i, 2);
        if (declaration & 1u) {
            const auto ref = declaration >> 1;
            if (!ref || ref > t.count(10) || (t.get(10, ref, 0) == ((iface & 0xffffffu) << 3) &&
                t.string(t.get(10, ref, 1)) == slot.name)) return nullptr;
            continue;
        }
        if (declaration >> 1 != row) continue;
        const auto id = t.get(25, i, 1);
        if (selected || (id & 1u) || !(id >> 1) || (id >> 1) > t.count(6)) return nullptr;
        const auto& method = definition(module.image, 0x06000000u | (id >> 1));
        if (module.owners.at(method.token) != owner ||
            signature(module.image, method) != signature(module.image, slot))
            return nullptr;
        selected = &method;
    }
    return selected;
}

#include "vm/typed/linked_convertible.inc"
#include "vm/typed/linked_string_pool.inc"
#include "vm/typed/linked_stream_factory.inc"
#include "vm/typed/linked_stream_work.inc"
#include "vm/typed/linked_stream_apm.inc"

// The admitted BeforeFieldInit graph consists of straight-line value
// construction and writes to each of this definition's readonly slots.
// No callbacks, addresses, thread statics or recursive field reads.
bool decimal_initializer(const LinkedFunction& body) {
    const auto& fn = body.function;
    const auto& module = *body.module;
    const auto& method = *fn.method;
    if (!decimal_owner(body) || method.name != ".cctor" ||
        module.classes.at(fn.owner).initializer != method.token ||
        !timeout_declaration(module, method, 0x1891, 0) || method.parameter_count ||
        signature(module.image, method) != Bytes{0, 0, 1} ||
        !body.arguments.empty() || body.receiver != Type{} || body.borrow ||
        !fn.locals.empty() || fn.signature.instance || fn.signature.result != Type{} ||
        !fn.signature.parameters.empty() || !indirect::equal(fn.signature, body.slots.signature) ||
        !body.slots.parameters.empty() || body.slots.result != 1 ||
        body.slots.readonly_parameters || body.slots.out_parameters ||
        fn.code.empty() || fn.code.back().op != 0x2a) return false;
    const auto& t = module.tables;
    const auto rid = fn.owner & 0xffffffu;
    const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    std::set<uint32_t> fields;
    for (auto row = t.get(2, rid, 4); row < end; ++row) {
        if (!(t.get(4, row, 0) & 0x10u)) continue;
        const auto token = 0x04000000u | row;
        if (fields.size() >= fn.code.size() || !decimal_static_field(module, fn.owner, token)) return false;
        fields.insert(token);
    }
    if (fields.empty()) return false;
    // CoreLib also uses local MethodDefs as attribute constructors. Accept
    // only the literal metadata, never its payload as the value to execute.
    for (uint32_t row = 1; row <= t.count(12); ++row) {
        const auto parent = t.get(12, row, 0);
        if ((parent & 31u) != 1 || !fields.count(0x04000000u | (parent >> 5))) continue;
        const auto ctor = t.get(12, row, 1);
        if ((ctor & 7u) != 2 || !(ctor >> 3) || (ctor >> 3) > module.image.methods.size()) return false;
        const auto& attribute = module.image.methods[(ctor >> 3) - 1];
        if (attribute.type != "System.Runtime.CompilerServices.DecimalConstantAttribute" ||
            attribute.name != ".ctor") return false;
    }
    for (const auto& ins : fn.code) {
        if (ins.constraint || ins.is_volatile || ins.tail || ins.read_only || ins.alignment) return false;
        if (ins.op == 0 || (ins.op >= 0x15 && ins.op <= 0x20) ||
            (ins.op == 0x2a && &ins == &fn.code.back())) continue;
        if (ins.op == 0x80 && fields.erase(ins.operand)) continue;
        if (ins.op != 0x73 || ins.operand >> 24 != 6) return false;
        const auto& target = definition(module.image, ins.operand);
        if (target.name != ".ctor" || target.flags != 0x1886 ||
            module.owners.at(ins.operand) != fn.owner ||
            (target.parameter_count != 1 && target.parameter_count != 5)) return false;
    }
    return fields.empty();
}

bool integer_reader(const Method& method) {
    return ((method.type == "System.Int32" || method.type == "System.Int64" ||
             method.type == "System.UInt32" || method.type == "System.UInt64") && method.name == "CompareTo") ||
           ((method.type == "System.Int64" || method.type == "System.UInt64") && method.name == "GetHashCode");
}

Type integer_receiver(const Method& method) {
    if (method.type == "System.UInt32") return linked_u4_address;
    if (method.type == "System.UInt64") return {Kind::NativeAddress, 11};
    return method.type == "System.Int64" ? Type{Kind::NativeAddress, 10} : Type{Kind::ByRef};
}

bool integer_reader_signature(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.type == "System.UInt32" || method.type == "System.UInt64") {
        const bool wide = method.type == "System.UInt64";
        const uint8_t tag = wide ? 11 : 9;
        const linked_time::Projection field{method.type, wide ? Kind::I64 : Kind::I32, Kind::Void,
            0x102109, "m_value", 0x21, tag, LinkedField::None};
        if (wide && method.name == "GetHashCode") {
            if (!timeout_declaration(module, method, 0xc6, 0x20) || method.parameter_count ||
                signature(module.image, method) != Bytes{0x20, 0, 8} ||
                !linked_time::storage(module, module.owners.at(method.token), field)) return false;
            result = {{{Kind::I32}, {}, true}, 8, {}};
            return true;
        }
        if (method.name != "CompareTo" || !timeout_declaration(module, method, 0x1e6, 0x20) ||
            method.parameter_count != 1 || signature(module.image, method) != Bytes{0x20, 1, 8, tag} ||
            !linked_time::storage(module, module.owners.at(method.token), field)) return false;
        result = {{{Kind::I32}, {{field.value}}, true}, 8, {tag}};
        return true;
    }
    if (method.name != "GetHashCode") return timeout_compare(module, method, result);
    constexpr linked_time::Projection word{"System.Int64", Kind::I64, Kind::Void,
        0x102109, "m_value", 0x21, 10, LinkedField::None};
    if (method.type != word.owner || !timeout_declaration(module, method, 0xc6, 0x20) ||
        method.parameter_count || signature(module.image, method) != Bytes{0x20, 0, 8} ||
        !linked_time::storage(module, module.owners.at(method.token), word)) return false;
    result = {{{Kind::I32}, {}, true}, 8, {}};
    return true;
}

#include "vm/typed/linked_string_guard.inc"

bool service(LinkedEdge& edge, const Method& method, uint32_t op, const Bytes& sig,
             const Bytes& args, const Method& caller) {
    const auto& type = method.type;
    const auto& name = method.name;
    // A changed implementation contract must never be treated as a service.
    const auto check = [&](uint16_t attributes, uint16_t implementation = 0) {
        if (!method.il_size || method.flags != attributes || method.impl_flags != implementation)
            unsupported("invalid CoreLib service definition");
    };
    if (op == 0x73 && name == ".ctor" && args.empty() &&
        ((caller.type == null_argument && caller.name == "Throw" && type == null_argument &&
          sig == Bytes{0x20, 1, 1, 14}) ||
         (caller.type == "System.Text.Json.ThrowHelper" && caller.name == "GetInvalidOperationException" &&
          type == "System.InvalidOperationException" && sig == Bytes{0x20, 1, 1, 14}) ||
         (((caller.type == "System.Text.Json.ThrowHelper" && caller.name == "ThrowFormatException") ||
           (caller.type == "System.ThrowHelper" && caller.name == "ThrowFormatException_BadFormatSpecifier")) &&
          type == "System.FormatException" && sig == Bytes{0x20, 1, 1, 14}) ||
         (((caller.type == monitor_type && caller.name == "ThrowLockTakenException") ||
           (caller.type == "System.DateTime" && caller.name == "ThrowInvalidKind") ||
           rounding::enum_helper(caller)) &&
          type == "System.ArgumentException" && sig == Bytes{0x20, 2, 1, 14, 14}))) {
        check(0x1886);
        edge.kind = LinkedKind::Construct;
        edge.signature.result = {Kind::Exception};
        edge.signature.parameters.assign(sig[1], Type{Kind::String});
        edge.exception = exception_reason(type);
    } else if (op == 0x73 && (type == "System.IndexOutOfRangeException" || type == "System.ArgumentOutOfRangeException" ||
                              type == "System.OverflowException" || type == "System.DivideByZeroException" ||
                              (type == "System.ArgumentException" && caller.type == "System.Text.Rune" &&
                               caller.name == "System.IComparable.CompareTo")) &&
        name == ".ctor" &&
        sig == Bytes{0x20, 0, 1} && args.empty()) {
        check(0x1886);
        edge.kind = LinkedKind::Construct;
        edge.signature = {{Kind::Exception}, {}, false};
        edge.exception = exception_reason(type);
    } else if (op == 0x73 && type == "System.ArgumentOutOfRangeException" && name == ".ctor" &&
               sig == Bytes{0x20, 3, 1, 14, 28, 14} && args.empty()) {
        check(0x1886);
        edge.kind = LinkedKind::Construct;
        edge.signature = {{Kind::Exception}, {{Kind::String}, {Kind::Object}, {Kind::String}}, false};
        edge.exception = exception_reason(type);
    } else if (op == 0x73 && (type == "System.ObjectDisposedException" || type == "System.ArgumentException" ||
                             type == "System.ArgumentOutOfRangeException") && name == ".ctor" &&
               sig == Bytes{0x20, 2, 1, 14, 14} && args.empty()) {
        check(0x1886);
        edge.kind = LinkedKind::Construct;
        edge.signature = {{Kind::Exception}, {{Kind::String}, {Kind::String}}, false};
        edge.exception = exception_reason(type);
    } else if (op == 0x73) {
        if (name != ".ctor" || sig != Bytes{0x20, 1, 1, 14} ||
            (type != "System.ArgumentException" && type != "System.OverflowException" &&
             type != "System.ArithmeticException" && type != "System.ArgumentNullException" &&
             !(type == "System.InvalidCastException" && caller.name.find(convertible::prefix) == 0) &&
             type != "System.ArgumentOutOfRangeException" && type != "System.IO.IOException" && type != "System.NotSupportedException") || !args.empty())
            unsupported("unsupported foreign constructor");
        check(0x1886); // public instance constructor
        edge.kind = LinkedKind::Construct;
        edge.signature = {{Kind::Exception}, {{Kind::String}}, false};
        edge.exception = exception_reason(type);
    } else if (!(method.flags & 0x10u)) {
        unsupported("unsupported foreign instance method");
    } else if (type == "System.Runtime.CompilerServices.Unsafe" && name == "BitCast" &&
               sig == Bytes{0x10, 2, 1, 0x1e, 1, 0x1e, 0}) {
        check(0x0096, 0x0100); // public static, AggressiveInlining
        if (args.size() != 4 || args[0] != 0x0a || args[1] != 2)
            unsupported("invalid bitcast instantiation");
        const auto width = [](uint8_t tag) {
            if (tag == 8 || tag == 9 || tag == 12) return 4;
            if (tag == 10 || tag == 11 || tag == 13) return 8;
            return 0;
        };
        LinkedSignature cast;
        if (!width(args[2]) || width(args[2]) != width(args[3]) ||
            !linked_signature({0, 1, args[3], args[2]}, 0, false, cast))
            unsupported("invalid bitcast width");
        edge.kind = LinkedKind::BitCast;
        edge.signature = cast.signature;
    } else if (!args.empty()) {
        return false;
    } else if (((type == "System.Runtime.Intrinsics.Vector128" && name == "get_IsHardwareAccelerated") ||
                ((type == "System.Runtime.Intrinsics.X86.Bmi1" ||
                  type == "System.Runtime.Intrinsics.X86.Bmi1+X64" ||
                  type == "System.Runtime.Intrinsics.X86.Bmi2+X64" ||
                  type == "System.Runtime.Intrinsics.X86.Lzcnt" ||
                  type == "System.Runtime.Intrinsics.X86.Lzcnt+X64" ||
                  type == "System.Runtime.Intrinsics.X86.X86Base" ||
                  type == "System.Runtime.Intrinsics.X86.X86Base+X64" ||
                  type == "System.Runtime.Intrinsics.X86.Popcnt" ||
                  type == "System.Runtime.Intrinsics.X86.Popcnt+X64") && name == "get_IsSupported")) &&
               sig == Bytes{0, 0, 2}) {
        check(0x0896); // public static property getter
        edge.kind = LinkedKind::Capability;
    } else if (type == "System.SR" && name == "GetResourceString" && sig == Bytes{0, 1, 14, 14}) {
        check(0x0093); // assembly static
        edge.kind = LinkedKind::Resource;
        edge.signature = {{Kind::String}, {{Kind::String}}, false};
    } else if (type == "System.SR" && name == "Format" && caller.type == range_type &&
               (caller.name == "ThrowLess" || caller.name == "ThrowGreater" ||
                caller.name == "ThrowLessEqual" || caller.name == "ThrowGreaterEqual" ||
                caller.name == "ThrowEqual" || caller.name == "ThrowNotEqual") &&
               sig == Bytes{0, 4, 14, 14, 28, 28, 28}) {
        check(0x0093);
        edge.kind = LinkedKind::Format;
        edge.signature = {{Kind::String}, {{Kind::String}, {Kind::Object}, {Kind::Object}, {Kind::Object}}, false};
    } else if (type == "System.SR" && name == "Format" && sig == Bytes{0, 2, 14, 14, 28}) {
        check(0x0093);
        edge.kind = LinkedKind::Format;
        edge.signature = {{Kind::String}, {{Kind::String}, {Kind::Object}}, false};
    } else if (type == "System.SR" && name == "Format" && sig == Bytes{0, 3, 14, 14, 28, 28}) {
        check(0x0093);
        edge.kind = LinkedKind::Format;
        edge.signature = {{Kind::String}, {{Kind::String}, {Kind::Object}, {Kind::Object}}, false};
    } else {
        return false;
    }
    edge.service = &method;
    return true;
}

bool unsigned_reference(const MemberIdentity& ref) {
    return ref.assembly.find(", PublicKeyToken=null, ") != std::string::npos;
}

#include "vm/typed/linked_utf8_parser.inc"
#include "vm/typed/linked_json_calls.inc"
#include "vm/typed/linked_wide_int.inc"

// linked_rune_signature has already checked the OperationStatus and Rune
// definitions in the same CoreLib image.
std::vector<Type> rune_reverse_locals() {
    return {{Kind::I32}, {Kind::I32, 9}, {Kind::I32}, {Kind::Rune}, {Kind::I32}, {Kind::I32}};
}

bool thread_id_reader(const Module& module, const Method& method) {
    return method.type == "System.Threading.Thread" && method.name == "get_ManagedThreadId" &&
           method.flags == 0x886 && !method.impl_flags && method.calling_convention == 0x20 &&
           !method.parameter_count && method.il_size && !method.local_count && !method.local_signature &&
           !method.has_sections && signature(module.image, method) == Bytes{0x20, 0, 8};
}

// CoreLib exposes a managed AppDomain wrapper and an IL-free Environment
// accessor. Only the latter crosses the runtime boundary.
bool thread_id_call(const LinkedFunction& body, const Instruction& ins, const Method& method) {
    const auto& caller = *body.function.method;
    return ins.op == 0x28 && !ins.constraint && !ins.tail && ins.operand == method.token &&
           caller.type == "System.AppDomain" && caller.name == "GetCurrentThreadId" &&
           caller.flags == 0x96 && linked_static_body(caller) && body.arguments.empty() &&
           signature(body.module->image, caller) == Bytes{0, 0, 8} &&
           method.type == "System.Environment" && method.name == "get_CurrentManagedThreadId" &&
           method.flags == 0x0896 && method.impl_flags == 0x1000 && !method.calling_convention &&
           !method.parameter_count && !method.rva && !method.il_size && !method.body_size &&
           !method.local_signature && !method.has_sections &&
           signature(body.module->image, method) == Bytes{0, 0, 8};
}

class Builder {
    struct BindingSite {
        uint32_t il = UINT32_MAX; // Handler preparation has no instruction of its own.
        bool platform = false;
    };

public:
    Builder(LinkedModules& modules, std::deque<LinkedFunction>& functions, size_t& bytes)
        : modules_(modules), functions_(functions), bytes_(bytes) {}

    size_t build(const LinkedTarget& root, const LinkedSpanBorrow* borrow, Type qualifier,
                 bool direct_operator = false) {
        const bool span = borrow &&
            root.method->type == (borrow->writable() ? "System.Span`1" : "System.ReadOnlySpan`1") &&
            (root.method->name == "get_Item" || root.method->name == "get_Length" ||
             root.method->name == "get_IsEmpty" || root.method->name == "Slice" ||
             (root.method->name == ".ctor" && root.method->parameter_count == 1)) &&
            is_core(modules_.checked(*root.image, *root.method));
        if (borrow && !span) unsupported("invalid linked span root");
        if (root.method->type == range_type && !linked_range_helper(root.method->name).empty() &&
            is_core(modules_.checked(*root.image, *root.method))) {
            if (borrow || direct_operator || qualifier != Type{} || root.method->flags != 0x96 ||
                !root.arguments.declaring.empty() || !root.arguments.enum_types.empty() ||
                root.arguments.method.size() != 1)
                unsupported("invalid public range guard");
            add(*root.image, *root.method, root.arguments.method.front(), false);
        } else {
            add(*root.image, *root.method, 0, span, span, root.arguments, borrow, direct_operator);
        }
        auto& entry = functions_.front();
        if (qualifier != Type{}) {
            // An inherited MemberRef still restricts the caller's receiver.
            if (!entry.calendar_receiver() || qualifier.kind != Kind::CalendarReference ||
                qualifier.token == calendars::Base || qualifier.token >= calendars::Count ||
                !entry.module->assignable(entry.receiver, qualifier))
                unsupported("invalid inherited calendar qualifier");
            entry.receiver = qualifier;
        }
        if (entry.calendar_algorithm_slot() || (entry.calendar_receiver() && entry.time_parameter()))
            calendar_slot(entry);
        return finish();
    }

    size_t build_stream(const Module& module, const Method& method, StreamRoute route) {
        stream_route_ = route;
        add(module.image, method, 0, false);
        return finish();
    }

    size_t build_boxed(const Module& source, uint32_t member, const MemberIdentity& ref) {
        for (const auto& target : convertible::overrides(modules_, source, member, ref))
            add(*target.image, *target.method, 0, true);
        return finish();
    }

private:
    size_t finish() {
        // Iterative discovery also bounds native stack usage for recursive IL.
        for (size_t i = 0; i < functions_.size(); ++i) {
            auto& body = functions_[i];
            BindingSite site;
            try {
                prepare(body, arguments_[i], site);
            } catch (const ParseError& e) {
                // Until the body has an instruction to blame, report the
                // initiating call. Do the same for platform service bindings.
                // A nested managed reference has its own caller and IL site.
                if (site.il == UINT32_MAX || is_core(*body.module) || site.platform) throw;
                throw ir::Error{e.status == 4 ? 5 : e.status, body.function.method->token,
                                site.il, e.reason, body.function.origin};
            } catch (ir::Error& e) {
                if (!e.image) e.image = body.function.origin;
                throw;
            }
        }
        size_t retained = 0;
        for (auto& body : functions_) {
            for (const auto& nested : body.scope.linked_calls) {
                if (nested.second->frame_bytes() > frame_map_limit - retained)
                    throw ParseError{7, 0, "nested linked frame map limit"};
                retained += nested.second->frame_bytes();
            }
            auto map = verify_linked_frame(body);
            if (map->storage_bytes() > frame_map_limit - retained)
                throw ParseError{7, 0, "linked frame map limit"};
            retained += map->storage_bytes();
            body.function.frame_map = std::move(map);
        }
        return retained;
    }

    // Seal all implementations of the projected Calendar slot in this graph.
    // MethodImpl and newslot may change dispatch independently of a matching
    // name and signature. The supported overrides are ordinary reuses only.
    void calendar_slot(const LinkedFunction& slot) {
        const auto& module = *slot.module;
        const auto& tables = module.tables;
        const auto& method = *slot.function.method;
        const auto shape = signature(module.image, method);
        std::array<uint32_t, calendars::Count> rows{};
        for (uint32_t row = 1; row <= tables.count(2); ++row) {
            if (tables.string(tables.get(2, row, 2)) != "System.Globalization") continue;
            const auto name = tables.string(tables.get(2, row, 1));
            for (uint32_t i = 0; i < calendars::Count; ++i) {
                if (name != calendars::names[i]) continue;
                if (rows[i]) unsupported("ambiguous calendar type");
                rows[i] = row;
            }
        }
        if ((0x02000000u | rows[calendars::Base]) != slot.function.owner ||
            std::find(rows.begin(), rows.end(), 0u) != rows.end())
            unsupported("missing calendar slot owner");
        for (uint32_t row = 1; row <= tables.count(25); ++row)
            if (std::find(rows.begin(), rows.end(), tables.get(25, row, 0)) != rows.end())
                unsupported("unsupported calendar MethodImpl");
        for (uint32_t i = 1; i < calendars::Count; ++i) {
            const auto row = rows[i];
            const auto lunar = calendars::lunisolar(i);
            const auto parent = lunar ? calendars::EastAsian : calendars::Base;
            // All supported concrete types inherit the clock methods unchanged.
            const auto inherited = !slot.calendar_algorithm_slot() || lunar;
            const auto& owner = module.classes.at(0x02000000u | row);
            if (owner.base != (0x02000000u | rows[parent]) || owner.generic || owner.enclosing ||
                (owner.attributes & 0xa7u) != (i == calendars::EastAsian ? 0x81u : 1u))
                unsupported("invalid calendar hierarchy");
            const auto end = row == tables.count(2) ? tables.count(6) + 1 : tables.get(2, row + 1, 5);
            const Method* selected = nullptr;
            for (auto rid = tables.get(2, row, 5); rid < end; ++rid) {
                const auto& candidate = definition(module.image, 0x06000000u | rid);
                if (candidate.name != method.name || signature(module.image, candidate) != shape) continue;
                if (selected || inherited || calendars::identity(candidate.type) != i)
                    unsupported("invalid calendar slot reuse");
                selected = &candidate;
            }
            if (inherited) continue;
            if (!selected) unsupported("missing calendar override");
            const auto* target = add(module.image, *selected, 0, false);
            if (target->receiver != Type{Kind::CalendarReference, i})
                unsupported("invalid calendar override");
        }
    }

    const LinkedFunction* add(const Image& image, const Method& method, uint8_t argument, bool internal,
                              bool closed_span = false, const LinkedArguments& closed = {},
                              const LinkedSpanBorrow* borrow = nullptr, bool direct_operator = false,
                              LinkedEnum named = {}) {
        // A generic declaring type is legal only through a closed TypeSpec.
        // Check the route before interning so an earlier edge cannot confer access.
        const auto& module = modules_.checked(image, method);
        const bool core = is_core(module);
        if (closed_span != (core && (method.type == "System.ReadOnlySpan`1" || method.type == "System.Span`1")))
            unsupported("expected a closed span receiver");
        const auto integer_tuple = linked_integer_tuple_tag(closed.declaring);
        const bool tuple_root = integer_tuple && core && !internal && !argument && functions_.empty() &&
            method.type == "System.ValueTuple`2" && method.name == ".ctor" && closed.method.empty();
        if ((core && !tuple_root && !closed.enum_types.empty()) || !valid_enum_slots(modules_, closed))
            unsupported("invalid enum closure");
        const auto view = borrow ? borrow->view : Type{};
        const bool helper_enum = core && rounding::enum_helper(method);
        if (helper_enum != (named.image != nullptr) ||
            (helper_enum && (!internal || argument != 8 || named.image != &image || !closed.empty() ||
                             !rounding::midpoint(module, named.token)))) unsupported("invalid closed enum helper");
        const auto key = std::make_tuple(&method, argument, closed.declaring, closed.method,
                                         helper_enum ? std::vector<LinkedEnum>{named} : closed.enum_types,
                                         view.kind, view.token);
        const auto found = visited_.find(key);
        if (found != visited_.end()) return found->second;
        if (functions_.size() == 256 || method.il_size > 4096 || bytes_ + method.il_size > 1024 * 1024)
            throw ParseError{7, 0, "typed dependency graph limit"};
        const bool constructor = internal && !argument && method.name == ".ctor";
        if (uint64_t{method.max_stack} + method.local_count + method.parameter_count + 1 > 65536)
            throw ParseError{7, 0, "external register limit"};
        functions_.emplace_back();
        auto& body = functions_.back();
        body.stream_route = stream_route_;
        const bool character = core && !argument && !internal && functions_.size() == 1 &&
            char_signature(module, method, body.slots);
        const bool json = !core && !argument && closed.empty() &&
            ((!internal && functions_.size() == 1) ||
             (internal && (functions_.front().json_capture() || functions_.front().reader_ctor() ||
                           functions_.front().reader_iteration()))) &&
            json_signature(module, method, modules_, body.slots, body.receiver);
        const bool text = !argument &&
            ((core && string_method_signature(module, method, body.slots)) ||
             (core && closed.empty() && (internal || method.flags == 0x96) &&
              string_guard_signature(module, method, body.slots)) ||
             (!core && xml_literal_result(module, method) &&
              linked_signature(signature(image, method), 0, true, body.slots)));
        const bool time = core && !argument && closed.empty() &&
            linked_time::time_method(module, method, internal, body.slots);
        const bool conversion = core && !argument && closed.empty() &&
            (linked_time::conversion_method(module, method, internal, body.slots) ||
             (internal && timeout_conversion(module, method, body.slots)));
        const bool time_static = core && !argument && closed.empty() &&
            linked_time::static_method(module, method, internal, body.slots);
        const bool factory = core && internal && !argument && closed.empty() &&
            linked_time::date_factory(module, method, body.slots);
        const bool sincos = core && !argument && closed.empty() &&
                            linked_time::sincos_method(module, method, body.slots);
        const bool div_rem = core && internal && !argument && closed.empty() &&
            linked_time::div_rem(module, method, body.slots);
        const bool tuple = core && !argument && (constructor || tuple_root) && closed.method.empty() &&
            linked_time::tuple_method(module, method, closed.declaring, body.slots);
        const bool builder = core && !argument && !internal && functions_.size() == 1 &&
            builder_signature(module, method, body.slots);
        const bool floating = core && closed.empty() && (!argument || helper_enum) &&
            rounding::project(module, method, body.slots);
        if (helper_enum) body.enum_slots.push_back({1, named});
        const bool sync = core && !argument && closed.empty() && !closed_span &&
            ((!internal && functions_.size() == 1 && method.name == "Synchronized") ||
             (constructor && functions_.front().sync_factory())) &&
            sync_factory_signature(module, method, body.slots);
        const bool initializer = core && internal && !argument && !sync && closed.empty() &&
            exception_init_signature(module, method, body.slots);
        const bool indexed = core && !argument && indexed_char_signature(module, method, body.slots);
        const bool rune = core && !argument && linked_rune_signature(module, method, body.slots);
        const uint8_t reader = method.name == "GetUnicodeCategory" ? 0x11 :
            linked_char_numeric_tag(method.type, method.name);
        const bool unicode = core && !internal && !argument && reader &&
            linked_span_signature(module, method, body.slots) && body.slots.result == reader;
        const bool helper = core && internal && !argument && argument_helper_signature(module, method, body.slots);
        const bool stream = core && !argument && closed.empty() &&
            (internal ? method.name == "EnsureNotClosed" || method.name == "SeekCore" ||
                        method.name == "EnsureWriteable" || method.name == "EnsureCapacity" ||
                        method.name == "set_Capacity" || method.name == "get_CanWrite" ||
                        method.name == "GetCopyBufferSize" || method.name == "Write" ||
                        method.name == "ReadAtLeastCore" || method.name == "Read" ||
                        method.name == "ReadAsync" || method.name == "WriteAsync" ||
                        method.name == "ReadByte" || method.name == "WriteByte" ||
                        method.name == "Flush" || method.name == "FlushAsync" ||
                        method.name == "CopyTo" || method.name == "CopyToAsync" || method.name == "get_CanSeek" ||
                        method.name == "get_CanRead" || method.name == "get_Position" || method.name == "InternalEmulateRead" ||
                        method.name == "get_Length" || method.name == "get_Capacity" :
                        functions_.size() == 1 && stream_result(method.name)) &&
            stream_signature(module, method, body.slots);
        const bool buffer = core && internal && !argument && closed.empty() &&
            (buffer_helper(module, method, body.slots) || runtime_comparison(module, method, body.slots) ||
             (method.name == "ValidateCopyToArguments" && stream_base_signature(module, method, body.slots)));
        const bool span = internal &&
            ((!argument && (core ? linked_span_signature(module, method, body.slots) :
                                    linked_external_bytes(module, method, modules_, body.slots))) ||
             (core && argument == 5 && linked_byte_reference_signature(module, method, body.slots)));
        const auto& owner = module.classes.at(module.owners.at(method.token));
        Type state_receiver;
        LinkedSignature state_slots;
        const bool state_reader = core && !argument && !closed_span && closed.empty() &&
            (internal ? functions_.front().thread_alive() : functions_.size() == 1 &&
                method.type == "System.Threading.Thread" && method.name == "get_IsAlive") &&
            thread_state_signature(module, method, state_slots, state_receiver);
        const bool thread = core && !argument && !internal && functions_.size() == 1 && closed.empty() &&
            !closed_span && thread_id_reader(module, method);
        const bool current = core && !argument && !closed_span && closed.empty() &&
            (internal ? functions_.front().current_thread() : functions_.size() == 1) &&
            current_thread_method(module, method, internal);
        const bool list = core && functions_.size() == 1 && !argument && !internal && !closed_span &&
            closed.declaring == Bytes{8} && closed.method.empty() && linked_list_reader(module, method);
        const auto calendar = core && !argument && !internal && closed.empty() && !closed_span &&
            (functions_.size() == 1 || functions_.front().calendar_algorithm_slot()) ?
            calendar_method(module, method, body.slots) : Type{};
        const bool order = core && !argument && !closed_span && !closed.empty() &&
            ((!internal && functions_.size() == 1) ||
             (internal && functions_.size() > 1 && native_order_frame(functions_.front()) &&
              functions_.front().function.method->name == "ClampNative" && method.name != "ClampNative" &&
              closed == functions_.front().arguments)) && native_order_body(module, method, closed);
        const bool boxed = core && internal && !argument && closed.empty() && !closed_span &&
            convertible::implementation(module, method, body.slots);
        const bool monitor = core && method.type == monitor_type;
        const bool string_handle = core && constructor && closed.empty() && functions_.front().string_pool_call() &&
            string_handle_signature(module, method, body.slots);
        Type task_receiver;
        std::vector<Type> task_locals;
        const bool work = core && internal && !argument && closed.empty() &&
            (functions_.front().synchronized_flush() || functions_.front().synchronized_buffer()) &&
            stream_work::worker(module, method, body.slots, task_receiver);
        const bool apm = core && internal && closed.empty() && functions_.front().synchronized_buffer() &&
            (argument == 8u || argument == 0x11u) &&
            stream_apm::worker(module, method, argument == 8u, body.slots, task_receiver, task_locals);
        const bool task = work || apm || (core && internal && closed.empty() && functions_.front().task_stream() &&
            stream_async::helper(module, method, body.slots, task_receiver, task_locals));
        const bool integer = core && integer_reader(method);
        const bool empty_span = core && internal && closed_span && !argument && !borrow &&
            closed.declaring == Bytes{5} && closed.method.empty() &&
            functions_.front().reader_ctor() && json_span_signature(module, method);
        std::vector<Type> parser_locals;
        uint32_t parser_span = 0;
        const bool parser = core && !argument && !closed_span &&
            (internal || (functions_.size() == 1 && method.type == "System.Buffers.Text.Utf8Parser" &&
                          method.name == "TryParse")) &&
            utf8_signature(module, method, body.slots, parser_locals, parser_span, closed);
        const bool json_integer = !core && internal && !argument && closed.empty() &&
            (functions_.front().reader_integer() || functions_.front().reader_try_integer()) &&
            json_integer_core(module, method, body.slots);
        const bool json_test = !core && internal && !argument && closed.empty() &&
            functions_.front().reader_text() && json_string_test_signature(module, method, body.slots);
        const bool json_error = !core && internal && !argument && closed.empty() &&
            (functions_.front().reader_ctor() || functions_.front().json_depth_setter() ||
             functions_.front().reader_mutates() || functions_.front().reader_boolean() ||
             functions_.front().reader_integer() || functions_.front().reader_value_buffer() ||
             functions_.front().reader_text() || functions_.front().reader_copy()) &&
            json_error_shape(module, method, body.slots);
        Type wide_int_recv{};
        std::vector<Type> wide_int_locals;
        const bool time_int128 = core && internal && (time || time_static) &&
            functions_.front().function.origin == &image && functions_.front().function.method &&
            functions_.front().function.method->type == "System.TimeSpan";
        const bool wide_int_span_body = core && internal && closed_span && !argument && !borrow &&
            closed.declaring == Bytes{linked_wide_span_tag} && closed.method.empty() &&
            linked_wide_int::span_method_signature(module, method, body.slots, wide_int_recv);
        const bool wide_int_tuple_body = core && constructor && !argument && !closed_span &&
            closed.declaring.size() == 2 && closed.method.empty() &&
            closed.declaring[0] == closed.declaring[1] &&
            (closed.declaring[0] == linked_int128_tag || closed.declaring[0] == linked_uint128_tag) &&
            linked_wide_int::tuple_ctor_signature(module, method, closed.declaring[0], body.slots, wide_int_recv);
        const bool wide_int_minmax_body = core && internal && !closed_span && closed.empty() &&
            (argument == linked_int128_tag || argument == linked_uint128_tag) &&
            linked_wide_int::min_max_signature(module, method, argument, body.slots);
        const bool wide_int_hash_body = core && internal && !argument && !closed_span &&
            closed.declaring.empty() && closed.method == Bytes{11, 11} &&
            linked_wide_int::hash_combine_signature(module, method, body.slots, wide_int_locals);
        const bool wide_int_core_body = core && !time_int128 && !direct_operator && !argument &&
            !closed_span && closed.empty() &&
            linked_wide_int::wide_int_signature(module, method, internal, body.slots, wide_int_recv, wide_int_locals);
        const bool wide_int_body = wide_int_span_body || wide_int_tuple_body || wide_int_minmax_body ||
                                   wide_int_hash_body || wide_int_core_body;
        if (apm) {
            if (argument != 8u && argument != 0x11u)
                unsupported("invalid stream APM specialization");
        } else if (task) {
            if (argument != (method.calling_convention == 0x10 ? 8u : 0u))
                unsupported("invalid stream completion specialization");
        } else if (wide_int_body) {
            body.arguments = closed;
        } else if (core && wide_owner(method.type) && !time_int128) {
            // A duration graph already checked its signed dependencies via
            // int128_method. Other roots still need the operator projection.
            // A private root requires its resolved interface declaration. A
            // dependency can only be a same-owner method in this operator graph.
            const auto& root = functions_.front().function;
            const bool nested = internal && root.method && root.origin == &image &&
                root.owner == module.owners.at(method.token);
            if ((!direct_operator && !nested) || argument || !closed.empty() || closed_span ||
                !wide_order_signature(module, method, body.slots))
                unsupported("invalid linked wide integer operator");
        } else if (method.name == ".cctor") {
            if (!core || !internal || !closed.empty() || argument || closed_span ||
                method.type != "System.Decimal" || owner.initializer != method.token)
                unsupported("invalid linked static initializer");
            body.slots = {{{}, {}, false}, 1, {}};
        } else if (core && method.type == "System.ThrowHelper" && method.name == "ThrowArgumentOutOfRange_Range") {
            if (!internal || argument != 10 || !closed.empty() || closed_span ||
                !range_thrower_signature(module, method, body.slots))
                unsupported("invalid signed range helper");
        } else if (core && (range_guard(module, method) || timeout_candidate(method))) {
            if ((!internal && method.flags != 0x96) || !closed.empty() || closed_span ||
                !(timeout_candidate(method) ? timeout_guard(module, method, argument, body.slots) :
                  number_guard_signature(module, method, argument, body.slots)))
                unsupported("invalid CoreLib range guard");
        } else if (integer) {
            if (!internal || !closed.empty() || closed_span || argument ||
                !integer_reader_signature(module, method, body.slots))
                unsupported("invalid CoreLib integer helper");
        } else if (empty_span) {
            body.arguments = closed;
            body.slots = {{{Kind::ReadOnlyByteSpan}, {}, false}, 0x15, {}};
        } else if (parser) {
            body.arguments = closed;
        } else if (json_error || json_integer || json_test) {
            if (!linked_static_body(method)) unsupported("invalid JSON argument helper");
        } else if (monitor) {
            if (!closed.empty() || argument || closed_span ||
                !monitor_signature(module, method, !internal, body.slots))
                unsupported("invalid CoreLib Monitor wrapper");
        } else if (tuple) {
            // Rebuild the exact two argument trees in the defining module.
            // Nested mixed fields use the same verified ValueTuple TypeDef.
            std::vector<metadata::TypeNode> fields;
            for (const auto tag : closed.declaring) {
                metadata::TypeNode field{};
                if (metadata::record_shape::is_tuple(tag)) {
                    field.kind = metadata::ElementType::GenericInst;
                    field.children.resize(3);
                    field.children.front().kind = metadata::ElementType::ValueType;
                    field.children.front().type_token = module.owners.at(method.token);
                    for (size_t i = 0; i < 2; ++i)
                        field.children[i + 1].kind = static_cast<metadata::ElementType>(
                            metadata::record_shape::tuple_element(tag, i));
                } else field.kind = static_cast<metadata::ElementType>(tag);
                fields.push_back(std::move(field));
            }
            metadata::validate_generic_method_constraints(module.pe, module.tables, method.token, fields, {});
            body.arguments = closed;
        } else if (state_reader) {
            body.slots = state_slots;
        } else if (current) {
            body.slots = {{current_thread_type, {}, false}, 0x12, {}};
        } else if (core && method.type == "System.Threading.Thread" &&
                   (method.name == "Yield" || method.name == "Sleep" ||
                    method.name == "SpinWait" || method.name == "LongSpinWait")) {
            if (!closed.empty() || argument || closed_span || (!internal && method.name == "LongSpinWait") ||
                (internal ? !functions_.front().thread_schedule() : functions_.size() != 1) ||
                !thread_schedule_signature(module, method, body.slots))
                unsupported("invalid Thread scheduler wrapper");
        } else if (thread) {
            body.slots = {{{Kind::I32}, {}, true}, 8, {}};
        } else if (list || calendar != Type{}) {
            if (list) body.slots = {{{Kind::I32}, {}, true}, 8, {}};
            body.arguments = closed;
        } else if (closed_span && !closed.empty()) {
            const bool rune_span = borrow && borrow == linked_rune_span_borrow(functions_.front().rune_span_kind());
            const auto& entry = functions_.front();
            const bool unsigned64 = entry.utf8_tag() == 11 || entry.reader_integer() == 11 ||
                                    entry.reader_try_integer() == 11;
            const bool nested_bytes = borrow && borrow->view == Type{Kind::ReadOnlyByteSpan} &&
                (entry.reader_iteration() || entry.utf8_parser()) &&
                (method.name == "get_Length" || method.name == "get_Item" ||
                 (entry.reader_text() && method.name == "Slice") ||
                 (unsigned64 && method.name == "get_IsEmpty"));
            if (!span || (functions_.size() != 1 && !constructor && !rune_span && !nested_bytes) ||
                !borrow || !closed.method.empty() ||
                closed.declaring != Bytes{borrow->tag})
                unsupported("invalid linked span instance");
            body.borrow = borrow;
            body.arguments = closed;
        } else if (!closed.empty()) {
            if (argument || (core && !order) || owner.generic != !closed.declaring.empty() ||
                (!linked_closed_signature(module, modules_, signature(image, method), closed,
                                          body.slots, body.enum_slots) &&
                 !linked_integer_method(module, method, closed, body.slots)))
                unsupported("unsupported closed dependency signature");
            body.arguments = closed;
        } else if ((closed_span && !span) || (owner.generic && !closed_span) ||
            (!boxed && !sync && !string_handle && !time && !conversion && !time_static && !factory && !div_rem && !sincos && !json &&
             !character && !text && !builder && !indexed && !rune && !unicode && !initializer && !helper && !stream && !span && !buffer && !floating &&
             !modules_.signature(image, method, argument, core && internal, body.slots) &&
             (core || argument ||
              !linked_exception_signature(module, signature(image, method), body.slots) ||
              // A borrow must pass the MethodDef and Param checks in modules_.signature.
              std::any_of(body.slots.signature.parameters.begin(), body.slots.signature.parameters.end(),
                          linked_integer_address))) ||
            (functions_.size() == 1 && core && !boxed && !text && !builder && !stream && !sync && !character &&
             !indexed && !rune && !unicode && !time && !conversion && !time_static &&
             !direct_operator && !sincos && !family(method.type, method.name, body.slots) &&
             !linked_scalar_leaf(module, method)))
            unsupported("unsupported external method signature");
        body.module = &module;
        body.bindings = &modules_;
        body.scope.image = &image;
        body.scope.entry = method.token;
        auto& fn = body.function;
        fn.origin = &image;
        fn.method = &method;
        fn.owner = module.owners.at(method.token);
        fn.signature = body.slots.signature;
        if (!buffer && !helper && fn.signature.result.kind == Kind::Exception) project_exception(body, fn.signature.result.token);
        for (const auto type : fn.signature.parameters)
            if (type.kind == Kind::Exception) project_exception(body, type.token);
        if (wide_int_body) {
            body.receiver = wide_int_recv;
        } else if (builder) {
            body.receiver = {Kind::Builder};
        } else if (time || (conversion && fn.signature.instance)) {
            body.receiver = linked_time::receiver(method.type);
        } else if (tuple) {
            body.receiver = integer_tuple ? Type{Kind::ValueTupleAddress, linked_record_type(integer_tuple).token} :
                linked_tuple_address(closed.declaring.front());
        } else if (state_reader) {
            body.receiver = state_receiver;
        } else if (thread) {
            body.receiver = {Kind::SyncPrimitive, sync_primitive::ActiveThread};
        } else if (list) {
            body.receiver = {Kind::IntList};
        } else if (calendar != Type{}) {
            body.receiver = calendar;
        } else if (sync && constructor) {
            body.receiver = io_record::stream_type;
        } else if (initializer) {
            body.receiver = {Kind::Exception};
        } else if (task) {
            body.receiver = task_receiver;
            if (task_receiver.kind == Kind::Exception) project_exception(body, task_receiver.token);
        } else if (stream) {
            body.receiver = io_record::memory_stream;
            if (body.null_stream_receiver() || body.sync_stream_receiver() ||
                body.synchronized_flush() || body.synchronized_buffer())
                body.receiver = io_record::stream_type;
        } else if (json) {
            if (!body.json_receiver()) unsupported("invalid JSON receiver");
        } else if (boxed) {
            body.receiver = {Kind::Object};
        } else if (core && internal && fn.signature.instance && body.exponent_kind() != Kind::Void) {
            body.receiver = body.exponent_address();
        } else if (integer) {
            body.receiver = integer_receiver(method);
        } else if (string_handle) {
            body.receiver = {Kind::ReadOnlyObjectAddress, fn.owner};
        } else if (fn.signature.instance) {
            body.receiver = {character ? Kind::CharAddress : text ? Kind::String :
                             closed_span ? Kind::LinkedU32SpanAddress : rune ? Kind::RuneAddress : Kind::DecimalAddress};
            if (!core || (!internal && !text && !character && !rune && !body.decimal_receiver()) || argument)
                unsupported("unsupported foreign instance method");
        } else if (constructor || (closed_span && !empty_span) || (!order && method.name != ".cctor" && !linked_static_body(method))) {
            unsupported("unsupported external method body");
        }
        const bool span_locals = core && method.local_count &&
            (internal || method.type == "System.Char" || (rune && linked_rune_table_local(method)) ||
             body.round_mode()) &&
            linked_span_locals(module, method, fn.locals);
        const auto time_locals = time || conversion ? linked_time::time_locals(body) : std::vector<Type>{};
        if (wide_int_body) {
            fn.locals = std::move(wide_int_locals);
        } else if (current && internal) {
            fn.locals = {current_thread_type};
        } else if (task) {
            fn.locals = task_locals;
        } else if (empty_span) {
            fn.locals = {{Kind::ReadOnlyByteSpan}};
        } else if (rune && body.rune_last_utf8()) {
            fn.locals = rune_reverse_locals();
        } else if (rune && body.rune_object_argument()) {
            fn.locals = {{Kind::Rune}};
        } else if (parser) {
            fn.locals = std::move(parser_locals);
        } else if (json_integer) {
            fn.locals = {linked_integer_text::local(body.json_parse_integer()), {Kind::I32}};
        } else if (body.json_format_error()) {
            fn.locals = {{Kind::String}};
        } else if (json && body.reader_iteration()) {
            if (!json_iteration_signature(module, method, modules_, body.slots, body.receiver, fn.locals))
                unsupported("invalid reader locals");
        } else if (body.sync_stream_receiver()) {
            fn.locals = sync_stream_locals(body);
        } else if (body.task_stream()) {
            fn.locals = stream_async::locals(method);
        } else if (body.stream_snapshot()) {
            fn.locals = {{Kind::I32}, {Kind::ByteArray}, {Kind::ByteSpan}};
        } else if (body.span_transfer() && !body.stream_writer()) {
            fn.locals = {{Kind::I32}, {Kind::ByteSpan}};
        } else if (builder) {
            if (method.local_count) fn.locals = {{Kind::Builder}, {Kind::I32}};
        } else if (body.trim_array_entry()) {
            fn.locals = {linked_trim_pointer, {Kind::CharAddress}};
        } else if (monitor && method.local_count) {
            fn.locals = {{Kind::I32}};
        } else if (!time_locals.empty()) {
            fn.locals = time_locals;
        } else if (!list && !tuple && !closed_span && !closed.empty()) {
            if (!linked_locals(module, method, modules_, closed, fn.locals, body.enum_slots))
                unsupported("unsupported closed dependency locals");
        } else if (!span_locals && !(core && method.local_count && decimal_locals(body, fn.locals))) {
            fn.locals = module.locals(method);
        }
        // Compare the projected locals, including an unboxed Decimal temporary.
        // A Span constructor has an unpublished destination, not a borrowed receiver.
        if (!list && fn.signature.instance &&
            (constructor ? !linked_value_ctor(body) : !valid_linked_internal(body)))
            unsupported("invalid linked value receiver");
        for (const auto type : fn.locals) {
            if ((empty_span || body.reader_read() || body.reader_scan() || body.reader_escape()) &&
                type == Type{Kind::ReadOnlyByteSpan}) continue;
            if (body.reader_value_buffer() && (type == Type{Kind::ReadOnlyByteSpan} ||
                type == byte_sequence::sequence)) continue;
            if (body.utf8_hex() && type == linked_byte_span) continue;
            if (body.json_format_error() && type == Type{Kind::String}) continue;
            if (json && body.reader_skip() && type == Type{Kind::JsonReader}) continue;
            if (!time_locals.empty() && type == time_locals.front()) continue;
            // ThrowDateArithmetic selects one ParamName literal before
            // constructing the exception. Keep its local a string handle.
            if (core && internal && method.type == "System.DateTime" && method.name == "ThrowDateArithmetic" &&
                type == Type{Kind::String} && valid_linked_internal(body)) continue;
            if (body.sync_stream_receiver() && type == io_record::stream_type) continue;
            if (builder && type == Type{Kind::Builder}) continue;
            if (body.trim_array_entry() && (type == linked_trim_pointer || type == Type{Kind::CharAddress})) continue;
            if (rune && (body.rune_last_utf8() || body.rune_object_argument()) && type == Type{Kind::Rune}) continue;
            if (span_locals && (type.kind == Kind::LinkedU32Span || type == linked_byte_reference ||
                                linked_word_reference(type))) continue;
            if (!core && !closed.empty()) {
                if (linked_vector_type(type)) continue;
                if (type == Type{Kind::IntPair} || (type.kind == Kind::IntPair &&
                    type.token != linked_int_pair && metadata::record_shape::is_pair(type.token))) continue;
                if (type.kind == Kind::ValueTuple && ((type.token && type.token <= 7) ||
                    metadata::record_shape::is_tuple(type.token))) continue;
            }
            if (!core && closed.empty() && type == Type{Kind::ExceptionDispatch}) continue;
            // A filter and its handler can share the caught object via a
            // local. Resolve it in the callee, just like catch and isinst.
            // This does not admit reference arguments or return values.
            if (!core && closed.empty() && method.has_sections && type.kind == Kind::Exception) {
                project_exception(body, type.token);
                continue;
            }
            if (task || (body.task_override() && type == fn.signature.result)) continue;
            if (body.async_memory() && type == Type{Kind::ByteSegment}) continue;
            if (body.synchronized_buffer() &&
                (type == Type{Kind::ByteArray} || type == Type{Kind::ReadOnlyByteSpan})) continue;
            if (body.async_copy_override() && type == io_record::memory_stream) continue;
            if ((body.span_transfer() || body.stream_snapshot()) && type == Type{Kind::ByteSpan}) continue;
            if ((body.capacity_setter() || body.stream_snapshot()) && type == Type{Kind::ByteArray}) continue;
            if (current && internal && type == current_thread_type) continue;
            if (wide_int_body && (linked_wide_integer(type.kind) || type == Type{Kind::StackPtr} ||
                                  type == linked_wide_int_span || type == linked_wide_ro_span)) continue;
            if (!primitive(type.kind)) unsupported("unsupported external local");
        }
        bytes_ += method.il_size;
        visited_.emplace(key, &body);
        arguments_.push_back(argument);
        return &body;
    }

    bool is_core(const Module& module) {
        const auto found = core_.find(&module);
        if (found != core_.end()) return found->second;
        const bool core = linked_core_module(module);
        core_.emplace(&module, core);
        return core;
    }

    LinkedEdge call(const LinkedFunction& body, const Instruction& ins, BindingSite& site, bool ordinary) {
        const auto& module = *body.module;
        const auto& caller = *body.function.method;
        LinkedEdge edge;
        const auto& image = module.image;
        if (body.equality_guard() && ins.operand >> 24 == 10) {
            if (!range_comparer_edge(body, ins, edge)) unsupported("invalid equality guard comparer");
            return edge;
        }
        if (native_order_frame(body)) {
            const auto selected = native_order_dependency(body, ins);
            edge.target = add(image, *selected.method, selected.specialization, true, false, selected.arguments);
            edge.signature = edge.target->function.signature;
            return edge;
        }
        if (ins.constraint && ins.op == 0x28) {
            edge.target = add(image, number_predicate(body, ins), 0, true);
            edge.signature = edge.target->function.signature;
            return edge;
        }
        const auto token = ins.operand;
        if (body.task_stream() || body.task_helper()) {
            if (const auto* child = stream_async::child(body, ins)) {
                const bool generic = ins.operand >> 24 == 43;
                if (generic) {
                    metadata::TypeNode word{};
                    word.kind = metadata::ElementType::I4;
                    metadata::validate_generic_method_constraints(module.pe, module.tables, child->token, {}, {word});
                }
                edge.target = add(image, *child, generic ? 8 : 0, true);
                edge.signature = edge.target->function.signature;
                return edge;
            }
        }
        if (body.trim_helper() && caller.name == "CreateTrimmedString" && ins.op == 0x28 &&
            token >> 24 == 6 && definition(image, token).name == "InternalSubString") {
            const auto& method = definition(image, token);
            if (module.owners.at(token) != body.function.owner || !valid_linked_internal(body))
                unsupported("inaccessible string slice");
            const auto* graph = modules_.bind_internal_substring(module, method);
            if (!graph || &graph->target() != &method) unsupported("invalid string slice target");
            if (graph->bytes() > 1024 * 1024 - bytes_) throw ParseError{7, 0, "linked string slice budget"};
            bytes_ += graph->bytes();
            edge.kind = LinkedKind::StringSlice;
            edge.signature = {{Kind::String}, {{Kind::I32}, {Kind::I32}}, true};
            return edge;
        }
        if (body.stream_snapshot()) {
            if (const auto* array = stream_array_edge(body, ins, edge, &modules_)) {
                if (charged_arrays_.insert(array).second) {
                    if (array->bytes() > 1024 * 1024 - bytes_)
                        throw ParseError{7, 0, "linked stream array budget"};
                    bytes_ += array->bytes();
                }
                return edge;
            }
        }
        if (body.stream_snapshot() ||
            (token >> 24 == 10 && (body.stream_span_argument() || body.stream_segment())) ||
            (token >> 24 == 43 && body.exact_array())) {
            const auto* graph = stream_span_edge(body, ins, edge, &modules_);
            if (!graph) unsupported("invalid linked byte span dependency");
            if (charged_spans_.insert(graph).second) {
                if (graph->bytes() > 1024 * 1024 - bytes_)
                    throw ParseError{7, 0, "linked stream span budget"};
                bytes_ += graph->bytes();
            }
            return edge;
        }
        if (ins.op == 0x6f && ins.constraint && is_core(module)) {
            if (body.wide_int_hash_combine()) {
                const auto row = ins.constraint & 0xffffffu;
                const auto* target = (ins.constraint >> 24) == 27 && row && row <= module.tables.count(27) &&
                    (blob(module, 27, row, 0) == Bytes{0x1e, 0} || blob(module, 27, row, 0) == Bytes{0x1e, 1}) &&
                    (token >> 24) == 6 && definition(image, token).type == "System.Object" &&
                    definition(image, token).name == "GetHashCode"
                    ? linked_wide_int::uint64_hash_method(module) : nullptr;
                if (!target) unsupported("unsupported HashCode constrained GetHashCode");
                edge.target = add(image, *target, 0, true);
                edge.signature = edge.target->function.signature;
                return edge;
            }
            const auto* target = timeout_target(body, ins);
            if (!target) unsupported("unsupported constrained comparison");
            edge.target = add(image, *target, 0, true);
            edge.signature = edge.target->function.signature;
            return edge;
        }
        if (body.reader_ctor() || body.json_depth_setter() || body.json_error_helper() || body.reader_iteration() ||
            body.json_parse_integer()) {
            const Module* owner = nullptr;
            const auto* method = json_call_method(body, ins, owner);
            if (!method) unsupported("unsupported JSON reader call");
            if (!json_service(edge, *owner, *method, ins.op, caller)) {
                LinkedArguments closed;
                const bool span_call = owner != &module && method->type == "System.ReadOnlySpan`1";
                if (span_call) closed.declaring = {5};
                const auto* borrow = (body.reader_scan() || body.reader_escape() || body.json_parse_integer()) && span_call ?
                    json_buffer_borrow(body, ins) : nullptr;
                edge.target = add(owner->image, *method, 0, true, span_call, closed, borrow);
                edge.signature = edge.target->function.signature;
                if (ins.op == 0x73) {
                    edge.kind = LinkedKind::ValueCtor;
                    edge.signature = {{Kind::JsonState}, edge.signature.parameters, false};
                }
            }
            if (!json_linked_call(body, ins, edge)) unsupported("invalid JSON reader dependency");
            return edge;
        }
        if (body.json_receiver()) {
            if (!body.json_capture() || token >> 24 != 6 || !(token & 0xffffffu) ||
                (token & 0xffffffu) > image.methods.size()) unsupported("invalid JSON snapshot call");
            const auto& method = definition(image, token);
            edge.target = add(image, method, 0, true);
            edge.signature = edge.target->function.signature;
            if (ins.op == 0x73) {
                edge.kind = LinkedKind::ValueCtor;
                edge.signature.instance = false;
                edge.signature.result = {Kind::JsonState};
            }
            if (!json_state_call(body, ins, edge)) unsupported("invalid JSON snapshot member");
            return edge;
        }
        if (ins.op == 0x6f) {
            if (!is_core(module) || token >> 24 != 6) unsupported("unsupported external callvirt");
            const auto& target = definition(image, token);
            if (rounding::service(body, target, ins.op, edge)) {
                modules_.checked(image, target);
                return edge;
            }
            const auto* selected = target.type == "System.IConvertible" ?
                convertible::target(body, target) : stream_override(body, target);
            if (!selected && !direct_string_callvirt(body, target)) unsupported("unsupported linked virtual receiver");
            edge.target = add(image, selected ? *selected : target, 0, true);
            edge.signature = edge.target->function.signature;
            return edge;
        }
        if (token >> 24 == 43 && caller.type == "System.Xml.XmlCharType" &&
            caller.name == "GetCharProperties" && valid_linked_internal(body)) {
            const auto target = linked_byte_helper(body, ins);
            if (!target.method) unsupported("unresolved byte table helper");
            if (target.method->name == "GetReference") {
                edge.target = add(*target.image, *target.method, 5, true);
                edge.signature = edge.target->function.signature;
            } else {
                edge.kind = LinkedKind::ByteElementOffset;
                edge.service = target.method;
                edge.signature = {linked_byte_reference, {linked_byte_reference, {Kind::I32}}, false};
            }
            return edge;
        }
        if (!is_core(module) && ((token >> 24) == 43 ||
                ((token >> 24) == 10 && (module.tables.get(10, token & 0xffffffu, 0) & 7u) == 4))) {
            const auto target = modules_.close(image, token, body.arguments, caller.token);
            if (ins.op != 0x28 || !target.method || !target.image ||
                (target.image == &image && !linked_module_access(*target.method,
                    module.owners.at(caller.token) == module.owners.at(target.method->token))))
                unsupported("inaccessible closed dependency");
            edge.target = add(*target.image, *target.method, 0, target.image == &image, false, target.arguments);
        } else if ((token >> 24) == 10) {
            const auto result = body.function.signature.result;
            if (is_core(module) && body.wide_int_call()) {
                LinkedArguments closed;
                bool is_span = false;
                if (const auto* method = linked_wide_int::internal_member_ref(body, token, closed, is_span)) {
                    edge.target = add(image, *method, 0, true, is_span, closed);
                    if (ins.op == 0x73) {
                        edge.kind = LinkedKind::ValueCtor;
                        const Type res = is_span
                            ? (method->type == "System.Span`1" ? linked_wide_int_span : linked_wide_ro_span)
                            : result;
                        edge.signature = {res, edge.target->function.signature.parameters, false};
                    } else if (ins.op == 0x28) {
                        edge.signature = edge.target->function.signature;
                    } else {
                        unsupported("unsupported wide integer MemberRef opcode");
                    }
                    return edge;
                }
            }
            if (ins.op == 0x73 && !is_core(module)) {
                const auto ctor = application_exception_target(body, ins);
                if (ctor.method) {
                    edge.target = add(*ctor.image, *ctor.method, 0, true);
                    if (!linked_exception_call(body, ins, *edge.target))
                        unsupported("invalid application exception constructor");
                    edge.kind = LinkedKind::ExceptionCtor;
                    auto params = edge.target->function.signature.parameters;
                    if (params.size() == 2 && params[1].kind == Kind::Exception) {
                        uint32_t caller_ex = 0;
                        Shape s(module, module.tables.blob(module.tables.get(10, ins.operand & 0xffffffu, 2)));
                        if (!s.take({0x20, 2, 1, 14, 0x12}) || !s.runtime("Exception", "System", &caller_ex) ||
                            !s.end()) unsupported("invalid application exception constructor signature");
                        params[1] = {Kind::Exception, caller_ex};
                    }
                    edge.signature = {{Kind::Exception}, std::move(params), false};
                    return edge;
                }
            }
            if (ins.op == 0x73 && is_core(module) &&
                (result == linked_time::pair_type || result == linked_time::wide_pair_type || body.sincos_pair())) {
                const auto* method = linked_time::tuple_constructor(body, token);
                if (!method) unsupported("invalid linked numeric tuple constructor");
                const auto element = body.slots.parameters.front();
                edge.kind = LinkedKind::ValueCtor;
                edge.target = add(image, *method, 0, true, false, {{element, element}, {}});
                edge.signature = {result, edge.target->function.signature.parameters, false};
                return edge;
            }
            if (ins.op == 0x73 && body.borrowed_span_slice()) {
                const auto* method = linked_span_ctor(body, token);
                if (!method) unsupported("invalid linked span constructor reference");
                edge.kind = LinkedKind::ValueCtor;
                edge.target = add(image, *method, 0, true, true, body.arguments, body.borrow);
                edge.signature = {{Kind::LinkedU32Span}, edge.target->function.signature.parameters, false};
                return edge;
            }
            if (is_core(module) && ins.op == 0x28) {
                const auto* borrow = body.utf8_parser() ? utf8_borrow(body, ins) :
                    linked_rune_span_borrow(body.rune_span_kind());
                const auto element = body.utf8_hex() && !borrow ? 5u : linked_table_element(body.function.locals);
                if (const auto* method = linked_span_method(module, token, element, borrow)) {
                    const LinkedArguments closed = borrow ? LinkedArguments{{borrow->tag}, {}} : LinkedArguments{};
                    edge.target = add(image, *method, 0, true, true, closed, borrow);
                    edge.signature = edge.target->function.signature;
                    return edge;
                }
            }
            MemberIdentity ref;
            const auto status = metadata::read_member_identity(module.pe, module.tables, token, ref);
            if (status == 3) throw ParseError{3, 0, "invalid nested MemberRef"};
            site.platform = !status && !unsigned_reference(ref);
            // A wider or throwing method may call an already verified IR
            // method. Recheck its closure, then use the same typed stack
            // for the combined graph, including recursion and exceptions.
            LinkedSignature helper;
            if (status || ins.op != 0x28) unsupported("unsupported nested call");
            const bool candidate = linked_candidate(ref) || linked_wide_int_candidate(ref, &module.tables);
            const bool inspect_leaf = ordinary && !candidate && linked_leaf_request(ref);
            if (!candidate && !inspect_leaf &&
                !(unsigned_reference(ref) && !is_core(module) &&
                  linked_exception_signature(module, ref.signature, helper)) &&
                !modules_.verified_scalar(image, token, ref))
                unsupported("unsupported nested call");
            const auto target = modules_.resolve(image, token, ref);
            // Validate the resolved definition before add() can reuse a prior edge.
            if (inspect_leaf && !linked_leaf_target(modules_, target))
                unsupported("unsupported nested scalar leaf");
            edge.target = add(*target.image, *target.method, 0, false, false, target.arguments);
        } else {
            uint32_t local = token;
            Bytes args;
            if ((token >> 24) == 43) {
                const auto row = token & 0xffffffu;
                args = blob(module, 43, row, 1);
                const auto coded = module.tables.get(43, row, 0);
                if ((coded & 1u) || !is_core(module) || args.empty())
                    unsupported("unsupported MethodSpec target");
                local = 0x06000000u | (coded >> 1);
            }
            const auto& method = definition(image, local);
            if (method.name == ".cctor") unsupported("explicit linked initializer call");
            if (caller.type == range_type && !range_dependency(body, ins, method))
                unsupported("invalid range guard dependency");
            if (body.string_guard() && !string_guard_edge(body, ins, method))
                unsupported("invalid string guard dependency");
            if (body.sync_factory() || body.sync_initializer()) {
                if (!args.empty() || !sync_factory_call(body, ins, method))
                    unsupported("invalid synchronized stream constructor chain");
                edge.target = add(image, method, 0, true);
                edge.signature = edge.target->function.signature;
                if (ins.op == 0x73) {
                    edge.kind = LinkedKind::ValueCtor;
                    edge.signature.instance = false;
                    edge.signature.result = io_record::stream_type;
                }
                return edge;
            }
            if (!linked_module_access(method, module.owners.at(caller.token) == module.owners.at(local)) &&
                !buffer_access(body, method))
                unsupported("inaccessible linked method");
            if (is_core(module)) {
                if (body.wide_int_call()) {
                    if (linked_wide_int::wide_service(body, method, ins.op, args, edge)) {
                        modules_.checked(image, method);
                        return edge;
                    }
                    if (ins.op == 0x73 && args.empty() && method.name == ".ctor" &&
                        (method.type == "System.Int128" || method.type == "System.UInt128")) {
                        edge.kind = LinkedKind::ValueCtor;
                        edge.target = add(image, method, 0, true);
                        edge.signature = {{edge.target->wide_int_kind()}, edge.target->function.signature.parameters, false};
                        return edge;
                    }
                    if (ins.op == 0x28 && args.empty() && method.name == ".ctor" &&
                        (method.type == "System.Int128" || method.type == "System.UInt128")) {
                        edge.target = add(image, method, 0, true);
                        edge.signature = edge.target->function.signature;
                        return edge;
                    }
                    if (ins.op == 0x28 && method.type == "System.HashCode" && method.name == "Combine" &&
                        args == Bytes{0x0a, 2, 11, 11}) {
                        edge.target = add(image, method, 0, true, false, {{}, {11, 11}});
                        edge.signature = edge.target->function.signature;
                        return edge;
                    }
                    if (ins.op == 0x28 && method.type == "System.Math" && method.name == "ThrowMinMaxException") {
                        if (const auto wtag = linked_wide_int::min_max_wide_arg(module, args)) {
                            edge.target = add(image, method, wtag, true);
                            edge.signature = edge.target->function.signature;
                            return edge;
                        }
                    }
                }
                if ((ins.op == 0x73 || (ins.op == 0x28 && body.time_ctor())) &&
                    (body.time_call() || caller.type == "System.DateTime") &&
                    args.empty() && method.name == ".ctor" &&
                    (linked_time::layout(method.type) || method.type == "System.Int128")) {
                    edge.kind = LinkedKind::ValueCtor;
                    edge.target = add(image, method, 0, true);
                    if (!linked_time_constructor(body, ins, *edge.target)) unsupported("invalid linked time constructor");
                    const auto value = ins.op == 0x73 ? Type{edge.target->time_kind()} : Type{};
                    edge.signature = {value, edge.target->function.signature.parameters, false};
                    return edge;
                }
                const bool eof = body.end_of_file_helper() && caller.name == "CreateEndOfFileException";
                if (body.exposes_buffer() || body.exception_initializer() || eof) {
                    if (method.type == "System.SR") {
                        const auto* application = application_exception(caller.type);
                        const std::string_view getter = eof ? "get_IO_EOF_ReadBeyondEOF" :
                            body.exposes_buffer() ? "get_UnauthorizedAccess_MemStreamBuffer" :
                            caller.type == "System.IO.EndOfStreamException" ? "get_Arg_EndOfStreamException" :
                            caller.type == "System.UnauthorizedAccessException" ? "get_Arg_UnauthorizedAccessException" :
                            caller.type == "System.SystemException" ? "get_Arg_SystemException" :
                            application ? application->resource : std::string_view{};
                        if (getter.empty() || ins.op != 0x28 || method.name != getter ||
                            signature(image, method) != Bytes{0, 0, 14} || !args.empty())
                            unsupported("invalid linked exception resource");
                    } else {
                        if (ins.operand != method.token || !args.empty() ||
                            !exception_init_owner(body, method, ins.op))
                            unsupported("invalid linked exception initializer");
                        edge.target = add(image, method, 0, true);
                        if (!linked_exception_call(body, ins, *edge.target))
                            unsupported("invalid linked exception call");
                        edge.signature = edge.target->function.signature;
                        if (ins.op == 0x73) {
                            edge.kind = LinkedKind::ExceptionCtor;
                            edge.signature.instance = false;
                            edge.signature.result = {Kind::Exception};
                        }
                        return edge;
                    }
                }
                if (body.thread_state_frame()) {
                    if (!args.empty() || !thread_state_edge(body, ins, method, edge))
                        unsupported("invalid thread state transition");
                    if (edge.kind == LinkedKind::Call || edge.kind == LinkedKind::ValueCtor)
                        edge.target = add(image, method, 0, true);
                    else if (edge.service) modules_.checked(image, method);
                    return edge;
                }
                if (body.string_pool_call() || body.string_handle_ctor()) {
                    if (body.string_pool_call() && ins.il == 6) {
                        LinkedSignature guard;
                        if (ins.op != 0x28 || ins.operand != method.token || !args.empty() ||
                            !monitor_null_check(module, method, guard))
                            unsupported("invalid string pool null guard");
                        edge.target = add(image, method, 0, true);
                        edge.signature = edge.target->function.signature;
                    } else if (ins.op == 0x73 && ins.il == 13 && body.string_pool_call()) {
                        LinkedSignature ctor;
                        if (ins.operand != method.token || !args.empty() ||
                            !string_handle_signature(module, method, ctor))
                            unsupported("invalid string handle constructor");
                        edge.kind = LinkedKind::ValueCtor;
                        edge.target = add(image, method, 0, true);
                        edge.signature = {edge.target->receiver, ctor.signature.parameters, false};
                    } else if (ins.op == 0x28 && string_pool_service(body, method, args, edge)) {
                        modules_.checked(image, method);
                    } else unsupported("invalid string pool service");
                    return edge;
                }
                if (ins.op == 0x73 && (method.type == "System.Decimal" || method.type == "System.Text.Rune")) {
                    if (!args.empty() || method.name != ".ctor" || caller.type != method.type ||
                        module.owners.at(caller.token) != module.owners.at(method.token))
                        unsupported("inaccessible linked value constructor");
                    edge.kind = LinkedKind::ValueCtor;
                    edge.target = add(image, method, 0, true);
                    if (!linked_value_ctor(*edge.target)) unsupported("wrong linked value constructor");
                    const Type result{edge.target->rune_ctor() ? Kind::Rune : Kind::Decimal};
                    edge.signature = {result, edge.target->function.signature.parameters, false};
                    return edge;
                }
                LinkedSignature byte_slots;
                if (ins.op == 0x28 && args == Bytes{0x0a, 1, 5} &&
                    linked_byte_reference_caller(module, caller) &&
                    linked_byte_reference_signature(module, method, byte_slots)) {
                    edge.target = add(image, method, 5, true);
                    edge.signature = edge.target->function.signature;
                    return edge;
                }
                const auto sig = signature(image, method);
                if (body.current_thread(true)) {
                    if (!current_thread_transition(body, ins, method, args, edge))
                        unsupported("invalid current Thread transition");
                    modules_.checked(image, method);
                    return edge;
                }
                if (args.empty() && thread_schedule_service(body, ins, method, edge)) {
                    modules_.checked(image, method);
                    return edge;
                }
                if (args.empty() && thread_id_call(body, ins, method)) {
                    modules_.checked(image, method);
                    edge.kind = LinkedKind::CurrentManagedThreadId;
                    edge.signature.result = {Kind::I32};
                    edge.service = &method;
                    return edge;
                }
                if ((body.utf8_parser() || body.utf8_helper() || body.utf8_formats()) && ins.op == 0x28) {
                    if (utf8_intrinsic(body, method, args, edge)) {
                        modules_.checked(image, method);
                        return edge;
                    }
                    if (!utf8_child(body, method, args)) unsupported("invalid parser dependency");
                    LinkedArguments closed;
                    if (!args.empty()) {
                        metadata::TypeNode word{};
                        word.kind = static_cast<metadata::ElementType>(args.back());
                        metadata::validate_generic_method_constraints(module.pe, module.tables, method.token, {}, {word});
                        closed.method = {args.back()};
                    }
                    edge.target = add(image, method, 0, true, false, closed);
                    edge.signature = edge.target->function.signature;
                    return edge;
                }
                if (ins.op == 0x28 && monitor_boundary(body, method, args, edge)) {
                    modules_.checked(image, method);
                    return edge;
                }
                if (method.type == monitor_type && method.impl_flags == 8 && !monitor_slow_call(body, method))
                    unsupported("invalid Monitor slow path");
                if (caller.type == monitor_type && method.type == monitor_type && !method.il_size) {
                    if (!args.empty() || !monitor_edge(body, method, ins.op, edge))
                        unsupported("invalid Monitor runtime boundary");
                    modules_.checked(image, method);
                    return edge;
                }
                if ((args.empty() && rounding::service(body, method, ins.op, edge)) ||
                    (ins.op == 0x28 && args.empty() && buffer_copy(body, method, edge)) ||
                    (ins.op == 0x28 && byte_array_service(body, method, args, edge)) ||
                    (ins.op == 0x28 && linked_span_service(body, method, args, edge)) ||
                    (((method.flags & 0x10u) || ins.op == 0x73) && service(edge, method, ins.op, sig, args, caller))) {
                    modules_.checked(image, method);
                    return edge;
                }
            }
            if (ins.op != 0x28) unsupported("unsupported linked constructor");
            uint8_t argument = is_core(module) ? timeout_closure(body, method, args) : 0;
            if (is_core(module) && rounding::enum_helper(method)) {
                const auto named = rounding::closed_enum(body, method, args);
                if (!named.image) unsupported("invalid closed enum argument");
                edge.target = add(image, method, 8, true, false, {}, nullptr, false, named);
                edge.signature = edge.target->function.signature;
                return edge;
            }
            if (is_core(module) && unix_range_call(body, ins, method)) {
                argument = 10;
            } else if (const auto guard_argument = number_guard_call(body, ins, method)) {
                argument = guard_argument;
            } else if (!argument && is_core(module) && args.size() == 3 &&
                       method.type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
                       method.name == "IsKnownConstant") {
                LinkedSignature checked;
                const uint8_t tag = body.sincos_pair() ? body.slots.parameters.front() : 8;
                if (args != Bytes{0x0a, 1, tag} || !rounding::known_constant(module, method, tag, checked))
                    unsupported("invalid known constant closure");
                argument = tag;
            } else if (!argument && !args.empty()) {
                if (signature(image, method) != Bytes{0x10, 1, 2, 1, 0x1e, 0, 0x1e, 0})
                    unsupported("unsupported closed scalar helper");
                if (decimal_argument(module, args)) argument = 0x11;
                else if (args.size() == 3 && args[0] == 0x0a && args[1] == 1 &&
                         args[2] != 0 && args[2] != 0x11) argument = args[2];
                else unsupported("unsupported closed helper argument");
            }
            edge.target = add(image, method, argument, !monitor_forward(body, method));
        }
        edge.signature = edge.target->function.signature;
        return edge;
    }

    void prepare(LinkedFunction& body, uint8_t argument, BindingSite& site) {
        const auto& module = *body.module;
        auto& fn = body.function;
        decode(module, fn);
        prepare_handlers(body);
        if (fn.method->name == ".cctor" && !decimal_initializer(body) && !body.wide_int_hash_helper())
            unsupported("invalid linked static initializer graph");
        const bool ordinary = body.arguments.empty() && !is_core(module);
        const bool order = native_order_frame(body);
        for (size_t pc = 0; pc < fn.code.size(); ++pc) {
            const auto& ins = fn.code[pc];
            site = {ins.il};
            if (body.async_memory() || body.value_factory()) {
                LinkedEdge edge;
                const LinkedSpanTransfer* view = nullptr;
                if (stream_async::memory_edge(body, ins, edge, view, &modules_)) {
                    const auto extra = view ? (charged_spans_.insert(view).second ? view->bytes() : 0u) :
                        edge.data.size() * sizeof(uint32_t);
                    if (extra > 1024 * 1024 - bytes_) throw ParseError{7, 0, "stream memory graph budget"};
                    bytes_ += extra;
                    if (edge.service) modules_.checked(module.image, *edge.service);
                    body.edges.emplace(ins.il, std::move(edge));
                    continue;
                }
            }
            if (body.synchronized_buffer() && stream_apm::pool_entry(body, ins)) {
                LinkedEdge edge;
                edge.kind = LinkedKind::UnsupportedBranch;
                body.edges.emplace(ins.il, std::move(edge));
                break;
            }
            if ((body.apm_worker() || (body.synchronized_buffer() && !body.async_memory())) &&
                (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73 || ins.op == 0x74 || ins.op == 0x75 ||
                 ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d || ins.op == 0x7e || ins.op == 0x80 ||
                 ins.op == 0xfe06 || ins.op == 0xfe15)) {
                LinkedEdge edge;
                const Method* target = nullptr;
                uint8_t target_arg = 0;
                if (stream_apm::project(body, ins, edge, target, target_arg)) {
                    if (target) edge.target = add(module.image, *target, target_arg,
                                                  !(target->type == monitor_type && target->flags == 0x96));
                    if (edge.service) modules_.checked(module.image, *edge.service);
                    body.edges.emplace(ins.il, std::move(edge));
                    continue;
                }
                if (body.apm_worker()) unsupported("invalid synchronized buffer APM operand");
            }
            if (body.flush_worker() && (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73 ||
                                        ins.op == 0x74 || ins.op == 0x7e || ins.op == 0x80 || ins.op == 0xfe06)) {
                LinkedEdge edge;
                const Method* target = nullptr;
                if (!stream_work::project(body, ins, edge, target))
                    unsupported("invalid synchronized flush operand");
                if (target) edge.target = add(module.image, *target, 0, true);
                if (edge.service) modules_.checked(module.image, *edge.service);
                body.edges.emplace(ins.il, std::move(edge));
                continue;
            }
            if (body.async_override() || body.task_helper()) {
                LinkedEdge service;
                if (stream_async::slot(body, ins, service)) {
                    if (service.service) modules_.checked(module.image, *service.service);
                    body.edges.emplace(ins.il, std::move(service));
                    continue;
                }
            }
            if ((ins.constraint && ins.op != 0x28 && !(ins.op == 0x6f && (body.comparison_guard() || body.wide_int_hash_combine()))) ||
                ins.tail || ins.is_volatile || ins.read_only || ins.alignment)
                unsupported("unsupported external instruction prefix");
            if (body.boxed_receiver()) {
                // A heap box lends only its exact readonly payload. A private
                // formatter box and the provider argument remain opaque.
                const auto load = body.boxed_load();
                if (load && (ins.op == 0x02 || ins.op == load)) continue;
                if ((ins.op >= 0x02 && ins.op <= 0x05) || (ins.op >= 0x0e && ins.op <= 0x10) ||
                    (ins.op >= 0xfe09 && ins.op <= 0xfe0b))
                    unsupported("unsupported linked boxed argument access");
            }
            if (order && ins.op != 0x28 && !scalar_op(ins.op))
                unsupported("unsupported ordering default operation");
            if (fn.signature.instance && fn.method->name == ".ctor" &&
                !linked_constructor_instruction(ins, body))
                unsupported("unsupported value constructor instruction");
            if (body.reader_escape() && ((ins.op == 0x0f && ins.operand == 1) ||
                (ins.op == 0x12 && !ins.operand)) && valid_linked_internal(body)) continue;
            if ((body.utf8_parser() || body.json_parse_integer()) &&
                ((ins.op == 0x0f && ins.operand == (body.json_parse_integer() ? 1u : 0u)) ||
                 ins.op == 0x54 || (ins.op == 0x55 && (body.utf8_tag() >= 10 || body.json_parse_integer() >= 10))) &&
                valid_linked_internal(body)) continue;
            if (ins.op == 0x54 && body.time_outputs() && valid_linked_internal(body)) continue;
            if (ins.op == 0x4a && body.date_parts() && !fn.signature.instance &&
                valid_linked_internal(body)) continue;
            if ((body.json_span_empty() && ins.op != 0x2a) ||
                body.reader_span_local(ins)) {
                LinkedEdge local;
                if (!value_edge(body, ins, local)) unsupported("invalid empty span local");
                body.edges.emplace(ins.il, std::move(local));
                continue;
            }
            if (!is_core(module) && integer_closure(body) &&
                (ins.op == 0x12 || ins.op == 0xfe0d || linked_integer_operand(body, ins))) continue;
            // Ordinary user IL may borrow a typed numeric slot. The verifier
            // checks the declaring signature, origin and direction at use.
            if (ordinary &&
                (ins.op == 0x0f || ins.op == 0xfe0a || ins.op == 0x12 || ins.op == 0xfe0d ||
                 ins.op == 0x4a || ins.op == 0x54 ||
                 ((ins.op == 0x4e || ins.op == 0x4f || ins.op == 0x56 || ins.op == 0x57) &&
                  std::any_of(fn.signature.parameters.begin(), fn.signature.parameters.end(), linked_float_address)) ||
                 ((ins.op == 0x4c || ins.op == 0x55) &&
                  std::any_of(fn.signature.parameters.begin(), fn.signature.parameters.end(), linked_wide_address)) ||
                 (ins.op == 0x4b && std::find(fn.signature.parameters.begin(), fn.signature.parameters.end(),
                                              linked_u4_address) != fn.signature.parameters.end()))) continue;
            if (((ins.op == 0x4a && body.receiver == Type{Kind::ByRef}) ||
                 (ins.op == 0x4b && body.receiver == linked_u4_address) ||
                 (ins.op == 0x4c && linked_wide_address(body.receiver))) &&
                valid_linked_internal(body)) continue;
            if (ins.op == 0x0f && ((!ins.operand && body.comparison_guard()) ||
                (ins.operand == 1 && body.trim_char_entry()) ||
                (!ins.operand && body.string_pool_call()) || body.monitor_object_slot(ins.operand)) &&
                valid_linked_internal(body)) continue;
            if (((body.rune_value_source() && ins.op == 0x0f && !ins.operand) ||
                 (body.rune_instance_compare() && ins.op == 0x0f && ins.operand == 1) ||
                 (body.rune_writer() && ((ins.op == 0x0f && ins.operand == 1) || ins.op == 0x54 ||
                    (ins.op == 0x52 && body.rune_span_kind() == Kind::ByteSpan) ||
                    (ins.op == 0x53 && body.rune_span_kind() == Kind::CharSpan))) ||
                 (ins.op == 0x53 && body.rune_surrogates())) && valid_linked_internal(body)) continue;
            if (body.rune_decoder() && ((ins.op == 0x0f && !ins.operand) || ins.op == 0x54 ||
                    (ins.op == 0x49 && body.rune_span_kind() == Kind::ReadOnlyCharSpan)) &&
                valid_linked_internal(body)) continue;
            if (ins.op == 0x0f && !ins.operand && argument == 5 &&
                fn.signature.result == linked_byte_reference && valid_linked_internal(body)) continue;
            if (ins.op == 0x0f || ins.op == 0xfe0a) {
                if ((body.wide_int_hash_combine() && ins.operand < 2) ||
                    (body.wide_int_span() && !fn.signature.instance && !ins.operand) ||
                    (body.wide_int_div_slow() && ins.operand < fn.signature.parameters.size() &&
                     (fn.signature.parameters[ins.operand] == linked_wide_int_span ||
                      fn.signature.parameters[ins.operand] == linked_wide_ro_span)) ||
                    (body.wide_int_owner_method() && !fn.signature.instance &&
                     ins.operand < fn.signature.parameters.size() &&
                     linked_wide_integer(fn.signature.parameters[ins.operand].kind))) continue;
                const auto first = fn.signature.instance ? 1u : 0u;
                if (!ins.operand && (body.truncation() || body.type_from_handle() ||
                                     (body.exponent_argument() && is_core(module))) && valid_linked_internal(body))
                    continue;
                if (body.token_argument(ins.operand) && valid_linked_internal(body)) continue;
                if ((body.stream_span_argument() || body.async_memory()) && ins.operand == first &&
                    valid_linked_internal(body)) continue;
                if (ins.operand >= first && ins.operand - first < fn.signature.parameters.size() &&
                    body.time_argument(ins.operand, fn.signature.parameters[ins.operand - first]) &&
                    valid_linked_internal(body)) continue;
                if (!is_core(module) || (first && !body.decimal_receiver()) || ins.operand < first ||
                    ins.operand - first >= fn.signature.parameters.size() ||
                    fn.signature.parameters[ins.operand - first] != Type{Kind::Decimal})
                    unsupported("unsupported external argument address");
                continue;
            }
            if (ins.op == 0xfe1c && !is_core(module)) {
                fold_size(module, body.arguments, fn.code[pc]);
                continue;
            }
            if (ins.op == 0xfe1c && body.wide_int_span() && (ins.operand >> 24) == 27 &&
                (ins.operand & 0xffffffu) && (ins.operand & 0xffffffu) <= module.tables.count(27) &&
                blob(module, 27, ins.operand & 0xffffffu, 0) == Bytes{0x13, 0}) {
                fn.code[pc].op = 0x20;
                fn.code[pc].operand = 4;
                continue;
            }
            if (ins.op == 0xfe0f && body.wide_int_div_slow()) continue;
            if (ins.op == 0x54 && body.wide_int_div_slow()) continue;
            if (scalar_op(ins.op)) continue;
            if (ins.op == 0x8e && !is_core(module) && !body.arguments.empty()) continue;
            if (ins.op == 0x52 && body.monitor() && valid_linked_internal(body)) continue;
            if ((ins.op == 0x48 || ins.op == 0x49) && fn.method->type == "System.Globalization.CharUnicodeInfo" &&
                fn.locals.size() >= 2 &&
                fn.locals[1] == (ins.op == 0x48 ? linked_i2_reference : linked_u2_reference) &&
                valid_linked_internal(body)) continue;
            if (ins.op == 0x49 && (body.string_data_reader() || body.char_receiver() || body.trim_char_helper()) &&
                valid_linked_internal(body)) continue;
            if (((ins.op == 0x91 && body.stream_receiver() && fn.method->name == "ReadByte") ||
                 ((ins.op == 0x91 || ins.op == 0x9c) && body.array_transfer()) ||
                 (ins.op == 0x9c && body.stream_writer() && !body.span_transfer()) ||
                 (ins.op == 0x8e && body.buffer_validator())) && valid_linked_internal(body)) continue;
            if (body.builder_receiver() &&
                ((ins.op == 0x8e && fn.method->name == "get_Capacity") ||
                 (ins.op == 0x93 && fn.method->name == "get_Chars") ||
                 (ins.op == 0x9d && body.builder_writer()))) continue;
            if (ins.op == 0x8e && body.trim_array_entry() && valid_linked_internal(body)) continue;
            if (ins.op == 0x8f && body.trim_array_entry() && valid_linked_internal(body)) {
                const auto rid = ins.operand & 0xffffffu;
                if (ins.operand >> 24 != 2 || !rid || rid > module.tables.count(2) ||
                    module.tables.string(module.tables.get(2, rid, 1)) != "Char" ||
                    module.tables.string(module.tables.get(2, rid, 2)) != "System")
                    unsupported("invalid Trim array element type");
                body.scope.types[ins.operand] = {Kind::Character};
                continue;
            }
            if (ins.op == 0x8e && body.list_receiver() && ins.il >= 5 &&
                linked_list_load(module, *fn.method, ins.il - 5, LinkedField::ListItems)) continue;
            if ((ins.op == 0x75 || ins.op == 0xa5) && body.wide_int_object_argument()) {
                if (ins.operand != fn.owner || !valid_linked_internal(body))
                    unsupported("invalid linked wide integer type test");
                body.scope.types[ins.operand] = {body.wide_int_kind()};
                continue;
            }
            if ((ins.op == 0x75 || ins.op == 0xa5) && body.time_object_argument()) {
                if (ins.operand != fn.owner || !valid_linked_internal(body))
                    unsupported("invalid linked time type test");
                body.scope.types[ins.operand] = {body.time_kind()};
                continue;
            }
            if ((ins.op == 0x75 || ins.op == 0xa5) && body.rune_object_argument()) {
                if (ins.operand != fn.owner || !valid_linked_internal(body))
                    unsupported("invalid linked Rune type test");
                body.scope.types[ins.operand] = {Kind::Rune};
                continue;
            }
            if ((ins.op == 0x75 || ins.op == 0xa5) && body.decimal_receiver()) {
                if (body.slots.parameters != Bytes{0x1c} || ins.operand != fn.owner || !decimal_owner(body))
                    unsupported("invalid linked Decimal type test");
                body.scope.types[ins.operand] = {Kind::Decimal};
                continue;
            }
            if (is_core(module) && (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x75 ||
                                    ins.op == 0x7e || ins.op == 0xd0)) {
                LinkedEdge runtime;
                if (linked_casing_service(body, ins, runtime) ||
                    (ins.op != 0x7e && stream_type_edge(body, ins, runtime))) {
                    if (runtime.service) modules_.checked(module.image, *runtime.service);
                    body.edges.emplace(ins.il, std::move(runtime));
                    continue;
                }
            }
            if (ins.op == 0x75) {
                if (body.sync_factory()) unsupported("invalid synchronized stream type test");
                project_exception(body, ins.operand);
                continue;
            }
            if (ins.op == 0xfe11) {
                // Also reject orphaned endfilter in unreachable blocks, which
                // are not visited by the verifier's stack worklist.
                if (std::none_of(fn.handlers.begin(), fn.handlers.end(), [pc](const Handler& h) {
                        return h.filter != UINT32_MAX && h.handler == pc + 1;
                    })) throw ParseError{3, 0, "orphaned external endfilter"};
                continue;
            }
            if (((ins.op == 0x4e && body.exponent_kind() == Kind::F32) ||
                 (ins.op == 0x4f && body.exponent_kind() == Kind::F64)) &&
                body.exponent_reader() && valid_linked_internal(body)) continue;
            if ((ins.op == 0x4e || ins.op == 0x4f) && body.round_mode() &&
                linked_table_element(fn.locals) == (ins.op == 0x4e ? 12u : 13u) &&
                valid_linked_internal(body)) continue;
            if (ins.op == 0x12 || ins.op == 0xfe0d || ins.op == 0x47 || ins.op == 0x4b || ins.op == 0x55) {
                if ((!is_core(module) && ins.op != 0x47) || !valid_linked_internal(body))
                    unsupported("unsupported external indirect operation");
                continue;
            }
            LinkedEdge edge;
            switch (ins.op) {
            case 0x8d:
                if (!body.capacity_setter() || !valid_linked_internal(body))
                    unsupported("invalid linked array allocation");
                edge.kind = LinkedKind::NewBytes;
                edge.signature = {{Kind::ByteArray}, {{Kind::I32}}, false};
                break;
            case 0x7f:
                if (!value_edge(body, ins, edge)) unsupported("unsupported static byte table");
                if (edge.data.size() > (1024 * 1024 - bytes_) / sizeof(uint32_t))
                    throw ParseError{7, 0, "linked byte table budget"};
                bytes_ += edge.data.size() * sizeof(uint32_t);
                break;
            case 0x28: case 0x6f: case 0x73: {
                Call service;
                if ((body.reader_text_helper() || body.reader_escape()) && ins.operand >> 24 == 43) {
                    auto nested = LinkedGraph::json_span_call(body, ins);
                    if (!nested) unsupported("invalid JSON span comparison");
                    if (nested->bytes() > 1024 * 1024 - bytes_)
                        throw ParseError{7, 0, "linked JSON span comparison budget"};
                    edge.kind = LinkedKind::JsonSpanCall;
                    edge.signature = nested->root().function.signature;
                    bytes_ += nested->bytes();
                    if (!body.scope.linked_calls.emplace(ins.operand, std::move(nested)).second)
                        unsupported("duplicate JSON span comparison");
                    break;
                }
                if (body.reader_value_buffer() && linked_json_sequence_gate(body, ins)) {
                    edge.kind = LinkedKind::UnsupportedBranch;
                    break;
                }
                if (ordinary && linked_gc_collect_call(body, ins)) {
                    edge.kind = LinkedKind::GCCollect;
                    edge.signature = {{}, {}, false};
                    break;
                }
                if (ordinary && linked_exception_call(body, ins, service)) {
                    edge.kind = LinkedKind::ExceptionService;
                    edge.signature = service.signature;
                    if (service.owner.kind == Kind::Exception) project_exception(body, service.owner.token);
                    for (const auto type : service.signature.parameters)
                        if (type.kind == Kind::Exception) project_exception(body, type.token);
                    if (service.signature.result.kind == Kind::Exception)
                        project_exception(body, service.signature.result.token);
                    body.scope.calls.emplace(ins.operand, std::move(service));
                    break;
                }
                if (ins.op == 0x73 && fn.signature.result == linked_byte_span) {
                    if (!value_edge(body, ins, edge)) unsupported("unsupported byte span constructor");
                    break;
                }
                edge = call(body, ins, site, ordinary);
                if (edge.kind == LinkedKind::ExceptionCtor && edge.signature.parameters.size() == 2 &&
                    edge.signature.parameters[1].kind == Kind::Exception)
                    project_exception(body, edge.signature.parameters[1].token);
                if (body.borrowed_element_ctor() && edge.kind != LinkedKind::AsElementReference)
                    unsupported("unsupported span constructor call");
                if (edge.kind == LinkedKind::Capability) fold_capability(fn, pc);
                break;
            }
            case 0xfe15:
                if (!body.json_ctor() && !body.reader_ctor() && !body.stream_segment() &&
                    !body.wide_int_owner_method() && !body.wide_int_hash_combine() &&
                    fn.method->type != "System.Text.Rune") unsupported("unsupported external initobj");
                [[fallthrough]];
            case 0x71: case 0x81: case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x80: case 0xd0:
                if (!value_edge(body, ins, edge)) unsupported("unsupported external value access");
                if ((edge.field == LinkedField::DecimalStatic || edge.field == LinkedField::HashSeed) && ins.op == 0x7e) {
                    const auto init = module.classes.at(fn.owner).initializer;
                    edge.target = add(module.image, definition(module.image, init), 0, true);
                }
                break;
            case 0x72:
                if (!is_core(module) && !body.json_depth_setter() && !body.json_error_helper() &&
                    !xml_literal_result(module, *fn.method) && !xml_literal_reader(module, *fn.method)) {
                    MemberIdentity ctor;
                    const bool one_arg = pc + 1 < fn.code.size() &&
                        application_exception_reference(body, fn.code[pc + 1], ctor) &&
                        ctor.signature == Bytes{0x20, 1, 1, 14};
                    const auto next_op = pc + 1 < fn.code.size() ? fn.code[pc + 1].op : 0u;
                    const bool push_inner = (next_op >= 0x02 && next_op <= 0x09) || next_op == 0x0e ||
                                            next_op == 0x11 || next_op == 0x14;
                    const bool two_arg = !one_arg && push_inner && pc + 2 < fn.code.size() &&
                        application_exception_reference(body, fn.code[pc + 2], ctor) &&
                        ctor.signature.size() >= 2 && ctor.signature[1] == 2;
                    if (!one_arg && !two_arg) unsupported("unsupported foreign literal");
                }
                edge.kind = LinkedKind::Literal;
                edge.signature.result = {Kind::String};
                edge.text = metadata::UserStringHeap(module.pe).read(
                    ins.operand, fn.method->il_offset + ins.il + 1, 1024);
                break;
            case 0x8c: {
                if (body.wide_int_min_max() || body.wide_int_hash_combine()) {
                    if (!value_edge(body, ins, edge)) unsupported("invalid linked wide box");
                    break;
                }
                if ((ins.operand >> 24) == 2) {
                    if (!value_edge(body, ins, edge)) unsupported("invalid linked value box");
                    if (body.json_token_error()) validate_enum_storage(module, ins.operand);
                    break;
                }
                const size_t slot = body.range_thrower() ? 1u : 0u;
                if (!argument || !is_core(module) || (ins.operand >> 24) != 27 ||
                    blob(module, 27, ins.operand & 0xffffffu, 0) != Bytes{0x1e, 0} ||
                    slot >= body.slots.parameters.size() || body.slots.parameters[slot] != argument ||
                    slot >= fn.signature.parameters.size())
                    unsupported("unsupported closed scalar box");
                edge.kind = LinkedKind::Box;
                edge.element = argument;
                edge.signature = {{Kind::Object}, {fn.signature.parameters[slot]}, false};
                break;
            }
            default:
                unsupported("unsupported external IL operation");
            }
            body.edges.emplace(ins.il, std::move(edge));
        }
        if ((body.sync_factory() || body.sync_initializer()) && !sync_factory_body(body))
            unsupported("invalid synchronized stream factory body");
        if (body.flush_worker() && !stream_work::shape(body))
            unsupported("invalid synchronized flush task body");
        if (body.apm_worker() && !stream_apm::shape(body))
            unsupported("invalid synchronized buffer APM body");
        if (body.sync_stream_receiver() && !sync_stream_lock(body))
            unsupported("invalid synchronized stream critical section");
        if (order && body.edges.empty()) unsupported("missing constrained comparison");
    }

    LinkedModules& modules_;
    std::deque<LinkedFunction>& functions_;
    size_t& bytes_;
    std::map<const Module*, bool> core_;
    StreamRoute stream_route_ = StreamRoute::Memory;
    using Instance = std::tuple<const Method*, uint8_t, Bytes, Bytes, std::vector<LinkedEnum>, Kind, uint32_t>;
    std::map<Instance, const LinkedFunction*> visited_;
    std::set<const LinkedStreamArray*> charged_arrays_;
    std::set<const LinkedSpanTransfer*> charged_spans_;
    std::vector<uint8_t> arguments_;
};

}  // namespace

#include "vm/typed/dispatch_capture_bind.inc"

bool valid_stream_memory_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    LinkedEdge expected;
    const LinkedSpanTransfer* view = nullptr;
    return (body.async_memory() || body.value_factory()) && valid_linked_internal(body) &&
           stream_async::memory_edge(body, ins, expected, view, nullptr) && expected.kind == edge.kind &&
           !edge.target && !edge.exception && !edge.element && edge.text.empty() &&
           edge.field == LinkedField::None && expected.data == edge.data &&
           expected.service == edge.service && indirect::equal(expected.signature, edge.signature);
}

StreamApmRole stream_apm_role(const Method& method) {
    using R = StreamApmRole;
    const auto& name = method.name;
    const auto& type = method.type;
    if (type == "System.IO.Stream") {
        if (name == "BeginEndReadAsync") return R::BeginEndRead;
        if (name == "BeginEndWriteAsync") return R::BeginEndWrite;
        if (name == "BeginRead") return R::BaseBeginRead;
        if (name == "BeginWrite") return R::BaseBeginWrite;
        if (name == "BeginReadInternal") return R::BeginRead;
        if (name == "BeginWriteInternal") return R::BeginWrite;
        if (name == "EndRead") return R::EndRead;
        if (name == "EndWrite") return R::EndWrite;
        if (name == "RunReadWriteTaskWhenReady") return R::Ready;
        if (name == "RunReadWriteTask") return R::Start;
        if (name == "FinishTrackingAsyncOperation") return R::Release;
    } else if (type == "System.IO.Stream+SyncStream") {
        if (name == "BeginRead") return R::SyncBeginRead;
        if (name == "BeginWrite") return R::SyncBeginWrite;
        if (name == "EndRead") return R::SyncEndRead;
        if (name == "EndWrite") return R::SyncEndWrite;
    } else if (type == "System.IO.Stream+NullStream") {
        if (name == "BeginRead") return R::NullBeginRead;
        if (name == "BeginWrite") return R::NullBeginWrite;
        if (name == "EndRead") return R::NullEndRead;
        if (name == "EndWrite") return R::NullEndWrite;
    } else if (type == "System.IO.Stream+<>c") {
        if (name == "<BeginEndReadAsync>b__50_0") return R::BeginReadDelegate;
        if (name == "<BeginEndWriteAsync>b__63_0") return R::BeginWriteDelegate;
        if (name == "<BeginEndReadAsync>b__50_1") return R::EndReadDelegate;
        if (name == "<BeginEndWriteAsync>b__63_1") return R::EndWriteDelegate;
        if (name == "<BeginReadInternal>b__41_0") return R::ReadDelegate;
        if (name == "<BeginWriteInternal>b__53_0") return R::WriteDelegate;
        if (name == "<RunReadWriteTaskWhenReady>b__54_0") return R::ReadyDelegate;
    } else if (type == "System.Threading.Tasks.TaskFactory`1") {
        if (name == "FromAsyncTrim") return R::Trim;
    } else if (type == "System.Threading.Tasks.TaskFactory`1+FromAsyncTrimPromise`1") {
        if (name == ".ctor") return R::PromiseCtor;
        if (name == "CompleteFromAsyncResult") return R::PromiseCallback;
        if (name == "Complete") return R::PromiseComplete;
    } else if (type == "System.IO.Stream+ReadWriteTask") {
        if (name == ".ctor") return R::WorkCtor;
        if (name == "ClearBeginState") return R::Clear;
        if (name == "InvokeAsyncCallback") return R::WorkInvoke;
        if (name == "System.Threading.Tasks.ITaskCompletionAction.Invoke") return R::WorkComplete;
    }
    return R::None;
}

bool valid_stream_pool_entry(const LinkedFunction& body, const Instruction& ins) {
    return body.synchronized_buffer() && valid_linked_internal(body) &&
           stream_apm::pool_entry(body, ins);
}

bool valid_stream_apm_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    LinkedEdge expected;
    const Method* target = nullptr;
    uint8_t target_arg = 0;
    if (!stream_apm::project(body, ins, expected, target, target_arg) || expected.kind != edge.kind ||
        edge.exception || edge.element || !edge.text.empty() || edge.field != LinkedField::None ||
        expected.data != edge.data || expected.service != edge.service ||
        !indirect::equal(expected.signature, edge.signature)) return false;
    if (!target) return !edge.target;
    return edge.target && edge.target->function.method == target && edge.target->module == body.module &&
        edge.target->stream_route == body.stream_route && edge.target->bindings == body.bindings &&
        (!target_arg || edge.target->apm_write() == (target_arg == 0x11u)) &&
        valid_linked_internal(*edge.target);
}

bool valid_stream_work_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    LinkedEdge expected;
    const Method* target = nullptr;
    if (!stream_work::project(body, ins, expected, target) || expected.kind != edge.kind ||
        edge.exception || edge.element || !edge.text.empty() || edge.field != LinkedField::None ||
        expected.data != edge.data || expected.service != edge.service ||
        !indirect::equal(expected.signature, edge.signature)) return false;
    if (!target) return !edge.target;
    return edge.target && edge.target->function.method == target && edge.target->module == body.module &&
        edge.target->stream_route == body.stream_route && edge.target->bindings == body.bindings &&
        valid_linked_internal(*edge.target);
}

bool valid_stream_task_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    LinkedEdge expected;
    return (body.async_override() || body.task_helper()) && valid_linked_internal(body) &&
           stream_async::slot(body, ins, expected) && expected.kind == edge.kind &&
           !edge.target && !edge.exception && !edge.element && edge.text.empty() &&
           edge.field == LinkedField::None && expected.data == edge.data &&
           expected.service == edge.service && indirect::equal(expected.signature, edge.signature);
}

bool linked_guard_format(const Module& core, uint32_t caller, uint32_t target) {
    if (!linked_core_module(core) || caller >> 24 != 6 || target >> 24 != 6) return false;
    const auto& from = definition(core.image, caller);
    const auto& to = definition(core.image, target);
    if (from.type != range_type || (from.name != "ThrowNegative" && from.name != "ThrowLess") ||
        to.type != "System.SR" || to.name != "Format" ||
        to.parameter_count != (from.name == "ThrowLess" ? 4u : 3u)) return false;
    LinkedEdge edge;
    return service(edge, to, 0x28, signature(core.image, to), {}, from) &&
           edge.service == &to && edge.kind == LinkedKind::Format &&
           edge.signature.parameters.size() == to.parameter_count;
}

uint8_t linked_integer_tuple_request(const Module& module, uint32_t token, uint32_t* type_ref) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > tables.count(10) ||
        tables.string(tables.get(10, row, 1)) != ".ctor") return 0;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > tables.count(27) ||
        !Shape(module, tables.blob(tables.get(10, row, 2))).end({0x20, 2, 1, 0x13, 0, 0x13, 1})) return 0;
    Shape owner(module, tables.blob(tables.get(27, parent >> 3, 0)));
    auto head = owner;
    uint32_t ref = 0;
    if (!head.take({0x15, 0x11}) || !head.runtime("ValueTuple`2", "System", &ref)) return 0;
    const auto shape = head.end({2, 8, 8}) ? metadata::record_shape::tuple_tag(8, 8) : mixed_tuple(owner);
    if (!shape || (metadata::record_shape::is_tuple(shape) && !owner.end())) return 0;
    if (type_ref) *type_ref = ref;
    return shape;
}

bool valid_string_slice_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    if (!body.trim_helper() || body.function.method->name != "CreateTrimmedString" || !body.bindings ||
        !valid_linked_internal(body) || ins.op != 0x28 || ins.operand >> 24 != 6 ||
        ins.constraint || ins.tail || edge.kind != LinkedKind::StringSlice ||
        edge.target || edge.service || edge.exception || edge.element || edge.field != LinkedField::None ||
        !edge.data.empty() || !edge.text.empty()) return false;
    const auto& module = *body.module;
    const auto* graph = body.bindings->internal_substring(module, ins.operand);
    const Signature expected{{Kind::String}, {{Kind::I32}, {Kind::I32}}, true};
    return graph && &graph->target() == &definition(module.image, ins.operand) &&
           module.owners.at(ins.operand) == body.function.owner && indirect::equal(edge.signature, expected);
}

bool valid_stream_array_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    LinkedEdge expected;
    return stream_array_edge(body, ins, expected, nullptr) && expected.kind == edge.kind &&
        !edge.target && !edge.service && !edge.exception && !edge.element && edge.field == LinkedField::None &&
        edge.data.empty() && edge.text.empty() && indirect::equal(edge.signature, expected.signature);
}

bool valid_stream_span_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    LinkedEdge expected;
    return stream_span_edge(body, ins, expected, nullptr) && expected.kind == edge.kind &&
        !edge.target && !edge.service && !edge.exception && !edge.element && edge.field == LinkedField::None &&
        edge.data.empty() && edge.text.empty() && indirect::equal(edge.signature, expected.signature);
}

#include "vm/typed/linked_time_comparer_bind.inc"

bool linked_stream_service(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    return body.module && body.function.method && stream_type_edge(body, ins, edge);
}

// A non-overridable instance getter on a BeforeFieldInit class. Check
// the raw IL as well as the field MemberRef before permitting a read without
// type initialization. The instruction still runs in the shared interpreter.
bool linked_list_reader(const Module& module, const Method& method) {
    const bool array = method.name == "get_Capacity";
    if ((!array && method.name != "get_Count") ||
        method.flags != (array ? 0x0886 : 0x09e6) || method.impl_flags || method.calling_convention != 0x20 ||
        method.parameter_count || method.local_count || method.has_sections || method.il_size != (array ? 9u : 7u) ||
        !linked_list_load(module, method, 1, array ? LinkedField::ListItems : LinkedField::ListSize) ||
        signature(module.image, method) != Bytes{0x20, 0, 8}) return false;
    const metadata::ByteReader il(module.image.bytes, {method.il_offset, method.il_size});
    return il.read8(method.il_offset + method.il_size - 1) == 0x2a &&
           (!array || il.read8(method.il_offset + 7) == 0x69);
}

bool linked_list_load(const Module& module, const Method& method, uint32_t offset, LinkedField expected) {
    const bool array = expected == LinkedField::ListItems;
    if ((!array && expected != LinkedField::ListSize) || method.type != "System.Collections.Generic.List`1" ||
        method.calling_convention != 0x20 || (method.flags & 0x10u) || !offset ||
        offset > method.il_size || method.il_size - offset < (array ? 6u : 5u) ||
        !linked_core_module(module) || &definition(module.image, method.token) != &method) return false;
    const auto& t = module.tables;
    const auto owner = module.owners.at(method.token);
    const auto row = owner & 0xffffffu;
    const auto& cls = module.classes.at(owner);
    if (!cls.generic || cls.enclosing || cls.attributes != 0x102001u ||
        t.string(t.get(2, row, 1)) != "List`1" || t.string(t.get(2, row, 2)) != "System.Collections.Generic" ||
        (cls.base >> 24) != 2 || t.string(t.get(2, cls.base & 0xffffffu, 1)) != "Object" ||
        t.string(t.get(2, cls.base & 0xffffffu, 2)) != "System") return false;

    const metadata::ByteReader il(module.image.bytes, {method.il_offset, method.il_size});
    // A borrow of _items must be consumed by the immediately following
    // ldlen. A local, an intervening call or an array write needs a different
    // lifetime proof and is outside this projection.
    const size_t at = method.il_offset + offset;
    if (il.read8(at - 1) != 0x02 || il.read8(at) != 0x7b ||
        (array && il.read8(at + 5) != 0x8e)) return false;
    const auto token = il.read32(at + 1);
    const auto member = token & 0xffffffu;
    if ((token >> 24) != 10 || !member || member > t.count(10) ||
        t.string(t.get(10, member, 1)) != (array ? "_items" : "_size") ||
        blob(module, 10, member, 2) != (array ? Bytes{6, 0x1d, 0x13, 0} : Bytes{6, 8}))
        return false;
    const auto parent = t.get(10, member, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return false;
    const auto spec = metadata::read_type_spec(module.pe, t, 0x1b000000u | (parent >> 3), {1, 0});
    const auto& parts = spec.type.children;
    using E = metadata::ElementType;
    if (spec.type.kind != E::GenericInst || parts.size() != 2 || parts[0].kind != E::Class ||
        parts[0].type_token != owner || parts[1].kind != E::Var || parts[1].variable != 0) return false;

    // The storage adapter describes the complete instance layout.
    // Static fields have no instance backing offset.
    const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    constexpr std::array<std::string_view, 3> fields{"_items", "_size", "_version"};
    size_t i = 0;
    for (auto field = t.get(2, row, 4); field < end; ++field) {
        const auto flags = t.get(4, field, 0);
        if (flags & 0x10u) continue;
        if (flags != 3 || i >= fields.size() || t.string(t.get(4, field, 1)) != fields[i] ||
            blob(module, 4, field, 2) != (i ? Bytes{6, 8} : Bytes{6, 0x1d, 0x13, 0})) return false;
        ++i;
    }
    return i == fields.size();
}

bool linked_constructor_instruction(const Instruction& ins, const LinkedFunction& body) {
    const auto parameters = body.function.signature.parameters.size();
    // Neither the private result slot nor the receiver can be reassigned.
    const auto op = ins.op;
    if ((op >= 0x02 && op <= 0x05) || op == 0x0e || op == 0xfe09)
        return ins.operand <= parameters;
    if (body.apm_worker()) return true;
    if (body.offset_ticks_ctor()) return op == 0 || op == 0x28 || op == 0x73 || op == 0x2a;
    if (op == 0 || op == 0x7d || op == 0x2a) return true;
    if (body.sync_initializer()) return op == 0x28 && ins.il == 1;
    if (body.string_handle_ctor()) return op == 0x28 && ins.il == 2;
    if (body.time_ctor() && body.time_kind() == Kind::DateTimeOffset) return false;
    if (body.receiver == linked_int128_address || body.receiver == linked_uint128_address ||
        body.wide_int_tuple_ctor()) return false;
    if (body.wide_int_span_ctor()) return linked_wide_int::span_ctor_instruction(ins, body);
    if (body.exception_initializer())
        return op == 0x20 || op == 0x25 || op == 0x26 || op == 0x28 || op == 0x2d || op == 0x3a;
    if (body.reader_ctor()) return op == 0x28 || op == 0x73 || op == 0x7b || op == 0x7c ||
        op == 0xfe15 || op == 0x7e || op == 0x6a || (op >= 0x15 && op <= 0x20) ||
        ((op == 0x2d || op == 0x3a) && ins.target < body.function.code.size() &&
         body.function.code[ins.target].il > ins.il);
    if (body.rune_ctor()) {
        // The Char overload caches the UInt32 before validating it. The
        // signed and pair overloads delegate initialization with call .ctor.
        return ((op == 0x06 || op == 0x0a) && body.function.locals.size() == 1 && !ins.operand) ||
               (op >= 0x15 && op <= 0x20) || op == 0x28 || op == 0x2c || op == 0x2d;
    }
    if (body.json_ctor()) return parameters == 1 &&
        (op == 0x16 || op == 0x6a || op == 0x7c || op == 0xfe15);
    if (body.time_ctor() && body.time_kind() == Kind::DateTime &&
        body.function.method->flags == 0x1886u)
        return op == 0x0f || op == 0x18 || op == 0x1f || op == 0x21 || op == 0x28 ||
               op == 0x36 || op == 0x58 || op == 0x5a || op == 0x60 || op == 0x62 ||
               op == 0x6a || op == 0x6e;
    if (body.time_ctor() && body.time_kind() == Kind::TimeSpan && parameters >= 3)
        return linked_time::component_constructor_instruction(body, ins);
    if (body.time_ctor() && parameters >= 2) {
        // Public constructors call scalar helpers and may either construct a
        // temporary value or forward this to their own storage constructor.
        return op == 0x28 || op == 0x73 || op == 0x16;
    }
    // The checked signed-tick constructor can throw before publishing a
    // destination. The normal graph verifier checks the literal and calls.
    if (body.time_kind() == Kind::TimeOnly && parameters == 1 &&
        body.slots.parameters.size() == 1 && body.slots.parameters.front() == 10 &&
        (op == 0x72 || op == 0x28 || op == 0x73 || op == 0x7a)) return true;
    if (parameters == 5 && body.receiver == Type{Kind::DecimalAddress}) {
        if (op == 0x28) {
            // Keep the unpublished receiver isolated from arbitrary calls.
            const auto& module = *body.module;
            const auto row = ins.operand & 0xffffffu;
            if (ins.operand >> 24 != 43 || !row || row > module.tables.count(43)) return false;
            const auto coded = module.tables.get(43, row, 0);
            if ((coded & 1u) || (coded >> 1) > 0xffffffu) return false;
            const auto& target = definition(module.image, 0x06000000u | (coded >> 1));
            return timeout_closure(body, target, blob(module, 43, row, 1)) == 8;
        }
        return (op >= 0x15 && op <= 0x20) || op == 0x72 || op == 0x6e ||
               op == 0x58 || op == 0x60 || op == 0x62 || op == 0x7b ||
               ((op == 0x2c || op == 0x39) && ins.target < body.function.code.size() &&
                body.function.code[ins.target].il > ins.il);
    }
    if (parameters == 2) return op == 0x71 || op == 0x81;
    if (body.borrowed_element_ctor()) {
        // The readonly overload calls Unsafe.AsRef with its existing borrow.
        return (op >= 0x15 && op <= 0x20) || (op == 0x28 && !body.borrow->writable()) ||
               op == 0x71 || op == 0x81;
    }
    return parameters == 1 && (((op == 0x10 || op == 0xfe0b) && ins.operand == 1) ||
        (op >= 0x15 && op <= 0x21) || (op >= 0x2b && op <= 0x44) ||
        op == 0x65 || op == 0x66 || op == 0x6a || op == 0x6e);
}

bool linked_value_ctor(const LinkedFunction& body) {
    if (body.string_handle_ctor() || body.thread_handle_ctor() || body.sync_initializer() || body.apm_worker())
        return valid_linked_internal(body);
    if (body.exception_initializer())
        return body.function.method->name == ".ctor" && valid_linked_internal(body);
    if (body.json_ctor() || body.reader_ctor()) return valid_linked_internal(body);
    if (body.borrow) return valid_span_ctor(body);
    if (body.time_receiver() || body.time_tuple_ctor() || body.wide_int_ctor() ||
        body.wide_int_tuple_ctor() || body.wide_int_span_ctor())
        return body.function.method && body.function.method->name == ".ctor" && valid_linked_internal(body);
    if (body.rune_ctor()) {
        const auto& fn = body.function;
        LinkedSignature expected;
        return body.module && body.arguments.empty() && fn.origin == &body.module->image &&
            body.scope.image == fn.origin && body.scope.entry == fn.method->token &&
            fn.method == &definition(*fn.origin, fn.method->token) && !body.borrow &&
            body.module->owners.at(fn.method->token) == fn.owner &&
            linked_rune_signature(*body.module, *fn.method, expected) &&
            fn.locals == body.module->locals(*fn.method) &&
            indirect::equal(fn.signature, expected.signature) && indirect::equal(body.slots.signature, fn.signature) &&
            expected.parameters == body.slots.parameters && expected.result == body.slots.result &&
            !body.slots.readonly_parameters && !body.slots.out_parameters;
    }
    if (!decimal_owner(body)) return false;
    const auto& fn = body.function;
    const auto& method = *fn.method;
    if (method.name != ".ctor" || method.impl_flags || !method.il_size ||
        method.has_sections || method.local_count || method.calling_convention != 0x20 ||
        method.parameter_count != fn.signature.parameters.size()) return false;
    DecimalShape shape;
    if (!decimal_shape(signature(*fn.origin, method), true, shape)) return false;
    // Only the private copying constructor can borrow another Decimal.
    const bool scalar = method.parameter_count == 1 || method.parameter_count == 5;
    return (scalar ? method.flags == 0x1886u && shape.tokens.empty() :
            method.flags == 0x1881u && shape.tokens == std::vector<uint32_t>{fn.owner}) &&
        indirect::equal(shape.slots.signature, fn.signature) &&
        shape.slots.parameters == body.slots.parameters && shape.slots.result == body.slots.result;
}

std::shared_ptr<const LinkedGraph> LinkedGraph::json_span_call(const LinkedFunction& body,
                                                                const Instruction& ins) {
    uint32_t owner = 0;
    SpanOrderRequest req;
    const auto* core = json_span_definition(body, ins, owner, req);
    if (!core) return {};
    auto order = std::make_shared<LinkedSpanOrder>(*core, owner, req);
    return std::shared_ptr<const LinkedGraph>(
        new LinkedGraph(nullptr, body.module->image, ins.operand, body.function, std::move(order)));
}

LinkedTarget linked_json_helper(const LinkedFunction& body, const Instruction& ins) {
    const Module* module = nullptr;
    const auto* method = json_call_method(body, ins, module);
    return method ? LinkedTarget{&module->image, method, {}} : LinkedTarget{};
}

bool valid_linked_value_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    LinkedEdge expected;
    if (!value_edge(body, ins, expected)) return false;
    if ((expected.field == LinkedField::DecimalStatic || expected.field == LinkedField::HashSeed) && ins.op == 0x7e) {
        const auto* init = edge.target;
        if (!init || init->module != body.module || init->bindings != body.bindings ||
            init->function.owner != body.function.owner || !init->function.method ||
            init->function.method->name != ".cctor" || !valid_linked_internal(*init)) return false;
    } else if (edge.target) return false;
    return edge.kind == expected.kind && edge.field == expected.field &&
        !edge.service && !edge.exception && edge.element == expected.element && edge.text.empty() &&
        edge.data == expected.data && indirect::equal(edge.signature, expected.signature);
}

bool valid_linked_internal(const LinkedFunction& body) {
    const auto& fn = body.function;
    if (!body.module || !fn.method || fn.origin != &body.module->image ||
        body.scope.image != fn.origin || body.scope.entry != fn.method->token) return false;
    const auto& module = *body.module;
    const auto& method = *fn.method;
    const auto owner = module.owners.find(method.token);
    if (owner == module.owners.end() || owner->second != fn.owner ||
        &definition(module.image, method.token) != &method) return false;
    if (method.name == ".cctor") return decimal_initializer(body) || (body.wide_int_hash_helper() && linked_wide_int::valid_body(body));
    if (body.wide_int_call() && !(body.time_ctor() && body.receiver == linked_int128_address))
        return linked_wide_int::valid_body(body);
    if (body.time_comparer()) return comparer_bind::valid(body);
    if (body.utf8_parser() || body.utf8_helper() || body.utf8_formats()) return utf8_body(body);
    if (body.json_span_empty())
        return body.bindings && body.arguments.declaring == Bytes{5} && body.arguments.method.empty() &&
               body.arguments.enum_types.empty() && body.receiver == Type{} && !body.borrow &&
               json_span_signature(module, method) && fn.locals == std::vector<Type>{{Kind::ReadOnlyByteSpan}} &&
               body.slots.result == 0x15 && body.slots.parameters.empty() && !fn.signature.instance &&
               fn.signature.parameters.empty() && indirect::equal(fn.signature, body.slots.signature);
    if (!linked_core_module(module)) {
        LinkedSignature expected;
        if (body.json_parse_integer())
            return body.bindings && body.arguments.empty() && !body.borrow && body.receiver == Type{} &&
                   fn.locals == std::vector<Type>{linked_integer_text::local(body.json_parse_integer()), {Kind::I32}} &&
                   json_integer_core(module, method, expected) && indirect::equal(fn.signature, expected.signature) &&
                   indirect::equal(body.slots.signature, expected.signature) && body.slots.result == expected.result &&
                   body.slots.parameters == expected.parameters && body.slots.out_parameters == expected.out_parameters &&
                   !body.slots.readonly_parameters;
        if (body.json_error_helper() || body.json_string_test())
            return body.bindings && body.receiver == Type{} && body.arguments.empty() &&
                   (body.json_format_error() ? fn.locals == std::vector<Type>{{Kind::String}} : fn.locals.empty()) &&
                   linked_static_body(method) && (body.json_string_test() ?
                       json_string_test_signature(module, method, expected) : json_error_shape(module, method, expected)) &&
                   indirect::equal(fn.signature, expected.signature) &&
                   indirect::equal(body.slots.signature, expected.signature) &&
                   body.slots.parameters == expected.parameters && body.slots.result == expected.result;
        if (body.json_receiver()) {
            Type receiver;
            if (body.reader_iteration()) {
                std::vector<Type> locals;
                return body.bindings && body.arguments.empty() && body.enum_slots.empty() &&
                    json_iteration_signature(module, method, *body.bindings, expected, receiver, locals) &&
                    fn.locals == locals && receiver == body.receiver && indirect::equal(fn.signature, expected.signature) &&
                    indirect::equal(body.slots.signature, expected.signature) && body.slots.result == expected.result &&
                    body.slots.parameters == expected.parameters && !body.slots.readonly_parameters &&
                    body.slots.out_parameters == expected.out_parameters;
            }
            return body.bindings && fn.locals.empty() && body.enum_slots.empty() &&
                json_signature(module, method, *body.bindings, expected, receiver) &&
                receiver == body.receiver && indirect::equal(fn.signature, expected.signature) &&
                indirect::equal(body.slots.signature, expected.signature) && body.slots.result == expected.result &&
                body.slots.parameters == expected.parameters && !body.slots.readonly_parameters &&
                !body.slots.out_parameters;
        }
        return body.bindings && body.arguments.empty() && body.receiver == Type{} && !body.borrow &&
            fn.locals.empty() && linked_external_bytes(module, method, *body.bindings, expected) &&
            indirect::equal(fn.signature, expected.signature) && indirect::equal(body.slots.signature, expected.signature) &&
            body.slots.parameters == expected.parameters && body.slots.result == expected.result &&
            !body.slots.readonly_parameters && !body.slots.out_parameters;
    }
    if (method.type == "System.DateTime" && method.name == "ThrowDateArithmetic") {
        const Signature expected{{}, {{Kind::I32}}, false};
        return body.receiver == Type{} && body.arguments.empty() && !body.borrow &&
               method.flags == 0x91 && !method.impl_flags && !method.has_sections && method.il_size &&
               method.local_count == 1 && method.parameter_count == 1 &&
               linked_time::storage(module, fn.owner, *linked_time::layout(method.type)) &&
               signature(module.image, method) == Bytes{0, 1, 1, 8} &&
               fn.locals == std::vector<Type>{{Kind::String}} && module.locals(method) == fn.locals &&
               body.slots.parameters == Bytes{8} && body.slots.result == 1 &&
               !body.slots.out_parameters && !body.slots.readonly_parameters &&
               indirect::equal(fn.signature, expected) && indirect::equal(body.slots.signature, expected);
    }
    if (body.thread_schedule()) {
        LinkedSignature expected;
        return body.bindings && body.receiver == Type{} && !body.borrow && fn.locals.empty() &&
            body.arguments.empty() && body.enum_slots.empty() &&
            thread_schedule_signature(module, method, expected) &&
            indirect::equal(fn.signature, expected.signature) &&
            indirect::equal(body.slots.signature, expected.signature) &&
            body.slots.parameters == expected.parameters && body.slots.result == expected.result &&
            !body.slots.readonly_parameters && !body.slots.out_parameters;
    }
    const bool factory = method.type == "System.DateTime" && method.name == "CreateUnchecked";
    if (body.time_call() || body.time_tuple_ctor() || factory ||
        (method.type == "System.Math" && method.name == "DivRem")) {
        LinkedSignature expected;
        if (body.time_static()) {
            if (!linked_time::static_method(module, method, true, expected)) return false;
        } else if (body.time_conversion()) {
            if (!linked_time::conversion_method(module, method, true, expected) &&
                !timeout_conversion(module, method, expected)) return false;
            const Type receiver = expected.signature.instance ?
                Type{linked_time::layout(method.type)->address} : Type{};
            if (body.receiver != receiver) return false;
        } else if (body.time_receiver()) {
            if (!linked_time::time_method(module, method, true, expected) ||
                body.receiver != linked_time::receiver(method.type)) return false;
        } else if (body.time_tuple_ctor()) {
            if (!body.bindings || !valid_enum_slots(*body.bindings, body.arguments) ||
                !linked_time::tuple_method(module, method, body.arguments.declaring, expected)) return false;
        } else if (factory) {
            if (!body.arguments.empty() || body.receiver != Type{} ||
                !linked_time::date_factory(module, method, expected)) return false;
        } else if (!body.arguments.empty() || body.receiver != Type{} ||
                   !linked_time::div_rem(module, method, expected)) return false;
        const bool named_local = body.time_kind() == Kind::DateOnly || body.time_kind() == Kind::DateTimeOffset ||
            body.time_conversion() || body.time_object_argument() ||
            (body.time_kind() == Kind::TimeOnly && body.date_parts());
        std::vector<Type> span_locals;
        const bool locals = body.date_shift() ?
            linked_span_locals(module, method, span_locals) && fn.locals == span_locals :
            body.offset_tick_local() ? linked_time::signed_tick_local(module, method) :
            named_local && method.local_count ?
                fn.locals.size() == method.local_count && fn.locals == linked_time::time_locals(body) :
                fn.locals == module.locals(method);
        return !body.borrow && locals &&
               indirect::equal(fn.signature, expected.signature) && indirect::equal(body.slots.signature, expected.signature) &&
               body.slots.parameters == expected.parameters && body.slots.result == expected.result &&
               !body.slots.readonly_parameters && body.slots.out_parameters == expected.out_parameters;
    }
    if (body.exception_initializer()) {
        LinkedSignature expected;
        return body.arguments.empty() && !body.borrow && fn.locals.empty() &&
            exception_init_signature(module, method, expected) &&
            indirect::equal(fn.signature, expected.signature) && indirect::equal(body.slots.signature, expected.signature) &&
            body.slots.parameters == expected.parameters && body.slots.result == expected.result &&
            !body.slots.readonly_parameters && !body.slots.out_parameters;
    }
    if (body.builder_receiver()) {
        LinkedSignature expected;
        if (!builder_signature(module, method, expected)) return false;
        if (method.local_count ? fn.locals != std::vector<Type>{{Kind::Builder}, {Kind::I32}} :
                                 !fn.locals.empty()) return false;
        return indirect::equal(fn.signature, expected.signature) &&
            indirect::equal(body.slots.signature, expected.signature) &&
            body.slots.parameters == expected.parameters && body.slots.result == expected.result &&
            !body.slots.readonly_parameters && !body.slots.out_parameters;
    }
    if (body.thread_state_frame()) {
        LinkedSignature expected;
        Type receiver;
        return body.bindings && fn.locals.empty() && !body.borrow && body.arguments.empty() &&
            body.enum_slots.empty() && thread_state_signature(module, method, expected, receiver) &&
            body.receiver == receiver && indirect::equal(fn.signature, expected.signature) &&
            indirect::equal(body.slots.signature, expected.signature) && body.slots.parameters == expected.parameters &&
            body.slots.result == expected.result && !body.slots.readonly_parameters && !body.slots.out_parameters;
    }
    if (body.current_thread() || body.current_thread(true)) {
        const bool initialize = body.current_thread(true);
        const Signature expected{current_thread_type, {}, false};
        return body.bindings && current_thread_method(module, method, initialize) &&
            fn.locals == std::vector<Type>(initialize ? 1 : 0, current_thread_type) &&
            body.receiver == Type{} && !body.borrow && body.arguments.empty() && body.enum_slots.empty() &&
            indirect::equal(fn.signature, expected) && indirect::equal(body.slots.signature, expected) &&
            body.slots.parameters.empty() && body.slots.result == 0x12 &&
            !body.slots.readonly_parameters && !body.slots.out_parameters;
    }
    if (linked_thread_receiver(body)) {
        const Signature expected{{Kind::I32}, {}, true};
        return thread_id_reader(module, method) && fn.locals.empty() && !body.borrow &&
            body.arguments.empty() && body.enum_slots.empty() && indirect::equal(fn.signature, expected) &&
            indirect::equal(body.slots.signature, expected) && body.slots.parameters.empty() &&
            body.slots.result == 8 && !body.slots.readonly_parameters && !body.slots.out_parameters;
    }
    if (body.calendar_receiver()) {
        LinkedSignature expected;
        const auto declaration = method.name == "get_AlgorithmType" ?
            calendars::algorithm_owner(body.receiver.token) : calendars::Base;
        return body.receiver.token < calendars::Count && fn.locals.empty() &&
            calendar_method(module, method, expected) == Type{Kind::CalendarReference, declaration} &&
            indirect::equal(fn.signature, expected.signature) && indirect::equal(body.slots.signature, expected.signature) &&
            body.slots.parameters == expected.parameters && body.slots.result == expected.result &&
            !body.slots.readonly_parameters && !body.slots.out_parameters;
    }
    if (body.list_receiver()) {
        const Signature expected{{Kind::I32}, {}, true};
        return linked_list_reader(module, method) && fn.locals.empty() &&
            indirect::equal(fn.signature, expected) && indirect::equal(body.slots.signature, expected) &&
            body.slots.parameters.empty() && body.slots.result == 8 && !body.slots.readonly_parameters && !body.slots.out_parameters;
    }
    if (body.copy_validator() || (method.type == "System.Type" && !body.type_from_handle())) {
        LinkedSignature expected;
        return body.receiver == Type{} && !body.borrow && body.arguments.empty() && fn.locals.empty() &&
            (body.copy_validator() ? stream_base_signature(module, method, expected) :
                                     runtime_comparison(module, method, expected)) &&
            indirect::equal(fn.signature, expected.signature) &&
            indirect::equal(body.slots.signature, expected.signature) && body.slots.parameters == expected.parameters &&
            body.slots.result == expected.result && !body.slots.readonly_parameters && !body.slots.out_parameters;
    }
    if (body.apm_worker()) {
        LinkedSignature expected;
        std::vector<Type> locals;
        Type receiver;
        return !body.borrow && body.arguments.empty() && body.enum_slots.empty() &&
               stream_apm::worker(module, method, !body.apm_write(), expected, receiver, locals) &&
               receiver == body.receiver && fn.locals == locals &&
               indirect::equal(fn.signature, expected.signature) &&
               indirect::equal(body.slots.signature, expected.signature) &&
               body.slots.parameters == expected.parameters && body.slots.result == expected.result &&
               body.slots.readonly_parameters == expected.readonly_parameters && !body.slots.out_parameters;
    }
    if (body.task_helper() || (body.flush_worker() && !body.synchronized_flush())) {
        LinkedSignature expected;
        std::vector<Type> locals;
        Type receiver;
        return !body.borrow && body.arguments.empty() && body.enum_slots.empty() &&
               (body.flush_worker() ? stream_work::worker(module, method, expected, receiver) :
                                      stream_async::helper(module, method, expected, receiver, locals)) &&
               receiver == body.receiver &&
               fn.locals == locals && indirect::equal(fn.signature, expected.signature) &&
               indirect::equal(body.slots.signature, expected.signature) && body.slots.parameters == expected.parameters &&
               body.slots.result == expected.result && !body.slots.readonly_parameters && !body.slots.out_parameters;
    }
    if (body.sync_factory() || body.sync_initializer()) {
        LinkedSignature expected;
        const auto receiver = body.sync_initializer() ? io_record::stream_type : Type{};
        return !body.borrow && body.receiver == receiver && body.arguments.empty() && body.enum_slots.empty() &&
            fn.locals.empty() && sync_factory_signature(module, method, expected) &&
            indirect::equal(fn.signature, expected.signature) && indirect::equal(body.slots.signature, expected.signature) &&
            body.slots.parameters == expected.parameters && body.slots.result == expected.result &&
            !body.slots.readonly_parameters && !body.slots.out_parameters;
    }
    if (body.stream_receiver()) {
        LinkedSignature expected;
        const auto receiver = body.null_stream_receiver() || body.sync_stream_receiver() ||
            body.synchronized_flush() || body.synchronized_buffer()
            ? io_record::stream_type : io_record::memory_stream;
        return body.receiver == receiver && !body.borrow && body.arguments.enum_types.empty() &&
            stream_signature(module, method, expected) &&
            (body.sync_stream_receiver() ? fn.locals == sync_stream_locals(body) :
             body.task_stream() ? fn.locals == stream_async::locals(method) :
             body.stream_snapshot()
                ? fn.locals == std::vector<Type>{{Kind::I32}, {Kind::ByteArray}, {Kind::ByteSpan}}
                : body.span_transfer() && !body.stream_writer()
                ? fn.locals == std::vector<Type>{{Kind::I32}, {Kind::ByteSpan}}
                : fn.locals == module.locals(method)) &&
            indirect::equal(fn.signature, expected.signature) &&
            indirect::equal(body.slots.signature, expected.signature) && body.slots.parameters == expected.parameters &&
            body.slots.result == expected.result && !body.slots.readonly_parameters &&
            body.slots.out_parameters == expected.out_parameters;
    }
    if (!body.arguments.empty() && !body.borrowed_span_receiver()) return false;
    if (body.borrow && (!body.borrowed_span_receiver() ||
        method.type != (body.borrow->writable() ? "System.Span`1" : "System.ReadOnlySpan`1"))) return false;
    if (body.string_handle_ctor()) {
        LinkedSignature expected;
        return !body.borrow && body.enum_slots.empty() && fn.locals.empty() &&
            body.receiver == Type{Kind::ReadOnlyObjectAddress, fn.owner} &&
            string_handle_signature(module, method, expected) && indirect::equal(fn.signature, expected.signature) &&
            indirect::equal(body.slots.signature, expected.signature) && body.slots.parameters == expected.parameters &&
            body.slots.result == 1 && !body.slots.readonly_parameters && !body.slots.out_parameters;
    }
    if (method.name == ".ctor")
        return (body.rune_ctor() || body.receiver == Type{Kind::DecimalAddress}) && linked_value_ctor(body);

    LinkedSignature expected;
    if (wide_owner(method.type)) {
        return body.arguments.empty() && !body.borrow && body.receiver == Type{} && body.enum_slots.empty() &&
               fn.locals.empty() && !body.slots.readonly_parameters && !body.slots.out_parameters &&
               wide_order_signature(module, method, expected) && indirect::equal(fn.signature, expected.signature) &&
               indirect::equal(body.slots.signature, expected.signature) && body.slots.parameters == expected.parameters &&
               body.slots.result == expected.result;
    }
    if (body.boxed_receiver()) {
        return convertible::implementation(module, method, expected) && !body.borrow && fn.locals.empty() &&
            !body.slots.readonly_parameters && !body.slots.out_parameters &&
            indirect::equal(fn.signature, expected.signature) && indirect::equal(body.slots.signature, expected.signature) &&
            body.slots.parameters == expected.parameters && body.slots.result == expected.result;
    }
    const bool integer = integer_reader(method);
    if (timeout_candidate(method) || integer) {
        if (!integer && body.slots.parameters.empty()) return false;
        const auto receiver = integer_receiver(method);
        return (integer ? integer_reader_signature(module, method, expected) :
                timeout_guard(module, method, body.slots.parameters.front(), expected)) &&
            body.receiver == (integer ? receiver : Type{}) && !body.slots.readonly_parameters &&
            !body.slots.out_parameters && fn.locals.empty() && indirect::equal(fn.signature, expected.signature) &&
            indirect::equal(body.slots.signature, expected.signature) && body.slots.parameters == expected.parameters &&
            body.slots.result == expected.result;
    }
    if (method.type == monitor_type || (method.type == null_argument && method.name == "ThrowIfNull")) {
        const bool valid = method.type == monitor_type
            ? monitor_signature(module, method, method.flags == 0x96, expected)
            : monitor_null_check(module, method, expected);
        return valid && !body.slots.readonly_parameters && !body.slots.out_parameters &&
            body.receiver == Type{} && indirect::equal(fn.signature, expected.signature) &&
            indirect::equal(body.slots.signature, expected.signature) &&
            fn.locals == std::vector<Type>(method.local_count, Type{Kind::I32}) &&
            body.slots.parameters == expected.parameters && body.slots.result == expected.result;
    }
    const bool character = char_signature(module, method, expected);
    const bool text = string_method_signature(module, method, expected) ||
                      string_guard_signature(module, method, expected);
    const bool span = linked_span_signature(module, method, expected) ||
        linked_byte_reference_signature(module, method, expected);
    if (body.enum_error() && (body.enum_slots.size() != 1 || body.enum_slots[0].position != 1 ||
        body.enum_slots[0].definition.image != &module.image ||
        !rounding::midpoint(module, body.enum_slots[0].definition.token))) return false;
    if (body.range_thrower()) {
        if (!body.arguments.empty() || body.borrow || !range_thrower_signature(module, method, expected)) return false;
    } else if (range_guard(module, method)) {
        if (!number_guard_signature(module, method, guard_tag(body), expected)) return false;
    } else if (body.sincos_pair()) {
        if (!linked_time::sincos_method(module, method, expected)) return false;
    } else if (method.type == "System.Runtime.CompilerServices.RuntimeHelpers" && method.name == "IsKnownConstant") {
        // String's UTF-16 predicates call the non-generic Char overload.
        // Keep its exact declaration distinct from the numeric MethodSpecs.
        if (!method.calling_convention) {
            const auto sig = signature(module.image, method);
            if (method.flags != 0x93 || method.impl_flags || !method.il_size || method.has_sections ||
                method.local_signature || method.local_count || method.parameter_count != 1 ||
                sig != Bytes{0, 1, 2, 3} || !linked_signature(sig, 0, true, expected)) return false;
        } else if (body.slots.parameters.size() != 1 ||
                   !rounding::known_constant(module, method, body.slots.parameters.front(), expected)) return false;
    } else if (!character && !text && !span && !rounding::project(module, method, expected) &&
               !buffer_helper(module, method, expected) &&
               !indexed_char_signature(module, method, expected) &&
               !linked_rune_signature(module, method, expected) &&
               !argument_helper_signature(module, method, expected) &&
               !linked_core_signature(module, method, method.calling_convention == 0x10 ? 0x11 : 0, expected))
        return false;
    Type receiver;
    if (expected.signature.instance && body.exponent_kind() != Kind::Void)
        receiver = body.exponent_address();
    else if (expected.signature.instance)
        receiver = {character ? Kind::CharAddress : text ? Kind::String :
                    span ? Kind::LinkedU32SpanAddress : method.type == "System.Text.Rune" ?
                    Kind::RuneAddress : Kind::DecimalAddress};
    if (method.local_count) {
        std::vector<Type> locals;
        if (body.rune_last_utf8()) locals = rune_reverse_locals();
        else if (body.trim_array_entry()) locals = {linked_trim_pointer, {Kind::CharAddress}};
        else if (body.rune_object_argument()) locals = {{Kind::Rune}};
        else if (!linked_span_locals(module, method, locals) && !decimal_locals(body, locals))
            locals = module.locals(method);
        if (fn.locals != locals) return false;
    } else if (!fn.locals.empty()) return false;
    return body.receiver == receiver && indirect::equal(fn.signature, expected.signature) &&
        indirect::equal(body.slots.signature, expected.signature) &&
        body.slots.parameters == expected.parameters && body.slots.result == expected.result &&
        body.slots.readonly_parameters == expected.readonly_parameters &&
        body.slots.out_parameters == expected.out_parameters;
}

// Rebind the edge in its originating module. A same-shaped slot or a trusted
// method at another location is insufficient authority for a borrowed address.
bool valid_linked_internal_call(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    if (edge.kind == LinkedKind::RangeComparer) {
        LinkedEdge expected;
        return !edge.target && !edge.service && !edge.exception && edge.field == LinkedField::None &&
               edge.text.empty() && range_comparer_edge(body, ins, expected) && edge.element == expected.element &&
               edge.data == expected.data && indirect::equal(edge.signature, expected.signature);
    }
    if (body.local_comparer()) return comparer_bind::local_call(body, ins, edge);
    if (body.thread_state_frame()) return checked_thread_state_call(body, ins, edge);
    if (body.wide_int_call() && !(body.time_ctor() && body.receiver == linked_int128_address))
        return linked_wide_int::valid_call_edge(body, ins, edge);
    if (!body.module || !body.function.method || body.function.origin != &body.module->image ||
        body.scope.image != body.function.origin || (ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73) ||
        edge.field != LinkedField::None || !edge.data.empty() || !edge.text.empty() || edge.element)
        return false;
    const auto& module = *body.module;
    if (!linked_core_module(module)) {
        if (body.reader_ctor() || body.json_depth_setter() || body.json_error_helper() || body.reader_iteration() ||
            body.json_parse_integer())
            return json_linked_call(body, ins, edge);
        if (body.json_capture()) return json_state_call(body, ins, edge);
        if (!xml_literal_reader(module, *body.function.method)) return linked_byte_helper_call(body, ins, edge);
        const auto* target = edge.target;
        return ins.op == 0x28 && ins.operand >> 24 == 10 && edge.kind == LinkedKind::Call &&
               !edge.service && !edge.exception && target && target->function.method &&
               target->receiver == Type{Kind::String} && target->function.method->name == "get_Chars" &&
               valid_linked_internal(*target) && indirect::equal(edge.signature, target->function.signature) &&
               valid_linked_closed_call(body, ins, *target);
    }
    if (edge.target && edge.target->task_helper()) {
        return (body.task_stream() || body.task_helper()) && valid_linked_internal(body) &&
            edge.kind == LinkedKind::Call && !edge.exception && !edge.service && !ins.constraint &&
            edge.target->module == &module && stream_async::child(body, ins) == edge.target->function.method &&
            valid_linked_internal(*edge.target) && indirect::equal(edge.signature, edge.target->function.signature);
    }
    if (ins.constraint && ins.op == 0x28) {
        const auto* target = edge.target;
        const auto& predicate = number_predicate(body, ins);
        const auto tag = guard_tag(body);
        const Signature expected{{Kind::I32}, {{tag < 10 ? Kind::I32 : Kind::I64}}, false};
        return edge.kind == LinkedKind::Call && target && !edge.service && !edge.exception &&
            target->module == &module && target->function.method == &predicate && target->arguments.empty() &&
            target->slots.parameters == Bytes{tag} && target->slots.result == 2 &&
            indirect::equal(edge.signature, expected) && indirect::equal(target->function.signature, expected);
    }
    const Method* method = nullptr;
    auto token = ins.operand;
    Bytes args;
    if (ins.constraint) {
        const auto* target = edge.target;
        if (body.time_comparer()) {
            return target && edge.kind == LinkedKind::Call && !edge.service && !edge.exception &&
                   target->module == &module && valid_linked_internal(*target) &&
                   comparer_bind::slot(body, ins, *target) &&
                   indirect::equal(edge.signature, target->function.signature);
        }
        return edge.kind == LinkedKind::Call && target && !edge.service && !edge.exception &&
            target->module == &module && target->function.method == timeout_target(body, ins) &&
            target->comparison_receiver() && valid_linked_internal(*target) &&
            indirect::equal(edge.signature, target->function.signature);
    }
    if (token >> 24 == 10) {
        const auto* borrow = body.utf8_parser() ? utf8_borrow(body, ins) :
            linked_rune_span_borrow(body.rune_span_kind());
        const auto element = body.utf8_hex() && !borrow ? 5u : linked_table_element(body.function.locals);
        method = linked_span_method(module, token, element, borrow);
        if (borrow) {
            const auto* target = edge.target;
            return method && ins.op == 0x28 && edge.kind == LinkedKind::Call && !edge.service && !edge.exception &&
                   target && target->module == &module && target->function.method == method &&
                   target->borrow == borrow && target->borrowed_span_receiver() &&
                   (!target->borrowed_span_slice() || body.rune_last_utf8()) &&
                   valid_linked_internal(*target) && indirect::equal(edge.signature, target->function.signature);
        }
    } else {
        if (token >> 24 == 43) {
            const auto row = token & 0xffffffu;
            args = blob(module, 43, row, 1);
            const auto coded = module.tables.get(43, row, 0);
            if ((coded & 1u) || args.empty() || (coded >> 1) > 0xffffffu) return false;
            token = 0x06000000u | (coded >> 1);
        }
        if ((token >> 24) != 6 || !(token & 0xffffffu) ||
            (token & 0xffffffu) > module.image.methods.size()) return false;
        method = &definition(module.image, token);
        if (method->type == "System.ReadOnlySpan`1" || method->type == "System.Span`1") return false;
    }
    if (body.sync_factory() || body.sync_initializer()) {
        const auto* target = edge.target;
        if (!method || !target || target->module != &module || target->bindings != body.bindings ||
            target->function.method != method || edge.service || edge.exception || !args.empty() ||
            !sync_factory_call(body, ins, *method) || !valid_linked_internal(*target)) return false;
        if (ins.op == 0x73)
            return edge.kind == LinkedKind::ValueCtor && target->sync_initializer() &&
                edge.signature.result == io_record::stream_type && !edge.signature.instance &&
                edge.signature.parameters == target->function.signature.parameters;
        return edge.kind == LinkedKind::Call && (body.sync_factory() || target->sync_initializer()) &&
            indirect::equal(edge.signature, target->function.signature);
    }
    if (!method || (!linked_module_access(*method, body.function.owner == module.owners.at(method->token)) &&
                    !buffer_access(body, *method))) return false;
    if (body.current_thread()) {
        const auto* target = edge.target;
        return ins.op == 0x28 && !ins.constraint && !ins.tail && ins.operand == method->token && args.empty() &&
            edge.kind == LinkedKind::Call && !edge.service && !edge.exception && target &&
            target->module == &module && target->bindings == body.bindings && target->function.method == method &&
            target->function.owner == body.function.owner && target->current_thread(true) &&
            valid_linked_internal(*target) && indirect::equal(edge.signature, target->function.signature);
    }
    if (body.current_thread(true)) {
        LinkedEdge expected;
        return !edge.target && !edge.exception && edge.service == method &&
            current_thread_transition(body, ins, *method, args, expected) && edge.kind == expected.kind &&
            indirect::equal(edge.signature, expected.signature);
    }
    if (edge.kind == LinkedKind::ThreadYield || edge.kind == LinkedKind::ThreadSleep ||
        edge.kind == LinkedKind::ThreadSpin) {
        LinkedEdge expected;
        return args.empty() && !edge.target && !edge.exception && !edge.element &&
            edge.text.empty() && edge.data.empty() && edge.service == method &&
            thread_schedule_service(body, ins, *method, expected) && edge.kind == expected.kind &&
            indirect::equal(edge.signature, expected.signature);
    }
    if (edge.kind == LinkedKind::CurrentManagedThreadId) {
        return args.empty() && edge.service == method && !edge.target && !edge.exception &&
               !edge.signature.instance && edge.signature.parameters.empty() &&
               edge.signature.result == Type{Kind::I32} && thread_id_call(body, ins, *method);
    }
    if (body.string_pool_call() || body.string_handle_ctor()) {
        if (!valid_linked_internal(body) || edge.exception) return false;
        if (body.string_pool_call() && (ins.il == 6 || ins.il == 13)) {
            const auto* target = edge.target;
            if (!target || target->module != &module || target->function.method != method || edge.service ||
                ins.operand != method->token || !args.empty() || !valid_linked_internal(*target)) return false;
            if (ins.il == 13)
                return ins.op == 0x73 && edge.kind == LinkedKind::ValueCtor && target->string_handle_ctor() &&
                    !edge.signature.instance && edge.signature.result == target->receiver &&
                    edge.signature.parameters == target->function.signature.parameters;
            LinkedSignature guard;
            return ins.op == 0x28 && edge.kind == LinkedKind::Call && monitor_null_check(module, *method, guard) &&
                   indirect::equal(edge.signature, guard.signature);
        }
        LinkedEdge expected;
        return !edge.target && ins.op == 0x28 && ins.il == (body.string_handle_ctor() ? 2u : 18u) &&
            string_pool_service(body, *method, args, expected) && edge.kind == expected.kind &&
            edge.service == expected.service && indirect::equal(edge.signature, expected.signature);
    }
    if ((body.utf8_parser() || body.utf8_helper() || body.utf8_formats()) && ins.op == 0x28 && token >> 24 == 6) {
        if (!valid_linked_internal(body)) return false;
        LinkedEdge expected;
        if (utf8_intrinsic(body, *method, args, expected))
            return !edge.target && !edge.exception && edge.service == method && edge.kind == expected.kind &&
                   indirect::equal(edge.signature, expected.signature);
        const auto* target = edge.target;
        return target && target->module == &module && target->bindings == body.bindings &&
               target->function.method == method && edge.kind == LinkedKind::Call && !edge.service &&
               !edge.exception && utf8_child(body, *method, args) && valid_linked_internal(*target) &&
               (args.empty() || target->arguments.method == Bytes{args.back()}) &&
               indirect::equal(edge.signature, target->function.signature);
    }
    if (edge.kind == LinkedKind::Trigonometric || edge.kind == LinkedKind::ModF || edge.kind == LinkedKind::Floor ||
        edge.kind == LinkedKind::Ceiling || (edge.kind == LinkedKind::TypeName && body.enum_error())) {
        LinkedEdge expected;
        return args.empty() && edge.service == method && !edge.target && !edge.exception &&
               rounding::service(body, *method, ins.op, expected) && edge.kind == expected.kind &&
               indirect::equal(edge.signature, expected.signature);
    }
    if (body.function.method->type == range_type && !range_dependency(body, ins, *method)) return false;
    if (body.string_guard() && !string_guard_edge(body, ins, *method)) return false;
    if (body.boxed_load()) return convertible::conversion(body, ins, edge, *method);
    if (ins.op == 0x6f) {
        if (edge.kind != LinkedKind::Call || ins.operand >> 24 != 6) return false;
        if (method->type == "System.IConvertible") {
            method = convertible::target(body, *method);
            if (!method || !edge.target || !edge.target->boxed_receiver()) return false;
        } else if (const auto* selected = stream_override(body, *method)) method = selected;
        else if (!direct_string_callvirt(body, *method)) return false;
    }
    if (edge.kind == LinkedKind::Call) {
        const auto* target = edge.target;
        if (method->name == ".cctor" || !target || !target->arguments.empty() || target->module != &module ||
            target->function.method != method ||
            edge.service || edge.exception || (ins.op != 0x28 && ins.op != 0x6f) || !valid_linked_internal(*target) ||
            !indirect::equal(edge.signature, target->function.signature)) return false;
        if (method->type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
            method->name == "IsKnownConstant") {
            if (body.string_char_test() || !method->calling_convention)
                return ins.op == 0x28 && ins.operand == method->token && args.empty() &&
                       body.string_char_test() && valid_linked_internal(body) &&
                       !method->calling_convention && target->slots.parameters == Bytes{3};
            const uint8_t tag = body.sincos_pair() ? body.slots.parameters.front() : 8;
            return ins.op == 0x28 && args == Bytes{0x0a, 1, tag} && target->slots.parameters == Bytes{tag};
        }
        if (target->trim_entry()) return false;
        if (target->trim_helper()) {
            if (ins.op != 0x28 || !args.empty() || body.function.owner != target->function.owner ||
                !valid_linked_internal(body)) return false;
            if (method->name == "CreateTrimmedString")
                return body.trim_helper() && body.function.method->name != "CreateTrimmedString";
            return body.trim_entry() && (body.trim_array_entry() || body.trim_char_entry() == target->trim_char_helper());
        }
        if (target->exponent_reader())
            return ins.op == 0x28 && args.empty() && body.exponent_call(*target) && valid_linked_internal(body);
        if (target->type_from_handle()) return body.enum_error() && args.empty() && valid_linked_internal(body);
        if (rounding::enum_helper(*method))
            return target->enum_slots.size() == 1 &&
                target->enum_slots.front().definition == rounding::closed_enum(body, *method, args);
        if (target->function.method->type == "System.Text.Rune" && target->function.signature.instance &&
            target->slots.parameters.empty()) {
            const auto& name = target->function.method->name;
            const bool value_only = body.rune_instance_compare() || body.rune_hash_override();
            return ins.op == 0x28 && args.empty() && body.function.owner == target->function.owner &&
                   ((body.rune_value_source() &&
                     (name == "get_IsAscii" || name == "get_IsBmp" || name == "get_Value")) ||
                    (value_only && name == "get_Value"));
        }
        if (target->rune_equals_typed())
            return ins.op == 0x28 && args.empty() && body.rune_equals_object() &&
                   body.function.owner == target->function.owner;
        if (target->rune_instance_compare())
            return ins.op == 0x28 && args.empty() && body.rune_comparable() &&
                   body.function.owner == target->function.owner;
        if (target->rune_decoder())
            return ins.op == 0x28 && args.empty() && body.rune_last_utf8() && !target->rune_last_utf8() &&
                   target->rune_span_kind() == Kind::ReadOnlyByteSpan && body.function.owner == target->function.owner;
        if (target->rune_surrogates())
            return ins.op == 0x28 && args.empty() && body.rune_writer() && body.rune_span_kind() == Kind::CharSpan;
        if (target->rune_encoder())
            return ins.op == 0x28 && args.empty() && body.rune_encoder() && !body.rune_writer() &&
                   body.rune_span_kind() == target->rune_span_kind() && target->slots.result == 2 &&
                   !target->rune_formatter() && body.function.owner == target->function.owner &&
                   target->rune_writer() == (body.slots.result == 2 && !body.rune_formatter());
        if (target->rune_ctor())
            return ins.op == 0x28 && args.empty() && body.rune_ctor() && body.function.owner == target->function.owner;
        if (target->range_thrower()) return unix_range_call(body, ins, *method);
        if (timeout_candidate(*method))
            return !target->slots.parameters.empty() &&
                   timeout_closure(body, *method, args) == target->slots.parameters.front();
        if (target->thread_schedule()) {
            if (ins.op != 0x28 || ins.constraint || ins.tail || !args.empty() || ins.operand != method->token ||
                !body.thread_schedule() || target->slots.parameters != Bytes{8} ||
                body.function.owner != target->function.owner) return false;
            const auto& caller = body.function.method->name;
            return (caller == "Sleep" && body.time_parameter() && method->name == "Sleep") ||
                   (caller == "SpinWait" && method->name == "LongSpinWait");
        }
        if (target->monitor_wait_bridge())
            return args.empty() && body.monitor_wait_wrapper() &&
                   body.function.owner == target->function.owner;
        if (method->type == monitor_type && method->impl_flags == 8)
            return args.empty() && monitor_slow_call(body, *method);
        if (method->type == monitor_type && method->flags == 0x96)
            return args.empty() && monitor_forward(body, *method);
        if (target->function.signature.result == linked_byte_reference)
            return args == Bytes{0x0a, 1, 5} && linked_byte_reference_caller(module, *body.function.method);
        if (range_guard(module, *method))
            return guard_tag(*target) && number_guard_call(body, ins, *method) == guard_tag(*target);
        return method->calling_convention == 0x10 ? decimal_argument(module, args) : args.empty();
    }
    LinkedEdge expected;
    if (linked_monitor_service(edge.kind)) {
        const bool validated = ins.op == 0x28 && monitor_boundary(body, *method, args, expected);
        return !edge.target && !edge.exception &&
            (validated || (ins.operand == method->token && monitor_edge(body, *method, ins.op, expected))) &&
            edge.kind == expected.kind &&
            edge.service == expected.service && indirect::equal(edge.signature, expected.signature);
    }
    if (edge.service != method || edge.target) return false;
    if (edge.kind == LinkedKind::AsElementReference ||
        edge.kind == LinkedKind::CreateSpan || edge.kind == LinkedKind::AddOffset ||
        edge.kind == LinkedKind::ReinterpretBytes || edge.kind == LinkedKind::WordOffset ||
        edge.kind == LinkedKind::ByteOffset || edge.kind == LinkedKind::ReadUnalignedU2 ||
        edge.kind == LinkedKind::ReadUnalignedR8) {
        if (ins.op != 0x28 || !linked_span_service(body, *method, args, expected)) return false;
    } else if (edge.kind == LinkedKind::CopyBytes) {
        if (ins.op != 0x28 || !args.empty() || !buffer_copy(body, *method, expected)) return false;
    } else if (edge.kind == LinkedKind::ClearBytes || edge.kind == LinkedKind::EmptyBytes) {
        if (ins.op != 0x28 || !byte_array_service(body, *method, args, expected)) return false;
    } else if (edge.kind == LinkedKind::Capability || edge.kind == LinkedKind::Construct ||
               (body.boxed_receiver() && edge.kind == LinkedKind::Format && ins.op == 0x28)) {
        if (!service(expected, *method, ins.op, signature(module.image, *method), args, *body.function.method)) return false;
    } else return false;
    return edge.kind == expected.kind && edge.exception == expected.exception &&
           indirect::equal(edge.signature, expected.signature);
}

uint8_t linked_enum_tag(const Module& module, uint32_t token) {
    return enum_tag(module, token);
}

bool valid_linked_closure(const LinkedFunction& body) {
    const auto& fn = body.function;
    const auto& args = body.arguments;
    if (args.empty() || !body.bindings || !fn.method || !body.module ||
        fn.origin != &body.module->image || body.receiver != Type{} ||
        (!linked_static_body(*fn.method) && !native_order_body(*body.module, *fn.method, args)))
        return false;
    LinkedSignature projected;
    std::vector<Type> locals;
    std::vector<LinkedEnumSlot> names;
    return valid_enum_slots(*body.bindings, args) &&
        (linked_closed_signature(*body.module, *body.bindings, signature(*fn.origin, *fn.method),
                                 args, projected, names) ||
         linked_integer_method(*body.module, *fn.method, args, projected)) &&
        projected.readonly_parameters == body.slots.readonly_parameters &&
        projected.out_parameters == body.slots.out_parameters &&
        indirect::equal(projected.signature, fn.signature) &&
        indirect::equal(projected.signature, body.slots.signature) &&
        projected.result == body.slots.result && projected.parameters == body.slots.parameters &&
        linked_locals(*body.module, *fn.method, *body.bindings, args, locals, names) &&
        locals == fn.locals && names == body.enum_slots;
}

bool valid_linked_closed_call(const LinkedFunction& body, const Instruction& ins, const LinkedFunction& target) {
    if (!body.bindings || body.bindings != target.bindings || !body.module || !body.function.method ||
        ins.op != 0x28) return false;
    const auto& source = *body.module;
    LinkedTarget resolved;
    if (ins.operand >> 24 == 10 && (source.tables.get(10, ins.operand & 0xffffffu, 0) & 7u) == 1) {
        // The same MethodDef RID and scalar signature can occur in multiple
        // modules. Replay the exact caller's lookup in this sealed registry.
        MemberIdentity ref;
        if (metadata::read_member_identity(source.pe, source.tables, ins.operand, ref)) return false;
        resolved = body.bindings->resolve(source.image, ins.operand, ref);
    } else {
        resolved = body.bindings->close(source.image, ins.operand, body.arguments, body.function.method->token);
    }
    return resolved.image == target.function.origin && resolved.method == target.function.method &&
        resolved.arguments == target.arguments &&
        (target.arguments.empty() ? target.enum_slots.empty() : valid_linked_closure(target));
}

bool linked_exception_call(const LinkedFunction& caller, const Instruction& ins, const LinkedFunction& target) {
    if (caller.module != target.module && ins.op == 0x73 && (ins.operand >> 24) == 10) {
        if (!target.exception_initializer() || !target.bindings || target.bindings != caller.bindings ||
            !valid_linked_internal(target)) return false;
        const auto selected = application_exception_target(caller, ins);
        return selected.method && selected.image == target.function.origin && selected.method == target.function.method;
    }
    return caller.module && caller.module == target.module && target.exception_initializer() &&
        ins.operand == target.function.method->token && !ins.constraint &&
        valid_linked_internal(caller) && valid_linked_internal(target) &&
        exception_init_owner(caller, *target.function.method, ins.op);
}

bool linked_time_constructor(const LinkedFunction& body, const Instruction& ins, const LinkedFunction& target) {
    if (!body.module || !body.function.method || target.module != body.module ||
        (ins.op != 0x73 && ins.op != 0x28) ||
        !linked_value_ctor(target)) return false;
    if (target.time_tuple_ctor()) {
        const auto& source = body.slots.parameters;
        return ins.op == 0x73 &&
               (body.sincos_pair() ? target.slots.parameters == Bytes{source.front(), source.front()} :
                                     target.slots.parameters == source) &&
               linked_time::tuple_constructor(body, ins.operand) == target.function.method;
    }
    const bool factory = body.function.method->type == "System.DateTime" &&
        body.function.method->name == "CreateUnchecked";
    if ((!body.time_call() && !factory) || !target.time_receiver() ||
        ins.operand != target.function.method->token ||
        !valid_linked_internal(body) || !linked_module_access(*target.function.method,
            body.function.owner == target.function.owner)) return false;
    if (body.offset_ticks_ctor()) {
        if (ins.op == 0x28)
            return body.function.owner == target.function.owner && target.function.method->flags == 0x1881 &&
                   target.slots.parameters == Bytes{8, 0x11};
        return target.time_kind() == Kind::DateTime && target.function.method->flags == 0x1886 &&
               target.slots.parameters == Bytes{10};
    }
    if (ins.op == 0x28)
        return linked_time::forward_constructor(body, target);
    if (body.time_ctor())
        return body.time_kind() == Kind::DateOnly && target.time_kind() == Kind::DateTime &&
               target.slots.parameters == Bytes{8, 8, 8};
    return body.function.signature.result == Type{target.time_kind()};
}

bool linked_time_candidate(const MemberIdentity& ref) {
    if (ref.type == "System.Threading.Thread" && ref.name == "Sleep" &&
        ref.assembly == sync_primitive::thread_assembly)
        return linked_value_parameter(ref.signature, 1) >> 24 == 1;
    if (ref.type == monitor_type && (ref.name == "TryEnter" || ref.name == "Wait") &&
        ref.assembly == atomic_threading_assembly) {
        uint32_t duration = 0;
        return monitor_duration(ref.signature, true, duration, ref.name == "Wait");
    }
    constexpr std::string_view runtime =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if ((ref.assembly != runtime && ref.assembly != linked_core_identity) || ref.signature.size() < 3) return false;
    if (ref.name == ".ctor") return linked_time::public_constructor(ref.type, ref.signature);
    if (ref.type == "System.DateTime" && ref.name == "Deconstruct")
        return linked_time::date_pair_signature(ref.signature) ||
               (ref.signature[1] == 3 && linked_time::component_signature(ref.type, ref.signature));
    if ((ref.type == "System.DateOnly" || ref.type == "System.TimeOnly") && ref.name == "Deconstruct")
        return linked_time::component_signature(ref.type, ref.signature);
    if (linked_time::object_override(ref.type, ref.name, ref.signature)) return true;
    if (linked_time::compare_object(ref.type, ref.name, ref.signature)) return true;
    const bool range = ref.type == "System.TimeOnly" && ref.name == "IsBetween";
    if (ref.type == "System.TimeOnly" && !range && ref.signature[0] == 0x20 && ref.signature[1] == 2)
        return linked_time::wrap_signature(ref.signature, linked_time::wrap_tag(ref.name, false));
    const auto* conversion = linked_time::conversion(ref.type, ref.name, ref.signature[1]);
    const auto offset = ref.signature[2] == 0x11 ? linked_time::offset_tag(ref.type, ref.name, false) : 0;
    const auto operation = ref.signature[0] ? linked_time::StaticOperation{} :
        linked_time::static_operation(ref.type, ref.name, ref.signature);
    const auto tag = conversion ? conversion->result.empty() ? conversion->scalar : 0x11 :
        linked_time::property(ref.type, ref.name);
    if (range) {
        if (ref.signature[0] != 0x20 || ref.signature[1] != 2 || ref.signature[2] != 2) return false;
    } else if (operation.flags) {
        if (ref.signature[1] != operation.count || ref.signature[2] != operation.result) return false;
    } else if (offset) {
        if (ref.signature[0] != 0x20 || ref.signature[1] != 1 || ref.signature[2] != 0x11) return false;
    } else if (conversion) {
        if ((conversion->flags & 7) != 6 || ref.signature[0] != ((conversion->flags & 0x10) ? 0 : 0x20) ||
            ref.signature[2] != tag) return false;
    } else if (!tag || ref.signature[0] != 0x20 || ref.signature[1] || ref.signature[2] != tag) return false;
    const bool named_result = ref.signature[2] == 0x11;
    size_t pos = named_result ? 2 : 3;
    for (unsigned i = named_result ? 0u : 1u; i <= ref.signature[1]; ++i) {
        if (i && operation.flags && operation.parameter_at(i - 1) != 0x11) {
            if (pos >= ref.signature.size() || ref.signature[pos++] != operation.parameter_at(i - 1)) return false;
            continue;
        }
        if (i && offset) return pos + 1 == ref.signature.size() && ref.signature[pos] == offset;
        if (pos + 1 >= ref.signature.size() || ref.signature[pos++] != 0x11) return false;
        const auto coded = metadata::accessor::compressed(metadata::ByteReader(ref.signature), pos);
        if ((coded & 3u) != 1 || !(coded >> 2) || (coded >> 2) > 0xffffffu) return false;
    }
    return pos == ref.signature.size();
}

static bool core_reference(const MemberIdentity& ref) {
    constexpr std::string_view runtime =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    return ref.assembly == runtime || ref.assembly == linked_core_identity;
}

// A primitive signature is only a request to inspect the resolved definition.
// Platform features, layout constants and hardware queries can also have small
// IL bodies in a RID-specific CoreLib. Limit this path to numeric operations.
static bool scalar_leaf_shape(std::string_view type, const Bytes& signature) {
    constexpr std::array<std::string_view, 19> owners = {
        "System.Boolean", "System.Char", "System.SByte", "System.Byte", "System.Int16", "System.UInt16",
        "System.Int32", "System.UInt32", "System.Int64", "System.UInt64", "System.Single", "System.Double",
        "System.IntPtr", "System.UIntPtr", "System.Math", "System.MathF", "System.Numerics.BitOperations",
        "System.Text.Ascii", "System.Convert"
    };
    return signature.size() >= 4 && signature.size() <= 35 && !signature[0] &&
        signature.size() == 3u + signature[1] &&
        std::all_of(signature.begin() + 2, signature.end(), [](uint8_t tag) {
            return (tag >= 2 && tag <= 13) || tag == 24 || tag == 25;
        }) && std::find(owners.begin(), owners.end(), type) != owners.end();
}

bool linked_leaf_request(const MemberIdentity& ref) {
    return core_reference(ref) && scalar_leaf_shape(ref.type, ref.signature);
}

bool linked_leaf_target(const LinkedModules& modules, const LinkedTarget& target) {
    return target.image && target.method && !target.inherited && target.arguments.empty() &&
           linked_scalar_leaf(modules.checked(*target.image, *target.method), *target.method);
}

bool linked_scalar_leaf(const Module& module, const Method& method) {
    if ((method.flags & 7u) != 6 || !linked_static_body(method) || method.il_size > 256 ||
        method.calling_convention || method.has_sections || method.local_signature ||
        !scalar_leaf_shape(method.type, signature(module.image, method)) || !linked_core_module(module)) return false;

    // Decode actual instructions, including unused code. Never scan operand
    // bytes as opcodes. The regular linked verifier subsequently checks the
    // whole evaluation stack, input slots, result and resource limits.
    Function fn;
    fn.method = &method;
    fn.origin = &module.image;
    try {
        decode(module, fn);
    } catch (const ParseError& error) {
        if (error.status == 5) return false;
        throw;
    }
    if (fn.code.empty() || fn.code.back().op != 0x2a) return false;
    bool input = false;
    for (const auto& ins : fn.code) {
        if (ins.constraint || ins.tail || ins.is_volatile || ins.read_only || ins.alignment) return false;
        const auto op = ins.op;
        if ((op >= 0x02 && op <= 0x05) || op == 0x0e || op == 0xfe09) {
            input = true;
            continue;
        }
        if (op == 0x00 || (op >= 0x15 && op <= 0x23) || op == 0x25 || op == 0x26 ||
            (op == 0x2a && &ins == &fn.code.back()) || (op >= 0x58 && op <= 0x6e) ||
            // Checked conversions use the same verifier and overflow path as
            // conversions inside a linked method. They have no outgoing edges.
            op == 0x76 || (op >= 0x82 && op <= 0x8b) || (op >= 0xb3 && op <= 0xba) ||
            (op >= 0xd1 && op <= 0xd5) || op == 0xe0 ||
            (op >= 0xfe01 && op <= 0xfe05)) continue;
        return false;
    }
    if (!input) return false;
    // Only CoreLib-local method attributes are understood here. An intrinsic
    // may have a fallback stub that cannot represent the requested operation.
    const auto& tables = module.tables;
    const auto parent = (method.token & 0xffffffu) << 5;
    for (uint32_t row = 1; row <= tables.count(12); ++row) {
        if (tables.get(12, row, 0) != parent) continue;
        const auto ctor = tables.get(12, row, 1);
        const auto index = ctor >> 3;
        if ((ctor & 7u) != 2 || !index || index > module.image.methods.size() ||
            module.image.methods[index - 1].type == "System.Runtime.CompilerServices.IntrinsicAttribute")
            return false;
    }
    return true;
}

bool linked_char_comparison(const MemberIdentity& ref) {
    return ref.type == "System.Char" && core_reference(ref) && char_comparison(ref.name, ref.signature);
}

bool linked_stream_reader(const MemberIdentity& ref) {
    constexpr std::string_view runtime =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (ref.assembly != runtime || (ref.type != "System.IO.Stream" && ref.type != "System.IO.MemoryStream") ||
        (ref.type == "System.IO.MemoryStream") !=
            (ref.name == "get_Capacity" || ref.name == "set_Capacity" || ref.name == "GetBuffer" ||
             ref.name == "ToArray" || ref.name == "TryGetBuffer" || ref.name == "WriteTo")) return false;
    if (ref.name == "Synchronized") {
        const auto& raw = ref.signature;
        if (raw.size() < 6 || raw.size() > 12 || raw[0] || raw[1] != 1 || raw[2] != 0x12) return false;
        size_t pos = 3;
        const metadata::ByteReader data(raw);
        const auto result = metadata::accessor::compressed(data, pos);
        if (pos >= raw.size() || raw[pos++] != 0x12 || pos == raw.size()) return false;
        const auto input = metadata::accessor::compressed(data, pos);
        return pos == raw.size() && (result & 3u) == 1 && (result >> 2) &&
            (input & 3u) == 1 && (input >> 2);
    }
    if (ref.name == "ReadAsync" || ref.name == "WriteAsync" || ref.name == "CopyToAsync" || ref.name == "FlushAsync")
        return stream_async::reference(ref);
    if (ref.name == "WriteTo" || ref.name == "CopyTo") {
        const auto& raw = ref.signature;
        if (raw.size() < 5 || raw.size() > 9 || raw[0] != 0x20 || raw[2] != 1 || raw[3] != 0x12)
            return false;
        const bool sized = ref.name == "CopyTo" && raw[1] == 2;
        if (!sized && raw[1] != 1) return false;
        size_t position = 4;
        const auto coded = metadata::accessor::compressed(metadata::ByteReader(raw), position);
        return position + sized == raw.size() && (!sized || raw.back() == 8) &&
               (coded & 3u) == 1u && (coded >> 2) != 0;
    }
    if (ref.name == "Seek") {
        const auto& raw = ref.signature;
        if (raw.size() < 6 || raw.size() > 9 || raw[0] != 0x20 || raw[1] != 2 ||
            raw[2] != 10 || raw[3] != 10 || raw[4] != 0x11) return false;
        size_t position = 5;
        const auto coded = metadata::accessor::compressed(metadata::ByteReader(raw), position);
        return position == raw.size() && (coded & 3u) == 1u && (coded >> 2) != 0;
    }
    if (ref.name == "TryGetBuffer") {
        const auto& raw = ref.signature;
        if (raw.size() < 9 || raw.size() > 12 || raw[0] != 0x20 || raw[1] != 1 || raw[2] != 2 ||
            raw[3] != 0x10 || raw[4] != 0x15 || raw[5] != 0x11) return false;
        size_t position = 6;
        const auto coded = metadata::accessor::compressed(metadata::ByteReader(raw), position);
        return position + 2 == raw.size() && (coded & 3u) == 1 && (coded >> 2) &&
               raw[position] == 1 && raw[position + 1] == 5;
    }
    if (ref.name == "GetBuffer" || ref.name == "ToArray") return ref.signature == Bytes{0x20, 0, 0x1d, 5};
    const bool exact = ref.name == "ReadExactly";
    const bool minimum = ref.name == "ReadAtLeast";
    if ((exact || minimum || ref.name == "Read" || ref.name == "Write") && ref.signature.size() >= 8) {
        const auto& raw = ref.signature;
        if (raw.size() > (minimum ? 13u : 11u) || raw[0] != 0x20 || raw[1] != (minimum ? 3 : 1) ||
            raw[2] != (minimum || ref.name == "Read" ? 8 : 1) || raw[3] != 0x15 || raw[4] != 0x11)
            return false;
        size_t position = 5;
        const auto coded = metadata::accessor::compressed(metadata::ByteReader(raw), position);
        return position + (minimum ? 4 : 2) == raw.size() && (coded & 3u) == 1 && (coded >> 2) &&
               raw[position] == 1 && raw[position + 1] == 5 &&
               (!minimum || (raw[position + 2] == 8 && raw[position + 3] == 2));
    }
    if (exact) return ref.signature == Bytes{0x20, 3, 1, 0x1d, 5, 8, 8};
    if (minimum) return false;
    if (ref.name == "WriteByte") return ref.signature == Bytes{0x20, 1, 1, 5};
    if (ref.name == "Write") return ref.signature == Bytes{0x20, 3, 1, 0x1d, 5, 8, 8};
    if (ref.name == "Read") return ref.signature == Bytes{0x20, 3, 8, 0x1d, 5, 8, 8};
    if (ref.name == "set_Capacity") return ref.signature == Bytes{0x20, 1, 1, 8};
    if (ref.name == "SetLength" || ref.name == "set_Position") return ref.signature == Bytes{0x20, 1, 1, 10};
    const auto tag = stream_result(ref.name);
    return tag && ref.signature == Bytes{0x20, 0, tag};
}

bool linked_string_order(const MemberIdentity& ref) {
    return ref.type == "System.String" && core_reference(ref) && string_order_shape(ref.name, ref.signature);
}

bool linked_string_instance(const MemberIdentity& ref) {
    return ref.type == "System.String" && core_reference(ref) &&
           (string_instance_shape(ref.name, ref.signature) ||
            (string_order_shape(ref.name, ref.signature) && ref.signature[0] == 0x20));
}

bool linked_builder_instance(const MemberIdentity& ref) {
    return ref.type == "System.Text.StringBuilder" && core_reference(ref) && builder_shape(ref.name, ref.signature);
}
bool linked_literal_result(const LinkedFunction& body) {
    const auto& fn = body.function;
    if (!fn.method || !body.module || fn.origin != &body.module->image || body.scope.image != fn.origin ||
        body.scope.entry != fn.method->token || &definition(*fn.origin, fn.method->token) != fn.method ||
        body.receiver != Type{} || !body.arguments.empty() || !fn.locals.empty() ||
        fn.signature.instance || fn.signature.result != Type{Kind::String} || body.slots.result != 14 ||
        fn.signature.parameters.size() != 1 || fn.signature.parameters.front() != Type{Kind::I32, 2} ||
        body.slots.parameters.size() != 1 || body.slots.parameters.front() != 2 ||
        body.slots.out_parameters || body.slots.readonly_parameters ||
        !indirect::equal(fn.signature, body.slots.signature)) return false;
    const auto owner = body.module->owners.find(fn.method->token);
    return owner != body.module->owners.end() && owner->second == fn.owner &&
           xml_literal_result(*body.module, *fn.method);
}

LinkedCalendarMember linked_calendar_member(const MemberIdentity& ref) {
    if (!core_reference(ref)) return {};
    const auto system = calendars::identity(ref.type);
    if (system == calendars::Count) return {};
    const Type receiver{Kind::CalendarReference, system};
    if (ref.name == "get_IsReadOnly" && ref.signature == Bytes{0x20, 0, 2}) return {receiver};
    const auto clock = calendar_clock_result(ref.name);
    if (!clock && ref.name != "get_AlgorithmType") return {};
    const auto rid = calendar_value_rid(ref.signature, 1, clock);
    if (!rid) return {};
    return {receiver, clock ? 0u : rid, clock ? rid : 0u};
}

bool linked_gc_collect_call(const LinkedFunction& body, const Instruction& ins) {
    if (ins.op != 0x28 || (ins.operand >> 24) != 10 || ins.constraint ||
        !body.module || !body.function.method || body.function.origin != &body.module->image ||
        !body.arguments.empty()) return false;
    const auto& module = *body.module;
    if (linked_core_module(module)) return false;
    const auto row = ins.operand & 0xffffffu;
    if (!row || row > module.tables.count(10)) return false;
    const auto parent = module.tables.get(10, row, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "GC")) return false;
    if (module.tables.string(module.tables.get(10, row, 1)) != "Collect") return false;
    return Shape(module, module.tables.blob(module.tables.get(10, row, 2))).end({0, 0, 1});
}

// Reuse the ordinary metadata binder for already-supported exception services.
// Check the receiver in the caller's actual module, including assembly identity.
bool linked_exception_call(const LinkedFunction& body, const Instruction& ins, Call& call) {
    if ((ins.op != 0x28 && ins.op != 0x6f) || (ins.operand >> 24) != 10 ||
        !body.module || !body.function.method || body.function.origin != &body.module->image ||
        !body.arguments.empty()) return false;
    const auto& module = *body.module;
    const auto parent = module.tables.get(10, ins.operand & 0xffffffu, 0);
    if ((parent & 7u) != 1) return false;
    const auto rid = parent >> 3;
    if (!runtime_type(module, rid, "ExceptionDispatchInfo", "System.Runtime.ExceptionServices") &&
        !runtime_type(module, rid, "Exception") && !runtime_type(module, rid, "MethodBase", "System.Reflection"))
        return false;
    if (linked_core_module(module)) return false;
    call = bind_call(module, ins.operand, body.function.method->token);
    if (call.method != ins.operand || call.specialization ||
        call.signature.instance != (ins.op == 0x6f)) return false;
    if (call.builtin == Builtin::ExceptionMessage || call.builtin == Builtin::ExceptionInner ||
        call.builtin == Builtin::ExceptionBase || call.builtin == Builtin::ExceptionHResult) {
        return ins.op == 0x6f && call.signature.parameters.empty();
    }
    if (call.builtin != Builtin::ExceptionExtra) return false;
    switch (static_cast<ExceptionOp>(call.id)) {
    case ExceptionOp::Capture: case ExceptionOp::SourceException:
    case ExceptionOp::DispatchThrow: case ExceptionOp::StaticThrow:
    case ExceptionOp::SetCurrent: case ExceptionOp::SetRemote:
    case ExceptionOp::GetSource: case ExceptionOp::TargetSite:
    case ExceptionOp::StackTrace:
    case ExceptionOp::MethodEqual: case ExceptionOp::MethodUnequal:
        return true;
    case ExceptionOp::SetSource:
        return body.json_error_helper() && !body.json_token_error() &&
               (body.function.method->name == "GetInvalidOperationException" || body.json_format_error()) &&
               valid_linked_internal(body);
    default:
        return false;
    }
}

// Sequence-backed tokens have no byte-span borrow. Keep the managed guard
// and reject the unsupported arm at entry. Verify its signatures and all
// incoming edges before treating the rest of that arm as unreachable.
bool linked_json_sequence_gate(const LinkedFunction& body, const Instruction& ins) {
    if (!body.reader_value_buffer() || !valid_linked_internal(body) || ins.op != 0x28) return false;
    const auto& code = body.function.code;
    const auto& module = *body.module;
    const auto& t = module.tables;
    const bool comment = body.reader_comment();
    for (size_t i = 2; i + 10 < code.size(); ++i) {
        if ((code[i].op != 0x2d && code[i].op != 0x3a) || code[i].target != i + 4 ||
            code[i - 2].op != 2 || code[i - 1].op != 0x28 || code[i + 1].op != 2 ||
            code[i + 2].op != 0x28 || (code[i + 3].op != 0x2b && code[i + 3].op != 0x38) ||
            code[i + 3].target != i + 10 || code[i + 4].op != 2 || code[i + 5].op != 0x28 ||
            code[i + 6].op != (comment ? 0x0au : 0x0bu) || code[i + 7].op != 0x12 ||
            code[i + 7].operand != (comment ? 0u : 1u) || code[i + 8].op != 0x28 ||
            code[i + 9].op != 0x28 || code[i + 10].op != (comment ? 0x28u : 0x0au)) continue;
        if (ins.il != code[i + 5].il && ins.il != code[i + 8].il && ins.il != code[i + 9].il) continue;
        const auto getter = [&](size_t index, std::string_view name) -> const Method* {
            const auto token = code[index].operand;
            if ((token >> 24) != 6 || !(token & 0xffffffu) ||
                (token & 0xffffffu) > module.image.methods.size()) return nullptr;
            const auto& m = definition(module.image, token);
            return m.name == name && module.owners.at(token) == body.function.owner && m.flags == 0x886 &&
                   !m.impl_flags && !m.parameter_count && m.il_size && !m.has_sections ? &m : nullptr;
        };
        const auto* sequence = getter(i + 5, "get_ValueSequence");
        if (!sequence || !getter(i - 1, "get_HasValueSequence") || !getter(i + 2, "get_ValueSpan")) return false;
        Shape result(module, {sequence->signature_offset, sequence->signature_size});
        uint32_t ref = 0;
        if (!result.take({0x20, 0}) || !json_sequence(result, ref)) return false;
        const auto spec = code[i + 8].operand;
        const auto id = spec & 0xffffffu;
        if (spec >> 24 != 43 || !id || id > t.count(43) || blob(module, 43, id, 1) != Bytes{0x0a, 1, 5})
            return false;
        const auto method = t.get(43, id, 0);
        const auto rid = method >> 1;
        if (!(method & 1u) || !rid || rid > t.count(10) || t.string(t.get(10, rid, 1)) != "ToArray") return false;
        const auto parent = t.get(10, rid, 0);
        Shape copy(module, t.blob(t.get(10, rid, 2)));
        if ((parent & 7u) != 1 || !assembly_type_ref(module, parent >> 3, "BuffersExtensions", "System.Buffers",
                                                    byte_sequence::identity) ||
            !copy.take({0x10, 1, 1, 0x1d, 0x1e, 0, 0x10}) ||
            !byte_sequence::read_generic(copy, byte_sequence::sequence, 0x1e) || !copy.end()) return false;
        const auto conversion = code[i + 9].operand;
        const auto row = conversion & 0xffffffu;
        if (conversion >> 24 != 10 || !row || row > t.count(10) ||
            t.string(t.get(10, row, 1)) != "op_Implicit") return false;
        const auto owner = t.get(10, row, 0);
        if ((owner & 7u) != 4 || !(owner >> 3) || owner >> 3 > t.count(27)) return false;
        Shape type(module, t.blob(t.get(27, owner >> 3, 0)));
        Shape convert(module, t.blob(t.get(10, row, 2)));
        uint32_t span = 0;
        if (!type.take({0x15, 0x11}) || !type.runtime("ReadOnlySpan`1", "System", &ref) || !type.end({1, 5}) ||
            !convert.take({0, 1, 0x15, 0x11}) || !convert.type_ref(span) || ref != span ||
            !convert.end({1, 0x13, 0, 0x1d, 0x13, 0})) return false;
        const auto enters = [i](uint32_t target) { return target >= i - 1 && target < i + 10; };
        for (size_t j = 0; j < code.size(); ++j) {
            if (j == i) continue;
            const auto& op = code[j];
            if (enters(op.target) || std::any_of(op.targets.begin(), op.targets.end(), enters)) return false;
        }
        return true;
    }
    return false;
}

bool linked_utf8_parser_member(const MemberIdentity& ref) {
    if (ref.type != "System.Buffers.Text.Utf8Parser" || ref.name != "TryParse" ||
        ref.assembly != byte_sequence::identity) return false;
    const auto& sig = ref.signature;
    const Bytes prefix{0, 4, 2, 0x15, 0x11};
    if ((sig.size() != 13 && sig.size() != 14 && sig.size() != 16) ||
        !std::equal(prefix.begin(), prefix.end(), sig.begin())) return false;
    const auto tag = sig[sig.size() - 4];
    const Bytes suffix{1, 5, 0x10, tag, 0x10, 8, 3};
    return linked_integer_text::output(tag) != Type{} && std::equal(suffix.rbegin(), suffix.rend(), sig.rbegin());
}

// A facade name alone cannot authorize interpreting a parser or borrowing
// memory. Resolve the parser and its span independently to the same CoreLib.
LinkedTarget linked_utf8_parser(const Module& source, uint32_t token, const LinkedModules& modules,
                                uint8_t required) {
    const auto& t = source.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10) || t.string(t.get(10, row, 1)) != "TryParse") return {};
    const auto owner = t.get(10, row, 0);
    if ((owner & 7u) != 1 || !assembly_type_ref(source, owner >> 3, "Utf8Parser",
                                                "System.Buffers.Text", byte_sequence::identity)) return {};
    uint32_t declaring = 0, input = 0, span = 0;
    Shape sig(source, t.blob(t.get(10, row, 2)));
    if (!sig.take({0, 4, 2, 0x15, 0x11}) || !sig.runtime("ReadOnlySpan`1", "System", &input) ||
        !sig.take({1, 5})) return {};
    const auto tag = utf8_result(sig, "TryParse");
    if (!tag || (required && required != tag)) return {};
    const auto* core = modules.memory_definition(source, 0x01000000u | (owner >> 3), declaring);
    if (!core || !linked_core_module(*core) || declaring >> 24 != 2 ||
        modules.runtime_definition(source, input, span) != core) return {};
    const auto& ct = core->tables;
    const auto id = declaring & 0xffffffu;
    const auto end = id == ct.count(2) ? ct.count(6) + 1 : ct.get(2, id + 1, 5);
    LinkedTarget result;
    for (auto i = ct.get(2, id, 5); i < end; ++i) {
        const auto& m = definition(core->image, 0x06000000u | i);
        LinkedSignature expected;
        std::vector<Type> locals;
        uint32_t actual = 0;
        if (m.name != "TryParse" || m.type != "System.Buffers.Text.Utf8Parser" ||
            !utf8_signature(*core, m, expected, locals, actual) ||
            expected.signature.parameters.at(1) != linked_integer_text::output(tag)) continue;
        if (result.method || actual != span || core->owners.at(m.token) != declaring) return {};
        result = {&core->image, &m, {}};
    }
    return result;
}

bool linked_json_member(const MemberIdentity& ref) {
    if (ref.type == "System.Text.Json.Utf8JsonReader" && ref.assembly == json_identity) {
        if (ref.name == "ValueTextEquals" || ref.name == "CopyString") {
            const auto& sig = ref.signature;
            const uint8_t result = ref.name == "CopyString" ? 8 : 2;
            const Bytes prefix{0x20, 1, result, 0x15, 0x11};
            return (sig.size() == 8 || sig.size() == 9 || sig.size() == 11) &&
                   std::equal(prefix.begin(), prefix.end(), sig.begin()) && sig[sig.size() - 2] == 1 &&
                   (sig.back() == 5 || (ref.name == "CopyString" && sig.back() == 3));
        }
        if (ref.name == "GetString" || ref.name == "GetComment") return ref.signature == Bytes{0x20, 0, 14};
        if (ref.name == "get_CurrentDepth") return ref.signature == Bytes{0x20, 0, 8};
        for (const auto& type : linked_integer_text::overloads) {
            if (ref.name == type.getter) return ref.signature == Bytes{0x20, 0, type.tag};
            if (ref.name == type.attempt) return ref.signature == Bytes{0x20, 1, 2, 0x10, type.tag};
        }
        if (ref.name == "get_ValueSpan") return ref.signature.size() >= 7 &&
            ref.signature[0] == 0x20 && !ref.signature[1] && ref.signature[2] == 0x15 && ref.signature[3] == 0x11;
        if (ref.name == "TrySkip" || ref.name == "Read" || ref.name == "GetBoolean")
            return ref.signature == Bytes{0x20, 0, 2};
        if (ref.name == "Skip") return ref.signature == Bytes{0x20, 0, 1};
    }
    if (ref.type == "System.Text.Json.Utf8JsonReader" && ref.name == ".ctor" &&
        ref.assembly == json_identity && ref.signature.size() >= 10 &&
        ref.signature[0] == 0x20 && (ref.signature[1] == 2 || ref.signature[1] == 3) &&
        ref.signature[2] == 1 && ref.signature[3] == 0x15 && ref.signature[4] == 0x11)
        return true;
    if (ref.type == "System.Text.Json.JsonReaderState" && ref.name == ".ctor" &&
        ref.assembly == json_identity && ref.signature.size() >= 5)
        return ref.signature[0] == 0x20 && ref.signature[1] == 1 && ref.signature[2] == 1 &&
               ref.signature[3] == 0x11;
    const auto tag = json_member_tag(ref.type, ref.name);
    if (!tag || ref.assembly != json_identity) return false;
    if (tag == 1) return ref.name == "set_MaxDepth" ? ref.signature == Bytes{0x20, 1, 1, 8} :
                                                      ref.signature == Bytes{0x20, 1, 1, 2};
    if (tag != 0x11) return ref.signature == Bytes{0x20, 0, tag};
    return ref.signature.size() >= 4 && ref.signature[0] == 0x20 && !ref.signature[1] &&
           ref.signature[2] == 0x11;
}

bool linked_json_ctor(const Module& source, uint32_t member, const Module& target, const Method& method) {
    LinkedSignature slots;
    const auto row = member & 0xffffffu;
    if (member >> 24 != 10 || !row || row > source.tables.count(10)) return false;
    Shape sig(source, source.tables.blob(source.tables.get(10, row, 2)));
    if (method.type == "System.Text.Json.Utf8JsonReader") {
        Shape definition(target, {method.signature_offset, method.signature_size});
        return json_reader_ctor(sig, method, true, slots) && json_reader_ctor(definition, method, false, slots);
    }
    if (!json_state_ctor(target, method, slots) || method.parameter_count != 1) return false;
    uint32_t token = 0;
    return sig.take({0x20, 1, 1, 0x11}) && sig.type_ref(token) && sig.end() &&
           assembly_type_ref(source, token & 0xffffffu, "JsonReaderOptions", "System.Text.Json", json_identity);
}

bool linked_json_result(const Module& source, uint32_t member, const Module& target, const Method& method) {
    const auto& t = source.tables;
    const auto row = member & 0xffffffu;
    if ((method.name == "ValueTextEquals" || method.name == "CopyString") &&
        method.type == "System.Text.Json.Utf8JsonReader") {
        if (member >> 24 != 10 || !row || row > t.count(10)) return false;
        Shape caller(source, t.blob(t.get(10, row, 2)));
        Shape callee(target, {method.signature_offset, method.signature_size});
        if (method.name == "CopyString") {
            const auto kind = json_copy_kind(caller);
            return kind != Kind::Void && kind == json_copy_kind(callee);
        }
        return caller.take({0x20, 1, 2}) && json_bytes(caller) && caller.end() &&
               callee.take({0x20, 1, 2}) && json_bytes(callee) && callee.end();
    }
    if (method.name == "get_ValueSpan" && method.type == "System.Text.Json.Utf8JsonReader") {
        if (member >> 24 != 10 || !row || row > t.count(10)) return false;
        Shape caller(source, t.blob(t.get(10, row, 2)));
        Shape callee(target, {method.signature_offset, method.signature_size});
        return caller.take({0x20, 0}) && json_bytes(caller) && caller.end() &&
               callee.take({0x20, 0}) && json_bytes(callee) && callee.end();
    }
    if (member >> 24 != 10 || !row || row > t.count(10) || !json_result_definition(target, method)) return false;
    Shape sig(source, t.blob(t.get(10, row, 2)));
    uint32_t token = 0;
    return sig.take({0x20, 0, 0x11}) && sig.type_ref(token) && sig.end() &&
           assembly_type_ref(source, token & 0xffffffu, json_result_name(method), "System.Text.Json", json_identity);
}

// A generic tuple crosses the MemberRef boundary with a TypeRef on the
// caller side and a TypeDef in CoreLib. Resolve both before admitting it.
uint32_t linked_sincos_result(std::string_view type, std::string_view name, const std::vector<uint8_t>& sig) {
    const uint8_t tag = type == "System.MathF" ? 12 : type == "System.Math" ? 13 : 0;
    if (!tag || name != "SinCos" || sig.size() < 9 || sig[0] || sig[1] != 1 ||
        sig[2] != 0x15 || sig[3] != 0x11) return 0;
    size_t pos = 4;
    const auto coded = metadata::accessor::compressed(metadata::ByteReader(sig), pos);
    const auto rid = coded >> 2;
    if (!rid || rid > 0xffffffu || (coded & 3u) > 1 || pos + 4 != sig.size() ||
        sig[pos] != 2 || sig[pos + 1] != tag || sig[pos + 2] != tag || sig[pos + 3] != tag) return 0;
    return ((coded & 1u) ? 0x01000000u : 0x02000000u) | rid;
}

uint32_t linked_round_parameter(std::string_view type, std::string_view name, const std::vector<uint8_t>& sig) {
    if (name != "Round" || sig.size() < 6 || sig[0] || (sig[1] != 2 && sig[1] != 3)) return 0;
    const bool single = type == "System.MathF" || type == "System.Single";
    if (!single && type != "System.Math" && type != "System.Double") return 0;
    if (sig[2] != (single ? 12 : 13) || sig[3] != sig[2] || (sig[1] == 3 && sig[4] != 8)) return 0;
    size_t pos = sig[1] + 2;
    if (sig[pos++] != 0x11 || pos == sig.size()) return 0;
    const auto coded = metadata::accessor::compressed(metadata::ByteReader(sig), pos);
    const auto rid = coded >> 2;
    if (pos != sig.size() || !rid || rid > 0xffffffu || (coded & 3u) > 1) return 0;
    return ((coded & 1u) ? 0x01000000u : 0x02000000u) | rid;
}

bool linked_rune_format_member(const MemberIdentity& ref) {
    return ref.name == "TryFormat" && core_reference(ref) &&
           (ref.type == "System.IUtf8SpanFormattable" || ref.type == "System.ISpanFormattable");
}

LinkedTarget linked_rune_format_target(LinkedModules& modules, const Module& source, uint32_t member,
                                       const MemberIdentity& ref) {
    const auto& tables = source.tables;
    const auto row = member & 0xffffffu;
    if (!linked_rune_format_member(ref) || member >> 24 != 10 || !row || row > tables.count(10))
        unsupported("invalid Rune format interface");
    // A shared MemberRef also dispatches integer boxes. Only a caller with
    // a real Rune TypeRef needs the additional managed implementation.
    const Module* core = nullptr;
    uint32_t owner = 0;
    for (uint32_t i = 1; i <= tables.count(1); ++i) {
        if (tables.string(tables.get(1, i, 1)) != "Rune" || !runtime_type(source, i, "Rune", "System.Text"))
            continue;
        uint32_t actual = 0;
        const auto* origin = modules.runtime_definition(source, 0x01000000u | i, actual);
        if (!origin || !linked_core_module(*origin) || (core && (core != origin || owner != actual)))
            unsupported("invalid Rune format receiver");
        core = origin;
        owner = actual;
    }
    if (!core) return {};
    const auto parent = tables.get(10, row, 0);
    const bool utf8 = ref.type == "System.IUtf8SpanFormattable";
    const auto resolve = [&](uint32_t token, uint32_t& type) {
        return token >> 24 == 1 && modules.runtime_definition(source, token, type) == core;
    };
    LinkedRuneFormat caller, local;
    uint32_t iface = 0;
    if ((parent & 7u) != 1 || tables.string(tables.get(10, row, 1)) != ref.name ||
        !resolve(0x01000000u | (parent >> 3), iface) ||
        !timeout_class(*core, iface, "System", utf8 ? "IUtf8SpanFormattable" : "ISpanFormattable", 0x1000a1u) ||
        core->classes.at(iface).generic || !linked_rune_format_shape(ref.signature, utf8, caller) ||
        !resolve(caller.destination, local.destination) || !resolve(caller.format, local.format) ||
        !resolve(caller.provider, local.provider))
        unsupported("invalid Rune format forwarding");
    const auto& t = core->tables;
    const auto rid = iface & 0xffffffu;
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const Method* slot = nullptr;
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        const auto& method = definition(core->image, 0x06000000u | i);
        if (method.name != ref.name) continue;
        if (slot || core->owners.at(method.token) != iface || !linked_rune_format_slot(*core, method, utf8, local))
            unsupported("invalid Rune format declaration");
        slot = &method;
    }
    const auto* selected = slot ? explicit_box_method(*core, *slot, owner) : nullptr;
    LinkedSignature slots;
    if (!selected || selected->name != ref.type + ".TryFormat" ||
        !timeout_declaration(*core, *selected, 0x1e1u, 0x20) || !linked_rune_signature(*core, *selected, slots))
        unsupported("invalid Rune format implementation");
    return {&core->image, selected, {}};
}

bool linked_rune_comparable_member(const MemberIdentity& ref) {
    return ref.name == "CompareTo" && ref.type == "System.IComparable" && core_reference(ref) &&
           ref.signature == Bytes{0x20, 1, 8, 0x1c};
}

LinkedTarget linked_rune_comparable_target(LinkedModules& modules, const Module& source, uint32_t member,
                                           const MemberIdentity& ref) {
    const auto& tables = source.tables;
    const auto row = member & 0xffffffu;
    if (!linked_rune_comparable_member(ref) || member >> 24 != 10 || !row || row > tables.count(10))
        unsupported("invalid Rune comparable interface");
    const Module* core = nullptr;
    uint32_t owner = 0;
    for (uint32_t i = 1; i <= tables.count(1); ++i) {
        if (tables.string(tables.get(1, i, 1)) != "Rune" || !runtime_type(source, i, "Rune", "System.Text"))
            continue;
        uint32_t actual = 0;
        const auto* origin = modules.runtime_definition(source, 0x01000000u | i, actual);
        if (!origin || !linked_core_module(*origin) || (core && (core != origin || owner != actual)))
            unsupported("invalid Rune comparable receiver");
        core = origin;
        owner = actual;
    }
    if (!core) return {};
    const auto parent = tables.get(10, row, 0);
    uint32_t iface = 0;
    if ((parent & 7u) != 1 || tables.string(tables.get(10, row, 1)) != ref.name ||
        modules.runtime_definition(source, 0x01000000u | (parent >> 3), iface) != core ||
        !timeout_class(*core, iface, "System", "IComparable", 0x1000a1u) ||
        core->classes.at(iface).generic)
        unsupported("invalid Rune comparable forwarding");
    const auto& t = core->tables;
    const auto rid = iface & 0xffffffu;
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const Method* slot = nullptr;
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        const auto& method = definition(core->image, 0x06000000u | i);
        if (method.name != ref.name) continue;
        if (slot || core->owners.at(method.token) != iface || !linked_rune_comparable_slot(*core, method))
            unsupported("invalid Rune comparable declaration");
        slot = &method;
    }
    const auto* selected = slot ? explicit_box_method(*core, *slot, owner) : nullptr;
    if (!selected) unsupported("invalid Rune comparable implementation");
    LinkedSignature slots;
    const auto srow = selected->token & 0xffffffu;
    const auto srange = t.blob(t.get(6, srow, 4));
    if (selected->name != "System.IComparable.CompareTo" ||
        &definition(core->image, selected->token) != selected || !t.get(6, srow, 0) ||
        t.get(6, srow, 1) || t.get(6, srow, 2) != 0x1e1u ||
        t.string(t.get(6, srow, 3)) != selected->name ||
        srange.offset != selected->signature_offset || srange.size != selected->signature_size ||
        !linked_rune_signature(*core, *selected, slots))
        unsupported("invalid Rune comparable implementation");
    return {&core->image, selected, {}};
}

bool linked_convertible_member(const MemberIdentity& ref) {
    const auto& sig = ref.signature;
    if (ref.type != "System.IConvertible" || !core_reference(ref) || sig.size() < 5 ||
        sig[0] != 0x20 || sig[1] != 1 || sig[3] != 0x12) return false;
    const auto* result = convertible::scalar(sig[2]);
    return result && ref.name == result->operation;
}

Kind LinkedFunction::boxed_kind() const {
    if (boxed_receiver() && function.method) {
        for (const auto& type : convertible::types)
            if (type.type == function.method->type) return type.box;
    }
    return Kind::Void;
}

uint8_t LinkedFunction::boxed_load() const {
    if (boxed_receiver() && function.method) {
        for (const auto& type : convertible::types)
            if (type.type == function.method->type && !convertible::private_pair(type.tag, slots.result))
                return type.load;
    }
    return 0;
}

bool linked_thread_receiver(const LinkedFunction& body) {
    return body.receiver == Type{Kind::SyncPrimitive, sync_primitive::ActiveThread};
}

bool linked_current_thread_member(const MemberIdentity& ref) {
    return ref.type == "System.Threading.Thread" && ref.name == "get_CurrentThread" &&
           ref.assembly == sync_primitive::thread_assembly;
}

bool linked_current_thread_result(const Module& source, uint32_t member, const Module& target, const Method& method) {
    const auto row = member & 0xffffffu;
    const auto& t = source.tables;
    if (member >> 24 != 10 || !row || row > t.count(10) || !linked_core_module(target) ||
        !current_thread_method(target, method, false)) return false;
    Shape sig(source, t.blob(t.get(10, row, 2)));
    uint32_t type = 0;
    return sig.take({0, 0, 0x12}) && sig.type_ref(type) && sig.end() &&
           t.get(10, row, 0) == (((type & 0xffffffu) << 3) | 1u) &&
           assembly_type_ref(source, type & 0xffffffu, "Thread", "System.Threading", sync_primitive::thread_assembly);
}

bool linked_thread_reader_member(const MemberIdentity& ref) {
    return ref.type == "System.Threading.Thread" &&
           ref.assembly == sync_primitive::thread_assembly &&
           ((ref.name == "get_ManagedThreadId" && ref.signature == Bytes{0x20, 0, 8}) ||
            (ref.name == "get_IsAlive" && ref.signature == Bytes{0x20, 0, 2}));
}

bool linked_thread_schedule_member(const MemberIdentity& ref) {
    return ref.type == "System.Threading.Thread" && ref.assembly == sync_primitive::thread_assembly &&
        ((ref.name == "Yield" && ref.signature == Bytes{0, 0, 2}) ||
         (ref.name == "SpinWait" && ref.signature == Bytes{0, 1, 1, 8}) ||
         (ref.name == "Sleep" && (ref.signature == Bytes{0, 1, 1, 8} || linked_time_candidate(ref))));
}

bool linked_candidate(const MemberIdentity& ref) {
    if (linked_thread_reader_member(ref) || linked_current_thread_member(ref) || linked_thread_schedule_member(ref)) return true;
    if (ref.type == "System.AppDomain" && ref.name == "GetCurrentThreadId")
        return core_reference(ref) && ref.signature == Bytes{0, 0, 8};
    if (linked_convertible_member(ref)) return true;
    if (core_reference(ref) && linked_sincos_result(ref.type, ref.name, ref.signature)) return true;
    if (core_reference(ref) && linked_round_parameter(ref.type, ref.name, ref.signature)) return true;
    if (ref.type == monitor_type && ref.assembly == atomic_threading_assembly)
        return monitor_request(ref.name, ref.signature) || linked_time_candidate(ref);
    if (linked_json_member(ref) || linked_utf8_parser_member(ref)) return true;
    if (linked_xml_convert(ref)) return true;
    if (ref.type == "System.ArgumentException" && core_reference(ref) &&
        (ref.name == "ThrowIfNullOrEmpty" || ref.name == "ThrowIfNullOrWhiteSpace") &&
        ref.signature == Bytes{0, 2, 1, 14, 14}) return true;
    if (linked_time_candidate(ref)) return true;
    if (linked_half_operator(ref.type, ref.name)) {
        LinkedSignature slots;
        return linked_half_operand(ref.name, ref.signature, slots) >> 24 == 1;
    }
    if (const auto tag = linked_wrapped_result(ref.type, ref.name))
        return linked_value_parameter(ref.signature, tag) != 0;
    if (const auto numeric = linked_char_numeric_tag(ref.type, ref.name)) {
        if (core_reference(ref))
            return ref.signature == Bytes{0, 1, numeric, 3} || ref.signature == Bytes{0, 2, numeric, 0x0e, 8};
    }
    if (ref.type == "System.Text.Rune" && core_reference(ref)) {
        LinkedSignature slots;
        LinkedRuneTypes names;
        const auto reference = [](uint32_t token) { return !token || token >> 24 == 1; };
        return linked_rune_shape(ref.name, ref.signature, names, slots) && reference(names.rune) &&
               reference(names.span) && reference(names.enum_result);
    }
    if (ref.type == "System.Char" && ref.name == "ConvertToUtf32" && core_reference(ref))
        return utf32_shape(ref.signature);
    if (linked_string_order(ref) || linked_string_instance(ref) || linked_builder_instance(ref) ||
        linked_stream_reader(ref) ||
        linked_char_comparison(ref) || linked_calendar_member(ref) ||
        (core_reference(ref) && linked_category_result(ref.type, ref.name, ref.signature)) ||
        (ref.type == "System.Char" && core_reference(ref) &&
         (indexed_char_shape(ref.name, ref.signature) || invariant_char_shape(ref.name, ref.signature))) ||
        (ref.type == "System.String" && core_reference(ref) && string_static_shape(ref.name, ref.signature))) return true;
    if (ref.type == "System.Math" && ref.name == "BigMul" &&
        ref.signature == Bytes{0, 3, 11, 11, 11, 0x10, 11}) return true;
    if (linked_decimal_candidate(ref)) return true;
    LinkedSignature sig;
    const bool application = unsigned_reference(ref);
    if (!linked_signature(ref.signature, 0, false, sig))
        return application && linked_integer_reference(ref.signature, sig);
    if (application) return true;
    return family(ref.type, ref.name, sig);
}

LinkedGraph::LinkedGraph(const ManagedCalls* owner, const Image& source, const Instruction& ins,
                         LinkedModules& modules, const Function& caller, const Module& core,
                         const metadata::ClosedMethodSpec& declaration)
    : owner_(owner), source_(&source), member_(ins.operand), constructed_(true),
      method_arguments_(caller.method_arguments), declaring_arguments_(caller.declaring_arguments),
      constraint_(ins.constraint), caller_token_(caller.method->token) {
    const auto target = integer_operator_target(core, declaration);
    const bool direct = target.method->token != declaration.method_token;
    frame_bytes_ = Builder(modules, functions_, bytes_).build(target, nullptr, Type{}, direct);
}

LinkedGraph::LinkedGraph(const ManagedCalls* owner, const Image& source, uint32_t member,
                         LinkedModules& modules, const LinkedTarget& target, bool constructed,
                         const Function* caller, const LinkedSpanBorrow* borrow, Type qualifier)
    : owner_(owner), source_(&source), member_(member), constructed_(constructed) {
    if (caller) {
        method_arguments_ = caller->method_arguments;
        declaring_arguments_ = caller->declaring_arguments;
    }
    frame_bytes_ = Builder(modules, functions_, bytes_).build(target, borrow, qualifier);
    if (!root().stream_receiver()) return;
    const auto& module = *root().module;
    const auto& method = *root().function.method;
    const auto seal = [&](const Method& selected, StreamRoute route) {
        auto bodies = std::make_unique<std::deque<LinkedFunction>>();
        const auto retained = Builder(modules, *bodies, bytes_).build_stream(module, selected, route);
        if (retained > frame_map_limit - frame_bytes_)
            throw ParseError{7, 0, "linked frame map limit"};
        frame_bytes_ += retained;
        const auto& entry = bodies->front();
        if (!entry.stream_receiver() || entry.stream_route != route ||
            !indirect::equal(entry.function.signature, root().function.signature))
            unsupported("incompatible stream override");
        return bodies;
    };
    if (null_source_entry(root())) {
        // Nonvirtual wrappers retain their own IL. Only their inner callvirt
        // instructions select the alternative receiver's implementation.
        const bool wrapper = method.type == "System.IO.Stream";
        const auto base = wrapper ? root().function.owner : module.classes.at(root().function.owner).base;
        const auto type = null_stream_implementation(module, base);
        const auto* impl = wrapper ? &method : matching_stream_slot(module, type, method);
        if (!type || !impl) unsupported("missing NullStream override");
        null_source_ = seal(*impl, StreamRoute::NullSource);
    }
    if (root().stream_transfer()) null_sink_ = seal(method, StreamRoute::NullSink);
    if (root().async_memory()) {
        const auto base = module.classes.at(root().function.owner).base;
        const auto type = nested_stream_implementation(module, base, "SyncStream");
        const auto* slot = matching_stream_slot(module, base, method);
        if (!type || !slot || matching_stream_slot(module, type, *slot))
            unsupported("missing inherited asynchronous buffer slot");
        sync_memory_ = seal(*slot, StreamRoute::SyncMemory);
        sync_null_ = seal(*slot, StreamRoute::SyncNull);
    }
    if (root().async_flush()) {
        const auto base = method.type == "System.IO.Stream"
            ? root().function.owner : module.classes.at(root().function.owner).base;
        const auto type = nested_stream_implementation(module, base, "SyncStream");
        const auto* slot = matching_stream_slot(module, base, method);
        if (!slot || !stream_work::inherits_flush(module, type))
            unsupported("missing inherited synchronized flush slot");
        sync_memory_ = seal(*slot, StreamRoute::SyncMemory);
        sync_null_ = seal(*slot, StreamRoute::SyncNull);
    }
    if (sync_stream_entry(method)) {
        const auto base = module.classes.at(root().function.owner).base;
        const auto type = nested_stream_implementation(module, base, "SyncStream");
        const auto* wrapper = matching_stream_slot(module, type, method);
        if (!wrapper) unsupported("missing synchronized stream wrapper");
        sync_memory_ = seal(*wrapper, StreamRoute::SyncMemory);
        sync_null_ = seal(*wrapper, StreamRoute::SyncNull);
    }
}

LinkedGraph::LinkedGraph(const ManagedCalls* owner, const Module& source, uint32_t member,
                         LinkedModules& modules, const MemberIdentity& ref)
    : owner_(owner), source_(&source.image), member_(member), constructed_(false) {
    frame_bytes_ = Builder(modules, functions_, bytes_).build_boxed(source, member, ref);
}

const LinkedFunction* LinkedGraph::stream_entry(StreamRoute route) const {
    if (!root().stream_receiver()) return nullptr;
    if (route == StreamRoute::Memory) return &root();
    if (route == StreamRoute::NullSource && null_source_) return &null_source_->front();
    if (route == StreamRoute::NullSink && null_sink_) return &null_sink_->front();
    if (route == StreamRoute::SyncMemory && sync_memory_) return &sync_memory_->front();
    if (route == StreamRoute::SyncNull && sync_null_) return &sync_null_->front();
    return nullptr;
}

const LinkedFunction* LinkedGraph::boxed_override(Kind kind) const {
    if (!root().boxed_receiver() || kind == Kind::Void) return nullptr;
    for (const auto& body : functions_)
        if (body.boxed_kind() == kind) return &body;
    return nullptr;
}

const LinkedFunction* LinkedGraph::calendar_override(uint32_t system) const {
    if (!root().calendar_algorithm_slot() ||
        system == calendars::Base || system == calendars::EastAsian || system >= calendars::Count) return nullptr;
    const Type owner{Kind::CalendarReference, calendars::algorithm_owner(system)};
    for (const auto& target : functions_)
        if (target.receiver == owner) return &target;
    return nullptr;
}

bool linked_wide_int_candidate(const MemberIdentity& ref, const metadata::Tables* tables) {
    return linked_wide_int::candidate(ref, tables);
}

#include "vm/typed/linked_builder_append.inc"
#include "vm/typed/linked_builder_append_bind.inc"
#include "vm/typed/linked_builder_append_run.inc"
#include "vm/typed/linked_string_edit.inc"
#include "vm/typed/linked_string_edit_bind.inc"
#include "vm/typed/linked_string_edit_run.inc"

#include "vm/typed/linked_string_casing.inc"
#include "vm/typed/linked_string_casing_bind.inc"
#include "vm/typed/linked_string_casing_run.inc"

}  // namespace novaclr::vm::typed

#include "vm/typed/linked_span_order_bind.inc"
#include "vm/typed/linked_span_order_run.inc"
#include "vm/typed/linked_guid_bind.inc"
#include "vm/typed/linked_guid_run.inc"
#include "vm/typed/linked_bit_converter_bind.inc"
#include "vm/typed/linked_bit_converter_run.inc"
