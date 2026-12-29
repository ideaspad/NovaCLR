inline bool ensure_binding(const BindingRequest& request, Call& result) {
    if (!request.instantiated || request.method_arity != 1 || request.name != "EnsureInitialized" ||
        request.forwarding_exception || request.int_comparer || (request.parent & 7) != 1 ||
        !assembly_type_ref(request.module, request.parent >> 3, "LazyInitializer", "System.Threading", threading))
        return false;
    const auto tag = request.method_argument_tag;
    if (tag != 8 && tag != 0x1c && tag != 0x0e) return false;
    constexpr Type reference{Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)};
    const Type output{tag == 8 ? Kind::I32 : tag == 0x1c ? Kind::Object : Kind::String};
    const Type input = tag == 8 ? Type{Kind::ByRef} : tag == 0x1c ? reference : Type{Kind::ReferenceAddress};
    auto sig = request.shape;
    if (!sig.take({0x10, 1})) return false;
    uint8_t count = 1;
    while (count <= 4 && !sig.take({count, 0x1e, 0, 0x10, 0x1e, 0})) ++count;
    if (count > 4) return false;
    Signature signature{output, {input}, false};
    const bool flag = sig.take({0x10, 2});
    if (flag) signature.parameters.push_back({Kind::ByRef, 2});
    if (!flag && tag == 8) return false;
    const bool gate = sig.take({0x10, 0x1c});
    if (flag && !gate) return false;
    if (gate) signature.parameters.push_back(reference);
    const bool callback = sig.take({0x15, 0x12});
    if (callback) {
        if (!sig.runtime("Func`1") || !sig.take({1, 0x1e, 0})) return false;
        const auto type = lazy_factory(request.module, tag);
        signature.parameters.push_back(type);
    } else if (tag == 0x0e || (gate && !flag)) {
        return false;
    }
    if (signature.parameters.size() != count || !sig.end()) return false;
    const auto op = flag ? (callback ? Op::EnsureFlagFactory : Op::EnsureFlag) :
                    gate ? Op::EnsureLocked : callback ? Op::EnsureFactory : Op::EnsureObject;
    result = {signature, {}, request.token, Builtin::SyncPrimitive, static_cast<uint32_t>(op)};
    return true;
}
