#ifndef NOVACLR_VM_TYPED_DB_OPTIONS_H
#define NOVACLR_VM_TYPED_DB_OPTIONS_H

#include "vm/typed/storage.h"
#include "vm/typed/char_bind.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace novaclr::vm::typed::db_common {

using View = std::u16string_view;
using Text = std::u16string;
[[noreturn]] inline void argument() { throw StorageError{6, "System.ArgumentException"}; }
[[noreturn]] inline void null_argument() { throw StorageError{6, "System.ArgumentNullException"}; }
[[noreturn]] inline void limit() { throw StorageError{7, "data options work limit"}; }

inline bool control(char16_t c) { return c < 32 || (c >= 127 && c <= 159); }
inline bool space(char16_t c) {
    return c == 32 || (c >= 9 && c <= 13) || c == 0x85 || c == 0xa0 ||
           c == 0x1680 || (c >= 0x2000 && c <= 0x200a) ||
           c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000;
}

inline Text folded(View input) {
    Text key(input);
    for (size_t i = 0; i < key.size(); ++i) {
        const auto c = key[i];
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < key.size() &&
            key[i + 1] >= 0xdc00 && key[i + 1] < 0xe000) {
            const auto scalar = 0x10000u + ((c - 0xd800u) << 10) + key[i + 1] - 0xdc00u;
            const auto mapped = char_case(scalar, false) - 0x10000u;
            key[i] = static_cast<char16_t>(0xd800u + (mapped >> 10));
            key[++i] = static_cast<char16_t>(0xdc00u + (mapped & 1023u));
        } else key[i] = static_cast<char16_t>(char_case(c, false));
    }
    return key;
}

inline void validate_key(View name) {
    if (name.empty() || name.front() == u';' || space(name.front()) || space(name.back()) ||
        std::any_of(name.begin(), name.end(), control)) argument();
}

inline bool braced(View value) {
    if (value.size() < 2 || value.front() != u'{' || value.back() != u'}') return false;
    for (size_t i = 1; i + 1 < value.size(); ++i) {
        if (value[i] == u'}' && (++i + 1 >= value.size() || value[i] != u'}')) return false;
    }
    return true;
}

inline void append_pair(Text& output, View key, View value, bool odbc) {
    validate_key(key);
    if (value.find(char16_t{}) != View::npos) argument();
    if (key.size() + value.size() + output.size() > 1048576) limit();
    if (!output.empty() && output.back() != u';') output.push_back(u';');
    for (const auto c : key) {
        if (!odbc && c == u'=') output.push_back(c);
        output.push_back(c);
    }
    output.push_back(u'=');
    if (value.empty()) return;
    char16_t open = 0, close = 0;
    if (odbc) {
        if ((value.front() == u'{' || value.find(u';') != View::npos || folded(key) == u"driver") &&
            !braced(value)) { open = u'{'; close = u'}'; }
    } else {
        const auto unsafe = [](char16_t c) {
            return space(c) || control(c) || c == u';' || c == u'=' || c == u'\'' || c == u'"';
        };
        // The framework's end anchor also matches immediately before
        // a single final LF. A CR or an earlier line break still quotes.
        const auto end = value.end() - (value.back() == u'\n' ? 1 : 0);
        if (std::any_of(value.begin(), end, unsafe)) {
            open = close = value.find(u'"') != View::npos && value.find(u'\'') == View::npos ? u'\'' : u'"';
        }
    }
    if (open) output.push_back(open);
    for (const auto c : value) {
        if (c == close) output.push_back(c);
        output.push_back(c);
    }
    if (close) output.push_back(close);
}

// Case-insensitive lookup preserves spelling from the first indexed write.
// Deleted slots are reused in reverse order, matching Dictionary enumeration.
class Options {
    struct Entry { Text key, value; };
    struct Order {
        bool operator()(View left, View right) const { return compare_char_text(left, right, true) < 0; }
    };
    std::vector<Entry> entries_;
    std::map<Text, size_t, Order> index_;
    std::vector<size_t> holes_;
    size_t units_ = 0;

public:
    bool odbc = false, browsable = true;

