// Arithmetic calendars share the public Gregorian tick range. Their local
// year labels, epochs and leap rules remain distinct from DateTime.Kind.
namespace {
#include "vm/typed/calendar_era.inc"
#include "vm/typed/calendar_annual.inc"

struct CalendarRules {
    uint32_t system;
    int adjustment;
    static constexpr auto range = "System.ArgumentOutOfRangeException";
    bool annual() const { return calendars::annual(system); }
    annual_calendar::Schedule schedule() const { return annual_calendar::schedule(system); }

    int bias() const {
        switch (system) {
        case calendars::Korean: return 2333;
        case calendars::Thai: return 543;
        case calendars::Taiwan: return -1911;
        default: return 0;
        }
    }
    int first_year() const {
        if (annual()) return schedule().first_year;
        if (system == calendars::Hebrew) return hebrew_calendar::first_year;
        return std::max(1, 1 + bias());
    }
    int last_year() const {
        if (system == calendars::Persian) return annual_calendar::persian_final_year;
        if (annual()) return schedule().last_year;
        if (system == calendars::Hebrew) return hebrew_calendar::last_year;
        if (system == calendars::Japanese) return japanese_calendar::max_year;
        return system == calendars::Hijri ? 9666 : 9999 + bias();
    }
    int eras() const {
        return system == calendars::Japanese || system == calendars::JapaneseLunar ? japanese_calendar::count : 1;
    }
    int era_of(uint64_t ticks) const {
        if (system == calendars::Japanese || system == calendars::JapaneseLunar) {
            const int id = japanese_calendar::era(ticks);
            if (system == calendars::JapaneseLunar && id < 3) throw DateArgumentError{range, u"time"};
            return id;
        }
        if (system == calendars::TaiwanLunar) {
            if (ticks < midnight(1912, 1, 1)) throw DateArgumentError{range, u"time"};
        } else if (system != calendars::Hebrew && (ticks < minimum() || ticks > maximum())) {
            throw DateArgumentError{range, u"time"};
        }
        return 1;
    }
    int display_year(uint64_t ticks) const {
        const int year = split(ticks).year;
        if (system == calendars::TaiwanLunar) return year - 1911;
        if (system == calendars::JapaneseLunar) {
            auto id = era_of(ticks);
            // An era can begin before lunar New Year. Use the last era
            // whose opening Gregorian year has a positive lunar label.
            while (id > 1 && year < japanese_calendar::starts[id - 1].year) --id;
            return year - japanese_calendar::starts[id - 1].year + 1;
        }
        return year;
    }
    int input_year(int year, int era) const {
        if (system == calendars::Japanese) return japanese_calendar::gregorian_year(year, era);
        if (system == calendars::JapaneseLunar) {
            if (era && era < 3) throw DateArgumentError{range, u"era"};
            year = japanese_calendar::gregorian_year(year, era);
        } else if (era < 0 || era > 1) throw DateArgumentError{range, u"era"};
        if (system == calendars::TaiwanLunar) {
            if (year <= 0 || year > last_year() - 1911) throw DateArgumentError{range, u"year"};
            year += 1911;
        }
        check_year(year);
        return year;
    }
    uint64_t minimum() const {
        if (system == calendars::Persian) return static_cast<uint64_t>(annual_calendar::persian_epoch) * day;
        if (annual()) return static_cast<uint64_t>(schedule()[first_year()].first_day) * day;
        if (system == calendars::Hebrew) return midnight(1583, 1, 1);
        if (system == calendars::Japanese) {
            const auto& first = japanese_calendar::starts[0];
            return midnight(first.year, first.month, first.date);
        }
        if (system == calendars::Taiwan) return midnight(1912, 1, 1);
        if (system == calendars::Hijri) return midnight(622, 7, 18);
        return 0;
    }
    uint64_t maximum() const {
        if (annual()) return schedule().maximum();
        if (system == calendars::Hebrew) return static_cast<uint64_t>(start(last_year() + 1)) * day - 1;
        return last;
    }
    uint32_t year_window() const {
        if (system == calendars::Persian) return 1429;
        if (annual()) return schedule().window;
        if (system == calendars::Taiwan || system == calendars::Japanese) return 99;
        if (system == calendars::Hebrew) return 5810;
        if (system == calendars::Hijri) return 1451;
        return static_cast<uint32_t>(2049 + bias());
    }
    void check_year(int year) const {
        if (year < first_year() || year > last_year()) throw DateArgumentError{range, u"year"};
    }
    bool leap(int year) const {
        if (system == calendars::Persian) return annual_calendar::persian_leap(year);
        if (system == calendars::UmAlQura) return schedule()[year].days() == 355;
        if (calendars::lunisolar(system)) return schedule()[year].leap_month != 0;
        if (system == calendars::Hebrew) return hebrew_calendar::leap(year);
        if (system == calendars::Japanese && year > 9999) year -= 400;
        if (system == calendars::Julian) return year % 4 == 0;
        if (system == calendars::Hijri) return (11 * year + 14) % 30 < 11;
        return month_days(year - bias(), 2) == 29;
    }
    int length(int year) const {
        if (system == calendars::Persian && year == last_year())
            return static_cast<int>(last / day) + 1 - annual_calendar::persian_start(year);
        if (annual()) return schedule()[year].days();
        if (system == calendars::Hebrew) return hebrew_calendar::length(year);
        return (system == calendars::Hijri ? 354 : 365) + (leap(year) ? 1 : 0);
    }
    int leap_month(int year) const {
        if (annual()) return schedule()[year].leap_month;
        return system == calendars::Hebrew && leap(year) ? 7 : 0;
    }
    int months(int year) const {
        if (system == calendars::Persian && year == last_year()) return annual_calendar::persian_final_month;
        return leap_month(year) ? 13 : 12;
    }
    int month_length(int year, int month) const {
        if (annual()) return schedule()[year].month_length(month);
        if (month < 1 || month > months(year) || (system == calendars::Hijri && year == 9666 && month > 4))
            throw DateArgumentError{range, u"month"};
        if (system == calendars::Hebrew) return hebrew_calendar::month_length(year, month);
        if (system == calendars::Persian) {
            if (year == last_year() && month == annual_calendar::persian_final_month)
                return annual_calendar::persian_final_day;
            return month <= 6 ? 31 : month == 12 && !leap(year) ? 29 : 30;
        }
        if (system == calendars::Japanese && year > 9999) year -= 400;
        if (system == calendars::Hijri) return month % 2 || (month == 12 && leap(year)) ? 30 : 29;
        if (month == 2 && system == calendars::Julian) return leap(year) ? 29 : 28;
        return month_days(year - bias(), month);
    }
    int start(int year) const {
        if (system == calendars::Persian) return annual_calendar::persian_start(year);
        if (annual()) return schedule()[year].first_day;
        if (system == calendars::Hebrew) return hebrew_calendar::start(year);
        if (system == calendars::Julian) {
            // Gregorian day zero is the third day of Julian year one.
            return 365 * (year - 1) + (year - 1) / 4 - 2;
        }
        if (system == calendars::Hijri) {
            // A 30-year cycle has 11 intercalary days. A positive adjustment
            // advances the displayed date and moves its absolute start back.
            return days_before(622) + 198 + (year - 1) * 354 + (11 * year + 3) / 30 - adjustment;
        }
        return days_before(year - bias());
    }

