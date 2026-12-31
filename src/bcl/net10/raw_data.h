#ifndef NOVACLR_BCL_NET10_RAW_DATA_H
#define NOVACLR_BCL_NET10_RAW_DATA_H

#include "intrinsic_call.h"
#include "service_catalog.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <set>

namespace novaclr::bcl::net10 {
namespace raw_data {

using Id = std::uint32_t;
using il::Code;
using ir::Kind;
using ir::ManagedBinding;
using ir::ManagedOp;
using ir::ValueType;
using types::Definition;
using types::InstantiationTable;

struct Path {
    Id cast = 0, field = 0, view = 0, address = 0;
};

// Identify a complete representation projection, independent of the
// wrapper name. A RawData reference can only feed this one field address.
inline Path describe(const types::BindingScope& scope, Definition def, Id* remaining = nullptr) {
    if (def.image != scope.core_library() || !scope.is_framework(def.image)) return {};
    const auto& image = scope.image(def.image);
    const auto method = image.method(def.token);
    constexpr std::uint8_t signature[] = {0, 1, 0x10, 5, 0x1c};
    if (!(method.flags & 0x10) || !method.rva || method.signature.size != sizeof(signature) ||
        std::memcmp(method.signature.data, signature, sizeof(signature))) return {};
    const auto body = image.body(def.token);
    if (body.has_eh || body.local_signature || body.il.size > 4 + 5 + 5 + 1) return {};
    if (remaining) intrinsic_call::reserve_scans(def, unknown_offset, body.il.size, *remaining);
    const auto code = il::decode(body.il);
    if (code.size() != 4 || code[0].code != Code::Ldarg || code[0].operand ||
        code[1].code != Code::Call || (code[1].operand >> 24) != 0x2b ||
        code[2].code != Code::Ldflda || (code[2].operand >> 24) != 4 || code[3].code != Code::Ret) return {};
    for (const auto& ins : code) if (!ins.prefixes.empty()) return {};
    const auto& tables = image.tables();
    const auto target = tables.column(code[1].operand, 0);
    if (target & 1u) return {};
    const Definition cast{def.image, 0x06000000u | (target >> 1)};
    if (!matches_array_projection(scope, cast, Service::ArrayRawView) ||
        !intrinsic_call::throwing_placeholder(scope, cast) ||
        !matches_array_projection(scope, {def.image, code[2].operand}, Service::RawObjectData)) return {};
    const auto args = metadata::parse_signature(tables.blob(tables.column(code[1].operand, 1)),
                                                metadata::SignatureKind::MethodSpec);
    if (args.type_arguments.size() != 1) return {};
    const auto& raw = args.type_arguments.front();
    if (raw.element != 0x12 || raw.pinned || !raw.modifiers.empty() || !raw.children.empty() ||
        scope.type(def.image, raw.token) != scope.find_type(def.image, "System.Runtime.CompilerServices",
                                                          "RawData")) return {};
    return {code[1].operand, code[2].operand, code[1].il_offset, code[2].il_offset};
}

struct Proof {
    Path path;
    ManagedBinding cast, field;

    static Proof prove(InstantiationTable& table, Id caller, bool entry, Id& remaining) {
        if (entry) return {};
        Proof proof;
        const auto& method = table.method(caller);
        proof.path = describe(table.scope(), method.definition, &remaining);
        if (!proof.path.cast) return {};
        const auto object = table.primitive(0x1c), byte = table.primitive(5);
        proof.cast.symbol = table.bind_method(caller, proof.path.cast);
        proof.field.symbol = table.bind_field(caller, proof.path.field);
        const auto& cast = table.method(proof.cast.symbol);
        const auto& field = table.field(proof.field.symbol);
        if (method.parameters.size() != 1 || method.parameters.front() != object ||
            method.result != table.byref(byte) || cast.parameters != method.parameters ||
            cast.arguments.size() != 1 || cast.result != cast.arguments.front() ||
            field.owner != cast.result || field.value != byte || (field.flags & 0x10)) return {};
        const ValueType root{Kind::Ref, object};
        proof.cast.parameters = {root};
        proof.cast.value = root;
        proof.cast.service = static_cast<Id>(Service::RawObjectView);
        proof.field.owner = root;
        proof.field.value = {Kind::I32, byte};
        proof.field.service = static_cast<Id>(Service::RawObjectData);
        return proof;
    }

