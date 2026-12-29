std::u16string_view string_value(uint32_t id) const {
        return id ? std::u16string_view(strings.text(id)) : std::u16string_view{};
    }

    Number object_at(uint32_t array, int32_t index) const {
        const auto value = storage.object_element(array, index);
        return {value.kind, value.bits};
    }

    Number partition(const std::vector<Number>& args) {
        const auto n = signed64(args.at(0).bits), start = signed64(args.at(1).bits);
        const auto stop = signed64(args.at(2).bits), interval = signed64(args.at(3).bits);
        if (start < 0 || stop <= start || interval < 1) argument_error();
        if (stop == INT64_MAX) overflow();
        const auto width = std::max(std::to_string(start - 1).size(), std::to_string(stop + 1).size());
        std::string left, right;
        if (n < start) right = std::to_string(start - 1);
        else if (n > stop) left = std::to_string(stop + 1);
        else {
            const auto low = n - (n - start) % interval;
            if (low > INT64_MAX - (interval - 1)) overflow();
            left = std::to_string(low);
            right = std::to_string(std::min(stop, low + (interval - 1)));
        }
        const auto result = std::string(width - left.size(), ' ') + left + ':' +
                            std::string(width - right.size(), ' ') + right;
        return text(std::u16string(result.begin(), result.end()));
    }

    Number select(const Method& m, const std::vector<Number>& args) {
        if (m.op == Operation::Partition) return partition(args);
        if (m.op == Operation::IIf) return args.at(args[0].bits ? 1 : 2);
        constexpr Number none{Kind::Object, 0};
        if (m.op == Operation::Choose) {
            const auto index = std::trunc(floating({13, args[0].bits}));
            const auto array = static_cast<uint32_t>(args.at(1).bits);
            if (!(index >= INT32_MIN && index <= INT32_MAX)) overflow();
            if (!array) throw StorageError{6, "System.NullReferenceException"};
            return index >= 1 && index <= storage.length(array)
                ? object_at(array, static_cast<int32_t>(index) - 1) : none;
        }
        const auto array = static_cast<uint32_t>(args[0].bits);
        if (!array) return none;
        const auto count = storage.length(array);
        if (count % 2) argument_error();
        for (int32_t i = 0; i < count; i += 2) {
            if (convert(unbox(object_at(array, i)), 2).bits) return object_at(array, i + 1);
        }
        return none;
    }

    Number string_array(const std::vector<uint32_t>& ids) {
        if (ids.size() > static_cast<size_t>(INT32_MAX)) overflow();
        const auto result = strings.new_array(static_cast<int32_t>(ids.size()));
        for (size_t i = 0; i < ids.size(); ++i) strings.set_element(result, static_cast<int32_t>(i), ids[i]);
        return {Kind::StringArray, result};
    }

    static void require_ascii(std::u16string_view s) {
        if (std::any_of(s.begin(), s.end(), [](char16_t c) { return c > 127; })) unsupported();
    }

    Number array_text(const Method& m, const std::vector<Number>& args) {
        const bool objects = m.first == object_array_tag;
        const auto id = static_cast<uint32_t>(args[0].bits);
        const auto separator = string_value(static_cast<uint32_t>(args.at(1).bits));
        if (!id) {
            if (objects) null_argument();
            if (m.op == Operation::Join) return {Kind::String, 0};
            throw StorageError{6, "System.NullReferenceException"};
        }
        const auto count = objects ? storage.length(id) : strings.array_length(id);
        if (m.op == Operation::Filter && separator.empty()) return {Kind::StringArray, 0};
        if (m.op == Operation::Join && !count) return {Kind::String, 0};
        const bool fold = m.op == Operation::Filter && args.at(3).bits != 0;
        if (fold) require_ascii(separator);
        size_t budget = 32u * 1024 * 1024;
        std::vector<uint32_t> values;
        for (int32_t i = 0; i < count; ++i) {
            const auto value = objects ?
                static_cast<uint32_t>(convert(unbox(object_at(id, i)), 14).bits) : strings.element(id, i);
            if (m.op == Operation::Filter) {
                if (!value) continue;
                const auto input = string_value(value);
                if (input.size() + separator.size() > budget) throw StorageError{7, "VB filter budget"};
                budget -= input.size() + separator.size();
                if (fold) require_ascii(input);
                const bool match = find_char_text(input, separator, fold, false) >= 0;
                if (match != (args.at(2).bits != 0)) continue;
            }
            values.push_back(value);
        }
        if (m.op == Operation::Filter) return string_array(values);
        return {Kind::String, strings.join_array(values, separator, 0, static_cast<uint32_t>(values.size()))};
    }

    Number search(const Method& m, const std::vector<Number>& args) {
        const bool reverse = m.op == Operation::ReverseFind;
        const auto offset = m.first == 8 ? 1u : 0u;
        const auto haystack = string_value(static_cast<uint32_t>(args.at(offset).bits));
        const auto needle = string_value(static_cast<uint32_t>(args.at(offset + 1).bits));
        const bool fold = args.back().bits != 0;
        const auto requested = offset ? args[0].bits : reverse ? args[2].bits : 1u;
        auto start = interp::signed_bits(static_cast<uint32_t>(requested));
        if (reverse && start == -1) start = static_cast<int32_t>(haystack.size());
        else if (start < 1) argument_error();
        const auto at = static_cast<size_t>(start);
        if (haystack.empty() || at > haystack.size() + (reverse ? 0u : 1u)) return integer(0);
        if (needle.empty()) return integer(static_cast<uint32_t>(at));
        if (fold) {
            require_ascii(haystack);
            require_ascii(needle);
        }
        const auto input = reverse ? haystack.substr(0, at) : haystack.substr(at - 1);
        const auto index = find_char_text(input, needle, fold, reverse);
        return integer(index < 0 ? 0u : static_cast<uint32_t>(index) + (reverse ? 1u : static_cast<uint32_t>(at)));
    }

    // Split and Replace both advance past the preceding match. Replace
    // returns the suffix beginning at Start, even when the match count is 0.
    Number divide_text(const Method& m, const std::vector<Number>& args) {
        const bool split = m.op == Operation::Split;
        const auto source = string_value(static_cast<uint32_t>(args[0].bits));
        const auto delimiter = string_value(static_cast<uint32_t>(args[1].bits));
        const auto replacement = split ? std::u16string_view{} : string_value(static_cast<uint32_t>(args[2].bits));
        const auto count = interp::signed_bits(static_cast<uint32_t>(args[split ? 2 : 4].bits));
        const auto start = split ? 1 : interp::signed_bits(static_cast<uint32_t>(args[3].bits));
        if (!split && (count < -1 || start < 1)) argument_error();
        if (split && source.empty()) return string_array({strings.create(u"")});
        if (static_cast<size_t>(start) > source.size()) return {Kind::String, 0};
        auto input = source.substr(static_cast<size_t>(start - 1));
        if (split && delimiter.empty()) return string_array({static_cast<uint32_t>(args[0].bits)});
        if (split && count < -1) overflow();
        if (delimiter.empty() || (!split && !count)) return text(input);
        const bool fold = args.back().bits != 0;
        if (fold) {
            require_ascii(input);
            require_ascii(delimiter);
        }
        std::vector<uint32_t> parts;
        std::u16string result;
        size_t remaining = count < 0 ? input.size() : static_cast<size_t>(count);
        if (split && count >= 1) --remaining;
        if (split && count == 0) remaining = 2;
        constexpr size_t limit = 16u * 1024 * 1024;
        while (remaining) {
            const auto index = find_char_text(input, delimiter, fold, false);
            if (index < 0) break;
            const auto size = static_cast<size_t>(index);
            if (split) {
                if (!count && !parts.empty()) throw StorageError{6, "System.IndexOutOfRangeException"};
                parts.push_back(strings.create(input.substr(0, size)));
            } else {
                if (size + replacement.size() > limit - result.size()) throw StorageError{7, "VB replacement budget"};
                result.append(input.substr(0, size));
                result.append(replacement);
            }
            --remaining;
            input.remove_prefix(size + delimiter.size());
        }
        if (split) {
            parts.push_back(strings.create(input));
            return string_array(parts);
        }
        if (input.size() > limit - result.size()) throw StorageError{7, "VB replacement budget"};
        result.append(input);
        return text(result);
    }

    Number string_function(const Method& m, const std::vector<Number>& args) {
        const auto id = static_cast<uint32_t>(args[0].bits);
        const auto op = m.op;
        switch (op) {
        case Operation::Find: case Operation::ReverseFind: return search(m, args);
        case Operation::Join: case Operation::Filter: return array_text(m, args);
        case Operation::Split: case Operation::Replace: return divide_text(m, args);
        case Operation::Lower: case Operation::Upper: {
            const bool upper = op == Operation::Upper;
            if (m.first == 3) return integer(static_cast<uint32_t>(
                char_value(upper ? CharOp::ToUpperInvariant : CharOp::ToLowerInvariant, static_cast<uint16_t>(id))));
            if (!id) return upper ? text(u"") : Number{Kind::String, 0};
            return {Kind::String, strings.invoke(upper ? Builtin::StringToUpperInvariant :
                                                        Builtin::StringToLowerInvariant, id, {})};
        }
        case Operation::Asc: case Operation::Chr: {
            uint32_t code = id;
            if (m.first == 14) {
                const auto value = string_value(id);
                if (value.empty()) argument_error();
                code = value.front();
            }
            if (op == Operation::Chr && (interp::signed_bits(code) < -32768 || interp::signed_bits(code) > 65535))
                argument_error();
            // With no code-page provider installed, the ASCII fast path is
            // available and requests for the ANSI code page throw.
            if (code > 127) throw StorageError{6, "System.NotSupportedException"};
            return integer(code);
        }
        case Operation::Length: {
            if (m.first == decimal_tag || m.first == date_tag) return integer(8);
            const auto value = unbox(args[0]);
            if (value.tag == 14) return integer(static_cast<uint32_t>(strings.text(id).size()));
            if (value.tag == chars_tag) return integer(chars.size(id));
            constexpr uint8_t widths[] = {0, 0, 2, 2, 1, 1, 2, 2, 4, 4, 8, 8, 4, 8};
            return integer(widths[value.tag]);
        }
        case Operation::Reverse: {
            const auto source = string_value(id);
            if (source.empty()) return text(u"");
            const auto starts = strings.element_starts(id);
            std::u16string out;
            out.reserve(source.size());
            auto end = source.size();
            for (auto it = starts.rbegin(); it != starts.rend(); ++it) {
                const auto start = static_cast<size_t>(*it);
                out.append(source.substr(start, end - start));
                end = start;
            }
            return text(out);
        }
        case Operation::Repeat: {
            if (interp::signed_bits(id) < 0) argument_error();
            const auto character = unbox(args.at(1));
            if (!character.tag) null_argument();
            if (character.tag == 14 && strings.text(character.low()).empty()) argument_error();
            if (character.tag != 14 && character.tag != 3) argument_error();
            if (id > 1048576u) throw StorageError{7, "VB string repetition budget"};
            return text(std::u16string(id, static_cast<char16_t>(convert(character, 3).bits)));
        }
        default: unsupported();
        }
    }
