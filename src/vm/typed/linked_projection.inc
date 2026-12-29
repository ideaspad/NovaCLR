// Included in linked_sequence.cpp. All method bodies and field identities are
// resolved from the same approved implementation images as the consuming IL.
namespace {
using Op = Operation;

std::string_view projection_type(const Module& module, uint32_t owner) {
    return module.tables.string(module.tables.get(2, owner & 0xffffffu, 1));
}

const Method& projection_method(const Module& module, uint32_t owner, std::string_view name) {
    const auto& tables = module.tables;
    const auto type = owner & 0xffffffu;
    const auto end = type == tables.count(2) ? tables.count(6) + 1 : tables.get(2, type + 1, 5);
    const Method* found = nullptr;
    for (auto row = tables.get(2, type, 5); row < end; ++row) {
        const auto& method = module.image.methods.at(row - 1);
        if (method.name != name) continue;
        // ArrayWhereSelect has a static overload as well as the virtual
        // slot. Its shared static helper is bound by full MemberRef below.
        if ((name == "TryGetFirst" || name == "TryGetLast" || name == "Contains") && (method.flags & 0x10u)) continue;
        if (found || module.owners.at(method.token) != owner)
            throw ParseError{5, method.signature_offset, "ambiguous iterator method"};
        found = &method;
    }
    if (!found) throw ParseError{5, 0, "missing iterator method"};
    return *found;
}

// The wrapper and the iterator overrides are bound in their declaring module,
// including the receiver's projection of Iterator<T>. Select uses !1 as the
// input argument when its receiver already carries a projected result.
bool projection_wrapper(std::string_view name) {
    return name == "IEnumerableWhereIterator`1" || name == "IEnumerableWhereSelectIterator`2";
}

bool projection_display(const Module& module, uint32_t owner) {
    const auto enclosing = module.classes.at(owner).enclosing;
    return enclosing && projection_type(module, enclosing) == "Utilities" &&
           module.tables.string(module.tables.get(2, enclosing & 0xffffffu, 2)) == "System.Linq";
}

bool projection_signature(const TypeNode& slot, const TypeNode& actual, uint32_t parameter) {
    if (slot.kind != actual.kind || slot.type_token != actual.type_token ||
        slot.calling_convention != actual.calling_convention || slot.rank != actual.rank ||
        slot.sizes != actual.sizes || slot.lower_bounds != actual.lower_bounds ||
        slot.required_parameter_count != actual.required_parameter_count ||
        slot.children.size() != actual.children.size()) return false;
    if (slot.kind == E::Var) return slot.variable == 0 && actual.variable == parameter;
    if (slot.variable != actual.variable) return false;
    for (size_t i = 0; i < slot.children.size(); ++i) {
        if (!projection_signature(slot.children[i], actual.children[i], parameter)) return false;
    }
    return true;
}

// Resolve only the exact closed owners of the concrete iterator and its base.
// Generic positions refer to the current caller, including Clone and .ctor.
uint32_t projection_member(const Module& module, const Method& caller, uint32_t member, bool field) {
    const auto& tables = module.tables;
    const auto reference = member & 0xffffffu;
    if (member >> 24 != 10) throw ParseError{5, caller.il_offset, "invalid iterator member"};
    const auto parent = tables.get(10, reference, 0);
    if ((parent & 7u) != 4) throw ParseError{5, caller.il_offset, "expected closed iterator owner"};
    const auto scope = metadata::method_definition_scope(tables, caller.token);
    const auto spec = metadata::read_type_spec(module.pe, tables, 0x1b000000u | (parent >> 3), scope);
    const auto& parts = spec.type.children;
    const auto signature = tables.blob(tables.get(10, reference, 2));
    if (spec.type.kind != E::GenericInst || parts.size() < 2 || (parts[0].kind != E::Class &&
        parts[0].kind != E::ValueType) || parts[0].type_token >> 24 != 2)
        throw ParseError{5, signature.offset, "invalid local iterator type"};
    const auto owner = parts[0].type_token;
    const auto type = projection_type(module, owner);
    const bool pair = type == "ArraySelectIterator`2" || type == "SizeOptIListSelectIterator`2" ||
                      type == "ArrayWhereSelectIterator`2" || type == "ListSelectIterator`2" ||
                      type == "ListWhereSelectIterator`2" || type == "IEnumerableWhereSelectIterator`2" ||
                      type == "IListSkipTakeSelectIterator`2";
    const bool enumerator = type == "Enumerator" && module.classes.at(owner).enclosing &&
                            projection_type(module, module.classes.at(owner).enclosing) == "List`1";
    const bool span = ((caller.type == "System.Span`1" || caller.type == "System.ReadOnlySpan`1") &&
                       (caller.name == "op_Implicit" || caller.name == ".ctor" || caller.name == "Slice") &&
                       scope.type_arity == 1 && !scope.method_arity &&
                       (type == "Span`1" || type == "ReadOnlySpan`1") &&
                       tables.string(tables.get(2, owner & 0xffffffu, 2)) == "System") ||
                      (caller.type == "System.MemoryExtensions" && caller.name == "IndexOf" &&
                       !scope.type_arity && scope.method_arity == 1 && type == "ReadOnlySpan`1" &&
                       tables.string(tables.get(2, owner & 0xffffffu, 2)) == "System");
    if ((enumerator || span) != (parts[0].kind == E::ValueType))
        throw ParseError{5, signature.offset, "wrong iterator representation"};
    const bool display = projection_display(module, owner);
    const auto name = tables.string(tables.get(10, reference, 1));
    const auto kind = scope.type_arity ? E::Var : E::MethodVar;
    if (display) {
        const auto arity = scope.type_arity ? scope.type_arity : scope.method_arity;
        if ((arity != 1 && arity != 3) || parts.size() != arity + 1)
            throw ParseError{5, signature.offset, "invalid projection capture owner"};
        for (uint32_t i = 0; i < arity; ++i) {
            if (parts[i + 1].kind != kind || parts[i + 1].variable != i)
                throw ParseError{5, signature.offset, "invalid projection capture type"};
        }
    } else {
        const bool queue = caller.type == "System.Collections.Generic.Queue`1" &&
                           owner == module.owners.at(caller.token);
        if ((!pair && !enumerator && !queue && !span && type != "List`1" && type != "ListWhereIterator`1" &&
             type != "Iterator`1" && type != "EmptyArray`1" && type != "ArrayWhereIterator`1" &&
             type != "SizeOptIListWhereIterator`1" && !projection_wrapper(type) &&
             type != "IListSkipTakeIterator`1" && type != "IEnumerableSkipTakeIterator`1" &&
             type != "RangeIterator`1" && type != "RepeatIterator`1" &&
             type != "IEnumerable`1" && type != "SZGenericArrayEnumerator`1") ||
            parts.size() != (pair ? 3u : 2u))
            throw ParseError{5, signature.offset, "wrong iterator owner"};
        const bool dispatch = type == "Iterator`1" && name == "Select" && !scope.type_arity;
        const bool combine = pair && scope.type_arity && scope.method_arity == 1 &&
                             caller.name == "Select" && name == ".ctor";
        const auto arity = scope.type_arity ? scope.type_arity : scope.method_arity;
        const auto last = dispatch || combine ? 0u : arity - 1u;
        if (parts.back().kind != (combine ? E::MethodVar : kind) || parts.back().variable != last ||
            (pair && (parts[1].kind != kind || parts[1].variable != 0 || (!combine && last != 1))))
            throw ParseError{5, signature.offset, "invalid iterator projection"};
    }
    const auto rid = owner & 0xffffffu;
    const auto table = field ? 4u : 6u;
    const auto column = field ? 4u : 5u;
    const auto end = rid == tables.count(2) ? tables.count(table) + 1 : tables.get(2, rid + 1, column);
    for (auto row = tables.get(2, rid, column); row < end; ++row) {
        if (tables.string(tables.get(table, row, field ? 1u : 3u)) != name) continue;
        const auto definition = tables.blob(tables.get(table, row, field ? 2u : 4u));
        if (signature.size != definition.size ||
            std::memcmp(module.image.bytes.data() + signature.offset,
                        module.image.bytes.data() + definition.offset, definition.size)) continue;
        const auto token = (table << 24) | row;
        if (module.owners.at(token) == owner) return token;
    }
    throw ParseError{5, signature.offset, "unknown iterator member"};
}
uint32_t nested_iterator(const Module& module, uint32_t owner, std::string_view name) {
    for (const auto& [token, cls] : module.classes) {
        if (cls.enclosing == owner && projection_type(module, token) == name) return token;
    }
    throw ParseError{5, 0, "missing nested iterator"};
}

const Method& iterator_target(const Module& module, const Method& slot, std::string_view receiver) {
    const auto parent = module.classes.at(module.owners.at(slot.token)).enclosing;
    const auto owner = nested_iterator(module, parent, receiver);
    const auto& tables = module.tables;
    // Verify that an inherited slot has no intervening override before
    // executing the base body on the concrete receiver.
    if ((slot.flags & 0x557u) != 0x146u || slot.calling_convention != (slot.name == "Select" ? 0x30 : 0x20) ||
        slot.parameter_count != (slot.name == "Dispose" ? 0u : 1u))
        throw ParseError{5, slot.signature_offset, "wrong iterator virtual slot"};
    const bool inherited_last = slot.name == "TryGetLast" &&
        (receiver == "SizeOptIListWhereIterator`1" || receiver == "SizeOptIListSelectIterator`2");
    if (inherited_last || (slot.name == "Where" &&
                           (receiver.find("Select") != std::string_view::npos ||
                            receiver.find("SkipTake") != std::string_view::npos))) {
        const auto rid = owner & 0xffffffu;
        const auto end = rid == tables.count(2) ? tables.count(6) + 1 : tables.get(2, rid + 1, 5);
        for (auto row = tables.get(2, rid, 5); row < end; ++row) {
            const auto& candidate = module.image.methods.at(row - 1);
            if (candidate.name == slot.name)
                throw ParseError{5, candidate.signature_offset, "unexpected iterator override"};
        }
        return slot;
    }
    const auto& method = projection_method(module, owner, slot.name);
    const metadata::MethodSignatureReader reader(module.pe, tables);
    const auto base = reader.read(slot.token);
    const auto actual = reader.read(method.token);
    const auto arity = reader.type_arity(owner);
    if ((method.flags & 0x557u) != 0x046u || (arity != 1 && arity != 2) ||
        actual.generic_arity != base.generic_arity ||
        !projection_signature(base.signature, actual.signature, arity - 1))
        throw ParseError{5, method.signature_offset, "wrong iterator override"};
    return method;
}
}  // namespace

