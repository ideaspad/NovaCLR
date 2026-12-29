// Included in namespace novaclr::vm::typed after the common owner checks.
struct LinkedValueRead::Binder {
    static constexpr uint32_t mask = 0x00ffffffu;
    LinkedValueRead& plan;
    const Module& core;
    const metadata::Tables& t;
    bool plain;
    uint32_t value, awaiter, task, generic, source, status, validator, options, intrinsic, modifier;
    const char* value_name;
    bool result;

    static void check(bool ok) {
        if (!ok) throw metadata::ParseError{5, 0, "unsupported linked value task read"};
    }

    uint32_t definition(std::string_view ns, std::string_view name, uint32_t flags) const {
        uint32_t found = 0;
        for (uint32_t i = 1; i <= t.count(2); ++i) {
            if (t.string(t.get(2, i, 1)) != name || t.string(t.get(2, i, 2)) != ns) continue;
            check(!found && t.get(2, i, 0) == flags);
            found = 0x02000000u | i;
        }
        check(found != 0);
        return found;
    }

    static bool named(Shape& sig, uint32_t type) {
        uint32_t token = 0;
        return sig.type_def(token) && type == token;
    }

    static bool generic_type(Shape sig, uint32_t type, bool reference) {
        return sig.take({0x15}) && (reference ? sig.take({0x12}) : sig.take({0x11})) &&
               named(sig, type) && sig.end({1, 0x13, 0});
    }

    bool spec(uint32_t row, uint32_t type) const {
        return row && row <= t.count(27) &&
               generic_type(Shape(core, t.blob(t.get(27, row, 0))), type, type == generic || type == source);
    }

    metadata::FileRange member(uint32_t token, uint32_t owner, std::string_view name) const {
        const auto row = token & mask;
        check(token >> 24 == 10 && row && row <= t.count(10) && t.string(t.get(10, row, 1)) == name);
        const auto parent = t.get(10, row, 0);
        check((parent & 7u) == 4 && spec(parent >> 3, owner));
        return t.blob(t.get(10, row, 2));
    }

    void same(metadata::FileRange a, metadata::FileRange b) const {
        const auto* bytes = core.image.bytes.data();
        check(a.size == b.size && std::equal(bytes + a.offset, bytes + a.offset + a.size, bytes + b.offset));
    }

    const Method& find(uint32_t owner, std::string_view name) const {
        const auto row = owner & mask;
        const Method* found = nullptr;
        for (auto i = t.get(2, row, 5); i < awaiter_detail::end(core, row, 5, 6); ++i) {
            const auto& m = awaiter_detail::at(core, 0x06000000u | i);
            if (m.name != name) continue;
            check(!found);
            found = &m;
        }
        check(found != nullptr);
        return *found;
    }

    const Method& method(uint32_t token, uint32_t owner, std::string_view name) const {
        const auto& m = find(owner, name);
        if (!plain && (owner == value || owner == generic || owner == source))
            same(member(token, owner, name), {m.signature_offset, m.signature_size});
        else check(token == m.token);
        return m;
    }

    uint32_t field(uint32_t owner, std::string_view name) const {
        const auto row = owner & mask;
        uint32_t found = 0;
        for (auto i = t.get(2, row, 4); i < awaiter_detail::end(core, row, 4, 4); ++i) {
            if (t.string(t.get(4, i, 1)) != name) continue;
            check(!found);
            found = i;
        }
        check(found != 0);
        return found;
    }

    // The runtime pack folds private Task state constants into the readers.
    // Recover the three independent terminal bits and cross-check the common
    // completion mask. No scheduling or user task is consulted at bind time.
    uint32_t terminal(const char* name, uint32_t& combined) const {
        const auto& m = find(task, name);
        check(m.flags == 0x886 && Shape(core, {m.signature_offset, m.signature_size}).end({0x20, 0, 2}) &&
              !m.has_sections && !m.local_signature && m.il_size && m.il_size <= 64);
        Function fn;
        fn.method = &m;
        decode(core, fn);
        uint32_t bit = 0;
        for (const auto& ins : fn.code) {
            if (ins.op < 0x15 || ins.op > 0x20 || !ins.operand) continue;
            if ((ins.operand & (ins.operand - 1u)) != 0) {
                check(!combined);
                combined = ins.operand;
            } else {
                check(!bit);
                bit = ins.operand;
            }
        }
        check(bit != 0);
        return bit;
    }

