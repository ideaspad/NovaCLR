#include <novaclr/api.h>

#include "runtime/catalog.h"
#include "runtime/lifecycle.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <new>
#include <thread>
#include <vector>

namespace {

using namespace novaclr::runtime;
using namespace std::chrono_literals;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "timer_context_test failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(expr) check((expr), __LINE__)

// Inject into the owner only, never the native producer.
// The very first allocation also probes nested close before publication.
thread_local int countdown = -1;
thread_local NCR_Handle retry_close = 0;
thread_local NCR_Handle retiring = 0;

void release(void* ptr) noexcept {
    if (retiring) {
        const auto handle = retiring;
        retiring = 0;
        CHECK(close_context(handle) == SlotStatus::Busy);
    }
    std::free(ptr);
}

NCR_Bytes text(const char* value) {
    return {reinterpret_cast<const std::uint8_t*>(value), static_cast<std::uint32_t>(std::strlen(value))};
}

NCR_Handle load(const NCR_ApiR1& sync, NCR_Handle context, const char* path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = input.tellg();
    CHECK(size > 0 && size <= UINT32_MAX);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    CHECK(input.seekg(0).read(reinterpret_cast<char*>(bytes.data()), size).good());
    NCR_Handle image = 0;
    CHECK(sync.load(context, {bytes.data(), static_cast<std::uint32_t>(size)}, &image) == NCR_OK);
    return image;
}

void drain(const NCR_ApiR7& api, NCR_Handle context, std::uint64_t request, bool cancel) {
    const auto end = std::chrono::steady_clock::now() + 10s;
    bool observed = false;
    for (;;) {
        CHECK(std::chrono::steady_clock::now() < end);
        NCR_AsyncProgress progress{};
        std::uint32_t needed = 99;
        CHECK(api.advance(context, &progress, nullptr, 0, &needed) == NCR_OK);
        CHECK(needed == 0 && progress.request == request);
        if (progress.event == NCR_EVENT_RELEASED) {
            CHECK(observed && !progress.live && !progress.ready && !progress.producers);
            return;
        }
        if (progress.event != NCR_EVENT_PENDING) {
            CHECK(!observed && progress.live == 1);
            CHECK(progress.event == (cancel ? NCR_EVENT_CANCELED : NCR_EVENT_COMPLETED));
            CHECK(cancel ? !progress.steps : progress.steps && progress.result == 10);
            observed = true;
        }
        std::this_thread::yield();
    }
}

// Each trial starts with a new catalog and the same non-resumable leaf.
// Failing a registration after code publication may leave a verified
// program cached. It must never enqueue work or expose a partial ticket.
int cold_promotions(const NCR_ApiR7& api, const char* path) {
    const auto& sync = api.base.base.base;
    const auto& base = sync.base;
    constexpr std::int32_t arg = 14;
    constexpr int max_trials = 2048;
    for (int cut = 0; cut < max_trials; ++cut) {
        NCR_Handle context = 0;
        CHECK(base.create(&context) == NCR_OK);
        const auto image = load(sync, context, path);
        CHECK(sync.seal(context) == NCR_OK);
        NCR_Handle method = 0;
        CHECK(sync.resolve(context, image, text("Nova.Tests.KernelCases"), text("Clamp"),
                           text("i32(i32)"), &method) == NCR_OK);
        std::int32_t result = 0;
        CHECK(sync.invoke_i32(context, method, &arg, 1, &result) == NCR_OK && result == 10);
        CHECK(cache_state().entries == 1 && !needs_drain());
        NCR_Handle request = UINT64_MAX;
        countdown = cut;
        const auto status = api.start_timer(context, method, 0, arg, &request);
        const bool injected = countdown == -1;
        countdown = -1;
        if (injected) {
            CHECK(status == NCR_OUT_OF_MEMORY && request == UINT64_MAX && !needs_drain());
            NCR_FailureInfo info{};
            std::uint32_t size = 0;
            CHECK(sync.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &size) == NCR_OK);
            CHECK(size == sizeof(info) && info.status == status && info.context == context);
            CHECK(info.health == NCR_HEALTH_HEALTHY && info.disposition == NCR_DISPOSITION_CONTINUE);
            CHECK(info.steps == 0 && info.effects == 0 && cache_state().entries == 1);
            result = 0;
            CHECK(sync.invoke_i32(context, method, &arg, 1, &result) == NCR_OK && result == 10);
            CHECK(api.start_timer(context, method, 0, arg, &request) == NCR_OK);
        } else {
            CHECK(status == NCR_OK);
        }
        CHECK(request && request != UINT64_MAX && needs_drain());
        drain(api, context, request, false);
        CHECK(api.request_close(context) == NCR_OK);
        NCR_AsyncProgress progress{};
        NCR_CloseReport report{};
        std::uint32_t needed = 0;
        CHECK(api.advance(context, &progress, &report, sizeof(report), &needed) == NCR_OK);
        CHECK(progress.event == NCR_EVENT_CLOSED && report.status == NCR_OK);
        CHECK(!needs_drain() && !cache_state().entries);
        if (!injected) {
            return cut;
        }
    }
    return -1;
}

}  // namespace

