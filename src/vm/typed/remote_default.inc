// Foreign default frames retain the caller's closed value slots while
// the declaration, IL and every forwarding operand use their own image.
namespace {

#include "vm/typed/remote_hierarchy.inc"

Type imported_slot_type(const metadata::TypeNode& node, const RemoteDefault& slot, bool result = false) {
    using Element = metadata::ElementType;
    if (node.children.empty()) {
        if (node.kind == Element::Var && node.variable < slot.arguments.size()) {
            // Retain signedness in the closure, normalize only the stack.
            const auto type = slot.arguments[node.variable];
            return type.kind == Kind::I32 || type.kind == Kind::I64 ? Type{type.kind} : type;
        }
        if (node.kind == Element::I4 || node.kind == Element::U4) return {Kind::I32};
        if (node.kind == Element::I8 || node.kind == Element::U8) return {Kind::I64};
        if (node.kind == Element::R4) return {Kind::F32};
        if (node.kind == Element::R8) return {Kind::F64};
        if (result && node.kind == Element::Void) return {};
    }
    throw metadata::ParseError{5, node.file_offset, "dispatch: unsupported imported default signature"};
}

bool remote_plain_opcode(uint32_t op) {
    // Only token-free value, local, arithmetic, conversion and branch
    // instructions. The ordinary typed verifier still checks stack flow.
    return op <= 0x23 || op == 0x25 || op == 0x26 || (op >= 0x2a && op <= 0x45) ||
           (op >= 0x58 && op <= 0x6e) || op == 0x76 || (op >= 0x82 && op <= 0x8b) ||
           (op >= 0xb3 && op <= 0xba) || (op >= 0xd1 && op <= 0xdb) || op == 0xe0 ||
           (op >= 0xfe01 && op <= 0xfe05) || (op >= 0xfe09 && op <= 0xfe0e);
}

Signature remote_signature(const RemoteDefault& slot) {
    const auto& source = *slot.source;
    metadata::MethodSignatureReader reader(source.pe, source.tables);
    const auto signature = reader.read(slot.method->token);
    const auto& slots = signature.signature.children;
    Signature result;
    result.result = imported_slot_type(slots.at(0), slot, true);
    for (size_t i = 1; i < slots.size(); ++i) result.parameters.push_back(imported_slot_type(slots[i], slot));
    return result;
}

Function remote_function(const RemoteDefault& slot, const ImportedHierarchy& hierarchy) {
    const auto& source = *slot.source;
    const auto& method = *slot.method;
    const auto& owner = source.classes.at(source.owners.at(method.token));
    hierarchy.check_body(slot);
    if (method.calling_convention || (method.flags & abstract_method) || owner.initializer ||
        owner.enclosing || method.has_sections)
        throw metadata::ParseError{5, method.signature_offset, "dispatch: unsupported imported default"};
    if (uint64_t{method.max_stack} + method.local_count + method.parameter_count + 1 > 65536)
        throw metadata::ParseError{7, method.signature_offset, "dispatch: imported frame limit"};
    Function frame;
    frame.origin = &source.image;
    frame.owner = slot.owner;
    frame.method = &method;
    frame.declaring_arguments = slot.arguments;
    frame.signature = remote_signature(slot);
    if (method.local_signature) {
        const auto& tables = source.tables;
        const auto blob = tables.blob(tables.get(17, method.local_signature & rid_mask, 0));
        const metadata::SignatureContext context{tables.count(2), tables.count(1),
                                                  static_cast<uint32_t>(slot.arguments.size()), 0};
        const auto locals = metadata::decode_local_signature_tree(source.image.bytes.data() + blob.offset,
                                                                   blob.size, blob.offset, context);
        for (const auto& node : locals) frame.locals.push_back(imported_slot_type(node, slot));
    }
    try {
        decode(source, frame);
    } catch (ir::Error& error) {
        // An equal MethodDef RID in the caller can name a different method.
        if (!error.image) error.image = &source.image;
        throw;
    }
    if (!frame.handlers.empty() || frame.locals.size() != method.local_count)
        throw metadata::ParseError{5, method.il_offset, "dispatch: unsupported imported default frame"};
    for (const auto& ins : frame.code) {
        if (ins.tail || ins.is_volatile || ins.alignment || ins.read_only ||
            (ins.constraint ? ins.op != 0x28 : !remote_plain_opcode(ins.op)))
            throw metadata::ParseError{5, method.il_offset + ins.il, "dispatch: unsupported imported default IL"};
    }
    return frame;
}

// Check the constraint in the executing image and the target declaration
// in its own defining image. The receiver's MethodImpl uses a third scope.
uint32_t remote_forward(const Module& module, const RemoteDefault& slot, const Instruction& ins,
                        const ImportedHierarchy& hierarchy, RemoteDefault& next) {
    const auto& source = *slot.source;
    const auto at = slot.method->il_offset + ins.il;
    if (ins.constraint >> 24 != 27 || ins.operand >> 24 != 10)
        throw metadata::ParseError{5, at, "dispatch: unsupported imported forwarding operand"};
    const auto& tables = source.tables;
    const metadata::GenericScope scope{static_cast<uint32_t>(slot.arguments.size()), 0};
    const auto self = metadata::read_type_spec(source.pe, tables, ins.constraint, scope).type;
    const auto parent = tables.get(10, ins.operand & rid_mask, 0);
    if (self.kind != metadata::ElementType::Var || self.variable || (parent & 7u) != 4)
        throw metadata::ParseError{3, at, "dispatch: imported forwarding constraint mismatch"};
    const auto& face = hierarchy.forward(slot, parent, at);
    const auto& target = *face.source;
    const auto binding = metadata::resolve_method_identity(source.pe, tables, ins.operand, target.pe, target.tables,
                                                           &target == &source ? nullptr : face.catalog, scope);
    if (binding.declaring_type != face.owner || binding.referenced_type != face.owner)
        throw metadata::ParseError{3, at, "dispatch: imported forwarding slot mismatch"};
    const auto& declaration = definition(target, binding.method_token);
    static_slot_flags(target, declaration, true);
    if (declaration.calling_convention || (face.reference != slot.owner &&
        (declaration.flags & access_mask) != public_access))
        throw metadata::ParseError{5, at, "dispatch: unsupported imported forwarding slot"};
    const auto receiver = static_owner(module, slot.receiver());
    if (const auto method = remote_body(module, receiver, face.parent, target, declaration, face.catalog))
        return method;
    next = ImportedHierarchy::close(module, face, declaration, slot.receiver(), at);
    return 0;
}

bool matches_default(const Function& frame, const RemoteDefault& slot) {
    return frame.method == slot.method && frame.origin == &slot.source->image && frame.owner == slot.owner &&
           frame.declaring_arguments == slot.arguments &&
           !frame.owner_instance && frame.method_arguments.empty() && frame.storage.empty();
}

void check_remote_selection(const Module& module, const Plan& plan, const ImportedHierarchy& hierarchy,
                            const Instruction& ins, const Call& target, RemoteDefault slot) {
    const auto selected = hierarchy.select(module, slot);
    if (target.builtin != Builtin::None || target.specialization || target.id ||
        target.owner != Type{Kind::Object, slot.owner})
        throw metadata::ParseError{3, ins.il, "dispatch: imported default binding mismatch"};
    if (dispatch_fault(selected)) {
        if (ins.implementation != selected || target.method ||
            !indirect::equal(remote_signature(slot), target.signature))
            throw metadata::ParseError{3, ins.il, "dispatch: imported default fault mismatch"};
        return;
    }
    if (!remote_default_key(target.method) || target.method != ins.implementation ||
        !matches_default(plan.methods.at(target.method), slot) ||
        !indirect::equal(plan.methods.at(target.method).signature, target.signature))
        throw metadata::ParseError{3, ins.il, "dispatch: imported default binding mismatch"};
}

}  // namespace

