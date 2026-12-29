#ifndef NOVACLR_VM_TYPED_JSON_DOCUMENT_BIND_H
#define NOVACLR_VM_TYPED_JSON_DOCUMENT_BIND_H

#include "vm/typed/io_record.h"

namespace novaclr::vm::typed::json_dom {

inline constexpr Type doc{Kind::JsonDoc}, options{Kind::JsonDocOptions}, element{Kind::JsonElement},
                      property{Kind::JsonProperty}, elements{Kind::JsonArrayIter}, properties{Kind::JsonObjectIter};

inline bool named(const Module& m, uint32_t row, std::string_view name) {
    return assembly_type_ref(m, row, name, "System.Text.Json",
        "System.Text.Json, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0");
}

inline Type identity(const Module& m, uint32_t row) {
    const auto& t = m.tables;
    if (!row || row > t.count(1)) return {};
    const auto scope = t.get(1, row, 0);
    if ((scope & 3) == 3 && t.string(t.get(1, row, 2)).empty() && named(m, scope >> 2, "JsonElement")) {
        const auto name = t.string(t.get(1, row, 1));
        if (name == "ArrayEnumerator") return elements;
        if (name == "ObjectEnumerator") return properties;
    }
    if (named(m, row, "JsonDocument")) return doc;
    if (named(m, row, "JsonElement")) return element;
    if (named(m, row, "JsonProperty")) return property;
    if (named(m, row, "JsonDocumentOptions")) return options;
    return {};
}

inline bool value_type(Type t) {
    return t == options || t == element || t == property || t == elements || t == properties;
}

inline bool enum_type(const Module& m, uint32_t token) {
    return token >> 24 == 1 && (named(m, token & 0xffffffu, "JsonValueKind") ||
                               named(m, token & 0xffffffu, "JsonCommentHandling"));
}

enum class Op : uint32_t {
    Parse, DeepEquals, Binary, Root, Dispose, Duplicates, Depth, Trailing, Comments, KindOf, Item, ArrayLength, PropertyCount,
    GetProperty, TryProperty, Equals, Boolean, String, Text, Raw, Clone, Name, Value, Guid, TryGuid, Date, TryBinary,
    Integer, TryInteger, Decimal, TryDecimal, Real, Array, Object, Current, Move, Reset, Rewind
};

inline bool constrained(const Module& m, uint32_t token, uint32_t constraint, Call& result) {
    const auto& t = m.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10) || constraint >> 24 != 1) return false;
    const auto self = identity(m, constraint & 0xffffffu);
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1) return false;
    const auto name = t.string(t.get(10, row, 1));
    const Shape sig(m, t.blob(t.get(10, row, 2)));
    if ((self == element || self == property) && runtime_type(m, parent >> 3, "Object") &&
        name == "ToString" && sig.end({32, 0, 14})) {
        result = {{{Kind::String}, {}, true}, self, token, Builtin::JsonDocument, static_cast<uint32_t>(Op::Text)};
        return true;
    }
    if ((self == elements || self == properties) && runtime_type(m, parent >> 3, "IDisposable") &&
        name == "Dispose" && sig.end({32, 0, 1})) {
        result = {{{}, {}, true}, self, token, Builtin::JsonDocument, static_cast<uint32_t>(Op::Dispose)};
        return true;
    }
    return false;
}

inline bool ref(Shape& s, Type expected) {
    uint32_t token = 0;
    return s.take({static_cast<uint8_t>(expected == doc ? 18 : 17)}) && s.type_ref(token) &&
           identity(s.module(), token & 0xffffffu) == expected;
}

inline bool enumeration(Shape& s, std::string_view name) {
    uint32_t token = 0;
    return s.take({17}) && s.type_ref(token) && named(s.module(), token & 0xffffffu, name);
}

inline Type input_type(Shape& s, bool memory = false) {
    if (s.take({14})) return {Kind::String};
    if (!s.take({21, 17}) || !s.runtime(memory ? "ReadOnlyMemory`1" : "ReadOnlySpan`1")) return {};
    if (s.take({1, 3})) return {memory ? Kind::ReadOnlyCharMemory : Kind::ReadOnlyCharSpan};
    if (s.take({1, 5})) return {memory ? Kind::ReadOnlyByteMemory : Kind::ReadOnlyByteSpan};
    return {};
}

