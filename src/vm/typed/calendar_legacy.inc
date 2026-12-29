namespace {
enum class LegacyOp : uint32_t {
    Construct = 0,
    Start = 384, End, Delta, Current, StandardName, DaylightName, Changes, Offset, IsDaylight,
    IsDaylightWithChanges, ToUtc, ToLocal
};

bool bind_legacy_zone(const BindingRequest& request, Call& result) {
    const bool daylight = request.runtime_owner("DaylightTime", "System.Globalization");
    if (!daylight && !request.runtime_owner("TimeZone")) return false;
    using L = LegacyOp;
    struct LegacyMethod {
        std::string_view name;
        L op;
        Tag output;
        Tag args[3] = {};
    };
    static constexpr LegacyMethod table[] = {
        {".ctor", L::Construct, Void, {Date, Date, Interval}},
        {"get_Start", L::Start, Date},
        {"get_End", L::End, Date},
        {"get_Delta", L::Delta, Interval},
        {"get_CurrentTimeZone", L::Current, LegacyZoneTag},
        {"get_StandardName", L::StandardName, String},
        {"get_DaylightName", L::DaylightName, String},
        {"GetDaylightChanges", L::Changes, LegacyDaylightTag, {Int}},
        {"GetUtcOffset", L::Offset, Interval, {Date}},
        {"IsDaylightSavingTime", L::IsDaylight, Boolean, {Date}},
        {"IsDaylightSavingTime", L::IsDaylightWithChanges, Boolean, {Date, LegacyDaylightTag}},
        {"ToUniversalTime", L::ToUtc, Date, {Date}},
        {"ToLocalTime", L::ToLocal, Date, {Date}},
    };
    for (const auto& method : table) {
        if (method.name != request.name || daylight != (method.op <= L::Delta)) continue;
        const bool instance = method.op != L::Current && method.op != L::IsDaylightWithChanges;
        uint8_t count = 0;
        while (count < 3 && method.args[count] != End) ++count;
        auto sig = request.shape;
        if (!sig.take({static_cast<uint8_t>(instance ? 0x20 : 0), count}) || !match(sig, method.output)) continue;
        uint8_t i = 0;
        while (i < count && match(sig, method.args[i])) ++i;
        if (i != count || !sig.end()) continue;
        const auto owner = instance ? Type{daylight ? Kind::LegacyDaylight : Kind::LegacyZone} : Type{};
        result = {{stack_type(method.output), {}, instance}, owner, request.token, Builtin::CalendarInstance,
                  static_cast<uint32_t>(method.op)};
        for (i = 0; i < count; ++i) result.signature.parameters.push_back(stack_type(method.args[i]));
        return true;
    }
    return false;
}

constexpr int64_t legacy_minute = 600000000;
constexpr int64_t legacy_last = static_cast<int64_t>(last);
bool legacy_season(int64_t value, int64_t begin, int64_t finish) {
    return begin <= finish ? value >= begin && value < finish : value >= begin || value < finish;
}

#if defined(_WIN32)
// Windows transition days are either absolute or the Nth weekday of a
// month. Week five means the last occurrence, even in a four-week month.
uint64_t legacy_transition(int year, const SYSTEMTIME& pattern) {
    if (pattern.wMonth < 1 || pattern.wMonth > 12 || pattern.wHour > 23 ||
        pattern.wMinute > 59 || pattern.wSecond > 59 || pattern.wMilliseconds > 999) unsupported();
    const int limit = month_days(year, pattern.wMonth);
    int d = pattern.wDay;
    if (!pattern.wYear) {
        if (pattern.wDayOfWeek > 6 || d < 1 || d > 5) unsupported();
        const int first = static_cast<int>((midnight(year, pattern.wMonth, 1) / day + 1) % 7);
        d = 1 + (pattern.wDayOfWeek - first + 7) % 7 + (d - 1) * 7;
        if (d > limit) d -= 7;
    }
    if (d < 1 || d > limit) unsupported();
    const int seconds = pattern.wHour * 3600 + pattern.wMinute * 60 + pattern.wSecond;
    return midnight(year, pattern.wMonth, d) + seconds * second + pattern.wMilliseconds * 10000;
}

template<size_t N>
uint32_t legacy_name(const wchar_t (&value)[N], StringPool& strings) {
    std::u16string text;
    for (const wchar_t c : value) {
        if (!c) return strings.create(text);
        text.push_back(static_cast<char16_t>(c));
    }
    unsupported();
}
#endif
}  // namespace

bool legacy_zone_call(const Call& call) {
    return call.builtin == Builtin::CalendarInstance &&
        (call.owner.kind == Kind::LegacyDaylight ||
         (call.id >= static_cast<uint32_t>(LegacyOp::Start) && call.id <= static_cast<uint32_t>(LegacyOp::ToLocal)));
}

uint32_t LegacyZones::store(Changes value) {
    if (changes_.size() >= 65536) throw StorageError{7, "daylight changes storage exhausted"};
    changes_.push_back(value);
    return static_cast<uint32_t>(changes_.size());
}

const LegacyZones::Changes& LegacyZones::get(uint64_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (id > changes_.size()) throw StorageError{3, "invalid daylight changes handle"};
    return changes_[static_cast<size_t>(id - 1)];
}

