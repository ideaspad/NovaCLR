// Keep method (!!0) and nested class (!0) arguments distinct. The only
// supported method argument here is Int32. Every signature is resolved
// in its own image before projecting the inaccessible nested class.
namespace {

// The first two bytes identify the parameter count and the result interface.
// Preserve each parameter's original tag so Int32 and a variable closed to
// Int32 cannot select each other's overload.
std::vector<uint8_t> cursor_factory(const Module& source, uint32_t token, bool enclosing) {
    const auto table = token >> 24;
    const auto blob = source.tables.blob(source.tables.get(table, token & rid_mask, table == 10 ? 2 : 4));
    if (blob.size < (enclosing ? 8u : 9u)) return {};
    const auto count = source.image.bytes[blob.offset + (enclosing ? 1 : 2)];
    const uint8_t variable = enclosing ? 0x13 : 0x1e;
    Shape shape(source, blob);
    if (count > 32 || !(enclosing ? shape.take({0x20}) : shape.take({0x30, 1})) ||
        !shape.take({count, 0x15, 0x12})) return {};
    const bool sequence = shape.runtime("IEnumerable`1", "System.Collections.Generic");
    if ((!sequence && (enclosing || !shape.runtime("IEnumerator`1", "System.Collections.Generic"))) ||
        !shape.take({1, variable, 0})) return {};
    std::vector<uint8_t> signature{count, static_cast<uint8_t>(sequence)};
    for (unsigned i = 0; i < count; ++i) {
        if (shape.take({8})) signature.push_back(8);
        else if (shape.take({variable, 0})) signature.push_back(variable);
        else return {};
    }
    return shape.end() ? signature : std::vector<uint8_t>{};
}

bool iterator_contract(Shape shape, std::string_view name) {
    return shape.take({0x15, 0x12}) && shape.runtime(name, "System.Collections.Generic") &&
        shape.end({1, 0x13, 0});
}

bool iterator_face(const Module& source, uint32_t row, std::string_view name = "IEnumerator`1") {
    return iterator_contract(Shape(source, source.tables.blob(source.tables.get(27, row, 0))), name);
}

bool open_signature(Shape shape, bool generic) {
    if (!shape.take({0x20, 0})) return false;
    return generic ? iterator_contract(shape, "IEnumerator`1") :
        shape.take({0x12}) && shape.runtime("IEnumerator", "System.Collections") && shape.end();
}

// C# emits MethodImpl rows for the three dispatches. In particular, a
// method merely named MoveNext or get_Current is not a slot declaration.
local_cursor::Targets generic_cursor_slots(const Module& source, uint32_t owner) {
    using namespace local_cursor;
    const auto& t = source.tables;
    const auto rid = owner & rid_mask;
    bool current = false, move = false, dispose = false, sequence = false, plain = false;
    for (uint32_t i = 1; i <= t.count(9); ++i) {
        if (t.get(9, i, 0) != rid) continue;
        const auto face = t.get(9, i, 1);
        if ((face & 3) == 2 && iterator_face(source, face >> 2) && !current) current = true;
        else if ((face & 3) == 2 && !sequence && iterator_face(source, face >> 2, "IEnumerable`1"))
            sequence = true;
        else if ((face & 3) == 1 && !plain && runtime_type(source, face >> 2, "IEnumerable", "System.Collections"))
            plain = true;
        else if ((face & 3) == 1 && runtime_type(source, face >> 2, "IEnumerator", "System.Collections") &&
                 !move) move = true;
        else if ((face & 3) == 1 && runtime_type(source, face >> 2, "IDisposable") && !dispose) dispose = true;
        else return {};
    }
    if (!current || !move || !dispose || plain != sequence) return {};
    Targets slots;
    for (uint32_t i = 1; i <= t.count(25); ++i) {
        if (t.get(25, i, 0) != rid) continue;
        const auto declaration = t.get(25, i, 2);
        const auto body = t.get(25, i, 1);
        const auto row = body >> 1;
        if (!(declaration & 1) || (body & 1) || !row || row > t.count(6)) return {};
        const auto& method = source.image.methods.at(row - 1);
        if (method.token != (0x06000000u | row) || source.owners.at(method.token) != owner ||
            method.impl_flags || !method.il_size || method.parameter_count || method.calling_convention != 0x20)
            return {};
        const auto parent = t.get(10, declaration >> 1, 0);
        const auto name = t.string(t.get(10, declaration >> 1, 1));
        Shape declared(source, t.blob(t.get(10, declaration >> 1, 2)));
        Shape actual(source, t.blob(t.get(6, row, 4)));
        Slot slot;
        if (sequence && name == "GetEnumerator") {
            const bool generic = (parent & 7) == 4;
            if (method.flags != 0x1e1 || method.has_sections ||
                !(generic ? iterator_face(source, parent >> 3, "IEnumerable`1") :
                  ((parent & 7) == 1 && runtime_type(source, parent >> 3, "IEnumerable", "System.Collections"))) ||
                !open_signature(declared, generic) || !open_signature(actual, generic)) return {};
            if (!generic) continue;
            slot = Open;
        } else if ((parent & 7) == 4 && iterator_face(source, parent >> 3) && name == "get_Current") {
            if (method.flags != 0x9e1 || method.has_sections ||
                !declared.end({0x20, 0, 0x13, 0}) || !actual.end({0x20, 0, 0x13, 0})) return {};
            slot = Current;
        } else if ((parent & 7) == 1 && runtime_type(source, parent >> 3, "IDisposable") && name == "Dispose") {
            if (method.flags != 0x1e1 || !declared.end({0x20, 0, 1}) || !actual.end({0x20, 0, 1})) return {};
            slot = Dispose;
        } else if ((parent & 7) == 1 && runtime_type(source, parent >> 3, "IEnumerator", "System.Collections")) {
            if (name == "Reset" && method.flags == 0x1e1 &&
                declared.end({0x20, 0, 1}) && actual.end({0x20, 0, 1})) continue;
            if (name == "get_Current" && method.flags == 0x9e1 &&
                declared.end({0x20, 0, 28}) && actual.end({0x20, 0, 28})) continue;
            if (name != "MoveNext" || method.flags != 0x1e1 ||
                !declared.end({0x20, 0, 2}) || !actual.end({0x20, 0, 2})) return {};
            slot = Move;
        } else return {};
        if (!slots.emplace(slot, method.token).second) return {};
    }
    return slots.size() == (sequence ? 4u : 3u) ? slots : Targets{};
}

ClosedMethod nested_cursor_ctor(const Module& source, uint32_t member, uint32_t caller) {
    const auto& t = source.tables;
    if ((member >> 24) != 10) invalid("expected a cursor constructor MemberRef", 3);
    const auto parent = t.get(10, member & rid_mask, 0);
    if ((parent & 7u) != 4) invalid("expected a closed cursor type", 3);
    Shape shape(source, t.blob(t.get(27, parent >> 3, 0)));
    uint32_t owner = 0;
    const bool type_argument = source.classes.at(caller).generic;
    if (!shape.take({0x15, 0x12}) || !shape.type_def(owner) ||
        !(type_argument ? shape.end({1, 0x13, 0}) : shape.end({1, 0x1e, 0})))
        invalid("expected the iterator method argument", 3);
    const auto& type = source.classes.at(owner);
    if ((type.enclosing != caller && owner != caller) || !type.generic || !type.sealed ||
        !type.extends_object || type.abstract ||
        type.is_interface || type.initializer || type.value_type || type.delegate || (type.attributes & 0x103fu) != 3)
        invalid("invalid private nested iterator");
    const Type argument{Kind::I32};
    const auto node = generic_argument_node(source, argument);
    const auto binding = type_argument ? metadata::close_method_spec(source.pe, t, member, {node}, {}) :
        metadata::close_method_spec(source.pe, t, member, {}, {node});
    if (binding.declaring_type != owner || !binding.arguments.empty() || binding.declaring_arguments.size() != 1 ||
        generic_argument_type(source, binding.declaring_arguments.front()) != argument ||
        (binding.method_token >> 24) != 6 || source.owners.at(binding.method_token) != owner)
        invalid("invalid closed cursor constructor identity", 3);
    const auto& method = source.image.methods.at((binding.method_token & rid_mask) - 1);
    if (method.name != ".ctor" || (method.flags & ~0x80u) != 0x1806u ||
        !method.il_size || method.has_sections || method.impl_flags || method.local_count ||
        !Shape(source, {method.signature_offset, method.signature_size}).end({0x20, 1, 1, 8}))
        invalid("unsupported closed cursor constructor");
    ClosedMethod result{};
    result.method = method.token;
    result.declaring_arguments.push_back(argument);
    result.signature = source.signature(method.token);
    return result;
}

Signature iterator_signature(const Module& source, const Method& method, Type receiver) {
    if (method.flags == 0x1e1 && open_signature(Shape(source, {method.signature_offset, method.signature_size}), true))
        return {receiver, {}, true};
    if (method.flags == 0x9e1 && Shape(source, {method.signature_offset, method.signature_size}).end(
            {0x20, 0, 0x13, 0}))
        return {{Kind::I32}, {}, true};
    return source.signature(method.token);
}

}  // namespace