    uint32_t literal(const char* name) const {
        const auto row = field(status, name);
        Shape sig(core, t.blob(t.get(4, row, 2)));
        check(t.get(4, row, 0) == 0x8056 && sig.take({6, 0x11}) && named(sig, status) && sig.end());
        uint32_t value_bits = 0;
        bool found = false;
        for (uint32_t i = 1; i <= t.count(11); ++i) {
            if (t.get(11, i, 1) != row << 2) continue;
            const auto data = t.blob(t.get(11, i, 2));
            check(!found && t.get(11, i, 0) == 8 && data.size == 4);
            found = true;
            for (unsigned j = 0; j < 4; ++j)
                value_bits |= static_cast<uint32_t>(core.image.bytes[data.offset + j]) << (8u * j);
        }
        check(found);
        return value_bits;
    }

    void projection() const {
        auto& s = plan.status_;
        uint32_t all = 0, errors = 0, other = 0;
        s.success = terminal("get_IsCompletedSuccessfully", all);
        s.canceled = terminal("get_IsCanceled", errors);
        s.fault = terminal("get_IsFaulted", other);
        check(!other && s.fault != s.canceled && !(s.success & errors) &&
              errors == (s.canceled | s.fault) && all == (s.success | errors));
        s.pending_source = literal("Pending");
        s.success_source = literal("Succeeded");
        s.canceled_source = literal("Canceled");
        s.fault_source = literal("Faulted");
        check(!s.pending_source && s.success_source && s.canceled_source && s.fault_source &&
              s.success_source != s.canceled_source && s.success_source != s.fault_source &&
              s.canceled_source != s.fault_source);
    }

    Binder(LinkedValueRead& program, const Module& module, uint32_t entry_token, uint32_t value_type,
           uint32_t awaiter_type, TaskOp op)
        : plan(program), core(module), t(core.tables), plain(program.owner_ == Type{Kind::ValueTaskInt, 1}),
          value(value_type), awaiter(awaiter_type),
          task(definition("System.Threading.Tasks", "Task", 0x100001)),
          generic(definition("System.Threading.Tasks", "Task`1", 0x100001)),
          source(definition("System.Threading.Tasks.Sources",
                            plain ? "IValueTaskSource" : "IValueTaskSource`1", 0x1000a1)),
          status(definition("System.Threading.Tasks.Sources", "ValueTaskSourceStatus", 0x101)),
          validator(definition("System.Runtime.CompilerServices", "TaskAwaiter", 0x100109)),
          options(definition("System.Threading.Tasks", "ConfigureAwaitOptions", 0x101)),
          intrinsic(definition("System.Runtime.CompilerServices", "Unsafe", 0x100181)),
          modifier(definition("System.Runtime.CompilerServices", "IsVolatile", 0x100181)),
          value_name(entry_name(op == TaskOp::GetResult ? TaskOp::Result : op, false)),
          result(op == TaskOp::GetResult || op == TaskOp::Result) {
        const auto* name = entry_name(op, plan.root_ == Role::Awaiter);
        check(name && value_name && t.get(2, generic & mask, 3) == ((task & mask) << 2));
        check(!plain || (plan.root_ == Role::AsTask && !awaiter));
        const auto owner = plan.root_ == Role::Awaiter ? awaiter : value;
        const auto& m = find(owner, name);
        check(m.token == entry_token);
        projection();
        bind(plan.root_, owner, m);
        if (plan.root_ == Role::AsTask) {
            plan.material_.resize(static_cast<size_t>(MaterialOp::BodyCount));
            MaterialBinder child(*this);
            if (plain) child.bind(MaterialOp::Completed, find(task, "get_CompletedTask"));
            else child.bind(MaterialOp::FromResult, find(task, "FromResult"));
            child.bind(MaterialOp::Source, find(value, "GetTaskForValueTaskSource"));
        }
    }

