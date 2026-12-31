// Resolve a public function of this local test process. No symbol server.
#include "novaclr/api.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>

#include <cstdio>
#include <cstring>

int main() {
    const NCR_Api* api = nullptr;
    if (ncr_query(NCR_API_MAJOR, sizeof(NCR_Api), &api) != NCR_OK || !api) return 1;
    const auto process = GetCurrentProcess();
    const auto address = reinterpret_cast<DWORD64>(&ncr_query);
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_EXACT_SYMBOLS | SYMOPT_FAIL_CRITICAL_ERRORS |
                  SYMOPT_NO_PROMPTS | SYMOPT_IGNORE_NT_SYMPATH);
    if (!SymInitialize(process, ".", FALSE)) return 1;
    const auto base = reinterpret_cast<DWORD64>(GetModuleHandleW(nullptr));
    if (!SymLoadModuleEx(process, nullptr, "probe.exe", nullptr, base, 0, nullptr, 0)) return 1;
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
    char filename[4096] = "-";
    if (located && !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, line.FileName, -1,
                                        filename, sizeof(filename), nullptr, nullptr)) return 1;
    std::printf("%s,%s,%lu\n", found ? symbol.Name : "-", filename, line.LineNumber);
    if (!SymCleanup(process)) return 1;
    return located ? 0 : 3;
}
