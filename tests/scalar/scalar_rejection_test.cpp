#include "novaclr.h"
#include "metadata/image.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace {

using novaclr::metadata::Image;
using novaclr::metadata::Method;
using Bytes = std::vector<uint8_t>;
constexpr int32_t sentinel = 0x23456789;

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "scalar rejection failed at line %d: %s\n", __LINE__, #expr); \
        std::exit(EXIT_FAILURE); \
    } \
} while (0)

Image read_image(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = file.tellg();
    CHECK(length > 0 && length <= UINT32_MAX);
    Bytes bytes(static_cast<size_t>(length));
    CHECK(file.seekg(0));
    CHECK(file.read(reinterpret_cast<char*>(bytes.data()), length));
    return novaclr::metadata::parse_image(bytes.data(), bytes.size());
}

const Method& lookup(const Image& image, const char* type, const char* name,
                     const char* signature = "i32(i32)") {
    const Method* method = nullptr;
    CHECK(novaclr::metadata::resolve_method(image, type, name, signature, method) == 0);
    CHECK(method != nullptr);
    return *method;
}

// Use private metadata only to locate the fixture bytes. All execution goes through C.
void replace_il(Bytes& bytes, const Method& method, const Bytes& code) {
    CHECK(method.il_size == code.size());
    CHECK(method.il_offset <= bytes.size() && code.size() <= bytes.size() - method.il_offset);
    std::copy(code.begin(), code.end(), bytes.data() + method.il_offset);
}

struct Probe {
    uint64_t context = 0;
    uint64_t clamp = 0;
    uint64_t extension = 0;

    explicit Probe(const Bytes& bytes) {
        uint64_t assembly = 0;
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
        CHECK(bytes.size() <= UINT32_MAX);
        CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()),
                           &assembly) == 0);
        CHECK(novaclr_resolve(context, assembly, "Probe", "Clamp", "i32(i32,i32)",
                              &clamp) == 0);
        CHECK(novaclr_resolve(context, assembly, "Probe", "ViaExtension", "i32(i32)",
                              &extension) == 0);
    }

    Probe(const Probe&) = delete;
    Probe& operator=(const Probe&) = delete;
    ~Probe() { CHECK(novaclr_destroy(context) == 0); }

    void check_recovery() const {
        const int32_t args[] = {11, 10};
        int32_t value = sentinel;
        CHECK(novaclr_invoke_i32(context, clamp, args, 2, &value) == 0 && value == 10);
    }
};

std::string diagnostic() {
    uint32_t size = 0;
    CHECK(novaclr_diagnostic(nullptr, 0, &size) == 0 && size > 0);
    std::vector<char> message(size);
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(message.data(), size, &needed) == 0);
    CHECK(needed == size && message.back() == '\0');
    return {message.data(), size - 1};
}

void check_wrong_thread(const Image& image) {
    const Probe probe(image.bytes);
    const auto previous = diagnostic();
    std::thread worker([&] {
        const int32_t x = 12;
        int32_t result = sentinel;
        CHECK(novaclr_invoke_i32(probe.context, probe.extension, &x, 1, &result) == 8);
        CHECK(result == sentinel && !diagnostic().empty());
    });
    worker.join();
    CHECK(diagnostic() == previous);
    probe.check_recovery();
}

void check_failure(const Image& image, const Method& method, const char* name,
                   const Bytes& code, int32_t expected, const char* il_offset) {
    Bytes bytes = image.bytes;
    replace_il(bytes, method, code);
    const Probe probe(bytes);
    const int32_t x = 12;
    std::string first;
    for (int attempt = 0; attempt < 2; ++attempt) {
        int32_t result = sentinel;
        const int32_t status = novaclr_invoke_i32(probe.context, probe.extension, &x, 1, &result);
        const auto message = diagnostic();
        if (status != expected || result != sentinel ||
            message.find(image.module_name) == std::string::npos ||
            message.find(method.name) == std::string::npos ||
            message.find(il_offset) == std::string::npos) {
            std::fprintf(stderr, "%s expected %d at %s.%s %s, got %d, result=%d, %s\n",
                         name, expected, method.type.c_str(), method.name.c_str(), il_offset,
                         status, result, message.c_str());
            std::exit(EXIT_FAILURE);
        }
        if (attempt == 0) {
            first = message;
        }
        CHECK(message == first);
        probe.check_recovery();
        CHECK(diagnostic() == first);
    }
}

