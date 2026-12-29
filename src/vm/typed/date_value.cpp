#include "vm/typed/date_value.h"
#include "vm/typed/calendar_types.h"
#include "vm/typed/component_convert.h"
#include "vm/typed/zone_shape.h"
#include "vm/typed/basic_date.h"

#include "bcl/net10/calendar.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace novaclr::vm::typed {
namespace {

constexpr uint64_t second = 10000000;
constexpr uint64_t day = 86400 * second;
constexpr uint64_t last = 3652059 * day - 1;
constexpr uint64_t utc = uint64_t{1} << 62;
constexpr Type date{Kind::DateTime};

enum class Op : uint32_t {
    // Leave gaps for retired operations to keep existing audit ids stable.
    Construct, KindConstructor, Ticks, KindCode = 4, Year, Month, Day, DayOfYear, DayOfWeek, ToInterval,
    Hour, Minute, Second, Millisecond, Microsecond, Nanosecond, Equal, NotEqual, Compare,
    Less, Greater, LessEqual, GreaterEqual, Hash, Specify,
    Minimum = 32, Maximum, Epoch, ToOle = 41, FromOle, Format, ParseExact, TryParseExact,
    CompareObject, EqualObject, Deconstruct, TypeCode, Binary, FromBinary, File, FileUtc, FromFileUtc,
    IsDst, ToUtc, ToLocal, LongDate, ShortDate, LongTime, ShortTime, Formats, TryFormat, Parse, TryParse,
    // Preserve the audit ids across the retired FromDateTime and ToDateTime slots.
    DayNumber, FromDayNumber, FromInterval = 69, ShiftDays = 71, ShiftTime,
    ShiftHours, ShiftMinutes, Between, ClockDifference,
    IsoWeek, IsoYear, IsoStart, IsoEnd, IsoDate, VbMonthName, VbWeekdayName, VbWeekday, VbDate, VbTime,
    FromFile, UtcNow, Now, Today, VbClock, VbDateString, VbTimeString, VbTimer,
    Offset, TotalOffset, UtcTicks, WallTime, UtcTime, LocalTime, UnixSeconds, UnixMillis,
    FromSeconds, FromMillis, ChangeOffset, EqualExact, Implicit,
    VbDateAdd, VbDatePart, VbDateDiff, VbDateValue, VbTimeValue
};

enum Tag : uint8_t {
    End, Void, Boolean, Int = 8, Long = 10, Date, Interval, DateKind, Weekday,
    Double, String, Provider, Styles, OutDate, Object, Code, OutInt, Char, Formats,
    LegacyZoneTag, LegacyDaylightTag,
    TextSpan, CharTarget, ByteTarget, DayValue, ClockValue, OutDay, OutClock, FirstWeekday, OffsetDate, OutOffset,
    VbInterval, FirstWeek, OutInterval, CalendarRef, CalendarType, WeekRule, DateInfo, ZoneInfo,
    TransitionTag, RuleTag, RuleArrayTag, IntervalArrayTag, OutZone
};
struct MethodShape {
    std::string_view name;
    Op op;
    bool instance;
    Tag output;
    Tag args[10] = {};
};
constexpr MethodShape iso_methods[] = {
    {"GetYear", Op::IsoYear, false, Int, {Date}},
    {"GetYear", Op::IsoYear, false, Int, {DayValue}},
    {"GetWeekOfYear", Op::IsoWeek, false, Int, {Date}},
    {"GetWeekOfYear", Op::IsoWeek, false, Int, {DayValue}},
    {"GetYearStart", Op::IsoStart, false, Date, {Int}},
    {"GetYearEnd", Op::IsoEnd, false, Date, {Int}},
    {"ToDateOnly", Op::IsoDate, false, DayValue, {Int, Int, Weekday}},
    {"ToDateTime", Op::IsoDate, false, Date, {Int, Int, Weekday}}
};

constexpr std::string_view vb_identity =
    "Microsoft.VisualBasic.Core, Version=15.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr MethodShape vb_methods[] = {
    {"DateAdd", Op::VbDateAdd, false, Date, {VbInterval, Double, Date}},
    {"DateAdd", Op::VbDateAdd, false, Date, {String, Double, Object}},
    {"DatePart", Op::VbDatePart, false, Int, {VbInterval, Date, FirstWeekday, FirstWeek}},
    {"DatePart", Op::VbDatePart, false, Int, {String, Object, FirstWeekday, FirstWeek}},
    {"DateDiff", Op::VbDateDiff, false, Long, {VbInterval, Date, Date, FirstWeekday, FirstWeek}},
    {"DateDiff", Op::VbDateDiff, false, Long, {String, Object, Object, FirstWeekday, FirstWeek}},
    {"DateValue", Op::VbDateValue, false, Date, {String}},
    {"TimeValue", Op::VbTimeValue, false, Date, {String}},
    {"get_Now", Op::Now, false, Date},
    {"get_Today", Op::Today, false, Date},
    {"get_TimeOfDay", Op::VbClock, false, Date},
    {"get_Timer", Op::VbTimer, false, Double},
    {"get_DateString", Op::VbDateString, false, String},
    {"get_TimeString", Op::VbTimeString, false, String},
    {"Year", Op::Year, false, Int, {Date}},
    {"Month", Op::Month, false, Int, {Date}},
    {"Day", Op::Day, false, Int, {Date}},
    {"Hour", Op::Hour, false, Int, {Date}},
    {"Minute", Op::Minute, false, Int, {Date}},
    {"Second", Op::Second, false, Int, {Date}},
    {"MonthName", Op::VbMonthName, false, String, {Int, Boolean}},
    {"WeekdayName", Op::VbWeekdayName, false, String, {Int, Boolean, FirstWeekday}},
    {"Weekday", Op::VbWeekday, false, Int, {Date, FirstWeekday}},
    {"DateSerial", Op::VbDate, false, Date, {Int, Int, Int}},
    {"TimeSerial", Op::VbTime, false, Date, {Int, Int, Int}}
};

constexpr MethodShape methods[] = {
    {"get_Now", Op::Now, false, Date},
    {"get_UtcNow", Op::UtcNow, false, Date},
    {"get_Today", Op::Today, false, Date},
    {"FromFileTime", Op::FromFile, false, Date, {Long}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, CalendarRef}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, CalendarRef}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, Int, CalendarRef}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, Int, CalendarRef, DateKind}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, Int, Int, CalendarRef}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, Int, Int, CalendarRef, DateKind}},
    {".ctor", Op::Construct, true, Void, {DayValue, ClockValue}},
    {".ctor", Op::Construct, true, Void, {DayValue, ClockValue, DateKind}},
    {".ctor", Op::Construct, true, Void, {Long}},
    {".ctor", Op::Construct, true, Void, {Long, DateKind}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, DateKind}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, Int}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, Int, DateKind}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, Int, Int}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, Int, Int, DateKind}},
    {"get_Ticks", Op::Ticks, true, Long},
    {"get_Kind", Op::KindCode, true, DateKind},
    {"get_Year", Op::Year, true, Int},
    {"get_Month", Op::Month, true, Int},
    {"get_Day", Op::Day, true, Int},
    {"get_DayOfYear", Op::DayOfYear, true, Int},
    {"get_DayOfWeek", Op::DayOfWeek, true, Weekday},
    {"get_Hour", Op::Hour, true, Int},
    {"get_Minute", Op::Minute, true, Int},
    {"get_Second", Op::Second, true, Int},
    {"get_Millisecond", Op::Millisecond, true, Int},
    {"get_Microsecond", Op::Microsecond, true, Int},
    {"get_Nanosecond", Op::Nanosecond, true, Int},
    {"CompareTo", Op::Compare, true, Int, {Date}},
    {"Equals", Op::Equal, true, Boolean, {Date}},
    {"GetHashCode", Op::Hash, true, Int},
    {"Equals", Op::EqualObject, true, Boolean, {Object}},
    {"GetTypeCode", Op::TypeCode, true, Code},
    {"ToBinary", Op::Binary, true, Long},
    {"FromBinary", Op::FromBinary, false, Date, {Long}},
    {"ToFileTime", Op::File, true, Long},
    {"ToFileTimeUtc", Op::FileUtc, true, Long},
    {"FromFileTimeUtc", Op::FromFileUtc, false, Date, {Long}},
    {"ToUniversalTime", Op::ToUtc, true, Date},
    {"ToLocalTime", Op::ToLocal, true, Date},
    {"IsDaylightSavingTime", Op::IsDst, true, Boolean},
    {"ToLongDateString", Op::LongDate, true, String},
    {"ToShortDateString", Op::ShortDate, true, String},
    {"ToLongTimeString", Op::LongTime, true, String},
    {"ToShortTimeString", Op::ShortTime, true, String},
    {"ToString", Op::Format, true, String},
    {"GetDateTimeFormats", Op::Formats, true, Formats},
    {"GetDateTimeFormats", Op::Formats, true, Formats, {Char}},
    {"GetDateTimeFormats", Op::Formats, true, Formats, {Provider}},
    {"GetDateTimeFormats", Op::Formats, true, Formats, {Char, Provider}},
    {"TryFormat", Op::TryFormat, true, Boolean, {CharTarget, OutInt, TextSpan, Provider}},
    {"TryFormat", Op::TryFormat, true, Boolean, {ByteTarget, OutInt, TextSpan, Provider}},
    {"Parse", Op::Parse, false, Date, {String}},
    {"Parse", Op::Parse, false, Date, {String, Provider}},
    {"Parse", Op::Parse, false, Date, {String, Provider, Styles}},
    {"Parse", Op::Parse, false, Date, {TextSpan, Provider}},
    {"Parse", Op::Parse, false, Date, {TextSpan, Provider, Styles}},
    {"TryParse", Op::TryParse, false, Boolean, {String, OutDate}},
    {"TryParse", Op::TryParse, false, Boolean, {String, Provider, OutDate}},
    {"TryParse", Op::TryParse, false, Boolean, {String, Provider, Styles, OutDate}},
    {"TryParse", Op::TryParse, false, Boolean, {TextSpan, OutDate}},
    {"TryParse", Op::TryParse, false, Boolean, {TextSpan, Provider, OutDate}},
    {"TryParse", Op::TryParse, false, Boolean, {TextSpan, Provider, Styles, OutDate}},
    {"ParseExact", Op::ParseExact, false, Date, {String, Formats, Provider, Styles}},
    {"ParseExact", Op::ParseExact, false, Date, {TextSpan, Formats, Provider, Styles}},
    {"ParseExact", Op::ParseExact, false, Date, {TextSpan, TextSpan, Provider, Styles}},
    {"TryParseExact", Op::TryParseExact, false, Boolean, {String, Formats, Provider, Styles, OutDate}},
    {"TryParseExact", Op::TryParseExact, false, Boolean, {TextSpan, Formats, Provider, Styles, OutDate}},
    {"TryParseExact", Op::TryParseExact, false, Boolean, {TextSpan, TextSpan, Provider, Styles, OutDate}},
    {"Compare", Op::Compare, false, Int, {Date, Date}},
    {"Equals", Op::Equal, false, Boolean, {Date, Date}},
    {"op_Equality", Op::Equal, false, Boolean, {Date, Date}},
    {"op_Inequality", Op::NotEqual, false, Boolean, {Date, Date}},
    {"op_LessThan", Op::Less, false, Boolean, {Date, Date}},
    {"op_GreaterThan", Op::Greater, false, Boolean, {Date, Date}},
    {"op_LessThanOrEqual", Op::LessEqual, false, Boolean, {Date, Date}},
    {"op_GreaterThanOrEqual", Op::GreaterEqual, false, Boolean, {Date, Date}},
    {"SpecifyKind", Op::Specify, false, Date, {Date, DateKind}},
    {"FromOADate", Op::FromOle, false, Date, {Double}},
    {"ToOADate", Op::ToOle, true, Double},
    {"ToString", Op::Format, true, String, {String}},
    {"ToString", Op::Format, true, String, {Provider}},
    {"ToString", Op::Format, true, String, {String, Provider}},
    {"ParseExact", Op::ParseExact, false, Date, {String, String, Provider}},
    {"ParseExact", Op::ParseExact, false, Date, {String, String, Provider, Styles}},
    {"TryParseExact", Op::TryParseExact, false, Boolean, {String, String, Provider, Styles, OutDate}}
};

constexpr MethodShape shared_partial_methods[] = {
    {"Deconstruct", Op::Deconstruct, true, Void, {OutInt, OutInt, OutInt}},
    {"get_MinValue", Op::Minimum, false, Date},
    {"get_MaxValue", Op::Maximum, false, Date},
    {"ParseExact", Op::ParseExact, false, Date, {String, String}},
    {"ParseExact", Op::ParseExact, false, Date, {String, Formats}},
    {"ParseExact", Op::ParseExact, false, Date, {TextSpan, Formats}},
    {"TryParseExact", Op::TryParseExact, false, Boolean, {String, String, OutDate}},
    {"TryParseExact", Op::TryParseExact, false, Boolean, {String, Formats, OutDate}},
    {"TryParseExact", Op::TryParseExact, false, Boolean, {TextSpan, Formats, OutDate}},
    {"TryParseExact", Op::TryParseExact, false, Boolean, {TextSpan, TextSpan, OutDate}}
};

constexpr MethodShape offset_methods[] = {
    {"Deconstruct", Op::Deconstruct, true, Void, {OutDay, OutClock, OutInterval}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, Int, CalendarRef, Interval}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, Int, Int, CalendarRef, Interval}},
    {".ctor", Op::Construct, true, Void, {Long, Interval}},
    {".ctor", Op::Construct, true, Void, {Date}},
    {".ctor", Op::Construct, true, Void, {Date, Interval}},
    {".ctor", Op::Construct, true, Void, {DayValue, ClockValue, Interval}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, Interval}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, Int, Interval}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int, Int, Int, Int, Interval}},
    {"op_Implicit", Op::Implicit, false, OffsetDate, {Date}},
    {"get_DateTime", Op::WallTime, true, Date},
    {"get_UtcDateTime", Op::UtcTime, true, Date},
    {"get_LocalDateTime", Op::LocalTime, true, Date},
    {"get_UtcTicks", Op::UtcTicks, true, Long},
    {"get_Offset", Op::Offset, true, Interval},
    {"get_TotalOffsetMinutes", Op::TotalOffset, true, Int},
    {"ToOffset", Op::ChangeOffset, true, OffsetDate, {Interval}},
    {"EqualsExact", Op::EqualExact, true, Boolean, {OffsetDate}},
    {"FromUnixTimeSeconds", Op::FromSeconds, false, OffsetDate, {Long}},
    {"FromUnixTimeMilliseconds", Op::FromMillis, false, OffsetDate, {Long}},
    {"ToUnixTimeSeconds", Op::UnixSeconds, true, Long},
    {"ToUnixTimeMilliseconds", Op::UnixMillis, true, Long}
};

