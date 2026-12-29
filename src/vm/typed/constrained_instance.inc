namespace {

// The explicit MethodImpl wins over any public method with the same name.
template <typename Declares, typename Matches>
const Method* select_value_body(const Module& module, const StaticReceiver& receiver, uint32_t parent,
                                std::string_view name, bool generic, Declares declares, Matches matches) {
    const auto& tables = module.tables;
    const auto row = receiver.owner & rid_mask;
    const Method* target = nullptr;
    const auto select = [&](const Method& body, bool explicit_body) {
        check_virtual(module, body, false, generic);
        if (module.owners.at(body.token) != receiver.owner || (body.flags & abstract_method) ||
            !explicit_slot_flags(body, false) || (!explicit_body && (body.flags & access_mask) != public_access) ||
            (explicit_body && !matches(body))) {
            throw metadata::ParseError{3, body.signature_offset, "dispatch: invalid value interface body"};
        }
        if (target) throw metadata::ParseError{3, body.signature_offset, "dispatch: duplicate value implementation"};
        target = &body;
    };
    for (uint32_t i = 1; i <= tables.count(25); ++i) {
        if (tables.get(25, i, 0) != row) continue;
        const auto edge = tables.get(25, i, 2);
        if (!parent) {
            if ((edge & 1u) || !declares(edge >> 1)) continue;
        } else {
            if (!(edge & 1u) || tables.get(10, edge >> 1, 0) != parent) continue;
            const auto blob = tables.blob(tables.get(10, edge >> 1, 2));
            if (!blob.size) throw metadata::ParseError{3, blob.offset, "dispatch: missing value slot signature"};
            if (!(module.image.bytes[blob.offset] & 0x20u)) continue;
            if (!declares(edge >> 1)) continue;
        }
        const auto body = tables.get(25, i, 1);
        if (body & 1u) throw metadata::ParseError{5, tables.offset(25, i, 1), "dispatch: external value MethodImpl"};
        select(definition(module, method_def | (body >> 1)), true);
    }
    if (target) return target;

    const auto end = row == tables.count(2) ? tables.count(6) + 1 : tables.get(2, row + 1, 5);
    for (uint32_t i = tables.get(2, row, 5); i < end; ++i) {
        const auto& body = definition(module, method_def | i);
        if (body.name != name || (body.flags & access_mask) != public_access ||
            (body.flags & static_method) || !matches(body)) continue;
        select(body, false);
    }
    return target;
}

// Match the open implementation against the original InterfaceImpl expression.
// For example, Value<T> : I<int> and Value<T> : I<T> need different candidates
// even when the caller supplied T = int.
const Method* constrained_implementation(const Module& module, const StaticReceiver& receiver,
                                        const metadata::ClosedMethodSpec& slot, uint32_t parent) {
    const auto& tables = module.tables;
    const auto& declaration = definition(module, slot.method_token);
    const metadata::MethodSignatureReader reader(module.pe, tables);
    const auto signature = reader.read(declaration.token);
    metadata::TypeNode projection{};
    if (parent) {
        projection = metadata::read_type_spec(module.pe, tables, 0x1b000000u | (parent >> 3), receiver.scope()).type;
    }
    const auto matches = [&](const Method& body) {
        if (!parent) return same_signature(module.image, declaration, body);
        const auto candidate = reader.read(body.token);
        return signature.generic_arity == candidate.generic_arity &&
               matches_closed(candidate.signature, signature.signature, projection);
    };
    const auto declares = [&](uint32_t member) {
        if (!parent) return (method_def | member) == slot.method_token;
        return open_default_slot(module, member, slot.declaring_type, receiver.scope().type_arity, true) ==
               slot.method_token;
    };
    return select_value_body(module, receiver, parent, declaration.name, signature.generic_arity != 0,
                             declares, matches);
}

// An external IDisposable slot has no local MethodDef. Validate its facade,
// exact signature and InterfaceImpl before using the implementing MethodDef
// as the normalized local declaration. The call retains the source MemberRef.
ValueDispatch constrained_disposal(const Module& module, const StaticReceiver& receiver, Type value,
                                   uint32_t member) {
    const auto& tables = module.tables;
    const auto at = tables.offset(10, member, 0);
    const auto face = 0x01000000u | (tables.get(10, member, 0) >> 3);
    const auto parent = remote_contract(module, receiver, face, {}, at);
    const auto declares = [&](uint32_t row) { return dispose_slot(module, row); };
    const auto matches = [&](const Method& body) { return dispose_signature(module, body); };
    const auto* implementation = select_value_body(module, receiver, parent, "Dispose", false, declares, matches);
    if (!implementation) throw metadata::ParseError{3, at, "dispatch: missing value disposal body"};

    ValueDispatch result{};
    result.receiver = value;
    result.declaration.method = implementation->token;
    result.declaration.signature.instance = true;
    std::vector<Type> types;
    for (const auto& node : receiver.arguments) types.push_back(generic_argument_type(module, node));
    if (!receiver.arguments.empty()) {
        metadata::validate_generic_method_constraints(module.pe, tables, implementation->token, receiver.arguments, {});
    }
    result.body = constrained_body(module, *implementation, types, {});
    if (!indirect::equal(result.body.signature, result.declaration.signature) || !result.body.storage.empty())
        throw metadata::ParseError{3, at, "dispatch: invalid value disposal signature"};
    return result;
}

}  // namespace

