// Included by linked_time_comparer_bind.inc. Validate the generic slot
// independently of the abstract Comparer<T> method and its reuse-slot body.
void validate_order_interface(const Module& core, uint32_t face, const TimeComparerTarget& target) {
    using namespace comparer_bind;
    const auto& t = core.tables;
    if (face != named(core, "System.Collections.Generic.IComparer`1", 0x1000a1) ||
        t.get(2, face & mask, 3) || !target.declaration || !target.method)
        unsupported("invalid generic ordering interface");
    arity(core, face, 0, 0x22);
    unique(core, face, "Compare", [](Shape sig) { return sig.end({0x20, 2, 8, 0x13, 0, 0x13, 0}); }, 0x5c6);
    const auto owner = target.owner & mask;
    const auto derived = target.implementation & mask;
    uint32_t matches = 0;
    for (uint32_t i = 1; i <= t.count(9); ++i) {
        const auto type = t.get(9, i, 0);
        if (type != owner && type != derived) continue;
        const auto coded = t.get(9, i, 1);
        if ((coded & 3) == 0) continue;
        if (type != owner || !instance(core, coded, face)) unsupported("unexpected comparer interface");
        ++matches;
    }
    if (matches != 1) unsupported("invalid comparer interface map");

    // Only the non-generic bridge has an explicit MethodImpl in CoreLib.
    const auto legacy = named(core, "System.Collections.IComparer", 0x1000a1);
    const auto& slot = unique(core, legacy, "Compare", [](Shape sig) { return sig.end({0x20, 2, 8, 0x1c, 0x1c}); }, 0x5c6);
    for (uint32_t i = 1; i <= t.count(25); ++i) {
        const auto type = t.get(25, i, 0);
        if (type == derived || (type == owner && t.get(25, i, 2) != (slot.token & mask) * 2))
            unsupported("ambiguous comparer override");
    }
}

// A local class must implement this exact closed interface. Its public
// implicit implementation or explicit MethodImpl is an ordinary MethodDef,
// planned and verified the same way as directly called local methods.
uint32_t order_implementation(const Module& module, Type receiver, uint32_t owner) {
    using namespace comparer_bind;
    const auto found = module.classes.find(owner);
    if (owner >> 24 != 2 || found == module.classes.end()) return 0;
    const auto& info = found->second;
    if (!info.instance_supported || !info.sealed || info.generic || info.abstract ||
        info.value_type || info.is_interface || !info.extends_object) return 0;
    const auto tag = integer_order_tag(receiver);
    const auto element = local_comparer_owner(receiver);
    const auto nullable = nullable_order_tag(receiver);
    if (!tag && !nullable && (!element || (receiver.token & 1) || !enum_storage_tag(module, element))) return 0;
    const auto argument = [&](Shape& shape) {
        uint32_t actual = 0;
        if (nullable)
            return shape.take({0x15, 0x11}) && shape.runtime("Nullable`1") && shape.take({1, nullable});
        return tag ? shape.take({tag}) : shape.take({0x11}) && shape.type_def(actual) && actual == element;
    };
    const auto& t = module.tables;
    const auto rid = owner & mask;
    uint32_t spec = 0;
    for (uint32_t i = 1; i <= t.count(9); ++i) {
        if (t.get(9, i, 0) != rid) continue;
        const auto coded = t.get(9, i, 1);
        if ((coded & 3) != 2 || !(coded >> 2) || coded >> 2 > t.count(27)) continue;
        Shape shape(module, t.blob(t.get(27, coded >> 2, 0)));
        if (!shape.take({0x15, 0x12}) || !shape.runtime("IComparer`1", TimeComparerRequest::ns) ||
            !shape.take({1}) || !argument(shape) || !shape.end()) continue;
        if (spec) unsupported("duplicate ordering interface");
        spec = coded >> 2;
    }
    if (!spec) return 0;
    const auto accepts = [&](Shape sig) {
        return sig.take({0x20, 2, 8}) && argument(sig) && argument(sig) && sig.end();
    };
    uint32_t implementation = 0;
    for (uint32_t i = 1; i <= t.count(25); ++i) {
        if (t.get(25, i, 0) != rid) continue;
        const auto declaration = t.get(25, i, 2);
        const auto body = t.get(25, i, 1);
        TimeComparerRequest site;
        if (!(declaration & 1) || (body & 1) || implementation ||
            !site.read(module, 0x0a000000u | (declaration >> 1)) || !order_interface(module, site) ||
            site.receiver != receiver || t.get(10, declaration >> 1, 0) != (spec * 8 + 4))
            unsupported("unsupported ordering MethodImpl");
        const auto& method = definition(module.image, 0x06000000u | (body >> 1));
        if (module.owners.at(method.token) != owner || method.flags != 0x1e1 ||
            method.impl_flags || !method.il_size || !accepts(Shape(module, t.blob(t.get(6, body >> 1, 4)))))
            unsupported("invalid ordering MethodImpl");
        implementation = method.token;
    }
    if (implementation) return implementation;
    return unique(module, owner, "Compare", accepts, 0x1e6).token;
}
