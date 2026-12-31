#include "il/borrow.h"

#include <algorithm>
#include <deque>

namespace novaclr::il {
namespace {
using Index = std::uint32_t;
using ir::Kind;

constexpr Index max_stored_cells = 1u << 17;
constexpr Index max_transfer_cells = 1u << 20;

[[noreturn]] void reject(const Decoded& ins, const char* reason, Error code = Error::Unsupported) {
    throw Failure{code, reason, unknown_offset, ins.il_offset};
}

// Poison survives a join. A previously safe return must be checked again
// if another path reaches it with a shorter lifetime or weaker access.
struct Source {
    ReturnOrigins origins;
    bool unknown = true;
    bool frame = false;
    bool reference = false;
    bool aggregate = false;
    // Frame addresses name slots, not snapshots of their contents. Only
    // slots with a tracked id may be used as field receivers.
    std::uint64_t locations = 0;
    // Nonzero only when every readonly source is encapsulated by the
    // same verified readonly value type. Never applies to raw addresses.
    Index readonly_owner = 0;
    bool token = false;

    bool has_pointer() const {
        return origins.arguments || origins.objects || origins.embedded || origins.indirect ||
               origins.heap_object;
    }

    bool join(const Source& other) {
        const auto before = origins;
        const auto slots = locations;
        const auto wrapper = readonly_owner;
        if (other.origins.readonly) {
            if (!origins.readonly) readonly_owner = other.readonly_owner;
            else if (readonly_owner != other.readonly_owner) readonly_owner = 0;
        }
        locations |= other.locations;
        const bool change = (token && !other.token) || (!unknown && other.unknown) || (!frame && other.frame) ||
                            (!reference && other.reference) || (!aggregate && other.aggregate);
        unknown |= other.unknown;
        frame |= other.frame;
        reference |= other.reference;
        aggregate |= other.aggregate;
        token &= other.token;
        origins.arguments |= other.origins.arguments;
        origins.objects |= other.origins.objects;
        origins.values |= other.origins.values;
        origins.embedded |= other.origins.embedded;
        origins.indirect |= other.origins.indirect;
        origins.heap_object |= other.origins.heap_object;
        origins.empty_value |= other.origins.empty_value;
        origins.null_location |= other.origins.null_location;
        origins.null_aliases |= other.origins.null_aliases;
        origins.readonly |= other.origins.readonly;
        return change || slots != locations || wrapper != readonly_owner ||
               origins.heap_object != before.heap_object || origins.empty_value != before.empty_value ||
               origins.null_location != before.null_location || origins.indirect != before.indirect ||
               origins.arguments != before.arguments || origins.objects != before.objects ||
               origins.values != before.values || origins.embedded != before.embedded ||
               origins.readonly != before.readonly || origins.null_aliases != before.null_aliases;
    }
};

Source incoming(ir::ValueType type, Index argument) {
    const auto bit = std::uint64_t{1} << argument;
    switch (type.kind) {
    case Kind::ByRef: {
        Source address{{bit, 0, 0, 0, type.readonly_byref}, false};
        address.origins.null_aliases = bit;
        return address;
    }
    case Kind::Value: return {{0, bit, 0}, false, false, false, true};
    case Kind::Ref: return {{0, 0, bit}, false, false, true};
    default: return {};
    }
}

struct Entry {
    std::vector<Source> slots;
    bool reached = false;
    bool queued = false;
};

bool scalar(Kind kind) {
    return kind == Kind::I32 || kind == Kind::I64 || kind == Kind::NativeInt ||
           kind == Kind::F32 || kind == Kind::F64;
}

void charge(Index& budget, std::size_t cost, const Decoded& ins) {
    if (cost > budget) reject(ins, "Borrow analysis limit exceeded", Error::LimitExceeded);
    budget -= static_cast<Index>(cost);
}

// The callee's masks name its formals. Substitute the actual origins
// before joining them, including repeated arguments and aliases.
Source returned_address(const ir::ManagedBinding& call, const ReturnOrigins& proof,
                        std::vector<Source>& state, std::size_t storage, const Decoded& ins,
                        bool allow_readonly_span_ref) {
    const bool ref_instance = call.owner.kind == Kind::Ref && call.owner.type != 0 &&
                              !call.owner.readonly_byref && !call.readonly_receiver;
    if (call.owner.kind != Kind::Void && !ref_instance) {
        reject(ins, "Unproven direct borrow result");
    }
    const std::size_t receiver = ref_instance ? 1u : 0u;
    const auto count = call.parameters.size() + receiver;
    if (count > 64 || state.size() < storage + count || proof.values ||
        (!proof.arguments && !proof.objects && !proof.embedded && !proof.heap_object && !proof.null_location) ||
        (proof.null_aliases & ~proof.arguments) ||
        proof.indirect || proof.empty_value ||
        (proof.readonly && !call.value.readonly_byref && !allow_readonly_span_ref) ||
        (count < 64 && ((proof.arguments | proof.objects | proof.embedded) >> count))) {
        reject(ins, "Unproven direct borrow result");
    }
    Source result{{}, false};
    result.origins.null_location = proof.null_location;
    result.origins.heap_object = proof.heap_object;
    result.origins.readonly = call.value.readonly_byref || proof.readonly;
    const auto base = state.size() - count;
    for (std::size_t i = 0; i < count; ++i) {
        const auto bit = std::uint64_t{1} << i;
        const auto formal = (ref_instance && i == 0) ? call.owner : call.parameters[i - receiver];
        auto actual = state[base + i];
        const bool embedded = (proof.embedded & bit) != 0;
        if (actual.frame || actual.locations ||
            (formal.kind != Kind::Value && actual.aggregate) ||
            (!scalar(formal.kind) && formal.kind != Kind::Ref && formal.kind != Kind::ByRef &&
             formal.kind != Kind::Value)) {
            reject(ins, "Unproven direct borrow argument");
        }
        if (!((proof.arguments | proof.objects | proof.embedded) & bit)) continue;
        if (embedded) {
            if ((proof.arguments & bit) || (proof.objects & bit) ||
                formal.kind != Kind::Value || !actual.aggregate || actual.unknown ||
                actual.reference || actual.origins.null_location ||
                (!actual.origins.values && !actual.origins.empty_value && !actual.has_pointer())) {
                reject(ins, "Missing caller-owned borrow argument");
            }
            actual.aggregate = false;
            actual.readonly_owner = 0;
            actual.origins.embedded |= actual.origins.values;
            actual.origins.values = 0;
            actual.origins.null_aliases = 0;
            if (actual.origins.empty_value) {
                actual.origins.empty_value = false;
                actual.origins.null_location = true;
            }
            result.join(actual);
            continue;
        }
        const bool object = (proof.objects & bit) != 0;
        if (actual.unknown || actual.reference != object ||
            formal.kind != (object ? Kind::Ref : Kind::ByRef) ||
            (object && (proof.arguments & bit)) || (!actual.has_pointer() && !actual.origins.null_location)) {
            reject(ins, "Missing caller-owned borrow argument");
        }
        actual.reference = false;
        if (!(proof.null_aliases & bit)) {
            actual.origins.null_location = false;
            actual.origins.null_aliases = 0;
        }
        actual.origins.readonly |= formal.readonly_byref;
        result.join(actual);
    }
    const bool readonly_heap_ref = allow_readonly_span_ref && result.origins.heap_object &&
        !result.origins.arguments && !result.origins.objects && !result.origins.values &&
        !result.origins.embedded && !result.origins.indirect && !result.origins.empty_value;
    if (result.origins.readonly && !call.value.readonly_byref && !readonly_heap_ref) {
        reject(ins, "Direct call cannot grant a new borrow");
    }
    state.resize(base);
    return result;
}

Source returned_value(const ir::ManagedBinding& call, const ReturnOrigins& proof,
                      std::vector<Source>& state, std::size_t storage, const Decoded& ins,
                      Index& remaining) {
    const bool ref_instance = call.owner.kind == Kind::Ref && call.owner.type != 0 &&
                              !call.owner.readonly_byref && !call.readonly_receiver;
    const bool value_instance = call.owner.kind == Kind::Value && call.owner.type != 0 &&
                                !call.owner.readonly_byref;
    if (call.owner.kind != Kind::Void && !ref_instance && !value_instance) {
        reject(ins, "Unproven direct borrowed value result");
    }
    const std::size_t receiver = (ref_instance || value_instance) ? 1u : 0u;
    const auto arity = call.parameters.size() + receiver;
    if (arity > 64 || state.size() < storage + arity ||
        proof.null_location || proof.null_aliases ||
        (!proof.arguments && !proof.objects && !proof.values && !proof.embedded &&
         !proof.indirect && !proof.heap_object && !proof.empty_value) ||
        (proof.readonly && proof.readonly_owner != call.value.type) ||
        (arity < 64 &&
         ((proof.arguments | proof.objects | proof.values | proof.embedded | proof.indirect) >> arity))) {
        reject(ins, "Unproven direct borrowed value result");
    }
    Source result{{}, false, false, false, true};
    result.origins.heap_object = proof.heap_object;
    result.origins.empty_value = proof.empty_value;
    result.origins.readonly = proof.readonly;
    result.readonly_owner = proof.readonly ? proof.readonly_owner : 0;
    const auto base = state.size() - arity;
    for (std::size_t i = 0; i < arity; ++i) {
        const auto bit = std::uint64_t{1} << i;
        const ir::ValueType formal = (ref_instance && i == 0)
            ? call.owner
            : (value_instance && i == 0)
                ? ir::ValueType{Kind::ByRef, call.owner.type, call.readonly_receiver}
                : call.parameters[i - receiver];
        auto actual = state[base + i];
        if (actual.origins.null_location ||
            (!scalar(formal.kind) && formal.kind != Kind::Ref && formal.kind != Kind::ByRef &&
             formal.kind != Kind::Value)) {
            reject(ins, "Unproven direct borrowed value argument");
        }
        const bool arg_ref = (proof.arguments & bit) != 0;
        const bool obj_ref = (proof.objects & bit) != 0;
        const bool val_ref = (proof.values & bit) != 0;
        const bool emb_ref = (proof.embedded & bit) != 0;
        const bool ind_ref = (proof.indirect & bit) != 0;
        if (!arg_ref && !obj_ref && !val_ref && !emb_ref && !ind_ref) {
            if (value_instance && i == 0) {
                if (actual.unknown || actual.reference || actual.aggregate ||
                    (actual.frame ? (!actual.locations || actual.has_pointer()) : actual.locations != 0)) {
                    reject(ins, "Unproven direct borrowed value argument");
                }
            } else if (actual.frame || actual.locations) {
                reject(ins, "Unproven direct borrowed value argument");
            }
            continue;
        }
        if (actual.unknown ||
            (static_cast<int>(arg_ref) + static_cast<int>(obj_ref) +
             static_cast<int>(val_ref) + static_cast<int>(emb_ref) +
             static_cast<int>(ind_ref)) > 1) {
            reject(ins, "Ambiguous direct borrowed value argument");
        }
        if (ind_ref) {
            if (formal.kind != Kind::ByRef || actual.reference || actual.aggregate) {
                reject(ins, "Missing caller-owned indirect borrow argument");
            }
            const bool readonly_addr = actual.origins.readonly || formal.readonly_byref;
            if (actual.frame) {
                if (!actual.locations || actual.has_pointer()) {
                    reject(ins, "Ambiguous frame receiver for indirect borrow");
                }
                Source merged{{}, false, false, false, true};
                bool any_slot = false;
                Index slot = 0;
                for (auto mask = actual.locations; mask; mask >>= 1) {
                    charge(remaining, 1, ins);
                    if (mask & 1) {
                        auto object = state[slot];
                        if (object.unknown || !object.aggregate || object.frame || object.reference ||
                            object.origins.null_location ||
                            (!object.origins.values && !object.origins.empty_value && !object.has_pointer())) {
                            reject(ins, "Missing incoming value for indirect borrow receiver");
                        }
                        if ((readonly_addr || object.origins.readonly) &&
                            (!proof.readonly || proof.readonly_owner != call.value.type)) {
                            reject(ins, "Direct call cannot widen readonly borrowed value");
                        }
                        object.origins.embedded |= object.origins.values;
                        object.origins.values = 0;
                        object.origins.null_aliases = 0;
                        object.origins.readonly |= readonly_addr || proof.readonly;
                        object.readonly_owner = proof.readonly ? proof.readonly_owner : 0;
                        object.aggregate = true;
                        if (!any_slot) {
                            merged = object;
                            any_slot = true;
                        } else {
                            merged.join(object);
                        }
                    }
                    ++slot;
                }
                if (!any_slot) reject(ins, "Missing frame slot for indirect borrow receiver");
                if (merged.origins.readonly &&
                    (!proof.readonly || proof.readonly_owner != call.value.type)) {
                    reject(ins, "Direct call cannot widen readonly borrowed value");
                }
                merged.readonly_owner = proof.readonly ? proof.readonly_owner : 0;
                result.join(merged);
            } else {
                if (actual.locations || !actual.origins.arguments || actual.origins.objects ||
                    actual.origins.heap_object || actual.origins.embedded ||
                    actual.origins.indirect || actual.origins.values) {
                    reject(ins, "Missing caller-owned indirect borrow receiver");
                }
                if (readonly_addr && (!proof.readonly || proof.readonly_owner != call.value.type)) {
                    reject(ins, "Direct call cannot widen readonly borrowed value");
                }
                Source derived{{}, false, false, false, true};
                derived.origins.indirect = actual.origins.arguments;
                derived.origins.readonly = readonly_addr || proof.readonly;
                derived.readonly_owner = proof.readonly ? proof.readonly_owner : 0;
                result.join(derived);
            }
            continue;
        }
        if (actual.frame || actual.locations) {
            reject(ins, "Unproven direct borrowed value argument");
        }
        if (arg_ref) {
            if (formal.kind != Kind::ByRef || actual.reference || actual.aggregate || !actual.has_pointer()) {
                reject(ins, "Missing caller-owned borrow argument");
            }
            actual.origins.readonly |= formal.readonly_byref;
        } else if (obj_ref) {
            if (formal.kind != Kind::Ref || !actual.reference || actual.aggregate || !actual.has_pointer()) {
                reject(ins, "Missing caller-owned object borrow argument");
            }
            actual.reference = false;
        } else {
            if (formal.kind != Kind::Value || !actual.aggregate || actual.reference ||
                (!actual.origins.values && !actual.origins.empty_value && !actual.has_pointer())) {
                reject(ins, "Missing caller-owned aggregate borrow argument");
            }
            if (emb_ref) {
                actual.origins.embedded |= actual.origins.values;
                actual.origins.values = 0;
            }
        }
        if (actual.origins.readonly && (!proof.readonly || proof.readonly_owner != call.value.type)) {
            reject(ins, "Direct call cannot widen readonly borrowed value");
        }
        actual.aggregate = true;
        actual.origins.null_aliases = 0;
        actual.readonly_owner = proof.readonly ? proof.readonly_owner : 0;
        result.join(actual);
    }
    state.resize(base);
    return result;
}

}  // namespace

bool copies_constructor_inputs(const std::vector<Decoded>& code, Index parameters, Index& remaining) {
    // Track the receiver separately so its address can be a destination,
    // never a source. The ordinary verifier checks field ownership and types.
    enum class Location { Receiver, Input };
    struct Path {
        std::vector<Location> stack;
        bool reached = false;
        bool stored = false;
    };
    if (code.empty()) return false;
    Index cells = max_stored_cells;
    charge(cells, code.size(), code.front());
    charge(remaining, code.size(), code.front());
    std::vector<Path> entries(code.size());
    entries.front().reached = true;
    bool returned = false;
    // Only forward edges. All predecessors have contributed by the time a
    // destination is visited, including edges skipped by value propagation.
    for (Index index = 0; index < code.size(); ++index) {
        auto& path = entries[index];
        if (!path.reached) continue;
        auto& stack = path.stack;
        const auto& ins = code[index];
        if (!ins.prefixes.empty()) return false;
        const auto send = [&](Index destination) {
            if (destination <= index || destination >= entries.size()) return false;
            auto& target = entries[destination];
            charge(remaining, stack.size() + 1, ins);
            if (!target.reached) {
                charge(cells, stack.size(), ins);
                target = path;
            } else {
                if (target.stack != stack) return false;
                target.stored &= path.stored;
            }
            return true;
        };
        const auto branch = [&]() {
            const auto it = std::lower_bound(code.begin(), code.end(), ins.operand,
                [](const Decoded& item, Index target) { return item.il_offset < target; });
            return it != code.end() && it->il_offset == ins.operand &&
                   send(static_cast<Index>(it - code.begin()));
        };
        switch (ins.code) {
        case Code::Nop: break;
        case Code::Ldarg:
            if (ins.operand > parameters) return false;
            stack.push_back(ins.operand ? Location::Input : Location::Receiver);
            break;
        case Code::Ldnull: case Code::LdcI4: case Code::LdcI8: case Code::LdcR4: case Code::LdcR8:
            stack.push_back(Location::Input);
            break;
        case Code::Dup:
            if (stack.empty()) return false;
            stack.push_back(stack.back());
            break;
        case Code::Pop:
            if (stack.empty()) return false;
            stack.pop_back();
            break;
        case Code::Stfld:
            if (stack.size() < 2 || stack.back() != Location::Input ||
                stack[stack.size() - 2] != Location::Receiver) return false;
            stack.resize(stack.size() - 2);
            path.stored = true;
            break;
        case Code::Br:
            if (!branch()) return false;
            continue;
        case Code::Brtrue: case Code::Brfalse:
            if (stack.empty()) return false;
            stack.pop_back();
            if (!branch()) return false;
            break;
        case Code::Beq: case Code::BneUn: case Code::Bge: case Code::Bgt: case Code::Ble: case Code::Blt:
        case Code::BgeUn: case Code::BgtUn: case Code::BleUn: case Code::BltUn:
            if (stack.size() < 2) return false;
            stack.resize(stack.size() - 2);
            if (!branch()) return false;
            break;
        case Code::Ret:
            if (!path.stored || !stack.empty()) return false;
            returned = true;
            continue;
        default: return false;
        }
        if (!send(index + 1)) return false;
    }
    return returned;
}

ReturnOrigins verify_borrow_return(const VerifyInput& input, const std::vector<Decoded>& code,
                                   BorrowReview* review,
                                   const std::vector<std::int8_t>* closed_branches) {
    if (!input.managed || code.empty()) {
        throw Failure{Error::BadImage, "Missing borrowed return body", unknown_offset, 0};
    }
    if (closed_branches && closed_branches->size() != code.size()) {
        throw Failure{Error::InternalError, "Closed branch decision count mismatch", unknown_offset, 0};
    }
    const auto& m = *input.managed;
    if (!m.regions.empty() || m.vararg_method || !m.result.type ||
        (m.result.kind != Kind::ByRef && m.result.kind != Kind::Value)) {
        reject(code.front(), "Unsupported borrowed return signature or exception flow");
    }
    if (m.arguments.size() > 64 || m.locals.size() >= max_stored_cells ||
        code.size() > max_stored_cells) {
        reject(code.front(), "Borrow analysis dimensions exceeded", Error::LimitExceeded);
    }

    // Keep the argument and local slots in the state prefix. A field store
    // through an exact slot address updates all aliases of that slot.
    if (review) {
        review->missing = 0;
        review->token = 0;
        charge(review->remaining, code.size(), code.front());
    }
    std::vector<bool> branch_targets(code.size(), false);
    const auto mark_target = [&](Index offset) {
        const auto it = std::lower_bound(code.begin(), code.end(), offset,
            [](const Decoded& item, Index target) { return item.il_offset < target; });
        if (it != code.end() && it->il_offset == offset) {
            branch_targets[static_cast<std::size_t>(it - code.begin())] = true;
        }
    };
    for (const auto& item : code) {
        if (item.code == Code::Switch) {
            for (const auto target : item.targets) mark_target(target);
        } else if (item.code >= Code::Br && item.code < Code::Switch) {
            mark_target(item.operand);
        }
    }
    std::vector<Entry> entries(code.size());
    std::deque<Index> work;
    Index stored = max_stored_cells, remaining = max_transfer_cells;
    const auto args = static_cast<Index>(m.arguments.size());
    const auto storage = args + m.locals.size();
    const auto send = [&](Index destination, const std::vector<Source>& state, const Decoded& ins) {
        if (destination >= entries.size()) reject(ins, "Borrow path falls off method", Error::BadImage);
        charge(remaining, state.size() + 1, ins);
        if (review) charge(review->remaining, state.size() + 1, ins);
        auto& entry = entries[destination];
        bool change = !entry.reached;
        if (!entry.reached) {
            charge(stored, state.size() + 1, ins);
            entry.slots = state;
            entry.reached = true;
        } else {
            if (entry.slots.size() != state.size()) {
                reject(code[destination], "Inconsistent borrow stack", Error::BadImage);
            }
            for (Index i = 0; i < state.size(); ++i) change |= entry.slots[i].join(state[i]);
        }
        if (change && !entry.queued) {
            entry.queued = true;
            work.push_back(destination);
        }
    };
    std::vector<Source> initial(storage);
    for (Index i = 0; i < args; ++i) initial[i] = incoming(m.arguments[i], i);
    send(0, initial, code.front());
    Source result{{}, false};
    bool returned = false;
    while (!work.empty()) {
        const auto index = work.front();
        work.pop_front();
        entries[index].queued = false;
        const auto& ins = code[index];
        auto state = entries[index].slots;
        const auto pop = [&]() {
            if (state.size() == storage) reject(ins, "Borrow stack underflow", Error::BadImage);
            const auto value = state.back();
            state.pop_back();
            return value;
        };
        const auto branch = [&](Index offset) {
            const auto it = std::lower_bound(code.begin(), code.end(), offset,
                [](const Decoded& item, Index target) { return item.il_offset < target; });
            if (it == code.end() || it->il_offset != offset) {
                reject(ins, "Invalid borrow branch target", Error::BadImage);
            }
            send(static_cast<Index>(it - code.begin()), state, ins);
        };

        switch (ins.code) {
        case Code::Nop: break;
        case Code::Ldarg: case Code::Ldarga: case Code::Ldloc:
        case Code::Stloc: case Code::Ldloca: {
            const bool argument = ins.code == Code::Ldarg || ins.code == Code::Ldarga;
            const auto& types = argument ? m.arguments : m.locals;
            if (ins.operand >= types.size()) reject(ins, "Invalid borrow slot", Error::BadImage);
            const auto cell = (argument ? 0 : args) + ins.operand;
            if (ins.code == Code::Stloc) {
                state[cell] = pop();
                state[cell].origins.readonly |= types[ins.operand].readonly_byref;
            } else if (ins.code == Code::Ldloca || ins.code == Code::Ldarga) {
                Source slot{{}, true, true};
                if (types[ins.operand].kind == Kind::Value && cell < 64) {
                    slot.unknown = false;
                    slot.locations = std::uint64_t{1} << cell;
                }
                state.push_back(slot);
            } else {
                state.push_back(state[cell]);
            }
            break;
        }
        case Code::Initobj: {
            if (!m.bind_signature || !ins.prefixes.empty()) reject(ins, "Missing initialized value proof");
            const auto type = m.bind_signature(input.context, ir::ManagedOp::InitObject,
                                               ins.operand, ins.il_offset);
            const auto slot = pop();
            if (!slot.frame || slot.unknown || slot.reference || slot.aggregate || slot.has_pointer() ||
                slot.origins.readonly || !slot.locations || (slot.locations & (slot.locations - 1)) ||
                type.argument_frame || !type.symbol || type.value.kind != Kind::Value) {
                reject(ins, "Ambiguous initialized borrow slot");
            }
            Index cell = 0;
            for (auto bits = slot.locations; bits > 1; bits >>= 1) ++cell;
            const auto actual = cell < args ? m.arguments[cell] : m.locals[cell - args];
            if (!(actual == type.value)) reject(ins, "Initialized slot type mismatch", Error::BadImage);
            state[cell] = {{}, false, false, false, true};
            state[cell].origins.empty_value = true;
            break;
        }
        case Code::Ldfld: case Code::Stfld: {
            if (!m.bind_signature) reject(ins, "Missing borrowed field signature");
            const bool store = ins.code == Code::Stfld;
            const auto operation = store ? ir::ManagedOp::StoreField : ir::ManagedOp::LoadField;
            const auto field = m.bind_signature(input.context, operation, ins.operand, ins.il_offset);
            if (!store && field.symbol && (scalar(field.value.kind) || field.value.kind == Kind::Ref)) {
                const auto base = pop();
                if (base.origins.null_location) reject(ins, "Field read on a possible null location");
                Source loaded;
                if (field.value.kind == Kind::Ref && !base.unknown && !base.frame &&
                    (base.reference || base.has_pointer())) {
                    // The loaded object owns its own interior addresses. A
                    // later field store can detach it from the container.
                    loaded.unknown = false;
                    loaded.reference = true;
                    loaded.origins.heap_object = true;
                }
                state.push_back(loaded);
                break;
            }
            if (!field.symbol || field.owner.kind != Kind::Value || !field.owner.type ||
                field.value.kind != Kind::ByRef || !field.value.type) {
                reject(ins, "Expected a managed pointer field on a value");
            }
            auto value = store ? pop() : Source{};
            const auto owner = pop();
            if (owner.unknown || owner.reference || owner.origins.null_location) {
                reject(ins, "Unknown borrowed field owner");
            }
            if (owner.frame) {
                if (!owner.locations || owner.aggregate || owner.has_pointer() || owner.origins.values) {
                    reject(ins, "Ambiguous borrowed field receiver");
                }
                if (store && (owner.origins.readonly || (owner.locations & (owner.locations - 1)) ||
                              value.unknown || value.frame || value.reference || value.aggregate ||
                              value.origins.null_location)) {
                    reject(ins, "Unproven field assignment lifetime");
                }
                // Resolve the receiver when it is used. A later whole-value
                // assignment may have changed it since ldloca or ldarga.
                Index slot = 0;
                bool first = true;
                for (auto mask = owner.locations; mask; mask >>= 1) {
                    charge(remaining, 1, ins);
                    if (mask & 1) {
                        auto& object = state[slot];
                        if (object.unknown || !object.aggregate || object.frame || object.reference) {
                            reject(ins, "Missing incoming value for borrowed field");
                        }
                        if (store) {
                            if (object.readonly_owner) reject(ins, "Write into a readonly borrowed value");
                            // Preserve the other fields. Including the previous
                            // contents can only make this approximation weaker.
                            value.origins.readonly |= field.value.readonly_byref;
                            value.aggregate = true;
                            object.join(value);
                        } else if (first) {
                            value = object;
                            first = false;
                        } else {
                            value.join(object);
                        }
                    }
                    ++slot;
                }
                if (store) break;
            } else if (store) {
                reject(ins, "Borrowed field write outside local value slot");
            } else if (owner.aggregate) {
                value = owner;
            } else {
                // A managed pointer to a caller-owned value is distinct
                // from the pointer stored in that value, including for this.
                if (!owner.origins.arguments || owner.origins.objects || owner.origins.heap_object ||
                    owner.origins.embedded ||
                    owner.origins.indirect || owner.origins.values) {
                    reject(ins, "Missing caller-owned field receiver");
                }
                value.unknown = false;
                value.origins.indirect = owner.origins.arguments;
            }
            if (value.origins.empty_value) reject(ins, "Unproved field of a default value");
            value.aggregate = false;
            value.readonly_owner = 0;
            value.origins.embedded |= value.origins.values;
            value.origins.values = 0;
            value.origins.readonly |= owner.origins.readonly || field.value.readonly_byref;
            state.push_back(value);
            break;
        }
        case Code::Ldelema: case Code::Ldflda: {
            if (ins.code == Code::Ldelema) pop(); // index
            auto owner = pop();
            if (owner.aggregate || owner.origins.values ||
                (ins.code == Code::Ldelema && (!owner.reference || owner.origins.null_location))) {
                reject(ins, "Unproven interior address owner");
            }
            if (owner.origins.null_location) {
                // ldflda checks the receiver before producing a child. An
                // exclusively null path has no normal continuation. Reopen
                // the instruction if a later predecessor adds an owner.
                if (!owner.has_pointer() && !owner.frame && !owner.unknown) continue;
                owner.origins.null_location = false;
            }
            owner.origins.null_aliases = 0;
            owner.reference = false;
            if (owner.locations) owner.unknown = true;
            for (const auto& prefix : ins.prefixes) {
                if (prefix.code == Code::Readonly) owner.origins.readonly = true;
            }
            if (ins.code == Code::Ldflda && m.bind_signature &&
                m.bind_signature(input.context, ir::ManagedOp::FieldAddress,
                                 ins.operand, ins.il_offset).readonly_field) {
                owner.origins.readonly = true;
            }
            state.push_back(owner);
            break;
        }
        case Code::Ldsflda: {
            if (!m.bind_signature || !m.readonly_static_field || !ins.prefixes.empty()) {
                reject(ins, "Missing static address borrow proof");
            }
            const auto field = m.bind_signature(input.context, ir::ManagedOp::StaticAddress,
                                                ins.operand, ins.il_offset);
            if (!field.symbol || field.service ||
                !m.readonly_static_field(input.context, field, ins.il_offset)) {
                reject(ins, "Unproven static address borrow");
            }
            Source location{{}, false};
            location.origins.heap_object = true;
            location.origins.readonly = true;
            state.push_back(location);
            break;
        }
        case Code::Ldtoken:
            state.push_back({});
            state.back().token = true;
            break;
        case Code::Ldstr: {
            Source literal{{}, false, false, true};
            literal.origins.heap_object = true;
            state.push_back(literal);
            break;
        }
        case Code::Localloc:
            pop();
            state.push_back({{}, false, true});
            break;
        case Code::LdcI4: case Code::LdcI8: case Code::Ldnull:
            state.push_back({});
            break;
        case Code::Sizeof:
            if (!ins.prefixes.empty()) reject(ins, "Prefixed sizeof requires a separate proof");
            state.push_back({});
            break;
        case Code::ConvI1: case Code::ConvI2: case Code::ConvI4: case Code::ConvI8:
        case Code::ConvU1: case Code::ConvU2: case Code::ConvU4: case Code::ConvU8:
        case Code::ConvI: case Code::ConvU: case Code::ConvOvfI4Un: {
            const auto input_value = pop();
            if (input_value.frame || input_value.aggregate || input_value.reference ||
                input_value.has_pointer() || input_value.origins.null_location) {
                reject(ins, "Address conversion requires a separate proof");
            }
            state.push_back({});
            break;
        }
        case Code::Ldlen: case Code::Box:
        case Code::LdindI1: case Code::LdindI2: case Code::LdindI4: case Code::LdindI8:
        case Code::LdindU1: case Code::LdindU2: case Code::LdindU4: case Code::LdindI:
            if (pop().origins.null_location) reject(ins, "Unproved use of a possible null location");
            state.push_back({});
            break;
        case Code::Ceq: case Code::Cgt: case Code::CgtUn: case Code::Clt: case Code::CltUn:
        case Code::Add: case Code::Sub: case Code::And: case Code::Or: case Code::Xor:
            pop();
            pop();
            state.push_back({});
            break;
        case Code::Mul: case Code::DivUn: {
            const auto rhs = pop();
            const auto lhs = pop();
            if (lhs.frame || lhs.aggregate || lhs.reference ||
                lhs.has_pointer() || lhs.origins.null_location ||
                rhs.frame || rhs.aggregate || rhs.reference ||
                rhs.has_pointer() || rhs.origins.null_location) {
                reject(ins, "Borrow arithmetic requires a separate proof");
            }
            state.push_back({});
            break;
        }
        case Code::Pop: pop(); break;
        case Code::Dup: {
            const auto value = pop();
            state.push_back(value);
            state.push_back(value);
            break;
        }
        case Code::Br:
            branch(ins.operand);
            continue;
        case Code::Brtrue: case Code::Brfalse:
            pop();
            if (closed_branches && (*closed_branches)[index] == 1) {
                branch(ins.operand);
                continue;
            }
            if (!closed_branches || (*closed_branches)[index] != 0) {
                branch(ins.operand);
            }
            break;
        case Code::Beq: case Code::BneUn: case Code::Bge: case Code::Bgt: case Code::Ble: case Code::Blt:
        case Code::BgeUn: case Code::BgtUn: case Code::BleUn: case Code::BltUn:
            pop();
            pop();
            if (closed_branches && (*closed_branches)[index] == 1) {
                branch(ins.operand);
                continue;
            }
            if (!closed_branches || (*closed_branches)[index] != 0) {
                branch(ins.operand);
            }
            break;
        case Code::Switch:
            pop();
            for (const auto target : ins.targets) branch(target);
            break;
        case Code::Newobj: {
            if (!m.borrow_constructor || !m.bind_signature || !ins.prefixes.empty()) {
                reject(ins, "Missing borrowed constructor proof");
            }
            const auto ctor = m.bind_signature(input.context, ir::ManagedOp::NewObject,
                                               ins.operand, ins.il_offset);
            // The declaration returns void. The newobj transition yields
            // the closed owner, with a fresh payload for its field stores.
            if (!ctor.symbol || !ctor.constructor || ctor.owner.kind != Kind::Value ||
                !ctor.owner.type || !(ctor.value == ctor.owner) || ctor.constrained_type ||
                ctor.transfer != ir::CallTransfer::Normal || ctor.delegate || ctor.service ||
                ctor.host_callback || ctor.vararg_start != UINT32_MAX ||
                !m.borrow_constructor(input.context, ctor, ins.il_offset)) {
                reject(ins, "Unverified borrowed constructor");
            }
            Source value{{}, false, false, false, true};
            for (auto i = ctor.parameters.rbegin(); i != ctor.parameters.rend(); ++i) {
                auto arg = pop();
                if (i->kind == Kind::ByRef) {
                    if (!i->type || arg.unknown || arg.frame || arg.reference || arg.aggregate ||
                        arg.origins.null_location ||
                        !arg.has_pointer()) {
                        reject(ins, "Constructor input may outlive its owner");
                    }
                    arg.origins.readonly |= i->readonly_byref;
                    value.join(arg);
                } else if (i->kind != Kind::I32 && i->kind != Kind::I64 &&
                           i->kind != Kind::F32 && i->kind != Kind::F64 && i->kind != Kind::Ref) {
                    reject(ins, "Constructor input has unproven borrow shape");
                }
            }
            if (!value.has_pointer()) reject(ins, "Missing constructor borrow source");
            if (value.origins.readonly && m.borrow_operation &&
                m.borrow_operation(input.context, ctor, ins.il_offset) == BorrowOperation::ReadonlyAggregate) {
                value.readonly_owner = ctor.owner.type;
            }
            state.push_back(value);
            break;
        }
        case Code::Call: case Code::Callvirt: {
            if (!m.bind_signature || !ins.prefixes.empty()) reject(ins, "Missing borrowed view proof");
            const bool direct = ins.code == Code::Call;
            const auto operation = direct ? ir::ManagedOp::Call : ir::ManagedOp::CallVirt;
            const auto call = m.bind_signature(input.context, operation, ins.operand, ins.il_offset);
            if (!call.symbol || call.constructor || call.delegate || call.host_callback ||
                call.constrained_type || call.transfer != ir::CallTransfer::Normal ||
                call.vararg_start != UINT32_MAX) {
                reject(ins, "Unsupported borrow call shape");
            }
            const auto kind = call.value.kind;
            const bool instance = call.owner.kind == Kind::Ref && call.owner.type;
            const bool ref_instance = direct && instance;
            const bool noninstance = direct && call.owner.kind == Kind::Void;
            const bool value_instance = direct && call.owner.kind == Kind::Value && call.owner.type;
            bool allow_value_instance = false;
            const auto& parameters = call.parameters;
            if (noninstance && kind == Kind::Ref && call.value.type && parameters.size() == 1 &&
                call.value == parameters[0] && m.returns_borrowed_view &&
                m.returns_borrowed_view(input.context, call, ins.il_offset)) {
                // The adapter certifies the exact same object, not just a
                // reference of matching width. Do not turn it into a byref.
                const auto owner = pop();
                if (owner.frame || owner.unknown || owner.aggregate || !owner.reference ||
                    !owner.has_pointer() || owner.origins.null_location) {
                    reject(ins, "Unproven reference view owner");
                }
                state.push_back(owner);
                break;
            }
            if (kind == Kind::ByRef && call.value.type) {
                const auto evidence = m.borrow_operation
                    ? m.borrow_operation(input.context, call, ins.il_offset) : BorrowOperation::Unknown;
                if (evidence == BorrowOperation::NullLocation && noninstance && parameters.empty()) {
                    Source location{{}, false};
                    location.origins.null_location = true;
                    location.origins.readonly = call.value.readonly_byref;
                    state.push_back(location);
                    break;
                }
                if (evidence == BorrowOperation::ReadonlyInterior && instance && parameters.empty()) {
                    auto owner = pop();
                    if (!owner.reference || owner.unknown || owner.frame || owner.aggregate ||
                        !owner.has_pointer() || owner.origins.null_location) {
                        reject(ins, "Missing readonly interior owner");
                    }
                    owner.reference = false;
                    owner.origins.readonly = true;
                    state.push_back(owner);
                    break;
                }
                const bool offset = evidence == BorrowOperation::Offset && noninstance &&
                    parameters.size() == 2 && parameters[0].kind == Kind::ByRef &&
                    parameters[0].type == call.value.type &&
                    (parameters[1].kind == Kind::I32 || parameters[1].kind == Kind::NativeInt);
                const bool view = evidence == BorrowOperation::Unknown && noninstance &&
                    parameters.size() == 1 && parameters[0].kind == Kind::ByRef && parameters[0].type &&
                    m.returns_borrowed_view && m.returns_borrowed_view(input.context, call, ins.il_offset);
                if (offset || view) {
                    if (offset) {
                        const auto delta = pop();
                        if (delta.frame || delta.aggregate || delta.origins.null_location) {
                            reject(ins, "Unproven address offset argument");
                        }
                    }
                    auto address = pop();
                    if (address.locations || address.origins.null_location) address.unknown = true;
                    if (offset) address.origins.null_aliases = 0;
                    address.origins.readonly |= parameters[0].readonly_byref || call.value.readonly_byref;
                    state.push_back(address);
                    break;
                }
                const bool immediate_scalar_load = instance && index + 1 < code.size() &&
                    code[index + 1].code >= Code::LdindI1 && code[index + 1].code <= Code::LdindI;
                const bool scalar_read_only = immediate_scalar_load &&
                    std::all_of(parameters.begin(), parameters.end(), [](ir::ValueType p) {
                        return scalar(p.kind) || p.kind == Kind::Ref;
                    });
                if (review && evidence == BorrowOperation::Unknown &&
                    (noninstance || (ref_instance && !scalar_read_only)) &&
                    !call.service && m.result.kind == Kind::ByRef && review->lookup) {
                    const std::size_t arity = parameters.size() + (ref_instance ? 1u : 0u);
                    if (arity > 64 || state.size() < storage + arity) {
                        reject(ins, "Unsupported direct borrow argument window");
                    }
                    charge(review->remaining, arity + 1, ins);
                    const auto base = static_cast<Index>(state.size() - arity);
                    const auto* proof = review->lookup(input.context, call, ins, base);
                    if (!proof) {
                        review->missing = call.symbol;
                        review->offset = ins.il_offset;
                        review->token = ins.operand;
                        return {};
                    }
                    const auto address = returned_address(call, *proof, state, storage, ins,
                                                          m.returns_readonly_span_reference);
                    if (!address.has_pointer() && !address.origins.null_location) continue;
                    state.push_back(address);
                    break;
                }
                // An incoming heap or verified indexed value receiver can produce
                // a temporary address consumed immediately by a scalar load. The
                // callee verifies its own return independently; no origin is granted.
                const bool ref_indexed = evidence == BorrowOperation::Unknown && instance;
                const bool value_indexed = evidence == BorrowOperation::IndexedRead && value_instance &&
                    index + 1 < code.size() && !branch_targets[index + 1] &&
                    code[index + 1].prefixes.empty();
                if ((!ref_indexed && !value_indexed) || index + 1 >= code.size() ||
                    code[index + 1].code < Code::LdindI1 || code[index + 1].code > Code::LdindI) {
                    reject(ins, "Unverified borrowed view");
                }
                allow_value_instance = value_indexed;
            } else if (kind == Kind::Value && noninstance && call.value.type && parameters.size() == 1 &&
                       parameters[0].kind == Kind::Value && m.borrow_operation &&
                       m.borrow_operation(input.context, call, ins.il_offset) ==
                           BorrowOperation::ReadonlyAggregate) {
                const auto arg = pop();
                if (!arg.token) {
                    reject(ins, "Unproven RVA field span argument");
                }
                Source value{{}, false, false, false, true};
                value.origins.heap_object = true;
                value.origins.readonly = true;
                value.readonly_owner = call.value.type;
                state.push_back(value);
                break;
            } else if (review && kind == Kind::Value && (noninstance || ref_instance || value_instance) &&
                       !call.service && call.value.type &&
                       m.is_byref_like && m.is_byref_like(input.context, call.value.type) &&
                       review->lookup) {
                const auto arity = parameters.size() + ((ref_instance || value_instance) ? 1u : 0u);
                if (arity > 64 || state.size() < storage + arity) {
                    reject(ins, "Unsupported direct borrowed value argument window");
                }
                charge(review->remaining, arity + 1, ins);
                const auto base = static_cast<Index>(state.size() - arity);
                const auto* proof = review->lookup(input.context, call, ins, base);
                if (!proof) {
                    review->missing = call.symbol;
                    review->offset = ins.il_offset;
                    review->token = ins.operand;
                    return {};
                }
                state.push_back(returned_value(call, *proof, state, storage, ins, remaining));
                break;
            } else if (kind != Kind::Void && kind != Kind::Ref && !scalar(kind)) {
                reject(ins, "Call result requires a borrow proof");
            }
            if (value_instance && !allow_value_instance && m.borrow_operation &&
                m.borrow_operation(input.context, call, ins.il_offset) ==
                    BorrowOperation::ReadonlyValueReceiver) {
                allow_value_instance = true;
            }
            if (!instance && !noninstance && !allow_value_instance) {
                reject(ins, "Borrow call needs an exact receiver");
            }
            // Ordinary scalar uses cannot publish a frame address. Discard
            // result provenance rather than converting a signature into proof.
            for (auto i = parameters.rbegin(); i != parameters.rend(); ++i) {
                const auto arg = pop();
                if (arg.frame || arg.aggregate || arg.origins.null_location ||
                    (!scalar(i->kind) && i->kind != Kind::Ref &&
                     !(i->kind == Kind::Value && arg.token))) {
                    reject(ins, "Call may capture a borrowed value");
                }
            }
            if (instance) {
                const auto owner = pop();
                if (owner.frame || owner.aggregate || owner.origins.null_location) {
                    reject(ins, "Call may capture a borrowed receiver");
                }
            } else if (allow_value_instance) {
                const auto owner = pop();
                if (owner.unknown || owner.reference || owner.aggregate || owner.origins.null_location ||
                    (owner.frame ? (!owner.locations || owner.has_pointer()) : !owner.has_pointer())) {
                    reject(ins, "Call may capture a borrowed value receiver");
                }
            }
            if (kind != Kind::Void) state.push_back({});
            break;
        }
        case Code::Throw:
            pop();
            continue;
        case Code::Ret: {
            const auto source = pop();
            if (state.size() != storage) reject(ins, "Residual borrow stack", Error::BadImage);
            const auto& origins = source.origins;
            const bool address = m.result.kind == Kind::ByRef;
            if (source.frame || source.unknown || source.reference ||
                (address ? source.aggregate || origins.values || origins.empty_value ||
                           (!source.has_pointer() && !origins.null_location)
                         : !source.aggregate || origins.null_location ||
                           (!origins.values && !origins.empty_value && !source.has_pointer()))) {
                reject(ins, "Borrowed return may outlive its owner");
            }
            const bool readonly_heap_ref = address && m.returns_readonly_span_reference &&
                origins.heap_object && !origins.arguments && !origins.objects && !origins.values &&
                !origins.embedded && !origins.indirect && !origins.empty_value;
            if (origins.readonly && !m.result.readonly_byref && !readonly_heap_ref &&
                (address || source.readonly_owner != m.result.type)) {
                reject(ins, "Borrowed return cannot grant write access", Error::BadImage);
            }
            result.join(source);
            returned = true;
            continue;
        }
        default:
            // Unresolved calls, arbitrary indirect stores and hidden stack
            // storage need their own owner and effect summaries.
            reject(ins, "Operation requires additional borrow evidence");
        }
        if (state.size() - storage > input.max_stack) {
            reject(ins, "Borrow stack exceeds maxstack", Error::BadImage);
        }
        send(index + 1, state, ins);
    }
    if (!returned) reject(code.front(), "No normal borrowed return evidence");
    result.origins.readonly |= m.result.readonly_byref;
    if (m.result.kind == Kind::Value && m.returns_readonly_aggregate) {
        result.origins.readonly = true;
        result.origins.readonly_owner = m.result.type;
    } else if (m.result.kind == Kind::Value && result.origins.readonly &&
               result.readonly_owner == m.result.type) {
        result.origins.readonly_owner = m.result.type;
    }
    return result.origins;
}

}  // namespace novaclr::il