static ValueDispatch resolve_value_slot(const Module& module, uint32_t token, Type value,
                                        const Function& caller, bool boxed) {
    ValueDispatch result{};
    result.receiver = value;
    // A sealed class can satisfy a generic IDisposable constraint. Keep
    // the external declaration and validate its exact InterfaceImpl.
    if (!boxed && value.kind == Kind::Object && value.token >> 24 == 2 &&
        module.classes.count(value.token) && module.type(value.token) == value &&
        module.classes.at(value.token).sealed && !module.classes.at(value.token).abstract &&
        !module.classes.at(value.token).generic && (token >> 24) == 10 &&
        dispose_slot(module, token & rid_mask))
        return constrained_disposal(module, static_owner(module, value), value, token & rid_mask);
    if (!closed_static_receiver(value) &&
        (value.kind != Kind::Struct || (value.token >> 24) != 2 || module.type(value.token) != value)) {
        throw metadata::ParseError{5, 0, "dispatch: unsupported value receiver"};
    }
    const auto receiver = static_owner(module, value);
    if ((token >> 24) == 10 && dispose_slot(module, token & rid_mask))
        return constrained_disposal(module, receiver, value, token & rid_mask);
    metadata::ClosedMethodSpec slot{};
    const bool direct = (token >> 24) == 6 || ((token >> 24) == 43 &&
        !(module.tables.get(43, token & rid_mask, 0) & 1u));
    if (!direct) {
        result.declaration = constrained_declaration(module, token, caller, slot);
    } else if ((token >> 24) == 43) {
        result.declaration = close_virtual_method(module, token, caller.method_arguments,
                                                   caller.declaring_arguments, &slot);
    } else {
        const auto& method = definition(module, token);
        slot.origin.token = token;
        slot.method_token = token;
        slot.referenced_type = slot.declaring_type = module.owners.at(token);
        slot.origin.signature = {method.signature_offset, method.signature_size};
    }
    const auto at = slot.origin.signature.offset;
    const auto& declaration = definition(module, slot.method_token);
    check_interface(module, declaration, !direct, !slot.arguments.empty());
    uint32_t parent = 0;
    if (direct) {
        // Only the value has a type argument scope. A MethodDef slot is
        // identified by its local token, never by a substituted !0.
        if ((!boxed && !closed_static_receiver(value)) || !implements(module, receiver.owner, slot.declaring_type))
            throw metadata::ParseError{3, at, "dispatch: invalid closed value interface"};
        if (closed_static_receiver(value)) {
            metadata::validate_generic_constraints(module.pe, module.tables, receiver.owner, receiver.arguments);
        }
        if ((token >> 24) == 6) result.declaration = constrained_body(module, declaration, {}, {});
    } else {
        // A struct can implement two different closures of the same interface.
        // The caller's this proves only its own contract and inherited closures.
        if (boxed && !interface_implies(module, caller.owner, caller.declaring_arguments, slot.declaring_type,
                                        result.declaration.declaring_arguments))
            throw metadata::ParseError{3, at, "dispatch: invalid boxed interface scope"};
        parent = remote_contract(module, receiver, slot.declaring_type, slot, at);
    }
    const auto* implementation = constrained_implementation(module, receiver, slot, parent);
    std::vector<Type> types;
    if (implementation) {
        for (const auto& node : receiver.arguments) types.push_back(generic_argument_type(module, node));
    } else {
        const auto& faces = module.classes.at(receiver.owner).interfaces;
        const std::set<uint32_t> aliases(faces.begin(), faces.end());
        const auto ordinary = index_bodies(module, declaration.token, {}, aliases, false, direct ? nullptr : &slot);
        const DefaultRequest requested{declaration.token, slot.declaring_type, at, &slot, true, &receiver.arguments};
        const auto target = closed_default_target(module, receiver.owner, requested, ordinary, types);
        if (dispatch_fault(target)) {
            result.body.method = target;
            return result;
        }
        implementation = &definition(module, target);
    }
    if (types.empty() && slot.arguments.empty()) {
        // An ordinary default or an ordinary struct implementing I<int> has
        // no type or method arguments. Prove this from the body's own scope.
        const auto scope = metadata::method_definition_scope(module.tables, implementation->token);
        if (scope.type_arity || scope.method_arity)
            throw metadata::ParseError{3, at, "dispatch: unbound constrained body"};
    } else {
        metadata::validate_generic_method_constraints(module.pe, module.tables, implementation->token,
                                                      remote_arguments(module, types), slot.arguments);
    }
    result.body = constrained_body(module, *implementation, types, result.declaration.arguments);
    if (!indirect::equal(result.body.signature, result.declaration.signature) ||
        result.body.storage != result.declaration.storage) {
        throw metadata::ParseError{3, at, "dispatch: inconsistent constrained body"};
    }
    return result;
}