    std::optional<ManagedBinding> binding(ManagedOp op, Id token, Id offset) const {
        if (path.cast && op == ManagedOp::Call && offset == path.view && token == path.cast) return cast;
        if (path.field && op == ManagedOp::FieldAddress && offset == path.address && token == path.field) {
            return field;
        }
        return std::nullopt;
    }

    bool preserves(const ManagedBinding& binding, Id offset) const {
        return path.cast && path.view == offset && binding == cast;
    }

    void lower(ir::CheckedMethod& checked) const {
        if (!path.cast) return;
        bool seen_cast = false, seen_field = false;
        const auto incomplete = [&] {
            throw Failure{Error::Unsupported, "Invalid raw data chain", unknown_offset, path.view};
        };
        Id slot = 0;
        for (auto& site : checked.sites) {
            if (site.il_offset == path.view) {
                if (seen_cast || site.op != ManagedOp::Call || !(site.binding == cast) ||
                    site.count != 1 || site.source != site.destination || !(site.result == cast.value)) incomplete();
                seen_cast = true;
                slot = site.source;
            } else if (site.il_offset == path.address) {
                if (!seen_cast || seen_field || site.op != ManagedOp::FieldAddress ||
                    !(site.binding == field) || site.count != 1 || site.source != slot ||
                    site.destination != slot || !(site.result == ValueType{Kind::ByRef, field.value.type})) incomplete();
                seen_field = true;
                site.op = ManagedOp::Call;
                site.binding.owner = {};
                site.binding.parameters = {cast.value};
                site.binding.value = site.result;
            }
        }
        if (!seen_cast || !seen_field) {
            throw Failure{Error::Unsupported, "Incomplete raw data projection", unknown_offset, path.view};
        }
    }
};

// The local must have a single writer fed directly by the verified field
// projection. No entry can skip the producer or substitute another input.
inline bool local_source(const types::BindingScope& scope, Definition def,
                         const std::vector<il::Decoded>& code, std::size_t at,
                         std::size_t protected_tail = 1) {
    if (!at || at + protected_tail >= code.size() ||
        code[at - 1].code != Code::Ldloc || !code[at - 1].prefixes.empty()) return false;
    const auto local = code[at - 1].operand;
    Id stored = unknown_offset;
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto& ins = code[i];
        if (ins.operand != local) continue;
        if (ins.code == Code::Ldloca) return false;
        if (ins.code != Code::Stloc) continue;
        if (!i || i >= at || stored != unknown_offset || !ins.prefixes.empty()) return false;
        const auto& producer = code[i - 1];
        if (producer.code != Code::Call || !producer.prefixes.empty() || (producer.operand >> 24) != 6 ||
            !describe(scope, {def.image, producer.operand}).cast) return false;
        stored = ins.il_offset;
    }
    if (stored == unknown_offset) return false;
    for (const auto& ins : code) {
        const auto substitutes = [&](Id target) {
            if (target == stored || (ins.il_offset < stored && target > stored)) return true;
            for (std::size_t d = 0; d <= protected_tail; ++d) {
                if (target == code[at + d].il_offset) return true;
            }
            return false;
        };
        if (((ins.code >= Code::Br && ins.code <= Code::BltUn) || ins.code == Code::Leave) &&
            substitutes(ins.operand)) return false;
        for (const auto target : ins.targets) if (substitutes(target)) return false;
    }
    return true;
}

inline Code expected_ldind(std::uint8_t element) noexcept {
    switch (element) {
    case 0x02: case 0x05: return Code::LdindU1;
    case 0x04: return Code::LdindI1;
    case 0x06: return Code::LdindI2;
    case 0x03: case 0x07: return Code::LdindU2;
    case 0x08: return Code::LdindI4;
    case 0x09: return Code::LdindU4;
    case 0x0a: case 0x0b: return Code::LdindI8;
    case 0x0c: return Code::LdindR4;
    case 0x0d: return Code::LdindR8;
    case 0x18: case 0x19: return Code::LdindI;
    default: return Code::Nop;
    }
}

inline const char* primitive_type_name(std::uint8_t element) noexcept {
    switch (element) {
    case 0x02: return "Boolean";
    case 0x03: return "Char";
    case 0x04: return "SByte";
    case 0x05: return "Byte";
    case 0x06: return "Int16";
    case 0x07: return "UInt16";
    case 0x08: return "Int32";
    case 0x09: return "UInt32";
    case 0x0a: return "Int64";
    case 0x0b: return "UInt64";
    case 0x0c: return "Single";
    case 0x0d: return "Double";
    case 0x18: return "IntPtr";
    case 0x19: return "UIntPtr";
    default: return nullptr;
    }
}

inline bool closed_fixed_primitive(const InstantiationTable& table, Id type_id, std::uint8_t& elem) {
    if (!type_id) return false;
    const auto& t = table.type(type_id);
    if (t.open_definition || !t.arguments.empty() || expected_ldind(t.element) == Code::Nop) return false;
    elem = t.element;
    return true;
}

inline bool single_block(const ir::CheckedMethod& method, Id index, Id count) {
    const auto& blocks = method.blocks;
    const auto after = std::upper_bound(blocks.begin(), blocks.end(), index,
        [](Id i, const ir::Block& block) { return i < block.first; });
    if (after == blocks.begin()) return false;
    const auto& block = *(after - 1);
    return block.count >= count && index - block.first <= block.count - count;
}

inline bool readonly_primitive_instance_method(const InstantiationTable& table, const il::Decoded& ins,
                                               Id elem_type, std::uint8_t elem_code, bool has_value_arg,
                                               Id* remaining) {
    if (ins.code != Code::Call || !ins.prefixes.empty() || (ins.operand >> 24) != 6u) return false;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) return false;
    const char* prim_name = primitive_type_name(elem_code);
    if (!prim_name) return false;
    std::uint8_t check_code = 0;
    if (!closed_fixed_primitive(table, elem_type, check_code) || check_code != elem_code) return false;
    const auto owner_def = scope.find_type(*core, "System", prim_name);
    if (owner_def.image != *core || !owner_def.token) return false;
    const auto& image = scope.image(*core);
    const Definition def{*core, ins.operand};
    const auto info = image.method(def.token);
    if (!info.rva || (info.flags & 0x410u) || (info.impl_flags & 0x1007u) ||
        info.owner != owner_def.token) return false;
    if (has_value_arg) {
        const std::uint8_t sig[] = {0x20, 0x01, 0x08, elem_code};
        if (info.signature.size != sizeof(sig) ||
            std::memcmp(info.signature.data, sig, sizeof(sig)) != 0) return false;
    } else {
        const std::uint8_t sig[] = {0x20, 0x00, 0x08};
        if (info.signature.size != sizeof(sig) ||
            std::memcmp(info.signature.data, sig, sizeof(sig)) != 0) return false;
    }
    const auto body = image.body(def.token);
    if (body.has_eh || body.local_signature || !body.il.size || body.il.size > 64u) return false;
    if (remaining) intrinsic_call::reserve_scans(def, unknown_offset, body.il.size, *remaining);
    const auto body_code = il::decode(body.il);
    std::set<Id> targets;
    for (const auto& bi : body_code) {
        if ((bi.code >= Code::Br && bi.code <= Code::BltUn) || bi.code == Code::Leave) {
            targets.insert(bi.operand);
        } else if (bi.code == Code::Switch) {
            targets.insert(bi.targets.begin(), bi.targets.end());
        }
    }
    const auto ldind = expected_ldind(elem_code);
    for (std::size_t k = 0; k < body_code.size(); ++k) {
        const auto& bi = body_code[k];
        if (!bi.prefixes.empty()) return false;
        switch (bi.code) {
        case Code::StindRef: case Code::StindI1: case Code::StindI2: case Code::StindI4:
        case Code::StindI8: case Code::StindR4: case Code::StindR8: case Code::StindI:
        case Code::Stobj: case Code::Cpobj: case Code::Initobj:
        case Code::Stfld: case Code::Stsfld:
        case Code::StelemI: case Code::StelemI1: case Code::StelemI2: case Code::StelemI4:
        case Code::StelemI8: case Code::StelemR4: case Code::StelemR8: case Code::StelemRef:
        case Code::Stelem: case Code::Cpblk: case Code::Initblk:
        case Code::Jmp: case Code::Callvirt: case Code::Calli: case Code::Newobj:
        case Code::Ldftn: case Code::Ldvirtftn: case Code::Localloc:
            return false;
        case Code::Starg:
        case Code::Ldarga:
            if (bi.operand == 0) return false;
            break;
        case Code::Ldarg:
            if (bi.operand == 0) {
                if (k + 1 >= body_code.size() || targets.count(body_code[k + 1].il_offset) ||
                    !body_code[k + 1].prefixes.empty()) return false;
                const auto& next = body_code[k + 1];
                if (next.code == ldind) {
                    ++k;
                } else if (next.code == Code::Ldfld && (next.operand >> 24) == 4u) {
                    const auto& tables = image.tables();
                    const auto f_row = next.operand & 0x00ffffffu;
                    const auto t_row = owner_def.token & 0x00ffffffu;
                    const auto f_start = tables.column(owner_def.token, 4);
                    const auto f_end = t_row < tables.rows(2) ? tables.column(owner_def.token + 1u, 4)
                                                              : tables.rows(4) + 1u;
                    const auto fsig_bytes = tables.blob(tables.column(next.operand, 2));
                    const std::uint8_t fsig[] = {0x06, elem_code};
                    if (f_row < f_start || f_row >= f_end || fsig_bytes.size != sizeof(fsig) ||
                        std::memcmp(fsig_bytes.data, fsig, sizeof(fsig)) != 0) return false;
                    ++k;
                } else {
                    return false;
                }
            }
            break;
        default:
            break;
        }
    }
    return true;
}

