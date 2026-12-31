#include "metadata_view.h"

#include "il/decode.h"
#include "intrinsic_call.h"
#include "service_catalog.h"
#include "types/type_identity.h"

namespace novaclr::bcl::net10 {
namespace {

using Id = std::uint32_t;
using il::Code;
using ir::Kind;
using ir::ManagedBinding;
using ir::ManagedOp;
using ir::ValueType;
using Member = MetadataMember;

void require(bool valid, Id offset = unknown_offset) {
    if (!valid) {
        throw Failure{Error::Unsupported, "Unproven method table use", unknown_offset, offset};
    }
}

bool is_pointer(const types::InstantiationTable& table, Id type) {
    if (!type) return false;
    const auto& t = table.type(type);
    if (t.element != 0x0f || t.arguments.size() != 1) return false;
    const auto& item = table.type(t.arguments.front());
    const auto& scope = table.scope();
    return scope.core_library() && item.arguments.empty() &&
           item.definition == scope.find_type(*scope.core_library(), "System.Runtime.CompilerServices",
                                              "MethodTable");
}

bool direct_call(const il::Decoded& ins, const types::BindingScope& scope, Id image, Member member) {
    return ins.code == Code::Call && ins.prefixes.empty() && (ins.operand >> 24) == 6 &&
           metadata_member(scope, {image, ins.operand}) == member;
}

// Recognize the closed instance query by its contract and all of its
// original operations. The managed lifetime extension remains a call.
bool primitive_query(const types::InstantiationTable& table, Id caller) {
    const auto& method = table.method(caller);
    const auto& scope = table.scope();
    const auto def = method.definition;
    return def.image == scope.core_library() && scope.is_framework(def.image) &&
           !(method.flags & 0x10) && !method.vararg && method.parameters.empty() &&
           method.arguments.empty() &&
           table.type(method.owner).definition == scope.find_type(def.image, "System", "Enum") &&
           table.type(method.result).definition == scope.find_type(def.image, "System.Reflection",
                                                                   "CorElementType");
}

bool primitive_chain(const types::BindingScope& scope, Id image, const std::vector<il::Decoded>& code) {
    if (code.size() != 6 || code[0].code != Code::Ldarg || code[0].operand ||
        !direct_call(code[1], scope, image, Member::View) ||
        !direct_call(code[2], scope, image, Member::Primitive) ||
        code[3].code != Code::Ldarg || code[3].operand || code[4].code != Code::Call ||
        (code[4].operand >> 24) != 6 || code[5].code != Code::Ret) return false;
    for (const auto& ins : code) if (!ins.prefixes.empty()) return false;
    const auto& module = scope.image(image);
    const auto keep = module.method(code[4].operand);
    if (keep.owner != scope.find_type(image, "System", "GC").token ||
        !(keep.flags & 0x10) || !keep.rva || keep.signature.size != 4 ||
        keep.signature.data[0] || keep.signature.data[1] != 1 ||
        keep.signature.data[2] != 1 || keep.signature.data[3] != 0x1c) return false;
    const auto body = module.body(keep.token);
    return !body.has_eh && !body.local_signature && body.il.size == 1 &&
           body.il.data[0] == static_cast<std::uint8_t>(Code::Ret);
}

// A consumer cannot be entered in the middle of a sequence with substitute
// stack values. Local initialization and types are checked by the IL verifier.
std::set<Id> targets(const std::vector<il::Decoded>& code) {
    std::set<Id> result;
    for (const auto& ins : code) {
        if ((ins.code >= Code::Br && ins.code <= Code::BltUn) || ins.code == Code::Leave) {
            result.insert(ins.operand);
        }
        if (ins.code == Code::Switch) result.insert(ins.targets.begin(), ins.targets.end());
    }
    return result;
}

constexpr Id equivalence_mask = 0x02000000;

bool reads_mask(const std::vector<il::Decoded>& code, std::size_t i) {
    return i + 2 < code.size() && code[i + 1].code == Code::LdcI4 &&
           code[i + 1].operand == equivalence_mask && code[i + 2].code == Code::And &&
           code[i + 1].prefixes.empty() && code[i + 2].prefixes.empty();
}

void sequence(const std::vector<il::Decoded>& code, const std::set<Id>& jumps,
              std::size_t start, std::size_t end) {
    require(end < code.size(), code[start].il_offset);
    for (auto j = start; j <= end; ++j) {
        require(code[j].prefixes.empty() && (j == start || !jumps.count(code[j].il_offset)),
                code[j].il_offset);
    }
}

}  // namespace

std::vector<detail::MetadataCall> detail::inspect_metadata_calls(
        const types::BindingScope& scope, Id image, const std::set<Id>& locals,
        const std::vector<il::Decoded>& code) {
    const auto jumps = targets(code);
    std::vector<MetadataCall> calls;
    // No named caller list. An authenticated local can only be written
    // directly from GetMethodTable and read by a managed metadata query.
    const auto view_load = [&](const il::Decoded& ins) {
        return ins.code == Code::Ldloc && locals.count(ins.operand);
    };
    std::set<Id> written, defined;
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto& ins = code[i];
        // A branch target can have a predecessor with a different history.
        // The CLI's zero-initialized local is not a metadata producer.
        if (jumps.count(ins.il_offset)) defined.clear();
        if (direct_call(ins, scope, image, Member::View)) {
            sequence(code, jumps, i, i + 1);
            const auto& store = code[i + 1];
            require(store.code == Code::Stloc && locals.count(store.operand), ins.il_offset);
            written.insert(store.operand);
            defined.insert(store.operand);
            calls.push_back({i, Member::View});
            ++i;
        } else if (view_load(ins)) {
            require(defined.count(ins.operand) != 0, ins.il_offset);
            sequence(code, jumps, i, i + 1);
            if (direct_call(code[i + 1], scope, image, Member::HasEquivalence)) {
                calls.push_back({++i, Member::HasEquivalence});
            } else {
                sequence(code, jumps, i, i + 2);
                require(view_load(code[i + 1]) && defined.count(code[i + 1].operand) &&
                        direct_call(code[i + 2], scope, image, Member::Compare), ins.il_offset);
                i += 2;
                calls.push_back({i, Member::Compare});
            }
        } else if (ins.code == Code::Stloc || ins.code == Code::Ldloca) {
            require(!locals.count(ins.operand), ins.il_offset);
        }
    }
    require(written == locals);
    return calls;
}

