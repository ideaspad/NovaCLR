#ifndef NOVACLR_BCL_NET10_READ_VIEW_H
#define NOVACLR_BCL_NET10_READ_VIEW_H

#include "bit_cast.h"
#include "intrinsic_call.h"
#include "service_catalog.h"
#include "span_return.h"
#include "string_constructor.h"
#include "type_query_internal.h"

namespace novaclr::bcl::net10 {
namespace read_view_detail {

inline bool has_disallowed_struct_attr(const types::BindingScope& scope, types::Definition def) {
    const auto& image = scope.image(def.image);
    const auto& tables = image.tables();
    const auto rows = tables.rows(12);
    if (!rows) return false;
    const auto byref_attr = scope.find_type(def.image, "System.Runtime.CompilerServices",
                                            "IsByRefLikeAttribute").token;
    const auto inline_attr = scope.find_type(def.image, "System.Runtime.CompilerServices",
                                             "InlineArrayAttribute").token;
    const auto parent = ((def.token & 0x00ffffffu) << 5) | 3u;
    std::uint32_t lo = 1;
    std::uint32_t hi = rows + 1;
    while (lo < hi) {
        const auto mid = lo + (hi - lo) / 2;
        if (tables.column(0x0c000000u | mid, 0) < parent) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    for (auto row = lo; row <= rows; ++row) {
        const auto token = 0x0c000000u | row;
        if (tables.column(token, 0) != parent) break;
        const auto coded = tables.column(token, 1);
        const auto tag = coded & 7u;
        std::uint32_t owner = 0;
        if (tag == 2) {
            const auto ctor = 0x06000000u | (coded >> 3);
            if ((coded >> 3) && (coded >> 3) <= tables.rows(6)) {
                owner = image.method(ctor).owner;
            }
        } else if (tag == 3) {
            const auto ctor = 0x0a000000u | (coded >> 3);
            if ((coded >> 3) && (coded >> 3) <= tables.rows(10) &&
                (tables.column(ctor, 0) & 7u) <= 1u) {
                const auto resolved = scope.method(def.image, ctor);
                if (resolved.image == def.image) {
                    owner = image.method(resolved.token).owner;
                }
            }
        }
        if (owner && (owner == byref_attr || owner == inline_attr)) return true;
    }
    return false;
}

inline bool array_byte_slice_site(const types::InstantiationTable& table, types::MethodId caller,
                                  const ir::ManagedSite& site, std::uint32_t expected_service) {
    if (site.op != ir::ManagedOp::ElementAddress || site.count != 2 ||
        site.source != site.destination || site.binding.service != expected_service) {
        return false;
    }
    const auto def = table.method(caller).definition;
    const auto& scope = table.scope();
    if (def.image != scope.core_library() || !scope.is_framework(def.image) ||
        !site.binding.symbol || !site.binding.owner.type) {
        return false;
    }
    const auto byte_type = site.binding.symbol;
    const auto& elem = table.type(byte_type);
    const auto& arr = table.type(site.binding.owner.type);
    if (elem.element != 5 || !elem.arguments.empty() ||
        arr.element != 0x1d || arr.arguments.size() != 1 || arr.arguments[0] != byte_type) {
        return false;
    }
    ir::ManagedBinding expected;
    expected.symbol = byte_type;
    expected.owner = {ir::Kind::Ref, site.binding.owner.type};
    expected.value = {ir::Kind::I32, byte_type};
    expected.service = expected_service;
    if (!(site.binding == expected) ||
        !(site.result == ir::ValueType{ir::Kind::ByRef, byte_type})) {
        return false;
    }
    bool has_array_root = false;
    for (const auto& root : site.roots) {
        if (root.slot == site.source) {
            if (!(root.value == expected.owner)) return false;
            has_array_root = true;
        } else if (root.slot == site.source + 1) {
            return false;
        }
    }
    return has_array_root;
}

inline bool array_byte_slice_il(const types::InstantiationTable& table, types::MethodId caller,
                                std::uint32_t il_offset, types::MethodId read_symbol = 0,
                                std::uint32_t* remaining = nullptr) {
    const auto def = table.method(caller).definition;
    const auto& scope = table.scope();
    const auto& image = scope.image(def.image);
    const auto& tables = image.tables();
    const auto body = image.body(def.token);
    if (remaining) {
        intrinsic_call::reserve_scans(def, il_offset, body.il.size, *remaining);
    }
    const auto byte_def = scope.find_type(def.image, "System", "Byte");
    const auto code = il::decode(body.il);
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto& ins = code[i];
        if (ins.il_offset != il_offset) continue;
        const auto op_table = ins.operand >> 24;
        if (ins.code != il::Code::Ldelema || !ins.prefixes.empty() ||
            (op_table != 0x01 && op_table != 0x02) ||
            scope.type(def.image, ins.operand) != byte_def) {
            return false;
        }
        if (i + 1 >= code.size()) return false;
        const auto& next = code[i + 1];
        const auto spec_rid = next.operand & 0x00ffffffu;
        if (next.il_offset != il_offset + 5 || next.code != il::Code::Call ||
            !next.prefixes.empty() || (next.operand >> 24) != 0x2b ||
            !spec_rid || spec_rid > tables.rows(0x2b)) {
            return false;
        }
        if (read_symbol) {
            return intrinsic_call::method_spec(table, caller, next, read_symbol);
        }
        const auto raw = tables.column(next.operand, 0);
        const auto member = ((raw & 1u) ? 0x0a000000u : 0x06000000u) | (raw >> 1);
        if ((raw & 1u) && (tables.column(member, 0) & 7u) > 1u) return false;
        const auto target_def = scope.method(def.image, member);
        return classify_service(scope, target_def, {Service::ReadUnaligned}) == Service::ReadUnaligned;
    }
    return false;
}

inline std::uint32_t uniform_primitive_struct_width(const types::InstantiationTable& table,
                                                    types::TypeId type_id) {
    if (!type_id) return 0;
    const auto& type = table.type(type_id);
    if (type.element || type.open_definition || !type.arguments.empty() || !type.definition.token) {
        return 0;
    }
    const auto& scope = table.scope();
    const auto def = type.definition;
    if (def.image != scope.core_library() || !scope.is_framework(def.image) ||
        !table.is_value_type(type_id)) {
        return 0;
    }
    const auto& tables = scope.image(def.image).tables();
    const auto rid = def.token & 0x00ffffffu;
    if (!rid || rid > tables.rows(2)) return 0;
    const auto flags = tables.column(def.token, 0);
    if ((flags & 0x20u) != 0 || (flags & 0x18u) != 0x08u) return 0;
    const auto extends = tables.column(def.token, 3);
    const auto vt = scope.find_type(def.image, "System", "ValueType").token;
    if ((extends & 3u) != 0 || (0x02000000u | (extends >> 2)) != vt) return 0;
    for (std::uint32_t i = 1; i <= tables.rows(15); ++i) {
        if (tables.column(0x0f000000u | i, 2) == rid) return 0;
    }
    if (has_disallowed_struct_attr(scope, def)) return 0;
    const auto first = tables.column(def.token, 4);
    const auto end = rid == tables.rows(2) ? tables.rows(4) + 1 : tables.column(def.token + 1, 4);
    std::uint32_t common_width = 0;
    std::uint32_t instance_fields = 0;
    for (auto row = first; row < end; ++row) {
        const auto field = 0x04000000u | row;
        const auto fflags = tables.column(field, 0);
        if (fflags & 0x10u) continue;
        if (fflags & 0x0140u) return 0;
        const auto sig = tables.blob(tables.column(field, 2));
        if (sig.size != 2 || sig.data[0] != 0x06) return 0;
        std::uint32_t width = 0;
        switch (sig.data[1]) {
        case 0x04: case 0x05: width = 1; break;
        case 0x03: case 0x06: case 0x07: width = 2; break;
        case 0x08: case 0x09: case 0x0c: width = 4; break;
        case 0x0a: case 0x0b: case 0x0d: width = 8; break;
        default: return 0;
        }
        if (common_width && common_width != width) return 0;
        common_width = width;
        ++instance_fields;
    }
    return instance_fields > 0 ? common_width : 0;
}

inline bool exact_single_root(const ir::ManagedSite& site, ir::ValueType expected) {
    bool matched = false;
    for (const auto& root : site.roots) {
        if (root.slot != site.source) continue;
        if (matched || !(root.value == expected)) return false;
        matched = true;
    }
    return matched;
}

inline bool is_readonly_span_ref_call(const types::BindingScope& scope, std::uint32_t core,
                                      const metadata::CliTables& tables, const il::Decoded& ins) {
    if (ins.code != il::Code::Call || !ins.prefixes.empty() || (ins.operand >> 24) != 0x2bu) {
        return false;
    }
    const auto rid = ins.operand & 0x00ffffffu;
    if (!rid || rid > tables.rows(0x2bu)) return false;
    const auto base = tables.column(ins.operand, 0);
    const auto member = ((base & 1u) ? 0x0a000000u : 0x06000000u) | (base >> 1);
    if ((base & 1u) && (tables.column(member, 0) & 7u) > 1u) return false;
    return scope.method(core, member) == types::Definition{core, 0x06007bafu};
}

inline bool is_unsafe_add_call(const types::BindingScope& scope, std::uint32_t core,
                               const metadata::CliTables& tables, const il::Decoded& ins) {
    if (ins.code != il::Code::Call || !ins.prefixes.empty() || (ins.operand >> 24) != 0x2bu) {
        return false;
    }
    const auto rid = ins.operand & 0x00ffffffu;
    if (!rid || rid > tables.rows(0x2bu)) return false;
    const auto base = tables.column(ins.operand, 0);
    const auto member = ((base & 1u) ? 0x0a000000u : 0x06000000u) | (base >> 1);
    if ((base & 1u) && (tables.column(member, 0) & 7u) > 1u) return false;
    const auto target = scope.method(core, member);
    const auto svc = classify_service(scope, target);
    return svc == Service::AddInt32 || svc == Service::AddNativeInt ||
           svc == Service::AddNativeUInt || svc == Service::AddBytesNativeInt ||
           svc == Service::AddBytesNativeUInt;
}

// True when a CoreLib Unsafe.As site at `offset` consumes a ref directly produced
// by MemoryMarshal.GetReference<T>(ReadOnlySpan<T>) (0x06007baf) or shifted by an
// intervening Unsafe.Add* with a pure scalar offset expression in the same block.
// Such sites must bind to Service::ReadonlyBytes (stripping write permission)
// so readonly_bytes::verify_readonly_ref can prove read-only consumption.
inline bool preceded_by_readonly_span_ref(const types::InstantiationTable& table,
                                          types::MethodId caller, std::uint32_t offset,
                                          std::uint32_t* remaining = nullptr) {
    const auto source = table.method(caller).definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core)) return false;
    const auto& image = scope.image(*core);
    const auto& tables = image.tables();
    const auto body = image.body(source.token);
    if (remaining) {
        intrinsic_call::reserve_scans(source, offset, body.il.size, *remaining);
    }
    const auto code = il::decode(body.il);
    for (std::size_t i = 1; i < code.size(); ++i) {
        if (code[i].il_offset != offset) continue;
        if (is_readonly_span_ref_call(scope, *core, tables, code[i - 1])) {
            return true;
        }
        if (!is_unsafe_add_call(scope, *core, tables, code[i - 1])) {
            return false;
        }
        std::uint32_t needed = 1;
        std::size_t steps = 0;
        std::size_t j = i - 1;
        while (j > 0 && needed > 0 && steps < 16u) {
            --j;
            ++steps;
            const auto& ins = code[j];
            if (!ins.prefixes.empty()) return false;
            switch (ins.code) {
            case il::Code::Ldarg:
            case il::Code::Ldloc:
            case il::Code::LdcI4:
            case il::Code::LdcI8:
            case il::Code::Sizeof:
                --needed;
                break;
            case il::Code::ConvI:
            case il::Code::ConvU:
            case il::Code::ConvI4:
            case il::Code::ConvI8:
            case il::Code::ConvU4:
            case il::Code::ConvU8:
            case il::Code::Neg:
                break;
            case il::Code::Add:
            case il::Code::Sub:
            case il::Code::Mul:
                ++needed;
                break;
            default:
                return false;
            }
        }
        return needed == 0 && j > 0 && is_readonly_span_ref_call(scope, *core, tables, code[j - 1]);
    }
    return false;
}

}  // namespace read_view_detail

