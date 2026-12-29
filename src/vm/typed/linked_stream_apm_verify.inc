// Included inside Verifier in verify.cpp. Verify StreamApm edges, private
// stack slots, frame-local addresses, and Monitor lockTaken slots.
    static bool stream_apm_nullable(Type type) {
        using namespace stream_apm_slot;
        return type.kind == Kind::Object || type.kind == Kind::ByteArray ||
            type.kind == Kind::IoRecord || type.kind == Kind::TaskValue ||
            type.kind == Kind::AsyncResult || type.kind == Kind::Exception ||
            type == begin_fn || type == end_fn || type == work_fn || type == ready_fn ||
            type == callback || type == context_fn || type == promise || type == rw_task ||
            type == semaphore || type == context || type == scheduler;
    }

    void linked_stream_apm(const Instruction& ins, const LinkedEdge& binding) {
        using Op = StreamApmOp;
        using namespace stream_apm_slot;
        linked_operand(ins, ins.op);
        if (!valid_stream_apm_edge(*linked_, ins, binding))
            reject("invalid synchronized buffer APM edge");
        const auto op = static_cast<Op>(binding.data.front());
        const auto& sig = binding.signature;
        const auto take_apm = [&](Type expected) {
            if (expected.kind == Kind::ByRef && expected.token == 2) {
                const auto flag = take(boolean_address);
                monitor_flag(flag);
                const auto slot_origin = arguments_ + (linked_->apm_begin() ? 3u : 2u);
                if (!flag.slot_address || flag.lifetime != Lifetime::Frame || flag.origin != slot_origin)
                    reject("invalid synchronized APM lockTaken slot");
                return;
            }
            if (expected == params_addr || expected == void_addr ||
                expected == Type{Kind::CancelAddress} || expected == Type{Kind::TaskAwaiterAddress, 1}) {
                const bool init = op == Op::InitParams || op == Op::InitVoid || op == Op::InitCancel;
                const auto addr = take(expected, init);
                const auto expected_pos = expected == Type{Kind::TaskAwaiterAddress, 1}
                    ? arguments_ + 1u : arguments_;
                if (addr.type != expected || !addr.slot_address || addr.lifetime != Lifetime::Frame ||
                    addr.access != Access::Writable || addr.origin != expected_pos + 1u)
                    reject("invalid synchronized APM local address");
                if (init)
                    state_.variables.at(expected_pos) = {declared_.at(expected_pos)};
                return;
            }
            if (expected == promise_stream_addr) {
                const auto addr = take(expected);
                if (addr.type != expected || addr.slot_address)
                    reject("invalid synchronized APM promise field address");
                return;
            }
            if (expected.kind == Kind::ByteArray) {
                const auto val = pop();
                if (val.type.kind != Kind::ByteArray && val.type.kind != Kind::Null)
                    reject("invalid synchronized APM buffer operand");
                if (val.type.kind == Kind::ByteArray && linked_->synchronized_buffer() &&
                    !linked_->async_memory()) {
                    const auto want = linked_->readonly_array() ? Access::ReadOnly : Access::Writable;
                    if (val.lifetime != Lifetime::Frame || val.access != want || val.origin != 2u ||
                        val.slot_address || val.current_this)
                        reject("invalid synchronized APM buffer origin");
                }
                return;
            }
            const auto val = pop();
            if (val.type == expected) return;
            if (val.type.kind == Kind::Null && stream_apm_nullable(expected)) return;
            if (expected.kind == Kind::TaskValue && val.type.kind == Kind::TaskValue &&
                (expected.token == 0 || val.type.token == expected.token)) return;
            reject("invalid synchronized APM operand");
        };
        const bool base_ctor = op == Op::BasePromiseCtor || op == Op::BaseWorkCtor;
        for (size_t i = sig.parameters.size(); i-- > 0;) {
            if (base_ctor && i == 0) {
                const auto self = pop(Use::ConstructorReceiver);
                if (!self.current_this || self.type != sig.parameters[0] || !self.uninitialized_this ||
                    !state_.needs_ctor)
                    reject("invalid synchronized APM base constructor receiver");
                state_.needs_ctor = false;
            } else {
                take_apm(sig.parameters[i]);
            }
        }
        if (sig.result.kind != Kind::Void) {
            if (sig.result.kind == Kind::ByteArray) {
                const auto access = linked_->apm_write() ? Access::ReadOnly : Access::Writable;
                push({sig.result, Lifetime::Frame, access, false, 2});
            } else {
                push({sig.result});
            }
        }
    }
