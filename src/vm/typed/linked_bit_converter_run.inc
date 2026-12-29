// Included by linked_scalar.cpp. Executes bound original .NET 10.0.14 CoreLib
// IL for System.BitConverter byte[] / Span<byte> / ReadOnlySpan<byte> methods.
namespace novaclr::vm::typed {
namespace bc_il {

inline bool host_little_endian() noexcept {
    const uint16_t word = 1;
    uint8_t first = 0;
    std::memcpy(&first, &word, 1);
    return first == 1;
}

inline uint32_t value_width(BitValueKind kind) noexcept {
    switch (kind) {
    case BitValueKind::Bool: return 1;
    case BitValueKind::Char:
    case BitValueKind::Int16:
    case BitValueKind::UInt16:
    case BitValueKind::Half: return 2;
    case BitValueKind::Int32:
    case BitValueKind::UInt32:
    case BitValueKind::Single: return 4;
    case BitValueKind::Int64:
    case BitValueKind::UInt64:
    case BitValueKind::Double: return 8;
    case BitValueKind::Int128:
    case BitValueKind::UInt128: return 16;
    default: return 0;
    }
}

inline Kind value_stack_kind(BitValueKind kind) noexcept {
    switch (kind) {
    case BitValueKind::Bool:
    case BitValueKind::Char:
    case BitValueKind::Int16:
    case BitValueKind::UInt16:
    case BitValueKind::Int32:
    case BitValueKind::UInt32: return Kind::I32;
    case BitValueKind::Int64:
    case BitValueKind::UInt64: return Kind::I64;
    case BitValueKind::Single: return Kind::F32;
    case BitValueKind::Double: return Kind::F64;
    case BitValueKind::Half: return Kind::HalfBits;
    case BitValueKind::Int128: return Kind::Int128Bits;
    case BitValueKind::UInt128: return Kind::UInt128Bits;
    default: return Kind::Void;
    }
}

}  // namespace bc_il

struct LinkedBitConverter::Run {
    enum class Tag : uint8_t {
        None,
        Numeric,
        Wide128,
        ByteArray,
        ByteSpan,
        ByteRef,
        CharSpan,
        CharRef,
        StringBuf,
        String,
        BoxInt,
        Exception,
        Handle,
        RuntimeType,
        Native,
        Place
    };

    struct Slot {
        Tag tag = Tag::None;
        Kind kind = Kind::Void;
        bool wide = false;
        bool writable = false;
        uint32_t buf_idx = 0;
        uint32_t offset = 0;
        uint32_t length = 0; // span length, ref limit, or 1-based literal index for Tag::String
        uint64_t bits = 0;
        uint64_t hi = 0;
        Slot* place = nullptr;

        static Slot i32(uint32_t v) noexcept {
            Slot s;
            s.tag = Tag::Numeric;
            s.kind = Kind::I32;
            s.bits = v;
            return s;
        }
        static Slot i64(uint64_t v) noexcept {
            Slot s;
            s.tag = Tag::Numeric;
            s.kind = Kind::I64;
            s.wide = true;
            s.bits = v;
            return s;
        }
        static Slot addr(Slot* p) noexcept {
            Slot s;
            s.tag = Tag::Place;
            s.place = p;
            return s;
        }
    };

    const Graph& graph;
    uint64_t& budget;
    Audit audit;
    const BitConverterHost& host;
    std::vector<BitByteBuffer> buffers;
    std::vector<std::u16string> string_bufs;

    static void require(bool ok) {
        if (!ok) throw StorageError{3, "invalid BitConverter IL state"};
    }

    uint32_t intern_string(const Slot& s) const {
        require(s.tag == Tag::String);
        if (s.bits) return static_cast<uint32_t>(s.bits);
        require(s.length != 0 && s.length <= graph.literals.size());
        return host.intern(graph.literals[s.length - 1]);
    }

    const Slot& deref(const Slot& s) const {
        if (s.tag == Tag::Place) {
            require(s.place != nullptr);
            return *s.place;
        }
        return s;
    }

    Slot& deref_mut(const Slot& s) const {
        require(s.tag == Tag::Place && s.place != nullptr);
        return *s.place;
    }

    bool truthy(const Slot& s) const {
        switch (s.tag) {
        case Tag::Numeric: return s.wide ? s.bits != 0 : static_cast<uint32_t>(s.bits) != 0;
        case Tag::ByteArray:
        case Tag::StringBuf: return s.buf_idx != 0;
        case Tag::RuntimeType:
        case Tag::Native:
        case Tag::Handle: return s.bits != 0;
        case Tag::String: return s.bits != 0 || s.length != 0;
        default: require(false); return false;
        }
    }

