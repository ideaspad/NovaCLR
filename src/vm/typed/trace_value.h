#ifndef NOVACLR_VM_TYPED_TRACE_VALUE_H
#define NOVACLR_VM_TYPED_TRACE_VALUE_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::trace_value {

inline constexpr Type trace{Kind::TraceValue, 1};
inline constexpr Type span{Kind::TraceValue, 2};
inline constexpr Type context{Kind::TraceValue, 3};
inline constexpr Type link{Kind::TraceValue, 4};
inline constexpr Type symbol{Kind::TraceValue, 5};
inline constexpr Type options{Kind::TraceValue, 6};
inline constexpr auto tracing =
    "System.Diagnostics.Tracing, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr auto stack_trace =
    "System.Diagnostics.StackTrace, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr auto assembly =
    "System.Diagnostics.DiagnosticSource, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";

enum class Op : uint32_t {
    Create, ReadBytes, ReadText, ReadUtf8, Copy, Text, Equal, Different,
    TraceId, SpanId, Flags, State, Remote, Parse, TryParse, LinkContext, Token,
    GetOption, SetOption, EqualObject
};

inline Type owner(const Module& module, uint32_t row) {
    if (assembly_type_ref(module, row, "ActivityTraceId", "System.Diagnostics", assembly)) return trace;
    if (assembly_type_ref(module, row, "ActivitySpanId", "System.Diagnostics", assembly)) return span;
    if (assembly_type_ref(module, row, "ActivityContext", "System.Diagnostics", assembly)) return context;
    if (assembly_type_ref(module, row, "ActivityLink", "System.Diagnostics", assembly)) return link;
    if (assembly_type_ref(module, row, "SymbolToken", "System.Diagnostics.SymbolStore", stack_trace)) return symbol;
    if (assembly_type_ref(module, row, "EventSourceOptions", "System.Diagnostics.Tracing", tracing)) return options;
    return {};
}

struct EventOptions {
    uint64_t values[5]{};
};

inline constexpr std::string_view properties[]{"Level", "Opcode", "Tags", "ActivityOptions", "Keywords"};
inline constexpr std::string_view enum_types[]{
    "EventLevel", "EventOpcode", "EventTags", "EventActivityOptions", "EventKeywords"
};

inline bool option(uint32_t token, std::string_view name, Shape shape, Call& result) {
    const auto prefix = name.substr(0, 4);
    const bool get = prefix == "get_";
    if (!get && prefix != "set_") return false;
    if (get ? !shape.take({0x20, 0, 0x11}) : !shape.take({0x20, 1, 1, 0x11})) return false;
    uint32_t ref;
    if (!shape.type_ref(ref) || !shape.end()) return false;
    for (uint32_t i = 0; i < 5; ++i) {
        if (name.substr(4) != properties[i] ||
            !assembly_type_ref(shape.module(), ref & 0xffffffu, enum_types[i], "System.Diagnostics.Tracing", tracing))
            continue;
        const Type value{i == 4 ? Kind::I64 : Kind::I32};
        const auto op = get ? Op::GetOption : Op::SetOption;
        const auto id = static_cast<uint32_t>(op) | (i << 8);
        if (get) result = {{value, {}, true}, options, token, Builtin::TraceValue, id};
        else result = {{{}, {value}, true}, options, token, Builtin::TraceValue, id};
        return true;
    }
    return false;
}

