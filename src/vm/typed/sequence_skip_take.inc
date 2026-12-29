// Included in linked_sequence.cpp. Closed Int32 Enumerable.Skip<T> and
// Enumerable.Take<T> binding, including IsEmptyArray, Enumerable.Empty,
// SpeedOptimizedSkipIterator, SpeedOptimizedTakeIterator, RangeIterator,
// RepeatIterator, IListSkipTakeIterator, IEnumerableSkipTakeIterator,
// ArraySelectIterator, ListSelectIterator, and IListSkipTakeSelectIterator.

struct LinkedSequence::Graph::SlicePlan {
    std::deque<Body> linq_bodies;
    std::deque<Body> core_bodies;
    const Body* is_empty_array = nullptr;
    const Body* empty_enumerable = nullptr;
    const Body* speed_helper = nullptr;
    const Body* list_ctor = nullptr;
    const Body* list_clone = nullptr;
    const Body* list_move = nullptr;
    const Body* enum_ctor = nullptr;
    const Body* enum_clone = nullptr;
    const Body* enum_dispose = nullptr;
    const Body* enum_move = nullptr;
    const Body* select_ctor = nullptr;
    const Body* select_clone = nullptr;
    const Body* select_move = nullptr;
    const Body* range_ctor = nullptr;
    const Body* repeat_ctor = nullptr;
    const Body* base_override = nullptr;
    const Method* iter_slot = nullptr;
    std::map<uint32_t, Edge> overrides;
};