    void header(Role role, const Method& m) const {
        check(m.il_size && m.il_size <= 128 && m.max_stack && !m.has_sections && !(m.impl_flags & ~0x100u));
        Shape sig(core, {m.signature_offset, m.signature_size});
        if (role == Role::Value || role == Role::AsTask) {
            const auto row = m.local_signature & mask;
            check(m.local_signature >> 24 == 17 && row && row <= t.count(17) &&
                  m.local_count == (plain ? 1u : 2u));
            Shape locals(core, t.blob(t.get(17, row, 0)));
            check(plain ? locals.end({7, 1, 0x1c}) :
                          locals.take({7, 2, 0x1c}) && generic_type(locals, generic, true));
        } else check(!m.local_signature && !m.local_count);
        switch (role) {
        case Role::AsTask:
            check(m.flags == 0x86 && !m.impl_flags && sig.take({0x20, 0}) &&
                  (plain ? sig.take({0x12}) && named(sig, task) && sig.end() : generic_type(sig, generic, true)));
            break;
        case Role::Awaiter: case Role::Value:
            check(m.flags == (role == Role::Awaiter && result ? 0x86u : 0x886u) &&
                  (result ? sig.end({0x20, 0, 0x13, 0}) : sig.end({0x20, 0, 2})));
            break;
        case Role::State: case Role::Notify:
            check(m.flags == (role == Role::Notify ? 0x883u : m.name == "get_IsCompleted" ? 0x9e6u : 0x886u) &&
                  sig.end({0x20, 0, 2}));
            break;
        case Role::Completed: check(m.flags == 0x91 && sig.end({0, 1, 2, 8})); break;
        case Role::Success: check(m.flags == 0x883 && sig.end({0x20, 0, 0x13, 0})); break;
        case Role::Validate: check(m.flags == 0x93 && end_signature(sig)); break;
        default: check(false);
        }
    }

    bool end_signature(Shape sig) const {
        return sig.take({0, 2, 1, 0x12}) && named(sig, task) && sig.take({0x11}) && named(sig, options) && sig.end();
    }

    Edge load(Role role, const Instruction& ins) const {
        const auto token = ins.operand;
        if (role == Role::Awaiter) {
            check(ins.op == 0x7c && !ins.is_volatile);
            awaiter_detail::reference(core, token, awaiter, value, false);
            const auto f = field(awaiter, "_value");
            check(t.get(4, f, 0) == 0x21 &&
                  awaiter_detail::member(Shape(core, t.blob(t.get(4, f, 2))), value, false));
            return Edge::Value;
        }
        check(ins.op == 0x7b);
        if (plain) {
            check(role == Role::AsTask && !ins.is_volatile &&
                  awaiter_detail::value_slot(core, value, token, true) == LinkedValueAwaiter::Field::Object);
            return Edge::Object;
        }
        if (role == Role::State || role == Role::Notify) {
            const auto f = field(task, "m_stateFlags");
            Shape sig(core, t.blob(t.get(4, f, 2)));
            check(token == (0x04000000u | f) && t.get(4, f, 0) == 3 && ins.is_volatile &&
                  sig.take({6, 0x1f}) && named(sig, modifier) && sig.end({8}));
            return Edge::Flags;
        }
        check((role == Role::Value || role == Role::Success || role == Role::AsTask) &&
              token >> 24 == 10 && !ins.is_volatile);
        const auto name = t.string(t.get(10, token & mask, 1));
        const auto owner = role == Role::Success ? generic : value;
        const auto f = field(owner, name);
        const auto range = t.blob(t.get(4, f, 2));
        same(range, member(token, owner, name));
        Shape sig(core, range);
        if (role == Role::Success) {
            check(name == "m_result" && t.get(4, f, 0) == 3 && sig.end({6, 0x13, 0}));
            return Edge::Result;
        }
        check(t.get(4, f, 0) == 0x23);
        if (name == "_obj" && sig.end({6, 0x1c})) return Edge::Object;
        if ((result || role == Role::AsTask) && name == "_result" && sig.end({6, 0x13, 0})) return Edge::Immediate;
        check(name == "_token" && sig.end({6, 6}));
        return Edge::Token;
    }

