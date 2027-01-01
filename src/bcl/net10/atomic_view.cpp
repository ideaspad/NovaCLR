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

bool matches_sig_hex(Bytes bytes, std::string_view hex) noexcept {
    constexpr char digits[] = "0123456789abcdef";
    if ((hex.size() & 1u) != 0 || bytes.size != hex.size() / 2) {
        return false;
    }
    for (std::size_t i = 0; i < bytes.size; ++i) {
        if (digits[bytes.data[i] >> 4] != hex[2 * i] ||
            digits[bytes.data[i] & 15] != hex[2 * i + 1]) {
            return false;
        }
    }
    return true;
}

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

struct AtomicScalar {
    std::uint8_t element = 0;
    Id width = 0;
    Kind kind = Kind::Void;
};

bool interlocked_caller(const types::InstantiationTable& table, types::MethodId caller) {
    if (!caller) return false;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) return false;
    const auto& method = table.method(caller);
    if (method.definition.image != *core || !(method.flags & 0x10u)) return false;
    const auto& owner = table.type(method.owner);
    return !owner.open_definition && owner.arguments.empty() &&
           owner.definition == scope.find_type(*core, "System.Threading", "Interlocked");
}

// Authenticate the four signed CoreLib CAS bitwise loops:
//   Interlocked::And(ref int, int) / And(ref long, long)
//   Interlocked::Or(ref int, int)  / Or(ref long, long)
// Their unsigned siblings reinterpret the byref via Unsafe.As and immediately
// forward into one of these exact non-escaping CompareExchange loops.
bool atomic_bitwise_wrapper(const types::BindingScope& scope, types::Definition def) {
    const auto core = scope.core_library();
    if (!core || def.image != *core || !scope.is_framework(*core) || (def.token >> 24) != 6u) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& tables = image.tables();
    const Id rid = def.token & 0x00ffffffu;
    if (!rid || rid > tables.rows(6)) return false;
    const auto info = image.method(def.token);
    const auto interlocked = scope.find_type(*core, "System.Threading", "Interlocked");
    if (!interlocked.token || info.owner != interlocked.token ||
        info.flags != 0x96u || info.impl_flags != 0x100u || !info.rva) {
        return false;
    }
    const bool is_and = info.name == "And";
    const bool is_or = info.name == "Or";
    if (!is_and && !is_or) return false;
    const bool is_i32 = matches_sig_hex(info.signature, "000208100808");
    const bool is_i64 = matches_sig_hex(info.signature, "00020a100a0a");
    if (!is_i32 && !is_i64) return false;
    if (classify_service(scope, def) != Service::Managed) return false;

    const auto body = image.body(def.token);
    if (body.has_eh || body.il.size != 26u) return false;
    const auto code = il::decode(body.il);
    if (code.size() != 20u) return false;
    using il::Code;
    for (const auto& ins : code) {
        if (!ins.prefixes.empty()) return false;
    }
    const Code ldind = is_i32 ? Code::LdindI4 : Code::LdindI8;
    const Code bitop = is_and ? Code::And : Code::Or;
    if (code[0].code != Code::Ldarg || code[0].operand != 0u ||
        code[1].code != ldind ||
        code[2].code != Code::Stloc || code[2].operand != 0u ||
        code[3].code != Code::Ldloc || code[3].operand != 0u ||
        code[4].code != Code::Ldarg || code[4].operand != 1u ||
        code[5].code != bitop ||
        code[6].code != Code::Stloc || code[6].operand != 1u ||
        code[7].code != Code::Ldarg || code[7].operand != 0u ||
        code[8].code != Code::Ldloc || code[8].operand != 1u ||
        code[9].code != Code::Ldloc || code[9].operand != 0u ||
        code[10].code != Code::Call || (code[10].operand >> 24) != 6u ||
        code[11].code != Code::Stloc || code[11].operand != 2u ||
        code[12].code != Code::Ldloc || code[12].operand != 2u ||
        code[13].code != Code::Ldloc || code[13].operand != 0u ||
        code[14].code != Code::BneUn || code[14].operand != code[17].il_offset ||
        code[15].code != Code::Ldloc || code[15].operand != 2u ||
        code[16].code != Code::Ret ||
        code[17].code != Code::Ldloc || code[17].operand != 2u ||
        code[18].code != Code::Stloc || code[18].operand != 0u ||
        code[19].code != Code::Br || code[19].operand != code[3].il_offset) {
        return false;
    }
    const auto cas = scope.method(*core, code[10].operand);
    return cas.image == *core &&
           classify_service_at(scope, def, cas) == Service::AtomicCompareExchange;
}

