#include <novaclr/api.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <thread>
#include <type_traits>

static_assert(std::is_standard_layout_v<NCR_Api>);
static_assert(sizeof(NCR_Handle) == 8 && sizeof(NCR_Status) == 4);
static_assert(offsetof(NCR_Api, size) == 0 && offsetof(NCR_Api, major) == 4);
static_assert(offsetof(NCR_Api, create) == 8 && offsetof(NCR_Api, diagnostic) == 8 + sizeof(void*));
static_assert(offsetof(NCR_Api, close) == 8 + 2 * sizeof(void*) && sizeof(NCR_Api) == 8 + 3 * sizeof(void*));

namespace {

bool test_thread_ownership(const NCR_Api& api) {
    NCR_Handle owner = 0;
    if (api.create(&owner) != NCR_OK) {
        return false;
    }
    bool isolated = false;
    std::thread other([&] {
        uint32_t needed = 0;
        NCR_Handle untouched = 91;
        isolated = api.diagnostic(nullptr, 0, &needed) == NCR_OK && needed == 1 &&
                   api.close(owner) == NCR_WRONG_STATE &&
                   api.diagnostic(nullptr, 0, &needed) == NCR_OK && needed > 1 &&
                   api.create(&untouched) == NCR_WRONG_STATE && untouched == 91;
    });
    other.join();
    uint32_t needed = 0;
    return isolated && api.diagnostic(nullptr, 0, &needed) == NCR_OK && needed == 1 &&
           api.close(owner) == NCR_OK;
}

bool test_contended_create(const NCR_Api& api) {
    constexpr unsigned count = 8;
    std::array<std::thread, count> threads;
    std::array<NCR_Status, count> results{};
    std::atomic<unsigned> ready{0};
    std::atomic<unsigned> attempted{0};
    std::atomic<bool> valid{true};
    for (unsigned i = 0; i < count; ++i) {
        threads[i] = std::thread([&, i] {
            ++ready;
            while (ready.load() != count) {
                std::this_thread::yield();
            }
            NCR_Handle handle = UINT64_MAX;
            results[i] = api.create(&handle);
            ++attempted;
            // Hold the winning context until every other attempt has returned.
            if (results[i] == NCR_OK) {
                while (attempted.load() != count) {
                    std::this_thread::yield();
                }
                if (!handle || handle == UINT64_MAX || api.close(handle) != NCR_OK) {
                    valid = false;
                }
            } else if (results[i] != NCR_WRONG_STATE || handle != UINT64_MAX) {
                valid = false;
            }
        });
    }
    unsigned winners = 0;
    for (unsigned i = 0; i < count; ++i) {
        threads[i].join();
        if (results[i] == NCR_OK) {
            ++winners;
        }
    }
    return valid && winners == 1;
}

}  // namespace

int main() {
    const NCR_Api* api = nullptr;
    if (ncr_query(NCR_API_MAJOR, sizeof(NCR_Api), &api) != NCR_OK || !api ||
        !test_thread_ownership(*api)) {
        return 1;
    }
    for (int round = 0; round < 32; ++round) {
        if (!test_contended_create(*api)) {
            std::fprintf(stderr, "Concurrent ownership failed in round %d\n", round);
            return 2;
        }
    }
    if (!test_thread_ownership(*api)) {
        return 3;
    }
    std::puts("R0 thread-local ownership and 32 x 8 create races OK");
    return 0;
}
