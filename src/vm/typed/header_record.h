#ifndef NOVACLR_VM_TYPED_HEADER_RECORD_H
#define NOVACLR_VM_TYPED_HEADER_RECORD_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::header_record {

enum Owner : uint32_t { Base = 380, Names, Web, Keys };
inline constexpr auto specialized =
    "System.Collections.Specialized, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr auto web_headers =
    "System.Net.WebHeaderCollection, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr auto specialized_ns = "System.Collections.Specialized";

inline bool valid(uint32_t owner) { return owner >= Base && owner <= Keys; }

inline bool assignable(Type target, Type source) {
    if (source.kind == Kind::Null || target == source) return true;
    if (source.kind != Kind::IoRecord) return false;
    return (target.token == Base && (source.token == Names || source.token == Web)) ||
           (target.token == Names && source.token == Web);
}

inline uint32_t identity(const Module& module, uint32_t row) {
    if (assembly_type_ref(module, row, "WebHeaderCollection", "System.Net", web_headers)) return Web;
    if (assembly_type_ref(module, row, "NameValueCollection", specialized_ns, specialized)) return Names;
    if (assembly_type_ref(module, row, "NameObjectCollectionBase", specialized_ns, specialized)) return Base;
    const auto& t = module.tables;
    if (!row || row > t.count(1) || t.string(t.get(1, row, 1)) != "KeysCollection" ||
        !t.string(t.get(1, row, 2)).empty()) return 0;
    const auto enclosing = t.get(1, row, 0);
    if ((enclosing & 3u) == 3 && assembly_type_ref(module, enclosing >> 2,
        "NameObjectCollectionBase", specialized_ns, specialized)) return Keys;
    return 0;
}

enum class Op : uint32_t {
    New = 0, Count = 0x3200, View, Key, All, Has, Add, Set, Remove, Clear, Merge,
    Get, At, Values, ValuesAt, Line, Render, Bytes, RequestGet, RequestSet,
    RequestAdd, RequestRemove, ResponseGet, ResponseSet, ResponseAdd, ResponseRemove,
    Copy, Enumerate
};

