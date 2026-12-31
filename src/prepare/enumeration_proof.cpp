#include "enumeration_proof.h"
#include "cursor_proof.h"

#include "il/decode.h"
#include "types/assignability.h"
#include "types/dispatch_map.h"

#include <algorithm>
#include <map>
#include <set>

namespace novaclr::prepare {
namespace {

using Id = std::uint32_t;
using il::Code;
using ir::Kind;
using ir::ManagedOp;
using types::InstantiationTable;

// The extra reference allocations permitted in the initialization prefix
// have no arguments, callbacks, or writes. Require a chain ending directly
// in the authenticated System.Object constructor.
bool empty_constructor(InstantiationTable& table, Id constructor) {
    const auto& method = table.method(constructor);
    const auto def = method.definition;
    if (!method.parameters.empty() || table.initializer(method.owner) ||
        table.base_type(method.owner) != table.core_type("Object")) {
        return false;
    }
    const auto& image = table.scope().image(def.image);
    const auto info = image.method(def.token);
    if (!info.rva || info.impl_flags || info.name != ".ctor") {
        return false;
    }
    const auto body = image.body(def.token);
    if (body.has_eh || body.il.size != 7) {
        return false;
    }
    const auto code = il::decode(body.il);
    if (code.size() != 3 || code[0].code != Code::Ldarg || code[0].operand ||
        code[1].code != Code::Call || code[2].code != Code::Ret) {
        return false;
    }
    const auto& target = table.method(table.bind_method(constructor, code[1].operand));
    return target.owner == table.core_type("Object") && target.parameters.empty() &&
           table.scope().image(target.definition.image).method(target.definition.token).name == ".ctor";
}

bool direct_read(InstantiationTable& table, Id id) {
    const auto& m = table.method(id);
    if (!m.parameters.empty() || (m.flags & 0x2410u)) return false;
    const auto& image = table.scope().image(m.definition.image);
    const auto method = image.method(m.definition.token);
    if (!method.rva || method.impl_flags) return false;
    const auto raw = image.body(m.definition.token);
    if (raw.has_eh || raw.il.size > 16) return false;
    const auto code = il::decode(raw.il);
    return code.size() == 3 && code[0].code == Code::Ldarg && !code[0].operand &&
           code[1].code == Code::Ldfld && code[2].code == Code::Ret;
}

// A closed class or a Fresh snapshot does not identify an allocation.
// Follow the receiver through plain slot copies in the branch-free prefix.
// No field load, even one with the same declared type, creates an alias.
std::set<Id> private_uses(const ir::CheckedMethod& body, bool incoming) {
    std::set<Id> calls;
    std::vector<bool> owner(body.slot_count);
    if (incoming && !owner.empty()) owner.front() = true;
    std::size_t site_index = 0;
    for (const auto& ins : body.instructions) {
        if (ins.op == ir::Op::Move || ins.op == ir::Op::Move64) {
            owner.at(ins.x) = owner.at(ins.y);
        } else if (ins.op == ir::Op::Managed) {
            if (site_index >= body.sites.size()) return {};
            const auto& site = body.sites[site_index++];
            if (site.il_offset != ins.il_offset) return {};
            const bool first = site.count && site.source < owner.size() && owner[site.source];
            if ((site.op == ManagedOp::Call || site.op == ManagedOp::CallVirt) && first) {
                if (site.count > owner.size() - site.source) return {};
                for (Id j = 1; j < site.count; ++j) if (owner[site.source + j]) return {};
                calls.insert(site.il_offset);
            }
            if (site.result.kind != Kind::Void && site.destination < owner.size()) {
                owner[site.destination] = (!incoming && site_index == 1 && site.op == ManagedOp::NewObject) ||
                                          (site.op == ManagedOp::Copy && first);
            }
        } else if (ins.op != ir::Op::Nop && ins.x < owner.size()) {
            owner[ins.x] = false;
        }
    }
    return calls;
}

}  // namespace

void EnumerationProof::observe(InstantiationTable& table, Id entry, ir::CheckedMethod& body,
                               FieldFacts& facts, bool exclusive) {
    if (!enabled_ || invalidated_) return;
    const bool has_proof = entry_ || producer_ || !sequence_.bodies.empty();
    if (!exclusive) {
        if (has_proof) invalidated_ = true;
        return;
    }
    if (!observed_.insert(entry).second) {
        // Revisiting an entry or consumer after assumptions were exported
        // invalidates this optimistic pass so the conservative retry runs.
        if (has_proof) invalidated_ = true;
        return;
    }
    const bool consumer = entry == pending_;
    if (consumer) pending_ = 0;
    if (!consumer && !producer_) sequence_ = facts.refine(entry, body);
    if (producer_ && !consumer) {
        return;
    }
    const auto& root = table.method(entry);
    const auto core = table.scope().core_library();
    if (!core || root.definition.image == *core || !(root.flags & 0x10) ||
        table.type(root.result).element != 8 || body.sites.empty() ||
        (consumer && root.parameters.empty())) {
        return;
    }
    Id collection = collection_;
    if (!consumer) {
        if (body.sites.front().op != ManagedOp::NewObject) {
            return;
        }
        const auto& allocation = table.method(body.sites.front().binding.symbol);
        if (body.sites.front().binding.service || !body.sites.front().binding.constructor ||
            body.sites.front().result.kind != Kind::Ref || !allocation.parameters.empty()) {
            return;
        }
        collection = allocation.owner;
        ctor_ = body.sites.front().binding.symbol;
        operations_.clear();
        steps_.clear();
    }
    for (std::size_t i = consumer ? 1 : 0; i < root.parameters.size(); ++i) {
        if (table.type(root.parameters[i]).element != 8) {
            return;
        }
    }
    const auto& arguments = table.type(collection).arguments;
    if (arguments.size() > 1 || table.initializer(root.owner) ||
        table.initializer(table.module_type(root.definition.image))) {
        return;
    }
    const auto private_calls = private_uses(body, consumer);

    // A single allocation, a straight-line prefix, and one enumerator
    // stored in a dedicated local. Reject even conditional writes after
    // capture, writable aliases, static storage, callbacks and new calls.
    const auto& image = table.scope().image(root.definition.image);
    const auto code = il::decode(image.body(root.definition.token).il);
    std::map<Id, const ir::ManagedSite*> sites;
    for (const auto& site : body.sites) {
        sites.emplace(site.il_offset, &site);
    }
    std::set<Id> jumps;
    for (const auto& ins : code) {
        if (!ins.prefixes.empty()) {
            return;
        }
        if ((ins.code >= Code::Br && ins.code <= Code::BltUn) || ins.code == Code::Leave) {
            jumps.insert(ins.operand);
        }
    }
    for (const auto& region : body.regions) {
        if (region.flags != 2 && region.flags != 0) {
            return;
        }
        jumps.insert(region.handler_offset);
    }

    Id enumerator = UINT32_MAX;
    Id transfer = 0, transfer_offset = 0, factory = 0;
    std::set<Id> uses;
    bool created = consumer;
    bool branched = false;
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto& ins = code[i];
        const auto item = sites.find(ins.il_offset);
        const auto* site = item == sites.end() ? nullptr : item->second;
        const bool captured = enumerator != UINT32_MAX;
        if (transfer) {
            // After handing the collection to a consumer, only allow
            // scalar return plumbing and catch/leave.
            switch (ins.code) {
            case Code::Ret: case Code::Pop: case Code::Nop: case Code::Stloc:
            case Code::Ldloc: case Code::LdcI4: case Code::Leave:
                continue;
            default:
                return;
            }
        }
        if ((ins.code >= Code::Br && ins.code <= Code::BltUn) || ins.code == Code::Leave) {
            if (!captured) {
                if (consumer || !body.regions.empty() || ins.code == Code::Leave) return;
                branched = true;
            }
            continue;
        }
        switch (ins.code) {
        case Code::Nop: case Code::Ldarg: case Code::LdcI4: case Code::Dup:
        case Code::Pop: case Code::Ldloc: case Code::Ldnull: case Code::Ldfld:
        case Code::Add: case Code::Sub: case Code::Mul: case Code::And: case Code::Or:
        case Code::AddOvf: case Code::SubOvf: case Code::MulOvf:
        case Code::Xor: case Code::Ceq: case Code::Cgt: case Code::Clt: case Code::Neg:
            break;
        case Code::Stloc:
            if (ins.operand == enumerator) {
                return;
            }
            break;
        case Code::Ldloca:
            if (captured || ins.operand >= body.locals.size() || body.locals[ins.operand].kind != Kind::Value) {
                return;
            }
            break;
        case Code::Initobj:
            if (captured) {
                return;
            }
            break;
        case Code::Stfld:
            if (captured || !site || site->op != ManagedOp::StoreField ||
                site->binding.owner.type == collection ||
                (site->binding.value.kind == Kind::Ref &&
                 types::can_cast(table, collection, site->binding.value.type))) {
                return;
            }
            break;
        case Code::Newobj:
            if (consumer || captured || !site || site->op != ManagedOp::NewObject) {
                return;
            }
            if (site == &body.sites.front()) {
                created = true;
            } else if (!empty_constructor(table, site->binding.symbol)) {
                return;
            }
            break;
        case Code::Call: {
            if (!created || !site || site->op != ManagedOp::Call || site->binding.service ||
                site->binding.owner.kind != Kind::Void) {
                return;
            }
            const auto& target = table.method(site->binding.symbol);
            if (target.parameters.empty() && table.type(target.result).element == 1) {
                break; // No argument path to the private owner or cursor.
            }
            if (consumer || captured || target.definition.image != root.definition.image) {
                return;
            }
            const auto scalar = [&](Id id) { return table.type(id).element == 8; };
            if (!arguments.empty() && target.result == arguments.front() &&
                std::all_of(target.parameters.begin(), target.parameters.end(), scalar)) {
                break; // A scalar-only factory cannot obtain the unescaped collection.
            }
            if ((!branched && !private_calls.count(ins.il_offset)) || !scalar(target.result) ||
                target.parameters.empty() || site->input_facts.empty() ||
                site->input_facts.front().object_type != collection ||
                !std::all_of(target.parameters.begin() + 1, target.parameters.end(), scalar) ||
                site->binding.symbol == entry ||
                (!branched && !jumps.empty() && *jumps.begin() <= ins.il_offset)) {
                return;
            }
            transfer = site->binding.symbol;
            transfer_offset = ins.il_offset;
            break;
        }
        case Code::Callvirt: {
            if (!created || !site || site->op != ManagedOp::CallVirt || site->binding.service) {
                return;
            }
            const auto& target = table.method(site->binding.symbol);
            if (captured) {
                if (!target.parameters.empty() || !i || code[i-1].code != Code::Ldloc ||
                    code[i-1].operand != enumerator ||
                    jumps.count(ins.il_offset)) {
                    return;
                }
                uses.insert(site->binding.symbol);
                break;
            }
            if ((!branched && !private_calls.count(ins.il_offset)) || site->input_facts.empty() ||
                site->input_facts.front().object_type != collection) {
                return;
            }
            const auto implementation = types::resolve_virtual(table, site->binding.symbol, collection).method;
            const auto& actual = table.method(implementation);
            if (!consumer && actual.parameters.size() == 1 && table.type(actual.result).element == 1) {
                const auto item_type = actual.parameters.front();
                if ((!arguments.empty() && item_type != arguments.front()) || table.type(item_type).element == 0x10 ||
                    (!table.is_value_type(item_type) && types::can_cast(table, collection, item_type))) return;
                operations_.push_back(implementation);
                steps_.emplace(ins.il_offset, implementation);
            } else if (actual.parameters.empty() && site->result.kind == Kind::Ref) {
                if (branched) return;
                factory = implementation;
                if (i + 1 == code.size() || code[i+1].code != Code::Stloc ||
                    (!jumps.empty() && *jumps.begin() <= code[i+1].il_offset)) {
                    return;
                }
                enumerator = code[++i].operand;
                for (const auto& region : body.regions) {
                    if (region.try_offset <= code[i].il_offset) {
                        return;
                    }
                }
            } else if (!direct_read(table, implementation)) {
                return;
            }
            break;
        }
        case Code::Ret: case Code::Endfinally:
            if (!captured) {
                return;
            }
            break;
        default:
            return;
        }
    }
    if (transfer) {
        for (const auto& region : body.regions) {
            if (region.flags || region.handler_offset <= transfer_offset) {
                return;
            }
        }
        if (branched) {
            // The linear scan alone cannot count mutations or prove aliases
            // through a loop. Use the actual control flow up to the transfer.
            auto prefix = facts.refine(entry, body, transfer_offset);
            if (prefix.fields.empty()) return;
            prefix_ = true;
            sequence_ = std::move(prefix);
            operations_.clear();
            steps_.clear();
        }
        producer_ = entry;
        collection_ = collection;
        pending_ = transfer;
        return;
    }
    if (!factory || uses.empty()) return;
    auto replay = prefix_ ? ObjectSequence{} : facts.sequence(ctor_, operations_);
    const auto& fields = prefix_ ? sequence_.fields : replay.fields;
    if (fields.empty()) return;
    CursorProof cursor(table, collection, fields);
    if (!cursor.prove(factory, uses)) return;
    version_field_ = cursor.version;
    snapshot_field_ = cursor.saved;
    size_ = cursor.size;
    empty_ = cursor.empty();
    if (cursor.terminal) terminal_ = {ir::FactKind::I32, *cursor.terminal};
    if (!empty_) version_ = fields.at(version_field_);
    if (!prefix_) sequence_ = std::move(replay);
    entry_ = consumer ? producer_ : entry;
    consumer_ = entry;
    advance_ = cursor.advance;
    enumerate_ = factory;
    count_ = cursor.count;
    move_ = cursor.move;
}

