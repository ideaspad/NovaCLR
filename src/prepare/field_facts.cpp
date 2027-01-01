#include "field_facts.h"
#include "bcl/net10/span_return.h"
#include "bcl/net10/array_view.h"

#include "bcl/net10/configuration_facts.h"
#include "bcl/net10/core_bootstrap.h"
#include "bcl/net10/platform_sync_services.h"
#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "il/facts.h"
#include "metadata/string_literal.h"
#include "types/assignability.h"
#include "types/dispatch_map.h"

#include <algorithm>
#include <deque>
#include <optional>

namespace novaclr::prepare {
namespace {

using il::Code;
using ir::Fact;
using ir::FactKind;
using ir::Kind;
using ir::ManagedOp;
using types::MethodId;
using types::InstantiationTable;

// A shape check over the common decoder. Ordinary signature verification,
// constructor execution and static initialization remain mandatory.
std::vector<il::Decoded> summary_il(InstantiationTable& table, MethodId id,
                                    std::vector<bool>* protected_pc = nullptr) {
    const auto def = table.method(id).definition;
    const auto& image = table.scope().image(def.image);
    const auto info = image.method(def.token);
    if (!info.rva || (info.flags & 0x2400u) || (info.impl_flags & 0x1027u) ||
        bcl::net10::classify_service(table.scope(), def) != bcl::net10::Service::Managed) {
        return {};
    }
    const auto body = image.body(def.token);
    if ((!protected_pc && !body.clauses.empty()) || body.clauses.size() > 16 || body.il.size > 512) {
        return {};
    }
    auto code = il::decode(body.il);
    // A disjoint finally cannot intercept any visited instruction. Even a
    // single possible entry into the protected code cancels the whole proof.
    if (protected_pc && !body.clauses.empty()) {
        protected_pc->resize(code.size());
        for (const auto& clause : body.clauses) {
            if (clause.flags != 2) return {};
            for (std::size_t pc = 0; pc < code.size(); ++pc) {
                const auto offset = code[pc].il_offset;
                if (offset - clause.try_offset < clause.try_length ||
                    offset - clause.handler_offset < clause.handler_length) {
                    (*protected_pc)[pc] = true;
                }
            }
        }
    }
    for (const auto& ins : code) {
        if (!ins.prefixes.empty()) {
            return {};
        }
    }
    return code;
}

bool load_this(const il::Decoded& ins) {
    return ins.code == Code::Ldarg && ins.operand == 0;
}

bool scalar_type(const InstantiationTable& table, types::TypeId type) {
    const auto element = table.type(type).element;
    return element == 0x08 || element == 0x09; // I4 or U4, no storage conversion.
}

bool simd_matches_hex(Bytes bytes, std::string_view hex) noexcept {
    constexpr char digits[] = "0123456789abcdef";
    if (hex.size() % 2 != 0 || bytes.size != hex.size() / 2) return false;
    for (std::size_t i = 0; i < bytes.size; ++i) {
        if (digits[bytes.data[i] >> 4] != hex[2 * i] ||
            digits[bytes.data[i] & 15u] != hex[2 * i + 1]) {
            return false;
        }
    }
    return true;
}

// Constant-fold pinned .NET 10.0.14 Vector64<T>/Vector128<T> get_Count and
// get_IsSupported strictly for the closed 12-primitive whitelist (ADR-0033).
// Unsupported T is never folded so ThrowForUnsupported... retains its throw edge.
Fact fold_simd_type_property(const InstantiationTable& table, MethodId id,
                             std::uint32_t pointer_bytes) {
    if (!id || (pointer_bytes != 4u && pointer_bytes != 8u)) return {};
    const auto& method = table.method(id);
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || method.definition.image != *core || !scope.is_framework(*core) ||
        (method.definition.token >> 24) != 6u || !(method.flags & 0x10u) ||
        method.vararg || !method.parameters.empty() || !method.arguments.empty()) {
        return {};
    }
    const auto& image = scope.image(*core);
    const auto& tables = image.tables();
    const auto rid = method.definition.token & 0x00ffffffu;
    if (!rid || rid > tables.rows(6) ||
        !simd_matches_hex(tables.guid(tables.column(1, 2)), "1676f84744ccdb4091dba39140060003")) {
        return {};
    }
    const auto& owner = table.type(method.owner);
    if (owner.element != 0 || owner.open_definition || owner.arguments.size() != 1 ||
        owner.definition.image != *core || !owner.definition.token) {
        return {};
    }
    if (tables.string(tables.column(owner.definition.token, 2)) != "System.Runtime.Intrinsics") {
        return {};
    }
    const auto owner_name = tables.string(tables.column(owner.definition.token, 1));
    const bool is_v128 = owner_name == "Vector128`1";
    if (!is_v128 && owner_name != "Vector64`1") {
        return {};
    }
    const auto& elem = table.type(owner.arguments.front());
    if (elem.open_definition) return {};
    std::uint32_t elem_bytes = 0;
    switch (elem.element) {
    case 0x04u: case 0x05u: elem_bytes = 1u; break;
    case 0x06u: case 0x07u: elem_bytes = 2u; break;
    case 0x08u: case 0x09u: case 0x0cu: elem_bytes = 4u; break;
    case 0x0au: case 0x0bu: case 0x0du: elem_bytes = 8u; break;
    case 0x18u: case 0x19u: elem_bytes = pointer_bytes; break;
    default: return {};
    }
    const auto info = image.method(method.definition.token);
    if (!info.rva || info.flags != 0x896u) return {};
    if (info.name == "get_Count" && info.impl_flags == 0u &&
        table.type(method.result).element == 0x08u &&
        simd_matches_hex(info.signature, "000008")) {
        const auto body = image.body(method.definition.token);
        const std::string_view expected_il = is_v128
            ? "281b0d002b1f10fe1c0400001b5b2a"
            : "28de10002b1efe1c0400001b5b2a";
        if (!body.has_eh && !body.local_signature && simd_matches_hex(body.il, expected_il)) {
            return {FactKind::I32, (is_v128 ? 16u : 8u) / elem_bytes};
        }
        return {};
    }
    if (info.name == "get_IsSupported" && info.impl_flags == 0x100u &&
        table.type(method.result).element == 0x02u &&
        simd_matches_hex(info.signature, "000002")) {
        const auto body = image.body(method.definition.token);
        if (!body.has_eh && !body.local_signature && body.il.size == 346u &&
            simd_matches_hex(Bytes{body.il.data, 10u}, "d00400001b28810a0006") &&
            simd_matches_hex(Bytes{body.il.data + 344u, 2u}, "172a")) {
            return {FactKind::I32, 1u};
        }
    }
    return {};
}

// A read-only method can end by clamping a local from below using a
// parameter. The certificate is about a normal return only. Keep the call,
// all reads, exception edges and independent callee verification.
std::optional<std::uint32_t> lower_bound_argument(InstantiationTable& table, MethodId id,
                                                   const std::vector<il::Decoded>& code) {
    if (code.size() < 7) {
        return {};
    }
    const auto* tail = code.data() + code.size() - 7;
    if (tail[0].code != Code::Ldloc || tail[1].code != Code::Ldarg ||
        tail[2].code != Code::Bge || tail[2].operand != tail[5].il_offset ||
        tail[3].code != Code::Ldarg || tail[3].operand != tail[1].operand ||
        tail[4].code != Code::Stloc || tail[4].operand != tail[0].operand ||
        tail[5].code != Code::Ldloc || tail[5].operand != tail[0].operand ||
        tail[6].code != Code::Ret) {
        return {};
    }
    // A second return or a jump into the tail can bypass the comparison.
    for (const auto* p = code.data(); p != tail; ++p) {
        if (p->code == Code::Ret || (p->code >= Code::Br && p->code <= Code::BltUn &&
                                    p->operand > tail->il_offset)) {
            return {};
        }
    }
    const auto& method = table.method(id);
    const auto receiver = (method.flags & 0x10) ? 0u : 1u;
    const auto arg = tail[1].operand;
    if (arg < receiver || arg - receiver >= method.parameters.size() ||
        !scalar_type(table, method.parameters[arg - receiver])) {
        return {};
    }
    const auto locals = table.locals(id);
    if (tail[0].operand >= locals.size() || !scalar_type(table, locals[tail[0].operand])) {
        return {};
    }
    return arg;
}

// Track one privately constructed object. Values tagged as aliases cannot
// be published or passed to any call without a proved normal transfer.
using Id = std::uint32_t;
using Snapshot = std::map<types::FieldId, Id>;

// Only an unconditional initialization from a private static readonly
// vector established by a callback-free type initializer fixes its length.
// Never infer the contents, identity or uniqueness of that vector.
void vector_lengths(InstantiationTable& table, MethodId ctor, Snapshot& state) {
    const auto owner = table.method(ctor).owner;
    const auto init = table.initializer(owner);
    if (!init) return;
    const auto body = summary_il(table, init);
    if (body.size() != 4 || body[0].code != Code::LdcI4 || body[0].operand > INT32_MAX ||
        body[1].code != Code::Newarr || body[2].code != Code::Stsfld || body[3].code != Code::Ret) return;
    const auto key = table.bind_field(init, body[2].operand);
    const auto& source = table.field(key);
    const auto& array = table.type(source.value);
    if (source.owner != owner || (source.flags & 0x37u) != 0x31u || array.element != 0x1d ||
        array.arguments.size() != 1 || table.bind_type(init, body[1].operand) != array.arguments.front()) return;
    const auto code = summary_il(table, ctor);
    for (std::size_t i = 2; i + 2 < code.size(); i += 3) {
        const auto field = table.bind_field(ctor, code[i + 2].operand);
        if (table.field(field).value != source.value) continue;
        if (code[i + 1].code == Code::Ldsfld && table.bind_field(ctor, code[i + 1].operand) == key) {
            state[field] = body[0].operand;
        } else {
            state.erase(field);
        }
    }
}

struct Unproven {};
void need(bool condition) {
    if (!condition) throw Unproven{};
}

bool speculative_failure(Error code) noexcept {
    return code == Error::Unsupported || code == Error::ResolutionFailed ||
           code == Error::BadImage || code == Error::LimitExceeded;
}

struct Cell {
    bool owner = false;
    bool local_address = false;
    bool value_address = false;
    Fact number{};
    bool wide = false;
    Id rva_field = 0;
    Id span_limit = 0;        // >0: RVA ReadOnlySpan<byte> (or element ref) with all bytes < span_limit
    Id span_count = 0;        // element count of the RVA ReadOnlySpan<byte>
    Id span_offset_limit = 0; // >0: native offset strictly below span_offset_limit
    Id span_local_slot = UINT32_MAX;
    bool span_ref = false;
    bool span_local = false;
};

struct RvaSpanInfo {
    Bytes bytes{};
    Id count = 0;
};

Id rva_prim_width(std::uint8_t element) noexcept {
    switch (element) {
    case 2: case 4: case 5: return 1;
    case 3: case 6: case 7: return 2;
    case 8: case 9: case 12: return 4;
    case 10: case 11: case 13: return 8;
    default: return 0;
    }
}

bool is_wide_element(std::uint8_t element) noexcept {
    return element == 0x0a || element == 0x0b || element == 0x18 || element == 0x19;
}

Id find_unique_table_row(const metadata::CliTables& tables, Id table_id, Id key_col, Id key,
                         Id& work) {
    const auto count = tables.rows(table_id);
    if (count > work) return 0;
    work -= count;
    Id result = 0;
    for (Id row = 1; row <= count; ++row) {
        const auto token = (table_id << 24) | row;
        if (tables.column(token, key_col) != key) continue;
        if (result) return 0;
        result = token;
    }
    return result;
}

std::optional<RvaSpanInfo> rva_field_span(InstantiationTable& table, types::FieldId field_id,
                                          types::TypeId element_type, Id& work) {
    if (!field_id || !element_type) return std::nullopt;
    const auto size = rva_prim_width(table.type(element_type).element);
    if (!size) return std::nullopt;
    const auto& source = table.field(field_id);
    const auto def = source.definition;
    const auto& owner = table.type(source.owner);
    if ((source.flags & 0xfff8u) != 0x0130u || !owner.arguments.empty() ||
        owner.definition.image != def.image || !owner.definition.token ||
        table.initializer(source.owner) != 0) {
        return std::nullopt;
    }
    const auto& image = table.scope().image(def.image);
    const auto& tables = image.tables();
    const auto rva_row = find_unique_table_row(tables, 29, 1, def.token & 0xffffffu, work);
    if (!rva_row) return std::nullopt;
    const Id rva = tables.column(rva_row, 0);
    const auto& type = table.type(source.value);
    Id length = 0;
    if (type.element) {
        length = rva_prim_width(type.element);
    } else {
        const auto token = type.definition.token;
        const auto rid = token & 0xffffffu;
        if (type.definition.image != def.image || !token || !type.arguments.empty() ||
            (tables.column(token, 0) & 0x118u) != 0x110u ||
            table.base_type(source.value) != table.core_type("ValueType")) {
            return std::nullopt;
        }
        const auto end = rid == tables.rows(2) ? tables.rows(4) + 1u : tables.column(token + 1u, 4);
        if (tables.column(token, 4) != end) return std::nullopt;
        const auto layout = find_unique_table_row(tables, 15, 2, rid, work);
        if (!layout) return std::nullopt;
        const auto pack = tables.column(layout, 0);
        if (!pack || pack > 8u || (pack & (pack - 1u))) return std::nullopt;
        length = tables.column(layout, 1);
    }
    if (!rva || !length || (rva % size) || (length % size)) return std::nullopt;
    const auto bytes = image.pe().at_rva(rva, length);
    if (bytes.size != length || (length / size) > INT32_MAX) return std::nullopt;
    return RvaSpanInfo{bytes, length / size};
}

bool is_create_span_method(const InstantiationTable& table, MethodId id) {
    const auto& target = table.method(id);
    const auto def = target.definition;
    if (def.image != table.scope().core_library() || !(target.flags & 0x10u) ||
        target.arguments.size() != 1 || target.parameters.size() != 1 ||
        !bcl::net10::read_only_span(table, target.result) ||
        table.type(target.result).arguments != target.arguments) {
        return false;
    }
    const auto& image = table.scope().image(def.image);
    const auto info = image.method(def.token);
    const auto& tables = image.tables();
    return info.name == "CreateSpan" && info.rva &&
           info.owner == table.type(target.owner).definition.token &&
           tables.string(tables.column(info.owner, 1)) == "RuntimeHelpers" &&
           tables.string(tables.column(info.owner, 2)) == "System.Runtime.CompilerServices";
}

bool is_any_span(const InstantiationTable& table, types::TypeId type) {
    if (bcl::net10::read_only_span(table, type)) return true;
    const auto core = table.scope().core_library();
    if (!core) return false;
    const auto& info = table.type(type);
    return info.arguments.size() == 1 &&
           info.definition == table.scope().find_type(*core, "System", "Span`1");
}

bool readonly_span_receiver_il(InstantiationTable& table, MethodId id, Id& work) {
    const auto& method = table.method(id);
    if ((method.flags & 0x10u) || method.vararg || !is_any_span(table, method.owner)) {
        return false;
    }
    const auto def = method.definition;
    const auto& image = table.scope().image(def.image);
    const auto info = image.method(def.token);
    if (!info.rva || (info.flags & 0x2400u) || (info.impl_flags & 0x1027u) ||
        info.name == ".ctor" ||
        bcl::net10::classify_service(table.scope(), def) != bcl::net10::Service::Managed) {
        return false;
    }
    const auto body = image.body(def.token);
    if (body.has_eh || body.il.size > 512 || body.il.size + 1u > work) return false;
    work -= body.il.size + 1u;
    try {
        const auto code = il::decode(body.il);
        if (code.empty()) return false;
        for (std::size_t i = 0; i < code.size(); ++i) {
            const auto& ins = code[i];
            if (!ins.prefixes.empty()) return false;
            if ((ins.code == Code::Ldarga || ins.code == Code::Starg) && ins.operand == 0) {
                return false;
            }
            if (ins.code == Code::Ldarg && ins.operand == 0) {
                if (i + 1 >= code.size() || code[i + 1].code != Code::Ldfld ||
                    !code[i + 1].prefixes.empty()) {
                    return false;
                }
                const auto field = table.bind_field(id, code[i + 1].operand);
                if (table.field(field).owner != method.owner) return false;
            }
        }
        return true;
    } catch (const Failure&) {
        return false;
    }
}

bool is_readonly_span_length_getter(InstantiationTable& table, MethodId id, Id& work) {
    const auto& method = table.method(id);
    if ((method.flags & 0x10u) || !method.parameters.empty() || method.vararg ||
        !bcl::net10::read_only_span(table, method.owner) ||
        table.type(method.result).element != 0x08u) {
        return false;
    }
    const auto code = summary_il(table, id);
    if (code.empty() || code.size() > 8 || code.size() > work) return false;
    work -= static_cast<Id>(code.size());
    std::vector<il::Decoded> ops;
    ops.reserve(code.size());
    for (const auto& ins : code) {
        if (ins.code != Code::Nop) ops.push_back(ins);
    }
    if (ops.size() != 3 || ops[0].code != Code::Ldarg || ops[0].operand != 0 ||
        ops[1].code != Code::Ldfld || ops[2].code != Code::Ret) {
        return false;
    }
    const auto field_id = table.bind_field(id, ops[1].operand);
    const auto& field = table.field(field_id);
    if (field.owner != method.owner || (field.flags & 0x10u)) return false;
    const auto& tables = table.scope().image(field.definition.image).tables();
    return tables.string(tables.column(field.definition.token, 1)) == "_length";
}

types::FieldId is_span_is_empty(InstantiationTable& table, MethodId id, Id& work) {
    const auto& method = table.method(id);
    if ((method.flags & 0x10u) || !method.parameters.empty() || method.vararg ||
        !is_any_span(table, method.owner) || table.type(method.result).element != 2u) {
        return 0;
    }
    const auto code = summary_il(table, id);
    if (code.empty() || code.size() > 10 || code.size() > work) return 0;
    work -= static_cast<Id>(code.size());
    std::vector<il::Decoded> ops;
    ops.reserve(code.size());
    for (const auto& ins : code) {
        if (ins.code != Code::Nop) ops.push_back(ins);
    }
    if (ops.size() != 5 || ops[0].code != Code::Ldarg || ops[0].operand != 0 ||
        ops[1].code != Code::Ldfld || ops[2].code != Code::LdcI4 || ops[2].operand != 0 ||
        ops[3].code != Code::Ceq || ops[4].code != Code::Ret) {
        return 0;
    }
    const auto field_id = table.bind_field(id, ops[1].operand);
    const auto& field = table.field(field_id);
    if (field.owner != method.owner || (field.flags & 0x30u) != 0x20u ||
        table.type(field.value).element != 0x08u) {
        return 0;
    }
    const auto& tables = table.scope().image(field.definition.image).tables();
    return tables.string(tables.column(field.definition.token, 1)) == "_length" ? field_id : 0;
}

bool is_span_byref_len_ctor(InstantiationTable& table, MethodId id, Id& work) {
    const auto& target = table.method(id);
    if ((target.flags & 0x10u) || target.vararg || target.parameters.size() != 2 ||
        table.type(target.result).element != 1u || !is_any_span(table, target.owner)) {
        return false;
    }
    const auto def = target.definition;
    const auto& owner = table.type(target.owner);
    const auto& p0 = table.type(target.parameters[0]);
    if (table.scope().image(def.image).method(def.token).name != ".ctor" ||
        p0.element != 0x10u || p0.arguments != owner.arguments ||
        table.type(target.parameters[1]).element != 0x08u) {
        return false;
    }
    const auto code = summary_il(table, id);
    if (code.empty() || code.size() > 12 || code.size() > work) return false;
    work -= static_cast<Id>(code.size());
    std::vector<il::Decoded> ops;
    ops.reserve(code.size());
    for (const auto& ins : code) {
        if (ins.code != Code::Nop) ops.push_back(ins);
    }
    if (ops.size() != 7 ||
        ops[0].code != Code::Ldarg || ops[0].operand != 0 ||
        ops[1].code != Code::Ldarg || ops[1].operand != 1 || ops[2].code != Code::Stfld ||
        ops[3].code != Code::Ldarg || ops[3].operand != 0 ||
        ops[4].code != Code::Ldarg || ops[4].operand != 2 || ops[5].code != Code::Stfld ||
        ops[6].code != Code::Ret) {
        return false;
    }
    const auto ref_fid = table.bind_field(id, ops[2].operand);
    const auto len_fid = table.bind_field(id, ops[5].operand);
    const auto& ref_f = table.field(ref_fid);
    const auto& len_f = table.field(len_fid);
    if (ref_f.owner != target.owner || (ref_f.flags & 0x10u) ||
        len_f.owner != target.owner || (len_f.flags & 0x10u) ||
        table.type(len_f.value).element != 0x08u) {
        return false;
    }
    const auto& ref_t = table.scope().image(ref_f.definition.image).tables();
    const auto& len_t = table.scope().image(len_f.definition.image).tables();
    return ref_t.string(ref_t.column(ref_f.definition.token, 1)) == "_reference" &&
           len_t.string(len_t.column(len_f.definition.token, 1)) == "_length";
}

bool compatible_predicate_arg(std::uint8_t slot_el, std::uint8_t pred_el) noexcept {
    if (pred_el == 0x08u || pred_el == 0x09u) {
        return slot_el >= 0x02u && slot_el <= 0x09u;
    }
    if (pred_el == 0x03u || pred_el == 0x07u) {
        return slot_el == 0x02u || slot_el == 0x03u || slot_el == 0x05u || slot_el == 0x07u;
    }
    if (pred_el == 0x05u) {
        return slot_el == 0x02u || slot_el == 0x05u;
    }
    return false;
}

bool is_rva_ptr_span_ctor(const InstantiationTable& table, MethodId id, bool allow_writable = false) {
    const auto& target = table.method(id);
    if ((target.flags & 0x10u) || target.parameters.size() != 2 ||
        table.type(target.result).element != 1 ||
        !(allow_writable ? is_any_span(table, target.owner)
                         : bcl::net10::read_only_span(table, target.owner))) {
        return false;
    }
    const auto def = target.definition;
    return table.scope().image(def.image).method(def.token).name == ".ctor" &&
           table.type(target.parameters[0]).element == 0x0fu &&
           table.type(target.parameters[1]).element == 0x08u;
}

bool is_memory_marshal_get_ref(const InstantiationTable& table, MethodId id) {
    const auto& target = table.method(id);
    const auto def = target.definition;
    if (def.image != table.scope().core_library() || !(target.flags & 0x10u) ||
        target.arguments.size() != 1 || target.parameters.size() != 1 ||
        !bcl::net10::read_only_span(table, target.parameters[0]) ||
        table.type(target.parameters[0]).arguments != target.arguments) {
        return false;
    }
    const auto& res = table.type(target.result);
    if (res.element != 0x10u || res.arguments != target.arguments) return false;
    const auto& image = table.scope().image(def.image);
    const auto info = image.method(def.token);
    const auto& tables = image.tables();
    return info.name == "GetReference" &&
           info.owner == table.type(target.owner).definition.token &&
           tables.string(tables.column(info.owner, 1)) == "MemoryMarshal" &&
           tables.string(tables.column(info.owner, 2)) == "System.Runtime.InteropServices";
}

Fact fold_unsigned_numeric(Code code, Fact lhs, Fact rhs) noexcept {
    if (rhs.kind != FactKind::I32 || rhs.bits == 0) return {};
    if (code == Code::RemUn) {
        if (lhs.kind == FactKind::I32) return {FactKind::I32, lhs.bits % rhs.bits};
        if (ir::valid_below_unsigned(lhs)) {
            const auto limit = (std::min)(lhs.bits, rhs.bits);
            return limit == 1u ? Fact{FactKind::I32, 0} : Fact{FactKind::BelowUnsigned, limit};
        }
        return rhs.bits == 1u ? Fact{FactKind::I32, 0} : Fact{FactKind::BelowUnsigned, rhs.bits};
    }
    if (code == Code::DivUn) {
        if (lhs.kind == FactKind::I32) return {FactKind::I32, lhs.bits / rhs.bits};
        if (ir::valid_below_unsigned(lhs)) {
            const auto max_q = (lhs.bits - 1u) / rhs.bits;
            return max_q == 0 ? Fact{FactKind::I32, 0} : Fact{FactKind::BelowUnsigned, max_q + 1u};
        }
        if (rhs.bits >= 2u) {
            return {FactKind::BelowUnsigned, (UINT32_MAX / rhs.bits) + 1u};
        }
    }
    return {};
}

Fact join_immutable_return(Fact a, Fact b) noexcept {
    if (a == b) return a;
    if (ir::valid_below_unsigned(a) || ir::valid_below_unsigned(b)) {
        const auto upper = [](Fact f) -> Id {
            if (ir::valid_below_unsigned(f)) return f.bits;
            if (f.kind == FactKind::I32 && f.bits < UINT32_MAX) return f.bits + 1u;
            return 0;
        };
        const auto la = upper(a);
        const auto lb = upper(b);
        return (la && lb) ? Fact{FactKind::BelowUnsigned, (std::max)(la, lb)} : Fact{};
    }
    if ((a.kind == FactKind::I32 || a.kind == FactKind::I32AtLeast) &&
        (b.kind == FactKind::I32 || b.kind == FactKind::I32AtLeast)) {
        const auto bound = (a.bits ^ 0x80000000u) < (b.bits ^ 0x80000000u) ? a.bits : b.bits;
        return (bound & 0x80000000u) ? Fact{} : Fact{FactKind::I32AtLeast, bound};
    }
    const auto joined = ir::meet_fact(a, b);
    return (joined.kind == FactKind::I32AtLeast && (joined.bits & 0x80000000u)) ? Fact{} : joined;
}

// Each activation contributes one row. Only values known on every
// activation can participate in a method-local componentwise ordering.
struct Row {
    std::vector<Fact> arguments;
    std::map<Id, Fact> loads;

