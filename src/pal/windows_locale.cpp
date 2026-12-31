#include "windows_locale.h"

#include "base/kernel.h"

#if defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <algorithm>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace novaclr::pal {

#if defined(_WIN32) && !defined(__EMSCRIPTEN__)

static_assert(sizeof(wchar_t) == sizeof(char16_t));
static_assert(sizeof(DWORD) == sizeof(std::uint32_t) && sizeof(DWORD) % sizeof(wchar_t) == 0);
static_assert(MUI_LANGUAGE_NAME == 8 && LOCALE_SNAME == 0x5c);
static_assert(LOCALE_RETURN_NUMBER == 0x20000000u && LOCALE_NOUSEROVERRIDE == 0x80000000u);
static_assert(LOCALE_NAME_MAX_LENGTH == 85);

namespace {

bool allowed_locale_int(std::uint32_t lctype) noexcept {
    constexpr std::uint32_t allowed_flags = LOCALE_RETURN_NUMBER | LOCALE_NOUSEROVERRIDE;
    if ((lctype & LOCALE_RETURN_NUMBER) == 0) {
        return false;
    }
    switch (lctype & ~allowed_flags) {
    case 1:     // LocaleNumberData.LanguageId (LOCALE_ILANGUAGE)
    case 11:    // LocaleNumberData.OemCodePage (LOCALE_IDEFAULTCODEPAGE)
    case 13:    // LocaleNumberData.MeasurementSystem (LOCALE_IMEASURE)
    case 17:    // LocaleNumberData.FractionalDigitsCount (LOCALE_IDIGITS)
    case 25:    // LocaleNumberData.MonetaryFractionalDigitsCount (LOCALE_ICURRDIGITS)
    case 27:    // LocaleNumberData.PositiveMonetaryNumberFormat (LOCALE_ICURRENCY)
    case 28:    // LocaleNumberData.NegativeMonetaryNumberFormat (LOCALE_INEGCURR)
    case 91:    // LocaleNumberData.GeoId (LOCALE_IGEOID)
    case 112:   // LocaleNumberData.ReadingLayout (LOCALE_IREADINGLAYOUT)
    case 116:   // LocaleNumberData.NegativePercentFormat (LOCALE_INEGATIVEPERCENT)
    case 117:   // LocaleNumberData.PositivePercentFormat (LOCALE_IPOSITIVEPERCENT)
    case 125:   // NlsIsEnsurePredefinedLocaleName (LOCALE_ICONSTRUCTEDLOCALE)
    case 4100:  // LocaleNumberData.AnsiCodePage (LOCALE_IDEFAULTANSICODEPAGE)
    case 4105:  // LocaleNumberData.CalendarType (LOCALE_ICALENDARTYPE)
    case 4108:  // LocaleNumberData.FirstDayOfWeek (LOCALE_IFIRSTDAYOFWEEK)
    case 4109:  // LocaleNumberData.FirstWeekOfYear (LOCALE_IFIRSTWEEKOFYEAR)
    case 4112:  // LocaleNumberData.NegativeNumberFormat (LOCALE_INEGNUMBER)
    case 4113:  // LocaleNumberData.MacCodePage (LOCALE_IDEFAULTMACCODEPAGE)
    case 4114:  // LocaleNumberData.EbcdicCodePage (LOCALE_IDEFAULTEBCDICCODEPAGE)
    case 4116:  // LocaleNumberData.DigitSubstitution (LOCALE_IDIGITSUBSTITUTION)
        return true;
    default:
        return false;
    }
}

}  // namespace