inline bool member(Type type, uint32_t token, std::string_view name, Shape shape, bool constrained, Call& result) {
    if (type.kind != Kind::TraceValue) return false;
    constexpr Type text{Kind::String}, integer{Kind::I32};
    const auto bind = [&](Op op, bool instance, Type ret, std::initializer_list<Type> args) {
        result = {{ret, args, instance}, type, token, Builtin::TraceValue, static_cast<uint32_t>(op)};
        return true;
    };
    const auto match = [&](Type expected) {
        uint32_t ref;
        return shape.take({0x11}) && shape.type_ref(ref) && owner(shape.module(), ref & 0xffffffu) == expected;
    };
    const auto flags = [&] {
        uint32_t ref;
        return shape.take({0x11}) && shape.type_ref(ref) &&
            assembly_type_ref(shape.module(), ref & 0xffffffu, "ActivityTraceFlags", "System.Diagnostics", assembly);
    };
    if (type == options) return !constrained && option(token, name, shape, result);
    if ((type == span || type == trace) && name == "ToString" && shape.end({0x20, 0, 14}))
        return bind(Op::Text, true, text, {});
    if (type == symbol && name == "GetHashCode" && shape.end({0x20, 0, 8}))
        return bind(Op::Token, true, integer, {});
    if (name == "Equals" && shape.end({0x20, 1, 2, 0x1c}))
        return bind(Op::EqualObject, true, integer, {{Kind::Object}});
    if (constrained) return false;
    if (name == "Equals" && shape.take({0x20, 1, 2}) && match(type) && shape.end())
        return bind(Op::Equal, true, integer, {type});
    if ((name == "op_Equality" || name == "op_Inequality") && shape.take({0, 2, 2}) &&
        match(type) && match(type) && shape.end())
        return bind(name == "op_Equality" ? Op::Equal : Op::Different, false, integer, {type, type});
    if (type == symbol) {
        if (name == ".ctor" && shape.end({0x20, 1, 1, 8})) return bind(Op::Create, true, {}, {integer});
        return name == "GetToken" && shape.end({0x20, 0, 8}) && bind(Op::Token, true, integer, {});
    }
    if (type == link) {
        if (name == "get_Context" && shape.take({0x20, 0}) && match(context) && shape.end())
            return bind(Op::LinkContext, true, context, {});
        uint32_t tags;
        // A null collection has no mutable tag state. Non-null tags require
        // the collection projection and must not be discarded.
        return name == ".ctor" && shape.take({0x20, 2, 1}) && match(context) &&
            shape.take({0x12}) && shape.type_ref(tags) && shape.end() &&
            assembly_type_ref(shape.module(), tags & 0xffffffu, "ActivityTagsCollection",
                              "System.Diagnostics", assembly) &&
            bind(Op::Create, true, {}, {context, {Kind::Null}});
    }
    if (type != context) {
        if (name == "ToHexString" && shape.end({0x20, 0, 14})) return bind(Op::Text, true, text, {});
        if (name == "CopyTo" && shape.take({0x20, 1, 1, 0x15, 0x11}) &&
            shape.runtime("Span`1") && shape.end({1, 5}))
            return bind(Op::Copy, true, {}, {{Kind::ByteSpan}});
        if (!shape.take({0, 1}) || !match(type) || !shape.take({0x15, 0x11}) ||
            !shape.runtime("ReadOnlySpan`1")) return false;
        if (name == "CreateFromString" && shape.end({1, 3}))
            return bind(Op::ReadText, false, type, {{Kind::ReadOnlyCharSpan}});
        if ((name == "CreateFromBytes" || name == "CreateFromUtf8String") && shape.end({1, 5}))
            return bind(name == "CreateFromBytes" ? Op::ReadBytes : Op::ReadUtf8,
                        false, type, {{Kind::ReadOnlyByteSpan}});
        return false;
    }
    if (name == ".ctor" && shape.take({0x20, 5, 1}) && match(trace) && match(span) &&
        flags() && shape.end({14, 2})) return bind(Op::Create, true, {}, {trace, span, integer, text, integer});
    if (name == "Parse" && shape.take({0, 2}) && match(context) && shape.end({14, 14}))
        return bind(Op::Parse, false, context, {text, text});
    if (name == "TryParse") {
        const bool remote = shape.take({0, 4, 2, 14, 14, 2, 0x10});
        constexpr Type output{Kind::TraceAddress, context.token};
        if ((!remote && !shape.take({0, 3, 2, 14, 14, 0x10})) || !match(context) || !shape.end()) return false;
        return remote ? bind(Op::TryParse, false, integer, {text, text, integer, output}) :
                        bind(Op::TryParse, false, integer, {text, text, output});
    }
    if (!shape.take({0x20, 0})) return false;
    if (name == "get_TraceId" && match(trace) && shape.end()) return bind(Op::TraceId, true, trace, {});
    if (name == "get_SpanId" && match(span) && shape.end()) return bind(Op::SpanId, true, span, {});
    if (name == "get_TraceFlags" && flags() && shape.end()) return bind(Op::Flags, true, integer, {});
    if (name == "get_TraceState" && shape.end({14})) return bind(Op::State, true, text, {});
    if (name == "get_IsRemote" && shape.end({2})) return bind(Op::Remote, true, integer, {});
    return false;
}

inline bool bind(const BindingRequest& request, Call& result) {
    return !request.instantiated && (request.parent & 7u) == 1 &&
        member(owner(request.module, request.parent >> 3), request.token, request.name, request.shape, false, result);
}

inline bool constrained(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& t = module.tables;
    const auto row = token & 0xffffff;
    if (token >> 24 != 10 || !row || row > t.count(10) || constraint >> 24 != 1) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    return member(owner(module, constraint & 0xffffff), token, t.string(t.get(10, row, 1)),
                  Shape(module, t.blob(t.get(10, row, 2))), true, result);
}

inline bool constructor(const Call& call) { return call.id == static_cast<uint32_t>(Op::Create); }

// ID slots store the exact lower-case hexadecimal text. Zero is the default
// struct, distinct from a non-default ID created from all-zero binary data.
struct Context {
    uint32_t trace_id = 0;
    uint32_t span_id = 0;
    uint32_t flags = 0;
    uint32_t state = 0;
    bool remote = false;
};

inline int digit(char16_t c) {
    if (c >= u'0' && c <= u'9') return c - u'0';
    if (c >= u'a' && c <= u'f') return c - u'a' + 10;
    return -1;
}

inline bool valid_id(std::u16string_view hex) {
    bool nonzero = false;
    for (const auto ch : hex) {
        if (digit(ch) < 0) return false;
        if (ch != u'0') nonzero = true;
    }
    return nonzero;
}

}  // namespace novaclr::vm::typed::trace_value
#endif
