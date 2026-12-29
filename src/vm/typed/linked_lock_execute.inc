// Included in Execution (execute.cpp). Executes verified .NET 10
// System.Private.CoreLib IL for System.Threading.Lock and Lock.Scope.
using LockRoutine = LinkedLock::Routine;
using LockField = LinkedLock::Field;

struct LinkedLockObject {
    uint32_t owning_thread_id = 0;
    threading::InterlockedCell<int32_t> state{};
    uint32_t recursion_count = 0;
    int16_t spin_count = 0;
};

struct LinkedLockStatics {
    bool initialized = false;
    int16_t max_spin_count = 0;
    int16_t min_spin_count = 0;
    uint32_t thread_id_slot = 0;
} linked_lock_statics_;

std::map<uint32_t, LinkedLockObject> linked_locks_;

enum class LockTag : uint8_t {
    Null,
    I32,
    I64,
    F64,
    LockRef,
    LockStateFieldAddr,
    ScopeVal,
    ScopeAddr,
    StateVal,
    StateAddr,
    ThreadIdVal,
    ThreadIdAddr,
    TimeSpanVal,
    TimeSpanAddr,
    Text,
    Exception,
};

struct LockCell {
    LockTag tag = LockTag::Null;
    uint32_t bits = 0;
    uint32_t extra = 0;
    uint64_t wide = 0;
    LockCell* ptr = nullptr;
    Value* host_scope = nullptr;
    const char* exception_type = nullptr;

    void require(LockTag expected, Location site) const {
        if (tag != expected) site.error(3, "invalid Lock operand");
    }
};

LinkedLockObject& linked_lock_object(uint32_t id, Location site) {
    const auto it = linked_locks_.find(id);
    if (it == linked_locks_.end()) site.error(3, "invalid linked Lock instance");
    return it->second;
}

static std::u16string lock_format_int64(int64_t value) {
    const auto s = std::to_string(value);
    return std::u16string(s.begin(), s.end());
}

static std::u16string lock_format_sr_range(const std::u16string& tmpl, const std::u16string& p0,
                                           const std::u16string& p1, const std::u16string& p2) {
    std::u16string out;
    out.reserve(tmpl.size() + p0.size() + p1.size() + p2.size());
    for (size_t i = 0; i < tmpl.size(); ++i) {
        if (tmpl[i] == u'{' && i + 2 < tmpl.size() && tmpl[i + 2] == u'}') {
            if (tmpl[i + 1] == u'0') { out += p0; i += 2; continue; }
            if (tmpl[i + 1] == u'1') { out += p1; i += 2; continue; }
            if (tmpl[i + 1] == u'2') { out += p2; i += 2; continue; }
        }
        out.push_back(tmpl[i]);
    }
    return out;
}