bool shared_offset_method(Op op) {
    switch (op) {
    case Op::Year: case Op::Month: case Op::Day: case Op::DayOfWeek: case Op::DayOfYear:
    case Op::Hour: case Op::Minute: case Op::Second: case Op::Millisecond: case Op::Microsecond:
    case Op::Nanosecond: case Op::Ticks: case Op::Now: case Op::UtcNow:
    case Op::Compare: case Op::Equal: case Op::NotEqual: case Op::Less: case Op::Greater:
    case Op::LessEqual: case Op::GreaterEqual: case Op::EqualObject: case Op::Hash:
    case Op::File: case Op::FromFile:
    case Op::Parse: case Op::TryParse: case Op::ParseExact: case Op::TryParseExact:
    case Op::ToLocal: case Op::ToUtc: case Op::Format: case Op::TryFormat: return true;
    default: return false;
    }
}

constexpr MethodShape day_methods[] = {
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, CalendarRef}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int}},
    {"get_DayNumber", Op::DayNumber, true, Int},
    {"FromDayNumber", Op::FromDayNumber, false, DayValue, {Int}},
    {"AddDays", Op::ShiftDays, true, DayValue, {Int}}
};

constexpr MethodShape clock_methods[] = {
    {".ctor", Op::Construct, true, Void, {Long}},
    {".ctor", Op::Construct, true, Void, {Int, Int}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int}},
    {".ctor", Op::Construct, true, Void, {Int, Int, Int, Int, Int}},
    {"FromTimeSpan", Op::FromInterval, false, ClockValue, {Interval}},
    {"ToTimeSpan", Op::ToInterval, true, Interval},
    {"IsBetween", Op::Between, true, Boolean, {ClockValue, ClockValue}},
    {"Add", Op::ShiftTime, true, ClockValue, {Interval}},
    {"Add", Op::ShiftTime, true, ClockValue, {Interval, OutInt}},
    {"AddHours", Op::ShiftHours, true, ClockValue, {Double}},
    {"AddHours", Op::ShiftHours, true, ClockValue, {Double, OutInt}},
    {"AddMinutes", Op::ShiftMinutes, true, ClockValue, {Double}},
    {"AddMinutes", Op::ShiftMinutes, true, ClockValue, {Double, OutInt}},
    {"Deconstruct", Op::Deconstruct, true, Void, {OutInt, OutInt}},
    {"Deconstruct", Op::Deconstruct, true, Void, {OutInt, OutInt, OutInt, OutInt}},
    {"Deconstruct", Op::Deconstruct, true, Void, {OutInt, OutInt, OutInt, OutInt, OutInt}},
    {"op_Subtraction", Op::ClockDifference, false, Interval, {ClockValue, ClockValue}}
};

// Only methods with identical metadata apart from the date value itself
// can be shared. In particular DateOnly and TimeOnly omit the three-argument
// ParseExact overload with an IFormatProvider.
bool shared_method(const MethodShape& method, bool clock) {
    switch (method.op) {
    case Op::Compare: case Op::Equal: return method.instance || method.name == "op_Equality";
    case Op::NotEqual: case Op::Greater: case Op::GreaterEqual: case Op::Less: case Op::LessEqual:
    case Op::EqualObject: case Op::Hash: case Op::Format: case Op::TryFormat:
    case Op::Parse: case Op::TryParse: case Op::TryParseExact: return true;
    case Op::ParseExact: return method.args[3] != End;
    case Op::LongDate: case Op::ShortDate: case Op::Year: case Op::Month: case Op::Day:
    case Op::DayOfWeek: case Op::DayOfYear: return !clock;
    case Op::LongTime: case Op::ShortTime: case Op::Ticks: case Op::Hour: case Op::Minute:
    case Op::Second: case Op::Millisecond: case Op::Microsecond: case Op::Nanosecond: return clock;
    default: return false;
    }
}

Type stack_type(Tag tag) {
    switch (tag) {
    case Void: return {};
    case Long: return {Kind::I64};
    case Double: return {Kind::F64};
    case String: return {Kind::String};
    case Provider: return {Kind::InvariantCulture};
    case OutDate: return {Kind::DateTimeAddress};
    case OutOffset: return {Kind::DateTimeOffsetAddress};
    case OutInterval: return {Kind::TimeSpanAddress};
    case DayValue: return {Kind::DateOnly};
    case ClockValue: return {Kind::TimeOnly};
    case OutDay: return {Kind::DateOnlyAddress};
    case OutClock: return {Kind::TimeOnlyAddress};
    case OutInt: return {Kind::ByRef};
    case CalendarRef: return {Kind::CalendarReference};
    case LegacyZoneTag: return {Kind::LegacyZone};
    case LegacyDaylightTag: return {Kind::LegacyDaylight};
    case DateInfo: return {Kind::DateFormatInfo};
    case ZoneInfo: return {Kind::DateZoneInfo};
    case OutZone: return {Kind::DateZoneInfoAddress};
    case TransitionTag: return {Kind::ZoneTransition};
    case RuleTag: return {Kind::ZoneRule};
    case RuleArrayTag: return {Kind::ZoneRuleArray};
    case IntervalArrayTag: return {Kind::TimeSpanArray};
    case Object: return {Kind::Object};
    case TextSpan: return {Kind::ReadOnlyCharSpan};
    case CharTarget: return {Kind::CharSpan};
    case ByteTarget: return {Kind::ByteSpan};
    case Formats: return {Kind::StringArray};
    case Date: return date;
    case OffsetDate: return {Kind::DateTimeOffset};
    case Interval: return {Kind::TimeSpan};
    default: return {Kind::I32};
    }
}

bool match(Shape& shape, Tag tag) {
    switch (tag) {
    case Double: return shape.take({0x0d});
    case OutInt: return shape.take({0x10, 8});
    case CalendarRef: return shape.take({0x12}) && shape.runtime("Calendar", "System.Globalization");
    case LegacyZoneTag: return shape.take({0x12}) && shape.runtime("TimeZone");
    case LegacyDaylightTag: return shape.take({0x12}) && shape.runtime("DaylightTime", "System.Globalization");
    case DateInfo: return shape.take({0x12}) && shape.runtime("DateTimeFormatInfo", "System.Globalization");
    case ZoneInfo: return shape.take({0x12}) && shape.runtime("TimeZoneInfo");
    case OutZone: return shape.take({0x10, 0x12}) && shape.runtime("TimeZoneInfo");
    case IntervalArrayTag: return shape.take({0x1d, 0x11}) && shape.runtime("TimeSpan");
    case CalendarType: return shape.take({0x11}) && shape.runtime("GregorianCalendarTypes", "System.Globalization");
    case WeekRule: return shape.take({0x11}) && shape.runtime("CalendarWeekRule", "System.Globalization");
    case Object: return shape.take({0x1c});
    case Char: return shape.take({3});
    case Code: return shape.take({0x11}) && shape.runtime("TypeCode");
    case Formats: return shape.take({0x1d, 0x0e});
    case TextSpan: case CharTarget: case ByteTarget:
        return shape.take({0x15, 0x11}) &&
               shape.runtime(tag == TextSpan ? "ReadOnlySpan`1" : "Span`1") &&
               shape.take({1, static_cast<uint8_t>(tag == ByteTarget ? 5 : 3)});
    case String: return shape.take({0x0e});
    case Provider: return shape.take({0x12}) && shape.runtime("IFormatProvider");
    case Styles: return shape.take({0x11}) && shape.runtime("DateTimeStyles", "System.Globalization");
    case OutDate: return shape.take({0x10, 0x11}) && shape.runtime("DateTime");
    case OutOffset: return shape.take({0x10, 0x11}) && shape.runtime("DateTimeOffset");
    case OutInterval: return shape.take({0x10, 0x11}) && shape.runtime("TimeSpan");
    case Date: return shape.take({0x11}) && shape.runtime("DateTime");
    case OffsetDate: return shape.take({0x11}) && shape.runtime("DateTimeOffset");
    case DayValue: return shape.take({0x11}) && shape.runtime("DateOnly");
    case ClockValue: return shape.take({0x11}) && shape.runtime("TimeOnly");
    case OutDay: return shape.take({0x10, 0x11}) && shape.runtime("DateOnly");
    case OutClock: return shape.take({0x10, 0x11}) && shape.runtime("TimeOnly");
    case Interval: return shape.take({0x11}) && shape.runtime("TimeSpan");
    case DateKind: return shape.take({0x11}) && shape.runtime("DateTimeKind");
    case Weekday: return shape.take({0x11}) && shape.runtime("DayOfWeek");
    default: return shape.take({static_cast<uint8_t>(tag)});
    }
}

enum class CalendarOp : uint32_t {
    Construct,
    GetType,
    SetType,
    MakeReadonly,
    GetMax = 5,
    SetMax,
    Minimum,
    Maximum,
    Expand = 10,
    AddDays,
    AddWeeks,
    AddYears,
    AddMonths,
    AddHours,
    AddMinutes,
    AddSeconds,
    AddMilliseconds,
    Week,
    Weekday,
    Era,
    Year,
    Month,
    Day,
    Ordinal,
    Months = 30,
    MonthDays,
    YearDays,
    LeapYear,
    LeapDay,
    LeapMonth,
    LeapMonthNumber,
    ToDate,
    Eras,
    GetAdjustment,
    SetAdjustment, SexagenaryYear, CelestialStem, TerrestrialBranch, Clone
};

struct CalendarMethod {
    std::string_view name;
    CalendarOp op;
    Tag output;
    Tag args[8] = {};
};

constexpr CalendarMethod calendar_methods[] = {
    {"GetSexagenaryYear", CalendarOp::SexagenaryYear, Int, {Date}},
    {"GetCelestialStem", CalendarOp::CelestialStem, Int, {Int}},
    {"GetTerrestrialBranch", CalendarOp::TerrestrialBranch, Int, {Int}},
    {".ctor", CalendarOp::Construct, Void},
    {".ctor", CalendarOp::Construct, Void, {CalendarType}},
    {"get_CalendarType", CalendarOp::GetType, CalendarType},
    {"set_CalendarType", CalendarOp::SetType, Void, {CalendarType}},
    {"ReadOnly", CalendarOp::MakeReadonly, CalendarRef, {CalendarRef}},
    {"get_TwoDigitYearMax", CalendarOp::GetMax, Int},
    {"set_TwoDigitYearMax", CalendarOp::SetMax, Void, {Int}},
    {"get_MinSupportedDateTime", CalendarOp::Minimum, Date},
    {"get_MaxSupportedDateTime", CalendarOp::Maximum, Date},
    {"ToFourDigitYear", CalendarOp::Expand, Int, {Int}},
    {"AddDays", CalendarOp::AddDays, Date, {Date, Int}},
    {"AddWeeks", CalendarOp::AddWeeks, Date, {Date, Int}},
    {"AddYears", CalendarOp::AddYears, Date, {Date, Int}},
    {"AddMonths", CalendarOp::AddMonths, Date, {Date, Int}},
    {"AddHours", CalendarOp::AddHours, Date, {Date, Int}},
    {"AddMinutes", CalendarOp::AddMinutes, Date, {Date, Int}},
    {"AddSeconds", CalendarOp::AddSeconds, Date, {Date, Int}},
    {"AddMilliseconds", CalendarOp::AddMilliseconds, Date, {Date, Double}},
    {"GetWeekOfYear", CalendarOp::Week, Int, {Date, WeekRule, Weekday}},
    {"GetDayOfWeek", CalendarOp::Weekday, Weekday, {Date}},
    {"GetEra", CalendarOp::Era, Int, {Date}},
    {"GetYear", CalendarOp::Year, Int, {Date}},
    {"GetMonth", CalendarOp::Month, Int, {Date}},
    {"GetDayOfMonth", CalendarOp::Day, Int, {Date}},
    {"GetDayOfYear", CalendarOp::Ordinal, Int, {Date}},
    {"GetMonthsInYear", CalendarOp::Months, Int, {Int}},
    {"GetMonthsInYear", CalendarOp::Months, Int, {Int, Int}},
    {"GetDaysInMonth", CalendarOp::MonthDays, Int, {Int, Int}},
    {"GetDaysInMonth", CalendarOp::MonthDays, Int, {Int, Int, Int}},
    {"GetDaysInYear", CalendarOp::YearDays, Int, {Int}},
    {"GetDaysInYear", CalendarOp::YearDays, Int, {Int, Int}},
    {"IsLeapYear", CalendarOp::LeapYear, Boolean, {Int}},
    {"IsLeapYear", CalendarOp::LeapYear, Boolean, {Int, Int}},
    {"IsLeapDay", CalendarOp::LeapDay, Boolean, {Int, Int, Int}},
    {"IsLeapDay", CalendarOp::LeapDay, Boolean, {Int, Int, Int, Int}},
    {"IsLeapMonth", CalendarOp::LeapMonth, Boolean, {Int, Int}},
    {"IsLeapMonth", CalendarOp::LeapMonth, Boolean, {Int, Int, Int}},
    {"GetLeapMonth", CalendarOp::LeapMonthNumber, Int, {Int}},
    {"GetLeapMonth", CalendarOp::LeapMonthNumber, Int, {Int, Int}},
    {"ToDateTime", CalendarOp::ToDate, Date, {Int, Int, Int, Int, Int, Int, Int}},
    {"ToDateTime", CalendarOp::ToDate, Date, {Int, Int, Int, Int, Int, Int, Int, Int}},
};

bool bind_calendar(const BindingRequest& request, uint32_t system, Call& result) {
    const Type owner{Kind::CalendarReference, system};
    if (request.name == "Clone" && request.shape.end({0x20, 0, 0x1c})) {
        result = {{{Kind::CalendarReference}, {}, true}, owner, request.token, Builtin::CalendarInstance,
                  static_cast<uint32_t>(CalendarOp::Clone)};
        return true;
    }
    if (request.name == "get_Eras" && request.shape.end({0x20, 0, 0x1d, 8})) {
        result = {{{Kind::Array}, {}, true}, owner, request.token, Builtin::CalendarInstance,
                  static_cast<uint32_t>(CalendarOp::Eras)};
        return true;
    }
    if (system == calendars::Hijri) {
        if (request.name == "get_HijriAdjustment" && request.shape.end({0x20, 0, 8})) {
            result = {{{Kind::I32}, {}, true}, owner, request.token, Builtin::CalendarInstance,
                      static_cast<uint32_t>(CalendarOp::GetAdjustment)};
            return true;
        }
        if (request.name == "set_HijriAdjustment" && request.shape.end({0x20, 1, 1, 8})) {
            result = {{{}, {{Kind::I32}}, true}, owner, request.token, Builtin::CalendarInstance,
                      static_cast<uint32_t>(CalendarOp::SetAdjustment)};
            return true;
        }
    }
    for (const auto& method : calendar_methods) {
        if (request.name != method.name) continue;
        if (method.op == CalendarOp::Construct && (!system || system == calendars::EastAsian)) continue;
        if ((method.op == CalendarOp::SexagenaryYear || method.op == CalendarOp::CelestialStem ||
             method.op == CalendarOp::TerrestrialBranch) && system != calendars::EastAsian &&
            !calendars::lunisolar(system)) continue;
        if ((method.args[0] == CalendarType || method.op == CalendarOp::GetType) &&
            system != calendars::Gregorian) continue;
        const bool instance = method.op != CalendarOp::MakeReadonly;
        uint8_t count = 0;
        while (count < 8 && method.args[count] != End) ++count;
        auto sig = request.shape;
        if (!sig.take({static_cast<uint8_t>(instance ? 0x20 : 0), count}) || !match(sig, method.output)) continue;
        uint8_t i = 0;
        while (i < count && match(sig, method.args[i])) ++i;
        if (i != count || !sig.end()) continue;
        result = {{stack_type(method.output), {}, instance}, instance ? owner : Type{},
                  request.token, Builtin::CalendarInstance, static_cast<uint32_t>(method.op)};
        for (i = 0; i < count; ++i) result.signature.parameters.push_back(stack_type(method.args[i]));
        return true;
    }
    return false;
}