void LinkedSequence::Graph::bind_overrides(const Method& slot, Edge& edge, uint32_t depth) {
    const auto owner = linq.owners.at(nodes.front().fn.method->token);
    const auto attach_override = [&](std::string_view name) {
        const auto receiver = nested_iterator(linq, owner, name);
        auto& implementation = iterator.overrides[receiver];
        implementation.method = &iterator_target(linq, slot, name);
        implementation.op = Op::ProjectedCall;
        implementation.local = &build_projection(linq, *implementation.method, depth + 1);
    };
    for (const auto name : {"ArrayWhereIterator`1", "ListWhereIterator`1", "IEnumerableWhereIterator`1",
                            "ArraySelectIterator`2", "ListSelectIterator`2", "ArrayWhereSelectIterator`2",
                            "ListWhereSelectIterator`2", "IEnumerableWhereSelectIterator`2"})
        attach_override(name);
    // The compact Where override combines predicates on its original IList.
    // Select uses a different receiver contract in size-optimized mode.
    if (predicate) {
        attach_override("SizeOptIListWhereIterator`1");
        attach_override("IListSkipTakeIterator`1");
        attach_override("IEnumerableSkipTakeIterator`1");
        attach_override("IListSkipTakeSelectIterator`2");
    }
    edge.op = Op::IteratorOverride;
    edge.method = &slot;
}

