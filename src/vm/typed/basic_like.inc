    // A star records one restart point. Retry only that latest star, never
    // recurse, and charge every pattern/character-class step to a finite budget.
    static bool like_match(std::u16string_view input, std::u16string_view pattern,
                           bool insensitive, bool legacy, bool null_input) {
        if (insensitive) {
            require_ascii(input);
            require_ascii(pattern);
        }
        const auto fold = [insensitive](char16_t ch) {
            return insensitive && ch >= u'A' && ch <= u'Z' ? static_cast<char16_t>(ch + 32) : ch;
        };
        size_t budget = 1u << 20;
        const auto charge = [&] {
            if (!budget) throw StorageError{7, "VB Like evaluation limit"};
            --budget;
        };
        size_t i = 0, p = 0, retry = pattern.npos, consumed = 0;
        while (true) {
            charge();
            if (p == pattern.size() && i == input.size()) return true;
            if (p < pattern.size() && pattern[p] == u'*') {
                if (null_input && legacy) throw StorageError{6, "System.NullReferenceException"};
                if (legacy && i > input.size()) throw StorageError{6, "System.ArgumentOutOfRangeException"};
                retry = ++p;
                consumed = i;
                continue;
            }
            if (p + 1 < pattern.size() && pattern[p] == u'[' && pattern[p + 1] == u']') {
                p += 2;
                continue;
            }
            bool match = false;
            if (p < pattern.size() && (legacy || i < input.size())) {
                // The legacy StringType matcher retains the previous code
                // unit when it exhausts the input. Wildcards may then advance
                // past the end, which a following star reports as a bad slice.
                const auto part = pattern[p++];
                const auto ch = fold(i < input.size() ? input[i] : input.empty() ? u'\0' : input.back());
                if (part == u'?') match = true;
                else if (part == u'#') match = char_value(CharOp::IsDigit, ch) != 0;
                else if (part != u'[') match = fold(part) == ch;
                else {
                    const auto negative = p + 1 < pattern.size() && pattern[p] == u'!' && pattern[p + 1] != u']';
                    if (negative) ++p;
                    while (p < pattern.size() && pattern[p] != u']') {
                        charge();
                        const auto first = fold(pattern[p++]);
                        auto last = first;
                        if (p + 1 < pattern.size() && pattern[p] == u'-' && pattern[p + 1] != u']') {
                            last = fold(pattern[p + 1]);
                            p += 2;
                            if (last < first) {
                                if (legacy) throw StorageError{6, "System.Exception"};
                                argument_error();
                            }
                        }
                        if (ch >= first && ch <= last) match = true;
                    }
                    if (p == pattern.size()) argument_error();
                    ++p;
                    match = match != negative;
                }
            }
            if (match) ++i;
            else {
                if (retry == pattern.npos || consumed == input.size()) return false;
                p = retry;
                i = ++consumed;
            }
        }
    }

    Number like(const Method& method, const std::vector<Number>& args) {
        const auto operand = [&](Number value) {
            if (!value.bits) return std::u16string{};
            if (value.kind == Kind::String) return std::u16string(string_value(static_cast<uint32_t>(value.bits)));
            return std::u16string(as_text(unbox(value)));
        };
        const auto source = operand(args.at(0));
        const auto pattern = operand(args.at(1));
        const auto insensitive = method.name == "StrLikeText" || (method.third && args.at(2).bits != 0);
        const bool result = like_match(source, pattern, insensitive, method.owner != "LikeOperator", !args[0].bits);
        return method.result == object_tag ? box({2, result}) : integer(result);
    }
