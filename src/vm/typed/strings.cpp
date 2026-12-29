#include "vm/typed/strings.h"
#include "vm/typed/array_statics.h"

#include "interp/arithmetic.h"
#include "vm/typed/char_bind.h"
#include "vm/typed/invariant_property.h"

#include <algorithm>
#include <iterator>
#include <new>
#include <optional>
#include <random>
#include <utility>

namespace novaclr::vm::typed {
namespace {

// Slot zero is the canonical empty string, even if no ldstr names it.
constexpr uint32_t empty_id = 0x70000001;
constexpr std::size_t slot_charge = 128;
#ifdef _WIN32
constexpr std::u16string_view platform_newline = u"\r\n";
#else
constexpr std::u16string_view platform_newline = u"\n";
#endif

std::size_t newline_size(std::u16string_view text, std::size_t i) {
    switch (text[i]) {
    case u'\r':
        return i + 1 < text.size() && text[i + 1] == u'\n' ? 2 : 1;
    case u'\n': case u'\f': case 0x85: case 0x2028: case 0x2029:
        return 1;
    default:
        return 0;
    }
}

[[noreturn]] void bad_format() {
    throw StorageError{6, "System.FormatException"};
}

// Composite format items use ASCII digits and space, independent of locale.
std::size_t decimal(std::u16string_view pattern, std::size_t& pos) {
    const auto first = pos;
    std::size_t value = 0;
    while (pos < pattern.size() && pattern[pos] >= u'0' && pattern[pos] <= u'9' && value < 1000000) {
        value = value * 10 + (pattern[pos++] - u'0');
    }
    if (first == pos) {
        bad_format();
    }
    return value;
}

struct Item {
    std::size_t index;
    std::size_t width = 0;
    bool left = false;
};

Item read_item(std::u16string_view pattern, std::size_t& pos) {
    const auto spaces = [&]() {
        while (pos < pattern.size() && pattern[pos] == u' ') {
            ++pos;
        }
    };
    Item item{decimal(pattern, pos)};
    spaces();
    if (pos < pattern.size() && pattern[pos] == u',') {
        ++pos;
        spaces();
        if (pos < pattern.size() && pattern[pos] == u'-') {
            item.left = true;
            ++pos;
        }
        item.width = decimal(pattern, pos);
        spaces();
    }
    // String and null do not interpret a format specifier. Its syntax
    // still matters: an opening brace inside an item is invalid.
    if (pos < pattern.size() && pattern[pos] == u':') {
        ++pos;
        while (pos < pattern.size() && pattern[pos] != u'}') {
            if (pattern[pos++] == u'{') {
                bad_format();
            }
        }
    }
    if (pos >= pattern.size() || pattern[pos++] != u'}') {
        bad_format();
    }
    return item;
}

[[noreturn]] void range_error() {
    throw StorageError{6, "System.ArgumentOutOfRangeException"};
}

void require(bool valid) {
    if (!valid) {
        throw StorageError{3, "invalid typed string arguments"};
    }
}

void nonnull(uint32_t argument) {
    if (!argument) {
        throw StorageError{6, "System.ArgumentNullException"};
    }
}

bool ignore_case(uint32_t mode) {
    // Out-of-range enum values (including negative Int32s) are managed
    // argument errors. Valid but unavailable comparison policies stay distinct.
    if (mode > 5) {
        throw StorageError{6, "System.ArgumentException"};
    }
    if (mode < 4) {
        throw StorageError{5, "only Ordinal and OrdinalIgnoreCase are supported"};
    }
    return mode == 5;
}

bool high_unit(char16_t c) { return c >= 0xd800 && c <= 0xdbff; }
bool low_unit(char16_t c) { return c >= 0xdc00 && c <= 0xdfff; }

uint32_t pair_value(char16_t high, char16_t low) {
    return 0x10000u + ((high - 0xd800u) << 10) + (low - 0xdc00u);
}

uint32_t ordinal_upper(char16_t c) {
    if (c < 0x80) return c >= u'a' && c <= u'z' ? c - 32u : c;
    // Long s has an invariant uppercase of S but no ordinal ASCII equivalent.
    return c == 0x017f ? c : char_case(c, true);
}

int32_t compare_ignore_case(std::u16string_view a, std::u16string_view b) {
    const auto common = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < common; ++i) {
        const bool pair_a = high_unit(a[i]) && i + 1 < a.size() && low_unit(a[i + 1]);
        const bool pair_b = high_unit(b[i]) && i + 1 < b.size() && low_unit(b[i + 1]);
        if (pair_a != pair_b) return pair_a ? 1 : -1;
        if (pair_a) {
            const auto x = char_case(pair_value(a[i], a[i + 1]), true);
            const auto y = char_case(pair_value(b[i], b[i + 1]), true);
            if (x != y) return static_cast<int32_t>(x) - static_cast<int32_t>(y);
            ++i;
        } else if (a[i] != b[i]) {
            const auto x = ordinal_upper(a[i]), y = ordinal_upper(b[i]);
            if (x != y) return static_cast<int32_t>(x) - static_cast<int32_t>(y);
        }
    }
    return static_cast<int32_t>(a.size()) - static_cast<int32_t>(b.size());
}

// The reference test enumerates Char.IsWhiteSpace over all UTF-16 units.
// Host locale and wchar_t width must not affect managed trimming.
constexpr bool white_space(char16_t unit) {
    return (unit >= 0x09 && unit <= 0x0d) || unit == 0x20 || unit == 0x85 ||
           unit == 0xa0 || unit == 0x1680 || (unit >= 0x2000 && unit <= 0x200a) ||
           unit == 0x2028 || unit == 0x2029 || unit == 0x202f || unit == 0x205f ||
           unit == 0x3000;
}

// Fixed upper bound for arbitrarily long and duplicate-filled separator
// arrays. One bit per UTF-16 unit; surrogate halves match independently.
class UnitSet {
public:
    explicit UnitSet(std::u16string_view units) {
        if (!units.empty()) {
            mask_.resize(1024);
            for (const auto c : units) mask_[c >> 6] |= uint64_t{1} << (c & 63);
        }
    }
    bool contains(char16_t unit) const {
        return mask_.empty() ? white_space(unit) : (mask_[unit >> 6] & (uint64_t{1} << (unit & 63))) != 0;
    }
private:
    std::vector<uint64_t> mask_;
};

uint32_t find_unit(std::u16string_view source, const std::vector<uint32_t>& args, bool reverse) {
    require(args.size() == 1);
    const auto unit = static_cast<char16_t>(args[0]);
    const auto found = reverse ? source.rfind(unit) : source.find(unit);
    return found == source.npos ? UINT32_MAX : static_cast<uint32_t>(found);
}

// .NET 10 returns a difference, not merely its sign. Whole-string comparison
// checks the first code unit and then pairs of units, including the trailing
// zero when the shared prefix ends on an odd boundary. Range comparisons
// never consume a unit beyond the requested slice.
int32_t compare_units(std::u16string_view a, std::u16string_view b, bool whole) {
    const auto common = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < common; ++i) {
        if (a[i] != b[i]) {
            return static_cast<int32_t>(a[i]) - static_cast<int32_t>(b[i]);
        }
    }
    if (whole && (common == 0 || common % 2 != 0)) {
        const int32_t next_a = a.size() > common ? a[common] : 0;
        const int32_t next_b = b.size() > common ? b[common] : 0;
        if (next_a != next_b) {
            return next_a - next_b;
        }
    }
    return static_cast<int32_t>(a.size()) - static_cast<int32_t>(b.size());
}

