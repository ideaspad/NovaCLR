#include "vm/typed/linked_json_segment_execute.inc"

    // Only for the legacy path when the JSON image was never bound.
    Value json_advance(Value address, Location site) {
        if (address.kind != Kind::JsonReaderAddress || address.read_only || address.field ||
            slot(address, site).kind != Kind::JsonReader) site.error(3, "invalid JSON reader slot");
        auto state = json_readers_.state(slot(address, site).bits);
        const bool had_value = state.value_available || state.value_escaped;
        const auto consumed = state.consumed;
        const auto start = state.start;
        try {
            const bool ok = json_readers_.read(state);
            write(address, {json_readers_.save(state), Kind::JsonReader}, site);
            return Value::number(ok);
        } catch (const json_dom::Error& error) {
            // A completed whitespace prefix remains visible on a missing-root
            // exception, including when the implementation image is absent.
            if (had_value || state.consumed != consumed || state.start != start)
                write(address, {json_readers_.save(state), Kind::JsonReader}, site);
            const auto id = exception_id(error.type, site);
            if (error.parameter) exception_types_.at(id - 1).parameter = strings_.create(error.parameter);
            throw Raised{{6, site.token, site.il, error.type}, id};
        }
    }

    Value json_value_span(json_scan::Cursor state, Location site) {
        if (!state.value_available) return {0, Kind::ReadOnlyByteSpan, 0, 0, true};
        const auto& block = json_readers_.block(state);
        const auto& token = json_readers_.current(state);
        if (token.offset < block.prefix || token.offset > block.input.size() ||
            token.length > block.input.size() - token.offset) site.error(3, "invalid reader value span");
        return {block.storage, Kind::ReadOnlyByteSpan, block.start + token.offset - block.prefix,
                0, true, token.length};
    }

    void borrow_json_reader(const LinkedFunction& target, const Frame& parent, Value& self, Location site) {
        const bool stack = target.receiver.kind == Kind::LinkedJsonStackAddress;
        const bool settings = target.receiver.kind == Kind::JsonReadSettingsAddress;
        const bool write_access = target.reader_mutates() || target.reader_writer();
        const auto field = settings ? static_cast<uint32_t>(LinkedField::JsonStateOptions) : target.receiver.token;
        if (self.kind != target.receiver.kind || !self.frame || self.stack_backed ||
            ((stack || settings) ? self.field != field || !self.read_only : self.field != 0) ||
            (write_access && self.read_only) || slot(self, site).kind != Kind::JsonReader)
            site.error(3, "invalid JSON reader borrow");
        if (parent.linked) {
            const auto& source = parent.variables.at(0);
            if (!parent.linked->reader_iteration() || source.kind != Kind::JsonReaderAddress ||
                (settings && !parent.linked->reader_diagnostic()) ||
                self.frame != source.frame || self.index != source.index ||
                (write_access && source.read_only)) site.error(3, "invalid forwarded reader borrow");
        } else if (stack || settings || self.frame != parent.id) site.error(3, "invalid reader frame");
        self.read_only = !write_access;
        if (target.reader_scan() && target.function.method->name == "ReadSingleSegment") {
            if (!parent.linked || !parent.linked->reader_read()) site.error(3, "invalid JSON segment caller");
            const auto state = json_readers_.state(slot(self, site).bits);
            write(self, {json_readers_.save(state), Kind::JsonReader}, site);
        }
    }

    void json_iteration_access(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        if (frame.linked->reader_span_local(ins)) return linked_span_local(frame, ins, site);
        const auto copy = ins.op == 0x81 || ins.op == 0x7d ? frame.pop() : Value{};
        auto address = frame.pop();
        const auto& self = frame.variables.at(0);
        if (!address.frame || address.kind != self.kind || address.field != self.field ||
            address.frame != self.frame || address.index != self.index || address.read_only != self.read_only)
            site.error(3, "invalid reader snapshot address");
        const auto source = slot(address, site);
        if (source.kind != Kind::JsonReader) site.error(3, "invalid reader snapshot storage");
        if (ins.op == 0x7d) {
            if (edge.kind != LinkedKind::StoreField || copy.kind != edge.signature.parameters.at(1).kind)
                site.error(3, "invalid JSON field store");
            json_scan_store(address, edge.field, copy, site);
        } else if (ins.op == 0x71) {
            frame.stack.push_back(source);
        } else if (ins.op == 0x81) {
            if (copy.kind != Kind::JsonReader || copy.frame || copy.field || address.read_only)
                site.error(3, "invalid reader restore");
            write(address, copy, site);
        } else if (edge.field == LinkedField::JsonStack || edge.field == LinkedField::JsonStateOptions) {
            address.kind = edge.signature.result.kind;
            address.field = edge.field == LinkedField::JsonStack ?
                edge.signature.result.token : static_cast<uint32_t>(edge.field);
            address.read_only = true;
            frame.stack.push_back(address);
        } else {
            const auto state = json_readers_.state(source.bits);
            if (edge.field == LinkedField::JsonStackDepth)
                frame.stack.push_back({json_readers_.current(state).stack_depth});
            else if (edge.field == LinkedField::JsonMultiSegment)
                frame.stack.push_back(Value::number(json_readers_.block(state).multi_segment));
            else if (edge.field == LinkedField::JsonFinal)
                frame.stack.push_back(Value::number(json_readers_.block(state).final));
            else if (edge.field == LinkedField::JsonValueSpan)
                frame.stack.push_back(json_value_span(state, site));
            else if (frame.linked->reader_scan() || frame.linked->reader_copy())
                json_scan_load(frame, address, edge, site);
            else site.error(3, "unexpected reader field");
        }
    }
