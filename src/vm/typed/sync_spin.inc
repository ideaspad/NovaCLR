// Spin states fit in a single value slot. Copies are independent. A zero
// SpinLock is unlocked and uses thread ownership tracking by default.
const auto milliseconds = [&](Value value, const char16_t* message) {
    if (value.kind == Kind::TimeSpan) {
        const auto ticks = value.numeric().bits;
        const auto ms = ticks > INT64_MAX ? -static_cast<int64_t>((0ull - ticks) / 10000)
                                          : static_cast<int64_t>(ticks / 10000);
        if (ms < -1 || ms > INT32_MAX)
            fail_sync(range, u"timeout", message, {storage_.box_i64(ticks, Kind::TimeSpan), Kind::Object},
                      strings_.create(interval_output(value.numeric(), {})));
        return static_cast<int32_t>(ms);
    }
    if (value.integer() < -1) invalid_count(value.integer(), u"millisecondsTimeout", message, false, true);
    return value.integer();
};
constexpr uint32_t yield_threshold = 10;
const auto single_core = [] { return std::thread::hardware_concurrency() == 1; };
const auto spin_once = [&](uint32_t& count, int32_t threshold, bool single) {
    if (threshold < -1) invalid_count(threshold, u"sleep1Threshold", u"greater than or equal to '-1'.");
    const auto delay = threshold < 0 ? UINT32_MAX : std::max(yield_threshold, static_cast<uint32_t>(threshold));
    if (count >= delay) site.error(5, "sleeping spin requires a scheduler");
    if (single || (count >= yield_threshold && !(count & 1u))) {
        std::this_thread::yield();
    } else {
        const uint32_t cycles = 1u << std::min(count, 6u);
        for (uint32_t i = 0; i < cycles; ++i) std::atomic_signal_fence(std::memory_order_seq_cst);
    }
    count = count == INT32_MAX ? yield_threshold : count + 1;
};
if (operation == Op::SpinUntil) {
    const auto timeout = args.size() == 2 ? milliseconds(args[1],
        u"The timeout must represent a value between -1 and Int32.MaxValue, inclusive.") : -1;
    if (!args[0].bits) fail_sync("System.ArgumentNullException", u"condition");
    // Retry the user predicate only through the non-sleeping part of SpinOnce.
    // Sleeping or waiting indefinitely on the embedding thread is unsupported.
    const bool single = single_core();
    using Clock = std::chrono::steady_clock;
    const auto start = timeout > 0 ? Clock::now() : Clock::time_point{};
    uint32_t count = 0;
    while (!invoke_delegate(args[0], {}, site).bits) {
        if (!timeout) return Value::number(0);
        spin_once(count, 20, single);
        if (timeout > 0 && (single || count >= yield_threshold) &&
            Clock::now() - start >= std::chrono::milliseconds(timeout)) return Value::number(0);
    }
    return args.size() == 2 ? Value::number(1) : Value{};
}
if (operation == Op::SpinCtor) {
    const Value initialized{(args[0].bits & 255u) ? 0u : 1u, Kind::SpinValue};
    if (receiver.kind == Kind::SpinAddress) slot(receiver, site) = initialized;
    return initialized;
}
if (receiver.kind != Kind::SpinAddress) site.error(3, "invalid spin receiver");
auto& bits = slot(receiver, site).bits;
if (owner == 2) {
    if (operation == Op::Count) return {bits};
    if (operation == Op::NextYield) return Value::number(single_core() || bits >= yield_threshold);
    if (operation == Op::SpinReset) {
        bits = 0;
        return {};
    }
    if (operation != Op::SpinOnce) site.error(3, "invalid spin wait operation");
    spin_once(bits, args.empty() ? 20 : amount, single_core());
    return {};
}

const bool tracking = (bits & 1u) == 0;
const bool held = (bits & 2u) != 0;
switch (operation) {
case Op::Tracking: return Value::number(tracking);
case Op::SpinHeld: return Value::number(held);
case Op::SpinOwner:
    if (!tracking) fail_sync(invalid, nullptr, u"Thread tracking is disabled.");
    return Value::number(held);
case Op::SpinExit:
    if (tracking && !held) fail_sync(synchronization, nullptr, u"The calling thread does not hold the lock.");
    if (args.empty() || (args[0].bits & 255u)) {
        std::atomic_thread_fence(std::memory_order_release);
        bits ^= 2u;
    } else {
        bits &= ~2u;
    }
    return {};
case Op::SpinEnter: case Op::SpinTry: {
    // TryEnter(TimeSpan, ref bool) first converts the interval, then
    // forwards to the int overload, which clears an invalid flag first.
    constexpr auto rule = u"The timeout must be a value between -1 and Int32.MaxValue, inclusive.";
    int32_t timeout = operation == Op::SpinEnter ? -1 : 0;
    if (args.size() > 1 && args[0].kind == Kind::TimeSpan) timeout = milliseconds(args[0], rule);
    const auto flag = args.back();
    if (read(flag, site).bits) {
        write(flag, Value::number(0), site);
        fail_sync("System.ArgumentException", nullptr, u"The tookLock argument must be set to false before calling this method.");
    }
    if (args.size() > 1 && args[0].kind != Kind::TimeSpan) timeout = milliseconds(args[0], rule);
    if (held) {
        if (tracking) fail_sync(recursion, nullptr, u"The calling thread already holds the lock.");
        if (timeout != 0) site.error(5, "blocking spin lock requires a scheduler");
        return {};
    }
    bits |= 2u;
    std::atomic_thread_fence(std::memory_order_acquire);
    write(flag, Value::number(1), site);
    return {};
}
default: site.error(3, "invalid spin lock operation");
}