// A direct instance forwarder can name its target through a MethodSpec
// in this image. Require the same method-variable scope before substituting
// Int32. Neither the argument nor the method token can come from the caller PE.
namespace {

uint32_t forwarded_sequence(const Module& source, const Method& caller, uint32_t operand) {
    const auto& t = source.tables;
    const auto row = operand & rid_mask;
    if ((operand >> 24) != 43 || !row || row > t.count(43) ||
        !Shape(source, t.blob(t.get(43, row, 1))).end({0x0a, 1, 0x1e, 0})) return 0;
    const auto coded = t.get(43, row, 0);
    if ((coded & 1) || !(coded >> 1) || (coded >> 1) > t.count(6)) return 0;
    const auto target = 0x06000000u | (coded >> 1);
    if (target == caller.token || source.owners.at(caller.token) != source.owners.at(target)) return 0;
    auto signature = cursor_factory(source, caller.token, false);
    if (signature.empty()) return 0;
    // An IEnumerator<T> wrapper may open the returned IEnumerable<T>
    // immediately. Its two calls are still separate managed instructions.
    signature[1] = 1;
    return signature == cursor_factory(source, target, false) ? target : 0;
}

bool forwarded_open(const Module& source, uint32_t operand) {
    const auto& t = source.tables;
    const auto row = operand & rid_mask;
    if ((operand >> 24) != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 4 || t.string(t.get(10, row, 1)) != "GetEnumerator" ||
        !open_signature(Shape(source, t.blob(t.get(10, row, 2))), true)) return false;
    // The TypeSpec is in the forwarding method (!!0), while the
    // MemberRef result is relative to the interface declaration (!0).
    Shape face(source, t.blob(t.get(27, parent >> 3, 0)));
    return face.take({0x15, 0x12}) && face.runtime("IEnumerable`1", "System.Collections.Generic") &&
        face.end({1, 0x1e, 0});
}

}  // namespace

