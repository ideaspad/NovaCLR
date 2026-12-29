#ifndef NOVACLR_VM_TYPED_JSON_STREAM_BIND_H
#define NOVACLR_VM_TYPED_JSON_STREAM_BIND_H

#include "vm/typed/json_node_bind.h"

namespace novaclr::vm::typed::json_scan {

inline constexpr Type reader{Kind::JsonReader}, options{Kind::JsonReadSettings}, state{Kind::JsonState};

inline Type identity(const Module& m, uint32_t row) {
    if (json_dom::named(m, row, "Utf8JsonReader")) return reader;
    if (json_dom::named(m, row, "JsonReaderOptions")) return options;
    if (json_dom::named(m, row, "JsonReaderState")) return state;
    return {};
}

inline bool value_type(Type type) {
    return type == reader || type == options || type == state;
}

inline bool ref(Shape& s, Type expected) {
    uint32_t token = 0;
    return s.take({17}) && s.type_ref(token) && identity(s.module(), token & 0xffffffu) == expected;
}

enum class Op : uint32_t {
    Create, State, DepthLimit, Comments, Multiple, Trailing, Options, Read,
    // IDs 8 and 9 stay unused. Skip() and TrySkip() require the linked
    // Utf8JsonReader methods. Preserve published IDs for subsequent services.
    Token = 10, Start, Depth, Consumed, Escaped, CurrentState, Final, Sequence, Span, Text, Comment,
    // GetBoolean() now requires the linked method. ID 21 stays unused.
    Equals = 22, Binary, Copy, Integer, TryInteger, Real, Decimal, TryDecimal, Guid, TryGuid, Date, TryBinary, Parse, TryParse
};

inline bool constructor(const Call& call) {
    return call.id == static_cast<uint32_t>(Op::Create) || call.id == static_cast<uint32_t>(Op::State);
}

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || request.int_comparer || request.forwarding_exception ||
        (request.parent & 7u) != 1) return false;
    const auto row = request.parent >> 3;
    const auto owner = identity(request.module, row);
    auto s = request.shape;
    const auto n = request.name;
    constexpr Type i{Kind::I32}, wide{Kind::I64}, bytes{Kind::ReadOnlyByteSpan};
    const auto bind_op = [&](Op op, Type out = {}, std::vector<Type> params = {}, uint32_t tag = 0) {
        if (!s.end()) return false;
        result = {{out, params, op != Op::Parse && op != Op::TryParse}, owner, request.token, Builtin::JsonReader,
                  static_cast<uint32_t>(op) | (tag << 8)};
        return true;
    };
    if (owner.kind == Kind::Void) {
        if (n == "TryParseValue" && json_dom::identity(request.module, row) == json_dom::doc)
            return s.take({0, 2, 2, 16}) && ref(s, reader) && s.take({16}) && json_dom::ref(s, json_dom::doc) &&
                bind_op(Op::TryParse, i, {{Kind::JsonReaderAddress}, {Kind::ReferenceAddress, static_cast<uint32_t>(Kind::JsonDoc)}});
        if (n == "ParseValue") {
            const auto target = json_dom::identity(request.module, row);
            return (target == json_dom::element || target == json_dom::doc) && s.take({0, 1}) &&
                json_dom::ref(s, target) && s.take({16}) && ref(s, reader) &&
                bind_op(Op::Parse, target, {{Kind::JsonReaderAddress}});
        }
        if (n == "Parse" && json_tree::identity(request.module, row) == json_tree::node) {
            return s.take({0, 2}) && json_tree::ref(s, json_tree::node) && s.take({16}) && ref(s, reader) &&
                json_tree::nullable(s) && bind_op(Op::Parse, json_tree::node,
                                                  {{Kind::JsonReaderAddress}, json_tree::optional});
        }
        return false;
    }
    if (owner == options) {
        const bool get = n.substr(0, 4) == "get_";
        if (!get && n.substr(0, 4) != "set_") return false;
        if (!(get ? s.take({32, 0}) : s.take({32, 1, 1}))) return false;
        const auto key = n.substr(4);
        const auto setting = [&](Op op) {
            return get ? bind_op(op, i) : bind_op(op, {}, {i});
        };
        if (key == "MaxDepth") return s.take({8}) && setting(Op::DepthLimit);
        if (key == "AllowMultipleValues") return s.take({2}) && setting(Op::Multiple);
        if (key == "AllowTrailingCommas") return s.take({2}) && setting(Op::Trailing);
        return key == "CommentHandling" && json_dom::enumeration(s, "JsonCommentHandling") && setting(Op::Comments);
    }
    if (owner == state) {
        if (n == ".ctor") return s.take({32, 1, 1}) && ref(s, options) && bind_op(Op::State, {}, {options});
        return n == "get_Options" && s.take({32, 0}) && ref(s, options) && bind_op(Op::Options, options);
    }
    if (n == ".ctor") {
        const bool initial = s.take({32, 2, 1});
        if (!initial && !s.take({32, 3, 1})) return false;
        if (json_dom::input_type(s) != bytes) return false;
        if (initial) return ref(s, options) && bind_op(Op::Create, {}, {bytes, options});
        return s.take({2}) && ref(s, state) && bind_op(Op::Create, {}, {bytes, i, state});
    }
    if (n == "get_TokenType") return s.take({32, 0}) && json_dom::enumeration(s, "JsonTokenType") && bind_op(Op::Token, i);
    if (n == "get_TokenStartIndex") return s.take({32, 0, 10}) && bind_op(Op::Start, wide);
    if (n == "get_BytesConsumed") return s.take({32, 0, 10}) && bind_op(Op::Consumed, wide);
    if (n == "get_CurrentDepth") return s.take({32, 0, 8}) && bind_op(Op::Depth, i);
    if (n == "get_CurrentState") return s.take({32, 0}) && ref(s, state) && bind_op(Op::CurrentState, state);
    if (n == "get_HasValueSequence") return s.take({32, 0, 2}) && bind_op(Op::Sequence, i);
    if (n == "get_IsFinalBlock") return s.take({32, 0, 2}) && bind_op(Op::Final, i);
    if (n == "get_ValueIsEscaped") return s.take({32, 0, 2}) && bind_op(Op::Escaped, i);
    if (n == "get_ValueSpan") return s.take({32, 0}) && json_dom::input_type(s) == bytes && bind_op(Op::Span, bytes);
    if (n == "Read") return s.take({32, 0, 2}) && bind_op(Op::Read, i);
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
    if (n == "ValueTextEquals" && s.take({32, 1, 2})) {
        const auto input = json_dom::input_type(s);
        // The byte overload enters the managed single-segment comparison graph.
        return input != bytes && input.kind != Kind::Void && bind_op(Op::Equals, i, {input});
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
    constexpr std::string_view names[]{"SByte", "Byte", "Int16", "UInt16"};
    const bool try_get = n.substr(0, 6) == "TryGet";
    if (!try_get && n.substr(0, 3) != "Get") return false;
    // The I4/U4 and I8/U8 overloads require the linked reader and parser.
    for (uint8_t tag = 4; tag <= 7; ++tag) {
        if (n.substr(try_get ? 6 : 3) != names[tag - 4]) continue;
        if (!try_get) return s.take({32, 0, tag}) && bind_op(Op::Integer, i, {}, tag);
        const Type out{Kind::ByRef, tag};
        return s.take({32, 1, 2, 16, tag}) && bind_op(Op::TryInteger, i, {out}, tag);
    }
    return false;
}

}  // namespace novaclr::vm::typed::json_scan
#endif
