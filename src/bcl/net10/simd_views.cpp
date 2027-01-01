#include "simd_views.h"

#include "base/kernel.h"
#include "bcl/net10/intrinsic_call.h"
#include "ir/checked.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"

#include <cstdint>
#include <string_view>

namespace novaclr::bcl::net10 {
namespace {

using Id = std::uint32_t;
using ir::Kind;
using ir::ValueType;

constexpr std::string_view intrinsics_ns = "System.Runtime.Intrinsics";
constexpr std::string_view numerics_ns = "System.Numerics";

bool matches_hex(Bytes bytes, std::string_view hex) noexcept {
    constexpr char digits[] = "0123456789abcdef";
    if (hex.size() % 2 != 0 || bytes.size != hex.size() / 2) {
        return false;
    }
    for (std::size_t i = 0; i < bytes.size; ++i) {
        if (digits[bytes.data[i] >> 4] != hex[2 * i] ||
            digits[bytes.data[i] & 15u] != hex[2 * i + 1]) {
            return false;
        }
    }
    return true;
}

bool target_corelib(const metadata::CliTables& tables) noexcept {
    return matches_hex(tables.guid(tables.column(1, 2)), "1676f84744ccdb4091dba39140060003");
}

struct SimdRule {
    SimdOp op;
    std::string_view owner;
    std::string_view name;
    std::uint32_t flags;
    std::uint32_t impl_flags;
    bool has_locals;
    std::string_view signature;
    std::string_view il;
};

constexpr SimdRule simd_rules[] = {
    {SimdOp::Vector64GetElementUnsafe, "Vector64", "GetElementUnsafe", 0x93u, 0x100u, false,
     "1001021e001015119638011e0008",
     "02280d0d002b28dc10002b03287900002b712b00001b2a"},
    {SimdOp::Vector64SetElementUnsafe, "Vector64", "SetElementUnsafe", 0x93u, 0x100u, false,
     "100103011015119638011e00081e00",
     "02280d0d002b28dc10002b03287900002b04812b00001b2a"},
    {SimdOp::Vector128GetElementUnsafe, "Vector128", "GetElementUnsafe", 0x93u, 0x100u, false,
     "1001021e001015119614011e0008",
     "02280b0d002b280c0d002b03287900002b712b00001b2a"},
    {SimdOp::Vector128SetElementUnsafe, "Vector128", "SetElementUnsafe", 0x93u, 0x100u, false,
     "100103011015119614011e00081e00",
     "02280b0d002b280c0d002b03287900002b04812b00001b2a"},
    {SimdOp::Vector128SetLowerUnsafe, "Vector128", "SetLowerUnsafe", 0x93u, 0x100u, false,
     "100102011015119614011e0015119638011e00",
     "027cc415000a280d0d002b0381f402001b2a"},
    {SimdOp::Vector128SetUpperUnsafe, "Vector128", "SetUpperUnsafe", 0x93u, 0x100u, false,
     "100102011015119614011e0015119638011e00",
     "027cc515000a280d0d002b0381f402001b2a"},
    {SimdOp::Vector64BitwiseAnd, "Vector64`1", "op_BitwiseAnd", 0x896u, 0x100u, true,
     "0002151196380113001511963801130015119638011300",
     "28de10002b120028df10002b12007cc118000a28730a002b027bc118000a037bc118000a5f55062a"},
    {SimdOp::Vector64BitwiseOr, "Vector64`1", "op_BitwiseOr", 0x896u, 0x100u, true,
     "0002151196380113001511963801130015119638011300",
     "28de10002b120028df10002b12007cc118000a28730a002b027bc118000a037bc118000a6055062a"},
    {SimdOp::Vector64ExclusiveOr, "Vector64`1", "op_ExclusiveOr", 0x896u, 0x100u, true,
     "0002151196380113001511963801130015119638011300",
     "28de10002b120028df10002b12007cc118000a28730a002b027bc118000a037bc118000a6155062a"},
    {SimdOp::Vector64OnesComplement, "Vector64`1", "op_OnesComplement", 0x896u, 0x100u, true,
     "00011511963801130015119638011300",
     "28de10002b120028df10002b12007cc118000a28730a002b027bc118000a6655062a"},
    {SimdOp::Vector128AsVector2, "Vector128", "AsVector2", 0x96u, 0x100u, false,
     "00011189b015119614010c",
     "0f0028160d002b28e507002b2a"},
    {SimdOp::Vector2AsVector128Unsafe, "Vector128", "AsVector128Unsafe", 0x96u, 0x0u, true,
     "000115119614010c1189b0",
     "120028ef0c002b120028160d002b02286607002b062a"},
    {SimdOp::Vector128AsVector3, "Vector128", "AsVector3", 0x96u, 0x100u, false,
     "00011189b415119614010c",
     "0f0028160d002b280208002b2a"},
    {SimdOp::Vector3AsVector128Unsafe, "Vector128", "AsVector128Unsafe", 0x96u, 0x0u, true,
     "000115119614010c1189b4",
     "120028ef0c002b120028160d002b02286907002b062a"},
};

Kind primitive_kind(std::uint8_t element) noexcept {
    switch (element) {
    case 0x04u: case 0x05u: case 0x06u: case 0x07u: case 0x08u: case 0x09u:
        return Kind::I32;
    case 0x0au: case 0x0bu:
        return Kind::I64;
    case 0x0cu:
        return Kind::F32;
    case 0x0du:
        return Kind::F64;
    case 0x18u: case 0x19u:
        return Kind::NativeInt;
    default:
        return Kind::Void;
    }
}

std::uint64_t normalize_loaded_lane(std::uint8_t element, std::uint64_t bits,
                                    std::uint32_t elem_size) noexcept {
    switch (element) {
    case 0x04u:
        return static_cast<std::uint32_t>(((static_cast<std::uint32_t>(bits) & 0xffu) ^ 0x80u) - 0x80u);
    case 0x05u:
        return bits & 0xffu;
    case 0x06u:
        return static_cast<std::uint32_t>(((static_cast<std::uint32_t>(bits) & 0xffffu) ^ 0x8000u) - 0x8000u);
    case 0x07u:
        return bits & 0xffffu;
    case 0x08u: case 0x09u: case 0x0cu:
        return bits & 0xffffffffu;
    case 0x0au: case 0x0bu: case 0x0du:
        return bits;
    case 0x18u:
        if (elem_size == 4u) {
            const auto low = static_cast<std::uint64_t>(static_cast<std::uint32_t>(bits));
            return low | ((low & 0x80000000ull) ? 0xffffffff00000000ull : 0ull);
        }
        return bits;
    case 0x19u:
        return elem_size == 4u ? (bits & 0xffffffffu) : bits;
    default:
        return 0;
    }
}

bool is_core_vector(const types::InstantiationTable& table, types::TypeId id,
                    std::string_view name, types::TypeId& elem_id_out) {
    if (!id) return false;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) return false;
    const auto& type = table.type(id);
    if (type.element != 0 || type.open_definition || type.arguments.size() != 1) return false;
    if (type.definition != scope.find_type(*core, intrinsics_ns, name)) return false;
    const auto elem_id = type.arguments.front();
    if (!elem_id) return false;
    const auto& elem = table.type(elem_id);
    if (elem.open_definition || !is_supported_simd_primitive(elem.element)) return false;
    elem_id_out = elem_id;
    return true;
}

bool is_core_numerics(const types::InstantiationTable& table, types::TypeId id, std::string_view name) {
    if (!id) return false;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) return false;
    const auto& type = table.type(id);
    return type.element == 0 && !type.open_definition && type.arguments.empty() &&
           type.definition == scope.find_type(*core, numerics_ns, name);
}