MetadataView MetadataView::prove(types::InstantiationTable& table, types::MethodId caller,
                                 const std::vector<types::TypeId>& locals, bool entry, Index& remaining) {
    MetadataView proof;
    const auto source = table.method(caller).definition;
    const auto& scope = table.scope();
    if (source.image != scope.core_library() || !scope.is_framework(source.image)) return proof;
    const auto role = metadata_member(scope, source);
    const bool flags = role == Member::HasEquivalence;
    const bool compare = role == Member::Compare;
    const bool primitive = primitive_query(table, caller);
    for (Index i = 0; i < locals.size(); ++i) {
        if (is_pointer(table, locals[i])) proof.locals_.insert(i);
    }
    if (proof.locals_.empty() && !flags && !compare && !primitive) return proof;

    const auto body = scope.image(source.image).body(source.token);
    intrinsic_call::reserve_scans(source, unknown_offset, body.il.size, remaining);
    const auto code = il::decode(body.il);
    if (primitive && (entry || body.local_signature || !primitive_chain(scope, source.image, code))) {
        return {};
    }
    if (!flags && !compare && !primitive) {
        bool consumes = false;
        for (const auto& ins : code) {
            if (direct_call(ins, scope, source.image, Member::HasEquivalence) ||
                direct_call(ins, scope, source.image, Member::Compare)) {
                consumes = true;
                break;
            }
        }
        if (!consumes) return {};
    }
    require(!body.has_eh && !(entry && (flags || compare)));
    if (!primitive) types::require_ordinary_equivalence_scope(scope);
    proof.owner_ = {Kind::Ref, table.primitive(0x1c)};
    const ValueType boolean{Kind::I32, table.primitive(0x02)};
    const auto jumps = flags || compare ? targets(code) : std::set<Id>{};
    const auto call = [&](std::size_t i, Index count, Service operation, ValueType result, bool instance = false) {
        const auto& ins = code[i];
        ManagedBinding binding;
        binding.symbol = table.bind_method(caller, ins.operand);
        binding.value = result;
        binding.service = static_cast<Index>(operation);
        binding.parameters.assign(count, proof.owner_);
        if (instance) binding.owner = proof.owner_;
        require(proof.uses_.emplace(ins.il_offset, Use{ManagedOp::Call, ins.operand, binding}).second,
                ins.il_offset);
    };
    if (primitive) {
        const auto result = table.method(caller).result;
        call(1, 1, Service::MetadataView, proof.owner_);
        call(2, 1, Service::PrimitiveElement, {Kind::I32, result});
        require(table.method(proof.uses_.at(code[2].il_offset).binding.symbol).result == result);
        return proof;
    }
    if (flags) {
        // Execute the managed bit test. Project the one observed flag only
        // after bounding every access to the private receiver and field.
        require(locals.empty() && !code.empty());
        proof.parameters_ = 1;
        for (std::size_t i = 0; i < code.size(); ++i) {
            const auto& ins = code[i];
            require(ins.code != Code::Ldarga && ins.code != Code::Starg, ins.il_offset);
            if (ins.code != Code::Ldarg) continue;
            sequence(code, jumps, i, i + 3);
            const auto& field = code[i + 1];
            require(ins.operand == 0 && field.code == Code::Ldfld && reads_mask(code, i + 1) &&
                    metadata_member(scope, {source.image, field.operand}) == Member::Flags, ins.il_offset);
            ManagedBinding member;
            member.owner = proof.owner_;
            member.value = {Kind::I32, table.primitive(0x09)};
            member.symbol = table.bind_field(caller, field.operand);
            member.service = static_cast<Index>(Service::MetadataFlags);
            proof.uses_.emplace(field.il_offset, Use{ManagedOp::LoadField, field.operand, member});
        }
        require(!proof.uses_.empty());
        return proof;
    }
    if (compare) {
        require(locals.empty());
        proof.parameters_ = 2;
        for (std::size_t i = 0; i < code.size(); ++i) {
            const auto& ins = code[i];
            require(ins.code != Code::Ldarga && ins.code != Code::Starg, ins.il_offset);
            if (ins.code != Code::Ldarg) continue;
            sequence(code, jumps, i, i + 2);
            require(ins.operand == 0 && code[i + 1].code == Code::Ldarg &&
                    code[i + 1].operand == 1 && direct_call(code[i + 2], scope, source.image, Member::Import),
                    ins.il_offset);
            call(i + 2, 2, Service::TypeEquivalent, {Kind::I32, table.primitive(8)});
            i += 2;
        }
        require(!proof.uses_.empty());
        return proof;
    }

    for (const auto& use : detail::inspect_metadata_calls(scope, source.image, proof.locals_, code)) {
        switch (use.role) {
        case Member::View: call(use.instruction, 1, Service::MetadataView, proof.owner_); break;
        case Member::HasEquivalence: call(use.instruction, 0, Service::Managed, boolean, true); break;
        case Member::Compare: call(use.instruction, 2, Service::Managed, boolean); break;
        default: require(false, code[use.instruction].il_offset);
        }
    }
    return proof;
}

