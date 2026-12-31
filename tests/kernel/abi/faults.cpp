#include <novaclr/api.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <thread>
#include <type_traits>
#include <vector>

namespace {

// Keep the first failing operation visible in both Debug and Release.
#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "faults.cpp line %d: %s\n", __LINE__, #expr); std::exit(1); \
} } while (0)

constexpr int32_t sentinel = 0x13572468;
constexpr uint32_t record_size = sizeof(NCR_FailureInfo);
static_assert(std::has_unique_object_representations_v<NCR_FailureInfo>);

NCR_Bytes text(const char* value) {
    return {reinterpret_cast<const uint8_t*>(value), static_cast<uint32_t>(std::strlen(value))};
}

NCR_Handle load_file(const NCR_ApiR1& api, NCR_Handle context, const char* path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = stream.tellg();
    CHECK(size > 0 && size <= UINT32_MAX);
    std::vector<uint8_t> bytes(static_cast<std::size_t>(size));
    CHECK(stream.seekg(0).read(reinterpret_cast<char*>(bytes.data()), size));
    NCR_Handle image = 0;
    CHECK(api.load(context, {bytes.data(), static_cast<uint32_t>(size)}, &image) == NCR_OK);
    CHECK(image != 0);
    return image;
}

NCR_FailureInfo read_info(const NCR_ApiR1& api, NCR_Status status, uint32_t stage) {
    NCR_FailureInfo info{};
    uint32_t needed = 0;
    CHECK(api.failure_info(NCR_FAILURE_VERSION, &info, record_size, &needed) == NCR_OK);
    CHECK(needed == record_size && info.size == needed && info.version == NCR_FAILURE_VERSION);
    CHECK(info.status == status && info.stage == stage);
    CHECK(info.steps == 0 && info.effects == 0);
    if (status != NCR_OK) {
        CHECK(info.request_id != 0);
    }
    return info;
}

void check_empty(const NCR_ApiR1& api) {
    const auto info = read_info(api, NCR_OK, NCR_STAGE_NONE);
    CHECK(!info.context && !info.image && !info.method && !info.token);
    uint32_t length = 0;
    CHECK(api.base.diagnostic(nullptr, 0, &length) == NCR_OK && length == 1);
}

std::vector<uint8_t> read_text(const NCR_Api& api) {
    uint32_t length = 0;
    CHECK(api.diagnostic(nullptr, 0, &length) == NCR_OK && length > 1);
    std::vector<uint8_t> bytes(length, 0x5a);
    uint32_t needed = 0;
    CHECK(api.diagnostic(bytes.data(), length, &needed) == NCR_OK);
    CHECK(needed == length && bytes.back() == 0);
    return bytes;
}

void check_failed_reads(const NCR_ApiR1& api) {
    constexpr uint32_t version = NCR_FAILURE_VERSION;
    NCR_FailureInfo record{};
    std::memset(&record, 0x5a, sizeof(record));
    const auto untouched = record;
    uint32_t needed = 37;
    CHECK(api.failure_info(version + 1, &record, record_size, &needed) == NCR_VERSION_MISMATCH);
    CHECK(needed == 37);
    CHECK(api.failure_info(version, nullptr, record_size, &needed) == NCR_BAD_ARGUMENT);
    CHECK(needed == 37);
    CHECK(api.failure_info(version, &record, record_size, nullptr) == NCR_BAD_ARGUMENT);
    CHECK(api.failure_info(version, &record, record_size, &record.file_offset) == NCR_BAD_ARGUMENT);
    CHECK(api.failure_info(version, nullptr, 0, &needed) == NCR_OK && needed == record_size);
    needed = 0;
    CHECK(api.failure_info(version, &record, record_size - 1, &needed) == NCR_BUFFER_TOO_SMALL);
    CHECK(needed == record_size && std::memcmp(&record, &untouched, record_size) == 0);

    uint32_t length = 0;
    CHECK(api.base.diagnostic(nullptr, 0, &length) == NCR_OK && length > 1);
    std::vector<uint8_t> bytes(length, 0xa5);
    const auto saved = bytes;
    CHECK(api.base.diagnostic(bytes.data(), length, nullptr) == NCR_BAD_ARGUMENT);
    CHECK(api.base.diagnostic(bytes.data(), length - 1, &needed) == NCR_BUFFER_TOO_SMALL);
    CHECK(needed == length && bytes == saved);
}

void check_foreign_thread(const NCR_ApiR1& api, NCR_Handle context, NCR_Handle image, NCR_Handle method) {
    check_empty(api);
    NCR_Handle other = UINT64_MAX;
    CHECK(api.resolve(context, image, text("Probe"), text("Clamp"), text("i32(i32,i32)"), &other)
          == NCR_WRONG_STATE);
    CHECK(other == UINT64_MAX);
    read_info(api, NCR_WRONG_STATE, NCR_STAGE_RESOLVE);
    const int32_t args[] = {29, 12};
    int32_t result = sentinel;
    CHECK(api.invoke_i32(context, method, args, 2, &result) == NCR_WRONG_STATE);
    CHECK(result == sentinel);
    read_info(api, NCR_WRONG_STATE, NCR_STAGE_INVOKE);
    CHECK(api.base.close(context) == NCR_WRONG_STATE);
    read_info(api, NCR_WRONG_STATE, NCR_STAGE_CLOSE);
    const NCR_Api* output = &api.base;
    CHECK(ncr_query(NCR_API_MAJOR + 1, sizeof(api), &output) == NCR_VERSION_MISMATCH);
    CHECK(output == &api.base);
    read_info(api, NCR_VERSION_MISMATCH, NCR_STAGE_QUERY);
}

