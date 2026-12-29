// Included inside Executor in execute.cpp. Executes structurally verified
// .NET 10.0.14 CoreLib IL for System.HashCode and all reachable CoreLib
// GetHashCode/Marvin/Enum/Nullable/BitOperations/Interop/SR callees.
// Preserves copy-on-mutate struct value semantics, context-scoped persistent
// CoreLib seeds (s_seed and Marvin.DefaultSeed) via ArrayStatics::wide_fields,
// GC rooting across user GetHashCode callbacks, and exact audit events.

    HashCodeState hash_code_read(Value value, Location site) const {
        if (value.kind != Kind::HashCode) site.error(3, "invalid HashCode value");
        if (!value.bits) return HashCodeState{};
        if (value.bits > hash_codes_.size()) site.error(3, "HashCode pool index out of range");
        return hash_codes_[value.bits - 1];
    }

    Value hash_code_store(const HashCodeState& state, Location site) {
        if (state.v1 == 0 && state.v2 == 0 && state.v3 == 0 && state.v4 == 0 &&
            state.q1 == 0 && state.q2 == 0 && state.q3 == 0 && state.length == 0) {
            return {0u, Kind::HashCode};
        }
        if (hash_codes_.size() >= 65536) site.error(7, "HashCode pool limit");
        hash_codes_.push_back(state);
        return {static_cast<uint32_t>(hash_codes_.size()), Kind::HashCode};
    }

    uint32_t hash_code_find_class_override(uint32_t class_token) const {
        uint32_t cur = class_token;
        for (uint32_t depth = 0; depth < 32 && (cur >> 24) == 2; ++depth) {
            for (const auto& [key, fn] : plan_.methods) {
                if (fn.origin || fn.owner != cur || !fn.method) continue;
                if (fn.method->name != "GetHashCode") continue;
                if ((fn.method->flags & 0x0550u) != 0x0040u) continue;
                if (fn.signature.instance && fn.signature.parameters.empty() &&
                    fn.signature.result == Type{Kind::I32} && key == fn.method->token)
                    return key;
            }
            const auto cls = plan_.classes.find(cur);
            if (cls == plan_.classes.end() || !cls->second.base) break;
            cur = cls->second.base;
        }
        return 0;
    }

    uint32_t hash_code_identity(Value value) const {
        if (!value.bits) return 0u;
        uint32_t hash = value.bits ^ (static_cast<uint32_t>(value.kind) * 0x9e3779b9u);
        hash = (hash ^ (hash >> 16)) * 0x85ebca6bu;
        return (hash ^ (hash >> 13)) & 0x03ffffffu;
    }

    enum class HashSlotTag : uint8_t {
        I32,
        I64,
        F32,
        F64,
        HashThis,
        HashFieldRef,
        FrameAddr,
        BytePtr,
        SpanVal,
        StrVal,
        GenVal,
        EnumVal,
        EnumRawRef,
        NullableRef,
        ObjVal,
        ExceptionVal,
    };
    struct HashSlot {
        uint64_t bits = 0;
        HashSlotTag tag = HashSlotTag::I32;
        uint32_t aux = 0;
        uint32_t aux2 = 0;
    };

    void hash_code_call(Frame& frame, const Instruction& entry, Location site, const Call& bound,
                        Value receiver, const std::vector<Value>& args) {
        using Op = LinkedHashCode::Op;
        using ArgKind = LinkedHashCode::ArgKind;
        using ArgSpec = LinkedHashCode::ArgSpec;
        using FieldOp = LinkedHashCode::FieldOp;
        using ServiceOp = LinkedHashCode::ServiceOp;

        const auto* graph = plan_.dependencies
            ? plan_.dependencies->hash_code(*plan_.image, bound.method, *frame.function, entry.constraint)
            : nullptr;
        const bool expected_callvirt = entry.constraint != 0;
        if (!graph || !graph->matches(bound) || entry.tail ||
            entry.op != (expected_callvirt ? 0x6fu : 0x28u) ||
            (bound.signature.instance && receiver.kind != Kind::HashCodeAddress) ||
            args.size() != bound.signature.parameters.size()) {
            site.error(3, "invalid linked HashCode call site");
        }
        if (!state_.arrays) site.error(3, "missing linked static scope");

        CallbackFrame roots(callbacks_, receiver, args);
        const auto& image = graph->core().image;

        HashCodeState hc_state{};
        if (bound.signature.instance) {
            hc_state = hash_code_read(slot(receiver, site), site);
        }

        // Byte buffers for AddBytes span (id=0) and String::GetHashCode UTF-16LE bytes (id>=1).
        std::vector<std::vector<uint8_t>> byte_bufs;
        if (graph->op() == Op::AddBytes) {
            const Value span = args.at(0);
            if (span.kind != Kind::ReadOnlyByteSpan) site.error(3, "invalid AddBytes span argument");
            std::vector<uint8_t> buf(span.count);
            for (uint32_t i = 0; i < span.count; ++i) {
                if (span.stack_backed) {
                    buf[i] = static_cast<uint8_t>(blocks_.read(span.bits, span.index + i, 1));
                } else {
                    buf[i] = bytes_.read(span.bits, span.index + i);
                }
            }
            byte_bufs.push_back(std::move(buf));
        }

        // Generic argument values table (indices 0..N-1) and extra boxed/nullable temp items.
        struct GenItem {
            ArgSpec spec;
            Value val;
            bool initialized = true; // false for initobj default
        };
        std::vector<GenItem> gen_items;
        gen_items.reserve(args.size() + 4);
        if (graph->op() == Op::Add || graph->op() == Op::Combine) {
            const auto& specs = graph->arg_specs();
            for (size_t i = 0; i < specs.size(); ++i) {
                gen_items.push_back({specs[i], args.at(i), true});
            }
        }

        using SlotTag = HashSlotTag;
        using Slot = HashSlot;

        std::vector<Slot> cell_arena;
        cell_arena.reserve(128);

        auto nullable_present = [&](const ArgSpec& spec, Value v) -> bool {
            if (spec.kind != ArgKind::Nullable) return false;
            if (v.kind == Kind::NullableInt || v.kind == Kind::NullableBool) return v.high != 0;
            if (v.kind == Kind::NullableNumeric) return optional_bits(v, true, site).has_value();
            if (v.kind == Kind::NullableStruct) return v.bits != 0;
            site.error(3, "invalid Nullable value in HashCode");
        };

        auto nullable_payload = [&](const ArgSpec& spec, Value v, ArgSpec& out_inner) -> Value {
            out_inner = ArgSpec{};
            out_inner.kind = spec.inner_kind;
            out_inner.cor_element = spec.inner_cor_element;
            out_inner.owner_token = spec.inner_owner_token;
            out_inner.callback = spec.inner_callback;
            if (v.kind == Kind::NullableInt) return {v.bits, Kind::I32};
            if (v.kind == Kind::NullableBool) return {v.bits ? 1u : 0u, Kind::I32};
            if (v.kind == Kind::NullableNumeric) {
                const auto bits = optional_bits(v, true, site);
                if (!bits.has_value()) return {0u, Kind::I32};
                if (spec.inner_kind == ArgKind::PrimF32) return Value::from({Kind::F32, *bits});
                if (spec.inner_kind == ArgKind::PrimF64) return Value::from({Kind::F64, *bits});
                if (spec.inner_kind == ArgKind::PrimI64 || spec.inner_kind == ArgKind::PrimU64 ||
                    ((spec.inner_kind == ArgKind::PrimNInt || spec.inner_kind == ArgKind::PrimNUInt) && sizeof(void*) == 8) ||
                    (spec.inner_kind == ArgKind::Enum && spec.inner_cor_element >= 10))
                    return Value::from({Kind::I64, *bits});
                return {static_cast<uint32_t>(*bits), Kind::I32};
            }
            if (v.kind == Kind::NullableStruct) return {v.bits, Kind::Struct};
            site.error(3, "invalid Nullable payload in HashCode");
        };

        auto hash_field_ptr = [&](FieldOp f) -> uint32_t* {
            switch (f) {
            case FieldOp::HashV1: return &hc_state.v1;
            case FieldOp::HashV2: return &hc_state.v2;
            case FieldOp::HashV3: return &hc_state.v3;
            case FieldOp::HashV4: return &hc_state.v4;
            case FieldOp::HashQ1: return &hc_state.q1;
            case FieldOp::HashQ2: return &hc_state.q2;
            case FieldOp::HashQ3: return &hc_state.q3;
            case FieldOp::HashLength: return &hc_state.length;
            default: site.error(3, "invalid HashCode instance field");
            }
        };

        auto is_array_kind = [](Kind k) -> bool {
            switch (k) {
            case Kind::Array: case Kind::ByteArray: case Kind::BooleanArray:
            case Kind::I8Array: case Kind::I16Array: case Kind::U16Array:
            case Kind::U32Array: case Kind::CharArray: case Kind::LongArray:
            case Kind::ULongArray: case Kind::SingleArray: case Kind::DoubleArray:
            case Kind::StringArray: case Kind::ObjectArray: case Kind::StructArray:
            case Kind::DelegateArray: case Kind::DecimalArray: case Kind::NullableIntegerArray:
                return true;
            default:
                return false;
            }
        };

        // Recursive CoreLib IL interpreter.
        auto run_il = [&](auto&& self, uint32_t method_token, const std::vector<Slot>& il_args,
                          const ArgSpec* active_specs, size_t active_spec_count, uint32_t depth) -> Slot {
            if (frames_.size() + depth >= depth_) site.error(7, "HashCode call depth");
            const auto& body = graph->method(method_token);
            const auto& fn = body.fn;
            if (body.kind != LinkedHashCode::CoreKind::IL) site.error(3, "expected CoreLib IL body");
            if (il_args.size() != body.param_count) site.error(3, "HashCode IL argument count mismatch");

            const uint32_t arg_base = static_cast<uint32_t>(cell_arena.size());
            cell_arena.insert(cell_arena.end(), il_args.begin(), il_args.end());
            const uint32_t loc_base = static_cast<uint32_t>(cell_arena.size());
            cell_arena.resize(loc_base + fn.method->local_count);

            struct ArenaRestore {
                std::vector<Slot>& arena;
                size_t saved;
                ~ArenaRestore() { arena.resize(saved); }
            } arena_guard{cell_arena, arg_base};

            std::vector<Slot> stk;
            stk.reserve(fn.method->max_stack ? fn.method->max_stack : 8u);
            auto push = [&](Slot s) { stk.push_back(s); };
            auto pop = [&]() -> Slot {
                if (stk.empty()) site.error(3, "HashCode IL stack underflow");
                Slot s = stk.back();
                stk.pop_back();
                return s;
            };

            auto call_core_il = [&](uint32_t target_tok, const Instruction& site_ins, uint32_t site_operand,
                                    const std::vector<Slot>& child_args, const ArgSpec* child_specs,
                                    size_t child_spec_count) -> Slot {
#ifdef NOVACLR_BCL_AUDIT
                const auto& callee = *graph->method(target_tok).fn.method;
                const auto* sha = image.sha256.data();
                const auto emit = [&](const char* action) {
                    priority_linked(sha, fn.method->token, site_ins.il, site_operand, sha,
                                    callee.token, callee.type.c_str(), callee.name.c_str(), action);
                };
                emit("enter");
                try {
#else
                (void)site_ins;
                (void)site_operand;
#endif
                    Slot res = self(self, target_tok, child_args, child_specs, child_spec_count, depth + 1);
#ifdef NOVACLR_BCL_AUDIT
                    emit("return");
#endif
                    return res;
#ifdef NOVACLR_BCL_AUDIT
                } catch (...) {
                    emit("unwind");
                    throw;
                }
#endif
            };

            auto dispatch_constrained = [&](const ArgSpec& spec, Value val, const Instruction& call_ins) -> Slot {
                auto invoke_user_callback = [&](uint32_t cb_token, Value recv_val) -> Slot {
                    if (!plan_.methods.count(cb_token))
                        site.error(5, "unprepared HashCode user GetHashCode override");
                    struct DepthGuard {
                        uint32_t& d;
                        uint32_t delta;
                        ~DepthGuard() { d += delta; }
                    } dguard{depth_, depth + 1};
                    if (depth_ <= depth + 1) site.error(7, "HashCode callback depth");
                    depth_ -= (depth + 1);
                    Instruction callsite = call_ins;
                    callsite.operand = graph->object_hash_token();
#ifdef NOVACLR_BCL_AUDIT
                    const auto& obj_m = *graph->method(graph->object_hash_token()).fn.method;
                    const auto* sha = image.sha256.data();
                    priority_linked(sha, fn.method->token, callsite.il, callsite.operand, sha,
                                    obj_m.token, obj_m.type.c_str(), obj_m.name.c_str(), "service");
#endif
                    const SequenceServiceSite origin{&image, fn.method, &callsite};
                    CallbackFrame cb_roots(callbacks_, recv_val, {});
                    const Value res = sequence_callback(cb_token, {recv_val}, site, &origin);
                    if (res.kind != Kind::I32) site.error(3, "invalid user GetHashCode result");
                    return {static_cast<uint32_t>(res.bits), SlotTag::I32};
                };

                auto dispatch_prim = [&](ArgKind pk, uint64_t raw_bits) -> Slot {
                    const uint32_t ptok = graph->prim_hash_token(pk);
                    if (!ptok) site.error(3, "missing CoreLib primitive GetHashCode");
                    const uint32_t slot_idx = static_cast<uint32_t>(cell_arena.size());
                    SlotTag ptag = SlotTag::I32;
                    if (pk == ArgKind::PrimI64 || pk == ArgKind::PrimU64 ||
                        ((pk == ArgKind::PrimNInt || pk == ArgKind::PrimNUInt) && sizeof(void*) == 8))
                        ptag = SlotTag::I64;
                    else if (pk == ArgKind::PrimF32) ptag = SlotTag::F32;
                    else if (pk == ArgKind::PrimF64) ptag = SlotTag::F64;
                    cell_arena.push_back({raw_bits, ptag});
                    struct PopOne { std::vector<Slot>& a; ~PopOne() { a.pop_back(); } } pop_one{cell_arena};
                    return call_core_il(ptok, call_ins, graph->object_hash_token(),
                                        {{slot_idx, SlotTag::FrameAddr}}, nullptr, 0);
                };

                auto dispatch_enum = [&](uint64_t raw_bits, uint8_t cor) -> Slot {
                    const uint32_t etok = graph->enum_hash_token();
                    if (!etok) site.error(3, "missing CoreLib Enum::GetHashCode");
                    return call_core_il(etok, call_ins, graph->object_hash_token(),
                                        {{raw_bits, SlotTag::EnumVal, cor}}, nullptr, 0);
                };

                auto dispatch_object_identity = [&](Value obj_v) -> Slot {
                    const uint32_t idx = static_cast<uint32_t>(gen_items.size());
                    gen_items.push_back({ArgSpec{}, obj_v, true});
                    return call_core_il(graph->object_hash_token(), call_ins, graph->object_hash_token(),
                                        {{0, SlotTag::ObjVal, idx}}, nullptr, 0);
                };

                switch (spec.kind) {
                case ArgKind::PrimBool: case ArgKind::PrimChar: case ArgKind::PrimI8: case ArgKind::PrimU8:
                case ArgKind::PrimI16: case ArgKind::PrimU16: case ArgKind::PrimI32: case ArgKind::PrimU32:
                    return dispatch_prim(spec.kind, val.bits);
                case ArgKind::PrimI64: case ArgKind::PrimU64:
                case ArgKind::PrimF32: case ArgKind::PrimF64:
                case ArgKind::PrimNInt: case ArgKind::PrimNUInt:
                    return dispatch_prim(spec.kind, val.numeric().bits);
                case ArgKind::String:
                    if (!val.bits) return {0, SlotTag::I32};
                    return call_core_il(graph->string_hash_token(), call_ins, graph->object_hash_token(),
                                        {{val.bits, SlotTag::StrVal}}, nullptr, 0);
                case ArgKind::Enum:
                    return dispatch_enum(spec.cor_element >= 10 ? val.numeric().bits : static_cast<uint64_t>(val.bits),
                                         spec.cor_element);
                case ArgKind::Nullable: {
                    const uint32_t ntok = graph->nullable_hash_token();
                    if (!ntok) site.error(3, "missing CoreLib Nullable::GetHashCode");
                    const uint32_t gidx = static_cast<uint32_t>(gen_items.size());
                    gen_items.push_back({spec, val, true});
                    ArgSpec inner{};
                    inner.kind = spec.inner_kind;
                    inner.cor_element = spec.inner_cor_element;
                    inner.owner_token = spec.inner_owner_token;
                    inner.callback = spec.inner_callback;
                    return call_core_il(ntok, call_ins, graph->object_hash_token(),
                                        {{0, SlotTag::NullableRef, gidx}}, &inner, 1);
                }
                case ArgKind::HashCode:
                    // CoreLib System.HashCode::GetHashCode throws NotSupportedException.
                    return call_core_il(graph->hash_get_hash_token(), call_ins, graph->object_hash_token(),
                                        {{0, SlotTag::HashThis}}, nullptr, 0);
                case ArgKind::Array:
                    return dispatch_object_identity(val);
                case ArgKind::UserStruct: {
                    if (val.kind != Kind::Struct || !val.bits) site.error(3, "invalid HashCode struct argument");
                    const uint32_t copy_id = values_.clone(val.bits);
                    return invoke_user_callback(spec.callback, {copy_id, Kind::StructAddress});
                }
                case ArgKind::UserClass: {
                    if (!val.bits) return {0, SlotTag::I32};
                    const uint32_t runtime_cls = val.kind == Kind::Object ? storage_.type(val.bits) : 0u;
                    uint32_t cb = runtime_cls ? hash_code_find_class_override(runtime_cls) : spec.callback;
                    if (!cb && runtime_cls == spec.owner_token) cb = spec.callback;
                    if (cb) return invoke_user_callback(cb, val);
                    return dispatch_object_identity(val);
                }
                case ArgKind::Object: {
                    if (!val.bits) return {0, SlotTag::I32};
                    if (val.kind == Kind::String) {
                        return call_core_il(graph->string_hash_token(), call_ins, graph->object_hash_token(),
                                            {{val.bits, SlotTag::StrVal}}, nullptr, 0);
                    }
                    if (is_array_kind(val.kind)) {
                        return dispatch_object_identity(val);
                    }
                    if (val.kind == Kind::BoxedStruct) {
                        const uint32_t stype = values_.type(val.bits);
                        const uint32_t cb = hash_code_find_class_override(stype);
                        if (!cb) site.error(5, "unsupported boxed struct without GetHashCode override");
                        const uint32_t copy_id = values_.clone(val.bits);
                        return invoke_user_callback(cb, {copy_id, Kind::StructAddress});
                    }
                    if (val.kind == Kind::Object) {
                        if (boxed_hash_codes_.count(val.bits)) {
                            return call_core_il(graph->hash_get_hash_token(), call_ins, graph->object_hash_token(),
                                                {{0, SlotTag::HashThis}}, nullptr, 0);
                        }
                        if (boxed_enums_.count(val.bits)) {
                            if (storage_.boxed(val.bits, Kind::I8))  return dispatch_enum(storage_.unbox(val.bits, Kind::I8), 4);
                            if (storage_.boxed(val.bits, Kind::U8))  return dispatch_enum(storage_.unbox(val.bits, Kind::U8), 5);
                            if (storage_.boxed(val.bits, Kind::I16)) return dispatch_enum(storage_.unbox(val.bits, Kind::I16), 6);
                            if (storage_.boxed(val.bits, Kind::U16)) return dispatch_enum(storage_.unbox(val.bits, Kind::U16), 7);
                            if (storage_.boxed(val.bits, Kind::I32)) return dispatch_enum(storage_.unbox(val.bits, Kind::I32), 8);
                            if (storage_.boxed(val.bits, Kind::U32)) return dispatch_enum(storage_.unbox(val.bits, Kind::U32), 9);
                            if (storage_.boxed(val.bits, Kind::I64)) return dispatch_enum(storage_.unbox_i64(val.bits, Kind::I64), 10);
                            if (storage_.boxed(val.bits, Kind::U64)) return dispatch_enum(storage_.unbox_i64(val.bits, Kind::U64), 11);
                            site.error(3, "invalid boxed enum storage");
                        }
                        if (storage_.boxed(val.bits, Kind::Boolean))
                            return dispatch_prim(ArgKind::PrimBool, storage_.unbox(val.bits, Kind::Boolean));
                        if (storage_.boxed(val.bits, Kind::Character))
                            return dispatch_prim(ArgKind::PrimChar, storage_.unbox(val.bits, Kind::Character));
                        if (storage_.boxed(val.bits, Kind::I8))
                            return dispatch_prim(ArgKind::PrimI8, storage_.unbox(val.bits, Kind::I8));
                        if (storage_.boxed(val.bits, Kind::U8))
                            return dispatch_prim(ArgKind::PrimU8, storage_.unbox(val.bits, Kind::U8));
                        if (storage_.boxed(val.bits, Kind::I16))
                            return dispatch_prim(ArgKind::PrimI16, storage_.unbox(val.bits, Kind::I16));
                        if (storage_.boxed(val.bits, Kind::U16))
                            return dispatch_prim(ArgKind::PrimU16, storage_.unbox(val.bits, Kind::U16));
                        if (storage_.boxed(val.bits, Kind::I32))
                            return dispatch_prim(ArgKind::PrimI32, storage_.unbox(val.bits, Kind::I32));
                        if (storage_.boxed(val.bits, Kind::U32))
                            return dispatch_prim(ArgKind::PrimU32, storage_.unbox(val.bits, Kind::U32));
                        if (storage_.boxed(val.bits, Kind::I64))
                            return dispatch_prim(ArgKind::PrimI64, storage_.unbox_i64(val.bits, Kind::I64));
                        if (storage_.boxed(val.bits, Kind::U64))
                            return dispatch_prim(ArgKind::PrimU64, storage_.unbox_i64(val.bits, Kind::U64));
                        if (storage_.boxed(val.bits, Kind::F32))
                            return dispatch_prim(ArgKind::PrimF32, storage_.unbox_i64(val.bits, Kind::F32));
                        if (storage_.boxed(val.bits, Kind::F64))
                            return dispatch_prim(ArgKind::PrimF64, storage_.unbox_i64(val.bits, Kind::F64));
                        if (storage_.boxed(val.bits, Kind::BoxIntPtr))
                            return dispatch_prim(ArgKind::PrimNInt, storage_.unbox_i64(val.bits, Kind::BoxIntPtr));
                        if (storage_.boxed(val.bits, Kind::BoxUIntPtr))
                            return dispatch_prim(ArgKind::PrimNUInt, storage_.unbox_i64(val.bits, Kind::BoxUIntPtr));
                        const uint32_t rcls = storage_.type(val.bits);
                        if (rcls && plan_.classes.count(rcls)) {
                            if (const uint32_t cb = hash_code_find_class_override(rcls))
                                return invoke_user_callback(cb, val);
                        }
                        return dispatch_object_identity(val);
                    }
                    site.error(5, "unsupported runtime object in HashCode");
                }
                }
                site.error(3, "unreachable HashCode argument kind");
            };

            auto is_wide = [](const Slot& s) -> bool { return s.tag == SlotTag::I64; };

            for (size_t pc = 0; pc < fn.code.size();) {
                const auto& ins = fn.code[pc];
                const FieldOp fop = body.site_field[pc];
                const uint32_t target_tok = body.site_target[pc];
                const ServiceOp svc_op = body.site_service[pc];
                const uint8_t gen_idx = body.site_generic[pc];
                if (!remaining_) throw ir::Error{7, fn.method->token, ins.il, "instruction limit", &image};
                --remaining_;

                bool jumped = false;
                switch (ins.op) {
                case 0x00: break;
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                    push(cell_arena.at(arg_base + ins.operand));
                    break;
                case 0x0f:
                    push({arg_base + ins.operand, SlotTag::FrameAddr});
                    break;
                case 0x10:
                    cell_arena.at(arg_base + ins.operand) = pop();
                    break;
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                    push(cell_arena.at(loc_base + ins.operand));
                    break;
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                    cell_arena.at(loc_base + ins.operand) = pop();
                    break;
                case 0x12:
                    push({loc_base + ins.operand, SlotTag::FrameAddr});
                    break;
                case 0x14:
                    push({0u, SlotTag::I32});
                    break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c:
                case 0x1d: case 0x1e: case 0x1f: case 0x20:
                    push({static_cast<uint32_t>(ins.operand), SlotTag::I32});
                    break;
                case 0x21:
                    push({ins.wide, SlotTag::I64});
                    break;
                case 0x25: {
                    const Slot top = pop();
                    push(top);
                    push(top);
                    break;
                }
                case 0x26:
                    pop();
                    break;
                case 0x2a: {
                    if (body.has_return) return pop();
                    return Slot{};
                }
                case 0x2b: case 0x38:
                    pc = ins.target;
                    jumped = true;
                    break;
                case 0x2c: case 0x39: {
                    const Slot v = pop();
                    if (v.bits == 0) { pc = ins.target; jumped = true; }
                    break;
                }
                case 0x2d: case 0x3a: {
                    const Slot v = pop();
                    if (v.bits != 0) { pc = ins.target; jumped = true; }
                    break;
                }
                case 0x2e: case 0x3b: { // beq
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool eq = (is_wide(l) || is_wide(r)) ? (l.bits == r.bits)
                                                               : (static_cast<uint32_t>(l.bits) == static_cast<uint32_t>(r.bits));
                    if (eq) { pc = ins.target; jumped = true; }
                    break;
                }
                case 0x33: case 0x40: { // bne.un
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool ne = (is_wide(l) || is_wide(r)) ? (l.bits != r.bits)
                                                               : (static_cast<uint32_t>(l.bits) != static_cast<uint32_t>(r.bits));
                    if (ne) { pc = ins.target; jumped = true; }
                    break;
                }
                case 0x2f: case 0x3c: { // bge (signed)
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool cond = (is_wide(l) || is_wide(r))
                        ? (static_cast<int64_t>(l.bits) >= static_cast<int64_t>(r.bits))
                        : (static_cast<int32_t>(l.bits) >= static_cast<int32_t>(r.bits));
                    if (cond) { pc = ins.target; jumped = true; }
                    break;
                }
                case 0x30: case 0x3d: { // bgt (signed)
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool cond = (is_wide(l) || is_wide(r))
                        ? (static_cast<int64_t>(l.bits) > static_cast<int64_t>(r.bits))
                        : (static_cast<int32_t>(l.bits) > static_cast<int32_t>(r.bits));
                    if (cond) { pc = ins.target; jumped = true; }
                    break;
                }
                case 0x31: case 0x3e: { // ble (signed)
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool cond = (is_wide(l) || is_wide(r))
                        ? (static_cast<int64_t>(l.bits) <= static_cast<int64_t>(r.bits))
                        : (static_cast<int32_t>(l.bits) <= static_cast<int32_t>(r.bits));
                    if (cond) { pc = ins.target; jumped = true; }
                    break;
                }
                case 0x32: case 0x3f: { // blt (signed)
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool cond = (is_wide(l) || is_wide(r))
                        ? (static_cast<int64_t>(l.bits) < static_cast<int64_t>(r.bits))
                        : (static_cast<int32_t>(l.bits) < static_cast<int32_t>(r.bits));
                    if (cond) { pc = ins.target; jumped = true; }
                    break;
                }
                case 0x34: case 0x41: { // bge.un
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool cond = (is_wide(l) || is_wide(r))
                        ? (l.bits >= r.bits)
                        : (static_cast<uint32_t>(l.bits) >= static_cast<uint32_t>(r.bits));
                    if (cond) { pc = ins.target; jumped = true; }
                    break;
                }
                case 0x35: case 0x42: { // bgt.un
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool cond = (is_wide(l) || is_wide(r))
                        ? (l.bits > r.bits)
                        : (static_cast<uint32_t>(l.bits) > static_cast<uint32_t>(r.bits));
                    if (cond) { pc = ins.target; jumped = true; }
                    break;
                }
                case 0x36: case 0x43: { // ble.un
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool cond = (is_wide(l) || is_wide(r))
                        ? (l.bits <= r.bits)
                        : (static_cast<uint32_t>(l.bits) <= static_cast<uint32_t>(r.bits));
                    if (cond) { pc = ins.target; jumped = true; }
                    break;
                }
                case 0x37: case 0x44: { // blt.un
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool cond = (is_wide(l) || is_wide(r))
                        ? (l.bits < r.bits)
                        : (static_cast<uint32_t>(l.bits) < static_cast<uint32_t>(r.bits));
                    if (cond) { pc = ins.target; jumped = true; }
                    break;
                }
                case 0x45: { // switch
                    const uint32_t idx = static_cast<uint32_t>(pop().bits);
                    if (idx < ins.targets.size()) {
                        pc = ins.targets[idx];
                        jumped = true;
                    }
                    break;
                }
                case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d:
                case 0x4e: case 0x4f: { // ldind.*
                    const Slot addr = pop();
                    if (addr.tag == SlotTag::BytePtr) {
                        if (ins.op != 0x47) site.error(3, "invalid byte pointer ldind");
                        const auto& buf = byte_bufs.at(addr.aux);
                        if (addr.bits >= buf.size()) site.error(3, "byte pointer out of bounds");
                        push({buf[static_cast<size_t>(addr.bits)], SlotTag::I32});
                        break;
                    }
                    uint64_t raw = 0;
                    if (addr.tag == SlotTag::FrameAddr) {
                        raw = cell_arena.at(static_cast<size_t>(addr.bits)).bits;
                    } else if (addr.tag == SlotTag::EnumRawRef) {
                        raw = addr.bits;
                    } else if (addr.tag == SlotTag::HashFieldRef) {
                        raw = *hash_field_ptr(static_cast<FieldOp>(addr.aux));
                    } else {
                        site.error(3, "invalid HashCode ldind address");
                    }
                    switch (ins.op) {
                    case 0x46: push({static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(raw))), SlotTag::I32}); break;
                    case 0x47: push({static_cast<uint32_t>(static_cast<uint8_t>(raw)), SlotTag::I32}); break;
                    case 0x48: push({static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(raw))), SlotTag::I32}); break;
                    case 0x49: push({static_cast<uint32_t>(static_cast<uint16_t>(raw)), SlotTag::I32}); break;
                    case 0x4a: case 0x4b: push({static_cast<uint32_t>(raw), SlotTag::I32}); break;
                    case 0x4c: push({raw, SlotTag::I64}); break;
                    case 0x4d: push({sizeof(void*) == 8 ? raw : static_cast<uint32_t>(raw),
                                     sizeof(void*) == 8 ? SlotTag::I64 : SlotTag::I32}); break;
                    case 0x4e: push({static_cast<uint32_t>(raw), SlotTag::F32}); break;
                    case 0x4f: push({raw, SlotTag::F64}); break;
                    default: break;
                    }
                    break;
                }
                case 0x54: { // stind.i4
                    const Slot val = pop();
                    const Slot addr = pop();
                    if (addr.tag == SlotTag::FrameAddr) {
                        cell_arena.at(static_cast<size_t>(addr.bits)) = {static_cast<uint32_t>(val.bits), SlotTag::I32};
                    } else if (addr.tag == SlotTag::HashFieldRef) {
                        *hash_field_ptr(static_cast<FieldOp>(addr.aux)) = static_cast<uint32_t>(val.bits);
                    } else {
                        site.error(3, "invalid HashCode stind.i4 address");
                    }
                    break;
                }
                case 0x58: { // add
                    const Slot r = pop();
                    const Slot l = pop();
                    if (is_wide(l) || is_wide(r)) push({l.bits + r.bits, SlotTag::I64});
                    else push({static_cast<uint32_t>(l.bits) + static_cast<uint32_t>(r.bits), SlotTag::I32});
                    break;
                }
                case 0x59: { // sub
                    const Slot r = pop();
                    const Slot l = pop();
                    if (is_wide(l) || is_wide(r)) push({l.bits - r.bits, SlotTag::I64});
                    else push({static_cast<uint32_t>(l.bits) - static_cast<uint32_t>(r.bits), SlotTag::I32});
                    break;
                }
                case 0x5a: { // mul
                    const Slot r = pop();
                    const Slot l = pop();
                    if (is_wide(l) || is_wide(r)) push({l.bits * r.bits, SlotTag::I64});
                    else push({static_cast<uint32_t>(l.bits) * static_cast<uint32_t>(r.bits), SlotTag::I32});
                    break;
                }
                case 0x5b: { // div (signed)
                    const Slot r = pop();
                    const Slot l = pop();
                    if (is_wide(l) || is_wide(r)) {
                        const int64_t b = static_cast<int64_t>(r.bits);
                        if (!b) site.error(6, "System.DivideByZeroException");
                        push({static_cast<uint64_t>(static_cast<int64_t>(l.bits) / b), SlotTag::I64});
                    } else {
                        const int32_t b = static_cast<int32_t>(r.bits);
                        if (!b) site.error(6, "System.DivideByZeroException");
                        push({static_cast<uint32_t>(static_cast<int32_t>(l.bits) / b), SlotTag::I32});
                    }
                    break;
                }
                case 0x5c: { // div.un
                    const Slot r = pop();
                    const Slot l = pop();
                    if (is_wide(l) || is_wide(r)) {
                        if (!r.bits) site.error(6, "System.DivideByZeroException");
                        push({l.bits / r.bits, SlotTag::I64});
                    } else {
                        const uint32_t b = static_cast<uint32_t>(r.bits);
                        if (!b) site.error(6, "System.DivideByZeroException");
                        push({static_cast<uint32_t>(l.bits) / b, SlotTag::I32});
                    }
                    break;
                }
                case 0x5d: { // rem (signed)
                    const Slot r = pop();
                    const Slot l = pop();
                    if (is_wide(l) || is_wide(r)) {
                        const int64_t b = static_cast<int64_t>(r.bits);
                        if (!b) site.error(6, "System.DivideByZeroException");
                        push({static_cast<uint64_t>(static_cast<int64_t>(l.bits) % b), SlotTag::I64});
                    } else {
                        const int32_t b = static_cast<int32_t>(r.bits);
                        if (!b) site.error(6, "System.DivideByZeroException");
                        push({static_cast<uint32_t>(static_cast<int32_t>(l.bits) % b), SlotTag::I32});
                    }
                    break;
                }
                case 0x5e: { // rem.un
                    const Slot r = pop();
                    const Slot l = pop();
                    if (is_wide(l) || is_wide(r)) {
                        if (!r.bits) site.error(6, "System.DivideByZeroException");
                        push({l.bits % r.bits, SlotTag::I64});
                    } else {
                        const uint32_t b = static_cast<uint32_t>(r.bits);
                        if (!b) site.error(6, "System.DivideByZeroException");
                        push({static_cast<uint32_t>(l.bits) % b, SlotTag::I32});
                    }
                    break;
                }
                case 0x5f: { // and
                    const Slot r = pop();
                    const Slot l = pop();
                    if (is_wide(l) || is_wide(r)) push({l.bits & r.bits, SlotTag::I64});
                    else push({static_cast<uint32_t>(l.bits) & static_cast<uint32_t>(r.bits), SlotTag::I32});
                    break;
                }
                case 0x60: { // or
                    const Slot r = pop();
                    const Slot l = pop();
                    if (is_wide(l) || is_wide(r)) push({l.bits | r.bits, SlotTag::I64});
                    else push({static_cast<uint32_t>(l.bits) | static_cast<uint32_t>(r.bits), SlotTag::I32});
                    break;
                }
                case 0x61: { // xor
                    const Slot r = pop();
                    const Slot l = pop();
                    if (is_wide(l) || is_wide(r)) push({l.bits ^ r.bits, SlotTag::I64});
                    else push({static_cast<uint32_t>(l.bits) ^ static_cast<uint32_t>(r.bits), SlotTag::I32});
                    break;
                }
                case 0x62: { // shl
                    const Slot r = pop();
                    const Slot l = pop();
                    if (is_wide(l)) push({l.bits << (r.bits & 63u), SlotTag::I64});
                    else push({static_cast<uint32_t>(l.bits) << (r.bits & 31u), SlotTag::I32});
                    break;
                }
                case 0x63: { // shr (arithmetic)
                    const Slot r = pop();
                    const Slot l = pop();
                    if (is_wide(l)) push({static_cast<uint64_t>(static_cast<int64_t>(l.bits) >> (r.bits & 63u)), SlotTag::I64});
                    else push({static_cast<uint32_t>(static_cast<int32_t>(l.bits) >> (r.bits & 31u)), SlotTag::I32});
                    break;
                }
                case 0x64: { // shr.un
                    const Slot r = pop();
                    const Slot l = pop();
                    if (is_wide(l)) push({l.bits >> (r.bits & 63u), SlotTag::I64});
                    else push({static_cast<uint32_t>(l.bits) >> (r.bits & 31u), SlotTag::I32});
                    break;
                }
                case 0x66: { // not
                    const Slot l = pop();
                    if (is_wide(l)) push({~l.bits, SlotTag::I64});
                    else {
                        const uint32_t inverted = ~static_cast<uint32_t>(l.bits);
                        push({static_cast<uint64_t>(inverted), SlotTag::I32});
                    }
                    break;
                }
                case 0x69: case 0x6d: { // conv.i4 / conv.u4
                    const Slot v = pop();
                    push({static_cast<uint32_t>(v.bits), SlotTag::I32});
                    break;
                }
                case 0x6a: { // conv.i8
                    const Slot v = pop();
                    const uint64_t out = is_wide(v)
                        ? v.bits
                        : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits)));
                    push({out, SlotTag::I64});
                    break;
                }
                case 0x6e: { // conv.u8
                    const Slot v = pop();
                    const uint64_t out = is_wide(v) ? v.bits : static_cast<uint64_t>(static_cast<uint32_t>(v.bits));
                    push({out, SlotTag::I64});
                    break;
                }
                case 0xd3: { // conv.i
                    const Slot v = pop();
                    if (v.tag == SlotTag::FrameAddr || v.tag == SlotTag::BytePtr) {
                        push(v);
                    } else if constexpr (sizeof(void*) == 8) {
                        const uint64_t out = is_wide(v)
                            ? v.bits
                            : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits)));
                        push({out, SlotTag::I64});
                    } else {
                        push({static_cast<uint32_t>(v.bits), SlotTag::I32});
                    }
                    break;
                }
                case 0xe0: { // conv.u
                    const Slot v = pop();
                    if (v.tag == SlotTag::FrameAddr || v.tag == SlotTag::BytePtr) {
                        push(v);
                    } else if constexpr (sizeof(void*) == 8) {
                        const uint64_t out = is_wide(v) ? v.bits : static_cast<uint64_t>(static_cast<uint32_t>(v.bits));
                        push({out, SlotTag::I64});
                    } else {
                        push({static_cast<uint32_t>(v.bits), SlotTag::I32});
                    }
                    break;
                }
                case 0xfe01: { // ceq
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool eq = (is_wide(l) || is_wide(r)) ? (l.bits == r.bits)
                                                               : (static_cast<uint32_t>(l.bits) == static_cast<uint32_t>(r.bits));
                    push({eq ? 1u : 0u, SlotTag::I32});
                    break;
                }
                case 0xfe02: { // cgt
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool gt = (is_wide(l) || is_wide(r))
                        ? (static_cast<int64_t>(l.bits) > static_cast<int64_t>(r.bits))
                        : (static_cast<int32_t>(l.bits) > static_cast<int32_t>(r.bits));
                    push({gt ? 1u : 0u, SlotTag::I32});
                    break;
                }
                case 0xfe03: { // cgt.un
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool gt = (is_wide(l) || is_wide(r))
                        ? (l.bits > r.bits)
                        : (static_cast<uint32_t>(l.bits) > static_cast<uint32_t>(r.bits));
                    push({gt ? 1u : 0u, SlotTag::I32});
                    break;
                }
                case 0xfe04: { // clt
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool lt = (is_wide(l) || is_wide(r))
                        ? (static_cast<int64_t>(l.bits) < static_cast<int64_t>(r.bits))
                        : (static_cast<int32_t>(l.bits) < static_cast<int32_t>(r.bits));
                    push({lt ? 1u : 0u, SlotTag::I32});
                    break;
                }
                case 0xfe05: { // clt.un
                    const Slot r = pop();
                    const Slot l = pop();
                    const bool lt = (is_wide(l) || is_wide(r))
                        ? (l.bits < r.bits)
                        : (static_cast<uint32_t>(l.bits) < static_cast<uint32_t>(r.bits));
                    push({lt ? 1u : 0u, SlotTag::I32});
                    break;
                }
                case 0xfe15: { // initobj !!k
                    const Slot addr = pop();
                    if (addr.tag != SlotTag::FrameAddr || gen_idx >= active_spec_count)
                        site.error(3, "invalid HashCode initobj");
                    const uint32_t def_id = static_cast<uint32_t>(gen_items.size());
                    gen_items.push_back({active_specs[gen_idx], Value{}, false});
                    cell_arena.at(static_cast<size_t>(addr.bits)) = {0u, SlotTag::GenVal, def_id};
                    break;
                }
                case 0x71: { // ldobj !!k
                    const Slot addr = pop();
                    if (addr.tag != SlotTag::FrameAddr) site.error(3, "invalid HashCode ldobj");
                    push(cell_arena.at(static_cast<size_t>(addr.bits)));
                    break;
                }
                case 0x8c: { // box !!k
                    const Slot val = pop();
                    if (val.tag != SlotTag::GenVal || gen_idx >= active_spec_count)
                        site.error(3, "invalid HashCode box");
                    const auto& item = gen_items.at(val.aux);
                    bool non_null = false;
                    if (!item.spec.nullable_or_ref()) {
                        non_null = true;
                    } else if (!item.initialized) {
                        non_null = false;
                    } else if (item.spec.kind == ArgKind::Nullable) {
                        non_null = nullable_present(item.spec, item.val);
                    } else {
                        non_null = item.val.bits != 0;
                    }
                    push({non_null ? 1u : 0u, SlotTag::I32});
                    break;
                }
                case 0x72: { // ldstr
                    const auto* text = graph->literal(ins.operand);
                    if (!text) site.error(3, "missing CoreLib string literal");
                    push({strings_.create(*text), SlotTag::StrVal});
                    break;
                }
                case 0x7b: { // ldfld
                    const Slot recv = pop();
                    switch (fop) {
                    case FieldOp::HashV1: case FieldOp::HashV2: case FieldOp::HashV3: case FieldOp::HashV4:
                    case FieldOp::HashQ1: case FieldOp::HashQ2: case FieldOp::HashQ3: case FieldOp::HashLength:
                        if (recv.tag != SlotTag::HashThis) site.error(3, "invalid HashCode ldfld receiver");
                        push({*hash_field_ptr(fop), SlotTag::I32});
                        break;
                    case FieldOp::SpanRef: {
                        const Slot span = recv.tag == SlotTag::FrameAddr
                            ? cell_arena.at(static_cast<size_t>(recv.bits)) : recv;
                        if (span.tag != SlotTag::SpanVal) site.error(3, "invalid ReadOnlySpan _reference receiver");
                        push({0u, SlotTag::BytePtr, span.aux});
                        break;
                    }
                    case FieldOp::SpanLength: {
                        const Slot span = recv.tag == SlotTag::FrameAddr
                            ? cell_arena.at(static_cast<size_t>(recv.bits)) : recv;
                        if (span.tag != SlotTag::SpanVal) site.error(3, "invalid ReadOnlySpan _length receiver");
                        push({static_cast<uint32_t>(span.bits), SlotTag::I32});
                        break;
                    }
                    case FieldOp::StringLength: {
                        if (recv.tag != SlotTag::StrVal || !recv.bits) site.error(3, "invalid String _stringLength");
                        push({static_cast<uint32_t>(strings_.text(static_cast<uint32_t>(recv.bits)).size()), SlotTag::I32});
                        break;
                    }
                    case FieldOp::NullableHasValue: {
                        if (recv.tag != SlotTag::NullableRef) site.error(3, "invalid Nullable hasValue receiver");
                        const auto& item = gen_items.at(recv.aux);
                        push({nullable_present(item.spec, item.val) ? 1u : 0u, SlotTag::I32});
                        break;
                    }
                    default:
                        site.error(3, "unsupported HashCode ldfld");
                    }
                    break;
                }
                case 0x7c: { // ldflda
                    const Slot recv = pop();
                    switch (fop) {
                    case FieldOp::HashV1: case FieldOp::HashV2: case FieldOp::HashV3: case FieldOp::HashV4:
                    case FieldOp::HashQ1: case FieldOp::HashQ2: case FieldOp::HashQ3: case FieldOp::HashLength:
                        if (recv.tag != SlotTag::HashThis) site.error(3, "invalid HashCode ldflda receiver");
                        push({0u, SlotTag::HashFieldRef, static_cast<uint32_t>(fop)});
                        break;
                    case FieldOp::StringFirstChar: {
                        if (recv.tag != SlotTag::StrVal || !recv.bits) site.error(3, "invalid String _firstChar");
                        const auto& text = strings_.text(static_cast<uint32_t>(recv.bits));
                        std::vector<uint8_t> utf16(text.size() * 2);
                        for (size_t i = 0; i < text.size(); ++i) {
                            const uint16_t ch = static_cast<uint16_t>(text[i]);
                            utf16[2 * i] = static_cast<uint8_t>(ch & 0xffu);
                            utf16[2 * i + 1] = static_cast<uint8_t>(ch >> 8);
                        }
                        const uint32_t buf_id = static_cast<uint32_t>(byte_bufs.size());
                        byte_bufs.push_back(std::move(utf16));
                        push({0u, SlotTag::BytePtr, buf_id});
                        break;
                    }
                    case FieldOp::NullableValue: {
                        if (recv.tag != SlotTag::NullableRef) site.error(3, "invalid Nullable value receiver");
                        const auto& item = gen_items.at(recv.aux);
                        ArgSpec inner_spec;
                        const Value inner_val = nullable_payload(item.spec, item.val, inner_spec);
                        const uint32_t gidx = static_cast<uint32_t>(gen_items.size());
                        gen_items.push_back({inner_spec, inner_val, true});
                        const uint32_t cell_idx = static_cast<uint32_t>(cell_arena.size());
                        cell_arena.push_back({0u, SlotTag::GenVal, gidx});
                        push({cell_idx, SlotTag::FrameAddr});
                        break;
                    }
                    default:
                        site.error(3, "unsupported HashCode ldflda");
                    }
                    break;
                }
                case 0x7d: { // stfld
                    const Slot val = pop();
                    const Slot recv = pop();
                    if (recv.tag != SlotTag::HashThis) site.error(3, "invalid HashCode stfld receiver");
                    *hash_field_ptr(fop) = static_cast<uint32_t>(val.bits);
                    break;
                }
                case 0x7e: { // ldsfld
                    switch (fop) {
                    case FieldOp::HashSeed: {
                        auto& wf = state_.arrays->framework().wide_fields(image, graph->hash_code_type());
                        if (!wf.values.count(graph->seed_field())) {
                            call_core_il(graph->hash_cctor(), ins, graph->seed_field(), {}, nullptr, 0);
                        }
                        const auto it = wf.values.find(graph->seed_field());
                        if (it == wf.values.end()) site.error(3, "HashCode.s_seed not initialized by .cctor");
                        push({it->second[0], SlotTag::I32});
                        break;
                    }
                    case FieldOp::MarvinSeed: {
                        auto& wf = state_.arrays->framework().wide_fields(image, graph->marvin_type());
                        if (!wf.values.count(graph->marvin_seed_field())) {
                            call_core_il(graph->marvin_cctor(), ins, graph->marvin_seed_field(), {}, nullptr, 0);
                        }
                        const auto it = wf.values.find(graph->marvin_seed_field());
                        if (it == wf.values.end()) site.error(3, "Marvin.DefaultSeed not initialized by .cctor");
                        const uint64_t seed = static_cast<uint64_t>(it->second[0]) |
                                              (static_cast<uint64_t>(it->second[1]) << 32);
                        push({seed, SlotTag::I64});
                        break;
                    }
                    case FieldOp::BitConverterLittleEndian:
                        push({1u, SlotTag::I32});
                        break;
                    case FieldOp::IntPtrZero:
                        push({0u, sizeof(void*) == 8 ? SlotTag::I64 : SlotTag::I32});
                        break;
                    default:
                        site.error(3, "unsupported HashCode ldsfld");
                    }
                    break;
                }
                case 0x80: { // stsfld
                    const Slot val = pop();
                    if (fop == FieldOp::HashSeed) {
                        auto& wf = state_.arrays->framework().wide_fields(image, graph->hash_code_type());
                        wf.values[graph->seed_field()] = {static_cast<uint32_t>(val.bits), 0u, 0u, 0u};
                    } else if (fop == FieldOp::MarvinSeed) {
                        auto& wf = state_.arrays->framework().wide_fields(image, graph->marvin_type());
                        wf.values[graph->marvin_seed_field()] = {
                            static_cast<uint32_t>(val.bits & 0xffffffffu),
                            static_cast<uint32_t>(val.bits >> 32), 0u, 0u
                        };
                    } else {
                        site.error(3, "unsupported HashCode stsfld");
                    }
                    break;
                }
                case 0x73: { // newobj NotSupportedException(string)
                    const Slot msg = pop();
                    if (msg.tag != SlotTag::StrVal) site.error(3, "invalid HashCode exception message");
                    const uint32_t id = exception_id("System.NotSupportedException", site);
                    auto& error = exception_types_.at(id - 1);
                    error.arity = 1;
                    error.original = static_cast<uint32_t>(msg.bits);
                    error.message = exception_text(strings_, error.reason, error.original, 0);
                    push({id, SlotTag::ExceptionVal});
                    break;
                }
                case 0x7a: { // throw
                    const Slot ex = pop();
                    if (ex.tag != SlotTag::ExceptionVal || !ex.bits) site.error(3, "invalid HashCode throw");
                    const uint32_t id = static_cast<uint32_t>(ex.bits);
#ifdef NOVACLR_BCL_AUDIT
                    const auto* sha = image.sha256.data();
                    priority_linked(sha, fn.method->token, ins.il, 0u, sha, fn.method->token,
                                    fn.method->type.c_str(), fn.method->name.c_str(), "throw");
#endif
                    ir::Error failure{6, fn.method->token, ins.il, exception_types_.at(id - 1).reason, &image};
                    failure.caller_image = plan_.image;
                    failure.caller_token = frame.function->method->token;
                    failure.caller_il = entry.il;
                    throw Raised{failure, id};
                }
                case 0x6f: { // constrained. !!k / !0 callvirt Object::GetHashCode
                    const Slot recv_addr = pop();
                    if (recv_addr.tag != SlotTag::FrameAddr || gen_idx >= active_spec_count)
                        site.error(3, "invalid HashCode constrained callvirt receiver");
                    const Slot gslot = cell_arena.at(static_cast<size_t>(recv_addr.bits));
                    if (gslot.tag != SlotTag::GenVal) site.error(3, "expected generic value at constrained receiver");
                    const auto& item = gen_items.at(gslot.aux);
                    push(dispatch_constrained(item.spec, item.val, ins));
                    break;
                }
                case 0x28: { // call
                    const auto* callee_body = graph->method_or_null(target_tok);
                    if (!callee_body) site.error(5, "unavailable HashCode CoreLib call branch");
                    std::vector<Slot> call_args(callee_body->param_count);
                    for (size_t i = callee_body->param_count; i > 0; --i) {
                        call_args[i - 1] = pop();
                    }
                    if (callee_body->kind == LinkedHashCode::CoreKind::IL) {
                        Slot res = call_core_il(target_tok, ins, ins.operand, call_args, nullptr, 0);
                        if (callee_body->has_return) push(res);
                    } else if (callee_body->kind == LinkedHashCode::CoreKind::Service) {
#ifdef NOVACLR_BCL_AUDIT
                        const auto& cm = *callee_body->fn.method;
                        const auto* sha = image.sha256.data();
                        priority_linked(sha, fn.method->token, ins.il, ins.operand, sha,
                                        cm.token, cm.type.c_str(), cm.name.c_str(), "service");
#endif
                        Slot res{};
                        switch (svc_op) {
                        case ServiceOp::BCryptGenRandom: {
                            const uint32_t count = static_cast<uint32_t>(call_args[2].bits);
                            if (call_args[0].bits != 0 || call_args[1].tag != SlotTag::FrameAddr ||
                                (count != 4 && count != 8) || call_args[3].bits != 2)
                                site.error(3, "invalid BCryptGenRandom arguments");
                            try {
                                std::random_device rd;
                                if (count == 4) {
                                    const uint32_t r = rd();
                                    cell_arena.at(static_cast<size_t>(call_args[1].bits)) = {r, SlotTag::I32};
                                } else {
                                    const uint64_t r = static_cast<uint64_t>(rd()) |
                                                       (static_cast<uint64_t>(rd()) << 32);
                                    cell_arena.at(static_cast<size_t>(call_args[1].bits)) = {r, SlotTag::I64};
                                }
                            } catch (const std::exception&) {
                                site.error(5, "HashCode entropy source unavailable");
                            }
                            res = {0u, SlotTag::I32};
                            break;
                        }
                        case ServiceOp::ResourceString: {
                            if (call_args[0].tag != SlotTag::StrVal) site.error(3, "invalid SR key");
                            const uint32_t sid = linked_resource_id(graph->core(), image,
                                                                    static_cast<uint32_t>(call_args[0].bits), site);
                            res = {sid, SlotTag::StrVal};
                            break;
                        }
                        case ServiceOp::UnsafeAddI4: {
                            if (call_args[0].tag != SlotTag::BytePtr) site.error(3, "invalid Unsafe.Add pointer");
                            const auto& buf = byte_bufs.at(call_args[0].aux);
                            const int64_t next = static_cast<int64_t>(call_args[0].bits) +
                                                 static_cast<int64_t>(static_cast<int32_t>(call_args[1].bits));
                            if (next < 0 || static_cast<uint64_t>(next) > buf.size())
                                site.error(3, "Unsafe.Add out of bounds");
                            res = {static_cast<uint64_t>(next), SlotTag::BytePtr, call_args[0].aux};
                            break;
                        }
                        case ServiceOp::UnsafeAddByteOffsetI: {
                            if (call_args[0].tag != SlotTag::BytePtr) site.error(3, "invalid Unsafe.AddByteOffset(nint)");
                            const auto& buf = byte_bufs.at(call_args[0].aux);
                            const int64_t delta = static_cast<int64_t>(call_args[1].bits);
                            const int64_t next = static_cast<int64_t>(call_args[0].bits) + delta;
                            if (next < 0 || static_cast<uint64_t>(next) > buf.size())
                                site.error(3, "Unsafe.AddByteOffset out of bounds");
                            res = {static_cast<uint64_t>(next), SlotTag::BytePtr, call_args[0].aux};
                            break;
                        }
                        case ServiceOp::UnsafeAddByteOffsetU: {
                            if (call_args[0].tag != SlotTag::BytePtr) site.error(3, "invalid Unsafe.AddByteOffset(nuint)");
                            const auto& buf = byte_bufs.at(call_args[0].aux);
                            const uint64_t delta = call_args[1].bits;
                            if (delta > buf.size() || call_args[0].bits > buf.size() - delta)
                                site.error(3, "Unsafe.AddByteOffset(nuint) out of bounds");
                            res = {call_args[0].bits + delta, SlotTag::BytePtr, call_args[0].aux};
                            break;
                        }
                        case ServiceOp::UnsafeByteOffset: {
                            if (call_args[0].tag != SlotTag::BytePtr || call_args[1].tag != SlotTag::BytePtr ||
                                call_args[0].aux != call_args[1].aux)
                                site.error(3, "invalid Unsafe.ByteOffset pointers");
                            const int64_t diff = static_cast<int64_t>(call_args[1].bits) -
                                                 static_cast<int64_t>(call_args[0].bits);
                            res = {static_cast<uint64_t>(diff), SlotTag::I64};
                            break;
                        }
                        case ServiceOp::UnsafeSubtractI: {
                            if (call_args[0].tag != SlotTag::BytePtr) site.error(3, "invalid Unsafe.Subtract pointer");
                            const auto& buf = byte_bufs.at(call_args[0].aux);
                            const int64_t delta = static_cast<int64_t>(call_args[1].bits);
                            const int64_t next = static_cast<int64_t>(call_args[0].bits) - delta;
                            if (next < 0 || static_cast<uint64_t>(next) > buf.size())
                                site.error(3, "Unsafe.Subtract out of bounds");
                            res = {static_cast<uint64_t>(next), SlotTag::BytePtr, call_args[0].aux};
                            break;
                        }
                        case ServiceOp::UnsafeReadUnalignedI4:
                        case ServiceOp::UnsafeReadUnalignedU4: {
                            if (call_args[0].tag != SlotTag::BytePtr) site.error(3, "invalid Unsafe.ReadUnaligned<i4/u4>");
                            const auto& buf = byte_bufs.at(call_args[0].aux);
                            if (call_args[0].bits > buf.size() || buf.size() - call_args[0].bits < 4u)
                                site.error(3, "Unsafe.ReadUnaligned<u4> out of bounds");
                            const size_t off = static_cast<size_t>(call_args[0].bits);
                            const uint32_t v = static_cast<uint32_t>(buf[off]) |
                                               (static_cast<uint32_t>(buf[off + 1]) << 8) |
                                               (static_cast<uint32_t>(buf[off + 2]) << 16) |
                                               (static_cast<uint32_t>(buf[off + 3]) << 24);
                            res = {v, SlotTag::I32};
                            break;
                        }
                        case ServiceOp::UnsafeReadUnalignedU2: {
                            if (call_args[0].tag != SlotTag::BytePtr) site.error(3, "invalid Unsafe.ReadUnaligned<u2>");
                            const auto& buf = byte_bufs.at(call_args[0].aux);
                            if (call_args[0].bits > buf.size() || buf.size() - call_args[0].bits < 2u)
                                site.error(3, "Unsafe.ReadUnaligned<u2> out of bounds");
                            const size_t off = static_cast<size_t>(call_args[0].bits);
                            const uint32_t v = static_cast<uint32_t>(buf[off]) |
                                               (static_cast<uint32_t>(buf[off + 1]) << 8);
                            res = {v, SlotTag::I32};
                            break;
                        }
                        case ServiceOp::UnsafeIsAddressLessThan: {
                            if (call_args[0].tag != SlotTag::BytePtr || call_args[1].tag != SlotTag::BytePtr ||
                                call_args[0].aux != call_args[1].aux)
                                site.error(3, "invalid Unsafe.IsAddressLessThan pointers");
                            res = {call_args[0].bits < call_args[1].bits ? 1u : 0u, SlotTag::I32};
                            break;
                        }
                        case ServiceOp::UnsafeAs: {
                            res = call_args[0];
                            break;
                        }
                        case ServiceOp::UnsafeBitCastF32ToU32: {
                            res = {static_cast<uint32_t>(call_args[0].bits), SlotTag::I32};
                            break;
                        }
                        case ServiceOp::UnsafeBitCastF64ToU64: {
                            res = {call_args[0].bits, SlotTag::I64};
                            break;
                        }
                        case ServiceOp::RuntimeHelpersGetHashCode: {
                            if (call_args[0].tag != SlotTag::ObjVal) site.error(3, "invalid RuntimeHelpers.GetHashCode arg");
                            res = {hash_code_identity(gen_items.at(call_args[0].aux).val), SlotTag::I32};
                            break;
                        }
                        case ServiceOp::RuntimeHelpersGetRawData: {
                            if (call_args[0].tag != SlotTag::EnumVal) site.error(3, "invalid RuntimeHelpers.GetRawData arg");
                            res = {call_args[0].bits, SlotTag::EnumRawRef, call_args[0].aux};
                            break;
                        }
                        case ServiceOp::EnumGetCorElementType: {
                            if (call_args[0].tag != SlotTag::EnumVal) site.error(3, "invalid Enum.InternalGetCorElementType");
                            res = {call_args[0].aux, SlotTag::I32};
                            break;
                        }
                        default:
                            site.error(3, "unknown HashCode CoreLib service");
                        }
                        if (callee_body->has_return) push(res);
                    } else {
                        site.error(3, "unexpected HashCode CoreLib method kind");
                    }
                    break;
                }
                default:
                    site.error(3, "unexpected opcode in HashCode CoreLib IL");
                }
                if (!jumped) ++pc;
            }
            site.error(3, "HashCode CoreLib IL fallthrough");
        };

        // Build entry IL arguments matching the CoreLib method signature.
        std::vector<Slot> entry_args;
        switch (graph->op()) {
        case Op::Add:
            entry_args.push_back({0u, SlotTag::HashThis});
            entry_args.push_back({0u, SlotTag::GenVal, 0u});
            break;
        case Op::AddBytes:
            entry_args.push_back({0u, SlotTag::HashThis});
            entry_args.push_back({static_cast<uint64_t>(byte_bufs[0].size()), SlotTag::SpanVal, 0u});
            break;
        case Op::ToHashCode:
        case Op::GetHashCode:
            entry_args.push_back({0u, SlotTag::HashThis});
            break;
        case Op::Equals:
            entry_args.push_back({0u, SlotTag::HashThis});
            entry_args.push_back({0u, SlotTag::I32});
            break;
        case Op::Combine:
            for (size_t i = 0; i < args.size(); ++i) {
                entry_args.push_back({0u, SlotTag::GenVal, static_cast<uint32_t>(i)});
            }
            break;
        }

        const auto& specs = graph->arg_specs();
#ifdef NOVACLR_BCL_AUDIT
        Instruction audit_entry = entry;
        audit_entry.operand = bound.method;
        const auto& root_method = *graph->method(graph->entry_token()).fn.method;
        linked_event(frame, audit_entry, image, root_method, "enter");
        try {
#endif
            const Slot result = run_il(run_il, graph->entry_token(), entry_args,
                                       specs.empty() ? nullptr : specs.data(), specs.size(), 0);
            if (graph->op() == Op::Add || graph->op() == Op::AddBytes) {
                // Copy-on-mutate: store updated HashCodeState into a fresh pool slot.
                slot(receiver, site) = hash_code_store(hc_state, site);
            } else if (bound.signature.result != Type{}) {
                frame.stack.push_back(Value::number(static_cast<int32_t>(result.bits)));
            }
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            linked_event(frame, audit_entry, image, root_method, "unwind");
            throw;
        }
        linked_event(frame, audit_entry, image, root_method, "return");
#endif
    }
