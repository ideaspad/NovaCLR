#include "matrix_views.h"

#include "intrinsic_call.h"
#include "types/assignability.h"
#include "types/layout_table.h"

namespace novaclr::bcl::net10 {
namespace {

using Id = std::uint32_t;
using il::Code;
using types::BindingScope;
using types::Definition;
using types::InstantiationTable;
using types::LayoutTable;

enum class MatrixKind : std::uint8_t {
    None,
    Matrix3x2,
    Matrix3x2Impl,
    Matrix4x4,
    Matrix4x4Impl,
};

struct MatrixCaller {
    Id owner = 0;
    Id target = 0;
    Id expected_size = 0;
    Id borrow_token = 0;
    Id cast_token = 0;
    Id borrow_offset = unknown_offset;
    Id cast_offset = unknown_offset;
    bool readonly = false;
    bool valid = false;
};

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

bool valid_sequential_core_struct(const BindingScope& scope, Id core, Id type_token) {
    if (!type_token || (type_token >> 24) != 2u) {
        return false;
    }
    const auto& tables = scope.image(core).tables();
    const Id rid = type_token & 0x00ffffffu;
    if (!rid || rid > tables.rows(2)) {
        return false;
    }
    const Id flags = tables.column(type_token, 0);
    // Must be a non-interface SequentialLayout type extending System.ValueType.
    if ((flags & 0x20u) != 0 || (flags & 0x18u) != 0x08u) {
        return false;
    }
    const Id extends = tables.column(type_token, 3);
    const Id value_type = scope.find_type(core, "System", "ValueType").token;
    if (!value_type || (extends & 3u) != 0 || (0x02000000u | (extends >> 2)) != value_type) {
        return false;
    }
    if (has_class_layout_row(tables, type_token)) {
        return false;
    }
    return true;
}

bool has_exact_single_fields(const BindingScope& scope, Id core, Id type_token, Id expected_count) {
    if (!valid_sequential_core_struct(scope, core, type_token)) {
        return false;
    }
    const auto& tables = scope.image(core).tables();
    const Id rid = type_token & 0x00ffffffu;
    const Id first = tables.column(type_token, 4);
    const Id end = rid == tables.rows(2) ? tables.rows(4) + 1u : tables.column(type_token + 1u, 4);
    Id count = 0;
    for (Id row = first; row < end; ++row) {
        const Id field = 0x04000000u | row;
        const Id fflags = tables.column(field, 0);
        if (fflags & 0x10u) {
            continue;  // Static field (e.g. Identity).
        }
        // Reject Literal (0x40), HasFieldRVA (0x100), HasDefault (0x8000), HasFieldMarshal (0x1000).
        if (fflags & 0x9140u) {
            return false;
        }
        const auto sig = metadata::parse_signature(
            tables.blob(tables.column(field, 2)), metadata::SignatureKind::Field);
        if (sig.return_type.element != 0x0cu || sig.return_type.pinned ||
            !sig.return_type.modifiers.empty() || !sig.return_type.children.empty()) {
            return false;
        }
        ++count;
    }
    return count == expected_count;
}

bool has_exact_vector_fields(const BindingScope& scope, Id core, Id type_token,
                             Id expected_count, Id vector_token, Id vector_singles) {
    if (!valid_sequential_core_struct(scope, core, type_token) ||
        !has_exact_single_fields(scope, core, vector_token, vector_singles)) {
        return false;
    }
    const auto& tables = scope.image(core).tables();
    const Id rid = type_token & 0x00ffffffu;
    const Id first = tables.column(type_token, 4);
    const Id end = rid == tables.rows(2) ? tables.rows(4) + 1u : tables.column(type_token + 1u, 4);
    Id count = 0;
    for (Id row = first; row < end; ++row) {
        const Id field = 0x04000000u | row;
        const Id fflags = tables.column(field, 0);
        if (fflags & 0x10u) {
            continue;
        }
        if (fflags & 0x9140u) {
            return false;
        }
        const auto sig = metadata::parse_signature(
            tables.blob(tables.column(field, 2)), metadata::SignatureKind::Field);
        if (sig.return_type.element != 0x11u || sig.return_type.pinned ||
            !sig.return_type.modifiers.empty() || !sig.return_type.children.empty()) {
            return false;
        }
        const auto resolved = scope.type(core, sig.return_type.token);
        if (resolved.image != core || resolved.token != vector_token) {
            return false;
        }
        ++count;
    }
    return count == expected_count;
}

MatrixKind identify_matrix_type(const InstantiationTable& table, Id type_id) {
    if (!type_id) {
        return MatrixKind::None;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) {
        return MatrixKind::None;
    }
    const auto& type = table.type(type_id);
    if (type.element || type.open_definition || !type.arguments.empty() ||
        type.definition.image != *core || !type.definition.token ||
        !table.is_value_type(type_id) || types::is_byref_like(table, type_id)) {
        return MatrixKind::None;
    }
    const Id token = type.definition.token;
    const auto& tables = scope.image(*core).tables();
    const auto name = tables.string(tables.column(token, 1));
    const auto ns = tables.string(tables.column(token, 2));
    const Id enclosing = scope.enclosing(type.definition);
    const Id m3x2_tok = scope.find_type(*core, "System.Numerics", "Matrix3x2").token;
    const Id m4x4_tok = scope.find_type(*core, "System.Numerics", "Matrix4x4").token;
    if (!enclosing && ns == "System.Numerics") {
        if (name == "Matrix3x2" && token == m3x2_tok &&
            has_exact_single_fields(scope, *core, token, 6u)) {
            return MatrixKind::Matrix3x2;
        }
        if (name == "Matrix4x4" && token == m4x4_tok &&
            has_exact_single_fields(scope, *core, token, 16u)) {
            return MatrixKind::Matrix4x4;
        }
        return MatrixKind::None;
    }
    if (enclosing && ns.empty() && name == "Impl") {
        if (enclosing == m3x2_tok) {
            const Id vec2_tok = scope.find_type(*core, "System.Numerics", "Vector2").token;
            if (vec2_tok && has_exact_vector_fields(scope, *core, token, 3u, vec2_tok, 2u)) {
                return MatrixKind::Matrix3x2Impl;
            }
        } else if (enclosing == m4x4_tok) {
            const Id vec4_tok = scope.find_type(*core, "System.Numerics", "Vector4").token;
            if (vec4_tok && has_exact_vector_fields(scope, *core, token, 4u, vec4_tok, 4u)) {
                return MatrixKind::Matrix4x4Impl;
            }
        }
    }
    return MatrixKind::None;
}

Id matrix_pair_size(MatrixKind from, MatrixKind to, bool allow_same) noexcept {
    if (allow_same) {
        if (from == MatrixKind::Matrix3x2 && to == MatrixKind::Matrix3x2) return 24u;
        if (from == MatrixKind::Matrix4x4 && to == MatrixKind::Matrix4x4) return 64u;
        return 0u;
    }
    if ((from == MatrixKind::Matrix3x2 && to == MatrixKind::Matrix3x2Impl) ||
        (from == MatrixKind::Matrix3x2Impl && to == MatrixKind::Matrix3x2)) {
        return 24u;
    }
    if ((from == MatrixKind::Matrix4x4 && to == MatrixKind::Matrix4x4Impl) ||
        (from == MatrixKind::Matrix4x4Impl && to == MatrixKind::Matrix4x4)) {
        return 64u;
    }
    return 0u;
}

bool has_in_return_modreq(const BindingScope& scope, Id core, Bytes sig_blob) {
    const auto parsed = metadata::parse_signature(sig_blob, metadata::SignatureKind::MethodDef);
    if (parsed.return_type.element != 0x10u || parsed.return_type.modifiers.empty()) {
        return false;
    }
    const auto in_attr = scope.find_type(core, "System.Runtime.InteropServices", "InAttribute");
    if (!in_attr.token) {
        return false;
    }
    for (const auto& mod : parsed.return_type.modifiers) {
        if (mod.required && scope.type(core, mod.token) == in_attr) {
            return true;
        }
    }
    return false;
}

Definition resolve_unsafe_spec(const InstantiationTable& table, Id caller, Id token,
                               Id first, Id second, Service expected_projection) {
    if ((token >> 24) != 0x2bu) {
        return {};
    }
    const auto& source = table.method(caller);
    const auto& scope = table.scope();
    const Id image = source.definition.image;
    const auto& tables = scope.image(image).tables();
    const Id rid = token & 0x00ffffffu;
    if (!rid || rid > tables.rows(0x2bu)) {
        return {};
    }
    const auto args = metadata::parse_signature(
        tables.blob(tables.column(token, 1)), metadata::SignatureKind::MethodSpec);
    const std::size_t expected_arity = second ? 2u : 1u;
    if (args.type_arguments.size() != expected_arity ||
        !intrinsic_call::argument(table, source, args.type_arguments[0], first) ||
        (second && !intrinsic_call::argument(table, source, args.type_arguments[1], second))) {
        return {};
    }
    const Id coded = tables.column(token, 0);
    const Id member = ((coded & 1u) ? 0x0a000000u : 0x06000000u) | (coded >> 1);
    if ((coded & 1u) && (tables.column(member, 0) & 7u) > 1u) {
        return {};
    }
    const auto target = scope.method(image, member);
    if (target.image != image || !target.token ||
        !matches_inline_projection(scope, target, expected_projection) ||
        !intrinsic_call::throwing_placeholder(scope, target)) {
        return {};
    }
    return target;
}

MatrixCaller describe_matrix_caller(const InstantiationTable& table, Id caller,
                                    Id* remaining = nullptr) {
    if (!caller) {
        return {};
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) {
        return {};
    }
    const auto& method = table.method(caller);
    if (method.definition.image != *core || !method.definition.token ||
        (method.flags & 0x2450u) != 0 || method.vararg ||
        !method.arguments.empty() || !method.parameters.empty() ||
        !method.owner || !method.result) {
        return {};
    }
    const auto& result_type = table.type(method.result);
    if (result_type.element != 0x10u || result_type.arguments.size() != 1 ||
        result_type.open_definition) {
        return {};
    }
    const Id target_inner = result_type.arguments.front();
    const MatrixKind owner_kind = identify_matrix_type(table, method.owner);
    const MatrixKind target_kind = identify_matrix_type(table, target_inner);
    const Id expected_size = matrix_pair_size(owner_kind, target_kind, false);
    if (!expected_size) {
        return {};
    }
    const auto& image = scope.image(*core);
    const auto info = image.method(method.definition.token);
    if (!info.rva || (info.impl_flags & 0x1027u) != 0) {
        return {};
    }
    const bool from_outer = owner_kind == MatrixKind::Matrix3x2 || owner_kind == MatrixKind::Matrix4x4;
    bool readonly = false;
    if (from_outer) {
        if (info.name == "AsImpl") {
            if (method.read_only_index != 0) return {};
            readonly = false;
        } else if (info.name == "AsROImpl") {
            if (method.read_only_index != 1 || !has_in_return_modreq(scope, *core, info.signature)) {
                return {};
            }
            readonly = true;
        } else {
            return {};
        }
    } else {
        if (method.read_only_index != 0) {
            return {};
        }
        const bool ok_name = (owner_kind == MatrixKind::Matrix3x2Impl && info.name == "AsM3x2") ||
                             (owner_kind == MatrixKind::Matrix4x4Impl && info.name == "AsM4x4");
        if (!ok_name) {
            return {};
        }
    }
    const auto body = image.body(method.definition.token);
    if (body.has_eh || body.local_signature || body.il.size != (readonly ? 12u : 7u)) {
        return {};
    }
    if (remaining) {
        intrinsic_call::reserve_scans(method.definition, 0, body.il.size, *remaining);
    }
    const auto code = il::decode(body.il);
    for (const auto& ins : code) {
        if (!ins.prefixes.empty()) {
            return {};
        }
    }
    MatrixCaller result;
    result.owner = method.owner;
    result.target = target_inner;
    result.expected_size = expected_size;
    result.readonly = readonly;
    if (!readonly) {
        if (code.size() != 3u ||
            code[0].il_offset != 0u || code[0].code != Code::Ldarg || code[0].operand != 0u ||
            code[1].il_offset != 1u || code[1].code != Code::Call ||
            code[2].il_offset != 6u || code[2].code != Code::Ret) {
            return {};
        }
        if (!resolve_unsafe_spec(table, caller, code[1].operand,
                                 result.owner, result.target, Service::InlineElement).token) {
            return {};
        }
        result.cast_token = code[1].operand;
        result.cast_offset = code[1].il_offset;
        result.valid = true;
        return result;
    }
    if (code.size() != 4u ||
        code[0].il_offset != 0u || code[0].code != Code::Ldarg || code[0].operand != 0u ||
        code[1].il_offset != 1u || code[1].code != Code::Call ||
        code[2].il_offset != 6u || code[2].code != Code::Call ||
        code[3].il_offset != 11u || code[3].code != Code::Ret) {
        return {};
    }
    if (!resolve_unsafe_spec(table, caller, code[1].operand,
                             result.owner, 0u, Service::InlineBorrow).token ||
        !resolve_unsafe_spec(table, caller, code[2].operand,
                             result.owner, result.target, Service::InlineElement).token) {
        return {};
    }
    result.borrow_token = code[1].operand;
    result.borrow_offset = code[1].il_offset;
    result.cast_token = code[2].operand;
    result.cast_offset = code[2].il_offset;
    result.valid = true;
    return result;
}

bool valid_single_matrix_layout(types::InstantiationTable& table, LayoutTable& layouts,
                                Id type_id, Id expected_size) {
    const auto& stack = layouts.stack(type_id);
    const auto& storage = layouts.storage(type_id);
    if (storage.kind() != types::StorageKind::Value ||
        storage.rule() != types::LayoutRule::Sequential ||
        storage.size_bytes() != expected_size ||
        stack.layout.size_bytes() != expected_size ||
        storage.alignment_bytes() != 4u ||
        stack.layout.alignment_bytes() != 4u ||
        !storage.fully_covered() ||
        !storage.reference_offsets().empty() ||
        storage.contains_functions() ||
        !stack.borrow_offsets.empty()) {
        return false;
    }
    (void)table;
    return true;
}

bool match_target_method(const InstantiationTable& table, Id caller, Id offset,
                         Id symbol, Id expected_token, Id expected_from, Id expected_to,
                         Service expected_projection) {
    if (!symbol) {
        return false;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) {
        return false;
    }
    const auto& target = table.method(symbol);
    const bool is_borrow = expected_projection == Service::InlineBorrow;
    if (target.definition.image != *core || !(target.flags & 0x10u) || target.vararg ||
        target.parameters.size() != 1 ||
        target.arguments.size() != (is_borrow ? 1u : 2u) ||
        target.arguments.front() != expected_from ||
        target.arguments.back() != expected_to ||
        !matches_inline_projection(scope, target.definition, expected_projection) ||
        !intrinsic_call::throwing_placeholder(scope, target.definition)) {
        return false;
    }
    const auto& param = table.type(target.parameters.front());
    const auto& ret = table.type(target.result);
    if (param.element != 0x10u || param.arguments.size() != 1 ||
        param.arguments.front() != expected_from ||
        ret.element != 0x10u || ret.arguments.size() != 1 ||
        ret.arguments.front() != expected_to) {
        return false;
    }
    const Id operand = intrinsic_call::call_operand(table, caller, offset, symbol);
    return operand != 0 && operand == expected_token;
}

struct ExpectedSite {
    Service service = Service::Managed;
    Service projection = Service::Managed;
    Id from = 0;
    Id to = 0;
    Id token = 0;
    Id expected_size = 0;
    bool readonly = false;
    bool valid = false;
};

ExpectedSite match_caller_offset(const MatrixCaller& desc, Id offset) noexcept {
    if (!desc.valid) {
        return {};
    }
    if (!desc.readonly && offset == desc.cast_offset) {
        return {Service::MatrixImplView, Service::InlineElement,
                desc.owner, desc.target, desc.cast_token, desc.expected_size, false, true};
    }
    if (desc.readonly && offset == desc.borrow_offset) {
        return {Service::MatrixReadonlyBorrow, Service::InlineBorrow,
                desc.owner, desc.owner, desc.borrow_token, desc.expected_size, true, true};
    }
    if (desc.readonly && offset == desc.cast_offset) {
        return {Service::MatrixReadonlyImplView, Service::InlineElement,
                desc.owner, desc.target, desc.cast_token, desc.expected_size, true, true};
    }
    return {};
}

}  // namespace

bool is_matrix_view_caller(const InstantiationTable& table, std::uint32_t caller) {
    return describe_matrix_caller(table, caller).valid;
}

bool valid_matrix_view_layouts(InstantiationTable& table, LayoutTable& layouts,
                               std::uint32_t from, std::uint32_t to, std::uint32_t expected_size) {
    if (!from || !to || (expected_size != 24u && expected_size != 64u) ||
        !layouts.belongs_to(table)) {
        return false;
    }
    return valid_single_matrix_layout(table, layouts, from, expected_size) &&
           valid_single_matrix_layout(table, layouts, to, expected_size);
}

Service bind_matrix_view(InstantiationTable& table, LayoutTable& layouts,
                         std::uint32_t caller, ir::ManagedBinding& binding,
                         std::uint32_t offset, std::uint32_t* remaining) {
    if (!intrinsic_call::static_call(binding) || binding.service != 0 ||
        binding.parameters.size() != 1 ||
        binding.parameters[0].kind != ir::Kind::ByRef ||
        binding.parameters[0].readonly_byref ||
        binding.value.kind != ir::Kind::ByRef ||
        binding.value.readonly_byref) {
        return Service::Managed;
    }
    const auto desc = describe_matrix_caller(table, caller, remaining);
    const auto expected = match_caller_offset(desc, offset);
    if (!expected.valid || !supports_service(expected.service)) {
        return Service::Managed;
    }
    if (binding.parameters[0].type != expected.from || binding.value.type != expected.to) {
        return Service::Managed;
    }
    if (remaining) {
        const auto def = table.method(caller).definition;
        intrinsic_call::reserve_scans(
            def, offset, table.scope().image(def.image).body(def.token).il.size, *remaining);
    }
    if (!match_target_method(table, caller, offset, binding.symbol, expected.token,
                             expected.from, expected.to, expected.projection)) {
        return Service::Managed;
    }
    if (!valid_matrix_view_layouts(table, layouts, expected.from, expected.to, expected.expected_size)) {
        return Service::Managed;
    }
    if (expected.readonly) {
        binding.parameters[0].readonly_byref = true;
        binding.value.readonly_byref = true;
    }
    return expected.service;
}

bool is_matrix_view_call(InstantiationTable& table, LayoutTable& layouts,
                         std::uint32_t caller, const ir::ManagedBinding& binding,
                         std::uint32_t offset, std::uint32_t* remaining) {
    if (!intrinsic_call::static_call(binding) || binding.parameters.size() != 1) {
        return false;
    }
    const auto desc = describe_matrix_caller(table, caller, remaining);
    const auto expected = match_caller_offset(desc, offset);
    if (!expected.valid || !supports_service(expected.service)) {
        return false;
    }
    if (binding.service != 0 &&
        static_cast<Service>(binding.service) != expected.service) {
        return false;
    }
    const ir::ValueType expected_param{ir::Kind::ByRef, expected.from, expected.readonly};
    const ir::ValueType expected_value{ir::Kind::ByRef, expected.to, expected.readonly};
    if (!(binding.parameters[0] == expected_param) || !(binding.value == expected_value)) {
        return false;
    }
    if (remaining) {
        const auto def = table.method(caller).definition;
        intrinsic_call::reserve_scans(
            def, offset, table.scope().image(def.image).body(def.token).il.size, *remaining);
    }
    return match_target_method(table, caller, offset, binding.symbol, expected.token,
                               expected.from, expected.to, expected.projection) &&
           valid_matrix_view_layouts(table, layouts, expected.from, expected.to, expected.expected_size);
}

bool valid_matrix_view_site_single(const InstantiationTable& table, std::uint32_t caller,
                                   Definition caller_definition, const MatrixCaller& desc,
                                   const ir::ManagedSite& site) {
    const auto service = static_cast<Service>(site.binding.service);
    if (!caller || site.op != ir::ManagedOp::Call ||
        !is_matrix_view_service(service) || !supports_service(service) ||
        !intrinsic_call::static_call(site.binding) ||
        site.count != 1u || site.source != 1u || site.destination != 1u ||
        site.binding.parameters.size() != 1u ||
        !site.switch_targets.empty() ||
        !(site.result == site.binding.value)) {
        return false;
    }
    if (table.method(caller).definition != caller_definition) {
        return false;
    }
    const auto expected = match_caller_offset(desc, site.il_offset);
    if (!expected.valid || expected.service != service) {
        return false;
    }
    const ir::ValueType expected_param{ir::Kind::ByRef, expected.from, expected.readonly};
    const ir::ValueType expected_value{ir::Kind::ByRef, expected.to, expected.readonly};
    if (!(site.binding.parameters[0] == expected_param) ||
        !(site.binding.value == expected_value)) {
        return false;
    }
    if (!match_target_method(table, caller, site.il_offset, site.binding.symbol,
                             expected.token, expected.from, expected.to, expected.projection)) {
        return false;
    }
    // Verify exact root map: argument slot 0 (this) and active operand slot 1 (site.source).
    if (site.roots.size() != 2u) {
        return false;
    }
    bool saw_this = false;
    bool saw_source = false;
    for (const auto& root : site.roots) {
        if (root.slot == 0u) {
            if (saw_this || root.value.kind != ir::Kind::ByRef || root.value.type != desc.owner) {
                return false;
            }
            if (service == Service::MatrixImplView && root.value.readonly_byref) {
                return false;
            }
            saw_this = true;
        } else if (root.slot == site.source) {
            if (saw_source || root.value.kind != ir::Kind::ByRef || root.value.type != expected.from) {
                return false;
            }
            if (service == Service::MatrixImplView && root.value.readonly_byref) {
                return false;
            }
            if (service == Service::MatrixReadonlyImplView && !root.value.readonly_byref) {
                return false;
            }
            saw_source = true;
        } else {
            return false;
        }
    }
    return saw_this && saw_source;
}

bool valid_matrix_view_body_impl(const InstantiationTable& table, std::uint32_t caller,
                                 Definition caller_definition, const MatrixCaller& desc,
                                 const ir::CheckedMethod& checked) {
    if (!desc.valid || table.method(caller).definition != caller_definition) {
        return false;
    }
    const Id count = desc.readonly ? 4u : 3u;
    if (checked.argument_count != 1u || checked.local_count != 0u ||
        checked.slot_count != 2u || checked.init_locals || !checked.returns_value ||
        !checked.regions.empty() || !checked.locals.empty() || !checked.proofs.empty() ||
        checked.blocks.size() != 1u ||
        checked.blocks[0].first != 0u || checked.blocks[0].count != count ||
        checked.blocks[0].stack_height != 0u ||
        checked.instructions.size() != count || checked.sites.size() != count) {
        return false;
    }

    // ins[0]: Copy arg 0 (this) -> slot 1 at IL_0000.
    const auto& i0 = checked.instructions[0];
    const auto& s0 = checked.sites[0];
    const ir::ValueType owner_ref{ir::Kind::ByRef, desc.owner, false};
    if (i0.op != ir::Op::Managed || i0.x != 0u || i0.y != 0u || i0.z != 1u || i0.il_offset != 0u ||
        s0.op != ir::ManagedOp::Copy || s0.il_offset != 0u ||
        s0.source != 0u || s0.count != 1u || s0.destination != 1u ||
        !(s0.result == owner_ref) || !(s0.binding == ir::ManagedBinding{}) ||
        !s0.switch_targets.empty() ||
        s0.roots.size() != 1u || !(s0.roots[0] == ir::Root{0u, owner_ref})) {
        return false;
    }

    // ins[1]: MatrixImplView (mutable) or MatrixReadonlyBorrow (AsROImpl) at IL_0001.
    const auto& i1 = checked.instructions[1];
    const auto& s1 = checked.sites[1];
    const Service expected_s1 = desc.readonly ? Service::MatrixReadonlyBorrow : Service::MatrixImplView;
    if (i1.op != ir::Op::Managed || i1.x != 1u || i1.y != 1u || i1.z != 1u || i1.il_offset != 1u ||
        static_cast<Service>(s1.binding.service) != expected_s1 ||
        !valid_matrix_view_site_single(table, caller, caller_definition, desc, s1)) {
        return false;
    }

    // ins[2] (AsROImpl only): MatrixReadonlyImplView at IL_0006.
    if (desc.readonly) {
        const auto& i2 = checked.instructions[2];
        const auto& s2 = checked.sites[2];
        if (i2.op != ir::Op::Managed || i2.x != 1u || i2.y != 2u || i2.z != 1u || i2.il_offset != 6u ||
            static_cast<Service>(s2.binding.service) != Service::MatrixReadonlyImplView ||
            !valid_matrix_view_site_single(table, caller, caller_definition, desc, s2)) {
            return false;
        }
    }

    // Final instruction: Return slot 1 at IL_0006 (!readonly) or IL_000b (readonly).
    const Id ret_idx = count - 1u;
    const Id ret_il = desc.readonly ? 11u : 6u;
    const auto& ir_ret = checked.instructions[ret_idx];
    const auto& s_ret = checked.sites[ret_idx];
    const ir::ValueType target_ref{ir::Kind::ByRef, desc.target, desc.readonly};
    if (ir_ret.op != ir::Op::Managed || ir_ret.x != 1u || ir_ret.y != ret_idx ||
        ir_ret.z != 1u || ir_ret.il_offset != ret_il ||
        s_ret.op != ir::ManagedOp::Return || s_ret.il_offset != ret_il ||
        s_ret.source != 1u || s_ret.count != 1u || s_ret.destination != 0u ||
        !(s_ret.result == ir::ValueType{}) || !(s_ret.binding == ir::ManagedBinding{}) ||
        !s_ret.switch_targets.empty() || s_ret.roots.size() != 2u) {
        return false;
    }
    bool saw_this = false;
    bool saw_ret = false;
    for (const auto& root : s_ret.roots) {
        if (root.slot == 0u) {
            if (saw_this || root.value.kind != ir::Kind::ByRef || root.value.type != desc.owner ||
                (!desc.readonly && root.value.readonly_byref)) {
                return false;
            }
            saw_this = true;
        } else if (root.slot == 1u) {
            if (saw_ret || !(root.value == target_ref)) {
                return false;
            }
            saw_ret = true;
        } else {
            return false;
        }
    }
    return saw_this && saw_ret;
}

bool valid_matrix_view_body(const InstantiationTable& table, std::uint32_t caller,
                            Definition caller_definition, const ir::CheckedMethod& checked) {
    if (!caller || table.method(caller).definition != caller_definition) {
        return false;
    }
    const auto desc = describe_matrix_caller(table, caller);
    return valid_matrix_view_body_impl(table, caller, caller_definition, desc, checked);
}

bool valid_matrix_view_site(const InstantiationTable& table, std::uint32_t caller,
                            Definition caller_definition, const ir::ManagedSite& site,
                            const ir::CheckedMethod* checked) {
    if (!caller || table.method(caller).definition != caller_definition) {
        return false;
    }
    const auto desc = describe_matrix_caller(table, caller);
    if (!desc.valid || !valid_matrix_view_site_single(table, caller, caller_definition, desc, site)) {
        return false;
    }
    if (!checked) {
        return true;
    }
    if (!valid_matrix_view_body_impl(table, caller, caller_definition, desc, *checked)) {
        return false;
    }
    const auto service = static_cast<Service>(site.binding.service);
    const Id expected_idx = service == Service::MatrixReadonlyImplView ? 2u : 1u;
    return &site == &checked->sites[expected_idx];
}

std::uint32_t matrix_readonly_view_target(InstantiationTable& table, LayoutTable& layouts,
                                          std::uint32_t callee, std::uint32_t source_referent) {
    if (!callee || !source_referent) {
        return 0u;
    }
    const auto desc = describe_matrix_caller(table, callee);
    if (!desc.valid || !desc.readonly || desc.owner != source_referent) {
        return 0u;
    }
    if (!supports_service(Service::MatrixReadonlyBorrow) ||
        !supports_service(Service::MatrixReadonlyImplView) ||
        !valid_matrix_view_layouts(table, layouts, desc.owner, desc.target, desc.expected_size)) {
        return 0u;
    }
    return desc.target;
}

MatrixViewRuntimeInfo validate_matrix_view_runtime(InstantiationTable& table,
                                                   LayoutTable& layouts,
                                                   Service service,
                                                   const ir::ManagedSite& site) {
    if (!is_matrix_view_service(service) || !supports_service(service) ||
        static_cast<Service>(site.binding.service) != service ||
        site.op != ir::ManagedOp::Call ||
        site.count != 1u || site.source != site.destination ||
        site.binding.parameters.size() != 1u ||
        !intrinsic_call::static_call(site.binding) ||
        !(site.result == site.binding.value)) {
        return {};
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) {
        return {};
    }
    const auto& target = table.method(site.binding.symbol);
    const bool is_borrow = service == Service::MatrixReadonlyBorrow;
    const bool readonly = service == Service::MatrixReadonlyBorrow ||
                          service == Service::MatrixReadonlyImplView;
    const Service projection = is_borrow ? Service::InlineBorrow : Service::InlineElement;
    if (target.definition.image != *core || !(target.flags & 0x10u) || target.vararg ||
        target.parameters.size() != 1u ||
        target.arguments.size() != (is_borrow ? 1u : 2u) ||
        !matches_inline_projection(scope, target.definition, projection) ||
        !intrinsic_call::throwing_placeholder(scope, target.definition)) {
        return {};
    }
    const Id from = target.arguments.front();
    const Id to = target.arguments.back();
    const auto& param_type = table.type(target.parameters.front());
    const auto& ret_type = table.type(target.result);
    if (param_type.element != 0x10u || param_type.arguments.size() != 1u ||
        param_type.arguments.front() != from ||
        ret_type.element != 0x10u || ret_type.arguments.size() != 1u ||
        ret_type.arguments.front() != to) {
        return {};
    }
    const ir::ValueType expected_param{ir::Kind::ByRef, from, readonly};
    const ir::ValueType expected_value{ir::Kind::ByRef, to, readonly};
    if (!(site.binding.parameters[0] == expected_param) ||
        !(site.result == expected_value)) {
        return {};
    }
    const MatrixKind from_kind = identify_matrix_type(table, from);
    const MatrixKind to_kind = identify_matrix_type(table, to);
    if (service == Service::MatrixReadonlyImplView &&
        from_kind != MatrixKind::Matrix3x2 && from_kind != MatrixKind::Matrix4x4) {
        return {};
    }
    const Id expected_size = matrix_pair_size(from_kind, to_kind, is_borrow);
    if (!expected_size || !valid_matrix_view_layouts(table, layouts, from, to, expected_size)) {
        return {};
    }
    return {expected_size, readonly, true};
}

}  // namespace novaclr::bcl::net10
