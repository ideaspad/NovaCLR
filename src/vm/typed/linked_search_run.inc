// The verifier and interpreter use one transfer function. The verifier joins
// abstract evaluation stacks and follows both successors for runtime data.
// Capability and sizeof results are immutable for this closed graph.
struct LinkedListItem::Search::Execution {
    const Search& plan;
    Binder* binder;
    const interp::Options& options;
    interp::Result result{};
    Trace* trace = nullptr;
    IntLists* lists = nullptr;
    Storage* arrays = nullptr;
    uint32_t receiver = 0;
    uint32_t extent = 0;
    bool array = false;
    Predicate* callback = nullptr;
    const LinkedListItem* exception = nullptr;
    const ArrayStores* stores = nullptr;
    const std::vector<int32_t>* vector_i32 = nullptr;
    const std::vector<int32_t>* raw_ints = nullptr;

    struct Frame {
        Arguments args{};
        std::array<Word, stack_limit> stack{};
        std::array<Word, 15> locals{};
        size_t top = 0;
        Word pop(K expected) {
            require(top && stack[top - 1].kind == expected, "search stack mismatch");
            return stack[--top];
        }
        Word pop() {
            require(top, "empty search stack");
            return stack[--top];
        }
    };
    enum class Way { Next, Jump, Both, Return, Throw };

    void fail(int32_t status, const Method& method, uint32_t il, const char* reason) {
        result.status = status;
        result.method = &method;
        result.image = plan.nodes[plan.root].body.origin;
        result.il_offset = il;
        result.reason = reason;
    }

    void event(const Method& caller, const Instruction& site, const Method& method, const char* action) {
        if (trace) trace->at(trace->used++) = {&caller, &site, &method, action};
    }

    static uint32_t bits(Word word) { return static_cast<uint32_t>(word.value); }
    static int32_t number(Word word) { return static_cast<int32_t>(bits(word)); }

#include "vm/typed/linked_reverse_storage.inc"
#include "vm/typed/linked_search_floating.inc"

    Word intrinsic(Part part, const Arguments& args, const Method& caller, const Instruction& site) {
        switch (part) {
        case Bits: return {K::Integer, bitwise_element(static_cast<uint8_t>(plan.element)), true};
        case HasReferences: return {K::Integer, plan.references, true};
        case Read4: case Read8: case Write4: case Write8: return transfer(part, args, caller, site);
        case Sse: case Vector: case VectorWide: case Avx2: return {K::Integer, 0, true};
        case As: return args[0]; // The verified element and lane have the same width.
        case Cast:
            // Smaller arguments occupy an I4 stack slot. Unsafe.BitCast<T,U>
            // observes only the bytes in T, including for a negative SByte.
            if (plan.width() == 1) return {K::Integer, static_cast<uint8_t>(args[0].value)};
            if (plan.width() == 2) return {K::Integer, static_cast<uint16_t>(args[0].value)};
            return args[0];
        case First: return {K::Byref, 0};
        case Decrement:
            if (!binder && (args[0].value > extent || args[1].value > args[0].value))
                fail(3, caller, site.il, "invalid reverse byref subtraction");
            return {K::Byref, args[0].value - args[1].value};
        case AddressLess:
            if (!binder && (args[0].value > extent || args[1].value > extent))
                fail(3, caller, site.il, "invalid reverse address comparison");
            return {K::Integer, args[0].value < args[1].value};
        case Offset: case NativeOffset: case SignedOffset:
            if (!binder && (args[0].value > extent || args[1].value > extent - args[0].value))
                fail(3, caller, site.il, "invalid search byref offset");
            return {K::Byref, args[0].value + args[1].value};
        default: throw metadata::ParseError{5, 0, "invalid scalar search intrinsic"};
        }
    }