inline bool integer_view(const InstantiationTable& table, Id caller, const ManagedBinding& b, Id offset,
                         Id* remaining = nullptr) {
    const auto& scope = table.scope();
    const auto& method = table.method(caller);
    const auto source = method.definition;
    if (source.image != scope.core_library() || !scope.is_framework(source.image) ||
        !intrinsic_call::static_call(b) || b.parameters.size() != 1 || b.value.kind != Kind::ByRef ||
        !b.value.type || b.value.readonly_byref ||
        table.type(method.owner).definition != scope.find_type(source.image, "System", "Enum")) return false;
    const auto from = b.parameters.front().type;
    if (!from || !(b.parameters.front() == ValueType{Kind::ByRef, from}) ||
        table.type(from).element != 5) return false;
    std::uint8_t to = 0;
    if (!closed_fixed_primitive(table, b.value.type, to)) return false;
    const auto& callee = table.method(b.symbol);
    if (callee.arguments.size() != 2 || callee.arguments[0] != from || callee.arguments[1] != b.value.type ||
        classify_service(scope, callee.definition, {Service::ReinterpretByRef}) != Service::ReinterpretByRef ||
        !intrinsic_call::throwing_placeholder(scope, callee.definition)) return false;
    const auto body = scope.image(source.image).body(source.token);
    if (body.has_eh || !body.local_signature) return false;
    if (remaining) intrinsic_call::reserve_scans(source, offset, body.il.size, *remaining);
    const auto code = il::decode(body.il);
    const auto ldind = expected_ldind(to);
    for (std::size_t i = 1; i + 1 < code.size(); ++i) {
        if (code[i].il_offset != offset) continue;
        if (!intrinsic_call::method_spec(table, caller, code[i], b.symbol)) return false;
        if (code[i + 1].code == ldind && code[i + 1].prefixes.empty() &&
            local_source(scope, source, code, i, 1)) return true;
        if (readonly_primitive_instance_method(table, code[i + 1], b.value.type, to, false, remaining) &&
            local_source(scope, source, code, i, 1)) return true;
        if (i + 4 < code.size() && code[i + 1].code == Code::Ldloc && code[i + 1].prefixes.empty() &&
            intrinsic_call::method_spec(table, caller, code[i + 2], b.symbol) &&
            code[i + 3].code == ldind && code[i + 3].prefixes.empty() &&
            readonly_primitive_instance_method(table, code[i + 4], b.value.type, to, true, remaining) &&
            local_source(scope, source, code, i, 4) &&
            local_source(scope, source, code, i + 2, 2)) return true;
        return false;
    }
    return false;
}