// Authenticate Interlocked::CompareExchange(ref ulong, ulong, ulong) as the
// exact managed target of Interlocked::Read(ref readonly ulong).
bool atomic_ulong_cas_wrapper(const types::BindingScope& scope, types::Definition def) {
    const auto core = scope.core_library();
    if (!core || def.image != *core || !scope.is_framework(*core) || (def.token >> 24) != 6u) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& tables = image.tables();
    const Id rid = def.token & 0x00ffffffu;
    if (!rid || rid > tables.rows(6)) return false;
    const auto info = image.method(def.token);
    const auto interlocked = scope.find_type(*core, "System.Threading", "Interlocked");
    if (!interlocked.token || info.owner != interlocked.token || info.name != "CompareExchange" ||
        info.flags != 0x96u || info.impl_flags != 0x100u || !info.rva ||
        !matches_sig_hex(info.signature, "00030b100b0b0b")) {
        return false;
    }
    if (classify_service(scope, def) != Service::Managed) return false;
    const auto body = image.body(def.token);
    if (body.has_eh || body.local_signature != 0u || body.il.size != 14u) return false;
    const auto code = il::decode(body.il);
    using il::Code;
    if (code.size() != 6u) return false;
    for (const auto& ins : code) {
        if (!ins.prefixes.empty()) return false;
    }
    if (code[0].code != Code::Ldarg || code[0].operand != 0u ||
        code[1].code != Code::Call || (code[1].operand >> 24) != 0x2bu ||
        code[2].code != Code::Ldarg || code[2].operand != 1u ||
        code[3].code != Code::Ldarg || code[3].operand != 2u ||
        code[4].code != Code::Call || (code[4].operand >> 24) != 6u ||
        code[5].code != Code::Ret) {
        return false;
    }
    const auto cas_i64 = scope.method(*core, code[4].operand);
    return cas_i64.image == *core &&
           classify_service_at(scope, def, cas_i64) == Service::AtomicCompareExchange;
}

// Returns 0x0a for Interlocked::Read(ref readonly long), 0x0b for
// Interlocked::Read(ref readonly ulong), or 0 otherwise.
std::uint8_t atomic_read_element(const types::BindingScope& scope, types::Definition def) {
    const auto core = scope.core_library();
    if (!core || def.image != *core || !scope.is_framework(*core) || (def.token >> 24) != 6u) {
        return 0u;
    }
    const auto& image = scope.image(*core);
    const auto& tables = image.tables();
    const Id rid = def.token & 0x00ffffffu;
    if (!rid || rid > tables.rows(6)) return 0u;
    const auto info = image.method(def.token);
    const auto interlocked = scope.find_type(*core, "System.Threading", "Interlocked");
    if (!interlocked.token || info.owner != interlocked.token || info.name != "Read" ||
        info.flags != 0x96u || !info.rva) {
        return 0u;
    }
    const bool is_i64 = info.impl_flags == 0x0u && matches_sig_hex(info.signature, "00010a100a");
    const bool is_u64 = info.impl_flags == 0x100u && matches_sig_hex(info.signature, "00010b100b");
    if (!is_i64 && !is_u64) return 0u;
    if (classify_service(scope, def) != Service::Managed) return 0u;

    const auto body = image.body(def.token);
    if (body.has_eh || body.local_signature != 0u || body.il.size != 16u) return 0u;
    const auto code = il::decode(body.il);
    using il::Code;
    if (code.size() != 8u) return 0u;
    for (const auto& ins : code) {
        if (!ins.prefixes.empty()) return 0u;
    }
    if (code[0].code != Code::Ldarg || code[0].operand != 0u ||
        code[1].code != Code::Call || (code[1].operand >> 24) != 0x2bu ||
        code[2].code != Code::LdcI4 || code[2].operand != 0u ||
        code[3].code != Code::ConvI8 ||
        code[4].code != Code::LdcI4 || code[4].operand != 0u ||
        code[5].code != Code::ConvI8 ||
        code[6].code != Code::Call || (code[6].operand >> 24) != 6u ||
        code[7].code != Code::Ret) {
        return 0u;
    }
    const auto cas = scope.method(*core, code[6].operand);
    if (cas.image != *core) return 0u;
    if (is_i64) {
        if (classify_service_at(scope, def, cas) != Service::AtomicCompareExchange) return 0u;
        return 0x0au;
    }
    return atomic_ulong_cas_wrapper(scope, cas) ? 0x0bu : 0u;
}

