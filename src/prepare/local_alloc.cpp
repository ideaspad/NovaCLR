#include "prepare/local_alloc.h"

#include "il/decode.h"
#include "metadata/cli_signature.h"
#include "types/assignability.h"

#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <set>

namespace novaclr::prepare {
namespace {

using Index = std::uint32_t;
using il::Code;
using ir::Kind;
using ir::ManagedOp;
using ir::ValueType;
using types::Definition;
using types::InstantiationTable;
using types::LayoutTable;
using types::MethodId;
using types::TypeId;

constexpr Index span_ptr_ctor_token = 0x06001e76u;
constexpr Index readonly_span_ptr_ctor_token = 0x06001cd6u;
constexpr unsigned max_unmanaged_depth = 16;

void charge(Index& remaining, std::uint64_t cost) {
    if (cost > remaining) {
        throw Failure{Error::LimitExceeded, "Local allocation proof budget exceeded"};
    }
    remaining -= static_cast<Index>(cost);
}

template<std::size_t N>
bool matches_bytes(Bytes bytes, const std::uint8_t (&expected)[N]) noexcept {
    return bytes.size == N && std::equal(expected, expected + N, bytes.data);
}

bool matches_list(Bytes bytes, std::initializer_list<std::uint8_t> expected) noexcept {
    return bytes.size == expected.size() && std::equal(expected.begin(), expected.end(), bytes.data);
}

bool trusted_core_mvid(const metadata::CliTables& tables) noexcept {
    constexpr std::uint8_t mvid[] = {
        0x16, 0x76, 0xf8, 0x47, 0x44, 0xcc, 0xdb, 0x40,
        0x91, 0xdb, 0xa3, 0x91, 0x40, 0x06, 0x00, 0x03
    };
    return matches_bytes(tables.guid(tables.column(1, 2)), mvid);
}

bool is_admissible_primitive(std::uint8_t element) noexcept {
    return (element >= 0x02 && element <= 0x0d) || element == 0x18 || element == 0x19;
}

Index fixed_primitive_size(std::uint8_t element) noexcept {
    switch (element) {
    case 0x02: case 0x04: case 0x05: return 1;
    case 0x03: case 0x06: case 0x07: return 2;
    case 0x08: case 0x09: case 0x0c: return 4;
    case 0x0a: case 0x0b: case 0x0d: return 8;
    default: return 0;  // 0x18/0x19 (nint/nuint) are target-width dependent; require sizeof.
    }
}

bool is_i32_type(const InstantiationTable& table, TypeId id) noexcept {
    if (!id) return false;
    const auto& t = table.type(id);
    if (t.open_definition) return false;
    return t.element >= 0x03 && t.element <= 0x09;
}

bool def_has_byref_like_attribute(const types::BindingScope& scope, Definition def) {
    const auto core = scope.core_library();
    if (!core || !def.token || (def.token >> 24) != 2) return false;
    const auto attr = scope.find_type(*core, "System.Runtime.CompilerServices", "IsByRefLikeAttribute");
    if (!attr.token) return false;
    const auto& image = scope.image(def.image);
    const auto& tables = image.tables();
    const Index target = ((def.token & 0x00ffffffu) << 5) | 3u;
    for (Index row = 1; row <= tables.rows(12); ++row) {
        const Index ca = 0x0c000000u | row;
        if (tables.column(ca, 0) != target) continue;
        const Index ctor = tables.column(ca, 1);
        const Index tag = ctor & 7u;
        const Index r = ctor >> 3;
        Definition owner{};
        if (tag == 2) {
            owner = {def.image, image.method(0x06000000u | r).owner};
        } else if (tag == 3) {
            const Index parent = tables.column(0x0a000000u | r, 0);
            const Index ptag = parent & 7u;
            const Index prow = parent >> 3;
            if (ptag == 0) owner = scope.type(def.image, 0x02000000u | prow);
            else if (ptag == 1) owner = scope.type(def.image, 0x01000000u | prow);
        }
        if (owner == attr) return true;
    }
    return false;
}

bool def_extends_value_or_enum(const types::BindingScope& scope, Definition def, bool& is_enum) {
    is_enum = false;
    const auto core = scope.core_library();
    if (!core || !def.token || (def.token >> 24) != 2) return false;
    const auto& tables = scope.image(def.image).tables();
    const Index extends_coded = tables.column(def.token, 3);
    if (!extends_coded) return false;
    const Index tag = extends_coded & 3u;
    const Index row = extends_coded >> 2;
    if (!row || tag > 1) return false;
    const Index ext_tok = (tag == 0 ? 0x02000000u : 0x01000000u) | row;
    const auto base = scope.type(def.image, ext_tok);
    const auto vt = scope.find_type(*core, "System", "ValueType");
    const auto en = scope.find_type(*core, "System", "Enum");
    if (base == en) {
        is_enum = true;
        return true;
    }
    return base == vt;
}

bool field_range_for_typedef(const metadata::CliTables& tables, Index typedef_token,
                             Index& first_row, Index& end_row) noexcept {
    const Index row = typedef_token & 0x00ffffffu;
    const Index type_rows = tables.rows(2);
    if (!row || row > type_rows) return false;
    first_row = tables.column(typedef_token, 4);
    end_row = (row < type_rows) ? tables.column(0x02000000u | (row + 1), 4)
                                : tables.rows(4) + 1;
    return first_row >= 1 && first_row <= end_row && end_row <= tables.rows(4) + 1;
}

bool admissible_element_impl(const InstantiationTable& table, TypeId element,
                             Index* fixed_size_out, unsigned depth);

bool unmanaged_field_signature(const InstantiationTable& table, Index image_idx,
                               const metadata::TypeSignature& sig,
                               const std::vector<TypeId>* type_args,
                               Index generic_arity_verified,
                               unsigned depth);

bool unmanaged_nominal_def(const InstantiationTable& table, Definition def,
                           const std::vector<TypeId>* type_args,
                           Index generic_arity_verified,
                           Index* enum_size_out, unsigned depth) {
    if (depth > max_unmanaged_depth || !def.token || (def.token >> 24) != 2) return false;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core) return false;
    bool is_enum = false;
    if (!def_extends_value_or_enum(scope, def, is_enum)) return false;
    if (def == scope.find_type(*core, "System", "ValueType") ||
        def == scope.find_type(*core, "System", "Enum") ||
        def == scope.find_type(*core, "System", "TypedReference") ||
        def == scope.find_type(*core, "System", "RuntimeArgumentHandle") ||
        def == scope.find_type(*core, "System", "ArgIterator") ||
        def_has_byref_like_attribute(scope, def)) {
        return false;
    }
    const auto& image = scope.image(def.image);
    const auto& tables = image.tables();
    Index first = 0, end = 0;
    if (!field_range_for_typedef(tables, def.token, first, end)) return false;
    Index instance_fields = 0;
    Index sole_enum_size = 0;
    for (Index r = first; r < end; ++r) {
        const Index ftok = 0x04000000u | r;
        const Index flags = tables.column(ftok, 0);
        if (flags & 0x10u) continue;  // static field
        ++instance_fields;
        const auto tree = metadata::parse_signature(tables.blob(tables.column(ftok, 2)),
                                                    metadata::SignatureKind::Field);
        if (!unmanaged_field_signature(table, def.image, tree.return_type, type_args,
                                       generic_arity_verified, depth + 1)) {
            return false;
        }
        if (is_enum) {
            sole_enum_size = fixed_primitive_size(tree.return_type.element);
            if (!sole_enum_size || !tree.return_type.modifiers.empty()) return false;
        }
    }
    if (is_enum) {
        if (instance_fields != 1 || !sole_enum_size) return false;
        if (enum_size_out) *enum_size_out = sole_enum_size;
    } else if (enum_size_out) {
        *enum_size_out = 0;
    }
    return true;
}

bool unmanaged_field_signature(const InstantiationTable& table, Index image_idx,
                               const metadata::TypeSignature& sig,
                               const std::vector<TypeId>* type_args,
                               Index generic_arity_verified,
                               unsigned depth) {
    if (depth > max_unmanaged_depth || sig.pinned) return false;
    for (const auto& mod : sig.modifiers) {
        if (mod.required) return false;
    }
    if (is_admissible_primitive(sig.element)) return true;
    if (sig.element == 0x13) {  // VAR (!index)
        if (type_args) {
            if (sig.index >= type_args->size()) return false;
            return admissible_element_impl(table, (*type_args)[sig.index], nullptr, depth + 1);
        }
        return sig.index < generic_arity_verified;
    }
    const auto& scope = table.scope();
    if (sig.element == 0x11) {  // VALUETYPE
        const auto fdef = scope.type(image_idx, sig.token);
        return unmanaged_nominal_def(table, fdef, nullptr, 0, nullptr, depth + 1);
    }
    if (sig.element == 0x15 && sig.generic_kind == 0x11) {  // GENERICINST VALUETYPE
        if (sig.children.empty()) return false;
        for (const auto& child : sig.children) {
            if (!unmanaged_field_signature(table, image_idx, child, type_args,
                                           generic_arity_verified, depth + 1)) {
                return false;
            }
        }
        const auto fdef = scope.type(image_idx, sig.token);
        return unmanaged_nominal_def(table, fdef, nullptr, static_cast<Index>(sig.children.size()),
                                     nullptr, depth + 1);
    }
    return false;
}

bool admissible_element_impl(const InstantiationTable& table, TypeId element,
                             Index* fixed_size_out, unsigned depth) {
    if (fixed_size_out) *fixed_size_out = 0;
    if (!element || depth > max_unmanaged_depth) return false;
    const auto& t = table.type(element);
    if (t.open_definition) return false;
    if (is_admissible_primitive(t.element)) {
        if (fixed_size_out) *fixed_size_out = fixed_primitive_size(t.element);
        return true;
    }
    if (t.element != 0) return false;
    if (!t.definition.token || !table.is_value_type(element) || types::is_byref_like(table, element)) {
        return false;
    }
    return unmanaged_nominal_def(table, t.definition, &t.arguments, 0, fixed_size_out, depth + 1);
}

bool in_eh_handler_or_filter(const metadata::MethodBody& body, Index offset) noexcept {
    if (!body.has_eh) return false;
    for (const auto& cl : body.clauses) {
        if (offset >= cl.handler_offset && cl.handler_length <= body.il.size - cl.handler_offset &&
            offset < cl.handler_offset + cl.handler_length) {
            return true;
        }
        if (cl.flags == 1 && offset >= cl.class_token_or_filter_offset && offset < cl.handler_offset) {
            return true;
        }
    }
    return false;
}

std::set<Index> collect_targets(const metadata::MethodBody& body, const std::vector<il::Decoded>& code) {
    std::set<Index> targets;
    for (const auto& ins : code) {
        if (ins.code == Code::Switch) {
            for (const auto t : ins.targets) targets.insert(t);
        } else if ((ins.code >= Code::Br && ins.code < Code::Switch) || ins.code == Code::Leave) {
            targets.insert(ins.operand);
        }
    }
    if (body.has_eh) {
        for (const auto& cl : body.clauses) {
            targets.insert(cl.try_offset);
            targets.insert(cl.try_offset + cl.try_length);
            targets.insert(cl.handler_offset);
            targets.insert(cl.handler_offset + cl.handler_length);
            if (cl.flags == 1) targets.insert(cl.class_token_or_filter_offset);
        }
    }
    return targets;
}

bool no_prefixes_or_interior_targets(const std::vector<il::Decoded>& code,
                                     const std::set<Index>& targets,
                                     std::size_t first, std::size_t last) noexcept {
    for (std::size_t k = first; k <= last; ++k) {
        if (!code[k].prefixes.empty()) return false;
        if (k > first && targets.count(code[k].il_offset)) return false;
    }
    return true;
}

bool ctor_token_matches(const InstantiationTable& table, MethodId caller, Index operand, MethodId bound) {
    const auto def = table.method(caller).definition;
    const auto& target = table.method(bound);
    const auto& scope = table.scope();
    const auto declaring = table.type(target.owner).definition;
    if ((operand >> 24) == 0x0au) {
        if (declaring.image != target.definition.image) return false;
        return scope.find_declaration(def.image, operand, declaring, false) == target.definition.token;
    }
    if ((operand >> 24) == 0x06u) {
        return target.definition == Definition{def.image, operand};
    }
    return false;
}

bool has_localloc_opcode(Bytes il) noexcept {
    constexpr std::uint8_t needle[] = {0xfe, 0x0f};
    return il.size >= 2 &&
           std::search(il.data, il.data + il.size, needle, needle + 2) != il.data + il.size;
}

}  // namespace