    explicit Row(const std::vector<Cell>& args) {
        for (const auto& arg : args) arguments.push_back(arg.number);
    }

    void read(Id field, Fact fact) {
        const auto [where, first] = loads.try_emplace(field, fact);
        if (!first && !(where->second == fact)) where->second = {};
    }
};

struct Column {
    Fact* destination;
    std::vector<Id> values;
};

// Refuse ties in one row and strict order in another, even when all
// observed signed differences have the same weak sign.
bool comparable(const Column& a, const Column& b) {
    if (a.values == b.values) return true;
    const bool lower = a.values.front() < b.values.front();
    for (std::size_t i = 0; i < a.values.size(); ++i) {
        if (a.values[i] == b.values[i] || (a.values[i] < b.values[i]) != lower) return false;
    }
    return true;
}

struct Frame {
    Snapshot fields;
    std::vector<Cell> args, locals, stack;
    Id pc = 0;
    bool allocated = false;

    Cell pop() {
        need(!stack.empty());
        auto result = stack.back();
        stack.pop_back();
        return result;
    }

    Fact other() {
        const auto value = pop();
        need(!value.owner && !value.local_address && !value.value_address &&
             !value.span_local && !value.span_ref && !value.rva_field);
        return value.number;
    }
};

void intersect(Snapshot& result, const Snapshot& other) {
    for (auto i = result.begin(); i != result.end();) {
        const auto found = other.find(i->first);
        if (found == other.end() || found->second != i->second) i = result.erase(i);
        else ++i;
    }
}

// Drop caller-local identity, ordering and alias information. Only copy
// facts that cannot be invalidated by a nested call on a different frame.
Fact immutable_value(const InstantiationTable& table, types::TypeId type, Fact fact) {
    switch (table.type(type).element) {
    case 2:
        if (fact.kind == FactKind::I32 && fact.bits <= 1) return {FactKind::I32, fact.bits};
        break;
    case 3: case 7:
        if (fact.kind == FactKind::I32) return il::fold(ir::Op::ConvU2, {FactKind::I32, fact.bits});
        if (ir::valid_below_unsigned(fact) && fact.bits <= 0x10000u) {
            return {FactKind::BelowUnsigned, fact.bits, 0, 0, 0, 0, fact.high_bits};
        }
        break;
    case 4:
        if (fact.kind == FactKind::I32) return il::fold(ir::Op::ConvI1, {FactKind::I32, fact.bits});
        break;
    case 5:
        if (fact.kind == FactKind::I32) return il::fold(ir::Op::ConvU1, {FactKind::I32, fact.bits});
        if (ir::valid_below_unsigned(fact) && fact.bits <= 0x100u) {
            return {FactKind::BelowUnsigned, fact.bits, 0, 0, 0, 0, fact.high_bits};
        }
        break;
    case 6:
        if (fact.kind == FactKind::I32) return il::fold(ir::Op::ConvI2, {FactKind::I32, fact.bits});
        break;
    case 8: case 9:
        if (fact.kind == FactKind::I32 || fact.kind == FactKind::I32AtLeast) return {fact.kind, fact.bits};
        if (ir::valid_below_unsigned(fact)) {
            return {FactKind::BelowUnsigned, fact.bits, 0, 0, 0, 0, fact.high_bits};
        }
        break;
    case 14: case 28:
        if (fact.kind == FactKind::StringLiteral && fact.bits <= INT32_MAX) {
            return {fact.kind, fact.bits};
        }
        if (fact.kind == FactKind::NonEmptyString || fact.kind == FactKind::Null ||
            fact.kind == FactKind::NonNull) return {fact.kind};
        break;
    }
    return {};
}

bool small_scalar_element(std::uint8_t element) noexcept {
    return element >= 2 && element <= 9;
}

bool is_owner_ctor(const InstantiationTable& table, MethodId method_id, types::TypeId owner) {
    const auto& m = table.method(method_id);
    if (m.owner != owner || (m.flags & 0x10)) return false;
    const auto def = m.definition;
    return table.scope().image(def.image).method(def.token).name == ".ctor";
}

// Recover the entry fact of an unmodified caller parameter whose address is
// passed solely as the read-only value receiver of every matching call site.
std::optional<Fact> caller_byref_argument(InstantiationTable& table, MethodId caller,
                                          const std::vector<Fact>& caller_inputs,
                                          const ir::ManagedBinding& binding,
                                          types::TypeId receiver_type,
                                          std::size_t explicit_params, Id& work) {
    if (!caller || caller_inputs.empty() || !work) return std::nullopt;
    const auto& method = table.method(caller);
    const auto def = method.definition;
    const auto& image = table.scope().image(def.image);
    const auto info = image.method(def.token);
    if (!info.rva || (info.flags & 0x2400u) || (info.impl_flags & 0x1027u) ||
        bcl::net10::classify_service(table.scope(), def) != bcl::net10::Service::Managed) {
        return std::nullopt;
    }
    const auto body = image.body(def.token);
    if (body.has_eh || body.il.size > 512) return std::nullopt;
    const Id caller_receiver = !(method.flags & 0x10) ? 1u : 0u;
    if (caller_inputs.size() != method.parameters.size() + caller_receiver) return std::nullopt;
    const auto code = il::decode(body.il);
    if (code.empty() || code.size() > work) return std::nullopt;
    work -= static_cast<Id>(code.size());

    std::vector<bool> targets(body.il.size, false);
    std::vector<bool> mutated(caller_inputs.size(), false);
    for (const auto& ins : code) {
        if (!ins.prefixes.empty()) {
            const bool ok = ins.prefixes.size() == 1 && ins.prefixes[0].code == Code::Constrained &&
                            (ins.code == Code::Callvirt || ins.code == Code::Call);
            if (!ok) return std::nullopt;
        }
        if (ins.code == Code::Starg && ins.operand < mutated.size()) {
            mutated[ins.operand] = true;
        } else if (ins.code == Code::Leave || (ins.code >= Code::Br && ins.code <= Code::BltUn)) {
            if (ins.operand < targets.size()) targets[ins.operand] = true;
        } else if (ins.code == Code::Switch) {
            for (const auto t : ins.targets) {
                if (t < targets.size()) targets[t] = true;
            }
        }
    }

    std::optional<Id> chosen;
    std::set<std::size_t> matched_ldarga;
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto& ins = code[i];
        bool match = false;
        if (binding.constrained_type) {
            match = ins.code == Code::Callvirt && ins.prefixes.size() == 1 &&
                    ins.prefixes[0].code == Code::Constrained &&
                    table.bind_type(caller, ins.prefixes[0].operand) == binding.constrained_type &&
                    table.bind_method(caller, ins.operand) == binding.symbol;
        } else {
            match = ins.code == Code::Call && ins.prefixes.empty() &&
                    table.bind_method(caller, ins.operand) == binding.symbol;
        }
        if (!match) continue;
        // Walk backwards past explicit_params pure single-push loads (ignoring Nop)
        // to confirm an immediate, unbranched Ldarga feeds the receiver slot.
        std::size_t needed = explicit_params;
        std::size_t pos = i;
        while (pos > 0 && needed > 0) {
            if (targets[code[pos].il_offset]) return std::nullopt;
            --pos;
            const auto& prev = code[pos];
            if (!prev.prefixes.empty()) return std::nullopt;
            if (prev.code == Code::Nop) continue;
            if (prev.code == Code::Ldarg || prev.code == Code::Ldloc || prev.code == Code::LdcI4 ||
                prev.code == Code::Ldnull || prev.code == Code::Ldstr) {
                --needed;
            } else {
                return std::nullopt;
            }
        }
        if (needed != 0) return std::nullopt;
        while (pos > 0) {
            if (targets[code[pos].il_offset]) return std::nullopt;
            --pos;
            if (code[pos].code == Code::Nop && code[pos].prefixes.empty()) continue;
            break;
        }
        if (code[pos].code != Code::Ldarga || !code[pos].prefixes.empty()) return std::nullopt;
        const Id arg_index = code[pos].operand;
        if (arg_index < caller_receiver || arg_index >= caller_inputs.size()) return std::nullopt;
        if (chosen && *chosen != arg_index) return std::nullopt;
        chosen = arg_index;
        matched_ldarga.insert(pos);
    }
    if (!chosen || mutated[*chosen]) return std::nullopt;
    // Every Ldarga of the chosen argument must belong to a matched read-only call.
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (code[i].code == Code::Ldarga && code[i].operand == *chosen && !matched_ldarga.count(i)) {
            return std::nullopt;
        }
    }
    if (method.parameters[*chosen - caller_receiver] != receiver_type) return std::nullopt;
    const auto fact = immutable_value(table, receiver_type, caller_inputs[*chosen]);
    if (fact.kind == FactKind::Unknown) return std::nullopt;
    return fact;
}

// Follow every possible normal successor. Only exact scalar fields on
// which all returning paths agree survive. Failure discards every pending
// observation. Handlers and recursive cycles are not summarized.
class NormalFields {
public:
    NormalFields(InstantiationTable& table, Id allocation, Id type, Snapshot initial, Id& work,
                 Id pointer_bytes = 8u, bool allow_platform_sync = false)
        : table_(table), allocation_(allocation), type_(type), initial_(std::move(initial)),
          work_(work), pointer_bytes_(pointer_bytes), allow_platform_sync_(allow_platform_sync) {}

    void analyze(MethodId id, ObjectSequence& summary, Id handoff) {
        sequence_ = &summary;
        handoff_ = handoff;
        const auto& entry = table_.method(id);
        need((entry.flags & 0x10) && entry.parameters.size() <= 32);
        auto state = visit(id, std::vector<Cell>(entry.parameters.size()), {}, 0);
        if (handoff_ != UINT32_MAX) summary.fields = std::move(state);
        order(summary);
    }

    std::map<Id, Snapshot> reads;

    Fact normal(MethodId id, const Fact* inputs, Id count) {
        immutable_ = true;
        fuel_ = 4096;
        charge(1);
        const auto& method = table_.method(id);
        need((method.flags & 0x10) && !method.vararg && method.parameters.size() <= 16);
        need((!inputs && !count) || (inputs && count == method.parameters.size()));
        const auto result = method.result;
        const auto element = table_.type(result).element;
        need(small_scalar_element(element) || element == 14 || element == 28);
        std::vector<Cell> args(method.parameters.size());
        for (Id i = 0; i < count; ++i) {
            args[i].wide = is_wide_element(table_.type(method.parameters[i]).element);
            args[i].number = immutable_value(table_, method.parameters[i], inputs[i]);
        }
        Fact returned{};
        (void)visit(id, args, {}, 0, &returned);
        return immutable_value(table_, result, returned);
    }

    Fact normal_value_instance(MethodId id, types::TypeId owner_type, Fact receiver,
                               const Fact* inputs, Id count) {
        immutable_ = true;
        fuel_ = 4096;
        charge(1);
        const auto& method = table_.method(id);
        const auto owner_el = table_.type(owner_type).element;
        need(small_scalar_element(owner_el) && !(method.flags & 0x10) && !method.vararg &&
             method.owner == owner_type && method.parameters.size() <= 16);
        need((!inputs && !count) || (inputs && count == method.parameters.size()));
        const auto result = method.result;
        const auto element = table_.type(result).element;
        need(small_scalar_element(element) || element == 14 || element == 28);
        receiver_element_ = owner_el;
        std::vector<Cell> args(method.parameters.size() + 1);
        args[0].value_address = true;
        args[0].number = immutable_value(table_, owner_type, receiver);
        need(args[0].number.kind != FactKind::Unknown);
        for (Id i = 0; i < count; ++i) {
            args[i + 1].wide = is_wide_element(table_.type(method.parameters[i]).element);
            args[i + 1].number = immutable_value(table_, method.parameters[i], inputs[i]);
        }
        Fact returned{};
        (void)visit(id, args, {}, 0, &returned);
        return immutable_value(table_, result, returned);
    }

    ObjectSequence replay(const std::vector<MethodId>& calls) {
        ObjectSequence summary;
        sequence_ = &summary;
        auto fields = initial_;
        for (const auto id : calls) {
            const auto& m = table_.method(id);
            need(m.owner == type_ && !(m.flags & 0x10) && !m.vararg && m.parameters.size() < 32);
            std::vector<Cell> args(m.parameters.size() + 1);
            args[0].owner = true;
            fields = visit(id, args, std::move(fields), 1);
        }
        summary.fields = std::move(fields);
        order(summary);
        return summary;
    }

private:
    InstantiationTable& table_;
    Id allocation_;
    Id type_;
    Snapshot initial_;
    Id fuel_ = 1u << 17;
    Id handoff_ = UINT32_MAX;
    Id& work_;
    Id pointer_bytes_ = 8u;
    bool allow_platform_sync_ = false;
    ObjectSequence* sequence_ = nullptr;
    bool immutable_ = false;
    std::uint8_t receiver_element_ = 0;
    std::set<std::pair<Id, Id>> unresolved_;
    std::set<Id> other_targets_;
    std::map<Id, std::vector<Row>> rows_;
    std::set<std::tuple<Id, Id, Id>> outside_;
    std::vector<MethodId> active_;

    void charge(std::size_t cost) {
        need(cost <= fuel_ && cost <= work_);
        fuel_ -= static_cast<Id>(cost);
        work_ -= static_cast<Id>(cost);
    }

