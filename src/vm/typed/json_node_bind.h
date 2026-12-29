#ifndef NOVACLR_VM_TYPED_JSON_NODE_BIND_H
#define NOVACLR_VM_TYPED_JSON_NODE_BIND_H

#include "vm/typed/json_document_bind.h"
#include "vm/typed/xml_value.h"

namespace novaclr::vm::typed::json_tree {

inline constexpr Type node{Kind::JsonNode, 1}, object{Kind::JsonNode, 2}, array{Kind::JsonNode, 3},
    value{Kind::JsonNode, 4}, settings{Kind::JsonNodeSettings}, optional{Kind::NullableJsonSettings};

inline bool valid(Type t) {
    return t.kind == Kind::JsonNode && t.token >= 1 && t.token <= 4;
}

inline Type identity(const Module& m, uint32_t row) {
    const auto named = [&](std::string_view name) {
        return assembly_type_ref(m, row, name, "System.Text.Json.Nodes",
            "System.Text.Json, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0");
    };
    if (named("JsonNode")) return node;
    if (named("JsonObject")) return object;
    if (named("JsonArray")) return array;
    if (named("JsonValue")) return value;
    if (named("JsonNodeOptions")) return settings;
    return {};
}

inline bool ref(Shape& s, Type expected) {
    auto next = s;
    uint32_t token = 0;
    if (!next.take({static_cast<uint8_t>(expected == settings ? 17 : 18)}) || !next.type_ref(token) ||
        identity(s.module(), token & 0xffffffu) != expected) return false;
    s.commit(next);
    return true;
}

inline bool nullable(Shape& s) {
    return s.take({21, 17}) && s.runtime("Nullable`1") && s.take({1}) && ref(s, settings);
}

enum class Op : uint32_t {
    Construct, Settings, Wrap, Has, Unwrap, Options, Parse, FromElement, Create, Read, TryRead,
    AsArray, AsObject, AsValue, Root, Parent, Index, Key, KindOf, Path, Clone, Equal, Serialize, Display,
    GetIndex, SetIndex, GetKey, SetKey, Count, Clear, Insert, RemoveAt, RemoveRange, Remove, Add, TryAdd,
    TryGet, Contains, IndexOf, SetName, AppendValue, Replace
};

inline Type scalar(uint8_t tag) {
    if (tag >= 2 && tag <= 9) return {Kind::I32};
    switch (tag) {
    case 10: case 11: return {Kind::I64};
    case 12: return {Kind::F32};
    case 13: return {Kind::F64};
    case 14: return {Kind::String};
    case 15: return {Kind::Decimal};
    case 16: return {Kind::GuidValue};
    case 17: return {Kind::DateTime};
    case 18: return {Kind::DateTimeOffset};
    default: return {};
    }
}

inline bool nullable_boolean(Shape& s) {
    auto next = s;
    if (!next.take({21, 17}) || !next.runtime("Nullable`1") || !next.take({1, 2})) return false;
    s.commit(next);
    return true;
}

inline bool nullable_integer(Shape& s) {
    auto next = s;
    if (!next.take({21, 17}) || !next.runtime("Nullable`1") || !next.take({1, 8})) return false;
    s.commit(next);
    return true;
}

inline uint8_t scalar_type(Shape& s) {
    for (uint8_t tag = 2; tag <= 14; ++tag) if (s.take({tag})) return tag;
    if (!s.take({17})) return 0;
    if (s.runtime("Decimal")) return 15;
    if (s.runtime("Guid")) return 16;
    if (s.runtime("DateTime")) return 17;
    if (s.runtime("DateTimeOffset")) return 18;
    return 0;
}

// Keep node references by identity. Only these two MethodSpecs accept a
// JsonNode-derived class in place of an ordinary scalar argument.
inline bool bind_reference(const Module& module, uint32_t method, uint32_t argument, Call& result) {
    const auto row = method & 0xffffffu;
    const auto& tables = module.tables;
    if (method >> 24 != 10 || !row || row > tables.count(10) || argument >> 24 != 1) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7u) != 1) return false;
    const auto owner = identity(module, parent >> 3);
    const auto arg = identity(module, argument & 0xffffffu);
    if (!valid(arg)) return false;
    const auto name = tables.string(tables.get(10, row, 1));
    if (!((owner == array && name == "Add") || (owner == node && name == "ReplaceWith"))) return false;
    if (!Shape(module, tables.blob(tables.get(10, row, 2))).end({48, 1, 1, 1, 30, 0})) return false;
    result = {{{}, {arg}, true}, owner, method, Builtin::JsonNode,
              static_cast<uint32_t>(owner == array ? Op::Add : Op::Replace)};
    return true;
}