SpanPtrCtorKind classify_span_pointer_ctor(const InstantiationTable& table,
                                           MethodId method,
                                           TypeId* element_out) {
    if (element_out) *element_out = 0;
    if (!method) return SpanPtrCtorKind::None;
    const auto& ctor = table.method(method);
    const auto def = ctor.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || def.image != *core || !scope.is_framework(*core)) return SpanPtrCtorKind::None;
    if (def.token != span_ptr_ctor_token && def.token != readonly_span_ptr_ctor_token) {
        return SpanPtrCtorKind::None;
    }
    if ((ctor.flags & 0x10u) || (ctor.flags & 0x1800u) != 0x1800u ||
        !ctor.arguments.empty() || ctor.parameters.size() != 2 ||
        table.type(ctor.result).element != 1 || table.type(ctor.parameters[1]).element != 8) {
        return SpanPtrCtorKind::None;
    }
    const auto& ptr_param = table.type(ctor.parameters[0]);
    if (ptr_param.element != 0x0f || ptr_param.arguments.size() != 1 ||
        table.type(ptr_param.arguments[0]).element != 1) {
        return SpanPtrCtorKind::None;
    }
    const auto& owner = table.type(ctor.owner);
    if (owner.open_definition || owner.arguments.size() != 1) return SpanPtrCtorKind::None;
    const bool is_mutable = (def.token == span_ptr_ctor_token);
    const auto expected_owner = scope.find_type(*core, "System", is_mutable ? "Span`1" : "ReadOnlySpan`1");
    if (!(owner.definition == expected_owner)) return SpanPtrCtorKind::None;

    const auto& image = scope.image(*core);
    if (!trusted_core_mvid(image.tables())) return SpanPtrCtorKind::None;
    const auto info = image.method(def.token);
    if (info.name != ".ctor" || info.owner != owner.definition.token ||
        info.flags != 0x1886 || info.impl_flags != 0x100 ||
        !matches_list(info.signature, {0x20, 2, 1, 0x0f, 1, 8})) {
        return SpanPtrCtorKind::None;
    }
    const auto init = image.body(def.token);
    if (init.has_eh || init.local_signature) return SpanPtrCtorKind::None;

    constexpr std::uint8_t mutable_il[] = {
        0x28, 0xb4, 0x04, 0x00, 0x2b, 0x2c, 0x0f, 0xd0, 0x04, 0x00, 0x00, 0x1b, 0x28, 0x81, 0x0a, 0x00,
        0x06, 0x28, 0x48, 0x24, 0x00, 0x06, 0x04, 0x16, 0x2f, 0x05, 0x28, 0x4a, 0x24, 0x00, 0x06, 0x02,
        0x03, 0x7d, 0x23, 0x08, 0x00, 0x0a, 0x02, 0x04, 0x7d, 0x50, 0x09, 0x00, 0x0a, 0x2a
    };
    constexpr std::uint8_t readonly_il[] = {
        0x28, 0xb4, 0x04, 0x00, 0x2b, 0x2c, 0x0f, 0xd0, 0x04, 0x00, 0x00, 0x1b, 0x28, 0x81, 0x0a, 0x00,
        0x06, 0x28, 0x48, 0x24, 0x00, 0x06, 0x04, 0x16, 0x2f, 0x05, 0x28, 0x4a, 0x24, 0x00, 0x06, 0x02,
        0x03, 0x7d, 0x1d, 0x08, 0x00, 0x0a, 0x02, 0x04, 0x7d, 0x1e, 0x08, 0x00, 0x0a, 0x2a
    };
    const bool il_ok = is_mutable ? matches_bytes(init.il, mutable_il)
                                  : matches_bytes(init.il, readonly_il);
    if (!il_ok) return SpanPtrCtorKind::None;
    if (element_out) *element_out = owner.arguments[0];
    return is_mutable ? SpanPtrCtorKind::Mutable : SpanPtrCtorKind::ReadOnly;
}