void check_static_body(const Module& module, const Plan& plan, const Instruction& ins,
                       const Call& target, Type receiver, uint32_t method) {
    const auto invalid = [&] { throw metadata::ParseError{3, ins.il, "dispatch: closed static body mismatch"}; };
    if (!closed_static_receiver(receiver) || target.method != method || ins.implementation != method ||
        !target.specialization || target.builtin != Builtin::None || target.id ||
        !plan.methods.count(target.specialization)) invalid();
    const auto expected = close_static_body(module, receiver, method);
    const auto owner = module.owners.at(method);
    const auto& body = plan.methods.at(target.specialization);
    if (target.owner != Type{Kind::Object, owner} || body.method != &definition(module, method) ||
        body.origin || body.owner != owner || !body.owner_instance || !plan.closed_owners.count(body.owner_instance) ||
        body.declaring_arguments != expected.declaring_arguments || !body.method_arguments.empty() ||
        body.storage != expected.storage || body.locals != expected.locals ||
        !indirect::equal(target.signature, expected.signature) || !indirect::equal(body.signature, expected.signature))
        invalid();
    const auto& closed = plan.closed_owners.at(body.owner_instance);
    const auto argument = expected.declaring_arguments.at(0);
    const auto& type = module.classes.at(owner);
    if (closed.identity.size() != 2 || closed.identity.front() != owner ||
        closed.identity.back() != ((static_cast<uint64_t>(argument.kind) << 32) | argument.token) ||
        closed.before_field_init != bool(type.attributes & 0x100000u) ||
        bool(closed.initializer) != bool(type.initializer))
        invalid();
    if (closed.initializer) {
        const auto init = plan.methods.find(closed.initializer);
        if (init == plan.methods.end() || init->second.owner_instance != body.owner_instance ||
            init->second.method != &definition(module, type.initializer) ||
            init->second.declaring_arguments != expected.declaring_arguments) invalid();
    }
}