// Match the same UTF-16 units as vm/text/String, here on contiguous pool
// storage. Reuse one KMP prefix table across both non-overlapping passes of
// Replace so a long, repeated prefix cannot cause quadratic work in one call.
class Pattern final {
public:
    explicit Pattern(std::u16string_view needle, bool fold = false) : needle_(needle), fold_(fold) {
        // A leading low surrogate must compare literally even if the match
        // starts in the middle of a valid pair. Match its suffix with KMP,
        // then verify the preceding raw unit for each candidate.
        if (fold && !needle.empty() && low_unit(needle.front())) {
            leading_ = needle.front();
            needle_.remove_prefix(1);
        }
        if (needle_.empty() || (!fold && needle_.size() == 1)) return;
        prefix_.resize(needle_.size());
        uint32_t matched = 0;
        for (std::size_t i = 1; i < needle_.size(); ++i) {
            matched = advance(matched, key(needle_, i));
            prefix_[i] = matched;
        }
    }

    std::size_t find(std::u16string_view source, std::size_t start = 0, bool last = false) const {
        if (prefix_.empty()) {
            if (leading_) return last ? source.rfind(leading_) : source.find(leading_, start);
            return last ? source.rfind(needle_) : source.find(needle_, start);
        }
        auto found = source.npos;
        uint32_t matched = 0;
        const auto skip = leading_ ? 1u : 0u;
        for (std::size_t i = start + skip; i < source.size(); ++i) {
            matched = advance(matched, key(source, i));
            if (matched == needle_.size()) {
                const auto candidate = i + 1 - matched - skip;
                if (!leading_ || source[candidate] == leading_) {
                    found = candidate;
                    if (!last) break;
                }
                // Retain the longest matching prefix: AA in AAA ends at index 2.
                matched = prefix_[matched - 1];
            }
        }
        return found;
    }

private:
    uint32_t key(std::u16string_view source, std::size_t i) const {
        const auto c = source[i];
        if (!fold_) return c;
        // Supplementary case pairs share the same high unit. Keep that unit
        // searchable on its own and map the low unit using its predecessor.
        if (i && low_unit(c) && high_unit(source[i - 1])) {
            const auto scalar = char_case(pair_value(source[i - 1], c), true);
            return 0xdc00u + (scalar & 0x3ffu);
        }
        return ordinal_upper(c);
    }

    uint32_t advance(uint32_t matched, uint32_t unit) const {
        while (matched && unit != key(needle_, matched)) {
            matched = prefix_[matched - 1];
        }
        return matched + (unit == key(needle_, matched) ? 1u : 0u);
    }

    std::u16string_view needle_;
    bool fold_;
    char16_t leading_ = 0;
    std::vector<uint32_t> prefix_;
};

uint32_t find_text(std::u16string_view source, std::u16string_view needle,
                   const std::vector<uint32_t>& args, bool reverse) {
    std::size_t base = 0, length = source.size();
    if (args.size() > 2) {
        const std::size_t start = args[1];
        // On an empty receiver, the string overload accepts -1 or 0 and
        // skips count validation. The char overload accepts any start.
        if (reverse && source.empty() && (start == 0 || start == UINT32_MAX)) {
            return needle.empty() ? 0u : UINT32_MAX;
        }
        if (start > source.size()) {
            range_error();
        }
        if (reverse) {
            // An inclusive start at Length counts a virtual position after
            // the last unit. It consumes one position of a nonempty window.
            const auto end = std::min(start + 1, source.size());
            length = args.size() == 4 ? args[2] : start + 1;
            if (start == source.size() && length) {
                --length;
            }
            if (length > end) {
                range_error();
            }
            base = end - length;
        } else {
            base = start;
            length = args.size() == 4 ? args[2] : source.size() - start;
            if (length > source.size() - start) {
                range_error();
            }
        }
    }
    if (needle.size() > length) {
        return UINT32_MAX;
    }
    const auto found = Pattern(needle, ignore_case(args.back())).find(source.substr(base, length), 0, reverse);
    return found == source.npos ? UINT32_MAX : static_cast<uint32_t>(base + found);
}

}  // namespace

namespace normalization {

struct CombiningClass { uint32_t cp; uint8_t order; };
struct Decomposition { uint32_t cp; uint16_t canonical, compatibility; uint8_t count, expanded; };
struct Composition { uint32_t first, second, composed; };
#include "vm/typed/normalization_data.inc"

template<typename T, std::size_t N>
const T* lookup(const T (&table)[N], uint32_t cp) {
    const auto found = std::lower_bound(table, table + N, cp,
                                        [](const T& entry, uint32_t key) { return entry.cp < key; });
    return found != table + N && found->cp == cp ? found : nullptr;
}

// Unicode normalization, UAX #15. The Hangul blocks are regular and
// excluded from the generated tables. Zero means no composition.
uint32_t compose(uint32_t a, uint32_t b) {
    if (a - 0x1100u < 19 && b - 0x1161u < 21) {
        return 0xac00u + ((a - 0x1100u) * 21 + (b - 0x1161u)) * 28;
    }
    if (a - 0xac00u < 11172 && (a - 0xac00u) % 28 == 0 && b - 0x11a8u < 27) {
        return a + (b - 0x11a7u);
    }
    const auto end = std::end(compositions);
    const auto found = std::lower_bound(compositions, end, std::make_pair(a, b),
        [](const Composition& row, const auto& key) { return std::make_pair(row.first, row.second) < key; });
    return found != end && found->first == a && found->second == b ? found->composed : 0;
}

struct Unit { uint32_t cp; uint8_t order; };

std::u16string transform(std::u16string_view input, uint32_t form) {
    if (form != 1 && form != 2 && form != 5 && form != 6) throw StorageError{6, "System.ArgumentException"};
    if (std::all_of(input.begin(), input.end(), [](char16_t c) { return c < 128; })) return std::u16string(input);
    std::vector<Unit> units;
    const auto append = [&](uint32_t cp) {
        if (units.size() >= 2 * 1024 * 1024) throw StorageError{7, "normalization workspace exhausted"};
        const auto mark = lookup(combining_classes, cp);
        units.push_back({cp, mark ? mark->order : uint8_t{0}});
    };
    for (std::size_t i = 0; i < input.size(); ++i) {
        uint32_t cp = input[i];
        if (high_unit(input[i]) && i + 1 < input.size() && low_unit(input[i + 1])) {
            cp = pair_value(input[i], input[i + 1]);
            ++i;
        } else if (high_unit(input[i]) || low_unit(input[i])) {
            throw StorageError{6, "System.ArgumentException"};
        }
        if (cp - 0xac00u < 11172) {
            const auto index = cp - 0xac00u;
            append(0x1100u + index / 588);
            append(0x1161u + (index / 28) % 21);
            if (index % 28) append(0x11a7u + index % 28);
        } else if (const auto row = lookup(decompositions, cp); row && (form >= 5 || row->count)) {
            const auto offset = form >= 5 ? row->compatibility : row->canonical;
            const auto count = form >= 5 ? row->expanded : row->count;
            for (unsigned j = 0; j < count; ++j) append(decomposed_units[offset + j]);
        } else {
            append(cp);
        }
    }
    // Sort non-starters stably, including a leading run without a starter.
    for (auto it = units.begin(); it != units.end();) {
        if (!it->order) { ++it; continue; }
        const auto first = it;
        while (it != units.end() && it->order) ++it;
        if (it - first > 1) std::stable_sort(first, it, [](Unit x, Unit y) { return x.order < y.order; });
    }
    if (form == 1 || form == 5) {
        std::size_t starter = units.size(), out = 0;
        uint8_t previous = 0;
        for (const auto unit : units) {
            if (starter < out && (!previous || previous < unit.order)) {
                if (const auto combined = compose(units[starter].cp, unit.cp)) {
                    units[starter].cp = combined;
                    continue;
                }
            }
            if (!unit.order) starter = out;
            previous = unit.order;
            units[out++] = unit;
        }
        units.resize(out);
    }
    std::u16string result;
    for (auto unit : units) {
        if (unit.cp > 0xffff) {
            result.push_back(static_cast<char16_t>(0xd800 + ((unit.cp - 0x10000) >> 10)));
            unit.cp = 0xdc00 + (unit.cp & 1023);
        }
        result.push_back(static_cast<char16_t>(unit.cp));
    }
    return result;
}

}  // namespace normalization

