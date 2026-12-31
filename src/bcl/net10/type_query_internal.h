#ifndef NOVACLR_BCL_NET10_TYPE_QUERY_INTERNAL_H
#define NOVACLR_BCL_NET10_TYPE_QUERY_INTERNAL_H

#include "ir/checked.h"
#include "service_catalog.h"

#include <algorithm>
#include <utility>

namespace novaclr::bcl::net10::query_detail {

using Id = std::uint32_t;
using ir::Op;

// A proof is issued after verification, before any CFG or instruction edits.
// No merging, handler entry, duplicated use, typed local or side exit can
// intervene between the producer and the two consumers in one basic block.
inline bool single_block(const ir::CheckedMethod& method, Id index, Id count) {
    const auto& blocks = method.blocks;
    const auto after = std::upper_bound(blocks.begin(), blocks.end(), index,
        [](Id i, const ir::Block& block) { return i < block.first; });
    if (after == blocks.begin()) {
        return false;
    }
    const auto& block = *(after - 1);
    return block.count >= count && index - block.first <= block.count - count;
}

inline const ir::ManagedSite* site_at(const ir::CheckedMethod& method, Id index) {
    const auto& ins = method.instructions[index];
    if (ins.op != Op::Managed || ins.y >= method.sites.size()) {
        return nullptr;
    }
    const auto& site = method.sites[ins.y];
    return site.il_offset == ins.il_offset && site.source == ins.x && site.count == ins.z ? &site : nullptr;
}

// Recheck that the proof is being attached to this caller, including shared
// generic bodies where an identical TypeSpec closes over different arguments.
inline Id operand(const std::uint8_t* instruction) {
    return Id{instruction[1]} | (Id{instruction[2]} << 8) | (Id{instruction[3]} << 16) |
           (Id{instruction[4]} << 24);
}

inline bool has_projection(const types::BindingScope& scope, types::Definition method, Service expected) {
    // An abstract declaration is eligible for virtual dispatch, never
    // a standalone managed body or a projection service.
    return method.image == scope.core_library() &&
           !(scope.image(method.image).method(method.token).flags & 0x400) &&
           classify_service(scope, method, {expected}) == expected;
}

inline void compact_sites(ir::CheckedMethod& method) {
    Id site = 0;
    for (auto& ins : method.instructions) {
        if (ins.op == Op::Managed) {
            if (ins.y != site) {
                method.sites[site] = std::move(method.sites[ins.y]);
            }
            ins.y = site++;
        }
    }
    method.sites.resize(site);
}

}  // namespace novaclr::bcl::net10::query_detail

#endif
