    // A stream writer may also receive a not-yet-migrated overload, or be passed
    // to JsonSerializer/JsonDocument. The linked writer owns the only live output.
    // Reuse the existing token encoder just for those operations. Its scratch
    // slot retains an unfinished UTF-8, UTF-16 or base64 segment between calls.
    std::map<uint32_t, uint32_t> json_extension_slots_;

    uint32_t borrow_json_writer(uint32_t handle, Location site, bool flushing = false) {
        if (!linked_json_writers_.owns(handle)) return handle;
        const auto& state = linked_json_writers_.get_writer(handle);
        if (!state.stream && !state.output) throw io_record::BadArgument{"System.ObjectDisposedException", {}};
        if (!state.stream || !state.array_buffer || state.options.encoder)
            site.error(5, "JSON stream extension requires default encoding and stream storage");
        const auto depth = static_cast<uint32_t>(state.current_depth) & 0x7fffffffu;
        if (depth > 4096) site.error(7, "JSON stream extension depth limit");
        auto& id = json_extension_slots_[handle];
        if (!id) {
            json_write::Settings cfg;
            cfg.indent = (state.options.options_mask & 1) != 0;
            cfg.skip = (state.options.options_mask & 2) != 0;
            cfg.width = static_cast<uint32_t>(state.indent_length);
            cfg.character = state.indent_byte;
            cfg.maximum = static_cast<uint32_t>(state.options.max_depth);
            cfg.crlf = state.newline_length == 2;
            id = json_writers_.create(state.stream, json_writers_.snapshot(cfg));
        }
        auto& w = json_writers_.get(id);
        w.stream = state.stream;
        w.committed = static_cast<uint64_t>(state.bytes_committed);
        w.levels.resize(depth + 1);
        w.levels.back() = {state.enclosing == 5, state.current_depth < 0, state.token_type == 5,
                           state.comment_after != 0};
        w.pending.clear();
        if (state.bytes_pending < 0 || static_cast<uint32_t>(state.bytes_pending) > state.memory_length)
            site.error(3, "invalid linked JSON pending length");
        if (flushing) {
            for (uint32_t i = 0; i < static_cast<uint32_t>(state.bytes_pending); ++i)
                w.pending += static_cast<char>(bytes_.read(state.memory_array, state.memory_offset + i));
        }
        return id;
    }

    void publish_json_writer(uint32_t handle, uint32_t id, json_write::Op op, Location site,
                             bool flushed = false) {
        if (!linked_json_writers_.owns(handle)) return;
        using Op = json_write::Op;
        auto& state = linked_json_writers_.get_writer(handle);
        const auto& w = json_writers_.get(id);
        const auto& cfg = json_writers_.configurations.at(w.config);
        const bool start = op == Op::Object || op == Op::Array;
        if (start && !cfg.skip && state.bit_stack_depth >= 64)
            site.error(5, "extended JSON property requires in-register container stack");
        auto& buffer = buffer_owners_.entries.at(state.array_buffer - 1);
        if (buffer.ints || buffer.pooled || buffer.written ||
            (state.bytes_pending && (state.memory_array != buffer.array || state.memory_offset)))
            site.error(5, "unsupported linked JSON stream buffer");
        if (flushed) {
            state.bytes_committed = static_cast<int64_t>(w.committed);
            state.bytes_pending = 0;
            state.memory_array = state.memory_offset = state.memory_length = 0;
        } else {
            const auto pending = static_cast<uint32_t>(state.bytes_pending);
            const auto total = w.pending.size() + pending;
            if (total > 1048576) site.error(7, "linked JSON stream buffer limit");
            if (total > buffer.capacity) {
                const auto size = (std::max)(static_cast<uint32_t>(total), (std::max)(256u, buffer.capacity * 2));
                const auto array = bytes_.create(static_cast<int32_t>(size));
                for (uint32_t i = 0; i < pending; ++i) bytes_.write(array, i, bytes_.read(buffer.array, i));
                buffer.array = array;
                buffer.capacity = size;
            }
            for (uint32_t i = 0; i < w.pending.size(); ++i)
                bytes_.write(buffer.array, pending + i, static_cast<uint8_t>(w.pending[i]));
            state.memory_array = buffer.array;
            state.memory_offset = 0;
            state.memory_length = buffer.capacity;
            state.bytes_pending = static_cast<int32_t>(total);
        }
        // .NET 10.0.14 stores the separator flag in the high bit of _currentDepth.
        // _enclosingContainer is independent from the public JsonTokenType.
        if (op == Op::Comment) {
            if (state.token_type == 0 || state.token_type == 5) state.comment_after = 1;
            return;
        }
        state.comment_after = 0;
        state.current_depth = static_cast<int32_t>(w.depth());
        if (start) {
            const bool object = op == Op::Object;
            if (!cfg.skip) {
                state.bit_stack_bits = (state.bit_stack_bits << 1) | static_cast<uint64_t>(object);
                ++state.bit_stack_depth;
                state.enclosing = object ? 5 : 16;
            }
            state.token_type = object ? 1 : 3;
        } else if (op == Op::Name) {
            state.token_type = 5;
        } else {
            state.current_depth |= INT32_MIN;
            state.token_type = op == Op::Null ? 11 :
                               op == Op::Bool ? (w.pending.back() == 'e' && w.pending.size() >= 4 &&
                                   w.pending.compare(w.pending.size() - 4, 4, "true") == 0 ? 9 : 10) :
                               op == Op::Signed || op == Op::Unsigned || op == Op::Wide ||
                               op == Op::UWide || op == Op::Real || op == Op::Decimal ? 8 : 7;
        }
    }