[[noreturn]] void out_of_range() {
    throw StorageError{6, "System.ArgumentOutOfRangeException"};
}

uint64_t visible_kind(uint64_t bits) {
    // The high local flag also encodes the daylight occurrence of a repeated time.
    return std::min<uint64_t>(2, bits >> 62);
}

uint64_t pack(uint64_t ticks, uint64_t kind) {
    if (ticks > last) out_of_range();
    if (kind > 2) throw StorageError{6, "System.ArgumentException"};
    return ticks | (kind << 62);
}

int days_before(int year) {
    const int n = year - 1;
    return n * 365 + n / 4 - n / 100 + n / 400;
}

int month_days(int year, int month) {
    const int32_t args[] = {year, month};
    int32_t count;
    if (bcl::calendar_call(bcl::CalendarOp::DaysInMonth, args, count)) out_of_range();
    return count;
}

uint64_t midnight(int year, int month, int day_number) {
    if (day_number < 1 || day_number > month_days(year, month)) out_of_range();
    int days = days_before(year) + day_number - 1;
    for (int m = 1; m < month; ++m) days += month_days(year, m);
    return static_cast<uint64_t>(days) * day;
}

struct Parts {
    int year;
    int month;
    int day_number;
    int ordinal;
};

Parts parts(uint64_t ticks) {
    const int count = static_cast<int>(ticks / day);
    int year = 1;
    int end = 10000;
    while (end - year > 1) {
        const int mid = (year + end) / 2;
        if (days_before(mid) > count) end = mid;
        else year = mid;
    }
    const int ordinal = count - days_before(year) + 1;
    int remaining = ordinal;
    int month = 1;
    for (;;) {
        const int length = month_days(year, month);
        if (remaining <= length) break;
        remaining -= length;
        ++month;
    }
    return {year, month, remaining, ordinal};
}

// Day zero is Monday. ISO week one is the Monday of the week containing January 4.
int iso_start(int year) {
    const int fourth = days_before(year) + 3;
    return fourth - fourth % 7;
}

int iso_year(int days) {
    const int thursday = days - days % 7 + 3;
    return parts(static_cast<uint64_t>(thursday) * day).year;
}

Number iso_date(Op op, Kind kind, const std::vector<Number>& args) {
    constexpr auto range = "System.ArgumentOutOfRangeException";
    const auto year = static_cast<int32_t>(args[0].bits);
    if (year < 1 || year > 9999) throw DateArgumentError{range, u"year"};
    int days = iso_start(year);
    if (op == Op::IsoEnd) days = iso_start(year + 1) - 1;
    if (op == Op::IsoDate) {
        const auto week = static_cast<int32_t>(args[1].bits);
        const auto weekday = static_cast<int32_t>(args[2].bits);
        if (week < 1 || week > 53) throw DateArgumentError{range, u"week"};
        if (weekday < 0 || weekday > 7) throw DateArgumentError{range, u"dayOfWeek"};
        // Week 53 can roll into the following ISO year. Both 0 and 7 denote Sunday.
        days += (week - 1) * 7 + (weekday + 6) % 7;
    }
    if (days > static_cast<int>(last / day)) throw DateArgumentError{range, u"value"};
    return {kind, static_cast<uint64_t>(days) * day};
}

uint64_t construct(const std::vector<Number>& args, bool has_kind) {
    const size_t count = args.size() - (has_kind ? 1u : 0u);
    const auto kind = has_kind ? args.back().bits : 0;
    if (count == 1) return pack(args.at(0).bits, kind);
    const auto component = [&](size_t index, int limit) {
        if (index >= count) return 0;
        if (args.at(index).bits > static_cast<uint32_t>(limit)) out_of_range();
        return static_cast<int>(args[index].bits);
    };
    const auto date_ticks = midnight(component(0, 9999), component(1, 12), component(2, 31));
    const int seconds = component(3, 23) * 3600 + component(4, 59) * 60 + component(5, 59);
    const int fraction = component(6, 999) * 10000 + component(7, 999) * 10;
    return pack(date_ticks + static_cast<uint64_t>(seconds) * second + static_cast<uint64_t>(fraction), kind);
}

