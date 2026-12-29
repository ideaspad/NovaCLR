#ifndef NOVACLR_METADATA_LINKED_MEMBER_H
#define NOVACLR_METADATA_LINKED_MEMBER_H

#include "metadata/member_ref.h"
#include "metadata/method_identity.h"

#include <cstdint>
#include <utility>

namespace novaclr::metadata {

// Only linked callers may authorize a nested TypeRef through a target
// module's full public enclosing chain. Keep intrinsic lookup unchanged.
inline int32_t read_linked_member_identity(const PeView& pe, const Tables& tables,
                                           uint32_t token, MemberIdentity& out) {
    const auto status = read_member_identity(pe, tables, token, out);
    if (status != 5) return status;
    try {
        const auto rid = token & 0xffffffu;
        const auto parent = tables.get(10, rid, 0);
        if ((parent & 7u) != 1 || (tables.get(1, parent >> 3, 0) & 3u) != 3) return 5;
        auto path = read_reference_path(tables, 0x01000000u | (parent >> 3));
        if (!path.assembly_ref || (tables.get(35, path.assembly_ref, 4) & 1u)) return 5;

        MemberIdentity candidate;
        candidate.assembly = read_assembly_ref(pe, tables, path.assembly_ref);
        candidate.type = std::move(path.type);
        candidate.name = tables.string(tables.get(10, rid, 1));
        const auto signature = tables.blob(tables.get(10, rid, 2));
        ByteReader(pe.bytes()).require(signature.offset, signature.size, "MemberRef signature outside image");
        const auto* first = pe.bytes().data() + signature.offset;
        candidate.signature.assign(first, first + signature.size);
        out = std::move(candidate);
        return 0;
    } catch (const ParseError& error) {
        return error.status;
    }
}

}  // namespace novaclr::metadata

#endif