bool is_admissible_local_alloc_element(const InstantiationTable& table,
                                       TypeId element,
                                       Index* fixed_size_out) {
    return admissible_element_impl(table, element, fixed_size_out, 0);
}

bool is_admissible_local_alloc_layout(const InstantiationTable& table,
                                      LayoutTable& layouts,
                                      TypeId element,
                                      Index& size_out) {
    size_out = 0;
    if (!is_admissible_local_alloc_element(table, element)) return false;
    const auto& storage = layouts.storage(element);
    const auto& stack = layouts.stack(element);
    if (!storage.size_bytes() || storage.size_bytes() > INT32_MAX ||
        storage.size_bytes() != stack.layout.size_bytes() ||
        storage.alignment_bytes() > 8 ||
        !storage.reference_offsets().empty() || !stack.borrow_offsets.empty()) {
        return false;
    }
    size_out = storage.size_bytes();
    return true;
}

LocalAllocPlan LocalAllocPlan::prove(InstantiationTable& table,
                                     LayoutTable& layouts,
                                     MethodId caller,
                                     const std::vector<TypeId>& locals,
                                     Index& remaining) {
    const auto& method = table.method(caller);
    const auto def = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) return {};

    const auto body = scope.image(def.image).body(def.token);
    if (!has_localloc_opcode(body.il)) return {};
    charge(remaining, static_cast<std::uint64_t>(body.il.size) + body.clauses.size() + 1);

    const auto code = il::decode(body.il);
    const auto targets = collect_targets(body, code);

    // Precompute argument TypeIds matching CIL ldarg numbering (including implicit `this`).
    const bool has_this = !(method.flags & 0x10u);
    auto var_is_i32 = [&](Code op, Index idx) -> bool {
        if (op == Code::Ldloc) {
            return idx < locals.size() && is_i32_type(table, locals[idx]);
        }
        if (op == Code::Ldarg) {
            if (has_this) {
                if (idx == 0) return false;
                --idx;
            }
            return idx < method.parameters.size() && is_i32_type(table, method.parameters[idx]);
        }
        return false;
    };

    LocalAllocPlan plan;
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (code[i].code != Code::Localloc) continue;
        if (!code[i].prefixes.empty() || in_eh_handler_or_filter(body, code[i].il_offset)) continue;
        if (i + 2 >= code.size() || code[i + 2].code != Code::Newobj ||
            !code[i + 1].prefixes.empty() || !code[i + 2].prefixes.empty()) {
            continue;
        }
        charge(remaining, 8);
        MethodId ctor_id = 0;
        try {
            ctor_id = table.bind_method(caller, code[i + 2].operand);
        } catch (const Failure&) {
            continue;
        }
        TypeId elem = 0;
        const auto kind = classify_span_pointer_ctor(table, ctor_id, &elem);
        if (kind == SpanPtrCtorKind::None) continue;

        Index elem_size = 0;
        try {
            if (!is_admissible_local_alloc_layout(table, layouts, elem, elem_size)) continue;
        } catch (const Failure&) {
            continue;
        }
        Index fixed_size = 0;
        (void)is_admissible_local_alloc_element(table, elem, &fixed_size);

        auto sizeof_matches = [&](const il::Decoded& sz_ins) -> bool {
            if (sz_ins.code == Code::Sizeof) {
                try {
                    return table.bind_type(caller, sz_ins.operand) == elem;
                } catch (const Failure&) {
                    return false;
                }
            }
            if (sz_ins.code == Code::LdcI4) {
                return fixed_size != 0 && fixed_size == elem_size && sz_ins.operand == elem_size;
            }
            return false;
        };

        bool matched = false;
        bool const_count = false;
        Index count = 0;

        // Shape 1: ldc.i4 (N * W); conv.u; localloc; ldc.i4 N; newobj Span<T>(void*, int)
        if (!matched && i >= 2 && fixed_size != 0 && fixed_size == elem_size &&
            code[i - 2].code == Code::LdcI4 && code[i - 1].code == Code::ConvU &&
            code[i + 1].code == Code::LdcI4 &&
            no_prefixes_or_interior_targets(code, targets, i - 2, i + 2)) {
            const Index n = code[i + 1].operand;
            if (n <= static_cast<Index>(INT32_MAX) / elem_size &&
                code[i - 2].operand == n * elem_size) {
                matched = true;
                const_count = true;
                count = n;
            }
        }

        // Shape 2: ldc.i4 N; conv.u; (sizeof T | ldc.i4 W); mul.ovf.un; localloc; ldc.i4 N; newobj
        if (!matched && i >= 4 &&
            code[i - 4].code == Code::LdcI4 && code[i - 3].code == Code::ConvU &&
            code[i - 1].code == Code::MulOvfUn && code[i + 1].code == Code::LdcI4 &&
            code[i - 4].operand == code[i + 1].operand &&
            code[i + 1].operand <= static_cast<Index>(INT32_MAX) / elem_size &&
            no_prefixes_or_interior_targets(code, targets, i - 4, i + 2) &&
            sizeof_matches(code[i - 2])) {
            matched = true;
            const_count = true;
            count = code[i + 1].operand;
        }

        // Shape 3: ldloc/ldarg v; conv.u; localloc; ldloc/ldarg v; newobj (W == 1 only)
        if (!matched && i >= 2 && elem_size == 1 && fixed_size == 1 &&
            (code[i - 2].code == Code::Ldloc || code[i - 2].code == Code::Ldarg) &&
            code[i - 1].code == Code::ConvU &&
            code[i + 1].code == code[i - 2].code && code[i + 1].operand == code[i - 2].operand &&
            no_prefixes_or_interior_targets(code, targets, i - 2, i + 2) &&
            var_is_i32(code[i - 2].code, code[i - 2].operand)) {
            matched = true;
            const_count = false;
            count = 0;
        }

        // Shape 4: ldloc/ldarg v; conv.u; (sizeof T | ldc.i4 W); mul.ovf.un; localloc; ldloc/ldarg v; newobj
        if (!matched && i >= 4 &&
            (code[i - 4].code == Code::Ldloc || code[i - 4].code == Code::Ldarg) &&
            code[i - 3].code == Code::ConvU && code[i - 1].code == Code::MulOvfUn &&
            code[i + 1].code == code[i - 4].code && code[i + 1].operand == code[i - 4].operand &&
            no_prefixes_or_interior_targets(code, targets, i - 4, i + 2) &&
            var_is_i32(code[i - 4].code, code[i - 4].operand) &&
            sizeof_matches(code[i - 2])) {
            matched = true;
            const_count = false;
            count = 0;
        }

        if (!matched) continue;
        LocalAllocSite site;
        site.localloc_offset = code[i].il_offset;
        site.ctor_offset = code[i + 2].il_offset;
        site.constructor = ctor_id;
        site.element = elem;
        site.element_size = elem_size;
        site.span_kind = kind;
        site.constant_count = const_count;
        site.count = count;
        plan.by_localloc_[site.localloc_offset] = site;
        plan.ctor_to_localloc_[site.ctor_offset] = site.localloc_offset;
    }
    return plan;
}

