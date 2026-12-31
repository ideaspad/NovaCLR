#include "stack_struct_view.h"

#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "types/assignability.h"
#include "types/layout_table.h"
#include "types/pinned_local.h"
#include "types/signature_modifiers.h"

#include <algorithm>
#include <deque>
#include <limits>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace novaclr::prepare {
namespace {

using Index = std::uint32_t;
using il::Code;
using ir::Kind;
using ir::ManagedBinding;
using ir::ManagedOp;
using ir::ValueType;
using types::Definition;
using types::FieldId;
using types::InstantiationTable;
using types::LayoutTable;
using types::MethodId;
using types::TypeId;

constexpr std::size_t max_origins = 32;
constexpr std::size_t max_tail_depth = 8;
constexpr unsigned max_sig_depth = 8;
constexpr unsigned max_helper_depth = 4;

void charge(Index& remaining, std::uint64_t amount) {
    if (amount > remaining) {
        throw Failure{Error::LimitExceeded, "Stack struct view analysis work limit exceeded"};
    }
    remaining -= static_cast<Index>(amount);
}

bool is_fixed_primitive(std::uint8_t element) noexcept {
    return element >= 2 && element <= 13;
}

bool is_fixed_integer(std::uint8_t element) noexcept {
    return element >= 2 && element <= 11;
}

std::uint8_t normalized_integer(std::uint8_t element) noexcept {
    return element == 2 ? 5 : element == 3 ? 7 : element;
}

bool compatible_indirect_access(std::uint8_t storage_elem, std::uint8_t access_elem) noexcept {
    if (access_elem == 12 || access_elem == 13) {
        return storage_elem == access_elem;
    }
    if (!is_fixed_integer(storage_elem) || !is_fixed_integer(access_elem)) return false;
    return (normalized_integer(storage_elem) & ~1u) == (normalized_integer(access_elem) & ~1u);
}

ValueType describe_type(const InstantiationTable& table, TypeId id) {
    const auto elem = table.type(id).element;
    if (elem == 1) return {Kind::Void, 0};
    if (elem >= 2 && elem <= 9) return {Kind::I32, id};
    if (elem == 10 || elem == 11) return {Kind::I64, id};
    if (elem == 12) return {Kind::F32, id};
    if (elem == 13) return {Kind::F64, id};
    if (elem == 0x18 || elem == 0x19) return {Kind::NativeInt, id};
    if (elem == 14 || elem == 0x1c || elem == 0x1d) return {Kind::Ref, id};
    if (elem == 0x10) {
        const auto& t = table.type(id);
        return t.arguments.size() == 1 ? ValueType{Kind::ByRef, t.arguments.front()} : ValueType{};
    }
    if (!elem) {
        if (table.is_value_type(id)) {
            if (const auto under = types::enum_underlying_element(table, id)) {
                if (under >= 2 && under <= 9) return {Kind::I32, id};
                if (under == 10 || under == 11) return {Kind::I64, id};
                return {};
            }
            return {Kind::Value, id};
        }
        return {Kind::Ref, id};
    }
    return {};
}

TypeId close_ordinary_local(InstantiationTable& table, MethodId caller,
                            const metadata::TypeSignature& sig, unsigned depth = 0) {
    if (depth > max_sig_depth || sig.pinned) return 0;
    const auto& method = table.method(caller);
    const auto& scope = table.scope();
    if (!types::check_executable_modifiers(scope, method.definition.image, sig,
                                           types::ModifierContext::Nested)) {
        return 0;
    }
    const auto elem = sig.element;
    if ((elem >= 2 && elem <= 14) || elem == 0x18 || elem == 0x19 || elem == 0x1c) {
        return sig.children.empty() ? table.primitive(elem) : 0;
    }
    if ((elem == 0x11 || elem == 0x12) && sig.token && sig.children.empty()) {
        const auto tag = sig.token >> 24;
        if (tag != 1 && tag != 2) return 0;
        try {
            const auto closed = table.bind_type(caller, sig.token);
            return closed && table.is_value_type(closed) == (elem == 0x11) ? closed : 0;
        } catch (const Failure& err) {
            if (err.code == Error::InternalError || err.code == Error::LimitExceeded) throw;
            return 0;
        }
    }
    if (elem == 0x1e && sig.children.empty() && sig.index < method.arguments.size()) {
        return method.arguments[sig.index];
    }
    if (elem == 0x13 && sig.children.empty()) {
        const auto& owner_args = table.type(method.owner).arguments;
        return sig.index < owner_args.size() ? owner_args[sig.index] : 0;
    }
    if (elem == 0x1d && sig.children.size() == 1) {
        const auto inner = close_ordinary_local(table, caller, sig.children.front(), depth + 1);
        return inner ? table.szarray(inner) : 0;
    }
    if (elem == 0x10 && sig.children.size() == 1) {
        const auto inner = close_ordinary_local(table, caller, sig.children.front(), depth + 1);
        return inner ? table.byref(inner) : 0;
    }
    if (elem == 0x15 && (sig.generic_kind == 0x11 || sig.generic_kind == 0x12) &&
        sig.token && sig.children.size() == 1) {
        const auto tag = sig.token >> 24;
        if (tag != 1 && tag != 2) return 0;
        try {
            const auto proto = table.bind_type_token(caller, sig.token);
            if (!proto || !table.type(proto).open_definition) return 0;
            const auto arg = close_ordinary_local(table, caller, sig.children.front(), depth + 1);
            if (!arg) return 0;
            const auto closed = table.construct_unary(proto, arg);
            return closed && table.is_value_type(closed) == (sig.generic_kind == 0x11) ? closed : 0;
        } catch (const Failure& err) {
            if (err.code == Error::InternalError || err.code == Error::LimitExceeded) throw;
            return 0;
        }
    }
    return 0;
}

TypeId unmanaged_pointer_local_target(InstantiationTable& table, LayoutTable& layouts,
                                      MethodId caller, const metadata::TypeSignature& sig) {
    if (sig.pinned || !sig.modifiers.empty() || sig.element != 0x0f || sig.children.size() != 1) {
        return 0;
    }
    const auto& child = sig.children.front();
    if (child.pinned || !child.modifiers.empty()) return 0;
    const TypeId resolved = close_ordinary_local(table, caller, child);
    return resolved && plain_unmanaged_active_span(table, layouts, resolved) > 0 ? resolved : 0;
}

TypeId closed_unmanaged_pointer_target(InstantiationTable& table, LayoutTable& layouts, TypeId id) {
    if (!id) return 0;
    const auto& t = table.type(id);
    if (t.element != 0x0f || t.arguments.size() != 1) return 0;
    const auto pointee = t.arguments.front();
    return pointee && plain_unmanaged_active_span(table, layouts, pointee) > 0 ? pointee : 0;
}

std::uint8_t indirect_access_element(Code code, bool& is_store) noexcept {
    is_store = false;
    switch (code) {
    case Code::LdindI1: return 4;
    case Code::LdindU1: return 5;
    case Code::LdindI2: return 6;
    case Code::LdindU2: return 7;
    case Code::LdindI4: return 8;
    case Code::LdindU4: return 9;
    case Code::LdindI8: return 10;
    case Code::LdindR4: return 12;
    case Code::LdindR8: return 13;
    case Code::StindI1: is_store = true; return 4;
    case Code::StindI2: is_store = true; return 6;
    case Code::StindI4: is_store = true; return 8;
    case Code::StindI8: is_store = true; return 10;
    case Code::StindR4: is_store = true; return 12;
    case Code::StindR8: is_store = true; return 13;
    default: return 0;
    }
}

bool is_plain_value_struct(const InstantiationTable& table, TypeId type) {
    if (!type) return false;
    const auto& t = table.type(type);
    if (t.open_definition || t.element || !t.definition.token || !t.arguments.empty()) return false;
    if (!table.is_value_type(type) || types::is_byref_like(table, type)) return false;
    return types::enum_underlying_element(table, type) == 0;
}

bool is_frame_handle_type(const InstantiationTable& table, TypeId id) {
    const auto core = table.scope().core_library();
    if (!core) return false;
    const auto& t = table.type(id);
    if (t.element || !t.arguments.empty() || !t.definition.token || t.definition.image != *core) {
        return false;
    }
    const auto& rows = table.scope().image(*core).tables();
    const auto ns = rows.string(rows.column(t.definition.token, 2));
    const auto name = rows.string(rows.column(t.definition.token, 1));
    return ns == "System" && (name == "RuntimeArgumentHandle" || name == "ArgIterator");
}

std::uint32_t fixed_primitive_size(std::uint8_t element) noexcept {
    switch (element) {
    case 0x02: case 0x04: case 0x05: return 1;
    case 0x03: case 0x06: case 0x07: return 2;
    case 0x08: case 0x09: case 0x0c: return 4;
    case 0x0a: case 0x0b: case 0x0d: return 8;
    default: return 0;
    }
}

types::StorageKind fixed_primitive_storage(std::uint8_t element) noexcept {
    switch (element) {
    case 0x02: case 0x04: case 0x05: return types::StorageKind::Byte;
    case 0x03: case 0x06: case 0x07: return types::StorageKind::Int16;
    case 0x08: case 0x09: case 0x0c: return types::StorageKind::Int32;
    default: return types::StorageKind::Int64;
    }
}

bool def_has_core_attribute(const types::BindingScope& scope, Definition def,
                            std::string_view ns, std::string_view name) {
    const auto core = scope.core_library();
    if (!core || !def.token || (def.token >> 24) != 2u) return false;
    const auto attr = scope.find_type(*core, ns, name);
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
        if (tag == 2u) {
            owner = {def.image, image.method(0x06000000u | r).owner};
        } else if (tag == 3u) {
            const Index parent = tables.column(0x0a000000u | r, 0);
            const Index ptag = parent & 7u;
            const Index prow = parent >> 3;
            if (ptag == 0u) owner = scope.type(def.image, 0x02000000u | prow);
            else if (ptag == 1u) owner = scope.type(def.image, 0x01000000u | prow);
        }
        if (owner == attr) return true;
    }
    return false;
}

bool def_has_generic_params(const metadata::CliTables& tables, Index typedef_token) noexcept {
    const Index owner_coded = ((typedef_token & 0x00ffffffu) << 1) | 0u;
    const Index gp_rows = tables.rows(42);
    for (Index row = 1; row <= gp_rows; ++row) {
        if (tables.column(0x2a000000u | row, 2) == owner_coded) return true;
    }
    return false;
}

