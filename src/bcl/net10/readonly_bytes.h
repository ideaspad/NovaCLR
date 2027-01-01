#ifndef NOVACLR_BCL_NET10_READONLY_BYTES_H
#define NOVACLR_BCL_NET10_READONLY_BYTES_H

#include "intrinsic_call.h"
#include "service_catalog.h"
#include "span_return.h"
#include "type_query_internal.h"

#include <algorithm>
#include <array>

namespace novaclr::bcl::net10::readonly_bytes {

using Id = std::uint32_t;
using ir::Kind;
using Table = types::InstantiationTable;

// Both input borrows and the method argument must describe exactly the
// same element. No inference about the contents or equality is made.
inline bool pair(const Table& table, Id caller) {
    const auto& method = table.method(caller);
    const auto& scope = table.scope();
    const auto def = method.definition;
    if (def.image != scope.core_library() || !scope.is_framework(def.image) ||
        method.vararg || !(method.flags & 0x10) || method.arguments.size() != 1 ||
        !intrinsic_call::readonly_primitive_width(table, method.arguments[0]) ||
        table.type(method.result).element != 2 ||
        method.parameters.size() != 2 || method.parameters[0] != method.parameters[1]) return false;
    const auto span = method.parameters[0];
    if (!read_only_span(table, span) || table.type(span).arguments != method.arguments) return false;
    const auto info = scope.image(def.image).method(def.token);
    if (info.owner != scope.find_type(def.image, "System", "MemoryExtensions").token) return false;
    return info.name == "SequenceEqual" || info.name == "StartsWith";
}

inline bool span_search(const Table& table, Id caller) {
    const auto& method = table.method(caller);
    const auto& scope = table.scope();
    const auto def = method.definition;
    const auto result_elem = method.result ? table.type(method.result).element : 0u;
    if (def.image != scope.core_library() || !scope.is_framework(def.image) ||
        method.vararg || !(method.flags & 0x10) || method.arguments.size() != 1 ||
        (result_elem != 8u && result_elem != 2u) ||
        method.parameters.size() < 2 || method.parameters.size() > 5) return false;
    const auto elem = method.arguments[0];
    if (!intrinsic_call::readonly_primitive_width(table, elem)) return false;
    const auto span = method.parameters[0];
    if (!read_only_span(table, span) || table.type(span).arguments != method.arguments) return false;
    const bool pair_span = method.parameters.size() == 2 && method.parameters[1] == span;
    if (!pair_span) {
        for (std::size_t i = 1; i < method.parameters.size(); ++i) {
            if (method.parameters[i] != elem) return false;
        }
    }
    const auto info = scope.image(def.image).method(def.token);
    if (info.owner != scope.find_type(def.image, "System", "MemoryExtensions").token) return false;
    if (result_elem == 2u) {
        return !pair_span && method.parameters.size() == 2 && info.name == "Contains";
    }
    return info.name == "IndexOf" || info.name == "IndexOfAny" || info.name == "IndexOfAnyExcept" ||
           info.name == "LastIndexOf" || info.name == "LastIndexOfAny" || info.name == "LastIndexOfAnyExcept" ||
           info.name == "CommonPrefixLength";
}

inline bool query(const Table& table, Id caller, const ir::ManagedBinding& binding) {
    if (!intrinsic_call::static_call(binding) || !binding.parameters.empty() ||
        binding.value.kind != Kind::I32 || (!pair(table, caller) && !span_search(table, caller))) return false;
    const auto& method = table.method(binding.symbol);
    return method.parameters.empty() && method.arguments == table.method(caller).arguments &&
           table.type(method.result).element == 2 &&
           binding.value == ir::ValueType{Kind::I32, method.result} &&
           matches_bitwise_query(table.scope(), method.definition);
}

// MemoryMarshal.Read<T>(ReadOnlySpan<byte>) and BitConverter.To*(ReadOnlySpan<byte>):
// GetReference<byte> is only permitted when immediately consumed by
// Service::ReadUnaligned in the same block.
inline bool reader(const Table& table, Id caller) {
    const auto& method = table.method(caller);
    const auto& scope = table.scope();
    const auto def = method.definition;
    if (def.image != scope.core_library() || !scope.is_framework(def.image) ||
        method.vararg || !(method.flags & 0x10) || method.parameters.size() != 1) return false;
    const auto span = method.parameters[0];
    if (!read_only_span(table, span) ||
        table.type(table.type(span).arguments[0]).element != 5) return false;
    const auto info = scope.image(def.image).method(def.token);
    if (method.arguments.size() == 1 && method.result == method.arguments[0]) {
        return info.name == "Read" &&
               info.owner == scope.find_type(def.image, "System.Runtime.InteropServices", "MemoryMarshal").token;
    }
    return method.arguments.empty() && method.result &&
           table.type(method.result).element != 1 && table.type(method.result).element != 0x10 &&
           info.owner == scope.find_type(def.image, "System", "BitConverter").token &&
           info.name.size() >= 2 && info.name[0] == 'T' && info.name[1] == 'o';
}

// MemoryMarshal.AsBytes<T>(ReadOnlySpan<T>): GetReference<T> is immediately
// narrowed to byte& by Service::ReadonlyBytes for closed integral primitives.
inline bool as_bytes(const Table& table, Id caller) {
    const auto& method = table.method(caller);
    const auto& scope = table.scope();
    const auto def = method.definition;
    if (def.image != scope.core_library() || !scope.is_framework(def.image) ||
        method.vararg || !(method.flags & 0x10) || method.arguments.size() != 1 ||
        method.parameters.size() != 1) return false;
    const auto elem = method.arguments[0];
    if (!intrinsic_call::readonly_primitive_width(table, elem)) return false;
    const auto span = method.parameters[0];
    if (!read_only_span(table, span) || table.type(span).arguments != method.arguments ||
        !read_only_span(table, method.result) ||
        table.type(table.type(method.result).arguments[0]).element != 5) return false;
    const auto info = scope.image(def.image).method(def.token);
    return info.name == "AsBytes" &&
           info.owner == scope.find_type(def.image, "System.Runtime.InteropServices", "MemoryMarshal").token;
}

// MemoryMarshal.Cast<TFrom, TTo>(ReadOnlySpan<TFrom>): GetReference<TFrom> is
// immediately narrowed to TTo& by Service::ReadonlyBytes (stripping write rights).
inline bool span_cast(const Table& table, Id caller) {
    return span_cast_caller(table, caller, true);
}

// Authenticated CoreLib call to MemoryMarshal.GetReference<T>(ReadOnlySpan<T>).
// Primitive refs must be proven strictly read-only and non-escaping by verify();
// non-primitive refs carry identity-only taint (Copy/SameAddress/ByteDistance/IsNullLocation).
inline bool readonly_span_ref_call(const Table& table, Id caller, const ir::ManagedBinding& binding) {
    if (!intrinsic_call::static_call(binding) || binding.service || binding.parameters.size() != 1 ||
        binding.value.kind != Kind::ByRef || !binding.value.type) return false;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto& owner = table.method(caller);
    if (!core || owner.definition.image != *core || !scope.is_framework(*core)) return false;
    const auto& method = table.method(binding.symbol);
    if (method.definition.image != *core || method.definition.token != 0x06007bafu ||
        !(method.flags & 0x10) || method.vararg || method.arguments.size() != 1 ||
        method.parameters.size() != 1) return false;
    const auto elem = method.arguments[0];
    const auto& et = table.type(elem);
    if (et.open_definition || et.element == 0x01u || et.element == 0x0fu ||
        et.element == 0x10u || et.element == 0x16u || et.element == 0x1bu) {
        return false;
    }
    const auto span = method.parameters[0];
    const auto& result = table.type(method.result);
    if (!read_only_span(table, span) || table.type(span).arguments != method.arguments ||
        result.element != 0x10 || result.arguments.size() != 1 || result.arguments[0] != elem ||
        !(binding.parameters[0] == ir::ValueType{Kind::Value, span}) ||
        !(binding.value == ir::ValueType{Kind::ByRef, elem})) return false;
    const auto& image = scope.image(*core);
    const auto info = image.method(0x06007bafu);
    if (!info.rva || (info.impl_flags & 3)) return false;
    const auto body = image.body(0x06007bafu);
    if (body.has_eh || body.local_signature || body.il.size > 24) return false;
    const auto code = il::decode(body.il);
    return code.size() == 3 && code[0].code == il::Code::Ldarga && !code[0].operand &&
           code[1].code == il::Code::Ldfld && code[2].code == il::Code::Ret &&
           code[0].prefixes.empty() && code[1].prefixes.empty() && code[2].prefixes.empty();
}

// Private static CoreLib helper that selects a constant/RVA ReadOnlySpan<T>
// from scalar inputs and returns MemoryMarshal.GetReference<T>(span).
// Borrow verification still requires heap-only origins; every caller must also
// pass verify()'s read-only consumer check.
inline bool readonly_ref_getter(const Table& table, Id method_id) {
    if (!method_id) return false;
    const auto& method = table.method(method_id);
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto def = method.definition;
    if (!core || def.image != *core || !scope.is_framework(*core) ||
        (method.flags & 0x17u) != 0x11u || method.vararg || !method.arguments.empty() ||
        method.read_only_index) return false;
    const auto& result = table.type(method.result);
    if (result.element != 0x10 || result.arguments.size() != 1 ||
        !intrinsic_call::readonly_primitive_width(table, result.arguments[0])) return false;
    for (const auto param : method.parameters) {
        const auto& pt = table.type(param);
        if (pt.open_definition || !pt.arguments.empty()) return false;
        const bool ok = (pt.element >= 0x02 && pt.element <= 0x0d) ||
                        pt.element == 0x18 || pt.element == 0x19;
        if (!ok) return false;
    }
    const auto& image = scope.image(*core);
    const auto info = image.method(def.token);
    if (!info.rva || (info.impl_flags & 3)) return false;
    const auto body = image.body(def.token);
    if (body.has_eh || body.local_signature || body.il.size > 64) return false;
    const auto code = il::decode(body.il);
    if (code.size() < 2) return false;
    const auto& call = code[code.size() - 2];
    const auto& ret = code.back();
    if (ret.code != il::Code::Ret || !ret.prefixes.empty() ||
        call.code != il::Code::Call || !call.prefixes.empty() ||
        (call.operand >> 24) != 0x2bu) return false;
    const auto base = image.tables().column(call.operand, 0);
    const auto member = ((base & 1u) ? 0x0a000000u : 0x06000000u) | (base >> 1);
    if ((base & 1u) && (image.tables().column(member, 0) & 7u) > 1u) return false;
    return scope.method(*core, member) == types::Definition{*core, 0x06007bafu};
}

// GetReference still executes its verified managed body. The returned
// address cannot be used until the next operation has narrowed its rights.
inline bool source(const Table& table, Id caller, const ir::ManagedBinding& binding) {
    if (!intrinsic_call::static_call(binding) || binding.service || binding.parameters.size() != 1 ||
        binding.value.kind != Kind::ByRef) return false;
    const bool is_pair = pair(table, caller) || span_search(table, caller) ||
                         as_bytes(table, caller) || span_cast(table, caller);
    const bool is_reader = !is_pair && reader(table, caller);
    if (!is_pair && !is_reader) return false;
    const auto& method = table.method(binding.symbol);
    const auto& owner = table.method(caller);
    const auto& result = table.type(method.result);
    const auto elem = is_pair ? owner.arguments[0] : table.type(owner.parameters[0]).arguments[0];
    if (method.definition.image != owner.definition.image || !(method.flags & 0x10) || method.vararg ||
        method.arguments.size() != 1 || method.arguments[0] != elem || method.parameters.size() != 1 ||
        method.parameters[0] != owner.parameters[0] || result.element != 0x10 ||
        result.arguments.size() != 1 || result.arguments[0] != elem ||
        !(binding.parameters[0] == ir::ValueType{Kind::Value, owner.parameters[0]}) ||
        !(binding.value == ir::ValueType{Kind::ByRef, elem})) return false;
    const auto& image = table.scope().image(method.definition.image);
    const auto info = image.method(method.definition.token);
    if (!info.rva || (info.impl_flags & 3)) return false;
    const auto body = image.body(info.token);
    if (body.has_eh || body.local_signature || body.il.size > 24) return false;
    const auto code = il::decode(body.il);
    return code.size() == 3 && code[0].code == il::Code::Ldarga && !code[0].operand &&
           code[1].code == il::Code::Ldfld && code[2].code == il::Code::Ret &&
           code[0].prefixes.empty() && code[1].prefixes.empty() && code[2].prefixes.empty();
}

inline bool view(const Table& table, Id caller, const ir::ManagedBinding& binding) {
    if (!intrinsic_call::static_call(binding) || binding.parameters.size() != 1 ||
        binding.value.kind != Kind::ByRef) return false;
    const bool is_pair = pair(table, caller) || as_bytes(table, caller);
    const bool is_search = !is_pair && span_search(table, caller);
    if (!is_pair && !is_search) return false;
    const auto& method = table.method(binding.symbol);
    const auto caller_elem = table.method(caller).arguments[0];
    const bool direct = method.arguments.size() == 2 && method.arguments[0] == caller_elem;
    const bool short_to_char = is_search && method.arguments.size() == 2 && !direct &&
        table.type(caller_elem).element == 3 &&
        table.type(method.arguments[0]).element == 6 &&
        table.type(method.arguments[1]).element == 3;
    if ((!direct && !short_to_char) ||
        (is_pair ? table.type(method.arguments[1]).element != 5
                 : !intrinsic_call::readonly_byref_view_types(table, method.arguments[0], method.arguments[1])) ||
        method.parameters.size() != 1 ||
        !(binding.parameters[0] == ir::ValueType{Kind::ByRef, method.arguments[0]}) ||
        !(binding.value == ir::ValueType{Kind::ByRef, method.arguments[1]})) return false;
    const auto& from = table.type(method.parameters[0]);
    const auto& to = table.type(method.result);
    return from.element == 0x10 && from.arguments.size() == 1 && from.arguments[0] == method.arguments[0] &&
           to.element == 0x10 && to.arguments.size() == 1 && to.arguments[0] == method.arguments[1] &&
           query_detail::has_projection(table.scope(), method.definition, Service::ReinterpretByRef);
}

inline bool valid_site(const Table& table, Id caller, const ir::ManagedSite& site) {
    const auto& binding = site.binding;
    if (site.op != ir::ManagedOp::Call || !(site.result == binding.value) ||
        site.count != binding.parameters.size() || site.source != site.destination ||
        !intrinsic_call::static_call(binding)) return false;
    if (binding.service == static_cast<Id>(Service::ReadonlyBytes)) {
        if (!view(table, caller, binding)) return false;
    } else {
        if (binding.service != static_cast<Id>(Service::BitwiseEquatable) || site.count ||
            binding.value.kind != Kind::I32 || !binding.value.type || table.type(binding.value.type).element != 2 ||
            table.method(binding.symbol).arguments.size() != 1 ||
            (!query(table, caller, binding) &&
             classify_service_at(table.scope(), table.method(caller).definition,
                                 table.method(binding.symbol).definition) != Service::BitwiseEquatable)) return false;
    }
    return intrinsic_call::call_operand(table, caller, site.il_offset, binding.symbol) != 0;
}

inline Service bind(const Table& table, Id caller, const ir::ManagedBinding& binding, Id offset, Id& remaining) {
    const auto service = query(table, caller, binding) ? Service::BitwiseEquatable
        : view(table, caller, binding) ? Service::ReadonlyBytes : Service::Managed;
    if (service == Service::Managed) return service;
    const auto def = table.method(caller).definition;
    intrinsic_call::reserve_scans(def, offset, table.scope().image(def.image).body(def.token).il.size, remaining);
    if (!intrinsic_call::call_operand(table, caller, offset, binding.symbol)) return Service::Managed;
    return service;
}

namespace detail {

struct SlotMask {
    std::uint64_t lo = 0;
    std::uint64_t hi = 0;

    bool test(Id slot) const noexcept {
        if (slot < 64) return (lo & (std::uint64_t{1} << slot)) != 0;
        if (slot < 128) return (hi & (std::uint64_t{1} << (slot - 64))) != 0;
        return false;
    }
    void set(Id slot) noexcept {
        if (slot < 64) lo |= (std::uint64_t{1} << slot);
        else if (slot < 128) hi |= (std::uint64_t{1} << (slot - 64));
    }
    void clear(Id slot) noexcept {
        if (slot < 64) lo &= ~(std::uint64_t{1} << slot);
        else if (slot < 128) hi &= ~(std::uint64_t{1} << (slot - 64));
    }
    bool merge(SlotMask other) noexcept {
        const auto nlo = lo | other.lo;
        const auto nhi = hi | other.hi;
        const bool changed = nlo != lo || nhi != hi;
        lo = nlo;
        hi = nhi;
        return changed;
    }
};

inline bool direct_call_matches(const Table& table, Id caller, Id il_offset,
                                types::Definition target) {
    const auto def = table.method(caller).definition;
    const auto& image = table.scope().image(def.image);
    const auto body = image.body(def.token).il;
    for (const auto& ins : il::decode(body)) {
        if (ins.il_offset != il_offset) continue;
        if (!ins.prefixes.empty() || ins.code != il::Code::Call) return false;
        const auto tag = ins.operand >> 24;
        if (tag == 6u) return table.scope().method(def.image, ins.operand) == target;
        if (tag == 10u && (image.tables().column(ins.operand, 0) & 7u) <= 1u) {
            return table.scope().method(def.image, ins.operand) == target;
        }
        return false;
    }
    return false;
}

inline bool ldloc_precedes(const Table& table, Id caller, Id ldloc_offset, Id call_offset, Id local_index) {
    const auto def = table.method(caller).definition;
    const auto body = table.scope().image(def.image).body(def.token).il;
    const auto code = il::decode(body);
    for (std::size_t k = 0; k + 1 < code.size(); ++k) {
        if (code[k].il_offset != ldloc_offset) continue;
        return code[k].prefixes.empty() && code[k].code == il::Code::Ldloc &&
               code[k].operand == local_index && code[k + 1].il_offset == call_offset;
    }
    return false;
}

inline bool readonly_byte_widen_il(const Table& table, Id caller, Id il_offset,
                                   types::MethodId symbol, types::TypeId byte_type,
                                   Id* remaining = nullptr) {
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto def = table.method(caller).definition;
    if (!core || def.image != *core || !scope.is_framework(*core)) return false;
    const auto& image = scope.image(*core);
    const auto& tables = image.tables();
    const auto body = image.body(def.token);
    if (body.has_eh || !body.il.size) return false;
    if (remaining) {
        intrinsic_call::reserve_scans(def, il_offset, body.il.size, *remaining);
    }
    const auto get_ref_info = image.method(0x06007bafu);
    if (!get_ref_info.rva || (get_ref_info.impl_flags & 3u) ||
        get_ref_info.name != "GetReference" ||
        get_ref_info.owner !=
            scope.find_type(*core, "System.Runtime.InteropServices", "MemoryMarshal").token) {
        return false;
    }
    const auto get_ref_body = image.body(0x06007bafu);
    if (get_ref_body.has_eh || get_ref_body.local_signature || get_ref_body.il.size > 24u) return false;
    const auto get_ref_code = il::decode(get_ref_body.il);
    if (get_ref_code.size() != 3u || get_ref_code[0].code != il::Code::Ldarga || get_ref_code[0].operand ||
        get_ref_code[1].code != il::Code::Ldfld || get_ref_code[2].code != il::Code::Ret ||
        !get_ref_code[0].prefixes.empty() || !get_ref_code[1].prefixes.empty() ||
        !get_ref_code[2].prefixes.empty()) {
        return false;
    }
    const auto code = il::decode(body.il);
    for (const auto& ins : code) {
        if (ins.code == il::Code::Switch) {
            for (const auto target : ins.targets) {
                if (target == il_offset) return false;
            }
        } else if ((ins.code >= il::Code::Br && ins.code < il::Code::Switch) ||
                   ins.code == il::Code::Leave) {
            if (ins.operand == il_offset) return false;
        }
    }
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (code[i].il_offset != il_offset) continue;
        if (i == 0 || !intrinsic_call::method_spec(table, caller, code[i], symbol)) return false;
        const auto& prev = code[i - 1];
        const auto spec_rid = prev.operand & 0x00ffffffu;
        if (prev.il_offset + 5u != il_offset || !prev.prefixes.empty() ||
            prev.code != il::Code::Call || (prev.operand >> 24) != 0x2bu ||
            !spec_rid || spec_rid > tables.rows(0x2b)) {
            return false;
        }
        const auto base = tables.column(prev.operand, 0);
        const auto member = ((base & 1u) ? 0x0a000000u : 0x06000000u) | (base >> 1);
        if ((base & 1u) && (tables.column(member, 0) & 7u) > 1u) return false;
        if (scope.method(def.image, member) != types::Definition{*core, 0x06007bafu}) return false;
        const auto spec = metadata::parse_signature(
            tables.blob(tables.column(prev.operand, 1)), metadata::SignatureKind::MethodSpec);
        return spec.type_arguments.size() == 1u &&
               intrinsic_call::argument(table, table.method(caller), spec.type_arguments[0], byte_type);
    }
    return false;
}

}  // namespace detail