std::optional<ValueType> MetadataView::local(Index index) const {
    if (locals_.count(index)) return owner_;
    return std::nullopt;
}

std::optional<ValueType> MetadataView::parameter(Index index) const {
    if (index < parameters_) return owner_;
    return std::nullopt;
}

std::optional<ManagedBinding> MetadataView::binding(ManagedOp op, Index token, Index offset) const {
    const auto it = uses_.find(offset);
    if (it == uses_.end()) return std::nullopt;
    require(it->second.operation == op && it->second.token == token, offset);
    return it->second.binding;
}

void MetadataView::lower(ir::CheckedMethod& method) const {
    if (uses_.empty()) return;
    for (auto& site : method.sites) {
        const auto found = uses_.find(site.il_offset);
        if (found == uses_.end()) continue;
        const auto& use = found->second;
        require(site.op == use.operation && site.result == use.binding.value &&
                site.binding == use.binding, site.il_offset);
        if (site.op == ManagedOp::LoadField) {
            require(site.count == 1 && site.binding.owner == owner_, site.il_offset);
            site.op = ManagedOp::Call;
            site.binding.owner = {};
            site.binding.receiver_type = 0;
            site.binding.parameters = {owner_};
        }
        require(site.count == site.binding.parameters.size() + (site.binding.owner.kind != Kind::Void),
                site.il_offset);
    }
}

