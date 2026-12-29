// The jar owns copies. Result collections hold aliases to those copies.
// All storage and clocks belong to this execution; no ambient cookie store is used.
namespace {
namespace cookie_data {

[[noreturn]] void invalid() { throw UriFailure{"System.Net.CookieException", {}}; }

bool same(Text left, Text right) { return !compare_char_text(left, right, true); }

Text unquoted(Text value) {
    return value.size() >= 2 && value.front() == u'"' && value.back() == u'"'
        ? value.substr(1, value.size() - 2) : value;
}

Text domain_name(Text value) {
    if (!value.empty() && value.front() == u'.') value.remove_prefix(1);
    return value;
}

bool domain_match(Text host, Text domain, bool explicit_domain) {
    domain = domain_name(domain);
    if (domain.empty() || domain.size() > host.size()) return false;
    const auto offset = host.size() - domain.size();
    if (offset && (!explicit_domain || host[offset - 1] != u'.' || domain.find(u'.') == Text::npos))
        return false;
    return same(host.substr(offset), domain);
}

bool path_match(Text request, Text allowed) {
    allowed = unquoted(allowed);
    if (allowed.empty()) return true;
    if (request.substr(0, allowed.size()) != allowed) return false;
    return request.size() == allowed.size() || allowed.back() == u'/' || request[allowed.size()] == u'/';
}

bool port_match(uint32_t port, Text list) {
    if (list.empty()) return true;
    list = unquoted(list);
    while (!list.empty()) {
        if (list.front() == u',' || list.front() == u' ') { list.remove_prefix(1); continue; }
        uint32_t n = 0;
        if (!digit(list.front())) return false;
        while (!list.empty() && digit(list.front())) {
            n = n * 10 + (list.front() - u'0');
            if (n > 65535) return false;
            list.remove_prefix(1);
        }
        if (port == n) return true;
    }
    return false;
}

std::u16string decimal(uint32_t value) {
    const auto n = std::to_string(value);
    return {n.begin(), n.end()};
}

uint32_t positive(Text input) {
    if (input.empty()) invalid();
    uint32_t n = 0;
    for (auto c : input) {
        if (!digit(c) || n > (INT32_MAX - static_cast<uint32_t>(c - u'0')) / 10) invalid();
        n = n * 10 + (c - u'0');
    }
    return n;
}

// Split attributes and multiple cookie definitions while retaining quoted separators.
Text next_part(Text& input, bool& end) {
    bool quoted = false;
    for (size_t i = 0; i < input.size(); ++i) {
        const auto c = input[i];
        if (c == u'\n' || c == u'\r' || !c) invalid();
        if (c == u'"') quoted = !quoted;
        if (quoted || (c != u';' && c != u',')) continue;
        if (c == u',' && i >= 8 && same(input.substr(0, 8), u"expires=") &&
            input.substr(0, i).find(u',') == Text::npos) continue;
        const auto result = trimmed(input.substr(0, i));
        input = trimmed(input.substr(i + 1));
        end = c == u',';
        return result;
    }
    if (quoted) invalid();
    const auto result = trimmed(input);
    input = {};
    end = true;
    return result;
}

Text split(Text& value) {
    const auto index = value.find(u'=');
    const auto name = trimmed(value.substr(0, index));
    value = index == Text::npos ? Text{} : trimmed(value.substr(index + 1));
    return name;
}

bool expired(uint64_t date) { return (date & date_tick_mask) && date_elapsed(date); }

}  // namespace cookie_data
}  // namespace

const UriValues::NetworkOption& UriValues::cookie_at(uint32_t id) const {
    if (!id || id > options_.size() || options_[id - 1].owner != network_option::CookieValue)
        throw StorageError{3, "invalid cookie record"};
    return options_[id - 1];
}

uint32_t UriValues::cookie_string(uint32_t id, StringPool& strings) const {
    const auto& item = cookie_at(id);
    const auto& fields = item.values;
    const auto text_at = [&](uint32_t ref) -> Text { return ref ? strings.text(ref) : Text{}; };
    std::u16string output;
    if (fields[7]) output = u"$Version=" + cookie_data::decimal(fields[7]) + u"; ";
    output += text_at(item.first);
    output += u'=';
    output += text_at(fields[3]);
    if (fields[7]) {
        if (fields[8] && !text_at(fields[2]).empty()) {
            output += u"; $Path=";
            output += text_at(fields[2]);
        }
        if (fields[9] && !text_at(fields[1]).empty()) {
            output += u"; $Domain=";
            output += text_at(fields[1]);
        }
        if (!text_at(item.second).empty()) {
            output += u"; $Port=";
            output += text_at(item.second);
        }
    }
    if (output == u"=") output.clear();
    return strings.create(output);
}