uint32_t InstanceImports::bind_iterator(Plan& plan, const Owner& type, uint32_t token, bool allow_forward) {
    auto& foreign = *type.foreign;
    const auto& source = *foreign.module;
    const auto& t = source.tables;
    const bool enclosed = foreign.closed_owner != 0;
    const auto signature = cursor_factory(source, token, enclosed);
    if (signature.empty()) invalid("invalid iterator signature", 3);
    const auto& method = source.image.methods.at((token & rid_mask) - 1);
    if (!source.classes.at(type.definition).sealed || source.owners.at(token) != type.definition ||
        (method.flags & ~0x80u) != 6 || method.impl_flags || !method.il_size || method.has_sections ||
        method.calling_convention != (enclosed ? 0x20 : 0x30) || method.parameter_count != signature[0] ||
        method.name == ".ctor" || method.name == ".cctor" || (!enclosed && profile(source, token)))
        invalid("unsupported imported iterator factory");
    const Type argument{Kind::I32};
    const auto key = enclosed ? imported_member_id(0xe7000000u, foreign.scope_id, token) :
        imported_i4_method | (foreign.scope_id << 16) | (token & rid_mask);
    const auto index = enclosed ? token : key;
    const auto declaring = foreign.types.at(type.definition);
    if (!foreign.methods.count(index)) {
        if ((token & rid_mask) > 65535 || bindings_.methods_.size() >= 1024 ||
            method.il_size > discovery_budget_) invalid("imported iterator limit", 7);
        discovery_budget_ -= method.il_size;
        auto& factory = foreign.scope.methods[index];
        factory.method = &method;
        factory.owner = type.definition;
        if (enclosed) {
            if (foreign.single_argument() != argument || foreign.closed_owner != factory.owner)
                invalid("invalid iterator declaring type", 3);
            factory.declaring_arguments.push_back(argument);
            factory.owner_instance = 1;
        } else {
            metadata::validate_generic_constraints(source.pe, t, token, {generic_argument_node(source, argument)});
            factory.method_arguments.push_back(argument);
        }
        Function discovery;
        discovery.method = &method;
        discovery.owner = factory.owner;
        decode(source, discovery);
        uint32_t member_ctor = 0;
        for (const auto& op : discovery.code) {
            if (op.op != 0x73) continue;
            if (member_ctor && member_ctor != op.operand) invalid("ambiguous iterator allocation", 3);
            member_ctor = op.operand;
        }
        if (!member_ctor) {
            uint32_t target = 0;
            if (!enclosed && allow_forward) {
                // Project the concrete return type only for direct forwarding
                // with no alternative route around the interface call.
                bool opened = false;
                for (const auto& op : discovery.code) {
                    if (op.op == 0x00) continue;
                    if (!target && (op.op <= 0x23 || op.op == 0xfe09 || (op.op >= 0x58 && op.op <= 0x6e)))
                        continue;
                    if (!target && op.op == 0x28) {
                        target = forwarded_sequence(source, method, op.operand);
                        if (target) continue;
                    }
                    if (target && !signature[1] && !opened && op.op == 0x6f && forwarded_open(source, op.operand)) {
                        opened = true;
                        continue;
                    }
                    if (target && (signature[1] || opened) && op.op == 0x2a && &op == &discovery.code.back())
                        continue;
                    invalid("invalid iterator forwarder", 3);
                }
                if (!signature[1] && !opened) invalid("missing iterator opening call", 3);
            }
            if (!target) invalid("missing iterator allocation", 3);
            const auto callee = bind_iterator(plan, type, target, false);
            if (!foreign.iterator_factories.count(target) || bindings_.methods_.size() >= 1024)
                invalid("unsupported iterator forwarding chain");
            factory.signature = foreign.scope.methods.at(callee).signature;
            foreign.iterator_forwards.emplace(token, callee);
            foreign.methods.emplace(index, key);
            if (!bindings_.methods_.emplace(key, InstanceBindings::Definition{&method, &source.image}).second)
                invalid("conflicting iterator forwarder", 3);
            queue_.emplace_back(&foreign, index);
            return index;
        }
        for (const auto table : {9u, 15u, 16u, 25u, 42u, 44u}) charge_members(member_budget_, 0, t.count(table));
        const auto ctor = nested_cursor_ctor(source, member_ctor, type.definition);
        const auto iterator = source.owners.at(ctor.method);
        const auto receiver = closed_instance_type(source, iterator, argument);
        if (receiver == Type{} || foreign.types.count(iterator)) invalid("conflicting iterator identity", 3);
        for (uint32_t i = 1; i <= t.count(15); ++i)
            if (t.get(15, i, 2) == (iterator & rid_mask)) invalid("unsupported iterator class layout");
        for (uint32_t i = 1; i <= t.count(16); ++i)
            if (source.owners.at(0x04000000u | t.get(16, i, 1)) == iterator)
                invalid("unsupported iterator field layout");
        const auto limit = end_row(source, iterator, 6);
        if (limit > 65536) invalid("unsupported iterator metadata width", 7);
        const auto start = t.get(2, iterator & rid_mask, 5);
        charge_members(member_budget_, start, limit);
        for (auto row = start; row < limit; ++row) {
            const auto& body = source.image.methods.at(row - 1);
            if (body.name == "Finalize" && (body.flags & 0x40u)) invalid("unsupported iterator finalizer");
        }
        auto slots = generic_cursor_slots(source, iterator);
        if (slots.empty() || slots.count(local_cursor::Open) != signature[1])
            invalid("incomplete generic cursor contract", 3);
        if (enclosed) {
            // An imported closed class normally uses a caller TypeSpec as its
            // scope. A private nested class has no such token in the caller.
            // The originating AssemblyRef and nested TypeDef identify this
            // Int32-only projection across distinct factory entry points.
            const auto scope = images_.at(&source).scope_id;
            foreign.types.emplace(iterator, 0xe1000000u | (scope << 16) | (iterator & rid_mask));
            foreign.types.emplace(foreign.closed_type, declaring);
            bindings_.projections_[&source.image].emplace(foreign.closed_type, declaring);
        }
        project_class(foreign, iterator);
        const auto projection = foreign.types.at(iterator);
        auto& projected = module_.classes.at(projection);
        projected.generic = false;
        projected.base = 0;
        projected.enclosing = declaring;
        projected.instance_supported = true;
        plan.classes.emplace(projection, projected);
        foreign.types.emplace(receiver.token, projection);
        bindings_.projections_[&source.image].emplace(receiver.token, projection);
        foreign.scope.closed_owners[iterator].identity = {iterator, static_cast<uint64_t>(argument.kind) << 32};
        foreign.iterator_types.emplace(iterator, receiver.token);
        foreign.iterator_factories.emplace(token, ctor.method);
        foreign.scope.overrides.emplace(iterator, slots);
        bindings_.cursors_.emplace(projection, InstanceBindings::Cursor{
            &source, type.definition, iterator, projection, token,
            signature[1] ? slots.at(local_cursor::Open) : 0u});
        factory.signature = {receiver, std::vector<Type>(signature[0], argument), true};
        foreign.methods.emplace(index, key);
        if (!bindings_.methods_.emplace(key, InstanceBindings::Definition{&method, &source.image}).second)
            invalid("conflicting imported iterator method", 3);
        queue_.emplace_back(&foreign, index);
        for (auto& slot : slots) {
            const auto& target = source.image.methods.at((slot.second & rid_mask) - 1);
            slot.second = register_method(foreign, slot.second, iterator_signature(source, target, receiver));
        }
        if (!plan.overrides.emplace(projection, std::move(slots)).second)
            invalid("conflicting iterator slots", 3);
        const auto begin = t.get(2, iterator & rid_mask, 4);
        const auto last = end_row(source, iterator, 4);
        charge_members(member_budget_, begin, last);
        for (auto row = begin; row < last; ++row)
            bind_iterator_field(foreign, 0x04000000u | row, ctor.method, plan);
    }
    const auto& body = foreign.scope.methods.at(index);
    const auto& arguments = enclosed ? body.declaring_arguments : body.method_arguments;
    if (body.method != &method || arguments.size() != 1 || arguments[0] != argument ||
        (!foreign.iterator_factories.count(token) && !(allow_forward && foreign.iterator_forwards.count(token))))
        invalid("wrong imported iterator closure", 3);
    return index;
}

