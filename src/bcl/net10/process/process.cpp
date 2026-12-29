#include "bcl/net10/process/process.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <utility>

namespace novaclr::bcl::net10 {
namespace {

constexpr size_t max_units = 32767;

std::wstring_view terminated(std::wstring_view text) {
    return text.substr(0, text.find(L'\0'));
}

}  // namespace

ProcessInfo current_process() noexcept {
    SYSTEM_INFO info{};
    GetNativeSystemInfo(&info);
    const auto arch = info.wProcessorArchitecture;
    const bool os64 = arch == PROCESSOR_ARCHITECTURE_AMD64 || arch == PROCESSOR_ARCHITECTURE_ARM64 ||
                      arch == PROCESSOR_ARCHITECTURE_IA64;
    return {GetCurrentProcessId(), sizeof(void*) == 8, os64, info.dwPageSize, L"\r\n"};
}

uint64_t tick_count64() noexcept {
    return GetTickCount64();
}

ProcessEnvironment::ProcessEnvironment(std::wstring prefix) : prefix_(std::move(prefix)) {
    if (prefix_.empty() || prefix_.size() >= max_units || prefix_.back() != L'_' ||
        prefix_.find(L'=') != std::wstring::npos || prefix_.find(L'\0') != std::wstring::npos) {
        throw ProcessError{ProcessFailure::Argument};
    }
}

std::wstring ProcessEnvironment::checked_name(Text name, bool setting) const {
    if (!name) {
        throw ProcessError{ProcessFailure::ArgumentNull};
    }
    const auto key = terminated(*name);
    if (setting && (key.empty() || name->find(L'=') != std::wstring_view::npos)) {
        throw ProcessError{ProcessFailure::Argument};
    }
    // Match the full scope before passing a null-terminated key to Win32.
    if (key.size() <= prefix_.size() || key.substr(0, prefix_.size()) != prefix_) {
        throw ProcessError{ProcessFailure::OutsideScope};
    }
    if (key.size() >= max_units) {
        throw ProcessError{ProcessFailure::Argument};
    }
    return std::wstring(key);
}

std::optional<std::wstring> ProcessEnvironment::get(Text name) const {
    const auto key = checked_name(name, false);
    std::wstring buffer(128, L'\0');
    // A successful empty value also returns zero. Clear stale error state
    // before each read and retry bounded growth if the value changed size.
    for (int attempt = 0; attempt < 3; ++attempt) {
        SetLastError(ERROR_SUCCESS);
        const auto count = GetEnvironmentVariableW(key.c_str(), buffer.data(),
                                                    static_cast<DWORD>(buffer.size()));
        if (count == 0) {
            const auto error = GetLastError();
            if (error == ERROR_ENVVAR_NOT_FOUND) {
                return std::nullopt;
            }
            if (error != ERROR_SUCCESS) {
                throw ProcessError{ProcessFailure::Platform};
            }
        }
        if (count < buffer.size()) {
            buffer.resize(count);
            return buffer;
        }
        if (count > max_units) {
            break;
        }
        buffer.resize(count);
    }
    throw ProcessError{ProcessFailure::Platform};
}

void ProcessEnvironment::set(Text name, Text value) const {
    const auto key = checked_name(name, true);
    const auto text = terminated(value.value_or(std::wstring_view{}));
    if (text.size() >= max_units) {
        throw ProcessError{ProcessFailure::Argument};
    }
    const std::wstring copy(text);
    if (!SetEnvironmentVariableW(key.c_str(), value ? copy.c_str() : nullptr)) {
        if (!value && GetLastError() == ERROR_ENVVAR_NOT_FOUND) {
            return;
        }
        throw ProcessError{ProcessFailure::Platform};
    }
}

}  // namespace novaclr::bcl::net10
