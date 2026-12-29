namespace annual_calendar {
// A civil day is assigned by consecutive year starts. Month lengths remain
// independent because certain historical Korean schedules are discontinuous.
struct AnnualRule {
    int first_day;
    uint16_t long_months;
    uint8_t leap_month;

    int months() const { return leap_month == 0 ? 12 : 13; }
    int month_length(int month) const {
        if (month < 1 || month > months()) throw DateArgumentError{"System.ArgumentOutOfRangeException", u"month"};
        return (long_months & (1u << (month - 1))) ? 30 : 29;
    }
    int days() const {
        int result = months() * 29;
        for (unsigned mask = long_months; mask; mask &= mask - 1) ++result;
        return result;
    }
};

#include "vm/typed/calendar_years.inc"

// A reference Persian year is defined astronomically. Each set bit
// intercalates one day in Esfand. Prefix counts avoid walking every year
// from the epoch for each conversion.
constexpr int intercalations(uint32_t mask) {
    int count = 0;
    for (; mask; mask &= mask - 1) ++count;
    return count;
}
constexpr auto persian_prefix() {
    std::array<int, std::size(persian_intercalations) + 1> counts{};
    for (size_t i = 0; i < std::size(persian_intercalations); ++i)
        counts[i + 1] = counts[i] + intercalations(persian_intercalations[i]);
    return counts;
}
constexpr auto persian_counts = persian_prefix();
constexpr int persian_start(int year) {
    const int previous = year - 1;
    const uint32_t mask = (uint32_t{1} << (previous % 32)) - 1;
    const int leap_days = persian_counts[previous / 32] +
        intercalations(persian_intercalations[previous / 32] & mask);
    return persian_epoch + previous * 365 + leap_days;
}
constexpr bool persian_leap(int year) {
    return year < persian_final_year && persian_start(year + 1) - persian_start(year) == 366;
}
static_assert(persian_start(persian_final_year) + 6 * 31 + (persian_final_month - 7) * 30 +
              persian_final_day == static_cast<int>(last / day) + 1);

struct Schedule {
    const AnnualRule* rules;
    int first_year, last_year;
    int previous_days;
    uint32_t window;

    const AnnualRule& operator[](int year) const {
        if (year < first_year || year > last_year)
            throw DateArgumentError{"System.ArgumentOutOfRangeException", u"year"};
        return rules[year - first_year];
    }

    uint64_t maximum() const {
        const auto& final_year = (*this)[last_year];
        return static_cast<uint64_t>(final_year.first_day + final_year.days()) * day - 1;
    }

    Parts split(uint64_t ticks) const {
        const int absolute = static_cast<int>(ticks / day);
        int year = first_year;
        int upper = last_year + 1;
        while (upper - year > 1) {
            const int mid = (year + upper) / 2;
            if ((*this)[mid].first_day > absolute) upper = mid;
            else year = mid;
        }
        const auto& row = (*this)[year];
        const int ordinal = absolute - row.first_day + 1;
        int residual = ordinal;
        int month = 1;
        // When a declared year ends before the next year starts, .NET
        // reports the extra dates as a trailing month on the preceding year.
        while (month <= row.months()) {
            const int days = row.month_length(month);
            if (residual <= days) break;
            residual -= days;
            ++month;
        }
        return {year, month, residual, ordinal};
    }

    void shift(Parts& value, int count, bool by_year) const {
        if (by_year) {
            if (count < first_year - value.year || count > last_year - value.year)
                throw DateArgumentError{"System.ArgumentOutOfRangeException", u"year"};
            value.year += count;
            const auto& row = (*this)[value.year];
            if (value.month == 13 && row.months() == 12) {
                value.month = 12;
                value.day_number = row.month_length(12);
            }
        } else {
            value.month += count;
            // Each step crosses a year boundary and indexing enforces
            // both ends of the finite annual schedule.
            while (value.month <= 0) value.month += (*this)[--value.year].months();
            while (value.month > (*this)[value.year].months()) {
                value.month -= (*this)[value.year].months();
                ++value.year;
            }
        }
        const int days = (*this)[value.year].month_length(value.month);
        value.day_number = std::min(value.day_number, days);
    }
};

template <size_t N>
constexpr Schedule table(const AnnualRule (&rules)[N], int first_year, int previous_days, uint32_t window) {
    return {rules, first_year, first_year + static_cast<int>(N) - 1, previous_days, window};
}

Schedule schedule(uint32_t system) {
    switch (system) {
    case calendars::UmAlQura: return table(um_al_qura, 1318, 355, 1451);
    case calendars::ChineseLunar: return table(chinese, 1901, 384, 2049);
    case calendars::KoreanLunar: return table(korean, 918, 384, 4382);
    case calendars::TaiwanLunar: return table(taiwan, 1912, 384, 99);
    case calendars::JapaneseLunar: return table(japanese, 1960, 354, 99);
    default: throw StorageError{3, "invalid annual calendar"};
    }
}
}  // namespace annual_calendar
