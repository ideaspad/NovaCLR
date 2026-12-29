namespace {
enum Hint : int32_t {
    Escaped = 1, NoEffect, SideEffect, Success,
    Range = -55, Literal, Unavailable, Prompt, Invalid,
    Letter = -4, Digit, Alphanumeric, Ascii
};

bool valid_char(char16_t c) {
    if (c < 128) return c >= u' ' && c <= u'~';
    const auto category = char_value(CharOp::GetUnicodeCategory, c);
    return category <= 4 || category == 8 || (category >= 18 && category <= 28);
}

bool edit_token(char16_t c) { return std::u16string_view(u"09#L?Aa&C").find(c) != std::u16string_view::npos; }
bool required(char16_t c) { return c == u'0' || c == u'L' || c == u'A' || c == u'&'; }
[[noreturn]] void limit() { throw StorageError{7, "masked text limit"}; }

}  // namespace

void Provider::parse(std::u16string_view pattern) {
    if (pattern.empty()) throw ArgumentError{"System.ArgumentException", u"mask"};
    if (pattern.size() > 16384) limit();
    char16_t shift = u'|';
    bool escaped = false;
    for (const auto c : pattern) {
        if (!valid_char(c)) argument();
        if (!escaped) {
            if (c == u'\\') { escaped = true; continue; }
            if (c == u'<' || c == u'>' || c == u'|') { shift = c; continue; }
        }
        const bool editable = !escaped && edit_token(c);
        // The VM currently exposes the invariant culture. Its date, time,
        // group and decimal separators match their corresponding mask tokens.
        const char16_t value = !escaped && c == u'$' ? u'\u00a4' : c;
        cells.push_back({c, value, shift, editable, false});
        escaped = false;
    }
}

int32_t Provider::find(Op op, int32_t low, int32_t high, bool forward) const {
    low = std::max(0, low);
    high = std::min(size() - 1, high);
    if (low > high) return -1;
    for (auto i = forward ? low : high; i >= low && i <= high; i += forward ? 1 : -1) {
        const auto& cell = cells[i];
        if (!cell.editable) {
            if (op == Op::LiteralFrom || op == Op::LiteralRange) return i;
        } else if (op == Op::EditFrom || op == Op::EditRange ||
                   (cell.assigned && (op == Op::AssignedFrom || op == Op::AssignedRange)) ||
                   (!cell.assigned && (op == Op::FreeFrom || op == Op::FreeRange))) return i;
    }
    return -1;
}

std::u16string Provider::render(bool hide, bool include_prompt, bool include_literals,
                                int32_t start, int32_t length) const {
    std::u16string rendered;
    start = std::max(0, start);
    if (length <= 0 || start >= size()) return rendered;
    auto end = start + std::min(size() - start, length);
    if (!include_prompt) {
        while (end > start) {
            const auto& cell = cells[end - 1];
            if (cell.assigned || (!cell.editable && include_literals)) break;
            --end;
        }
    }
    for (auto i = start; i < end; ++i) {
        const auto& cell = cells[i];
        if (!cell.editable) {
            if (include_literals) rendered.push_back(cell.value);
        } else if (!cell.assigned) rendered.push_back(include_prompt ? prompt : u' ');
        else rendered.push_back(hide && password ? password : cell.value);
    }
    return rendered;
}

bool Provider::escape(char16_t c, const Cell& cell) const {
    if (!cell.editable) return skip && c == cell.value;
    return (reset_prompt && c == prompt) || (reset_space && c == u' ');
}

int32_t Provider::test(char16_t c, const Cell& cell) const {
    if (!valid_char(c)) return Invalid;
    if (escape(c, cell)) return cell.assigned ? SideEffect : Escaped;
    if (!cell.editable) return Literal;
    if (c == prompt && !allow_prompt) return Prompt;
    const bool digit = char_value(CharOp::IsDigit, c) != 0;
    const bool letter = char_value(CharOp::IsLetter, c) != 0;
    const bool optional_space = !required(cell.token) && c == u' ';
    switch (cell.token) {
    case u'0': case u'9': case u'#':
        if (!digit && !optional_space && !(cell.token == u'#' && (c == u'+' || c == u'-'))) return Digit;
        break;
    case u'L': case u'?':
        if (!letter && !optional_space) return Letter;
        if (ascii && (c >= 128 || !letter)) return Ascii;
        break;
    case u'A': case u'a':
        if (!digit && !letter && !optional_space) return Alphanumeric;
        if (ascii && (c >= 128 || optional_space)) return Ascii;
        break;
    default:
        if (ascii && (c >= 128 || (c == u' ' && !optional_space))) return Ascii;
        break;
    }
    return cell.assigned && cell.value == c ? NoEffect : Success;
}