std::u16string normalize_text(std::u16string_view input, uint32_t form) {
    return normalization::transform(input, form);
}

uint32_t ordinal_string_hash(std::u16string_view text, bool fold) {
    // Hash values are private to a process. All pools and overloads share
    // one seed and the same ordinal case mapping as compare_ignore_case.
    static const uint64_t seed = []() -> uint64_t {
        try {
            std::random_device random;
            return (static_cast<uint64_t>(random()) << 32) | random();
        } catch (const std::exception&) {
            throw StorageError{5, "string hash entropy unavailable"};
        }
    }();
    uint64_t hash = seed;
    const auto add = [&](uint32_t unit) {
        hash = (hash ^ unit) * UINT64_C(1099511628211);
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (fold && high_unit(text[i]) && i + 1 < text.size() && low_unit(text[i + 1])) {
            const auto upper = char_case(pair_value(text[i], text[i + 1]), true);
            add(upper);
            ++i;
        } else {
            add(fold ? ordinal_upper(text[i]) : text[i]);
        }
    }
    return static_cast<uint32_t>(hash ^ (hash >> 32));
}

int32_t compare_char_text(std::u16string_view a, std::u16string_view b, bool fold) {
    return fold ? compare_ignore_case(a, b) : compare_units(a, b, false);
}

int32_t find_char_text(std::u16string_view a, std::u16string_view b, bool fold, bool reverse) {
    if (b.empty()) return reverse ? static_cast<int32_t>(a.size()) : 0;
    if (b.size() > a.size()) return -1;
    const auto found = Pattern(b, fold).find(a, 0, reverse);
    return found == a.npos ? -1 : static_cast<int32_t>(found);
}

StringPool::StringPool() : values_(1) {
    interned_.emplace(values_.front(), empty_id);
}

StringPool::StringPool(const Plan& plan) : StringPool() {
    attach(plan);
}

void StringPool::attach(const Plan& plan) {
    for (const auto& [token, value] : plan.literals) {
        const auto known = literals_.find(token);
        if (known != literals_.end() && text(known->second) != value) {
            throw StorageError{3, "conflicting typed string literal"};
        }
    }
    for (const auto& [token, value] : plan.literals) {
        if (literals_.count(token)) {
            continue;
        }
        const auto existing = interned_.find(value);
        if (existing != interned_.end()) {
            literals_.emplace(token, existing->second);
            continue;
        }
        const auto id = empty_id + static_cast<uint32_t>(values_.size());
        values_.push_back(value);
        try {
            interned_.emplace(values_.back(), id);
        } catch (...) {
            values_.pop_back();
            throw;
        }
        literals_.emplace(token, id);
    }
}

uint32_t StringPool::literal(uint32_t token) const {
    const auto it = literals_.find(token);
    if (it == literals_.end()) {
        throw StorageError{3, "unknown typed string literal"};
    }
    return it->second;
}

const std::u16string& StringPool::text(uint32_t id) const {
    if (!id) {
        throw StorageError{6, "System.NullReferenceException"};
    }
    if (id < empty_id || id - empty_id >= values_.size()) {
        throw StorageError{3, "invalid typed string reference"};
    }
    return values_[id - empty_id];
}

void StringPool::check_length(std::size_t length) const {
    if (remaining_ < slot_charge || length > (remaining_ - slot_charge) / sizeof(char16_t)) {
        throw StorageError{7, "typed string budget exhausted"};
    }
}

uint32_t StringPool::publish(std::u16string value) {
    const auto length = value.size();
    check_length(length);
    const auto id = empty_id + static_cast<uint32_t>(values_.size());
    values_.push_back(std::move(value));
    remaining_ -= slot_charge + length * sizeof(char16_t);
    return id;
}

// Invariant symbols and readonly Boolean fields share literal identities.
uint32_t StringPool::symbol(std::u16string_view value) {
    const auto entry = interned_.find(value);
    if (entry != interned_.end()) return entry->second;
    const auto id = create(value);
    interned_.emplace(text(id), id);
    return id;
}

uint32_t StringPool::create(std::u16string_view value) try {
    if (value.empty()) {
        return empty_id;
    }
    check_length(value.size());
    return publish(std::u16string(value));
} catch (const std::bad_alloc&) {
    throw StorageError{7, "typed string allocation failed"};
}

namespace {

void printable(std::u16string_view value) {
    for (const auto unit : value) {
        if (unit < 32 || unit > 126) throw StorageError{5, "unsupported invariant collation character"};
    }
}

// Primary weights for U+0020..007E. Derived from sorting this complete
// alphabet with the .NET 10.0.14 invariant reference. Case breaks ties
// only after the whole primary sequence matched, lowercase before uppercase.
int32_t invariant_compare(std::u16string_view a, std::u16string_view b, bool fold) {
    printable(a);
    printable(b);
    static constexpr std::u16string_view order = u" _-,;:!?.'\"()[]{}@*/\\&#%`^+<=>|~$0123456789abcdefghijklmnopqrstuvwxyz";
    const auto primary = [](char16_t c) { return c >= u'A' && c <= u'Z' ? c + 32 : int{c}; };
    int32_t secondary = 0;
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
        if (a[i] == b[i]) continue;
        const auto left = static_cast<char16_t>(primary(a[i]));
        const auto right = static_cast<char16_t>(primary(b[i]));
        if (left != right) return order.find(left) < order.find(right) ? -1 : 1;
        if (!fold && !secondary) secondary = a[i] > b[i] ? -1 : 1;
    }
    return a.size() == b.size() ? secondary : a.size() < b.size() ? -1 : 1;
}

}  // namespace

namespace {

enum class Break : uint8_t {
    Other, Control, CR, LF, ZWJ, Extend, Spacing, Regional, Prepend, Pictographic,
    L, V, T, Hangul, LV, LVT
};

Break grapheme_class(uint32_t scalar) {
    struct Change { uint32_t first; Break kind; };
    static constexpr Change classes[] = {
#include "vm/typed/grapheme_data.inc"
    };
    const auto limit = classes + sizeof(classes) / sizeof(*classes);
    const auto it = std::upper_bound(classes, limit, scalar,
        [](uint32_t value, const Change& entry) { return value < entry.first; });
    const auto kind = (it - 1)->kind;
    if (kind != Break::Hangul) return kind;
    return (scalar - 0xac00) % 28 == 0 ? Break::LV : Break::LVT;
}

bool grapheme_control(Break kind) {
    return kind == Break::Control || kind == Break::CR || kind == Break::LF;
}

// Extended grapheme clusters are measured in UTF-16 units, including at a
// caller-supplied offset in the middle of a surrogate pair.
uint32_t first_element_length(std::u16string_view text) {
    Break previous = Break::Other;
    bool pictographic = false;
    bool joiner_after_picture = false;
    bool odd_regional = false;
    std::size_t index = 0;
    while (index < text.size()) {
        const auto start = index;
        const auto first = text[index++];
        uint32_t scalar = first;
        if (high_unit(first) && index < text.size() && low_unit(text[index])) {
            scalar = pair_value(first, text[index++]);
        }
        const auto next = grapheme_class(scalar);
        if (start && !(previous == Break::CR && next == Break::LF)) {
            const bool hangul =
                (previous == Break::L && (next == Break::L || next == Break::V ||
                                          next == Break::LV || next == Break::LVT)) ||
                ((previous == Break::LV || previous == Break::V) && (next == Break::V || next == Break::T)) ||
                ((previous == Break::LVT || previous == Break::T) && next == Break::T);
            const bool connected = hangul || next == Break::Extend || next == Break::ZWJ ||
                next == Break::Spacing || previous == Break::Prepend ||
                (joiner_after_picture && next == Break::Pictographic) ||
                (odd_regional && next == Break::Regional);
            if (grapheme_control(previous) || grapheme_control(next) || !connected) {
                return static_cast<uint32_t>(start);
            }
        }
        joiner_after_picture = next == Break::ZWJ && pictographic;
        pictographic = next == Break::Pictographic || (next == Break::Extend && pictographic);
        odd_regional = next == Break::Regional && !odd_regional;
        previous = next;
    }
    return static_cast<uint32_t>(index);
}

}  // namespace

