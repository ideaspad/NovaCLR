// The timestamp counter and the civil clock are independent. Wall-clock
// adjustments must never affect elapsed times measured by TimeProvider.
namespace {
Number local_offset(OffsetValues& offsets, uint64_t ticks);

uint64_t provider_counter(bool frequency) {
#if defined(_WIN32)
    LARGE_INTEGER value{};
    const auto ok = frequency ? QueryPerformanceFrequency(&value) : QueryPerformanceCounter(&value);
    if (!ok || (frequency && value.QuadPart <= 0)) unsupported();
    return static_cast<uint64_t>(value.QuadPart);
#else
    if (frequency) return 1000000000;
    const auto elapsed = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count());
#endif
}

Number provider_value(ZoneOp op, const std::vector<Number>& args, OffsetValues& offsets) {
    switch (op) {
    case ZoneOp::ClockUtc: return offsets.add(utc_now(), 0);
    case ZoneOp::ClockLocal: return local_offset(offsets, utc_now());
    case ZoneOp::Frequency: return {Kind::I64, provider_counter(true)};
    case ZoneOp::Timestamp: return {Kind::I64, provider_counter(false)};
    case ZoneOp::Elapsed: {
        const auto stop = args.size() == 2 ? args[1].bits : provider_counter(false);
        // The subtraction wraps in timestamp units before conversion to
        // double. Clamp a rounded 2^63 before casting back to a signed tick.
        const auto delta = static_cast<int64_t>(stop - args.at(0).bits);
        const double ticks = delta * (10000000.0 / static_cast<double>(provider_counter(true)));
        const auto result = ticks >= 9223372036854775808.0 ? INT64_MAX :
                            ticks <= -9223372036854775808.0 ? INT64_MIN : static_cast<int64_t>(ticks);
        return {Kind::TimeSpan, static_cast<uint64_t>(result)};
    }
    default: throw StorageError{3, "invalid time provider operation"};
    }
}

#if defined(_WIN32)
#if defined(_MSC_VER)
// Win32 exposes enumeration and effective-year queries through Advapi32.
#pragma comment(lib, "advapi32.lib")
#endif
template<size_t N>
std::u16string zone_name(const wchar_t (&value)[N]) {
    std::u16string name;
    for (const auto c : value) {
        if (!c) return name;
        name.push_back(static_cast<char16_t>(c));
    }
    unsupported();
}

bool windows_zone(View id, bool local, DYNAMIC_TIME_ZONE_INFORMATION& info) {
    if (local) {
        if (GetDynamicTimeZoneInformation(&info) == TIME_ZONE_ID_INVALID) unsupported();
        return true;
    }
    for (DWORD index = 0; index < 4096; ++index) {
        const auto error = EnumDynamicTimeZoneInformation(index, &info);
        if (error == ERROR_NO_MORE_ITEMS) return false;
        if (error != ERROR_SUCCESS) unsupported();
        if (!compare_char_text(id, zone_name(info.TimeZoneKeyName), true)) return true;
    }
    throw StorageError{7, "system time zone limit exceeded"};
}
#endif
}  // namespace

uint32_t FixedZones::store_zone(Zone zone) {
    if (zones_.size() >= 65536) throw StorageError{7, "time zone storage exhausted"};
    zones_.push_back(zone);
    return static_cast<uint32_t>(zones_.size());
}

uint32_t FixedZones::resolve_zone(uint32_t id, bool required, StringPool& strings) {
    if (!id) throw DateArgumentError{"System.ArgumentNullException", u"id"};
    const auto name = strings.text(id);
    if (!compare_char_text(name, u"UTC", true)) {
        if (!utc_id_) utc_id_ = store_zone({strings.create(u"UTC"), 0, 0, 0, 0});
        return utc_id_;
    }
    if (!name.empty() && name.size() <= 255 && name.find(char16_t{0}) == View::npos) {
        const auto result = system_zone(name, false, strings);
        if (result) return result;
    }
    if (required) throw StorageError{6, "System.TimeZoneNotFoundException"};
    return 0;
}