    Parts split(uint64_t ticks) const {
        if (ticks < minimum() || ticks > maximum()) throw DateArgumentError{range, u"time"};
        if (annual()) return schedule().split(ticks);
        if (system != calendars::Hijri && system != calendars::Julian &&
            system != calendars::Hebrew && system != calendars::Persian) {
            auto result = parts(ticks);
            if (system == calendars::Japanese)
                result.year -= japanese_calendar::starts[japanese_calendar::era(ticks) - 1].year - 1;
            result.year += bias();
            return result;
        }
        const auto date_number = static_cast<int>(ticks / day);
        int year = first_year();
        int limit = last_year() + 1;
        // Negative Hijri adjustments can move the first represented days
        // into the previous arithmetic year.
        if (system == calendars::Hijri && date_number < start(1)) {
            if (date_number == start(1) - 1) throw DateArgumentError{range, u"year"};
            year = 0;
        } else {
            while (limit - year > 1) {
                const auto mid = year + (limit - year) / 2;
                if (start(mid) <= date_number) year = mid;
                else limit = mid;
            }
        }
        const int ordinal = date_number - start(year) + 1;
        int remaining = ordinal;
        int month = 1;
        while (remaining > month_length(year, month)) {
            remaining -= month_length(year, month);
            ++month;
        }
        return {year, month, remaining, ordinal};
    }

