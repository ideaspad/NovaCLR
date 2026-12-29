if (sp::constructor(static_cast<uint32_t>(operation))) {
    if (sync_states_.size() >= 65536) site.error(7, "synchronization slot limit");
    sp::State slot;
    slot.family = owner;
    auto& initial = slot.lazy;
    if (operation == Op::LazyImmediate) {
        initial.value = args.at(0).integer();
        initial.created = true;
    } else {
        const bool metadata = owner == sp::LazyMetadata;
        const bool mode = operation != Op::LazyDefault;
        const bool factory = args.size() > static_cast<size_t>(metadata) + static_cast<size_t>(mode);
        if (factory) {
            if (!args.front().bits) fail_sync("System.ArgumentNullException", u"valueFactory");
            if (args.front().kind != Kind::Delegate) site.error(3, "invalid lazy factory");
            slot.callback = args.front().bits;
        }
        if (metadata) initial.metadata = args.at(factory ? 1 : 0).integer();
        if (operation == Op::LazyBoolean) initial.mode = (args.back().bits & 255u) ? 2u : 0u;
        if (operation == Op::LazyMode) {
            initial.mode = args.back().bits;
            if (initial.mode > 2) fail_sync(range, u"mode", u"The mode argument specifies an invalid value.");
        }
    }
    sync_states_.push_back(slot);
    return {static_cast<uint32_t>(sync_states_.size()), Kind::SyncPrimitive};
}

site.nonnull(receiver);
if (receiver.kind != Kind::SyncPrimitive || receiver.bits > sync_states_.size())
    site.error(3, "invalid lazy reference");
const auto index = receiver.bits - 1;
const auto prior = sync_states_[index];
if (!sp::lazy(prior.family) || !sp::accepts(owner, prior.family)) site.error(3, "invalid lazy type");
if (operation == Op::LazyTag) return Value::number(prior.lazy.metadata);
if (operation == Op::LazyCreated) return Value::number(prior.lazy.created);
if (operation == Op::LazyString) {
    if (!prior.lazy.created) return {strings_.create(u"Value is not created."), Kind::String};
    return {integer_text(strings_, static_cast<uint32_t>(prior.lazy.value)), Kind::String};
}
if (operation != Op::LazyValue) site.error(3, "invalid lazy operation");
if (prior.lazy.created) return Value::number(prior.lazy.value);
if (prior.lazy.fault)
    throw Raised{{6, site.token, site.il, exception_types_.at(prior.lazy.fault - 1).reason}, prior.lazy.fault};
const bool exclusive = prior.lazy.mode != 1;
if (exclusive && prior.lazy.active)
    fail_sync(invalid, nullptr, u"ValueFactory attempted to access the Value property of this instance.");
sync_states_[index].lazy.active = true;
int32_t value = 0;
try {
    if (prior.callback) value = invoke_delegate({prior.callback, Kind::Delegate}, {}, site).integer();
} catch (const Raised& fault) {
    auto& failed = sync_states_[index];
    failed.lazy.active = false;
    if (exclusive) {
        failed.lazy.fault = fault.id;
        failed.callback = 0;
    }
    throw;
}
// A callback can grow the state vector and, in PublicationOnly mode, publish
// recursively. The first successfully published value wins.
auto& completed = sync_states_[index];
completed.lazy.active = false;
if (!completed.lazy.created) {
    completed.lazy.value = value;
    completed.lazy.created = true;
    completed.callback = 0;
}
return Value::number(completed.lazy.value);
