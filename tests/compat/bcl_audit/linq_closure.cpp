#include "novaclr.h"
#include "vm/loading/load_context.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using novaclr::metadata::ParseError;
using namespace novaclr::vm::loading;
using Bytes = std::vector<uint8_t>;
using Images = std::vector<Bytes>;
using Row = std::array<int32_t, 5>;
constexpr Row inputs{0, 1, -1, INT32_MIN, INT32_MAX};

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

template<class F>
void rejects(int status, F action) {
    try {
        action();
    } catch (const ParseError& e) {
        if (e.status != status) throw;
        return;
    }
    throw std::runtime_error("unexpected binding success");
}

// No platform grants. Every AssemblyRef must bind to a real image. A failed
// transaction must leave this very context available for the next attempt.
void exact_closure(Images& images, const std::vector<std::string>& names,
                   uint32_t site, uint32_t target, const std::string& mvid) {
    LoadEvents events;
    std::vector<ResolutionRequest> requests;
    events.resolving.emplace_back([&](const ResolutionRequest& request) {
        requests.push_back(request);
        return Resolution{};
    });
    LoadContext context(events);
    for (size_t i = 1; i < images.size(); ++i) {
        std::swap(images[i], images.back());
        auto omitted = std::move(images.back());
        images.pop_back();
        requests.clear();
        rejects(4, [&] { context.load(images, {}); });
        check(requests.size() == 1 && requests[0].reference_rid &&
              requests[0].assembly.find(names[i] + ", Version=") == 0, "wrong missing dependency");
        std::cout << "missing " << names[i] << " from " << requests[0].caller.substr(0,
                     requests[0].caller.find(',')) << " rid=" << requests[0].reference_rid << " status=4\n";
        images.push_back(std::move(omitted));
        std::swap(images[i], images.back());
    }
    requests.clear();
    for (int order = 0; order < 2; ++order) {
        std::reverse(images.begin() + 1, images.end());
        auto caller = context.load(images, {});
        const auto method = context.describe_member(caller, site);
        std::string actual;
        constexpr char hex[] = "0123456789ABCDEF";
        for (auto b : method.type.mvid) {
            actual += hex[b >> 4];
            actual += hex[b & 15];
        }
        check(requests.empty() && actual == mvid && method.token == target &&
              method.type.assembly.find("System.Linq, Version=10.0.0.0,") == 0, "wrong Sum binding");
        check(context.unload() == 0, "unload");
        rejects(2, [&] { context.describe_member(caller, site); });
    }
    std::cout << "PASS exact closure, two orders, Sum MVID and MethodDef, stale handles\n";
}

uint64_t load(uint64_t context, const Bytes& bytes) {
    uint64_t image = 0;
    check(bytes.size() <= UINT32_MAX &&
          novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &image) == 0 &&
          image, "ABI load");
    return image;
}

uint64_t resolve(uint64_t context, uint64_t caller, const char* name) {
    uint64_t method = 0;
    check(novaclr_resolve(context, caller, "Query", name, "i32(i32)", &method) == 0 &&
          method, "ABI resolve");
    return method;
}

void verify(uint64_t context, uint64_t method, const Row& expected, int status) {
    constexpr int32_t sentinel = 0x12345678;
    Row results;
    results.fill(sentinel);
    const auto saved = results;
    check(novaclr_invoke_i32_batch(context, method, inputs.data(), 1, 5, results.data()) == status &&
          results == (status ? saved : expected), "batch status or result");
    for (size_t i = 0; i < inputs.size(); ++i) {
        int32_t value = sentinel;
        check(novaclr_invoke_i32(context, method, &inputs[i], 1, &value) == status &&
              value == (status ? sentinel : expected[i]), "scalar status or result");
    }
}

void execute(const Images& images, const std::vector<std::string>& names,
             const Row& direct, const Row& through, bool caller_first) {
    uint64_t context = 0;
    check(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context, "ABI create");
    uint64_t caller = caller_first ? load(context, images.front()) : 0;
    size_t gate = 0;
    for (size_t i = 1; i < images.size(); ++i) {
        if (names[i] == "Gate") gate = i;
        else load(context, images[i]);
    }
    check(gate != 0, "Gate not found");
    if (!caller_first) {
        load(context, images[gate]);
        caller = load(context, images.front());
    }
    const auto a = resolve(context, caller, "Direct");
    const auto b = resolve(context, caller, "Through");
    if (caller_first) {
        verify(context, b, through, 5);
        verify(context, a, direct, 0);
        load(context, images[gate]);
    }
    verify(context, b, through, 0);
    verify(context, a, direct, 0);
    check(novaclr_destroy(context) == 0, "ABI destroy");
    std::cout << "PASS public scalar and batch " << (caller_first ?
        "caller first, missing Gate status=5, same handles recovered" : "dependencies first") << '\n';
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc >= 19, "expected two tokens, target MVID, two rows and closure");
    const auto site = static_cast<uint32_t>(std::stoul(argv[1], nullptr, 16));
    const auto target = static_cast<uint32_t>(std::stoul(argv[2], nullptr, 16));
    Row direct{}, through{};
    for (size_t i = 0; i < inputs.size(); ++i) {
        direct[i] = std::stoi(argv[4 + i]);
        through[i] = std::stoi(argv[9 + i]);
    }
    Images images;
    std::vector<std::string> names;
    for (int i = 14; i < argc; ++i) {
        std::ifstream file(argv[i], std::ios::binary);
        check(file.good(), "image open");
        images.emplace_back(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        names.push_back(std::filesystem::path(argv[i]).stem().string());
    }
    exact_closure(images, names, site, target, argv[3]);
    execute(images, names, direct, through, true);
    execute(images, names, direct, through, false);
    return 0;
} catch (const ParseError& e) {
    std::cerr << e.status << " " << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