// Pure-const admissibility for bounded Unsafe::ReadUnaligned<T>(ref byte) inside
// CoreLib: non-bool scalar primitives and closed CoreLib SequentialLayout direct
// ValueTypes with zero ClassLayout overrides, zero GC refs, and uniform-width
// non-bool primitive fields (guaranteeing zero interior and tail padding).
inline bool unaligned_readable_value(const types::InstantiationTable& table, ir::ValueType value) {
    if (!value.type || value.readonly_byref) return false;
    const auto& type = table.type(value.type);
    if (type.open_definition) return false;
    if (type.element) {
        if (!type.arguments.empty()) return false;
        switch (type.element) {
        case 0x03: case 0x04: case 0x05: case 0x06: case 0x07: case 0x08: case 0x09:
            return value.kind == ir::Kind::I32;
        case 0x0a: case 0x0b:
            return value.kind == ir::Kind::I64;
        case 0x0c:
            return value.kind == ir::Kind::F32;
        case 0x0d:
            return value.kind == ir::Kind::F64;
        case 0x18: case 0x19:
            return value.kind == ir::Kind::NativeInt;
        default:
            return false;
        }
    }
    return value.kind == ir::Kind::Value &&
           read_view_detail::uniform_primitive_struct_width(table, value.type) != 0;
}