const Body& LinkedSequence::Graph::build_slice_body(const Method& method, uint32_t depth) {
    auto& plan = *slice_plan;
    if (depth > 8 || method.il_size > 1024 || method.local_count > 16 || method.max_stack > 16)
        throw ParseError{7, method.il_offset, "slice body limit"};
    for (const auto& prior : plan.linq_bodies) {
        if (prior.fn.method == &method) {
            if (prior.complete) return prior;
            throw ParseError{5, method.il_offset, "cyclic slice dependency"};
        }
    }
    if (plan.linq_bodies.size() >= 64) throw ParseError{7, method.il_offset, "slice dependency limit"};
    if (!method.rva || !method.il_size || method.has_sections || (method.impl_flags & ~0x0348u))
        throw ParseError{5, method.signature_offset, "unsupported slice method"};

    auto& node = plan.linq_bodies.emplace_back();
    auto& fn = node.fn;
    fn.origin = &linq.image;
    fn.owner = linq.owners.at(method.token);
    fn.method = &method;
    const auto owner_name = projection_type(linq, fn.owner);
    const auto enumerable = linq.owners.at(nodes.front().fn.method->token);
    const auto iter_type = nested_iterator(linq, enumerable, "Iterator`1");
    const auto scope = source.method_scope(method.token);
    if (scope.type_arity) node.arguments.declaring.assign(scope.type_arity, tag());
    if (scope.method_arity) node.arguments.method.assign(scope.method_arity, tag());
    decode(linq, fn);
    node.edges.resize(fn.code.size());

    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = node.edges[i];
        const auto at = method.il_offset + ins.il;
        const auto reject = [&] { throw ParseError{5, at, "invalid slice IL"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation ||
            (ins.constraint && ins.op != 0x28)) reject();
        switch (ins.op) {
        case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07: case 0x08: case 0x09:
        case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x0e: case 0x10: case 0x14: case 0x15: case 0x16:
        case 0x17: case 0x18: case 0x19: case 0x1c: case 0x1f: case 0x20: case 0x25: case 0x26:
        case 0x2a: case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x30: case 0x31:
        case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: case 0x58: case 0x59:
        case 0x69: case 0x8e: case 0xfe01: break;
        case 0x75: {
            const auto tspec = metadata::read_type_spec(linq.pe, linq.tables, ins.operand, scope);
            const auto& parts = tspec.type.children;
            if (tspec.type.kind == E::SzArray && parts.size() == 1 && parts[0].kind == E::MethodVar &&
                !parts[0].variable) {
                edge.op = Op::ArraySource;
            } else if (tspec.type.kind == E::GenericInst && parts.size() == 2 && parts[0].kind == E::Class &&
                       parts[1].kind == E::MethodVar && !parts[1].variable) {
                if (parts[0].type_token == iter_type) edge.op = Op::SliceIterator;
                else if (named(parts[0].type_token, "System.Collections.Generic.IList`1")) edge.op = Op::SliceList;
                else reject();
            } else reject();
            edge.tag = ins.operand;
            break;
        }
        case 0x7b: case 0x7d: {
            const auto field = projection_member(linq, method, ins.operand, true);
            const auto fowner = linq.owners.at(field);
            const auto fname = linq.tables.string(linq.tables.get(4, field & 0xffffffu, 1));
            if (fowner == iter_type) {
                if (fname == "_state") edge.op = Op::IteratorState;
                else if (fname == "_current") {
                    edge.op = owner_name == "RepeatIterator`1" ? Op::FirstField : Op::IteratorCurrent;
                } else reject();
            } else if (fowner == fn.owner) {
                if (fname == "_source") edge.op = Op::IteratorSource;
                else if (fname == "_selector") edge.op = Op::IteratorSelector;
                else if (fname == "_enumerator") edge.op = Op::IteratorCursor;
                else if (fname == "_minIndexInclusive") edge.op = Op::SkipTakeMin;
                else if (fname == "_maxIndexInclusive") edge.op = Op::SkipTakeMax;
                else if (fname == "_start") edge.op = Op::FirstField;
                else if (fname == "_endExclusive" || fname == "_count") edge.op = Op::LimitField;
                else reject();
            } else reject();
            break;
        }
        case 0x28: case 0x6f: case 0x73: {
            if (ins.constraint) {
                bind(node, i, depth + 1);
                if (edge.op != Op::Scalar && edge.op != Op::Truncate) reject();
                break;
            }
            if (ins.operand >> 24 == 6) {
                const auto& callee = linq.image.methods.at((ins.operand & 0xffffffu) - 1);
                if (callee.name == "ThrowArgumentNullException") {
                    edge.op = Op::Local;
                    edge.method = &callee;
                    edge.local = &build(callee, {}, depth + 1);
                    break;
                }
                reject();
            }
            if (ins.operand >> 24 == 43) {
                const auto spec = metadata::read_method_spec(linq.pe, linq.tables, ins.operand, scope);
                if (spec.method_token >> 24 == 6) {
                    const auto& callee = linq.image.methods.at((spec.method_token & 0xffffffu) - 1);
                    if (callee.type == "System.Linq.Enumerable" &&
                        (callee.name == "IsEmptyArray" || callee.name == "Empty" ||
                         callee.name == "SpeedOptimizedSkipIterator" || callee.name == "SpeedOptimizedTakeIterator")) {
                        edge.op = Op::Local;
                        edge.method = &callee;
                        edge.local = &build_slice_body(callee, depth + 1);
                        if (callee.name == "IsEmptyArray") plan.is_empty_array = edge.local;
                        else if (callee.name == "Empty") plan.empty_enumerable = edge.local;
                        else plan.speed_helper = edge.local;
                        break;
                    }
                    reject();
                }
                // CoreLib Array.Empty<T>
                const auto binding = metadata::resolve_method_identity(source, spec.method_token, target, catalog, scope);
                if (binding.target_mvid != core.image.mvid) reject();
                const auto& callee = core.image.methods.at((binding.method_token & 0xffffffu) - 1);
                if (callee.type == "System.Array" && callee.name == "Empty") {
                    edge.op = Op::ProjectedCall;
                    edge.method = &callee;
                    edge.local = &build_projection(core, callee, depth + 1);
                    break;
                }
                reject();
            }
            if (ins.operand >> 24 != 10) reject();
            const auto parent = linq.tables.get(10, ins.operand & 0xffffffu, 0);
            if ((parent & 7u) == 4) {
                const auto tspec = metadata::read_type_spec(linq.pe, linq.tables, 0x1b000000u | (parent >> 3), scope);
                const auto& parts = tspec.type.children;
                if (tspec.type.kind == E::GenericInst && !parts.empty() && parts[0].kind == E::Class &&
                    parts[0].type_token >> 24 == 2) {
                    const auto target_owner = parts[0].type_token;
                    const auto target_name = projection_type(linq, target_owner);
                    const auto tok = projection_member(linq, method, ins.operand, false);
                    const auto& callee = linq.image.methods.at((tok & 0xffffffu) - 1);
                    edge.method = &callee;
                    if (target_owner == iter_type && ins.op == 0x6f &&
                        (callee.name == "Skip" || callee.name == "Take")) {
                        bind_slice_overrides(callee, edge, depth);
                        break;
                    }
                    if (target_owner == iter_type && callee.name == ".ctor" && ins.op == 0x28) {
                        edge.op = Op::ProjectedCall;
                        edge.local = &build_projection(linq, callee, depth + 1);
                        break;
                    }
                    if (target_owner == iter_type && callee.name == "Dispose") {
                        if (ins.op == 0x6f && owner_name == "IEnumerableSkipTakeIterator`1") {
                            edge.method = &projection_method(linq, fn.owner, "Dispose");
                            edge.op = Op::SkipTakeHelper;
                            edge.local = &build_slice_body(*edge.method, depth + 1);
                        } else {
                            edge.op = Op::ProjectedCall;
                            edge.local = &build_projection(linq, callee, depth + 1);
                        }
                        break;
                    }
                    if (ins.op == 0x73 && callee.name == ".ctor") {
                        if (target_name == "IListSkipTakeIterator`1" ||
                            target_name == "IListSkipTakeSelectIterator`2") {
                            edge.op = Op::NewSkipTakeList;
                            edge.local = &build_slice_body(callee, depth + 1);
                            if (target_name == "IListSkipTakeIterator`1") plan.list_ctor = edge.local;
                            else plan.select_ctor = edge.local;
                            break;
                        }
                        if (target_name == "IEnumerableSkipTakeIterator`1") {
                            edge.op = Op::NewSkipTakeEnum;
                            edge.local = &build_slice_body(callee, depth + 1);
                            plan.enum_ctor = edge.local;
                            break;
                        }
                        if (target_name == "RangeIterator`1") {
                            edge.op = Op::NewRange;
                            edge.local = &build_slice_body(callee, depth + 1);
                            plan.range_ctor = edge.local;
                            break;
                        }
                        if (target_name == "RepeatIterator`1") {
                            edge.op = Op::NewRepeat;
                            edge.local = &build_slice_body(callee, depth + 1);
                            plan.repeat_ctor = edge.local;
                            break;
                        }
                        reject();
                    }
                    if (target_owner == fn.owner && ins.op == 0x28) {
                        if (owner_name == "RangeIterator`1" && callee.name == "get_Count") {
                            edge.op = Op::IndexedCall;
                            edge.local = &partition_body(callee, false);
                            break;
                        }
                        edge.op = Op::SkipTakeHelper;
                        edge.local = &build_slice_body(callee, depth + 1);
                        break;
                    }
                    reject();
                }
            }
            const auto binding = metadata::resolve_method_identity(source, ins.operand, target, catalog, scope);
            if (binding.target_mvid != core.image.mvid || binding.declaring_module != catalog.find(core.pe, core.tables))
                reject();
            const auto& callee = core.image.methods.at((binding.method_token & 0xffffffu) - 1);
            edge.method = &callee;
            if (callee.type == "System.Collections.Generic.ICollection`1" ||
                callee.type == "System.Collections.Generic.IList`1") {
                bind_index(node, i);
            } else {
                edge.op = service(callee);
            }
            break;
        }
        default: reject();
        }
    }
    node.complete = true;
    cost += method.il_size;
    return node;
}