    Step child(Role role, uint32_t token, uint32_t owner, const char* name) {
        const auto& m = method(token, owner, name);
        bind(role, owner, m);
        return {Edge::Child, role};
    }

#include "vm/typed/linked_value_wait_bind.inc"
#include "vm/typed/linked_value_material_bind.inc"

    Step call(Role role, const Instruction& ins) {
        const auto token = ins.operand;
        const bool virt = ins.op == 0x6f;
        if (role == Role::Awaiter && !virt) return child(Role::Value, token, value, value_name);
        if (role == Role::State && !virt && std::string_view(value_name) == "get_IsCompleted")
            return child(Role::Completed, token, task, "IsCompletedMethod");
        if (role == Role::Validate) {
            if (virt) return child(Role::Notify, token, task, "get_IsWaitNotificationEnabledOrNotRanToCompletion");
            const auto& m = method(token, validator, "HandleNonSuccessAndDebuggerNotification");
            check(m.flags == 0x91 && end_signature(Shape(core, {m.signature_offset, m.signature_size})));
            if (plan.wait_.empty()) {
                plan.wait_.resize(static_cast<size_t>(WaitOp::BodyCount));
                WaitBinder(*this).bind(WaitOp::Handle, m);
            }
            check(plan.wait(WaitOp::Handle).fn.method == &m);
            return {Edge::SlowEnd};
        }
        check(role == Role::Value || role == Role::AsTask);
        if (token >> 24 == 43 && !virt) {
            const auto row = token & mask;
            const auto target = t.get(43, row, 0);
            check(!(target & 1u) && (target >> 1));
            const auto& m = awaiter_detail::at(core, 0x06000000u | (target >> 1));
            if (!plain && role == Role::AsTask && m.name == "FromResult") {
                Shape sig(core, {m.signature_offset, m.signature_size});
                check(m.token == find(task, "FromResult").token && m.flags == 0x96 &&
                      sig.take({0x10, 1, 1, 0x15, 0x12}) && named(sig, generic) &&
                      sig.end({1, 0x1e, 0, 0x1e, 0}) &&
                      Shape(core, t.blob(t.get(43, row, 1))).end({0x0a, 1, 0x13, 0}));
                return {Edge::FromResult};
            }
            const auto owner = intrinsic & mask;
            check((target >> 1) >= t.get(2, owner, 5) &&
                  (target >> 1) < awaiter_detail::end(core, owner, 5, 6) &&
                  m.name == "As" && m.flags == 0x96 &&
                  Shape(core, {m.signature_offset, m.signature_size}).end({0x10, 1, 1, 0x1e, 0, 0x1c}));
            Shape args(core, t.blob(t.get(43, row, 1)));
            check(args.take({0x0a, 1}) &&
                  (plain ? args.take({0x12}) && named(args, source) && args.end() : generic_type(args, source, true)));
            return {Edge::AsSource, Role::Count, role == Role::AsTask ? &m : nullptr};
        }
        if (role == Role::AsTask) {
            if (plain && !virt && token == find(task, "get_CompletedTask").token)
                return {Edge::CompletedTask};
            const auto& helper = method(token, value, "GetTaskForValueTaskSource");
            Shape sig(core, {helper.signature_offset, helper.signature_size});
            check(!virt && helper.flags == 0x81 && sig.take({0x20, 1}));
            if (plain)
                check(sig.take({0x12}) && named(sig, task) && sig.take({0x12}) && named(sig, source) && sig.end());
            else check(sig.take({0x15, 0x12}) && named(sig, generic) &&
                       sig.take({1, 0x13, 0}) && generic_type(sig, source, true));
            return {Edge::SourceTask};
        }
        if (!virt && result) return child(Role::Validate, token, validator, "ValidateEnd");
        check(virt);
        if (!result && token >> 24 == 6) return child(Role::State, token, task, value_name);
        if (result && token >> 24 == 10 && t.string(t.get(10, token & mask, 1)) == "get_ResultOnSuccess")
            return child(Role::Success, token, generic, "get_ResultOnSuccess");
        const auto& m = method(token, source, result ? "GetResult" : "GetStatus");
        Shape sig(core, {m.signature_offset, m.signature_size});
        check(m.flags == 0x5c6 && (result ? sig.end({0x20, 1, 0x13, 0, 6})
            : sig.take({0x20, 1, 0x11}) && named(sig, status) && sig.end({6})));
        return {result ? Edge::SourceResult : Edge::SourceStatus};
    }