// Pure-const admissibility for read-only Unsafe::As<TStruct, TPrim>(ref TStruct)
// inside CoreLib: views a gapless, ref-free, uniform-width SequentialLayout
// CoreLib ValueType through a non-bool fixed-width primitive of dividing width.
inline bool readonly_struct_element_view(const types::InstantiationTable& table,
                                         types::TypeId source, types::TypeId target) {
    if (!source || !target) return false;
    const auto field_width = read_view_detail::uniform_primitive_struct_width(table, source);
    const auto dst_width = intrinsic_call::readonly_primitive_width(table, target);
    return field_width != 0 && dst_width != 0 && dst_width <= field_width &&
           (field_width % dst_width) == 0 && table.type(target).element != 2;
}

// Each operation consumes one managed address. Slicing and loading at
// execution time must still check the exact window, reference map and
// construction state. No pointer conversion or write service is issued.
inline bool unaligned_word_read(const types::InstantiationTable& table, types::MethodId caller,
                                const ir::ManagedBinding& binding, std::uint32_t offset) {
    if (!intrinsic_call::static_call(binding) || binding.parameters.size() != 1 ||
        (binding.service && binding.service != static_cast<std::uint32_t>(Service::ReadUnaligned)) ||
        bit_cast_body(table, caller)) return false;
    const auto source = table.method(caller).definition;
    const auto& scope = table.scope();
    const auto input = binding.parameters[0];
    if (source.image != scope.core_library() || !scope.is_framework(source.image) ||
        input.kind != ir::Kind::ByRef || !input.type || input.readonly_byref ||
        table.type(input.type).element != 5 || !binding.value.type || binding.value.readonly_byref) return false;
    const auto& target = table.method(binding.symbol);
    if (target.definition.image != source.image || !(target.flags & 0x10) ||
        target.arguments.size() != 1 || target.arguments[0] != binding.value.type ||
        target.result != binding.value.type || target.parameters.size() != 1) return false;
    const auto& parameter = table.type(target.parameters.front());
    if (parameter.element != 0x10 || parameter.arguments.size() != 1 ||
        parameter.arguments[0] != input.type) return false;
    if (!unaligned_readable_value(table, binding.value)) return false;
    if (classify_service(scope, target.definition, {Service::ReadUnaligned}) != Service::ReadUnaligned) {
        return false;
    }
    return intrinsic_call::call_operand(table, caller, offset, binding.symbol) != 0;
}

