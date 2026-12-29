// Included in novaclr::vm::typed by managed_calls.cpp.
// Validates and binds real .NET 10 System.Private.CoreLib IL for
// System.Threading.Lock and System.Threading.Lock+Scope.
namespace novaclr::vm::typed {
namespace {

std::string lock_sig_hex(const Module& core, metadata::FileRange range) {
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    if (range.size > 64) return {};
    result.reserve(range.size * 2);
    for (size_t i = 0; i < range.size; ++i) {
        const auto b = core.image.bytes.at(range.offset + i);
        result += hex[b >> 4];
        result += hex[b & 15];
    }
    return result;
}

std::string lock_owner_name(const Module& core, uint32_t type) {
    const auto& t = core.tables;
    const auto row = type & 0xffffffu;
    const auto enclosing = core.classes.at(type).enclosing;
    const std::string name(t.string(t.get(2, row, 1)));
    if (enclosing) return lock_owner_name(core, enclosing) + "+" + name;
    const std::string ns(t.string(t.get(2, row, 2)));
    return ns.empty() ? name : ns + "." + name;
}

void verify_lock_kernel32_import(const Module& core, const Method& method) {
    const auto& t = core.tables;
    unsigned found = 0;
    for (uint32_t i = 1; i <= t.count(28); ++i) {
        if (t.get(28, i, 1) != (((method.token & 0xffffffu) << 1) | 1u)) continue;
        const auto library = t.get(28, i, 3);
        if (!library || library > t.count(26) || t.get(28, i, 0) != 0x101u ||
            t.string(t.get(26, library, 0)) != "kernel32.dll" ||
            t.string(t.get(28, i, 2)) != "GetCurrentThreadId") {
            throw metadata::ParseError{5, method.signature_offset, "unexpected Lock native import"};
        }
        ++found;
    }
    if (found != 1) {
        throw metadata::ParseError{5, method.signature_offset, "invalid Lock native import count"};
    }
}

bool valid_lock_opcode(uint32_t op, bool allow_slow_ops) {
    if (op >= 0x02 && op <= 0x0d) return true;
    if (op >= 0x14 && op <= 0x20) return true;
    if (op >= 0x2b && op <= 0x37) return true;
    switch (op) {
    case 0x0e: case 0x0f: case 0x10: case 0x11: case 0x12: case 0x13:
    case 0x23: case 0x25: case 0x26: case 0x28: case 0x2a:
    case 0x38: case 0x39: case 0x3a: case 0x3b: case 0x3c: case 0x3d:
    case 0x3e: case 0x3f: case 0x40: case 0x41: case 0x42: case 0x43: case 0x44:
    case 0x58: case 0x59: case 0x5b: case 0x5f: case 0x65:
    case 0x68: case 0x69: case 0x6a: case 0x6c:
    case 0x6f: case 0x72: case 0x73: case 0x7a:
    case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x80:
    case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05:
        return true;
    case 0x00:
        return allow_slow_ops;
    default:
        return allow_slow_ops;
    }
}

}  // namespace

bool LinkedLock::candidate(const Module& source, uint32_t token, Call& result, Op& op) {
    if ((token >> 24) != 10u) return false;
    const auto& t = source.tables;
    const auto row = token & 0xffffffu;
    if (!row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1u) return false;
    const auto type_rid = parent >> 3;
    const auto name = t.string(t.get(10, row, 1));
    Shape sig(source, t.blob(t.get(10, row, 2)));
    const bool is_lock = sync_primitive::identity(source, type_rid) == sync_primitive::Lock;
    const bool is_scope = !is_lock && sync_primitive::scope_type(source, type_rid);
    if (!is_lock && !is_scope) return false;

    constexpr Type lock_type{Kind::SyncPrimitive, sync_primitive::Lock};
    constexpr Type scope_type{Kind::LockScope};
    constexpr Type integer{Kind::I32};
    constexpr Type interval{Kind::TimeSpan};
    const auto make = [&](Op matched, Type output, std::initializer_list<Type> params, Type owner) {
        op = matched;
        result = {{output, params, true}, owner, token, Builtin::LinkedLock, static_cast<uint32_t>(matched)};
        return true;
    };

    if (is_scope) {
        if (name == "Dispose" && sig.end({0x20, 0, 1})) {
            return make(Op::ScopeDispose, {}, {}, scope_type);
        }
        return false;
    }

    if (name == ".ctor" && sig.end({0x20, 0, 1})) return make(Op::LockCtor, {}, {}, lock_type);
    if (name == "Enter" && sig.end({0x20, 0, 1})) return make(Op::Enter, {}, {}, lock_type);
    if (name == "EnterScope") {
        uint32_t scope_tok = 0;
        if (sig.take({0x20, 0, 0x11}) && sig.type_ref(scope_tok) &&
            sync_primitive::scope_type(source, scope_tok & 0xffffffu) && sig.end()) {
            return make(Op::EnterScope, scope_type, {}, lock_type);
        }
    }
    if (name == "TryEnter") {
        if (sig.end({0x20, 0, 2})) return make(Op::TryEnter, integer, {}, lock_type);
        if (sig.end({0x20, 1, 2, 8})) return make(Op::TryEnterMs, integer, {integer}, lock_type);
        auto ts = sig;
        if (ts.take({0x20, 1, 2, 0x11}) && ts.runtime("TimeSpan") && ts.end()) {
            return make(Op::TryEnterTimeSpan, integer, {interval}, lock_type);
        }
    }
    if (name == "Exit" && sig.end({0x20, 0, 1})) return make(Op::Exit, {}, {}, lock_type);
    if (name == "get_IsHeldByCurrentThread" && sig.end({0x20, 0, 2})) {
        return make(Op::IsHeldByCurrentThread, integer, {}, lock_type);
    }
    return false;
}

LinkedLock::LinkedLock(const Module& core, uint32_t definition, Op op, const Call& call_info)
    : core_(core), op_(op), call_(call_info) {
    using R = Routine;
    using F = Field;
    struct Target {
        R id;
        const char* type;
        const char* name;
        const char* signature;
        uint32_t flags;
        uint32_t impl;
    };
    static constexpr Target targets[] = {
        {R::LockCtor, "System.Threading.Lock", ".ctor", "200001", 0x1886, 0x0},
        {R::Enter, "System.Threading.Lock", "Enter", "200001", 0x0086, 0x0008},
        {R::EnterScope, "System.Threading.Lock", "EnterScope", "2000118f24", 0x0086, 0x0100},
        {R::ScopeDispose, "System.Threading.Lock+Scope", "Dispose", "200001", 0x0086, 0x0100},
        {R::TryEnter, "System.Threading.Lock", "TryEnter", "200002", 0x0086, 0x0008},
        {R::TryEnterMs, "System.Threading.Lock", "TryEnter", "20010208", 0x0086, 0x0},
        {R::TryEnterTimeSpan, "System.Threading.Lock", "TryEnter", "2001021187a4", 0x0086, 0x0},
        {R::Exit, "System.Threading.Lock", "Exit", "200001", 0x0086, 0x0008},
        {R::IsHeldByCurrentThread, "System.Threading.Lock", "get_IsHeldByCurrentThread", "200002", 0x0886, 0x0},
        {R::LockCctor, "System.Threading.Lock", ".cctor", "000001", 0x1891, 0x0},
        {R::DetermineMaxSpinCount, "System.Threading.Lock", "DetermineMaxSpinCount", "000006", 0x0091, 0x0},
        {R::DetermineMinSpinCount, "System.Threading.Lock", "DetermineMinSpinCountForAdaptiveSpin", "000006", 0x0091, 0x0},
        {R::IsSingleProcessor, "System.Threading.Lock", "get_IsSingleProcessor", "000002", 0x0891, 0x0},
        {R::EnvIsSingleProcessor, "System.Environment", "get_IsSingleProcessor", "000002", 0x0893, 0x0},
        {R::EnterAndGetThreadId, "System.Threading.Lock", "EnterAndGetCurrentThreadId", "2000118f30", 0x0081, 0x0008},
        {R::TryEnterOutlined, "System.Threading.Lock", "TryEnter_Outlined", "20010208", 0x0081, 0x0008},
        {R::TryEnterInlined, "System.Threading.Lock", "TryEnter_Inlined", "2001118f3008", 0x0081, 0x0100},
        {R::TryEnterSlow, "System.Threading.Lock", "TryEnterSlow", "2002118f3008118f30", 0x0081, 0x0008},
        {R::ExitThreadId, "System.Threading.Lock", "Exit", "200101118f30", 0x0081, 0x0008},
        {R::ExitImpl, "System.Threading.Lock", "ExitImpl", "200001", 0x0081, 0x0100},
        {R::ScopeCtor, "System.Threading.Lock+Scope", ".ctor", "200201128f20118f30", 0x1883, 0x0100},
        {R::StateCtorLock, "System.Threading.Lock+State", ".ctor", "200101128f20", 0x1886, 0x0},
        {R::StateCtorU32, "System.Threading.Lock+State", ".ctor", "20010109", 0x1881, 0x0},
        {R::StateTryLock, "System.Threading.Lock+State", "TryLock", "000102128f20", 0x0096, 0x0100},
        {R::StateUnlock, "System.Threading.Lock+State", "Unlock", "0001118f28128f20", 0x0096, 0x0100},
        {R::StateCompareExchange, "System.Threading.Lock+State", "CompareExchange", "0003118f28128f20118f28118f28", 0x0091, 0x0},
        {R::StateSetIsLocked, "System.Threading.Lock+State", "SetIsLocked", "200001", 0x0081, 0x0},
        {R::StateShouldNonWaiter, "System.Threading.Lock+State", "get_ShouldNonWaiterAttemptToAcquireLock", "200002", 0x0881, 0x0},
        {R::StateHasAnyWaiters, "System.Threading.Lock+State", "get_HasAnyWaiters", "200002", 0x0886, 0x0},
        {R::StateOpEquality, "System.Threading.Lock+State", "op_Equality", "000202118f28118f28", 0x0896, 0x0},
        {R::ThreadIdCtor, "System.Threading.Lock+ThreadId", ".ctor", "20010109", 0x1886, 0x0},
        {R::ThreadIdGetId, "System.Threading.Lock+ThreadId", "get_Id", "200009", 0x0886, 0x0},
        {R::ThreadIdIsInit, "System.Threading.Lock+ThreadId", "get_IsInitialized", "200002", 0x0886, 0x0},
        {R::ThreadIdCurrentNoInit, "System.Threading.Lock+ThreadId", "get_Current_NoInitialize", "0000118f30", 0x0896, 0x0},
        {R::ThreadIdInitCurrent, "System.Threading.Lock+ThreadId", "InitializeForCurrentThread", "200001", 0x0086, 0x0},
        {R::WaitHandleToTimeoutMs, "System.Threading.WaitHandle", "ToTimeoutMilliseconds", "0001081187a4", 0x0093, 0x0},
        {R::TimeSpanTotalMs, "System.TimeSpan", "get_TotalMilliseconds", "20000d", 0x0886, 0x0},
        {R::ThrowSyncLockExit, "System.ThrowHelper", "ThrowSynchronizationLockException_LockExit", "000001", 0x0093, 0x0},
        {R::SrLockExitMsg, "System.SR", "get_Lock_Exit_SynchronizationLockException", "00000e", 0x0893, 0x0},
        {R::SrLockRecursionMsg, "System.SR", "get_Lock_Enter_LockRecursionException", "00000e", 0x0893, 0x0},
        {R::ObjectCtor, "System.Object", ".ctor", "200001", 0x1886, 0x0},
        // Audited VM/OS service boundaries
        {R::Kernel32GetCurrentThreadId, "Interop+Kernel32", "GetCurrentThreadId", "000008", 0x2096, 0x0080},
        {R::EnvProcessorCount, "System.Environment", "get_ProcessorCount", "000008", 0x0896, 0x0},
        {R::AppContextGetInt16, "System.AppContextConfigHelper", "GetInt16Config", "0004060e0e0602", 0x0093, 0x0},
        {R::InterlockedCompareExchangeU32, "System.Threading.Interlocked", "CompareExchange", "00030910090909", 0x0096, 0x0100},
        {R::InterlockedDecrementU32, "System.Threading.Interlocked", "Decrement", "0001091009", 0x0096, 0x0100},
        {R::SrGetResourceString, "System.SR", "GetResourceString", "00010e0e", 0x0093, 0x0},
        {R::SyncLockExCtor, "System.Threading.SynchronizationLockException", ".ctor", "2001010e", 0x1886, 0x0},
        {R::LockRecursionExCtor, "System.Threading.LockRecursionException", ".ctor", "2001010e", 0x1886, 0x0},
    };

    uint32_t throw_if_less_token = 0;
    uint32_t throw_if_greater_token = 0;
    const auto& t = core.tables;
    for (const auto& method : core.image.methods) {
        if (method.type == "System.ArgumentOutOfRangeException" && method.flags == 0x0096u && !method.impl_flags &&
            lock_sig_hex(core, {method.signature_offset, method.signature_size}) == "100103011e001e000e") {
            if (method.name == "ThrowIfLessThan") {
                throw_if_less_token = method.token;
                auto& fn32 = functions_[R::ThrowIfLessThanI32];
                fn32.origin = &core.image;
                fn32.method = &method;
                fn32.owner = core.owners.at(method.token);
                auto& fn64 = functions_[R::ThrowIfLessThanI64];
                fn64.origin = &core.image;
                fn64.method = &method;
                fn64.owner = core.owners.at(method.token);
                continue;
            }
            if (method.name == "ThrowIfGreaterThan") {
                throw_if_greater_token = method.token;
                auto& fn64 = functions_[R::ThrowIfGreaterThanI64];
                fn64.origin = &core.image;
                fn64.method = &method;
                fn64.owner = core.owners.at(method.token);
                continue;
            }
        }
        for (const auto& target : targets) {
            if (method.flags != target.flags || method.impl_flags != target.impl ||
                method.name != target.name || method.type != target.type ||
                lock_sig_hex(core, {method.signature_offset, method.signature_size}) != target.signature) {
                continue;
            }
            if (!calls_.emplace(method.token, target.id).second || functions_.count(target.id)) {
                throw metadata::ParseError{5, method.signature_offset, "ambiguous Lock CoreLib declaration"};
            }
            auto& fn = functions_[target.id];
            fn.origin = &core.image;
            fn.method = &method;
            fn.owner = core.owners.at(method.token);
            switch (target.id) {
            case R::Kernel32GetCurrentThreadId:
                verify_lock_kernel32_import(core, method);
                break;
            case R::EnvProcessorCount:
                environment_.emplace(core, method.token, fn.owner);
                bytes_ += environment_->bytes();
                break;
            case R::AppContextGetInt16:
            case R::InterlockedCompareExchangeU32:
            case R::InterlockedDecrementU32:
            case R::SrGetResourceString:
            case R::SyncLockExCtor:
            case R::LockRecursionExCtor:
                break;
            case R::TryEnterSlow:
                if (!method.il_size) {
                    throw metadata::ParseError{5, method.il_offset, "missing Lock TryEnterSlow body"};
                }
                decode(core, fn);
                break;
            default:
                if (method.has_sections || !method.il_size) {
                    throw metadata::ParseError{5, method.il_offset, "unexpected Lock method body"};
                }
                decode(core, fn);
                break;
            }
            bytes_ += sizeof(Function) + fn.code.size() * sizeof(Instruction);
        }
    }

    if (!throw_if_less_token || !throw_if_greater_token ||
        functions_.size() != std::size(targets) + 3u) {
        throw metadata::ParseError{5, 0, "missing Lock CoreLib declaration"};
    }

    const auto expected_entry = [](Op kind) -> R {
        switch (kind) {
        case Op::LockCtor: return R::LockCtor;
        case Op::Enter: return R::Enter;
        case Op::EnterScope: return R::EnterScope;
        case Op::ScopeDispose: return R::ScopeDispose;
        case Op::TryEnter: return R::TryEnter;
        case Op::TryEnterMs: return R::TryEnterMs;
        case Op::TryEnterTimeSpan: return R::TryEnterTimeSpan;
        case Op::Exit: return R::Exit;
        case Op::IsHeldByCurrentThread: return R::IsHeldByCurrentThread;
        default: return R::Unsupported;
        }
    }(op);
    entry_ = call(definition);
    if (entry_ == R::Unsupported || entry_ != expected_entry) {
        throw metadata::ParseError{5, 0, "mismatched Lock CoreLib entry point"};
    }

    struct Storage {
        F id;
        const char* type;
        const char* name;
        const char* signature;
        uint32_t flags;
    };
    static constexpr Storage storage[] = {
        {F::LockOwningThreadId, "System.Threading.Lock", "_owningThreadId", "0609", 0x0001},
        {F::LockState, "System.Threading.Lock", "_state", "0609", 0x0001},
        {F::LockRecursionCount, "System.Threading.Lock", "_recursionCount", "0609", 0x0001},
        {F::LockSpinCount, "System.Threading.Lock", "_spinCount", "0606", 0x0001},
        {F::LockMaxSpinCount, "System.Threading.Lock", "s_maxSpinCount", "0606", 0x0031},
        {F::LockMinSpinCount, "System.Threading.Lock", "s_minSpinCountForAdaptiveSpin", "0606", 0x0031},
        {F::ScopeLockObj, "System.Threading.Lock+Scope", "_lockObj", "06128f20", 0x0001},
        {F::ScopeThreadId, "System.Threading.Lock+Scope", "_currentThreadId", "06118f30", 0x0001},
        {F::StateValue, "System.Threading.Lock+State", "_state", "0609", 0x0001},
        {F::ThreadIdSlot, "System.Threading.Lock+ThreadId", "t_threadId", "0609", 0x0011},
        {F::ThreadIdValue, "System.Threading.Lock+ThreadId", "_id", "0609", 0x0001},
        {F::TimeSpanTicks, "System.TimeSpan", "_ticks", "060a", 0x0023},
    };
    for (uint32_t row = 1; row <= t.count(4); ++row) {
        const auto name = t.string(t.get(4, row, 1));
        for (const auto& match : storage) {
            if (name != match.name || t.get(4, row, 0) != match.flags) continue;
            const auto token = 0x04000000u | row;
            if (lock_owner_name(core, core.owners.at(token)) == match.type &&
                lock_sig_hex(core, t.blob(t.get(4, row, 2))) == match.signature) {
                fields_.emplace(token, match.id);
            }
        }
    }
    if (fields_.size() != std::size(storage)) {
        throw metadata::ParseError{5, 0, "missing Lock CoreLib field layout"};
    }

    const metadata::UserStringHeap strings(core.pe);
    for (const auto& [rid, fn] : functions_) {
        if (fn.code.empty()) continue;
        const bool is_slow = rid == R::TryEnterSlow;
        for (const auto& ins : fn.code) {
            if (!valid_lock_opcode(ins.op, is_slow)) {
                throw metadata::ParseError{5, fn.method->il_offset + ins.il, "unexpected Lock IL instruction"};
            }
            const auto tok = ins.operand;
            const auto row = tok & 0xffffffu;
            if (ins.op == 0x72) {
                auto text = strings.read(tok, fn.method->il_offset + ins.il + 1, 256);
                bytes_ += text.size() * sizeof(char16_t);
                literals_.emplace(tok, std::move(text));
            } else if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) {
                if ((tok >> 24) == 43u && row && row <= t.count(43)) {
                    const auto m = t.get(43, row, 0);
                    if (!(m & 1u)) {
                        const uint32_t def = 0x06000000u | (m >> 1);
                        const auto spec = lock_sig_hex(core, t.blob(t.get(43, row, 1)));
                        if (def == throw_if_less_token && spec == "0a0108") {
                            calls_.emplace(tok, R::ThrowIfLessThanI32);
                        } else if (def == throw_if_less_token && spec == "0a010a") {
                            calls_.emplace(tok, R::ThrowIfLessThanI64);
                        } else if (def == throw_if_greater_token && spec == "0a010a") {
                            calls_.emplace(tok, R::ThrowIfGreaterThanI64);
                        }
                    }
                }
                if (!is_slow && call(tok) == R::Unsupported) {
                    // ExitImpl calls SignalWaiterIfNecessary only when HasAnyWaiters is true
                    // (unreachable in single-threaded cooperative execution).
                    const bool signal_edge = rid == R::ExitImpl && (tok >> 24) == 6u &&
                        row && row <= core.image.methods.size() &&
                        core.image.methods[row - 1].type == "System.Threading.Lock" &&
                        core.image.methods[row - 1].name == "SignalWaiterIfNecessary";
                    if (!signal_edge) {
                        throw metadata::ParseError{5, fn.method->il_offset + ins.il, "unexpected Lock call target"};
                    }
                }
            } else if (!is_slow && (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d ||
                                    ins.op == 0x7e || ins.op == 0x7f || ins.op == 0x80)) {
                if (field(tok) == F::Unsupported) {
                    throw metadata::ParseError{5, fn.method->il_offset + ins.il, "unexpected Lock field access"};
                }
            }
        }
    }

