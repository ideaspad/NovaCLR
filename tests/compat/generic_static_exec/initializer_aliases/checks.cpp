#include "metadata/image.h"
#include "novaclr.h"
#include "vm/typed/module_index.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

metadata::Image load(const char* file) {
    std::ifstream input(file, std::ios::binary);
    require(input.good(), "missing input image");
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct Context {
    uint64_t value = 0;
    Context() { require(!novaclr_create(NOVACLR_ABI_V1, &value), "cannot create context"); }
    ~Context() { if (value) (void)novaclr_destroy(value); }
    uint64_t add(const metadata::Image& image) const {
        uint64_t id = 0;
        require(!novaclr_load(value, image.bytes.data(), static_cast<uint32_t>(image.bytes.size()), &id),
                "cannot load assembly");
        return id;
    }
};

void replay(const metadata::Image& source, const metadata::Image& transit, const metadata::Image& client,
            const char* trace) {
    Context ctx;
    ctx.add(source);
    ctx.add(transit);
    const auto image = ctx.add(client);
    std::ifstream input(trace);
    int32_t arg = 0, expected = 0;
    std::string name;
    unsigned count = 0;
    while (input >> name >> arg >> expected) {
        uint64_t method = 0;
        require(!novaclr_resolve(ctx.value, image, "Guest", name.c_str(), "i32(i32)", &method), "missing method");
        int32_t result = -999;
        const auto code = novaclr_invoke_i32(ctx.value, method, &arg, 1, &result);
        if (code != 0 || result != expected) {
            char text[1024] = {};
            uint32_t size = 0;
            (void)novaclr_diagnostic(text, sizeof text, &size);
            std::cerr << name << "(" << arg << ") expected=" << expected << " actual=" << result
                      << " status=" << code << " " << text << '\n';
            throw std::runtime_error("unexpected result");
        }
        ++count;
    }
    require(input.eof() && count == 7, "incomplete comparison");
    require(!novaclr_destroy(ctx.value), "context destruction failed");
    ctx.value = 0;
}

void isolation(const metadata::Image& source, const metadata::Image& transit, const metadata::Image& client,
               const char* trace) {
    std::ifstream input(trace);
    std::string method;
    int32_t arg = 0, kind = 0, mask = 0;
    require((input >> method >> arg >> kind) && method == "Prime" && arg == 0, "invalid first reference");
    require((input >> method >> arg >> mask) && method == "Compare" && arg == 0, "invalid reference mask");
    typed::ModuleIndex index;
    const auto compile = [&](const char* name) {
        const metadata::Method* entry = nullptr;
        require(!metadata::resolve_method(client, "Guest", name, "i32(i32)", entry), "missing test entry");
        return index.compile(client, *entry, {&source, &transit, &client});
    };
    const auto prime = compile("Prime");
    const auto compare = compile("Compare");
    const auto data = compile("ForeignData");
    typed::StaticState defining, bridge, local;
    const typed::StaticImages registry{prime.dependencies.get(), {{&source, &defining}, {&transit, &bridge}}};
    const auto run = [&](const typed::Plan& plan, int32_t first, uint64_t budget = 100000) {
        return typed::execute_with_images(plan, &first, 1, budget, 64, local, registry);
    };
    // Find the first instruction in the inner .cctor without embedding a
    // compiler-specific offset. Stop before it can write to the counter.
    bool interrupted = false;
    for (uint64_t budget = 1; budget <= 64; ++budget) {
        try {
            (void)run(prime, 1, budget);
            throw std::runtime_error("missed the nested instruction budget");
        } catch (const ir::Error& error) {
            if (error.status != 7 || std::string_view(error.reason) != "typed instruction budget") throw;
            for (const auto* state : {&defining, &bridge, &local}) {
                require(state->initializers.empty() && state->failures.empty() && state->integers.empty() &&
                        !state->failure_nodes && !state->failure_text, "interrupted initialization was committed");
            }
            if (error.image == &source) {
                interrupted = true;
                break;
            }
        }
    }
    require(interrupted && run(prime, 1) == kind && run(compare, 2) == mask, "retry lost the cause");
    for (const auto* state : {&defining, &bridge, &local}) {
        require(state->failures.size() == 1 && state->initializers.size() == 1 &&
                state->initializers.begin()->second == typed::StaticState::Phase::Failed, "wrong failure owner");
    }
    require(defining.failures.begin()->first == bridge.failures.begin()->first, "fixture needs equal RIDs");
    // Rehydrating a foreign exception via a local type must not grant
    // access to Data in the suspended or disconnected defining heap.
    try {
        (void)run(data, 0);
        throw std::runtime_error("foreign data became local");
    } catch (const ir::Error& error) {
        if (error.status != 5 || std::string_view(error.reason) !=
            "imported initializer needs defining exception state") throw;
    }
    const auto counts = defining.integers;
    std::weak_ptr<const typed::InitializationFailure> failed = defining.failures.begin()->second;
    std::weak_ptr<typed::ImageHeap> old_heap = defining.heap;
    require(run(compare, 0) == mask && counts == defining.integers &&
            failed.lock() == defining.failures.begin()->second, "failure was retried or replaced");
    // Simulate replacing only the source state, retaining the same metadata.
    // Both copied subgraphs keep their common cause. The new source must
    // produce a distinct one despite reusing every numeric key and address.
    defining = {};
    require(failed.expired() && old_heap.expired(), "relayed exception kept the defining graph or heap alive");
    require(run(compare, 1) == (mask & ~15) && run(compare, 0) == (mask & ~15),
            "new image state inherited an old identity");
    bridge = {};
    local = {};
    require(run(compare, 0) == mask, "fresh relays did not bind the new cause");
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc != 7) return 2;
    const auto source = load(argv[1]);
    const auto transit = load(argv[2]);
    const auto client = load(argv[3]);
    for (int first = 4; first < argc; ++first) replay(source, transit, client, argv[first]);
    isolation(source, transit, client, argv[4]);
    std::cout << "Alias contexts=3 rows=21 retry=1 reset=1 denied=1\n";
} catch (const novaclr::ir::Error& error) {
    std::cerr << "status=" << error.status << " IL=" << error.il_offset << " " << error.reason << '\n';
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << "metadata=" << error.status << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
