    Value utf8_operation(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        namespace fmt = utf8_text;
        const auto op = static_cast<fmt::Op>(call.id & 255);
        const auto tag = call.id >> 8;
        auto* self = receiver.kind == Kind::StandardFormatAddress ? &slot(receiver, site) : nullptr;
        const auto bits = self ? self->bits : 0u;
        const auto range = [&](const char16_t* parameter) {
            constexpr auto reason = "System.ArgumentOutOfRangeException";
            const auto id = exception_id(reason, site);
            auto& record = exception_types_.at(id - 1);
            record.parameter = strings_.create(parameter);
            record.message = exception_text(strings_, reason, 0, record.parameter);
            throw Raised{{6, site.token, site.il, reason}, id};
        };
        switch (op) {
        case fmt::Construct: case fmt::Implicit: {
            const auto value = fmt::pack(args[0].bits & 65535, op == fmt::Implicit ? 255 : args[1].bits & 255, range);
            const Value result{value, Kind::StandardFormat};
            if (self) *self = result;
            return result;
        }
        case fmt::Symbol: return {bits & 255};
        case fmt::Precision: return {bits >> 8};
        case fmt::HasPrecision: return {(bits >> 8) != 255};
        case fmt::IsDefault: return {bits == 0};
        case fmt::Hash: return {(bits & 255) ^ (bits >> 8)};
        case fmt::ToString: return {strings_.create(fmt::pattern(bits)), Kind::String};
        case fmt::ObjectEquals: {
            const auto value = args.at(0);
            return {value.bits && value.kind == Kind::Object && storage_.boxed(value.bits, Kind::StandardFormat) &&
                    storage_.unbox_i64(value.bits, Kind::StandardFormat) == bits};
        }
        case fmt::Equals: case fmt::NotEquals: {
            const bool equal = (self ? bits : args[0].bits) == args.back().bits;
            return {op == fmt::Equals ? equal : !equal};
        }
        case fmt::Parse: case fmt::TryParse: {
            const auto source = args.at(0);
            const auto text = source.kind == Kind::ReadOnlyCharSpan
                ? chars_.view(source.bits, source.index, source.count, strings_)
                : source.bits ? std::u16string_view(strings_.text(source.bits)) : std::u16string_view{};
            uint32_t value = 0;
            const bool ok = fmt::specification(text, value, range);
            const Value result{value, Kind::StandardFormat};
            if (op == fmt::TryParse) {
                slot(args.at(1), site) = result;
                return {ok};
            }
            if (!ok) fmt::invalid();
            return result;
        }
        case fmt::Write: {
            const auto output = fmt::render(tag, args.at(0).numeric(), args.at(3).bits, decimals_, guids_, offsets_);
            const auto dest = borrowed_view(args.at(1), site);
            const bool ok = output.size() <= dest.length;
            if (ok) for (uint32_t i = 0; i < output.size(); ++i) dest.set(i, static_cast<uint8_t>(output[i]));
            write(args.at(2), {ok ? static_cast<uint32_t>(output.size()) : 0u}, site);
            return {ok};
        }
        case fmt::Read: {
            const auto source = borrowed_view(args.at(0), site);
            if (source.length > 0x800000u) site.error(7, "UTF-8 input limit");
            std::string input(source.length, 0);
            for (uint32_t i = 0; i < source.length; ++i) input[i] = static_cast<char>(source.get(i));
            uint64_t value = 0;
            size_t consumed = 0;
            const auto ok = fmt::parse(input, tag, args.at(3).bits & 65535, value, consumed,
                                       decimals_, guids_, offsets_);
            write(args.at(1), Value::from({fmt::scalar(tag, false).kind, value}), site);
            write(args.at(2), {static_cast<uint32_t>(consumed)}, site);
            return {ok};
        }
        default: site.error(3, "invalid UTF-8 operation");
        }
    }
