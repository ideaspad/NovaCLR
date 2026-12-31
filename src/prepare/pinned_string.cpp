#include "pinned_string.h"

#include "bcl/net10/core_bootstrap.h"
#include "bcl/net10/service_catalog.h"
#include "bcl/net10/span_return.h"
#include "bcl/net10/string_constructor.h"
#include "il/decode.h"
#include "types/assignability.h"
#include "types/pinned_local.h"
#include "types/signature_modifiers.h"

#include <algorithm>
#include <deque>
#include <initializer_list>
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
using types::InstantiationTable;
using types::MethodId;
using types::TypeId;

constexpr std::size_t max_conv_origins = 32;
constexpr unsigned max_sig_depth = 8;
constexpr unsigned max_helper_depth = 4;

void charge(Index& remaining, std::uint64_t amount) {
    if (amount > remaining) {
        throw Failure{Error::LimitExceeded, "Pinned string analysis work limit exceeded"};
    }
    remaining -= static_cast<Index>(amount);
}

bool is_fixed_primitive(std::uint8_t element) noexcept {
    return element >= 2 && element <= 11;
}

std::uint8_t normalized_primitive(std::uint8_t element) noexcept {
    return element == 2 ? 5 : element == 3 ? 7 : element;
}

bool compatible_primitive_access(std::uint8_t storage_elem, std::uint8_t access_elem) noexcept {
    if (!is_fixed_primitive(storage_elem) || !is_fixed_primitive(access_elem)) return false;
    return (normalized_primitive(storage_elem) & ~1u) == (normalized_primitive(access_elem) & ~1u);
}

bool is_pinned_char_byref(const metadata::TypeSignature& sig) noexcept {
    if (!sig.pinned || !sig.modifiers.empty() || sig.element != 0x10 || sig.children.size() != 1) {
        return false;
    }
    const auto& child = sig.children.front();
    return !child.pinned && child.modifiers.empty() && child.children.empty() && child.element == 3;
}

bool is_core_framework(const types::BindingScope& scope, Index image) noexcept {
    const auto core = scope.core_library();
    return core && *core == image && scope.is_framework(image);
}

// Resolve a primitive T* local signature (including MVAR/VAR in generic helpers)
// to its closed primitive pointee TypeId, or 0 if not a fixed primitive pointer.
TypeId primitive_pointer_target(InstantiationTable& table, MethodId caller,
                                const metadata::TypeSignature& sig) {
    if (sig.pinned || !sig.modifiers.empty() || sig.element != 0x0f || sig.children.size() != 1) {
        return 0;
    }
    const auto& child = sig.children.front();
    if (child.pinned || !child.modifiers.empty() || !child.children.empty()) return 0;
    if (is_fixed_primitive(child.element)) {
        return table.primitive(child.element);
    }
    const auto& method = table.method(caller);
    TypeId resolved = 0;
    if (child.element == 0x1e && child.index < method.arguments.size()) {
        resolved = method.arguments[child.index];
    } else if (child.element == 0x13) {
        const auto& owner_args = table.type(method.owner).arguments;
        if (child.index < owner_args.size()) resolved = owner_args[child.index];
    }
    return resolved && is_fixed_primitive(table.type(resolved).element) ? resolved : 0;
}

// Resolve a closed PTR TypeId (from a method parameter or return) to its closed
// primitive pointee TypeId, or 0 if not a fixed primitive pointer.
TypeId closed_primitive_pointer_target(const InstantiationTable& table, TypeId id) noexcept {
    if (!id) return 0;
    const auto& t = table.type(id);
    if (t.element != 0x0f || t.arguments.size() != 1) return 0;
    const auto pointee = t.arguments.front();
    return pointee && is_fixed_primitive(table.type(pointee).element) ? pointee : 0;
}