std::uint8_t enum_backing_element(const types::InstantiationTable& table, types::TypeId id) {
    const auto& type = table.type(id);
    if (type.element != 0u || type.open_definition || !type.arguments.empty() || !type.definition.token) {
        return 0u;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core) return 0u;
    const auto enum_def = scope.find_type(*core, "System", "Enum");
    if (type.definition == enum_def) return 0u;
    const auto& tables = scope.image(type.definition.image).tables();
    const auto token = type.definition.token;
    const auto flags = tables.column(token, 0);
    if (!(flags & 0x100u) || (flags & 0x18u) != 0u) return 0u;
    const auto coded = tables.column(token, 3);
    if (!coded || (coded & 3u) >= 2u) return 0u;
    const Id tag = (coded & 3u) ? 0x01000000u : 0x02000000u;
    if (!(scope.type(type.definition.image, tag | (coded >> 2)) == enum_def)) return 0u;

    const Id row = token & 0x00ffffffu;
    const Id start = tables.column(token, 4);
    const Id end = row == tables.rows(2) ? tables.rows(4) + 1u : tables.column(token + 1u, 4);
    if (!start || start > end || end > tables.rows(4) + 1u) return 0u;
    std::uint8_t backing = 0u;
    for (Id field_row = start; field_row < end; ++field_row) {
        const Id field_tok = 0x04000000u | field_row;
        const auto field_flags = tables.column(field_tok, 0);
        if (field_flags & 0x10u) continue;
        if (backing || (field_flags & 0x750u) != 0x600u) return 0u;
        const auto sig = tables.blob(tables.column(field_tok, 2));
        if (sig.size != 2u || sig.data[0] != 0x06u || sig.data[1] < 0x04u || sig.data[1] > 0x0bu) {
            return 0u;
        }
        backing = sig.data[1];
    }
    return backing;
}

AtomicScalar atomic_scalar(const types::InstantiationTable& table, types::TypeId id, Id pointer_bytes) {
    if (!id) return {};
    const auto& type = table.type(id);
    if (type.open_definition || !type.arguments.empty()) return {};
    std::uint8_t element = type.element;
    if (!element) {
        element = enum_backing_element(table, id);
    }
    switch (element) {
    case 0x02: case 0x04: case 0x05: return {element, 1u, Kind::I32};
    case 0x03: case 0x06: case 0x07: return {element, 2u, Kind::I32};
    case 0x08: case 0x09:            return {element, 4u, Kind::I32};
    case 0x0c:                       return {element, 4u, Kind::F32};
    case 0x0a: case 0x0b:            return {element, 8u, Kind::I64};
    case 0x0d:                       return {element, 8u, Kind::F64};
    case 0x18: case 0x19:
        return (pointer_bytes == 4u || pointer_bytes == 8u)
            ? AtomicScalar{element, pointer_bytes, Kind::NativeInt} : AtomicScalar{};
    default:
        return {};
    }
}

Id atomic_target_width(std::uint8_t element) {
    switch (element) {
    case 0x05: return 1u;
    case 0x07: return 2u;
    case 0x08: return 4u;
    case 0x0a: return 8u;
    default:   return 0u;
    }
}

ir::Op ldarg_i32_op(std::uint8_t element) {
    switch (element) {
    case 0x04: return ir::Op::ConvI1;
    case 0x02: case 0x05: return ir::Op::ConvU1;
    case 0x06: return ir::Op::ConvI2;
    case 0x03: case 0x07: return ir::Op::ConvU2;
    default: return ir::Op::Move;
    }
}