bool def_extends_value_or_enum(const types::BindingScope& scope, Definition def, bool& is_enum) {
    is_enum = false;
    const auto core = scope.core_library();
    if (!core || !def.token || (def.token >> 24) != 2u) return false;
    const auto& tables = scope.image(def.image).tables();
    const Index extends_coded = tables.column(def.token, 3);
    if (!extends_coded) return false;
    const Index tag = extends_coded & 3u;
    const Index row = extends_coded >> 2;
    if (!row || tag > 1u) return false;
    const Index ext_tok = (tag == 0u ? 0x02000000u : 0x01000000u) | row;
    const auto base = scope.type(def.image, ext_tok);
    if (base == scope.find_type(*core, "System", "Enum")) {
        is_enum = true;
        return true;
    }
    return base == scope.find_type(*core, "System", "ValueType");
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

constexpr unsigned max_plain_layout_depth = 32;

std::optional<std::pair<types::ManagedLayout, std::uint32_t>>
const_plain_struct_layout(const InstantiationTable& table, Definition def, unsigned depth) {
    if (depth > max_plain_layout_depth || !def.token || (def.token >> 24) != 2u) {
        return std::nullopt;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core) return std::nullopt;
    bool is_enum = false;
    if (!def_extends_value_or_enum(scope, def, is_enum)) return std::nullopt;
    if (def == scope.find_type(*core, "System", "ValueType") ||
        def == scope.find_type(*core, "System", "Enum") ||
        def == scope.find_type(*core, "System", "TypedReference") ||
        def == scope.find_type(*core, "System", "RuntimeArgumentHandle") ||
        def == scope.find_type(*core, "System", "ArgIterator") ||
        def_has_core_attribute(scope, def, "System.Runtime.CompilerServices", "IsByRefLikeAttribute") ||
        def_has_core_attribute(scope, def, "System.Runtime.CompilerServices", "InlineArrayAttribute")) {
        return std::nullopt;
    }

    const auto& tables = scope.image(def.image).tables();
    if (def_has_generic_params(tables, def.token)) return std::nullopt;

    const Index flags = tables.column(def.token, 0);
    if ((flags & 0x1020u) != 0u) return std::nullopt;
    const Index layout_bits = flags & 0x18u;
    if (layout_bits == 0x18u) return std::nullopt;

    const Index def_rid = def.token & 0x00ffffffu;
    Index packing = 0;
    Index declared_size = 0;
    bool found_cl = false;
    const Index cl_rows = tables.rows(15);
    for (Index r = 1; r <= cl_rows; ++r) {
        const Index cl = 0x0f000000u | r;
        if (tables.column(cl, 2) != def_rid) continue;
        if (found_cl) return std::nullopt;
        found_cl = true;
        packing = tables.column(cl, 0);
        declared_size = tables.column(cl, 1);
    }

    Index first = 0, end = 0;
    if (!field_range_for_typedef(tables, def.token, first, end)) return std::nullopt;
    const Index fl_rows = tables.rows(16);
    constexpr types::LayoutTarget fixed_target{8, 8};

    if (is_enum) {
        if (!(flags & 0x100u) || layout_bits != 0u || packing || declared_size) {
            return std::nullopt;
        }
        std::uint8_t under = 0;
        Index count = 0;
        for (Index r = first; r < end; ++r) {
            const Index ftok = 0x04000000u | r;
            const Index fflags = tables.column(ftok, 0);
            if (fflags & 0x10u) continue;
            if ((fflags & 0x750u) != 0x600u) return std::nullopt;
            for (Index lr = 1; lr <= fl_rows; ++lr) {
                if (tables.column(0x10000000u | lr, 1) == r) return std::nullopt;
            }
            const auto tree = metadata::parse_signature(tables.blob(tables.column(ftok, 2)),
                                                        metadata::SignatureKind::Field);
            const auto& sig = tree.return_type;
            if (sig.pinned || !sig.modifiers.empty() || !sig.children.empty() ||
                sig.element < 4u || sig.element > 0x0bu) {
                return std::nullopt;
            }
            ++count;
            under = sig.element;
        }
        if (count != 1u || !under) return std::nullopt;
        const auto sz = fixed_primitive_size(under);
        return std::make_pair(types::ManagedLayout::primitive(fixed_target, fixed_primitive_storage(under)), sz);
    }

    if (layout_bits != 0x08u && layout_bits != 0x10u) return std::nullopt;  // Reject LayoutRule::Auto
    const bool is_explicit = (layout_bits == 0x10u);
    if (!is_explicit && declared_size != 0u) return std::nullopt;

    std::vector<types::ManagedLayout> child_layouts;
    std::vector<std::uint32_t> child_actives;
    std::vector<std::uint32_t> explicit_offsets;
    for (Index r = first; r < end; ++r) {
        const Index ftok = 0x04000000u | r;
        const Index fflags = tables.column(ftok, 0);
        if (fflags & 0x10u) continue;
        if ((fflags & 0x150u) != 0u) return std::nullopt;
        bool found_fl = false;
        std::uint32_t foff = 0;
        for (Index lr = 1; lr <= fl_rows; ++lr) {
            const Index flt = 0x10000000u | lr;
            if (tables.column(flt, 1) != r) continue;
            if (found_fl || !is_explicit) return std::nullopt;
            found_fl = true;
            foff = tables.column(flt, 0);
        }
        if (is_explicit && !found_fl) return std::nullopt;

        const auto tree = metadata::parse_signature(tables.blob(tables.column(ftok, 2)),
                                                    metadata::SignatureKind::Field);
        const auto& sig = tree.return_type;
        if (sig.pinned || !types::check_executable_modifiers(scope, def.image, sig,
                                                             types::ModifierContext::Nested)) {
            return std::nullopt;
        }
        if (is_fixed_primitive(sig.element) && sig.children.empty()) {
            child_layouts.push_back(types::ManagedLayout::primitive(fixed_target,
                                                                    fixed_primitive_storage(sig.element)));
            child_actives.push_back(fixed_primitive_size(sig.element));
        } else if (sig.element == 0x11u && sig.token && sig.children.empty()) {
            const auto tag = sig.token >> 24;
            if (tag != 1u && tag != 2u) return std::nullopt;
            const auto fdef = scope.type(def.image, sig.token);
            auto nested = const_plain_struct_layout(table, fdef, depth + 1u);
            if (!nested) return std::nullopt;
            child_layouts.push_back(std::move(nested->first));
            child_actives.push_back(nested->second);
        } else {
            return std::nullopt;
        }
        if (is_explicit) explicit_offsets.push_back(foff);
    }
    if (child_layouts.empty()) return std::nullopt;

    std::vector<const types::ManagedLayout*> ptrs;
    ptrs.reserve(child_layouts.size());
    for (const auto& cl : child_layouts) ptrs.push_back(&cl);

    const auto layout = is_explicit
        ? types::ManagedLayout::explicit_value(fixed_target, ptrs, explicit_offsets, packing, declared_size)
        : types::ManagedLayout::aggregate(fixed_target, ptrs, types::LayoutRule::Sequential,
                                          packing, types::StorageKind::Value);
    const auto total = layout.size_bytes();
    if (layout.kind() != types::StorageKind::Value || !total ||
        layout.rule() == types::LayoutRule::Auto ||
        !layout.reference_offsets().empty() || layout.contains_functions()) {
        return std::nullopt;
    }

    std::vector<std::pair<std::uint32_t, std::uint32_t>> ranges;
    ranges.reserve(child_layouts.size());
    const auto& offs = layout.field_offsets();
    if (offs.size() != child_layouts.size()) return std::nullopt;
    for (std::size_t i = 0; i < child_layouts.size(); ++i) {
        const auto off = offs[i];
        const auto fsz = child_layouts[i].size_bytes();
        const auto ca = child_actives[i];
        if (!fsz || !ca || ca > fsz || off > total || fsz > total - off) return std::nullopt;
        ranges.emplace_back(off, off + ca);
    }
    std::sort(ranges.begin(), ranges.end());
    std::uint32_t cursor = 0;
    for (const auto& [start, stop] : ranges) {
        if (start > cursor) return std::nullopt;
        if (stop > cursor) cursor = stop;
    }
    if (!cursor || cursor > total) return std::nullopt;
    return std::make_pair(layout, cursor);
}

std::uint32_t const_plain_unmanaged_active_span(const InstantiationTable& table, TypeId type) {
    if (!type) return 0;
    try {
        const auto& t = table.type(type);
        if (t.open_definition) return 0;
        if (t.element) {
            return is_fixed_primitive(t.element) ? fixed_primitive_size(t.element) : 0;
        }
        if (!t.arguments.empty() || !t.definition.token || !table.is_value_type(type) ||
            types::is_byref_like(table, type) || is_frame_handle_type(table, type)) {
            return 0;
        }
        if (const auto under = types::enum_underlying_element(table, type)) {
            return is_fixed_integer(under) ? fixed_primitive_size(under) : 0;
        }
        const auto layout = const_plain_struct_layout(table, t.definition, 0);
        return layout ? layout->second : 0;
    } catch (const Failure&) {
        return 0;
    }
}

std::uint32_t plain_unmanaged_active_span_impl(InstantiationTable& table, LayoutTable& layouts,
                                               TypeId type, unsigned depth) {
    if (!type || depth > max_plain_layout_depth) return 0;
    const auto& t = table.type(type);
    if (t.open_definition) return 0;
    if (t.element) {
        if (!is_fixed_primitive(t.element)) return 0;
        try {
            return layouts.stack(type).layout.size_bytes();
        } catch (const Failure& err) {
            if (err.code == Error::InternalError || err.code == Error::LimitExceeded) throw;
            return 0;
        }
    }
    if (!t.arguments.empty() || !t.definition.token || !table.is_value_type(type) ||
        types::is_byref_like(table, type) || is_frame_handle_type(table, type)) {
        return 0;
    }
    if (const auto under = types::enum_underlying_element(table, type)) {
        if (!is_fixed_integer(under)) return 0;
        try {
            return layouts.stack(type).layout.size_bytes();
        } catch (const Failure& err) {
            if (err.code == Error::InternalError || err.code == Error::LimitExceeded) throw;
            return 0;
        }
    }
    try {
        if (!types::core_type_attributes(table, type, "System.Runtime.CompilerServices",
                                         "InlineArrayAttribute").empty()) {
            return 0;
        }
        const auto& sk = layouts.stack(type);
        const auto total = sk.layout.size_bytes();
        if (sk.layout.kind() != types::StorageKind::Value || !total ||
            sk.layout.rule() == types::LayoutRule::Auto ||
            !sk.layout.reference_offsets().empty() || sk.layout.contains_functions() ||
            !sk.borrow_offsets.empty()) {
            return 0;
        }
        const auto fields = table.instance_fields(type);
        if (fields.empty()) return 0;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> ranges;
        ranges.reserve(fields.size());
        for (const auto fid : fields) {
            const auto& fl = table.field(fid);
            const auto child_active = plain_unmanaged_active_span_impl(table, layouts, fl.value, depth + 1u);
            if (!child_active) return 0;
            const auto off = layouts.field_offset(fid);
            const auto fsz = layouts.stack(fl.value).layout.size_bytes();
            if (!fsz || child_active > fsz || off > total || fsz > total - off) return 0;
            ranges.emplace_back(off, off + child_active);
        }
        std::sort(ranges.begin(), ranges.end());
        std::uint32_t cursor = 0;
        for (const auto& [start, stop] : ranges) {
            if (start > cursor) return 0;
            if (stop > cursor) cursor = stop;
        }
        return (cursor > 0 && cursor <= total) ? cursor : 0;
    } catch (const Failure& err) {
        if (err.code == Error::InternalError || err.code == Error::LimitExceeded) throw;
        return 0;
    }
}

bool has_only_finally_clauses(const metadata::MethodBody& body) noexcept {
    if (!body.has_eh) return true;
    if (body.clauses.empty() || !body.il.size) return false;
    for (const auto& cl : body.clauses) {
        if (cl.flags != 2u) return false;
    }
    return true;
}

bool parse_local_signatures(const metadata::CliImage& image, Index local_sig,
                            std::vector<metadata::TypeSignature>& out) {
    out.clear();
    if (!local_sig) return true;
    if ((local_sig >> 24) != 0x11u) return false;
    const auto blob = image.tables().blob(image.tables().column(local_sig, 0));
    const auto tree = metadata::parse_signature(blob, metadata::SignatureKind::Local);
    out = tree.parameters;
    return true;
}

std::set<Index> collect_branch_targets(const std::vector<il::Decoded>& code) {
    std::set<Index> targets;
    for (const auto& ins : code) {
        if (ins.code == Code::Switch) {
            for (const auto t : ins.targets) targets.insert(t);
        } else if ((ins.code >= Code::Br && ins.code < Code::Switch) || ins.code == Code::Leave) {
            targets.insert(ins.operand);
        }
    }
    return targets;
}

struct TailStep {
    Index il_offset = 0;
    Index token = 0;
    FieldId field = 0;
    TypeId owner = 0;
    TypeId value = 0;
    std::uint32_t field_size = 0;

    bool operator==(const TailStep& o) const noexcept {
        return il_offset == o.il_offset && token == o.token && field == o.field &&
               owner == o.owner && value == o.value && field_size == o.field_size;
    }
};

enum class ValKind : std::uint8_t {
    Uninit,
    Scalar,
    StructAddr,
    ViewPtr
};

struct AbsVal {
    ValKind kind = ValKind::Scalar;
    TypeId addr_type = 0;
    std::uint32_t remaining_bytes = 0;
    bool writable = false;
    bool is_native_int = false;
    bool is_i32 = false;
    Index origin_load_offset = UINT32_MAX;
    std::set<Index> conv_origins;
    std::set<Index> scale_origins;
    std::vector<TailStep> tail_steps;

    bool operator==(const AbsVal& o) const noexcept {
        return kind == o.kind && addr_type == o.addr_type &&
               remaining_bytes == o.remaining_bytes && writable == o.writable &&
               is_native_int == o.is_native_int && is_i32 == o.is_i32 &&
               origin_load_offset == o.origin_load_offset &&
               conv_origins == o.conv_origins && scale_origins == o.scale_origins &&
               tail_steps == o.tail_steps;
    }
};

AbsVal make_scalar(bool is_i32 = false, bool is_native_int = false, std::set<Index> scales = {}) {
    AbsVal v{};
    v.kind = ValKind::Scalar;
    v.is_i32 = is_i32;
    v.is_native_int = is_native_int;
    v.scale_origins = std::move(scales);
    return v;
}

bool merge_val(const AbsVal& a, const AbsVal& b, AbsVal& out) {
    if (a == b) {
        out = a;
        return true;
    }
    if (a.kind == ValKind::Uninit || b.kind == ValKind::Uninit) {
        out = {};
        out.kind = ValKind::Uninit;
        return true;
    }
    if (a.kind == ValKind::Scalar && b.kind == ValKind::Scalar) {
        out = make_scalar(a.is_i32 && b.is_i32, a.is_native_int && b.is_native_int, a.scale_origins);
        out.scale_origins.insert(b.scale_origins.begin(), b.scale_origins.end());
        return out.scale_origins.size() <= max_origins;
    }
    if (a.kind == ValKind::ViewPtr && b.kind == ValKind::ViewPtr) {
        if (a.writable != b.writable) return false;
        if (a.addr_type && b.addr_type && a.addr_type != b.addr_type) return false;
        if (a.tail_steps != b.tail_steps) return false;
        out = a;
        if (!out.addr_type) out.addr_type = b.addr_type;
        out.remaining_bytes = (std::min)(a.remaining_bytes, b.remaining_bytes);
        if (a.origin_load_offset != b.origin_load_offset) out.origin_load_offset = UINT32_MAX;
        out.conv_origins.insert(b.conv_origins.begin(), b.conv_origins.end());
        return out.conv_origins.size() <= max_origins;
    }
    if (a.kind == ValKind::StructAddr && b.kind == ValKind::StructAddr) {
        if (a.addr_type != b.addr_type || a.writable != b.writable || a.tail_steps != b.tail_steps) {
            return false;
        }
        out = a;
        out.remaining_bytes = (std::min)(a.remaining_bytes, b.remaining_bytes);
        if (a.origin_load_offset != b.origin_load_offset) out.origin_load_offset = UINT32_MAX;
        return true;
    }
    return false;
}

struct FlowState {
    std::vector<AbsVal> args;
    std::vector<AbsVal> locals;
    std::vector<AbsVal> stack;

    bool operator==(const FlowState& o) const noexcept {
        return args == o.args && locals == o.locals && stack == o.stack;
    }
};

bool merge_state(FlowState& dst, const FlowState& src, bool& changed) {
    if (dst.args.size() != src.args.size() || dst.locals.size() != src.locals.size() ||
        dst.stack.size() != src.stack.size()) {
        return false;
    }
    const auto join_vec = [&](std::vector<AbsVal>& d, const std::vector<AbsVal>& s) {
        for (std::size_t i = 0; i < d.size(); ++i) {
            AbsVal merged;
            if (!merge_val(d[i], s[i], merged)) return false;
            if (!(merged == d[i])) {
                d[i] = std::move(merged);
                changed = true;
            }
        }
        return true;
    };
    return join_vec(dst.args, src.args) && join_vec(dst.locals, src.locals) &&
           join_vec(dst.stack, src.stack);
}

struct ConvOriginInfo {
    TypeId source_type = 0;
    std::uint32_t remaining_bytes = 0;
    bool writable = false;
    std::vector<TailStep> tail_steps;
};

struct ConvTargetInfo {
    TypeId target_type = 0;
    bool writable = false;
};

bool matches_field_operand(const types::BindingScope& scope, Index image_idx,
                           Index operand, Definition owner_def, Definition expected) {
    const auto tag = operand >> 24;
    if (tag == 4u) {
        return Definition{image_idx, operand} == expected;
    }
    if (tag == 10u) {
        const auto parent = scope.image(image_idx).tables().column(operand, 0);
        const auto parent_tag = parent & 7u;
        if (parent_tag <= 1u) {
            const auto parent_tok = (parent_tag ? 0x01000000u : 0x02000000u) | (parent >> 3);
            if (scope.type(image_idx, parent_tok) != owner_def) return false;
            return Definition{owner_def.image,
                              scope.find_declaration(image_idx, operand, owner_def, true)} == expected;
        }
    }
    return false;
}

}  // namespace