std::vector<int32_t> StringPool::element_starts(uint32_t source) const {
    nonnull(source);
    const std::u16string_view value = text(source);
    std::vector<int32_t> starts;
    for (std::size_t i = 0; i < value.size();) {
        starts.push_back(static_cast<int32_t>(i));
        i += first_element_length(value.substr(i));
    }
    return starts;
}

#include "vm/typed/invariant_text.inc"

const std::vector<int32_t>& StringPool::number_group_values(StringOp op, uint32_t receiver) const {
    static const std::vector<int32_t> invariant{3};
    const auto saved = group_sizes_.find(receiver);
    if (saved == group_sizes_.end()) return invariant;
    const auto values = saved->second.find(op);
    return values == saved->second.end() ? invariant : values->second;
}

uint32_t StringPool::globalization(StringOp op, uint32_t receiver, const std::vector<uint32_t>& args) {
    if (op == StringOp::NormalizeExtension || op == StringOp::TestExtension || op == StringOp::NormalizedLength) {
        const auto id = args.at(0);
        nonnull(id);
        const auto& source = text(id);
        auto result = normalize_text(source, args.size() == 1 ? 1 : args.at(1));
        if (op == StringOp::NormalizedLength) return static_cast<uint32_t>(result.size());
        if (op == StringOp::TestExtension) return result == source;
        return result == source ? id : publish(std::move(result));
    }
    // Only the invariant culture and its CompareInfo have representations in this pool.
    using Op = StringOp;
    if (const auto* property = invariant_property(op)) {
        if (!args.empty()) {
            const auto value = args[0];
            // Most setters validate the argument before checking writability.
            // Separator and digit-shape setters perform that check first.
            const bool separator = property->nonempty || op == Op::CurrencyGroupSeparator ||
                                   op == Op::GroupSeparator || op == Op::PercentGroupSeparator;
            if (immutable_provider(receiver) && (separator || op == Op::DigitShape))
                throw StorageError{6, "System.InvalidOperationException"};
            if (property->text) {
                if (!value) throw CultureArgumentError{"System.ArgumentNullException", u"value"};
                if (property->nonempty && text(value).empty())
                    throw CultureArgumentError{"System.ArgumentException", u"value"};
            } else if (value > property->maximum) {
                if (op == Op::DigitShape) throw CultureArgumentError{"System.ArgumentException", u"value"};
                throw CultureArgumentError{"System.ArgumentOutOfRangeException", u"value"};
            }
            if (immutable_provider(receiver)) throw StorageError{6, "System.InvalidOperationException"};
            provider_overrides_[receiver][op] = value;
            return 0;
        }
        const auto data = provider_overrides_.find(receiver);
        if (data != provider_overrides_.end()) {
            const auto found = data->second.find(op);
            if (found != data->second.end()) return found->second;
        }
        return property->text ? symbol(property->text) : property->initial;
    }
    switch (op) {
    case Op::ProviderReadOnly: return immutable_provider(receiver);
    case Op::NewCultureName: case Op::SpecificCulture:
        if (!args.at(0)) {
            if (op == Op::SpecificCulture) throw StorageError{6, "System.NullReferenceException"};
            throw CultureArgumentError{"System.ArgumentNullException", u"name"};
        }
        if (!text(args[0]).empty()) throw StorageError{5, "unsupported culture name"};
        return new_provider(0, false);
    case Op::NewCultureId:
        if (args.at(0) > INT32_MAX) throw CultureArgumentError{"System.ArgumentOutOfRangeException", u"culture"};
        if (!args[0]) throw CultureArgumentError{"System.Globalization.CultureNotFoundException", u"culture"};
        if (args[0] != 127) throw StorageError{5, "unsupported culture id"};
        return new_provider(0, false);
    case Op::NewNumberInfo: return new_provider(0x10000u, false);
    case Op::ConsoleCulture: {
        auto& fallback = console_fallbacks_[receiver];
        if (!fallback) fallback = new_provider(0, true);
        return fallback;
    }
    case Op::DefaultCulture: case Op::DefaultUICulture: {
        auto& current = op == Op::DefaultCulture ? default_culture_ : default_ui_culture_;
        if (args.empty()) return current;
        current = args[0];
        return 0;
    }
    case Op::TextTitle: return title_case(args.at(0));
    case Op::SortableText: return sortable_text(text(args.at(0)));
    case Op::SortableChar: return sortable_category(char_value(CharOp::GetUnicodeCategory, static_cast<int32_t>(args.at(0))));
    case Op::NumberInfo: return 0x10000u + (receiver ? receiver : 1u);
    case Op::NumberProvider:
        // Projected number providers already carry the culture's number format identity.
        return 0x10000u | (args.at(0) ? args[0] : 1u);
    case Op::TextInfo: return 0x20000u + receiver;
    case Op::NativeDigits: {
        if (!args.empty()) {
            if (immutable_provider(receiver)) throw StorageError{6, "System.InvalidOperationException"};
            if (!args[0]) throw CultureArgumentError{"System.ArgumentNullException", u"nativeDig"};
            const auto& digits = array(args[0]);
            if (digits.size() != 10) throw CultureArgumentError{"System.ArgumentException", u"value"};
            for (int i = 0; i < 10; ++i) {
                if (!digits[i]) throw CultureArgumentError{"System.ArgumentNullException", u"value"};
                const auto& s = text(digits[i]);
                if (s.empty() || s.size() != scalar_units(s, 0) ||
                    (char_value(CharOp::DecimalDigit, s, 0) != i && char_value(CharOp::GetUnicodeCategory, s, 0) != 17)) {
                    throw CultureArgumentError{"System.ArgumentException", u"value"};
                }
            }
            provider_overrides_[receiver][op] = args[0];
            return 0;
        }
        const auto found = provider_overrides_.find(receiver);
        const auto custom = found != provider_overrides_.end() && found->second.count(op) ? found->second.at(op) : 0u;
        const auto digits = new_array(10);
        for (int32_t i = 0; i < 10; ++i) {
            const auto unit = static_cast<char16_t>(u'0' + i);
            set_element(digits, i, custom ? element(custom, i) : symbol({&unit, 1}));
        }
        return digits;
    }
    case Op::AnsiPage: return 1252;
    case Op::OemPage: return 437;
    case Op::MacPage: return 10000;
    case Op::EbcdicPage: return 37;
    case Op::TextLowerUnit: case Op::TextUpperUnit:
        return char_case(static_cast<char16_t>(args.at(0)), op == Op::TextUpperUnit);
    case Op::TextLower: case Op::TextUpper:
        nonnull(args.at(0));
        return invariant_case(args[0], op == Op::TextUpper);
    case Op::CultureName: return empty_id;
    case Op::CultureDisplay: return create(u"Invariant Language (Invariant Country)");
    case Op::CultureIso: return create(u"iv");
    case Op::CultureIso3: return create(u"ivl");
    case Op::CultureWindows3: return create(u"IVL");
    case Op::CultureId: return 127;
    case Op::CultureTypes: return 6; // SpecificCultures | InstalledWin32Cultures
    case Op::CultureFalse: return 0;
    case Op::CultureTrue: case Op::CultureParent: return 1;
    case Op::CultureReadOnly: nonnull(args.at(0)); return freeze_provider(args[0]);
    case Op::CultureCompare: return receiver;
    case Op::NextElement:
    case Op::NextElementLength: {
        nonnull(args.at(0));
        const std::u16string_view value = text(args[0]);
        const auto start = args.size() == 2 ? args[1] : 0;
        if (start > value.size()) range_error();
        const auto length = first_element_length(value.substr(start));
        if (op == Op::NextElementLength) return length;
        return substring(args[0], static_cast<int32_t>(start), static_cast<int32_t>(length));
    }
    case Op::CultureByPair:
        if (!args.at(0)) throw CultureArgumentError{"System.ArgumentNullException", u"name"};
        if (!args.at(1)) throw CultureArgumentError{"System.ArgumentNullException", u"altName"};
        if (text(args[0]).empty() && text(args[1]).empty()) return 4;
        throw StorageError{5, "unsupported culture pair"};
    case Op::CultureByName:
    case Op::LookupName:
        if (!args.at(0)) throw CultureArgumentError{"System.ArgumentNullException", u"name"};
        if (text(args[0]).empty()) return 2;
        throw StorageError{5, "unsupported comparison culture"};
    case Op::CultureById:
    case Op::LookupId:
        if (!args.at(0) || args[0] > INT32_MAX)
            throw CultureArgumentError{"System.ArgumentOutOfRangeException", u"culture"};
        if (args.at(0) == 127) return 3;
        throw StorageError{5, "unsupported comparison culture"};
    default: break;
    }

    const bool compare = op == Op::InfoCompare;
    const bool hash = op == Op::InfoHash;
    const bool edge = op == Op::InfoPrefix || op == Op::InfoSuffix;
    const bool unit = op == Op::InfoUnit || op == Op::InfoUnitOptions ||
                      op == Op::InfoLastUnit || op == Op::InfoLastUnitOptions;
    const bool explicit_options = hash || (compare && args.size() % 2) || (edge && args.size() == 3) ||
        op == Op::InfoIndexOptions || op == Op::InfoUnitOptions ||
        op == Op::InfoLastOptions || op == Op::InfoLastUnitOptions;
    const auto mode = explicit_options ? args.back() : 0u;
    const bool ordinal = mode == 0x40000000u || mode == 0x10000000u;
    const bool fold = mode == 1 || mode == 0x10000000u;
    if (!compare) {
        nonnull(args.at(0));
        if (!unit && !hash) nonnull(args.at(1));
    }
    if (!ordinal && mode > 1) {
        const uint32_t valid = compare || hash ? 0x2000003fu : 0x1fu;
        if (mode & ~valid) throw StorageError{6, "System.ArgumentException"};
        throw StorageError{5, "unsupported invariant comparison options"};
    }
    const auto count = args.size() - (explicit_options ? 1u : 0u);
    if (compare) {
        const auto stride = count / 2;
        const auto slice = [&](std::size_t index) {
            const auto id = args.at(index);
            const std::u16string_view s = text(id ? id : empty_id);
            const auto offset = stride > 1 ? args.at(index + 1) : 0;
            if (offset > s.size()) range_error();
            const auto length = stride > 2 ? args.at(index + 2) : s.size() - offset;
            if (length > s.size() - offset) range_error();
            return s.substr(offset, length);
        };
        const auto a = slice(0);
        const auto b = slice(stride);
        if (!args[0] || !args[stride]) return args[0] == args[stride] ? 0u : args[0] ? 1u : UINT32_MAX;
        if (!ordinal) return static_cast<uint32_t>(invariant_compare(a, b, fold));
        return static_cast<uint32_t>(fold ? compare_ignore_case(a, b) : compare_units(a, b, false));
    }

    const std::u16string_view source = text(args[0]);
    if (!ordinal) printable(source);
    if (hash) return ordinal_string_hash(source, fold);
    const auto ch = static_cast<char16_t>(args[1]);
    const std::u16string_view part = unit ? std::u16string_view(&ch, 1) : std::u16string_view(text(args[1]));
    if (!ordinal) printable(part);
    if (edge) {
        if (part.size() > source.size()) return 0;
        const auto offset = op == Op::InfoPrefix ? 0 : source.size() - part.size();
        const auto segment = source.substr(offset, part.size());
        return fold ? compare_ignore_case(segment, part) == 0 : segment == part;
    }
    if (op < Op::InfoIndex || op > Op::InfoLastUnitOptions) require(false);
    std::vector<uint32_t> window(args.begin() + 1, args.end() - (explicit_options ? 1 : 0));
    window.push_back(fold ? 5u : 4u);
    return find_text(source, part, window, op >= Op::InfoLast);
}

