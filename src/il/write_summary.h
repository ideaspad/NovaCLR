#ifndef NOVACLR_IL_WRITE_SUMMARY_H
#define NOVACLR_IL_WRITE_SUMMARY_H

#include "base/kernel.h"
#include "ir/checked.h"

#include <cstdint>
#include <vector>

namespace novaclr::il {

// Position zero is this on instance methods. A nonzero referent denotes
// one closed byref target in the current plan's type table.
struct WriteArgument {
    std::uint32_t referent = 0;
    std::uint8_t element = 0;
};

// Populated only for a verified, disjoint field decomposition. Bits are
// ordinals of the same closed referent throughout this plan. A helper
// may establish a proper subset, never standalone permission to read all.
struct FieldCoverage {
    std::uint32_t count = 0;
    std::uint64_t required = 0;
    std::uint64_t possible = 0;
    std::uint64_t guaranteed = 0;
    bool padded = false; // Full logical coverage need not cover all bytes.

    std::uint64_t mask() const noexcept {
        return count && count <= 64 ? UINT64_MAX >> (64 - count) : 0;
    }
};

struct WriteEffect {
    bool read_before_write = true;
    bool must_write_normal = false;
    bool may_write = true;
    bool may_escape = true;
    std::uint32_t referent = 0;
    FieldCoverage fields{};

    bool consistent() const noexcept {
        const auto used = fields.required | fields.possible | fields.guaranteed;
        if (!fields.count) return !used && !fields.padded && (!must_write_normal || may_write);
        if (fields.padded && fields.count == 64) return false;
        const auto mask = fields.mask();
        return referent && mask && !(used & ~mask) &&
               !(fields.guaranteed & ~fields.possible) &&
               (fields.required != 0) == read_before_write &&
               (fields.possible != 0) == may_write &&
               (must_write_normal ? fields.guaranteed == mask
                                  : fields.padded || fields.guaranteed != mask);
    }
};

struct WriteSummary {
    bool complete = false;
    bool reach_normal = true;
    bool returns_value = false;
    std::vector<WriteEffect> arguments;
    bool may_throw = true;
    bool may_call = true;

    bool permits(std::uint32_t index) const noexcept {
        if (!complete || !reach_normal || index >= arguments.size()) return false;
        const auto& arg = arguments[index];
        return arg.referent && arg.consistent() && arg.may_write && arg.must_write_normal &&
               !arg.read_before_write && !arg.may_escape;
    }

    // True when every logical field (or all physical bytes) is written on
    // every normal exit with no read-before-write or escape. Does not grant
    // native whole-block read permission on padding bytes when padded.
    bool permits_fields(std::uint32_t index) const noexcept {
        if (!complete || !reach_normal || index >= arguments.size()) return false;
        const auto& arg = arguments[index];
        return arg.referent && arg.consistent() && arg.may_write && !arg.read_before_write &&
               !arg.may_escape &&
               (arg.must_write_normal || (arg.fields.count && arg.fields.guaranteed == arg.fields.mask()));
    }

    // True when argument `index` is a closed byref that is neither written nor
    // escaped on any reachable normal or exceptional path.
    bool is_readonly(std::uint32_t index) const noexcept {
        if (!complete || index >= arguments.size()) return false;
        const auto& arg = arguments[index];
        return arg.referent && arg.consistent() && !arg.may_write && !arg.may_escape;
    }
};

// Fields are disjoint pieces of a closed storage layout. A zero count
// rejects the access. With no byref receiver only plain access is needed.
struct WriteField {
    std::uint32_t ordinal = 0; // first leaf of this field
    std::uint32_t count = 0;   // leaves of the declaring value
    std::uint32_t span = 1;    // leaves selected by this field
    std::uint32_t value = 0;   // closed field type, for address projections
    std::uint8_t element = 0;
    bool padded = false;       // declaring value has padding
    bool carries_borrow = false; // field value is a byref or byref-like type with borrows

    std::uint64_t mask() const noexcept {
        if (!span || count > 64 || ordinal >= count || span > count - ordinal) return 0;
        return (UINT64_MAX >> (64 - span)) << ordinal;
    }
};

// Ordered actual arguments, including any implicit receiver. One means
// the value carries a reference to an observed region in the caller.
using WriteSources = std::vector<std::uint8_t>;

struct PlainCall {
    bool valid = false;
    std::uint32_t count = 0;
    bool returns_value = false;
    bool non_escaping_args = false; // No parameter can capture another argument's borrow.
    bool returns_borrow = false;    // Result is a byref or byref-like type.
};

// One plan-local analysis. Callback summaries remain valid during the
// transfer. An unresolved target, recursion in progress or dynamic call
// cannot provide a write witness. Normal CLI verification remains required.
struct WriteInput {
    Bytes il{};
    std::vector<WriteArgument> arguments;
    std::uint32_t local_count = 0;
    std::uint32_t max_stack = 0;
    bool returns_value = false;
    bool has_eh = false;
    std::vector<ir::ExceptionRegion> regions; // Same closed operands as the typed verifier.
    void* context = nullptr;
    std::uint32_t (*resolve_type)(void*, std::uint32_t token) = nullptr;
    const WriteSummary* (*resolve_call)(void*, std::uint32_t token, std::uint32_t offset) = nullptr;
    const WriteSummary* (*resolve_forward)(void*, std::uint32_t token, std::uint32_t offset,
                                           bool virtual_call, const WriteSources& sources) = nullptr;
    // Certified same-region readonly byref reinterpretation (e.g., AsROImpl)
    // with identical unpadded leaf count and byte correspondence. Returns the
    // closed target referent TypeId (> 0) or 0 if not an approved view.
    std::uint32_t (*resolve_byref_view)(void*, std::uint32_t token, std::uint32_t offset,
                                        std::uint32_t source_referent) = nullptr;
    void* access = nullptr;
    WriteField (*field)(void*, std::uint32_t token, std::uint32_t referent) = nullptr;
    PlainCall (*plain_call)(void*, std::uint32_t token, bool constructor) = nullptr;
    std::uint8_t (*storage_element)(void*, std::uint32_t type) = nullptr;
};

WriteSummary summarize_writes(const WriteInput& input, std::uint32_t& remaining);

}  // namespace novaclr::il

#endif
