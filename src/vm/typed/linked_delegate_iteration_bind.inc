// Included in novaclr::vm by managed_calls.cpp. The value carried by the
// caller is closed, while every CoreLib MemberRef still uses the original
// VAR or MVAR of its enclosing body. Check both sides before publication.
namespace {
namespace delegate_iteration_binding {
using Graph = typed::LinkedDelegateIteration;
using pair_binding::Pattern;
using pair_binding::require;
using pair_binding::mask;
using typed::Type;
using typed::Kind;

struct Binder : pair_binding::Definitions {
    Graph& graph;
    const metadata::AssemblyCatalog& catalog;

    uint32_t definition(std::string_view name) const {
        const auto result = catalog.resolve(core_identity, name);
        require(result.module == core.index, "wrong invocation list definition image");
        return 0x02000000u | result.type_rid;
    }

    uint32_t nested(uint32_t outer) const {
        uint32_t token = 0;
        for (uint32_t i = 1; i <= tables.count(41); ++i) {
            if (tables.get(41, i, 1) != (outer & mask)) continue;
            const auto rid = tables.get(41, i, 0);
            if (tables.string(tables.get(2, rid, 1)) != "InvocationListEnumerator`1") continue;
            require(!token && tables.string(tables.get(2, rid, 2)).empty() &&
                    tables.get(2, rid, 0) == 0x10010a &&
                    tables.get(2, rid, 3) == ((definition("System.ValueType") & mask) << 2),
                    "invalid nested invocation list type");
            token = 0x02000000u | rid;
        }
        require(token != 0, "missing nested invocation list type");
        return token;
    }

    void constrained(uint32_t owner, uint32_t base) const {
        const auto key = ((owner & mask) << 1) | (owner >> 24 == 6 ? 1u : 0u);
        uint32_t parameter = 0;
        for (uint32_t i = 1; i <= tables.count(42); ++i) {
            if (tables.get(42, i, 2) != key) continue;
            require(!parameter && !tables.get(42, i, 0) && !tables.get(42, i, 1),
                    "invalid invocation list generic parameter");
            parameter = i;
        }
        require(parameter != 0, "missing invocation list generic parameter");
        bool found = false;
        for (uint32_t i = 1; i <= tables.count(44); ++i) {
            if (tables.get(44, i, 0) != parameter) continue;
            require(!found && tables.get(44, i, 1) == ((base & mask) << 2),
                    "wrong invocation list constraint");
            found = true;
        }
        require(found, "missing invocation list constraint");
    }

    const std::vector<typed::Instruction>& body(Graph::Part part, const Method& method,
            typed::Signature signature, uint32_t peak, std::initializer_list<uint32_t> ops,
            const Pattern& locals = {}) {
        require(!method.has_sections && method.il_size && method.il_size <= 128 && !core.needs_init(method) &&
                method.max_stack >= peak && method.max_stack <= 8, "invalid invocation list body bounds");
        auto& fn = graph.bodies.at(part);
        if (locals.empty()) {
            require(!method.local_count && !method.local_signature, "unexpected invocation list locals");
        } else {
            const auto rid = method.local_signature & mask;
            require(method.local_count == locals.at(1) && method.local_signature >> 24 == 17 &&
                    rid && rid <= tables.count(17) && match(tables.blob(tables.get(17, rid, 0)), locals),
                    "invalid invocation list locals");
            if (part == Graph::Move) fn.locals = {{Kind::I32}, {Kind::Delegate, graph.delegate_type}};
            else fn.locals = {{Kind::ObjectArray}};
        }
        fn.method = &method;
        fn.origin = &core.image;
        fn.owner = core.view().owners.at(method.token);
        fn.signature = std::move(signature);
        if (part == Graph::Factory) fn.method_arguments = {{Kind::Delegate, graph.delegate_type}};
        else if (part != Graph::GetAt && part != Graph::Equal)
            fn.declaring_arguments = {{Kind::Delegate, graph.delegate_type}};
        typed::decode(core.view(), fn);
        require(fn.code.size() == ops.size(), "unsupported invocation list body");
        size_t pc = 0;
        for (const auto op : ops) {
            const auto& ins = fn.code[pc++];
            require(ins.op == op && !ins.constraint && !ins.tail && !ins.read_only &&
                    !ins.is_volatile && !ins.alignment, "unsupported invocation list opcode");
        }
        graph.bytes += method.il_size;
        return fn.code;
    }

    void type_operand(uint32_t token, const Pattern& pattern) const {
        require(token >> 24 == 27 && spec(token & mask, pattern), "invalid invocation list type operand");
    }

