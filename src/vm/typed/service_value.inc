namespace {
namespace service {
constexpr uint64_t second = 10000000u;
constexpr uint64_t infinite = uint64_t{0} - 10000u;

uint64_t initial(Operation op) {
    switch (op) {
    case Operation::Connect: case Operation::PingDelay: case Operation::Lifetime: return infinite;
    case Operation::Timeout: return 100 * second;
    case Operation::Idle: return 60 * second;
    case Operation::Expect: return second;
    case Operation::Drain: return 2 * second;
    case Operation::PingTimeout: return 20 * second;
    case Operation::PingPolicy: return 1;
    case Operation::ResponseLimit: return INT32_MAX;
    default: return 0;
    }
}

bool valid_delay(Operation op, uint64_t ticks) {
    if (ticks == infinite) return true;
    if (ticks > INT64_MAX) return false;
    constexpr uint64_t timer_max = uint64_t{INT32_MAX} * 10000u;
    switch (op) {
    case Operation::Timeout: case Operation::Connect: return ticks > 0 && ticks <= timer_max;
    case Operation::PingDelay: case Operation::PingTimeout: return ticks >= second;
    case Operation::Expect: case Operation::Drain: return ticks <= timer_max;
    case Operation::Lifetime: case Operation::Idle: return true;
    default: return false;
    }
}

// Keep pattern handling local. Support literals, escaped punctuation, dot and
// end anchors. Other regular expressions require the full managed regex engine.
bool pattern(Text input, Text target, bool validate) {
    if (input.size() > 1024) throw StorageError{7, "proxy pattern limit"};
    const bool anchored = !input.empty() && input.front() == u'^';
    if (anchored) input.remove_prefix(1);
    bool end = false;
    std::u16string literal;
    std::vector<bool> wildcard;
    for (size_t i = 0; i < input.size(); ++i) {
        auto unit = input[i];
        if (unit == u'$' && i + 1 == input.size()) { end = true; break; }
        const bool dot = unit == u'.';
        if (unit == u'\\') {
            if (++i >= input.size() || Text(uR"(\.*+?[](){}|^$)").find(input[i]) == Text::npos)
                throw StorageError{5, "unsupported proxy escape"};
            unit = input[i];
        } else if (Text(u"*+?[](){}|^$").find(unit) != Text::npos)
            throw StorageError{5, "unsupported proxy pattern"};
        literal.push_back(unit);
        wildcard.push_back(dot);
    }
    if (validate || literal.size() > target.size()) return false;
    const size_t last = target.size() - literal.size();
    for (size_t start = 0; start <= last; ++start) {
        if (anchored && start) return false;
        if (end && start != last) continue;
        size_t i = 0;
        while (i < literal.size() && (wildcard[i] ||
               !compare_char_text(Text(literal).substr(i, 1), target.substr(start + i, 1), true))) ++i;
        if (i == literal.size()) return true;
    }
    return false;
}

uint32_t copy_list(uint32_t source, StringPool& strings, bool validate) {
    const auto count = source ? strings.array_length(source) : 0;
    if (count > 256) throw StorageError{7, "proxy list limit"};
    const auto copy = strings.new_array(count);
    for (int32_t i = 0; i < count; ++i) {
        const auto entry = strings.element(source, i);
        if (!entry) throw UriFailure{"System.ArgumentNullException", u"pattern"};
        if (validate) pattern(strings.text(entry), {}, true);
        strings.set_element(copy, i, entry);
    }
    return copy;
}
} // namespace service
} // namespace

uint32_t UriValues::proxy_uri(uint32_t input, bool replace_port, uint32_t port, StringPool& strings) {
    if (!input) return 0;
    const auto& host = strings.text(input);
    if (host.size() > 65512) throw StorageError{7, "proxy URI limit"};
    const auto original = host.find(u"://") == Text::npos ? strings.create(u"http://" + host) : input;
    auto value = parse_builder(strings.text(original));
    if (!replace_port) return static_cast<uint32_t>(publish(std::move(value), original).bits);
    if (port != UINT32_MAX && port > 65535) throw UriFailure{"System.ArgumentOutOfRangeException", u"value"};
    if (builders_.size() >= 8192) throw StorageError{7, "URI builder storage limit"};
    auto builder = builder_parts(value, strings);
    builder.port = port;
    builders_.push_back(builder);
    return builder_uri(static_cast<uint32_t>(builders_.size()), strings);
}

bool UriValues::proxy_bypass(const ServiceState& settings, uint32_t destination, const StringPool& strings) const {
    using enum_type = service::Operation;
    const auto field = [&](enum_type key) { return static_cast<uint32_t>(settings.values[static_cast<uint32_t>(key)]); };
    if (!field(enum_type::Address)) return true;
    const auto& entry = get(destination);
    if (!entry.absolute()) return false;
    const auto& host = entry.value.host();
    if (field(enum_type::Local)) {
        if (host == "localhost" || host == "[::1]" ||
            (!host.empty() && host_type(host) == 3 && host.compare(0, 4, "127.") == 0)) return true;
        if (host.find('.') == View::npos && host.find(':') == View::npos) return true;
        // Checking interface addresses or the machine's domain would require
        // host access. Do not guess the result for these destinations.
        throw StorageError{5, "proxy locality requires host information"};
    }
    const auto list = field(enum_type::List);
    if (list) {
        const auto name = entry.value.scheme() + "://" + entry.value.authority();
        const std::u16string target(name.begin(), name.end());
        size_t work = 2u * 1024u * 1024u;
        for (const auto item : strings.array(list)) {
            const auto& expression = strings.text(item);
            const auto cost = (expression.size() + 1) * (target.size() + 1);
            if (cost > work) throw StorageError{7, "proxy match work limit"};
            work -= cost;
            if (service::pattern(expression, target, false)) return true;
        }
    }
    return false;
}