std::uint32_t plain_unmanaged_active_span(InstantiationTable& table, LayoutTable& layouts, TypeId type) {
    return plain_unmanaged_active_span_impl(table, layouts, type, 0);
}

bool StackStructView::allows_pointer_arithmetic(Index il_offset, bool scale) const {
    if (!active_) return false;
    return scale ? scale_offsets_.count(il_offset) != 0 : pointer_arith_offsets_.count(il_offset) != 0;
}

std::optional<ValueType> StackStructView::parameter(Index index) const {
    const auto it = parameters_.find(index);
    return it == parameters_.end() ? std::nullopt : std::optional<ValueType>{it->second};
}

std::optional<ValueType> StackStructView::projected_local(Index index) const {
    const auto it = projected_locals_.find(index);
    return it == projected_locals_.end() ? std::nullopt : std::optional<ValueType>{it->second};
}

ValueType StackStructView::convert(Index il_offset, ValueType source) const {
    if (!active_) return {};
    const auto it = conversions_.find(il_offset);
    if (it == conversions_.end()) return {};
    if (source.kind != Kind::ByRef || source.type != it->second.source.type) return {};
    if (source.readonly_byref && !it->second.target.readonly_byref) return {};
    ValueType out = it->second.target;
    out.readonly_byref = out.readonly_byref || source.readonly_byref;
    return out;
}

std::optional<ManagedBinding> StackStructView::binding(ManagedOp op, Index token, Index offset) const {
    if (!active_) return std::nullopt;
    const auto it = bindings_.find(offset);
    if (it == bindings_.end() || it->second.op != op || it->second.token != token) {
        return std::nullopt;
    }
    return it->second.binding;
}

struct StackStructProver {
    struct ActiveGuard {
        std::set<MethodId>& set;
        MethodId id;
        ~ActiveGuard() { set.erase(id); }
    };

    static StackStructView prove_impl(InstantiationTable& table, LayoutTable& layouts,
                                      MethodId caller, bool entry, Index& remaining,
                                      unsigned depth, std::set<MethodId>& active_stack) {
        if (depth > max_helper_depth || !active_stack.insert(caller).second) return {};
        const ActiveGuard guard{active_stack, caller};
        try {
            return prove_impl_inner(table, layouts, caller, entry, remaining, depth, active_stack);
        } catch (const Failure& err) {
            if (err.code == Error::LimitExceeded || err.code == Error::InternalError) throw;
            return {};
        }
    }

