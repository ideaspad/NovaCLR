// Build a temporary structural key over the current fields. Text views only
// live during the comparison or hash and the string pool is never modified.
namespace http_equality {
struct Part {
    uint32_t number;
    Text value;
    bool fold;
    bool operator==(const Part& other) const {
        return number == other.number && fold == other.fold && !compare_char_text(value, other.value, fold);
    }
};

template<class Records>
std::vector<Part> key(const Records& records, uint32_t id, const StringPool& strings) {
    using namespace network_option;
    const auto get = [&](uint32_t index) -> const auto& {
        if (!index || index > records.size()) throw StorageError{3, "invalid HTTP value reference"};
        return records[index - 1];
    };
    const auto& item = get(id);
    const auto& v = item.values;
    std::vector<Part> parts;
    const auto number = [&](uint32_t n) { parts.push_back({n, {}, false}); };
    const auto str = [&](uint32_t i) -> Text { return i ? strings.text(i) : Text{}; };
    const auto field = [&](Text value, bool fold = true) { parts.push_back({0, value, fold}); };
    const auto token_or_quote = [&](Text value) { field(value, value.empty() || value.front() != u'"'); };
    const auto parameters = [&](char16_t separator = u';') {
        using Entry = std::pair<Text, Text>;
        std::vector<Entry> list;
        auto input = str(v[10]);
        while (!input.empty()) {
            if (list.size() >= 256) throw StorageError{7, "HTTP parameter count limit"};
            auto value = http_record::parameter(input, separator);
            const auto name = http_record::named_value(value);
            list.emplace_back(name, value);
        }
        if (item.owner == Media) {
            if (!v[10] && v[1]) list.emplace_back(u"charset", str(v[1]));
            if (v[2]) list.emplace_back(u"boundary", str(v[2]));
        }
        if (item.owner == Disposition && !v[10]) {
            if (v[1]) list.emplace_back(u"name", str(v[1]));
            if (v[2]) list.emplace_back(u"filename", str(v[2]));
            if (v[3]) list.emplace_back(u"filename*", str(v[3]));
        }
        std::sort(list.begin(), list.end(), [](const Entry& a, const Entry& b) {
            const auto name = compare_char_text(a.first, b.first, true);
            if (name) return name < 0;
            const bool quoted = !a.second.empty() && a.second.front() == u'"';
            if (quoted != (!b.second.empty() && b.second.front() == u'"')) return quoted;
            return compare_char_text(a.second, b.second, !quoted) < 0;
        });
        for (const auto& pair : list) {
            field(pair.first);
            token_or_quote(pair.second);
        }
    };
    number(item.owner == QualityMedia ? Media : item.owner == QualityCoding ? Coding : item.owner);
    switch (item.owner) {
    case Product: case Authentication: case NameValue: case HeaderPair:
        field(str(item.first));
        if (item.owner == Product || item.owner == Authentication) field(str(item.second), item.owner == Product);
        else token_or_quote(str(item.second));
        if (item.owner == HeaderPair) parameters();
        break;
    case ProductInfo:
        if (v[0]) {
            const auto& product = get(v[0]);
            if (product.owner != Product) throw StorageError{3, "invalid nested product"};
            field(str(product.first));
            field(str(product.second));
        }
        field(str(v[1]), false);
        break;
    case EntityTag: field(str(v[0]), false); number(v[1]); break;
    case Warning: number(v[0]); field(str(v[1])); field(str(v[2]), false); break;
    case Via: field(str(v[0])); field(str(v[1])); field(str(v[2])); field(str(v[3]), false); break;
    case Media: case Coding: case Disposition: case QualityMedia: case QualityCoding:
        field(str(v[0]));
        parameters();
        break;
    case Quality:
        field(str(v[0]));
        number(v[2]);
        number(v[3]);
        number(v[3] || (v[4] & 0x7fffffffu) ? v[4] : 0u);
        break;
    case HeaderRange: field(str(v[0])); field(str(v[1])); break;
    case ContentRange:
        field(str(v[0]));
        for (size_t i = 1; i <= 8; ++i) number(v[i]);
        break;
    case HeaderCondition:
        if (v[0]) {
            const auto& tag = get(v[0]);
            if (tag.owner != EntityTag) throw StorageError{3, "invalid range condition tag"};
            field(str(tag.values[0]), false);
            number(tag.values[1]);
            break;
        }
        [[fallthrough]];
    case HeaderRetry: field(str(v[1])); break;
    case Cache:
        number(item.first); number(item.second); number(item.local);
        for (size_t i = 0; i < 10; ++i) number(v[i]);
        parameters(u',');
        break;
    default: throw StorageError{3, "invalid HTTP value type"};
    }
    return parts;
}
}  // namespace http_equality

bool UriValues::header_equal(uint32_t left, uint32_t right, const StringPool& strings) const {
    if (left == right) return true;
    return http_equality::key(options_, left, strings) == http_equality::key(options_, right, strings);
}

uint32_t UriValues::header_hash(uint32_t id, const StringPool& strings) const {
    uint32_t result = 17u;
    for (const auto& part : http_equality::key(options_, id, strings)) {
        result = result * 31u + part.number;
        result = result * 31u + ordinal_string_hash(part.value, part.fold);
    }
    return result;
}
