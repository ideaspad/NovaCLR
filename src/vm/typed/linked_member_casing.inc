// Included in member_search::Engine. Only FilterHelper's argument and
// FastAllocateString's distinct result can back these char spans. Carry
// byte offsets, never native pointers. CoreLib performs all casing, including
// the prefix scan, the table lookups and the surrogate-pair conversions.
    static constexpr uint32_t input_key = 1, output_key = 2;
    uint32_t cache_key = 0;
    bool ignore_case = false;
    std::u16string normalized{};
    std::vector<Value> span_data{{}};

    std::u16string_view key_text(uint32_t key) const {
        if (key == input_key) return request.key;
        require(key == output_key && !normalized.empty(), "invalid binder string handle");
        return normalized;
    }

    uint32_t remaining(Value location) const {
        const auto key = key_text(location.bits);
        const auto index = location.element / 2;
        require(location.tag == Tag::TextAddress && !(location.element & 1u) &&
                key.size() <= INT32_MAX && index <= key.size(), "invalid binder character address");
        return static_cast<uint32_t>(key.size()) - index;
    }

    Value advance_text(Value data, uint32_t count) const {
        require(count <= remaining(data), "invalid binder character offset");
        data.element += 2 * count;
        return data;
    }

    uint32_t read_text(Value data) const {
        require(remaining(data), "invalid binder character read");
        return key_text(data.bits)[data.element / 2];
    }

    void write_text(Value data, uint32_t value) {
        require(data.bits == output_key && remaining(data), "invalid binder character write");
        normalized[data.element / 2] = static_cast<char16_t>(value);
    }

    void copy_text(Value to, Value from, uint32_t bytes) {
        require(to.bits == output_key && from.bits == input_key && !(bytes & 1u) &&
                bytes / 2 <= remaining(to) && bytes / 2 <= remaining(from), "invalid binder text copy");
        std::copy_n(request.key.begin() + from.element / 2, bytes / 2, normalized.begin() + to.element / 2);
    }

    Value begin_span(Value data) {
        if (data.tag == Tag::UnicodeAddress) {
            require(!data.element && graph.unicode_tables.count(data.bits), "invalid binder table span");
            return {data.bits, Tag::UnicodeSpan, static_cast<uint32_t>(graph.unicode_tables.at(data.bits).size())};
        }
        const auto count = remaining(data);
        require(span_data.size() < 16, "too many binder character slices");
        span_data.push_back(data);
        return {static_cast<uint32_t>(span_data.size() - 1), Tag::TextSpan, count};
    }

    uint32_t read_unicode(Value data, uint32_t op) const {
        require(data.tag == Tag::UnicodeAddress && graph.unicode_tables.count(data.bits), "invalid Unicode data");
        const auto& bytes = graph.unicode_tables.at(data.bits);
        const auto offset = data.element;
        require(offset < bytes.size(), "invalid Unicode byte offset");
        if (op == 0x47) return bytes[offset];
        require(offset + 1 < bytes.size(), "invalid Unicode word offset");
        const uint32_t word = bytes[offset] | (bytes[offset + 1] << 8);
        return op == 0x48 && (word & 0x8000u) ? word | 0xffff0000u : word;
    }

    Value unicode_pointer(std::string_view name, Value data, uint32_t offset) const {
        if (name == "As") return data;
        if (name == "ReadUnaligned") return {read_unicode(data, 0x49)};
        // In the bound CharUnicodeInfo graph Add<T> uses Int16 or UInt16,
        // whereas AddByteOffset<T> uses the raw byte displacement.
        require(name == "Add" || name == "AddByteOffset", "unsupported Unicode table intrinsic");
        const auto width = name == "Add" ? 2u : 1u;
        const auto size = graph.unicode_tables.at(data.bits).size();
        require(data.element < size && offset <= (size - data.element) / width, "invalid Unicode table slice");
        data.element += offset * width;
        return data;
    }