    template<class Fn>
    decltype(auto) spec_table(Fn&& fn) {
        try {
            return fn();
        } catch (const Failure& failure) {
            if (speculative_failure(failure.code)) throw Unproven{};
            throw;
        }
    }

    void order(ObjectSequence& summary) {
        // An unknown receiver at any visit invalidates the corresponding
        // call edge, including activations reconstructed from a producer.
        for (const auto& edge : summary.edges) {
            need(!unresolved_.count({std::get<0>(edge), std::get<1>(edge)}));
            need(!other_targets_.count(std::get<2>(edge)));
        }
        for (const auto& group : rows_) {
            const auto method = group.first;
            const auto& rows = group.second;
            if (rows.size() < 2 || rows.front().arguments.empty()) continue;
            const auto count = rows.front().arguments.size();
            std::vector<Fact> arguments(count);
            std::vector<Column> chain;
            const auto add = [&](Fact& out, auto get) {
                charge(rows.size());
                Column candidate{&out, {}};
                for (const auto& row : rows) {
                    const auto f = get(row);
                    if ((f.kind != FactKind::Array && f.kind != FactKind::I32) ||
                        f.bits > INT32_MAX) return;
                    out = candidate.values.empty() ? f : ir::meet_fact(out, f);
                    candidate.values.push_back(f.bits);
                }
                if (out.kind != FactKind::I32AtLeast && out.kind != FactKind::BelowUnsigned &&
                    out.kind != FactKind::NonNull) return;
                for (const auto& previous : chain) {
                    charge(rows.size());
                    if (!comparable(previous, candidate)) return;
                }
                chain.push_back(std::move(candidate));
            };
            for (std::size_t i = 0; i < count; ++i) {
                add(arguments[i], [i](const Row& row) {
                    return i < row.arguments.size() ? row.arguments[i] : Fact{};
                });
            }
            std::map<Id, Fact> loads;
            for (const auto& read : rows.front().loads) {
                if (read.second.kind != FactKind::I32) continue;
                const auto field = read.first;
                add(loads[field], [field](const Row& row) {
                    const auto value = row.loads.find(field);
                    return value != row.loads.end() ? value->second : Fact{};
                });
            }
            if (chain.size() < 2) continue;
            std::sort(chain.begin(), chain.end(), [](const Column& a, const Column& b) {
                return a.values.front() < b.values.front();
            });
            Id key = 0, previous = UINT32_MAX;
            for (const auto& item : chain) {
                if (item.values.front() != previous) ++key;
                previous = item.values.front();
                item.destination->order_key = key;
            }
            for (auto& argument : arguments) if (!argument.order_key) argument = {};
            for (const auto& [field, fact] : loads) {
                if (fact.order_key) summary.loads.at({method, field}).order_key = fact.order_key;
            }
            summary.arguments_by_method.emplace(method, std::move(arguments));
            summary.bodies.insert(method);
        }
        for (const auto& edge : outside_) {
            if (summary.arguments_by_method.count(std::get<2>(edge))) summary.edges.insert(edge);
        }
    }

    template<class Map>
    static void observe(Map& map, Id caller, Id member, Fact value, bool upper = false) {
        auto [found, first] = map.try_emplace(std::make_pair(caller, member), value);
        if (first || found->second == value) return;
        auto& previous = found->second;
        if (upper && value.kind == FactKind::I32 && value.bits <= INT32_MAX &&
            ((previous.kind == FactKind::I32 && previous.bits <= INT32_MAX) ||
             (previous.kind == FactKind::BelowUnsigned && previous.bits))) {
            const auto limit = previous.bits + (previous.kind == FactKind::I32 ? 1u : 0u);
            previous = {FactKind::BelowUnsigned, (std::max)(limit, value.bits + 1)};
        } else {
            previous = ir::meet_fact(previous, value);
        }
    }

    void record(Id offset, const Snapshot& state) {
        auto [where, first] = reads.try_emplace(offset, state);
        if (!first) intersect(where->second, state);
    }

    bool is_rva_byte_span_type(types::TypeId type) const {
        return bcl::net10::read_only_span(table_, type) &&
               table_.type(type).arguments.size() == 1 &&
               table_.type(table_.type(type).arguments.front()).element == 5;
    }

    std::pair<Id, Id> rva_byte_span_bounds(types::FieldId field_id, Id requested_count) {
        const auto info = rva_field_span(table_, field_id, table_.primitive(5), work_);
        need(info.has_value());
        const Id count = requested_count ? requested_count : info->count;
        need(count > 0 && count <= info->count && count <= 4096u);
        charge(count);
        std::uint8_t max_val = 0;
        for (Id i = 0; i < count; ++i) {
            max_val = (std::max)(max_val, info->bytes.data[i]);
        }
        return {static_cast<Id>(max_val) + 1u, count};
    }

    void call(MethodId caller, const il::Decoded& ins, Frame& frame, Id depth) {
        const auto id = spec_table([&] { return table_.bind_method(caller, ins.operand); });
        const auto& target = table_.method(id);
        const auto allocate = ins.code == Code::Newobj;
        const Id instance = !(target.flags & 0x10) && !allocate;
        const auto n = target.parameters.size() + instance;
        need(!target.vararg && n <= 32 && frame.stack.size() >= n);
        std::vector<Cell> args(n);
        bool aliases = false;
        for (auto i = n; i; --i) {
            auto& arg = args[i - 1];
            arg = frame.pop();
            need(!arg.local_address && !arg.value_address);
            aliases |= arg.owner;
            if (immutable_) {
                if (i > instance) {
                    const auto param_type = target.parameters[i - 1 - instance];
                    arg.wide = is_wide_element(table_.type(param_type).element);
                    arg.number = immutable_value(table_, param_type, arg.number);
                }
                continue;
            }
            need(!arg.span_local && !arg.span_ref && !arg.rva_field);
            if (i > instance && !scalar_type(table_, target.parameters[i - 1 - instance]) &&
                arg.number.kind != FactKind::Array) arg.number = {};
        }
        if (sequence_ && depth && !allocate) {
            auto [where, first] = sequence_->arguments.try_emplace({caller, ins.il_offset, id}, args.size());
            auto& values = where->second;
            for (std::size_t i = 0; i < args.size(); ++i) {
                const auto fact = args[i].number;
                values[i] = first ? fact : ir::meet_fact(values[i], fact);
            }
        }
        const bool returns = table_.type(target.result).element != 1;
        if (immutable_) {
            if (allocate) {
                // RVA ReadOnlySpan<byte>(void*, int32) construction from an immutable RVA field.
                need(is_rva_ptr_span_ctor(table_, id) && is_rva_byte_span_type(target.owner) &&
                     args.size() == 2 && args[0].rva_field != 0 &&
                     args[1].number.kind == FactKind::I32 && args[1].number.bits > 0 &&
                     args[1].number.bits <= 4096u);
                const auto [limit, count] = rva_byte_span_bounds(args[0].rva_field, args[1].number.bits);
                Cell out{};
                out.span_limit = limit;
                out.span_count = count;
                frame.stack.push_back(out);
                return;
            }
            need(!(target.flags & 0x40));
            // ReadOnlySpan<byte>::get_Item(int32) returns a read-only element ref on normal return.
            if (instance && args.size() == 2 && args[0].span_local && args[0].span_limit != 0 &&
                !args[1].span_local && !args[1].span_ref && !args[1].rva_field &&
                target.read_only_index && is_rva_byte_span_type(target.owner)) {
                Cell out{};
                out.span_limit = args[0].span_limit;
                out.span_count = args[0].span_count;
                out.span_ref = true;
                frame.stack.push_back(out);
                return;
            }
            if (!instance && args.size() == 1 && args[0].rva_field != 0 &&
                is_create_span_method(table_, id) && is_rva_byte_span_type(target.result)) {
                const auto [limit, count] = rva_byte_span_bounds(args[0].rva_field, 0);
                Cell out{};
                out.span_limit = limit;
                out.span_count = count;
                frame.stack.push_back(out);
                return;
            }
            if (!instance && args.size() == 1 && args[0].span_limit != 0 && args[0].span_count != 0 &&
                !args[0].span_local && !args[0].span_ref && !args[0].rva_field &&
                is_memory_marshal_get_ref(table_, id) &&
                table_.type(target.arguments.front()).element == 5) {
                Cell out{};
                out.span_limit = args[0].span_limit;
                out.span_count = args[0].span_count;
                out.span_ref = true;
                frame.stack.push_back(out);
                return;
            }
            if (!instance && args.size() == 2 && args[0].span_ref && args[0].span_limit != 0 &&
                args[0].span_count != 0 && !args[1].span_local && !args[1].span_ref &&
                !args[1].rva_field && target.arguments.size() == 1 &&
                table_.type(target.arguments.front()).element == 5) {
                const auto svc = bcl::net10::classify_service_at(table_.scope(),
                                                                 table_.method(caller).definition,
                                                                 target.definition);
                if (svc == bcl::net10::Service::AddBytesNativeInt ||
                    svc == bcl::net10::Service::AddBytesNativeUInt) {
                    const Id off_lim = args[1].span_offset_limit != 0
                        ? args[1].span_offset_limit
                        : (args[1].number.kind == FactKind::NativeUInt32 &&
                           args[1].number.bits < UINT32_MAX ? args[1].number.bits + 1u : 0u);
                    need(off_lim != 0 && off_lim <= args[0].span_count);
                    Cell out{};
                    out.span_limit = args[0].span_limit;
                    // Advance shrinks remaining guaranteed tail by maximum offset (off_lim - 1).
                    out.span_count = args[0].span_count - (off_lim - 1u);
                    out.span_ref = true;
                    frame.stack.push_back(out);
                    return;
                }
            }
            for (const auto& arg : args) {
                need(!arg.span_local && !arg.span_ref && !arg.rva_field);
            }
            if (receiver_element_) {
                need((target.flags & 0x10) && returns);
            }
            // The caller keeps every call and its side effects. No local or
            // argument address can escape this evaluation. Passing on an
            // incoming byref never tells us the contents of its pointee.
            if (!returns) return;
            if (allow_platform_sync_ && (target.flags & 0x10u) && args.size() == 1u &&
                target.arguments.empty() &&
                bcl::net10::is_empty_environment_variable_method(table_.scope(), target.definition)) {
                Cell out{};
                out.number = Fact{FactKind::Null};
                frame.stack.push_back(out);
                return;
            }
            const auto core = table_.scope().core_library();
            if (core && (target.flags & 0x10) && args.empty() && target.arguments.empty() &&
                target.definition.image == *core &&
                table_.scope().is_framework(target.definition.image) &&
                !spec_table([&] { return table_.initializer(target.owner); })) {
                if (const auto simd = fold_simd_type_property(table_, id, pointer_bytes_);
                    simd.kind != FactKind::Unknown) {
                    Cell out{};
                    out.number = simd;
                    frame.stack.push_back(out);
                    return;
                }
                if (table_.type(target.result).element == 2) {
                    const auto service = bcl::net10::classify_service(table_.scope(), target.definition);
                    if (service == bcl::net10::Service::X86IsSupported ||
                        service == bcl::net10::Service::VectorAcceleration) {
                        const bool enabled = service == bcl::net10::Service::X86IsSupported
                            ? bcl::net10::x86_intrinsics_supported
                            : bcl::net10::vector_accelerated;
                        Cell out{};
                        out.number = Fact{FactKind::I32, enabled ? 1u : 0u};
                        frame.stack.push_back(out);
                        return;
                    }
                }
            }
            const auto result = target.result;
            const bool returns_rva_span = is_rva_byte_span_type(result);
            Fact value{};
            Id sub_limit = 0, sub_count = 0;
            const auto saved = receiver_element_;
            receiver_element_ = 0;
            (void)visit(id, args, {}, depth + 1, returns_rva_span ? nullptr : &value,
                        returns_rva_span ? &sub_limit : nullptr,
                        returns_rva_span ? &sub_count : nullptr);
            receiver_element_ = saved;
            Cell out{};
            if (returns_rva_span) {
                out.span_limit = sub_limit;
                out.span_count = sub_count;
            } else {
                out.wide = is_wide_element(table_.type(result).element);
                out.number = immutable_value(table_, result, value);
            }
            frame.stack.push_back(out);
            return;
        }
        if (!depth && allocate && ins.il_offset == allocation_) {
            need(!frame.allocated && !aliases);
            frame.allocated = true;
            frame.fields = initial_;
            frame.stack.push_back({true});
            return;
        }
        Fact returned{};
        if (aliases) {
            need(!allocate);
            auto body = id;
            if (ins.code == Code::Callvirt && (target.flags & 0x40)) {
                need(instance && args.front().owner);
                body = types::resolve_virtual(table_, id, type_).method;
            }
            if (sequence_) sequence_->edges.emplace(caller, ins.il_offset, body);
            const auto result = visit(body, args, frame.fields, depth + 1, &returned);
            if (!scalar_type(table_, table_.method(body).result)) returned = {};
            // Only feed private snapshots into calls whose receiver is
            // the same object on all visits and whose scalar state agrees.
            if (!depth && instance) {
                record(ins.il_offset, args.front().owner && frame.fields == result
                    ? frame.fields : Snapshot{});
            }
            frame.fields = result;
        } else {
            if (!allocate) {
                unresolved_.emplace(caller, ins.il_offset);
                other_targets_.insert(id);
                if (depth && (target.flags & 0x10) && ins.code == Code::Call && !args.empty()) {
                    charge(args.size());
                    rows_[id].emplace_back(args);
                    outside_.emplace(caller, ins.il_offset, id);
                }
            }
            if (!depth && instance) record(ins.il_offset, {});
        }
        if (sequence_ && !allocate) observe(sequence_->results, caller, id, returned);
        if (allocate || returns) frame.stack.push_back({false, false, false, returned});
    }

    void field(MethodId id, const il::Decoded& ins, Frame& frame, Row& row) {
        const bool store = ins.code == Code::Stfld;
        const auto value = store ? frame.other() : Fact{};
        const auto receiver = frame.pop();
        need(!receiver.value_address);
        Fact result{};
        if (immutable_) {
            need(!store);
            const auto text = receiver.number;
            if ((text.kind == FactKind::StringLiteral || text.kind == FactKind::NonEmptyString) &&
                bcl::CoreBootstrap::string_field(
                    table_, spec_table([&] { return table_.bind_field(id, ins.operand); })) ==
                    bcl::StringField::Length) {
                result = text.kind == FactKind::StringLiteral
                    ? Fact{FactKind::I32, text.bits} : Fact{FactKind::I32AtLeast, 1};
            }
        }
        if (receiver.owner) {
            const auto key = spec_table([&] { return table_.bind_field(id, ins.operand); });
            const auto& field = table_.field(key);
            need(field.owner == type_ && !(field.flags & 0x10));
            const bool vector = table_.type(field.value).element == 0x1d;
            if (vector || scalar_type(table_, field.value)) {
                const auto kind = vector ? FactKind::Array : FactKind::I32;
                if (store) {
                    if (value.kind == kind && (!vector ||
                        value.element_type == table_.type(field.value).arguments.front())) frame.fields[key] = value.bits;
                    else frame.fields.erase(key);
                } else if (auto match = frame.fields.find(key); match != frame.fields.end()) {
                    result = {kind, match->second};
                    if (vector) result.element_type = table_.type(field.value).arguments.front();
                }
            }
        }
        if (sequence_ && !store) {
            const auto key = spec_table([&] { return table_.bind_field(id, ins.operand); });
            observe(sequence_->loads, id, key, result, true);
            row.read(key, result);
        }
        if (!store) frame.stack.push_back({false, false, false, result});
    }

    static std::optional<bool> branch(Code code, Frame& frame) {
        if (code == Code::Br) return true;
        const auto rhs = frame.other();
        if (code == Code::Brtrue || code == Code::Brfalse) {
            return il::branch_taken(code == Code::Brtrue ? ir::Op::Brtrue : ir::Op::Brfalse, rhs);
        }
        const auto lhs = frame.other();
        switch (code) {
        case Code::Beq: return il::branch_taken(ir::Op::Beq, lhs, rhs);
        case Code::BneUn: return il::branch_taken(ir::Op::BneUn, lhs, rhs);
        case Code::Bge: return il::branch_taken(ir::Op::Bge, lhs, rhs);
        case Code::Bgt: return il::branch_taken(ir::Op::Bgt, lhs, rhs);
        case Code::Ble: return il::branch_taken(lhs.kind == FactKind::NativeUInt32
            ? ir::Op::Ble64 : ir::Op::Ble, lhs, rhs);
        case Code::Blt: return il::branch_taken(ir::Op::Blt, lhs, rhs);
        case Code::BgeUn: return il::branch_taken(ir::Op::BgeUn, lhs, rhs);
        case Code::BgtUn: return il::branch_taken(ir::Op::BgtUn, lhs, rhs);
        case Code::BleUn: return il::branch_taken(ir::Op::BleUn, lhs, rhs);
        case Code::BltUn: return il::branch_taken(ir::Op::BltUn, lhs, rhs);
        default: throw Unproven{};
        }
    }