bool LegacyZones::Changes::active(uint64_t packed) const {
    if (!delta || (packed >> 62) == 1) return false;
    const auto value = static_cast<int64_t>(packed & date_tick_mask);
    const auto from = static_cast<int64_t>(start & date_tick_mask);
    const auto to = static_cast<int64_t>(end & date_tick_mask);
    if (delta < -from || delta > legacy_last - from)
        throw DateArgumentError{"System.ArgumentOutOfRangeException", u"t"};
    if (!legacy_season(value, from + delta, to)) return false;
    const bool repeated = delta > 0 ? value >= to - delta && value < to : value >= from + delta && value < from;
    return !repeated || (packed >> 62) == 3;
}

bool LegacyZones::Changes::active_utc(uint64_t ticks, int64_t standard, bool& repeated) const {
    if (!delta) return false;
    const auto value = static_cast<int64_t>(ticks);
    const auto from = static_cast<int64_t>(start & date_tick_mask) - standard;
    const auto to = static_cast<int64_t>(end & date_tick_mask) - standard - delta;
    if (!legacy_season(value, from, to)) return false;
    repeated = delta > 0 ? value >= to - delta && value < to : value >= from && value < from - delta;
    return true;
}

void LegacyZones::get_local(StringPool& strings) {
#if defined(_WIN32)
    if (local_.standard_name) return;
    DYNAMIC_TIME_ZONE_INFORMATION info{};
    if (GetDynamicTimeZoneInformation(&info) == TIME_ZONE_ID_INVALID) unsupported();
    const int64_t minutes = -static_cast<int64_t>(info.Bias) - info.StandardBias;
    if (minutes < -840 || minutes > 840) unsupported();
    local_.standard = minutes * legacy_minute;
    local_.standard_name = legacy_name(info.StandardName, strings);
    local_.daylight_name = legacy_name(info.DaylightName, strings);
#else
    (void)strings;
    unsupported();
#endif
}

uint32_t LegacyZones::annual(int year) {
    if (year < 1 || year > 9999) throw DateArgumentError{"System.ArgumentOutOfRangeException", u"year"};
    if (const auto it = annual_cache_.find(year); it != annual_cache_.end()) return it->second;
#if defined(_WIN32)
    DYNAMIC_TIME_ZONE_INFORMATION info{};
    if (GetDynamicTimeZoneInformation(&info) == TIME_ZONE_ID_INVALID) unsupported();
    Changes changes{};
    if (!info.DynamicDaylightTimeDisabled) {
        TIME_ZONE_INFORMATION rules{};
        if (!GetTimeZoneInformationForYear(static_cast<USHORT>(year), &info, &rules)) unsupported();
        if (rules.DaylightDate.wMonth && rules.StandardDate.wMonth && rules.DaylightBias != rules.StandardBias) {
            const auto delta = static_cast<int64_t>(rules.StandardBias) - rules.DaylightBias;
            if (delta < -840 || delta > 840) unsupported();
            changes = {legacy_transition(year, rules.DaylightDate), legacy_transition(year, rules.StandardDate),
                       delta * legacy_minute};
        }
    }
    const auto result = store(changes);
    annual_cache_.emplace(year, result);
    return result;
#else
    unsupported();
#endif
}

Number LegacyZones::invoke(const Call& call, uint64_t receiver, const std::vector<Number>& args, StringPool& strings) {
    using L = LegacyOp;
    const auto op = static_cast<L>(call.id);
    if (op == L::Construct)
        return {Kind::LegacyDaylight, store({args.at(0).bits, args.at(1).bits, static_cast<int64_t>(args.at(2).bits)})};
    if (op == L::IsDaylightWithChanges)
        return {Kind::I32, args.at(1).bits && get(args[1].bits).active(args.at(0).bits)};
    if (op == L::Current) {
        get_local(strings);
        return {Kind::LegacyZone, 1};
    }
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    switch (op) {
    case L::Start: return {Kind::DateTime, get(receiver).start};
    case L::End: return {Kind::DateTime, get(receiver).end};
    case L::Delta: return {Kind::TimeSpan, static_cast<uint64_t>(get(receiver).delta)};
    case L::StandardName: return {Kind::String, local_.standard_name};
    case L::DaylightName: return {Kind::String, local_.daylight_name};
    case L::Changes: return {Kind::LegacyDaylight, annual(static_cast<int32_t>(args.at(0).bits))};
    default: break;
    }
    const auto input = args.at(0).bits;
    const auto ticks = input & date_tick_mask;
    const auto kind = visible_kind(input);
    if ((op == L::ToLocal && kind == 2) || (op == L::ToUtc && kind == 1)) return {Kind::DateTime, input};
    if (op == L::Offset && kind == 1) return {Kind::TimeSpan, 0};
    const auto& changes = get(annual(parts(ticks).year));
    if (op == L::ToLocal) {
        bool repeated = false;
        const auto adjustment = changes.active_utc(ticks, local_.standard, repeated) ? changes.delta : 0;
        const auto wall = std::clamp(static_cast<int64_t>(ticks) + local_.standard + adjustment, int64_t{0}, legacy_last);
        const auto flag = uint64_t{repeated ? 3u : 2u} << 62;
        return {Kind::DateTime, static_cast<uint64_t>(wall) | flag};
    }
    const auto active = changes.active(input);
    if (op == L::IsDaylight) return {Kind::I32, active};
    const auto offset = local_.standard + (active ? changes.delta : 0);
    if (op == L::Offset) return {Kind::TimeSpan, static_cast<uint64_t>(offset)};
    if (op == L::ToUtc) {
        const auto instant = std::clamp(static_cast<int64_t>(ticks) - offset, int64_t{0}, legacy_last);
        return {Kind::DateTime, pack(static_cast<uint64_t>(instant), 1)};
    }
    throw StorageError{3, "invalid legacy time zone operation"};
}
