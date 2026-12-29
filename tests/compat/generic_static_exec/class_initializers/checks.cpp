#include "metadata/image.h"
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"

#include <cstdint>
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

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

metadata::Image load(const char* file) {
    std::ifstream input(file, std::ios::binary);
    require(input.good(), "missing image");
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return metadata::parse_image(bytes.data(), bytes.size());
}

template<class Action>
void reject(Action action, int status, std::string_view reason) {
    try {
        action();
    } catch (const ir::Error& error) {
        if (error.status == status && error.reason == reason) return;
        throw;
    }
    throw std::runtime_error("missing initializer rejection");
}

void checks(const metadata::Image& store, const metadata::Image& guest) {
    typed::ModuleIndex clients, stores;
    typed::StaticState caller, defining;
    const auto invoke = [&](bool client, const char* name, int32_t input = 0) {
        const metadata::Method* entry = nullptr;
        const auto& image = client ? guest : store;
        require(!metadata::resolve_method(image, client ? "Guest" : "Shared.Home", name, "i32(i32)", entry),
                "missing entry method");
        auto plan = (client ? clients : stores).compile(image, *entry, {&store, &guest});
        const typed::StaticImages images{plan.dependencies.get(), {{&store, &defining}, {&guest, &caller}}};
        return typed::execute_with_images(plan, &input, 1, 100000, 64, client ? caller : defining, images);
    };
    // Nested initialization must not let a collection observe the suspended caller.
    reject([&] { invoke(true, "Reject", 17); }, 5, "imported initializer needs persistent reference storage");
    for (const auto* state : {&caller, &defining}) {
        require(state->initializers.empty() && state->integers.empty() && state->failures.empty() &&
                state->closed_keys.empty() && !state->heap, "preflight ran an initializer or changed a slot");
    }

    using Phase = typed::StaticState::Phase;
    constexpr uint32_t module = 0x02000001u;
    invoke(false, "Arm", 1);
    const auto failed = [&] { invoke(true, "Read"); };
    reject(failed, 6, "System.TypeInitializationException");
    require(caller.initializers.at(module) == Phase::Failed && caller.failures.size() == 1 &&
            defining.failures.size() == 1 && !defining.failures.count(module), "failure stored in the wrong image");
    const auto outer = caller.failures;
    const auto inner = defining.failures;
    const auto counter = invoke(false, "Count");
    invoke(false, "Arm", 0);
    reject([&] { invoke(true, "Other"); }, 6, "System.TypeInitializationException");
    require(caller.failures == outer && defining.failures == inner &&
            invoke(false, "Count") == counter, "module failure or defining .cctor retried");

    std::weak_ptr<typed::ImageHeap> old_caller = caller.heap, old_owner = defining.heap;
    caller = {};
    defining = {};
    require(old_caller.expired() && old_owner.expired(), "image heap retained by projected alias");
    const auto first = invoke(true, "Read");
    require(invoke(true, "Read") == first && caller.initializers.at(module) == Phase::Complete &&
            caller.failures.empty() && defining.failures.empty(), "module failure leaked into fresh image");
    invoke(true, "Nested", 3);
    require(caller.failures.empty() && defining.failures.size() == 2, "incomplete nested failure cache");
    const auto saved = defining.failures;
    invoke(true, "Configure", 4);
    invoke(true, "Safe");
    reject([&] { invoke(true, "Uncaught"); }, 6, "System.TypeInitializationException");
    require(defining.failures == saved && caller.failures.empty(), "closed failures were replaced or aliased");
}
}

int main(int argc, char** argv) try {
    if (argc != 3) return 2;
    const auto store = load(argv[1]), guest = load(argv[2]);
    checks(store, guest);
    std::cout << "ClassInitializers preflight=1 module=1 rebuilt=1 nested=2 isolated=1\n";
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