    Snapshot visit(MethodId id, const std::vector<Cell>& args, Snapshot initial, Id depth,
                   Fact* returned = nullptr, Id* returned_span_limit = nullptr,
                   Id* returned_span_count = nullptr) {
        need(depth < 16 && std::find(active_.begin(), active_.end(), id) == active_.end());
        active_.push_back(id);
        if (sequence_ && depth) sequence_->bodies.insert(id);
        std::vector<bool> protected_pc;
        const auto code = summary_il(table_, id, immutable_ ? &protected_pc : nullptr);
        need(!code.empty());
        charge(code.size());
        const auto locals = spec_table([&] { return table_.locals(id); });
        need(locals.size() <= 64);
        const auto returns = table_.type(table_.method(id).result).element != 1;
        std::vector<Frame> work(1);
        work.back().fields = std::move(initial);
        work.back().args = args;
        work.back().locals.resize(locals.size());
        if (immutable_) {
            for (std::size_t i = 0; i < locals.size(); ++i) {
                work.back().locals[i].wide = is_wide_element(table_.type(locals[i]).element);
            }
        }
        std::optional<Snapshot> outcome;
        Row row(args);
        while (!work.empty()) {
            auto frame = std::move(work.back());
            work.pop_back();
            for (;;) {
                charge(1);
                need(frame.pc < code.size() && frame.stack.size() <= 64);
                need(protected_pc.empty() || !protected_pc[frame.pc]);
                const auto& ins = code[frame.pc++];
                const auto k = ins.operand;
                if (!depth && ins.il_offset == handoff_) {
                    // Every terminal transfer must supply the very allocation
                    // we tracked, with no duplicate alias or pending address.
                    need(ins.code == Code::Call && frame.allocated && !frame.stack.empty());
                    const auto& target = table_.method(spec_table([&] { return table_.bind_method(id, k); }));
                    need((target.flags & 0x10) && target.parameters.size() == frame.stack.size());
                    while (frame.stack.size() > 1) frame.other();
                    need(frame.pop().owner);
                    if (!outcome) outcome = frame.fields;
                    else intersect(*outcome, frame.fields);
                    break;
                }
                if (ins.code == Code::Throw) {
                    frame.other();
                    break;
                }
                if (ins.code == Code::Ret) {
                    need(depth || handoff_ == UINT32_MAX);
                    if (returns) {
                        if (returned_span_limit && returned_span_count) {
                            const auto cell = frame.pop();
                            need(!cell.owner && !cell.local_address && !cell.value_address &&
                                 !cell.span_local && !cell.span_ref && !cell.rva_field);
                            if (!outcome) {
                                *returned_span_limit = cell.span_limit;
                                *returned_span_count = cell.span_count;
                            } else if (*returned_span_limit && cell.span_limit) {
                                *returned_span_limit = (std::max)(*returned_span_limit, cell.span_limit);
                                *returned_span_count = (std::min)(*returned_span_count, cell.span_count);
                            } else {
                                *returned_span_limit = 0;
                                *returned_span_count = 0;
                            }
                        } else {
                            const auto value = frame.other();
                            if (returned) {
                                if (!outcome) {
                                    *returned = value;
                                } else if (!(value == *returned)) {
                                    *returned = immutable_ ? join_immutable_return(*returned, value) : Fact{};
                                }
                            }
                        }
                    }
                    need(frame.stack.empty());
                    if (!outcome) outcome = frame.fields;
                    else intersect(*outcome, frame.fields);
                    break;
                }
                if (ins.code >= Code::Br && ins.code <= Code::BltUn) {
                    const auto decision = branch(ins.code, frame);
                    if (decision == false) continue;
                    const auto at = std::lower_bound(code.begin(), code.end(), k,
                        [](const auto& item, Id offset) { return item.il_offset < offset; });
                    need(at != code.end() && at->il_offset == k);
                    if (!decision) {
                        need(work.size() < 32 && k > ins.il_offset);
                        charge(frame.args.size() + frame.locals.size() + frame.stack.size() + frame.fields.size());
                        work.push_back(frame);
                    }
                    frame.pc = static_cast<Id>(at - code.begin());
                    continue;
                }
                switch (ins.code) {
                case Code::Nop: break;
                case Code::Ldarg:
                    need(k < frame.args.size());
                    frame.stack.push_back(frame.args[k]);
                    break;
                case Code::Starg: {
                    need(immutable_ && k < frame.args.size());
                    auto value = frame.pop();
                    need(!value.owner && !value.local_address && !value.value_address &&
                         !value.span_local && !value.span_ref && !value.rva_field);
                    const auto& method = table_.method(id);
                    const Id recv = (method.flags & 0x10u) ? 0u : 1u;
                    need(k >= recv && k - recv < method.parameters.size());
                    const auto ptype = method.parameters[k - recv];
                    value.wide = is_wide_element(table_.type(ptype).element);
                    value.number = immutable_value(table_, ptype, value.number);
                    frame.args[k] = value;
                    break;
                }
                case Code::Ldloc:
                    need(k < locals.size());
                    frame.stack.push_back(frame.locals[k]);
                    break;
                case Code::Stloc: {
                    need(k < locals.size());
                    auto value = frame.pop();
                    need(!value.local_address && !value.value_address &&
                         !value.span_local && !value.span_ref && !value.rva_field);
                    if (immutable_) {
                        for (const auto& pending : frame.stack) {
                            need(!pending.span_local || pending.span_local_slot != k);
                        }
                        if (is_rva_byte_span_type(locals[k])) {
                            value.number = {};
                            value.wide = false;
                        } else {
                            value.span_limit = 0;
                            value.span_count = 0;
                            value.wide = is_wide_element(table_.type(locals[k]).element);
                            value.number = immutable_value(table_, locals[k], value.number);
                        }
                    } else if (!scalar_type(table_, locals[k]) &&
                        !(table_.type(locals[k]).element == 0x1d &&
                          value.number.kind == FactKind::Array)) {
                        value.number = {};
                    }
                    frame.locals[k] = value;
                    break;
                }
                case Code::Ldloca:
                    if (immutable_) {
                        need(k < locals.size() && is_rva_byte_span_type(locals[k]) &&
                             frame.locals[k].span_limit != 0);
                        Cell out{};
                        out.span_limit = frame.locals[k].span_limit;
                        out.span_count = frame.locals[k].span_count;
                        out.span_local_slot = k;
                        out.span_local = true;
                        frame.stack.push_back(out);
                    } else {
                        need(k < locals.size() && table_.is_value_type(locals[k]) &&
                             !scalar_type(table_, locals[k]) && !frame.locals[k].owner);
                        frame.stack.push_back({false, true, false});
                    }
                    break;
                case Code::Ldsflda: {
                    need(immutable_ && (k >> 24) == 4u);
                    const auto fid = spec_table([&] { return table_.bind_field(id, k); });
                    need((table_.field(fid).flags & 0xfff8u) == 0x0130u);
                    Cell out{};
                    out.rva_field = fid;
                    frame.stack.push_back(out);
                    break;
                }
                case Code::Ldtoken: {
                    need(immutable_ && (k >> 24) == 4u);
                    const auto fid = spec_table([&] { return table_.bind_field(id, k); });
                    need((table_.field(fid).flags & 0xfff8u) == 0x0130u);
                    Cell out{};
                    out.rva_field = fid;
                    frame.stack.push_back(out);
                    break;
                }
                case Code::Initobj: need(frame.pop().local_address); break;
                case Code::LdcI4: frame.stack.push_back({false, false, false, {FactKind::I32, k}}); break;
                case Code::LdcI8: {
                    need(immutable_);
                    Cell out{};
                    out.wide = true;
                    frame.stack.push_back(out);
                    break;
                }
                case Code::Ldnull: case Code::Ldsfld: case Code::Ldstr: {
                    Fact value{};
                    if (immutable_) {
                        if (ins.code == Code::Ldstr) {
                            const auto image = table_.method(id).definition.image;
                            const auto bytes = metadata::string_literal(table_.scope().image(image), k);
                            value = {FactKind::StringLiteral, static_cast<Id>(bytes.size / 2)};
                        } else if (ins.code == Code::Ldnull ||
                                   bcl::net10::configuration_null(
                                       table_, spec_table([&] { return table_.bind_field(id, k); }))) {
                            value = {FactKind::Null};
                        }
                    }
                    frame.stack.push_back({false, false, false, value});
                    break;
                }
                case Code::LdindI1: case Code::LdindU1:
                case Code::LdindI2: case Code::LdindU2:
                case Code::LdindI4: case Code::LdindU4: {
                    need(immutable_);
                    const auto addr = frame.pop();
                    if (ins.code == Code::LdindU1 && !receiver_element_ &&
                        addr.span_ref && addr.span_limit != 0) {
                        frame.stack.push_back({false, false, false, {FactKind::BelowUnsigned, addr.span_limit}});
                        break;
                    }
                    need(receiver_element_ != 0 && addr.value_address);
                    const bool match =
                        (ins.code == Code::LdindI1 && receiver_element_ == 4) ||
                        (ins.code == Code::LdindU1 && (receiver_element_ == 2 || receiver_element_ == 5)) ||
                        (ins.code == Code::LdindI2 && receiver_element_ == 6) ||
                        (ins.code == Code::LdindU2 && (receiver_element_ == 3 || receiver_element_ == 7)) ||
                        ((ins.code == Code::LdindI4 || ins.code == Code::LdindU4) &&
                         (receiver_element_ == 8 || receiver_element_ == 9));
                    need(match);
                    frame.stack.push_back({false, false, false, addr.number});
                    break;
                }
                case Code::StindI1:
                    need(immutable_ && !receiver_element_);
                    frame.other();
                    frame.other();
                    break;
                case Code::Isinst: {
                    need(immutable_);
                    const auto value = frame.other();
                    frame.stack.push_back({false, false, false, value.kind == FactKind::Null ? value : Fact{}});
                    break;
                }
                case Code::Ceq: case Code::Cgt: case Code::CgtUn: case Code::Clt: case Code::CltUn: {
                    need(immutable_);
                    const auto rhs = frame.pop();
                    const auto lhs = frame.pop();
                    need(!lhs.owner && !lhs.local_address && !lhs.value_address && !lhs.span_local &&
                         !lhs.span_ref && !lhs.rva_field && !rhs.owner && !rhs.local_address &&
                         !rhs.value_address && !rhs.span_local && !rhs.span_ref && !rhs.rva_field);
                    if (lhs.wide || rhs.wide) {
                        frame.stack.emplace_back();
                        break;
                    }
                    const auto op = ins.code == Code::Ceq ? ir::Op::Beq :
                        ins.code == Code::Cgt ? ir::Op::Bgt : ins.code == Code::CgtUn ? ir::Op::BgtUn :
                        ins.code == Code::Clt ? ir::Op::Blt : ir::Op::BltUn;
                    auto result = il::branch_taken(op, lhs.number, rhs.number);
                    if (op == ir::Op::Beq && (lhs.number.kind == FactKind::Null || rhs.number.kind == FactKind::Null)) {
                        result = il::branch_taken(ir::Op::Brfalse,
                                                  lhs.number.kind == FactKind::Null ? rhs.number : lhs.number);
                    } else if (op == ir::Op::BgtUn && rhs.number.kind == FactKind::Null) {
                        result = il::branch_taken(ir::Op::Brtrue, lhs.number);
                    }
                    frame.stack.push_back({false, false, false, result ? Fact{FactKind::I32, *result} : Fact{}});
                    break;
                }
                case Code::Ldlen: {
                    const auto length = il::fold_length(frame.other());
                    frame.stack.push_back({false, false, false, length});
                    break;
                }
                case Code::ConvI1: case Code::ConvU1: case Code::ConvI2: case Code::ConvU2: {
                    need(immutable_);
                    const auto op = ins.code == Code::ConvI1 ? ir::Op::ConvI1
                                  : ins.code == Code::ConvU1 ? ir::Op::ConvU1
                                  : ins.code == Code::ConvI2 ? ir::Op::ConvI2 : ir::Op::ConvU2;
                    const auto input = frame.pop();
                    need(!input.owner && !input.local_address && !input.value_address &&
                         !input.span_local && !input.span_ref && !input.rva_field);
                    frame.stack.push_back({false, false, false, input.wide ? Fact{} : il::fold(op, input.number)});
                    break;
                }
                case Code::ConvI: case Code::ConvU: {
                    need(immutable_);
                    const auto input = frame.pop();
                    need(!input.owner && !input.local_address && !input.value_address &&
                         !input.span_local && !input.span_ref && !input.rva_field);
                    Cell out{};
                    out.wide = true;
                    if (!input.wide) {
                        const auto op = ins.code == Code::ConvI ? ir::Op::ConvI : ir::Op::ConvU;
                        out.number = il::fold(op, input.number);
                        if (ir::valid_below_unsigned(input.number) &&
                            (ins.code == Code::ConvU || input.number.bits <= 0x80000000u)) {
                            out.span_offset_limit = input.number.bits;
                        } else if (input.number.kind == FactKind::I32 &&
                                   (ins.code == Code::ConvU || input.number.bits <= INT32_MAX) &&
                                   input.number.bits < UINT32_MAX) {
                            out.span_offset_limit = input.number.bits + 1u;
                        }
                    }
                    frame.stack.push_back(out);
                    break;
                }
                case Code::ConvI4: case Code::ConvU4: case Code::ConvU8: case Code::ConvI8: {
                    const bool to_wide = ins.code == Code::ConvU8 || ins.code == Code::ConvI8;
                    const auto op = !to_wide ? ir::Op::ConvI4
                                             : (ins.code == Code::ConvU8 ? ir::Op::ConvU : ir::Op::ConvI);
                    const auto input = frame.pop();
                    need(!input.owner && !input.local_address && !input.value_address &&
                         !input.span_local && !input.span_ref && !input.rva_field);
                    Cell out{};
                    out.wide = to_wide;
                    if (to_wide && input.wide) {
                        out.number = input.number;
                    } else if (!to_wide && input.wide) {
                        out.number = input.number.kind == FactKind::NativeUInt32
                            ? il::fold(ir::Op::ConvI4, input.number) : Fact{};
                    } else {
                        out.number = input.number.kind == FactKind::NativeUInt32 && op != ir::Op::ConvI4
                            ? Fact{} : il::fold(op, input.number);
                    }
                    frame.stack.push_back(out);
                    break;
                }
                case Code::Newarr: {
                    const auto length = frame.other();
                    Cell array;
                    if (length.kind == FactKind::I32 && length.bits <= INT32_MAX) {
                        array.number = {FactKind::Array, length.bits,
                                        spec_table([&] { return table_.bind_type(id, ins.operand); })};
                    }
                    frame.stack.push_back(array);
                    break;
                }
                case Code::Add: case Code::Sub: case Code::Mul:
                case Code::And: case Code::Or: case Code::Xor:
                case Code::ShrUn: case Code::RemUn: case Code::DivUn: {
                    need(immutable_ || ins.code == Code::Add || ins.code == Code::Sub || ins.code == Code::Mul);
                    const auto rhs = frame.pop();
                    const auto lhs = frame.pop();
                    need(!lhs.owner && !lhs.local_address && !lhs.value_address && !lhs.span_local &&
                         !lhs.span_ref && !lhs.rva_field && !rhs.owner && !rhs.local_address &&
                         !rhs.value_address && !rhs.span_local && !rhs.span_ref && !rhs.rva_field);
                    Cell out{};
                    if (lhs.wide || (rhs.wide && ins.code != Code::ShrUn)) {
                        out.wide = true;
                    } else if (ins.code == Code::RemUn || ins.code == Code::DivUn) {
                        out.number = fold_unsigned_numeric(ins.code, lhs.number, rhs.number);
                    } else {
                        const auto op = ins.code == Code::Add ? ir::Op::Add
                                      : ins.code == Code::Sub ? ir::Op::Sub
                                      : ins.code == Code::Mul ? ir::Op::Mul
                                      : ins.code == Code::And ? ir::Op::And
                                      : ins.code == Code::Or ? ir::Op::Or
                                      : ins.code == Code::Xor ? ir::Op::Xor : ir::Op::ShrUn;
                        out.number = il::fold(op, lhs.number, rhs.number);
                    }
                    frame.stack.push_back(out);
                    break;
                }
                case Code::Neg: case Code::Not: {
                    need(immutable_);
                    const auto op = ins.code == Code::Neg ? ir::Op::Neg : ir::Op::Not;
                    const auto input = frame.pop();
                    need(!input.owner && !input.local_address && !input.value_address &&
                         !input.span_local && !input.span_ref && !input.rva_field);
                    Cell out{};
                    out.wide = input.wide;
                    if (!input.wide) out.number = il::fold(op, input.number);
                    frame.stack.push_back(out);
                    break;
                }
                case Code::Ldelem: case Code::LdelemRef: case Code::LdelemI4:
                    frame.other(); frame.other(); frame.stack.emplace_back();
                    break;
                case Code::Stelem: case Code::StelemRef: case Code::StelemI4:
                    frame.other(); frame.other(); frame.other();
                    break;
                case Code::Dup: need(!frame.stack.empty()); frame.stack.push_back(frame.stack.back()); break;
                case Code::Pop: frame.pop(); break;
                case Code::Ldfld: case Code::Stfld: field(id, ins, frame, row); break;
                case Code::Newobj: case Code::Call: case Code::Callvirt: call(id, ins, frame, depth); break;
                default: throw Unproven{};
                }
            }
        }
        need(outcome.has_value());
        if (depth && !immutable_) rows_[id].push_back(std::move(row));
        active_.pop_back();
        return std::move(*outcome);
    }
};

}  // namespace

Fact FieldFacts::normal_result(MethodId id, const Fact* arguments, Id count) {
    try {
        if (!result_work_) return {};
        if (count == 0) {
            if (const auto simd = fold_simd_type_property(table_, id, pointer_bytes_);
                simd.kind != FactKind::Unknown) {
                return simd;
            }
        }
        if (allow_platform_sync_ && count == 1 &&
            bcl::net10::is_empty_environment_variable_method(table_.scope(),
                                                             table_.method(id).definition)) {
            return Fact{FactKind::Null};
        }
        NormalFields analysis(table_, UINT32_MAX, 0, {}, result_work_, pointer_bytes_,
                              allow_platform_sync_);
        return analysis.normal(id, arguments, count);
    } catch (const Unproven&) {
        return {};
    } catch (const Failure& failure) {
        if (!speculative_failure(failure.code)) throw;
        return {};
    }
}

Fact FieldFacts::fold_call(MethodId caller, const std::vector<Fact>& caller_inputs,
                           const ir::ManagedBinding& binding, const Fact* arguments, Id count) {
    try {
        if (!result_work_ || binding.service || !binding.symbol || binding.host_callback ||
            binding.delegate || binding.constructor || (!arguments && count)) {
            return {};
        }
        const auto& declared = table_.method(binding.symbol);
        if (declared.flags & 0x10) {
            if (count != declared.parameters.size()) return {};
            if (count == 0) {
                if (const auto simd = fold_simd_type_property(table_, binding.symbol, pointer_bytes_);
                    simd.kind != FactKind::Unknown) {
                    return simd;
                }
            }
            return normal_result(binding.symbol, arguments, count);
        }
        types::TypeId receiver_type = 0;
        MethodId target_id = 0;
        if (binding.constrained_type) {
            if (!table_.is_value_type(binding.constrained_type)) return {};
            const auto resolved = types::resolve_virtual(table_, binding.symbol,
                                                         binding.constrained_type,
                                                         binding.constrained_type);
            if (resolved.receiver != types::ReceiverAction::BorrowValue) return {};
            target_id = resolved.method;
            receiver_type = binding.constrained_type;
        } else if (binding.owner.kind == Kind::Value && binding.owner.type &&
                   table_.is_value_type(binding.owner.type)) {
            target_id = binding.symbol;
            receiver_type = binding.owner.type;
        } else {
            return {};
        }
        const auto& target = table_.method(target_id);
        if ((target.flags & 0x10) || target.vararg || target.owner != receiver_type ||
            count != target.parameters.size() + 1 ||
            !small_scalar_element(table_.type(receiver_type).element)) {
            return {};
        }
        const auto receiver_fact = caller_byref_argument(table_, caller, caller_inputs, binding,
                                                         receiver_type, target.parameters.size(),
                                                         result_work_);
        if (!receiver_fact) return {};
        NormalFields analysis(table_, UINT32_MAX, 0, {}, result_work_, pointer_bytes_,
                              allow_platform_sync_);
        return analysis.normal_value_instance(target_id, receiver_type, *receiver_fact,
                                              arguments + 1, count - 1);
    } catch (const Unproven&) {
        return {};
    } catch (const Failure& failure) {
        if (!speculative_failure(failure.code)) throw;
        return {};
    }
}