bool bit_cast_call(const types::InstantiationTable& table, types::MethodId caller,
                   const il::Decoded& ins, const ManagedSite* call, Id slot,
                   ValueType target_ref, Id position, ValueType expected_in, ValueType expected_out) {
    if (!call || call->op != ManagedOp::Call || call->binding.service ||
        !intrinsic_call::static_call(call->binding) || call->count != 1u ||
        call->source != position || call->destination != position ||
        call->binding.parameters.size() != 1u ||
        !(call->binding.parameters.front() == expected_in) ||
        !(call->binding.value == expected_out) || !(call->result == expected_out) ||
        !rooted(*call, slot, target_ref) ||
        !intrinsic_call::method_spec(table, caller, ins, call->binding.symbol)) {
        return false;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto& callee = table.method(call->binding.symbol);
    if (!core || callee.definition.image != *core || !scope.is_framework(*core) ||
        callee.arguments.size() != 2u || callee.arguments[0] != expected_in.type ||
        callee.arguments[1] != expected_out.type || callee.parameters.size() != 1u ||
        callee.parameters.front() != expected_in.type || callee.result != expected_out.type) {
        return false;
    }
    const auto info = scope.image(*core).method(callee.definition.token);
    constexpr std::uint8_t sig[]{0x10u, 2u, 1u, 0x1eu, 1u, 0x1eu, 0u};
    return info.name == "BitCast" && info.flags == 0x96u && info.impl_flags == 0x100u &&
           info.owner == scope.find_type(*core, "System.Runtime.CompilerServices", "Unsafe").token &&
           info.signature.size == sizeof(sig) &&
           std::equal(sig, sig + sizeof(sig), info.signature.data);
}

// Prove the exact 8-instruction Interlocked::Read(ref readonly long/ulong)
// body: ldarg.0; Unsafe.AsRef<T>; 0L; 0L; Interlocked.CompareExchange; ret.
// The wrapper accepts a read-only reference, AtomicIntegerView preserves
// read-only rights at runtime, and AtomicCompareExchange dispatches to a
// seq_cst non-writing AtomicOp::Read (checking 8-byte alignment, null ->
// NullReference, and ref/fnptr exclusion).
bool prove_read(const types::InstantiationTable& table, types::MethodId caller,
                const ir::CheckedMethod& checked, Id first, Id pointer_bytes) {
    using il::Code;
    using ir::Op;
    const auto& method = table.method(caller);
    const auto& scope = table.scope();
    const std::uint8_t elem = atomic_read_element(scope, method.definition);
    if (!elem || first != 1u || checked.instructions.size() != 8u ||
        checked.blocks.size() != 1u || !checked.proofs.empty() || checked.init_locals ||
        !checked.regions.empty() || checked.argument_count != 1u || checked.local_count != 0u ||
        checked.slot_count != 4u || !checked.returns_value || method.parameters.size() != 1u) {
        return false;
    }
    const auto* cast = query_detail::site_at(checked, first);
    if (!cast || !atomic_integer_view(table, caller, cast->binding, pointer_bytes) ||
        cast->op != ManagedOp::Call || cast->count != 1u || cast->source != cast->destination ||
        !(cast->result == cast->binding.value) || cast->binding.parameters.size() != 1u) {
        return false;
    }
    const auto rw_ref = cast->result;
    const auto slot = cast->source;
    if (rw_ref.kind != Kind::ByRef || rw_ref.readonly_byref || !rw_ref.type ||
        table.type(rw_ref.type).element != elem ||
        slot != 1u || slot + 2u >= checked.slot_count) {
        return false;
    }
    const ValueType ro_ref{Kind::ByRef, rw_ref.type, true};
    if (!(cast->binding.parameters.front() == ro_ref) || !rooted(*cast, slot, ro_ref)) {
        return false;
    }
    const auto& location = table.type(method.parameters[0]);
    if (location.element != 0x10u || location.arguments.size() != 1u ||
        location.arguments[0] != rw_ref.type || method.result != rw_ref.type) {
        return false;
    }
    const auto* owner = query_detail::site_at(checked, 0u);
    if (!owner || owner->op != ManagedOp::Copy || owner->count != 1u ||
        owner->source != 0u || owner->destination != slot || !(owner->result == ro_ref) ||
        !rooted(*owner, 0u, ro_ref)) {
        return false;
    }
    const auto image = method.definition.image;
    const auto body = scope.image(image).body(method.definition.token);
    if (body.has_eh) return false;
    const auto code = il::decode(body.il);
    if (code.size() != 8u || !query_detail::single_block(checked, 0u, 8u)) return false;
    for (Id i = 0; i < 8u; ++i) {
        if (!code[i].prefixes.empty() || code[i].il_offset != checked.instructions[i].il_offset) {
            return false;
        }
    }
    if (code[0].code != Code::Ldarg || code[0].operand != 0u ||
        !intrinsic_call::method_spec(table, caller, code[1], cast->binding.symbol) ||
        !intrinsic_call::throwing_placeholder(scope, table.method(cast->binding.symbol).definition)) {
        return false;
    }
    // IL_0006..0009: ldc.i4.0; conv.i8; ldc.i4.0; conv.i8 into slot+1 and slot+2.
    if (checked.instructions[2].op != Op::ConstI32 || checked.instructions[2].x != slot + 1u ||
        checked.instructions[2].y != 0u ||
        checked.instructions[3].op != Op::ConvI || checked.instructions[3].x != slot + 1u ||
        checked.instructions[3].y != slot + 1u ||
        checked.instructions[4].op != Op::ConstI32 || checked.instructions[4].x != slot + 2u ||
        checked.instructions[4].y != 0u ||
        checked.instructions[5].op != Op::ConvI || checked.instructions[5].x != slot + 2u ||
        checked.instructions[5].y != slot + 2u) {
        return false;
    }
    const auto* call = query_detail::site_at(checked, 6u);
    const ValueType val_type{Kind::I64, rw_ref.type};
    if (!call || call->op != ManagedOp::Call || !intrinsic_call::static_call(call->binding) ||
        call->source != slot || call->destination != slot || call->count != 3u ||
        call->binding.parameters.size() != 3u ||
        !(call->binding.parameters[0] == rw_ref) ||
        !(call->binding.parameters[1] == val_type) ||
        !(call->binding.parameters[2] == val_type) ||
        !(call->result == call->binding.value) || !(call->result == val_type) ||
        !rooted(*call, slot, rw_ref)) {
        return false;
    }
    const auto& ret_ins = checked.instructions[7];
    const auto* ret_site = query_detail::site_at(checked, 7u);
    const bool valid_ret =
        (ret_ins.op == Op::Ret && ret_ins.x == slot) ||
        (ret_site && ret_site->op == ManagedOp::Return && ret_site->binding.service == 0u &&
         ret_site->source == slot && ret_site->count == 1u && ret_site->result.kind == Kind::Void);
    if (!valid_ret) {
        return false;
    }
    const auto def = table.method(call->binding.symbol).definition;
    if (code[6].operand >> 24 != 6u || scope.method(image, code[6].operand) != def) return false;
    return supports_service(Service::AtomicCompareExchange) &&
           call->binding.service == static_cast<Id>(Service::AtomicCompareExchange) &&
           atomic_read_cas_target(scope, method.definition, def);
}

bool return_bit_cast_call(const types::InstantiationTable& table, types::MethodId caller,
                          const il::Decoded& ins, const ManagedSite* call, Id slot,
                          ValueType expected_in, ValueType expected_out) {
    if (!call || call->op != ManagedOp::Call || call->binding.service ||
        !intrinsic_call::static_call(call->binding) || call->count != 1u ||
        call->source != slot || call->destination != slot ||
        call->binding.parameters.size() != 1u ||
        !(call->binding.parameters.front() == expected_in) ||
        !(call->binding.value == expected_out) || !(call->result == expected_out) ||
        !intrinsic_call::method_spec(table, caller, ins, call->binding.symbol)) {
        return false;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto& callee = table.method(call->binding.symbol);
    if (!core || callee.definition.image != *core || !scope.is_framework(*core) ||
        callee.arguments.size() != 2u || callee.arguments[0] != expected_in.type ||
        callee.arguments[1] != expected_out.type || callee.parameters.size() != 1u ||
        callee.parameters.front() != expected_in.type || callee.result != expected_out.type) {
        return false;
    }
    const auto info = scope.image(*core).method(callee.definition.token);
    constexpr std::uint8_t sig[]{0x10u, 2u, 1u, 0x1eu, 1u, 0x1eu, 0u};
    return info.name == "BitCast" && info.flags == 0x96u && info.impl_flags == 0x100u &&
           info.owner == scope.find_type(*core, "System.Runtime.CompilerServices", "Unsafe").token &&
           info.signature.size == sizeof(sig) &&
           std::equal(sig, sig + sizeof(sig), info.signature.data);
}

bool valid_integer_tail(const types::InstantiationTable& table, types::MethodId caller,
                        const ir::CheckedMethod& checked, Id call_index, Id slot,
                        AtomicScalar src, std::uint8_t target_el,
                        ValueType call_result, ValueType expected_return,
                        const std::vector<il::Decoded>& code,
                        std::vector<il::Decoded>::const_iterator it) {
    using il::Code;
    using ir::Op;
    Id j = call_index + 1u;
    if (j >= checked.instructions.size() || ++it == code.end() || !it->prefixes.empty() ||
        it->il_offset != checked.instructions[j].il_offset) {
        return false;
    }
    if (it->code != Code::Ret) {
        const auto& conv = checked.instructions[j];
        bool ok_conv = false;
        if (it->code == Code::ConvI1 && src.element == 0x04u && target_el == 0x05u) {
            ok_conv = conv.op == Op::ConvI1 && conv.x == slot && conv.y == slot;
        } else if (it->code == Code::ConvI2 && src.element == 0x06u && target_el == 0x07u) {
            ok_conv = conv.op == Op::ConvI2 && conv.x == slot && conv.y == slot;
        } else if (it->code == Code::ConvI && src.element == 0x18u && target_el == 0x0au) {
            ok_conv = conv.op == Op::Nop || (conv.op == Op::ConvI && conv.x == slot && conv.y == slot);
        } else if (it->code == Code::ConvU && src.element == 0x19u && target_el == 0x0au) {
            ok_conv = conv.op == Op::Nop || (conv.op == Op::ConvU && conv.x == slot && conv.y == slot);
        } else if (it->code == Code::Call) {
            ok_conv = return_bit_cast_call(table, caller, *it, query_detail::site_at(checked, j),
                                           slot, call_result, expected_return);
        }
        if (!ok_conv) return false;
        ++j;
        if (j >= checked.instructions.size() || ++it == code.end() || !it->prefixes.empty() ||
            it->il_offset != checked.instructions[j].il_offset || it->code != Code::Ret) {
            return false;
        }
    }
    if (j + 1u != checked.instructions.size()) return false;
    const auto& ret_ins = checked.instructions[j];
    const auto* ret_site = query_detail::site_at(checked, j);
    return (ret_ins.op == Op::Ret && ret_ins.x == slot) ||
           (ret_site && ret_site->op == ManagedOp::Return && ret_site->binding.service == 0u &&
            ret_site->source == slot && ret_site->count == 1u && ret_site->result.kind == Kind::Void);
}

bool interlocked_requires_view(const types::InstantiationTable& table, types::MethodId caller,
                               Id pointer_bytes) {
    if (!interlocked_caller(table, caller)) return false;
    const auto& method = table.method(caller);
    const auto& scope = table.scope();
    const auto core = *scope.core_library();
    const auto& image = scope.image(core);
    const auto info = image.method(method.definition.token);
    if (!info.rva) return false;
    if (!method.arguments.empty()) {
        if (method.arguments.size() != 1u) return false;
        const auto t = method.arguments[0];
        const auto& type = table.type(t);
        if (type.open_definition) return false;
        const bool is_ref = type.element == 0x0eu || type.element == 0x1cu ||
            type.element == 0x1du || (!type.element && !table.is_value_type(t));
        const bool is_atomic_val = atomic_scalar(table, t, pointer_bytes).width != 0u;
        if (!is_ref && !is_atomic_val) return false;
    }
    const auto unsafe_type = scope.find_type(core, "System.Runtime.CompilerServices", "Unsafe");
    if (!unsafe_type.token) return false;
    const auto body = image.body(method.definition.token);
    const auto& tables = image.tables();
    for (const auto& ins : il::decode(body.il)) {
        if (ins.code != il::Code::Call || (ins.operand >> 24) != 0x2bu) continue;
        const auto raw = tables.column(ins.operand, 0);
        if (raw & 1u) continue;
        const types::Definition target{core, 0x06000000u | (raw >> 1)};
        const auto ti = image.method(target.token);
        if (ti.owner == unsafe_type.token &&
            ((ti.name == "As" && query_detail::has_projection(scope, target, Service::ReinterpretByRef)) ||
             (ti.name == "AsRef" && matches_inline_projection(scope, target, Service::InlineBorrow)))) {
            return true;
        }
    }
    return false;
}

// Reinterpret a same-width reference-free primitive or enum byref exclusively
// for an immediately following certified atomic call in System.Threading.Interlocked.
// Every intervening input must be an ordinary scalar (optionally narrowed/widened
// or passed through by-value Unsafe.BitCast), so the borrowed address cannot
// escape or be consumed twice.
bool prove_integer(const types::InstantiationTable& table, types::MethodId caller,
                   const ir::CheckedMethod& checked, Id first, Id pointer_bytes) {
    using il::Code;
    using ir::Op;
    const auto& method = table.method(caller);
    const auto* cast = query_detail::site_at(checked, first);
    if (!cast || !first || !atomic_integer_view(table, caller, cast->binding, pointer_bytes) ||
        !checked.regions.empty() || checked.argument_count != method.parameters.size() ||
        cast->op != ManagedOp::Call || cast->count != 1 || cast->source != cast->destination ||
        !(cast->result == cast->binding.value)) return false;
    if (table.method(cast->binding.symbol).arguments.size() == 1u) {
        return prove_read(table, caller, checked, first, pointer_bytes);
    }
    if (method.arguments.empty() &&
        (first != 1u || checked.blocks.size() != 1u || !checked.proofs.empty() ||
         checked.init_locals || checked.local_count != 0u)) {
        return false;
    }
    const auto source = cast->binding.parameters.front();
    const auto target = cast->result;
    const auto slot = cast->source;
    const auto src = atomic_scalar(table, source.type, pointer_bytes);
    const auto target_el = table.type(target.type).element;
    const bool wide = target_el == 0x0a;
    const auto kind = wide ? Kind::I64 : Kind::I32;
    if (!src.width || src.width != atomic_target_width(target_el) ||
        slot > UINT32_MAX - 2 || slot < checked.argument_count ||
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
            const bool valid_target = op == Service::Managed
                ? (count == 2 &&
                   (atomic_integer_wrapper(table.scope(), def) ||
                    atomic_bitwise_wrapper(table.scope(), def)))
                : (supports_service(op) &&
                   ((op == Service::AtomicExchange && count == 2) ||
                    (op == Service::AtomicCompareExchange && count == 3)));
            if (!valid_target) return false;
            if (!query_detail::single_block(checked, first - 1u,
                                            static_cast<Id>(checked.instructions.size()) - (first - 1u))) {
                return false;
            }
            return valid_integer_tail(table, caller, checked, i, slot, src, target_el,
                                      call->result, ValueType{src.kind, source.type}, code, it);
        }
        if (count >= 3 || slot + count >= checked.slot_count) return false;
        const auto position = slot + count++;
        if (it->code == Code::Ldarg) {
            if (it->operand >= method.parameters.size() || method.parameters[it->operand] != source.type) return false;
            if (src.kind == Kind::I64 || src.kind == Kind::NativeInt) {
                const auto* copy = query_detail::site_at(checked, i);
                if (!copy || copy->op != ManagedOp::Copy || copy->source != it->operand || copy->count != 1 ||
                    copy->destination != position || !(copy->result == ValueType{src.kind, source.type}) ||
                    !rooted(*copy, slot, target)) return false;
            } else if (src.kind == Kind::F32 || src.kind == Kind::F64) {
                if (ins.op != Op::Move64 || ins.x != position || ins.y != it->operand) return false;
            } else if (ins.op != ldarg_i32_op(src.element) || ins.x != position || ins.y != it->operand) {
                return false;
            }
            // Optional pure scalar conversion or by-value Unsafe.BitCast on
            // the argument slot (strictly disjoint from the borrowed address).
            const auto next_i = i + 1;
            const auto next_it = std::next(it);
            if (next_i < checked.instructions.size() && next_it != code.end() &&
                next_it->prefixes.empty() && next_it->il_offset == checked.instructions[next_i].il_offset) {
                const auto& next_ins = checked.instructions[next_i];
                if (next_it->code == Code::Call &&
                    bit_cast_call(table, caller, *next_it, query_detail::site_at(checked, next_i),
                                  slot, target, position, ValueType{src.kind, source.type},
                                  ValueType{kind, target.type})) {
                    i = next_i;
                    it = next_it;
                } else if (next_it->code == Code::ConvU1 && src.element == 0x04u && target_el == 0x05u &&
                           next_ins.op == Op::ConvU1 && next_ins.x == position && next_ins.y == position) {
                    i = next_i;
                    it = next_it;
                } else if (next_it->code == Code::ConvU2 && src.element == 0x06u && target_el == 0x07u &&
                           next_ins.op == Op::ConvU2 && next_ins.x == position && next_ins.y == position) {
                    i = next_i;
                    it = next_it;
                } else if (next_it->code == Code::ConvI8 && src.element == 0x18u && target_el == 0x0au &&
                           (next_ins.op == Op::Nop ||
                            (next_ins.op == Op::ConvI && next_ins.x == position && next_ins.y == position))) {
                    i = next_i;
                    it = next_it;
                } else if (next_it->code == Code::ConvU8 && src.element == 0x19u && target_el == 0x0au &&
                           (next_ins.op == Op::Nop ||
                            (next_ins.op == Op::ConvU && next_ins.x == position && next_ins.y == position))) {
                    i = next_i;
                    it = next_it;
                }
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

bool atomic_read_caller(const types::BindingScope& scope, types::Definition caller) {
    return atomic_read_element(scope, caller) != 0u;
}

bool atomic_read_cas_target(const types::BindingScope& scope, types::Definition caller,
                            types::Definition target) {
    const std::uint8_t elem = atomic_read_element(scope, caller);
    if (!elem) return false;
    const auto core = scope.core_library();
    if (!core || target.image != *core) return false;
    if (elem == 0x0au) {
        return classify_service_at(scope, caller, target) == Service::AtomicCompareExchange;
    }
    return atomic_ulong_cas_wrapper(scope, target);
}

bool atomic_reference_view(types::InstantiationTable& table, const ir::ManagedBinding& binding) {
    if (!signature(table, binding)) return false;
    const auto reference = [&](Id id) {
        const auto& value = table.type(id);
        return !value.open_definition && (value.element == 0x0e || value.element == 0x1c ||
               value.element == 0x1d || (!value.element && !table.is_value_type(id)));
    };
    return reference(binding.parameters[0].type) && reference(binding.value.type);
}

bool atomic_integer_view(const types::InstantiationTable& table, types::MethodId caller,
                         const ir::ManagedBinding& binding, Id pointer_bytes) {
    if (!interlocked_caller(table, caller) || !intrinsic_call::static_call(binding) ||
        binding.parameters.size() != 1 || binding.value.kind != Kind::ByRef ||
        binding.parameters[0].kind != Kind::ByRef) {
        return false;
    }
    const auto& target = table.method(binding.symbol);
    const auto& scope = table.scope();
    if (target.definition.image != scope.core_library()) return false;
    if (target.arguments.size() == 1u) {
        const std::uint8_t elem = atomic_read_element(scope, table.method(caller).definition);
        const auto type_id = target.arguments[0];
        if (!elem || !type_id) return false;
        const auto& t = table.type(type_id);
        return !t.open_definition && t.arguments.empty() && t.element == elem &&
               binding.parameters[0] == ValueType{Kind::ByRef, type_id, true} &&
               binding.value == ValueType{Kind::ByRef, type_id, false} &&
               matches_inline_projection(scope, target.definition, Service::InlineBorrow);
    }
    if (target.arguments.size() != 2u) return false;
    const auto from = target.arguments[0];
    const auto to = target.arguments[1];
    const auto& to_type = table.type(to);
    if (to_type.open_definition || !to_type.arguments.empty()) return false;
    const auto target_width = atomic_target_width(to_type.element);
    const auto source = atomic_scalar(table, from, pointer_bytes);
    return binding.parameters[0] == ValueType{Kind::ByRef, from} &&
           binding.value == ValueType{Kind::ByRef, to} &&
           target_width != 0u && source.width == target_width &&
           query_detail::has_projection(scope, target.definition, Service::ReinterpretByRef);
}

void validate_atomic_views(const types::InstantiationTable& table, types::MethodId caller,
                           const ir::CheckedMethod& checked) {
    validate_atomic_views(table, caller, checked, static_cast<Id>(sizeof(std::uintptr_t)));
}

void validate_atomic_views(const types::InstantiationTable& table, types::MethodId caller,
                           const ir::CheckedMethod& checked, Id pointer_bytes) {
    const ManagedSite* first = nullptr;
    Id count = 0;
    for (const auto& site : checked.sites) {
        if (site.binding.service != view && site.binding.service != integer_view) continue;
        if (!first) first = &site;
        ++count;
    }
    if (!first) {
        if (interlocked_requires_view(table, caller, pointer_bytes)) {
            const auto def = table.method(caller).definition;
            throw Failure{Error::Unsupported, "Unproven atomic address view",
                          unknown_offset, unknown_offset, def.token, 0, def.image};
        }
        return;
    }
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
            (integer ? prove_integer(table, caller, checked, index, pointer_bytes)
                     : prove(table, caller, checked, index))) {
            return;
        }
    }
    throw Failure{Error::Unsupported, "Unproven atomic address view",
                  unknown_offset, first->il_offset, def.token, 0, def.image};
}

}  // namespace novaclr::bcl::net10
