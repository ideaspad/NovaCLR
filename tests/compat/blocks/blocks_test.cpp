#include "vm/typed/blocks.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

using novaclr::vm::typed::FrameBlocks;
using novaclr::vm::typed::StorageError;

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "frame blocks line %d: %s\n", __LINE__, #expression); \
    std::exit(EXIT_FAILURE); \
} } while (false)

template<class Action>
void reject(int32_t status, Action action) {
    try {
        action();
    } catch (const StorageError& error) {
        CHECK(error.status == status && error.reason && *error.reason);
        return;
    }
    CHECK(false);
}

void access() {
    FrameBlocks memory;
    const auto id = memory.allocate(1, 10);
    CHECK(id && memory.size(id) == 10);
    CHECK(memory.read(id, 1, 8) == 0);
    memory.write(id, 1, 8, UINT64_C(0xfedcba9876543210));
    CHECK(memory.read(id, 0, 1) == 0 && memory.read(id, 9, 1) == 0);
    CHECK(memory.read(id, 1, 2) == 0x3210);
    CHECK(memory.read(id, 3, 4) == 0xba987654u);
    CHECK(memory.read(id, 8, 1) == 0xfe);
    memory.write(id, 1, 1, 0xff80);
    memory.write(id, 2, 2, 0xabcd0123);
    memory.write(id, 4, 4, UINT64_C(0x1234567889abcdef));
    CHECK(memory.read(id, 1, 8) == UINT64_C(0xfe89abcdef012380));
    memory.fill(id, 1, 0x80, 8);
    CHECK(memory.read(id, 1, 8) == UINT64_C(0x8080808080808080));
    CHECK(memory.read(id, 0, 1) == 0 && memory.read(id, 9, 1) == 0);
}

void overlap() {
    FrameBlocks memory;
    const auto a = memory.allocate(1, 8);
    const auto b = memory.allocate(2, 8);
    // Snapshot semantics are independent of copy direction. Include both
    // ends, exact aliases, disjoint blocks and all legal empty ranges.
    constexpr std::array<uint8_t, 8> original{0, 1, 2, 3, 4, 5, 6, 7};
    for (uint32_t n = 0; n <= 8; ++n) {
        for (uint32_t from = 0; from <= 8 - n; ++from) {
            for (uint32_t to = 0; to <= 8 - n; ++to) {
                for (const auto dest : {a, b}) {
                    memory.write(a, 0, 8, UINT64_C(0x0706050403020100));
                    memory.fill(b, 0, 0xff, 8);
                    memory.copy(dest, to, a, from, n);
                    for (uint32_t i = 0; i < 8; ++i) {
                        const auto old = dest == a ? original[i] : 0xffu;
                        const auto want = i >= to && i < to + n ? original[from + (i - to)] : old;
                        CHECK(memory.read(dest, i, 1) == want);
                        if (dest == b) {
                            CHECK(memory.read(a, i, 1) == original[i]);
                        }
                    }
                }
            }
        }
    }
}

void bounds() {
    FrameBlocks memory;
    reject(3, [&] { memory.allocate(0, 1); });
    CHECK(memory.allocate(1, 0) == 0 && memory.size(0) == 0);
    const auto id = memory.allocate(1, 8);
    memory.fill(0, 0, 4, 0);
    memory.copy(0, 0, id, 8, 0);
    memory.copy(id, 8, 0, 0, 0);
    memory.copy(0, 0, 0, 0, 0);
    memory.fill(id, 8, 1, 0);
    memory.write(id, 0, 8, UINT64_C(0x0706050403020100));
    for (uint32_t width : {0u, 3u, 5u, 6u, 7u, 9u, UINT32_MAX}) {
        reject(3, [&] { memory.write(id, 0, width, 0); });
        reject(3, [&] { memory.read(id, 0, width); });
    }
    reject(3, [&] { memory.read(0, 0, 1); });
    reject(3, [&] { memory.write(0, 0, 1, 0); });
    reject(3, [&] { memory.fill(0, 1, 0, 0); });
    reject(3, [&] { memory.fill(id, 9, 0, 0); });
    reject(3, [&] { memory.fill(id, 1, 0, UINT64_MAX); });
    reject(3, [&] { memory.read(id, UINT64_MAX - 1, 4); });
    reject(3, [&] { memory.write(id, UINT64_MAX, 8, 0); });
    reject(3, [&] { memory.write(id, 7, 2, 0); });
    reject(3, [&] { memory.copy(id, 0, id, 1, 8); });
    reject(3, [&] { memory.copy(id, 1, id, 0, 8); });
    reject(3, [&] { memory.copy(id, 1, id, 1, UINT64_MAX); });
    reject(3, [&] { memory.copy(id, 0, id, UINT64_MAX, 0); });
    reject(3, [&] { memory.copy(id, UINT64_MAX, id, 0, 1); });
    reject(3, [&] { memory.copy(id, 0, UINT32_MAX, 0, 0); });
    CHECK(memory.read(id, 0, 8) == UINT64_C(0x0706050403020100));
}