inline bool readonly_byte_widen_view(const Table& table, Id caller,
                                     const ir::ManagedBinding& binding, Id offset,
                                     Id* remaining = nullptr) {
    if (!intrinsic_call::static_call(binding) || binding.parameters.size() != 1u ||
        (binding.service && binding.service != static_cast<Id>(Service::ReadonlyByteWiden)) ||
        pair(table, caller) || span_search(table, caller) ||
        reader(table, caller) || as_bytes(table, caller) || span_cast(table, caller) ||
        readonly_ref_getter(table, caller)) {
        return false;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto source = table.method(caller).definition;
    const auto input = binding.parameters[0];
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        has_writable_reinterpret_grant(scope, source) ||
        matches_string_constructor(scope, source, true) ||
        input.kind != Kind::ByRef || !input.type || input.readonly_byref ||
        binding.value.kind != Kind::ByRef || !binding.value.type || binding.value.readonly_byref) {
        return false;
    }
    const auto& target = table.method(binding.symbol);
    if (target.definition.image != *core || !(target.flags & 0x10u) || target.vararg ||
        target.arguments.size() != 2u || target.parameters.size() != 1u ||
        target.arguments[0] != input.type || target.arguments[1] != binding.value.type ||
        !intrinsic_call::readonly_widen_from_byte_types(table, target.arguments[0], target.arguments[1])) {
        return false;
    }
    const auto& param = table.type(target.parameters.front());
    const auto& result = table.type(target.result);
    if (param.element != 0x10u || param.arguments.size() != 1u || param.arguments[0] != input.type ||
        result.element != 0x10u || result.arguments.size() != 1u || result.arguments[0] != binding.value.type) {
        return false;
    }
    if (classify_service(scope, target.definition, {Service::ReinterpretByRef}) !=
        Service::ReinterpretByRef) {
        return false;
    }
    return detail::readonly_byte_widen_il(table, caller, offset, binding.symbol, input.type, remaining);
}

inline bool valid_readonly_byte_widen(const Table& table, Id caller, const ir::ManagedSite& site,
                                      const ir::CheckedMethod* checked = nullptr) {
    const auto& b = site.binding;
    if (static_cast<Service>(b.service) != Service::ReadonlyByteWiden ||
        site.op != ir::ManagedOp::Call || !intrinsic_call::static_call(b) ||
        site.count != 1u || site.source != site.destination || b.parameters.size() != 1u ||
        !(site.result == b.value) ||
        !readonly_byte_widen_view(table, caller, b, site.il_offset)) {
        return false;
    }
    bool rooted = false;
    for (const auto& root : site.roots) {
        if (root.slot == site.source) {
            if (rooted || !(root.value == b.parameters[0])) return false;
            rooted = true;
        }
    }
    if (!rooted) return false;
    if (!checked) return true;
    Id matched = 0;
    Id index = 0;
    for (Id i = 0; i < checked->instructions.size(); ++i) {
        const auto& ins = checked->instructions[i];
        if (ins.op != ir::Op::Managed || ins.y >= checked->sites.size()) continue;
        if (&checked->sites[ins.y] == &site) {
            if (ins.x != site.source || ins.z != 1u || ins.il_offset != site.il_offset) return false;
            ++matched;
            index = i;
        }
    }
    if (matched != 1u || index == 0 || !query_detail::single_block(*checked, index - 1u, 2u)) {
        return false;
    }
    const auto* prev = query_detail::site_at(*checked, index - 1u);
    return prev && prev->op == ir::ManagedOp::Call && !prev->binding.service &&
           prev->count == 1u && prev->source == prev->destination &&
           prev->destination == site.source && prev->il_offset + 5u == site.il_offset &&
           prev->result == b.parameters[0] && readonly_span_ref_call(table, caller, prev->binding);
}

// Authenticated CoreLib 10.0.14 RuntimeHelpers::Box(ref byte, RuntimeTypeHandle).
// Exact 30-byte IL proves arg 0 (ref byte) is never written, addressed, or escaped
// and flows exclusively into IL_0018 callvirt RuntimeType::Box(ref byte).
inline bool box_value_wrapper(const Table& table, Id method_id) {
    if (!method_id) return false;
    const auto& method = table.method(method_id);
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto def = method.definition;
    if (!core || def.image != *core || !scope.is_framework(*core) ||
        def.token != 0x06008124u || method.flags != 0x96u || method.vararg ||
        !method.arguments.empty() || method.parameters.size() != 2 ||
        table.type(method.result).element != 0x1cu) {
        return false;
    }
    const auto& p0 = table.type(method.parameters[0]);
    const auto& p1 = table.type(method.parameters[1]);
    if (p0.element != 0x10u || p0.arguments.size() != 1 || table.type(p0.arguments[0]).element != 5u ||
        p1.definition != scope.find_type(*core, "System", "RuntimeTypeHandle")) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto info = image.method(def.token);
    if (!info.rva || info.impl_flags || info.name != "Box" ||
        info.owner != scope.find_type(*core, "System.Runtime.CompilerServices", "RuntimeHelpers").token) {
        return false;
    }
    const auto body = image.body(def.token);
    if (body.has_eh || body.local_signature || body.il.size != 30u) return false;
    const auto code = il::decode(body.il);
    if (code.size() != 10u) return false;
    for (const auto& ins : code) {
        if (!ins.prefixes.empty()) return false;
    }
    using il::Code;
    return code[0].code == Code::Ldarga && code[0].operand == 1u &&
           code[1].code == Code::Call && code[1].operand == 0x06000707u &&
           code[2].code == Code::Brfalse && code[2].operand == 0x10u &&
           code[3].code == Code::LdcI4 && code[3].operand == 0x3fu &&
           code[4].code == Code::Call && code[4].operand == 0x06002473u &&
           code[5].code == Code::Ldarga && code[5].operand == 1u &&
           code[6].code == Code::Call && code[6].operand == 0x0600071fu &&
           code[7].code == Code::Ldarg && code[7].operand == 0u &&
           code[8].code == Code::Callvirt && code[8].operand == 0x060008b4u &&
           code[8].il_offset == 0x18u && code[9].code == Code::Ret;
}

inline bool valid_box_value_site(const Table& table, Id caller, const ir::ManagedSite& site) {
    if (!box_value_wrapper(table, caller)) return false;
    const auto& b = site.binding;
    if (site.op != ir::ManagedOp::CallVirt || site.il_offset != 0x18u || site.count != 2 ||
        site.source != site.destination || !b.symbol ||
        b.service != static_cast<Id>(Service::BoxValue) || !(site.result == b.value) ||
        b.parameters.size() != 1) {
        return false;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core) return false;
    const auto rt_def = scope.find_type(*core, "System", "RuntimeType");
    if (b.owner.kind != Kind::Ref || b.owner.readonly_byref || !b.owner.type ||
        table.type(b.owner.type).definition != rt_def ||
        b.parameters[0].kind != Kind::ByRef || b.parameters[0].readonly_byref || !b.parameters[0].type ||
        table.type(b.parameters[0].type).element != 5u ||
        b.value.kind != Kind::Ref || b.value.readonly_byref || !b.value.type ||
        table.type(b.value.type).element != 0x1cu) {
        return false;
    }
    ir::ManagedBinding expected;
    expected.symbol = b.symbol;
    expected.owner = b.owner;
    expected.receiver_type = b.receiver_type ? b.owner.type : 0;
    expected.parameters = {b.parameters[0]};
    expected.value = b.value;
    expected.service = static_cast<Id>(Service::BoxValue);
    if (!(b == expected)) return false;
    const auto& target = table.method(b.symbol);
    if (target.definition != types::Definition{*core, 0x060008b4u} ||
        !target.arguments.empty() || target.parameters.size() != 1 ||
        target.owner != b.owner.type || target.result != b.value.type ||
        classify_service_at(scope, table.method(caller).definition, target.definition) != Service::BoxValue) {
        return false;
    }
    bool rooted_rt = false, rooted_src = false;
    for (const auto& root : site.roots) {
        if (root.slot == site.source) {
            if (rooted_rt || !(root.value == b.owner)) return false;
            rooted_rt = true;
        } else if (root.slot == site.source + 1) {
            if (rooted_src || !(root.value == b.parameters[0])) return false;
            rooted_src = true;
        }
    }
    return rooted_rt && rooted_src;
}

inline bool valid_probabilistic_char_search_site(const Table& table, Id caller, const ir::ManagedSite& site) {
    if (!span_search(table, caller)) return false;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto& owner = table.method(caller);
    if (!core || owner.definition.image != *core || !scope.is_framework(*core) ||
        (owner.definition.token != 0x060019b7u && owner.definition.token != 0x060019c3u) ||
        table.type(owner.arguments[0]).element != 3u) {
        return false;
    }
    const auto& b = site.binding;
    if (site.op != ir::ManagedOp::Call || site.count != 4 || site.source != site.destination ||
        !b.symbol || b.service != static_cast<Id>(Service::ProbabilisticCharSearch) ||
        !(site.result == b.value) || b.parameters.size() != 4) {
        return false;
    }
    if (b.parameters[0].kind != Kind::ByRef || b.parameters[0].readonly_byref || !b.parameters[0].type ||
        table.type(b.parameters[0].type).element != 3u ||
        b.parameters[1].kind != Kind::I32 || b.parameters[1].readonly_byref || !b.parameters[1].type ||
        table.type(b.parameters[1].type).element != 8u ||
        !(b.parameters[2] == b.parameters[0]) || !(b.parameters[3] == b.parameters[1]) ||
        !(b.value == b.parameters[1])) {
        return false;
    }
    ir::ManagedBinding expected;
    expected.symbol = b.symbol;
    expected.parameters = b.parameters;
    expected.value = b.value;
    expected.service = static_cast<Id>(Service::ProbabilisticCharSearch);
    if (!(b == expected)) return false;
    const Id expected_tok = owner.definition.token == 0x060019b7u ? 0x06003b45u : 0x06003b47u;
    const auto& target = table.method(b.symbol);
    if (target.definition != types::Definition{*core, expected_tok} ||
        !target.arguments.empty() || target.parameters.size() != 4 ||
        classify_service_at(scope, owner.definition, target.definition) != Service::ProbabilisticCharSearch ||
        !detail::direct_call_matches(table, caller, site.il_offset, target.definition)) {
        return false;
    }
    bool rooted_search = false, rooted_values = false;
    for (const auto& root : site.roots) {
        if (root.slot == site.source) {
            if (rooted_search || !(root.value == b.parameters[0])) return false;
            rooted_search = true;
        } else if (root.slot == site.source + 2) {
            if (rooted_values || !(root.value == b.parameters[2])) return false;
            rooted_values = true;
        }
    }
    return rooted_search && rooted_values;
}

namespace detail {

inline bool is_tracked_ref_target(const Table& table, Id symbol, std::uint8_t& kind) {
    if (!symbol) return false;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) return false;
    const auto& target = table.method(symbol);
    if (target.definition.image != *core) return false;
    if (target.definition.token == 0x06007bafu) {
        kind = 1;
        return true;
    }
    if (readonly_ref_getter(table, symbol)) {
        kind = 2;
        return true;
    }
    return false;
}

inline bool is_closed_fixed_prim_elem(std::uint8_t element) noexcept {
    return (element >= 0x02u && element <= 0x0du) || element == 0x18u || element == 0x19u;
}

inline Id closed_prim_elem_width(std::uint8_t element) noexcept {
    switch (element) {
    case 0x02u: case 0x04u: case 0x05u: return 1u;
    case 0x03u: case 0x06u: case 0x07u: return 2u;
    case 0x08u: case 0x09u: case 0x0cu: return 4u;
    case 0x0au: case 0x0bu: case 0x0du: return 8u;
    default: return 0u;
    }
}

inline bool closed_fixed_primitive(const Table& table, Id type_id) {
    if (!type_id) return false;
    const auto& t = table.type(type_id);
    if (t.open_definition || !t.arguments.empty()) return false;
    return is_closed_fixed_prim_elem(t.element);
}

inline std::string_view primitive_core_type_name(std::uint8_t element) noexcept {
    switch (element) {
    case 0x02u: return "Boolean";
    case 0x03u: return "Char";
    case 0x04u: return "SByte";
    case 0x05u: return "Byte";
    case 0x06u: return "Int16";
    case 0x07u: return "UInt16";
    case 0x08u: return "Int32";
    case 0x09u: return "UInt32";
    case 0x0au: return "Int64";
    case 0x0bu: return "UInt64";
    case 0x0cu: return "Single";
    case 0x0du: return "Double";
    case 0x18u: return "IntPtr";
    case 0x19u: return "UIntPtr";
    default: return {};
    }
}

inline std::uint8_t core_typedef_to_prim_elem(const types::BindingScope& scope, Id core,
                                              types::Definition def) {
    if (def.image != core || !def.token) return 0u;
    const auto& tables = scope.image(core).tables();
    if (tables.string(tables.column(def.token, 2)) != "System") return 0u;
    const auto name = tables.string(tables.column(def.token, 1));
    if (name == "Boolean") return 0x02u;
    if (name == "Char") return 0x03u;
    if (name == "SByte") return 0x04u;
    if (name == "Byte") return 0x05u;
    if (name == "Int16") return 0x06u;
    if (name == "UInt16") return 0x07u;
    if (name == "Int32") return 0x08u;
    if (name == "UInt32") return 0x09u;
    if (name == "Int64") return 0x0au;
    if (name == "UInt64") return 0x0bu;
    if (name == "Single") return 0x0cu;
    if (name == "Double") return 0x0du;
    if (name == "IntPtr") return 0x18u;
    if (name == "UIntPtr") return 0x19u;
    return 0u;
}

inline bool ldind_matches_prim_elem(il::Code code, std::uint8_t element) noexcept {
    switch (element) {
    case 0x02u: case 0x04u: case 0x05u:
        return code == il::Code::LdindU1 || code == il::Code::LdindI1;
    case 0x03u: case 0x06u: case 0x07u:
        return code == il::Code::LdindU2 || code == il::Code::LdindI2;
    case 0x08u: case 0x09u:
        return code == il::Code::LdindI4 || code == il::Code::LdindU4;
    case 0x0au: case 0x0bu:
        return code == il::Code::LdindI8;
    case 0x0cu:
        return code == il::Code::LdindR4;
    case 0x0du:
        return code == il::Code::LdindR8;
    case 0x18u: case 0x19u:
        return code == il::Code::LdindI;
    default:
        return false;
    }
}

struct ReadonlyCalleeKey {
    Id token = 0;
    std::uint64_t tracked_mask = 0;
    bool has_this = false;
    std::array<std::uint8_t, 4> type_args{};
    std::uint8_t type_arg_count = 0;
    std::array<std::uint8_t, 64> tracked_elems{};

    bool operator==(const ReadonlyCalleeKey& o) const noexcept {
        return token == o.token && tracked_mask == o.tracked_mask && has_this == o.has_this &&
               type_arg_count == o.type_arg_count && type_args == o.type_args &&
               tracked_elems == o.tracked_elems;
    }
};

struct CalleeObligation {
    Id method = 0;
    std::uint64_t tracked_mask = 0;
    std::array<Id, 64> tracked_types{};

    bool operator==(const CalleeObligation& o) const noexcept {
        return method == o.method && tracked_mask == o.tracked_mask &&
               tracked_types == o.tracked_types;
    }
};

inline bool binding_value_matches_type(const Table& table, const ir::ValueType& val,
                                       Id type_id, bool allow_byref) {
    if (!type_id) return val.kind == Kind::Void && val.type == 0;
    const auto& t = table.type(type_id);
    switch (t.element) {
    case 0x01u:
        return val.kind == Kind::Void && val.type == 0;
    case 0x02u: case 0x03u: case 0x04u: case 0x05u:
    case 0x06u: case 0x07u: case 0x08u: case 0x09u:
        return val.kind == Kind::I32 && val.type == type_id;
    case 0x0au: case 0x0bu:
        return val.kind == Kind::I64 && val.type == type_id;
    case 0x0cu:
        return val.kind == Kind::F32 && val.type == type_id;
    case 0x0du:
        return val.kind == Kind::F64 && val.type == type_id;
    case 0x18u: case 0x19u:
        return val.kind == Kind::NativeInt && val.type == type_id;
    case 0x0eu: case 0x1cu: case 0x1du: case 0x14u:
        return val.kind == Kind::Ref && val.type == type_id;
    case 0x10u:
        return allow_byref && t.arguments.size() == 1u &&
               val.kind == Kind::ByRef && val.type == t.arguments[0];
    case 0x1bu:
        return val.kind == Kind::Function && val.type == type_id;
    case 0x00u: {
        if (val.type != type_id) return false;
        if (!table.is_value_type(type_id)) return val.kind == Kind::Ref;
        const auto& scope = table.scope();
        const auto core = scope.core_library();
        if (core && t.definition.token) {
            const auto& tables = scope.image(t.definition.image).tables();
            const auto ext = tables.column(t.definition.token, 3);
            const auto etag = ext & 3u;
            const auto erid = ext >> 2;
            if (erid && (etag == 0u || etag == 1u)) {
                const auto base_tok = (etag == 0u ? 0x02000000u : 0x01000000u) | erid;
                const auto base_def = scope.type(t.definition.image, base_tok);
                if (base_def == scope.find_type(*core, "System", "Enum")) {
                    return val.kind == Kind::I32 || val.kind == Kind::I64 ||
                           val.kind == Kind::NativeInt;
                }
            }
        }
        return val.kind == Kind::Value;
    }
    default:
        return false;
    }
}