bool InstanceImports::iterator_call(Plan& plan, const Instruction& ins, uint32_t member, const Owner& type) {
    const bool enclosed = type.foreign->closed_owner != 0;
    const auto signature = cursor_factory(module_, member, enclosed);
    if (signature.empty()) return false;
    if (ins.op != 0x28 && ins.op != 0x6f) invalid("unsupported iterator method address");
    auto& foreign = *type.foreign;
    const auto& source = *foreign.module;
    const auto& t = source.tables;
    const auto name = module_.tables.string(module_.tables.get(10, member & rid_mask, 1));
    const auto first = t.get(2, type.definition & rid_mask, 5);
    const auto end = end_row(source, type.definition, 6);
    charge_members(member_budget_, first, end);
    uint32_t token = 0;
    for (auto row = first; row < end; ++row) {
        const auto& method = source.image.methods.at(row - 1);
        if (method.name != name || cursor_factory(source, method.token, enclosed) != signature) continue;
        if (token) invalid("ambiguous imported iterator method", 4);
        token = method.token;
    }
    if (!token) invalid("missing imported iterator method", 4);
    const auto index = bind_iterator(plan, type, token, true);
    const auto& body = foreign.scope.methods.at(index);
    const auto declaring = foreign.types.at(type.definition);
    const auto key = foreign.methods.at(index);
    Call site{body.signature, {Kind::Object, declaring}, key};
    site.signature.result.token = foreign.types.at(body.signature.result.token);
    if (!enclosed) {
        site.id = ins.operand;
        bindings_.specifications_.emplace(ins.operand, site);
    }
    plan.calls.emplace(ins.operand, std::move(site));
    if (ins.op == 0x6f) plan.overrides.try_emplace(ins.operand);
    return true;
}

