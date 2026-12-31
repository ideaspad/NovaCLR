#ifndef NOVACLR_BCL_NET10_BIT_CAST_H
#define NOVACLR_BCL_NET10_BIT_CAST_H

#include "service_catalog.h"
#include "ir/checked.h"
#include "types/assignability.h"
#include "types/layout_table.h"

#include <algorithm>

namespace novaclr::bcl::net10 {

// The public method remains managed. These checks authorize only the two
// adjacent VM operations on the address of its by-value parameter.
inline bool bit_cast_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& scope = table.scope();
    const auto& method = table.method(caller);
    const auto def = method.definition;
    if (def.token != 0x06008369 || def.image != scope.core_library() || !scope.is_framework(def.image)) {
        return false;
    }
    const auto& image = scope.image(def.image);
    const auto info = image.method(def.token);
    const auto body = image.body(def.token);
    constexpr std::uint8_t signature[]{0x10, 2, 1, 0x1e, 1, 0x1e, 0};
    constexpr std::uint8_t code[]{
        0xfe, 0x1c, 0x2b, 0, 0, 0x1b, 0xfe, 0x1c, 0x32, 0, 0, 0x1b, 0x33, 0x22,
        0xd0, 0x2b, 0, 0, 0x1b, 0x28, 0x81, 0x0a, 0, 6, 0x28, 0xcc, 0x0a, 0, 6, 0x2c, 0x11,
        0xd0, 0x32, 0, 0, 0x1b, 0x28, 0x81, 0x0a, 0, 6, 0x28, 0xcc, 0x0a, 0, 6, 0x2d, 5,
        0x28, 0x89, 0x24, 0, 6, 0x0f, 0, 0x28, 0x55, 0, 0, 0x2b, 0x28, 0x1a, 0x12, 0, 0x2b, 0x2a
    };
    if (info.name != "BitCast" || info.flags != 0x96 || info.impl_flags != 0x100 ||
        info.owner != scope.find_type(def.image, "System.Runtime.CompilerServices", "Unsafe").token ||
        info.signature.size != sizeof(signature) ||
        !std::equal(signature, signature + sizeof(signature), info.signature.data) ||
        body.has_eh || body.local_signature || body.init_locals || body.max_stack != 2 ||
        body.il.size != sizeof(code) || !std::equal(code, code + sizeof(code), body.il.data) ||
        method.arguments.size() != 2 || method.parameters.size() != 1 ||
        method.parameters[0] != method.arguments[0] || method.result != method.arguments[1]) {
        throw Failure{Error::Unsupported, "Unverified BitCast implementation"};
    }
    return true;
}

// Identity BitCast<T, T> preserves exact slot representation, GC roots,
// and managed borrows without inspecting or reinterpreting raw bytes.
inline bool bit_cast_identity_type(const types::InstantiationTable& table, types::TypeId id) {
    if (!id) return false;
    const auto& info = table.type(id);
    if (info.open_definition || info.element == 0x01 || info.element == 0x16 ||
        !table.is_value_type(id)) {
        return false;
    }
    if (!info.element) {
        const auto& scope = table.scope();
        const auto core = scope.core_library();
        if (core && info.definition.image == *core && scope.is_framework(*core)) {
            if (info.definition == scope.find_type(*core, "System", "RuntimeArgumentHandle") ||
                info.definition == scope.find_type(*core, "System", "ArgIterator")) {
                return false;
            }
        }
    }
    return true;
}

inline bool bit_cast_identity(const types::InstantiationTable& table, types::MethodId caller) {
    if (!bit_cast_body(table, caller)) return false;
    const auto& args = table.method(caller).arguments;
    return args.size() == 2 && args[0] == args[1] && bit_cast_identity_type(table, args[0]);
}