struct ResolvedSimpleType {
    std::uint8_t elem = 0;
    Id type_def = 0;
    bool valid = false;

    bool operator==(const ResolvedSimpleType& o) const noexcept {
        return valid && o.valid && elem == o.elem && type_def == o.type_def;
    }
};

inline std::uint8_t resolve_prim_elem_sig(const types::BindingScope& scope, Id core,
                                          const metadata::TypeSignature& ts,
                                          const std::uint8_t* owner_args, std::size_t owner_count,
                                          const std::uint8_t* method_args, std::size_t method_count) {
    if (ts.pinned || !ts.modifiers.empty()) return 0u;
    if (ts.element == 0x1eu) {
        return ts.index < method_count ? method_args[ts.index] : 0u;
    }
    if (ts.element == 0x13u) {
        return ts.index < owner_count ? owner_args[ts.index] : 0u;
    }
    if (is_closed_fixed_prim_elem(ts.element)) return ts.element;
    if (ts.element == 0x11u || ts.element == 0x12u) {
        return core_typedef_to_prim_elem(scope, core, scope.type(core, ts.token));
    }
    return 0u;
}

inline std::uint8_t resolve_prim_elem_token(const types::BindingScope& scope, Id core,
                                            Id token,
                                            const std::uint8_t* owner_args, std::size_t owner_count,
                                            const std::uint8_t* method_args, std::size_t method_count) {
    const auto tag = token >> 24;
    if (tag == 1u || tag == 2u) {
        return core_typedef_to_prim_elem(scope, core, scope.type(core, token));
    }
    if (tag == 0x1bu) {
        const auto& tables = scope.image(core).tables();
        const auto rid = token & 0x00ffffffu;
        if (!rid || rid > tables.rows(0x1b)) return 0u;
        const auto sig = metadata::parse_signature(
            tables.blob(tables.column(token, 0)), metadata::SignatureKind::TypeSpec);
        return resolve_prim_elem_sig(scope, core, sig.return_type,
                                     owner_args, owner_count, method_args, method_count);
    }
    return 0u;
}

inline ResolvedSimpleType resolve_simple_type(const types::BindingScope& scope, Id core,
                                              const metadata::TypeSignature& ts,
                                              const std::uint8_t* owner_args, std::size_t owner_count,
                                              const std::uint8_t* method_args, std::size_t method_count) {
    if (ts.pinned || !ts.modifiers.empty()) return {};
    if (ts.element == 0x1eu) {
        if (ts.index >= method_count || !is_closed_fixed_prim_elem(method_args[ts.index])) return {};
        return {method_args[ts.index], 0u, true};
    }
    if (ts.element == 0x13u) {
        if (ts.index >= owner_count || !is_closed_fixed_prim_elem(owner_args[ts.index])) return {};
        return {owner_args[ts.index], 0u, true};
    }
    if (ts.element == 0x01u || ts.element == 0x0eu || ts.element == 0x1cu ||
        is_closed_fixed_prim_elem(ts.element)) {
        return {ts.element, 0u, true};
    }
    if (ts.element == 0x11u || ts.element == 0x12u) {
        const auto def = scope.type(core, ts.token);
        if (def.image != core || !def.token) return {};
        if (const auto pe = core_typedef_to_prim_elem(scope, core, def)) {
            return {pe, 0u, true};
        }
        if (def == scope.find_type(core, "System", "Object")) return {0x1cu, 0u, true};
        if (def == scope.find_type(core, "System", "String")) return {0x0eu, 0u, true};
        return {0u, def.token, true};
    }
    return {};
}

inline bool match_constrained_primitive_impl(const types::BindingScope& scope, Id core,
                                             types::Definition c_def, types::Definition slot_owner,
                                             std::string_view slot_name,
                                             ResolvedSimpleType expected_ret,
                                             const std::array<ResolvedSimpleType, 8>& expected_params,
                                             std::size_t param_count, Id& out_impl_token) {
    out_impl_token = 0u;
    const auto& image = scope.image(core);
    const auto& tables = image.tables();

    const auto sig_matches = [&](const metadata::SignatureTree& cand_sig) -> bool {
        if (!(cand_sig.calling_convention & 0x20u) || (cand_sig.calling_convention & 0x0fu) == 5u ||
            cand_sig.generic_count != 0u || cand_sig.parameters.size() != param_count) {
            return false;
        }
        const auto cret = resolve_simple_type(scope, core, cand_sig.return_type,
                                              nullptr, 0u, nullptr, 0u);
        if (!(cret == expected_ret)) return false;
        for (std::size_t i = 0; i < param_count; ++i) {
            const auto cp = resolve_simple_type(scope, core, cand_sig.parameters[i],
                                                nullptr, 0u, nullptr, 0u);
            if (!(cp == expected_params[i])) return false;
        }
        return true;
    };

    // Check explicit MethodImpl rows on c_def first.
    const Id c_rid = c_def.token & 0x00ffffffu;
    const Id mi_rows = tables.rows(25);
    for (Id r = 1; r <= mi_rows; ++r) {
        const Id row = 0x19000000u | r;
        if (tables.column(row, 0) != c_rid) continue;
        const Id decl_coded = tables.column(row, 2);
        const Id decl_tok = ((decl_coded & 1u) ? 0x0a000000u : 0x06000000u) | (decl_coded >> 1);
        std::string_view dname;
        types::Definition downer{};
        if ((decl_coded & 1u) == 0u) {
            const auto dm = image.method(decl_tok);
            dname = dm.name;
            downer = {core, dm.owner};
        } else {
            dname = tables.string(tables.column(decl_tok, 1));
            const auto dp = tables.column(decl_tok, 0);
            const auto dptag = dp & 7u;
            const auto dprid = dp >> 3;
            if (dptag == 0u) downer = {core, 0x02000000u | dprid};
            else if (dptag == 1u) downer = scope.type(core, 0x01000000u | dprid);
            else if (dptag == 4u && dprid && dprid <= tables.rows(0x1b)) {
                const auto dts = metadata::parse_signature(
                    tables.blob(tables.column(0x1b000000u | dprid, 0)), metadata::SignatureKind::TypeSpec);
                if (dts.return_type.element == 0x15u) downer = scope.type(core, dts.return_type.token);
            }
        }
        if (dname != slot_name || downer != slot_owner) continue;
        const Id body_coded = tables.column(row, 1);
        if ((body_coded & 1u) != 0u) return false;
        const Id body_tok = 0x06000000u | (body_coded >> 1);
        const auto bm = image.method(body_tok);
        if (bm.owner != c_def.token || (bm.flags & 0x410u) != 0u) return false;
        const auto bsig = metadata::parse_signature(bm.signature, metadata::SignatureKind::MethodDef);
        if (sig_matches(bsig)) {
            if (out_impl_token && out_impl_token != body_tok) return false;
            out_impl_token = body_tok;
        }
    }
    if (out_impl_token) return true;

    const bool is_iface = (tables.column(slot_owner.token, 0) & 0x20u) != 0u;
    if (!is_iface && slot_owner != scope.find_type(core, "System", "Object") &&
        slot_owner != scope.find_type(core, "System", "ValueType")) {
        return false;
    }

    const Id begin = tables.column(c_def.token, 5);
    const Id end = c_rid < tables.rows(2) ? tables.column(c_def.token + 1u, 5) : tables.rows(6) + 1u;
    for (Id r = begin; r < end; ++r) {
        const Id mtok = 0x06000000u | r;
        const auto m = image.method(mtok);
        if (m.name != slot_name) continue;
        if ((m.flags & 7u) != 6u || (m.flags & 0x10u) || !(m.flags & 0x40u) || (m.flags & 0x400u)) {
            continue;
        }
        if (!is_iface && (m.flags & 0x100u)) continue;
        const auto msig = metadata::parse_signature(m.signature, metadata::SignatureKind::MethodDef);
        if (!sig_matches(msig)) continue;
        if (out_impl_token) return false;
        out_impl_token = mtok;
    }
    return out_impl_token != 0u;
}

inline bool resolve_constrained_primitive_impl_method(const Table& table, Id core,
                                                      std::uint8_t c_elem, Id slot_method_id,
                                                      Id& out_impl_token) {
    out_impl_token = 0u;
    if (!slot_method_id || !is_closed_fixed_prim_elem(c_elem)) return false;
    const auto& scope = table.scope();
    const auto cname = primitive_core_type_name(c_elem);
    if (cname.empty()) return false;
    const auto c_def = scope.find_type(core, "System", cname);
    if (c_def.image != core || !c_def.token) return false;

    const auto& slot = table.method(slot_method_id);
    if (slot.definition.image != core || !slot.definition.token || !slot.arguments.empty() ||
        (slot.flags & 0x10u) || !(slot.flags & 0x40u) || slot.vararg ||
        slot.parameters.size() > 8u) {
        return false;
    }
    const auto& slot_owner_type = table.type(slot.owner);
    if (slot_owner_type.definition.image != core || !slot_owner_type.definition.token ||
        slot_owner_type.arguments.size() > 4u) {
        return false;
    }
    const auto resolve_tid = [&](Id tid) -> ResolvedSimpleType {
        if (!tid) return {0x01u, 0u, true};
        const auto& t = table.type(tid);
        if (t.open_definition || !t.arguments.empty()) return {};
        if (t.element == 0x01u || t.element == 0x0eu || t.element == 0x1cu ||
            is_closed_fixed_prim_elem(t.element)) {
            return {t.element, 0u, true};
        }
        if (t.element == 0x00u && t.definition.image == core && t.definition.token) {
            if (const auto pe = core_typedef_to_prim_elem(scope, core, t.definition)) {
                return {pe, 0u, true};
            }
            if (t.definition == scope.find_type(core, "System", "Object")) return {0x1cu, 0u, true};
            if (t.definition == scope.find_type(core, "System", "String")) return {0x0eu, 0u, true};
            return {0u, t.definition.token, true};
        }
        return {};
    };
    const auto expected_ret = resolve_tid(slot.result);
    if (!expected_ret.valid) return false;
    std::array<ResolvedSimpleType, 8> expected_params{};
    for (std::size_t i = 0; i < slot.parameters.size(); ++i) {
        expected_params[i] = resolve_tid(slot.parameters[i]);
        if (!expected_params[i].valid) return false;
    }
    const auto slot_name = scope.image(core).method(slot.definition.token).name;
    return match_constrained_primitive_impl(scope, core, c_def, slot_owner_type.definition,
                                            slot_name, expected_ret, expected_params,
                                            slot.parameters.size(), out_impl_token);
}

inline bool resolve_constrained_primitive_impl(const types::BindingScope& scope, Id core,
                                               std::uint8_t c_elem, Id call_operand_tok,
                                               const std::uint8_t* caller_method_args,
                                               std::size_t caller_method_arg_count,
                                               Id& out_impl_token) {
    out_impl_token = 0u;
    const auto cname = primitive_core_type_name(c_elem);
    if (cname.empty()) return false;
    const auto c_def = scope.find_type(core, "System", cname);
    if (c_def.image != core || !c_def.token) return false;
    const auto& image = scope.image(core);
    const auto& tables = image.tables();

    std::string_view slot_name;
    types::Definition slot_owner{};
    std::array<std::uint8_t, 4> owner_args{};
    std::size_t owner_arg_count = 0;
    metadata::SignatureTree slot_sig{};

    const auto tag = call_operand_tok >> 24;
    if (tag == 6u) {
        const auto rid = call_operand_tok & 0x00ffffffu;
        if (!rid || rid > tables.rows(6)) return false;
        const auto m = image.method(call_operand_tok);
        slot_name = m.name;
        slot_owner = {core, m.owner};
        slot_sig = metadata::parse_signature(m.signature, metadata::SignatureKind::MethodDef);
    } else if (tag == 10u) {
        const auto rid = call_operand_tok & 0x00ffffffu;
        if (!rid || rid > tables.rows(10)) return false;
        slot_name = tables.string(tables.column(call_operand_tok, 1));
        slot_sig = metadata::parse_signature(tables.blob(tables.column(call_operand_tok, 2)),
                                             metadata::SignatureKind::MemberRef);
        const auto parent = tables.column(call_operand_tok, 0);
        const auto ptag = parent & 7u;
        const auto prid = parent >> 3;
        if (ptag == 0u) {
            if (!prid || prid > tables.rows(2)) return false;
            slot_owner = {core, 0x02000000u | prid};
        } else if (ptag == 1u) {
            if (!prid || prid > tables.rows(1)) return false;
            slot_owner = scope.type(core, 0x01000000u | prid);
        } else if (ptag == 4u) {
            if (!prid || prid > tables.rows(0x1b)) return false;
            const auto tspec = metadata::parse_signature(
                tables.blob(tables.column(0x1b000000u | prid, 0)), metadata::SignatureKind::TypeSpec);
            if (tspec.return_type.element != 0x15u || tspec.return_type.children.size() > 4u) {
                return false;
            }
            slot_owner = scope.type(core, tspec.return_type.token);
            owner_arg_count = tspec.return_type.children.size();
            for (std::size_t k = 0; k < owner_arg_count; ++k) {
                owner_args[k] = resolve_prim_elem_sig(scope, core, tspec.return_type.children[k],
                                                      nullptr, 0u,
                                                      caller_method_args, caller_method_arg_count);
            }
        } else {
            return false;
        }
    } else {
        return false;
    }

    if (slot_owner.image != core || !slot_owner.token ||
        !(slot_sig.calling_convention & 0x20u) || (slot_sig.calling_convention & 0x0fu) == 5u ||
        slot_sig.generic_count != 0u || slot_sig.parameters.size() > 8u) {
        return false;
    }
    const auto expected_ret = resolve_simple_type(scope, core, slot_sig.return_type,
                                                  owner_args.data(), owner_arg_count,
                                                  nullptr, 0u);
    if (!expected_ret.valid) return false;
    std::array<ResolvedSimpleType, 8> expected_params{};
    for (std::size_t i = 0; i < slot_sig.parameters.size(); ++i) {
        expected_params[i] = resolve_simple_type(scope, core, slot_sig.parameters[i],
                                                 owner_args.data(), owner_arg_count,
                                                 nullptr, 0u);
        if (!expected_params[i].valid) return false;
    }

    return match_constrained_primitive_impl(scope, core, c_def, slot_owner, slot_name,
                                            expected_ret, expected_params,
                                            slot_sig.parameters.size(), out_impl_token);
}