FieldFacts::Getter FieldFacts::getter(MethodId id) {
    const auto [cached, first] = getters_.try_emplace(id);
    if (!first) return cached->second;
    if (!work_) return {};
    const auto& method = table_.method(id);
    if (!method.parameters.empty() || !table_.fixed_reference_method(id)) return {};
    const auto result_el = table_.type(method.result).element;
    if (result_el != 0x08 && result_el != 0x03 && result_el != 0x05 && result_el != 0x07) return {};
    const auto code = summary_il(table_, id);
    if (code.empty() || code.size() > 16 || code.size() > work_) return {};
    work_ -= static_cast<Index>(code.size());

    // Strip leading/interleaved Nop instructions; match pure single-field or ldlen getters.
    std::vector<il::Decoded> ops;
    ops.reserve(code.size());
    for (const auto& ins : code) {
        if (ins.code != Code::Nop) ops.push_back(ins);
    }
    const auto matches_tail = [&](std::size_t pos) -> bool {
        if (pos + 1 == ops.size() && ops[pos].code == Code::Ret) return true;
        // Unoptimized C# Debug getter: stloc k; [br.s next;] ldloc k; ret.
        if (pos + 3 == ops.size() && ops[pos].code == Code::Stloc &&
            ops[pos + 1].code == Code::Ldloc && ops[pos + 1].operand == ops[pos].operand &&
            ops[pos + 2].code == Code::Ret) {
            return true;
        }
        if (pos + 4 == ops.size() && ops[pos].code == Code::Stloc &&
            ops[pos + 1].code == Code::Br && ops[pos + 1].operand == ops[pos + 2].il_offset &&
            ops[pos + 2].code == Code::Ldloc && ops[pos + 2].operand == ops[pos].operand &&
            ops[pos + 3].code == Code::Ret) {
            return true;
        }
        return false;
    };
    if (ops.size() >= 3 && ops[0].code == Code::Ldarg && ops[0].operand == 0) {
        if (ops[1].code == Code::Ldfld && matches_tail(2)) {
            const auto field_id = table_.bind_field(id, ops[1].operand);
            const auto& f = table_.field(field_id);
            if (!(f.flags & 0x10)) {
                const auto el = table_.type(f.value).element;
                if (el == result_el) {
                    const bool imm = (f.flags & 0x20) != 0;
                    const bool is_str_len =
                        bcl::CoreBootstrap::string_field(table_, field_id) == bcl::StringField::Length;
                    const bool nonneg = (el != 0x08) || is_str_len;
                    const Index upper = is_str_len ? max_string_units : static_cast<Index>(INT32_MAX);
                    cached->second = {true, field_id, imm, nonneg, upper};
                }
            }
        } else if (ops.size() >= 4 && ops[1].code == Code::Ldlen &&
                   (ops[2].code == Code::ConvI4 || ops[2].code == Code::ConvU4) &&
                   result_el == 0x08 && matches_tail(3)) {
            cached->second = {true, 0, true, true, static_cast<Index>(INT32_MAX)};
        }
    }
    return cached->second;
}

FieldFacts::Index FieldFacts::rva_span_getter(MethodId id) {
    const auto [cached, first] = span_getters_.try_emplace(id, 0);
    if (!first) return cached->second;
    if (!work_) return 0;
    const auto& method = table_.method(id);
    if (!(method.flags & 0x10u) || !method.parameters.empty() || method.vararg ||
        !bcl::net10::read_only_span(table_, method.result)) {
        return 0;
    }
    const auto code = summary_il(table_, id);
    if (code.empty() || code.size() > 16 || code.size() > work_) return 0;
    work_ -= static_cast<Index>(code.size());

    std::vector<il::Decoded> ops;
    ops.reserve(code.size());
    for (const auto& ins : code) {
        if (ins.code != Code::Nop) ops.push_back(ins);
    }
    const auto matches_tail = [&](std::size_t pos) -> bool {
        if (pos + 1 == ops.size() && ops[pos].code == Code::Ret) return true;
        if (pos + 3 == ops.size() && ops[pos].code == Code::Stloc &&
            ops[pos + 1].code == Code::Ldloc && ops[pos + 1].operand == ops[pos].operand &&
            ops[pos + 2].code == Code::Ret) {
            return true;
        }
        if (pos + 4 == ops.size() && ops[pos].code == Code::Stloc &&
            ops[pos + 1].code == Code::Br && ops[pos + 1].operand == ops[pos + 2].il_offset &&
            ops[pos + 2].code == Code::Ldloc && ops[pos + 2].operand == ops[pos].operand &&
            ops[pos + 3].code == Code::Ret) {
            return true;
        }
        return false;
    };
    const auto elem = table_.type(method.result).arguments.front();
    if (ops.size() >= 4 && ops[0].code == Code::Ldsflda && (ops[0].operand >> 24) == 4u &&
        ops[1].code == Code::LdcI4 && ops[1].operand <= INT32_MAX &&
        ops[2].code == Code::Newobj && matches_tail(3)) {
        const auto ctor = table_.bind_method(id, ops[2].operand);
        if (is_rva_ptr_span_ctor(table_, ctor) && table_.method(ctor).owner == method.result) {
            const auto fid = table_.bind_field(id, ops[0].operand);
            if (const auto info = rva_field_span(table_, fid, elem, work_)) {
                if (ops[1].operand <= info->count) {
                    cached->second = ops[1].operand + 1u;
                }
            }
        }
    } else if (ops.size() >= 3 && ops[0].code == Code::Ldtoken && (ops[0].operand >> 24) == 4u &&
               ops[1].code == Code::Call && matches_tail(2)) {
        const auto helper = table_.bind_method(id, ops[1].operand);
        if (is_create_span_method(table_, helper) && table_.method(helper).result == method.result) {
            const auto fid = table_.bind_field(id, ops[0].operand);
            if (const auto info = rva_field_span(table_, fid, elem, work_)) {
                cached->second = info->count + 1u;
            }
        }
    }
    return cached->second;
}

void FieldFacts::refine_span_lengths(MethodId caller, const std::vector<Fact>& caller_inputs,
                                     ir::CheckedMethod& checked) {
    const Index frame = checked.argument_count + checked.local_count;
    if (!checked.regions.empty() || checked.blocks.empty() || checked.instructions.empty() ||
        checked.blocks.size() > 256 || checked.instructions.size() > 4096 ||
        checked.slot_count > 512 || frame > checked.slot_count || !work_) {
        return;
    }
    std::map<MethodId, bool> ro_span_cache;
    const auto is_readonly_span_call = [&](const ir::ManagedSite& site) -> bool {
        if (site.op != ManagedOp::Call || site.binding.service || !site.binding.symbol ||
            site.binding.constructor || site.binding.writes_receiver ||
            site.binding.constrained_type || site.binding.delegate || site.binding.host_callback) {
            return false;
        }
        if (site.binding.owner.kind == Kind::Value &&
            is_any_span(table_, site.binding.owner.type)) {
            if (table_.method(site.binding.symbol).read_only_index || site.binding.readonly_receiver) {
                return true;
            }
            const auto [it, inserted] = ro_span_cache.try_emplace(site.binding.symbol, false);
            if (inserted) {
                it->second = readonly_span_receiver_il(table_, site.binding.symbol, work_);
            }
            return it->second;
        }
        return false;
    };
    const auto has_span_consumer = [&]() -> bool {
        for (const auto& site : checked.sites) {
            if (site.op != ManagedOp::Call || site.binding.service || !site.binding.symbol) continue;
            if (is_readonly_span_call(site)) return true;
            for (const auto& param : site.binding.parameters) {
                if (param.kind == Kind::Value && is_any_span(table_, param.type)) {
                    return true;
                }
            }
        }
        return false;
    };
    if (!has_span_consumer()) return;

    // Candidate frame slots must have declared type Span<T> or ReadOnlySpan<T>.
    std::vector<bool> safe_slot(frame, false);
    const auto& method = table_.method(caller);
    const Index receiver = (method.flags & 0x10u) ? 0u : 1u;
    for (Index a = 0; a < checked.argument_count; ++a) {
        types::TypeId t = 0;
        if (a < receiver) t = method.owner;
        else if (a - receiver < method.parameters.size()) t = method.parameters[a - receiver];
        if (t && is_any_span(table_, t)) safe_slot[a] = true;
    }
    for (Index l = 0; l < checked.local_count && l < checked.locals.size(); ++l) {
        if (checked.locals[l].kind == Kind::Value &&
            is_any_span(table_, checked.locals[l].type)) {
            safe_slot[checked.argument_count + l] = true;
        }
    }
    if (std::none_of(safe_slot.begin(), safe_slot.end(), [](bool v) { return v; })) return;

    std::vector<bool> scalar_exposed(frame, false);
    for (const auto& site : checked.sites) {
        if (site.op == ManagedOp::Address && site.source < frame) {
            scalar_exposed[site.source] = true;
        }
    }
    std::map<MethodId, types::FieldId> empty_getter_cache;
    const auto span_empty_field = [&](MethodId sym) -> types::FieldId {
        const auto [it, inserted] = empty_getter_cache.try_emplace(sym, 0);
        if (inserted) it->second = is_span_is_empty(table_, sym, work_);
        return it->second;
    };

    // Every Address (ldloca/ldarga) of a safe slot must stay in-block on the
    // evaluation stack and flow exclusively as the receiver of a read-only
    // ReadOnlySpan<T> method (get_Item / IsReadOnly) with no intervening read.
    for (const auto& blk : checked.blocks) {
        const Index end = blk.first + blk.count;
        if (end > checked.instructions.size()) return;
        for (Index idx = blk.first; idx < end; ++idx) {
            const auto& ins = checked.instructions[idx];
            if (ins.op != ir::Op::Managed || ins.y >= checked.sites.size()) continue;
            const auto& site = checked.sites[ins.y];
            if (site.op != ManagedOp::Address || site.source >= frame || !safe_slot[site.source]) continue;
            const Index slot = site.source;
            const Index addr_slot = site.destination;
            if (addr_slot < frame || addr_slot >= checked.slot_count) {
                safe_slot[slot] = false;
                continue;
            }
            bool consumed = false;
            for (Index j = idx + 1; j < end; ++j) {
                const auto& next = checked.instructions[j];
                if (next.op == ir::Op::Managed && next.y < checked.sites.size()) {
                    const auto& ns = checked.sites[next.y];
                    if (ns.op == ManagedOp::Copy || ns.op == ManagedOp::Address) {
                        if (ns.source == addr_slot || ns.destination == addr_slot ||
                            ns.destination == slot || (ns.op == ManagedOp::Address && ns.source == slot)) {
                            safe_slot[slot] = false;
                            break;
                        }
                        continue;
                    }
                    const bool reads_addr = ns.count > 0 && addr_slot >= ns.source &&
                                            addr_slot < ns.source + ns.count;
                    if (reads_addr) {
                        if (is_readonly_span_call(ns) && ns.source == addr_slot) {
                            consumed = true;
                        } else {
                            safe_slot[slot] = false;
                        }
                        break;
                    }
                    if (ns.result.kind != Kind::Void &&
                        (ns.destination == addr_slot || ns.destination == slot)) {
                        safe_slot[slot] = false;
                        break;
                    }
                    continue;
                }
                if (next.op == ir::Op::Nop) continue;
                // Any non-managed instruction touching addr_slot or overwriting slot disqualifies.
                bool touches = false;
                switch (next.op) {
                case ir::Op::ConstI32:
                case ir::Op::ConstI64:
                case ir::Op::ConstF32:
                case ir::Op::ConstF64:
                case ir::Op::LoadStatic:
                    touches = next.x == addr_slot || next.x == slot;
                    break;
                case ir::Op::StoreStatic:
                case ir::Op::Brtrue:
                case ir::Op::Brfalse:
                case ir::Op::Ret:
                    touches = next.x == addr_slot;
                    break;
                case ir::Op::Br:
                case ir::Op::RetVoid:
                    touches = false;
                    break;
                case ir::Op::Call:
                    touches = true;
                    break;
                case ir::Op::Move:
                case ir::Op::Move64:
                case ir::Op::Neg:
                case ir::Op::Not:
                case ir::Op::Neg64:
                case ir::Op::Not64:
                case ir::Op::NegF32:
                case ir::Op::NegF64:
                case ir::Op::ConvU1:
                case ir::Op::ConvI1:
                case ir::Op::ConvU2:
                case ir::Op::ConvI2:
                case ir::Op::ConvI:
                case ir::Op::ConvU:
                case ir::Op::ConvI4:
                case ir::Op::I32ToF32:
                case ir::Op::U32ToF32:
                case ir::Op::I64ToF32:
                case ir::Op::U64ToF32:
                case ir::Op::I32ToF64:
                case ir::Op::U32ToF64:
                case ir::Op::I64ToF64:
                case ir::Op::U64ToF64:
                case ir::Op::F32ToF64:
                case ir::Op::F64ToF32:
                case ir::Op::F32ToI8:
                case ir::Op::F32ToU8:
                case ir::Op::F32ToI16:
                case ir::Op::F32ToU16:
                case ir::Op::F32ToI32:
                case ir::Op::F32ToU32:
                case ir::Op::F32ToI64:
                case ir::Op::F32ToU64:
                case ir::Op::F64ToI8:
                case ir::Op::F64ToU8:
                case ir::Op::F64ToI16:
                case ir::Op::F64ToU16:
                case ir::Op::F64ToI32:
                case ir::Op::F64ToU32:
                case ir::Op::F64ToI64:
                case ir::Op::F64ToU64:
                    touches = next.x == addr_slot || next.y == addr_slot || next.x == slot;
                    break;
                default:
                    if ((next.op >= ir::Op::Beq && next.op <= ir::Op::BltUn) ||
                        (next.op >= ir::Op::Bge64 && next.op <= ir::Op::Blt64) ||
                        ir::floating_branch(next.op)) {
                        touches = next.x == addr_slot || next.y == addr_slot;
                    } else {
                        touches = next.x == addr_slot || next.y == addr_slot ||
                                  next.z == addr_slot || next.x == slot;
                    }
                    break;
                }
                if (touches) {
                    safe_slot[slot] = false;
                    break;
                }
            }
            if (!consumed) safe_slot[slot] = false;
        }
    }

    const auto num_blocks = static_cast<Index>(checked.blocks.size());
    std::vector<Index> ins_to_block(checked.instructions.size(), UINT32_MAX);
    for (Index b = 0; b < num_blocks; ++b) {
        if (!checked.blocks[b].count || checked.blocks[b].first >= checked.instructions.size()) return;
        ins_to_block[checked.blocks[b].first] = b;
    }
    const auto block_at_il = [&](Index il_offset) -> Index {
        for (Index b = 0; b < num_blocks; ++b) {
            if (checked.instructions[checked.blocks[b].first].il_offset == il_offset) return b;
        }
        return UINT32_MAX;
    };

    // Finite height-2 lattices per frame slot:
    // - len: 0 = unknown, count + 1 = exact SpanLength(count).
    // - nonempty_field: 0 = unknown, _length FieldId = proven _length != 0.
    // - empty_pred: boolean tracking safe_slot.IsEmpty() (possibly negated).
    struct EmptyPred {
        Index span_slot = UINT32_MAX;
        types::FieldId length_field = 0;
        bool negated = false;
        bool operator==(const EmptyPred& other) const noexcept {
            return span_slot == other.span_slot && length_field == other.length_field &&
                   negated == other.negated;
        }
    };
    struct SpanState {
        std::vector<Index> len;
        std::vector<types::FieldId> nonempty_field;
        std::vector<EmptyPred> empty_pred;
    };
    std::vector<SpanState> entries(num_blocks);
    std::vector<bool> reached(num_blocks, false);
    std::vector<bool> queued(num_blocks, false);
    std::deque<Index> queue;

    entries[0].len.assign(frame, 0);
    entries[0].nonempty_field.assign(frame, 0);
    entries[0].empty_pred.assign(frame, {});
    for (Index a = 0; a < checked.argument_count && a < caller_inputs.size(); ++a) {
        if (safe_slot[a] && caller_inputs[a].kind == FactKind::SpanLength &&
            caller_inputs[a].bits <= INT32_MAX) {
            entries[0].len[a] = caller_inputs[a].bits + 1u;
        }
    }
    reached[0] = true;
    queued[0] = true;
    queue.push_back(0);

    const auto run_block = [&](Index b, SpanState cur, bool annotate, auto&& on_edge) {
        const auto& blk = checked.blocks[b];
        const Index end = blk.first + blk.count;
        std::vector<Index> stack_len(checked.slot_count, 0);
        std::vector<types::FieldId> stack_nonempty(checked.slot_count, 0);
        std::vector<Index> stack_addr_slot(checked.slot_count, UINT32_MAX);
        std::vector<EmptyPred> stack_empty(checked.slot_count);
        std::vector<Index> stack_rva(checked.slot_count, 0);
        std::vector<Index> stack_const(checked.slot_count, 0);
        std::vector<bool> has_const(checked.slot_count, false);
        std::vector<bool> stack_local_alloc(checked.slot_count, false);

        const auto clear_stack = [&](Index s) {
            if (s < checked.slot_count) {
                stack_len[s] = 0;
                stack_nonempty[s] = 0;
                stack_addr_slot[s] = UINT32_MAX;
                stack_empty[s] = {};
                stack_rva[s] = 0;
                stack_const[s] = 0;
                has_const[s] = false;
                stack_local_alloc[s] = false;
            }
        };
        const auto kill_frame = [&](Index s) {
            if (s >= frame) return;
            cur.len[s] = 0;
            cur.nonempty_field[s] = 0;
            cur.empty_pred[s] = {};
            for (Index k = 0; k < frame; ++k) {
                if (cur.empty_pred[k].span_slot == s) cur.empty_pred[k] = {};
            }
            for (Index k = 0; k < checked.slot_count; ++k) {
                if (stack_empty[k].span_slot == s) stack_empty[k] = {};
            }
        };
        const auto read_empty = [&](Index s) -> EmptyPred {
            if (s < frame) return scalar_exposed[s] ? EmptyPred{} : cur.empty_pred[s];
            return s < checked.slot_count ? stack_empty[s] : EmptyPred{};
        };

        for (Index idx = blk.first; idx < end; ++idx) {
            const auto& ins = checked.instructions[idx];
            if (ins.op == ir::Op::Nop) continue;
            if (ins.op == ir::Op::ConstI32) {
                clear_stack(ins.x);
                if (ins.x < frame) kill_frame(ins.x);
                if (ins.x < checked.slot_count) {
                    stack_const[ins.x] = ins.y;
                    has_const[ins.x] = true;
                }
                continue;
            }
            if (ins.op == ir::Op::Move || ins.op == ir::Op::ConvU1) {
                const EmptyPred ep = read_empty(ins.y);
                const bool hc = ins.op == ir::Op::Move && ins.y < checked.slot_count && has_const[ins.y];
                const Index cv = hc ? stack_const[ins.y] : 0u;
                clear_stack(ins.x);
                if (ins.x < frame) {
                    kill_frame(ins.x);
                    if (!scalar_exposed[ins.x] && ep.length_field && ep.span_slot != ins.x) {
                        cur.empty_pred[ins.x] = ep;
                    }
                } else if (ins.x < checked.slot_count) {
                    stack_empty[ins.x] = ep;
                    if (hc) {
                        stack_const[ins.x] = cv;
                        has_const[ins.x] = true;
                    }
                }
                continue;
            }
            if (ins.op == ir::Op::Ceq) {
                EmptyPred res{};
                const EmptyPred py = read_empty(ins.y);
                const EmptyPred pz = read_empty(ins.z);
                if (py.length_field && ins.z < checked.slot_count && has_const[ins.z] &&
                    (stack_const[ins.z] == 0u || stack_const[ins.z] == 1u)) {
                    res = py;
                    if (stack_const[ins.z] == 0u) res.negated = !res.negated;
                } else if (pz.length_field && ins.y < checked.slot_count && has_const[ins.y] &&
                           (stack_const[ins.y] == 0u || stack_const[ins.y] == 1u)) {
                    res = pz;
                    if (stack_const[ins.y] == 0u) res.negated = !res.negated;
                }
                clear_stack(ins.x);
                if (ins.x < frame) {
                    kill_frame(ins.x);
                    if (!scalar_exposed[ins.x] && res.length_field && res.span_slot != ins.x) {
                        cur.empty_pred[ins.x] = res;
                    }
                } else if (ins.x < checked.slot_count) {
                    stack_empty[ins.x] = res;
                }
                continue;
            }
            if (ins.op != ir::Op::Managed || ins.y >= checked.sites.size()) {
                if (ins.op < ir::Op::Br || ins.op > ir::Op::BltUn) {
                    if (ins.op < ir::Op::Bge64 || ins.op > ir::Op::Blt64) {
                        if (!ir::floating_branch(ins.op) && ins.op != ir::Op::Ret &&
                            ins.op != ir::Op::RetVoid) {
                            clear_stack(ins.x);
                            if (ins.x < frame) kill_frame(ins.x);
                        }
                    }
                }
                continue;
            }
            auto& site = checked.sites[ins.y];
            switch (site.op) {
            case ManagedOp::Copy:
                if (site.source < frame && site.destination >= frame) {
                    clear_stack(site.destination);
                    if (safe_slot[site.source] && site.destination < checked.slot_count) {
                        stack_len[site.destination] = cur.len[site.source];
                        stack_nonempty[site.destination] = cur.nonempty_field[site.source];
                    }
                } else if (site.destination < frame && site.source >= frame) {
                    const Index vl = (safe_slot[site.destination] && site.source < checked.slot_count)
                        ? stack_len[site.source] : 0u;
                    const types::FieldId vn = (safe_slot[site.destination] && site.source < checked.slot_count)
                        ? stack_nonempty[site.source] : 0u;
                    kill_frame(site.destination);
                    cur.len[site.destination] = vl;
                    cur.nonempty_field[site.destination] = vn;
                    clear_stack(site.source);
                } else if (site.source >= frame && site.destination >= frame) {
                    const Index vl = site.source < checked.slot_count ? stack_len[site.source] : 0u;
                    const types::FieldId vn = site.source < checked.slot_count ? stack_nonempty[site.source] : 0u;
                    clear_stack(site.destination);
                    if (site.destination < checked.slot_count) {
                        stack_len[site.destination] = vl;
                        stack_nonempty[site.destination] = vn;
                    }
                } else if (site.destination < frame) {
                    kill_frame(site.destination);
                }
                break;
            case ManagedOp::Address:
                clear_stack(site.destination);
                if (site.source < frame && safe_slot[site.source] &&
                    site.destination < checked.slot_count) {
                    stack_len[site.destination] = cur.len[site.source];
                    stack_nonempty[site.destination] = cur.nonempty_field[site.source];
                    stack_addr_slot[site.destination] = site.source;
                }
                break;
            case ManagedOp::LocalAlloc:
                for (Index c = 0; c < site.count; ++c) clear_stack(site.source + c);
                if (site.result.kind != Kind::Void && site.destination < checked.slot_count) {
                    clear_stack(site.destination);
                    if (site.destination < frame) kill_frame(site.destination);
                    else stack_local_alloc[site.destination] = true;
                }
                break;
            case ManagedOp::NewObject: {
                Index produced = 0;
                bool have_len = false;
                Index len = 0;
                if (!site.binding.service && site.count == 2) {
                    if (site.source + 1 < checked.slot_count &&
                        has_const[site.source + 1] && stack_const[site.source + 1] <= INT32_MAX) {
                        have_len = true;
                        len = stack_const[site.source + 1];
                    } else if (site.input_facts.size() == 2 &&
                               site.input_facts[1].kind == FactKind::I32 &&
                               site.input_facts[1].bits <= INT32_MAX) {
                        have_len = true;
                        len = site.input_facts[1].bits;
                    }
                }
                if (have_len && site.source < checked.slot_count) {
                    if (stack_rva[site.source] != 0 &&
                        is_rva_ptr_span_ctor(table_, site.binding.symbol, false)) {
                        const auto elem = table_.type(table_.method(site.binding.symbol).owner).arguments.front();
                        if (const auto info = rva_field_span(table_, stack_rva[site.source], elem, work_)) {
                            if (len <= info->count) {
                                produced = len + 1u;
                            }
                        }
                    } else if (stack_local_alloc[site.source] &&
                               is_rva_ptr_span_ctor(table_, site.binding.symbol, true)) {
                        produced = len + 1u;
                    } else if (is_span_byref_len_ctor(table_, site.binding.symbol, work_)) {
                        produced = len + 1u;
                    }
                }
                for (Index c = 0; c < site.count; ++c) clear_stack(site.source + c);
                if (site.result.kind != Kind::Void && site.destination < checked.slot_count) {
                    clear_stack(site.destination);
                    if (site.destination < frame) kill_frame(site.destination);
                    else stack_len[site.destination] = produced;
                }
                break;
            }
            case ManagedOp::Call:
            case ManagedOp::CallVirt: {
                if (site.binding.service == static_cast<Index>(bcl::net10::Service::RvaFieldAddress)) {
                    clear_stack(site.destination);
                    if (site.destination < frame) kill_frame(site.destination);
                    else if (site.destination < checked.slot_count) stack_rva[site.destination] = site.binding.symbol;
                    break;
                }
                if (annotate && site.op == ManagedOp::Call && !site.binding.service &&
                    site.input_facts.size() == site.count) {
                    if (is_readonly_span_call(site) && site.count >= 1 &&
                        site.source < checked.slot_count) {
                        if (stack_len[site.source] > 0) {
                            auto& rf = site.input_facts[0];
                            if (rf.kind == FactKind::Unknown ||
                                (rf.kind == FactKind::NonNull && !rf.order_key && !rf.length_key)) {
                                rf = {FactKind::SpanLength, stack_len[site.source] - 1u};
                            }
                        } else if (stack_nonempty[site.source] != 0 && site.count == 2 &&
                                   site.binding.parameters.size() == 1 &&
                                   site.binding.parameters[0].kind == Kind::I32) {
                            const bool arg1_zero =
                                (site.source + 1 < checked.slot_count && has_const[site.source + 1] &&
                                 stack_const[site.source + 1] == 0u) ||
                                (site.input_facts[1].kind == FactKind::I32 &&
                                 site.input_facts[1].bits == 0u);
                            auto& rf = site.input_facts[0];
                            auto& idx_f = site.input_facts[1];
                            if (arg1_zero && !idx_f.order_key && !idx_f.length_key &&
                                (rf.kind == FactKind::Unknown ||
                                 (rf.kind == FactKind::NonNull && !rf.bits && !rf.order_key && !rf.length_key))) {
                                rf = {FactKind::NonNull, stack_nonempty[site.source], 0, 0, 0, 2};
                                idx_f = {FactKind::I32, 0, 0, 0, 0, 1};
                            }
                        }
                    }
                    const Index recv = site.binding.owner.kind != Kind::Void ? 1u : 0u;
                    for (Index p = 0; p < site.binding.parameters.size(); ++p) {
                        const auto& param = site.binding.parameters[p];
                        const Index arg_idx = recv + p;
                        if (param.kind == Kind::Value && is_any_span(table_, param.type) &&
                            arg_idx < site.input_facts.size() &&
                            site.source + arg_idx < checked.slot_count &&
                            stack_len[site.source + arg_idx] > 0 &&
                            site.input_facts[arg_idx].kind == FactKind::Unknown) {
                            site.input_facts[arg_idx] = {FactKind::SpanLength,
                                                         stack_len[site.source + arg_idx] - 1u};
                        }
                    }
                }
                Index produced = 0;
                EmptyPred produced_empty{};
                if (site.op == ManagedOp::Call && !site.binding.service && site.binding.symbol) {
                    if (is_create_span_method(table_, site.binding.symbol) &&
                        site.count == 1 && site.binding.parameters.size() == 1 &&
                        site.binding.parameters[0].kind == Kind::I32 &&
                        idx > blk.first &&
                        checked.instructions[idx - 1].op == ir::Op::ConstI32 &&
                        checked.instructions[idx - 1].x == site.source) {
                        const auto fid = checked.instructions[idx - 1].y;
                        const auto elem = table_.method(site.binding.symbol).arguments.front();
                        if (const auto info = rva_field_span(table_, fid, elem, work_)) {
                            produced = info->count + 1u;
                        }
                    } else if (site.count == 0 && site.result.kind == Kind::Value &&
                               bcl::net10::read_only_span(table_, site.result.type)) {
                        produced = rva_span_getter(site.binding.symbol);
                    } else if (site.count == 1 && site.result.kind == Kind::I32 &&
                               site.source < checked.slot_count &&
                               stack_addr_slot[site.source] < frame &&
                               safe_slot[stack_addr_slot[site.source]] &&
                               is_readonly_span_call(site)) {
                        if (const auto lf = span_empty_field(site.binding.symbol)) {
                            produced_empty = {stack_addr_slot[site.source], lf, false};
                        }
                    }
                }
                for (Index c = 0; c < site.count; ++c) clear_stack(site.source + c);
                if (site.result.kind != Kind::Void && site.destination < checked.slot_count) {
                    clear_stack(site.destination);
                    if (site.destination < frame) {
                        kill_frame(site.destination);
                        if (!scalar_exposed[site.destination] && produced_empty.length_field &&
                            produced_empty.span_slot != site.destination) {
                            cur.empty_pred[site.destination] = produced_empty;
                        }
                    } else {
                        stack_len[site.destination] = produced;
                        stack_empty[site.destination] = produced_empty;
                    }
                }
                break;
            }
            default:
                for (Index c = 0; c < site.count; ++c) {
                    if (site.source + c >= frame) clear_stack(site.source + c);
                }
                if (site.result.kind != Kind::Void) {
                    clear_stack(site.destination);
                    if (site.destination < frame) kill_frame(site.destination);
                }
                break;
            }
        }

        if (annotate) return;
        const auto& last = checked.instructions[end - 1];
        const auto target_of = [&](Index ins_index) -> Index {
            return ins_index < ins_to_block.size() ? ins_to_block[ins_index] : UINT32_MAX;
        };
        if (last.op == ir::Op::Br) {
            on_edge(target_of(last.z), cur);
            return;
        }
        if (last.op == ir::Op::Ret || last.op == ir::Op::RetVoid) return;
        if (last.op == ir::Op::Managed && last.y < checked.sites.size()) {
            const auto& site = checked.sites[last.y];
            if (site.op == ManagedOp::Return || site.op == ManagedOp::Throw ||
                site.op == ManagedOp::Rethrow ||
                ((site.op == ManagedOp::Call || site.op == ManagedOp::CallVirt) &&
                 site.binding.transfer != ir::CallTransfer::Normal)) {
                return;
            }
            if (site.op == ManagedOp::Switch) {
                if (site.switch_selector < site.switch_targets.size()) {
                    on_edge(block_at_il(site.switch_targets[static_cast<std::size_t>(site.switch_selector)]), cur);
                    return;
                }
                for (const auto t_il : site.switch_targets) on_edge(block_at_il(t_il), cur);
                if (b + 1 < num_blocks) on_edge(b + 1, cur);
                return;
            }
            if (b + 1 < num_blocks) on_edge(b + 1, cur);
            return;
        }
        if (last.op == ir::Op::Brtrue || last.op == ir::Op::Brfalse) {
            SpanState taken = cur;
            SpanState fall = cur;
            const EmptyPred p = read_empty(last.x);
            if (p.length_field != 0 && p.span_slot < frame && safe_slot[p.span_slot]) {
                const bool on_taken = (last.op == ir::Op::Brfalse) ? !p.negated : p.negated;
                (on_taken ? taken : fall).nonempty_field[p.span_slot] = p.length_field;
            }
            on_edge(target_of(last.z), taken);
            if (b + 1 < num_blocks) on_edge(b + 1, fall);
            return;
        }
        if ((last.op >= ir::Op::Beq && last.op <= ir::Op::BltUn) ||
            (last.op >= ir::Op::Bge64 && last.op <= ir::Op::Blt64) ||
            ir::floating_branch(last.op)) {
            on_edge(target_of(last.z), cur);
            if (b + 1 < num_blocks) on_edge(b + 1, cur);
            return;
        }
        if (b + 1 < num_blocks) on_edge(b + 1, cur);
    };

    Index budget = 1u << 15;
    while (!queue.empty()) {
        const Index b = queue.front();
        queue.pop_front();
        queued[b] = false;
        const Index cost = checked.blocks[b].count + 1u;
        if (cost > budget || cost > work_) return;
        budget -= cost;
        work_ -= cost;
        run_block(b, entries[b], false, [&](Index succ, const SpanState& outgoing) {
            if (succ >= num_blocks) return;
            if (!reached[succ]) {
                reached[succ] = true;
                entries[succ] = outgoing;
                queued[succ] = true;
                queue.push_back(succ);
            } else {
                bool changed = false;
                for (Index s = 0; s < frame; ++s) {
                    if (entries[succ].len[s] != outgoing.len[s] && entries[succ].len[s] != 0) {
                        entries[succ].len[s] = 0;
                        changed = true;
                    }
                    if (entries[succ].nonempty_field[s] != outgoing.nonempty_field[s] &&
                        entries[succ].nonempty_field[s] != 0) {
                        entries[succ].nonempty_field[s] = 0;
                        changed = true;
                    }
                    if (!(entries[succ].empty_pred[s] == outgoing.empty_pred[s]) &&
                        entries[succ].empty_pred[s].length_field != 0) {
                        entries[succ].empty_pred[s] = {};
                        changed = true;
                    }
                }
                if (changed && !queued[succ]) {
                    queued[succ] = true;
                    queue.push_back(succ);
                }
            }
        });
    }

    for (Index b = 0; b < num_blocks; ++b) {
        if (reached[b]) {
            run_block(b, entries[b], true, [](Index, const SpanState&) {});
        }
    }
}

