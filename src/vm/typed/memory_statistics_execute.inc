// Snapshots are copied into this execution. A later GC updates the
    // storage history without mutating any existing managed value or view.
    std::vector<MemoryReport> memory_reports_;

    // A ReadOnlySpan<TimeSpan> may refer to a GC snapshot or a user array.
    // The two invocation-local pools have independent, overlapping IDs.
    static constexpr uint32_t duration_array = static_cast<uint32_t>(Kind::TimeSpan);

    uint32_t report_length(Value view, Location site) const {
        uint32_t capacity = 0;
        if (view.kind == Kind::PauseView && view.high == duration_array) {
            capacity = span_array_length({Kind::PauseView}, view.bits, site);
        } else {
            if (view.high || view.bits > memory_reports_.size()) site.error(3, "invalid GC report backing");
            if (view.bits) capacity = view.kind == Kind::GenerationView ? 5u : 2u;
        }
        if (view.index > capacity || view.count > capacity - view.index)
            site.error(3, "invalid GC report slice");
        return view.count;
    }

    Value memory_element(Value address) const {
        if (address.kind == Kind::GenerationItem)
            return {address.bits, Kind::GenerationRecord, address.index};
        if (address.high == duration_array)
            return timespans_.at(address.bits - 1).at(address.index);
        const auto& report = memory_reports_.at(address.bits - 1);
        return Value::from({Kind::TimeSpan, address.index ? 0 : report.pause_ticks});
    }

    Value memory_statistics(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using Op = MemoryStatOp;
        const auto op = static_cast<Op>(call.id);
        if (op == Op::Snapshot) {
            const auto& snapshot = storage_.memory_report(args.empty() ? 0 : args.front().bits);
            if (memory_reports_.size() >= 8192) site.error(7, "GC memory snapshot limit");
            memory_reports_.push_back(snapshot);
            return {static_cast<uint32_t>(memory_reports_.size()), Kind::MemoryReport};
        }
        const auto value = receiver.kind == Kind::GenerationItem
            ? memory_element(receiver) : slot(receiver, site);
        if (value.kind != call.owner.kind) site.error(3, "wrong GC report receiver");
        if (value.kind == Kind::GenerationView || value.kind == Kind::PauseView) {
            if (value.high == duration_array)
                site.error(5, "duration array access requires linked CoreLib");
            // Three generations and two separate large/pinned heap categories.
            // This nonmoving heap has no segregated LOH/POH. There is only one
            // pause for a synchronous collection and no concurrent second pause.
            const bool generations = value.kind == Kind::GenerationView;
            const auto length = report_length(value, site);
            if (op == Op::Length) return {length};
            if (op == Op::Empty) return Value::number(!length);
            if (op != Op::Item) site.error(3, "invalid memory statistics view operation");
            const auto index = args.at(0).bits;
            if (index >= length) site.error(6, "System.IndexOutOfRangeException");
            return {value.bits, generations ? Kind::GenerationItem : Kind::PauseItem,
                    value.index + index, 0, true};
        }
        const auto wide = [](uint64_t n) { return Value::from({Kind::I64, n}); };
        if (value.kind == Kind::GenerationRecord) {
            if (!value.bits || value.index > gc::Heap::max_generation) return wide(0);
            const auto& info = memory_reports_.at(value.bits - 1).sweep;
            if (op == Op::SizeBefore) return wide(info.before.at(value.index));
            if (op == Op::SizeAfter) return wide(info.after.at(value.index));
            // Each object owns a contiguous payload with no interior holes.
            if (op == Op::FragmentationBefore || op == Op::FragmentationAfter) return wide(0);
            site.error(3, "invalid generation operation");
        }
        if (!value.bits) site.error(6, "System.NullReferenceException");
        const auto& info = memory_reports_.at(value.bits - 1);
        switch (op) {
        case Op::Index: return wide(info.index);
        case Op::Generation: return {info.generation};
        case Op::Size: return wide(info.heap_size);
        case Op::Fragmented: return wide(0);
        case Op::Committed: return wide(info.sweep.committed);
        case Op::Available: return wide(info.available);
        case Op::Promoted: return wide(info.sweep.promoted);
        case Op::Pinned: return wide(info.sweep.pinned);
        case Op::Pending: return wide(info.pending);
        case Op::Compacted: case Op::Concurrent: return Value::number(0);
        case Op::Percent: {
            uint64_t bits;
            std::memcpy(&bits, &info.pause_percent, sizeof(bits));
            return Value::from({Kind::F64, bits});
        }
        case Op::Generations: return {value.bits, Kind::GenerationView, 0, 0, true, 5};
        case Op::Pauses: return {value.bits, Kind::PauseView, 0, 0, true, 2};
        default: site.error(3, "invalid memory statistics operation");
        }
    }