    int number(int year, int month, int d) const {
        if (system == calendars::Japanese) {
            if (year > 9999) out_of_range();
        } else check_year(year);
        const int count = month_length(year, month);
        if (d < 1 || d > count) {
            if (system == calendars::Julian || system == calendars::Hijri || system == calendars::Hebrew ||
                system == calendars::Persian || annual())
                throw DateArgumentError{range, u"day"};
            out_of_range();
        }
        int value = start(year) + d - 1;
        for (int i = 1; i < month; ++i) value += month_length(year, i);
        return value;
    }

    void project(std::vector<Number>& input, int era = 0) const {
        const int year = input_year(static_cast<int32_t>(input.at(0).bits), era);
        const int month = static_cast<int32_t>(input.at(1).bits);
        const int d = static_cast<int32_t>(input.at(2).bits);
        // The Gregorian-based helper validates the entire translated date.
        // GetDaysInMonth still reports the individual parameter.
        if ((bias() || system == calendars::Japanese) && (month < 1 || month > 12)) out_of_range();
        const auto count = number(year, month, d);
        if (count < 0) out_of_range();
        if (count > static_cast<int>(last / day)) throw DateArgumentError{range, u"ticks"};
        if ((system == calendars::Hebrew || system == calendars::Japanese) &&
            static_cast<uint64_t>(count) * day < minimum()) throw DateArgumentError{range, u"time"};
        const auto fields = parts(static_cast<uint64_t>(count) * day);
        input[0].bits = static_cast<uint32_t>(fields.year);
        input[1].bits = static_cast<uint32_t>(fields.month);
        input[2].bits = static_cast<uint32_t>(fields.day_number);
    }

    Number hebrew_shift(uint64_t ticks, int count, bool by_year) const {
        if (!by_year && (ticks < minimum() || ticks > maximum())) throw DateArgumentError{range, u"months"};
        auto fields = split(ticks);
        hebrew_calendar::shift(fields.year, fields.month, count, by_year);
        const int d = std::min(fields.day_number, month_length(fields.year, fields.month));
        const int target = number(fields.year, fields.month, d);
        const auto result = static_cast<uint64_t>(target) * day + ticks % day;
        if (result < minimum() || result > maximum())
            throw DateArgumentError{range, by_year ? u"time" : u"months"};
        return {Kind::DateTime, result};
    }

    Number annual_shift(uint64_t ticks, int count, bool by_year) const {
        auto fields = split(ticks);
        schedule().shift(fields, count, by_year);
        const auto count_days = number(fields.year, fields.month, fields.day_number);
        // EastAsianLunisolarCalendar rebuilds the time to millisecond precision.
        const auto fraction = ticks % day - (calendars::lunisolar(system) ? ticks % 10000 : 0);
        const auto result = static_cast<uint64_t>(count_days) * day + fraction;
        if (result < minimum() || result > maximum()) throw StorageError{6, "System.ArgumentException"};
        return {Kind::DateTime, result};
    }

