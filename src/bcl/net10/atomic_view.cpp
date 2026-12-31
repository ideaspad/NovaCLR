#include "atomic_view.h"

#include "intrinsic_call.h"
#include "type_query_internal.h"

#include <algorithm>

namespace novaclr::bcl::net10 {
namespace {

using Id = std::uint32_t;
using ir::Kind;
using ir::ManagedOp;
using ir::ManagedSite;
using ir::ValueType;

constexpr Id view = static_cast<Id>(Service::AtomicReferenceView);

bool signature(const types::InstantiationTable& table, const ir::ManagedBinding& binding) {
    if (!intrinsic_call::static_call(binding) || binding.parameters.size() != 1 ||
        binding.value.kind != Kind::ByRef || binding.parameters[0].kind != Kind::ByRef) {
        return false;
    }
    const auto& target = table.method(binding.symbol);
    if (target.arguments.size() != 2 || target.definition.image != table.scope().core_library()) {
        return false;
    }
    const auto from = target.arguments[0];
    const auto to = target.arguments[1];
    return binding.parameters[0] == ValueType{Kind::ByRef, from} &&
           binding.value == ValueType{Kind::ByRef, to} &&
           (table.type(from).element == 0x1c || table.type(to).element == 0x1c) &&
           query_detail::has_projection(table.scope(), target.definition, Service::ReinterpretByRef);
}

bool rooted(const ManagedSite& site, Id slot, ValueType type) {
    return std::find(site.roots.begin(), site.roots.end(), ir::Root{slot, type}) != site.roots.end();
}

// Re-read the authenticated IL, including both MethodSpecs. Site shapes
// alone cannot prove that a checked address belongs to this instantiation.
bool original_chain(const types::InstantiationTable& table, types::MethodId caller,
                    const ir::CheckedMethod& checked, Id begin, Id end) {
    const auto& method = table.method(caller);
    const auto image = method.definition.image;
    const auto& cli = table.scope().image(image);
    const auto body = cli.body(method.definition.token);
    if (body.has_eh) return false;
    const auto code = il::decode(body.il);
    auto it = std::lower_bound(code.begin(), code.end(), checked.instructions[begin].il_offset,
        [](const il::Decoded& ins, Id offset) { return ins.il_offset < offset; });
    for (auto i = begin; i < end; ++i, ++it) {
        using il::Code;
        const auto* site = query_detail::site_at(checked, i);
        if (!site || it == code.end() || it->il_offset != site->il_offset || !it->prefixes.empty()) return false;
        switch (site->op) {
        case ManagedOp::Call:
            if (site->binding.service == view) {
                const auto target = table.method(site->binding.symbol).definition;
                if (!intrinsic_call::method_spec(table, caller, *it, site->binding.symbol) ||
                    !intrinsic_call::throwing_placeholder(table.scope(), target)) return false;
            } else if (it->code != Code::Call || it->operand >> 24 != 6 ||
                       table.scope().method(image, it->operand) != table.method(site->binding.symbol).definition) {
                return false;
            }
            break;
        case ManagedOp::Copy:
            if (it->code == Code::Ldarg) {
                if (it->operand != site->source) return false;
            } else if (it->code != Code::Stloc || site->destination < checked.argument_count ||
                       it->operand != site->destination - checked.argument_count) {
                return false;
            }
            break;
        case ManagedOp::Address:
            if (it->code != Code::Ldloca || site->source < checked.argument_count ||
                it->operand != site->source - checked.argument_count) return false;
            break;
        case ManagedOp::Box:
        case ManagedOp::LoadIndirect: {
            if (it->code != (site->op == ManagedOp::Box ? Code::Box : Code::Ldobj) ||
                it->operand >> 24 != 0x1b) return false;
            const auto& rows = cli.tables();
            const auto sig = metadata::parse_signature(rows.blob(rows.column(it->operand, 0)),
                                                       metadata::SignatureKind::TypeSpec);
            if (!intrinsic_call::argument(table, method, sig.return_type, site->binding.symbol)) return false;
            break;
        }
        default:
            return false;
        }
    }
    return true;
}

// The writable object& must be consumed exactly once by a certified
// non-retaining operation. All new values have static type T. The only
// narrowing use loads the old value from that same operation.
bool prove(const types::InstantiationTable& table, types::MethodId caller,
           const ir::CheckedMethod& checked, Id first) {
    const auto& method = table.method(caller);
    const auto* wide = query_detail::site_at(checked, first);
    if (!wide || first == 0 || !signature(table, wide->binding)) return false;
    const auto object = wide->binding.value.type;
    const auto type = wide->binding.parameters[0].type;
    const ValueType object_ref{Kind::Ref, object};
    const ValueType object_address{Kind::ByRef, object};
    const ValueType reference{Kind::Ref, type};
    const ValueType address{Kind::ByRef, type};
    const auto slot = wide->source;
    if (table.type(object).element != 0x1c || method.result != type || !(method.flags & 0x10) ||
        checked.argument_count != method.parameters.size() || checked.locals.size() != checked.local_count ||
        slot < checked.argument_count || slot - checked.argument_count < checked.local_count ||
        slot >= checked.slot_count || slot > UINT32_MAX - 2 || !rooted(*wide, slot, address)) {
        return false;
    }

    auto cursor = first - 1;
    const auto peek = [&]() {
        return cursor >= checked.instructions.size() ? nullptr : query_detail::site_at(checked, cursor);
    };
    const auto take = [&](ManagedOp op, Id source, Id count, Id destination, ValueType result, Id service = 0) {
        const auto* site = peek();
        ++cursor;
        return site && site->op == op && !site->binding.host_callback &&
               site->source == source && site->count == count &&
               site->destination == destination && site->result == result && site->binding.service == service;
    };
    const auto* origin = peek();
    if (!origin || origin->source >= checked.argument_count || !rooted(*origin, origin->source, address) ||
        !take(ManagedOp::Copy, origin->source, 1, slot, address) ||
        !take(ManagedOp::Call, slot, 1, slot, object_address, view)) {
        return false;
    }

    const auto& location = table.type(method.parameters[origin->source]);
    if (location.element != 0x10 || location.arguments.size() != 1 || location.arguments[0] != type) {
        return false;
    }

    // Box of a closed reference is the identity. Nothing may replace the
    // address between its creation and the call or retain another copy.
    Id arity = 1;
    while (arity < 3) {
        const auto* value = peek();
        if (!value || value->op != ManagedOp::Copy) break;
        const auto position = slot + arity;
        if (position >= checked.slot_count || value->source >= checked.argument_count ||
            method.parameters[value->source] != type || !rooted(*value, value->source, reference) ||
            !rooted(*value, slot, object_address) ||
            !take(ManagedOp::Copy, value->source, 1, position, reference) ||
            !peek() || peek()->binding.symbol != type || !(peek()->binding.value == reference) ||
            !rooted(*peek(), position, reference) || !rooted(*peek(), slot, object_address) ||
            (arity == 2 && (!rooted(*value, slot + 1, reference) || !rooted(*peek(), slot + 1, reference))) ||
            !take(ManagedOp::Box, position, 1, position, reference)) {
            return false;
        }
        ++arity;
    }
    const auto* call = peek();
    if (arity < 2 || !call || !take(ManagedOp::Call, slot, arity, slot, object_ref)) return false;
    const auto& target = call->binding;
    if (!intrinsic_call::static_call(target) || !(target.value == object_ref) ||
        target.parameters.size() != arity || !(target.parameters.front() == object_address) ||
        !rooted(*call, slot, object_address) ||
        !atomic_object_wrapper(table.scope(), table.method(target.symbol).definition, arity == 3)) {
        return false;
    }
    for (Id i = 1; i < arity; ++i) {
        if (!(target.parameters[i] == object_ref) || !rooted(*call, slot + i, reference)) return false;
    }
    const auto* store = peek();
    if (!store || store->destination < checked.argument_count ||
        store->destination - checked.argument_count >= checked.local_count || !rooted(*store, slot, object_ref) ||
        !(checked.locals[store->destination - checked.argument_count] == object_ref) ||
        !take(ManagedOp::Copy, slot, 1, store->destination, object_ref) ||
        !peek() || !rooted(*peek(), store->destination, object_ref) ||
        !take(ManagedOp::Address, store->destination, 1, slot, object_address)) {
        return false;
    }
    const auto* narrow = peek();
    return narrow && signature(table, narrow->binding) && narrow->binding.parameters[0] == object_address &&
           narrow->binding.value == address && rooted(*narrow, slot, object_address) &&
           take(ManagedOp::Call, slot, 1, slot, address, view) &&
           peek() && rooted(*peek(), slot, address) && peek()->binding.symbol == type &&
           peek()->binding.value == reference && take(ManagedOp::LoadIndirect, slot, 1, slot, reference) &&
           query_detail::single_block(checked, first - 1, cursor - (first - 1)) &&
           original_chain(table, caller, checked, first - 1, cursor);
}

constexpr Id integer_view = static_cast<Id>(Service::AtomicIntegerView);

// Only the signedness changes. Validate the consumer independently of the
// wrapper's name. Every intervening input must be an ordinary scalar, so
// the borrowed address cannot escape or be used twice.
bool prove_integer(const types::InstantiationTable& table, types::MethodId caller,
                   const ir::CheckedMethod& checked, Id first) {
    using il::Code;
    using ir::Op;
    const auto& method = table.method(caller);
    const auto* cast = query_detail::site_at(checked, first);
    if (!cast || !first || !atomic_integer_view(table, cast->binding) ||
        method.definition.image != table.scope().core_library() || !(method.flags & 0x10) ||
        !checked.regions.empty() || checked.argument_count != method.parameters.size() ||
        cast->op != ManagedOp::Call || cast->count != 1 || cast->source != cast->destination ||
        !(cast->result == cast->binding.value)) return false;
    const auto source = cast->binding.parameters.front();
    const auto target = cast->result;
    const auto slot = cast->source;
    const bool wide = table.type(target.type).element == 0x0a;
    const auto kind = wide ? Kind::I64 : Kind::I32;
    if (slot > UINT32_MAX - 2 || slot < checked.argument_count ||
        slot - checked.argument_count < checked.local_count || !rooted(*cast, slot, source)) return false;
    const auto* owner = query_detail::site_at(checked, first - 1);
    if (!owner || owner->op != ManagedOp::Copy || owner->count != 1 || owner->destination != slot ||
        owner->source >= checked.argument_count || !(owner->result == source) ||
        !rooted(*owner, owner->source, source)) return false;
    const auto& location = table.type(method.parameters[owner->source]);
    if (location.element != 0x10 || location.arguments.size() != 1 || location.arguments[0] != source.type) {
        return false;
    }

    const auto image = method.definition.image;
    const auto body = table.scope().image(image).body(method.definition.token);
    if (body.has_eh) return false;
    const auto code = il::decode(body.il);
    auto it = std::lower_bound(code.begin(), code.end(), owner->il_offset,
        [](const il::Decoded& ins, Id offset) { return ins.il_offset < offset; });
    if (it == code.end() || it->il_offset != owner->il_offset || it->code != Code::Ldarg ||
        !it->prefixes.empty() || it->operand != owner->source || ++it == code.end() ||
        it->il_offset != cast->il_offset || !intrinsic_call::method_spec(table, caller, *it, cast->binding.symbol) ||
        !intrinsic_call::throwing_placeholder(table.scope(), table.method(cast->binding.symbol).definition)) {
        return false;
    }

    Id count = 1;
    for (Id i = first + 1; i < checked.instructions.size(); ++i) {
        const auto& ins = checked.instructions[i];
        if (++it == code.end() || !it->prefixes.empty() || it->il_offset != ins.il_offset) return false;
        if (it->code == Code::Call) {
            const auto* call = query_detail::site_at(checked, i);
            if (!call || call->op != ManagedOp::Call || !intrinsic_call::static_call(call->binding) ||
                call->source != slot || call->destination != slot || call->count != count ||
                call->binding.parameters.size() != count || !(call->binding.parameters.front() == target) ||
                !(call->result == call->binding.value) || !(call->result == ValueType{kind, target.type}) ||
                !rooted(*call, slot, target) || !query_detail::single_block(checked, first - 1, i - first + 2)) {
                return false;
            }
            for (Id arg = 1; arg < count; ++arg) {
                if (!(call->binding.parameters[arg] == call->result)) return false;
            }
            const auto def = table.method(call->binding.symbol).definition;
            if (it->operand >> 24 != 6 || table.scope().method(image, it->operand) != def) return false;
            const auto op = classify_service_at(table.scope(), method.definition, def);
            if (static_cast<Id>(op) != call->binding.service) return false;
            if (op == Service::Managed) {
                return count == 2 && atomic_integer_wrapper(table.scope(), def);
            }
            return supports_service(op) && ((op == Service::AtomicExchange && count == 2) ||
                   (op == Service::AtomicCompareExchange && count == 3));
        }
        if (count >= 3 || slot + count >= checked.slot_count) return false;
        const auto position = slot + count++;
        if (it->code == Code::Ldarg) {
            if (it->operand >= method.parameters.size() || method.parameters[it->operand] != source.type) return false;
            if (wide) {
                const auto* copy = query_detail::site_at(checked, i);
                if (!copy || copy->op != ManagedOp::Copy || copy->source != it->operand || copy->count != 1 ||
                    copy->destination != position || !(copy->result == ValueType{kind, source.type}) ||
                    !rooted(*copy, slot, target)) return false;
            } else if (ins.op != Op::Move || ins.x != position || ins.y != it->operand) {
                return false;
            }
        } else if (it->code == Code::LdcI4 && ins.op == Op::ConstI32 && ins.x == position && ins.y == it->operand) {
            if (!wide) continue;
            if (++i == checked.instructions.size() || ++it == code.end()) return false;
            const auto& convert = checked.instructions[i];
            if (it->il_offset != convert.il_offset || it->code != Code::ConvI8 || !it->prefixes.empty() ||
                convert.op != Op::ConvI || convert.x != position || convert.y != position) return false;
        } else {
            return false;
        }
    }
    return false;
}

}  // namespace

bool atomic_reference_view(types::InstantiationTable& table, const ir::ManagedBinding& binding) {
    if (!signature(table, binding)) return false;
    const auto reference = [&](Id id) {
        const auto& value = table.type(id);
        return !value.open_definition && (value.element == 0x0e || value.element == 0x1c ||
               value.element == 0x1d || (!value.element && !table.is_value_type(id)));
    };
    return reference(binding.parameters[0].type) && reference(binding.value.type);
}

bool atomic_integer_view(const types::InstantiationTable& table, const ir::ManagedBinding& binding) {
    if (!intrinsic_call::static_call(binding) || binding.parameters.size() != 1 ||
        binding.value.kind != Kind::ByRef || binding.parameters[0].kind != Kind::ByRef) {
        return false;
    }
    const auto& target = table.method(binding.symbol);
    if (target.arguments.size() != 2 || target.definition.image != table.scope().core_library()) return false;
    const auto from = target.arguments[0];
    const auto to = target.arguments[1];
    const auto a = table.type(from).element;
    const auto b = table.type(to).element;
    return binding.parameters[0] == ValueType{Kind::ByRef, from} &&
           binding.value == ValueType{Kind::ByRef, to} &&
           ((a == 0x09 && b == 0x08) || (a == 0x0b && b == 0x0a)) &&
           query_detail::has_projection(table.scope(), target.definition, Service::ReinterpretByRef);
}

void validate_atomic_views(const types::InstantiationTable& table, types::MethodId caller,
                           const ir::CheckedMethod& checked) {
    const ManagedSite* first = nullptr;
    Id count = 0;
    for (const auto& site : checked.sites) {
        if (site.binding.service != view && site.binding.service != integer_view) continue;
        if (!first) first = &site;
        ++count;
    }
    if (!first) return;
    const auto def = table.method(caller).definition;
    const bool integer = first->binding.service == integer_view;
    if (supports_service(integer ? Service::AtomicIntegerView : Service::AtomicReferenceView) &&
        supports_service(Service::ReinterpretByRef) && count == (integer ? 1u : 2u) &&
        def.image == table.scope().core_library() && checked.regions.empty()) {
        Id index = UINT32_MAX;
        Id uses = 0;
        for (Id i = 0; i < checked.instructions.size(); ++i) {
            const auto& ins = checked.instructions[i];
            if (ins.op != ir::Op::Managed || ins.y >= checked.sites.size()) continue;
            const auto* site = &checked.sites[ins.y];
            if (site->binding.service != view && site->binding.service != integer_view) continue;
            if (site == first) index = i;
            ++uses;
        }
        if (uses == count && index != UINT32_MAX &&
            (integer ? prove_integer(table, caller, checked, index) : prove(table, caller, checked, index))) {
            return;
        }
    }
    throw Failure{Error::Unsupported, "Unproven atomic address view",
                  unknown_offset, first->il_offset, def.token};
}

}  // namespace novaclr::bcl::net10