bool UriValues::cookie_equal(uint32_t left, uint32_t right, const StringPool& strings) const {
    const auto& first = cookie_at(left);
    const auto& other = cookie_at(right);
    const auto txt = [&](uint32_t id) -> Text { return id ? strings.text(id) : Text{}; };
    return cookie_data::same(txt(first.first), txt(other.first)) &&
        cookie_data::same(txt(first.values[1]), txt(other.values[1])) &&
        txt(first.values[2]) == txt(other.values[2]) && txt(first.values[3]) == txt(other.values[3]) &&
        first.values[7] == other.values[7];
}

uint32_t UriValues::cookie_hash(uint32_t id, const StringPool& strings) const {
    const auto& item = cookie_at(id);
    const auto hash = [&](uint32_t ref, bool fold) { return ordinal_string_hash(ref ? Text(strings.text(ref)) : Text{}, fold); };
    auto result = hash(item.first, true);
    result = result * 31 + hash(item.values[1], true);
    result = result * 31 + hash(item.values[2], false);
    result = result * 31 + hash(item.values[3], false);
    return result * 31 + item.values[7];
}

void UriValues::trim_cookies(uint32_t receiver, const StringPool& strings, bool reserve) {
    auto& limits = options_.at(receiver - 1).values;
    // A capacity reduction first makes space for a pending insertion.
    const auto per_domain = limits[1] - static_cast<uint32_t>(reserve);
    const auto total = limits[0] - static_cast<uint32_t>(reserve);
    // Drop oldest entries in each domain before applying the global limit.
    if (limits[3] > per_domain) {
        std::vector<std::pair<Text, uint32_t>> domains;
        for (auto it = http_items_.end(); it != http_items_.begin();) {
            --it;
            if (it->owner != receiver) continue;
            const auto domain = cookie_data::domain_name(strings.text(cookie_at(it->value).values[1]));
            auto found = std::find_if(domains.begin(), domains.end(),
                [&](const auto& pair) { return cookie_data::same(pair.first, domain); });
            if (found == domains.end()) {
                domains.emplace_back(domain, 0u);
                found = domains.end() - 1;
            }
            if (++found->second > per_domain) {
                it = http_items_.erase(it);
                --limits[3];
            }
        }
    }
    if (limits[3] > total) {
        auto excess = limits[3] - total;
        http_items_.erase(std::remove_if(http_items_.begin(), http_items_.end(), [&](const HttpItem& item) {
            if (!excess || item.owner != receiver) return false;
            --excess;
            --limits[3];
            return true;
        }), http_items_.end());
    }
}