void EnumerationProof::configure(Id method, il::ManagedInput& input) {
    if (!sequence_.bodies.count(method) && (!entry_ ||
        (method != consumer_ && method != enumerate_ && method != move_))) {
        return;
    }
    active_ = method;
    const auto ranks = sequence_.arguments_by_method.find(method);
    if (ranks != sequence_.arguments_by_method.end() && ranks->second.size() == input.arguments.size()) {
        if (input.argument_facts.empty()) input.argument_facts.resize(input.arguments.size());
        if (ranks->second.size() == input.argument_facts.size()) {
            for (std::size_t i = 0; i < ranks->second.size(); ++i) {
                const auto observed = ranks->second[i];
                if (observed.order_key) input.argument_facts[i] = observed;
            }
        }
    }
    refined_ |= method == consumer_;
    context_ = input.field_context;
    fallback_ = input.field_step;
    input.field_context = this;
    input.field_step = [](void* data, ManagedOp op, const ir::ManagedBinding& binding,
                          ir::Fact* slots, Id frame, Id pop) {
        auto& self = *static_cast<EnumerationProof*>(data);
        const auto other = self.fallback_ ? self.fallback_(self.context_, op, binding, slots, frame, pop) : ir::Fact{};
        const auto id = binding.symbol;
        if (self.empty_ && self.active_ == self.consumer_ &&
            op == ManagedOp::CallVirt && id == self.advance_) {
            return self.terminal_;
        }
        if (op == ManagedOp::LoadField && pop == 1) {
            if (self.version_field_ && self.active_ == self.move_ &&
                (id == self.version_field_ || id == self.snapshot_field_)) {
                return ir::Fact{ir::FactKind::I32, self.version_};
            }
            const auto found = self.sequence_.loads.find({self.active_, id});
            if (found != self.sequence_.loads.end() && (found->second.kind == ir::FactKind::I32 ||
                found->second.kind == ir::FactKind::BelowUnsigned)) {
                return found->second;
            }
        }
        if (op == ManagedOp::Call && !binding.service) {
            if (self.count_ && self.active_ == self.enumerate_ && id == self.count_) {
                return ir::Fact{ir::FactKind::I32, self.size_};
            }
            const auto found = self.sequence_.results.find({self.active_, id});
            if (found != self.sequence_.results.end() && (found->second.kind == ir::FactKind::I32 ||
                found->second.kind == ir::FactKind::I32AtLeast)) {
                return found->second;
            }
        }
        return other;
    };
}