inline bool matches_ldobj_or_ldind(const InstantiationTable& table, Id caller, const il::Decoded& ins,
                                   Id elem_type, std::uint8_t elem_code) {
    if (!ins.prefixes.empty()) return false;
    if (ins.code == expected_ldind(elem_code)) return true;
    if (ins.code != Code::Ldobj) return false;
    const auto& source = table.method(caller);
    const auto image = source.definition.image;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core) return false;
    const auto tag = ins.operand >> 24;
    if (tag == 0x1bu) {
        const auto& tables = scope.image(image).tables();
        const auto rid = ins.operand & 0x00ffffffu;
        if (!rid || rid > tables.rows(0x1b)) return false;
        const auto sig = metadata::parse_signature(tables.blob(tables.column(ins.operand, 0)),
                                                   metadata::SignatureKind::TypeSpec);
        if (elem_type) {
            return intrinsic_call::argument(table, source, sig.return_type, elem_type);
        }
        return !sig.return_type.pinned && sig.return_type.modifiers.empty() &&
               sig.return_type.children.empty() && sig.return_type.element == elem_code;
    }
    if (tag == 0x01u || tag == 0x02u) {
        const char* name = primitive_type_name(elem_code);
        return name && scope.type(image, ins.operand) == scope.find_type(*core, "System", name);
    }
    return false;
}