    Word call(Part id, size_t pc, Frame& frame, uint32_t depth) {
        const auto& node = plan.nodes[id];
        const auto& caller = *node.body.method;
        const auto& site = node.body.code[pc];
        if (binder && !node.edges[pc].target) binder->link(id, pc);
        const auto edge = node.edges[pc];
        require(edge.target, "unbound search call");
        const auto part = edge.part;
        const auto& method = *edge.target;
        if (part == Shift) {
            // Array.Copy takes five arguments. Both arrays are the same
            // receiver's _items, loaded by the checked List field projection.
            const auto length = bits(frame.pop(K::Integer));
            const auto destination = bits(frame.pop(K::Integer));
            frame.pop(K::Array);
            const auto source = bits(frame.pop(K::Integer));
            frame.pop(K::Array);
            require(!frame.top && id == RemoveRange && plan.shift, "invalid range removal move");
            if (!binder) {
                require(length && destination < source && source <= extent && length <= extent - source,
                        "invalid range removal extent");
                ArrayMove::Execution{*plan.shift, nullptr, lists, {receiver}, {receiver}, result, options, trace}
                    .start(caller, site, source, destination, length, depth);
            }
            return {};
        }
        Arguments args = plan.parameters(part);
        const bool instance = part < WholeArray || part == Erase || part == Invoke ||
                              part == ComparerIndex || part == FloatEquals;
        const auto count = method.parameter_count + static_cast<size_t>(instance);
        require(count <= args.size(), "invalid search parameter count");
        for (auto i = count; i; --i) args[i - 1] = frame.pop(args[i - 1].kind);
        if (part >= BadIndex && part <= BadArray) {
            require(!frame.top, "invalid search exception stack");
            if (binder) {
                binder->exception(id, pc, args);
                return {};
            }
            const auto& fault = *edge.fault;
            const bool null = part == BadArray;
            const bool pair = part == BadEnums;
            const auto initial = result.steps;
            auto limits = options;
            if (callback) limits.budget = initial + std::min(options.budget - initial, callback->remaining);
            Run{fault, nullptr, nullptr, result, limits, trace}.call(caller, site, null ? NullThrow : Throw, depth,
                null || pair || part == BadWindow ? Run::Value{Run::Tag::Number, bits(args[0])} : Run::Value{},
                pair ? Run::Value{Run::Tag::Number, bits(args[1])} : Run::Value{});
            if (callback) callback->remaining -= result.steps - initial;
            if (result.status == 6) exception = &fault;
            return {};
        }
        if (part == Invoke) {
            // No reference to the old backing array can be live across a call
            // which can replace it. All locals in these bodies are Int32.
            require(!frame.top, "residual operands across predicate invocation");
            if (binder) return {K::Integer};
            require(callback && args[0].value && !callback->missing, "invalid predicate receiver");
            if (depth >= options.max_depth) {
                fail(7, caller, site.il, "predicate call depth");
                return {};
            }
            const ir::Instruction call_site{ir::Op::Call, site.il, 0, 0, method.parameter_count, part, site.operand};
            if (options.on_safepoint) options.on_safepoint(options.user, caller, call_site, depth);
            event(caller, site, method, "service");
            if (trace && callback->flush) callback->flush(*trace);
            const auto value = callback->invoke(node.body, site, number(args[1]));
            return {K::Integer, static_cast<uint32_t>(value)};
        }
        if (part > BadArray) {
            event(caller, site, method, "service");
            return intrinsic(part, args, caller, site);
        }
        if (binder) {
            if (part == Erase || reverses(part)) return {};
            if (part == DefaultComparer) return {K::Comparer};
            if (part == EndianI8 || part == EndianU8) return {K::Wide};
            return {K::Integer, 0, part == Packed};
        }
        if (depth >= options.max_depth) {
            fail(7, caller, site.il, "search call depth");
            return {};
        }
        const ir::Instruction call_site{ir::Op::Call, site.il, 0, 0, method.parameter_count, part, site.operand};
        if (options.on_safepoint) options.on_safepoint(options.user, caller, call_site, depth);
        if (options.on_call) options.on_call(options.user, caller, call_site, method);
        event(caller, site, method, "enter");
        Word value;
        if (part == DefaultComparer) {
            value = default_comparer(caller, site, depth);
        } else if (part == Erase) {
            result = plan.erase->write(lists, receiver, number(args[1]), 0, Path::Runtime,
                                       options, trace, depth + 1, result.steps);
        } else {
            try {
                value = run(part, args, depth + 1);
            } catch (...) {
                event(caller, site, method, "unwind");
                throw;
            }
        }
        if (!result.status || result.status == 6)
            event(caller, site, method, result.status ? "unwind" : "return");
        return value;
    }