uint32_t StringPool::culture(StringOp op, uint32_t receiver, const std::vector<uint32_t>& args) {
    if (op == StringOp::Compare || op == StringOp::CompareRange || op == StringOp::CompareOptions ||
        op == StringOp::CompareTo) {
        const bool options = op == StringOp::CompareOptions;
        const bool instance = op == StringOp::CompareTo;
        const bool range = op == StringOp::CompareRange || (options && args.size() == 7);
        const auto left = instance ? receiver : args.at(0);
        const auto right = args.at(instance ? 0 : range ? 2 : 1);
        const auto flag = range ? 5u : 2u;
        const auto mode = options ? args.back() : args.size() > flag && args[flag] ? 1u : 0u;
        std::u16string_view a = text(left ? left : empty_id);
        std::u16string_view b = text(right ? right : empty_id);
        if (range) {
            if (args[1] > a.size() || args[3] > b.size() || args[4] > INT32_MAX ||
                ((!left || !right) && args[4] != 0)) range_error();
            a = a.substr(args[1], args[4]);
            b = b.substr(args[3], args[4]);
        }
        if (mode == 0x40000000u || mode == 0x10000000u) {
            std::vector<uint32_t> ordinal(args.begin(), args.end() - 2);
            ordinal.push_back(mode == 0x40000000u ? 4u : 5u);
            return invoke(Builtin::StringCompare, 0, ordinal);
        }
        if (mode > 1) throw StorageError{5, "unsupported culture comparison options"};
        if (!left || !right) return left == right ? 0u : left ? 1u : UINT32_MAX;
        return static_cast<uint32_t>(invariant_compare(a, b, mode != 0));
    }
    const std::u16string_view input = text(receiver);
    if (op == StringOp::Upper || op == StringOp::Lower) return invariant_case(receiver, op == StringOp::Upper);
    if (op == StringOp::Normalize || op == StringOp::IsNormalized) {
        const auto form = args.empty() ? 1u : args.front();
        auto result = normalize_text(input, form);
        if (op == StringOp::IsNormalized) return input == result;
        return input == result ? receiver : publish(std::move(result));
    }
    nonnull(args.at(0));
    const std::u16string_view part = text(args[0]);
    // Printable invariant strings have no ignored units, expansions or
    // contractions. Only this domain can use the fixed-width matcher.
    printable(input);
    printable(part);
    if (op == StringOp::Find || op == StringOp::FindLast) {
        auto search = args;
        search.push_back(4);
        return find_text(input, part, search, op == StringOp::FindLast);
    }
    if (op == StringOp::CultureReplace) {
        const auto& replacement = text(args[1] ? args[1] : empty_id);
        // A successful cultural replacement returns new storage, even if
        // oldValue and newValue have identical content.
        if (!args[2] && part.size() == 1 && part == replacement && input.find(part) != input.npos) return create(input);
        return replace(receiver, part, replacement, args[2] != 0);
    }
    if (op == StringOp::Prefix || op == StringOp::Suffix) {
        if (part.size() > input.size()) return 0;
        const auto start = op == StringOp::Prefix ? 0 : input.size() - part.size();
        return invariant_compare(input.substr(start, part.size()), part, args.size() > 1 && args[1]) == 0;
    }
    throw StorageError{3, "invalid cultural operation"};
}

uint32_t StringPool::concat(uint32_t left, uint32_t right) {
    const uint32_t ids[] = {left, right};
    return join(ids, 2);
}

uint32_t StringPool::new_array(int32_t length) {
    if (length < 0) throw StorageError{6, "System.OverflowException"};
    const auto size = static_cast<std::size_t>(length);
    if (remaining_ < slot_charge || size > (remaining_ - slot_charge) / sizeof(uint32_t)) {
        throw StorageError{7, "typed string array budget exhausted"};
    }
    arrays_.emplace_back(size, 0u);
    remaining_ -= slot_charge + size * sizeof(uint32_t);
    return static_cast<uint32_t>(arrays_.size());
}

