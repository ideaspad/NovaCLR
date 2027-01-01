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

// Single-site publication validator for Service::VolatileBorrow,
// Service::VolatileView, and Service::VolatileResult across all authenticated
// System.Threading.Volatile overloads (0x060042c1..0x060042dc).
inline bool valid_volatile_site_only(const types::InstantiationTable& table, types::MethodId caller,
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
            !(input == ir::ValueType{ir::Kind::ByRef, elem, true}) ||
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

// Exact full-body publication validator for all 28 CoreLib Volatile::{Read, Write}
// wrappers (0x060042c1..0x060042dc). Prevents body replacement, VolatileBorrow
// deletion, or injected writes through a read-only argument slot.
inline bool valid_volatile_body(const types::InstantiationTable& table, types::MethodId caller,
                                types::Definition caller_definition,
                                const ir::CheckedMethod& checked) {
    using il::Code;
    using ir::Kind;
    using ir::ManagedOp;
    using ir::Op;
    using ir::ValueType;
    if (!caller) return false;
    const auto& method = table.method(caller);
    const auto& scope = table.scope();
    if (method.definition != caller_definition || !is_volatile_wrapper(scope, caller_definition)) {
        return false;
    }
    const bool is_read = volatile_readonly_receiver(scope, caller_definition);
    const auto core = *scope.core_library();
    const auto body = scope.image(core).body(caller_definition.token);
    if (body.has_eh || body.local_signature != 0u) return false;
    const auto code = il::decode(body.il);
    const auto n = checked.instructions.size();
    if ((n != 5u && n != 6u) || code.size() != n ||
        !checked.regions.empty() || !checked.proofs.empty() ||
        checked.local_count != 0u || !checked.locals.empty() || checked.init_locals ||
        checked.argument_count != (is_read ? 1u : 2u) ||
        checked.returns_value != is_read ||
        checked.slot_count != (is_read ? 2u : 4u) ||
        checked.blocks.size() != 1u || checked.blocks[0].first != 0u ||
        checked.blocks[0].count != n || checked.blocks[0].stack_height != 0u ||
        method.parameters.size() != (is_read ? 1u : 2u)) {
        return false;
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (code[i].il_offset != checked.instructions[i].il_offset) return false;
    }
    const auto& p0 = table.type(method.parameters[0]);
    if (p0.element != 0x10u || p0.arguments.size() != 1u) return false;
    const auto elem = p0.arguments[0];
    if (!elem || table.type(elem).open_definition) return false;
    if (is_read) {
        if (method.result != elem) return false;
    } else {
        if (method.parameters[1] != elem || table.type(method.result).element != 0x01u) return false;
    }
    const ValueType arg0_ref{Kind::ByRef, elem, is_read};
    const ValueType rw_ref{Kind::ByRef, elem, false};

    auto clean_binding = [](const ir::ManagedBinding& b) {
        return !b.host_callback && !b.delegate && !b.constructor && !b.constrained_type &&
               !b.receiver_type && !b.function && b.string_length == UINT32_MAX &&
               !b.writes_last_argument && !b.writes_receiver &&
               b.numeric == ir::Numeric::None && !b.unaligned && !b.readonly_element &&
               b.transfer == ir::CallTransfer::Normal && b.vararg_start == UINT32_MAX &&
               !b.returns_typed_reference && !b.argument_frame && !b.nonzero_result &&
               !b.readonly_field && !b.readonly_receiver;
    };
    std::uint32_t next_site = 0u;
    auto take_site = [&](std::size_t pc, ManagedOp op, std::uint32_t src, std::uint32_t cnt,
                         std::uint32_t dst, Service svc) -> const ir::ManagedSite* {
        const auto& ins = checked.instructions[pc];
        if (ins.op != Op::Managed || ins.x != src || ins.y != next_site || ins.z != cnt ||
            next_site >= checked.sites.size()) {
            return nullptr;
        }
        const auto& s = checked.sites[next_site++];
        if (s.op != op || s.il_offset != ins.il_offset || s.source != src || s.count != cnt ||
            s.destination != dst || s.binding.service != static_cast<std::uint32_t>(svc) ||
            !clean_binding(s.binding)) {
            return nullptr;
        }
        return &s;
    };
    auto direct_call_matches = [&](const il::Decoded& raw, const ir::ManagedSite& s) {
        return raw.code == Code::Call && raw.prefixes.empty() &&
               (raw.operand >> 24) == 6u && intrinsic_call::static_call(s.binding) &&
               s.result == s.binding.value &&
               scope.method(core, raw.operand) == table.method(s.binding.symbol).definition;
    };
    auto expected_value_type = [&](types::TypeId tid) -> ValueType {
        const auto& t = table.type(tid);
        switch (t.element) {
        case 0x02u: case 0x03u: case 0x04u: case 0x05u:
        case 0x06u: case 0x07u: case 0x08u: case 0x09u:
            return {Kind::I32, tid};
        case 0x0au: case 0x0bu:
            return {Kind::I64, tid};
        case 0x0cu:
            return {Kind::F32, tid};
        case 0x0du:
            return {Kind::F64, tid};
        case 0x18u: case 0x19u:
            return {Kind::NativeInt, tid};
        case 0x0eu: case 0x1cu: case 0x1du:
            return {Kind::Ref, tid};
        case 0x00u:
            return !table.is_value_type(tid) ? ValueType{Kind::Ref, tid} : ValueType{};
        default:
            return {};
        }
    };

    if (is_read) {
        // [0]: ldarg.0 -> Copy(0 -> 1, arg0_ref)
        if (code[0].code != Code::Ldarg || !code[0].prefixes.empty() || code[0].operand != 0u) {
            return false;
        }
        const auto* c0 = take_site(0u, ManagedOp::Copy, 0u, 1u, 1u, Service::Managed);
        if (!c0 || !(c0->result == arg0_ref) || c0->binding.symbol != 0u ||
            !(c0->binding.owner == ValueType{}) || !(c0->binding.value == ValueType{}) ||
            !c0->binding.parameters.empty() ||
            c0->roots.size() != 1u || !(c0->roots[0] == ir::Root{0u, arg0_ref})) {
            return false;
        }
        // [1]: call Unsafe.AsRef<T> -> Service::VolatileBorrow
        const auto* s1 = take_site(1u, ManagedOp::Call, 1u, 1u, 1u, Service::VolatileBorrow);
        if (!s1 || !(s1->result == rw_ref) || !valid_volatile_site_only(table, caller, *s1)) {
            return false;
        }
        // [2]: call Unsafe.As<T, View> -> Service::VolatileView
        const auto* s2 = take_site(2u, ManagedOp::Call, 1u, 1u, 1u, Service::VolatileView);
        if (!s2 || s2->result.kind != Kind::ByRef || s2->result.readonly_byref ||
            !s2->result.type || !valid_volatile_site_only(table, caller, *s2)) {
            return false;
        }
        const auto view_type = s2->result.type;
        const ValueType view_ref{Kind::ByRef, view_type, false};

        const auto field_matches = [&](std::uint32_t op_tok, types::FieldId fid) {
            const auto def = table.field(fid).definition;
            if ((op_tok >> 24) == 4u) return def == types::Definition{core, op_tok};
            if ((op_tok >> 24) == 0x0au) {
                const auto owner_def = table.type(view_type).definition;
                return def == types::Definition{owner_def.image,
                                                scope.find_declaration(core, op_tok, owner_def, true)};
            }
            return false;
        };

        // [3]: either volatile. ldfld (LoadField) or direct Call (Volatile.Read(long/nint))
        if (code[3].code == Code::Ldfld) {
            if (code[3].prefixes.size() != 1u || code[3].prefixes[0].code != Code::Volatile) {
                return false;
            }
            const auto* f3 = take_site(3u, ManagedOp::LoadField, 1u, 1u, 1u, Service::Managed);
            if (!f3 || !f3->binding.symbol || !(f3->binding.owner == ValueType{Kind::Value, view_type}) ||
                !f3->binding.parameters.empty() ||
                !field_matches(code[3].operand, f3->binding.symbol) ||
                !read_view_detail::exact_single_root(*f3, view_ref)) {
                return false;
            }
            const auto field_val = expected_value_type(table.field(f3->binding.symbol).value);
            if (field_val.kind == Kind::Void || !(f3->binding.value == field_val) ||
                !(f3->result == field_val)) {
                return false;
            }
            if (n == 6u) {
                if ((code[4].code == Code::ConvI || code[4].code == Code::ConvI8) &&
                    code[4].prefixes.empty()) {
                    const auto& ins4 = checked.instructions[4];
                    if (!(ins4.op == Op::Nop && ins4.x == 0u && ins4.y == 0u && ins4.z == 0u) &&
                        !(ins4.op == Op::ConvI && ins4.x == 1u && ins4.y == 1u && ins4.z == 0u)) {
                        return false;
                    }
                } else if (code[4].code == Code::Call && code[4].prefixes.empty()) {
                    const auto* s4 = take_site(4u, ManagedOp::Call, 1u, 1u, 1u, Service::VolatileResult);
                    if (!s4 || !(s4->result == ValueType{Kind::Ref, elem}) ||
                        !valid_volatile_site_only(table, caller, *s4)) {
                        return false;
                    }
                } else {
                    return false;
                }
            }
        } else if (code[3].code == Code::Call) {
            const auto* c3 = take_site(3u, ManagedOp::Call, 1u, 1u, 1u, Service::Managed);
            if (!c3 || !direct_call_matches(code[3], *c3) || c3->binding.parameters.size() != 1u ||
                !read_view_detail::exact_single_root(*c3, view_ref)) {
                return false;
            }
            if (n == 6u) {
                const auto* c4 = take_site(4u, ManagedOp::Call, 1u, 1u, 1u, Service::Managed);
                if (!c4 || !direct_call_matches(code[4], *c4) || c4->binding.parameters.size() != 1u) {
                    return false;
                }
            }
        } else {
            return false;
        }
        // [n-1]: ret (Op::Ret(1) or ManagedOp::Return(1))
        if (code[n - 1u].code != Code::Ret || !code[n - 1u].prefixes.empty()) return false;
        const auto& ret_ins = checked.instructions[n - 1u];
        if (ret_ins.op == Op::Ret) {
            if (ret_ins.x != 1u || ret_ins.y != 0u || ret_ins.z != 0u) return false;
        } else {
            const auto* r = take_site(n - 1u, ManagedOp::Return, 1u, 1u, 0u, Service::Managed);
            if (!r || !(r->result == ValueType{}) || r->binding.symbol != 0u ||
                !(r->binding.owner == ValueType{}) || !r->binding.parameters.empty()) {
                return false;
            }
        }
        return next_site == checked.sites.size();
    }

    // Write wrappers (0x060042c2..0x060042dc even):
    // [0]: ldarg.0 -> Copy(0 -> 2, rw_ref)
    if (code[0].code != Code::Ldarg || !code[0].prefixes.empty() || code[0].operand != 0u) {
        return false;
    }
    const auto* c0 = take_site(0u, ManagedOp::Copy, 0u, 1u, 2u, Service::Managed);
    if (!c0 || !(c0->result == rw_ref) || c0->binding.symbol != 0u ||
        !(c0->binding.owner == ValueType{}) || !(c0->binding.value == ValueType{}) ||
        !c0->binding.parameters.empty()) {
        return false;
    }
    // [1]: call Unsafe.As<T, View> -> Service::VolatileView
    const auto* s1 = take_site(1u, ManagedOp::Call, 2u, 1u, 2u, Service::VolatileView);
    if (!s1 || s1->result.kind != Kind::ByRef || s1->result.readonly_byref ||
        !s1->result.type || !valid_volatile_site_only(table, caller, *s1)) {
        return false;
    }
    const auto view_type = s1->result.type;
    const ValueType view_ref{Kind::ByRef, view_type, false};

    // [2]: ldarg.1 -> exact Copy(1 -> 3) or scalar move/extend(3 <- 1) for elem
    if (code[2].code != Code::Ldarg || !code[2].prefixes.empty() || code[2].operand != 1u) {
        return false;
    }
    const auto elem_val = expected_value_type(elem);
    if (elem_val.kind == Kind::Void) return false;
    Op expected_ldarg = Op::Managed;
    if (elem_val.kind == Kind::I32) {
        switch (table.type(elem).element) {
        case 0x04u: expected_ldarg = Op::ConvI1; break;
        case 0x02u: case 0x05u: expected_ldarg = Op::ConvU1; break;
        case 0x06u: expected_ldarg = Op::ConvI2; break;
        case 0x03u: case 0x07u: expected_ldarg = Op::ConvU2; break;
        default: expected_ldarg = Op::Move; break;
        }
    } else if (elem_val.kind == Kind::F32 || elem_val.kind == Kind::F64) {
        expected_ldarg = Op::Move64;
    }
    const auto& ins2 = checked.instructions[2];
    if (ins2.op != expected_ldarg) return false;
    if (expected_ldarg == Op::Managed) {
        const auto* c2 = take_site(2u, ManagedOp::Copy, 1u, 1u, 3u, Service::Managed);
        if (!c2 || !(c2->result == elem_val) ||
            c2->binding.symbol != 0u || !(c2->binding.owner == ValueType{}) ||
            !(c2->binding.value == ValueType{}) || !c2->binding.parameters.empty()) {
            return false;
        }
    } else if (ins2.x != 3u || ins2.y != 1u || ins2.z != 0u) {
        return false;
    }

    // Optional [3] (n == 6): ConvI / Box(T) / Call(DoubleToInt64Bits)
    if (n == 6u) {
        if (code[3].code == Code::ConvI && code[3].prefixes.empty()) {
            const auto& ins3 = checked.instructions[3];
            if (!(ins3.op == Op::Nop && ins3.x == 0u && ins3.y == 0u && ins3.z == 0u) &&
                !(ins3.op == Op::ConvI && ins3.x == 3u && ins3.y == 3u && ins3.z == 0u)) {
                return false;
            }
        } else if (code[3].code == Code::Box && code[3].prefixes.empty()) {
            const auto* b3 = take_site(3u, ManagedOp::Box, 3u, 1u, 3u, Service::Managed);
            if (!b3 || b3->binding.symbol != elem || !(b3->result == ValueType{Kind::Ref, elem}) ||
                !(b3->binding.value == b3->result) || !b3->binding.parameters.empty()) {
                return false;
            }
        } else if (code[3].code == Code::Call && code[3].prefixes.empty()) {
            const auto* c3 = take_site(3u, ManagedOp::Call, 3u, 1u, 3u, Service::Managed);
            if (!c3 || !direct_call_matches(code[3], *c3) || c3->binding.parameters.size() != 1u) {
                return false;
            }
        } else {
            return false;
        }
    }

    const auto field_matches = [&](std::uint32_t op_tok, types::FieldId fid) {
        const auto def = table.field(fid).definition;
        if ((op_tok >> 24) == 4u) return def == types::Definition{core, op_tok};
        if ((op_tok >> 24) == 0x0au) {
            const auto owner_def = table.type(view_type).definition;
            return def == types::Definition{owner_def.image,
                                            scope.find_declaration(core, op_tok, owner_def, true)};
        }
        return false;
    };

    // [n-2]: volatile. stfld (StoreField) or direct Call (Volatile.Write(long/nint))
    const auto store_pc = n - 2u;
    if (code[store_pc].code == Code::Stfld) {
        if (code[store_pc].prefixes.size() != 1u || code[store_pc].prefixes[0].code != Code::Volatile) {
            return false;
        }
        const auto* f = take_site(store_pc, ManagedOp::StoreField, 2u, 2u, 0u, Service::Managed);
        if (!f || !f->binding.symbol || !(f->binding.owner == ValueType{Kind::Value, view_type}) ||
            !(f->result == ValueType{}) || !f->binding.parameters.empty() ||
            !field_matches(code[store_pc].operand, f->binding.symbol)) {
            return false;
        }
        const auto field_val = expected_value_type(table.field(f->binding.symbol).value);
        if (field_val.kind == Kind::Void || !(f->binding.value == field_val)) {
            return false;
        }
        bool matched_view = false;
        for (const auto& root : f->roots) {
            if (root.slot == 2u) {
                if (matched_view || !(root.value == view_ref)) return false;
                matched_view = true;
            }
        }
        if (!matched_view) return false;
    } else if (code[store_pc].code == Code::Call) {
        const auto* c = take_site(store_pc, ManagedOp::Call, 2u, 2u, 0u, Service::Managed);
        if (!c || !direct_call_matches(code[store_pc], *c) ||
            !(c->result == ValueType{}) || c->binding.parameters.size() != 2u ||
            !read_view_detail::exact_single_root(*c, view_ref)) {
            return false;
        }
    } else {
        return false;
    }

    // [n-1]: ret -> Op::RetVoid
    const auto& ret_ins = checked.instructions[n - 1u];
    return code[n - 1u].code == Code::Ret && code[n - 1u].prefixes.empty() &&
           ret_ins.op == Op::RetVoid && ret_ins.x == 0u && ret_ins.y == 0u && ret_ins.z == 0u &&
           next_site == checked.sites.size();
}

// Publication validator for Service::VolatileBorrow, Service::VolatileView,
// and Service::VolatileResult across all authenticated System.Threading.Volatile
// overloads (0x060042c1..0x060042dc). When checked is supplied, also verifies
// the site belongs to checked and the complete wrapper body matches CoreLib IL.
inline bool valid_volatile_site(const types::InstantiationTable& table, types::MethodId caller,
                                const ir::ManagedSite& site,
                                const ir::CheckedMethod* checked = nullptr) {
    if (!valid_volatile_site_only(table, caller, site)) return false;
    if (checked) {
        if (checked->sites.empty()) return false;
        const auto* begin = checked->sites.data();
        const auto* end = begin + checked->sites.size();
        if (&site < begin || &site >= end) return false;
        if (!valid_volatile_body(table, caller, table.method(caller).definition, *checked)) {
            return false;
        }
    }
    return true;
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
