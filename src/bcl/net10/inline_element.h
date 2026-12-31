#ifndef NOVACLR_BCL_NET10_INLINE_ELEMENT_H
#define NOVACLR_BCL_NET10_INLINE_ELEMENT_H

#include "bit_cast.h"
#include "intrinsic_call.h"
#include "service_catalog.h"
#include "span_return.h"
#include "types/layout_table.h"

namespace novaclr::bcl::net10 {

// One completely checked helper. The ordinary calls and the return stay
// in managed IL. Only the two throwing Unsafe placeholders can be bound.
struct InlineProjection {
    types::MethodId cast = 0, borrow = 0;
    std::uint32_t cast_offset = unknown_offset, borrow_offset = unknown_offset;
    bool span = false;

    bool returns_address() const noexcept { return cast && !span; }
    bool returns_span() const noexcept { return cast && span; }
    bool bind(ir::ManagedBinding& binding, std::uint32_t offset) const {
        if (!cast || !intrinsic_call::static_call(binding)) return false;
        if (offset == cast_offset && binding.symbol == cast) {
            binding.service = static_cast<std::uint32_t>(Service::InlineElement);
            return true;
        }
        if (borrow && offset == borrow_offset && binding.symbol == borrow) {
            binding.service = static_cast<std::uint32_t>(Service::InlineBorrow);
            return true;
        }
        return false;
    }
};

namespace inline_detail {

using Id = std::uint32_t;
using il::Code;
using types::Definition;
using types::InstantiationTable;
using types::MethodId;

struct Chain {
    Id buffer = 0, element = 0;
    Id cast = 0, borrow = 0, use = 0;
    Id cast_offset = unknown_offset, borrow_offset = unknown_offset;
    bool span = false;
};

// Resolve the original MethodSpec in its own module. Each argument is
// compared in the calling instantiation, including both VAR and MVAR.
inline Definition spec(const InstantiationTable& table, MethodId caller, Id token,
                       Id first, Id second = 0) {
    if ((token >> 24) != 0x2b) return {};
    const auto& source = table.method(caller);
    const auto image = source.definition.image;
    const auto& tables = table.scope().image(image).tables();
    const auto args = metadata::parse_signature(tables.blob(tables.column(token, 1)),
                                                metadata::SignatureKind::MethodSpec);
    if (args.type_arguments.size() != (second ? 2u : 1u) ||
        !intrinsic_call::argument(table, source, args.type_arguments[0], first) ||
        (second && !intrinsic_call::argument(table, source, args.type_arguments[1], second))) return {};
    const auto coded = tables.column(token, 0);
    return table.scope().method(image, ((coded & 1u) ? 0x0a000000u : 0x06000000u) | (coded >> 1));
}

inline bool intrinsic(const types::BindingScope& scope, Definition target, Service expected) {
    return target.token && matches_inline_projection(scope, target, expected) &&
           intrinsic_call::throwing_placeholder(scope, target);
}

inline bool factory_signature(const types::BindingScope& scope, Definition use, Definition result) {
    const auto factory = scope.image(use.image).method(use.token);
    if (factory.owner != scope.find_type(use.image, "System.Runtime.InteropServices", "MemoryMarshal").token ||
        !(factory.flags & 0x10)) return false;
    const auto sig = metadata::parse_signature(factory.signature, metadata::SignatureKind::MethodDef);
    if (sig.calling_convention != 0x10 || sig.generic_count != 1 || sig.parameters.size() != 2) return false;
    const auto wrapped = [](const metadata::TypeSignature& type) {
        if (type.pinned || !type.modifiers.empty() || type.children.size() != 1) return false;
        const auto& element = type.children.front();
        return element.element == 0x1e && !element.index && !element.pinned && element.modifiers.empty();
    };
    const auto& ret = sig.return_type;
    const auto& count = sig.parameters[1];
    return ret.element == 0x15 && ret.generic_kind == 0x11 && wrapped(ret) &&
           scope.type(use.image, ret.token) == result &&
           sig.parameters[0].element == 0x10 && wrapped(sig.parameters[0]) &&
           count.element == 8 && !count.pinned && count.modifiers.empty();
}

inline Chain describe(const InstantiationTable& table, MethodId caller) {
    const auto& helper = table.method(caller);
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core) || !(helper.flags & 0x10) || helper.vararg ||
        helper.parameters.empty() || helper.parameters.size() > 2) return {};
    const auto& source = table.type(helper.parameters[0]);
    const auto& result = table.type(helper.result);
    if (source.element != 0x10 || source.arguments.size() != 1 || result.arguments.size() != 1 ||
        source.open_definition || result.open_definition) return {};
    const bool two = helper.parameters.size() == 2;
    if (two && table.type(helper.parameters[1]).element != 8) return {};
    const bool span = result.element != 0x10;
    const bool readonly_view = span && result.definition == scope.find_type(*core, "System", "ReadOnlySpan`1");
    if (span && (!two || (!readonly_view && result.definition != scope.find_type(*core, "System", "Span`1")))) {
        return {};
    }
    const auto def = helper.definition;
    const auto& image = scope.image(def.image);
    if (!image.method(def.token).rva) return {};
    const auto body = image.body(def.token);
    // No more than two full ldarg instructions, three calls, and ret.
    if (body.has_eh || body.local_signature || body.il.size > 2 * 4 + 3 * 5 + 1) return {};
    const auto code = il::decode(body.il);
    if (code.size() != (readonly_view ? 6u : two ? 5u : 3u) ||
        code.front().code != Code::Ldarg || code.front().operand || code.back().code != Code::Ret) return {};
    for (const auto& ins : code) if (!ins.prefixes.empty()) return {};

