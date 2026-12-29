// A collection is a live view of one header of one message. Its item handles
// share the invocation's bounded HTTP storage with raw fields and cookie lists.
Number UriValues::invoke_header_list(const Call& call, uint32_t receiver, const Arguments& args,
                                     StringPool& strings) {
    using namespace network_option;
    using Action = http_lists::Op;
    const auto operation = static_cast<Action>(call.id & ~(ip_operation_flag | option_operation_flag));
    const auto owner = call.owner.token;
    const auto a = static_cast<uint32_t>(args[0].bits);
    const auto b = static_cast<uint32_t>(args[1].bits);
    const auto str = [&](uint32_t id) -> Text { return id ? strings.text(id) : Text{}; };
    const auto entry = [&](uint32_t id, uint32_t type) -> const NetworkOption& {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > options_.size() || options_[id - 1].owner != type)
            throw StorageError{3, "invalid HTTP header collection reference"};
        return options_[id - 1];
    };
    if (operation >= Action::ViewOf) {
        const auto index = static_cast<uint32_t>(operation) - static_cast<uint32_t>(Action::ViewOf);
        if (index >= std::size(http_lists::headers) || http_lists::headers[index].type != owner)
            throw StorageError{3, "invalid HTTP header collection index"};
        entry(receiver, owner);
        const auto type = owner == ContentHeaders ? header_group : call.signature.result.token;
        for (size_t i = 0; i < options_.size(); ++i) {
            const auto& candidate = options_[i];
            if (candidate.owner == type && candidate.first == receiver && candidate.second == index)
                return {call.signature.result.kind, i + 1};
        }
        if (options_.size() >= 8192) throw StorageError{7, "HTTP header view limit"};
        options_.push_back({type, receiver, index, 0});
        return {call.signature.result.kind, options_.size()};
    }
    if (operation >= Action::Flag) {
        const bool write = operation >= Action::SetFlag;
        const auto index = static_cast<uint32_t>(operation) & 15u;
        if (index >= std::size(http_lists::flags)) throw StorageError{3, "invalid nullable header"};
        const auto& flag = http_lists::flags[index];
        const auto header = std::find_if(std::begin(http_lists::headers), std::end(http_lists::headers),
            [&](const auto& h) { return h.type == owner && h.member == flag.list; });
        if (header == std::end(http_lists::headers)) throw StorageError{3, "invalid nullable header owner"};
        const auto group = static_cast<uint32_t>(header - std::begin(http_lists::headers));
        uint32_t type = header_group;
        while (header_list(type) && header_element[type - header_group] != header->element) ++type;
        if (!header_list(type)) throw StorageError{3, "invalid header element"};
        auto getter = call;
        getter.id = ip_operation_flag | option_operation_flag | (static_cast<uint32_t>(Action::ViewOf) + group);
        getter.signature.result = {Kind::IoRecord, type};
        const auto list = static_cast<uint32_t>(invoke_header_list(getter, receiver, {}, strings).bits);
        const auto match = [&](const HttpItem& item) {
            if (item.owner != list) return false;
            auto value = item.value;
            if (header->element) {
                const auto& record = entry(value, header->element);
                value = header->element == Coding ? record.values[0] : record.first;
                if (header->element == HeaderPair && (record.second || record.values[10])) return false;
            }
            return !compare_char_text(str(value), flag.marker, true);
        };
        const auto found = std::find_if(http_items_.begin(), http_items_.end(), match);
        const auto mask = 1u << index;
        constexpr uint64_t present = uint64_t{1} << 32;
        const auto status = options_[receiver - 1].values[10];
        if (!write) return {Kind::NullableBool, found != http_items_.end() ? present | 1u :
            (status & mask) ? present : 0};
        if (!a) {
            if (found != http_items_.end()) http_items_.erase(found);
        } else if (found == http_items_.end()) {
            auto insert = getter;
            insert.id = ip_operation_flag | option_operation_flag | static_cast<uint32_t>(Action::ParseAdd);
            insert.owner = {Kind::IoRecord, type};
            Arguments input{};
            input[0] = {Kind::String, strings.create(flag.marker)};
            invoke_header_list(insert, list, input, strings);
        }
        options_[receiver - 1].values[10] = args[0].bits ? status | mask : status & ~mask;
        return {};
    }
    const auto view = entry(receiver, owner);
    if (!header_list(view.owner) || view.second >= std::size(http_lists::headers))
        throw StorageError{3, "invalid HTTP collection"};
    const auto& header = http_lists::headers[view.second];
    const auto kind = header.element;
    const auto belongs = [&](const HttpItem& item) { return item.owner == receiver; };
    const auto raw = [&](const HttpItem& item) {
        return item.owner == view.first && !compare_char_text(str(item.name), header.key, true);
    };
    if (operation == Action::ReadOnly) return {Kind::I32, 0};
    if (operation == Action::Clear) {
        const auto match = [&](const HttpItem& item) { return belongs(item) || raw(item); };
        http_items_.erase(std::remove_if(http_items_.begin(), http_items_.end(), match), http_items_.end());
        return {};
    }
    if (std::any_of(http_items_.begin(), http_items_.end(), raw))
        throw StorageError{5, "unparsed HTTP list field"};
    const auto size = static_cast<uint32_t>(std::count_if(http_items_.begin(), http_items_.end(), belongs));
    if (operation == Action::Count) return {Kind::I32, size};
    if (operation == Action::Copy) {
        if (!a) throw UriFailure{"System.ArgumentNullException", u"array"};
        if (b > INT32_MAX) throw UriFailure{"System.ArgumentOutOfRangeException", u"arrayIndex"};
        const auto capacity = static_cast<uint32_t>(strings.array_length(a));
        if (b > capacity || capacity - b < size) throw UriFailure{"System.ArgumentException", {}};
        auto index = static_cast<int32_t>(b);
        for (const auto& item : http_items_)
            if (belongs(item)) strings.set_element(a, index++, item.value);
        return {};
    }
    if (operation == Action::Contains || operation == Action::Remove) {
        const auto equal = [&](uint32_t x) {
            return kind ? header_equal(x, a, strings) : !compare_char_text(str(x), str(a), true);
        };
        if (!a) throw UriFailure{"System.ArgumentNullException", u"item"};
        const auto match = [&](const HttpItem& item) { return belongs(item) && equal(item.value); };
        const auto hit = std::find_if(http_items_.begin(), http_items_.end(), match);
        if (hit == http_items_.end()) return {Kind::I32, 0};
        if (operation == Action::Remove) http_items_.erase(hit);
        return {Kind::I32, 1};
    }
    if (operation == Action::Add) {
        if (!a) throw UriFailure{"System.ArgumentNullException", u"item"};
        if (kind) entry(a, kind);
        else {
            if (str(a).empty()) throw UriFailure{"System.ArgumentException", u"item"};
            http_record::token(str(a));
        }
        if (http_items_.size() >= 1024) throw StorageError{7, "HTTP collection item limit"};
        http_items_.push_back({receiver, 0, a});
        return {};
    }
    if (operation != Action::ParseAdd && operation != Action::TryParseAdd)
        throw StorageError{3, "invalid HTTP list operation"};
    std::vector<uint32_t> staged;
    auto remaining = http_record::trim(str(a));
    try {
        while (!remaining.empty()) {
            if (staged.size() + http_items_.size() >= 1024) throw StorageError{7, "HTTP collection item limit"};
            // Commas in quoted values and balanced comments belong to the field.
            bool quote = false, escape = false;
            uint32_t depth = 0;
            size_t stop = 0;
            for (; stop < remaining.size(); ++stop) {
                const auto ch = remaining[stop];
                if (escape) escape = false;
                else if ((depth || quote) && ch == u'\\') escape = true;
                else if (!depth && ch == u'"') quote = !quote;
                else if (!quote && ch == u'(') ++depth;
                else if (!quote && ch == u')' && depth) --depth;
                else if (!depth && !quote &&
                         (kind == ProductInfo ? ch == u' ' || ch == u'\t' : ch == u',')) break;
            }
            const auto field = http_record::trim(remaining.substr(0, stop));
            remaining = stop == remaining.size() ? Text{} : http_record::trim(remaining.substr(stop + 1));
            if (field.empty()) continue;
            if (!kind) {
                http_record::token(field);
                staged.push_back(strings.create(field));
            } else {
                Arguments input{};
                input[0] = {Kind::String, strings.create(field)};
                const auto id = ip_operation_flag | option_operation_flag |
                                static_cast<uint32_t>(http_record::Op::Parse);
                Call parse{{http_record::record(kind), {text}, false}, {}, call.method, Builtin::Uri, id};
                const auto result = invoke_http_record(parse, 0, input, strings);
                staged.push_back(static_cast<uint32_t>(result.bits));
            }
        }
    } catch (const UriFailure&) {
        if (operation == Action::TryParseAdd) return {Kind::I32, 0};
        throw;
    }
    for (const auto id : staged) http_items_.push_back({receiver, 0, id});
    return operation == Action::TryParseAdd ? Number{Kind::I32, 1} : Number{};
}
