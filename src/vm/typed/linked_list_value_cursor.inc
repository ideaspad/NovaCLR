// Concrete List<Int32>.Enumerator sites and LINQ projections share the
// same member decoder, value fields, exception graph and IL interpreter.
LinkedSequence::Graph::Graph(const Module& library, uint32_t owner, const metadata::AssemblyCatalog& registry)
    : linq(library), core(library), catalog(registry), source(core.pe, core.tables),
      target(core.pe, core.tables), strings(core.pe), value_cursor(true) {
    if (!verified_core() || !linked_list_reader(core, projection_method(core, owner, "get_Count"))) {
        throw ParseError{5, 0, "unverified list cursor implementation"};
    }
    const auto enumerator = nested_iterator(core, owner, "Enumerator");
    const auto& descriptor = core.classes.at(enumerator);
    const auto& t = core.tables;
    const auto row = enumerator & 0xffffffu;
    if (descriptor.attributes != 0x10010au || descriptor.initializer || descriptor.base >> 24 != 2 ||
        projection_type(core, descriptor.base) != "ValueType" ||
        t.string(t.get(2, descriptor.base & 0xffffffu, 2)) != "System" ||
        !t.string(t.get(2, row, 2)).empty() || target.type_arity(enumerator) != 1 ||
        target.type_arity(owner) != 1) {
        throw ParseError{5, 0, "invalid list cursor owner"};
    }
    TypeNode integer;
    integer.kind = E::I4;
    metadata::validate_generic_constraints(core.pe, t, owner, {integer});
    metadata::validate_generic_constraints(core.pe, t, enumerator, {integer});
    const auto instance = [](const TypeNode& node, E representation, uint32_t definition) {
        return node.kind == E::GenericInst && node.children.size() == 2 &&
               node.children[0].kind == representation && node.children[0].type_token == definition &&
               node.children[1].kind == E::Var && node.children[1].variable == 0;
    };
    // These are logical field identities. No application or CLR object
    // layout and no pointer into a growable list is retained by a cursor.
    constexpr std::array<std::string_view, 4> names{"_list", "_version", "_index", "_current"};
    const auto first = t.get(2, row, 4);
    const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    if (end < first || end - first != names.size()) throw ParseError{5, 0, "wrong list cursor field count"};
    for (auto i = first; i < end; ++i) {
        const auto column = i - first;
        const auto token = 0x04000000u | i;
        const auto field = target.read_field(token);
        if (core.owners.at(token) != enumerator || t.string(t.get(4, i, 1)) != names[column] ||
            t.get(4, i, 0) != (column < 2 ? 0x21u : 1u) ||
            (column == 0 ? !instance(field.type, E::Class, owner) :
             column == 3 ? field.type.kind != E::Var || field.type.variable : field.type.kind != E::I4)) {
            throw ParseError{5, field.type.file_offset, "wrong list cursor field"};
        }
    }
    const auto& open = projection_method(core, owner, "GetEnumerator");
    const auto& ctor = projection_method(core, enumerator, ".ctor");
    const auto factory = target.read(open.token);
    const auto construct = target.read(ctor.token);
    if (open.flags != 0x86 || open.parameter_count || open.calling_convention != 0x20 ||
        factory.generic_arity || factory.signature.children.size() != 1 ||
        !instance(factory.signature.children[0], E::ValueType, enumerator) ||
        ctor.flags != 0x1883 || ctor.parameter_count != 1 || ctor.calling_convention != 0x20 ||
        construct.generic_arity || construct.signature.children.size() != 2 ||
        construct.signature.children[0].kind != E::Void ||
        !instance(construct.signature.children[1], E::Class, owner)) {
        throw ParseError{5, open.signature_offset, "wrong list cursor factory"};
    }
    direct.open = &build_projection(core, open, 1);
    bind_list_slots(owner);
}

const Body& LinkedSequence::Graph::cursor_body(uint32_t operation) const {
    switch (static_cast<ListOp>(operation)) {
    case ListOp::GetEnumerator: return *direct.open;
    case ListOp::MoveNext: return *direct.move;
    case ListOp::Current: return *direct.current;
    case ListOp::Dispose: return *direct.dispose;
    default: throw ParseError{3, 0, "invalid list cursor operation"};
    }
}

LinkedListCursor::LinkedListCursor(const Module& core, uint32_t owner, const metadata::AssemblyCatalog& catalog)
    : graph_(std::make_shared<LinkedSequence::Graph>(core, owner, catalog)) {}

bool LinkedListCursor::accepts(const Call& call) {
    if (call.builtin != Builtin::IntList || call.specialization || !call.signature.instance ||
        !call.signature.parameters.empty()) return false;
    const auto op = static_cast<ListOp>(call.id);
    constexpr Type cursor{Kind::IntListEnumerator};
    if (op == ListOp::GetEnumerator) return call.owner == Type{Kind::IntList} && call.signature.result == cursor;
    if (call.owner != cursor) return false;
    if (op == ListOp::Dispose) return call.signature.result == Type{};
    return (op == ListOp::MoveNext || op == ListOp::Current) && call.signature.result == Type{Kind::I32};
}

const Method& LinkedListCursor::entry(uint32_t operation) const {
    return *graph_->cursor_body(operation).fn.method;
}

const Image& LinkedListCursor::image() const noexcept { return graph_->core.image; }
size_t LinkedListCursor::bytes() const noexcept { return graph_->cost; }