    Chain chain;
    chain.buffer = source.arguments.front();
    chain.element = result.arguments.front();
    chain.span = span;
    std::size_t pos = 1;
    if (readonly_view) {
        const auto& borrow = code[pos++];
        if (borrow.code != Code::Call ||
            !intrinsic(scope, spec(table, caller, borrow.operand, chain.buffer), Service::InlineBorrow)) return {};
        chain.borrow = borrow.operand;
        chain.borrow_offset = borrow.il_offset;
    }
    const auto& cast = code[pos++];
    if (cast.code != Code::Call ||
        !intrinsic(scope, spec(table, caller, cast.operand, chain.buffer, chain.element), Service::InlineElement)) {
        return {};
    }
    chain.cast = cast.operand;
    chain.cast_offset = cast.il_offset;
    if (!two) return chain;
    if (code[pos].code != Code::Ldarg || code[pos].operand != 1 || code[pos + 1].code != Code::Call) return {};
    chain.use = code[pos + 1].operand;
    const auto use = spec(table, caller, chain.use, chain.element);
    if (!use.token || use.image != *core) return {};
    if (span) {
        // The binder also requires the reviewed borrowed-return IL of this
        // static factory, with the same element, signature and return type.
        if (!factory_signature(scope, use, result.definition)) return {};
    } else if (classify_service(scope, use) != Service::AddInt32) {
        return {};
    }
    return chain;
}

// Inline storage is a sequence of the declared element, not just a byte
// count. Check every reference position relative to its element stride.
inline Id extent(types::LayoutTable& layouts, const Chain& chain, Id* remaining) {
    const auto count = layouts.inline_count(chain.buffer, chain.element);
    const auto& whole = layouts.storage(chain.buffer);
    const auto& item = layouts.storage(chain.element);
    const auto& map = whole.reference_offsets();
    const auto& fields = item.reference_offsets();
    const auto& fn_map = whole.function_offsets();
    const auto& fn_fields = item.function_offsets();
    if (!count || !item.size_bytes() || whole.target().pointer_bytes != 8 ||
        whole.alignment_bytes() != item.alignment_bytes() ||
        whole.size_bytes() != std::uint64_t{count} * item.size_bytes() ||
        map.size() != std::uint64_t{count} * fields.size() ||
        fn_map.size() != std::uint64_t{count} * fn_fields.size()) return 0;
    if (remaining) {
        if (map.size() + fn_map.size() > *remaining) throw Failure{Error::LimitExceeded, "Inline array reference work limit"};
        *remaining -= static_cast<Id>(map.size() + fn_map.size());
    }
    for (std::size_t i = 0; i < map.size(); ++i) {
        if (map[i] != (i / fields.size()) * item.size_bytes() + fields[i % fields.size()]) return 0;
    }
    for (std::size_t i = 0; i < fn_map.size(); ++i) {
        if (fn_map[i] != (i / fn_fields.size()) * item.size_bytes() + fn_fields[i % fn_fields.size()]) return 0;
    }
    return count;
}

}  // namespace inline_detail

