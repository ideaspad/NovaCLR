// Materialize the bounded value sequences supported by this runtime. A read
// captures the current values independently of subsequent header mutations.
Number UriValues::invoke_header_values(const Call& call, uint32_t receiver, Arguments& args, StringPool& strings) {
    using namespace network_option;
    using Action = http_values::Op;
    const auto op = static_cast<Action>(call.id & 0xffu);
    const auto a = static_cast<uint32_t>(args[0].bits);
    const auto& input_values = args[op == Action::Concat ? 0 : 1];
    const auto b = static_cast<uint32_t>(input_values.bits);
    const auto str = [&](uint32_t id) -> Text { return id ? strings.text(id) : Text{}; };
    const auto record = [&](uint32_t id) -> const NetworkOption& {
        if (!id || id > options_.size()) throw StorageError{3, "invalid HTTP value record"};
        return options_[id - 1];
    };
    const auto source = [&]() -> const std::vector<uint32_t>& {
        if (!b) throw UriFailure{"System.ArgumentNullException", u"values"};
        if (input_values.kind == Kind::StringArray) return strings.array(b);
        if (input_values.kind != Kind::IoRecord || record(b).owner != header_values)
            throw StorageError{3, "invalid HTTP value sequence"};
        return strings.array(record(b).first);
    };
    if (op == Action::Join || op == Action::JoinChar || op == Action::Concat) {
        const auto& values = source();
        const auto unit = static_cast<char16_t>(a);
        const auto separator = op == Action::Concat ? Text{} : op == Action::Join ? str(a) : Text(&unit, 1);
        return {Kind::String, strings.join_array(values, separator, 0, static_cast<uint32_t>(values.size()))};
    }
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    const auto& object = record(receiver);
    if (object.owner != RequestHeaders && object.owner != ReplyHeaders && object.owner != ContentHeaders)
        throw StorageError{3, "invalid HTTP header object"};
    if (op == Action::TryGet) args[1] = {Kind::IoRecord, 0};
    if (!http_token(str(a))) {
        if (op == Action::TryAdd || op == Action::TryGet) return {Kind::I32, 0};
        if (!a) throw UriFailure{"System.ArgumentNullException", u"name"};
        if (str(a).empty()) throw UriFailure{"System.ArgumentException", u"name"};
        throw UriFailure{"System.FormatException", {}};
    }
    if (op == Action::Add || op == Action::TryAdd) {
        const auto& values = source();
        Call scalar = call;
        const auto action = op == Action::Add ? http_record::Op::Add : http_record::Op::TryAdd;
        scalar.id = ip_operation_flag | option_operation_flag | static_cast<uint32_t>(action);
        auto input = args;
        for (const auto id : values) {
            input[1] = {Kind::String, id};
            const auto result = invoke_http_record(scalar, receiver, input, strings);
            if (op == Action::TryAdd && !result.bits) return result;
        }
        return op == Action::TryAdd ? Number{Kind::I32, 1} : Number{};
    }
    if (op != Action::Get && op != Action::TryGet) throw StorageError{3, "invalid HTTP values call"};
    std::vector<uint32_t> values;
    for (const auto& member : http_record::properties) {
        if (member.owner != object.owner || member.header.empty() ||
            compare_char_text(member.header, str(a), true)) continue;
        const auto field = object.values.at(member.slot);
        if (!field) continue;
        if (member.type == text) values.push_back(field);
        else if (member.type == uri) values.push_back(describe(field, strings));
        else if (member.type.kind == Kind::NullableInt) {
            const auto signed_text = std::to_string(static_cast<int32_t>(object.local));
            values.push_back(strings.create(std::u16string(signed_text.begin(), signed_text.end())));
        }
        else if (member.type.kind == Kind::IoRecord && header_text(member.type.token))
            values.push_back(header_string(field, strings));
        else throw StorageError{5, "unsupported HTTP header conversion"};
    }
    for (const auto& item : http_items_) {
        if (item.owner == receiver) {
            if (!compare_char_text(str(item.name), str(a), true)) values.push_back(item.value);
            continue;
        }
        const auto& view = record(item.owner);
        if (!header_list(view.owner) || view.first != receiver) continue;
        if (view.second >= std::size(http_lists::headers)) throw StorageError{3, "invalid HTTP list index"};
        const auto& header = http_lists::headers[view.second];
        if (compare_char_text(header.key, str(a), true)) continue;
        values.push_back(header.element ? header_string(item.value, strings) : item.value);
    }
    if (values.empty()) {
        if (op == Action::TryGet) return {Kind::I32, 0};
        throw UriFailure{"System.InvalidOperationException", {}};
    }
    if (options_.size() >= 8192) throw StorageError{7, "HTTP record limit"};
    const auto array = strings.new_array(static_cast<int32_t>(values.size()));
    for (int32_t i = 0; i < static_cast<int32_t>(values.size()); ++i) strings.set_element(array, i, values[i]);
    options_.push_back({header_values, array, 0, 0});
    const Number snapshot{Kind::IoRecord, static_cast<uint32_t>(options_.size())};
    if (op == Action::Get) return snapshot;
    args[1] = snapshot;
    return {Kind::I32, 1};
}