void check_bad_bodies(const Image& image) {
    const Method& entry = lookup(image, "Probe", "ViaExtension");
    // Both branch displacements are relative to IL_0003. The first lands inside
    // ldc.i4.s and the second points exactly one byte past the method body.
    check_failure(image, entry, "branch into operand",
                  {0x02, 0x2d, 0x01, 0x1f, 0x03, 0x00, 0x2a}, 3, "IL_0001");
    check_failure(image, entry, "branch past end",
                  {0x02, 0x2d, 0x04, 0x1f, 0x03, 0x00, 0x2a}, 3, "IL_0001");
    check_failure(image, entry, "missing argument",
                  {0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x2a}, 3, "IL_0000");
    check_failure(image, entry, "stack underflow",
                  {0x02, 0x58, 0x00, 0x00, 0x00, 0x00, 0x2a}, 3, "IL_0001");
    check_failure(image, entry, "extra return value",
                  {0x02, 0x16, 0x00, 0x00, 0x00, 0x00, 0x2a}, 3, "IL_0006");
    // The taken edge arrives empty at IL_0004. The fallthrough carries one i32.
    check_failure(image, entry, "stack merge",
                  {0x02, 0x2d, 0x01, 0x16, 0x00, 0x16, 0x2a}, 3, "IL_0004");
    // For x=12 the invalid return would never execute. Verification still rejects it.
    check_failure(image, entry, "untaken empty return",
                  {0x02, 0x2d, 0x01, 0x2a, 0x00, 0x16, 0x2a}, 3, "IL_0003");
    // The typed path accepts conv.u but does not implement break.
    check_failure(image, entry, "unsupported break",
                  {0x17, 0xe0, 0x26, 0x01, 0x02, 0x00, 0x2a}, 5, "IL_0003");
    check_failure(image, entry, "instruction budget",
                  {0x00, 0x00, 0x00, 0x00, 0x00, 0x2b, 0xfe}, 7, "IL_0005");
    Bytes recursive = {0x02, 0x28, 0, 0, 0, 0, 0x2a};
    for (uint32_t i = 0; i < 4; ++i) {
        recursive[2 + i] = static_cast<uint8_t>(entry.token >> (8 * i));
    }
    check_failure(image, entry, "call depth", recursive, 7, "IL_0001");
    const Method& callee = lookup(image, "Limits", "get_Capped");
    check_failure(image, callee, "callee stack underflow",
                  {0x02, 0x26, 0x26, 0x00, 0x00, 0x00, 0x00, 0x16, 0x2a}, 3, "IL_0002");
}

void check_typed_entry(const Image& image) {
    const Method& entry = lookup(image, "Probe", "ViaExtension");
    Bytes bytes = image.bytes;
    // The previous rejection fixture is valid IL. ldnull and pop leave the
    // evaluation stack empty, so the typed interpreter must return argument 0.
    replace_il(bytes, entry, {0x14, 0x26, 0x00, 0x00, 0x00, 0x02, 0x2a});
    const int32_t args[] = {2, -3, 0};
    {
        const Probe probe(bytes);
        int32_t result = sentinel;
        CHECK(novaclr_invoke_i32(probe.context, probe.extension, args, 1, &result) == 0);
        CHECK(result == args[0]);
    }
    // Keep the original conv.r4 fixture. Its discarded float must no longer
    // reject the graph or alter the subsequent integer return.
    replace_il(bytes, entry, {0x02, 0x6b, 0x26, 0x00, 0x00, 0x02, 0x2a});
    {
        const Probe converted(bytes);
        for (const int32_t input : {12, -3, 16777217}) {
            int32_t result = sentinel;
            CHECK(novaclr_invoke_i32(converted.context, converted.extension, &input, 1, &result) == 0);
            CHECK(result == input);
        }
    }
    // A frame-local stack allocation may be discarded before returning.
    replace_il(bytes, entry, {0x17, 0xe0, 0xfe, 0x0f, 0x26, 0x02, 0x2a});
    {
        const Probe local(bytes);
        int32_t result = sentinel;
        CHECK(novaclr_invoke_i32(local.context, local.extension, args, 1, &result) == 0);
        CHECK(result == args[0]);
    }
    // After the same typed prefix, divide 42 by each input. The third row
    // must fail at div without committing either of the successful rows.
    replace_il(bytes, entry, {0x14, 0x26, 0x1f, 42, 0x02, 0x5b, 0x2a});
    const Probe probe(bytes);
    int32_t results[] = {sentinel, sentinel, sentinel};
    CHECK(novaclr_invoke_i32_batch(probe.context, probe.extension, args, 1, 3, results) == 6);
    CHECK(results[0] == sentinel && results[1] == sentinel && results[2] == sentinel);
    const auto error = diagnostic();
    CHECK(error.find("row=2 ") != std::string::npos && error.find("IL_0005") != std::string::npos);
    CHECK(novaclr_invoke_i32_batch(probe.context, probe.extension, args, 1, 2, results) == 0);
    CHECK(results[0] == 21 && results[1] == -14 && results[2] == sentinel);
}

void check_changed_bounds(const Image& image) {
    Bytes bytes = image.bytes;
    const Method& clamp = lookup(image, "Probe", "Clamp", "i32(i32,i32)");
    // Raise the lower bound to 3. Invert the upper test to bgt.s and swap its exits.
    replace_il(bytes, clamp, {0x02, 0x19, 0x2f, 0x02, 0x19, 0x2a, 0x02,
                              0x03, 0x30, 0x02, 0x02, 0x2a, 0x03, 0x2a});
    const Method& callee = lookup(image, "Limits", "get_Capped");
    CHECK(callee.il_size == 9 && bytes.at(callee.il_offset + 1) == 0x1f);
    bytes.at(callee.il_offset + 2) = 7;
    const Probe probe(bytes);
    const int32_t inputs[] = {INT32_MIN, 2, 3, 4, 7, 8, INT32_MAX};
    const int32_t expected[] = {3, 3, 3, 4, 7, 7, 7};
    for (size_t i = 0; i < sizeof inputs / sizeof inputs[0]; ++i) {
        int32_t result = sentinel;
        CHECK(novaclr_invoke_i32(probe.context, probe.extension, &inputs[i], 1, &result) == 0);
        CHECK(result == expected[i]);
    }
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const Image image = read_image(argv[1]);
    check_wrong_thread(image);
    check_bad_bodies(image);
    check_typed_entry(image);
    check_changed_bounds(image);
    std::puts("TASK-004 NovaCLR thread, IL rejection, limits, recovery and bounds OK");
    return 0;
}