inline bool boxed_primitive_read(const InstantiationTable& table, Id caller, const ManagedBinding& b,
                                 Id offset, bool is_view, Id* remaining = nullptr) {
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto& method = table.method(caller);
    const auto source = method.definition;
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        !intrinsic_call::static_call(b) || b.parameters.size() != 1 ||
        b.value.kind != Kind::ByRef || !b.value.type || b.value.readonly_byref) return false;
    const auto& param = b.parameters.front();
    std::uint8_t elem_code = 0;
    Id elem_type = 0;
    if (!is_view) {
        if (param.kind != Kind::Ref || !param.type || table.type(param.type).element != 0x1cu ||
            table.type(b.value.type).element != 0x05u) return false;
    } else {
        if (param.kind != Kind::ByRef || param.readonly_byref || !param.type ||
            table.type(param.type).element != 0x05u ||
            !closed_fixed_primitive(table, b.value.type, elem_code)) return false;
        elem_type = b.value.type;
    }
    const auto& image = scope.image(*core);
    const auto body = image.body(source.token);
    if (body.has_eh || !body.il.size) return false;
    if (remaining) intrinsic_call::reserve_scans(source, offset, body.il.size, *remaining);
    const auto code = il::decode(body.il);
    std::set<Id> targets;
    for (const auto& ins : code) {
        if ((ins.code >= Code::Br && ins.code <= Code::BltUn) || ins.code == Code::Leave) {
            targets.insert(ins.operand);
        } else if (ins.code == Code::Switch) {
            targets.insert(ins.targets.begin(), ins.targets.end());
        }
    }
    const auto& tables = image.tables();
    for (std::size_t idx = 0; idx + 2 < code.size(); ++idx) {
        const auto match_offset = is_view ? code[idx + 1].il_offset : code[idx].il_offset;
        if (match_offset != offset) continue;
        if (targets.count(code[idx + 1].il_offset) || targets.count(code[idx + 2].il_offset)) return false;
        const auto& ins0 = code[idx];
        const auto& ins1 = code[idx + 1];
        const auto& ins2 = code[idx + 2];
        if (ins0.code != Code::Call || !ins0.prefixes.empty() || (ins0.operand >> 24) != 6u ||
            !describe(scope, {*core, ins0.operand}, remaining).cast) return false;
        if (ins1.code != Code::Call || !ins1.prefixes.empty() || (ins1.operand >> 24) != 0x2bu) return false;
        if (!is_view) {
            const auto& sym = table.method(b.symbol);
            if (!sym.arguments.empty() || sym.definition != Definition{*core, ins0.operand}) return false;
            const auto spec_rid = ins1.operand & 0x00ffffffu;
            if (!spec_rid || spec_rid > tables.rows(0x2b)) return false;
            const auto base = tables.column(ins1.operand, 0);
            const auto member = ((base & 1u) ? 0x0a000000u : 0x06000000u) | (base >> 1);
            if ((base & 1u) && (tables.column(member, 0) & 7u) > 1u) return false;
            const auto view_def = scope.method(*core, member);
            if (classify_service(scope, view_def, {Service::ReinterpretByRef}) != Service::ReinterpretByRef ||
                !intrinsic_call::throwing_placeholder(scope, view_def)) return false;
            const auto spec = metadata::parse_signature(tables.blob(tables.column(ins1.operand, 1)),
                                                        metadata::SignatureKind::MethodSpec);
            if (spec.type_arguments.size() != 2) return false;
            const auto& a0 = spec.type_arguments[0];
            const auto& a1 = spec.type_arguments[1];
            if (a0.element != 0x05u || a0.pinned || !a0.modifiers.empty() || !a0.children.empty() ||
                a1.pinned || !a1.modifiers.empty() || !a1.children.empty()) return false;
            if (a1.element == 0x13u || a1.element == 0x1eu) {
                const auto& args = a1.element == 0x13u ? table.type(method.owner).arguments : method.arguments;
                if (a1.index >= args.size() || !closed_fixed_primitive(table, args[a1.index], elem_code)) {
                    return false;
                }
                elem_type = args[a1.index];
            } else if (expected_ldind(a1.element) != Code::Nop) {
                elem_code = a1.element;
            } else {
                return false;
            }
        } else {
            if (!intrinsic_call::method_spec(table, caller, ins1, b.symbol)) return false;
            const auto& callee = table.method(b.symbol);
            if (callee.arguments.size() != 2 || callee.arguments[0] != param.type ||
                callee.arguments[1] != b.value.type ||
                classify_service(scope, callee.definition, {Service::ReinterpretByRef}) != Service::ReinterpretByRef ||
                !intrinsic_call::throwing_placeholder(scope, callee.definition)) return false;
        }
        return matches_ldobj_or_ldind(table, caller, ins2, elem_type, elem_code);
    }
    return false;
}