bool LinkedSequence::Graph::combine_method(Body& node, size_t index, uint32_t depth) {
    const auto& ins = node.fn.code[index];
    const auto& caller = *node.fn.method;
    const auto scope = source.method_scope(caller.token);
    const auto spec = metadata::read_method_spec(linq.pe, linq.tables, ins.operand, scope);
    if (spec.method_token >> 24 != 6) return false;
    const auto& callee = linq.image.methods.at((spec.method_token & 0xffffffu) - 1);
    const auto arity = predicate ? 1u : 3u;
    if (ins.op != 0x28 || caller.name != (predicate ? "Where" : "Select") || callee.type != "System.Linq.Utilities" ||
        callee.name != (predicate ? "CombinePredicates" : "CombineSelectors") || callee.parameter_count != 2 ||
        callee.flags != 0x96 || callee.calling_convention != 0x10 || spec.arguments.size() != arity ||
        source.read(callee.token).generic_arity != arity)
        throw ParseError{5, caller.il_offset + ins.il, "invalid iterator combination"};
    for (uint32_t i = 0; i < arity; ++i) {
        const auto& argument = spec.arguments[i];
        if (argument.kind != (i == 2 ? E::MethodVar : E::Var) || argument.variable != (i == 2 ? 0u : i))
            throw ParseError{5, caller.il_offset + ins.il, "wrong iterator combination argument"};
    }
    auto& edge = node.edges[index];
    edge.op = Op::ProjectedCall;
    edge.method = &callee;
    edge.local = &build_projection(linq, callee, depth + 1);
    return true;
}

// LongCount enumerates in the root. A selector overload can enumerate in
// its closed helper instead. Bind the exact GetEnumerator MemberRef there.
void LinkedSequence::Graph::bind_list_source(const Body& body, uint32_t depth) {
    if (direct.caller || body.arguments.method.empty() ||
        body.arguments.method.front() != static_cast<uint8_t>(E::I4))
        throw ParseError{5, body.fn.method->signature_offset, "invalid list source"};
    const auto& edges = body.edges;
    const auto slot = std::find_if(edges.begin(), edges.end(), [](const Edge& edge) {
        return edge.op == Op::GetEnumerator;
    });
    const auto& tables = core.tables;
    const Method* open = nullptr;
    for (const auto& method : core.image.methods) {
        if (method.type != "System.Collections.Generic.List`1" ||
            method.name != "System.Collections.Generic.IEnumerable<T>.GetEnumerator") continue;
        if (open || method.flags != 0x1e1 || method.calling_convention != 0x20 || method.parameter_count)
            throw ParseError{5, method.signature_offset, "invalid list interface body"};
        open = &method;
    }
    if (!open || slot == edges.end() || !slot->method)
        throw ParseError{5, 0, "missing list interface slot"};
    const auto owner = core.owners.at(open->token);
    unsigned mapped = 0;
    for (uint32_t i = 1; i <= tables.count(25); ++i) {
        if (tables.get(25, i, 0) != (owner & 0xffffffu) ||
            tables.get(25, i, 1) != ((open->token & 0xffffffu) << 1)) continue;
        const auto declaration = tables.get(25, i, 2);
        if (!(declaration & 1) ||
            projection_member(core, *open, 0x0a000000u | (declaration >> 1), false) != slot->method->token)
            throw ParseError{5, open->signature_offset, "wrong list interface slot"};
        ++mapped;
    }
    if (mapped != 1) throw ParseError{5, open->signature_offset, "missing list interface map"};
    direct.caller = body.fn.method;
    direct.open = &build_projection(core, *open, depth);
    bind_list_slots(owner);
}