std::vector<StaticCallback> prepare_remote_default(const Module& module, Plan& plan, Instruction& ins,
                                                   const RemoteDefault& fallback, size_t& remaining_il) {
    const ImportedHierarchy hierarchy(module, plan, fallback);
    std::vector<std::pair<uint32_t, RemoteDefault>> pending;
    std::vector<StaticCallback> local;
    const auto bind = [&](Instruction& call, RemoteDefault slot) {
        const auto selected = hierarchy.select(module, slot);
        call.operand = 0xfd000000u + static_cast<uint32_t>(plan.calls.size());
        if (dispatch_fault(selected)) {
            // Retain the declaration's closed stack shape. A failed dispatch
            // has neither a runnable MethodDef nor an initialization target.
            call.implementation = selected;
            plan.calls.emplace(call.operand, Call{remote_signature(slot), {Kind::Object, slot.owner}, 0});
            return;
        }
        uint32_t key = 0xe6000000u;
        while (plan.methods.count(key) && !matches_default(plan.methods.at(key), slot)) ++key;
        if (!plan.methods.count(key)) {
            if (key >= 0xe6000080u || plan.methods.size() >= 4096 || slot.method->il_size > remaining_il)
                throw metadata::ParseError{7, slot.method->il_offset, "dispatch: imported default budget"};
            remaining_il -= slot.method->il_size;
            plan.methods.emplace(key, remote_function(slot, hierarchy));
            pending.emplace_back(key, slot);
        }
        call.implementation = key;
        plan.calls.emplace(call.operand, Call{plan.methods.at(key).signature, {Kind::Object, slot.owner}, key});
    };
    bind(ins, fallback);
    for (size_t index = 0; index < pending.size(); ++index) {
        const auto [key, slot] = pending[index];
        for (auto& call : plan.methods.at(key).code) {
            if (!call.constraint) continue;
            RemoteDefault next;
            const auto method = remote_forward(module, slot, call, hierarchy, next);
            if (method) {
                // Schedule a callback in the receiver's own declaring scope.
                local.push_back({&call, slot.receiver(), method});
            } else {
                bind(call, next);
            }
        }
    }
    return local;
}

void check_remote_default(const Module& module, const Plan& plan, const Instruction& ins,
                          const Call& target, const RemoteDefault& fallback) {
    const ImportedHierarchy hierarchy(module, plan, fallback);
    check_remote_selection(module, plan, hierarchy, ins, target, fallback);
}

const Module& remote_default_source(const Module& module, const Plan& plan, const Function& frame) {
    const auto invalid = [] { throw metadata::ParseError{3, 0, "dispatch: invalid imported default frame"}; };
    if (!plan.dependencies || !remote_default_frame(frame) ||
        !frame.handlers.empty() || !frame.method) invalid();
    uint32_t owner = 0;
    const metadata::AssemblyCatalog* catalog = nullptr;
    const auto* source = plan.dependencies->static_interface(module, frame.owner, owner, catalog);
    if (!source || frame.origin != &source->image || frame.method != &definition(*source, frame.method->token) ||
        source->owners.at(frame.method->token) != owner || frame.declaring_arguments.size() > 64) invalid();
    return *source;
}

const Class& check_remote_frame(const Module& module, const Plan& plan, const Function& frame) {
    const auto invalid = [] { throw metadata::ParseError{3, 0, "dispatch: invalid imported default frame"}; };
    const auto* source = &remote_default_source(module, plan, frame);
    const auto owner = source->owners.at(frame.method->token);
    const auto type = frame.declaring_arguments.front();
    metadata::ClosedMethodSpec instance{};
    for (const auto argument : frame.declaring_arguments) {
        if (!remote_value(module, argument)) invalid();
        instance.declaring_arguments.push_back(generic_argument_node(module, argument));
    }
    const auto parent = remote_contract(module, static_owner(module, type), frame.owner, instance, 0);
    const RemoteDefault slot{source, frame.method, frame.owner, parent, frame.declaring_arguments};
    const ImportedHierarchy hierarchy(module, plan, slot);
    const auto expected = remote_function(slot, hierarchy);
    if (!matches_default(frame, slot) || !indirect::equal(frame.signature, expected.signature) ||
        frame.locals != expected.locals || frame.code.size() != expected.code.size()) invalid();
    for (size_t i = 0; i < frame.code.size(); ++i) {
        const auto& ins = frame.code[i];
        const auto& original = expected.code[i];
        if (ins.il != original.il || ins.op != original.op || ins.constraint != original.constraint ||
            ins.target != original.target || ins.targets != original.targets || ins.wide != original.wide ||
            ins.alignment || ins.tail || ins.is_volatile || ins.read_only) invalid();
        if (!original.constraint) {
            if (ins.operand != original.operand || ins.implementation) invalid();
            continue;
        }
        const auto& target = plan.calls.at(ins.operand);
        RemoteDefault next;
        const auto method = remote_forward(module, slot, original, hierarchy, next);
        if (method && closed_static_receiver(type)) {
            check_static_body(module, plan, ins, target, type, method);
        } else if (method) {
            if (ins.implementation != method || target.method != method || target.owner != type ||
                target.builtin != Builtin::None || target.id || target.specialization ||
                !indirect::equal(target.signature, module.signature(method)) ||
                plan.methods.at(method).method != &definition(module, method)) invalid();
        } else {
            check_remote_selection(module, plan, hierarchy, ins, target, next);
        }
    }
    return source->classes.at(owner);
}
