#include "delegate_view.h"

#include "intrinsic_call.h"
#include "metadata/cli_signature.h"
#include "service_catalog.h"
#include "types/delegate_target.h"

#include <algorithm>
#include <array>
#include <set>
#include <string_view>
#include <vector>

namespace novaclr::bcl::net10 {
namespace {

using Id = std::uint32_t;
using il::Code;
using ir::Kind;
using ir::ManagedOp;
using ir::ValueType;
using Table = types::InstantiationTable;
using Scope = types::BindingScope;
using Def = types::Definition;

enum class Role { Other, Allocation, Constructor, Multicast, Invoke, HandleBridge, EqualHandles };
enum class Value { Unbound, Source, TableView, RawShell, Shell, List, Count, Size, Reuse, Primary, Aux, Zero };

void require(bool condition, Id offset = unknown_offset) {
    if (!condition) throw Failure{Error::Unsupported, "Unproven private delegate operation", unknown_offset, offset};
}

bool signature(Bytes blob, std::initializer_list<std::uint8_t> expected) {
    return blob.size == expected.size() && std::equal(expected.begin(), expected.end(), blob.data);
}

bool reference_cast(const metadata::CliTables& rows, Id specification, Id owner) {
    const auto blob = rows.blob(rows.column(specification, 1));
    const auto tree = metadata::parse_signature(blob, metadata::SignatureKind::MethodSpec);
    if (tree.type_arguments.size() != 1) return false;
    const auto& target = tree.type_arguments.front();
    return target.element == 0x12 && target.token == owner && target.modifiers.empty() &&
           !target.pinned && target.children.empty();
}

bool handle_factory(const Scope& scope, Id image_id, Id specification, Id owner) {
    if ((specification >> 24) != 0x2b) return false;
    const auto& image = scope.image(image_id);
    const auto& rows = image.tables();
    const auto coded = rows.column(specification, 0);
    if (coded & 1u) return false;
    const Id target = 0x06000000u | (coded >> 1);
    const auto info = image.method(target);
    const auto handle = scope.find_type(image_id, "System.Runtime.CompilerServices", "ObjectHandleOnStack").token;
    if (info.owner != handle || info.name != "Create" || info.flags != 0x93 || info.impl_flags ||
        !info.rva || !signature(info.signature, {0x10, 1, 1, 0x11, 0x9e, 0xfc, 0x10, 0x1e, 0}) ||
        !reference_cast(rows, specification, owner)) {
        return false;
    }
    const auto create_body = image.body(target);
    const auto ctor_body = image.body(0x060083b5);
    return !create_body.has_eh && !create_body.local_signature &&
           signature(create_body.il, {2, 0x28, 0x7d, 0x11, 0, 0x2b, 0x73, 0xb5, 0x83, 0, 6, 0x2a}) &&
           !ctor_body.has_eh && !ctor_body.local_signature &&
           signature(ctor_body.il, {2, 3, 0x7d, 0, 0x17, 0, 4, 0x2a});
}

// Identity alone never permits a private slot access. Check all uses and
// control paths below. Ordinary delegate algorithms are never replaced.
Role role(const Scope& scope, Def source) {
    if (source.image != scope.core_library() || !scope.is_framework(source.image) ||
        (source.token >> 24) != 6) return Role::Other;
    const auto method = scope.image(source.image).method(source.token);
    if (!method.rva) return Role::Other;
    const auto owner = [&](auto name) {
        return method.owner == scope.find_type(source.image, "System", name).token;
    };
    if (method.flags == 0x83 && !method.impl_flags && signature(method.signature, {0x20, 0, 0x18}) &&
        owner("Delegate")) {
        if (method.name == "GetInvokeMethod") return Role::Invoke;
        if (method.name == "GetMulticastInvoke") return Role::Multicast;
    }
    if (method.flags == 0x91 && !method.impl_flags &&
        method.name == "InternalEqualMethodHandles" && owner("Delegate")) {
        if (signature(method.signature, {0, 2, 2, 0x12, 0x82, 0x20, 0x12, 0x82, 0x20})) {
            return Role::HandleBridge;
        }
        if (signature(method.signature, {0, 2, 2, 0x11, 0x9e, 0xfc, 0x11, 0x9e, 0xfc})) {
            return Role::EqualHandles;
        }
    }
    if (method.flags == 0x81 && !method.impl_flags &&
        signature(method.signature, {0x20, 3, 0x12, 0x82, 0x90, 0x1d, 0x1c, 8, 2}) &&
        owner("MulticastDelegate")) return Role::Constructor;
    if (method.flags == 0x93 && method.impl_flags == 0x100 &&
        signature(method.signature, {0, 1, 0x1c, 0x0f, 0x11, 0x9c, 0x34}) &&
        method.name == "InternalAllocNoChecks" && owner("RuntimeTypeHandle")) return Role::Allocation;
    return Role::Other;
}

enum class Slot : Id { Primary = 1, Aux = 2, Target = 4, List = 8, Size = 16, Cache = 32, Other = 0 };
constexpr Id entries = static_cast<Id>(Slot::Primary) | static_cast<Id>(Slot::Aux);
constexpr Id complete = entries | static_cast<Id>(Slot::Target) | static_cast<Id>(Slot::List) |
                        static_cast<Id>(Slot::Size);

Slot slot(const Scope& scope, Id image, Id token) {
    if ((token >> 24) != 4) return Slot::Other;
    const auto& rows = scope.image(image).tables();
    const auto name = rows.string(rows.column(token, 1));
    const auto field = name == "_methodPtr" ? Slot::Primary : name == "_methodPtrAux" ? Slot::Aux :
                       name == "_target" ? Slot::Target : name == "_invocationList" ? Slot::List :
                       name == "_invocationCount" ? Slot::Size : name == "_methodBase" ? Slot::Cache : Slot::Other;
    if (field == Slot::Other) return field;
    const bool list = field == Slot::List || field == Slot::Size;
    const bool reference = field == Slot::Target || field == Slot::List || field == Slot::Cache;
    const auto owner = scope.find_type(image, "System", list ? "MulticastDelegate" : "Delegate").token;
    const auto index = token & 0xffffffu;
    const auto type = static_cast<std::uint8_t>(reference ? 0x1c : 0x18);
    if (index < rows.column(owner, 4) || index >= rows.column(owner + 1, 4) ||
        rows.column(token, 0) != (list ? 1u : 3u) ||
        !signature(rows.blob(rows.column(token, 2)), {6, type})) return Slot::Other;
    return field;
}

struct State {
    std::vector<Value> stack;
    std::array<Value, 2> locals{};
    Id assigned = 0;
    bool allocated = false;
    enum class Path { Unknown, Reuse, Fresh } path = Path::Unknown;

