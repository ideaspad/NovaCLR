// Executed inside Execution (src/vm/typed/execute.cpp).
// Runs verified original .NET 10.0.14 System.Private.CoreLib IL for
// System.Lazy<T>, System.Lazy<int, int>, and System.LazyHelper.

struct LazyHelperSlot {
    int32_t state = 0;
    uint32_t dispatch_id = 0;
    uint32_t lock_object = 0; // real Storage gc::Ref for Monitor.Enter/Exit
};

struct LazyInstanceSlot {
    uint32_t wrapper = 0;       // real Storage gc::Ref (lazy_wrapper_tag) with ref slot 0 -> _value
    uint32_t payload_token = 0; // LazyRef Type::token
    uint32_t state_helper = 0;  // 1-based index into lazy_helpers_ (0 == null == value created)
    uint32_t factory = 0;       // DelegatePool ID (0 == null)
    Value value{};              // Created T value
    int32_t metadata = 0;       // _metadata for Lazy<int, int>
};

enum class LazyValKind : uint8_t {
    Normal,
    Helper,
    StateAddr,
    BoolAddr,
    PayloadAddr,
    DispatchStateAddr,
    SpinAddr
};

struct LazyVal {
    LazyValKind kind = LazyValKind::Normal;
    Value value{};
    uint32_t aux = 0;      // helper_id, lazy_id (StateAddr), local_index (BoolAddr/PayloadAddr), or dispatch_id
    uint32_t* u32_ptr = nullptr;
    Value* value_ptr = nullptr;
};

struct LazyActiveFrame {
    const std::vector<LazyVal>* args = nullptr;
    const std::vector<LazyVal>* locals = nullptr;
    const std::vector<LazyVal>* stack = nullptr;
    uint32_t receiver_lazy = 0;
};

std::vector<LazyHelperSlot> lazy_helpers_;
std::vector<LazyInstanceSlot> lazy_instances_;
std::map<const Image*, std::array<uint32_t, 5>> lazy_helper_statics_;
std::vector<LazyActiveFrame*> lazy_frames_;

uint32_t allocate_lazy_helper(Location site) {
    if (lazy_helpers_.size() >= 65536u) site.error(7, "lazy helper limit");
    LazyHelperSlot slot;
    slot.lock_object = storage_.object(0);
    lazy_helpers_.push_back(slot);
    return static_cast<uint32_t>(lazy_helpers_.size());
}

uint32_t allocate_lazy_instance(uint32_t payload_token, Location site) {
    if (lazy_instances_.size() >= 65536u) site.error(7, "lazy instance limit");
    const uint32_t id = static_cast<uint32_t>(lazy_instances_.size()) + 1u;
    LazyInstanceSlot slot;
    slot.payload_token = payload_token;
    slot.wrapper = storage_.create_lazy_wrapper(id);
    lazy_instances_.push_back(slot);
    return id;
}

uint32_t lazy_wrapper_of(uint32_t lazy_id, Location site) const {
    if (!lazy_id) return 0;
    if (lazy_id > lazy_instances_.size()) site.error(3, "invalid lazy handle");
    return lazy_instances_[lazy_id - 1u].wrapper;
}

uint32_t lazy_token_of(uint32_t lazy_id, Location site) const {
    if (!lazy_id || lazy_id > lazy_instances_.size()) site.error(3, "invalid lazy handle");
    return lazy_instances_[lazy_id - 1u].payload_token;
}

void lazy_sync_value_ref(LazyInstanceSlot& slot) {
    if (!slot.wrapper) return;
    if (slot.value.kind == Kind::Object || slot.value.kind == Kind::Array || slot.value.kind == Kind::ObjectArray) {
        storage_.set_lazy_value_ref(slot.wrapper, slot.value.bits);
    } else if (slot.value.kind == Kind::String && slot.value.bits && !heap_.string_roots.empty()) {
        storage_.set_lazy_value_ref(slot.wrapper, heap_.string_roots.identity(slot.value.bits));
    } else {
        storage_.set_lazy_value_ref(slot.wrapper, 0);
    }
}

void lazy_sync_state_ref(LazyInstanceSlot& slot) {
    if (!slot.wrapper) return;
    const uint32_t lock_ref = (slot.state_helper && slot.state_helper <= lazy_helpers_.size())
        ? lazy_helpers_[slot.state_helper - 1u].lock_object : 0u;
    storage_.set_lazy_state_ref(slot.wrapper, lock_ref);
}

