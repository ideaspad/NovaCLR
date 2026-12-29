// Included by linked_scalar.cpp. Synchronous bounded interpreter executing
// verified .NET 10.0.14 CoreLib IL for System.Guid.
#include "interp/arithmetic.h"

#include <cstring>

namespace novaclr::vm::typed {
namespace guid_il {

enum class Tag : uint8_t {
    None,
    Numeric,
    Guid,
    GuidPlace,
    IntWordRef,
    GuidByteRef,
    ByteArray,
    ByteSpan,
    ByteRef,
    GuidSpan,
    OutIntRef,
    Object,
    String,
    Exception,
    Handle,
    RuntimeType,
    Native,
    SpanPlace,
    NativePlace
};

struct Slot {
    Tag tag = Tag::None;
    Kind kind = Kind::Void;
    uint64_t bits = 0;
    uint32_t extra = 0;
    bool flag = false;
    GuidBytes guid{};
    Slot* place = nullptr;
    const GuidBuffer* buffer = nullptr;

    static Slot i32(uint32_t value) { return {Tag::Numeric, Kind::I32, value}; }
    static Slot i64(uint64_t value) { return {Tag::Numeric, Kind::I64, value}; }
    static Slot number(Number n) { return {Tag::Numeric, n.kind, n.bits}; }
    static Slot guid_val(const GuidBytes& b) {
        Slot s;
        s.tag = Tag::Guid;
        s.guid = b;
        return s;
    }
    static Slot guid_ref(Slot& target) {
        Slot s;
        s.tag = Tag::GuidPlace;
        s.place = &target;
        return s;
    }
};

inline uint32_t read_le32(const GuidBytes& b, size_t off) {
    return uint32_t{b[off]} | (uint32_t{b[off + 1]} << 8) |
           (uint32_t{b[off + 2]} << 16) | (uint32_t{b[off + 3]} << 24);
}

inline uint16_t read_le16(const GuidBytes& b, size_t off) {
    return static_cast<uint16_t>(uint32_t{b[off]} | (uint32_t{b[off + 1]} << 8));
}

inline void write_le32(GuidBytes& b, size_t off, uint32_t v) {
    b[off] = static_cast<uint8_t>(v);
    b[off + 1] = static_cast<uint8_t>(v >> 8);
    b[off + 2] = static_cast<uint8_t>(v >> 16);
    b[off + 3] = static_cast<uint8_t>(v >> 24);
}

inline void write_le16(GuidBytes& b, size_t off, uint16_t v) {
    b[off] = static_cast<uint8_t>(v);
    b[off + 1] = static_cast<uint8_t>(v >> 8);
}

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
        if (!ok) fail(3, "invalid linked Guid frame");
    }

    void push(const Slot& value) {
        require(stack.size() < fn.method->max_stack);
        stack.push_back(value);
    }

    Slot take() {
        require(!stack.empty());
        Slot result = stack.back();
        stack.pop_back();
        return result;
    }

    Slot pop(Tag tag) {
        Slot value = take();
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
        if (left.tag == Tag::Native && right.tag == Tag::Numeric && right.kind == Kind::I64 && op == 0x5f) {
            push(Slot::i64(left.bits & right.bits));
            return;
        }
        require(left.tag == Tag::Numeric && right.tag == Tag::Numeric);
        Number a{left.kind, left.bits}, b{right.kind, right.bits};
        try {
            push(Slot::number(numeric_binary(op, a, b)));
        } catch (const StorageError& e) {
            fail(e.status, e.reason);
        }
    }
};

}  // namespace guid_il

struct LinkedGuid::Run {
    using Slot = guid_il::Slot;
    using Tag = guid_il::Tag;
    using Activation = guid_il::Activation;
    using Op = guid_il::Op;
    using FieldOp = guid_il::FieldOp;

    const Graph& graph;
    std::deque<GuidBuffer> buffers;
    const GuidObject& object;
    uint64_t& remaining;
    Audit audit;
    const GuidHost& host;

    Slot& deref_guid(Activation& f, const Slot& target) const {
        f.require(target.tag == Tag::GuidPlace && target.place && target.place->tag == Tag::Guid);
        return *target.place;
    }

