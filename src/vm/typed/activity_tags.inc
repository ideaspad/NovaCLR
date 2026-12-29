    // References live for this invocation, like the Activity records. Keep
    // duplicates in order: AddTag appends, SetTag updates the first match.
    using TagValues = std::vector<std::pair<uint32_t, Value>>;
    struct ActivityValues {
        TagValues tags;
        TagValues properties;
        bool has_properties = false;
    };
    std::vector<TagValues> tag_collections_;
    std::map<uint32_t, ActivityValues> activity_values_;
    size_t tag_count_ = 0;
    static constexpr size_t tag_limit = 16384;

    [[noreturn]] void invalid_tag(std::u16string_view key, bool duplicate, Location site) {
        const auto reason = duplicate ? "System.InvalidOperationException" : "System.ArgumentNullException";
        const auto id = exception_id(reason, site);
        auto& error = exception_types_.at(id - 1);
        if (duplicate) {
            std::u16string message = u"\"The collection already contains item with same key '";
            message += key;
            message += u"''\"";
            error.message = strings_.create(message);
        } else {
            error.parameter = strings_.create(key);
            error.message = exception_text(strings_, reason, 0, error.parameter);
        }
        throw Raised{{6, site.token, site.il, reason}, id};
    }

    Value activity_tag_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using Op = activity_tags::Operation;
        const auto op = static_cast<Op>(call.id);
        if (op == Op::Create) {
            if (tag_collections_.size() >= 4096) site.error(7, "tag collection limit");
            TagValues copy;
            if (!args.empty()) {
                if (!args[0].bits) invalid_tag(u"list", false, site);
                const auto& values = tag_collections_.at(args[0].bits - 1);
                // The enumerable constructor uses the indexer. A null value
                // removes a key, unlike Add(key, null) on the original collection.
                for (const auto& pair : values) {
                    if (!pair.second.bits) continue;
                    if (copy.size() >= tag_limit - tag_count_) site.error(7, "tag count limit");
                    copy.push_back(pair);
                }
                tag_count_ += copy.size();
            }
            tag_collections_.push_back(std::move(copy));
            return {static_cast<uint32_t>(tag_collections_.size()), Kind::ProcessStartInfo};
        }
        site.nonnull(receiver);
        const auto key = args.empty() ? 0u : args[0].bits;
        const bool collection = call.owner == activity_tags::collection;
        const bool custom = op == Op::GetProperty || op == Op::SetProperty;
        if (collection && !key && (op == Op::Add || op == Op::Remove || op == Op::Set))
            invalid_tag(u"key", false, site);
        auto get_entries = [&]() -> TagValues& {
            if (collection) return tag_collections_.at(receiver.bits - 1);
            if (receiver.bits > 4096) site.error(3, "invalid activity handle");
            auto& item = activity_values_[receiver.bits];
            if (!custom) return item.tags;
            if (op == Op::SetProperty) item.has_properties = true;
            if (!key && item.has_properties) invalid_tag(u"key", false, site);
            return item.properties;
        };
        auto& entries = get_entries();
        if (op == Op::Count) return {static_cast<uint32_t>(entries.size())};
        if (op == Op::ReadOnly) return Value::number(false);
        if (op == Op::Clear) {
            tag_count_ -= entries.size();
            entries.clear();
            return {};
        }
        auto it = op == Op::AddTag ? entries.end() : entries.begin();
        while (it != entries.end() && !strings_.equal(key, it->first)) ++it;
        const bool found = it != entries.end();
        const auto current = found ? it->second : Value{0, Kind::Object};
        switch (op) {
        case Op::Get: case Op::GetTag: case Op::GetProperty: return current;
        case Op::Contains: return Value::number(found);
        case Op::TryGet:
            if (args[1].kind != Kind::ReferenceAddress || args[1].read_only || !args[1].frame)
                site.error(3, "invalid activity tag output");
            write(args[1], current, site);
            return Value::number(found);
        case Op::Remove:
            if (found) {
                entries.erase(it);
                --tag_count_;
            }
            return Value::number(found);
        case Op::Add:
            if (found) invalid_tag(strings_.text(key), true, site);
            break;
        case Op::Set: case Op::SetProperty: case Op::SetTag: case Op::AddTag: break;
        default: site.error(3, "invalid activity tag operation");
        }
        const auto value = args[1];
        if (value.bits && value.kind != Kind::Object && value.kind != Kind::String &&
            value.kind != Kind::Array && value.kind != Kind::ByteArray && value.kind != Kind::Exception)
            site.error(5, "unsupported activity tag value");
        if (!value.bits && op != Op::Add && op != Op::AddTag) {
            if (found) {
                entries.erase(it);
                --tag_count_;
            }
        } else if (found) {
            it->second = value;
        } else {
            if (tag_count_ >= tag_limit) site.error(7, "tag count limit");
            entries.emplace_back(key, value);
            ++tag_count_;
        }
        return op == Op::SetTag || op == Op::AddTag ? receiver : Value{};
    }
