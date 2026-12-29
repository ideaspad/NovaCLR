#ifndef NOVACLR_VM_TYPED_COMPOSITE_H
#define NOVACLR_VM_TYPED_COMPOSITE_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"
#include "vm/typed/strings.h"

#include <string>
#include <vector>

namespace novaclr::vm::typed {

enum class CompositeOp : uint32_t {
    Parse, FormatProperty, Minimum, Format, Append, Write, RawFormat, RawAppend,
    GetFormat, FormatScalar, TryFormatChars, TryFormatBytes, Custom,
    Capture, CapturedFormat, ArgumentCount, Argument, Arguments, Render, RenderStatic
};

bool bind_composite(const BindingRequest& request, Call& result);

// These slots are selected by a framework call, so their MethodDefs may
// have no direct IL call site. Check the original signature before projection.
enum class FormatSlot { None, Provider, Custom, Compare, Equal, Hash };

inline FormatSlot format_slot(const Module& module, uint32_t method) {
    const auto row = method & 0xffffffu;
    if (method >> 24 != 6 || !row || row > module.image.methods.size()) return FormatSlot::None;
    const auto& body = module.image.methods[row - 1];
    // Public non-abstract instance virtual with a managed IL body.
    if ((body.flags & 0x2457u) != 0x46u || !body.il_size || body.calling_convention != 0x20 ||
        (body.impl_flags & 0x27u)) return FormatSlot::None;
    const auto owner = module.owners.at(method);
    const auto base = module.classes.at(owner).base;
    const auto& tables = module.tables;
    Shape shape(module, tables.blob(tables.get(6, row, 4)));
    const auto name = body.name;
    if (body.flags & 0x100u) {
        if (name != "Format" || !shape.take({0x20, 3, 14, 14, 0x1c, 0x12}) ||
            !shape.runtime("IFormatProvider") || !shape.end()) return FormatSlot::None;
        for (uint32_t i = 1; i <= tables.count(9); ++i) {
            if (tables.get(9, i, 0) != (owner & 0xffffffu)) continue;
            const auto contract = tables.get(9, i, 1);
            if ((contract & 3u) == 1 && runtime_type(module, contract >> 2, "ICustomFormatter")) {
                return FormatSlot::Custom;
            }
        }
        return FormatSlot::None;
    }
    if (base >> 24 != 1) return FormatSlot::None;
    if (name == "ToString" && runtime_type(module, base & 0xffffffu, "FormattableString") &&
        shape.take({0x20, 1, 14, 0x12}) && shape.runtime("IFormatProvider") && shape.end()) {
        return FormatSlot::Provider;
    }
    if (!runtime_type(module, base & 0xffffffu, "StringComparer")) return FormatSlot::None;
    if (name == "Compare" && shape.end({0x20, 2, 8, 14, 14})) return FormatSlot::Compare;
    if (name == "Equals" && shape.end({0x20, 2, 2, 14, 14})) return FormatSlot::Equal;
    if (name == "GetHashCode" && shape.end({0x20, 1, 8, 14})) return FormatSlot::Hash;
    return FormatSlot::None;
}

inline bool format_override(const Module& module, uint32_t method) {
    const auto slot = format_slot(module, method);
    return slot == FormatSlot::Provider || slot == FormatSlot::Custom;
}

std::vector<uint32_t> format_overrides(const Module& module, uint32_t type);

// Immutable plans retain the original managed string identity. Literal text
// stores the unescaped characters, and a hole stores its format specifier.
struct CompositeItem {
    uint32_t index = UINT32_MAX;
    int32_t alignment = 0;
    std::u16string text;
};

struct CompositePattern {
    uint32_t source = 0;
    uint32_t minimum = 0;
    uint32_t literal_length = 0;
    std::vector<CompositeItem> items;
};

class Composites final {
public:
    uint32_t create(uint32_t source, const StringPool& pool);
    uint32_t store(CompositePattern pattern, const StringPool& pool);
    const CompositePattern& get(uint32_t handle) const;
    static CompositePattern parse(uint32_t source, const StringPool& pool);
    static std::u16string format(Number item, std::u16string_view format, const StringPool& pool);
private:
    std::vector<CompositePattern> patterns_;
    std::size_t remaining_ = 16 * 1024 * 1024;
};

}  // namespace novaclr::vm::typed
#endif
