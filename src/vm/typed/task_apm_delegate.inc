// Only Task-backed IAsyncResult and the callback supplied to FromAsync are
// admitted. They are distinct verifier identities even though their storage
// is shared with the task and cooperative scheduler, respectively.
inline constexpr Type apm_result{Kind::AsyncResult};
inline constexpr Type apm_callback{Kind::TaskService, 6};

inline bool apm_listener(const Module& module, uint32_t token, Signature& signature) {
    const auto row = token & 0xffffffu;
    if ((token >> 24) != 27 || !row || row > module.tables.count(27)) return false;
    Shape sig(module, module.tables.blob(module.tables.get(27, row, 0)));
    if (!sig.take({0x15, 0x12})) return false;
    if (sig.runtime("Func`1")) {
        constexpr auto tasks_ns = "System.Threading.Tasks";
        if (!sig.take({1})) return false;
        if (sig.take({0x12}) && sig.runtime("Task", tasks_ns) && sig.end())
            signature = {{Kind::TaskValue}, {}, true};
        else if (sig.take({0x15, 0x12}) && sig.runtime("Task`1", tasks_ns) && sig.end({1, 8}))
            signature = {{Kind::TaskValue, 1}, {}, true};
        else return false;
        return true;
    }
    const bool action = sig.runtime("Action`1");
    if (action || sig.runtime("Func`2")) {
        if (!sig.take({static_cast<uint8_t>(action ? 1 : 2), 0x12}) || !sig.runtime("IAsyncResult") ||
            (action ? !sig.end() : !sig.end({8}))) return false;
        signature = {action ? Type{} : Type{Kind::I32}, {apm_result}, true};
        return true;
    }
    for (uint8_t n = 0; n <= 3; ++n) {
        const auto arity = static_cast<uint8_t>(n + 3);
        if (!sig.runtime("Func`" + std::to_string(arity))) continue;
        if (!sig.take({arity})) return false;
        for (uint8_t i = 0; i < n; ++i) if (!sig.take({8})) return false;
        if (!sig.take({0x12}) || !sig.runtime("AsyncCallback") || !sig.take({0x1c, 0x12}) ||
            !sig.runtime("IAsyncResult") || !sig.end()) return false;
        signature = {apm_result, std::vector<Type>(n, Type{Kind::I32}), true};
        signature.parameters.push_back(apm_callback);
        signature.parameters.push_back({Kind::Object});
        return true;
    }
    return false;
}