void lazy_append_roots(std::vector<gc::Ref>& roots, std::vector<DelegateDependency>& subscriptions,
                       std::set<uint32_t>& value_owners, std::set<uint32_t>& value_delegates,
                       const std::function<void(const Value&)>& add,
                       const std::function<void(uint32_t)>& retain_error) {
    // Keep LazyHelper static singleton lock objects alive for the invocation.
    for (const auto& [img, statics] : lazy_helper_statics_) {
        (void)img;
        for (uint32_t hid : statics) {
            if (hid && hid <= lazy_helpers_.size() && lazy_helpers_[hid - 1u].lock_object)
                roots.push_back(lazy_helpers_[hid - 1u].lock_object);
        }
    }
    // Trace active Lazy IL frames (keeps local factory delegate, receiver, value, and lock object alive across callbacks).
    for (const auto* active : lazy_frames_) {
        if (active->receiver_lazy && active->receiver_lazy <= lazy_instances_.size()) {
            roots.push_back(lazy_instances_[active->receiver_lazy - 1u].wrapper);
        }
        auto trace_vec = [&](const std::vector<LazyVal>* vec) {
            if (!vec) return;
            for (const auto& item : *vec) {
                if (item.kind == LazyValKind::Helper) {
                    if (item.aux && item.aux <= lazy_helpers_.size()) {
                        const auto& h = lazy_helpers_[item.aux - 1u];
                        if (h.lock_object) roots.push_back(h.lock_object);
                        if (h.dispatch_id && h.dispatch_id <= exception_dispatch_.size())
                            retain_error(exception_dispatch_[h.dispatch_id - 1u].id);
                    }
                } else if (item.kind == LazyValKind::StateAddr) {
                    if (item.aux && item.aux <= lazy_instances_.size())
                        roots.push_back(lazy_instances_[item.aux - 1u].wrapper);
                } else if (item.kind == LazyValKind::Normal) {
                    add(item.value);
                }
            }
        };
        trace_vec(active->args);
        trace_vec(active->locals);
        trace_vec(active->stack);
    }
    // For every currently-live LazyInstance, wire conditional GC dependencies from its
    // real Storage wrapper object so _factory and _value are rooted IF AND ONLY IF the Lazy
    // instance itself is reachable (and released immediately when CoreLib nulls _factory!).
    for (auto& slot : lazy_instances_) {
        if (!slot.wrapper || !storage_.alive(slot.wrapper)) continue;
        if (slot.factory) {
            subscriptions.push_back({slot.wrapper, slot.factory});
        }
        if (slot.value.kind == Kind::String && slot.value.bits && !heap_.string_roots.empty()) {
            storage_.set_lazy_value_ref(slot.wrapper, heap_.string_roots.identity(slot.value.bits));
        } else if (slot.value.kind == Kind::Struct && slot.value.bits) {
            value_owners.insert(values_.root_owner(slot.value.bits));
        } else if (slot.value.kind == Kind::Delegate && slot.value.bits) {
            subscriptions.push_back({slot.wrapper, slot.value.bits});
        }
        if (slot.state_helper && slot.state_helper <= lazy_helpers_.size()) {
            const auto& h = lazy_helpers_[slot.state_helper - 1u];
            if (h.dispatch_id && h.dispatch_id <= exception_dispatch_.size()) {
                retain_error(exception_dispatch_[h.dispatch_id - 1u].id);
            }
        }
    }
    (void)value_delegates;
}

Value lazy_default_value(const LinkedLazy& graph, Location site) {
    const auto pt = graph.payload_type();
    switch (pt.kind) {
    case Kind::I32: return Value::number(0);
    case Kind::I64: return Value::from({Kind::I64, 0});
    case Kind::F32: return Value::from({Kind::F32, 0});
    case Kind::F64: return Value::from({Kind::F64, 0});
    case Kind::String: return {0, Kind::String};
    case Kind::Object: return {0, Kind::Object};
    case Kind::Struct: return {values_.create(pt.token), Kind::Struct};
    default: site.error(5, "unsupported Lazy<T> default payload");
    }
}

std::u16string lazy_ascii_u16(std::string_view s) {
    return std::u16string(s.begin(), s.end());
}

Value lazy_make_exception(const char* reason, uint32_t message_str, uint32_t param_str,
                          uint32_t arity, Location site) {
    const auto id = exception_id(reason, site);
    auto& rec = exception_types_.at(id - 1u);
    rec.arity = arity;
    rec.original = message_str;
    rec.parameter = param_str;
    rec.message = exception_text(strings_, rec.reason, message_str, param_str);
    return {id, Kind::Exception};
}

uint32_t lazy_capture_dispatch(uint32_t ex_id, Location site) {
    auto& source = exception_types_.at(ex_id - 1u);
    const auto saved = exception_stack(source.trace, source.trace_frames, true, source.dispatch_depth);
    const auto* origin = source.trace_origin();
    if (exception_dispatch_.size() >= 65536u) site.error(7, "exception dispatch limit");
    const auto cost = source.trace_frames.size() + source.dispatch_boundaries.size();
    if (cost > trace_budget_) site.error(7, "trace frame limit");
    trace_budget_ -= static_cast<uint32_t>(cost);
    exception_dispatch_.push_back({ex_id, saved, source.remote_trace, origin,
                                   source.trace_frames, source.trace_offsets, source.dispatch_boundaries});
    return static_cast<uint32_t>(exception_dispatch_.size());
}