FieldFacts::UpperPredicate FieldFacts::unsigned_upper_predicate(MethodId id) {
    const auto [cached, first] = upper_predicates_.try_emplace(id);
    if (!first) return cached->second;
    if (!work_) return {};
    try {
        const auto& method = table_.method(id);
        if (!(method.flags & 0x10u) || method.vararg || method.parameters.size() != 1 ||
            table_.type(method.result).element != 2u) {
            return {};
        }
        const auto param_el = table_.type(method.parameters[0]).element;
        if (param_el != 0x03u && param_el != 0x05u && param_el != 0x07u &&
            param_el != 0x08u && param_el != 0x09u) {
            return {};
        }
        const auto code = summary_il(table_, id);
        if (code.empty() || code.size() > 24 || code.size() > work_) return {};
        work_ -= static_cast<Index>(code.size());

        std::vector<il::Decoded> ops;
        ops.reserve(code.size());
        for (const auto& ins : code) {
            if (ins.code != Code::Nop) ops.push_back(ins);
        }
        const auto matches_tail = [&](std::size_t pos) -> bool {
            if (pos + 1 == ops.size() && ops[pos].code == Code::Ret) return true;
            if (pos + 3 == ops.size() && ops[pos].code == Code::Stloc &&
                ops[pos + 1].code == Code::Ldloc && ops[pos + 1].operand == ops[pos].operand &&
                ops[pos + 2].code == Code::Ret) {
                return true;
            }
            if (pos + 4 == ops.size() && ops[pos].code == Code::Stloc &&
                ops[pos + 1].code == Code::Br && ops[pos + 1].operand == ops[pos + 2].il_offset &&
                ops[pos + 2].code == Code::Ldloc && ops[pos + 2].operand == ops[pos].operand &&
                ops[pos + 3].code == Code::Ret) {
                return true;
            }
            return false;
        };
        const auto match_const_bound = [&](std::size_t pos, Index& out_limit) -> std::size_t {
            if (pos < ops.size() && ops[pos].code == Code::LdcI4) {
                out_limit = ops[pos].operand;
                return pos + 1;
            }
            if (pos + 3 < ops.size() && ops[pos].code == Code::Call &&
                ops[pos + 1].code == Code::Stloc && ops[pos + 2].code == Code::Ldloca &&
                ops[pos + 1].operand == ops[pos + 2].operand &&
                ops[pos + 3].code == Code::Call) {
                const auto span_fn = table_.bind_method(id, ops[pos].operand);
                const auto len_fn = table_.bind_method(id, ops[pos + 3].operand);
                const auto span_len = rva_span_getter(span_fn);
                if (span_len >= 2u && span_len - 1u <= INT32_MAX &&
                    table_.method(span_fn).result == table_.method(len_fn).owner &&
                    is_readonly_span_length_getter(table_, len_fn, work_)) {
                    out_limit = span_len - 1u;
                    return pos + 4;
                }
            }
            return 0;
        };

        Index limit = 0;
        if (ops.size() >= 4 && ops[0].code == Code::Ldarg && ops[0].operand == 0) {
            Index bound = 0;
            if (const auto after = match_const_bound(1, bound)) {
                if (after < ops.size() && ops[after].code == Code::CltUn && matches_tail(after + 1)) {
                    if (bound >= 1u && bound <= INT32_MAX) limit = bound;
                } else if (after + 2 < ops.size() && ops[after].code == Code::CgtUn &&
                           ops[after + 1].code == Code::LdcI4 && ops[after + 1].operand == 0 &&
                           ops[after + 2].code == Code::Ceq && matches_tail(after + 3)) {
                    if (bound < INT32_MAX) limit = bound + 1u;
                }
            }
        }
        if (!limit) {
            Index bound = 0;
            if (const auto after = match_const_bound(0, bound)) {
                if (after + 1 < ops.size() && ops[after].code == Code::Ldarg &&
                    ops[after].operand == 0) {
                    if (ops[after + 1].code == Code::CgtUn && matches_tail(after + 2)) {
                        if (bound >= 1u && bound <= INT32_MAX) limit = bound;
                    } else if (after + 3 < ops.size() && ops[after + 1].code == Code::CltUn &&
                               ops[after + 2].code == Code::LdcI4 && ops[after + 2].operand == 0 &&
                               ops[after + 3].code == Code::Ceq && matches_tail(after + 4)) {
                        if (bound < INT32_MAX) limit = bound + 1u;
                    }
                }
            }
        }
        if (limit) cached->second = {limit, param_el};
    } catch (const Failure& failure) {
        if (!speculative_failure(failure.code)) throw;
    }
    return cached->second;
}

