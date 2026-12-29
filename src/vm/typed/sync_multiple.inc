// Observe readiness first. An unsuccessful WaitAll must not consume
// auto-reset events or semaphore permits from earlier elements.
const bool all = operation == Op::WaitAll;
const bool span = args.size() > 1 && args[1].kind == Kind::TimeSpan;
int64_t timeout = args.size() == 1 ? -1 : args[1].integer();
if (span) {
    const auto ticks = args[1].numeric().bits;
    timeout = ticks > INT64_MAX ? -static_cast<int64_t>((0ull - ticks) / 10000)
                                : static_cast<int64_t>(ticks / 10000);
    if (timeout < -1 || timeout > INT32_MAX)
        invalid_count(timeout, u"timeout", timeout < -1 ? u"greater than or equal to '-1'." :
                      u"less than or equal to '2147483647'.", true);
}
if (!args.at(0).bits) fail_sync("System.ArgumentNullException", u"waitHandles");
const auto& handles = sync_arrays_.at(args[0].bits - 1);
if (handles.empty()) fail_sync("System.ArgumentException", u"waitHandles", u"Waithandle array may not be empty.");
if (handles.size() > 64)
    fail_sync("System.NotSupportedException", nullptr, u"The number of WaitHandles must be less than or equal to 64.");
if (timeout < -1) invalid_count(timeout, u"millisecondsTimeout", u"greater than or equal to '-1'.");
std::set<uint32_t> seen;
bool duplicate = false;
for (size_t i = 0; i < handles.size(); ++i) {
    if (!handles[i]) {
        const auto digits = std::to_string(i);
        const auto parameter = u"waitHandles[" + std::u16string(digits.begin(), digits.end()) + u"]";
        fail_sync("System.ArgumentNullException", parameter.c_str(), u"At least one element in the specified array was null.");
    }
    const auto& target = sync_states_.at(handles[i] - 1);
    if (target.disposed || (target.source && sync_states_.at(target.source - 1).disposed))
        fail_sync("System.ObjectDisposedException", u"Microsoft.Win32.SafeHandles.SafeWaitHandle");
    if (all && !seen.insert(handles[i]).second) duplicate = true;
}
if (duplicate) fail_sync("System.DuplicateWaitObjectException", nullptr, u"Duplicate objects in argument.");
const auto available = [&](const sp::State& target) {
    if (target.family == sp::Handle) {
        const auto& source = sync_states_.at(target.source - 1);
        return source.family == sp::Countdown ? !source.current : source.current != 0;
    }
    if (target.family == sp::Mutex) {
        if (target.writes == INT32_MAX) site.error(7, "mutex recursion limit");
        return true;
    }
    return target.current != 0;
};
const auto acquire = [](sp::State& target) {
    if (target.family == sp::Mutex) ++target.writes;
    if (target.family == sp::KernelSemaphore) --target.current;
    if (target.auto_reset) target.current = 0;
};
bool complete = all;
for (size_t i = 0; i < handles.size(); ++i) {
    auto& target = sync_states_[handles[i] - 1];
    if (available(target)) {
        if (all) continue;
        acquire(target);
        return Value::number(static_cast<int32_t>(i));
    }
    if (all) {
        complete = false;
        break;
    }
}
if (!complete) {
    if (timeout) site.error(5, "blocking multi-wait requires a scheduler");
    return Value::number(all ? 0 : 258); // WaitHandle.WaitTimeout
}
for (const auto id : handles) acquire(sync_states_[id - 1]);
return Value::number(1);
