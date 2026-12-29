// Included by linked_scalar.cpp. An override is admitted only after the
// Stream slot and its concrete MemoryStream signature have been resolved.
// NullStream reuses the same slot with its own IL and local signature.
bool nested_stream_type(const Module& m, uint32_t token, std::string_view name) {
    const auto& t = m.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 2 || !row || row > t.count(2)) return false;
    const auto& cls = m.classes.at(token);
    return cls.attributes == 0x100103 && !cls.generic && cls.base && cls.enclosing == cls.base &&
        t.string(t.get(2, row, 2)).empty() && t.string(t.get(2, row, 1)) == name &&
        stream_definition(m, cls.base, "Stream", 0x100081);
}

uint32_t nested_stream_implementation(const Module& m, uint32_t base, std::string_view name) {
    uint32_t result = 0;
    for (const auto& pair : m.classes) {
        if (pair.second.base != base || !nested_stream_type(m, pair.first, name)) continue;
        if (result) return 0;
        result = pair.first;
    }
    if (result) {
        const auto& t = m.tables;
        for (uint32_t i = 1; i <= t.count(25); ++i)
            if (t.get(25, i, 0) == (result & 0xffffffu)) return 0;
    }
    return result;
}

uint32_t null_stream_implementation(const Module& m, uint32_t base) {
    return nested_stream_implementation(m, base, "NullStream");
}

const Method* matching_stream_slot(const Module& m, uint32_t owner, const Method& declaration) {
    if (!owner) return nullptr;
    const auto& t = m.tables;
    const auto row = owner & 0xffffffu;
    const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
    const auto raw = signature(m.image, declaration);
    const Method* result = nullptr;
    for (auto i = t.get(2, row, 5); i < end; ++i) {
        const auto& method = definition(m.image, 0x06000000u | i);
        if (method.name != declaration.name || signature(m.image, method) != raw) continue;
        if (result || m.owners.at(method.token) != owner) return nullptr;
        result = &method;
    }
    return result;
}

bool stream_signature(const Module&, const Method&, LinkedSignature&);

bool null_stream_signature(const Module& m, const Method& method, LinkedSignature& result) {
    const auto owner = m.owners.at(method.token);
    if (!nested_stream_type(m, owner, "NullStream") || !method.il_size || method.has_sections || method.impl_flags ||
        method.local_count || method.local_signature || method.calling_convention != 0x20) return false;
    const auto& name = method.name;
    if (name != "get_CanSeek" && name != "get_CanRead" && name != "get_CanWrite" &&
        name != "get_Length" && name != "get_Position" && name != "CopyTo" && name != "CopyToAsync" &&
        name != "Flush" && name != "FlushAsync" && name != "ReadAsync" && name != "WriteAsync" &&
        name != "ReadByte" && name != "WriteByte" &&
        !((name == "Read" || name == "Write") && method.parameter_count == 3)) return false;
    const auto memory = stream_implementation(m, m.classes.at(owner).base);
    const auto* peer = matching_stream_slot(m, memory, method);
    return peer && peer->type == "System.IO.MemoryStream" && peer->flags == method.flags &&
        (method.flags == 0xc6 || method.flags == 0x8c6) && stream_signature(m, *peer, result);
}

#include "vm/typed/linked_stream_sync.inc"

bool null_source_entry(const LinkedFunction& body) {
    const auto& name = body.function.method->name;
    return name == "CopyTo" || name == "CopyToAsync" || name == "Flush" || name == "FlushAsync" ||
           (body.async_stream() && (body.slots.parameters.size() == 3 || body.slots.parameters.size() == 4) &&
            body.function.signature.parameters.front() == Type{Kind::ByteArray});
}