    // A generic result cannot be consumed as an I4 mask, branch test or
    // task identity. Even equally wide Int64 and Double keep their closure.
    enum class Tag { Empty, Awaiter, Value, Object, Task, Source, Token, Integer, Payload };

    Tag returned(Role role) const {
        if (role == Role::AsTask) return Tag::Task;
        return result && (role == Role::Value || role == Role::Awaiter || role == Role::Success)
            ? Tag::Payload : Tag::Integer;
    }
    struct Flow {
        bool reached = false;
        size_t n = 0;
        std::array<Tag, 2> stack{};
        std::array<Tag, 2> locals{};
        bool validated = false;

        void push(Tag tag, uint32_t limit) {
            check(n < stack.size() && n < limit);
            stack[n++] = tag;
        }
        Tag pop() {
            check(n != 0);
            auto tag = stack[--n];
            stack[n] = Tag::Empty;
            return tag;
        }
        void take(Tag expected) { check(pop() == expected); }
        void merge(const Flow& source) {
            if (reached) check(stack == source.stack && n == source.n &&
                               locals == source.locals && validated == source.validated);
            else *this = source;
        }
    };

    static Tag first(Role role) {
        return role == Role::Awaiter ? Tag::Awaiter :
               (role == Role::Value || role == Role::AsTask) ? Tag::Value :
               role == Role::Completed ? Tag::Integer : Tag::Task;
    }