void FieldFacts::refine_predicates(MethodId caller, const std::vector<il::Decoded>& code,
                                   ir::CheckedMethod& checked) {
    const Index frame = checked.argument_count + checked.local_count;
    if (!checked.regions.empty() || checked.blocks.empty() || checked.instructions.empty() ||
        checked.blocks.size() > 256 || checked.instructions.size() > 4096 ||
        checked.slot_count > 512 || frame > checked.slot_count || !work_) {
        return;
    }
    bool any_predicate = false;
    for (const auto& site : checked.sites) {
        if (site.op == ManagedOp::Call && !site.binding.service && site.binding.symbol &&
            site.count == 1 && site.binding.owner.kind == Kind::Void &&
            site.result.kind == Kind::I32 &&
            unsigned_upper_predicate(site.binding.symbol).limit > 0) {
            any_predicate = true;
            break;
        }
    }
    if (!any_predicate) return;

    std::vector<bool> exposed(frame, false);
    for (const auto& ins : code) {
        if (ins.code == Code::Ldarga && ins.operand < checked.argument_count) {
            exposed[ins.operand] = true;
        } else if (ins.code == Code::Ldloca && ins.operand < checked.local_count) {
            exposed[checked.argument_count + ins.operand] = true;
        }
    }

    std::vector<std::uint8_t> slot_element(frame, 0);
    const auto& method = table_.method(caller);
    const Index receiver = (method.flags & 0x10u) ? 0u : 1u;
    for (Index a = 0; a < checked.argument_count; ++a) {
        types::TypeId t = 0;
        if (a < receiver) t = method.owner;
        else if (a - receiver < method.parameters.size()) t = method.parameters[a - receiver];
        if (t) slot_element[a] = table_.type(t).element;
    }
    for (Index l = 0; l < checked.local_count && l < checked.locals.size(); ++l) {
        if (checked.locals[l].kind == Kind::I32 && checked.locals[l].type) {
            slot_element[checked.argument_count + l] = table_.type(checked.locals[l].type).element;
        }
    }

    const auto num_blocks = static_cast<Index>(checked.blocks.size());
    std::vector<Index> ins_to_block(checked.instructions.size(), UINT32_MAX);
    for (Index b = 0; b < num_blocks; ++b) {
        if (!checked.blocks[b].count || checked.blocks[b].first >= checked.instructions.size() ||
            checked.blocks[b].count > checked.instructions.size() - checked.blocks[b].first) {
            return;
        }
        ins_to_block[checked.blocks[b].first] = b;
    }
    const auto block_at_il = [&](Index il_offset) -> Index {
        for (Index b = 0; b < num_blocks; ++b) {
            if (checked.instructions[checked.blocks[b].first].il_offset == il_offset) return b;
        }
        return UINT32_MAX;
    };

    struct PredVal {
        Index arg_slot = UINT32_MAX;
        Index limit = 0;
        bool negated = false;
        bool operator==(const PredVal& o) const noexcept {
            return arg_slot == o.arg_slot && limit == o.limit && negated == o.negated;
        }
    };
    struct PredState {
        std::vector<Index> limit; // per frame slot: 0 = unknown, >0 = BelowUnsigned(limit)
        std::vector<PredVal> pred; // per frame slot: saved bool predicate local
    };

    std::vector<PredState> entries(num_blocks);
    std::vector<bool> reached(num_blocks, false);
    std::vector<bool> queued(num_blocks, false);
    std::deque<Index> queue;

    entries[0].limit.assign(frame, 0);
    entries[0].pred.assign(frame, {});
    reached[0] = true;
    queued[0] = true;
    queue.push_back(0);

    const auto run_block = [&](Index b, PredState cur, bool annotate, auto&& on_edge) {
        const auto& blk = checked.blocks[b];
        const Index end = blk.first + blk.count;
        std::vector<Index> slot_var(checked.slot_count, UINT32_MAX);
        std::vector<PredVal> slot_pred(checked.slot_count);
        std::vector<Index> stack_const(checked.slot_count, 0);
        std::vector<bool> has_const(checked.slot_count, false);

        const auto clear_stack = [&](Index s) {
            if (s < checked.slot_count) {
                slot_var[s] = UINT32_MAX;
                slot_pred[s] = {};
                stack_const[s] = 0;
                has_const[s] = false;
            }
        };
        const auto kill_slot = [&](Index f) {
            if (f >= frame) return;
            cur.limit[f] = 0;
            cur.pred[f] = {};
            for (Index s = 0; s < frame; ++s) {
                if (cur.pred[s].arg_slot == f) cur.pred[s] = {};
            }
            for (Index s = 0; s < checked.slot_count; ++s) {
                if (slot_var[s] == f) slot_var[s] = UINT32_MAX;
                if (slot_pred[s].arg_slot == f) slot_pred[s] = {};
            }
        };

        for (Index idx = blk.first; idx < end; ++idx) {
            const auto& ins = checked.instructions[idx];
            if (ins.op == ir::Op::Nop) continue;
            if (ins.op == ir::Op::ConstI32) {
                if (ins.x < frame) kill_slot(ins.x);
                clear_stack(ins.x);
                if (ins.x < checked.slot_count) {
                    stack_const[ins.x] = ins.y;
                    has_const[ins.x] = true;
                }
                continue;
            }
            if (ins.op == ir::Op::Move) {
                if (ins.y < frame && ins.x >= frame) {
                    clear_stack(ins.x);
                    if (!exposed[ins.y] && ins.x < checked.slot_count) {
                        slot_var[ins.x] = ins.y;
                        slot_pred[ins.x] = cur.pred[ins.y];
                    }
                } else if (ins.x < frame && ins.y >= frame) {
                    const Index sv = ins.y < checked.slot_count ? slot_var[ins.y] : UINT32_MAX;
                    const PredVal sp = ins.y < checked.slot_count ? slot_pred[ins.y] : PredVal{};
                    const Index sv_lim = (sv < frame && sv != ins.x) ? cur.limit[sv] : 0u;
                    clear_stack(ins.y);
                    kill_slot(ins.x);
                    if (!exposed[ins.x]) {
                        if (sp.limit > 0 && sp.arg_slot != ins.x) {
                            cur.pred[ins.x] = sp;
                        } else if (sv_lim > 0 && compatible_predicate_arg(slot_element[sv], slot_element[ins.x])) {
                            cur.limit[ins.x] = sv_lim;
                        }
                    }
                } else if (ins.x >= frame && ins.y >= frame) {
                    const Index sv = ins.y < checked.slot_count ? slot_var[ins.y] : UINT32_MAX;
                    const PredVal sp = ins.y < checked.slot_count ? slot_pred[ins.y] : PredVal{};
                    const Index sc = ins.y < checked.slot_count ? stack_const[ins.y] : 0u;
                    const bool hc = ins.y < checked.slot_count ? has_const[ins.y] : false;
                    clear_stack(ins.x);
                    if (ins.x < checked.slot_count) {
                        slot_var[ins.x] = sv;
                        slot_pred[ins.x] = sp;
                        stack_const[ins.x] = sc;
                        has_const[ins.x] = hc;
                    }
                } else if (ins.x < frame) {
                    const Index sv_lim = (ins.y < frame && ins.y != ins.x && !exposed[ins.y]) ? cur.limit[ins.y] : 0u;
                    const PredVal sp = (ins.y < frame && ins.y != ins.x && !exposed[ins.y]) ? cur.pred[ins.y] : PredVal{};
                    kill_slot(ins.x);
                    if (!exposed[ins.x]) {
                        if (sp.limit > 0 && sp.arg_slot != ins.x) cur.pred[ins.x] = sp;
                        else if (sv_lim > 0 && compatible_predicate_arg(slot_element[ins.y], slot_element[ins.x])) {
                            cur.limit[ins.x] = sv_lim;
                        }
                    }
                }
                continue;
            }
            if (ins.op == ir::Op::Ceq) {
                PredVal next_pred{};
                if (ins.y < checked.slot_count && ins.z < checked.slot_count) {
                    if (slot_pred[ins.y].limit > 0 && has_const[ins.z] && stack_const[ins.z] <= 1u) {
                        next_pred = slot_pred[ins.y];
                        if (stack_const[ins.z] == 0u) next_pred.negated = !next_pred.negated;
                    } else if (slot_pred[ins.z].limit > 0 && has_const[ins.y] && stack_const[ins.y] <= 1u) {
                        next_pred = slot_pred[ins.z];
                        if (stack_const[ins.y] == 0u) next_pred.negated = !next_pred.negated;
                    }
                }
                if (ins.y >= frame) clear_stack(ins.y);
                if (ins.z >= frame) clear_stack(ins.z);
                if (ins.x < frame) {
                    kill_slot(ins.x);
                    if (!exposed[ins.x] && next_pred.limit > 0 && next_pred.arg_slot != ins.x) {
                        cur.pred[ins.x] = next_pred;
                    }
                } else if (ins.x < checked.slot_count) {
                    clear_stack(ins.x);
                    slot_pred[ins.x] = next_pred;
                }
                continue;
            }
            if (ins.op == ir::Op::ConvU1 || ins.op == ir::Op::ConvI1 ||
                ins.op == ir::Op::ConvU2 || ins.op == ir::Op::ConvI2) {
                const auto matches_narrow = [&](Index f) noexcept {
                    if (f >= frame) return false;
                    const auto el = slot_element[f];
                    return (ins.op == ir::Op::ConvU1 && (el == 0x02u || el == 0x05u)) ||
                           (ins.op == ir::Op::ConvI1 && el == 0x04u) ||
                           (ins.op == ir::Op::ConvU2 && (el == 0x03u || el == 0x07u)) ||
                           (ins.op == ir::Op::ConvI2 && el == 0x06u);
                };
                if (ins.y < frame && ins.x >= frame && matches_narrow(ins.y)) {
                    clear_stack(ins.x);
                    if (!exposed[ins.y] && ins.x < checked.slot_count) {
                        slot_var[ins.x] = ins.y;
                        slot_pred[ins.x] = cur.pred[ins.y];
                    }
                } else if (ins.x < frame && ins.y >= frame && matches_narrow(ins.x)) {
                    const Index sv = ins.y < checked.slot_count ? slot_var[ins.y] : UINT32_MAX;
                    const PredVal sp = ins.y < checked.slot_count ? slot_pred[ins.y] : PredVal{};
                    const Index sv_lim = (sv < frame && sv != ins.x) ? cur.limit[sv] : 0u;
                    clear_stack(ins.y);
                    kill_slot(ins.x);
                    if (!exposed[ins.x]) {
                        if (sp.limit > 0 && sp.arg_slot != ins.x) {
                            cur.pred[ins.x] = sp;
                        } else if (sv_lim > 0 && compatible_predicate_arg(slot_element[sv], slot_element[ins.x])) {
                            cur.limit[ins.x] = sv_lim;
                        }
                    }
                } else {
                    const PredVal sp = ins.y < checked.slot_count ? slot_pred[ins.y] : PredVal{};
                    if (ins.y >= frame) clear_stack(ins.y);
                    if (ins.x < frame) {
                        kill_slot(ins.x);
                        if (!exposed[ins.x] && sp.limit > 0 && sp.arg_slot != ins.x) cur.pred[ins.x] = sp;
                    } else if (ins.x < checked.slot_count) {
                        clear_stack(ins.x);
                        slot_pred[ins.x] = sp;
                    }
                }
                continue;
            }
            if (ins.op != ir::Op::Managed || ins.y >= checked.sites.size()) {
                if ((ins.op < ir::Op::Br || ins.op > ir::Op::BltUn) &&
                    (ins.op < ir::Op::Bge64 || ins.op > ir::Op::Blt64) &&
                    !ir::floating_branch(ins.op) && ins.op != ir::Op::Ret &&
                    ins.op != ir::Op::RetVoid && ins.op != ir::Op::StoreStatic) {
                    if (ins.x < frame) kill_slot(ins.x);
                    clear_stack(ins.x);
                }
                continue;
            }
            auto& site = checked.sites[ins.y];
            if (annotate && !site.binding.service &&
                (site.op == ManagedOp::Call || site.op == ManagedOp::CallVirt ||
                 site.op == ManagedOp::NewObject) &&
                site.input_facts.size() == site.count) {
                const Index recv = (site.op != ManagedOp::NewObject &&
                                    site.binding.owner.kind != Kind::Void) ? 1u : 0u;
                for (Index q = 0; q < site.count; ++q) {
                    if (site.source + q >= checked.slot_count) break;
                    const Kind pk = q < recv ? site.binding.owner.kind
                                  : (q - recv < site.binding.parameters.size()
                                         ? site.binding.parameters[q - recv].kind : Kind::Void);
                    if (pk != Kind::I32) continue;
                    const Index f = slot_var[site.source + q];
                    if (f >= frame || cur.limit[f] == 0) continue;
                    auto& ifact = site.input_facts[q];
                    if (!ifact.order_key && !ifact.length_key) {
                        if (ifact.kind == FactKind::Unknown ||
                            (ifact.kind == FactKind::I32AtLeast &&
                             (ifact.bits == 0 || (ifact.bits & 0x80000000u)))) {
                            ifact = {FactKind::BelowUnsigned, cur.limit[f]};
                        } else if (ir::valid_below_unsigned(ifact) &&
                                   ifact.bits > cur.limit[f]) {
                            if (ifact.bits > 0x80000000u) {
                                ifact.high_bits = 0;
                            }
                            if (ifact.high_bits < cur.limit[f]) {
                                ifact.bits = cur.limit[f];
                                if (ifact.high_bits + 1u == ifact.bits) {
                                    ifact = {FactKind::I32, ifact.high_bits};
                                }
                            }
                        }
                    }
                }
            }
            PredVal produced{};
            if (site.op == ManagedOp::Call && !site.binding.service && site.binding.symbol &&
                !site.binding.constrained_type && !site.binding.delegate &&
                !site.binding.host_callback && !site.binding.constructor &&
                site.count == 1 && site.binding.owner.kind == Kind::Void &&
                site.result.kind == Kind::I32 && site.source < checked.slot_count) {
                const auto up = unsigned_upper_predicate(site.binding.symbol);
                const Index arg = slot_var[site.source];
                if (up.limit > 0 && arg < frame && !exposed[arg] &&
                    compatible_predicate_arg(slot_element[arg], up.param_element)) {
                    produced = {arg, up.limit, false};
                }
            }
            for (Index c = 0; c < site.count; ++c) {
                if (site.source + c >= frame) clear_stack(site.source + c);
            }
            if (site.op == ManagedOp::Copy && site.destination < frame) {
                kill_slot(site.destination);
            }
            if (site.result.kind != Kind::Void) {
                if (site.destination < frame) {
                    kill_slot(site.destination);
                    if (!exposed[site.destination] && produced.limit > 0 &&
                        produced.arg_slot != site.destination) {
                        cur.pred[site.destination] = produced;
                    }
                } else if (site.destination < checked.slot_count) {
                    clear_stack(site.destination);
                    slot_pred[site.destination] = produced;
                }
            }
        }

        if (annotate) return;
        const auto& last = checked.instructions[end - 1];
        const auto target_of = [&](Index ins_index) -> Index {
            return ins_index < ins_to_block.size() ? ins_to_block[ins_index] : UINT32_MAX;
        };
        if (last.op == ir::Op::Br) {
            on_edge(target_of(last.z), cur);
            return;
        }
        if (last.op == ir::Op::Ret || last.op == ir::Op::RetVoid) return;
        if (last.op == ir::Op::Managed && last.y < checked.sites.size()) {
            const auto& site = checked.sites[last.y];
            if (site.op == ManagedOp::Return || site.op == ManagedOp::Throw ||
                site.op == ManagedOp::Rethrow ||
                ((site.op == ManagedOp::Call || site.op == ManagedOp::CallVirt) &&
                 site.binding.transfer != ir::CallTransfer::Normal)) {
                return;
            }
            if (site.op == ManagedOp::Switch) {
                if (site.switch_selector < site.switch_targets.size()) {
                    on_edge(block_at_il(site.switch_targets[static_cast<std::size_t>(site.switch_selector)]), cur);
                    return;
                }
                for (const auto t_il : site.switch_targets) on_edge(block_at_il(t_il), cur);
                if (b + 1 < num_blocks) on_edge(b + 1, cur);
                return;
            }
            if (b + 1 < num_blocks) on_edge(b + 1, cur);
            return;
        }
        if (last.op == ir::Op::Brtrue || last.op == ir::Op::Brfalse) {
            PredState taken = cur;
            PredState fall = cur;
            PredVal p{};
            if (last.x < frame && !exposed[last.x]) p = cur.pred[last.x];
            else if (last.x < checked.slot_count) p = slot_pred[last.x];
            if (p.limit > 0 && p.arg_slot < frame && !exposed[p.arg_slot]) {
                const bool on_taken = (last.op == ir::Op::Brtrue) ? !p.negated : p.negated;
                auto& dst = on_taken ? taken.limit[p.arg_slot] : fall.limit[p.arg_slot];
                if (!dst || p.limit < dst) dst = p.limit;
            }
            on_edge(target_of(last.z), taken);
            if (b + 1 < num_blocks) on_edge(b + 1, fall);
            return;
        }
        if ((last.op >= ir::Op::Beq && last.op <= ir::Op::BltUn) ||
            (last.op >= ir::Op::Bge64 && last.op <= ir::Op::Blt64) ||
            ir::floating_branch(last.op)) {
            on_edge(target_of(last.z), cur);
            if (b + 1 < num_blocks) on_edge(b + 1, cur);
            return;
        }
        if (b + 1 < num_blocks) on_edge(b + 1, cur);
    };

    Index budget = 1u << 15;
    while (!queue.empty()) {
        const Index b = queue.front();
        queue.pop_front();
        queued[b] = false;
        const Index cost = checked.blocks[b].count + 1u;
        if (cost > budget || cost > work_) return;
        budget -= cost;
        work_ -= cost;
        run_block(b, entries[b], false, [&](Index succ, const PredState& outgoing) {
            if (succ >= num_blocks) return;
            if (!reached[succ]) {
                reached[succ] = true;
                entries[succ] = outgoing;
                queued[succ] = true;
                queue.push_back(succ);
            } else {
                bool changed = false;
                for (Index s = 0; s < frame; ++s) {
                    if (entries[succ].limit[s] != outgoing.limit[s] && entries[succ].limit[s] != 0) {
                        entries[succ].limit[s] = 0;
                        changed = true;
                    }
                    if (!(entries[succ].pred[s] == outgoing.pred[s]) && entries[succ].pred[s].limit != 0) {
                        entries[succ].pred[s] = {};
                        changed = true;
                    }
                }
                if (changed && !queued[succ]) {
                    queued[succ] = true;
                    queue.push_back(succ);
                }
            }
        });
    }

    for (Index b = 0; b < num_blocks; ++b) {
        if (reached[b]) {
            run_block(b, entries[b], true, [](Index, const PredState&) {});
        }
    }
}

void FieldFacts::refine_bounds(MethodId caller, const std::vector<Fact>& caller_inputs,
                               ir::CheckedMethod& checked, bool exclusive) {
    if (!exclusive || !checked.regions.empty() || checked.instructions.empty() ||
        checked.blocks.empty() || !work_) {
        return;
    }
    try {
        refine_span_lengths(caller, caller_inputs, checked);
        const auto def = table_.method(caller).definition;
        const auto& image = table_.scope().image(def.image);
        const auto info = image.method(def.token);
        if (!info.rva || (info.flags & 0x2400u) || (info.impl_flags & 0x1027u)) return;
        const auto body = image.body(def.token);
        if (body.has_eh || body.il.size > il::max_code_bytes) return;
        const auto code = il::decode(body.il);
        refine_predicates(caller, code, checked);
        struct Context {
            FieldFacts* self;
            MethodId caller;
        } ctx{this, caller};
        const auto query = [](void* raw, const ir::ManagedSite& site) -> std::optional<il::LengthSource> {
            auto& c = *static_cast<Context*>(raw);
            auto& table = c.self->table_;
            if (site.binding.service) return std::nullopt;
            if (site.op == ManagedOp::ArrayLength) {
                return il::LengthSource{0, true, true, static_cast<Index>(INT32_MAX)};
            }
            if (site.op == ManagedOp::LoadField && site.binding.owner.kind == Kind::Ref &&
                site.binding.symbol && site.result.kind == Kind::I32) {
                const auto& f = table.field(site.binding.symbol);
                if (f.flags & 0x10) return std::nullopt;
                const auto el = table.type(f.value).element;
                if (el != 0x08 && el != 0x03 && el != 0x05 && el != 0x07) return std::nullopt;
                const bool imm = (f.flags & 0x20) != 0 && !is_owner_ctor(table, c.caller, f.owner);
                const bool is_str_len =
                    bcl::CoreBootstrap::string_field(table, site.binding.symbol) == bcl::StringField::Length;
                const bool nonneg = (el != 0x08) || is_str_len;
                const Index upper = is_str_len ? max_string_units : static_cast<Index>(INT32_MAX);
                return il::LengthSource{site.binding.symbol, imm, nonneg, upper};
            }
            if ((site.op == ManagedOp::Call || site.op == ManagedOp::CallVirt) &&
                site.binding.symbol && site.binding.owner.kind == Kind::Ref &&
                site.binding.parameters.empty() && site.result.kind == Kind::I32 &&
                !site.binding.constrained_type && !site.binding.delegate &&
                !site.binding.host_callback && !site.binding.constructor) {
                const auto g = c.self->getter(site.binding.symbol);
                if (!g.valid) return std::nullopt;
                const bool imm = g.immutable &&
                    (g.field == 0 || !is_owner_ctor(table, c.caller, table.field(g.field).owner));
                return il::LengthSource{g.field, imm, g.nonnegative, g.max_value};
            }
            return std::nullopt;
        };
        il::refine_field_arguments(code, checked, exclusive, &ctx, query,
                                   caller_inputs.empty() ? nullptr : &caller_inputs);
    } catch (const Failure& failure) {
        if (!speculative_failure(failure.code)) throw;
    }
}

