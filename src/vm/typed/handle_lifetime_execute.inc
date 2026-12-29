    // The handle is an opaque native-width integer. Its only consumers here
    // are local managed code and the lifetime checks below.
    Value handle_get(uint32_t ref) {
        const uint64_t low = storage_.handle_part(ref, 0);
        const uint64_t high = storage_.handle_part(ref, 1);
        return Value::from({handle_word.kind, low | (high << 32)});
    }

    void handle_set(uint32_t ref, Value value) {
        storage_.set_handle_part(ref, 0, value.bits);
        storage_.set_handle_part(ref, 1, sizeof(void*) == 8 ? value.high : 0);
    }

    void handle_field(Frame& frame, uint32_t op, Location site) {
        const auto value = op == 0x7d ? frame.pop() : Value{};
        const auto receiver = frame.pop();
        site.nonnull(receiver);
        if (op == 0x7b) frame.stack.push_back(handle_get(receiver.bits));
        else if (op == 0x7d) handle_set(receiver.bits, value);
        else site.error(3, "invalid handle field operation");
    }

    Value wrap_handle(uint32_t type, const std::vector<Value>& args, Location site) {
        const auto word = args.empty() ? Value::from({handle_word.kind, 0}) : args.front();
        const auto bits = word.numeric().bits;
        const bool owns = args.size() < 2 || args.back().bits;
        // A nonempty owning wrapper could call native ReleaseHandle on close.
        // Reject it before allocating or publishing anything in this image.
        if (owns && bits != 0 && bits != static_cast<uintptr_t>(-1))
            site.error(5, "owning platform handle requires a host resource");
        const auto ref = storage_.wrap_handle(type);
        handle_set(ref, word);
        storage_.set_handle_part(ref, 2, 8); // One reference, no native release.
        return {ref, Kind::Object};
    }

    Value handle_lifetime(HandleOp op, Value receiver, const std::vector<Value>& args, Location site) {
        site.nonnull(receiver);
        if (receiver.kind != Kind::Object) site.error(3, "invalid handle receiver");
        const auto ref = receiver.bits;
        const auto type = storage_.type(ref);
        const bool wrapped = storage_.wrapped_handle_type(type);
        const auto base = wrapped ? HandleBase::SafeZero : plan_.classes.at(type).handle_base;
        const auto callbacks = wrapped ? HandleCallbacks{} : plan_.handles.at(type);
        const bool safe = safe_family(base);
        const bool minus = base == HandleBase::SafeMinus || base == HandleBase::CriticalMinus;
        const auto invalid = [&]() {
            if (op != HandleOp::DeclaredInvalid && callbacks.invalid)
                return enter(callbacks.invalid, {receiver}, site).integer() != 0;
            auto word = handle_get(ref).numeric().bits;
            return word == static_cast<uintptr_t>(-1) || (!minus && word == 0);
        };
        constexpr uint32_t closed = 1, disposed = 2, owned = 4, unit = 8;
        auto state = storage_.handle_part(ref, 2);
        const auto update = [&](uint32_t value) { storage_.set_handle_part(ref, 2, value); };
        if (op == HandleOp::Construct) {
            if (state) site.error(3, "duplicate handle initialization");
            const bool owns = !safe || args.back().bits;
            auto initial = base == HandleBase::Safe || base == HandleBase::Critical ? args.front() :
                Value::from({handle_word.kind, minus ? static_cast<uintptr_t>(-1) : 0});
            handle_set(ref, initial);
            update(unit | (owns ? owned : 0));
            if (!owns) storage_.control_finalizer(ref, true);
            return {};
        }
        if (!state) {
            // Registration precedes the base constructor. An exception while
            // evaluating its arguments leaves no resource to release.
            if (ref == finalizing_ && op == HandleOp::Dispose) return {};
            site.error(3, "uninitialized handle");
        }
        switch (op) {
        case HandleOp::FileAsync:
            if (invalid()) site.error(6, "System.IO.IOException");
            site.error(5, "file options require a host resource");
        case HandleOp::Get: return handle_get(ref);
        case HandleOp::Set: handle_set(ref, args.front()); return {};
        case HandleOp::DeclaredInvalid:
        case HandleOp::Invalid: return Value::number(invalid());
        case HandleOp::Closed: return Value::number((state & closed) != 0);
        case HandleOp::Invalidate:
            update(state | closed);
            if (!wrapped) storage_.control_finalizer(ref, true);
            return {};
        case HandleOp::AddRef:
            if (state & closed) throw StorageError{6, "System.ObjectDisposedException"};
            if (state > UINT32_MAX - unit) site.error(7, "handle reference count");
            update(state + unit);
            write(args.front(), Value::number(1), site);
            return {};
        case HandleOp::DisposeCore:
        case HandleOp::Dispose:
        case HandleOp::Release:
            break;
        default:
            site.error(3, "invalid handle operation");
        }

        const bool dispose = op == HandleOp::Dispose || op == HandleOp::DisposeCore;
        bool release = false;
        if (safe) {
            // The last reference closes the handle. IsInvalid is virtual and
            // may itself change the state, so re-read before committing.
            for (;;) {
                if (dispose && (state & disposed)) return {};
                if (state < unit) throw StorageError{6, "System.ObjectDisposedException"};
                const bool last = state < 2 * unit;
                release = last && !(state & closed) && (state & owned) && !invalid();
                const auto current = storage_.handle_part(ref, 2);
                if (current == state) {
                    update((state - unit) | (last ? closed : 0) | (dispose ? disposed : 0));
                    break;
                }
                state = current;
            }
        } else {
            if (state & closed) return {};
            update(state | closed);
            release = !invalid();
        }
        if (release) enter(callbacks.release, {receiver}, site);
        if (op == HandleOp::Dispose && !wrapped && ref != finalizing_) storage_.control_finalizer(ref, true);
        return {};
    }