// Repeat the authorization at publication, without interning new instances.
// The pre-existing BitCast, block copy and typed move paths keep their own
// declarations and caller restrictions.
inline bool valid_read_view(const types::InstantiationTable& table, types::MethodId caller,
                            const ir::ManagedSite& site) {
    const auto& binding = site.binding;
    const auto op = static_cast<Service>(binding.service);
    if ((op != Service::ReadUnaligned && op != Service::ReinterpretByRef) ||
        site.op != ir::ManagedOp::Call || !intrinsic_call::static_call(binding) ||
        site.count != 1 || site.source != site.destination || binding.parameters.size() != 1 ||
        !(site.result == binding.value)) return false;
    if (bit_cast_body(table, caller)) {
        return bit_cast_service(table, caller, binding, site.il_offset) == op;
    }
    if (op == Service::ReinterpretByRef && is_string_byte_view(table, caller, binding, site.il_offset)) {
        return true;
    }
    if (op == Service::ReadUnaligned && unaligned_word_read(table, caller, binding, site.il_offset)) {
        return true;
    }
    const auto source = table.method(caller).definition;
    const auto& target = table.method(binding.symbol);
    if (classify_service_at(table.scope(), source, target.definition) != op ||
        !intrinsic_call::call_operand(table, caller, site.il_offset, binding.symbol)) return false;
    const auto input = binding.parameters[0];
    if (input.kind != ir::Kind::ByRef || !input.type || input.readonly_byref) return false;
    if (op == Service::ReinterpretByRef) {
        return target.arguments.size() == 2 && target.arguments[0] == input.type &&
               table.type(target.arguments[1]).element == 5 &&
               binding.value == ir::ValueType{ir::Kind::ByRef, target.arguments[1]};
    }
    return target.arguments.size() == 1 && target.arguments[0] == binding.value.type &&
           table.type(input.type).element == 5 && target.result == binding.value.type;
}