Value lazy_format_payload(const LinkedLazy& graph, const Method& caller_method, const Instruction& ins,
                          Value val, Location site, const Method* obj_tostring) {
    const uint32_t tok = graph.payload_token();
    const auto& image = graph.image();
    auto emit_obj_service = [&]() {
#ifdef NOVACLR_BCL_AUDIT
        if (obj_tostring) {
            const auto* sha = image.sha256.data();
            priority_linked(sha, caller_method.token, ins.il + 6u, ins.operand, sha, obj_tostring->token,
                            obj_tostring->type.c_str(), obj_tostring->name.c_str(), "service");
        }
#else
        (void)obj_tostring;
#endif
    };

    if (tok == 8u || tok == lazy_metadata_int) {
        emit_obj_service();
        return {integer_text(strings_, val.bits), Kind::String};
    }
    if (tok == 2u) {
        emit_obj_service();
        return {strings_.create(val.bits ? u"True" : u"False"), Kind::String};
    }
    if (tok == 3u) {
        emit_obj_service();
        return {strings_.create(std::u16string(1, static_cast<char16_t>(val.bits & 0xffffu))), Kind::String};
    }
    if (tok == 4u) {
        emit_obj_service();
        return {strings_.create(lazy_ascii_u16(std::to_string(static_cast<int32_t>(static_cast<int8_t>(val.bits))))), Kind::String};
    }
    if (tok == 5u) {
        emit_obj_service();
        return {strings_.create(lazy_ascii_u16(std::to_string(static_cast<uint32_t>(val.bits & 0xffu)))), Kind::String};
    }
    if (tok == 6u) {
        emit_obj_service();
        return {strings_.create(lazy_ascii_u16(std::to_string(static_cast<int32_t>(static_cast<int16_t>(val.bits))))), Kind::String};
    }
    if (tok == 7u) {
        emit_obj_service();
        return {strings_.create(lazy_ascii_u16(std::to_string(static_cast<uint32_t>(val.bits & 0xffffu)))), Kind::String};
    }
    if (tok == 9u) {
        emit_obj_service();
        return {strings_.create(lazy_ascii_u16(std::to_string(static_cast<uint32_t>(val.bits)))), Kind::String};
    }
    if (tok == 10u) {
        emit_obj_service();
        return {strings_.create(lazy_ascii_u16(std::to_string(static_cast<int64_t>(val.numeric().bits)))), Kind::String};
    }
    if (tok == 11u) {
        emit_obj_service();
        return {strings_.create(lazy_ascii_u16(std::to_string(static_cast<uint64_t>(val.numeric().bits)))), Kind::String};
    }
    if (tok == 12u) {
        emit_obj_service();
        float f = 0.0f;
        const uint32_t raw = static_cast<uint32_t>(val.numeric().bits);
        std::memcpy(&f, &raw, sizeof(f));
        return {strings_.create(lazy_ascii_u16(std::to_string(f))), Kind::String};
    }
    if (tok == 13u) {
        emit_obj_service();
        double d = 0.0;
        const uint64_t raw = val.numeric().bits;
        std::memcpy(&d, &raw, sizeof(d));
        return {strings_.create(lazy_ascii_u16(std::to_string(d))), Kind::String};
    }
    if (tok == 14u) {
        if (!val.bits) {
            const auto ex = exception_id("System.NullReferenceException", site);
            throw Raised{{6, caller_method.token, ins.il + 6u, "System.NullReferenceException", &image}, ex};
        }
        emit_obj_service();
        return {val.bits, Kind::String};
    }
    if ((tok >> 24) == 2u && graph.payload_is_value_type()) {
        const auto ov = graph.tostring_overrides().find(tok);
        if (ov != graph.tostring_overrides().end()) {
            Instruction callsite = ins;
            callsite.il += 6u;
            const SequenceServiceSite origin{&image, &caller_method, &callsite};
            const uint32_t copy = values_.clone(val.bits);
            const auto res = sequence_callback(ov->second, {{copy, Kind::StructAddress}}, site, &origin);
            return res;
        }
        const auto tn = graph.type_names().find(tok);
        if (tn != graph.type_names().end()) {
            emit_obj_service();
            return {strings_.create(lazy_ascii_u16(tn->second)), Kind::String};
        }
        site.error(5, "missing Lazy<struct> type name");
    }
    if ((tok >> 24) == 2u || tok == 28u) {
        if (!val.bits) {
            const auto ex = exception_id("System.NullReferenceException", site);
            throw Raised{{6, caller_method.token, ins.il + 6u, "System.NullReferenceException", &image}, ex};
        }
        if (val.kind == Kind::String) { emit_obj_service(); return {val.bits, Kind::String}; }
        if (val.kind == Kind::Object) {
            const uint32_t rt = storage_.type(val.bits);
            if (!rt) { emit_obj_service(); return {strings_.create(u"System.Object"), Kind::String}; }
            if (storage_.boxed(val.bits, Kind::I32)) {
                emit_obj_service();
                return {integer_text(strings_, static_cast<uint32_t>(storage_.unbox(val.bits, Kind::I32))), Kind::String};
            }
            if (storage_.boxed(val.bits, Kind::Boolean)) {
                emit_obj_service();
                return {strings_.create(storage_.unbox(val.bits, Kind::Boolean) ? u"True" : u"False"), Kind::String};
            }
            const auto ov = graph.tostring_overrides().find(rt);
            if (ov != graph.tostring_overrides().end()) {
                Instruction callsite = ins;
                callsite.il += 6u;
                const SequenceServiceSite origin{&image, &caller_method, &callsite};
                return sequence_callback(ov->second, {val}, site, &origin);
            }
            const auto tn = graph.type_names().find(rt);
            if (tn != graph.type_names().end()) {
                emit_obj_service();
                return {strings_.create(lazy_ascii_u16(tn->second)), Kind::String};
            }
        }
    }
    site.error(5, "unsupported Lazy<T>.ToString payload");
}