ValueType LocalAllocPlan::allocation_type(Index localloc_offset) const noexcept {
    const auto it = by_localloc_.find(localloc_offset);
    if (it == by_localloc_.end()) return {};
    return {Kind::ByRef, it->second.element};
}

bool LocalAllocPlan::matches_constructor(MethodId target, Index ctor_offset) const noexcept {
    const auto it = ctor_to_localloc_.find(ctor_offset);
    if (it == ctor_to_localloc_.end()) return false;
    const auto site = by_localloc_.find(it->second);
    return site != by_localloc_.end() && site->second.constructor == target;
}

const LocalAllocSite* LocalAllocPlan::at_localloc(Index localloc_offset) const noexcept {
    const auto it = by_localloc_.find(localloc_offset);
    return it == by_localloc_.end() ? nullptr : &it->second;
}

Index LocalAllocPlan::element_size(Index localloc_offset) const noexcept {
    const auto it = by_localloc_.find(localloc_offset);
    return it == by_localloc_.end() ? 0 : it->second.element_size;
}

bool valid_local_alloc_site(const InstantiationTable& table,
                            MethodId caller,
                            const ir::CheckedMethod& checked,
                            const ir::ManagedSite& allocation) {
    try {
    if (allocation.op != ManagedOp::LocalAlloc || allocation.count != 1 ||
        allocation.source != allocation.destination ||
        allocation.result.kind != Kind::ByRef || !allocation.result.type ||
        allocation.result.readonly_byref || !(allocation.binding == ir::ManagedBinding{})) {
        return false;
    }
    const TypeId elem = allocation.result.type;
    Index fixed_size = 0;
    if (!is_admissible_local_alloc_element(table, elem, &fixed_size)) return false;

    const auto& method = table.method(caller);
    const auto def = method.definition;
    const auto& scope = table.scope();
    const auto body = scope.image(def.image).body(def.token);
    if (in_eh_handler_or_filter(body, allocation.il_offset)) return false;
    if (!has_localloc_opcode(body.il)) return false;

    const auto code = il::decode(body.il);
    const auto targets = collect_targets(body, code);

    std::map<Index, const ir::ManagedSite*> sites;
    for (const auto& s : checked.sites) {
        if (!sites.emplace(s.il_offset, &s).second) return false;
    }
    const auto alloc_it = sites.find(allocation.il_offset);
    if (alloc_it == sites.end() || alloc_it->second != &allocation) return false;

    std::size_t idx = SIZE_MAX;
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (code[i].il_offset == allocation.il_offset) {
            idx = i;
            break;
        }
    }
    if (idx == SIZE_MAX || code[idx].code != Code::Localloc || !code[idx].prefixes.empty()) {
        return false;
    }
    if (idx + 2 >= code.size() || code[idx + 2].code != Code::Newobj ||
        !code[idx + 1].prefixes.empty() || !code[idx + 2].prefixes.empty()) {
        return false;
    }

    // Verify matching NewObject site in checked.sites.
    const auto ctor_it = sites.find(code[idx + 2].il_offset);
    if (ctor_it == sites.end()) return false;
    const auto& ctor_site = *ctor_it->second;
    const auto& cb = ctor_site.binding;
    if (ctor_site.op != ManagedOp::NewObject ||
        ctor_site.count != 2 || ctor_site.source != allocation.destination ||
        ctor_site.destination != ctor_site.source || !cb.symbol) {
        return false;
    }
    TypeId ctor_elem = 0;
    if (classify_span_pointer_ctor(table, cb.symbol, &ctor_elem) == SpanPtrCtorKind::None ||
        ctor_elem != elem) {
        return false;
    }
    const auto& ctor_method = table.method(cb.symbol);
    const ValueType span_owner{Kind::Value, ctor_method.owner};
    ir::ManagedBinding expected_cb{};
    expected_cb.symbol = cb.symbol;
    expected_cb.owner = span_owner;
    expected_cb.value = span_owner;
    expected_cb.constructor = true;
    expected_cb.parameters = {allocation.result, {Kind::I32, ctor_method.parameters[1]}};
    if (!(ctor_site.result == span_owner) || !(cb == expected_cb)) {
        return false;
    }
    if (!ctor_token_matches(table, caller, code[idx + 2].operand, cb.symbol)) return false;

    bool found_addr_root = false;
    for (const auto& r : ctor_site.roots) {
        if (r.slot == ctor_site.source && r.value == allocation.result) {
            found_addr_root = true;
            break;
        }
    }
    if (!found_addr_root) return false;

    const bool has_this = !(method.flags & 0x10u);
    auto var_is_i32 = [&](Code op, Index v) -> bool {
        if (op == Code::Ldloc) {
            return v < checked.locals.size() && checked.locals[v].kind == Kind::I32;
        }
        if (op == Code::Ldarg) {
            if (v >= checked.argument_count) return false;
            if (has_this) {
                if (v == 0) return false;
                --v;
            }
            return v < method.parameters.size() && is_i32_type(table, method.parameters[v]);
        }
        return false;
    };

    auto sizeof_site_matches = [&](const il::Decoded& sz_ins) -> bool {
        if (sz_ins.code == Code::Sizeof) {
            const auto sit = sites.find(sz_ins.il_offset);
            if (sit == sites.end()) return false;
            const auto& ss = *sit->second;
            if (ss.binding.value.kind == Kind::Void || ss.binding.value.type != elem ||
                ss.binding.value.readonly_byref) {
                return false;
            }
            ir::ManagedBinding expected_sz{};
            expected_sz.symbol = elem;
            expected_sz.value = ss.binding.value;
            return ss.op == ManagedOp::SizeOf && ss.binding == expected_sz &&
                   ss.source == 0 && ss.destination == allocation.source + 1 &&
                   ss.count == 0 && ss.result == ValueType{Kind::I32, 0};
        }
        if (sz_ins.code == Code::LdcI4) {
            return fixed_size != 0 && sz_ins.operand == fixed_size;
        }
        return false;
    };

    auto mul_site_matches = [&](const il::Decoded& mul_ins) -> bool {
        if (mul_ins.code != Code::MulOvfUn) return false;
        const auto mit = sites.find(mul_ins.il_offset);
        if (mit == sites.end()) return false;
        const auto& ms = *mit->second;
        ir::ManagedBinding expected_mul{};
        expected_mul.numeric = ir::Numeric::MulOvfUnNativeI32;
        expected_mul.value = {Kind::NativeInt, 0};
        return ms.op == ManagedOp::Numeric && ms.binding == expected_mul &&
               ms.source == allocation.source && ms.destination == allocation.source &&
               ms.count == 2 && ms.result == ValueType{Kind::NativeInt, 0};
    };

    // Shape 1: const (N * W)
    if (idx >= 2 && fixed_size != 0 &&
        code[idx - 2].code == Code::LdcI4 && code[idx - 1].code == Code::ConvU &&
        code[idx + 1].code == Code::LdcI4 &&
        no_prefixes_or_interior_targets(code, targets, idx - 2, idx + 2)) {
        const Index n = code[idx + 1].operand;
        if (n <= static_cast<Index>(INT32_MAX) / fixed_size &&
            code[idx - 2].operand == n * fixed_size) {
            return true;
        }
    }

    // Shape 2: const N * (sizeof T | ldc.i4 W) mul.ovf.un
    if (idx >= 4 &&
        code[idx - 4].code == Code::LdcI4 && code[idx - 3].code == Code::ConvU &&
        code[idx + 1].code == Code::LdcI4 &&
        code[idx - 4].operand == code[idx + 1].operand &&
        code[idx + 1].operand <= static_cast<Index>(INT32_MAX) &&
        (fixed_size == 0 || code[idx + 1].operand <= static_cast<Index>(INT32_MAX) / fixed_size) &&
        no_prefixes_or_interior_targets(code, targets, idx - 4, idx + 2) &&
        sizeof_site_matches(code[idx - 2]) && mul_site_matches(code[idx - 1])) {
        return true;
    }

    // Shape 3: dynamic ldloc/ldarg v, W == 1
    if (idx >= 2 && fixed_size == 1 &&
        (code[idx - 2].code == Code::Ldloc || code[idx - 2].code == Code::Ldarg) &&
        code[idx - 1].code == Code::ConvU &&
        code[idx + 1].code == code[idx - 2].code && code[idx + 1].operand == code[idx - 2].operand &&
        no_prefixes_or_interior_targets(code, targets, idx - 2, idx + 2) &&
        var_is_i32(code[idx - 2].code, code[idx - 2].operand)) {
        return true;
    }

    // Shape 4: dynamic ldloc/ldarg v * (sizeof T | ldc.i4 W) mul.ovf.un
    if (idx >= 4 &&
        (code[idx - 4].code == Code::Ldloc || code[idx - 4].code == Code::Ldarg) &&
        code[idx - 3].code == Code::ConvU &&
        code[idx + 1].code == code[idx - 4].code && code[idx + 1].operand == code[idx - 4].operand &&
        no_prefixes_or_interior_targets(code, targets, idx - 4, idx + 2) &&
        var_is_i32(code[idx - 4].code, code[idx - 4].operand) &&
        sizeof_site_matches(code[idx - 2]) && mul_site_matches(code[idx - 1])) {
        return true;
    }

    return false;
    } catch (const Failure&) {
        return false;
    }
}

}  // namespace novaclr::prepare
