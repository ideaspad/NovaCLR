#ifndef NOVACLR_IL_BORROW_H
#define NOVACLR_IL_BORROW_H

#include "il/decode.h"
#include "il/verify.h"

#include <cstdint>
#include <vector>

namespace novaclr::il {

// Argument numbers include the instance receiver. A set describes possible
// origins, never uniqueness, alias disjointness, or a definite assignment.
// The caller retains each original owner, range and access restriction.
struct ReturnOrigins {
    std::uint64_t arguments = 0; // Incoming managed pointers.
    std::uint64_t values = 0;    // Borrow-bearing stack values passed by value.
    std::uint64_t objects = 0;   // Interior addresses of reference arguments.
    std::uint64_t embedded = 0;  // Managed pointers extracted from argument values.
    bool readonly = false;
    std::uint64_t indirect = 0;  // Pointer fields read through byref arguments.
    bool heap_object = false;    // Actual reference loaded from another object.
    bool empty_value = false;    // Zero-initialized payload.
    bool null_location = false;  // May be an explicitly certified null address.
    // Subset of arguments whose null value can itself reach a normal
    // return. A field projection retains its owner but clears this bit.
    std::uint64_t null_aliases = 0;
    std::uint32_t readonly_owner = 0;

    bool operator==(const ReturnOrigins& other) const noexcept {
        return arguments == other.arguments && values == other.values && objects == other.objects &&
               embedded == other.embedded && readonly == other.readonly && indirect == other.indirect &&
               heap_object == other.heap_object && empty_value == other.empty_value &&
               null_location == other.null_location && null_aliases == other.null_aliases &&
               readonly_owner == other.readonly_owner;
    }
};

// A plan-local dependency, never an assumption about a pending callee.
// A candidate with a missing target may discover edges but cannot supply
// origins, be executed, or leave the planner.
struct BorrowReview {
    const ReturnOrigins* (*lookup)(void*, const ir::ManagedBinding&, const Decoded&, std::uint32_t source);
    std::uint32_t& remaining;
    ReturnOrigins origins{};
    std::uint32_t missing = 0;
    std::uint32_t offset = 0;
    std::uint32_t token = 0;
};

// True for closed, acyclic value constructors whose only possible
// sources of managed addresses are caller arguments. Validate types and
// the full implementation separately. Does not imply whole assignment.
bool copies_constructor_inputs(const std::vector<Decoded>& code, std::uint32_t parameters,
                               std::uint32_t& remaining);

// Run after structural checking and before caller-fact-based branch pruning.
// Optional closed_branches entries (-1 unknown, 0 never taken, 1 always taken)
// come solely from caller-independent closed-instantiation proofs and must be
// re-confirmed by the executable verification pass. This is an additional
// lifetime check, not a replacement for signature, target, assignment, stack,
// access or exception verification.
ReturnOrigins verify_borrow_return(const VerifyInput& input, const std::vector<Decoded>& code,
                                   BorrowReview* review = nullptr,
                                   const std::vector<std::int8_t>* closed_branches = nullptr);

}  // namespace novaclr::il

#endif