void LinkedSequence::Graph::bind_list_slots(uint32_t owner) {
    const auto enumerator = nested_iterator(core, owner, "Enumerator");
    const auto body = [&](std::string_view name, uint32_t flags, E result) {
        const auto& method = projection_method(core, enumerator, name);
        const auto sig = target.read(method.token);
        const auto& parts = sig.signature.children;
        if (method.flags != flags || method.calling_convention != 0x20 || sig.generic_arity ||
            method.parameter_count || parts.size() != 1 || parts[0].kind != result ||
            (result == E::Var && parts[0].variable != 0))
            throw ParseError{5, method.signature_offset, "invalid list cursor slot"};
        return &build_projection(core, method, 2);
    };
    direct.move = body("MoveNext", 0x1e6, E::Boolean);
    direct.current = body("get_Current", 0x9e6, E::Var);
    direct.dispose = body("Dispose", 0x1e6, E::Void);
}

void LinkedSequence::Graph::bind_iterator() {
    const auto owner = linq.owners.at(nodes.front().fn.method->token);
    const auto nested = [&](std::string_view name) { return nested_iterator(linq, owner, name); };
    const auto base = nested("Iterator`1");
    const auto filter = nested("ArrayWhereIterator`1");
    const auto array = predicate ? filter : nested("ArraySelectIterator`2");
    const auto small = predicate ? nested("SizeOptIListWhereIterator`1") : nested("SizeOptIListSelectIterator`2");
    const auto fused = predicate ? 0u : nested("ArrayWhereSelectIterator`2");
    const auto validate = [&](uint32_t derived, uint32_t arity) {
        const auto extends = linq.tables.get(2, derived & 0xffffffu, 3);
        if ((extends & 3u) != 2) throw ParseError{5, 0, "unconstructed iterator base"};
        const auto spec = metadata::read_type_spec(linq.pe, linq.tables, 0x1b000000u | (extends >> 2), {arity, 0});
        const auto& args = spec.type.children;
        if (spec.type.kind != E::GenericInst || args.size() != 2 || args[0].type_token != base ||
            args[1].kind != E::Var || args[1].variable != arity - 1)
            throw ParseError{5, 0, "wrong iterator base"};
    };
    const auto list = predicate ? nested("ListWhereIterator`1") : nested("ListSelectIterator`2");
    validate(nested("ListWhereIterator`1"), 1);
    validate(nested("ListSelectIterator`2"), 2);
    validate(filter, 1);
    validate(small, predicate ? 1 : 2);
    validate(nested("ArraySelectIterator`2"), 2);
    const auto wrapper = predicate ? nested("IEnumerableWhereIterator`1") : nested("IEnumerableWhereSelectIterator`2");
    validate(nested("IEnumerableWhereIterator`1"), 1);
    validate(nested("IEnumerableWhereSelectIterator`2"), 2);
    validate(nested("ArrayWhereSelectIterator`2"), 2);
    validate(nested("ListWhereSelectIterator`2"), 2);
    const auto slot = [&](uint32_t type, std::string_view name) {
        const auto& method = projection_method(linq, type, name);
        if (method.parameter_count || (method.flags & 0x410u) || method.calling_convention != 0x20)
            throw ParseError{5, method.signature_offset, "wrong iterator slot"};
        return &build_projection(linq, method, 2);
    };
    iterator.open = slot(base, "GetEnumerator");
    iterator.current = slot(base, "get_Current");
    iterator.dispose = slot(base, "Dispose");
    iterator.move = slot(array, "MoveNext");
    iterator.clone = slot(array, "Clone");
    iterator.small_move = slot(small, "MoveNext");
    iterator.small_clone = slot(small, "Clone");
    iterator.list_move = slot(list, "MoveNext");
    iterator.list_clone = slot(list, "Clone");
    if (fused) {
        const auto list_fused = nested("ListWhereSelectIterator`2");
        iterator.list_fused_move = slot(list_fused, "MoveNext");
        iterator.list_fused_clone = slot(list_fused, "Clone");
        iterator.fused_move = slot(fused, "MoveNext");
        iterator.fused_clone = slot(fused, "Clone");
    }
    iterator.nested_move = slot(wrapper, "MoveNext");
    iterator.nested_clone = slot(wrapper, "Clone");
    iterator.nested_dispose = slot(wrapper, "Dispose");
}

