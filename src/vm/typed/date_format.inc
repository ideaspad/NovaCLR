// Included by date_value.cpp in the typed namespace to share its signature
// decoder, invariant day/month names and date pattern definitions.
namespace {
enum class InfoOp : uint32_t {
    Construct, Invariant, Current, Instance, MakeReadOnly, Culture,
    DayName, ShortDay, TinyDay, MonthName, ShortMonth, Era, EraName, ShortEra,
    Patterns, SetPatterns,
    // Values from AM to MonthGenitive are indexed into State::values.
    AM, PM, DateSeparator, TimeSeparator, WeekStart, WeekRule, FullPattern,
    ShortDate, LongDate, ShortTime, LongTime, YearMonth, MonthDay,
    Rfc, Sortable, Universal, NativeCalendar, Days, AbbreviatedDays, ShortestDays,
    Months, AbbreviatedMonths, AbbreviatedGenitive, MonthGenitive,
    Calendar, IsReadOnly, Clone, GetFormat
};

struct InfoMethod {
    std::string_view name;
    InfoOp op;
    bool instance;
    Tag output;
    Tag args[2] = {};
};
constexpr InfoMethod info_methods[] = {
    {".ctor", InfoOp::Construct, true, Void},
    {"get_InvariantInfo", InfoOp::Invariant, false, DateInfo},
    {"get_CurrentInfo", InfoOp::Current, false, DateInfo},
    {"get_DateTimeFormat", InfoOp::Culture, true, DateInfo},
    {"GetInstance", InfoOp::Instance, false, DateInfo, {Provider}},
    {"ReadOnly", InfoOp::MakeReadOnly, false, DateInfo, {DateInfo}},
    {"GetDayName", InfoOp::DayName, true, String, {Weekday}},
    {"GetAbbreviatedDayName", InfoOp::ShortDay, true, String, {Weekday}},
    {"GetShortestDayName", InfoOp::TinyDay, true, String, {Weekday}},
    {"GetMonthName", InfoOp::MonthName, true, String, {Int}},
    {"GetAbbreviatedMonthName", InfoOp::ShortMonth, true, String, {Int}},
    {"GetEra", InfoOp::Era, true, Int, {String}},
    {"GetEraName", InfoOp::EraName, true, String, {Int}},
    {"GetAbbreviatedEraName", InfoOp::ShortEra, true, String, {Int}},
    {"GetAllDateTimePatterns", InfoOp::Patterns, true, Formats},
    {"GetAllDateTimePatterns", InfoOp::Patterns, true, Formats, {Char}},
    {"SetAllDateTimePatterns", InfoOp::SetPatterns, true, Void, {Formats, Char}},
    {"get_IsReadOnly", InfoOp::IsReadOnly, true, Boolean},
    {"get_NativeCalendarName", InfoOp::NativeCalendar, true, String},
    {"get_RFC1123Pattern", InfoOp::Rfc, true, String},
    {"get_SortableDateTimePattern", InfoOp::Sortable, true, String},
    {"get_UniversalSortableDateTimePattern", InfoOp::Universal, true, String},
    {"get_AMDesignator", InfoOp::AM, true, String},
    {"set_AMDesignator", InfoOp::AM, true, Void, {String}},
    {"get_PMDesignator", InfoOp::PM, true, String},
    {"set_PMDesignator", InfoOp::PM, true, Void, {String}},
    {"get_DateSeparator", InfoOp::DateSeparator, true, String},
    {"set_DateSeparator", InfoOp::DateSeparator, true, Void, {String}},
    {"get_TimeSeparator", InfoOp::TimeSeparator, true, String},
    {"set_TimeSeparator", InfoOp::TimeSeparator, true, Void, {String}},
    {"get_FirstDayOfWeek", InfoOp::WeekStart, true, Weekday},
    {"set_FirstDayOfWeek", InfoOp::WeekStart, true, Void, {Weekday}},
    {"get_CalendarWeekRule", InfoOp::WeekRule, true, WeekRule},
    {"set_CalendarWeekRule", InfoOp::WeekRule, true, Void, {WeekRule}},
    {"get_FullDateTimePattern", InfoOp::FullPattern, true, String},
    {"set_FullDateTimePattern", InfoOp::FullPattern, true, Void, {String}},
    {"get_LongDatePattern", InfoOp::LongDate, true, String},
    {"set_LongDatePattern", InfoOp::LongDate, true, Void, {String}},
    {"get_ShortDatePattern", InfoOp::ShortDate, true, String},
    {"set_ShortDatePattern", InfoOp::ShortDate, true, Void, {String}},
    {"get_LongTimePattern", InfoOp::LongTime, true, String},
    {"set_LongTimePattern", InfoOp::LongTime, true, Void, {String}},
    {"get_ShortTimePattern", InfoOp::ShortTime, true, String},
    {"set_ShortTimePattern", InfoOp::ShortTime, true, Void, {String}},
    {"get_MonthDayPattern", InfoOp::MonthDay, true, String},
    {"set_MonthDayPattern", InfoOp::MonthDay, true, Void, {String}},
    {"get_YearMonthPattern", InfoOp::YearMonth, true, String},
    {"set_YearMonthPattern", InfoOp::YearMonth, true, Void, {String}},
    {"get_Calendar", InfoOp::Calendar, true, CalendarRef},
    {"set_Calendar", InfoOp::Calendar, true, Void, {CalendarRef}},
    {"get_DayNames", InfoOp::Days, true, Formats},
    {"set_DayNames", InfoOp::Days, true, Void, {Formats}},
    {"get_AbbreviatedDayNames", InfoOp::AbbreviatedDays, true, Formats},
    {"set_AbbreviatedDayNames", InfoOp::AbbreviatedDays, true, Void, {Formats}},
    {"get_ShortestDayNames", InfoOp::ShortestDays, true, Formats},
    {"set_ShortestDayNames", InfoOp::ShortestDays, true, Void, {Formats}},
    {"get_MonthNames", InfoOp::Months, true, Formats},
    {"set_MonthNames", InfoOp::Months, true, Void, {Formats}},
    {"get_AbbreviatedMonthNames", InfoOp::AbbreviatedMonths, true, Formats},
    {"set_AbbreviatedMonthNames", InfoOp::AbbreviatedMonths, true, Void, {Formats}},
    {"get_MonthGenitiveNames", InfoOp::MonthGenitive, true, Formats},
    {"set_MonthGenitiveNames", InfoOp::MonthGenitive, true, Void, {Formats}},
    {"get_AbbreviatedMonthGenitiveNames", InfoOp::AbbreviatedGenitive, true, Formats},
    {"set_AbbreviatedMonthGenitiveNames", InfoOp::AbbreviatedGenitive, true, Void, {Formats}},
};

bool bind_date_info(const BindingRequest& request, bool culture, Call& result) {
    // Both methods declare System.Object, but DateTimeFormatInfo is sealed.
    // The only possible non-null result is a local DateTimeFormatInfo.
    if (!culture && (request.name == "Clone" || request.name == "GetFormat")) {
        auto sig = request.shape;
        const bool clone = request.name == "Clone";
        if (clone ? !sig.end({0x20, 0, 0x1c}) :
            !(sig.take({0x20, 1, 0x1c, 0x12}) && sig.runtime("Type") && sig.end())) return false;
        const Type info{Kind::DateFormatInfo};
        result = {{info, {}, true}, info, request.token, Builtin::CalendarInstance,
                  static_cast<uint32_t>(clone ? InfoOp::Clone : InfoOp::GetFormat)};
        if (!clone) result.signature.parameters.push_back({Kind::RuntimeType});
        return true;
    }
    for (const auto& method : info_methods) {
        if (method.name != request.name || culture != (method.op == InfoOp::Culture)) continue;
        uint8_t count = 0;
        while (count < 2 && method.args[count] != End) ++count;
        auto sig = request.shape;
        if (!sig.take({static_cast<uint8_t>(method.instance ? 0x20 : 0), count}) ||
            !match(sig, method.output)) continue;
        uint8_t i = 0;
        while (i < count && match(sig, method.args[i])) ++i;
        if (i != count || !sig.end()) continue;
        const Type owner{culture ? Kind::InvariantCulture : Kind::DateFormatInfo};
        result = {{stack_type(method.output), {}, method.instance}, method.instance ? owner : Type{},
                  request.token, Builtin::CalendarInstance, static_cast<uint32_t>(method.op)};
        for (i = 0; i < count; ++i) result.signature.parameters.push_back(stack_type(method.args[i]));
        return true;
    }
    return false;
}

constexpr size_t info_index(InfoOp op) {
    return static_cast<size_t>(op) - static_cast<size_t>(InfoOp::AM);
}

View info_default(InfoOp op) {
    switch (op) {
    case InfoOp::AM: return u"AM";
    case InfoOp::PM: return u"PM";
    case InfoOp::DateSeparator: return u"/";
    case InfoOp::TimeSeparator: return u":";
    case InfoOp::LongDate: return pattern(u"D", false);
    case InfoOp::ShortDate: return pattern(u"d", false);
    case InfoOp::LongTime: return pattern(u"T", false);
    case InfoOp::ShortTime: return pattern(u"t", false);
    case InfoOp::MonthDay: return pattern(u"M", false);
    case InfoOp::YearMonth: return pattern(u"Y", false);
    case InfoOp::Rfc: return u"ddd, dd MMM yyyy HH':'mm':'ss 'GMT'";
    case InfoOp::Sortable: return u"yyyy'-'MM'-'dd'T'HH':'mm':'ss";
    case InfoOp::Universal: return u"yyyy'-'MM'-'dd HH':'mm':'ss'Z'";
    case InfoOp::NativeCalendar: return u"Gregorian Calendar";
    default: throw StorageError{3, "invalid date format property"};
    }
}

InfoOp info_group(char16_t format) {
    switch (format) {
    case u'd': return InfoOp::ShortDate;
    case u'D': return InfoOp::LongDate;
    case u't': return InfoOp::ShortTime;
    case u'T': return InfoOp::LongTime;
    case u'y': case u'Y': return InfoOp::YearMonth;
    default: throw DateArgumentError{"System.ArgumentException", u"format"};
    }
}

size_t group_index(InfoOp group) {
    return static_cast<size_t>(group) - static_cast<size_t>(InfoOp::ShortDate);
}

constexpr size_t max_patterns = 4096;
uint32_t string_array(StringPool& strings, const std::vector<uint32_t>& ids) {
    const auto id = strings.new_array(static_cast<int32_t>(ids.size()));
    for (size_t i = 0; i < ids.size(); ++i) strings.set_element(id, static_cast<int32_t>(i), ids[i]);
    return id;
}

uint32_t name_array(StringPool& strings, InfoOp key) {
    const bool months = key >= InfoOp::Months;
    const auto length = months ? 13 : 7;
    const auto width = key == InfoOp::Days || key == InfoOp::Months || key == InfoOp::MonthGenitive
        ? View::npos : key == InfoOp::ShortestDays ? size_t{2} : size_t{3};
    const auto id = strings.new_array(length);
    for (int i = 0; i < length; ++i) {
        const auto name = i == 12 ? View{} : months ? month_names[i] : day_names[i];
        strings.set_element(id, i, strings.create(name.substr(0, width)));
    }
    return id;
}
}  // namespace

