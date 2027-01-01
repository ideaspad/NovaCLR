#include "managed_layout.h"

#include "base/kernel.h"

#include <algorithm>
#include <utility>

namespace novaclr::types {
namespace {

// Bound the expanded, per-type descriptor before allocating the maps. Array
// length never multiplies these limits; the collector repeats one element.
constexpr std::uint32_t max_fields = 65535;
constexpr std::uint32_t max_references = 65535;
constexpr std::uint32_t max_payload_bytes = (1u << 20) - 1;

void check_target(LayoutTarget target) {
    if ((target.pointer_bytes != 4 && target.pointer_bytes != 8) ||
        (target.align64_bytes != 4 && target.align64_bytes != 8) ||
        target.align64_bytes < target.pointer_bytes) {
        throw Failure{Error::Unsupported, "Unsupported managed layout target"};
    }
}

std::uint32_t align_payload(std::uint32_t position, std::uint32_t alignment) {
    // All alignments are powers of two <= 64. The intermediate is bounded by
    // max_payload_bytes + 63, regardless of the caller's target width.
    const std::uint32_t result = (position + alignment - 1) & ~(alignment - 1);
    if (result > max_payload_bytes) {
        throw Failure{Error::LimitExceeded, "Managed layout padding exceeds payload limit"};
    }
    return result;
}

struct Summary {
    std::uint32_t root_count = 0;
    std::uint32_t function_count = 0;
    std::uint32_t max_alignment = 1;
    bool has_direct_fields = false;
};

Summary check_fields(LayoutTarget target, const std::vector<const ManagedLayout*>& fields) {
    if (fields.size() > max_fields) {
        throw Failure{Error::LimitExceeded, "Too many managed fields"};
    }
    Summary result;
    for (const ManagedLayout* field : fields) {
        if (!field || field->kind() == StorageKind::ObjectData ||
            field->target().pointer_bytes != target.pointer_bytes ||
            field->target().align64_bytes != target.align64_bytes) {
            throw Failure{Error::BadArgument, "Invalid managed field layout or target"};
        }
        if (field->reference_offsets().size() > max_references - result.root_count) {
            throw Failure{Error::LimitExceeded, "Managed reference map exceeds limit"};
        }
        if (field->function_offsets().size() > max_references - result.function_count) {
            throw Failure{Error::LimitExceeded, "Managed function map exceeds limit"};
        }
        result.root_count += static_cast<std::uint32_t>(field->reference_offsets().size());
        result.function_count += static_cast<std::uint32_t>(field->function_offsets().size());
        result.max_alignment = std::max(result.max_alignment, field->alignment_bytes());
        result.has_direct_fields |= field->kind() != StorageKind::Value;
    }
    return result;
}

// Distinguish direct references from equal-width integers. Nested value
// fields remain indivisible even when they contain exactly one reference.
unsigned auto_group(const ManagedLayout& field, std::uint32_t pointer_bytes) {
    if (field.kind() == StorageKind::Value) {
        return 5;
    }
    if (field.kind() == StorageKind::Reference) {
        return pointer_bytes == 8 ? 0 : 1;
    }
    switch (field.size_bytes()) {
        case 8: return pointer_bytes == 8 ? 1 : 0;
        case 4: return 2;
        case 2: return 3;
        default: return 4;
    }
}

// The only reusable space starts after the parent's payload, never inside
// it. A smaller field is useful only if a larger direct field would otherwise
// need padding. At most word - 1 bytes can be placed by these passes.
void fill_tail(const std::vector<const ManagedLayout*>& fields, std::uint32_t word,
               std::vector<std::uint32_t>& offsets, std::uint32_t& end) {
    for (std::uint32_t size = 1; size < word && end % word;) {
        if (end % (2 * size) == 0) {
            size *= 2;
            continue;
        }
        bool larger = false;
        std::size_t first = fields.size();
        std::uint32_t best = 0;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const auto& field = *fields[i];
            if (offsets[i] != UINT32_MAX || field.kind() == StorageKind::Value) {
                continue;
            }
            const auto width = field.size_bytes();
            if (width > size) {
                larger = true;
            } else if (width > best && field.kind() != StorageKind::Reference) {
                first = i;
                best = width;
            }
        }
        if (!larger || !best) {
            break;
        }
        const auto offset = align_payload(end, best);
        if (best > max_payload_bytes - offset) {
            throw Failure{Error::LimitExceeded, "Inherited field exceeds payload limit"};
        }
        offsets[first] = offset;
        end = offset + best;
        size = 2 * best;
    }
}

bool intervals_cover(const std::vector<const ManagedLayout*>& fields,
                     const std::vector<std::uint32_t>& offsets,
                     std::uint32_t size, std::uint32_t prefix = 0) {
    if (!size || (fields.empty() && prefix != size)) {
        return false;
    }
    std::vector<std::pair<std::uint32_t, std::uint32_t>> ranges;
    ranges.reserve(fields.size() + (prefix ? 1u : 0u));
    if (prefix) {
        ranges.emplace_back(0u, prefix);
    }
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const auto& field = *fields[i];
        if (!field.fully_covered() || !field.size_bytes()) {
            return false;
        }
        ranges.emplace_back(offsets[i], offsets[i] + field.size_bytes());
    }
    std::sort(ranges.begin(), ranges.end());
    std::uint32_t cursor = 0;
    for (const auto& [start, stop] : ranges) {
        if (start > cursor) {
            return false;
        }
        if (stop > cursor) {
            cursor = stop;
        }
    }
    return cursor == size;
}

}  // namespace

