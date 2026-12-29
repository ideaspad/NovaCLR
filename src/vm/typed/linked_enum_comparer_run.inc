    // Included in comparer_init::Run. A closed invocation has two boxes
    // at most. Its values contain no references. Borrowed data addresses
    // name a box and a validated storage tag, never a machine pointer.
    Item value_box(Item value) {
        check(graph_.operation && value.tag == Tag::Value && value.slot == graph_.target.element &&
              boxes_.size() <= 2);
        boxes_.push_back(value);
        return {Tag::Box, boxes_.size() - 1};
    }

    const Item& boxed(Item box) const {
        check(box.tag == Tag::Box && box.bits && box.bits < boxes_.size());
        const auto& value = boxes_[box.word()];
        check(value.tag == Tag::Value && value.slot == graph_.target.element);
        return value;
    }

    uint32_t box_handle(Item box) const {
        check(box.tag == Tag::Box && box.bits && box.bits < boxes_.size());
        const auto& value = boxes_[box.word()];
        if (value.tag == Tag::ForeignBox) {
            check(foreign_handle_ && value.slot == foreign_handle_);
            return foreign_handle_;
        }
        check(value.tag == Tag::Value && value.slot == graph_.target.element);
        return graph_.target.element_handle();
    }

    void scalar_arguments(const Body& caller, const Instruction& site, const Body& callee,
                        std::vector<Item>& args) {
        if (&callee == graph_.primitive_compare) {
            check(args.size() == 2);
            if (graph_.primitive) {
                // GenericComparer<T> passes an unboxed managed pointer. Its
                // !0 has been checked against the closed IComparable<T> slot.
                check(&caller == graph_.operation && site.op == 0x6f &&
                      site.constraint == graph_.variable && site.operand == graph_.object_slot);
                const auto& left = dereference(args[0]);
                check(left.tag == Tag::Value && left.slot == graph_.target.element &&
                      args[1].tag == Tag::Value && args[1].slot == graph_.target.element);
                args[1] = integral_payload(args[1].bits, graph_.primitive);
            } else {
                // Enum.CompareTo's switch selects both the signed borrow
                // and the concrete primitive MethodDef for this storage.
                check(caller.fn.method == graph_.target.value && site.op == 0x28 && !site.constraint &&
                      site.operand == callee.fn.method->token && args[0].tag == Tag::RawAddress &&
                      args[0].slot == graph_.target.enum_tag && args[1].tag == Tag::Payload);
            }
            return;
        }
        if (callee.action == Action::EnumVirtual ||
            (graph_.primitive_compare && callee.fn.method == graph_.target.value)) {
            check(site.op == 0x6f && site.constraint == graph_.variable && site.operand == graph_.object_slot &&
                  &caller == (graph_.enum_helper ? graph_.enum_helper : graph_.operation) &&
                  args.size() == (graph_.enum_helper ? 2u : 1u));
            // The selected virtual lives on System.Enum. The constrained
            // receiver needs a fresh box separate from the boxed right side.
            args.front() = value_box(dereference(args.front()));
            if (args.size() == 2) boxed(args[1]);
            return;
        }
        const auto& method = *callee.fn.method;
        check(!site.constraint && !callee.dispatch);
        // Enum calls Object.GetType on this and uses callvirt for
        // the null check on the other object. GetType itself is nonvirtual.
        if (method.type == "System.Object" && method.name == "GetType") {
            check((site.op == 0x28 || site.op == 0x6f) && args.size() == 1 &&
                  caller.fn.method == graph_.target.value);
            box_handle(args.front());
            return;
        }
        check(site.op == 0x28);
        if (&callee == graph_.enum_helper) {
            check(&caller == graph_.operation && site.operand >> 24 == 43 && args.size() == 2 &&
                  args[0].tag == Tag::Value && args[1].tag == Tag::Value);
        } else if (&callee == graph_.primitive_hash) {
            check(caller.fn.method == graph_.target.value && args.size() == 1 &&
                  args[0].tag == Tag::RawAddress && args[0].slot == graph_.target.enum_tag);
        } else if (method.type == "System.Enum") {
            check(method.name == "InternalGetCorElementType");
        } else if (method.type == unsafe_type) {
            check(site.operand >> 24 == 43);
        }
    }

    Item enum_service(const Body& caller, const Instruction& site, const Body& callee, Item value) const {
        check(graph_.operation && site.op == 0x28);
        switch (callee.action) {
        case Action::TableOf:
            return {Tag::TablePointer, table_id(box_handle(value))};
        case Action::Primitive:
            check(id(value) == graph_.target.element_handle());
            return Item::number(graph_.target.enum_tag);
        case Action::AsObject:
            boxed(value);
            check(caller.fn.method->name == "GetRawData");
            return {Tag::RawObject, value.bits};
        case Action::AsBytes:
            check(caller.fn.method == graph_.target.value && value.tag == Tag::RawAddress &&
                  value.slot == 5 && graph_.raw_as);
            return {Tag::RawAddress, value.bits, graph_.raw_as};
        default:
            throw metadata::ParseError{5, site.il, "unsupported enum comparer service"};
        }
    }

    Item enum_address(Member member, Item object) const {
        check(graph_.operation);
        if (member == Member::Exposed) {
            const auto type_id = static_cast<uint32_t>(object.bits >> 3);
            check(object.tag == Tag::Auxiliary && !(object.bits & 7u) &&
                  (object.bits >> 3) <= UINT32_MAX && enum_type_handle(type_id));
            return {Tag::Exposed, object.bits};
        }
        check(member == Member::Data && object.tag == Tag::RawObject);
        boxed({Tag::Box, object.bits});
        return {Tag::RawAddress, object.bits, 5};
    }

    static Item integral_payload(uint64_t bits, uint32_t tag) {
        check(tag >= 4 && tag <= 11);
        if (tag >= 10) return {Tag::Payload, bits};
        const auto count = 8u << ((tag - 4) / 2);
        const auto mask32 = static_cast<uint32_t>((uint64_t{1} << count) - 1);
        auto value = static_cast<uint32_t>(bits) & mask32;
        if (!(tag & 1) && (value & (1u << (count - 1)))) value |= ~mask32;
        return {Tag::Payload, value};
    }

    Item integral_load(const Body& caller, Item address_value, uint32_t opcode) {
        check(graph_.operation && (&caller == graph_.primitive_hash || &caller == graph_.primitive_compare ||
              caller.fn.method == graph_.target.value));
        const auto tag = graph_.primitive ? graph_.primitive : address_value.slot;
        check(tag >= 4 && tag <= 11 && opcode == (tag >= 10 ? 0x4cu : 0x46u + tag - 4u));
        if (graph_.primitive) {
            const auto& value = dereference(address_value);
            check(&caller == graph_.primitive_compare && value.tag == Tag::Value && value.slot == graph_.target.element);
            return integral_payload(value.bits, tag);
        }
        const uint32_t storage = graph_.target.enum_tag;
        check(address_value.tag == Tag::RawAddress && storage >= 4 && storage <= 11 &&
              (tag >> 1) == (storage >> 1) && (!graph_.primitive_compare || tag == storage));
        return integral_payload(boxed({Tag::Box, address_value.bits}).bits, tag);
    }

    bool integral_branch(const Body& body, uint32_t op, Item left, Item right) const {
        const auto tag = graph_.primitive ? graph_.primitive : graph_.target.enum_tag;
        check(&body == graph_.primitive_compare && tag >= 8 && tag <= 11 &&
              left.tag == Tag::Payload && right.tag == Tag::Payload &&
              bool(tag & 1) == (op == 0x34 || op == 0x36));
        const auto branch = op == 0x2f ? ir::Op::Bge : op == 0x31 ? ir::Op::Ble :
                            op == 0x34 ? ir::Op::BgeUn : ir::Op::BleUn;
        return interp::compare_wide(branch, left.bits, right.bits, uint64_t{1} << (tag >= 10 ? 63 : 31));
    }

    Item enum_integer(const Body& body, uint32_t op, Item left, Item right) const {
        check(&body == graph_.primitive_hash && graph_.target.enum_tag >= 10 && left.tag == Tag::Payload);
        if (op == 0x61) {
            check(right.tag == Tag::Payload);
            return {Tag::Payload, left.bits ^ right.bits};
        }
        check(right.tag == Tag::Number && (op == 0x63 || op == 0x64));
        const auto shift = right.word() & 63u;
        auto result = left.bits >> shift;
        if (op == 0x63 && shift && left.bits >> 63) result |= UINT64_MAX << (64 - shift);
        return {Tag::Payload, result};
    }
