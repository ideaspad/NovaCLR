    // The VB named styles use different .NET numeric formatting paths.
    // Standard and Currency use fixed-point round-to-even, whereas custom
    // placeholders (including VB Fixed) round a 15-significant-digit buffer.
    struct NumericStyle {
        int digits = 2;
        int optional = 0;
        bool group = false;
        bool leading = true;
        bool parentheses = false;
        bool currency = false;
        bool percent = false;
        bool standard = false;
        bool scientific = false;
    };

    static std::string decimal_digits(double value, const NumericStyle& style) {
        char buffer[640];
        if (style.standard || style.scientific) {
            const auto mode = style.scientific ? std::chars_format::scientific : std::chars_format::fixed;
            const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value, mode, style.digits);
            if (result.ec != std::errc{}) unsupported();
            std::string s(buffer, result.ptr);
            if (style.scientific) std::replace(s.begin(), s.end(), 'e', 'E');
            return s;
        }
        const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::scientific, 14);
        if (result.ec != std::errc{}) unsupported();
        const auto mark = std::find(buffer, result.ptr, 'e');
        if (mark == result.ptr || result.ptr - mark < 3) unsupported();
        int exponent = 0;
        for (auto p = mark + 2; p != result.ptr; ++p) exponent = exponent * 10 + (*p - '0');
        const auto decimal = 1 + (mark[1] == '-' ? -exponent : exponent);
        std::string digits;
        for (auto p = buffer; p != mark; ++p) if (*p != '.') digits.push_back(*p);
        if (decimal < 1) digits.insert(0, static_cast<size_t>(1 - decimal), '0');
        const auto retain = static_cast<size_t>(std::max(1, decimal) + style.digits);
        const bool carry = retain < digits.size() && digits[retain] >= '5';
        digits.resize(retain, '0');
        if (carry) {
            auto pos = digits.size();
            while (pos && digits[pos - 1] == '9') digits[--pos] = '0';
            if (pos) ++digits[pos - 1];
            else digits.insert(0, 1, '1');
        }
        if (style.digits) digits.insert(digits.size() - style.digits, 1, '.');
        return digits;
    }

    Number numeric_output(double value, const NumericStyle& style) {
        if (style.digits < 0 || style.digits > 256) unsupported();
        if (style.percent) value *= 100;
        if (std::isnan(value)) return text(u"NaN");
        if (!std::isfinite(value)) return text(value < 0 ? u"-Infinity" : u"Infinity");
        auto s = decimal_digits(std::abs(value), style);
        for (int i = 0; i < style.optional && !s.empty() && s.back() == '0'; ++i) s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
        if (!style.leading && !s.empty() && s.front() == '0') s.erase(0, 1);
        if (style.group) {
            auto end = s.find('.');
            if (end == s.npos) end = s.size();
            while (end > 3) s.insert(end -= 3, 1, ',');
        }
        std::u16string output;
        const bool negative = std::signbit(value) && (!s.empty() || style.currency);
        if (negative) output += style.parentheses ? u'(' : u'-';
        if (style.currency) output += u'\u00a4';
        output.append(s.begin(), s.end());
        if (style.percent) output += u'%';
        if (negative && style.parentheses) output += u')';
        return text(output);
    }

    Number format_number(const Method& method, const std::vector<Number>& args) {
        const auto input = unbox(args[0]);
        const bool named = method.name == "Format";
        NumericStyle style;
        if (!named) {
            style.currency = method.name == "FormatCurrency";
            style.percent = method.name == "FormatPercent";
            const auto digits = interp::signed_bits(static_cast<uint32_t>(args.at(1).bits));
            if (digits < -1 && style.currency) throw StorageError{6, "System.ArgumentOutOfRangeException"};
            if (digits < -1 || (digits > 99 && !style.percent)) argument_error();
            if (digits >= 0) style.digits = digits;
            const auto option = [&](size_t index, bool fallback) {
                const auto v = interp::signed_bits(static_cast<uint32_t>(args.at(index).bits));
                if (v == -2) return fallback;
                if (v != -1 && v != 0) argument_error();
                return v != 0;
            };
            style.leading = option(2, true);
            style.parentheses = option(3, style.currency);
            style.group = option(4, true);
            if (!input.tag) return text(u"");
            if (input.tag == 3 || (input.tag == 2 && (style.percent || style.currency))) bad_cast();
            const auto number = floating(input);
            style.standard = style.currency && (style.leading || std::abs(number) >= 1.0);
            return numeric_output(number, style);
        }
        if (!input.tag) return text(u"");
        const auto id = static_cast<uint32_t>(args.at(1).bits);
        const auto name = id ? std::u16string_view(strings.text(id)) : std::u16string_view{};
        if (name.empty()) return convert(input, 14);
        const auto equals = [&](std::u16string_view key) { return equal_ascii(name, key); };
        const bool general = equals(u"General Number");
        const bool yes = equals(u"Yes/No");
        const bool on = equals(u"On/Off");
        const bool logical = equals(u"True/False");
        const bool fixed = equals(u"Fixed");
        style.currency = equals(u"Currency");
        style.percent = equals(u"Percent");
        style.standard = style.currency || equals(u"Standard");
        style.group = style.standard;
        style.parentheses = style.currency;
        style.scientific = equals(u"Scientific");
        if (yes || on || logical || general || fixed || style.standard || style.percent || style.scientific) {
            double number;
            try {
                number = floating(input);
            } catch (const StorageError& e) {
                if (e.status != 6 || input.tag != 14) throw;
                return args[0];
            }
            if (general) return convert(input, 14);
            if (yes) return text(number != 0 ? u"Yes" : u"No");
            if (on) return text(number != 0 ? u"On" : u"Off");
            if (logical) return text(number != 0 ? u"True" : u"False");
            return numeric_output(number, style);
        }
        if (input.tag == 2 || input.tag == 3 || input.tag == 14) return text(name);
        if (equals(u"G")) return convert(input, 14);
        const auto initial = name.front();
        if (initial == u'N' || initial == u'n' || initial == u'F' || initial == u'f') {
            style.standard = true;
            style.group = initial == u'N' || initial == u'n';
            if (name.size() > 1) {
                style.digits = 0;
                for (const auto ch : name.substr(1)) {
                    if (ch < u'0' || ch > u'9' || style.digits > 25) unsupported();
                    style.digits = style.digits * 10 + (ch - u'0');
                }
            }
        } else {
            bool point = false;
            style.leading = false;
            style.digits = 0;
            for (const auto ch : name) {
                if (ch == u',' && !point) style.group = true;
                else if (ch == u'.' && !point) point = true;
                else if (ch == u'%' && !style.percent) style.percent = true;
                else if (ch == u'0' || ch == u'#') {
                    if (point) {
                        if (++style.digits > 256) unsupported();
                        style.optional = ch == u'#' ? style.optional + 1 : 0;
                    } else if (ch == u'0') {
                        if (style.leading) unsupported();
                        style.leading = true;
                    }
                } else unsupported();
            }
        }
        return numeric_output(floating(input), style);
    }

    Number format_date(Number value, uint64_t mode, bool conversion = false) {
        std::u16string_view format;
        switch (mode) {
        case 0: {
            const auto ticks = value.bits & date_tick_mask;
            constexpr uint64_t day = 864000000000ull;
            // VB date-to-string conversions also recognize the OLE Automation epoch.
            const auto time_only = ticks < day || (conversion && ticks / day == 693593);
            format = time_only ? u"T" : ticks % day ? u"G" : u"d";
            break;
        }
        case 1: format = u"D"; break;
        case 2: format = u"d"; break;
        case 3: format = u"T"; break;
        case 4: format = u"HH:mm"; break;
        default: argument_error();
        }
        return text(date_output(value, format, OffsetValues{}));
    }
