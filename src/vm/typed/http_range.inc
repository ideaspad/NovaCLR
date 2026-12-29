namespace http_record {
std::u16string header_decimal(uint64_t n) {
    const auto ascii = std::to_string(n);
    return {ascii.begin(), ascii.end()};
}

std::u16string range_set(Text value) {
    std::u16string out;
    while (!value.empty()) {
        auto part = next(value, u",");
        if (part.empty()) continue;
        if (part.find(u'-') == Text::npos) bad_header();
        const auto left = next(part, u"-");
        if (part.empty() && left.empty()) bad_header();
        const auto first = left.empty() ? 0u : decimal_value(left);
        const auto last = part.empty() ? UINT64_MAX : decimal_value(part);
        if (last < first) bad_header();
        if (!out.empty()) out += u", ";
        if (!left.empty()) out += header_decimal(first);
        out += u'-';
        if (!part.empty()) out += header_decimal(last);
    }
    if (out.empty()) bad_header();
    return out;
}

Text parameter(Text& input, char16_t separator = u';') {
    bool quoted_value = false;
    for (size_t i = 0; i < input.size(); ++i) {
        const auto c = input[i];
        if (quoted_value && c == u'\\') { ++i; continue; }
        if (c == u'"') quoted_value = !quoted_value;
        if (c != separator || quoted_value) continue;
        const auto result = trim(input.substr(0, i));
        input = trim(input.substr(i + 1));
        if (input.empty()) bad_header();
        return result;
    }
    if (quoted_value) bad_header();
    const auto result = trim(input);
    input = {};
    return result;
}

Text named_value(Text& value) {
    const bool specified = value.find(u'=') != Text::npos;
    const auto key = next(value, u"=");
    token(key);
    if (specified) {
        if (!value.empty() && value.front() == u'"') quoted(value);
        else token(value);
    }
    return key;
}

// Replace only the first matching parameter. Unknown parameters, quoted values
// and ordering survive a CharSet, Name or file name update.
std::u16string parameters(Text input, uint32_t* charset, StringPool& strings,
                          bool replace = false, Text new_value = {}, Text key = u"charset") {
    std::u16string output;
    bool found = false;
    while (!input.empty()) {
        auto field = parameter(input);
        const auto name = named_value(field);
        if (!compare_char_text(name, key, true) && !found) {
            found = true;
            if (charset) *charset = field.empty() ? 0 : strings.create(field);
            if (replace) {
                if (new_value.empty()) continue;
                field = new_value;
            }
        }
        if (!output.empty()) output += u"; ";
        output += name;
        if (!field.empty()) { output += u'='; output += field; }
    }
    if (replace && !found && !new_value.empty()) {
        if (!output.empty()) output += u"; ";
        output += key;
        output += u'=';
        output += new_value;
    }
    return output;
}

std::u16string quality_text(uint32_t milli) {
    if (milli >= 1000) return u"1.0";
    auto digits = header_decimal(1000 + milli).substr(1);
    while (digits.size() > 1 && digits.back() == u'0') digits.pop_back();
    return u"0." + digits;
}

uint32_t quality_argument(uint64_t bits) {
    double number = 0;
    std::memcpy(&number, &bits, sizeof(number));
    if (!(number >= 0 && number <= 1)) throw UriFailure{"System.ArgumentOutOfRangeException", u"quality"};
    return static_cast<uint32_t>(1000 * number + 0.5);
}
}  // namespace http_record
