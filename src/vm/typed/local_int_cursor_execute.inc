#ifdef NOVACLR_BCL_AUDIT
    // At this depth sequence_callback already attributes the invocation to
    // the CoreLib service. Nested calls still report their own physical sites.
    size_t sequence_callback_depth_ = SIZE_MAX;
#endif
    // A sequence service can invoke an enumerator slot or one actual
    // delegate listener. Audit the concrete managed target after dispatch.
    Value sequence_callback(uint32_t token, std::vector<Value> arguments, Location site,
                            const SequenceServiceSite* service) {
#ifdef NOVACLR_BCL_AUDIT
        if (service && service->instruction) {
            const auto& fn = plan_.methods.at(token);
            const auto* owner = fn.origin ? fn.origin : plan_.image;
            const auto& ins = *service->instruction;
            const auto record = [&](const char* event) {
                priority_linked(service->image->sha256.data(), service->method->token, ins.il,
                                ins.operand, owner->sha256.data(), fn.method->token,
                                fn.method->type.c_str(), fn.method->name.c_str(), event);
            };
            struct Restore {
                size_t& current;
                size_t saved;
                ~Restore() { current = saved; }
            } restore{sequence_callback_depth_, sequence_callback_depth_};
            sequence_callback_depth_ = frames_.size();
            record("callback");
            try {
                auto result = enter(token, std::move(arguments), site);
                record("callback-return");
                return result;
            } catch (...) {
                record("callback-unwind");
                throw;
            }
        }
#else
        (void)service;
#endif
        return enter(token, std::move(arguments), site);
    }

    // The caller owns the iterator for one synchronous enumeration. Invoke
    // Dispose from the managed cleanup path, never during C++ unwinding.
    template<class Enumerator>
    std::unique_ptr<Enumerator> local_int_enumerate(
        Value source, Location site, const SequenceServiceSite* trace = nullptr, bool allow_null = false) {
        if (source.kind != Kind::Object) site.error(3, "invalid local enumerable receiver");
        site.nonnull(source);
        const auto type = storage_.type(source.bits);
        const auto* targets = local_cursor::find(plan_, type);
        if (!targets) site.error(5, "unbound local enumerable");

        struct Cursor final : Enumerator {
            Execution& vm;
            Location caller;
            const local_cursor::Targets& methods;
            const SequenceServiceSite* service;
            Storage::CallbackRoot source_root;
            Value receiver;
            Storage::CallbackRoot receiver_root;
            bool disposed = false;

            Cursor(Execution& execution, Location origin, const local_cursor::Targets& slots,
                   Value input, Value opened, uint32_t expected, const SequenceServiceSite* active)
                : vm(execution), caller(origin), methods(slots), service(active),
                  source_root(vm.storage_, input.bits), receiver(opened),
                  receiver_root(vm.storage_, receiver.bits) {
                caller.nonnull(receiver);
                if (receiver.kind != Kind::Object || vm.storage_.type(receiver.bits) != expected) {
                    caller.error(3, "invalid local enumerator result");
                }
            }

            Value invoke(local_cursor::Slot slot, Value target) const {
                return vm.sequence_callback(methods.at(slot), {target}, caller, service);
            }
            bool move_next() override {
                return invoke(local_cursor::Move, receiver).integer() != 0;
            }
            using Item = decltype(std::declval<const Enumerator&>().current());
            Item current() const override {
                const auto value = invoke(local_cursor::Current, receiver);
                if constexpr (sizeof(Item) == 8) {
                    if (value.kind != Kind::I64) caller.error(3, "invalid Int64 enumerator result");
                    return value.numeric().bits;
                } else {
                    if (value.kind != Kind::I32) caller.error(3, "invalid Int32 enumerator result");
                    return value.integer();
                }
            }
            void dispose() override {
                if (disposed) return;
                invoke(local_cursor::Dispose, receiver);
                disposed = true;
            }
        };
        const auto& open = plan_.methods.at(targets->at(local_cursor::Open));
        const auto result = open.signature.result;
        if (result.kind != Kind::Object || !result.token) site.error(3, "invalid iterator signature");
        Value opened;
        {
            Storage::CallbackRoot root(storage_, source.bits);
            opened = sequence_callback(targets->at(local_cursor::Open), {source}, site, trace);
        }
        if (allow_null && !opened.bits) return nullptr;
        return std::make_unique<Cursor>(*this, site, *targets, source, opened, result.token, trace);
    }