inline void require_bit_cast_layout(types::InstantiationTable& table, types::LayoutTable& layouts,
                                    types::MethodId caller) {
    const auto& args = table.method(caller).arguments;
    if (args.size() != 2) {
        throw Failure{Error::Unsupported, "BitCast requires equal storage widths"};
    }
    if (args[0] == args[1]) {
        if (!bit_cast_identity_type(table, args[0])) {
            throw Failure{Error::Unsupported, "BitCast requires ordinary value storage"};
        }
        const auto& stack = layouts.stack(args[0]);
        if (!stack.layout.size_bytes()) {
            throw Failure{Error::Unsupported, "BitCast requires a closed reference-free layout"};
        }
        return;
    }
    const auto width = [&](types::TypeId id) {
        if (!bit_cast_identity_type(table, id) || types::is_byref_like(table, id)) {
            throw Failure{Error::Unsupported, "BitCast requires ordinary value storage"};
        }
        const auto& stack = layouts.stack(id);
        const auto& layout = layouts.storage(id);
        if (!layout.reference_offsets().empty() || layout.contains_functions() ||
            !stack.borrow_offsets.empty() ||
            !layout.size_bytes() || layout.size_bytes() != stack.layout.size_bytes() ||
            layout.rule() == types::LayoutRule::Auto || !layout.fully_covered()) {
            throw Failure{Error::Unsupported, "BitCast requires a closed reference-free layout"};
        }
        return layout.size_bytes();
    };
    if (width(args[0]) != width(args[1])) {
        throw Failure{Error::Unsupported, "BitCast requires equal storage widths"};
    }
}

inline Service bit_cast_service(const types::InstantiationTable& table, types::MethodId caller,
                                const ir::ManagedBinding& binding, std::uint32_t offset) {
    if (!binding.symbol || !bit_cast_body(table, caller)) {
        throw Failure{Error::Unsupported, "Unverified BitCast memory operation"};
    }
    const auto& source = table.method(caller);
    const auto& callee = table.method(binding.symbol);
    const auto& args = callee.arguments;
    const auto as = offset == 0x37;
    const bool identity = source.arguments.size() == 2 && source.arguments[0] == source.arguments[1] &&
                          bit_cast_identity_type(table, source.arguments[0]);
    const auto expected_decl = as ? Service::ReinterpretByRef : Service::ReadUnaligned;
    const auto expected_op = identity ? (as ? Service::BitCastIdentityView : Service::BitCastIdentity)
                                      : expected_decl;
    const auto valid_result_kind = [](ir::Kind kind) {
        return kind == ir::Kind::Value || kind == ir::Kind::I32 || kind == ir::Kind::I64 ||
               kind == ir::Kind::NativeInt || kind == ir::Kind::F32 || kind == ir::Kind::F64;
    };
    if ((!as && offset != 0x3c) || source.arguments.size() != 2 || source.owner != callee.owner ||
        binding.parameters.size() != 1 || binding.owner.kind != ir::Kind::Void ||
        binding.parameters[0].kind != ir::Kind::ByRef || !binding.parameters[0].type ||
        binding.parameters[0].readonly_byref ||
        (!identity && (source.arguments[0] == source.arguments[1] ||
                       !bit_cast_identity_type(table, source.arguments[0]) ||
                       !bit_cast_identity_type(table, source.arguments[1]) ||
                       types::is_byref_like(table, source.arguments[0]) ||
                       types::is_byref_like(table, source.arguments[1]))) ||
        (as ? args.size() != 2 || !args[1] || args[0] != source.arguments[0] ||
              table.type(args[1]).element != 5 || binding.parameters[0].type != args[0] ||
              !(binding.value == ir::ValueType{ir::Kind::ByRef, args[1]})
            : args.size() != 1 || args[0] != source.arguments[1] || binding.value.type != args[0] ||
              binding.value.readonly_byref || !valid_result_kind(binding.value.kind) ||
              table.type(binding.parameters[0].type).element != 5) ||
        classify_service(table.scope(), callee.definition, {expected_decl}) != expected_decl) {
        throw Failure{Error::Unsupported, "Unverified BitCast memory operation"};
    }
    ir::ManagedBinding expected{};
    expected.symbol = binding.symbol;
    expected.service = binding.service;
    expected.value = binding.value;
    expected.parameters = {binding.parameters[0]};
    if (!(binding == expected)) {
        throw Failure{Error::Unsupported, "Unverified BitCast memory operation"};
    }
    return expected_op;
}