void InstanceImports::bind_iterator_field(Foreign& foreign, uint32_t token, uint32_t ctor, Plan& plan) {
    const auto& source = *foreign.module;
    const auto owner = source.owners.at(token);
    const auto receiver = foreign.iterator_types.at(owner);
    const auto slot = closed_instance_field(receiver, token);
    if (foreign.fields.count(slot)) return;
    if (bindings_.fields_.size() >= 65536) invalid("imported field limit", 7);
    const auto& t = source.tables;
    Shape field_type(source, t.blob(t.get(4, token & rid_mask, 2)));
    const auto outer = source.classes.at(owner).enclosing;
    uint32_t captured = 0;
    const bool closed_capture = foreign.closed_owner && outer == foreign.closed_owner &&
        field_type.take({6, 0x15, 0x12}) && field_type.type_def(captured) && captured == outer &&
        field_type.end({1, 0x13, 0});
    if (!closed_capture && !field_type.end({6, 8}) && !field_type.end({6, 0x13, 0}) &&
        (!outer || foreign.closed_owner || reference_field(source, token, foreign.types) != foreign.types.at(outer)))
        invalid("unsupported iterator field type");
    auto field = close_instance_field(source, token, {}, {{Kind::I32}}, ctor).field;
    if (field.is_static || field.owner != owner ||
        (field.type != Type{Kind::I32} && field.type != Type{Kind::Object, closed_capture ? foreign.closed_type : outer}))
        invalid("invalid closed iterator field", 3);
    field.owner_instance = owner;
    field.definition = token;
    foreign.scope.fields.emplace(slot, field);
    field.owner_instance = 0;
    field.owner = foreign.types.at(owner);
    if (field.type.kind == Kind::Object) field.type.token = foreign.types.at(outer);
    const auto key = foreign.closed_owner ? imported_member_id(constructed_field_tag, foreign.scope_id, token) :
        0xe3000000u | (foreign.scope_id << 16) | (token & rid_mask);
    if (!bindings_.fields_.emplace(key, field).second || !plan.fields.emplace(key, field).second)
        invalid("ambiguous iterator field projection", 3);
    foreign.fields.emplace(slot, key);
}