ManagedLayout::ManagedLayout(LayoutTarget target, StorageKind kind, LayoutRule rule,
                             std::uint32_t size_bytes, std::uint32_t alignment_bytes,
                             std::vector<std::uint32_t> fields, std::vector<std::uint32_t> references,
                             std::vector<std::uint32_t> functions, bool fully_covered)
    : target_(target), kind_(kind), rule_(rule), size_bytes_(size_bytes), alignment_bytes_(alignment_bytes),
      fields_(std::move(fields)), references_(std::move(references)), functions_(std::move(functions)),
      fully_covered_(fully_covered) {}

ManagedLayout ManagedLayout::primitive(LayoutTarget target, StorageKind kind) {
    check_target(target);
    std::uint32_t size;
    switch (kind) {
        case StorageKind::Byte: size = 1; break;
        case StorageKind::Int16: size = 2; break;
        case StorageKind::Int32: size = 4; break;
        case StorageKind::Int64: size = 8; break;
        case StorageKind::NativeInt: size = target.pointer_bytes; break;
        case StorageKind::Reference:
            return ManagedLayout(target, kind, LayoutRule::Sequential, target.pointer_bytes,
                                 target.pointer_bytes, {}, {0}, {}, true);
        default: throw Failure{Error::BadArgument, "Expected a managed storage leaf"};
    }
    const std::uint32_t alignment = size == 8 ? target.align64_bytes : size;
    return ManagedLayout(target, kind, LayoutRule::Sequential, size, alignment, {}, {}, {}, true);
}

ManagedLayout ManagedLayout::function_pointer(LayoutTarget target) {
    check_target(target);
    return ManagedLayout(target, StorageKind::NativeInt, LayoutRule::Sequential,
                         target.pointer_bytes, target.pointer_bytes, {}, {}, {0}, true);
}

ManagedLayout ManagedLayout::aggregate(LayoutTarget target, const std::vector<const ManagedLayout*>& fields,
                                       LayoutRule rule, std::uint32_t pack, StorageKind kind) {
    return place(target, fields, rule, pack, kind, nullptr);
}

