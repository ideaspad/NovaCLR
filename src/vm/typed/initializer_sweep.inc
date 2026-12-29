// Only the execution boundary is safe for pruning. While user code is still
// running a removed entry can be held in a local, reattached or rethrown.
// Canonical identities and individual snapshot slots are both significant:
// a rethrow copies a cause into another graph but shares its mutable Data.
void prune_initializer_links(StaticState& state) {
    if (!state.heap || !state.heap->initializer_links_changed) return;
    auto& heap = *state.heap;
    using Graph = std::shared_ptr<const InitializationFailure>;
    struct Trace {
        Graph graph;
        std::vector<uint32_t> slots; // marked, then remapped to compact one-based positions
    };
    using Node = std::pair<Trace*, uint32_t>;
    std::map<const InitializationFailure*, Trace> graphs;
    std::map<uint64_t, Node> origins;
    std::vector<Node> todo;
    std::vector<uint64_t> identities;
    std::set<uint64_t> live, actual;
    const auto mark = [&](Trace& trace, uint32_t slot) {
        if (!slot || trace.slots.at(slot)) return;
        trace.slots[slot] = 1;
        todo.emplace_back(&trace, slot);
    };
    const auto index = [&](const Graph& graph, uint32_t owner) {
        auto [it, added] = graphs.try_emplace(graph.get());
        if (!added) return;
        auto& trace = it->second;
        trace.graph = graph;
        trace.slots.resize(graph->causes.size() + 1);
        for (size_t i = 0; i < graph->causes.size(); ++i) {
            const auto key = graph->causes[i].initializer_key;
            if ((key >> 32) != owner) continue;
            // A late graph can itself include a copy from an older one.
            if (owner == payload_owner &&
                heap.initializer_payloads.at(static_cast<uint32_t>(key) - 1) != graph) continue;
            origins.emplace(key, Node{&trace, static_cast<uint32_t>(i + 1)});
        }
        if (owner != payload_owner) {
            identities.push_back(owner);
            if (!graph->causes.empty()) mark(trace, 1);
        }
    };
    for (const auto& entry : state.failures) {
        if (entry.second->error.status == 6) index(entry.second, entry.first);
    }
    for (const auto& graph : heap.initializer_payloads) {
        if (graph) index(graph, payload_owner);
    }
    while (!todo.empty() || !identities.empty()) {
        if (!todo.empty()) {
            const auto [trace, slot] = todo.back();
            todo.pop_back();
            const auto& cause = trace->graph->causes.at(slot - 1);
            identities.push_back(cause.initializer_key);
            if (cause.actual_key) actual.insert(cause.actual_key);
            mark(*trace, cause.inner);
            mark(*trace, cause.wrapped);
            for (auto child : cause.children) mark(*trace, child);
            continue;
        }
        const auto key = identities.back();
        identities.pop_back();
        if (!live.insert(key).second) continue;
        if (key >> 32) {
            const auto origin = origins.at(key);
            mark(*origin.first, origin.second);
        }
        const auto details = heap.initializer_details.find(key);
        if (details != heap.initializer_details.end()) {
            for (const auto& link : details->second.links) identities.push_back(link.key);
        }
    }

    // Build replacements before publishing any changes. Preserve identity
    // keys even if a surviving node moves to another local slot.
    size_t nodes = 0, text = 0;
    for (auto& entry : graphs) {
        auto& trace = entry.second;
        const auto& causes = trace.graph->causes;
        uint32_t retained = 0;
        size_t original_nodes = 0;
        for (size_t i = 0; i < causes.size(); ++i) {
            original_nodes += causes[i].node_charge;
            if (trace.slots[i + 1]) trace.slots[i + 1] = ++retained;
            else text += causes[i].text_charge;
        }
        if (retained == causes.size()) continue;
        auto replacement = std::make_shared<InitializationFailure>();
        replacement->error = trace.graph->error;
        replacement->origin = trace.graph->origin;
        replacement->causes.reserve(retained);
        // Two parents can share a child. If either is dropped the surviving
        // parent no longer owes a duplicate edge, regardless of capture order.
        std::vector<bool> referenced(retained + 1);
        size_t surviving_nodes = 0;
        for (size_t i = 0; i < causes.size(); ++i) {
            if (!trace.slots[i + 1]) continue;
            auto& cause = replacement->causes.emplace_back(causes[i]);
            cause.node_charge = 1;
            const auto remap = [&](uint32_t child) {
                const auto slot = trace.slots.at(child);
                if (slot && referenced[slot]) ++cause.node_charge;
                referenced[slot] = true;
                return slot;
            };
            if (cause.children.empty() || cause.children.front() != cause.inner)
                cause.inner = remap(cause.inner);
            else cause.inner = trace.slots.at(cause.inner);
            cause.wrapped = remap(cause.wrapped);
            for (auto& child : cause.children) child = remap(child);
            surviving_nodes += cause.node_charge;
        }
        if (surviving_nodes > original_nodes) throw std::out_of_range("initializer charge growth");
        nodes += original_nodes - surviving_nodes;
        trace.graph = std::move(replacement);
    }
    for (const auto& entry : heap.initializer_details) {
        if (live.count(entry.first)) continue;
        nodes += entry.second.data.size() + entry.second.links.size();
        text += entry.second.text;
    }
    if (nodes > state.failure_nodes || text > state.failure_text)
        throw std::out_of_range("initializer charge underflow");
    auto& payloads = heap.initializer_payloads;
    auto& free = heap.free_payloads;
    free.reserve(payloads.size());
    free.clear();
    for (size_t i = 0; i < payloads.size(); ++i) {
        const auto key = (uint64_t{payload_owner} << 32) | (i + 1);
        if (live.count(key)) payloads[i] = graphs.at(payloads[i].get()).graph;
        else {
            payloads[i].reset();
            // A surviving ActualValue alias can still own this numeric key.
            if (!actual.count(key)) free.push_back(static_cast<uint32_t>(i + 1));
        }
    }
    for (auto& entry : state.failures) {
        if (entry.second->error.status == 6) entry.second = graphs.at(entry.second.get()).graph;
    }
    for (auto it = heap.initializer_details.begin(); it != heap.initializer_details.end();) {
        if (!live.count(it->first)) it = heap.initializer_details.erase(it);
        else ++it;
    }
    for (auto it = heap.initializer_values.begin(); it != heap.initializer_values.end();) {
        if (!actual.count(it->first)) it = heap.initializer_values.erase(it);
        else ++it;
    }
    state.failure_nodes -= nodes;
    state.failure_text -= text;
    heap.initializer_links_changed = false;
}
