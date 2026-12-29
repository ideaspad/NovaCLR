// Additional invariant header forms. Hierarchical lists never contact a transport.
namespace http_record {

uint32_t quality_milli(Text value, Fields& fields) {
    if (value.empty() || (value.front() != u'0' && value.front() != u'1')) bad_header();
    uint32_t result = value.front() == u'1' ? 1000u : 0u;
    if (value.size() == 1) {
        const double exact = result ? 1.0 : 0.0;
        std::memcpy(&fields[3], &exact, sizeof(exact));
        return result;
    }
    if (value[1] != u'.') bad_header();
    uint32_t position = 100;
    double weight = 1.0;
    double number = value.front() == u'1' ? 1.0 : 0.0;
    for (size_t i = 2; i < value.size(); ++i) {
        if (!digit(value[i]) || (value.front() == u'1' && value[i] != u'0')) bad_header();
        if (i <= 16) {
            weight *= 10.0;
            number = number * 10.0 + (value[i] - u'0');
        }
        if (position) result += (value[i] - u'0') * position;
        else if (i == 5 && value[i] >= u'5') ++result;
        position /= 10;
    }
    const auto exact = number / weight;
    std::memcpy(&fields[3], &exact, sizeof(exact));
    return result;
}

void parse_quality(Text input, Fields& fields, StringPool& strings) {
    const auto semicolon = input.find(u';') != Text::npos;
    const auto name = next(input, u";");
    token(name);
    if (semicolon) {
        if (compare_char_text(next(input, u"="), u"q", true)) bad_header();
        fields[1] = quality_milli(input, fields);
        fields[2] = 1;
    }
    fields[0] = strings.create(name);
}

template<class Record>
void parse_cache(Text input, Record& item, StringPool& strings) {
    auto& flags = item.values;
    std::u16string extra;
    while (!input.empty()) {
        bool quote = false;
        size_t pos = 0;
        for (; pos < input.size(); ++pos) {
            if (input[pos] == u'"') quote = !quote;
            if (!quote && input[pos] == u',') break;
        }
        auto field = trim(input.substr(0, pos));
        input = pos < input.size() ? trim(input.substr(pos + 1)) : Text{};
        if (field.empty()) continue;
        const auto supplied = field.find(u'=') != Text::npos;
        const auto key = next(field, u"=");
        token(key);
        if (supplied) {
            if (!field.empty() && field.front() == u'"') quoted(field);
            else token(field);
        }
        const auto match = [&](Text what) { return !compare_char_text(key, what, true); };
        const auto number = [&] {
            const auto n = decimal_value(field);
            if (n > INT32_MAX) bad_header();
            return static_cast<uint32_t>(n + 1);
        };
        if (match(u"max-age")) item.first = number();
        else if (match(u"s-maxage")) item.second = number();
        else if (match(u"min-fresh")) item.local = number();
        else if (match(u"max-stale")) {
            flags[2] = 1;
            flags[9] = supplied ? number() : 0;
        } else {
            constexpr Text keys[] = {u"no-cache", u"no-store", u"max-stale", u"no-transform", u"only-if-cached",
                                     u"public", u"private", u"must-revalidate", u"proxy-revalidate"};
            const auto found = std::find_if(std::begin(keys), std::end(keys), match);
            if (found != std::end(keys)) {
                const size_t index = static_cast<size_t>(found - std::begin(keys));
                if (supplied) {
                    if ((index != 0 && index != 6) || field.front() != u'"') bad_header();
                    throw StorageError{5, "cache field-name list unavailable"};
                }
                flags[index] = 1;
            } else {
                if (!extra.empty()) extra += u", ";
                extra += key;
                if (supplied) { extra += u'='; extra += field; }
            }
        }
    }
    if (!extra.empty()) flags[10] = strings.create(extra);
}

}  // namespace http_record