    Value pop(Id offset) {
        require(!stack.empty(), offset);
        const auto value = stack.back();
        stack.pop_back();
        return value;
    }

    bool agrees(const State& other) const {
        return allocated == other.allocated && path == other.path && assigned == other.assigned &&
               stack == other.stack && locals == other.locals;
    }

    void store(Slot field, Id offset) {
        const auto bit = static_cast<Id>(field);
        const auto value = pop(offset);
        require(pop(offset) == Value::Shell && bit && !(assigned & bit), offset);
        switch (field) {
        case Slot::Primary: require(value == Value::Primary, offset); break;
        case Slot::Aux: require(value == Value::Aux, offset); break;
        case Slot::Target: require(value == Value::Shell, offset); break;
        case Slot::List: require(value == Value::List, offset); break;
        case Slot::Size: require(value == Value::Size, offset); break;
        default: require(false, offset);
        }
        assigned |= bit;
        if ((assigned & entries) == entries) path = Path::Unknown;
    }
};

struct Proof {
    const Scope& scope;
    Def source;
    Role carrier;
    std::map<Id, Service> services;
    std::map<Id, Id> consumers;
    std::set<Id> fields;

    Value call(State& state, const il::Decoded& ins) {
        const auto offset = ins.il_offset;
        const auto value = state.pop(offset);
        const auto service = [&](Service operation, Value output) {
            services.emplace(offset, operation);
            return output;
        };
        if ((ins.operand >> 24) == 0x2b) {
            const auto& rows = scope.image(source.image).tables();
            const auto coded = rows.column(ins.operand, 0);
            const Def target{source.image, 0x06000000u | (coded >> 1)};
            require(carrier == Role::Constructor && value == Value::RawShell && !(coded & 1) &&
                    signature(rows.blob(rows.column(ins.operand, 1)), {0x0a, 1, 0x12, 0x82, 0x90}) &&
                    matches_array_projection(scope, target, Service::ArrayRawView), offset);
            return service(Service::DelegateCast, Value::Shell);
        }
        const Def target{source.image, ins.operand};
        require((ins.operand >> 24) == 6, offset);
        if (value == Value::Source && metadata_member(scope, target) == MetadataMember::View) {
            return service(Service::DelegateTypeView, Value::TableView);
        }
        if (carrier == Role::Constructor) {
            const auto destination = role(scope, target);
            consumers.emplace(offset, target.token);
            if (destination == Role::Allocation) {
                require(value == Value::TableView && !state.allocated, offset);
                state.allocated = true;
                return service(Service::Managed, Value::RawShell);
            }
            require(value == Value::Source && state.path == State::Path::Fresh &&
                    (destination == Role::Multicast || destination == Role::Invoke), offset);
            return destination == Role::Multicast ? Value::Primary : Value::Aux;
        }
        require(value == Value::TableView, offset);
        const auto matches = [&](Service id) {
            return classify_service(scope, target, {id}) == id;
        };
        const auto& image = scope.image(source.image);
        const auto info = image.method(target.token);
        if (carrier == Role::Allocation) {
            if (!info.rva) {
                require(matches(Service::InternalAllocFast), offset);
                return service(Service::InternalAllocFast, Value::RawShell);
            }
            // The slow worker stays a managed edge. A successful fast
            // allocation on this VM always has a non-null result.
            require(info.owner == image.method(source.token).owner &&
                    signature(info.signature, {0, 1, 0x1c, 0x0f, 0x11, 0x9c, 0x34}), offset);
            return service(Service::Managed, Value::RawShell);
        }
        if (carrier == Role::Multicast) {
            const auto operation = (info.flags & 0x2000) ? Service::DelegateMulticastSlow
                                                        : Service::DelegateMulticastInvoke;
            require(matches(operation), offset);
            return service(operation, Value::Primary);
        }
        require(carrier == Role::Invoke && matches(Service::DelegateInvokeMethod), offset);
        return service(Service::DelegateInvokeMethod, Value::Aux);
    }