    Slot read_unaligned(const Slot& ref, BitValueKind access) const {
        require(ref.tag == Tag::ByteRef && ref.buf_idx != 0 && ref.buf_idx <= buffers.size());
        const auto& buf = buffers[ref.buf_idx - 1];
        const uint32_t width = bc_il::value_width(access);
        require(width != 0 && ref.offset <= ref.length && width <= ref.length - ref.offset &&
                ref.offset <= buf.length && width <= buf.length - ref.offset && buf.read != nullptr);
        const bool little = bc_il::host_little_endian();
        uint64_t words[2] = {0, 0};
        for (uint32_t i = 0; i < width; ++i) {
            const uint32_t j = little ? i : width - 1 - i;
            const uint64_t b = buf.read(ref.offset + i);
            words[j / 8] |= b << (8 * (j % 8));
        }
        Slot out;
        out.kind = bc_il::value_stack_kind(access);
        if (access == BitValueKind::Int128 || access == BitValueKind::UInt128) {
            out.tag = Tag::Wide128;
            out.bits = words[0];
            out.hi = words[1];
            return out;
        }
        out.tag = Tag::Numeric;
        out.wide = (width == 8);
        if (access == BitValueKind::Int16) {
            const auto signed16 = static_cast<int16_t>(words[0] & 0xffffu);
            out.bits = static_cast<uint32_t>(static_cast<int32_t>(signed16));
        } else if (access == BitValueKind::Char || access == BitValueKind::UInt16 ||
                   access == BitValueKind::Half) {
            out.bits = words[0] & 0xffffu;
        } else if (access == BitValueKind::Bool) {
            out.bits = words[0] & 0xffu;
        } else if (width == 4) {
            out.bits = static_cast<uint32_t>(words[0]);
        } else {
            out.bits = words[0];
        }
        return out;
    }

    void write_unaligned(const Slot& ref, const Slot& val, BitValueKind access) const {
        require(ref.tag == Tag::ByteRef && ref.buf_idx != 0 && ref.buf_idx <= buffers.size());
        const auto& buf = buffers[ref.buf_idx - 1];
        const uint32_t width = bc_il::value_width(access);
        require(ref.writable && buf.writable && buf.write != nullptr && width != 0 &&
                ref.offset <= ref.length && width <= ref.length - ref.offset &&
                ref.offset <= buf.length && width <= buf.length - ref.offset);
        uint64_t words[2] = {0, 0};
        if (access == BitValueKind::Int128 || access == BitValueKind::UInt128) {
            require(val.tag == Tag::Wide128);
            words[0] = val.bits;
            words[1] = val.hi;
        } else {
            require(val.tag == Tag::Numeric);
            words[0] = val.bits;
        }
        const bool little = bc_il::host_little_endian();
        for (uint32_t i = 0; i < width; ++i) {
            const uint32_t j = little ? i : width - 1 - i;
            buf.write(ref.offset + i, static_cast<uint8_t>(words[j / 8] >> (8 * (j % 8))));
        }
    }