void LinkedSequence::Graph::bind_slice_overrides(const Method& slot, Edge& edge, uint32_t depth) {
    auto& plan = *slice_plan;
    const auto enumerable = linq.owners.at(nodes.front().fn.method->token);
    plan.iter_slot = &slot;
    plan.base_override = &build_slice_body(slot, depth + 1);
    const auto attach = [&](std::string_view type_name, bool has_override) {
        const auto rec = nested_iterator(linq, enumerable, type_name);
        auto& entry = plan.overrides[rec];
        if (!has_override) {
            entry.method = &slot;
            entry.op = Op::SliceOverride;
            entry.local = plan.base_override;
            return;
        }
        const auto& impl = projection_method(linq, rec, slot.name);
        entry.method = &impl;
        entry.op = Op::SliceOverride;
        entry.local = &build_slice_body(impl, depth + 1);
    };
    attach("RangeIterator`1", true);
    attach("RepeatIterator`1", true);
    attach("IListSkipTakeIterator`1", true);
    attach("IEnumerableSkipTakeIterator`1", true);
    attach("IListSkipTakeSelectIterator`2", true);
    attach("ArraySelectIterator`2", true);
    attach("ListSelectIterator`2", true);
    attach("ArrayWhereIterator`1", false);
    attach("ListWhereIterator`1", false);
    attach("IEnumerableWhereIterator`1", false);
    attach("ArrayWhereSelectIterator`2", false);
    attach("ListWhereSelectIterator`2", false);
    attach("IEnumerableWhereSelectIterator`2", false);
    attach("SizeOptIListWhereIterator`1", false);
    attach("SizeOptIListSelectIterator`2", false);
    edge.op = Op::SliceDispatch;
    edge.method = &slot;
}