    // These carriers have acyclic IL. A forward merge must agree on every
    // live source and assigned field. No arbitrary numerical operations.
    void inspect(const std::vector<il::Decoded>& code) {
        if (carrier == Role::HandleBridge) {
            const auto owner = scope.find_type(source.image, "System", "Delegate").token;
            require(code.size() == 6);
            for (const auto& ins : code) require(ins.prefixes.empty(), ins.il_offset);
            require(code[0].code == Code::Ldarga && code[0].operand == 0, code[0].il_offset);
            require(code[1].code == Code::Call &&
                    handle_factory(scope, source.image, code[1].operand, owner), code[1].il_offset);
            require(code[2].code == Code::Ldarga && code[2].operand == 1, code[2].il_offset);
            require(code[3].code == Code::Call && code[3].operand == code[1].operand, code[3].il_offset);
            require(code[4].code == Code::Call && (code[4].operand >> 24) == 6 &&
                    role(scope, {source.image, code[4].operand}) == Role::EqualHandles, code[4].il_offset);
            require(code[5].code == Code::Ret, code[5].il_offset);
            services.emplace(code[1].il_offset, Service::DelegateHandle);
            services.emplace(code[3].il_offset, Service::DelegateHandle);
            services.emplace(code[4].il_offset, Service::Managed);
            consumers.emplace(code[4].il_offset, code[4].operand);
            return;
        }
        if (carrier == Role::EqualHandles) {
            require(code.size() == 6);
            for (const auto& ins : code) require(ins.prefixes.empty(), ins.il_offset);
            require(code[0].code == Code::Ldarg && code[0].operand == 0, code[0].il_offset);
            require(code[1].code == Code::Ldarg && code[1].operand == 1, code[1].il_offset);
            require(code[2].code == Code::Call && (code[2].operand >> 24) == 6 &&
                    classify_service(scope, {source.image, code[2].operand},
                                     {Service::DelegateEqualHandles}) == Service::DelegateEqualHandles,
                    code[2].il_offset);
            require(code[3].code == Code::LdcI4 && code[3].operand == 0, code[3].il_offset);
            require(code[4].code == Code::CgtUn, code[4].il_offset);
            require(code[5].code == Code::Ret, code[5].il_offset);
            services.emplace(code[2].il_offset, Service::DelegateEqualHandles);
            return;
        }
        std::map<Id, State> incoming;
        std::optional<State> active{State{}};
        bool returned = false;
        for (const auto& ins : code) {
            const auto offset = ins.il_offset;
            const auto join = incoming.find(offset);
            if (join != incoming.end()) {
                require(!active || active->agrees(join->second), offset);
                active = std::move(join->second);
                incoming.erase(join);
            }
            require(active && ins.prefixes.empty(), offset);
            auto& state = *active;
            const auto pop = [&] { return state.pop(offset); };
            const auto push = [&](Value value) { state.stack.push_back(value); };
            const auto branch = [&](const State& outgoing) {
                require(ins.operand > offset, offset);
                const auto item = incoming.emplace(ins.operand, outgoing);
                require(item.second || item.first->second.agrees(outgoing), offset);
            };
            switch (ins.code) {
            case Code::Nop: break;
            case Code::Ldarg:
                if (!ins.operand) push(carrier == Role::Allocation ? Value::TableView : Value::Source);
                else {
                    require(carrier == Role::Constructor && ins.operand <= 3, offset);
                    push(ins.operand == 1 ? Value::List : ins.operand == 2 ? Value::Count : Value::Reuse);
                }
                break;
            case Code::Stloc:
                require(ins.operand < state.locals.size(), offset);
                state.locals[ins.operand] = pop();
                break;
            case Code::Ldloc:
                require(ins.operand < state.locals.size() && state.locals[ins.operand] != Value::Unbound, offset);
                push(state.locals[ins.operand]);
                break;
            case Code::Call: push(call(state, ins)); break;
            case Code::Dup:
                require(!state.stack.empty(), offset);
                push(state.stack.back());
                break;
            case Code::Pop: require(pop() == Value::RawShell, offset); break;
            case Code::ConvI:
                require(pop() == Value::Count, offset);
                push(Value::Size);
                break;
            case Code::ConvU:
                require(pop() == Value::Zero, offset);
                push(Value::Zero);
                break;
            case Code::LdcI4:
                require(!ins.operand, offset);
                push(Value::Zero);
                break;
            case Code::Ldfld: {
                require(state.path == State::Path::Reuse && pop() == Value::Source, offset);
                const auto field = slot(scope, source.image, ins.operand);
                require(field == Slot::Primary || field == Slot::Aux, offset);
                push(field == Slot::Primary ? Value::Primary : Value::Aux);
                fields.emplace(offset);
                break;
            }
            case Code::Stfld:
                state.store(slot(scope, source.image, ins.operand), offset);
                fields.emplace(offset);
                break;
            case Code::Br: branch(state); active.reset(); break;
            case Code::Brfalse:
            case Code::Brtrue: {
                const auto test = pop();
                if (test == Value::Reuse) {
                    require(state.path == State::Path::Unknown && !(state.assigned & entries), offset);
                    const auto truth = ins.code == Code::Brtrue;
                    state.path = truth ? State::Path::Reuse : State::Path::Fresh;
                    branch(state);
                    state.path = truth ? State::Path::Fresh : State::Path::Reuse;
                } else {
                    require(test == Value::RawShell && carrier == Role::Allocation, offset);
                    branch(state);
                }
                break;
            }
            case Code::Beq:
            case Code::BneUn:
                require(pop() == Value::Zero && pop() == Value::Primary, offset);
                branch(state);
                break;
            case Code::Ret: {
                const auto output = carrier == Role::Allocation ? Value::RawShell :
                                    carrier == Role::Constructor ? Value::Shell :
                                    carrier == Role::Multicast ? Value::Primary : Value::Aux;
                require(pop() == output && state.stack.empty(), offset);
                if (carrier == Role::Constructor) require(state.allocated && state.assigned == complete, offset);
                returned = true;
                active.reset();
                break;
            }
            default: require(false, offset);
            }
        }
        require(!active && incoming.empty() && returned);
    }