inline bool value_reinterpret_layouts(types::InstantiationTable& table, types::LayoutTable& layouts,
                                      types::TypeId from, types::TypeId to) {
    if (!from || !to || !layouts.belongs_to(table)) return false;
    const auto check = [&](types::TypeId id) -> const types::ManagedLayout* {
        const auto& type = table.type(id);
        if (type.element || type.open_definition || !type.definition.token ||
            !table.is_value_type(id) || types::is_byref_like(table, id)) {
            return nullptr;
        }
        const auto flags = table.scope().image(type.definition.image).tables().column(
            type.definition.token, 0) & 0x18u;
        if (flags != 0x08u && flags != 0x10u) return nullptr;
        const auto& stack = layouts.stack(id);
        const auto& storage = layouts.storage(id);
        if (storage.target().pointer_bytes != 8 || storage.target().align64_bytes != 8 ||
            storage.kind() != types::StorageKind::Value ||
            storage.rule() == types::LayoutRule::Auto ||
            !storage.size_bytes() || storage.size_bytes() != stack.layout.size_bytes() ||
            !storage.reference_offsets().empty() || storage.contains_functions() ||
            !stack.borrow_offsets.empty() || !storage.fully_covered()) {
            return nullptr;
        }
        return &storage;
    };
    const auto* src = check(from);
    const auto* dst = check(to);
    return src && dst && src->size_bytes() == dst->size_bytes() &&
           src->alignment_bytes() == dst->alignment_bytes();
}

inline bool value_reinterpret_call(const types::InstantiationTable& table, types::MethodId caller,
                                   const ir::ManagedBinding& binding, std::uint32_t offset,
                                   std::uint32_t* remaining = nullptr) {
    if (!supports_service(Service::ReinterpretValue) || !intrinsic_call::static_call(binding) ||
        binding.parameters.size() != 1 ||
        (binding.service && binding.service != static_cast<std::uint32_t>(Service::ReinterpretValue))) {
        return false;
    }
    const auto source = table.method(caller).definition;
    const auto& scope = table.scope();
    const auto input = binding.parameters[0];
    if (source.image != scope.core_library() || !scope.is_framework(source.image) ||
        has_writable_reinterpret_grant(scope, source) || bit_cast_body(table, caller) ||
        matches_string_constructor(scope, source, true) ||
        input.kind != ir::Kind::ByRef || !input.type || input.readonly_byref ||
        binding.value.kind != ir::Kind::ByRef || !binding.value.type ||
        binding.value.readonly_byref) {
        return false;
    }
    const auto nominal_explicit_or_seq = [&](types::TypeId id) {
        const auto& t = table.type(id);
        if (t.element || t.open_definition || !t.definition.token ||
            !table.is_value_type(id) || types::is_byref_like(table, id)) {
            return false;
        }
        const auto flags = scope.image(t.definition.image).tables().column(
            t.definition.token, 0) & 0x18u;
        return flags == 0x08u || flags == 0x10u;
    };
    if (!nominal_explicit_or_seq(input.type) || !nominal_explicit_or_seq(binding.value.type)) {
        return false;
    }
    const auto& target = table.method(binding.symbol);
    if (target.definition.image != source.image || target.vararg || !(target.flags & 0x10) ||
        target.arguments.size() != 2 || target.parameters.size() != 1 ||
        target.arguments[0] != input.type || target.arguments[1] != binding.value.type ||
        !matches_inline_projection(scope, target.definition, Service::InlineElement) ||
        !intrinsic_call::throwing_placeholder(scope, target.definition)) {
        return false;
    }
    const auto& param = table.type(target.parameters.front());
    const auto& result = table.type(target.result);
    if (param.element != 0x10 || param.arguments.size() != 1 || param.arguments[0] != input.type ||
        result.element != 0x10 || result.arguments.size() != 1 ||
        result.arguments[0] != binding.value.type) {
        return false;
    }
    if (remaining) {
        intrinsic_call::reserve_scans(source, offset,
                                      scope.image(source.image).body(source.token).il.size, *remaining);
    }
    return intrinsic_call::call_operand(table, caller, offset, binding.symbol) != 0;
}