    void as_reference(uint32_t token, const Pattern& arguments) const {
        const auto rid = token & mask;
        require(token >> 24 == 43 && rid && rid <= tables.count(43) &&
                tables.get(43, rid, 0) == ((graph.as->token & mask) << 1) &&
                match(tables.blob(tables.get(43, rid, 1)), arguments), "invalid invocation list Unsafe.As");
    }

    void bind(uint32_t delegate) {
        const auto multicast = definition("System.MulticastDelegate");
        const auto object = definition("System.Object");
        const auto iterator = nested(delegate);
        const Type closed{Kind::Delegate, graph.delegate_type};
        const Type iter{Kind::DelegateEnumerator, graph.delegate_type};
        const auto& factory = method(delegate, "EnumerateInvocationList",
            {0x10,1,1,0x15,0x11,iterator,1,0x1e,0,0x1e,0}, 0x96);
        constrained(iterator, delegate);
        constrained(factory.token, delegate);
        graph.as = &method(definition("System.Runtime.CompilerServices.Unsafe"), "As",
                           {0x10,1,1,0x1e,0,0x1c}, 0x96, 0x100);
        const Pattern constructor{0x20,1,1,0x12,multicast};
        const auto& create = body(Graph::Factory, factory, {iter, {closed}, false}, 1,
                                  {2,0x8c,0x28,0x73,0x2a});
        type_operand(create[1].operand, {0x1e,0});
        as_reference(create[2].operand, {0x0a,1,0x12,multicast});
        member(create[3].operand, {0x15,0x11,iterator,1,0x1e,0}, ".ctor", constructor);

        const auto& init = body(Graph::Construct, method(iterator, ".ctor", constructor, 0x1883),
            {{Kind::Void}, {{Kind::Delegate}}, true}, 2, {2,0x7c,0xfe15,2,3,0x7d,2,0x15,0x7d,0x2a});
        type_operand(init[2].operand, {0x13,0});
        const Pattern owner{0x15,0x11,iterator,1,0x13,0};
        auto slot = [&](uint32_t token, std::string_view name, const Pattern& signature, uint32_t flags) {
            member(token, owner, name, signature);
            field(iterator, name, signature, flags);
            return token;
        };
        graph.current = slot(init[1].operand, "_current", {6,0x13,0}, 1);
        graph.source = slot(init[5].operand, "_delegate", {6,0x12,multicast}, 0x21);
        graph.index = slot(init[8].operand, "_index", {6,8}, 1);
        const auto& current = body(Graph::Current, method(iterator, "get_Current", {0x20,0,0x13,0}, 0x886),
                                   {closed, {}, true}, 1, {2,0x7b,0x2a});
        require(current[1].operand == graph.current, "invalid invocation list current");
        const auto& copy = body(Graph::Copy, method(iterator, "GetEnumerator",
            {0x20,0,0x15,0x11,iterator,1,0x13,0}, 0x86), {iter, {}, true}, 1, {2,0x71,0x2a});
        type_operand(copy[1].operand, owner);

        const auto& equal = method(delegate, "op_Equality", {0,2,2,0x12,delegate,0x12,delegate}, 0x896, 0x100);
        const auto& compare = body(Graph::Equal, equal, {{Kind::I32}, {{Kind::Delegate},{Kind::Delegate}}, false},
            2, {3,0x2d,2,0x14,0xfe01,0x2a,3,2,0x2e,3,2,0x6f,0x2a,0x17,0x2a});
        require(compare[1].target == 6 && compare[8].target == 13 &&
                compare[11].operand == method(object, "Equals", {0x20,1,2,0x1c}, 0x1c6).token,
                "invalid invocation list equality");
        const auto& get = method(multicast, "TryGetAt", {0x20,1,0x1c,8}, 0x83);
        const auto& at = body(Graph::GetAt, get, {{Kind::Object}, {{Kind::I32}}, true}, 2,
            {2,0x7b,0x75,0x0a,6,0x2d,3,0x2c,0x14,0x2a,2,0x2a,3,2,0x7b,0x6d,0x37,0x14,0x2a,6,3,0x9a,0x2a},
            {7,1,0x1d,0x1c});
        graph.list = 0x04000000u | field(multicast, "_invocationList", {6,0x1c}, 1);
        graph.length = 0x04000000u | field(multicast, "_invocationCount", {6,0x18}, 1);
        type_operand(at[2].operand, {0x1d,0x1c});
        require(at[1].operand == graph.list && at[14].operand == graph.length &&
                at[5].target == 12 && at[7].target == 10 && at[16].target == 19,
                "invalid invocation list storage");

        const auto& move = body(Graph::Move, method(iterator, "MoveNext", {0x20,0,2}, 0x86),
            {{Kind::I32}, {}, true}, 3,
            {2,0x7b,0x17,0x58,0x0a,2,2,0x7b,0x25,0x2d,0x26,0x14,0x2b,6,0x28,0x28,0x25,0x0b,
             0x7d,7,0x8c,0x14,0x28,0x2c,0x16,0x2a,2,6,0x7d,0x17,0x2a}, {7,2,8,0x13,0});
        require(move[1].operand == graph.index && move[7].operand == graph.source &&
                move[9].target == 13 && move[12].target == 15 && move[14].operand == get.token &&
                move[18].operand == graph.current && move[22].operand == equal.token &&
                move[23].target == 26 && move[28].operand == graph.index,
                "invalid invocation list movement");
        as_reference(move[15].operand, {0x0a,1,0x13,0});
        type_operand(move[20].operand, {0x13,0});
    }
};

}  // namespace delegate_iteration_binding
}  // namespace