    static StackStructView prove_impl_inner(InstantiationTable& table, LayoutTable& layouts,
                                            MethodId caller, bool entry, Index& remaining,
                                            unsigned depth, std::set<MethodId>& active_stack) {

        const auto& method = table.method(caller);
        const auto source = method.definition;
        const auto& scope = table.scope();
        const auto& image = scope.image(source.image);
        if (!image.method(source.token).rva || method.vararg) return {};
        const auto body = image.body(source.token);
        if (!body.il.size || body.has_eh) return {};

        const auto res_elem = table.type(method.result).element;
        if (res_elem == 0x0f) return {};

        const bool is_static = (method.flags & 0x10u) != 0;
        const Index slot_base = is_static ? 0u : 1u;

        std::map<Index, TypeId> param_ptrs;
        for (Index i = 0; i < method.parameters.size(); ++i) {
            if (table.type(method.parameters[i]).element == 0x0f) {
                const auto target = closed_unmanaged_pointer_target(table, layouts, method.parameters[i]);
                if (!target) return {};
                param_ptrs.emplace(slot_base + i, target);
            }
        }
        const bool is_helper_mode = !param_ptrs.empty();
        if (is_helper_mode) {
            if (entry || !is_static || (method.flags & 0x440u) ||
                (method.flags & 0x1800u) == 0x1800u ||
                table.type(method.owner).open_definition ||
                res_elem == 0x10 || res_elem == 0x16 ||
                types::is_byref_like(table, method.result)) {
                return {};
            }
        }

        // Inspect declared locals without materializing 0x0f into table.executable_locals().
        std::vector<TypeId> local_ptr_elem;
        std::vector<TypeId> local_types;
        bool any_ptr_local = false;
        if (body.local_signature) {
            const auto raw_locals = types::declared_locals(table, caller).parameters;
            const auto count = raw_locals.size();
            local_ptr_elem.assign(count, 0);
            for (std::size_t i = 0; i < count; ++i) {
                if (raw_locals[i].pinned) return {};
                if (raw_locals[i].element == 0x0f) {
                    const auto target = unmanaged_pointer_local_target(table, layouts, caller, raw_locals[i]);
                    if (!target) return {};
                    local_ptr_elem[i] = target;
                    any_ptr_local = true;
                }
            }
            if (any_ptr_local) {
                local_types.assign(count, 0);
                for (std::size_t i = 0; i < count; ++i) {
                    if (local_ptr_elem[i]) continue;
                    const auto closed = close_ordinary_local(table, caller, raw_locals[i]);
                    if (!closed) return {};
                    local_types[i] = closed;
                }
            } else {
                try {
                    local_types = table.executable_locals(caller);
                } catch (const Failure& err) {
                    if (err.code == Error::InternalError || err.code == Error::LimitExceeded) throw;
                    return {};
                }
                if (local_types.size() != count) return {};
            }
        }

        charge(remaining, static_cast<std::uint64_t>(body.il.size) + local_types.size() + 1);
        const auto code = il::decode(body.il);
        if (code.empty()) return {};

        if (!is_helper_mode && !any_ptr_local) {
            bool has_convu = false;
            for (const auto& ins : code) {
                if (ins.code == Code::ConvU && ins.prefixes.empty()) {
                    has_convu = true;
                    break;
                }
            }
            if (!has_convu) return {};
        }

        const Index arg_count = static_cast<Index>(method.parameters.size()) + slot_base;
        const Index local_count = static_cast<Index>(local_types.size());

        std::map<Index, std::size_t> offset_to_index;
        for (std::size_t i = 0; i < code.size(); ++i) {
            offset_to_index.emplace(code[i].il_offset, i);
        }

        // Initial abstract state at block 0.
        FlowState init;
        init.args.resize(arg_count);
        for (Index i = 0; i < arg_count; ++i) {
            if (const auto it = param_ptrs.find(i); it != param_ptrs.end()) {
                AbsVal v{};
                v.kind = ValKind::ViewPtr;
                v.addr_type = it->second;
                v.remaining_bytes = plain_unmanaged_active_span(table, layouts, it->second);
                v.writable = true;
                init.args[i] = std::move(v);
            } else {
                const TypeId ptype = (!is_static && i == 0)
                    ? table.this_type(method.owner)
                    : method.parameters[i - slot_base];
                const auto vt = describe_type(table, ptype);
                init.args[i] = make_scalar(vt.kind == Kind::I32, vt.kind == Kind::NativeInt);
            }
        }
        init.locals.resize(local_count);
        for (Index i = 0; i < local_count; ++i) {
            if (local_ptr_elem[i]) {
                init.locals[i].kind = ValKind::Uninit;
            } else {
                const auto vt = describe_type(table, local_types[i]);
                init.locals[i] = make_scalar(vt.kind == Kind::I32, vt.kind == Kind::NativeInt);
            }
        }

        std::vector<std::optional<FlowState>> states(code.size());
        std::vector<bool> queued(code.size(), false);
        std::deque<std::size_t> work;
        const auto enqueue = [&](std::size_t idx, const FlowState& st) -> bool {
            if (idx >= code.size()) return false;
            if (!states[idx]) {
                states[idx] = st;
                queued[idx] = true;
                work.push_back(idx);
                return true;
            }
            bool changed = false;
            if (!merge_state(*states[idx], st, changed)) return false;
            if (changed && !queued[idx]) {
                queued[idx] = true;
                work.push_back(idx);
            }
            return true;
        };

        // Collected proof artifacts.
        std::map<Index, ConvOriginInfo> conv_origins;
        std::map<Index, ConvTargetInfo> conv_targets;
        std::map<Index, StackStructView::ConvSite> direct_conversions;
        std::map<Index, TypeId> load_uses;
        std::map<Index, TailStep> active_tail_steps;
        std::map<Index, StackStructView::BoundSite> bindings;
        std::set<Index> pointer_arith_offsets;
        std::set<Index> scale_offsets;
        std::map<MethodId, bool> helper_cache;

        const auto record_binding = [&](Index off, ManagedOp op, Index tok,
                                        const ManagedBinding& b) -> bool {
            const auto it = bindings.find(off);
            if (it == bindings.end()) {
                bindings.emplace(off, StackStructView::BoundSite{op, tok, b});
                return true;
            }
            return it->second.op == op && it->second.token == tok && it->second.binding == b;
        };

        const auto record_direct_conv = [&](Index off, ValueType src, ValueType dst) -> bool {
            const auto it = direct_conversions.find(off);
            if (it == direct_conversions.end()) {
                direct_conversions.emplace(off, StackStructView::ConvSite{src, dst});
                return true;
            }
            return it->second.source == src && it->second.target == dst;
        };

        const auto record_load_use = [&](Index load_off, TypeId expected_type) -> bool {
            if (load_off == UINT32_MAX) return true;
            const auto it = load_uses.find(load_off);
            if (it == load_uses.end()) {
                load_uses.emplace(load_off, expected_type);
                return true;
            }
            return it->second == expected_type;
        };

        const auto constrain_conv_origins = [&](const AbsVal& ptr, TypeId target_type,
                                                bool need_writable) -> bool {
            const auto need_span = plain_unmanaged_active_span(table, layouts, target_type);
            if (!need_span || ptr.remaining_bytes < need_span) return false;
            if (need_writable && !ptr.writable) return false;
            for (const auto origin : ptr.conv_origins) {
                const auto oit = conv_origins.find(origin);
                if (oit == conv_origins.end()) return false;
                if (oit->second.remaining_bytes < need_span) return false;
                if (need_writable && !oit->second.writable) return false;
                const auto tit = conv_targets.find(origin);
                if (tit == conv_targets.end()) {
                    conv_targets.emplace(origin, ConvTargetInfo{target_type, oit->second.writable});
                } else if (tit->second.target_type != target_type) {
                    return false;
                }
                if (!oit->second.tail_steps.empty()) {
                    const auto& last = oit->second.tail_steps.back();
                    if (target_type != last.value || need_span > last.field_size) {
                        for (const auto& step : oit->second.tail_steps) {
                            const auto ait = active_tail_steps.find(step.il_offset);
                            if (ait == active_tail_steps.end()) {
                                active_tail_steps.emplace(step.il_offset, step);
                            } else if (!(ait->second == step)) {
                                return false;
                            }
                        }
                    }
                }
            }
            return true;
        };

        const auto prove_helper = [&](MethodId target_id) -> bool {
            if (const auto it = helper_cache.find(target_id); it != helper_cache.end()) {
                return it->second;
            }
            const auto sub = prove_impl(table, layouts, target_id, false, remaining,
                                        depth + 1, active_stack);
            const bool ok = sub.active();
            helper_cache.emplace(target_id, ok);
            return ok;
        };

        const auto pop = [](FlowState& st, AbsVal& out) -> bool {
            if (st.stack.empty()) return false;
            out = std::move(st.stack.back());
            st.stack.pop_back();
            return true;
        };

        const auto pop_scalar = [&](FlowState& st, AbsVal& out) -> bool {
            return pop(st, out) && out.kind == ValKind::Scalar;
        };

        const auto pop_scalars = [&](FlowState& st, std::size_t n) -> bool {
            if (st.stack.size() < n) return false;
            for (std::size_t i = 0; i < n; ++i) {
                if (st.stack[st.stack.size() - 1 - i].kind != ValKind::Scalar) return false;
            }
            st.stack.resize(st.stack.size() - n);
            return true;
        };

        if (!enqueue(0, init)) return {};

        while (!work.empty()) {
            const std::size_t idx = work.front();
            work.pop_front();
            queued[idx] = false;
            charge(remaining, 2);

            const auto& ins = code[idx];
            if (!ins.prefixes.empty()) return {};
            FlowState st = *states[idx];
            bool fallthrough = true;
            std::vector<Index> branch_targets;

            switch (ins.code) {
            case Code::Nop:
                break;

            case Code::Pop: {
                AbsVal v;
                if (!pop(st, v)) return {};
                break;
            }

            case Code::Dup: {
                if (st.stack.empty()) return {};
                st.stack.push_back(st.stack.back());
                break;
            }

            case Code::LdcI4:
                st.stack.push_back(make_scalar(true, false));
                break;

            case Code::LdcI8:
            case Code::LdcR4:
            case Code::LdcR8:
            case Code::Ldnull:
            case Code::Ldstr:
            case Code::Ldtoken:
            case Code::Sizeof:
                st.stack.push_back(make_scalar(ins.code == Code::Sizeof, false));
                break;

            case Code::Ldarg: {
                if (ins.operand >= arg_count) return {};
                AbsVal v = st.args[ins.operand];
                if (v.kind == ValKind::Uninit) return {};
                if (v.kind == ValKind::ViewPtr || v.kind == ValKind::StructAddr) {
                    v.origin_load_offset = ins.il_offset;
                }
                st.stack.push_back(std::move(v));
                break;
            }

            case Code::Starg: {
                if (ins.operand >= arg_count || param_ptrs.count(ins.operand)) return {};
                AbsVal v;
                if (!pop_scalar(st, v)) return {};
                const TypeId ptype = (!is_static && ins.operand == 0)
                    ? table.this_type(method.owner)
                    : method.parameters[ins.operand - slot_base];
                const auto vt = describe_type(table, ptype);
                st.args[ins.operand] = make_scalar(vt.kind == Kind::I32, vt.kind == Kind::NativeInt);
                break;
            }

            case Code::Ldarga: {
                if (ins.operand >= arg_count || param_ptrs.count(ins.operand)) return {};
                st.stack.push_back(make_scalar());
                break;
            }

            case Code::Ldloc: {
                if (ins.operand >= local_count) return {};
                AbsVal v = st.locals[ins.operand];
                if (v.kind == ValKind::Uninit) return {};
                if (v.kind == ValKind::ViewPtr || v.kind == ValKind::StructAddr) {
                    v.origin_load_offset = ins.il_offset;
                }
                st.stack.push_back(std::move(v));
                break;
            }

            case Code::Ldloca: {
                if (ins.operand >= local_count || local_ptr_elem[ins.operand]) return {};
                const TypeId lt = local_types[ins.operand];
                const auto span = plain_unmanaged_active_span(table, layouts, lt);
                if (span > 0) {
                    AbsVal v{};
                    v.kind = ValKind::StructAddr;
                    v.addr_type = lt;
                    v.remaining_bytes = span;
                    v.writable = true;
                    st.stack.push_back(std::move(v));
                } else {
                    st.stack.push_back(make_scalar());
                }
                break;
            }

            case Code::Stloc: {
                if (ins.operand >= local_count) return {};
                AbsVal v;
                if (!pop(st, v)) return {};
                if (const TypeId target_elem = local_ptr_elem[ins.operand]) {
                    if (v.kind != ValKind::ViewPtr) return {};
                    const auto need_span = plain_unmanaged_active_span(table, layouts, target_elem);
                    if (!need_span || v.remaining_bytes < need_span || !v.writable) return {};
                    if (v.addr_type == 0) {
                        if (!constrain_conv_origins(v, target_elem, true)) return {};
                    } else if (v.addr_type != target_elem) {
                        if (!record_load_use(v.origin_load_offset, v.addr_type)) return {};
                        if (!record_direct_conv(ins.il_offset, {Kind::ByRef, v.addr_type, !v.writable},
                                                {Kind::ByRef, target_elem, false})) {
                            return {};
                        }
                    } else {
                        if (!record_load_use(v.origin_load_offset, v.addr_type)) return {};
                    }
                    AbsVal stored{};
                    stored.kind = ValKind::ViewPtr;
                    stored.addr_type = target_elem;
                    stored.remaining_bytes = v.remaining_bytes;
                    stored.writable = true;
                    st.locals[ins.operand] = std::move(stored);
                } else {
                    const TypeId lt = local_types[ins.operand];
                    const auto& ltype = table.type(lt);
                    if (ltype.element == 0x10 && ltype.arguments.size() == 1 &&
                        (v.kind == ValKind::ViewPtr || v.kind == ValKind::StructAddr)) {
                        const TypeId expected = ltype.arguments.front();
                        if (v.addr_type != expected) return {};
                        if (!record_load_use(v.origin_load_offset, expected)) return {};
                        v.origin_load_offset = UINT32_MAX;
                        st.locals[ins.operand] = std::move(v);
                    } else if (v.kind == ValKind::Scalar) {
                        const auto vt = describe_type(table, lt);
                        st.locals[ins.operand] = make_scalar(vt.kind == Kind::I32,
                                                             vt.kind == Kind::NativeInt);
                    } else {
                        return {};
                    }
                }
                break;
            }

            case Code::ConvU: {
                AbsVal v;
                if (!pop(st, v)) return {};
                if (v.kind == ValKind::Scalar) {
                    st.stack.push_back(make_scalar(false, true));
                    break;
                }
                if (v.kind != ValKind::StructAddr || !v.addr_type || !v.remaining_bytes) return {};
                const auto oit = conv_origins.find(ins.il_offset);
                if (oit == conv_origins.end()) {
                    conv_origins.emplace(ins.il_offset,
                                         ConvOriginInfo{v.addr_type, v.remaining_bytes, v.writable,
                                                        v.tail_steps});
                } else {
                    if (oit->second.source_type != v.addr_type || oit->second.writable != v.writable ||
                        oit->second.tail_steps != v.tail_steps) {
                        return {};
                    }
                    oit->second.remaining_bytes = (std::min)(oit->second.remaining_bytes,
                                                             v.remaining_bytes);
                }
                AbsVal ptr{};
                ptr.kind = ValKind::ViewPtr;
                ptr.addr_type = 0;
                ptr.remaining_bytes = v.remaining_bytes;
                ptr.writable = v.writable;
                ptr.conv_origins.insert(ins.il_offset);
                ptr.tail_steps = std::move(v.tail_steps);
                st.stack.push_back(std::move(ptr));
                break;
            }

            case Code::ConvI:
            case Code::ConvI1: case Code::ConvU1:
            case Code::ConvI2: case Code::ConvU2:
            case Code::ConvI4: case Code::ConvU4:
            case Code::ConvI8: case Code::ConvU8:
            case Code::ConvR4: case Code::ConvR8: case Code::ConvRUn:
            case Code::ConvOvfI1: case Code::ConvOvfI1Un:
            case Code::ConvOvfU1: case Code::ConvOvfU1Un:
            case Code::ConvOvfI2: case Code::ConvOvfI2Un:
            case Code::ConvOvfU2: case Code::ConvOvfU2Un:
            case Code::ConvOvfI4: case Code::ConvOvfI4Un:
            case Code::ConvOvfU4: case Code::ConvOvfU4Un:
            case Code::ConvOvfI8: case Code::ConvOvfI8Un:
            case Code::ConvOvfU8: case Code::ConvOvfU8Un:
            case Code::ConvOvfI: case Code::ConvOvfIUn:
            case Code::ConvOvfU: case Code::ConvOvfUUn: {
                AbsVal v;
                if (!pop_scalar(st, v)) return {};
                const bool out_native = ins.code == Code::ConvI || ins.code == Code::ConvOvfI ||
                                        ins.code == Code::ConvOvfIUn || ins.code == Code::ConvOvfU ||
                                        ins.code == Code::ConvOvfUUn;
                const bool out_i32 =
                    ins.code == Code::ConvI1 || ins.code == Code::ConvU1 ||
                    ins.code == Code::ConvI2 || ins.code == Code::ConvU2 ||
                    ins.code == Code::ConvI4 || ins.code == Code::ConvU4 ||
                    ins.code == Code::ConvOvfI1 || ins.code == Code::ConvOvfU1 ||
                    ins.code == Code::ConvOvfI2 || ins.code == Code::ConvOvfU2 ||
                    ins.code == Code::ConvOvfI4 || ins.code == Code::ConvOvfU4 ||
                    ins.code == Code::ConvOvfI1Un || ins.code == Code::ConvOvfU1Un ||
                    ins.code == Code::ConvOvfI2Un || ins.code == Code::ConvOvfU2Un ||
                    ins.code == Code::ConvOvfI4Un || ins.code == Code::ConvOvfU4Un;
                st.stack.push_back(make_scalar(out_i32, out_native));
                break;
            }

            case Code::Mul: {
                AbsVal r, l;
                if (!pop_scalar(st, r) || !pop_scalar(st, l)) return {};
                if (l.is_native_int && r.is_i32) {
                    st.stack.push_back(make_scalar(false, true, {ins.il_offset}));
                } else {
                    st.stack.push_back(make_scalar(l.is_i32 && r.is_i32, false));
                }
                break;
            }

            case Code::Add:
            case Code::Sub: {
                AbsVal r, l;
                if (!pop(st, r) || !pop(st, l)) return {};
                if (l.kind == ValKind::ViewPtr) {
                    if (r.kind != ValKind::Scalar || !l.addr_type) return {};
                    if (!r.is_i32 && !r.is_native_int) return {};
                    const auto elem_span = plain_unmanaged_active_span(table, layouts, l.addr_type);
                    if (!elem_span) return {};
                    if (!record_load_use(l.origin_load_offset, l.addr_type)) return {};
                    pointer_arith_offsets.insert(ins.il_offset);
                    for (const auto sc : r.scale_origins) {
                        scale_offsets.insert(sc);
                    }
                    AbsVal cursor{};
                    cursor.kind = ValKind::ViewPtr;
                    cursor.addr_type = l.addr_type;
                    cursor.remaining_bytes = elem_span;
                    cursor.writable = l.writable;
                    st.stack.push_back(std::move(cursor));
                } else if (l.kind == ValKind::Scalar && r.kind == ValKind::Scalar) {
                    const bool out_native = l.is_native_int || r.is_native_int;
                    st.stack.push_back(make_scalar(l.is_i32 && r.is_i32, out_native));
                } else {
                    return {};
                }
                break;
            }

            case Code::Div: case Code::DivUn: case Code::Rem: case Code::RemUn:
            case Code::And: case Code::Or: case Code::Xor:
            case Code::AddOvf: case Code::AddOvfUn:
            case Code::SubOvf: case Code::SubOvfUn:
            case Code::MulOvf: case Code::MulOvfUn: {
                AbsVal r, l;
                if (!pop_scalar(st, r) || !pop_scalar(st, l)) return {};
                st.stack.push_back(make_scalar(l.is_i32 && r.is_i32, l.is_native_int && r.is_native_int));
                break;
            }

            case Code::Shl: case Code::Shr: case Code::ShrUn: {
                AbsVal r, l;
                if (!pop_scalar(st, r) || !pop_scalar(st, l)) return {};
                st.stack.push_back(make_scalar(l.is_i32, l.is_native_int));
                break;
            }

            case Code::Neg: case Code::Not: {
                AbsVal v;
                if (!pop_scalar(st, v)) return {};
                st.stack.push_back(make_scalar(v.is_i32, v.is_native_int));
                break;
            }

            case Code::Ckfinite: {
                AbsVal v;
                if (!pop_scalar(st, v)) return {};
                st.stack.push_back(make_scalar());
                break;
            }

            case Code::Ceq: case Code::Cgt: case Code::CgtUn:
            case Code::Clt: case Code::CltUn: {
                if (!pop_scalars(st, 2)) return {};
                st.stack.push_back(make_scalar(true, false));
                break;
            }

            case Code::Br:
                fallthrough = false;
                branch_targets.push_back(ins.operand);
                break;

            case Code::Brfalse: case Code::Brtrue: {
                if (!pop_scalars(st, 1)) return {};
                branch_targets.push_back(ins.operand);
                break;
            }

            case Code::Beq: case Code::BneUn:
            case Code::Bge: case Code::BgeUn:
            case Code::Bgt: case Code::BgtUn:
            case Code::Ble: case Code::BleUn:
            case Code::Blt: case Code::BltUn: {
                if (!pop_scalars(st, 2)) return {};
                branch_targets.push_back(ins.operand);
                break;
            }

            case Code::Switch: {
                if (!pop_scalars(st, 1)) return {};
                for (const auto target : ins.targets) {
                    branch_targets.push_back(target);
                }
                break;
            }

            case Code::Ret: {
                fallthrough = false;
                if (res_elem == 1) {
                    if (!st.stack.empty()) return {};
                } else {
                    if (st.stack.size() != 1 || st.stack.back().kind != ValKind::Scalar) return {};
                }
                break;
            }

            case Code::Throw: {
                fallthrough = false;
                if (!pop_scalars(st, 1)) return {};
                break;
            }

            case Code::Ldsfld:
            case Code::Ldsflda: {
                const auto fid = table.bind_field(caller, ins.operand);
                const auto vt = describe_type(table, table.field(fid).value);
                st.stack.push_back(make_scalar(ins.code == Code::Ldsfld && vt.kind == Kind::I32,
                                               ins.code == Code::Ldsfld && vt.kind == Kind::NativeInt));
                break;
            }

            case Code::Stsfld:
                if (!pop_scalars(st, 1)) return {};
                break;

            case Code::Ldfld: {
                AbsVal obj;
                if (!pop(st, obj)) return {};
                const auto fid = table.bind_field(caller, ins.operand);
                const auto& fl = table.field(fid);
                if (obj.kind == ValKind::ViewPtr || obj.kind == ValKind::StructAddr) {
                    if (obj.addr_type != fl.owner) return {};
                    const auto off = layouts.field_offset(fid);
                    const auto fsz = layouts.stack(fl.value).layout.size_bytes();
                    if (off > obj.remaining_bytes || fsz > obj.remaining_bytes - off) return {};
                    if (!record_load_use(obj.origin_load_offset, obj.addr_type)) return {};
                } else if (obj.kind != ValKind::Scalar) {
                    return {};
                }
                const auto vt = describe_type(table, fl.value);
                st.stack.push_back(make_scalar(vt.kind == Kind::I32, vt.kind == Kind::NativeInt));
                break;
            }

            case Code::Stfld: {
                AbsVal val, obj;
                if (!pop_scalar(st, val) || !pop(st, obj)) return {};
                const auto fid = table.bind_field(caller, ins.operand);
                const auto& fl = table.field(fid);
                if (obj.kind == ValKind::ViewPtr || obj.kind == ValKind::StructAddr) {
                    if (!obj.writable || obj.addr_type != fl.owner) return {};
                    const auto off = layouts.field_offset(fid);
                    const auto fsz = layouts.stack(fl.value).layout.size_bytes();
                    if (off > obj.remaining_bytes || fsz > obj.remaining_bytes - off) return {};
                    if (!record_load_use(obj.origin_load_offset, obj.addr_type)) return {};
                } else if (obj.kind != ValKind::Scalar) {
                    return {};
                }
                break;
            }

            case Code::Ldflda: {
                AbsVal obj;
                if (!pop(st, obj)) return {};
                const auto fid = table.bind_field(caller, ins.operand);
                const auto& fl = table.field(fid);
                if (obj.kind == ValKind::Scalar) {
                    st.stack.push_back(make_scalar());
                    break;
                }
                if ((obj.kind != ValKind::StructAddr && obj.kind != ValKind::ViewPtr) ||
                    obj.addr_type != fl.owner || !is_plain_value_struct(table, fl.owner) ||
                    plain_unmanaged_active_span(table, layouts, fl.owner) == 0 ||
                    (fl.flags & 0x3170u) != 0u) {
                    return {};
                }
                if (obj.tail_steps.size() >= max_tail_depth) return {};
                const auto off = layouts.field_offset(fid);
                const auto fsz = layouts.stack(fl.value).layout.size_bytes();
                if (!fsz || off > obj.remaining_bytes || fsz > obj.remaining_bytes - off) return {};
                if (!record_load_use(obj.origin_load_offset, obj.addr_type)) return {};
                AbsVal next{};
                next.kind = ValKind::StructAddr;
                next.addr_type = fl.value;
                next.remaining_bytes = obj.remaining_bytes - off;
                next.writable = obj.writable;
                next.tail_steps = obj.tail_steps;
                next.tail_steps.push_back(TailStep{ins.il_offset, ins.operand, fid, fl.owner,
                                                   fl.value, fsz});
                st.stack.push_back(std::move(next));
                break;
            }

            case Code::LdindI1: case Code::LdindU1:
            case Code::LdindI2: case Code::LdindU2:
            case Code::LdindI4: case Code::LdindU4:
            case Code::LdindI8: case Code::LdindR4: case Code::LdindR8:
            case Code::StindI1: case Code::StindI2:
            case Code::StindI4: case Code::StindI8:
            case Code::StindR4: case Code::StindR8: {
                bool is_store = false;
                const auto access_elem = indirect_access_element(ins.code, is_store);
                AbsVal val, addr;
                if (is_store && !pop_scalar(st, val)) return {};
                if (!pop(st, addr)) return {};
                if (addr.kind == ValKind::ViewPtr || addr.kind == ValKind::StructAddr) {
                    if (is_store && !addr.writable) return {};
                    if (!addr.addr_type) return {};
                    const auto storage_elem = table.type(addr.addr_type).element;
                    if (!compatible_indirect_access(storage_elem, access_elem)) return {};
                    const auto access_sz = layouts.stack(addr.addr_type).layout.size_bytes();
                    if (!access_sz || addr.remaining_bytes < access_sz) return {};
                    if (!record_load_use(addr.origin_load_offset, addr.addr_type)) return {};
                } else if (addr.kind != ValKind::Scalar) {
                    return {};
                }
                if (!is_store) {
                    st.stack.push_back(make_scalar(access_elem >= 4 && access_elem <= 9, false));
                }
                break;
            }

            case Code::LdindI: case Code::LdindRef: {
                if (!pop_scalars(st, 1)) return {};
                st.stack.push_back(make_scalar(false, ins.code == Code::LdindI));
                break;
            }

            case Code::StindI: case Code::StindRef: {
                if (!pop_scalars(st, 2)) return {};
                break;
            }

            case Code::Ldobj:
            case Code::Stobj:
            case Code::Initobj: {
                const TypeId tok_type = table.bind_type(caller, ins.operand);
                AbsVal val, addr;
                if (ins.code == Code::Stobj && !pop_scalar(st, val)) return {};
                if (!pop(st, addr)) return {};
                if (addr.kind == ValKind::ViewPtr || addr.kind == ValKind::StructAddr) {
                    if (ins.code != Code::Ldobj && !addr.writable) return {};
                    const auto storage_sz = layouts.stack(tok_type).layout.size_bytes();
                    if (addr.addr_type != tok_type || !storage_sz ||
                        addr.remaining_bytes < storage_sz) {
                        return {};
                    }
                    if (!record_load_use(addr.origin_load_offset, addr.addr_type)) return {};
                } else if (addr.kind != ValKind::Scalar) {
                    return {};
                }
                if (ins.code == Code::Ldobj) {
                    st.stack.push_back(make_scalar());
                }
                break;
            }

            case Code::Newarr: case Code::Ldlen:
            case Code::Box: case Code::Unbox: case Code::UnboxAny:
            case Code::Isinst: case Code::Castclass: {
                if (!pop_scalars(st, 1)) return {};
                st.stack.push_back(make_scalar(false, ins.code == Code::Ldlen));
                break;
            }

            case Code::Ldelema:
            case Code::Ldelem:
            case Code::LdelemI1: case Code::LdelemU1:
            case Code::LdelemI2: case Code::LdelemU2:
            case Code::LdelemI4: case Code::LdelemU4:
            case Code::LdelemI8: case Code::LdelemI:
            case Code::LdelemR4: case Code::LdelemR8: case Code::LdelemRef: {
                if (!pop_scalars(st, 2)) return {};
                const bool out_i32 = ins.code >= Code::LdelemI1 && ins.code <= Code::LdelemU4;
                st.stack.push_back(make_scalar(out_i32, ins.code == Code::LdelemI));
                break;
            }

            case Code::Stelem:
            case Code::StelemI: case Code::StelemI1: case Code::StelemI2:
            case Code::StelemI4: case Code::StelemI8:
            case Code::StelemR4: case Code::StelemR8: case Code::StelemRef: {
                if (!pop_scalars(st, 3)) return {};
                break;
            }

            case Code::Newobj: {
                const auto target_id = table.bind_method(caller, ins.operand);
                const auto& tm = table.method(target_id);
                if (tm.vararg) return {};
                if (!pop_scalars(st, tm.parameters.size())) return {};
                st.stack.push_back(make_scalar());
                break;
            }

            case Code::Callvirt: {
                const auto target_id = table.bind_method(caller, ins.operand);
                const auto& tm = table.method(target_id);
                if (tm.vararg) return {};
                const std::size_t total = tm.parameters.size() + ((tm.flags & 0x10u) ? 0u : 1u);
                if (!pop_scalars(st, total)) return {};
                const auto rt = describe_type(table, tm.result);
                if (rt.kind != Kind::Void) {
                    st.stack.push_back(make_scalar(rt.kind == Kind::I32, rt.kind == Kind::NativeInt));
                }
                break;
            }

            case Code::Call: {
                const auto target_id = table.bind_method(caller, ins.operand);
                const auto& tm = table.method(target_id);
                if (tm.vararg) return {};
                const bool t_static = (tm.flags & 0x10u) != 0;
                const std::size_t pcount = tm.parameters.size();
                const std::size_t total = pcount + (t_static ? 0u : 1u);
                if (st.stack.size() < total) return {};
                const std::size_t base = st.stack.size() - total;

                bool target_has_ptr = false;
                for (const auto p : tm.parameters) {
                    if (table.type(p).element == 0x0f) target_has_ptr = true;
                }

                if (target_has_ptr) {
                    if (!t_static || !prove_helper(target_id)) return {};
                    ManagedBinding b{};
                    b.symbol = target_id;
                    b.value = describe_type(table, tm.result);
                    if (b.value.kind == Kind::Void && table.type(tm.result).element != 1) return {};
                    b.parameters.reserve(pcount);
                    for (std::size_t i = 0; i < pcount; ++i) {
                        const auto& actual = st.stack[base + i];
                        const TypeId pt = tm.parameters[i];
                        const auto& ptype = table.type(pt);
                        if (ptype.element == 0x0f) {
                            const TypeId elem = closed_unmanaged_pointer_target(table, layouts, pt);
                            if (!elem || actual.kind != ValKind::ViewPtr || !actual.writable) return {};
                            const auto need_span = plain_unmanaged_active_span(table, layouts, elem);
                            if (!need_span || actual.remaining_bytes < need_span) return {};
                            if (actual.addr_type == 0) {
                                if (!constrain_conv_origins(actual, elem, true)) return {};
                            } else if (actual.addr_type != elem) {
                                if (actual.origin_load_offset == UINT32_MAX) return {};
                                if (!record_load_use(actual.origin_load_offset, elem)) return {};
                                if (!record_direct_conv(actual.origin_load_offset,
                                                        {Kind::ByRef, actual.addr_type, false},
                                                        {Kind::ByRef, elem, false})) {
                                    return {};
                                }
                            } else {
                                if (!record_load_use(actual.origin_load_offset, elem)) return {};
                            }
                            b.parameters.push_back({Kind::ByRef, elem, false});
                        } else if (ptype.element == 0x10 && ptype.arguments.size() == 1) {
                            const TypeId elem = ptype.arguments.front();
                            if (actual.kind == ValKind::StructAddr || actual.kind == ValKind::ViewPtr) {
                                if (actual.addr_type != elem) return {};
                                if (!record_load_use(actual.origin_load_offset, elem)) return {};
                            } else if (actual.kind != ValKind::Scalar) {
                                return {};
                            }
                            b.parameters.push_back({Kind::ByRef, elem, false});
                        } else {
                            if (actual.kind != ValKind::Scalar) return {};
                            const auto vt = describe_type(table, pt);
                            if (vt.kind == Kind::Void) return {};
                            b.parameters.push_back(vt);
                        }
                    }
                    if (!record_binding(ins.il_offset, ManagedOp::Call, ins.operand, b)) return {};
                } else {
                    // Ordinary callee (no 0x0f parameters).
                    if (!t_static) {
                        const auto& recv = st.stack[base];
                        if (recv.kind == ValKind::ViewPtr || recv.kind == ValKind::StructAddr) {
                            if (!table.is_value_type(tm.owner) || recv.addr_type != tm.owner) {
                                return {};
                            }
                            const auto need_span = plain_unmanaged_active_span(table, layouts, tm.owner);
                            if (!need_span || recv.remaining_bytes < need_span) return {};
                            if (!record_load_use(recv.origin_load_offset, tm.owner)) return {};
                        } else if (recv.kind != ValKind::Scalar) {
                            return {};
                        }
                    }
                    const std::size_t arg_base = base + (t_static ? 0u : 1u);
                    for (std::size_t i = 0; i < pcount; ++i) {
                        const auto& actual = st.stack[arg_base + i];
                        const TypeId pt = tm.parameters[i];
                        const auto& ptype = table.type(pt);
                        if (actual.kind == ValKind::Scalar) continue;
                        if (ptype.element != 0x10 || ptype.arguments.size() != 1) return {};
                        const TypeId elem = ptype.arguments.front();
                        const auto need_span = plain_unmanaged_active_span(table, layouts, elem);
                        if (!need_span || actual.remaining_bytes < need_span) return {};
                        if (actual.kind == ValKind::StructAddr) {
                            if (actual.addr_type != elem) return {};
                            if (!record_load_use(actual.origin_load_offset, elem)) return {};
                        } else if (actual.kind == ValKind::ViewPtr) {
                            if (actual.addr_type == 0) {
                                if (!constrain_conv_origins(actual, elem, true)) return {};
                            } else if (actual.addr_type != elem) {
                                // Implicit pointer-param -> ref SubStruct (e.g. Buf16* -> ref Buf12).
                                if (actual.origin_load_offset == UINT32_MAX || !actual.writable) {
                                    return {};
                                }
                                if (!record_load_use(actual.origin_load_offset, elem)) return {};
                                if (!record_direct_conv(actual.origin_load_offset,
                                                        {Kind::ByRef, actual.addr_type, false},
                                                        {Kind::ByRef, elem, false})) {
                                    return {};
                                }
                            } else {
                                if (!record_load_use(actual.origin_load_offset, elem)) return {};
                            }
                        } else {
                            return {};
                        }
                    }
                }

                st.stack.resize(base);
                const auto rt = describe_type(table, tm.result);
                if (rt.kind != Kind::Void) {
                    st.stack.push_back(make_scalar(rt.kind == Kind::I32, rt.kind == Kind::NativeInt));
                }
                break;
            }

            default:
                return {};
            }

            if (fallthrough) {
                if (!enqueue(idx + 1, st)) return {};
            }
            for (const auto target_off : branch_targets) {
                const auto it = offset_to_index.find(target_off);
                if (it == offset_to_index.end()) return {};
                if (!enqueue(it->second, st)) return {};
            }
        }

        // Every reached conv.u on a StructAddr must have a single proven target.
        for (const auto& [off, info] : conv_origins) {
            const auto tit = conv_targets.find(off);
            if (tit == conv_targets.end() || !tit->second.target_type) return {};
            const ValueType src{Kind::ByRef, info.source_type, !info.writable};
            const ValueType dst{Kind::ByRef, tit->second.target_type, !tit->second.writable};
            if (!record_direct_conv(off, src, dst)) return {};
        }

        // Emit Service::StructFieldTailView bindings for activated tail-window ldflda steps.
        for (const auto& [off, step] : active_tail_steps) {
            ManagedBinding b{};
            b.symbol = step.field;
            b.owner = {Kind::Value, step.owner, false};
            b.value = describe_type(table, step.value);
            if (b.value.kind == Kind::Void || b.value.kind == Kind::ByRef || b.value.kind == Kind::Ref) {
                return {};
            }
            b.service = static_cast<Index>(bcl::net10::Service::StructFieldTailView);
            if (!record_binding(off, ManagedOp::FieldAddress, step.token, b)) return {};
        }

        const bool used = is_helper_mode || any_ptr_local || !direct_conversions.empty() ||
                          !bindings.empty() || !pointer_arith_offsets.empty();
        if (!used) return {};

        StackStructView result;
        result.active_ = true;
        for (const auto& [idx, elem] : param_ptrs) {
            result.parameters_.emplace(idx, ValueType{Kind::ByRef, elem, false});
        }
        if (any_ptr_local) {
            result.ordinary_locals_ = std::move(local_types);
            for (Index i = 0; i < local_ptr_elem.size(); ++i) {
                if (local_ptr_elem[i]) {
                    result.projected_locals_.emplace(i, ValueType{Kind::ByRef, local_ptr_elem[i], false});
                }
            }
        }
        result.conversions_ = std::move(direct_conversions);
        result.bindings_ = std::move(bindings);
        result.pointer_arith_offsets_ = std::move(pointer_arith_offsets);
        result.scale_offsets_ = std::move(scale_offsets);
        return result;
    }
};