inline bool is_value_reinterpret(types::InstantiationTable& table, types::LayoutTable& layouts,
                                 types::MethodId caller, const ir::ManagedBinding& binding,
                                 std::uint32_t offset, std::uint32_t* remaining = nullptr) {
    return value_reinterpret_call(table, caller, binding, offset, remaining) &&
           value_reinterpret_layouts(table, layouts, binding.parameters[0].type, binding.value.type);
}

inline bool valid_value_reinterpret_site(const types::InstantiationTable& table, types::MethodId caller,
                                         const ir::ManagedSite& site) {
    const auto& binding = site.binding;
    if (site.op != ir::ManagedOp::Call ||
        static_cast<Service>(binding.service) != Service::ReinterpretValue ||
        site.count != 1 || site.source != site.destination ||
        !(site.result == binding.value) ||
        !value_reinterpret_call(table, caller, binding, site.il_offset)) {
        return false;
    }
    bool matched = false;
    for (const auto& root : site.roots) {
        if (root.slot != site.source) continue;
        if (matched || !(root.value == binding.parameters[0])) return false;
        matched = true;
    }
    return matched;
}

inline InlineProjection prove_inline_projection(types::InstantiationTable& table, types::LayoutTable& layouts,
                                                types::MethodId caller, const std::vector<ir::Fact>& inputs = {},
                                                std::uint32_t* remaining = nullptr) {
    const auto chain = inline_detail::describe(table, caller);
    if (!chain.cast || !layouts.belongs_to(table)) return {};
    const auto def = table.method(caller).definition;
    if (!chain.span && !chain.use && !chain.borrow &&
        (chain.buffer == chain.element ||
         (def.image == table.scope().core_library() &&
          !has_writable_reinterpret_grant(table.scope(), def) &&
          value_reinterpret_layouts(table, layouts, chain.buffer, chain.element)))) {
        return {};
    }
    std::uint32_t count = 0;
    try {
        count = inline_detail::extent(layouts, chain, remaining);
    } catch (const Failure& f) {
        if (f.code != Error::Unsupported && f.code != Error::LimitExceeded) throw;
        throw Failure{f.code, f.reason, unknown_offset, chain.cast_offset, def.token, 0, def.image};
    }
    if (!count) return {};
    // A span can expose its Length without touching the underlying storage.
    // Only a proven nonnegative in-buffer length may leave the helper.
    if (chain.span && (inputs.size() != 2 || inputs[1].kind != ir::FactKind::I32 ||
                       inputs[1].bits > count)) {
        throw Failure{Error::Unsupported, "Unproven inline span extent",
                      unknown_offset, chain.cast_offset, def.token, 0, def.image};
    }
    const auto& helper = table.method(caller);
    const auto source = table.byref(chain.buffer);
    const auto target = table.byref(chain.element);
    InlineProjection result;
    result.cast = table.bind_method(caller, chain.cast);
    result.cast_offset = chain.cast_offset;
    result.span = chain.span;
    const auto& cast = table.method(result.cast);
    if (cast.parameters.size() != 1 || cast.parameters.front() != source || cast.result != target) return {};
    if (chain.borrow) {
        result.borrow = table.bind_method(caller, chain.borrow);
        result.borrow_offset = chain.borrow_offset;
        const auto& borrow = table.method(result.borrow);
        if (borrow.parameters.size() != 1 || borrow.parameters.front() != source || borrow.result != source) {
            return {};
        }
    }
    if (chain.use) {
        const auto id = table.bind_method(caller, chain.use);
        const auto& use = table.method(id);
        if (use.parameters.size() != 2 || use.parameters.front() != target ||
            use.parameters.back() != table.primitive(8) || use.result != helper.result ||
            (chain.span && !borrowed_span_return(table, id))) return {};
    }
    return result;
}