// Identity Unsafe.As<T, T>(ref T) -> ref T: exact same closed TypeId on both
// sides, zero reinterpretation, preserves the original address, owner, bounds,
// GC/function slot map, and dynamic read-only/writable access rights.
// Never applies inside BitCast, string factories, or callers with writable
// reinterpret grants (which retain their own certified projections).
inline bool identity_byref_view(const types::InstantiationTable& table, types::MethodId caller,
                                const ir::ManagedBinding& binding, std::uint32_t offset,
                                std::uint32_t* remaining = nullptr) {
    if (!intrinsic_call::static_call(binding) || binding.parameters.size() != 1 ||
        (binding.service && binding.service != static_cast<std::uint32_t>(Service::IdentityByRef))) {
        return false;
    }
    const auto source = table.method(caller).definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto input = binding.parameters[0];
    if (!core || !scope.is_framework(*core) ||
        has_writable_reinterpret_grant(scope, source) || bit_cast_body(table, caller) ||
        matches_string_constructor(scope, source, true) ||
        span_cast_caller(table, caller, false) || span_cast_caller(table, caller, true) ||
        input.kind != ir::Kind::ByRef || !input.type || input.readonly_byref ||
        !(binding.value == input)) {
        return false;
    }
    const auto& elem = table.type(input.type);
    if (elem.open_definition || elem.element == 0x01 || elem.element == 0x16) {
        return false;
    }
    if (!elem.element && elem.definition.image == *core) {
        if (elem.definition == scope.find_type(*core, "System", "RuntimeArgumentHandle") ||
            elem.definition == scope.find_type(*core, "System", "ArgIterator")) {
            return false;
        }
    }
    const auto& target = table.method(binding.symbol);
    if (target.definition.image != *core || !(target.flags & 0x10) ||
        target.arguments.size() != 2 || target.parameters.size() != 1 ||
        target.arguments[0] != input.type || target.arguments[1] != input.type) {
        return false;
    }
    const auto& param = table.type(target.parameters.front());
    const auto& result = table.type(target.result);
    if (param.element != 0x10 || param.arguments.size() != 1 || param.arguments[0] != input.type ||
        result.element != 0x10 || result.arguments.size() != 1 || result.arguments[0] != input.type) {
        return false;
    }
    if (classify_service(scope, target.definition, {Service::ReinterpretByRef}) !=
        Service::ReinterpretByRef) {
        return false;
    }
    if (source.image == *core &&
        intrinsic_call::readonly_primitive_width(table, input.type) != 0 &&
        read_view_detail::preceded_by_readonly_span_ref(table, caller, offset, remaining)) {
        return false;
    }
    if (remaining) {
        intrinsic_call::reserve_scans(source, offset,
                                      scope.image(source.image).body(source.token).il.size, *remaining);
    }
    return intrinsic_call::call_operand(table, caller, offset, binding.symbol) != 0;
}

