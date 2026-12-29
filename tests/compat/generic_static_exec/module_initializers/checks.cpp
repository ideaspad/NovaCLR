#include "metadata/image.h"
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"

#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm;
using Phase = typed::StaticState::Phase;
constexpr uint32_t module = 0x02000001u;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

metadata::Image load(const char* file) {
    std::ifstream input(file, std::ios::binary);
    require(input.good(), "missing test image");
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return metadata::parse_image(bytes.data(), bytes.size());
}

template<class Action>
void reject(Action action, int status, std::string_view reason = {}) {
    try {
        action();
    } catch (const ir::Error& error) {
        if (error.status == status && (reason.empty() || error.reason == reason)) return;
        throw;
    }
    throw std::runtime_error("expected rejection");
}

class Images {
public:
    Images(const metadata::Image& owner, const metadata::Image& client) : store(owner), guest(client) {}

    typed::Plan compile(const char* name) {
        const metadata::Method* entry = nullptr;
        require(!metadata::resolve_method(guest, "Guest", name, "i32(i32)", entry), "missing test method");
        return index.compile(guest, *entry, {&store, &guest});
    }

    int32_t invoke(const typed::Plan& plan, int32_t input, uint32_t depth = 64) {
        const typed::StaticImages images{plan.dependencies.get(), {{&store, &defining}}};
        return typed::execute_with_images(plan, &input, 1, 100000, depth, caller, images);
    }

    void unchanged() const {
        require(defining.initializers.empty() && defining.failures.empty() && defining.integers.empty() &&
                defining.closed_keys.empty() && !defining.heap && caller.initializers.empty() &&
                caller.failures.empty(), "early rejection changed the defining image");
    }

    typed::StaticState caller, defining;
private:
    const metadata::Image& store;
    const metadata::Image& guest;
    typed::ModuleIndex index;
};

void success(const metadata::Image& store, const metadata::Image& client) {
    Images images(store, client);
    require(images.invoke(images.compile("Plain"), 4) == 5, "plain entry failed");
    images.unchanged();
    for (const char* name : {"Direct", "Passive"}) {
        reject([&] { images.invoke(images.compile(name), 3); }, 5);
        images.unchanged();
    }
    const auto plan = images.compile("View");
    require(!plan.closed_owners.empty(), "missing imported owner");
    auto stale = plan;
    stale.closed_owners.begin()->second.generation = nullptr;
    reject([&] { images.invoke(stale, 3); }, 3, "stale imported static owner");
    images.unchanged();
    auto unbound = plan;
    unbound.dependencies = std::make_shared<ManagedCalls>(std::vector<const metadata::Image*>{&store, &client});
    for (auto& item : unbound.closed_owners) {
        if (item.second.defining_image) item.second.generation = unbound.dependencies.get();
    }
    reject([&] { images.invoke(unbound, 3); }, 3, "unbound static module registry");
    images.unchanged();
    reject([&] { images.invoke(plan, 3, 1); }, 7, "call depth limit");
    require(images.defining.initializers.empty() && images.defining.integers.empty(),
            "depth refusal ran the module initializer");
    const int32_t first = images.invoke(plan, 3);
    require(images.defining.initializers.at(module) == Phase::Complete &&
            images.defining.initializers.size() == 2 && images.caller.initializers.empty(),
            "wrong module guard or duplicate nested .cctor");
    require(images.invoke(plan, 3) == first + 3, "module initialization retried");
    std::weak_ptr<typed::ImageHeap> previous = images.defining.heap;
    images.defining = {};
    require(previous.expired() && images.invoke(plan, 3) == first,
            "recreated defining state retained an old heap or guard");
}

void failure(const metadata::Image& store, const metadata::Image& client) {
    Images images(store, client);
    const auto fail = [&](const char* name) {
        reject([&] { images.invoke(images.compile(name), 5); }, 6, "System.TypeInitializationException");
    };
    fail("Read");
    require(images.defining.initializers.at(module) == Phase::Failed &&
            images.defining.initializers.size() == 2 && images.defining.failures.size() == 1 &&
            images.defining.failures.count(module) && images.caller.failures.empty(), "incorrect failure scope");
    const auto guards = images.defining.initializers;
    const auto faults = images.defining.failures;
    const auto values = images.defining.integers;
    for (const char* name : {"Set", "Next", "Increment", "View", "Read"}) fail(name);
    require(guards == images.defining.initializers && faults == images.defining.failures &&
            values == images.defining.integers && images.caller.failures.empty(),
            "cached failure retried, marked an unrelated type, or leaked into caller");
    images.defining = {};
    fail("Early");
    require(images.defining.failures.at(module) != faults.at(module), "stale failure in fresh image");
}

void denied(const metadata::Image& store, const metadata::Image& client) {
    Images images(store, client);
    reject([&] { images.invoke(images.compile("Read"), 0); },
           5, "imported initializer needs persistent reference storage");
    images.unchanged();
}
}

int main(int argc, char** argv) try {
    if (argc != 5) return 2;
    const auto client = load(argv[1]);
    success(load(argv[2]), client);
    failure(load(argv[3]), client);
    denied(load(argv[4]), client);
    std::cout << "ExternalModule passive=2 generation=2 depth=1 rebuilt=2 cached=5 denied=1\n";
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
