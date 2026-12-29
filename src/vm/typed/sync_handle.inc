// Anonymous handles belong to this invocation. Their only possible owner
// is the current thread; a contested or nonzero blocking wait is unsupported.
// SignalAndWait validates both handles before applying the signal.
if (operation == Op::SignalAndWait) {
    if (args[0].kind != Kind::SyncPrimitive || args[0].bits > sync_states_.size())
        site.error(3, "invalid signal handle");
    auto& signal = sync_states_[args[0].bits - 1];
    if (signal.disposed || (signal.source && sync_states_.at(signal.source - 1).disposed))
        fail_sync("System.ObjectDisposedException", u"Microsoft.Win32.SafeHandles.SafeWaitHandle");
    switch (signal.family) {
    case sp::EventHandle: case sp::AutoEvent: case sp::ManualEvent:
        signal.current = 1;
        break;
    case sp::KernelSemaphore:
        if (signal.current == signal.maximum) fail_sync(invalid, nullptr,
            u"The WaitHandle cannot be signaled because it would exceed its maximum count.");
        ++signal.current;
        break;
    case sp::Mutex:
        if (!signal.writes) site.error(6, "System.ApplicationException");
        --signal.writes;
        break;
    case sp::Handle: site.error(5, "cannot signal a projected wait handle");
    default: site.error(3, "wrong signal object");
    }
}

bool acquired = false;
switch (family) {
case sp::Handle: {
    // Accessors expose availability. In particular waiting on a semaphore's
    // AvailableWaitHandle does not reserve or consume any of its permits.
    const auto& source = sync_states_.at(state.source - 1);
    acquired = source.family == sp::Countdown ? !source.current : source.current != 0;
    break;
}
case sp::EventHandle: case sp::AutoEvent: case sp::ManualEvent:
    acquired = state.current != 0;
    if (acquired && state.auto_reset) state.current = 0;
    break;
case sp::KernelSemaphore:
    acquired = state.current > 0;
    if (acquired) --state.current;
    break;
case sp::Mutex:
    if (state.writes == INT32_MAX) site.error(7, "mutex recursion limit");
    ++state.writes;
    acquired = true;
    break;
default: site.error(3, "wrong wait object");
}
if (!acquired && timeout != 0) site.error(5, "blocking handle wait requires a scheduler");
return result(acquired);
