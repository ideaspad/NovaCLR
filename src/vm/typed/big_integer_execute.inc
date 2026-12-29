    big_integer::Int big_integer_read_int(uint32_t handle) {
        if ((handle & 0x80000000u) == 0) return big_values_.get(handle);
        const auto idx = (handle & 0x7fffffffu) - 1u;
        const auto bv = linked_big_values_.at(idx);
        big_integer::Int out;
        if (bv.bits_ref == 0) {
            if (bv.sign == 0) return out;
            out.negative = bv.sign < 0;
            out.words.push_back(bv.sign < 0 ? static_cast<uint32_t>(0u - static_cast<uint32_t>(bv.sign))
                                            : static_cast<uint32_t>(bv.sign));
            return out;
        }
        if (!storage_.alive(bv.bits_ref)) throw StorageError{3, "dangling BigInteger limb array"};
        const auto len = storage_.length(bv.bits_ref);
        big_values_.spend(static_cast<size_t>(len));
        out.words.reserve(static_cast<size_t>(len));
        for (int32_t i = 0; i < len; ++i)
            out.words.push_back(static_cast<uint32_t>(storage_.element(bv.bits_ref, i)));
        out.negative = bv.sign < 0;
        out.trim();
        return out;
    }

    big_integer::Int big_integer_input(char code, Value source) {
        using namespace big_integer;
        if (code == 'C') {
            const auto z = complex_unpack(source);
            if (z.imag() != 0) big_integer::overflow();
            return big_integer::from_binary64(complex_number::pack(z.real()));
        }
        if (code == 'B') return big_integer_read_int(source.bits);
        if (code == 'f' || code == 'd' || code == 'e') {
            auto number = source.numeric();
            if (code == 'e') number = {Kind::F32, widen_half(source.bits)};
            if (number.kind == Kind::F32) number = numeric_unary(0x6c, number);
            return from_binary64(number.bits);
        }
        if (code == 'm') {
            const auto words = decimals_.get(source.bits);
            Int result{{words[0], words[1], words[2]}, (words[3] >> 31) != 0};
            result.trim();
            const auto scale = (words[3] >> 16) & 255u;
            for (uint32_t i = 0; i < scale; ++i) divide_small(result, 10);
            return result;
        }
        if (code == 't' || code == 'T')
            return from_twos({source.bits, source.high, source.index, source.count}, code == 't' && (source.count >> 31));
        return from_word(source.numeric().bits, signed_code(code), width(code));
    }

    big_integer::Int big_integer_box_value(uint32_t id) {
        bool sign = false;
        auto words = storage_.unbox_big_integer(id, sign);
        big_values_.spend(words.size());
        return {std::move(words), sign};
    }

    Value big_integer_cast(const big_integer::Int& a, char code) {
        using namespace big_integer;
        if (code == 'm') {
            if (a.size() > 3) overflow();
            return Value::from(decimals_.from_parts(a.at(0), a.at(1), a.at(2), a.negative, 0));
        }
        if (code == 'f' || code == 'd' || code == 'e') {
            const auto n = binary64(as_double(a));
            if (code == 'e') return {narrow_half(n.bits), Kind::HalfBits};
            return Value::from(code == 'f' ? numeric_unary(0x6b, n) : n);
        }
        validate_width(a, code);
        const auto kind = big_integer::stack(code).kind;
        if (code == 't' || code == 'T') {
            const auto bits = twos(a, 4);
            Value value{bits[0], kind};
            value.high = bits[1];
            value.index = bits[2];
            value.count = bits[3];
            return value;
        }
        const auto bits = a.negative ? 0 - low64(a) : low64(a);
        return Value::from({kind, kind == Kind::I64 ? bits : static_cast<uint32_t>(bits)});
    }

    Value big_integer_result(big_integer::Int a) {
        return {big_values_.store(std::move(a)), Kind::BigValue};
    }

    void big_integer_write(Value output, Value value, Location site) {
        if (output.kind != Kind::BigAddress || output.read_only || !output.frame)
            site.error(3, "invalid BigInteger output slot");
        slot(output, site) = value;
    }

    Value big_integer_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using namespace big_integer;
        using BigOp = big_integer::Op;
        if (call.id >= std::size(big_integer::members)) site.error(3, "invalid BigInteger member");
        const auto& spec = big_integer::members[call.id];
        const auto operation = spec.op;
        const auto get = [&](size_t i) { return big_integer_input(spec.args[i], args.at(i)); };
        const auto store = [&](Int n) { return big_integer_result(std::move(n)); };
        const auto flag = [](bool b) { return Value::number(b ? 1 : 0); };
        if (operation == BigOp::Construct || operation == BigOp::From) {
            Int n;
            if (spec.args.front() == 'r' || spec.args.front() == 'a') {
                const bool span = spec.args.front() == 'r';
                const auto input = args.at(0);
                if (!span && !input.bits) site.error(6, "System.ArgumentNullException");
                const auto count = span ? input.count : bytes_.size(input.bits);
                n = from_bytes(count, span && args.at(1).bits, span && args.at(2).bits,
                               [&](uint32_t i) { return bytes_.read(input.bits, input.index + i); });
            } else n = get(0);
            const auto value = store(std::move(n));
            if (operation == BigOp::Construct && receiver.kind == Kind::BigAddress)
                big_integer_write(receiver, value, site);
            return value;
        }
        if (operation == BigOp::Parse || operation == BigOp::TryParse) {
            const auto source = args.at(0);
            const uint32_t style = spec.args.size() >= 2 && spec.args[1] == 'N' ? args[1].bits : 7u;
            validate_style(style);
            std::u16string_view text;
            if (source.kind == Kind::ReadOnlyCharSpan)
                text = chars_.view(source.bits, source.index, source.count, strings_);
            else if (source.bits) text = strings_.text(source.bits);
            else if (operation == BigOp::Parse) site.error(6, "System.ArgumentNullException");
            Int n;
            const bool ok = big_integer::parse(text, style, n, big_values_);
            if (operation == BigOp::Parse) {
                if (!ok) big_integer::invalid();
                return store(std::move(n));
            }
            big_integer_write(args.back(), store(std::move(n)), site);
            return flag(ok);
        }
        if (operation == BigOp::Zero) return {0, Kind::BigValue};
        if (operation == BigOp::One || operation == BigOp::MinusOne) return store(small(1, operation == BigOp::MinusOne));
        if (spec.instance && (receiver.kind != Kind::BigAddress || !receiver.frame))
            site.error(3, "invalid BigInteger receiver");
        const Int a = spec.instance ? big_integer_read_int(slot(receiver, site).bits) : get(0);
        switch (operation) {
        case BigOp::To: return big_integer_cast(a, spec.result);
        case BigOp::Sign: return Value::number(a.sign());
        case BigOp::IsEven: return flag(!a.bit(0));
        case BigOp::IsOdd: return flag(a.bit(0));
        case BigOp::IsOne: return flag(!a.negative && a.one());
        case BigOp::IsZero: return flag(a.zero());
        case BigOp::IsNegative: return flag(a.negative);
        case BigOp::IsPositive: return flag(!a.negative);
        case BigOp::IsPow2: return flag(!a.negative && single_bit(a));
        case BigOp::Plus: return args.at(0);
        case BigOp::Negate: return store(negate(a));
        case BigOp::Abs: return store(a.negative ? negate(a) : a);
        case BigOp::Inc: return store(add(a, small(1)));
        case BigOp::Dec: return store(add(a, small(1, true)));
        case BigOp::Not: return store(add(negate(a), small(1, true)));
        case BigOp::BitLength: return Value::from({Kind::I64, signed_length(a)});
        case BigOp::Leading: case BigOp::Trailing: case BigOp::PopCount: case BigOp::Log2:
            return store(small(count_bits(a, operation)));
        case BigOp::ShiftLeft: case BigOp::ShiftRight: case BigOp::LogicalRight:
        case BigOp::RotateLeft: case BigOp::RotateRight:
            return store(big_integer::shift(a, args.at(1).integer(), operation));
        case BigOp::Pow: {
            const auto power = args.at(1).integer();
            if (power < 0) big_integer::range();
            return store(big_values_.power(a, small(static_cast<uint32_t>(power))));
        }
        case BigOp::Log: case BigOp::Log10: {
            double base = operation == BigOp::Log ? std::exp(1.) : 10.;
            if (args.size() == 2) {
                const auto bits = args[1].numeric().bits;
                std::memcpy(&base, &bits, sizeof base);
            }
            return Value::from(binary64(logarithm(a, base)));
        }
        case BigOp::Hash: {
            uint32_t hash = 0;
            for (auto i = a.size(); i; --i) hash = hash * 16777619u ^ a.at(i - 1);
            return {a.negative ? 0 - hash : hash};
        }
        case BigOp::ByteCount: return {byte_count(a, args.at(0).bits != 0)};
        case BigOp::Bytes: {
            const auto data = big_integer::bytes(a, !args.empty() && args[0].bits, !args.empty() && args[1].bits);
            const auto id = bytes_.create(static_cast<int32_t>(data.size()));
            for (uint32_t i = 0; i < data.size(); ++i) bytes_.write(id, i, data[i]);
            return {id, Kind::ByteArray};
        }
        case BigOp::Write: {
            const auto dest = args.at(0);
            const auto data = big_integer::bytes(a, args.at(2).bits != 0, args.at(3).bits != 0);
            const bool fits = data.size() <= dest.count;
            if (fits) {
                for (uint32_t i = 0; i < data.size(); ++i) bytes_.write(dest.bits, dest.index + i, data[i]);
            }
            write(args.at(1), {fits ? static_cast<uint32_t>(data.size()) : 0u}, site);
            return flag(fits);
        }
        case BigOp::Format: {
            const auto format = args.empty() || !args[0].bits ? std::u16string_view{} : strings_.text(args[0].bits);
            return {strings_.create(big_integer::format(a, format, big_values_)), Kind::String};
        }
        case BigOp::TryFormat: {
            const auto dest = args.at(0);
            const auto fmt = args.at(2);
            const auto text = big_integer::format(a, chars_.view(fmt.bits, fmt.index, fmt.count, strings_), big_values_);
            const bool fits = text.size() <= dest.count;
            if (fits) chars_.copy(dest.bits, dest.index, text);
            write(args.at(1), {fits ? static_cast<uint32_t>(text.size()) : 0u}, site);
            return flag(fits);
        }
        default: break;
        }
        if (spec.args == "o") {
            const auto& value = args.at(0);
            if (!value.bits) return flag(operation == BigOp::Compare);
            if (value.kind != Kind::Object || !storage_.boxed(value.bits, Kind::BigValue)) {
                if (operation == BigOp::Compare) site.error(6, "System.ArgumentException");
                return flag(false);
            }
            const auto cmp = big_integer::compare(a, big_integer_box_value(value.bits));
            return operation == BigOp::Compare ? Value::number(cmp) : flag(cmp == 0);
        }
        const auto b = get(spec.instance ? 0 : 1);
        const auto order = big_integer::compare(a, b);
        switch (operation) {
        case BigOp::Compare: return Value::number(order);
        case BigOp::Equal: return flag(order == 0);
        case BigOp::NotEqual: return flag(order != 0);
        case BigOp::Greater: return flag(order > 0);
        case BigOp::GreaterEqual: return flag(order >= 0);
        case BigOp::Less: return flag(order < 0);
        case BigOp::LessEqual: return flag(order <= 0);
        case BigOp::Clamp: {
            const auto bound = get(2);
            if (big_integer::compare(b, bound) > 0) site.error(6, "System.ArgumentException");
            return order < 0 ? args[1] : big_integer::compare(a, bound) > 0 ? args[2] : args[0];
        }
        case BigOp::Max: return args[order < 0 ? 1 : 0];
        case BigOp::Min: return args[order > 0 ? 1 : 0];
        case BigOp::MaxMagnitude: case BigOp::MinMagnitude: {
            const auto cmp = big_integer::magnitude(a, b);
            const auto test = cmp ? cmp : order;
            return args[(operation == BigOp::MaxMagnitude ? test < 0 : test > 0) ? 1 : 0];
        }
        case BigOp::CopySign: return a.negative == b.negative ? args[0] : store(negate(a));
        case BigOp::Add: return store(add(a, b));
        case BigOp::Sub: return store(add(a, negate(b)));
        case BigOp::Mul: return store(big_values_.multiply(a, b));
        case BigOp::Div: case BigOp::Rem: case BigOp::DivRem: {
            auto pair = big_values_.divide(a, b);
            if (operation == BigOp::Rem) return store(std::move(pair.second));
            if (spec.result == 'P') {
                if (native_pairs_.size() >= 65536) site.error(7, "integer pair storage limit");
                native_pairs_.push_back({store(std::move(pair.first)).numeric(),
                                         store(std::move(pair.second)).numeric()});
                return {static_cast<uint32_t>(native_pairs_.size()), Kind::NativePair};
            }
            const auto quotient = store(std::move(pair.first));
            if (operation == BigOp::DivRem) big_integer_write(args.back(), store(std::move(pair.second)), site);
            return quotient;
        }
        case BigOp::Gcd: return store(big_values_.gcd(a, b));
        case BigOp::ModPow: {
            const auto modulus = get(2);
            return store(big_values_.power(a, b, &modulus));
        }
        case BigOp::Or: case BigOp::Xor: case BigOp::And: return store(logical(a, b, operation));
        default: site.error(3, "invalid BigInteger operation");
        }
    }

