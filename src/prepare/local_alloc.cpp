#include "prepare/local_alloc.h"

#include "il/decode.h"
#include "metadata/cli_signature.h"
#include "types/assignability.h"

#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <functional>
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
constexpr Index unsafe_write_unaligned_ptr_token = 0x0600837au;
constexpr Index unsafe_write_unaligned_ref_token = 0x0600837bu;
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

bool sig_type_matches(const InstantiationTable& table, MethodId caller,
                      const metadata::TypeSignature& arg, TypeId expected_element) {
    if (arg.pinned || !arg.modifiers.empty() || !arg.children.empty()) return false;
    const auto& caller_method = table.method(caller);
    const auto& scope = table.scope();
    const auto& expected = table.type(expected_element);
    if ((arg.element >= 0x02 && arg.element <= 0x0d) || arg.element == 0x18 || arg.element == 0x19) {
        return expected.element == arg.element;
    }
    if (arg.element == 0x13) {
        const auto& owner_args = table.type(caller_method.owner).arguments;
        return arg.index < owner_args.size() && owner_args[arg.index] == expected_element;
    }
    if (arg.element == 0x1e) {
        return arg.index < caller_method.arguments.size() &&
               caller_method.arguments[arg.index] == expected_element;
    }
    if (arg.element == 0x11) {
        return expected.definition.token != 0 && expected.arguments.empty() &&
               scope.type(caller_method.definition.image, arg.token) == expected.definition;
    }
    return false;
}

bool write_unaligned_token_matches(const InstantiationTable& table, MethodId caller,
                                   Index operand, TypeId elem) {
    if ((operand >> 24) != 0x2bu) return false;
    const auto def = table.method(caller).definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) return false;
    const auto& core_img = scope.image(*core);
    if (!trusted_core_mvid(core_img.tables())) return false;
    const auto unsafe_owner = scope.find_type(*core, "System.Runtime.CompilerServices", "Unsafe");
    const auto& tables = scope.image(def.image).tables();
    const Index rid = operand & 0x00ffffffu;
    if (!rid || rid > tables.rows(0x2b)) return false;
    const Index mdr = tables.column(operand, 0);
    const Index target_tok = ((mdr & 1u) ? 0x0a000000u : 0x06000000u) | (mdr >> 1);
    Index resolved_tok = 0;
    if ((target_tok >> 24) == 0x06u) {
        if (def.image != *core) return false;
        resolved_tok = target_tok;
    } else {
        resolved_tok = scope.find_declaration(def.image, target_tok, unsafe_owner, false);
    }
    if (resolved_tok != unsafe_write_unaligned_ptr_token &&
        resolved_tok != unsafe_write_unaligned_ref_token) {
        return false;
    }
    const auto info = core_img.method(resolved_tok);
    const bool is_ptr = (resolved_tok == unsafe_write_unaligned_ptr_token);
    const bool sig_ok = is_ptr
        ? matches_list(info.signature, {0x10, 0x01, 0x02, 0x01, 0x0f, 0x01, 0x1e, 0x00})
        : matches_list(info.signature, {0x10, 0x01, 0x02, 0x01, 0x10, 0x05, 0x1e, 0x00});
    if (info.name != "WriteUnaligned" || info.owner != unsafe_owner.token ||
        info.flags != 0x96 || info.impl_flags != 0x100 || !sig_ok) {
        return false;
    }
    const auto spec = metadata::parse_signature(
        tables.blob(tables.column(operand, 1)), metadata::SignatureKind::MethodSpec);
    return spec.type_arguments.size() == 1 &&
           sig_type_matches(table, caller, spec.type_arguments[0], elem);
}

bool has_localloc_opcode(Bytes il) noexcept {
    constexpr std::uint8_t needle[] = {0xfe, 0x0f};
    return il.size >= 2 &&
           std::search(il.data, il.data + il.size, needle, needle + 2) != il.data + il.size;
}

bool is_control_transfer(Code c) noexcept {
    return c == Code::Jmp || c == Code::Ret || c == Code::Calli ||
           (c >= Code::Br && c <= Code::Switch) ||
           c == Code::Throw || c == Code::Rethrow || c == Code::Leave ||
           c == Code::Endfinally || c == Code::Endfilter;
}

std::uint8_t underlying_primitive_element(const InstantiationTable& table, TypeId elem) {
    if (!elem) return 0;
    const auto& t = table.type(elem);
    if (t.open_definition) return 0;
    if (t.element != 0) return t.element;
    const auto& scope = table.scope();
    bool is_enum = false;
    if (!def_extends_value_or_enum(scope, t.definition, is_enum) || !is_enum) return 0;
    const auto& tables = scope.image(t.definition.image).tables();
    Index first = 0, end = 0;
    if (!field_range_for_typedef(tables, t.definition.token, first, end)) return 0;
    for (Index r = first; r < end; ++r) {
        const Index ftok = 0x04000000u | r;
        if (tables.column(ftok, 0) & 0x10u) continue;
        const auto tree = metadata::parse_signature(tables.blob(tables.column(ftok, 2)),
                                                    metadata::SignatureKind::Field);
        return tree.return_type.element;
    }
    return 0;
}

bool matches_stind_for_element(const InstantiationTable& table, TypeId elem, Code c) {
    const std::uint8_t e = underlying_primitive_element(table, elem);
    switch (c) {
    case Code::StindI1: return e == 0x02 || e == 0x04 || e == 0x05;
    case Code::StindI2: return e == 0x03 || e == 0x06 || e == 0x07;
    case Code::StindI4: return e == 0x08 || e == 0x09;
    case Code::StindI8: return e == 0x0a || e == 0x0b;
    case Code::StindR4: return e == 0x0c;
    case Code::StindR8: return e == 0x0d;
    case Code::StindI:  return e == 0x18 || e == 0x19;
    default: return false;
    }
}