uint32_t CalendarValues::create_default(bool read_only) {
    if (values_.size() >= 1048576) throw StorageError{7, "calendar storage exhausted"};
    values_.push_back({1, 2049, read_only});
    return static_cast<uint32_t>(values_.size());
}

uint32_t CalendarValues::read_only_copy(uint32_t id) {
    if (!id || id > values_.size()) throw StorageError{3, "invalid calendar handle"};
    auto copy = values_[id - 1];
    if (copy.read_only) return id;
    if (values_.size() >= 1048576) throw StorageError{7, "calendar storage exhausted"};
    copy.read_only = true;
    values_.push_back(copy);
    return static_cast<uint32_t>(values_.size());
}

uint32_t CalendarValues::writable_copy(uint32_t id) {
    if (!id || id > values_.size()) throw StorageError{3, "invalid calendar handle"};
    if (values_.size() >= 1048576) throw StorageError{7, "calendar storage exhausted"};
    auto copy = values_[id - 1];
    copy.read_only = false;
    values_.push_back(copy);
    return static_cast<uint32_t>(values_.size());
}

bool CalendarValues::localized(uint32_t id) const {
    if (!id || id > values_.size()) throw StorageError{3, "invalid calendar handle"};
    return values_[id - 1].type == 1;
}

namespace {
using FormatSlots = std::array<uint32_t, 32>;
using PatternSlots = std::array<uint32_t, 5>;
static_assert(info_index(InfoOp::MonthGenitive) < std::tuple_size<FormatSlots>::value);

uint32_t info_property(InfoOp key, FormatSlots& slots, StringPool& strings) {
    auto& id = slots.at(info_index(key));
    if (!id) {
        if (key == InfoOp::FullPattern) {
            const auto a = info_property(InfoOp::LongDate, slots, strings);
            const auto b = info_property(InfoOp::LongTime, slots, strings);
            id = strings.create(strings.text(a) + u" " + strings.text(b));
        } else if (key >= InfoOp::Days) {
            id = name_array(strings, key);
        } else {
            id = strings.create(info_default(key));
        }
    }
    return id;
}

std::vector<uint32_t> ordered_patterns(InfoOp key, FormatSlots& slots, const PatternSlots& groups, StringPool& strings) {
    const auto primary = info_property(key, slots, strings);
    const auto stored = groups.at(group_index(key));
    std::vector<uint32_t> result;
    if (stored) {
        result = strings.array(stored);
    } else {
        result.push_back(strings.create(info_default(key)));
        if (key == InfoOp::ShortDate) result.push_back(strings.create(u"yyyy-MM-dd"));
        if (key == InfoOp::ShortTime) {
            result.push_back(strings.create(u"hh:mm tt"));
            result.push_back(strings.create(u"H:mm"));
            result.push_back(strings.create(u"h:mm tt"));
        }
    }
    // Replacing the primary pattern inserts it or swaps it with the
    // first element. The caller's original patterns array retains its order.
    const auto it = std::find_if(result.begin(), result.end(), [&](uint32_t id) { return strings.equal(id, primary); });
    if (it == result.end()) result.insert(result.begin(), primary);
    else std::iter_swap(it, result.begin());
    return result;
}

uint32_t info_patterns(View formats, FormatSlots& slots, const PatternSlots& groups, StringPool& strings) {
    std::vector<uint32_t> results;
    const auto append = [&](uint32_t id) {
        if (results.size() >= max_patterns) throw StorageError{7, "date format count exhausted"};
        results.push_back(id);
    };
    for (auto c : formats) {
        switch (c) {
        case u'f': case u'F': case u'g': case u'G': case u'U': {
            const auto date_key = c == u'g' || c == u'G' ? InfoOp::ShortDate : InfoOp::LongDate;
            const auto time_key = c == u'f' || c == u'g' ? InfoOp::ShortTime : InfoOp::LongTime;
            const auto dates = ordered_patterns(date_key, slots, groups, strings);
            const auto times = ordered_patterns(time_key, slots, groups, strings);
            for (auto d : dates) {
                for (auto t : times) {
                    const auto left = d ? View(strings.text(d)) : View{};
                    const auto right = t ? View(strings.text(t)) : View{};
                    append(strings.create(std::u16string(left).append(u" ").append(right)));
                }
            }
            break;
        }
        case u'M': case u'm': append(info_property(InfoOp::MonthDay, slots, strings)); break;
        case u'O': case u'o': append(strings.create(u"yyyy'-'MM'-'dd'T'HH':'mm':'ss.fffffffK")); break;
        case u'R': case u'r': append(info_property(InfoOp::Rfc, slots, strings)); break;
        case u's': append(info_property(InfoOp::Sortable, slots, strings)); break;
        case u'u': append(info_property(InfoOp::Universal, slots, strings)); break;
        default:
            for (auto id : ordered_patterns(info_group(c), slots, groups, strings)) append(id);
            break;
        }
    }
    return string_array(strings, results);
}
}  // namespace