ManagedLayout ManagedLayout::place(LayoutTarget target, const std::vector<const ManagedLayout*>& fields,
                                   LayoutRule rule, std::uint32_t pack, StorageKind kind,
                                   const ManagedLayout* parent) {
    check_target(target);
    if (kind != StorageKind::Value && kind != StorageKind::ObjectData) {
        throw Failure{Error::BadArgument, "Expected a managed aggregate"};
    }
    if (rule != LayoutRule::Auto && rule != LayoutRule::Sequential) {
        throw Failure{Error::Unsupported, "Unsupported managed layout rule"};
    }
    if (pack > 128 || (pack != 0 && (pack & (pack - 1)) != 0)) {
        throw Failure{Error::BadImage, "Invalid managed packing size"};
    }

    const Summary summary = check_fields(target, fields);
    // A closed generic parent can have lost its sequential layout. This
    // also applies to a child declaring only numeric fields of its own.
    if (summary.root_count != 0 || (parent && parent->rule_ != LayoutRule::Sequential)) {
        rule = LayoutRule::Auto;
    }
    if (rule == LayoutRule::Auto && (summary.max_alignment > target.pointer_bytes ||
                                    (parent && parent->alignment_bytes_ > target.pointer_bytes))) {
        throw Failure{Error::Unsupported, "Target requires special auto-layout alignment"};
    }
    if (kind == StorageKind::ObjectData && summary.max_alignment > 8) {
        throw Failure{Error::Unsupported, "Over-aligned class field"};
    }
    // An unpacked sequential value preserves the natural field alignment,
    // including CoreLib's 16-byte intrinsic. Pack=8 is an explicit cap.
    const std::uint32_t packing = pack == 0 || rule == LayoutRule::Auto ? summary.max_alignment : pack;
    std::uint32_t alignment = std::min(summary.max_alignment, packing);
    std::vector<std::uint32_t> offsets(fields.size(), UINT32_MAX);
    std::vector<std::uint32_t> references;
    std::vector<std::uint32_t> functions;
    std::uint32_t end = 0;
    if (parent) {
        if (parent->references_.size() > max_references - summary.root_count) {
            throw Failure{Error::LimitExceeded, "Inherited reference map exceeds limit"};
        }
        if (parent->functions_.size() > max_references - summary.function_count) {
            throw Failure{Error::LimitExceeded, "Inherited function map exceeds limit"};
        }
        // A 4/4 target alone cannot distinguish Windows x86 from the Unix
        // x86 ABI. An inherited direct I8 can begin at different offsets.
        if (rule == LayoutRule::Auto && target.pointer_bytes == 4 && parent->size_bytes_ % 8 &&
            std::any_of(fields.begin(), fields.end(), [](const ManagedLayout* field) {
                return field->kind() == StorageKind::Int64;
            })) {
            throw Failure{Error::Unsupported, "Inherited wide field needs target ABI alignment"};
        }
        references.reserve(parent->references_.size() + summary.root_count);
        references.insert(references.end(), parent->references_.begin(), parent->references_.end());
        functions.reserve(parent->functions_.size() + summary.function_count);
        functions.insert(functions.end(), parent->functions_.begin(), parent->functions_.end());
        end = parent->size_bytes_;
        if (rule == LayoutRule::Auto) {
            alignment = std::max(alignment, parent->alignment_bytes_);
            fill_tail(fields, target.pointer_bytes, offsets, end);
        } else {
            // Child packing caps the inherited alignment. It cannot shorten
            // the parent's already committed size, including tail padding.
            const auto inherited = parent->alignment_bytes_;
            alignment = std::max(alignment, pack ? std::min(pack, inherited) : inherited);
        }
    } else {
        references.reserve(summary.root_count);
        functions.reserve(summary.function_count);
    }

    // A constant number of passes preserves declaration order within a group.
    // Append roots in address order so consumers never need to sort or dedup.
    const unsigned groups = rule == LayoutRule::Auto ? 6 : 1;
    for (unsigned group = 0; group < groups; ++group) {
        for (std::size_t index = 0; index < fields.size(); ++index) {
            const ManagedLayout& field = *fields[index];
            if (offsets[index] != UINT32_MAX ||
                (rule == LayoutRule::Auto && auto_group(field, target.pointer_bytes) != group)) {
                continue;
            }
            const auto offset = align_payload(end, std::min(field.alignment_bytes(), packing));
            if (field.size_bytes() > max_payload_bytes - offset) {
                throw Failure{Error::LimitExceeded, "Managed payload exceeds limit"};
            }
            offsets[index] = offset;
            end = offset + field.size_bytes();
            for (const std::uint32_t relative : field.reference_offsets()) {
                const auto root = offset + relative;
                if (root % target.pointer_bytes != 0 || root + target.pointer_bytes > end ||
                    (!references.empty() && root <= references.back())) {
                    throw Failure{Error::InternalError, "Invalid nested managed reference offset"};
                }
                references.push_back(root);
            }
            for (const std::uint32_t relative : field.function_offsets()) {
                const auto fn_off = offset + relative;
                if (fn_off % target.pointer_bytes != 0 || fn_off + target.pointer_bytes > end) {
                    throw Failure{Error::Unsupported, "Misaligned managed function pointer field"};
                }
                functions.push_back(fn_off);
            }
        }
    }
    if (functions.size() > 1) {
        std::sort(functions.begin(), functions.end());
        if (std::adjacent_find(functions.begin(), functions.end()) != functions.end()) {
            throw Failure{Error::InternalError, "Duplicate managed function pointer offset"};
        }
    }
    if (kind == StorageKind::Value) {
        end = std::max(end, 1u);
        if (rule == LayoutRule::Auto) {
            // Small auto values round to a power of two. Wider auto values
            // with any direct primitive use at least pointer alignment.
            if (end <= target.pointer_bytes) {
                alignment = 1;
                while (alignment < end) {
                    alignment *= 2;
                }
            } else if (summary.has_direct_fields) {
                alignment = target.pointer_bytes;
            }
        }
    }
    if (summary.function_count != 0 || (parent && !parent->functions_.empty())) {
        alignment = std::max(alignment, target.pointer_bytes);
    }
    if (kind == StorageKind::Value || rule == LayoutRule::Sequential) {
        end = align_payload(end, alignment);
    }
    const bool parent_ok = !parent || !parent->size_bytes_ || parent->fully_covered_;
    const bool covered = parent_ok && intervals_cover(fields, offsets, end, parent ? parent->size_bytes_ : 0u);
    return ManagedLayout(target, kind, rule, end, alignment, std::move(offsets), std::move(references),
                         std::move(functions), covered);
}

