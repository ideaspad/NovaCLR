// TASK-010: a one-thread diagnostic for the linked scalar consumer on Windows x64.
// Only trace our own thread from entry to return. No code bytes are modified.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winternl.h>
#include <process.h>

#include <cstdio>
#include <cwchar>

extern "C" int scalar_consumer_main(int argc, char **argv);

namespace {

constexpr unsigned slot_count = 4;
constexpr unsigned max_records = 64;
constexpr unsigned max_path_chars = 1024;
constexpr const char *functions[] = {
    "NtCreateFile", "NtOpenFile", "NtQueryAttributesFile", "NtQueryFullAttributesFile"
};

struct Record {
    unsigned slot;
    HANDLE root;
    wchar_t path[max_path_chars];
};

unsigned owner;
DWORD64 addresses[slot_count];
Record records[max_records];
unsigned count;
bool active;
bool incomplete;

// Never call file or allocation APIs while collecting a pathname. On the x64
// Windows ABI the object attributes are argument 3 for opens, 1 for queries.
void record_call(unsigned slot, const CONTEXT &context) {
    const auto attributes = reinterpret_cast<const OBJECT_ATTRIBUTES *>(
        slot < 2 ? context.R8 : context.Rcx);
    if (count == max_records || !attributes ||
        !attributes->ObjectName || !attributes->ObjectName->Buffer) {
        incomplete = true;
        return;
    }
    const auto &name = *attributes->ObjectName;
    const unsigned length = name.Length / sizeof(wchar_t);
    if (length == 0 || length >= max_path_chars || name.Length % sizeof(wchar_t) != 0) {
        incomplete = true;
        return;
    }
    Record &record = records[count++];
    record.slot = slot;
    record.root = attributes->RootDirectory;
    for (unsigned i = 0; i < length; ++i) {
        record.path[i] = name.Buffer[i];
        if (!record.path[i]) {
            incomplete = true;
        }
    }
    record.path[length] = L'\0';
}

LONG CALLBACK observe(EXCEPTION_POINTERS *event) {
    if (GetCurrentThreadId() != owner) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    auto &context = *event->ContextRecord;
    const DWORD code = event->ExceptionRecord->ExceptionCode;
    if (code == EXCEPTION_SINGLE_STEP) {
        for (unsigned slot = 0; slot < slot_count; ++slot) {
            if (context.Rip == addresses[slot]) {
                if (active) {
                    record_call(slot, context);
                }
                context.EFlags |= 1u << 16; // resume the observed instruction once
                return EXCEPTION_CONTINUE_EXECUTION;
            }
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

bool read_control(const wchar_t *file) {
    FILE *stream = nullptr;
    if (_wfopen_s(&stream, file, L"rb") != 0) {
        return false;
    }
    const int byte = std::fgetc(stream);
    return std::fclose(stream) == 0 && byte != EOF;
}

bool matches(const Record &record, const wchar_t *dos_path) {
    const wchar_t *nt_path = record.path;
    wchar_t full[max_path_chars];
    if (record.root) {
        // The scalar sample keeps its working directory fixed. Only accept
        // a still-valid directory handle and the exact expected child name.
        const DWORD chars = GetFinalPathNameByHandleW(record.root, full, max_path_chars, 0);
        if (!chars || chars + 1 + std::wcslen(record.path) >= max_path_chars ||
            std::wcsncmp(full, L"\\\\?\\", 4) != 0 ||
            wcscat_s(full, L"\\") != 0 || wcscat_s(full, record.path) != 0) {
            return false;
        }
        nt_path = full;
    } else if (std::wcsncmp(nt_path, L"\\??\\", 4) != 0) {
        return false;
    }
    return CompareStringOrdinal(nt_path + 4, -1, dos_path, -1, TRUE) == CSTR_EQUAL;
}

unsigned __stdcall run_consumer(void *argument) {
    const auto path = static_cast<const wchar_t *>(argument);
    char program[] = "host";
    char file[] = "Probe.dll";
    char *args[] = {program, file, nullptr};
    active = true;
    const int status = scalar_consumer_main(2, args);
    const bool read_ok = !path || read_control(path);
    active = false;
    return status || !read_ok ? 1u : 0u;
}

} // namespace

int wmain(int argc, wchar_t **argv) {
    if (argc != 2 || IsDebuggerPresent()) {
        return 1;
    }
    wchar_t probe[max_path_chars];
    const DWORD length = GetFullPathNameW(L"Probe.dll", max_path_chars, probe, nullptr);
    if (length == 0 || length >= max_path_chars) {
        return 1;
    }
    const HMODULE module = GetModuleHandleW(L"ntdll.dll");
    for (unsigned slot = 0; slot < slot_count; ++slot) {
        addresses[slot] = reinterpret_cast<DWORD64>(GetProcAddress(module, functions[slot]));
        if (!addresses[slot]) {
            return 1;
        }
    }
    owner = GetCurrentThreadId();
    auto handler = AddVectoredExceptionHandler(1, observe);
    if (!handler) {
        return 1;
    }
    const bool control = std::wcscmp(argv[1], L"clean") != 0;
    HANDLE thread = reinterpret_cast<HANDLE>(_beginthreadex(
        nullptr, 0, run_consumer, control ? argv[1] : nullptr, CREATE_SUSPENDED, &owner));
    CONTEXT context{};
    context.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    if (!thread || !GetThreadContext(thread, &context) || (context.Dr7 & 0xff)) {
        return 1;
    }
    context.Dr0 = addresses[0];
    context.Dr1 = addresses[1];
    context.Dr2 = addresses[2];
    context.Dr3 = addresses[3];
    context.Dr7 = 0x55; // local execution breakpoints on the new test thread
    DWORD status = 1;
    if (!SetThreadContext(thread, &context) || ResumeThread(thread) != 1 ||
        WaitForSingleObject(thread, 45000) != WAIT_OBJECT_0 ||
        !GetExitCodeThread(thread, &status) || !CloseHandle(thread) ||
        !RemoveVectoredExceptionHandler(handler) || active || status || incomplete) {
        std::printf("audit incomplete count=%u status=%lu active=%d partial=%d\n",
                    count, status, active, incomplete);
        return 1;
    }
    unsigned probe_opens = 0;
    unsigned control_opens = 0;
    unsigned outside = 0;
    for (unsigned i = 0; i < count; ++i) {
        const auto &record = records[i];
        if (matches(record, probe)) {
            probe_opens += record.slot < 2;
        } else {
            ++outside;
            control_opens += control && record.slot < 2 && matches(record, argv[1]);
        }
    }
    std::printf("audit events=%u probe_opens=%u outside=%u control_opens=%u\n",
                count, probe_opens, outside, control_opens);
    if (probe_opens < 2 || (control && !control_opens)) {
        return 1;
    }
    return outside ? 3 : 0;
}
