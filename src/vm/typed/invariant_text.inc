// Included by strings.cpp. Unicode categories and case maps come from the
// same generated tables as Char and Rune; all offsets are UTF-16 indices.
namespace {
bool sortable_category(int32_t category) {
    return category != 16 && category != 17 && category != 29;
}

size_t scalar_units(std::u16string_view text, size_t i) {
    return high_unit(text[i]) && i + 1 < text.size() && low_unit(text[i + 1]) ? 2u : 1u;
}

bool sortable_text(std::u16string_view text) {
    if (text.empty()) return false;
    for (size_t i = 0; i < text.size(); i += scalar_units(text, i)) {
        if (!sortable_category(char_value(CharOp::GetUnicodeCategory, text, static_cast<int32_t>(i)))) return false;
    }
    return true;
}

bool word_boundary(int32_t category) {
    // Separators, controls, format characters, punctuation and symbols.
    // Combining marks and numbers remain part of the current word.
    return (category >= 11 && category <= 15) || (category >= 18 && category <= 28);
}

uint32_t title_scalar(uint32_t scalar) {
    // Latin digraphs distinguish title case from the all-uppercase form.
    if (scalar >= 0x01c4 && scalar <= 0x01cc) return 0x01c5 + (scalar - 0x01c4) / 3 * 3;
    if (scalar >= 0x01f1 && scalar <= 0x01f3) return 0x01f2;
    return char_case(scalar, true);
}

void map_title_unit(std::u16string& value, size_t at, size_t width, bool first) {
    const auto scalar = width == 1 ? static_cast<uint32_t>(value[at]) : pair_value(value[at], value[at + 1]);
    const auto mapped = first ? title_scalar(scalar) : char_case(scalar, false);
    if (width == 1) {
        value[at] = static_cast<char16_t>(mapped);
    } else {
        value[at] = static_cast<char16_t>(0xd800 + ((mapped - 0x10000) >> 10));
        value[at + 1] = static_cast<char16_t>(0xdc00 + (mapped & 1023));
    }
}

bool immutable_provider(uint32_t handle) {
    const auto id = handle & 0xffffu;
    return id < 0x100 || id >= 0x8000;
}
}  // namespace

uint32_t StringPool::title_case(uint32_t id) {
    const auto& source = text(id);
    if (source.empty()) return id;
    check_length(source.size());
    auto value = source;
    size_t i = 0;
    while (i < source.size()) {
        const auto category = char_value(CharOp::GetUnicodeCategory, source, static_cast<int32_t>(i));
        const auto width = scalar_units(source, i);
        if (category > 4) {
            i += width;
            continue;
        }
        map_title_unit(value, i, width, true);
        i += width;
        bool lower = category == 1;
        auto tail = i;
        // All-uppercase words retain their case. An ASCII apostrophe
        // preserves the preceding acronym and forces a lower-case suffix.
        for (;;) {
            const auto start = i;
            const bool apostrophe = i < source.size() && source[i] == u'\'';
            if (i < source.size() && !apostrophe) {
                const auto next = char_value(CharOp::GetUnicodeCategory, source, static_cast<int32_t>(i));
                if (!word_boundary(next)) {
                    lower = lower || next == 1;
                    i += scalar_units(source, i);
                    continue;
                }
            }
            if (lower) {
                while (tail < start) {
                    const auto units = scalar_units(source, tail);
                    map_title_unit(value, tail, units, false);
                    tail += units;
                }
            }
            if (!apostrophe) break;
            tail = ++i;
            lower = true;
        }
    }
    return publish(std::move(value));
}

uint32_t StringPool::new_provider(uint32_t family, bool read_only) {
    if (next_provider_ >= 0x8000) throw StorageError{7, "culture handle budget exhausted"};
    return family | (read_only ? 0x8000u : 0u) | next_provider_++;
}

uint32_t StringPool::freeze_provider(uint32_t handle) {
    if (immutable_provider(handle)) return handle;
    const uint32_t family = handle & 0xffff0000u;
    const auto copy = new_provider(family, true);
    const auto capture = [&](uint32_t kind) {
        const auto current = provider_overrides_.find(kind | handle);
        if (current != provider_overrides_.end()) provider_overrides_[kind | copy] = current->second;
    };
    if (!family || family == 0x10000u) capture(0x10000u);
    if (!family || family == 0x20000u) capture(0x20000u);
    if (!family || family == 0x10000u) {
        const auto groups = group_sizes_.find(0x10000u | handle);
        if (groups != group_sizes_.end()) {
            for (const auto& item : groups->second) {
                const auto bytes = item.second.size() * sizeof(int32_t);
                if (bytes > remaining_) throw StorageError{7, "number group budget exhausted"};
                remaining_ -= bytes;
            }
            group_sizes_[0x10000u | copy] = groups->second;
        }
    }
    return copy;
}

uint32_t StringPool::number_groups(StringOp op, uint32_t receiver, Storage& storage, bool writing, uint32_t value) {
    if (writing) {
        if (!value) throw CultureArgumentError{"System.ArgumentNullException", u"value"};
        if (immutable_provider(receiver)) throw StorageError{6, "System.InvalidOperationException"};
        const auto count = storage.length(value);
        if (static_cast<size_t>(count) > remaining_ / sizeof(int32_t))
            throw StorageError{7, "number group budget exhausted"};
        std::vector<int32_t> groups;
        groups.reserve(static_cast<size_t>(count));
        for (int32_t i = 0; i < count; ++i) {
            const auto n = storage.element(value, i);
            if (n < 0 || n > 9 || (!n && i + 1 != count))
                throw CultureArgumentError{"System.ArgumentException", u"value"};
            groups.push_back(n);
        }
        remaining_ -= groups.size() * sizeof(int32_t);
        group_sizes_[receiver][op] = std::move(groups);
        return 0;
    }
    const auto& groups = number_group_values(op, receiver);
    const auto result = storage.array(static_cast<int32_t>(groups.size()));
    for (size_t i = 0; i < groups.size(); ++i) storage.set_element(result, static_cast<int32_t>(i), groups[i]);
    return result;
}
