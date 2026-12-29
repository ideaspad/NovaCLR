// Included in namespace novaclr::vm::typed. The two completion getters have
// different storage contracts. Only Task.get_CompletedTask reads a static.
namespace awaiter_detail {
inline bool exact_type(const Module& core, uint32_t token, std::string_view ns,
                       std::string_view name, uint32_t flags) {
    const auto& t = core.tables;
    const auto row = token & mask;
    return token >> 24 == 2 && row && row <= t.count(2) && t.get(2, row, 0) == flags &&
           t.string(t.get(2, row, 2)) == ns && t.string(t.get(2, row, 1)) == name &&
           !core.classes.at(token).enclosing;
}

inline uint32_t plain_owner(const Module& core, uint32_t token) {
    const auto& t = core.tables;
    require(exact_type(core, token, "System.Threading.Tasks", "ValueTask", 0x100101));
    const auto row = token & mask;
    const auto base = t.get(2, row, 3);
    require(!(base & 3u) && base >> 2 && (base >> 2) <= t.count(2) &&
            t.string(t.get(2, base >> 2, 2)) == "System" && t.string(t.get(2, base >> 2, 1)) == "ValueType" &&
            !core.classes.at(token).generic);
    return row;
}

inline void simple(const Instruction& ins) {
    require(!ins.constraint && !ins.tail && !ins.is_volatile && !ins.alignment && !ins.read_only);
}

inline Function completed_body(const Module& core, const Method& m, bool value) {
    const auto& t = core.tables;
    const auto type = core.owners.at(m.token);
    Shape sig(core, {m.signature_offset, m.signature_size});
    uint32_t result = 0;
    require(m.name == "get_CompletedTask" && m.flags == 0x896 && !m.impl_flags &&
            !m.calling_convention && !m.parameter_count && m.il_size && m.il_size <= 32 &&
            m.max_stack && !m.has_sections && (value ? sig.take({0, 0, 0x11}) : sig.take({0, 0, 0x12})) &&
            sig.type_def(result) && result == type && sig.end());
    Function fn;
    fn.method = &m;
    fn.owner = type;
    fn.origin = &core.image;
    decode(core, fn);
    for (const auto& ins : fn.code) simple(ins);
    if (value) {
        plain_owner(core, type);
        const auto row = m.local_signature & mask;
        require(m.local_count == 1 && m.local_signature >> 24 == 17 && row && row <= t.count(17));
        Shape local(core, t.blob(t.get(17, row, 0)));
        require(local.take({7, 1, 0x11}) && local.type_def(result) && result == type && local.end());
        require(fn.code.size() == 4 && fn.code[0].op == 0x12 && !fn.code[0].operand &&
                fn.code[1].op == 0xfe15 && fn.code[1].operand == type &&
                fn.code[2].op == 6 && fn.code[3].op == 0x2a);
    } else {
        require(exact_type(core, type, "System.Threading.Tasks", "Task", 0x100001) &&
                !core.classes.at(type).generic && !m.local_count && !m.local_signature &&
                fn.code.size() == 2 && fn.code[0].op == 0x7e && fn.code[1].op == 0x2a);
        const auto field = fn.code[0].operand;
        const auto row = field & mask;
        require(field >> 24 == 4 && core.owners.at(field) == type && t.get(4, row, 0) == 0x33 &&
                t.string(t.get(4, row, 1)) == "s_cachedCompleted");
        Shape data(core, t.blob(t.get(4, row, 2)));
        uint32_t generic = 0;
        require(data.take({6, 0x15, 0x12}) && data.type_def(generic) &&
                exact_type(core, generic, "System.Threading.Tasks", "Task`1", 0x100001) &&
                t.get(2, generic & mask, 3) == ((type & mask) << 2) && data.take({1, 0x11}) &&
                data.type_def(result) && exact_type(core, result, "System.Threading.Tasks", "VoidTaskResult", 0x100108) &&
                data.end());
    }
    return fn;
}

// Both constructors use these readonly fields. A direct FieldDef is valid
// only on ValueTask, a MemberRef on the closed ValueTask<!0> only on ValueTask<T>.
inline LinkedValueAwaiter::Field value_slot(const Module& core, uint32_t type, uint32_t token, bool plain) {
    using Field = LinkedValueAwaiter::Field;
    const auto& t = core.tables;
    const auto row = token & mask;
    const auto table = plain ? 4u : 10u;
    require(token >> 24 == table && row && row <= t.count(table));
    if (!plain) {
        const auto parent = t.get(10, row, 0);
        require((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27) &&
                closed(Shape(core, t.blob(t.get(27, parent >> 3, 0))), type));
    }
    const auto name = t.string(t.get(table, row, 1));
    const auto owner_row = type & mask;
    uint32_t field = 0;
    for (auto i = t.get(2, owner_row, 4); i < end(core, owner_row, 4, 4); ++i) {
        if (t.string(t.get(4, i, 1)) != name) continue;
        require(!field && t.get(4, i, 0) == 0x23);
        field = i;
    }
    require(field && (!plain || row == field));
    const auto member_sig = t.blob(t.get(table, row, 2));
    const auto field_sig = t.blob(t.get(4, field, 2));
    const auto* bytes = core.image.bytes.data();
    require(member_sig.size == field_sig.size &&
            std::equal(bytes + member_sig.offset, bytes + member_sig.offset + member_sig.size,
                       bytes + field_sig.offset));
    Shape sig(core, field_sig);
    if (!plain && name == "_result" && sig.end({6, 0x13, 0})) return Field::Result;
    if (name == "_obj" && sig.end({6, 0x1c})) return Field::Object;
    if (name == "_continueOnCapturedContext" && sig.end({6, 2})) return Field::Capture;
    require(name == "_token" && sig.end({6, 6}));
    return Field::Token;
}

inline const Method& keep_member(const Module& core, uint32_t type, uint32_t token, bool plain, bool ctor) {
    const auto& t = core.tables;
    const auto row = token & mask;
    const auto* name = ctor ? ".ctor" : "AsTask";
    metadata::FileRange data{};
    if (plain) {
        const auto& m = at(core, token);
        require(core.owners.at(token) == type && m.name == name);
        data = {m.signature_offset, m.signature_size};
    } else {
        require(token >> 24 == 10 && row && row <= t.count(10) && t.string(t.get(10, row, 1)) == name);
        const auto parent = t.get(10, row, 0);
        require((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27) &&
                closed(Shape(core, t.blob(t.get(27, parent >> 3, 0))), type));
        data = t.blob(t.get(10, row, 2));
    }
    Shape sig(core, data);
    uint32_t task = 0;
    require((ctor ? sig.take({0x20, 1, 1}) : sig.take({0x20, 0})) &&
            (plain ? sig.take({0x12}) : sig.take({0x15, 0x12})) && sig.type_def(task) &&
            exact_type(core, task, "System.Threading.Tasks", plain ? "Task" : "Task`1", 0x100001) &&
            (plain ? sig.end() : sig.end({1, 0x13, 0})));
    const auto rid = type & mask;
    const Method* found = nullptr;
    const auto* bytes = core.image.bytes.data();
    for (auto i = t.get(2, rid, 5); i < end(core, rid, 5, 6); ++i) {
        const auto& m = at(core, 0x06000000u | i);
        if (m.name != name || m.signature_size != data.size ||
            !std::equal(bytes + data.offset, bytes + data.offset + data.size, bytes + m.signature_offset))
            continue;
        require(!found && (!plain || m.token == token));
        found = &m;
    }
    require(found && found->flags == (ctor ? 0x1886u : 0x86u) && found->impl_flags == (ctor ? 0x100u : 0u) &&
            found->il_size && !found->has_sections && found->max_stack && found->il_size <= 128);
    return *found;
}

inline void null_guard(const Module& core, uint32_t token) {
    const auto& helper = at(core, token);
    Shape sig(core, {helper.signature_offset, helper.signature_size});
    uint32_t arg = 0;
    require(helper.name == "ThrowArgumentNullException" && helper.flags == 0x93 && !helper.impl_flags &&
            helper.il_size && exact_type(core, core.owners.at(token), "System", "ThrowHelper", 0x100180) &&
            sig.take({0, 1, 1, 0x11}) && sig.type_def(arg) &&
            exact_type(core, arg, "System", "ExceptionArgument", 0x100) && sig.end());
}
}  // namespace awaiter_detail