LazyVal run_lazy_body(const LinkedLazy& graph, uint32_t body_index, std::vector<LazyVal> args,
                      Frame& caller_frame, const Instruction& root_entry, Location site) {
    using Op = LinkedLazy::Op;
    using LK = LinkedLazy::LocalKind;

    if (frames_.size() + lazy_frames_.size() >= depth_) site.error(7, "lazy call depth");
    const auto& body = graph.body(body_index);
    const auto& fn = body.fn;
    const auto& image = graph.image();
#ifdef NOVACLR_BCL_AUDIT
    const auto* sha = image.sha256.data();
#endif

    std::vector<LazyVal> locals(body.locals.size());
    for (size_t i = 0; i < body.locals.size(); ++i) {
        switch (body.locals[i]) {
        case LK::Int: locals[i] = {LazyValKind::Normal, Value::number(0)}; break;
        case LK::Helper: locals[i] = {LazyValKind::Helper, {}, 0}; break;
        case LK::Factory: locals[i] = {LazyValKind::Normal, {0, Kind::Delegate}}; break;
        case LK::Payload: locals[i] = {LazyValKind::Normal, lazy_default_value(graph, site)}; break;
        case LK::Exception: locals[i] = {LazyValKind::Normal, {0, Kind::Exception}}; break;
        case LK::Dispatch: locals[i] = {LazyValKind::Normal, {0, Kind::ExceptionDispatch}}; break;
        case LK::Object: locals[i] = {LazyValKind::Normal, {0, Kind::Null}}; break;
        case LK::String: locals[i] = {LazyValKind::Normal, {0, Kind::String}}; break;
        case LK::SpinWait: locals[i] = {LazyValKind::Normal, Value::number(0)}; break;
        default: locals[i] = {LazyValKind::Normal, {0, Kind::Null}}; break;
        }
    }

    std::vector<LazyVal> stack;
    stack.reserve(8);
    LazyActiveFrame active_frame;
    active_frame.args = &args;
    active_frame.locals = &locals;
    active_frame.stack = &stack;
    if (!args.empty() && args[0].kind == LazyValKind::Normal && args[0].value.kind == Kind::LazyRef)
        active_frame.receiver_lazy = args[0].value.bits;

    struct FrameGuard {
        std::vector<LazyActiveFrame*>& vec;
        ~FrameGuard() { vec.pop_back(); }
    };
    lazy_frames_.push_back(&active_frame);
    FrameGuard guard{lazy_frames_};

    auto ensure_helper_cctor = [&](const Instruction& ins) {
        if (lazy_helper_statics_.count(&image)) return;
        lazy_helper_statics_.emplace(&image, std::array<uint32_t, 5>{0, 0, 0, 0, 0});
        const auto cctor_idx = graph.helper_cctor_index();
#ifdef NOVACLR_BCL_AUDIT
        const auto& cctor_m = *graph.body(cctor_idx).fn.method;
        priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, cctor_m.token,
                        cctor_m.type.c_str(), cctor_m.name.c_str(), "enter");
        try {
#else
        (void)ins;
#endif
            (void)run_lazy_body(graph, cctor_idx, {}, caller_frame, root_entry, site);
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, cctor_m.token,
                            cctor_m.type.c_str(), cctor_m.name.c_str(), "unwind");
            throw;
        }
        priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, cctor_m.token,
                        cctor_m.type.c_str(), cctor_m.name.c_str(), "return");
#endif
    };

    auto pop = [&]() -> LazyVal {
        if (stack.empty()) site.error(3, "lazy interpreter stack underflow");
        auto v = stack.back();
        stack.pop_back();
        return v;
    };

    auto is_truthy = [&](const LazyVal& v) -> bool {
        if (v.kind == LazyValKind::Helper) return v.aux != 0;
        if (v.value.kind == Kind::I64) return v.value.numeric().bits != 0;
        return v.value.bits != 0;
    };

    auto vals_equal = [&](const LazyVal& a, const LazyVal& b) -> bool {
        if (a.kind == LazyValKind::Helper || b.kind == LazyValKind::Helper) {
            const uint32_t av = a.kind == LazyValKind::Helper ? a.aux : a.value.bits;
            const uint32_t bv = b.kind == LazyValKind::Helper ? b.aux : b.value.bits;
            return av == bv;
        }
        return a.value.bits == b.value.bits;
    };

    auto invoke_core = [&](uint32_t callee_idx, const Instruction& ins, std::vector<LazyVal> call_args) -> LazyVal {
#ifdef NOVACLR_BCL_AUDIT
        const auto& callee_m = *graph.body(callee_idx).fn.method;
        priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, callee_m.token,
                        callee_m.type.c_str(), callee_m.name.c_str(), "enter");
        try {
#else
        (void)ins;
#endif
            auto r = run_lazy_body(graph, callee_idx, std::move(call_args), caller_frame, root_entry, site);
#ifdef NOVACLR_BCL_AUDIT
            priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, callee_m.token,
                            callee_m.type.c_str(), callee_m.name.c_str(), "return");
#endif
            return r;
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, callee_m.token,
                            callee_m.type.c_str(), callee_m.name.c_str(), "unwind");
            throw;
        }
#endif
    };

    auto emit_service = [&](const Instruction& ins, const Method* svc) {
#ifdef NOVACLR_BCL_AUDIT
        if (svc) {
            priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, svc->token,
                            svc->type.c_str(), svc->name.c_str(), "service");
        }
#else
        (void)ins;
        (void)svc;