void DateFormatValues::capture_culture(uint32_t source, uint32_t target, CalendarValues& calendars) {
    if (!target || target == source) return;
    const auto f = culture_formats_.find(source);
    if (f == culture_formats_.end()) return;
    auto copy = states_.at(f->second - 1);
    copy.read_only = true;
    if (copy.calendar) copy.calendar = calendars.read_only_copy(copy.calendar);
    if (states_.size() >= 65536) throw StorageError{7, "date format storage exhausted"};
    states_.push_back(copy);
    culture_formats_[target] = static_cast<uint32_t>(states_.size());
}

Number DateFormatValues::culture_format(uint64_t receiver, StringPool& strings, CalendarValues& calendars) {
    Call call{};
    call.id = static_cast<uint32_t>(InfoOp::Culture);
    return invoke(call, receiver, {}, strings, calendars);
}

Number DateFormatValues::property_value(std::string_view name, uint64_t receiver, const std::vector<Number>& args,
                                        StringPool& strings, CalendarValues& calendars) {
    for (const auto& method : info_methods) {
        if (method.name != name) continue;
        uint8_t count = 0;
        while (count < 2 && method.args[count] != End) ++count;
        if (count != args.size()) continue;
        Call call{};
        call.id = static_cast<uint32_t>(method.op);
        call.signature.result = stack_type(method.output);
        call.signature.instance = method.instance;
        return invoke(call, receiver, args, strings, calendars);
    }
    throw StorageError{3, "unknown DateTimeFormatInfo property"};
}