    Way step(Part id, size_t pc, Frame& frame, uint32_t depth, Word& output) {
        const auto& fn = plan.nodes[id].body;
        const auto& method = *fn.method;
        const auto& ins = fn.code[pc];
        require(!ins.is_volatile && !ins.tail && !ins.alignment &&
                ins.read_only == (id == ComparerIndex && ins.op == 0x8f) &&
                (!ins.constraint || ins.op == 0x28 || (id == ComparerIndex && ins.op == 0x6f)),
                "invalid search prefix");
        const auto push = [&](Word word) {
            // The unreachable vector arm has a larger declared maxstack. No
            // instruction in this scalar interpreter may exceed its own stack.
            require(word.kind != K::Empty && frame.top < method.max_stack && frame.top < frame.stack.size(),
                    "search stack overflow");
            frame.stack[frame.top++] = word;
        };
        const auto branch = [&](bool known, bool take) {
            if (binder && !known) return Way::Both;
            return take ? Way::Jump : Way::Next;
        };
        if (id == ComparerIndex && (ins.op == 0x8c || ins.op == 0x8f || ins.op == 0xa3)) {
            const auto value = comparer_operand(method, ins, frame);
            if (result.status) return Way::Throw;
            push(value);
            return Way::Next;
        }
        switch (ins.op) {
        case 0x0e:
            require(id == ComparerIndex && ins.operand == 4, "invalid comparer argument");
            push(frame.args[4]);
            break;
        case 0x4e: case 0x4f: {
            require(id == FloatEquals && ins.op == (plan.element == E::R4 ? 0x4eu : 0x4fu),
                    "wrong floating indirection");
            const auto at = frame.pop(K::Byref).value;
            if (!binder && at >= extent) {
                fail(3, method, ins.il, "invalid comparer byref");
                return Way::Throw;
            }
            push({K::Floating, binder ? 0 : load(static_cast<uint32_t>(at))});
            break;
        }
        case 0x02: case 0x03: case 0x04: case 0x05: push(frame.args.at(ins.operand)); break;
        case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
            require(ins.operand < method.local_count && (id != Scalar || !ins.operand), "invalid search local");
            push(frame.locals.at(ins.operand));
            break;
        case 0x12:
            require((id == Find || id == FindLast) && ins.operand == 1, "invalid search local address");
            push({K::Local, ins.operand});
            break;
        case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: {
            require(ins.operand < method.local_count && (id != Scalar || !ins.operand), "invalid search local");
            auto& local = frame.locals.at(ins.operand);
            local = frame.pop(local_kind(id, ins.operand));
            if (binder) local.known = false;
            break;
        }
        case 0x10:
            require(id == Scalar && ins.operand == 2, "invalid search argument store");
            frame.args[2] = frame.pop(K::Integer);
            if (binder) frame.args[2].known = false;
            break;
        case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
        case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
            push({K::Integer, ins.operand, true}); break;
        case 0x25:
            require(id == RemoveAll && frame.top, "invalid search dup");
            push(frame.stack[frame.top - 1]);
            break;
        case 0x28: case 0x6f: {
            const Word value = call(id, pc, frame, depth);
            const auto part = plan.nodes[id].edges[pc].part;
            if (result.status || (part >= BadIndex && part <= BadArray)) return Way::Throw;
            if (part != Erase && part != Shift && !reverses(part) && part != Write4 && part != Write8) push(value);
            break;
        }
        case 0x2a:
            if (id != RemoveRange && !reverses(id))
                output = frame.pop(id == EndianI8 || id == EndianU8 ? K::Wide : K::Integer);
            require(!frame.top, "leftover search return operands");
            return Way::Return;
        case 0x2b: case 0x38: return Way::Jump;
        case 0x2c: case 0x39: case 0x2d: case 0x3a: {
            const Word test = frame.pop();
            require(test.kind == K::Array || test.kind == K::Integer || test.kind == K::Match ||
                    test.kind == K::Native || test.kind == K::Box, "invalid search branch type");
            return branch(test.known, (test.value != 0) == (ins.op == 0x2d || ins.op == 0x3a));
        }
        case 0x2e: case 0x37:
        case 0x2f: case 0x3c: case 0x30: case 0x31: case 0x32: case 0x3f: case 0x33: case 0x36: {
            if (id == FloatEquals && ins.op == 0x33)
                return branch(false, float_compare(ins.op, frame));
            if (id == ReverseLane && (ins.op == 0x31 || ins.op == 0x32 || ins.op == 0x2f)) {
                const auto right = frame.pop(K::Native);
                const auto left = frame.pop(K::Native);
                const auto a = static_cast<intptr_t>(left.value);
                const auto b = static_cast<intptr_t>(right.value);
                return branch(left.known && right.known, ins.op == 0x31 ? a <= b : ins.op == 0x32 ? a < b : a >= b);
            }
            const auto right = frame.pop(K::Integer);
            const auto left = frame.pop(K::Integer);
            const auto op = ins.op;
            const bool take = op == 0x2e ? bits(left) == bits(right) :
                              op == 0x37 ? bits(left) < bits(right) :
                              op == 0x33 ? bits(left) != bits(right) :
                              op == 0x36 ? bits(left) <= bits(right) :
                              op == 0x30 ? number(left) > number(right) :
                              op == 0x31 ? number(left) <= number(right) :
                              op == 0x32 || op == 0x3f ? number(left) < number(right) : number(left) >= number(right);
            return branch(left.known && right.known, take);
        }
        case 0x58: case 0x59: {
            const auto right = frame.pop();
            require(right.kind == K::Integer || right.kind == K::Native ||
                    (id == EndianU8 && right.kind == K::Wide), "invalid search arithmetic type");
            auto left = frame.pop(right.kind);
            left.value = ins.op == 0x58 ? left.value + right.value : left.value - right.value;
            if (left.kind == K::Integer) left.value = bits(left);
            left.known = left.known && right.known;
            push(left);
            break;
        }
        case 0x5f: case 0x60: {
            require(id == EndianU4 || id == RotateLeft || id == RotateRight, "unexpected reverse bitwise operation");
            const auto right = bits(frame.pop(K::Integer));
            const auto left = bits(frame.pop(K::Integer));
            push({K::Integer, ins.op == 0x5f ? left & right : left | right});
            break;
        }
        case 0x62: case 0x64: {
            require(id == EndianU8 || id == RotateLeft || id == RotateRight, "unexpected reverse shift");
            const bool wide = id == EndianU8;
            const auto amount = bits(frame.pop(K::Integer)) & (wide ? 63u : 31u);
            const auto word = frame.pop(wide ? K::Wide : K::Integer);
            const auto value = ins.op == 0x62 ? word.value << amount : word.value >> amount;
            push({word.kind, wide ? value : static_cast<uint32_t>(value)});
            break;
        }
        case 0x6d: case 0x6e:
            require(id == EndianU8, "unexpected reverse conversion");
            push({ins.op == 0x6d ? K::Integer : K::Wide, bits(frame.pop(ins.op == 0x6d ? K::Wide : K::Integer))});
            break;
        case 0x69: push({K::Integer, bits(frame.pop(K::Native))}); break;
        case 0xd3:
            push({K::Native, static_cast<uint64_t>(static_cast<int64_t>(number(frame.pop(K::Integer))))});
            break;
        case 0x71: case 0x81: case 0xfe1c: {
            require(ins.op == 0xfe1c ? id == ArraySlice || id == ReverseSpan :
                    id == ReverseInner || (ins.op == 0x71 && id == Scalar), "unexpected search type operation");
            if (binder) {
                const auto type = metadata::read_type_spec(binder->core.pe, binder->t, ins.operand,
                                                           {0, id == Scalar ? 2u : 1u}).type;
                require(Binder::mvar(type), "invalid search element type");
            }
            if (ins.op == 0xfe1c) {
                push({K::Integer, plan.width(), true});
                break;
            }
            const bool write = ins.op == 0x81;
            uint64_t value = write ? frame.pop(K::Element).value : 0;
            const auto at = frame.pop(K::Byref).value;
            if (!binder) {
                if (at >= extent || (!array && id == ReverseInner &&
                                     at >= static_cast<uint32_t>(lists->length(receiver)))) {
                    fail(3, method, ins.il, "invalid search element address");
                    return Way::Throw;
                }
                if (write) store(static_cast<uint32_t>(at), value);
                else value = load(static_cast<uint32_t>(at));
            }
            if (!write) push({id == ReverseInner ? K::Element : plan.needle(), value});
            break;
        }
        case 0x7b:
            frame.pop(K::List);
            require(id < WholeArray && ins.operand, "invalid search field access");
            if (ins.operand == plan.size_field) {
                push({K::Integer, binder ? 0u : static_cast<uint32_t>(lists->length(receiver))});
            } else if ((id == RemoveAll || id == RemoveRange || id == ReverseRange) && ins.operand == plan.version_field) {
                push({K::Integer, binder ? 0u : lists->version(receiver)});
            } else {
                require(ins.operand == plan.items_field, "unknown search field");
                push({K::Array, 1, true});
            }
            break;
        case 0x7d: {
            require((id == RemoveAll || id == RemoveRange || id == ReverseRange) && ins.operand &&
                    (ins.operand == plan.version_field || (id != ReverseRange && ins.operand == plan.size_field)),
                    "invalid list field store");
            const auto value = bits(frame.pop(K::Integer));
            frame.pop(K::List);
            if (!binder) {
                auto storage = lists->add_storage(receiver);
                if (ins.operand == plan.version_field) storage.version = value;
                else {
                    require(value <= storage.data.size() && (id != RemoveRange || value < storage.count),
                            "invalid removal list size");
                    storage.count = value;
                }
            }
            break;
        }
        case 0xa3: case 0xa4: case 0xfe15: {
            require(plan.predicate() && (ins.op != 0xa4 || id == RemoveAll), "unexpected predicate element access");
            if (binder)
                require(variable(metadata::read_type_spec(binder->core.pe, binder->t, ins.operand, {1, 0}).type),
                        "invalid predicate element type");
            if (ins.op == 0xfe15) {
                const auto local = bits(frame.pop(K::Local));
                frame.locals.at(local) = {K::Integer, 0};
                break;
            }
            const auto value = ins.op == 0xa4 ? number(frame.pop(K::Integer)) : 0;
            const auto index = bits(frame.pop(K::Integer));
            frame.pop(K::Array);
            // The user predicate may have reallocated the list or shortened
            // its backing array. No element reference survives a callback.
            int32_t loaded = 0;
            if (!binder) {
                auto storage = lists->add_storage(receiver);
                if (index >= storage.data.size()) {
                    event(method, ins, method, "throw");
                    fail(6, method, ins.il, "System.IndexOutOfRangeException");
                    return Way::Throw;
                }
                if (ins.op == 0xa4) storage.data[index] = value;
                else loaded = storage.data[index];
            }
            if (ins.op == 0xa3) push({K::Integer, static_cast<uint32_t>(loaded)});
            break;
        }
        case 0x8e:
            frame.pop(K::Array);
            push({K::Native, extent});
            break;
        case 0xfe01: case 0xfe04: {
            if (id == IsNaN && ins.op == 0xfe01 && frame.top && frame.stack[frame.top - 1].kind == K::Floating) {
                push({K::Integer, float_compare(ins.op, frame)});
                break;
            }
            const auto type = id == Equal && ins.op == 0xfe01 ? plan.needle() : K::Integer;
            const auto right = frame.pop(type);
            const auto left = frame.pop(type);
            const bool same = type == K::Wide ? left.value == right.value : bits(left) == bits(right);
            push({K::Integer, ins.op == 0xfe01 ? same : number(left) < number(right),
                  left.known && right.known});
            break;
        }
        default: throw metadata::ParseError{5, 0, "unsupported scalar search instruction"};
        }
        return Way::Next;
    }