uint32_t FixedZones::system_zone(View id, bool local, StringPool& strings) {
#if defined(_WIN32)
    if (local && local_id_) return local_id_;
    if (!local) {
        for (const auto item : system_ids_)
            if (!compare_char_text(id, strings.text(zone_at(item).id), true)) return item;
    }
    DYNAMIC_TIME_ZONE_INFORMATION info{};
    if (!windows_zone(id, local, info)) {
        // Win32 enumerates Windows keys only. IANA aliases may also resolve
        // in .NET via ICU, so a failed Windows enumeration cannot reject them.
        if (id.find(u'/') != View::npos) unsupported();
        return 0;
    }
    const auto key = zone_name(info.TimeZoneKeyName);
    const auto base = -static_cast<int64_t>(info.Bias);
    if (key.empty() || base < -840 || base > 840) unsupported();
    Zone zone{strings.create(key), 0, strings.create(zone_name(info.StandardName)),
              strings.create(zone_name(info.DaylightName)), static_cast<int32_t>(base)};
    const auto add_transition = [&](const SYSTEMTIME& field) {
        const bool fixed = field.wYear != 0;
        if (!field.wMonth || field.wMonth > 12 || !field.wDay || field.wDay > (fixed ? 31 : 5) ||
            field.wHour > 23 || field.wMinute > 59 || field.wSecond > 59 || field.wMilliseconds > 999 ||
            (!fixed && field.wDayOfWeek > 6)) unsupported();
        const uint64_t time = (field.wHour * 3600 + field.wMinute * 60 + field.wSecond) * second +
                              field.wMilliseconds * 10000;
        if (transitions_.size() >= 65536) throw StorageError{7, "zone transition storage exhausted"};
        transitions_.push_back({time, field.wMonth, fixed ? 1 : field.wDay, fixed ? field.wDay : 1,
                                fixed ? 0 : field.wDayOfWeek, fixed});
        return static_cast<uint32_t>(transitions_.size());
    };
    std::vector<uint32_t> ids;
    const auto add_year = [&](const auto& data, int first, int final) {
        const auto standard = -static_cast<int64_t>(data.Bias);
        const auto daylight = data.StandardDate.wMonth ? -static_cast<int64_t>(data.DaylightBias) : 0;
        if (!daylight && standard == base) return;
        if (standard < -840 || standard > 840 || standard + daylight < -840 || standard + daylight > 840)
            unsupported();
        // A change in standard offset without a DST season has distinct
        // midnight markers at 00:00:00.000 and 00:00:00.001 on January 1.
        SYSTEMTIME marker{};
        marker.wYear = marker.wMonth = marker.wDay = 1;
        const auto enter = add_transition(daylight ? data.DaylightDate : marker);
        marker.wMilliseconds = 1;
        const auto leave = add_transition(daylight ? data.StandardDate : marker);
        if (rules_.size() >= 65536) throw StorageError{7, "zone rule storage exhausted"};
        rules_.push_back({midnight(first, 1, 1), midnight(final, 12, 31), enter, leave,
                          static_cast<int32_t>(daylight), (standard - base) * zone_minute});
        ids.push_back(static_cast<uint32_t>(rules_.size()));
    };
    if (!local || !info.DynamicDaylightTimeDisabled) {
        DWORD first = 0, final = 0;
        const auto error = GetDynamicTimeZoneInformationEffectiveYears(&info, &first, &final);
        if (error != ERROR_SUCCESS && error != ERROR_FILE_NOT_FOUND) unsupported();
        if (error == ERROR_FILE_NOT_FOUND || first == final) {
            add_year(info, 1, 9999);
        } else {
            if (!first || first > final || final > 9999 || final - first > 1024) unsupported();
            // Windows carries the oldest rule backwards and newest forwards.
            for (DWORD year = first; year <= final; ++year) {
                TIME_ZONE_INFORMATION data{};
                if (!GetTimeZoneInformationForYear(static_cast<USHORT>(year), &info, &data)) unsupported();
                add_year(data, year == first ? 1 : static_cast<int>(year),
                         year == final ? 9999 : static_cast<int>(year));
            }
        }
    }
    if (!ids.empty()) {
        zone.rules = new_array(static_cast<int32_t>(ids.size()));
        arrays_.back() = std::move(ids);
    }
    const auto result = store_zone(zone);
    if (local) local_id_ = result;
    else system_ids_.push_back(result);
    return result;
#else
    (void)id;
    (void)local;
    (void)strings;
    unsupported();
#endif
}
