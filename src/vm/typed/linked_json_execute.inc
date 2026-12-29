    // These two checked, straight-line value constructors cannot make calls.
    // Keep their writes private until ret, including for call on a live local.
    struct JsonStateWrite {
        uint32_t frame = 0;
        uint32_t assigned = 0;
        std::array<Value, json_part_count> fields{};
    } json_state_write_;

    void linked_state_write(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        const auto index = json_part_index(edge.field);
        auto& dest = json_state_write_;
        if (dest.frame != frame.id || index >= json_part_count || (dest.assigned & (1u << index)))
            site.error(3, "invalid JSON state field assignment");
        const bool init = ins.op == 0xfe15;
        const auto value = ins.op == 0x7d ? frame.pop() : Value{};
        auto address = frame.pop();
        if (address.read_only || address.frame != frame.id || address.index != frame.variables.front().index ||
            address.kind != (init ? Kind::LinkedJsonStackAddress : Kind::JsonStateAddress) ||
            frame.variables.at(address.index).kind != Kind::JsonState)
            site.error(3, "invalid JSON state storage");
        if (ins.op == 0x7c) {
            if (edge.field != LinkedField::JsonStack || address.field)
                site.error(3, "invalid JSON stack field");
            address.kind = Kind::LinkedJsonStackAddress;
            address.field = edge.signature.result.token;
            frame.stack.push_back(address);
            return;
        }
        if (init) {
            if (edge.field != LinkedField::JsonStack || address.field != ins.operand)
                site.error(3, "invalid JSON stack address");
            dest.fields[index] = {0, Kind::LinkedJsonPart, static_cast<uint32_t>(edge.field)};
        } else {
            if (ins.op != 0x7d || address.field || value.frame || value.field ||
                value.kind != edge.signature.parameters.at(1).kind ||
                (value.kind == Kind::LinkedJsonPart && value.index != static_cast<uint32_t>(edge.field)))
                site.error(3, "invalid JSON state component");
            dest.fields[index] = value;
        }
        dest.assigned |= 1u << index;
    }

    Value linked_state_result(const Frame& frame, Location site) {
        const auto& dest = json_state_write_;
        if (dest.frame != frame.id || dest.assigned != ((1u << json_part_count) - 1))
            site.error(3, "incomplete JSON state constructor");
        const auto& fields = dest.fields;
        const auto backing = fields[json_part_index(LinkedField::JsonStack)].bits;
        auto cursor = json_readers_.state(backing);
        // The scanner retains the committed prefix and its nesting stack
        // together. A component borrowed from a different continuation cannot
        // be combined with this prefix. Zero is the initial continuation.
        for (const auto& part : fields) {
            if (part.kind == Kind::LinkedJsonPart && part.bits != backing)
                site.error(3, "mixed JSON continuation");
            if (frame.linked->slots.parameters.size() == 1 && part.kind != Kind::JsonReadSettings &&
                (part.bits || part.high)) site.error(5, "unsupported nonempty initial JSON state");
        }
        const auto& token = json_readers_.current(cursor);
        if (fields[json_part_index(LinkedField::JsonStateToken)].bits != token.kind ||
            fields[json_part_index(LinkedField::JsonStateEscaped)].bits != static_cast<uint32_t>(cursor.value_escaped))
            site.error(5, "inconsistent JSON token state");
        cursor.settings = fields[json_part_index(LinkedField::JsonStateOptions)].bits;
        json_readers_.settings(cursor.settings);
        json_state_write_.frame = 0;
        return {json_readers_.save(cursor), Kind::JsonState};
    }
