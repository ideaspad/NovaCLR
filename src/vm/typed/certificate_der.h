#ifndef NOVACLR_VM_TYPED_CERTIFICATE_DER_H
#define NOVACLR_VM_TYPED_CERTIFICATE_DER_H

#include "vm/typed/storage.h"
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed::cert_data {

using Buffer = std::vector<uint8_t>;
using Text = std::u16string;
using View = std::u16string_view;

struct Error {
    const char* reason;
    const char16_t* parameter = nullptr;
};

[[noreturn]] inline void invalid_data() {
    throw Error{"System.Security.Cryptography.CryptographicException"};
}

inline void require(uint32_t id, const char16_t* parameter) {
    if (!id) throw Error{"System.ArgumentNullException", parameter};
}

[[noreturn]] inline void invalid_argument(const char16_t* parameter = nullptr) {
    throw Error{"System.ArgumentException", parameter};
}

inline void bounded(size_t count) {
    if (count > 1048576) throw StorageError{7, "certificate value limit"};
}

inline void append(Buffer& target, const Buffer& part) {
    bounded(target.size() + part.size());
    target.insert(target.end(), part.begin(), part.end());
}

inline Buffer encode(uint8_t tag, const Buffer& body) {
    bounded(body.size());
    Buffer result{tag};
    if (body.size() < 128) result.push_back(static_cast<uint8_t>(body.size()));
    else {
        const unsigned count = body.size() <= 255 ? 1 : body.size() <= 65535 ? 2 : 3;
        result.push_back(static_cast<uint8_t>(128 | count));
        for (unsigned i = count; i; --i) result.push_back(static_cast<uint8_t>(body.size() >> (8 * (i - 1))));
    }
    append(result, body);
    return result;
}

// Each nested reader shares one synthetic byte buffer, with its own checked
// end offset. A field can never consume bytes from a following sibling.
class Reader final {
    const Buffer& data_;
    size_t next_;
    size_t end_;

    Reader(const Buffer& data, size_t start, size_t end) : data_(data), next_(start), end_(end) {}

public:
    explicit Reader(const Buffer& data) : Reader(data, 0, data.size()) {}
    size_t size() const { return end_ - next_; }
    void done() const { if (size()) invalid_data(); }
    uint8_t peek() const {
        if (!size()) invalid_data();
        return data_[next_];
    }
    uint8_t get() {
        const auto value = peek();
        ++next_;
        return value;
    }
    Reader read(uint8_t tag) {
        if (get() != tag) invalid_data();
        size_t count = get();
        if (count >= 128) {
            const auto octets = count - 128;
            if (octets == 0 || octets > 3 || !peek()) invalid_data();
            count = 0;
            for (size_t i = 0; i < octets; ++i) count = count * 256 + get();
            if (count < 128) invalid_data();
        }
        if (count > size()) invalid_data();
        const auto start = next_;
        next_ += count;
        return Reader(data_, start, next_);
    }
    Reader single(uint8_t tag) {
        auto body = read(tag);
        done();
        return body;
    }
};

inline Text decimal(uint64_t number) {
    const auto digits = std::to_string(number);
    return Text(digits.begin(), digits.end());
}

inline void add_arc(Buffer& data, uint64_t value) {
    uint8_t digits[10]{};
    size_t i = 0;
    do {
        digits[i++] = static_cast<uint8_t>(value & 127);
        value >>= 7;
    } while (value);
    while (i) {
        --i;
        data.push_back(static_cast<uint8_t>(digits[i] | (i ? 128 : 0)));
    }
}

inline Buffer encode_id(View id) {
    Buffer result;
    unsigned count = 0;
    uint64_t prefix = 0;
    while (!id.empty()) {
        const auto dot = id.find(u'.');
        const auto arc = id.substr(0, dot);
        if (arc.empty() || (arc.size() > 1 && arc.front() == u'0')) invalid_data();
        uint64_t value = 0;
        for (auto c : arc) {
            if (c < u'0' || c > u'9') invalid_data();
            value = value * 10 + (c - u'0');
            if (value > UINT32_MAX) throw StorageError{5, "large object identifier arc"};
        }
        if (!count) {
            if (value > 2) invalid_data();
            prefix = 40 * value;
        } else {
            if (count == 1 && prefix < 80 && value > 39) invalid_data();
            add_arc(result, count == 1 ? prefix + value : value);
        }
        ++count;
        if (dot == View::npos) break;
        id.remove_prefix(dot + 1);
        if (id.empty()) invalid_data();
    }
    if (count < 2) invalid_data();
    return encode(6, result);
}

inline Text decode_id(Reader reader) {
    Text result;
    while (reader.size()) {
        uint64_t arc = 0;
        if (reader.peek() == 128) invalid_data();
        while (true) {
            const auto next = reader.get();
            arc = (arc << 7) + (next & 127);
            if (arc > UINT32_MAX + uint64_t{80}) throw StorageError{5, "large object identifier arc"};
            if (next < 128) break;
        }
        if (result.empty()) {
            const auto first = arc < 40 ? 0 : arc < 80 ? 1 : 2;
            result += decimal(first);
            arc -= 40 * first;
        }
        result += u'.';
        result += decimal(arc);
        bounded(result.size());
    }
    if (result.empty()) invalid_data();
    return result;
}

inline Text hex(Reader reader, bool separated) {
    const auto* digits = separated ? u"0123456789abcdef" : u"0123456789ABCDEF";
    Text result;
    bounded(reader.size() * (separated ? 3 : 2));
    while (reader.size()) {
        if (separated && !result.empty()) result += u' ';
        const auto current = reader.get();
        result += digits[current >> 4];
        result += digits[current & 15];
    }
    return result;
}

struct Constraints {
    bool authority = false;
    bool has_path = false;
    uint32_t path = 0;
};

inline Buffer basic_data(bool authority, bool has_path, uint32_t path) {
    Buffer contents;
    if (authority) contents = {1, 1, 255};
    if (has_path) {
        if (path > INT32_MAX) throw Error{"System.ArgumentOutOfRangeException", u"pathLengthConstraint"};
        Buffer digits;
        do {
            digits.push_back(static_cast<uint8_t>(path));
            path >>= 8;
        } while (path);
        if (digits.back() & 128) digits.push_back(0);
        std::reverse(digits.begin(), digits.end());
        append(contents, encode(2, digits));
    }
    return encode(48, contents);
}

inline Constraints read_basic(const Buffer& data) {
    auto sequence = Reader(data).single(48);
    Constraints value;
    if (sequence.size() && sequence.peek() == 1) {
        auto flag = sequence.read(1);
        value.authority = flag.get() != 0;
        flag.done();
    }
    if (sequence.size()) {
        auto path = sequence.read(2);
        value.has_path = true;
        if (path.size() > 4 || path.peek() >= 128) invalid_data();
        while (path.size()) value.path = (value.path << 8) | path.get();
    }
    sequence.done();
    return value;
}

inline Buffer usage_data(uint32_t flags) {
    flags &= 65535;
    Buffer bits{0};
    while (flags) {
        bits.push_back(static_cast<uint8_t>(flags));
        flags >>= 8;
    }
    if (bits.size() > 1)
        while (!(bits.back() & (1u << bits.front()))) ++bits.front();
    return encode(3, bits);
}

inline uint32_t read_usage(const Buffer& data) {
    auto bits = Reader(data).single(3);
    const auto unused = bits.get();
    if (unused > 7 || (!bits.size() && unused)) invalid_data();
    uint32_t flags = 0;
    uint8_t last = 0;
    for (unsigned i = 0; bits.size(); ++i) {
        last = bits.get();
        if (i < 2) flags |= static_cast<uint32_t>(last) << (8 * i);
    }
    if (last & ((1u << unused) - 1)) invalid_data();
    return flags;
}

}  // namespace novaclr::vm::typed::cert_data
#endif
