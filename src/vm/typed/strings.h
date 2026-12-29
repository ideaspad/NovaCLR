#ifndef NOVACLR_VM_TYPED_STRINGS_H
#define NOVACLR_VM_TYPED_STRINGS_H

#include "vm/typed/storage.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

std::u16string normalize_text(std::u16string_view input, uint32_t form);
uint32_t ordinal_string_hash(std::u16string_view text, bool fold);
int32_t compare_char_text(std::u16string_view a, std::u16string_view b, bool fold);
int32_t find_char_text(std::u16string_view a, std::u16string_view b, bool fold, bool reverse);

enum class ComparerOp : uint32_t {
    Current, CurrentIgnoreCase, Invariant, InvariantIgnoreCase, Ordinal, OrdinalIgnoreCase,
    FromComparison, IsOrdinal, Compare, Equals, Hash, Create, CreateOptions, IsCulture
};

enum class StringOp : uint32_t {
    ArrayCtor, SpanCtor, ToArray, CopyArray, CopySpan, TryCopy, ConcatSpans,
    IndexAny, LastIndexAny, Trim, TrimStart, TrimEnd, EqualsObject,
    ConcatArray, JoinText, JoinChar, SplitChars, SplitChar, SplitText, SplitStrings, SplitSpan,
    SplitCharsOptions, CompareOptions, FormatArray, HashText, HashSpan,
    Invariant, Compare, CompareRange, CompareTo, Find, FindLast, Prefix, Suffix, CultureReplace,
    Upper, Lower, Normalize, IsNormalized, Pin, WidePtr, NarrowPtr,
    Globalization, CultureName, CultureDisplay, CultureIso, CultureIso3, CultureWindows3,
    CultureId, CultureTypes, CultureFalse, CultureTrue, CultureParent, CultureCompare,
    LookupName, LookupId, InfoCompare, InfoPrefix, InfoSuffix, InfoHash,
    InfoIndex, InfoIndexOptions, InfoUnit, InfoUnitOptions,
    InfoLast, InfoLastOptions, InfoLastUnit, InfoLastUnitOptions,
    NextElement, NextElementLength, CultureByName, CultureById, CultureByPair, CultureReadOnly,
    NumberInfo, NumberProvider, TextInfo, NumberDecimalDigits, DecimalSeparator, GroupSeparator,
    GroupSizes, CurrencySymbol, PercentSymbol, PerMilleSymbol, PositiveSign, NegativeSign,
    NaNSymbol, PositiveInfinity, NegativeInfinity, NativeDigits, AnsiPage, OemPage, MacPage, EbcdicPage,
    TextLower, TextUpper, TextLowerUnit, TextUpperUnit, ElementStarts,
    NormalizeExtension, TestExtension, NormalizedLength, TryNormalize,
    ProviderReadOnly, NewCultureName, NewCultureId, NewNumberInfo, SpecificCulture,
    ConsoleCulture, DefaultCulture, SortableChar, SortableText, TextTitle, ListSeparator,
    CurrencyDecimalDigits, PercentDecimalDigits, CurrencyPositive, CurrencyNegative,
    PercentPositive, PercentNegative, NumberNegative, CurrencyDecimalSeparator,
    CurrencyGroupSeparator, PercentDecimalSeparator, PercentGroupSeparator, DigitShape,
    CurrencyGroups, PercentGroups, DefaultUICulture
};

struct CultureArgumentError { const char* type; const char16_t* parameter; };

// The current provider defines this host's globalization profile. The same
// profile backs GlobalizationMode.Settings and CultureInfo.CurrentCulture.
// Named cultures need their own provider and cannot use this identity.
inline constexpr Type runtime_culture_provider{Kind::InvariantCulture};

// Token zero remains CultureInfo. These distinct projected identities share
// the invariant provider storage kind but must not share receiver signatures.
inline constexpr Type invariant_number_info{Kind::InvariantCulture, 1};
inline constexpr Type invariant_text_info{Kind::InvariantCulture, 2};
// An interface spill is neither a concrete CultureInfo nor a null-only slot.
inline constexpr Type number_provider{Kind::InvariantCulture, 3};

