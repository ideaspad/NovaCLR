// Resolve a public function of this local test process. No symbol server.
#include "novaclr/api.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

int main() {
    const NCR_Api* api = nullptr;
    if (ncr_query(NCR_API_MAJOR, sizeof(NCR_Api), &api) != NCR_OK || !api) return 1;
    const auto process = GetCurrentProcess();
    const auto address = reinterpret_cast<DWORD64>(&ncr_query);
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_EXACT_SYMBOLS | SYMOPT_FAIL_CRITICAL_ERRORS |
                  SYMOPT_NO_PROMPTS | SYMOPT_IGNORE_NT_SYMPATH);
    if (!SymInitializeW(process, L".", FALSE)) return 1;
    const auto base = reinterpret_cast<DWORD64>(GetModuleHandleW(nullptr));
    if (!SymLoadModuleExW(process, nullptr, L"probe.exe", nullptr, base, 0, nullptr, 0)) return 1;
    SYMBOL_INFO_PACKAGE storage{};
    auto& symbol = storage.si;
    symbol.SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol.MaxNameLen = MAX_SYM_NAME;
    DWORD64 offset = 0;
    IMAGEHLP_LINEW64 line{};
    line.SizeOfStruct = sizeof(line);
    DWORD displacement = 0;
    const auto found = SymFromAddr(process, address, &offset, &symbol);
    const auto located = SymGetLineFromAddrW64(process, address, &displacement, &line);
    if (found && (std::strcmp(symbol.Name, "ncr_query") != 0 || offset != 0)) return 1;
    if (located && (!found || !line.FileName || !line.LineNumber)) return 1;
    char* filename = nullptr;
    if (located) {
        const auto length = std::wcslen(line.FileName);
        if (!length || length > static_cast<std::size_t>(INT_MAX)) return 1;
        const int wide_len = static_cast<int>(length);
        const int needed = WideCharToMultiByte(CP_UTF8, 0, line.FileName, wide_len, nullptr, 0, nullptr, nullptr);
        if (needed <= 0) return 1;
        filename = static_cast<char*>(std::malloc(static_cast<std::size_t>(needed) + 1));
        if (!filename) return 1;
        if (WideCharToMultiByte(CP_UTF8, 0, line.FileName, wide_len, filename, needed, nullptr, nullptr) != needed) {
            std::free(filename);
            return 1;
        }
        filename[needed] = '\0';
    }
    std::printf("%s,%s,%lu\n", found ? symbol.Name : "-", filename ? filename : "-", line.LineNumber);
    std::free(filename);
    if (!SymCleanup(process)) return 1;
    return located ? 0 : 3;
}
