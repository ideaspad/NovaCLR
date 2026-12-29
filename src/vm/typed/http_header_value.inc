// Common header grammar for the typed data records. Parsers consume the whole
// field; no implicit concatenation of separate list elements is performed.
namespace http_record {
[[noreturn]] void bad_header() { throw UriFailure{"System.FormatException", {}}; }

Text trim(Text value) {
    while (!value.empty() && (value.front() == u' ' || value.front() == u'\t')) value.remove_prefix(1);
    while (!value.empty() && (value.back() == u' ' || value.back() == u'\t')) value.remove_suffix(1);
    return value;
}

Text next(Text& value, Text delimiters) {
    const auto pos = value.find_first_of(delimiters);
    const auto part = trim(value.substr(0, pos));
    value = pos == Text::npos ? Text{} : trim(value.substr(pos + 1));
    return part;
}

void token(Text value) {
    if (!http_token(value)) bad_header();
}

void required(uint32_t id, Text value, Text parameter) {
    if (!id) throw UriFailure{"System.ArgumentNullException", parameter};
    if (value.empty()) throw UriFailure{"System.ArgumentException", parameter};
}

void quoted(Text value, bool comment = false) {
    const char16_t start = comment ? u'(' : u'"';
    const char16_t end = comment ? u')' : u'"';
    if (value.size() < 2 || value.front() != start || value.back() != end) bad_header();
    unsigned depth = 0;
    for (size_t i = 1; i + 1 < value.size(); ++i) {
        if (value[i] == u'\\') {
            if (++i + 1 >= value.size()) bad_header();
        } else if (comment && value[i] == start) {
            if (++depth > 32) bad_header();
        } else if (value[i] == end) {
            if (!depth) bad_header();
            --depth;
        }
    }
    if (depth) bad_header();
}

void media_type(Text value) {
    const auto slash = value.find(u'/');
    if (slash == Text::npos) bad_header();
    token(value.substr(0, slash));
    token(value.substr(slash + 1));
}

void agent(Text value) {
    if (http_token(value)) return;
    if (value.empty() || value.find_first_of(u" \t\r\n,;/") != Text::npos) bad_header();
    const auto colon = value.rfind(u':');
    if (colon == Text::npos || !colon || colon + 1 == value.size()) bad_header();
    token(value.substr(0, colon));
    for (auto c : value.substr(colon + 1)) if (!digit(c)) bad_header();
}

uint64_t decimal_value(Text value) {
    if (value.empty()) bad_header();
    uint64_t bits = 0;
    for (auto c : value) {
        if (!digit(c) || bits > (uint64_t{INT64_MAX} - (c - u'0')) / 10) bad_header();
        bits = bits * 10 + (c - u'0');
    }
    return bits;
}

using Fields = std::array<uint32_t, 11>;
void range_fields(Fields& fields, Text unit, bool has_range, bool has_length, uint64_t from,
                  uint64_t to, uint64_t length, StringPool& strings, bool parse) {
    token(unit);
    const auto invalid = [&](Text name) {
        if (parse) bad_header();
        throw UriFailure{"System.ArgumentOutOfRangeException", name};
    };
    if (has_range && from > INT64_MAX) invalid(u"from");
    if (has_range && (to > INT64_MAX || from > to)) invalid(u"to");
    if (has_length && (length > INT64_MAX || (has_range && to >= length))) invalid(u"length");
    fields[0] = strings.create(unit);
    fields[1] = has_length;
    fields[2] = has_range;
    const auto store = [&](size_t i, uint64_t v) {
        fields[i] = static_cast<uint32_t>(v);
        fields[i + 1] = static_cast<uint32_t>(v >> 32);
    };
    store(3, from);
    store(5, to);
    store(7, length);
}

void parse_range(Text input, Fields& fields, StringPool& strings) {
    const auto unit = next(input, u" \t");
    auto span = next(input, u"/");
    const bool has_range = span != u"*";
    const bool has_length = input != u"*";
    uint64_t from = 0, to = 0;
    if (has_range) {
        from = decimal_value(next(span, u"-"));
        to = decimal_value(span);
    }
    range_fields(fields, unit, has_range, has_length, from, to,
                 has_length ? decimal_value(input) : 0, strings, true);
}

void parse_params(Text input, uint32_t owner, Fields& fields, StringPool& strings) {
    const auto value = next(input, u";");
    if (owner == Media) media_type(value);
    else token(value);
    fields[0] = strings.create(value);
    std::u16string parameters_text;
    while (!input.empty()) {
        const auto key = next(input, u"=");
        token(key);
        if (input.empty()) bad_header();
        bool escape = false, in_quote = false;
        size_t pos = 0;
        for (; pos < input.size(); ++pos) {
            if (escape) escape = false;
            else if (in_quote && input[pos] == u'\\') escape = true;
            else if (input[pos] == u'"') in_quote = !in_quote;
            else if (!in_quote && input[pos] == u';') break;
        }
        auto part = trim(input.substr(0, pos));
        if (part.empty()) bad_header();
        if (part.front() == u'"') quoted(part);
        else token(part);
        if (!parameters_text.empty()) parameters_text += u"; ";
        parameters_text += key;
        parameters_text += u'=';
        parameters_text += part;
        const auto match = [&](Text expected) { return !compare_char_text(key, expected, true); };
        uint32_t slot = 0;
        if (owner == Media && match(u"charset")) slot = 1;
        if (owner == Disposition) {
            if (match(u"name")) slot = 1;
            if (match(u"filename")) slot = 2;
            if (match(u"filename*")) {
                if (part.substr(0, 7) != u"utf-8''" || part.find(u'%') != Text::npos)
                    throw StorageError{5, "unsupported encoded HTTP parameter"};
                part.remove_prefix(7);
                slot = 3;
            }
        }
        if (owner == Disposition && part.size() > 1 && part.front() == u'"')
            part = part.substr(1, part.size() - 2);
        if (slot && !fields[slot]) fields[slot] = strings.create(part);
        input = pos == input.size() ? Text{} : trim(input.substr(pos + 1));
    }
    if (!parameters_text.empty()) fields[10] = strings.create(parameters_text);
}
}  // namespace http_record