void* operator new(std::size_t bytes) {
    if (retry_close) {
        const auto handle = retry_close;
        retry_close = 0;
        CHECK(close_context(handle) == SlotStatus::Busy);
    }
    if (countdown == 0) {
        countdown = -1;
        throw std::bad_alloc{};
    }
    if (countdown > 0) {
        --countdown;
    }
    if (auto* result = std::malloc(bytes ? bytes : 1)) {
        return result;
    }
    throw std::bad_alloc{};
}

void operator delete(void* ptr) noexcept { release(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { release(ptr); }

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const NCR_Api* base = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR7), &base) == NCR_OK);
    const auto& api = *reinterpret_cast<const NCR_ApiR7*>(base);
    const int recovered = cold_promotions(api, argv[1]);
    CHECK(recovered >= 4);
    std::printf("Cold promotion: %d owner allocations recovered with no published timer\n", recovered);
    const auto& sync = api.base.base.base;
    NCR_Handle context = 0;
    CHECK(base->create(&context) == NCR_OK);
    const auto image = load(sync, context, argv[1]);
    CHECK(sync.seal(context) == NCR_OK);
    NCR_Handle method = 0;
    CHECK(sync.resolve(context, image, text("Nova.Tests.KernelCases"), text("Clamp"),
                       text("i32(i32)"), &method) == NCR_OK);

    // Upgrade an already cached scalar leaf to a resumable call frame.
    const std::int32_t arg = 14;
    std::int32_t result = 0;
    CHECK(sync.invoke_i32(context, method, &arg, 1, &result) == NCR_OK && result == 10);
    // Warm a non-leaf continuation so the first allocation is the timer
    // context itself, independent of planner and STL debug allocations.
    NCR_Handle statics = 0;
    CHECK(sync.resolve(context, image, text("Nova.Tests.KernelCases"), text("Statics"),
                       text("i32(i32)"), &statics) == NCR_OK);
    CHECK(sync.invoke_i32(context, statics, &arg, 1, &result) == NCR_OK && result == 112);
    std::uint64_t request = 0;
    countdown = 0;
    const auto rejected = api.start_timer(context, statics, 0, arg, &request);
    countdown = -1;
    CHECK(rejected == NCR_OUT_OF_MEMORY && !request && !needs_drain());
    CHECK(sync.invoke_i32(context, statics, &arg, 1, &result) == NCR_OK && result == 324);
    CHECK(sync.invoke_i32(context, method, &arg, 1, &result) == NCR_OK && result == 10);
    const auto before = cache_state();
    CHECK(before.entries == 2 && !needs_drain());
    retry_close = context;
    CHECK(api.start_timer(context, method, 0, arg, &request) == NCR_OK);
    CHECK(!retry_close && needs_drain());
    const auto upgraded = cache_state();
    CHECK(upgraded.publications == before.publications + 1 && upgraded.entries == before.entries);
    evict_programs();
    CHECK(cache_state().retained_bytes == upgraded.retained_bytes);
    drain(api, context, request, false);

    // Exercise every fallible C++ allocation through the native registration.
    // A failed prepare cannot leave even a canceled action visible.
    int failures = 0;
    for (; failures < 32; ++failures) {
        std::uint64_t next = UINT64_MAX;
        countdown = failures;
        const auto status = api.start_timer(context, method, 60000, 9, &next);
        countdown = -1;
        if (status == NCR_OK) {
            CHECK(next > request && api.cancel_timer(context, next) == NCR_OK);
            drain(api, context, next, true);
            break;
        }
        CHECK(status == NCR_OUT_OF_MEMORY && next == UINT64_MAX);
        NCR_AsyncProgress progress{};
        std::uint32_t needed = 0;
        CHECK(api.advance(context, &progress, nullptr, 0, &needed) == NCR_OK);
        CHECK(progress.event == NCR_EVENT_PENDING && !progress.request && !progress.live);
        CHECK(!progress.ready && !progress.producers);
    }
    CHECK(failures >= 3 && failures < 32);
    CHECK(api.start_timer(context, method, 0, arg, &request) == NCR_OK);
    drain(api, context, request, false);
    CHECK(api.request_close(context) == NCR_OK);
    NCR_AsyncProgress progress{};
    NCR_CloseReport report{};
    std::uint32_t needed = 0;
    CHECK(api.advance(context, &progress, &report, sizeof(report) - 1, &needed) == NCR_BUFFER_TOO_SMALL);
    CHECK(needs_drain() && needed == sizeof(report) && cache_state().entries == before.entries);
    retiring = context;
    CHECK(api.advance(context, &progress, &report, sizeof(report), &needed) == NCR_OK);
    CHECK(progress.event == NCR_EVENT_CLOSED && report.status == NCR_OK);
    CHECK(!retiring && !needs_drain() && !cache_state().entries);
    CHECK(base->close(context) == NCR_STALE_HANDLE);
    CHECK(base->create(&context) == NCR_OK);
    load(sync, context, argv[1]);
    retiring = context;
    CHECK(base->close(context) == NCR_OK && !retiring);
    std::printf("Timer context: scalar promotion, %d registration rollbacks, retry and drain OK\n", failures);
}