void EnumerationProof::transfer(Id method, ir::CheckedMethod& body) const {
    if (!sequence_.bodies.count(method)) return;
    for (auto& site : body.sites) {
        if ((site.op != ManagedOp::Call && site.op != ManagedOp::CallVirt) || site.binding.service) continue;
        const auto found = sequence_.arguments.find({method, site.il_offset, site.binding.symbol});
        if (found == sequence_.arguments.end() || found->second.size() != site.input_facts.size()) continue;
        for (std::size_t i = 0; i < site.input_facts.size(); ++i) {
            const auto fact = found->second[i];
            auto& existing = site.input_facts[i];
            if ((fact.kind == ir::FactKind::Array || fact.kind == ir::FactKind::I32 ||
                fact.kind == ir::FactKind::I32AtLeast ||
                (fact.kind == ir::FactKind::NonNull && fact.element_type)) &&
                (existing.kind == ir::FactKind::Unknown || existing.kind == ir::FactKind::NonNull ||
                 (existing.kind == ir::FactKind::BelowUnsigned && fact.kind == ir::FactKind::I32) ||
                 (existing.kind == ir::FactKind::MaybeArray &&
                  existing.element_type == fact.element_type) ||
                 existing.kind == ir::FactKind::I32AtLeast)) existing = fact;
        }
    }
}

