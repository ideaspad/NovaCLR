#ifndef NOVACLR_VM_TYPED_CALENDAR_TYPES_H
#define NOVACLR_VM_TYPED_CALENDAR_TYPES_H

#include <cstdint>
#include <string_view>

namespace novaclr::vm::typed::calendars {

// Projected calendar identity. Calendar accepts every instance and
// EastAsianLunisolarCalendar accepts its four concrete subclasses.
enum System : uint32_t {
    Base, Gregorian, Julian, Korean, Taiwan, Thai, Hijri, Hebrew, Japanese,
    EastAsian, UmAlQura, ChineseLunar, KoreanLunar, TaiwanLunar, JapaneseLunar, Persian, Count
};
constexpr bool lunisolar(uint32_t id) { return id >= ChineseLunar && id <= JapaneseLunar; }
constexpr uint32_t algorithm_owner(uint32_t id) { return lunisolar(id) ? EastAsian : id; }
constexpr bool annual(uint32_t id) { return id == UmAlQura || lunisolar(id); }
inline constexpr std::string_view names[] = {
    "Calendar", "GregorianCalendar", "JulianCalendar", "KoreanCalendar",
    "TaiwanCalendar", "ThaiBuddhistCalendar", "HijriCalendar", "HebrewCalendar", "JapaneseCalendar",
    "EastAsianLunisolarCalendar", "UmAlQuraCalendar", "ChineseLunisolarCalendar",
    "KoreanLunisolarCalendar", "TaiwanLunisolarCalendar", "JapaneseLunisolarCalendar", "PersianCalendar"
};
static_assert(sizeof(names) / sizeof(names[0]) == Count);

inline uint32_t identity(std::string_view type) {
    constexpr std::string_view prefix = "System.Globalization.";
    if (type.substr(0, prefix.size()) != prefix) return Count;
    type.remove_prefix(prefix.size());
    for (uint32_t i = Base; i < Count; ++i)
        if (type == names[i]) return i;
    return Count;
}

}  // namespace novaclr::vm::typed::calendars
#endif