    const GuidBytes& guid_of(Activation& f, const Slot& value) const {
        if (value.tag == Tag::Guid) return value.guid;
        return deref_guid(f, value).guid;
    }

    uint32_t read_guid_field(Activation& f, const GuidBytes& g, FieldOp field) const {
        switch (field) {
        case FieldOp::GuidA: return guid_il::read_le32(g, 0);
        case FieldOp::GuidB: {
            const uint16_t raw = guid_il::read_le16(g, 4);
            const int32_t sx = static_cast<int32_t>((raw ^ 0x8000u)) - 32768;
            return static_cast<uint32_t>(sx);
        }
        case FieldOp::GuidC: {
            const uint16_t raw = guid_il::read_le16(g, 6);
            const int32_t sx = static_cast<int32_t>((raw ^ 0x8000u)) - 32768;
            return static_cast<uint32_t>(sx);
        }
        case FieldOp::GuidD: return g[8];
        case FieldOp::GuidE: return g[9];
        case FieldOp::GuidF: return g[10];
        case FieldOp::GuidG: return g[11];
        case FieldOp::GuidH: return g[12];
        case FieldOp::GuidI: return g[13];
        case FieldOp::GuidJ: return g[14];
        case FieldOp::GuidK: return g[15];
        default: f.fail(3, "invalid Guid field read");
        }
    }

    void write_guid_field(Activation& f, GuidBytes& g, FieldOp field, uint32_t val) const {
        switch (field) {
        case FieldOp::GuidA: guid_il::write_le32(g, 0, val); return;
        case FieldOp::GuidB: guid_il::write_le16(g, 4, static_cast<uint16_t>(val)); return;
        case FieldOp::GuidC: guid_il::write_le16(g, 6, static_cast<uint16_t>(val)); return;
        case FieldOp::GuidD: g[8] = static_cast<uint8_t>(val); return;
        case FieldOp::GuidE: g[9] = static_cast<uint8_t>(val); return;
        case FieldOp::GuidF: g[10] = static_cast<uint8_t>(val); return;
        case FieldOp::GuidG: g[11] = static_cast<uint8_t>(val); return;
        case FieldOp::GuidH: g[12] = static_cast<uint8_t>(val); return;
        case FieldOp::GuidI: g[13] = static_cast<uint8_t>(val); return;
        case FieldOp::GuidJ: g[14] = static_cast<uint8_t>(val); return;
        case FieldOp::GuidK: g[15] = static_cast<uint8_t>(val); return;
        default: f.fail(3, "invalid Guid field write");
        }
    }