double real_value(uint64_t bits) {
    double value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

Number real_number(double value) {
    uint64_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return {Kind::F64, bits};
}

constexpr int64_t millis_per_day = 86400000;
constexpr int64_t ole_epoch = 693593 * millis_per_day; // 1899-12-30

Number from_ole(double value) {
    if (!(value > -657435.0 && value < 2958466.0)) throw StorageError{6, "System.ArgumentException"};
    auto millis = static_cast<int64_t>(value * millis_per_day + (value >= 0 ? 0.5 : -0.5));
    // OLE Automation uses the absolute fractional part as the time of day.
    if (millis < 0) millis -= (millis % millis_per_day) * 2;
    millis += ole_epoch;
    if (millis < 0 || millis >= 3652059 * millis_per_day) throw StorageError{6, "System.ArgumentException"};
    return {Kind::DateTime, static_cast<uint64_t>(millis) * 10000};
}

Number to_ole(uint64_t ticks) {
    if (ticks < day) return real_number(static_cast<double>(ticks / 10000) / millis_per_day);
    if (ticks < midnight(100, 1, 1)) throw StorageError{6, "System.OverflowException"};
    auto millis = (static_cast<int64_t>(ticks) - ole_epoch * 10000) / 10000;
    if (millis < 0 && millis % millis_per_day != 0) {
        millis -= (millis_per_day + millis % millis_per_day) * 2;
    }
    return real_number(static_cast<double>(millis) / millis_per_day);
}

using View = std::u16string_view;

[[noreturn]] void unsupported() {
    throw StorageError{5, "unsupported DateTime format, culture or time zone"};
}

[[noreturn]] void invalid_format() {
    throw StorageError{6, "System.FormatException"};
}

uint64_t utc_now() {
    using Tick = std::chrono::duration<int64_t, std::ratio<1, 10000000>>;
    const auto elapsed = std::chrono::system_clock::now().time_since_epoch();
    const auto count = std::chrono::duration_cast<Tick>(elapsed).count();
    return midnight(1970, 1, 1) + static_cast<uint64_t>(count);
}

// Convert whole seconds with the platform time zone rules. The native
// calendar conversions do not transport the low seven fractional digits.
uint64_t local_ticks(uint64_t ticks) {
#if defined(_WIN32)
    const auto date_parts = parts(ticks);
    SYSTEMTIME source{};
    source.wYear = static_cast<WORD>(date_parts.year);
    source.wMonth = static_cast<WORD>(date_parts.month);
    source.wDay = static_cast<WORD>(date_parts.day_number);
    source.wHour = static_cast<WORD>(ticks / second / 3600 % 24);
    source.wMinute = static_cast<WORD>(ticks / second / 60 % 60);
    source.wSecond = static_cast<WORD>(ticks / second % 60);
    SYSTEMTIME local{};
    if (!SystemTimeToTzSpecificLocalTimeEx(nullptr, &source, &local)) unsupported();
    if (local.wYear > 9999) return last;
    if (local.wYear < 1) return 0;
    const auto start = midnight(local.wYear, local.wMonth, local.wDay);
    const auto seconds = local.wHour * 3600 + local.wMinute * 60 + local.wSecond;
#elif defined(__unix__) || defined(__APPLE__) || defined(__EMSCRIPTEN__)
    const auto elapsed = static_cast<int64_t>(ticks / second) - static_cast<int64_t>(midnight(1970, 1, 1) / second);
    const auto value = static_cast<std::time_t>(elapsed);
    std::tm local{};
    if (static_cast<int64_t>(value) != elapsed || !localtime_r(&value, &local)) unsupported();
    if (local.tm_year + 1900 > 9999) return last;
    if (local.tm_year + 1900 < 1) return 0;
    const auto start = midnight(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
    const auto seconds = local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec;
#else
    (void)ticks;
    unsupported();
#endif
#if defined(_WIN32) || defined(__unix__) || defined(__APPLE__) || defined(__EMSCRIPTEN__)
    return start + static_cast<uint64_t>(seconds) * second + ticks % second;
#endif
}

View text_of(StringPool& strings, Number value) {
    return value.bits ? View(strings.text(static_cast<uint32_t>(value.bits))) : View{};
}

// The runtime's current culture and the only projected provider are invariant.
View pattern(View spec, bool parsing) {
    if (spec == u"o" || spec == u"O") return u"yyyy-MM-ddTHH:mm:ss.fffffffK";
    if (spec == u"s") return u"yyyy-MM-ddTHH:mm:ss";
    if (!parsing && spec == u"u") return u"yyyy-MM-dd HH:mm:ss'Z'";
    if (!parsing && (spec == u"R" || spec == u"r")) return u"ddd, dd MMM yyyy HH:mm:ss' GMT'";
    if (!parsing) {
        if (spec == u"D") return u"dddd, dd MMMM yyyy";
        if (spec == u"F" || spec == u"U") return u"dddd, dd MMMM yyyy HH:mm:ss";
        if (spec == u"f") return u"dddd, dd MMMM yyyy HH:mm";
        if (spec == u"m" || spec == u"M") return u"MMMM dd";
        if (spec == u"y" || spec == u"Y") return u"yyyy MMMM";
    }
    if (spec.size() > 256) unsupported();
    if (spec.empty() && !parsing) spec = u"G";
    if (spec == u"G") return u"MM/dd/yyyy HH:mm:ss";
    if (spec == u"g") return u"MM/dd/yyyy HH:mm";
    if (spec == u"d") return u"MM/dd/yyyy";
    if (!parsing && spec == u"T") return u"HH:mm:ss";
    if (!parsing && spec == u"t") return u"HH:mm";
    if (spec.size() == 1) {
        if (View(u"DfFMmRrtTuUYy").find(spec.front()) != View::npos) unsupported();
        return {};
    }
    return spec;
}

struct DateToken {
    char16_t unit;
    size_t width;
    View literal;
};

DateToken next_token(View& spec, bool parsing = false) {
    if (spec.front() == u'%') {
        spec.remove_prefix(1);
        if (spec.empty() || spec.front() == u'%') invalid_format();
        auto single = spec.substr(0, 1);
        spec.remove_prefix(1);
        return next_token(single, parsing);
    }
    const auto c = spec.front();
    spec.remove_prefix(1);
    if (c == u'\'' || c == u'"') {
        const auto end = spec.find(c);
        if (end == View::npos) invalid_format();
        const auto literal = spec.substr(0, end);
        if (literal.find(u'\\') != View::npos) unsupported();
        spec.remove_prefix(end + 1);
        return {0, 0, literal};
    }
    if (c == u'\\') {
        if (spec.empty()) invalid_format();
        const auto literal = spec.substr(0, 1);
        spec.remove_prefix(1);
        return {0, 0, literal};
    }
    if (View(u"yMdHhmsfFtKz").find(c) == View::npos) {
        if (View(u"gz").find(c) != View::npos) unsupported();
        return {c, 0, {}};
    }
    size_t width = 1;
    while (!spec.empty() && spec.front() == c) {
        spec.remove_prefix(1);
        ++width;
    }
    if ((c == u'f' || c == u'F') && width > 7) invalid_format();
    if (!parsing && c != u'K') return {c, width, {}};
    switch (c) {
    case u'y': if (width != 4) unsupported(); break;
    case u'K': if (width != 1) unsupported(); break;
    case u'z': if (width > 3) unsupported(); break;
    case u'M': case u'd': if (width < 2 || width > 4) unsupported(); break;
    case u'h': case u'H': if (width > 2) unsupported(); break;
    case u'f': break;
    default: if (width != 2) unsupported(); break;
    }
    return {c, width, {}};
}

void append_digits(std::u16string& out, unsigned value, size_t width) {
    const auto start = out.size();
    out.resize(start + width);
    while (width) {
        out[start + --width] = static_cast<char16_t>(u'0' + value % 10);
        value /= 10;
    }
}

constexpr View month_names[] = {u"January", u"February", u"March", u"April", u"May", u"June",
                                u"July", u"August", u"September", u"October", u"November", u"December"};
constexpr View day_names[] = {u"Sunday", u"Monday", u"Tuesday", u"Wednesday", u"Thursday", u"Friday", u"Saturday"};

int vb_first_day(uint64_t value) {
    if (value > 7) throw StorageError{6, "System.ArgumentException"};
    // Invariant culture starts the week on Sunday, as does FirstDayOfWeek.Sunday.
    return value ? static_cast<int>(value) - 1 : 0;
}

Number vb_name(Op op, const std::vector<Number>& args, StringPool& strings) {
    const auto n = args[0].bits;
    const bool month = op == Op::VbMonthName;
    if (!n || n > (month ? 12u : 7u)) throw StorageError{6, "System.ArgumentException"};
    const View name = month ? month_names[n - 1] : day_names[(n - 1 + vb_first_day(args[2].bits)) % 7];
    return {Kind::String, strings.create(args[1].bits ? name.substr(0, 3) : name)};
}

Number vb_serial(Op op, const std::vector<Number>& args) {
    int64_t a = static_cast<int32_t>(args[0].bits);
    const int64_t b = static_cast<int32_t>(args[1].bits);
    const int64_t c = static_cast<int32_t>(args[2].bits);
    if (op == Op::VbTime) {
        const auto checked = [](int64_t value) {
            if (value < INT32_MIN || value > INT32_MAX) throw StorageError{6, "System.OverflowException"};
            return value;
        };
        // VB checks the two products independently, before the signed sum.
        const auto base = checked(checked(a * 3600) + checked(b * 60));
        auto seconds = checked(base + c);
        if (seconds < 0) seconds += 86400;
        if (seconds < 0) throw DateArgumentError{"System.ArgumentOutOfRangeException", u"ticks"};
        return {Kind::DateTime, static_cast<uint64_t>(seconds) * second};
    }
    // Relative negative years depend on the current local year, not a fixed epoch.
    if (a < 0) unsupported();
    if (a < 100) a += a < 50 ? 2000 : 1900;
    const auto index = (a - 1) * 12 + b - 1;
    if (a > 9999 || index < 0 || index >= 9999 * 12) throw StorageError{6, "System.ArgumentException"};
    const auto start = midnight(static_cast<int>(index / 12 + 1), static_cast<int>(index % 12 + 1), 1);
    const auto days = static_cast<int64_t>(start / day) + c - 1;
    if (days < 0 || days > static_cast<int64_t>(last / day)) throw StorageError{6, "System.ArgumentException"};
    return {Kind::DateTime, static_cast<uint64_t>(days) * day};
}

template<size_t N>
int consume_name(View& input, const View (&names)[N], bool short_name) {
    const auto fold = [](char16_t c) { return c >= u'A' && c <= u'Z' ? c + 32 : static_cast<int>(c); };
    for (size_t i = 0; i < N; ++i) {
        const auto name = short_name ? names[i].substr(0, 3) : names[i];
        if (name.size() > input.size()) continue;
        size_t n = 0;
        while (n < name.size() && fold(input[n]) == fold(name[n])) ++n;
        if (n == name.size()) {
            input.remove_prefix(n);
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::u16string render(uint64_t ticks, uint64_t kind, View format, int offset = 0) {
    if (format == u"U" && kind != 1) unsupported();
    auto spec = pattern(format, false);
    if (spec.empty()) invalid_format();
    const auto date_parts = parts(ticks);
    std::u16string out;
    while (!spec.empty()) {
        const auto token = next_token(spec);
        if (!token.width) {
            if (token.unit) out.push_back(token.unit);
            else out.append(token.literal);
            continue;
        }
        if ((token.unit == u'z' || token.unit == u'K') && kind == 3) {
            const auto minutes = static_cast<unsigned>(std::abs(offset));
            out.push_back(offset < 0 ? u'-' : u'+');
            append_digits(out, minutes / 60, token.unit == u'z' && token.width == 1 && minutes < 600 ? 1 : 2);
            if (token.unit == u'K' || token.width >= 3) {
                out.push_back(u':');
                append_digits(out, minutes % 60, 2);
            }
        } else if (token.unit == u'K') {
            if (kind == 2) unsupported();
            if (kind == 1) out.push_back(u'Z');
        } else if (token.unit == u'M' && token.width >= 3) {
            const auto name = month_names[date_parts.month - 1];
            out.append(token.width == 3 ? name.substr(0, 3) : name);
        } else if (token.unit == u'd' && token.width >= 3) {
            const auto name = day_names[(ticks / day + 1) % 7];
            out.append(token.width == 3 ? name.substr(0, 3) : name);
        } else if (token.unit == u't') {
            out.push_back(ticks % day < day / 2 ? u'A' : u'P');
            if (token.width > 1) out.push_back(u'M');
        } else {
            unsigned n;
            switch (token.unit) {
            case u'y':
                n = static_cast<unsigned>(date_parts.year);
                if (token.width <= 2) n %= 100;
                break;
            case u'M': n = date_parts.month; break;
            case u'd': n = date_parts.day_number; break;
            case u'H': n = static_cast<unsigned>(ticks / (3600 * second) % 24); break;
            case u'h': n = static_cast<unsigned>(ticks / (3600 * second) % 12); if (!n) n = 12; break;
            case u'm': n = static_cast<unsigned>(ticks / (60 * second) % 60); break;
            case u's': n = static_cast<unsigned>(ticks / second % 60); break;
            case u'F': case u'f':
                n = static_cast<unsigned>(ticks % second);
                for (auto i = token.width; i < 7; ++i) n /= 10;
                break;
            default: unsupported();
            }
            auto width = token.width;
            if (token.unit == u'F') {
                while (width && n % 10 == 0) {
                    --width;
                    n /= 10;
                }
                if (!width && !out.empty() && out.back() == u'.') out.pop_back();
            } else if (token.unit != u'f') {
                if (token.unit != u'y' && width > 2) width = 2;
                if (width == 1 && n > 9) width = 2;
                if (width == 3 && n > 999) width = 4;
            }
            append_digits(out, n, width);
        }
    }
    return out;
}

// Offsets are minutes east of UTC. Distinguish an absent zone from an explicit
// zero, since the former may need the local time zone when parsing succeeds.
constexpr int32_t absent_zone = INT32_MIN;
enum class ZoneSyntax { Custom, Numeric, Roundtrip };

bool read_zone(View& input, size_t width, int32_t& zone, ZoneSyntax syntax) {
    if (input.empty() || (input.front() != u'-' && input.front() != u'+')) return false;
    const int sign = input.front() == u'-' ? -1 : 1;
    input.remove_prefix(1);
    const auto digit = [&]() { return !input.empty() && input.front() >= u'0' && input.front() <= u'9'; };
    const auto next = [&]() {
        const int value = input.front() - u'0';
        input.remove_prefix(1);
        return value;
    };
    if (!digit()) return false;
    int hours = next();
    if (digit()) hours = hours * 10 + next();
    else if (width == 2) return false;
    int minutes = 0;
    const bool colon = !input.empty() && input.front() == u':';
    // The invariant, unstyled O fast path requires a colon and normalizes
    // the two components as a duration. Custom formats validate minutes.
    if (syntax == ZoneSyntax::Roundtrip && !colon) return false;
    if (width == 3 || (width == 0 && (digit() || colon))) {
        if (colon) input.remove_prefix(1);
        if (!digit()) return false;
        minutes = next() * 10;
        if (!digit()) return false;
        minutes += next();
    }
    if ((minutes >= 60 && syntax != ZoneSyntax::Roundtrip) || hours * 60 + minutes > 840) return false;
    zone = sign * (hours * 60 + minutes);
    return true;
}

bool exact_date(View input, View spec, bool roundtrip, uint64_t& result, Kind type = Kind::DateTime,
                int32_t* zone = nullptr, ZoneSyntax syntax = ZoneSyntax::Custom) {
    if (spec.empty()) return false;
    constexpr View fields = u"yMdHmsfK";
    int weekday = -1;
    bool seen[8]{};
    int value[8]{};
    while (!spec.empty()) {
        const auto token = next_token(spec, true);
        if (!token.width) {
            if (token.unit) {
                if (input.empty() || input.front() != token.unit) return false;
                input.remove_prefix(1);
            } else {
                if (input.substr(0, token.literal.size()) != token.literal) return false;
                input.remove_prefix(token.literal.size());
            }
            continue;
        }
        if (token.unit == u'd' && token.width >= 3) {
            if (weekday >= 0) unsupported();
            weekday = consume_name(input, day_names, token.width == 3);
            if (weekday < 0) return false;
            continue;
        }
        if (zone && (token.unit == u'K' || token.unit == u'z')) {
            if (*zone != absent_zone) return false;
            if (token.unit == u'z') {
                if (!read_zone(input, token.width, *zone, syntax)) return false;
            } else if (!input.empty() && (input.front() == u'Z' ||
                       (syntax == ZoneSyntax::Numeric && input.front() == u'z'))) {
                input.remove_prefix(1);
                *zone = 0;
            } else if (!input.empty() && (input.front() == u'+' || input.front() == u'-')) {
                if (!read_zone(input, syntax == ZoneSyntax::Numeric ? 0 : 3, *zone, syntax)) return false;
            }
            continue;
        }
        const auto i = fields.find(token.unit);
        if (i == View::npos || seen[i]) unsupported();
        seen[i] = true;
        if (token.unit == u'K') {
            if (!input.empty() && input.front() == u'Z') {
                if (!roundtrip) unsupported();
                value[i] = 1;
                input.remove_prefix(1);
            } else if (!input.empty() && (input.front() == u'+' || input.front() == u'-')) {
                unsupported();
            }
            continue;
        }
        if (token.unit == u'M' && token.width >= 3) {
            value[i] = consume_name(input, month_names, token.width == 3) + 1;
            if (!value[i]) return false;
            continue;
        }
        if (token.unit == u'H' && token.width != 2) unsupported();
        if (input.size() < token.width) return false;
        for (size_t j = 0; j < token.width; ++j) {
            const auto c = input[j];
            if (c < u'0' || c > u'9') return false;
            value[i] = value[i] * 10 + c - u'0';
        }
        input.remove_prefix(token.width);
        if (token.unit == u'f') {
            for (auto j = token.width; j < 7; ++j) value[i] *= 10;
        }
    }
    if (type == Kind::TimeOnly) {
        if (!input.empty() || seen[0] || seen[1] || seen[2] || seen[7] ||
            value[3] > 23 || value[4] > 59 || value[5] > 59) return false;
        result = static_cast<uint64_t>(value[3] * 3600 + value[4] * 60 + value[5]) * second + value[6];
        return true;
    }
    if (type == Kind::DateOnly && (seen[3] || seen[4] || seen[5] || seen[6])) return false;
    // Missing dates would depend on the host clock.
    if (!seen[0] || !seen[1] || !seen[2]) unsupported();
    const int y = value[0], m = value[1], d = value[2];
    if (!input.empty() || !y || !m || m > 12 || !d || d > month_days(y, m) ||
        value[3] > 23 || value[4] > 59 || value[5] > 59) return false;
    const int elapsed = value[3] * 3600 + value[4] * 60 + value[5];
    const auto start = midnight(y, m, d);
    if (weekday >= 0 && static_cast<int>((start / day + 1) % 7) != weekday) return false;
    result = pack(start + elapsed * second + value[6], value[7]);
    return true;
}

Number clock_value(uint64_t ticks) {
    if (ticks >= day) throw DateArgumentError{"System.ArgumentOutOfRangeException", u"ticks"};
    return {Kind::TimeOnly, ticks};
}

Number new_clock(const std::vector<Number>& args) {
    if (args.size() == 1) return clock_value(args[0].bits);
    const auto component = [&](size_t index, uint64_t max) -> uint64_t {
        if (index >= args.size()) return 0;
        if (args[index].bits > max) {
            if (index >= 3) throw DateArgumentError{"System.ArgumentOutOfRangeException",
                                                   index == 3 ? u"millisecond" : u"microsecond"};
            out_of_range();
        }
        return args[index].bits;
    };
    const auto seconds = component(0, 23) * 3600 + component(1, 59) * 60 + component(2, 59);
    return clock_value(seconds * second + component(3, 999) * 10000 + component(4, 999) * 10);
}

int64_t clock_delta(Op op, Number value) {
    int64_t delta;
    if (op == Op::ShiftTime) {
        std::memcpy(&delta, &value.bits, sizeof(delta));
        return delta;
    }
    const double amount = real_value(value.bits) * (op == Op::ShiftHours ? 36000000000.0 : 600000000.0);
    // .NET 10's unchecked double-to-long conversion saturates at the limits.
    if (std::isnan(amount)) return 0;
    if (amount >= 0x1p63) return INT64_MAX;
    if (amount <= -0x1p63) return INT64_MIN;
    return static_cast<int64_t>(amount);
}

Number shift_clock(uint64_t ticks, int64_t delta, Number& wrapped) {
    constexpr auto period = static_cast<int64_t>(day);
    // Reduce before adding so even TimeSpan.MinValue and MaxValue fit.
    auto days = delta / period;
    auto within = static_cast<int64_t>(ticks) + delta % period;
    if (within < 0) {
        within += period;
        --days;
    } else if (within >= period) {
        within -= period;
        ++days;
    }
    wrapped = {Kind::I32, static_cast<uint32_t>(days)};
    return clock_value(static_cast<uint64_t>(within));
}

Number all_formats(uint64_t ticks, uint64_t kind, const std::vector<Number>& args, StringPool& strings) {
    static constexpr View short_dates[] = {u"MM/dd/yyyy", u"yyyy-MM-dd"};
    static constexpr View short_times[] = {u"HH:mm", u"hh:mm tt", u"H:mm", u"h:mm tt"};
    std::vector<uint32_t> ids;
    const auto emit = [&](View spec) { ids.push_back(strings.create(render(ticks, kind, spec))); };
    const auto append = [&](char16_t c) {
        if (c == u't') {
            for (const auto time : short_times) emit(time);
        } else if (c == u'f') {
            for (const auto time : short_times) emit(std::u16string(u"dddd, dd MMMM yyyy ").append(time));
        } else if (c == u'd' || c == u'g' || c == u'G') {
            for (const auto form : short_dates) {
                if (c == u'd') emit(form);
                else if (c == u'G') emit(std::u16string(form).append(u" HH:mm:ss"));
                else for (const auto time : short_times) emit(std::u16string(form).append(u" ").append(time));
            }
        } else {
            emit(View(&c, 1));
        }
    };
    if (!args.empty() && args.front().kind == Kind::I32) append(static_cast<char16_t>(args[0].bits));
    else for (const auto c : View(u"dDfFgGmMoOrRstTuUyY")) append(c);
    const auto id = strings.new_array(static_cast<int32_t>(ids.size()));
    for (size_t i = 0; i < ids.size(); ++i) strings.set_element(id, static_cast<int32_t>(i), ids[i]);
    return {Kind::StringArray, id};
}

View partial_pattern(Kind type, View format) {
    const bool clock = type == Kind::TimeOnly;
    if (format.empty()) return clock ? u"t" : u"d";
    if (!clock && format == u"D") return u"dddd, dd MMMM yyyy";
    if (format == u"o" || format == u"O") return clock ? u"HH:mm:ss.fffffff" : u"yyyy-MM-dd";
    if (format == u"r" || format == u"R") return clock ? u"HH:mm:ss" : u"ddd, dd MMM yyyy";
    if (format.size() == 1) {
        if ((clock ? View(u"tT") : View(u"dDmMyY")).find(format.front()) == View::npos) invalid_format();
    } else {
        View tokens = format;
        if (tokens.size() > 256) unsupported();
        while (!tokens.empty()) {
            const auto token = next_token(tokens);
            if (token.width && (clock ? View(u"yMdK") : View(u"HhmsfFtK")).find(token.unit) != View::npos) {
                invalid_format();
            }
        }
    }
    return format;
}

bool parse_clock(View input, uint64_t& result) {
    if (input.size() < 5 || input[2] != u':') return false;
    std::u16string spec(u"HH:mm");
    if (input.size() > 5) {
        if (input[5] != u':') return false;
        spec.append(u":ss");
        if (input.size() > 8) {
            if (input[8] != u'.' || input.size() <= 9) return false;
            if (input.size() > 16) unsupported();
            spec.append(u".").append(input.size() - 9, u'f');
        }
    }
    return exact_date(input, spec, false, result, Kind::TimeOnly);
}

Kind parsed_kind(const Call& call, bool attempt) {
    if (!attempt) return call.signature.result.kind;
    const auto target = call.signature.parameters.back().kind;
    if (target == Kind::DateTimeOffsetAddress) return Kind::DateTimeOffset;
    if (target == Kind::DateOnlyAddress) return Kind::DateOnly;
    if (target == Kind::TimeOnlyAddress) return Kind::TimeOnly;
    return Kind::DateTime;
}

bool parse_numeric(View input, uint64_t styles, uint64_t& result, Kind type, int32_t* zone = nullptr) {
    while (!input.empty() && View(u" \t\r\n").find(input.front()) != View::npos) input.remove_prefix(1);
    while (!input.empty() && View(u" \t\r\n").find(input.back()) != View::npos) input.remove_suffix(1);
    if (type == Kind::TimeOnly) return parse_clock(input, result);
    if (type == Kind::DateOnly && input.find(u',') != View::npos) {
        return exact_date(input, u"ddd, dd MMM yyyy", false, result, type) ||
               exact_date(input, u"dddd, dd MMMM yyyy", false, result, type);
    }
    if (input.size() < 10 || (type == Kind::DateOnly && input.size() != 10)) return false;
    std::u16string spec;
    if (input[4] == u'-') spec = u"yyyy-MM-dd";
    else if (input[4] == u'/') spec = u"yyyy/MM/dd";
    else if (input[2] == u'/') spec = u"MM/dd/yyyy";
    else return false;
    size_t pos = 10;
    if (input.size() > pos && (input[pos] == u'T' || input[pos] == u' ')) {
        spec.push_back(input[pos]);
        spec.append(u"HH:mm");
        pos += 6;
        if (input.size() > pos && input[pos] == u':') {
            spec.append(u":ss");
            pos += 3;
            if (input.size() > pos && input[pos] == u'.') {
                spec.push_back(u'.');
                const auto start = ++pos;
                while (pos < input.size() && input[pos] >= u'0' && input[pos] <= u'9') ++pos;
                if (pos == start) return false;
                if (pos - start > 7) unsupported();
                spec.append(pos - start, u'f');
            }
        }
    }
    if (zone) {
        while (pos < input.size() && (input[pos] == u' ' || input[pos] == u'\t')) {
            spec.push_back(input[pos++]);
        }
    }
    spec.push_back(u'K');
    return exact_date(input, spec, (styles & (128 | 16)) != 0, result, Kind::DateTime, zone,
                      ZoneSyntax::Numeric);
}

// Convert a local wall clock only when its offset can be verified in both
// directions. A transition day needs a separate ambiguity/gap resolution rule.
int32_t parsed_local_minutes(uint64_t ticks) {
    if (ticks < day || ticks > last - day) unsupported();
    const auto delta = [](uint64_t t) {
        return static_cast<int64_t>(local_ticks(t)) - static_cast<int64_t>(t);
    };
    const int64_t difference = delta(ticks);
    constexpr int64_t minute = 60 * second;
    if (difference % minute || difference < -840 * minute || difference > 840 * minute ||
        delta(ticks - day) != difference || delta(ticks + day) != difference ||
        local_ticks(ticks - static_cast<uint64_t>(difference)) != ticks) unsupported();
    return static_cast<int32_t>(difference / minute);
}

// VB dates use Gregorian calendar boundaries for months and years, and
// truncate elapsed units toward zero for intervals of less than one month.
enum class VbUnit { Year, Quarter, Month, Ordinal, Day, Week, Weekday, Hour, Minute, Second };

VbUnit vb_unit(Number interval, StringPool& strings) {
    constexpr View codes[] = {u"yyyy", u"q", u"m", u"y", u"d", u"ww", u"w", u"h", u"n", u"s"};
    if (interval.kind == Kind::I32) {
        if (interval.bits < 10) return static_cast<VbUnit>(interval.bits);
    } else if (interval.kind == Kind::String) {
        auto text = text_of(strings, interval);
        if (text.size() <= 4) {
            std::u16string code(text);
            for (auto& c : code) {
                if (c >= u'A' && c <= u'Z') c = static_cast<char16_t>(c + u'a' - u'A');
            }
            for (int i = 0; i < 10; ++i) if (code == codes[i]) return static_cast<VbUnit>(i);
        }
    }
    throw StorageError{6, "System.ArgumentException"};
}

int vb_week(uint64_t ticks, int first, uint64_t rule) {
    const auto p = parts(ticks);
    const auto start = days_before(p.year);
    const int shift = (start + 8 - first) % 7;
    const int minimum = rule == 3 ? 7 : rule == 2 ? 4 : 1;
    const int offset = 7 - shift < minimum ? 7 - shift : -shift;
    if (p.ordinal <= offset) {
        if (!start) {
            // The calendar compares timestamps, including the time of day.
            // After midnight a recursive AddDays would precede DateTime.MinValue.
            if (ticks % day) throw DateArgumentError{"System.ArgumentOutOfRangeException", u"value"};
            // Calendar uses a 365-day predecessor for year one. Its first
            // day is Sunday, so determine its final week without year zero.
            const int previous = (7 - first) % 7;
            const int origin = 7 - previous < minimum ? 7 - previous : -previous;
            return 1 + (364 - origin) / 7;
        }
        return vb_week(static_cast<uint64_t>(start - 1) * day, first, rule);
    }
    return 1 + (p.ordinal - 1 - offset) / 7;
}

int vb_part(VbUnit unit, uint64_t ticks, uint64_t first, uint64_t week) {
    const auto p = parts(ticks);
    switch (unit) {
    case VbUnit::Year: return p.year;
    case VbUnit::Quarter: return (p.month - 1) / 3 + 1;
    case VbUnit::Month: return p.month;
    case VbUnit::Ordinal: return p.ordinal;
    case VbUnit::Day: return p.day_number;
    case VbUnit::Week:
        if (first > 7) throw DateArgumentError{"System.ArgumentOutOfRangeException", u"firstDayOfWeek"};
        return vb_week(ticks, vb_first_day(first), week);
    case VbUnit::Weekday: return 1 + static_cast<int>((ticks / day + 8 - vb_first_day(first)) % 7);
    case VbUnit::Hour: return static_cast<int>(ticks / second / 3600 % 24);
    case VbUnit::Minute: return static_cast<int>(ticks / second / 60 % 60);
    case VbUnit::Second: return static_cast<int>(ticks / second % 60);
    }
    unsupported();
}

int64_t vb_difference(VbUnit unit, uint64_t a, uint64_t b, uint64_t first) {
    const auto left = parts(a);
    const auto right = parts(b);
    const int years = right.year - left.year;
    int64_t delta = static_cast<int64_t>(b) - static_cast<int64_t>(a);
    switch (unit) {
    case VbUnit::Year: return years;
    case VbUnit::Quarter: return years * 4 + (right.month - 1) / 3 - (left.month - 1) / 3;
    case VbUnit::Month: return years * 12 + right.month - left.month;
    case VbUnit::Week: {
        const int start = vb_first_day(first);
        const auto weekday = [start](uint64_t t) { return static_cast<int>((t / day + 8 - start) % 7); };
        delta -= (weekday(b) - weekday(a)) * static_cast<int64_t>(day);
        return delta / static_cast<int64_t>(day * 7);
    }
    case VbUnit::Weekday: return delta / static_cast<int64_t>(day * 7);
    case VbUnit::Day: case VbUnit::Ordinal: return delta / static_cast<int64_t>(day);
    case VbUnit::Hour: return delta / static_cast<int64_t>(3600 * second);
    case VbUnit::Minute: return delta / static_cast<int64_t>(60 * second);
    case VbUnit::Second: return delta / static_cast<int64_t>(second);
    }
    unsupported();
}

Number vb_add(VbUnit unit, double amount, uint64_t date_bits) {
    const auto ticks = date_bits & date_tick_mask;
    auto kind = visible_kind(date_bits);
    const auto n = std::trunc(amount);
    if (!std::isfinite(n)) unsupported();
    if (unit == VbUnit::Year || unit == VbUnit::Quarter || unit == VbUnit::Month) {
        const auto p = parts(ticks);
        const auto months = n * (unit == VbUnit::Year ? 12 : unit == VbUnit::Quarter ? 3 : 1);
        if (std::abs(months) > 120000) out_of_range();
        const int index = (p.year - 1) * 12 + p.month - 1 + static_cast<int>(months);
        if (index < 0 || index >= 9999 * 12) out_of_range();
        const int year = index / 12 + 1;
        const int month = index % 12 + 1;
        const int d = std::min(p.day_number, month_days(year, month));
        // GregorianCalendar.AddMonths returns an unspecified DateTime.
        // For quarters VB calls DateTime.AddMonths directly.
        if (unit != VbUnit::Quarter) kind = 0;
        return {Kind::DateTime, pack(midnight(year, month, d) + ticks % day, kind)};
    }
    const auto scale = unit == VbUnit::Week ? day * 7 : unit == VbUnit::Hour ? second * 3600 :
                       unit == VbUnit::Minute ? second * 60 : unit == VbUnit::Second ? second : day;
    if (n < -static_cast<double>(ticks / scale) || n > static_cast<double>((last - ticks) / scale)) {
        throw DateArgumentError{"System.ArgumentOutOfRangeException", u"value"};
    }
    return {Kind::DateTime, pack(ticks + static_cast<uint64_t>(static_cast<int64_t>(n)) * scale, kind)};
}

View trim_vb_date(View input) {
    constexpr View whitespace = u" \t\r\n";
    while (!input.empty() && whitespace.find(input.front()) != View::npos) input.remove_prefix(1);
    while (!input.empty() && whitespace.find(input.back()) != View::npos) input.remove_suffix(1);
    return input;
}

bool vb_parse_clock(View input, uint64_t& ticks) {
    bool am = false;
    bool pm = false;
    if (input.size() >= 2 && (input.back() == u'M' || input.back() == u'm')) {
        const auto mark = input[input.size() - 2];
        am = mark == u'A' || mark == u'a';
        pm = mark == u'P' || mark == u'p';
        if (am || pm) input = trim_vb_date(input.substr(0, input.size() - 2));
    }
    // Without an explicit marker an hour alone is not a complete time.
    const auto colon = input.find(u':');
    if (colon == View::npos && !am && !pm) return false;
    const auto hour = input.substr(0, colon);
    if (hour.empty() || hour.size() > 2) return false;
    unsigned value = 0;
    for (const auto digit : hour) {
        if (digit < u'0' || digit > u'9') return false;
        value = value * 10 + static_cast<unsigned>(digit - u'0');
    }
    if (value > 23 || (am && value > 12)) return false;
    if (am && value == 12) value = 0;
    if (pm && value < 12) value += 12;
    std::u16string clock;
    append_digits(clock, value, 2);
    if (colon == View::npos) clock.append(u":00");
    else clock.append(input.substr(colon));
    return parse_clock(clock, ticks);
}

uint64_t parse_vb_ticks(View input) {
    input = trim_vb_date(input);
    uint64_t ticks = 0;
    if (!vb_parse_clock(input, ticks) && !parse_numeric(input, 0, ticks, Kind::DateTime)) {
        uint64_t clock = 0;
        if (input.size() <= 11 || (input[10] != u' ' && input[10] != u'T') ||
            !parse_numeric(input.substr(0, 10), 0, ticks, Kind::DateTime) ||
            !vb_parse_clock(trim_vb_date(input.substr(11)), clock)) {
            throw StorageError{6, "System.InvalidCastException"};
        }
        ticks += clock;
    }
    return ticks;
}

Number vb_from_string(Op op, View input) {
    const auto ticks = parse_vb_ticks(input);
    return {Kind::DateTime, op == Op::VbTimeValue ? ticks % day : ticks - ticks % day};
}

Number parse_date(const Call& call, Op op, const std::vector<Number>& args,
                  StringPool& strings, Number& parsed, DateText text, OffsetValues& offsets) {
    const bool attempt = op == Op::TryParseExact || op == Op::TryParse;
    const bool exact = op == Op::TryParseExact || op == Op::ParseExact;
    const auto type = parsed_kind(call, attempt);
    const size_t style_index = exact ? 3 : 2;
    const uint64_t styles = args.size() - (attempt ? 1u : 0u) > style_index ? args[style_index].bits : 0;
    const bool with_offset = type == Kind::DateTimeOffset;
    if (with_offset) {
        if (styles > 255 || (styles & 8) || (styles & 0x60) == 0x60) {
            throw DateArgumentError{"System.ArgumentException", u"styles"};
        }
        if (exact && (styles & 4)) unsupported();
    } else if ((type != Kind::DateTime && styles > 7) || styles > 255 ||
        (styles & 0x30) == 0x30 || ((styles & 128) && (styles & 0x70))) {
        throw DateArgumentError{"System.ArgumentException", exact ? u"style" : u"styles"};
    }
    if (!with_offset && styles != 0 && styles != 128 && styles != 16 && styles != 80 &&
        (exact || styles > 7)) unsupported();
    const bool input_span = call.signature.parameters[0].kind == Kind::ReadOnlyCharSpan;
    const bool format_span = exact && call.signature.parameters[1].kind == Kind::ReadOnlyCharSpan;
    const bool multiple = exact && call.signature.parameters[1].kind == Kind::StringArray;
    const bool missing_input = !input_span && !args[0].bits;
    const bool missing = missing_input || (exact && !format_span && !args[1].bits);
    uint64_t result = 0;
    int32_t zone = absent_zone;
    bool valid = false;
    if (!missing) {
        auto input = input_span ? text.input : text_of(strings, args[0]);
        if (with_offset && exact) {
            constexpr View whitespace = u" \t\r\n";
            while ((styles & 1) && !input.empty() && whitespace.find(input.front()) != View::npos) {
                input.remove_prefix(1);
            }
            while ((styles & 2) && !input.empty() && whitespace.find(input.back()) != View::npos) {
                input.remove_suffix(1);
            }
        }
        const auto check = [&](View spec) {
            if (with_offset) {
                zone = absent_zone;
                if (spec == u"r" || spec == u"R" || spec == u"u") {
                    zone = 0;
                    return exact_date(input, pattern(spec, false), false, result);
                }
                const bool fast = (spec == u"O" || spec == u"o") && !(styles & ~uint64_t{160});
                return exact_date(input, pattern(spec, true), false, result, type, &zone,
                                  fast ? ZoneSyntax::Roundtrip : ZoneSyntax::Custom);
            }
            if (type != Kind::DateTime) {
                if (spec.empty()) return false;
                const auto partial = partial_pattern(type, spec);
                return exact_date(input, pattern(partial, type == Kind::DateOnly), false, result, type);
            }
            return exact_date(input, pattern(spec, true), (styles & (128 | 16)) != 0, result);
        };
        try {
            if (!exact) valid = parse_numeric(input, styles, result, type, with_offset ? &zone : nullptr);
            else if (!multiple) valid = check(format_span ? text.format : text_of(strings, args[1]));
            else {
                for (const auto id : strings.array(static_cast<uint32_t>(args[1].bits))) {
                    if (!id || strings.text(id).empty()) break;
                    if (check(strings.text(id))) {
                        valid = true;
                        break;
                    }
                }
            }
        } catch (const StorageError& error) {
            if (!attempt || error.status != 6 || std::string_view(error.reason) != "System.FormatException") throw;
        }
    }
    if (valid && with_offset) {
        if (zone == absent_zone) zone = (styles & 64) ? 0 : parsed_local_minutes(result);
        const OffsetValue value{result, zone};
        valid = value.utc_ticks() <= last;
        if (valid) {
            const auto output = (styles & 16) ? offsets.add(value.utc_ticks(), 0) : offsets.add(result, zone);
            if (!attempt) return output;
            parsed = output;
            return {Kind::I32, 1};
        }
        result = 0;
    } else if (valid && styles == 80) {
        result |= utc;
    }
    if (attempt) {
        parsed = {type, result};
        return {Kind::I32, valid ? 1u : 0u};
    }
    if (missing) throw DateArgumentError{"System.ArgumentNullException",
        missing_input ? (with_offset ? u"input" : u"s") : multiple ? u"formats" : u"format"};
    if (!valid) invalid_format();
    return {type, result};
}

}  // namespace

#include "vm/typed/calendar_rules.inc"
#include "vm/typed/calendar_legacy.inc"

uint32_t CalendarValues::system(uint64_t id) const {
    if (!id || id > values_.size()) throw StorageError{3, "invalid calendar handle"};
    return values_[static_cast<size_t>(id - 1)].system;
}

bool CalendarValues::read_only(uint64_t id) const {
    if (!id || id > values_.size()) throw StorageError{3, "invalid calendar handle"};
    return values_[static_cast<size_t>(id - 1)].read_only;
}

bool CalendarValues::instance(uint64_t id, uint32_t expected) const {
    const auto concrete = system(id);
    return !expected || expected == concrete || (expected == calendars::EastAsian && calendars::lunisolar(concrete));
}

Number CalendarValues::invoke(const Call& call, uint64_t receiver, const std::vector<Number>& args) {
    using C = CalendarOp;
    const auto op = static_cast<C>(call.id);
    constexpr auto range = "System.ArgumentOutOfRangeException";
    const auto integer = [](int n) -> Number { return {Kind::I32, static_cast<uint32_t>(n)}; };
    const auto store = [&](Gregorian state) -> Number {
        if (values_.size() >= 1048576) throw StorageError{7, "calendar storage exhausted"};
        values_.push_back(state);
        return {Kind::CalendarReference, values_.size()};
    };
    const auto first = args.empty() ? 0 : args[0].bits;
    if (op == C::Construct) {
        const CalendarRules rules{call.owner.token, 0};
        if (call.owner.token != calendars::Gregorian)
            return store({0, rules.year_window(), false, call.owner.token});
        const auto type = args.empty() ? 1u : static_cast<uint32_t>(first);
        if (type < 1 || type > 12) throw DateArgumentError{range, u"type"};
        return store({type, 2049, false});
    }
    if (op == C::MakeReadonly) {
        receiver = first;
        if (!receiver) throw DateArgumentError{"System.ArgumentNullException", u"calendar"};
    }
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    if (receiver > values_.size()) throw StorageError{3, "invalid calendar handle"};
    auto& state = values_[static_cast<size_t>(receiver - 1)];
    const CalendarRules rules{state.system, state.adjustment};
    const auto n = static_cast<int32_t>(first);
    switch (op) {
    case C::Eras: return integer(rules.eras());
    case C::Clone:
        return store({state.type, state.year_max, false, state.system, state.adjustment});
    case C::CelestialStem: case C::TerrestrialBranch:
        if (n < 1 || n > 60) throw DateArgumentError{range, u"sexagenaryYear"};
        return integer(1 + (n - 1) % (op == C::CelestialStem ? 10 : 12));
    case C::GetAdjustment: return integer(state.adjustment);
    case C::SetAdjustment:
        if (n < -2 || n > 2) throw DateArgumentError{range, u"value"};
        if (state.read_only) throw StorageError{6, "System.InvalidOperationException"};
        state.adjustment = n;
        return {};
    case C::MakeReadonly:
        if (state.read_only) return {Kind::CalendarReference, receiver};
        return store({state.type, state.year_max, true, state.system, state.adjustment});
    case C::GetType: return integer(static_cast<int>(state.type));
    case C::GetMax: return integer(static_cast<int>(state.year_max));
    case C::SetMax: case C::SetType:
        if (state.read_only) throw StorageError{6, "System.InvalidOperationException"};
        if (op == C::SetMax) {
            if (n < 99 || n > rules.last_year()) throw DateArgumentError{range, u"value"};
            if ((state.system == calendars::Hebrew || state.system == calendars::UmAlQura) &&
                n != 99 && n < rules.first_year())
                throw DateArgumentError{range, u"value"};
            state.year_max = static_cast<uint32_t>(n);
        } else {
            if (n < 1 || n > 12) throw DateArgumentError{range, u"value"};
            state.type = static_cast<uint32_t>(n);
        }
        return {};
    case C::Minimum: return {Kind::DateTime, rules.minimum()};
    case C::Maximum: return {Kind::DateTime, rules.maximum()};
    case C::Expand: {
        if (n < 0) throw DateArgumentError{range, u"year"};
        const auto ceiling = static_cast<int>(state.year_max);
        if (calendars::lunisolar(state.system)) {
            const int expanded = n >= 100 ? n : ceiling - (ceiling - n) % 100;
            rules.input_year(expanded, 0);
            return integer(expanded);
        }
        if (n >= 100 || state.system == calendars::Taiwan || state.system == calendars::Japanese) {
            rules.check_year(n);
            return integer(n);
        }
        return integer(ceiling - (ceiling - n) % 100);
    }
    default: break;
    }
    if (args.at(0).kind == Kind::DateTime) {
        const auto ticks = first & date_tick_mask;
        const auto count = args.size() < 2 ? 0 : static_cast<int32_t>(args[1].bits);
        switch (op) {
        case C::Era: return integer(rules.era_of(ticks));
        case C::SexagenaryYear: return integer((rules.split(ticks).year - 4) % 60 + 1);
        case C::Weekday:
            if (calendars::lunisolar(state.system) && (ticks < rules.minimum() || ticks > rules.maximum()))
                throw DateArgumentError{range, u"time"};
            if ((state.system == calendars::Taiwan || state.system == calendars::Japanese) && ticks < rules.minimum())
                throw DateArgumentError{range, u"time"};
            return integer(static_cast<int>((ticks / day + 1) % 7));
        case C::Year: return integer(rules.display_year(ticks));
        case C::Month: return integer(rules.split(ticks).month);
        case C::Day: return integer(rules.split(ticks).day_number);
        case C::Ordinal: return integer(rules.split(ticks).ordinal);
        case C::Week: {
            if (args.at(2).bits > 6) throw DateArgumentError{range, u"firstDayOfWeek"};
            if (count < 0 || count > 2) throw DateArgumentError{range, u"rule"};
            return integer(rules.week(ticks, static_cast<int>(args[2].bits), count));
        }
        case C::AddMonths: return rules.add_months(ticks, count);
        case C::AddYears: {
            if (calendars::lunisolar(state.system)) return rules.annual_shift(ticks, count, true);
            if (state.system == calendars::Hebrew) return rules.hebrew_shift(ticks, count, true);
            // Calendar multiplies the 32-bit argument before checking range.
            const auto months = static_cast<int32_t>(static_cast<uint32_t>(count) * 12u);
            return rules.add_months(ticks, months);
        }
        case C::AddDays: case C::AddWeeks: case C::AddHours: case C::AddMinutes:
        case C::AddSeconds: case C::AddMilliseconds: {
            // Calendar rounds to integral milliseconds before the tick addition.
            const int units = op == C::AddWeeks ? static_cast<int32_t>(static_cast<uint32_t>(count) * 7u) : count;
            const double scale = op == C::AddWeeks || op == C::AddDays ? 86400000 :
                op == C::AddHours ? 3600000 : op == C::AddMinutes ? 60000 : 1000;
            const double ms = std::round(op == C::AddMilliseconds ? real_value(args.at(1).bits) : units * scale);
            if (!(std::abs(ms) < 315537897600000.0)) throw DateArgumentError{range, u"value"};
            const auto delta = static_cast<int64_t>(ms) * 10000;
            const auto result = ticks + static_cast<uint64_t>(delta);
            if (result > rules.maximum() || result < rules.minimum()) throw StorageError{6, "System.ArgumentException"};
            return {Kind::DateTime, result};
        }
        default: throw StorageError{3, "invalid calendar operation"};
        }
    }
    size_t fields = op == C::ToDate ? 7 : op == C::LeapDay ? 3 :
                    op == C::MonthDays || op == C::LeapMonth ? 2 : 1;
    const int era = args.size() > fields ? static_cast<int32_t>(args.back().bits) : 0;
    if (era < 0 || era > rules.eras()) throw DateArgumentError{range, u"era"};
    if (op == C::MonthDays && state.system == calendars::Gregorian &&
        (!args.at(1).bits || args[1].bits > 12)) throw DateArgumentError{range, u"month"};
    if (op == C::ToDate) {
        auto date_args = args;
        date_args.resize(7);
        if (date_args[6].bits > 999) throw DateArgumentError{range, u"millisecond"};
        if (state.system != calendars::Gregorian) rules.project(date_args, era);
        return {Kind::DateTime, construct(date_args, false)};
    }
    const int year = rules.input_year(n, era);
    const bool leap = rules.leap(year);
    switch (op) {
    case C::Months: return integer(rules.months(year));
    case C::YearDays: return integer(rules.length(year));
    case C::LeapYear: return integer(leap);
    case C::LeapMonthNumber: return integer(rules.leap_month(year));
    case C::MonthDays: case C::LeapMonth: case C::LeapDay: {
        const auto month = static_cast<int32_t>(args.at(1).bits);
        const int days = rules.month_length(year, month);
        if (op == C::MonthDays) return integer(days);
        if (op == C::LeapMonth) return integer(month == rules.leap_month(year));
        const auto d = static_cast<int32_t>(args.at(2).bits);
        if (d < 1 || d > days) throw DateArgumentError{range, u"day"};
        if (state.system == calendars::Julian && n == 1 && month == 1 && d < 3) out_of_range();
        if (state.system == calendars::Hebrew) return integer(leap && (month == 7 || (month == 6 && d == 30)));
        if (rules.annual()) return integer(month == rules.leap_month(year));
        return integer(state.system == calendars::Hijri || state.system == calendars::Persian ?
                       month == 12 && d == 30 : month == 2 && d == 29);
    }
    default: throw StorageError{3, "invalid calendar field"};
    }
}

#include "vm/typed/date_format.inc"
#include "vm/typed/date_zone.inc"

uint64_t date_utc_clock() {
    return pack(utc_now(), 1);
}

bool date_elapsed(uint64_t value) {
    const auto now = utc_now();
    return (value & date_tick_mask) <= (value >> 62 == 1 ? now : local_ticks(now));
}

bool date_http_utc(std::u16string_view input, uint64_t& value) {
    // The invariant HTTP date form uses English abbreviations regardless of host locale.
    if (input.size() != 29 || input.substr(3, 2) != u", " || input[7] != u' ' ||
        input[11] != u' ' || input[16] != u' ' || input.substr(25) != u" GMT") return false;
    const auto digits = [](std::u16string_view part) {
        int n = 0;
        for (auto c : part) {
            if (c < u'0' || c > u'9') return -1;
            n = n * 10 + (c - u'0');
        }
        return n;
    };
    const auto y = digits(input.substr(12, 4)), d = digits(input.substr(5, 2));
    int m = 1;
    while (m <= 12 && month_names[m - 1].substr(0, 3) != input.substr(8, 3)) ++m;
    if (m > 12 || y < 1 || d < 1 || d > month_days(y, m)) return false;
    const auto ticks = midnight(y, m, d);
    if (day_names[(ticks / day + 1) % 7].substr(0, 3) != input.substr(0, 3)) return false;
    uint64_t time = 0;
    if (!parse_clock(input.substr(17, 8), time)) return false;
    value = pack(ticks + time, 1);
    return true;
}

bool bind_date_value(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity) return false;
    if (request.runtime_owner("TimeZoneInfo")) return bind_fixed_zone(request, result, Kind::DateZoneInfo);
    if (request.runtime_owner("TimeProvider")) return bind_fixed_zone(request, result, Kind::TaskService);
    if ((request.parent & 7) == 1) {
        const auto nested = nested_zone_type(request.module, request.parent >> 3);
        if (nested != Kind::Void) return bind_fixed_zone(request, result, nested);
    }
    if (request.runtime_owner("DateTimeFormatInfo", "System.Globalization")) return bind_date_info(request, false, result);
    if (request.name == "get_DateTimeFormat" && request.runtime_owner("CultureInfo", "System.Globalization")) {
        return bind_date_info(request, true, result);
    }
    if (bind_legacy_zone(request, result)) return true;
    for (uint32_t system = 0; system < calendars::Count; ++system) {
        if (request.runtime_owner(calendars::names[system], "System.Globalization"))
            return bind_calendar(request, system, result);
    }
    const bool clock = request.runtime_owner("TimeOnly");
    const bool partial = clock || request.runtime_owner("DateOnly");
    const bool iso = request.runtime_owner("ISOWeek", "System.Globalization");
    const bool vb = (request.parent & 7u) == 1 &&
        assembly_type_ref(request.module, request.parent >> 3, "DateAndTime", "Microsoft.VisualBasic", vb_identity);
    const bool offset = request.runtime_owner("DateTimeOffset");
    if (!partial && !iso && !vb && !offset && !request.runtime_owner("DateTime")) return false;
    const Type owner{offset ? Kind::DateTimeOffset : !partial ? Kind::DateTime : clock ? Kind::TimeOnly : Kind::DateOnly};
    const auto accept = [&](MethodShape method, bool project) {
        if (method.name != request.name) return false;
        if (project) {
            if (method.output == Date) method.output = clock ? ClockValue : DayValue;
            for (auto& tag : method.args) {
                if (tag == Date) tag = clock ? ClockValue : DayValue;
                if (tag == OutDate) tag = clock ? OutClock : OutDay;
            }
        }
        uint8_t count = 0;
        while (count < 10 && method.args[count] != End) ++count;
        auto sig = request.shape;
        if (!sig.take({static_cast<uint8_t>(method.instance ? 0x20 : 0), count}) ||
            !match(sig, method.output)) return false;
        for (uint8_t i = 0; i < count; ++i) {
            if (method.args[i] == FirstWeekday || method.args[i] == VbInterval || method.args[i] == FirstWeek) {
                const auto name = method.args[i] == VbInterval ? "DateInterval" :
                                  method.args[i] == FirstWeek ? "FirstWeekOfYear" : "FirstDayOfWeek";
                uint32_t type = 0;
                if (!sig.take({0x11}) || !sig.type_ref(type) ||
                    !assembly_type_ref(request.module, type & 0xffffffu, name,
                                       "Microsoft.VisualBasic", vb_identity)) return false;
            } else if (!match(sig, method.args[i])) return false;
        }
        if (!sig.end()) return false;
        const auto op = method.op == Op::Construct && method.args[count - 1] == DateKind ?
            Op::KindConstructor : method.op;
        result = {{stack_type(method.output), {}, method.instance}, method.instance ? owner : Type{},
                  request.token, Builtin::DateValue, static_cast<uint32_t>(op)};
        for (uint8_t i = 0; i < count; ++i) result.signature.parameters.push_back(stack_type(method.args[i]));
        return true;
    };
    if (offset) {
        for (const auto& method : offset_methods) if (accept(method, false)) return true;
        for (auto method : methods) {
            if (!shared_offset_method(method.op)) continue;
            if (method.output == Date) method.output = OffsetDate;
            for (auto& arg : method.args) {
                if (arg == Date) arg = OffsetDate;
                if (arg == OutDate) arg = OutOffset;
            }
            if (accept(method, false)) return true;
        }
        return false;
    }
    if (iso) {
        for (const auto& method : iso_methods) if (accept(method, false)) return true;
        return false;
    }
    if (vb) {
        for (const auto& method : vb_methods) if (accept(method, false)) return true;
        return false;
    }
    if (partial) {
        if (clock) {
            for (const auto& method : clock_methods) if (accept(method, false)) return true;
        } else {
            for (const auto& method : day_methods) if (accept(method, false)) return true;
        }
        for (const auto& method : shared_partial_methods) if (accept(method, true)) return true;
    }
    for (const auto& method : methods) {
        if ((!partial || shared_method(method, clock)) && accept(method, partial)) return true;
    }
    return false;
}

bool bind_date_field(const Module& module, uint32_t token, Call& result) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1) return false;
    const auto field = t.string(t.get(10, row, 1));
    if ((field == "HebrewEra" && runtime_type(module, parent >> 3, "HebrewCalendar", "System.Globalization")) ||
        (field == "PersianEra" && runtime_type(module, parent >> 3, "PersianCalendar", "System.Globalization")) ||
        (field == "JulianEra" && runtime_type(module, parent >> 3, "JulianCalendar", "System.Globalization")) ||
        (field == "HijriEra" && runtime_type(module, parent >> 3, "HijriCalendar", "System.Globalization"))) {
        Shape era(module, t.blob(t.get(10, row, 2)));
        if (!era.end({0x06, 0x08})) return false;
        result = {{{Kind::I32}, {}, false}, {}, token, Builtin::DateField, 1};
        return true;
    }
    const bool offset = runtime_type(module, parent >> 3, "DateTimeOffset");
    if (!offset && !runtime_type(module, parent >> 3, "DateTime")) return false;
    Shape sig(module, t.blob(t.get(10, row, 2)));
    if (!sig.take({6}) || !match(sig, offset ? OffsetDate : Date) || !sig.end()) return false;
    const auto name = t.string(t.get(10, row, 1));
    if (name != "MinValue" && name != "MaxValue" && name != "UnixEpoch") return false;
    const auto op = name == "MinValue" ? Op::Minimum : name == "MaxValue" ? Op::Maximum : Op::Epoch;
    result = {{offset ? Type{Kind::DateTimeOffset} : date, {}, false}, {}, token, Builtin::DateField, static_cast<uint32_t>(op)};
    return true;
}

bool bind_constrained_date(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10) || constraint >> 24 != 1) return false;
    const auto rid = constraint & 0xffffffu;
    const Type owner{runtime_type(module, rid, "DateTimeOffset") ? Kind::DateTimeOffset :
                     runtime_type(module, rid, "DateTime") ? Kind::DateTime :
                     runtime_type(module, rid, "DateOnly") ? Kind::DateOnly :
                     runtime_type(module, rid, "TimeOnly") ? Kind::TimeOnly : Kind::Void};
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    const auto name = t.string(t.get(10, row, 1));
    Shape sig(module, t.blob(t.get(10, row, 2)));
    if (nested_zone_type(module, rid) == Kind::ZoneTransition) {
        if (name == "GetHashCode" && sig.end({0x20, 0, 8})) {
            result = {{{Kind::I32}, {}, true}, {Kind::ZoneTransition}, token,
                      Builtin::CalendarInstance, static_cast<uint32_t>(ZoneOp::TransitionHash)};
        } else if (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})) {
            result = {{{Kind::I32}, {{Kind::Object}}, true}, {Kind::ZoneTransition}, token,
                      Builtin::CalendarInstance, static_cast<uint32_t>(ZoneOp::EqualTransition)};
        } else return false;
        return true;
    }
    if (!date_type(owner.kind)) return false;
    if (name == "GetHashCode" && sig.end({0x20, 0, 8})) {
        result = {{{Kind::I32}, {}, true}, date, token, Builtin::DateValue, static_cast<uint32_t>(Op::Hash)};
    } else if (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})) {
        result = {{{Kind::I32}, {{Kind::Object}}, true}, date, token, Builtin::DateValue,
                  static_cast<uint32_t>(Op::EqualObject)};
    } else if (name == "ToString" && sig.end({0x20, 0, 0x0e})) {
        result = {{{Kind::String}, {}, true}, date, token, Builtin::DateValue, static_cast<uint32_t>(Op::Format)};
    } else return false;
    result.owner = owner;
    return true;
}