bool is_core_int32(const types::InstantiationTable& table, types::TypeId id) {
    if (!id) return false;
    const auto& type = table.type(id);
    return !type.open_definition && type.element == 0x08u;
}

struct VerifiedShape {
    SimdOp op = SimdOp::None;
    types::TypeId elem_type = 0;
    types::TypeId vec_type = 0;
    types::TypeId aux_type = 0;
    std::uint8_t elem_code = 0;
    std::uint32_t vec_bytes = 0;
};

bool verify_binding_shape(const types::InstantiationTable& table, const ir::ManagedBinding& binding,
                          Service expected_service, VerifiedShape& out) {
    if (!intrinsic_call::static_call(binding)) return false;
    const auto& target = table.method(binding.symbol);
    const auto op = classify_simd_op(table.scope(), target.definition);
    if (op == SimdOp::None || simd_service_for(op) != expected_service) return false;
    if (target.vararg || !(target.flags & 0x10u)) return false;
    out = {};
    out.op = op;

    switch (op) {
    case SimdOp::Vector64GetElementUnsafe:
    case SimdOp::Vector128GetElementUnsafe: {
        const bool v128 = op == SimdOp::Vector128GetElementUnsafe;
        if (target.arguments.size() != 1 || target.parameters.size() != 2 ||
            binding.parameters.size() != 2) {
            return false;
        }
        const auto elem_id = target.arguments.front();
        const auto& elem = table.type(elem_id);
        if (elem.open_definition || !is_supported_simd_primitive(elem.element)) return false;
        const auto& p0 = table.type(target.parameters[0]);
        if (p0.element != 0x10u || p0.arguments.size() != 1) return false;
        types::TypeId vec_elem = 0;
        const auto vec_type = p0.arguments.front();
        if (!is_core_vector(table, vec_type, v128 ? "Vector128`1" : "Vector64`1", vec_elem) ||
            vec_elem != elem_id || !is_core_int32(table, target.parameters[1]) ||
            target.result != elem_id) {
            return false;
        }
        const ValueType exp0{Kind::ByRef, vec_type, true};
        const ValueType exp1{Kind::I32, target.parameters[1], false};
        const ValueType exp_res{primitive_kind(elem.element), elem_id, false};
        if (!(binding.parameters[0] == exp0) || !(binding.parameters[1] == exp1) ||
            !(binding.value == exp_res)) {
            return false;
        }
        out.elem_type = elem_id;
        out.vec_type = vec_type;
        out.elem_code = elem.element;
        out.vec_bytes = v128 ? 16u : 8u;
        return true;
    }
    case SimdOp::Vector64SetElementUnsafe:
    case SimdOp::Vector128SetElementUnsafe: {
        const bool v128 = op == SimdOp::Vector128SetElementUnsafe;
        if (target.arguments.size() != 1 || target.parameters.size() != 3 ||
            binding.parameters.size() != 3 || table.type(target.result).element != 0x01u) {
            return false;
        }
        const auto elem_id = target.arguments.front();
        const auto& elem = table.type(elem_id);
        if (elem.open_definition || !is_supported_simd_primitive(elem.element)) return false;
        const auto& p0 = table.type(target.parameters[0]);
        if (p0.element != 0x10u || p0.arguments.size() != 1) return false;
        types::TypeId vec_elem = 0;
        const auto vec_type = p0.arguments.front();
        if (!is_core_vector(table, vec_type, v128 ? "Vector128`1" : "Vector64`1", vec_elem) ||
            vec_elem != elem_id || !is_core_int32(table, target.parameters[1]) ||
            target.parameters[2] != elem_id) {
            return false;
        }
        const ValueType exp0{Kind::ByRef, vec_type, false};
        const ValueType exp1{Kind::I32, target.parameters[1], false};
        const ValueType exp2{primitive_kind(elem.element), elem_id, false};
        if (!(binding.parameters[0] == exp0) || !(binding.parameters[1] == exp1) ||
            !(binding.parameters[2] == exp2) || !(binding.value == ValueType{})) {
            return false;
        }
        out.elem_type = elem_id;
        out.vec_type = vec_type;
        out.elem_code = elem.element;
        out.vec_bytes = v128 ? 16u : 8u;
        return true;
    }
    case SimdOp::Vector128SetLowerUnsafe:
    case SimdOp::Vector128SetUpperUnsafe: {
        if (target.arguments.size() != 1 || target.parameters.size() != 2 ||
            binding.parameters.size() != 2 || table.type(target.result).element != 0x01u) {
            return false;
        }
        const auto elem_id = target.arguments.front();
        const auto& elem = table.type(elem_id);
        if (elem.open_definition || !is_supported_simd_primitive(elem.element)) return false;
        const auto& p0 = table.type(target.parameters[0]);
        if (p0.element != 0x10u || p0.arguments.size() != 1) return false;
        const auto v128_type = p0.arguments.front();
        const auto v64_type = target.parameters[1];
        types::TypeId e128 = 0, e64 = 0;
        if (!is_core_vector(table, v128_type, "Vector128`1", e128) || e128 != elem_id ||
            !is_core_vector(table, v64_type, "Vector64`1", e64) || e64 != elem_id) {
            return false;
        }
        const ValueType exp0{Kind::ByRef, v128_type, false};
        const ValueType exp1{Kind::Value, v64_type, false};
        if (!(binding.parameters[0] == exp0) || !(binding.parameters[1] == exp1) ||
            !(binding.value == ValueType{})) {
            return false;
        }
        out.elem_type = elem_id;
        out.vec_type = v128_type;
        out.aux_type = v64_type;
        out.elem_code = elem.element;
        out.vec_bytes = 16u;
        return true;
    }
    case SimdOp::Vector64BitwiseAnd:
    case SimdOp::Vector64BitwiseOr:
    case SimdOp::Vector64ExclusiveOr:
    case SimdOp::Vector64OnesComplement: {
        const std::size_t arity = op == SimdOp::Vector64OnesComplement ? 1u : 2u;
        if (!target.arguments.empty() || target.parameters.size() != arity ||
            binding.parameters.size() != arity) {
            return false;
        }
        types::TypeId elem_id = 0;
        const auto v64_type = target.owner;
        if (!is_core_vector(table, v64_type, "Vector64`1", elem_id) ||
            target.result != v64_type) {
            return false;
        }
        const ValueType exp{Kind::Value, v64_type, false};
        if (!(binding.value == exp)) return false;
        for (std::size_t i = 0; i < arity; ++i) {
            if (target.parameters[i] != v64_type || !(binding.parameters[i] == exp)) {
                return false;
            }
        }
        out.elem_type = elem_id;
        out.vec_type = v64_type;
        out.elem_code = table.type(elem_id).element;
        out.vec_bytes = 8u;
        return true;
    }
    case SimdOp::Vector128AsVector2:
    case SimdOp::Vector2AsVector128Unsafe:
    case SimdOp::Vector128AsVector3:
    case SimdOp::Vector3AsVector128Unsafe: {
        if (!target.arguments.empty() || target.parameters.size() != 1 ||
            binding.parameters.size() != 1) {
            return false;
        }
        const bool to_numerics = op == SimdOp::Vector128AsVector2 || op == SimdOp::Vector128AsVector3;
        const bool is_v3 = op == SimdOp::Vector128AsVector3 || op == SimdOp::Vector3AsVector128Unsafe;
        const auto v128_type = to_numerics ? target.parameters[0] : target.result;
        const auto num_type = to_numerics ? target.result : target.parameters[0];
        types::TypeId elem_id = 0;
        if (!is_core_vector(table, v128_type, "Vector128`1", elem_id) ||
            table.type(elem_id).element != 0x0cu ||
            !is_core_numerics(table, num_type, is_v3 ? "Vector3" : "Vector2")) {
            return false;
        }
        const ValueType exp_in{Kind::Value, target.parameters[0], false};
        const ValueType exp_out{Kind::Value, target.result, false};
        if (!(binding.parameters[0] == exp_in) || !(binding.value == exp_out)) {
            return false;
        }
        out.elem_type = elem_id;
        out.vec_type = v128_type;
        out.aux_type = num_type;
        out.elem_code = 0x0cu;
        out.vec_bytes = 16u;
        return true;
    }
    default:
        return false;
    }
}