bool call_signature_delta(const InstantiationTable& table, MethodId caller,
                          Code op, Index token, Index& pops, Index& pushes) {
    const auto def = table.method(caller).definition;
    const auto& image = table.scope().image(def.image);
    const auto& tables = image.tables();
    Index target = token;
    if ((target >> 24) == 0x2bu) {
        const Index rid = target & 0x00ffffffu;
        if (!rid || rid > tables.rows(0x2b)) return false;
        const Index mdr = tables.column(target, 0);
        target = ((mdr & 1u) ? 0x0a000000u : 0x06000000u) | (mdr >> 1);
    }
    Bytes sig_blob{};
    const Index tag = target >> 24;
    const Index rid = target & 0x00ffffffu;
    if (tag == 0x06u) {
        if (!rid || rid > tables.rows(6)) return false;
        sig_blob = image.method(target).signature;
    } else if (tag == 0x0au) {
        if (!rid || rid > tables.rows(10)) return false;
        sig_blob = tables.blob(tables.column(target, 2));
    } else {
        return false;
    }
    const auto kind = (tag == 0x06u) ? metadata::SignatureKind::MethodDef
                                     : metadata::SignatureKind::MemberRef;
    const auto sig = metadata::parse_signature(sig_blob, kind);
    if ((sig.calling_convention & 0x0fu) == 0x05u || sig.sentinel != unknown_offset) return false;
    const bool has_this = (sig.calling_convention & 0x20u) != 0 &&
                          (sig.calling_convention & 0x40u) == 0;
    if (op == Code::Newobj) {
        if (!has_this) return false;
        pops = static_cast<Index>(sig.parameters.size());
        pushes = 1u;
        return true;
    }
    pops = static_cast<Index>(sig.parameters.size()) + (has_this ? 1u : 0u);
    pushes = (sig.return_type.element == 0x01u) ? 0u : 1u;
    return true;
}

bool instruction_stack_delta(const InstantiationTable& table, MethodId caller,
                             const il::Decoded& ins, Index& pops, Index& pushes) {
    if (!ins.prefixes.empty()) return false;
    switch (ins.code) {
    case Code::Nop:
        pops = 0; pushes = 0; return true;
    case Code::Ldarg: case Code::Ldarga: case Code::Ldloc: case Code::Ldloca:
    case Code::Ldnull: case Code::LdcI4: case Code::LdcI8: case Code::LdcR4:
    case Code::LdcR8: case Code::Ldsfld: case Code::Ldsflda: case Code::Ldtoken:
    case Code::Ldstr: case Code::Sizeof:
        pops = 0; pushes = 1; return true;
    case Code::Pop: case Code::Starg: case Code::Stloc: case Code::Stsfld:
    case Code::Initobj:
        pops = 1; pushes = 0; return true;
    case Code::Dup:
        pops = 1; pushes = 2; return true;
    case Code::Neg: case Code::Not:
    case Code::ConvI1: case Code::ConvI2: case Code::ConvI4: case Code::ConvI8:
    case Code::ConvR4: case Code::ConvR8: case Code::ConvU4: case Code::ConvU8:
    case Code::ConvRUn: case Code::ConvI: case Code::ConvU:
    case Code::ConvU2: case Code::ConvU1:
    case Code::ConvOvfI1Un: case Code::ConvOvfI2Un: case Code::ConvOvfI4Un:
    case Code::ConvOvfI8Un: case Code::ConvOvfU1Un: case Code::ConvOvfU2Un:
    case Code::ConvOvfU4Un: case Code::ConvOvfU8Un: case Code::ConvOvfIUn:
    case Code::ConvOvfUUn: case Code::ConvOvfI1: case Code::ConvOvfU1:
    case Code::ConvOvfI2: case Code::ConvOvfU2: case Code::ConvOvfI4:
    case Code::ConvOvfU4: case Code::ConvOvfI8: case Code::ConvOvfU8:
    case Code::ConvOvfI: case Code::ConvOvfU:
    case Code::LdindI1: case Code::LdindU1: case Code::LdindI2: case Code::LdindU2:
    case Code::LdindI4: case Code::LdindU4: case Code::LdindI8: case Code::LdindI:
    case Code::LdindR4: case Code::LdindR8: case Code::LdindRef:
    case Code::Ldobj: case Code::Ldfld: case Code::Ldflda: case Code::Ldlen:
    case Code::Box: case Code::Unbox: case Code::UnboxAny:
    case Code::Isinst: case Code::Castclass: case Code::Ckfinite: case Code::Newarr:
        pops = 1; pushes = 1; return true;
    case Code::Add: case Code::Sub: case Code::Mul: case Code::Div: case Code::DivUn:
    case Code::Rem: case Code::RemUn: case Code::And: case Code::Or: case Code::Xor:
    case Code::Shl: case Code::Shr: case Code::ShrUn:
    case Code::AddOvf: case Code::AddOvfUn: case Code::SubOvf: case Code::SubOvfUn:
    case Code::MulOvf: case Code::MulOvfUn:
    case Code::Ceq: case Code::Cgt: case Code::CgtUn: case Code::Clt: case Code::CltUn:
    case Code::LdelemI1: case Code::LdelemU1: case Code::LdelemI2: case Code::LdelemU2:
    case Code::LdelemI4: case Code::LdelemU4: case Code::LdelemI8: case Code::LdelemI:
    case Code::LdelemR4: case Code::LdelemR8: case Code::LdelemRef:
    case Code::Ldelem: case Code::Ldelema:
        pops = 2; pushes = 1; return true;
    case Code::Stfld: case Code::StindRef: case Code::StindI1: case Code::StindI2:
    case Code::StindI4: case Code::StindI8: case Code::StindR4: case Code::StindR8:
    case Code::StindI: case Code::Stobj:
        pops = 2; pushes = 0; return true;
    case Code::StelemI: case Code::StelemI1: case Code::StelemI2: case Code::StelemI4:
    case Code::StelemI8: case Code::StelemR4: case Code::StelemR8:
    case Code::StelemRef: case Code::Stelem:
        pops = 3; pushes = 0; return true;
    case Code::Call: case Code::Callvirt: case Code::Newobj:
        return call_signature_delta(table, caller, ins.code, ins.operand, pops, pushes);
    default:
        return false;
    }
}

