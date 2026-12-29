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
constexpr int32_t sentinel = -945672;
constexpr auto signature = "i32(i32)";

void check(bool ok, const std::string& reason) {
    if (!ok) throw std::runtime_error(reason);
}

Bytes image(const std::string& dir, const std::string& project, const std::string& name) {
    const auto path = dir + "/" + project + "/bin/Release/net10.0/" + name + ".dll";
    std::ifstream file(path, std::ios::binary);
    check(file.good(), "cannot read " + path);
    return {std::istreambuf_iterator<char>(file), {}};
}

struct Images {
    Bytes caller;
    Bytes target;
    Bytes middle;
    Bytes neighbor;
    Bytes base;
};

struct Row {
    std::string name;
    uint32_t wrapper;
    uint32_t offset;
    uint32_t member;
    std::string mvid;
    uint32_t owner;
    uint32_t method;
    std::string outcome;
};

std::string hex(const std::array<uint8_t, 16>& bytes) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    for (uint8_t byte : bytes) {
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 15]);
    }
    return result;
}

class Internal {
public:
    Internal(const Images& images, bool retry)
        : source_(novaclr::metadata::parse_image(images.caller.data(), images.caller.size())) {
        const std::vector<std::string> platform{
            "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"};
        std::vector<Bytes> inputs{images.caller, images.target, images.middle, images.neighbor};
        if (retry) {
            try {
                context_.load(inputs, platform);
                throw std::runtime_error("ChainBase was supplied by the neighbor");
            } catch (const ParseError& error) {
                check(error.status == 4, "missing ChainBase load status");
            }
        }
        inputs.push_back(images.base);
        caller_ = context_.load(inputs, platform);
        entry_ = context_.resolve(caller_, "GenericEntry");
    }

    bool bind(const Row& row) const {
        // Composite's MemberRef belongs to Inner<T> and requires an open
        // caller scope. describe_member accepts only a standalone reference.
        if (row.name == "Composite") return true;
        const auto& method = source_.methods.at((row.wrapper & 0xffffffu) - 1);
        const auto at = method.il_offset + row.offset;
        const novaclr::metadata::ByteReader code(source_.bytes, {method.il_offset, method.il_size});
        check(code.read8(at) == 0x28, "missing call at oracle offset");
        const auto token = code.read32(at + 1);
        if ((token >> 24) == 43 && !bind_instance(row, token)) return false;
        if (row.outcome != "ok") return true;
        try {
            auto found = context_.describe_member(caller_, row.member);
            return found.token == row.method && found.type.type_rid == row.owner &&
                   hex(found.type.mvid) == row.mvid;
        } catch (const ParseError& error) {
            std::fprintf(stderr, "%s metadata status %d: %s\n", row.name.c_str(), error.status, error.reason);
            return false;
        }
    }

    int32_t invoke(const Row& row, int32_t input, int32_t& output) const {
        InvocationError error{};
        const auto status = context_.invoke_i32(entry_, row.name, signature, &input, 1, output, 1000, 6, &error);
        if (status && row.name != "Composite") {
            check(error.token == row.wrapper && error.il_offset == row.offset &&
                  error.mvid == context_.describe(entry_).mvid, "wrong caller location for " + row.name);
        }
        return status;
    }

    bool supported(const Row& row) const {
        return row.name == "ErasedStep" || row.name == "ErasedMethod" ||
               row.name == "Neighbor" || row.name == "Control";
    }

    void close() { check(context_.unload() == 0, "internal unload"); }

private:
    bool bind_instance(const Row& row, uint32_t token) const {
        using novaclr::metadata::ElementType;
        try {
            const auto found = context_.describe_member(caller_, token);
            if (row.outcome != "ok" || !found.instantiation || found.token != row.method ||
                found.type.type_rid != row.owner || hex(found.type.mvid) != row.mvid) return false;
            const auto& instance = *found.instantiation;
            const auto& owner = instance.declaring_arguments;
            const bool pair = row.name == "FixedPair" || row.name == "ReorderedPair";
            // The base Root<int> retains the projected second argument.
            // Stable drops the original argument, including LocalArgument.
            return instance.named_types.empty() && instance.arguments.size() == 1 &&
                   instance.arguments[0].kind == (pair ? ElementType::U4 : ElementType::I4) &&
                   (pair ? owner.size() == 1 && owner[0].kind == ElementType::I4 : owner.empty());
        } catch (const ParseError& error) {
            if (error.status == 5 && row.outcome != "ok") return true;
            std::fprintf(stderr, "%s MethodSpec status %d: %s\n", row.name.c_str(), error.status, error.reason);
            return false;
        }
    }

    novaclr::metadata::Image source_;
    LoadContext context_;
    AssemblyHandle caller_;
    TypeHandle entry_;
};

