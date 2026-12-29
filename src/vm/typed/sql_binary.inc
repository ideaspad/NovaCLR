// Binary and GUID payloads retain only IDs into the current execution.
using Guid = GuidValues::Guid;
using GuidStatus = bcl::net10::GuidStatus;
using fixed::low;

inline uint32_t copy(Bytes& bytes, uint32_t left, uint32_t right = 0) {
    const auto first = bytes.size(left);
    const auto second = right ? bytes.size(right) : 0;
    const auto id = bytes.create(static_cast<int32_t>(first + second));
    for (uint32_t i = 0; i < first; ++i) bytes.write(id, i, bytes.read(left, i));
    for (uint32_t i = 0; i < second; ++i) bytes.write(id, i + first, bytes.read(right, i));
    return id;
}

inline uint32_t from_guid(const Guid& guid, Bytes& bytes) {
    const auto words = guid.to_byte_array();
    const auto id = bytes.create(16);
    for (uint32_t i = 0; i != 16; ++i) bytes.write(id, i, words[i]);
    return id;
}

inline Cell to_guid(const Guid::Bytes& words, GuidValues& guids) {
    Guid parsed;
    if (Guid::from_bytes(words.data(), words.size(), false, parsed) != GuidStatus::Success)
        throw StorageError{3, "invalid GUID conversion"};
    return scalar(guids.add(parsed));
}

inline Cell read_guid(uint32_t id, Bytes& bytes, GuidValues& guids) {
    if (!id || bytes.size(id) != 16) throw StorageError{6, "System.ArgumentException"};
    Guid::Bytes words{};
    for (uint32_t i = 0; i != 16; ++i) words[i] = bytes.read(id, i);
    return to_guid(words, guids);
}

inline Cell guid_parts(const Cell* args, GuidValues& guids) {
    Guid::Bytes words{};
    for (uint32_t i = 0; i < 4; ++i) words[i] = static_cast<uint8_t>(low(args[0]) >> (i * 8));
    for (uint32_t i = 0; i < 4; ++i)
        words[i + 4] = static_cast<uint8_t>(low(args[1 + i / 2]) >> ((i % 2) * 8));
    for (uint32_t i = 0; i < 8; ++i) words[i + 8] = static_cast<uint8_t>(low(args[i + 3]));
    return to_guid(words, guids);
}

inline Cell parse_guid(std::u16string_view text, GuidValues& guids) {
    Guid value;
    bool overflow = false;
    if (Guid::parse_constructor(text, value, overflow) != GuidStatus::Success) {
        if (overflow) fixed::overflow();
        fixed::format_error();
    }
    return scalar(guids.add(value));
}

inline int compare_guids(const Guid& a, const Guid& b) {
    // SQL Server compares node bytes first, then clock sequence, then
    // the remaining three fields in little-endian byte order.
    constexpr uint8_t order[] = {10,11,12,13,14,15,8,9,6,7,4,5,0,1,2,3};
    const auto left = a.to_byte_array(), right = b.to_byte_array();
    for (auto index : order)
        if (left[index] != right[index]) return left[index] < right[index] ? -1 : 1;
    return 0;
}

inline uint32_t hash_guid(const Guid& guid) {
    const auto data = guid.to_byte_array();
    uint32_t hash = 0;
    for (size_t i = 0; i < data.size(); ++i) hash ^= uint32_t{data[i]} << ((i % 4) * 8);
    return hash;
}

inline std::u16string guid_text(const Guid& guid) {
    char16_t buffer[36];
    size_t written = 0;
    if (guid.try_format({}, buffer, 36, written) != GuidStatus::Success)
        throw StorageError{3, "invalid SQL GUID format"};
    return std::u16string(buffer, written);
}

inline std::u16string binary_text(uint32_t count) {
    std::u16string text = u"SqlBinary(";
    const auto start = text.size();
    do {
        text.push_back(static_cast<char16_t>(u'0' + count % 10));
        count /= 10;
    } while (count);
    std::reverse(text.begin() + start, text.end());
    text.push_back(u')');
    return text;
}

class ScanBudget {
    uint32_t remaining_ = 64 * 1024 * 1024;
    void charge(uint32_t size) {
        if (size > remaining_) throw StorageError{7, "SQL binary scan limit"};
        remaining_ -= size;
    }
public:
    int compare(uint32_t left, uint32_t right, const Bytes& bytes) {
        if (left == right) return 0;
        const auto n = bytes.size(left), m = bytes.size(right);
        // SQL binary comparison pads the shorter operand with trailing zeros.
        charge(std::max(n, m));
        for (uint32_t i = 0; i < std::max(n, m); ++i) {
            const auto a = i < n ? bytes.read(left, i) : 0;
            const auto b = i < m ? bytes.read(right, i) : 0;
            if (a != b) return a < b ? -1 : 1;
        }
        return 0;
    }

    uint32_t hash(uint32_t id, const Bytes& bytes) {
        auto n = bytes.size(id);
        charge(n);
        while (n && !bytes.read(id, n - 1)) --n;
        uint32_t value = 0;
        for (uint32_t i = 0; i < n; ++i) {
            const auto high = (value >> 28) | (value >> 31 ? 0xf0u : 0u);
            value = (value << 4) ^ high ^ bytes.read(id, i);
        }
        return value;
    }
};
