// The synchronous interpreter below operates on the decoded CoreLib
// instructions. Locations point only at fixed-size activation-local slots.
// Array and stack elements always use a checked relative offset.
#include "interp/arithmetic.h"

namespace novaclr::vm::typed {
namespace span_order {

enum class Tag { None, Numeric, Span, Address, Bytes, Place, Handle, RuntimeType, Box, Null, String, Literal, Resource, Exception, Pointer };

struct Slot {
    Tag tag = Tag::None;
    Kind kind = Kind::Void;
    uint64_t bits = 0;
    uint32_t region = 0;
    uint32_t count = 0;
    Slot* location = nullptr;
    static Slot number(Number n) { return {Tag::Numeric, n.kind, n.bits}; }
    static Slot integer(uint32_t value) { return number({Kind::I32, value}); }
    static Slot place(Slot& target) { return {Tag::Place, Kind::Void, 0, 0, 0, &target}; }
};

struct Activation {
    const Function& fn;
    std::vector<Slot> arguments;
    std::vector<Slot> locals;
    std::vector<Slot> stack;
    uint32_t il = 0;

    Activation(const Function& function, std::vector<Slot> args)
        : fn(function), arguments(std::move(args)), locals(fn.method->local_count) {
        stack.reserve(fn.method->max_stack);
    }
    [[noreturn]] void fail(int32_t status, const char* reason) const {
        throw ir::Error{status, fn.method->token, il, reason, fn.origin};
    }
    void require(bool ok) const {
        if (!ok) fail(3, "invalid linked span frame");
    }
    void push(Slot value) {
        require(stack.size() < fn.method->max_stack);
        stack.push_back(value);
    }
    Slot take() {
        require(!stack.empty());
        const auto result = stack.back();
        stack.pop_back();
        return result;
    }
    Slot pop(Tag tag) {
        const auto value = take();
        require(value.tag == tag);
        return value;
    }
    uint32_t i4() {
        const auto value = pop(Tag::Numeric);
        require(value.kind == Kind::I32);
        return static_cast<uint32_t>(value.bits);
    }
    void binary(uint32_t op) {
        const auto right = take();
        const auto left = take();
        if (left.tag == Tag::Numeric && right.tag == Tag::Numeric) {
            Number a{left.kind, left.bits}, b{right.kind, right.bits};
            if (a.kind == Kind::I64 && b.kind == Kind::I32 && (op == 0x58 || op == 0x59 || op == 0x5a)) {
                b = numeric_unary(0x6a, b);
            }
            push(Slot::number(numeric_binary(op, a, b)));
            return;
        }
        if (op == 0x58 && left.tag == Tag::Pointer && right.tag == Tag::Numeric) {
            require((right.kind == Kind::I32 || right.kind == Kind::I64) && right.bits <= UINT64_MAX - left.bits);
            auto next = left;
            next.bits += right.bits;
            push(next);
            return;
        }
        require((op == 0xfe01 || op == 0x33) &&
                ((left.tag == Tag::RuntimeType && right.tag == Tag::RuntimeType) ||
                 (left.tag == Tag::String && right.tag == Tag::String) ||
                 (left.tag == Tag::Box && right.tag == Tag::Null)));
        const bool equal = left.tag == right.tag && left.bits == right.bits;
        push(Slot::integer(op == 0xfe01 ? equal : !equal));
    }
};

}  // namespace span_order

struct LinkedSpanOrder::Run {
    using Slot = span_order::Slot;
    using Tag = span_order::Tag;
    using Activation = span_order::Activation;
    using Op = span_order::Op;
    const Graph& graph;
    const std::array<SpanOrderRegion, 2>& regions;
    uint64_t& remaining;
    Audit audit;
    const SpanOrderExceptions& exceptions;
    const NestedAudit* nested = nullptr;

    Slot element(uint64_t bits) const {
        const auto tag = graph.request.tag;
        return Slot::number({span_order::numeric(tag), linked_narrow(tag, bits)});
    }

    Slot indirect(Activation& f, Slot address) const {
        if (address.tag == Tag::Place) {
            f.require(address.location && address.location->tag == Tag::Numeric);
            return *address.location;
        }
        f.require(address.tag == Tag::Address && address.region < regions.size());
        const auto& view = regions[address.region];
        f.require(address.bits < view.count && view.read);
        const auto raw = view.read(static_cast<uint32_t>(address.bits));
        if (address.kind == Kind::Void) return element(raw);
        f.require(graph.search && address.kind == span_order::numeric(graph.search));
        return Slot::number({address.kind, linked_narrow(graph.search, raw)});
    }