    Slot exec(const bc_il::Body& body, std::array<Slot, 8> args, uint32_t depth) {
        if (!depth) throw StorageError{7, "BitConverter call depth limit"};
        const auto& fn = body.function;
        const auto& method = *fn.method;
        std::array<Slot, 16> stack{};
        std::array<Slot, 8> locals{};
        size_t top = 0;
        const auto push = [&](Slot s) {
            require(top < stack.size() && s.tag != Tag::None);
            stack[top++] = s;
        };
        const auto pop = [&]() -> Slot {
            require(top != 0);
            return stack[--top];
        };
        const auto pop_num = [&]() -> Slot {
            const auto s = pop();
            require(s.tag == Tag::Numeric);
            return s;
        };
        const auto cmp_signed = [](const Slot& a, const Slot& b) -> int {
            if (a.wide || b.wide) {
                const auto la = a.wide ? static_cast<int64_t>(a.bits) : static_cast<int64_t>(static_cast<int32_t>(a.bits));
                const auto lb = b.wide ? static_cast<int64_t>(b.bits) : static_cast<int64_t>(static_cast<int32_t>(b.bits));
                return la < lb ? -1 : la > lb ? 1 : 0;
            }
            const auto la = static_cast<int32_t>(static_cast<uint32_t>(a.bits));
            const auto lb = static_cast<int32_t>(static_cast<uint32_t>(b.bits));
            return la < lb ? -1 : la > lb ? 1 : 0;
        };
        const auto cmp_unsigned = [](const Slot& a, const Slot& b) -> int {
            if (a.wide || b.wide) {
                const auto la = a.wide ? a.bits : static_cast<uint64_t>(static_cast<uint32_t>(a.bits));
                const auto lb = b.wide ? b.bits : static_cast<uint64_t>(static_cast<uint32_t>(b.bits));
                return la < lb ? -1 : la > lb ? 1 : 0;
            }
            const auto la = static_cast<uint32_t>(a.bits);
            const auto lb = static_cast<uint32_t>(b.bits);
            return la < lb ? -1 : la > lb ? 1 : 0;
        };

        for (size_t pc = 0; pc < fn.code.size();) {
            if (!budget) throw StorageError{7, "BitConverter instruction budget"};
            --budget;
            const auto& edge = body.edges.at(pc);
            const auto& ins = fn.code[pc++];
            switch (ins.op) {
            case 0x00: break; // nop
            case 0x02: case 0x03: case 0x04: case 0x05:
                push(args.at(ins.op - 2u));
                break;
            case 0x0e:
                push(args.at(ins.operand));
                break;
            case 0x0f:
                push(Slot::addr(&args.at(ins.operand)));
                break;
            case 0x10:
                args.at(ins.operand) = pop();
                break;
            case 0x06: case 0x07: case 0x08: case 0x09:
                push(locals.at(ins.op - 6u));
                break;
            case 0x11:
                push(locals.at(ins.operand));
                break;
            case 0x12:
                push(Slot::addr(&locals.at(ins.operand)));
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d:
                locals.at(ins.op - 0x0au) = pop();
                break;
            case 0x13:
                locals.at(ins.operand) = pop();
                break;
            case 0x15:
                push(Slot::i32(0xffffffffu));
                break;
            case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
            case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                push(Slot::i32(ins.op - 0x16u));
                break;
            case 0x1f: case 0x20:
                push(Slot::i32(ins.operand));
                break;
            case 0x25: {
                const auto v = pop();
                push(v);
                push(v);
                break;
            }
            case 0x26:
                (void)pop();
                break;
            case 0x2a:
                return top ? pop() : Slot{};
            case 0x2b: case 0x38:
                pc = ins.target;
                break;
            case 0x2c: case 0x39:
                if (!truthy(pop())) pc = ins.target;
                break;
            case 0x2d: case 0x3a:
                if (truthy(pop())) pc = ins.target;
                break;
            case 0x2e: case 0x3b: {
                const auto b = pop_num(), a = pop_num();
                if (cmp_signed(a, b) == 0) pc = ins.target;
                break;
            }
            case 0x2f: case 0x3c: {
                const auto b = pop_num(), a = pop_num();
                if (cmp_signed(a, b) >= 0) pc = ins.target;
                break;
            }
            case 0x30: case 0x3d: {
                const auto b = pop_num(), a = pop_num();
                if (cmp_signed(a, b) > 0) pc = ins.target;
                break;
            }
            case 0x31: case 0x3e: {
                const auto b = pop_num(), a = pop_num();
                if (cmp_signed(a, b) <= 0) pc = ins.target;
                break;
            }
            case 0x32: case 0x3f: {
                const auto b = pop_num(), a = pop_num();
                if (cmp_signed(a, b) < 0) pc = ins.target;
                break;
            }
            case 0x33: case 0x40: {
                const auto b = pop_num(), a = pop_num();
                if (cmp_unsigned(a, b) != 0) pc = ins.target;
                break;
            }
            case 0x34: case 0x41: {
                const auto b = pop_num(), a = pop_num();
                if (cmp_unsigned(a, b) >= 0) pc = ins.target;
                break;
            }
            case 0x35: case 0x42: {
                const auto b = pop_num(), a = pop_num();
                if (cmp_unsigned(a, b) > 0) pc = ins.target;
                break;
            }
            case 0x36: case 0x43: {
                const auto b = pop_num(), a = pop_num();
                if (cmp_unsigned(a, b) <= 0) pc = ins.target;
                break;
            }
            case 0x37: case 0x44: {
                const auto b = pop_num(), a = pop_num();
                if (cmp_unsigned(a, b) < 0) pc = ins.target;
                break;
            }
            case 0x45: {
                const auto key = static_cast<uint32_t>(pop_num().bits);
                if (key < ins.targets.size()) pc = ins.targets[key];
                break;
            }
            case 0x47: {
                const auto ref = pop();
                require(ref.tag == Tag::ByteRef && ref.buf_idx != 0 && ref.buf_idx <= buffers.size());
                const auto& buf = buffers[ref.buf_idx - 1];
                require(ref.offset < ref.length && ref.offset < buf.length && buf.read != nullptr);
                push(Slot::i32(buf.read(ref.offset)));
                break;
            }
            case 0x4a: {
                const auto& target = deref(pop());
                require(target.tag == Tag::Numeric);
                push(Slot::i32(static_cast<uint32_t>(target.bits)));
                break;
            }
            case 0x53: {
                const auto val = pop_num();
                const auto ref = pop();
                require(ref.tag == Tag::CharRef && ref.buf_idx != 0 && ref.buf_idx <= string_bufs.size());
                auto& str = string_bufs[ref.buf_idx - 1];
                require(ref.offset < ref.length && ref.offset < str.size());
                str[ref.offset] = static_cast<char16_t>(val.bits & 0xffffu);
                break;
            }
            case 0x58: case 0x59: case 0x5a: {
                const auto b = pop_num(), a = pop_num();
                const bool wide = a.wide || b.wide;
                const auto la = wide ? a.bits : static_cast<uint64_t>(static_cast<uint32_t>(a.bits));
                const auto lb = wide ? b.bits : static_cast<uint64_t>(static_cast<uint32_t>(b.bits));
                const uint64_t res = ins.op == 0x58 ? la + lb : ins.op == 0x59 ? la - lb : la * lb;
                push(wide ? Slot::i64(res) : Slot::i32(static_cast<uint32_t>(res)));
                break;
            }
            case 0x5f: {
                const auto b = pop_num();
                const auto a = pop();
                require(a.tag == Tag::Numeric || a.tag == Tag::Native);
                const bool wide = a.wide || b.wide || a.tag == Tag::Native;
                const uint64_t res = a.bits & b.bits;
                push(wide ? Slot::i64(res) : Slot::i32(static_cast<uint32_t>(res)));
                break;
            }
            case 0x63: {
                const auto b = pop_num(), a = pop_num();
                if (a.wide) {
                    push(Slot::i64(static_cast<uint64_t>(static_cast<int64_t>(a.bits) >> (b.bits & 63u))));
                } else {
                    const auto sa = static_cast<int32_t>(static_cast<uint32_t>(a.bits));
                    push(Slot::i32(static_cast<uint32_t>(sa >> (b.bits & 31u))));
                }
                break;
            }
            case 0x69:
                push(Slot::i32(static_cast<uint32_t>(pop_num().bits)));
                break;
            case 0x6e: case 0xe0: {
                const auto v = pop_num();
                push(Slot::i64(v.wide ? v.bits : static_cast<uint64_t>(static_cast<uint32_t>(v.bits))));
                break;
            }
            case 0xd1:
                push(Slot::i32(static_cast<uint32_t>(pop_num().bits) & 0xffffu));
                break;
            case 0xd2:
                push(Slot::i32(static_cast<uint32_t>(pop_num().bits) & 0xffu));
                break;
            case 0xd3: {
                const auto v = pop_num();
                const auto ext = v.wide ? v.bits :
                    static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(v.bits))));
                push(Slot::i64(ext));
                break;
            }
            case 0x72: {
                require(edge.token != 0 && edge.token <= graph.literals.size());
                Slot s;
                s.tag = Tag::String;
                s.length = edge.token;
                push(s);
                break;
            }
            case 0x7a: {
                const auto exc = pop();
                require(exc.tag == Tag::Exception && exc.bits != 0);
                if (audit) audit(graph.core.image, method, ins, method, "throw");
                host.raise(method, ins.il, static_cast<uint32_t>(exc.bits));
                require(false);
                break;
            }
            case 0x7b: case 0x7c: {
                const auto& obj = deref(pop());
                switch (edge.field) {
                case bc_il::FieldOp::StringFirstChar: {
                    require(ins.op == 0x7c && obj.tag == Tag::StringBuf && obj.buf_idx != 0 &&
                            obj.buf_idx <= string_bufs.size());
                    Slot ref;
                    ref.tag = Tag::CharRef;
                    ref.buf_idx = obj.buf_idx;
                    ref.offset = 0;
                    ref.length = static_cast<uint32_t>(string_bufs[obj.buf_idx - 1].size());
                    ref.writable = true;
                    push(ref);
                    break;
                }
                case bc_il::FieldOp::StringLength:
                    require(ins.op == 0x7b && obj.tag == Tag::StringBuf && obj.buf_idx != 0 &&
                            obj.buf_idx <= string_bufs.size());
                    push(Slot::i32(static_cast<uint32_t>(string_bufs[obj.buf_idx - 1].size())));
                    break;
                case bc_il::FieldOp::SpanReference:
                    require(ins.op == 0x7b && (obj.tag == Tag::ByteSpan || obj.tag == Tag::CharSpan));
                    if (obj.tag == Tag::ByteSpan) {
                        Slot ref;
                        ref.tag = Tag::ByteRef;
                        ref.buf_idx = obj.buf_idx;
                        ref.offset = obj.offset;
                        ref.length = obj.offset + obj.length;
                        ref.writable = obj.writable;
                        push(ref);
                    } else {
                        Slot ref;
                        ref.tag = Tag::CharRef;
                        ref.buf_idx = obj.buf_idx;
                        ref.offset = obj.offset;
                        ref.length = obj.offset + obj.length;
                        ref.writable = true;
                        push(ref);
                    }
                    break;
                case bc_il::FieldOp::SpanLength:
                    require(ins.op == 0x7b && (obj.tag == Tag::ByteSpan || obj.tag == Tag::CharSpan));
                    push(Slot::i32(obj.length));
                    break;
                case bc_il::FieldOp::TypeField: {
                    require(ins.op == 0x7b && obj.tag == Tag::Handle && obj.bits != 0);
                    Slot rt;
                    rt.tag = Tag::RuntimeType;
                    rt.bits = obj.bits;
                    push(rt);
                    break;
                }
                case bc_il::FieldOp::NativeField: {
                    require(ins.op == 0x7b && obj.tag == Tag::RuntimeType && obj.bits != 0);
                    Slot n;
                    n.tag = Tag::Native;
                    n.bits = obj.bits;
                    n.wide = true;
                    push(n);
                    break;
                }
                case bc_il::FieldOp::AddressField: {
                    require(ins.op == 0x7b && obj.tag == Tag::Native && obj.bits != 0);
                    Slot n;
                    n.tag = Tag::Native;
                    n.bits = obj.bits;
                    n.wide = true;
                    push(n);
                    break;
                }
                case bc_il::FieldOp::TableFlags:
                    require(ins.op == 0x7b && obj.tag == Tag::Native && obj.bits == graph.byte_type_id);
                    push(Slot::i32(0x00040000u));
                    break;
                default:
                    require(false);
                }
                break;
            }
            case 0x7d: {
                const auto val = pop();
                auto& target = deref_mut(pop());
                switch (edge.field) {
                case bc_il::FieldOp::HalfValue:
                    require(val.tag == Tag::Numeric);
                    target = {};
                    target.tag = Tag::Numeric;
                    target.kind = Kind::HalfBits;
                    target.bits = val.bits & 0xffffu;
                    break;
                case bc_il::FieldOp::SpanReference:
                    if (val.tag == Tag::ByteRef) {
                        target.tag = Tag::ByteSpan;
                        target.buf_idx = val.buf_idx;
                        target.offset = val.offset;
                        target.writable = val.writable;
                    } else if (val.tag == Tag::CharRef) {
                        target.tag = Tag::CharSpan;
                        target.buf_idx = val.buf_idx;
                        target.offset = val.offset;
                        target.writable = true;
                    } else {
                        require(false);
                    }
                    break;
                case bc_il::FieldOp::SpanLength:
                    require(val.tag == Tag::Numeric &&
                            (target.tag == Tag::ByteSpan || target.tag == Tag::CharSpan));
                    target.length = static_cast<uint32_t>(val.bits);
                    break;
                case bc_il::FieldOp::TypeField:
                    require(val.tag == Tag::RuntimeType && val.bits != 0);
                    target = {};
                    target.tag = Tag::Handle;
                    target.bits = val.bits;
                    break;
                case bc_il::FieldOp::AddressField:
                    require(val.tag == Tag::Native && val.bits != 0);
                    target = {};
                    target.tag = Tag::Native;
                    target.bits = val.bits;
                    target.wide = true;
                    break;
                default:
                    require(false);
                }
                break;
            }
            case 0x7e: {
                require(edge.field == bc_il::FieldOp::StringEmpty);
                Slot s;
                s.tag = Tag::String;
                s.bits = host.intern(u"");
                push(s);
                break;
            }
            case 0x8c: {
                const auto val = pop_num();
                Slot b;
                b.tag = Tag::BoxInt;
                b.bits = static_cast<uint32_t>(val.bits);
                push(b);
                break;
            }
            case 0x8d: {
                const auto count = static_cast<int32_t>(static_cast<uint32_t>(pop_num().bits));
                require(count >= 0);
                buffers.push_back(host.alloc_bytes(count));
                Slot arr;
                arr.tag = Tag::ByteArray;
                arr.buf_idx = static_cast<uint32_t>(buffers.size());
                push(arr);
                break;
            }
            case 0x8e: {
                const auto arr = pop();
                require(arr.tag == Tag::ByteArray && arr.buf_idx != 0 && arr.buf_idx <= buffers.size());
                push(Slot::i32(buffers[arr.buf_idx - 1].length));
                break;
            }
            case 0x8f: {
                const auto idx = static_cast<uint32_t>(pop_num().bits);
                const auto arr = pop();
                require(arr.tag == Tag::ByteArray && arr.buf_idx != 0 && arr.buf_idx <= buffers.size());
                const auto& buf = buffers[arr.buf_idx - 1];
                require(idx < buf.length);
                Slot ref;
                ref.tag = Tag::ByteRef;
                ref.buf_idx = arr.buf_idx;
                ref.offset = idx;
                ref.length = buf.length;
                ref.writable = buf.writable;
                push(ref);
                break;
            }
            case 0x91: {
                const auto idx = static_cast<uint32_t>(pop_num().bits);
                const auto arr = pop();
                require(arr.tag == Tag::ByteArray && arr.buf_idx != 0 && arr.buf_idx <= buffers.size());
                const auto& buf = buffers[arr.buf_idx - 1];
                require(idx < buf.length && buf.read != nullptr);
                push(Slot::i32(buf.read(idx)));
                break;
            }
            case 0x9c: {
                const auto val = pop_num();
                const auto idx = static_cast<uint32_t>(pop_num().bits);
                const auto arr = pop();
                require(arr.tag == Tag::ByteArray && arr.buf_idx != 0 && arr.buf_idx <= buffers.size());
                const auto& buf = buffers[arr.buf_idx - 1];
                require(buf.writable && buf.write != nullptr && idx < buf.length);
                buf.write(idx, static_cast<uint8_t>(val.bits & 0xffu));
                break;
            }
            case 0xd0: {
                require(edge.token != 0);
                Slot h;
                h.tag = Tag::Handle;
                h.bits = edge.token;
                push(h);
                break;
            }
            case 0xfe01: {
                const auto b = pop_num(), a = pop_num();
                push(Slot::i32(cmp_unsigned(a, b) == 0 ? 1u : 0u));
                break;
            }
            case 0xfe03: {
                const auto b = pop_num(), a = pop_num();
                push(Slot::i32(cmp_unsigned(a, b) > 0 ? 1u : 0u));
                break;
            }
            case 0xfe04: {
                const auto b = pop_num(), a = pop_num();
                push(Slot::i32(cmp_signed(a, b) < 0 ? 1u : 0u));
                break;
            }
            case 0xfe15: {
                auto& target = deref_mut(pop());
                target = {};
                target.tag = Tag::ByteSpan;
                target.writable = true;
                break;
            }
            case 0xfe1c:
                require(edge.token == 2);
                push(Slot::i32(2));
                break;
            case 0x28: case 0x6f: case 0x73: {
                require(edge.kind != bc_il::Op::Dead && edge.target != nullptr);
                const auto& callee = *edge.target;
                if (edge.kind == bc_il::Op::Body) {
                    require(edge.child != nullptr);
                    std::array<Slot, 8> child_args{};
                    const bool instance = !(callee.flags & 0x10u);
                    const bool create = ins.op == 0x73;
                    const size_t total = callee.parameter_count + (instance ? 1u : 0u);
                    require(total <= child_args.size() && (!create || instance));
                    for (size_t i = total; i > (create ? 1u : 0u); --i) child_args[i - 1] = pop();
                    Slot constructed{};
                    if (create) child_args[0] = Slot::addr(&constructed);
                    if (audit) audit(graph.core.image, method, ins, callee, "enter");
                    Slot res;
                    try {
                        res = exec(*edge.child, child_args, depth - 1);
                    } catch (...) {
                        if (audit) audit(graph.core.image, method, ins, callee, "unwind");
                        throw;
                    }
                    if (audit) audit(graph.core.image, method, ins, callee, "return");
                    if (create) {
                        require(constructed.tag != Tag::None);
                        push(constructed);
                    } else if (res.tag != Tag::None) {
                        push(res);
                    }
                    break;
                }
                if (audit) audit(graph.core.image, method, ins, callee, "service");
                switch (edge.kind) {
                case bc_il::Op::UnsafeWrite: {
                    const auto val = pop();
                    const auto ref = pop();
                    write_unaligned(ref, val, edge.access);
                    break;
                }
                case bc_il::Op::UnsafeRead:
                    push(read_unaligned(pop(), edge.access));
                    break;
                case bc_il::Op::UnsafeBitCastI32ToF32: {
                    auto v = pop_num();
                    v.kind = Kind::F32;
                    v.wide = false;
                    v.bits = static_cast<uint32_t>(v.bits);
                    push(v);
                    break;
                }
                case bc_il::Op::UnsafeBitCastI64ToF64: {
                    auto v = pop_num();
                    v.kind = Kind::F64;
                    v.wide = true;
                    push(v);
                    break;
                }
                case bc_il::Op::UnsafeAddByte:
                case bc_il::Op::UnsafeAddChar: {
                    const auto delta = pop_num();
                    auto ref = pop();
                    require((ref.tag == Tag::ByteRef || ref.tag == Tag::CharRef) &&
                            delta.bits <= ref.length - ref.offset);
                    ref.offset += static_cast<uint32_t>(delta.bits);
                    push(ref);
                    break;
                }
                case bc_il::Op::GetArrayDataRef: {
                    const auto arr = pop();
                    require(arr.tag == Tag::ByteArray && arr.buf_idx != 0 && arr.buf_idx <= buffers.size());
                    const auto& buf = buffers[arr.buf_idx - 1];
                    Slot ref;
                    ref.tag = Tag::ByteRef;
                    ref.buf_idx = arr.buf_idx;
                    ref.offset = 0;
                    ref.length = buf.length;
                    ref.writable = buf.writable;
                    push(ref);
                    break;
                }
                case bc_il::Op::FastAllocateStringInternal: {
                    const auto len = pop_num();
                    const auto mt = pop();
                    require(mt.tag == Tag::Native && mt.bits == graph.string_type_id);
                    constexpr uint64_t max_chars = (16u * 1024 * 1024) / sizeof(char16_t);
                    const auto signed_len = len.wide ? static_cast<int64_t>(len.bits)
                                                     : static_cast<int64_t>(static_cast<int32_t>(len.bits));
                    if (signed_len <= 0 || static_cast<uint64_t>(signed_len) > max_chars)
                        throw StorageError{7, "typed string budget exhausted"};
                    string_bufs.emplace_back(static_cast<size_t>(signed_len), char16_t{0});
                    Slot sb;
                    sb.tag = Tag::StringBuf;
                    sb.buf_idx = static_cast<uint32_t>(string_bufs.size());
                    push(sb);
                    break;
                }
                case bc_il::Op::ResourceString: {
                    const auto key = pop();
                    require(key.tag == Tag::String && key.length != 0 && key.length <= graph.literals.size());
                    Slot res;
                    res.tag = Tag::String;
                    res.bits = host.resource(graph.core, method, ins.il, graph.literals[key.length - 1]);
                    push(res);
                    break;
                }
                case bc_il::Op::FormatTwo: {
                    const auto arg2 = pop();
                    const auto arg1 = pop();
                    const auto fmt = pop();
                    require(arg2.tag == Tag::BoxInt);
                    Slot res;
                    res.tag = Tag::String;
                    res.bits = host.format_two(intern_string(fmt), intern_string(arg1),
                                               static_cast<uint32_t>(arg2.bits));
                    push(res);
                    break;
                }
                case bc_il::Op::FormatThree: {
                    const auto arg3 = pop();
                    const auto arg2 = pop();
                    const auto arg1 = pop();
                    const auto fmt = pop();
                    require(arg2.tag == Tag::BoxInt && arg3.tag == Tag::BoxInt);
                    Slot res;
                    res.tag = Tag::String;
                    res.bits = host.format_three(intern_string(fmt), intern_string(arg1),
                                                 static_cast<uint32_t>(arg2.bits),
                                                 static_cast<uint32_t>(arg3.bits));
                    push(res);
                    break;
                }
                case bc_il::Op::NewArgNull: {
                    const auto param = pop();
                    Slot exc;
                    exc.tag = Tag::Exception;
                    exc.bits = host.make_exception(method, ins.il, "System.ArgumentNullException",
                                                   intern_string(param), 0, 0, 0);
                    push(exc);
                    break;
                }
                case bc_il::Op::NewArgOutOfRange1: {
                    const auto param = pop();
                    Slot exc;
                    exc.tag = Tag::Exception;
                    exc.bits = host.make_exception(method, ins.il, "System.ArgumentOutOfRangeException",
                                                   intern_string(param), 0, 0, 0);
                    push(exc);
                    break;
                }
                case bc_il::Op::NewArgOutOfRange2: {
                    const auto msg = pop();
                    const auto param = pop();
                    Slot exc;
                    exc.tag = Tag::Exception;
                    exc.bits = host.make_exception(method, ins.il, "System.ArgumentOutOfRangeException",
                                                   intern_string(param), intern_string(msg), 0, 0);
                    push(exc);
                    break;
                }
                case bc_il::Op::NewArgOutOfRange3: {
                    const auto msg = pop();
                    const auto actual = pop();
                    const auto param = pop();
                    require(actual.tag == Tag::BoxInt);
                    Slot exc;
                    exc.tag = Tag::Exception;
                    exc.bits = host.make_exception(method, ins.il, "System.ArgumentOutOfRangeException",
                                                   intern_string(param), intern_string(msg), 1,
                                                   static_cast<uint32_t>(actual.bits));
                    push(exc);
                    break;
                }
                case bc_il::Op::NewArg2: {
                    const auto param = pop();
                    const auto msg = pop();
                    Slot exc;
                    exc.tag = Tag::Exception;
                    exc.bits = host.make_exception(method, ins.il, "System.ArgumentException",
                                                   intern_string(param), intern_string(msg), 0, 0);
                    push(exc);
                    break;
                }
                default:
                    require(false);
                }
                break;
            }
            default:
                require(false);
            }
        }
        require(false);
        return {};
    }
};

