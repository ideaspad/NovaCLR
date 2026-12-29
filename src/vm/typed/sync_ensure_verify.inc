if (ins.op != 0x28 || ins.constraint || sig.instance) reject("invalid lazy initializer call");
Slot initialized{sig.result};
for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
    if (it->kind == Kind::ReferenceAddress) {
        const Type type = it->token ? root_object : text;
        const auto address = pop(Use::ClearReference);
        if (address.type != *it || address.access != Access::Writable || !address.origin ||
            address.origin > declared_.size() || declared_[address.origin - 1] != type)
            reject("invalid lazy reference slot");
        auto& slot = state_.variables.at(address.origin - 1);
        if (slot.type != type) reject("uninitialized lazy reference slot");
        Slot possible{type};
        if (it + 1 == sig.parameters.rend()) {
            // The old target or an arbitrary Func<object> result can flow out.
            if (type == root_object && sig.parameters.back().kind == Kind::Delegate) {
                possible.may_be_boxed = true;
                possible.may_be_exception = true;
            }
            join(slot, possible, il_);
            initialized = slot;
        } else {
            join(slot, possible, il_);
        }
    } else if (it->kind == Kind::ByRef) {
        const auto address = take(*it);
        if (!address.slot_address || address.access != Access::Writable)
            reject("lazy initializer requires writable local storage");
    } else {
        take(*it);
    }
}
push(initialized);
return;