    // Byte offsets can be unaligned and can straddle elements. A virtual
    // region is never exposed as a host pointer or read beyond either end.
    Slot read_bytes(Activation& f, Slot at, uint32_t length) const {
        // CompareOrdinalHelper reads the second code unit unconditionally
        // and compares a final odd-length pair as a word. Model the String
        // terminator and minimum two-cell allocation without reading outside
        // the pool. Unsafe byte views keep their exact original extent.
        const bool terminated = at.tag == Tag::Pointer && graph.ordinal();
        f.require((at.tag == Tag::Bytes || terminated) && at.region < regions.size() && length && length <= 8);
        const auto& view = regions[at.region];
        const auto stride = span_order::width(graph.request.tag);
        const auto cells = terminated ? std::max(2u, view.count + 1u) : view.count;
        const auto limit = uint64_t{cells} * stride;
        f.require(view.read && at.bits <= limit && length <= limit - at.bits);
        uint64_t raw = 0;
        uint64_t cell = 0;
        for (uint32_t i = 0; i < length; ++i) {
            const auto offset = at.bits + i;
            if (!i || !(offset % stride)) {
                const auto index = static_cast<uint32_t>(offset / stride);
                cell = index < view.count ? view.read(index) : 0;
            }
            raw |= ((cell >> (8 * (offset % stride))) & 0xffu) << (8 * i);
        }
        return Slot::number({length == 8 ? Kind::I64 : Kind::I32, raw});
    }

    void service(Activation& f, const Graph::Edge& edge) const {
        const auto kind = edge.kind;
        if (kind == Op::Resource) {
            const auto literal = f.pop(Tag::Literal);
            f.require(exceptions.resource && literal.bits && literal.bits <= graph.literals.size());
            const auto id = exceptions.resource(graph.core, *f.fn.method, f.il, graph.literals.at(literal.bits - 1));
            f.require(id != 0);
            f.push({Tag::Resource, Kind::String, id});
            return;
        }
        if (kind == Op::NewArgument) {
            const auto message = edge.target->parameter_count == 2 ? f.pop(Tag::Resource).bits : 0;
            const auto literal = f.pop(Tag::Literal);
            f.require(exceptions.argument && edge.exception && literal.bits && literal.bits <= graph.literals.size());
            const auto id = exceptions.argument(*f.fn.method, f.il, edge.exception,
                                                graph.literals.at(literal.bits - 1), static_cast<uint32_t>(message));
            f.require(id != 0);
            f.push({Tag::Exception, Kind::Exception, id});
            return;
        }
        if (kind == Op::ReadUnaligned) {
            f.push(read_bytes(f, f.pop(Tag::Bytes), edge.token));
            return;
        }
        if (kind == Op::AsBytes || kind == Op::AddBytes) {
            const auto width = span_order::width(graph.request.tag);
            const auto delta = kind == Op::AddBytes ? f.pop(Tag::Numeric) : Slot{};
            auto at = f.pop(kind == Op::AddBytes ? Tag::Bytes : Tag::Address);
            f.require(at.region < regions.size());
            if (kind == Op::AsBytes) {
                at.tag = Tag::Bytes;
                at.bits *= width;
            } else {
                f.require(delta.kind == Kind::I64 && delta.bits <= UINT64_MAX - at.bits);
                at.bits += delta.bits;
            }
            f.require(at.bits <= uint64_t{regions[at.region].count} * width);
            f.push(at);
            return;
        }
        if (kind == Op::HardwareUnavailable) {
            f.push(Slot::integer(0));
            return;
        }
        if (kind == Op::AsChar) {
            // Unsafe.As<T, char> retains the bounded address when T is Char.
            const auto value = f.pop(Tag::Address);
            f.require(value.region < regions.size() && value.bits <= regions[value.region].count);
            f.push(value);
            return;
        }
        if (kind == Op::Cast || kind == Op::Reinterpret) {
            f.require(graph.search && span_order::width(graph.request.tag) == span_order::width(graph.search));
            const auto numeric = span_order::numeric(graph.search);
            if (kind == Op::Cast) {
                const auto value = f.pop(Tag::Numeric);
                f.require(value.kind == numeric);
                f.push(Slot::number({numeric, linked_narrow(graph.search, value.bits)}));
            } else {
                auto value = f.pop(Tag::Address);
                value.kind = numeric;
                f.push(value);
            }
            return;
        }
        if (kind == Op::Bitwise) {
            f.push(Slot::integer(span_order::bitwise(graph.request.tag)));
            return;
        }
        if (kind == Op::Add) {
            const auto delta = f.pop(Tag::Numeric);
            auto address = f.pop(Tag::Address);
            f.require((delta.kind == Kind::I32 || delta.kind == Kind::I64) && address.region < regions.size());
            const uint64_t step = delta.kind == Kind::I32 ? numeric_unary(0x6a, {delta.kind, delta.bits}).bits
                                                          : delta.bits;
            address.bits += step;
            f.require(address.bits <= regions[address.region].count);
            f.push(address);
            return;
        }
        const auto address_tag = kind == Op::SameBytes ? Tag::Bytes : Tag::Address;
        const auto right = f.pop(address_tag);
        const auto left = f.pop(address_tag);
        f.require(left.region < regions.size() && right.region < regions.size());
        const auto& a = regions[left.region];
        const auto& b = regions[right.region];
        if (kind == Op::Less) {
            f.require(left.region == right.region);
            f.push(Slot::integer(left.bits < right.bits));
        } else {
            f.require(kind == Op::Same || kind == Op::SameBytes);
            const auto width = span_order::width(graph.request.tag);
            const auto scale = kind == Op::SameBytes ? 1u : width;
            f.push(Slot::integer(a.storage == b.storage && a.byte_start(width) + left.bits * scale ==
                                 b.byte_start(width) + right.bits * scale));
        }
    }