LockCell lock_field(const LinkedLock& graph, const Instruction& ins, LockCell owner, LockCell value,
                    size_t depth, Location site) {
    using F = LockField;
    using T = LockTag;
    const auto fid = graph.field(ins.operand);
    const auto ensure_cctor = [&]() {
        if (linked_lock_statics_.initialized) return;
        linked_lock_statics_.initialized = true;
#ifdef NOVACLR_BCL_AUDIT
        const auto& cctor = *graph.body(LockRoutine::LockCctor).method;
        const auto trace = [&](const char* event) {
            const auto* hash = graph.image().sha256.data();
            priority_linked(hash, site.token, site.il, ins.operand, hash, cctor.token,
                            cctor.type.c_str(), cctor.name.c_str(), event);
        };
        trace("enter");
        try {
#endif
            lock_run(graph, LockRoutine::LockCctor, {}, depth + 1, site);
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            trace("unwind");
            throw;
        }
        trace("return");
#endif
    };

    switch (fid) {
    case F::LockOwningThreadId: {
        owner.require(T::LockRef, site);
        auto& obj = linked_lock_object(owner.bits, site);
        if (ins.op == 0x7b) return {T::I32, obj.owning_thread_id};
        if (ins.op == 0x7d) {
            value.require(T::I32, site);
            obj.owning_thread_id = value.bits;
            return {};
        }
        site.error(3, "invalid Lock._owningThreadId access");
    }
    case F::LockState: {
        owner.require(T::LockRef, site);
        auto& obj = linked_lock_object(owner.bits, site);
        if (ins.op == 0x7b) return {T::I32, static_cast<uint32_t>(obj.state.volatile_read())};
        if (ins.op == 0x7c) return {T::LockStateFieldAddr, owner.bits};
        if (ins.op == 0x7d) {
            value.require(T::I32, site);
            obj.state.volatile_write(interp::signed_bits(value.bits));
            return {};
        }
        site.error(3, "invalid Lock._state access");
    }
    case F::LockRecursionCount: {
        owner.require(T::LockRef, site);
        auto& obj = linked_lock_object(owner.bits, site);
        if (ins.op == 0x7b) return {T::I32, obj.recursion_count};
        if (ins.op == 0x7d) {
            value.require(T::I32, site);
            obj.recursion_count = value.bits;
            return {};
        }
        site.error(3, "invalid Lock._recursionCount access");
    }
    case F::LockSpinCount: {
        owner.require(T::LockRef, site);
        auto& obj = linked_lock_object(owner.bits, site);
        if (ins.op == 0x7b) return {T::I32, static_cast<uint32_t>(static_cast<int32_t>(obj.spin_count))};
        if (ins.op == 0x7d) {
            value.require(T::I32, site);
            obj.spin_count = static_cast<int16_t>(value.bits);
            return {};
        }
        site.error(3, "invalid Lock._spinCount access");
    }
    case F::LockMaxSpinCount: {
        if (ins.op == 0x7e) {
            ensure_cctor();
            return {T::I32, static_cast<uint32_t>(static_cast<int32_t>(linked_lock_statics_.max_spin_count))};
        }
        if (ins.op == 0x80) {
            value.require(T::I32, site);
            linked_lock_statics_.max_spin_count = static_cast<int16_t>(value.bits);
            return {};
        }
        site.error(3, "invalid Lock.s_maxSpinCount access");
    }
    case F::LockMinSpinCount: {
        if (ins.op == 0x7e) {
            ensure_cctor();
            return {T::I32, static_cast<uint32_t>(static_cast<int32_t>(linked_lock_statics_.min_spin_count))};
        }
        if (ins.op == 0x80) {
            value.require(T::I32, site);
            linked_lock_statics_.min_spin_count = static_cast<int16_t>(value.bits);
            return {};
        }
        site.error(3, "invalid Lock.s_minSpinCountForAdaptiveSpin access");
    }
    case F::ScopeLockObj: {
        if (owner.tag == T::ScopeAddr) {
            if (owner.host_scope) {
                if (ins.op == 0x7b) {
                    const uint32_t id = owner.host_scope->bits;
                    return id ? LockCell{T::LockRef, id} : LockCell{T::Null};
                }
                if (ins.op == 0x7d) {
                    if (value.tag == T::Null) { owner.host_scope->bits = 0; return {}; }
                    value.require(T::LockRef, site);
                    owner.host_scope->bits = value.bits;
                    return {};
                }
            } else if (owner.ptr) {
                if (ins.op == 0x7b) {
                    return owner.ptr->bits ? LockCell{T::LockRef, owner.ptr->bits} : LockCell{T::Null};
                }
                if (ins.op == 0x7d) {
                    if (value.tag == T::Null) { owner.ptr->bits = 0; return {}; }
                    value.require(T::LockRef, site);
                    owner.ptr->bits = value.bits;
                    return {};
                }
            }
        }
        site.error(3, "invalid Lock.Scope._lockObj access");
    }
    case F::ScopeThreadId: {
        if (owner.tag == T::ScopeAddr) {
            if (owner.host_scope) {
                if (ins.op == 0x7b) return {T::ThreadIdVal, owner.host_scope->index};
                if (ins.op == 0x7d) {
                    value.require(T::ThreadIdVal, site);
                    owner.host_scope->index = value.bits;
                    return {};
                }
            } else if (owner.ptr) {
                if (ins.op == 0x7b) return {T::ThreadIdVal, owner.ptr->extra};
                if (ins.op == 0x7d) {
                    value.require(T::ThreadIdVal, site);
                    owner.ptr->extra = value.bits;
                    return {};
                }
            }
        }
        site.error(3, "invalid Lock.Scope._currentThreadId access");
    }
    case F::StateValue: {
        if (ins.op == 0x7b) {
            if (owner.tag == T::StateVal) return {T::I32, owner.bits};
            if (owner.tag == T::StateAddr && owner.ptr) return {T::I32, owner.ptr->bits};
        } else if (ins.op == 0x7d && owner.tag == T::StateAddr && owner.ptr) {
            value.require(T::I32, site);
            owner.ptr->tag = T::StateVal;
            owner.ptr->bits = value.bits;
            return {};
        }
        site.error(3, "invalid Lock.State._state access");
    }
    case F::ThreadIdSlot: {
        if (ins.op == 0x7e) return {T::I32, linked_lock_statics_.thread_id_slot};
        if (ins.op == 0x80) {
            value.require(T::I32, site);
            linked_lock_statics_.thread_id_slot = value.bits;
            return {};
        }
        site.error(3, "invalid Lock.ThreadId.t_threadId access");
    }
    case F::ThreadIdValue: {
        if (ins.op == 0x7b) {
            if (owner.tag == T::ThreadIdVal) return {T::I32, owner.bits};
            if (owner.tag == T::ThreadIdAddr && owner.ptr) return {T::I32, owner.ptr->bits};
        } else if (ins.op == 0x7d && owner.tag == T::ThreadIdAddr && owner.ptr) {
            value.require(T::I32, site);
            owner.ptr->tag = T::ThreadIdVal;
            owner.ptr->bits = value.bits;
            return {};
        }
        site.error(3, "invalid Lock.ThreadId._id access");
    }
    case F::TimeSpanTicks: {
        if (ins.op == 0x7b) {
            if (owner.tag == T::TimeSpanVal) return {T::I64, 0, 0, owner.wide};
            if (owner.tag == T::TimeSpanAddr && owner.ptr) return {T::I64, 0, 0, owner.ptr->wide};
        }
        site.error(3, "invalid TimeSpan._ticks access");
    }
    default:
        site.error(5, "unsupported Lock field");
    }
}

