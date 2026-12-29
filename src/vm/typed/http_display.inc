uint32_t UriValues::header_string(uint32_t id, StringPool& strings) const {
    using namespace network_option;
    if (!id || id > options_.size()) throw StorageError{3, "invalid HTTP record"};
    const auto& item = options_[id - 1];
    const auto& v = item.values;
    const auto str = [&](uint32_t key) -> Text { return key ? strings.text(key) : Text{}; };
    const auto decimal = [](uint64_t value) {
        const auto raw = std::to_string(value);
        return std::u16string(raw.begin(), raw.end());
    };
    std::u16string out;
    switch (item.owner) {
    case Media: case Coding: case Disposition: {
        out = str(v[0]);
        if (v[10]) { out += u"; "; out += str(v[10]); }
        else if (item.owner == Media && v[1]) { out += u"; charset="; out += str(v[1]); }
        if (item.owner == Media && v[2]) { out += u"; boundary=\""; out += str(v[2]); out += u'"'; }
        if (item.owner == Disposition && !v[10]) {
            constexpr Text names[] = {u"", u"name", u"filename", u"filename*"};
            for (size_t i = 1; i <= 3; ++i) {
                if (!v[i]) continue;
                const auto field = str(v[i]);
                out += u"; ";
                out += names[i];
                out += u'=';
                if (i == 3) {
                    if (!http_token(field) || field.find_first_of(u"'*%") != Text::npos)
                        throw StorageError{5, "encoded HTTP filename"};
                    out += u"utf-8''";
                }
                const bool quote = !http_token(field);
                if (quote) out += u'"';
                out += field;
                if (quote) out += u'"';
            }
        }
        break;
    }
    case Product: case Authentication: case NameValue:
        out = str(item.first);
        if (!str(item.second).empty()) {
            out += item.owner == Product ? u'/' : item.owner == NameValue ? u'=' : u' ';
            out += str(item.second);
        }
        break;
    case ProductInfo:
        if (v[0]) {
            if (v[0] > options_.size() || options_[v[0] - 1].owner != Product)
                throw StorageError{3, "invalid product reference"};
            return header_string(v[0], strings);
        }
        out = str(v[1]);
        break;
    case Via:
        if (v[2]) { out = str(v[2]); out += u'/'; }
        out += str(v[0]);
        out += u' ';
        out += str(v[1]);
        if (v[3]) { out += u' '; out += str(v[3]); }
        break;
    case Warning:
        out = decimal(v[0]);
        out.insert(0, 3 - out.size(), u'0');
        out += u' ';
        out += str(v[1]);
        out += u' ';
        out += str(v[2]);
        break;
    case EntityTag:
        if (v[1]) out = u"W/";
        out += str(v[0]);
        break;
    case ContentRange: {
        const auto wide = [&](size_t i) { return decimal(v[i] | (uint64_t{v[i + 1]} << 32)); };
        out = str(v[0]);
        out += u' ';
        out += v[2] ? wide(3) + u"-" + wide(5) : u"*";
        out += u'/';
        out += v[1] ? wide(7) : u"*";
        break;
    }
    case HeaderRange:
        out = str(v[0]);
        out += u'=';
        out += str(v[1]);
        break;
    case HeaderCondition:
        if (v[0]) {
            if (v[0] > options_.size() || options_[v[0] - 1].owner != EntityTag)
                throw StorageError{3, "invalid range condition tag"};
            return header_string(v[0], strings);
        }
        [[fallthrough]];
    case HeaderRetry:
        out = str(v[1]);
        break;
    case HeaderPair: case QualityMedia: case QualityCoding:
        if (item.owner == HeaderPair) {
            out = str(item.first);
            if (!str(item.second).empty()) { out += u'='; out += str(item.second); }
        } else out = str(v[0]);
        if (v[10]) { out += u"; "; out += str(v[10]); }
        break;
    case Quality:
        out = str(v[0]);
        if (v[2]) out += u"; q=" + http_record::quality_text(v[1]);
        break;
    case Cache: {
        const auto add = [&](Text part, uint32_t seconds = 0) {
            if (!out.empty()) out += u", ";
            out += part;
            if (seconds) out += u"=" + decimal(seconds - 1);
        };
        if (v[1]) add(u"no-store");
        if (v[3]) add(u"no-transform");
        if (v[4]) add(u"only-if-cached");
        if (v[5]) add(u"public");
        if (v[7]) add(u"must-revalidate");
        if (v[8]) add(u"proxy-revalidate");
        if (v[0]) add(u"no-cache");
        if (item.first) add(u"max-age", item.first);
        if (item.second) add(u"s-maxage", item.second);
        if (v[2]) add(u"max-stale", v[9]);
        if (item.local) add(u"min-fresh", item.local);
        if (v[6]) add(u"private");
        if (v[10]) add(str(v[10]));
        break;
    }
    default: throw StorageError{3, "unsupported HTTP record text"};
    }
    return strings.create(out);
}
