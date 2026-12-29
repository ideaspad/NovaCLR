    // A StringHandleOnStack carries the suspended wrapper's frame id, never a
    // raw pointer. Its only root is the actual String in argument zero.
    static bool string_pool_address(const Frame& owner, const Value& address, bool handle) {
        return owner.linked && owner.linked->string_pool_call() && owner.variables.size() == 1 &&
               owner.variables.front().kind == Kind::String && owner.variables.front().bits &&
               address.kind == (handle ? Kind::ReadOnlyObjectAddress : Kind::NativeAddress) &&
               address.frame == owner.id && address.read_only == handle && !address.bits &&
               !address.index && !address.count && !address.high && !address.field &&
               !address.stack_backed && !address.list_span && !address.sql_present;
    }

    void check_string_handle_owner(const Frame& frame, const Value& address, Location site) const {
        if (!frame.linked->string_handle_ctor() || frames_.size() < 2 || frames_.back() != &frame)
            site.error(3, "missing string handle owner");
        const auto& owner = *frames_[frames_.size() - 2];
        if (!string_pool_address(owner, address, false) || owner.linked->module != frame.linked->module ||
            frame.variables.size() != 3 || frame.variables.at(1).frame != address.frame)
            site.error(3, "invalid string handle owner");
    }

    void store_string_handle(Frame& frame, const Value& address, Location site) {
        check_string_handle_owner(frame, address, site);
        const auto self = frame.pop();
        if (self.kind != Kind::ReadOnlyObjectAddress || self.bits != 1 || self.frame != frame.id ||
            self.index != 2 || self.field || self.high || self.count || self.stack_backed || self.read_only ||
            self.list_span || frame.variables.at(2).kind != Kind::Void)
            site.error(3, "invalid string handle destination");
        // Publish only the typed handle, and only after the managed stfld.
        frame.variables.at(2) = {0, Kind::ReadOnlyObjectAddress, 0, address.frame, true};
    }

    void call_string_pool(Frame& frame, const LinkedEdge& edge, Location site) {
        const auto handle = frame.pop();
        if (!plan_.reference_statics || !string_pool_address(frame, handle, true) ||
            !edge.service || edge.service->name != frame.function->method->name ||
            edge.service->type != "System.String" || edge.service->impl_flags != 0x80)
            site.error(3, "invalid string pool handle");
        auto& value = frame.variables.front();
        const auto op = edge.service->name == "Intern" ? Builtin::StringIntern : Builtin::StringIsInterned;
        value.bits = strings_.invoke(op, 0, {value.bits});
    }
