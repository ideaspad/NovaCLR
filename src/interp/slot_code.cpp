#include "slot_code.h"

#include "base/kernel.h"

#include <cstddef>

namespace novaclr::interp {
namespace {

using ir::Op;
using std::uint32_t;
using std::uint64_t;

constexpr uint32_t wide_flag = 0x8000;
constexpr uint32_t pool_opcode = 0x7fff;
constexpr uint64_t dynamic_selector = UINT64_C(0x100000000);
static_assert(static_cast<uint32_t>(Op::Managed) < pool_opcode);

[[noreturn]] void reject(const char* reason, uint32_t il) {
    throw Failure{Error::InternalError, reason, unknown_offset, il};
}

bool is_branch(Op op) {
    return (op >= Op::Br && op <= Op::BltUn) || op == Op::Bge64 || op == Op::Bgt64 ||
           op == Op::Ble64 || op == Op::Blt64 || ir::floating_branch(op);
}

uint32_t extend_short(uint32_t bits) {
    return (bits & 0x8000u) ? bits | 0xffff0000u : bits;
}

bool is_pooled(const ir::Instruction& ins) {
    return ins.op == Op::ConstI32 && extend_short(ins.y & UINT16_MAX) != ins.y;
}

void check_permission(ir::ValueType type, uint32_t il) {
    if (type.readonly_byref && (type.kind != ir::Kind::ByRef || !type.type)) {
        reject("readonly permission requires a typed managed address", il);
    }
}

bool needs_root(ir::Kind kind) {
    using K = ir::Kind;
    return kind == K::Ref || kind == K::ByRef || kind == K::Value || kind == K::TypedRef;
}

// Every local with side storage is scanned at every managed stop, even
// before its first complete assignment. A missed local would be cleared by
// the VM on entry to a filter, cleanup or intervening call. The root list is
// already sorted and unique, so check the count and each local in one pass.
void check_local_roots(const SlotCode& code, const ir::ManagedSite& site, uint32_t expected) {
    uint32_t count = 0;
    for (const auto& root : site.roots) {
        if (root.slot < code.argument_count) {
            continue;
        }
        const auto index = root.slot - code.argument_count;
        if (index >= code.local_count) {
            break;
        }
        if (!(root.value == code.locals[index])) {
            reject("local root type differs from frame", site.il_offset);
        }
        ++count;
    }
    if (count != expected) {
        reject("missing managed local root", site.il_offset);
    }
}

// Match the actual pre-call input window, including a possible receiver.
// The verifier owns reference assignability. Its actual reference may be
// null or more specific, while value and byref identities must match.
void check_call_roots(const ir::ManagedSite& site) {
    using M = ir::ManagedOp;
    using K = ir::Kind;
    const auto& binding = site.binding;
    const auto value_receiver = [](K kind) {
        return kind == K::Value || kind == K::I32 || kind == K::I64 ||
               kind == K::NativeInt || kind == K::F32 || kind == K::F64;
    };
    const bool direct_readonly =
        site.op == M::Call && !binding.constrained_type && value_receiver(binding.owner.kind);
    const bool constrained_readonly =
        site.op == M::CallVirt && binding.constrained_type != 0 &&
        (binding.owner.kind == K::Ref || value_receiver(binding.owner.kind));
    if (binding.readonly_receiver &&
        (!(direct_readonly || constrained_readonly) || !binding.symbol || !binding.owner.type ||
         binding.service || binding.constructor ||
         binding.delegate || binding.function || binding.host_callback ||
         binding.argument_frame || binding.returns_typed_reference ||
         binding.writes_last_argument || binding.writes_receiver ||
         binding.transfer != ir::CallTransfer::Normal ||
         binding.vararg_start != UINT32_MAX)) {
        reject("invalid readonly receiver call", site.il_offset);
    }
    if (site.op != M::Call && site.op != M::CallVirt && site.op != M::InvokeDelegate &&
        site.op != M::CallIndirect && site.op != M::NewObject) {
        return;
    }
    // A projected VM service may replace an entire CLI call edge. The
    // call driver authenticates its specific operand and root contract
    // before publication, including its unsupported-service diagnostics.
    if (binding.service) {
        return;
    }
    const bool indirect = site.op == M::CallIndirect;
    if (indirect) {
        const bool typed_sig = binding.owner.kind == K::Function && binding.owner.type != 0 &&
                               !binding.owner.readonly_byref && !binding.symbol;
        const bool legacy_id = binding.owner.kind == K::Void && !binding.owner.type &&
                               !binding.owner.readonly_byref && binding.symbol != 0;
        if (!(typed_sig || legacy_id) || binding.constructor || binding.constrained_type ||
            binding.delegate || binding.function || binding.host_callback ||
            binding.argument_frame || binding.returns_typed_reference ||
            binding.writes_last_argument || binding.writes_receiver ||
            binding.readonly_receiver || binding.unaligned || binding.readonly_element ||
            binding.readonly_field || binding.transfer != ir::CallTransfer::Normal ||
            binding.vararg_start != UINT32_MAX) {
            reject("invalid indirect call binding", site.il_offset);
        }
    }
    const bool receiver = !indirect && site.op != M::NewObject && binding.owner.kind != K::Void;
    const uint32_t extra = receiver || indirect ? 1u : 0u;
    if (site.count < extra || binding.parameters.size() != site.count - extra) {
        reject("invalid managed argument window", site.il_offset);
    }
    auto live = site.roots.begin();
    const auto end = site.roots.end();
    while (live != end && live->slot < site.source) {
        ++live;
    }
    uint32_t slot = site.source;
    const auto check = [&](ir::ValueType expected) {
        const bool present = live != end && live->slot == slot;
        if (present != needs_root(expected.kind) ||
            (present && (live->value.kind != expected.kind ||
                         (expected.kind != K::Ref && live->value.type != expected.type) ||
                         (live->value.readonly_byref && !expected.readonly_byref)))) {
            reject("invalid managed argument root", site.il_offset);
        }
        if (present) {
            ++live;
        }
        ++slot;
    };
    if (receiver) {
        if (binding.constrained_type) {
            check({K::ByRef, binding.constrained_type, binding.readonly_receiver});
        } else if (binding.owner.kind == K::Ref || binding.owner.kind == K::ByRef) {
            check(binding.owner);
        } else {
            check({K::ByRef, binding.owner.type, binding.readonly_receiver});
        }
    }
    for (const auto parameter : binding.parameters) {
        check(parameter);
    }
    if (indirect && live != end && live->slot == slot) {
        reject("function id cannot be a root", site.il_offset);
    }
}

void check_value_root(const ir::ValueType* actual, ir::ValueType expected, uint32_t il) {
    using K = ir::Kind;
    const bool present = actual != nullptr;
    if (present != needs_root(expected.kind) ||
        (present && (actual->kind != expected.kind ||
                     (expected.kind != K::Ref && actual->type != expected.type) ||
                     (actual->readonly_byref && !expected.readonly_byref)))) {
        reject("invalid managed value root", il);
    }
}

void check_memory(const ir::ManagedSite& site, const ir::ValueType* const inputs[3]) {
    using M = ir::ManagedOp;
    using K = ir::Kind;
    const auto op = site.op;
    const auto& binding = site.binding;
    const auto alignment = binding.unaligned;
    const bool block = op == M::CopyBlock || op == M::InitBlock;
    const bool indirect = op == M::LoadIndirect || op == M::StoreIndirect;
    const bool field = op == M::LoadField || op == M::StoreField;
    if (alignment && (!(block || indirect || field) ||
                      (alignment != 1 && alignment != 2 && alignment != 4))) {
        reject("invalid unaligned memory site", site.il_offset);
    }
    if (op == M::ElementAddress) {
        if (site.count != 2 || site.source != site.destination ||
            site.result.kind != K::ByRef || !site.result.type ||
            site.result.type != binding.value.type ||
            site.result.readonly_byref != binding.readonly_element) {
            reject("invalid array element address", site.il_offset);
        }
    } else if (binding.readonly_element) {
        reject("readonly prefix on unrelated site", site.il_offset);
    }
    const auto* first = inputs[0];
    if ((indirect || op == M::InitObject) &&
        (!first || first->kind != K::ByRef || !first->type || first->type != binding.value.type)) {
        reject("missing or mismatched indirect address root", site.il_offset);
    }
    if (op == M::StoreIndirect) {
        check_value_root(inputs[1], binding.value, site.il_offset);
    }
    if ((op == M::LoadElement || op == M::StoreElement || op == M::ElementAddress) &&
        (!first || first->kind != K::Ref || inputs[1])) {
        reject("invalid array or index root", site.il_offset);
    }
    if (op == M::StoreElement) {
        check_value_root(inputs[2], binding.value, site.il_offset);
    }
    if (binding.readonly_field &&
        (op != M::FieldAddress || binding.service || !site.result.readonly_byref)) {
        reject("invalid readonly field address", site.il_offset);
    }
    if (op == M::FieldAddress) {
        const bool owner_ok = binding.owner.type &&
            (binding.owner.kind == K::Ref
                ? (first && first->kind == K::Ref)
                : (binding.owner.kind != K::Void && binding.owner.kind != K::ByRef &&
                   first && first->kind == K::ByRef && first->type == binding.owner.type));
        if ((!binding.service && !binding.symbol) || site.count != 1 || site.source != site.destination ||
            binding.value.kind == K::Void || binding.value.kind == K::ByRef || !binding.value.type ||
            site.result.kind != K::ByRef || site.result.type != binding.value.type || !owner_ok) {
            reject("invalid field address site", site.il_offset);
        }
    }
    if (field && !binding.service) {
        const bool store = op == M::StoreField;
        const bool owner_ok = binding.owner.type &&
            (binding.owner.kind == K::Ref
                ? (first && first->kind == K::Ref)
                : (binding.owner.kind != K::Void && binding.owner.kind != K::ByRef && first &&
                   ((first->kind == K::ByRef && first->type == binding.owner.type) ||
                    (!store && first->kind == K::Value && first->type == binding.owner.type))));
        if (!binding.symbol || binding.value.kind == K::Void || !binding.value.type ||
            site.count != (store ? 2u : 1u) ||
            (store ? (site.result.kind != K::Void || site.destination != 0)
                   : (site.source != site.destination || !(site.result == binding.value))) ||
            !owner_ok) {
            reject("invalid instance field access", site.il_offset);
        }
        if (store) {
            check_value_root(inputs[1], binding.value, site.il_offset);
        }
    }
    if (op == M::Copy) {
        if (site.count != 1 || site.result.kind == K::Void || binding.service) {
            reject("invalid managed copy site", site.il_offset);
        }
        check_value_root(first, site.result, site.il_offset);
    }
    if (op == M::AddressNull || op == M::AddressCast) {
        if (binding.service || site.count != 1 ||
            (op == M::AddressNull && site.source != site.destination) ||
            site.result.kind != K::ByRef || !site.result.type ||
            (op == M::AddressNull ? first != nullptr
                                  : (!first || first->kind != K::ByRef || !first->type))) {
            reject("invalid checked address conversion", site.il_offset);
        }
    }
    if (op == M::AddressScale) {
        if (binding.service || site.count != 2 || site.source != site.destination ||
            site.result.kind != K::NativeInt || first || inputs[1]) {
            reject("invalid checked address scale", site.il_offset);
        }
    }
    if (op == M::AddressAdd || op == M::AddressSub) {
        if (binding.service || site.count != 2 || site.source != site.destination ||
            site.result.kind != K::ByRef || !site.result.type ||
            (binding.value.kind != K::I32 && binding.value.kind != K::NativeInt) ||
            !first || first->kind != K::ByRef || first->type != site.result.type || inputs[1]) {
            reject("invalid checked address offset", site.il_offset);
        }
    }
    if (op == M::AddressLoad) {
        ir::ManagedBinding expected{};
        expected.owner = binding.owner;
        expected.value = binding.value;
        if (!(binding == expected) || site.count != 1 || site.source != site.destination ||
            !first || first->kind != K::ByRef || !first->type || !first->readonly_byref ||
            !(binding.owner == *first) ||
            !binding.value.type || binding.value.readonly_byref ||
            binding.value.type != first->type ||
            (binding.value.kind != K::I32 && binding.value.kind != K::I64) ||
            !site.result.type || site.result.readonly_byref ||
            (site.result.kind != K::I32 && site.result.kind != K::I64)) {
            reject("invalid checked address load", site.il_offset);
        }
    }
    if (op == M::LocalAlloc) {
        if (!(binding == ir::ManagedBinding{}) || site.count != 1 || site.source != site.destination ||
            site.result.kind != K::ByRef || !site.result.type || site.result.readonly_byref ||
            first) {
            reject("invalid local allocation site", site.il_offset);
        }
    }
    if (first && first->readonly_byref &&
        (op == M::StoreIndirect || op == M::InitObject || op == M::StoreField ||
         ((op == M::FieldAddress || op == M::Copy || op == M::AddressCast ||
           op == M::AddressAdd || op == M::AddressSub) && !site.result.readonly_byref))) {
        reject("invalid use of readonly address", site.il_offset);
    }
    if (!block && op != M::CopyObject) {
        return;
    }
    const auto* second = inputs[1];
    const auto value = binding.value;
    if (site.result.kind != K::Void || site.count != (block ? 3u : 2u) ||
        binding.service || !binding.parameters.empty() ||
        !first || first->kind != K::ByRef || !first->type || first->readonly_byref ||
        (op == M::InitBlock ? second != nullptr :
            (!second || second->kind != K::ByRef || !second->type))) {
        reject("invalid block copy or fill", site.il_offset);
    }
    if (block) {
        if (binding.symbol || inputs[2] || (value.kind != K::I32 && value.kind != K::NativeInt)) {
            reject("invalid byte count binding", site.il_offset);
        }
    } else if (!binding.symbol || binding.symbol != value.type ||
               value.kind == K::Void || value.kind == K::ByRef ||
               first->type != value.type || second->type != value.type) {
        reject("invalid typed object copy", site.il_offset);
    }
}

void check_typed(const ir::ManagedSite& site, const ir::ValueType* first) {
    using M = ir::ManagedOp;
    using K = ir::Kind;
    const auto& binding = site.binding;
    if (binding.returns_typed_reference ||
        ((site.op == M::Call || site.op == M::CallVirt) && site.result.kind == K::TypedRef)) {
        if (site.op != M::Call || !binding.returns_typed_reference || !binding.argument_frame ||
            binding.owner.kind != K::Value || binding.value.kind != K::TypedRef ||
            !binding.value.type || !(binding.value == site.result)) {
            reject("invalid typed reference producer", site.il_offset);
        }
    }
    if (binding.nonzero_result &&
        (!binding.argument_frame || (site.op != M::Call && site.op != M::LoadField) ||
         (site.result.kind != K::I32 && site.result.kind != K::NativeInt))) {
        reject("invalid nonzero result proof", site.il_offset);
    }
    if (binding.vararg_start != UINT32_MAX) {
        if (site.op != M::Call || !binding.symbol || binding.owner.kind != K::Void ||
            binding.constructor || binding.constrained_type || binding.service ||
            binding.argument_frame || binding.returns_typed_reference ||
            binding.vararg_start > site.count || binding.parameters.size() != site.count ||
            site.result.kind != K::I32 || !site.result.type || !(binding.value == site.result) ||
            site.source != site.destination) {
            reject("invalid variable argument call", site.il_offset);
        }
        for (const auto type : binding.parameters) {
            if (!(type == site.result)) {
                reject("invalid variable argument parameter", site.il_offset);
            }
        }
    }
    if (site.op != M::MkRefAny && site.op != M::RefAnyVal &&
        site.op != M::RefAnyType && site.op != M::Arglist) {
        return;
    }
    ir::ManagedBinding expected{};
    expected.owner = binding.owner;
    expected.value = site.result;
    expected.symbol = binding.symbol;
    if (!(binding == expected) || !site.result.type) {
        reject("invalid typed instruction binding", site.il_offset);
    }
    if (site.op == M::Arglist) {
        if (binding.symbol || !(binding.owner == ir::ValueType{}) || site.result.kind != K::Value ||
            site.count || site.source) {
            reject("invalid argument list producer", site.il_offset);
        }
        return;
    }
    if (site.count != 1 || site.source != site.destination || !first || !first->type ||
        !(*first == binding.owner) || first->readonly_byref || site.result.readonly_byref ||
        first->type == site.result.type) {
        reject("invalid typed reference operands", site.il_offset);
    }
    if (site.op == M::MkRefAny) {
        if (first->kind != K::ByRef || first->type != binding.symbol || site.result.kind != K::TypedRef) {
            reject("invalid typed reference construction", site.il_offset);
        }
    } else if (first->kind != K::TypedRef ||
               (site.op == M::RefAnyVal
                   ? site.result.kind != K::ByRef || site.result.type != binding.symbol
                   : site.result.kind != K::Value || binding.symbol)) {
        reject("invalid typed reference extraction", site.il_offset);
    }
}

void check_site(const ir::ManagedSite& site, const ir::Instruction& ins, uint32_t slots) {
    if (site.il_offset != ins.il_offset || site.source != ins.x || site.count != ins.z ||
        site.source > slots || site.count > slots - site.source ||
        (site.result.kind == ir::Kind::Void ? site.destination != 0 : site.destination >= slots)) {
        reject("invalid managed site operands", ins.il_offset);
    }
    if (!site.input_facts.empty() &&
        (site.input_facts.size() != site.count ||
         (site.op != ir::ManagedOp::Call && site.op != ir::ManagedOp::CallVirt &&
          site.op != ir::ManagedOp::NewObject && site.op != ir::ManagedOp::NewDelegate &&
          site.op != ir::ManagedOp::InvokeDelegate && site.op != ir::ManagedOp::LoadVirtualFunction))) {
        reject("invalid managed call facts", ins.il_offset);
    }
    if (site.op == ir::ManagedOp::Numeric) {
        // Only the source type and the checked numeric selector are valid
        // here. Neither a raw IL opcode nor a VM service can select behavior.
        ir::ManagedBinding numeric{};
        numeric.value = site.binding.value;
        numeric.numeric = site.binding.numeric;
        const auto result = ir::numeric_result(numeric.numeric, numeric.value.kind);
        if (result == ir::Kind::Void || result != site.result.kind ||
            site.count != ir::numeric_inputs(numeric.numeric) || site.destination != site.source ||
            !(site.binding == numeric)) {
            reject("invalid numeric site operands", ins.il_offset);
        }
    } else if (site.binding.numeric != ir::Numeric::None) {
        reject("numeric selector on unrelated site", ins.il_offset);
    }
    using M = ir::ManagedOp;
    const bool unbox = site.op == M::Unbox;
    if (unbox || site.op == M::StaticAddress) {
        ir::ManagedBinding expected{};
        expected.symbol = site.binding.symbol;
        expected.value = site.binding.value;
        if (!unbox) {
            expected.owner = site.binding.owner;
        }
        const auto target = expected.value;
        const bool bad_identity = unbox
            ? (target.type != expected.symbol || target.kind == ir::Kind::Ref)
            : (!expected.owner.type || expected.owner.kind == ir::Kind::Void ||
               expected.owner.kind == ir::Kind::ByRef);
        if (!expected.symbol || !target.type || target.kind == ir::Kind::Void ||
            target.kind == ir::Kind::ByRef || bad_identity || !(site.binding == expected) ||
            site.count != (unbox ? 1u : 0u) || site.source != (unbox ? site.destination : 0u) ||
            site.result.kind != ir::Kind::ByRef || site.result.type != target.type) {
            reject("invalid boxed or static address site", ins.il_offset);
        }
    }
    const bool indexed = site.op == M::LoadElement || site.op == M::StoreElement;
    if (indexed || site.op == M::LoadIndirect || site.op == M::StoreIndirect) {
        const bool store = site.op == M::StoreElement || site.op == M::StoreIndirect;
        const auto count = (indexed ? 2u : 1u) + (store ? 1u : 0u);
        // For a narrow load, the exact storage type and the extension type
        // can differ even when both use the same evaluation stack kind.
        const auto storage = site.binding.value;
        if (!storage.type || storage.kind == ir::Kind::Void || site.count != count ||
            (site.result.kind == ir::Kind::Void) != store ||
            (!store && (site.source != site.destination || site.result.kind != storage.kind))) {
            reject("invalid element or indirect access shape", ins.il_offset);
        }
    }
    if (site.op == ir::ManagedOp::Switch) {
        if (site.count != 1 || site.result.kind != ir::Kind::Void ||
            site.binding.symbol != 0 || site.binding.service != 0 ||
            site.switch_selector > dynamic_selector || site.switch_fallthrough == unknown_offset ||
            site.switch_fallthrough <= ins.il_offset) {
            reject("invalid switch selector", ins.il_offset);
        }
    } else if (!site.switch_targets.empty() || site.switch_selector != dynamic_selector ||
               site.switch_fallthrough != unknown_offset) {
        reject("switch targets on unrelated site", ins.il_offset);
    }
    check_permission(site.result, site.il_offset);
    check_permission(site.binding.owner, site.il_offset);
    check_permission(site.binding.value, site.il_offset);
    for (const auto& parameter : site.binding.parameters) {
        check_permission(parameter, site.il_offset);
    }
    // Stable frame slots are also the physical root locations in this backend.
    // Root entries describe the state before the instruction commits its result.
    uint32_t first_available = 0;
    const ir::ValueType* inputs[3]{};
    bool object_root = false;
    for (const auto& root : site.roots) {
        check_permission(root.value, site.il_offset);
        const auto kind = root.value.kind;
        if (root.slot < first_available || root.slot >= slots ||
            (site.op == ir::ManagedOp::Numeric && root.slot >= site.source &&
             root.slot - site.source < site.count) ||
            !needs_root(kind)) {
            reject("invalid managed site root", ins.il_offset);
        }
        if (root.slot >= site.source && root.slot - site.source < site.count &&
            root.slot - site.source < 3) {
            inputs[root.slot - site.source] = &root.value;
        }
        if (root.slot == site.source && kind == ir::Kind::Ref) {
            object_root = true;
        }
        first_available = root.slot + 1;
    }
    check_memory(site, inputs);
    check_typed(site, inputs[0]);
    check_call_roots(site);
    if (site.op == M::Switch && inputs[0]) {
        reject("switch selector cannot be a root", site.il_offset);
    }
    if (unbox && !object_root) {
        reject("missing unbox source root", ins.il_offset);
    }
}

// Verify the recorded source positions and caller frame independently of
// layout. The planner checks the closed target identity and exact signature.
void check_transfer(const ir::ManagedSite& site, const SlotCode& code, uint32_t next) {
    using T = ir::CallTransfer;
    using K = ir::Kind;
    const auto& binding = site.binding;
    const auto il = site.il_offset;
    if (site.op == ir::ManagedOp::Break) {
        if (site.source || site.count || !(site.result == ir::ValueType{}) ||
            !(binding == ir::ManagedBinding{}) ||
            next >= code.il_offsets.size() || code.il_offsets[next] != il + 1) {
            reject("invalid breakpoint record", il);
        }
        return;
    }
    const auto transfer = binding.transfer;
    if (transfer == T::Normal) {
        return;
    }
    if (site.op != ir::ManagedOp::Call || (transfer != T::Jump && transfer != T::Tail) ||
        !code.regions.empty() || !binding.symbol || binding.service || binding.owner.kind != K::Void ||
        binding.constructor || binding.constrained_type || binding.receiver_type ||
        binding.writes_last_argument || binding.writes_receiver ||
        binding.readonly_field || binding.readonly_receiver ||
        binding.parameters.size() != site.count ||
        binding.value.kind != (code.returns_value ? K::I32 : K::Void)) {
        reject("invalid frame replacement binding", il);
    }
    for (const auto parameter : binding.parameters) {
        if (parameter.kind != K::I32) {
            reject("invalid frame replacement parameter", il);
        }
    }
    for (const auto& root : site.roots) {
        if (root.slot >= site.source && root.slot - site.source < site.count) {
            reject("unexpected reference in scalar transfer", il);
        }
    }
    if (transfer == T::Jump) {
        if (site.source != 0 || site.count != code.argument_count || site.result.kind != K::Void) {
            reject("invalid jump argument window", il);
        }
        return;
    }
    // Only a single tail. prefix and a direct call token are supported here.
    // Its ret remains a distinct branch target. Frame replacement never
    // resumes at this record, so only an independent incoming edge charges it.
    if (site.source != code.argument_count + code.local_count ||
        !(site.result == binding.value) || (code.returns_value && site.destination != site.source) ||
        next >= code.il_offsets.size() || code.il_offsets[next] != il + 7) {
        reject("invalid tail argument window or return position", il);
    }
    const auto ret = decode(code, next);
    if (ret.op != (code.returns_value ? Op::Ret : Op::RetVoid) || ret.x != site.destination) {
        reject("invalid tail return instruction", il);
    }
}

// Check the producer's operand contract, including unused fields. This does
// not replace the verifier's type, stack and control flow analysis.
void check_operands(const ir::CheckedMethod& method, const ir::Instruction& ins) {
    const uint32_t slots = method.slot_count;
    const bool x = ins.x < slots, y = ins.y < slots;
    bool valid = false;
    switch (ins.op) {
    case Op::Nop:
        valid = ins.x == 0 && ins.y == 0 && ins.z == 0;
        break;
    case Op::ConstI64: case Op::ConstF64:
        valid = x;
        break;
    case Op::ConstI32: case Op::ConstF32:
        valid = x && ins.z == 0;
        break;
    case Op::Move: case Op::Neg: case Op::Not:
    case Op::Not64: case Op::Neg64:
    case Op::ConvU1: case Op::ConvI1: case Op::ConvU2: case Op::ConvI2:
    case Op::ConvI: case Op::ConvU: case Op::ConvI4:
        valid = x && y && ins.z == 0;
        break;
    case Op::Add: case Op::Sub: case Op::Mul: case Op::And: case Op::Or:
    case Op::Xor: case Op::Shl: case Op::Shr: case Op::ShrUn: case Op::Ceq:
    case Op::Cgt: case Op::CgtUn: case Op::Clt: case Op::CltUn:
    case Op::Add64: case Op::Sub64: case Op::Mul64:
    case Op::And64: case Op::Xor64: case Op::Or64:
    case Op::Cgt64: case Op::Clt64:
    case Op::Shl64: case Op::Shr64: case Op::ShrUn64:
    case Op::AddNativeI32: case Op::SubNativeI32: case Op::RemUn64:
        valid = x && y && ins.z < slots;
        break;
    case Op::Br:
        valid = ins.x == 0 && ins.y == 0;
        break;
    case Op::Brtrue: case Op::Brfalse:
        valid = x && ins.y == 0;
        break;
    case Op::Beq: case Op::BneUn: case Op::Bge: case Op::BgeUn: case Op::Bgt:
    case Op::BgtUn: case Op::Ble: case Op::BleUn: case Op::Blt: case Op::BltUn:
    case Op::Bge64: case Op::Bgt64: case Op::Ble64: case Op::Blt64:
        valid = x && y;
        break;
    case Op::Ret:
        valid = method.returns_value && x && ins.y == 0 && ins.z == 0;
        break;
    case Op::RetVoid:
        valid = !method.returns_value && ins.x == 0 && ins.y == 0 && ins.z == 0;
        break;
    case Op::Call:
        // The binder verifies y and the result shape. For zero-argument
        // void calls the first free slot can be one past the frame.
        valid = ins.x <= slots && ins.z <= slots - ins.x;
        break;
    case Op::LoadStatic: case Op::StoreStatic:
        valid = x && ins.z == 0;
        break;
    case Op::Managed:
        valid = ins.y < method.sites.size();
        if (valid) {
            check_site(method.sites[ins.y], ins, slots);
        }
        break;
    default:
        if (ins.op >= Op::Move64 && ins.op <= Op::F64ToU64) {
            valid = x && y && ins.z == 0;
        } else if (ir::floating_binary(ins.op)) {
            valid = x && y && (ir::floating_branch(ins.op) || ins.z < slots);
        }
        break;
    }
    if (!valid || ins.il_offset == unknown_offset ||
        (is_branch(ins.op) && ins.z >= method.instructions.size())) {
        reject("invalid checked instruction", ins.il_offset);
    }
}

void check_method(const ir::CheckedMethod& method) {
    if (method.instructions.empty()) {
        reject("empty checked method", unknown_offset);
    }
    const uint32_t first_il = method.instructions.front().il_offset;
    for (const auto& local : method.locals) {
        check_permission(local, first_il);
    }
    if (method.argument_count > method.slot_count ||
        method.local_count > method.slot_count - method.argument_count) {
        reject("invalid checked frame", first_il);
    }
    // Even if every instruction widens, every PC and signed displacement fits.
    if (method.instructions.size() > INT32_MAX / 2) {
        throw Failure{Error::LimitExceeded, "slot stream too long", unknown_offset, first_il};
    }
}

struct Layout {
    std::vector<uint32_t> starts;
    uint32_t constant_count = 0;