inline bool prove_callee_readonly(const Table& table, Id core, Id target_token, bool has_this,
                                  const std::uint8_t* method_args, std::size_t method_arg_count,
                                  std::uint64_t tracked_mask,
                                  const std::array<std::uint8_t, 64>& tracked_elems,
                                  std::vector<ReadonlyCalleeKey>& active,
                                  std::vector<ReadonlyCalleeKey>& proven,
                                  Id depth, Id& budget, Id* remaining) {
    if (depth > 8u || method_arg_count > 4u || !tracked_mask) return false;
    ReadonlyCalleeKey key{};
    key.token = target_token;
    key.tracked_mask = tracked_mask;
    key.has_this = has_this;
    key.type_arg_count = static_cast<std::uint8_t>(method_arg_count);
    for (std::size_t i = 0; i < method_arg_count; ++i) key.type_args[i] = method_args[i];
    for (std::size_t i = 0; i < 64u; ++i) {
        if (tracked_mask & (std::uint64_t{1} << i)) key.tracked_elems[i] = tracked_elems[i];
    }
    for (const auto& k : active) {
        if (k == key) return false;
    }
    for (const auto& k : proven) {
        if (k == key) return true;
    }

    const auto& scope = table.scope();
    const auto& image = scope.image(core);
    const auto& tables = image.tables();
    const auto info = image.method(target_token);
    if (!info.rva || (info.impl_flags & 3u) || (info.flags & 0x400u)) return false;
    if (static_cast<bool>(info.flags & 0x10u) == has_this) return false;
    const auto body = image.body(target_token);
    if (body.has_eh || !body.il.size || body.il.size > 4096u) return false;

    const auto charge = [&](Id amount, Id offset) -> bool {
        if (amount > budget) {
            throw Failure{Error::LimitExceeded, "Readonly span reference analysis limit exceeded",
                          unknown_offset, offset, target_token, 0, core};
        }
        budget -= amount;
        if (remaining) {
            if (amount > *remaining) {
                throw Failure{Error::LimitExceeded, "Readonly span reference analysis limit exceeded",
                              unknown_offset, offset, target_token, 0, core};
            }
            *remaining -= amount;
        }
        return true;
    };
    if (remaining) {
        intrinsic_call::reserve_scans({core, target_token}, 0, body.il.size, *remaining);
    }

    const auto msig = metadata::parse_signature(info.signature, metadata::SignatureKind::MethodDef);
    if (static_cast<bool>(msig.calling_convention & 0x20u) != has_this ||
        (msig.calling_convention & 0x0fu) == 5u ||
        msig.generic_count != method_arg_count) {
        return false;
    }
    const Id arg_count = static_cast<Id>(msig.parameters.size()) + (has_this ? 1u : 0u);
    if (arg_count > 64u) return false;
    if (msig.return_type.element == 0x10u || msig.return_type.element == 0x0fu ||
        msig.return_type.element == 0x16u) {
        return false;
    }
    const bool has_return = msig.return_type.element != 0x01u;

    Id local_count = 0;
    if (body.local_signature) {
        const auto lsig = metadata::parse_signature(
            tables.blob(tables.column(body.local_signature, 0)), metadata::SignatureKind::Local);
        if (lsig.parameters.size() > 64u) return false;
        for (const auto& loc : lsig.parameters) {
            if (loc.pinned || loc.element == 0x0fu || loc.element == 0x16u) return false;
        }
        local_count = static_cast<Id>(lsig.parameters.size());
    }

    const auto code = il::decode(body.il);
    if (code.empty()) return false;

    using C = il::Code;
    std::uint64_t addressed_args = 0;
    std::uint64_t addressed_locs = 0;
    for (const auto& ins : code) {
        if (ins.code == C::Ldarga) {
            if (ins.operand >= 64u) return false;
            addressed_args |= (std::uint64_t{1} << ins.operand);
        } else if (ins.code == C::Ldloca) {
            if (ins.operand >= 64u) return false;
            addressed_locs |= (std::uint64_t{1} << ins.operand);
        }
    }
    if (addressed_args & tracked_mask) return false;

    // Map IL offset -> decoded instruction index.
    const auto find_index = [&](Id il_off) -> std::size_t {
        std::size_t lo = 0, hi = code.size();
        while (lo < hi) {
            const auto mid = lo + (hi - lo) / 2u;
            if (code[mid].il_offset < il_off) lo = mid + 1u;
            else hi = mid;
        }
        return (lo < code.size() && code[lo].il_offset == il_off) ? lo : code.size();
    };

    // Mark branch targets so straight-line instructions step in-place without State copies.
    std::vector<std::uint8_t> is_target(code.size(), 0);
    is_target[0] = 1;
    for (const auto& ins : code) {
        if (ins.code == C::Switch) {
            for (const auto t : ins.targets) {
                const auto ti = find_index(t);
                if (ti < code.size()) is_target[ti] = 1;
            }
        } else if ((ins.code >= C::Br && ins.code < C::Switch) || ins.code == C::Leave) {
            const auto ti = find_index(ins.operand);
            if (ti < code.size()) is_target[ti] = 1;
        }
    }

    struct StackVal {
        bool tracked = false;
        std::uint8_t elem = 0;
        bool known_bool = false;
        bool bool_val = false;
        bool is_type_obj = false;
        std::uint8_t type_elem = 0;
    };

    struct State {
        bool reached = false;
        std::uint8_t stack_depth = 0;
        std::uint64_t args_taint = 0;
        std::uint64_t locs_taint = 0;
        std::array<std::uint8_t, 64> arg_elem{};
        std::array<std::uint8_t, 64> loc_elem{};
        std::array<StackVal, 32> stack{};
    };

    std::vector<State> states(code.size());
    std::vector<std::uint8_t> queued(code.size(), 0);
    std::vector<std::size_t> work;
    work.push_back(0);

    states[0].reached = true;
    states[0].args_taint = tracked_mask;
    states[0].arg_elem = tracked_elems;
    queued[0] = 1;

    active.push_back(key);
    struct ActivePop {
        std::vector<ReadonlyCalleeKey>& vec;
        ~ActivePop() { vec.pop_back(); }
    } pop_guard{active};

    auto merge_into = [&](std::size_t idx, const State& in) -> bool {
        if (idx >= code.size()) return false;
        auto& dst = states[idx];
        if (!dst.reached) {
            dst = in;
            dst.reached = true;
            if (!queued[idx]) {
                queued[idx] = 1;
                work.push_back(idx);
            }
            return true;
        }
        if (dst.stack_depth != in.stack_depth) return false;
        bool changed = false;
        for (Id i = 0; i < arg_count; ++i) {
            const bool dt = (dst.args_taint & (std::uint64_t{1} << i)) != 0;
            const bool it = (in.args_taint & (std::uint64_t{1} << i)) != 0;
            if (dt && it) {
                if (dst.arg_elem[i] != in.arg_elem[i]) return false;
            } else if (it && !dt) {
                dst.args_taint |= (std::uint64_t{1} << i);
                dst.arg_elem[i] = in.arg_elem[i];
                changed = true;
            }
        }
        for (Id l = 0; l < local_count; ++l) {
            const bool dt = (dst.locs_taint & (std::uint64_t{1} << l)) != 0;
            const bool it = (in.locs_taint & (std::uint64_t{1} << l)) != 0;
            if (dt && it) {
                if (dst.loc_elem[l] != in.loc_elem[l]) return false;
            } else if (it && !dt) {
                dst.locs_taint |= (std::uint64_t{1} << l);
                dst.loc_elem[l] = in.loc_elem[l];
                changed = true;
            }
        }
        for (std::uint8_t s = 0; s < dst.stack_depth; ++s) {
            auto& d = dst.stack[s];
            const auto& v = in.stack[s];
            if (d.tracked && v.tracked) {
                if (d.elem != v.elem) return false;
            } else if (v.tracked && !d.tracked) {
                d.tracked = true;
                d.elem = v.elem;
                changed = true;
            }
            if (d.known_bool && (!v.known_bool || d.bool_val != v.bool_val)) {
                d.known_bool = false;
                changed = true;
            }
            if (d.is_type_obj && (!v.is_type_obj || d.type_elem != v.type_elem)) {
                d.is_type_obj = false;
                d.type_elem = 0u;
                changed = true;
            }
            if (!d.is_type_obj && d.type_elem && d.type_elem != v.type_elem) {
                d.type_elem = 0u;
                changed = true;
            }
        }
        if (changed && !queued[idx]) {
            queued[idx] = 1;
            work.push_back(idx);
        }
        return true;
    };

    const auto decode_call_target = [&](Id op_tok, types::Definition& out_def,
                                        metadata::SignatureTree& out_sig,
                                        std::array<std::uint8_t, 4>& out_targs,
                                        std::size_t& out_targ_count,
                                        bool& out_has_def) -> bool {
        out_def = {};
        out_targs = {};
        out_targ_count = 0;
        out_has_def = false;
        const auto tag = op_tok >> 24;
        if (tag == 6u) {
            const auto rid = op_tok & 0x00ffffffu;
            if (!rid || rid > tables.rows(6)) return false;
            out_def = {core, op_tok};
            out_has_def = true;
            out_sig = metadata::parse_signature(image.method(op_tok).signature,
                                                metadata::SignatureKind::MethodDef);
            return out_sig.generic_count == 0u;
        }
        if (tag == 10u) {
            const auto rid = op_tok & 0x00ffffffu;
            if (!rid || rid > tables.rows(10)) return false;
            out_sig = metadata::parse_signature(tables.blob(tables.column(op_tok, 2)),
                                                metadata::SignatureKind::MemberRef);
            const auto parent = tables.column(op_tok, 0);
            if ((parent & 7u) <= 1u) {
                out_def = scope.method(core, op_tok);
                out_has_def = (out_def.image == core && out_def.token != 0u);
            }
            return out_sig.generic_count == 0u;
        }
        if (tag == 0x2bu) {
            const auto rid = op_tok & 0x00ffffffu;
            if (!rid || rid > tables.rows(0x2b)) return false;
            const auto base = tables.column(op_tok, 0);
            const auto member = ((base & 1u) ? 0x0a000000u : 0x06000000u) | (base >> 1);
            const auto spec = metadata::parse_signature(tables.blob(tables.column(op_tok, 1)),
                                                        metadata::SignatureKind::MethodSpec);
            if (spec.type_arguments.size() > 4u) return false;
            out_targ_count = spec.type_arguments.size();
            for (std::size_t k = 0; k < out_targ_count; ++k) {
                out_targs[k] = resolve_prim_elem_sig(scope, core, spec.type_arguments[k],
                                                     nullptr, 0u, method_args, method_arg_count);
            }
            if ((base & 1u) == 0u) {
                const auto mrid = member & 0x00ffffffu;
                if (!mrid || mrid > tables.rows(6)) return false;
                out_def = {core, member};
                out_has_def = true;
                out_sig = metadata::parse_signature(image.method(member).signature,
                                                    metadata::SignatureKind::MethodDef);
            } else {
                const auto mrid = member & 0x00ffffffu;
                if (!mrid || mrid > tables.rows(10)) return false;
                out_sig = metadata::parse_signature(tables.blob(tables.column(member, 2)),
                                                    metadata::SignatureKind::MemberRef);
                const auto parent = tables.column(member, 0);
                if ((parent & 7u) <= 1u) {
                    out_def = scope.method(core, member);
                    out_has_def = (out_def.image == core && out_def.token != 0u);
                }
            }
            return out_sig.generic_count == out_targ_count;
        }
        return false;
    };

    const auto type_from_handle_tok = types::Definition{core, 0x06000a81u};
    const auto type_is_vt_tok = types::Definition{core, 0x06000accu};
    const auto type_eq_tok = types::Definition{core, 0x06000b35u};
    const auto type_neq_tok = types::Definition{core, 0x06000b36u};
    const auto unsafe_tok = scope.find_type(core, "System.Runtime.CompilerServices", "Unsafe").token;
    const auto matches_svc = [&](types::Definition d, Service expected) -> bool {
        try {
            return classify_service(scope, d, {expected}) == expected;
        } catch (const Failure&) {
            return false;
        }
    };
    const auto is_disabled_hw_probe = [&](types::Definition d) -> bool {
        if (d.image != core || !d.token) return false;
        const auto m = image.method(d.token);
        if (!(m.flags & 0x10u)) return false;
        if (m.name == "get_IsHardwareAccelerated" &&
            matches_svc(d, Service::VectorAcceleration)) {
            return !vector_accelerated;
        }
        if (m.name == "get_IsSupported" &&
            matches_svc(d, Service::X86IsSupported)) {
            return !x86_intrinsics_supported;
        }
        if (!m.rva || (m.impl_flags & 3u) || (m.flags & 0x400u)) return false;
        const auto b = image.body(d.token);
        if (b.has_eh || b.local_signature || b.il.size == 0u || b.il.size > 16u) return false;
        const auto dcode = il::decode(b.il);
        if (dcode.size() != 2u || dcode[0].code != C::Call || !dcode[0].prefixes.empty() ||
            dcode[1].code != C::Ret || !dcode[1].prefixes.empty()) {
            return false;
        }
        const auto tag = dcode[0].operand >> 24;
        if (tag != 6u && tag != 10u) return false;
        types::Definition inner{};
        if (tag == 6u) {
            const auto rid = dcode[0].operand & 0x00ffffffu;
            if (!rid || rid > tables.rows(6)) return false;
            inner = {core, dcode[0].operand};
        } else {
            const auto rid = dcode[0].operand & 0x00ffffffu;
            if (!rid || rid > tables.rows(10) || (tables.column(dcode[0].operand, 0) & 7u) > 1u) {
                return false;
            }
            inner = scope.method(core, dcode[0].operand);
        }
        if (inner.image != core || !inner.token) return false;
        const auto im = image.method(inner.token);
        if (im.name == "get_IsHardwareAccelerated" &&
            matches_svc(inner, Service::VectorAcceleration)) {
            return !vector_accelerated;
        }
        if (im.name == "get_IsSupported" &&
            matches_svc(inner, Service::X86IsSupported)) {
            return !x86_intrinsics_supported;
        }
        return false;
    };

    while (!work.empty()) {
        std::size_t idx = work.back();
        work.pop_back();
        queued[idx] = 0;
        State cur = states[idx];

        const auto pop1 = [&](StackVal& v) -> bool {
            if (!cur.stack_depth) return false;
            v = cur.stack[--cur.stack_depth];
            return true;
        };
        const auto push1 = [&](StackVal v) -> bool {
            if (cur.stack_depth >= cur.stack.size()) return false;
            cur.stack[cur.stack_depth++] = v;
            return true;
        };

        for (;;) {
        const auto& ins = code[idx];
        charge(1u, ins.il_offset);

        Id constrained_tok = 0u;
        for (const auto& p : ins.prefixes) {
            if (p.code == C::Constrained && (ins.code == C::Callvirt || ins.code == C::Call) &&
                !constrained_tok) {
                constrained_tok = p.operand;
            } else if ((p.code == C::Volatile || p.code == C::Unaligned) &&
                       ((ins.code >= C::LdindI1 && ins.code <= C::LdindR8) ||
                        ins.code == C::Ldobj || ins.code == C::Ldfld)) {
                continue;
            } else if (p.code == C::Readonly && ins.code == C::Ldelema) {
                continue;
            } else {
                return false;
            }
        }

        bool falls_through = true;
        switch (ins.code) {
        case C::Nop:
            break;
        case C::Ldnull:
        case C::LdcI4:
        case C::LdcI8:
        case C::LdcR4:
        case C::LdcR8:
        case C::Ldstr:
        case C::Ldsfld:
        case C::Ldsflda:
        case C::Sizeof:
            if (!push1({})) return false;
            break;
        case C::Ldtoken: {
            StackVal v{};
            v.type_elem = resolve_prim_elem_token(scope, core, ins.operand,
                                                  nullptr, 0u, method_args, method_arg_count);
            if (!push1(v)) return false;
            break;
        }
        case C::Ldarg: {
            if (ins.operand >= arg_count) return false;
            StackVal v{};
            if (cur.args_taint & (std::uint64_t{1} << ins.operand)) {
                v.tracked = true;
                v.elem = cur.arg_elem[ins.operand];
            }
            if (!push1(v)) return false;
            break;
        }
        case C::Ldloc: {
            if (ins.operand >= local_count) return false;
            StackVal v{};
            if (cur.locs_taint & (std::uint64_t{1} << ins.operand)) {
                v.tracked = true;
                v.elem = cur.loc_elem[ins.operand];
            }
            if (!push1(v)) return false;
            break;
        }
        case C::Ldarga: {
            if (ins.operand >= arg_count ||
                (cur.args_taint & (std::uint64_t{1} << ins.operand)) ||
                (tracked_mask & (std::uint64_t{1} << ins.operand))) {
                return false;
            }
            if (!push1({})) return false;
            break;
        }
        case C::Ldloca: {
            if (ins.operand >= local_count ||
                (cur.locs_taint & (std::uint64_t{1} << ins.operand))) {
                return false;
            }
            if (!push1({})) return false;
            break;
        }
        case C::Starg: {
            StackVal v{};
            if (!pop1(v) || ins.operand >= arg_count) return false;
            if (v.tracked) {
                if (addressed_args & (std::uint64_t{1} << ins.operand)) return false;
                cur.args_taint |= (std::uint64_t{1} << ins.operand);
                cur.arg_elem[ins.operand] = v.elem;
            } else {
                cur.args_taint &= ~(std::uint64_t{1} << ins.operand);
                cur.arg_elem[ins.operand] = 0u;
            }
            break;
        }
        case C::Stloc: {
            StackVal v{};
            if (!pop1(v) || ins.operand >= local_count) return false;
            if (v.tracked) {
                if (addressed_locs & (std::uint64_t{1} << ins.operand)) return false;
                cur.locs_taint |= (std::uint64_t{1} << ins.operand);
                cur.loc_elem[ins.operand] = v.elem;
            } else {
                cur.locs_taint &= ~(std::uint64_t{1} << ins.operand);
                cur.loc_elem[ins.operand] = 0u;
            }
            break;
        }
        case C::Dup: {
            StackVal v{};
            if (!pop1(v) || !push1(v) || !push1(v)) return false;
            break;
        }
        case C::Pop: {
            StackVal v{};
            if (!pop1(v)) return false;
            break;
        }
        case C::LdindI1: case C::LdindU1: case C::LdindI2: case C::LdindU2:
        case C::LdindI4: case C::LdindU4: case C::LdindI8: case C::LdindI:
        case C::LdindR4: case C::LdindR8: {
            StackVal addr{};
            if (!pop1(addr)) return false;
            if (addr.tracked && !ldind_matches_prim_elem(ins.code, addr.elem)) return false;
            if (!push1({})) return false;
            break;
        }
        case C::LdindRef: {
            StackVal addr{};
            if (!pop1(addr) || addr.tracked) return false;
            if (!push1({})) return false;
            break;
        }
        case C::Ldobj: {
            StackVal addr{};
            if (!pop1(addr)) return false;
            if (addr.tracked) {
                const auto el = resolve_prim_elem_token(scope, core, ins.operand,
                                                        nullptr, 0u, method_args, method_arg_count);
                if (!el || el != addr.elem) return false;
            }
            if (!push1({})) return false;
            break;
        }
        case C::StindRef: case C::StindI1: case C::StindI2: case C::StindI4:
        case C::StindI8: case C::StindR4: case C::StindR8: case C::StindI:
        case C::Stobj: {
            StackVal val{}, addr{};
            if (!pop1(val) || !pop1(addr) || val.tracked || addr.tracked) return false;
            break;
        }
        case C::Initobj: {
            StackVal addr{};
            if (!pop1(addr) || addr.tracked) return false;
            break;
        }
        case C::Ldfld: {
            StackVal obj{};
            if (!pop1(obj)) return false;
            if (obj.tracked) {
                if ((ins.operand >> 24) != 4u) return false;
                const auto fblob = tables.blob(tables.column(ins.operand, 2));
                if (fblob.size < 2u || fblob.data[0] != 0x06u ||
                    fblob.data[1] == 0x10u || fblob.data[1] == 0x0fu || fblob.data[1] == 0x16u) {
                    return false;
                }
            }
            if (!push1({})) return false;
            break;
        }
        case C::Ldflda: {
            StackVal obj{};
            if (!pop1(obj) || obj.tracked) return false;
            if (!push1({})) return false;
            break;
        }
        case C::Stfld: {
            StackVal val{}, obj{};
            if (!pop1(val) || !pop1(obj) || val.tracked || obj.tracked) return false;
            break;
        }
        case C::Stsfld: {
            StackVal val{};
            if (!pop1(val) || val.tracked) return false;
            break;
        }
        case C::Box: {
            StackVal v{};
            if (!pop1(v) || v.tracked) return false;
            StackVal res{};
            const auto be = resolve_prim_elem_token(scope, core, ins.operand,
                                                    nullptr, 0u, method_args, method_arg_count);
            if (is_closed_fixed_prim_elem(be)) {
                res.known_bool = true;
                res.bool_val = true;
            }
            if (!push1(res)) return false;
            break;
        }
        case C::Neg: case C::Not: case C::Ckfinite: case C::Ldlen:
        case C::ConvI1: case C::ConvI2: case C::ConvI4: case C::ConvI8:
        case C::ConvR4: case C::ConvR8: case C::ConvU4: case C::ConvU8:
        case C::ConvRUn: case C::ConvU2: case C::ConvU1: case C::ConvI: case C::ConvU:
        case C::ConvOvfI1Un: case C::ConvOvfI2Un: case C::ConvOvfI4Un: case C::ConvOvfI8Un:
        case C::ConvOvfU1Un: case C::ConvOvfU2Un: case C::ConvOvfU4Un: case C::ConvOvfU8Un:
        case C::ConvOvfIUn: case C::ConvOvfUUn:
        case C::ConvOvfI1: case C::ConvOvfU1: case C::ConvOvfI2: case C::ConvOvfU2:
        case C::ConvOvfI4: case C::ConvOvfU4: case C::ConvOvfI8: case C::ConvOvfU8:
        case C::ConvOvfI: case C::ConvOvfU:
        case C::Castclass: case C::Isinst: case C::Unbox: case C::UnboxAny: case C::Newarr: {
            StackVal v{};
            if (!pop1(v) || v.tracked) return false;
            if (!push1({})) return false;
            break;
        }
        case C::Add: case C::Sub: case C::Mul: case C::Div: case C::DivUn:
        case C::Rem: case C::RemUn: case C::And: case C::Or: case C::Xor:
        case C::Shl: case C::Shr: case C::ShrUn:
        case C::AddOvf: case C::AddOvfUn: case C::MulOvf: case C::MulOvfUn:
        case C::SubOvf: case C::SubOvfUn:
        case C::Ceq: case C::Cgt: case C::CgtUn: case C::Clt: case C::CltUn:
        case C::LdelemI1: case C::LdelemU1: case C::LdelemI2: case C::LdelemU2:
        case C::LdelemI4: case C::LdelemU4: case C::LdelemI8: case C::LdelemI:
        case C::LdelemR4: case C::LdelemR8: case C::LdelemRef: case C::Ldelem:
        case C::Ldelema: {
            StackVal b{}, a{};
            if (!pop1(b) || !pop1(a) || a.tracked || b.tracked) return false;
            if (!push1({})) return false;
            break;
        }
        case C::StelemI: case C::StelemI1: case C::StelemI2: case C::StelemI4:
        case C::StelemI8: case C::StelemR4: case C::StelemR8: case C::StelemRef:
        case C::Stelem: {
            StackVal val{}, ix{}, arr{};
            if (!pop1(val) || !pop1(ix) || !pop1(arr) || val.tracked || ix.tracked || arr.tracked) {
                return false;
            }
            break;
        }
        case C::Newobj: {
            types::Definition ndef{};
            metadata::SignatureTree nsig{};
            std::array<std::uint8_t, 4> ntargs{};
            std::size_t ntarg_cnt = 0;
            bool nhas_def = false;
            if (!decode_call_target(ins.operand, ndef, nsig, ntargs, ntarg_cnt, nhas_def)) return false;
            if (cur.stack_depth < nsig.parameters.size()) return false;
            for (std::size_t p = 0; p < nsig.parameters.size(); ++p) {
                StackVal a{};
                pop1(a);
                if (a.tracked) return false;
            }
            if (!push1({})) return false;
            break;
        }
        case C::Call:
        case C::Callvirt: {
            types::Definition cdef{};
            metadata::SignatureTree csig{};
            std::array<std::uint8_t, 4> ctargs{};
            std::size_t ctarg_cnt = 0;
            bool chas_def = false;
            if (!decode_call_target(ins.operand, cdef, csig, ctargs, ctarg_cnt, chas_def)) return false;
            if ((csig.calling_convention & 0x0fu) == 5u) return false;
            const bool c_has_this = (csig.calling_convention & 0x20u) != 0u;
            const std::size_t total_args = csig.parameters.size() + (c_has_this ? 1u : 0u);
            if (total_args > 32u || cur.stack_depth < total_args) return false;
            std::array<StackVal, 32> popped{};
            for (std::size_t p = total_args; p > 0; --p) {
                pop1(popped[p - 1u]);
            }
            std::uint64_t sub_tracked = 0;
            std::array<std::uint8_t, 64> sub_elems{};
            for (std::size_t p = 0; p < total_args; ++p) {
                if (popped[p].tracked) {
                    sub_tracked |= (std::uint64_t{1} << p);
                    sub_elems[p] = popped[p].elem;
                }
            }
            const bool c_has_ret = csig.return_type.element != 0x01u;
            if (!sub_tracked) {
                if (c_has_ret) {
                    StackVal res{};
                    if (ins.code == C::Call && chas_def && cdef.image == core) {
                        if (total_args == 0u && csig.return_type.element == 0x02u &&
                            is_disabled_hw_probe(cdef)) {
                            res.known_bool = true;
                            res.bool_val = false;
                        } else if (cdef == type_from_handle_tok && total_args == 1u &&
                                   popped[0].type_elem != 0u) {
                            res.is_type_obj = true;
                            res.type_elem = popped[0].type_elem;
                        } else if (cdef == type_is_vt_tok && total_args == 1u &&
                                   popped[0].is_type_obj &&
                                   is_closed_fixed_prim_elem(popped[0].type_elem)) {
                            res.known_bool = true;
                            res.bool_val = true;
                        } else if ((cdef == type_eq_tok || cdef == type_neq_tok) &&
                                   total_args == 2u &&
                                   popped[0].is_type_obj && popped[1].is_type_obj &&
                                   popped[0].type_elem != 0u && popped[1].type_elem != 0u) {
                            res.known_bool = true;
                            const bool eq = popped[0].type_elem == popped[1].type_elem;
                            res.bool_val = (cdef == type_eq_tok) ? eq : !eq;
                        }
                    }
                    if (!push1(res)) return false;
                }
                break;
            }
            // At least one argument is a tracked read-only ByRef.
            if (ins.code == C::Callvirt) {
                if (!constrained_tok || !c_has_this || sub_tracked != 1ull) return false;
                const auto c_elem = resolve_prim_elem_token(scope, core, constrained_tok,
                                                            nullptr, 0u, method_args, method_arg_count);
                if (!is_closed_fixed_prim_elem(c_elem) || c_elem != sub_elems[0]) return false;
                if (csig.return_type.element == 0x10u || csig.return_type.element == 0x0fu ||
                    csig.return_type.element == 0x16u) {
                    return false;
                }
                Id impl_tok = 0u;
                if (!resolve_constrained_primitive_impl(scope, core, c_elem, ins.operand,
                                                        method_args, method_arg_count, impl_tok)) {
                    return false;
                }
                if (!prove_callee_readonly(table, core, impl_tok, true, nullptr, 0u,
                                           1ull, sub_elems, active, proven, depth + 1u,
                                           budget, remaining)) {
                    return false;
                }
                if (c_has_ret && !push1({})) return false;
                break;
            }
            // Direct Code::Call with tracked ByRef argument(s).
            if (constrained_tok || !chas_def || cdef.image != core) return false;
            if (!c_has_this) {
                const auto cm = image.method(cdef.token);
                if (cm.owner == unsafe_tok) {
                    bool is_addr_arith = false;
                    if (total_args == 2u && csig.parameters.size() == 2u) {
                        const auto off_el = csig.parameters[1].element;
                        if (cm.name == "Add") {
                            const auto exp = off_el == 0x08u ? Service::AddInt32
                                           : off_el == 0x18u ? Service::AddNativeInt
                                           : off_el == 0x19u ? Service::AddNativeUInt
                                           : Service::Managed;
                            is_addr_arith = exp != Service::Managed && matches_svc(cdef, exp);
                        } else if (cm.name == "AddByteOffset") {
                            const auto exp = off_el == 0x18u ? Service::AddBytesNativeInt
                                           : off_el == 0x19u ? Service::AddBytesNativeUInt
                                           : Service::Managed;
                            is_addr_arith = exp != Service::Managed && matches_svc(cdef, exp);
                        } else if (cm.name == "Subtract") {
                            const auto exp = off_el == 0x08u ? Service::SubtractByRefInt32
                                           : off_el == 0x18u ? Service::SubtractByRefNativeInt
                                           : off_el == 0x19u ? Service::SubtractByRefNativeUInt
                                           : Service::Managed;
                            is_addr_arith = exp != Service::Managed && matches_svc(cdef, exp);
                        }
                    }
                    if (is_addr_arith) {
                        if (total_args != 2u || sub_tracked != 1ull || !c_has_ret) return false;
                        StackVal res{};
                        res.tracked = true;
                        res.elem = sub_elems[0];
                        if (!push1(res)) return false;
                        break;
                    }
                    const bool is_addr_query =
                        (cm.name == "AreSame" && matches_svc(cdef, Service::SameAddress)) ||
                        (cm.name == "IsNullRef" && matches_svc(cdef, Service::IsNullLocation)) ||
                        (cm.name == "ByteOffset" && matches_svc(cdef, Service::ByteDistance)) ||
                        (cm.name == "IsAddressLessThan" && matches_svc(cdef, Service::AddressLessThan)) ||
                        (cm.name == "IsAddressGreaterThan" && matches_svc(cdef, Service::AddressGreaterThan));
                    if (is_addr_query) {
                        if (!c_has_ret) return false;
                        if (!push1({})) return false;
                        break;
                    }
                    if (cm.name == "ReadUnaligned" && matches_svc(cdef, Service::ReadUnaligned)) {
                        if (total_args != 1u || sub_tracked != 1ull || sub_elems[0] != 0x05u || !c_has_ret ||
                            csig.return_type.element == 0x10u || csig.return_type.element == 0x0fu) {
                            return false;
                        }
                        if (!push1({})) return false;
                        break;
                    }
                    if (cm.name == "As" && matches_svc(cdef, Service::ReinterpretByRef)) {
                        if (total_args != 1u || sub_tracked != 1ull || ctarg_cnt != 2u || !c_has_ret) {
                            return false;
                        }
                        const auto from_w = closed_prim_elem_width(ctargs[0]);
                        const auto to_w = closed_prim_elem_width(ctargs[1]);
                        if (!from_w || !to_w || ctargs[0] != sub_elems[0] ||
                            (to_w != from_w && to_w != 1u)) {
                            return false;
                        }
                        StackVal res{};
                        res.tracked = true;
                        res.elem = ctargs[1];
                        if (!push1(res)) return false;
                        break;
                    }
                    // Reject any other Unsafe.* operation (Write, WriteUnaligned, CopyBlock, AsRef, etc.).
                    return false;
                }
                // Transitive static CoreLib helper: forbid untracked ByRef params and ByRef return.
                if (csig.return_type.element == 0x10u || csig.return_type.element == 0x0fu ||
                    csig.return_type.element == 0x16u) {
                    return false;
                }
                for (std::size_t p = 0; p < csig.parameters.size(); ++p) {
                    if (!(sub_tracked & (std::uint64_t{1} << p)) &&
                        (csig.parameters[p].element == 0x10u || csig.parameters[p].element == 0x0fu)) {
                        return false;
                    }
                }
                if (!prove_callee_readonly(table, core, cdef.token, false,
                                           ctargs.data(), ctarg_cnt, sub_tracked, sub_elems,
                                           active, proven, depth + 1u, budget, remaining)) {
                    return false;
                }
                if (c_has_ret && !push1({})) return false;
                break;
            }
            // Direct instance call on tracked primitive `this` (e.g., Double::Equals(object) -> Double::Equals(double)).
            if (sub_tracked != 1ull || !is_closed_fixed_prim_elem(sub_elems[0]) || ctarg_cnt != 0u) {
                return false;
            }
            const auto cm = image.method(cdef.token);
            if (core_typedef_to_prim_elem(scope, core, {core, cm.owner}) != sub_elems[0]) return false;
            if (!prove_callee_readonly(table, core, cdef.token, true, nullptr, 0u,
                                       1ull, sub_elems, active, proven, depth + 1u,
                                       budget, remaining)) {
                return false;
            }
            if (c_has_ret && !push1({})) return false;
            break;
        }
        case C::Br:
        case C::Leave: {
            falls_through = false;
            const auto tgt = find_index(ins.operand);
            if (!merge_into(tgt, cur)) return false;
            break;
        }
        case C::Brfalse:
        case C::Brtrue: {
            StackVal v{};
            if (!pop1(v) || v.tracked) return false;
            const auto tgt = find_index(ins.operand);
            if (v.known_bool) {
                const bool take = ins.code == C::Brtrue ? v.bool_val : !v.bool_val;
                if (take) {
                    falls_through = false;
                    if (!merge_into(tgt, cur)) return false;
                }
            } else {
                if (!merge_into(tgt, cur)) return false;
            }
            break;
        }
        case C::Beq: case C::Bge: case C::Bgt: case C::Ble: case C::Blt:
        case C::BneUn: case C::BgeUn: case C::BgtUn: case C::BleUn: case C::BltUn: {
            StackVal b{}, a{};
            if (!pop1(b) || !pop1(a) || a.tracked || b.tracked) return false;
            const auto tgt = find_index(ins.operand);
            if (!merge_into(tgt, cur)) return false;
            break;
        }
        case C::Switch: {
            StackVal v{};
            if (!pop1(v) || v.tracked) return false;
            for (const auto t : ins.targets) {
                if (!merge_into(find_index(t), cur)) return false;
            }
            break;
        }
        case C::Ret: {
            falls_through = false;
            if (has_return) {
                StackVal v{};
                if (!pop1(v) || v.tracked) return false;
            }
            if (cur.stack_depth != 0u) return false;
            break;
        }
        case C::Throw: {
            falls_through = false;
            StackVal v{};
            if (!pop1(v) || v.tracked) return false;
            break;
        }
        default:
            return false;
        }

        if (!falls_through) break;
        const std::size_t next_idx = idx + 1u;
        if (next_idx >= code.size()) return false;
        if (is_target[next_idx]) {
            if (!merge_into(next_idx, cur)) return false;
            break;
        }
        idx = next_idx;
        }
    }

    if (proven.size() < 64u) proven.push_back(key);
    return true;
}

