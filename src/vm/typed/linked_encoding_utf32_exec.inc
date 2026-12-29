// Included inside namespace novaclr::vm::typed::encoding_utf32_il.
// Executes verified .NET 10 System.Private.CoreLib IL for Encoding
// UTF-32 (UTF32Encoding) and Encoding.GetEncoding(int/string).

[[noreturn]] void exec_fail(const Program& prog, const Method& m, uint32_t il,
                            uint32_t status, const char* reason) {
    throw ir::Error{static_cast<int32_t>(status), m.token, il, reason, &prog.core.image};
}

Val& resolve_slot(const Program& prog, const Method& m, uint32_t il, Context& ctx, const Ptr& p) {
    if (p.kind == BufKind::FrameSlot) {
        if (p.id >= ctx.frames.size()) exec_fail(prog, m, il, 3, "invalid utf32 encoding frame slot");
        auto& frame = ctx.frames[p.id];
        const auto idx = p.extra & 0x7fffffffu;
        if (p.extra & 0x80000000u) {
            if (idx >= frame.args.size()) exec_fail(prog, m, il, 3, "invalid utf32 encoding arg slot");
            return frame.args[idx];
        }
        if (idx >= frame.locals.size()) exec_fail(prog, m, il, 3, "invalid utf32 encoding local slot");
        return frame.locals[idx];
    }
    if (p.kind == BufKind::TempSlot) {
        if (p.id >= ctx.temp_slots.size()) exec_fail(prog, m, il, 3, "invalid utf32 encoding temp slot");
        return ctx.temp_slots[p.id];
    }
    exec_fail(prog, m, il, 3, "expected utf32 encoding slot address");
}

uint64_t read_mem(const Program& prog, const Method& m, uint32_t il,
                  const Context& ctx, const Ptr& p, uint32_t width) {
    if (width == 0 || width > 8 || p.byte_off < 0)
        exec_fail(prog, m, il, 3, "invalid utf32 encoding memory read");
    const auto off = static_cast<uint64_t>(p.byte_off);
    const auto limit = static_cast<uint64_t>(p.byte_len);
    if (p.kind == BufKind::String) {
        if (off > limit + 2 || width > limit + 2 - off)
            exec_fail(prog, m, il, 3, "utf32 encoding string read out of bounds");
        const auto text = ctx.strings.text(p.id);
        uint64_t out = 0;
        for (uint32_t i = 0; i < width; ++i) {
            const auto pos = off + i;
            const auto ci = static_cast<size_t>(pos / 2);
            const uint16_t unit = ci < text.size() ? static_cast<uint16_t>(text[ci]) : 0u;
            const uint8_t b = static_cast<uint8_t>((pos & 1u) ? (unit >> 8) : (unit & 0xffu));
            out |= static_cast<uint64_t>(b) << (i * 8u);
        }
        return out;
    }
    if (off > limit || width > limit - off)
        exec_fail(prog, m, il, 3, "utf32 encoding memory read out of bounds");
    uint64_t out = 0;
    switch (p.kind) {
    case BufKind::ByteArray:
        for (uint32_t i = 0; i < width; ++i)
            out |= static_cast<uint64_t>(ctx.bytes.read(p.id, static_cast<uint32_t>(off + i))) << (i * 8u);
        return out;
    case BufKind::CharArray:
        for (uint32_t i = 0; i < width; ++i) {
            const auto pos = static_cast<uint32_t>(off + i);
            const auto unit = ctx.chars.read(p.id, pos / 2);
            const uint8_t b = static_cast<uint8_t>((pos & 1u) ? (unit >> 8) : (unit & 0xffu));
            out |= static_cast<uint64_t>(b) << (i * 8u);
        }
        return out;
    case BufKind::PendingString: {
        const auto& s = ctx.pending_strings.at(p.id);
        for (uint32_t i = 0; i < width; ++i) {
            const auto pos = static_cast<size_t>(off + i);
            const uint16_t unit = static_cast<uint16_t>(s.at(pos / 2));
            const uint8_t b = static_cast<uint8_t>((pos & 1u) ? (unit >> 8) : (unit & 0xffu));
            out |= static_cast<uint64_t>(b) << (i * 8u);
        }
        return out;
    }
    case BufKind::StackBlock:
        if (!ctx.blocks) exec_fail(prog, m, il, 3, "missing stack block");
        return ctx.blocks->read(p.id, off, width);
    case BufKind::Localloc: {
        const auto& buf = ctx.scratches.at(p.id);
        for (uint32_t i = 0; i < width; ++i)
            out |= static_cast<uint64_t>(buf.at(static_cast<size_t>(off + i))) << (i * 8u);
        return out;
    }
    case BufKind::RvaData: {
        const auto& blob = prog.rva_blobs.at(p.id);
        for (uint32_t i = 0; i < width; ++i)
            out |= static_cast<uint64_t>(blob.at(static_cast<size_t>(off + i))) << (i * 8u);
        return out;
    }
    default:
        exec_fail(prog, m, il, 3, "invalid utf32 encoding read buffer");
    }
}

void write_mem(const Program& prog, const Method& m, uint32_t il,
               Context& ctx, const Ptr& p, uint32_t width, uint64_t value) {
    if (width == 0 || width > 8 || p.byte_off < 0)
        exec_fail(prog, m, il, 3, "invalid utf32 encoding memory write");
    const auto off = static_cast<uint64_t>(p.byte_off);
    const auto limit = static_cast<uint64_t>(p.byte_len);
    if (off > limit || width > limit - off)
        exec_fail(prog, m, il, 3, "utf32 encoding memory write out of bounds");
    switch (p.kind) {
    case BufKind::ByteArray:
        for (uint32_t i = 0; i < width; ++i)
            ctx.bytes.write(p.id, static_cast<uint32_t>(off + i), static_cast<uint8_t>(value >> (i * 8u)));
        return;
    case BufKind::CharArray:
        if ((off & 1u) == 0 && (width & 1u) == 0) {
            for (uint32_t i = 0; i < width; i += 2) {
                const auto u = static_cast<uint16_t>((value >> (i * 8u)) & 0xffffu);
                ctx.chars.write(p.id, static_cast<uint32_t>((off + i) / 2), u);
            }
            return;
        }
        for (uint32_t i = 0; i < width; ++i) {
            const auto pos = static_cast<uint32_t>(off + i);
            auto unit = ctx.chars.read(p.id, pos / 2);
            const auto b = static_cast<uint8_t>(value >> (i * 8u));
            unit = (pos & 1u) ? static_cast<uint16_t>((unit & 0x00ffu) | (uint16_t{b} << 8))
                              : static_cast<uint16_t>((unit & 0xff00u) | b);
            ctx.chars.write(p.id, pos / 2, unit);
        }
        return;
    case BufKind::PendingString: {
        auto& s = ctx.pending_strings.at(p.id);
        for (uint32_t i = 0; i < width; ++i) {
            const auto pos = static_cast<size_t>(off + i);
            auto unit = static_cast<uint16_t>(s.at(pos / 2));
            const auto b = static_cast<uint8_t>(value >> (i * 8u));
            unit = (pos & 1u) ? static_cast<uint16_t>((unit & 0x00ffu) | (uint16_t{b} << 8))
                              : static_cast<uint16_t>((unit & 0xff00u) | b);
            s[pos / 2] = static_cast<char16_t>(unit);
        }
        return;
    }
    case BufKind::StackBlock:
        if (!ctx.blocks) exec_fail(prog, m, il, 3, "missing stack block");
        ctx.blocks->write(p.id, off, width, value);
        return;
    case BufKind::Localloc: {
        auto& buf = ctx.scratches.at(p.id);
        for (uint32_t i = 0; i < width; ++i)
            buf.at(static_cast<size_t>(off + i)) = static_cast<uint8_t>(value >> (i * 8u));
        return;
    }
    default:
        exec_fail(prog, m, il, 3, "read-only or invalid utf32 encoding write buffer");
    }
}

namespace {

EncBaseBufferObj& enc_base_of(const Program& prog, const Method& m, uint32_t il,
                              Context& ctx, const Val& recv) {
    if (recv.obj == ObjKind::EncReplBuffer) return ctx.enc_buffers.at(recv.id - 1);
    if (recv.obj == ObjKind::EncExcBuffer) return ctx.enc_exc_buffers.at(recv.id - 1);
    exec_fail(prog, m, il, 3, "invalid encoder fallback buffer receiver");
}

DecBaseBufferObj& dec_base_of(const Program& prog, const Method& m, uint32_t il,
                              Context& ctx, const Val& recv) {
    if (recv.obj == ObjKind::DecReplBuffer) return ctx.dec_buffers.at(recv.id - 1);
    if (recv.obj == ObjKind::DecExcBuffer) return ctx.dec_exc_buffers.at(recv.id - 1);
    exec_fail(prog, m, il, 3, "invalid decoder fallback buffer receiver");
}

SbHandlerObj& ensure_sb_handler(const Program& prog, const Method& m, uint32_t il,
                                Context& ctx, const Val& recv) {
    if (recv.kind == VK::Ptr) {
        auto& sv = resolve_slot(prog, m, il, ctx, recv.ptr);
        if (sv.kind != VK::Obj || sv.obj != ObjKind::SbHandler) {
            ctx.sb_handlers.emplace_back();
            sv = Val::make_obj(ObjKind::SbHandler, static_cast<uint32_t>(ctx.sb_handlers.size()));
        }
        return ctx.sb_handlers.at(sv.id - 1);
    }
    if (recv.kind == VK::Obj && recv.obj == ObjKind::SbHandler)
        return ctx.sb_handlers.at(recv.id - 1);
    exec_fail(prog, m, il, 3, "invalid StringBuilder handler receiver");
}

Val ensure_enc_fallback(Context& ctx, uint32_t descriptor) {
    if (descriptor & flag_strict) return Val::make_obj(ObjKind::EncExcFallback, 1);
    if (!ctx.utf32_enc_fb) {
        const auto text = ctx.strings.create(u"\ufffd");
        ctx.enc_fallbacks.push_back({text});
        ctx.utf32_enc_fb = static_cast<uint32_t>(ctx.enc_fallbacks.size());
    }
    return Val::make_obj(ObjKind::EncReplFallback, ctx.utf32_enc_fb);
}

Val ensure_dec_fallback(Context& ctx, uint32_t descriptor) {
    if (descriptor & flag_strict) return Val::make_obj(ObjKind::DecExcFallback, 1);
    if (!ctx.utf32_dec_fb) {
        const auto text = ctx.strings.create(u"\ufffd");
        ctx.dec_fallbacks.push_back({text});
        ctx.utf32_dec_fb = static_cast<uint32_t>(ctx.dec_fallbacks.size());
    }
    return Val::make_obj(ObjKind::DecReplFallback, ctx.utf32_dec_fb);
}

uint32_t codepage_of(uint32_t descriptor) {
    switch (descriptor & 7u) {
    case page_ascii: return 20127u;
    case page_latin1: return 28591u;
    case page_utf8: return 65001u;
    case page_little16: return 1200u;
    case page_big16: return 1201u;
    case page_little32: return 12000u;
    case page_big32: return 12001u;
    default: return 0u;
    }
}

RuntimeClass runtime_class_of(const Val& receiver) {
    if (receiver.kind != VK::Obj) return RuntimeClass::Count;
    switch (receiver.obj) {
    case ObjKind::Encoding: {
        const auto page = receiver.id & 7u;
        if (page == page_little32 || page == page_big32) return RuntimeClass::Utf32Encoding;
        return RuntimeClass::Encoding;
    }
    case ObjKind::EncReplFallback: return RuntimeClass::EncReplFallback;
    case ObjKind::DecReplFallback: return RuntimeClass::DecReplFallback;
    case ObjKind::EncExcFallback: return RuntimeClass::EncExcFallback;
    case ObjKind::DecExcFallback: return RuntimeClass::DecExcFallback;
    case ObjKind::EncReplBuffer: return RuntimeClass::EncReplBuffer;
    case ObjKind::DecReplBuffer: return RuntimeClass::DecReplBuffer;
    case ObjKind::EncExcBuffer: return RuntimeClass::EncExcBuffer;
    case ObjKind::DecExcBuffer: return RuntimeClass::DecExcBuffer;
    case ObjKind::TypeObj: return RuntimeClass::RuntimeType;
    default: return RuntimeClass::Count;
    }
}

bool is_truthy(const Val& v) {
    switch (v.kind) {
    case VK::I32: return static_cast<uint32_t>(v.u) != 0;
    case VK::I64: case VK::NInt: return v.u != 0;
    case VK::Ptr: return v.ptr.kind != BufKind::Null;
    case VK::Obj: return v.obj != ObjKind::Null;
    default: return false;
    }
}

Ptr as_ptr(const Program& prog, const Method& m, uint32_t il, const Val& v) {
    if (v.kind == VK::Ptr) return v.ptr;
    if ((v.kind == VK::NInt || v.kind == VK::I32 || v.kind == VK::I64) && v.u == 0)
        return Ptr{};
    if (v.kind == VK::Obj && v.obj == ObjKind::Null) return Ptr{};
    exec_fail(prog, m, il, 3, "expected utf32 encoding pointer operand");
}

uint64_t ptr_virtual_addr(const Ptr& p) {
    if (p.kind == BufKind::Null) return 0;
    return virtual_base_addr + static_cast<uint64_t>(p.byte_off);
}

int64_t as_signed64(const Val& v) {
    if (v.kind == VK::I32) return static_cast<int64_t>(static_cast<int32_t>(v.u));
    if (v.kind == VK::Ptr) return static_cast<int64_t>(ptr_virtual_addr(v.ptr));
    return static_cast<int64_t>(v.u);
}

uint64_t as_unsigned64(const Val& v) {
    if (v.kind == VK::I32) return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.u)));
    if (v.kind == VK::Ptr) return ptr_virtual_addr(v.ptr);
    return v.u;
}

