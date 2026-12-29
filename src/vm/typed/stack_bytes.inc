    // A local block ID and a managed byte array ID can have the same value.
    // Check the storage domain before dispatch to operations using Bytes.
    void check_stack_bytes(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        const auto local = [&](const Value& value) {
            if (value.kind == Kind::ByteSpanAddress) return slot(value, site).stack_backed;
            return value.stack_backed && (value.kind == Kind::ByteSpan || value.kind == Kind::BinarySpan ||
                   value.kind == Kind::BinaryReadOnlySpan ||
                   value.kind == Kind::ReadOnlyByteSpan || value.kind == Kind::ByteAddress);
        };
        if (call.builtin == Builtin::SpanPointerCtor || call.builtin == Builtin::RvaSpanCtor ||
            call.builtin == Builtin::SpanArrayCtor) return;
        if (!local(receiver) && !std::any_of(args.begin(), args.end(), local)) return;
        if (call.builtin == Builtin::BitConverter && !args.empty() &&
            (args.front().kind == Kind::ReadOnlyByteSpan ||
             (args.front().kind == Kind::ByteSpan && !args.front().read_only))) return;
        if (call.builtin == Builtin::Binary) {
            switch (binary_operation_kind(call.id)) {
            case BinaryOp::Length: case BinaryOp::IsEmpty: case BinaryOp::Slice: case BinaryOp::Item:
            case BinaryOp::AsReadOnly: case BinaryOp::Read: case BinaryOp::TryRead:
            case BinaryOp::Write: case BinaryOp::TryWrite: case BinaryOp::WriteReference:
            case BinaryOp::TryWriteReference: case BinaryOp::AsBytes:
            case BinaryOp::AsRef: case BinaryOp::FirstReference: case BinaryOp::CreateSpan:
            case BinaryOp::CastBytes: case BinaryOp::ReverseSpan:
                return;
            default: break;
            }
        }
        if (call.builtin == Builtin::SpanOperation) {
            const auto op = static_cast<SpanOp>(call.id);
            // Operations on borrowed views preserve storage identity and use
            // checked single-byte accessors. Do not manufacture an int byref.
            if ((op >= SpanOp::ToArray && op <= SpanOp::LastIndexOfAnyExceptInRange) ||
                op == SpanOp::SpanText || op == SpanOp::UnsupportedObjectMethod) return;
        }
        site.error(5, "operation does not accept frame-backed byte spans");
    }

    Value frame_byte_span(Value pointer, Kind kind, int32_t count, Location site) {
        if (pointer.kind != Kind::StackPtr || (pointer.read_only && kind == Kind::ByteSpan))
            site.error(3, "invalid local byte span pointer");
        if (count < 0) site.error(6, "System.ArgumentOutOfRangeException");
        const auto length = static_cast<uint32_t>(count);
        const auto available = blocks_.size(pointer.bits);
        if (pointer.index > available || length > available - pointer.index)
            site.error(3, "local byte span exceeds block");
        Value view{pointer.bits, kind, pointer.index, 0, kind == Kind::ReadOnlyByteSpan, length};
        view.stack_backed = true;
        has_frame_byte_spans_ = true;
        return view;
    }

    static Value byte_address(Value view, uint32_t offset) {
        Value address{view.bits, Kind::ByteAddress, view.index + offset, 0,
                      view.kind == Kind::ReadOnlyByteSpan || view.read_only};
        address.stack_backed = view.stack_backed;
        return address;
    }

    uint8_t byte_read(Value source, uint32_t index) {
        if (source.stack_backed) return static_cast<uint8_t>(blocks_.read(source.bits, index, 1));
        return bytes_.read(source.bits, index);
    }

    void byte_write(Value dest, uint32_t index, uint8_t value) {
        if (dest.stack_backed) blocks_.write(dest.bits, index, 1, value);
        else bytes_.write(dest.bits, index, value);
    }

