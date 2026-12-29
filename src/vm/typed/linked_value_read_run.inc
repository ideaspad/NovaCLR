#include "vm/typed/linked_value_wait_run.inc"
#include "vm/typed/linked_value_material_run.inc"

// A ValueTask read may observe a newly fired timer or pump runnable work
// on the slow path. Keep the caller rooted, and never retain a reference
// into the task table across either operation.
Value run_value_read(const LinkedValueRead& program, Value receiver, Location site, size_t initial_depth = 0) {
    using Role = LinkedValueRead::Role;
    using Edge = LinkedValueRead::Edge;
    const std::vector<Value> args;
    CallbackFrame operation(callbacks_, receiver, args);
    while (deliver_task_timer(site)) {}
    const auto value = read(receiver, site);
    if (value.kind != (program.root() == Role::Awaiter ? Kind::TaskAwaiter : Kind::ValueTaskInt) ||
        value.high > 2) site.error(3, "invalid value task read");
    const auto id = value.high ? value.bits : 0u;
    if (value.high && !id) site.error(3, "invalid value task storage");
    const bool source = id && (value.high == 2 || task_values_.get(id).iterator_source);
    const auto& status = program.status();
    const auto record = [&](uint32_t handle) {
        if (!handle || handle != id) site.error(3, "invalid value task handle");
        return task_values_.get(handle);
    };
    const auto flags = [&](uint32_t handle, bool from_source) {
        if (source != from_source) site.error(3, "invalid value task state source");
        const auto state = record(handle);
        if (state.pending) return source ? status.pending_source : 0u;
        if (state.canceled) return source ? status.canceled_source : status.canceled;
        if (state.fault) return source ? status.fault_source : status.fault;
        return source ? status.success_source : status.success;
    };
    const auto& image = *program.entry().origin;
    const auto payload = [](uint32_t low, uint32_t upper) {
        return uint64_t{low} | (uint64_t{upper} << 32);
    };
    const auto run = [&](auto&& self, Role role, uint32_t first, uint32_t second, size_t depth) -> uint64_t {
        if (frames_.size() + depth >= depth_) site.error(7, "value task call depth");
        const auto& body = program.body(role);
        const auto& fn = body.fn;
        std::array<uint64_t, 2> stack{};
        std::array<uint32_t, 2> locals{};
        size_t n = 0;
        const auto push = [&](uint64_t bits) { stack.at(n++) = bits; };
        const auto pop = [&]() {
            const auto bits = stack.at(--n);
            if (bits > UINT32_MAX) site.error(3, "wide operand used outside a result slot");
            return static_cast<uint32_t>(bits);
        };
        for (size_t pc = 0; pc < fn.code.size();) {
            const auto& step = body.steps[pc];
            const auto& ins = fn.code[pc++];
            if (!remaining_) throw ir::Error{7, fn.method->token, ins.il, "instruction limit", &image};
            --remaining_;
            switch (ins.op) {
            case 0: break;
            case 0x02: case 0x03: case 0x0e: case 0xfe09:
                push(ins.operand ? second : first);
                break;
            case 0x06: case 0x07: case 0x11: case 0xfe0c:
                push(locals.at(ins.operand));
                break;
            case 0x0a: case 0x0b: case 0x13: case 0xfe0e:
                locals.at(ins.operand) = pop();
                break;
            case 0x7b: case 0x7c: {
                const auto handle = pop();
                switch (step.edge) {
                case Edge::Value: push(handle); break;
                case Edge::Object: push(id); break;
                case Edge::Immediate: push(value.high ? 0u : payload(value.bits, value.count)); break;
                case Edge::Flags: push(flags(handle, false)); break;
                case Edge::Token:
                    // Opaque generation. No arithmetic or conversion on a
                    // token is permitted by the verifier.
                    push(id);
                    break;
                case Edge::Result: {
                    const auto state = record(handle);
                    if (source || state.pending || state.canceled || state.fault)
                        site.error(3, "unvalidated result field");
                    push(payload(state.value, state.result_high));
                    break;
                }
                default: site.error(3, "invalid value task field");
                }
                break;
            }
            case 0x25: push(stack.at(n - 1)); break;
            case 0x26: static_cast<void>(pop()); break;
            case 0x75: {
                const auto obj = pop();
                push(source ? 0u : obj);
                break;
            }
            case 0x28: case 0x6f: {
                if (step.edge == Edge::Child) {
                    const auto options = step.child == Role::Validate ? pop() : 0u;
                    const auto arg = pop();
                    if (options) site.error(3, "invalid value task await options");
#ifdef NOVACLR_BCL_AUDIT
                    const auto event = [&](const char* action) {
                        const auto* sha = image.sha256.data();
                        const auto& callee = *program.body(step.child).fn.method;
                        priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, callee.token,
                                        callee.type.c_str(), callee.name.c_str(), action);
                    };
                    event("enter");
                    try {
#endif
                        const auto result = self(self, step.child, arg, options, depth + 1);
                        if (step.child != Role::Validate) push(result);
#ifdef NOVACLR_BCL_AUDIT
                    } catch (...) {
                        event("unwind");
                        throw;
                    }
                    event("return");
#endif
                } else if (step.edge == Edge::AsSource) {
                    if (!source || !n || stack[n - 1] != id) site.error(3, "invalid value task source cast");
#ifdef NOVACLR_BCL_AUDIT
                    if (step.cast) {
                        const auto* sha = image.sha256.data();
                        priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, step.cast->token,
                                        step.cast->type.c_str(), step.cast->name.c_str(), "service");
                    }
#endif
                } else if (step.edge == Edge::CompletedTask) {
                    push(run_value_material(program, fn, ins, value, 0, false, site, depth + 1));
                } else if (step.edge == Edge::FromResult || step.edge == Edge::SourceTask) {
                    const bool convert = step.edge == Edge::SourceTask;
                    const auto input = stack.at(--n);
                    if (convert && (!source || input != id || pop() != id))
                        site.error(3, "invalid task source conversion");
                    push(run_value_material(program, fn, ins, value, input, convert, site, depth + 1));
                } else if (step.edge == Edge::SlowEnd) {
                    const auto options = pop();
                    const auto handle = pop();
                    if (source || handle != id || !handle || options) site.error(3, "invalid task wait");
                    run_value_wait(program, fn, ins, handle, site, depth + 1);
                } else {
                    const auto token = pop();
                    const auto handle = pop();
                    if (!source || token != id || handle != id) site.error(3, "invalid value task source token");
                    if (step.edge == Edge::SourceStatus) {
                        push(flags(handle, true));
                    } else if (step.edge == Edge::SourceResult) {
                        consume_value_source(value, false, site);
                        if (record(handle).pending) site.error(6, "System.InvalidOperationException");
                        const auto result = task_result(handle, program.output(), true, site);
                        push(payload(result.bits, result.high));
                    } else site.error(3, "invalid value task call");
                }
                break;
            }
            case 0x2c: case 0x2d: case 0x39: case 0x3a:
                if ((pop() != 0) == (ins.op == 0x2d || ins.op == 0x3a)) pc = ins.target;
                break;
            case 0x5f: case 0xfe01: case 0xfe03: {
                const auto right = pop();
                const auto left = pop();
                push(ins.op == 0x5f ? left & right : ins.op == 0xfe01 ? left == right : left > right);
                break;
            }
            case 0x2a: return role == Role::Validate ? 0u : stack.at(--n);
            default:
                if (ins.op < 0x15 || ins.op > 0x20) site.error(3, "invalid value task read opcode");
                push(ins.operand);
            }
        }
        site.error(3, "value task read falls through");
    };
    const auto result = run(run, program.root(), id, 0, initial_depth);
    return Value::task_payload(program.output(), static_cast<uint32_t>(result), static_cast<uint32_t>(result >> 32));
}
