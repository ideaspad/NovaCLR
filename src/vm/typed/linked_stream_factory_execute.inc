// The wrapper and inner object live in the same invocation-owned stream pool.
// isinst queries the pool, while only the verified constructor's stfld can
// commit a fresh, private receiver to it.
    bool synchronized_instance(uint32_t id) {
        if (io_record::BufferedStreams::is_buffered(id)) return buffered_streams_.is_synchronized(id);
        if (io_record::CompressionStreams::is_compressed(id)) return compression_streams_.is_synchronized(id);
        return memory_streams_.is_synchronized(id);
    }

    static bool stream_argument(Value value) {
        return value.kind == Kind::IoRecord && !value.index && !value.frame && !value.field &&
            !value.high && !value.count && !value.read_only && !value.stack_backed &&
            !value.list_span && !value.sql_present;
    }

    uint32_t allocate_stream_wrapper(uint32_t inner) {
        if (io_record::BufferedStreams::is_buffered(inner)) return buffered_streams_.allocate_wrapper();
        if (io_record::CompressionStreams::is_compressed(inner)) return compression_streams_.allocate_wrapper();
        return memory_streams_.allocate_wrapper();
    }

    void initialize_stream(Frame& frame, Value field, Location site) {
        const auto self = frame.pop();
        if (!frame.linked->sync_initializer() || frame.function->method->type != "System.IO.Stream+SyncStream" ||
            !stream_argument(self) || !self.bits || self.bits != frame.variables.front().bits ||
            !stream_argument(field) || !field.bits || field.bits != frame.variables.at(1).bits)
            site.error(3, "invalid synchronized stream initialization");
        if (io_record::BufferedStreams::is_buffered(self.bits)) buffered_streams_.store_wrapper(self.bits, field.bits);
        else if (io_record::CompressionStreams::is_compressed(self.bits))
            compression_streams_.store_wrapper(self.bits, field.bits);
        else memory_streams_.store_wrapper(self.bits, field.bits);
    }
