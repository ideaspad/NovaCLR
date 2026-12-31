#include "managed_plan.h"

#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "il/facts.h"

#include <algorithm>
#include <deque>
#include <map>
#include <set>

namespace novaclr::prepare {
namespace {

using Id = std::uint32_t;
using bcl::net10::Service;
using il::Code;
using ir::Kind;
using ir::ManagedOp;
using ir::Op;
// Zero denotes no explicit null origin. Otherwise the slot may contain
// a null address of this exact closed referent, even across a call.
using State = std::vector<Id>;

struct Context {
    const types::InstantiationTable& table;
    const CallPlan& plan;
    Id& remaining;
    std::set<Id> nullable;
    std::set<Id> unguarded_getters;
    std::set<Id> reviewed;
    std::set<std::pair<Id, Id>> field_accesses;
    std::map<Id, Id> positions;
    std::map<Id, State> arguments;
    std::deque<Id> work;
    std::vector<std::uint8_t> queued;

    Context(const types::InstantiationTable& types, const CallPlan& calls, Id& budget)
        : table(types), plan(calls), remaining(budget) {}

    void enqueue(Id index) {
        if (!queued[index]) {
            queued[index] = 1;
            work.push_back(index);
        }
    }

    // A direct call can consume a nullable formal only if its own
    // complete checked body is included in the same validation.
    void forward(Id method, const ir::ManagedSite& site, const State& state) {
        const auto& binding = site.binding;
        const auto found = positions.find(binding.symbol);
        if (site.op != ManagedOp::Call || binding.service || binding.constrained_type ||
            binding.transfer != ir::CallTransfer::Normal ||
            binding.host_callback || binding.delegate || binding.constructor ||
            binding.vararg_start != UINT32_MAX || found == positions.end()) {
            reject(method, site.il_offset);
        }
        const auto& target = table.method(binding.symbol);
        const bool is_static = (target.flags & 0x10u) != 0;
        const bool static_call = is_static && binding.owner.kind == Kind::Void && !binding.readonly_receiver;
        const bool ref_instance = !is_static && !(target.flags & 0x2410u) &&
            binding.owner.kind == Kind::Ref && binding.owner.type != 0 &&
            !binding.owner.readonly_byref && !binding.readonly_receiver &&
            !table.type(binding.owner.type).open_definition &&
            !table.type(target.owner).open_definition &&
            !table.is_value_type(target.owner) && !table.is_value_type(binding.owner.type);
        const Id receiver = ref_instance ? 1u : 0u;
        if (!(static_call || ref_instance) || target.vararg ||
            target.parameters.size() != binding.parameters.size() ||
            site.count != binding.parameters.size() + receiver) {
            reject(method, site.il_offset);
        }
        if (ref_instance && state[site.source]) {
            reject(method, site.il_offset);
        }
        charge(site.count);
        auto& input = arguments[binding.symbol];
        if (input.empty()) input.resize(site.count);
        if (input.size() != site.count) reject(method, site.il_offset);
        for (Id i = 0; i < binding.parameters.size(); ++i) {
            const Id arg_index = receiver + i;
            if (!state[site.source + arg_index]) continue;
            const auto& type = table.type(target.parameters[i]);
            if (binding.parameters[i].kind != Kind::ByRef || type.element != 0x10 ||
                type.arguments.size() != 1 || type.arguments.front() != binding.parameters[i].type ||
                type.arguments.front() != state[site.source + arg_index]) {
                reject(method, site.il_offset);
            }
            if (!input[arg_index]) {
                input[arg_index] = type.arguments.front();
                enqueue(found->second);
            }
        }
    }

    void charge(std::uint64_t amount) const {
        if (amount > remaining) {
            throw Failure{Error::LimitExceeded, "Borrow consumer work limit exceeded"};
        }
        remaining -= static_cast<Id>(amount);
    }

