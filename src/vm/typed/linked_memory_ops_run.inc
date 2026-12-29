// Included by linked_memory_ops.inc. Executes verified original CoreLib IL for
// Memory<T>, ReadOnlyMemory<T>, MemoryExtensions.AsMemory/CopyTo, and Span<object>.
namespace novaclr::vm::typed {
namespace memory_ops_detail {

enum class CellTag : uint8_t {
    Empty, Number, ObjRef, MemVal, SpanVal, PtrRef, IndexVal, RangeVal, PairVal,
    BoxedObj, LocalRef, ArgRef, SelfRef, TypeHandle, RuntimeType, NativeHandle,
    MethodTable, AuxData, ClassSlot, ClassPtr, TextToken,
    RangeErr, ShortErr, MismatchErr, NullErr, IndexErr
};

struct Cell {
    CellTag tag = CellTag::Empty;
    uint64_t bits = 0; // numeric value, obj_key, type_id, local/arg idx, or ptr element offset
    uint32_t a = 0;    // MemVal/SpanVal: slot(0=src,1=dst,2=alloc,3=boxed) or Range start or Pair Item1
    uint32_t b = 0;    // MemVal: index, SpanVal: offset, Range end, Pair Item2, ObjRef: array len
    uint32_t c = 0;    // MemVal/SpanVal: length, ObjRef: slot(0=src,1=dst,2=alloc,3=boxed)
    bool wide = false;
};

}  // namespace memory_ops_detail

LinkedMemoryOps::Result LinkedMemoryOps::run(Context& ctx, uint64_t& budget, uint32_t depth, Observer trace) const {
    using Op = MemoryOpsRequest::Operation;
    using Tag = memory_ops_detail::CellTag;
    using Cell = memory_ops_detail::Cell;
    const auto require = [](bool ok) {
        if (!ok) throw StorageError{3, "invalid memory operation operand"};
    };

    // Slot 0 = ctx.source, Slot 1 = ctx.destination, Slot 2 = freshly allocated array, Slot 3 = ctx.boxed.
    uint32_t alloc_id = 0;
    uint32_t alloc_len = 0;
    uint32_t src_mgr_len = ctx.source.length;
    uint32_t dst_mgr_len = ctx.destination.length;
    std::u16string err_msg;

    const auto obj_key = [](uint32_t id, uint32_t domain) -> uint64_t {
        return id ? ((uint64_t{domain} << 32) | id) : 0ull;
    };
    const auto slot_backing = [&](uint32_t s) -> const Backing& {
        require(s <= 1u);
        return s == 0 ? ctx.source : ctx.destination;
    };
    const auto slot_key = [&](uint32_t s) -> uint64_t {
        if (s == 0) return obj_key(ctx.source.id, ctx.source.domain);
        if (s == 1) return obj_key(ctx.destination.id, ctx.destination.domain);
        if (s == 2) return obj_key(alloc_id, request_.element == 5 ? 1u : request_.element == 3 ? 2u : 0u);
        if (s == 3) return obj_key(ctx.boxed.id, ctx.boxed.domain);
        require(false);
        return 0;
    };
    const auto slot_len = [&](uint32_t s) -> uint32_t {
        if (s == 0) return ctx.source.is_manager ? src_mgr_len : ctx.source.length;
        if (s == 1) return ctx.destination.is_manager ? dst_mgr_len : ctx.destination.length;
        if (s == 2) return alloc_len;
        if (s == 3) return 0;
        require(false);
        return 0;
    };
    const auto literal = [&](uint64_t tok) {
        const metadata::PeView pe(image().bytes);
        return metadata::UserStringHeap(pe).read(static_cast<uint32_t>(tok), 0, 1024);
    };
    const auto num = [](uint64_t v, bool w = false) -> Cell { return {Tag::Number, v, 0, 0, 0, w}; };

    const auto run_scalar_move = [&](uint32_t dst_slot, uint32_t dst_off, uint32_t src_slot, uint32_t src_off,
                                     uint64_t byte_len, uint32_t frames) {
        require(move_ && ctx.borrow_scalar && !request_.is_object());
        const uint32_t w = request_.width();
        require(w && (byte_len % w) == 0);
        const uint32_t count = static_cast<uint32_t>(byte_len / w);
        LinkedByteMove::Trace ev;
        if (trace) {
            ev = [&](const Method& parent, const Instruction& site, const Method& child, const char* act) {
                if (act) trace(image(), parent, site, child, act);
            };
        }
        if (!count) {
            unsigned char dummy = 0;
            move_->run(&dummy, &dummy, 0, budget, frames, ev);
            return;
        }
        const auto src_reg = ctx.borrow_scalar(src_slot, src_off, count, false);
        const auto dst_reg = ctx.borrow_scalar(dst_slot, dst_off, count, true);
        require(src_reg.length == count && dst_reg.length == count && src_reg.read && dst_reg.write);
        const uint64_t diff = src_reg.offset > dst_reg.offset ? src_reg.offset - dst_reg.offset
                                                              : dst_reg.offset - src_reg.offset;
        const bool shared = src_reg.storage == dst_reg.storage && diff < byte_len;
        const uint64_t extra = shared ? diff : 0;
        if (byte_len > SIZE_MAX - extra) throw StorageError{7, "projected memory copy too large"};
        const size_t nbytes = static_cast<size_t>(byte_len);
        const size_t first = shared && src_reg.offset > dst_reg.offset ? static_cast<size_t>(extra) : 0;
        const size_t last = shared && src_reg.offset < dst_reg.offset ? static_cast<size_t>(extra) : 0;
        std::vector<unsigned char> buf(nbytes + static_cast<size_t>(extra));
        std::vector<unsigned char> out;
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t v = src_reg.read(i);
            for (uint32_t k = 0; k < w; ++k)
                buf[first + size_t{i} * w + k] = static_cast<unsigned char>(v >> (8 * k));
        }
        if (shared) {
            move_->run({buf.data(), buf.size(), first, last}, nbytes, budget, frames, ev);
        } else {
            out.resize(nbytes);
            move_->run(buf.data(), out.data(), nbytes, budget, frames, ev);
        }
        const auto& result_bytes = shared ? buf : out;
        for (uint32_t i = 0; i < count; ++i) {
            uint64_t v = 0;
            for (uint32_t k = 0; k < w; ++k)
                v |= uint64_t{result_bytes[last + size_t{i} * w + k]} << (8 * k);
            dst_reg.write(i, v);
        }
    };