inline bool inline_reference(types::InstantiationTable& table, types::LayoutTable& layouts,
                             types::MethodId caller) {
    return prove_inline_projection(table, layouts, caller).returns_address();
}

inline bool valid_inline_site(const types::InstantiationTable& table, types::MethodId caller,
                              const ir::ManagedSite& site) {
    using namespace inline_detail;
    const auto& binding = site.binding;
    const auto operation = static_cast<Service>(binding.service);
    if ((operation != Service::InlineElement && operation != Service::InlineBorrow) ||
        !intrinsic_call::static_call(binding) || site.op != ir::ManagedOp::Call ||
        site.count != 1 || site.source != site.destination || site.input_facts.size() != 1 ||
        !(site.result == binding.value) ||
        binding.parameters.size() != 1 || binding.parameters[0].kind != ir::Kind::ByRef ||
        binding.value.kind != ir::Kind::ByRef || !binding.value.type ||
        binding.parameters[0].readonly_byref || binding.value.readonly_byref) return false;
    const auto& target = table.method(binding.symbol);
    const auto from = binding.parameters[0].type;
    if (!from || target.vararg || target.parameters.size() != 1 ||
        target.arguments.size() != (operation == Service::InlineBorrow ? 1u : 2u) ||
        target.arguments.front() != from || target.arguments.back() != binding.value.type ||
        !intrinsic(table.scope(), target.definition, operation)) return false;
    bool matched = false;
    for (const auto& root : site.roots) {
        if (root.slot != site.source) continue;
        if (matched || !(root.value == binding.parameters.front())) return false;
        matched = true;
    }
    if (!matched) return false;
    const auto chain = describe(table, caller);
    if (chain.cast) {
        const auto token = intrinsic_call::call_operand(table, caller, site.il_offset, binding.symbol);
        if (!token) return false;
        return operation == Service::InlineElement
            ? chain.cast == token && chain.cast_offset == site.il_offset
            : chain.borrow == token && chain.borrow_offset == site.il_offset;
    }
    // Existing single-element and span factory AsRef paths still need
    // their independently authenticated caller and closed borrowed type.
    const auto& method = table.method(caller);
    return operation == Service::InlineBorrow && method.definition.image == table.scope().core_library() &&
           classify_service_at(table.scope(), method.definition, target.definition) == operation &&
           intrinsic_call::call_operand(table, caller, site.il_offset, binding.symbol);
}

// Authenticate both the primitive and its closed caller. A match on the
// generic definitions alone cannot establish the declared element type.
inline void require_inline_element(types::InstantiationTable& table, types::LayoutTable& layouts,
                                   types::MethodId caller, types::MethodId target) {
    const auto& helper = table.method(caller);
    const auto& operation = table.method(target);
    const auto service = classify_service_at(table.scope(), helper.definition, operation.definition);
    if (layouts.belongs_to(table) && operation.parameters.size() == 1 &&
        !helper.parameters.empty() && operation.parameters[0] == helper.parameters[0]) {
        if (service == Service::InlineElement && helper.arguments.size() == 2 &&
            operation.arguments == helper.arguments &&
            layouts.inline_count(operation.arguments[0], operation.arguments[1])) {
            return;
        }
        if (service == Service::InlineBorrow && operation.arguments.size() == 1 &&
            operation.result == operation.parameters[0]) {
            // The single-element ReadOnlySpan<T> constructor closes T over
            // its owner. Static span helpers close it over the method.
            const auto& args = (helper.flags & 0x10) ? helper.arguments : table.type(helper.owner).arguments;
            if (!args.empty() && operation.arguments[0] == args[0]) {
                return;
            }
        }
    }
    throw Failure{Error::Unsupported, "Invalid inline array or span borrow"};
}

}  // namespace novaclr::bcl::net10

#endif