const std::vector<uint32_t>& StringPool::array(uint32_t id) const {
    nonnull(id);
    if (linked_arrays_) {
        if (const auto* value = linked_arrays_->find(Kind::StringArray, id))
            return value->strings->array(value->local_id);
    }
    require(id <= arrays_.size());
    return arrays_[id - 1];
}

int32_t StringPool::array_length(uint32_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    return static_cast<int32_t>(array(id).size());
}

uint32_t StringPool::element(uint32_t id, int32_t index) const {
    const auto length = array_length(id);
    if (index < 0 || index >= length) throw StorageError{6, "System.IndexOutOfRangeException"};
    return arrays_[id - 1][static_cast<uint32_t>(index)];
}

void StringPool::set_element(uint32_t id, int32_t index, uint32_t value) {
    (void)element(id, index);
    if (value) (void)text(value);
    arrays_[id - 1][static_cast<uint32_t>(index)] = value;
}

uint32_t StringPool::concat_spans(const std::vector<std::u16string_view>& parts) {
    std::size_t length = 0;
    for (const auto part : parts) {
        length += part.size();
        check_length(length);
    }
    if (!length) return empty_id;
    std::u16string result;
    result.reserve(length);
    for (const auto part : parts) result.append(part);
    return publish(std::move(result));
}

uint32_t StringPool::join_array(const std::vector<uint32_t>& values, std::u16string_view separator,
                                uint32_t start, uint32_t count) {
    if (start > values.size() || count > values.size() - start) range_error();
    if (!count) return empty_id;
    if (count == 1) return values[start] ? values[start] : empty_id;
    std::size_t length = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (i) length += separator.size();
        if (values[start + i]) length += text(values[start + i]).size();
        check_length(length);
    }
    if (!length) return empty_id;
    std::u16string result;
    result.reserve(length);
    for (uint32_t i = 0; i < count; ++i) {
        if (i) result.append(separator);
        if (values[start + i]) result.append(text(values[start + i]));
    }
    return publish(std::move(result));
}

uint32_t StringPool::character_set(StringOp op, uint32_t receiver, std::u16string_view units,
                                   const std::vector<uint32_t>& args) {
    const auto& source = text(receiver);
    const bool reverse = op == StringOp::LastIndexAny;
    const UnitSet matches(units);
    if (op == StringOp::IndexAny || reverse) {
        nonnull(args.at(0));
        if (reverse && source.empty()) return UINT32_MAX;
        auto start = args.size() >= 2 ? args[1] : reverse ? source.size() - 1 : 0;
        if (reverse ? start >= source.size() : start > source.size()) range_error();
        const auto available = reverse ? start + 1 : source.size() - start;
        const auto count = args.size() == 3 ? args[2] : available;
        if (count > available) range_error();
        if (units.empty()) return UINT32_MAX;
        for (std::size_t i = 0; i < count; ++i) {
            const auto index = reverse ? start - i : start + i;
            if (matches.contains(source[index])) return static_cast<uint32_t>(index);
        }
        return UINT32_MAX;
    }
    std::size_t first = 0, last = source.size();
    if (op != StringOp::TrimEnd) {
        while (first < last && matches.contains(source[first])) ++first;
    }
    if (op != StringOp::TrimStart) {
        while (last > first && matches.contains(source[last - 1])) --last;
    }
    return substring(receiver, static_cast<int32_t>(first), static_cast<int32_t>(last - first));
}

uint32_t StringPool::split(StringOp op, uint32_t receiver, std::u16string_view units, uint32_t separators,
                           uint32_t count, uint32_t options) {
    if (count > INT32_MAX) range_error();
    if (options > 3) throw StorageError{6, "System.ArgumentException"};
    if (!count) return new_array(0);
    const std::u16string_view source = text(receiver);
    const bool trim_entries = (options & 2u) != 0;
    const bool skip_empty = (options & 1u) != 0;
    const auto* strings = op == StringOp::SplitStrings && separators ? &array(separators) : nullptr;
    const UnitSet matches(op == StringOp::SplitText ? std::u16string_view{} : units);
    std::optional<Pattern> pattern;
    if (op == StringOp::SplitText && !units.empty()) pattern.emplace(units);
    // String[] separators are ordered: the first matching element wins,
    // including when another separator shares its prefix.
    std::size_t work = 32 * 1024 * 1024;
    const auto next = [&](std::size_t from, std::size_t& width) {
        if (op == StringOp::SplitText) {
            width = units.size();
            return pattern ? pattern->find(source, from) : source.npos;
        }
        for (auto i = from; i < source.size(); ++i) {
            if (strings && !strings->empty()) {
                for (const auto id : *strings) {
                    const auto& separator = text(id ? id : empty_id);
                    const auto cost = separator.size() + 1;
                    if (cost > work) throw StorageError{7, "typed string separator budget exhausted"};
                    work -= cost;
                    if (!separator.empty() && source.substr(i, separator.size()) == separator) {
                        width = separator.size();
                        return i;
                    }
                }
            } else if (matches.contains(source[i])) {
                width = 1;
                return i;
            }
        }
        return source.npos;
    };
    std::vector<uint32_t> parts;
    const auto append = [&](std::size_t begin, std::size_t end, bool last) {
        if (trim_entries) {
            while (begin < end && white_space(source[begin])) ++begin;
            while (end > begin && white_space(source[end - 1])) --end;
        }
        if (begin == end && skip_empty) return true;
        if (!last && parts.size() == count - 1) return false;
        if (parts.size() >= remaining_ / sizeof(uint32_t)) {
            throw StorageError{7, "typed string array budget exhausted"};
        }
        parts.push_back(substring(receiver, static_cast<int32_t>(begin), static_cast<int32_t>(end - begin)));
        return true;
    };
    std::size_t from = 0;
    while (count > 1 && from < source.size()) {
        std::size_t width = 0;
        const auto end = next(from, width);
        if (end == source.npos || !append(from, end, false)) break;
        from = end + width;
    }
    append(from, source.size(), true);
    const auto id = new_array(static_cast<int32_t>(parts.size()));
    arrays_[id - 1].swap(parts);
    return id;
}

uint32_t StringPool::join(const uint32_t* ids, std::size_t count) {
    std::size_t length = 0, pieces = 0;
    uint32_t single = empty_id;
    for (std::size_t i = 0; i < count; ++i) {
        if (ids[i] && !text(ids[i]).empty()) {
            single = ids[i];
            ++pieces;
            length += text(single).size(); // at most four bounded strings
        }
    }
    if (pieces < 2) {
        return single;
    }
    check_length(length);
    std::u16string result;
    result.reserve(length);
    for (std::size_t i = 0; i < count; ++i) {
        if (ids[i]) {
            result += text(ids[i]);
        }
    }
    return publish(std::move(result));
}

uint32_t StringPool::substring(uint32_t id, int32_t start) {
    const auto& value = text(id);
    if (start < 0 || static_cast<std::size_t>(start) > value.size()) {
        range_error();
    }
    return start == 0 ? id : substring(id, start, static_cast<int32_t>(value.size()) - start);
}

uint32_t StringPool::substring(uint32_t id, int32_t start, int32_t length) {
    const auto& value = text(id);
    if (start < 0 || length < 0 || static_cast<std::size_t>(start) > value.size() ||
        static_cast<std::size_t>(length) > value.size() - static_cast<std::size_t>(start)) {
        range_error();
    }
    if (length == 0) {
        return empty_id;
    }
    if (static_cast<std::size_t>(length) == value.size()) {
        return id;
    }
    check_length(static_cast<std::size_t>(length));
    return publish(value.substr(static_cast<std::size_t>(start), static_cast<std::size_t>(length)));
}

