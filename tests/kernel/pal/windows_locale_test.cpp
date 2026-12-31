#include "pal/windows_locale.h"

#include "base/kernel.h"

#include <cstdio>
#include <cstdlib>

namespace {

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "Windows locale assertion at %d\n", line);
        std::exit(1);
    }
}

#define CHECK(condition) check((condition), __LINE__)

#if defined(_WIN32) && !defined(__EMSCRIPTEN__)
void print_name(const std::u16string& data, bool list) {
    for (char16_t c : data) {
        CHECK(c <= 127);
        if (c || list) {
            std::putchar(c ? c : '|');
        }
    }
    std::putchar('\n');
}
#endif

}  // namespace

int main() {
    using namespace novaclr;
    using namespace novaclr::pal;
#if defined(_WIN32) && !defined(__EMSCRIPTEN__)
    const auto first = windows_ui_languages(0);
    CHECK(first.success && first.count > 0 && first.units > 2 && first.data.empty());
    std::printf("query %u %u\n", first.count, first.units);
    const auto short_list = windows_ui_languages(1);
    CHECK(!short_list.success && short_list.data.empty());
    CHECK(short_list.count == 0 && short_list.units == 0);
    try {
        (void)windows_ui_languages(max_transfer_bytes / 2 + 1);
        CHECK(false);
    } catch (const Failure& failure) {
        CHECK(failure.code == Error::LimitExceeded);
    }
    const auto second = windows_ui_languages(first.units);
    CHECK(second.success && second.units == second.data.size() && second.count > 0);
    CHECK(second.units >= 2 && !second.data.back() && !second.data[second.units - 2]);
    std::printf("read %u %u ", second.count, second.units);
    print_name(second.data, true);
    for (auto source : {WindowsLocale::User, WindowsLocale::System}) {
        const auto locale = windows_default_locale(source);
        CHECK(!locale.empty() && locale.find(u'\0') == locale.size() - 1);
        std::printf("%s ", source == WindowsLocale::User ? "user" : "system");
        print_name(locale, false);
    }
    try {
        (void)windows_default_locale(static_cast<WindowsLocale>(2));
        CHECK(false);
    } catch (const Failure& failure) {
        CHECK(failure.code == Error::BadArgument);
    }
#else
    try {
        (void)windows_ui_languages(0);
        CHECK(false);
    } catch (const Failure& failure) {
        CHECK(failure.code == Error::Unsupported);
    }
    try {
        (void)windows_default_locale(WindowsLocale::System);
        CHECK(false);
    } catch (const Failure& failure) {
        CHECK(failure.code == Error::Unsupported);
    }
#endif
    return 0;
}
