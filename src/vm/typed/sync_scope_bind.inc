inline bool scope_type(const Module& module, uint32_t rid) {
    const auto& tables = module.tables;
    if (!rid || rid > tables.count(1) || tables.string(tables.get(1, rid, 1)) != "Scope" ||
        !tables.string(tables.get(1, rid, 2)).empty()) return false;
    const auto parent = tables.get(1, rid, 0);
    return (parent & 3) == 3 && identity(module, parent >> 2) == Lock;
}

inline bool options_type(const Module& module, uint32_t rid) {
    return assembly_type_ref(module, rid, "NamedWaitHandleOptions", "System.Threading", threading);
}

inline bool scope_binding(const BindingRequest& request, uint32_t family, Call& result) {
    auto sig = request.shape;
    const auto name = request.name;
    const auto row = request.parent >> 3;
    constexpr Type integer{Kind::I32}, scope{Kind::LockScope};
    Type owner{Kind::SyncPrimitive, family};
    const auto bind = [&](Op op, Type output, std::initializer_list<Type> args = {}, bool instance = true) {
        result = {{output, args, instance}, instance ? owner : Type{}, request.token,
                  Builtin::SyncPrimitive, static_cast<uint32_t>(op)};
        return true;
    };
    uint32_t token = 0;
    if (family == ActiveThread) {
        if (name == "get_CurrentThread" && sig.take({0, 0, 0x12}) && sig.type_ref(token) &&
            identity(request.module, token & 0xffffffu) == ActiveThread && sig.end())
            return bind(Op::CurrentThread, owner, {}, false);
        if (name == "get_ManagedThreadId" && sig.end({0x20, 0, 8})) return bind(Op::ManagedId, integer);
        if (name == "get_IsAlive" && sig.end({0x20, 0, 2})) return bind(Op::Alive, integer);
        if (name == "ResetAbort" && sig.end({0, 0, 1})) return bind(Op::ResetAbort, {}, {}, false);
        if ((name == "Resume" || name == "Suspend") && sig.end({0x20, 0, 1})) return bind(Op::Suspend, {});
        if (name == "Abort" || name == "Start" || name == "UnsafeStart") {
            const auto action = name == "Abort" ? Op::Abort : Op::Restart;
            if (sig.end({0x20, 0, 1})) return bind(action, {});
            if (sig.end({0x20, 1, 1, 0x1c})) return bind(action, {}, {{Kind::Object}});
        }
        if (name == "Join" && sig.end({0x20, 1, 2, 8})) return bind(Op::JoinSelf, integer, {integer});
        if (name == "Join" && sig.take({0x20, 1, 2, 0x11}) && sig.runtime("TimeSpan") && sig.end())
            return bind(Op::JoinSelf, integer, {{Kind::TimeSpan}});
        return false;
    }
    if (family == Lock && name == "EnterScope" && sig.take({0x20, 0, 0x11}) && sig.type_ref(token) &&
        scope_type(request.module, token & 0xffffffu) && sig.end()) return bind(Op::EnterScope, scope);
    if (family) return false;
    if (name == "Dispose" && scope_type(request.module, row) && sig.end({0x20, 0, 1})) {
        owner = scope;
        return bind(Op::ReleaseScope, {});
    }
    if (options_type(request.module, row)) {
        owner = {Kind::WaitOptions};
        if (name == "get_CurrentUserOnly" && sig.end({0x20, 0, 2})) return bind(Op::UserOnly, integer);
        if (name == "get_CurrentSessionOnly" && sig.end({0x20, 0, 2})) return bind(Op::SessionOnly, integer);
        if (name == "set_CurrentUserOnly" && sig.end({0x20, 1, 1, 2})) return bind(Op::SetUserOnly, {}, {integer});
        if (name == "set_CurrentSessionOnly" && sig.end({0x20, 1, 1, 2}))
            return bind(Op::SetSessionOnly, {}, {integer});
    }
    return false;
}

inline bool options_constructor(const BindingRequest& request, uint32_t family, Call& result) {
    auto sig = request.shape;
    const auto prefix = family == Mutex ? 1u : 2u;
    const bool short_form = family == Mutex && sig.take({0x20, 2, 1});
    const bool output = !short_form && sig.take({0x20, static_cast<uint8_t>(prefix + 3), 1});
    if (!short_form && !output && !sig.take({0x20, static_cast<uint8_t>(prefix + 2), 1})) return false;
    Signature ctor{{}, {}, true};
    if (!short_form) {
        if (!consume(sig, family == KernelSemaphore ? Integer : Boolean) ||
            (prefix == 2 && !consume(sig, family == EventHandle ? Mode : Integer))) return false;
        ctor.parameters.assign(prefix, Type{Kind::I32});
    }
    uint32_t token = 0;
    if (!sig.take({0x0e, 0x11}) || !sig.type_ref(token) ||
        !options_type(request.module, token & 0xffffffu) || (output && !sig.take({0x10, 2})) ||
        !sig.end()) return false;
    ctor.parameters.push_back({Kind::String});
    ctor.parameters.push_back({Kind::WaitOptions});
    if (output) ctor.parameters.push_back({Kind::ByRef, 2});
    result = {ctor, {Kind::SyncPrimitive, family}, request.token, Builtin::SyncPrimitive, 0};
    return true;
}