    Word run(Part id, const Arguments& args, uint32_t depth) {
        const auto& fn = plan.nodes[id].body;
        const auto& method = *fn.method;
        if (callback && callback->activation) callback->activation(&fn);
        struct Leave {
            Predicate* callback;
            ~Leave() { if (callback && callback->activation) callback->activation(nullptr); }
        } leave{callback};
        if (options.on_enter) options.on_enter(options.user, method, depth);
        Frame frame{args};
        size_t pc = 0;
        while (pc < fn.code.size()) {
            const auto& ins = fn.code[pc];
            if (result.steps >= options.budget || (callback && !callback->remaining) ||
                (trace && trace->used >= (1u << 20))) {
                fail(7, method, ins.il, "search execution limit");
                return {};
            }
            if (callback) --callback->remaining;
            ++result.steps;
            Word output;
            const auto way = step(id, pc, frame, depth, output);
            if (way == Way::Return) return output;
            if (way == Way::Throw) return {};
            if (way == Way::Jump) {
                if (ins.target <= pc && options.on_safepoint) {
                    const auto branch = ins.op == 0x30 ? ir::Op::Bgt : ir::Op::Bge;
                    const ir::Instruction poll{branch, ins.il, 0, 0, 0, static_cast<uint32_t>(ins.target)};
                    options.on_safepoint(options.user, method, poll, depth);
                }
                pc = ins.target;
            } else {
                ++pc;
            }
        }
        fail(3, method, static_cast<uint32_t>(method.il_size), "missing search return");
        return {};
    }