#ifdef NOVACLR_INHERITED_ABI
class Public {
public:
    Public(const Images& images, bool retry) {
        check(novaclr_create(NOVACLR_ABI_V1, &context_) == 0, "novaclr_create");
        load(images.neighbor);
        if (!retry) load(images.base);
        load(images.middle);
        load(images.target);
        caller_ = load(images.caller);
        if (retry) {
            retry_ = resolve("ErasedStep");
            int32_t input = 17, value = sentinel;
            check(novaclr_invoke_i32(context_, retry_, &input, 1, &value) == 5 && value == sentinel,
                  "missing ChainBase should reject the first call");
            load(images.base);
        }
    }

    bool bind(const Row& row) {
        method_ = row.name == "ErasedStep" && retry_ ? retry_ : resolve(row.name);
        return method_ != 0;
    }

    int32_t invoke(const Row&, int32_t input, int32_t& output) const {
        return novaclr_invoke_i32(context_, method_, &input, 1, &output);
    }

    bool supported(const Row& row) const {
        // Erasure does not authorize arbitrary non-scalar type arguments.
        return row.name != "NamedStep" && row.name != "NamedMethod";
    }

    void close() { check(novaclr_destroy(context_) == 0, "novaclr_destroy"); }

private:
    uint64_t load(const Bytes& bytes) const {
        uint64_t handle = 0;
        check(novaclr_load(context_, bytes.data(), static_cast<uint32_t>(bytes.size()), &handle) == 0,
              "novaclr_load");
        return handle;
    }

    uint64_t resolve(const std::string& name) const {
        uint64_t handle = 0;
        check(novaclr_resolve(context_, caller_, "GenericEntry", name.c_str(), signature, &handle) == 0,
              "novaclr_resolve " + name);
        return handle;
    }

    uint64_t context_ = 0;
    uint64_t caller_ = 0;
    uint64_t method_ = 0;
    uint64_t retry_ = 0;
};
#endif

template<typename Runner>
int compare(const std::string& dir) {
    uint32_t total = 0;
    // A new context with the same nominal identities must recover after
    // the substituted middle assembly invalidates the prior constructions.
    for (const std::string phase : {"retry", "strict", "reload"}) {
        const std::string middle = phase == "strict" ? "Strict" : "Middle";
        std::ifstream rows(dir + "/" + middle + ".txt");
        check(rows.good(), "missing " + middle + " reference");
        const Images images{image(dir, "Caller", "ChainCaller"), image(dir, "Target", "ChainTarget"),
                            image(dir, middle, "ChainMiddle"), image(dir, "Neighbor", "Neighbor"),
                            image(dir, "Base", "ChainBase")};
        Runner runner(images, phase == "retry");
        uint32_t count = 0, errors = 0, accepted = 0;
        Row row{};
        while (rows >> row.name) {
            check(static_cast<bool>(rows >> row.wrapper >> row.offset >> row.member >> row.mvid >>
                                    row.owner >> row.method >> row.outcome), "truncated row");
            check(row.wrapper >> 24 == 6 && row.member >> 24 == 10, "unexpected metadata token");
            check(row.outcome == "ok" || row.outcome == "type" || row.outcome == "method", "invalid outcome");
            if (!runner.bind(row)) {
                std::fprintf(stderr, "%s %s declaration mismatch\n", phase.c_str(), row.name.c_str());
                ++errors;
            }
            const int32_t wanted = row.outcome == "ok" && runner.supported(row) ? 0 : 5;
            for (int i = 0; i < 5; ++i) {
                int32_t input, reference, value = sentinel;
                check(static_cast<bool>(rows >> input >> reference), "truncated inputs");
                const auto status = runner.invoke(row, input, value);
                const int32_t expected = wanted ? sentinel : reference;
                const bool matches = status == wanted && value == expected;
                if (i == 0 || !matches)
                    std::printf("%s %s(%d) CLR %s, expected (%d,%d), NovaCLR (%d,%d)\n",
                                phase.c_str(), row.name.c_str(), input, row.outcome.c_str(),
                                wanted, expected, status, value);
                if (!matches) ++errors;
                if (!status) ++accepted;
                ++count;
            }
        }
        runner.close();
        check(rows.eof() && count == 70, "wrong reference row count");
        std::printf("NovaCLR %s: %u successful calls, %u rejected, %u mismatches\n",
                    phase.c_str(), accepted, count - accepted, errors);
        total += errors;
    }
    return total ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2) return compare<Internal>(argv[1]);
#ifdef NOVACLR_INHERITED_ABI
        if (argc == 3 && std::string(argv[2]) == "--abi") return compare<Public>(argv[1]);
#endif
        throw std::runtime_error("expected generic inheritance input directory [--abi]");
    } catch (const ParseError& error) {
        std::fprintf(stderr, "status %d at %zu: %s\n", error.status, error.offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
