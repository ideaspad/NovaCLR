#ifndef NOVACLR_VM_TYPED_INTEROP_RECORD_H
#define NOVACLR_VM_TYPED_INTEROP_RECORD_H

#include "vm/typed/bind_extension.h"

#include <iterator>

namespace novaclr::vm::typed::interop_record {

inline constexpr auto interop_ns = "System.Runtime.InteropServices";
inline constexpr auto com_ns = "System.Runtime.InteropServices.ComTypes";
inline constexpr auto java_ns = "System.Runtime.InteropServices.Java";
inline constexpr auto identity = "System.Runtime.InteropServices, Version=10.0.0.0, Culture=neutral, "
                                 "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

struct Layout {
    std::string_view name, ns, parent;
    uint8_t width, element;
};

#include "vm/typed/interop_fields.inc"

// Nested records are flattened into a snapshot. A new managed edge in a
// nested shape would need an explicit traversal when copying and boxing it.
inline constexpr bool valid_layouts() {
    for (const auto& f : fields) {
        if (f.offset + layouts[f.value].width > layouts[f.owner].width) return false;
        if (layouts[f.owner].width > layouts[TYPEATTR].width) return false;
        if (f.value >= BINDPTR) {
            for (const auto& member : fields)
                if (member.owner == f.value && (member.value == Object || member.value == IAdviseSink)) return false;
        }
    }
    return true;
}
static_assert(valid_layouts());

inline constexpr bool valid(uint32_t tag) {
    return tag >= BINDPTR && tag < std::size(layouts);
}

inline bool matches(const Module& module, uint32_t row, const Layout& layout) {
    if (layout.parent.empty()) return assembly_type_ref(module, row, layout.name, layout.ns, identity);
    const auto& t = module.tables;
    if (!row || row > t.count(1)) return false;
    const auto scope = t.get(1, row, 0);
    return (scope & 3) == 3 && t.string(t.get(1, row, 1)) == layout.name && t.string(t.get(1, row, 2)).empty() &&
           assembly_type_ref(module, scope >> 2, layout.parent, layout.ns, identity);
}

inline Type type(const Module& module, uint32_t row) {
    if (!row || row > module.tables.count(1)) return {};
    const auto name = module.tables.string(module.tables.get(1, row, 1));
    for (uint32_t i = BINDPTR; i < std::size(layouts); ++i) {
        if (layouts[i].name == name && matches(module, row, layouts[i])) return {Kind::InteropValue, i};
    }
    return {};
}

inline Type stack_type(Tag tag) {
    if (valid(tag)) return {Kind::InteropValue, tag};
    switch (tag) {
    case Int64: return {Kind::I64};
    case IntPtr: case UIntPtr: return {sizeof(void*) == 4 ? Kind::I32 : Kind::I64};
    case String: return {Kind::String};
    case Guid: return {Kind::GuidValue};
    case Object: case IAdviseSink: return {Kind::Object};
    default: return {Kind::I32};
    }
}

inline bool signature(Shape& shape, Tag tag) {
    const auto& layout = layouts[tag];
    if (!shape.take({6})) return false;
    if (layout.element) return shape.end({layout.element});
    if (tag == Guid) return shape.take({0x11}) && shape.runtime("Guid") && shape.end();
    uint32_t token;
    const bool prefix = tag == IAdviseSink ? shape.take({0x12}) : shape.take({0x11});
    return prefix && shape.type_ref(token) && shape.end() && matches(shape.module(), token & 0xffffff, layout);
}

inline bool bind(const Module& module, uint32_t token, Call& call) {
    const auto& t = module.tables;
    const auto row = token & 0xffffff;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 1) return false;
    const auto owner = type(module, parent >> 3);
    if (owner.kind == Kind::Void) return false;
    const auto name = t.string(t.get(10, row, 1));
    for (uint32_t i = 0; i < std::size(fields); ++i) {
        const auto& field = fields[i];
        if (field.owner != owner.token || field.name != name) continue;
        Shape shape(module, t.blob(t.get(10, row, 2)));
        if (!signature(shape, field.value)) return false;
        call = {{stack_type(field.value), {}, true}, owner, token, Builtin::InteropField, i};
        return true;
    }
    return false;
}

}  // namespace novaclr::vm::typed::interop_record
#endif
