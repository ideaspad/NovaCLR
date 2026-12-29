// Classic ReaderWriterLock treats a read acquired by a writer as another
// writer level. LockCookie is a value snapshot, never a reference to a lock.
if (operation >= Op::CookieEquals) {
    const auto left = operation == Op::CookieEquals ? slot(receiver, site) : args.at(0);
    const auto right = args.back();
    const bool same = left.bits == right.bits && left.index == right.index && left.count == right.count;
    return Value::number(operation == Op::CookieUnequal ? !same : same);
}
site.nonnull(receiver);
if (receiver.kind != Kind::SyncPrimitive || receiver.bits > sync_states_.size())
    site.error(3, "invalid reader/writer lock");
auto& lock_state = sync_states_[receiver.bits - 1];
if (lock_state.family != sp::LegacyReaderWriter) site.error(3, "invalid reader/writer lock type");

const auto application_error = [&](uint32_t code, const char16_t* message) {
    // The framework throws an internal subtype of ApplicationException.
    constexpr auto reason = "System.ApplicationException";
    const auto id = exception_id(reason, site);
    auto& record = exception_types_.at(id - 1);
    record.message = strings_.create(message);
    record.hresult = code;
    throw Raised{{6, site.token, site.il, reason}, id};
};
const auto unowned = [&] {
    application_error(0x120, u"Attempt to release a lock that is not owned by the calling thread. "
                             u"(Exception from HRESULT: 0x120)");
};
const auto bad_cookie = [&] {
    application_error(0x80070057u, u"The specified lock cookie is invalid for this operation. "
                                   u"(Exception from HRESULT: 0x80070057)");
};
constexpr uint32_t saved = 1, upgraded = 2, consumed = 3;
const auto snapshot = [&](uint32_t mode) {
    return Value{mode, Kind::LockCookie, static_cast<uint32_t>(lock_state.reads), 0, false,
                 static_cast<uint32_t>(lock_state.writes)};
};
switch (operation) {
case Op::LegacyReader: return Value::number(lock_state.reads != 0);
case Op::LegacyWriter: return Value::number(lock_state.writes != 0);
case Op::LegacySequence: return {lock_state.writer_sequence};
case Op::LegacyWritersSince:
    // The current owner does not count its own ongoing write.
    return Value::number(args.at(0).bits + (lock_state.writes ? 1u : 0u) < lock_state.writer_sequence);
case Op::LegacyExitRead: case Op::LegacyExitWrite:
    if (lock_state.writes) --lock_state.writes;
    else if (operation == Op::LegacyExitRead && lock_state.reads) --lock_state.reads;
    else unowned();
    return {};
case Op::LegacySave: {
    const auto cookie = snapshot(saved);
    lock_state.reads = lock_state.writes = 0;
    return cookie;
}
case Op::LegacyDowngrade: case Op::LegacyRestore: {
    const auto pointer = args.at(0);
    if (pointer.kind != Kind::LockCookieAddress || pointer.read_only || !pointer.frame)
        site.error(3, "invalid cookie reference");
    auto& cookie = slot(pointer, site);
    const bool restore = operation == Op::LegacyRestore;
    if (!restore && !lock_state.writes) unowned();
    if (!cookie.bits) bad_cookie();
    if (restore && (lock_state.reads || lock_state.writes))
        fail_sync(synchronization, nullptr, u"ReaderWriterLock.RestoreLock was called without releasing all locks "
            u"acquired since the call to ReleaseLock.");
    if (cookie.bits != saved && cookie.bits != upgraded) bad_cookie();
    if (restore && cookie.count) ++lock_state.writer_sequence;
    lock_state.reads = static_cast<int32_t>(cookie.index);
    lock_state.writes = static_cast<int32_t>(cookie.count);
    cookie.bits = consumed;
    return {};
}
case Op::LegacyRead: case Op::LegacyWrite: case Op::LegacyUpgrade: {
    int64_t timeout = amount;
    if (args[0].kind == Kind::TimeSpan) {
        const auto ticks = args[0].numeric().bits;
        timeout = ticks > INT64_MAX ? -static_cast<int64_t>((0ull - ticks) / 10000)
                                    : static_cast<int64_t>(ticks / 10000);
        if (timeout < -1 || timeout > INT32_MAX)
            invalid_count(timeout, u"timeout", timeout < -1 ? u"greater than or equal to '-1'." :
                          u"less than or equal to '2147483647'.", true);
    } else if (timeout < -1) {
        invalid_count(timeout, u"millisecondsTimeout", u"greater than or equal to '-1'.");
    }
    if (operation == Op::LegacyRead && !lock_state.writes) {
        if (lock_state.reads >= UINT16_MAX) site.error(7, "reader recursion limit");
        ++lock_state.reads;
        return {};
    }
    if (operation == Op::LegacyWrite && lock_state.reads) {
        if (timeout != 0) site.error(5, "blocking writer acquisition requires a scheduler");
        application_error(0x800705b4u, u"The operation has timed out. (Exception from HRESULT: 0x800705B4)");
    }
    if (lock_state.writes >= UINT16_MAX) site.error(7, "writer recursion limit");
    const auto cookie = snapshot(upgraded);
    if (!lock_state.writes) ++lock_state.writer_sequence;
    lock_state.reads = 0;
    ++lock_state.writes;
    return operation == Op::LegacyUpgrade ? cookie : Value{};
}
default: site.error(3, "invalid classic reader/writer operation");
}