inline bool valid_identity_byref_view(const types::InstantiationTable& table, types::MethodId caller,
                                      const ir::ManagedSite& site) {
    const auto& binding = site.binding;
    return static_cast<Service>(binding.service) == Service::IdentityByRef &&
           site.op == ir::ManagedOp::Call && intrinsic_call::static_call(binding) &&
           site.count == 1 && site.source == site.destination && binding.parameters.size() == 1 &&
           site.result == binding.value &&
           read_view_detail::exact_single_root(site, binding.parameters[0]) &&
           identity_byref_view(table, caller, binding, site.il_offset);
}

// Publication validator for Service::VolatileBorrow, Service::VolatileView,
// and Service::VolatileResult across all authenticated System.Threading.Volatile
// overloads (0x060042c1..0x060042dc). Enforces exact call shape, single root at
// site.source, exact generic arguments/result match, and original IL MethodSpec.
inline bool valid_volatile_site(const types::InstantiationTable& table, types::MethodId caller,
                                const ir::ManagedSite& site) {
    const auto& binding = site.binding;
    const auto service = static_cast<Service>(binding.service);
    if ((service != Service::VolatileBorrow && service != Service::VolatileView &&
         service != Service::VolatileResult) ||
        site.op != ir::ManagedOp::Call || !intrinsic_call::static_call(binding) ||
        !binding.symbol || site.count != 1 || site.source != site.destination ||
        binding.parameters.size() != 1 || !(site.result == binding.value) ||
        !read_view_detail::exact_single_root(site, binding.parameters[0])) {
        return false;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto caller_def = table.method(caller).definition;
    const auto& target = table.method(binding.symbol);
    if (!core || caller_def.image != *core || !scope.is_framework(*core) ||
        target.definition.image != *core || !(target.flags & 0x10) || target.vararg ||
        target.parameters.size() != 1 ||
        classify_service_at(scope, caller_def, target.definition) != service) {
        return false;
    }
    const auto input = binding.parameters[0];
    if (service == Service::VolatileResult) {
        if (target.arguments.size() != 1 || !target.result || target.result != target.arguments[0] ||
            table.is_value_type(target.result) || table.type(target.result).open_definition ||
            !target.parameters[0] || table.type(target.parameters[0]).element != 0x1cu ||
            !(input == ir::ValueType{ir::Kind::Ref, target.parameters[0]}) ||
            !(binding.value == ir::ValueType{ir::Kind::Ref, target.result})) {
            return false;
        }
    } else if (service == Service::VolatileBorrow) {
        if (target.arguments.size() != 1 || !target.arguments[0] ||
            table.type(target.arguments[0]).open_definition) {
            return false;
        }
        const auto elem = target.arguments[0];
        const auto& param = table.type(target.parameters[0]);
        const auto& result = table.type(target.result);
        if (param.element != 0x10 || param.arguments.size() != 1 || param.arguments[0] != elem ||
            result.element != 0x10 || result.arguments.size() != 1 || result.arguments[0] != elem ||
            !(input == ir::ValueType{ir::Kind::ByRef, elem}) ||
            !(binding.value == ir::ValueType{ir::Kind::ByRef, elem})) {
            return false;
        }
    } else {
        if (target.arguments.size() != 2 || !target.arguments[0] || !target.arguments[1] ||
            table.type(target.arguments[0]).open_definition ||
            table.type(target.arguments[1]).open_definition) {
            return false;
        }
        const auto from = target.arguments[0];
        const auto to = target.arguments[1];
        const auto& param = table.type(target.parameters[0]);
        const auto& result = table.type(target.result);
        if (param.element != 0x10 || param.arguments.size() != 1 || param.arguments[0] != from ||
            result.element != 0x10 || result.arguments.size() != 1 || result.arguments[0] != to ||
            !(input == ir::ValueType{ir::Kind::ByRef, from}) ||
            !(binding.value == ir::ValueType{ir::Kind::ByRef, to})) {
            return false;
        }
    }
    return intrinsic_call::call_operand(table, caller, site.il_offset, binding.symbol) != 0;
}

// Read-only primitive reinterpretation inside CoreLib framework bodies.
// Never applies to BitCast, string factories, or callers with writable
// reinterpret grants; never widens element width; binds strictly to
// Service::ReadonlyBytes (which strips write permission at runtime).
inline bool readonly_primitive_view(const types::InstantiationTable& table, types::MethodId caller,
                                    const ir::ManagedBinding& binding, std::uint32_t offset,
                                    std::uint32_t* remaining = nullptr) {
    if (!intrinsic_call::static_call(binding) || binding.parameters.size() != 1 ||
        (binding.service && binding.service != static_cast<std::uint32_t>(Service::ReadonlyBytes))) {
        return false;
    }
    const auto source = table.method(caller).definition;
    const auto& scope = table.scope();
    const auto input = binding.parameters[0];
    if (source.image != scope.core_library() || !scope.is_framework(source.image) ||
        has_writable_reinterpret_grant(scope, source) || bit_cast_body(table, caller) ||
        matches_string_constructor(scope, source, true) ||
        input.kind != ir::Kind::ByRef || !input.type || input.readonly_byref ||
        binding.value.kind != ir::Kind::ByRef || !binding.value.type || binding.value.readonly_byref) {
        return false;
    }
    const auto& target = table.method(binding.symbol);
    if (target.definition.image != source.image || !(target.flags & 0x10) ||
        target.arguments.size() != 2 || target.parameters.size() != 1 ||
        target.arguments[0] != input.type || target.arguments[1] != binding.value.type ||
        (!intrinsic_call::readonly_byref_view_types(table, target.arguments[0], target.arguments[1]) &&
         !readonly_struct_element_view(table, target.arguments[0], target.arguments[1]))) {
        return false;
    }
    const auto& param = table.type(target.parameters.front());
    const auto& result = table.type(target.result);
    if (param.element != 0x10 || param.arguments.size() != 1 || param.arguments[0] != input.type ||
        result.element != 0x10 || result.arguments.size() != 1 || result.arguments[0] != binding.value.type) {
        return false;
    }
    if (classify_service(scope, target.definition, {Service::ReinterpretByRef}) !=
        Service::ReinterpretByRef) {
        return false;
    }
    if (remaining) {
        intrinsic_call::reserve_scans(source, offset,
                                      scope.image(source.image).body(source.token).il.size, *remaining);
    }
    return intrinsic_call::call_operand(table, caller, offset, binding.symbol) != 0;
}

inline bool valid_readonly_byref_view(const types::InstantiationTable& table, types::MethodId caller,
                                      const ir::ManagedSite& site) {
    const auto& binding = site.binding;
    return static_cast<Service>(binding.service) == Service::ReadonlyBytes &&
           site.op == ir::ManagedOp::Call && intrinsic_call::static_call(binding) &&
           site.count == 1 && site.source == site.destination && binding.parameters.size() == 1 &&
           site.result == binding.value &&
           readonly_primitive_view(table, caller, binding, site.il_offset);
}

// Authorize Service::ArrayByteSlice only on CoreLib ldelema System.Byte immediately
// consumed by Service::ReadUnaligned in the same basic block (overwriting the borrow).
inline void project_array_byte_reads(const types::InstantiationTable& table, types::MethodId caller,
                                     ir::CheckedMethod& checked, std::uint32_t& remaining) {
    const auto def = table.method(caller).definition;
    const auto& scope = table.scope();
    if (def.image != scope.core_library() || !scope.is_framework(def.image)) return;
    for (std::uint32_t i = 0; i + 1 < checked.instructions.size(); ++i) {
        const auto& ins = checked.instructions[i];
        if (ins.op != ir::Op::Managed || ins.y >= checked.sites.size()) continue;
        auto& site = checked.sites[ins.y];
        if (site.op != ir::ManagedOp::ElementAddress || site.binding.service != 0 ||
            site.il_offset != ins.il_offset || site.source != ins.x || site.count != ins.z) {
            continue;
        }
        if (!query_detail::single_block(checked, i, 2)) continue;
        const auto* next = query_detail::site_at(checked, i + 1);
        if (!next || next->op != ir::ManagedOp::Call ||
            next->binding.service != static_cast<std::uint32_t>(Service::ReadUnaligned)) {
            continue;
        }
        if (!read_view_detail::array_byte_slice_site(table, caller, site, 0) ||
            next->il_offset != site.il_offset + 5 || next->source != site.destination ||
            next->destination != next->source || next->result.kind == ir::Kind::ByRef) {
            continue;
        }
        const auto bytes = scope.image(def.image).body(def.token).il.size;
        intrinsic_call::reserve_scans(def, site.il_offset, bytes, remaining);
        if (!valid_read_view(table, caller, *next) ||
            !read_view_detail::array_byte_slice_il(table, caller, site.il_offset,
                                                   next->binding.symbol, &remaining)) {
            continue;
        }
        site.binding.service = static_cast<std::uint32_t>(Service::ArrayByteSlice);
        ++i;
    }
}

inline bool valid_array_byte_slice(const types::InstantiationTable& table, types::MethodId caller,
                                   const ir::ManagedSite& site,
                                   const ir::CheckedMethod* checked = nullptr) {
    if (!read_view_detail::array_byte_slice_site(
            table, caller, site, static_cast<std::uint32_t>(Service::ArrayByteSlice))) {
        return false;
    }
    if (!checked) {
        return read_view_detail::array_byte_slice_il(table, caller, site.il_offset);
    }
    std::uint32_t matched = 0;
    std::uint32_t index = 0;
    for (std::uint32_t i = 0; i < checked->instructions.size(); ++i) {
        const auto& ins = checked->instructions[i];
        if (ins.op != ir::Op::Managed || ins.y >= checked->sites.size()) continue;
        if (&checked->sites[ins.y] == &site) {
            ++matched;
            index = i;
        }
    }
    if (matched != 1 || query_detail::site_at(*checked, index) != &site ||
        index + 1 >= checked->instructions.size() || !query_detail::single_block(*checked, index, 2)) {
        return false;
    }
    const auto* next = query_detail::site_at(*checked, index + 1);
    if (!next || next->op != ir::ManagedOp::Call ||
        next->binding.service != static_cast<std::uint32_t>(Service::ReadUnaligned) ||
        next->il_offset != site.il_offset + 5 || next->source != site.destination ||
        next->destination != next->source || next->result.kind == ir::Kind::ByRef ||
        !valid_read_view(table, caller, *next)) {
        return false;
    }
    return read_view_detail::array_byte_slice_il(table, caller, site.il_offset, next->binding.symbol);
}

}  // namespace novaclr::bcl::net10

#endif
