#ifndef NOVACLR_AOT_REFS_MAPS_H
#define NOVACLR_AOT_REFS_MAPS_H

#include "vm/semantics/plan.h"

#include <array>
#include <cstdint>
#include <map>
#include <vector>

namespace novaclr::aot::refs {

namespace sem = vm::semantics;

struct Point {
    uint32_t il_offset;
    uint64_t owners;
    uint64_t interiors;

    bool operator==(const Point& p) const noexcept {
        return il_offset == p.il_offset && owners == p.owners && interiors == p.interiors;
    }
};

using Maps = std::map<uint32_t, std::vector<Point>>;

struct Package {
    std::array<uint8_t, 32> sha256;
    std::array<uint8_t, 32> corelib_sha256;
    uint32_t pointer_bits;
    uint32_t entry;
    uint32_t protocol;
    Maps maps;
};

Maps analyze(const sem::Plan& plan, uint32_t entry);
const Package& generated();

}  // namespace novaclr::aot::refs

#endif