void LinkedSequence::Graph::bind_slice(const Method& method, bool skip) {
    projects = true;
    skip_op = skip;
    take_op = !skip;
    slice_plan = std::make_unique<SlicePlan>();
    auto& plan = *slice_plan;
    // Build root Enumerable.Skip / Enumerable.Take into nodes.front()!
    if (!linked_static_body(method) || method.parameter_count != 2 || method.il_size > 256 || method.has_sections)
        throw ParseError{5, method.signature_offset, "invalid Enumerable Skip/Take"};
    auto& root = nodes.emplace_back();
    root.fn.origin = &linq.image;
    root.fn.owner = linq.owners.at(method.token);
    root.fn.method = &method;
    root.arguments.method = {tag()};
    decode(linq, root.fn);
    root.edges.resize(root.fn.code.size());
    const auto enumerable = root.fn.owner;
    const auto iter_type = nested_iterator(linq, enumerable, "Iterator`1");
    const auto scope = source.method_scope(method.token);

    for (size_t i = 0; i < root.fn.code.size(); ++i) {
        const auto& ins = root.fn.code[i];
        auto& edge = root.edges[i];
        const auto at = method.il_offset + ins.il;
        const auto reject = [&] { throw ParseError{5, at, "invalid Enumerable Skip/Take root IL"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            reject();
        switch (ins.op) {
        case 0x02: case 0x03: case 0x06: case 0x07: case 0x0a: case 0x0b: case 0x10:
        case 0x16: case 0x1f: case 0x25: case 0x26: case 0x2a: case 0x2b: case 0x2c: case 0x2d:
        case 0x30: case 0x31: break;
        case 0x75: {
            const auto tspec = metadata::read_type_spec(linq.pe, linq.tables, ins.operand, scope);
            const auto& parts = tspec.type.children;
            if (tspec.type.kind != E::GenericInst || parts.size() != 2 || parts[0].kind != E::Class ||
                parts[0].type_token != iter_type || parts[1].kind != E::MethodVar || parts[1].variable)
                reject();
            edge.op = Op::SliceIterator;
            edge.tag = ins.operand;
            break;
        }
        case 0x28: case 0x6f: {
            if (ins.operand >> 24 == 6) {
                const auto& callee = linq.image.methods.at((ins.operand & 0xffffffu) - 1);
                if (callee.name != "ThrowArgumentNullException") reject();
                edge.op = Op::Local;
                edge.method = &callee;
                edge.local = &build(callee, {}, 2);
            } else if (ins.operand >> 24 == 43) {
                const auto spec = metadata::read_method_spec(linq.pe, linq.tables, ins.operand, scope);
                if (spec.method_token >> 24 == 6) {
                    const auto& callee = linq.image.methods.at((spec.method_token & 0xffffffu) - 1);
                    edge.op = Op::Local;
                    edge.method = &callee;
                    edge.local = &build_slice_body(callee, 2);
                    if (callee.name == "IsEmptyArray") plan.is_empty_array = edge.local;
                    else if (callee.name == "Empty") plan.empty_enumerable = edge.local;
                    else plan.speed_helper = edge.local;
                } else {
                    const auto binding = metadata::resolve_method_identity(
                        source, spec.method_token, target, catalog, scope);
                    if (binding.target_mvid != core.image.mvid) reject();
                    const auto& callee = core.image.methods.at((binding.method_token & 0xffffffu) - 1);
                    if (callee.type != "System.Array" || callee.name != "Empty") reject();
                    edge.op = Op::ProjectedCall;
                    edge.method = &callee;
                    edge.local = &build_projection(core, callee, 2);
                }
            } else if (ins.operand >> 24 == 10 && ins.op == 0x6f) {
                const auto tok = projection_member(linq, method, ins.operand, false);
                const auto& slot = linq.image.methods.at((tok & 0xffffffu) - 1);
                if (linq.owners.at(tok) != iter_type || slot.name != method.name) reject();
                bind_slice_overrides(slot, edge, 2);
            } else reject();
            break;
        }
        default: reject();
        }
    }
    root.complete = true;
    cost += method.il_size;

    // Bind Iterator<T> common slots and Clone/MoveNext/Dispose for the 3 Skip/Take iterator types.
    const auto base_slot = [&](std::string_view name) -> const Body* {
        const auto& m = projection_method(linq, iter_type, name);
        return &build_projection(linq, m, 2);
    };
    iterator.open = base_slot("GetEnumerator");
    iterator.current = base_slot("get_Current");
    iterator.dispose = base_slot("Dispose");

    const auto list_type = nested_iterator(linq, enumerable, "IListSkipTakeIterator`1");
    const auto enum_type = nested_iterator(linq, enumerable, "IEnumerableSkipTakeIterator`1");
    const auto select_type = nested_iterator(linq, enumerable, "IListSkipTakeSelectIterator`2");
    plan.list_clone = &build_slice_body(projection_method(linq, list_type, "Clone"), 2);
    plan.list_move = &build_slice_body(projection_method(linq, list_type, "MoveNext"), 2);
    plan.enum_clone = &build_slice_body(projection_method(linq, enum_type, "Clone"), 2);
    plan.enum_move = &build_slice_body(projection_method(linq, enum_type, "MoveNext"), 2);
    plan.enum_dispose = &build_slice_body(projection_method(linq, enum_type, "Dispose"), 2);
    plan.select_clone = &build_slice_body(projection_method(linq, select_type, "Clone"), 2);
    plan.select_move = &build_slice_body(projection_method(linq, select_type, "MoveNext"), 2);
    if (!plan.is_empty_array || !plan.speed_helper || !plan.iter_slot)
        throw ParseError{5, method.il_offset, "incomplete Skip/Take graph"};
}