inline bool valid_boxed_primitive_site_impl(const InstantiationTable& table, Id caller,
                                            const ir::ManagedSite& site,
                                            const ir::CheckedMethod* checked = nullptr) {
    const auto& b = site.binding;
    const auto service = static_cast<Service>(b.service);
    const bool is_view = service == Service::BoxedPrimitiveView;
    if (!is_view && service != Service::BoxedPrimitiveData) return false;
    if (!intrinsic_call::static_call(b) || site.op != ManagedOp::Call || site.count != 1 ||
        site.source != site.destination || b.parameters.size() != 1 || !(site.result == b.value)) {
        return false;
    }
    bool live = false;
    for (const auto& root : site.roots) {
        if (root.slot > site.source) return false;
        if (root.slot != site.source) continue;
        if (live) return false;
        if (!is_view) {
            if (root.value.kind != Kind::Ref || root.value.readonly_byref) return false;
        } else if (!(root.value == b.parameters.front())) {
            return false;
        }
        live = true;
    }
    if (!live || !boxed_primitive_read(table, caller, b, site.il_offset, is_view)) return false;
    if (!checked) return true;
    Id pos = unknown_offset;
    for (Id i = 0; i < checked->instructions.size(); ++i) {
        const auto& ins = checked->instructions[i];
        if (ins.op != ir::Op::Managed || ins.il_offset != site.il_offset) continue;
        if (ins.y >= checked->sites.size()) return false;
        const auto& s = checked->sites[ins.y];
        if (s.op == site.op && s.binding == site.binding && s.source == site.source &&
            s.destination == site.destination && s.count == site.count && s.result == site.result) {
            if (pos != unknown_offset) return false;
            pos = i;
        }
    }
    if (pos == unknown_offset || (is_view && pos == 0)) return false;
    const Id base = is_view ? pos - 1u : pos;
    if (base + 2u >= checked->instructions.size() || !single_block(*checked, base, 3u)) return false;
    const auto site_at = [&](Id idx) -> const ir::ManagedSite* {
        const auto& ins = checked->instructions[idx];
        if (ins.op != ir::Op::Managed || ins.y >= checked->sites.size()) return nullptr;
        const auto& s = checked->sites[ins.y];
        return s.il_offset == ins.il_offset && s.source == ins.x && s.count == ins.z ? &s : nullptr;
    };
    const auto* s0 = site_at(base);
    const auto* s1 = site_at(base + 1u);
    const auto* s2 = site_at(base + 2u);
    if (!s0 || !s1 || !s2) return false;
    return s0->op == ManagedOp::Call &&
           s0->binding.service == static_cast<Id>(Service::BoxedPrimitiveData) &&
           s0->count == 1 && s0->source == site.source && s0->destination == site.source &&
           s1->op == ManagedOp::Call &&
           s1->binding.service == static_cast<Id>(Service::BoxedPrimitiveView) &&
           s1->count == 1 && s1->source == site.source && s1->destination == site.source &&
           s1->il_offset == s0->il_offset + 5u &&
           s2->op == ManagedOp::LoadIndirect && !s2->binding.service &&
           s2->count == 1 && s2->source == site.source &&
           s2->result.type == s1->result.type &&
           s2->result.kind != Kind::ByRef && s2->result.kind != Kind::Void &&
           s2->il_offset == s1->il_offset + 5u;
}