bool StringPool::equal(uint32_t left, uint32_t right) const {
    if (!left || !right) {
        if (left != right) {
            (void)text(left ? left : right);
        }
        return left == right;
    }
    return text(left) == text(right);
}

int32_t StringPool::index_of(uint32_t id, char16_t unit) const {
    const auto index = text(id).find(unit);
    return index == std::u16string::npos ? -1 : static_cast<int32_t>(index);
}

uint32_t StringPool::splice(uint32_t receiver, std::size_t start,
                            std::size_t removed, uint32_t insertion) {
    const auto& source = text(receiver);
    if (start > source.size() || removed > source.size() - start) {
        range_error();
    }
    // A zero insertion ID denotes Remove. For Insert into an empty receiver,
    // even a distinct zero-length argument keeps its own identity.
    const auto& added = text(insertion ? insertion : empty_id);
    if (insertion && source.empty()) {
        return insertion;
    }
    if (!removed && added.empty()) {
        return receiver;
    }
    if (removed == source.size()) {
        return empty_id;
    }
    const auto length = source.size() - removed + added.size();
    check_length(length);
    std::u16string result;
    result.reserve(length);
    result.append(source, 0, start);
    result.append(added);
    result.append(source, start + removed);
    return publish(std::move(result));
}

uint32_t StringPool::trim(uint32_t receiver, Builtin op, const std::vector<uint32_t>& args) {
    require(args.size() <= 1);
    const auto& source = text(receiver);
    const auto matches = [&](char16_t unit) {
        return args.empty() ? white_space(unit) : unit == static_cast<char16_t>(args[0]);
    };
    std::size_t begin = 0, end = source.size();
    if (op != Builtin::StringTrimEnd) {
        while (begin < end && matches(source[begin])) {
            ++begin;
        }
    }
    if (op != Builtin::StringTrimStart) {
        while (begin < end && matches(source[end - 1])) {
            --end;
        }
    }
    if (end - begin == source.size()) {
        return receiver;
    }
    return substring(receiver, static_cast<int32_t>(begin), static_cast<int32_t>(end - begin));
}

uint32_t StringPool::replace(uint32_t receiver, std::u16string_view old_text,
                             std::u16string_view new_text, bool fold) {
    const std::u16string_view source = text(receiver);
    if (old_text.empty()) {
        throw StorageError{6, "System.ArgumentException"};
    }
    // The single-character overload reuses the receiver for identical units.
    // A matched multi-unit replacement still creates a new string, even when
    // the contents are unchanged or all units are removed.
    if (old_text.size() > source.size() || (!fold && old_text.size() == 1 && old_text == new_text)) {
        return receiver;
    }
    const Pattern pattern(old_text, fold);
    const auto first = pattern.find(source);
    if (first == source.npos) {
        return receiver;
    }
    std::size_t length = source.size();
    for (auto pos = first; pos != source.npos; pos = pattern.find(source, pos + old_text.size())) {
        length = length - old_text.size() + new_text.size();
        if (new_text.size() > old_text.size()) {
            check_length(length);
        }
    }
    check_length(length);
    std::u16string result;
    result.reserve(length);
    std::size_t copied = 0;
    for (auto pos = first; pos != source.npos; pos = pattern.find(source, copied)) {
        result.append(source.substr(copied, pos - copied));
        result.append(new_text);
        copied = pos + old_text.size();
    }
    result.append(source.substr(copied));
    return publish(std::move(result));
}

uint32_t StringPool::replace_lines(uint32_t receiver, std::u16string_view replacement) {
    const std::u16string_view source = text(receiver);
    std::size_t copied = 0;
    std::u16string result;
    for (std::size_t i = 0; i < source.size();) {
        const auto width = newline_size(source, i);
        if (!width) {
            ++i;
            continue;
        }
        if (source.substr(i, width) != replacement) {
            const auto prefix = source.substr(copied, i - copied);
            check_length(result.size() + prefix.size() + replacement.size());
            result.append(prefix);
            result.append(replacement);
            copied = i + width;
        }
        i += width;
    }
    if (!copied) {
        return receiver;
    }
    check_length(result.size() + source.size() - copied);
    result.append(source.substr(copied));
    return result.empty() ? empty_id : publish(std::move(result));
}

uint32_t StringPool::invariant_case(uint32_t receiver, bool upper) {
    const auto& source = text(receiver);
    // The invariant fast path preserves identity for unchanged ASCII strings.
    // A non-ASCII unit selects the allocating path even for unchanged text.
    const char16_t first = upper ? u'a' : u'A';
    const auto change = std::find_if(source.begin(), source.end(), [first](char16_t c) {
        return c >= 0x80 || (c >= first && c < first + 26);
    });
    if (change == source.end()) {
        return receiver;
    }
    check_length(source.size());
    auto result = source;
    for (auto i = static_cast<std::size_t>(change - source.begin()); i < source.size(); ++i) {
        const auto c = source[i];
        if (high_unit(c) && i + 1 < source.size() && low_unit(source[i + 1])) {
            const auto scalar = pair_value(c, source[i + 1]);
            const auto mapped = char_case(scalar, upper) - 0x10000u;
            result[i] = static_cast<char16_t>(0xd800u + (mapped >> 10));
            result[++i] = static_cast<char16_t>(0xdc00u + (mapped & 0x3ffu));
        } else if (c < 0xd800 || c > 0xdfff) {
            result[i] = static_cast<char16_t>(char_case(c, upper));
        }
    }
    return publish(std::move(result));
}

uint32_t StringPool::format(std::u16string_view pattern, const uint32_t* ids, std::size_t count) {
    std::u16string result;
    std::size_t pos = 0;
    while (pos < pattern.size()) {
        const auto mark = pattern.find_first_of(u"{}", pos);
        const auto end = mark == pattern.npos ? pattern.size() : mark;
        check_length(result.size() + end - pos);
        result.append(pattern.substr(pos, end - pos));
        if (end == pattern.size()) {
            break;
        }
        pos = end + 1;
        if (pos < pattern.size() && pattern[pos] == pattern[end]) {
            check_length(result.size() + 1);
            result.push_back(pattern[pos++]);
            continue;
        }
        if (pattern[end] != u'{') {
            bad_format();
        }
        const auto item = read_item(pattern, pos);
        if (item.index >= count) {
            bad_format();
        }
        const auto& value = text(ids[item.index] ? ids[item.index] : empty_id);
        const auto total = std::max(item.width, value.size());
        check_length(result.size() + total);
        if (!item.left) {
            result.append(total - value.size(), u' ');
        }
        result.append(value);
        if (item.left) {
            result.append(total - value.size(), u' ');
        }
    }
    return result.empty() ? empty_id : publish(std::move(result));
}