    void call(Activation& f, const Instruction& ins, const Graph::Edge& edge, uint32_t depth) {
        if (edge.kind == Op::Dead || !edge.target) f.fail(5, "unavailable span specialization");
        const auto& method = *edge.target;
        const auto record = [&](const char* event) {
            if (audit) audit(*f.fn.origin, *f.fn.method, ins, method, event);
            if (nested && *nested) (*nested)(*f.fn.method, ins, method, event);
        };
        if (edge.kind != Op::Body) {
            service(f, edge);
            record("service");
            return;
        }
        const bool instance = !(method.flags & 0x10);
        const bool construct = ins.op == 0x73;
        const uint32_t count = method.parameter_count + (instance ? 1u : 0u);
        std::vector<Slot> params(count);
        Slot result;
        if (construct) {
            f.require(instance && method.name == ".ctor");
            params.front() = Slot::place(result);
        }
        for (auto i = count; i > static_cast<uint32_t>(construct); --i) params[i - 1] = f.take();
        if (instance && ins.op == 0x6f && params.front().tag == Tag::String && !params.front().bits)
            f.fail(6, "System.NullReferenceException");
        record("enter");
        try {
            const auto returned = run(*edge.child, std::move(params), depth - 1);
            if (construct) {
                f.require(returned.tag == Tag::None && result.tag == Tag::Span);
                f.push(result);
            } else {
                f.require(returned.tag != Tag::None && returned.tag != Tag::Place);
                f.push(returned);
            }
        } catch (...) {
            record("unwind");
            throw;
        }
        record("return");
    }