void InstanceImports::iterator_method(Foreign& foreign, Function& fn, const Instruction& ins) {
    const auto& source = *foreign.module;
    const auto& method = *fn.method;
    const auto& t = source.tables;
    const auto member = ins.operand;
    charge_members(member_budget_, 0, t.count(42));
    charge_members(member_budget_, 0, t.count(44));
    const auto call = [&](Type owner, uint32_t token, Signature signature, bool ctor) {
        register_method(foreign, token, signature);
        Call target{std::move(signature), owner, token};
        if (ctor) {
            target.id = member;
            target.specialization = token;
        }
        const auto previous = foreign.scope.calls.emplace(member, target);
        if (!previous.second && (previous.first->second.owner != owner || previous.first->second.method != token ||
            previous.first->second.specialization != target.specialization))
            invalid("inconsistent iterator member binding", 3);
        if (!foreign.calls.count(member)) foreign.calls.emplace(member, ++next_call_);
    };
    if (ins.op == 0x73) {
        const auto* slots = local_cursor::find(foreign.scope, fn.owner);
        const bool open = slots && slots->count(local_cursor::Open) && slots->at(local_cursor::Open) == method.token;
        if (!open && !foreign.iterator_factories.count(method.token)) invalid("unexpected iterator allocation", 3);
        const auto cls = open ? fn.owner : source.owners.at(foreign.iterator_factories.at(method.token));
        charge_members(member_budget_, t.get(2, cls & rid_mask, 5), end_row(source, cls, 6));
        const auto ctor = nested_cursor_ctor(source, member, fn.owner);
        if (source.owners.at(ctor.method) != cls || (open ?
            fn.signature.result != Type{Kind::Object, foreign.iterator_types.at(cls)} :
            foreign.iterator_factories.at(method.token) != ctor.method))
            invalid("wrong iterator allocation", 3);
        call(fn.signature.result, ctor.method, ctor.signature, true);
        return;
    }
    if (ins.op != 0x28 || fn.handlers.empty() || !foreign.iterator_types.count(fn.owner))
        invalid("unsupported iterator call", 3);
    const auto parent = t.get(10, member & rid_mask, 0);
    Shape shape(source, t.blob(t.get(27, parent >> 3, 0)));
    uint32_t owner = 0;
    if (!shape.take({0x15, 0x12}) || !shape.type_def(owner) || owner != fn.owner || !shape.end({1, 0x13, 0}))
        invalid("wrong iterator receiver", 3);
    charge_members(member_budget_, t.get(2, owner & rid_mask, 5), end_row(source, owner, 6));
    const auto closed = metadata::close_method_spec(source.pe, t, member,
        {generic_argument_node(source, {Kind::I32})}, {});
    const auto token = closed.method_token;
    if (closed.declaring_type != owner || !closed.arguments.empty() || closed.declaring_arguments.size() != 1 ||
        generic_argument_type(source, closed.declaring_arguments.front()) != Type{Kind::I32} ||
        (token >> 24) != 6 || source.owners.at(token) != owner)
        invalid("invalid iterator helper binding", 3);
    const auto& slots = foreign.scope.overrides.at(owner);
    const auto& target = source.image.methods.at((token & rid_mask) - 1);
    if (token == slots.at(local_cursor::Dispose)) {
        if (method.token != slots.at(local_cursor::Move)) invalid("invalid iterator disposal", 3);
    } else {
        if ((target.flags & ~0x80u) != 1 || target.impl_flags || !target.il_size || target.has_sections ||
            !Shape(source, {target.signature_offset, target.signature_size}).end({0x20, 0, 1}))
            invalid("invalid iterator cleanup helper", 3);
        foreign.cleanup_helpers.insert(token);
    }
    call({Kind::Object, foreign.iterator_types.at(owner)}, token, source.signature(token), false);
}