// If the candidate comes from a formal object, require the success edge
// of a complete, original GetType comparison against this enum receiver.
inline bool same_type_guard(const types::BindingScope& scope, Id image,
                            const std::vector<il::Decoded>& code, std::size_t use, Id arg) {
    const auto query = [&](std::size_t at, Service service) {
        const auto& ins = code[at];
        if ((ins.code != Code::Call && ins.code != Code::Callvirt) || !ins.prefixes.empty() ||
            (ins.operand >> 24) != 6) return false;
        return classify_service(scope, {image, ins.operand}, {service}) == service;
    };
    for (std::size_t first = 0; first + 7 <= use; ++first) {
        const auto& branch = code[first + 5];
        if (code[first].code != Code::Ldarg || code[first].operand ||
            code[first + 2].code != Code::Ldarg || code[first + 2].operand != arg ||
            branch.code != Code::Brfalse || branch.operand > code[use].il_offset ||
            !query(first + 1, Service::ObjectGetType) || !query(first + 3, Service::ObjectGetType) ||
            !query(first + 4, Service::TypeInequality)) continue;
        bool prefixed = false;
        for (std::size_t j = first; j < first + 6; ++j) {
            if (!code[j].prefixes.empty()) {
                prefixed = true;
                break;
            }
        }
        if (prefixed) continue;
        std::size_t t_idx = 0;
        for (std::size_t j = first + 7; j <= use; ++j) {
            if (code[j].il_offset == branch.operand) {
                t_idx = j;
                break;
            }
        }
        if (!t_idx) continue;
        const auto& term = code[t_idx - 1];
        if (!term.prefixes.empty() || (term.code != Code::Ret && term.code != Code::Throw)) continue;
        bool escapes = false;
        for (std::size_t j = first + 6; j < t_idx; ++j) {
            const auto& ins = code[j];
            if (((ins.code >= Code::Br && ins.code <= Code::BltUn) || ins.code == Code::Leave) &&
                ins.operand >= branch.operand) {
                escapes = true;
                break;
            }
            for (const auto target : ins.targets) {
                if (target >= branch.operand) {
                    escapes = true;
                    break;
                }
            }
            if (escapes) break;
        }
        if (escapes) continue;
        bool bypassed = false;
        for (const auto& ins : code) {
            if (ins.il_offset == branch.il_offset) continue;
            if (((ins.code >= Code::Br && ins.code <= Code::BltUn) || ins.code == Code::Leave) &&
                ins.operand > code[first].il_offset && ins.operand <= code[use].il_offset) {
                bypassed = true;
                break;
            }
            for (const auto target : ins.targets) {
                if (target > code[first].il_offset && target <= code[use].il_offset) {
                    bypassed = true;
                    break;
                }
            }
            if (bypassed) break;
        }
        if (!bypassed) return true;
    }
    return false;
}

inline bool enum_source(const InstantiationTable& table, Id caller, const ir::ManagedSite& site, Id& remaining) {
    const auto& method = table.method(caller);
    const auto& scope = table.scope();
    const auto def = method.definition;
    if (def.image != scope.core_library() || !scope.is_framework(def.image) ||
        (method.flags & 0x10) || table.type(method.owner).definition != scope.find_type(def.image, "System", "Enum") ||
        site.op != ManagedOp::Call || site.count != 1 || !(site.result == site.binding.value) ||
        !intrinsic_call::static_call(site.binding)) return false;
    const auto body = scope.image(def.image).body(def.token);
    if (body.has_eh) return false;
    intrinsic_call::reserve_scans(def, site.il_offset, body.il.size, remaining);
    const auto code = il::decode(body.il);
    std::size_t at = 0;
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto& ins = code[i];
        if (ins.il_offset == site.il_offset) at = i;
        if (ins.code == Code::Starg || ins.code == Code::Ldarga ||
            ((ins.code >= Code::Br && ins.code <= Code::BltUn) && ins.operand == site.il_offset)) return false;
        for (const auto target : ins.targets) if (target == site.il_offset) return false;
    }
    if (!at || code[at].code != Code::Call || !code[at].prefixes.empty() ||
        code[at].operand != table.method(site.binding.symbol).definition.token ||
        code[at - 1].code != Code::Ldarg || !code[at - 1].prefixes.empty()) return false;
    const auto arg = code[at - 1].operand;
    if (arg > method.parameters.size()) return false;
    const auto type = !arg ? method.owner : method.parameters[arg - 1];
    if (type != method.owner &&
        (table.type(type).element != 0x1c || !same_type_guard(scope, def.image, code, at - 1, arg))) return false;
    bool rooted = false;
    for (const auto& root : site.roots) {
        if (root.slot != site.source) continue;
        if (rooted || !(root.value == ValueType{Kind::Ref, type})) return false;
        rooted = true;
    }
    return rooted;
}

