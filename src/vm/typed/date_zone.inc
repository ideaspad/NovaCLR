// TimeZoneInfo handles are scoped to an invocation, including cached system snapshots.
namespace {
enum class ZoneOp : uint32_t {
    Utc = 256, Create, FromText, ToText, Id, Display, Standard, Daylight, BaseOffset, Iana,
    SupportsDst, SameRules, Equal, Offset, Ambiguous, Invalid, Dst, Convert, FromUtc, ToUtc, GetRules, Overlap,
    Local, Clear, Find, TryFind, ConvertId, ClockUtc, ClockLocal, Timestamp, Frequency, Elapsed,
    Fixed, Floating, DayOfWeek, Day, Month, Week, Time, IsFixed, EqualTransition, NotEqualTransition,
    TransitionHash, NewRule, Start, Finish, Enter, Leave, BaseDelta, DaylightDelta, RuleEqual, RuleHash
};
struct ZoneMethod {
    std::string_view name;
    ZoneOp op;
    bool instance;
    Tag output;
    Tag args[7] = {};
};
constexpr ZoneMethod provider_methods[] = {
    {"GetUtcNow", ZoneOp::ClockUtc, true, OffsetDate},
    {"GetLocalNow", ZoneOp::ClockLocal, true, OffsetDate},
    {"get_LocalTimeZone", ZoneOp::Local, true, ZoneInfo},
    {"get_TimestampFrequency", ZoneOp::Frequency, true, Long},
    {"GetTimestamp", ZoneOp::Timestamp, true, Long},
    {"GetElapsedTime", ZoneOp::Elapsed, true, Interval, {Long}},
    {"GetElapsedTime", ZoneOp::Elapsed, true, Interval, {Long, Long}},
};
constexpr ZoneMethod zone_methods[] = {
    {"get_Utc", ZoneOp::Utc, false, ZoneInfo},
    {"get_Local", ZoneOp::Local, false, ZoneInfo},
    {"ClearCachedData", ZoneOp::Clear, false, Void},
    {"FindSystemTimeZoneById", ZoneOp::Find, false, ZoneInfo, {String}},
    {"TryFindSystemTimeZoneById", ZoneOp::TryFind, false, Boolean, {String, OutZone}},
    {"ConvertTimeBySystemTimeZoneId", ZoneOp::ConvertId, false, Date, {Date, String}},
    {"ConvertTimeBySystemTimeZoneId", ZoneOp::ConvertId, false, Date, {Date, String, String}},
    {"ConvertTimeBySystemTimeZoneId", ZoneOp::ConvertId, false, OffsetDate, {OffsetDate, String}},
    {"CreateCustomTimeZone", ZoneOp::Create, false, ZoneInfo, {String, Interval, String, String}},
    {"CreateCustomTimeZone", ZoneOp::Create, false, ZoneInfo, {String, Interval, String, String, String, RuleArrayTag}},
    {"CreateCustomTimeZone", ZoneOp::Create, false, ZoneInfo, {String, Interval, String, String, String, RuleArrayTag, Boolean}},
    {"GetAdjustmentRules", ZoneOp::GetRules, true, RuleArrayTag},
    {"GetAmbiguousTimeOffsets", ZoneOp::Overlap, true, IntervalArrayTag, {Date}},
    {"GetAmbiguousTimeOffsets", ZoneOp::Overlap, true, IntervalArrayTag, {OffsetDate}},
    {"FromSerializedString", ZoneOp::FromText, false, ZoneInfo, {String}},
    {"ToSerializedString", ZoneOp::ToText, true, String},
    {"get_Id", ZoneOp::Id, true, String},
    {"get_DisplayName", ZoneOp::Display, true, String},
    {"get_StandardName", ZoneOp::Standard, true, String},
    {"get_DaylightName", ZoneOp::Daylight, true, String},
    {"get_BaseUtcOffset", ZoneOp::BaseOffset, true, Interval},
    {"get_HasIanaId", ZoneOp::Iana, true, Boolean},
    {"get_SupportsDaylightSavingTime", ZoneOp::SupportsDst, true, Boolean},
    {"HasSameRules", ZoneOp::SameRules, true, Boolean, {ZoneInfo}},
    {"Equals", ZoneOp::Equal, true, Boolean, {ZoneInfo}},
    {"GetUtcOffset", ZoneOp::Offset, true, Interval, {Date}},
    {"GetUtcOffset", ZoneOp::Offset, true, Interval, {OffsetDate}},
    {"IsAmbiguousTime", ZoneOp::Ambiguous, true, Boolean, {Date}},
    {"IsAmbiguousTime", ZoneOp::Ambiguous, true, Boolean, {OffsetDate}},
    {"IsInvalidTime", ZoneOp::Invalid, true, Boolean, {Date}},
    {"IsDaylightSavingTime", ZoneOp::Dst, true, Boolean, {Date}},
    {"IsDaylightSavingTime", ZoneOp::Dst, true, Boolean, {OffsetDate}},
    {"ConvertTime", ZoneOp::Convert, false, Date, {Date, ZoneInfo}},
    {"ConvertTime", ZoneOp::Convert, false, Date, {Date, ZoneInfo, ZoneInfo}},
    {"ConvertTime", ZoneOp::Convert, false, OffsetDate, {OffsetDate, ZoneInfo}},
    {"ConvertTimeFromUtc", ZoneOp::FromUtc, false, Date, {Date, ZoneInfo}},
    {"ConvertTimeToUtc", ZoneOp::ToUtc, false, Date, {Date}},
    {"ConvertTimeToUtc", ZoneOp::ToUtc, false, Date, {Date, ZoneInfo}},
};

constexpr ZoneMethod transition_methods[] = {
    {"CreateFixedDateRule", ZoneOp::Fixed, false, TransitionTag, {Date, Int, Int}},
    {"CreateFloatingDateRule", ZoneOp::Floating, false, TransitionTag, {Date, Int, Int, Weekday}},
    {"get_DayOfWeek", ZoneOp::DayOfWeek, true, Weekday},
    {"get_Day", ZoneOp::Day, true, Int},
    {"get_Month", ZoneOp::Month, true, Int},
    {"get_Week", ZoneOp::Week, true, Int},
    {"get_TimeOfDay", ZoneOp::Time, true, Date},
    {"get_IsFixedDateRule", ZoneOp::IsFixed, true, Boolean},
    {"Equals", ZoneOp::EqualTransition, true, Boolean, {TransitionTag}},
    {"Equals", ZoneOp::EqualTransition, true, Boolean, {Object}},
    {"op_Equality", ZoneOp::EqualTransition, false, Boolean, {TransitionTag, TransitionTag}},
    {"op_Inequality", ZoneOp::NotEqualTransition, false, Boolean, {TransitionTag, TransitionTag}},
    {"GetHashCode", ZoneOp::TransitionHash, true, Int},
};
constexpr ZoneMethod rule_methods[] = {
    {"CreateAdjustmentRule", ZoneOp::NewRule, false, RuleTag, {Date, Date, Interval, TransitionTag, TransitionTag}},
    {"CreateAdjustmentRule", ZoneOp::NewRule, false, RuleTag, {Date, Date, Interval, TransitionTag, TransitionTag, Interval}},
    {"get_DateStart", ZoneOp::Start, true, Date},
    {"get_DateEnd", ZoneOp::Finish, true, Date},
    {"get_DaylightTransitionStart", ZoneOp::Enter, true, TransitionTag},
    {"get_DaylightTransitionEnd", ZoneOp::Leave, true, TransitionTag},
    {"get_BaseUtcOffsetDelta", ZoneOp::BaseDelta, true, Interval},
    {"get_DaylightDelta", ZoneOp::DaylightDelta, true, Interval},
    {"Equals", ZoneOp::RuleEqual, true, Boolean, {RuleTag}},
    {"GetHashCode", ZoneOp::RuleHash, true, Int},
};

bool bind_fixed_zone(const BindingRequest& request, Call& result, Kind type) {
    const auto candidates = type == Kind::TaskService ? provider_methods :
                         type == Kind::ZoneTransition ? transition_methods :
                         type == Kind::ZoneRule ? rule_methods : zone_methods;
    const auto length = type == Kind::TaskService ? std::size(provider_methods) :
                        type == Kind::ZoneTransition ? std::size(transition_methods) :
                        type == Kind::ZoneRule ? std::size(rule_methods) : std::size(zone_methods);
    for (size_t n = 0; n < length; ++n) {
        const auto& method = candidates[n];
        if (method.name != request.name) continue;
        uint8_t count = 0;
        while (count < std::size(method.args) && method.args[count] != End) ++count;
        auto sig = request.shape;
        const auto matches = [&](Tag tag) {
            if (tag != TransitionTag && tag != RuleTag && tag != RuleArrayTag) return match(sig, tag);
            if (tag == RuleArrayTag && !sig.take({0x1d})) return false;
            uint32_t token;
            return sig.take({static_cast<uint8_t>(tag == TransitionTag ? 0x11 : 0x12)}) &&
                sig.type_ref(token) && nested_zone_type(request.module, token & 0xffffff) ==
                    (tag == TransitionTag ? Kind::ZoneTransition : Kind::ZoneRule);
        };
        if (!sig.take({static_cast<uint8_t>(method.instance ? 0x20 : 0), count}) ||
            !matches(method.output)) continue;
        uint8_t i = 0;
        while (i < count && matches(method.args[i])) ++i;
        if (i != count || !sig.end()) continue;
        const auto owner = type == Kind::TaskService ? Type{type, 1} : method.instance ? Type{type} : Type{};
        result = {{stack_type(method.output), {}, method.instance}, owner,
                  request.token, Builtin::CalendarInstance, static_cast<uint32_t>(method.op)};
        for (i = 0; i < count; ++i) result.signature.parameters.push_back(stack_type(method.args[i]));
        return true;
    }
    return false;
}

constexpr View zone_escaped = u"\\;[]";
constexpr int64_t zone_minute = 600000000;
[[noreturn]] void invalid_zone_text() {
    throw StorageError{6, "System.Runtime.Serialization.SerializationException"};
}
std::u16string zone_field(View& source) {
    std::u16string text;
    while (!source.empty()) {
        auto c = source.front();
        source.remove_prefix(1);
        if (c == u';') return text;
        if (c == u'[' || c == u']' || c == 0) invalid_zone_text();
        if (c == u'\\') {
            if (source.empty() || zone_escaped.find(source.front()) == View::npos) invalid_zone_text();
            c = source.front();
            source.remove_prefix(1);
        }
        text.push_back(c);
    }
    invalid_zone_text();
}

int32_t zone_field_minutes(View text) {
    const bool negative = !text.empty() && text.front() == u'-';
    if (negative || (!text.empty() && text.front() == u'+')) text.remove_prefix(1);
    if (text.empty()) invalid_zone_text();
    int32_t value = 0;
    for (const auto c : text) {
        if (c < u'0' || c > u'9') invalid_zone_text();
        value = value * 10 + (c - u'0');
        if (value > 840) invalid_zone_text();
    }
    return negative ? -value : value;
}

void write_zone_field(std::u16string& text, View value) {
    for (const auto c : value) {
        if (zone_escaped.find(c) != View::npos) text.push_back(u'\\');
        text.push_back(c);
    }
    text.push_back(u';');
}
}  // namespace

