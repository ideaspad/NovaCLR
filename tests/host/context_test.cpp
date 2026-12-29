#include "novaclr.h"
#include "context.h"

#include <cstdio>

namespace {

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "%s failed at line %d: %s\n", __func__, __LINE__, #expr); \
        return false; \
    } \
} while (0)

constexpr uint64_t sentinel = UINT64_MAX;

// H03-H05: reject invalid requests before they can publish or revoke a handle.
bool test_destroy_stale_handle_preserves_new_context() {
    uint64_t first = 0;
    uint64_t other = sentinel;
    CHECK(novaclr_create(NOVACLR_ABI_V1, nullptr) == 2);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &first) == 0);
    CHECK(first != 0);
    CHECK(novaclr_create(0, nullptr) == 2);
    CHECK(novaclr_create(0, &other) == 1);
    CHECK(other == sentinel);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &other) == 8);
    CHECK(other == sentinel);
    CHECK(novaclr_destroy(0) == 2);
    CHECK(novaclr_destroy(first) == 0);
    CHECK(novaclr_destroy(first) == 2);

    uint64_t second = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &second) == 0);
    CHECK(second != 0 && second != first);
    CHECK(novaclr_destroy(first) == 2);
    CHECK(novaclr_destroy(second) == 0);
    return true;
}

// H05: exercise the production slot with a reachable generation limit.
bool test_exhausted_slot_stays_retired() {
    novaclr::host::ContextSlot slot(2);
    uint64_t first = 0;
    uint64_t last = 0;
    CHECK(slot.create(first) == 0 && first != 0);
    CHECK(slot.destroy(first) == 0);
    // The next even state encodes a closed slot, never a valid handle.
    CHECK(slot.destroy(first + 1) == 2);
    CHECK(slot.create(last) == 0 && last != 0 && last != first);
    CHECK(slot.destroy(first) == 2);
    CHECK(slot.destroy(last) == 0);

    uint64_t other = sentinel;
    CHECK(slot.create(other) == 7 && other == sentinel);
    CHECK(slot.destroy(last) == 2);
    CHECK(slot.create(other) == 7 && other == sentinel);
    return true;
}

}  // namespace

int main() {
    if (!test_destroy_stale_handle_preserves_new_context() ||
        !test_exhausted_slot_stays_retired()) {
        return 1;
    }
    std::puts("TASK-002 H03-H05 OK");
    return 0;
}
