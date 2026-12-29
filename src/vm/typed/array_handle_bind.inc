// Closed generic handle calls retain !0 inside the MemberRef signature.
namespace array_handle {
namespace {

constexpr Type i32{Kind::I32};
constexpr Type pointer{sizeof(void*) == 8 ? Kind::I64 : Kind::I32};
constexpr Type array{Kind::Array};

std::string_view owner_name(Type type) {
    return type == strong ? "GCHandle`1" : type == pinned ? "PinnedGCHandle`1" : "WeakGCHandle`1";
}

Type closed_owner(const Module& module, uint32_t rid) {
    const auto& tables = module.tables;
    if (!rid || rid > tables.count(27)) return {};
    Shape parent(module, tables.blob(tables.get(27, rid, 0)));
    if (!parent.take({0x15, 0x11})) return {};
    for (const auto type : {strong, pinned, weak}) {
        auto s = parent;
        if (s.runtime(owner_name(type), interop) && s.end({1, 0x1d, 8})) return type;
    }
    return {};
}

Call method(Type owner, uint32_t token, Op op, Type out, std::vector<Type> args = {}, bool instance = true) {
    return {{out, std::move(args), instance}, owner, token, Builtin::GCCollect, static_cast<uint32_t>(op)};
}

bool overrides(Type owner, uint32_t token, std::string_view name, Shape sig, Call& result) {
    if (name == "GetHashCode" && sig.end({0x20, 0, 8})) {
        result = method(owner, token, Op::Hash, i32);
        return true;
    }
    if (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})) {
        result = method(owner, token, Op::ObjectEquals, i32, {{Kind::Object}});
        return true;
    }
    return false;
}

}  // namespace

bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || (request.parent & 7u) != 4) return false;
    const auto type = closed_owner(request.module, request.parent >> 3);
    if (type.kind != Kind::GCHandle) return false;
    const auto name = request.name;
    const auto token = request.token;
    auto sig = request.shape;
    const auto self = [&]() {
        return sig.take({0x15, 0x11}) && sig.runtime(owner_name(type), interop) && sig.take({1, 0x13, 0});
    };
    if (name == ".ctor" && type != weak && sig.end({0x20, 1, 1, 0x13, 0}))
        result = method(type, token, Op::Construct, {}, {array});
    else if (name == ".ctor" && type == weak && sig.end({0x20, 2, 1, 0x13, 0, 2}))
        result = method(type, token, Op::AllocateWeak, {}, {array, i32});
    else if (name == "Dispose" && sig.end({0x20, 0, 1}))
        result = method(type, token, Op::Dispose, {});
    else if (name == "get_IsAllocated" && sig.end({0x20, 0, 2}))
        result = method(type, token, Op::Allocated, i32);
    else if (name == "get_Target" && type != weak && sig.end({0x20, 0, 0x13, 0}))
        result = method(type, token, Op::Get, array);
    else if (name == (type == weak ? "SetTarget" : "set_Target") && sig.end({0x20, 1, 1, 0x13, 0}))
        result = method(type, token, Op::Set, {}, {array});
    else if (name == "TryGetTarget" && type == weak && sig.end({0x20, 1, 2, 0x10, 0x13, 0}))
        result = method(type, token, Op::TryGet, i32, {{Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Array)}});
    else if (name == "ToIntPtr" && sig.take({0, 1, 0x18}) && self() && sig.end())
        result = method(type, token, Op::ToPointer, pointer, {type}, false);
    else if (name == "FromIntPtr" && sig.take({0, 1}) && self() && sig.end({0x18}))
        result = method(type, token, Op::FromPointer, type, {pointer}, false);
    else if (name == "Equals" && sig.take({0x20, 1, 2}) && self() && sig.end())
        result = method(type, token, Op::Equals, i32, {type});
    else return overrides(type, token, name, request.shape, result);
    return true;
}

bool constrained(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& t = module.tables;
    const auto rid = token & 0xffffffu;
    if (constraint >> 24 != 0x1b || token >> 24 != 0x0a || !rid || rid > t.count(10)) return false;
    const auto type = closed_owner(module, constraint & 0xffffffu);
    const auto parent = t.get(10, rid, 0);
    if (type.kind != Kind::GCHandle || (parent & 7u) != 1) return false;
    const auto name = t.string(t.get(10, rid, 1));
    Shape sig(module, t.blob(t.get(10, rid, 2)));
    if (name == "Dispose" && runtime_type(module, parent >> 3, "IDisposable") && sig.end({0x20, 0, 1})) {
        result = method(type, token, Op::Dispose, {});
        return true;
    }
    return runtime_type(module, parent >> 3, "Object") && overrides(type, token, name, sig, result);
}

}  // namespace array_handle