uint32_t UriValues::service_child(uint32_t owner, StringPool& strings) {
    if (options_.size() >= 8192) throw StorageError{7, "network option storage limit"};
    NetworkOption option{owner, 0, 0, 0};
    for (const auto& member : config::members) {
        if (member.owner == owner)
            option.values.at(member.slot) = member.literal ? strings.create(member.literal) : member.initial;
    }
    options_.push_back(option);
    return static_cast<uint32_t>(options_.size());
}

Number UriValues::invoke_service(const Call& call, uint32_t receiver, const Arguments& args, StringPool& strings) {
    using namespace service_option;
    using Action = service::Operation;
    const auto action = static_cast<Action>(call.id & ~(ip_operation_flag | service_operation_flag));
    const auto owner = call.owner.token;
    const auto& params = call.signature.parameters;
    const auto input = args[0].bits;
    const auto a = static_cast<uint32_t>(input);
    const auto b = static_cast<uint32_t>(args[1].bits);
    const auto index = [](Action item) { return static_cast<uint32_t>(item); };
    if (action == Action::Create || action == Action::WithPort) {
        ServiceState state;
        if (owner == Proxy) {
            if (!params.empty()) {
                state.values[index(Action::Address)] = params[0] == text ?
                    proxy_uri(a, action == Action::WithPort, b, strings) : a;
                if (params.size() >= 2 && action != Action::WithPort) state.values[index(Action::Local)] = b != 0;
                if (params.size() == 3)
                    state.values[index(Action::List)] = service::copy_list(static_cast<uint32_t>(args[2].bits), strings, true);
            }
        } else if (!params.empty()) {
            if (!a) throw UriFailure{"System.ArgumentNullException", u"handler"};
            if (a > options_.size() || !handler(options_[a - 1].owner)) throw StorageError{3, "invalid HTTP handler"};
            if (params.size() == 1 || b) state.owned = a;
        }
        const auto id = service_child(owner, strings);
        services_.emplace(id, state);
        return {Kind::IoRecord, id};
    }

    if (!receiver || receiver > options_.size()) throw StorageError{3, "invalid HTTP configuration"};
    const auto actual = options_[receiver - 1].owner;
    if (!assignable(call.owner, {Kind::IoRecord, actual})) throw StorageError{3, "invalid HTTP configuration owner"};
    auto& state = services_[receiver];
    if (action == Action::Dispose) {
        if (state.owned) services_[state.owned].disposed = true;
        state.disposed = true;
        return {};
    }
    if (action == Action::GetProxy || action == Action::IsBypassed) {
        if (!a) throw UriFailure{"System.ArgumentNullException", action == Action::GetProxy ? u"destination" : u"host"};
        const auto bypass = proxy_bypass(state, a, strings);
        if (action == Action::IsBypassed) return {Kind::I32, bypass};
        return {Kind::Uri, bypass ? a : state.values[index(Action::Address)]};
    }

    const auto key = index(action);
    static_assert(std::tuple_size_v<decltype(state.values)> == static_cast<uint32_t>(Action::List) + 1);
    if (key >= state.values.size()) throw StorageError{3, "invalid HTTP configuration field"};
    auto& value = state.values[key];
    if (params.empty()) {
        if (action == Action::List)
            return {Kind::StringArray, service::copy_list(static_cast<uint32_t>(value), strings, false)};
        if ((action == Action::Cookies || action == Action::SslOptions) && !value)
            value = service_child(action == Action::Cookies ? network_option::Jar : network_option::ClientSsl, strings);
        const auto result = state.assigned[key] || value ? value : service::initial(action);
        return {call.signature.result.kind, result};
    }

    if (action == Action::Cookies && actual == network_option::HttpClientConfig && !a)
        throw UriFailure{"System.ArgumentNullException", u"value"};
    if (state.disposed) throw StorageError{6, "System.ObjectDisposedException"};
    if (params.front().kind == Kind::TimeSpan && !service::valid_delay(action, input))
        throw UriFailure{"System.ArgumentOutOfRangeException", u"value"};
    if (action == Action::Base && a && !get(a).absolute())
        throw UriFailure{"System.ArgumentException", u"value"};
    if (action == Action::ResponseLimit && (!input || input > INT32_MAX))
        throw UriFailure{"System.ArgumentOutOfRangeException", u"value"};
    if (action == Action::RequestLimit) {
        if (input > INT32_MAX) throw UriFailure{"System.ArgumentOutOfRangeException", u"value"};
        // HttpClientHandler validates this legacy setting but always returns 0.
        return {};
    }
    if (action == Action::Certificates && a > 1) throw UriFailure{"System.ArgumentOutOfRangeException", u"value"};
    value = action == Action::List ? service::copy_list(a, strings, true) : input;
    state.assigned[key] = true;
    return {};
}
