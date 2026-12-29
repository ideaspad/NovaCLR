// The JSON ISO profile has a fixed Gregorian layout. Resolve local offsets
// only after validating the entire token, as in the other date parsers.
bool json_date(std::string_view input, Kind type, Number& result, OffsetValues& offsets) {
    result = {type, 0};
    const auto consume = [&](char c) {
        if (input.empty() || input.front() != c) return false;
        input.remove_prefix(1);
        return true;
    };
    const auto digit = [&] { return !input.empty() && input.front() >= '0' && input.front() <= '9'; };
    const auto read = [&](unsigned count, int& value) {
        value = 0;
        while (count--) {
            if (!digit()) return false;
            value = value * 10 + input.front() - '0';
            input.remove_prefix(1);
        }
        return true;
    };
    int year, month, day_number;
    if (!read(4, year) || year == 0 || !consume('-') || !read(2, month) || month < 1 || month > 12 ||
        !consume('-') || !read(2, day_number) || day_number < 1 || day_number > month_days(year, month))
        return false;
    uint64_t ticks = midnight(year, month, day_number);
    bool universal = false, numeric = false;
    int zone = 0;
    if (!input.empty()) {
        int hour, minute, seconds = 0;
        if (!consume('T') || !read(2, hour) || hour > 23 || !consume(':') || !read(2, minute) || minute > 59)
            return false;
        if (consume(':')) {
            if (!read(2, seconds) || seconds > 59) return false;
            if (consume('.')) {
                if (!digit()) return false;
                uint64_t factor = second / 10;
                unsigned length = 0;
                while (digit()) {
                    if (++length > 16) return false;
                    ticks += static_cast<uint64_t>(input.front() - '0') * factor;
                    factor /= 10;
                    input.remove_prefix(1);
                }
            }
        }
        ticks += static_cast<uint64_t>((hour * 60 + minute) * 60 + seconds) * second;
        universal = consume('Z');
        if (!universal && !input.empty()) {
            numeric = true;
            const bool negative = consume('-');
            int hours, minutes = 0;
            if ((!negative && !consume('+')) || !read(2, hours) || hours > 14 ||
                (consume(':') && (!read(2, minutes) || minutes > 59))) return false;
            zone = hours * 60 + minutes;
            if (zone > 840) return false;
            if (negative) zone = -zone;
        }
        if (!input.empty()) return false;
    }
    if (type == Kind::DateTimeOffset && !universal && !numeric) zone = parsed_local_minutes(ticks);
    const auto instant = OffsetValue{ticks, zone}.utc_ticks();
    if (instant > last) return false;
    if (type == Kind::DateTimeOffset) result = offsets.add(ticks, zone);
    else result = {Kind::DateTime, numeric ? pack(local_ticks(instant), 2) : pack(ticks, universal ? 1 : 0)};
    return true;
}