    // A target or opaque entry can be consumed by equality in the same
    // basic block. No alternate predecessor may supply either operand.
    void comparisons(const std::vector<il::Decoded>& code) {
        std::set<Id> targets;
        for (const auto& op : code) {
            if ((op.code >= Code::Br && op.code <= Code::BltUn) || op.code == Code::Leave) {
                targets.insert(op.operand);
            }
            if (op.code == Code::Switch) targets.insert(op.targets.begin(), op.targets.end());
        }
        // Only an unmodified object argument guarded directly by
        // Delegate::InternalEqualTypes(this, obj) may use Unsafe::As<MulticastDelegate>.
        const auto& image = scope.image(source.image);
        const auto info = image.method(source.token);
        const auto delegate_owner = scope.find_type(source.image, "System", "Delegate").token;
        if (info.owner == scope.find_type(source.image, "System", "MulticastDelegate").token &&
            !(info.flags & 0x10) && signature(info.signature, {0x20, 1, 2, 0x1c}) &&
            std::none_of(code.begin(), code.end(), [](const auto& ins) {
                return ins.code == Code::Ldarga || ins.code == Code::Starg;
            })) {
            const auto& rows = image.tables();
            for (std::size_t pos = 7; pos < code.size(); ++pos) {
                const auto& cast = code[pos];
                const auto& source_value = code[pos - 1];
                if (cast.code != Code::Call || (cast.operand >> 24) != 0x2b || !cast.prefixes.empty() ||
                    source_value.code != Code::Ldarg || source_value.operand != 1 ||
                    !source_value.prefixes.empty() || targets.count(cast.il_offset)) continue;
                const auto& g0 = code[pos - 7];
                const auto& g1 = code[pos - 6];
                const auto& gcall = code[pos - 5];
                const auto& gbr = code[pos - 4];
                const auto& gzero = code[pos - 3];
                const auto& gret = code[pos - 2];
                if (g0.code != Code::Ldarg || g0.operand != 0 || !g0.prefixes.empty() ||
                    g1.code != Code::Ldarg || g1.operand != 1 || !g1.prefixes.empty() ||
                    gcall.code != Code::Call || (gcall.operand >> 24) != 6 || !gcall.prefixes.empty() ||
                    gbr.code != Code::Brtrue || gbr.operand != source_value.il_offset || !gbr.prefixes.empty() ||
                    gzero.code != Code::LdcI4 || gzero.operand != 0 || !gzero.prefixes.empty() ||
                    gret.code != Code::Ret || !gret.prefixes.empty()) continue;
                bool clean_guard = true;
                for (std::size_t j = pos - 6; j <= pos - 2; ++j) {
                    if (targets.count(code[j].il_offset)) {
                        clean_guard = false;
                        break;
                    }
                }
                if (!clean_guard) continue;
                const auto guard_info = image.method(gcall.operand);
                if (guard_info.owner != delegate_owner || guard_info.name != "InternalEqualTypes" ||
                    guard_info.flags != 0x93 || !guard_info.rva ||
                    !signature(guard_info.signature, {0, 2, 2, 0x1c, 0x1c})) continue;
                const auto coded = rows.column(cast.operand, 0);
                const Def target{source.image, 0x06000000u | (coded >> 1)};
                if (!(coded & 1) && reference_cast(rows, cast.operand, info.owner) &&
                    matches_array_projection(scope, target, Service::ArrayRawView)) {
                    services.emplace(cast.il_offset, Service::DelegateCast);
                }
            }
        }
        if (info.owner == delegate_owner) {
            for (const auto& ins : code) {
                if (ins.code == Code::Ldfld && ins.prefixes.empty() &&
                    slot(scope, source.image, ins.operand) == Slot::Cache) fields.emplace(ins.il_offset);
            }
        }
        for (std::size_t i = 0; i + 3 < code.size(); ++i) {
            const auto& first = code[i];
            if (first.code != Code::Ldfld || !first.prefixes.empty()) continue;
            const auto id = slot(scope, source.image, first.operand);
            if (id != Slot::Primary && id != Slot::Aux && id != Slot::Target) continue;
            if (id == Slot::Aux || id == Slot::Primary) {
                const auto& zero = code[i + 1];
                const auto& equality = code[i + 2];
                if (zero.code == Code::Ldsfld && (zero.operand >> 24) == 4 &&
                    (equality.code == Code::Beq || equality.code == Code::BneUn || equality.code == Code::Ceq) &&
                    !targets.count(zero.il_offset) && !targets.count(equality.il_offset) &&
                    zero.prefixes.empty() && equality.prefixes.empty()) {
                    const auto owner = scope.find_type(source.image, "System", "IntPtr").token;
                    const auto index = zero.operand & 0xffffffu;
                    const auto& rows = image.tables();
                    if (index >= rows.column(owner, 4) && index < rows.column(owner + 1, 4) &&
                        rows.column(zero.operand, 0) == 0x36 &&
                        rows.string(rows.column(zero.operand, 1)) == "Zero" &&
                        signature(rows.blob(rows.column(zero.operand, 2)), {6, 0x18})) {
                        fields.emplace(first.il_offset);
                        continue;
                    }
                }
            }
            const auto& load = code[i + 1];
            const auto& second = code[i + 2];
            const auto cmp = code[i + 3].code;
            if ((load.code != Code::Ldarg && load.code != Code::Ldloc) ||
                second.code != Code::Ldfld || second.operand != first.operand ||
                (cmp != Code::Beq && cmp != Code::BneUn && cmp != Code::Ceq)) continue;
            for (auto j = i + 1; j <= i + 3; ++j) {
                require(!targets.count(code[j].il_offset) && code[j].prefixes.empty(), code[j].il_offset);
            }
            fields.emplace(first.il_offset);
            fields.emplace(second.il_offset);
            i += 3;
        }
    }
};

}  // namespace

DelegateView DelegateView::prove(Table& table, Id caller, bool entry, Id& remaining) {
    DelegateView result;
    const auto& scope = table.scope();
    const auto& method = table.method(caller);
    const auto source = method.definition;
    if (source.image != scope.core_library() || !scope.is_framework(source.image)) return result;
    const auto carrier = role(scope, source);
    if (carrier == Role::Other && !types::is_delegate_storage_owner(table, method.owner)) return result;
    const auto body = scope.image(source.image).body(source.token);
    if (carrier == Role::Other && body.has_eh) return result;
    require(!body.has_eh && (!entry || carrier == Role::Other));
    // One scan for the projection, one for its checked sites, and one
    // for the independent publication check. Service checks charge separately.
    intrinsic_call::reserve_scans(source, unknown_offset, body.il.size, remaining);
    intrinsic_call::reserve_scans(source, unknown_offset, body.il.size, remaining);
    intrinsic_call::reserve_scans(source, unknown_offset, body.il.size, remaining);
    const auto code = il::decode(body.il);
    Proof proof{scope, source, carrier, {}, {}, {}};
    if (carrier == Role::Other) proof.comparisons(code);
    else proof.inspect(code);
    result.consumers_ = std::move(proof.consumers);
    const ValueType object{Kind::Ref, table.primitive(0x1c)};
    const ValueType word{Kind::NativeInt, table.primitive(0x18)};
    const ValueType multicast{Kind::Ref, table.core_type("MulticastDelegate")};
    const ValueType delegate_slot{Kind::ByRef, table.core_type("Delegate")};
    if (carrier != Role::Other) {
        const auto locals = table.locals(caller);
        if (carrier == Role::Multicast) {
            require(locals.size() == 2);
            for (const auto id : locals) {
                const auto& item = table.type(id);
                require(item.element == 0x0f && item.arguments.size() == 1);
            }
            require(table.type(table.type(locals[0]).arguments.front()).definition ==
                    scope.find_type(source.image, "System.Runtime.CompilerServices", "MethodTable") &&
                    table.type(locals[1]).arguments.front() == table.primitive(1));
            result.locals_.emplace(0, object);
            result.locals_.emplace(1, word);
        } else if (carrier == Role::Constructor) {
            require(locals.size() == 1 && locals.front() == multicast.type);
        } else {
            require(locals.empty());
            if (carrier == Role::Allocation) result.parameters_.emplace(0, object);
            if (carrier == Role::EqualHandles) {
                result.parameters_.emplace(0, delegate_slot);
                result.parameters_.emplace(1, delegate_slot);
            }
        }
    }
    for (const auto& ins : code) {
        if (proof.fields.count(ins.il_offset)) {
            const auto op = ins.code == Code::Ldfld ? ManagedOp::LoadField : ManagedOp::StoreField;
            result.fields_.emplace(ins.il_offset, Field{ins.operand, op});
        }
        const auto pos = proof.services.find(ins.il_offset);
        if (pos == proof.services.end()) continue;
        const auto service = pos->second;
        ir::ManagedBinding binding;
        binding.symbol = table.bind_method(caller, ins.operand);
        binding.parameters = {object};
        binding.value = object;
        binding.service = static_cast<Id>(service);
        if (service == Service::DelegateCast) {
            const auto& cast = table.method(binding.symbol);
            require(cast.arguments.size() == 1 && cast.arguments.front() == multicast.type &&
                    cast.result == multicast.type && matches_array_projection(scope, cast.definition,
                                                                             Service::ArrayRawView),
                    ins.il_offset);
            binding.value = multicast;
        } else if (service == Service::DelegateHandle) {
            const auto& create = table.method(binding.symbol);
            require(create.arguments.size() == 1 && create.arguments.front() == delegate_slot.type,
                    ins.il_offset);
            binding.parameters = {delegate_slot};
            binding.value = delegate_slot;
        } else if (service == Service::DelegateEqualHandles) {
            binding.parameters = {delegate_slot, delegate_slot};
            binding.value = {Kind::I32, table.primitive(8)};
        } else if (service == Service::Managed && carrier == Role::HandleBridge) {
            binding.parameters = {delegate_slot, delegate_slot};
            binding.value = {Kind::I32, table.primitive(2)};
        } else if (service == Service::DelegateInvokeMethod || service == Service::DelegateMulticastInvoke ||
                   service == Service::DelegateMulticastSlow) {
            binding.value = word;
        }
        result.calls_.emplace(ins.il_offset, Call{ins.operand, std::move(binding)});
    }
    return result;
}

std::optional<ValueType> DelegateView::local(Id index) const {
    const auto item = locals_.find(index);
    if (item != locals_.end()) return item->second;
    return {};
}

std::optional<ValueType> DelegateView::parameter(Id index) const {
    const auto item = parameters_.find(index);
    if (item != parameters_.end()) return item->second;
    return {};
}

std::optional<ir::ManagedBinding> DelegateView::binding(ManagedOp op, Id token, Id offset) const {
    const auto item = calls_.find(offset);
    if (item == calls_.end()) return {};
    require(op == ManagedOp::Call && token == item->second.token, offset);
    return item->second.binding;
}

bool DelegateView::field(ManagedOp op, Id token, Id offset) const {
    const auto item = fields_.find(offset);
    return item != fields_.end() && op == item->second.op && token == item->second.token;
}

void DelegateView::check_consumer(const Scope& scope, Def target, Id offset) const {
    const auto carrier = role(scope, target);
    if (carrier == Role::Allocation || carrier == Role::Multicast ||
        carrier == Role::Invoke || carrier == Role::EqualHandles) {
        const auto use = consumers_.find(offset);
        require(use != consumers_.end() && use->second == target.token, offset);
    }
}

bool DelegateView::available(const Table& table, Id caller, const ir::ManagedSite& site) {
    const auto& scope = table.scope();
    const auto source = table.method(caller).definition;
    const auto carrier = role(scope, source);
    const auto service = static_cast<Service>(site.binding.service);
    if ((carrier == Role::Other && (source.image != scope.core_library() || !scope.is_framework(source.image))) ||
        site.op != ManagedOp::Call || site.source == UINT32_MAX || site.source != site.destination ||
        !site.binding.symbol || site.count != site.binding.parameters.size() ||
        !(site.result == site.binding.value) || site.result.readonly_byref) return false;
    const bool pair = service == Service::DelegateEqualHandles;
    if (site.count != (pair ? 2u : 1u)) return false;
    if (pair && site.source > UINT32_MAX - 1) return false;
    const auto has_root = [&](Id slot_index, ValueType expected) {
        bool rooted = false;
        for (const auto& root : site.roots) {
            if (root.slot != slot_index) continue;
            if (rooted || !(root.value == expected)) return false;
            rooted = true;
        }
        return rooted;
    };
    const auto delegate_type = scope.find_type(source.image, "System", "Delegate");
    if (service == Service::DelegateHandle || pair) {
        for (Id j = 0; j < site.count; ++j) {
            const auto param = site.binding.parameters[j];
            if (param.kind != Kind::ByRef || !param.type || param.readonly_byref ||
                !(table.type(param.type).definition == delegate_type) ||
                !table.type(param.type).arguments.empty() || !has_root(site.source + j, param)) {
                return false;
            }
        }
    } else {
        const auto receiver = site.binding.parameters.front();
        if (receiver.kind != Kind::Ref || !receiver.type || receiver.readonly_byref ||
            table.type(receiver.type).element != 0x1c) return false;
        const auto expected = service == Service::DelegateTypeView
            ? ValueType{Kind::Ref, table.method(caller).owner} : receiver;
        if (!has_root(site.source, expected)) return false;
    }
    const auto body = scope.image(source.image).body(source.token);
    if (body.has_eh) return false;
    const auto code = il::decode(body.il);
    Proof proof{scope, source, carrier, {}, {}, {}};
    if (carrier == Role::Other) proof.comparisons(code);
    else proof.inspect(code);
    const auto item = proof.services.find(site.il_offset);
    if (item == proof.services.end() || item->second != service || service == Service::Managed) return false;
    const auto& target = table.method(site.binding.symbol);
    if (target.definition.image != source.image) return false;
    const auto position = std::find_if(code.begin(), code.end(),
        [&](const auto& ins) { return ins.il_offset == site.il_offset; });
    if (position == code.end()) return false;
    if (service == Service::DelegateCast) {
        const auto& rows = scope.image(source.image).tables();
        if (rows.column(position->operand, 0) != ((target.definition.token & 0xffffffu) << 1) ||
            target.arguments.size() != 1 || target.arguments.front() != target.result ||
            !matches_array_projection(scope, target.definition, Service::ArrayRawView) ||
            !(table.type(target.result).definition == scope.find_type(source.image, "System", "MulticastDelegate")) ||
            !(site.result == ValueType{Kind::Ref, target.result})) return false;
    } else if (service == Service::DelegateHandle) {
        const auto& rows = scope.image(source.image).tables();
        if (rows.column(position->operand, 0) != ((target.definition.token & 0xffffffu) << 1) ||
            target.arguments.size() != 1 || target.arguments.front() != site.binding.parameters.front().type ||
            !(site.result == site.binding.parameters.front())) return false;
    } else if (pair) {
        if (position->operand != target.definition.token || site.result.kind != Kind::I32 ||
            !site.result.type || table.type(site.result.type).element != 8) return false;
    } else {
        if (position->operand != target.definition.token) return false;
        if (service == Service::DelegateTypeView || service == Service::InternalAllocFast) {
            if (!(site.result == site.binding.parameters.front())) return false;
        } else if (site.result.kind != Kind::NativeInt || site.result.readonly_byref ||
                   !site.result.type || table.type(site.result.type).element != 0x18) return false;
    }
    ir::ManagedBinding expected;
    expected.symbol = site.binding.symbol;
    expected.service = site.binding.service;
    expected.value = site.result;
    expected.parameters = site.binding.parameters;
    return expected == site.binding;
}


// Re-check field permissions and use sites at publication. A trusted body
// does not imply that an edited plan still carries the same slot or root.
void validate_delegate_views(const Table& table, Id caller, const ir::CheckedMethod& checked) {
    const auto& scope = table.scope();
    const auto& member = table.method(caller);
    const auto source = member.definition;
    if (source.image != scope.core_library() || !scope.is_framework(source.image)) return;
    const auto owner = table.type(member.owner).definition;
    const auto carrier = role(scope, source);
    if (carrier == Role::Other && !(owner == scope.find_type(source.image, "System", "Delegate")) &&
        !(owner == scope.find_type(source.image, "System", "MulticastDelegate"))) return;
    const auto body = scope.image(source.image).body(source.token);
    if (body.has_eh && carrier == Role::Other) return;
    require(!body.has_eh && checked.regions.empty());
    const auto code = il::decode(body.il);
    Proof proof{scope, source, carrier, {}, {}, {}};
    if (carrier == Role::Other) proof.comparisons(code);
    else proof.inspect(code);
    std::map<Id, Id> used;
    for (const auto& site : checked.sites) {
        const auto offset = site.il_offset;
        const auto raw = std::lower_bound(code.begin(), code.end(), offset,
            [](const auto& ins, Id key) { return ins.il_offset < key; });
        if (proof.fields.count(offset)) {
            require(raw != code.end() && raw->il_offset == offset && site.binding.symbol &&
                    used.emplace(offset, 0).second, offset);
            const bool store = raw->code == Code::Stfld;
            const auto& field = table.field(site.binding.symbol);
            const auto slot_kind = slot(scope, source.image, raw->operand);
            const bool ref = slot_kind == Slot::List || slot_kind == Slot::Target || slot_kind == Slot::Cache;
            const ValueType value{ref ? Kind::Ref : Kind::NativeInt, field.value};
            require(field.definition == Def{source.image, raw->operand} &&
                    site.op == (store ? ManagedOp::StoreField : ManagedOp::LoadField) &&
                    site.count == (store ? 2u : 1u) && site.source <= UINT32_MAX - site.count &&
                    site.result == (store ? ValueType{} : value) &&
                    site.destination == (store ? 0u : site.source), offset);
            ir::ManagedBinding expected;
            expected.symbol = site.binding.symbol;
            expected.owner = {Kind::Ref, field.owner};
            expected.value = value;
            require(expected == site.binding, offset);
            for (Id j = 0; j < site.count; ++j) {
                bool found = false;
                for (const auto& root : site.roots) {
                    if (root.slot != site.source + j) continue;
                    require(!found && root.value.type && root.value.kind == Kind::Ref &&
                            !root.value.readonly_byref, offset);
                    found = true;
                }
                require(found == (!j || ref), offset);
            }
        } else if (proof.services.count(offset)) {
            require(site.op == ManagedOp::Call && site.binding.service == static_cast<Id>(proof.services.at(offset)) &&
                    used.emplace(offset, 0).second, offset);
        } else if (site.op == ManagedOp::StoreField || site.op == ManagedOp::FieldAddress) {
            require(site.binding.symbol && slot(scope, source.image,
                table.field(site.binding.symbol).definition.token) == Slot::Other, offset);
        }
        if (const auto item = proof.consumers.find(offset); item != proof.consumers.end()) {
            require(site.op == ManagedOp::Call && !site.binding.service && site.binding.symbol &&
                    table.method(site.binding.symbol).definition == Def{source.image, item->second}, offset);
        }
    }
    for (const auto& ins : checked.instructions) {
        if (ins.op != ir::Op::Managed || ins.y >= checked.sites.size()) continue;
        const auto& site = checked.sites[ins.y];
        const auto item = used.find(site.il_offset);
        if (item != used.end()) {
            require(!item->second++ && ins.il_offset == site.il_offset && ins.x == site.source &&
                    ins.z == site.count, site.il_offset);
        }
    }
    for (const auto& item : used) require(item.second == 1, item.first);
}

}  // namespace novaclr::bcl::net10