ManagedLayout ManagedLayout::sized_block(LayoutTarget target, std::uint32_t size_bytes) {
    check_target(target);
    if (!size_bytes) {
        throw Failure{Error::BadImage, "Sized block requires a nonzero declared size"};
    }
    if (size_bytes > max_payload_bytes) {
        throw Failure{Error::LimitExceeded, "Sized block exceeds managed payload limit"};
    }
    return ManagedLayout(target, StorageKind::Value, LayoutRule::Sequential, size_bytes, 1, {}, {}, {}, false);
}

ManagedLayout ManagedLayout::fixed_vector(LayoutTarget target, const std::vector<const ManagedLayout*>& fields,
                                          std::uint32_t width) {
    const auto value = aggregate(target, fields);
    const std::uint32_t expected_count = width == 8 ? 1u : 2u;
    const std::uint32_t expected_part = width == 8 ? 8u : width / 2u;
    const bool supported_target = target.pointer_bytes == 8 ||
                                  (target.pointer_bytes == 4 && target.align64_bytes == 8 &&
                                   (width == 8 || width == 16));
    if (!supported_target || (width != 8 && width != 16 && width != 32 && width != 64) ||
        fields.size() != expected_count || value.size_bytes_ != width ||
        value.alignment_bytes_ != expected_part || !value.references_.empty() ||
        !value.functions_.empty() ||
        std::any_of(fields.begin(), fields.end(), [&](const ManagedLayout* field) {
            return field->size_bytes_ != expected_part || field->alignment_bytes_ != expected_part;
        })) {
        throw Failure{Error::Unsupported, "Unsupported intrinsic vector layout"};
    }
    const bool covered = intervals_cover(fields, value.fields_, width);
    return ManagedLayout(target, StorageKind::Value, LayoutRule::Sequential, width, width,
                         value.fields_, {}, {}, covered);
}