    void verify(Part id) {
        const auto& fn = plan.nodes[id].body;
        std::vector<Frame> states(fn.code.size());
        std::vector<bool> visited(fn.code.size());
        std::vector<size_t> pending;
        const auto merge = [&](size_t pc, const Frame& from) {
            require(pc < states.size(), "invalid search successor");
            auto& dest = states[pc];
            if (!visited[pc]) {
                visited[pc] = true;
                dest = from;
                pending.push_back(pc);
                return;
            }
            require(dest.top == from.top, "search stack height mismatch");
            bool changed = false;
            for (size_t i = 0; i < dest.top; ++i) {
                auto& slot = dest.stack[i];
                const auto& input = from.stack[i];
                require(slot.kind == input.kind, "invalid search stack join");
                if (slot.known && (!input.known || slot.value != input.value)) {
                    slot.known = false;
                    changed = true;
                }
            }
            for (size_t i = 0; i < dest.locals.size(); ++i) {
                if (dest.locals[i].kind != K::Empty && from.locals[i].kind == K::Empty) {
                    dest.locals[i] = {};
                    changed = true;
                }
            }
            if (changed) pending.push_back(pc);
        };
        merge(0, Frame{plan.parameters(id)});
        size_t returns = 0;
        while (!pending.empty()) {
            const auto pc = pending.back();
            pending.pop_back();
            auto state = states[pc];
            Word output;
            const auto way = step(id, pc, state, 1, output);
            if (way == Way::Jump || way == Way::Both) merge(fn.code[pc].target, state);
            if (way == Way::Next || way == Way::Both) merge(pc + 1, state);
            if (way == Way::Return) {
                ++returns;
                require(id != Packed || (output.known && !output.value), "inconsistent packed capability");
            }
        }
        require(returns, "search body has no reachable return");
    }
};

