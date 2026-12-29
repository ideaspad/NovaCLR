#include "bcl/net10/process/process.h"

#include <iostream>
#include <string>
#include <string_view>

namespace {

using namespace novaclr::bcl::net10;
using namespace std::string_view_literals;

std::string encode(std::wstring_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string out = "u";
    for (const auto unit : value) {
        for (int shift = 12; shift >= 0; shift -= 4) {
            out += hex[(unit >> shift) & 15];
        }
    }
    return out;
}

template<class Operation>
void check(const char* label, Operation action) {
    std::string outcome;
    try {
        outcome = action();
    } catch (const ProcessError& error) {
        if (error.reason == ProcessFailure::ArgumentNull) {
            outcome = "ArgumentNull";
        } else if (error.reason == ProcessFailure::Argument) {
            outcome = "Argument";
        } else {
            throw;
        }
    }
    std::cout << label << ' ' << outcome << '\n';
}

template<class Operation>
bool refused(Operation action) {
    try {
        action();
    } catch (const ProcessError& error) {
        return error.reason == ProcessFailure::OutsideScope;
    }
    return false;
}

int run(const std::wstring& prefix) {
    ProcessEnvironment env(prefix);
    if (env.get(prefix + L"READY") != L"yes") {
        return 77;
    }
    // Both keys are synthetic. Even if the guard regresses, this child
    // cannot access its parent's process block.
    const auto outside = L"X" + prefix + L"Value";
    if (!refused([&] { env.get(outside); }) ||
        !refused([&] { env.set(outside, L"denied"); })) {
        return 79;
    }
    const auto info = current_process();
    std::cout << "pid " << info.id << '\n'
              << "process64 " << info.process64 << '\n'
              << "os64 " << info.os64 << '\n'
              << "page " << info.page_size << '\n'
              << "newline " << encode(info.newline) << '\n';
    const auto start = tick_count64();
    using Text = ProcessEnvironment::Text;
    const auto get = [&](const char* label, Text name) {
        check(label, [&] {
            const auto value = env.get(name);
            return value ? encode(*value) : "missing";
        });
    };
    const auto set = [&](const char* label, Text name, Text value) {
        check(label, [&] {
            env.set(name, value);
            return "ok";
        });
    };
    const auto key = prefix + L"Value";
    const auto unicode = prefix + L"名字";
    get("inherited", key);
    get("missing", unicode);
    set("replace", key, L"abc=one");
    get("case", prefix + L"vALuE");
    set("empty", key, L"");
    get("readEmpty", key);
    set("clear", key, std::nullopt);
    get("cleared", key);
    set("clearAgain", key, std::nullopt);
    set("unicode", unicode, L"A\té🌙  ");
    get("readUnicode", unicode);
    set("long", key, std::wstring(5000, L'a') + L"尾");
    get("readLong", key);
    set("embedded", key, L"head\0tail"sv);
    get("readEmbedded", key);
    set("initialZero", key, L"\0tail"sv);
    get("readInitialZero", key);
    set("nulKey", key + std::wstring(L"\0more"sv), L"prefix");
    get("readNulKey", key + std::wstring(L"\0after"sv));
    get("baseKey", key);
    get("nullGet", std::nullopt);
    set("nullSet", std::nullopt, L"test");
    set("emptyName", L"", L"test");
    set("badName", key + L"=other", L"test");
    set("zeroName", L"\0"sv, L"test");
    get("afterInvalid", key);
    set("removeUnicode", unicode, std::nullopt);
    get("removedUnicode", unicode);
    std::cout << "clock " << (tick_count64() >= start) << '\n';
    return 23;
}

}  // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        return 77;
    }
    const std::string_view prefix(argv[1]);
    if (prefix.size() != 38 || prefix.substr(0, 5) != "NCLR_" || prefix.back() != '_' ||
        prefix.substr(5, 32).find_first_not_of("0123456789abcdef") != std::string_view::npos) {
        return 77;
    }
    return run(std::wstring(prefix.begin(), prefix.end()));
} catch (...) {
    return 80;
}