struct ScopedMatch {
    Index local_index = 0;
    Index count = 0;
    Index byte_size = 0;
    std::size_t ctor_idx = 0;
    std::size_t last_use_idx = 0;
    bool ctor_in_place = false;
    Index span_local_index = 0;
    bool shape_mul = false;
    std::vector<Index> add_offsets;
    std::vector<Index> scale_offsets;
    std::vector<std::size_t> direct_write_indices;
    std::vector<std::size_t> write_unaligned_indices;
};

// Pure-const structural scan for a scoped `localloc -> stloc L -> aligned const-offset writes ->
// sole (ReadOnly)Span<T>::.ctor(void*, len)` local buffer. Caller validates bound tokens/types.
bool analyze_scoped_local_il(const InstantiationTable& table,
                             MethodId caller,
                             const metadata::MethodBody& body,
                             const std::vector<il::Decoded>& code,
                             const std::set<Index>& targets,
                             std::size_t alloc_idx,
                             TypeId elem,
                             Index elem_size,
                             Index fixed_size,
                             const std::function<bool(const il::Decoded&)>& sizeof_ok,
                             const std::function<bool(const il::Decoded&)>& mul_ok,
                             const std::function<bool(const il::Decoded&)>& stobj_ok,
                             const std::function<bool(const il::Decoded&)>& write_unaligned_ok,
                             const std::function<bool(const il::Decoded&, bool)>& span_ctor_ok,
                             const std::function<bool(Index)>& span_local_ok,
                             ScopedMatch& out) {
    out = {};
    if (!elem || !elem_size || alloc_idx + 1 >= code.size()) return false;
    if (code[alloc_idx + 1].code != Code::Stloc || !code[alloc_idx + 1].prefixes.empty() ||
        targets.count(code[alloc_idx + 1].il_offset)) {
        return false;
    }
    const Index local_idx = code[alloc_idx + 1].operand;

    // 1. Validate constant allocation size (Shape 5a: ldc.i4 B; conv.u; localloc; stloc L;
    //    Shape 5b: ldc.i4 N; conv.u; (sizeof T | ldc.i4 W); mul.ovf.un; localloc; stloc L).
    bool size_ok = false;
    bool shape_mul = false;
    Index count = 0;
    Index byte_size = 0;
    if (alloc_idx >= 2 && fixed_size != 0 && fixed_size == elem_size &&
        code[alloc_idx - 2].code == Code::LdcI4 && code[alloc_idx - 1].code == Code::ConvU &&
        no_prefixes_or_interior_targets(code, targets, alloc_idx - 2, alloc_idx + 1)) {
        const Index b = code[alloc_idx - 2].operand;
        if (b > 0 && b <= max_transfer_bytes && (b % elem_size) == 0 &&
            (b / elem_size) <= static_cast<Index>(INT32_MAX) / elem_size) {
            size_ok = true;
            byte_size = b;
            count = b / elem_size;
        }
    }
    if (!size_ok && alloc_idx >= 4 &&
        code[alloc_idx - 4].code == Code::LdcI4 && code[alloc_idx - 3].code == Code::ConvU &&
        no_prefixes_or_interior_targets(code, targets, alloc_idx - 4, alloc_idx + 1) &&
        sizeof_ok(code[alloc_idx - 2]) && mul_ok(code[alloc_idx - 1])) {
        const Index n = code[alloc_idx - 4].operand;
        if (n > 0 && n <= max_transfer_bytes / elem_size &&
            n <= static_cast<Index>(INT32_MAX) / elem_size) {
            size_ok = true;
            shape_mul = true;
            count = n;
            byte_size = n * elem_size;
        }
    }
    if (!size_ok) return false;

    // 2. Scan the ENTIRE method for every reference to local_idx:
    //    - zero ldloca local_idx;
    //    - sole stloc local_idx at alloc_idx + 1;
    //    - every ldloc local_idx strictly after alloc_idx + 1 and prefix-free.
    std::vector<std::size_t> uses;
    for (std::size_t k = 0; k < code.size(); ++k) {
        if (code[k].code == Code::Ldloca && code[k].operand == local_idx) return false;
        if (code[k].code == Code::Stloc && code[k].operand == local_idx) {
            if (k != alloc_idx + 1) return false;
        }
        if (code[k].code == Code::Ldloc && code[k].operand == local_idx) {
            if (k <= alloc_idx + 1 || !code[k].prefixes.empty()) return false;
            uses.push_back(k);
        }
    }
    if (uses.empty()) return false;

    // 3. Verify every write use uses[0 .. uses.size() - 2].
    const std::size_t last_use = uses.back();
    std::size_t prev_end = alloc_idx + 1;
    for (std::size_t ui = 0; ui + 1 < uses.size(); ++ui) {
        const std::size_t u = uses[ui];
        if (u <= prev_end) return false;

        std::size_t addr_end = u;
        Index byte_offset = 0;
        if (u + 5 < last_use &&
            code[u + 1].code == Code::LdcI4 &&
            (code[u + 2].code == Code::ConvI || code[u + 2].code == Code::ConvU) &&
            code[u + 3].code == Code::LdcI4 &&
            code[u + 4].code == Code::Mul && code[u + 5].code == Code::Add &&
            code[u + 1].prefixes.empty() && code[u + 2].prefixes.empty() &&
            code[u + 3].prefixes.empty() && code[u + 4].prefixes.empty() &&
            code[u + 5].prefixes.empty()) {
            const Index idx = code[u + 1].operand;
            const Index scale = code[u + 3].operand;
            if (idx > static_cast<Index>(INT32_MAX) || scale > static_cast<Index>(INT32_MAX)) {
                return false;
            }
            const std::uint64_t prod = static_cast<std::uint64_t>(idx) * scale;
            if (prod > byte_size) return false;
            byte_offset = static_cast<Index>(prod);
            addr_end = u + 5;
            out.scale_offsets.push_back(code[u + 4].il_offset);
            out.add_offsets.push_back(code[u + 5].il_offset);
        } else if (u + 3 < last_use &&
                   code[u + 1].code == Code::LdcI4 &&
                   (code[u + 2].code == Code::ConvI || code[u + 2].code == Code::ConvU) &&
                   code[u + 3].code == Code::Add &&
                   code[u + 1].prefixes.empty() && code[u + 2].prefixes.empty() &&
                   code[u + 3].prefixes.empty()) {
            const Index off = code[u + 1].operand;
            if (off > static_cast<Index>(INT32_MAX) || off > byte_size) return false;
            byte_offset = off;
            addr_end = u + 3;
            out.add_offsets.push_back(code[u + 3].il_offset);
        } else if (u + 2 < last_use &&
                   code[u + 1].code == Code::LdcI4 && code[u + 2].code == Code::Add &&
                   code[u + 1].prefixes.empty() && code[u + 2].prefixes.empty()) {
            const Index off = code[u + 1].operand;
            if (off > static_cast<Index>(INT32_MAX) || off > byte_size) return false;
            byte_offset = off;
            addr_end = u + 2;
            out.add_offsets.push_back(code[u + 2].il_offset);
        }
        // Strict alignment and bounds check on every write.
        if ((byte_offset % elem_size) != 0 || byte_offset > byte_size - elem_size) {
            return false;
        }

        // Track evaluation depth above base pointer (depth == 1) until write consumer at depth == 2.
        Index depth = 1;
        bool wrote = false;
        for (std::size_t k = addr_end + 1; k < last_use; ++k) {
            if (code[k].code == Code::Ldloc && code[k].operand == local_idx) return false;
            if (depth == 2 && code[k].prefixes.empty()) {
                if (matches_stind_for_element(table, elem, code[k].code) ||
                    (code[k].code == Code::Stobj && stobj_ok(code[k]))) {
                    out.direct_write_indices.push_back(k);
                    prev_end = k;
                    wrote = true;
                    break;
                }
                if (code[k].code == Code::Call && write_unaligned_ok(code[k])) {
                    out.write_unaligned_indices.push_back(k);
                    prev_end = k;
                    wrote = true;
                    break;
                }
            }
            Index pops = 0, pushes = 0;
            if (!instruction_stack_delta(table, caller, code[k], pops, pushes)) return false;
            if (pops >= depth) return false;  // Never touch or dup the base pointer at level 1!
            depth = depth - pops + pushes;
            if (depth > 64) return false;
        }
        if (!wrote) return false;
    }

    // 4. Verify the SOLE final Span<T>::.ctor(void*, int32) use at last_use.
    if (last_use <= prev_end) return false;
    const bool in_place_cand =
        last_use > prev_end + 1 &&
        code[last_use - 1].code == Code::Ldloca && code[last_use - 1].prefixes.empty() &&
        span_local_ok(code[last_use - 1].operand);
    bool in_place = false;
    Index span_local = 0;

    Index depth = 1;  // pointer sits at level 1 (above &S when in_place)
    std::size_t ctor_idx = SIZE_MAX;
    for (std::size_t k = last_use + 1; k < code.size(); ++k) {
        if (depth == 2 && code[k].prefixes.empty()) {
            if (in_place_cand && code[k].code == Code::Call && span_ctor_ok(code[k], true)) {
                in_place = true;
                span_local = code[last_use - 1].operand;
                ctor_idx = k;
                break;
            }
            if (code[k].code == Code::Newobj && span_ctor_ok(code[k], false)) {
                in_place = false;
                span_local = 0;
                ctor_idx = k;
                break;
            }
        }
        Index pops = 0, pushes = 0;
        if (!instruction_stack_delta(table, caller, code[k], pops, pushes)) return false;
        if (pops >= depth) return false;  // Never touch/dup pointer or &S while computing length!
        depth = depth - pops + pushes;
        if (depth > 64) return false;
    }
    if (ctor_idx == SIZE_MAX) return false;

    // 5. Require single straight-line non-EH block across [alloc_idx .. ctor_idx].
    for (std::size_t k = alloc_idx; k <= ctor_idx; ++k) {
        if (in_eh_handler_or_filter(body, code[k].il_offset)) return false;
        if (k > alloc_idx + 1 && targets.count(code[k].il_offset)) return false;
        if (k >= alloc_idx + 1 && is_control_transfer(code[k].code)) return false;
    }

    out.local_index = local_idx;
    out.count = count;
    out.byte_size = byte_size;
    out.ctor_idx = ctor_idx;
    out.last_use_idx = last_use;
    out.ctor_in_place = in_place;
    out.span_local_index = span_local;
    out.shape_mul = shape_mul;
    return true;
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

bool is_unsafe_write_unaligned(const InstantiationTable& table,
                               MethodId method,
                               TypeId* element_out) {
    if (element_out) *element_out = 0;
    if (!method) return false;
    const auto& target = table.method(method);
    const auto def = target.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || def.image != *core || !scope.is_framework(*core)) return false;
    if (def.token != unsafe_write_unaligned_ptr_token &&
        def.token != unsafe_write_unaligned_ref_token) {
        return false;
    }
    if (!(target.flags & 0x10u) || target.arguments.size() != 1 ||
        target.parameters.size() != 2 || table.type(target.result).element != 0x01u ||
        target.parameters[1] != target.arguments[0]) {
        return false;
    }
    const bool is_ptr = (def.token == unsafe_write_unaligned_ptr_token);
    const auto& p0 = table.type(target.parameters[0]);
    if (is_ptr) {
        if (p0.element != 0x0fu || p0.arguments.size() != 1 ||
            table.type(p0.arguments[0]).element != 0x01u) {
            return false;
        }
    } else {
        if (p0.element != 0x10u || p0.arguments.size() != 1 ||
            table.type(p0.arguments[0]).element != 0x05u) {
            return false;
        }
    }
    const auto unsafe_owner = scope.find_type(*core, "System.Runtime.CompilerServices", "Unsafe");
    if (!(table.type(target.owner).definition == unsafe_owner)) return false;
    const auto& image = scope.image(*core);
    if (!trusted_core_mvid(image.tables())) return false;
    const auto info = image.method(def.token);
    if (info.name != "WriteUnaligned" || info.owner != unsafe_owner.token ||
        info.flags != 0x96 || info.impl_flags != 0x100) {
        return false;
    }
    const bool sig_ok = is_ptr
        ? matches_list(info.signature, {0x10, 0x01, 0x02, 0x01, 0x0f, 0x01, 0x1e, 0x00})
        : matches_list(info.signature, {0x10, 0x01, 0x02, 0x01, 0x10, 0x05, 0x1e, 0x00});
    if (!sig_ok) return false;
    const auto init = image.body(def.token);
    constexpr std::uint8_t stub_il[] = {
        0xd0, 0x2b, 0x00, 0x00, 0x1b, 0x28, 0x81, 0x0a, 0x00, 0x06, 0x6f,
        0xef, 0x06, 0x00, 0x06, 0x26, 0x73, 0x3f, 0x1c, 0x00, 0x06, 0x7a
    };
    if (init.has_eh || init.local_signature || !matches_bytes(init.il, stub_il)) return false;
    if (element_out) *element_out = target.arguments[0];
    return true;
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
        // Try immediate Shapes 1..4 (`localloc -> (ldc|ldloc|ldarg) -> newobj Span<T>(void*, int)`).
        bool handled_immediate = false;
        if (i + 2 < code.size() && code[i + 2].code == Code::Newobj &&
            code[i + 1].prefixes.empty() && code[i + 2].prefixes.empty()) {
            charge(remaining, 8);
            MethodId ctor_id = 0;
            bool bound_ok = true;
            try {
                ctor_id = table.bind_method(caller, code[i + 2].operand);
            } catch (const Failure&) {
                bound_ok = false;
            }
            TypeId elem = 0;
            const auto kind = bound_ok ? classify_span_pointer_ctor(table, ctor_id, &elem)
                                       : SpanPtrCtorKind::None;
            Index elem_size = 0;
            bool layout_ok = false;
            if (kind != SpanPtrCtorKind::None) {
                try {
                    layout_ok = is_admissible_local_alloc_layout(table, layouts, elem, elem_size);
                } catch (const Failure&) {
                    layout_ok = false;
                }
            }
            if (layout_ok) {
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

                if (matched) {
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
                    handled_immediate = true;
                }
            }
        }
        if (handled_immediate) continue;

        // Shape 5 (Scoped typed-buffer local):
        //   ldc.i4 (N*W); conv.u; localloc; stloc L;
        //   [aligned in-bounds const-offset stind/stobj/WriteUnaligned<T> writes];
        //   (ldloca S;)? ldloc L; <len>; (call|newobj) (ReadOnly)Span<T>::.ctor(void*, int32)
        if (i + 1 >= code.size() || code[i + 1].code != Code::Stloc ||
            !code[i + 1].prefixes.empty() || targets.count(code[i + 1].il_offset)) {
            continue;
        }
        const Index local_idx = code[i + 1].operand;
        if (local_idx >= locals.size() || plan.projected_locals_.count(local_idx)) continue;
        const auto& local_type = table.type(locals[local_idx]);
        if (local_type.element != 0x0fu || local_type.arguments.size() != 1) continue;
        charge(remaining, static_cast<std::uint64_t>(code.size()) + 16);

        TypeId pointee = local_type.arguments[0];
        TypeId elem = 0;
        if (table.type(pointee).element != 0x01u) {
            elem = pointee;
        } else {
            // void* local: discover candidate element type from the last ldloc's consuming span ctor.
            std::size_t last_ld = SIZE_MAX;
            for (std::size_t k = i + 2; k < code.size(); ++k) {
                if (code[k].code == Code::Ldloc && code[k].operand == local_idx) last_ld = k;
            }
            if (last_ld == SIZE_MAX) continue;
            for (std::size_t k = last_ld + 1; k < code.size(); ++k) {
                if (is_control_transfer(code[k].code)) break;
                if (code[k].code == Code::Call || code[k].code == Code::Newobj) {
                    try {
                        const MethodId cand = table.bind_method(caller, code[k].operand);
                        TypeId cand_elem = 0;
                        if (classify_span_pointer_ctor(table, cand, &cand_elem) != SpanPtrCtorKind::None) {
                            elem = cand_elem;
                            break;
                        }
                    } catch (const Failure&) {
                    }
                }
            }
        }
        if (!elem) continue;
        Index elem_size = 0;
        try {
            if (!is_admissible_local_alloc_layout(table, layouts, elem, elem_size)) continue;
        } catch (const Failure&) {
            continue;
        }
        Index fixed_size = 0;
        (void)is_admissible_local_alloc_element(table, elem, &fixed_size);

        MethodId bound_ctor = 0;
        SpanPtrCtorKind bound_kind = SpanPtrCtorKind::None;
        std::map<std::size_t, MethodId> bound_writes;

        auto sizeof_ok = [&](const il::Decoded& sz_ins) -> bool {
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
        auto mul_ok = [&](const il::Decoded& m_ins) -> bool {
            return m_ins.code == Code::MulOvfUn && m_ins.prefixes.empty();
        };
        auto stobj_ok = [&](const il::Decoded& s_ins) -> bool {
            try {
                return table.bind_type(caller, s_ins.operand) == elem;
            } catch (const Failure&) {
                return false;
            }
        };
        auto write_unaligned_ok = [&](const il::Decoded& w_ins) -> bool {
            try {
                const MethodId m = table.bind_method(caller, w_ins.operand);
                TypeId wu_elem = 0;
                if (!is_unsafe_write_unaligned(table, m, &wu_elem) || wu_elem != elem) return false;
                bound_writes[w_ins.il_offset] = m;
                return true;
            } catch (const Failure&) {
                return false;
            }
        };
        auto span_ctor_ok = [&](const il::Decoded& c_ins, bool in_place) -> bool {
            try {
                const MethodId m = table.bind_method(caller, c_ins.operand);
                TypeId ce = 0;
                const auto k = classify_span_pointer_ctor(table, m, &ce);
                if (k == SpanPtrCtorKind::None || ce != elem) return false;
                if (in_place) {
                    // Span local type will be checked by span_local_ok as well; require exact owner match.
                    bound_ctor = m;
                    bound_kind = k;
                    return true;
                }
                bound_ctor = m;
                bound_kind = k;
                return true;
            } catch (const Failure&) {
                return false;
            }
        };
        auto span_local_ok = [&](Index s_idx) -> bool {
            if (s_idx >= locals.size() || s_idx == local_idx) return false;
            const auto& st = table.type(locals[s_idx]);
            if (st.open_definition || st.element != 0 || st.arguments.size() != 1 ||
                st.arguments[0] != elem) {
                return false;
            }
            const auto span_def = scope.find_type(*core, "System", "Span`1");
            const auto ro_def = scope.find_type(*core, "System", "ReadOnlySpan`1");
            return st.definition == span_def || st.definition == ro_def;
        };

        ScopedMatch match;
        if (!analyze_scoped_local_il(table, caller, body, code, targets, i, elem, elem_size,
                                     fixed_size, sizeof_ok, mul_ok, stobj_ok,
                                     write_unaligned_ok, span_ctor_ok, span_local_ok, match)) {
            continue;
        }
        // When target-width-dependent / general struct (fixed_size == 0), forbid hardcoded non-zero byte offsets.
        if (fixed_size == 0 && !match.add_offsets.empty()) continue;
        if (!bound_ctor || bound_kind == SpanPtrCtorKind::None) continue;
        if (match.ctor_in_place && locals[match.span_local_index] != table.method(bound_ctor).owner) {
            continue;
        }
        if (plan.ctor_to_localloc_.count(code[match.ctor_idx].il_offset)) continue;

        LocalAllocSite site;
        site.localloc_offset = code[i].il_offset;
        site.ctor_offset = code[match.ctor_idx].il_offset;
        site.constructor = bound_ctor;
        site.element = elem;
        site.element_size = elem_size;
        site.span_kind = bound_kind;
        site.constant_count = true;
        site.count = match.count;
        site.scoped_local = true;
        site.ctor_in_place = match.ctor_in_place;
        site.local_index = match.local_index;
        site.span_local_index = match.span_local_index;
        site.store_offset = code[i + 1].il_offset;
        site.byte_size = match.byte_size;
        plan.by_localloc_[site.localloc_offset] = site;
        plan.ctor_to_localloc_[site.ctor_offset] = site.localloc_offset;
        plan.projected_locals_[site.local_index] = ValueType{Kind::ByRef, elem};
        for (const auto off : match.add_offsets) plan.pointer_add_offsets_.insert(off);
        for (const auto off : match.scale_offsets) plan.pointer_scale_offsets_.insert(off);
        for (const auto wi : match.write_unaligned_indices) {
            const Index w_off = code[wi].il_offset;
            const auto found = bound_writes.find(w_off);
            if (found != bound_writes.end()) {
                plan.write_unaligned_[w_off] = {site.localloc_offset, found->second, elem};
            }
        }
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

std::optional<ValueType> LocalAllocPlan::projected_local(Index local_index) const noexcept {
    const auto it = projected_locals_.find(local_index);
    if (it == projected_locals_.end()) return std::nullopt;
    return it->second;
}

Index LocalAllocPlan::scoped_elements(Index localloc_offset) const noexcept {
    const auto it = by_localloc_.find(localloc_offset);
    if (it == by_localloc_.end() || !it->second.scoped_local) return 0;
    return it->second.count;
}

bool LocalAllocPlan::allows_pointer_arithmetic(Index il_offset, bool scale) const noexcept {
    return scale ? pointer_scale_offsets_.count(il_offset) != 0
                 : pointer_add_offsets_.count(il_offset) != 0;
}

TypeId LocalAllocPlan::write_unaligned_element(MethodId target, Index il_offset) const noexcept {
    const auto it = write_unaligned_.find(il_offset);
    if (it == write_unaligned_.end() || it->second.method != target) return 0;
    return it->second.element;
}

void LocalAllocPlan::lower(const InstantiationTable& table,
                           MethodId caller,
                           ir::CheckedMethod& checked) const {
    if (by_localloc_.empty()) return;
    const auto caller_def = table.method(caller).definition;

    // Collect live ManagedOp::LocalAlloc sites in checked.instructions (pruned dead
    // branches will be absent; reject duplicate live sites at the same IL offset).
    std::map<Index, Index> live_allocs;
    for (const auto& ins : checked.instructions) {
        if (ins.op != ir::Op::Managed || ins.y >= checked.sites.size()) continue;
        if (checked.sites[ins.y].op != ManagedOp::LocalAlloc) continue;
        if (!live_allocs.emplace(ins.il_offset, ins.y).second) {
            throw Failure{Error::Unsupported, "Duplicate scoped local allocation site",
                          unknown_offset, ins.il_offset, caller_def.token, 0, caller_def.image};
        }
    }

    for (const auto& [wu_offset, entry] : write_unaligned_) {
        const bool alloc_live = live_allocs.count(entry.alloc_offset) != 0;
        bool lowered = false;
        for (const auto& ins : checked.instructions) {
            if (ins.op != ir::Op::Managed || ins.il_offset != wu_offset ||
                ins.y >= checked.sites.size()) {
                continue;
            }
            if (!alloc_live) {
                throw Failure{Error::Unsupported, "Orphaned scoped local buffer write",
                              unknown_offset, wu_offset, caller_def.token, 0, caller_def.image};
            }
            if (lowered) {
                throw Failure{Error::Unsupported, "Duplicate scoped local buffer write",
                              unknown_offset, wu_offset, caller_def.token, 0, caller_def.image};
            }
            auto& site = checked.sites[ins.y];
            if (site.op != ManagedOp::Call || site.binding.service ||
                site.count != 2 || site.result.kind != Kind::Void ||
                site.binding.symbol != entry.method ||
                site.binding.parameters.size() != 2 ||
                !(site.binding.parameters[0] == ValueType{Kind::ByRef, entry.element}) ||
                site.binding.parameters[1].type != entry.element) {
                throw Failure{Error::Unsupported, "Unverified scoped local buffer write",
                              unknown_offset, wu_offset, caller_def.token, 0, caller_def.image};
            }
            const auto value_type = site.binding.parameters[1];
            site.op = ManagedOp::StoreIndirect;
            site.binding = {};
            site.binding.value = value_type;
            site.binding.unaligned = 1;
            site.input_facts.clear();
            lowered = true;
        }
        if (alloc_live && !lowered) {
            throw Failure{Error::Unsupported, "Missing scoped local buffer write site",
                          unknown_offset, wu_offset, caller_def.token, 0, caller_def.image};
        }
    }

    for (const auto& [alloc_offset, alloc_site] : by_localloc_) {
        if (!alloc_site.scoped_local) continue;
        const auto live_it = live_allocs.find(alloc_offset);
        if (live_it == live_allocs.end()) continue;  // Entire single-block window pruned.
        if (!valid_local_alloc_site(table, caller, checked, checked.sites[live_it->second])) {
            throw Failure{Error::Unsupported, "Unverified scoped local allocation after lowering",
                          unknown_offset, alloc_offset, caller_def.token, 0, caller_def.image};
        }
    }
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

    // Immediate Shapes 1..4 (`localloc -> len -> newobj (ReadOnly)Span<T>(void*, int)`).
    if (idx + 2 < code.size() && code[idx + 2].code == Code::Newobj &&
        code[idx + 1].prefixes.empty() && code[idx + 2].prefixes.empty()) {
        const auto ctor_it = sites.find(code[idx + 2].il_offset);
        if (ctor_it != sites.end()) {
            const auto& ctor_site = *ctor_it->second;
            const auto& cb = ctor_site.binding;
            TypeId ctor_elem = 0;
            bool ctor_ok = ctor_site.op == ManagedOp::NewObject &&
                ctor_site.count == 2 && ctor_site.source == allocation.destination &&
                ctor_site.destination == ctor_site.source && cb.symbol &&
                classify_span_pointer_ctor(table, cb.symbol, &ctor_elem) != SpanPtrCtorKind::None &&
                ctor_elem == elem && ctor_token_matches(table, caller, code[idx + 2].operand, cb.symbol);
            if (ctor_ok) {
                const auto& ctor_method = table.method(cb.symbol);
                const ValueType span_owner{Kind::Value, ctor_method.owner};
                ir::ManagedBinding expected_cb{};
                expected_cb.symbol = cb.symbol;
                expected_cb.owner = span_owner;
                expected_cb.value = span_owner;
                expected_cb.constructor = true;
                expected_cb.parameters = {allocation.result, {Kind::I32, ctor_method.parameters[1]}};
                bool found_addr_root = false;
                for (const auto& r : ctor_site.roots) {
                    if (r.slot == ctor_site.source && r.value == allocation.result) {
                        found_addr_root = true;
                        break;
                    }
                }
                ctor_ok = (ctor_site.result == span_owner) && (cb == expected_cb) && found_addr_root;
            }
            if (ctor_ok) {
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
                    code[idx + 1].code == code[idx - 2].code &&
                    code[idx + 1].operand == code[idx - 2].operand &&
                    no_prefixes_or_interior_targets(code, targets, idx - 2, idx + 2) &&
                    var_is_i32(code[idx - 2].code, code[idx - 2].operand)) {
                    return true;
                }

                // Shape 4: dynamic ldloc/ldarg v * (sizeof T | ldc.i4 W) mul.ovf.un
                if (idx >= 4 &&
                    (code[idx - 4].code == Code::Ldloc || code[idx - 4].code == Code::Ldarg) &&
                    code[idx - 3].code == Code::ConvU &&
                    code[idx + 1].code == code[idx - 4].code &&
                    code[idx + 1].operand == code[idx - 4].operand &&
                    no_prefixes_or_interior_targets(code, targets, idx - 4, idx + 2) &&
                    var_is_i32(code[idx - 4].code, code[idx - 4].operand) &&
                    sizeof_site_matches(code[idx - 2]) && mul_site_matches(code[idx - 1])) {
                    return true;
                }
            }
        }
    }

    // Shape 5 (Scoped typed-buffer local):
    //   const alloc -> stloc L -> aligned in-bounds writes -> sole (ReadOnly)Span<T>::.ctor(void*, len)
    if (idx + 1 >= code.size() || code[idx + 1].code != Code::Stloc ||
        !code[idx + 1].prefixes.empty() || targets.count(code[idx + 1].il_offset)) {
        return false;
    }
    const Index local_idx = code[idx + 1].operand;
    if (local_idx >= checked.locals.size() || !(checked.locals[local_idx] == allocation.result)) {
        return false;
    }
    const auto stloc_it = sites.find(code[idx + 1].il_offset);
    if (stloc_it == sites.end()) return false;
    const auto& stloc_site = *stloc_it->second;
    if (stloc_site.op != ManagedOp::Copy || stloc_site.count != 1 ||
        stloc_site.source != allocation.destination ||
        stloc_site.destination != checked.argument_count + local_idx ||
        !(stloc_site.result == allocation.result) ||
        !(stloc_site.binding == ir::ManagedBinding{})) {
        return false;
    }

    const Index elem_size = fixed_size ? fixed_size : 1u;
    TypeId matched_ctor_owner = 0;

    auto stobj_site_ok = [&](const il::Decoded& s_ins) -> bool {
        const auto sit = sites.find(s_ins.il_offset);
        if (sit == sites.end()) return false;
        const auto& ss = *sit->second;
        ir::ManagedBinding expected_st{};
        expected_st.value = ss.binding.value;
        expected_st.unaligned = ss.binding.unaligned;
        return ss.op == ManagedOp::StoreIndirect && ss.count == 2 &&
               ss.result.kind == Kind::Void && ss.binding == expected_st &&
               ss.binding.value.kind != Kind::Void && ss.binding.value.type == elem &&
               !ss.binding.value.readonly_byref;
    };

    auto wu_site_ok = [&](const il::Decoded& w_ins) -> bool {
        if (!write_unaligned_token_matches(table, caller, w_ins.operand, elem)) return false;
        const auto wit = sites.find(w_ins.il_offset);
        if (wit == sites.end()) return false;
        const auto& ws = *wit->second;
        ir::ManagedBinding expected_wu{};
        expected_wu.value = ws.binding.value;
        expected_wu.unaligned = 1;
        if (ws.op != ManagedOp::StoreIndirect || ws.count != 2 ||
            ws.result.kind != Kind::Void || !(ws.binding == expected_wu) ||
            !ws.input_facts.empty() ||
            ws.binding.value.kind == Kind::Void || ws.binding.value.type != elem ||
            ws.binding.value.readonly_byref) {
            return false;
        }
        bool has_ptr_root = false;
        for (const auto& r : ws.roots) {
            if (r.slot == ws.source && r.value == allocation.result) {
                has_ptr_root = true;
                break;
            }
        }
        return has_ptr_root;
    };

    auto span_ctor_site_ok = [&](const il::Decoded& c_ins, bool in_place) -> bool {
        const auto cit = sites.find(c_ins.il_offset);
        if (cit == sites.end()) return false;
        const auto& cs = *cit->second;
        const auto& cb = cs.binding;
        if (!cb.symbol) return false;
        TypeId ctor_elem = 0;
        if (classify_span_pointer_ctor(table, cb.symbol, &ctor_elem) == SpanPtrCtorKind::None ||
            ctor_elem != elem) {
            return false;
        }
        if (!ctor_token_matches(table, caller, c_ins.operand, cb.symbol)) return false;
        const auto& ctor_method = table.method(cb.symbol);
        const ValueType span_owner{Kind::Value, ctor_method.owner};
        ir::ManagedBinding expected_cb{};
        expected_cb.symbol = cb.symbol;
        expected_cb.owner = span_owner;
        expected_cb.constructor = true;
        expected_cb.parameters = {allocation.result, {Kind::I32, ctor_method.parameters[1]}};
        if (in_place) {
            expected_cb.writes_receiver = true;
            if (cs.op != ManagedOp::Call || cs.count != 3 || cs.destination != 0 ||
                cs.result.kind != Kind::Void || !(cb == expected_cb)) {
                return false;
            }
            bool has_recv = false;
            bool has_ptr = false;
            for (const auto& r : cs.roots) {
                if (r.slot == cs.source && r.value == ValueType{Kind::ByRef, ctor_method.owner}) {
                    has_recv = true;
                }
                if (r.slot == cs.source + 1 && r.value == allocation.result) {
                    has_ptr = true;
                }
            }
            if (!has_recv || !has_ptr) return false;
        } else {
            expected_cb.value = span_owner;
            if (cs.op != ManagedOp::NewObject || cs.count != 2 || cs.destination != cs.source ||
                !(cs.result == span_owner) || !(cb == expected_cb)) {
                return false;
            }
            bool has_ptr = false;
            for (const auto& r : cs.roots) {
                if (r.slot == cs.source && r.value == allocation.result) {
                    has_ptr = true;
                    break;
                }
            }
            if (!has_ptr) return false;
        }
        matched_ctor_owner = ctor_method.owner;
        return true;
    };

    auto span_local_site_ok = [&](Index s_idx) -> bool {
        return s_idx < checked.locals.size() && s_idx != local_idx &&
               checked.locals[s_idx].kind == Kind::Value && checked.locals[s_idx].type != 0;
    };

    ScopedMatch match;
    if (!analyze_scoped_local_il(table, caller, body, code, targets, idx, elem, elem_size,
                                 fixed_size, sizeof_site_matches, mul_site_matches,
                                 stobj_site_ok, wu_site_ok, span_ctor_site_ok,
                                 span_local_site_ok, match)) {
        return false;
    }
    if (fixed_size == 0 && (!match.shape_mul || !match.add_offsets.empty())) return false;
    if (!matched_ctor_owner) return false;

    if (match.ctor_in_place) {
        if (!(checked.locals[match.span_local_index] == ValueType{Kind::Value, matched_ctor_owner})) {
            return false;
        }
        const auto addr_it = sites.find(code[match.last_use_idx - 1].il_offset);
        const auto ctor_it = sites.find(code[match.ctor_idx].il_offset);
        if (addr_it == sites.end() || ctor_it == sites.end()) return false;
        const auto& addr_site = *addr_it->second;
        const auto& ctor_site = *ctor_it->second;
        if (addr_site.op != ManagedOp::Address || addr_site.count != 1 ||
            !(addr_site.binding == ir::ManagedBinding{}) ||
            addr_site.source != checked.argument_count + match.span_local_index ||
            addr_site.destination != ctor_site.source ||
            !(addr_site.result == ValueType{Kind::ByRef, matched_ctor_owner})) {
            return false;
        }
    }

    for (const auto off : match.add_offsets) {
        const auto it = sites.find(off);
        if (it == sites.end()) return false;
        const auto& s = *it->second;
        if (s.op != ManagedOp::AddressAdd || s.count != 2 || s.source != s.destination ||
            !(s.result == allocation.result) || s.binding.service) {
            return false;
        }
    }
    for (const auto off : match.scale_offsets) {
        const auto it = sites.find(off);
        if (it == sites.end()) return false;
        const auto& s = *it->second;
        if (s.op != ManagedOp::AddressScale || s.count != 2 || s.source != s.destination ||
            s.result.kind != Kind::NativeInt || s.binding.service) {
            return false;
        }
    }
    for (const auto wi : match.direct_write_indices) {
        const auto it = sites.find(code[wi].il_offset);
        if (it == sites.end()) return false;
        const auto& s = *it->second;
        if (s.op != ManagedOp::StoreIndirect || s.count != 2 ||
            s.result.kind != Kind::Void || s.binding.service ||
            s.binding.value.type != elem) {
            return false;
        }
    }
    return true;
    } catch (const Failure&) {
        return false;
    }
}

}  // namespace novaclr::prepare