void LinkedSequence::Graph::projection_field(const Module& module, Body& node, size_t index, uint32_t depth) {
    const auto& ins = node.fn.code[index];
    const auto& caller = *node.fn.method;
    const auto field = ins.operand >> 24 == 4 ? ins.operand :
                       projection_member(module, caller, ins.operand, true);
    const auto owner = module.owners.at(field);
    const auto type = projection_type(module, owner);
    const auto rid = field & 0xffffffu;
    const auto name = module.tables.string(module.tables.get(4, rid, 1));
    const bool stat = (module.tables.get(4, rid, 0) & 0x10u) != 0;
    auto& edge = node.edges[index];
    if (stat != (ins.op == 0x7e || ins.op == 0x80))
        throw ParseError{5, caller.il_offset + ins.il, "wrong iterator field storage"};
    if (stat) {
        if (&module == &linq && type == "Enumerable" && name == "<IsSizeOptimized>k__BackingField" &&
            source.read_field(field).type.kind == E::Boolean)
            edge.op = Op::SizeSwitch;
        else if (&module == &core && type == "EmptyArray`1" && name == "Value" &&
                 target.read_field(field).type.kind == E::SzArray)
            edge.op = Op::EmptyArray;
        else if (&module == &core && type == "SZGenericArrayEnumerator`1" && name == "Empty" &&
                 ins.op == 0x7e && caller.name == "System.Collections.Generic.IEnumerable<T>.GetEnumerator") {
            // The empty cursor is serviced before entering this nonempty specialization.
            edge.op = Op::Unreachable;
            return;
        }
        if (edge.op != Op::None && ins.op == 0x7e) {
            edge.method = &projection_method(module, owner, ".cctor");
            edge.local = &build_projection(module, *edge.method, depth + 1);
        }
    } else if (&module == &core && type == "List`1" && ins.op == 0x7b) {
        if (name == "_items") edge.op = Op::ListItems;
        if (name == "_size") edge.op = Op::ListSize;
        if (name == "_version") edge.op = Op::ListVersion;
    } else if (&module == &core && type == "Enumerator" && owner == node.fn.owner) {
        if (name == "_list") edge.op = Op::CursorSource;
        if (name == "_version") edge.op = Op::CursorVersion;
        if (name == "_index") edge.op = Op::CursorIndex;
        if (name == "_current") edge.op = Op::CursorCurrent;
    } else if (&module == &linq && projection_display(module, owner)) {
        if (name == "predicate1" || name == "selector1") edge.op = Op::CaptureFirst;
        if (name == "predicate2" || name == "selector2") edge.op = Op::CaptureSecond;
    } else if (&module == &linq && type == "Iterator`1") {
        if (name == "_threadId") edge.op = Op::IteratorThread;
        if (name == "_state") edge.op = Op::IteratorState;
        if (name == "_current") edge.op = Op::IteratorCurrent;
    } else if (&module == &linq && (type == "ArraySelectIterator`2" || type == "SizeOptIListSelectIterator`2" ||
                                    type == "ArrayWhereIterator`1" || type == "SizeOptIListWhereIterator`1" ||
                                    type == "ListWhereIterator`1" || type == "ListSelectIterator`2" ||
                                    type == "ListWhereSelectIterator`2" || type == "ArrayWhereSelectIterator`2" ||
                                    projection_wrapper(type))) {
        if (name == "_predicate") edge.op = Op::IteratorPredicate;
        if (name == "_source" || name == "<_source>P") edge.op = Op::IteratorSource;
        if (name == "_selector" || name == "<_selector>P") edge.op = Op::IteratorSelector;
        if (name == "_enumerator") {
            const bool list = type == "ListWhereIterator`1" || type == "ListSelectIterator`2" ||
                              type == "ListWhereSelectIterator`2";
            edge.op = list ? Op::ListCursor : Op::IteratorCursor;
        }
    }
    if (edge.op == Op::None) throw ParseError{5, caller.il_offset + ins.il, "unknown iterator field"};
}

