#include "vm/typed/linked_value_keep_run.inc"
#include "vm/typed/linked_value_read_run.inc"
#include "vm/typed/linked_value_init_run.inc"

// The getter borrows the caller's ValueTask by address. The freshly
// allocated awaiter is a private value until the constructor reaches ret.
// ldobj copies both the payload and the source discriminator. No source
// token is consumed while making this copy.
Value run_value_awaiter(const LinkedValueAwaiter& graph, Value receiver, Location site) {
    if (frames_.size() >= depth_) site.error(7, "value awaiter call depth");
    if (graph.completed()) return run_value_completed(graph.getter(), graph.output().kind, site);
    if (graph.preserves()) return run_value_preserve(graph, receiver, site);
    if (const auto* program = graph.read_program())
        return run_value_read(*program, receiver, site);
    const auto tick = [&](const Function& fn, const Instruction& ins) {
        if (!remaining_) throw ir::Error{7, fn.method->token, ins.il, "instruction limit", &graph.image()};
        --remaining_;
    };
    const auto construct = [&](Value input) -> Value {
        if (frames_.size() + 1 >= depth_) site.error(7, "value awaiter constructor depth");
        const auto& fn = graph.constructor();
        std::array<Value, 2> stack{};
        size_t n = 0;
        Value stored{0, Kind::Void};
        for (const auto& ins : fn.code) {
            tick(fn, ins);
            switch (ins.op) {
            case 0: break;
            case 0x02: case 0x03: case 0x0e: case 0xfe09:
                stack.at(n++) = ins.operand ? input : Value{0, Kind::TaskAwaiterAddress};
                break;
            case 0x71: {
                auto& top = stack.at(n - 1);
                if (top.kind != Kind::ValueTaskAddress) site.error(3, "invalid value task copy");
                top = read(top, site);
                if (top.kind != Kind::ValueTaskInt) site.error(3, "invalid value task load");
                if (top.high) (void)task_values_.get(top.bits);
                break;
            }
            case 0x7d: {
                if (n != 2 || stack[0].kind != Kind::TaskAwaiterAddress ||
                    stack[1].kind != Kind::ValueTaskInt || stored.kind != Kind::Void)
                    site.error(3, "invalid value awaiter store");
                stored = {stack[1].bits, Kind::TaskAwaiter, graph.output().token};
                stored.high = stack[1].high;
                stored.count = stack[1].count;
                n = 0;
                break;
            }
            case 0x2a:
                if (n || stored.kind != Kind::TaskAwaiter) site.error(3, "incomplete value awaiter");
                return stored;
            default: site.error(3, "invalid awaiter constructor instruction");
            }
        }
        site.error(3, "value awaiter constructor falls through");
    };

    Value top{};
    const auto& fn = graph.getter();
    for (const auto& ins : fn.code) {
        tick(fn, ins);
        switch (ins.op) {
        case 0: break;
        case 0x02: case 0x0e: case 0xfe09:
            top = receiver;
            break;
        case 0x73: {
#ifdef NOVACLR_BCL_AUDIT
            const auto event = [&](const char* action) {
                const auto* sha = graph.image().sha256.data();
                const auto& ctor = *graph.constructor().method;
                priority_linked(sha, fn.method->token, ins.il, ins.operand, sha,
                                ctor.token, ctor.type.c_str(), ctor.name.c_str(), action);
            };
            event("enter");
            try {
#endif
                top = construct(top);
#ifdef NOVACLR_BCL_AUDIT
            } catch (...) {
                event("unwind");
                throw;
            }
            event("return");
#endif
            break;
        }
        case 0x2a:
            if (top.kind != Kind::TaskAwaiter) site.error(3, "missing linked value awaiter");
            return top;
        default: site.error(3, "invalid value awaiter instruction");
        }
    }
    site.error(3, "value awaiter getter falls through");
}