bool EnumerationProof::validate(const CallPlan& plan) const {
    if (invalidated_) {
        return false;
    }
    if (!entry_ && sequence_.bodies.empty()) {
        return true;
    }
    if (plan.entry == move_ || plan.entry == enumerate_ || sequence_.bodies.count(plan.entry)) {
        return false;
    }
    for (const auto& type : plan.types) {
        const auto init = type.initializer;
        if (init && (init == consumer_ || init == move_ || init == enumerate_ ||
                     sequence_.bodies.count(init))) {
            return false;
        }
    }
    // No other caller may enter a body under these assumptions. Check the
    // final set, including dispatch targets introduced by later allocations.
    const auto check = [&](Id caller, Id offset, Id target, bool dispatched) {
        const bool unobserved = sequence_.bodies.count(target) &&
            !(dispatched && caller == entry_ && steps_.count({offset, target})) &&
            !sequence_.edges.count({caller, offset, target});
        const bool invalid = dispatched
            ? ((target == move_ || target == enumerate_) && caller != consumer_) ||
                  target == consumer_
            : (target == consumer_ && caller != entry_) || target == move_ || target == enumerate_;
        return !(invalid || unobserved);
    };
    for (const auto& [key, target] : plan.dispatch.targets()) {
        if (!check(std::get<0>(key), std::get<1>(key), target.method, true)) return false;
    }
    for (const auto& method : plan.methods) {
        if (const auto* factory = plan.dispatch.factory(method.id)) {
            for (const auto& item : factory->targets) {
                if (item.constructor == consumer_ || item.constructor == move_ ||
                    item.constructor == enumerate_ || sequence_.bodies.count(item.constructor)) {
                    return false;
                }
            }
        }
        for (const auto& site : method.checked.sites) {
            if (site.binding.service) {
                continue;
            }
            if (site.op == ManagedOp::Call || site.op == ManagedOp::CallVirt ||
                site.op == ManagedOp::NewObject ||
                site.op == ManagedOp::LoadFunction || site.op == ManagedOp::LoadVirtualFunction) {
                if (!check(method.id, site.il_offset, site.binding.symbol, false)) return false;
            } else if (site.op == ManagedOp::InvokeDelegate || site.op == ManagedOp::CallIndirect) {
                return false;
            }
        }
    }
    return true;
}

}  // namespace novaclr::prepare