bool date_constructor(const Call& call) {
    const auto op = static_cast<Op>(call.id);
    return call.builtin == Builtin::DateValue && (op == Op::Construct || op == Op::KindConstructor);
}

bool date_deconstruct(const Call& call) { return static_cast<Op>(call.id) == Op::Deconstruct; }
bool vb_boxed_dates(const Call& call) {
    const auto op = static_cast<Op>(call.id);
    return op == Op::VbDateAdd || op == Op::VbDatePart || op == Op::VbDateDiff;
}
bool date_try_format(const Call& call) { return static_cast<Op>(call.id) == Op::TryFormat; }

bool date_type(Kind kind) {
    return kind == Kind::DateTime || kind == Kind::DateTimeOffset || kind == Kind::DateOnly || kind == Kind::TimeOnly;
}

uint32_t date_only_storage(uint64_t ticks) {
    if (ticks > last || ticks % day) throw StorageError{3, "invalid DateOnly storage"};
    return static_cast<uint32_t>(ticks / day);
}

uint64_t date_only_ticks(uint32_t days) {
    if (days > last / day) throw StorageError{3, "invalid DateOnly day index"};
    return static_cast<uint64_t>(days) * day;
}

Kind date_address(Kind kind) {
    if (kind == Kind::DateOnly) return Kind::DateOnlyAddress;
    if (kind == Kind::TimeOnly) return Kind::TimeOnlyAddress;
    if (kind == Kind::DateTime) return Kind::DateTimeAddress;
    if (kind == Kind::DateTimeOffset) return Kind::DateTimeOffsetAddress;
    throw StorageError{3, "invalid date address"};
}