inline void require_use(const InstantiationTable& table, Id caller,
                        const ir::ManagedSite& site, Id& remaining) {
    const auto& b = site.binding;
    if (b.service || !b.symbol || b.value.kind != Kind::ByRef || !b.value.type ||
        table.type(b.value.type).element != 5 || b.parameters.size() != 1 ||
        b.parameters.front().kind != Kind::Ref ||
        !describe(table.scope(), table.method(b.symbol).definition, &remaining).cast) return;
    if (enum_source(table, caller, site, remaining)) return;
    const auto def = table.method(caller).definition;
    throw Failure{Error::Unsupported, "Unproven enum data source",
                  unknown_offset, site.il_offset, def.token, 0, def.image};
}

}  // namespace raw_data

inline bool bind_enum_read(const types::InstantiationTable& table, types::MethodId caller,
                           ir::ManagedBinding& binding, std::uint32_t offset, std::uint32_t& remaining) {
    if (!raw_data::integer_view(table, caller, binding, offset, &remaining)) return false;
    binding.service = static_cast<std::uint32_t>(Service::EnumIntegerView);
    return true;
}

inline bool bind_boxed_primitive_read(const types::InstantiationTable& table, types::MethodId caller,
                                      ir::ManagedBinding& binding, std::uint32_t offset,
                                      std::uint32_t& remaining) {
    if (raw_data::boxed_primitive_read(table, caller, binding, offset, false, &remaining)) {
        binding.service = static_cast<std::uint32_t>(Service::BoxedPrimitiveData);
        return true;
    }
    if (raw_data::boxed_primitive_read(table, caller, binding, offset, true, &remaining)) {
        binding.service = static_cast<std::uint32_t>(Service::BoxedPrimitiveView);
        return true;
    }
    return false;
}

inline bool raw_data_site(const types::InstantiationTable& table, types::MethodId caller,
                          const ir::ManagedSite& site) {
    using namespace raw_data;
    const auto& b = site.binding;
    const auto service = static_cast<Service>(b.service);
    if (!intrinsic_call::static_call(b) || site.op != ManagedOp::Call || site.count != 1 ||
        site.source != site.destination || b.parameters.size() != 1 || !(site.result == b.value)) return false;
    const auto input = b.parameters.front();
    bool live = false;
    for (const auto& root : site.roots) {
        if (root.slot > site.source) return false;
        if (root.slot != site.source) continue;
        if (live || !(root.value == input)) return false;
        live = true;
    }
    if (!live) return false;
    if (service == Service::EnumIntegerView) {
        return site.input_facts.size() == 1 && integer_view(table, caller, b, site.il_offset);
    }
    if (service != Service::RawObjectData && service != Service::RawObjectView) return false;
    const auto& method = table.method(caller);
    const auto path = describe(table.scope(), method.definition);
    if (!path.cast || method.parameters.size() != 1 || site.source != method.parameters.size() ||
        site.roots.size() != 2 || site.roots.front().slot != 0 || !(site.roots.front().value == input) ||
        !(input == ValueType{Kind::Ref, method.parameters.front()})) return false;
    if (service == Service::RawObjectView) {
        return site.il_offset == path.view && site.input_facts.size() == 1 && b.value == input &&
               intrinsic_call::call_operand(table, caller, path.view, b.symbol) == path.cast;
    }
    const auto& field = table.field(b.symbol);
    return site.il_offset == path.address && field.definition.image == method.definition.image &&
           field.definition.token == path.field && table.type(field.value).element == 5 &&
           b.value == ValueType{Kind::ByRef, field.value};
}

}  // namespace novaclr::bcl::net10

#endif