StackStructView StackStructView::prove(InstantiationTable& table, LayoutTable& layouts,
                                       MethodId caller, bool entry, Index& remaining) {
    std::set<MethodId> active_stack;
    return StackStructProver::prove_impl(table, layouts, caller, entry, remaining, 0, active_stack);
}

bool valid_stack_struct_view_site(const InstantiationTable& table, MethodId caller,
                                  Definition caller_definition,
                                  const ir::CheckedMethod& checked,
                                  const ir::ManagedSite& site) {
    try {
        const auto& method = table.method(caller);
        if (method.definition != caller_definition) return false;
        const auto& binding = site.binding;
        if (site.op != ManagedOp::FieldAddress ||
            binding.service != static_cast<Index>(bcl::net10::Service::StructFieldTailView) ||
            site.count != 1 || site.source != site.destination || !binding.symbol ||
            binding.constructor || binding.delegate || binding.function || binding.host_callback ||
            binding.constrained_type || binding.receiver_type || binding.argument_frame ||
            binding.returns_typed_reference || binding.writes_last_argument ||
            binding.writes_receiver || binding.readonly_element || binding.readonly_field ||
            binding.readonly_receiver || binding.unaligned ||
            binding.transfer != ir::CallTransfer::Normal ||
            binding.vararg_start != UINT32_MAX || !binding.parameters.empty() ||
            binding.numeric != ir::Numeric::None) {
            return false;
        }
        const auto& field = table.field(binding.symbol);
        if ((field.flags & 0x3170u) != 0u) return false;
        if (binding.owner.kind != Kind::Value || binding.owner.type != field.owner ||
            binding.owner.readonly_byref || !is_plain_value_struct(table, field.owner) ||
            !const_plain_unmanaged_active_span(table, field.owner) ||
            !const_plain_unmanaged_active_span(table, field.value)) {
            return false;
        }
        const auto expected_val = describe_type(table, field.value);
        if (expected_val.kind == Kind::Void || expected_val.kind == Kind::ByRef ||
            expected_val.kind == Kind::Ref || expected_val.kind == Kind::Function ||
            expected_val.kind == Kind::Resource || expected_val.kind == Kind::TypedRef ||
            !(binding.value == expected_val)) {
            return false;
        }
        if (site.result.kind != Kind::ByRef || site.result.type != field.value) {
            return false;
        }
        bool matched_root = false;
        for (const auto& root : site.roots) {
            if (root.slot != site.source) continue;
            if (matched_root || root.value.kind != Kind::ByRef || root.value.type != field.owner) {
                return false;
            }
            if (root.value.readonly_byref && !site.result.readonly_byref) return false;
            matched_root = true;
        }
        if (!matched_root) return false;

        const auto source = method.definition;
        const auto& scope = table.scope();
        const auto& image = scope.image(source.image);
        if (!image.method(source.token).rva) return false;
        const auto body = image.body(source.token);
        if (body.has_eh || !body.il.size) return false;

        const auto code = il::decode(body.il);
        const auto targets = collect_branch_targets(code);
        std::size_t pos = code.size();
        for (std::size_t i = 0; i < code.size(); ++i) {
            if (code[i].il_offset == site.il_offset) {
                pos = i;
                break;
            }
        }
        if (pos == code.size() || !code[pos].prefixes.empty() || code[pos].code != Code::Ldflda) {
            return false;
        }
        const auto owner_def = table.type(field.owner).definition;
        if (!matches_field_operand(scope, source.image, code[pos].operand, owner_def, field.definition)) {
            return false;
        }

        // Locate this exact Managed instruction in checked.instructions.
        std::size_t checked_pos = checked.instructions.size();
        for (std::size_t i = 0; i < checked.instructions.size(); ++i) {
            const auto& ci = checked.instructions[i];
            if (ci.op != ir::Op::Managed || ci.y >= checked.sites.size()) continue;
            const auto& cs = checked.sites[ci.y];
            if (cs.il_offset == site.il_offset && cs.op == ManagedOp::FieldAddress &&
                cs.source == site.source && cs.destination == site.destination) {
                checked_pos = i;
                break;
            }
        }
        if (checked_pos == checked.instructions.size()) return false;

        // Forward consumer authentication: straight-line unprefixed Ldflda tail
        // steps (with matching StructFieldTailView sites on the same slot) ending
        // directly at an unprefixed ConvU lowered to ManagedOp::AddressCast on the
        // exact same slot, with no intervening branch targets or instructions.
        bool found_conv = false;
        std::size_t c_fwd = checked_pos;
        std::size_t fwd_steps = 0;
        for (std::size_t j = pos + 1; j < code.size(); ++j) {
            if (targets.count(code[j].il_offset)) return false;
            if (!code[j].prefixes.empty()) return false;
            if (code[j].code == Code::Nop) continue;
            ++c_fwd;
            if (c_fwd >= checked.instructions.size() ||
                checked.instructions[c_fwd].op != ir::Op::Managed ||
                checked.instructions[c_fwd].y >= checked.sites.size()) {
                return false;
            }
            const auto& next_site = checked.sites[checked.instructions[c_fwd].y];
            if (next_site.il_offset != code[j].il_offset ||
                next_site.source != site.destination || next_site.destination != site.destination) {
                return false;
            }
            if (code[j].code == Code::Ldflda) {
                if (++fwd_steps > max_tail_depth ||
                    next_site.op != ManagedOp::FieldAddress ||
                    next_site.binding.service !=
                        static_cast<Index>(bcl::net10::Service::StructFieldTailView)) {
                    return false;
                }
                continue;
            }
            if (code[j].code == Code::ConvU) {
                if (next_site.op != ManagedOp::AddressCast) return false;
                found_conv = true;
                break;
            }
            return false;
        }
        if (!found_conv) return false;

        // Backward producer authentication: straight-line unprefixed Ldflda chain
        // rooted at an authentic plain unmanaged stack local (Ldloca) or 0x0f
        // pointer param/local (Ldarg / Ldloc), with no branch landing mid-chain.
        std::vector<metadata::TypeSignature> local_sigs;
        if (!parse_local_signatures(image, body.local_signature, local_sigs)) return false;
        std::size_t j = pos;
        std::size_t c_back = checked_pos;
        std::size_t back_steps = 0;
        for (;;) {
            if (targets.count(code[j].il_offset) || j == 0) return false;
            --j;
            if (!code[j].prefixes.empty()) return false;
            if (code[j].code == Code::Nop) continue;
            if (code[j].code == Code::Ldflda) {
                if (++back_steps > max_tail_depth || c_back == 0) return false;
                --c_back;
                if (checked.instructions[c_back].op != ir::Op::Managed ||
                    checked.instructions[c_back].y >= checked.sites.size()) {
                    return false;
                }
                const auto& prev_site = checked.sites[checked.instructions[c_back].y];
                if (prev_site.il_offset != code[j].il_offset ||
                    prev_site.op != ManagedOp::FieldAddress ||
                    prev_site.binding.service !=
                        static_cast<Index>(bcl::net10::Service::StructFieldTailView) ||
                    prev_site.source != site.source || prev_site.destination != site.source) {
                    return false;
                }
                continue;
            }
            if (code[j].code == Code::Ldloca) {
                if (code[j].operand >= local_sigs.size()) return false;
                const auto& ls = local_sigs[code[j].operand];
                if (ls.pinned || !ls.modifiers.empty() || !ls.children.empty() ||
                    ls.element != 0x11u || !ls.token) {
                    return false;
                }
                const auto tag = ls.token >> 24;
                if (tag != 1u && tag != 2u) return false;
                const auto ldef = scope.type(source.image, ls.token);
                return const_plain_struct_layout(table, ldef, 0).has_value();
            }
            if (code[j].code == Code::Ldarg) {
                if (!(method.flags & 0x10u) || code[j].operand >= method.parameters.size()) {
                    return false;
                }
                const auto& pt = table.type(method.parameters[code[j].operand]);
                return pt.element == 0x0fu && pt.arguments.size() == 1 &&
                       const_plain_unmanaged_active_span(table, pt.arguments.front()) > 0;
            }
            if (code[j].code == Code::Ldloc) {
                if (code[j].operand >= local_sigs.size()) return false;
                const auto& ls = local_sigs[code[j].operand];
                if (ls.pinned || !ls.modifiers.empty() || ls.element != 0x0fu ||
                    ls.children.size() != 1) {
                    return false;
                }
                const auto& ch = ls.children.front();
                if (ch.pinned || !ch.modifiers.empty() || !ch.children.empty() ||
                    ch.element != 0x11u || !ch.token) {
                    return false;
                }
                const auto tag = ch.token >> 24;
                if (tag != 1u && tag != 2u) return false;
                return const_plain_struct_layout(table, scope.type(source.image, ch.token), 0).has_value();
            }
            return false;
        }
    } catch (const Failure&) {
        return false;
    }
}

