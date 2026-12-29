#ifndef NOVACLR_VM_TYPED_DATE_VALUE_H
#define NOVACLR_VM_TYPED_DATE_VALUE_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

// The top two bits hold DateTimeKind. Ordering and equality compare ticks only.
inline constexpr uint64_t date_tick_mask = (uint64_t{1} << 62) - 1;

bool bind_date_value(const BindingRequest& request, Call& result);
bool bind_date_field(const Module& module, uint32_t token, Call& result);
bool bind_constrained_date(const Module& module, uint32_t token, uint32_t constraint, Call& result);
bool date_constructor(const Call& call);
class StringPool;

// Immutable local ticks and a signed minute offset need more than 64 bits.
// Handles are scoped to the current execution. Zero is default(DateTimeOffset).
struct OffsetValue {
    uint64_t ticks;
    int32_t minutes;
    uint64_t utc_ticks() const;
};
// Preserve the two CoreLib fields. The DateTime inside DateTimeOffset
// stores UTC ticks without DateTimeKind bits. Existing local-time clients
// use get(), while linked field loads observe the validated storage directly.
struct OffsetFields {
    uint64_t date_data;
    int32_t minutes;
};
class OffsetValues {
public:
    OffsetFields fields(uint64_t id) const;
    OffsetValue get(uint64_t id) const;
    Number add(uint64_t ticks, int32_t minutes);
    Number publish(OffsetFields value);
private:
    std::vector<OffsetFields> values_;
};
// Calendar references are local to an execution. See calendar_types.h for
// the exact base/derived token mapping. Only Gregorian has a display type.
class CalendarValues {
public:
    uint32_t system(uint64_t id) const;
    bool read_only(uint64_t id) const;
    bool instance(uint64_t id, uint32_t expected) const;
    int32_t first_era(uint64_t id) const;
    void project_constructor(const Call& call, std::vector<Number>& input) const;
    Number invoke(const Call& call, uint64_t receiver, const std::vector<Number>& args);
    uint32_t create_default(bool read_only);
    uint32_t read_only_copy(uint32_t id);
    uint32_t writable_copy(uint32_t id);
    bool localized(uint32_t id) const;
private:
    struct Gregorian {
        uint32_t type;
        uint32_t year_max;
        bool read_only;
        uint32_t system = 1;
        int adjustment = 0;
    };
    std::vector<Gregorian> values_;
};

struct DateFormatSnapshot {
    uint32_t handle = 0;
    uint32_t short_date = 0;
    uint32_t long_date = 0;
    uint32_t month_day = 0;
    uint32_t year_month = 0;
    uint32_t date_separator = 0;
    uint32_t days = 0;
    uint32_t abbreviated_days = 0;
    uint32_t months = 0;
    uint32_t abbreviated_months = 0;
    uint32_t genitive_months = 0;
    uint32_t genitive_abbreviated_months = 0;
    uint32_t era_names = 0;
    uint32_t calendar_type = 1;
    uint32_t format_flags = 0;
};

// Snapshot of DateTimeFormatInfo state for original CoreLib DateTimeOffset formatting IL.
struct DtoFormatSnapshot {
    uint32_t handle = 0;
    uint32_t short_date = 0;
    uint32_t long_date = 0;
    uint32_t short_time = 0;
    uint32_t long_time = 0;
    uint32_t full_pattern = 0;
    uint32_t month_day = 0;
    uint32_t year_month = 0;
    uint32_t date_separator = 0;
    uint32_t time_separator = 0;
    uint32_t am_designator = 0;
    uint32_t pm_designator = 0;
    uint32_t days = 0;
    uint32_t abbreviated_days = 0;
    uint32_t months = 0;
    uint32_t abbreviated_months = 0;
    uint32_t genitive_months = 0;
    uint32_t genitive_abbreviated_months = 0;
    uint32_t era_names = 0;
    uint32_t calendar_type = 1;
    uint32_t format_flags = 0;
};