// The low byte is an operation, the high byte retains the exact integer width
// and signedness otherwise erased by the scalar evaluation stack.
inline bool bind(const BindingRequest& r, Call& result) {
    if (r.instantiated || r.int_comparer || r.forwarding_exception || r.method_arity || (r.parent & 7u) != 1)
        return false;
    const auto owner = identity(r.module, r.parent >> 3);
    if (owner.kind == Kind::Void) return false;
    const auto n = r.name;
    auto s = r.shape;
    constexpr Type i{Kind::I32}, str{Kind::String};
    const auto bind_op = [&](Op op, Type out = {}, std::vector<Type> args = {}, uint32_t tag = 0) {
        if (!s.end()) return false;
        const bool instance = op != Op::Parse && op != Op::DeepEquals;
        result = {{out, args, instance}, instance ? owner : Type{}, r.token, Builtin::JsonDocument,
                  static_cast<uint32_t>(op) | (tag << 8)};
        return true;
    };
    if (owner == options) {
        const bool get = n.substr(0, 4) == "get_";
        if (!get && n.substr(0, 4) != "set_") return false;
        if (!(get ? s.take({32, 0}) : s.take({32, 1, 1}))) return false;
        const auto name = n.substr(4);
        const auto setting = [&](Op op) {
            return get ? bind_op(op, i) : bind_op(op, {}, {i});
        };
        if (name == "MaxDepth") return s.take({8}) && setting(Op::Depth);
        if (name == "AllowTrailingCommas") return s.take({2}) && setting(Op::Trailing);
        if (name == "AllowDuplicateProperties") return s.take({2}) && setting(Op::Duplicates);
        return name == "CommentHandling" && enumeration(s, "JsonCommentHandling") && setting(Op::Comments);
    }
    if ((owner == doc || owner == element) && n == "Parse") {
        if (!s.take({0, 2}) || !ref(s, owner)) return false;
        if (owner == doc && s.take({18})) return s.runtime("Stream", "System.IO") && ref(s, options) &&
            bind_op(Op::Parse, doc, {io_record::stream_type, options});
        const auto input = input_type(s, owner == doc);
        return input.kind != Kind::Void && ref(s, options) && bind_op(Op::Parse, owner, {input, options});
    }
    if (owner == doc) {
        if (n == "Dispose") return s.take({32, 0, 1}) && bind_op(Op::Dispose);
        return n == "get_RootElement" && s.take({32, 0}) && ref(s, element) && bind_op(Op::Root, element);
    }
    if (owner == properties || owner == elements) {
        const auto item = owner == properties ? property : element;
        if (n == "get_Current") return s.take({32, 0}) && ref(s, item) && bind_op(Op::Current, item);
        if (n == "GetEnumerator") return s.take({32, 0}) && ref(s, owner) && bind_op(Op::Rewind, owner);
        if (n == "MoveNext") return s.take({32, 0, 2}) && bind_op(Op::Move, i);
        if (n == "Reset") return s.take({32, 0, 1}) && bind_op(Op::Reset);
        return n == "Dispose" && s.take({32, 0, 1}) && bind_op(Op::Dispose);
    }
    if (n == "ToString") return s.take({32, 0, 14}) && bind_op(Op::Text, str);
    if (n == (owner == property ? "NameEquals" : "ValueEquals")) {
        if (!s.take({32, 1, 2})) return false;
        const auto input = input_type(s);
        return input.kind != Kind::Void && bind_op(Op::Equals, i, {input});
    }
    if (owner == property) {
        if (n == "get_Name") return s.take({32, 0, 14}) && bind_op(Op::Name, str);
        return n == "get_Value" && s.take({32, 0}) && ref(s, element) && bind_op(Op::Value, element);
    }
    if (n == "get_ValueKind") return s.take({32, 0}) && enumeration(s, "JsonValueKind") && bind_op(Op::KindOf, i);
    if (n == "get_Item") return s.take({32, 1}) && ref(s, element) && s.take({8}) && bind_op(Op::Item, element, {i});
    if (n == "GetArrayLength") return s.take({32, 0, 8}) && bind_op(Op::ArrayLength, i);
    if (n == "GetPropertyCount") return s.take({32, 0, 8}) && bind_op(Op::PropertyCount, i);
    if (n == "EnumerateArray") return s.take({32, 0}) && ref(s, elements) && bind_op(Op::Array, elements);
    if (n == "EnumerateObject") return s.take({32, 0}) && ref(s, properties) && bind_op(Op::Object, properties);
    if (n == "DeepEquals") return s.take({0, 2, 2}) && ref(s, element) && ref(s, element) &&
        bind_op(Op::DeepEquals, i, {element, element});
    if (n == "TryGetBytesFromBase64")
        return s.take({32, 1, 2, 16, 29, 5}) && bind_op(Op::TryBinary, i,
            {{Kind::ReferenceAddress, static_cast<uint32_t>(Kind::ByteArray)}});
    if (n == "GetDateTime" || n == "GetDateTimeOffset") {
        const bool offset = n == "GetDateTimeOffset";
        return s.take({32, 0, 17}) && s.runtime(offset ? "DateTimeOffset" : "DateTime") &&
               bind_op(Op::Date, {offset ? Kind::DateTimeOffset : Kind::DateTime});
    }
    if (n == "TryGetDateTime" || n == "TryGetDateTimeOffset") {
        const bool offset = n == "TryGetDateTimeOffset";
        return s.take({32, 1, 2, 16, 17}) && s.runtime(offset ? "DateTimeOffset" : "DateTime") &&
               bind_op(Op::Date, i, {{offset ? Kind::DateTimeOffsetAddress : Kind::DateTimeAddress}});
    }
    if (n == "GetBytesFromBase64") return s.take({32, 0, 29, 5}) && bind_op(Op::Binary, {Kind::ByteArray});
    if (n == "GetString") return s.take({32, 0, 14}) && bind_op(Op::String, str);
    if (n == "GetRawText") return s.take({32, 0, 14}) && bind_op(Op::Raw, str);
    if (n == "GetBoolean") return s.take({32, 0, 2}) && bind_op(Op::Boolean, i);
    if (n == "Clone") return s.take({32, 0}) && ref(s, element) && bind_op(Op::Clone, element);
    if (n == "GetProperty" || n == "TryGetProperty") {
        const bool try_get = n == "TryGetProperty";
        if (!(try_get ? s.take({32, 2, 2}) : s.take({32, 1}) && ref(s, element))) return false;
        const auto input = input_type(s);
        if (input.kind == Kind::Void) return false;
        if (!try_get) return bind_op(Op::GetProperty, element, {input});
        return s.take({16}) && ref(s, element) && bind_op(Op::TryProperty, i, {input, {Kind::JsonElementAddress}});
    }
    if (n == "GetGuid") return s.take({32, 0, 17}) && s.runtime("Guid") && bind_op(Op::Guid, {Kind::GuidValue});
    if (n == "TryGetGuid") return s.take({32, 1, 2, 16, 17}) && s.runtime("Guid") &&
        bind_op(Op::TryGuid, i, {{Kind::GuidAddress}});
    if (n == "GetDecimal") return s.take({32, 0, 17}) && s.runtime("Decimal") && bind_op(Op::Decimal, {Kind::Decimal});
    if (n == "TryGetDecimal") return s.take({32, 1, 2, 16, 17}) && s.runtime("Decimal") &&
        bind_op(Op::TryDecimal, i, {{Kind::DecimalAddress}});
    if (n == "TryGetDouble") return s.take({32, 1, 2, 16, 13}) && bind_op(Op::Real, i, {{Kind::NativeAddress, 13}}, 13);
    if (n == "TryGetSingle") return s.take({32, 1, 2, 16, 12}) && bind_op(Op::Real, i, {{Kind::NativeAddress, 12}}, 12);
    if (n == "GetDouble") return s.take({32, 0, 13}) && bind_op(Op::Real, {Kind::F64});
    if (n == "GetSingle") return s.take({32, 0, 12}) && bind_op(Op::Real, {Kind::F32});
    constexpr std::string_view names[]{"SByte", "Byte", "Int16", "UInt16", "Int32", "UInt32", "Int64", "UInt64"};
    const bool try_get = n.substr(0, 6) == "TryGet";
    if (!try_get && n.substr(0, 3) != "Get") return false;
    for (uint8_t tag = 4; tag <= 11; ++tag) {
        if (n.substr(try_get ? 6 : 3) != names[tag - 4]) continue;
        if (!try_get) return s.take({32, 0, tag}) && bind_op(Op::Integer, {tag < 10 ? Kind::I32 : Kind::I64}, {}, tag);
        const Type out = tag < 10 ? Type{Kind::ByRef, tag == 8 ? 0u : uint32_t{tag}} : Type{Kind::NativeAddress};
        return s.take({32, 1, 2, 16, tag}) && bind_op(Op::TryInteger, i, {out}, tag);
    }
    return false;
}

}  // namespace novaclr::vm::typed::json_dom
#endif
