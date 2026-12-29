// Count SQL ticks (1/300 s) from Gregorian day zero. The public DayTicks
// epoch is 1900-01-01, so this representation also sorts pre-1900 values.
namespace stamp {

constexpr uint64_t day = 25920000;
constexpr uint64_t native_day = 864000000000;
constexpr uint64_t epoch = 693595;
constexpr uint64_t minimum = (epoch - 53690) * day;
constexpr uint64_t maximum = (epoch + 2958464) * day - 1;
constexpr uint64_t native_max = 3155378975999999999;
[[noreturn]] inline void invalid() { throw StorageError{6, "System.Data.SqlTypes.SqlTypeException"}; }

inline Cell checked(uint64_t ticks) {
    if (ticks < minimum || ticks > maximum) fixed::overflow();
    return scalar(ticks);
}

inline Cell constant(const Call& call) {
    const auto field = static_cast<FieldId>(call.id);
    if (field == FieldId::Null) return {};
    return scalar(field == FieldId::Maximum ? maximum : minimum);
}

inline uint64_t to_native(uint64_t ticks) {
    // SQL values convert back to DateTime at millisecond resolution.
    const auto milliseconds = (ticks % day * 10 + 1) / 3;
    return ticks / day * native_day + milliseconds * 10000;
}

inline Cell from_native(uint64_t ticks) {
    ticks &= date_tick_mask;
    if (ticks == native_max) return scalar(maximum);
    if (ticks < to_native(minimum) || ticks > native_max) invalid();
    return checked(ticks / native_day * day + (ticks % native_day * 3 + 50000) / 100000);
}

inline Cell add(Cell a, Cell interval, bool subtract) {
    const auto ticks = to_native(a.value.bits);
    const auto delta = subtract ? 0 - interval.value.bits : interval.value.bits;
    const auto amount = currency::magnitude(delta);
    if (amount > (delta & currency::sign ? ticks : native_max - ticks))
        throw StorageError{6, "System.ArgumentOutOfRangeException"};
    return from_native(ticks + delta);
}

inline Cell construct(const Cell* args, size_t count) {
    const auto part = [&](size_t index) { return fixed::signed_word(fixed::low(args[index])); };
    if (count == 1) return from_native(args[0].value.bits);
    if (count == 2) {
        if (part(0) < -53690 || part(0) > 2958463 || fixed::low(args[1]) >= day) fixed::overflow();
        return checked(static_cast<uint64_t>(part(0) + static_cast<int32_t>(epoch)) * day + fixed::low(args[1]));
    }
    if (part(0) < 1753 || part(0) > 9999 || part(1) < 1 || part(1) > 12 ||
        part(2) < 1 || part(2) > 31) invalid();
    uint64_t date;
    try { date = gregorian_midnight(part(0), part(1), part(2)) / native_day; }
    catch (const DateArgumentError&) { invalid(); }
    catch (const StorageError& error) { if (error.status == 6) invalid(); throw; }
    uint32_t time = 0;
    if (count >= 6) {
        if (fixed::low(args[3]) >= 24 || fixed::low(args[4]) >= 60 || fixed::low(args[5]) >= 60) invalid();
        time = ((fixed::low(args[3]) * 60 + fixed::low(args[4])) * 60 + fixed::low(args[5])) * 300;
    }
    if (count == 7) {
        // The Int32 overload's final parameter is microseconds. The Double
        // overload is milliseconds and can carry into the following day.
        const auto ms = args[6].value.kind == Kind::F64 ? fixed::floating_value(args[6]) : part(6) / 1000.0;
        if (!(ms >= 0 && ms < 1000)) invalid();
        time += static_cast<uint32_t>(ms * 0.3 + 0.5);
    }
    return checked(date * day + time);
}

inline Cell parse(std::u16string_view text) {
    if (text.size() > 1048576) throw StorageError{7, "SQL timestamp input limit"};
    while (!text.empty() && std::u16string_view(u" \t\r\n").find(text.front()) != std::u16string_view::npos)
        text.remove_prefix(1);
    // Normalize M/d/yyyy to the fixed-width invariant parser.
    std::u16string padded;
    const auto first = text.find(u'/');
    if (first == 1 || first == 2) {
        const auto second = text.find(u'/', first + 1);
        if (second == first + 2 || second == first + 3) {
            if (first == 1) padded.push_back(u'0');
            padded.append(text.substr(0, first + 1));
            if (second == first + 2) padded.push_back(u'0');
            padded.append(text.substr(first + 1));
            text = padded;
        }
    }
    uint64_t ticks = 0;
    if (!parse_numeric_datetime(text, ticks)) fixed::format_error();
    return from_native(ticks);
}

}  // namespace stamp
