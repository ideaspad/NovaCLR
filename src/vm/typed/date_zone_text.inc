// The portable serialized form uses invariant date and time separators.
// Nested rules are accepted only for recurring public adjustment rules.
const FixedZones::Zone& FixedZones::zone_at(uint64_t id) const {
    if (!id || id > zones_.size()) throw StorageError{3, "invalid time zone handle"};
    return zones_[static_cast<size_t>(id - 1)];
}
uint32_t FixedZones::zone_display(uint32_t id) const {
    if (!zone_at(id).display) unsupported();
    return zone_at(id).display;
}
uint32_t FixedZones::zone_hash(uint32_t id, StringPool& strings) const {
    return ordinal_string_hash(strings.text(zone_at(id).id), true);
}
bool FixedZones::zone_equals(uint32_t first, uint32_t other, StringPool& strings) const {
    if (!first || !other) return first == other;
    const auto& a = zone_at(first);
    const auto& b = zone_at(other);
    return same_rules(a, b) && !compare_char_text(strings.text(a.id), strings.text(b.id), true);
}

void FixedZones::write_rules(std::u16string& text, const Zone& zone) const {
    if (!zone.rules) return;
    const auto number = [&](int64_t value) {
        const auto s = std::to_string(value);
        text.append(s.begin(), s.end()).push_back(u';');
    };
    const auto write_date = [&](uint64_t bits) {
        const auto d = parts(bits & date_tick_mask);
        append_digits(text, d.month, 2);
        text.push_back(u':');
        append_digits(text, d.day_number, 2);
        text.push_back(u':');
        append_digits(text, d.year, 4);
        text.push_back(u';');
    };
    const auto write_transition = [&](const Transition& t) {
        text.push_back(u'[');
        number(t.fixed ? 1 : 0);
        const unsigned seconds = static_cast<unsigned>(t.time / second);
        append_digits(text, seconds / 3600, 2);
        text.push_back(u':');
        append_digits(text, seconds / 60 % 60, 2);
        text.push_back(u':');
        append_digits(text, seconds % 60, 2);
        if (t.time % second) {
            text.push_back(u'.');
            append_digits(text, static_cast<unsigned>(t.time % second / 10000), 3);
            while (text.back() == u'0') text.pop_back();
        }
        text.push_back(u';');
        number(t.month);
        number(t.fixed ? t.date : t.week);
        if (!t.fixed) number(t.weekday);
        text.append(u"];");
    };
    for (const auto handle : array(zone.rules)) {
        if (text.size() >= 1048576) throw StorageError{7, "zone text storage exhausted"};
        const auto& r = rule(handle);
        text.push_back(u'[');
        write_date(r.start);
        write_date(r.end);
        number(r.daylight);
        write_transition(transition(r.enter));
        write_transition(transition(r.leave));
        if (r.standard) {
            if (r.standard % zone_minute) unsupported();
            number(r.standard / zone_minute);
        }
        text.push_back(u']');
    }
}

uint32_t FixedZones::read_rules(View& source, int32_t minutes) {
    std::vector<uint32_t> handles;
    const auto expect = [&](char16_t c) {
        if (source.empty() || source.front() != c) invalid_zone_text();
        source.remove_prefix(1);
    };
    const auto number = [&]() { return zone_field_minutes(zone_field(source)); };
    const auto read_date = [&]() {
        uint64_t ticks = 0;
        if (!exact_date(zone_field(source), u"MM:dd:yyyy", false, ticks, Kind::DateTime)) invalid_zone_text();
        return ticks;
    };
    const auto read_transition = [&]() {
        expect(u'[');
        const int fixed = number();
        const auto text = zone_field(source);
        uint64_t ticks = 0;
        if ((fixed != 1 && fixed != 0) || text.size() < 8 || text.size() > 12 ||
            !parse_clock(text, ticks)) invalid_zone_text();
        const int month = number();
        const int index = number();
        const int weekday = fixed ? 0 : number();
        if (month < 1 || month > 12 || index < 1 || index > (fixed ? 31 : 5) ||
            weekday < 0 || weekday > 6) invalid_zone_text();
        expect(u']');
        expect(u';');
        if (transitions_.size() >= 65536) throw StorageError{7, "zone transition storage exhausted"};
        transitions_.push_back({ticks, month, fixed ? 1 : index, fixed ? index : 1, weekday, fixed == 1});
        return static_cast<uint32_t>(transitions_.size());
    };
    while (!source.empty() && source.front() == u'[') {
        expect(u'[');
        const auto first = read_date();
        const auto finish = read_date();
        const auto delta = number();
        const auto enter = read_transition();
        const auto leave = read_transition();
        const auto base = !source.empty() && source.front() != u']' ? number() : 0;
        expect(u']');
        const auto total = minutes + delta + base;
        if (total < -840 || total > 840 || first > finish || transition(enter) == transition(leave) ||
            (!handles.empty() && rule(handles.back()).end >= first)) invalid_zone_text();
        if (rules_.size() >= 65536) throw StorageError{7, "zone rule storage exhausted"};
        rules_.push_back({first, finish, enter, leave, delta, base * zone_minute});
        handles.push_back(static_cast<uint32_t>(rules_.size()));
    }
    if (handles.empty()) return 0;
    const auto result = new_array(static_cast<int32_t>(handles.size()));
    arrays_.back().swap(handles);
    return result;
}