bool time_wrap_count(const Call& call) {
    const auto op = static_cast<Op>(call.id);
    return (op == Op::ShiftTime || op == Op::ShiftHours || op == Op::ShiftMinutes) &&
           call.signature.parameters.size() == 2;
}

std::array<Number, 5> date_components(Number value, size_t count, const OffsetValues& offsets) {
    if (value.kind == Kind::DateTimeOffset) {
        if (count != 3) throw StorageError{3, "invalid offset deconstruction"};
        const auto local = offsets.get(value.bits);
        // The components describe the displayed wall clock, even if UTC
        // falls on a different date. Preserve the signed duration as ticks.
        const auto clock = local.ticks % day;
        return {{{Kind::DateOnly, local.ticks - clock}, {Kind::TimeOnly, clock},
                 {Kind::TimeSpan, local.ticks - local.utc_ticks()}}};
    }
    const uint64_t ticks = value.bits & date_tick_mask;
    if (value.kind == Kind::TimeOnly) {
        return {{{Kind::I32, ticks / (3600 * second)}, {Kind::I32, ticks / (60 * second) % 60},
                 {Kind::I32, ticks / second % 60}, {Kind::I32, ticks / 10000 % 1000},
                 {Kind::I32, ticks / 10 % 1000}}};
    }
    if (value.kind != Kind::DateOnly || count != 3) throw StorageError{3, "invalid date deconstruction"};
    const auto p = parts(ticks);
    return {{{Kind::I32, static_cast<uint32_t>(p.year)}, {Kind::I32, static_cast<uint32_t>(p.month)},
             {Kind::I32, static_cast<uint32_t>(p.day_number)}}};
}

