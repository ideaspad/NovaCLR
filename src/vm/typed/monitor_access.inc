// The managed heap has a single executor. Other physical threads may
// own a lock across serialized entries. A zero-time wait releases and
// reacquires immediately, preserving the full depth.
const auto object = args.at(0);
const bool taken = call.signature.parameters.back().kind == Kind::ByRef;
// TimeSpan wrappers convert their argument before the underlying Int32
// overload checks lockTaken, then object, then the integer timeout.
int64_t timeout = op == Op::TryEnter ? 0 : -1;
const auto invalid_timeout = [&](bool span) {
    constexpr auto reason = "System.ArgumentOutOfRangeException";
    const auto id = exception_id(reason, site);
    auto& record = exception_types_.at(id - 1);
    // The TimeSpan overload validates the truncated millisecond count as
    // Int64. The Int32 TryEnter overload reports an empty argument name.
    const std::u16string parameter = span ? u"timeout" : op == Op::Wait ? u"millisecondsTimeout" : u"";
    const auto digits = std::to_string(timeout);
    const std::u16string number(digits.begin(), digits.end());
    auto message = parameter + u" ('" + number + u"') must be ";
    message += timeout < -1 ? u"greater than or equal to '-1'." : u"less than or equal to '2147483647'.";
    record.parameter = parameter.empty() ? 0 : strings_.create(parameter);
    record.actual = {span ? storage_.box_i64(static_cast<uint64_t>(timeout), Kind::I64)
                          : storage_.box(static_cast<int32_t>(timeout)), Kind::Object};
    record.message = exception_text(strings_, reason, strings_.create(message), record.parameter,
                                    strings_.create(number));
    throw Raised{{6, site.token, site.il, reason}, id};
};
if (args.size() > (taken ? 2u : 1u)) {
    if (args[1].kind == Kind::TimeSpan) {
        const auto ticks = args[1].numeric().bits;
        timeout = ticks > INT64_MAX ? -static_cast<int64_t>((0ull - ticks) / 10000)
                                    : static_cast<int64_t>(ticks / 10000);
        if (timeout < -1 || timeout > INT32_MAX) invalid_timeout(true);
    } else {
        timeout = args[1].integer();
    }
}
if (taken && read(args.back(), site).bits) {
    constexpr auto reason = "System.ArgumentException";
    const auto id = exception_id(reason, site);
    auto& record = exception_types_.at(id - 1);
    record.parameter = strings_.create(u"lockTaken");
    record.message = exception_text(strings_, reason, strings_.create(u"Argument must be initialized to false"),
                                    record.parameter);
    throw Raised{{6, site.token, site.il, reason}, id};
}
if (!object.bits) {
    constexpr auto reason = "System.ArgumentNullException";
    if (op == Op::Enter || op == Op::TryEnter || op == Op::Exit) site.error(6, reason);
    const auto id = exception_id(reason, site);
    auto& record = exception_types_.at(id - 1);
    record.parameter = strings_.create(u"obj");
    record.message = exception_text(strings_, reason, 0, record.parameter);
    throw Raised{{6, site.token, site.il, reason}, id};
}
if (timeout < -1) invalid_timeout(false);
if (op == Op::IsEntered) return Value::number(owns_monitor(object));
if (op == Op::Enter || op == Op::TryEnter) {
    const bool acquired = acquire_monitor(object, timeout == 0, site);
    // The lockTaken overload has already required an initial false.
    if (taken && acquired) write(args.back(), Value::number(1), site);
    return !taken && op == Op::TryEnter ? Value::number(acquired) : Value{};
}
if (op == Op::Exit) {
    release_monitor(object, site);
    return {};
}
return monitor_condition(object, op, timeout, site);