    uint32_t count() const { return static_cast<uint32_t>(index_.size()); }
    size_t work() const { return entries_.size() + units_; }
    const Text* find(View key) const {
        const auto found = index_.find(Text(key));
        return found == index_.end() ? nullptr : &entries_[found->second].value;
    }

    void put(View key, View value) {
        validate_key(key);
        if (value.find(char16_t{}) != View::npos) argument();
        const auto canonical = Text(key);
        const auto found = index_.find(canonical);
        if (found != index_.end()) {
            auto& old = entries_[found->second].value;
            units_ = units_ - old.size() + value.size();
            old.assign(value);
            return;
        }
        if (entries_.size() >= 65536 && holes_.empty()) limit();
        const auto pos = holes_.empty() ? entries_.size() : holes_.back();
        if (holes_.empty()) entries_.emplace_back();
        else holes_.pop_back();
        index_.emplace(canonical, pos);
        entries_[pos] = {Text(key), Text(value)};
        units_ += key.size() + value.size();
    }

    bool remove(View key) {
        const auto position = index_.find(Text(key));
        if (position == index_.end()) return false;
        units_ -= entries_[position->second].key.size() + entries_[position->second].value.size();
        entries_[position->second] = {};
        holes_.push_back(position->second);
        index_.erase(position);
        return true;
    }

    void clear() {
        units_ = 0;
        entries_.clear();
        index_.clear();
        holes_.clear();
    }

    bool equivalent(const Options& other) const {
        if (count() != other.count()) return false;
        for (const auto& e : entries_) {
            if (e.key.empty()) continue;
            const auto value = other.find(e.key);
            if (!value || *value != e.value) return false;
        }
        return true;
    }

    Text serialize() const {
        Text result;
        for (const auto& entry : entries_)
            if (!entry.key.empty()) append_pair(result, entry.key, entry.value, odbc);
        return result;
    }

    void replace(View input) {
        if (input.size() > 1048576) limit();
        Options pending;
        pending.odbc = odbc;
        pending.browsable = browsable;
        // A terminator may only be followed by padding and more NULs.
        const auto zero = input.find(char16_t{});
        if (zero != View::npos) {
            for (auto c : input.substr(zero)) if (c && !space(c)) argument();
            input = input.substr(0, zero);
        }
        size_t pos = 0;
        const auto skip = [&] { while (pos < input.size() && space(input[pos])) ++pos; };
        while (pos < input.size()) {
            skip();
            if (pos == input.size()) break;
            if (input[pos] == u';') { ++pos; continue; }
            Text key;
            for (;;) {
                if (pos == input.size()) argument();
                const auto c = input[pos++];
                if (c == u'=') {
                    if (odbc || pos == input.size() || input[pos] != u'=') break;
                    ++pos;
                }
                key.push_back(c);
            }
            while (!key.empty() && space(key.back())) key.pop_back();
            validate_key(key);
            key = folded(key);
            skip();
            if (pos == input.size() || input[pos] == u';') { pending.remove(key); continue; }
            const auto open = input[pos];
            const bool quoted = odbc ? open == u'{' : (open == u'\'' || open == u'"');
            if (quoted) {
                const auto close = odbc ? u'}' : open;
                const auto start = pos++;
                Text text;
                for (;;) {
                    if (pos == input.size()) argument();
                    const auto c = input[pos++];
                    if (c == close) {
                        if (pos == input.size() || input[pos] != close) break;
                        ++pos;
                    }
                    text.push_back(c);
                }
                pending.put(key, odbc ? input.substr(start, pos - start) : View(text));
                skip();
                if (pos < input.size() && input[pos] != u';') argument();
            } else {
                const auto start = pos;
                while (pos < input.size() && input[pos] != u';') {
                    if (control(input[pos]) && !space(input[pos])) argument();
                    ++pos;
                }
                auto value = input.substr(start, pos - start);
                while (!value.empty() && space(value.back())) value.remove_suffix(1);
                if (!odbc && !value.empty() && (value.back() == u'\'' || value.back() == u'"')) argument();
                pending.put(key, value);
            }
        }
        // Failed parsing leaves both options and insertion order untouched.
        *this = std::move(pending);
    }
};

}  // namespace novaclr::vm::typed::db_common
#endif