    void service(Activation& f, const Graph::Edge& edge) {
        switch (edge.kind) {
        case Op::UnsafeAsRefInt: {
            const auto ref = f.pop(Tag::IntWordRef);
            f.require(ref.place && ref.place->tag == Tag::Guid && ref.bits < 4);
            f.push(ref);
            return;
        }
        case Op::UnsafeAsRefGuid: {
            const auto ref = f.pop(Tag::GuidPlace);
            f.require(ref.place && ref.place->tag == Tag::Guid);
            f.push(ref);
            return;
        }
        case Op::UnsafeAddInt: {
            const auto delta = f.i4();
            auto ref = f.pop(Tag::IntWordRef);
            f.require(ref.place && ref.place->tag == Tag::Guid && delta < 4 && ref.bits <= 3 - delta);
            ref.bits += delta;
            f.push(ref);
            return;
        }
        case Op::UnsafeAsGuidToByte: {
            const auto ref = f.pop(Tag::GuidPlace);
            f.require(ref.place && ref.place->tag == Tag::Guid);
            Slot out;
            out.tag = Tag::GuidByteRef;
            out.place = ref.place;
            out.bits = 0;
            out.extra = 16;
            f.push(out);
            return;
        }
        case Op::UnsafeReadGuid: {
            const auto src = f.take();
            GuidBytes out{};
            if (src.tag == Tag::GuidByteRef) {
                f.require(src.place && src.place->tag == Tag::Guid && src.bits == 0 && src.extra >= 16);
                out = src.place->guid;
            } else {
                f.require(src.tag == Tag::ByteRef && src.buffer && src.buffer->read &&
                          src.bits <= src.buffer->length && src.buffer->length - src.bits >= 16);
                for (uint32_t i = 0; i < 16; ++i) {
                    out[i] = src.buffer->read(static_cast<uint32_t>(src.bits) + i);
                }
            }
            f.push(Slot::guid_val(out));
            return;
        }
        case Op::UnsafeWriteGuid: {
            const auto val = f.pop(Tag::Guid);
            const auto dst = f.pop(Tag::ByteRef);
            f.require(dst.buffer && dst.buffer->writable && dst.buffer->write &&
                      dst.bits <= dst.buffer->length && dst.buffer->length - dst.bits >= 16);
            for (uint32_t i = 0; i < 16; ++i) {
                dst.buffer->write(static_cast<uint32_t>(dst.bits) + i, val.guid[i]);
            }
            return;
        }
        case Op::IsReferenceOrContains:
            f.push(Slot::i32(0));
            return;
        case Op::GetArrayDataRef: {
            const auto arr = f.pop(Tag::ByteArray);
            f.require(arr.buffer != nullptr);
            Slot ref;
            ref.tag = Tag::ByteRef;
            ref.buffer = arr.buffer;
            ref.bits = 0;
            f.push(ref);
            return;
        }
        case Op::Vector128Unavailable:
            f.push(Slot::i32(0));
            return;
        case Op::ResourceString: {
            const auto key = f.pop(Tag::String);
            f.require(host.resource && key.extra && key.extra <= graph.literals.size());
            const auto id = host.resource(graph.core, *f.fn.method, f.il, graph.literals.at(key.extra - 1));
            f.require(id != 0);
            Slot out;
            out.tag = Tag::String;
            out.bits = id;
            f.push(out);
            return;
        }
        case Op::FormatString: {
            const auto arg = f.pop(Tag::String);
            const auto fmt = f.pop(Tag::String);
            f.require(host.format && fmt.bits && arg.bits);
            const auto id = host.format(static_cast<uint32_t>(fmt.bits), static_cast<uint32_t>(arg.bits));
            f.require(id != 0);
            Slot out;
            out.tag = Tag::String;
            out.bits = id;
            f.push(out);
            return;
        }
        case Op::NewArgumentException: {
            const auto param = f.pop(Tag::String);
            const auto msg = f.pop(Tag::String);
            f.require(host.make_exception && msg.bits && param.bits);
            const auto id = host.make_exception(*f.fn.method, f.il, "System.ArgumentException",
                                                static_cast<uint32_t>(msg.bits),
                                                static_cast<uint32_t>(param.bits), true);
            f.require(id != 0);
            Slot out;
            out.tag = Tag::Exception;
            out.bits = id;
            f.push(out);
            return;
        }
        case Op::NewArgumentNullException: {
            const auto param = f.pop(Tag::String);
            f.require(host.make_exception && param.bits);
            const auto id = host.make_exception(*f.fn.method, f.il, "System.ArgumentNullException",
                                                static_cast<uint32_t>(param.bits), 0u, false);
            f.require(id != 0);
            Slot out;
            out.tag = Tag::Exception;
            out.bits = id;
            f.push(out);
            return;
        }
        default:
            f.fail(5, "unavailable Guid service");
        }
    }

