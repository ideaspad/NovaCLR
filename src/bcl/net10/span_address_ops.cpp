#include "span_address_ops.h"

#include "intrinsic_call.h"
#include "span_return.h"
#include "type_query_internal.h"
#include "types/assignability.h"
#include "types/layout_table.h"

#include <algorithm>

namespace novaclr::bcl::net10 {
namespace {

using Id = std::uint32_t;
using il::Code;
using ir::Kind;
using ir::ManagedOp;
using ir::ManagedSite;
using ir::ValueType;
using types::BindingScope;
using types::Definition;
using types::InstantiationTable;
using types::LayoutTable;

bool matches_hex(Bytes bytes, std::string_view hex) noexcept {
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

bool has_class_layout_row(const metadata::CliTables& tables, Id type_token) {
    const Id rid = type_token & 0x00ffffffu;
    const Id rows = tables.rows(15);
    for (Id i = 1; i <= rows; ++i) {
        if (tables.column(0x0f000000u | i, 2) == rid) {
            return true;
        }
    }
    return false;
}

bool valid_core_guid_type(const BindingScope& scope, Id core, Id& out_guid_token, Id& out_a_field) {
    out_guid_token = 0;
    out_a_field = 0;
    if (!scope.is_framework(core)) return false;
    const Id guid_tok = scope.find_type(core, "System", "Guid").token;
    const Id value_type = scope.find_type(core, "System", "ValueType").token;
    if (!guid_tok || !value_type || (guid_tok >> 24) != 2u) return false;
    const auto& tables = scope.image(core).tables();
    const Id rid = guid_tok & 0x00ffffffu;
    if (!rid || rid > tables.rows(2)) return false;
    const Id flags = tables.column(guid_tok, 0);
    // SequentialLayout non-interface ValueType with no ClassLayout override.
    if ((flags & 0x20u) != 0 || (flags & 0x18u) != 0x08u) return false;
    const Id extends = tables.column(guid_tok, 3);
    if ((extends & 3u) != 0 || (0x02000000u | (extends >> 2)) != value_type) return false;
    if (has_class_layout_row(tables, guid_tok)) return false;

    const Id first = tables.column(guid_tok, 4);
    const Id end = rid == tables.rows(2) ? tables.rows(4) + 1u : tables.column(guid_tok + 1u, 4);
    // Exact 11 instance fields: _a:i4, _b:i2, _c:i2, _d.._k:u1 x 8 = 16 bytes, zero padding.
    constexpr std::uint8_t expected_elems[11] = {
        0x08u, 0x06u, 0x06u, 0x05u, 0x05u, 0x05u, 0x05u, 0x05u, 0x05u, 0x05u, 0x05u
    };
    Id instance_count = 0;
    for (Id row = first; row < end; ++row) {
        const Id field = 0x04000000u | row;
        const Id fflags = tables.column(field, 0);
        if (fflags & 0x10u) continue;  // static (e.g. Guid.Empty)
        if (fflags & 0x9140u) return false;  // Literal / HasFieldRVA / HasDefault / HasFieldMarshal
        if (instance_count >= 11u) return false;
        const auto sig = tables.blob(tables.column(field, 2));
        if (sig.size != 2u || sig.data[0] != 0x06u || sig.data[1] != expected_elems[instance_count]) {
            return false;
        }
        if (instance_count == 0u) {
            if (tables.string(tables.column(field, 1)) != "_a") return false;
            out_a_field = field;
        }
        ++instance_count;
    }
    if (instance_count != 11u || !out_a_field) return false;
    out_guid_token = guid_tok;
    return true;
}

// Exact authenticated 122-byte IL of .NET 10.0.14 System.Guid::EqualsCore.
constexpr std::string_view guid_equals_core_il_hex =
    "28374f00062c1c02715501000228c502002b03715501000228c502002b284e04000a2a"
    "027c1405000428a702002b0a037c1405000428a702002b0b064a074a3337"
    "0617283700002b4a0717283700002b4a3325"
    "0618283700002b4a0718283700002b4a3313"
    "0619283700002b4a0719283700002b4afe012a162a";

// Exact authenticated 8-byte IL of .NET 10.0.14 MemoryMarshal::GetReference<T>(ReadOnlySpan<T>).
constexpr std::string_view readonly_span_get_ref_il_hex = "0f007b8807000a2a";

// Exact authenticated 39-byte IL of .NET 10.0.14 MemoryMarshal::GetArrayDataReference(Array).
constexpr std::string_view array_raw_data_ref_il_hex =
    "02289511002b7cf715000402281b8100067b08160004e018fe1c710100025ad359283300002b2a";

bool is_guid_add_offset(Id offset) noexcept {
    return offset == 0x43u || offset == 0x4bu || offset == 0x55u ||
           offset == 0x5du || offset == 0x67u || offset == 0x6fu;
}

bool is_closed_byte_offset_element(const InstantiationTable& table, Id element) {
    if (!element) return false;
    const auto& elem = table.type(element);
    if (elem.open_definition || elem.element == 0x01u || elem.element == 0x16u) {
        return false;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!elem.element && core && elem.definition.image == *core && scope.is_framework(*core)) {
        if (elem.definition == scope.find_type(*core, "System", "RuntimeArgumentHandle") ||
            elem.definition == scope.find_type(*core, "System", "ArgIterator")) {
            return false;
        }
    }
    return true;
}

bool is_closed_span_ref_element(const InstantiationTable& table, Id element) {
    if (!is_closed_byte_offset_element(table, element)) return false;
    const auto& elem = table.type(element);
    if (elem.element == 0x0fu || elem.element == 0x10u || elem.element == 0x1bu) {
        return false;
    }
    return !types::is_byref_like(table, element);
}

bool ldobj_token_matches(const InstantiationTable& table, Id caller, Id token, Id elem_type) {
    const Id tag = token >> 24;
    const auto& method = table.method(caller);
    const Id image = method.definition.image;
    const auto& scope = table.scope();
    if (tag == 0x1bu) {
        const auto& rows = scope.image(image).tables();
        const Id rid = token & 0x00ffffffu;
        if (!rid || rid > rows.rows(0x1b)) return false;
        const auto sig = metadata::parse_signature(rows.blob(rows.column(token, 0)),
                                                   metadata::SignatureKind::TypeSpec);
        return intrinsic_call::argument(table, method, sig.return_type, elem_type);
    }
    if (tag == 0x01u || tag == 0x02u) {
        const auto& et = table.type(elem_type);
        if (!et.arguments.empty()) return false;
        const auto def = scope.type(image, token);
        if (et.definition == def) return true;
        // A primitive elem_type may be encoded as a TypeRef/TypeDef to System.* in ldobj.
        if (et.element) {
            const auto core = scope.core_library();
            if (core && def.image == *core && scope.is_framework(*core)) {
                const auto& rows = scope.image(*core).tables();
                const auto name = rows.string(rows.column(def.token, 1));
                const auto ns = rows.string(rows.column(def.token, 2));
                if (ns == "System") {
                    switch (et.element) {
                    case 0x02u: return name == "Boolean";
                    case 0x03u: return name == "Char";
                    case 0x04u: return name == "SByte";
                    case 0x05u: return name == "Byte";
                    case 0x06u: return name == "Int16";
                    case 0x07u: return name == "UInt16";
                    case 0x08u: return name == "Int32";
                    case 0x09u: return name == "UInt32";
                    case 0x0au: return name == "Int64";
                    case 0x0bu: return name == "UInt64";
                    case 0x0cu: return name == "Single";
                    case 0x0du: return name == "Double";
                    case 0x0eu: return name == "String";
                    case 0x18u: return name == "IntPtr";
                    case 0x19u: return name == "UIntPtr";
                    case 0x1cu: return name == "Object";
                    default: break;
                    }
                }
            }
        }
    }
    return false;
}

Kind expected_storage_kind(const InstantiationTable& table, Id elem_type) {
    const auto& et = table.type(elem_type);
    const std::uint8_t code = et.element ? et.element : types::enum_underlying_element(table, elem_type);
    switch (code) {
    case 0x02u: case 0x03u: case 0x04u: case 0x05u:
    case 0x06u: case 0x07u: case 0x08u: case 0x09u:
        return Kind::I32;
    case 0x0au: case 0x0bu:
        return Kind::I64;
    case 0x0cu:
        return Kind::F32;
    case 0x0du:
        return Kind::F64;
    case 0x18u: case 0x19u:
        return Kind::NativeInt;
    case 0x0eu: case 0x1cu: case 0x1du:
        return Kind::Ref;
    case 0x00u:
        return table.is_value_type(elem_type) ? Kind::Value : Kind::Ref;
    default:
        return Kind::Void;
    }
}

bool immediate_load_indirect_consumer(const InstantiationTable& table, Id caller,
                                      const ir::CheckedMethod& checked, const ManagedSite& site) {
    if (site.result.kind != Kind::ByRef || !site.result.readonly_byref || !site.result.type) {
        return false;
    }
    const Id elem_type = site.result.type;
    Id found_pc = UINT32_MAX;
    for (Id i = 0; i < checked.instructions.size(); ++i) {
        const auto& ins = checked.instructions[i];
        if (ins.op == ir::Op::Managed && ins.y < checked.sites.size() &&
            &checked.sites[ins.y] == &site) {
            if (found_pc != UINT32_MAX) return false;
            found_pc = i;
        }
    }
    if (found_pc == UINT32_MAX || found_pc + 1u >= checked.instructions.size() ||
        !query_detail::single_block(checked, found_pc, 2u)) {
        return false;
    }
    const auto* next = query_detail::site_at(checked, found_pc + 1u);
    if (!next || next->op != ManagedOp::LoadIndirect || next->binding.service != 0u ||
        next->count != 1u || next->source != site.destination ||
        next->destination != site.destination ||
        !next->binding.parameters.empty() ||
        next->binding.host_callback || next->binding.delegate || next->binding.constructor ||
        next->binding.constrained_type || next->binding.receiver_type ||
        next->binding.function || next->binding.string_length != UINT32_MAX ||
        next->binding.writes_last_argument || next->binding.writes_receiver ||
        next->binding.numeric != ir::Numeric::None || next->binding.readonly_element ||
        next->binding.transfer != ir::CallTransfer::Normal ||
        next->binding.vararg_start != UINT32_MAX || next->binding.returns_typed_reference ||
        next->binding.argument_frame || next->binding.nonzero_result ||
        next->binding.readonly_field || next->binding.readonly_receiver) {
        return false;
    }
    const Kind storage_kind = expected_storage_kind(table, elem_type);
    if (storage_kind == Kind::Void ||
        !(next->binding.value == ValueType{storage_kind, elem_type}) ||
        next->result.readonly_byref || !next->result.type ||
        next->result.kind == Kind::Void || next->result.kind == Kind::ByRef ||
        next->result.kind == Kind::Function || next->result.kind == Kind::Resource ||
        next->result.kind == Kind::TypedRef) {
        return false;
    }
    // Verify the exact read-only ByRef root at next->source matches site.result.
    const ValueType expected_ref{Kind::ByRef, elem_type, true};
    bool matched_root = false;
    for (const auto& root : next->roots) {
        if (root.slot == next->source) {
            if (matched_root || !(root.value == expected_ref)) return false;
            matched_root = true;
        }
    }
    if (!matched_root) return false;

    // Re-authenticate original IL at next->il_offset (exact ldind.* / ldobj + prefix).
    const auto caller_def = table.method(caller).definition;
    const auto body = table.scope().image(caller_def.image).body(caller_def.token).il;
    const auto decoded = il::decode(body);
    const il::Decoded* raw = nullptr;
    for (const auto& ins : decoded) {
        if (ins.il_offset == next->il_offset) {
            raw = &ins;
            break;
        }
    }
    if (!raw) return false;
    if (raw->prefixes.empty()) {
        if (next->binding.unaligned != 0u) return false;
    } else if (raw->prefixes.size() == 1u && raw->prefixes[0].code == Code::Unaligned) {
        const auto align = raw->prefixes[0].operand;
        if ((align != 1u && align != 2u && align != 4u) || next->binding.unaligned != align) {
            return false;
        }
    } else {
        return false;
    }

    if (raw->code == Code::Ldobj) {
        return next->binding.symbol == elem_type &&
               next->binding.owner == ValueType{} &&
               next->result == next->binding.value &&
               ldobj_token_matches(table, caller, raw->operand, elem_type);
    }
    if (next->binding.symbol != 0u || !(next->binding.owner == expected_ref)) return false;
    if (raw->code == Code::LdindRef) {
        return storage_kind == Kind::Ref && !table.is_value_type(elem_type) &&
               next->result == next->binding.value;
    }
    if (raw->code == Code::LdindR4) {
        return storage_kind == Kind::F32 && table.type(elem_type).element == 0x0cu &&
               next->result == next->binding.value;
    }
    if (raw->code == Code::LdindR8) {
        return storage_kind == Kind::F64 && table.type(elem_type).element == 0x0du &&
               next->result == next->binding.value;
    }
    std::uint8_t expected_elem = 0;
    Kind expected_kind = Kind::Void;
    switch (raw->code) {
    case Code::LdindI1: expected_elem = 0x04u; expected_kind = Kind::I32; break;
    case Code::LdindU1: expected_elem = 0x05u; expected_kind = Kind::I32; break;
    case Code::LdindI2: expected_elem = 0x06u; expected_kind = Kind::I32; break;
    case Code::LdindU2: expected_elem = 0x07u; expected_kind = Kind::I32; break;
    case Code::LdindI4: expected_elem = 0x08u; expected_kind = Kind::I32; break;
    case Code::LdindU4: expected_elem = 0x09u; expected_kind = Kind::I32; break;
    case Code::LdindI8: expected_elem = 0x0au; expected_kind = Kind::I64; break;
    case Code::LdindI:  expected_elem = 0x18u; expected_kind = Kind::NativeInt; break;
    default: return false;
    }
    const std::uint8_t declared = table.type(elem_type).element
        ? table.type(elem_type).element
        : types::enum_underlying_element(table, elem_type);
    const std::uint8_t view = declared == 0x02u ? 0x05u : declared == 0x03u ? 0x07u : declared;
    if (!declared || storage_kind != expected_kind || (view & ~1u) != (expected_elem & ~1u)) {
        return false;
    }
    if (next->result == next->binding.value) {
        return true;
    }
    return expected_elem < 8u && view != expected_elem &&
           next->result.kind == expected_kind &&
           table.type(next->result.type).element == expected_elem;
}

bool site_belongs_to_checked(const ir::CheckedMethod& checked, const ManagedSite& site) noexcept {
    if (checked.sites.empty()) return false;
    const auto* begin = checked.sites.data();
    const auto* end = begin + checked.sites.size();
    return &site >= begin && &site < end;
}

bool direct_non_generic_call(const InstantiationTable& table, Id caller, Id il_offset,
                             Definition expected) {
    const auto def = table.method(caller).definition;
    const auto& image = table.scope().image(def.image);
    const auto body = image.body(def.token).il;
    for (const auto& ins : il::decode(body)) {
        if (ins.il_offset != il_offset) continue;
        if (ins.code != Code::Call || !ins.prefixes.empty()) return false;
        const Id tag = ins.operand >> 24;
        if (tag != 0x06u && tag != 0x0au) return false;
        return table.scope().method(def.image, ins.operand) == expected;
    }
    return false;
}

}  // namespace

bool is_guid_equals_core(const BindingScope& scope, Definition def) {
    const auto core = scope.core_library();
    if (!core || def.image != *core || !scope.is_framework(*core) || (def.token >> 24) != 6u) {
        return false;
    }
    Id guid_tok = 0;
    Id a_field = 0;
    if (!valid_core_guid_type(scope, *core, guid_tok, a_field)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& tables = image.tables();
    const Id rid = def.token & 0x00ffffffu;
    if (!rid || rid > tables.rows(6)) return false;
    const auto info = image.method(def.token);
    if (info.owner != guid_tok || info.name != "EqualsCore" ||
        info.flags != 0x91u || info.impl_flags != 0x100u || !info.rva ||
        !matches_hex(info.signature, "0002021011855410118554")) {
        return false;
    }
    // classify_service verifies target_build(tables) for the authenticated CoreLib build.
    if (classify_service(scope, def) != Service::Managed) return false;
    const auto body = image.body(def.token);
    if (body.has_eh || !body.local_signature || !matches_hex(body.il, guid_equals_core_il_hex)) {
        return false;
    }
    // Confirm IL_0024 and IL_0030 reference the exact authenticated Guid::_a field.
    const auto code = il::decode(body.il);
    Id matched_a = 0;
    for (const auto& ins : code) {
        if ((ins.il_offset == 0x24u || ins.il_offset == 0x30u) &&
            ins.code == Code::Ldflda && ins.prefixes.empty() && ins.operand == a_field) {
            ++matched_a;
        }
    }
    return matched_a == 2u;
}

bool is_guid_equals_core(const InstantiationTable& table, Id method_id) {
    if (!method_id) return false;
    const auto& m = table.method(method_id);
    return m.arguments.empty() && m.parameters.size() == 2u && !m.vararg &&
           is_guid_equals_core(table.scope(), m.definition);
}

bool valid_guid_layout(InstantiationTable& table, LayoutTable& layouts, Id guid_type) {
    if (!guid_type) return false;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) return false;
    Id guid_tok = 0;
    Id a_field = 0;
    if (!valid_core_guid_type(scope, *core, guid_tok, a_field)) return false;
    const auto& t = table.type(guid_type);
    if (t.element || t.open_definition || !t.arguments.empty() ||
        t.definition != Definition{*core, guid_tok} ||
        !table.is_value_type(guid_type) || types::is_byref_like(table, guid_type)) {
        return false;
    }
    const auto& storage = layouts.storage(guid_type);
    const auto& stack = layouts.stack(guid_type);
    return storage.kind() == types::StorageKind::Value &&
           storage.rule() == types::LayoutRule::Sequential &&
           storage.size_bytes() == 16u &&
           storage.alignment_bytes() == 4u &&
           storage.size_bytes() == stack.layout.size_bytes() &&
           storage.fully_covered() &&
           storage.reference_offsets().empty() &&
           !storage.contains_functions() &&
           stack.borrow_offsets.empty();
}

Service bind_guid_view_field(InstantiationTable& table, LayoutTable& layouts,
                             Id caller, ir::ManagedBinding& binding,
                             Id offset, Id* remaining) {
    if (!caller || (offset != 0x24u && offset != 0x30u) || !binding.symbol ||
        binding.service != 0u || binding.owner.kind != Kind::Value ||
        binding.value.kind != Kind::I32 || !binding.owner.type || !binding.value.type) {
        return Service::Managed;
    }
    if (!is_guid_equals_core(table, caller)) return Service::Managed;
    const auto& scope = table.scope();
    const auto core = *scope.core_library();
    const auto def = table.method(caller).definition;
    if (remaining) {
        intrinsic_call::reserve_scans(def, offset, scope.image(core).body(def.token).il.size, *remaining);
    }
    Id guid_tok = 0;
    Id a_field = 0;
    if (!valid_core_guid_type(scope, core, guid_tok, a_field)) return Service::Managed;
    const auto& fld = table.field(binding.symbol);
    if (fld.definition != Definition{core, a_field} || fld.owner != binding.owner.type ||
        fld.value != binding.value.type || table.type(fld.value).element != 0x08u ||
        !valid_guid_layout(table, layouts, fld.owner) ||
        layouts.field_offset(binding.symbol) != 0u) {
        return Service::Managed;
    }
    // Caller argument already carries readonly_byref = true, so transfer.cpp
    // automatically propagates controlled = true to the FieldAddress result
    // without setting binding.readonly_field (which rejects binding.service).
    binding.readonly_field = false;
    binding.service = static_cast<Id>(Service::GuidReadonlyView);
    return Service::GuidReadonlyView;
}

Service bind_guid_view_call(InstantiationTable& table, LayoutTable& layouts,
                            Id caller, ir::ManagedBinding& binding,
                            Id offset, Id* remaining) {
    if (!caller || !intrinsic_call::static_call(binding) || binding.service != 0u) {
        return Service::Managed;
    }
    const bool is_asref = offset == 0x29u || offset == 0x35u;
    const bool is_add = is_guid_add_offset(offset);
    if (!is_asref && !is_add) return Service::Managed;
    if (!is_guid_equals_core(table, caller)) return Service::Managed;

    const auto& scope = table.scope();
    const auto core = *scope.core_library();
    const auto def = table.method(caller).definition;
    if (remaining) {
        intrinsic_call::reserve_scans(def, offset, scope.image(core).body(def.token).il.size, *remaining);
    }
    const auto& caller_method = table.method(caller);
    const auto guid_param = table.type(caller_method.parameters[0]);
    if (guid_param.element != 0x10u || guid_param.arguments.size() != 1u ||
        !valid_guid_layout(table, layouts, guid_param.arguments[0])) {
        return Service::Managed;
    }
    const auto& target = table.method(binding.symbol);
    if (target.definition.image != core || target.arguments.size() != 1u) {
        return Service::Managed;
    }
    const Id i32 = target.arguments[0];
    if (!i32 || table.type(i32).element != 0x08u || table.primitive(0x08u) != i32) {
        return Service::Managed;
    }
    if (intrinsic_call::call_operand(table, caller, offset, binding.symbol) == 0u) {
        return Service::Managed;
    }
    if (is_asref) {
        if (binding.parameters.size() != 1u ||
            binding.parameters[0].kind != Kind::ByRef || binding.parameters[0].type != i32 ||
            binding.value.kind != Kind::ByRef || binding.value.type != i32 ||
            !matches_inline_projection(scope, target.definition, Service::InlineBorrow) ||
            !intrinsic_call::throwing_placeholder(scope, target.definition)) {
            return Service::Managed;
        }
        binding.parameters[0].readonly_byref = true;
        binding.value.readonly_byref = true;
        binding.service = static_cast<Id>(Service::GuidReadonlyIntView);
        return Service::GuidReadonlyIntView;
    }
    if (binding.parameters.size() != 2u ||
        binding.parameters[0].kind != Kind::ByRef || binding.parameters[0].type != i32 ||
        !(binding.parameters[1] == ValueType{Kind::I32, i32}) ||
        binding.value.kind != Kind::ByRef || binding.value.type != i32 ||
        classify_service(scope, target.definition) != Service::AddInt32) {
        return Service::Managed;
    }
    binding.parameters[0].readonly_byref = true;
    binding.value.readonly_byref = true;
    binding.service = static_cast<Id>(Service::GuidReadonlyAddInt);
    return Service::GuidReadonlyAddInt;
}

bool valid_guid_equals_body(const InstantiationTable& table, Id caller,
                            Definition caller_definition,
                            const ir::CheckedMethod& checked) {
    using ir::Op;
    if (!caller || !is_guid_equals_core(table, caller)) return false;
    const auto& method = table.method(caller);
    if (method.definition != caller_definition || !checked.regions.empty() ||
        checked.argument_count != 2u || checked.local_count != 2u ||
        checked.slot_count != 7u || !checked.returns_value || checked.init_locals ||
        checked.locals.size() != 2u || checked.blocks.size() != 6u ||
        checked.instructions.size() != 45u || checked.sites.size() != 33u ||
        checked.proofs.size() != 1u) {
        return false;
    }
    constexpr Id expected_blocks[6][3] = {
        {0u, 2u, 0u}, {2u, 13u, 0u}, {15u, 9u, 0u},
        {24u, 9u, 0u}, {33u, 10u, 0u}, {43u, 2u, 0u}
    };
    for (Id bi = 0; bi < 6u; ++bi) {
        if (checked.blocks[bi].first != expected_blocks[bi][0] ||
            checked.blocks[bi].count != expected_blocks[bi][1] ||
            checked.blocks[bi].stack_height != expected_blocks[bi][2]) {
            return false;
        }
    }
    const auto& pr = checked.proofs[0];
    if (pr.il_offset != 0x05u || pr.op != Op::Brfalse || !pr.taken ||
        pr.target_il != 0x23u || pr.fallthrough_il != 0x07u ||
        pr.left.kind != ir::FactKind::I32 || pr.left.bits != 0u ||
        pr.right.kind != ir::FactKind::Unknown) {
        return false;
    }

    const auto& scope = table.scope();
    const auto core = *scope.core_library();
    Id guid_tok = 0;
    Id a_field = 0;
    if (!valid_core_guid_type(scope, core, guid_tok, a_field)) return false;

    const auto& p0 = table.type(method.parameters[0]);
    if (p0.element != 0x10u || p0.arguments.size() != 1u ||
        method.parameters[1] != method.parameters[0]) {
        return false;
    }
    const Id guid_id = p0.arguments[0];
    if (table.type(guid_id).definition != Definition{core, guid_tok}) return false;

    const Id i32 = checked.locals[0].type;
    if (!i32 || table.type(i32).element != 0x08u || table.type(i32).open_definition ||
        !table.type(i32).arguments.empty()) {
        return false;
    }
    const ValueType ro_guid{Kind::ByRef, guid_id, true};
    const ValueType ro_i32{Kind::ByRef, i32, true};
    const ValueType val_i32{Kind::I32, i32};
    if (!(checked.locals[0] == ro_i32) || !(checked.locals[1] == ro_i32)) return false;

    auto clean_binding = [](const ir::ManagedBinding& b) {
        return !b.host_callback && !b.delegate && !b.constructor && !b.constrained_type &&
               !b.receiver_type && !b.function && b.string_length == UINT32_MAX &&
               !b.writes_last_argument && !b.writes_receiver &&
               b.numeric == ir::Numeric::None && !b.unaligned && !b.readonly_element &&
               b.transfer == ir::CallTransfer::Normal && b.vararg_start == UINT32_MAX &&
               !b.returns_typed_reference && !b.argument_frame && !b.nonzero_result &&
               !b.readonly_field && !b.readonly_receiver;
    };
    auto exact_roots = [&](const ManagedSite& site, std::initializer_list<ir::Root> extra) {
        if (site.roots.size() != 4u + extra.size()) return false;
        if (!(site.roots[0] == ir::Root{0u, ro_guid}) ||
            !(site.roots[1] == ir::Root{1u, ro_guid}) ||
            !(site.roots[2] == ir::Root{2u, ro_i32}) ||
            !(site.roots[3] == ir::Root{3u, ro_i32})) {
            return false;
        }
        Id idx = 4u;
        for (const auto& r : extra) {
            if (!(site.roots[idx++] == r)) return false;
        }
        return true;
    };
    Id next_site = 0u;
    auto take_site = [&](Id pc, Id il_off, ManagedOp op, Id src, Id cnt, Id dst,
                         Service svc, ValueType res,
                         std::initializer_list<ir::Root> extra) -> const ManagedSite* {
        const auto& ins = checked.instructions[pc];
        if (ins.op != Op::Managed || ins.il_offset != il_off ||
            ins.x != src || ins.y != next_site || ins.z != cnt ||
            next_site >= checked.sites.size()) {
            return nullptr;
        }
        const auto& s = checked.sites[next_site++];
        if (s.op != op || s.il_offset != il_off || s.source != src || s.count != cnt ||
            s.destination != dst || s.binding.service != static_cast<Id>(svc) ||
            !(s.result == res) || !clean_binding(s.binding) || !exact_roots(s, extra)) {
            return nullptr;
        }
        return &s;
    };
    auto check_scalar = [&](Id pc, Id il_off, Op op, Id x, Id y, Id z) {
        const auto& ins = checked.instructions[pc];
        return ins.op == op && ins.il_offset == il_off && ins.x == x && ins.y == y && ins.z == z;
    };
    auto check_copy = [&](Id pc, Id il_off, Id src, Id dst, ValueType res,
                          std::initializer_list<ir::Root> extra) {
        const auto* s = take_site(pc, il_off, ManagedOp::Copy, src, 1u, dst,
                                  Service::Managed, res, extra);
        return s && !s->binding.symbol && s->binding.owner == ValueType{} &&
               s->binding.value == ValueType{} && s->binding.parameters.empty();
    };
    auto check_load_i32 = [&](Id pc, Id il_off, Id slot) {
        const auto* s = take_site(pc, il_off, ManagedOp::LoadIndirect, slot, 1u, slot,
                                  Service::Managed, val_i32, {{slot, ro_i32}});
        return s && !s->binding.symbol && s->binding.owner == ro_i32 &&
               s->binding.value == val_i32 && s->binding.parameters.empty();
    };
    auto check_field_view = [&](Id pc, Id il_off) {
        const auto* s = take_site(pc, il_off, ManagedOp::FieldAddress, 4u, 1u, 4u,
                                  Service::GuidReadonlyView, ro_i32, {{4u, ro_guid}});
        return s && s->binding.symbol != 0u &&
               s->binding.owner == ValueType{Kind::Value, guid_id} &&
               s->binding.value == val_i32 && s->binding.parameters.empty() &&
               table.field(s->binding.symbol).definition == Definition{core, a_field} &&
               table.field(s->binding.symbol).owner == guid_id &&
               table.field(s->binding.symbol).value == i32;
    };
    auto check_int_view = [&](Id pc, Id il_off) {
        const auto* s = take_site(pc, il_off, ManagedOp::Call, 4u, 1u, 4u,
                                  Service::GuidReadonlyIntView, ro_i32, {{4u, ro_i32}});
        if (!s || !intrinsic_call::static_call(s->binding) ||
            s->binding.parameters.size() != 1u || !(s->binding.parameters[0] == ro_i32) ||
            !(s->binding.value == ro_i32)) {
            return false;
        }
        const auto& tgt = table.method(s->binding.symbol);
        return tgt.definition.image == core && tgt.arguments.size() == 1u &&
               tgt.arguments[0] == i32 &&
               matches_inline_projection(scope, tgt.definition, Service::InlineBorrow) &&
               intrinsic_call::throwing_placeholder(scope, tgt.definition) &&
               intrinsic_call::call_operand(table, caller, il_off, s->binding.symbol) != 0u;
    };
    auto check_add_int = [&](Id pc, Id il_off, Id slot) {
        const auto* s = take_site(pc, il_off, ManagedOp::Call, slot, 2u, slot,
                                  Service::GuidReadonlyAddInt, ro_i32, {{slot, ro_i32}});
        if (!s || !intrinsic_call::static_call(s->binding) ||
            s->binding.parameters.size() != 2u || !(s->binding.parameters[0] == ro_i32) ||
            !(s->binding.parameters[1] == val_i32) || !(s->binding.value == ro_i32)) {
            return false;
        }
        const auto& tgt = table.method(s->binding.symbol);
        return tgt.definition.image == core && tgt.arguments.size() == 1u &&
               tgt.arguments[0] == i32 &&
               classify_service(scope, tgt.definition) == Service::AddInt32 &&
               intrinsic_call::call_operand(table, caller, il_off, s->binding.symbol) != 0u;
    };
    auto check_ret_bool = [&](Id pc, Id il_off) {
        const auto* s = take_site(pc, il_off, ManagedOp::Return, 4u, 1u, 0u,
                                  Service::Managed, ValueType{}, {});
        return s && !s->binding.symbol && s->binding.owner == ValueType{} &&
               s->binding.parameters.empty() && s->binding.value.kind == Kind::I32 &&
               !s->binding.value.readonly_byref && s->binding.value.type != 0u &&
               table.type(s->binding.value.type).element == 0x02u;
    };

    // Block 0: Vector128.IsHardwareAccelerated() -> false -> Br pc=2 (IL_0023)
    {
        const auto& s0 = checked.sites[0];
        if (!s0.result.type || table.type(s0.result.type).element != 0x02u) return false;
        const ValueType val_bool{Kind::I32, s0.result.type};
        const auto* vec = take_site(0u, 0x00u, ManagedOp::Call, 4u, 0u, 4u,
                                    Service::VectorAcceleration, val_bool, {});
        if (!vec || !intrinsic_call::static_call(vec->binding) ||
            !vec->binding.parameters.empty() || !(vec->binding.value == val_bool) ||
            classify_service(scope, table.method(vec->binding.symbol).definition) !=
                Service::VectorAcceleration ||
            !check_scalar(1u, 0x05u, Op::Br, 0u, 0u, 2u)) {
            return false;
        }
    }
    // Block 1: load left._a -> loc.0 (slot 2), right._a -> loc.1 (slot 3), compare word 0
    if (!check_copy(2u, 0x23u, 0u, 4u, ro_guid, {}) ||
        !check_field_view(3u, 0x24u) ||
        !check_int_view(4u, 0x29u) ||
        !check_copy(5u, 0x2eu, 4u, 2u, ro_i32, {{4u, ro_i32}}) ||
        !check_copy(6u, 0x2fu, 1u, 4u, ro_guid, {}) ||
        !check_field_view(7u, 0x30u) ||
        !check_int_view(8u, 0x35u) ||
        !check_copy(9u, 0x3au, 4u, 3u, ro_i32, {{4u, ro_i32}}) ||
        !check_copy(10u, 0x3bu, 2u, 4u, ro_i32, {}) ||
        !check_load_i32(11u, 0x3cu, 4u) ||
        !check_copy(12u, 0x3du, 3u, 5u, ro_i32, {}) ||
        !check_load_i32(13u, 0x3eu, 5u) ||
        !check_scalar(14u, 0x3fu, Op::BneUn, 4u, 5u, 43u)) {
        return false;
    }
    // Blocks 2, 3, 4: compare words 1, 2, 3 via GuidReadonlyAddInt(1..3)
    for (Id k = 1u; k <= 3u; ++k) {
        const Id pc = 15u + (k - 1u) * 9u;
        const Id il0 = 0x41u + (k - 1u) * 0x12u;
        if (!check_copy(pc + 0u, il0 + 0x00u, 2u, 4u, ro_i32, {}) ||
            !check_scalar(pc + 1u, il0 + 0x01u, Op::ConstI32, 5u, k, 0u) ||
            !check_add_int(pc + 2u, il0 + 0x02u, 4u) ||
            !check_load_i32(pc + 3u, il0 + 0x07u, 4u) ||
            !check_copy(pc + 4u, il0 + 0x08u, 3u, 5u, ro_i32, {}) ||
            !check_scalar(pc + 5u, il0 + 0x09u, Op::ConstI32, 6u, k, 0u) ||
            !check_add_int(pc + 6u, il0 + 0x0au, 5u) ||
            !check_load_i32(pc + 7u, il0 + 0x0fu, 5u)) {
            return false;
        }
        if (k < 3u && !check_scalar(pc + 8u, il0 + 0x10u, Op::BneUn, 4u, 5u, 43u)) {
            return false;
        }
    }
    // End of Block 4 (Ceq + Return) & Block 5 (ConstI32 0 + Return)
    return check_scalar(41u, 0x75u, Op::Ceq, 4u, 4u, 5u) &&
           check_ret_bool(42u, 0x77u) &&
           check_scalar(43u, 0x78u, Op::ConstI32, 4u, 0u, 0u) &&
           check_ret_bool(44u, 0x79u) &&
           next_site == checked.sites.size();
}

bool valid_guid_equals_site(const InstantiationTable& table, Id caller,
                            Definition caller_definition, const ManagedSite& site,
                            const ir::CheckedMethod* checked) {
    const auto svc = static_cast<Service>(site.binding.service);
    if (!caller || !is_guid_view_service(svc) || !is_guid_equals_core(table, caller)) {
        return false;
    }
    const auto& method = table.method(caller);
    if (method.definition != caller_definition) return false;
    const auto& scope = table.scope();
    const auto core = *scope.core_library();
    Id guid_tok = 0;
    Id a_field = 0;
    if (!valid_core_guid_type(scope, core, guid_tok, a_field)) return false;

    const auto& p0 = table.type(method.parameters[0]);
    if (p0.element != 0x10u || p0.arguments.size() != 1u) return false;
    const Id guid_id = p0.arguments[0];
    if (table.type(guid_id).definition != Definition{core, guid_tok}) return false;

    const Id i32 = site.result.type;
    if (!i32 || table.type(i32).element != 0x08u || table.type(i32).open_definition ||
        !table.type(i32).arguments.empty()) {
        return false;
    }
    const ValueType ro_guid{Kind::ByRef, guid_id, true};
    const ValueType ro_i32{Kind::ByRef, i32, true};
    const ValueType val_i32{Kind::I32, i32};

    if (svc == Service::GuidReadonlyView) {
        if (site.op != ManagedOp::FieldAddress ||
            (site.il_offset != 0x24u && site.il_offset != 0x30u) ||
            site.count != 1u || site.source != site.destination ||
            site.binding.readonly_field || !site.binding.symbol ||
            !(site.binding.owner == ValueType{Kind::Value, guid_id}) ||
            !(site.binding.value == val_i32) || !(site.result == ro_i32) ||
            table.field(site.binding.symbol).definition != Definition{core, a_field} ||
            table.field(site.binding.symbol).owner != guid_id ||
            table.field(site.binding.symbol).value != i32) {
            return false;
        }
        bool matched_root = false;
        for (const auto& root : site.roots) {
            if (root.slot == site.source) {
                if (matched_root || !(root.value == ro_guid)) return false;
                matched_root = true;
            }
        }
        if (!matched_root) return false;
    } else if (svc == Service::GuidReadonlyIntView) {
        if (site.op != ManagedOp::Call || !supports_service(svc) ||
            (site.il_offset != 0x29u && site.il_offset != 0x35u) ||
            !intrinsic_call::static_call(site.binding) ||
            site.count != 1u || site.source != site.destination ||
            site.binding.parameters.size() != 1u ||
            !(site.binding.parameters[0] == ro_i32) ||
            !(site.result == ro_i32) || !(site.result == site.binding.value)) {
            return false;
        }
        const auto& tgt = table.method(site.binding.symbol);
        if (tgt.definition.image != core || tgt.arguments.size() != 1u ||
            tgt.arguments[0] != i32 ||
            !matches_inline_projection(scope, tgt.definition, Service::InlineBorrow) ||
            !intrinsic_call::throwing_placeholder(scope, tgt.definition) ||
            intrinsic_call::call_operand(table, caller, site.il_offset, site.binding.symbol) == 0u) {
            return false;
        }
        bool matched_root = false;
        for (const auto& root : site.roots) {
            if (root.slot == site.source) {
                if (matched_root || !(root.value == ro_i32)) return false;
                matched_root = true;
            }
        }
        if (!matched_root) return false;
    } else {
        if (site.op != ManagedOp::Call || !supports_service(svc) ||
            !is_guid_add_offset(site.il_offset) ||
            !intrinsic_call::static_call(site.binding) ||
            site.count != 2u || site.source != site.destination ||
            site.binding.parameters.size() != 2u ||
            !(site.binding.parameters[0] == ro_i32) ||
            !(site.binding.parameters[1] == val_i32) ||
            !(site.result == ro_i32) || !(site.result == site.binding.value)) {
            return false;
        }
        const auto& tgt = table.method(site.binding.symbol);
        if (tgt.definition.image != core || tgt.arguments.size() != 1u ||
            tgt.arguments[0] != i32 ||
            classify_service(scope, tgt.definition) != Service::AddInt32 ||
            intrinsic_call::call_operand(table, caller, site.il_offset, site.binding.symbol) == 0u) {
            return false;
        }
        bool matched_root = false;
        for (const auto& root : site.roots) {
            if (root.slot == site.source) {
                if (matched_root || !(root.value == ro_i32)) return false;
                matched_root = true;
            } else if (root.slot == site.source + 1u) {
                return false;
            }
        }
        if (!matched_root) return false;
    }
    if (checked) {
        if (!site_belongs_to_checked(*checked, site) ||
            !valid_guid_equals_body(table, caller, caller_definition, *checked)) {
            return false;
        }
    }
    return true;
}

bool bind_same_root_byte_offset(InstantiationTable& table, Id caller,
                                ir::ManagedBinding& binding, Id offset,
                                Id* remaining) {
    if (!caller || !intrinsic_call::static_call(binding) || binding.service != 0u ||
        binding.parameters.size() != 2u ||
        binding.parameters[0].kind != Kind::ByRef || binding.parameters[1].kind != Kind::ByRef ||
        binding.value.kind != Kind::NativeInt || binding.value.readonly_byref) {
        return false;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto& target = table.method(binding.symbol);
    if (!core || target.definition.image != *core || !scope.is_framework(*core) ||
        target.arguments.size() != 1u || target.parameters.size() != 2u || !target.result) {
        return false;
    }
    if (!query_detail::has_projection(scope, target.definition, Service::ByteDistance)) {
        return false;
    }
    // Preserve legacy Service::ByteDistance (including its disjoint-root sentinel)
    // exclusively for the four authenticated CoreLib overlap/memmove callers.
    const auto caller_def = table.method(caller).definition;
    if (caller_def.image == *core) {
        try {
            if (classify_service_at(scope, caller_def, target.definition) == Service::ByteDistance) {
                return false;
            }
        } catch (const Failure&) {
        }
    }
    const Id element = target.arguments[0];
    if (!is_closed_byte_offset_element(table, element)) return false;
    const auto& p0 = table.type(target.parameters[0]);
    if (p0.element != 0x10u || p0.arguments.size() != 1u || p0.arguments[0] != element ||
        target.parameters[1] != target.parameters[0] ||
        table.type(target.result).element != 0x18u ||
        binding.parameters[0].type != element || binding.parameters[1].type != element ||
        binding.value.type != target.result) {
        return false;
    }
    if (remaining) {
        const auto bytes = scope.image(caller_def.image).body(caller_def.token).il.size;
        intrinsic_call::reserve_scans(caller_def, offset, bytes, *remaining);
    }
    if (intrinsic_call::call_operand(table, caller, offset, binding.symbol) == 0u) {
        return false;
    }
    // ByteOffset never mutates either referent: accepting readonly_byref = true
    // admits both writable and read-only managed addresses cleanly.
    binding.parameters[0].readonly_byref = true;
    binding.parameters[1].readonly_byref = true;
    binding.service = static_cast<Id>(Service::SameRootByteOffset);
    return true;
}

bool valid_same_root_byte_offset_site(const InstantiationTable& table, Id caller,
                                      const ManagedSite& site) {
    const auto& binding = site.binding;
    if (!caller || site.op != ManagedOp::Call ||
        binding.service != static_cast<Id>(Service::SameRootByteOffset) ||
        !supports_service(Service::SameRootByteOffset) ||
        !intrinsic_call::static_call(binding) || !(site.result == binding.value) ||
        site.count != 2u || site.source != site.destination ||
        binding.parameters.size() != 2u) {
        return false;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto& target = table.method(binding.symbol);
    if (!core || target.definition.image != *core || !scope.is_framework(*core) ||
        target.arguments.size() != 1u || target.parameters.size() != 2u || !target.result) {
        return false;
    }
    if (!query_detail::has_projection(scope, target.definition, Service::ByteDistance)) {
        return false;
    }
    const Id element = target.arguments[0];
    if (!is_closed_byte_offset_element(table, element)) return false;
    const auto& p0 = table.type(target.parameters[0]);
    if (p0.element != 0x10u || p0.arguments.size() != 1u || p0.arguments[0] != element ||
        target.parameters[1] != target.parameters[0] ||
        table.type(target.result).element != 0x18u) {
        return false;
    }
    const ValueType expected_param{Kind::ByRef, element, true};
    const ValueType expected_res{Kind::NativeInt, target.result};
    if (!(binding.parameters[0] == expected_param) || !(binding.parameters[1] == expected_param) ||
        !(site.result == expected_res)) {
        return false;
    }
    bool matched_left = false;
    bool matched_right = false;
    for (const auto& root : site.roots) {
        if (root.slot == site.source) {
            if (matched_left || root.value.kind != Kind::ByRef || root.value.type != element) {
                return false;
            }
            matched_left = true;
        } else if (root.slot == site.source + 1u) {
            if (matched_right || root.value.kind != Kind::ByRef || root.value.type != element) {
                return false;
            }
            matched_right = true;
        }
    }
    return matched_left && matched_right &&
           intrinsic_call::call_operand(table, caller, site.il_offset, binding.symbol) != 0u;
}

bool is_readonly_span_get_reference(const BindingScope& scope, Definition def) {
    const auto core = scope.core_library();
    if (!core || def.image != *core || !scope.is_framework(*core) || (def.token >> 24) != 6u) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& tables = image.tables();
    const Id rid = def.token & 0x00ffffffu;
    if (!rid || rid > tables.rows(6)) return false;
    const auto mm = scope.find_type(*core, "System.Runtime.InteropServices", "MemoryMarshal");
    if (!mm.token) return false;
    const auto info = image.method(def.token);
    if (info.owner != mm.token || info.name != "GetReference" ||
        info.flags != 0x96u || info.impl_flags != 0u || !info.rva ||
        !matches_hex(info.signature, "100101101e0015118700011e00")) {
        return false;
    }
    if (classify_service(scope, def) != Service::Managed) return false;
    const auto body = image.body(def.token);
    return !body.has_eh && body.local_signature == 0u &&
           matches_hex(body.il, readonly_span_get_ref_il_hex);
}

bool bind_readonly_span_get_reference(InstantiationTable& table, LayoutTable& layouts,
                                      Id caller, ir::ManagedBinding& binding,
                                      Id offset, Id* remaining) {
    if (!caller || !intrinsic_call::static_call(binding) || binding.service != 0u ||
        binding.parameters.size() != 1u || binding.parameters[0].kind != Kind::Value ||
        binding.value.kind != Kind::ByRef || !binding.value.type) {
        return false;
    }
    const auto& scope = table.scope();
    const auto& target = table.method(binding.symbol);
    if (!is_readonly_span_get_reference(scope, target.definition) ||
        target.arguments.size() != 1u || target.parameters.size() != 1u) {
        return false;
    }
    const Id span_type = target.parameters[0];
    const Id elem_type = target.arguments[0];
    if (!read_only_span(table, span_type) ||
        table.type(span_type).arguments.size() != 1u ||
        table.type(span_type).arguments[0] != elem_type ||
        !is_closed_span_ref_element(table, elem_type) ||
        !(binding.parameters[0] == ValueType{Kind::Value, span_type}) ||
        binding.value.type != elem_type) {
        return false;
    }
    const auto& stack = layouts.stack(span_type);
    if (stack.borrow_offsets.size() != 1u) return false;
    (void)layouts.storage(elem_type);
    if (remaining) {
        const auto caller_def = table.method(caller).definition;
        const auto bytes = scope.image(caller_def.image).body(caller_def.token).il.size;
        intrinsic_call::reserve_scans(caller_def, offset, bytes, *remaining);
    }
    if (intrinsic_call::call_operand(table, caller, offset, binding.symbol) == 0u) {
        return false;
    }
    // Never grant write access through ReadOnlySpan<T>: enforce readonly_byref = true.
    binding.value.readonly_byref = true;
    binding.service = static_cast<Id>(Service::ReadonlySpanGetReference);
    return true;
}

bool valid_readonly_span_ref_site(const InstantiationTable& table, Id caller,
                                  const ManagedSite& site,
                                  const ir::CheckedMethod* checked) {
    const auto& binding = site.binding;
    if (!caller || site.op != ManagedOp::Call ||
        binding.service != static_cast<Id>(Service::ReadonlySpanGetReference) ||
        !supports_service(Service::ReadonlySpanGetReference) ||
        !intrinsic_call::static_call(binding) || !(site.result == binding.value) ||
        site.count != 1u || site.source != site.destination ||
        binding.parameters.size() != 1u) {
        return false;
    }
    const auto& scope = table.scope();
    const auto& target = table.method(binding.symbol);
    if (!is_readonly_span_get_reference(scope, target.definition) ||
        target.arguments.size() != 1u || target.parameters.size() != 1u) {
        return false;
    }
    const Id span_type = target.parameters[0];
    const Id elem_type = target.arguments[0];
    if (!read_only_span(table, span_type) ||
        table.type(span_type).arguments.size() != 1u ||
        table.type(span_type).arguments[0] != elem_type ||
        !is_closed_span_ref_element(table, elem_type)) {
        return false;
    }
    const ValueType expected_param{Kind::Value, span_type};
    const ValueType expected_res{Kind::ByRef, elem_type, true};
    if (!(binding.parameters[0] == expected_param) || !(site.result == expected_res)) {
        return false;
    }
    bool matched_span = false;
    for (const auto& root : site.roots) {
        if (root.slot == site.source) {
            if (matched_span || !(root.value == expected_param)) return false;
            matched_span = true;
        }
    }
    if (!matched_span ||
        intrinsic_call::call_operand(table, caller, site.il_offset, binding.symbol) == 0u) {
        return false;
    }
    if (checked) {
        if (!site_belongs_to_checked(*checked, site) ||
            !immediate_load_indirect_consumer(table, caller, *checked, site)) {
            return false;
        }
    }
    return true;
}

bool is_array_raw_data_reference(const BindingScope& scope, Definition def) {
    const auto core = scope.core_library();
    if (!core || def.image != *core || !scope.is_framework(*core) || (def.token >> 24) != 6u) {
        return false;
    }
    if (!matches_array_projection(scope, def, Service::ArrayPayload)) {
        return false;
    }
    const auto body = scope.image(*core).body(def.token);
    return !body.has_eh && body.local_signature == 0u &&
           matches_hex(body.il, array_raw_data_ref_il_hex);
}

bool bind_array_raw_data_reference(InstantiationTable& table, Id caller,
                                   ir::ManagedBinding& binding, Id offset,
                                   Id* remaining) {
    if (!caller || !intrinsic_call::static_call(binding) || binding.service != 0u ||
        binding.parameters.size() != 1u || binding.parameters[0].kind != Kind::Ref ||
        binding.value.kind != Kind::ByRef || !binding.value.type) {
        return false;
    }
    const auto& scope = table.scope();
    const auto& target = table.method(binding.symbol);
    if (!is_array_raw_data_reference(scope, target.definition) ||
        !target.arguments.empty() || target.parameters.size() != 1u) {
        return false;
    }
    const Id array_type = target.parameters[0];
    const Id u8_type = binding.value.type;
    if (table.type(u8_type).element != 0x05u || table.primitive(0x05u) != u8_type ||
        !(binding.parameters[0] == ValueType{Kind::Ref, array_type})) {
        return false;
    }
    if (remaining) {
        const auto caller_def = table.method(caller).definition;
        const auto bytes = scope.image(caller_def.image).body(caller_def.token).il.size;
        intrinsic_call::reserve_scans(caller_def, offset, bytes, *remaining);
    }
    if (!direct_non_generic_call(table, caller, offset, target.definition)) {
        return false;
    }
    // Enforce read-only byte view; runtime also requires a plain non-reference,
    // non-function, fully-covered SZ array.
    binding.value.readonly_byref = true;
    binding.service = static_cast<Id>(Service::ArrayRawDataReference);
    return true;
}

bool valid_array_raw_data_ref_site(const InstantiationTable& table, Id caller,
                                   const ManagedSite& site,
                                   const ir::CheckedMethod* checked) {
    const auto& binding = site.binding;
    if (!caller || site.op != ManagedOp::Call ||
        binding.service != static_cast<Id>(Service::ArrayRawDataReference) ||
        !supports_service(Service::ArrayRawDataReference) ||
        !intrinsic_call::static_call(binding) || !(site.result == binding.value) ||
        site.count != 1u || site.source != site.destination ||
        binding.parameters.size() != 1u) {
        return false;
    }
    const auto& scope = table.scope();
    const auto& target = table.method(binding.symbol);
    if (!is_array_raw_data_reference(scope, target.definition) ||
        !target.arguments.empty() || target.parameters.size() != 1u) {
        return false;
    }
    const Id array_type = target.parameters[0];
    const Id u8_type = site.result.type;
    if (!u8_type || table.type(u8_type).element != 0x05u ||
        table.type(u8_type).open_definition || !table.type(u8_type).arguments.empty()) {
        return false;
    }
    const ValueType expected_param{Kind::Ref, array_type};
    const ValueType expected_res{Kind::ByRef, u8_type, true};
    if (!(binding.parameters[0] == expected_param) || !(site.result == expected_res)) {
        return false;
    }
    bool matched_arr = false;
    for (const auto& root : site.roots) {
        if (root.slot == site.source) {
            if (matched_arr || root.value.kind != Kind::Ref) return false;
            matched_arr = true;
        }
    }
    if (!matched_arr ||
        !direct_non_generic_call(table, caller, site.il_offset, target.definition)) {
        return false;
    }
    if (checked) {
        if (!site_belongs_to_checked(*checked, site) ||
            !immediate_load_indirect_consumer(table, caller, *checked, site)) {
            return false;
        }
    }
    return true;
}

}  // namespace novaclr::bcl::net10
