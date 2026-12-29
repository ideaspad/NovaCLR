    // ExceptionDispatchInfo is already a VM handle. Decode the actual
    // Throw bodies from its registered defining image and project only
    // the fields and runtime services available for that handle.
    struct DispatchCode {
        const Image* image = nullptr;
        uint32_t token = 0;
        std::vector<Instruction> instructions;
    };
    std::array<DispatchCode, 2> dispatch_code_{};

    const Image* registered_dispatch_core(Location site) const {
        try {
            if (!plan_.dependencies) return nullptr;
            return plan_.dependencies->loaded_assembly(*plan_.image, "System.Private.CoreLib",
                linked_core_identity.substr(0, linked_core_identity.find(", Flags=")));
        } catch (const metadata::ParseError& error) {
            site.error(error.status, error.reason);
        }
    }

    static uint32_t dispatch_owner(const metadata::Tables& tables, uint32_t token) {
        const auto first = (token >> 24) == 4 ? 4u : 5u;
        const auto rid = token & 0xffffffu;
        uint32_t lo = 1, hi = tables.count(2) + 1;
        while (lo < hi) {
            const auto mid = lo + (hi - lo) / 2;
            if (tables.get(2, mid, first) <= rid) lo = mid + 1;
            else hi = mid;
        }
        return lo == 1 ? 0u : 0x02000000u | (lo - 1);
    }

    static bool dispatch_nested_state(const metadata::Tables& tables, uint32_t token, uint32_t owner) {
        if (token >> 24 != 2 || !(token & 0xffffffu)) return false;
        const auto row = token & 0xffffffu;
        if (tables.string(tables.get(2, row, 1)) != "DispatchState" ||
            !tables.string(tables.get(2, row, 2)).empty()) return false;
        for (uint32_t i = 1; i <= tables.count(41); ++i) {
            if (tables.get(41, i, 0) == row)
                return (0x02000000u | tables.get(41, i, 1)) == owner;
        }
        return false;
    }

    static void verify_dispatch_code(const DispatchCode& body, const metadata::MethodSignatureReader& reader,
                                     bool wrapper, uint32_t instance, uint32_t capture) {
        using Element = metadata::ElementType;
        const auto& input = *body.image;
        const auto& tables = reader.tables();
        const auto& method = input.methods.at((body.token & 0xffffffu) - 1);
        const auto owner = dispatch_owner(tables, body.token);
        const Location start{body.token, 0, &input};
        if (!owner || method.has_sections || method.local_signature || method.local_count ||
            (method.flags & 0x2430u) != (wrapper ? 0x10u : 0u) || (method.impl_flags & 0x27u))
            start.error(5, "unsupported dispatch IL method");
        enum class Slot { Handle, Error, Address };
        std::array<Slot, 4> values{};
        size_t depth = 0;
        uint32_t exception = 0, state = 0, field = 0;
        bool restored = false, captured = false, invoked = false, ended = false;
        for (const auto& ins : body.instructions) {
            const Location here{body.token, ins.il, &input};
            const auto push = [&](Slot slot) {
                if (depth >= values.size() || depth >= method.max_stack)
                    here.error(3, "invalid dispatch IL stack depth");
                values[depth++] = slot;
            };
            const auto pop = [&](Slot slot) {
                if (!depth || values[--depth] != slot) here.error(3, "invalid dispatch IL operand");
            };
            if (ins.tail || ins.constraint || ins.alignment || ins.is_volatile || ins.read_only ||
                (ended && ins.op)) here.error(5, "unsupported dispatch IL control flow");
            switch (ins.op) {
            case 0x00: break;
            case 0x02: push(wrapper ? Slot::Error : Slot::Handle); break;
            case 0x25:
                if (!depth) here.error(3, "invalid dispatch IL duplication");
                push(values[depth - 1]);
                break;
            case 0x7b: case 0x7c: {
                pop(Slot::Handle);
                const auto rid = ins.operand & 0xffffffu;
                if (wrapper || ins.operand >> 24 != 4 || dispatch_owner(tables, ins.operand) != owner ||
                    tables.get(4, rid, 0) != 0x21u) here.error(5, "invalid dispatch field owner");
                const auto slot = reader.read_field(ins.operand).type;
                const auto name = tables.string(tables.get(4, rid, 1));
                if (ins.op == 0x7b) {
                    if (name != "_exception" || (field && field != ins.operand) ||
                        slot.kind != Element::Class || slot.type_token >> 24 != 2 || !slot.children.empty())
                        here.error(5, "invalid dispatch exception field");
                    field = ins.operand;
                    exception = slot.type_token;
                    push(Slot::Error);
                } else {
                    if (name != "_dispatchState" || slot.kind != Element::ValueType ||
                        !slot.children.empty() || !dispatch_nested_state(tables, slot.type_token, exception))
                        here.error(5, "invalid dispatch state field");
                    state = slot.type_token;
                    push(Slot::Address);
                }
                break;
            }
            case 0x28:
                if (!wrapper || captured || ins.operand != capture)
                    here.error(5, "invalid dispatch capture call");
                pop(Slot::Error);
                push(Slot::Handle);
                captured = true;
                break;
            case 0x6f: {
                if (wrapper) {
                    if (!captured || invoked || ins.operand != instance)
                        here.error(5, "invalid dispatch instance call");
                    pop(Slot::Handle);
                    invoked = true;
                    break;
                }
                pop(Slot::Address);
                pop(Slot::Error);
                if (restored || !state || !exception || ins.operand >> 24 != 6 ||
                    dispatch_owner(tables, ins.operand) != exception)
                    here.error(5, "invalid dispatch restore owner");
                const auto& target = input.methods.at((ins.operand & 0xffffffu) - 1);
                const auto signature = reader.read(ins.operand);
                const auto& slots = signature.signature.children;
                if (target.type != "System.Exception" || target.name != "RestoreDispatchState" ||
                    (target.flags & 0x57u) != 3u || target.calling_convention != 0x20 ||
                    signature.generic_arity || slots.size() != 2 || slots[0].kind != Element::Void ||
                    slots[1].kind != Element::ByRef || slots[1].children.size() != 1 ||
                    slots[1].children[0].kind != Element::ValueType ||
                    slots[1].children[0].type_token != state)
                    here.error(5, "invalid dispatch restore signature");
                restored = true;
                break;
            }
            case 0x2a:
                if (!wrapper || !invoked || depth) here.error(3, "invalid dispatch return");
                ended = true;
                break;
            case 0x7a:
                pop(Slot::Error);
                if (wrapper || !restored || depth) here.error(3, "invalid dispatch throw");
                ended = true;
                break;
            default: here.error(5, "unsupported dispatch IL opcode");
            }
        }
        if (!ended) start.error(3, "dispatch IL falls through");
    }

    const DispatchCode& dispatch_body(Location site, const Image& image, bool wrapper) {
        auto& cached = dispatch_code_[wrapper ? 1 : 0];
        if (cached.image) return cached;
        const auto instance = dispatch_builtin(site, DispatchFrame::Instance).method;
        const auto token = wrapper ? dispatch_builtin(site, DispatchFrame::Static).method : instance;
        const auto capture = wrapper ? dispatch_builtin(site, DispatchFrame::Capture).method : 0u;
        try {
            const metadata::PeView pe(image.bytes);
            const metadata::Tables tables(pe);
            const metadata::MethodSignatureReader reader(pe, tables);
            Function fn;
            fn.method = &image.methods.at((token & 0xffffffu) - 1);
            fn.origin = &image;
            decode(image, tables, fn);
            DispatchCode code{&image, token, std::move(fn.code)};
            verify_dispatch_code(code, reader, wrapper, instance, capture);
            cached = std::move(code);
        } catch (const metadata::ParseError& error) {
            site.error(error.status, error.reason);
        }
        return cached;
    }

    void restore_dispatch(Location site, uint32_t handle, uint32_t id) {
        const auto& dispatch = exception_dispatch_.at(handle - 1);
        if (id != dispatch.id) site.error(3, "mismatched exception dispatch state");
        auto& source = exception_types_.at(id - 1);
        const auto cost = dispatch.frames.size() + dispatch.boundaries.size() + 1;
        if (cost > trace_budget_) site.error(7, "trace frame limit");
        trace_budget_ -= static_cast<uint32_t>(cost);
        source.trace_frames = dispatch.frames;
        source.trace_offsets = dispatch.offsets;
        source.dispatch_boundaries = dispatch.boundaries;
        source.trace = dispatch.trace;
        source.remote_trace = dispatch.remote_trace;
        source.dispatch_origin = dispatch.origin;
    }

    // The verifier restricts these handles to the two bound fields and
    // methods. The dispatch state address is a borrowed slot, never a
    // native pointer. The wrapper's transient Capture cannot escape.
    using DispatchObserver = void (*)(const DispatchCode&, const Instruction&);
    [[noreturn]] void run_dispatch_body(const DispatchCode& body, uint32_t argument, bool wrapper,
                                        DispatchObserver observe = nullptr) {
        std::array<uint32_t, 4> values{};
        size_t depth = 0;
        for (const auto& ins : body.instructions) {
            const Location here{body.token, ins.il, body.image};
            if (!remaining_) here.error(7, "typed instruction budget");
            --remaining_;
            switch (ins.op) {
            case 0x00: break;
            case 0x02: values[depth++] = argument; break;
            case 0x25:
                values[depth] = values[depth - 1];
                ++depth;
                break;
            case 0x7b:
                values[depth - 1] = exception_dispatch_.at(values[depth - 1] - 1).id;
                break;
            case 0x7c:
                // _dispatchState lives in the same slot as the EDI handle.
                break;
            case 0x28: {
                Call capture{};
                capture.method = ins.operand;
                capture.builtin = Builtin::ExceptionExtra;
                capture.id = static_cast<uint32_t>(ExceptionOp::Capture);
                if (!trace_budget_) here.error(7, "trace frame limit");
                --trace_budget_;
                try {
                    values[depth - 1] = exception_extra(capture, {},
                        {{values[depth - 1], Kind::Exception}}, here).bits;
                } catch (Raised& fault) {
                    if (fault.dispatch == Raised::Dispatch::NullCapture) {
                        fault.dispatch = Raised::Dispatch::NullStatic;
                        fault.wrapper_il = ins.il;
                    }
                    throw;
                }
                break;
            }
            case 0x6f:
                if (wrapper) {
                    try {
                        run_dispatch_body(dispatch_code_[0], values[--depth], false);
                    } catch (Raised& fault) {
                        if (fault.dispatch == Raised::Dispatch::Instance) {
                            fault.dispatch = Raised::Dispatch::Static;
                            fault.wrapper_il = ins.il;
                        }
                        throw;
                    }
                }
                depth -= 2;
                if (observe) observe(body, ins);
                restore_dispatch(here, values[depth + 1], values[depth]);
                break;
            case 0x7a:
                if (observe) observe(body, ins);
                raise_dispatch(here, values[--depth], Raised::Dispatch::Instance, ins.il);
            default:
                here.error(3, "unexpected dispatch IL instruction");
            }
        }
        Location{body.token, 0, body.image}.error(3, "dispatch IL falls through");
    }

    [[noreturn]] void run_dispatch(Location site, const Image& core, uint32_t argument, bool wrapper) {
        if (frames_.size() + (wrapper ? 2u : 1u) > depth_) site.error(7, "typed call depth");
        const auto& instance = dispatch_body(site, core, false);
        if (!wrapper) run_dispatch_body(instance, argument, false);
        const auto& caller = dispatch_body(site, core, true);
        struct Scope {
            std::vector<CapturedException>& items;
            size_t count;
            ~Scope() { items.resize(count); }
        } scope{exception_dispatch_, exception_dispatch_.size()};
        run_dispatch_body(caller, argument, true);
    }
