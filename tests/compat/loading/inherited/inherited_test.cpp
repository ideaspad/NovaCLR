#include "vm/loading/load_context.h"
#ifdef NOVACLR_INHERITED_ABI
#include "novaclr.h"
#endif

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace novaclr::vm::loading;
using novaclr::metadata::ParseError;
using Bytes = std::vector<uint8_t>;
constexpr int32_t sentinel = 0x2468ace;

void require(bool condition, const std::string& detail) {
    if (!condition) throw std::runtime_error(detail);
}

Bytes image(const std::string& root, const std::string& project, const std::string& assembly) {
    const auto path = root + "/" + project + "/bin/Release/net10.0/" + assembly + ".dll";
    std::ifstream file(path, std::ios::binary);
    require(file.good(), "cannot read " + path);
    return {std::istreambuf_iterator<char>(file), {}};
}

struct Inputs {
    Bytes caller;
    Bytes target;
    Bytes outside;
    Bytes neighbor;
    Bytes wrong;
};

enum class Scenario { Direct, Retry, Wrong, Reload };

struct Sample {
    int32_t input;
    std::string outcome;
    int32_t value;
};

struct Binding {
    std::string name;
    uint32_t wrapper;
    uint32_t reference;
    std::string mvid;
    uint32_t owner;
    uint32_t method;
    std::array<Sample, 5> samples;
};

std::vector<Binding> read_rows(const std::string& path, size_t count) {
    std::ifstream rows(path);
    require(rows.good(), "missing " + path);
    std::vector<Binding> bindings;
    Binding row{};
    while (rows >> row.name) {
        require(static_cast<bool>(rows >> row.wrapper >> row.reference >> row.mvid >> row.owner >> row.method),
                "truncated binding");
        require((row.wrapper >> 24) == 6 && (row.name == "Through" ? !row.reference : row.reference >> 24 == 10),
                "unexpected caller token");
        for (auto& sample : row.samples) {
            require(static_cast<bool>(rows >> sample.input >> sample.outcome >> sample.value),
                    "truncated observation");
            require(sample.outcome == "ok" || sample.outcome == "access" || sample.outcome == "missing",
                    "unknown reference outcome");
        }
        bindings.push_back(row);
    }
    require(rows.eof() && bindings.size() == count, "unexpected reference row count in " + path);
    return bindings;
}

std::string hex(const std::array<uint8_t, 16>& bytes) {
    constexpr char alphabet[] = "0123456789ABCDEF";
    std::string value;
    for (const auto byte : bytes) {
        value.push_back(alphabet[byte >> 4]);
        value.push_back(alphabet[byte & 15]);
    }
    return value;
}

class Internal {
public:
    Internal(const Inputs& inputs, Scenario scenario)
        : context_({}, VersionPolicy::Exact, scenario == Scenario::Direct ?
                   InitializationPolicy::Reject : InitializationPolicy::ExplicitI32),
          wrong_(scenario == Scenario::Wrong) {
        const std::vector<std::string> platform{
            "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"};
        std::vector<Bytes> images{inputs.caller, inputs.target, inputs.neighbor};
        if (scenario == Scenario::Retry) {
            try {
                context_.load(images, platform);
                throw std::runtime_error("Neighbor incorrectly supplied the missing Outside reference");
            } catch (const ParseError& error) {
                require(error.status == 4, "missing Outside load status");
            }
        }
        images.push_back(wrong_ ? inputs.wrong : inputs.outside);
        caller_ = context_.load(images, platform);
        entry_ = context_.resolve(caller_, "Entry");
    }

    bool bind(const Binding& row) const {
        if (row.name == "Through") {
            const auto type = context_.describe(entry_);
            return row.owner == type.type_rid && row.mvid == hex(type.mvid);
        }
        const bool missing = row.name == "Missing" || (wrong_ && row.name == "ForeignBase");
        // The metadata query returns an open declaration, even for a
        // method that is inaccessible to the caller or cannot execute.
        try {
            const auto found = context_.describe_member(caller_, row.reference);
            return found.token == row.method && found.type.type_rid == row.owner &&
                   hex(found.type.mvid) == row.mvid && !missing;
        } catch (const ParseError& error) {
            std::printf("%s lookup status %d: %s\n", row.name.c_str(), error.status, error.reason);
            return missing && error.status == 4;
        }
    }

    int32_t call(const Binding& row, int32_t input, int32_t& value) const {
        InvocationError error{};
        const auto status = context_.invoke_i32(entry_, row.name, "i32(i32)", &input, 1, value,
                                                1000, 4, &error);
        if (status && row.name != "Through") {
            require(error.token == row.wrapper && error.il_offset == 1 &&
                    error.mvid == context_.describe(entry_).mvid, row.name + " failure location");
        }
        return status;
    }

    int32_t expected(const Binding& row, const Sample& sample) const {
        if (sample.outcome == "missing" || (wrong_ && row.name == "ForeignBase")) return 4;
        // The internal i32 path excludes constructed declaring types and
        // method arguments other than System.Int32.
        if (sample.outcome == "access" || row.name == "Reordered" ||
            row.name == "FixedBase" || row.name == "Through") return 5;
        return 0;
    }

    void close() { require(context_.unload() == 0, "unload"); }

private:
    LoadContext context_;
    AssemblyHandle caller_;
    TypeHandle entry_;
    bool wrong_;
};