ManagedLayout ManagedLayout::inline_array(const ManagedLayout& element, std::uint32_t count) {
    if (element.kind_ == StorageKind::ObjectData) {
        throw Failure{Error::BadArgument, "An object payload cannot be inlined"};
    }
    if (!count) {
        throw Failure{Error::BadImage, "An inline array must have a positive length"};
    }
    if (count > max_payload_bytes / element.size_bytes_ ||
        element.references_.size() > max_references / count ||
        element.functions_.size() > max_references / count) {
        throw Failure{Error::LimitExceeded, "Inline array exceeds managed layout limits"};
    }
    std::vector<std::uint32_t> references;
    std::vector<std::uint32_t> functions;
    LayoutRule rule = LayoutRule::Sequential;
    if (!element.references_.empty()) {
        rule = LayoutRule::Auto;
        references.reserve(element.references_.size() * count);
        for (std::uint32_t index = 0; index < count; ++index) {
            const std::uint32_t offset = index * element.size_bytes_;
            for (const std::uint32_t root : element.references_) {
                references.push_back(offset + root);
            }
        }
    }
    if (!element.functions_.empty()) {
        functions.reserve(element.functions_.size() * count);
        for (std::uint32_t index = 0; index < count; ++index) {
            const std::uint32_t offset = index * element.size_bytes_;
            for (const std::uint32_t fn_off : element.functions_) {
                functions.push_back(offset + fn_off);
            }
        }
    }
    return ManagedLayout(element.target_, StorageKind::Value, rule, count * element.size_bytes_,
                         element.alignment_bytes_, {0}, std::move(references), std::move(functions),
                         element.fully_covered_);
}