// Re-read the allocation's MethodSpec context in the source verifier.
// A private nested constructor may be used only from its own enclosing
// iterator factory. Ordinary closed constructors retain their access rules.
ClosedMethod InstanceBindings::cursor_constructor(const Module& source, const Function& caller,
                                                    uint32_t projection, uint32_t member, ManagedCalls* images) const {
    if (!cursors_.count(projection) || !cursors_.at(projection).factory)
        return close_local_constructor(source, member, caller.method_arguments, caller.declaring_arguments, images);
    const auto& record = cursors_.at(projection);
    const bool open = caller.method->token == record.open;
    const auto& arguments = caller.owner_instance ? caller.declaring_arguments : caller.method_arguments;
    if (record.module != &source || caller.owner != (open ? record.iterator : record.definition) ||
        (!open && caller.method->token != record.factory) || arguments.size() != 1 ||
        arguments.front() != Type{Kind::I32} ||
        (caller.owner_instance ? !caller.method_arguments.empty() : !caller.declaring_arguments.empty()))
        invalid("invalid iterator factory caller", 3);
    auto ctor = nested_cursor_ctor(source, member, caller.owner);
    if (source.owners.at(ctor.method) != record.iterator ||
        caller.signature.result != closed_instance_type(source, record.iterator, {Kind::I32}))
        invalid("iterator constructor identity mismatch", 3);
    return ctor;
}

bool InstanceBindings::cursor_signature(const Module& source, const Plan& plan, const Function& fn,
                                        uint32_t owner, Signature& result) const {
    if ((owner & 0xff000000u) == imported_instance_tag && fn.signature.result.kind == Kind::Object) {
        const auto projection = project(source.image, fn.signature.result.token);
        const auto found = cursors_.find(projection);
        if (found == cursors_.end() || found->second.module != &source || !found->second.open ||
            found->second.factory != fn.method->token || found->second.definition != fn.owner ||
            fn.owner_instance != 1 || fn.declaring_arguments.size() != 1 ||
            fn.declaring_arguments.front() != Type{Kind::I32} || !fn.method_arguments.empty()) return false;
        const auto shape = cursor_factory(source, fn.method->token, true);
        if (shape.empty() || !shape[1]) return false;
        result = {closed_instance_type(source, found->second.iterator, {Kind::I32}),
                  std::vector<Type>(shape[0], Type{Kind::I32}), true};
        return result.result != Type{};
    }
    const auto found = cursors_.find(owner);
    if (found == cursors_.end() || !found->second.factory || found->second.module != &source ||
        found->second.iterator != fn.owner || !fn.method_arguments.empty() ||
        fn.owner_instance != fn.owner || fn.declaring_arguments.size() != 1 ||
        fn.declaring_arguments.front() != Type{Kind::I32}) return false;
    const auto& method = *fn.method;
    const auto* slots = local_cursor::find(plan, fn.owner);
    if (!slots || slots->size() != (found->second.open ? 4u : 3u)) return false;
    if (std::none_of(slots->begin(), slots->end(), [&](const auto& slot) { return slot.second == method.token; }) &&
        ((method.flags & ~0x80u) != 1 || method.has_sections ||
         !Shape(source, {method.signature_offset, method.signature_size}).end({0x20, 0, 1}))) return false;
    result = iterator_signature(source, method, closed_instance_type(source, fn.owner, {Kind::I32}));
    return true;
}