std::optional<LockCell> lock_service(const LinkedLock& graph, LockRoutine id,
                                     const std::vector<LockCell>& args, Location site) {
    using R = LockRoutine;
    using T = LockTag;
    switch (id) {
    case R::Kernel32GetCurrentThreadId:
        return LockCell{T::I32, AppDomainState::managed_thread_id()};
    case R::AppContextGetInt16:
        args.at(2).require(T::I32, site);
        return LockCell{T::I32, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(args[2].bits)))};
    case R::InterlockedCompareExchangeU32: {
        args.at(0).require(T::LockStateFieldAddr, site);
        args.at(1).require(T::I32, site);
        args.at(2).require(T::I32, site);
        auto& obj = linked_lock_object(args[0].bits, site);
        const auto prev = obj.state.compare_exchange(
            interp::signed_bits(args[1].bits), interp::signed_bits(args[2].bits));
        return LockCell{T::I32, static_cast<uint32_t>(prev)};
    }
    case R::InterlockedDecrementU32: {
        args.at(0).require(T::LockStateFieldAddr, site);
        auto& obj = linked_lock_object(args[0].bits, site);
        const auto next = obj.state.add(-1);
        return LockCell{T::I32, static_cast<uint32_t>(next)};
    }
    case R::SrGetResourceString: {
        args.at(0).require(T::Text, site);
        const auto& key = strings_.text(args[0].bits);
        const auto resolved = linked_resource(graph.module(), key);
        return LockCell{T::Text, strings_.create(resolved)};
    }
    case R::SyncLockExCtor:
    case R::LockRecursionExCtor: {
        args.at(0).require(T::Text, site);
        const char* reason = id == R::SyncLockExCtor
            ? "System.Threading.SynchronizationLockException"
            : "System.Threading.LockRecursionException";
        const auto err = exception_id(reason, site);
        auto& record = exception_types_.at(err - 1);
        record.original = args[0].bits;
        record.message = exception_text(strings_, reason, record.original, 0);
        LockCell cell{T::Exception, err};
        cell.exception_type = reason;
        return cell;
    }
    case R::ThrowIfLessThanI32:
    case R::ThrowIfLessThanI64:
    case R::ThrowIfGreaterThanI64: {
        const bool is_i32 = id == R::ThrowIfLessThanI32;
        const bool is_greater = id == R::ThrowIfGreaterThanI64;
        const int64_t val = is_i32
            ? static_cast<int64_t>(interp::signed_bits((args.at(0).require(T::I32, site), args[0].bits)))
            : static_cast<int64_t>((args.at(0).require(T::I64, site), args[0].wide));
        const int64_t lim = is_i32
            ? static_cast<int64_t>(interp::signed_bits((args.at(1).require(T::I32, site), args[1].bits)))
            : static_cast<int64_t>((args.at(1).require(T::I64, site), args[1].wide));
        args.at(2).require(T::Text, site);
        const bool bad = is_greater ? (val > lim) : (val < lim);
        if (!bad) return std::nullopt;
        const auto& param = strings_.text(args[2].bits);
        const std::u16string sr_key = is_greater
            ? u"ArgumentOutOfRange_Generic_MustBeLessOrEqual"
            : u"ArgumentOutOfRange_Generic_MustBeGreaterOrEqual";
        const auto tmpl = linked_resource(graph.module(), sr_key);
        const auto formatted = lock_format_sr_range(tmpl, param, lock_format_int64(val), lock_format_int64(lim));
        constexpr auto reason = "System.ArgumentOutOfRangeException";
        const auto err = exception_id(reason, site);
        auto& record = exception_types_.at(err - 1);
        record.parameter = args[2].bits;
        record.original = strings_.create(formatted);
        record.message = exception_text(strings_, reason, record.original, record.parameter);
#ifdef NOVACLR_BCL_AUDIT
        const auto* hash = graph.image().sha256.data();
        const auto& target = *graph.body(id).method;
        priority_linked(hash, target.token, 0, 0, hash, target.token,
                        target.type.c_str(), target.name.c_str(), "throw");
#endif
        throw Raised{{6, site.token, site.il, reason, site.image}, err};
    }
    default:
        site.error(5, "unsupported Lock service");
    }
}