const typed::LinkedDelegateIteration* ManagedCalls::delegate_iteration(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto it = index_->iterations.find({&source, token});
    return it == index_->iterations.end() ? nullptr : it->second.get();
}

size_t ManagedCalls::bind_delegate_iteration(const typed::Module& source, uint32_t token, const typed::Call& call) {
    using pair_binding::require;
    using Graph = typed::LinkedDelegateIteration;
    if (const auto* prior = delegate_iteration(source.image, token)) {
        require(prior->matches(call), "wrong cached invocation list closure");
        return prior->bytes;
    }
    const auto& tables = source.tables;
    const auto rid = call.method & pair_binding::mask;
    require(contains_image(source.image) && call.method >> 24 == 10 && rid && rid <= tables.count(10),
            "invalid invocation list member");
    const auto parent = tables.get(10, rid, 0);
    uint32_t outer = 0;
    auto graph = std::make_unique<Graph>();
    graph->delegate_type = Graph::argument(call);
    graph->member = call.method;
    if (call.builtin == typed::Builtin::DelegateEnumerate) {
        const auto spec = token & pair_binding::mask;
        require(token >> 24 == 43 && spec && spec <= tables.count(43) &&
                tables.get(43, spec, 0) == ((rid << 1) | 1u) && (parent & 7u) == 1,
                "wrong invocation list MethodSpec");
        outer = parent >> 3;
    } else {
        require(call.method == token && (parent & 7u) == 4 &&
                (parent >> 3) && (parent >> 3) <= tables.count(27), "invalid invocation list owner");
        typed::Shape owner(source, tables.blob(tables.get(27, parent >> 3, 0)));
        uint32_t nested = 0;
        require(owner.take({0x15,0x11}) && owner.type_ref(nested) &&
                typed::delegate_enumerator_type(source, nested), "wrong nested enumerator reference");
        outer = tables.get(1, nested & pair_binding::mask, 0) >> 2;
        switch (static_cast<typed::DelegateIteratorOp>(call.id)) {
        case typed::DelegateIteratorOp::MoveNext: graph->entry = Graph::Move; break;
        case typed::DelegateIteratorOp::Current: graph->entry = Graph::Current; break;
        case typed::DelegateIteratorOp::Copy: graph->entry = Graph::Copy; break;
        }
    }
    require(outer && outer <= tables.count(1) && typed::runtime_type(source, outer, "Delegate"),
            "wrong invocation list declaring type");
    const auto scope = tables.get(1, outer, 0);
    require((scope & 3u) == 2 && (scope >> 2) && (scope >> 2) <= tables.count(35),
            "invalid invocation list assembly reference");
    MemberIdentity ref;
    ref.assembly = metadata::read_assembly_ref(source.pe, tables, scope >> 2);
    ref.type = "System.Delegate";
    require(ref.assembly == runtime_identity || ref.assembly == core_identity, "wrong invocation list assembly");
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    const auto target = index_->catalog.resolve(from.index, scope >> 2, ref.type);
    const auto& core = *index_->modules.at(target.module);
    require(&core.image != &source.image, "invalid invocation list implementation");
    // Unsafe.As must come from the registered implementation, including
    // the exact forwarding assembly when the caller used System.Runtime.
    index_->require_runtime_provider(core, ref);
    delegate_iteration_binding::Binder binder{{core, core.tables, 0, 0}, *graph, index_->catalog};
    binder.bind(0x02000000u | target.type_rid);
    require(graph->matches(call) && graph->root().method->name == tables.string(tables.get(10, rid, 1)),
            "wrong invocation list call signature");
    const auto bytes = graph->bytes;
    index_->iterations.emplace(std::make_pair(&source.image, token), std::move(graph));
    return bytes;
}
