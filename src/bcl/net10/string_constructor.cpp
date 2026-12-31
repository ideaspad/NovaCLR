#include "string_constructor.h"

#include "core_bootstrap.h"
#include "intrinsic_call.h"
#include "il/decode.h"
#include "il/verify.h"
#include "service_catalog.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>

namespace novaclr::bcl::net10 {
namespace {

using Index = std::uint32_t;
using types::InstantiationTable;
using types::MethodId;
using ir::Kind;
using ir::ManagedOp;

void require(bool condition, Index offset = unknown_offset) {
    if (!condition) {
        throw Failure{Error::Unsupported, "Unproven string construction path", unknown_offset, offset};
    }
}

template<std::size_t N>
bool matches(Bytes bytes, const std::uint8_t (&shape)[N]) {
    return bytes.size == N && std::equal(shape, shape + N, bytes.data);
}

using il::Code;
using ir::Op;

bool framework_body(const InstantiationTable& table, MethodId caller) {
    const auto def = table.method(caller).definition;
    const auto& scope = table.scope();
    return def.image == scope.core_library() && scope.is_framework(def.image) &&
           scope.image(def.image).method(def.token).rva != 0;
}

bool allocator_call(const InstantiationTable& table, MethodId caller, const il::Decoded& call) {
    // An ordinary method can request a fresh object. Permission is issued
    // only after checking the completed graph, never by a caller identity.
    const auto& method = table.method(caller);
    return call.code == Code::Call && call.prefixes.empty() && call.operand >> 24 == 6 &&
           table.type(method.result).element == 14 &&
           matches_string_allocator(table.scope(), {method.definition.image, call.operand});
}

std::vector<il::Decoded> instructions(const InstantiationTable& table, MethodId caller) {
    const auto def = table.method(caller).definition;
    return il::decode(table.scope().image(def.image).body(def.token).il);
}

bool string_field_site(const InstantiationTable& table, MethodId caller,
                       types::FieldId field, Index offset) {
    if (!framework_body(table, caller) || table.method(caller).owner != table.field(field).owner ||
        CoreBootstrap::string_field(table, field) != StringField::FirstChar) {
        return false;
    }
    for (const auto& ins : instructions(table, caller)) {
        if (ins.il_offset == offset) {
            return ins.code == Code::Ldflda && ins.operand == table.field(field).definition.token &&
                   ins.prefixes.empty();
        }
    }
    return false;
}

}  // namespace

bool concat_allocator(const InstantiationTable& table, MethodId caller, Index offset) {
    if (!framework_body(table, caller)) return false;
    for (const auto& ins : instructions(table, caller)) {
        if (ins.il_offset == offset) return allocator_call(table, caller, ins);
    }
    return false;
}

bool is_string_fill(const InstantiationTable& table, MethodId caller,
                    types::FieldId field, Index offset) {
    if (!string_field_site(table, caller, field, offset)) return false;
    const auto code = instructions(table, caller);
    // These immediate aliases also carry the legacy StringFill marker.
    // Other aliases are discovered by the closure analysis. In either case
    // only a live, owner-matched constructor can lend the actual writer.
    for (std::size_t i = 2; i < code.size(); ++i) {
        if (code[i].il_offset != offset) continue;
        if (code[i - 1].code == Code::Dup) return allocator_call(table, caller, code[i - 2]);
        return i >= 3 && code[i - 1].code == Code::Ldloc && code[i - 2].code == Code::Stloc &&
               code[i - 1].operand == code[i - 2].operand && allocator_call(table, caller, code[i - 3]);
    }
    return false;
}

bool is_string_copy_source(const InstantiationTable& table, MethodId caller,
                           types::FieldId field, Index offset) {
    return string_field_site(table, caller, field, offset) && !is_string_fill(table, caller, field, offset);
}

bool is_string_store(const InstantiationTable& table, MethodId caller,
                     types::FieldId field, Index offset) {
    if (!framework_body(table, caller) || table.method(caller).owner != table.field(field).owner ||
        CoreBootstrap::string_field(table, field) != StringField::FirstChar) {
        return false;
    }
    const auto code = instructions(table, caller);
    std::set<Index> targets;
    for (const auto& ins : code) {
        if (ins.code == Code::Switch) {
            targets.insert(ins.targets.begin(), ins.targets.end());
        } else if (ins.code >= Code::Br && ins.code < Code::Switch) {
            targets.insert(ins.operand);
        }
    }
    for (std::size_t i = 3; i < code.size(); ++i) {
        if (code[i].il_offset != offset) continue;
        if (code[i].code != Code::Stfld || code[i].operand != table.field(field).definition.token ||
            !code[i].prefixes.empty() || !code[i - 1].prefixes.empty() ||
            (code[i - 1].code != Code::Ldarg && code[i - 1].code != Code::LdcI4 &&
             code[i - 1].code != Code::Ldloc)) {
            return false;
        }
        std::size_t alloc = 0;
        if (code[i - 2].code == Code::Dup && code[i - 2].prefixes.empty() &&
            allocator_call(table, caller, code[i - 3])) {
            alloc = i - 3;
        } else if (i >= 4 && code[i - 2].code == Code::Ldloc && code[i - 3].code == Code::Stloc &&
                   code[i - 2].operand == code[i - 3].operand &&
                   code[i - 2].prefixes.empty() && code[i - 3].prefixes.empty() &&
                   allocator_call(table, caller, code[i - 4])) {
            alloc = i - 4;
        } else {
            return false;
        }
        for (std::size_t j = alloc + 1; j <= i; ++j) {
            if (targets.count(code[j].il_offset)) return false;
        }
        return true;
    }
    return false;
}

bool returns_string_view(InstantiationTable& table, MethodId caller) {
    const auto& method = table.method(caller);
    if (!framework_body(table, caller) || (method.flags & 0x10) || method.owner != table.core_type("String") ||
        !method.parameters.empty() || method.result != table.byref(table.primitive(3))) return false;
    const auto code = instructions(table, caller);
    if (code.size() != 3 || code[0].code != Code::Ldarg || code[0].operand ||
        code[1].code != Code::Ldflda || code[2].code != Code::Ret) return false;
    return string_field_site(table, caller, table.bind_field(caller, code[1].operand), code[1].il_offset);
}

bool is_string_byte_view(const InstantiationTable& table, MethodId caller,
                         const ir::ManagedBinding& binding, Index offset) {
    if (!intrinsic_call::static_call(binding) || binding.parameters.size() != 1 ||
        binding.parameters.front().kind != Kind::ByRef || binding.value.kind != Kind::ByRef ||
        binding.parameters.front().readonly_byref || binding.value.readonly_byref ||
        (binding.service && binding.service != static_cast<Index>(Service::ReinterpretByRef))) return false;
    const auto character = binding.parameters.front().type;
    const auto target_elem = binding.value.type;
    if (!character || !target_elem || table.type(character).element != 3 ||
        (table.type(target_elem).element != 5 && table.type(target_elem).element != 7) ||
        !framework_body(table, caller)) return false;
    const auto& method = table.method(caller);
    const auto& owner = table.type(method.owner);
    const auto& result = table.type(method.result);
    if ((method.flags & 0x10) || owner.element != 14 || !owner.definition.token ||
        owner.definition.image != method.definition.image || !method.parameters.empty() ||
        result.element != 0x10 || result.arguments.size() != 1 || result.arguments.front() != target_elem) return false;
    const auto& image = table.scope().image(method.definition.image);
    const auto body = image.body(method.definition.token);
    if (body.has_eh || body.local_signature) return false;
    const auto code = il::decode(body.il);
    // Structural proof of an interior address with no intervening stores,
    // branch, local, address arithmetic, second use or native conversion.
    if (code.size() != 4 || code[0].code != Code::Ldarg || code[0].operand ||
        code[1].code != Code::Ldflda || code[2].code != Code::Call ||
        code[2].il_offset != offset || code[3].code != Code::Ret ||
        std::any_of(code.begin(), code.end(), [](const auto& ins) { return !ins.prefixes.empty(); }) ||
        !intrinsic_call::method_spec(table, caller, code[2], binding.symbol)) return false;
    const auto& tables = image.tables();
    const auto field = code[1].operand;
    const auto row = field & 0x00ffffffu;
    const auto type = owner.definition.token;
    const auto end = (type & 0x00ffffffu) == tables.rows(2) ? tables.rows(4) + 1 : tables.column(type + 1, 4);
    if (field >> 24 != 4 || row < tables.column(type, 4) || row >= end || tables.column(field, 0) != 0x81 ||
        tables.string(tables.column(field, 1)) != "_firstChar") return false;
    const auto sig = tables.blob(tables.column(field, 2));
    if (sig.size != 2 || sig.data[0] != 6 || sig.data[1] != 3) return false;
    const auto& target = table.method(binding.symbol);
    if (!(target.flags & 0x10) || target.arguments.size() != 2 || target.arguments[0] != character ||
        target.arguments[1] != target_elem || target.parameters.size() != 1 || target.result != method.result) return false;
    const auto& parameter = table.type(target.parameters.front());
    return parameter.element == 0x10 && parameter.arguments.size() == 1 && parameter.arguments[0] == character &&
           classify_service(table.scope(), target.definition, {Service::ReinterpretByRef}) ==
               Service::ReinterpretByRef;
}

ir::Fact literal_length(InstantiationTable& table, const ir::ManagedBinding& binding,
                        const ir::Fact* args, Index count) {
    if (!args || count != 1 ||
        !binding.symbol || binding.constructor || binding.service || binding.host_callback || binding.delegate ||
        !binding.parameters.empty() || binding.owner.kind != Kind::Ref || !binding.owner.type ||
        table.type(binding.owner.type).element != 14 || binding.value.kind != Kind::I32 ||
        !framework_body(table, binding.symbol)) return {};
    const auto& method = table.method(binding.symbol);
    if (method.owner != binding.owner.type || (method.flags & 0x10) || !method.parameters.empty() ||
        method.result != table.primitive(8) || method.result != binding.value.type) return {};
    const auto body = table.scope().image(method.definition.image).body(method.definition.token);
    if (body.has_eh || body.local_signature || binding.constrained_type || binding.function) return {};
    const auto code = il::decode(body.il);
    if (code.size() != 3 || code[0].code != Code::Ldarg || code[0].operand ||
        !code[0].prefixes.empty() || !code[1].prefixes.empty() || !code[2].prefixes.empty() ||
        code[1].code != Code::Ldfld || code[2].code != Code::Ret ||
        CoreBootstrap::string_field(table, table.bind_field(binding.symbol, code[1].operand)) !=
            StringField::Length) return {};
    if (args->kind == ir::FactKind::StringLiteral) {
        if (args->bits > max_string_units) return {};
        return {ir::FactKind::I32, args->bits};
    }
    // Normal return proves the receiver is a live String. Its physical
    // allocation bound applies even if the length and identity are unknown.
    return {ir::FactKind::BelowUnsigned, max_string_units + 1};
}

namespace {

using Aliases = std::set<Index>;

struct BorrowState {
    Aliases slots;
    bool lent = false;
};

bool is_branch(Op op) {
    return (op >= Op::Br && op <= Op::BltUn) || (op >= Op::Bge64 && op <= Op::Blt64) ||
           ir::floating_branch(op);
}

// Lowered field/type services carry a FieldId or TypeId in binding.symbol
// rather than a MethodId, so numeric equality with allocator cannot denote a
// FastAllocateString call. Every such site is independently IL-authenticated.
bool non_method_call_service(const ir::ManagedSite& site) noexcept {
    const auto svc = static_cast<Service>(site.binding.service);
    if (site.op == ManagedOp::CallVirt) {
        return svc == Service::ArrayTypeMismatch;
    }
    if (site.op != ManagedOp::Call) return false;
    switch (svc) {
    case Service::RvaFieldAddress:
    case Service::FieldSpanData:
    case Service::InitializeArrayData:
    case Service::RawObjectData:
    case Service::ArrayLength:
    case Service::ArrayComponentSize:
    case Service::ArrayPayload:
    case Service::CloneBaseSize:
    case Service::CloneLength:
    case Service::CloneStride:
    case Service::MetadataFlags:
    case Service::RuntimeTypeCachePresent:
    case Service::RuntimeTypeCacheView:
    case Service::RuntimeTypeParentEnumTag:
    case Service::ArrayElementTypeId:
        return true;
    default:
        return false;
    }
}

// Check the unpublished object separately from the verifier's rules for
// addresses into it. A helper may load its length or borrow the payload,
// but may not expose the object or pass it to another helper.
class Construction {
    const InstantiationTable& table_;
    const std::map<MethodId, const ir::CheckedMethod*>& bodies_;
    MethodId allocator_;
    std::set<std::pair<MethodId, Index>>& verified_stores_;
    Index remaining_ = il::max_code_bytes;

public:
    Construction(const InstantiationTable& table, const std::map<MethodId, const ir::CheckedMethod*>& bodies,
                 MethodId allocator, std::set<std::pair<MethodId, Index>>& verified_stores)
        : table_(table), bodies_(bodies), allocator_(allocator), verified_stores_(verified_stores) {}