std::optional<LockCell> lock_run(const LinkedLock& graph, LockRoutine routine,
                                 std::vector<LockCell> args, size_t depth, Location caller) {
    using R = LockRoutine;
    using T = LockTag;
    if (frames_.size() + depth >= depth_) caller.error(7, "Lock call depth limit");
    const auto& fn = graph.body(routine);
    std::vector<LockCell> stack;
    std::vector<LockCell> locals(fn.method->local_count);
    size_t pc = 0;
    while (pc < fn.code.size()) {
        const auto& ins = fn.code[pc++];
        const Location site{fn.method->token, ins.il, fn.origin};
        if (!remaining_) site.error(7, "Lock instruction budget exhausted");
        --remaining_;
        const auto pop = [&]() {
            if (stack.empty()) site.error(3, "empty Lock evaluation stack");
            auto top = stack.back();
            stack.pop_back();
            return top;
        };
        const auto op = ins.op;
        if ((op >= 0x02 && op <= 0x05) || op == 0x0e) {
            stack.push_back(args.at(ins.operand));
        } else if ((op >= 0x06 && op <= 0x09) || op == 0x11) {
            stack.push_back(locals.at(ins.operand));
        } else if ((op >= 0x0a && op <= 0x0d) || op == 0x13) {
            locals.at(ins.operand) = pop();
        } else if (op == 0x10) {
            args.at(ins.operand) = pop();
        } else if (op >= 0x15 && op <= 0x20) {
            stack.push_back({T::I32, ins.operand});
        } else switch (op) {
        case 0x00:
            break;
        case 0x0f: {
            auto& cell = args.at(ins.operand);
            LockCell addr{};
            addr.ptr = &cell;
            if (cell.tag == T::ThreadIdVal) addr.tag = T::ThreadIdAddr;
            else if (cell.tag == T::StateVal) addr.tag = T::StateAddr;
            else if (cell.tag == T::TimeSpanVal) addr.tag = T::TimeSpanAddr;
            else if (cell.tag == T::ScopeVal) addr.tag = T::ScopeAddr;
            else site.error(3, "invalid Lock ldarga target");
            stack.push_back(addr);
            break;
        }
        case 0x12: {
            auto& cell = locals.at(ins.operand);
            LockCell addr{};
            addr.ptr = &cell;
            if (cell.tag == T::ThreadIdVal) addr.tag = T::ThreadIdAddr;
            else if (cell.tag == T::StateVal) addr.tag = T::StateAddr;
            else if (cell.tag == T::TimeSpanVal) addr.tag = T::TimeSpanAddr;
            else if (cell.tag == T::ScopeVal) addr.tag = T::ScopeAddr;
            else {
                // Uninitialized value local in State::TryLock / Lock::Exit / Lock::get_IsHeldByCurrentThread.
                const bool is_state = routine == R::StateTryLock;
                cell.tag = is_state ? T::StateVal : T::ThreadIdVal;
                cell.bits = 0;
                addr.tag = is_state ? T::StateAddr : T::ThreadIdAddr;
            }
            stack.push_back(addr);
            break;
        }
        case 0x14:
            stack.push_back({T::Null});
            break;
        case 0x23: {
            LockCell c{T::F64};
            c.wide = ins.wide;
            stack.push_back(c);
            break;
        }
        case 0x25: {
            const auto v = pop();
            stack.push_back(v);
            stack.push_back(v);
            break;
        }
        case 0x26:
            pop();
            break;
        case 0x28: case 0x6f: case 0x73: {
            const auto id = graph.call(ins.operand);
            if (id == R::Unsupported) {
                site.error(5, "blocking lock contention requires a scheduler");
            }
            const auto& target = graph.body(id);
            const auto& method = *target.method;
            const bool construct = op == 0x73;
            const auto count = method.parameter_count + (!construct && !(method.flags & 0x10u) ? 1u : 0u);
            if (count > stack.size()) site.error(3, "missing Lock call arguments");
            std::vector<LockCell> params(stack.end() - count, stack.end());
            stack.resize(stack.size() - count);
            LockCell constructed_box{};
            if (construct) {
                if (id == R::ScopeCtor) {
                    constructed_box = {T::ScopeVal};
                    LockCell addr{T::ScopeAddr};
                    addr.ptr = &constructed_box;
                    params.insert(params.begin(), addr);
                } else if (id == R::StateCtorLock || id == R::StateCtorU32) {
                    constructed_box = {T::StateVal};
                    LockCell addr{T::StateAddr};
                    addr.ptr = &constructed_box;
                    params.insert(params.begin(), addr);
                } else if (id == R::ThreadIdCtor) {
                    constructed_box = {T::ThreadIdVal};
                    LockCell addr{T::ThreadIdAddr};
                    addr.ptr = &constructed_box;
                    params.insert(params.begin(), addr);
                } else if (id != R::SyncLockExCtor && id != R::LockRecursionExCtor) {
                    site.error(5, "unsupported Lock constructor");
                }
            }
            std::optional<LockCell> result;
#ifdef NOVACLR_BCL_AUDIT
            const auto trace = [&](const char* event) {
                const auto* hash = graph.image().sha256.data();
                priority_linked(hash, fn.method->token, ins.il, ins.operand, hash, method.token,
                                method.type.c_str(), method.name.c_str(), event);
            };
            trace(target.code.empty() && id != R::EnvProcessorCount ? "service" : "enter");
#endif
            if (id == R::EnvProcessorCount) {
                if (frames_.size() + depth + 1 >= depth_) site.error(7, "Lock Environment call depth");
                LinkedEnvironment::Trace* events = nullptr;
#ifdef NOVACLR_BCL_AUDIT
                LinkedEnvironment::Trace environment_trace;
                events = &environment_trace;
                try {
#endif
                    const auto count_value = graph.environment().execute(
                        heap_.environment_statics, remaining_,
                        depth_ - static_cast<uint32_t>(frames_.size() + depth + 1), events,
                        [&](std::u16string_view text) { return strings_.symbol(text); });
                    result = LockCell{T::I32, Value::from(count_value).bits};
#ifdef NOVACLR_BCL_AUDIT
                    const auto* hash = graph.image().sha256.data();
                    for (size_t i = 0; i < environment_trace.count; ++i) {
                        const auto& e = environment_trace.events.at(i);
                        priority_linked(hash, e.parent->token, e.site->il, e.site->operand, hash, e.child->token,
                                        e.child->type.c_str(), e.child->name.c_str(), e.stage);
                    }
                } catch (...) {
                    trace("unwind");
                    throw;
                }
                trace("return");
#endif
            } else if (target.code.empty()) {
                result = lock_service(graph, id, params, site);
            } else {
#ifdef NOVACLR_BCL_AUDIT
                try {
#endif
                    result = lock_run(graph, id, std::move(params), depth + 1, site);
#ifdef NOVACLR_BCL_AUDIT
                } catch (...) {
                    trace("unwind");
                    throw;
                }
                trace("return");
#endif
            }
            if (construct && !target.code.empty()) result = constructed_box;
            if (result) stack.push_back(*result);
            break;
        }
        case 0x2a:
            if (stack.size() > 1) site.error(3, "unbalanced Lock stack");
            if (stack.empty()) return std::nullopt;
            return pop();
        case 0x2b: case 0x38:
            pc = ins.target;
            break;
        case 0x2c: case 0x2d: case 0x39: case 0x3a: {
            const auto v = pop();
            const bool truthy = (v.tag == T::I64) ? (v.wide != 0) : (v.bits != 0);
            if (truthy == (op == 0x2d || op == 0x3a)) pc = ins.target;
            break;
        }
        case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32:
        case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
        case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f:
        case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: {
            const auto right = pop();
            const auto left = pop();
            const uint32_t kind = op >= 0x3b ? (op - 0x3b) : (op - 0x2e);
            bool take = false;
            if (left.tag == T::F64 && right.tag == T::F64) {
                double l = 0, r = 0;
                std::memcpy(&l, &left.wide, sizeof(double));
                std::memcpy(&r, &right.wide, sizeof(double));
                switch (kind) {
                case 0: take = l == r; break;
                case 1: take = l >= r; break;
                case 2: take = l > r; break;
                case 3: take = l <= r; break;
                case 4: take = l < r; break;
                case 5: take = !(l == r); break;
                case 6: take = !(l < r); break;
                case 7: take = !(l <= r); break;
                case 8: take = !(l > r); break;
                case 9: take = !(l >= r); break;
                default: break;
                }
            } else {
                left.require(T::I32, site);
                right.require(T::I32, site);
                const int32_t sl = interp::signed_bits(left.bits);
                const int32_t sr = interp::signed_bits(right.bits);
                const uint32_t ul = left.bits, ur = right.bits;
                switch (kind) {
                case 0: take = ul == ur; break;
                case 1: take = sl >= sr; break;
                case 2: take = sl > sr; break;
                case 3: take = sl <= sr; break;
                case 4: take = sl < sr; break;
                case 5: take = ul != ur; break;
                case 6: take = ul >= ur; break;
                case 7: take = ul > ur; break;
                case 8: take = ul <= ur; break;
                case 9: take = ul < ur; break;
                default: break;
                }
            }
            if (take) pc = ins.target;
            break;
        }
        case 0x58: case 0x59: case 0x5f: {
            const auto right = pop(), left = pop();
            left.require(T::I32, site);
            right.require(T::I32, site);
            stack.push_back({T::I32, op == 0x58 ? left.bits + right.bits :
                                     op == 0x59 ? left.bits - right.bits : left.bits & right.bits});
            break;
        }
        case 0x5b: {
            const auto right = pop(), left = pop();
            left.require(T::F64, site);
            right.require(T::F64, site);
            double l = 0, r = 0;
            std::memcpy(&l, &left.wide, sizeof(double));
            std::memcpy(&r, &right.wide, sizeof(double));
            const double q = l / r;
            LockCell out{T::F64};
            std::memcpy(&out.wide, &q, sizeof(double));
            stack.push_back(out);
            break;
        }
        case 0x65: {
            const auto v = pop();
            v.require(T::I32, site);
            stack.push_back({T::I32, 0u - v.bits});
            break;
        }
        case 0x68: {
            const auto v = pop();
            v.require(T::I32, site);
            stack.push_back({T::I32, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v.bits)))});
            break;
        }
        case 0x69: {
            const auto v = pop();
            if (v.tag == T::I64) stack.push_back({T::I32, static_cast<uint32_t>(v.wide)});
            else { v.require(T::I32, site); stack.push_back(v); }
            break;
        }
        case 0x6a: {
            const auto v = pop();
            LockCell out{T::I64};
            if (v.tag == T::I32) {
                out.wide = static_cast<uint64_t>(static_cast<int64_t>(interp::signed_bits(v.bits)));
            } else if (v.tag == T::F64) {
                double d = 0;
                std::memcpy(&d, &v.wide, sizeof(double));
                out.wide = static_cast<uint64_t>(static_cast<int64_t>(d));
            } else if (v.tag == T::I64) {
                out.wide = v.wide;
            } else {
                site.error(3, "invalid Lock conv.i8 operand");
            }
            stack.push_back(out);
            break;
        }
        case 0x6c: {
            const auto v = pop();
            double d = 0;
            if (v.tag == T::I64) d = static_cast<double>(static_cast<int64_t>(v.wide));
            else if (v.tag == T::I32) d = static_cast<double>(interp::signed_bits(v.bits));
            else site.error(3, "invalid Lock conv.r8 operand");
            LockCell out{T::F64};
            std::memcpy(&out.wide, &d, sizeof(double));
            stack.push_back(out);
            break;
        }
        case 0x72:
            stack.push_back({T::Text, strings_.create(graph.text(ins.operand))});
            break;
        case 0x7a: {
            const auto err = pop();
            err.require(T::Exception, site);
#ifdef NOVACLR_BCL_AUDIT
            const auto* hash = graph.image().sha256.data();
            priority_linked(hash, fn.method->token, ins.il, 0, hash, fn.method->token,
                            fn.method->type.c_str(), fn.method->name.c_str(), "throw");
#endif
            throw Raised{{6, site.token, site.il, err.exception_type, site.image}, err.bits};
        }
        case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x80: {
            const bool store = op == 0x7d || op == 0x80;
            const auto value = store ? pop() : LockCell{};
            const auto owner = op <= 0x7d ? pop() : LockCell{};
            const auto result = lock_field(graph, ins, owner, value, depth, site);
            if (!store) stack.push_back(result);
            break;
        }
        case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: {
            const auto right = pop(), left = pop();
            left.require(T::I32, site);
            right.require(T::I32, site);
            const int32_t sl = interp::signed_bits(left.bits), sr = interp::signed_bits(right.bits);
            const uint32_t ul = left.bits, ur = right.bits;
            const bool res = op == 0xfe01 ? (ul == ur)
                           : op == 0xfe02 ? (sl > sr)
                           : op == 0xfe03 ? (ul > ur)
                           : op == 0xfe04 ? (sl < sr)
                           : (ul < ur);
            stack.push_back({T::I32, res ? 1u : 0u});
            break;
        }
        default:
            site.error(5, "unsupported Lock instruction");
        }
    }
    caller.error(3, "unterminated Lock method");
}