void require_clean_layout(const types::ManagedLayout& layout, std::uint32_t expected_bytes) {
    if (layout.kind() != types::StorageKind::Value || layout.size_bytes() != expected_bytes ||
        !layout.reference_offsets().empty() || layout.contains_functions()) {
        throw Failure{Error::Unsupported, "SIMD layout contract mismatch"};
    }
}

vm::ManagedAddress require_simd_storage(const vm::ManagedAddress& addr, std::uint32_t vec_bytes,
                                        bool writable) {
    if (addr.only_zero() || addr.staged_zero_window()) {
        throw Failure{Error::Unsupported, "Restricted SIMD address cannot be accessed"};
    }
    if (addr.is_null()) {
        throw vm::ObjectFault{vm::FaultKind::NullReference};
    }
    if (writable && !addr.writable_storage()) {
        throw Failure{Error::Unsupported, "Cannot write to read-only SIMD storage"};
    }
    if (addr.size_bytes() < vec_bytes) {
        throw Failure{Error::Unsupported, "SIMD storage shorter than vector layout"};
    }
    const auto whole = addr.slice(0, vec_bytes);
    if (whole.contains_reference() || whole.contains_function()) {
        throw Failure{Error::Unsupported, "SIMD vector overlaps managed reference or function pointer"};
    }
    return whole;
}

