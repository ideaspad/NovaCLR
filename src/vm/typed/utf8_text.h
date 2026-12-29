#ifndef NOVACLR_VM_TYPED_UTF8_TEXT_H
#define NOVACLR_VM_TYPED_UTF8_TEXT_H

#include "vm/typed/bind_extension.h"

#include <utility>
#include <vector>

namespace novaclr::vm::typed::utf8_text {

constexpr auto facade = "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
constexpr Type standard{Kind::StandardFormat}, address{Kind::StandardFormatAddress};
constexpr Type integer{Kind::I32}, string{Kind::String}, chars{Kind::ReadOnlyCharSpan};

enum Op : uint32_t {
    Construct, Symbol, Precision, HasPrecision, IsDefault, Equals, ObjectEquals, NotEquals,
    Hash, ToString, Parse, TryParse, Implicit, Write, Read
};

inline bool owner(const Module& module, uint32_t row) {
    return assembly_type_ref(module, row, "StandardFormat", "System.Buffers", facade);
}

inline bool format(Shape& sig) {
    uint32_t token = 0;
    return sig.take({0x11}) && sig.type_ref(token) && owner(sig.module(), token & 0xffffffu);
}

inline bool span(Shape& sig, bool ro, uint8_t tag) {
    return sig.take({0x15, 0x11}) && sig.runtime(ro ? "ReadOnlySpan`1" : "Span`1") && sig.take({1, tag});
}

inline bool member(uint32_t token, std::string_view name, Shape sig, bool constrained, Call& result) {
    const auto set = [&](Op op, Type type, std::vector<Type> args, bool instance = true) {
        result = {{type, std::move(args), instance}, instance ? standard : Type{}, token, Builtin::Utf8Text, op};
        return true;
    };
    if (name == "GetHashCode" && sig.end({0x20, 0, 8})) return set(Hash, integer, {});
    if (name == "ToString" && sig.end({0x20, 0, 14})) return set(ToString, string, {});
    if (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})) return set(ObjectEquals, integer, {{Kind::Object}});
    if (constrained) return false;
    if (name == ".ctor" && sig.end({0x20, 2, 1, 3, 5})) return set(Construct, {}, {integer, integer});
    if (name == "get_Symbol" && sig.end({0x20, 0, 3})) return set(Symbol, integer, {});
    if (name == "get_Precision" && sig.end({0x20, 0, 5})) return set(Precision, integer, {});
    if (name == "get_HasPrecision" && sig.end({0x20, 0, 2})) return set(HasPrecision, integer, {});
    if (name == "get_IsDefault" && sig.end({0x20, 0, 2})) return set(IsDefault, integer, {});
    if (name == "Equals" && sig.take({0x20, 1, 2}) && format(sig) && sig.end())
        return set(Equals, integer, {standard});
    if ((name == "op_Equality" || name == "op_Inequality") && sig.take({0, 2, 2}) &&
        format(sig) && format(sig) && sig.end())
        return set(name == "op_Equality" ? Equals : NotEquals, integer, {standard, standard}, false);
    if (name == "op_Implicit" && sig.take({0, 1}) && format(sig) && sig.end({3}))
        return set(Implicit, standard, {integer}, false);
    if (name == "Parse" && sig.take({0, 1}) && format(sig)) {
        if (sig.end({14})) return set(Parse, standard, {string}, false);
        if (span(sig, true, 3) && sig.end()) return set(Parse, standard, {chars}, false);
    }
    if (name == "TryParse" && sig.take({0, 2, 2}) && span(sig, true, 3) &&
        sig.take({0x10}) && format(sig) && sig.end()) return set(TryParse, integer, {chars, address}, false);
    return false;
}

inline bool constrained(const Module& m, uint32_t token, uint32_t constraint, Call& result) {
    if ((constraint >> 24) != 1 || !owner(m, constraint & 0xffffffu) || (token >> 24) != 10) return false;
    const auto row = token & 0xffffffu;
    const auto& tables = m.tables;
    if (!row || row > tables.count(10)) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7) != 1 || !runtime_type(m, parent >> 3, "Object")) return false;
    return member(token, tables.string(tables.get(10, row, 1)),
                  Shape(m, tables.blob(tables.get(10, row, 2))), true, result);
}

inline Type scalar(uint32_t tag, bool byref) {
    switch (tag) {
    case 14: return {byref ? Kind::DecimalAddress : Kind::Decimal};
    case 15: return {byref ? Kind::GuidAddress : Kind::GuidValue};
    case 16: return {byref ? Kind::TimeSpanAddress : Kind::TimeSpan};
    case 17: return {byref ? Kind::DateTimeAddress : Kind::DateTime};
    case 18: return {byref ? Kind::DateTimeOffsetAddress : Kind::DateTimeOffset};
    default: break;
    }
    if (tag >= 10) {
        if (byref) return {Kind::NativeAddress, tag >= 12 ? tag : 0u};
        return {tag == 12 ? Kind::F32 : tag == 13 ? Kind::F64 : Kind::I64};
    }
    return byref ? Type{Kind::ByRef, tag == 8 ? 0u : tag} : integer;
}

inline bool bind(const BindingRequest& req, Call& result) {
    if (req.instantiated || req.method_arity || req.int_comparer || req.forwarding_exception ||
        (req.parent & 7) != 1) return false;
    const auto row = req.parent >> 3;
    if (owner(req.module, row)) return member(req.token, req.name, req.shape, false, result);
    const bool read = req.name == "TryParse";
    if (!read && req.name != "TryFormat") return false;
    if (!assembly_type_ref(req.module, row, read ? "Utf8Parser" : "Utf8Formatter",
                           "System.Buffers.Text", facade)) return false;
    auto sig = req.shape;
    if (!sig.take({0, 4, 2}) || (read && !(span(sig, true, 5) && sig.take({0x10})))) return false;
    uint8_t tag = 2;
    while (tag <= 13 && (tag == 3 || !sig.take({tag}))) ++tag;
    if (tag > 13) {
        if (!sig.take({0x11})) return false;
        constexpr std::string_view names[]{"Decimal", "Guid", "TimeSpan", "DateTime", "DateTimeOffset"};
        while (tag <= 18 && !sig.runtime(names[tag - 14])) ++tag;
        if (tag > 18) return false;
    }
    const auto type = scalar(tag, read);
    if (read) {
        // The I4/U4 and I8/U8 parsers use closed CoreLib methods.
        if ((tag >= 8 && tag <= 11) || !sig.end({0x10, 8, 3})) return false;
        result = {{integer, {{Kind::ReadOnlyByteSpan}, type, {Kind::ByRef}, integer}, false},
                  {}, req.token, Builtin::Utf8Text, (uint32_t{tag} << 8) | Read};
    } else {
        if (!span(sig, false, 5) || !sig.take({0x10, 8}) || !format(sig) || !sig.end()) return false;
        result = {{integer, {type, {Kind::ByteSpan}, {Kind::ByRef}, standard}, false},
                  {}, req.token, Builtin::Utf8Text, (uint32_t{tag} << 8) | Write};
    }
    return true;
}

}  // namespace novaclr::vm::typed::utf8_text
#endif
