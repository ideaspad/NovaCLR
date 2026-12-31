#ifndef NOVACLR_BCL_NET10_READONLY_BYTES_H
#define NOVACLR_BCL_NET10_READONLY_BYTES_H

#include "intrinsic_call.h"
#include "service_catalog.h"
#include "span_return.h"
#include "type_query_internal.h"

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
    const bool is_pair = pair(table, caller) || span_search(table, caller) || as_bytes(table, caller);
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
        reader(table, caller) || as_bytes(table, caller) ||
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

inline bool readonly_scalar_helper(const Table& table, Id caller, const ir::ManagedSite& site,
                                   SlotMask state, SlotMask raw, Id* remaining) {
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
    if (callee.definition.image != *core || !(callee.flags & 0x10u) || callee.vararg ||
        callee.parameters.size() != site.count) {
        return false;
    }
    std::uint64_t tracked_params = 0;
    for (Id i = 0; i < site.count; ++i) {
        const bool tracked = state.test(site.source + i);
        const auto& param = b.parameters[i];
        if (tracked) {
            if (raw.test(site.source + i) || param.kind != Kind::ByRef || !param.type ||
                !intrinsic_call::readonly_primitive_width(table, param.type)) {
                return false;
            }
            bool rooted = false;
            for (const auto& root : site.roots) {
                if (root.slot == site.source + i) {
                    if (rooted || root.value.kind != Kind::ByRef || root.value.type != param.type) {
                        return false;
                    }
                    rooted = true;
                }
            }
            if (!rooted) return false;
            tracked_params |= (std::uint64_t{1} << i);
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
    if (!intrinsic_call::call_operand(table, caller, site.il_offset, b.symbol)) return false;
    const auto& image = scope.image(*core);
    const auto info = image.method(callee.definition.token);
    if (!info.rva || (info.impl_flags & 3u)) return false;
    const auto body = image.body(callee.definition.token);
    if (body.has_eh || !body.il.size) return false;
    if (remaining) {
        intrinsic_call::reserve_scans(callee.definition, 0, body.il.size, *remaining);
    }
    for (const auto& ins : il::decode(body.il)) {
        using C = il::Code;
        for (const auto& prefix : ins.prefixes) {
            if (prefix.code == C::Tail) return false;
        }
        if ((ins.code >= C::StindRef && ins.code <= C::StindR8) || ins.code == C::StindI ||
            ins.code == C::Stobj || ins.code == C::Cpobj || ins.code == C::Initobj ||
            ins.code == C::Stfld || ins.code == C::Stsfld ||
            (ins.code >= C::StelemI && ins.code <= C::Stelem) ||
            ins.code == C::Cpblk || ins.code == C::Initblk ||
            ins.code == C::Jmp || ins.code == C::Callvirt || ins.code == C::Calli ||
            ins.code == C::Newobj || ins.code == C::Ldftn || ins.code == C::Ldvirtftn ||
            ins.code == C::Localloc) {
            return false;
        }
        if ((ins.code == C::Ldarga || ins.code == C::Starg) &&
            ins.operand < 64u && (tracked_params & (std::uint64_t{1} << ins.operand))) {
            return false;
        }
    }
    return true;
}

inline bool closed_fixed_primitive(const Table& table, Id type_id) {
    if (!type_id) return false;
    const auto& t = table.type(type_id);
    if (t.open_definition || !t.arguments.empty()) return false;
    return (t.element >= 0x02u && t.element <= 0x0du) || t.element == 0x18u || t.element == 0x19u;
}

inline il::Code expected_primitive_ldind(std::uint8_t element) noexcept {
    switch (element) {
    case 0x02u: case 0x05u: return il::Code::LdindU1;
    case 0x04u: return il::Code::LdindI1;
    case 0x06u: return il::Code::LdindI2;
    case 0x03u: case 0x07u: return il::Code::LdindU2;
    case 0x08u: return il::Code::LdindI4;
    case 0x09u: return il::Code::LdindU4;
    case 0x0au: case 0x0bu: return il::Code::LdindI8;
    case 0x0cu: return il::Code::LdindR4;
    case 0x0du: return il::Code::LdindR8;
    case 0x18u: case 0x19u: return il::Code::LdindI;
    default: return il::Code::Nop;
    }
}

inline bool readonly_direct_load_helper(const Table& table, Id caller, const ir::ManagedSite& site,
                                        SlotMask state, SlotMask identity, Id* remaining) {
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
        callee.vararg || callee.parameters.size() != site.count) {
        return false;
    }
    std::uint64_t tracked_params = 0;
    Id tracked_types[64]{};
    for (Id i = 0; i < site.count; ++i) {
        const bool tracked = state.test(site.source + i);
        const auto& param = b.parameters[i];
        if (tracked) {
            if (identity.test(site.source + i) || param.kind != Kind::ByRef || !param.type ||
                !closed_fixed_primitive(table, param.type)) {
                return false;
            }
            bool rooted = false;
            for (const auto& root : site.roots) {
                if (root.slot == site.source + i) {
                    if (rooted || root.value.kind != Kind::ByRef || root.value.type != param.type) {
                        return false;
                    }
                    rooted = true;
                }
            }
            if (!rooted) return false;
            tracked_params |= (std::uint64_t{1} << i);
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
    if (!intrinsic_call::call_operand(table, caller, site.il_offset, b.symbol)) return false;
    const auto& image = scope.image(*core);
    const auto& tables = image.tables();
    const auto info = image.method(callee.definition.token);
    if (!info.rva || (info.impl_flags & 3u)) return false;
    const auto body = image.body(callee.definition.token);
    if (body.has_eh || !body.il.size) return false;
    if (remaining) {
        intrinsic_call::reserve_scans(callee.definition, 0, body.il.size, *remaining);
    }
    const auto code = il::decode(body.il);
    std::vector<std::uint8_t> is_target(code.size(), 0);
    auto mark_target = [&](Id il_off) {
        for (std::size_t idx = 0; idx < code.size(); ++idx) {
            if (code[idx].il_offset == il_off) {
                is_target[idx] = 1;
                return;
            }
        }
    };
    using C = il::Code;
    for (const auto& ins : code) {
        for (const auto& prefix : ins.prefixes) {
            if (prefix.code == C::Tail) return false;
        }
        if (ins.code == C::Jmp || ins.code == C::Calli || ins.code == C::Ldftn ||
            ins.code == C::Ldvirtftn || ins.code == C::Localloc) {
            return false;
        }
        if ((ins.code == C::Ldarga || ins.code == C::Starg) &&
            ins.operand < 64u && (tracked_params & (std::uint64_t{1} << ins.operand))) {
            return false;
        }
        if (ins.code == C::Switch) {
            for (const auto tgt : ins.targets) mark_target(tgt);
        } else if ((ins.code >= C::Br && ins.code < C::Switch) || ins.code == C::Leave) {
            mark_target(ins.operand);
        }
    }
    auto matches_load = [&](const il::Decoded& ld, Id expected_type, std::uint8_t expected_elem) -> bool {
        if (!ld.prefixes.empty()) return false;
        const auto ldind = expected_primitive_ldind(expected_elem);
        if (ldind != C::Nop && ld.code == ldind) return true;
        if (ld.code != C::Ldobj) return false;
        const auto tag = ld.operand >> 24;
        if (tag == 1u || tag == 2u) {
            return scope.type(*core, ld.operand) == table.type(expected_type).definition;
        }
        if (tag == 0x1bu) {
            const auto rid = ld.operand & 0x00ffffffu;
            if (!rid || rid > tables.rows(0x1b)) return false;
            const auto sig = metadata::parse_signature(
                tables.blob(tables.column(ld.operand, 0)), metadata::SignatureKind::TypeSpec);
            return intrinsic_call::argument(table, callee, sig.return_type, expected_type);
        }
        return false;
    };
    auto matches_unsafe_add = [&](const il::Decoded& call_ins, Id expected_type) -> bool {
        if (!call_ins.prefixes.empty() || call_ins.code != C::Call || (call_ins.operand >> 24) != 0x2bu) {
            return false;
        }
        const auto rid = call_ins.operand & 0x00ffffffu;
        if (!rid || rid > tables.rows(0x2b)) return false;
        const auto base = tables.column(call_ins.operand, 0);
        const auto member = ((base & 1u) ? 0x0a000000u : 0x06000000u) | (base >> 1);
        if ((base & 1u) && (tables.column(member, 0) & 7u) > 1u) return false;
        const auto add_def = scope.method(*core, member);
        const auto svc = classify_service(scope, add_def);
        if (svc != Service::AddInt32 && svc != Service::AddNativeInt && svc != Service::AddNativeUInt) {
            return false;
        }
        const auto spec = metadata::parse_signature(
            tables.blob(tables.column(call_ins.operand, 1)), metadata::SignatureKind::MethodSpec);
        return spec.type_arguments.size() == 1u &&
               intrinsic_call::argument(table, callee, spec.type_arguments[0], expected_type);
    };
    for (std::size_t k = 0; k < code.size(); ++k) {
        if (code[k].code != C::Ldarg || code[k].operand >= 64u ||
            !(tracked_params & (std::uint64_t{1} << code[k].operand))) {
            continue;
        }
        if (!code[k].prefixes.empty()) return false;
        const Id expected_type = tracked_types[code[k].operand];
        const std::uint8_t expected_elem = table.type(expected_type).element;
        if (k + 1 < code.size() && !is_target[k + 1] &&
            matches_load(code[k + 1], expected_type, expected_elem)) {
            continue;
        }
        int delta = 0;
        std::size_t ops = 0;
        std::size_t j = k + 1;
        while (j < code.size() && !is_target[j] && ops < 6u) {
            if (!code[j].prefixes.empty()) return false;
            if (code[j].code == C::Call) break;
            if (code[j].code == C::Ldloc || code[j].code == C::LdcI4 ||
                (code[j].code == C::Ldarg &&
                 !(code[j].operand < 64u && (tracked_params & (std::uint64_t{1} << code[j].operand))))) {
                ++delta;
            } else if (code[j].code == C::ConvI || code[j].code == C::ConvU ||
                       code[j].code == C::ConvI4 || code[j].code == C::ConvI8 ||
                       code[j].code == C::ConvU4 || code[j].code == C::ConvU8) {
                if (delta < 1) return false;
            } else if (code[j].code == C::Add || code[j].code == C::Sub) {
                if (delta < 2) return false;
                --delta;
            } else {
                return false;
            }
            if (delta < 1) return false;
            ++j;
            ++ops;
        }
        if (ops == 0 || delta != 1 || j + 1 >= code.size() || is_target[j] || is_target[j + 1] ||
            !matches_unsafe_add(code[j], expected_type) ||
            !matches_load(code[j + 1], expected_type, expected_elem)) {
            return false;
        }
    }
    return true;
}

inline void verify_readonly_ref(const Table& table, Id caller, const ir::CheckedMethod& method,
                                Id* remaining) {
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
    const Id first_stack = method.argument_count + method.local_count;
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
    std::vector<std::uint8_t> reached(blocks.size(), 0);
    std::vector<std::uint8_t> queued(blocks.size(), 0);
    std::vector<Id> work{0};
    reached[0] = 1;
    queued[0] = 1;

    auto merge = [&](Id pc, SlotMask state, SlotMask raw, SlotMask id_state, Id at) {
        if (pc >= code.size() || starts[pc] == UINT32_MAX) reject(at);
        const Id next = starts[pc];
        const bool first_visit = !reached[next];
        reached[next] = 1;
        const bool s_changed = inputs[next].merge(state);
        const bool r_changed = raw_inputs[next].merge(raw);
        const bool i_changed = identity_inputs[next].merge(id_state);
        if ((s_changed || r_changed || i_changed || first_visit) && !queued[next]) {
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
        const Id end = block.first + block.count;
        for (Id pc = block.first; pc < end; ++pc) {
            const auto& ins = code[pc];
            const auto op = ins.op;
            const Id offset = ins.il_offset;
            const bool last = pc + 1 == end;
            if (op == ir::Op::Br) {
                if (!last) reject(offset);
                merge(ins.z, state, raw, identity, offset);
                break;
            }
            if (op == ir::Op::Brtrue || op == ir::Op::Brfalse) {
                if (!last || state.test(ins.x)) reject(offset);
                merge(ins.z, state, raw, identity, offset);
                merge(end, state, raw, identity, offset);
                break;
            }
            if ((op >= ir::Op::Beq && op <= ir::Op::BltUn) ||
                (op >= ir::Op::Bge64 && op <= ir::Op::Blt64) ||
                ir::floating_branch(op)) {
                if (!last || state.test(ins.x) || state.test(ins.y)) reject(offset);
                merge(ins.z, state, raw, identity, offset);
                merge(end, state, raw, identity, offset);
                break;
            }
            if (op == ir::Op::Ret || op == ir::Op::RetVoid) {
                if (!last || (op == ir::Op::Ret && state.test(ins.x))) reject(offset);
                break;
            }
            if (op != ir::Op::Managed) {
                if (op == ir::Op::Call) {
                    for (Id i = 0; i < ins.z; ++i) {
                        if (state.test(ins.x + i)) reject(offset);
                    }
                    if (ins.x < slots) {
                        state.clear(ins.x);
                        raw.clear(ins.x);
                        identity.clear(ins.x);
                    }
                } else if (op == ir::Op::StoreStatic) {
                    if (state.test(ins.y)) reject(offset);
                } else if (op == ir::Op::ConstI32 || op == ir::Op::ConstI64 ||
                           op == ir::Op::ConstF32 || op == ir::Op::ConstF64 ||
                           op == ir::Op::LoadStatic) {
                    if (ins.x < slots) {
                        state.clear(ins.x);
                        raw.clear(ins.x);
                        identity.clear(ins.x);
                    }
                } else if (op == ir::Op::Move || op == ir::Op::Move64 ||
                           op == ir::Op::Neg || op == ir::Op::Not ||
                           op == ir::Op::Neg64 || op == ir::Op::Not64 ||
                           op == ir::Op::NegF32 || op == ir::Op::NegF64 ||
                           (op >= ir::Op::ConvU1 && op <= ir::Op::ConvI4) ||
                           (op >= ir::Op::I32ToF32 && op <= ir::Op::F64ToU64)) {
                    if (state.test(ins.y)) reject(offset);
                    if (ins.x < slots) {
                        state.clear(ins.x);
                        raw.clear(ins.x);
                        identity.clear(ins.x);
                    }
                } else if (op != ir::Op::Nop) {
                    if (state.test(ins.y) || state.test(ins.z)) reject(offset);
                    if (ins.x < slots) {
                        state.clear(ins.x);
                        raw.clear(ins.x);
                        identity.clear(ins.x);
                    }
                }
                if (last) merge(end, state, raw, identity, offset);
                continue;
            }
            if (ins.y >= method.sites.size()) reject(offset);
            const auto& site = method.sites[ins.y];
            if (site.il_offset != offset || site.source != ins.x || site.count != ins.z ||
                site.source > slots || site.count > slots - site.source) {
                reject(offset);
            }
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
            if (producer[ins.y]) {
                if (consumed || site.result.kind != Kind::ByRef || site.destination >= slots ||
                    addressed.test(site.destination)) {
                    reject(offset);
                }
                produces = true;
                produces_raw = true;
                produces_identity = producer[ins.y] == 1 &&
                    !(site.result.kind == Kind::ByRef && site.result.type &&
                      closed_fixed_primitive(table, site.result.type));
            } else if (consumed) {
                if (site.op == ir::ManagedOp::Copy) {
                    if (site.count != 1 || site.result.kind != Kind::ByRef ||
                        site.destination >= slots || addressed.test(site.destination)) {
                        reject(offset);
                    }
                    produces = true;
                    produces_raw = raw.test(site.source);
                    produces_identity = identity.test(site.source);
                } else if (site.op == ir::ManagedOp::AddressCast) {
                    if (id_only || site.count != 1 || site.result.kind != Kind::ByRef ||
                        !site.result.type || !site.result.readonly_byref ||
                        site.destination >= slots || addressed.test(site.destination)) {
                        reject(offset);
                    }
                    produces = true;
                    produces_raw = false;
                } else if (site.op == ir::ManagedOp::AddressAdd || site.op == ir::ManagedOp::AddressSub) {
                    if (id_only || site.count != 2 || !state.test(site.source) || state.test(site.source + 1) ||
                        site.result.kind != Kind::ByRef || !site.result.type ||
                        !site.result.readonly_byref || site.destination >= slots ||
                        addressed.test(site.destination)) {
                        reject(offset);
                    }
                    produces = true;
                    produces_raw = !site.result.readonly_byref && raw.test(site.source);
                } else if (site.op == ir::ManagedOp::LoadIndirect || site.op == ir::ManagedOp::AddressLoad) {
                    if (id_only || site.count != 1 || site.result.kind == Kind::ByRef ||
                        site.result.kind == Kind::Void) {
                        reject(offset);
                    }
                } else if (site.op == ir::ManagedOp::Call && site.binding.service) {
                    const auto svc = static_cast<Service>(site.binding.service);
                    const bool is_ro_cast = svc == Service::ReadonlyBytes || svc == Service::ReadonlyByteWiden;
                    if (svc == Service::AddInt32 || svc == Service::AddNativeInt ||
                        svc == Service::AddNativeUInt || svc == Service::AddBytesNativeInt ||
                        svc == Service::AddBytesNativeUInt || is_ro_cast) {
                        const Id expected_count = is_ro_cast ? 1u : 2u;
                        if (id_only || site.count != expected_count || !state.test(site.source) ||
                            (expected_count == 2u && state.test(site.source + 1)) ||
                            (svc == Service::ReadonlyByteWiden && !raw.test(site.source)) ||
                            site.result.kind != Kind::ByRef || site.destination >= slots ||
                            addressed.test(site.destination)) {
                            reject(offset);
                        }
                        produces = true;
                        produces_raw = !is_ro_cast && raw.test(site.source);
                    } else if (svc == Service::ReadUnaligned) {
                        if (id_only || site.count != 1 || site.result.kind == Kind::ByRef ||
                            site.result.kind == Kind::Void) {
                            reject(offset);
                        }
                    } else if (svc == Service::CopyBlockUnaligned) {
                        if (id_only || site.count != 3 || site.result.kind != Kind::Void ||
                            state.test(site.source) || !state.test(site.source + 1) ||
                            state.test(site.source + 2)) {
                            reject(offset);
                        }
                    } else if (svc == Service::SameAddress || svc == Service::ByteDistance ||
                               svc == Service::IsNullLocation) {
                        if (site.result.kind == Kind::ByRef || site.result.kind == Kind::Void) {
                            reject(offset);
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
                    if (site.count != 2 || !state.test(site.source) || state.test(site.source + 1) ||
                        site.result.kind != Kind::Ref || !site.result.type ||
                        table.type(site.result.type).element != 0x1cu ||
                        !direct_call_matches(table, caller, offset, {*core, 0x06008124u})) {
                        reject(offset);
                    }
                } else if (!id_only && readonly_scalar_helper(table, caller, site, state, raw, remaining)) {
                    // Narrowed physically read-only ref passed to an authenticated
                    // store-free CoreLib static scalar helper (e.g. SpanHelpers).
                } else if (!id_only && readonly_direct_load_helper(table, caller, site, state, identity, remaining)) {
                    // CoreLib static scalar helper whose every Ldarg of tracked primitive ByRef
                    // is immediately consumed by optional Unsafe::Add + Ldobj/Ldind.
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
                       static_cast<Service>(site.binding.service) == Service::ReadonlyByteWiden) {
                reject(offset);
            }
            const bool dup = site.op == ir::ManagedOp::Copy &&
                             site.destination == site.source + site.count &&
                             site.source >= first_stack;
            if (site.source >= first_stack && !dup) {
                for (Id i = 0; i < site.count; ++i) {
                    state.clear(site.source + i);
                    raw.clear(site.source + i);
                    identity.clear(site.source + i);
                }
            }
            if (site.result.kind != Kind::Void) {
                if (site.destination >= slots) reject(offset);
                if (produces) {
                    state.set(site.destination);
                    if (produces_raw) raw.set(site.destination);
                    else raw.clear(site.destination);
                    if (produces_identity) identity.set(site.destination);
                    else identity.clear(site.destination);
                } else {
                    state.clear(site.destination);
                    raw.clear(site.destination);
                    identity.clear(site.destination);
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
                merge(target_pc(site.binding.symbol, offset), state, raw, identity, offset);
                break;
            }
            if (site.op == ir::ManagedOp::Switch) {
                if (!last) reject(offset);
                if (site.switch_selector <= UINT32_MAX) {
                    const auto value = static_cast<Id>(site.switch_selector);
                    const auto target = value < site.switch_targets.size()
                        ? site.switch_targets[value] : site.switch_fallthrough;
                    merge(target_pc(target, offset), state, raw, identity, offset);
                } else {
                    for (const auto il : site.switch_targets) {
                        merge(target_pc(il, offset), state, raw, identity, offset);
                    }
                    merge(target_pc(site.switch_fallthrough, offset), state, raw, identity, offset);
                }
                break;
            }
            if (last) merge(end, state, raw, identity, offset);
        }
    }
    for (Id b = 0; b < blocks.size(); ++b) {
        if (!reached[b]) reject(code[blocks[b].first].il_offset);
    }
}

}  // namespace detail

// Enforce both directions: no unconsumed address, no direct projection
// without a producer, and no branch or handler entry into the pair.
inline void verify(const Table& table, Id caller, const ir::CheckedMethod& method, Id* remaining = nullptr) {
    const bool is_pair = pair(table, caller) || span_search(table, caller) || as_bytes(table, caller);
    const bool is_reader = !is_pair && reader(table, caller);
    if (!is_pair && !is_reader) {
        detail::verify_readonly_ref(table, caller, method, remaining);
        return;
    }
    const bool is_search = span_search(table, caller);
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
        const bool consumed = is_pair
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

}  // namespace novaclr::bcl::net10::readonly_bytes

#endif
