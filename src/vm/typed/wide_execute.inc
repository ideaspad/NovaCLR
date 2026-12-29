    static Value wide_pack(const big_integer::Words& words, Kind kind, uint32_t start = 0) {
        Value v{words.at(start), kind};
        v.high = words.at(start + 1);
        v.index = words.at(start + 2);
        v.count = words.at(start + 3);
        return v;
    }

    static Value wide_value(const big_integer::Int& n, Kind kind) {
        big_integer::validate_width(n, kind == Kind::Int128Bits ? 't' : 'T');
        return wide_pack(big_integer::twos(n, 4), kind);
    }

    void wide_write(const Value& dest, Value v, Location site) {
        if (dest.kind != Kind::NativeAddress || dest.read_only || !dest.frame)
            site.error(3, "invalid 128-bit output slot");
        slot(dest, site) = v;
    }

    // Unlike BigInteger, a short hexadecimal or binary string is always
    // zero-extended to the target width. Only the highest bit carries a sign.
    Value fixed_parse(const std::vector<Value>& args, Location site, uint32_t style,
                      bool attempt, bool sign, uint32_t width) {
        big_integer::validate_style(style);
        const auto source = args.at(0);
        std::u16string decoded;
        std::u16string_view text;
        if (source.kind == Kind::ReadOnlyCharSpan)
            text = chars_.view(source.bits, source.index, source.count, strings_);
        else if (source.kind == Kind::ReadOnlyByteSpan) {
            if (source.count > big_integer::max_text) big_integer::limit();
            decoded.reserve(source.count);
            for (uint32_t i = 0; i < source.count; ++i) {
                const auto byte = bytes_.read(source.bits, source.index + i);
                if (byte < 128u) decoded += static_cast<char16_t>(byte);
                else if (byte == 0xc2 && i + 1 < source.count &&
                         bytes_.read(source.bits, source.index + i + 1) == 0xa4) {
                    decoded += static_cast<char16_t>(0xa4);
                    ++i;
                } else decoded += static_cast<char16_t>(0xfffd);
            }
            text = decoded;
        } else if (source.bits) text = strings_.text(source.bits);
        else if (!attempt) site.error(6, "System.ArgumentNullException");

        const bool radix = (style & (512u | 1024u)) != 0;
        std::u16string padded;
        if (radix && !text.empty()) {
            if (text.size() > big_integer::max_text) big_integer::limit();
            const auto white = [](char16_t ch) { return ch == u' ' || (ch >= 9 && ch <= 13); };
            if (style & 1u) while (!text.empty() && white(text.front())) text.remove_prefix(1);
            if (style & 2u) while (!text.empty() && white(text.back())) text.remove_suffix(1);
            if (!text.empty()) {
                while (text.size() > 1 && text.front() == u'0') text.remove_prefix(1);
                padded = u"0";
                padded += text;
                text = padded;
            }
        }
        big_integer::Int n;
        const auto kind = wide_members::value(sign).kind;
        bool overflow = false;
        bool ok = big_integer::parse(text, style, n, big_values_, &overflow);
        const bool outside = radix ? big_integer::length(n) > width :
            sign ? big_integer::signed_length(n) >= width : n.negative || big_integer::length(n) > width;
        if (!attempt) {
            if (overflow) big_integer::overflow();
            if (!ok) big_integer::invalid();
            if (outside) big_integer::overflow();
        }
        ok = ok && !outside;
        if (width == 32) {
            const Value result{ok ? big_integer::twos(n, 1).front() : 0u};
            if (!attempt) return result;
            write(args.back(), result, site);
            return Value::number(ok);
        }
        const auto value = ok ? wide_pack(big_integer::twos(n, 4), kind) : Value{0, kind};
        if (!attempt) return value;
        wide_write(args.back(), value, site);
        return Value::number(ok);
    }

    Value wide_parse(const wide_members::Member& spec, bool sign, const std::vector<Value>& args, Location site) {
        const auto style = spec.args.size() >= 2 && spec.args[1] == 'N' ? args.at(1).bits : 7u;
        return fixed_parse(args, site, style, spec.op == wide_members::Op::TryParse, sign, 128);
    }

    std::u16string wide_text(const big_integer::Int& n, std::u16string_view spec) {
        if (!spec.empty() && (spec[0] == u'x' || spec[0] == u'X' || spec[0] == u'B' || spec[0] == u'b')) {
            const uint32_t bits = spec[0] == u'B' || spec[0] == u'b' ? 1u : 4u;
            uint32_t precision = 0;
            if (spec.size() > big_integer::max_text) big_integer::limit();
            for (size_t i = 1; i < spec.size(); ++i) {
                if (spec[i] < u'0' || spec[i] > u'9') throw StorageError{5, "custom wide integer format"};
                precision = precision * 10 + static_cast<uint32_t>(spec[i] - u'0');
                if (precision > big_integer::max_text) big_integer::limit();
            }
            const auto words = big_integer::twos(n, 4);
            const auto digits = n.negative ? 128 / bits : std::max(1u, (big_integer::length(n) + bits - 1) / bits);
            const auto count = std::max(precision, digits);
            big_values_.spend(count);
            const auto table = spec[0] == u'x' ? u"0123456789abcdef" : u"0123456789ABCDEF";
            std::u16string text(count, u'0');
            for (uint32_t i = 0; i < digits; ++i) {
                const auto bit = i * bits;
                text[count - 1 - i] = table[(words[bit / 32] >> (bit % 32)) & ((1u << bits) - 1)];
            }
            return text;
        }
        return big_integer::format(n, spec, big_values_);
    }

    Value wide_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using W = wide_members::Op;
        const auto id = call.id & 255u;
        if (id >= std::size(wide_members::members)) site.error(3, "invalid 128-bit member");
        const auto& spec = wide_members::members[id];
        const bool sign = (call.id & 0x100u) != 0;
        const auto kind = wide_members::value(sign).kind;
        const auto code = sign ? 't' : 'T';
        if (spec.op == W::Parse || spec.op == W::TryParse) return wide_parse(spec, sign, args, site);
        if (spec.op == W::Multiply) {
            const auto product = big_values_.multiply(big_integer_input(code, args.at(0)),
                                                      big_integer_input(code, args.at(1)));
            const auto words = big_integer::twos(product, 8);
            wide_write(args.at(2), wide_pack(words, kind), site);
            return wide_pack(words, kind, 4);
        }
        if (spec.op == W::Divide) {
            if (wide_pairs_.size() >= 65536) site.error(7, "wide integer pair storage limit");
            const auto qr = big_values_.divide(big_integer_input(code, args.at(0)), big_integer_input(code, args.at(1)));
            wide_pairs_.push_back({wide_value(qr.first, kind), wide_value(qr.second, kind)});
            return {static_cast<uint32_t>(wide_pairs_.size()), Kind::NativePair};
        }
        if (receiver.kind != Kind::NativeAddress || !receiver.frame)
            site.error(3, "invalid 128-bit receiver");
        auto self = slot(receiver, site);
        if (receiver.read_only) {
            if (self.kind != Kind::NativePair || !receiver.bits || receiver.bits > 2)
                site.error(3, "invalid 128-bit tuple receiver");
            self = self.bits ? wide_pairs_.at(self.bits - 1).at(receiver.bits - 1) : Value{0, call.owner.kind};
        }
        const auto value = big_integer_input(code, self);
        if (spec.op == W::Hash) {
            uint32_t hash = self.bits;
            for (auto part : {self.high, self.index, self.count}) hash = hash * 16777619u ^ part;
            return {hash};
        }
        if (spec.op == W::Compare || spec.op == W::Equal) {
            const auto other = args.at(0);
            if (!other.bits) return Value::number(spec.op == W::Compare);
            if (other.kind != Kind::Object || !storage_.boxed(other.bits, kind)) {
                if (spec.op == W::Compare) site.error(6, "System.ArgumentException");
                return Value::number(0);
            }
            const auto words = storage_.unbox_wide(other.bits, kind);
            const auto n = big_integer::from_twos({words[0], words[1], words[2], words[3]}, sign && (words[3] >> 31));
            const auto cmp = big_integer::compare(value, n);
            return Value::number(spec.op == W::Compare ? cmp : cmp == 0);
        }
        if (spec.op == W::Format) {
            const auto fmt = args.empty() || !args[0].bits ? std::u16string_view{} : strings_.text(args[0].bits);
            return {strings_.create(wide_text(value, fmt)), Kind::String};
        }
        const auto fmt = args.at(2);
        const auto output = wide_text(value, chars_.view(fmt.bits, fmt.index, fmt.count, strings_));
        const auto dest = args.at(0);
        const bool fits = output.size() <= dest.count;
        if (fits && dest.kind == Kind::ByteSpan) {
            for (uint32_t i = 0; i < output.size(); ++i)
                bytes_.write(dest.bits, dest.index + i, static_cast<uint8_t>(output[i]));
        } else if (fits) chars_.copy(dest.bits, dest.index, output);
        write(args.at(1), {fits ? static_cast<uint32_t>(output.size()) : 0u}, site);
        return Value::number(fits);
    }