bool matches_simd_call_site(const types::InstantiationTable& table, Id caller,
                            Id il_offset, Id symbol) {
    const auto& source = table.method(caller);
    const auto& target = table.method(symbol);
    const auto caller_img = source.definition.image;
    const auto& scope = table.scope();
    const auto& image = scope.image(caller_img);
    const auto body = image.body(source.definition.token).il;
    for (const auto& ins : il::decode(body)) {
        if (ins.il_offset != il_offset) continue;
        if (ins.code != il::Code::Call || !ins.prefixes.empty()) return false;
        if (!target.arguments.empty()) {
            return intrinsic_call::method_spec(table, caller, ins, symbol);
        }
        const auto tag = ins.operand >> 24;
        if (tag == 0x06u) {
            if (caller_img != target.definition.image || ins.operand != target.definition.token) {
                return false;
            }
            const auto& owner = table.type(target.owner);
            return owner.arguments.empty() || source.owner == target.owner;
        }
        if (tag == 0x0au) {
            const auto& tables = image.tables();
            const auto parent_coded = tables.column(ins.operand, 0);
            const auto parent_tag = parent_coded & 7u;
            const auto& owner = table.type(target.owner);
            if (owner.arguments.empty()) {
                return (parent_tag == 0u || parent_tag == 1u) &&
                       scope.method(caller_img, ins.operand) == target.definition;
            }
            // Group 2 (Vector64<T> bitwise): authenticate MemberRef parent TypeSpec,
            // exact method name, and exact Vector64<!0> signature without calling
            // scope.method() (which only accepts TypeDef/TypeRef parents).
            if (parent_tag != 4u) return false;
            const auto typespec = 0x1b000000u | (parent_coded >> 3);
            const auto sig = metadata::parse_signature(
                tables.blob(tables.column(typespec, 0)), metadata::SignatureKind::TypeSpec);
            if (sig.return_type.element != 0x15u || sig.return_type.pinned ||
                !sig.return_type.modifiers.empty() || sig.return_type.children.size() != 1u ||
                scope.type(caller_img, sig.return_type.token) != owner.definition ||
                !intrinsic_call::argument(table, source, sig.return_type.children.front(),
                                          owner.arguments.front())) {
                return false;
            }
            const auto target_info = scope.image(target.definition.image).method(target.definition.token);
            if (tables.string(tables.column(ins.operand, 1)) != target_info.name) return false;
            const auto msig = metadata::parse_signature(
                tables.blob(tables.column(ins.operand, 2)), metadata::SignatureKind::MemberRef);
            if (msig.calling_convention != 0u || msig.generic_count != 0u ||
                msig.parameters.size() != target.parameters.size()) {
                return false;
            }
            const auto is_self_v64 = [&](const metadata::TypeSignature& ts) {
                return ts.element == 0x15u && !ts.pinned && ts.modifiers.empty() &&
                       ts.children.size() == 1u &&
                       scope.type(caller_img, ts.token) == owner.definition &&
                       !ts.children.front().pinned && ts.children.front().modifiers.empty() &&
                       ts.children.front().element == 0x13u && ts.children.front().index == 0u;
            };
            if (!is_self_v64(msig.return_type)) return false;
            for (const auto& p : msig.parameters) {
                if (!is_self_v64(p)) return false;
            }
            return true;
        }
        return false;
    }
    return false;
}