void LinkedValueAwaiter::bind_preserve(const Module& core, uint32_t getter, uint32_t type, uint32_t awaiter,
                                       const Call& call) {
    using namespace awaiter_detail;
    const auto& m = at(core, getter);
    const bool plain = !awaiter;
    Shape sig(core, {m.signature_offset, m.signature_size});
    uint32_t result = 0;
    require(core.owners.at(getter) == type && m.name == "Preserve" && m.flags == 0x86 && !m.impl_flags &&
            m.il_size && m.il_size <= 64 && m.max_stack && !m.has_sections && !m.local_signature && !m.local_count &&
            sig.take({0x20, 0}) && (plain ? sig.take({0x11}) && sig.type_def(result) && result == type && sig.end()
                                         : closed(sig, type)));
    entry_.method = &m;
    entry_.origin = &core.image;
    entry_.owner = type;
    decode(core, entry_);
    const auto& code = entry_.code;
    for (const auto& ins : code) simple(ins);
    require(code.size() == 10 && code[0].op == 2 && code[1].op == 0x7b &&
            value_slot(core, type, code[1].operand, plain) == Field::Object &&
            (code[2].op == 0x2c || code[2].op == 0x2d) && code[2].target == 7 &&
            code[3].op == 2 && code[4].op == 0x28 && code[5].op == 0x73 && code[6].op == 0x2a &&
            code[7].op == 2 && code[8].op == 0x71 && code[9].op == 0x2a);
    const auto value_token = code[8].operand;
    const auto& t = core.tables;
    if (plain) require(value_token == type);
    else {
        const auto row = value_token & mask;
        require(value_token >> 24 == 27 && row && row <= t.count(27) &&
                closed(Shape(core, t.blob(t.get(27, row, 0))), type));
    }

    const auto& as_task = keep_member(core, type, code[4].operand, plain, false);
    const auto& ctor = keep_member(core, type, code[5].operand, plain, true);
    auto nested = call;
    nested.id = static_cast<uint32_t>(TaskOp::AsTask);
    nested.signature.result = plain ? Type{Kind::TaskValue} : scalar(input_)->task;
    require(candidate(nested));
    read_ = std::make_unique<LinkedValueRead>(core, as_task.token, type, awaiter, nested);

    // The checked AsTask only returns non-null tasks. Validate the null guard
    // and the complete constructor, including the default result slot of !0.
    require(!ctor.local_signature && !ctor.local_count && ctor.max_stack >= 2);
    copy_.method = &ctor;
    copy_.owner = type;
    copy_.origin = &core.image;
    decode(core, copy_);
    const auto& init = copy_.code;
    for (const auto& ins : init) simple(ins);
    require(init.size() == (plain ? 14u : 17u) && init[0].op == 3 && init[1].op == 0x2d &&
            init[1].target == 4 && init[2].op == 0x1f && init[3].op == 0x28 && init.back().op == 0x2a);
    null_guard(core, init[3].operand);
    stores_.resize(init.size());
    size_t pc = 4;
    const auto store = [&](Field field, uint32_t load) {
        require(init[pc].op == 2 && init[pc + 1].op == load && init[pc + 2].op == 0x7d &&
                value_slot(core, type, init[pc + 2].operand, plain) == field);
        stores_[pc + 2] = field;
        pc += 3;
    };
    store(Field::Object, 3);
    if (!plain) {
        const auto token = init[pc + 2].operand;
        const auto row = token & mask;
        require(init[pc].op == 2 && init[pc + 1].op == 0x7c &&
                value_slot(core, type, init[pc + 1].operand, false) == Field::Result &&
                init[pc + 2].op == 0xfe15 && token >> 24 == 27 && row && row <= t.count(27) &&
                Shape(core, t.blob(t.get(27, row, 0))).end({0x13, 0}));
        stores_[pc + 1] = Field::Result;
        pc += 3;
    }
    store(Field::Capture, 0x17);
    store(Field::Token, 0x16);
    require(pc + 1 == init.size());
}
