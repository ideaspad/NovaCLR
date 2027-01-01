#ifndef NOVACLR_PREPARE_WRITE_ANALYSIS_H
#define NOVACLR_PREPARE_WRITE_ANALYSIS_H

#include "il/write_summary.h"
#include "types/layout_table.h"

#include <map>
#include <set>
#include <tuple>
#include <utility>

namespace novaclr::prepare::detail {

// Empty mask means the full method contract. Otherwise only marked
// formals can denote one of the caller's observed locations.
// Trailing flags separate opt-in lifetime and platform/sync summaries from default paths.
using WriteKey = std::tuple<types::MethodId, il::WriteSources, bool, bool>;

using WriteSite = std::tuple<types::MethodId, std::uint32_t, types::MethodId>;
// A fixed proof requires the eventual dispatch to keep one body. For
// a member of a closed dispatch set the caller checks every body instead.
enum class WriteTarget { Fixed, DispatchMember };

class WriteAnalysis {
public:
    const il::WriteSummary* query(types::InstantiationTable& table, types::LayoutTable& layouts, types::MethodId caller,
                                  types::MethodId target, std::uint32_t offset, std::uint32_t& remaining,
                                  WriteTarget mode = WriteTarget::Fixed, bool allow_lifetime = false,
                                  bool allow_platform_sync = false);

    bool requires_same_body(types::MethodId method, std::uint32_t offset, types::MethodId target) const {
        return fixed_.count({method, offset, target}) != 0;
    }

private:
    std::map<WriteKey, il::WriteSummary> completed_;
    std::set<WriteSite> fixed_;
};

}  // namespace novaclr::prepare::detail

#endif