void require_site(bool ok) {
    if (!ok) {
        throw Failure{Error::InternalError, "Invalid checked SIMD service site"};
    }
}

}  // namespace

SimdOp classify_simd_op(const types::BindingScope& scope, types::Definition method) {
    if (scope.core_library() != method.image || !scope.is_framework(method.image) ||
        (method.token >> 24) != 6u) {
        return SimdOp::None;
    }
    const auto& image = scope.image(method.image);
    const auto& tables = image.tables();
    const auto rid = method.token & 0x00ffffffu;
    if (!rid || rid > tables.rows(6) || !target_corelib(tables)) {
        return SimdOp::None;
    }
    const auto info = image.method(method.token);
    if (!info.rva || tables.string(tables.column(info.owner, 2)) != intrinsics_ns) {
        return SimdOp::None;
    }
    const auto owner_name = tables.string(tables.column(info.owner, 1));
    for (const auto& rule : simd_rules) {
        if (info.name != rule.name || owner_name != rule.owner ||
            info.flags != rule.flags || info.impl_flags != rule.impl_flags ||
            !matches_hex(info.signature, rule.signature)) {
            continue;
        }
        const auto body = image.body(method.token);
        if (body.has_eh || (body.local_signature != 0) != rule.has_locals ||
            !matches_hex(body.il, rule.il)) {
            return SimdOp::None;
        }
        return rule.op;
    }
    return SimdOp::None;
}