void LinkedListItem::Search::Binder::bind(Part id, const Method& method) {
    auto& node = plan.nodes.at(id);
    if (node.body.method) {
        require(node.body.method == &method && node.sealed, "recursive or inconsistent search call");
        return;
    }
    check(id, method);
    load(id, method);
    const interp::Options options;
    Execution{plan, this, options}.verify(id);
    node.sealed = true;
}

interp::Result LinkedListItem::execute_search(IntLists& lists, Storage& arrays, uint32_t receiver,
                                              uint64_t value, int32_t start, int32_t length,
                                              const interp::Options& options, Trace* trace,
                                              const LinkedListItem** fault, const ArrayStores* stores) const {
    if (fault) *fault = nullptr;
    if (trace) trace->used = 0;
    if (!search_ || predicate()) return {3, 0, &target(), 0, "expected search plan", 0, nullptr, false, &image()};
    Search::Execution execution{*search_, nullptr, options, {}, trace, &lists, &arrays, receiver};
    try {
        execution.array = array_search();
        execution.stores = stores;
        if (execution.array) {
            execution.extent = execution.array_extent();
        } else {
            const auto& data = lists.items(receiver, static_cast<uint8_t>(search_->element));
            execution.extent = static_cast<uint32_t>(data.size()) / (search_->element == E::R8 ? 2u : 1u);
        }
    } catch (const StorageError&) {
        execution.fail(3, target(), 0, "invalid search projection");
        return execution.result;
    }
    if (!options.max_depth) {
        execution.fail(7, target(), 0, "search call depth");
        return execution.result;
    }
    auto args = search_->parameters(search_->root);
    args[0].value = receiver;
    args[1].value = args[1].kind == Search::K::Wide ||
                    (args[1].kind == Search::K::Floating && search_->element == E::R8)
                        ? value : static_cast<uint32_t>(value);
    args[2].value = static_cast<uint32_t>(start);
    args[3].value = static_cast<uint32_t>(length);
    const auto returned = execution.run(search_->root, args, 1);
    if (fault) *fault = execution.exception;
    if (!execution.result.status) execution.result.value = Search::Execution::number(returned);
    return execution.result;
}