inline bool valid_bit_cast_identity_site(const types::InstantiationTable& table,
                                         types::MethodId caller,
                                         const ir::ManagedSite& site,
                                         const ir::CheckedMethod* checked = nullptr) {
    const auto op = static_cast<Service>(site.binding.service);
    const auto has_source_root = [](const ir::ManagedSite& candidate) {
        if (candidate.binding.parameters.size() != 1) return false;
        bool matched = false;
        for (const auto& root : candidate.roots) {
            if (root.slot != candidate.source) continue;
            if (matched || !(root.value == candidate.binding.parameters.front())) return false;
            matched = true;
        }
        return matched;
    };
    const auto valid_call = [&](const ir::ManagedSite& candidate, Service expected_op,
                                std::uint32_t expected_offset) {
        return static_cast<Service>(candidate.binding.service) == expected_op &&
               candidate.op == ir::ManagedOp::Call && candidate.il_offset == expected_offset &&
               candidate.count == 1 && candidate.source == candidate.destination &&
               candidate.result == candidate.binding.value && has_source_root(candidate) &&
               bit_cast_service(table, caller, candidate.binding, expected_offset) == expected_op;
    };
    if (op != Service::BitCastIdentityView && op != Service::BitCastIdentity) {
        return false;
    }
    try {
        if (!bit_cast_identity(table, caller) ||
            !valid_call(site, op, op == Service::BitCastIdentityView ? 0x37u : 0x3cu)) {
            return false;
        }
        if (!checked) return true;
        std::uint32_t matched = 0;
        std::uint32_t idx = 0;
        for (std::uint32_t i = 0; i < checked->instructions.size(); ++i) {
            const auto& ins = checked->instructions[i];
            if (ins.op != ir::Op::Managed || ins.y >= checked->sites.size()) continue;
            if (&checked->sites[ins.y] == &site) {
                ++matched;
                idx = i;
            }
        }
        const std::uint32_t back = op == Service::BitCastIdentityView ? 1u : 2u;
        if (matched != 1 || idx < back || idx - back + 4 > checked->instructions.size()) {
            return false;
        }
        const std::uint32_t tail = idx - back;
        bool in_single_block = false;
        for (const auto& block : checked->blocks) {
            if (tail >= block.first && tail + 4 == block.first + block.count) {
                in_single_block = true;
                break;
            }
        }
        if (!in_single_block) return false;
        const std::uint32_t src = site.source;
        const auto target_type = table.method(caller).arguments.front();
        const auto& i_addr = checked->instructions[tail];
        const auto& i_view = checked->instructions[tail + 1];
        const auto& i_load = checked->instructions[tail + 2];
        const auto& i_ret = checked->instructions[tail + 3];
        if (i_addr.op != ir::Op::Managed || i_addr.il_offset != 0x35u || i_addr.x != 0 ||
            i_addr.z != 1 || i_addr.y >= checked->sites.size() ||
            i_view.op != ir::Op::Managed || i_view.il_offset != 0x37u || i_view.x != src ||
            i_view.z != 1 || i_view.y >= checked->sites.size() ||
            i_load.op != ir::Op::Managed || i_load.il_offset != 0x3cu || i_load.x != src ||
            i_load.z != 1 || i_load.y >= checked->sites.size() ||
            i_ret.il_offset != 0x41u) {
            return false;
        }
        const auto& addr_site = checked->sites[i_addr.y];
        const auto& view_site = checked->sites[i_view.y];
        const auto& load_site = checked->sites[i_load.y];
        if (addr_site.op != ir::ManagedOp::Address || addr_site.il_offset != 0x35u ||
            addr_site.source != 0 || addr_site.count != 1 || addr_site.destination != src ||
            !(addr_site.result == ir::ValueType{ir::Kind::ByRef, target_type}) ||
            !(addr_site.binding == ir::ManagedBinding{})) {
            return false;
        }
        if (view_site.source != src || load_site.source != src ||
            &site != (op == Service::BitCastIdentityView ? &view_site : &load_site) ||
            !valid_call(view_site, Service::BitCastIdentityView, 0x37u) ||
            !valid_call(load_site, Service::BitCastIdentity, 0x3cu)) {
            return false;
        }
        if (i_ret.op == ir::Op::Ret) {
            return i_ret.x == src && load_site.result.kind == ir::Kind::I32;
        }
        if (i_ret.op != ir::Op::Managed || i_ret.x != src || i_ret.z != 1 ||
            i_ret.y >= checked->sites.size()) {
            return false;
        }
        const auto& ret_site = checked->sites[i_ret.y];
        ir::ManagedBinding expected_ret{};
        if (load_site.result.kind == ir::Kind::I32) {
            expected_ret.value = load_site.result;
        }
        return ret_site.op == ir::ManagedOp::Return && ret_site.il_offset == 0x41u &&
               ret_site.source == src && ret_site.count == 1 && ret_site.destination == 0 &&
               ret_site.result == ir::ValueType{} && ret_site.binding == expected_ret;
    } catch (const Failure&) {
        return false;
    }
}

}  // namespace novaclr::bcl::net10

#endif