void pointer_ranges() {
    FrameBlocks memory;
    const auto id = memory.allocate(1, 13);
    CHECK(memory.offset(0, 0, 0, false) == 0);
    CHECK(memory.offset(id, 0, 13, false) == 13);
    CHECK(memory.offset(id, 13, 13, true) == 0);
    CHECK(memory.offset(id, 4, UINT64_MAX, false) == 3);
    CHECK(memory.offset(id, 4, UINT64_MAX, true) == 5);
    CHECK(memory.offset(id, 13, 0, true) == 13);
    reject(3, [&] { memory.offset(id, 14, 1, true); });
    reject(3, [&] { memory.offset(id, 13, 1, false); });
    reject(3, [&] { memory.offset(id, 0, 1, true); });
    reject(3, [&] { memory.offset(0, 0, 1, false); });
    for (const bool subtract : {false, true}) {
        reject(3, [&] { memory.offset(id, 1, UINT64_C(1) << 32, subtract); });
        reject(3, [&] { memory.offset(id, 1, UINT64_C(1) << 63, subtract); });
        reject(3, [&] { memory.offset(id, 1, UINT64_MAX >> 1, subtract); });
    }
    memory.validate_i32_span(0, 0, 0);
    memory.validate_i32_span(id, 1, 3);
    memory.validate_i32_span(id, 13, 0);
    reject(3, [&] { memory.validate_i32_span(0, 0, 1); });
    reject(3, [&] { memory.validate_i32_span(id, 2, 3); });
    reject(3, [&] { memory.validate_i32_span(id, 0, INT32_MAX); });
    reject(3, [&] { memory.validate_i32_span(id, UINT64_MAX, 1); });
    reject(6, [&] { memory.validate_i32_span(id, 0, -1); });
    memory.release(1);
    reject(3, [&] { memory.offset(id, 0, 0, false); });
    reject(3, [&] { memory.validate_i32_span(id, 0, 0); });
}

void lifetime_and_budget() {
    FrameBlocks memory;
    constexpr uint64_t limit = 16 * 1024 * 1024;
    constexpr uint64_t charge = 192;
    reject(7, [&] { memory.allocate(1, UINT64_MAX); });
    reject(7, [&] { memory.allocate(1, UINT64_C(1) << 32); });
    reject(7, [&] { memory.allocate(1, limit - charge + 1); });
    const auto parent = memory.allocate(1, 8);
    memory.write(parent, 0, 8, UINT64_MAX);
    const auto child = memory.allocate(2, 8);
    const auto large = memory.allocate(2, limit - 3 * charge - 16);
    CHECK(parent != child && child != large);
    memory.copy(child, 0, parent, 0, 8);
    CHECK(memory.read(child, 0, 8) == UINT64_MAX);
    CHECK(memory.allocate(3, 0) == 0);
    reject(7, [&] { memory.allocate(3, 1); });
    memory.release(3);
    memory.release(2);
    memory.release(2);
    CHECK(memory.read(parent, 0, 8) == UINT64_MAX);
    reject(3, [&] { memory.size(child); });
    reject(3, [&] { memory.read(large, 0, 1); });
    reject(3, [&] { memory.fill(child, 0, 1, 0); });
    reject(3, [&] { memory.copy(parent, 0, child, 0, 0); });
    reject(7, [&] { memory.allocate(4, limit - charge); });
    memory.release(1);
    const auto next = memory.allocate(4, limit - charge);
    CHECK(next > large && memory.read(next, 0, 8) == 0);
    CHECK(memory.read(next, memory.size(next) - 8, 8) == 0);
    reject(3, [&] { memory.write(parent, 0, 1, 1); });
    CHECK(memory.read(next, 0, 1) == 0);
}

}  // namespace

int main() {
    access();
    overlap();
    bounds();
    pointer_ranges();
    lifetime_and_budget();
    std::puts("TASK-031/051 frame blocks OK");
}