bool valid_address_cast_site(const InstantiationTable& table, MethodId caller,
                             Definition caller_definition,
                             const ir::CheckedMethod& checked,
                             const ir::ManagedSite& site,
                             bool entry) {
    try {
        const auto& method = table.method(caller);
        if (method.definition != caller_definition) return false;
        if (site.op != ManagedOp::AddressCast || !(site.binding == ir::ManagedBinding{}) ||
            site.count != 1 || site.result.kind != Kind::ByRef || !site.result.type) {
            return false;
        }
        TypeId src_type = 0;
        bool src_readonly = false;
        bool matched_root = false;
        for (const auto& root : site.roots) {
            if (root.slot != site.source) continue;
            if (matched_root || root.value.kind != Kind::ByRef || !root.value.type) {
                return false;
            }
            if (root.value.readonly_byref && !site.result.readonly_byref) return false;
            src_type = root.value.type;
            src_readonly = root.value.readonly_byref;
            matched_root = true;
        }
        (void)src_readonly;
        if (!matched_root) return false;
        if (!const_plain_unmanaged_active_span(table, src_type) ||
            !const_plain_unmanaged_active_span(table, site.result.type)) {
            return false;
        }

        const auto source = method.definition;
        const auto& scope = table.scope();
        const auto& image = scope.image(source.image);
        if (!image.method(source.token).rva) return false;
        const auto body = image.body(source.token);
        if (!body.il.size) return false;

        const auto src_elem = table.type(src_type).element;
        const auto dst_elem = table.type(site.result.type).element;
        const bool eh_ok_for_pinned = !body.has_eh ||
            (has_only_finally_clauses(body) &&
             is_fixed_integer(src_elem) && is_fixed_integer(dst_elem));

        const auto code = il::decode(body.il);
        const il::Decoded* matched = nullptr;
        for (const auto& ins : code) {
            if (ins.il_offset == site.il_offset) {
                matched = &ins;
                break;
            }
        }
        if (!matched || !matched->prefixes.empty()) return false;

        const Index arg_count = checked.argument_count;
        const Index frame = arg_count + checked.local_count;
        auto local_is_unmanaged_ptr = [&](Index local_idx) -> bool {
            std::vector<metadata::TypeSignature> local_sigs;
            if (!parse_local_signatures(image, body.local_signature, local_sigs)) return false;
            if (local_idx >= local_sigs.size()) return false;
            const auto& ls = local_sigs[local_idx];
            if (ls.pinned || !ls.modifiers.empty() || ls.element != 0x0fu ||
                ls.children.size() != 1) {
                return false;
            }
            const auto& ch = ls.children.front();
            return !ch.pinned && ch.modifiers.empty();
        };

        // Stack-form (ConvU): source == destination >= frame.
        if (site.source == site.destination && site.source >= frame) {
            return matched->code == Code::ConvU && eh_ok_for_pinned;
        }
        // Store-form (Stloc to 0x0f pointer local): source >= frame, arg_count <= destination < frame.
        if (site.source >= frame && site.destination >= arg_count && site.destination < frame) {
            return eh_ok_for_pinned && matched->code == Code::Stloc &&
                   matched->operand == site.destination - arg_count &&
                   local_is_unmanaged_ptr(matched->operand);
        }
        // Load-form (Ldarg of 0x0f static param or Ldloc of 0x0f local): source < frame, destination >= frame.
        if (site.source < frame && site.destination >= frame) {
            if (body.has_eh) return false;
            if (site.source < arg_count) {
                if (entry || !(method.flags & 0x10u) || matched->code != Code::Ldarg ||
                    matched->operand != site.source || matched->operand >= method.parameters.size()) {
                    return false;
                }
                const auto& pt = table.type(method.parameters[matched->operand]);
                return pt.element == 0x0fu && pt.arguments.size() == 1 &&
                       const_plain_unmanaged_active_span(table, pt.arguments.front()) > 0;
            }
            return matched->code == Code::Ldloc &&
                   matched->operand == site.source - arg_count &&
                   local_is_unmanaged_ptr(matched->operand);
        }
        return false;
    } catch (const Failure&) {
        return false;
    }
}

}  // namespace novaclr::prepare