Number UriValues::invoke_cookie(const Call& call, uint32_t receiver, const Arguments& args, StringPool& strings) {
    using namespace network_option;
    using Action = cookie_data::Op;
    const auto action = static_cast<Action>(call.id & ~(ip_operation_flag | option_operation_flag));
    const auto a = static_cast<uint32_t>(args[0].bits);
    const auto b = static_cast<uint32_t>(args[1].bits);
    const auto str = [&](uint32_t id) -> Text { return id ? strings.text(id) : Text{}; };
    const auto checked = [&](uint32_t id, uint32_t owner) -> NetworkOption& {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > options_.size() || options_[id - 1].owner != owner)
            throw StorageError{3, "invalid cookie owner"};
        return options_[id - 1];
    };
    const auto publish_record = [&](NetworkOption value) {
        if (options_.size() >= 8192) throw StorageError{7, "cookie record limit"};
        options_.push_back(value);
        return static_cast<uint32_t>(options_.size());
    };
    const auto append = [&](uint32_t container, uint32_t value) {
        if (http_items_.size() >= 1024) throw StorageError{7, "HTTP collection item limit"};
        http_items_.push_back({container, 0, value});
    };
    const auto owner = call.owner.token;
    auto& source = checked(receiver, owner);
    if (owner == CookieValue) {
        switch (action) {
        case Action::Expired: return {Kind::I32, cookie_data::expired(source.expires)};
        case Action::SetExpired:
            if (a) source.expires = date_utc_clock();
            return {};
        case Action::Created: return {Kind::DateTime, source.created};
        case Action::Expires: return {Kind::DateTime, source.expires};
        case Action::SetExpires: source.expires = args[0].bits; return {};
        default: throw StorageError{3, "invalid cookie operation"};
        }
    }
    if (owner == HttpClientConfig || owner == SocketsConfig) {
        if (action == Action::SetContainer) {
            if (a) checked(a, Jar);
            else if (owner == HttpClientConfig) throw UriFailure{"System.ArgumentNullException", u"value"};
            source.local = a;
            return {};
        }
        if (action != Action::Container) throw StorageError{3, "invalid container property"};
        if (source.local) return {Kind::IoRecord, source.local};
        NetworkOption empty{Jar, 0, 0, 0};
        empty.values = {300, 20, 4096};
        const auto id = publish_record(empty);
        checked(receiver, owner).local = id;
        return {Kind::IoRecord, id};
    }
    if (owner != Jar) throw StorageError{3, "invalid cookie container"};
    const auto maximum = source.values[2];
    const bool has_uri = action != Action::Add && action != Action::AddList && action != Action::All;
    std::u16string path, host;
    uint32_t port = 0;
    bool secure = false;
    if (has_uri) {
        if (!a) throw UriFailure{"System.ArgumentNullException", u"uri"};
        const auto& dest = get(a);
        if (!dest.absolute()) throw UriFailure{"System.InvalidOperationException", {}};
        const auto& target = dest.value;
        host.assign(target.host().begin(), target.host().end());
        path.assign(target.absolute_path().begin(), target.absolute_path().end());
        port = target.port();
        secure = target.scheme() == "https";
    }
    if (action == Action::All || action == Action::Select || action == Action::Header) {
        std::vector<uint32_t> matched;
        for (auto it = http_items_.begin(); it != http_items_.end();) {
            if (it->owner != receiver) { ++it; continue; }
            const auto& c = cookie_at(it->value);
            const auto& v = c.values;
            if (!has_uri) matched.push_back(it->value);
            else if (cookie_data::domain_match(host, str(v[1]), v[9] != 0) && cookie_data::path_match(path, str(v[2]))) {
                if (cookie_data::expired(c.expires)) {
                    it = http_items_.erase(it);
                    --source.values[3];
                    continue;
                }
                if ((!v[6] || secure) && cookie_data::port_match(port, str(c.second))) matched.push_back(it->value);
            }
            ++it;
        }
        if (has_uri) {
            std::stable_sort(matched.begin(), matched.end(), [&](uint32_t left, uint32_t right) {
                const auto& l = cookie_at(left).values;
                const auto& r = cookie_at(right).values;
                if (l[9] != r[9]) return l[9] < r[9];
                if (str(l[1]).size() != str(r[1]).size()) return str(l[1]).size() > str(r[1]).size();
                return str(l[2]).size() > str(r[2]).size();
            });
        }
        if (action == Action::Header) {
            std::u16string output;
            for (auto id : matched) {
                if (!output.empty()) output += u"; ";
                output += strings.text(cookie_string(id, strings));
                if (output.size() > 65519) throw StorageError{7, "cookie header limit"};
            }
            return {Kind::String, strings.create(output)};
        }
        const auto list = publish_record({CookieList, 0, 0, 0});
        for (auto id : matched) append(list, id);
        return {Kind::IoRecord, list};
    }
    const auto store = [&](NetworkOption c) {
        auto& v = c.values;
        if (!has_uri && str(v[1]).empty()) throw UriFailure{"System.ArgumentException", u"cookie"};
        const auto valid = [](Text s) {
            return cookie_data::unquoted(s).size() != s.size() || s.find_first_of(u";,") == Text::npos;
        };
        if (str(c.first).empty() || str(c.first).front() == u'$' || str(v[3]).size() > maximum ||
            !valid(str(v[3])) || !valid(str(v[0])) || !valid(str(v[2]))) cookie_data::invalid();
        if (v[9]) {
            const auto domain = str(v[1]);
            if (domain.empty() || domain.find_first_of(u" \r\n\t,;/") != Text::npos ||
                (has_uri && !cookie_data::domain_match(host, domain, true))) cookie_data::invalid();
        } else if (has_uri) v[1] = strings.create(host);
        if (!v[8]) {
            const auto slash = path.rfind(u'/');
            v[2] = strings.create(slash == Text::npos || slash == 0 ? std::u16string(u"/") : path.substr(0, slash));
        }
        if (has_uri && !cookie_data::port_match(port, str(c.second))) cookie_data::invalid();
        auto found = std::find_if(http_items_.begin(), http_items_.end(), [&](const HttpItem& entry) {
            if (entry.owner != receiver) return false;
            const auto& old = cookie_at(entry.value);
            return cookie_data::same(str(c.first), str(old.first)) && v[9] == old.values[9] &&
                cookie_data::same(cookie_data::domain_name(str(v[1])), cookie_data::domain_name(str(old.values[1]))) &&
                str(v[2]) == str(old.values[2]);
        });
        if (cookie_data::expired(c.expires)) {
            if (found != http_items_.end()) {
                http_items_.erase(found);
                --checked(receiver, Jar).values[3];
            }
            return;
        }
        const auto id = publish_record(c);
        if (found == http_items_.end()) {
            append(receiver, id);
            ++checked(receiver, Jar).values[3];
            trim_cookies(receiver, strings);
        } else found->value = id;
    };
    if (action == Action::Parse) {
        if (!b) throw UriFailure{"System.ArgumentNullException", u"cookieHeader"};
        const auto input = std::u16string(str(b));
        Text remain = trimmed(input);
        while (!remain.empty()) {
            bool end = false;
            auto field = cookie_data::next_part(remain, end);
            const auto name = cookie_data::split(field);
            if (name.empty()) cookie_data::invalid();
            NetworkOption value{CookieValue, strings.create(name), 0, 0};
            value.created = date_utc_clock();
            auto& fields = value.values;
            fields[0] = fields[1] = fields[2] = strings.create(u"");
            fields[3] = strings.create(field);
            while (!end && !remain.empty()) {
                auto val = cookie_data::next_part(remain, end);
                const auto key = cookie_data::split(val);
                if (cookie_data::same(key, u"domain") && !fields[9]) {
                    fields[1] = strings.create(cookie_data::unquoted(val));
                    fields[9] = 1;
                } else if (cookie_data::same(key, u"path") && !fields[8]) {
                    fields[2] = strings.create(val);
                    fields[8] = 1;
                } else if (cookie_data::same(key, u"comment")) fields[0] = strings.create(val);
                else if (cookie_data::same(key, u"discard")) fields[4] = 1;
                else if (cookie_data::same(key, u"httponly")) fields[5] = 1;
                else if (cookie_data::same(key, u"secure")) fields[6] = 1;
                else if (cookie_data::same(key, u"version")) fields[7] = cookie_data::positive(cookie_data::unquoted(val));
                else if (cookie_data::same(key, u"port")) {
                    if (!http_record::cookie_port(val)) cookie_data::invalid();
                    value.second = strings.create(val);
                    fields[7] = 1;
                } else if (cookie_data::same(key, u"max-age")) {
                    const auto seconds = cookie_data::positive(cookie_data::unquoted(val));
                    value.expires = value.created + uint64_t{seconds} * 10000000;
                } else if (cookie_data::same(key, u"expires")) {
                    if (!date_http_utc(val, value.expires)) cookie_data::invalid();
                }
            }
            store(value);
        }
        return {};
    }
    const auto id = has_uri ? b : a;
    if (action == Action::Add || action == Action::AtUri) {
        if (!id) throw UriFailure{"System.ArgumentNullException", u"cookie"};
        store(checked(id, CookieValue));
    } else if (action == Action::AddList || action == Action::ListAtUri) {
        if (!id) throw UriFailure{"System.ArgumentNullException", u"cookies"};
        checked(id, CookieList);
        std::vector<uint32_t> entries;
        for (const auto& item : http_items_) if (item.owner == id) entries.push_back(item.value);
        for (auto entry : entries) store(cookie_at(entry));
    } else throw StorageError{3, "invalid cookie container operation"};
    return {};
}
