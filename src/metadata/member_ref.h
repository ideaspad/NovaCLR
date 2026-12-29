#ifndef NOVACLR_METADATA_MEMBER_REF_H
#define NOVACLR_METADATA_MEMBER_REF_H

#include "metadata/assembly_refs.h"
#include "metadata/image.h"
#include "metadata/pe.h"
#include "metadata/tables.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::metadata {

struct MemberIdentity {
    std::string assembly;
    std::string type;
    std::string name;
    std::vector<uint8_t> signature;
};

// Bind-time query for MemberRef -> TypeRef -> AssemblyRef. The signature
// payload is copied verbatim. It can contain module-relative tokens, so the
// caller still has to verify the complete signature before selecting a target.
// Repeated lookups must use views over the same immutable image.
inline int32_t read_member_identity(const PeView& pe, const Tables& tables,
                                    uint32_t token, MemberIdentity& out) {
    constexpr size_t member_ref = 10;
    constexpr size_t type_ref = 1;
    constexpr size_t assembly_ref = 35;
    const uint32_t rid = token & 0x00ffffffu;
    if (!tables.belongs_to(pe) || (token >> 24) != member_ref || rid == 0) {
        return 3;
    }
    try {
        if (rid > tables.count(member_ref)) {
            return 3;
        }
        // Tables checked tag validity and target RIDs. Do not reinterpret
        // TypeSpec, nested TypeRef, local definitions or module scopes.
        const uint32_t parent = tables.get(member_ref, rid, 0);
        if ((parent & 7u) != 1) {
            return 5;
        }
        const uint32_t type_rid = parent >> 3;
        const uint32_t scope = tables.get(type_ref, type_rid, 0);
        if ((scope & 3u) != 2) {
            return 5;
        }
        const uint32_t assembly_rid = scope >> 2;
        MemberIdentity candidate;
        candidate.assembly = read_assembly_ref(pe, tables, assembly_rid);
        if ((tables.get(assembly_ref, assembly_rid, 4) & 1u) != 0) {
            return 5; // This binder expects a public key token, not a full key.
        }
        const auto name = tables.string(tables.get(type_ref, type_rid, 1));
        const auto ns = tables.string(tables.get(type_ref, type_rid, 2));
        // Avoid aliasing an unqualified type named "A.B" with B in namespace A.
        if (name.find_first_of(".+") != std::string_view::npos || ns.find('+') != std::string_view::npos) {
            return 5;
        }

        if (!ns.empty()) {
            candidate.type = ns;
            candidate.type += '.';
        }
        candidate.type += name;
        candidate.name = tables.string(tables.get(member_ref, rid, 1));
        const FileRange signature = tables.blob(tables.get(member_ref, rid, 2));
        ByteReader(pe.bytes()).require(signature.offset, signature.size, "MemberRef signature outside image");
        const uint8_t* first = pe.bytes().data() + signature.offset;
        candidate.signature.assign(first, first + signature.size);
        out = std::move(candidate);
        return 0;
    } catch (const ParseError& error) {
        return error.status == 3 ? 3 : 5;
    }
}

inline int32_t read_member_identity(const Image& image, uint32_t token, MemberIdentity& out) {
    try {
        const PeView pe(image.bytes);
        const Tables tables(pe);
        return read_member_identity(pe, tables, token, out);
    } catch (const ParseError& error) {
        return error.status == 3 ? 3 : 5;
    }
}

}  // namespace novaclr::metadata

#endif