inline bool readonly_verified_helper(const Table& table, Id caller, const ir::ManagedSite& site,
                                     SlotMask state, SlotMask identity,
                                     const std::array<Id, 128>& slot_types, Id* remaining,
                                     CalleeObligation* out_obligation = nullptr) {
    const auto& b = site.binding;
    if (site.op != ir::ManagedOp::Call || b.service || !intrinsic_call::static_call(b) ||
        site.count != b.parameters.size() || site.count > 64u ||
        !(site.result == b.value) || b.value.readonly_byref) {
        return false;
    }
    const bool scalar_result = b.value.kind == Kind::I32 || b.value.kind == Kind::I64 ||
                               b.value.kind == Kind::F32 || b.value.kind == Kind::F64 ||
                               b.value.kind == Kind::NativeInt;
    if (!scalar_result) return false;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) return false;
    const auto& callee = table.method(b.symbol);
    if (callee.definition.image != *core || !(callee.flags & 0x10u) || (callee.flags & 0x440u) ||
        (callee.flags & 0x1800u) == 0x1800u || callee.vararg ||
        !table.type(callee.owner).arguments.empty() ||
        callee.parameters.size() != site.count || callee.arguments.size() > 4u) {
        return false;
    }
    const auto res_elem = callee.result ? table.type(callee.result).element : 0u;
    if (res_elem == 0x0fu || res_elem == 0x10u || res_elem == 0x16u ||
        !binding_value_matches_type(table, b.value, callee.result, false)) {
        return false;
    }

    std::uint64_t tracked_params = 0;
    std::array<std::uint8_t, 64> tracked_elems{};
    std::array<Id, 64> tracked_types{};
    for (Id i = 0; i < site.count; ++i) {
        const Id arg_slot = site.source + i;
        const bool tracked = state.test(arg_slot);
        const auto& param = b.parameters[i];
        if (!binding_value_matches_type(table, param, callee.parameters[i], tracked)) {
            return false;
        }
        if (tracked) {
            if (identity.test(arg_slot) || param.kind != Kind::ByRef || !param.type ||
                !slot_types[arg_slot] || slot_types[arg_slot] != param.type ||
                !closed_fixed_primitive(table, param.type)) {
                return false;
            }
            bool rooted = false;
            for (const auto& root : site.roots) {
                if (root.slot == arg_slot) {
                    if (rooted || root.value.kind != Kind::ByRef || root.value.type != param.type) {
                        return false;
                    }
                    rooted = true;
                }
            }
            if (!rooted) return false;
            tracked_params |= (std::uint64_t{1} << i);
            tracked_elems[i] = table.type(param.type).element;
            tracked_types[i] = param.type;
        } else if (param.kind == Kind::ByRef) {
            return false;
        }
    }
    if (!tracked_params) return false;

    const auto def = table.method(caller).definition;
    if (remaining) {
        intrinsic_call::reserve_scans(def, site.il_offset,
                                      scope.image(def.image).body(def.token).il.size, *remaining);
    }
    const bool call_ok = callee.arguments.empty()
        ? direct_call_matches(table, caller, site.il_offset, callee.definition)
        : (intrinsic_call::call_operand(table, caller, site.il_offset, b.symbol) != 0);
    if (!call_ok) return false;

    std::array<std::uint8_t, 4> type_args{};
    for (std::size_t k = 0; k < callee.arguments.size(); ++k) {
        type_args[k] = closed_fixed_primitive(table, callee.arguments[k])
            ? table.type(callee.arguments[k]).element : 0u;
    }
    std::vector<ReadonlyCalleeKey> active;
    std::vector<ReadonlyCalleeKey> proven;
    Id budget = 1u << 16;
    if (!prove_callee_readonly(table, *core, callee.definition.token, false,
                               type_args.data(), callee.arguments.size(),
                               tracked_params, tracked_elems, active, proven, 0u,
                               budget, remaining)) {
        return false;
    }
    if (out_obligation) {
        out_obligation->method = b.symbol;
        out_obligation->tracked_mask = tracked_params;
        out_obligation->tracked_types = tracked_types;
    }
    return true;
}

inline bool stale_managed_site_violation(const ir::ManagedSite& site, Id slots,
                                         SlotMask stale_managed) noexcept {
    // Any scalar-overwritten tainted slot preserved in site.roots would survive
    // Invocation::prepare_roots(site) with its old ManagedAddress intact.
    for (const auto& root : site.roots) {
        if (root.slot >= slots || stale_managed.test(root.slot)) {
            return true;
        }
    }
    // Belt-and-suspenders for standalone verify() callers with omitted site.roots.
    using M = ir::ManagedOp;
    if (site.op == M::Copy && site.count >= 1u &&
        site.result.kind == Kind::ByRef && stale_managed.test(site.source)) {
        return true;
    }
    if ((site.op == M::StoreIndirect || site.op == M::LoadIndirect ||
         site.op == M::AddressLoad || site.op == M::AddressCast ||
         site.op == M::AddressAdd || site.op == M::AddressSub ||
         site.op == M::InitObject || site.op == M::CopyObject ||
         site.op == M::CopyBlock || site.op == M::InitBlock ||
         site.op == M::FieldAddress || site.op == M::Return) &&
        site.count >= 1u && stale_managed.test(site.source)) {
        return true;
    }
    if (site.op == M::Call || site.op == M::CallVirt || site.op == M::NewObject) {
        const bool has_recv = site.op != M::NewObject && site.binding.owner.kind != Kind::Void;
        if (has_recv && site.count >= 1u && stale_managed.test(site.source)) {
            return true;
        }
        const Id arg_base = has_recv ? 1u : 0u;
        for (Id i = 0; i < site.binding.parameters.size() && arg_base + i < site.count; ++i) {
            if (site.binding.parameters[i].kind == Kind::ByRef &&
                stale_managed.test(site.source + arg_base + i)) {
                return true;
            }
        }
    }
    return false;
}

