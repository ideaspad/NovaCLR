// Immutable rules and transitions are shared by identity. Arrays are mutable
// and copied on ingress and egress to keep custom zone definitions immutable.
uint32_t FixedZones::new_array(int32_t count) {
    if (count < 0) throw StorageError{6, "System.OverflowException"};
    if (arrays_.size() >= 65536 || static_cast<uint32_t>(count) > 1048576 - elements_)
        throw StorageError{7, "zone rule array storage exhausted"};
    arrays_.emplace_back(static_cast<size_t>(count));
    elements_ += static_cast<uint32_t>(count);
    return static_cast<uint32_t>(arrays_.size());
}
const std::vector<uint32_t>& FixedZones::array(uint64_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (id > arrays_.size()) throw StorageError{3, "invalid zone rule array"};
    return arrays_[static_cast<size_t>(id - 1)];
}
uint32_t FixedZones::array_length(uint64_t id) const {
    return static_cast<uint32_t>(array(id).size());
}
uint32_t& FixedZones::element(uint64_t id, int32_t index) {
    if (static_cast<uint32_t>(index) >= array_length(id))
        throw StorageError{6, "System.IndexOutOfRangeException"};
    return arrays_[static_cast<size_t>(id - 1)][static_cast<size_t>(index)];
}
uint32_t FixedZones::copy_rules(uint64_t id) {
    const auto result = new_array(id ? static_cast<int32_t>(array_length(id)) : 0);
    if (id) arrays_.back() = array(id);
    return result;
}
const FixedZones::Transition& FixedZones::transition(uint64_t id) const {
    static constexpr Transition empty{};
    if (!id) return empty;
    if (id > transitions_.size()) throw StorageError{3, "invalid zone transition"};
    return transitions_[static_cast<size_t>(id - 1)];
}
const FixedZones::Rule& FixedZones::rule(uint64_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (id > rules_.size()) throw StorageError{3, "invalid zone rule"};
    return rules_[static_cast<size_t>(id - 1)];
}
// A boxed value can survive the execution which allocated its handle.
// Pack the millisecond count and calendar fields rather than the handle.
uint64_t FixedZones::pack_transition(uint64_t id) const {
    const auto& t = transition(id);
    return t.time / 10000 | (static_cast<uint64_t>(t.month) << 32) |
        (static_cast<uint64_t>(t.week) << 36) | (static_cast<uint64_t>(t.date) << 40) |
        (static_cast<uint64_t>(t.weekday) << 48) | (static_cast<uint64_t>(t.fixed) << 56);
}
uint32_t FixedZones::restore_transition(uint64_t bits) {
    if (!bits) return 0;
    if (transitions_.size() >= 65536) throw StorageError{7, "zone transition storage exhausted"};
    transitions_.push_back({(bits & 0xffffffff) * 10000, static_cast<int>((bits >> 32) & 15),
        static_cast<int>((bits >> 36) & 15), static_cast<int>((bits >> 40) & 255),
        static_cast<int>((bits >> 48) & 255), (bits >> 56) != 0});
    return static_cast<uint32_t>(transitions_.size());
}
bool FixedZones::Transition::operator==(const Transition& other) const {
    return time == other.time && month == other.month && fixed == other.fixed &&
           week == other.week && date == other.date && weekday == other.weekday;
}
uint32_t FixedZones::rule_hash(uint64_t id) const {
    const auto ticks = rule(id).start & date_tick_mask;
    return static_cast<uint32_t>(ticks ^ (ticks >> 32));
}
bool FixedZones::same_rule(uint32_t first, uint32_t other) const {
    if (first == other) return true;
    if (!first || !other) return false;
    const auto& a = rule(first);
    const auto& b = rule(other);
    return (a.start & date_tick_mask) == (b.start & date_tick_mask) &&
           (a.end & date_tick_mask) == (b.end & date_tick_mask) &&
           a.daylight == b.daylight && a.standard == b.standard &&
           transition(a.enter) == transition(b.enter) && transition(a.leave) == transition(b.leave);
}
bool FixedZones::same_rules(const Zone& first, const Zone& other) const {
    if (first.minutes != other.minutes || first.disabled != other.disabled) return false;
    if (first.rules == other.rules) return true;
    if (!first.rules || !other.rules) return false;
    const auto& a = array(first.rules);
    const auto& b = array(other.rules);
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
        [&](uint32_t x, uint32_t y) { return same_rule(x, y); });
}

