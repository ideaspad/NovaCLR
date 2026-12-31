#ifndef NOVACLR_IL_ELEMENT_COVERAGE_H
#define NOVACLR_IL_ELEMENT_COVERAGE_H

#include "il/decode.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

namespace novaclr::il {

// Each access is the terminal load or store of one statically known
// element. Caller proves a single local buffer, non-aliasing addresses,
// complete access coverage, matching element widths and no EH regions.
struct ElementAccess {
    std::uint32_t terminal, index;
    bool write;
};

// An incoming read of a possibly unwritten element requires an initialized
// argument. A store is guaranteed only on the intersection of normal exits.
// In particular, satisfying an input requirement never creates a write.
struct ElementSummary {
    std::vector<std::uint32_t> required;
    std::vector<std::uint32_t> written;
};

// No EH is admitted here, so an exceptional store cannot reach a later
// read. For methods without initlocals, intersect coverage at every
// forward join. The mask enumerates distinct indices, not buffer bytes.
// A loop or more than 64 touched elements needs a wider fixed point.
inline bool definite_elements(const std::vector<Decoded>& code, const std::vector<ElementAccess>& uses,
                              ElementSummary* summary = nullptr) {
    using Index = std::uint32_t;
    std::map<Index, std::uint64_t> incoming;
    std::map<Index, std::uint64_t> indices;
    std::uint64_t initialized = 0, required = 0, written = UINT64_MAX;
    bool live = true, returns = false;
    auto use = uses.begin();
    for (const auto& ins : code) {
        const auto join = incoming.find(ins.il_offset);
        if (join != incoming.end()) {
            initialized = live ? initialized & join->second : join->second;
            live = true;
        }
        // A direct callee's preconditions precede every write from the
        // same call. Another call may use the same mapping at a later site.
        while (use != uses.end() && use->terminal == ins.il_offset) {
            if (!live) return false;
            auto& bit = indices[use->index];
            if (indices.size() > 64) return false;
            if (!bit) bit = std::uint64_t{1} << (indices.size() - 1);
            if (use->write) {
                initialized |= bit;
            } else if (!(initialized & bit)) {
                if (!summary) return false;
                required |= bit;
            }
            ++use;
        }
        if (!live) continue;
        const auto send = [&](Index target) {
            if (target <= ins.il_offset) return false;
            auto [edge, first] = incoming.emplace(target, initialized);
            if (!first) edge->second &= initialized;
            return true;
        };
        if (ins.code == Code::Switch) {
            for (const auto target : ins.targets) {
                if (!send(target)) return false;
            }
        } else if (ins.code >= Code::Br && ins.code < Code::Switch) {
            if (!send(ins.operand)) return false;
        }
        if (ins.code == Code::Ret) {
            returns = true;
            written &= initialized;
        }
        if (ins.code == Code::Ret || ins.code == Code::Throw || ins.code == Code::Br) live = false;
    }
    if (use != uses.end()) return false;
    if (summary) {
        if (!returns) return false;
        *summary = {};
        for (const auto& [index, bit] : indices) {
            if (required & bit) summary->required.push_back(index);
            if (written & bit) summary->written.push_back(index);
        }
    }
    return true;
}

inline bool index_access(const std::vector<Decoded>& code, std::size_t i, std::uint32_t count,
                         std::uint32_t width, const std::set<std::uint32_t>& targets, ElementAccess& use) {
    if ((width != 1 && width != 2) || i >= code.size() || code.size() - i < 4 ||
        code[i + 1].code != Code::LdcI4 || code[i + 1].operand >= count ||
        code[i + 2].code != Code::Call) return false;
    auto end = i + 3;
    const bool write = code[end].code != (width == 1 ? Code::LdindU1 : Code::LdindU2);
    if (write) {
        if (code[end].code != Code::LdcI4 && code[end].code != Code::Ldarg &&
            code[end].code != Code::Ldloc) return false;
        if (++end == code.size()) return false;
        if (code[end].code == (width == 1 ? Code::ConvU1 : Code::ConvU2) &&
            ++end == code.size()) return false;
        if (code[end].code != (width == 1 ? Code::StindI1 : Code::StindI2)) return false;
    }
    for (auto j = i + 1; j <= end; ++j) {
        if (targets.count(code[j].il_offset)) return false;
    }
    use = {code[end].il_offset, code[i + 1].operand, write};
    return true;
}

// Prove that a by-value argument has no aliases or untracked uses.
// The binder authenticates each selected address-producing call and
// the correspondence between its element type and the storage width.
template<class IsIndexer>
bool summarize_elements(const std::vector<Decoded>& code, std::size_t arg, std::uint32_t count,
                        std::uint32_t width, IsIndexer accepts, ElementSummary& summary,
                        std::vector<std::uint32_t>& indices) {
    std::set<std::uint32_t> targets;
    for (const auto& ins : code) {
        if (ins.code == Code::Leave || ins.code == Code::Jmp || !ins.prefixes.empty()) return false;
        if (ins.code == Code::Switch) {
            targets.insert(ins.targets.begin(), ins.targets.end());
        } else if (ins.code >= Code::Br && ins.code < Code::Switch) {
            targets.insert(ins.operand);
        }
    }
    std::vector<ElementAccess> uses;
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto op = code[i].code;
        if ((op != Code::Ldarg && op != Code::Ldarga && op != Code::Starg) ||
            code[i].operand != arg) continue;
        ElementAccess use{};
        if (op != Code::Ldarga ||
            !index_access(code, i, count, width, targets, use)) return false;
        if (!accepts(code[i + 2].operand)) return false;
        uses.push_back(use);
        indices.push_back(code[i + 2].il_offset);
    }
    return !uses.empty() && definite_elements(code, uses, &summary);
}

}  // namespace novaclr::il

#endif