// String and array references are handles into the execution's string pool.
// Keep the mutable settings separate from the read-only culture singleton.
class DateFormatValues {
public:
    void capture_culture(uint32_t source, uint32_t target, CalendarValues& calendars);
    Number culture_format(uint64_t receiver, StringPool& strings, CalendarValues& calendars);
    DateFormatSnapshot snapshot(uint32_t handle, bool culture, StringPool& strings, CalendarValues& calendars);
    DtoFormatSnapshot dto_snapshot(uint32_t handle, bool culture, StringPool& strings, CalendarValues& calendars);
    Number invoke(const Call& call, uint64_t receiver, const std::vector<Number>& args,
                  StringPool& strings, CalendarValues& calendars);
    Number property_value(std::string_view name, uint64_t receiver, const std::vector<Number>& args,
                          StringPool& strings, CalendarValues& calendars);
private:
    struct State {
        bool read_only = false;
        uint32_t calendar = 0;
        std::array<uint32_t, 32> values{};
        std::array<uint32_t, 5> patterns{};
    };
    std::vector<State> states_;
    std::map<uint32_t, uint32_t> culture_formats_;
    uint32_t invariant_ = 0;
};
bool fixed_zone_call(const Call& call);
class FixedZones {
public:
    uint32_t new_array(int32_t count);
    uint32_t array_length(uint64_t id) const;
    uint32_t& element(uint64_t id, int32_t index);
    bool same_rule(uint32_t first, uint32_t other) const;
    uint32_t rule_hash(uint64_t id) const;
    uint64_t pack_transition(uint64_t id) const;
    uint32_t restore_transition(uint64_t bits);
    uint32_t zone_display(uint32_t id) const;
    uint32_t zone_hash(uint32_t id, StringPool& strings) const;
    bool zone_equals(uint32_t first, uint32_t other, StringPool& strings) const;
    Number invoke(const Call& call, uint64_t receiver, const std::vector<Number>& args,
                  StringPool& strings, OffsetValues& offsets, std::array<int64_t, 2>& overlap);
private:
    struct Transition {
        uint64_t time;
        int month, week, date, weekday;
        bool fixed;
        int64_t local_ticks(int year) const;
        bool operator==(const Transition& other) const;
    };
    struct Rule {
        uint64_t start, end;
        uint32_t enter, leave;
        int32_t daylight;
        int64_t standard; // BaseUtcOffsetDelta preserves sub-minute ticks.
    };
    struct Zone {
        uint32_t id, display, standard, daylight;
        int32_t minutes;
        uint32_t rules = 0;
        bool disabled = false;
    };
    struct Adjustment {
        int64_t offset; // ticks, including any sub-minute standard adjustment
        bool daylight = false, invalid = false, ambiguous = false;
        int64_t alternate = 0;
    };
    const Transition& transition(uint64_t id) const;
    const Rule& rule(uint64_t id) const;
    const std::vector<uint32_t>& array(uint64_t id) const;
    uint32_t copy_rules(uint64_t id);
    const Zone& zone_at(uint64_t id) const;
    uint32_t store_zone(Zone zone);
    uint32_t system_zone(std::u16string_view id, bool local, StringPool& strings);
    uint32_t resolve_zone(uint32_t id, bool required, StringPool& strings);
    void write_rules(std::u16string& text, const Zone& zone) const;
    uint32_t read_rules(std::u16string_view& source, int32_t minutes);
    bool same_rules(const Zone& first, const Zone& second) const;
    Adjustment adjustment(const Zone& zone, int64_t ticks, bool utc) const;
    Number invoke_rule(const Call& call, uint64_t receiver, const std::vector<Number>& args);
    std::vector<Transition> transitions_;
    std::vector<Rule> rules_;
    std::vector<std::vector<uint32_t>> arrays_;
    uint32_t elements_ = 0;
    std::vector<Zone> zones_;
    uint32_t utc_id_ = 0;
    uint32_t local_id_ = 0;
    std::vector<uint32_t> system_ids_;
};
struct DateArgumentError { const char* type; std::u16string parameter; };
bool legacy_zone_call(const Call& call);
class LegacyZones {
public:
    Number invoke(const Call& call, uint64_t receiver, const std::vector<Number>& args, StringPool& strings);
private:
    struct Changes {
        uint64_t start, end;
        int64_t delta;
        bool active(uint64_t packed) const;
        bool active_utc(uint64_t ticks, int64_t standard, bool& repeated) const;
    };
    std::vector<Changes> changes_;
    uint32_t store(Changes value);
    const Changes& get(uint64_t id) const;
    uint32_t annual(int year);
    struct Local {
        int64_t standard = 0;
        uint32_t standard_name = 0, daylight_name = 0;
    } local_;
    std::map<int, uint32_t> annual_cache_;
    void get_local(StringPool& strings);
};

struct DateText {
    std::u16string_view input;
    std::u16string_view format;
};
bool date_deconstruct(const Call& call);
bool vb_boxed_dates(const Call& call);
bool date_try_format(const Call& call);
bool date_only_format_call(const Call& call);
bool dto_format_call(const Call& call);
bool time_wrap_count(const Call& call);
bool date_type(Kind kind);
Kind date_address(Kind kind);
// Native DateOnly slots hold midnight ticks. CoreLib stores a UInt32 day index.
uint32_t date_only_storage(uint64_t ticks);
uint64_t date_only_ticks(uint32_t days);
std::array<Number, 5> date_components(Number value, size_t count, const OffsetValues& offsets);
bool json_date(std::string_view input, Kind type, Number& result, OffsetValues& offsets);
std::u16string date_output(Number value, std::u16string_view format, const OffsetValues& offsets);
bool date_utf8_input(std::u16string_view input, char16_t format, Kind kind, Number& result, OffsetValues& offsets);
Number date_value(const Call& call, Number receiver, const std::vector<Number>& args,
                  StringPool& strings, Number& parsed, DateText text, OffsetValues& offsets);
Number date_field(const Call& call);
uint64_t gregorian_midnight(int year, int month, int day);
bool parse_numeric_datetime(std::u16string_view text, uint64_t& ticks);
uint64_t date_utc_clock();
bool date_elapsed(uint64_t value);
bool date_http_utc(std::u16string_view input, uint64_t& value);

}  // namespace novaclr::vm::typed
#endif
