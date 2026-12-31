#ifndef NOVACLR_PAL_WINDOWS_LOCALE_H
#define NOVACLR_PAL_WINDOWS_LOCALE_H

#include <cstdint>
#include <string>
#include <string_view>

namespace novaclr::pal {

// Each call owns its complete result. No managed address enters Win32.
// Counts are UTF-16 code units, including the terminating NULs.
struct WindowsLanguageList {
    bool success = false;
    std::uint32_t count = 0;
    std::uint32_t units = 0;
    std::u16string data;
};

// Implements only MUI_LANGUAGE_NAME. Zero queries size. The fill call
// must use the earlier result's units and can independently fail if the
// language preferences changed. Preserve the full MULTI_SZ for managed IL.
WindowsLanguageList windows_ui_languages(std::uint32_t capacity);

enum class WindowsLocale { User, System };

// LOCALE_SNAME only. An empty result means the native call failed.
// A successful invariant name therefore consists of one NUL.
std::u16string windows_default_locale(WindowsLocale source);

// Bounded integer locale query (LOCALE_RETURN_NUMBER + reviewed LCTypes only).
// Zero length means the native Win32 query failed without producing a value.
struct WindowsLocaleIntResult {
    std::uint32_t length = 0;
    std::uint32_t value = 0;
};

// When user_default is true, name must be empty and Win32 receives
// LOCALE_NAME_USER_DEFAULT (nullptr). Otherwise name is copied into a
// NUL-terminated stack buffer (empty name queries LOCALE_NAME_INVARIANT).
WindowsLocaleIntResult windows_locale_int(std::u16string_view name, bool user_default,
                                          std::uint32_t lctype);

}  // namespace novaclr::pal

#endif
