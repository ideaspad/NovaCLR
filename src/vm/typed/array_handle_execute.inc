    Value array_handle_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using Op = array_handle::Op;
        const auto op = static_cast<Op>(call.id);
        const auto type = call.owner;
        switch (op) {
        case Op::Construct: case Op::AllocateWeak: {
            const bool track = op == Op::AllocateWeak && args.at(1).bits;
            const Value result{array_handles_.allocate(type, args.at(0).bits, track), Kind::GCHandle};
            if (receiver.kind == Kind::GCHandleAddress) slot(receiver, site) = result;
            return result;
        }
        case Op::ToPointer:
            return Value::from({sizeof(void*) == 8 ? Kind::I64 : Kind::I32, args.at(0).bits});
        case Op::FromPointer: {
            const auto cookie = args.at(0).numeric().bits;
            if (cookie) array_handles_.lookup(type, cookie);
            return {static_cast<uint32_t>(cookie), Kind::GCHandle};
        }
        default: break;
        }
        if (receiver.kind != Kind::GCHandleAddress) site.error(3, "invalid typed handle receiver");
        auto& handle = slot(receiver, site);
        if (handle.kind != Kind::GCHandle) site.error(3, "invalid typed handle slot");
        switch (op) {
        case Op::Allocated: return Value::number(handle.bits != 0);
        case Op::Dispose:
            array_handles_.release(type, handle.bits);
            handle = {0, Kind::GCHandle};
            return {};
        case Op::Get: return {array_handles_.target(type, handle.bits), Kind::Array};
        case Op::Set: array_handles_.set(type, handle.bits, args.at(0).bits); return {};
        case Op::TryGet: {
            const auto& output = args.at(0);
            if (output.kind != Kind::ReferenceAddress || output.read_only || !output.frame)
                site.error(3, "invalid weak array output");
            const auto value = array_handles_.target(type, handle.bits);
            slot(output, site) = {value, Kind::Array};
            return Value::number(value != 0);
        }
        case Op::Equals: return Value::number(handle.bits == args.at(0).bits);
        case Op::ObjectEquals:
            // The verifier excludes boxed GCHandle<T>; no other object is equal.
            return Value::number(0);
        case Op::Hash: return {handle.bits};
        default: site.error(3, "invalid array handle operation");
        }
    }