    using ArgArray = std::array<Cell, 4>;

    const auto exec = [&](auto& self, const Node& node, ArgArray args, uint32_t frames) -> Cell {
        if (!frames) throw StorageError{7, "memory operation call depth"};
        const auto& fn = node.body;
        const auto& method = *fn.method;
        std::array<Cell, 8> st{};
        std::array<Cell, 8> loc{};
        Cell self_val{};
        if (method.name == ".ctor") {
            if (method.type == "System.Memory`1" || method.type == "System.ReadOnlyMemory`1")
                self_val = {Tag::MemVal, 0, 0, 0, 0};
            else if (method.type == "System.Span`1" || method.type == "System.ReadOnlySpan`1")
                self_val = {Tag::SpanVal, 0, 0, 0, 0};
            else if (method.type == "System.Index") self_val = {Tag::IndexVal, 0};
            else if (method.type == "System.ValueTuple`2") self_val = {Tag::PairVal, 0};
            else if (method.type == "System.Runtime.CompilerServices.TypeHandle")
                self_val = {Tag::NativeHandle, 0};
        }
        size_t sp = 0;
        const auto push = [&](Cell v) {
            require(sp < method.max_stack && sp < st.size() && v.tag != Tag::Empty);
            st[sp++] = v;
        };
        const auto pop = [&]() -> Cell {
            require(sp != 0);
            return st[--sp];
        };
        const auto take_num = [&]() -> Cell {
            const auto v = pop();
            require(v.tag == Tag::Number);
            return v;
        };
        const auto deref = [&](const Cell& ref) -> const Cell& {
            if (ref.tag == Tag::LocalRef) return loc.at(static_cast<size_t>(ref.bits));
            if (ref.tag == Tag::ArgRef) return args.at(static_cast<size_t>(ref.bits));
            if (ref.tag == Tag::SelfRef) return self_val;
            return ref;
        };
        const auto assign_ref = [&](const Cell& ref, Cell val) {
            if (ref.tag == Tag::LocalRef) loc.at(static_cast<size_t>(ref.bits)) = val;
            else if (ref.tag == Tag::ArgRef) args.at(static_cast<size_t>(ref.bits)) = val;
            else if (ref.tag == Tag::SelfRef) self_val = val;
            else require(false);
        };

        for (size_t pc = 0; pc < fn.code.size();) {
            if (!budget) throw StorageError{7, "memory operation instruction budget"};
            --budget;
            const auto& edge = node.edges.at(pc);
            const auto& ins = fn.code[pc++];
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: case 0x05:
                push(args.at(ins.op - 2));
                break;
            case 0x0f: // ldarga.s
                push({Tag::ArgRef, ins.operand});
                break;
            case 0x10: // starg.s
                args.at(ins.operand) = pop();
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                push(loc.at(ins.operand));
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                loc.at(ins.operand) = pop();
                break;
            case 0x12: // ldloca.s
                push({Tag::LocalRef, ins.operand});
                break;
            case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
            case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                push(num(ins.operand));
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
            case 0x4a: { // ldind.i4 (Int32::GetHashCode)
                const auto ref = pop();
                const auto& target = deref(ref);
                require(target.tag == Tag::Number);
                push(num(static_cast<uint32_t>(target.bits)));
                break;
            }
            case 0x50: { // ldind.ref (MethodTableAuxiliaryData::get_ExposedClassObject)
                const auto ptr = pop();
                require(ptr.tag == Tag::ClassPtr && ptr.bits != 0);
                push({Tag::RuntimeType, ptr.bits});
                break;
            }
            case 0x71: { // ldobj
                const auto ref = pop();
                push(deref(ref));
                break;
            }
            case 0x8c: { // box (HashCode::Combine<int,int,int>: value types always box non-null)
                const auto v = pop();
                require(v.tag == Tag::Number);
                push({Tag::BoxedObj, 1});
                break;
            }
            case 0x8d: { // newarr
                const auto len = take_num().bits;
                require(ctx.allocate_array && !alloc_id && len && len <= INT32_MAX);
                alloc_id = ctx.allocate_array(static_cast<uint32_t>(len));
                alloc_len = static_cast<uint32_t>(len);
                require(alloc_id != 0);
                push({Tag::ObjRef, slot_key(2), 0, alloc_len, 2});
                break;
            }
            case 0x8e: { // ldlen
                const auto arr = pop();
                require(arr.tag == Tag::ObjRef && arr.bits != 0);
                push(num(arr.b));
                break;
            }
            case 0xfe15: { // initobj
                const auto dst = pop();
                if (method.type == "System.HashCode") assign_ref(dst, num(0));
                else if (method.type == "System.Span`1" || method.type == "System.ReadOnlySpan`1")
                    assign_ref(dst, {Tag::SpanVal, 0, 0, 0, 0});
                else assign_ref(dst, {Tag::MemVal, 0, 0, 0, 0});
                break;
            }
            case 0xfe1c: // sizeof
                push(num(request_.width()));
                break;
            case 0x72: // ldstr
                push({Tag::TextToken, ins.operand});
                break;
            case 0xd0: // ldtoken
                require(edge.action != Action::Unreachable && edge.child != 0);
                push({Tag::TypeHandle, edge.child});
                break;
            case 0x74: { // castclass String
                const auto o = pop();
                require(edge.action == Action::StringCast && o.tag == Tag::ObjRef);
                push(o);
                break;
            }
            case 0x75: { // isinst
                const auto o = pop();
                if (edge.action == Action::RuntimeTypeCast) {
                    require(o.tag == Tag::RuntimeType);
                    push(o);
                } else {
                    require(o.tag == Tag::BoxedObj);
                    const bool want_ro = edge.action == Action::IsInstReadOnlyMemory;
                    const bool match = ctx.boxed.valid && ctx.boxed.element == request_.element &&
                                       ctx.boxed.readonly == want_ro;
                    push({Tag::BoxedObj, match ? 1ull : 0ull});
                }
                break;
            }
            case 0xa5: { // unbox.any
                const auto o = pop();
                require(o.tag == Tag::BoxedObj && ctx.boxed.valid && ctx.boxed.element == request_.element);
                const bool want_ro = edge.action == Action::UnboxReadOnlyMemory;
                require(ctx.boxed.readonly == want_ro);
                push({Tag::MemVal, slot_key(3), 3, ctx.boxed.start, ctx.boxed.count});
                break;
            }
            case 0x58: case 0x59: case 0x5a: {
                const auto r = take_num();
                const auto l = take_num();
                const uint64_t v = ins.op == 0x58 ? l.bits + r.bits :
                                   ins.op == 0x59 ? l.bits - r.bits : l.bits * r.bits;
                const bool w = l.wide || r.wide;
                push(num(w ? v : static_cast<uint32_t>(v), w));
                break;
            }
            case 0x5f: case 0x60: case 0x61: case 0x62: case 0x64: {
                const auto r = take_num();
                const auto l = pop();
                require(l.tag == Tag::Number || (ins.op == 0x5f && l.tag == Tag::NativeHandle));
                uint64_t res = 0;
                if (ins.op == 0x5f) res = l.bits & r.bits;
                else if (ins.op == 0x60) res = static_cast<uint32_t>(l.bits) | static_cast<uint32_t>(r.bits);
                else if (ins.op == 0x61) res = static_cast<uint32_t>(l.bits) ^ static_cast<uint32_t>(r.bits);
                else if (ins.op == 0x62) res = static_cast<uint32_t>(l.bits) << (r.bits & 31u);
                else res = static_cast<uint32_t>(l.bits) >> (r.bits & 31u);
                push(num(res, l.wide || r.wide));
                break;
            }
            case 0x66: // not
                push(num(static_cast<uint32_t>(~take_num().bits)));
                break;
            case 0x69: // conv.i4
                push(num(static_cast<uint32_t>(take_num().bits), false));
                break;
            case 0x6e: case 0xd3: case 0xe0: { // conv.u8 / conv.i / conv.u
                const auto v = pop();
                if (ins.op == 0xe0 && v.tag == Tag::LocalRef) push(v);
                else {
                    require(v.tag == Tag::Number);
                    push(num(v.wide ? v.bits : static_cast<uint32_t>(v.bits), true));
                }
                break;
            }
            case 0xfe01: { // ceq
                const auto r = pop();
                const auto l = pop();
                require(l.tag == r.tag);
                push(num(l.bits == r.bits ? 1u : 0u));
                break;
            }
            case 0xfe03: { // cgt.un
                const auto r = take_num().bits;
                const auto l = take_num().bits;
                push(num(l > r ? 1u : 0u));
                break;
            }
            case 0xfe04: { // clt
                const auto r = static_cast<int32_t>(static_cast<uint32_t>(take_num().bits));
                const auto l = static_cast<int32_t>(static_cast<uint32_t>(take_num().bits));
                push(num(l < r ? 1u : 0u));
                break;
            }
            case 0x2b: case 0x38: // br.s / br
                pc = ins.target;
                break;
            case 0x2c: case 0x2d: case 0x39: { // brfalse / brtrue
                const auto v = pop();
                const bool nz = v.bits != 0;
                if (nz == (ins.op == 0x2d)) pc = ins.target;
                break;
            }
            case 0x2f: { // bge.s
                const auto r = static_cast<int32_t>(static_cast<uint32_t>(take_num().bits));
                const auto l = static_cast<int32_t>(static_cast<uint32_t>(take_num().bits));
                if (l >= r) pc = ins.target;
                break;
            }
            case 0x33: { // bne.un.s
                const auto r = pop();
                const auto l = pop();
                require(l.tag == r.tag);
                if (l.bits != r.bits) pc = ins.target;
                break;
            }
            case 0x35: case 0x36: case 0x37: { // bgt.un / ble.un / blt.un
                const auto r = take_num().bits;
                const auto l = take_num().bits;
                const bool take_br = ins.op == 0x35 ? (l > r) : ins.op == 0x36 ? (l <= r) : (l < r);
                if (take_br) pc = ins.target;
                break;
            }
            case 0x45: { // switch
                const auto k = take_num().bits;
                if (k < ins.targets.size()) pc = ins.targets[static_cast<size_t>(k)];
                break;
            }
            case 0x7e: { // ldsfld HashCode.s_seed
                require(edge.action == Action::HashSeedRead && ctx.load_hash_seed);
                uint32_t seed = 0;
                if (!ctx.load_hash_seed(seed)) {
                    if (frames < 2) throw StorageError{7, "hash seed initializer depth"};
                    if (trace) trace(image(), method, ins, *edge.callee, "enter");
                    try {
                        (void)self(self, nodes_.at(edge.child), {}, frames - 1);
                    } catch (...) {
                        if (trace) trace(image(), method, ins, *edge.callee, "unwind");
                        throw;
                    }
                    if (trace) trace(image(), method, ins, *edge.callee, "return");
                    require(ctx.load_hash_seed(seed));
                }
                push(num(seed));
                break;
            }
            case 0x80: { // stsfld HashCode.s_seed
                require(edge.action == Action::HashSeedWrite && ctx.store_hash_seed);
                ctx.store_hash_seed(static_cast<uint32_t>(take_num().bits));
                break;
            }
            case 0x7b: case 0x7c: { // ldfld / ldflda
                const auto raw_owner = pop();
                const auto& own = deref(raw_owner);
                switch (edge.action) {
                case Action::MemoryObject:
                    require(own.tag == Tag::MemVal);
                    push({Tag::ObjRef, own.bits, 0, own.bits ? slot_len(own.a) : 0u, own.a});
                    break;
                case Action::MemoryIndex:
                    require(own.tag == Tag::MemVal);
                    push(num(own.b));
                    break;
                case Action::MemoryCount:
                    require(own.tag == Tag::MemVal);
                    push(num(own.c));
                    break;
                case Action::SpanReference:
                    require(own.tag == Tag::SpanVal);
                    push({Tag::PtrRef, own.b, own.a, 0, own.c});
                    break;
                case Action::SpanLength:
                    require(own.tag == Tag::SpanVal);
                    push(num(own.c));
                    break;
                case Action::StringLength:
                    require(own.tag == Tag::ObjRef);
                    if (!own.bits)
                        throw Failure{{6, method.token, ins.il, "System.NullReferenceException", &image()}, {}, {}, false};
                    push(num(own.b));
                    break;
                case Action::StringFirstChar:
                    require(own.tag == Tag::ObjRef);
                    if (!own.bits)
                        throw Failure{{6, method.token, ins.il, "System.NullReferenceException", &image()}, {}, {}, false};
                    push({Tag::PtrRef, 0, own.c, 0, own.b});
                    break;
                case Action::IndexValue:
                    require(own.tag == Tag::IndexVal);
                    push(num(own.bits));
                    break;
                case Action::RangeStart:
                    require(own.tag == Tag::RangeVal);
                    push({Tag::IndexVal, own.a});
                    break;
                case Action::RangeEnd:
                    require(own.tag == Tag::RangeVal);
                    push({Tag::IndexVal, own.b});
                    break;
                case Action::Item1:
                    require(own.tag == Tag::PairVal);
                    push(num(own.a));
                    break;
                case Action::Item2:
                    require(own.tag == Tag::PairVal);
                    push(num(own.b));
                    break;
                case Action::TypeField:
                    require(own.tag == Tag::TypeHandle && own.bits != 0);
                    push({Tag::RuntimeType, own.bits});
                    break;
                case Action::NativeField:
                    require(own.tag == Tag::RuntimeType && own.bits != 0);
                    push({Tag::NativeHandle, own.bits});
                    break;
                case Action::AddressField:
                    require(own.tag == Tag::NativeHandle && own.bits != 0);
                    push({Tag::NativeHandle, own.bits});
                    break;
                case Action::TableFlags:
                    require(own.tag == Tag::NativeHandle && own.bits != 0);
                    // Value types (int/byte/char) have MethodTable value-type category bit 0x00040000;
                    // reference types (System.Object) have category 0.
                    push(num(request_.is_object() ? 0u : 0x00040000u));
                    break;
                case Action::ComponentFlags:
                    require(own.tag == Tag::MethodTable);
                    push(num(own.a ? 0x80000000u : 0u));
                    break;
                case Action::AuxiliaryData:
                    require(own.tag == Tag::MethodTable && own.bits != 0);
                    push({Tag::AuxData, own.bits});
                    break;
                case Action::ExposedClass:
                    require(own.tag == Tag::AuxData && own.bits != 0);
                    push({Tag::ClassSlot, own.bits});
                    break;
                default:
                    require(false);
                }
                break;
            }
            case 0x7d: { // stfld
                const auto val = pop();
                const auto dst = pop();
                require(dst.tag == Tag::SelfRef);
                switch (edge.action) {
                case Action::MemoryObject:
                    require(val.tag == Tag::ObjRef);
                    self_val.tag = Tag::MemVal;
                    self_val.bits = val.bits;
                    self_val.a = val.c;
                    break;
                case Action::MemoryIndex:
                    require(val.tag == Tag::Number);
                    self_val.b = static_cast<uint32_t>(val.bits);
                    break;
                case Action::MemoryCount:
                    require(val.tag == Tag::Number);
                    self_val.c = static_cast<uint32_t>(val.bits);
                    break;
                case Action::SpanReference:
                    require(val.tag == Tag::PtrRef);
                    self_val.tag = Tag::SpanVal;
                    self_val.a = val.a;
                    self_val.b = static_cast<uint32_t>(val.bits);
                    break;
                case Action::SpanLength:
                    require(val.tag == Tag::Number);
                    self_val.c = static_cast<uint32_t>(val.bits);
                    break;
                case Action::IndexValue:
                    require(val.tag == Tag::Number);
                    self_val = {Tag::IndexVal, static_cast<uint32_t>(val.bits)};
                    break;
                case Action::Item1:
                    require(val.tag == Tag::Number);
                    self_val.a = static_cast<uint32_t>(val.bits);
                    break;
                case Action::Item2:
                    require(val.tag == Tag::Number);
                    self_val.b = static_cast<uint32_t>(val.bits);
                    break;
                case Action::AddressField:
                    require(val.tag == Tag::NativeHandle);
                    self_val = {Tag::NativeHandle, val.bits};
                    break;
                default:
                    require(false);
                }
                break;
            }
            case 0x7a: { // throw
                const auto ex = pop();
                const char* reason = ex.tag == Tag::RangeErr ? "System.ArgumentOutOfRangeException" :
                                     ex.tag == Tag::NullErr ? "System.ArgumentNullException" :
                                     ex.tag == Tag::ShortErr ? "System.ArgumentException" :
                                     ex.tag == Tag::MismatchErr ? "System.ArrayTypeMismatchException" :
                                     ex.tag == Tag::IndexErr ? "System.IndexOutOfRangeException" : nullptr;
                require(reason != nullptr);
                const auto param = ex.bits ? literal(ex.bits) : std::u16string{};
                const bool named_p = ex.tag == Tag::RangeErr || ex.tag == Tag::NullErr;
                if (trace) trace(image(), method, ins, method, "throw");
                throw Failure{{6, method.token, ins.il, reason, &image()}, err_msg, param, named_p};
            }
            case 0x28: case 0x6f: case 0x73: {
                const auto& callee = *edge.callee;
                const auto emit = [&](const char* act) {
                    if (trace) trace(image(), method, ins, callee, act);
                };
                if (edge.action == Action::Call || edge.action == Action::Construct ||
                    edge.action == Action::ScalarMove || edge.action == Action::ArrayEmpty) {
                    if (frames < 2) throw StorageError{7, "memory operation call depth"};
                    emit("enter");
                    try {
                        if (edge.action == Action::ArrayEmpty) {
                            require(empty_ && ctx.empty_array && !alloc_id);
                            alloc_id = ctx.empty_array(*empty_);
                            alloc_len = 0;
                            require(alloc_id != 0);
                            push({Tag::ObjRef, slot_key(2), 0, 0, 2});
                        } else if (edge.action == Action::ScalarMove) {
                            const auto byte_count = take_num().bits;
                            const auto from_ptr = pop();
                            const auto to_ptr = pop();
                            require(from_ptr.tag == Tag::PtrRef && to_ptr.tag == Tag::PtrRef);
                            run_scalar_move(to_ptr.a, static_cast<uint32_t>(to_ptr.bits),
                                            from_ptr.a, static_cast<uint32_t>(from_ptr.bits),
                                            byte_count, frames - 1);
                        } else {
                            ArgArray sub{};
                            const bool inst = !(callee.flags & 0x10u);
                            const bool is_new = edge.action == Action::Construct;
                            const size_t n = callee.parameter_count + (inst ? 1u : 0u);
                            require(n <= sub.size() && (!is_new || inst));
                            for (size_t k = n; k > (is_new ? 1u : 0u); --k) sub[k - 1] = pop();
                            if (is_new) sub[0] = {Tag::SelfRef};
                            else if (inst && (sub[0].tag == Tag::LocalRef || sub[0].tag == Tag::ArgRef ||
                                              sub[0].tag == Tag::SelfRef)) {
                                // By-value structs passed by address keep a snapshot unless mutating ctor.
                                sub[0] = deref(sub[0]);
                            }
                            const auto res = self(self, nodes_.at(edge.child), sub, frames - 1);
                            if (res.tag != Tag::Empty) push(res);
                        }
                    } catch (...) {
                        emit("unwind");
                        throw;
                    }
                    emit("return");
                    break;
                }

                // Service calls (intrinsics / runtime helpers / exception constructors)
                emit("service");
                switch (edge.action) {
                case Action::ComponentTable: {
                    const auto o = pop();
                    require(o.tag == Tag::ObjRef && o.bits != 0);
                    const auto& bk = slot_backing(o.c);
                    const uint32_t tid = bk.is_string ? string_type_id_ :
                                         bk.is_manager ? (array_type_id_ | 0x20000000u) :
                                         bk.exact_array ? array_type_id_ : (array_type_id_ | 0x40000000u);
                    push({Tag::MethodTable, tid, bk.is_manager ? 0u : 1u});
                    break;
                }
                case Action::ClassPointer: {
                    const auto slot = pop();
                    require(slot.tag == Tag::ClassSlot && slot.bits != 0);
                    push({Tag::ClassPtr, slot.bits});
                    break;
                }
                case Action::NullRef:
                    push({Tag::PtrRef, 0, 0, 0, 0});
                    break;
                case Action::StringAs:
                case Action::ArrayCast:
                case Action::ManagerCast: {
                    const auto o = pop();
                    require(o.tag == Tag::ObjRef);
                    push(o);
                    break;
                }
                case Action::ManagerView: {
                    const auto o = pop();
                    require(o.tag == Tag::ObjRef && o.c <= 1u);
                    const auto& bk = slot_backing(o.c);
                    require(bk.is_manager && bk.manager_span);
                    const uint32_t len = bk.manager_span();
                    if (o.c == 0) src_mgr_len = len;
                    else dst_mgr_len = len;
                    push({Tag::SpanVal, 0, o.c, 0, len});
                    break;
                }
                case Action::ArrayReference: {
                    const auto arr = pop();
                    require(arr.tag == Tag::ObjRef && arr.bits != 0);
                    push({Tag::PtrRef, 0, arr.c, 0, arr.b});
                    break;
                }
                case Action::Add: {
                    const auto off = take_num().bits;
                    const auto ptr = pop();
                    require(ptr.tag == Tag::PtrRef);
                    const uint64_t next = ptr.bits + off;
                    require(next <= slot_len(ptr.a));
                    push({Tag::PtrRef, next, ptr.a, 0, ptr.c});
                    break;
                }
                case Action::AddByteOffset: {
                    const auto byte_off = take_num().bits;
                    const auto ptr = pop();
                    require(ptr.tag == Tag::PtrRef);
                    const uint32_t w = request_.width();
                    require(w && (byte_off % w) == 0);
                    const uint64_t next = ptr.bits + (byte_off / w);
                    require(next <= slot_len(ptr.a));
                    push({Tag::PtrRef, next, ptr.a, 0, ptr.c});
                    break;
                }
                case Action::As: {
                    const auto ptr = pop();
                    require(ptr.tag == Tag::PtrRef);
                    push(ptr);
                    break;
                }
                case Action::AreSame: {
                    const auto p2 = pop();
                    const auto p1 = pop();
                    require(p1.tag == Tag::PtrRef && p2.tag == Tag::PtrRef);
                    const bool same = slot_key(p1.a) == slot_key(p2.a) && p1.bits == p2.bits;
                    push(num(same ? 1u : 0u));
                    break;
                }
                case Action::ByteOffset: {
                    const auto target = pop();
                    const auto origin = pop();
                    require(origin.tag == Tag::PtrRef && target.tag == Tag::PtrRef);
                    const uint32_t w = request_.width();
                    if (slot_key(origin.a) != slot_key(target.a)) {
                        // Disjoint storage: report a large offset >= byteCount so forward batching runs.
                        push(num(UINT64_MAX, true));
                    } else {
                        const int64_t diff = (static_cast<int64_t>(target.bits) - static_cast<int64_t>(origin.bits)) *
                                             static_cast<int64_t>(w);
                        push(num(static_cast<uint64_t>(diff), true));
                    }
                    break;
                }
                case Action::ContainsReferences:
                    push(num(request_.is_object() ? 1u : 0u));
                    break;
                case Action::ObjectBulkMove: {
                    const auto byte_len = take_num().bits;
                    const auto src_ptr = pop();
                    const auto dst_ptr = pop();
                    require(request_.is_object() && ctx.copy_objects &&
                            src_ptr.tag == Tag::PtrRef && dst_ptr.tag == Tag::PtrRef);
                    const uint32_t w = request_.width();
                    require(w && (byte_len % w) == 0);
                    const uint32_t count = static_cast<uint32_t>(byte_len / w);
                    if (count) {
                        ctx.copy_objects(dst_ptr.a, static_cast<uint32_t>(dst_ptr.bits),
                                         src_ptr.a, static_cast<uint32_t>(src_ptr.bits), count);
                    }
                    break;
                }
                case Action::FastPollGC:
                    break;
                case Action::TryGetHashCode: {
                    const auto o = pop();
                    require(o.tag == Tag::ObjRef && ctx.identity_hash);
                    const uint32_t h = o.bits ? ctx.identity_hash(o.bits) : 0u;
                    require(!o.bits || h != 0);
                    push(num(h));
                    break;
                }
                case Action::GetRandomBytes: {
                    const auto len = take_num().bits;
                    const auto dst_ptr = pop();
                    require(len == 4 && dst_ptr.tag == Tag::LocalRef);
                    require(static_cast<bool>(ctx.random_seed));
                    assign_ref(dst_ptr, num(ctx.random_seed()));
                    break;
                }
                case Action::Message: {
                    const auto tok = pop();
                    require(tok.tag == Tag::TextToken);
                    err_msg = linked_resource(image(), literal(tok.bits));
                    push({Tag::TextToken, 0});
                    break;
                }
                case Action::RangeException:
                    push({Tag::RangeErr, 0});
                    break;
                case Action::NamedRangeException: {
                    const auto param = pop();
                    require(param.tag == Tag::TextToken && param.bits != 0);
                    push({Tag::RangeErr, param.bits});
                    break;
                }
                case Action::NullException: {
                    const auto param = pop();
                    require(param.tag == Tag::TextToken && param.bits != 0);
                    push({Tag::NullErr, param.bits});
                    break;
                }
                case Action::ShortException: {
                    const auto param = pop();
                    const auto msg = pop();
                    require(param.tag == Tag::TextToken && param.bits != 0 &&
                            msg.tag == Tag::TextToken && msg.bits == 0);
                    push({Tag::ShortErr, param.bits});
                    break;
                }
                case Action::MismatchException:
                    push({Tag::MismatchErr, 0});
                    break;
                case Action::IndexOutOfRangeException:
                    push({Tag::IndexErr, 0});
                    break;
                default:
                    throw StorageError{5, "unsupported memory operation service"};
                }
                break;
            }
            case 0x2a: // ret
                require(sp <= 1);
                if (method.name == ".ctor") {
                    require(!sp);
                    return self_val;
                }
                return sp ? pop() : Cell{Tag::Empty};
            default:
                throw StorageError{3, "unexpected memory operation instruction"};
            }
        }
        throw StorageError{3, "memory operation return missing"};
    };

    // Prepare root arguments matching the exact CoreLib entry method signature.
    ArgArray root_args{};
    const auto op = request_.operation;
    if (request_.string_extension()) {
        root_args[0] = {Tag::ObjRef, slot_key(0), 0, ctx.source.length, 0};
        if (op == Op::ExtAsMemoryStringStart) root_args[1] = num(ctx.arg0);
        else if (op == Op::ExtAsMemoryStringIndex) root_args[1] = {Tag::IndexVal, ctx.arg0};
        else if (op == Op::ExtAsMemoryStringRange) root_args[1] = {Tag::RangeVal, 0, ctx.arg0, ctx.arg1};
        else if (op == Op::ExtAsMemoryStringStartLen) {
            root_args[1] = num(ctx.arg0);
            root_args[2] = num(ctx.arg1);
        }
    } else if (request_.array_extension()) {
        root_args[0] = {Tag::ObjRef, slot_key(0), 0, ctx.source.length, 0};
        if (op == Op::ExtAsMemoryArrayStart) root_args[1] = num(ctx.arg0);
        else if (op == Op::ExtAsMemoryArrayIndex) root_args[1] = {Tag::IndexVal, ctx.arg0};
        else if (op == Op::ExtAsMemoryArrayRange) root_args[1] = {Tag::RangeVal, 0, ctx.arg0, ctx.arg1};
        else if (op == Op::ExtAsMemoryArrayStartLen) {
            root_args[1] = num(ctx.arg0);
            root_args[2] = num(ctx.arg1);
        }
    } else if (op == Op::ExtCopyToMemory) {
        root_args[0] = {Tag::ObjRef, slot_key(0), 0, ctx.source.length, 0};
        root_args[1] = {Tag::MemVal, slot_key(1), 1, ctx.destination.start, ctx.destination.count};
    } else if (request_.object_span()) {
        if (op == Op::ObjectSpanCtor) {
            root_args[0] = {Tag::SelfRef};
            root_args[1] = {Tag::ObjRef, slot_key(0), 0, ctx.source.length, 0};
            if (request_.arity == 3) {
                root_args[2] = num(ctx.arg0);
                root_args[3] = num(ctx.arg1);
            }
        } else if (op == Op::ObjectSpanImplicitArray) {
            root_args[0] = {Tag::ObjRef, slot_key(0), 0, ctx.source.length, 0};
        } else if (op != Op::ObjectSpanEmpty) {
            root_args[0] = {Tag::SpanVal, 0, 0, ctx.source.start, ctx.source.count};
            if (op == Op::ObjectSpanItem || op == Op::ObjectSpanSlice) {
                root_args[1] = num(ctx.arg0);
                if (request_.arity == 2) root_args[2] = num(ctx.arg1);
            } else if (op == Op::ObjectSpanCopyTo || op == Op::ObjectSpanTryCopyTo) {
                root_args[1] = {Tag::SpanVal, 0, 1, ctx.destination.start, ctx.destination.count};
            }
        }
    } else {
        if (op == Op::MemoryCtor) {
            root_args[0] = {Tag::SelfRef};
            root_args[1] = {Tag::ObjRef, slot_key(0), 0, ctx.source.length, 0};
            if (request_.arity == 3) {
                root_args[2] = num(ctx.arg0);
                root_args[3] = num(ctx.arg1);
            }
        } else if (op == Op::MemoryArray) {
            root_args[0] = {Tag::ObjRef, slot_key(0), 0, ctx.source.length, 0};
        } else if (op != Op::MemoryEmpty) {
            root_args[0] = {Tag::MemVal, slot_key(0), 0, ctx.source.start, ctx.source.count};
            if (op == Op::MemorySlice) {
                root_args[1] = num(ctx.arg0);
                if (request_.arity == 2) root_args[2] = num(ctx.arg1);
            } else if (op == Op::MemoryCopyTo || op == Op::MemoryTryCopyTo || op == Op::MemoryEquals) {
                root_args[1] = {Tag::MemVal, slot_key(1), 1, ctx.destination.start, ctx.destination.count};
            } else if (op == Op::MemoryEqualsObject) {
                root_args[1] = {Tag::BoxedObj, ctx.boxed.valid ? 1ull : 0ull};
            }
        }
    }

    const auto out = exec(exec, nodes_.front(), root_args, depth);
    if (request_.returns_memory()) {
        require(out.tag == Tag::MemVal);
        const uint32_t backing_id = out.bits ? ctx.source.id : 0u;
        return {out.b, out.c, 0, backing_id};
    }
    if (op == Op::MemorySpan || op == Op::ObjectSpanCtor || op == Op::ObjectSpanImplicitArray ||
        op == Op::ObjectSpanToReadOnly || op == Op::ObjectSpanEmpty || op == Op::ObjectSpanSlice) {
        require(out.tag == Tag::SpanVal);
        const uint32_t backing_id = (op == Op::ObjectSpanEmpty || !ctx.source.id) ? 0u : ctx.source.id;
        return {out.b, out.c, 0, backing_id};
    }
    if (op == Op::ObjectSpanItem) {
        require(out.tag == Tag::PtrRef);
        return {static_cast<uint32_t>(out.bits), 0, 0, ctx.source.id};
    }
    if (op == Op::MemoryToArray || op == Op::ObjectSpanToArray) {
        require(out.tag == Tag::ObjRef && alloc_id != 0);
        return {0, alloc_len, alloc_id, alloc_id};
    }
    if (op == Op::MemoryCopyTo || op == Op::ExtCopyToMemory || op == Op::ObjectSpanCopyTo) {
        require(out.tag == Tag::Empty);
        return {};
    }
    require(out.tag == Tag::Number);
    return {0, 0, static_cast<uint32_t>(out.bits), 0};
}

}  // namespace novaclr::vm::typed