    void call(Activation& f, const Instruction& ins, const Graph::Edge& edge, uint32_t depth) {
        if (edge.kind == Op::Dead || !edge.target) f.fail(5, "unavailable Guid specialization");
        const auto& method = *edge.target;
        const auto record = [&](const char* event) {
            if (audit) audit(*f.fn.origin, *f.fn.method, ins, method, event);
        };
        if (edge.kind != Op::Body) {
            service(f, edge);
            record("service");
            return;
        }
        const bool instance = !(method.flags & 0x10u);
        const bool construct = ins.op == 0x73;
        const uint32_t count = method.parameter_count + (instance ? 1u : 0u);
        std::vector<Slot> params(count);
        Slot created;
        if (construct) {
            f.require(instance && method.name == ".ctor");
            if (method.type == "System.Guid") {
                created = Slot::guid_val({});
                params.front() = Slot::guid_ref(created);
            } else if (method.type == "System.ReadOnlySpan`1" || method.type == "System.Span`1") {
                created.tag = Tag::None;
                params.front().tag = Tag::SpanPlace;
                params.front().place = &created;
            } else if (method.type == "System.Runtime.CompilerServices.TypeHandle") {
                created.tag = Tag::Native;
                params.front().tag = Tag::NativePlace;
                params.front().place = &created;
            } else {
                f.fail(5, "unsupported Guid nested constructor");
            }
        }
        for (uint32_t i = count; i > static_cast<uint32_t>(construct); --i) params[i - 1] = f.take();
        record("enter");
        try {
            const auto returned = run(*edge.child, std::move(params), depth - 1);
            if (construct) {
                f.require(returned.tag == Tag::None && created.tag != Tag::None);
                f.push(created);
            } else if (returned.tag != Tag::None) {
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
        if (!depth) f.fail(7, "Guid call depth");
        uint32_t pc = 0;
        while (pc < node.function.code.size()) {
            const auto& edge = node.edges[pc];
            const auto& ins = node.function.code[pc++];
            f.il = ins.il;
            if (!remaining) f.fail(7, "Guid instruction budget");
            --remaining;
            const auto op = ins.op;
            const auto arg = ins.operand;
            switch (op) {
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                f.push(f.arguments.at(arg));
                break;
            case 0x0f: {
                auto& slot = f.arguments.at(arg);
                if (slot.tag == Tag::Guid) {
                    f.push(Slot::guid_ref(slot));
                } else if (slot.tag == Tag::ByteSpan || slot.tag == Tag::GuidSpan) {
                    Slot ref;
                    ref.tag = Tag::SpanPlace;
                    ref.place = &slot;
                    f.push(ref);
                } else if (slot.tag == Tag::Handle) {
                    f.push(slot);
                } else {
                    f.fail(3, "invalid ldarga in Guid IL");
                }
                break;
            }
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                f.push(f.locals.at(arg));
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                f.locals.at(arg) = f.take();
                break;
            case 0x12: {
                auto& slot = f.locals.at(arg);
                if (slot.tag == Tag::None) slot = Slot::guid_val({});
                if (slot.tag == Tag::Guid) {
                    f.push(Slot::guid_ref(slot));
                } else if (slot.tag == Tag::Native) {
                    Slot ref;
                    ref.tag = Tag::NativePlace;
                    ref.place = &slot;
                    f.push(ref);
                } else {
                    f.fail(3, "invalid ldloca in Guid IL");
                }
                break;
            }
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
            case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                f.push(Slot::i32(arg));
                break;
            case 0x25:
                f.require(!f.stack.empty());
                f.push(f.stack.back());
                break;
            case 0x26:
                f.take();
                break;
            case 0x28: case 0x6f: case 0x73:
                call(f, ins, edge, depth);
                break;
            case 0x2a:
                if (f.stack.empty()) return {};
                f.require(f.stack.size() == 1);
                return f.take();
            case 0x2b: case 0x38:
                pc = ins.target;
                break;
            case 0x2c: case 0x2d: case 0x39: case 0x3a: {
                const auto test = f.take();
                bool truthy = false;
                if (test.tag == Tag::Numeric) truthy = test.bits != 0;
                else if (test.tag == Tag::ByteArray) truthy = test.buffer && test.buffer->id != 0;
                else if (test.tag == Tag::Object) truthy = !test.flag; // flag==true means null
                else f.fail(3, "invalid branch operand in Guid IL");
                if (truthy == (op == 0x2d || op == 0x3a)) pc = ins.target;
                break;
            }
            case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33: case 0x34:
            case 0x35: case 0x36: case 0x37: case 0x3b: case 0x3c: case 0x3d: case 0x3e:
            case 0x3f: case 0x40: case 0x41: case 0x42: case 0x43: case 0x44:
                f.binary(op);
                if (f.i4()) pc = ins.target;
                break;
            case 0x4a: {
                const auto ref = f.pop(Tag::IntWordRef);
                f.require(ref.place && ref.place->tag == Tag::Guid && ref.bits < 4);
                f.push(Slot::i32(guid_il::read_le32(ref.place->guid, static_cast<size_t>(ref.bits) * 4)));
                break;
            }
            case 0x54: {
                const auto val = f.i4();
                const auto ref = f.pop(Tag::OutIntRef);
                f.require(host.write_out_int != nullptr);
                host.write_out_int(interp::signed_bits(val));
                (void)ref;
                break;
            }
            case 0x58: case 0x59: case 0x5f: case 0x60: case 0x61:
            case 0x62: case 0x63: case 0x64: case 0xd8:
            case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05:
                f.binary(op);
                break;
            case 0x68: case 0x69: case 0xd1: case 0xd3: case 0xe0: {
                const auto n = f.pop(Tag::Numeric);
                const uint32_t mapped = op == 0xd3 ? 0x6au : op == 0xe0 ? 0x6eu : op;
                try {
                    f.push(Slot::number(numeric_unary(mapped, {n.kind, n.bits})));
                } catch (const StorageError& e) {
                    f.fail(e.status, e.reason);
                }
                break;
            }
            case 0x71: {
                const auto src = f.pop(Tag::GuidPlace);
                f.push(Slot::guid_val(deref_guid(f, src).guid));
                break;
            }
            case 0x72: {
                f.require(host.intern && edge.token && edge.token <= graph.literals.size());
                const auto id = host.intern(graph.literals.at(edge.token - 1));
                f.require(id != 0);
                Slot s;
                s.tag = Tag::String;
                s.bits = id;
                s.extra = edge.token;
                f.push(s);
                break;
            }
            case 0x75: {
                const auto value = f.pop(Tag::Object);
                Slot out;
                out.tag = Tag::Object;
                // isinst Guid yields null unless the live object is a boxed Guid.
                out.flag = value.flag || !object.is_guid;
                f.push(out);
                break;
            }
            case 0x7a: {
                const auto error = f.pop(Tag::Exception);
                f.require(host.raise && error.bits);
                if (audit) audit(*f.fn.origin, *f.fn.method, ins, *f.fn.method, "throw");
                host.raise(*f.fn.method, f.il, static_cast<uint32_t>(error.bits));
                f.fail(3, "Guid throw returned");
            }
            case 0x7b: {
                const auto target = f.take();
                if (edge.field == FieldOp::TypeField) {
                    f.require(target.tag == Tag::Handle && target.bits == graph.byte_type_id);
                    Slot out;
                    out.tag = Tag::RuntimeType;
                    out.bits = target.bits;
                    f.push(out);
                    break;
                }
                if (edge.field == FieldOp::NativeField) {
                    f.require(target.tag == Tag::RuntimeType && target.bits == graph.byte_type_id);
                    Slot out;
                    out.tag = Tag::Native;
                    out.bits = target.bits;
                    f.push(out);
                    break;
                }
                if (edge.field == FieldOp::AddressField) {
                    f.require(target.tag == Tag::NativePlace && target.place && target.place->tag == Tag::Native &&
                              target.place->bits == graph.byte_type_id);
                    f.push(*target.place);
                    break;
                }
                if (edge.field == FieldOp::TableFlags) {
                    f.require(target.tag == Tag::Native && target.bits == graph.byte_type_id);
                    // System.Byte derives from System.ValueType. Project only the
                    // MethodTable value-type flag read by MethodTable.get_IsValueType IL.
                    f.push(Slot::i32(0x00040000u));
                    break;
                }
                if (edge.field == FieldOp::SpanLength) {
                    f.require(target.tag == Tag::SpanPlace && target.place &&
                              (target.place->tag == Tag::ByteSpan || target.place->tag == Tag::GuidSpan));
                    f.push(Slot::i32(target.place->extra));
                    break;
                }
                if (edge.field == FieldOp::SpanReference) {
                    f.require(target.tag == Tag::SpanPlace && target.place);
                    if (target.place->tag == Tag::GuidSpan) {
                        f.require(target.place->place && target.place->place->tag == Tag::Guid);
                        f.push(Slot::guid_ref(*target.place->place));
                    } else {
                        f.require(target.place->tag == Tag::ByteSpan);
                        if (target.place->flag) {
                            Slot ref;
                            ref.tag = Tag::GuidByteRef;
                            ref.place = target.place->place;
                            ref.bits = target.place->bits;
                            ref.extra = target.place->extra;
                            f.push(ref);
                        } else {
                            Slot ref;
                            ref.tag = Tag::ByteRef;
                            ref.buffer = target.place->buffer;
                            ref.bits = target.place->bits;
                            f.push(ref);
                        }
                    }
                    break;
                }
                f.push(Slot::i32(read_guid_field(f, guid_of(f, target), edge.field)));
                break;
            }
            case 0x7c: {
                f.require(edge.field == FieldOp::GuidA);
                const auto target = f.pop(Tag::GuidPlace);
                f.require(target.place && target.place->tag == Tag::Guid);
                Slot ref;
                ref.tag = Tag::IntWordRef;
                ref.place = target.place;
                ref.bits = 0;
                f.push(ref);
                break;
            }
            case 0x7d: {
                const auto value = f.take();
                const auto target = f.take();
                if (edge.field == FieldOp::AddressField) {
                    f.require(target.tag == Tag::NativePlace && target.place && value.tag == Tag::Native);
                    *target.place = value;
                    break;
                }
                if (edge.field == FieldOp::SpanReference) {
                    f.require(target.tag == Tag::SpanPlace && target.place);
                    if (value.tag == Tag::GuidPlace) {
                        target.place->tag = Tag::GuidSpan;
                        target.place->place = value.place;
                        target.place->extra = 0;
                    } else if (value.tag == Tag::GuidByteRef) {
                        target.place->tag = Tag::ByteSpan;
                        target.place->flag = true;
                        target.place->place = value.place;
                        target.place->bits = value.bits;
                        target.place->extra = 0;
                    } else {
                        f.require(value.tag == Tag::ByteRef);
                        target.place->tag = Tag::ByteSpan;
                        target.place->flag = false;
                        target.place->buffer = value.buffer;
                        target.place->bits = value.bits;
                        target.place->extra = 0;
                    }
                    break;
                }
                if (edge.field == FieldOp::SpanLength) {
                    f.require(target.tag == Tag::SpanPlace && target.place && value.tag == Tag::Numeric &&
                              value.kind == Kind::I32);
                    const uint32_t len = static_cast<uint32_t>(value.bits);
                    if (target.place->tag == Tag::GuidSpan) {
                        f.require(len == 1);
                        target.place->extra = len;
                    } else {
                        f.require(target.place->tag == Tag::ByteSpan);
                        const uint32_t limit = target.place->flag ? 16u :
                            (target.place->buffer ? target.place->buffer->length : 0u);
                        f.require(target.place->bits <= limit && len <= limit - target.place->bits);
                        target.place->extra = len;
                    }
                    break;
                }
                f.require(value.tag == Tag::Numeric && value.kind == Kind::I32);
                write_guid_field(f, deref_guid(f, target).guid, edge.field, static_cast<uint32_t>(value.bits));
                break;
            }
            case 0x7e:
                f.require(edge.field == FieldOp::IsLittleEndian);
                // Windows x64 and Wasm32 targets are little-endian.
                f.push(Slot::i32(1));
                break;
            case 0x81: {
                const auto value = f.pop(Tag::Guid);
                const auto target = f.pop(Tag::GuidPlace);
                deref_guid(f, target).guid = value.guid;
                break;
            }
            case 0x8d: {
                const auto count = f.i4();
                f.require(host.alloc_bytes != nullptr);
                buffers.push_back(host.alloc_bytes(interp::signed_bits(count)));
                Slot arr;
                arr.tag = Tag::ByteArray;
                arr.buffer = &buffers.back();
                f.push(arr);
                break;
            }
            case 0x8e: {
                const auto arr = f.pop(Tag::ByteArray);
                if (!arr.buffer || !arr.buffer->id) f.fail(6, "System.NullReferenceException");
                f.push(Slot::i64(arr.buffer->length));
                break;
            }
            case 0x91: {
                const auto index = f.i4();
                const auto arr = f.pop(Tag::ByteArray);
                if (!arr.buffer || !arr.buffer->id) f.fail(6, "System.NullReferenceException");
                if (index >= arr.buffer->length) f.fail(6, "System.IndexOutOfRangeException");
                f.require(arr.buffer->read != nullptr);
                f.push(Slot::i32(arr.buffer->read(index)));
                break;
            }
            case 0xa5: {
                const auto value = f.pop(Tag::Object);
                if (value.flag) f.fail(6, "System.NullReferenceException");
                if (!object.is_guid) f.fail(6, "System.InvalidCastException");
                f.push(Slot::guid_val(object.guid));
                break;
            }
            case 0xd0: {
                f.require(edge.token != 0);
                Slot h;
                h.tag = Tag::Handle;
                h.bits = edge.token;
                f.push(h);
                break;
            }
            case 0xfe15: {
                const auto target = f.pop(Tag::SpanPlace);
                f.require(target.place != nullptr);
                target.place->tag = Tag::ByteSpan;
                target.place->flag = false;
                target.place->buffer = nullptr;
                target.place->bits = 0;
                target.place->extra = 0;
                break;
            }
            case 0xfe1c:
                f.require(edge.token == 16);
                f.push(Slot::i32(16));
                break;
            default:
                f.fail(5, "unsupported Guid instruction");
            }
        }
        f.fail(3, "unterminated Guid body");
    }
};

GuidValueResult LinkedGuid::invoke(GuidBytes& self, const std::vector<uint32_t>& scalars,
                                   const std::vector<GuidBytes>& guids,
                                   const std::vector<GuidBuffer>& input_buffers,
                                   const GuidObject& object,
                                   uint64_t& budget, uint32_t depth,
                                   Audit audit, const GuidHost& host) const {
    Run run{*graph_, {}, object, budget, audit, host};
    for (const auto& buf : input_buffers) run.buffers.push_back(buf);
    Run::Slot self_slot = Run::Slot::guid_val(self);
    std::vector<Run::Slot> args;
    const auto& sig = graph_->request.signature;
    args.reserve(sig.parameters.size() + (sig.instance ? 1u : 0u));
    if (sig.instance) args.push_back(Run::Slot::guid_ref(self_slot));
    size_t si = 0, gi = 0, bi = 0;
    for (const auto& param : sig.parameters) {
        switch (param.kind) {
        case Kind::I32:
            args.push_back(Run::Slot::i32(scalars.at(si++)));
            break;
        case Kind::GuidValue:
            args.push_back(Run::Slot::guid_val(guids.at(gi++)));
            break;
        case Kind::ByteArray: {
            Run::Slot s;
            s.tag = Run::Tag::ByteArray;
            s.buffer = &run.buffers.at(bi++);
            args.push_back(s);
            break;
        }
        case Kind::ReadOnlyByteSpan:
        case Kind::ByteSpan: {
            const auto& buf = run.buffers.at(bi++);
            Run::Slot s;
            s.tag = Run::Tag::ByteSpan;
            s.flag = false;
            s.buffer = &buf;
            s.bits = 0;
            s.extra = buf.length;
            args.push_back(s);
            break;
        }
        case Kind::ByRef: {
            Run::Slot s;
            s.tag = Run::Tag::OutIntRef;
            args.push_back(s);
            break;
        }
        case Kind::Object: {
            Run::Slot s;
            s.tag = Run::Tag::Object;
            s.flag = object.is_null;
            args.push_back(s);
            break;
        }
        default:
            throw ir::Error{3, root().method->token, 0, "unsupported Guid argument kind", root().origin};
        }
    }
    const auto out = run.run(graph_->bodies.front(), std::move(args), depth);
    self = self_slot.guid;
    GuidValueResult result;
    result.kind = sig.result.kind;
    switch (sig.result.kind) {
    case Kind::Void:
        if (out.tag != Run::Tag::None)
            throw ir::Error{3, root().method->token, 0, "unexpected Guid void return", root().origin};
        break;
    case Kind::I32:
        if (out.tag != Run::Tag::Numeric || out.kind != Kind::I32)
            throw ir::Error{3, root().method->token, 0, "invalid Guid scalar result", root().origin};
        result.scalar = static_cast<uint32_t>(out.bits);
        break;
    case Kind::GuidValue:
        if (out.tag != Run::Tag::Guid)
            throw ir::Error{3, root().method->token, 0, "invalid Guid value result", root().origin};
        result.guid = out.guid;
        break;
    case Kind::ByteArray:
        if (out.tag != Run::Tag::ByteArray || !out.buffer || !out.buffer->id)
            throw ir::Error{3, root().method->token, 0, "invalid Guid byte array result", root().origin};
        result.scalar = out.buffer->id;
        break;
    default:
        throw ir::Error{3, root().method->token, 0, "unsupported Guid return kind", root().origin};
    }
    return result;
}

}  // namespace novaclr::vm::typed