#endif
    };

    std::optional<Raised> caught_fault;
    std::optional<Raised> pending_fault;
    uint32_t pending_leave = UINT32_MAX;

    for (size_t pc = 0; pc < fn.code.size();) {
        const size_t cur_pc = pc;
        const auto& ins = fn.code[pc];
        const auto& edge = body.edges[pc];
        ++pc;

        if (!remaining_) throw ir::Error{7, fn.method->token, ins.il, "instruction limit", &image};
        --remaining_;

        try {
            switch (ins.op) {
            case 0x00: break;
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0xfe09:
                stack.push_back(args.at(ins.operand));
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0xfe0c:
                stack.push_back(locals.at(ins.operand));
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0xfe0e:
                locals.at(ins.operand) = pop();
                break;
            case 0x12: case 0xfe0d: {
                const auto lk = body.locals.at(ins.operand);
                if (lk == LK::Int) {
                    LazyVal addr;
                    addr.kind = LazyValKind::BoolAddr;
                    addr.aux = ins.operand;
                    addr.u32_ptr = &locals[ins.operand].value.bits;
                    stack.push_back(addr);
                } else if (lk == LK::Payload) {
                    LazyVal addr;
                    addr.kind = LazyValKind::PayloadAddr;
                    addr.aux = ins.operand;
                    addr.value_ptr = &locals[ins.operand].value;
                    stack.push_back(addr);
                } else {
                    LazyVal addr;
                    addr.kind = LazyValKind::SpinAddr;
                    addr.aux = ins.operand;
                    stack.push_back(addr);
                }
                break;
            }
            case 0x14:
                stack.push_back({LazyValKind::Normal, {0, Kind::Null}});
                break;
            case 0x15: stack.push_back({LazyValKind::Normal, Value::number(-1)}); break;
            case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
            case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                stack.push_back({LazyValKind::Normal, Value::number(static_cast<int32_t>(ins.op - 0x16u))});
                break;
            case 0x1f: case 0x20:
                stack.push_back({LazyValKind::Normal, Value::number(static_cast<int32_t>(ins.operand))});
                break;
            case 0x25:
                stack.push_back(stack.back());
                break;
            case 0x26:
                (void)pop();
                break;
            case 0x47: { // ldind.u1
                const auto addr = pop();
                if (addr.kind != LazyValKind::BoolAddr || !addr.u32_ptr)
                    site.error(3, "invalid lazy bool address read");
                stack.push_back({LazyValKind::Normal, Value::number((*addr.u32_ptr & 0xffu) ? 1 : 0)});
                break;
            }
            case 0x52: { // stind.i1
                const auto val = pop();
                const auto addr = pop();
                if (addr.kind != LazyValKind::BoolAddr || !addr.u32_ptr)
                    site.error(3, "invalid lazy bool address write");
                *addr.u32_ptr = val.value.bits & 0xffu;
                break;
            }
            case 0xfe01: { // ceq
                const auto b = pop();
                const auto a = pop();
                stack.push_back({LazyValKind::Normal, Value::number(vals_equal(a, b) ? 1 : 0)});
                break;
            }
            case 0xfe03: { // cgt.un
                const auto b = pop();
                const auto a = pop();
                const uint32_t av = a.kind == LazyValKind::Helper ? a.aux : a.value.bits;
                const uint32_t bv = b.kind == LazyValKind::Helper ? b.aux : b.value.bits;
                stack.push_back({LazyValKind::Normal, Value::number(av > bv ? 1 : 0)});
                break;
            }
            case 0x2b: case 0x38:
                pc = ins.target;
                break;
            case 0x2c: case 0x39:
                if (!is_truthy(pop())) pc = ins.target;
                break;
            case 0x2d: case 0x3a:
                if (is_truthy(pop())) pc = ins.target;
                break;
            case 0x2e: case 0x3b: {
                const auto b = pop();
                const auto a = pop();
                if (vals_equal(a, b)) pc = ins.target;
                break;
            }
            case 0x33: case 0x40: {
                const auto b = pop();
                const auto a = pop();
                if (!vals_equal(a, b)) pc = ins.target;
                break;
            }
            case 0x45: {
                const uint32_t selector = pop().value.bits;
                if (selector < ins.targets.size()) pc = ins.targets[selector];
                break;
            }
            case 0x72:
                stack.push_back({LazyValKind::Normal, {strings_.create(graph.user_string(edge.target)), Kind::String}});
                break;
            case 0x7b: { // ldfld
                const auto owner = pop();
                switch (edge.op) {
                case Op::FieldState: {
                    const auto& slot = lazy_instances_.at(owner.value.bits - 1u);
                    stack.push_back({LazyValKind::Helper, {}, slot.state_helper});
                    break;
                }
                case Op::FieldFactory: {
                    const auto& slot = lazy_instances_.at(owner.value.bits - 1u);
                    stack.push_back({LazyValKind::Normal, {slot.factory, slot.factory ? Kind::Delegate : Kind::Null}});
                    break;
                }
                case Op::FieldValue: {
                    const auto& slot = lazy_instances_.at(owner.value.bits - 1u);
                    Value v = slot.value;
                    if (v.kind == Kind::Struct && v.bits) v.bits = values_.clone(v.bits);
                    stack.push_back({LazyValKind::Normal, v});
                    break;
                }
                case Op::FieldMetadata: {
                    const auto& slot = lazy_instances_.at(owner.value.bits - 1u);
                    stack.push_back({LazyValKind::Normal, Value::number(slot.metadata)});
                    break;
                }
                case Op::HelperState: {
                    if (!owner.aux || owner.aux > lazy_helpers_.size()) {
                        const auto ex = exception_id("System.NullReferenceException", site);
                        throw Raised{{6, fn.method->token, ins.il, "System.NullReferenceException", &image}, ex};
                    }
                    stack.push_back({LazyValKind::Normal, Value::number(lazy_helpers_[owner.aux - 1u].state)});
                    break;
                }
                case Op::HelperDispatch: {
                    if (!owner.aux || owner.aux > lazy_helpers_.size()) {
                        const auto ex = exception_id("System.NullReferenceException", site);
                        throw Raised{{6, fn.method->token, ins.il, "System.NullReferenceException", &image}, ex};
                    }
                    const uint32_t did = lazy_helpers_[owner.aux - 1u].dispatch_id;
                    stack.push_back({LazyValKind::Normal, {did, did ? Kind::ExceptionDispatch : Kind::Null}});
                    break;
                }
                case Op::DispatchFieldException: {
                    const uint32_t did = owner.value.bits;
                    if (!did || did > exception_dispatch_.size()) site.error(3, "invalid lazy dispatch handle");
                    stack.push_back({LazyValKind::Normal, {exception_dispatch_[did - 1u].id, Kind::Exception}});
                    break;
                }
                default: site.error(3, "invalid lazy ldfld");
                }
                break;
            }
            case 0x7c: { // ldflda
                const auto owner = pop();
                if (edge.op == Op::FieldState) {
                    stack.push_back({LazyValKind::StateAddr, {}, owner.value.bits});
                } else if (edge.op == Op::DispatchFieldState) {
                    stack.push_back({LazyValKind::DispatchStateAddr, {}, owner.value.bits});
                } else {
                    site.error(3, "invalid lazy ldflda");
                }
                break;
            }
            case 0x7d: { // stfld
                const auto val = pop();
                const auto owner = pop();
                switch (edge.op) {
                case Op::FieldState: {
                    const uint32_t hid = val.kind == LazyValKind::Helper ? val.aux : val.value.bits;
                    auto& slot = lazy_instances_.at(owner.value.bits - 1u);
                    slot.state_helper = hid;
                    lazy_sync_state_ref(slot);
                    break;
                }
                case Op::FieldFactory:
                    lazy_instances_.at(owner.value.bits - 1u).factory = val.value.bits;
                    break;
                case Op::FieldValue: {
                    auto& slot = lazy_instances_.at(owner.value.bits - 1u);
                    Value stored = val.value;
                    if (stored.kind == Kind::Struct && stored.bits) stored.bits = values_.clone(stored.bits);
                    if (graph.storage_tag()) narrow_closed(stored, graph.storage_tag(), site);
                    slot.value = stored;
                    lazy_sync_value_ref(slot);
                    break;
                }
                case Op::FieldMetadata:
                    lazy_instances_.at(owner.value.bits - 1u).metadata = val.value.integer();
                    break;
                case Op::HelperState:
                    lazy_helpers_.at(owner.aux - 1u).state = val.value.integer();
                    break;
                case Op::HelperDispatch:
                    lazy_helpers_.at(owner.aux - 1u).dispatch_id = val.value.bits;
                    break;
                default: site.error(3, "invalid lazy stfld");
                }
                break;
            }
            case 0x7e: { // ldsfld
                ensure_helper_cctor(ins);
                const auto& statics = lazy_helper_statics_.at(&image);
                const size_t idx = static_cast<size_t>(edge.op) - static_cast<size_t>(Op::HelperStaticNoneCtor);
                stack.push_back({LazyValKind::Helper, {}, statics.at(idx)});
                break;
            }
            case 0x80: { // stsfld
                const auto val = pop();
                auto& statics = lazy_helper_statics_.at(&image);
                const size_t idx = static_cast<size_t>(edge.op) - static_cast<size_t>(Op::HelperStaticNoneCtor);
                statics.at(idx) = val.aux;
                break;
            }
            case 0xfe15: { // initobj SpinWait
                const auto addr = pop();
                locals.at(addr.aux) = {LazyValKind::Normal, Value::number(0)};
                break;
            }
            case 0x28: case 0x6f: case 0x73: { // call / callvirt / newobj
                switch (edge.op) {
                case Op::CoreCall: {
                    const auto& callee = graph.body(edge.target).fn;
                    const size_t argc = callee.method->parameter_count + (callee.method->calling_convention & 0x20u ? 1u : 0u);
                    std::vector<LazyVal> call_args(argc);
                    for (size_t i = argc; i-- > 0;) call_args[i] = pop();
                    // Null-check virtual receiver on LazyHelper / ExceptionDispatchInfo calls.
                    if (ins.op == 0x6fu && !call_args.empty()) {
                        const bool is_null = call_args[0].kind == LazyValKind::Helper
                            ? (call_args[0].aux == 0)
                            : (call_args[0].value.bits == 0);
                        if (is_null) {
                            const auto ex = exception_id("System.NullReferenceException", site);
                            throw Raised{{6, fn.method->token, ins.il, "System.NullReferenceException", &image}, ex};
                        }
                    }
                    const auto ret = invoke_core(edge.target, ins, std::move(call_args));
                    // Check if callee returns non-void (check signature return byte after cc + [gen] + paramCount)
                    const auto* sb = image.bytes.data() + callee.method->signature_offset;
                    const size_t ret_off = (sb[0] & 0x10u) ? 3u : 2u;
                    if (sb[ret_off] != 1u) stack.push_back(ret);
                    break;
                }
                case Op::CoreNewHelper: {
                    const auto& callee = graph.body(edge.target).fn;
                    const size_t explicit_argc = callee.method->parameter_count;
                    std::vector<LazyVal> call_args(explicit_argc + 1u);
                    for (size_t i = explicit_argc; i-- > 0;) call_args[i + 1u] = pop();
                    const uint32_t hid = allocate_lazy_helper(site);
                    call_args[0] = {LazyValKind::Helper, {}, hid};
                    (void)invoke_core(edge.target, ins, std::move(call_args));
                    stack.push_back({LazyValKind::Helper, {}, hid});
                    break;
                }
                case Op::ObjectCtor: {
                    (void)pop();
                    emit_service(ins, edge.service);
                    break;
                }
                case Op::SRGetResource: {
                    const auto key_val = pop();
                    emit_service(ins, edge.service);
                    const uint32_t res_id = linked_resource_id(graph.core(), image, key_val.value.bits, site);
                    stack.push_back({LazyValKind::Normal, {res_id, Kind::String}});
                    break;
                }
                case Op::MonitorTryFast: {
                    const auto obj = pop();
                    const uint32_t ref = obj.kind == LazyValKind::Helper
                        ? lazy_helpers_.at(obj.aux - 1u).lock_object : obj.value.bits;
                    emit_service(ins, edge.service);
                    const bool held = acquire_monitor({ref, Kind::Object}, true, site);
                    stack.push_back({LazyValKind::Normal, Value::number(held ? 1 : 0)});
                    break;
                }
                case Op::MonitorExitFast: {
                    const auto obj = pop();
                    const uint32_t ref = obj.kind == LazyValKind::Helper
                        ? lazy_helpers_.at(obj.aux - 1u).lock_object : obj.value.bits;
                    emit_service(ins, edge.service);
                    const bool owned = owns_monitor({ref, Kind::Object});
                    if (owned) release_monitor({ref, Kind::Object}, site);
                    stack.push_back({LazyValKind::Normal, Value::number(owned ? 0 : 4)});
                    break;
                }
                case Op::MonitorThrowLock:
                    emit_service(ins, edge.service);
                    site.error(6, "System.ArgumentException");
                case Op::MonitorEnterSlow:
                    (void)pop();
                    emit_service(ins, edge.service);
                    site.error(5, "contended Monitor.Enter_Slowpath in Lazy<T>");
                case Op::MonitorExitSlow:
                    (void)pop();
                    (void)pop();
                    emit_service(ins, edge.service);
                    site.error(6, "System.Threading.SynchronizationLockException");
                case Op::InterlockedCas: {
                    const auto comparand = pop();
                    const auto replacement = pop();
                    const auto addr = pop();
                    emit_service(ins, edge.service);
                    auto& slot = lazy_instances_.at(addr.aux - 1u);
                    const uint32_t prev = slot.state_helper;
                    const uint32_t cmp = comparand.kind == LazyValKind::Helper ? comparand.aux : comparand.value.bits;
                    const uint32_t rep = replacement.kind == LazyValKind::Helper ? replacement.aux : replacement.value.bits;
                    if (prev == cmp) {
                        slot.state_helper = rep;
                        lazy_sync_state_ref(slot);
                    }
                    stack.push_back({LazyValKind::Helper, {}, prev});
                    break;
                }
                case Op::ActivatorCreate: {
                    emit_service(ins, edge.service);
                    const uint32_t tok = graph.payload_token();
                    if (graph.payload_is_value_type()) {
                        stack.push_back({LazyValKind::Normal, lazy_default_value(graph, site)});
                    } else if (tok == 28u) {
                        stack.push_back({LazyValKind::Normal, {storage_.object(0), Kind::Object}});
                    } else if ((tok >> 24) == 2u && graph.default_ctor()) {
                        const uint32_t obj = storage_.object(tok);
                        const Value created{obj, Kind::Object};
                        CallbackFrame keep_created(callbacks_, created, {});
                        const SequenceServiceSite origin{&image, fn.method, &ins};
                        try {
                            (void)sequence_callback(graph.default_ctor(), {created}, site, &origin);
                        } catch (const Raised& inner) {
                            const auto tie = exception_id("System.Reflection.TargetInvocationException", site);
                            auto& rec = exception_types_.at(tie - 1u);
                            rec.arity = 1u;
                            rec.inner = inner.id;
                            rec.message = exception_text(strings_, rec.reason, 0, 0);
                            ir::Error err{6, fn.method->token, ins.il, rec.reason, &image};
                            err.caller_image = plan_.image;
                            err.caller_token = caller_frame.function->method->token;
                            err.caller_il = root_entry.il;
                            throw Raised{err, tie};
                        }
                        stack.push_back({LazyValKind::Normal, created});
                    } else {
                        const auto ex = exception_id("System.MissingMethodException", site);
                        throw Raised{{6, fn.method->token, ins.il, "System.MissingMethodException", &image}, ex};
                    }
                    break;
                }
                case Op::DispatchCtor: {
                    const auto ex_val = pop();
                    emit_service(ins, edge.service);
                    const uint32_t did = lazy_capture_dispatch(ex_val.value.bits, site);
                    stack.push_back({LazyValKind::Normal, {did, Kind::ExceptionDispatch}});
                    break;
                }
                case Op::DispatchRestore: {
                    const auto state_addr = pop();
                    const auto ex_val = pop();
                    emit_service(ins, edge.service);
                    restore_dispatch(site, state_addr.aux, ex_val.value.bits);
                    break;
                }
                case Op::FactoryInvoke: {
                    const auto fac = pop();
                    const SequenceServiceSite origin{&image, fn.method, &ins};
                    auto produced = invoke_delegate(fac.value, {}, site, &origin);
                    if (graph.storage_tag()) narrow_closed(produced, graph.storage_tag(), site);
                    stack.push_back({LazyValKind::Normal, produced});
                    break;
                }
                case Op::ValueToString: {
                    const auto addr = pop();
                    if (addr.kind != LazyValKind::PayloadAddr || !addr.value_ptr)
                        site.error(3, "invalid lazy ToString payload address");
                    const auto res = lazy_format_payload(graph, *fn.method, ins, *addr.value_ptr, site, edge.service);
                    stack.push_back({LazyValKind::Normal, res});
                    break;
                }
                case Op::NewArgNull: {
                    const auto param = pop();
                    emit_service(ins, edge.service);
                    stack.push_back({LazyValKind::Normal, lazy_make_exception("System.ArgumentNullException", 0, param.value.bits, 1u, site)});
                    break;
                }
                case Op::NewArgOutOfRange: {
                    const auto msg = pop();
                    const auto param = pop();
                    emit_service(ins, edge.service);
                    stack.push_back({LazyValKind::Normal, lazy_make_exception("System.ArgumentOutOfRangeException", msg.value.bits, param.value.bits, 2u, site)});
                    break;
                }
                case Op::NewInvalidOp: {
                    const auto msg = pop();
                    emit_service(ins, edge.service);
                    stack.push_back({LazyValKind::Normal, lazy_make_exception("System.InvalidOperationException", msg.value.bits, 0, 1u, site)});
                    break;
                }
                case Op::NewMissingMember: {
                    const auto msg = pop();
                    emit_service(ins, edge.service);
                    stack.push_back({LazyValKind::Normal, lazy_make_exception("System.MissingMemberException", msg.value.bits, 0, 1u, site)});
                    break;
                }
                case Op::SpinWaitOnce: {
                    const auto addr = pop();
                    emit_service(ins, edge.service);
                    auto& count = locals.at(addr.aux).value.bits;
                    ++count;
                    break;
                }
                default:
                    site.error(3, "invalid lazy call edge");
                }
                break;
            }
            case 0x7a: { // throw
                const auto ex = pop();
                const uint32_t id = ex.value.bits;
                ir::Error err{6, fn.method->token, ins.il, exception_types_.at(id - 1u).reason, &image};
                err.caller_image = plan_.image;
                err.caller_token = caller_frame.function->method->token;
                err.caller_il = root_entry.il;
                throw Raised{err, id};
            }
            case 0xfe1a: { // rethrow
                if (!caught_fault) site.error(3, "lazy rethrow outside catch");
                throw *caught_fault;
            }
            case 0xdd: case 0xde: { // leave / leave.s
                stack.clear();
                caught_fault.reset();
                bool entered_finally = false;
                for (const auto& h : body.handlers) {
                    if (h.is_finally && cur_pc >= h.begin && cur_pc < h.end &&
                        (ins.target < h.begin || ins.target >= h.end)) {
                        pending_leave = ins.target;
                        pending_fault.reset();
                        pc = h.handler;
                        entered_finally = true;
                        break;
                    }
                }
                if (!entered_finally) pc = ins.target;
                break;
            }
            case 0xdc: { // endfinally
                if (pending_fault) {
                    auto f = *pending_fault;
                    pending_fault.reset();
                    throw f;
                }
                if (pending_leave != UINT32_MAX) {
                    pc = pending_leave;
                    pending_leave = UINT32_MAX;
                } else {
                    site.error(3, "unexpected lazy endfinally");
                }
                break;
            }
            case 0x2a: // ret
                return stack.empty() ? LazyVal{LazyValKind::Normal, {0, Kind::Void}} : pop();
            default:
                site.error(3, "invalid lazy opcode");
            }
        } catch (const Raised& fault) {
            bool handled = false;
            for (const auto& h : body.handlers) {
                if (cur_pc < h.begin || cur_pc >= h.end) continue;
                if (h.is_finally) {
                    stack.clear();
                    pending_fault = fault;
                    pending_leave = UINT32_MAX;
                    pc = h.handler;
                    handled = true;
                    break;
                }
                std::string_view actual_reason = fault.error.reason ? std::string_view(fault.error.reason) : std::string_view{};
                if (actual_reason.rfind("System.", 0) == 0) actual_reason.remove_prefix(7);
                if (h.catch_reason == "Exception" || exception_assignable(h.catch_reason, actual_reason)) {
                    stack.clear();
                    caught_fault = fault;
                    stack.push_back({LazyValKind::Normal, {fault.id, Kind::Exception}});
                    pc = h.handler;
                    handled = true;
                    break;
                }
            }
            if (!handled) throw;
        }
    }
    site.error(3, "lazy body fallthrough");
}