Number DateFormatValues::invoke(const Call& call, uint64_t receiver, const std::vector<Number>& args,
                                StringPool& strings, CalendarValues& calendars) {
    using F = InfoOp;
    constexpr auto range = "System.ArgumentOutOfRangeException";
    constexpr auto missing = "System.ArgumentNullException";
    constexpr auto argument = "System.ArgumentException";
    const auto op = static_cast<F>(call.id);
    const auto first = args.empty() ? 0u : static_cast<uint32_t>(args[0].bits);
    const auto info = [](uint64_t handle) -> Number { return {Kind::DateFormatInfo, handle}; };
    const auto store = [&](State value) -> uint32_t {
        if (states_.size() >= 65536) throw StorageError{7, "date format storage exhausted"};
        states_.push_back(value);
        return static_cast<uint32_t>(states_.size());
    };
    if (op == F::Construct) return info(store({}));
    if (op == F::Instance && first && args.at(0).kind == Kind::DateFormatInfo) return info(first);
    const auto culture_id = op == F::Instance ? first : op == F::Culture ? static_cast<uint32_t>(receiver) : 0u;
    // Non-singleton invariant cultures own distinct format objects. The high
    // bit of a local culture id distinguishes a read-only snapshot.
    if (culture_id >= 0x100u && culture_id <= 0xffffu) {
        const auto existing = culture_formats_.find(culture_id);
        if (existing != culture_formats_.end()) return info(existing->second);
        const auto handle = store({(culture_id & 0x8000u) != 0});
        culture_formats_[culture_id] = handle;
        return info(handle);
    }
    if (op == F::Invariant || op == F::Current || op == F::Instance || op == F::Culture) {
        if (op == F::Culture && !receiver) throw StorageError{6, "System.NullReferenceException"};
        if (!invariant_) invariant_ = store({true});
        return info(invariant_);
    }
    if (op == F::MakeReadOnly) {
        receiver = first;
        if (!receiver) throw DateArgumentError{missing, u"dtfi"};
    }
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    if (receiver > states_.size()) throw StorageError{3, "invalid date format handle"};
    auto& state = states_[static_cast<size_t>(receiver - 1)];
    if (op == F::GetFormat)
        return info(first == static_cast<uint32_t>(Kind::DateFormatInfo) ? receiver : 0);
    if (op == F::Clone) {
        // Name and pattern buffers retain their existing references until
        // a setter replaces them. The calendar has independent mutable state.
        auto copy = state;
        copy.read_only = false;
        if (copy.calendar) copy.calendar = calendars.writable_copy(copy.calendar);
        return info(store(copy));
    }
    if (op == F::MakeReadOnly) {
        if (state.read_only) return info(receiver);
        auto copy = state;
        copy.read_only = true;
        if (copy.calendar) copy.calendar = calendars.read_only_copy(copy.calendar);
        return info(store(copy));
    }

    auto& values = state.values;
    const auto property = [&](F key) { return info_property(key, values, strings); };
    if (call.signature.result.kind == Kind::Void) {
        if (state.read_only) throw StorageError{6, "System.InvalidOperationException"};
        if (op == F::WeekStart || op == F::WeekRule) {
            if (first > (op == F::WeekStart ? 6u : 2u)) throw DateArgumentError{range, u"value"};
            values.at(info_index(op)) = first;
            return {};
        }
        if (op == F::SetPatterns) {
            if (!first) throw DateArgumentError{missing, u"patterns"};
            const auto& list = strings.array(first);
            if (list.empty()) throw DateArgumentError{argument, u"patterns"};
            if (list.size() > max_patterns) throw StorageError{7, "date format count exhausted"};
            for (size_t i = 0; i < list.size(); ++i) {
                if (list[i]) continue;
                const auto index = std::to_string(i);
                throw DateArgumentError{missing, u"patterns[" + std::u16string(index.begin(), index.end()) + u"]"};
            }
            const auto key = info_group(static_cast<char16_t>(args.at(1).bits));
            state.patterns.at(group_index(key)) = first;
            values.at(info_index(key)) = list.front();
            if (key == F::LongDate || key == F::LongTime) values[info_index(F::FullPattern)] = 0;
            return {};
        }
        if (!first) throw DateArgumentError{missing, u"value"};
        if (op == F::Calendar) {
            if (state.calendar == first) return {};
            if (!calendars.localized(first)) throw DateArgumentError{range, u"value"};
            state.calendar = first;
            // Invariant-calendar names and date patterns are calendar data.
            // Clock preferences and the first-week policy survive replacement.
            for (const auto key : {F::Days, F::AbbreviatedDays, F::ShortestDays, F::Months, F::AbbreviatedMonths,
                                   F::AbbreviatedGenitive, F::MonthGenitive, F::FullPattern, F::MonthDay,
                                   F::YearMonth, F::LongDate, F::ShortDate, F::DateSeparator}) {
                values[info_index(key)] = 0;
            }
            for (const auto key : {F::ShortDate, F::LongDate, F::YearMonth}) state.patterns[group_index(key)] = 0;
            return {};
        }
        if (op >= F::Days && op <= F::MonthGenitive) {
            const auto& array = strings.array(first);
            const size_t required = op >= F::Months ? 13 : 7;
            if (array.size() != required) throw DateArgumentError{argument, u"value"};
            for (size_t i = 0; i < (required == 13 ? 12u : 7u); ++i) {
                if (!array[i]) throw DateArgumentError{missing, u"value"};
            }
        }
        if (op == F::LongDate || op == F::LongTime) values[info_index(F::FullPattern)] = 0;
        values.at(info_index(op)) = first;
        return {};
    }

    switch (op) {
    case F::IsReadOnly: return {Kind::I32, state.read_only};
    case F::Calendar:
        if (!state.calendar) state.calendar = calendars.create_default(state.read_only);
        return {Kind::CalendarReference, state.calendar};
    case F::WeekStart: case F::WeekRule: return {Kind::I32, values.at(info_index(op))};
    case F::Era: {
        if (!first) throw DateArgumentError{missing, u"eraName"};
        const View name = strings.text(first);
        const bool known = !compare_char_text(name, u"A.D.", true) || !compare_char_text(name, u"AD", true);
        return {Kind::I32, known ? 1u : UINT32_MAX};
    }
    case F::EraName: case F::ShortEra:
        if (first > 1) throw DateArgumentError{range, u"era"};
        return {Kind::String, strings.create(op == F::EraName ? u"A.D." : u"AD")};
    case F::MonthName: case F::ShortMonth:
        if (!first || first > 13) throw DateArgumentError{range, u"month"};
        return {Kind::String, strings.element(property(op == F::MonthName ? F::Months : F::AbbreviatedMonths),
                                              static_cast<int32_t>(first - 1))};
    case F::DayName: case F::ShortDay: case F::TinyDay: {
        if (first > 6) throw DateArgumentError{range, op == F::TinyDay ? u"dayOfWeek" : u"dayofweek"};
        const auto key = op == F::DayName ? F::Days : op == F::ShortDay ? F::AbbreviatedDays : F::ShortestDays;
        return {Kind::String, strings.element(property(key), static_cast<int32_t>(first))};
    }
    case F::Patterns: {
        const auto format = static_cast<char16_t>(first);
        const View formats = args.empty() ? View(u"dDfFgGmMoOrRstTuUyY") : View(&format, 1);
        return {Kind::StringArray, info_patterns(formats, values, state.patterns, strings)};
    }
    default:
        if (op >= F::Days && op <= F::MonthGenitive) {
            const auto copy = strings.array(property(op));
            return {Kind::StringArray, string_array(strings, copy)};
        }
        return {Kind::String, property(op)};
    }
}