void LinkedSequence::Graph::projection_call(Body& node, size_t index, uint32_t depth) {
    const auto& caller = *node.fn.method;
    const auto& ins = node.fn.code[index];
    auto& edge = node.edges[index];
    const auto at = caller.il_offset + ins.il;
    const auto scope = source.method_scope(caller.token);
    uint32_t member = ins.operand;
    if (member >> 24 == 6) {
        const auto& method = linq.image.methods.at((member & 0xffffffu) - 1);
        if (method.name == "ThrowArgumentNullException") {
            bind(node, index, depth);
            return;
        }
        if (method.name != "get_IsSizeOptimized" || method.type != caller.type || method.parameter_count ||
            ins.op != 0x28) throw ParseError{5, at, "invalid iterator static call"};
        edge.method = &method;
        edge.local = &build_projection(linq, method, depth + 1);
        edge.op = Op::ProjectedCall;
        return;
    }
    if (member >> 24 == 43) {
        if (combine_method(node, index, depth)) return;
        const auto spec = metadata::read_method_spec(linq.pe, linq.tables, member, scope);
        if (spec.arguments.size() != 1 || spec.arguments[0].kind != E::MethodVar ||
            spec.arguments[0].variable != (predicate ? 0u : 1u))
            throw ParseError{5, at, "wrong iterator method arguments"};
        member = spec.method_token;
    }
    if (member >> 24 != 10) throw ParseError{5, at, "expected projection member"};
    const auto row = member & 0xffffffu;
    const auto parent = linq.tables.get(10, row, 0);
    if ((parent & 7u) == 4) {
        const auto spec = metadata::read_type_spec(linq.pe, linq.tables, 0x1b000000u | (parent >> 3), scope);
        const auto& parts = spec.type.children;
        if (spec.type.kind != E::GenericInst || parts.empty())
            throw ParseError{5, at, "wrong iterator call owner"};
        if (parts[0].type_token >> 24 == 2) {
            const auto type = projection_type(linq, parts[0].type_token);
            // Only a verified iterator can reach the instance Where and
            // Select paths. Non-list interface implementations remain excluded.
            const auto name = linq.tables.string(linq.tables.get(10, row, 1));
            if (type == "IListSelectIterator`2" || type == "IEnumerableSelectIterator`2" ||
                (type == "IEnumerableWhereIterator`1" && caller.token == nodes.front().fn.method->token)) {
                edge.op = Op::Unreachable;
                return;
            }
            const auto token = projection_member(linq, caller, member, false);
            const auto& method = linq.image.methods.at((token & 0xffffffu) - 1);
            edge.method = &method;
            if (method.name == "Clone" && type == "Iterator`1" && ins.op == 0x6f) {
                edge.op = Op::Clone;
                return;
            }
            if (projection_display(linq, parts[0].type_token)) {
                if (caller.type != "System.Linq.Utilities" || method.calling_convention != 0x20)
                    throw ParseError{5, at, "incorrect projection closure"};
                if (ins.op == 0x73 && method.name == ".ctor" && !method.parameter_count) edge.op = Op::NewClosure;
                if (ins.op == 0xfe06 && method.parameter_count == 1 &&
                    method.name == (predicate ? "<CombinePredicates>b__0" : "<CombineSelectors>b__0"))
                    edge.op = Op::FunctionTarget;
            } else if (type == "Iterator`1" && ins.op == 0x6f && caller.token == nodes.front().fn.method->token &&
                       ((name == "Select" && !predicate && ins.operand >> 24 == 43) ||
                        (name == "Where" && predicate))) {
                bind_overrides(method, edge, depth);
                return;
            } else if (ins.op == 0x73 && method.name == ".ctor") {
                if (method.parameter_count == 2) {
                    if (type == "ArraySelectIterator`2" || type == "ArrayWhereIterator`1" ||
                        type == "ListWhereIterator`1" || type == "ListSelectIterator`2" ||
                        type == "IEnumerableWhereIterator`1") edge.op = Op::NewIterator;
                    else if (type == "SizeOptIListSelectIterator`2" || type == "SizeOptIListWhereIterator`1")
                        edge.op = Op::NewSmallIterator;
                } else if (method.parameter_count == 3 &&
                           (type == "ArrayWhereSelectIterator`2" || type == "ListWhereSelectIterator`2" ||
                            type == "IEnumerableWhereSelectIterator`2"))
                    edge.op = Op::NewIterator;
            } else if (type == "Iterator`1" && !method.parameter_count) {
                if (method.name == ".ctor" && ins.op == 0x28) edge.op = Op::ProjectedCall;
                if (method.name == "Dispose") {
                    const auto receiver = projection_type(linq, node.fn.owner);
                    const bool wrapper = projection_wrapper(receiver);
                    if (ins.op == 0x6f) {
                        if (wrapper) edge.method = &iterator_target(linq, method, receiver);
                        edge.op = Op::ProjectedCall;
                    } else if (wrapper && caller.name == "Dispose" && ins.op == 0x28) {
                        // call (not callvirt) from the override targets the base body.
                        edge.op = Op::ProjectedCall;
                    }
                }
            }
            if (edge.op == Op::None) throw ParseError{5, at, "invalid iterator target"};
            edge.local = &build_projection(linq, *edge.method, depth + 1);
            return;
        }
    }
    const auto binding = metadata::resolve_method_identity(source, member, target, catalog, scope);
    const auto& method = core.image.methods.at((binding.method_token & 0xffffffu) - 1);
    if (binding.target_mvid != core.image.mvid || binding.declaring_module != catalog.find(core.pe, core.tables) ||
        method.token != binding.method_token || (method.flags & 7u) != 6u)
        throw ParseError{5, at, "incorrect iterator service target"};
    edge.method = &method;
    const auto& owner = method.type;
    if (owner == "System.Func`2" && method.name == ".ctor" && ins.op == 0x73 &&
        caller.type == "System.Linq.Utilities" && method.calling_convention == 0x20 && method.parameter_count == 2)
        edge.op = Op::BindClosure;
    else if (owner == "System.Environment" && method.name == "get_CurrentManagedThreadId") edge.op = Op::ThreadId;
    else if (owner == "System.AppContext" && method.name == "TryGetSwitch") edge.op = Op::LookupSwitch;
    else if ((owner == "System.Object" && method.name == ".ctor" && ins.op == 0x28) ||
             (owner == "System.Array" && method.name == "Empty" && ins.operand >> 24 == 43)) {
        edge.op = Op::ProjectedCall;
        edge.local = &build_projection(core, method, depth + 1);
    } else if ((owner == "System.Collections.Generic.List`1" && method.name == "GetEnumerator" &&
                ins.op == 0x6f && method.flags == 0x86) ||
               (owner == "System.Collections.Generic.List`1+Enumerator" && ins.op == 0x28 &&
                ((method.name == "MoveNext" && method.flags == 0x1e6) ||
                 (method.name == "get_Current" && method.flags == 0x9e6)))) {
        if (method.parameter_count || method.calling_convention != 0x20 || caller.name != "MoveNext")
            throw ParseError{5, at, "wrong list enumerator slot"};
        edge.op = Op::ListCall;
        edge.local = &build_projection(core, method, depth + 1);
    } else if (owner == "System.Type") edge.op = Op::Unreachable;
    else edge.op = service(method);
}

