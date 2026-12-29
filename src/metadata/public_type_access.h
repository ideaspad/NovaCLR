#ifndef NOVACLR_METADATA_PUBLIC_TYPE_ACCESS_H
#define NOVACLR_METADATA_PUBLIC_TYPE_ACCESS_H

#include "metadata/image.h"
#include "metadata/tables.h"

#include <cstdint>
#include <vector>

namespace novaclr::metadata {

// One immutable image per binding session. parse_image already checked
// nesting flags and cycles. Index NestedClass lazily, without assuming row
// order or requiring a table scan for every bound call.
class PublicTypeAccess {
public:
    explicit PublicTypeAccess(const Tables& tables) : tables_(tables) {}

    bool visible(uint32_t rid) const {
        for (unsigned depth = 0; depth < 64 && rid > 1; ++depth) {
            const auto access = tables_.get(2, rid, 0) & 7u;
            if (access == 1) return true;  // Public
            if (access != 2) return false; // NestedPublic required at every level
            if (parents_.empty()) index_parents();
            rid = parents_[rid];
        }
        return false;
    }

    bool public_class(uint32_t rid) const {
        return !(tables_.get(2, rid, 0) & 0x20u) && visible(rid);
    }

private:
    void index_parents() const {
        std::vector<uint32_t> parents(tables_.count(2) + 1);
        for (uint32_t row = 1; row <= tables_.count(41); ++row) {
            auto& parent = parents[tables_.get(41, row, 0)];
            if (parent) throw ParseError{3, tables_.offset(41, row, 0), "duplicate NestedClass child"};
            parent = tables_.get(41, row, 1);
        }
        parents_.swap(parents);
    }

    const Tables& tables_;
    mutable std::vector<uint32_t> parents_;
};

}  // namespace novaclr::metadata

#endif