    [[noreturn]] void reject(Id method, Id offset) const {
        const auto def = table.method(method).definition;
        throw Failure{Error::Unsupported, "Unproven null borrow consumer", unknown_offset,
                      offset, def.token, 0, def.image};
    }
};

bool conditional(Op op) {
    return (op >= Op::Brtrue && op <= Op::BltUn) || (op >= Op::Bge64 && op <= Op::Blt64) ||
           ir::floating_branch(op);
}

bool direct_byref_call(const types::InstantiationTable& table, const ir::ManagedSite& site) {
    if (site.binding.service || site.binding.delegate || site.binding.constrained_type || !site.binding.symbol) {
        return false;
    }
    return site.op == ManagedOp::Call ||
           (site.op == ManagedOp::CallVirt && !(table.method(site.binding.symbol).flags & 0x40u));
}

bool indirect_result(const types::InstantiationTable& table, const ir::ManagedSite& site) {
    return site.result.kind == Kind::ByRef && !site.binding.service &&
        ((site.op == ManagedOp::CallVirt &&
          (!site.binding.symbol || (table.method(site.binding.symbol).flags & 0x40u))) ||
         site.op == ManagedOp::InvokeDelegate ||
         site.op == ManagedOp::CallIndirect || site.binding.delegate || site.binding.constrained_type);
}

bool memory_access(ManagedOp op) {
    return op == ManagedOp::LoadIndirect || op == ManagedOp::StoreIndirect ||
           op == ManagedOp::InitObject || op == ManagedOp::CopyObject ||
           op == ManagedOp::AddressLoad;
}

bool memory_access(Code code) {
    return (code >= Code::LdindI1 && code <= Code::StindR8) || code == Code::StindI ||
           code == Code::Ldobj || code == Code::Stobj || code == Code::Cpobj || code == Code::Initobj;
}

bool is_core(const types::InstantiationTable& table, Id method) {
    const auto core = table.scope().core_library();
    return core && table.method(method).definition.image == *core;
}

// A default-initialized user ref struct can yield a null managed address from
// a byref field load without calling Unsafe.NullRef. CoreLib Span/ReadOnlySpan
// length-guarded loads remain separate until proven by length facts.
bool nullable_byref_field(const types::InstantiationTable& table, Id method,
                          const ir::ManagedSite& site) {
    if (site.op != ManagedOp::LoadField || site.binding.service ||
        site.result.kind != Kind::ByRef || !site.result.type) {
        return false;
    }
    return !is_core(table, method);
}

// An unguarded single-block CoreLib raw-reference getter (such as
// MemoryMarshal.GetReference(Span<T>)) performs no length check and can
// return a null managed address when called directly from outside CoreLib.
bool unguarded_core_getter(const types::InstantiationTable& table, const PlannedMethod& method) {
    if (!is_core(table, method.id) || method.checked.blocks.size() != 1) return false;
    const auto& result = table.type(table.method(method.id).result);
    if (result.element != 0x10 || result.arguments.size() != 1) return false;
    for (const auto& site : method.checked.sites) {
        if (site.op == ManagedOp::LoadField && !site.binding.service &&
            site.result.kind == Kind::ByRef && site.result.type == result.arguments.front()) {
            return true;
        }
    }
    return false;
}

// Check only the operands on the evaluation stack. The receiver of a
// field access is a borrow of the owner, not a borrow of the field type.
bool valid_roots(const ir::ManagedSite& site, ir::ManagedBinding expected, Id referent) {
    const bool read = site.op == ManagedOp::LoadIndirect || site.op == ManagedOp::LoadField ||
                      site.op == ManagedOp::AddressLoad;
    const bool address = site.op == ManagedOp::FieldAddress;
    const bool write = site.op == ManagedOp::StoreIndirect || site.op == ManagedOp::StoreField;
    const auto value = expected.value;
    Id addresses = 0;
    bool stored_root = false;
    for (const auto& root : site.roots) {
        if (root.slot < site.source) continue;
        if (root.slot >= site.source + site.count) return false;
        if (write && root.slot != site.source) {
            if (stored_root || root.value.kind != value.kind ||
                (value.kind != Kind::Ref && !(root.value == value))) return false;
            stored_root = true;
            continue;
        }
        if (root.slot != site.source + addresses || root.value.kind != Kind::ByRef ||
            root.value.type != referent) return false;
        if (address) {
            if (site.result.readonly_byref != (root.value.readonly_byref || expected.readonly_field)) return false;
        } else if (site.op == ManagedOp::AddressLoad) {
            if (!root.value.readonly_byref) return false;
        } else if (!read && !addresses && root.value.readonly_byref) return false;
        // Only the short ldind/stind forms lack a bound type or field token.
        if (!expected.symbol) expected.owner = root.value;
        ++addresses;
    }
    return addresses == (site.op == ManagedOp::CopyObject ? 2u : 1u) && site.binding == expected &&
           stored_root == (write && (value.kind == Kind::Ref || value.kind == Kind::Value));
}

// A MemberRef can name the same FieldDef under different substitutions.
// Compare the closed binding before inspecting any plan-supplied field ID.
bool valid_field(const Context& ctx, const il::Decoded& raw,
                 const ir::ManagedSite& site, Id frame, Id caller) {
    const bool write = raw.code == Code::Stfld;
    const bool address = raw.code == Code::Ldflda;
    if (!raw.prefixes.empty() || site.source < frame || site.count != (write ? 2u : 1u) ||
        site.destination != (write ? 0 : site.source) || !site.binding.symbol ||
        site.binding.owner.kind != Kind::Value) return false;
    const auto& table = ctx.table;
    ctx.charge(1);
    const auto& refs = ctx.plan.field_references;
    const auto ref = refs.find({caller, raw.il_offset});
    if (ref == refs.end() || !ref->second.matches(table, caller, raw.operand, site.binding.symbol)) return false;
    const auto& field = table.field(site.binding.symbol);
    if ((field.flags & 0x3150) || (write && (field.flags & 0x20)) ||
        !table.is_value_type(field.owner)) return false;
    const auto& type = table.type(field.value);
    auto kind = simple_element_kind(type.element);
    if (!type.element && !table.is_value_type(field.value)) kind = Kind::Ref;
    if (!type.element && kind == Kind::Void && table.is_value_type(field.value)) {
        kind = ref->second.enum_kind();
    }
    if (address) {
        if (!ref->second.matches_address(site) || site.result.kind != Kind::ByRef ||
            site.result.type != field.value) return false;
        // An intermediate struct can itself be the next field receiver.
        // Use the closed stack representation captured at layout binding.
        if (!type.element && kind == Kind::Void) kind = site.binding.value.kind;
    }
    if (kind == Kind::Void) return false;
    ir::ManagedBinding expected;
    expected.symbol = site.binding.symbol;
    expected.owner = {Kind::Value, field.owner};
    expected.value = {kind, field.value};
    if (address && (field.flags & 0x20)) {
        const auto& method = table.method(caller);
        const auto name = table.scope().image(method.definition.image).method(method.definition.token).name;
        expected.readonly_field = !(method.owner == field.owner &&
                                    (method.flags & 0x1810u) == 0x1800u &&
                                    name == ".ctor");
    }
    return (address || site.result == (write ? ir::ValueType{} : expected.value)) &&
           valid_roots(site, expected, field.owner);
}

// Transfer already checked assignment, nominal types and access width.
// Reconcile the emitted operation with the actual IL and the live address
// roots. A null address is legal here, but cannot stand in for a write
// permission, a storage type or the value operand of a store.
bool valid_access(const types::InstantiationTable& table, const il::Decoded& raw,
                  const ir::ManagedSite& site, Id frame) {
    const auto code = raw.code;
    if (site.op == ManagedOp::AddressLoad) {
        if (code < Code::LdindI1 || code > Code::LdindI8 || !raw.prefixes.empty() ||
            site.source < frame || site.count != 1 || site.destination != site.source) {
            return false;
        }
        const auto value = site.binding.value;
        const auto expected_elem = 4u + static_cast<Id>(code) - static_cast<Id>(Code::LdindI1);
        const auto expected_kind = expected_elem == 10u ? Kind::I64 : Kind::I32;
        if (!value.type || value.readonly_byref ||
            (value.kind != Kind::I32 && value.kind != Kind::I64) ||
            table.type(value.type).element < 2u || table.type(value.type).element > 11u ||
            site.result.kind != expected_kind || !site.result.type || site.result.readonly_byref ||
            table.type(site.result.type).element != expected_elem) {
            return false;
        }
        ir::ManagedBinding expected{};
        expected.value = value;
        return valid_roots(site, expected, value.type);
    }
    const bool load = code >= Code::LdindI1 && code <= Code::LdindRef;
    const bool store = (code >= Code::StindRef && code <= Code::StindR8) || code == Code::StindI;
    const bool read = load || code == Code::Ldobj;
    const bool copy = code == Code::Cpobj;
    const bool write = store || code == Code::Stobj;
    if (!read && !write && !copy && code != Code::Initobj) return false;
    const auto op = read ? ManagedOp::LoadIndirect : write ? ManagedOp::StoreIndirect :
                    copy ? ManagedOp::CopyObject : ManagedOp::InitObject;
    const auto value = site.binding.value;
    if (site.op != op || site.source < frame || site.count != (write || copy ? 2u : 1u) ||
        !value.type || value.readonly_byref || value.kind == Kind::Void || value.kind == Kind::ByRef ||
        value.kind == Kind::Resource || value.kind == Kind::Function || value.kind == Kind::TypedRef ||
        site.destination != (read ? site.source : 0)) return false;
    if (!(site.result == (read ? value : ir::ValueType{}))) {
        // Signed and unsigned loads from the same small integer storage
        // can extend differently. The suffix fixes the extension type.
        if (!load || code > Code::LdindU2 || value.kind != Kind::I32 ||
            site.result.kind != Kind::I32 || !site.result.type || site.result.readonly_byref ||
            table.type(site.result.type).element !=
                4u + static_cast<Id>(code) - static_cast<Id>(Code::LdindI1)) return false;
    }
    ir::ManagedBinding expected;
    expected.value = value;
    if (!raw.prefixes.empty()) {
        if (raw.prefixes.size() != 1 || raw.prefixes.front().code != Code::Unaligned) return false;
        expected.unaligned = static_cast<std::uint8_t>(raw.prefixes.front().operand);
    }
    if (!load && !store) expected.symbol = value.type;
    return valid_roots(site, expected, value.type);
}

bool valid_return_call(const Context& ctx, Id caller, const il::Decoded& raw,
                       const ir::ManagedSite& site, const BorrowCall& proof) {
    const auto& binding = proof.binding();
    ctx.charge(binding.parameters.size() + site.roots.size() + 1);
    const bool valid_result = binding.value.kind == Kind::ByRef ||
        (binding.value.kind == Kind::Value && types::is_byref_like(ctx.table, binding.value.type));
    if (raw.code != Code::Call || !raw.prefixes.empty() || site.op != ManagedOp::Call ||
        !proof.matches(ctx.table, caller, raw.operand, site) ||
        site.destination != site.source ||
        !(site.result == binding.value) || !valid_result ||
        binding.service || binding.constrained_type || binding.constructor ||
        binding.delegate || binding.host_callback || binding.vararg_start != UINT32_MAX ||
        binding.transfer != ir::CallTransfer::Normal || !ctx.positions.count(binding.symbol)) return false;
    const auto& target = ctx.table.method(binding.symbol);
    if (binding.value.kind == Kind::ByRef && target.read_only_index != binding.value.readonly_byref) {
        return false;
    }
    const bool is_static = (target.flags & 0x10u) != 0;
    const bool static_call = is_static && binding.owner.kind == Kind::Void && !binding.readonly_receiver;
    const bool ref_instance = !is_static && !(target.flags & 0x2410u) &&
        binding.owner.kind == Kind::Ref && binding.owner.type != 0 &&
        !binding.owner.readonly_byref && !binding.readonly_receiver &&
        !ctx.table.type(binding.owner.type).open_definition &&
        !ctx.table.type(target.owner).open_definition &&
        !ctx.table.is_value_type(target.owner) && !ctx.table.is_value_type(binding.owner.type);
    const bool value_instance = !is_static && !(target.flags & 0x2450u) &&
        binding.owner.kind == Kind::Value && binding.owner.type != 0 &&
        !binding.owner.readonly_byref && binding.owner.type == target.owner &&
        ctx.table.is_value_type(target.owner) && binding.value.kind == Kind::Value &&
        types::is_byref_like(ctx.table, binding.value.type);
    if (!(static_call || ref_instance || value_instance) || target.vararg ||
        target.parameters.size() != binding.parameters.size()) return false;
    const Id receiver = (ref_instance || value_instance) ? 1u : 0u;
    if (site.count != binding.parameters.size() + receiver) return false;
    auto root = site.roots.begin();
    while (root != site.roots.end() && root->slot < site.source) ++root;
    if (ref_instance) {
        if (root == site.roots.end() || root->slot != site.source ||
            root->value.kind != Kind::Ref || root->value.readonly_byref) return false;
        ++root;
    } else if (value_instance) {
        if (root == site.roots.end() || root->slot != site.source ||
            root->value.kind != Kind::ByRef || root->value.type != binding.owner.type ||
            (root->value.readonly_byref && !binding.readonly_receiver)) return false;
        ++root;
    }
    for (Id i = 0; i < binding.parameters.size(); ++i) {
        const auto formal = binding.parameters[i];
        if (formal.kind != Kind::Ref && formal.kind != Kind::ByRef && formal.kind != Kind::Value) continue;
        if (root == site.roots.end() || root->slot != site.source + receiver + i ||
            root->value.kind != formal.kind ||
            (formal.kind == Kind::Ref && root->value.readonly_byref) ||
            (formal.kind == Kind::Value && !(root->value == formal)) ||
            (formal.kind == Kind::ByRef && (root->value.type != formal.type ||
                (root->value.readonly_byref && !formal.readonly_byref)))) return false;
        ++root;
    }
    return root == site.roots.end();
}

// A real program may dereference either successor of IsNullRef. A plan
// whose predicate or destination no longer matches that program may not.
// Decode once per affected method, even when the work list reopens it.
void review_body(Context& ctx, const PlannedMethod& method) {
    if (!ctx.reviewed.insert(method.id).second) return;
    const auto& body = method.checked;
    const auto& code = body.instructions;
    const auto& target = ctx.table.method(method.id);
    if (method.definition != target.definition || method.owner != target.owner) ctx.reject(method.id, 0);
    const auto bytes = ctx.table.scope().image(target.definition.image).body(target.definition.token).il;
    ctx.charge(bytes.size + code.size() + body.proofs.size());
    const auto decoded = il::decode(bytes);
    auto raw = decoded.begin();
    auto proof = body.proofs.begin();
    const auto calls = ctx.plan.borrow_calls.find(method.id);
    Id transfers = 0;
    Id managed = 0;
    for (Id pc = 0; pc < code.size(); ++pc) {
        const auto& ins = code[pc];
        const auto offset = ins.il_offset;
        while (raw != decoded.end() && raw->il_offset < offset) ++raw;
        if (raw == decoded.end() || raw->il_offset != offset) ctx.reject(method.id, offset);
        const auto reaches = [&](Id index, Id il) {
            return index < code.size() && code[index].il_offset == il;
        };
        if (raw->code == Code::Brtrue || raw->code == Code::Brfalse) {
            const auto op = raw->code == Code::Brtrue ? Op::Brtrue : Op::Brfalse;
            if (ins.op == op) {
                if (!reaches(ins.z, raw->operand) || !reaches(pc + 1, raw->next_offset)) {
                    ctx.reject(method.id, offset);
                }
            } else {
                while (proof != body.proofs.end() && proof->il_offset < offset) ++proof;
                if (proof == body.proofs.end() || proof->il_offset != offset || proof->op != op ||
                    proof->target_il != raw->operand || proof->fallthrough_il != raw->next_offset ||
                    il::branch_taken(op, proof->left, proof->right) != proof->taken ||
                    !(proof->taken ? ins.op == Op::Br && reaches(ins.z, raw->operand)
                                  : ins.op == Op::Nop && reaches(pc + 1, raw->next_offset))) {
                    ctx.reject(method.id, offset);
                }
            }
        } else if (ins.op == Op::Brtrue || ins.op == Op::Brfalse) {
            ctx.reject(method.id, offset);
        }
        if (raw->code == Code::Br && (ins.op != Op::Br || !reaches(ins.z, raw->operand))) {
            ctx.reject(method.id, offset);
        }
        if (ins.op == Op::Managed) {
            if (ins.y != managed++ || ins.y >= body.sites.size()) ctx.reject(method.id, offset);
            const auto& site = body.sites[ins.y];
            if (site.il_offset != offset || ins.x != site.source || ins.z != site.count) {
                ctx.reject(method.id, offset);
            }
            if (calls != ctx.plan.borrow_calls.end()) {
                const auto call = calls->second.find(offset);
                if (call != calls->second.end()) {
                    if (!valid_return_call(ctx, method.id, *raw, site, call->second)) ctx.reject(method.id, offset);
                    ++transfers;
                }
            }
            if ((raw->code == Code::Ldfld) != (site.op == ManagedOp::LoadField) ||
                (raw->code == Code::Ldflda) != (site.op == ManagedOp::FieldAddress) ||
                (raw->code == Code::Stfld) != (site.op == ManagedOp::StoreField)) {
                ctx.reject(method.id, offset);
            }
            if (raw->code == Code::Ldfld || raw->code == Code::Stfld || raw->code == Code::Ldflda) {
                ctx.charge(site.roots.size());
                if (valid_field(ctx, *raw, site, body.argument_count + body.local_count, method.id)) {
                    ctx.field_accesses.emplace(method.id, ins.y);
                } else if (raw->code == Code::Ldflda && site.binding.owner.kind == Kind::Value) {
                    // A nested projection already has a non-null receiver.
                    // It still needs its own field identity and permission.
                    ctx.reject(method.id, offset);
                }
            }
            if (site.op == ManagedOp::Leave || raw->code == Code::Leave) {
                if (site.op != ManagedOp::Leave || raw->code != Code::Leave ||
                    site.binding.symbol != raw->operand) ctx.reject(method.id, offset);
            }
            if (site.op == ManagedOp::Switch || raw->code == Code::Switch) {
                ctx.charge(site.switch_targets.size());
                if (site.op != ManagedOp::Switch || raw->code != Code::Switch ||
                    site.switch_targets != raw->targets || site.switch_fallthrough != raw->next_offset) {
                    ctx.reject(method.id, offset);
                }
            }
            if (memory_access(site.op) || memory_access(raw->code)) {
                ctx.charge(site.roots.size());
                if (!valid_access(ctx.table, *raw, site, body.argument_count + body.local_count)) {
                    ctx.reject(method.id, offset);
                }
            }
        } else if (memory_access(raw->code) || raw->code == Code::Ldfld || raw->code == Code::Stfld ||
                   raw->code == Code::Ldflda ||
                   raw->code == Code::Leave || raw->code == Code::Switch) {
            ctx.reject(method.id, offset);
        }
        ++raw;
    }
    if (managed != body.sites.size() || transfers != method.borrowed_calls) ctx.reject(method.id, 0);
}

// An immediate query consumes the address without transferring it.
// A forwarded parameter or nullable callee can still reopen this method.
bool isolated_queries(const Context& ctx, const ir::CheckedMethod& body, Id sources) {
    ctx.charge(body.instructions.size());
    for (Id i = 0; i < body.instructions.size(); ++i) {
        const auto& ins = body.instructions[i];
        if (ins.op != Op::Managed || ins.y >= body.sites.size()) continue;
        const auto& source = body.sites[ins.y];
        if (static_cast<Service>(source.binding.service) != Service::NullLocation) continue;
        if (!sources || i + 1 >= body.instructions.size()) return false;
        --sources;
        const auto& next = body.instructions[i + 1];
        if (next.op != Op::Managed || next.y >= body.sites.size()) return false;
        const auto& query = body.sites[next.y];
        if (source.op != ManagedOp::Call || query.op != ManagedOp::Call ||
            static_cast<Service>(query.binding.service) != Service::IsNullLocation ||
            query.count != 1 || query.source != source.destination ||
            query.binding.parameters.size() != 1 || !(query.binding.parameters[0] == source.result)) {
            return false;
        }
    }
    return sources == 0;
}

// Follow a single boolean within a block. Copying the test result or
// comparing it to zero preserves the relation. Any other operation breaks it.
struct Guard {
    Id slot = UINT32_MAX;
    Id test = UINT32_MAX;
    Id zero = UINT32_MAX;
    bool inverted = false;

