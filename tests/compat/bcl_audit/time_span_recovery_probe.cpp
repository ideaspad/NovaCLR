// Same-context refusal and recovery probe over the public C ABI (novaclr.h only).
// Proves: empty context rejects migrated TimeSpan ops (status=5) -> adding
// System.Runtime.dll alone still rejects (status=5, missing CoreLib) -> adding
// System.Private.CoreLib.dll to the SAME context recovers and matches the
// .NET 10.0.14 oracle via both single and batch invoke.
#include "novaclr.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

std::vector<uint8_t> read_bytes(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<uint8_t> data{std::istreambuf_iterator<char>(file), {}};
    require(!data.empty() && data.size() <= UINT32_MAX, "cannot read image");
    return data;
}

uint64_t load_image(uint64_t context, const char* path) {
    const auto data = read_bytes(path);
    uint64_t handle = 0;
    const auto status = novaclr_load(context, data.data(), static_cast<uint32_t>(data.size()), &handle);
    require(status == 0 && handle != 0, "novaclr_load failed");
    return handle;
}

std::string last_diagnostic() {
    char buffer[1024]{};
    uint32_t written = 0;
    const auto status = novaclr_diagnostic(buffer, sizeof(buffer), &written);
    require(status == 0 && written > 0 && written <= sizeof(buffer), "missing diagnostic");
    return std::string(buffer);
}

struct CaseRow {
    std::string name;
    std::array<int32_t, 5> expected{};
    uint64_t method = 0;
};

}  // namespace

int main(int argc, char** argv) {
    if (argc != 5) {
        std::cerr << "usage: time_span_recovery_probe System.Runtime.dll System.Private.CoreLib.dll caller.dll oracle.tsv\n";
        return 1;
    }
    constexpr std::array<int32_t, 5> inputs{0, 1, -1, INT32_MIN, INT32_MAX};
    constexpr int32_t sentinel = -172946019;
    uint64_t context = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &context) != 0 || !context) {
        std::cerr << "novaclr_create failed\n";
        return 1;
    }
    try {
        // Phase 1: Load ONLY the caller assembly (no Runtime facade, no CoreLib).
        const auto caller = load_image(context, argv[3]);
        std::ifstream oracle(argv[4]);
        std::vector<CaseRow> rows;
        std::string owner;
        while (oracle >> owner) {
            require(owner == "Entry", "unexpected oracle owner");
            CaseRow row;
            require(bool(oracle >> row.name), "malformed oracle name");
            for (auto& value : row.expected) require(bool(oracle >> value), "malformed oracle value");
            require(novaclr_resolve(context, caller, "Entry", row.name.c_str(), "i32(i32)", &row.method) == 0 &&
                    row.method != 0, ("cannot resolve " + row.name).c_str());
            rows.push_back(std::move(row));
        }
        require(rows.size() == 24, "expected 24 TimeSpanMigration methods");

        // Every migrated method must fail closed with status=5 and preserve sentinel.
        for (const auto& row : rows) {
            int32_t output = sentinel;
            const auto status = novaclr_invoke_i32(context, row.method, &inputs[0], 1, &output);
            require(status == 5 && output == sentinel, ("empty context did not reject " + row.name).c_str());
            const auto diag = last_diagnostic();
            require(diag.find("unbound external method") != std::string::npos,
                    ("unexpected empty diagnostic for " + row.name + ": " + diag).c_str());
        }
        std::cout << "PASS phase1 empty context rejected " << rows.size() << " methods (status=5)\n";

        // Phase 2: Load System.Runtime.dll into the SAME context (still missing CoreLib).
        load_image(context, argv[1]);
        for (const auto& row : rows) {
            int32_t output = sentinel;
            const auto status = novaclr_invoke_i32(context, row.method, &inputs[0], 1, &output);
            require(status == 5 && output == sentinel, ("missing CoreLib did not reject " + row.name).c_str());
            const auto diag = last_diagnostic();
            require(diag.find("assembly: missing identity") != std::string::npos,
                    ("unexpected missing-core diagnostic for " + row.name + ": " + diag).c_str());
        }
        std::cout << "PASS phase2 runtime-only same-context rejected " << rows.size() << " methods (status=5)\n";

        // Phase 3: Load System.Private.CoreLib.dll into the SAME context -> full recovery.
        load_image(context, argv[2]);
        size_t single_ok = 0;
        size_t batch_ok = 0;
        for (const auto& row : rows) {
            for (size_t i = 0; i < inputs.size(); ++i) {
                int32_t output = sentinel;
                const auto status = novaclr_invoke_i32(context, row.method, &inputs[i], 1, &output);
                require(status == 0 && output == row.expected[i],
                        ("single recovery mismatch for " + row.name).c_str());
                ++single_ok;
            }
            std::array<int32_t, 5> batch_out{};
            batch_out.fill(sentinel);
            const auto bstatus = novaclr_invoke_i32_batch(context, row.method, inputs.data(), 1, 5, batch_out.data());
            require(bstatus == 0 && batch_out == row.expected,
                    ("batch recovery mismatch for " + row.name).c_str());
            batch_ok += 5;
        }
        std::cout << "PASS phase3 same-context recovery single=" << single_ok
                  << " batch=" << batch_ok << " (all match .NET 10.0.14 oracle)\n";

        // Phase 4: Verify post-exception stability on the same context (re-run normal arithmetic).
        for (size_t i = 0; i < inputs.size(); ++i) {
            int32_t output = sentinel;
            const auto status = novaclr_invoke_i32(context, rows[0].method, &inputs[i], 1, &output);
            require(status == 0 && output == rows[0].expected[i], "post-exception stability mismatch");
        }
        std::cout << "PASS phase4 post-exception stability verified on same context\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << error.what() << '\n';
        (void)novaclr_destroy(context);
        return 1;
    }
    return novaclr_destroy(context) == 0 ? 0 : 1;
}