inline bool bind(const BindingRequest& r, Call& result) {
    if (r.int_comparer || r.forwarding_exception || r.method_arity > 1) return false;
    const auto n = r.name;
    auto s = r.shape;
    Type owner{};
    constexpr Type i{Kind::I32}, str{Kind::String}, out{Kind::ByRef};
    const auto save = [&](Op op, Type ret = {}, std::vector<Type> args = {}, uint8_t tag = 0, bool instance = true) {
        if (!s.end()) return false;
        result = {{ret, args, instance}, instance ? owner : Type{}, r.token, Builtin::JsonNode,
                  static_cast<uint32_t>(op) | (uint32_t{tag} << 8)};
        return true;
    };
    if ((r.parent & 7u) == 4 && !r.instantiated) {
        const auto row = r.parent >> 3;
        const auto& t = r.module.tables;
        if (!row || row > t.count(27)) return false;
        Shape parent(r.module, t.blob(t.get(27, row, 0)));
        if (!nullable(parent) || !parent.end()) return false;
        owner = optional;
        if (n == ".ctor") return s.take({32, 1, 1, 19, 0}) && save(Op::Wrap, {}, {settings});
        if (n == "get_HasValue") return s.take({32, 0, 2}) && save(Op::Has, i);
        return n == "get_Value" && s.take({32, 0, 19, 0}) && save(Op::Unwrap, settings);
    }
    if ((r.parent & 7u) != 1) return false;
    owner = identity(r.module, r.parent >> 3);
    if (owner.kind == Kind::Void) return false;
    if (r.instantiated) {
        const auto tag = r.method_argument_tag;
        if (tag < 2 || tag > 14) return false;
        if (owner == value && n == "Create")
            return s.take({16, 1, 2}) && ref(s, value) && s.take({30, 0}) && nullable(s) &&
                   save(Op::Create, value, {scalar(tag), optional}, tag, false);
        if (owner == node && n == "GetValue")
            return s.take({48, 1, 0, 30, 0}) && save(Op::Read, scalar(tag), {}, tag);
        if (owner == array && n == "Add")
            return s.take({48, 1, 1, 1, 30, 0}) && save(Op::AppendValue, {}, {scalar(tag)}, tag);
        if (owner == node && n == "ReplaceWith")
            return s.take({48, 1, 1, 1, 30, 0}) && save(Op::Replace, {}, {scalar(tag)}, tag);
        return owner == value && n == "TryGetValue" && tag == 8 && s.take({48, 1, 1, 2, 16, 30, 0}) &&
               save(Op::TryRead, i, {out}, tag);
    }
    if (owner == settings) {
        if (n == "get_PropertyNameCaseInsensitive") return s.take({32, 0, 2}) && save(Op::Settings, i);
        return n == "set_PropertyNameCaseInsensitive" && s.take({32, 1, 1, 2}) && save(Op::Settings, {}, {i});
    }
    if (owner == node) {
        if (n == "Parse") {
            if (!s.take({0, 3}) || !ref(s, node)) return false;
            Type input;
            if (s.take({18})) {
                if (!s.runtime("Stream", "System.IO")) return false;
                input = io_record::stream_type;
            } else {
                input = json_dom::input_type(s);
                if (input != str && input != Type{Kind::ReadOnlyByteSpan}) return false;
            }
            return nullable(s) && json_dom::ref(s, json_dom::options) &&
                   save(Op::Parse, node, {input, optional, json_dom::options}, 0, false);
        }
        if (n == "get_Options") return s.take({32, 0}) && nullable(s) && save(Op::Options, optional);
        if (n == "AsArray") return s.take({32, 0}) && ref(s, array) && save(Op::AsArray, array);
        if (n == "AsObject") return s.take({32, 0}) && ref(s, object) && save(Op::AsObject, object);
        if (n == "AsValue") return s.take({32, 0}) && ref(s, value) && save(Op::AsValue, value);
        if (n == "get_Root") return s.take({32, 0}) && ref(s, node) && save(Op::Root, node);
        if (n == "get_Parent") return s.take({32, 0}) && ref(s, node) && save(Op::Parent, node);
        if (n == "GetPath") return s.take({32, 0, 14}) && save(Op::Path, str);
        if (n == "GetPropertyName") return s.take({32, 0, 14}) && save(Op::Key, str);
        if (n == "GetElementIndex") return s.take({32, 0, 8}) && save(Op::Index, i);
        if (n == "GetValueKind") return s.take({32, 0}) && json_dom::enumeration(s, "JsonValueKind") && save(Op::KindOf, i);
        if (n == "DeepClone") return s.take({32, 0}) && ref(s, node) && save(Op::Clone, node);
        if (n == "DeepEquals") return s.take({0, 2, 2}) && ref(s, node) && ref(s, node) &&
                                      save(Op::Equal, i, {node, node}, 0, false);
        if (n == "ToString") return s.take({32, 0, 14}) && save(Op::Display, str);
        if (n == "ToJsonString") {
            uint32_t token = 0;
            return s.take({32, 1, 14, 18}) && s.type_ref(token) &&
                   json_dom::named(r.module, token & 0xffffffu, "JsonSerializerOptions") &&
                   save(Op::Serialize, str, {xml_settings_type(r.module, token & 0xffffffu)});
        }
        if (n == "get_Item" && s.take({32, 1}) && ref(s, node)) {
            if (s.take({8})) return save(Op::GetIndex, node, {i});
            return s.take({14}) && save(Op::GetKey, node, {str});
        }
        if (n == "set_Item" && s.take({32, 2, 1})) {
            if (s.take({8})) return ref(s, node) && save(Op::SetIndex, {}, {i, node});
            return s.take({14}) && ref(s, node) && save(Op::SetKey, {}, {str, node});
        }
        if (n == "op_Implicit" && s.take({0, 1}) && ref(s, node)) {
            if (nullable_boolean(s)) return save(Op::Create, node, {{Kind::NullableBool}}, 2, false);
            if (nullable_integer(s)) return save(Op::Create, node, {{Kind::NullableInt}}, 8, false);
            const auto tag = scalar_type(s);
            return tag && save(Op::Create, node, {scalar(tag)}, tag, false);
        }
        if (n == "op_Explicit" && s.take({0, 1})) {
            if (nullable_boolean(s)) return ref(s, node) && save(Op::Read, {Kind::NullableBool}, {node}, 2, false);
            if (nullable_integer(s)) return ref(s, node) && save(Op::Read, {Kind::NullableInt}, {node}, 8, false);
            const auto tag = scalar_type(s);
            return tag && ref(s, node) && save(Op::Read, scalar(tag), {node}, tag, false);
        }
        return false;
    }
    if (n == "Create" && s.take({0, 2}) && ref(s, owner)) {
        auto probe = s;
        if (json_dom::ref(probe, json_dom::element)) {
            s.commit(probe);
            return nullable(s) && save(Op::FromElement, owner, {json_dom::element, optional}, 0, false);
        }
        if (owner != value) return false;
        if (nullable_boolean(s)) return nullable(s) && save(Op::Create, value, {{Kind::NullableBool}, optional}, 2, false);
        if (nullable_integer(s)) return nullable(s) && save(Op::Create, value, {{Kind::NullableInt}, optional}, 8, false);
        const auto tag = scalar_type(s);
        return tag && nullable(s) && save(Op::Create, value, {scalar(tag), optional}, tag, false);
    }
    if (owner == value) return false;
    if (n == ".ctor") return s.take({32, 1, 1}) && nullable(s) && save(Op::Construct, {}, {optional});
    if (n == "get_Count") return s.take({32, 0, 8}) && save(Op::Count, i);
    if (n == "Clear") return s.take({32, 0, 1}) && save(Op::Clear);
    if (n == "RemoveAt") return s.take({32, 1, 1, 8}) && save(Op::RemoveAt, {}, {i});
    if (owner == array) {
        if (n == "IndexOf") return s.take({32, 1, 8}) && ref(s, node) && save(Op::IndexOf, i, {node});
        if (n == "Add") return s.take({32, 1, 1}) && ref(s, node) && save(Op::Add, {}, {node});
        if (n == "Contains") return s.take({32, 1, 2}) && ref(s, node) && save(Op::Contains, i, {node});
        if (n == "Remove") return s.take({32, 1, 2}) && ref(s, node) && save(Op::Remove, i, {node});
        if (n == "Insert") return s.take({32, 2, 1, 8}) && ref(s, node) && save(Op::Insert, {}, {i, node});
        return n == "RemoveRange" && s.take({32, 2, 1, 8, 8}) && save(Op::RemoveRange, {}, {i, i});
    }
    if (n == "Add") return s.take({32, 2, 1, 14}) && ref(s, node) && save(Op::Add, {}, {str, node});
    if (n == "ContainsKey") return s.take({32, 1, 2, 14}) && save(Op::Contains, i, {str});
    if (n == "Remove") return s.take({32, 1, 2, 14}) && save(Op::Remove, i, {str});
    if (n == "IndexOf") return s.take({32, 1, 8, 14}) && save(Op::IndexOf, i, {str});
    if (n == "Insert") return s.take({32, 3, 1, 8, 14}) && ref(s, node) && save(Op::Insert, {}, {i, str, node});
    if (n == "SetAt") {
        if (s.take({32, 2, 1, 8})) return ref(s, node) && save(Op::SetIndex, {}, {i, node});
        return s.take({32, 3, 1, 8, 14}) && ref(s, node) && save(Op::SetName, {}, {i, str, node});
    }
    if (n == "TryAdd" || n == "TryGetPropertyValue") {
        const bool index = s.take({32, 3, 2, 14});
        if (!index && !s.take({32, 2, 2, 14})) return false;
        const bool read = n == "TryGetPropertyValue";
        if ((read && !s.take({16})) || !ref(s, node)) return false;
        const Type slot{Kind::ReferenceAddress, static_cast<uint32_t>(Kind::JsonNode)};
        std::vector<Type> args{str, read ? slot : node};
        if (index) {
            if (!s.take({16, 8})) return false;
            args.push_back(out);
        }
        return save(read ? Op::TryGet : Op::TryAdd, i, args);
    }
    return false;
}

}  // namespace novaclr::vm::typed::json_tree
#endif