    Number add_months(uint64_t ticks, int count) const {
        if (system == calendars::Hebrew) return hebrew_shift(ticks, count, false);
        if (count < -120000 || count > 120000) throw DateArgumentError{range, u"months"};
        if (annual()) return annual_shift(ticks, count, false);
        if (system != calendars::Julian && system != calendars::Hijri && system != calendars::Persian) {
            if (ticks < minimum()) throw DateArgumentError{range, u"time"};
            const auto result = vb_add(VbUnit::Month, count, ticks);
            if (result.bits < minimum()) throw StorageError{6, "System.ArgumentException"};
            return result;
        }
        const auto fields = split(ticks);
        const int index = (fields.year - 1) * 12 + fields.month - 1 + count;
        if (index < 0 || index >= last_year() * 12) {
            if (system == calendars::Julian) throw StorageError{6, "System.ArgumentException"};
            throw DateArgumentError{range, u"year"};
        }
        const int year = index / 12 + 1;
        const int month = index % 12 + 1;
        // .NET JulianCalendar clamps the destination using Gregorian month lengths,
        // then converts the adjusted fields using the Julian epoch and leap cycle.
        const int length = system == calendars::Julian ? month_days(year, month) : month_length(year, month);
        const int d = std::min(fields.day_number, length);
        const int target = number(year, month, d);
        const auto result = static_cast<uint64_t>(target) * day + ticks % day;
        if (result > last || result < minimum()) throw StorageError{6, "System.ArgumentException"};
        return {Kind::DateTime, result};
    }

    int week(uint64_t ticks, int first, int rule) const {
        if (ticks < minimum()) throw DateArgumentError{range, u"time"};
        if (system != calendars::Hijri && system != calendars::Julian && system != calendars::Hebrew &&
            system != calendars::Persian && !annual())
            return vb_week(ticks, first, rule == 1 ? 3 : rule == 2 ? 2 : 1);
        const auto fields = split(ticks);
        const int required = rule == 1 ? 7 : rule == 2 ? 4 : 1;
        const auto origin = [&](int base) {
            const int shift = ((base + 1 - first) % 7 + 7) % 7;
            return 7 - shift < required ? 7 - shift : -shift;
        };
        const int base = start(fields.year);
        const int offset = origin(base);
        if (fields.ordinal > offset) return 1 + (fields.ordinal - 1 - offset) / 7;
        // Calendar compares the full timestamp with the first supported
        // midnight before recursing to the previous year's last day.
        if ((annual() || system == calendars::Persian || system == calendars::Hijri) &&
            fields.year == first_year() && ticks % day && static_cast<uint64_t>(base) * day == minimum())
            throw DateArgumentError{range, u"time"};
        if (annual() && fields.year > first_year()) return week(static_cast<uint64_t>(base) * day - 1, first, rule);
        const int previous = annual() ? schedule().previous_days :
            fields.year > 1 ? length(fields.year - 1) : system == calendars::Hijri ? 354 : 365;
        return 1 + (previous - 1 - origin(base - previous)) / 7;
    }
};
}  // namespace

int32_t CalendarValues::first_era(uint64_t id) const {
    if (!id || id > values_.size()) throw StorageError{3, "invalid calendar handle"};
    return values_[static_cast<size_t>(id - 1)].system == calendars::JapaneseLunar ? 3 : 1;
}

void CalendarValues::project_constructor(const Call& call, std::vector<Number>& input) const {
    const auto& parameters = call.signature.parameters;
    for (size_t i = 0; i < parameters.size(); ++i) {
        if (parameters[i].kind != Kind::CalendarReference) continue;
        const auto handle = input.at(i).bits;
        if (!handle) throw DateArgumentError{"System.ArgumentNullException", u"calendar"};
        if (handle > values_.size()) throw StorageError{3, "invalid calendar handle"};
        const auto& state = values_[static_cast<size_t>(handle - 1)];
        if (state.system != calendars::Gregorian) CalendarRules{state.system, state.adjustment}.project(input);
        return;
    }
}