ManagedLayout ManagedLayout::explicit_value(LayoutTarget target, const std::vector<const ManagedLayout*>& fields,
                                            const std::vector<std::uint32_t>& offsets, std::uint32_t pack,
                                            std::uint32_t declared_size) {
    check_target(target);
    if (fields.size() != offsets.size() || pack > 128 || (pack && (pack & (pack - 1)))) {
        throw Failure{Error::BadImage, "Invalid explicit offsets or packing"};
    }
    const Summary summary = check_fields(target, fields);
    if (summary.max_alignment > 8) {
        throw Failure{Error::Unsupported, "Over-aligned explicit value field"};
    }
    std::uint32_t alignment = std::min(summary.max_alignment, pack ? pack : 8u);
    if (summary.root_count || summary.function_count) {
        alignment = std::max(alignment, target.pointer_bytes);
    }
    if (declared_size > max_payload_bytes) {
        throw Failure{Error::LimitExceeded, "Explicit size exceeds managed payload limit"};
    }
    std::uint32_t end = std::max(1u, declared_size);
    std::vector<std::uint32_t> roots;
    roots.reserve(summary.root_count);
    std::vector<std::uint32_t> functions;
    functions.reserve(summary.function_count);
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const auto& field = *fields[i];
        if (offsets[i] > max_payload_bytes - field.size_bytes_) {
            throw Failure{Error::LimitExceeded, "Explicit field exceeds managed payload limit"};
        }
        end = std::max(end, offsets[i] + field.size_bytes_);
        for (const auto relative : field.references_) {
            const auto root = offsets[i] + relative;
            if (root % target.pointer_bytes) {
                throw Failure{Error::BadImage, "Misaligned explicit reference"};
            }
            roots.push_back(root);
        }
        for (const auto relative : field.functions_) {
            const auto fn_off = offsets[i] + relative;
            if (fn_off % target.pointer_bytes) {
                throw Failure{Error::BadImage, "Misaligned explicit function pointer"};
            }
            functions.push_back(fn_off);
        }
    }
    if (!roots.empty()) {
        // For each field, every intersecting reference must come from that
        // same field. Count intersections with two bounds, not a byte bitmap
        // or an unbounded pairwise comparison of overlapping fields.
        std::sort(roots.begin(), roots.end());
        if (std::adjacent_find(roots.begin(), roots.end()) != roots.end()) {
            throw Failure{Error::Unsupported, "Aliased explicit reference slots"};
        }
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const auto first = offsets[i] & ~(target.pointer_bytes - 1);
            const auto last = offsets[i] + fields[i]->size_bytes_;
            const auto begin = std::lower_bound(roots.begin(), roots.end(), first);
            const auto stop = std::lower_bound(begin, roots.end(), last);
            if (static_cast<std::size_t>(stop - begin) != fields[i]->references_.size()) {
                throw Failure{Error::BadImage, "Explicit field overlaps a reference"};
            }
        }
    }
    if (!functions.empty()) {
        // Enforce identical non-aliasing and non-overlap for 0x1b function
        // pointers so explicit unions cannot leak, forge, or cross-cast MethodIds.
        std::sort(functions.begin(), functions.end());
        if (std::adjacent_find(functions.begin(), functions.end()) != functions.end()) {
            throw Failure{Error::Unsupported, "Aliased explicit function pointer slots"};
        }
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const auto first = offsets[i] & ~(target.pointer_bytes - 1);
            const auto last = offsets[i] + fields[i]->size_bytes_;
            const auto begin = std::lower_bound(functions.begin(), functions.end(), first);
            const auto stop = std::lower_bound(begin, functions.end(), last);
            if (static_cast<std::size_t>(stop - begin) != fields[i]->functions_.size()) {
                throw Failure{Error::BadImage, "Explicit field overlaps a managed function pointer"};
            }
        }
    }
    if (!roots.empty() || !functions.empty()) {
        if (declared_size && alignment > target.pointer_bytes && end % alignment) {
            throw Failure{Error::Unsupported, "Unaligned explicit value stride with references"};
        }
        end = align_payload(end, alignment);
    } else if (!declared_size) {
        end = align_payload(end, alignment);
    }
    const bool covered = intervals_cover(fields, offsets, end);
    return ManagedLayout(target, StorageKind::Value, LayoutRule::Explicit, end, alignment,
                         offsets, std::move(roots), std::move(functions), covered);
}

ManagedLayout ManagedLayout::derived_class(const ManagedLayout& parent,
                                           const std::vector<const ManagedLayout*>& fields) {
    return derived_class(parent, fields, LayoutRule::Auto, 0);
}

ManagedLayout ManagedLayout::derived_class(const ManagedLayout& parent,
                                           const std::vector<const ManagedLayout*>& fields,
                                           LayoutRule rule, std::uint32_t pack) {
    if (parent.kind_ != StorageKind::ObjectData) {
        throw Failure{Error::BadArgument, "Expected a class payload"};
    }
    return place(parent.target_, fields, rule, pack, StorageKind::ObjectData, &parent);
}

std::uint32_t ManagedLayout::array_bytes(std::uint32_t count, std::uint32_t limit_bytes) const {
    if (kind_ == StorageKind::ObjectData) {
        throw Failure{Error::BadArgument, "An object payload is not an array element"};
    }
    if (size_bytes_ > UINT16_MAX) {
        throw Failure{Error::Unsupported, "Array element stride exceeds supported range"};
    }
    if (count > INT32_MAX || count > limit_bytes / size_bytes_) {
        throw Failure{Error::LimitExceeded, "Managed array exceeds element area limit"};
    }
    return count * size_bytes_;
}

}  // namespace novaclr::types