// Calls reached from the implementation of List<T>.Enumerator. Resolve
// its value-type constructor on the same generic definition, then follow
// the real version-failure helper. Resource lookup and exception allocation
// use the same VM boundary as other managed exceptions.
void LinkedSequence::Graph::list_call(Body& node, size_t index, uint32_t depth) {
    const auto& caller = *node.fn.method;
    const auto& ins = node.fn.code[index];
    const auto at = caller.il_offset + ins.il;
    auto& edge = node.edges[index];
    auto token = ins.operand;
    if (token >> 24 == 10) token = projection_member(core, caller, token, false);
    if (token >> 24 != 6 || !(token & 0xffffffu) || (token & 0xffffffu) > core.image.methods.size())
        throw ParseError{5, at, "invalid list enumerator call"};
    const auto& method = core.image.methods.at((token & 0xffffffu) - 1);
    const auto& owner = method.type;
    const auto& name = method.name;
    const auto matches = [&](uint32_t flags, std::initializer_list<uint8_t> signature) {
        return method.token == token && method.flags == flags && !method.impl_flags && method.rva &&
               method.signature_size == signature.size() &&
               !std::memcmp(core.image.bytes.data() + method.signature_offset, signature.begin(), signature.size());
    };
    edge.method = &method;
    if (ins.op == 0x73 && caller.name == "GetEnumerator" && name == ".ctor" &&
        owner == "System.Collections.Generic.List`1+Enumerator" && method.flags == 0x1883 &&
        method.calling_convention == 0x20 && method.parameter_count == 1 &&
        core.classes.at(core.owners.at(token)).enclosing == node.fn.owner) {
        edge.op = Op::ListConstruct;
    } else if (ins.op == 0x28 && caller.name == "System.Collections.Generic.IEnumerable<T>.GetEnumerator" &&
               owner == "System.Collections.Generic.List`1" && core.owners.at(token) == node.fn.owner &&
               ((name == "get_Count" && matches(0x9e6, {0x20, 0, 8})) ||
                (name == "GetEnumerator" && method.flags == 0x86 && method.calling_convention == 0x20 &&
                 !method.parameter_count))) {
        edge.op = Op::ListCall;
    } else if (ins.op == 0x28 && caller.name == "MoveNext" && owner == "System.ThrowHelper" &&
               name == "ThrowInvalidOperationException_InvalidOperation_EnumFailedVersion" &&
               matches(0x93, {0, 0, 1})) {
        edge.op = Op::ProjectedCall;
    } else if (ins.op == 0x28 && caller.type == "System.ThrowHelper" && owner == "System.SR" &&
               name == "get_InvalidOperation_EnumFailedVersion" && matches(0x893, {0, 0, 14})) {
        edge.op = Op::ProjectedCall;
    } else if (ins.op == 0x28 && caller.type == "System.SR" && owner == "System.SR" &&
               name == "GetResourceString" && matches(0x93, {0, 1, 14, 14})) {
        edge.op = Op::Resource;
        return;
    } else if (ins.op == 0x73 && caller.type == "System.ThrowHelper" && owner == "System.InvalidOperationException" &&
               name == ".ctor" && matches(0x1886, {0x20, 1, 1, 14})) {
        edge.op = Op::NewInvalidOperation;
        return;
    } else throw ParseError{5, at, "unexpected list enumerator call"};
    edge.local = &build_projection(core, method, depth + 1);
}