    // An empty index denotes one 8-byte unit per verified instruction.
    uint32_t pc(std::size_t index) const noexcept {
        return starts.empty() ? static_cast<uint32_t>(index) : starts[index];
    }
};

Layout layout(const ir::CheckedMethod& method) {
    const auto& instructions = method.instructions;
    Layout result;
    auto& starts = result.starts;
    // With at most 32,768 single-unit records a displacement measured from
    // the following unit is always in [-32768, 32767]. A wide operand can
    // invalidate this bound, so fall back to the full relaxation then too.
    constexpr auto short_limit = static_cast<std::size_t>(INT16_MAX) + 1;
    std::vector<std::uint8_t> lengths;
    if (instructions.size() > short_limit) lengths.resize(instructions.size(), 1);
    for (std::size_t i = 0; i < instructions.size(); ++i) {
        const auto& ins = instructions[i];
        check_operands(method, ins);
        const uint32_t y = is_pooled(ins) ? result.constant_count++ :
            (ins.op == Op::ConstI32 ? ins.y & UINT16_MAX : ins.y);
        if (ins.x > UINT16_MAX || y > UINT16_MAX || (!is_branch(ins.op) && ins.z > UINT16_MAX)) {
            if (lengths.empty()) lengths.resize(instructions.size(), 1);
            lengths[i] = 2;
        }
    }
    if (lengths.empty()) return result;
    starts.resize(instructions.size() + 1);

    // Every widening either leaves other distances alone or increases their
    // magnitude. Bound work on long cascades by widening all remaining branches.
    constexpr unsigned max_passes = 16;
    for (unsigned pass = 0; ; ++pass) {
        for (std::size_t i = 0; i < instructions.size(); ++i) {
            starts[i + 1] = starts[i] + lengths[i];
        }
        bool changed = false;
        for (std::size_t i = 0; i < instructions.size(); ++i) {
            const auto& ins = instructions[i];
            if (!is_branch(ins.op) || lengths[i] == 2) {
                continue;
            }
            const auto delta = static_cast<std::int64_t>(starts[ins.z]) - starts[i + 1];
            if (pass == max_passes || delta < INT16_MIN || delta > INT16_MAX) {
                lengths[i] = 2;
                changed = true;
            }
        }
        if (!changed) {
            return result;
        }
    }
}

void translate_switches(SlotCode& code) {
    bool found = false;
    std::size_t words = code.sites.size();
    for (const auto& site : code.sites) {
        if (site.op == ir::ManagedOp::Switch) {
            found = true;
            if (words > UINT32_MAX || site.switch_targets.size() > UINT32_MAX - words) {
                reject("switch table too large", site.il_offset);
            }
            words += site.switch_targets.size();
        }
    }
    if (!found) {
        return;
    }
    code.switch_pcs.reserve(words);
    code.switch_pcs.resize(code.sites.size(), unknown_offset);
    for (std::size_t i = 0; i < code.sites.size(); ++i) {
        const auto& site = code.sites[i];
        if (site.op == ir::ManagedOp::Switch) {
            code.switch_pcs[i] = static_cast<uint32_t>(code.switch_pcs.size());
            for (std::size_t j = 0; j < site.switch_targets.size(); ++j) {
                // Unreachable blocks have been elided after full IL verification.
                // Keep their selector positions, never a fabricated target PC.
                const bool live = site.switch_selector == dynamic_selector || site.switch_selector == j;
                code.switch_pcs.push_back(live ? pc_for_il(code, site.switch_targets[j]) : unknown_offset);
            }
        }
    }
}

SlotCode emit(const ir::CheckedMethod& method, const Layout& plan) {
    SlotCode code;
    code.argument_count = method.argument_count;
    code.local_count = method.local_count;
    code.slot_count = method.slot_count;
    code.init_locals = method.init_locals;
    code.returns_value = method.returns_value;
    code.sites = method.sites;
    code.regions = method.regions;
    code.locals = method.locals;
    code.proofs = method.proofs;
    const auto units = plan.pc(method.instructions.size());
    code.units.resize(units);
    code.il_offsets.resize(units, unknown_offset);
    code.constants.resize(plan.constant_count);
    uint32_t pool = 0;
    for (std::size_t i = 0; i < method.instructions.size(); ++i) {
        const auto& ins = method.instructions[i];
        const uint32_t pc = plan.pc(i), next = plan.pc(i + 1);
        code.il_offsets[pc] = ins.il_offset;
        uint64_t op = static_cast<uint32_t>(ins.op), y = ins.y;
        if (is_pooled(ins)) {
            op = pool_opcode;
            code.constants[pool] = ins.y;
            y = pool++;
        }
        // Unsigned subtraction retains the two's complement displacement.
        const uint64_t z = is_branch(ins.op) ? plan.pc(ins.z) - next : ins.z;
        if (next == pc + 1) {
            code.units[pc] = op | (uint64_t{ins.x} << 16) | ((y & UINT16_MAX) << 32) | (z << 48);
        } else {
            code.units[pc] = op | wide_flag | (uint64_t{ins.x} << 32);
            code.units[pc + 1] = y | (z << 32);
        }
    }
    translate_switches(code);
    return code;
}

}  // namespace

SlotInstruction decode(const SlotCode& code, uint32_t pc) {
    if (pc >= code.units.size() || pc >= code.il_offsets.size() ||
        code.il_offsets[pc] == unknown_offset) {
        reject("invalid slot PC", unknown_offset);
    }
    const uint32_t il = code.il_offsets[pc];
    const uint64_t word = code.units[pc];
    const auto raw = static_cast<uint32_t>(word & (wide_flag - 1));
    const bool wide = (word & wide_flag) != 0;
    if ((raw > static_cast<uint32_t>(Op::Managed) && raw != pool_opcode) ||
        raw == static_cast<uint32_t>(Op::Div) || raw == static_cast<uint32_t>(Op::Rem)) {
        reject("invalid slot opcode", il);
    }
    uint32_t x, y, z;
    if (wide) {
        if ((word & 0xffff0000u) || code.units.size() - pc < 2 ||
            code.il_offsets.size() - pc < 2 || code.il_offsets[pc + 1] != unknown_offset) {
            reject("invalid wide slot record", il);
        }
        x = static_cast<uint32_t>(word >> 32);
        y = static_cast<uint32_t>(code.units[pc + 1]);
        z = static_cast<uint32_t>(code.units[pc + 1] >> 32);
    } else {
        x = static_cast<uint32_t>((word >> 16) & UINT16_MAX);
        y = static_cast<uint32_t>((word >> 32) & UINT16_MAX);
        z = static_cast<uint32_t>(word >> 48);
    }
    const uint32_t next = pc + (wide ? 2u : 1u);
    const auto op = raw == pool_opcode ? Op::ConstI32 : static_cast<Op>(raw);
    if (raw == pool_opcode) {
        if (y >= code.constants.size()) {
            reject("invalid slot constant index", il);
        }
        y = code.constants[y];
    } else if (op == Op::ConstI32 && !wide) {
        y = extend_short(y);
    } else if (op == Op::Managed) {
        if (y >= code.sites.size() || code.sites[y].il_offset != il) {
            reject("invalid managed site index", il);
        }
    } else if (is_branch(op)) {
        const uint32_t bits = wide ? z : extend_short(z);
        const auto delta = static_cast<std::int64_t>(bits ^ 0x80000000u) - 0x80000000u;
        const auto target = next + delta;
        if (target < 0 || static_cast<uint64_t>(target) >= code.il_offsets.size() ||
            code.il_offsets[static_cast<std::size_t>(target)] == unknown_offset) {
            reject("invalid slot branch target", il);
        }
        z = static_cast<uint32_t>(target);
    }
    return {op, x, y, z, next};
}

uint32_t pc_for_il(const SlotCode& code, uint32_t il_offset) {
    // Treat a wide tail as a second copy of its header's IL offset. The
    // virtual array is sorted and needs no separately retained inverse map.
    std::size_t lo = 0, hi = code.il_offsets.size();
    while (lo < hi) {
        const auto mid = lo + (hi - lo) / 2;
        auto pc = mid;
        if (code.il_offsets[mid] == unknown_offset) {
            if (mid == 0 || code.il_offsets[mid - 1] == unknown_offset) {
                reject("malformed slot position map", il_offset);
            }
            --pc;
        }
        if (code.il_offsets[pc] == il_offset) {
            return static_cast<uint32_t>(pc);
        }
        if (code.il_offsets[pc] < il_offset) {
            lo = mid + 1;
        } else {
            hi = pc;
        }
    }
    reject("no slot PC for IL offset", il_offset);
}

uint32_t switch_target(const SlotCode& code, const SlotInstruction& ins, uint32_t selector) {
    if (ins.op != Op::Managed || ins.y >= code.sites.size() ||
        code.sites[ins.y].op != ir::ManagedOp::Switch) {
        reject("expected switch record", unknown_offset);
    }
    const auto& site = code.sites[ins.y];
    if (ins.x != site.source || ins.z != site.count) {
        reject("switch input differs from checked site", site.il_offset);
    }
    if (site.switch_selector != dynamic_selector && site.switch_selector != selector) {
        reject("switch selector violates entry proof", site.il_offset);
    }
    if (selector >= site.switch_targets.size()) {
        if (ins.next >= code.il_offsets.size() || code.il_offsets[ins.next] != site.switch_fallthrough) {
            reject("invalid switch continuation", site.il_offset);
        }
        return ins.next;
    }
    const auto& pcs = code.switch_pcs;
    if (ins.y >= pcs.size() || pcs[ins.y] >= pcs.size() || selector >= pcs.size() - pcs[ins.y]) {
        reject("invalid switch index", site.il_offset);
    }
    const auto target = pcs[pcs[ins.y] + selector];
    if (target >= code.il_offsets.size() || code.il_offsets[target] != site.switch_targets[selector]) {
        reject("invalid switch destination", site.il_offset);
    }
    return target;
}

uint64_t side_table_bytes(const SlotCode& code) noexcept {
    uint64_t size = (code.il_offsets.capacity() + code.constants.capacity()) * sizeof(uint32_t) +
                    code.sites.capacity() * sizeof(ir::ManagedSite) +
                    code.switch_pcs.capacity() * sizeof(uint32_t) +
                    code.regions.capacity() * sizeof(ir::ExceptionRegion) +
                    code.locals.capacity() * sizeof(ir::ValueType) +
                    code.proofs.capacity() * sizeof(ir::BranchProof);
    for (const auto& site : code.sites) {
        size += site.binding.parameters.capacity() * sizeof(ir::ValueType) +
                site.input_facts.capacity() * sizeof(ir::Fact) +
                site.switch_targets.capacity() * sizeof(uint32_t) +
                site.roots.capacity() * sizeof(ir::Root);
    }
    return size;
}

void verify_encoding(const ir::CheckedMethod& method, const SlotCode& code) {
    check_method(method);
    const auto& source = method.instructions;
    if (code.argument_count != method.argument_count || code.local_count != method.local_count ||
        code.slot_count != method.slot_count || code.init_locals != method.init_locals ||
        code.returns_value != method.returns_value ||
        code.il_offsets.size() != code.units.size() || code.units.size() > 2 * source.size()) {
        reject("invalid slot frame or map", source.front().il_offset);
    }
    // Recover actual record boundaries without trusting the emission plan.
    // Independently prove the identity map from the emitted units. Equal
    // counts do not excuse a misplaced wide header or a missing boundary.
    const bool one_unit = source.size() == code.units.size();
    std::vector<uint32_t> starts;
    if (!one_unit) starts.resize(source.size());
    uint32_t pc = 0;
    for (std::size_t i = 0; i < source.size(); ++i) {
        const auto il = source[i].il_offset;
        if (pc >= code.units.size() || code.il_offsets[pc] != il ||
            (i != 0 && source[i - 1].il_offset >= il)) {
            reject("missing or misplaced slot record", il);
        }
        if (!one_unit) starts[i] = pc;
        pc += (code.units[pc] & wide_flag) ? 2u : 1u;
    }
    if (pc != code.units.size()) {
        reject("slot stream length mismatch", source.back().il_offset);
    }
    uint32_t pool = 0, site_count = 0;
    for (std::size_t i = 0; i < source.size(); ++i) {
        const auto& ins = source[i];
        check_operands(method, ins);
        const auto offset = one_unit ? static_cast<uint32_t>(i) : starts[i];
        const auto actual = decode(code, offset);
        const auto expected_z = !one_unit && is_branch(ins.op) ? starts[ins.z] : ins.z;
        if (actual.op != ins.op || actual.x != ins.x || actual.y != ins.y || actual.z != expected_z) {
            reject("slot record differs from checked IR", ins.il_offset);
        }
        if (ins.op == Op::Managed) {
            if (ins.y != site_count || !(method.sites[ins.y] == code.sites[ins.y])) {
                reject("managed site differs from checked IR", ins.il_offset);
            }
            check_transfer(code.sites[ins.y], code, actual.next);
            ++site_count;
        }
        // R1 allocates pool entries in instruction order. Comparing only
        // resolved bits would miss aliased indices for equal literals.
        const auto word = code.units[offset];
        const bool pooled = (word & (wide_flag - 1)) == pool_opcode;
        if (pooled != is_pooled(ins)) {
            reject("invalid slot constant form", ins.il_offset);
        }
        if (pooled) {
            const auto index = (word & wide_flag) ? static_cast<uint32_t>(code.units[offset + 1])
                                                  : static_cast<uint32_t>((word >> 32) & UINT16_MAX);
            if (index != pool) {
                reject("invalid slot constant order", ins.il_offset);
            }
            ++pool;
        }
    }
    if (pool != code.constants.size()) {
        reject("slot constant count mismatch", source.back().il_offset);
    }
    if (site_count != method.sites.size() || site_count != code.sites.size()) {
        reject("managed site count mismatch", source.back().il_offset);
    }
    // Predicate evaluation belongs to the verifier. Independently ensure the
    // physical record still charges the branch at the original position and
    // transfers to precisely the edge justified by the proof.
    uint32_t prior = 0;
    std::size_t proof_index = 0;
    for (const auto& proof : method.proofs) {
        if (proof_index >= code.proofs.size()) {
            reject("missing branch proof", proof.il_offset);
        }
        const auto& recorded = code.proofs[proof_index++];
        if (recorded.il_offset != proof.il_offset || recorded.op != proof.op ||
            !(recorded.left == proof.left) || !(recorded.right == proof.right) ||
            recorded.taken != proof.taken || recorded.target_il != proof.target_il ||
            recorded.fallthrough_il != proof.fallthrough_il) {
            reject("branch proof differs from checked IR", proof.il_offset);
        }
        const auto branch = decode(code, pc_for_il(code, proof.il_offset));
        const auto next = proof.taken ? branch.z : branch.next;
        if (proof.il_offset < prior || !is_branch(proof.op) || proof.op == Op::Br ||
            proof.target_il == unknown_offset || proof.fallthrough_il == unknown_offset ||
            proof.fallthrough_il <= proof.il_offset || branch.op != (proof.taken ? Op::Br : Op::Nop) ||
            next >= code.il_offsets.size() ||
            code.il_offsets[next] != (proof.taken ? proof.target_il : proof.fallthrough_il)) {
            reject("branch proof does not match slot successor", proof.il_offset);
        }
        prior = proof.il_offset + 1;
    }
    if (proof_index != code.proofs.size()) {
        reject("unexpected branch proof", code.proofs[proof_index].il_offset);
    }
    if (code.regions != method.regions) {
        reject("exception regions differ from checked IR", source.front().il_offset);
    }
    if (code.locals != method.locals ||
        ((!code.sites.empty() || !code.locals.empty()) && code.locals.size() != code.local_count)) {
        reject("invalid managed local types", source.front().il_offset);
    }
    uint32_t local_roots = 0;
    for (const auto local : code.locals) {
        local_roots += needs_root(local.kind) ? 1u : 0u;
    }
    for (const auto& region : code.regions) {
        pc_for_il(code, region.handler_offset);
        if (region.flags == 1) { // COR_ILEXCEPTION_CLAUSE_FILTER
            pc_for_il(code, region.type_or_filter);
        }
    }
    const auto& pcs = code.switch_pcs;
    std::size_t position = code.sites.size();
    bool found = false;
    for (std::size_t i = 0; i < code.sites.size(); ++i) {
        const auto& site = code.sites[i];
        check_local_roots(code, site, local_roots);
        if (site.op == ir::ManagedOp::AddressCast && site.destination != site.source) {
            const uint32_t frame = code.argument_count + code.local_count;
            const bool store_local = site.source >= frame &&
                site.destination >= code.argument_count && site.destination < frame &&
                code.locals[site.destination - code.argument_count] == site.result;
            const bool load_var = site.source < frame && site.destination >= frame &&
                (site.source < code.argument_count ||
                 code.locals[site.source - code.argument_count].kind == ir::Kind::ByRef);
            if (!store_local && !load_var) {
                reject("invalid checked address cast destination", site.il_offset);
            }
        }
        if (!pcs.empty() && (i >= pcs.size() ||
            pcs[i] != (site.op == ir::ManagedOp::Switch ? position : unknown_offset))) {
            reject("invalid switch directory", site.il_offset);
        }
        if (site.op == ir::ManagedOp::Leave) {
            pc_for_il(code, site.binding.symbol);
        } else if (site.op == ir::ManagedOp::Switch) {
            found = true;
            const auto ins = decode(code, pc_for_il(code, site.il_offset));
            if (pcs.empty()) {
                reject("missing switch directory", site.il_offset);
            }
            if (site.switch_selector >= site.switch_targets.size() &&
                (ins.next >= code.il_offsets.size() ||
                 code.il_offsets[ins.next] != site.switch_fallthrough)) {
                reject("missing switch fallthrough", site.il_offset);
            }
            for (std::size_t j = 0; j < site.switch_targets.size(); ++j) {
                const auto target = site.switch_targets[j];
                const bool live = site.switch_selector == dynamic_selector || site.switch_selector == j;
                if (position >= pcs.size() || target == unknown_offset ||
                    (live ? (pcs[position] >= code.il_offsets.size() ||
                             code.il_offsets[pcs[position]] != target)
                          : pcs[position] != unknown_offset)) {
                    reject("switch target differs from checked IL", site.il_offset);
                }
                ++position;
            }
        }
    }
    if (pcs.size() != (found ? position : 0)) {
        reject("switch table length mismatch", source.back().il_offset);
    }
}

SlotCode encode(const ir::CheckedMethod& method) {
    check_method(method);
    auto code = emit(method, layout(method));
    verify_encoding(method, code);
    return code;
}

}  // namespace novaclr::interp
