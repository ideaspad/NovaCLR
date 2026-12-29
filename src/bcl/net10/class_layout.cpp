#include "bcl/net10/corelib.h"

#include "metadata/image.h"
#include "metadata/pe.h"
#include "metadata/tables.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <utility>

namespace novaclr::bcl::net10 {
namespace {

constexpr size_t type_ref = 1, type_def = 2, field = 4, method = 6, assembly_ref = 35;

uint32_t list_end(const metadata::Tables& tables, uint32_t rid, size_t column, size_t target) {
    return rid == tables.count(type_def) ? tables.count(target) + 1 :
                                          tables.get(type_def, rid + 1, column);
}

bool contains(const metadata::Tables& tables, size_t table, size_t column, uint32_t value) {
    for (uint32_t row = 1; row <= tables.count(table); ++row) {
        if (tables.get(table, row, column) == value) {
            return true;
        }
    }
    return false;
}

// Tables limits Field rows to 24 bits. Even one eight-byte slot per row fits.
uint32_t align_up(uint32_t bytes, uint32_t alignment) noexcept {
    return (bytes + alignment - 1) & ~(alignment - 1);
}

}  // namespace

bool is_object_ref(const metadata::Tables& tables, uint32_t type_ref_rid,
                   const std::vector<uint8_t>& bytes) {
    return is_runtime_ref(tables, type_ref_rid, bytes, "System", "Object");
}

bool is_runtime_ref(const metadata::Tables& tables, uint32_t type_ref_rid,
                    const std::vector<uint8_t>& bytes, std::string_view type_ns,
                    std::string_view name) {
    if (!type_ref_rid || type_ref_rid > tables.count(type_ref) ||
        tables.string(tables.get(type_ref, type_ref_rid, 1)) != name ||
        tables.string(tables.get(type_ref, type_ref_rid, 2)) != type_ns) {
        return false;
    }
    // A net10.0 application names the facade. Accept its exact contract only.
    const uint32_t scope = tables.get(type_ref, type_ref_rid, 0);
    const uint32_t rid = scope >> 2;
    if ((scope & 3) != 2 || rid == 0 || rid > tables.count(assembly_ref)) {
        return false;
    }
    const auto value = [&](size_t column) { return tables.get(assembly_ref, rid, column); };
    constexpr uint8_t runtime_token[]{0xb0, 0x3f, 0x5f, 0x7f, 0x11, 0xd5, 0x0a, 0x3a};
    const auto token = tables.blob(value(5));
    return value(0) == 10 && !value(1) && !value(2) && !value(3) && !value(4) &&
           tables.string(value(6)) == "System.Runtime" && tables.string(value(7)).empty() &&
           token.size == sizeof(runtime_token) && token.offset <= bytes.size() &&
           token.size <= bytes.size() - token.offset &&
           std::memcmp(bytes.data() + token.offset, runtime_token, sizeof(runtime_token)) == 0;
}

Error load_class(const CoreLib& core, const metadata::Image& image,
                 uint32_t type_def_token, TypeLayout& out) {
    if (!core.prepared()) {
        return Error::Inactive;
    }
    const metadata::PeView pe(image.bytes);
    const metadata::Tables tables(pe);
    const uint32_t rid = type_def_token & 0xffffff;
    if (type_def_token >> 24 != type_def || rid <= 1 || rid > tables.count(type_def)) {
        return Error::Identity;
    }
    const uint32_t flags = tables.get(type_def, rid, 0);
    const uint32_t extends = tables.get(type_def, rid, 3);
    if ((extends & 3) != 1 || !is_object_ref(tables, extends >> 2, image.bytes)) {
        return Error::Identity;
    }
    // Exclude nested, explicit/sequential, interface, abstract, imported and
    // generic types. Never silently discard an explicit ClassLayout.
    if ((flags & 7) > 1 || (flags & 0x10b8) || contains(tables, 15, 2, rid) ||
        contains(tables, 42, 2, rid << 1)) {
        return Error::Unsupported;
    }
    const uint32_t method_end = list_end(tables, rid, 5, method);
    for (uint32_t row = tables.get(type_def, rid, 5); row < method_end; ++row) {
        if (tables.string(tables.get(method, row, 3)) == ".cctor") {
            return Error::Initializer;
        }
    }
    TypeLayout layout;
    layout.pointer_bits = core.pointer_bits();
    layout.assembly = image.assembly_identity;
    layout.mvid = image.mvid;
    layout.token = type_def_token;
    layout.base = "System.Object";
    layout.name = tables.string(tables.get(type_def, rid, 2));
    if (!layout.name.empty()) {
        layout.name += '.';
    }
    layout.name += tables.string(tables.get(type_def, rid, 1));
    layout.before_field_init = (flags & 0x100000) != 0;
    const uint32_t first = tables.get(type_def, rid, 4);
    const uint32_t end = list_end(tables, rid, 4, field);
    for (uint32_t row = 1; row <= tables.count(16); ++row) {
        const uint32_t target = tables.get(16, row, 1);
        if (target >= first && target < end) {
            return Error::Field;
        }
    }
    std::set<std::string_view> names;
    for (uint32_t row = first; row < end; ++row) {
        const uint32_t attributes = tables.get(field, row, 0);
        const auto name = tables.string(tables.get(field, row, 1));
        const auto blob = tables.blob(tables.get(field, row, 2));
        if ((attributes & ~7u) || (attributes & 7) == 7 || !names.insert(name).second ||
            blob.size != 2 || image.bytes[blob.offset] != 6) {
            return Error::Field;
        }
        const uint8_t element = image.bytes[blob.offset + 1];
        if (element != 0x08 && element != 0x1c) {
            return Error::Unsupported;
        }
        const bool ref = element == 0x1c;
        const uint32_t width = ref ? layout.pointer_bits / 8 : 4;
        const uint32_t offset = align_up(layout.size_bytes, width);
        layout.alignment_bytes = std::max(layout.alignment_bytes, width);
        layout.fields.push_back({0x04000000 | row, std::string(name), ref ? "061C" : "0608", offset});
        if (ref) {
            layout.reference_offsets.push_back(offset);
        }
        layout.size_bytes = offset + width;
    }
    layout.size_bytes = align_up(layout.size_bytes, layout.alignment_bytes);
    out = std::move(layout);
    return Error::None;
}

}  // namespace novaclr::bcl::net10
