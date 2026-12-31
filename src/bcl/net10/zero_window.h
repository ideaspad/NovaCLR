#ifndef NOVACLR_BCL_NET10_ZERO_WINDOW_H
#define NOVACLR_BCL_NET10_ZERO_WINDOW_H

#include "byte_clear.h"
#include "intrinsic_call.h"
#include "zero_consumer.h"
#include "types/assignability.h"
#include "types/layout_table.h"

namespace novaclr::bcl::net10 {
namespace zero_window_detail {

using Id = std::uint32_t;
using il::Code;

inline bool ref_to(const types::InstantiationTable& table, types::TypeId address, types::TypeId element) {
    const auto& type = table.type(address);
    return type.element == 0x10 && type.arguments.size() == 1 && type.arguments.front() == element;
}

inline bool shape(const types::InstantiationTable& table, const ir::ManagedBinding& binding) {
    if (binding.value.kind != ir::Kind::ByRef || !binding.value.type ||
        (table.type(binding.value.type).element != 0x18 && table.type(binding.value.type).element != 5) ||
        binding.parameters.size() != 1 ||
        !intrinsic_call::static_call(binding)) return false;
    const auto& target = table.method(binding.symbol);
    if (target.arguments.size() != 2 || target.parameters.size() != 1 || target.vararg ||
        target.definition.image != table.scope().core_library()) return false;
    const auto from = target.arguments[0], to = target.arguments[1];
    return !table.type(from).open_definition && ref_to(table, target.parameters[0], from) &&
           ref_to(table, target.result, to) &&
           binding.parameters[0] == ir::ValueType{ir::Kind::ByRef, from} &&
           binding.value == ir::ValueType{ir::Kind::ByRef, to};
}

inline bool declaration(const types::InstantiationTable& table, const ir::ManagedBinding& binding) {
    const auto target = table.method(binding.symbol).definition;
    return classify_service(table.scope(), target, {Service::ReinterpretByRef}) == Service::ReinterpretByRef &&
           intrinsic_call::throwing_placeholder(table.scope(), target);
}

inline bool exact_root(const ir::ManagedSite& site, ir::ValueType type) {
    bool found = false;
    for (const auto& root : site.roots) {
        if (root.slot != site.source) continue;
        if (found || !(root.value == type)) return false;
        found = true;
    }
    return found;
}

inline bool source(const types::InstantiationTable& table, const ir::ManagedSite& site) {
    return site.binding.service == static_cast<Id>(Service::StageZeroWindow) &&
           site.op == ir::ManagedOp::Call && site.count == 1 && site.source == site.destination &&
           site.input_facts.size() == 1 && site.result == site.binding.value &&
           shape(table, site.binding) && exact_root(site, site.binding.parameters.front());
}

struct Transfer {
    Id producer = 0;
    Id consumer = 0;
    Id offset = 0;
};

// While the request is on the stack, only ordinary count computation above
// it is allowed. Every possible entry into that interval must execute the
// producer. Any copy, alias, branch, exception entry or other use refuses.
inline Transfer transfer(const types::InstantiationTable& table, types::MethodId caller,
                         const ir::ManagedSite& site, Id* remaining = nullptr) {
    const auto def = table.method(caller).definition;
    const auto& scope = table.scope();
    const auto body = scope.image(def.image).body(def.token);
    if (body.has_eh) return {};
    if (remaining) intrinsic_call::reserve_scans(def, site.il_offset, body.il.size, *remaining);
    const auto code = il::decode(body.il);
    Transfer edge;
    Id depth = 0;
    for (const auto& ins : code) {
        if (ins.il_offset < site.il_offset) continue;
        if (ins.il_offset == site.il_offset) {
            if (!intrinsic_call::method_spec(table, caller, ins, site.binding.symbol)) return {};
            edge.producer = ins.operand;
            continue;
        }
        if (!edge.producer || !ins.prefixes.empty()) return {};
        if (ins.code == Code::Call) {
            if (depth != 1 || ((ins.operand >> 24) != 6 && (ins.operand >> 24) != 0x0a)) return {};
            edge.consumer = ins.operand;
            edge.offset = ins.il_offset;
            break;
        }
        switch (ins.code) {
        case Code::Nop:
            break;
        case Code::Ldarg:
        case Code::Ldloc:
        case Code::LdcI4:
        case Code::Sizeof:
            ++depth;
            break;
        case Code::Ldfld:
        case Code::ConvI:
        case Code::ConvU:
            if (!depth) return {};
            break;
        case Code::Mul:
        case Code::Div:
        case Code::DivUn:
            if (depth < 2) return {};
            --depth;
            break;
        default:
            return {};
        }
    }
    if (!edge.consumer) return {};
    const auto enters = [&](Id offset) { return offset > site.il_offset && offset <= edge.offset; };
    for (const auto& ins : code) {
        if (((ins.code >= Code::Br && ins.code <= Code::BltUn) || ins.code == Code::Leave) &&
            enters(ins.operand)) return {};
        for (const auto target : ins.targets) if (enters(target)) return {};
    }
    const auto callee = scope.method(def.image, edge.consumer);
    if (remaining) {
        const auto& image = scope.image(callee.image);
        if (!image.method(callee.token).rva) return {};
        const auto bytes = image.body(callee.token).il.size;
        intrinsic_call::reserve_scans(def, site.il_offset, bytes, *remaining);
    }
    if (table.type(site.binding.value.type).element == 5) {
        return byte_clear::verify(scope, callee) ? edge : Transfer{};
    }
    return zero_consumer::verify(scope, callee) ? edge : Transfer{};
}

inline Id checked_target(const types::InstantiationTable& table, types::MethodId caller,
                         const ir::ManagedSite& site, const ir::CheckedMethod& checked, Transfer edge) {
    const auto def = table.method(caller).definition;
    const auto target = table.scope().method(def.image, edge.consumer);
    Id found = 0;
    for (const auto& other : checked.sites) {
        if (other.il_offset != edge.offset) continue;
        const auto& b = other.binding;
        if (found || other.op != ir::ManagedOp::Call || b.service || other.source != site.source ||
            other.count != 2 || other.result.kind != ir::Kind::Void || !intrinsic_call::static_call(b) ||
            b.parameters.size() != 2 || !(b.parameters[0] == site.result) ||
            b.parameters[1].kind != ir::Kind::NativeInt || table.type(b.parameters[1].type).element != 0x19 ||
            table.method(b.symbol).definition != target || !exact_root(other, site.result)) return 0;
        found = b.symbol;
    }
    return found;
}

}  // namespace zero_window_detail

inline bool bind_zero_window(types::InstantiationTable& table, types::LayoutTable& layouts,
                             ir::ManagedBinding& binding) {
    using namespace zero_window_detail;
    if (!shape(table, binding) || table.type(binding.value.type).element != 0x18 ||
        !declaration(table, binding)) return false;
    const auto from = binding.parameters[0].type;
    if (!layouts.belongs_to(table) || types::is_byref_like(table, from) ||
        !layouts.stack(from).borrow_offsets.empty()) return false;
    const auto& storage = layouts.storage(from);
    const auto word = storage.target().pointer_bytes;
    if (word != 8 || (storage.reference_offsets().empty() && !storage.contains_functions()) ||
        !storage.size_bytes() || storage.size_bytes() % word) return false;
    binding.service = static_cast<Id>(Service::StageZeroWindow);
    return true;
}

inline bool bind_byte_clear(types::InstantiationTable& table, types::LayoutTable& layouts,
                            types::MethodId caller, ir::ManagedBinding& binding,
                            std::uint32_t offset, std::uint32_t& remaining) {
    using namespace zero_window_detail;
    const auto source = table.method(caller).definition;
    if (source.image != table.scope().core_library() || !layouts.belongs_to(table)) return false;
    if (const auto op = byte_clear::operation(table, caller, binding, offset, &remaining);
        op != Service::Managed) {
        const auto element = table.method(binding.symbol).arguments.front();
        if (types::is_byref_like(table, element) || !layouts.stack(element).borrow_offsets.empty() ||
            !layouts.storage(element).reference_offsets().empty() ||
            layouts.storage(element).contains_functions()) return false;
        binding.service = static_cast<Id>(op);
        return true;
    }
    if (!shape(table, binding) || table.type(binding.value.type).element != 5 ||
        !declaration(table, binding)) return false;
    const auto from = binding.parameters.front().type;
    if (types::is_byref_like(table, from) || !layouts.stack(from).borrow_offsets.empty()) return false;
    const auto& storage = layouts.storage(from);
    if (storage.target().pointer_bytes != 8 || !storage.size_bytes() ||
        !storage.reference_offsets().empty() || storage.contains_functions()) return false;
    ir::ManagedSite candidate{};
    candidate.binding = binding;
    candidate.il_offset = offset;
    if (!transfer(table, caller, candidate, &remaining).consumer) return false;
    binding.service = static_cast<Id>(Service::StageZeroWindow);
    return true;
}

inline bool valid_zero_window_site(const types::InstantiationTable& table, types::MethodId caller,
                                   const ir::ManagedSite& site, const ir::CheckedMethod* checked = nullptr) {
    using namespace zero_window_detail;
    if (!source(table, site) || !declaration(table, site.binding)) return false;
    const auto edge = transfer(table, caller, site);
    return edge.consumer && (!checked || checked_target(table, caller, site, *checked, edge));
}

inline void require_zero_window_site(types::InstantiationTable& table, types::MethodId caller,
                                     const ir::CheckedMethod& checked, const ir::ManagedSite& site,
                                     std::uint32_t& remaining) {
    using namespace zero_window_detail;
    if (site.binding.service != static_cast<Id>(Service::StageZeroWindow)) return;
    const auto def = table.method(caller).definition;
    const auto edge = source(table, site) && declaration(table, site.binding)
        ? transfer(table, caller, site, &remaining) : Transfer{};
    if (!edge.consumer || table.bind_method(caller, edge.producer) != site.binding.symbol ||
        table.bind_method(caller, edge.consumer) != checked_target(table, caller, site, checked, edge)) {
        throw Failure{Error::Unsupported, "Unproven native-word zero consumer",
                      unknown_offset, site.il_offset, def.token, 0, def.image};
    }
}

}  // namespace novaclr::bcl::net10

#endif