    // Structural integrity checks on core Lock IL entry graphs so tampered
    // CoreLib bodies (e.g. truncated to ret or patched call targets) fail closed pre-execution.
    const auto has_call = [&](R caller, R callee) {
        for (const auto& ins : body(caller).code) {
            if ((ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) && call(ins.operand) == callee) return true;
        }
        return false;
    };
    if (!has_call(R::LockCtor, R::ObjectCtor) ||
        !has_call(R::Enter, R::TryEnterInlined) ||
        !has_call(R::EnterAndGetThreadId, R::TryEnterInlined) ||
        !has_call(R::EnterScope, R::EnterAndGetThreadId) ||
        !has_call(R::EnterScope, R::ScopeCtor) ||
        !has_call(R::ScopeDispose, R::ExitThreadId) ||
        !has_call(R::Exit, R::ExitImpl) ||
        !has_call(R::Exit, R::ThrowSyncLockExit) ||
        !has_call(R::ExitThreadId, R::ExitImpl) ||
        !has_call(R::ExitThreadId, R::ThrowSyncLockExit) ||
        !has_call(R::TryEnterInlined, R::StateTryLock) ||
        !has_call(R::TryEnterInlined, R::TryEnterSlow) ||
        !has_call(R::StateTryLock, R::StateCompareExchange) ||
        !has_call(R::StateCompareExchange, R::InterlockedCompareExchangeU32) ||
        !has_call(R::StateUnlock, R::InterlockedDecrementU32) ||
        !has_call(R::ThreadIdInitCurrent, R::Kernel32GetCurrentThreadId) ||
        !has_call(R::ThrowSyncLockExit, R::SrLockExitMsg) ||
        !has_call(R::ThrowSyncLockExit, R::SyncLockExCtor) ||
        !has_call(R::LockCctor, R::DetermineMaxSpinCount) ||
        !has_call(R::LockCctor, R::DetermineMinSpinCount)) {
        throw metadata::ParseError{5, 0, "tampered Lock CoreLib call graph"};
    }

    bytes_ += calls_.size() * sizeof(decltype(calls_)::value_type) +
              fields_.size() * sizeof(decltype(fields_)::value_type);
}

}  // namespace novaclr::vm::typed