inline void verify_readonly_ref(const Table& table, Id caller, const ir::CheckedMethod& method,
                                Id* remaining, std::vector<CalleeObligation>* out_callees = nullptr) {
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto def = table.method(caller).definition;
    const bool is_string_ctor = matches_string_constructor(scope, def, true);
    auto reject = [&](Id offset, const char* reason = "Readonly span reference requires verified read-only consumer") {
        throw Failure{Error::Unsupported, reason, unknown_offset, offset, def.token, 0, def.image};
    };

    std::vector<std::uint8_t> producer(method.sites.size(), 0);
    bool has_producer = false;
    bool has_widen = false;
    for (Id s = 0; s < method.sites.size(); ++s) {
        const auto& site = method.sites[s];
        if (site.binding.service) {
            if (static_cast<Service>(site.binding.service) == Service::ReadonlyByteWiden) {
                has_widen = true;
            }
            continue;
        }
        std::uint8_t kind = 0;
        if (site.op == ir::ManagedOp::Call || site.op == ir::ManagedOp::CallVirt ||
            site.op == ir::ManagedOp::CallIndirect || site.op == ir::ManagedOp::LoadFunction ||
            site.op == ir::ManagedOp::LoadVirtualFunction || site.op == ir::ManagedOp::NewDelegate) {
            const Id sym = site.op == ir::ManagedOp::NewDelegate ? site.binding.function : site.binding.symbol;
            if (!is_tracked_ref_target(table, sym, kind) &&
                !(site.op == ir::ManagedOp::CallIndirect &&
                  is_tracked_ref_target(table, site.binding.function, kind))) continue;
            if (kind == 1 && site.op == ir::ManagedOp::Call && is_string_ctor && site.il_offset == 0x23) {
                continue;
            }
            if (site.op != ir::ManagedOp::Call) {
                reject(site.il_offset, "Readonly span reference cannot be invoked indirectly");
            }
            producer[s] = kind;
            has_producer = true;
        }
    }
    if (has_widen && !has_producer) reject(unknown_offset);
    if (!has_producer) return;

    if (!core || def.image != *core || !scope.is_framework(*core)) {
        reject(unknown_offset, "Readonly span reference requires framework caller");
    }
    const auto il_bytes = scope.image(def.image).body(def.token).il.size;
    for (Id s = 0; s < method.sites.size(); ++s) {
        if (!producer[s]) continue;
        const auto& site = method.sites[s];
        if (site.count != site.binding.parameters.size() || site.source != site.destination ||
            !(site.result == site.binding.value) || site.result.kind != Kind::ByRef) {
            reject(site.il_offset);
        }
        if (remaining) {
            intrinsic_call::reserve_scans(def, site.il_offset, il_bytes, *remaining);
            intrinsic_call::reserve_scans(def, site.il_offset, il_bytes, *remaining);
        }
        if (producer[s] == 1) {
            if (!readonly_span_ref_call(table, caller, site.binding) ||
                !intrinsic_call::call_operand(table, caller, site.il_offset, site.binding.symbol)) {
                reject(site.il_offset);
            }
        } else {
            if (!intrinsic_call::static_call(site.binding) ||
                !direct_call_matches(table, caller, site.il_offset,
                                     table.method(site.binding.symbol).definition)) {
                reject(site.il_offset);
            }
        }
    }

    if (readonly_ref_getter(table, caller)) {
        if (!method.regions.empty() || has_widen) reject(unknown_offset);
        for (Id i = 0; i < method.instructions.size(); ++i) {
            const auto& ins = method.instructions[i];
            if (ins.op != ir::Op::Managed || ins.y >= method.sites.size() || !producer[ins.y]) continue;
            if (producer[ins.y] != 1) reject(ins.il_offset);
            const auto& first = method.sites[ins.y];
            const auto next = i + 1 < method.instructions.size() && query_detail::single_block(method, i, 2)
                ? query_detail::site_at(method, i + 1) : nullptr;
            if (!next || next->op != ir::ManagedOp::Return || next->count != 1 ||
                next->source != first.destination) {
                reject(first.il_offset);
            }
        }
        return;
    }

    const Id slots = method.slot_count;
    if (!method.regions.empty() || method.blocks.empty() || !slots || slots > 128 ||
        method.argument_count > slots || method.local_count > slots - method.argument_count) {
        reject(unknown_offset);
    }
    const auto& code = method.instructions;
    const auto& blocks = method.blocks;
    std::vector<Id> starts(code.size(), UINT32_MAX);
    Id pos = 0;
    for (Id b = 0; b < blocks.size(); ++b) {
        const auto& block = blocks[b];
        if (!block.count || block.first != pos || block.count > code.size() - pos) {
            reject(unknown_offset);
        }
        starts[pos] = b;
        pos += block.count;
    }
    if (pos != code.size()) reject(unknown_offset);

    SlotMask addressed{};
    for (const auto& site : method.sites) {
        if (site.op == ir::ManagedOp::Address && site.source < slots) {
            addressed.set(site.source);
        }
    }

    Id budget = 1u << 16;
    auto charge = [&](Id amount, Id offset) {
        if (amount > budget) {
            throw Failure{Error::LimitExceeded, "Readonly span reference analysis limit exceeded",
                          unknown_offset, offset, def.token, 0, def.image};
        }
        budget -= amount;
        if (remaining) {
            if (amount > *remaining) {
                throw Failure{Error::LimitExceeded, "Readonly span reference analysis limit exceeded",
                              unknown_offset, offset, def.token, 0, def.image};
            }
            *remaining -= amount;
        }
    };

    auto target_pc = [&](Id il_offset, Id at) -> Id {
        for (Id i = 0; i < code.size(); ++i) {
            if (code[i].il_offset == il_offset) return i;
        }
        reject(at);
        return 0;
    };

    std::vector<SlotMask> inputs(blocks.size());
    std::vector<SlotMask> raw_inputs(blocks.size());
    std::vector<SlotMask> identity_inputs(blocks.size());
    std::vector<SlotMask> stale_inputs(blocks.size());
    std::vector<std::array<Id, 128>> type_inputs(blocks.size());
    std::vector<std::uint8_t> reached(blocks.size(), 0);
    std::vector<std::uint8_t> queued(blocks.size(), 0);
    std::vector<Id> work{0};
    reached[0] = 1;
    queued[0] = 1;

    auto merge = [&](Id pc, SlotMask state, SlotMask raw, SlotMask id_state,
                     SlotMask stale_managed, const std::array<Id, 128>& slot_types, Id at) {
        if (pc >= code.size() || starts[pc] == UINT32_MAX) reject(at);
        const Id next = starts[pc];
        const bool first_visit = !reached[next];
        reached[next] = 1;
        bool t_changed = false;
        for (Id s = 0; s < slots; ++s) {
            const bool dt = inputs[next].test(s);
            const bool st = state.test(s);
            if (dt && st) {
                if (type_inputs[next][s] != slot_types[s] && type_inputs[next][s] != 0u) {
                    type_inputs[next][s] = 0u;
                    t_changed = true;
                }
            } else if (st && !dt) {
                type_inputs[next][s] = slot_types[s];
                t_changed = true;
            }
        }
        const bool s_changed = inputs[next].merge(state);
        const bool r_changed = raw_inputs[next].merge(raw);
        const bool i_changed = identity_inputs[next].merge(id_state);
        const bool st_changed = stale_inputs[next].merge(stale_managed);
        if ((s_changed || r_changed || i_changed || st_changed || t_changed || first_visit) && !queued[next]) {
            queued[next] = 1;
            work.push_back(next);
        }
    };

    while (!work.empty()) {
        const Id b = work.back();
        work.pop_back();
        queued[b] = 0;
        const auto& block = blocks[b];
        charge(block.count + 1, code[block.first].il_offset);
        SlotMask state = inputs[b];
        SlotMask raw = raw_inputs[b];
        SlotMask identity = identity_inputs[b];
        SlotMask stale_managed = stale_inputs[b];
        std::array<Id, 128> slot_types = type_inputs[b];
        auto scalar_overwrite = [&](Id slot) {
            if (slot < slots) {
                if (state.test(slot)) stale_managed.set(slot);
                state.clear(slot);
                raw.clear(slot);
                identity.clear(slot);
                slot_types[slot] = 0u;
            }
        };
        const Id end = block.first + block.count;
        for (Id pc = block.first; pc < end; ++pc) {
            const auto& ins = code[pc];
            const auto op = ins.op;
            const Id offset = ins.il_offset;
            const bool last = pc + 1 == end;
            if (op == ir::Op::Br) {
                if (!last) reject(offset);
                merge(ins.z, state, raw, identity, stale_managed, slot_types, offset);
                break;
            }
            if (op == ir::Op::Brtrue || op == ir::Op::Brfalse) {
                if (!last || state.test(ins.x)) reject(offset);
                merge(ins.z, state, raw, identity, stale_managed, slot_types, offset);
                merge(end, state, raw, identity, stale_managed, slot_types, offset);
                break;
            }
            if ((op >= ir::Op::Beq && op <= ir::Op::BltUn) ||
                (op >= ir::Op::Bge64 && op <= ir::Op::Blt64) ||
                ir::floating_branch(op)) {
                if (!last || state.test(ins.x) || state.test(ins.y)) reject(offset);
                merge(ins.z, state, raw, identity, stale_managed, slot_types, offset);
                merge(end, state, raw, identity, stale_managed, slot_types, offset);
                break;
            }
            if (op == ir::Op::Ret || op == ir::Op::RetVoid) {
                if (!last || (op == ir::Op::Ret && state.test(ins.x))) reject(offset);
                break;
            }
            if (op != ir::Op::Managed) {
                if (op == ir::Op::Call) {
                    if (ins.x > slots || ins.z > slots - ins.x) reject(offset);
                    for (Id i = 0; i < ins.z; ++i) {
                        if (state.test(ins.x + i) || stale_managed.test(ins.x + i)) reject(offset);
                    }
                    scalar_overwrite(ins.x);
                } else if (op == ir::Op::StoreStatic) {
                    if (state.test(ins.x)) reject(offset);
                } else if (op == ir::Op::ConstI32 || op == ir::Op::ConstI64 ||
                           op == ir::Op::ConstF32 || op == ir::Op::ConstF64 ||
                           op == ir::Op::LoadStatic) {
                    scalar_overwrite(ins.x);
                } else if (op == ir::Op::Move || op == ir::Op::Move64 ||
                           op == ir::Op::Neg || op == ir::Op::Not ||
                           op == ir::Op::Neg64 || op == ir::Op::Not64 ||
                           op == ir::Op::NegF32 || op == ir::Op::NegF64 ||
                           (op >= ir::Op::ConvU1 && op <= ir::Op::ConvI4) ||
                           (op >= ir::Op::I32ToF32 && op <= ir::Op::F64ToU64)) {
                    if (state.test(ins.y)) reject(offset);
                    scalar_overwrite(ins.x);
                } else if (op != ir::Op::Nop) {
                    if (state.test(ins.y) || state.test(ins.z)) reject(offset);
                    scalar_overwrite(ins.x);
                }
                if (last) merge(end, state, raw, identity, stale_managed, slot_types, offset);
                continue;
            }
            if (ins.y >= method.sites.size()) reject(offset);
            const auto& site = method.sites[ins.y];
            if (site.il_offset != offset || site.source != ins.x || site.count != ins.z ||
                site.source > slots || site.count > slots - site.source) {
                reject(offset);
            }
            if (stale_managed_site_violation(site, slots, stale_managed)) {
                reject(offset);
            }
            // Invocation::prepare_roots(site) clears every slot absent from site.roots,
            // and no stale_managed slot is in site.roots after the check above.
            stale_managed = SlotMask{};
            bool consumed = false;
            bool id_only = false;
            for (Id i = 0; i < site.count; ++i) {
                if (state.test(site.source + i)) {
                    consumed = true;
                    id_only |= identity.test(site.source + i);
                }
            }
            bool produces = false;
            bool produces_raw = false;
            bool produces_identity = false;
            Id produces_type = 0u;
            if (producer[ins.y]) {
                if (consumed || site.result.kind != Kind::ByRef || !site.result.type ||
                    site.destination >= slots || addressed.test(site.destination)) {
                    reject(offset);
                }
                produces = true;
                produces_raw = true;
                produces_identity = producer[ins.y] == 1 &&
                    !(site.result.kind == Kind::ByRef && site.result.type &&
                      closed_fixed_primitive(table, site.result.type));
                produces_type = site.result.type;
            } else if (consumed) {
                CalleeObligation obligation{};
                if (site.op == ir::ManagedOp::Copy) {
                    if (site.count != 1 || !slot_types[site.source] ||
                        site.result.kind != Kind::ByRef ||
                        !site.result.type || site.result.type != slot_types[site.source] ||
                        site.destination >= slots || addressed.test(site.destination)) {
                        reject(offset);
                    }
                    produces = true;
                    produces_raw = raw.test(site.source);
                    produces_identity = identity.test(site.source);
                    produces_type = slot_types[site.source];
                } else if (site.op == ir::ManagedOp::AddressCast) {
                    if (id_only || site.count != 1 || !slot_types[site.source] ||
                        site.result.kind != Kind::ByRef ||
                        !site.result.type || !site.result.readonly_byref ||
                        site.destination >= slots || addressed.test(site.destination)) {
                        reject(offset);
                    }
                    produces = true;
                    produces_raw = false;
                    produces_type = site.result.type;
                } else if (site.op == ir::ManagedOp::AddressAdd || site.op == ir::ManagedOp::AddressSub) {
                    if (id_only || site.count != 2 || !state.test(site.source) || state.test(site.source + 1) ||
                        !slot_types[site.source] ||
                        site.result.kind != Kind::ByRef || !site.result.type ||
                        site.result.type != slot_types[site.source] ||
                        !site.result.readonly_byref || site.destination >= slots ||
                        addressed.test(site.destination)) {
                        reject(offset);
                    }
                    produces = true;
                    produces_raw = !site.result.readonly_byref && raw.test(site.source);
                    produces_type = site.result.type;
                } else if (site.op == ir::ManagedOp::LoadIndirect || site.op == ir::ManagedOp::AddressLoad) {
                    if (id_only || site.count != 1 || !slot_types[site.source] ||
                        site.result.kind == Kind::ByRef || site.result.kind == Kind::Void) {
                        reject(offset);
                    }
                } else if (site.op == ir::ManagedOp::Call && site.binding.service) {
                    const auto svc = static_cast<Service>(site.binding.service);
                    const bool is_ro_cast = svc == Service::ReadonlyBytes || svc == Service::ReadonlyByteWiden;
                    if (svc == Service::AddInt32 || svc == Service::AddNativeInt ||
                        svc == Service::AddNativeUInt || svc == Service::AddBytesNativeInt ||
                        svc == Service::AddBytesNativeUInt ||
                        svc == Service::SubtractByRefInt32 || svc == Service::SubtractByRefNativeInt ||
                        svc == Service::SubtractByRefNativeUInt || is_ro_cast) {
                        const Id expected_count = is_ro_cast ? 1u : 2u;
                        if (id_only || site.count != expected_count ||
                            site.binding.parameters.size() != expected_count ||
                            !state.test(site.source) || !slot_types[site.source] ||
                            site.binding.parameters[0].type != slot_types[site.source] ||
                            (expected_count == 2u && (state.test(site.source + 1) ||
                                                      site.result.type != slot_types[site.source])) ||
                            (svc == Service::ReadonlyByteWiden && !raw.test(site.source)) ||
                            (svc == Service::ReadonlyBytes && span_search(table, caller) &&
                             !valid_site(table, caller, site)) ||
                            site.result.kind != Kind::ByRef || !site.result.type ||
                            site.destination >= slots || addressed.test(site.destination)) {
                            reject(offset);
                        }
                        produces = true;
                        produces_raw = !is_ro_cast && raw.test(site.source);
                        produces_type = site.result.type;
                    } else if (svc == Service::IdentityByRef) {
                        if (site.count != 1 || site.binding.parameters.size() != 1u ||
                            !state.test(site.source) || !slot_types[site.source] ||
                            site.binding.parameters[0].type != slot_types[site.source] ||
                            site.result.kind != Kind::ByRef ||
                            site.result.type != slot_types[site.source] ||
                            site.destination >= slots || addressed.test(site.destination)) {
                            reject(offset);
                        }
                        produces = true;
                        produces_raw = raw.test(site.source);
                        produces_identity = identity.test(site.source);
                        produces_type = slot_types[site.source];
                    } else if (svc == Service::ReadUnaligned) {
                        if (id_only || site.count != 1 || !slot_types[site.source] ||
                            (!site.binding.parameters.empty() &&
                             (site.binding.parameters.size() != 1u ||
                              site.binding.parameters[0].type != slot_types[site.source])) ||
                            site.result.kind == Kind::ByRef || site.result.kind == Kind::Void) {
                            reject(offset);
                        }
                    } else if (svc == Service::CopyBlockUnaligned) {
                        if (id_only || site.count != 3 || !slot_types[site.source + 1] ||
                            (!site.binding.parameters.empty() &&
                             (site.binding.parameters.size() != 3u ||
                              site.binding.parameters[1].type != slot_types[site.source + 1])) ||
                            site.result.kind != Kind::Void ||
                            state.test(site.source) || !state.test(site.source + 1) ||
                            state.test(site.source + 2)) {
                            reject(offset);
                        }
                    } else if (svc == Service::SameAddress || svc == Service::ByteDistance ||
                               svc == Service::SameRootByteOffset ||
                               svc == Service::IsNullLocation ||
                               svc == Service::AddressLessThan || svc == Service::AddressGreaterThan) {
                        if (site.result.kind == Kind::ByRef || site.result.kind == Kind::Void) {
                            reject(offset);
                        }
                        for (Id i = 0; i < site.count; ++i) {
                            if (state.test(site.source + i) && !slot_types[site.source + i]) {
                                reject(offset);
                            }
                        }
                        if (!site.binding.parameters.empty()) {
                            if (site.binding.parameters.size() != site.count) reject(offset);
                            for (Id i = 0; i < site.count; ++i) {
                                if (state.test(site.source + i) &&
                                    site.binding.parameters[i].type != slot_types[site.source + i]) {
                                    reject(offset);
                                }
                            }
                        }
                    } else {
                        reject(offset);
                    }
                } else if (site.op == ir::ManagedOp::Call && !site.binding.service &&
                           box_value_wrapper(table, site.binding.symbol)) {
                    if (id_only) reject(offset);
                    if (remaining) {
                        intrinsic_call::reserve_scans(def, offset, il_bytes, *remaining);
                        const auto box_def = table.method(site.binding.symbol).definition;
                        intrinsic_call::reserve_scans(
                            box_def, 0, scope.image(box_def.image).body(box_def.token).il.size, *remaining);
                    }
                    if (site.count != 2 || site.binding.parameters.size() != 2u ||
                        !state.test(site.source) || state.test(site.source + 1) ||
                        !slot_types[site.source] ||
                        site.binding.parameters[0].type != slot_types[site.source] ||
                        site.result.kind != Kind::Ref || !site.result.type ||
                        table.type(site.result.type).element != 0x1cu ||
                        !direct_call_matches(table, caller, offset, {*core, 0x06008124u})) {
                        reject(offset);
                    }
                    if (out_callees) {
                        obligation.method = site.binding.symbol;
                        obligation.tracked_mask = std::uint64_t{1};
                        obligation.tracked_types[0] = slot_types[site.source];
                        out_callees->push_back(obligation);
                    }
                } else if (!id_only &&
                           readonly_verified_helper(table, caller, site, state, identity, slot_types,
                                                    remaining, out_callees ? &obligation : nullptr)) {
                    if (out_callees) out_callees->push_back(obligation);
                } else if (!id_only && site.op == ir::ManagedOp::Call && !site.binding.service &&
                           site.binding.symbol && !site.binding.constructor && !site.binding.delegate &&
                           !site.binding.host_callback && !site.binding.constrained_type &&
                           site.binding.transfer == ir::CallTransfer::Normal &&
                           site.binding.vararg_start == UINT32_MAX &&
                           !site.binding.writes_receiver && !site.binding.writes_last_argument &&
                           !site.binding.readonly_element &&
                           site.result == site.binding.value &&
                           site.result.kind != Kind::ByRef && site.result.kind != Kind::Value) {
                    const auto& binding = site.binding;
                    const bool has_recv = binding.owner.kind != Kind::Void;
                    const Id arg_base = has_recv ? 1u : 0u;
                    const auto& callee = table.method(binding.symbol);
                    const auto res_elem = callee.result ? table.type(callee.result).element : 0u;
                    bool ok = callee.definition.image == *core &&
                              static_cast<bool>(callee.flags & 0x10u) == !has_recv &&
                              !(callee.flags & 0x440u) && (callee.flags & 0x1800u) != 0x1800u &&
                              !callee.vararg && callee.parameters.size() == binding.parameters.size() &&
                              res_elem != 0x0fu && res_elem != 0x10u &&
                              site.count == binding.parameters.size() + arg_base &&
                              !(has_recv && state.test(site.source));
                    bool saw_tainted = false;
                    for (Id i = 0; ok && i < binding.parameters.size(); ++i) {
                        const Id arg_slot = site.source + arg_base + i;
                        if (!state.test(arg_slot)) continue;
                        saw_tainted = true;
                        const auto& param = binding.parameters[i];
                        const auto& pt = table.type(callee.parameters[i]);
                        if (raw.test(arg_slot) || param.kind != Kind::ByRef || !param.type ||
                            !slot_types[arg_slot] || param.type != slot_types[arg_slot] ||
                            !param.readonly_byref || pt.element != 0x0fu || pt.arguments.size() != 1u ||
                            pt.arguments[0] != param.type) {
                            ok = false;
                            break;
                        }
                        bool rooted = false;
                        for (const auto& root : site.roots) {
                            if (root.slot == arg_slot) {
                                if (rooted || root.value.kind != Kind::ByRef ||
                                    root.value.type != param.type || !root.value.readonly_byref) {
                                    ok = false;
                                    break;
                                }
                                rooted = true;
                            }
                        }
                        if (!rooted) ok = false;
                    }
                    if (ok && saw_tainted && remaining) {
                        intrinsic_call::reserve_scans(def, offset, il_bytes, *remaining);
                    }
                    if (!ok || !saw_tainted ||
                        !direct_call_matches(table, caller, offset, callee.definition)) {
                        reject(offset);
                    }
                } else {
                    reject(offset);
                }
            } else if (site.op == ir::ManagedOp::Call &&
                       (static_cast<Service>(site.binding.service) == Service::ReadonlyByteWiden ||
                        static_cast<Service>(site.binding.service) == Service::ReadonlyBytes)) {
                reject(offset);
            }
            if (site.result.kind != Kind::Void) {
                if (site.destination >= slots) reject(offset);
                if (produces) {
                    state.set(site.destination);
                    if (produces_raw) raw.set(site.destination);
                    else raw.clear(site.destination);
                    if (produces_identity) identity.set(site.destination);
                    else identity.clear(site.destination);
                    slot_types[site.destination] = produces_type;
                } else {
                    state.clear(site.destination);
                    raw.clear(site.destination);
                    identity.clear(site.destination);
                    slot_types[site.destination] = 0u;
                }
            }
            if (site.op == ir::ManagedOp::Return || site.op == ir::ManagedOp::Throw ||
                site.op == ir::ManagedOp::Rethrow || site.op == ir::ManagedOp::EndFilter ||
                site.op == ir::ManagedOp::EndFinally) {
                if (!last) reject(offset);
                break;
            }
            if (site.op == ir::ManagedOp::Leave) {
                if (!last) reject(offset);
                merge(target_pc(site.binding.symbol, offset), state, raw, identity, stale_managed, slot_types, offset);
                break;
            }
            if (site.op == ir::ManagedOp::Switch) {
                if (!last) reject(offset);
                if (site.switch_selector <= UINT32_MAX) {
                    const auto value = static_cast<Id>(site.switch_selector);
                    const auto target = value < site.switch_targets.size()
                        ? site.switch_targets[value] : site.switch_fallthrough;
                    merge(target_pc(target, offset), state, raw, identity, stale_managed, slot_types, offset);
                } else {
                    for (const auto il : site.switch_targets) {
                        merge(target_pc(il, offset), state, raw, identity, stale_managed, slot_types, offset);
                    }
                    merge(target_pc(site.switch_fallthrough, offset), state, raw, identity, stale_managed, slot_types, offset);
                }
                break;
            }
            if (last) merge(end, state, raw, identity, stale_managed, slot_types, offset);
        }
    }
    for (Id b = 0; b < blocks.size(); ++b) {
        if (!reached[b]) reject(code[blocks[b].first].il_offset);
    }
}

