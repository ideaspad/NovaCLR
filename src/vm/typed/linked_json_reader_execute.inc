    // The existing scanner owns committed prefixes, token positions and stack
    // storage. Constructors and private setters stage their own fields until
    // the outer caller may observe a complete value.
    struct JsonReaderWrite {
        uint32_t frame = 0;
        uint32_t slot = 0;
        uint32_t assigned = 0;
        std::array<Value, json_reader_count> fields{};
    };
    std::unique_ptr<JsonReaderWrite> json_reader_write_;

    std::string json_reader_input(const Value& bytes, Location site, bool comparison = false) {
        if (bytes.frame || (bytes.stack_backed && !comparison))
            site.error(5, "JSON reader requires managed byte storage");
        if (bytes.count > 1048576) site.error(7, "JSON byte input limit");
        std::string data(bytes.count, 0);
        for (uint32_t j = 0; j < bytes.count; ++j)
            data[j] = static_cast<char>(bytes.stack_backed ? blocks_.read(bytes.bits, bytes.index + j, 1) :
                                                             bytes_.read(bytes.bits, bytes.index + j));
        return data;
    }

    Value& linked_json_slot(Value address, Location site) {
        if (!address.field) return slot(address, site);
        const auto index = json_part_index(LinkedField::JsonStateOptions);
        if (address.kind != Kind::JsonReadSettingsAddress ||
            address.field != static_cast<uint32_t>(LinkedField::JsonStateOptions) ||
            !json_reader_write_ || address.frame != json_reader_write_->frame ||
            address.index != json_reader_write_->slot || !(json_reader_write_->assigned & (1u << index)))
            site.error(3, "invalid reader options address");
        return json_reader_write_->fields[index];
    }

    void linked_span_local(Frame& frame, const Instruction& ins, Location site) {
        const bool empty = frame.linked->json_span_empty();
        const uint32_t index = empty ? 0u : frame.function->method->name == "ReadSingleSegment" ? 3u : 1u;
        if (index >= frame.variables.size()) site.error(3, "invalid linked span locals");
        if (ins.op == 0x12) {
            // SkipWhiteSpace borrows its local copy. Only a diagnostic span
            // or the get_Empty local can be a writable initobj destination.
            const bool readonly = !empty && !frame.linked->reader_diagnostic();
            if (readonly && frame.variables[index].kind != Kind::ReadOnlyByteSpan)
                site.error(3, "invalid JSON input local");
            frame.stack.push_back({1, Kind::ByteSpanAddress, index, frame.id, readonly});
        } else if (ins.op == 0x06 || ins.op == 0x08) frame.stack.push_back(frame.variables[index]);
        else {
            const auto address = frame.pop();
            if (ins.op != 0xfe15 || address.kind != Kind::ByteSpanAddress || address.index != index ||
                address.frame != frame.id || address.field || address.read_only)
                site.error(3, "invalid linked span initialization");
            frame.variables[index] = {0, Kind::ReadOnlyByteSpan};
        }
    }

    void linked_reader_field(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        if (!json_reader_write_) site.error(3, "missing reader destination");
        auto& dest = *json_reader_write_;
        if (edge.field == LinkedField::JsonEmptySequence) {
            if (!empty_bytes_) empty_bytes_ = bytes_.create(0);
            frame.stack.push_back({empty_bytes_, Kind::BufferCursor});
            return;
        }
        const auto& sig = edge.signature;
        const auto value = ins.op == 0x7d ? frame.pop() : Value{};
        auto address = frame.pop();
        if (ins.op == 0x7b && address.kind == Kind::JsonState) {
            const auto state = json_readers_.state(address.bits);
            if (edge.field == LinkedField::JsonStateOptions)
                frame.stack.push_back({state.settings, Kind::JsonReadSettings});
            else if (edge.field == LinkedField::JsonStateEscaped)
                frame.stack.push_back(Value::number(state.value_escaped));
            else if (edge.field == LinkedField::JsonStateToken)
                frame.stack.push_back({json_readers_.current(state).kind});
            else if (sig.result.kind == Kind::LinkedJsonPart)
                frame.stack.push_back({address.bits, Kind::LinkedJsonPart, static_cast<uint32_t>(edge.field)});
            else site.error(3, "invalid reader continuation field");
            return;
        }
        const bool init = ins.op == 0xfe15;
        if (address.frame != dest.frame || address.index != dest.slot || address.read_only ||
            address.kind != (init ? Kind::LinkedJsonFieldAddress : Kind::JsonReaderAddress) ||
            (init ? address.high != sig.parameters.at(0).token : address.field != 0))
            site.error(3, "invalid reader field destination");
        const auto field = init ? static_cast<LinkedField>(address.field) : edge.field;
        const auto index = json_part_index(field);
        if (index >= json_reader_count) site.error(3, "invalid reader storage index");
        if (ins.op == 0x7c) {
            address.kind = sig.result.kind;
            address.field = static_cast<uint32_t>(field);
            address.high = sig.result.token;
            frame.stack.push_back(address);
            return;
        }
        if (ins.op == 0x7b) {
            if (!(dest.assigned & (1u << index))) site.error(3, "invalid reader field read");
            frame.stack.push_back(dest.fields[index]);
            return;
        }
        if (dest.assigned & (1u << index)) site.error(3, "duplicate reader field assignment");
        if (init) {
            if (field != LinkedField::JsonNext && field != LinkedField::JsonPosition && field != LinkedField::JsonSource)
                site.error(3, "invalid reader initialization");
            dest.fields[index] = {0, Kind::BufferCursor};
        } else {
            if (ins.op != 0x7d || value.frame || value.field || value.stack_backed ||
                value.kind != sig.parameters.at(1).kind ||
                (value.kind == Kind::LinkedJsonPart && value.index != static_cast<uint32_t>(field)))
                site.error(3, "invalid reader field value");
            dest.fields[index] = value;
        }
        dest.assigned |= 1u << index;
    }

    Value linked_reader_result(const Frame& frame, Location site) {
        if (frame.linked->slots.parameters.size() == 2) {
            const auto result = frame.variables.at(frame.variables.front().index);
            if (!result.bits || result.kind != Kind::JsonReader) site.error(3, "missing reader constructor result");
            return result;
        }
        auto dest = std::move(json_reader_write_);
        if (!dest || dest->frame != frame.id || dest->assigned != (1u << json_reader_count) - 1)
            site.error(3, "incomplete reader construction");
        const auto field = [&](LinkedField id) -> const Value& { return dest->fields[json_part_index(id)]; };
        const auto backing = field(LinkedField::JsonStack).bits;
        auto prior = json_readers_.state(backing);
        for (const auto& part : dest->fields) {
            if (part.kind == Kind::LinkedJsonPart && part.bits != backing)
                site.error(3, "mixed JSON reader continuation");
        }
        const auto& token = json_readers_.current(prior);
        const auto final = field(LinkedField::JsonIsFinal).bits;
        if (field(LinkedField::JsonStateToken).bits != token.kind ||
            field(LinkedField::JsonStateEscaped).bits != static_cast<uint32_t>(prior.value_escaped) ||
            field(LinkedField::JsonLastSegment).bits != final || field(LinkedField::JsonValueSpan).count ||
            field(LinkedField::JsonValueSequence).bits != empty_bytes_)
            site.error(5, "unsupported JSON reader storage");
        for (const auto id : {LinkedField::JsonInputSequence, LinkedField::JsonUsed, LinkedField::JsonEarlierBytes,
                              LinkedField::JsonTokenStart, LinkedField::JsonMultiSegment, LinkedField::JsonHasSequence}) {
            if (field(id).bits || field(id).high) site.error(5, "unsupported nonempty reader initialization");
        }
        prior.settings = field(LinkedField::JsonStateOptions).bits;
        const auto& bytes = field(LinkedField::JsonBuffer);
        const auto id = json_readers_.begin(prior, bytes.bits, bytes.index, json_reader_input(bytes, site),
                                            final != 0, field(LinkedField::JsonMultiSegment).bits != 0);
        return {id, Kind::JsonReader};
    }