    void step(const ir::Instruction& ins) {
        if (test == UINT32_MAX) return;
        if (ins.x != slot && (ins.op == Op::Move || ins.op == Op::ConvU1) && ins.y == test) {
            test = ins.x;
            zero = UINT32_MAX;
        } else if (ins.x != slot && ins.x != test && ins.op == Op::ConstI32 && ins.y == 0) {
            zero = ins.x;
        } else if (ins.x != slot && ins.op == Op::Ceq && zero != UINT32_MAX &&
                   ((ins.y == test && ins.z == zero) || (ins.z == test && ins.y == zero))) {
            test = ins.x;
            zero = UINT32_MAX;
            inverted = !inverted;
        } else {
            *this = {};
        }
    }

    Id clear(const ir::Instruction& branch, bool taken) const {
        if (test == UINT32_MAX || branch.x != test ||
            (branch.op != Op::Brtrue && branch.op != Op::Brfalse)) return UINT32_MAX;
        const bool value = (branch.op == Op::Brtrue) == taken;
        return value == inverted ? slot : UINT32_MAX;
    }
};

// The verifier already establishes types, stack shape and lifetimes.
// A store replaces the old origin. Joins union possible null origins
// without permitting a change of referent.
bool analyze(Context& ctx, const PlannedMethod& method) {
    const auto& body = method.checked;
    const auto& blocks = body.blocks;
    const auto& code = body.instructions;
    const Id slots = body.slot_count;
    auto reject = [&](Id offset) { ctx.reject(method.id, offset); };
    if (blocks.empty() || !slots || body.argument_count > slots ||
        body.local_count > slots - body.argument_count || body.locals.size() != body.local_count) reject(0);
    review_body(ctx, method);
    const Id first_stack = body.argument_count + body.local_count;
    ctx.charge(code.size() + (std::uint64_t{slots} + 2) * blocks.size());
    std::vector<Id> starts(code.size(), UINT32_MAX);
    std::vector<State> inputs(blocks.size());
    std::deque<Id> work{0};
    std::vector<std::uint8_t> queued(blocks.size());
    inputs[0].resize(slots);
    const auto incoming = ctx.arguments.find(method.id);
    if (incoming != ctx.arguments.end()) {
        if (incoming->second.size() != body.argument_count) reject(0);
        std::copy(incoming->second.begin(), incoming->second.end(), inputs[0].begin());
    }
    queued[0] = 1;
    Id position = 0;
    for (Id i = 0; i < blocks.size(); ++i) {
        const auto& block = blocks[i];
        if (!block.count || block.first != position || block.count > code.size() - position ||
            block.stack_height > slots - first_stack) reject(0);
        starts[position] = i;
        position += block.count;
    }
    if (position != code.size()) reject(0);
    const auto target_pc = [&](Id offset) -> Id {
        const auto it = std::lower_bound(code.begin(), code.end(), offset,
            [&](const ir::Instruction& ins, Id target) {
                ctx.charge(1);
                return ins.il_offset < target;
            });
        if (it == code.end() || it->il_offset != offset) reject(offset);
        return static_cast<Id>(it - code.begin());
    };
    const auto merge = [&](Id target, const State& state, Id clear = UINT32_MAX) {
        if (target >= code.size() || starts[target] == UINT32_MAX) reject(0);
        const Id next = starts[target];
        auto& input = inputs[next];
        ctx.charge(slots);
        bool changed = input.empty();
        if (changed) input.resize(slots);
        const Id live = first_stack + blocks[next].stack_height;
        for (Id i = 0; i < live; ++i) {
            if (!state[i] || i == clear) continue;
            if (input[i] && input[i] != state[i]) reject(code[target].il_offset);
            if (!input[i]) {
                input[i] = state[i];
                changed = true;
            }
        }
        if (changed && !queued[next]) {
            queued[next] = 1;
            work.push_back(next);
        }
    };

    // An exception can transfer control before a later rebinding. A
    // filter or cleanup can itself rebind a local before the next handler
    // or leave continuation. Join all possible frame origins at these
    // entries, never the evaluation stack or a branch's non-null proof.
    State unwind;
    std::vector<Id> resumes;
    bool changed_frame = !body.regions.empty();
    if (changed_frame) {
        ctx.charge(slots + body.regions.size() + body.sites.size());
        unwind = inputs[0];
        for (const auto& region : body.regions) {
            if (region.flags == 1) resumes.push_back(target_pc(region.type_or_filter));
            resumes.push_back(target_pc(region.handler_offset));
        }
        for (const auto& site : body.sites) {
            if (site.op == ManagedOp::Leave) resumes.push_back(target_pc(site.binding.symbol));
        }
    }
    bool returns_null = false;
    while (!work.empty() || changed_frame) {
        if (changed_frame) {
            changed_frame = false;
            for (const auto pc : resumes) merge(pc, unwind);
            if (work.empty()) break;
        }
        const Id index = work.front();
        work.pop_front();
        queued[index] = 0;
        const auto& block = blocks[index];
        ctx.charge(std::uint64_t{slots} + block.count);
        auto state = inputs[index];
        const Id end = block.first + block.count;
        Guard guard;
        for (Id pc = block.first; pc < end; ++pc) {
            const auto& ins = code[pc];
            const auto op = ins.op;
            const Id offset = ins.il_offset;
            const bool last = pc + 1 == end;
            if (op == Op::Br || conditional(op)) {
                if (!last) reject(offset);
                merge(ins.z, state, guard.clear(ins, true));
                if (op != Op::Br) merge(end, state, guard.clear(ins, false));
                break;
            }
            guard.step(ins);
            if (op == Op::Ret || op == Op::RetVoid) {
                if (!last || (op == Op::Ret && (ins.x >= slots || state[ins.x]))) reject(offset);
                break;
            }
            if (op != Op::Managed) {
                if (op != Op::Nop && op != Op::StoreStatic && ins.x < slots) state[ins.x] = 0;
                if (last) merge(end, state);
                continue;
            }
            if (ins.y >= body.sites.size()) reject(offset);
            const auto& site = body.sites[ins.y];
            const auto& binding = site.binding;
            const Id src = site.source;
            const Id dst = site.destination;
            if (src > slots || site.count > slots - src || site.il_offset != offset ||
                ins.x != src || ins.z != site.count ||
                (site.result.kind != Kind::Void && dst >= slots)) reject(offset);
            ctx.charge(site.count);
            const auto operation = static_cast<Service>(binding.service);
            const bool consumed = std::any_of(state.begin() + src, state.begin() + src + site.count,
                                               [](Id type) { return type != 0; });
            if (site.op == ManagedOp::Return) {
                if (!last) reject(offset);
                if (consumed) {
                    const auto& result = ctx.table.type(ctx.table.method(method.id).result);
                    if (site.count != 1 || method.id == ctx.plan.entry || result.element != 0x10 ||
                        result.arguments.size() != 1 || result.arguments.front() != state[src]) reject(offset);
                }
                returns_null |= consumed;
                break;
            }
            if (site.op == ManagedOp::Leave || site.op == ManagedOp::Switch) {
                if (!last || consumed) reject(offset);
                if (site.op == ManagedOp::Leave) {
                    if (body.regions.empty()) merge(target_pc(binding.symbol), state);
                } else if (site.switch_selector <= UINT32_MAX) {
                    const auto value = static_cast<Id>(site.switch_selector);
                    merge(target_pc(value < site.switch_targets.size() ? site.switch_targets[value] :
                                    site.switch_fallthrough), state);
                } else {
                    for (const auto il : site.switch_targets) merge(target_pc(il), state);
                    merge(target_pc(site.switch_fallthrough), state);
                }
                break;
            }
            bool nullable = false;
            if (operation == Service::NullLocation || site.op == ManagedOp::AddressNull) {
                nullable = true;
            } else if (site.op == ManagedOp::Copy) {
                if (consumed && (site.count != 1 || dst < body.argument_count ||
                    site.result.type != state[src])) reject(offset);
                nullable = consumed;
            } else if (site.op == ManagedOp::AddressCast) {
                if (consumed && (site.count != 1 || site.result.kind != Kind::ByRef || !site.result.type)) {
                    reject(offset);
                }
                nullable = consumed;
            } else if (site.op == ManagedOp::AddressAdd || site.op == ManagedOp::AddressSub) {
                if (consumed && (site.count != 2 || state[src + 1] ||
                    site.result.kind != Kind::ByRef || site.result.type != state[src])) {
                    reject(offset);
                }
                nullable = consumed;
            } else if (operation == Service::IsNullLocation) {
                if (consumed && (site.count != 1 || binding.parameters.size() != 1 ||
                    binding.parameters.front().type != state[src])) reject(offset);
                // Only the false edge of a test on this very copy proves
                // the original slot non-null. A join or store loses the proof.
                if (consumed && pc > block.first && code[pc - 1].op == Op::Managed) {
                    const auto& previous = body.sites[code[pc - 1].y];
                    if (previous.op == ManagedOp::Copy && previous.destination == src &&
                        previous.count == 1 && previous.source != dst) {
                        guard.slot = previous.source;
                        guard.test = dst;
                    }
                }
            } else if (consumed && (site.op == ManagedOp::LoadField || site.op == ManagedOp::StoreField ||
                                    site.op == ManagedOp::FieldAddress)) {
                if (!ctx.field_accesses.count({method.id, ins.y}) || state[src] != binding.owner.type ||
                    (site.count == 2 && state[src + 1])) reject(offset);
                // ldflda faults on a null receiver even at offset zero. Only
                // its successful result loses the possible null origin.
            } else if (nullable_byref_field(ctx.table, method.id, site)) {
                nullable = true;
            } else if (memory_access(site.op)) {
                for (Id i = 0; i < site.count; ++i) {
                    if (state[src + i] && (state[src + i] != binding.value.type ||
                        (i && site.op != ManagedOp::CopyObject))) reject(offset);
                }
            } else {
                if (consumed) ctx.forward(method.id, site, state);
                if (binding.transfer != ir::CallTransfer::Normal) reject(offset);
                nullable = (direct_byref_call(ctx.table, site) &&
                            (ctx.nullable.count(binding.symbol) ||
                             (!is_core(ctx.table, method.id) &&
                              ctx.unguarded_getters.count(binding.symbol)))) ||
                           (indirect_result(ctx.table, site) &&
                            (!ctx.nullable.empty() ||
                             (!is_core(ctx.table, method.id) && !ctx.unguarded_getters.empty())));
            }
            if (nullable && (site.result.kind != Kind::ByRef || !site.result.type)) reject(offset);
            if (site.result.kind != Kind::Void) state[dst] = nullable ? site.result.type : 0;
            if (nullable && dst < first_stack) {
                if (dst < body.argument_count || !(body.locals[dst - body.argument_count] == site.result)) {
                    reject(offset);
                }
                if (!unwind.empty() && !unwind[dst]) {
                    unwind[dst] = state[dst];
                    changed_frame = true;
                }
            }
            if (site.op == ManagedOp::Throw || site.op == ManagedOp::Rethrow ||
                site.op == ManagedOp::EndFilter || site.op == ManagedOp::EndFinally) {
                if (!last) reject(offset);
                break;
            }
            if (last) merge(end, state);
        }
    }
    return returns_null;
}

}  // namespace

void validate_null_borrows(const types::InstantiationTable& table,
                           const CallPlan& plan, Id& remaining) {
    Context ctx{table, plan, remaining};
    const auto& methods = plan.methods;
    ctx.charge(methods.size());
    // Most plans have no explicit null address to propagate. Check for
    // nonlocal uses before allocating an index for the whole call graph.
    Id callers_with_proof = 0;
    for (Id i = 0; i < methods.size(); ++i) {
        if (methods[i].borrowed_calls) {
            const auto calls = plan.borrow_calls.find(methods[i].id);
            if (calls == plan.borrow_calls.end() || calls->second.size() != methods[i].borrowed_calls) {
                ctx.reject(methods[i].id, 0);
            }
            ++callers_with_proof;
        }
        const auto& body = methods[i].checked;
        ctx.charge(body.sites.size());
        if (unguarded_core_getter(table, methods[i])) {
            ctx.unguarded_getters.insert(methods[i].id);
        }
        Id sources = 0;
        bool byref_fields = false;
        for (const auto& site : body.sites) {
            if (static_cast<Service>(site.binding.service) == Service::NullLocation) ++sources;
            if (site.op == ManagedOp::AddressNull || nullable_byref_field(table, methods[i].id, site)) {
                byref_fields = true;
            }
        }
        if (byref_fields || (sources && !isolated_queries(ctx, body, sources))) ctx.work.push_back(i);
    }
    if (!ctx.unguarded_getters.empty()) {
        ctx.charge(methods.size());
        std::set<Id> seeded(ctx.work.begin(), ctx.work.end());
        for (Id i = 0; i < methods.size(); ++i) {
            if (is_core(table, methods[i].id) || seeded.count(i)) continue;
            const auto& sites = methods[i].checked.sites;
            ctx.charge(sites.size());
            for (const auto& site : sites) {
                if ((direct_byref_call(table, site) &&
                     site.result.kind == Kind::ByRef &&
                     ctx.unguarded_getters.count(site.binding.symbol)) ||
                    indirect_result(table, site)) {
                    ctx.work.push_back(i);
                    seeded.insert(i);
                    break;
                }
            }
        }
    }
    if (callers_with_proof != plan.borrow_calls.size()) ctx.reject(plan.entry, 0);
    if (ctx.work.empty() && !callers_with_proof) return;
    ctx.charge(methods.size());
    ctx.queued.resize(methods.size());
    for (const auto source : ctx.work) ctx.queued[source] = 1;
    std::map<Id, std::vector<Id>> callers;
    std::vector<Id> indirect;
    for (Id i = 0; i < methods.size(); ++i) {
        const auto& method = methods[i];
        if (!ctx.positions.emplace(method.id, i).second) ctx.reject(method.id, 0);
        ctx.charge(method.checked.sites.size());
        for (const auto& site : method.checked.sites) {
            if (site.binding.service) continue;
            if (direct_byref_call(table, site) &&
                (site.result.kind == Kind::ByRef || site.binding.transfer != ir::CallTransfer::Normal)) {
                callers[site.binding.symbol].push_back(i);
            }
            if (indirect_result(table, site)) {
                indirect.push_back(i);
            }
        }
    }

    // A non-null return can still depend on a chain of lifetime proofs.
    // Check both endpoints even when no null source enters this subgraph.
    for (const auto& [caller, calls] : plan.borrow_calls) {
        ctx.charge(calls.size() + 1);
        const auto found = ctx.positions.find(caller);
        if (found == ctx.positions.end()) ctx.reject(plan.entry, 0);
        review_body(ctx, methods[found->second]);
        for (const auto& [offset, call] : calls) {
            const auto target = ctx.positions.find(call.binding().symbol);
            if (target == ctx.positions.end()) ctx.reject(caller, offset);
            review_body(ctx, methods[target->second]);
        }
    }

    // Both return and parameter summaries only grow. A newly discovered
    // nullable edge reopens affected methods, including recursive callers.
    while (!ctx.work.empty()) {
        const Id index = ctx.work.front();
        ctx.work.pop_front();
        ctx.queued[index] = 0;
        const auto& method = methods[index];
        if (!analyze(ctx, method) || !ctx.nullable.insert(method.id).second) continue;
        const auto& incoming = callers[method.id];
        ctx.charge(incoming.size());
        for (const Id caller : incoming) ctx.enqueue(caller);
        if (ctx.nullable.size() == 1) {
            ctx.charge(indirect.size());
            for (const Id caller : indirect) ctx.enqueue(caller);
        }
    }
}

}  // namespace novaclr::prepare
