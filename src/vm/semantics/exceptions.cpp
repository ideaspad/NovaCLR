#include "exceptions.h"

#include <algorithm>
#include <utility>

namespace novaclr::vm::semantics {

namespace {

std::uint32_t read_le(const std::uint8_t* bytes, unsigned width) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < width; ++i) {
        value |= static_cast<std::uint32_t>(bytes[i]) << (8 * i);
    }
    return value;
}

bool make_range(std::uint32_t start, std::uint32_t length, std::uint32_t limit, Range& out) {
    if (!length || start >= limit || length > limit - start) {
        return false;
    }
    out = {start, start + length};
    return true;
}

bool disjoint(Range a, Range b) {
    return a.end <= b.begin || b.end <= a.begin;
}

bool encloses(Range outer, Range inner) {
    return outer.begin <= inner.begin && inner.end <= outer.end;
}

bool encloses(Range outer, const Clause& inner) {
    return encloses(outer, inner.guarded) && encloses(outer, inner.block());
}

bool compatible(const Clause& a, const Clause& b) {
    if (a.guarded.begin == b.guarded.begin && a.guarded.end == b.guarded.end) {
        // Catch and filter siblings preserve their order in metadata.
        return a.catches() && b.catches() && disjoint(a.block(), b.block());
    }
    if (encloses(a.guarded, b) || encloses(a.handler, b) ||
        encloses(b.guarded, a) || encloses(b.handler, a)) {
        return true;
    }
    // A complete nested clause belongs to a try or a handler, never a filter.
    return disjoint(a.guarded, b.guarded) && disjoint(a.block(), b.block()) &&
           disjoint(a.guarded, b.block()) && disjoint(a.block(), b.guarded);
}

bool valid_site(Site site) {
    if (!site.regions || site.il_offset >= site.regions->il_size()) {
        return false;
    }
    const auto& clauses = site.regions->clauses();
    return std::none_of(clauses.begin(), clauses.end(), [](const Clause& c) {
        return c.fault || c.filter != UINT32_MAX;
    });
}

}  // namespace

RegionStatus Regions::decode(const std::uint8_t* section, std::size_t size_bytes,
                             std::uint32_t il_size) {
    return read(section, size_bytes, il_size, false);
}

RegionStatus Regions::decode_typed(const std::uint8_t* section, std::size_t size_bytes,
                                   std::uint32_t il_size) {
    return read(section, size_bytes, il_size, true);
}

RegionStatus Regions::read(const std::uint8_t* section, std::size_t size_bytes,
                           std::uint32_t il_size, bool extended) {
    if (!il_size || (size_bytes && (!section || size_bytes < 4))) {
        return RegionStatus::Malformed;
    }
    if (!size_bytes) {
        clauses_.clear();
        il_size_ = il_size;
        return RegionStatus::Ok;
    }
    if ((section[0] & 0xbf) != 1) {
        return RegionStatus::Unsupported;  // Multiple sections or non-EH data.
    }
    const bool fat = (section[0] & 0x40) != 0;
    const unsigned stride = fat ? 24 : 12;
    const unsigned offset_width = fat ? 4 : 2;
    const unsigned length_width = fat ? 4 : 1;
    if (read_le(section + 1, fat ? 3 : 1) != size_bytes || size_bytes == 4 ||
        (size_bytes - 4) % stride != 0 || (!fat && (section[2] || section[3]))) {
        return RegionStatus::Malformed;
    }
    // Bound pairwise interval validation before allocating storage.
    constexpr std::size_t max_clauses = 256;
    const std::size_t count = (size_bytes - 4) / stride;
    if (count > max_clauses) {
        return RegionStatus::Unsupported;
    }
    std::vector<Clause> parsed;
    parsed.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto* p = section + 4 + stride * i;
        const auto flags = read_le(p, offset_width);
        if (flags != 0 && flags != 2 && !(extended && (flags == 1 || flags == 4))) {
            return RegionStatus::Unsupported;
        }
        p += offset_width;
        Clause clause{};
        for (Range* range : {&clause.guarded, &clause.handler}) {
            if (!make_range(read_le(p, offset_width), read_le(p + offset_width, length_width),
                            il_size, *range)) {
                return RegionStatus::Malformed;
            }
            p += offset_width + length_width;
        }
        if (flags == 0) {
            clause.catch_token = read_le(p, 4);
            const auto table = clause.catch_token >> 24;
            if (!(clause.catch_token & 0xffffff) || (table != 1 && table != 2 && table != 27)) {
                return RegionStatus::Malformed;
            }
        } else if (flags == 1) {
            clause.filter = read_le(p, 4);
            if (clause.filter >= clause.handler.begin) {
                return RegionStatus::Malformed;
            }
        } else {
            clause.fault = flags == 4;
        }
        if (!disjoint(clause.guarded, clause.block())) {
            return RegionStatus::Malformed;
        }
        for (const auto& previous : parsed) {
            if (!compatible(previous, clause)) {
                return RegionStatus::Malformed;
            }
        }
        parsed.push_back(clause);
    }
    std::stable_sort(parsed.begin(), parsed.end(), [](const Clause& a, const Clause& b) {
        return a.guarded.end - a.guarded.begin < b.guarded.end - b.guarded.begin;
    });
    clauses_ = std::move(parsed);
    il_size_ = il_size;
    return RegionStatus::Ok;
}

