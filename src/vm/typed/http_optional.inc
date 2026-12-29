Number UriValues::http_version(uint32_t index, AppDomainState& domain) {
    constexpr Text numbers[] = {u"0.0", u"1.0", u"1.1", u"2.0", u"3.0"};
    if (index >= std::size(numbers)) throw StorageError{3, "invalid HTTP version"};
    auto& handle = http_versions_.at(index);
    if (!handle) handle = domain.read_version(numbers[index], false);
    return {Kind::AppDomain, handle};
}

Number UriValues::content_list(uint32_t code, uint32_t receiver, const Arguments& args, StringPool& strings) {
    using Action = http_lists::Op;
    Action operation{};
    switch (static_cast<FlagListOp>(code)) {
    case FlagListOp::Count: operation = Action::Count; break;
    case FlagListOp::IsReadOnly: operation = Action::ReadOnly; break;
    case FlagListOp::AddString: operation = Action::Add; break;
    case FlagListOp::ContainsString: operation = Action::Contains; break;
    case FlagListOp::RemoveString: operation = Action::Remove; break;
    case FlagListOp::ClearStrings: operation = Action::Clear; break;
    case FlagListOp::CopyStrings: operation = Action::Copy; break;
    default: throw StorageError{3, "invalid HTTP string collection call"};
    }
    Call projected{};
    projected.owner = {Kind::IoRecord, network_option::header_group};
    projected.id = ip_operation_flag | option_operation_flag | static_cast<uint32_t>(operation);
    return invoke_header_list(projected, receiver, args, strings);
}
