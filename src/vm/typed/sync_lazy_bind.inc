// Resolve Func<T> against a closed TypeSpec. Its declaring T is !0 on Lazy
// and !!0 on LazyInitializer. The bound delegate must retain the exact type.
inline Type lazy_factory(const Module& module, uint8_t tag) {
    const auto& tables = module.tables;
    for (uint32_t row = 1; row <= tables.count(27); ++row) {
        Shape spec(module, tables.blob(tables.get(27, row, 0)));
        if (spec.take({0x15, 0x12}) && spec.runtime("Func`1") && spec.end({1, tag}))
            return {Kind::Delegate, 0x1b000000u | row};
    }
    // A literal null needs no delegate TypeSpec in metadata. In that case
    // accept only an actual null operand, never an unrelated delegate.
    return {Kind::Null};
}

inline bool lazy_binding(const BindingRequest&, Call&) {
    // System.Lazy<T> and System.Lazy<int, int> execute via LinkedLazy CoreLib IL.
    return false;
}