// Select day 1..31 for fixed rules, week 1..4 or the last weekday
// of the month for floating rules. Day 1 of year 1 was a Monday.
int64_t FixedZones::Transition::local_ticks(int year) const {
    if (!month) throw StorageError{6, "System.ArgumentOutOfRangeException"};
    const int length = month_days(year, month);
    int d = std::min(date, length);
    if (!fixed) {
        const int first = static_cast<int>((midnight(year, month, 1) / day + 1) % 7);
        d = 1 + (weekday - first + 7) % 7 + 7 * (week - 1);
        if (d > length) d -= 7;
    }
    return static_cast<int64_t>(midnight(year, month, d) + time);
}
FixedZones::Adjustment FixedZones::adjustment(const Zone& zone, int64_t ticks, bool is_utc) const {
    const auto base = zone.minutes * zone_minute;
    if (!zone.rules) return {base};
    const auto clamp = [](int64_t value) {
        return static_cast<uint64_t>(std::clamp(value, int64_t{0}, static_cast<int64_t>(last)));
    };
    const auto wall = clamp(is_utc ? ticks + base : ticks);
    const auto instant = clamp(is_utc ? ticks : ticks - base);
    const auto rule_date = wall - wall % day;
    const auto& ids = array(zone.rules);
    const auto found = std::lower_bound(ids.begin(), ids.end(), rule_date, [&](uint32_t id, uint64_t d) {
        const auto end = rule(id).end;
        return ((end >> 62) ? instant : d) > (end & date_tick_mask);
    });
    if (found == ids.end()) return {base};
    const auto& r = rule(*found);
    if (((r.start >> 62) ? instant : rule_date) < (r.start & date_tick_mask)) return {base};
    const auto standard = base + r.standard;
    if (!r.daylight) return {standard};
    const int year = parts(wall).year;
    const auto delta = r.daylight * zone_minute;
    const auto start = transition(r.enter).local_ticks(year);
    const auto end = transition(r.leave).local_ticks(year);
    const auto inside = [](int64_t value, int64_t begin, int64_t finish) {
        return begin <= finish ? value >= begin && value < finish : value >= begin || value < finish;
    };
    // UTC instants are unique. Wall clocks use the standard offset in
    // overlaps and gaps, with opposite boundaries when daylight is negative.
    const bool active = is_utc
        ? inside(ticks, start - standard, end - standard - delta)
        : inside(ticks, start + std::max<int64_t>(0, delta), end - std::max<int64_t>(0, delta));
    const auto offset = standard + (active ? delta : 0);
    const auto local = is_utc ? ticks + offset : ticks;
    const bool invalid = delta > 0 ? inside(local, start, start + delta) : inside(local, end, end - delta);
    const bool ambiguous = delta > 0 ? inside(local, end - delta, end) : inside(local, start + delta, start);
    return {offset, active, invalid, ambiguous, standard + (active ? 0 : delta)};
}