ValueDispatch constrained_value_slot(const Module& module, uint32_t token, uint32_t constraint,
                                     const Function& caller) {
    return resolve_value_slot(module, token, static_receiver_type(module, constraint, caller), caller, false);
}

ValueDispatch boxed_default_slot(const Module& module, uint32_t token, Type receiver,
                                 const Function& caller) {
    const bool ordinary = receiver.kind == Kind::Struct && (receiver.token >> 24) == 2 &&
                          module.type(receiver.token) == receiver;
    if ((!closed_static_receiver(receiver) && !ordinary) || !caller.signature.instance || caller.origin ||
        !module.classes.at(caller.owner).is_interface) return {};
    auto member = token;
    if ((token >> 24) == 43) {
        const auto method = module.tables.get(43, token & rid_mask, 0);
        member = ((method & 1u) ? 0x0a000000u : method_def) | (method >> 1);
    }
    if ((member >> 24) == 6) {
        const auto owner = module.owners.at(definition(module, member).token);
        if (!module.classes.at(owner).is_interface ||
            !interface_implies(module, caller.owner, caller.declaring_arguments, owner, {})) return {};
    } else if ((member >> 24) == 10) {
        const auto parent = module.tables.get(10, member & rid_mask, 0);
        if ((parent & 7u) != 4) return {};
        const metadata::GenericScope scope{static_cast<uint32_t>(caller.declaring_arguments.size()),
                                           static_cast<uint32_t>(caller.method_arguments.size())};
        const auto face = metadata::read_type_spec(module.pe, module.tables, 0x1b000000u | (parent >> 3), scope);
        if (face.type.kind != metadata::ElementType::GenericInst || face.type.children.empty() ||
            face.type.children.front().kind != metadata::ElementType::Class ||
            (face.type.children.front().type_token >> 24) != 2 ||
            !interface_ancestor(module, caller.owner, face.type.children.front().type_token)) return {};
    } else {
        return {};
    }
    return resolve_value_slot(module, token, receiver, caller, true);
}

bool valid_value_dispatch(const Module& module, const Plan& plan, const Function& caller,
                          const Instruction& ins, const Call& call) {
    const bool boxed = call.owner.kind == Kind::BoxedStruct;
    const uint32_t length = boxed ? 5u : 11u;
    if (!caller.method || ((call.id >> 24) != 6 && (call.id >> 24) != 10 && (call.id >> 24) != 43) ||
        call.builtin != Builtin::None || ins.op != 0x6f || ins.tail || (ins.operand >> 24) != 0xfd ||
        (boxed ? ins.constraint || ins.implementation : !ins.constraint || call.specialization) ||
        ins.il > caller.method->il_size || caller.method->il_size - ins.il < length) return false;
    const metadata::ByteReader source(module.image.bytes, {caller.method->il_offset, caller.method->il_size});
    const auto at = caller.method->il_offset + ins.il;
    if (!boxed && (source.read8(at) != 0xfe || source.read8(at + 1) != 0x16 ||
                   source.read32(at + 2) != ins.constraint)) return false;
    const auto op = at + (boxed ? 0u : 6u);
    if (source.read8(op) != ins.op || source.read32(op + 1) != call.id) return false;

    const Type value = boxed ? Type{Kind::Struct, call.owner.token} : call.owner;
    const auto expected = boxed ? boxed_default_slot(module, call.id, value, caller)
                                : constrained_value_slot(module, call.id, ins.constraint, caller);
    if ((!boxed && call.owner != value) || value != expected.receiver ||
        call.method != expected.declaration.method || !indirect::equal(call.signature, expected.declaration.signature))
        return false;
    const auto& body = expected.body;
    const auto key = boxed ? call.specialization : ins.implementation;
    if (dispatch_fault(body.method)) return key == body.method;
    const auto found = plan.methods.find(key);
    if ((key >> 24) != 0xff || found == plan.methods.end()) return false;
    const auto& actual = found->second;
    if (actual.origin || actual.method != &definition(module, body.method) ||
        actual.owner != module.owners.at(body.method)) return false;
    // Check the box passed on to each nested call against the receiver from
    // this incoming edge. Do not walk recursively through the dispatch graph.
    if (module.classes.at(actual.owner).is_interface) {
        for (const auto& site : actual.code) {
            if (site.op != 0x6f || site.constraint) continue;
            const auto binding = plan.calls.find(site.operand);
            if (binding != plan.calls.end() && binding->second.owner.kind == Kind::BoxedStruct &&
                binding->second.owner.token != value.token) return false;
            if (binding != plan.calls.end() && binding->second.owner.kind == Kind::Object &&
                (binding->second.owner.token >> 24) == 2 &&
                module.classes.at(binding->second.owner.token).generic &&
                plan.overrides.count(site.operand)) return false;
        }
    }
    const auto* types = body.declaring_arguments.empty() ? nullptr : &body.declaring_arguments;
    return valid_scope(plan, actual, types) && actual.method_arguments == body.arguments &&
           actual.locals == body.locals && actual.storage == body.storage &&
           indirect::equal(actual.signature, body.signature);
}