bool compare_vals(const Program& prog, const Method& m, uint32_t il,
                  const Val& a, const Val& b, uint16_t cmp) {
    const bool a_ptr = a.kind == VK::Ptr;
    const bool b_ptr = b.kind == VK::Ptr;
    if (a_ptr || b_ptr) {
        const auto pa = as_ptr(prog, m, il, a);
        const auto pb = as_ptr(prog, m, il, b);
        if (cmp == 0 || cmp == 1) {
            const bool eq = (pa.kind == BufKind::Null && pb.kind == BufKind::Null && pa.byte_off == pb.byte_off) ||
                            (pa.kind == pb.kind && pa.id == pb.id && pa.extra == pb.extra &&
                             pa.byte_off == pb.byte_off);
            return cmp == 0 ? eq : !eq;
        }
        if (pa.kind != pb.kind || pa.id != pb.id)
            exec_fail(prog, m, il, 3, "incomparable utf32 encoding pointers");
        switch (cmp) {
        case 2: case 6: return pa.byte_off < pb.byte_off;
        case 3: case 7: return pa.byte_off <= pb.byte_off;
        case 4: case 8: return pa.byte_off > pb.byte_off;
        case 5: case 9: return pa.byte_off >= pb.byte_off;
        default: exec_fail(prog, m, il, 3, "invalid pointer comparison");
        }
    }
    if (a.kind == VK::Obj || b.kind == VK::Obj) {
        const bool eq = a.kind == VK::Obj && b.kind == VK::Obj &&
                        a.obj == b.obj && a.id == b.id;
        if (cmp == 0) return eq;
        if (cmp == 1) return !eq;
        exec_fail(prog, m, il, 3, "invalid object comparison");
    }
    if (a.kind == VK::I32 && b.kind == VK::I32) {
        const auto sa = static_cast<int32_t>(a.u);
        const auto sb = static_cast<int32_t>(b.u);
        const auto ua = static_cast<uint32_t>(a.u);
        const auto ub = static_cast<uint32_t>(b.u);
        switch (cmp) {
        case 0: return ua == ub;
        case 1: return ua != ub;
        case 2: return sa < sb;
        case 3: return sa <= sb;
        case 4: return sa > sb;
        case 5: return sa >= sb;
        case 6: return ua < ub;
        case 7: return ua <= ub;
        case 8: return ua > ub;
        case 9: return ua >= ub;
        default: break;
        }
    }
    const auto sa = as_signed64(a);
    const auto sb = as_signed64(b);
    const auto ua = as_unsigned64(a);
    const auto ub = as_unsigned64(b);
    switch (cmp) {
    case 0: return ua == ub;
    case 1: return ua != ub;
    case 2: return sa < sb;
    case 3: return sa <= sb;
    case 4: return sa > sb;
    case 5: return sa >= sb;
    case 6: return ua < ub;
    case 7: return ua <= ub;
    case 8: return ua > ub;
    case 9: return ua >= ub;
    default: exec_fail(prog, m, il, 3, "invalid utf32 encoding comparison");
    }
}

std::u16string format_hex_u32(uint32_t value, bool upper, size_t min_digits) {
    const char* digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    std::u16string rev;
    do {
        rev.push_back(static_cast<char16_t>(digits[value & 0xfu]));
        value >>= 4;
    } while (value != 0);
    while (rev.size() < min_digits) rev.push_back(u'0');
    return std::u16string(rev.rbegin(), rev.rend());
}

std::u16string format_arg_spec(const Program& prog, const Context& ctx, const Val& v,
                               std::u16string_view spec) {
    if (v.kind == VK::Obj) {
        if (v.obj == ObjKind::String && v.id) return std::u16string(ctx.strings.text(v.id));
        if (v.obj == ObjKind::StringBuilder && v.id) return ctx.builders.at(v.id - 1);
        if (v.obj == ObjKind::BoxInt) {
            if (!spec.empty() && (spec[0] == u'X' || spec[0] == u'x')) {
                size_t width = 1;
                if (spec.size() > 1) {
                    width = 0;
                    for (size_t i = 1; i < spec.size(); ++i) {
                        if (spec[i] >= u'0' && spec[i] <= u'9') width = width * 10 + (spec[i] - u'0');
                    }
                }
                return format_hex_u32(v.id, spec[0] == u'X', width);
            }
            const auto s = std::to_string(static_cast<int32_t>(v.id));
            return std::u16string(s.begin(), s.end());
        }
        if (v.obj == ObjKind::BoxChar) {
            return std::u16string(1, static_cast<char16_t>(v.id));
        }
        if (v.obj == ObjKind::TypeObj) {
            const auto name = full_type_name(prog.core.tables, prog.core.classes, v.id);
            return std::u16string(name.begin(), name.end());
        }
    }
    return {};
}

uint32_t format_composite_message(const Program& prog, Context& ctx, uint32_t fmt_id,
                                  const std::vector<Val>& args) {
    if (!fmt_id) return 0;
    const auto fmt = ctx.strings.text(fmt_id);
    std::u16string out;
    out.reserve(fmt.size() + 32);
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] == u'{') {
            if (i + 1 < fmt.size() && fmt[i + 1] == u'{') {
                out.push_back(u'{');
                ++i;
                continue;
            }
            const auto close = fmt.find(u'}', i + 1);
            if (close != std::u16string_view::npos) {
                const auto body = fmt.substr(i + 1, close - i - 1);
                const auto colon = body.find(u':');
                const auto idx_part = colon == std::u16string_view::npos ? body : body.substr(0, colon);
                const auto spec = colon == std::u16string_view::npos
                    ? std::u16string_view{} : body.substr(colon + 1);
                if (idx_part.size() == 1 && idx_part[0] >= u'0' && idx_part[0] <= u'9') {
                    const size_t idx = static_cast<size_t>(idx_part[0] - u'0');
                    if (idx < args.size()) {
                        out += format_arg_spec(prog, ctx, args[idx], spec);
                        i = close;
                        continue;
                    }
                }
            }
        } else if (fmt[i] == u'}' && i + 1 < fmt.size() && fmt[i + 1] == u'}') {
            out.push_back(u'}');
            ++i;
            continue;
        }
        out.push_back(fmt[i]);
    }
    return ctx.strings.create(out);
}

std::u16string to_lower_invariant_text(std::u16string_view src) {
    std::u16string out;
    out.reserve(src.size());
    for (size_t i = 0; i < src.size(); ++i) {
        const uint32_t u = static_cast<uint16_t>(src[i]);
        if (u >= 0xd800u && u <= 0xdbffu && i + 1 < src.size()) {
            const uint32_t lo = static_cast<uint16_t>(src[i + 1]);
            if (lo >= 0xdc00u && lo <= 0xdfffu) {
                const uint32_t cp = 0x10000u + ((u - 0xd800u) << 10) + (lo - 0xdc00u);
                const uint32_t mapped = char_case(cp, false);
                if (mapped >= 0x10000u) {
                    const uint32_t off = mapped - 0x10000u;
                    out.push_back(static_cast<char16_t>(0xd800u + (off >> 10)));
                    out.push_back(static_cast<char16_t>(0xdc00u + (off & 0x3ffu)));
                } else {
                    out.push_back(static_cast<char16_t>(mapped));
                }
                ++i;
                continue;
            }
        }
        out.push_back(static_cast<char16_t>(char_case(u, false)));
    }
    return out;
}

uint32_t publish_if_pending(Context& ctx, const Val& v) {
    if (v.kind == VK::Obj && v.obj == ObjKind::PendingString) {
        auto s = std::move(ctx.pending_strings.at(v.id));
        return ctx.strings.create(s);
    }
    return v.id;
}

}  // namespace

