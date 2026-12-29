// These rules operate on DateTime's zero-based Gregorian day count.
namespace hebrew_calendar {
constexpr int first_year = 5343;
constexpr int last_year = 5999;

// The 19-year cycle has 235 months. Month 7 is Adar II in a leap year.
constexpr bool leap(int year) { return (7 * year + 1) % 19 < 7; }
constexpr int months_before(int year) { return (235 * year - 234) / 19; }

// A mean lunation is 29 days and 13753 parts, with 1080 parts per hour.
// The epoch phase already incorporates the noon postponement. The weekday
// test excludes Sunday, Wednesday and Friday as starts of Tishri.
constexpr int molad(int year) {
    const int months = months_before(year);
    const int n = 29 * months + (12084 + 13753 * months) / 25920;
    return n + (3 * (n + 1) % 7 < 3 ? 1 : 0);
}
constexpr int start(int year) {
    const int n = molad(year);
    // Prevent years of 356 or 382 days by moving the appropriate boundary.
    const int delay = molad(year + 1) - n == 356 ? 2 : n - molad(year - 1) == 382 ? 1 : 0;
    return n + delay - 1373428;
}
constexpr int length(int year) { return start(year + 1) - start(year); }
constexpr int month_length(int year, int month) {
    if (month == 2) return length(year) % 10 == 5 ? 30 : 29;
    if (month == 3) return length(year) % 10 == 3 ? 29 : 30;
    if (leap(year) && month == 6) return 30;
    if (leap(year) && month > 6) --month;
    return month % 2 ? 30 : 29;
}

void shift(int& year, int& month, int count, bool by_year) {
    if (by_year) {
        if (count < first_year - year || count > last_year - year)
            throw DateArgumentError{"System.ArgumentOutOfRangeException", u"years"};
        year += count;
        month = std::min(month, leap(year) ? 13 : 12);
        return;
    }
    const auto index = static_cast<int64_t>(months_before(year)) + month - 1 + count;
    if (index < months_before(first_year) || index >= months_before(last_year + 1))
        throw DateArgumentError{"System.ArgumentOutOfRangeException", u"months"};
    const int original_year = year;
    year = first_year;
    int upper = last_year + 1;
    while (upper - year > 1) {
        const int mid = (year + upper) / 2;
        if (months_before(mid) <= index) year = mid;
        else upper = mid;
    }
    month = static_cast<int>(index) - months_before(year) + 1;
    // .NET 10.0.14 counts backwards from the previous year. An exact
    // multiple of complete intervening years leaves its month index zero.
    if (year + 1 < original_year && month == (leap(year) ? 13 : 12))
        throw DateArgumentError{"System.ArgumentOutOfRangeException", u"months"};
}
}  // namespace hebrew_calendar

namespace japanese_calendar {
// Snapshot from JapaneseCalendar.GetEra on the Windows x64 .NET 10.0.14
// reference host. Scan from MinSupportedDateTime to 2026-12-31 and record
// each change of era. Dates beyond that scan continue the last known era.
// Refresh this data and the boundary tests when the reference host changes.
struct Era { int year, month, date; };
constexpr Era starts[] = {
    {1868, 9, 8}, {1912, 7, 30}, {1926, 12, 25}, {1989, 1, 8}, {2019, 5, 1}
};
constexpr int count = static_cast<int>(std::size(starts));
constexpr int max_year = 10000 - starts[count - 1].year;
int era(uint64_t ticks) {
    for (int i = count - 1; i >= 0; --i) {
        const auto& item = starts[i];
        if (ticks >= midnight(item.year, item.month, item.date)) return i + 1;
    }
    throw DateArgumentError{"System.ArgumentOutOfRangeException", u"time"};
}
int gregorian_year(int year, int id) {
    if (!id) id = count;
    if (id < 1 || id > count) throw DateArgumentError{"System.ArgumentOutOfRangeException", u"era"};
    const int offset = starts[id - 1].year - 1;
    // The default compatibility mode accepts era years spilling into later
    // eras. Each transition year contributes to both overlapping year ranges.
    if (year < 1 || year > 9999 - offset + count - id)
        throw DateArgumentError{"System.ArgumentOutOfRangeException", u"year"};
    return year + offset;
}
}  // namespace japanese_calendar