    // The call graph is acyclic by role. Within a body, all jumps are
    // forward. Every instruction must be reached with exactly one stack.
    void bind(Role role, uint32_t owner, const Method& m) {
        auto& body = plan.bodies_.at(static_cast<size_t>(role));
        auto& fn = body.fn;
        if (fn.method) {
            check(fn.method == &m && fn.owner == owner);
            return;
        }
        header(role, m);
        fn.method = &m;
        fn.origin = &core.image;
        fn.owner = owner;
        decode(core, fn);
        check(!fn.code.empty());
        plan.bytes_ += m.il_size;
        body.steps.resize(fn.code.size());
        std::vector<Flow> flows(fn.code.size());
        flows.front().reached = true;
        for (size_t pc = 0; pc < fn.code.size(); ++pc) {
            auto state = flows[pc];
            const auto& ins = fn.code[pc];
            auto& step = body.steps[pc];
            check(state.reached && !ins.constraint && !ins.alignment && !ins.tail && !ins.read_only &&
                  (!ins.is_volatile || ins.op == 0x7b));
            const auto push = [&](Tag tag) { state.push(tag, m.max_stack); };
            const auto arg = ins.operand;
            switch (ins.op) {
            case 0: break;
            case 0x02: case 0x03: case 0x0e: case 0xfe09:
                check(!arg || (arg == 1 && role == Role::Validate));
                push(arg ? Tag::Integer : first(role));
                break;
            case 0x06: case 0x07: case 0x11: case 0xfe0c:
                check(arg < 2 && state.locals[arg] != Tag::Empty);
                push(state.locals[arg]);
                break;
            case 0x0a: case 0x0b: case 0x13: case 0xfe0e:
                check((role == Role::Value || role == Role::AsTask) && arg < 2 && state.locals[arg] == Tag::Empty);
                state.locals[arg] = state.pop();
                check(state.locals[arg] == (arg ? Tag::Task : Tag::Object));
                break;
            case 0x7b: case 0x7c:
                step.edge = load(role, ins);
                state.take(first(role));
                push(step.edge == Edge::Object ? Tag::Object : step.edge == Edge::Value ? Tag::Value :
                     step.edge == Edge::Token ? Tag::Token :
                     step.edge == Edge::Immediate || step.edge == Edge::Result ? Tag::Payload : Tag::Integer);
                break;
            case 0x25: case 0x26:
                check(plain && role == Role::AsTask);
                state.take(Tag::Task);
                if (ins.op == 0x25) {
                    push(Tag::Task);
                    push(Tag::Task);
                }
                break;
            case 0x75:
                check((role == Role::Value || role == Role::AsTask) &&
                      (plain ? arg == task : arg >> 24 == 27 && spec(arg & mask, generic)));
                state.take(Tag::Object);
                push(Tag::Task);
                break;
            case 0x28: case 0x6f:
                step = call(role, ins);
                if (step.edge == Edge::Child) {
                    if (step.child == Role::Validate) {
                        state.take(Tag::Integer);
                        state.validated = true;
                    }
                    if (step.child == Role::Success) check(state.validated);
                    state.take(first(step.child));
                    if (step.child != Role::Validate) push(returned(step.child));
                } else if (step.edge == Edge::AsSource) {
                    state.take(Tag::Object);
                    push(Tag::Source);
                } else if (step.edge == Edge::CompletedTask) {
                    push(Tag::Task);
                } else if (step.edge == Edge::FromResult) {
                    state.take(Tag::Payload);
                    push(Tag::Task);
                } else if (step.edge == Edge::SourceTask) {
                    state.take(Tag::Source);
                    state.take(Tag::Value);
                    push(Tag::Task);
                } else if (step.edge == Edge::SlowEnd) {
                    state.take(Tag::Integer);
                    state.take(Tag::Task);
                } else {
                    state.take(Tag::Token);
                    state.take(Tag::Source);
                    push(step.edge == Edge::SourceResult ? Tag::Payload : Tag::Integer);
                }
                break;
            case 0x2c: case 0x2d: case 0x39: case 0x3a: {
                const auto tag = state.pop();
                check(tag == Tag::Task || tag == Tag::Object || tag == Tag::Integer);
                check(ins.target > pc && ins.target < flows.size());
                flows[ins.target].merge(state);
                break;
            }
            case 0x5f: case 0xfe01: case 0xfe03:
                state.take(Tag::Integer);
                state.take(Tag::Integer);
                push(Tag::Integer);
                break;
            case 0x2a:
                if (role != Role::Validate) state.take(returned(role));
                check(!state.n);
                continue;
            default:
                check(ins.op >= 0x15 && ins.op <= 0x20);
                push(Tag::Integer);
            }
            check(pc + 1 < flows.size());
            flows[pc + 1].merge(state);
        }
    }
};

LinkedValueRead::LinkedValueRead(const Module& core, uint32_t getter, uint32_t value_type,
                                 uint32_t awaiter_type, const Call& call)
    : root_(call.owner.kind == Kind::TaskAwaiter ? Role::Awaiter :
            call.id == static_cast<uint32_t>(TaskOp::AsTask) ? Role::AsTask : Role::Value),
      output_(call.signature.result.kind), owner_(call.owner) {
    Binder bind(*this, core, getter, value_type, awaiter_type, static_cast<TaskOp>(call.id));
}