WindowsLanguageList windows_ui_languages(std::uint32_t capacity) {
    // One call copies the entire list without a GC or budget stop. Reject
    // larger buffers before staging the native copy, including direct calls.
    constexpr auto max_units = max_transfer_bytes / sizeof(char16_t);
    if (capacity > max_units) {
        throw Failure{Error::LimitExceeded, "Windows UI language buffer exceeds transfer limit"};
    }
    // Do not alias a char16_t buffer through wchar_t*. No borrowed storage
    // escapes on a native error, even if Windows partially filled it.
    std::vector<wchar_t> storage(capacity);
    ULONG units = capacity;
    ULONG count = 0;
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count,
                                     capacity ? storage.data() : nullptr, &units)) {
        return {};
    }
    WindowsLanguageList result{true, count, units, {}};
    if (units > max_units) {
        throw Failure{Error::LimitExceeded, "Windows UI language list exceeds transfer limit"};
    }
    if (capacity) {
        if (units < 2 || units > capacity || storage[units - 1] || storage[units - 2] ||
            std::count(storage.data(), storage.data() + units, L'\0') != count + 1LL) {
            throw Failure{Error::InternalError, "Invalid Windows display language list"};
        }
        result.data.assign(storage.data(), storage.data() + units);
    }
    return result;
}

std::u16string windows_default_locale(WindowsLocale source) {
    const wchar_t* name = nullptr;
    switch (source) {
    case WindowsLocale::User: name = LOCALE_NAME_USER_DEFAULT; break;
    case WindowsLocale::System: name = LOCALE_NAME_SYSTEM_DEFAULT; break;
    default: throw Failure{Error::BadArgument, "Unknown default locale source"};
    }
    wchar_t buffer[530]{};
    const int size = GetLocaleInfoEx(name, LOCALE_SNAME, buffer, 530);
    if (!size) {
        return {};
    }
    if (size < 0 || size > 530 || buffer[size - 1]) {
        throw Failure{Error::InternalError, "Invalid Windows locale name"};
    }
    return std::u16string(buffer, buffer + size);
}

WindowsLocaleIntResult windows_locale_int(std::u16string_view name, bool user_default,
                                          std::uint32_t lctype) {
    if (!allowed_locale_int(lctype)) {
        throw Failure{Error::Unsupported, "Unsupported Windows locale integer query"};
    }
    wchar_t wide[LOCALE_NAME_MAX_LENGTH]{};
    const wchar_t* query_name = LOCALE_NAME_USER_DEFAULT;
    if (user_default) {
        if (!name.empty()) {
            throw Failure{Error::BadArgument, "Default Windows locale query forbids explicit name"};
        }
    } else {
        const auto prefix = std::min<std::size_t>(name.size(), LOCALE_NAME_MAX_LENGTH);
        for (std::size_t i = 0; i < prefix; ++i) {
            if (name[i] == u'\0') {
                throw Failure{Error::Unsupported, "Windows locale name contains embedded NUL"};
            }
        }
        if (name.size() >= LOCALE_NAME_MAX_LENGTH) {
            return {};
        }
        for (std::size_t i = 0; i < name.size(); ++i) {
            wide[i] = static_cast<wchar_t>(name[i]);
        }
        query_name = wide;
    }
    // Never alias managed storage. Pass the exact DWORD width in wchar_t units.
    DWORD value = 0;
    constexpr int expected_units = static_cast<int>(sizeof(DWORD) / sizeof(wchar_t));
    const int size = GetLocaleInfoEx(query_name, lctype, reinterpret_cast<LPWSTR>(&value),
                                     expected_units);
    if (!size) {
        return {};
    }
    if (size != expected_units) {
        throw Failure{Error::InternalError, "Invalid Windows locale integer result"};
    }
    return {static_cast<std::uint32_t>(size), static_cast<std::uint32_t>(value)};
}

#else

WindowsLanguageList windows_ui_languages(std::uint32_t) {
    throw Failure{Error::Unsupported, "Windows UI language selection unavailable"};
}

std::u16string windows_default_locale(WindowsLocale) {
    throw Failure{Error::Unsupported, "Windows locale selection unavailable"};
}

WindowsLocaleIntResult windows_locale_int(std::u16string_view, bool, std::uint32_t) {
    throw Failure{Error::Unsupported, "Windows locale integer query unavailable"};
}

#endif

}  // namespace novaclr::pal