void lazy_call(Frame& frame, const Instruction& entry, Location site, const Call& bound,
               Value receiver, const std::vector<Value>& args, const LinkedLazy* graph) {
    if (!graph) site.error(5, "missing CoreLib implementation for Lazy<T>");
    const bool create = entry.op == 0x73u;
    if (create != graph->is_constructor() || args.size() != bound.signature.parameters.size())
        site.error(3, "invalid linked lazy call site");

    CallbackFrame operation(callbacks_, receiver, args);
    std::vector<LazyVal> call_args;
    call_args.reserve(1u + args.size());
    Value lazy_self = receiver;
    if (create) {
        const uint32_t id = allocate_lazy_instance(bound.owner.token, site);
        lazy_self = {id, Kind::LazyRef};
    } else {
        site.nonnull(lazy_self);
        if (lazy_self.kind != Kind::LazyRef || !lazy_self.bits || lazy_self.bits > lazy_instances_.size())
            site.error(3, "invalid Lazy<T> receiver");
        const uint32_t actual_tok = lazy_instances_[lazy_self.bits - 1u].payload_token;
        if (!lazy_ref_accepts(bound.owner, {Kind::LazyRef, actual_tok}))
            site.error(3, "mismatched Lazy<T> receiver type");
    }
    call_args.push_back({LazyValKind::Normal, lazy_self});
    for (const auto& a : args) call_args.push_back({LazyValKind::Normal, load(a)});

#ifdef NOVACLR_BCL_AUDIT
    const auto& entry_m = *graph->body(graph->entry_index()).fn.method;
    Instruction call_ins = entry;
    call_ins.operand = bound.method;
    linked_event(frame, call_ins, graph->image(), entry_m, "enter");
    bool thrown = false;
    try {
#endif
        const auto ret = run_lazy_body(*graph, graph->entry_index(), std::move(call_args), frame, entry, site);
        if (create) {
            frame.stack.push_back(lazy_self);
        } else if (bound.signature.result.kind != Kind::Void) {
            frame.stack.push_back(ret.value);
        }
#ifdef NOVACLR_BCL_AUDIT
    } catch (...) {
        thrown = true;
        linked_event(frame, call_ins, graph->image(), entry_m, "unwind");
        priority_trace(entry_m.type.c_str(), entry_m.name.c_str(),
                       frame.function->method->token, entry.il, 0x20001u, entry_m.token);
        throw;
    }
    if (!thrown) {
        linked_event(frame, call_ins, graph->image(), entry_m, "return");
        priority_trace(entry_m.type.c_str(), entry_m.name.c_str(),
                       frame.function->method->token, entry.il, 0x20000u, entry_m.token);
    }
#endif
}