// Recheck the declaration, physical operation, operands and original location
// before a backend publishes an entry. A handler tag alone grants nothing.
bool metadata_site(const types::InstantiationTable& table, types::MethodId caller,
                   const ir::ManagedSite& site) {
    const auto source = table.method(caller).definition;
    const auto& scope = table.scope();
    const auto operation = static_cast<Service>(site.binding.service);
    const bool view = operation == Service::MetadataView;
    const bool flags = operation == Service::MetadataFlags;
    const bool compare = operation == Service::TypeEquivalent;
    const bool primitive = operation == Service::PrimitiveElement;
    const auto count = compare ? 2u : 1u;
    if ((!view && !flags && !compare && !primitive) || source.image != scope.core_library() ||
        !scope.is_framework(source.image) || site.op != ManagedOp::Call || !site.binding.symbol ||
        site.count != count || site.source != site.destination ||
        site.binding.parameters.size() != count || site.source > UINT32_MAX - count) return false;
    const auto object = site.binding.parameters.front();
    if (object.kind != Kind::Ref || object.readonly_byref || !object.type ||
        table.type(object.type).element != 0x1c) return false;
    for (Id i = 0; i < count; ++i) {
        bool live = false;
        for (const auto& root : site.roots) {
            if (root.slot != site.source + i) continue;
            if (live || root.value.kind != Kind::Ref || root.value.readonly_byref || !root.value.type) {
                return false;
            }
            if (!(root.value == object)) {
                if (!view) return false;
                const auto& type = table.type(root.value.type);
                if (type.open_definition || (type.element != 0x0e && type.element != 0x1d &&
                    (type.element || table.is_value_type(root.value.type)))) return false;
            }
            live = true;
        }
        if (!live) return false;
    }
    const auto result = site.result;
    if (view ? !(result == object) :
        result.kind != Kind::I32 || !result.type || result.readonly_byref ||
        (primitive ? result.type != table.method(caller).result :
                     table.type(result.type).element != (flags ? 0x09 : 0x08))) return false;
    ManagedBinding expected;
    expected.service = site.binding.service;
    expected.symbol = site.binding.symbol;
    expected.value = result;
    expected.parameters.assign(count, object);
    if (!(site.binding == expected)) return false;
    const auto target = flags ? table.field(expected.symbol).definition :
                                table.method(expected.symbol).definition;
    if (target.image != source.image || metadata_member(scope, target) !=
        (view ? Member::View : flags ? Member::Flags : primitive ? Member::Primitive : Member::Import)) return false;
    if (flags && metadata_member(scope, source) != Member::HasEquivalence) return false;
    if (compare && metadata_member(scope, source) != Member::Compare) return false;
    const bool integral = primitive || (view && primitive_query(table, caller));
    if (!integral) types::require_ordinary_equivalence_scope(scope);
    const auto body = scope.image(source.image).body(source.token);
    if (body.has_eh) return false;
    const auto code = il::decode(body.il);
    if (integral) {
        const ValueType receiver{Kind::Ref, table.method(caller).owner};
        if (site.source != 1 || site.input_facts.size() != 1 || site.roots.size() != 2 ||
            site.roots.front().slot || !(site.roots.front().value == receiver) ||
            !(site.roots.back().value == (view ? receiver : object)) ||
            !primitive_query(table, caller) || body.local_signature ||
            !primitive_chain(scope, source.image, code)) return false;
        const auto& ins = code[primitive ? 2 : 1];
        return ins.il_offset == site.il_offset && ins.operand == target.token &&
               (!primitive || table.method(expected.symbol).result == result.type);
    }
    if (view) {
        // Other views can start with the same call and store. Rebuild the
        // complete set of private pointer locals from the original method.
        if (!body.local_signature) return false;
        const auto& rows = scope.image(source.image).tables();
        const auto blob = rows.blob(rows.column(body.local_signature, 0));
        const auto signature = metadata::parse_signature(blob, metadata::SignatureKind::Local);
        const auto owner = scope.find_type(source.image, "System.Runtime.CompilerServices", "MethodTable");
        std::set<Id> locals;
        for (Id i = 0; i < signature.parameters.size(); ++i) {
            const auto& type = signature.parameters[i];
            if (!type.pinned && type.modifiers.empty() && type.element == 0x0f &&
                type.children.size() == 1 && !type.children.front().pinned &&
                type.children.front().modifiers.empty() &&
                type.children.front().element == 0x11 &&
                type.children.front().token == owner.token) {
                locals.insert(i);
            }
        }
        if (locals.empty()) return false;
        bool found = false, consumed = false;
        try {
            for (const auto& use : detail::inspect_metadata_calls(scope, source.image, locals, code)) {
                const auto& ins = code[use.instruction];
                if (use.role != Member::View) consumed = true;
                else if (ins.il_offset == site.il_offset && ins.operand == target.token) found = true;
            }
        } catch (const Failure& failure) {
            if (failure.code == Error::Unsupported) return false;
            throw;
        }
        return found && consumed;
    }
    const auto jumps = targets(code);
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto& ins = code[i];
        if (ins.il_offset != site.il_offset) continue;
        if (!ins.prefixes.empty() || ins.operand != target.token ||
            ins.code != (flags ? Code::Ldfld : Code::Call)) return false;
        if (flags) {
            return i > 0 && code[i - 1].code == Code::Ldarg && !code[i - 1].operand &&
                   code[i - 1].prefixes.empty() && reads_mask(code, i) &&
                   !jumps.count(ins.il_offset) && !jumps.count(code[i + 1].il_offset) &&
                   !jumps.count(code[i + 2].il_offset);
        }
        return i > 1 && code[i - 2].code == Code::Ldarg && !code[i - 2].operand &&
               code[i - 2].prefixes.empty() && code[i - 1].code == Code::Ldarg &&
               code[i - 1].operand == 1 && code[i - 1].prefixes.empty() &&
               !jumps.count(code[i - 1].il_offset) && !jumps.count(ins.il_offset);
    }
    return false;
}

}  // namespace novaclr::bcl::net10
