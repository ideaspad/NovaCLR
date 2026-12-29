    struct RegexSession {
        uint32_t program;
        uint32_t input;
        uint32_t begin;
        uint32_t end;
        std::vector<regex_bcl::Hit> hits{};
    };

    struct RegexObject {
        regex_bcl::Class kind;
        uint32_t session;
        uint32_t hit = 0;
        uint32_t slot = 0;
        uint32_t capture = regex_bcl::no_index;
    };

    // A failed match and an unknown group both expose empty captures; they
    // have distinct identities and names. Sessions pin only pool ids.
    // Capacity follows the image. Cached plans are private to an execution,
    // since only the capacity is observable and the plan budget is per call.
    struct RegexCacheEntry { uint32_t pattern, program; };
    std::vector<RegexCacheEntry> regex_cache_;
    std::vector<regex_bcl::Program> regex_programs_;
    std::vector<RegexSession> regex_sessions_{{0, 0, 0, 0}};
    std::vector<RegexObject> regex_objects_;
    std::map<std::array<uint32_t, 5>, uint32_t> regex_handles_;
    size_t regex_program_budget_ = 65536;
    size_t regex_history_budget_ = 131072;

    Value regex_object(RegexObject object) {
        const std::array<uint32_t, 5> key{object.kind, object.session, object.hit, object.slot, object.capture};
        const auto known = regex_handles_.find(key);
        if (known != regex_handles_.end()) return {known->second, Kind::RegexReference};
        if (regex_objects_.size() >= 65536) regex_bcl::exhausted();
        regex_objects_.push_back(object);
        const auto id = static_cast<uint32_t>(regex_objects_.size());
        regex_handles_.emplace(key, id);
        return {id, Kind::RegexReference};
    }

    uint32_t regex_compile(uint32_t pattern, uint32_t options, uint64_t timeout, bool cache, Location site) {
        if (!pattern) site.error(6, "System.ArgumentNullException");
        if (cache && heap_.regex_capacity) {
            for (auto it = regex_cache_.begin(); it != regex_cache_.end(); ++it) {
                const auto& known = regex_programs_.at(it->program);
                if (known.options == options && known.timeout == timeout && strings_.equal(pattern, it->pattern)) {
                    const auto entry = *it;
                    regex_cache_.erase(it);
                    regex_cache_.push_back(entry);
                    return entry.program;
                }
            }
        }
        auto plan = regex_bcl::Compiler().compile(strings_.text(pattern), options, timeout);
        const auto cost = plan.code.size() + strings_.text(pattern).size() + 1;
        if (cost > regex_program_budget_ || regex_programs_.size() >= 1024) regex_bcl::exhausted();
        regex_program_budget_ -= cost;
        regex_programs_.push_back(std::move(plan));
        const auto id = static_cast<uint32_t>(regex_programs_.size() - 1);
        if (cache && heap_.regex_capacity) {
            if (regex_cache_.size() == heap_.regex_capacity) regex_cache_.erase(regex_cache_.begin());
            regex_cache_.push_back({pattern, id});
        }
        return id;
    }

    Value regex_matches(uint32_t program, uint32_t source, uint32_t begin,
                        uint32_t end, uint32_t start, bool list) {
        using namespace regex_bcl;
        if (regex_sessions_.size() >= 8192) exhausted();
        RegexSession session{program, source, begin, end};
        Search search(regex_programs_.at(program), strings_.text(source), begin, end, start);
        Hit hit;
        while (search.next(hit)) {
            size_t cost = hit.slots.size();
            for (const auto& history : hit.slots) cost += history.size();
            if (cost > regex_history_budget_) exhausted();
            regex_history_budget_ -= cost;
            session.hits.push_back(std::move(hit));
            if (!list) break;
        }
        if (!list && session.hits.empty()) return regex_object({Match, 0});
        regex_sessions_.push_back(std::move(session));
        return regex_object({list ? MatchList : Match, static_cast<uint32_t>(regex_sessions_.size() - 1)});
    }

    Value regex_strings(const std::vector<uint32_t>& elements) {
        const auto id = strings_.new_array(static_cast<int32_t>(elements.size()));
        for (uint32_t i = 0; i < elements.size(); ++i) strings_.set_element(id, i, elements[i]);
        return {id, Kind::StringArray};
    }

    Value regex_query(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using namespace regex_bcl;
        const auto op = static_cast<Op>(call.id);
        if (op == Op::Empty) return regex_object({Match, 0});
        if (op == Op::Synchronized) {
            if (!args.at(0).bits) site.error(6, "System.ArgumentNullException");
            return args[0];
        }
        site.nonnull(receiver);
        const auto object = regex_objects_.at(receiver.bits - 1);
        const auto& session = regex_sessions_.at(object.session);
        const bool valid = object.session != 0;
        if (op == Op::ReadOnly) return {1};
        if (op == Op::IsSynchronized) return {0};
        if (object.kind == MatchList) {
            if (op == Op::ListCount) return {static_cast<uint32_t>(session.hits.size())};
            if (args.at(0).bits >= session.hits.size()) range_error();
            return regex_object({Match, object.session, args[0].bits});
        }
        const auto* hit = valid ? &session.hits.at(object.hit) : nullptr;
        const auto* plan = valid ? &regex_programs_.at(session.program) : nullptr;
        const auto* history = hit ? &hit->slots.at(object.slot) : nullptr;
        const auto count = history ? static_cast<uint32_t>(history->size()) : 0u;
        const auto piece = count ? (object.capture == no_index ? history->back() : history->at(object.capture))
                                 : Slice{};
        const auto string_arg = [&]() -> View {
            if (!args.at(0).bits) site.error(6, "System.ArgumentNullException");
            return strings_.text(args[0].bits);
        };
        switch (op) {
        case Op::Index: return {piece.index};
        case Op::Length: return {piece.length};
        case Op::Value:
            return {strings_.create(count ? piece.view(strings_.text(session.input)) : View{}), Kind::String};
        case Op::ValueSpan:
            return {count ? chars_.from_string(session.input) : 0u, Kind::ReadOnlyCharSpan, piece.index,
                    0, true, piece.length};
        case Op::Success: return {count != 0};
        case Op::Name:
            if (!plan) return {strings_.create(object.slot ? u"" : u"0"), Kind::String};
            return {strings_.create(plan->groups.at(object.slot)), Kind::String};
        case Op::Groups: return regex_object({GroupList, object.session, object.hit});
        case Op::Captures: return regex_object({CaptureList, object.session, object.hit, object.slot});
        case Op::ListCount:
            if (object.kind == CaptureList) return {count};
            return {plan ? static_cast<uint32_t>(plan->groups.size()) : 1u};
        case Op::TryGroup: {
            const auto& output = args.at(1);
            if (output.kind != Kind::ReferenceAddress || output.read_only || !output.frame)
                site.error(3, "invalid regular expression group output");
            const auto index = plan ? plan->number(string_arg()) : no_index;
            Value group{0, Kind::RegexReference};
            if (index == 0) group = regex_object({Match, object.session, object.hit});
            else if (index != no_index) group = regex_object({Group, object.session, object.hit, index});
            slot(output, site) = group;
            return {index != no_index};
        }
        case Op::Contains:
            if (!plan) site.error(6, "System.NullReferenceException");
            return {plan->number(string_arg()) != no_index};
        case Op::Item: {
            auto index = args.at(0).bits;
            if (object.kind == CaptureList) {
                if (index >= count) range_error();
                if (index + 1 < count) return regex_object({Capture, object.session, object.hit, object.slot, index});
                index = object.slot;
            } else if (call.signature.parameters[0].kind == Kind::String) {
                index = plan ? plan->number(string_arg()) : no_index;
            }
            if (index == 0) return regex_object({Match, object.session, object.hit});
            if (!plan || index >= plan->groups.size()) return regex_object({Group, 0, 0, no_index});
            return regex_object({Group, object.session, object.hit, index});
        }
        case Op::Next: {
            if (!valid) return receiver;
            const auto next = piece.index + piece.length + (piece.length ? 0u : 1u);
            if (next > session.end) return regex_object({Match, 0});
            return regex_matches(session.program, session.input, session.begin, session.end, next, false);
        }
        case Op::Result: {
            const auto replacement = string_arg();
            if (!hit) site.error(6, "System.NotSupportedException");
            Text text;
            expand(text, replacement, strings_.text(session.input), *plan, *hit);
            return {strings_.create(text), Kind::String};
        }
        default: site.error(3, "invalid regular expression result operation");
        }
    }

    // The input stays borrowed so mutations to the backing array are observed
    // on the next MoveNext. Each produced state is immutable: assigning a
    // cursor copies its progress without sharing its next position.
    struct RegexCursorState {
        Value input;
        uint32_t program;
        uint32_t from;
        uint32_t remaining;
        uint32_t previous = 0;
        bool complete = false;
    };
    std::vector<RegexCursorState> regex_cursors_;
    regex_bcl::SearchScratch regex_cursor_scratch_;

    uint32_t regex_save_cursor(const RegexCursorState& state) {
        if (regex_cursors_.size() >= 131072) regex_bcl::exhausted();
        regex_cursors_.push_back(state);
        return static_cast<uint32_t>(regex_cursors_.size());
    }

    Value regex_iterate(const Call& call, Value receiver, Location site) {
        using namespace regex_bcl;
        const auto op = static_cast<Op>(call.id);
        auto& value = slot(receiver, site);
        if (op == Op::Dispose) return {};
        if (op == Op::CopyCursor) return value;
        if (op == Op::ValueIndex) return {value.bits};
        if (op == Op::ValueLength) return {value.count};
        const bool split = call.owner.kind == Kind::RegexSplitCursor;
        if (op == Op::Current) {
            Value result{value.count, split ? Kind::RangeValue : Kind::RegexValueMatch};
            if (split) result.high = value.high;
            else result.count = value.high;
            return result;
        }
        if (op != Op::Advance || receiver.read_only) site.error(3, "invalid regular expression cursor");
        if (!value.bits) {
            if (!split) site.error(6, "System.NullReferenceException");
            return {};
        }
        auto state = regex_cursors_.at(value.bits - 1);
        if (state.complete) return {};
        const auto end = state.input.count;
        // .NET 10.0.14 converts an uninitialized split boundary (-1) to
        // Index for a count of one. This fails on advancing, not creation.
        if (split && !state.remaining && state.previous == no_index) range_error();
        Hit hit;
        bool found = false;
        if (state.remaining && state.from <= end) {
            const auto source = state.input;
            const auto input = chars_.view(source.bits, source.index, source.count, strings_);
            Search search(regex_programs_.at(state.program), input, 0, end, state.from, &regex_cursor_scratch_);
            found = search.next(hit);
        }
        if (found) {
            const auto part = hit.whole();
            value.count = split ? (state.previous == no_index ? 0u : state.previous) : part.index;
            value.high = split ? part.index : part.length;
            state.previous = part.index + part.length;
            state.from = state.previous + (part.length ? 0u : 1u);
            --state.remaining;
        } else {
            state.complete = true;
            if (split) {
                value.count = state.previous == no_index ? 0u : state.previous;
                value.high = end;
            }
        }
        value.bits = regex_save_cursor(state);
        return {found || split};
    }

    Value regex_callback(uint32_t program, uint32_t source, uint32_t from,
                         uint32_t limit, Value evaluator, Location site) {
        using namespace regex_bcl;
        if (!evaluator.bits) site.error(6, "System.ArgumentNullException");
        if (!limit) return {source, Kind::String};
        if (regex_sessions_.size() >= 8192) exhausted();
        // The callback may recursively compile patterns or create strings.
        // Never retain a view into an execution pool across a managed call.
        const Text input = strings_.text(source);
        const Program plan = regex_programs_.at(program);
        const auto end = static_cast<uint32_t>(input.size());
        const auto session = static_cast<uint32_t>(regex_sessions_.size());
        regex_sessions_.push_back({program, source, 0, end});
        Search search(plan, input, 0, end, from, &regex_cursor_scratch_);
        Text output;
        Hit hit;
        uint32_t previous = 0, count = 0;
        while (count < limit && search.next(hit)) {
            const auto part = hit.whole();
            size_t cost = hit.slots.size();
            for (const auto& history : hit.slots) cost += history.size();
            if (cost > regex_history_budget_) exhausted();
            regex_history_budget_ -= cost;
            regex_sessions_.at(session).hits.push_back(std::move(hit));
            const auto match = regex_object({Match, session, count++});
            append(output, View(input).substr(previous, part.index - previous));
            const auto text = invoke_delegate(evaluator, {match}, site);
            if (text.bits) append(output, strings_.text(text.bits));
            previous = part.index + part.length;
        }
        if (!count) return {source, Kind::String};
        append(output, View(input).substr(previous));
        return {strings_.create(output), Kind::String};
    }

    Value regex_operation(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using namespace regex_bcl;
        const auto op = static_cast<Op>(call.id);
        if (cursor(call.owner.kind)) return regex_iterate(call, receiver, site);
        if (op == Op::CacheSize) return {heap_.regex_capacity};
        if (op == Op::SetCacheSize) {
            if (args.at(0).integer() < 0) range_error();
            heap_.regex_capacity = args[0].bits;
            if (regex_cache_.size() > heap_.regex_capacity)
                regex_cache_.erase(regex_cache_.begin(), regex_cache_.end() - heap_.regex_capacity);
            return {};
        }
        if (op >= Op::Index) return regex_query(call, receiver, args, site);
        const auto text_arg = [&](size_t i) -> const Text& {
            if (!args.at(i).bits) site.error(6, "System.ArgumentNullException");
            return strings_.text(args[i].bits);
        };
        if (op == Op::Escape || op == Op::Unescape) {
            const auto& input = text_arg(0);
            const auto result = escape(input, op == Op::Unescape);
            return {result == input ? args[0].bits : strings_.create(result), Kind::String};
        }
        const auto instance = call.signature.instance;
        const auto n = args.size();
        uint32_t program = 0;
        if (instance && op != Op::Construct) {
            site.nonnull(receiver);
            program = regex_objects_.at(receiver.bits - 1).session;
        } else {
            const size_t policy = instance ? 1 : op == Op::Replace ? 3 : 2;
            const auto options = n > policy ? args.at(policy).bits : 0;
            const auto timeout = n > policy + 1 ? args.at(policy + 1).numeric().bits : infinite_ticks;
            program = regex_compile(args.at(instance ? 0 : 1).bits, options, timeout, !instance, site);
            if (instance) return regex_object({Regex, program});
        }
        const auto& plan = regex_programs_.at(program);
        switch (op) {
        case Op::Options: return {plan.options};
        case Op::Timeout: return Value::from({Kind::TimeSpan, plan.timeout});
        case Op::RightToLeft: return {0}; // RightToLeft is rejected at construction.
        case Op::Names: {
            std::vector<uint32_t> labels;
            for (const auto& label : plan.groups) labels.push_back(strings_.create(label));
            return regex_strings(labels);
        }
        case Op::Numbers: {
            const auto id = storage_.array(static_cast<int32_t>(plan.groups.size()));
            for (uint32_t i = 0; i < plan.groups.size(); ++i) storage_.set_element(id, i, i);
            return {id, Kind::Array};
        }
        case Op::NameOf: {
            const auto index = args.at(0).bits;
            if (index >= plan.groups.size()) return {strings_.create(u""), Kind::String};
            return {strings_.create(plan.groups[index]), Kind::String};
        }
        case Op::NumberOf: return {plan.number(text_arg(0))};
        default: break;
        }
        const auto source = args.at(0);
        if (source.stack_backed) site.error(5, "regular expression requires a managed span");
        const View input = source.kind == Kind::ReadOnlyCharSpan
            ? chars_.view(source.bits, source.index, source.count, strings_) : View(text_arg(0));
        if (input.size() > 32768) exhausted();
        uint32_t begin = 0, end = static_cast<uint32_t>(input.size()), from = 0, limit = no_index;
        View replacement;
        if (op == Op::Replace) {
            const auto index = instance ? 1u : 2u;
            if (call.signature.parameters[index].kind == Kind::String) replacement = text_arg(index);
            else if (!args[index].bits) site.error(6, "System.ArgumentNullException");
            if (instance && n >= 3) {
                if (args[2].integer() < -1) range_error();
                limit = args[2].bits;
            }
            if (instance && n == 4) from = args[3].bits;
            if (from > end) range_error();
            if (call.signature.parameters[index].kind == Kind::Delegate)
                return regex_callback(program, source.bits, from, limit, args[index], site);
        } else if (op == Op::Split || op == Op::EnumerateSplits) {
            if (instance && n >= 2) {
                if (args[1].integer() < 0) range_error();
                limit = args[1].bits - 1;
            }
            if (instance && n == 3) from = args[2].bits;
        } else if (instance && n >= 2) {
            from = args[1].bits;
            if (op == Op::EnumerateMatches && args[1].integer() < 0)
                site.error(5, "negative match cursor start");
            if (op != Op::EnumerateMatches && from > end) range_error();
            if (n == 3) {
                begin = from;
                if (args[2].bits > end - begin) range_error();
                end = begin + args[2].bits;
            }
        }
        if (op == Op::EnumerateMatches || op == Op::EnumerateSplits) {
            if (op == Op::EnumerateSplits && from > end) range_error();
            if (source.frame || source.stack_backed) site.error(5, "regular expression requires a managed span");
            return {regex_save_cursor({source, program, from, limit, no_index}), call.signature.result.kind};
        }
        if (op == Op::Match || op == Op::Matches) {
            return regex_matches(program, source.bits, begin, end, from, op == Op::Matches);
        }
        Search search(plan, input, begin, end, from);
        Hit hit;
        if (op == Op::IsMatch) return {search.next(hit)};
        uint32_t count = 0, previous = 0;
        Text output;
        std::vector<uint32_t> pieces;
        size_t expansion_budget = 1024 * 1024;
        while (count < limit && search.next(hit)) {
            ++count;
            if (op == Op::Count) continue;
            const auto whole = hit.whole();
            const auto prefix = input.substr(previous, whole.index - previous);
            previous = whole.index + whole.length;
            if (op == Op::Replace) {
                if (replacement.size() > expansion_budget) exhausted();
                expansion_budget -= replacement.size();
                append(output, prefix);
                expand(output, replacement, input, plan, hit);
            } else {
                pieces.push_back(strings_.create(prefix));
                for (size_t i = 1; i < hit.slots.size(); ++i) {
                    if (!hit.slots[i].empty()) pieces.push_back(strings_.create(hit.slots[i].back().view(input)));
                }
                if (pieces.size() > 65536) exhausted();
            }
        }
        if (op == Op::Count) return {count};
        if (op == Op::Replace) {
            if (!count) return source;
            append(output, input.substr(previous));
            return {strings_.create(output), Kind::String};
        }
        pieces.push_back(count ? strings_.create(input.substr(previous)) : source.bits);
        return regex_strings(pieces);
    }
