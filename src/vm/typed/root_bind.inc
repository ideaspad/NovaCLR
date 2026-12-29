namespace root_bind {

// A closed delegate argument must have the same complete encoding as the
// TypeSpec used for construction and invocation. Do not project its parameters
// to stack kinds: e.g. Action<uint> is not an alias for Action<int>.
static bool weak_delegate(Shape& arg, Type& result) {
    const auto& module = arg.module();
    auto named = arg;
    if (named.take({0x12})) {
        uint32_t token;
        if ((!named.type_def(token) && !named.type_ref(token)) ||
            module.type(token) != Type{Kind::Delegate, token}) return false;
        arg.commit(named);
        result = {Kind::WeakTarget, delegate_tag | token};
        return true;
    }
    if (!named.take({0x15, 0x12})) return false;
    const auto& t = module.tables;
    for (uint32_t row = 1; row <= t.count(27); ++row) {
        const auto blob = t.blob(t.get(27, row, 0));
        if (blob.size < 5 || blob.size > arg.remaining()) continue;
        auto candidate = arg;
        const auto* bytes = module.image.bytes.data() + blob.offset;
        size_t matched = 0;
        while (matched < blob.size && candidate.take({bytes[matched]})) ++matched;
        if (matched != blob.size) continue;
        const auto token = 0x1b000000u | row;
        Signature invocation;
        if (!delegate_invocation(module, token, invocation)) continue;
        arg.commit(candidate);
        result = {Kind::WeakTarget, delegate_tag | token};
        return true;
    }
    return false;
}

bool closed(Shape& sig, Type& result) {
    if (!sig.take({0x15, 0x12})) return false;
    auto candidate = sig;
    if (candidate.runtime("WeakReference`1") && candidate.take({1})) {
        if (candidate.take({0x1c})) result = object_ref;
        else if (candidate.take({0x0e})) result = string_ref;
        else if (candidate.take({0x1d, 8})) result = array_ref;
        else if (candidate.take({0x1d, 0x1c})) result = object_array_ref;
        else if (candidate.take({0x1d, 9})) result = u32_array_ref;
        else if (candidate.take({0x1d, 12})) result = single_array_ref;
        else if (auto nested = candidate; nested.take({0x12}) && nested.runtime("WeakReference")) {
            candidate.commit(nested);
            result = weak_ref;
        } else if (const auto item = candidate.closed_local_reference(); item != Type{}) {
            result = {Kind::WeakTarget, item.token};
        } else if (!weak_delegate(candidate, result)) {
            uint32_t token;
            if (!candidate.take({0x12}) || !candidate.type_def(token)) return false;
            const auto& module = candidate.module();
            const auto found = module.classes.find(token);
            if (found == module.classes.end() || !found->second.instance_supported ||
                found->second.generic || (found->second.abstract && found->second.sealed) ||
                module.type(token) != Type{Kind::Object, token}) return false;
            result = {Kind::WeakTarget, token};
        }
        sig.commit(candidate);
        return true;
    }
    if (!sig.runtime("ConditionalWeakTable`2", "System.Runtime.CompilerServices") || !sig.take({2})) return false;
    if (sig.take({0x1c, 0x1c})) result = object_table;
    else if (sig.take({0x1d, 8, 0x1d, 8})) result = array_table;
    else return false;
    return true;
}

bool constrained(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& t = module.tables;
    const auto rid = token & 0xffffffu;
    if (constraint >> 24 == 1 && token >> 24 == 0x0a && rid && rid <= t.count(10) &&
        runtime_type(module, constraint & 0xffffffu, "GCHandle", "System.Runtime.InteropServices")) {
        const auto owner = t.get(10, rid, 0);
        if ((owner & 7u) != 1 || !runtime_type(module, owner >> 3, "Object")) return false;
        Shape shape(module, t.blob(t.get(10, rid, 2)));
        const auto name = t.string(t.get(10, rid, 1));
        if (name == "GetHashCode" && shape.end({0x20, 0, 8})) {
            result = {{{Kind::I32}, {}, true}, {Kind::GCHandle}, token, Builtin::RootOperation,
                      static_cast<uint32_t>(Op::HandleHash)};
            return true;
        }
        if (name == "Equals" && shape.end({0x20, 1, 2, 0x1c})) {
            result = {{{Kind::I32}, {{Kind::Object}}, true}, {Kind::GCHandle}, token, Builtin::RootOperation,
                      static_cast<uint32_t>(Op::HandleEqualsObject)};
            return true;
        }
        return false;
    }
    if (constraint >> 24 != 1 || !runtime_type(module, constraint & 0xffffffu, "DependentHandle", "System.Runtime") ||
        token >> 24 != 0x0a || !rid || rid > t.count(10)) return false;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "IDisposable") ||
        t.string(t.get(10, rid, 1)) != "Dispose" || !Shape(module, t.blob(t.get(10, rid, 2))).end({0x20, 0, 1}))
        return false;
    result = {{{}, {}, true}, dependent, token, Builtin::RootOperation, static_cast<uint32_t>(Op::Dispose)};
    return true;
}