// The owner may reuse a pool across plans from the same image. Literals and
// explicit String.Intern calls share identities. No plan view survives attach().
class StringPool final {
    friend class StringRoots;
    friend class LinkedInternalSubstring;
public:
    StringPool();
    explicit StringPool(const Plan& plan);
    StringPool(const StringPool&) = delete;
    StringPool& operator=(const StringPool&) = delete;
    void attach_arrays(const std::shared_ptr<ArrayStatics>& arrays) { linked_arrays_ = arrays; }
    void attach(const Plan& plan);
    uint32_t symbol(std::u16string_view value);
    uint32_t create(std::u16string_view value);
    uint32_t invoke(Builtin op, uint32_t receiver, const std::vector<uint32_t>& args);
    uint32_t literal(uint32_t token) const;
    const std::u16string& text(uint32_t id) const;
    uint32_t concat(uint32_t left, uint32_t right);
    uint32_t substring(uint32_t id, int32_t start);
    uint32_t substring(uint32_t id, int32_t start, int32_t length);
    bool equal(uint32_t left, uint32_t right) const;
    int32_t index_of(uint32_t id, char16_t unit) const;
    uint32_t new_array(int32_t length);
    int32_t array_length(uint32_t id) const;
    uint32_t element(uint32_t id, int32_t index) const;
    void set_element(uint32_t id, int32_t index, uint32_t value);
    const std::vector<uint32_t>& array(uint32_t id) const;
    uint32_t culture(StringOp op, uint32_t receiver, const std::vector<uint32_t>& args);
    uint32_t globalization(StringOp op, uint32_t receiver, const std::vector<uint32_t>& args);
    // Only CultureInfo and NumberFormatInfo are number providers. Handles
    // 1..4 name immutable cultures. Others are allocated by new_provider.
    bool number_provider_handle(uint32_t value) const {
        const auto id = value & 0xffffu;
        const auto index = id & 0x7fffu;
        return (value >> 16) <= 1 && ((id >= 1 && id <= 4) || (index >= 0x100 && index < next_provider_));
    }
    // The pre-existing scalar renderer is valid only for unchanged symbols.
    bool default_number_symbols(uint32_t provider) const {
        return !provider || !provider_overrides_.count(provider | 0x10000u);
    }
    const std::vector<int32_t>& number_group_values(StringOp op, uint32_t receiver) const;
    uint32_t number_groups(StringOp op, uint32_t receiver, Storage& storage, bool writing, uint32_t value);
    std::vector<int32_t> element_starts(uint32_t source) const;
    uint32_t concat_spans(const std::vector<std::u16string_view>& parts);
    uint32_t join_array(const std::vector<uint32_t>& values, std::u16string_view separator,
                        uint32_t start, uint32_t count);
    uint32_t format(std::u16string_view pattern, const uint32_t* ids, std::size_t count);
    uint32_t character_set(StringOp op, uint32_t receiver, std::u16string_view units,
                           const std::vector<uint32_t>& args);
    uint32_t split(StringOp op, uint32_t receiver, std::u16string_view units, uint32_t separators,
                   uint32_t count, uint32_t options);

private:
    uint32_t join(const uint32_t* ids, std::size_t count);
    uint32_t splice(uint32_t receiver, std::size_t start, std::size_t removed, uint32_t insertion);
    uint32_t trim(uint32_t receiver, Builtin op, const std::vector<uint32_t>& args);
    uint32_t replace(uint32_t receiver, std::u16string_view old_text, std::u16string_view new_text,
                     bool fold = false);
    uint32_t replace_lines(uint32_t receiver, std::u16string_view replacement);
    uint32_t invariant_case(uint32_t receiver, bool upper);
    uint32_t title_case(uint32_t receiver);
    uint32_t new_provider(uint32_t family, bool read_only);
    uint32_t freeze_provider(uint32_t handle);
    friend class LinkedStringConstruction;
    void check_length(std::size_t length) const;
    uint32_t publish(std::u16string value);

    std::map<uint32_t, uint32_t> literals_;
    // Low 16 bits distinguish the singleton, writable and read-only culture
    // handles. Number and text objects keep a separate high-word identity.
    uint32_t next_provider_ = 0x100;
    uint32_t default_culture_ = 0;
    uint32_t default_ui_culture_ = 0;
    std::map<uint32_t, uint32_t> console_fallbacks_;
    std::map<uint32_t, std::map<StringOp, std::vector<int32_t>>> group_sizes_;
    std::map<uint32_t, std::map<StringOp, uint32_t>> provider_overrides_;
    std::deque<std::u16string> values_; // references survive push_back
    std::deque<std::vector<uint32_t>> arrays_;
    std::map<std::u16string_view, uint32_t> interned_; // views into values_
    std::size_t remaining_ = 16 * 1024 * 1024;
    std::shared_ptr<ArrayStatics> linked_arrays_;
};

}  // namespace novaclr::vm::typed

#endif