uint64_t OffsetValue::utc_ticks() const {
    return ticks - static_cast<uint64_t>(minutes) * 60 * second;
}

OffsetFields OffsetValues::fields(uint64_t id) const {
    if (id == 0) return {};
    if (id == 1) return {last, 0};
    if (id == 2) return {midnight(1970, 1, 1), 0};
    if (id - 3 >= values_.size()) throw StorageError{3, "invalid offset date handle"};
    return values_[static_cast<size_t>(id - 3)];
}

static OffsetValue offset_clock(OffsetFields value) {
    return {value.date_data + static_cast<uint64_t>(value.minutes) * 60 * second, value.minutes};
}

OffsetValue OffsetValues::get(uint64_t id) const {
    return offset_clock(fields(id));
}

Number OffsetValues::add(uint64_t ticks, int32_t minutes) {
    const auto utc_data = OffsetValue{ticks, minutes}.utc_ticks();
    if (minutes < -840 || minutes > 840 || utc_data > last) {
        throw DateArgumentError{"System.ArgumentOutOfRangeException", u"offset"};
    }
    if (ticks > last) throw DateArgumentError{"System.ArgumentOutOfRangeException", u"ticks"};
    return publish({utc_data, minutes});
}

Number OffsetValues::publish(OffsetFields value) {
    if (value.date_data > last || value.minutes < -840 || value.minutes > 840 || offset_clock(value).ticks > last)
        throw StorageError{3, "invalid offset date storage"};
    if (values_.size() >= 1048576) throw StorageError{7, "offset date storage exhausted"};
    values_.push_back(value);
    return {Kind::DateTimeOffset, values_.size() + 2};
}

Number vb_date_time(std::u16string_view input) {
    return {Kind::DateTime, parse_vb_ticks(input)};
}

uint64_t gregorian_midnight(int year, int month, int day_number) {
    return midnight(year, month, day_number);
}

bool parse_numeric_datetime(std::u16string_view text, uint64_t& ticks) {
    return parse_numeric(text, 0, ticks, Kind::DateTime);
}

#include "vm/typed/json_date.inc"

bool date_utf8_input(View input, char16_t format, Kind kind, Number& result, OffsetValues& offsets) {
    const bool rfc = format == u'R' || format == u'l';
    const bool roundtrip = format == u'O';
    const bool offset = kind == Kind::DateTimeOffset;
    const bool zulu = roundtrip && input.size() == 28 && input.back() == u'Z';
    const View spec = roundtrip ? u"yyyy-MM-dd'T'HH:mm:ss.fffffffK" :
                      rfc ? u"ddd, dd MMM yyyy HH:mm:ss' GMT'" :
                      !format && offset ? u"MM/dd/yyyy HH:mm:ss zzz" : u"MM/dd/yyyy HH:mm:ss";
    uint64_t ticks = 0;
    int32_t zone = absent_zone;
    if (!exact_date(input, spec, false, ticks, kind, &zone, ZoneSyntax::Roundtrip)) return false;
    if (offset) {
        if (rfc) zone = 0;
        if (zone == absent_zone) zone = parsed_local_minutes(ticks);
        if (OffsetValue{ticks, zone}.utc_ticks() > last) return false;
        result = offsets.add(ticks, zone);
    } else if (zulu) {
        result = {kind, pack(ticks, 1)};
    } else if (zone != absent_zone) {
        const auto utc_ticks = OffsetValue{ticks, zone}.utc_ticks();
        if (utc_ticks > last) return false;
        result = {kind, pack(local_ticks(utc_ticks), 2)};
    } else {
        result = {kind, ticks};
    }
    return true;
}

std::u16string date_output(Number value, View format, const OffsetValues& offsets) {
    if (value.kind == Kind::DateTimeOffset) {
        const auto local = offsets.get(value.bits);
        if (format.empty()) format = u"MM/dd/yyyy HH:mm:ss zzz";
        if (format == u"U") invalid_format();
        if (format == u"R" || format == u"r" || format == u"u") return render(local.utc_ticks(), 1, format);
        return render(local.ticks, 3, format, local.minutes);
    }
    if (value.kind != Kind::DateTime) format = partial_pattern(value.kind, format);
    return render(value.bits & date_tick_mask, visible_kind(value.bits), format);
}

Number component_convert::parse_component_date(std::u16string_view input, Kind kind, OffsetValues& offsets) {
    if (input.empty()) return {kind, 0};
    uint64_t ticks = 0;
    int32_t zone = absent_zone;
    const bool with_offset = kind == Kind::DateTimeOffset;
    if (!parse_numeric(input, 0, ticks, kind, with_offset ? &zone : nullptr)) invalid_format();
    if (!with_offset) return {kind, ticks};
    if (zone == absent_zone) zone = parsed_local_minutes(ticks);
    if (OffsetValue{ticks, zone}.utc_ticks() > last) invalid_format();
    return offsets.add(ticks, zone);
}

Number date_field(const Call& call) {
    if (call.signature.result.kind == Kind::I32 && call.id == 1) return {Kind::I32, 1};
    if (call.signature.result.kind == Kind::DateTimeOffset) {
        switch (static_cast<Op>(call.id)) {
        case Op::Minimum: return {Kind::DateTimeOffset, 0};
        case Op::Maximum: return {Kind::DateTimeOffset, 1};
        case Op::Epoch: return {Kind::DateTimeOffset, 2};
        default: throw StorageError{3, "invalid offset field"};
        }
    }
    switch (static_cast<Op>(call.id)) {
    case Op::Minimum: return {Kind::DateTime, 0};
    case Op::Maximum: return {Kind::DateTime, last};
    case Op::Epoch: return {Kind::DateTime, utc | midnight(1970, 1, 1)};
    default: throw StorageError{3, "invalid date field"};
    }
}

