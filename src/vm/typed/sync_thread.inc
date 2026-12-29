// A logical execution owns its slots. Removing a name only detaches the
// lookup: previously returned references retain their value until teardown.
if (operation == Op::ReadSlot || operation == Op::StoreSlot) {
    const auto slot_id = args.at(0).bits;
    if (!slot_id) fail_sync("System.ArgumentNullException", u"slot");
    if (args[0].kind != Kind::SyncPrimitive || slot_id > sync_states_.size() ||
        sync_states_[slot_id - 1].family != sp::ThreadData) site.error(3, "invalid local data slot");
    if (operation == Op::ReadSlot) {
        const auto found = thread_data_.find(slot_id);
        return found == thread_data_.end() ? Value{0, Kind::Object} : found->second;
    }
    if (args[1].bits) thread_data_[slot_id] = args[1];
    else thread_data_.erase(slot_id);
    return {};
}
std::u16string key;
if (operation != Op::AllocateSlot) {
    if (!args.at(0).bits) fail_sync("System.ArgumentNullException", u"key");
    key = strings_.text(args[0].bits);
    if (operation == Op::FreeSlot) {
        named_slots_.erase(key);
        return {};
    }
    const auto found = named_slots_.find(key);
    if (found != named_slots_.end()) {
        if (operation == Op::NameSlot)
            fail_sync("System.ArgumentException", nullptr,
                      u"An item with the same key has already been added. Key: " + key);
        return {found->second, Kind::SyncPrimitive};
    }
}
if (sync_states_.size() >= 65536) site.error(7, "synchronization slot limit");
sp::State created;
created.family = sp::ThreadData;
sync_states_.push_back(created);
const auto id = static_cast<uint32_t>(sync_states_.size());
if (operation != Op::AllocateSlot) named_slots_.emplace(std::move(key), id);
return {id, Kind::SyncPrimitive};
