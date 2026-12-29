#include "vm/reflection/catalog.h"

#include "vm/typed/frame_map.h"
#include "vm/typed/generic.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace novaclr::vm::reflection {
namespace {

using metadata::ElementType;
using metadata::TypeNode;

bool int32_type(const TypeNode& type) {
    return type.kind == ElementType::I4 && type.children.empty();
}

// No token operands, calls, addresses, object or static storage. Apply the
// restriction to the whole decoded body, including unreachable instructions.
bool scalar_opcode(uint32_t op) {
    return op == 0 || (op >= 0x02 && op <= 0x0e) || op == 0x10 || op == 0x11 || op == 0x13 ||
           (op >= 0x15 && op <= 0x20) || op == 0x25 || op == 0x26 ||
           (op >= 0x2a && op <= 0x45) || (op >= 0x58 && op <= 0x69) || op == 0x6d ||
           (op >= 0xd6 && op <= 0xdb) || (op >= 0xfe01 && op <= 0xfe05) ||
           op == 0xfe09 || op == 0xfe0b || op == 0xfe0c || op == 0xfe0e;
}

typed::Plan prepare(const metadata::Image& image, const MethodInfo& info) {
    const auto& method = image.methods.at((info.token & 0xffffff) - 1);
    if (info.contains_generic_parameters() || !(method.flags & 0x10) ||
        method.calling_convention != (info.method_arguments.empty() ? 0 : 0x10) ||
        !method.il_size || (method.impl_flags & 0x27u) || (method.flags & 0x2400u) ||
        method.has_sections || !int32_type(info.result.type) ||
        !std::all_of(info.type_arguments.begin(), info.type_arguments.end(), int32_type) ||
        !std::all_of(info.method_arguments.begin(), info.method_arguments.end(), int32_type) ||
        !std::all_of(info.parameters.begin(), info.parameters.end(),
                     [](const ParameterInfo& p) { return int32_type(p.type); })) {
        typed::fail(info.token, 0, 5, "reflection: expected closed static Int32 method");
    }
    if (uint64_t{method.max_stack} + method.parameter_count + method.local_count + 1 > 65536) {
        typed::fail(info.token, 0, 7, "reflection: register limit");
    }

    const typed::Module module(image);
    if (module.owners.at(info.token) != info.declaring_type ||
        method.parameter_count != info.parameters.size()) {
        typed::fail(info.token, 0, 3, "reflection: inconsistent method binding");
    }
    if (module.classes.at(0x02000001u).initializer || module.classes.at(info.declaring_type).initializer) {
        typed::fail(info.token, 0, 5, "reflection: static initialization required");
    }
    typed::Plan plan;
    plan.image = &image;
    plan.entry = info.token;
    plan.classes = module.classes;
    auto& fn = plan.methods[info.token];
    fn.method = &method;
    fn.owner = info.declaring_type;
    constexpr typed::Type integer{typed::Kind::I32};
    fn.signature.result = integer;
    fn.signature.parameters.assign(info.parameters.size(), integer);
    // A definition may have no MethodSpec in this image. Project both scopes
    // from the checked arguments, then restrict the actual stack slots.
    fn.method_arguments.assign(info.method_arguments.size(), integer);
    fn.declaring_arguments.assign(info.type_arguments.size(), integer);
    fn.locals = typed::closed_locals(module, method, fn.method_arguments, fn.declaring_arguments);
    for (const auto local : fn.locals) {
        if (local != integer) {
            typed::fail(info.token, 0, 5, "reflection: expected Int32 local after substitution");
        }
    }
    if (!info.type_arguments.empty()) {
        // A single instantiation per plan. Use the typed builder's identity
        // convention even though no operation can observe a static slot.
        fn.owner_instance = 1;
        auto& closed = plan.closed_owners[fn.owner_instance];
        closed.identity.push_back(info.declaring_type);
        closed.identity.insert(closed.identity.end(), info.type_arguments.size(),
                               static_cast<uint64_t>(integer.kind) << 32);
    }
    typed::decode(module, fn);
    for (const auto& instruction : fn.code) {
        if (!scalar_opcode(instruction.op)) {
            typed::fail(info.token, instruction.il, 5, "reflection: unsupported scalar body");
        }
    }
    fn.frame_map = typed::verify_frame(module, plan, fn);
    if (fn.frame_map->storage_bytes() > typed::frame_map_limit) {
        typed::fail(info.token, 0, 7, "typed frame map limit");
    }
    return plan;
}

}  // namespace

struct GenericCall::Body {
    MethodInfo info;
    typed::Plan plan;
};

GenericCall Catalog::prepare_generic_i32(uint32_t token, const std::vector<TypeNode>& types,
                                         const std::vector<TypeNode>& methods) const {
    auto body = std::make_shared<GenericCall::Body>();
    body->info = (token >> 24) == 43 ? resolve_method_spec(token, types, methods)
                                     : make_method(token, types, methods);
    try {
        body->plan = prepare(image_, body->info);
    } catch (const std::out_of_range&) {
        typed::fail(body->info.token, 0, 3, "reflection: invalid method metadata index");
    }
    return GenericCall(body);
}

const MethodInfo& GenericCall::method() const {
    if (!body_) {
        typed::fail(0, 0, 2, "reflection: empty call");
    }
    return body_->info;
}

int32_t GenericCall::invoke(const std::vector<int32_t>& values, uint64_t budget) const {
    const auto& target = method();
    if (values.size() != target.parameters.size()) {
        typed::fail(target.token, 0, 2, "reflection: wrong argument count");
    }
    return typed::execute(body_->plan, values.data(), static_cast<uint32_t>(values.size()), budget, 1);
}

}  // namespace novaclr::vm::reflection

#include "vm/typed/linked_ctor_invoke.inc"
