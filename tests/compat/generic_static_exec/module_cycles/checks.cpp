#include "metadata/image.h"
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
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
void reject(Action action, int status, std::string_view reason) {
    try {
        action();
    } catch (const ir::Error& error) {
        if (error.status == status && error.reason == reason) return;
        throw;
    }
    throw std::runtime_error("expected rejection");
}

class Cycle {
public:
    Cycle(const metadata::Image& client, const metadata::Image& a, const metadata::Image& b)
        : guest(client), left(a), right(b) {}

    typed::Plan compile(const char* name) {
        const metadata::Method* method = nullptr;
        require(!metadata::resolve_method(guest, "Guest", name, "i32(i32)", method), "missing test method");
        return index.compile(guest, *method, {&left, &right, &guest});
    }

    typed::StaticImages storage(const typed::Plan& plan) {
        return {plan.dependencies.get(), {{&left, &a}, {&right, &b}}};
    }

    void run(const typed::Plan& plan, const typed::StaticImages& images,
             uint64_t budget = 100000, uint32_t depth = 64) {
        const int32_t input = 0;
        (void)typed::execute_with_images(plan, &input, 1, budget, depth, caller, images);
    }

    void unchanged(bool check_heap = true) const {
        for (const auto* state : {&caller, &a, &b}) {
            require(state->initializers.empty() && state->failures.empty() && state->integers.empty() &&
                    state->wide_bits.empty() && state->closed_keys.empty() && (!check_heap || !state->heap),
                    "rejected preflight ran managed code or published static storage");
        }
    }

    typed::StaticState caller, a, b;
private:
    const metadata::Image& guest;
    const metadata::Image& left;
    const metadata::Image& right;
    typed::ModuleIndex index;
};

void guards(const metadata::Image& guest, const metadata::Image& left, const metadata::Image& right) {
    Cycle cycle(guest, left, right);
    const auto plan = cycle.compile("ReadLeft");
    auto registry = cycle.storage(plan);
    registry.generation = nullptr;
    reject([&] { cycle.run(plan, registry); }, 3, "stale imported static owner");
    registry = cycle.storage(plan);
    registry.states.erase(&right);
    reject([&] { cycle.run(plan, registry); }, 3, "unbound imported static storage");
    registry.states[&right] = &cycle.caller;
    reject([&] { cycle.run(plan, registry); }, 3, "unbound imported static storage");
    cycle.unchanged();

    const auto init = plan.dependencies->static_module_initializer(left);
    const typed::ClosedOwner owner{{module}, init, false, &left, plan.dependencies.get()};
    const auto body = typed::compile_imported_initializer(plan, owner);
    unsigned helpers = 0;
    for (const auto& item : body.calls) {
        if (item.second.builtin != typed::Builtin::ModuleStatic) continue;
        auto forged = item.second;
        ++forged.id;
        reject([&] { typed::compile_module_static(body, forged); }, 3, "invalid bootstrap call target");
        forged = item.second;
        forged.signature.parameters.clear();
        reject([&] { typed::compile_module_static(body, forged); }, 3, "invalid bootstrap call target");
        ++helpers;
    }
    require(helpers == 1, "missing peer method");
    registry = cycle.storage(plan);
    reject([&] { cycle.run(plan, registry, 0); }, 7, "typed instruction budget");
    reject([&] { cycle.run(plan, registry, 100000, 1); }, 7, "call depth limit");
    cycle.unchanged(false);
    cycle.run(plan, registry);
    require(cycle.a.initializers.at(module) == Phase::Complete && cycle.b.initializers.at(module) == Phase::Complete &&
            cycle.a.initializers.size() == 1 && cycle.b.initializers.size() == 1 && cycle.caller.initializers.empty(),
            "wrong module guards");
    const auto a = cycle.a.integers;
    const auto b = cycle.b.integers;
    cycle.run(cycle.compile("ReadRight"), registry);
    require(a == cycle.a.integers && b == cycle.b.integers, "initializers ran twice");
}

void faults(const metadata::Image& guest, const metadata::Image& left, const metadata::Image& right,
            bool call_fault) {
    for (const bool start_left : {true, false}) {
        Cycle cycle(guest, left, right);
        const auto plan = cycle.compile(start_left ? "ReadLeft" : "ReadRight");
        const auto registry = cycle.storage(plan);
        const auto invoke = [&] { cycle.run(plan, registry); };
        reject(invoke, 6, "System.TypeInitializationException");
        const auto a_faults = cycle.a.failures;
        const auto b_faults = cycle.b.failures;
        const auto a_values = cycle.a.integers;
        const auto b_values = cycle.b.integers;
        require(cycle.a.initializers.at(module) == (start_left || call_fault ? Phase::Failed : Phase::Complete) &&
                cycle.b.initializers.at(module) == (!start_left || !call_fault ? Phase::Failed : Phase::Complete) &&
                a_faults.count(module) == (start_left || call_fault ? 1u : 0u) &&
                b_faults.count(module) == (!start_left || !call_fault ? 1u : 0u) && cycle.caller.failures.empty(),
                "initialization fault cached on the wrong image");
        reject(invoke, 6, "System.TypeInitializationException");
        require(a_faults == cycle.a.failures && b_faults == cycle.b.failures &&
                a_values == cycle.a.integers && b_values == cycle.b.integers,
                "retry replaced the cached failure or re-executed managed code");
    }
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc != 7) return 2;
    const auto guest = load(argv[1]);
    const auto left = load(argv[2]);
    guards(guest, left, load(argv[3]));
    faults(guest, left, load(argv[4]), false);
    faults(guest, left, load(argv[5]), true);
    const auto denied = load(argv[6]);
    Cycle cycle(guest, left, denied);
    const auto plan = cycle.compile("ReadLeft");
    reject([&] { cycle.run(plan, cycle.storage(plan)); }, 5, "unsupported bootstrap helper body");
    cycle.unchanged();
    std::cout << "ModuleCycle guards=2 faults=4 stale=1 alias=1 missing=1 forged=2 denied=1 limits=2\n";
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