const Body& LinkedSequence::Graph::build_projection(const Module& module, const Method& method, uint32_t depth) {
    if (depth > 8 || method.il_size > 4096 || method.local_count > 16 || method.max_stack > 16)
        throw ParseError{7, method.il_offset, "iterator body limit"};
    if (!method.rva || !method.il_size || method.has_sections || method.parameter_count > 3 ||
        (method.impl_flags & ~0x0348u))
        throw ParseError{5, method.signature_offset, "unsupported iterator method"};
    const bool combinator = &module == &linq && (projection_display(module, module.owners.at(method.token)) ||
        method.type == "System.Linq.Utilities" ||
        (method.type != "System.Linq.Enumerable" && (method.name == "Select" || method.name == "Where")) ||
        method.type == "System.Linq.Enumerable+IEnumerableWhereSelectIterator`2");
    auto& bodies = &module == &core ? projection_core : combinator ? projection_combinators : nodes;
    for (const auto& prior : bodies) {
        if (prior.fn.method != &method) continue;
        if (prior.complete) return prior;
        throw ParseError{5, method.il_offset, "cyclic iterator dependency"};
    }
    if (bodies.size() >= (&module == &core ? 32u : combinator ? 20u : 32u))
        throw ParseError{7, method.il_offset, "iterator dependency limit"};
    auto& node = bodies.emplace_back();
    auto& fn = node.fn;
    fn.method = &method;
    fn.origin = &module.image;
    fn.owner = module.owners.at(method.token);
    decode(module, fn);
    cost += method.il_size;
    node.edges.resize(fn.code.size());
    const auto scope = metadata::method_definition_scope(module.tables, method.token);
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = node.edges[i];
        const auto at = method.il_offset + ins.il;
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            throw ParseError{5, at, "unsupported iterator prefix"};
        switch (ins.op) {
        case 0xfe06:
            if (&module != &linq || method.type != "System.Linq.Utilities")
                throw ParseError{5, at, "unexpected function reference"};
            projection_call(node, i, depth);
            if (edge.op != Op::FunctionTarget) throw ParseError{5, at, "invalid projection target"};
            break;
        case 0x28: case 0x6f: case 0x73:
            if (&module == &core) list_call(node, i, depth);
            else projection_call(node, i, depth);
            break;
        case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x80:
            projection_field(module, node, i, depth);
            break;
        case 0x75: {
            const auto spec = metadata::read_type_spec(module.pe, module.tables, ins.operand, scope);
            const auto& parts = spec.type.children;
            if (parts.empty() || parts.back().kind != E::MethodVar || parts.back().variable != 0)
                throw ParseError{5, at, "incorrect projection input test"};
            if (spec.type.kind == E::SzArray && parts.size() == 1) edge.op = Op::ArraySource;
            else if (spec.type.kind == E::GenericInst && parts.size() == 2 && parts[0].kind == E::Class) {
                const auto token = parts[0].type_token;
                if (named(token, "System.Collections.Generic.IList`1")) edge.op = Op::ListInterface;
                else if (named(token, "System.Collections.Generic.List`1")) edge.op = Op::ConcreteList;
                else if (token >> 24 == 2 && projection_type(module, token) == "Iterator`1")
                    edge.op = Op::IteratorInput;
            }
            if (edge.op == Op::None) throw ParseError{5, at, "unsupported iterator input type"};
            break;
        }
        case 0x8c: {
            const auto spec = metadata::read_type_spec(module.pe, module.tables, ins.operand, scope);
            const auto& parts = spec.type.children;
            if (&module != &core || method.name != "System.Collections.Generic.IEnumerable<T>.GetEnumerator" ||
                spec.type.kind != E::GenericInst || parts.size() != 2 || parts[0].kind != E::ValueType ||
                parts[0].type_token != nested_iterator(core, fn.owner, "Enumerator") ||
                parts[1].kind != E::Var || parts[1].variable != 0)
                throw ParseError{5, at, "wrong list cursor box"};
            edge.op = Op::BoxList;
            break;
        }
        case 0x8d: case 0xa3: case 0xfe15: {
            const auto spec = metadata::read_type_spec(module.pe, module.tables, ins.operand, scope);
            if (spec.type.kind != E::Var || spec.type.variable != 0 ||
                (ins.op == 0x8d && &module != &core) || (ins.op != 0x8d && &module == &core &&
                 method.type != "System.Collections.Generic.List`1+Enumerator"))
                throw ParseError{5, at, "wrong iterator element type"};
            break;
        }
        case 0x14:
            if (method.name != "Dispose" || !projection_wrapper(projection_type(module, fn.owner)))
                throw ParseError{5, at, "unexpected iterator null"};
            break;
        case 0x72:
            edge.literal = metadata::UserStringHeap(module.pe).read(ins.operand, at + 1, 256);
            break;
        case 0x7a:
            if (&module != &core || method.type != "System.ThrowHelper")
                throw ParseError{5, at, "unexpected projection throw"};
            break;
        case 0xd0: edge.op = Op::Unreachable; break;
        case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b:
        case 0x0c: case 0x0d: case 0x11: case 0x12: case 0x13: case 0x15: case 0x16: case 0x17: case 0x18:
        case 0x1f: case 0x25: case 0x2a: case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x34: case 0x37: case 0x58:
        case 0x59: case 0x69: case 0x8e: break;
        default: throw ParseError{5, at, "unsupported iterator instruction"};
        }
    }
    node.complete = true;
    return node;
}