template <class DispatchLookup>
inline void verify_checked_callee_readonly(const Table& table, Id method_id,
                                           const ir::CheckedMethod& method,
                                           const CalleeObligation& obligation,
                                           DispatchLookup&& dispatch_lookup,
                                           std::vector<CalleeObligation>& out_callees,
                                           Id* remaining) {
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto& m = table.method(method_id);
    const auto def = m.definition;
    auto reject = [&](Id offset, const char* reason = "Readonly callee IR violates read-only reference contract") {
        throw Failure{Error::Unsupported, reason, unknown_offset, offset, def.token, 0, def.image};
    };

    if (!core || def.image != *core || !scope.is_framework(*core)) {
        reject(unknown_offset, "Readonly callee requires framework method");
    }
    const Id slots = method.slot_count;
    if (!method.regions.empty() || method.blocks.empty() || !slots || slots > 128 ||
        method.argument_count > slots || method.argument_count > 64 ||
        method.local_count > slots - method.argument_count || !obligation.tracked_mask) {
        reject(unknown_offset);
    }
    const std::uint64_t arg_mask = method.argument_count == 64u
        ? ~std::uint64_t{0} : ((std::uint64_t{1} << method.argument_count) - 1u);
    if ((obligation.tracked_mask & ~arg_mask) != 0u) reject(unknown_offset);

    const auto& code = method.instructions;
    const auto& blocks = method.blocks;
    std::vector<Id> starts(code.size(), UINT32_MAX);
    Id pos = 0;
    for (Id b = 0; b < blocks.size(); ++b) {
        const auto& block = blocks[b];
        if (!block.count || block.first != pos || block.count > code.size() - pos) {
            reject(unknown_offset);
        }
        starts[pos] = b;
        pos += block.count;
    }
    if (pos != code.size()) reject(unknown_offset);

    SlotMask addressed{};
    for (const auto& site : method.sites) {
        if (site.op == ir::ManagedOp::Address && site.source < slots) {
            addressed.set(site.source);
        }
    }

    Id budget = 1u << 16;
    auto charge = [&](Id amount, Id offset) {
        if (amount > budget) {
            throw Failure{Error::LimitExceeded, "Readonly span reference analysis limit exceeded",
                          unknown_offset, offset, def.token, 0, def.image};
        }
        budget -= amount;
        if (remaining) {
            if (amount > *remaining) {
                throw Failure{Error::LimitExceeded, "Readonly span reference analysis limit exceeded",
                              unknown_offset, offset, def.token, 0, def.image};
            }
            *remaining -= amount;
        }
    };

    auto target_pc = [&](Id il_offset, Id at) -> Id {
        for (Id i = 0; i < code.size(); ++i) {
            if (code[i].il_offset == il_offset) return i;
        }
        reject(at);
        return 0;
    };

    std::vector<SlotMask> inputs(blocks.size());
    std::vector<SlotMask> stale_inputs(blocks.size());
    std::vector<std::array<Id, 128>> type_inputs(blocks.size());
    std::vector<std::uint8_t> reached(blocks.size(), 0);
    std::vector<std::uint8_t> queued(blocks.size(), 0);
    std::vector<Id> work{0};
    reached[0] = 1;
    queued[0] = 1;

    for (Id i = 0; i < method.argument_count; ++i) {
        if (obligation.tracked_mask & (std::uint64_t{1} << i)) {
            const Id tid = obligation.tracked_types[i];
            if (addressed.test(i) || !tid || !closed_fixed_primitive(table, tid)) {
                reject(unknown_offset);
            }
            inputs[0].set(i);
            type_inputs[0][i] = tid;
        }
    }

    auto merge = [&](Id pc, SlotMask state, SlotMask stale_managed,
                     const std::array<Id, 128>& slot_types, Id at) {
        if (pc >= code.size() || starts[pc] == UINT32_MAX) reject(at);
        const Id next = starts[pc];
        const bool first_visit = !reached[next];
        reached[next] = 1;
        bool t_changed = false;
        for (Id s = 0; s < slots; ++s) {
            const bool dt = inputs[next].test(s);
            const bool st = state.test(s);
            if (dt && st) {
                if (type_inputs[next][s] != slot_types[s] && type_inputs[next][s] != 0u) {
                    type_inputs[next][s] = 0u;
                    t_changed = true;
                }
            } else if (st && !dt) {
                type_inputs[next][s] = slot_types[s];
                t_changed = true;
            }
        }
        const bool s_changed = inputs[next].merge(state);
        const bool st_changed = stale_inputs[next].merge(stale_managed);
        if ((s_changed || st_changed || t_changed || first_visit) && !queued[next]) {
            queued[next] = 1;
            work.push_back(next);
        }
    };

    while (!work.empty()) {
        const Id b = work.back();
        work.pop_back();
        queued[b] = 0;
        const auto& block = blocks[b];
        charge(block.count + 1, code[block.first].il_offset);
        SlotMask state = inputs[b];
        SlotMask stale_managed = stale_inputs[b];
        std::array<Id, 128> slot_types = type_inputs[b];
        auto scalar_overwrite = [&](Id slot) {
            if (slot < slots) {
                if (state.test(slot)) stale_managed.set(slot);
                state.clear(slot);
                slot_types[slot] = 0u;
            }
        };
        const Id end = block.first + block.count;
        for (Id pc = block.first; pc < end; ++pc) {
            const auto& ins = code[pc];
            const auto op = ins.op;
            const Id offset = ins.il_offset;
            const bool last = pc + 1 == end;
            if (op == ir::Op::Br) {
                if (!last) reject(offset);
                merge(ins.z, state, stale_managed, slot_types, offset);
                break;
            }
            if (op == ir::Op::Brtrue || op == ir::Op::Brfalse) {
                if (!last || state.test(ins.x)) reject(offset);
                merge(ins.z, state, stale_managed, slot_types, offset);
                merge(end, state, stale_managed, slot_types, offset);
                break;
            }
            if ((op >= ir::Op::Beq && op <= ir::Op::BltUn) ||
                (op >= ir::Op::Bge64 && op <= ir::Op::Blt64) ||
                ir::floating_branch(op)) {
                if (!last || state.test(ins.x) || state.test(ins.y)) reject(offset);
                merge(ins.z, state, stale_managed, slot_types, offset);
                merge(end, state, stale_managed, slot_types, offset);
                break;
            }
            if (op == ir::Op::Ret || op == ir::Op::RetVoid) {
                if (!last || (op == ir::Op::Ret && state.test(ins.x))) reject(offset);
                break;
            }
            if (op != ir::Op::Managed) {
                if (op == ir::Op::Call) {
                    if (ins.x > slots || ins.z > slots - ins.x) reject(offset);
                    for (Id i = 0; i < ins.z; ++i) {
                        if (state.test(ins.x + i) || stale_managed.test(ins.x + i)) reject(offset);
                    }
                    scalar_overwrite(ins.x);
                } else if (op == ir::Op::StoreStatic) {
                    if (state.test(ins.x)) reject(offset);
                } else if (op == ir::Op::ConstI32 || op == ir::Op::ConstI64 ||
                           op == ir::Op::ConstF32 || op == ir::Op::ConstF64 ||
                           op == ir::Op::LoadStatic) {
                    scalar_overwrite(ins.x);
                } else if (op == ir::Op::Move || op == ir::Op::Move64 ||
                           op == ir::Op::Neg || op == ir::Op::Not ||
                           op == ir::Op::Neg64 || op == ir::Op::Not64 ||
                           op == ir::Op::NegF32 || op == ir::Op::NegF64 ||
                           (op >= ir::Op::ConvU1 && op <= ir::Op::ConvI4) ||
                           (op >= ir::Op::I32ToF32 && op <= ir::Op::F64ToU64)) {
                    if (state.test(ins.y)) reject(offset);
                    scalar_overwrite(ins.x);
                } else if (op != ir::Op::Nop) {
                    if (state.test(ins.y) || state.test(ins.z)) reject(offset);
                    scalar_overwrite(ins.x);
                }
                if (last) merge(end, state, stale_managed, slot_types, offset);
                continue;
            }
            if (ins.y >= method.sites.size()) reject(offset);
            const auto& site = method.sites[ins.y];
            if (site.il_offset != offset || site.source != ins.x || site.count != ins.z ||
                site.source > slots || site.count > slots - site.source) {
                reject(offset);
            }
            if (stale_managed_site_violation(site, slots, stale_managed)) {
                reject(offset);
            }
            stale_managed = SlotMask{};
            bool consumed = false;
            for (Id i = 0; i < site.count; ++i) {
                if (state.test(site.source + i)) {
                    consumed = true;
                    break;
                }
            }
            bool produces = false;
            Id produces_type = 0u;
            if (consumed) {
                if (site.op == ir::ManagedOp::Copy) {
                    if (site.count != 1 || site.binding.service || !slot_types[site.source] ||
                        site.result.kind != Kind::ByRef || !site.result.type ||
                        site.result.type != slot_types[site.source] ||
                        site.destination >= slots || addressed.test(site.destination)) {
                        reject(offset);
                    }
                    produces = true;
                    produces_type = slot_types[site.source];
                } else if (site.op == ir::ManagedOp::AddressCast) {
                    if (site.count != 1 || !slot_types[site.source] ||
                        site.result.kind != Kind::ByRef || !site.result.type ||
                        !site.result.readonly_byref || !closed_fixed_primitive(table, site.result.type) ||
                        site.destination >= slots || addressed.test(site.destination)) {
                        reject(offset);
                    }
                    produces = true;
                    produces_type = site.result.type;
                } else if (site.op == ir::ManagedOp::AddressAdd || site.op == ir::ManagedOp::AddressSub) {
                    if (site.count != 2 || !state.test(site.source) || state.test(site.source + 1) ||
                        !slot_types[site.source] || site.result.kind != Kind::ByRef ||
                        !site.result.type || site.result.type != slot_types[site.source] ||
                        site.destination >= slots || addressed.test(site.destination)) {
                        reject(offset);
                    }
                    produces = true;
                    produces_type = site.result.type;
                } else if (site.op == ir::ManagedOp::LoadIndirect || site.op == ir::ManagedOp::AddressLoad) {
                    if (site.count != 1 || !slot_types[site.source] ||
                        site.result.kind == Kind::ByRef || site.result.kind == Kind::Void) {
                        reject(offset);
                    }
                } else if (site.op == ir::ManagedOp::LoadField) {
                    if (site.count != 1 || site.binding.service || !site.binding.symbol ||
                        !slot_types[site.source] || !closed_fixed_primitive(table, slot_types[site.source]) ||
                        site.result.kind == Kind::ByRef || site.result.kind == Kind::Void ||
                        site.result.kind == Kind::Value ||
                        site.binding.owner.type != slot_types[site.source] ||
                        table.field(site.binding.symbol).owner != slot_types[site.source]) {
                        reject(offset);
                    }
                } else if (site.op == ir::ManagedOp::CallVirt &&
                           static_cast<Service>(site.binding.service) == Service::BoxValue) {
                    if (!valid_box_value_site(table, method_id, site) ||
                        state.test(site.source) || !state.test(site.source + 1) ||
                        !slot_types[site.source + 1] ||
                        slot_types[site.source + 1] != site.binding.parameters[0].type) {
                        reject(offset);
                    }
                } else if (site.op == ir::ManagedOp::Call && site.binding.service) {
                    const auto svc = static_cast<Service>(site.binding.service);
                    if (svc == Service::AddInt32 || svc == Service::AddNativeInt ||
                        svc == Service::AddNativeUInt || svc == Service::AddBytesNativeInt ||
                        svc == Service::AddBytesNativeUInt ||
                        svc == Service::SubtractByRefInt32 || svc == Service::SubtractByRefNativeInt ||
                        svc == Service::SubtractByRefNativeUInt) {
                        if (site.count != 2 || site.binding.parameters.size() != 2u ||
                            !state.test(site.source) || state.test(site.source + 1) ||
                            !slot_types[site.source] ||
                            site.binding.parameters[0].type != slot_types[site.source] ||
                            site.result.kind != Kind::ByRef ||
                            site.result.type != slot_types[site.source] ||
                            site.destination >= slots || addressed.test(site.destination)) {
                            reject(offset);
                        }
                        produces = true;
                        produces_type = site.result.type;
                    } else if (svc == Service::ReinterpretByRef) {
                        if (site.count != 1 || site.binding.parameters.size() != 1u ||
                            !state.test(site.source) || !slot_types[site.source] ||
                            site.binding.parameters[0].type != slot_types[site.source] ||
                            site.result.kind != Kind::ByRef || !site.result.type ||
                            !closed_fixed_primitive(table, site.result.type) ||
                            site.destination >= slots || addressed.test(site.destination)) {
                            reject(offset);
                        }
                        const auto from_w = closed_prim_elem_width(table.type(slot_types[site.source]).element);
                        const auto to_w = closed_prim_elem_width(table.type(site.result.type).element);
                        if (!from_w || !to_w || (to_w != from_w && to_w != 1u)) reject(offset);
                        produces = true;
                        produces_type = site.result.type;
                    } else if (svc == Service::ReadonlyBytes || svc == Service::ReadonlyByteWiden) {
                        if (site.count != 1 || site.binding.parameters.size() != 1u ||
                            !state.test(site.source) || !slot_types[site.source] ||
                            site.binding.parameters[0].type != slot_types[site.source] ||
                            site.result.kind != Kind::ByRef || !site.result.type ||
                            !closed_fixed_primitive(table, site.result.type) ||
                            site.destination >= slots || addressed.test(site.destination)) {
                            reject(offset);
                        }
                        produces = true;
                        produces_type = site.result.type;
                    } else if (svc == Service::IdentityByRef) {
                        if (site.count != 1 || site.binding.parameters.size() != 1u ||
                            !state.test(site.source) || !slot_types[site.source] ||
                            site.binding.parameters[0].type != slot_types[site.source] ||
                            site.result.kind != Kind::ByRef ||
                            site.result.type != slot_types[site.source] ||
                            site.destination >= slots || addressed.test(site.destination)) {
                            reject(offset);
                        }
                        produces = true;
                        produces_type = slot_types[site.source];
                    } else if (svc == Service::ReadUnaligned) {
                        if (site.count != 1 || !slot_types[site.source] ||
                            (!site.binding.parameters.empty() &&
                             (site.binding.parameters.size() != 1u ||
                              site.binding.parameters[0].type != slot_types[site.source])) ||
                            site.result.kind == Kind::ByRef || site.result.kind == Kind::Void) {
                            reject(offset);
                        }
                    } else if (svc == Service::CopyBlockUnaligned) {
                        if (site.count != 3 || !slot_types[site.source + 1] ||
                            (!site.binding.parameters.empty() &&
                             (site.binding.parameters.size() != 3u ||
                              site.binding.parameters[1].type != slot_types[site.source + 1])) ||
                            site.result.kind != Kind::Void ||
                            state.test(site.source) || !state.test(site.source + 1) ||
                            state.test(site.source + 2)) {
                            reject(offset);
                        }
                    } else if (svc == Service::SameAddress || svc == Service::ByteDistance ||
                               svc == Service::SameRootByteOffset ||
                               svc == Service::IsNullLocation ||
                               svc == Service::AddressLessThan || svc == Service::AddressGreaterThan) {
                        if (site.result.kind == Kind::ByRef || site.result.kind == Kind::Void) {
                            reject(offset);
                        }
                        for (Id i = 0; i < site.count; ++i) {
                            if (state.test(site.source + i) && !slot_types[site.source + i]) {
                                reject(offset);
                            }
                        }
                        if (!site.binding.parameters.empty()) {
                            if (site.binding.parameters.size() != site.count) reject(offset);
                            for (Id i = 0; i < site.count; ++i) {
                                if (state.test(site.source + i) &&
                                    site.binding.parameters[i].type != slot_types[site.source + i]) {
                                    reject(offset);
                                }
                            }
                        }
                    } else {
                        reject(offset);
                    }
                } else if (site.op == ir::ManagedOp::Call && !site.binding.service) {
                    const auto& binding = site.binding;
                    if (!binding.symbol || binding.constructor || binding.delegate ||
                        binding.host_callback || binding.constrained_type ||
                        binding.transfer != ir::CallTransfer::Normal ||
                        binding.vararg_start != UINT32_MAX ||
                        binding.writes_receiver || binding.writes_last_argument ||
                        binding.readonly_element || !(site.result == binding.value) ||
                        binding.value.readonly_byref ||
                        binding.value.kind == Kind::ByRef || binding.value.kind == Kind::TypedRef ||
                        site.count > 64u) {
                        reject(offset);
                    }
                    const bool has_recv = binding.owner.kind != Kind::Void;
                    const Id arg_base = has_recv ? 1u : 0u;
                    const auto& callee = table.method(binding.symbol);
                    if (callee.definition.image != *core ||
                        static_cast<bool>(callee.flags & 0x10u) != !has_recv ||
                        (callee.flags & 0x400u) || (callee.flags & 0x1800u) == 0x1800u ||
                        callee.vararg || !table.type(callee.owner).arguments.empty() ||
                        callee.parameters.size() != binding.parameters.size() ||
                        site.count != binding.parameters.size() + arg_base) {
                        reject(offset);
                    }
                    const auto res_elem = callee.result ? table.type(callee.result).element : 0u;
                    if (res_elem == 0x0fu || res_elem == 0x10u || res_elem == 0x16u ||
                        !binding_value_matches_type(table, binding.value, callee.result, false)) {
                        reject(offset);
                    }
                    CalleeObligation sub{};
                    sub.method = binding.symbol;
                    if (has_recv && state.test(site.source)) {
                        if (!slot_types[site.source] || binding.owner.type != slot_types[site.source] ||
                            callee.owner != slot_types[site.source] ||
                            !closed_fixed_primitive(table, slot_types[site.source])) {
                            reject(offset);
                        }
                        sub.tracked_mask |= std::uint64_t{1};
                        sub.tracked_types[0] = slot_types[site.source];
                    }
                    for (Id i = 0; i < binding.parameters.size(); ++i) {
                        const Id arg_slot = site.source + arg_base + i;
                        const bool tracked = state.test(arg_slot);
                        if (!binding_value_matches_type(table, binding.parameters[i],
                                                        callee.parameters[i], tracked)) {
                            reject(offset);
                        }
                        if (tracked) {
                            if (!slot_types[arg_slot] || binding.parameters[i].kind != Kind::ByRef ||
                                binding.parameters[i].type != slot_types[arg_slot] ||
                                !closed_fixed_primitive(table, slot_types[arg_slot])) {
                                reject(offset);
                            }
                            sub.tracked_mask |= (std::uint64_t{1} << (arg_base + i));
                            sub.tracked_types[arg_base + i] = slot_types[arg_slot];
                        }
                    }
                    if (!sub.tracked_mask) reject(offset);
                    out_callees.push_back(sub);
                } else if (site.op == ir::ManagedOp::CallVirt && !site.binding.service) {
                    const auto& binding = site.binding;
                    const Id constraint = binding.constrained_type;
                    if (!binding.symbol || !constraint || binding.constructor || binding.delegate ||
                        binding.host_callback || binding.transfer != ir::CallTransfer::Normal ||
                        binding.vararg_start != UINT32_MAX ||
                        binding.writes_receiver || binding.writes_last_argument ||
                        binding.readonly_element || !(site.result == binding.value) ||
                        binding.value.readonly_byref ||
                        binding.value.kind == Kind::ByRef || binding.value.kind == Kind::TypedRef ||
                        binding.owner.kind == Kind::Void ||
                        site.count != binding.parameters.size() + 1u || site.count > 64u) {
                        reject(offset);
                    }
                    if (!state.test(site.source) || !slot_types[site.source] ||
                        slot_types[site.source] != constraint ||
                        !closed_fixed_primitive(table, constraint)) {
                        reject(offset);
                    }
                    for (Id i = 1; i < site.count; ++i) {
                        if (state.test(site.source + i)) reject(offset);
                    }
                    const auto& slot = table.method(binding.symbol);
                    if (slot.parameters.size() != binding.parameters.size() ||
                        !binding_value_matches_type(table, binding.value, slot.result, false)) {
                        reject(offset);
                    }
                    for (Id i = 0; i < binding.parameters.size(); ++i) {
                        if (!binding_value_matches_type(table, binding.parameters[i],
                                                        slot.parameters[i], false)) {
                            reject(offset);
                        }
                    }
                    Id impl_tok = 0u;
                    if (!resolve_constrained_primitive_impl_method(
                            table, *core, table.type(constraint).element, binding.symbol, impl_tok)) {
                        reject(offset);
                    }
                    const Id dispatched = dispatch_lookup(method_id, offset, binding.symbol, constraint, impl_tok);
                    if (!dispatched) reject(offset);
                    const auto& target = table.method(dispatched);
                    if (target.definition != types::Definition{*core, impl_tok} ||
                        target.owner != constraint || !target.arguments.empty()) {
                        reject(offset);
                    }
                    CalleeObligation sub{};
                    sub.method = dispatched;
                    sub.tracked_mask = std::uint64_t{1};
                    sub.tracked_types[0] = constraint;
                    out_callees.push_back(sub);
                } else {
                    reject(offset);
                }
            }
            if (site.result.kind != Kind::Void) {
                if (site.destination >= slots) reject(offset);
                if (produces) {
                    state.set(site.destination);
                    slot_types[site.destination] = produces_type;
                } else {
                    state.clear(site.destination);
                    slot_types[site.destination] = 0u;
                }
            }
            if (site.op == ir::ManagedOp::Return || site.op == ir::ManagedOp::Throw ||
                site.op == ir::ManagedOp::Rethrow || site.op == ir::ManagedOp::EndFilter ||
                site.op == ir::ManagedOp::EndFinally) {
                if (!last) reject(offset);
                break;
            }
            if (site.op == ir::ManagedOp::Leave) {
                if (!last) reject(offset);
                merge(target_pc(site.binding.symbol, offset), state, stale_managed, slot_types, offset);
                break;
            }
            if (site.op == ir::ManagedOp::Switch) {
                if (!last) reject(offset);
                if (site.switch_selector <= UINT32_MAX) {
                    const auto value = static_cast<Id>(site.switch_selector);
                    const auto target = value < site.switch_targets.size()
                        ? site.switch_targets[value] : site.switch_fallthrough;
                    merge(target_pc(target, offset), state, stale_managed, slot_types, offset);
                } else {
                    for (const auto il : site.switch_targets) {
                        merge(target_pc(il, offset), state, stale_managed, slot_types, offset);
                    }
                    merge(target_pc(site.switch_fallthrough, offset), state, stale_managed, slot_types, offset);
                }
                break;
            }
            if (last) merge(end, state, stale_managed, slot_types, offset);
        }
    }
    for (Id b = 0; b < blocks.size(); ++b) {
        if (!reached[b]) reject(code[blocks[b].first].il_offset);
    }
}

}  // namespace detail