inline bool bind(const BindingRequest& request, Call& result, uint32_t owner) {
    constexpr Type integer{Kind::I32}, text{Kind::String}, texts{Kind::StringArray};
    constexpr Type names{Kind::IoRecord, Names}, keys{Kind::IoRecord, Keys};
    const auto name = request.name;
    const auto& module = request.module;
    auto shape = request.shape;
    const auto emit = [&](Op op, Type output, std::initializer_list<Type> inputs) {
        result = {{output, inputs, true}, {Kind::IoRecord, owner}, request.token,
                  Builtin::IoRecord, static_cast<uint32_t>(op)};
        return true;
    };
    uint32_t ref = 0;
    if (name == "GetEnumerator" && owner != Names && shape.take({0x20, 0, 0x12}) &&
        shape.runtime("IEnumerator", "System.Collections") && shape.end())
        return emit(Op::Enumerate, {Kind::ArrayEnumerator}, {});
    if (name == "get_Count" && owner != Names && shape.end({0x20, 0, 8}))
        return emit(Op::Count, integer, {});
    if (owner == Keys)
        return (name == "Get" || name == "get_Item") && shape.end({0x20, 1, 14, 8}) &&
               emit(Op::Key, text, {integer});
    if (name == "get_Keys" && (owner == Base || owner == Web))
        return shape.take({0x20, 0, 0x12}) && shape.type_ref(ref) && shape.end() &&
               identity(module, ref & 0xffffffu) == Keys && emit(Op::View, keys, {});
    if (owner == Base) return false;

    if (name == ".ctor" && shape.end({0x20, 0, 1})) return emit(Op::New, {}, {});
    if (owner == Names) {
        // Match the complete System.Array declaration and narrow the
        // destination to the checked string[] carrier.
        if (name == "CopyTo" && shape.take({0x20, 2, 1, 0x12}) && shape.runtime("Array") && shape.end({8}))
            return emit(Op::Copy, {}, {texts, integer});
        if (name == ".ctor" && shape.end({0x20, 1, 1, 8})) return emit(Op::New, {}, {integer});
        if (name == ".ctor" || name == "Add") {
            const bool capacity = name == ".ctor" && shape.take({0x20, 2, 1, 8, 0x12});
            if (capacity || shape.take({0x20, 1, 1, 0x12})) {
                if (!shape.type_ref(ref) || !shape.end() || identity(module, ref & 0xffffffu) != Names)
                    return false;
                if (capacity) return emit(Op::New, {}, {integer, names});
                return emit(name == "Add" ? Op::Merge : Op::New, {}, {names});
            }
        }
        if (name == "HasKeys" && shape.end({0x20, 0, 2})) return emit(Op::Has, integer, {});
        if (name == "set_Item" && shape.end({0x20, 2, 1, 14, 14}))
            return emit(Op::Set, {}, {text, text});
    }
    if (name == "get_AllKeys" && shape.end({0x20, 0, 0x1d, 14})) return emit(Op::All, texts, {});
    if (name == "Clear" && shape.end({0x20, 0, 1})) return emit(Op::Clear, {}, {});
    if (name == "Remove" && shape.end({0x20, 1, 1, 14})) return emit(Op::Remove, {}, {text});
    if ((name == "Add" || name == "Set") && shape.end({0x20, 2, 1, 14, 14}))
        return emit(name == "Add" ? Op::Add : Op::Set, {}, {text, text});
    if (name == "GetKey" && shape.end({0x20, 1, 14, 8})) return emit(Op::Key, text, {integer});
    if (name == "Get" || (name == "get_Item" && owner == Names)) {
        if (shape.end({0x20, 1, 14, 8})) return emit(Op::At, text, {integer});
        if (shape.end({0x20, 1, 14, 14})) return emit(Op::Get, text, {text});
    }
    if (name == "GetValues") {
        if (shape.end({0x20, 1, 0x1d, 14, 8})) return emit(Op::ValuesAt, texts, {integer});
        if (shape.end({0x20, 1, 0x1d, 14, 14})) return emit(Op::Values, texts, {text});
    }
    if (owner != Web) return false;
    if (name == "Add" && shape.end({0x20, 1, 1, 14})) return emit(Op::Line, {}, {text});
    if (name == "ToByteArray" && shape.end({0x20, 0, 0x1d, 5}))
        return emit(Op::Bytes, {Kind::ByteArray}, {});
    if (name == "ToString" && shape.end({0x20, 0, 14})) return emit(Op::Render, text, {});

    // Request and response enums have overlapping values but distinct meanings.
    const bool get = name == "get_Item", remove = name == "Remove";
    if (!get && !remove && name != "Add" && name != "Set" && name != "set_Item") return false;
    if (!shape.take({0x20, static_cast<uint8_t>(get || remove ? 1 : 2),
                     static_cast<uint8_t>(get ? 14 : 1), 0x11}) ||
        !shape.type_ref(ref) || !(get || remove ? shape.end() : shape.end({14}))) return false;
    const bool req = assembly_type_ref(module, ref & 0xffffffu, "HttpRequestHeader", "System.Net", web_headers);
    if (!req && !assembly_type_ref(module, ref & 0xffffffu, "HttpResponseHeader", "System.Net", web_headers))
        return false;
    if (get) return emit(req ? Op::RequestGet : Op::ResponseGet, text, {integer});
    if (remove) return emit(req ? Op::RequestRemove : Op::ResponseRemove, {}, {integer});
    if (name == "Add") return emit(req ? Op::RequestAdd : Op::ResponseAdd, {}, {integer, text});
    return emit(req ? Op::RequestSet : Op::ResponseSet, {}, {integer, text});
}

} // namespace novaclr::vm::typed::header_record
#endif
