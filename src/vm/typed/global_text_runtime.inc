    // Shared identity for each mutable StringInfo, enumerator and IdnMapping.
    struct GlobalTextState {
        uint32_t source = 0;
        std::vector<int32_t> starts;
        uint32_t offset = 0;
        uint32_t next = 0;
        uint32_t current = 0;
        bool active = false;
        bool strict = false;
        bool unassigned = false;
    };
    std::deque<GlobalTextState> global_texts_;
    size_t global_text_budget_ = 1u << 22;

    void global_text_charge(size_t count, Location site) {
        if (count > global_text_budget_) site.error(7, "text element work limit");
        global_text_budget_ -= count;
    }

    [[noreturn]] void global_text_error(const char* reason, const char16_t* parameter, Location site) {
        const auto id = exception_id(reason, site);
        auto& record = exception_types_.at(id - 1);
        record.parameter = strings_.create(parameter);
        record.message = exception_text(strings_, reason, 0, record.parameter, 0);
        throw Raised{{6, site.token, site.il, reason}, id};
    }

    Value global_map(const GlobalTextState& map, bool unicode, const std::vector<Value>& args, Location site) {
        constexpr auto range = "System.ArgumentOutOfRangeException";
        const auto name = unicode ? u"ascii" : u"unicode";
        if (!args[0].bits) global_text_error("System.ArgumentNullException", name, site);
        const std::u16string_view text = strings_.text(args[0].bits);
        const auto start = args.size() == 1 ? 0u : args[1].bits;
        if (start > INT32_MAX) global_text_error(range, u"index", site);
        const auto count = args.size() < 3 ? static_cast<uint32_t>(text.size()) - start : args[2].bits;
        if (count > INT32_MAX) global_text_error(range, u"count", site);
        if (start > text.size()) global_text_error(range, u"index", site);
        if (count > text.size() - start) global_text_error(range, name, site);
        global_text_charge(count, site);
        try {
            const auto result = idn_labels::convert(text.substr(start, count), unicode, map.strict);
            if (text == result) return args[0];
            return {strings_.create(result), Kind::String};
        } catch (const idn_labels::Invalid&) {
            global_text_error("System.ArgumentException", name, site);
        } catch (const idn_labels::Unsupported&) {
            site.error(5, "unsupported IDN mapping or script");
        }
    }

    Value global_text_operation(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using Op = global_text::Op;
        const auto op = static_cast<Op>(call.id);
        constexpr auto range = "System.ArgumentOutOfRangeException";
        constexpr auto null_arg = "System.ArgumentNullException";
        if (op == Op::Create || op == Op::Enumerate) {
            if (global_texts_.size() >= 4096) site.error(7, "text object limit");
            GlobalTextState state;
            const auto kind = op == Op::Create ? call.owner.kind : Kind::TextElementEnumerator;
            if (kind != Kind::IdnMapping) {
                state.source = args.empty() ? strings_.create({}) : args[0].bits;
                if (!state.source) global_text_error(null_arg, op == Op::Create ? u"value" : u"str", site);
                if (args.size() == 2) {
                    state.offset = args[1].bits;
                    if (state.offset > strings_.text(state.source).size()) global_text_error(range, u"index", site);
                    state.next = state.offset;
                }
            }
            global_texts_.push_back(std::move(state));
            return {static_cast<uint32_t>(global_texts_.size()), kind};
        }
        site.nonnull(receiver);
        auto& state = global_texts_.at(receiver.bits - 1);
        switch (op) {
        case Op::Text: return {state.source, Kind::String};
        case Op::Assign:
            if (!args[0].bits) global_text_error(null_arg, u"value", site);
            state.source = args[0].bits;
            state.starts.clear();
            return {};
        case Op::Count: case Op::Substring: {
            const auto size = static_cast<uint32_t>(strings_.text(state.source).size());
            if (state.starts.empty() && size) {
                global_text_charge(size, site);
                state.starts = strings_.element_starts(state.source);
            }
            const auto n = static_cast<uint32_t>(state.starts.size());
            if (op == Op::Count) return {n};
            const auto start = args[0].bits;
            if (start >= n) global_text_error(range, u"startingTextElement", site);
            const auto count = args.size() == 2 ? args[1].bits : n - start;
            if (count > n - start) global_text_error(range, u"lengthInTextElements", site);
            const auto left = state.starts[start];
            const auto right = start + count == n ? static_cast<int32_t>(size) : state.starts[start + count];
            return {strings_.substring(state.source, left, right - left), Kind::String};
        }
        case Op::MoveNext:
            state.current = state.next;
            state.active = state.next < strings_.text(state.source).size();
            if (state.active) {
                const auto length = strings_.globalization(StringOp::NextElementLength, 0,
                                                           {state.source, state.current});
                global_text_charge(length, site);
                state.next += length;
            }
            return Value::number(state.active);
        case Op::Reset:
            state.active = false;
            state.next = state.offset;
            return {};
        case Op::Index: case Op::Current:
            if (!state.active) site.error(6, "System.InvalidOperationException");
            if (op == Op::Index) return {state.current - state.offset};
            return {strings_.substring(state.source, state.current, state.next - state.current), Kind::String};
        case Op::AllowUnassigned: return Value::number(state.unassigned);
        case Op::Std3: return Value::number(state.strict);
        case Op::SetAllowUnassigned: state.unassigned = args[0].bits != 0; return {};
        case Op::SetStd3: state.strict = args[0].bits != 0; return {};
        case Op::Ascii: case Op::Unicode: return global_map(state, op == Op::Unicode, args, site);
        default: site.error(3, "invalid global text operation");
        }
    }
