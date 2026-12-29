#ifndef NOVACLR_BCL_NET10_CALENDAR_H
#define NOVACLR_BCL_NET10_CALENDAR_H

#include <cstdint>

namespace novaclr::bcl {

enum class CalendarOp : uint32_t { IsLeapYear = 1, DaysInMonth, GetWeeksInYear };

// The binder supplies one year slot, plus a month slot only for DaysInMonth.
// These static methods use the Gregorian calendar independently of culture,
// time zones and the host clock. Leave the caller's result intact on error.
[[nodiscard]] inline const char* calendar_call(CalendarOp op, const int32_t* args,
                                              int32_t& output) noexcept {
    if (!args) {
        return "System.ArgumentNullException";
    }
    if (op != CalendarOp::IsLeapYear && op != CalendarOp::DaysInMonth && op != CalendarOp::GetWeeksInYear) {
        return "System.NotSupportedException";
    }
    const int32_t year = args[0];
    const int32_t month = op == CalendarOp::DaysInMonth ? args[1] : 1;
    if (month < 1 || month > 12 || year < 1 || year > 9999) {
        return "System.ArgumentOutOfRangeException";
    }
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    if (op == CalendarOp::IsLeapYear) {
        output = leap ? 1 : 0;
    } else if (op == CalendarOp::DaysInMonth) {
        constexpr int32_t lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        output = lengths[month - 1] + (month == 2 && leap ? 1 : 0);
    } else {
        // 0001-01-01 was Monday (0). Each ISO week belongs to the year of
        // its Thursday, so long ISO years are those with 53 Thursdays.
        const int32_t prior = year - 1;
        const int32_t jan1 = (prior + prior / 4 - prior / 100 + prior / 400) % 7;
        output = jan1 == 3 || (jan1 == 2 && leap) ? 53 : 52;
    }
    return nullptr;
}

}  // namespace novaclr::bcl

#endif
