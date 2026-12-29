// Only the loaded image owns this snapshot. Values refer to the compact
// task table, its fault table or stable IDs in that image's heap. No plan,
// invocation slot, raw frame or managed address is retained here.
struct DeferredTasks {
    struct Fault {
        uint32_t framework;
        uint32_t message;
        unsigned arity;
        uint32_t parameter;
        uint32_t trace_text;
        uint32_t canceled_task;
        uint32_t cancellation;
        std::optional<uint32_t> hresult;
        bool thrown;
        std::vector<std::pair<uint32_t, uint32_t>> trace;
        uint32_t dispatch_origin = 0;
        size_t dispatch_depth = 0;
        std::vector<uint32_t> instance_boundaries{};
    };
    struct Subscription {
        // A zero parent denotes one shared join registration. Its remaining
        // parents live in TaskValues, in compact task identity space.
        uint32_t parent;
        uint32_t child;
        Type type;
        std::map<uint32_t, Value> fields;
        uint32_t context;
        uint64_t ticket;
    };
    TaskValues values;
    std::map<uint32_t, Value> fields;
    std::vector<uint32_t> asynchronous;
    std::vector<Subscription> subscriptions;
    std::vector<Fault> faults;
    std::set<uint32_t> methods;
};