// A null factory may not have a corresponding TypeSpec. In that case
// permit only a null literal, never an arbitrary delegate or object.
static Type callback_type(const Module& module, Type item, uint32_t callback, bool stateful) {
    const auto& t = module.tables;
    for (uint32_t row = 1; row <= t.count(27); ++row) {
        Shape shape(module, t.blob(t.get(27, row, 0)));
        uint32_t type;
        if (!shape.take({0x15, 0x12}) || !shape.type_ref(type) || type != callback) continue;
        if (stateful ? !shape.take({3}) : !shape.take({2})) continue;
        const auto element_type = [&]() {
            return item.kind == Kind::Array ? shape.take({0x1d, 8}) : shape.take({0x1c});
        };
        if (element_type() && (!stateful || shape.take({8})) && element_type() && shape.end())
            return {Kind::Delegate, 0x1b000000u | row};
    }
    return {Kind::Null};
}

bool bind(const BindingRequest& request, Call& result) {
    const bool stateful = request.instantiated;
    if (stateful && (request.name != "GetOrAdd" || request.method_arity != 1 ||
                     request.method_argument_tag != 8 || (request.parent & 7u) != 4)) return false;
    constexpr Type object{Kind::Object}, i32{Kind::I32};
    auto s = request.shape;
    const auto name = request.name;
    Type owner;
    if (request.runtime_owner("DependentHandle", "System.Runtime")) owner = dependent;
    else if (request.runtime_owner("WeakReference")) owner = untyped;
    else if (name == "GetGeneration" && request.runtime_owner("GC") &&
             s.take({0, 1, 8, 0x12}) && s.runtime("WeakReference") && s.end()) {
        result = {{i32, {untyped}, false}, {}, request.token, Builtin::RootOperation,
                  static_cast<uint32_t>(Op::Generation)};
        return true;
    } else {
        const auto rid = request.parent >> 3;
        const auto& t = request.module.tables;
        if ((request.parent & 7u) != 4 || !rid || rid > t.count(27)) return false;
        Shape shape(request.module, t.blob(t.get(27, rid, 0)));
        if (!closed(shape, owner) || !shape.end()) return false;
    }
    const auto method = [&](Op op, Type out, std::initializer_list<Type> args = {}) {
        result = {{out, std::vector<Type>(args), true}, owner, request.token, Builtin::RootOperation,
                  static_cast<uint32_t>(op)};
        return true;
    };
    if (stateful) {
        uint32_t callback;
        if (owner.kind != Kind::WeakTable || !s.take({0x30, 1, 3, 0x13, 1, 0x13, 0, 0x15, 0x12}) ||
            !s.runtime("Func`3", "System", &callback) || !s.end({3, 0x13, 0, 0x1e, 0, 0x13, 1, 0x1e, 0}))
            return false;
        const auto key = element(owner);
        return method(Op::StatefulFactory, key, {key, callback_type(request.module, key, callback, true), i32});
    }
    if (owner == dependent) {
        if (name == ".ctor" && s.end({0x20, 2, 1, 0x1c, 0x1c})) return method(Op::NewDependent, {}, {object, object});
        if (name == "get_IsAllocated" && s.end({0x20, 0, 2})) return method(Op::Allocated, i32);
        if (name == "Dispose" && s.end({0x20, 0, 1})) return method(Op::Dispose, {});
        if (name == "get_Target" && s.end({0x20, 0, 0x1c})) return method(Op::GetPrimary, object);
        if (name == "get_Dependent" && s.end({0x20, 0, 0x1c})) return method(Op::GetSecondary, object);
        if (name == "set_Target" && s.end({0x20, 1, 1, 0x1c})) return method(Op::SetPrimary, {}, {object});
        if (name == "set_Dependent" && s.end({0x20, 1, 1, 0x1c})) return method(Op::SetSecondary, {}, {object});
        return false;
    }
    const auto item = element(owner);
    const Type address{Kind::ReferenceAddress,
        owner == string_ref ? 0u :
        local_reference(owner) || delegate_reference(owner) ? item.token : static_cast<uint32_t>(item.kind)};
    if (owner.kind == Kind::WeakTarget) {
        if (owner == untyped) {
            if (name == ".ctor" && s.end({0x20, 1, 1, 0x1c})) return method(Op::NewWeak, {}, {object});
            if (name == ".ctor" && s.end({0x20, 2, 1, 0x1c, 2})) return method(Op::NewWeak, {}, {object, i32});
            if (name == "get_IsAlive" && s.end({0x20, 0, 2})) return method(Op::Alive, i32);
            if (name == "get_TrackResurrection" && s.end({0x20, 0, 2})) return method(Op::Tracks, i32);
            if (name == "get_Target" && s.end({0x20, 0, 0x1c})) return method(Op::GetTarget, object);
            if (name == "set_Target" && s.end({0x20, 1, 1, 0x1c})) return method(Op::SetTarget, {}, {object});
            return false;
        }
        if (name == ".ctor" && s.end({0x20, 1, 1, 0x13, 0})) return method(Op::NewWeak, {}, {item});
        if (name == ".ctor" && s.end({0x20, 2, 1, 0x13, 0, 2})) return method(Op::NewWeak, {}, {item, i32});
        if (name == "SetTarget" && s.end({0x20, 1, 1, 0x13, 0})) return method(Op::SetTarget, {}, {item});
        if (name == "TryGetTarget" && s.end({0x20, 1, 2, 0x10, 0x13, 0})) return method(Op::TryGet, i32, {address});
        return false;
    }
    if (name == ".ctor" && s.end({0x20, 0, 1})) return method(Op::NewTable, {});
    if (name == "Clear" && s.end({0x20, 0, 1})) return method(Op::Clear, {});
    if (name == "Remove" && s.end({0x20, 1, 2, 0x13, 0})) return method(Op::Remove, i32, {item});
    if (name == "GetOrCreateValue" && owner == object_table && s.end({0x20, 1, 0x13, 1, 0x13, 0}))
        return method(Op::GetOrCreate, item, {item});
    if ((name == "TryGetValue" || name == "Remove") && s.end({0x20, 2, 2, 0x13, 0, 0x10, 0x13, 1}))
        return method(name == "Remove" ? Op::RemoveOut : Op::Find, i32, {item, address});
    if (name == "GetOrAdd" && s.end({0x20, 2, 0x13, 1, 0x13, 0, 0x13, 1}))
        return method(Op::GetOrAdd, item, {item, item});
    if ((name == "GetOrAdd" || name == "GetValue") && s.take({0x20, 2, 0x13, 1, 0x13, 0, 0x15, 0x12})) {
        uint32_t callback;
        if (!s.type_ref(callback) || !s.end({2, 0x13, 0, 0x13, 1})) return false;
        if (name == "GetValue" ? !table_value_callback(request.module, callback)
                               : !runtime_type(request.module, callback & 0xffffffu, "Func`2")) return false;
        return method(Op::Factory, item, {item, callback_type(request.module, item, callback, false)});
    }
    if (name == "TryAdd" && s.end({0x20, 2, 2, 0x13, 0, 0x13, 1}))
        return method(Op::TryAdd, i32, {item, item});
    if ((name == "Add" || name == "AddOrUpdate") && s.end({0x20, 2, 1, 0x13, 0, 0x13, 1}))
        return method(name == "Add" ? Op::Add : Op::Update, {}, {item, item});
    return false;
}

}  // namespace root_bind
