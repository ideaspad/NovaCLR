#include "novaclr.h"
#include "host/context.h"
#include "metadata/image.h"
#include "vm/registry.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace {

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "%s failed at line %d: %s\n", __func__, __LINE__, #expr); \
        return false; \
    } \
} while (0)

using novaclr::metadata::Image;
using novaclr::metadata::Method;
using Bytes = std::vector<uint8_t>;

struct Handles {
    uint64_t context = 0;
    uint64_t assembly = 0;
    uint64_t method = 0;
};

bool read_error(std::string& message) {
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(nullptr, 0, &needed) == 0 && needed > 1);
    message.assign(needed, 'x');
    uint32_t written = 0;
    CHECK(novaclr_diagnostic(message.data(), needed, &written) == 0);
    CHECK(written == needed && message.find('\0') == needed - 1);
    return true;
}

bool reject_load(uint64_t context, const Bytes& bytes, int32_t expected) {
    uint64_t out = UINT64_MAX;
    CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &out) == expected);
    CHECK(out == UINT64_MAX);
    std::string error;
    return read_error(error);
}

bool reject_resolve(uint64_t context, uint64_t assembly, int32_t expected) {
    uint64_t out = UINT64_MAX;
    CHECK(novaclr_resolve(context, assembly, "Probe", "Clamp", "i32(i32,i32)", &out) == expected);
    CHECK(out == UINT64_MAX);
    std::string error;
    return read_error(error);
}

bool reject_lookup(uint64_t context, uint64_t method, int32_t expected) {
    const Image image_sentinel{};
    const Method method_sentinel{};
    const Image* image = &image_sentinel;
    const Method* record = &method_sentinel;
    CHECK(novaclr::host::find_method(context, method, image, record) == expected);
    CHECK(image == &image_sentinel && record == &method_sentinel);
    std::string error;
    return read_error(error);
}

bool check_published(uint64_t context, size_t assemblies, size_t methods) {
    novaclr::vm::Registry* registry = nullptr;
    CHECK(novaclr::host::get_registry(context, registry) == 0 && registry != nullptr);
    CHECK(registry->assembly_count() == assemblies && registry->method_count() == methods);
    return true;
}

bool check_ready(const Handles& handles, const Bytes& source) {
    const Image* image = nullptr;
    const Method* record = nullptr;
    CHECK(novaclr::host::find_method(handles.context, handles.method, image, record) == 0);
    CHECK(image != nullptr && image->bytes == source);
    CHECK(record != nullptr && record->type == "Probe" && record->name == "Clamp");
    CHECK(record->signature == "i32(i32,i32)");
    uint64_t resolved = 0;
    CHECK(novaclr_resolve(handles.context, handles.assembly, "Probe", "Clamp",
                          "i32(i32,i32)", &resolved) == 0);
    CHECK(resolved == handles.method);
    return check_published(handles.context, 1, 1);
}

bool open_probe(const Bytes& source, Handles& handles) {
    CHECK(novaclr_create(NOVACLR_ABI_V1, &handles.context) == 0 && handles.context != 0);
    CHECK(check_published(handles.context, 0, 0));
    {
        Bytes borrowed = source;
        CHECK(novaclr_load(handles.context, borrowed.data(), static_cast<uint32_t>(borrowed.size()),
                           &handles.assembly) == 0 && handles.assembly != 0);
        volatile uint8_t* data = borrowed.data();
        for (size_t i = 0; i < borrowed.size(); ++i) {
            data[i] = 0;
        }
    }
    CHECK(check_published(handles.context, 1, 0));
    CHECK(novaclr_resolve(handles.context, handles.assembly, "Probe", "Clamp",
                          "i32(i32,i32)", &handles.method) == 0 && handles.method != 0);
    return check_ready(handles, source);
}

bool reject_access(const Handles& live, const Bytes& source) {
    CHECK(reject_load(live.context, source, 8));
    CHECK(reject_resolve(live.context, live.assembly, 8));
    CHECK(reject_lookup(live.context, live.method, 8));
    return true;
}

bool test_owner_and_execution(const Handles& live, const Bytes& source) {
    CHECK(reject_resolve(live.context, live.method, 2));
    CHECK(reject_resolve(live.context, live.context, 2));
    CHECK(reject_resolve(live.context, 0, 2));
    CHECK(reject_lookup(live.context, live.assembly, 2));
    CHECK(reject_lookup(live.context, live.context, 2));
    CHECK(reject_lookup(live.context, 0, 2));
    CHECK(reject_load(live.assembly, source, 2));
    CHECK(reject_load(live.method, source, 2));
    CHECK(check_ready(live, source));

    std::string before;
    CHECK(read_error(before));
    bool worker_ok = false;
    std::string worker_error;
    std::thread worker([&] {
        worker_ok = reject_access(live, source) && read_error(worker_error);
    });
    worker.join();
    std::string after;
    CHECK(worker_ok && worker_error != before);
    CHECK(read_error(after) && after == before);
    CHECK(check_ready(live, source));

    {
        novaclr::host::ExecutionScope scope(live.context);
        CHECK(scope.status() == 0);
        CHECK(reject_access(live, source));
        CHECK(novaclr_destroy(live.context) == 8);
    }
    CHECK(read_error(after) && after != worker_error);
    return check_ready(live, source);
}

bool test_destroy_revokes_children(const char* path) {
    std::ifstream input(path, std::ios::binary);
    CHECK(input);
    const Bytes source{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    CHECK(!source.empty() && source.size() <= UINT32_MAX);
    Handles old;
    CHECK(open_probe(source, old));
    CHECK(test_owner_and_execution(old, source));
    CHECK(novaclr_destroy(old.context) == 0);
    CHECK(reject_load(old.context, source, 2));
    CHECK(reject_resolve(old.context, old.assembly, 2));
    CHECK(reject_lookup(old.context, old.method, 2));

    // Refill both tables first so a stale index would alias a valid entry.
    Handles current;
    CHECK(open_probe(source, current));
    CHECK(current.context != old.context && current.assembly != old.assembly);
    CHECK(current.method != old.method);
    CHECK(reject_load(old.context, source, 2));
    CHECK(reject_resolve(old.context, current.assembly, 2));
    CHECK(reject_resolve(current.context, old.assembly, 2));
    CHECK(reject_lookup(old.context, current.method, 2));
    CHECK(reject_lookup(current.context, old.method, 2));
    CHECK(check_ready(current, source));
    CHECK(novaclr_destroy(current.context) == 0);
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2 || !test_destroy_revokes_children(argv[1])) {
        return 1;
    }
    std::puts("TASK-003 L06 ownership, thread, execution and stale handles OK");
    return 0;
}
