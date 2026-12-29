// Local diagnostic only. Resolve library code, not a line from the C host.
#include <windows.h>
#include <dbghelp.h>

#include <cstdio>
#include <cstring>

static bool resolve(HANDLE process, const char* qualified, const char* file) {
    SYMBOL_INFO_PACKAGE symbol{};
    symbol.si.SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol.si.MaxNameLen = MAX_SYM_NAME;
    IMAGEHLP_LINE64 line{};
    line.SizeOfStruct = sizeof(line);
    DWORD offset = 0;
    bool found = SymFromName(process, qualified, &symbol.si) &&
        SymGetLineFromAddr64(process, symbol.si.Address, &offset, &line) &&
        line.LineNumber && line.FileName;
    if (found) {
        const char* name = std::strrchr(line.FileName, '\\');
        if (!name) {
            name = std::strrchr(line.FileName, '/');
        }
        found = std::strcmp(name ? name + 1 : line.FileName, file) == 0;
    }
    if (found) {
        std::printf("%s %s %lu\n", symbol.si.Name, file, line.LineNumber);
    } else {
        std::fprintf(stderr, "cannot resolve %s in %s (%lu)\n", qualified, file, GetLastError());
    }
    return found;
}

int main(int argc, char** argv) {
    const bool aot = argc == 2 && std::strcmp(argv[1], "bcl-aot") == 0;
    const bool bcl = aot || (argc == 2 && std::strcmp(argv[1], "bcl") == 0);
    if (argc > 1 && !bcl) {
        return 2;
    }
    HANDLE process = GetCurrentProcess();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_FAIL_CRITICAL_ERRORS |
                  SYMOPT_EXACT_SYMBOLS | SYMOPT_IGNORE_NT_SYMPATH);
    if (!SymInitialize(process, ".", FALSE)) {
        return 1;
    }
    const DWORD64 base = SymLoadModuleEx(process, nullptr, "host.exe", "local", 0, 0, nullptr, 0);
    const bool found = base && resolve(process, "local!novaclr_create", "context.cpp") &&
        (!bcl || (resolve(process, "local!novaclr_activate_corelib_v1", "extensions.cpp") &&
                  resolve(process, "local!novaclr_invoke_object_i32_v1", "extensions.cpp"))) &&
        (!aot || resolve(process, "local!novaclr_invoke_aot_i32_v1", "extensions.cpp"));
    SymCleanup(process);
    return found ? 0 : 1;
}
