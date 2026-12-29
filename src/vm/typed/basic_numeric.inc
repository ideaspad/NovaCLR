    // Val consumes only the numeric prefix and ignores embedded whitespace.
    // Its integral radix literals infer a signed width from their magnitude.
    static Number val_radix(std::u16string_view s, uint32_t base_value) {
        uint64_t n = 0;
        size_t i = 0;
        for (; i < s.size(); ++i) {
            const auto ch = s[i];
            const uint32_t digit = ch >= u'0' && ch <= u'9' ? ch - u'0' :
                ch >= u'A' && ch <= u'F' ? ch - u'A' + 10 : ch >= u'a' && ch <= u'f' ? ch - u'a' + 10 : 16;
            if (digit >= base_value) break;
            if (n > (UINT64_MAX - digit) / base_value) overflow();
            n = n * base_value + digit;
        }
        const auto suffix = i < s.size() ? s[i] : u'\0';
        if ((suffix == u'%' && n > UINT16_MAX) || (suffix == u'&' && n > UINT32_MAX)) overflow();
        const auto width = n > UINT32_MAX ? 64 : n > UINT16_MAX || suffix == u'&' ? 32 : 16;
        const auto sign = uint64_t{1} << (width - 1);
        const auto magnitude = (n & sign) ? (sign + sign) - n : n;
        return double_number((n & sign) ? -static_cast<double>(magnitude) : static_cast<double>(n));
    }

    Number val_text(std::u16string_view source) {
        std::u16string s;
        s.reserve(source.size());
        for (const auto ch : source) {
            if (ch != u' ' && ch != u'\r' && ch != u'\n' && ch != u'\t' && ch != u'\u3000') s.push_back(ch);
        }
        if (s.size() >= 2 && s[0] == u'&') {
            if (s[1] == u'h' || s[1] == u'H') return val_radix(std::u16string_view(s).substr(2), 16);
            if (s[1] == u'o' || s[1] == u'O') return val_radix(std::u16string_view(s).substr(2), 8);
        }
        const auto digit = [&](size_t n) { return n < s.size() && s[n] >= u'0' && s[n] <= u'9'; };
        size_t i = !s.empty() && (s[0] == u'+' || s[0] == u'-') ? 1 : 0;
        const auto start = i;
        while (digit(i)) ++i;
        const auto decimal_point = i < s.size() && s[i] == u'.';
        bool fractional = false;
        if (decimal_point) {
            const auto first = ++i;
            while (digit(i)) ++i;
            fractional = i != first;
        }
        if (i == start + (decimal_point ? 1u : 0u)) return double_number(0);
        if (i < s.size() && (s[i] == u'E' || s[i] == u'e' || s[i] == u'D' || s[i] == u'd')) {
            const auto exponent = i;
            s[i++] = u'E';
            if (i < s.size() && (s[i] == u'+' || s[i] == u'-')) ++i;
            const auto first = i;
            while (digit(i)) ++i;
            if (first == i) i = exponent;
        }
        const auto parsed = scalar_parse(std::u16string_view(s).substr(0, i), 511, 13);
        const auto result = floating({13, parsed.bits});
        if (!std::isfinite(result)) overflow();
        if (i < s.size()) {
            const auto suffix = s[i];
            const uint8_t target = suffix == u'%' ? 6 : suffix == u'&' ? 8 : suffix == u'!' ? 12 : 0;
            if (target) {
                if (fractional && target != 12) bad_cast();
                return change({target, change({13, parsed.bits}, target).bits}, 13);
            }
        }
        return double_number(result);
    }

    Number val(Number value) {
        if (!value.bits) return double_number(0);
        if (value.kind == Kind::String) return val_text(strings.text(static_cast<uint32_t>(value.bits)));
        if (value.kind != Kind::Object) argument_error();
        const auto id = static_cast<uint32_t>(value.bits);
        if (!storage.type(id)) argument_error();
        const auto scalar = unbox(value);
        if (scalar.tag == 3) {
            const auto ch = static_cast<char16_t>(scalar.bits);
            return double_number(ch >= u'0' && ch <= u'9' ? ch - u'0' : 0);
        }
        return convert(scalar, 13);
    }

    Number bounds(Number array, Number dimension, bool upper) {
        const auto id = static_cast<uint32_t>(array.bits);
        if (!id) null_argument();
        if (dimension.bits != 1) throw StorageError{6, "System.RankException"};
        uint32_t length;
        switch (array.kind) {
        case Kind::Array: case Kind::ObjectArray: length = static_cast<uint32_t>(storage.length(id)); break;
        case Kind::StringArray: length = static_cast<uint32_t>(strings.array_length(id)); break;
        case Kind::CharArray: length = chars.size(id); break;
        case Kind::ByteArray: length = bytes.size(id); break;
        default: unsupported();
        }
        return integer(upper ? length - 1u : 0u);
    }