Service simd_service_for(SimdOp op) noexcept {
    switch (op) {
    case SimdOp::Vector64GetElementUnsafe:
    case SimdOp::Vector128GetElementUnsafe:
        return Service::SimdLaneGet;
    case SimdOp::Vector64SetElementUnsafe:
    case SimdOp::Vector128SetElementUnsafe:
        return Service::SimdLaneSet;
    case SimdOp::Vector128SetLowerUnsafe:
    case SimdOp::Vector128SetUpperUnsafe:
        return Service::SimdHalfSet;
    case SimdOp::Vector64BitwiseAnd:
    case SimdOp::Vector64BitwiseOr:
    case SimdOp::Vector64ExclusiveOr:
    case SimdOp::Vector64OnesComplement:
        return Service::SimdBitwise64;
    case SimdOp::Vector128AsVector2:
    case SimdOp::Vector2AsVector128Unsafe:
    case SimdOp::Vector128AsVector3:
    case SimdOp::Vector3AsVector128Unsafe:
        return Service::SimdVectorCast;
    default:
        return Service::Managed;
    }
}

bool is_simd_service(Service service) noexcept {
    switch (service) {
    case Service::SimdLaneGet:
    case Service::SimdLaneSet:
    case Service::SimdHalfSet:
    case Service::SimdBitwise64:
    case Service::SimdVectorCast:
        return true;
    default:
        return false;
    }
}

bool simd_readonly_receiver(const types::BindingScope& scope, types::Definition method) {
    const auto op = classify_simd_op(scope, method);
    return op == SimdOp::Vector64GetElementUnsafe || op == SimdOp::Vector128GetElementUnsafe;
}

void validate_simd_binding(types::InstantiationTable& table, types::LayoutTable& layouts,
                           const ir::ManagedBinding& binding, Service service) {
    VerifiedShape shape;
    if (!verify_binding_shape(table, binding, service, shape)) {
        throw Failure{Error::Unsupported, "Unsupported SIMD primitive or call shape"};
    }
    require_clean_layout(layouts.storage(shape.vec_type), shape.vec_bytes);
    const auto& elem_layout = layouts.storage(shape.elem_type);
    const auto elem_size = elem_layout.size_bytes();
    if (!(elem_size == 1u || elem_size == 2u || elem_size == 4u || elem_size == 8u) ||
        shape.vec_bytes % elem_size != 0 || !elem_layout.reference_offsets().empty() ||
        elem_layout.contains_functions()) {
        throw Failure{Error::Unsupported, "Unsupported SIMD element layout"};
    }
    if (shape.aux_type) {
        std::uint32_t expected_aux = 8u;
        if (shape.op == SimdOp::Vector128AsVector3 || shape.op == SimdOp::Vector3AsVector128Unsafe) {
            expected_aux = 12u;
        }
        require_clean_layout(layouts.storage(shape.aux_type), expected_aux);
    }
}

