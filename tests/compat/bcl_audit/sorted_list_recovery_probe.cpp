/* Same-context C ABI recovery probe for SortedList<TKey, TValue> (novaclr.h only). */
#include "novaclr.h"

#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr int32_t kInputs[5] = {0, 1, -1, INT32_MIN, INT32_MAX};
constexpr int32_t kSentinel = 0x51a7e321;

void fail(const char* msg, int line) {
    char diag[512] = {};
    uint32_t needed = 0;
    novaclr_diagnostic(diag, static_cast<uint32_t>(sizeof(diag)), &needed);
    std::fprintf(stderr, "FAIL line %d: %s (diag=%s)\n", line, msg, diag);
    std::exit(1);
}

#define CHECK(cond) do { if (!(cond)) fail(#cond, __LINE__); } while (0)

std::vector<uint8_t> read_file(const char* path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    CHECK(in.good());
    const auto size = in.tellg();
    CHECK(size > 0);
    std::vector<uint8_t> buf(static_cast<size_t>(size));
    in.seekg(0, std::ios::beg);
    CHECK(in.read(reinterpret_cast<char*>(buf.data()), size).good());
    return buf;
}

uint64_t load_image(uint64_t ctx, const std::vector<uint8_t>& bytes) {
    uint64_t asm_id = 0;
    CHECK(novaclr_load(ctx, bytes.data(), static_cast<uint32_t>(bytes.size()), &asm_id) == 0 && asm_id != 0);
    return asm_id;
}

std::map<std::string, std::vector<int32_t>> read_oracle(const char* path) {
    std::ifstream in(path);
    CHECK(in.good());
    std::map<std::string, std::vector<int32_t>> out;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream iss(line);
        std::string cls, method;
        CHECK(static_cast<bool>(iss >> cls >> method));
        std::vector<int32_t> vals(5, 0);
        for (int i = 0; i < 5; ++i) {
            int64_t v = 0;
            CHECK(static_cast<bool>(iss >> v));
            vals[static_cast<size_t>(i)] = static_cast<int32_t>(v);
        }
        out[method] = std::move(vals);
    }
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 6 && novaclr_abi_version() == NOVACLR_ABI_V1);
    const auto app = read_file(argv[1]);
    const auto rt = read_file(argv[2]);
    const auto col = read_file(argv[3]);
    const auto core = read_file(argv[4]);
    const auto oracle = read_oracle(argv[5]);

    const char* methods[5] = {
        "IntIntViews",
        "IntStringBasicAndViews",
        "IntStringGc",
        "StringIntBasicAndViews",
        "StringIntGc",
    };
    for (const char* name : methods) CHECK(oracle.count(name) == 1);
    CHECK(oracle.count("IntIntExceptions") == 1);

    const std::vector<uint8_t>* orders[3][3] = {
        {&rt, &col, &core},
        {&col, &rt, &core},
        {&core, &rt, &col},
    };

    uint32_t accepted = 0;
    uint32_t rejected = 0;
    uint64_t stale_handle = 0;

    for (int ord = 0; ord < 3; ++ord) {
        uint64_t ctx = 0;
        CHECK(novaclr_create(NOVACLR_ABI_V1, &ctx) == 0 && ctx != 0);
        const uint64_t app_id = load_image(ctx, app);

        uint64_t handles[5] = {};
        for (int m = 0; m < 5; ++m) {
            CHECK(novaclr_resolve(ctx, app_id, "SortedListMigration", methods[m], "i32(i32)", &handles[m]) == 0 &&
                  handles[m] != 0);
        }
        uint64_t exc_handle = 0;
        CHECK(novaclr_resolve(ctx, app_id, "SortedListMigration", "IntIntExceptions", "i32(i32)", &exc_handle) == 0 &&
              exc_handle != 0);

        if (stale_handle != 0) {
            int32_t out = kSentinel;
            CHECK(novaclr_invoke_i32(ctx, stale_handle, &kInputs[0], 1, &out) == 2 && out == kSentinel);
        }

        // Stages 0..2: incomplete deps -> must refuse (status=5, sentinel intact) on single & batch.
        // Stage 3: all 3 deps loaded -> single & overlapping batch must succeed and match oracle.
        // Stage 4: duplicate System.Collections loaded -> must fail closed (status=5, sentinel intact).
        for (int stage = 0; stage < 5; ++stage) {
            if (stage >= 1 && stage <= 3) {
                (void)load_image(ctx, *orders[ord][stage - 1]);
            } else if (stage == 4) {
                (void)load_image(ctx, col);
            }

            const bool expect_ok = (stage == 3);
            for (int m = 0; m < 5; ++m) {
                uint64_t again = 0;
                CHECK(novaclr_resolve(ctx, app_id, "SortedListMigration", methods[m], "i32(i32)", &again) == 0 &&
                      again == handles[m]);

                const auto& expected = oracle.at(methods[m]);
                if (!expect_ok) {
                    int32_t out = kSentinel;
                    const int32_t st = novaclr_invoke_i32(ctx, handles[m], &kInputs[0], 1, &out);
                    CHECK(st == 5 && out == kSentinel);
                    ++rejected;

                    int32_t batch_out[5] = {kSentinel, kSentinel, kSentinel, kSentinel, kSentinel};
                    const int32_t bst = novaclr_invoke_i32_batch(ctx, handles[m], kInputs, 1, 5, batch_out);
                    CHECK(bst == 5);
                    for (int i = 0; i < 5; ++i) CHECK(batch_out[i] == kSentinel);
                    ++rejected;
                } else {
                    for (int i = 0; i < 5; ++i) {
                        int32_t out = kSentinel;
                        const int32_t st = novaclr_invoke_i32(ctx, handles[m], &kInputs[i], 1, &out);
                        CHECK(st == 0 && out == expected[static_cast<size_t>(i)]);
                        ++accepted;
                    }
                    int32_t overlap[5] = {kInputs[0], kInputs[1], kInputs[2], kInputs[3], kInputs[4]};
                    const int32_t bst = novaclr_invoke_i32_batch(ctx, handles[m], overlap, 1, 5, overlap);
                    CHECK(bst == 0);
                    for (int i = 0; i < 5; ++i) CHECK(overlap[i] == expected[static_cast<size_t>(i)]);
                    ++accepted;
                }
            }

            // For IntIntExceptions (which falls back to standalone when Collections is absent),
            // verify fail-closed whenever Collections IS loaded without complete deps, exact oracle
            // match on stage 3, and fail-closed on duplicate Collections (stage 4).
            const bool col_loaded = (ord == 0 && stage >= 2) || (ord == 1 && stage >= 1) || (ord == 2 && stage >= 3);
            if (stage == 3) {
                const auto& expected = oracle.at("IntIntExceptions");
                for (int i = 0; i < 5; ++i) {
                    int32_t out = kSentinel;
                    CHECK(novaclr_invoke_i32(ctx, exc_handle, &kInputs[i], 1, &out) == 0 &&
                          out == expected[static_cast<size_t>(i)]);
                    ++accepted;
                }
            } else if (col_loaded) {
                int32_t out = kSentinel;
                CHECK(novaclr_invoke_i32(ctx, exc_handle, &kInputs[0], 1, &out) == 5 && out == kSentinel);
                ++rejected;
            }
        }

        stale_handle = handles[0];
        CHECK(novaclr_destroy(ctx) == 0);
    }

    std::printf("PASS accepted=%u rejected=%u orders=3 methods=6\n", accepted, rejected);
    return 0;
}
