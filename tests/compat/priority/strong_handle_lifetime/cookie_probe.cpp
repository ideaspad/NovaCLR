#include "novaclr.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool value, const char* action) {
    if (value) return;
    char detail[1024]{};
    uint32_t length = 0;
    novaclr_diagnostic(detail, sizeof(detail), &length);
    throw std::runtime_error(std::string(action) + " " + detail);
}

struct Domain {
    uint64_t id = 0;
    Domain() { require(!novaclr_create(NOVACLR_ABI_V1, &id) && id, "create"); }
    Domain(const Domain&) = delete;
    Domain& operator=(const Domain&) = delete;
    ~Domain() { if (id) novaclr_destroy(id); }
    void close() {
        require(!novaclr_destroy(id), "destroy");
        id = 0;
    }
};

struct Image {
    uint64_t context, assembly = 0;
    uint64_t create, read, free_handle, sweep;
    Image(const Domain& domain, const char* path) : context(domain.id) {
        std::ifstream input(path, std::ios::ate | std::ios::binary);
        const auto size = static_cast<std::streamoff>(input.tellg());
        require(size > 0 && size <= UINT32_MAX, "size");
        std::vector<uint8_t> bytes(static_cast<size_t>(size));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(bytes.data()), size);
        require(input.good(), "read");
        require(!novaclr_load(context, bytes.data(), static_cast<uint32_t>(size), &assembly) && assembly, "load");
        create = resolve("Create");
        read = resolve("Read");
        free_handle = resolve("Free");
        sweep = resolve("Sweep");
    }

    uint64_t resolve(const char* method) const {
        uint64_t id = 0;
        require(!novaclr_resolve(context, assembly, "CookieProbe", method, "i32(i32)", &id) && id, method);
        return id;
    }

    int32_t invoke(uint64_t method, int32_t arg) const {
        int32_t result = INT32_MIN;
        require(!novaclr_invoke_i32(context, method, &arg, 1, &result), "invoke");
        return result;
    }

    void reject(int32_t cookie) const {
        for (uint64_t method : {read, free_handle}) {
            int32_t result = INT32_MIN;
            const auto status = novaclr_invoke_i32(context, method, &cookie, 1, &result);
            require(status == 5 && result == INT32_MIN, "foreign cookie");
            char detail[1024]{};
            uint32_t length = 0;
            require(!novaclr_diagnostic(detail, sizeof(detail), &length) &&
                    std::string(detail).find("stale or foreign GC handle") != std::string::npos,
                    "foreign diagnostic");
        }
    }

    void retain(int32_t cookie, int32_t value) const {
        require(invoke(sweep, 91) == 91, "collect");
        require(invoke(read, cookie) == value, "retained target");
    }

    void release(int32_t cookie) const {
        require(invoke(free_handle, cookie) == 1, "release");
    }
};

void inspect(const char* source, const char* mirror) {
    Domain left;
    Image first(left, source), sibling(left, mirror), duplicate(left, source);
    const auto a = first.invoke(first.create, -37);
    const auto b = sibling.invoke(sibling.create, 45);
    require(a && b && a != b, "cookie identity");
    first.retain(a, -37);
    sibling.reject(a);
    first.reject(b);
    sibling.retain(b, 45);
    duplicate.reject(a);
    const auto next = duplicate.invoke(duplicate.create, -61);
    require(next && next != a && next != b, "same DLL load identity");
    first.reject(next);
    duplicate.retain(next, -61);
    duplicate.release(next);
    first.release(a);
    const auto fresh = first.invoke(first.create, 67);
    require(fresh && fresh != a, "cookie reuse");
    first.reject(a);
    first.retain(fresh, 67);

    // The failed second batch row must not publish either return value.
    const int32_t rows[] = {fresh, a};
    int32_t results[] = {-77, -78};
    const auto status = novaclr_invoke_i32_batch(first.context, first.read, rows, 1, 2, results);
    require(status == 5 && results[0] == -77 && results[1] == -78, "stale batch");
    first.retain(fresh, 67);
    first.release(fresh);
    // Leave b allocated. Destroying the context must drop the entire root set.
    left.close();

    Domain right;
    Image other(right, source);
    const auto c = other.invoke(other.create, -57);
    require(c && c != a && c != b, "new context identity");
    other.reject(a);
    other.reject(b);
    other.retain(c, -57);
    other.release(c);
    right.close();

    Domain reset;
    Image reloaded(reset, mirror);
    const auto d = reloaded.invoke(reloaded.create, 73);
    require(d && d != b, "released image identity");
    reloaded.reject(b);
    reloaded.retain(d, 73);
    reloaded.release(d);
    reset.close();
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        inspect(argv[1], argv[2]);
        std::puts("Verified strong cookies across sibling images, contexts, release, batch and reload");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
