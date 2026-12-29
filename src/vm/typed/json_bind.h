#ifndef NOVACLR_VM_TYPED_JSON_BIND_H
#define NOVACLR_VM_TYPED_JSON_BIND_H

#include "vm/typed/io_record.h"

namespace novaclr::vm::typed::json_write {

inline constexpr Type writer{Kind::JsonWriter}, options{Kind::JsonOptions}, text{Kind::JsonText};

inline Type identity(const Module& module, uint32_t row) {
    constexpr auto assembly = "System.Text.Json, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    constexpr auto ns = "System.Text.Json";
    if (assembly_type_ref(module, row, "Utf8JsonWriter", ns, assembly)) return writer;
    if (assembly_type_ref(module, row, "JsonWriterOptions", ns, assembly)) return options;
    if (assembly_type_ref(module, row, "JsonEncodedText", ns, assembly)) return text;
    return {};
}

enum class Op : uint32_t {
    Create, Flush, Dispose, Reset, Committed, Pending, Depth, Options,
    Indent, Width, Character, NewLine, Maximum, Skip,
    Encode, Value, Equals, Object, Array, EndObject, EndArray, Name, Null, Bool,
    Signed, Unsigned, Wide, UWide, Real, Decimal, String, Guid, Date, Binary, Comment,
    Raw, Segment, Base64Segment, EncodedBytes
};

inline bool struct_type(Shape& s, Type expected) {
    uint32_t ref = 0;
    auto next = s;
    if (!next.take({17}) || !next.type_ref(ref) || identity(s.module(), ref & 0xffffffu) != expected) return false;
    s.commit(next);
    return true;
}

inline Type string_type(Shape& s) {
    if (s.take({14})) return {Kind::String};
    if (struct_type(s, text)) return text;
    if (s.take({21, 17}) && s.runtime("ReadOnlySpan`1")) {
        if (s.take({1, 3})) return {Kind::ReadOnlyCharSpan};
        if (s.take({1, 5})) return {Kind::ReadOnlyByteSpan};
    }
    return {};
}

inline bool bind(const BindingRequest& r, Call& result) {
    if (r.instantiated || r.method_arity || r.int_comparer || r.forwarding_exception || (r.parent & 7u) != 1)
        return false;
    const auto owner = identity(r.module, r.parent >> 3);
    if (owner.kind == Kind::Void) return false;
    constexpr Type i{Kind::I32}, str{Kind::String}, bytes{Kind::ReadOnlyByteSpan};
    const auto name = r.name;
    auto s = r.shape;
    const auto save = [&](Op op, Type out = {}, std::vector<Type> args = {}, bool instance = true) {
        result = {{out, args, instance}, instance ? owner : Type{}, r.token, Builtin::JsonWriter,
                  static_cast<uint32_t>(op)};
        return true;
    };
    if (owner == options) {
        const auto property = [&](std::string_view key, Op op, uint8_t tag, Type t) {
            if (name.size() < 4 || name.substr(4) != key) return false;
            if (name.substr(0, 4) == "get_") return s.end({32, 0, tag}) && save(op, t);
            return name.substr(0, 4) == "set_" && s.end({32, 1, 1, tag}) && save(op, {}, {t});
        };
        return property("Indented", Op::Indent, 2, i) || property("SkipValidation", Op::Skip, 2, i) ||
               property("IndentCharacter", Op::Character, 3, i) || property("IndentSize", Op::Width, 8, i) ||
               property("MaxDepth", Op::Maximum, 8, i) || property("NewLine", Op::NewLine, 14, str);
    }
    if (owner == text) {
        if (name == "Encode" && s.take({0, 2}) && struct_type(s, text)) {
            const auto input = string_type(s);
            uint32_t ref = 0;
            return input.kind != Kind::Void && input != text && s.take({18}) && s.type_ref(ref) &&
                   assembly_type_ref(r.module, ref & 0xffffffu, "JavaScriptEncoder", "System.Text.Encodings.Web",
                       "System.Text.Encodings.Web, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0") &&
                   s.end() && save(Op::Encode, text, {input, {Kind::Object}}, false);
        }
        if (name == "get_EncodedUtf8Bytes")
            return s.take({32, 0}) && string_type(s) == bytes && s.end() && save(Op::EncodedBytes, bytes);
        if (name == "Equals") return s.take({32, 1, 2}) && struct_type(s, text) && s.end() && save(Op::Equals, i, {text});
        return (name == "get_Value" || name == "ToString") && s.end({32, 0, 14}) && save(Op::Value, str);
    }
    if (name == ".ctor") return s.take({32, 2, 1, 18}) && s.runtime("Stream", "System.IO") &&
        struct_type(s, options) && s.end() && save(Op::Create, {}, {io_record::stream_type, options});
    if (name == "Reset") return (s.end({32, 0, 1}) && save(Op::Reset)) ||
        (s.take({32, 1, 1, 18}) && s.runtime("Stream", "System.IO") && s.end() && save(Op::Reset, {}, {io_record::stream_type}));
    if (name == "get_BytesCommitted") return s.end({32, 0, 10}) && save(Op::Committed, {Kind::I64});
    if (name == "get_BytesPending") return s.end({32, 0, 8}) && save(Op::Pending, i);
    if (name == "get_CurrentDepth") return s.end({32, 0, 8}) && save(Op::Depth, i);
    if (name == "get_Options") return s.take({32, 0}) && struct_type(s, options) && s.end() && save(Op::Options, options);
    if (s.end({32, 0, 1})) {
        if (name == "Flush") return save(Op::Flush);
        if (name == "Dispose") return save(Op::Dispose);
        if (name == "WriteStartObject") return save(Op::Object);
        if (name == "WriteStartArray") return save(Op::Array);
        if (name == "WriteEndObject") return save(Op::EndObject);
        if (name == "WriteEndArray") return save(Op::EndArray);
        return name == "WriteNullValue" && save(Op::Null);
    }
    if (name == "WriteRawValue" || name == "WriteStringValueSegment" || name == "WriteBase64StringSegment") {
        if (!s.take({32, 2, 1})) return false;
        const auto input = string_type(s);
        if (!s.end({2})) return false;
        if (name == "WriteBase64StringSegment") return input == bytes && save(Op::Base64Segment, {}, {bytes, i});
        const bool raw = name == "WriteRawValue";
        return (input == bytes || input.kind == Kind::ReadOnlyCharSpan || (raw && input == str)) &&
               save(raw ? Op::Raw : Op::Segment, {}, {input, i});
    }
    const bool one = s.take({32, 1, 1});
    if (!one && !s.take({32, 2, 1})) return false;
    std::vector<Type> args;
    if (!one || name == "WriteStartObject" || name == "WriteStartArray" ||
        name == "WriteNull" || name == "WritePropertyName") {
        const auto key = string_type(s);
        if (key.kind == Kind::Void) return false;
        args.push_back(key);
        if (one) {
            if (!s.end()) return false;
            if (name == "WriteStartObject") return save(Op::Object, {}, args);
            if (name == "WriteStartArray") return save(Op::Array, {}, args);
            return save(name == "WriteNull" ? Op::Null : Op::Name, {}, args);
        }
    }
    const auto scalar = [&](Op op, Type t) {
        args.push_back(t);
        return save(op, {}, args);
    };
    if (name == (one ? "WriteBooleanValue" : "WriteBoolean")) return s.end({2}) && scalar(Op::Bool, i);
    if (name == (one ? "WriteNumberValue" : "WriteNumber")) {
        if (s.end({8})) return scalar(Op::Signed, i);
        if (s.end({9})) return scalar(Op::Unsigned, i);
        if (s.end({10})) return scalar(Op::Wide, {Kind::I64});
        if (s.end({11})) return scalar(Op::UWide, {Kind::I64});
        if (s.end({12})) return scalar(Op::Real, {Kind::F32});
        if (s.end({13})) return scalar(Op::Real, {Kind::F64});
        return s.take({17}) && s.runtime("Decimal") && s.end() && scalar(Op::Decimal, {Kind::Decimal});
    }
    if (name == (one ? "WriteBase64StringValue" : "WriteBase64String"))
        return string_type(s) == bytes && s.end() && scalar(Op::Binary, bytes);
    if (one && name == "WriteCommentValue") {
        const auto comment = string_type(s);
        return comment.kind != Kind::Void && comment != text && s.end() && scalar(Op::Comment, comment);
    }
    if (name != (one ? "WriteStringValue" : "WriteString")) return false;
    auto temporal = s;
    if (temporal.take({17})) {
        if (temporal.runtime("Guid") && temporal.end()) return scalar(Op::Guid, {Kind::GuidValue});
        if (temporal.runtime("DateTime") && temporal.end()) return scalar(Op::Date, {Kind::DateTime});
        if (temporal.runtime("DateTimeOffset") && temporal.end()) return scalar(Op::Date, {Kind::DateTimeOffset});
        if (!struct_type(s, text)) return false;
        return s.end() && scalar(Op::String, text);
    }
    const auto value = string_type(s);
    return value.kind != Kind::Void && s.end() && scalar(Op::String, value);
}

}  // namespace novaclr::vm::typed::json_write
#endif