#include "vm/typed/date_zone_rules.inc"
#include "vm/typed/date_zone_text.inc"
#include "vm/typed/date_zone_system.inc"

bool fixed_zone_call(const Call& call) {
    return call.builtin == Builtin::CalendarInstance && call.id >= static_cast<uint32_t>(ZoneOp::Utc) &&
           call.id <= static_cast<uint32_t>(ZoneOp::RuleHash);
}

Number FixedZones::invoke(const Call& call, uint64_t receiver, const std::vector<Number>& args,
                          StringPool& strings, OffsetValues& offsets, std::array<int64_t, 2>& overlap) {
    using Z = ZoneOp;
    const auto op = static_cast<Z>(call.id);
    if (op >= Z::Fixed) return invoke_rule(call, receiver, args);
    constexpr auto missing = "System.ArgumentNullException";
    constexpr auto argument = "System.ArgumentException";
    const auto id = [&](size_t index) { return static_cast<uint32_t>(args.at(index).bits); };
    if (call.owner.kind == Kind::TaskService) {
        if (!receiver) throw StorageError{6, "System.NullReferenceException"};
        if (op != Z::Local) return provider_value(op, args, offsets);
    }
    if (op == Z::Clear) {
        local_id_ = 0;
        system_ids_.clear();
        return {};
    }
    if (op == Z::Utc) {
        if (!utc_id_) utc_id_ = store_zone({strings.create(u"UTC"), 0, 0, 0, 0});
        return {Kind::DateZoneInfo, utc_id_};
    }
    if (op == Z::Local) return {Kind::DateZoneInfo, system_zone({}, true, strings)};
    if (op == Z::Find || op == Z::TryFind)
        return {Kind::DateZoneInfo, resolve_zone(id(0), op == Z::Find, strings)};
    if (op == Z::ConvertId) {
        auto converted = args;
        for (size_t i = 1; i < args.size(); ++i) {
            auto handle = resolve_zone(id(i), true, strings);
            if (i == 1 && args.size() == 3 && (args[0].bits >> 62) >= 2) {
                const auto local = system_zone({}, true, strings);
                if (!compare_char_text(strings.text(zone_at(local).id), strings.text(id(i)), true)) handle = local;
            }
            converted[i] = {Kind::DateZoneInfo, handle};
        }
        auto conversion = call;
        conversion.id = static_cast<uint32_t>(Z::Convert);
        return invoke(conversion, 0, converted, strings, offsets, overlap);
    }
    if (op == Z::Create) {
        if (!id(0)) throw DateArgumentError{missing, u"id"};
        if (strings.text(id(0)).empty()) throw DateArgumentError{argument, u"id"};
        const auto ticks = static_cast<int64_t>(args.at(1).bits);
        if (ticks < -840 * zone_minute || ticks > 840 * zone_minute)
            throw DateArgumentError{"System.ArgumentOutOfRangeException", u"baseUtcOffset"};
        if (ticks % zone_minute) throw DateArgumentError{argument, u"baseUtcOffset"};
        const auto display = id(2) ? id(2) : strings.create(u"");
        const auto standard = id(3) ? id(3) : strings.create(u"");
        Zone zone{id(0), display, standard, standard, static_cast<int32_t>(ticks / zone_minute)};
        if (args.size() > 4) {
            const bool disabled = args.size() == 7 && id(6);
            zone.daylight = !disabled && id(4) ? id(4) : strings.create(u"");
            if (id(5) && array_length(id(5))) {
                constexpr auto invalid = "System.InvalidTimeZoneException";
                const Rule* previous = nullptr;
                for (const auto handle : array(id(5))) {
                    if (!handle) throw StorageError{6, invalid};
                    const auto& r = rule(handle);
                    if (previous && (r.start & date_tick_mask) <= (previous->end & date_tick_mask))
                        throw StorageError{6, invalid};
                    const auto offset = ticks + r.daylight * zone_minute;
                    if (r.standard > 840 * zone_minute - offset || r.standard < -840 * zone_minute - offset)
                        throw StorageError{6, invalid};
                    previous = &r;
                }
                zone.rules = copy_rules(id(5));
                zone.disabled = disabled;
            }
        }
        return {Kind::DateZoneInfo, store_zone(zone)};
    }
    if (op == Z::FromText) {
        if (!id(0)) throw DateArgumentError{missing, u"source"};
        View source = strings.text(id(0));
        if (source.empty()) throw DateArgumentError{argument, u"source"};
        auto name = zone_field(source);
        if (name.empty()) invalid_zone_text();
        const auto minutes = zone_field_minutes(zone_field(source));
        auto display = zone_field(source);
        auto standard = zone_field(source);
        auto daylight = zone_field(source);
        const auto rules = read_rules(source, minutes);
        if (source != u";") invalid_zone_text();
        return {Kind::DateZoneInfo, store_zone({strings.create(name), strings.create(display),
                 strings.create(standard), strings.create(daylight), minutes, rules})};
    }
    if (op == Z::Convert || op == Z::FromUtc || op == Z::ToUtc) {
        const auto value = args.at(0);
        const bool instant = value.kind == Kind::DateTimeOffset;
        const auto kind = value.bits >> 62;
        const bool explicit_source = args.size() == 3 || (op == Z::ToUtc && args.size() == 2);
        const auto destination = op == Z::ToUtc ? 0u : id(args.size() - 1);
        if (explicit_source && !id(1)) throw DateArgumentError{missing, u"sourceTimeZone"};
        if (op != Z::ToUtc && !destination) throw DateArgumentError{missing, u"destinationTimeZone"};
        auto source = explicit_source ? id(1) : 0u;
        const bool from_utc = op == Z::FromUtc || (!explicit_source && kind == 1) || (source && source == utc_id_);
        const bool to_utc = op == Z::ToUtc || destination == utc_id_;
        if (!instant && ((kind == 1 && !from_utc) ||
            (kind >= 2 && ((explicit_source && source != local_id_) || op == Z::FromUtc))))
            throw DateArgumentError{argument, u"sourceTimeZone"};
        const auto ticks = instant ? offsets.get(value.bits).utc_ticks() : value.bits & date_tick_mask;
        int64_t from = 0;
        if (!instant && !from_utc) {
#if defined(_WIN32)
            if (!source) source = system_zone({}, true, strings);
#endif
            if (source) {
                const auto local = adjustment(zone_at(source), static_cast<int64_t>(ticks), false);
                if (local.invalid) throw DateArgumentError{argument, u"dateTime"};
                from = kind == 3 && local.ambiguous ? local.alternate : local.offset;
            } else {
                from = parsed_local_minutes(ticks) * zone_minute;
            }
        }
        const auto utc_ticks = static_cast<int64_t>(ticks) - from;
        const auto target = to_utc ? Adjustment{} : adjustment(zone_at(destination), utc_ticks, true);
        const auto to = target.offset;
        // Even with opposite extreme offsets the sum is below INT64_MAX.
        const auto shifted = utc_ticks + to;
        const auto clamped = std::clamp(shifted, int64_t{0}, static_cast<int64_t>(last));
        const auto wall = static_cast<uint64_t>(clamped);
        if (instant) {
            if (clamped != shifted) return offsets.add(wall, 0);
            if (to % zone_minute) throw DateArgumentError{argument, u"offset"};
            if (to < -840 * zone_minute || to > 840 * zone_minute)
                throw DateArgumentError{"System.ArgumentOutOfRangeException", u"offset"};
            return offsets.add(wall, static_cast<int32_t>(to / zone_minute));
        }
        if (!to_utc && destination == local_id_) {
            const auto tag = target.ambiguous && target.daylight ? 3u : 2u;
            return {Kind::DateTime, wall | (static_cast<uint64_t>(tag) << 62)};
        }
        return {Kind::DateTime, pack(wall, to_utc ? 1 : 0)};
    }
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    const auto& zone = zone_at(receiver);
    // Localized UTC names are platform resources, unlike custom names.
    if ((!zone.display && (op == Z::Display || op == Z::ToText)) ||
        (!zone.standard && (op == Z::Standard || op == Z::Daylight)))
        unsupported();
    switch (op) {
    case Z::Id: return {Kind::String, zone.id};
    case Z::Display: return {Kind::String, zone.display};
    case Z::Standard: return {Kind::String, zone.standard};
    case Z::Daylight: return {Kind::String, zone.daylight};
    case Z::BaseOffset: return {Kind::TimeSpan, static_cast<uint64_t>(zone.minutes * zone_minute)};
    case Z::GetRules: return {Kind::ZoneRuleArray, copy_rules(zone.rules)};
    case Z::Iana: return {Kind::I32, receiver == utc_id_};
    case Z::SupportsDst: return {Kind::I32, zone.rules && !zone.disabled};
    case Z::Offset: case Z::Ambiguous: case Z::Invalid: case Z::Dst: case Z::Overlap: {
        const auto value = args.at(0);
        const bool instant = value.kind == Kind::DateTimeOffset;
        const auto kind = value.bits >> 62;
        const bool local = !instant && kind >= 2 && receiver == local_id_;
        if (op == Z::Invalid && kind && !local) return {Kind::I32, 0};
        if (zone.disabled && (op == Z::Ambiguous || op == Z::Dst)) return {Kind::I32, 0};
        const auto ticks = instant ? offsets.get(value.bits).utc_ticks() : value.bits & date_tick_mask;
        const auto from = zone.rules && !instant && kind >= 2 && !local ? parsed_local_minutes(ticks) : 0;
        auto a = adjustment(zone, static_cast<int64_t>(ticks) - from * zone_minute, instant || (kind && !local));
        if (local && kind == 3 && a.ambiguous) {
            std::swap(a.offset, a.alternate);
            a.daylight = true;
        }
        if (op == Z::Overlap) {
            if (zone.disabled || !a.ambiguous)
                throw DateArgumentError{argument, instant ? u"dateTimeOffset" : u"dateTime"};
            overlap = {std::min(a.offset, a.alternate), std::max(a.offset, a.alternate)};
            return {Kind::TimeSpanArray, 0};
        }
        if (op == Z::Offset) return {Kind::TimeSpan, static_cast<uint64_t>(a.offset)};
        return {Kind::I32, op == Z::Ambiguous ? a.ambiguous : op == Z::Invalid ? a.invalid : a.daylight};
    }
    case Z::SameRules: case Z::Equal: {
        if (!id(0)) {
            if (op == Z::SameRules) throw DateArgumentError{missing, u"other"};
            return {Kind::I32, 0};
        }
        return {Kind::I32, op == Z::SameRules ? same_rules(zone, zone_at(id(0))) :
            zone_equals(static_cast<uint32_t>(receiver), id(0), strings)};
    }
    case Z::ToText: {
        std::u16string text;
        write_zone_field(text, strings.text(zone.id));
        const auto minutes = std::to_string(zone.minutes);
        text.append(minutes.begin(), minutes.end()).push_back(u';');
        write_zone_field(text, strings.text(zone.display));
        write_zone_field(text, strings.text(zone.standard));
        write_zone_field(text, strings.text(zone.daylight));
        write_rules(text, zone);
        text.push_back(u';');
        return {Kind::String, strings.create(text)};
    }
    default: throw StorageError{3, "invalid zone operation"};
    }
}