bool InstanceBindings::verified_iterator(const Plan& plan, uint32_t owner, const Cursor& record) const {
    const auto& source = *record.module;
    const auto slots = plan.overrides.find(owner);
    if (record.projection != owner || slots == plan.overrides.end() ||
        slots->second.size() != (record.open ? 4u : 3u)) return false;
    const auto targets = generic_cursor_slots(source, record.iterator);
    if (targets.size() != slots->second.size() ||
        (record.open && (!targets.count(local_cursor::Open) || targets.at(local_cursor::Open) != record.open)))
        return false;
    for (const auto& slot : targets) {
        const auto projected = slots->second.find(slot.first);
        if (projected == slots->second.end()) return false;
        const auto body = plan.methods.find(projected->second);
        const auto& target = source.image.methods.at((slot.second & rid_mask) - 1);
        if (body == plan.methods.end() || body->second.owner != owner || body->second.origin != &source.image ||
            method(projected->second) != &target || body->second.method != &target || !body->second.frame_map ||
            body->second.declaring_arguments.size() != 1 || body->second.declaring_arguments[0] != Type{Kind::I32})
            return false;
        const auto& signature = body->second.signature;
        if (!signature.instance || !signature.parameters.empty() ||
            signature.result != iterator_signature(source, target, {Kind::Object, owner}).result) return false;
    }
    return true;
}

bool InstanceBindings::cursor_forward(const Module& source, const Function& caller, const Function& callee,
                                      const Call& site) const {
    if (caller.owner_instance || callee.owner_instance || caller.owner != callee.owner ||
        caller.method_arguments.size() != 1 || caller.method_arguments.front() != Type{Kind::I32} ||
        caller.method_arguments != callee.method_arguments || !caller.declaring_arguments.empty() ||
        !callee.declaring_arguments.empty() || site.owner != Type{Kind::Object, caller.owner} ||
        site.method != callee.method->token || method(site.specialization) != callee.method ||
        &image(site.specialization) != &source.image || !site.signature.instance ||
        site.signature.parameters != callee.signature.parameters || site.signature.result != callee.signature.result ||
        site.signature.result.kind != Kind::Object || caller.signature.result != site.signature.result ||
        forwarded_sequence(source, *caller.method, site.id) != site.method) return false;
    const auto record = cursors_.find(project(source.image, site.signature.result.token));
    return record != cursors_.end() && record->second.module == &source && record->second.open &&
           record->second.factory == site.method && record->second.definition == caller.owner;
}

bool InstanceBindings::cursor_open(const Module& source, const Plan& plan, const Function& caller,
                                   const Call& site, uint32_t member) const {
    if (caller.owner_instance || !caller.declaring_arguments.empty() || caller.method_arguments.size() != 1 ||
        caller.method_arguments.front() != Type{Kind::I32} || !forwarded_open(source, member) ||
        site.owner.kind != Kind::Object || site.id || site.specialization ||
        !site.signature.instance || !site.signature.parameters.empty() || site.signature.result != site.owner ||
        caller.signature.result != site.owner) return false;
    const auto found = cursors_.find(project(source.image, site.owner.token));
    if (found == cursors_.end()) return false;
    const auto& record = found->second;
    const auto body = plan.methods.find(site.method);
    const auto shape = cursor_factory(source, caller.method->token, false);
    return record.module == &source && record.definition == caller.owner && record.open == site.method &&
        !shape.empty() && !shape[1] && body != plan.methods.end() &&
        body->second.method == &source.image.methods.at((record.open & rid_mask) - 1) &&
        body->second.owner == record.iterator && body->second.owner_instance == record.iterator &&
        body->second.signature.result == site.owner &&
        site.owner == closed_instance_type(source, record.iterator, {Kind::I32});
}
