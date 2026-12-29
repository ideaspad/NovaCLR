    // These are invocation-local managed identities. The wrapper holds its
    // value directly and never creates an operating-system or COM handle.
    struct WrapperValue {
        Value payload{};
        uint32_t tag = 0;
        bool cancelled = false;
        int32_t count = 0, initial = 0, maximum = 0, generation = 0;
        int64_t threshold = 0;
    };
    std::vector<WrapperValue> wrappers_;

    Value wrapper_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        const auto argument = [&](const char* type, const char16_t* parameter) {
            const auto id = exception_id(type, site);
            exception_types_.at(id - 1).parameter = strings_.create(parameter);
            throw Raised{{6, site.token, site.il, type}, id};
        };
        if (wrapper::constructor(call)) {
            if (wrappers_.size() >= 32768) site.error(7, "wrapper allocation budget exhausted");
            WrapperValue record;
            record.tag = call.owner.token;
            const auto input = args.at(0);
            record.payload = input;
            if (call.id == wrapper::NewCollector) {
                record.initial = args.at(1).integer();
                record.maximum = args.size() == 3 ? args.at(2).integer() : INT32_MAX;
                if (record.initial < 0) argument("System.ArgumentOutOfRangeException", u"initialThreshold");
                if (record.maximum < 0) argument("System.ArgumentOutOfRangeException", u"maximumThreshold");
                if (record.initial > record.maximum) argument("System.ArgumentException", u"initialThreshold");
                record.threshold = record.initial;
                if (!input.bits) record.payload = {strings_.create(u""), Kind::String};
            } else if (call.id == wrapper::NewException) {
                Call getter{};
                getter.builtin = Builtin::ExceptionHResult;
                record.payload = input.bits ? builtin(getter, input, {}, site) : Value::number(0);
            } else if (record.tag == wrapper::BStr) {
                if (input.bits && input.kind != Kind::String) site.error(6, "System.InvalidCastException");
                record.payload = {input.bits, Kind::String};
            } else if (call.id == wrapper::NewObject) {
                if (record.tag == wrapper::Currency) {
                    if (input.kind != Kind::BoxedDecimal || !input.bits) argument("System.ArgumentException", u"obj");
                    record.payload = {input.bits - 1, Kind::Decimal};
                } else if (record.tag == wrapper::Error) {
                    if (input.kind != Kind::Object || !input.bits || !storage_.boxed(input.bits, Kind::I32) ||
                        boxed_enums_.count(input.bits)) argument("System.ArgumentException", u"errorCode");
                    record.payload = Value::number(storage_.unbox(input.bits));
                } else if (input.bits && input.kind != Kind::Object && input.kind != Kind::String &&
                           input.kind != Kind::Array) {
                    site.error(5, "unsupported wrapper reference");
                }
            }
            wrappers_.push_back(record);
            return {static_cast<uint32_t>(wrappers_.size()), Kind::InteropWrapper};
        }
        site.nonnull(receiver);
        if (receiver.kind != Kind::InteropWrapper || receiver.bits > wrappers_.size())
            site.error(3, "invalid wrapper reference");
        auto& record = wrappers_[receiver.bits - 1];
        if (record.tag != call.owner.token) site.error(3, "wrong wrapper owner");
        switch (call.id) {
        case wrapper::Name: case wrapper::Get: return record.payload;
        case wrapper::Cancel: return Value::number(record.cancelled);
        case wrapper::SetCancel: record.cancelled = args.at(0).bits != 0; return {};
        case wrapper::Count: return Value::number(record.count);
        case wrapper::Initial: return Value::number(record.initial);
        case wrapper::Maximum: return Value::number(record.maximum);
        case wrapper::Add: {
            if (record.count == INT32_MAX) site.error(6, "System.InvalidOperationException");
            if (++record.count < 0) site.error(6, "System.InvalidOperationException");
            if (record.count > record.threshold) {
                record.threshold = int64_t{record.count} + record.count / 10;
                const auto generation = record.generation;
                if (generation < gc::Heap::max_generation) ++record.generation;
                collect_roots(site, generation);
            }
            return {};
        }
        case wrapper::Remove: {
            if (record.count == INT32_MIN || --record.count < 0) site.error(6, "System.InvalidOperationException");
            const auto next = int64_t{record.count} + record.count / 10;
            if (next < record.threshold - record.threshold / 10) {
                record.threshold = std::max<int64_t>(next, record.initial);
                record.generation = 0;
            }
            return {};
        }
        default: site.error(3, "invalid wrapper operation");
        }
    }