    Slot run(const Graph::Body& node, std::vector<Slot> args, uint32_t depth) {
        Activation f(node.function, std::move(args));
        if (!depth) f.fail(7, "span extension call depth");
        uint32_t pc = 0;
        while (pc < node.function.code.size()) {
            const auto& edge = node.edges[pc];
            const auto& ins = node.function.code[pc++];
            f.il = ins.il;
            if (!remaining) f.fail(7, "span extension instruction budget");
            --remaining;
            const auto op = ins.op;
            const auto arg = ins.operand;
            switch (op) {
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                f.push(f.arguments.at(arg)); break;
            case 0x0f: f.push(Slot::place(f.arguments.at(arg))); break;
            case 0x10: f.arguments.at(arg) = f.take(); break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                f.push(f.locals.at(arg)); break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                f.locals.at(arg) = f.take(); break;
            case 0x12: f.push(Slot::place(f.locals.at(arg))); break;
            case 0x14: f.push({Tag::Null}); break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
            case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                f.push(Slot::integer(arg)); break;
            case 0x25: f.require(!f.stack.empty()); f.push(f.stack.back()); break;
            case 0x26: f.take(); break;
            case 0x28: case 0x6f: case 0x73: call(f, ins, edge, depth); break;
            case 0x2a:
                if (node.function.method->name == ".ctor") {
                    f.require(f.stack.empty());
                    return {};
                }
                f.require(f.stack.size() == 1 && f.stack.back().tag != Tag::Place);
                return f.take();
            case 0x2b: case 0x38: pc = ins.target; break;
            case 0x2c: case 0x2d: case 0x39: case 0x3a: {
                const auto test = f.take();
                f.require(test.tag == Tag::Numeric || test.tag == Tag::Box || test.tag == Tag::Null ||
                          test.tag == Tag::RuntimeType || test.tag == Tag::String);
                if ((test.tag == Tag::Box || test.bits != 0) == (op == 0x2d || op == 0x3a)) pc = ins.target;
                break;
            }
            case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33: case 0x34:
            case 0x35: case 0x36: case 0x37: case 0x3b: case 0x3c: case 0x3d: case 0x3e:
            case 0x3f: case 0x40: case 0x41: case 0x42: case 0x43: case 0x44:
                f.binary(op);
                if (f.i4()) pc = ins.target;
                break;
            case 0x45: {
                const auto which = f.i4();
                if (which < ins.targets.size()) pc = ins.targets[which];
                break;
            }
            case 0x47:
                if (!f.stack.empty() && f.stack.back().tag == Tag::Bytes) {
                    f.push(read_bytes(f, f.take(), 1));
                    break;
                }
                [[fallthrough]];
            case 0x46: case 0x48: case 0x49: case 0x4a: case 0x4b:
            case 0x4c: case 0x4e: case 0x4f: case 0x71:
                if (!f.stack.empty() && f.stack.back().tag == Tag::Pointer) {
                    f.require(op == 0x49 || op == 0x4a || op == 0x4c);
                    f.push(read_bytes(f, f.take(), op == 0x49 ? 2u : op == 0x4a ? 4u : 8u));
                } else {
                    f.push(indirect(f, f.take()));
                }
                break;
            case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5f: case 0x60: case 0xfe01: case 0xfe04:
                f.binary(op);
                break;
            case 0x68: case 0x69: case 0xd3: case 0xe0: {
                if (op == 0xe0 && graph.ordinal() && !f.stack.empty() && f.stack.back().tag == Tag::Address) {
                    auto value = f.take();
                    f.require(value.region < regions.size() && value.bits <= regions[value.region].count);
                    value.tag = Tag::Pointer;
                    value.bits *= span_order::width(graph.request.tag);
                    f.push(value);
                    break;
                }
                const auto n = f.pop(Tag::Numeric);
                f.push(Slot::number(numeric_unary(op == 0xd3 ? 0x6a : op == 0xe0 ? 0x6e : op, {n.kind, n.bits})));
                break;
            }
            case 0x72:
                f.require(edge.token && edge.token <= graph.literals.size());
                f.push({Tag::Literal, Kind::String, edge.token});
                break;
            case 0x7a: {
                const auto error = f.pop(Tag::Exception);
                f.require(exceptions.raise && error.bits && f.stack.empty());
                if (audit) audit(*f.fn.origin, *f.fn.method, ins, *f.fn.method, "throw");
                exceptions.raise(*f.fn.method, f.il, static_cast<uint32_t>(error.bits));
                f.fail(3, "String helper throw returned");
            }
            case 0x75: {
                const auto value = f.pop(Tag::RuntimeType);
                f.require(span_order::definition(graph.core, arg, "RuntimeType"));
                f.push(value);
                break;
            }
            case 0x7b: case 0x7c: {
                auto value = f.take();
                if (value.tag == Tag::Place) value = *value.location;
                if (edge.token == 4 || edge.token == 5 || edge.token == 6) {
                    f.require(value.tag == Tag::String && value.region < regions.size());
                    if (!value.bits) f.fail(6, "System.NullReferenceException");
                    if (edge.token == 4) f.push(Slot::integer(value.count));
                    else if (edge.token == 6) f.push(element(value.count ? regions[value.region].read(0) : 0));
                    else f.push({Tag::Address, Kind::Void, 0, value.region});
                } else if (edge.token == 3) {
                    f.require(value.tag == Tag::Handle);
                    f.push({Tag::RuntimeType, Kind::Void, value.bits});
                } else {
                    f.require(value.tag == Tag::Span);
                    if (edge.token == 1) {
                        value.tag = Tag::Address;
                        f.push(value);
                    } else {
                        f.require(edge.token == 2);
                        f.push(Slot::integer(value.count));
                    }
                }
                break;
            }
            case 0x7d: {
                auto value = f.take();
                const auto target = f.pop(Tag::Place);
                f.require(target.location && node.function.method->name == ".ctor");
                if (edge.token == 1) {
                    f.require(value.tag == Tag::Address && target.location->tag == Tag::None);
                    value.tag = Tag::Span;
                    value.count = 0;
                    *target.location = value;
                } else {
                    f.require(edge.token == 2 && target.location->tag == Tag::Span &&
                              value.kind == Kind::I32 && target.location->region < regions.size() &&
                              value.bits <= regions[target.location->region].count - target.location->bits);
                    target.location->count = static_cast<uint32_t>(value.bits);
                }
                break;
            }
            case 0x8c: {
                const auto value = f.pop(Tag::Numeric);
                f.require(value.kind == span_order::numeric(graph.request.tag));
                // This non-nullable box is observed only by a null test.
                f.push({Tag::Box, value.kind, 1});
                break;
            }
            case 0xd0:
                if (!edge.token) f.fail(5, "unresolved span type operand");
                f.push({Tag::Handle, Kind::Void, edge.token});
                break;
            case 0xfe15: *f.pop(Tag::Place).location = element(0); break;
            case 0xfe1c:
                f.require(edge.token == graph.element);
                f.push(Slot::integer(span_order::width(graph.request.tag)));
                break;
            default: f.fail(5, "unsupported span extension instruction");
            }
        }
        f.fail(3, "unterminated span extension");
    }
};

int32_t LinkedSpanOrder::invoke(const std::array<SpanOrderRegion, 2>& views, uint64_t item,
                                uint64_t& budget, uint32_t depth, Audit audit,
                                const SpanOrderExceptions& exceptions,
                                const std::array<uint32_t, 2>& bounds) const {
    Run run{*graph_, views, budget, audit, exceptions};
    const auto span = [&](uint32_t i) {
        if (request().strings()) return Run::Slot{Run::Tag::String, Kind::String, views[i].storage, i, views[i].count};
        return Run::Slot{Run::Tag::Span, Kind::Void, 0, i, views[i].count};
    };
    std::vector<Run::Slot> arguments{span(0), request().pair ? span(1) : run.element(item)};
    if (request().ranged()) {
        for (size_t i = 1; i < request().signature.parameters.size(); ++i)
            arguments.push_back(Run::Slot::integer(bounds.at(i - 1)));
    }
    const auto result = run.run(graph_->bodies.front(), std::move(arguments), depth);
    if (result.tag != Run::Tag::Numeric || result.kind != Kind::I32)
        throw ir::Error{3, root().method->token, 0, "invalid span result", root().origin};
    return interp::signed_bits(static_cast<uint32_t>(result.bits));
}

int32_t LinkedSpanOrder::equal_bytes(const std::array<SpanOrderRegion, 2>& views, uint64_t& budget,
                                     uint32_t depth, const NestedAudit& audit) const {
    const auto count = views[0].count;
    if (root().method->type != "System.SpanHelpers" || !graph_->byte_comparison ||
        !count || count != views[1].count || !views[0].read || !views[1].read)
        throw ir::Error{3, root().method->token, 0, "invalid equality regions", root().origin};
    const SpanOrderExceptions exceptions{};
    Run run{*graph_, views, budget, nullptr, exceptions, &audit};
    const auto result = run.run(graph_->bodies.front(),
        {{Run::Tag::Bytes, Kind::Void, 0, 0}, {Run::Tag::Bytes, Kind::Void, 0, 1},
         Run::Slot::number({Kind::I64, count})}, depth);
    if (result.tag != Run::Tag::Numeric || result.kind != Kind::I32 || result.bits > 1)
        throw ir::Error{3, root().method->token, 0, "invalid byte equality result", root().origin};
    return static_cast<int32_t>(result.bits);
}

}  // namespace novaclr::vm::typed
