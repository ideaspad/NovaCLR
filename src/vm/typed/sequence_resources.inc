// The approved LINQ implementation uses its own SR, distinct from CoreLib.
// Read its switch and manager via the same field tokens the IL references.
void LinkedSequence::Graph::bind_resource_field(Body& node, size_t index, uint32_t depth) {
    const auto& instruction = node.fn.code[index];
    const auto& method = *node.fn.method;
    const auto at = method.il_offset + instruction.il;
    const auto field = instruction.operand;
    const auto row = field & 0xffffffu;
    const auto owner = linq.owners.at(method.token);
    if (field >> 24 != 4 || !row || row > linq.tables.count(4) || linq.owners.at(field) != owner ||
        !(linq.tables.get(4, row, 0) & 0x10u))
        throw ParseError{5, at, "invalid resource field"};
    const auto name = linq.tables.string(linq.tables.get(4, row, 1));
    const auto type = source.read_field(field).type;
    auto& edge = node.edges[index];
    if (name == "s_usingResourceKeys" && type.kind == E::Boolean) {
        if (instruction.op == 0x7e) {
            if (method.name != "UsingResourceKeys") throw ParseError{5, at, "unexpected resource switch read"};
            edge.method = &projection_method(linq, owner, ".cctor");
            edge.local = &build(*edge.method, {}, depth + 1);
        } else if (method.name != ".cctor") {
            throw ParseError{5, at, "unexpected resource switch write"};
        }
        edge.op = Operation::ResourceKeys;
    } else if (name == "s_resourceManager" && method.name == "get_ResourceManager" && type.kind == E::Class &&
               named(type.type_token, "System.Resources.ResourceManager")) {
        edge.op = Operation::ResourceManager;
    } else throw ParseError{5, at, "unsupported resource field"};
    resource_statics = true;
}
