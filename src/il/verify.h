#ifndef NOVACLR_IL_VERIFY_H
#define NOVACLR_IL_VERIFY_H

#include "base/kernel.h"
#include "ir/checked.h"

namespace novaclr::il {

struct WriteSummary;
struct WriteField;
struct BorrowReview;

// Resolved against the declaring method's context. The binder checks
// static membership, all-i32 arguments/fields and an i32 or void result.
struct Binding {
    std::uint32_t id;
    std::uint32_t argument_count = 0;
    bool returns_value = true;
};

using Bind = Binding (*)(void* context, ir::Op op, std::uint32_t token, std::uint32_t il_offset);

// Extra origin and access guarantees. No service or dereference rights.
enum class BorrowOperation : std::uint8_t {
    Unknown, ReadonlyInterior, Offset, NullLocation, ReadonlyAggregate,
    ReadonlyValueReceiver, IndexedRead
};

struct ManagedInput {
    // Instance receiver, if present, is argument zero.
    std::vector<ir::ValueType> arguments;
    std::vector<ir::ValueType> locals;
    ir::ValueType result;
    ir::ManagedBinding (*bind)(void*, ir::ManagedOp, std::uint32_t token, std::uint32_t il_offset) = nullptr;
    bool (*compatible)(void*, ir::ValueType actual, ir::ValueType expected) = nullptr;
    ir::ValueType (*describe)(void*, std::uint32_t type) = nullptr;
    ir::ValueType (*element)(void*, std::uint32_t type) = nullptr;
    std::vector<ir::ExceptionRegion> regions;
    std::uint32_t exception_type = 0; // Filter and filtered-handler implicit object.
    std::uint32_t (*constrained)(void*, std::uint32_t token, std::uint32_t il_offset) = nullptr;
    std::vector<ir::Fact> argument_facts; // Empty means unconstrained.
    ir::Fact (*fold_call)(void*, const ir::ManagedBinding&, const ir::Fact* arguments,
                          std::uint32_t count) = nullptr;
    // Strictly caller-fact-independent, closed-instantiation call folder used
    // only to prove dead branches before borrow-return verification.
    ir::Fact (*fold_closed_call)(void*, const ir::ManagedBinding&, const ir::Fact* arguments,
                                 std::uint32_t count) = nullptr;
    // The pre-folding pass must be able to check the signature even when
    // execution would need a service or entry which has not been generated.
    ir::ManagedBinding (*bind_signature)(void*, ir::ManagedOp, std::uint32_t token,
                                         std::uint32_t il_offset) = nullptr;
    bool checking_signatures = false; // Internal pass state. Never enables emission.
    void* field_context = nullptr;
    // Optional plan-local field analysis. Facts are owned by this work
    // item, never borrowed across callbacks. Unknown means no refinement.
    ir::Fact (*field_step)(void*, ir::ManagedOp, const ir::ManagedBinding&, ir::Fact*,
                           std::uint32_t count, std::uint32_t pop) = nullptr;
    std::uint32_t (*primitive)(void*, std::uint8_t element) = nullptr;
    // Planner attests exact framework identity, field and incoming lifetime.
    // The verifier still requires a direct byref field read on a value argument.
    bool returns_borrowed_field = false;
    ir::ManagedBinding (*bind_static_virtual)(void*, std::uint32_t token, std::uint32_t constraint_token,
                                              std::uint32_t il_offset, bool checking_signatures) = nullptr;
    ir::Fact (*maybe_array)(void*, ir::ValueType value) = nullptr;
    // Planner attests preservation of argument zero's owner and bounds.
    bool returns_borrowed_argument = false;
    // A trusted method and its destination constructor must be approved
    // together. The verifier additionally checks size and immediate use.
    ir::ValueType (*local_allocation)(void*, std::uint32_t il_offset) = nullptr;
    std::uint32_t (*local_allocation_width)(void*, std::uint32_t il_offset) = nullptr;
    // Exact receiver and field, immutable borrow and all uses certified by the planner.
    bool returns_readonly_field_address = false;
    // Authenticated indexer over a readonly, caller-owned span.
    bool returns_indexed_borrow = false;
    // A fixed local buffer passed to a bounded producer, then read only
    // by a factory on the producer's positive-result branch. The planner
    // authenticates both call targets and the complete wrapper body.
    std::uint32_t local_buffer_elements = 0;
    // Planner authenticates the complete unsigned length guard and the
    // only consuming span constructor. Verify element width and local flow.
    bool guarded_stack_span = false;
    // Resolved integral storage, including enum underlying types. Zero
    // denotes a non-integral type, never a guessed native word.
    std::uint8_t (*integer_element)(void*, std::uint32_t type) = nullptr;
    // The binder must attest calling convention, implementation and
    // assembly identity before a direct call can replace its caller.
    bool (*can_transfer)(void*, std::uint32_t method) = nullptr;
    bool vararg_method = false;
    std::uint32_t argument_handle_type = 0;
    std::uint32_t argument_iterator_type = 0;
    bool returns_typed_reference = false; // Authenticated active-frame producer only.
    std::uint32_t (*storage_size)(void*, std::uint32_t type) = nullptr;
    // Plan-local, borrowed only during transfer of this exact direct call.
    const WriteSummary* (*write_summary)(void*, const ir::ManagedBinding&,
                                         std::uint32_t il_offset) = nullptr;
    // False only for explicitly unmigrated bindings. Once selected, an
    // unknown summary never falls back to writes_last_argument.
    bool (*uses_write_summary)(void*, const ir::ManagedBinding&) = nullptr;
    bool verify_borrow_return = false;
    bool exclusive_owner = false;
    // Restricted address-to-address service. The adapter proves the target,
    // permitted consumers, view layout and preservation of read-only access.
    bool (*returns_borrowed_view)(void*, const ir::ManagedBinding&,
                                  std::uint32_t offset) = nullptr;
    // A nonvirtual instance invoked with callvirt has a fixed target but
    // must still check the receiver after evaluating the arguments.
    bool (*fixed_instance_call)(void*, const ir::ManagedBinding&) = nullptr;
    // Closed class ancestry only. Zero means no proven common reference.
    std::uint32_t (*common_reference)(void*, std::uint32_t left, std::uint32_t right) = nullptr;
    // A checked constructor may preserve the supplied borrow in its result.
    bool (*borrow_constructor)(void*, const ir::ManagedBinding&, std::uint32_t offset) = nullptr;
    // Reuses the same closed leaf numbering as callee write summaries.
    WriteField (*project_local_field)(void*, std::uint32_t field,
                                      std::uint32_t owner) = nullptr;
    // A direct value constructor receives an ordinary managed address
    // at position zero. Identity alone never proves initialization.
    bool (*fixed_value_constructor)(void*, const ir::ManagedBinding&) = nullptr;
    BorrowOperation (*borrow_operation)(void*, const ir::ManagedBinding&, std::uint32_t offset) = nullptr;
    // Authenticated read-only static RVA field address source (FieldId, never a MethodId).
    bool (*readonly_static_field)(void*, const ir::ManagedBinding&, std::uint32_t offset) = nullptr;
    // Only the owner of an unpublished plan can register this condition.
    // It must check every final virtual target before exposing the plan.
    bool (*require_virtual_writes)(void*, const ir::ManagedBinding&, std::uint32_t offset,
                                     bool signatures) = nullptr;
    // Closed constrained virtual call read-only receiver condition; the
    // planner proves every final dispatch target before publishing the plan.
    bool (*readonly_constrained)(void*, const ir::ManagedBinding&, std::uint32_t offset,
                                 bool signatures) = nullptr;
    // Register a padded value type whose unproven padding bytes left local
    // field tracking; the planner must reject any raw-byte operation on it.
    void (*forbid_raw_bytes)(void*, std::uint32_t type, std::uint32_t il_offset) = nullptr;
    // Closed IsByRefLike query; enables ECMA-335 Augments box <byref-like>; brfalse/brtrue.
    bool (*is_byref_like)(void*, std::uint32_t type) = nullptr;
    // Authenticated PinnedStringView checked-pointer hooks.
    bool returns_checked_pointer = false;
    bool (*checked_pointer_arithmetic)(void*, std::uint32_t il_offset, bool scale) = nullptr;
    ir::ValueType (*checked_pointer_convert)(void*, std::uint32_t il_offset,
                                             ir::ValueType source) = nullptr;
    ir::ValueType (*checked_pointer_load)(void*, std::uint32_t il_offset,
                                          ir::ValueType source, std::uint8_t element) = nullptr;
    bool returns_readonly_aggregate = false;
    bool returns_readonly_span_reference = false;
    // Authenticated scoped local-alloc buffer element count (0 if none).
    std::uint32_t (*scoped_local_elements)(void*, std::uint32_t il_offset) = nullptr;
};

// Caller verifies a static signature, only i32 parameters/locals and no EH.
// The IL view is borrowed for this call only.
struct VerifyInput {
    Bytes il;
    std::uint32_t argument_count, local_count, max_stack;
    bool init_locals;
    bool returns_value = true;
    void* context = nullptr;
    Bind bind = nullptr;
    const ManagedInput* managed = nullptr; // Uses context above, borrowed during verification.
};

// A graph builder may hold a candidate while a direct callee is still
// pending. With no review, every return must be proved immediately.
ir::CheckedMethod verify(VerifyInput input, BorrowReview* review = nullptr);

}  // namespace novaclr::il

#endif