    bool inspect(MethodId id, Index start, Index owner, bool helper) {
        const auto found = bodies_.find(id);
        require(found != bodies_.end() && framework_body(table_, id));
        const auto& body = *found->second;
        require(body.regions.empty() && start < body.instructions.size() && owner < body.slot_count);
        const auto base = body.argument_count + body.local_count;
        // A local might have been addressed before the allocation.
        Aliases addressed;
        charge(body.sites.size());
        for (const auto& site : body.sites) {
            if (site.op == ManagedOp::Address) addressed.insert(site.source);
        }
        require(!addressed.count(owner));
        // Only loop targets need history after being processed. At a join
        // the exact owner aliases must agree. A write grant is a must fact:
        // once weakened it cannot become stronger on a later visit.
        std::set<Index> headers;
        charge(body.instructions.size() - start);
        for (Index pc = start; pc < body.instructions.size(); ++pc) {
            const auto& ins = body.instructions[pc];
            if (is_branch(ins.op) && ins.z <= pc) headers.insert(ins.z);
        }
        std::map<Index, BorrowState> history;
        std::map<Index, BorrowState> incoming;
        incoming.emplace(start, BorrowState{{owner}, false});
        bool reached = false;
        bool always_lent = true;
        while (!incoming.empty()) {
            auto next = incoming.begin();
            const auto pc = next->first;
            auto state = std::move(next->second);
            incoming.erase(next);
            charge(state.slots.size() + 1);
            const auto& ins = body.instructions[pc];
            const auto offset = ins.il_offset;
            if (headers.count(pc)) {
                auto [previous, first_visit] = history.emplace(pc, state);
                if (!first_visit) {
                    require(previous->second.slots == state.slots, offset);
                    if (!previous->second.lent || state.lent) continue;
                    previous->second.lent = false;
                }
            }
            auto forward = [&](Index target) {
                // A loop cannot re-enter or precede the granting allocation.
                require(target >= start && target < body.instructions.size(), offset);
                auto [position, inserted] = incoming.emplace(target, state);
                if (!inserted) {
                    require(position->second.slots == state.slots, offset);
                    position->second.lent &= state.lent;
                }
            };
            if (is_branch(ins.op)) {
                forward(ins.z);
                if (ins.op == Op::Br) continue;
            } else if (ins.op == Op::RetVoid || ins.op == Op::Ret) {
                require(helper && (ins.op == Op::RetVoid || !state.slots.count(ins.x)), offset);
                reached = true;
                always_lent &= state.lent;
                continue;
            } else if (ins.op == Op::Managed) {
                require(ins.y < body.sites.size(), offset);
                const auto& site = body.sites[ins.y];
                const auto& binding = site.binding;
                const auto op = site.op;
                require(site.il_offset == offset && site.source == ins.x && site.count == ins.z &&
                        site.source <= body.slot_count && site.count <= body.slot_count - site.source &&
                        binding.transfer == ir::CallTransfer::Normal && !binding.host_callback &&
                        op != ManagedOp::Switch && op != ManagedOp::Leave && op != ManagedOp::CallIndirect,
                        offset);
                const bool call = op == ManagedOp::Call || op == ManagedOp::CallVirt;
                require(!call || non_method_call_service(site) || binding.symbol != allocator_, offset);
                const auto limit = site.source + site.count;
                const auto first = state.slots.lower_bound(site.source);
                const bool consumes = first != state.slots.end() && *first < limit;
                if (op == ManagedOp::Return) {
                    require(helper ? !consumes : consumes && site.count == 1, offset);
                    reached = true;
                    always_lent &= state.lent;
                    continue;
                }
                if ((op == ManagedOp::StoreField &&
                     (binding.service == static_cast<Index>(Service::StringFill) ||
                      (binding.owner.kind == Kind::Ref && binding.owner.type &&
                       table_.type(binding.owner.type).element == 0x0e))) ||
                    (op == ManagedOp::Call &&
                     binding.service == static_cast<Index>(Service::StringFill))) {
                    require(consumes, offset);
                }
                if (consumes && op != ManagedOp::Copy) {
                    const auto input = *first - site.source;
                    require(std::next(first) == state.slots.end() || *std::next(first) >= limit, offset);
                    if (op == ManagedOp::FieldAddress || op == ManagedOp::LoadField) {
                        const auto expected = op == ManagedOp::FieldAddress ? StringField::FirstChar : StringField::Length;
                        require(site.count == 1 && CoreBootstrap::string_field(table_, binding.symbol) == expected,
                                offset);
                        state.lent |= op == ManagedOp::FieldAddress;
                    } else if (op == ManagedOp::StoreField) {
                        require(!helper && input == 0 && site.count == 2 && site.result.kind == Kind::Void &&
                                binding.service == static_cast<Index>(Service::StringFill) &&
                                binding.owner.kind == Kind::Ref && binding.owner.type &&
                                table_.type(binding.owner.type).element == 0x0e &&
                                CoreBootstrap::string_field(table_, binding.symbol) == StringField::FirstChar &&
                                binding.value.kind == Kind::I32 && binding.value.type &&
                                table_.type(binding.value.type).element == 0x03 &&
                                !binding.unaligned &&
                                is_string_store(table_, id, binding.symbol, offset), offset);
                        state.lent = true;
                        verified_stores_.emplace(id, offset);
                    } else if (op == ManagedOp::Call &&
                               binding.service == static_cast<Index>(Service::StringFill)) {
                        require(!helper && input == 0 && site.count == 1 && site.destination == site.source &&
                                site.result.kind == Kind::ByRef && site.result.type &&
                                !site.result.readonly_byref &&
                                table_.type(site.result.type).element == 0x03 &&
                                binding.owner.kind == Kind::Ref && binding.owner.type &&
                                table_.type(binding.owner.type).element == 0x0e &&
                                binding.symbol && !binding.constructor && !binding.delegate &&
                                !binding.constrained_type && !binding.function &&
                                binding.vararg_start == UINT32_MAX &&
                                binding.parameters.empty() && binding.value == site.result, offset);
                        state.lent = true;
                        verified_stores_.emplace(id, offset);
                    } else {
                        require(call && !helper && !binding.service && !binding.delegate &&
                                binding.symbol && !binding.constrained_type && !binding.function, offset);
                        const auto& target = table_.method(binding.symbol);
                        require(!(target.flags & 0x40) && bodies_.count(binding.symbol) &&
                                bodies_.at(binding.symbol)->argument_count == site.count, offset);
                        state.lent |= inspect(binding.symbol, 0, input, true);
                    }
                }
                if (op == ManagedOp::Throw || op == ManagedOp::Rethrow) continue;
                const bool duplicate = op == ManagedOp::Copy && site.destination == limit &&
                                       site.source >= base;
                if (site.source >= base && !duplicate) {
                    state.slots.erase(first, state.slots.lower_bound(limit));
                }
                if (site.result.kind != Kind::Void) {
                    require(site.destination < body.slot_count, offset);
                    state.slots.erase(site.destination);
                    if (op == ManagedOp::Copy && consumes) {
                        require(site.count == 1 && site.result.kind == Kind::Ref &&
                                !addressed.count(site.destination), offset);
                        state.slots.insert(site.destination);
                    }
                }
            } else if (ins.op != Op::Nop) {
                // Scalar instructions cannot transport object identities.
                require(ins.op != Op::Call && ins.op != Op::StoreStatic, offset);
                state.slots.erase(ins.x);
            }
            forward(pc + 1);
        }
        require(reached);
        return always_lent;
    }

private:
    void charge(std::size_t amount) {
        if (amount > remaining_) {
            throw Failure{Error::LimitExceeded, "String construction analysis budget exceeded"};
        }
        remaining_ -= static_cast<Index>(amount);
    }
};

}  // namespace

void validate_string_construction(const InstantiationTable& table, const std::vector<StringMethod>& methods) {
    MethodId allocator = 0;
    std::set<std::pair<MethodId, Index>> all_string_stores;
    bool has_fill = false;
    for (const auto& method : methods) {
        require(method.body != nullptr);
        for (const auto& site : method.body->sites) {
            if (site.binding.service == static_cast<Index>(Service::StringFill)) {
                has_fill = true;
            }
            if ((site.op == ManagedOp::StoreField &&
                 (site.binding.service == static_cast<Index>(Service::StringFill) ||
                  (site.binding.owner.kind == Kind::Ref && site.binding.owner.type &&
                   table.type(site.binding.owner.type).element == 0x0e))) ||
                ((site.op == ManagedOp::Call || site.op == ManagedOp::CallVirt) &&
                 site.binding.service == static_cast<Index>(Service::StringFill))) {
                all_string_stores.emplace(method.id, site.il_offset);
            }
            if (site.binding.service != static_cast<Index>(Service::FastAllocateString)) continue;
            require(!allocator && matches_string_allocator(table.scope(), table.method(method.id).definition),
                    site.il_offset);
            allocator = method.id;
        }
    }
    if (!allocator) {
        require(!has_fill && all_string_stores.empty());
        return;
    }
    std::map<MethodId, const ir::CheckedMethod*> bodies;
    for (const auto& method : methods) require(bodies.emplace(method.id, method.body).second);
    std::set<std::pair<MethodId, Index>> verified_stores;
    Construction proof(table, bodies, allocator, verified_stores);
    bool used = false;
    for (const auto& method : methods) {
        const auto& body = *method.body;
        for (Index i = 0; i < body.instructions.size(); ++i) {
            const auto& ins = body.instructions[i];
            if (ins.op != Op::Managed || ins.y >= body.sites.size()) continue;
            const auto& site = body.sites[ins.y];
            if (non_method_call_service(site) || site.binding.symbol != allocator ||
                (site.op != ManagedOp::Call && site.op != ManagedOp::CallVirt &&
                 site.op != ManagedOp::LoadFunction && site.op != ManagedOp::LoadVirtualFunction)) continue;
            try {
                require(site.op == ManagedOp::Call && site.result.kind == Kind::Ref &&
                        site.binding.transfer == ir::CallTransfer::Normal && !site.binding.service &&
                        !site.binding.host_callback && !site.binding.delegate && !site.binding.function &&
                        !site.binding.constrained_type && site.binding.value == site.result &&
                        site.il_offset == ins.il_offset && site.count == 1 && ins.z == site.count &&
                        site.source == ins.x && site.destination == site.source &&
                        concat_allocator(table, method.id, ins.il_offset), ins.il_offset);
                proof.inspect(method.id, i + 1, site.destination, false);
                used = true;
            } catch (Failure& failure) {
                const auto def = table.method(method.id).definition;
                failure.token = def.token;
                failure.image_index = def.image;
                if (failure.il_offset == unknown_offset) failure.il_offset = ins.il_offset;
                throw;
            }
        }
    }
    require(used);
    for (const auto& store : all_string_stores) {
        require(verified_stores.count(store), store.second);
    }
}

MethodId array_string_factory(InstantiationTable& table, MethodId constructor) {
    // Only the runtime-implemented public constructor is redirected. Select
    // its unique private static counterpart from the same authenticated type.
    // Its actual IL, including null/empty handling, still goes through the
    // ordinary verifier and constructor ownership proof.
    const auto& declaration = table.method(constructor);
    const auto& scope = table.scope();
    require(matches_array_string_constructor(scope, declaration.definition, false) &&
            declaration.owner == table.core_type("String") && declaration.arguments.empty() &&
            declaration.parameters.size() == 1 && declaration.result == table.primitive(1));
    const auto& chars = table.type(declaration.parameters.front());
    require(chars.element == 0x1d && chars.arguments.size() == 1 &&
            chars.arguments.front() == table.primitive(3));
    const auto owner = table.type(declaration.owner).definition;
    const auto& rows = scope.image(owner.image).tables();
    const auto end = (owner.token & 0x00ffffffu) == rows.rows(2) ? rows.rows(6) + 1 :
                     rows.column(owner.token + 1, 5);
    Index candidate = 0;
    for (auto row = rows.column(owner.token, 5); row < end; ++row) {
        const auto token = 0x06000000u | row;
        if (!matches_array_string_constructor(scope, {owner.image, token}, true)) continue;
        require(!candidate);
        candidate = token;
    }
    require(candidate);
    const auto id = table.declared_method(declaration.owner, candidate);
    const auto& factory = table.method(id);
    require(factory.owner == declaration.owner && factory.result == declaration.owner &&
            factory.parameters == declaration.parameters && factory.arguments.empty());
    return id;
}

MethodId managed_string_factory(InstantiationTable& table, MethodId constructor) {
    const auto& declaration = table.method(constructor);
    const auto& scope = table.scope();
    require(matches_managed_string_constructor(scope, declaration.definition, false) &&
            declaration.owner == table.core_type("String") && declaration.arguments.empty() &&
            declaration.result == table.primitive(1));
    const auto owner = table.type(declaration.owner).definition;
    const auto& rows = scope.image(owner.image).tables();
    const auto end = (owner.token & 0x00ffffffu) == rows.rows(2) ? rows.rows(6) + 1 :
                     rows.column(owner.token + 1, 5);
    Index candidate = 0;
    for (auto row = rows.column(owner.token, 5); row < end; ++row) {
        const auto token = 0x06000000u | row;
        if (!matches_managed_string_constructor(scope, {owner.image, token}, true)) continue;
        const auto candidate_id = table.declared_method(declaration.owner, token);
        const auto& factory = table.method(candidate_id);
        if (factory.parameters != declaration.parameters) continue;
        require(!candidate);
        candidate = token;
    }
    require(candidate);
    const auto id = table.declared_method(declaration.owner, candidate);
    const auto& factory = table.method(id);
    require(factory.owner == declaration.owner && factory.result == declaration.owner &&
            factory.parameters == declaration.parameters && factory.arguments.empty());
    return id;
}

MethodId string_factory(InstantiationTable& table, MethodId constructor) {
    const auto& declaration = table.method(constructor);
    const auto& scope = table.scope();
    require(matches_string_constructor(scope, declaration.definition, false) &&
            declaration.owner == table.core_type("String") && declaration.arguments.empty() &&
            declaration.parameters.size() == 1);
    const auto id = table.declared_method(declaration.owner, 0x060009af);
    const auto& factory = table.method(id);
    require(matches_string_constructor(scope, factory.definition, true) &&
            factory.owner == declaration.owner && factory.result == declaration.owner &&
            factory.parameters == declaration.parameters && factory.arguments.empty() &&
            is_string_fill(table, id, table.bind_field(id, 0x04000383), 0x1d));
    require(CoreBootstrap::is_empty_string_field(table, table.bind_field(id, 0x04000381)));
    const auto allocator = table.bind_method(id, 0x06000966);
    require(matches_string_allocator(scope, table.method(allocator).definition));
    const auto get_length = table.bind_method(id, 0x0a000011);
    const auto& length = table.method(get_length);
    const auto& data = table.method(table.bind_method(id, 0x2b000006));
    const auto& copy = table.method(table.bind_method(id, 0x2b0001c4));
    const auto character = table.primitive(3);
    const auto address = table.byref(character);
    const std::vector<types::TypeId> chars{character};
    const auto image = declaration.definition.image;
    require(length.definition == types::Definition{image, 0x06001cda} &&
            length.owner == declaration.parameters[0] && length.parameters.empty() &&
            length.result == table.primitive(8) &&
            data.definition == types::Definition{image, 0x06007baf} &&
            data.arguments == chars && data.parameters == declaration.parameters && data.result == address &&
            copy.definition == types::Definition{image, 0x0600036b} &&
            copy.arguments == chars && copy.result == table.primitive(1) &&
            copy.parameters == std::vector<types::TypeId>{address, address, table.primitive(0x19)});
    return id;
}

// Replace only the non-escaping TypeHandle->MethodTable chain with its
// authenticated input identity. Keep the allocation at the real FCall, and
// charge the original seven instruction positions, even on a failed call.
std::optional<ir::CheckedMethod> project_string_allocator(InstantiationTable& table, MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    if (!matches_string_allocator(scope, source)) {
        return std::nullopt;
    }
    const auto& image = scope.image(source.image);
    const auto body = image.body(source.token);
    constexpr std::uint8_t original[] = {
        0x28,0xbe,1,0,0x2b, 0x0a, 0x12,0, 0x28,0x6e,0x81,0,6, 2, 0x28,0x65,9,0,6, 0x2a
    };
    constexpr std::uint8_t local[] = {7,1,0x11,0x9c,0x4c};
    const auto& rows = image.tables();
    require(!body.has_eh && body.local_signature && body.max_stack >= 2 &&
            matches(rows.blob(rows.column(body.local_signature, 0)), local) &&
            matches(body.il, original));
    const auto string = table.core_type("String");
    const auto& producer = table.method(table.bind_method(caller, 0x2b0001be));
    const auto& conversion = table.method(table.bind_method(caller, 0x0600816e));
    const auto locals = table.locals(caller);
    require(method.owner == string && method.result == string && method.parameters.size() == 1 &&
            method.parameters[0] == table.primitive(0x18) && locals.size() == 1 &&
            producer.definition == types::Definition{source.image, 0x06008170} &&
            producer.arguments == std::vector<types::TypeId>{string} && producer.parameters.empty() &&
            producer.result == locals[0] && conversion.owner == producer.result &&
            conversion.parameters.empty() && table.type(conversion.result).element == 0x0f);
    ir::ManagedBinding allocation;
    allocation.symbol = table.bind_method(caller, 0x06000965);
    const auto& target = table.method(allocation.symbol);
    require(target.owner == string && target.result == string &&
            target.parameters == std::vector<types::TypeId>{conversion.result, method.parameters[0]} &&
            classify_service_at(scope, source, target.definition) == Service::FastAllocateString, 14);
    allocation.service = static_cast<Index>(Service::FastAllocateString);
    allocation.value = {Kind::Ref, string};
    allocation.parameters = {{Kind::NativeInt, method.parameters[0]}};
    il::ManagedInput input;
    input.arguments = allocation.parameters;
    input.result = allocation.value;
    input.bind = [](void* context, ManagedOp op, Index token, Index offset) {
        require(op == ManagedOp::Call && token == 0x06000965 && offset == 5, 14);
        return *static_cast<ir::ManagedBinding*>(context);
    };
    constexpr std::uint8_t projected[] = {0,0,0,0, 2, 0x28,0x65,9,0,6, 0x2a};
    constexpr Index offsets[] = {0,5,6,8,13,14,19};
    auto checked = il::verify({{projected, sizeof(projected)}, 1, 0, 2, false, true,
                               &allocation, nullptr, &input});
    require(checked.instructions.size() == std::size(offsets) && checked.blocks.size() == 1);
    for (Index i = 0; i < std::size(offsets); ++i) {
        checked.instructions[i].il_offset = offsets[i];
    }
    bool allocated = false;
    for (auto& site : checked.sites) {
        if (site.op == ManagedOp::Call) {
            require(!allocated && site.il_offset == 5 && site.count == 1 && site.binding == allocation);
            allocated = true;
        }
        require(site.il_offset == 4 || site.il_offset == 5 || site.il_offset == 10);
        site.il_offset = site.il_offset == 10 ? 19 : offsets[site.il_offset];
    }
    require(allocated);
    return checked;
}

}  // namespace novaclr::bcl::net10