struct CheckedEntry {
    Id method = 0;
    const ir::CheckedMethod* checked = nullptr;
};

namespace detail {

inline void verify_method(const Table& table, Id caller, const ir::CheckedMethod& method,
                          Id* remaining, std::vector<CalleeObligation>* out_callees) {
    const bool is_cast = span_cast(table, caller);
    const bool is_search = span_search(table, caller);
    if (is_search) {
        bool needs_readonly_ref = false;
        for (Id i = 0; i < method.instructions.size(); ++i) {
            const auto first = query_detail::site_at(method, i);
            if (!first || first->op != ir::ManagedOp::Call ||
                !source(table, caller, first->binding)) {
                continue;
            }
            const auto next = i + 1 < method.instructions.size() && query_detail::single_block(method, i, 2)
                ? query_detail::site_at(method, i + 1) : nullptr;
            if (!next || next->binding.service != static_cast<Id>(Service::ReadonlyBytes)) {
                needs_readonly_ref = true;
                break;
            }
        }
        if (needs_readonly_ref) {
            verify_readonly_ref(table, caller, method, remaining, out_callees);
            return;
        }
    }
    const bool is_pair = pair(table, caller) || is_search ||
                         as_bytes(table, caller) || is_cast;
    const bool is_reader = !is_pair && reader(table, caller);
    if (!is_pair && !is_reader) {
        verify_readonly_ref(table, caller, method, remaining, out_callees);
        return;
    }
    const auto def = table.method(caller).definition;
    const Id first_local = method.argument_count;
    const Id first_stack = method.argument_count + method.local_count;
    std::vector<std::uint8_t> ro_local;
    std::vector<std::uint8_t> other_local_write;
    std::vector<std::uint8_t> local_addressed;
    std::vector<std::uint8_t> pair_store_ins;
    std::vector<std::uint8_t> standalone_ro;
    if (is_search) {
        ro_local.assign(method.slot_count, 0);
        other_local_write.assign(method.slot_count, 0);
        local_addressed.assign(method.slot_count, 0);
        pair_store_ins.assign(method.instructions.size(), 0);
    }
    for (Id i = 0; i < method.instructions.size(); ++i) {
        const auto first = query_detail::site_at(method, i);
        if (!first) continue;
        if (first->op != ir::ManagedOp::Call) {
            if (first->op == ir::ManagedOp::CallVirt || first->op == ir::ManagedOp::CallIndirect ||
                first->op == ir::ManagedOp::LoadFunction || first->op == ir::ManagedOp::LoadVirtualFunction ||
                first->op == ir::ManagedOp::NewDelegate) {
                std::uint8_t kind = 0;
                const Id sym = first->op == ir::ManagedOp::NewDelegate
                    ? first->binding.function : first->binding.symbol;
                if (!first->binding.service &&
                    (detail::is_tracked_ref_target(table, sym, kind) ||
                     (first->op == ir::ManagedOp::CallIndirect &&
                      detail::is_tracked_ref_target(table, first->binding.function, kind)))) {
                    throw Failure{Error::Unsupported, "Readonly span reference cannot be invoked indirectly",
                                  unknown_offset, first->il_offset, def.token, 0, def.image};
                }
            }
            continue;
        }
        if (first->binding.service == static_cast<Id>(Service::ReadonlyByteWiden)) {
            throw Failure{Error::Unsupported, "Missing readonly span source", unknown_offset,
                          first->il_offset, def.token, 0, def.image};
        }
        if (first->binding.service == static_cast<Id>(Service::ReadonlyBytes)) {
            if (is_search) {
                standalone_ro.push_back(1);
                continue;
            }
            throw Failure{Error::Unsupported, "Missing readonly span source", unknown_offset,
                          first->il_offset, def.token, 0, def.image};
        }
        if (!source(table, caller, first->binding)) {
            std::uint8_t kind = 0;
            if (!first->binding.service && detail::is_tracked_ref_target(table, first->binding.symbol, kind)) {
                throw Failure{Error::Unsupported, "Missing immediate readonly byte projection", unknown_offset,
                              first->il_offset, def.token, 0, def.image};
            }
            continue;
        }
        if (remaining) {
            // Reserve for this scan and its repetition before execution.
            const auto bytes = table.scope().image(def.image).body(def.token).il.size;
            intrinsic_call::reserve_scans(def, first->il_offset, bytes, *remaining);
            intrinsic_call::reserve_scans(def, first->il_offset, bytes, *remaining);
        }
        const auto next = i + 1 < method.instructions.size() && query_detail::single_block(method, i, 2)
            ? query_detail::site_at(method, i + 1) : nullptr;
        const bool consumed = is_cast
            ? (next && next->binding.service == static_cast<Id>(Service::ReadonlyBytes) &&
               valid_span_cast_site(table, caller, *next, &method))
            : is_pair
                ? (next && next->binding.service == static_cast<Id>(Service::ReadonlyBytes) &&
                   valid_site(table, caller, *next))
                : (next && next->op == ir::ManagedOp::Call &&
                   next->binding.service == static_cast<Id>(Service::ReadUnaligned) &&
                   next->count == 1 && next->source == next->destination &&
                   next->result == next->binding.value && next->result.kind != Kind::ByRef &&
                   intrinsic_call::call_operand(table, caller, next->il_offset, next->binding.symbol) != 0);
        if (!consumed || first->source != first->destination || first->count != 1 ||
            !(first->result == first->binding.value) || first->destination != next->source ||
            first->il_offset + 5 != next->il_offset ||
            !intrinsic_call::call_operand(table, caller, first->il_offset, first->binding.symbol)) {
            throw Failure{Error::Unsupported, "Missing immediate readonly byte projection", unknown_offset,
                          first->il_offset, def.token, 0, def.image};
        }
        if (is_search && i + 2 < method.instructions.size() && query_detail::single_block(method, i, 3)) {
            const auto store = query_detail::site_at(method, i + 2);
            if (store && store->op == ir::ManagedOp::Copy && !store->binding.service &&
                store->count == 1 && store->source == next->destination &&
                store->destination >= first_local && store->destination < first_stack &&
                store->destination < ro_local.size()) {
                ro_local[store->destination] = 1;
                pair_store_ins[i + 2] = 1;
            }
        }
        ++i;
    }
    if (is_search && !standalone_ro.empty()) {
        for (Id i = 0; i < method.instructions.size(); ++i) {
            const auto& ins = method.instructions[i];
            if (ins.op == ir::Op::Managed) {
                const auto site = query_detail::site_at(method, i);
                if (!site) continue;
                if (site->op == ir::ManagedOp::Address && site->source < local_addressed.size()) {
                    local_addressed[site->source] = 1;
                }
                if (site->result.kind != Kind::Void && site->destination >= first_local &&
                    site->destination < first_stack && site->destination < other_local_write.size() &&
                    !pair_store_ins[i]) {
                    other_local_write[site->destination] = 1;
                }
            } else if (ins.op != ir::Op::Nop && ins.op != ir::Op::Br &&
                       ins.op != ir::Op::Brtrue && ins.op != ir::Op::Brfalse &&
                       ins.op != ir::Op::Ret && ins.op != ir::Op::RetVoid &&
                       ins.op != ir::Op::StoreStatic &&
                       !(ins.op >= ir::Op::Beq && ins.op <= ir::Op::BltUn) &&
                       !(ins.op >= ir::Op::Bge64 && ins.op <= ir::Op::Blt64) &&
                       !ir::floating_branch(ins.op)) {
                if (ins.x >= first_local && ins.x < first_stack && ins.x < other_local_write.size()) {
                    other_local_write[ins.x] = 1;
                }
            }
        }
        for (Id i = 0; i < method.instructions.size(); ++i) {
            const auto site = query_detail::site_at(method, i);
            if (!site || site->op != ir::ManagedOp::Call ||
                site->binding.service != static_cast<Id>(Service::ReadonlyBytes)) continue;
            // Skip verified GetReference + ReadonlyBytes pairs already checked above.
            if (i > 0 && query_detail::single_block(method, i - 1, 2)) {
                const auto prev = query_detail::site_at(method, i - 1);
                if (prev && prev->op == ir::ManagedOp::Call && source(table, caller, prev->binding)) {
                    continue;
                }
            }
            if (remaining) {
                const auto bytes = table.scope().image(def.image).body(def.token).il.size;
                intrinsic_call::reserve_scans(def, site->il_offset, bytes, *remaining);
                intrinsic_call::reserve_scans(def, site->il_offset, bytes, *remaining);
            }
            const auto prev = i > 0 && query_detail::single_block(method, i - 1, 2)
                ? query_detail::site_at(method, i - 1) : nullptr;
            const bool valid_recast = valid_site(table, caller, *site) &&
                site->binding.parameters.size() == 1 &&
                table.type(site->binding.parameters[0].type).element == 6u &&
                table.type(site->binding.value.type).element == 3u &&
                prev && prev->op == ir::ManagedOp::Copy && !prev->binding.service &&
                prev->count == 1 && prev->destination == site->source &&
                prev->source >= first_local && prev->source < first_stack &&
                prev->source < ro_local.size() && ro_local[prev->source] &&
                !other_local_write[prev->source] && !local_addressed[prev->source] &&
                detail::ldloc_precedes(table, caller, prev->il_offset, site->il_offset,
                                       prev->source - first_local);
            if (!valid_recast) {
                throw Failure{Error::Unsupported, "Missing readonly span source", unknown_offset,
                              site->il_offset, def.token, 0, def.image};
            }
        }
    }
}

}  // namespace detail

// Enforce both directions: no unconsumed address, no direct projection
// without a producer, and no branch or handler entry into the pair.
inline void verify(const Table& table, Id caller, const ir::CheckedMethod& method,
                   Id* remaining = nullptr) {
    detail::verify_method(table, caller, method, remaining, nullptr);
}

// Whole-plan verification: verifies every caller in the plan AND transitively
// verifies the CheckedMethod IR of every callee (including constrained primitive
// virtual targets) invoked with tracked read-only ByRef arguments.
template <class DispatchLookup>
inline void verify_plan(const Table& table, const std::vector<CheckedEntry>& entries,
                        DispatchLookup&& dispatch_lookup, Id* remaining = nullptr) {
    std::vector<CheckedEntry> sorted = entries;
    std::sort(sorted.begin(), sorted.end(), [](const CheckedEntry& a, const CheckedEntry& b) {
        return a.method < b.method;
    });
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        if (!sorted[i].method || !sorted[i].checked ||
            (i > 0 && sorted[i].method == sorted[i - 1].method)) {
            throw Failure{Error::BadImage, "Invalid or duplicate method in readonly plan"};
        }
    }
    const auto find_checked = [&](Id method_id) -> const ir::CheckedMethod* {
        const auto it = std::lower_bound(
            sorted.begin(), sorted.end(), method_id,
            [](const CheckedEntry& entry, Id id) { return entry.method < id; });
        return (it != sorted.end() && it->method == method_id) ? it->checked : nullptr;
    };

    std::vector<detail::CalleeObligation> worklist;
    for (const auto& entry : entries) {
        detail::verify_method(table, entry.method, *entry.checked, remaining, &worklist);
    }

    std::vector<detail::CalleeObligation> verified;
    while (!worklist.empty()) {
        const auto ob = worklist.back();
        worklist.pop_back();
        bool already = false;
        for (const auto& done : verified) {
            if (done == ob) {
                already = true;
                break;
            }
        }
        if (already) continue;
        if (verified.size() >= 512u) {
            throw Failure{Error::LimitExceeded, "Readonly callee verification limit exceeded"};
        }
        verified.push_back(ob);
        const auto* checked = find_checked(ob.method);
        if (!checked) {
            const auto def = table.method(ob.method).definition;
            throw Failure{Error::Unsupported, "Readonly callee body missing from plan",
                          unknown_offset, unknown_offset, def.token, 0, def.image};
        }
        detail::verify_checked_callee_readonly(table, ob.method, *checked, ob,
                                               dispatch_lookup, worklist, remaining);
    }
}

inline void verify_plan(const Table& table, const std::vector<CheckedEntry>& entries,
                        Id* remaining = nullptr) {
    const auto core = table.scope().core_library();
    const auto fallback_dispatch = [&](Id, Id, Id, Id constraint, Id impl_tok) -> Id {
        if (!core || !impl_tok) return 0u;
        Id found = 0u;
        for (const auto& entry : entries) {
            const auto& m = table.method(entry.method);
            if (m.definition == types::Definition{*core, impl_tok} &&
                m.owner == constraint && m.arguments.empty()) {
                if (found && found != entry.method) return 0u;
                found = entry.method;
            }
        }
        return found;
    };
    verify_plan(table, entries, fallback_dispatch, remaining);
}

}  // namespace novaclr::bcl::net10::readonly_bytes

#endif