bool valid_simd_service_site(const types::InstantiationTable& table, std::uint32_t caller,
                             types::Definition caller_definition, const ir::ManagedSite& site) {
    const auto service = static_cast<Service>(site.binding.service);
    if (!is_simd_service(service) || !supports_service(service)) return false;
    if (!caller || site.op != ir::ManagedOp::Call ||
        !(site.result == site.binding.value) ||
        site.count != site.binding.parameters.size() ||
        site.source > UINT32_MAX - site.count) {
        return false;
    }
    if (table.method(caller).definition != caller_definition) return false;
    const bool is_void = service == Service::SimdLaneSet || service == Service::SimdHalfSet;
    if (!is_void && site.destination != site.source) return false;

    VerifiedShape shape;
    if (!verify_binding_shape(table, site.binding, service, shape)) return false;

    // Require an exact root entry for every ByRef and Value parameter slot.
    // Writable parameters require readonly_byref == false on the live root too.
    for (Id i = 0; i < site.count; ++i) {
        const auto& param = site.binding.parameters[i];
        if (param.kind != Kind::ByRef && param.kind != Kind::Value) continue;
        const Id slot = site.source + i;
        bool matched = false;
        for (const auto& root : site.roots) {
            if (root.slot != slot) continue;
            if (matched || root.value.kind != param.kind || root.value.type != param.type ||
                (root.value.readonly_byref && !param.readonly_byref)) {
                return false;
            }
            matched = true;
        }
        if (!matched) return false;
    }

    return matches_simd_call_site(table, caller, site.il_offset, site.binding.symbol);
}