void test_snapshot_lifetime(const NCR_ApiR1& api, const char* cases_path, const char* probe_path) {
    NCR_Handle context = 0;
    CHECK(api.base.create(&context) == NCR_OK);
    const auto cases = load_file(api, context, cases_path);
    const auto probe = load_file(api, context, probe_path);
    CHECK(cases != probe && api.seal(context) == NCR_OK);
    NCR_Handle clamp = 0;
    NCR_Handle field = 0;
    CHECK(api.resolve(context, probe, text("Probe"), text("Clamp"), text("i32(i32,i32)"), &clamp) == NCR_OK);
    CHECK(api.resolve(context, probe, text("Probe"), text("ViaField"), text("i32(i32)"), &field) == NCR_OK);
    const int32_t args[] = {29, 12};
    int32_t result = sentinel;
    CHECK(api.invoke_i32(context, clamp, args, 1, &result) == NCR_BAD_ARGUMENT && result == sentinel);
    const auto bad_count = read_info(api, NCR_BAD_ARGUMENT, NCR_STAGE_INVOKE);
    CHECK(bad_count.il_offset == UINT32_MAX && bad_count.file_offset == UINT32_MAX);
    CHECK(api.invoke_i32(context, clamp, args, 2, &result) == NCR_OK && result == 12);
    check_empty(api);

    // Probe.ViaField starts with newobj at IL_0000. A known zero offset must
    // survive retirement and cannot be confused with an absent location.
    result = sentinel;
    CHECK(api.invoke_i32(context, field, args, 1, &result) == NCR_UNSUPPORTED && result == sentinel);
    const auto original = read_info(api, NCR_UNSUPPORTED, NCR_STAGE_PREPARE);
    CHECK(original.request_id != bad_count.request_id);
    CHECK(original.context == context && original.image == probe && original.method == field);
    CHECK(original.token == 0x06000003 && original.il_offset == 0);
    CHECK(original.health == NCR_HEALTH_HEALTHY && original.disposition == NCR_DISPOSITION_CONTINUE);
    const auto diagnostic = read_text(api.base);
    std::thread other([&] { check_foreign_thread(api, context, probe, clamp); });
    other.join();
    check_failed_reads(api);
    const NCR_Api* prefix = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_Api), &prefix) == NCR_OK && prefix == &api.base);
    CHECK(prefix->close(context) == NCR_OK);
    const auto saved = read_info(api, NCR_UNSUPPORTED, NCR_STAGE_PREPARE);
    CHECK(std::memcmp(&saved, &original, record_size) == 0 && diagnostic == read_text(*prefix));

    // Reuse the same load and resolve order so that a slot-only identity
    // would wrongly let old image and method handles address the new catalog.
    NCR_Handle fresh = 0;
    CHECK(prefix->create(&fresh) == NCR_OK && fresh != context);
    check_empty(api);
    const auto new_cases = load_file(api, fresh, cases_path);
    const auto new_probe = load_file(api, fresh, probe_path);
    CHECK(new_cases != cases && new_probe != probe && api.seal(fresh) == NCR_OK);
    NCR_Handle new_clamp = 0;
    CHECK(api.resolve(fresh, new_probe, text("Probe"), text("Clamp"), text("i32(i32,i32)"), &new_clamp) == NCR_OK);
    CHECK(new_clamp != clamp);
    NCR_Handle method = UINT64_MAX;
    CHECK(api.resolve(fresh, cases, text("Nova.Tests.KernelCases"), text("Clamp"), text("i32(i32)"),
                      &method) == NCR_STALE_HANDLE && method == UINT64_MAX);
    read_info(api, NCR_STALE_HANDLE, NCR_STAGE_RESOLVE);
    CHECK(api.invoke_i32(fresh, clamp, args, 2, &result) == NCR_STALE_HANDLE && result == sentinel);
    read_info(api, NCR_STALE_HANDLE, NCR_STAGE_INVOKE);
    CHECK(api.invoke_i32(context, new_clamp, args, 2, &result) == NCR_STALE_HANDLE && result == sentinel);
    CHECK(api.invoke_i32(fresh, new_clamp, args, 2, &result) == NCR_OK && result == 12);
    check_empty(api);
    CHECK(prefix->close(fresh) == NCR_OK);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3);
    const NCR_Api* base = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &base) == NCR_OK);
    CHECK(base && base->size >= sizeof(NCR_ApiR1));
    const auto& api = *reinterpret_cast<const NCR_ApiR1*>(base);
    check_empty(api);
    test_snapshot_lifetime(api, argv[1], argv[2]);
    std::puts("R1 failure snapshots, thread isolation and retired handle checks OK");
    return 0;
}