ObjectSequence FieldFacts::sequence(MethodId ctor, const std::vector<MethodId>& calls) {
    try {
        const auto fresh = construction(ctor);
        if (fresh.kind != FactKind::Fresh) return {};
        const auto& fields = states_[fresh.bits - 1];
        Snapshot initial(fields.begin(), fields.end());
        vector_lengths(table_, ctor, initial);
        NormalFields transfer(table_, UINT32_MAX, table_.method(ctor).owner,
                              std::move(initial), transfer_work_, pointer_bytes_);
        return transfer.replay(calls);
    } catch (const Unproven&) {
        return {};
    } catch (const Failure& failure) {
        if (!speculative_failure(failure.code)) throw;
        return {};
    }
}

ObjectSequence FieldFacts::refine(MethodId caller, ir::CheckedMethod& checked, Id handoff) {
    if (!checked.regions.empty() || checked.sites.empty() ||
        !(table_.method(caller).flags & 0x10)) {
        return {};
    }
    const auto allocation = std::find_if(checked.sites.begin(), checked.sites.end(),
        [](const auto& site) { return site.op == ManagedOp::NewObject; });
    if (allocation == checked.sites.end() || allocation->binding.service ||
        allocation->result.kind != Kind::Ref || !allocation->binding.constructor) {
        return {};
    }
    try {
        const auto initial = construction(allocation->binding.symbol);
        if (initial.kind != FactKind::Fresh) return {};
        const auto& fields = states_[initial.bits - 1];
        Snapshot state0(fields.begin(), fields.end());
        vector_lengths(table_, allocation->binding.symbol, state0);
        NormalFields transfer(table_, allocation->il_offset, allocation->result.type,
                              std::move(state0), transfer_work_, pointer_bytes_);
        ObjectSequence summary;
        transfer.analyze(caller, summary, handoff);
        if (handoff != UINT32_MAX) return summary;
        using Group = std::pair<MethodId, Id>;
        std::map<Group, std::vector<ir::ManagedSite*>> groups;
        for (auto& site : checked.sites) {
            const auto found = transfer.reads.find(site.il_offset);
            if (found == transfer.reads.end() || found->second.empty() ||
                (site.op != ManagedOp::Call && site.op != ManagedOp::CallVirt) ||
                site.binding.service || site.binding.owner.kind != Kind::Ref ||
                site.input_facts.empty() || site.input_facts.front().kind != FactKind::NonNull) {
                continue;
            }
            const auto& state = found->second;
            auto fact = intern(Fields(state.begin(), state.end()));
            if (fact.kind != FactKind::Fresh) continue;
            fact.object_type = allocation->result.type;
            site.input_facts.front() = fact;
            if (site.input_facts.size() == 2 && site.input_facts.back().kind == FactKind::I32 &&
                site.input_facts.back().bits <= INT32_MAX && site.binding.parameters.size() == 1 &&
                scalar_type(table_, site.binding.parameters.front().type)) {
                groups[{site.binding.symbol, fact.bits}].push_back(&site);
            }
        }
        // Several indices at the same immutable snapshot can use a common
        // unsigned interval. No inference about array identity follows.
        for (const auto& group : groups) {
            const auto& uses = group.second;
            Id low = UINT32_MAX, high = 0;
            for (const auto* site : uses) {
                const auto value = site->input_facts.back().bits;
                low = (std::min)(low, value);
                high = (std::max)(high, value);
            }
            if (low != high) {
                for (auto* site : uses) {
                    site->input_facts.back() = {FactKind::BelowUnsigned, high + 1};
                }
            }
        }
        return summary;
    } catch (const Unproven&) {
        return {};
    } catch (const Failure& failure) {
        if (!speculative_failure(failure.code)) throw;
        return {};
    }
}

void FieldFacts::configure(il::ManagedInput& input) {
    input.field_context = this;
    input.field_step = [](void* context, ManagedOp op, const ir::ManagedBinding& binding,
                          Fact* slots, Index size, Index count) {
        return static_cast<FieldFacts*>(context)->step(op, binding, slots, size, count);
    };
}

ir::Fact FieldFacts::intern(Fields fields) {
    if (fields.empty()) {
        return {};
    }
    auto found = ids_.find(fields);
    if (found == ids_.end()) {
        if (states_.size() >= 4096) {
            return {};
        }
        states_.push_back(fields);
        found = ids_.emplace(std::move(fields), static_cast<Index>(states_.size())).first;
    }
    return {FactKind::Fresh, found->second};
}

ir::Fact FieldFacts::construction(MethodId id) {
    const auto [cached, first] = constructors_.try_emplace(id);
    if (!first) {
        return cached->second;
    }
    try {
        const auto& ctor = table_.method(id);
        const auto owner = ctor.owner;
        const auto def = table_.type(owner).definition;
        if (!def.token || table_.is_value_type(owner) ||
            (table_.scope().image(def.image).tables().column(def.token, 0) & 0x18u) == 0x10u) {
            return {};
        }
        const auto code = summary_il(table_, id);
        if (code.size() < 3 || !load_this(code.front()) || code[1].code != Code::Call ||
            code.back().code != Code::Ret || (code.size() - 3) % 3 != 0) {
            return {};
        }
        const auto parent = table_.bind_method(id, code[1].operand);
        const auto& base = table_.method(parent);
        if (base.owner != table_.base_type(owner) || (base.flags & 0x10) ||
            !base.parameters.empty() || table_.type(base.result).element != 1) {
            return {};
        }
        const auto base_body = summary_il(table_, parent);
        if (base_body.size() != 1 || base_body.front().code != Code::Ret) {
            return {};
        }

        // The object is zeroed before its constructor. It can only be consumed
        // by the proven empty base body or as the receiver of a direct store.
        const auto declared = table_.instance_fields(owner);
        if (declared.size() > 64) {
            return {};
        }
        std::map<types::FieldId, Index> known;
        for (const auto field : declared) {
            if (scalar_type(table_, table_.field(field).value)) {
                known.emplace(field, 0);
            }
        }
        for (std::size_t i = 2; i + 2 < code.size(); i += 3) {
            const auto& value = code[i + 1];
            if (!load_this(code[i]) || code[i + 2].code != Code::Stfld ||
                !(value.code == Code::LdcI4 || value.code == Code::Ldnull ||
                  value.code == Code::Ldsfld || (value.code == Code::Ldarg && value.operand != 0))) {
                return {};
            }
            const auto field = table_.bind_field(id, code[i + 2].operand);
            const auto& target = table_.field(field);
            if (target.owner != owner || (target.flags & 0x10)) {
                return {};
            }
            if (value.code == Code::LdcI4 && scalar_type(table_, target.value)) {
                known[field] = value.operand;
            } else {
                known.erase(field);
            }
        }
        cached->second = intern(Fields(known.begin(), known.end()));
        return cached->second;
    } catch (const Failure& failure) {
        if (!speculative_failure(failure.code)) throw;
        return {};
    }
}

bool FieldFacts::reader(MethodId id) {
    const auto [cached, first] = readers_.try_emplace(id, false);
    if (!first) {
        return cached->second;
    }
    try {
        const auto& method = table_.method(id);
        if (!scalar_type(table_, method.result)) {
            return false;
        }
        const auto code = summary_il(table_, id);
        if (code.empty()) {
            return false;
        }
        // No calls, static accesses, address-taking, object/field writes or
        // reference returns. A local copy cannot expose the receiver.
        for (const auto& ins : code) {
            switch (ins.code) {
            case Code::Ldarg: case Code::Ldloc: case Code::Stloc: case Code::Nop:
            case Code::Ldfld: case Code::Ldlen: case Code::LdcI4:
            case Code::ConvI4: case Code::ConvU4: case Code::ConvI8: case Code::ConvU8:
            case Code::Add: case Code::Mul: case Code::Sub: case Code::Ret:
            case Code::Br: case Code::Brfalse: case Code::Brtrue:
            case Code::Beq: case Code::Bge: case Code::Bgt: case Code::Ble: case Code::Blt:
            case Code::BneUn: case Code::BgeUn: case Code::BgtUn: case Code::BleUn: case Code::BltUn:
                break;
            default:
                return false;
            }
        }
        if (const auto arg = lower_bound_argument(table_, id, code)) {
            lower_bounds_.emplace(id, *arg);
        }
        cached->second = true;
        return true;
    } catch (const Failure& failure) {
        if (!speculative_failure(failure.code)) throw;
        return false;
    }
}

ir::Fact FieldFacts::step(ManagedOp op, const ir::ManagedBinding& binding,
                          Fact* slots, Index size, Index count) {
    if (count > size) {
        throw Failure{Error::InternalError, "Missing input to field analysis"};
    }
    const auto state = [&](Fact fact) -> const Fields& {
        if (fact.bits == 0 || fact.bits > states_.size()) {
            throw Failure{Error::InternalError, "Invalid plan-local field facts"};
        }
        return states_[fact.bits - 1];
    };
    const Index first = size - count;
    // A mutable field or cast can supply the exact non-null alternative
    // of a sealed class. Nothing here fixes a value across two reads.
    const auto conditional = [&]() -> Fact {
        if (binding.service || binding.value.kind != Kind::Ref || !binding.value.type) return {};
        const auto def = table_.type(binding.value.type).definition;
        if (!def.token) return {};
        const auto flags = table_.scope().image(def.image).tables().column(def.token, 0);
        if ((flags & 0x1a0) != 0x100 || table_.is_value_type(binding.value.type)) return {};
        return {FactKind::MaybeReference, 0, 0, binding.value.type};
    };
    switch (op) {
    case ManagedOp::CastClass:
        if (count == 1 && slots[first].kind == FactKind::Unknown) return conditional();
        break;
    case ManagedOp::IsInstance: {
        if (count != 1 || binding.value.kind != Kind::Ref || !binding.value.type) break;
        const auto value = slots[first];
        if (value.kind == FactKind::NonNull && value.object_type == binding.value.type) return value;
        if (binding.service || binding.symbol != binding.value.type) break;
        types::TypeId actual = 0;
        if (value.kind == FactKind::MaybeReference || value.kind == FactKind::NonNull) {
            actual = value.object_type;
        } else if (value.kind == FactKind::StringLiteral || value.kind == FactKind::NonEmptyString) {
            actual = table_.primitive(0x0e);
        } else if ((value.kind == FactKind::Type || value.kind == FactKind::MaybeType) &&
                   table_.scope().core_library()) {
            actual = table_.core_type("RuntimeType");
        }
        if (actual) {
            // The VM uses this same relation. A failed test returns null
            // for both alternatives. A successful test still permits null.
            const auto key = std::make_pair(actual, binding.symbol);
            auto hit = casts_.find(key);
            if (hit == casts_.end()) {
                if (!cast_work_) break;
                --cast_work_;
                try {
                    hit = casts_.emplace(key, types::can_cast(table_, actual, binding.symbol)).first;
                } catch (const Failure& failure) {
                    if (!speculative_failure(failure.code)) throw;
                    break;
                }
            }
            return hit->second ? value : Fact{FactKind::Null};
        }
        break;
    }
    case ManagedOp::LoadStatic:
        if (!count && !binding.service && binding.symbol) {
            // The closed configuration contract forbids both stores and writable
            // addresses. Ordinary static references have no stable value.
            if (binding.value.kind == Kind::Ref &&
                bcl::net10::configuration_null(table_, binding.symbol)) {
                return {FactKind::Null};
            }
            if (binding.value.kind == Kind::NativeInt) {
                const auto& field = table_.field(binding.symbol);
                const auto elem = table_.type(field.value).element;
                if ((elem == 0x18 || elem == 0x19) && (field.flags & 0x30u) == 0x30u &&
                    !(field.flags & 0x3140u) && !table_.initializer(field.owner)) {
                    return {FactKind::NativeUInt32, 0};
                }
            }
        }
        return conditional();
    case ManagedOp::LoadField:
        if (count == 1 && slots[first].kind == FactKind::SpanLength &&
            binding.value.kind == Kind::I32) {
            const auto& field = table_.field(binding.symbol);
            const auto& tables = table_.scope().image(field.definition.image).tables();
            const auto core = table_.scope().core_library();
            const auto& type = table_.type(field.owner);
            const bool writable = core && type.arguments.size() == 1 &&
                type.definition == table_.scope().find_type(*core, "System", "Span`1");
            if ((writable || bcl::net10::read_only_span(table_, field.owner)) &&
                tables.string(tables.column(field.definition.token, 1)) == "_length") {
                return {FactKind::I32, slots[first].bits};
            }
        }
        if (count == 1 && slots[first].kind == FactKind::StringLiteral &&
            binding.value.kind == Kind::I32 && slots[first].bits <= INT32_MAX &&
            bcl::CoreBootstrap::string_field(table_, binding.symbol) == bcl::StringField::Length) {
            return {FactKind::I32, slots[first].bits, 0, 0, slots[first].length_key, slots[first].order_key};
        }
        if (count == 1 && !binding.service && binding.value.kind == Kind::I32 &&
            slots[first].kind == FactKind::NonNull && slots[first].order_key) {
            const bool string_len = bcl::CoreBootstrap::string_field(table_, binding.symbol) ==
                                    bcl::StringField::Length;
            if (slots[first].bits == binding.symbol || (string_len && !slots[first].bits)) {
                const auto elem = table_.type(table_.field(binding.symbol).value).element;
                if (string_len) {
                    return {FactKind::BelowUnsigned, max_string_units + 1, 0, 0,
                            slots[first].length_key, slots[first].order_key};
                }
                if (elem == 0x03 || elem == 0x05 || elem == 0x07) {
                    return {FactKind::I32AtLeast, 0, 0, 0,
                            slots[first].length_key, slots[first].order_key};
                }
                if (elem == 0x08) {
                    return {FactKind::I32AtLeast, 0x80000000u, 0, 0,
                            slots[first].length_key, slots[first].order_key};
                }
            }
        }
        if (count == 1 && slots[first].kind == FactKind::Fresh && binding.value.kind == Kind::I32) {
            for (const auto& item : state(slots[first])) {
                if (item.first == binding.symbol) {
                    return {FactKind::I32, item.second};
                }
            }
        }
        return {};
    case ManagedOp::Numeric:
        if (count == 2 && !binding.service && binding.value.kind == Kind::I32) {
            if (binding.numeric == ir::Numeric::RemUn) {
                return fold_unsigned_numeric(Code::RemUn, slots[first], slots[first + 1]);
            }
            if (binding.numeric == ir::Numeric::DivUn) {
                return fold_unsigned_numeric(Code::DivUn, slots[first], slots[first + 1]);
            }
        }
        return {};
    case ManagedOp::InitObject:
        for (Index i = 0; i < size; ++i) {
            if (slots[i].kind == FactKind::NonNull && slots[i].bits != 0 &&
                table_.is_value_type(table_.field(slots[i].bits).owner)) {
                slots[i].bits = 0;
                slots[i].order_key = 0;
                slots[i].length_key = 0;
            }
        }
        return {};
    case ManagedOp::Copy: case ManagedOp::Address: case ManagedOp::Null:
    case ManagedOp::NewArray: case ManagedOp::ArrayLength: case ManagedOp::LoadElement:
    case ManagedOp::LoadIndirect: case ManagedOp::AddressLoad:
    case ManagedOp::TypeToken: case ManagedOp::SizeOf: case ManagedOp::LoadString:
    case ManagedOp::AddOvf: case ManagedOp::SubOvf: case ManagedOp::MulOvf:
        return {};
    default:
        break;
    }

    if (size > work_) {
        throw Failure{Error::LimitExceeded, "Field proof work limit exceeded"};
    }
    work_ -= size;
    bool any = false;
    bool any_field_order = false;
    for (Index i = 0; i < size; ++i) {
        any |= slots[i].kind == FactKind::Fresh;
        any_field_order |= slots[i].kind == FactKind::NonNull && slots[i].bits != 0;
    }
    if ((any || any_field_order) && op == ManagedOp::Call && !binding.service) {
        // A static call taking only int32 values has no reference path to
        // an unescaped object, even when those values are unknown.
        const bool scalar_only = binding.owner.kind == Kind::Void &&
            binding.parameters.size() == count &&
            std::all_of(binding.parameters.begin(), binding.parameters.end(),
                        [](ir::ValueType type) { return type.kind == Kind::I32; });
        if (scalar_only || reader(binding.symbol)) {
            if (any) {
                const auto lower = lower_bounds_.find(binding.symbol);
                if (lower != lower_bounds_.end() && lower->second < count) {
                    const auto bound = slots[first + lower->second];
                    if (bound.kind == FactKind::I32 || bound.kind == FactKind::I32AtLeast) {
                        return {FactKind::I32AtLeast, bound.bits};
                    }
                }
            }
            return {};
        }
    }
    // Invalidate field-keyed order facts on writes/addresses of that field,
    // on any non-pure op for mutable fields, and on any non-pure op for value-type owners.
    if (any_field_order) {
        const bool field_mut = op == ManagedOp::StoreField || op == ManagedOp::FieldAddress;
        for (Index i = 0; i < size; ++i) {
            if (slots[i].kind != FactKind::NonNull || !slots[i].bits) continue;
            const auto& field = table_.field(slots[i].bits);
            const bool drop = table_.is_value_type(field.owner)
                ? true
                : (field_mut ? (slots[i].bits == binding.symbol || !binding.symbol)
                             : !(field.flags & 0x20));
            if (drop) {
                slots[i].bits = 0;
                slots[i].order_key = 0;
                slots[i].length_key = 0;
            }
        }
    }
    // A scalar write invalidates that field on every possible alias, even
    // when several allocations currently have equal snapshots. On an escape,
    // unknown call or writable address discard every incoming snapshot.
    const bool write = op == ManagedOp::StoreField && binding.value.kind == Kind::I32;
    for (Index i = 0; i < size && any; ++i) {
        if (slots[i].kind != FactKind::Fresh) {
            continue;
        }
        const auto object_type = slots[i].object_type;
        if (write) {
            const auto& fields = state(slots[i]);
            const auto position = std::find_if(fields.begin(), fields.end(),
                [&](const auto& item) { return item.first == binding.symbol; });
            if (position == fields.end()) {
                continue;
            }
            Fields reduced = fields;
            reduced.erase(reduced.begin() + (position - fields.begin()));
            slots[i] = intern(std::move(reduced));
        } else {
            slots[i] = {};
        }
        // A store or escape can change the object's fields, never its
        // allocated class. The verifier excludes address-exposed variables.
        if (object_type != 0) {
            if (slots[i].kind == FactKind::Unknown) {
                slots[i].kind = FactKind::NonNull;
            }
            slots[i].object_type = object_type;
        }
    }
    if (op == ManagedOp::NewObject && binding.constructor &&
        binding.owner.kind == Kind::Ref && !binding.service) {
        return construction(binding.symbol);
    }
    if ((op == ManagedOp::Call || op == ManagedOp::CallVirt) && count == 1 && !binding.service &&
        (slots[first].order_key || slots[first].length_key) &&
        (slots[first].kind == FactKind::Array ||
         (slots[first].kind == FactKind::NonNull && !slots[first].bits)) &&
        binding.owner.kind == Kind::Ref && binding.parameters.empty() && binding.value.kind == Kind::NativeInt &&
        bcl::net10::reads_native_length(table_, binding)) {
        return il::fold_length(slots[first]);
    }
    return {};
}

}  // namespace novaclr::prepare