TypeId close_ordinary_local(InstantiationTable& table, MethodId caller,
                            const metadata::TypeSignature& sig, unsigned depth = 0) {
    if (depth > max_sig_depth) return 0;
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

bool is_get_pinnable_reference_const(const InstantiationTable& table, MethodId target) {
    const auto& method = table.method(target);
    const auto def = method.definition;
    const auto& scope = table.scope();
    if (!is_core_framework(scope, def.image) || (method.flags & 0x10) ||
        !method.parameters.empty() || !method.arguments.empty() || !method.read_only_index) {
        return false;
    }
    const auto& owner = table.type(method.owner);
    const auto& result = table.type(method.result);
    if (owner.element != 0x0e || result.element != 0x10 || result.arguments.size() != 1 ||
        table.type(result.arguments.front()).element != 3) {
        return false;
    }
    const auto& image = scope.image(def.image);
    const auto info = image.method(def.token);
    if (!info.rva || info.name != "GetPinnableReference") return false;
    const auto body = image.body(def.token);
    if (body.has_eh || body.local_signature) return false;
    const auto code = il::decode(body.il);
    if (code.size() != 3 || code[0].code != Code::Ldarg || code[0].operand != 0 ||
        code[1].code != Code::Ldflda || code[2].code != Code::Ret ||
        !code[0].prefixes.empty() || !code[1].prefixes.empty() || !code[2].prefixes.empty()) {
        return false;
    }
    const auto field_tok = code[1].operand;
    if ((field_tok >> 24) != 4) return false;
    const auto& rows = image.tables();
    const auto name = rows.string(rows.column(field_tok, 1));
    const auto sig = rows.blob(rows.column(field_tok, 2));
    return name == "_firstChar" && sig.size == 2 && sig.data[0] == 6 && sig.data[1] == 3;
}

bool is_copy_block_unaligned_const(const InstantiationTable& table, MethodId target) {
    const auto& method = table.method(target);
    const auto def = method.definition;
    const auto& scope = table.scope();
    if (!is_core_framework(scope, def.image) || !(method.flags & 0x10) ||
        !method.arguments.empty() || method.parameters.size() != 3 ||
        table.type(method.result).element != 1) {
        return false;
    }
    const auto& image = scope.image(def.image);
    const auto info = image.method(def.token);
    const auto unsafe_type = scope.find_type(def.image, "System.Runtime.CompilerServices", "Unsafe");
    constexpr std::uint8_t expected_sig[] = {0x00, 0x03, 0x01, 0x10, 0x05, 0x10, 0x05, 0x09};
    return info.owner == unsafe_type.token && info.name == "CopyBlockUnaligned" &&
           info.flags == 0x96 && info.signature.size == sizeof(expected_sig) &&
           std::equal(expected_sig, expected_sig + sizeof(expected_sig), info.signature.data);
}

bool has_closed_primitive_ptr_param(const InstantiationTable& table, MethodId target) noexcept {
    const auto& method = table.method(target);
    bool found = false;
    for (const auto p : method.parameters) {
        if (table.type(p).element == 0x0f) {
            if (!closed_primitive_pointer_target(table, p)) return false;
            found = true;
        }
    }
    return found;
}

bool matches_plain_method_operand(const types::BindingScope& scope, Index image_idx,
                                  Index operand, Definition expected) {
    const auto tag = operand >> 24;
    if (tag == 6u) {
        return scope.method(image_idx, operand) == expected;
    }
    if (tag == 10u) {
        const auto parent_tag = scope.image(image_idx).tables().column(operand, 0) & 7u;
        if (parent_tag <= 1u) {
            return scope.method(image_idx, operand) == expected;
        }
    }
    return false;
}

bool is_eligible_pointer_helper_sig(const InstantiationTable& table, MethodId target,
                                    bool& has_ptr_param) {
    has_ptr_param = false;
    const auto& method = table.method(target);
    const auto def = method.definition;
    const auto& scope = table.scope();
    if (!is_core_framework(scope, def.image) || !(method.flags & 0x10) || method.vararg) {
        return false;
    }
    const auto& image = scope.image(def.image);
    if (!image.method(def.token).rva) return false;
    const auto body = image.body(def.token);
    if (body.has_eh) return false;
    for (const auto p : method.parameters) {
        const auto& pt = table.type(p);
        if (pt.element == 0x0f) {
            if (!closed_primitive_pointer_target(table, p)) return false;
            has_ptr_param = true;
        }
    }
    if (!has_ptr_param) return false;
    const auto& rt = table.type(method.result);
    if (rt.element == 0x0f) {
        return closed_primitive_pointer_target(table, method.result) != 0;
    }
    return rt.element != 0x10 && rt.element != 0x16 && !types::is_byref_like(table, method.result);
}

ValueType describe_non_pointer_type(const InstantiationTable& table, TypeId id) {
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
        if (types::is_byref_like(table, id)) return {};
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

enum class Mode : std::uint8_t {
    ReadOnlyString,
    FreshStringWrite,
    PointerHelper,
    ReadOnlyPointerHelper
};

enum class ValKind : std::uint8_t {
    Uninit,
    Scalar,
    ZeroConst,
    FreshString,
    ManagedByRef,
    StackPrimByRef,
    PinnedRef,
    Pointer,
    NullPtr
};

struct AbsVal {
    ValKind kind = ValKind::Scalar;
    TypeId element = 0;
    bool writable = false;
    std::set<Index> origins;
    std::set<Index> scale_origins;

    AbsVal() = default;
    AbsVal(ValKind k, TypeId e, bool w, std::set<Index> o = {}, std::set<Index> so = {})
        : kind(k), element(e), writable(w), origins(std::move(o)), scale_origins(std::move(so)) {}

    bool operator==(const AbsVal& o) const noexcept {
        return kind == o.kind && element == o.element && writable == o.writable &&
               origins == o.origins && scale_origins == o.scale_origins;
    }
    bool is_non_pointer() const noexcept {
        return kind == ValKind::Scalar || kind == ValKind::ZeroConst ||
               kind == ValKind::FreshString || kind == ValKind::ManagedByRef ||
               kind == ValKind::StackPrimByRef;
    }
    bool is_pointer_like() const noexcept {
        return kind == ValKind::Pointer || kind == ValKind::NullPtr;
    }
};

struct ConvConstraint {
    bool is_null = false;
    bool used_as_pointer = false;
    bool used_as_scalar = false;
    TypeId element = 0;
    bool writable = false;
};

struct FlowState {
    std::vector<AbsVal> args;
    std::vector<AbsVal> locals;
    std::vector<AbsVal> stack;

    bool operator==(const FlowState& o) const noexcept {
        return args == o.args && locals == o.locals && stack == o.stack;
    }
};

bool merge_val(const AbsVal& a, const AbsVal& b, AbsVal& out) {
    if (a == b) {
        out = a;
        return true;
    }
    if (a.kind == ValKind::Uninit || b.kind == ValKind::Uninit) {
        out = {ValKind::Uninit, 0, false, {}};
        return true;
    }
    if (a.kind == ValKind::ManagedByRef && b.kind == ValKind::ManagedByRef &&
        a.element == b.element && a.writable == b.writable) {
        out = a;
        return true;
    }
    if (a.kind == ValKind::StackPrimByRef && b.kind == ValKind::StackPrimByRef &&
        a.element == b.element && !a.writable && !b.writable) {
        out = a;
        return true;
    }
    if (a.is_non_pointer() && b.is_non_pointer()) {
        out = {ValKind::Scalar, 0, false, {}, a.scale_origins};
        out.scale_origins.insert(b.scale_origins.begin(), b.scale_origins.end());
        return out.scale_origins.size() <= max_conv_origins;
    }
    if (a.kind == ValKind::NullPtr && b.kind == ValKind::NullPtr) {
        out = a;
        out.origins.insert(b.origins.begin(), b.origins.end());
        return out.origins.size() <= max_conv_origins;
    }
    if ((a.kind == ValKind::NullPtr && b.kind == ValKind::Pointer) ||
        (a.kind == ValKind::Pointer && b.kind == ValKind::NullPtr)) {
        const auto& ptr = a.kind == ValKind::Pointer ? a : b;
        const auto& nul = a.kind == ValKind::NullPtr ? a : b;
        out = ptr;
        out.origins.insert(nul.origins.begin(), nul.origins.end());
        return out.origins.size() <= max_conv_origins;
    }
    if (a.kind == ValKind::Pointer && b.kind == ValKind::Pointer) {
        if (a.writable != b.writable) return false;
        if (a.element && b.element && a.element != b.element) return false;
        out = a;
        if (!out.element) out.element = b.element;
        out.origins.insert(b.origins.begin(), b.origins.end());
        return out.origins.size() <= max_conv_origins;
    }
    if (a.kind == ValKind::PinnedRef && b.kind == ValKind::PinnedRef) {
        if (a.writable != b.writable || a.element != b.element) return false;
        out = a;
        return true;
    }
    // Pinned local assigned PinnedRef on one arm and NullPtr on another becomes
    // unreadable (Uninit) at the join, preventing reading a possibly-null pin.
    if ((a.kind == ValKind::PinnedRef && b.kind == ValKind::NullPtr) ||
        (a.kind == ValKind::NullPtr && b.kind == ValKind::PinnedRef)) {
        out = {ValKind::Uninit, 0, false, {}};
        return true;
    }
    return false;
}

bool merge_state(FlowState& dst, const FlowState& src, bool& changed) {
    if (dst.args.size() != src.args.size() || dst.locals.size() != src.locals.size() ||
        dst.stack.size() != src.stack.size()) {
        return false;
    }
    auto join_vec = [&](std::vector<AbsVal>& d, const std::vector<AbsVal>& s) {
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
    case Code::StindI1: is_store = true; return 4;
    case Code::StindI2: is_store = true; return 6;
    case Code::StindI4: is_store = true; return 8;
    case Code::StindI8: is_store = true; return 10;
    default: return 0;
    }
}

bool properly_nested(Index a_start, Index a_end, Index b_start, Index b_end) noexcept {
    return a_end <= b_start || b_end <= a_start ||
           (a_start <= b_start && b_end <= a_end) ||
           (b_start <= a_start && a_end <= b_end);
}

bool has_only_finally_clauses(const metadata::MethodBody& body) noexcept {
    if (!body.has_eh) return true;
    if (body.clauses.empty() || !body.il.size) return false;
    for (std::size_t i = 0; i < body.clauses.size(); ++i) {
        const auto& c = body.clauses[i];
        if (c.flags != 2 || !c.try_length || !c.handler_length) return false;
        if (c.try_offset > body.il.size || c.try_length > body.il.size - c.try_offset) return false;
        if (c.handler_offset > body.il.size || c.handler_length > body.il.size - c.handler_offset) return false;
        const Index t_end = c.try_offset + c.try_length;
        const Index h_end = c.handler_offset + c.handler_length;
        if (!(t_end <= c.handler_offset || h_end <= c.try_offset)) return false;
        for (std::size_t j = 0; j < i; ++j) {
            const auto& p = body.clauses[j];
            const Index pt_end = p.try_offset + p.try_length;
            const Index ph_end = p.handler_offset + p.handler_length;
            if (p.handler_offset == c.handler_offset ||
                !properly_nested(p.try_offset, pt_end, c.try_offset, t_end) ||
                !properly_nested(p.handler_offset, ph_end, c.handler_offset, h_end) ||
                !properly_nested(p.try_offset, pt_end, c.handler_offset, h_end) ||
                !properly_nested(p.handler_offset, ph_end, c.try_offset, t_end)) {
                return false;
            }
        }
    }
    return true;
}

bool has_pinned_char_local_const(const InstantiationTable& table, MethodId caller) {
    const auto locals = types::declared_locals(table, caller).parameters;
    return std::any_of(locals.begin(), locals.end(), is_pinned_char_byref);
}

bool has_fast_allocate_call_const(const InstantiationTable& table, MethodId caller) {
    const auto def = table.method(caller).definition;
    const auto& scope = table.scope();
    if (!is_core_framework(scope, def.image)) return false;
    const auto body = scope.image(def.image).body(def.token);
    if (body.has_eh) return false;
    for (const auto& ins : il::decode(body.il)) {
        if (ins.code == Code::Call && ins.prefixes.empty() && (ins.operand >> 24) == 6 &&
            bcl::net10::matches_string_allocator(scope, {def.image, ins.operand})) {
            return true;
        }
    }
    return false;
}

}  // namespace

bool PinnedStringView::allows_pointer_arithmetic(Index il_offset, bool scale) const {
    if (!active_) return false;
    return scale ? scale_offsets_.count(il_offset) != 0 : pointer_arith_offsets_.count(il_offset) != 0;
}

std::optional<ValueType> PinnedStringView::parameter(Index index) const {
    const auto it = parameters_.find(index);
    return it == parameters_.end() ? std::nullopt : std::optional<ValueType>{it->second};
}

std::optional<ValueType> PinnedStringView::result() const {
    return result_;
}

std::optional<ValueType> PinnedStringView::projected_local(Index index) const {
    const auto it = projected_locals_.find(index);
    return it == projected_locals_.end() ? std::nullopt : std::optional<ValueType>{it->second};
}

ValueType PinnedStringView::convert(Index il_offset, ValueType source) const {
    const auto it = conversions_.find(il_offset);
    if (it == conversions_.end()) return {};
    if (it->second.null_const) {
        return source.kind == Kind::I32 ? it->second.target : ValueType{};
    }
    if (source.kind != Kind::ByRef || !source.type) return {};
    if (source.readonly_byref && !it->second.target.readonly_byref) return {};
    return it->second.target;
}

ValueType PinnedStringView::load(Index il_offset, ValueType source, std::uint8_t element) const {
    if (!active_) return {};
    const auto it = loads_.find(il_offset);
    if (it == loads_.end()) return {};
    if (source.kind != Kind::ByRef || !source.readonly_byref ||
        source.type != it->second.source_element ||
        element != it->second.access_element) {
        return {};
    }
    return it->second.result;
}

std::optional<ManagedBinding> PinnedStringView::binding(ManagedOp op, Index token, Index offset) const {
    const auto it = bindings_.find(offset);
    if (it == bindings_.end() || it->second.op != op || it->second.token != token) {
        return std::nullopt;
    }
    return it->second.binding;
}

bool PinnedStringView::is_pointer_helper_call(Index offset) const {
    const auto it = bindings_.find(offset);
    return it != bindings_.end() && it->second.helper_call;
}

struct PinnedStringProver {
    struct ActiveGuard {
        std::set<MethodId>& set;
        MethodId id;
        ~ActiveGuard() { set.erase(id); }
    };

    static PinnedStringView prove_impl(InstantiationTable& table, MethodId caller,
                                       bool entry, Index& remaining, unsigned depth,
                                       std::set<MethodId>& active_stack,
                                       bool require_readonly_helper) {
        if (depth > max_helper_depth || !active_stack.insert(caller).second) return {};
        const ActiveGuard guard{active_stack, caller};

        const auto& method = table.method(caller);
        const auto source = method.definition;
        const auto& scope = table.scope();
        const auto& image = scope.image(source.image);
        if (!image.method(source.token).rva || method.vararg) return {};
        const auto body = image.body(source.token);
        if (!body.il.size || (body.has_eh && !has_only_finally_clauses(body))) return {};

        const bool core_fw = is_core_framework(scope, source.image);
        const bool is_static = (method.flags & 0x10) != 0;

        bool sig_has_ptr = table.type(method.result).element == 0x0f;
        for (const auto p : method.parameters) {
            if (table.type(p).element == 0x0f) sig_has_ptr = true;
        }

        Mode mode = Mode::ReadOnlyString;
        std::map<Index, TypeId> param_ptrs;
        TypeId result_ptr = 0;

        if (sig_has_ptr) {
            if (entry || !core_fw || body.has_eh ||
                (method.flags & 0x440u) || (method.flags & 0x1800u) == 0x1800u) {
                return {};
            }
            if (!is_static && (table.is_value_type(method.owner) ||
                               table.type(method.owner).open_definition)) {
                return {};
            }
            const Index slot_base = is_static ? 0u : 1u;
            for (Index i = 0; i < method.parameters.size(); ++i) {
                const auto& pt = table.type(method.parameters[i]);
                if (pt.element == 0x0f) {
                    const auto target = closed_primitive_pointer_target(table, method.parameters[i]);
                    if (!target) return {};
                    param_ptrs.emplace(slot_base + i, target);
                }
            }
            if (param_ptrs.empty()) return {};
            const auto& rt = table.type(method.result);
            const bool can_be_readonly =
                rt.element != 0x0f && rt.element != 0x10 && rt.element != 0x16 &&
                !types::is_byref_like(table, method.result);
            if (require_readonly_helper || !is_static) {
                if (!can_be_readonly) return {};
                mode = Mode::ReadOnlyPointerHelper;
            } else {
                if (can_be_readonly) {
                    auto ro = prove_mode(table, caller, Mode::ReadOnlyPointerHelper,
                                         param_ptrs, 0, remaining, depth, active_stack);
                    if (ro.active()) return ro;
                }
                if (rt.element == 0x0f) {
                    result_ptr = closed_primitive_pointer_target(table, method.result);
                    if (!result_ptr) return {};
                } else if (rt.element == 0x10 || rt.element == 0x16 ||
                           types::is_byref_like(table, method.result)) {
                    return {};
                }
                mode = Mode::PointerHelper;
            }
        } else if (require_readonly_helper) {
            return {};
        }

        return prove_mode(table, caller, mode, param_ptrs, result_ptr, remaining, depth, active_stack);
    }

    static PinnedStringView prove_mode(InstantiationTable& table, MethodId caller,
                                       Mode mode, const std::map<Index, TypeId>& param_ptrs,
                                       TypeId result_ptr, Index& remaining, unsigned depth,
                                       std::set<MethodId>& active_stack) {
        const auto& method = table.method(caller);
        const auto source = method.definition;
        const auto& scope = table.scope();
        const auto& image = scope.image(source.image);
        const auto body = image.body(source.token);
        const bool core_fw = is_core_framework(scope, source.image);
        const bool is_static = (method.flags & 0x10) != 0;
        const Index arg_count = static_cast<Index>(method.parameters.size()) + (is_static ? 0u : 1u);
        const bool is_helper_mode =
            (mode == Mode::PointerHelper || mode == Mode::ReadOnlyPointerHelper);

        // Parse declared locals without calling table.locals().
        std::vector<metadata::TypeSignature> raw_locals;
        if (body.local_signature) {
            raw_locals = types::declared_locals(table, caller).parameters;
        }
        const Index local_count = static_cast<Index>(raw_locals.size());
        std::vector<bool> local_is_pinned(local_count, false);
        std::vector<TypeId> local_ptr_elem(local_count, 0);
        std::vector<TypeId> ordinary_locals(local_count, 0);
        bool any_pinned_char = false;
        bool any_ptr_local = false;

        for (Index i = 0; i < local_count; ++i) {
            if (is_pinned_char_byref(raw_locals[i])) {
                if (is_helper_mode) return {};
                local_is_pinned[i] = true;
                any_pinned_char = true;
            } else if (const auto ptr_target = primitive_pointer_target(table, caller, raw_locals[i])) {
                local_ptr_elem[i] = ptr_target;
                any_ptr_local = true;
            } else {
                const auto closed = close_ordinary_local(table, caller, raw_locals[i]);
                if (!closed) return {};
                ordinary_locals[i] = closed;
            }
        }

        if (!is_helper_mode) {
            const auto res_elem = table.type(method.result).element;
            if (res_elem == 0x0f || res_elem == 0x10 || res_elem == 0x16) return {};
            if (!any_pinned_char) {
                if (!core_fw || body.has_eh || any_ptr_local ||
                    types::is_byref_like(table, method.result)) {
                    return {};
                }
            }
        }

        charge(remaining, static_cast<std::uint64_t>(body.il.size) + local_count + 1);
        const auto code = il::decode(body.il);
        if (code.empty()) return {};

        if (!is_helper_mode && !any_pinned_char) {
            bool has_convu = false;
            bool has_call = false;
            for (const auto& ins : code) {
                if (ins.code == Code::ConvU && ins.prefixes.empty()) has_convu = true;
                if (ins.code == Code::Call && ins.prefixes.empty()) has_call = true;
            }
            if (!has_convu || !has_call) return {};
        }

        // Identify Mode B (FreshStringWrite) vs Mode A (ReadOnlyString).
        if (!is_helper_mode && any_pinned_char && core_fw && table.type(method.result).element == 0x0e) {
            bool has_alloc = false;
            for (const auto& ins : code) {
                if (bcl::net10::concat_allocator(table, caller, ins.il_offset)) {
                    has_alloc = true;
                    break;
                }
            }
            if (has_alloc) {
                if (body.has_eh) return {};
                for (Index i = 0; i < local_count; ++i) {
                    if (local_ptr_elem[i] && table.type(local_ptr_elem[i]).element != 3) {
                        return {};
                    }
                }
                mode = Mode::FreshStringWrite;
            }
        }

        const bool is_readonly_mode =
            (mode == Mode::ReadOnlyString || mode == Mode::ReadOnlyPointerHelper);

    const TypeId char_t = table.primitive(3);
    const TypeId byte_t = table.primitive(5);
    const TypeId u32_t = table.primitive(9);
    const TypeId string_t = table.core_type("String");

    // Map IL offsets -> instruction indices and identify branch targets.
    std::map<Index, std::size_t> offset_to_index;
    for (std::size_t i = 0; i < code.size(); ++i) {
        offset_to_index.emplace(code[i].il_offset, i);
    }
    std::set<std::size_t> branch_targets;
    for (const auto& ins : code) {
        if ((ins.code >= Code::Br && ins.code <= Code::BltUn) || ins.code == Code::Leave) {
            const auto it = offset_to_index.find(ins.operand);
            if (it == offset_to_index.end()) return {};
            branch_targets.insert(it->second);
        } else if (ins.code == Code::Switch) {
            for (const auto t : ins.targets) {
                const auto it = offset_to_index.find(t);
                if (it == offset_to_index.end()) return {};
                branch_targets.insert(it->second);
            }
        }
    }

    struct FinallyClause {
        Index try_offset = 0;
        Index try_end = 0;
        Index handler_offset = 0;
        Index handler_end = 0;
        std::size_t handler_idx = 0;

        bool in_try(Index off) const noexcept { return off >= try_offset && off < try_end; }
        bool in_handler(Index off) const noexcept { return off >= handler_offset && off < handler_end; }
    };
    std::vector<FinallyClause> finally_clauses;
    if (body.has_eh) {
        finally_clauses.reserve(body.clauses.size());
        for (const auto& c : body.clauses) {
            const Index t_end = c.try_offset + c.try_length;
            const Index h_end = c.handler_offset + c.handler_length;
            const auto t_it = offset_to_index.find(c.try_offset);
            const auto h_it = offset_to_index.find(c.handler_offset);
            if (t_it == offset_to_index.end() || h_it == offset_to_index.end()) return {};
            if (t_end != body.il.size && !offset_to_index.count(t_end)) return {};
            if (h_end != body.il.size && !offset_to_index.count(h_end)) return {};
            branch_targets.insert(t_it->second);
            branch_targets.insert(h_it->second);
            finally_clauses.push_back({c.try_offset, t_end, c.handler_offset, h_end, h_it->second});
        }
    }

    auto valid_branch_edge = [&](Index from_off, Index to_off) -> bool {
        for (const auto& cl : finally_clauses) {
            const bool f_try = cl.in_try(from_off);
            const bool t_try = cl.in_try(to_off);
            if (f_try && !t_try) return false;
            if (!f_try && t_try && to_off != cl.try_offset) return false;
            if (cl.in_handler(from_off) != cl.in_handler(to_off)) return false;
        }
        return true;
    };

    auto enclosing_handler = [&](Index off) -> std::size_t {
        std::size_t best = SIZE_MAX;
        Index best_len = UINT32_MAX;
        for (std::size_t i = 0; i < finally_clauses.size(); ++i) {
            const auto& cl = finally_clauses[i];
            if (cl.in_handler(off)) {
                const Index len = cl.handler_end - cl.handler_offset;
                if (best == SIZE_MAX || len < best_len) {
                    best = i;
                    best_len = len;
                }
            }
        }
        return best;
    };

    std::vector<std::set<std::size_t>> handler_continuations(finally_clauses.size());
    std::vector<std::optional<FlowState>> endfinally_states(finally_clauses.size());

    // Pre-seed exceptional-unwind edges: when an inner finally finishes with endfinally during an
    // unwind (even with zero leave edges exiting the outer try), control flows to the next
    // enclosing outer try's finally handler.
    for (std::size_t i = 0; i < finally_clauses.size(); ++i) {
        const auto& inner = finally_clauses[i];
        const Index inner_len = inner.try_end - inner.try_offset;
        std::size_t best_outer = SIZE_MAX;
        Index best_len = UINT32_MAX;
        for (std::size_t j = 0; j < finally_clauses.size(); ++j) {
            if (j == i) continue;
            const auto& outer = finally_clauses[j];
            if (!outer.in_try(inner.try_offset) || inner.try_end > outer.try_end) continue;
            if (outer.in_handler(inner.try_offset)) continue;
            const Index outer_len = outer.try_end - outer.try_offset;
            if (outer_len < inner_len || (outer_len == inner_len && j < i)) continue;
            if (best_outer == SIZE_MAX || outer_len < best_len ||
                (outer_len == best_len && j < best_outer)) {
                best_outer = j;
                best_len = outer_len;
            }
        }
        if (best_outer != SIZE_MAX) {
            handler_continuations[i].insert(finally_clauses[best_outer].handler_idx);
        }
    }

    // Track conv.u constraints, pointer-arithmetic offsets, reinterpret loads, and bindings.
    std::map<Index, ConvConstraint> convs;
    std::map<Index, PinnedStringView::LoadSite> reinterpret_loads;
    std::set<Index> non_reinterpret_load_offsets;
    std::map<Index, PinnedStringView::BoundSite> bindings;
    std::set<Index> pointer_arith_offsets;
    std::set<Index> non_pointer_arith_offsets;
    std::set<Index> scale_offsets;
    std::map<std::size_t, std::vector<Index>> helper_ptr_args;
    std::map<MethodId, PinnedStringView> ro_helper_cache;
    std::vector<bool> pinned_written_real(local_count, false);
    bool saw_string_pin = false;
    bool saw_string_fill = false;
    bool saw_ro_helper_call = false;

    auto constrain_origins = [&](const std::set<Index>& origins, TypeId elem, bool writable,
                                 bool allow_width_compat = false) -> bool {
        if (!elem || !is_fixed_primitive(table.type(elem).element)) return false;
        const auto elem_code = table.type(elem).element;
        for (const auto off : origins) {
            auto& c = convs[off];
            if (c.used_as_scalar) return false;
            if (c.used_as_pointer) {
                if (c.writable != writable) return false;
                if (c.element != elem) {
                    if (!allow_width_compat ||
                        !compatible_primitive_access(table.type(c.element).element, elem_code)) {
                        return false;
                    }
                }
            } else {
                c.used_as_pointer = true;
                c.element = elem;
                c.writable = writable;
            }
        }
        return true;
    };

    auto mark_scalar_origins = [&](const AbsVal& v) -> bool {
        if (v.kind != ValKind::NullPtr) return v.is_non_pointer();
        for (const auto off : v.origins) {
            auto& c = convs[off];
            if (c.used_as_pointer) return false;
            c.used_as_scalar = true;
        }
        return true;
    };

    auto record_binding = [&](Index off, ManagedOp op, Index tok, const ManagedBinding& b,
                              bool helper_call = false) -> bool {
        const auto it = bindings.find(off);
        if (it == bindings.end()) {
            bindings.emplace(off, PinnedStringView::BoundSite{op, tok, b, helper_call});
            return true;
        }
        return it->second.op == op && it->second.token == tok &&
               it->second.binding == b && it->second.helper_call == helper_call;
    };

    // Initial CFG state at instruction 0.
    FlowState init;
    init.args.assign(arg_count, {ValKind::Scalar, 0, false, {}});
    const bool ptr_param_writable = (mode == Mode::PointerHelper);
    for (const auto& [pidx, elem] : param_ptrs) {
        init.args[pidx] = {ValKind::Pointer, elem, ptr_param_writable, {}};
    }
    init.locals.assign(local_count, {ValKind::Scalar, 0, false, {}});
    for (Index i = 0; i < local_count; ++i) {
        if (local_is_pinned[i] || local_ptr_elem[i]) {
            init.locals[i] = {ValKind::Uninit, 0, false, {}};
        }
    }

    std::vector<std::optional<FlowState>> states(code.size());
    std::vector<bool> in_queue(code.size(), false);
    std::deque<std::size_t> work;
    states[0] = init;
    in_queue[0] = true;
    work.push_back(0);

    auto propagate = [&](std::size_t next_idx, const FlowState& st) -> bool {
        if (next_idx >= code.size()) return false;
        if (!states[next_idx]) {
            states[next_idx] = st;
            if (!in_queue[next_idx]) {
                in_queue[next_idx] = true;
                work.push_back(next_idx);
            }
            return true;
        }
        bool changed = false;
        if (!merge_state(*states[next_idx], st, changed)) return false;
        if (changed && !in_queue[next_idx]) {
            in_queue[next_idx] = true;
            work.push_back(next_idx);
        }
        return true;
    };

    while (!work.empty()) {
        const auto idx = work.front();
        work.pop_front();
        in_queue[idx] = false;
        charge(remaining, static_cast<std::uint64_t>(arg_count) + local_count + 4);

        const auto& ins = code[idx];
        FlowState st = *states[idx];

        // Any instruction inside a try region may fault into every enclosing finally handler
        // with an empty stack. Joining all try states prevents a finally handler from reading
        // pinned/pointer locals that were not definitely initialized prior to entering try.
        if (!finally_clauses.empty()) {
            bool in_any_try = false;
            for (const auto& cl : finally_clauses) {
                if (cl.in_try(ins.il_offset)) {
                    in_any_try = true;
                    break;
                }
            }
            if (in_any_try) {
                FlowState eh_st = st;
                eh_st.stack.clear();
                for (const auto& cl : finally_clauses) {
                    if (cl.in_try(ins.il_offset)) {
                        charge(remaining, 1);
                        if (!propagate(cl.handler_idx, eh_st)) return {};
                    }
                }
            }
        }

        auto pop = [&](AbsVal& out) -> bool {
            if (st.stack.empty()) return false;
            out = std::move(st.stack.back());
            st.stack.pop_back();
            return true;
        };
        auto push = [&](AbsVal v) -> bool {
            if (st.stack.size() >= body.max_stack) return false;
            st.stack.push_back(std::move(v));
            return true;
        };
        auto require_non_ptr_pop = [&]() -> bool {
            AbsVal v;
            return pop(v) && mark_scalar_origins(v);
        };

        const bool has_prefixes = !ins.prefixes.empty();
        bool terminal = false;
        bool jumped = false;

        switch (ins.code) {
        case Code::Nop:
        case Code::Break:
            if (has_prefixes) return {};
            break;

        case Code::LdcI4:
            if (has_prefixes) return {};
            if (!push({ins.operand == 0 ? ValKind::ZeroConst : ValKind::Scalar, 0, false, {}})) return {};
            break;

        case Code::LdcI8:
        case Code::LdcR4:
        case Code::LdcR8:
        case Code::Ldnull:
        case Code::Ldstr:
        case Code::Ldtoken:
        case Code::Sizeof:
        case Code::Ldftn:
            if (has_prefixes) return {};
            if (!push({ValKind::Scalar, 0, false, {}})) return {};
            break;

        case Code::Ldvirtftn:
            if (has_prefixes || !require_non_ptr_pop() || !push({ValKind::Scalar, 0, false, {}})) return {};
            break;

        case Code::Dup: {
            if (has_prefixes || st.stack.empty()) return {};
            if (!push(st.stack.back())) return {};
            break;
        }
        case Code::Pop: {
            if (has_prefixes) return {};
            AbsVal v;
            if (!pop(v)) return {};
            if (v.kind == ValKind::NullPtr) {
                if (!mark_scalar_origins(v)) return {};
            }
            // Popping a Pointer returned by e.g. UInt32ToDecChars<char> is fine
            // (its origins were already constrained by its producer/callee).
            break;
        }

        case Code::Ldarg: {
            if (has_prefixes || ins.operand >= arg_count) return {};
            const auto& v = st.args[ins.operand];
            if (v.kind == ValKind::Uninit) return {};
            if (!push(v)) return {};
            break;
        }
        case Code::Starg: {
            if (has_prefixes || ins.operand >= arg_count) return {};
            AbsVal v;
            if (!pop(v)) return {};
            const auto pit = param_ptrs.find(ins.operand);
            if (pit != param_ptrs.end()) {
                const bool writable = (mode == Mode::PointerHelper);
                if (v.kind == ValKind::Pointer) {
                    if (v.writable != writable || (v.element && v.element != pit->second)) return {};
                    if (!constrain_origins(v.origins, pit->second, writable)) return {};
                    st.args[ins.operand] = {ValKind::Pointer, pit->second, writable, v.origins};
                } else if (v.kind == ValKind::NullPtr) {
                    if (!constrain_origins(v.origins, pit->second, writable)) return {};
                    st.args[ins.operand] = {ValKind::NullPtr, 0, false, v.origins};
                } else {
                    return {};
                }
            } else {
                if (!mark_scalar_origins(v)) return {};
                st.args[ins.operand] = {ValKind::Scalar, 0, false, {}};
            }
            break;
        }
        case Code::Ldarga: {
            if (has_prefixes || ins.operand >= arg_count) return {};
            if (param_ptrs.count(ins.operand)) return {};
            if (mode == Mode::ReadOnlyString && core_fw && !body.has_eh &&
                (is_static || ins.operand > 0)) {
                const TypeId param_t = method.parameters[ins.operand - (is_static ? 0u : 1u)];
                if (is_fixed_primitive(table.type(param_t).element)) {
                    if (!push({ValKind::StackPrimByRef, param_t, false, {}})) return {};
                    break;
                }
            }
            if (!push({ValKind::Scalar, 0, false, {}})) return {};
            break;
        }

        case Code::Ldloc: {
            if (has_prefixes || ins.operand >= local_count) return {};
            const auto& v = st.locals[ins.operand];
            if (v.kind == ValKind::Uninit) return {};
            if (!push(v)) return {};
            break;
        }
        case Code::Stloc: {
            if (has_prefixes || ins.operand >= local_count) return {};
            AbsVal v;
            if (!pop(v)) return {};
            const Index loc = ins.operand;
            if (local_is_pinned[loc]) {
                const bool writable = (mode == Mode::FreshStringWrite);
                if (v.kind == ValKind::PinnedRef) {
                    if (v.writable != writable || v.element != char_t) return {};
                    st.locals[loc] = v;
                    pinned_written_real[loc] = true;
                } else if (v.kind == ValKind::ManagedByRef && mode == Mode::ReadOnlyString &&
                           v.element == char_t) {
                    st.locals[loc] = {ValKind::PinnedRef, char_t, false, {}};
                    pinned_written_real[loc] = true;
                    saw_string_pin = true;
                } else if (v.kind == ValKind::NullPtr) {
                    if (!constrain_origins(v.origins, char_t, writable)) return {};
                    st.locals[loc] = {ValKind::Uninit, 0, false, {}};
                } else {
                    return {};
                }
            } else if (local_ptr_elem[loc]) {
                const bool writable = !is_readonly_mode;
                const TypeId target = local_ptr_elem[loc];
                if (v.kind == ValKind::Pointer) {
                    if (v.writable != writable) return {};
                    if (v.element && v.element != target) {
                        if (mode != Mode::ReadOnlyString) return {};
                        auto& c = convs[ins.il_offset];
                        if (c.used_as_scalar || c.is_null ||
                            (c.used_as_pointer && (c.element != target || c.writable))) {
                            return {};
                        }
                        c.used_as_pointer = true;
                        c.element = target;
                        c.writable = false;
                        st.locals[loc] = {ValKind::Pointer, target, false, {}};
                    } else {
                        if (!constrain_origins(v.origins, target, writable)) return {};
                        st.locals[loc] = {ValKind::Pointer, target, writable, v.origins};
                    }
                } else if (v.kind == ValKind::NullPtr) {
                    if (!constrain_origins(v.origins, target, writable)) return {};
                    st.locals[loc] = {ValKind::Pointer, target, writable, v.origins};
                } else {
                    return {};
                }
            } else {
                if (!mark_scalar_origins(v)) return {};
                // Preserve FreshString through ordinary string local spills.
                st.locals[loc] = v.kind == ValKind::FreshString
                    ? v : AbsVal{ValKind::Scalar, 0, false, {}};
            }
            break;
        }
        case Code::Ldloca: {
            if (has_prefixes || ins.operand >= local_count) return {};
            if (local_is_pinned[ins.operand] || local_ptr_elem[ins.operand]) return {};
            // Taking address of an ordinary local invalidates FreshString tracking on it.
            if (st.locals[ins.operand].kind == ValKind::FreshString) {
                st.locals[ins.operand].kind = ValKind::Scalar;
            }
            if (!push({ValKind::Scalar, 0, false, {}})) return {};
            break;
        }

        case Code::ConvU: {
            if (has_prefixes) return {};
            AbsVal v;
            if (!pop(v)) return {};
            if (v.kind == ValKind::PinnedRef) {
                auto& c = convs[ins.il_offset];
                if (c.used_as_scalar || c.is_null) return {};
                AbsVal ptr{ValKind::Pointer, 0, v.writable, {ins.il_offset}};
                if (!push(std::move(ptr))) return {};
            } else if (v.kind == ValKind::ZeroConst && idx > 0 &&
                       code[idx - 1].code == Code::LdcI4 && code[idx - 1].operand == 0 &&
                       code[idx - 1].prefixes.empty() && !branch_targets.count(idx)) {
                auto& c = convs[ins.il_offset];
                c.is_null = true;
                AbsVal nul{ValKind::NullPtr, 0, false, {ins.il_offset}};
                if (!push(std::move(nul))) return {};
            } else if (v.kind == ValKind::StackPrimByRef && mode == Mode::ReadOnlyString &&
                       core_fw && !body.has_eh && v.element &&
                       is_fixed_primitive(table.type(v.element).element)) {
                auto& c = convs[ins.il_offset];
                if (c.used_as_scalar || c.is_null) return {};
                AbsVal ptr{ValKind::Pointer, v.element, false, {ins.il_offset}};
                if (!push(std::move(ptr))) return {};
            } else if (v.is_non_pointer() && v.kind != ValKind::ManagedByRef &&
                       v.kind != ValKind::StackPrimByRef) {
                if (!push({ValKind::Scalar, 0, false, {}})) return {};
            } else {
                // Disallow converting Pointer/NullPtr/Uninit via conv.u.
                return {};
            }
            break;
        }

        case Code::ConvI1: case Code::ConvI2: case Code::ConvI4: case Code::ConvI8:
        case Code::ConvR4: case Code::ConvR8: case Code::ConvU4: case Code::ConvU8:
        case Code::ConvRUn: case Code::ConvU2: case Code::ConvU1: case Code::ConvI:
        case Code::ConvOvfI1Un: case Code::ConvOvfI2Un: case Code::ConvOvfI4Un: case Code::ConvOvfI8Un:
        case Code::ConvOvfU1Un: case Code::ConvOvfU2Un: case Code::ConvOvfU4Un: case Code::ConvOvfU8Un:
        case Code::ConvOvfIUn: case Code::ConvOvfUUn:
        case Code::ConvOvfI1: case Code::ConvOvfU1: case Code::ConvOvfI2: case Code::ConvOvfU2:
        case Code::ConvOvfI4: case Code::ConvOvfU4: case Code::ConvOvfI8: case Code::ConvOvfU8:
        case Code::ConvOvfI: case Code::ConvOvfU:
        case Code::Neg: case Code::Not: case Code::Ckfinite:
        case Code::Ldlen: case Code::Box: case Code::Unbox: case Code::UnboxAny:
        case Code::Isinst: case Code::Castclass: case Code::Newarr:
            if (has_prefixes || !require_non_ptr_pop() || !push({ValKind::Scalar, 0, false, {}})) return {};
            break;

        case Code::Add:
        case Code::Sub: {
            if (has_prefixes) return {};
            AbsVal right, left;
            if (!pop(right) || !pop(left)) return {};
            if (left.is_pointer_like()) {
                if (!mark_scalar_origins(right)) return {};
                pointer_arith_offsets.insert(ins.il_offset);
                scale_offsets.insert(right.scale_origins.begin(), right.scale_origins.end());
                if (!push(std::move(left))) return {};
            } else {
                if (!mark_scalar_origins(left) || !mark_scalar_origins(right)) return {};
                non_pointer_arith_offsets.insert(ins.il_offset);
                if (!push({ValKind::Scalar, 0, false, {}})) return {};
            }
            break;
        }

        case Code::Mul:
            if (has_prefixes || !require_non_ptr_pop() || !require_non_ptr_pop() ||
                !push({ValKind::Scalar, 0, false, {}, {ins.il_offset}})) {
                return {};
            }
            break;

        case Code::Div: case Code::DivUn: case Code::Rem: case Code::RemUn:
        case Code::And: case Code::Or: case Code::Xor: case Code::Shl: case Code::Shr: case Code::ShrUn:
        case Code::AddOvf: case Code::AddOvfUn: case Code::MulOvf: case Code::MulOvfUn:
        case Code::SubOvf: case Code::SubOvfUn:
        case Code::Ceq: case Code::Cgt: case Code::CgtUn: case Code::Clt: case Code::CltUn:
            if (has_prefixes || !require_non_ptr_pop() || !require_non_ptr_pop() ||
                !push({ValKind::Scalar, 0, false, {}})) {
                return {};
            }
            break;

        case Code::LdindI1: case Code::LdindU1: case Code::LdindI2: case Code::LdindU2:
        case Code::LdindI4: case Code::LdindU4: case Code::LdindI8:
        case Code::StindI1: case Code::StindI2: case Code::StindI4: case Code::StindI8: {
            if (has_prefixes) return {};
            bool is_store = false;
            const auto access_elem = indirect_access_element(ins.code, is_store);
            if (!access_elem) return {};
            if (is_store && !require_non_ptr_pop()) return {};
            AbsVal addr;
            if (!pop(addr)) return {};
            if (addr.is_pointer_like()) {
                if (is_store) {
                    if (addr.kind == ValKind::Pointer && !addr.writable) return {};
                    if (is_readonly_mode) return {};
                }
                const bool writable = addr.kind == ValKind::Pointer ? addr.writable : !is_readonly_mode;
                TypeId expected = addr.element;
                if (!expected && !is_store && mode == Mode::ReadOnlyString && !writable) {
                    for (const auto off : addr.origins) {
                        const auto cit = convs.find(off);
                        if (cit != convs.end() && cit->second.used_as_pointer) {
                            if (cit->second.writable || !cit->second.element) return {};
                            if (expected && expected != cit->second.element) return {};
                            expected = cit->second.element;
                        }
                    }
                }
                if (!expected) expected = table.primitive(access_elem);
                if (compatible_primitive_access(table.type(expected).element, access_elem)) {
                    if (!constrain_origins(addr.origins, expected, writable, true)) return {};
                    if (!is_store) non_reinterpret_load_offsets.insert(ins.il_offset);
                } else if (!is_store && mode == Mode::ReadOnlyString && !writable &&
                           expected &&
                           is_fixed_primitive(table.type(expected).element) &&
                           is_fixed_primitive(access_elem)) {
                    if (!constrain_origins(addr.origins, expected, false, true)) return {};
                    const TypeId result_id = table.primitive(access_elem);
                    const ValueType result_vt{access_elem == 10 ? Kind::I64 : Kind::I32, result_id};
                    const auto it = reinterpret_loads.find(ins.il_offset);
                    if (it == reinterpret_loads.end()) {
                        reinterpret_loads.emplace(ins.il_offset,
                                                  PinnedStringView::LoadSite{expected, access_elem, result_vt});
                    } else if (it->second.source_element != expected ||
                               it->second.access_element != access_elem ||
                               !(it->second.result == result_vt)) {
                        return {};
                    }
                } else {
                    return {};
                }
            } else if (!addr.is_non_pointer()) {
                return {};
            } else if (!is_store) {
                non_reinterpret_load_offsets.insert(ins.il_offset);
            }
            if (!is_store && !push({ValKind::Scalar, 0, false, {}})) return {};
            break;
        }

        case Code::LdindI: case Code::LdindR4: case Code::LdindR8: case Code::LdindRef:
            if (has_prefixes || !require_non_ptr_pop() || !push({ValKind::Scalar, 0, false, {}})) return {};
            break;
        case Code::StindRef: case Code::StindR4: case Code::StindR8: case Code::StindI:
            if (has_prefixes || !require_non_ptr_pop() || !require_non_ptr_pop()) return {};
            break;

        case Code::Ldobj:
        case Code::Stobj: {
            if (has_prefixes) return {};
            const bool is_store = (ins.code == Code::Stobj);
            if (is_store && !require_non_ptr_pop()) return {};
            AbsVal addr;
            if (!pop(addr)) return {};
            if (addr.is_pointer_like()) {
                if (is_store && (is_readonly_mode ||
                                 (addr.kind == ValKind::Pointer && !addr.writable))) {
                    return {};
                }
                const TypeId tok_type = table.bind_type(caller, ins.operand);
                if (!is_fixed_primitive(table.type(tok_type).element)) return {};
                if (addr.element && addr.element != tok_type) return {};
                const bool writable = addr.kind == ValKind::Pointer ? addr.writable : !is_readonly_mode;
                if (!constrain_origins(addr.origins, tok_type, writable)) return {};
            } else if (!addr.is_non_pointer()) {
                return {};
            }
            if (!is_store && !push({ValKind::Scalar, 0, false, {}})) return {};
            break;
        }

        case Code::Ldfld:
            if (has_prefixes || !require_non_ptr_pop() || !push({ValKind::Scalar, 0, false, {}})) return {};
            break;
        case Code::Stfld:
            if (has_prefixes || !require_non_ptr_pop() || !require_non_ptr_pop()) return {};
            break;
        case Code::Ldsfld:
        case Code::Ldsflda:
            if (has_prefixes || !push({ValKind::Scalar, 0, false, {}})) return {};
            break;
        case Code::Stsfld:
            if (has_prefixes || !require_non_ptr_pop()) return {};
            break;

        case Code::Ldflda: {
            if (has_prefixes) return {};
            AbsVal recv;
            if (!pop(recv) || !mark_scalar_origins(recv)) return {};
            const auto fid = table.bind_field(caller, ins.operand);
            const auto& field = table.field(fid);
            if (mode == Mode::ReadOnlyString && core_fw &&
                method.owner == string_t && field.owner == string_t &&
                bcl::CoreBootstrap::string_field(table, fid) == bcl::StringField::FirstChar) {
                ManagedBinding b;
                b.symbol = fid;
                b.owner = {Kind::Ref, string_t};
                b.value = {Kind::I32, char_t};
                b.service = static_cast<Index>(bcl::net10::Service::StringTerminatedView);
                if (!record_binding(ins.il_offset, ManagedOp::FieldAddress, ins.operand, b)) return {};
                saw_string_pin = true;
                if (!push({ValKind::PinnedRef, char_t, false, {}})) return {};
            } else {
                if (!push({ValKind::Scalar, 0, false, {}})) return {};
            }
            break;
        }

        case Code::Ldelem:
        case Code::LdelemI1: case Code::LdelemU1: case Code::LdelemI2: case Code::LdelemU2:
        case Code::LdelemI4: case Code::LdelemU4: case Code::LdelemI8: case Code::LdelemI:
        case Code::LdelemR4: case Code::LdelemR8: case Code::LdelemRef:
            if (has_prefixes || !require_non_ptr_pop() || !require_non_ptr_pop() ||
                !push({ValKind::Scalar, 0, false, {}})) {
                return {};
            }
            break;
        case Code::Ldelema:
            if (mode == Mode::ReadOnlyString && core_fw && !body.has_eh && !has_prefixes &&
                idx + 1 < code.size() && code[idx + 1].code == Code::Stloc &&
                code[idx + 1].prefixes.empty() && !branch_targets.count(idx + 1) &&
                code[idx + 1].operand < local_count && local_is_pinned[code[idx + 1].operand] &&
                table.bind_type(caller, ins.operand) == char_t) {
                if (!require_non_ptr_pop() || !require_non_ptr_pop()) return {};
                ManagedBinding b;
                b.symbol = char_t;
                b.owner = {Kind::Ref, table.szarray(char_t)};
                b.value = {Kind::I32, char_t};
                b.service = static_cast<Index>(bcl::net10::Service::PinnedArrayView);
                if (!record_binding(ins.il_offset, ManagedOp::ElementAddress, ins.operand, b)) return {};
                saw_string_pin = true;
                if (!push({ValKind::PinnedRef, char_t, false, {}})) return {};
                break;
            }
            if ((has_prefixes && !(ins.prefixes.size() == 1 && ins.prefixes[0].code == Code::Readonly)) ||
                !require_non_ptr_pop() || !require_non_ptr_pop() ||
                !push({ValKind::Scalar, 0, false, {}})) {
                return {};
            }
            break;
        case Code::Stelem:
        case Code::StelemI: case Code::StelemI1: case Code::StelemI2: case Code::StelemI4:
        case Code::StelemI8: case Code::StelemR4: case Code::StelemR8: case Code::StelemRef:
            if (has_prefixes || !require_non_ptr_pop() || !require_non_ptr_pop() ||
                !require_non_ptr_pop()) {
                return {};
            }
            break;

        case Code::Call:
        case Code::Callvirt:
        case Code::Newobj: {
            const bool constrained = ins.prefixes.size() == 1 &&
                                     ins.prefixes[0].code == Code::Constrained;
            if (has_prefixes && !constrained) return {};
            const auto target_id = table.bind_method(caller, ins.operand);
            const auto& target = table.method(target_id);
            const bool target_static = (target.flags & 0x10) != 0;
            const bool takes_recv = ins.code != Code::Newobj && !target_static;
            const Index pcount = static_cast<Index>(target.parameters.size());
            const bool returns_val = ins.code == Code::Newobj || table.type(target.result).element != 1;
            if (st.stack.size() < pcount + (takes_recv ? 1u : 0u)) return {};

            // Special Case 1: String::GetPinnableReference()
            if ((ins.code == Code::Call || ins.code == Code::Callvirt) && !has_prefixes &&
                is_get_pinnable_reference_const(table, target_id)) {
                AbsVal recv;
                if (!pop(recv)) return {};
                const bool fresh = (mode == Mode::FreshStringWrite && recv.kind == ValKind::FreshString);
                if (!mark_scalar_origins(recv)) return {};
                ManagedBinding b;
                b.symbol = target_id;
                b.owner = {Kind::Ref, string_t};
                b.value = {Kind::ByRef, char_t, !fresh};
                b.service = static_cast<Index>(fresh ? bcl::net10::Service::StringFill
                                                     : bcl::net10::Service::StringTerminatedView);
                const auto mop = ins.code == Code::Callvirt ? ManagedOp::CallVirt : ManagedOp::Call;
                if (!record_binding(ins.il_offset, mop, ins.operand, b)) return {};
                saw_string_pin = true;
                if (fresh) saw_string_fill = true;
                if (!push({ValKind::PinnedRef, char_t, fresh, {}})) return {};
                break;
            }

            // Special Case 2: String::FastAllocateString(native int) in Mode B
            if (mode == Mode::FreshStringWrite && ins.code == Code::Call && !has_prefixes &&
                bcl::net10::concat_allocator(table, caller, ins.il_offset)) {
                if (!require_non_ptr_pop()) return {};
                if (!push({ValKind::FreshString, 0, false, {}})) return {};
                break;
            }

            // Special Case 3: Unsafe::CopyBlockUnaligned(uint8&, uint8&, uint32) in Mode C
            if (mode == Mode::PointerHelper && ins.code == Code::Call && !has_prefixes &&
                is_copy_block_unaligned_const(table, target_id)) {
                AbsVal count_v, src_v, dst_v;
                if (!pop(count_v) || !pop(src_v) || !pop(dst_v)) return {};
                if (!mark_scalar_origins(count_v) || !mark_scalar_origins(src_v)) return {};
                if (dst_v.kind != ValKind::Pointer || !dst_v.writable || !dst_v.element ||
                    !is_fixed_primitive(table.type(dst_v.element).element)) {
                    return {};
                }
                if (!constrain_origins(dst_v.origins, dst_v.element, true)) return {};
                ManagedBinding b;
                b.symbol = target_id;
                b.parameters = {{Kind::ByRef, dst_v.element, false},
                                {Kind::ByRef, byte_t, true},
                                {Kind::I32, u32_t}};
                b.service = static_cast<Index>(bcl::net10::Service::CopyBlockUnaligned);
                if (!record_binding(ins.il_offset, ManagedOp::Call, ins.operand, b)) return {};
                break;
            }

            // Special Case 3b: CoreLib ReadOnlySpan<char>::get_Item(int32) immediately pinned
            if (mode == Mode::ReadOnlyString && core_fw && !body.has_eh &&
                ins.code == Code::Call && !has_prefixes && !target_static && pcount == 1 &&
                target.read_only_index && bcl::net10::indexed_span_return(table, target_id) &&
                table.type(target.result).element == 0x10 &&
                table.type(target.result).arguments.size() == 1 &&
                table.type(target.result).arguments.front() == char_t &&
                idx + 1 < code.size() && code[idx + 1].code == Code::Stloc &&
                code[idx + 1].prefixes.empty() && !branch_targets.count(idx + 1) &&
                code[idx + 1].operand < local_count && local_is_pinned[code[idx + 1].operand]) {
                if (!require_non_ptr_pop() || !require_non_ptr_pop()) return {};
                ManagedBinding b;
                b.symbol = target_id;
                b.owner = {Kind::Value, target.owner};
                b.parameters = {describe_non_pointer_type(table, target.parameters.front())};
                b.value = {Kind::ByRef, char_t, true};
                if (b.parameters.front().kind != Kind::I32) return {};
                if (!record_binding(ins.il_offset, ManagedOp::Call, ins.operand, b)) return {};
                saw_string_pin = true;
                if (!push({ValKind::PinnedRef, char_t, false, {}})) return {};
                break;
            }

            // Special Case 4a: Authenticated CoreLib ReadOnlyPointerHelper call in readonly modes
            if (is_readonly_mode && core_fw && !body.has_eh &&
                ins.code == Code::Call && !has_prefixes &&
                is_core_framework(scope, target.definition.image) &&
                !(target.flags & 0x440u) && (target.flags & 0x1800u) != 0x1800u &&
                !target.vararg && has_closed_primitive_ptr_param(table, target_id)) {
                auto cached = ro_helper_cache.find(target_id);
                if (cached == ro_helper_cache.end()) {
                    if (depth >= max_helper_depth || active_stack.count(target_id)) return {};
                    auto sub = prove_impl(table, target_id, false, remaining,
                                          depth + 1, active_stack, true);
                    cached = ro_helper_cache.emplace(target_id, std::move(sub)).first;
                }
                const auto& sub = cached->second;
                if (!sub.active() || sub.returns_pointer_argument()) return {};
                std::vector<AbsVal> popped(pcount);
                for (Index i = pcount; i > 0; --i) {
                    if (!pop(popped[i - 1])) return {};
                }
                AbsVal recv_v;
                if (takes_recv && (!pop(recv_v) || !mark_scalar_origins(recv_v))) return {};
                ManagedBinding b;
                b.symbol = target_id;
                if (takes_recv) {
                    if (table.is_value_type(target.owner)) return {};
                    b.owner = {Kind::Ref, target.owner};
                }
                b.parameters.reserve(pcount);
                const Index slot_base = takes_recv ? 1u : 0u;
                std::vector<Index> ptr_positions;
                for (Index i = 0; i < pcount; ++i) {
                    const auto pid = target.parameters[i];
                    if (const auto elem = closed_primitive_pointer_target(table, pid)) {
                        const auto expected = sub.parameter(slot_base + i);
                        if (!expected || expected->kind != Kind::ByRef ||
                            expected->type != elem || !expected->readonly_byref) {
                            return {};
                        }
                        const auto& arg = popped[i];
                        if (arg.kind != ValKind::Pointer || arg.writable ||
                            (arg.element && arg.element != elem)) {
                            return {};
                        }
                        if (!constrain_origins(arg.origins, elem, false)) return {};
                        ptr_positions.push_back(i);
                        b.parameters.push_back(*expected);
                    } else {
                        if (!mark_scalar_origins(popped[i])) return {};
                        const auto vt = describe_non_pointer_type(table, pid);
                        if (vt.kind == Kind::Void) return {};
                        b.parameters.push_back(vt);
                    }
                }
                if (ptr_positions.empty()) return {};
                b.value = describe_non_pointer_type(table, target.result);
                if (returns_val && b.value.kind == Kind::Void) return {};
                if (!record_binding(ins.il_offset, ManagedOp::Call, ins.operand, b, true)) return {};
                helper_ptr_args[idx] = std::move(ptr_positions);
                saw_ro_helper_call = true;
                if (returns_val) {
                    if (!push({ValKind::Scalar, 0, false, {}})) return {};
                }
                break;
            }

            // Special Case 4b: Authenticated CoreLib static writable PointerHelper call in Mode B / Mode C
            bool helper_has_ptr = false;
            if ((mode == Mode::FreshStringWrite || mode == Mode::PointerHelper) &&
                ins.code == Code::Call && !has_prefixes &&
                is_eligible_pointer_helper_sig(table, target_id, helper_has_ptr)) {
                std::vector<AbsVal> popped(pcount);
                for (Index i = pcount; i > 0; --i) {
                    if (!pop(popped[i - 1])) return {};
                }
                ManagedBinding b;
                b.symbol = target_id;
                b.parameters.reserve(pcount);
                std::set<Index> returned_origins;
                std::vector<Index> ptr_positions;
                for (Index i = 0; i < pcount; ++i) {
                    const auto pid = target.parameters[i];
                    if (const auto elem = closed_primitive_pointer_target(table, pid)) {
                        const auto& arg = popped[i];
                        if (arg.kind == ValKind::Pointer) {
                            if (!arg.writable || (arg.element && arg.element != elem)) return {};
                        } else if (arg.kind == ValKind::NullPtr && mode == Mode::FreshStringWrite) {
                            // Dead null arm after FastAllocateString may reach the call
                            // before the non-null arm merges; verified non-null after fixpoint.
                        } else {
                            return {};
                        }
                        if (!constrain_origins(arg.origins, elem, true)) return {};
                        returned_origins.insert(arg.origins.begin(), arg.origins.end());
                        if (returned_origins.size() > max_conv_origins) return {};
                        ptr_positions.push_back(i);
                        b.parameters.push_back({Kind::ByRef, elem, false});
                    } else {
                        if (!mark_scalar_origins(popped[i])) return {};
                        const auto vt = describe_non_pointer_type(table, pid);
                        if (vt.kind == Kind::Void) return {};
                        b.parameters.push_back(vt);
                    }
                }
                helper_ptr_args[idx] = std::move(ptr_positions);
                TypeId ret_ptr_elem = 0;
                if (const auto elem = closed_primitive_pointer_target(table, target.result)) {
                    ret_ptr_elem = elem;
                    b.value = {Kind::ByRef, elem, false};
                } else {
                    b.value = describe_non_pointer_type(table, target.result);
                    if (returns_val && b.value.kind == Kind::Void) return {};
                }
                if (!record_binding(ins.il_offset, ManagedOp::Call, ins.operand, b, true)) return {};
                if (ret_ptr_elem) {
                    if (!push({ValKind::Pointer, ret_ptr_elem, true, std::move(returned_origins)})) return {};
                } else if (returns_val) {
                    if (!push({ValKind::Scalar, 0, false, {}})) return {};
                }
                break;
            }

            // Ordinary call: no pinned/pointer argument or receiver permitted.
            for (Index i = 0; i < pcount; ++i) {
                if (!require_non_ptr_pop()) return {};
            }
            if (takes_recv && !require_non_ptr_pop()) return {};
            if (returns_val) {
                const auto& res_t = table.type(target.result);
                if (mode == Mode::ReadOnlyString && ins.code != Code::Newobj && !has_prefixes &&
                    res_t.element == 0x10 && res_t.arguments.size() == 1 &&
                    res_t.arguments.front() == char_t) {
                    if (!push({ValKind::ManagedByRef, char_t, !target.read_only_index, {}})) return {};
                } else {
                    if (!push({ValKind::Scalar, 0, false, {}})) return {};
                }
            }
            break;
        }

        case Code::Localloc:
            if (has_prefixes || mode != Mode::ReadOnlyString || !require_non_ptr_pop() ||
                !push({ValKind::Scalar, 0, false, {}})) {
                return {};
            }
            break;

        case Code::Br: {
            if (has_prefixes) return {};
            const auto it = offset_to_index.find(ins.operand);
            if (it == offset_to_index.end() || !valid_branch_edge(ins.il_offset, ins.operand) ||
                !propagate(it->second, st)) return {};
            terminal = true;
            jumped = true;
            break;
        }
        case Code::Brfalse:
        case Code::Brtrue: {
            if (has_prefixes || !require_non_ptr_pop()) return {};
            const auto it = offset_to_index.find(ins.operand);
            if (it == offset_to_index.end() || !valid_branch_edge(ins.il_offset, ins.operand) ||
                !propagate(it->second, st)) return {};
            break;
        }
        case Code::Beq: case Code::Bge: case Code::Bgt: case Code::Ble: case Code::Blt:
        case Code::BneUn: case Code::BgeUn: case Code::BgtUn: case Code::BleUn: case Code::BltUn: {
            if (has_prefixes || !require_non_ptr_pop() || !require_non_ptr_pop()) return {};
            const auto it = offset_to_index.find(ins.operand);
            if (it == offset_to_index.end() || !valid_branch_edge(ins.il_offset, ins.operand) ||
                !propagate(it->second, st)) return {};
            break;
        }
        case Code::Switch: {
            if (has_prefixes || !require_non_ptr_pop()) return {};
            for (const auto target_off : ins.targets) {
                const auto it = offset_to_index.find(target_off);
                if (it == offset_to_index.end() || !valid_branch_edge(ins.il_offset, target_off) ||
                    !propagate(it->second, st)) return {};
            }
            break;
        }
        case Code::Leave: {
            if (has_prefixes || !body.has_eh || mode != Mode::ReadOnlyString) return {};
            const auto it = offset_to_index.find(ins.operand);
            if (it == offset_to_index.end()) return {};
            // ECMA-335 forbids leaving out of a finally handler or into the middle of a try/handler.
            for (const auto& cl : finally_clauses) {
                if (cl.in_handler(ins.il_offset) && !cl.in_handler(ins.operand)) return {};
                if (!cl.in_handler(ins.il_offset) && cl.in_handler(ins.operand)) return {};
                if (!cl.in_try(ins.il_offset) && cl.in_try(ins.operand) &&
                    ins.operand != cl.try_offset) {
                    return {};
                }
            }
            std::vector<std::size_t> exited;
            for (std::size_t i = 0; i < finally_clauses.size(); ++i) {
                if (finally_clauses[i].in_try(ins.il_offset) &&
                    !finally_clauses[i].in_try(ins.operand)) {
                    exited.push_back(i);
                }
            }
            std::sort(exited.begin(), exited.end(), [&](std::size_t a, std::size_t b) {
                const Index la = finally_clauses[a].try_end - finally_clauses[a].try_offset;
                const Index lb = finally_clauses[b].try_end - finally_clauses[b].try_offset;
                return la != lb ? la < lb : a < b;
            });
            st.stack.clear();
            if (exited.empty()) {
                if (!propagate(it->second, st)) return {};
            } else {
                if (!propagate(finally_clauses[exited.front()].handler_idx, st)) return {};
                for (std::size_t j = 0; j < exited.size(); ++j) {
                    const std::size_t c = exited[j];
                    const std::size_t next_target = (j + 1 < exited.size())
                        ? finally_clauses[exited[j + 1]].handler_idx
                        : it->second;
                    if (handler_continuations[c].insert(next_target).second && endfinally_states[c]) {
                        if (!propagate(next_target, *endfinally_states[c])) return {};
                    }
                }
            }
            terminal = true;
            jumped = true;
            break;
        }
        case Code::Endfinally: {
            if (has_prefixes || !body.has_eh || mode != Mode::ReadOnlyString) return {};
            if (!st.stack.empty()) return {};
            const std::size_t c = enclosing_handler(ins.il_offset);
            if (c == SIZE_MAX) return {};
            bool changed = false;
            if (!endfinally_states[c]) {
                endfinally_states[c] = st;
                changed = true;
            } else {
                if (!merge_state(*endfinally_states[c], st, changed)) return {};
            }
            if (changed) {
                for (const auto target_idx : handler_continuations[c]) {
                    charge(remaining, 1);
                    if (!propagate(target_idx, *endfinally_states[c])) return {};
                }
            }
            terminal = true;
            jumped = true;
            break;
        }
        case Code::Throw:
            if (has_prefixes || !require_non_ptr_pop()) return {};
            terminal = true;
            break;
        case Code::Ret: {
            if (has_prefixes) return {};
            for (const auto& cl : finally_clauses) {
                if (cl.in_try(ins.il_offset) || cl.in_handler(ins.il_offset)) return {};
            }
            const bool returns_value = table.type(method.result).element != 1;
            if (returns_value) {
                AbsVal v;
                if (!pop(v)) return {};
                if (result_ptr) {
                    if (v.kind != ValKind::Pointer || !v.writable || !v.origins.empty() ||
                        (v.element && v.element != result_ptr)) {
                        return {};
                    }
                } else {
                    if (!mark_scalar_origins(v)) return {};
                }
            }
            if (!st.stack.empty()) return {};
            terminal = true;
            break;
        }

        default:
            // Any unmodeled CIL instruction (localloc, cpblk, initblk, calli,
            // mkrefany, rethrow, endfilter, etc.) fails closed cleanly.
            return {};
        }

        if (!terminal && !jumped) {
            if (idx + 1 >= code.size() || !valid_branch_edge(ins.il_offset, code[idx + 1].il_offset) ||
                !propagate(idx + 1, st)) {
                return {};
            }
        }
    }

    // Final completeness & soundness checks.
    for (const auto& [call_idx, ptr_positions] : helper_ptr_args) {
        if (!states[call_idx]) return {};
        const auto target_id = table.bind_method(caller, code[call_idx].operand);
        const auto& target_m = table.method(target_id);
        const Index pcount = static_cast<Index>(target_m.parameters.size());
        const Index recv_extra = (target_m.flags & 0x10) ? 0u : 1u;
        const auto& st = *states[call_idx];
        if (st.stack.size() < pcount + recv_extra) return {};
        const std::size_t base = st.stack.size() - pcount;
        for (const auto pos : ptr_positions) {
            if (st.stack[base + pos].kind != ValKind::Pointer) return {};
        }
    }
    if (!is_helper_mode) {
        if (!any_pinned_char) {
            if (!saw_ro_helper_call || convs.empty()) return {};
        } else if (!saw_string_pin) {
            return {};
        }
        if (mode == Mode::FreshStringWrite && !saw_string_fill) return {};
        for (Index i = 0; i < local_count; ++i) {
            if (local_is_pinned[i] && !pinned_written_real[i]) return {};
        }
    }

    for (const auto off : pointer_arith_offsets) {
        if (non_pointer_arith_offsets.count(off)) return {};
    }
    for (const auto& load : reinterpret_loads) {
        if (non_reinterpret_load_offsets.count(load.first)) return {};
    }

    PinnedStringView view;
    view.pointer_arith_offsets_ = std::move(pointer_arith_offsets);
    view.scale_offsets_ = std::move(scale_offsets);
    view.loads_ = std::move(reinterpret_loads);
    for (const auto& [off, c] : convs) {
        if (c.used_as_pointer && c.used_as_scalar) return {};
        if (c.used_as_pointer) {
            if (!c.element || !is_fixed_primitive(table.type(c.element).element)) return {};
            view.conversions_.emplace(off, PinnedStringView::ConvSite{{Kind::ByRef, c.element, !c.writable}, c.is_null});
        } else if (!c.used_as_scalar && !c.is_null) {
            // A PinnedRef/StackPrimByRef conv.u whose result was discarded without any typed use.
            return {};
        }
    }

    const bool param_readonly = (mode == Mode::ReadOnlyPointerHelper);
    for (const auto& [pidx, elem] : param_ptrs) {
        view.parameters_.emplace(pidx, ValueType{Kind::ByRef, elem, param_readonly});
    }
    if (result_ptr) {
        view.result_ = ValueType{Kind::ByRef, result_ptr, false};
    }

    const bool locals_readonly = is_readonly_mode;
    view.ordinary_locals_ = std::move(ordinary_locals);
    for (Index i = 0; i < local_count; ++i) {
        if (local_is_pinned[i]) {
            view.projected_locals_.emplace(i, ValueType{Kind::ByRef, char_t, locals_readonly});
        } else if (local_ptr_elem[i]) {
            view.projected_locals_.emplace(i, ValueType{Kind::ByRef, local_ptr_elem[i], locals_readonly});
        }
    }
    view.bindings_ = std::move(bindings);
    view.active_ = true;
    return view;
    }
};

PinnedStringView PinnedStringView::prove(InstantiationTable& table, MethodId caller,
                                         bool entry, Index& remaining) {
    std::set<MethodId> active_stack;
    return PinnedStringProver::prove_impl(table, caller, entry, remaining, 0, active_stack, false);
}

bool valid_pinned_string_site(const InstantiationTable& table, MethodId caller,
                              const ir::ManagedSite& site) {
    try {
    const auto& binding = site.binding;
    const auto service = static_cast<bcl::net10::Service>(binding.service);
    if (binding.constructor || binding.delegate || binding.constrained_type ||
        binding.host_callback || binding.function ||
        binding.vararg_start != UINT32_MAX ||
        binding.writes_last_argument || binding.writes_receiver ||
        binding.unaligned || binding.readonly_element ||
        binding.returns_typed_reference || binding.argument_frame ||
        binding.nonzero_result || binding.numeric != ir::Numeric::None ||
        binding.transfer != ir::CallTransfer::Normal || !binding.symbol) {
        return false;
    }
    const auto& scope = table.scope();
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& image = scope.image(source.image);
    if (!image.method(source.token).rva) return false;
    const auto body = image.body(source.token);
    if (body.has_eh && (service != bcl::net10::Service::StringTerminatedView ||
                        !has_only_finally_clauses(body))) {
        return false;
    }

    const auto find_ins = [&]() -> std::optional<il::Decoded> {
        try {
            for (const auto& ins : il::decode(body.il)) {
                if (ins.il_offset == site.il_offset) return ins;
            }
        } catch (const Failure&) {
            return std::nullopt;
        }
        return std::nullopt;
    };

    const auto check_input_roots = [&](std::initializer_list<std::pair<Index, ValueType>> expected,
                                       bool require_exact_type) -> bool {
        if (site.count < expected.size() || site.source > UINT32_MAX - site.count) return false;
        const Index end_slot = site.source + site.count;
        auto it = expected.begin();
        for (const auto& root : site.roots) {
            if (root.slot < site.source || root.slot >= end_slot) continue;
            if (it == expected.end() || root.slot != site.source + it->first) return false;
            const auto& want = it->second;
            if (root.value.kind != want.kind) return false;
            if (want.kind == Kind::Ref) {
                if (require_exact_type ? (root.value.type != want.type)
                                       : (root.value.type && root.value.type != want.type)) {
                    return false;
                }
            } else if (want.kind == Kind::ByRef) {
                if (root.value.type != want.type) return false;
                if (!want.readonly_byref && root.value.readonly_byref) return false;
            }
            ++it;
        }
        return it == expected.end();
    };

    if (service == bcl::net10::Service::StringTerminatedView) {
        if (site.count != 1 || site.source != site.destination ||
            binding.owner.kind != Kind::Ref || !binding.owner.type ||
            table.type(binding.owner.type).element != 0x0e ||
            site.result.kind != Kind::ByRef || !site.result.type ||
            table.type(site.result.type).element != 3 ||
            !check_input_roots({{0u, binding.owner}}, false) ||
            !has_pinned_char_local_const(table, caller)) {
            return false;
        }
        const auto ins = find_ins();
        if (!ins || !ins->prefixes.empty()) return false;
        if (site.op == ManagedOp::FieldAddress) {
            const auto& field = table.field(binding.symbol);
            return is_core_framework(scope, source.image) &&
                   method.owner == binding.owner.type &&
                   field.owner == binding.owner.type &&
                   binding.value == ValueType{Kind::I32, site.result.type} &&
                   bcl::CoreBootstrap::string_field(table, binding.symbol) == bcl::StringField::FirstChar &&
                   ins->code == Code::Ldflda && ins->operand == field.definition.token;
        }
        if (site.op == ManagedOp::Call || site.op == ManagedOp::CallVirt) {
            return site.result.readonly_byref && binding.value == site.result &&
                   binding.parameters.empty() &&
                   is_get_pinnable_reference_const(table, binding.symbol) &&
                   ins->code == (site.op == ManagedOp::CallVirt ? Code::Callvirt : Code::Call) &&
                   matches_plain_method_operand(scope, source.image, ins->operand,
                                                table.method(binding.symbol).definition);
        }
        return false;
    }

    if (service == bcl::net10::Service::PinnedArrayView) {
        if (site.op != ManagedOp::ElementAddress || site.count != 2 ||
            site.source != site.destination ||
            !is_core_framework(scope, source.image) || body.has_eh ||
            site.result.kind != Kind::ByRef || site.result.readonly_byref ||
            !site.result.type || table.type(site.result.type).element != 3 ||
            binding.symbol != site.result.type ||
            !(binding.value == ValueType{Kind::I32, site.result.type}) ||
            binding.owner.kind != Kind::Ref || !binding.owner.type ||
            table.type(binding.owner.type).element != 0x1d ||
            table.type(binding.owner.type).arguments.size() != 1 ||
            table.type(binding.owner.type).arguments.front() != site.result.type ||
            !binding.parameters.empty() ||
            !check_input_roots({{0u, binding.owner}}, false)) {
            return false;
        }
        const auto locals = types::declared_locals(table, caller).parameters;
        const auto char_def = scope.find_type(source.image, "System", "Char");
        const auto decoded = il::decode(body.il);
        std::map<Index, std::size_t> off_to_idx;
        for (std::size_t i = 0; i < decoded.size(); ++i) {
            off_to_idx.emplace(decoded[i].il_offset, i);
        }
        std::set<std::size_t> targets;
        for (const auto& di : decoded) {
            if ((di.code >= Code::Br && di.code <= Code::BltUn) || di.code == Code::Leave) {
                const auto it = off_to_idx.find(di.operand);
                if (it != off_to_idx.end()) targets.insert(it->second);
            } else if (di.code == Code::Switch) {
                for (const auto t : di.targets) {
                    const auto it = off_to_idx.find(t);
                    if (it != off_to_idx.end()) targets.insert(it->second);
                }
            }
        }
        for (std::size_t i = 0; i < decoded.size(); ++i) {
            const auto& ins = decoded[i];
            if (ins.il_offset != site.il_offset) continue;
            const auto tag = ins.operand >> 24;
            if (!ins.prefixes.empty() || ins.code != Code::Ldelema ||
                (tag != 0x01 && tag != 0x02) ||
                scope.type(source.image, ins.operand) != char_def) {
                return false;
            }
            if (i + 1 >= decoded.size() || targets.count(i + 1)) return false;
            const auto& next = decoded[i + 1];
            return next.prefixes.empty() && next.code == Code::Stloc &&
                   next.operand < locals.size() && is_pinned_char_byref(locals[next.operand]);
        }
        return false;
    }

    if (service == bcl::net10::Service::StringFill) {
        if (site.op != ManagedOp::Call || site.count != 1 || site.source != site.destination ||
            !is_core_framework(scope, source.image) ||
            table.type(method.result).element != 0x0e ||
            binding.owner.kind != Kind::Ref || !binding.owner.type ||
            table.type(binding.owner.type).element != 0x0e ||
            site.result.kind != Kind::ByRef || !site.result.type ||
            site.result.readonly_byref || table.type(site.result.type).element != 3 ||
            !(binding.value == site.result) || !binding.parameters.empty() ||
            !check_input_roots({{0u, binding.owner}}, true) ||
            !has_pinned_char_local_const(table, caller) ||
            !has_fast_allocate_call_const(table, caller) ||
            !is_get_pinnable_reference_const(table, binding.symbol)) {
            return false;
        }
        const auto ins = find_ins();
        return ins && ins->prefixes.empty() && ins->code == Code::Call &&
               matches_plain_method_operand(scope, source.image, ins->operand,
                                            table.method(binding.symbol).definition);
    }

    if (service == bcl::net10::Service::CopyBlockUnaligned) {
        bool has_ptr = false;
        if (site.op != ManagedOp::Call || site.count != 3 || site.result.kind != Kind::Void ||
            binding.owner.kind != Kind::Void || binding.parameters.size() != 3 ||
            !is_eligible_pointer_helper_sig(table, caller, has_ptr) ||
            !is_copy_block_unaligned_const(table, binding.symbol)) {
            return false;
        }
        const auto& p0 = binding.parameters[0];
        const auto& p1 = binding.parameters[1];
        const auto& p2 = binding.parameters[2];
        if (p0.kind != Kind::ByRef || !p0.type || p0.readonly_byref ||
            !is_fixed_primitive(table.type(p0.type).element) ||
            p1.kind != Kind::ByRef || !p1.type || !p1.readonly_byref ||
            table.type(p1.type).element != 5 ||
            p2.kind != Kind::I32 || !p2.type || table.type(p2.type).element != 9 ||
            !check_input_roots({{0u, p0}, {1u, p1}}, true)) {
            return false;
        }
        const auto ins = find_ins();
        return ins && ins->prefixes.empty() && ins->code == Code::Call &&
               matches_plain_method_operand(scope, source.image, ins->operand,
                                            table.method(binding.symbol).definition);
    }

    return false;
    } catch (const Failure&) {
        return false;
    }
}

}  // namespace novaclr::prepare