namespace {
constexpr uint64_t minute_ticks = 60 * second;

int32_t offset_minutes(uint64_t bits) {
    const auto ticks = static_cast<int64_t>(bits);
    if (ticks % static_cast<int64_t>(minute_ticks)) {
        throw DateArgumentError{"System.ArgumentException", u"offset"};
    }
    const auto minutes = ticks / static_cast<int64_t>(minute_ticks);
    if (minutes < -840 || minutes > 840) {
        throw DateArgumentError{"System.ArgumentOutOfRangeException", u"offset"};
    }
    return static_cast<int32_t>(minutes);
}

Number local_offset(OffsetValues& offsets, uint64_t ticks) {
    const auto local = local_ticks(ticks);
    return offsets.add(local, offset_minutes(local - ticks));
}

Number offset_date(const Call& call, Number receiver, const std::vector<Number>& args, StringPool& strings,
                   Number& parsed, OffsetValues& offsets) {
    const auto op = static_cast<Op>(call.id);
    const auto epoch = midnight(1970, 1, 1);
    const auto first = args.empty() ? 0 : args.front().bits;
    const auto other = args.empty() ? 0 : args.back().bits;
    if (op == Op::Construct || op == Op::Implicit) {
        if (args[0].kind == Kind::DateTime) {
            const auto ticks = first & date_tick_mask;
            const auto kind = visible_kind(first);
            if (kind == 1 && args.size() == 2 && other) {
                throw DateArgumentError{"System.ArgumentException", u"offset"};
            }
            // Local wall times need reverse time zone resolution, including ambiguous dates.
            if (kind == 2 || (kind == 0 && args.size() == 1)) unsupported();
            return offsets.add(ticks, args.size() == 1 ? 0 : offset_minutes(other));
        }
        const int32_t minutes = offset_minutes(other);
        if (args[0].kind == Kind::DateOnly) return offsets.add(first + args[1].bits, minutes);
        std::vector<Number> fields(args.begin(), args.end() - 1);
        return offsets.add(construct(fields, false), minutes);
    }
    if (op == Op::Now) return local_offset(offsets, utc_now());
    if (op == Op::UtcNow) return offsets.add(utc_now(), 0);
    if (op == Op::FromFile) {
        const auto base = midnight(1601, 1, 1);
        if (first > last - base) throw DateArgumentError{"System.ArgumentOutOfRangeException", u"fileTime"};
        return local_offset(offsets, first + base);
    }
    if (op == Op::FromSeconds || op == Op::FromMillis) {
        const auto scale = op == Op::FromSeconds ? second : uint64_t{10000};
        // Check the signed range using an unsigned shift before multiplying.
        const auto shifted = first + epoch / scale;
        if (shifted > last / scale) {
            throw DateArgumentError{"System.ArgumentOutOfRangeException", op == Op::FromSeconds ? u"seconds" : u"milliseconds"};
        }
        return offsets.add(shifted * scale, 0);
    }
    const auto self = call.signature.instance ? receiver : args[0];
    const auto value = offsets.get(self.bits);
    const auto ticks = value.ticks;
    const auto instant = value.utc_ticks();
    const auto integer = [](int32_t n) -> Number { return {Kind::I32, static_cast<uint32_t>(n)}; };
    switch (op) {
    case Op::WallTime: return {Kind::DateTime, ticks};
    case Op::UtcTime: return {Kind::DateTime, pack(instant, 1)};
    case Op::LocalTime: return {Kind::DateTime, pack(local_ticks(instant), 2)};
    case Op::Offset: return {Kind::TimeSpan, ticks - instant};
    case Op::TotalOffset: return integer(value.minutes);
    case Op::UtcTicks: return {Kind::I64, instant};
    case Op::ToUtc: return offsets.add(instant, 0);
    case Op::ToLocal: return local_offset(offsets, instant);
    case Op::ChangeOffset: {
        const auto minutes = offset_minutes(other);
        const auto shifted = instant + static_cast<uint64_t>(minutes) * minute_ticks;
        return offsets.add(shifted, minutes);
    }
    case Op::File:
        if (instant < midnight(1601, 1, 1)) out_of_range();
        return {Kind::I64, instant - midnight(1601, 1, 1)};
    case Op::UnixSeconds: return {Kind::I64, instant / second - epoch / second};
    case Op::UnixMillis: return {Kind::I64, instant / 10000 - epoch / 10000};
    case Op::Hash: return {Kind::I32, static_cast<uint32_t>(instant ^ (instant >> 32))};
    case Op::Format: {
        const auto spec = !args.empty() && args[0].kind == Kind::String ? text_of(strings, args[0]) : View{};
        return {Kind::String, strings.create(date_output(self, spec, offsets))};
    }
    case Op::EqualObject:
        if (args[0].kind != Kind::DateTimeOffset) return integer(0);
        return integer(instant == offsets.get(other).utc_ticks());
    case Op::EqualExact: case Op::Equal: case Op::NotEqual: case Op::Compare:
    case Op::Less: case Op::Greater: case Op::LessEqual: case Op::GreaterEqual: {
        const auto right = offsets.get(other);
        const auto time = right.utc_ticks();
        if (op == Op::EqualExact) return integer(instant == time && value.minutes == right.minutes);
        if (op == Op::Compare) return integer(instant == time ? 0 : instant < time ? -1 : 1);
        if (op == Op::Less) return integer(instant < time);
        if (op == Op::Greater) return integer(instant > time);
        if (op == Op::LessEqual) return integer(instant <= time);
        if (op == Op::GreaterEqual) return integer(instant >= time);
        return integer((instant == time) == (op == Op::Equal));
    }
    default: break;
    }
    // Shared calendar component getters read the displayed clock.
    Call calendar = call;
    calendar.owner = date;
    return date_value(calendar, {Kind::DateTime, ticks}, args, strings, parsed, {}, offsets);
}
}  // namespace

Number date_value(const Call& call, Number receiver, const std::vector<Number>& args,
                  StringPool& strings, Number& parsed, DateText text, OffsetValues& offsets) {
    const auto op = static_cast<Op>(call.id);
    if (date_constructor(call)) {
        const auto& parameters = call.signature.parameters;
        for (size_t i = 0; i < parameters.size(); ++i) {
            if (parameters[i].kind != Kind::CalendarReference) continue;
            if (!args.at(i).bits) throw DateArgumentError{"System.ArgumentNullException", u"calendar"};
            // project_constructor already translated the date components.
            // Drop the checked handle and reuse wall-clock and offset checks.
            auto fields = args;
            fields.erase(fields.begin() + i);
            if (call.owner.kind == Kind::DateTimeOffset)
                return offset_date(call, receiver, fields, strings, parsed, offsets);
            return {call.owner.kind, construct(fields, op == Op::KindConstructor)};
        }
    }
    if (op == Op::Parse || op == Op::TryParse || op == Op::ParseExact || op == Op::TryParseExact) {
        return parse_date(call, op, args, strings, parsed, text, offsets);
    }
    if (call.owner.kind == Kind::DateTimeOffset ||
        (!call.signature.instance && (call.signature.result.kind == Kind::DateTimeOffset ||
         (!args.empty() && args[0].kind == Kind::DateTimeOffset)))) {
        return offset_date(call, receiver, args, strings, parsed, offsets);
    }
    const auto result_type = call.signature.result.kind;
    if (date_constructor(call)) {
        if (call.owner.kind == Kind::TimeOnly) return new_clock(args);
        if (args[0].kind == Kind::DateOnly) {
            return {Kind::DateTime, pack(args[0].bits + args[1].bits, args.size() == 3 ? args[2].bits : 0)};
        }
        return {call.owner.kind, construct(args, op == Op::KindConstructor)};
    }
    if (op == Op::Minimum) return {result_type, 0};
    if (op == Op::Maximum) return {result_type, result_type == Kind::TimeOnly ? day - 1 : last - (day - 1)};
    if (op >= Op::UtcNow && op <= Op::VbTimer) {
        const auto now = utc_now();
        if (op == Op::UtcNow) return {Kind::DateTime, pack(now, 1)};
        const auto local = local_ticks(now);
        if (op == Op::Today) return {Kind::DateTime, pack(local - local % day, 2)};
        if (op == Op::VbClock) return {Kind::DateTime, local % day / second * second};
        if (op == Op::VbTimer) return real_number(static_cast<double>(local % day / 10000) / 1000);
        if (op == Op::VbTimeString || op == Op::VbDateString) {
            const auto spec = op == Op::VbTimeString ? u"HH:mm:ss" : u"yyyy-MM-dd";
            return {Kind::String, strings.create(render(local, 2, spec))};
        }
        return {Kind::DateTime, pack(local, 2)};
    }
    const uint64_t first = call.signature.instance ? receiver.bits : args.at(0).bits;
    const uint64_t ticks = first & date_tick_mask;
    const uint64_t kind = visible_kind(first);
    const uint64_t other = args.empty() ? 0 : args.back().bits;
    const uint64_t right = other & date_tick_mask;
    const auto integer = [](uint64_t n) -> Number { return {Kind::I32, static_cast<uint32_t>(n)}; };
    switch (op) {
    case Op::IsoYear: case Op::IsoWeek: {
        const auto days = static_cast<int>(ticks / day);
        const auto year = iso_year(days);
        return integer(op == Op::IsoYear ? year : 1 + (days - iso_start(year)) / 7);
    }
    case Op::IsoStart: case Op::IsoEnd: case Op::IsoDate: return iso_date(op, result_type, args);
    case Op::VbDate: case Op::VbTime: return vb_serial(op, args);
    case Op::VbDateValue: case Op::VbTimeValue: return vb_from_string(op, text_of(strings, args[0]));
    case Op::VbDateAdd: case Op::VbDateDiff: case Op::VbDatePart: {
        const auto unit = vb_unit(args[0], strings);
        const auto date_bits = [&](size_t index) {
            const auto value = args[index];
            if (value.kind == Kind::DateTime) return value.bits;
            if (value.kind == Kind::Object && value.bits == 0) return uint64_t{0};
            unsupported();
        };
        if (op == Op::VbDateAdd) return vb_add(unit, real_value(args[1].bits), date_bits(2));
        const auto a = date_bits(1) & date_tick_mask;
        if (op == Op::VbDatePart) return integer(vb_part(unit, a, args[2].bits, args[3].bits));
        return {Kind::I64, static_cast<uint64_t>(vb_difference(unit, a, date_bits(2) & date_tick_mask, args[3].bits))};
    }
    case Op::VbWeekday: return integer(1 + (ticks / day + 8 - vb_first_day(other)) % 7);
    case Op::VbMonthName: case Op::VbWeekdayName: return vb_name(op, args, strings);
    case Op::DayNumber: return integer(date_only_storage(ticks));
    case Op::FromDayNumber:
        if (first > last / day) throw DateArgumentError{"System.ArgumentOutOfRangeException", u"dayNumber"};
        return {Kind::DateOnly, date_only_ticks(static_cast<uint32_t>(first))};
    case Op::FromInterval: return clock_value(first);
    case Op::ShiftDays: {
        const auto count = static_cast<int64_t>(ticks / day) + static_cast<int32_t>(other);
        if (count < 0 || count > static_cast<int64_t>(last / day)) {
            throw DateArgumentError{"System.ArgumentOutOfRangeException", u"value"};
        }
        return {Kind::DateOnly, static_cast<uint64_t>(count) * day};
    }
    case Op::ShiftTime: case Op::ShiftHours: case Op::ShiftMinutes:
        return shift_clock(ticks, clock_delta(op, args[0]), parsed);
    case Op::Between: {
        const auto start = args[0].bits;
        return integer(start <= right ? ticks >= start && ticks < right : ticks >= start || ticks < right);
    }
    case Op::ClockDifference: return {Kind::TimeSpan, (ticks + day - right) % day};
    case Op::Ticks: return {Kind::I64, ticks};
    case Op::KindCode: return integer(kind);
    case Op::ToInterval: return {Kind::TimeSpan, ticks % day};
    case Op::Year: return integer(parts(ticks).year);
    case Op::Month: return integer(parts(ticks).month);
    case Op::Day: return integer(parts(ticks).day_number);
    case Op::DayOfYear: return integer(parts(ticks).ordinal);
    case Op::DayOfWeek: return integer((ticks / day + 1) % 7);
    case Op::Hour: return integer(ticks / (3600 * second) % 24);
    case Op::Minute: return integer(ticks / (60 * second) % 60);
    case Op::Second: return integer(ticks / second % 60);
    case Op::Millisecond: return integer(ticks / 10000 % 1000);
    case Op::Microsecond: return integer(ticks / 10 % 1000);
    case Op::Nanosecond: return integer(ticks % 10 * 100);
    case Op::Hash: return integer(receiver.kind == Kind::DateOnly ? ticks / day : ticks ^ (ticks >> 32));
    case Op::Compare: return integer(ticks == right ? 0u : ticks < right ? UINT32_MAX : 1u);
    case Op::Less: return integer(ticks < right);
    case Op::Greater: return integer(ticks > right);
    case Op::LessEqual: return integer(ticks <= right);
    case Op::GreaterEqual: return integer(ticks >= right);
    case Op::Equal: return integer(ticks == right);
    case Op::NotEqual: return integer(ticks != right);
    case Op::Specify: return {Kind::DateTime, pack(ticks, other)};
    case Op::FromOle: return from_ole(real_value(first));
    case Op::ToOle: return to_ole(ticks);
    case Op::EqualObject: return integer(args[0].kind == receiver.kind && ticks == right);
    case Op::TypeCode: return integer(16);
    case Op::Binary:
        if (kind > 1) unsupported();
        return {Kind::I64, first};
    case Op::FromBinary:
        if (kind > 1) unsupported();
        if (ticks > last) throw DateArgumentError{"System.ArgumentException", u"dateData"};
        return {Kind::DateTime, first};
    case Op::FromFile: case Op::FromFileUtc: {
        const auto epoch = midnight(1601, 1, 1);
        if (first > last - epoch) throw DateArgumentError{"System.ArgumentOutOfRangeException", u"fileTime"};
        if (op == Op::FromFile) return {Kind::DateTime, pack(local_ticks(epoch + first), 2)};
        return {Kind::DateTime, utc | (epoch + first)};
    }
    case Op::File: case Op::FileUtc: {
        if (kind == 2 || (kind == 0 && op == Op::File)) unsupported();
        const auto epoch = midnight(1601, 1, 1);
        if (ticks < epoch) out_of_range();
        return {Kind::I64, ticks - epoch};
    }
    case Op::IsDst:
        if (kind != 1) unsupported();
        return integer(0);
    case Op::ToLocal:
        if (kind != 2) return {Kind::DateTime, pack(local_ticks(ticks), 2)};
        return receiver;
    case Op::ToUtc:
        if (kind != 1) unsupported();
        return receiver;
    case Op::LongDate: return {Kind::String, strings.create(render(ticks, kind, u"D"))};
    case Op::ShortDate: return {Kind::String, strings.create(render(ticks, kind, u"d"))};
    case Op::LongTime: return {Kind::String, strings.create(render(ticks, kind, u"T"))};
    case Op::ShortTime: return {Kind::String, strings.create(render(ticks, kind, u"t"))};
    case Op::Formats: return all_formats(ticks, kind, args, strings);
    case Op::Format: {
        const auto spec = !args.empty() && args[0].kind == Kind::String ? text_of(strings, args[0]) : View{};
        return {Kind::String, strings.create(date_output(receiver, spec, offsets))};
    }
    default: throw StorageError{3, "invalid date operation"};
    }
}

}  // namespace novaclr::vm::typed
