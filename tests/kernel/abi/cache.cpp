#include <novaclr/api.h>

#include "runtime/catalog.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <vector>

namespace {

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "cache.cpp line %d: %s\n", __LINE__, #expr); std::exit(1); \
} } while (0)

using novaclr::runtime::cache_state;
using novaclr::runtime::evict_programs;

NCR_Bytes text(const char* value) {
    return {reinterpret_cast<const uint8_t*>(value), static_cast<uint32_t>(std::strlen(value))};
}

enum class Event { Publish, Hit, Reject, Invalid, Stale };

// Only inspect counters between completed API calls on the owning thread.
struct Host {
    const NCR_ApiR1& api;
    NCR_Handle context;

    NCR_Handle load(const char* path) const {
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

    NCR_Handle resolve(NCR_Handle image, const char* type, const char* name, const char* signature) const {
        NCR_Handle method = 0;
        CHECK(api.resolve(context, image, text(type), text(name), text(signature), &method) == NCR_OK);
        CHECK(method != 0);
        return method;
    }

    void invoke(NCR_Handle method, std::initializer_list<int32_t> args, Event event, int32_t expected = 0) const {
        constexpr int32_t sentinel = 0x13572468;
        int32_t result = sentinel;
        const auto before = cache_state();
        const auto status = api.invoke_i32(context, method, args.begin(), static_cast<uint32_t>(args.size()), &result);
        const auto after = cache_state();
        const bool publish = event == Event::Publish;
        const bool hit = event == Event::Hit;
        if (publish || hit) {
            CHECK(status == NCR_OK && result == expected);
        } else {
            CHECK(result == sentinel);
            if (event == Event::Reject) {
                CHECK(status == NCR_UNSUPPORTED);
            } else {
                CHECK(status == (event == Event::Stale ? NCR_STALE_HANDLE : NCR_BAD_ARGUMENT));
            }
            NCR_FailureInfo failure{};
            uint32_t needed = 0;
            CHECK(api.failure_info(NCR_FAILURE_VERSION, &failure, sizeof(failure), &needed) == NCR_OK);
            CHECK(failure.status == status && failure.effects == 0 && failure.steps == 0);
            CHECK(failure.stage == (event == Event::Reject ? NCR_STAGE_PREPARE : NCR_STAGE_INVOKE));
        }
        // A rejected body can attempt preparation but must not occupy a slot.
        CHECK(after.attempts == before.attempts + (publish || event == Event::Reject));
        CHECK(after.publications == before.publications + publish);
        CHECK(after.entries == before.entries + publish);
        CHECK(after.hits == before.hits + hit);
        CHECK(publish ? after.retained_bytes > before.retained_bytes : after.retained_bytes == before.retained_bytes);
    }
};

void check_empty() {
    const auto state = cache_state();
    CHECK(state.attempts == 0 && state.publications == 0 && state.hits == 0);
    CHECK(state.entries == 0 && state.retained_bytes == 0);
}

void check_eviction() {
    const auto before = cache_state();
    CHECK(before.entries == 3 && before.retained_bytes > 0);
    evict_programs();
    const auto after = cache_state();
    CHECK(after.entries == 0 && after.retained_bytes == 0);
    CHECK(after.attempts == before.attempts && after.publications == before.publications);
    CHECK(after.hits == before.hits);
}

void test_cache(const NCR_ApiR1& api, const char* cases_path, const char* probe_path) {
    Host host{api, 0};
    CHECK(api.base.create(&host.context) == NCR_OK);
    const auto cases = host.load(cases_path);
    const auto probe = host.load(probe_path);
    CHECK(api.seal(host.context) == NCR_OK);
    constexpr auto type = "Nova.Tests.KernelCases";
    const auto statics = host.resolve(cases, type, "Statics", "i32(i32)");
    const auto one = host.resolve(cases, type, "Clamp", "i32(i32)");
    const auto two = host.resolve(probe, "Probe", "Clamp", "i32(i32,i32)");
    const auto field = host.resolve(probe, "Probe", "ViaField", "i32(i32)");
    CHECK(one != two);
    check_empty();

    host.invoke(statics, {0, 0}, Event::Invalid);
    host.invoke(statics, {0}, Event::Publish, 112);
    host.invoke(statics, {0}, Event::Hit, 324);
    host.invoke(one, {17, 6}, Event::Invalid);
    host.invoke(one, {17}, Event::Publish, 10);
    host.invoke(two, {17, 6}, Event::Publish, 6);
    host.invoke(one, {4}, Event::Hit, 4);
    host.invoke(two, {17}, Event::Invalid);
    host.invoke(two, {17, 12}, Event::Hit, 12);
    host.invoke(field, {17}, Event::Reject);
    host.invoke(one, {-1}, Event::Hit, 0);
    check_eviction();

    // Each call increments State<int> twice and State<uint> once. The third
    // call must see 100*5 + 10*3 + 6 even though all code was evicted.
    CHECK(host.resolve(cases, type, "Statics", "i32(i32)") == statics);
    host.invoke(statics, {0}, Event::Publish, 536);
    host.invoke(statics, {0}, Event::Hit, 748);
    host.invoke(two, {17, 6}, Event::Publish, 6);
    host.invoke(one, {17}, Event::Publish, 10);
    CHECK(api.base.close(host.context) == NCR_OK);

    CHECK(api.base.create(&host.context) == NCR_OK);
    const auto fresh = host.load(cases_path);
    CHECK(api.seal(host.context) == NCR_OK);
    const auto new_statics = host.resolve(fresh, type, "Statics", "i32(i32)");
    CHECK(new_statics != statics);
    check_empty();
    host.invoke(statics, {0}, Event::Stale);
    host.invoke(new_statics, {0}, Event::Publish, 112);
    host.invoke(new_statics, {0}, Event::Hit, 324);
    CHECK(api.base.close(host.context) == NCR_OK);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3);
    const NCR_Api* base = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &base) == NCR_OK);
    CHECK(base && base->size >= sizeof(NCR_ApiR1));
    test_cache(*reinterpret_cast<const NCR_ApiR1*>(base), argv[1], argv[2]);
    std::puts("R2 cache: independent roots, rejection, eviction 112/324/536/748, recreation 112/324 OK");
    return 0;
}