BitConverterResult LinkedBitConverter::invoke(const BitByteBuffer* buffer, BitScalar scalar,
                                              uint32_t start, uint32_t length,
                                              uint64_t& budget, uint32_t depth,
                                              Audit audit, const BitConverterHost& host) const {
    Run run{*graph_, budget, audit, host, {}, {}};
    std::array<Run::Slot, 8> args{};
    const auto make_scalar = [&](BitValueKind vk) -> Run::Slot {
        Run::Slot s;
        s.kind = bc_il::value_stack_kind(vk);
        if (vk == BitValueKind::Int128 || vk == BitValueKind::UInt128) {
            s.tag = Run::Tag::Wide128;
            s.bits = scalar.lo;
            s.hi = scalar.hi;
        } else {
            s.tag = Run::Tag::Numeric;
            s.wide = (bc_il::value_width(vk) == 8);
            s.bits = scalar.lo;
        }
        return s;
    };
    const auto& req = graph_->request;
    uint32_t input_buf = 0;
    if (buffer) {
        run.buffers.push_back(*buffer);
        input_buf = 1;
    }
    switch (req.mode) {
    case 0: // GetBytes(T)
        args[0] = make_scalar(req.value_kind);
        break;
    case 1: { // TryWriteBytes(Span<byte>, T)
        Run::Slot span;
        span.tag = Run::Tag::ByteSpan;
        span.buf_idx = input_buf;
        span.offset = 0;
        span.length = buffer ? buffer->length : 0u;
        span.writable = buffer ? buffer->writable : false;
        args[0] = span;
        args[1] = make_scalar(req.value_kind);
        break;
    }
    case 2: { // To*(byte[], int)
        Run::Slot arr;
        arr.tag = Run::Tag::ByteArray;
        arr.buf_idx = input_buf;
        args[0] = arr;
        args[1] = Run::Slot::i32(start);
        break;
    }
    case 3: { // To*(ReadOnlySpan<byte>)
        Run::Slot span;
        span.tag = Run::Tag::ByteSpan;
        span.buf_idx = input_buf;
        span.offset = 0;
        span.length = buffer ? buffer->length : 0u;
        span.writable = false;
        args[0] = span;
        break;
    }
    case 4: { // ToString(byte[] [, int [, int]])
        Run::Slot arr;
        arr.tag = Run::Tag::ByteArray;
        arr.buf_idx = input_buf;
        args[0] = arr;
        if (req.signature.parameters.size() >= 2) args[1] = Run::Slot::i32(start);
        if (req.signature.parameters.size() >= 3) args[2] = Run::Slot::i32(length);
        break;
    }
    default:
        Run::require(false);
    }

    const auto out = run.exec(graph_->bodies.front(), args, depth);
    BitConverterResult result;
    result.kind = req.signature.result.kind;
    switch (req.mode) {
    case 0:
        Run::require(out.tag == Run::Tag::ByteArray && out.buf_idx != 0 && out.buf_idx <= run.buffers.size());
        result.lo = run.buffers[out.buf_idx - 1].id;
        return result;
    case 1:
        Run::require(out.tag == Run::Tag::Numeric);
        result.lo = static_cast<uint32_t>(out.bits) != 0 ? 1u : 0u;
        return result;
    case 2:
    case 3:
        if (req.value_kind == BitValueKind::Int128 || req.value_kind == BitValueKind::UInt128) {
            Run::require(out.tag == Run::Tag::Wide128);
            result.lo = out.bits;
            result.hi = out.hi;
        } else {
            Run::require(out.tag == Run::Tag::Numeric);
            result.lo = out.bits;
        }
        return result;
    case 4:
        if (out.tag == Run::Tag::StringBuf) {
            Run::require(out.buf_idx != 0 && out.buf_idx <= run.string_bufs.size());
            result.lo = host.publish_string(run.string_bufs[out.buf_idx - 1]);
        } else {
            result.lo = run.intern_string(out);
        }
        return result;
    default:
        Run::require(false);
        return result;
    }
}

}  // namespace novaclr::vm::typed
