const bool flag = operation == Op::EnsureFlag || operation == Op::EnsureFlagFactory;
const bool locked = flag || operation == Op::EnsureLocked;
const bool factory = operation != Op::EnsureFlag && operation != Op::EnsureObject;
const auto target = args.at(0);
const auto initialized = [&] { return slot(args.at(flag ? 1 : 0), site).bits != 0; };
if (initialized()) return slot(target, site);

const auto initialize = [&]() -> Value {
    Value computed{};
    if (factory) {
        const auto callback = args.back();
        site.nonnull(callback);
        computed = invoke_delegate(callback, {}, site);
        if (!flag && !computed.bits) fail_sync(invalid, nullptr, u"ValueFactory returned null.");
    } else if (target.kind == Kind::ReferenceAddress) {
        computed = {storage_.object(0), Kind::Object};
    } else {
        computed = Value::number(0);
    }
    // No address escapes the frame. Resolve the destination again after any
    // user callback, then publish the initialized flag only after the write.
    if (locked || !initialized()) slot(target, site) = computed;
    if (flag) slot(args.at(1), site) = Value::number(1);
    return slot(target, site);
};
if (!locked) return initialize();
const auto gate = args.at(flag ? 2 : 1);
if (!slot(gate, site).bits) slot(gate, site) = {storage_.object(0), Kind::Object};
const auto lock_object = slot(gate, site);
// The factory can overwrite the gate by ref and collect. The enclosing
// finally still needs the original object to release this acquisition.
const Storage::CallbackRoot saved_gate(storage_, storage_monitor(lock_object.kind) ? lock_object.bits : 0u);
acquire_monitor(lock_object, false, site);
Value answer;
try {
    // Creating the gate may also initialize the target when the caller
    // passed the same reference slot twice.
    answer = initialized() ? slot(target, site) : initialize();
} catch (...) {
    release_monitor(lock_object, site);
    throw;
}
release_monitor(lock_object, site);
return answer;
