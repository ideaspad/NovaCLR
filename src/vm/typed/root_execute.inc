    // Delegate IDs belong to the image-local invocation list table, not to
    // the heap. Only a weak observation needs a GC identity. Never export
    // this private object to managed code in place of the original delegate.
    Number weak_input(Value value) {
        if (value.kind == Kind::String && value.bits)
            return {Kind::Object, heap_.string_roots.observe(value.bits)};
        if (value.kind == Kind::RandomValue && value.bits)
            return {Kind::Object, value.bits};
        if (value.kind == Kind::Builder && value.bits) {
            auto found = builder_weak_id_.find(value.bits);
            if (found != builder_weak_id_.end()) return {Kind::Object, found->second};
            const auto identity = storage_.object(0);
            builder_weak_id_.emplace(value.bits, identity);
            weak_to_builder_.emplace(identity, value.bits);
            return {Kind::Object, identity};
        }
        if (value.kind == Kind::ByteArray && value.bits)
            return {Kind::Object, observe_byte_array(value.bits)};
        if (value.kind == Kind::IoRecord && value.bits &&
            (io_record::BufferedStreams::is_buffered(value.bits) ||
             io_record::MemoryStreams::is_stream(value.bits)))
            return {Kind::Object, observe_stream(value.bits)};
        if (value.kind != Kind::Delegate || !value.bits) return value.numeric();
        auto identity = delegates_.weak_identity(value.bits);
        if (!identity) {
            identity = storage_.object(0);
            delegates_.observe(value.bits, identity);
        }
        return {Kind::Object, identity};
    }

    Number weak_output(Number target) const {
        if (target.kind == Kind::Object && target.bits) {
            const auto id = delegates_.observed_delegate(static_cast<uint32_t>(target.bits));
            if (id) return {Kind::Delegate, id};
            const auto text = heap_.string_roots.value(static_cast<uint32_t>(target.bits));
            if (text) return {Kind::String, text};
            if (heap_.random_states.count(static_cast<uint32_t>(target.bits)))
                return {Kind::RandomValue, target.bits};
            const auto sb = weak_to_builder_.find(static_cast<uint32_t>(target.bits));
            if (sb != weak_to_builder_.end()) return {Kind::Builder, sb->second};
            if (const auto arr = observed_byte_array(static_cast<uint32_t>(target.bits)))
                return {Kind::ByteArray, arr};
            if (const auto st = observed_stream(static_cast<uint32_t>(target.bits)))
                return {Kind::IoRecord, st};
        }
        return target;
    }

    Value root_operation(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using Op = root_bind::Op;
        const auto op = static_cast<Op>(call.id);
        const auto output = [&](Number value) {
            const auto& address = args.back();
            if (address.kind != Kind::ReferenceAddress || address.read_only || !address.frame)
                site.error(3, "invalid weak reference output");
            slot(address, site) = Value::from(value);
        };
        if (op == Op::HandleHash || op == Op::HandleEqualsObject) {
            if (receiver.kind != Kind::GCHandleAddress) site.error(3, "invalid GC handle address");
            const auto handle = slot(receiver, site);
            if (handle.kind != Kind::GCHandle) site.error(3, "invalid GC handle slot");
            if (op == Op::HandleHash) return {handle.bits};
            const auto arg = args.at(0);
            return Value::number(arg.kind == Kind::Object && arg.bits && storage_.boxed(arg.bits, Kind::GCHandle) &&
                                 static_cast<uint32_t>(storage_.unbox(arg.bits, Kind::GCHandle)) == handle.bits);
        }
        if (op == Op::Generation) {
            if (!args.at(0).bits) site.error(6, "System.ArgumentNullException");
            const auto target = heap_.weak_tables.target(args[0].bits);
            if (!target.bits) site.error(6, "System.ArgumentException");
            if (target.kind == Kind::WeakTarget)
                return Value::number(heap_.weak_tables.wrapper_generation(static_cast<uint32_t>(target.bits)));
            return Value::number(storage_.generation(static_cast<uint32_t>(target.bits)));
        }
        if (op == Op::NewWeak) {
            const bool track = args.size() > 1 && args[1].bits;
            return {heap_.weak_tables.create_weak(weak_input(args.at(0)), track, call.owner), Kind::WeakTarget};
        }
        if (op == Op::NewTable) return {heap_.weak_tables.create_table(), Kind::WeakTable};
        if (op == Op::NewDependent) {
            const auto id = managed_roots_.create_dependent(args.at(0).numeric(), args.at(1).numeric());
            const Value handle{id, Kind::DependentRoot};
            if (receiver.kind == Kind::DependentRootAddress) slot(receiver, site) = handle;
            return handle;
        }
        if (call.owner == root_bind::dependent) {
            if (receiver.kind != Kind::DependentRootAddress) site.error(3, "invalid dependent handle address");
            auto& handle = slot(receiver, site);
            if (handle.kind != Kind::DependentRoot) site.error(3, "invalid dependent handle receiver");
            switch (op) {
            case Op::Allocated: return Value::number(handle.bits != 0);
            case Op::Dispose:
                managed_roots_.dispose(handle.bits);
                handle = {0, Kind::DependentRoot};
                return {};
            case Op::GetPrimary: case Op::GetSecondary:
                return Value::from(managed_roots_.get(handle.bits, op == Op::GetPrimary));
            case Op::SetPrimary: case Op::SetSecondary:
                managed_roots_.set(handle.bits, op == Op::SetPrimary, args.at(0).numeric());
                return {};
            default: site.error(3, "invalid dependent handle call");
            }
        }

        site.nonnull(receiver);
        const auto id = receiver.bits;
        if (call.owner.kind == Kind::WeakTarget) {
            switch (op) {
            case Op::Alive: return Value::number(heap_.weak_tables.target(id).bits != 0);
            case Op::Tracks: return Value::number(heap_.weak_tables.tracks(id));
            case Op::GetTarget: return Value::from(weak_output(heap_.weak_tables.target(id)));
            case Op::SetTarget: heap_.weak_tables.retarget(id, weak_input(args.at(0))); return {};
            case Op::TryGet: {
                const auto value = weak_output(heap_.weak_tables.target(id));
                output(value);
                return Value::number(value.bits != 0);
            }
            default: site.error(3, "invalid weak reference call");
            }
        }
        if (op == Op::Clear) {
            heap_.weak_tables.clear(id);
            return {};
        }
        const auto key = args.at(0).numeric();
        Number value{};
        switch (op) {
        case Op::Add: case Op::TryAdd: case Op::Update: {
            const bool added = heap_.weak_tables.add(id, key, args.at(1).numeric(), op == Op::Update);
            if (op == Op::TryAdd) return Value::number(added);
            if (!added && op == Op::Add) site.error(6, "System.ArgumentException");
            return {};
        }
        case Op::Factory: case Op::StatefulFactory: {
            const auto callback = args.at(1);
            if (!callback.bits) site.error(6, "System.ArgumentNullException");
            if (callback.kind != Kind::Delegate ||
                delegates_.type(callback.bits) != call.signature.parameters.at(1).token)
                site.error(3, "invalid weak table callback");
            if (heap_.weak_tables.find(id, key, value, false)) return Value::from(value);
            // Either table or key may otherwise be unreachable during a collection
            // inside the callback. Never keep an iterator across reentrant calls.
            CallbackFrame operation(callbacks_, receiver, args);
            std::vector<Value> inputs{args[0]};
            if (op == Op::StatefulFactory) inputs.push_back(args.at(2));
            const auto created = invoke_delegate(callback, inputs, site);
            if (heap_.weak_tables.find(id, key, value, false)) return Value::from(value);
            heap_.weak_tables.add(id, key, created.numeric(), false);
            return created;
        }
        case Op::GetOrCreate: case Op::GetOrAdd:
            if (!heap_.weak_tables.find(id, key, value, false)) {
                value = op == Op::GetOrCreate ? Number{Kind::Object, storage_.object(0)} : args.at(1).numeric();
                heap_.weak_tables.add(id, key, value, false);
            }
            return Value::from(value);
        case Op::Find: case Op::Remove: case Op::RemoveOut: {
            const bool found = heap_.weak_tables.find(id, key, value, op != Op::Find);
            if (op != Op::Remove) output(value);
            return Value::number(found);
        }
        default: site.error(3, "invalid weak table call");
        }
    }