const Method* LinkedListItem::span_index_method() const {
    return search_ && search_->nodes[Search::Span].sealed ? search_->nodes[Search::Span].body.method : nullptr;
}

interp::Result LinkedListItem::execute_span_index_of(IntLists* lists, Storage* arrays, uint32_t receiver,
                                                     uint32_t offset, uint64_t value, int32_t length,
                                                     const interp::Options& options, Trace* trace) const {
    if (trace) trace->used = 0;
    if (!search_ || predicate() || !search_->nodes[Search::Span].sealed || search_->element != E::I4 ||
        (lists == nullptr) == (arrays == nullptr))
        return {3, 0, &target(), 0, "expected Int32 span search plan", 0, nullptr, false, &image()};
    Search::Execution execution{*search_, nullptr, options, {}, trace, lists, arrays, receiver};
    try {
        execution.array = arrays != nullptr;
        if (execution.array) {
            execution.extent = execution.array_extent();
        } else {
            const auto& data = lists->items(receiver, static_cast<uint8_t>(search_->element));
            execution.extent = static_cast<uint32_t>(data.size());
        }
    } catch (const StorageError&) {
        execution.fail(3, target(), 0, "invalid span search projection");
        return execution.result;
    }
    if (!options.max_depth) {
        execution.fail(7, target(), 0, "search call depth");
        return execution.result;
    }
    if (length < 0 || offset > execution.extent || static_cast<uint32_t>(length) > execution.extent - offset) {
        execution.fail(3, target(), 0, "invalid span search bounds");
        return execution.result;
    }
    auto args = search_->parameters(Search::Span);
    args[0].value = offset;
    args[1].value = static_cast<uint32_t>(value);
    args[2].value = static_cast<uint32_t>(length);
    const auto returned = execution.run(Search::Span, args, 1);
    if (!execution.result.status) execution.result.value = Search::Execution::number(returned);
    return execution.result;
}

interp::Result LinkedListItem::execute_raw_int_search(const std::vector<int32_t>& items, int32_t value,
                                                      int32_t start, int32_t length,
                                                      const interp::Options& options, Trace* trace,
                                                      uint32_t depth) const {
    if (trace) trace->used = 0;
    if (!search_ || !array_search() || search_->element != E::I4)
        return {3, 0, &target(), 0, "expected int array search plan", 0, nullptr, false, &image()};
    if (depth >= options.max_depth)
        return {7, 0, &target(), 0, "search call depth", 0, nullptr, false, &image()};
    Search::Execution execution{*search_, nullptr, options, {}, trace, nullptr, nullptr, 1};
    execution.array = true;
    execution.raw_ints = &items;
    execution.extent = static_cast<uint32_t>(items.size());
    auto args = search_->parameters(search_->root);
    args[0].value = 1;
    args[1].value = static_cast<uint32_t>(value);
    args[2].value = static_cast<uint32_t>(start);
    args[3].value = static_cast<uint32_t>(length);
    const auto returned = execution.run(search_->root, args, depth);
    if (!execution.result.status) execution.result.value = Search::Execution::number(returned);
    return execution.result;
}

interp::Result LinkedListItem::execute_predicate(IntLists& lists, uint32_t receiver,
                                                 int32_t start, int32_t length, Predicate& callback,
                                                 const interp::Options& options, Trace* trace) const {
    if (trace) trace->used = 0;
    if (!predicate() || (!callback.missing && !callback.invoke))
        return {3, 0, &target(), 0, "expected list predicate", 0, nullptr, false, &image()};
    Search::Execution execution{*search_, nullptr, options, {}, trace, &lists, nullptr, receiver};
    try {
        (void)lists.add_storage(receiver);
    } catch (const StorageError&) {
        execution.fail(3, target(), 0, "invalid predicate projection");
        return execution.result;
    }
    if (!options.max_depth) {
        execution.fail(7, target(), 0, "predicate call depth");
        return execution.result;
    }
    execution.callback = &callback;
    auto args = search_->parameters(search_->root);
    args[0].value = receiver;
    args[1].value = static_cast<uint32_t>(start);
    args[2].value = static_cast<uint32_t>(length);
    args.at(target().parameter_count).value = callback.missing ? 0u : 1u;
    const auto returned = execution.run(search_->root, args, 1);
    if (!execution.result.status) execution.result.value = Search::Execution::number(returned);
    return execution.result;
}
