#include "pinned_move.h"

#include "pinned_arguments.h"
#include "service_catalog.h"
#include "types/pinned_local.h"

#include <algorithm>

namespace novaclr::bcl::net10 {
namespace {

using il::Code;
using ir::Kind;
using ir::ManagedOp;
using Index = std::uint32_t;

using pinned_arguments::require;

}  // namespace

std::optional<PinnedMoveProof> prove_pinned_move(types::InstantiationTable& table,
                                                 types::MethodId caller) {
    const auto& scope = table.scope();
    const auto& method = table.method(caller);
    const auto source = method.definition;
    if (scope.core_library() != source.image || !scope.is_framework(source.image) ||
        (method.parameters.size() != 2 && method.parameters.size() != 3) || !method.arguments.empty() ||
        table.type(method.result).element != 1 || !(method.flags & 0x10)) {
        return std::nullopt;
    }
    const auto& image = scope.image(source.image);
    if (!image.method(source.token).rva) {
        return std::nullopt;
    }
    const auto body = image.body(source.token);
    if (!body.local_signature || body.has_eh) {
        return std::nullopt;
    }
    const auto count = static_cast<Index>(method.parameters.size());
    const auto locals = types::declared_locals(table, caller);
    if (locals.parameters.size() < count - 1 || locals.parameters.size() > 3 ||
        !std::all_of(locals.parameters.begin(), locals.parameters.end(), pinned_arguments::pinned_or_spill)) {
        return std::nullopt;
    }

    const auto byte = table.primitive(5);
    const auto address = table.byref(byte);
    const auto length = table.primitive(0x19);
    if (method.parameters.back() != length ||
        !std::all_of(method.parameters.begin(), method.parameters.end() - 1,
                     [address](Index type) { return type == address; })) {
        return std::nullopt;
    }

    const auto code = il::decode(body.il);
    const auto call = pinned_arguments::prove(locals.parameters, count, code, body.max_stack);
    const auto owner = method.owner;
    const auto target = table.bind_method(caller, call.token);
    const auto& callee = table.method(target);
    const auto service = count == 2 ? Service::ClearBytes : Service::MoveBytes;
    require(callee.owner == owner && callee.definition.image == source.image &&
            callee.definition.token == call.token &&
            classify_service_at(scope, source, callee.definition) == service, call.offset);

    PinnedMoveProof proof;
    proof.offset_ = call.offset;
    proof.token_ = call.token;
    proof.il_.assign(body.il.data, body.il.data + body.il.size);
    for (const auto& ins : code) {
        // Every elided instruction was proven to be a private, one-byte
        // operation. No raw pointer enters the frame or its root map.
        if (ins.code != Code::Ldarg && ins.code != Code::Call && ins.code != Code::Ret) {
            proof.il_[ins.il_offset] = static_cast<std::uint8_t>(Code::Nop);
        }
    }
    proof.target_.symbol = target;
    proof.target_.service = static_cast<Index>(service);
    proof.target_.parameters.assign(count - 1, {Kind::ByRef, byte});
    proof.target_.parameters.push_back({Kind::NativeInt, length});
    return proof;
}

ir::ManagedBinding PinnedMoveProof::binding(ManagedOp op, Index token, Index offset) const {
    require(op == ManagedOp::Call && token == token_ && offset == offset_, offset);
    return target_;
}

void PinnedMoveProof::validate(const ir::CheckedMethod& checked) const {
    const auto count = static_cast<Index>(target_.parameters.size());
    const auto projected = il::decode(il());
    require((count == 2 || count == 3) && checked.argument_count == count && checked.slot_count == 2 * count &&
            !checked.local_count && checked.locals.empty() && checked.proofs.empty() &&
            !checked.returns_value && checked.regions.empty() && checked.blocks.size() == 1 &&
            checked.instructions.size() == projected.size() && checked.sites.size() == count + 1 &&
            checked.blocks[0].first == 0 && checked.blocks[0].count == projected.size() &&
            !checked.blocks[0].stack_height, 0);
    const auto address = target_.parameters[0];
    Index next_site = 0;
    std::vector<ir::Root> roots;
    for (Index arg = 0; arg < count - 1; ++arg) {
        roots.push_back({arg, address});
    }
    for (std::size_t i = 0; i < projected.size(); ++i) {
        const auto& ins = checked.instructions[i];
        const auto offset = projected[i].il_offset;
        require(ins.il_offset == offset, offset);
        if (projected[i].code == Code::Nop || projected[i].code == Code::Ret) {
            require(ins.op == (projected[i].code == Code::Nop ? ir::Op::Nop : ir::Op::RetVoid), offset);
            continue;
        }
        require(ins.op == ir::Op::Managed && ins.y == next_site && ins.y < checked.sites.size(), offset);
        const auto& site = checked.sites[next_site++];
        require(site.il_offset == offset && site.source == ins.x && site.count == ins.z &&
                site.roots == roots, offset);
        if (offset == offset_) {
            require(site.op == ManagedOp::Call && site.binding == target_ &&
                    site.source == count && site.count == count && site.result.kind == Kind::Void, offset);
        } else {
            const auto arg = projected[i].operand;
            require(arg < count && site.op == ManagedOp::Copy && site.binding == ir::ManagedBinding{} &&
                    site.source == arg && site.destination == count + arg &&
                    site.count == 1 && site.result == target_.parameters[arg], offset);
            if (arg < count - 1) {
                roots.push_back({site.destination, address});
            }
        }
    }
}

}  // namespace novaclr::bcl::net10
