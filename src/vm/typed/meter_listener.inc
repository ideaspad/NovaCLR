    // An instrument is cached by its meter, closed type and metadata. State
    // objects belong to a single listener/instrument pair, even when null.
    struct MetricInstrument {
        Type type;
        uint32_t meter = 0;
        uint32_t name = 0;
        uint32_t unit = 0;
        uint32_t description = 0;
        std::map<uint32_t, Value> listeners;
        bool retired = false;
    };
    std::vector<MetricInstrument> instruments_;
    std::vector<bool> listener_disposed_;
    std::map<uint32_t, bool> meter_disposed_;
    size_t measurement_states_ = 0;

    void close_meter(uint32_t meter) {
        if (!meter_disposed_.emplace(meter, true).second) return;
        for (auto& entry : instruments_) {
            if (entry.meter != meter) continue;
            // Disposing a meter clears its instrument cache. References to
            // the previous generation still expose their immutable metadata.
            entry.retired = true;
            measurement_states_ -= entry.listeners.size();
            entry.listeners.clear();
        }
    }

    Value measurement_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using Op = metric::Operation;
        const auto op = static_cast<Op>(call.id);
        if (op == Op::Create) {
            if (listener_disposed_.size() >= 4096) site.error(7, "meter listener limit");
            listener_disposed_.push_back(false);
            return {static_cast<uint32_t>(listener_disposed_.size()), Kind::ProcessStartInfo};
        }
        site.nonnull(receiver);
        if (op == Op::Factory) {
            const auto name = args.at(0).bits;
            const auto unit = args.size() < 2 ? 0u : args[1].bits;
            const auto description = args.size() < 3 ? 0u : args[2].bits;
            if (!name) null_serialization_argument("key", site);
            const auto type = call.signature.result;
            for (size_t i = 0; i < instruments_.size(); ++i) {
                const auto& item = instruments_[i];
                if (!item.retired && item.meter == receiver.bits && item.type == type && strings_.equal(item.name, name) &&
                    strings_.equal(item.unit, unit) && strings_.equal(item.description, description))
                    return {static_cast<uint32_t>(i + 1), Kind::ProcessStartInfo};
            }
            if (instruments_.size() >= 4096) site.error(7, "meter instrument limit");
            instruments_.push_back({type, receiver.bits, name, unit, description, {}});
            return {static_cast<uint32_t>(instruments_.size()), Kind::ProcessStartInfo};
        }
        if (call.owner == metric::instrument) {
            const auto& item = instruments_.at(receiver.bits - 1);
            switch (op) {
            case Op::Name: return {item.name, Kind::String};
            case Op::Unit: return {item.unit, Kind::String};
            case Op::Description: return {item.description, Kind::String};
            case Op::Meter: return {item.meter, Kind::ProcessStartInfo};
            case Op::Enabled: return Value::number(!item.listeners.empty());
            case Op::Observable: return Value::number(false); // Only synchronous instruments are projected.
            default: site.error(3, "invalid instrument query");
            }
        }
        const auto id = receiver.bits;
        if (id > listener_disposed_.size()) site.error(3, "invalid meter listener");
        const bool disposed = listener_disposed_[id - 1];
        if (op == Op::Dispose) {
            if (!disposed) {
                listener_disposed_[id - 1] = true;
                for (auto& item : instruments_) measurement_states_ -= item.listeners.erase(id);
            }
            return {};
        }
        const auto instrument = args.at(0).bits;
        if (!instrument || disposed) return {0, call.signature.result.kind};
        auto& item = instruments_.at(instrument - 1);
        if (meter_disposed_.count(item.meter)) return {0, call.signature.result.kind};
        if (op == Op::Enable) {
            const auto state = args.at(1);
            if (state.bits && state.kind != Kind::Object && state.kind != Kind::String &&
                state.kind != Kind::Array && state.kind != Kind::ByteArray && state.kind != Kind::Exception)
                site.error(5, "unsupported measurement state");
            if (!item.listeners.count(id)) {
                if (measurement_states_ >= 16384) site.error(7, "measurement state limit");
                ++measurement_states_;
            }
            item.listeners[id] = state;
            return {};
        }
        if (op != Op::Disable) site.error(3, "invalid meter listener operation");
        const auto found = item.listeners.find(id);
        if (found == item.listeners.end()) return {0, Kind::Object};
        const auto state = found->second;
        item.listeners.erase(found);
        --measurement_states_;
        return state;
    }
