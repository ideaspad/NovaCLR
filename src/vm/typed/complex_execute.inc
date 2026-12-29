    // Both components are copied by value. Like Int128 the high word travels
    // in index/count; neither word is a handle, object ID or frame address.
    static Value complex_pack(complex_number::Pair z) {
        auto value = Value::from({Kind::ComplexValue, complex_number::pack(z.real())});
        const auto imag = complex_number::pack(z.imag());
        value.index = static_cast<uint32_t>(imag);
        value.count = static_cast<uint32_t>(imag >> 32);
        return value;
    }

    static complex_number::Pair complex_unpack(const Value& value) {
        if (value.kind == Kind::F64) return {complex_number::unpack(value.numeric().bits), 0};
        if (value.kind != Kind::ComplexValue) throw StorageError{3, "invalid complex operand"};
        return {complex_number::unpack(value.numeric().bits),
                complex_number::unpack((uint64_t{value.count} << 32) | value.index)};
    }

    complex_number::Pair complex_box_value(uint32_t id) {
        const auto bits = storage_.unbox_complex(id);
        return {complex_number::unpack(bits[0]), complex_number::unpack(bits[1])};
    }

    Value complex_convert(const Value& input, uint8_t tag) {
        if (tag == 0x85) return complex_pack({big_integer::as_double(big_integer_read_int(input.bits)), 0});
        if (tag == 0x80) return complex_pack({complex_number::unpack(decimals_.to_floating(input.bits, false).bits), 0});
        if (tag == 0x82 || tag == 0x83) {
            const auto high = (uint64_t{input.count} << 32) | input.index;
            return complex_pack({complex_number::wide(input.numeric().bits, high, tag == 0x82), 0});
        }
        Number scalar = input.numeric();
        if (tag == 0x81) scalar = {Kind::F32, widen_half(input.bits)};
        if (tag == 0x19 || tag == 3 || tag == 5 || tag == 7 || tag == 9 || tag == 11)
            scalar = numeric_unary(0x76, scalar);
        if (scalar.kind != Kind::F64) scalar = numeric_unary(0x6c, scalar);
        return complex_pack({complex_number::unpack(scalar.bits), 0});
    }

    Value complex_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using C = complex_number::Op;
        using Pair = complex_number::Pair;
        const auto op = complex_number::operation(call);
        if (op == C::Convert) return complex_convert(args.at(0), static_cast<uint8_t>(call.id >> 8));
        if (op == C::Parse || op == C::TryParse) {
            const auto source = args.at(0);
            const auto style = args.at(1).kind == Kind::I32 ? args[1].bits : 231u;
            if (style & ~511u) site.error(6, "System.ArgumentException");
            std::u16string_view text;
            if (source.kind == Kind::ReadOnlyCharSpan)
                text = chars_.view(source.bits, source.index, source.count, strings_);
            else if (source.bits) text = strings_.text(source.bits);
            else if (op == C::Parse) site.error(6, "System.ArgumentNullException");
            Pair parsed{};
            const bool ok = complex_number::parse(text, style, parsed);
            if (op == C::Parse) {
                if (!ok) site.error(6, "System.OverflowException");
                return complex_pack(parsed);
            }
            const auto output = args.back();
            if (!output.frame || output.read_only || output.kind != Kind::ComplexAddress)
                site.error(3, "invalid complex destination");
            slot(output, site) = complex_pack(parsed);
            return Value::number(ok);
        }
        const auto real = [](double d) { return Value::from({Kind::F64, complex_number::pack(d)}); };
        if (call.signature.instance && op != C::Construct) {
            if (receiver.kind != Kind::ComplexAddress) site.error(3, "invalid complex receiver");
            const auto self = receiver.read_only ? complex_number::constant(receiver.bits) :
                                                   complex_unpack(slot(receiver, site));
            switch (op) {
            case C::Real: return real(self.real());
            case C::Imaginary: return real(self.imag());
            case C::Magnitude: return real(std::abs(self));
            case C::Phase: return real(std::arg(self));
            case C::Hash: return {complex_number::hash(self)};
            case C::EqualsObject:
                return Value::number(args.at(0).kind == Kind::Object &&
                    storage_.boxed(args[0].bits, Kind::ComplexValue) &&
                    complex_number::equivalent(self, complex_box_value(args[0].bits)));
            case C::Equals: return Value::number(complex_number::equivalent(self, complex_unpack(args.at(0))));
            case C::String: {
                const auto format = args.empty() || !args[0].bits ? std::u16string_view{} : strings_.text(args[0].bits);
                return {strings_.create(complex_number::format(self, format)), Kind::String};
            }
            case C::Format: {
                const auto dest = args.at(0);
                const auto spec = args.at(2);
                const auto text = complex_number::format(self, chars_.view(spec.bits, spec.index, spec.count, strings_));
                const bool fits = text.size() <= dest.count;
                if (fits && dest.kind == Kind::ByteSpan) {
                    // The supported invariant scalar formats are all ASCII.
                    for (uint32_t i = 0; i < text.size(); ++i)
                        bytes_.write(dest.bits, dest.index + i, static_cast<uint8_t>(text[i]));
                } else if (fits) chars_.copy(dest.bits, dest.index, text);
                write(args.at(1), {fits ? static_cast<uint32_t>(text.size()) : 0u}, site);
                return Value::number(fits);
            }
            default: site.error(3, "invalid complex instance operation");
            }
        }
        const auto x = complex_unpack(args.at(0));
        const auto y = args.size() > 1 ? complex_unpack(args[1]) : Pair{};
        if (op == C::Equal || op == C::NotEqual) return Value::number((op == C::Equal) == (x == y));
        if (op == C::Abs) return real(std::abs(x));
        if (op >= C::ComplexNumber && op <= C::Odd) return Value::number(complex_number::query(op, x));
        const auto value = complex_pack(complex_number::calculate(op, x, y, args[0].kind == Kind::F64,
                                                                args.size() > 1 && args[1].kind == Kind::F64));
        if (op == C::Construct && receiver.kind == Kind::ComplexAddress) {
            if (!receiver.frame || receiver.read_only) site.error(3, "invalid complex constructor location");
            slot(receiver, site) = value;
        }
        return value;
    }