#ifdef NOVACLR_INHERITED_ABI
class Public {
public:
    Public(const Inputs& inputs, Scenario scenario) : inputs_(inputs), scenario_(scenario) {
        require(novaclr_create(NOVACLR_ABI_V1, &context_) == 0, "novaclr_create");
        load(inputs.neighbor);
        if (scenario != Scenario::Retry) load(scenario == Scenario::Wrong ? inputs.wrong : inputs.outside);
        load(inputs.target);
        caller_ = load(inputs.caller);
    }

    bool bind(const Binding& row) {
        method_ = 0;
        if (novaclr_resolve(context_, caller_, "Entry", row.name.c_str(), "i32(i32)", &method_) || !method_)
            return false;
        if (scenario_ == Scenario::Retry && row.name == "ForeignBase") {
            int32_t value = sentinel;
            const auto status = call(row, row.samples.front().input, value);
            require(status == 5 && value == sentinel, "missing Outside was not rejected");
            load(inputs_.outside); // Reuse the same resolved method after adding the missing image.
        }
        return true;
    }

    int32_t call(const Binding&, int32_t input, int32_t& value) const {
        return novaclr_invoke_i32(context_, method_, &input, 1, &value);
    }

    int32_t expected(const Binding& row, const Sample& sample) const {
        if (sample.outcome != "ok" || (row.name == "ForeignBase" && scenario_ == Scenario::Wrong) ||
            row.name == "InheritedRead") return 5;
        return 0;
    }

    void close() { require(novaclr_destroy(context_) == 0, "novaclr_destroy"); }

private:
    uint64_t load(const Bytes& bytes) const {
        uint64_t handle = 0;
        require(novaclr_load(context_, bytes.data(), static_cast<uint32_t>(bytes.size()), &handle) == 0,
                "novaclr_load");
        return handle;
    }
    uint64_t context_ = 0;
    uint64_t caller_ = 0;
    uint64_t method_ = 0;
    const Inputs& inputs_;
    Scenario scenario_;
};
#endif

template<typename Runner>
void compare(Runner& runner, const std::vector<Binding>& bindings) {
    uint32_t failures = 0, accepted = 0;
    for (const auto& row : bindings) {
        if (!runner.bind(row)) {
            std::fprintf(stderr, "%s binding mismatch\n", row.name.c_str());
            ++failures;
        }
        for (const auto& sample : row.samples) {
            int32_t value = sentinel;
            const auto status = runner.call(row, sample.input, value);
            const auto wanted = runner.expected(row, sample);
            const auto expected_value = wanted ? sentinel : sample.value;
            const bool matched = status == wanted && value == expected_value;
            if (sample.input == 17 || !matched)
                std::printf("%s(%d) expected status %d value %d, NovaCLR status %d value %d\n",
                            row.name.c_str(), sample.input, wanted, expected_value, status, value);
            if (!matched) ++failures;
            if (status == 0) ++accepted;
        }
    }
    runner.close();
    std::printf("NovaCLR: %zu wrappers, %u successful calls, %zu rejected, %u mismatches\n",
                bindings.size(), accepted, bindings.size() * 5 - accepted, failures);
    require(!failures, "inherited method comparison failed");
}

template<typename Runner>
void run(const Inputs& inputs, const std::string& root, bool foreign) {
    const auto direct = read_rows(root + "/expected.txt", 12);
    if (!foreign) {
        Runner runner(inputs, Scenario::Direct);
        compare(runner, direct);
        return;
    }
    const auto cases = read_rows(root + "/foreign.txt", 3);
    require(cases.front().name == "ForeignBase" && cases[1].name == "NeighborControl" &&
            cases.back().name == "InheritedRead",
            "incorrect foreign cases");
    for (auto scenario : {Scenario::Retry, Scenario::Wrong, Scenario::Reload}) {
        Runner runner(inputs, scenario);
        auto sequence = cases;
        if (scenario == Scenario::Wrong) {
            // A failed inherited edge must not poison direct calls to the
            // same target image. The last context uses the correct DLL again.
            sequence.pop_back(); // The reference for StaticBase belongs to the original Outside image.
            for (const auto& row : direct) if (row.name == "Control") sequence.push_back(row);
            require(sequence.size() == 3, "missing direct control");
        }
        compare(runner, sequence);
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc >= 2 && argc <= 4, "expected inherited input directory [--foreign] [--abi]");
        const std::string root = argv[1];
        const bool foreign = argc >= 3 && std::string(argv[2]) == "--foreign";
        const int next = foreign ? 3 : 2;
        const Inputs inputs{image(root, "Caller", "Caller"), image(root, "Target", "InheritedTarget"),
                            image(root, "Outside", "Outside"), image(root, "Neighbor", "Neighbor"),
                            image(root, "Wrong", "Outside")};
        if (argc == next) {
            run<Internal>(inputs, root, foreign);
            return 0;
        }
#ifdef NOVACLR_INHERITED_ABI
        if (argc == next + 1 && std::string(argv[next]) == "--abi") {
            run<Public>(inputs, root, foreign);
            return 0;
        }
#endif
        throw std::runtime_error("unknown inherited test configuration");
    } catch (const ParseError& error) {
        std::fprintf(stderr, "status %d at %zu: %s\n", error.status, error.offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
