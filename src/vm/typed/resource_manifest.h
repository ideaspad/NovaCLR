#ifndef NOVACLR_VM_TYPED_RESOURCE_MANIFEST_H
#define NOVACLR_VM_TYPED_RESOURCE_MANIFEST_H

#include "vm/typed/assembly_context.h"
#include "vm/typed/io_record.h"

#include <algorithm>

namespace novaclr::vm::typed::io_record::resources {

// Resolve only embedded ManifestResource rows of this image. The resource
// directory's RVA is bounded independently of each row's relative offset.
// File and AssemblyRef implementations never trigger external loading.
inline void manifest_files(const metadata::PeView& pe, const metadata::Tables& meta,
                           std::map<std::string, metadata::FileRange>& files,
                           size_t& remaining, uint32_t method) {
    if (!meta.count(40)) return;
    if (meta.count(40) > 4096) fail(method, 0, 7, "manifest resource count limit");
    // A linked-only manifest may legitimately have no resource directory.
    // Reject that projection before diagnosing missing embedded data.
    for (uint32_t row = 1; row <= meta.count(40); ++row) {
        if (meta.get(40, row, 3)) fail(method, 0, 5, "linked resources unsupported");
    }
    const auto cli = pe.cli();
    metadata::ByteReader header(pe.bytes(), cli);
    const auto rva = header.read32(cli.offset + 24);
    const auto size = header.read32(cli.offset + 28);
    if (!rva) fail(method, 0, 3, "missing resource RVA");
    if (!size) fail(method, 0, 3, "missing resource size");
    const auto range = pe.map_payload_rva(rva, cli.offset + 24, "invalid resource RVA");
    if (size > range.size) fail(method, 0, 3, "resource directory exceeds section");
    metadata::ByteReader data(pe.bytes(), {range.offset, size});
    std::vector<metadata::FileRange> ranges;
    ranges.reserve(meta.count(40));
    for (uint32_t row = 1; row <= meta.count(40); ++row) {
        const auto flags = meta.get(40, row, 1);
        if (flags != 1 && flags != 2) fail(method, 0, 3, "invalid resource visibility");
        const auto offset = meta.get(40, row, 0);
        if (offset > size || size - offset < 4) fail(method, 0, 3, "invalid resource offset");
        const auto length = data.read32(range.offset + offset);
        if (length > size - offset - 4) fail(method, 0, 3, "resource exceeds directory");
        const auto name = meta.string(meta.get(40, row, 2));
        if (name.size() > remaining) fail(method, 0, 7, "resource metadata budget");
        remaining -= name.size();
        ranges.push_back({range.offset + offset + 4, length});
        if (!files.emplace(std::string(name), ranges.back()).second)
            fail(method, 0, 3, "duplicate resource name");
    }
    // The four-byte length prefix is part of the resource, even when its
    // payload is empty. Check all rows before the manifest is published.
    std::sort(ranges.begin(), ranges.end(), [](const auto& a, const auto& b) { return a.offset < b.offset; });
    for (size_t i = 1; i < ranges.size(); ++i) {
        const auto distance = ranges[i].offset - ranges[i - 1].offset;
        if (distance < 4 || ranges[i - 1].size > distance - 4)
            fail(method, 0, 3, "overlapping manifest resources");
    }
}

inline std::string type_key(const RuntimeTypeDefinition& source, size_t& remaining, uint32_t method) {
    // Follow NestedClass to the outermost namespace, keeping the leaf's
    // simple name even when several scopes declare the same nested type.
    const auto& meta = source.tables;
    auto owner = source.token;
    for (unsigned depth = 0; ; ++depth) {
        if (depth >= 64) fail(method, 0, 7, "resource type nesting limit");
        const auto type = source.classes.find(owner);
        if (type == source.classes.end()) fail(method, 0, 3, "invalid enclosing resource type");
        if (!type->second.enclosing) break;
        owner = type->second.enclosing;
    }
    const auto name = meta.string(meta.get(2, source.token & 0xffffffu, 1));
    const auto ns = meta.string(meta.get(2, owner & 0xffffffu, 2));
    const auto size = ns.size() + name.size() + 1;
    if (size > remaining) fail(method, 0, 7, "resource metadata budget");
    remaining -= size;
    std::string value(ns);
    if (!ns.empty()) value.push_back('.');
    value.append(name);
    return value;
}

inline void manifest(const Module& module, Plan& plan, size_t& remaining, uint32_t method) {
    for (const auto& item : plan.types) {
        if ((item.first >> 24) != 2) continue;
        const RuntimeTypeDefinition type{embedded_assembly, item.first, module.tables, module.classes};
        plan.resource_types.emplace(item.first, type_key(type, remaining, method));
    }
    manifest_files(module.pe, module.tables, plan.resource_files, remaining, method);
}

} // namespace novaclr::vm::typed::io_record::resources
#endif
