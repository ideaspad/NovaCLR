// Included by linked_time_comparer_bind.inc. NullableComparer<U> derives
// from Comparer<Nullable<U>>. Its virtual slot has a substituted signature.
static TimeComparerTarget nullable_order_target(const Module& core, const TimeComparerRequest& request,
                                               uint32_t owner, uint32_t element) {
    using namespace comparer_bind;
    const auto& t = core.tables;
    const auto value = named(core, "System.ValueType", 0x102081);
    const auto object = named(core, "System.Object", 0x102001);
    const auto primitive = named(core, request.integer_name(request.nullable_tag()), 0x102109);
    const auto derived = named(core, "System.Collections.Generic.NullableComparer`1", 0x102101);
    const auto row = derived & mask;
    if (request.argument >> 24 != 1 || request.equality() || (!request.getter() && request.name != "Compare") ||
        element != named(core, "System.Nullable`1", 0x102109) ||
        t.get(2, owner & mask, 3) != (object & mask) * 4 || t.get(2, value & mask, 3) != (object & mask) * 4 ||
        t.get(2, element & mask, 3) != (value & mask) * 4 || t.get(2, primitive & mask, 3) != (value & mask) * 4 ||
        row >= t.count(2) || t.get(2, row, 4) != t.get(2, row + 1, 4))
        unsupported("invalid nullable comparer type identity");
    for (uint32_t i = 1; i <= t.count(9); ++i)
        if (t.get(9, i, 0) == (element & mask)) unsupported("unexpected nullable interface");
    for (uint32_t i = 1; i <= t.count(25); ++i)
        if (t.get(25, i, 0) == row) unsupported("unexpected nullable comparer override");
    // Both open arguments require exactly the non-nullable value constraint.
    for (auto type : {element, derived}) {
        uint32_t parameter = 0;
        for (uint32_t i = 1; i <= t.count(42); ++i) {
            if (t.get(42, i, 2) != (type & mask) * 2) continue;
            if (parameter || t.get(42, i, 0) || t.get(42, i, 1) != 0x18)
                unsupported("invalid nullable type parameter");
            parameter = i;
        }
        bool found = false;
        for (uint32_t i = 1; i <= t.count(44); ++i) {
            if (t.get(44, i, 0) != parameter) continue;
            if (found || t.get(44, i, 1) != (value & mask) * 4) unsupported("invalid nullable constraint");
            found = true;
        }
        if (!parameter || !found) unsupported("missing nullable constraint");
    }
    const auto nullable = [&](Shape& sig) {
        uint32_t type = 0;
        return sig.take({0x15, 0x11}) && sig.type_def(type) && type == element && sig.take({1, 0x13, 0});
    };
    const auto base = t.get(2, row, 3);
    if ((base & 3) != 2 || !(base >> 2) || base >> 2 > t.count(27)) unsupported("missing nullable comparer base");
    Shape spec(core, t.blob(t.get(27, base >> 2, 0)));
    uint32_t actual = 0;
    if (!spec.take({0x15, 0x12}) || !spec.type_def(actual) || actual != owner || !spec.take({1}) ||
        !nullable(spec) || !spec.end()) unsupported("invalid nullable comparer base");

    TimeComparerTarget target;
    target.owner = owner;
    target.element = element;
    target.implementation = derived;
    target.constraint = named(core, request.constraint(), 0x1000a1);
    target.parameter = arity(core, target.constraint, 0, 0x22);
    arity(core, owner, 0);
    if (request.getter()) {
        target.declaration = &unique(core, owner, "get_Default", [&](Shape sig) {
            uint32_t type = 0;
            return sig.take({0, 0, 0x15, 0x12}) && sig.type_def(type) && type == owner && sig.end({1, 0x13, 0});
        }, 0x896);
    } else {
        target.declaration = &unique(core, owner, "Compare", [](Shape sig) {
            return sig.end({0x20, 2, 8, 0x13, 0, 0x13, 0});
        }, 0x5c6);
        target.method = &unique(core, derived, "Compare", [&](Shape sig) {
            return sig.take({0x20, 2, 8}) && nullable(sig) && nullable(sig) && sig.end();
        }, 0xc6);
    }
    return target;
}