Number FixedZones::invoke_rule(const Call& call, uint64_t receiver, const std::vector<Number>& args) {
    using Z = ZoneOp;
    constexpr auto range = "System.ArgumentOutOfRangeException";
    constexpr auto argument = "System.ArgumentException";
    const auto op = static_cast<Z>(call.id);
    const auto id = [&](size_t i) { return static_cast<uint32_t>(args.at(i).bits); };
    const auto integer = [](int value) { return Number{Kind::I32, static_cast<uint32_t>(value)}; };
    if (op == Z::Fixed || op == Z::Floating) {
        const bool fixed = op == Z::Fixed;
        const auto time = args.at(0).bits;
        if (time >= day || time % 10000) throw DateArgumentError{argument, u"timeOfDay"};
        if (id(1) < 1 || id(1) > 12) throw DateArgumentError{range, u"month"};
        if (fixed && (id(2) < 1 || id(2) > 31)) throw DateArgumentError{range, u"day"};
        if (!fixed && (id(2) < 1 || id(2) > 5)) throw DateArgumentError{range, u"week"};
        if (!fixed && id(3) > 6) throw DateArgumentError{range, u"dayOfWeek"};
        if (transitions_.size() >= 65536) throw StorageError{7, "zone transition storage exhausted"};
        transitions_.push_back({time, static_cast<int>(id(1)), fixed ? 1 : static_cast<int>(id(2)),
            fixed ? static_cast<int>(id(2)) : 1, fixed ? 0 : static_cast<int>(id(3)), fixed});
        return {Kind::ZoneTransition, transitions_.size()};
    }
    if (op == Z::NotEqualTransition || op == Z::EqualTransition) {
        if (args.back().kind != Kind::ZoneTransition) return integer(0);
        const auto& left = transition(args.size() == 1 ? receiver : id(0));
        return integer((left == transition(args.back().bits)) == (op == Z::EqualTransition));
    }
    if (op < Z::NewRule) {
        const auto& t = transition(receiver);
        switch (op) {
        case Z::Day: return integer(t.date);
        case Z::DayOfWeek: return integer(t.weekday);
        case Z::Month: return integer(t.month);
        case Z::Week: return integer(t.week);
        case Z::Time: return {Kind::DateTime, t.time};
        case Z::IsFixed: return integer(t.fixed);
        case Z::TransitionHash: return integer(t.month | (t.week << 8));
        default: throw StorageError{3, "invalid zone transition operation"};
        }
    }
    if (op == Z::NewRule) {
        const auto first = args.at(0).bits;
        const auto finish = args.at(1).bits;
        const auto delta = static_cast<int64_t>(args.at(2).bits);
        const auto base = args.size() == 6 ? static_cast<int64_t>(args.at(5).bits) : int64_t{0};
        if ((first >> 62) >= 2) throw DateArgumentError{argument, u"dateStart"};
        if ((finish >> 62) >= 2) throw DateArgumentError{argument, u"dateEnd"};
        if (transition(id(3)) == transition(id(4))) throw DateArgumentError{argument, u"daylightTransitionEnd"};
        if ((first & date_tick_mask) > (finish & date_tick_mask)) throw DateArgumentError{argument, u"dateStart"};
        if (delta < -840 * zone_minute || delta > 840 * zone_minute)
            throw DateArgumentError{range, u"daylightDelta"};
        if (delta % zone_minute) throw DateArgumentError{argument, u"daylightDelta"};
        if (!(first >> 62) && first % day && first != last) throw DateArgumentError{argument, u"dateStart"};
        if (!(finish >> 62) && finish % day && finish != last) throw DateArgumentError{argument, u"dateEnd"};
        if (rules_.size() >= 65536) throw StorageError{7, "zone rule storage exhausted"};
        rules_.push_back({first, finish, id(3), id(4), static_cast<int32_t>(delta / zone_minute), base});
        return {Kind::ZoneRule, rules_.size()};
    }
    const auto& r = rule(receiver);
    switch (op) {
    case Z::Start: return {Kind::DateTime, r.start};
    case Z::Finish: return {Kind::DateTime, r.end};
    case Z::Enter: return {Kind::ZoneTransition, r.enter};
    case Z::Leave: return {Kind::ZoneTransition, r.leave};
    case Z::BaseDelta: return {Kind::TimeSpan, static_cast<uint64_t>(r.standard)};
    case Z::DaylightDelta: return {Kind::TimeSpan, static_cast<uint64_t>(r.daylight * zone_minute)};
    case Z::RuleEqual: return integer(same_rule(static_cast<uint32_t>(receiver), id(0)));
    case Z::RuleHash: return {Kind::I32, rule_hash(receiver)};
    default: throw StorageError{3, "invalid zone rule operation"};
    }
}