void linked_lock_call(Frame& frame, const Instruction& ins, const Call& bound, Location site) {
    const auto* graph = plan_.dependencies ? plan_.dependencies->linked_lock(*plan_.image, ins.operand) : nullptr;
    if (!graph) site.error(5, "missing linked Lock graph");
    const auto op = graph->operation();
    const bool construct = ins.op == 0x73;
    const auto args = frame.take(bound.signature.parameters.size());
    Value receiver{};
    if (!construct) receiver = frame.pop();

    std::vector<LockCell> params;
    uint32_t new_id = 0;
    if (op == LinkedLock::Op::LockCtor) {
        if (!construct) site.error(3, "Lock constructor requires newobj");
        if (sync_states_.size() >= 1024) site.error(7, "synchronization state limit");
        sync_states_.push_back({sync_primitive::Lock});
        new_id = static_cast<uint32_t>(sync_states_.size());
        linked_locks_.emplace(std::piecewise_construct, std::forward_as_tuple(new_id), std::forward_as_tuple());
        params.push_back({LockTag::LockRef, new_id});
    } else if (op == LinkedLock::Op::ScopeDispose) {
        if (receiver.kind != Kind::LockScopeAddress || receiver.read_only) {
            site.error(3, "invalid Lock.Scope receiver");
        }
        auto& scope_slot = slot(receiver, site);
        LockCell addr{LockTag::ScopeAddr};
        addr.host_scope = &scope_slot;
        params.push_back(addr);
    } else {
        site.nonnull(receiver);
        if (receiver.kind != Kind::SyncPrimitive || !linked_locks_.count(receiver.bits)) {
            site.error(3, "invalid linked Lock receiver");
        }
        params.push_back({LockTag::LockRef, receiver.bits});
        if (op == LinkedLock::Op::TryEnterMs) {
            params.push_back({LockTag::I32, args.at(0).bits});
        } else if (op == LinkedLock::Op::TryEnterTimeSpan) {
            LockCell ts{LockTag::TimeSpanVal};
            ts.wide = args.at(0).numeric().bits;
            params.push_back(ts);
        }
    }

#ifdef NOVACLR_BCL_AUDIT
    linked_event(frame, ins, graph->image(), graph->entry(), "enter");
    const auto leave = [&](bool failed) {
        linked_event(frame, ins, graph->image(), graph->entry(), failed ? "unwind" : "return");
        priority_trace(graph->entry().type.c_str(), graph->entry().name.c_str(), frame.function->method->token,
                       ins.il, failed ? 0x20001u : 0x20000u, graph->entry().token);
    };
    try {
#endif
        const auto result = lock_run(*graph, graph->root(), std::move(params), 0, site);
        if (op == LinkedLock::Op::LockCtor) {
            frame.stack.push_back({new_id, Kind::SyncPrimitive});
        } else if (op == LinkedLock::Op::EnterScope) {
            if (!result || result->tag != LockTag::ScopeVal) site.error(3, "invalid Lock.EnterScope result");
            frame.stack.push_back({result->bits, Kind::LockScope, result->extra});
        } else if (op == LinkedLock::Op::TryEnter || op == LinkedLock::Op::TryEnterMs ||
                   op == LinkedLock::Op::TryEnterTimeSpan || op == LinkedLock::Op::IsHeldByCurrentThread) {
            if (!result || result->tag != LockTag::I32) site.error(3, "invalid Lock boolean result");
            frame.stack.push_back(Value::number(result->bits ? 1 : 0));
        }
#ifdef NOVACLR_BCL_AUDIT
    } catch (...) {
        leave(true);
        throw;
    }
    leave(false);
#endif
}