Val Program::invoke(uint32_t token, uint8_t type_elem, std::vector<Val> args, Context& ctx) const {
    if (ctx.frames.size() >= ctx.depth)
        throw ir::Error{7, token, 0, "utf32 encoding call depth limit", &core.image};
    const auto bit = bodies.find(token);
    if (bit == bodies.end())
        throw ir::Error{3, token, 0, "missing utf32 encoding body", &core.image};
    const auto& body = bit->second;
    const auto& fn = body.function;
    const auto& m = *fn.method;
    if (args.size() != body.total_args)
        exec_fail(*this, m, 0, 3, "utf32 encoding argument count mismatch");

    const auto frame_idx = static_cast<uint32_t>(ctx.frames.size());
    ctx.frames.emplace_back();
    auto& frame = ctx.frames.back();
    frame.body = &body;
    frame.type_elem = type_elem;
    frame.args = std::move(args);
    frame.locals.resize(body.local_count);
    for (uint32_t li = 0; li < body.local_count; ++li) {
        const auto lk = body.local_kinds[li];
        if (lk == VK::I32) frame.locals[li] = Val::i32(0);
        else if (lk == VK::I64) frame.locals[li] = Val::i64(0);
        else if (lk == VK::NInt) frame.locals[li] = Val::nint(0);
        else if (lk == VK::Ptr) frame.locals[li] = Val::make_ptr({});
        else if (lk == VK::Obj) frame.locals[li] = Val::null_obj();
        else if (lk == VK::Span) {
            const auto es = body.local_elem_sizes[li] ? body.local_elem_sizes[li] : type_elem;
            frame.locals[li] = Val::make_span({{}, 0, es ? es : uint8_t{1}, body.local_span_writable[li]});
        }
    }
    frame.stack.reserve(m.max_stack);

    const auto pop = [&](uint32_t il) -> Val {
        if (frame.stack.empty()) exec_fail(*this, m, il, 3, "utf32 encoding stack underflow");
        auto v = frame.stack.back();
        frame.stack.pop_back();
        return v;
    };
    const auto push = [&](Val v, uint32_t il) {
        if (frame.stack.size() >= m.max_stack && frame.stack.size() >= 16)
            exec_fail(*this, m, il, 3, "utf32 encoding stack overflow");
        frame.stack.push_back(v);
    };

    struct FrameGuard {
        Context& ctx;
        size_t scratch_mark;
        size_t temp_mark;
        ~FrameGuard() {
            ctx.frames.pop_back();
            ctx.scratches.resize(scratch_mark);
            ctx.temp_slots.resize(temp_mark);
        }
    } guard{ctx, ctx.scratches.size(), ctx.temp_slots.size()};

    const auto& code = fn.code;
    for (size_t pc = 0; pc < code.size();) {
        if (!ctx.budget) exec_fail(*this, m, code[pc].il, 7, "utf32 encoding instruction limit");
        --ctx.budget;
        const auto& ins = code[pc];
        const auto& step = body.steps[pc];
        const auto op = ins.op;
        size_t next = pc + 1;

        switch (op) {
        case 0x00: break;
        case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0xfe09:
            push(frame.args[ins.operand], ins.il);
            break;
        case 0x0f: case 0xfe0a:
            push(Val::make_ptr({BufKind::FrameSlot, frame_idx, 0, 0, 0x80000000u | ins.operand}), ins.il);
            break;
        case 0x10: case 0xfe0b:
            frame.args[ins.operand] = pop(ins.il);
            break;
        case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0xfe0c:
            push(frame.locals[ins.operand], ins.il);
            break;
        case 0x12: case 0xfe0d:
            push(Val::make_ptr({BufKind::FrameSlot, frame_idx, 0, 0, ins.operand}), ins.il);
            break;
        case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0xfe0e: {
            auto v = pop(ins.il);
            if (body.local_kinds[ins.operand] == VK::Ptr && v.kind != VK::Ptr)
                v = Val::make_ptr(as_ptr(*this, m, ins.il, v));
            frame.locals[ins.operand] = v;
            break;
        }
        case 0x14:
            push(Val::null_obj(), ins.il);
            break;
        case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
        case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
        case 0x1f: case 0x20:
            push(Val::i32(ins.operand), ins.il);
            break;
        case 0x21:
            push(Val::i64(ins.wide), ins.il);
            break;
        case 0x25:
            if (frame.stack.empty()) exec_fail(*this, m, ins.il, 3, "utf32 encoding dup underflow");
            push(frame.stack.back(), ins.il);
            break;
        case 0x26:
            (void)pop(ins.il);
            break;
        case 0x2a: {
            Val ret{};
            if (body.returns_value) ret = pop(ins.il);
            if ((body.is_create_string || body.is_string_concat) &&
                ret.kind == VK::Obj && ret.obj == ObjKind::PendingString) {
                ret = Val::make_obj(ObjKind::String, publish_if_pending(ctx, ret));
            }
            return ret;
        }
        case 0x2b: case 0x38:
            next = ins.target;
            break;
        case 0x2c: case 0x39:
            if (!is_truthy(pop(ins.il))) next = ins.target;
            break;
        case 0x2d: case 0x3a:
            if (is_truthy(pop(ins.il))) next = ins.target;
            break;
        case 0x2e: case 0x3b:
        case 0x2f: case 0x3c:
        case 0x30: case 0x3d:
        case 0x31: case 0x3e:
        case 0x32: case 0x3f:
        case 0x33: case 0x40:
        case 0x34: case 0x41:
        case 0x35: case 0x42:
        case 0x36: case 0x43:
        case 0x37: case 0x44: {
            const auto rhs = pop(ins.il);
            const auto lhs = pop(ins.il);
            const auto base = op >= 0x3b ? op - 0x3b : op - 0x2e;
            constexpr uint16_t map[10] = {0, 5, 4, 3, 2, 1, 9, 8, 7, 6};
            if (compare_vals(*this, m, ins.il, lhs, rhs, map[base])) next = ins.target;
            break;
        }
        case 0x45: {
            const auto idx = static_cast<uint32_t>(pop(ins.il).u);
            if (idx < ins.targets.size()) next = ins.targets[idx];
            break;
        }
        case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d: {
            const auto p = as_ptr(*this, m, ins.il, pop(ins.il));
            if (p.kind == BufKind::FrameSlot || p.kind == BufKind::TempSlot) {
                const auto& sv = resolve_slot(*this, m, ins.il, ctx, p);
                if (op == 0x4d) {
                    push(sv.kind == VK::Ptr ? sv : Val::nint(sv.u), ins.il);
                } else if (op == 0x4c) {
                    push(Val::i64(sv.u), ins.il);
                } else {
                    auto u = sv.u;
                    if (op == 0x46) u = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(u)));
                    else if (op == 0x47) u = u & 0xffu;
                    else if (op == 0x48) u = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(u)));
                    else if (op == 0x49) u = u & 0xffffu;
                    push(Val::i32(static_cast<uint32_t>(u)), ins.il);
                }
            } else {
                const uint32_t w = (op == 0x46 || op == 0x47) ? 1u :
                                   (op == 0x48 || op == 0x49) ? 2u :
                                   (op == 0x4a || op == 0x4b) ? 4u : 8u;
                const auto raw = read_mem(*this, m, ins.il, ctx, p, w);
                if (op == 0x46) {
                    push(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(raw)))), ins.il);
                } else if (op == 0x47) {
                    push(Val::i32(static_cast<uint32_t>(raw & 0xffu)), ins.il);
                } else if (op == 0x48) {
                    push(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(raw)))), ins.il);
                } else if (op == 0x49) {
                    push(Val::i32(static_cast<uint32_t>(raw & 0xffffu)), ins.il);
                } else if (op == 0x4a || op == 0x4b) {
                    push(Val::i32(static_cast<uint32_t>(raw)), ins.il);
                } else if (op == 0x4c) {
                    push(Val::i64(raw), ins.il);
                } else {
                    push(Val::nint(raw), ins.il);
                }
            }
            break;
        }
        case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0xdf: {
            const auto val = pop(ins.il);
            const auto p = as_ptr(*this, m, ins.il, pop(ins.il));
            if (p.kind == BufKind::CallerOutInt) {
                if (op != 0x54) exec_fail(*this, m, ins.il, 3, "invalid out int store width");
                ctx.caller_out_value = static_cast<uint32_t>(val.u);
            } else if (p.kind == BufKind::FrameSlot || p.kind == BufKind::TempSlot) {
                auto& sv = resolve_slot(*this, m, ins.il, ctx, p);
                if (op == 0x51 || op == 0xdf) sv = val.kind == VK::Ptr ? val : Val::nint(val.u);
                else if (op == 0x55) sv = Val::i64(val.u);
                else sv = Val::i32(static_cast<uint32_t>(val.u));
            } else {
                const uint32_t w = op == 0x52 ? 1u : op == 0x53 ? 2u : op == 0x54 ? 4u : 8u;
                write_mem(*this, m, ins.il, ctx, p, w, val.u);
            }
            break;
        }
        case 0x58: {  // add
            const auto rhs = pop(ins.il);
            const auto lhs = pop(ins.il);
            if (lhs.kind == VK::Ptr) {
                auto p = lhs.ptr;
                p.byte_off += as_signed64(rhs);
                push(Val::make_ptr(p), ins.il);
            } else if (rhs.kind == VK::Ptr) {
                auto p = rhs.ptr;
                p.byte_off += as_signed64(lhs);
                push(Val::make_ptr(p), ins.il);
            } else if (lhs.kind == VK::I32 && rhs.kind == VK::I32) {
                push(Val::i32(static_cast<uint32_t>(lhs.u) + static_cast<uint32_t>(rhs.u)), ins.il);
            } else if (lhs.kind == VK::I64 || rhs.kind == VK::I64) {
                push(Val::i64(as_unsigned64(lhs) + as_unsigned64(rhs)), ins.il);
            } else {
                push(Val::nint(as_unsigned64(lhs) + as_unsigned64(rhs)), ins.il);
            }
            break;
        }
        case 0x59: {  // sub
            const auto rhs = pop(ins.il);
            const auto lhs = pop(ins.il);
            if (lhs.kind == VK::Ptr && rhs.kind == VK::Ptr) {
                if (lhs.ptr.kind != rhs.ptr.kind || lhs.ptr.id != rhs.ptr.id)
                    exec_fail(*this, m, ins.il, 3, "mismatched utf32 encoding pointer subtraction");
                push(Val::nint(static_cast<uint64_t>(lhs.ptr.byte_off - rhs.ptr.byte_off)), ins.il);
            } else if (lhs.kind == VK::Ptr) {
                auto p = lhs.ptr;
                p.byte_off -= as_signed64(rhs);
                push(Val::make_ptr(p), ins.il);
            } else if (lhs.kind == VK::I32 && rhs.kind == VK::I32) {
                push(Val::i32(static_cast<uint32_t>(lhs.u) - static_cast<uint32_t>(rhs.u)), ins.il);
            } else if (lhs.kind == VK::I64 || rhs.kind == VK::I64) {
                push(Val::i64(as_unsigned64(lhs) - as_unsigned64(rhs)), ins.il);
            } else {
                push(Val::nint(as_unsigned64(lhs) - as_unsigned64(rhs)), ins.il);
            }
            break;
        }
        case 0x5a: {  // mul
            const auto rhs = pop(ins.il);
            const auto lhs = pop(ins.il);
            if (lhs.kind == VK::I32 && rhs.kind == VK::I32)
                push(Val::i32(static_cast<uint32_t>(lhs.u) * static_cast<uint32_t>(rhs.u)), ins.il);
            else if (lhs.kind == VK::I64 || rhs.kind == VK::I64)
                push(Val::i64(as_unsigned64(lhs) * as_unsigned64(rhs)), ins.il);
            else
                push(Val::nint(as_unsigned64(lhs) * as_unsigned64(rhs)), ins.il);
            break;
        }
        case 0x5b: case 0x5c: case 0x5d: case 0x5e: {  // div, div.un, rem, rem.un
            const auto rhs = pop(ins.il);
            const auto lhs = pop(ins.il);
            const bool uns = op == 0x5c || op == 0x5e;
            const bool rem = op == 0x5d || op == 0x5e;
            if (lhs.kind == VK::I32 && rhs.kind == VK::I32) {
                const auto b = static_cast<uint32_t>(rhs.u);
                if (!b) exec_fail(*this, m, ins.il, 6, "System.DivideByZeroException");
                if (uns) {
                    const auto a = static_cast<uint32_t>(lhs.u);
                    push(Val::i32(rem ? a % b : a / b), ins.il);
                } else {
                    const auto a = static_cast<int32_t>(lhs.u);
                    const auto sb = static_cast<int32_t>(rhs.u);
                    if (a == INT32_MIN && sb == -1) exec_fail(*this, m, ins.il, 6, "System.OverflowException");
                    push(Val::i32(static_cast<uint32_t>(rem ? a % sb : a / sb)), ins.il);
                }
            } else {
                const auto rk = (lhs.kind == VK::I64 || rhs.kind == VK::I64) ? VK::I64 : VK::NInt;
                const auto b = as_unsigned64(rhs);
                if (!b) exec_fail(*this, m, ins.il, 6, "System.DivideByZeroException");
                uint64_t r = 0;
                if (uns) {
                    const auto a = as_unsigned64(lhs);
                    r = rem ? a % b : a / b;
                } else {
                    const auto a = as_signed64(lhs);
                    const auto sb = as_signed64(rhs);
                    if (a == INT64_MIN && sb == -1) exec_fail(*this, m, ins.il, 6, "System.OverflowException");
                    r = static_cast<uint64_t>(rem ? a % sb : a / sb);
                }
                push(rk == VK::I64 ? Val::i64(r) : Val::nint(r), ins.il);
            }
            break;
        }
        case 0x5f: case 0x60: case 0x61: {  // and, or, xor
            const auto rhs = pop(ins.il);
            const auto lhs = pop(ins.il);
            if (op == 0x5f && lhs.kind == VK::Ptr) {
                const auto msk = as_unsigned64(rhs);
                if (lhs.ptr.byte_off < 0 || (msk & ~uint64_t{63}) != ~uint64_t{63})
                    exec_fail(*this, m, ins.il, 3, "unsupported utf32 encoding pointer mask");
                auto p = lhs.ptr;
                p.byte_off = static_cast<int64_t>(static_cast<uint64_t>(p.byte_off) & msk);
                push(Val::make_ptr(p), ins.il);
            } else if (lhs.kind == VK::I32 && rhs.kind == VK::I32) {
                const auto a = static_cast<uint32_t>(lhs.u);
                const auto b = static_cast<uint32_t>(rhs.u);
                push(Val::i32(op == 0x5f ? (a & b) : op == 0x60 ? (a | b) : (a ^ b)), ins.il);
            } else {
                const auto a = as_unsigned64(lhs);
                const auto b = as_unsigned64(rhs);
                const auto r = op == 0x5f ? (a & b) : op == 0x60 ? (a | b) : (a ^ b);
                push((lhs.kind == VK::I64 || rhs.kind == VK::I64) ? Val::i64(r) : Val::nint(r), ins.il);
            }
            break;
        }
        case 0x62: case 0x63: case 0x64: {  // shl, shr, shr.un
            const auto amt = static_cast<uint32_t>(pop(ins.il).u);
            const auto lhs = pop(ins.il);
            if (lhs.kind == VK::I32) {
                const auto s = amt & 31u;
                if (op == 0x62) push(Val::i32(static_cast<uint32_t>(lhs.u) << s), ins.il);
                else if (op == 0x63) push(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(lhs.u) >> s)), ins.il);
                else push(Val::i32(static_cast<uint32_t>(lhs.u) >> s), ins.il);
            } else {
                const auto s = amt & 63u;
                uint64_t r = 0;
                if (op == 0x62) r = lhs.u << s;
                else if (op == 0x63) r = static_cast<uint64_t>(static_cast<int64_t>(lhs.u) >> s);
                else r = lhs.u >> s;
                push(lhs.kind == VK::I64 ? Val::i64(r) : Val::nint(r), ins.il);
            }
            break;
        }
        case 0x65: {  // neg
            const auto v = pop(ins.il);
            if (v.kind == VK::I32) push(Val::i32(0u - static_cast<uint32_t>(v.u)), ins.il);
            else if (v.kind == VK::I64) push(Val::i64(0ull - v.u), ins.il);
            else push(Val::nint(0ull - v.u), ins.il);
            break;
        }
        case 0x66: {  // not
            const auto v = pop(ins.il);
            if (v.kind == VK::I32) push(Val::i32(~static_cast<uint32_t>(v.u)), ins.il);
            else if (v.kind == VK::I64) push(Val::i64(~v.u), ins.il);
            else push(Val::nint(~v.u), ins.il);
            break;
        }
        case 0x67:
            push(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(pop(ins.il).u)))), ins.il);
            break;
        case 0x68:
            push(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(pop(ins.il).u)))), ins.il);
            break;
        case 0x69: case 0x6d:
            push(Val::i32(static_cast<uint32_t>(pop(ins.il).u)), ins.il);
            break;
        case 0x6a: {  // conv.i8
            const auto v = pop(ins.il);
            uint64_t out = v.u;
            if (v.kind == VK::I32) out = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.u)));
            else if (v.kind == VK::Ptr) out = ptr_virtual_addr(v.ptr);
            push(Val::i64(out), ins.il);
            break;
        }
        case 0x6e: {  // conv.u8
            const auto v = pop(ins.il);
            uint64_t out = v.u;
            if (v.kind == VK::I32) out = static_cast<uint64_t>(static_cast<uint32_t>(v.u));
            else if (v.kind == VK::Ptr) out = ptr_virtual_addr(v.ptr);
            push(Val::i64(out), ins.il);
            break;
        }
        case 0xd1: push(Val::i32(static_cast<uint32_t>(pop(ins.il).u & 0xffffu)), ins.il); break;
        case 0xd2: push(Val::i32(static_cast<uint32_t>(pop(ins.il).u & 0xffu)), ins.il); break;
        case 0xd3: {  // conv.i
            const auto v = pop(ins.il);
            if (v.kind == VK::Ptr) {
                push(v, ins.il);
            } else if (v.kind == VK::I32) {
                push(Val::nint(static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.u)))), ins.il);
            } else {
                push(Val::nint(v.u), ins.il);
            }
            break;
        }
        case 0xe0: {  // conv.u
            const auto v = pop(ins.il);
            if (v.kind == VK::Ptr) push(v, ins.il);
            else if (v.kind == VK::I32) push(Val::nint(static_cast<uint64_t>(static_cast<uint32_t>(v.u))), ins.il);
            else push(Val::nint(v.u), ins.il);
            break;
        }
        case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: {
            const auto rhs = pop(ins.il);
            const auto lhs = pop(ins.il);
            constexpr uint16_t cmap[5] = {0, 4, 8, 2, 6};
            push(Val::i32(compare_vals(*this, m, ins.il, lhs, rhs, cmap[op - 0xfe01]) ? 1u : 0u), ins.il);
            break;
        }
        case 0x72:
            push(Val::make_obj(ObjKind::String, ctx.strings.symbol(step.literal)), ins.il);
            break;
        case 0x74: {  // castclass
            const auto v = pop(ins.il);
            if (v.kind == VK::Obj && v.obj == ObjKind::Null) {
                push(Val::null_obj(), ins.il);
            } else {
                exec_fail(*this, m, ins.il, 6, "System.InvalidCastException");
            }
            break;
        }
        case 0x75: {  // isinst
            const auto v = pop(ins.il);
            const bool match = v.kind == VK::Obj &&
                ((step.type_op == TypeOpKind::EncReplFallback && v.obj == ObjKind::EncReplFallback) ||
                 (step.type_op == TypeOpKind::DecReplFallback && v.obj == ObjKind::DecReplFallback) ||
                 (step.type_op == TypeOpKind::EncExcFallback && v.obj == ObjKind::EncExcFallback) ||
                 (step.type_op == TypeOpKind::DecExcFallback && v.obj == ObjKind::DecExcFallback) ||
                 (step.type_op == TypeOpKind::Utf32Encoding && v.obj == ObjKind::Encoding &&
                  ((v.id & 7u) == page_little32 || (v.id & 7u) == page_big32)));
            push(match ? v : Val::null_obj(), ins.il);
            break;
        }
        case 0x8c: {  // box
            const auto v = pop(ins.il);
            if (step.type_op == TypeOpKind::Char) {
                push(Val::make_obj(ObjKind::BoxChar, static_cast<uint32_t>(v.u & 0xffffu)), ins.il);
            } else if (step.type_op == TypeOpKind::Int32 || step.type_op == TypeOpKind::GenericElem) {
                push(Val::make_obj(ObjKind::BoxInt, static_cast<uint32_t>(v.u)), ins.il);
            } else {
                exec_fail(*this, m, ins.il, 3, "unsupported box in utf32 encoding IL");
            }
            break;
        }
        case 0xa5: {  // unbox.any
            const auto v = pop(ins.il);
            if (step.type_op == TypeOpKind::Int32 && v.kind == VK::Obj && v.obj == ObjKind::BoxInt) {
                push(Val::i32(v.id), ins.il);
            } else if (v.kind == VK::Obj && v.obj == ObjKind::Null) {
                exec_fail(*this, m, ins.il, 6, "System.NullReferenceException");
            } else {
                exec_fail(*this, m, ins.il, 6, "System.InvalidCastException");
            }
            break;
        }
        case 0x8d: {  // newarr
            const auto len = static_cast<int32_t>(pop(ins.il).u);
            if (len < 0) exec_fail(*this, m, ins.il, 6, "System.OverflowException");
            const bool is_char = step.type_op == TypeOpKind::Char ||
                                 (step.type_op == TypeOpKind::GenericElem && frame.type_elem == 2);
            if (is_char) push(Val::make_obj(ObjKind::CharArray, ctx.chars.create(len)), ins.il);
            else push(Val::make_obj(ObjKind::ByteArray, ctx.bytes.create(len)), ins.il);
            break;
        }
        case 0x8e: {  // ldlen
            const auto arr = pop(ins.il);
            if (arr.kind != VK::Obj || arr.obj == ObjKind::Null)
                exec_fail(*this, m, ins.il, 6, "System.NullReferenceException");
            if (arr.obj == ObjKind::ByteArray) push(Val::nint(ctx.bytes.size(arr.id)), ins.il);
            else if (arr.obj == ObjKind::CharArray) push(Val::nint(ctx.chars.size(arr.id)), ins.il);
            else exec_fail(*this, m, ins.il, 3, "invalid ldlen target");
            break;
        }
        case 0x8f: {  // ldelema
            const auto idx = as_signed64(pop(ins.il));
            const auto arr = pop(ins.il);
            if (arr.kind != VK::Obj || arr.obj == ObjKind::Null)
                exec_fail(*this, m, ins.il, 6, "System.NullReferenceException");
            if (arr.obj == ObjKind::ByteArray) {
                const auto sz = ctx.bytes.size(arr.id);
                if (idx < 0 || static_cast<uint64_t>(idx) >= sz)
                    exec_fail(*this, m, ins.il, 6, "System.IndexOutOfRangeException");
                push(Val::make_ptr({BufKind::ByteArray, arr.id, idx, sz, 0}), ins.il);
            } else if (arr.obj == ObjKind::CharArray) {
                const auto sz = ctx.chars.size(arr.id);
                if (idx < 0 || static_cast<uint64_t>(idx) >= sz)
                    exec_fail(*this, m, ins.il, 6, "System.IndexOutOfRangeException");
                push(Val::make_ptr({BufKind::CharArray, arr.id, idx * 2, sz * 2u, 0}), ins.il);
            } else {
                exec_fail(*this, m, ins.il, 3, "invalid ldelema target");
            }
            break;
        }
        case 0x91: {  // ldelem.u1
            const auto idx = as_signed64(pop(ins.il));
            const auto arr = pop(ins.il);
            if (arr.kind != VK::Obj || arr.obj == ObjKind::Null)
                exec_fail(*this, m, ins.il, 6, "System.NullReferenceException");
            if (arr.obj != ObjKind::ByteArray)
                exec_fail(*this, m, ins.il, 3, "invalid ldelem.u1 target");
            const auto sz = ctx.bytes.size(arr.id);
            if (idx < 0 || static_cast<uint64_t>(idx) >= sz)
                exec_fail(*this, m, ins.il, 6, "System.IndexOutOfRangeException");
            push(Val::i32(ctx.bytes.read(arr.id, static_cast<uint32_t>(idx))), ins.il);
            break;
        }
        case 0x9a: {  // ldelem.ref
            (void)pop(ins.il);
            const auto arr = pop(ins.il);
            if (arr.kind != VK::Obj || arr.obj == ObjKind::Null)
                exec_fail(*this, m, ins.il, 6, "System.NullReferenceException");
            exec_fail(*this, m, ins.il, 3, "unsupported ldelem.ref in utf32 encoding IL");
        }
        case 0x9c: {  // stelem.i1
            const auto val = pop(ins.il);
            const auto idx = as_signed64(pop(ins.il));
            const auto arr = pop(ins.il);
            if (arr.kind != VK::Obj || arr.obj == ObjKind::Null)
                exec_fail(*this, m, ins.il, 6, "System.NullReferenceException");
            if (arr.obj != ObjKind::ByteArray)
                exec_fail(*this, m, ins.il, 3, "invalid stelem.i1 target");
            const auto sz = ctx.bytes.size(arr.id);
            if (idx < 0 || static_cast<uint64_t>(idx) >= sz)
                exec_fail(*this, m, ins.il, 6, "System.IndexOutOfRangeException");
            ctx.bytes.write(arr.id, static_cast<uint32_t>(idx), static_cast<uint8_t>(val.u & 0xffu));
            break;
        }
        case 0x71: {  // ldobj
            const auto p = as_ptr(*this, m, ins.il, pop(ins.il));
            push(resolve_slot(*this, m, ins.il, ctx, p), ins.il);
            break;
        }
        case 0x81: {  // stobj
            const auto v = pop(ins.il);
            const auto p = as_ptr(*this, m, ins.il, pop(ins.il));
            resolve_slot(*this, m, ins.il, ctx, p) = v;
            break;
        }
        case 0xfe15: {  // initobj
            const auto p = as_ptr(*this, m, ins.il, pop(ins.il));
            auto& sv = resolve_slot(*this, m, ins.il, ctx, p);
            const bool wr = step.type_op == TypeOpKind::SpanByte || step.type_op == TypeOpKind::SpanChar;
            const uint8_t es = (step.type_op == TypeOpKind::SpanChar || step.type_op == TypeOpKind::RoSpanChar) ? 2u
                : (step.type_op == TypeOpKind::RoSpanInt) ? 4u : (frame.type_elem ? frame.type_elem : 1u);
            sv = Val::make_span({{}, 0, es, wr});
            break;
        }
        case 0xd0: {  // ldtoken
            if (step.type_op == TypeOpKind::FieldRvaToken) {
                push(Val::make_obj(ObjKind::FieldHandle, step.rva_index), ins.il);
            } else {
                uint32_t tok = step.type_token;
                if (step.type_op == TypeOpKind::GenericElem) {
                    tok = frame.type_elem == 1 ? type_byte : frame.type_elem == 2 ? type_char :
                          frame.type_elem == 4 ? type_int32 : type_string;
                }
                push(Val::make_obj(ObjKind::RuntimeHandle, tok), ins.il);
            }
            break;
        }
        case 0xfe1c: {  // sizeof
            uint32_t sz = 0;
            if (step.type_op == TypeOpKind::Byte) sz = 1;
            else if (step.type_op == TypeOpKind::Char || step.type_op == TypeOpKind::UInt16) sz = 2;
            else if (step.type_op == TypeOpKind::Int32) sz = 4;
            else if (step.type_op == TypeOpKind::GenericElem) sz = frame.type_elem;
            if (!sz) exec_fail(*this, m, ins.il, 3, "unsupported sizeof in utf32 encoding IL");
            push(Val::i32(sz), ins.il);
            break;
        }
        case 0xfe0f: {  // localloc
            const auto size = as_unsigned64(pop(ins.il));
            if (size > 65536u) exec_fail(*this, m, ins.il, 7, "utf32 encoding localloc limit");
            const auto sid = static_cast<uint32_t>(ctx.scratches.size());
            ctx.scratches.emplace_back(static_cast<size_t>(size), uint8_t{0});
            push(Val::make_ptr({BufKind::Localloc, sid, 0, static_cast<uint32_t>(size), 0}), ins.il);
            break;
        }
        case 0x7e: {  // ldsfld
            switch (step.field) {
            case FieldKind::StringEmpty: push(Val::make_obj(ObjKind::String, ctx.strings.create(u"")), ins.il); break;
            case FieldKind::BitConverterLittleEndian: push(Val::i32(1), ins.il); break;
            case FieldKind::EncodingDefault: push(Val::make_obj(ObjKind::Encoding, page_utf8), ins.il); break;
            case FieldKind::AsciiDefault: push(Val::make_obj(ObjKind::Encoding, page_ascii), ins.il); break;
            case FieldKind::Latin1Default: push(Val::make_obj(ObjKind::Encoding, page_latin1), ins.il); break;
            case FieldKind::Utf8Default: push(Val::make_obj(ObjKind::Encoding, page_utf8 | flag_bom), ins.il); break;
            case FieldKind::UnicodeLittleDefault:
                push(Val::make_obj(ObjKind::Encoding, page_little16 | flag_bom), ins.il);
                break;
            case FieldKind::UnicodeBigDefault:
                push(Val::make_obj(ObjKind::Encoding, page_big16 | flag_bom), ins.il);
                break;
            case FieldKind::Utf32Default:
                push(Val::make_obj(ObjKind::Encoding, page_little32 | flag_bom), ins.il);
                break;
            case FieldKind::Utf32BigDefault:
                push(Val::make_obj(ObjKind::Encoding, page_big32 | flag_bom), ins.il);
                break;
            case FieldKind::EncExcDefault: push(Val::make_obj(ObjKind::EncExcFallback, 1), ins.il); break;
            case FieldKind::DecExcDefault: push(Val::make_obj(ObjKind::DecExcFallback, 1), ins.il); break;
            case FieldKind::EncodingTableNameCache: push(Val::make_obj(ObjKind::NameCache, 1), ins.il); break;
            case FieldKind::EncodingProviderList: push(Val::null_obj(), ins.il); break;
            case FieldKind::CultureInvariant: push(Val::make_obj(ObjKind::CultureInfo, 1), ins.il); break;
            case FieldKind::TextInfoInvariant: push(Val::make_obj(ObjKind::TextInfo, 1), ins.il); break;
            case FieldKind::IntPtrZero: push(Val::nint(0), ins.il); break;
            case FieldKind::EmptyArrayValue:
                if (frame.type_elem == 2) {
                    if (!ctx.empty_char_array) ctx.empty_char_array = ctx.chars.create(0);
                    push(Val::make_obj(ObjKind::CharArray, ctx.empty_char_array), ins.il);
                } else {
                    if (!ctx.empty_byte_array) ctx.empty_byte_array = ctx.bytes.create(0);
                    push(Val::make_obj(ObjKind::ByteArray, ctx.empty_byte_array), ins.il);
                }
                break;
            default: exec_fail(*this, m, ins.il, 3, "unsupported ldsfld in utf32 encoding IL");
            }
            break;
        }
        case 0x7f: {  // ldsflda
            if (step.field != FieldKind::RvaBytes)
                exec_fail(*this, m, ins.il, 3, "unsupported ldsflda in utf32 encoding IL");
            const auto sz = static_cast<uint32_t>(rva_blobs.at(step.rva_index).size());
            push(Val::make_ptr({BufKind::RvaData, step.rva_index, 0, sz, 0}), ins.il);
            break;
        }
        case 0x7b: case 0x7c: {  // ldfld, ldflda
            const auto recv = pop(ins.il);
            if (step.field == FieldKind::SpanRef || step.field == FieldKind::SpanLen) {
                const auto& sv = recv.kind == VK::Span ? recv
                    : resolve_slot(*this, m, ins.il, ctx, as_ptr(*this, m, ins.il, recv));
                if (sv.kind != VK::Span) exec_fail(*this, m, ins.il, 3, "expected Span for field load");
                if (step.field == FieldKind::SpanLen) push(Val::i32(static_cast<uint32_t>(sv.span.length)), ins.il);
                else push(Val::make_ptr(sv.span.ref), ins.il);
                break;
            }
            if (step.field == FieldKind::SbHandlerBuilder || step.field == FieldKind::SbHandlerProvider ||
                step.field == FieldKind::SbHandlerHasCustom) {
                const auto& h = ensure_sb_handler(*this, m, ins.il, ctx, recv);
                if (step.field == FieldKind::SbHandlerBuilder) push(h.builder, ins.il);
                else if (step.field == FieldKind::SbHandlerProvider) push(h.provider, ins.il);
                else push(Val::i32(h.has_custom), ins.il);
                break;
            }
            if (step.field == FieldKind::RuntimeHandleType || step.field == FieldKind::TypeHandleAddr) {
                const auto& sv = recv.kind == VK::Obj ? recv
                    : resolve_slot(*this, m, ins.il, ctx, as_ptr(*this, m, ins.il, recv));
                if (step.field == FieldKind::RuntimeHandleType)
                    push(Val::make_obj(ObjKind::TypeObj, sv.id), ins.il);
                else
                    push(Val::nint(sv.id), ins.il);
                break;
            }
            if (recv.kind != VK::Obj || recv.obj == ObjKind::Null)
                exec_fail(*this, m, ins.il, 6, "System.NullReferenceException");
            switch (step.field) {
            case FieldKind::StringLength: {
                const auto len = recv.obj == ObjKind::PendingString
                    ? static_cast<uint32_t>(ctx.pending_strings.at(recv.id).size())
                    : static_cast<uint32_t>(ctx.strings.text(recv.id).size());
                push(Val::i32(len), ins.il);
                break;
            }
            case FieldKind::StringFirstChar: {
                if (op != 0x7c) exec_fail(*this, m, ins.il, 3, "expected ldflda on _firstChar");
                if (recv.obj == ObjKind::PendingString) {
                    const auto sz = static_cast<uint32_t>(ctx.pending_strings.at(recv.id).size()) * 2u;
                    push(Val::make_ptr({BufKind::PendingString, recv.id, 0, sz, 0}), ins.il);
                } else {
                    const auto sz = static_cast<uint32_t>(ctx.strings.text(recv.id).size()) * 2u;
                    push(Val::make_ptr({BufKind::String, recv.id, 0, sz, 0}), ins.il);
                }
                break;
            }
            case FieldKind::Utf32BigEndian:
                push(Val::i32((recv.id & 7u) == page_big32 ? 1u : 0u), ins.il);
                break;
            case FieldKind::Utf32EmitBom:
                push(Val::i32((recv.id & flag_bom) ? 1u : 0u), ins.il);
                break;
            case FieldKind::Utf32IsThrowException:
                push(Val::i32((recv.id & flag_strict) ? 1u : 0u), ins.il);
                break;
            case FieldKind::EncodingCodePage:
                push(Val::i32(codepage_of(recv.id)), ins.il);
                break;
            case FieldKind::EncodingEncFallback:
                push(ensure_enc_fallback(ctx, recv.id), ins.il);
                break;
            case FieldKind::EncodingDecFallback:
                push(ensure_dec_fallback(ctx, recv.id), ins.il);
                break;
            case FieldKind::EncReplDefaultStr:
                push(Val::make_obj(ObjKind::String, ctx.enc_fallbacks.at(recv.id - 1).default_str), ins.il);
                break;
            case FieldKind::DecReplDefaultStr:
                push(Val::make_obj(ObjKind::String, ctx.dec_fallbacks.at(recv.id - 1).default_str), ins.il);
                break;
            case FieldKind::EncBufDefaultStr:
                push(Val::make_obj(ObjKind::String, ctx.enc_buffers.at(recv.id - 1).default_str), ins.il);
                break;
            case FieldKind::EncBufCount:
                push(Val::i32(static_cast<uint32_t>(ctx.enc_buffers.at(recv.id - 1).fallback_count)), ins.il);
                break;
            case FieldKind::EncBufIndex:
                push(Val::i32(static_cast<uint32_t>(ctx.enc_buffers.at(recv.id - 1).fallback_index)), ins.il);
                break;
            case FieldKind::DecBufDefaultStr:
                push(Val::make_obj(ObjKind::String, ctx.dec_buffers.at(recv.id - 1).default_str), ins.il);
                break;
            case FieldKind::DecBufCount:
                push(Val::i32(static_cast<uint32_t>(ctx.dec_buffers.at(recv.id - 1).fallback_count)), ins.il);
                break;
            case FieldKind::DecBufIndex:
                push(Val::i32(static_cast<uint32_t>(ctx.dec_buffers.at(recv.id - 1).fallback_index)), ins.il);
                break;
            case FieldKind::EncBaseCharStart:
                push(Val::make_ptr(enc_base_of(*this, m, ins.il, ctx, recv).char_start), ins.il);
                break;
            case FieldKind::EncBaseCharEnd:
                push(Val::make_ptr(enc_base_of(*this, m, ins.il, ctx, recv).char_end), ins.il);
                break;
            case FieldKind::EncBaseEncoder:
                push(enc_base_of(*this, m, ins.il, ctx, recv).encoder, ins.il);
                break;
            case FieldKind::EncBaseSetEncoder:
                push(Val::i32(enc_base_of(*this, m, ins.il, ctx, recv).set_encoder), ins.il);
                break;
            case FieldKind::EncBaseUsedEncoder:
                push(Val::i32(enc_base_of(*this, m, ins.il, ctx, recv).used_encoder), ins.il);
                break;
            case FieldKind::EncBaseFallingBack:
                push(Val::i32(enc_base_of(*this, m, ins.il, ctx, recv).falling_back), ins.il);
                break;
            case FieldKind::EncBaseRecursion:
                push(Val::i32(static_cast<uint32_t>(enc_base_of(*this, m, ins.il, ctx, recv).recursion)), ins.il);
                break;
            case FieldKind::EncBaseEncoding:
                push(enc_base_of(*this, m, ins.il, ctx, recv).encoding, ins.il);
                break;
            case FieldKind::EncBaseOrigCount:
                push(Val::i32(static_cast<uint32_t>(enc_base_of(*this, m, ins.il, ctx, recv).orig_count)), ins.il);
                break;
            case FieldKind::DecBaseByteStart:
                push(Val::make_ptr(dec_base_of(*this, m, ins.il, ctx, recv).byte_start), ins.il);
                break;
            case FieldKind::DecBaseCharEnd:
                push(Val::make_ptr(dec_base_of(*this, m, ins.il, ctx, recv).char_end), ins.il);
                break;
            case FieldKind::DecBaseEncoding:
                push(dec_base_of(*this, m, ins.il, ctx, recv).encoding, ins.il);
                break;
            case FieldKind::DecBaseDecoder:
                push(dec_base_of(*this, m, ins.il, ctx, recv).decoder, ins.il);
                break;
            case FieldKind::DecBaseOrigCount:
                push(Val::i32(static_cast<uint32_t>(dec_base_of(*this, m, ins.il, ctx, recv).orig_count)), ins.il);
                break;
            case FieldKind::RuntimeTypeHandle: push(Val::nint(recv.id), ins.il); break;
            default: exec_fail(*this, m, ins.il, 3, "unsupported ldfld in utf32 encoding IL");
            }
            break;
        }
        case 0x7d: {  // stfld
            const auto val = pop(ins.il);
            const auto recv = pop(ins.il);
            if (step.field == FieldKind::SpanRef || step.field == FieldKind::SpanLen) {
                auto& sv = resolve_slot(*this, m, ins.il, ctx, as_ptr(*this, m, ins.il, recv));
                if (sv.kind != VK::Span) exec_fail(*this, m, ins.il, 3, "expected Span for field store");
                if (step.field == FieldKind::SpanLen) sv.span.length = static_cast<int32_t>(val.u);
                else sv.span.ref = as_ptr(*this, m, ins.il, val);
                break;
            }
            if (step.field == FieldKind::SbHandlerBuilder || step.field == FieldKind::SbHandlerProvider ||
                step.field == FieldKind::SbHandlerHasCustom) {
                auto& h = ensure_sb_handler(*this, m, ins.il, ctx, recv);
                if (step.field == FieldKind::SbHandlerBuilder) h.builder = val;
                else if (step.field == FieldKind::SbHandlerProvider) h.provider = val;
                else h.has_custom = static_cast<uint32_t>(val.u);
                break;
            }
            if (step.field == FieldKind::RuntimeHandleType) {
                resolve_slot(*this, m, ins.il, ctx, as_ptr(*this, m, ins.il, recv)) =
                    Val::make_obj(ObjKind::RuntimeHandle, val.id);
                break;
            }
            if (step.field == FieldKind::TypeHandleAddr) {
                resolve_slot(*this, m, ins.il, ctx, as_ptr(*this, m, ins.il, recv)) =
                    Val::make_obj(ObjKind::TypeHandle, static_cast<uint32_t>(val.u));
                break;
            }
            if (recv.kind != VK::Obj || recv.obj == ObjKind::Null)
                exec_fail(*this, m, ins.il, 6, "System.NullReferenceException");
            switch (step.field) {
            case FieldKind::EncBufDefaultStr:
                ctx.enc_buffers.at(recv.id - 1).default_str = publish_if_pending(ctx, val);
                break;
            case FieldKind::EncBufCount:
                ctx.enc_buffers.at(recv.id - 1).fallback_count = static_cast<int32_t>(val.u);
                break;
            case FieldKind::EncBufIndex:
                ctx.enc_buffers.at(recv.id - 1).fallback_index = static_cast<int32_t>(val.u);
                break;
            case FieldKind::DecBufDefaultStr:
                ctx.dec_buffers.at(recv.id - 1).default_str = publish_if_pending(ctx, val);
                break;
            case FieldKind::DecBufCount:
                ctx.dec_buffers.at(recv.id - 1).fallback_count = static_cast<int32_t>(val.u);
                break;
            case FieldKind::DecBufIndex:
                ctx.dec_buffers.at(recv.id - 1).fallback_index = static_cast<int32_t>(val.u);
                break;
            case FieldKind::EncBaseCharStart:
                enc_base_of(*this, m, ins.il, ctx, recv).char_start = as_ptr(*this, m, ins.il, val);
                break;
            case FieldKind::EncBaseCharEnd:
                enc_base_of(*this, m, ins.il, ctx, recv).char_end = as_ptr(*this, m, ins.il, val);
                break;
            case FieldKind::EncBaseEncoder:
                enc_base_of(*this, m, ins.il, ctx, recv).encoder = val;
                break;
            case FieldKind::EncBaseSetEncoder:
                enc_base_of(*this, m, ins.il, ctx, recv).set_encoder = static_cast<uint32_t>(val.u);
                break;
            case FieldKind::EncBaseUsedEncoder:
                enc_base_of(*this, m, ins.il, ctx, recv).used_encoder = static_cast<uint32_t>(val.u);
                break;
            case FieldKind::EncBaseFallingBack:
                enc_base_of(*this, m, ins.il, ctx, recv).falling_back = static_cast<uint32_t>(val.u);
                break;
            case FieldKind::EncBaseRecursion:
                enc_base_of(*this, m, ins.il, ctx, recv).recursion = static_cast<int32_t>(val.u);
                break;
            case FieldKind::EncBaseEncoding:
                enc_base_of(*this, m, ins.il, ctx, recv).encoding = val;
                break;
            case FieldKind::EncBaseOrigCount:
                enc_base_of(*this, m, ins.il, ctx, recv).orig_count = static_cast<int32_t>(val.u);
                break;
            case FieldKind::DecBaseByteStart:
                dec_base_of(*this, m, ins.il, ctx, recv).byte_start = as_ptr(*this, m, ins.il, val);
                break;
            case FieldKind::DecBaseCharEnd:
                dec_base_of(*this, m, ins.il, ctx, recv).char_end = as_ptr(*this, m, ins.il, val);
                break;
            case FieldKind::DecBaseEncoding:
                dec_base_of(*this, m, ins.il, ctx, recv).encoding = val;
                break;
            case FieldKind::DecBaseDecoder:
                dec_base_of(*this, m, ins.il, ctx, recv).decoder = val;
                break;
            case FieldKind::DecBaseOrigCount:
                dec_base_of(*this, m, ins.il, ctx, recv).orig_count = static_cast<int32_t>(val.u);
                break;
            case FieldKind::EncFbExCharUnknown: {
                auto& ex = ctx.exceptions.at(recv.id - 1);
                ex.unknown_unit = static_cast<uint32_t>(val.u & 0xffffu);
                ex.has_fallback = true;
                break;
            }
            case FieldKind::EncFbExCharHigh: {
                auto& ex = ctx.exceptions.at(recv.id - 1);
                ex.unknown_unit = static_cast<uint32_t>(val.u & 0xffffu);
                ex.has_fallback = true;
                break;
            }
            case FieldKind::EncFbExCharLow: {
                auto& ex = ctx.exceptions.at(recv.id - 1);
                ex.unknown_low = static_cast<uint32_t>(val.u & 0xffffu);
                ex.has_fallback = true;
                break;
            }
            case FieldKind::EncFbExIndex:
            case FieldKind::DecFbExIndex: {
                auto& ex = ctx.exceptions.at(recv.id - 1);
                ex.fallback_index = static_cast<uint32_t>(val.u);
                ex.has_fallback = true;
                break;
            }
            case FieldKind::DecFbExBytesUnknown: {
                auto& ex = ctx.exceptions.at(recv.id - 1);
                ex.unknown_bytes = val.id;
                ex.has_fallback = true;
                break;
            }
            case FieldKind::ExceptionHResult:
                ctx.exceptions.at(recv.id - 1).hresult = static_cast<int32_t>(val.u);
                break;
            default: exec_fail(*this, m, ins.il, 3, "unsupported stfld in utf32 encoding IL");
            }
            break;
        }
        case 0x7a: {  // throw
            const auto ex_val = pop(ins.il);
            if (ex_val.kind != VK::Obj || ex_val.obj != ObjKind::Exception)
                exec_fail(*this, m, ins.il, 6, "System.NullReferenceException");
            const auto& ex = ctx.exceptions.at(ex_val.id - 1);
            LinkedEncodingUtf32::Failure fail{};
            fail.status = 6;
            fail.token = m.token;
            fail.il_offset = ins.il;
            fail.reason = ex.type_name;
            fail.image = &core.image;
            fail.parameter = ex.parameter;
            fail.message = ex.message;
            fail.actual = ex.actual;
            fail.unknown_bytes = ex.unknown_bytes;
            fail.unknown_unit = ex.unknown_unit;
            fail.unknown_low = ex.unknown_low;
            fail.fallback_index = ex.fallback_index;
            fail.has_actual = ex.has_actual;
            fail.has_fallback = ex.has_fallback;
            throw fail;
        }
        case 0x28: case 0x6f: case 0x73: {
            const auto& ct = step.call;
            if (ct.service == ServiceKind::DeadBranch)
                exec_fail(*this, m, ins.il, 3, "unexpected dead branch in utf32 encoding IL");
            const auto callee_elem = ct.copy_elem_from_caller ? frame.type_elem : ct.elem_size;

            if (ct.service != ServiceKind::None) {
                const auto& cm = method_of(ct.method_token);
                const bool has_this = !ct.constructor && ((cm.calling_convention & 0x20u) != 0);
                const auto pop_count = cm.parameter_count + (has_this ? 1u : 0u);
                std::vector<Val> sargs(pop_count);
                for (size_t k = pop_count; k > 0; --k) sargs[k - 1] = pop(ins.il);

                if (ct.service == ServiceKind::SpanHelpersMemmove) {
                    if (ctx.trace) ctx.trace(m, ins, cm, "enter");
                    try {
                        const auto dst = as_ptr(*this, m, ins.il, sargs[0]);
                        const auto src = as_ptr(*this, m, ins.il, sargs[1]);
                        const auto count = as_unsigned64(sargs[2]);
                        if (count > (16u << 20)) exec_fail(*this, m, ins.il, 7, "utf32 encoding copy limit");
                        if (count == 0) {
                            uint8_t dummy = 0;
                            byte_move->run(&dummy, &dummy, 0, ctx.budget,
                                           ctx.depth - static_cast<uint32_t>(ctx.frames.size()), ctx.trace);
                        } else {
                            std::vector<uint8_t> sbuf(static_cast<size_t>(count));
                            std::vector<uint8_t> dbuf(static_cast<size_t>(count));
                            for (size_t bi = 0; bi < sbuf.size(); ++bi) {
                                Ptr sp = src;
                                sp.byte_off += static_cast<int64_t>(bi);
                                sbuf[bi] = static_cast<uint8_t>(read_mem(*this, m, ins.il, ctx, sp, 1));
                            }
                            byte_move->run(sbuf.data(), dbuf.data(), sbuf.size(), ctx.budget,
                                           ctx.depth - static_cast<uint32_t>(ctx.frames.size()), ctx.trace);
                            for (size_t bi = 0; bi < dbuf.size(); ++bi) {
                                Ptr dp = dst;
                                dp.byte_off += static_cast<int64_t>(bi);
                                write_mem(*this, m, ins.il, ctx, dp, 1, dbuf[bi]);
                            }
                        }
                    } catch (...) {
                        if (ctx.trace) ctx.trace(m, ins, cm, "unwind");
                        throw;
                    }
                    if (ctx.trace) ctx.trace(m, ins, cm, "return");
                    break;
                }

                if (ctx.trace) ctx.trace(m, ins, cm, "service");
                switch (ct.service) {
                case ServiceKind::AlwaysFalseIntrinsic:
                case ServiceKind::RuntimeHelpersIsRef:
                case ServiceKind::EnableUnsafeUtf7:
                    push(Val::i32(0), ins.il);
                    break;
                case ServiceKind::RuntimeHelpersIsBitwise:
                    push(Val::i32(1), ins.il);
                    break;
                case ServiceKind::NameCacheGet: {
                    const auto key = sargs[1].id ? to_lower_invariant_text(ctx.strings.text(sargs[1].id))
                                                 : std::u16string{};
                    const auto it = ctx.name_cache.find(key);
                    push(it == ctx.name_cache.end() ? Val::null_obj() : Val::make_obj(ObjKind::BoxInt, it->second),
                         ins.il);
                    break;
                }
                case ServiceKind::NameCacheSet: {
                    if (sargs[1].id && sargs[2].obj == ObjKind::BoxInt) {
                        ctx.name_cache[to_lower_invariant_text(ctx.strings.text(sargs[1].id))] = sargs[2].id;
                    }
                    break;
                }
                case ServiceKind::TextInfoToLower: {
                    if (sargs[1].obj == ObjKind::Null)
                        exec_fail(*this, m, ins.il, 6, "System.ArgumentNullException");
                    const auto lowered = to_lower_invariant_text(ctx.strings.text(sargs[1].id));
                    push(Val::make_obj(ObjKind::String, ctx.strings.create(lowered)), ins.il);
                    break;
                }
                case ServiceKind::SbCtor1: {
                    ctx.builders.emplace_back();
                    push(Val::make_obj(ObjKind::StringBuilder, static_cast<uint32_t>(ctx.builders.size())), ins.il);
                    break;
                }
                case ServiceKind::SbAppendString: {
                    if (sargs[0].obj != ObjKind::StringBuilder)
                        exec_fail(*this, m, ins.il, 3, "invalid StringBuilder receiver");
                    if (sargs[1].obj == ObjKind::String && sargs[1].id)
                        ctx.builders.at(sargs[0].id - 1) += ctx.strings.text(sargs[1].id);
                    push(sargs[0], ins.il);
                    break;
                }
                case ServiceKind::SbHandlerAppendFormattedByte: {
                    const auto& h = ensure_sb_handler(*this, m, ins.il, ctx, sargs[0]);
                    if (h.builder.obj != ObjKind::StringBuilder)
                        exec_fail(*this, m, ins.il, 3, "missing StringBuilder on handler");
                    const uint32_t b = static_cast<uint32_t>(sargs[1].u & 0xffu);
                    const auto spec = (sargs[2].obj == ObjKind::String && sargs[2].id)
                        ? ctx.strings.text(sargs[2].id) : std::u16string_view{};
                    ctx.builders.at(h.builder.id - 1) +=
                        format_arg_spec(*this, ctx, Val::make_obj(ObjKind::BoxInt, b), spec);
                    break;
                }
                case ServiceKind::RuntimeHelpersCreateSpan: {
                    if (sargs[0].kind != VK::Obj || sargs[0].obj != ObjKind::FieldHandle)
                        exec_fail(*this, m, ins.il, 3, "invalid CreateSpan field handle");
                    const auto sz = static_cast<uint32_t>(rva_blobs.at(sargs[0].id).size());
                    const Ptr rp{BufKind::RvaData, sargs[0].id, 0, sz, 0};
                    push(Val::make_span({rp, static_cast<int32_t>(sz / ct.elem_size), ct.elem_size, false}), ins.il);
                    break;
                }
                case ServiceKind::FastAllocateString: {
                    const auto len = as_signed64(sargs[1]);
                    if (len < 0 || len > 0x00ffffff)
                        exec_fail(*this, m, ins.il, 6, "System.OutOfMemoryException");
                    const auto pid = static_cast<uint32_t>(ctx.pending_strings.size());
                    ctx.pending_strings.emplace_back(static_cast<size_t>(len), char16_t{0});
                    push(Val::make_obj(ObjKind::PendingString, pid), ins.il);
                    break;
                }
                case ServiceKind::StringGetChars: {
                    const auto& s = sargs[0];
                    const auto idx = static_cast<int32_t>(sargs[1].u);
                    if (s.kind != VK::Obj || s.obj == ObjKind::Null)
                        exec_fail(*this, m, ins.il, 6, "System.NullReferenceException");
                    const auto sv = s.obj == ObjKind::PendingString
                        ? std::u16string_view(ctx.pending_strings.at(s.id))
                        : ctx.strings.text(s.id);
                    if (idx < 0 || static_cast<size_t>(idx) >= sv.size())
                        exec_fail(*this, m, ins.il, 6, "System.IndexOutOfRangeException");
                    push(Val::i32(static_cast<uint16_t>(sv[static_cast<size_t>(idx)])), ins.il);
                    break;
                }
                case ServiceKind::StringGetLength: {
                    const auto& s = sargs[0];
                    if (s.kind != VK::Obj || s.obj == ObjKind::Null)
                        exec_fail(*this, m, ins.il, 6, "System.NullReferenceException");
                    const auto len = s.obj == ObjKind::PendingString
                        ? static_cast<uint32_t>(ctx.pending_strings.at(s.id).size())
                        : static_cast<uint32_t>(ctx.strings.text(s.id).size());
                    push(Val::i32(len), ins.il);
                    break;
                }
                case ServiceKind::StringFormat1:
                    push(Val::make_obj(ObjKind::String,
                         format_composite_message(*this, ctx, sargs[1].id, {sargs[2]})), ins.il);
                    break;
                case ServiceKind::StringCtorSpan: {
                    const auto& sp = sargs[0].span;
                    if (sp.length < 0) exec_fail(*this, m, ins.il, 3, "negative span string length");
                    std::u16string text(static_cast<size_t>(sp.length), char16_t{0});
                    for (int32_t ci = 0; ci < sp.length; ++ci) {
                        Ptr cp = sp.ref;
                        cp.byte_off += static_cast<int64_t>(ci) * 2;
                        text[static_cast<size_t>(ci)] = static_cast<char16_t>(read_mem(*this, m, ins.il, ctx, cp, 2));
                    }
                    push(Val::make_obj(ObjKind::String, ctx.strings.create(text)), ins.il);
                    break;
                }
                case ServiceKind::StringCtorChars: {
                    if (sargs[0].obj == ObjKind::Null) {
                        push(Val::make_obj(ObjKind::String, ctx.strings.create(u"")), ins.il);
                    } else {
                        const auto sz = ctx.chars.size(sargs[0].id);
                        push(Val::make_obj(ObjKind::String,
                                           ctx.strings.create(ctx.chars.view(sargs[0].id, 0, sz, ctx.strings))),
                             ins.il);
                    }
                    break;
                }
                case ServiceKind::SrGetResourceString:
                    push(Val::make_obj(ObjKind::String, ctx.resource ? ctx.resource(core, sargs[0].id) : sargs[0].id),
                         ins.il);
                    break;
                case ServiceKind::SrFormat1:
                    push(Val::make_obj(ObjKind::String,
                         format_composite_message(*this, ctx, sargs[0].id, {sargs[1]})), ins.il);
                    break;
                case ServiceKind::SrFormat2:
                    push(Val::make_obj(ObjKind::String,
                         format_composite_message(*this, ctx, sargs[0].id, {sargs[1], sargs[2]})), ins.il);
                    break;
                case ServiceKind::SrFormat3:
                    push(Val::make_obj(ObjKind::String,
                         format_composite_message(*this, ctx, sargs[0].id, {sargs[1], sargs[2], sargs[3]})), ins.il);
                    break;
                case ServiceKind::ArgCtor1:
                    if (ct.constructor) {
                        ExceptionObj ex{};
                        ex.type_name = "System.ArgumentException";
                        ex.message = sargs[0].id;
                        ctx.exceptions.push_back(ex);
                        push(Val::make_obj(ObjKind::Exception, static_cast<uint32_t>(ctx.exceptions.size())), ins.il);
                    } else {
                        ctx.exceptions.at(sargs[0].id - 1).message = sargs[1].id;
                    }
                    break;
                case ServiceKind::ArgCtor2:
                    if (ct.constructor) {
                        ExceptionObj ex{};
                        ex.type_name = "System.ArgumentException";
                        ex.message = sargs[0].id;
                        ex.parameter = sargs[1].id;
                        ctx.exceptions.push_back(ex);
                        push(Val::make_obj(ObjKind::Exception, static_cast<uint32_t>(ctx.exceptions.size())), ins.il);
                    } else {
                        auto& ex = ctx.exceptions.at(sargs[0].id - 1);
                        ex.message = sargs[1].id;
                        ex.parameter = sargs[2].id;
                    }
                    break;
                case ServiceKind::SystemExceptionCtor1:
                    if (ct.constructor) {
                        ExceptionObj ex{};
                        ex.type_name = "System.SystemException";
                        ex.message = sargs[0].id;
                        ctx.exceptions.push_back(ex);
                        push(Val::make_obj(ObjKind::Exception, static_cast<uint32_t>(ctx.exceptions.size())), ins.il);
                    } else {
                        ctx.exceptions.at(sargs[0].id - 1).message = sargs[1].id;
                    }
                    break;
                case ServiceKind::ArgNullCtor1: {
                    ExceptionObj ex{};
                    ex.type_name = "System.ArgumentNullException";
                    ex.parameter = sargs[0].id;
                    ctx.exceptions.push_back(ex);
                    push(Val::make_obj(ObjKind::Exception, static_cast<uint32_t>(ctx.exceptions.size())), ins.il);
                    break;
                }
                case ServiceKind::ArgNullCtor2: {
                    ExceptionObj ex{};
                    ex.type_name = "System.ArgumentNullException";
                    ex.message = sargs[1].id;
                    ex.parameter = sargs[0].id;
                    ctx.exceptions.push_back(ex);
                    push(Val::make_obj(ObjKind::Exception, static_cast<uint32_t>(ctx.exceptions.size())), ins.il);
                    break;
                }
                case ServiceKind::ArgRangeCtor0: {
                    ExceptionObj ex{};
                    ex.type_name = "System.ArgumentOutOfRangeException";
                    ctx.exceptions.push_back(ex);
                    push(Val::make_obj(ObjKind::Exception, static_cast<uint32_t>(ctx.exceptions.size())), ins.il);
                    break;
                }
                case ServiceKind::ArgRangeCtor1: {
                    ExceptionObj ex{};
                    ex.type_name = "System.ArgumentOutOfRangeException";
                    ex.parameter = sargs[0].id;
                    ctx.exceptions.push_back(ex);
                    push(Val::make_obj(ObjKind::Exception, static_cast<uint32_t>(ctx.exceptions.size())), ins.il);
                    break;
                }
                case ServiceKind::ArgRangeCtor2: {
                    ExceptionObj ex{};
                    ex.type_name = "System.ArgumentOutOfRangeException";
                    ex.message = sargs[1].id;
                    ex.parameter = sargs[0].id;
                    ctx.exceptions.push_back(ex);
                    push(Val::make_obj(ObjKind::Exception, static_cast<uint32_t>(ctx.exceptions.size())), ins.il);
                    break;
                }
                case ServiceKind::ArgRangeCtor3: {
                    ExceptionObj ex{};
                    ex.type_name = "System.ArgumentOutOfRangeException";
                    ex.message = sargs[2].id;
                    ex.parameter = sargs[0].id;
                    ex.actual = sargs[1].id;
                    ex.has_actual = sargs[1].obj == ObjKind::BoxInt;
                    ctx.exceptions.push_back(ex);
                    push(Val::make_obj(ObjKind::Exception, static_cast<uint32_t>(ctx.exceptions.size())), ins.il);
                    break;
                }
                case ServiceKind::IndexRangeCtor0: {
                    ExceptionObj ex{};
                    ex.type_name = "System.IndexOutOfRangeException";
                    ctx.exceptions.push_back(ex);
                    push(Val::make_obj(ObjKind::Exception, static_cast<uint32_t>(ctx.exceptions.size())), ins.il);
                    break;
                }
                case ServiceKind::ObjectCtor:
                    break;
                case ServiceKind::ObjectGetType: {
                    uint32_t td = type_encoding;
                    if (sargs[0].obj == ObjKind::Encoding) {
                        const auto pg = sargs[0].id & 7u;
                        if (pg == page_little32 || pg == page_big32) td = type_utf32;
                    } else if (sargs[0].obj == ObjKind::EncReplFallback) td = type_enc_repl_fb;
                    else if (sargs[0].obj == ObjKind::DecReplFallback) td = type_dec_repl_fb;
                    else if (sargs[0].obj == ObjKind::EncExcFallback) td = type_enc_exc_fb;
                    else if (sargs[0].obj == ObjKind::DecExcFallback) td = type_dec_exc_fb;
                    else if (sargs[0].obj == ObjKind::ByteArray || sargs[0].obj == ObjKind::CharArray) td = type_byte;
                    push(Val::make_obj(ObjKind::TypeObj, td), ins.il);
                    break;
                }
                case ServiceKind::TypeFromHandle:
                    push(Val::make_obj(ObjKind::TypeObj, sargs[0].id), ins.il);
                    break;
                case ServiceKind::TypeIsValueType:
                    push(Val::i32(sargs[0].id == type_byte || sargs[0].id == type_char ||
                                  sargs[0].id == type_int32 || sargs[0].id == type_uint16 ? 1u : 0u), ins.il);
                    break;
                case ServiceKind::TypeInequality:
                    push(Val::i32(sargs[0].id != sargs[1].id ? 1u : 0u), ins.il);
                    break;
                case ServiceKind::UnsafeReadUnaligned: {
                    const auto p = as_ptr(*this, m, ins.il, sargs[0]);
                    const uint32_t w = ct.elem_size == 9 ? 8u : ct.elem_size;
                    const auto raw = read_mem(*this, m, ins.il, ctx, p, w);
                    if (ct.elem_size == 9) push(Val::nint(raw), ins.il);
                    else if (ct.elem_size == 8) push(Val::i64(raw), ins.il);
                    else push(Val::i32(static_cast<uint32_t>(raw)), ins.il);
                    break;
                }
                case ServiceKind::UnsafeWriteUnalignedPtr:
                case ServiceKind::UnsafeWriteUnalignedRef: {
                    const auto p = as_ptr(*this, m, ins.il, sargs[0]);
                    write_mem(*this, m, ins.il, ctx, p, ct.elem_size, sargs[1].u);
                    break;
                }
                case ServiceKind::UnsafeAsPointer:
                case ServiceKind::UnsafeAs:
                case ServiceKind::UnsafeAsRefIn:
                    push(Val::make_ptr(as_ptr(*this, m, ins.il, sargs[0])), ins.il);
                    break;
                case ServiceKind::UnsafeAsRefPtr: {
                    if (sargs[0].kind == VK::Ptr) {
                        push(sargs[0], ins.il);
                    } else if (sargs[0].u == 1) {
                        push(Val::make_ptr({BufKind::NonNullEmpty, 0, 0, 0, 0}), ins.il);
                    } else if (sargs[0].u == 0) {
                        push(Val::make_ptr({}), ins.il);
                    } else {
                        exec_fail(*this, m, ins.il, 3, "invalid Unsafe.AsRef pointer");
                    }
                    break;
                }
                case ServiceKind::UnsafeAreSame: {
                    const auto a = as_ptr(*this, m, ins.il, sargs[0]);
                    const auto b = as_ptr(*this, m, ins.il, sargs[1]);
                    const bool same = (a.kind == BufKind::Null && b.kind == BufKind::Null &&
                                       a.byte_off == b.byte_off) ||
                                      (a.kind == b.kind && a.id == b.id && a.extra == b.extra &&
                                       a.byte_off == b.byte_off);
                    push(Val::i32(same ? 1u : 0u), ins.il);
                    break;
                }
                case ServiceKind::UnsafeByteOffset: {
                    const auto a = as_ptr(*this, m, ins.il, sargs[0]);
                    const auto b = as_ptr(*this, m, ins.il, sargs[1]);
                    if (a.kind != b.kind || a.id != b.id)
                        exec_fail(*this, m, ins.il, 3, "mismatched ByteOffset buffers");
                    push(Val::nint(static_cast<uint64_t>(b.byte_off - a.byte_off)), ins.il);
                    break;
                }
                case ServiceKind::UnsafeAddNuint:
                case ServiceKind::UnsafeAddInt: {
                    auto p = as_ptr(*this, m, ins.il, sargs[0]);
                    const auto scale = callee_elem ? callee_elem : uint8_t{1};
                    const auto delta = ct.service == ServiceKind::UnsafeAddInt
                        ? static_cast<int64_t>(static_cast<int32_t>(sargs[1].u))
                        : static_cast<int64_t>(sargs[1].u);
                    p.byte_off += delta * static_cast<int64_t>(scale);
                    push(Val::make_ptr(p), ins.il);
                    break;
                }
                case ServiceKind::UnsafeAddByteOffset: {
                    auto p = as_ptr(*this, m, ins.il, sargs[0]);
                    p.byte_off += as_signed64(sargs[1]);
                    push(Val::make_ptr(p), ins.il);
                    break;
                }
                case ServiceKind::MarshalArrayDataRef: {
                    const auto& arr = sargs[0];
                    if (arr.kind != VK::Obj || arr.obj == ObjKind::Null)
                        exec_fail(*this, m, ins.il, 6, "System.NullReferenceException");
                    if (arr.obj == ObjKind::ByteArray)
                        push(Val::make_ptr({BufKind::ByteArray, arr.id, 0, ctx.bytes.size(arr.id), 0}), ins.il);
                    else if (arr.obj == ObjKind::CharArray)
                        push(Val::make_ptr({BufKind::CharArray, arr.id, 0, ctx.chars.size(arr.id) * 2u, 0}), ins.il);
                    else
                        exec_fail(*this, m, ins.il, 3, "invalid GetArrayDataReference array");
                    break;
                }
                default:
                    exec_fail(*this, m, ins.il, 3, "unhandled utf32 encoding service");
                }
                break;
            }

            // Managed IL call / callvirt / newobj.
            const auto& decl = method_of(ct.method_token);
            const bool is_inst = (decl.calling_convention & 0x20u) != 0;
            const auto pop_count = decl.parameter_count + (is_inst && !ct.constructor ? 1u : 0u);
            std::vector<Val> cargs(decl.parameter_count + (is_inst ? 1u : 0u));
            const size_t base_idx = ct.constructor ? 1u : 0u;
            for (size_t k = pop_count; k > 0; --k) cargs[base_idx + k - 1] = pop(ins.il);

            uint32_t target_tok = ct.method_token;
            bool temp_created = false;
            uint32_t temp_idx = 0;
            Val constructed{};

            if (ct.constructor) {
                const auto owner = core.owners.at(target_tok);
                if (owner == type_span || owner == type_ro_span) {
                    const uint8_t es = callee_elem ? callee_elem : uint8_t{1};
                    temp_idx = static_cast<uint32_t>(ctx.temp_slots.size());
                    ctx.temp_slots.push_back(Val::make_span({{}, 0, es, owner == type_span}));
                    cargs[0] = Val::make_ptr({BufKind::TempSlot, temp_idx, 0, 0, 0});
                    temp_created = true;
                } else if (owner == type_runtime_handle || owner == type_type_handle) {
                    temp_idx = static_cast<uint32_t>(ctx.temp_slots.size());
                    ctx.temp_slots.push_back(Val::make_obj(
                        owner == type_runtime_handle ? ObjKind::RuntimeHandle : ObjKind::TypeHandle, 0));
                    cargs[0] = Val::make_ptr({BufKind::TempSlot, temp_idx, 0, 0, 0});
                    temp_created = true;
                } else if (owner == type_enc_repl_buf) {
                    ctx.enc_buffers.emplace_back();
                    constructed = Val::make_obj(ObjKind::EncReplBuffer, static_cast<uint32_t>(ctx.enc_buffers.size()));
                    cargs[0] = constructed;
                } else if (owner == type_enc_exc_buf) {
                    ctx.enc_exc_buffers.emplace_back();
                    constructed = Val::make_obj(ObjKind::EncExcBuffer,
                                                static_cast<uint32_t>(ctx.enc_exc_buffers.size()));
                    cargs[0] = constructed;
                } else if (owner == type_dec_repl_buf) {
                    ctx.dec_buffers.emplace_back();
                    constructed = Val::make_obj(ObjKind::DecReplBuffer, static_cast<uint32_t>(ctx.dec_buffers.size()));
                    cargs[0] = constructed;
                } else if (owner == type_dec_exc_buf) {
                    ctx.dec_exc_buffers.emplace_back();
                    constructed = Val::make_obj(ObjKind::DecExcBuffer,
                                                static_cast<uint32_t>(ctx.dec_exc_buffers.size()));
                    cargs[0] = constructed;
                } else if (owner == type_enc_fb_ex) {
                    ExceptionObj ex{};
                    ex.type_name = "System.Text.EncoderFallbackException";
                    ex.has_fallback = true;
                    ctx.exceptions.push_back(ex);
                    constructed = Val::make_obj(ObjKind::Exception, static_cast<uint32_t>(ctx.exceptions.size()));
                    cargs[0] = constructed;
                } else if (owner == type_dec_fb_ex) {
                    ExceptionObj ex{};
                    ex.type_name = "System.Text.DecoderFallbackException";
                    ex.has_fallback = true;
                    ctx.exceptions.push_back(ex);
                    constructed = Val::make_obj(ObjKind::Exception, static_cast<uint32_t>(ctx.exceptions.size()));
                    cargs[0] = constructed;
                } else if (owner == type_not_supported_ex) {
                    ExceptionObj ex{};
                    ex.type_name = "System.NotSupportedException";
                    ctx.exceptions.push_back(ex);
                    constructed = Val::make_obj(ObjKind::Exception, static_cast<uint32_t>(ctx.exceptions.size()));
                    cargs[0] = constructed;
                } else {
                    exec_fail(*this, m, ins.il, 3, "unsupported newobj in utf32 encoding IL");
                }
            } else if (ct.virtual_dispatch) {
                if (cargs[0].kind == VK::Obj && cargs[0].obj == ObjKind::Null)
                    exec_fail(*this, m, ins.il, 6, "System.NullReferenceException");
                const auto rc = runtime_class_of(cargs[0]);
                if (rc != RuntimeClass::Count) target_tok = resolve_virtual(rc, target_tok);
            }

            const auto& callee_m = method_of(target_tok);
            if (ctx.trace) ctx.trace(m, ins, callee_m, "enter");
            Val res{};
            try {
                res = invoke(target_tok, callee_elem, std::move(cargs), ctx);
            } catch (...) {
                if (temp_created && ctx.temp_slots.size() > temp_idx) ctx.temp_slots.resize(temp_idx);
                if (ctx.trace) ctx.trace(m, ins, callee_m, "unwind");
                throw;
            }
            if (ctx.trace) ctx.trace(m, ins, callee_m, "return");

            if (ct.constructor) {
                if (temp_created) {
                    constructed = ctx.temp_slots.at(temp_idx);
                    ctx.temp_slots.resize(temp_idx);
                }
                push(constructed, ins.il);
            } else if (bodies.at(target_tok).returns_value) {
                push(res, ins.il);
            }
            break;
        }
        default:
            exec_fail(*this, m, ins.il, 3, "unhandled utf32 encoding opcode");
        }
        pc = next;
    }
    exec_fail(*this, m, 0, 3, "fell off end of utf32 encoding method");
}
