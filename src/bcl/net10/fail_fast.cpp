#include "fail_fast.h"

#include "il/verify.h"
#include "service_catalog.h"

#include <algorithm>
#include <iterator>

namespace novaclr::bcl::net10 {
namespace {

using Index = std::uint32_t;
using ir::Kind;
using ir::ManagedOp;
using types::InstantiationTable;
using types::MethodId;

void require(bool ok, Index offset = unknown_offset) {
    if (!ok) {
        throw Failure{Error::Unsupported, "Unverified terminal call projection", unknown_offset, offset};
    }
}

template<std::size_t N>
bool exact(Bytes bytes, const std::uint8_t (&expected)[N]) {
    return bytes.size == N && std::equal(expected, expected + N, bytes.data);
}

// Keep the original instruction boundaries while removing only the
// non-escaping native-handle representation. The inspection pass below
// authenticates each operand and both straight-line control flows.
template<std::size_t N>
ir::CheckedMethod project(const Index (&offsets)[N], const ir::ManagedBinding& target,
                          Index token, bool marshaller) {
    const auto call_offset = marshaller ? 24u : 15u;
    // The two stack handles are identity views of the original borrows.
    constexpr std::uint8_t first[] = {2,0,3,4,0,5,0x28,0x51,5,0,6,0x2a};
    // Keep string references live across the two local transfers. Pinning
    // and releasing native pointers have no representation in this VM.
    constexpr std::uint8_t second[] = {
        5,0,0x0b,7,0,0x0a, 3,0,0x0d,9,0,0x0c, 2,8,4,6,0x28,0x90,5,0,6,
        0,0,0,0,0,0,0x2a
    };
    il::ManagedInput input;
    input.arguments = target.parameters;
    if (marshaller) {
        input.locals.assign(4, target.parameters[1]);
    }
    struct Call {
        Index token;
        Index index;
        const ir::ManagedBinding* binding;
    };
    Call call{token, marshaller ? 16u : 6u, &target};
    input.bind = [](void* ctx, ManagedOp op, Index operand, Index offset) {
        const auto& site = *static_cast<const Call*>(ctx);
        require(op == ManagedOp::Call && offset == site.index && operand == site.token);
        return *site.binding;
    };
    const auto il = marshaller ? Bytes{second, sizeof(second)} : Bytes{first, sizeof(first)};
    auto checked = il::verify({il, 4, static_cast<Index>(input.locals.size()), 4, false,
                               false, &call, nullptr, &input});
    require(checked.instructions.size() == N && checked.blocks.size() == 1);
    bool found = false;
    for (std::size_t i = 0; i < N; ++i) {
        auto& ins = checked.instructions[i];
        ins.il_offset = offsets[i];
        if (ins.op == ir::Op::Managed) {
            auto& site = checked.sites.at(ins.y);
            site.il_offset = ins.il_offset;
            if (site.op == ManagedOp::Call) {
                require(!found && site.il_offset == call_offset && site.count == 4 &&
                        site.binding == target, call_offset);
                found = true;
            }
        }
    }
    require(found, call_offset);
    return checked;
}

}  // namespace

bool terminal_wrapper(const InstantiationTable& table, MethodId caller) {
    const auto def = table.method(caller).definition;
    const auto& scope = table.scope();
    return (def.token == 0x06000550 || def.token == 0x06000551) &&
           scope.core_library() == def.image && scope.is_framework(def.image);
}

ir::CheckedMethod verify_terminal_wrapper(InstantiationTable& table, MethodId caller,
                                           MethodId& next) {
    const auto source = table.method(caller).definition;
    const auto& scope = table.scope();
    require(terminal_wrapper(table, caller));
    const auto& image = scope.image(source.image);
    const auto wrapper_id = table.entry({source.image, 0x06000550});
    const auto& wrapper = table.method(wrapper_id);
    const auto wrapper_info = image.method(wrapper.definition.token);
    const auto marshal_id = table.bind_method(wrapper_id, 0x06000551);
    const auto& marshal = table.method(marshal_id);
    const auto marshal_info = image.method(marshal.definition.token);
    const auto sink_id = table.bind_method(marshal_id, 0x06000590);
    const auto& sink = table.method(sink_id);
    const auto service = classify_service_at(scope, marshal.definition, sink.definition);
    require(service == Service::RefuseFailFast && wrapper.owner == marshal.owner &&
            marshal.owner == sink.owner && wrapper.parameters.size() == 4 &&
            wrapper_info.name == "FailFast" && marshal_info.name == "FailFast" &&
            wrapper_info.flags == 0x91 && marshal_info.flags == 0x91 &&
            !wrapper_info.impl_flags && !marshal_info.impl_flags);
    const auto bridge = image.body(wrapper.definition.token);
    const auto pins = image.body(marshal.definition.token);
    // The loader authenticates the complete package. Check both exact
    // signatures and the entire lifetimes of the two stack-only handles.
    constexpr std::uint8_t first_sig[] = {0,4,1,0x10,0x11,0x8e,0xec,0x0e,0x12,0x82,0x4c,0x0e};
    constexpr std::uint8_t second_sig[] = {0,4,1,0x11,0x9f,8,0x0e,0x11,0x9e,0xfc,0x0e};
    constexpr std::uint8_t local_sig[] = {7,4,15,1,0x45,16,3,15,1,0x45,16,3};
    constexpr std::uint8_t first[] = {
        2,0x73,0xba,0x83,0,6,3,0x0f,2,0x28,0x6a,1,0,0x2b,5,0x28,0x51,5,0,6,0x2a
    };
    constexpr std::uint8_t second[] = {
        5,0x28,0x9e,0x7f,0,6,0x0b,7,0xe0,0x0a,3,0x28,0x9e,0x7f,0,6,0x0d,9,0xe0,0x0c,
        2,8,4,6,0x28,0x90,5,0,6,0x16,0xe0,0x0d,0x16,0xe0,0x0b,0x2a
    };
    const auto& rows = image.tables();
    require(!bridge.has_eh && !bridge.local_signature && bridge.max_stack >= 4 &&
            !pins.has_eh && pins.local_signature && pins.max_stack >= 4 &&
            exact(wrapper_info.signature, first_sig) && exact(marshal_info.signature, second_sig) &&
            exact(rows.blob(rows.column(pins.local_signature, 0)), local_sig) &&
            exact(bridge.il, first) && exact(pins.il, second));

    const auto& mark = table.type(wrapper.parameters[0]);
    require(mark.element == 0x10 && mark.arguments.size() == 1 &&
            table.type(mark.arguments[0]).definition == scope.find_type(
                source.image, "System.Threading", "StackCrawlMark") &&
            wrapper.parameters[1] == table.core_type("String") &&
            wrapper.parameters[2] == table.core_type("Exception") &&
            wrapper.parameters[3] == wrapper.parameters[1]);
    ir::ManagedBinding target;
    target.parameters = {{Kind::ByRef, mark.arguments[0]}, {Kind::Ref, wrapper.parameters[1]},
                         {Kind::Ref, wrapper.parameters[2]}, {Kind::Ref, wrapper.parameters[3]}};
    next = 0;
    if (caller == wrapper_id) {
        constexpr Index offsets[] = {0,1,6,7,9,14,15,20};
        next = marshal_id;
        target.symbol = marshal_id;
        return project(offsets, target, marshal.definition.token, false);
    }
    require(caller == marshal_id);
    constexpr Index offsets[] = {0,1,6,7,8,9,10,11,16,17,18,19,20,21,22,23,24,29,30,31,32,33,34,35};
    target.symbol = sink_id;
    target.service = static_cast<Index>(service);
    return project(offsets, target, sink.definition.token, true);
}

}  // namespace novaclr::bcl::net10
