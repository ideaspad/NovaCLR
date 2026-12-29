#ifndef NOVACLR_VM_TYPED_JSON_SERIALIZE_BIND_H
#define NOVACLR_VM_TYPED_JSON_SERIALIZE_BIND_H

#include "vm/typed/json_stream_bind.h"
#include "vm/typed/json_bind.h"
#include "vm/typed/xml_value.h"

namespace novaclr::vm::typed::json_ser {

inline constexpr Type naming{Kind::JsonNaming};
enum class Op : uint32_t {
    Policy, Convert, Key, Property, Read, Text, Bytes, Stream, Document, Element, Node, Writer, Copy
};

inline bool reference(Shape& sig, std::string_view name, uint32_t& row) {
    auto copy = sig;
    uint32_t token = 0;
    if (!copy.take({18}) || !copy.type_ref(token) || !json_dom::named(sig.module(), token & 0xffffffu, name))
        return false;
    row = token & 0xffffffu;
    sig.commit(copy);
    return true;
}

inline Type source(Shape& sig) {
    auto copy = sig;
    auto span = json_dom::input_type(copy);
    if (span.kind != Kind::Void) {
        sig.commit(copy);
        return span;
    }
    if (json_tree::ref(sig, json_tree::node)) return json_tree::node;
    auto doc = sig;
    if (json_dom::ref(doc, json_dom::doc)) {
        sig.commit(doc);
        return json_dom::doc;
    }
    if (sig.take({16})) {
        if (!json_scan::ref(sig, json_scan::reader)) return {};
        return {Kind::JsonReaderAddress};
    }
    if (sig.take({18})) {
        if (!sig.runtime("Stream", "System.IO")) return {};
        return io_record::stream_type;
    }
    if (json_dom::ref(sig, json_dom::element)) return json_dom::element;
    return {};
}

inline bool bind(const BindingRequest& r, Call& result) {
    if (r.int_comparer || r.forwarding_exception || r.method_arity > 1 || (r.parent & 7u) != 1) return false;
    const auto parent = r.parent >> 3;
    auto s = r.shape;
    const auto n = r.name;
    constexpr Type str{Kind::String}, object{Kind::Object};
    const auto save = [&](Op op, Type owner, Type out, std::vector<Type> params, uint8_t tag = 0) {
        if (!s.end()) return false;
        result = {{out, params, owner.kind != Kind::Void}, owner, r.token, Builtin::JsonSerializer,
                  static_cast<uint32_t>(op) | (uint32_t{tag} << 8)};
        return true;
    };
    uint32_t row = 0;
    if (!r.instantiated && json_dom::named(r.module, parent, "JsonNamingPolicy")) {
        if (n == "ConvertName") return s.take({32, 1, 14, 14}) && save(Op::Convert, naming, str, {str});
        constexpr std::string_view policies[] = {"get_CamelCase", "get_SnakeCaseLower", "get_SnakeCaseUpper",
                                                 "get_KebabCaseLower", "get_KebabCaseUpper"};
        for (uint8_t i = 0; i < 5; ++i)
            if (n == policies[i]) return s.take({0, 0}) && reference(s, "JsonNamingPolicy", row) &&
                save(Op::Policy, {}, naming, {}, i + 1);
        return false;
    }
    if (!r.instantiated && json_dom::named(r.module, parent, "JsonSerializerOptions")) {
        const auto owner = xml_settings_type(r.module, parent);
        if (owner.kind != Kind::XmlSettings) return false;
        if (n == "get_DictionaryKeyPolicy" || n == "get_PropertyNamingPolicy")
            return s.take({32, 0}) && reference(s, "JsonNamingPolicy", row) &&
                   save(n == "get_DictionaryKeyPolicy" ? Op::Key : Op::Property, owner, naming, {});
        if (n == "set_DictionaryKeyPolicy" || n == "set_PropertyNamingPolicy")
            return s.take({32, 1, 1}) && reference(s, "JsonNamingPolicy", row) &&
                   save(n == "set_DictionaryKeyPolicy" ? Op::Key : Op::Property, owner, {}, {naming});
        return false;
    }
    if (!r.instantiated && n == "WriteTo") {
        const auto owner = json_dom::identity(r.module, parent);
        if (owner == json_dom::doc || owner == json_dom::element || owner == json_dom::property)
            return s.take({32, 1, 1}) && reference(s, "Utf8JsonWriter", row) &&
                   save(Op::Copy, owner, {}, {json_write::writer});
        if (json_tree::identity(r.module, parent) != json_tree::node || !s.take({32, 2, 1}) ||
            !reference(s, "Utf8JsonWriter", row) || !reference(s, "JsonSerializerOptions", row)) return false;
        const auto config = xml_settings_type(r.module, row);
        return config.kind == Kind::XmlSettings && save(Op::Copy, json_tree::node, {}, {json_write::writer, config});
    }
    if (!json_dom::named(r.module, parent, "JsonSerializer")) return false;
    const bool generic = r.instantiated;
    const uint8_t tag = generic ? r.method_argument_tag : 0;
    if (generic && (tag < 2 || tag > 14)) return false;
    if (!(generic ? s.take({16, 1}) : s.take({0}))) return false;
    const bool stream = n == "Serialize" && s.take({static_cast<uint8_t>(generic ? 3 : 4)});
    if (!stream && !s.take({static_cast<uint8_t>(generic ? 2 : 3)})) return false;
    Type out{};
    Op op;
    std::vector<Type> args;
    if (n == "Deserialize") {
        if (!(generic ? s.take({30, 0}) : s.take({28}))) return false;
        out = generic ? json_tree::scalar(tag) : object;
        op = Op::Read;
        const auto input = source(s);
        if (input.kind == Kind::Void) return false;
        args.push_back(input);
    } else {
        if (stream) {
            if (!s.take({1})) return false;
            if (reference(s, "Utf8JsonWriter", row)) {
                args.push_back(json_write::writer);
                op = Op::Writer;
            } else {
                if (!s.take({18}) || !s.runtime("Stream", "System.IO")) return false;
                args.push_back(io_record::stream_type);
                op = Op::Stream;
            }
        } else if (n == "Serialize" && s.take({14})) {
            op = Op::Text;
            out = str;
        } else if (n == "SerializeToUtf8Bytes" && s.take({29, 5})) {
            op = Op::Bytes;
            out = {Kind::ByteArray};
        } else if (n == "SerializeToDocument" && json_dom::ref(s, json_dom::doc)) {
            op = Op::Document;
            out = json_dom::doc;
        } else if (n == "SerializeToElement" && json_dom::ref(s, json_dom::element)) {
            op = Op::Element;
            out = json_dom::element;
        } else if (n == "SerializeToNode" && json_tree::ref(s, json_tree::node)) {
            op = Op::Node;
            out = json_tree::node;
        } else return false;
        if (!(generic ? s.take({30, 0}) : s.take({28}))) return false;
        args.push_back(generic ? json_tree::scalar(tag) : object);
    }
    if (!generic) {
        if (!s.take({18}) || !s.runtime("Type")) return false;
        args.push_back({Kind::RuntimeType});
    }
    if (!reference(s, "JsonSerializerOptions", row)) return false;
    const auto options = xml_settings_type(r.module, row);
    if (options.kind != Kind::XmlSettings) return false;
    args.push_back(options);
    return save(op, {}, out, args, tag);
}

}  // namespace novaclr::vm::typed::json_ser
#endif