DateFormatSnapshot DateFormatValues::snapshot(uint32_t handle, bool culture, StringPool& strings,
                                              CalendarValues& calendars) {
    uint32_t resolved = handle;
    if (culture || !resolved) {
        if (culture && resolved >= 0x100u && resolved <= 0xffffu) {
            resolved = static_cast<uint32_t>(culture_format(resolved, strings, calendars).bits);
        } else {
            if (!invariant_) {
                if (states_.size() >= 65536) throw StorageError{7, "date format storage exhausted"};
                states_.push_back({true});
                invariant_ = static_cast<uint32_t>(states_.size());
            }
            resolved = invariant_;
        }
    }
    if (!resolved || resolved > states_.size()) throw StorageError{3, "invalid date format handle"};
    auto& state = states_[resolved - 1];
    auto& values = state.values;
    const auto prop = [&](InfoOp key) { return info_property(key, values, strings); };
    DateFormatSnapshot snap{};
    snap.handle = resolved;
    snap.short_date = prop(InfoOp::ShortDate);
    snap.long_date = prop(InfoOp::LongDate);
    snap.month_day = prop(InfoOp::MonthDay);
    snap.year_month = prop(InfoOp::YearMonth);
    snap.date_separator = prop(InfoOp::DateSeparator);
    snap.days = prop(InfoOp::Days);
    snap.abbreviated_days = prop(InfoOp::AbbreviatedDays);
    snap.months = prop(InfoOp::Months);
    snap.abbreviated_months = prop(InfoOp::AbbreviatedMonths);
    snap.genitive_months = prop(InfoOp::MonthGenitive);
    snap.genitive_abbreviated_months = prop(InfoOp::AbbreviatedGenitive);
    snap.era_names = string_array(strings, {strings.create(u"A.D.")});
    snap.calendar_type = 1;
    const auto differs = [&](uint32_t a, uint32_t b) {
        const auto& la = strings.array(a);
        const auto& lb = strings.array(b);
        if (la.size() != lb.size()) return true;
        for (size_t i = 0; i < la.size(); ++i)
            if (!strings.equal(la[i], lb[i])) return true;
        return false;
    };
    snap.format_flags = (differs(snap.months, snap.genitive_months) ||
                         differs(snap.abbreviated_months, snap.genitive_abbreviated_months)) ? 1u : 0u;
    return snap;
}