Unwind::~Unwind() {
    if (root_.id) {
        heap_.release(root_);
    }
}

bool Unwind::raise(gc::Ref exception, const std::vector<Site>& stack, Matches matches,
                   void* state) {
    if (!steps_.empty() || !heap_.alive(exception) || !matches || stack.empty() ||
        !std::all_of(stack.begin(), stack.end(), valid_site)) {
        return false;
    }
    std::vector<Step> plan;
    Step destination{Action::Propagate, stack.size(), 0};
    for (std::size_t frame = 0; frame < stack.size(); ++frame) {
        const auto& site = stack[frame];
        for (const auto& clause : site.regions->clauses()) {
            if (!clause.guarded.contains(site.il_offset)) {
                continue;
            }
            if (!clause.catch_token) {
                plan.push_back({Action::Finally, frame, clause.handler.begin});
            } else if (matches(frame, clause.catch_token, state)) {
                destination = {Action::Catch, frame, clause.handler.begin};
                break;
            }
        }
        if (destination.action == Action::Catch) {
            break;
        }
    }
    plan.push_back(destination);
    root_ = heap_.retain(exception, gc::RootKind::Exception);
    if (!root_.id) {
        return false;
    }
    steps_ = std::move(plan);
    return true;
}

bool Unwind::leave(Site source, std::uint32_t target) {
    if (!steps_.empty() || !valid_site(source) || target >= source.regions->il_size()) {
        return false;
    }
    std::vector<Step> plan;
    for (const auto& clause : source.regions->clauses()) {
        const bool inside = clause.guarded.contains(source.il_offset);
        if ((clause.guarded.contains(target) && !inside) ||
            (clause.handler.contains(target) && !clause.handler.contains(source.il_offset)) ||
            (!clause.catch_token && clause.handler.contains(source.il_offset) &&
             !clause.handler.contains(target))) {
            return false;
        }
        if (!clause.catch_token && inside && !clause.guarded.contains(target)) {
            plan.push_back({Action::Finally, 0, clause.handler.begin});
        }
    }
    plan.push_back({Action::Resume, 0, target});
    steps_ = std::move(plan);
    return true;
}

bool Unwind::next(Step& out) {
    if (cursor_ == steps_.size()) {
        return false;
    }
    out = steps_[cursor_++];
    return true;
}

bool Unwind::exception(gc::Ref& out) const {
    return root_.id && heap_.resolve(root_, out);
}

}  // namespace novaclr::vm::semantics
