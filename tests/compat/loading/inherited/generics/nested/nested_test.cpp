#include "novaclr.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void check(bool ok, const std::string& reason) {
    if (!ok) throw std::runtime_error(reason);
}

uint64_t load(uint64_t context, const std::string& root, const std::string& project, const std::string& name) {
    const auto path = root + "/" + project + "/bin/Release/net10.0/" + name + ".dll";
    std::ifstream input(path, std::ios::binary);
    check(input.good(), "Cannot read " + path);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
    uint64_t assembly = 0;
    check(bytes.size() <= UINT32_MAX &&
          novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0 && assembly,
          "Cannot load " + path);
    return assembly;
}

enum class Scenario { Complete, Missing, Older, Strict };

uint64_t load_chain(uint64_t context, const std::string& root, Scenario scenario) {
    // The neighboring definition has the same name and RID as the real
    // base. Its arrival before ChainBase must not affect method selection.
    load(context, root, "Neighbor", "Neighbor");
    if (scenario == Scenario::Older) load(context, root, "nested/Version", "ChainBase");
    if (scenario == Scenario::Complete || scenario == Scenario::Strict) load(context, root, "Base", "ChainBase");
    load(context, root, scenario == Scenario::Strict ? "Strict" : "Middle", "ChainMiddle");
    load(context, root, "Target", "ChainTarget");
    load(context, root, "Caller", "ChainCaller");
    return load(context, root, "nested/Entry", "Entry");
}

std::set<std::string> wrappers() {
    return {"FixedEcho", "FixedPair", "Reordered", "ReorderedPair", "Nearest",
            "ErasedStep", "ErasedMethod", "Composite", "Combined"};
}

uint64_t resolve(uint64_t context, uint64_t entry, const std::string& name) {
    uint64_t method = 0;
    check(novaclr_resolve(context, entry, "NestedEntry", name.c_str(), "i32(i32)", &method) == 0 && method,
          "Cannot resolve " + name);
    return method;
}

void reject(uint64_t context, const std::string& root, uint64_t entry, Scenario scenario) {
    struct Retry {
        std::string name;
        uint64_t method;
        int32_t expected;
    };
    std::vector<Retry> retry;
    std::ifstream rows(root + "/nested/sites.txt");
    check(rows.good(), "Missing nested call sites");
    auto remaining = wrappers();
    std::string name, origin;
    uint32_t token = 0, offset = 0;
    int32_t expected = 0, input = 17;
    constexpr int32_t sentinel = -945672;
    while (rows >> name) {
        check(remaining.erase(name) == 1 && (rows >> origin >> token >> offset >> expected) &&
              token >> 24 == 6, "Invalid nested site " + name);
        const auto method = resolve(context, entry, name);
        int32_t value = sentinel;
        check(novaclr_invoke_i32(context, method, &input, 1, &value) == 5 && value == sentinel,
              "Expected rejection without output for " + name);
        char details[4096]{}, site[64]{};
        uint32_t needed = 0;
        check(novaclr_diagnostic(details, sizeof(details), &needed) == 0, "Missing diagnostic for " + name);
        std::snprintf(site, sizeof(site), "0x%08X IL_%04X:", token, offset);
        const std::string diagnostic(details);
        check(diagnostic.find(site) != std::string::npos &&
              diagnostic.find("[ChainCaller.dll!GenericEntry." + origin + "]") != std::string::npos,
              "Wrong nested failure site for " + name + " in " + diagnostic);
        if (scenario != Scenario::Strict) retry.push_back({name, method, expected});
    }
    check(rows.eof() && remaining.empty(), "Incomplete nested call sites");
    if (!retry.empty()) {
        load(context, root, "Base", "ChainBase");
        for (const auto& call : retry) {
            int32_t value = sentinel;
            check(novaclr_invoke_i32(context, call.method, &input, 1, &value) == 0 && value == call.expected,
                  "Original method handle did not recover for " + call.name);
        }
    }
}

void compare(uint64_t context, const std::string& root, uint64_t entry) {
    std::ifstream rows(root + "/nested/expected.txt");
    check(rows.good(), "Missing nested reference results");
    auto remaining = wrappers();
    constexpr std::array<int32_t, 5> inputs{17, -3, 0, INT32_MIN, INT32_MAX};
    std::string name;
    while (rows >> name) {
        check(remaining.erase(name) == 1, "Unexpected or repeated wrapper " + name);
        const auto method = resolve(context, entry, name);
        for (int32_t input : inputs) {
            int32_t argument, expected, actual = -945672;
            check((rows >> argument >> expected) && argument == input, "Invalid reference row " + name);
            const auto status = novaclr_invoke_i32(context, method, &argument, 1, &actual);
            if (status || actual != expected) {
                char details[4096]{};
                uint32_t needed = 0;
                if (status && novaclr_diagnostic(details, sizeof(details), &needed) == 0)
                    std::fprintf(stderr, "%s\n", details);
                std::fprintf(stderr, "%s(%d) expected %d, NovaCLR status %d value %d\n",
                             name.c_str(), argument, expected, status, actual);
                throw std::runtime_error("Nested generic call mismatch");
            }
        }
    }
    check(rows.eof() && remaining.empty(), "Incomplete nested reference results");
}

}  // namespace

int main(int argc, char** argv) {
    uint64_t context = 0;
    try {
        check(argc == 2, "Expected a nested fixture directory");
        for (auto scenario : {Scenario::Complete, Scenario::Missing, Scenario::Older, Scenario::Strict}) {
            check(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context, "novaclr_create");
            const auto entry = load_chain(context, argv[1], scenario);
            if (scenario == Scenario::Complete) compare(context, argv[1], entry);
            else reject(context, argv[1], entry, scenario);
            if (novaclr_destroy(context) != 0) return 1;
            context = 0;
        }
    } catch (const std::exception& error) {
        if (context) novaclr_destroy(context);
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    std::puts("NovaCLR ABI matched 9 nested wrappers, 45 calls, 27 failure sites and 18 same-handle retries.");
    return 0;
}