void execute_simd_service(const ir::ManagedSite& site, vm::ManagedValues& values,
                          vm::ManagedHeap& heap, types::LayoutTable& layouts) {
    const auto service = static_cast<Service>(site.binding.service);
    require_site(is_simd_service(service) && supports_service(service));
    require_site(site.op == ir::ManagedOp::Call && site.result == site.binding.value &&
                 site.count == site.binding.parameters.size() &&
                 site.source <= UINT32_MAX - site.count &&
                 values.belongs_to(heap.heap()) && &heap.layouts() == &layouts);

    auto& table = heap.instances();
    VerifiedShape shape;
    require_site(verify_binding_shape(table, site.binding, service, shape));

    const auto& vec_layout = layouts.storage(shape.vec_type);
    require_clean_layout(vec_layout, shape.vec_bytes);

    switch (shape.op) {
    case SimdOp::Vector64GetElementUnsafe:
    case SimdOp::Vector128GetElementUnsafe: {
        const auto& elem_layout = layouts.storage(shape.elem_type);
        const auto elem_size = elem_layout.size_bytes();
        require_site((elem_size == 1u || elem_size == 2u || elem_size == 4u || elem_size == 8u) &&
                     shape.vec_bytes % elem_size == 0 &&
                     elem_layout.reference_offsets().empty() && !elem_layout.contains_functions());
        const auto count = shape.vec_bytes / elem_size;
        const auto whole = require_simd_storage(values.address(site.source), shape.vec_bytes, false);
        const auto index = static_cast<std::uint32_t>(values.load_bits(site.source + 1));
        if (index >= count) {
            throw Failure{Error::Unsupported, "SIMD lane index out of range"};
        }
        const auto lane = whole.slice(index * elem_size, elem_size);
        const auto bits = normalize_loaded_lane(shape.elem_code, lane.load_bits(), elem_size);
        values.set_bits(site.destination, bits);
        return;
    }
    case SimdOp::Vector64SetElementUnsafe:
    case SimdOp::Vector128SetElementUnsafe: {
        const auto& elem_layout = layouts.storage(shape.elem_type);
        const auto elem_size = elem_layout.size_bytes();
        require_site((elem_size == 1u || elem_size == 2u || elem_size == 4u || elem_size == 8u) &&
                     shape.vec_bytes % elem_size == 0 &&
                     elem_layout.reference_offsets().empty() && !elem_layout.contains_functions());
        const auto count = shape.vec_bytes / elem_size;
        const auto whole = require_simd_storage(values.address(site.source), shape.vec_bytes, true);
        const auto index = static_cast<std::uint32_t>(values.load_bits(site.source + 1));
        if (index >= count) {
            throw Failure{Error::Unsupported, "SIMD lane index out of range"};
        }
        const auto lane = whole.slice(index * elem_size, elem_size);
        lane.store_bits(values.load_bits(site.source + 2));
        return;
    }
    case SimdOp::Vector128SetLowerUnsafe:
    case SimdOp::Vector128SetUpperUnsafe: {
        const auto& v64_layout = layouts.storage(shape.aux_type);
        require_clean_layout(v64_layout, 8u);
        const auto whole = require_simd_storage(values.address(site.source), shape.vec_bytes, true);
        const std::uint32_t offset = shape.op == SimdOp::Vector128SetUpperUnsafe ? 8u : 0u;
        const auto half = whole.slice(offset, 8u);
        const std::uint64_t src_bits = values.local(site.source + 1, v64_layout).slice(0, 8u).load_bits();
        half.store_bits(src_bits);
        return;
    }
    case SimdOp::Vector64BitwiseAnd:
    case SimdOp::Vector64BitwiseOr:
    case SimdOp::Vector64ExclusiveOr:
    case SimdOp::Vector64OnesComplement: {
        const bool unary = shape.op == SimdOp::Vector64OnesComplement;
        const std::uint64_t a = values.local(site.source, vec_layout).slice(0, 8u).load_bits();
        const std::uint64_t b = unary
            ? 0ull : values.local(site.source + 1, vec_layout).slice(0, 8u).load_bits();
        std::uint64_t out = 0;
        if (shape.op == SimdOp::Vector64BitwiseAnd) out = a & b;
        else if (shape.op == SimdOp::Vector64BitwiseOr) out = a | b;
        else if (shape.op == SimdOp::Vector64ExclusiveOr) out = a ^ b;
        else out = ~a;
        values.set_value(site.destination, vec_layout);
        values.local(site.destination, vec_layout).slice(0, 8u).store_bits(out);
        return;
    }
    case SimdOp::Vector128AsVector2: {
        const auto& v2_layout = layouts.storage(shape.aux_type);
        require_clean_layout(v2_layout, 8u);
        const std::uint64_t lo = values.local(site.source, vec_layout).slice(0, 8u).load_bits();
        values.set_value(site.destination, v2_layout);
        values.local(site.destination, v2_layout).slice(0, 8u).store_bits(lo);
        return;
    }
    case SimdOp::Vector2AsVector128Unsafe: {
        const auto& v2_layout = layouts.storage(shape.aux_type);
        require_clean_layout(v2_layout, 8u);
        // OOB guard: read strictly 8B from Vector2 and deterministically zero-fill [8..16).
        const std::uint64_t lo = values.local(site.source, v2_layout).slice(0, 8u).load_bits();
        values.set_value(site.destination, vec_layout);
        const auto dst = values.local(site.destination, vec_layout);
        dst.slice(0, 8u).store_bits(lo);
        dst.slice(8u, 8u).store_bits(0ull);
        return;
    }
    case SimdOp::Vector128AsVector3: {
        const auto& v3_layout = layouts.storage(shape.aux_type);
        require_clean_layout(v3_layout, 12u);
        const auto src = values.local(site.source, vec_layout);
        const std::uint64_t lo = src.slice(0, 8u).load_bits();
        const auto hi = static_cast<std::uint32_t>(src.slice(8u, 4u).load_bits());
        values.set_value(site.destination, v3_layout);
        const auto dst = values.local(site.destination, v3_layout);
        dst.slice(0, 8u).store_bits(lo);
        dst.slice(8u, 4u).store_bits(hi);
        return;
    }
    case SimdOp::Vector3AsVector128Unsafe: {
        const auto& v3_layout = layouts.storage(shape.aux_type);
        require_clean_layout(v3_layout, 12u);
        // OOB guard: read strictly 12B from Vector3 and deterministically zero-fill lane 3 [12..16).
        const auto src = values.local(site.source, v3_layout);
        const std::uint64_t lo = src.slice(0, 8u).load_bits();
        const auto hi = static_cast<std::uint32_t>(src.slice(8u, 4u).load_bits());
        values.set_value(site.destination, vec_layout);
        const auto dst = values.local(site.destination, vec_layout);
        dst.slice(0, 8u).store_bits(lo);
        dst.slice(8u, 4u).store_bits(hi);
        dst.slice(12u, 4u).store_bits(0u);
        return;
    }
    default:
        throw Failure{Error::InternalError, "Unknown SIMD service operation"};
    }
}

}  // namespace novaclr::bcl::net10