bool date_only_format_call(const Call& call) {
    if (call.builtin != Builtin::DateValue || call.owner != Type{Kind::DateOnly} || !call.signature.instance)
        return false;
    const auto op = static_cast<Op>(call.id);
    return op == Op::Format || op == Op::TryFormat || op == Op::LongDate || op == Op::ShortDate;
}

bool dto_format_call(const Call& call) {
    const auto op = static_cast<Op>(call.id);
    return call.builtin == Builtin::DateValue && call.owner.kind == Kind::DateTimeOffset &&
           (op == Op::Format || op == Op::TryFormat);
}

DtoFormatSnapshot DateFormatValues::dto_snapshot(uint32_t handle, bool culture,
                                                 StringPool& strings, CalendarValues& calendars) {
    using F = InfoOp;
    const auto store = [&](State value) -> uint32_t {
        if (states_.size() >= 65536) throw StorageError{7, "date format storage exhausted"};
        states_.push_back(value);
        return static_cast<uint32_t>(states_.size());
    };
    uint32_t resolved = 0;
    if (culture) {
        if (handle >= 0x100u && handle <= 0xffffu) {
            const auto existing = culture_formats_.find(handle);
            if (existing != culture_formats_.end()) resolved = existing->second;
            else {
                resolved = store({(handle & 0x8000u) != 0});
                culture_formats_[handle] = resolved;
            }
        } else {
            if (!invariant_) invariant_ = store({true});
            resolved = invariant_;
        }
    } else if (!handle) {
        if (!invariant_) invariant_ = store({true});
        resolved = invariant_;
    } else {
        if (handle > states_.size()) throw StorageError{3, "invalid date format handle"};
        resolved = handle;
    }

    auto& state = states_[static_cast<size_t>(resolved - 1)];
    auto& values = state.values;
    const auto prop = [&](F key) { return info_property(key, values, strings); };

    DtoFormatSnapshot snap{};
    snap.handle = resolved;
    snap.short_date = prop(F::ShortDate);
    snap.long_date = prop(F::LongDate);
    snap.short_time = prop(F::ShortTime);
    snap.long_time = prop(F::LongTime);
    snap.full_pattern = values[info_index(F::FullPattern)];
    snap.month_day = prop(F::MonthDay);
    snap.year_month = prop(F::YearMonth);
    snap.date_separator = prop(F::DateSeparator);
    snap.time_separator = prop(F::TimeSeparator);
    snap.am_designator = prop(F::AM);
    snap.pm_designator = prop(F::PM);
    snap.days = prop(F::Days);
    snap.abbreviated_days = prop(F::AbbreviatedDays);
    snap.months = prop(F::Months);
    snap.abbreviated_months = prop(F::AbbreviatedMonths);
    snap.genitive_months = prop(F::MonthGenitive);
    snap.genitive_abbreviated_months = prop(F::AbbreviatedGenitive);
    snap.era_names = string_array(strings, {strings.create(u"A.D.")});
    snap.calendar_type = state.calendar ? calendars.system(state.calendar) : 1u;

    const auto& months = strings.array(snap.months);
    const auto& gen_months = strings.array(snap.genitive_months);
    const auto& abbr_months = strings.array(snap.abbreviated_months);
    const auto& gen_abbr = strings.array(snap.genitive_abbreviated_months);
    bool use_genitive = false;
    for (size_t i = 0; i < months.size() && i < gen_months.size(); ++i) {
        if (!strings.equal(months[i], gen_months[i])) { use_genitive = true; break; }
    }
    if (!use_genitive) {
        for (size_t i = 0; i < abbr_months.size() && i < gen_abbr.size(); ++i) {
            if (!strings.equal(abbr_months[i], gen_abbr[i])) { use_genitive = true; break; }
        }
    }
    snap.format_flags = use_genitive ? 1u : 0u;
    return snap;
}