uint32_t StringPool::invoke(Builtin op, uint32_t receiver,
                            const std::vector<uint32_t>& args) try {
    const auto count = args.size();
    switch (op) {
    case Builtin::StringRepeatCtor:
        require(count == 2);
        if (args[1] > INT32_MAX) {
            range_error();
        }
        if (!args[1]) {
            return empty_id;
        }
        check_length(args[1]);
        return publish(std::u16string(args[1], static_cast<char16_t>(args[0])));
    case Builtin::StringCopy: {
        require(count == 1);
        nonnull(args[0]);
        const auto& original = text(args[0]);
        check_length(original.size());
        return publish(original); // Copy preserves a distinct identity even for the empty string.
    }
    case Builtin::StringIntern:
    case Builtin::StringIsInterned: {
        require(count == 1);
        nonnull(args[0]);
        const auto& original = text(args[0]);
        if (op == Builtin::StringIntern) {
            return interned_.emplace(original, args[0]).first->second;
        }
        const auto existing = interned_.find(original);
        return existing == interned_.end() ? 0u : existing->second;
    }
    case Builtin::StringConcatObjects:
        require(count >= 1 && count <= 3);
        if (count == 1) {
            return args[0] ? args[0] : empty_id;
        }
        return join(args.data(), count);
    case Builtin::StringFormatObjects:
    case Builtin::StringFormatProviderObjects: {
        const std::size_t offset = op == Builtin::StringFormatProviderObjects ? 1 : 0;
        require(count >= offset + 2 && count <= offset + 4);
        require(!offset || !args[0]);
        nonnull(args[offset]);
        return format(text(args[offset]), args.data() + offset + 1, count - offset - 1);
    }
    case Builtin::StringEqual:
    case Builtin::StringEquals:
    case Builtin::StringNotEqual:
        require(count == 2);
        return equal(args[0], args[1]) != (op == Builtin::StringNotEqual);
    case Builtin::StringConcat:
        require(count >= 2 && count <= 4);
        return join(args.data(), count);
    case Builtin::StringIsNullOrEmpty:
    case Builtin::StringIsNullOrWhiteSpace:
        throw StorageError{3, "retired string predicate slot"};
    case Builtin::StringEqualsOrdinal: {
        require(count == 2 || count == 3);
        if (count == 2) (void)text(receiver);
        const auto left = count == 2 ? receiver : args[0];
        const auto right = args[count - 2];
        if (!ignore_case(args.back()) || !left || !right) return equal(left, right);
        return compare_ignore_case(text(left), text(right)) == 0;
    }
    case Builtin::StringCompare:
    case Builtin::StringCompareOrdinal: {
        bool fold = false;
        if (op == Builtin::StringCompare) {
            require(count == 3 || count == 6);
            fold = ignore_case(args.back());
        } else {
            require(count == 5);
        }
        const bool whole = count <= 3;
        const uint32_t left = args[0], right = args[whole ? 1 : 2];
        // Null ordering precedes range checks, even for negative lengths.
        if (!left || !right) {
            return left == right ? 0u : left ? 1u : UINT32_MAX;
        }
        std::u16string_view a = text(left), b = text(right);
        if (!whole) {
            if (args[1] > a.size() || args[3] > b.size() || args[4] > INT32_MAX) {
                range_error();
            }
            a = a.substr(args[1], args[4]);
            b = b.substr(args[3], args[4]);
        }
        return static_cast<uint32_t>(fold ? compare_ignore_case(a, b) : compare_units(a, b, whole));
    }
    default:
        break;
    }

    const auto& value = text(receiver);
    switch (op) {
    case Builtin::StringClone:
        require(!count);
        return receiver;
    case Builtin::StringToUpperInvariant:
    case Builtin::StringToLowerInvariant:
        require(!count);
        return invariant_case(receiver, op == Builtin::StringToUpperInvariant);
    case Builtin::StringGetTypeCode:
        require(!count);
        return 18; // System.TypeCode.String
    case Builtin::StringToStringProvider:
        require(count == 1 && !args[0]);
        return receiver;
    case Builtin::StringIndexOfCharOrdinal:
    case Builtin::StringContainsCharOrdinal: {
        require(count == 2);
        const auto unit = static_cast<char16_t>(args[0]);
        const auto found = Pattern({&unit, 1}, ignore_case(args[1])).find(value);
        if (op == Builtin::StringContainsCharOrdinal) return found != value.npos;
        return found == value.npos ? UINT32_MAX : static_cast<uint32_t>(found);
    }
    case Builtin::StringReplaceOrdinal: {
        require(count == 3);
        const bool fold = ignore_case(args[2]);
        nonnull(args[0]);
        return replace(receiver, text(args[0]), text(args[1] ? args[1] : empty_id), fold);
    }
    case Builtin::StringReplaceLineEndings:
        require(count <= 1);
        if (count) {
            nonnull(args[0]);
            return replace_lines(receiver, text(args[0]));
        }
        return replace_lines(receiver, platform_newline);
    case Builtin::StringLength:
        require(!count);
        return static_cast<uint32_t>(value.size());
    case Builtin::StringChar:
        require(count == 1);
        if (args[0] >= value.size()) {
            throw StorageError{6, "System.IndexOutOfRangeException"};
        }
        return value[args[0]];
    case Builtin::StringToString:
        require(!count);
        return receiver;
    case Builtin::StringInstanceEquals:
        require(count == 1);
        return equal(receiver, args[0]);
    case Builtin::StringIndexOf:
    case Builtin::StringLastIndexOf:
        return find_unit(value, args, op == Builtin::StringLastIndexOf);
    case Builtin::StringIndexOfString:
    case Builtin::StringLastIndexOfString:
        require(count >= 2 && count <= 4);
        nonnull(args[0]);
        (void)ignore_case(args.back());
        return find_text(value, text(args[0]), args, op == Builtin::StringLastIndexOfString);
    case Builtin::StringSubstring:
        require(count == 1 || count == 2);
        return count == 1 ? substring(receiver, interp::signed_bits(args[0]))
                          : substring(receiver, interp::signed_bits(args[0]), interp::signed_bits(args[1]));
    case Builtin::StringContainsChar:
        require(count == 1);
        return index_of(receiver, static_cast<char16_t>(args[0])) >= 0;
    case Builtin::StringContainsOrdinal: {
        require(count == 2);
        nonnull(args[0]);
        const bool fold = ignore_case(args[1]);
        const auto& needle = text(args[0]);
        return needle.size() <= value.size() && Pattern(needle, fold).find(value) != value.npos;
    }
    case Builtin::StringReplaceChar: {
        require(count == 2);
        const char16_t before = static_cast<char16_t>(args[0]);
        const char16_t after = static_cast<char16_t>(args[1]);
        return replace(receiver, {&before, 1}, {&after, 1});
    }
    case Builtin::StringReplace:
        require(count == 2);
        nonnull(args[0]);
        return replace(receiver, text(args[0]), text(args[1] ? args[1] : empty_id));
    case Builtin::StringRemove:
        require(count == 1 || count == 2);
        if (count == 1) {
            return substring(receiver, 0, interp::signed_bits(args[0]));
        }
        return splice(receiver, args[0], args[1], 0);
    case Builtin::StringInsert:
        require(count == 2);
        nonnull(args[1]); // null insertion precedes the start index check
        return splice(receiver, args[0], 0, args[1]);
    case Builtin::StringPadLeft:
    case Builtin::StringPadRight: {
        require(count == 1 || count == 2);
        const auto width = args[0];
        if (width > INT32_MAX) {
            range_error();
        }
        if (width <= value.size()) {
            return receiver;
        }
        check_length(width);
        const auto unit = count == 2 ? static_cast<char16_t>(args[1]) : u' ';
        std::u16string result;
        result.reserve(width);
        if (op == Builtin::StringPadLeft) {
            result.append(width - value.size(), unit);
            result.append(value);
        } else {
            result.append(value);
            result.append(width - value.size(), unit);
        }
        return publish(std::move(result));
    }
    case Builtin::StringTrim:
    case Builtin::StringTrimStart:
    case Builtin::StringTrimEnd:
        return trim(receiver, op, args);
    case Builtin::StringStartsWithChar:
    case Builtin::StringEndsWithChar:
        require(count == 1);
        return !value.empty() && (op == Builtin::StringStartsWithChar ? value.front() : value.back())
            == static_cast<char16_t>(args[0]);
    case Builtin::StringStartsWith:
    case Builtin::StringEndsWith: {
        require(count == 2);
        nonnull(args[0]);
        const bool fold = ignore_case(args[1]);
        const auto& part = text(args[0]);
        if (part.size() > value.size()) {
            return 0;
        }
        const auto start = op == Builtin::StringStartsWith ? 0 : value.size() - part.size();
        if (fold) return compare_ignore_case(std::u16string_view(value).substr(start, part.size()), part) == 0;
        return value.compare(start, part.size(), part) == 0;
    }
    default:
        throw StorageError{5, "unknown typed string operation"};
    }
} catch (const std::bad_alloc&) {
    throw StorageError{7, "typed string allocation failed"};
}

}  // namespace novaclr::vm::typed
