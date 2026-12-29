#include "metadata/image.h"
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"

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

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

metadata::Image load(const char* path) {
    std::ifstream file(path, std::ios::binary);
    require(file.good(), "missing module chain image");
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return metadata::parse_image(bytes.data(), bytes.size());
}

template<class F>
void reject(F action, int status, std::string_view reason, const metadata::Image* owner = nullptr) {
    try {
        action();
    } catch (const ir::Error& error) {
        if (error.status == status && error.reason == reason && (!owner || error.image == owner)) return;
        throw;
    }
    throw std::runtime_error("missing module chain rejection");
}

struct States {
    typed::StaticState caller, a, b, c;

    void untouched() const {
        for (const auto* state : {&caller, &a, &b, &c})
            require(state->initializers.empty() && state->integers.empty() && state->failures.empty() &&
                    state->closed_keys.empty() && state->wide_bits.empty() && !state->heap,
                    "invalid graph ran user code or installed storage");
    }
};

struct Graph {
    const metadata::Image& guest;
    const metadata::Image& a;
    const metadata::Image& b;
    const metadata::Image& c;
    typed::ModuleIndex index;

    typed::Plan compile(const char* name) {
        const metadata::Method* entry = nullptr;
        require(!metadata::resolve_method(guest, "Chain", name, "i32(i32)", entry), "missing chain entry");
        return index.compile(guest, *entry, {&guest, &a, &b, &c});
    }

    typed::StaticImages storage(const typed::Plan& plan, States& state) const {
        return {plan.dependencies.get(), {{&a, &state.a}, {&b, &state.b}, {&c, &state.c}}};
    }
};

int32_t execute(const typed::Plan& plan, States& state, const typed::StaticImages& scope,
                uint32_t depth = 64, uint64_t budget = 100000) {
    const int32_t input = 0;
    return typed::execute_with_images(plan, &input, 1, budget, depth, state.caller, scope);
}

typed::Call peer(const typed::Plan& plan) {
    const typed::Call* edge = nullptr;
    for (const auto& item : plan.calls) {
        if (item.second.builtin != typed::Builtin::ModuleStatic) continue;
        require(!edge, "unexpected second peer call");
        edge = &item.second;
    }
    require(edge != nullptr, "missing transitive peer");
    return *edge;
}

void validate(Graph& graph) {
    const auto plan = graph.compile("ReadA");
    States state;
    auto scope = graph.storage(plan, state);
    scope.states.erase(&graph.c);
    reject([&] { execute(plan, state, scope); }, 3, "unbound imported static storage");
    scope.states[&graph.c] = &state.a;
    reject([&] { execute(plan, state, scope); }, 3, "unbound imported static storage");
    state.untouched();

    const auto init = plan.dependencies->static_module_initializer(graph.a);
    const typed::ClosedOwner request{{module}, init, false, &graph.a, plan.dependencies.get()};
    const auto first = typed::compile_imported_initializer(plan, request);
    const auto route = typed::compile_module_static(first, peer(first));
    auto call = peer(route);
    const auto actual = call.id;
    for (const auto& method : graph.c.methods) {
        if (method.type == "Third.State" && method.name == "Sample" && method.token != actual)
            call.id = method.token;
    }
    require(call.id != actual, "missing overload control");
    reject([&] { typed::compile_module_static(route, call); }, 3, "invalid bootstrap call target");
    call = peer(route);
    call.signature.parameters.at(0) = typed::Type{typed::Kind::I64};
    reject([&] { typed::compile_module_static(route, call); }, 3, "invalid bootstrap call target");
}

void limits(Graph& graph) {
    const auto plan = graph.compile("ReadA");
    const auto minimum = [&](bool depth) {
        const auto attempt = [&](uint32_t limit) {
            States state;
            const auto scope = graph.storage(plan, state);
            try {
                require(execute(plan, state, scope, depth ? limit : 64, depth ? 100000 : limit) == 4236101,
                        "unexpected cold result");
                return true;
            } catch (const ir::Error& error) {
                if (error.status != 7) throw;
                return false;
            }
        };
        uint32_t low = 0, high = depth ? 64 : 4096;
        require(attempt(high), "insufficient test bound");
        while (high - low > 1) {
            const auto middle = (low + high) / 2;
            if (attempt(middle)) high = middle;
            else low = middle;
        }
        return high;
    };
    const auto depth = minimum(true);
    const auto steps = minimum(false);
    States state;
    const auto scope = graph.storage(plan, state);
    reject([&] { execute(plan, state, scope, depth - 1); }, 7, "call depth limit");
    require(state.a.initializers.empty() && state.c.initializers.empty() && state.a.failures.empty() &&
            state.c.failures.empty() && state.b.initializers.at(module) == Phase::Complete,
            "depth interruption poisoned a guard or reset the completed peer");
    execute(plan, state, scope);
    const auto second = graph.compile("ReadB");
    require(state.a.initializers.at(module) == Phase::Complete && state.c.initializers.at(module) == Phase::Complete &&
            (execute(second, state, scope) / 100) % 10 == 1, "retry reran a completed peer");
    States interrupted;
    const auto cold = graph.storage(plan, interrupted);
    reject([&] { execute(plan, interrupted, cold, depth, steps - 1); }, 7, "typed instruction budget");
    require(execute(plan, interrupted, cold, depth, steps) == 4236101, "budget retry could not reuse guards");
    std::cout << "Depth " << depth << ", instructions " << steps << '\n';
}

void faults(Graph& graph, bool in_module) {
    const auto read = graph.compile("ReadA");
    States state;
    const auto scope = graph.storage(read, state);
    const auto expected = in_module ? -2 : -1;
    require(execute(read, state, scope) == expected, "missing cached cause");
    require(state.a.initializers.at(module) == Phase::Failed &&
            state.b.initializers.at(module) == Phase::Complete &&
            state.c.initializers.at(module) == (in_module ? Phase::Failed : Phase::Complete) &&
            state.b.failures.empty() && state.c.failures.count(module) == (in_module ? 1u : 0u),
            "fault cached in wrong module");
    const auto a = state.a.failures;
    const auto c = state.c.failures;
    const auto before = state.b.integers;
    require(execute(read, state, scope) == expected && state.a.failures == a && state.c.failures == c &&
            state.b.integers == before, "repeated call replaced the failure or ran its helper again");
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc != 8) return 2;
    const auto guest = load(argv[1]);
    const auto first = load(argv[2]);
    const auto second = load(argv[3]);
    const auto third = load(argv[4]);
    Graph graph{guest, first, second, third, {}};
    validate(graph);
    limits(graph);
    for (int i = 5; i <= 6; ++i) {
        const auto bad = load(argv[i]);
        Graph fault{guest, first, second, bad, {}};
        faults(fault, i == 5);
    }
    const auto denied = load(argv[7]);
    Graph unsafe{guest, first, second, denied, {}};
    States state;
    const auto read = unsafe.compile("ReadA");
    const auto scope = unsafe.storage(read, state);
    reject([&] { execute(read, state, scope); }, 5, "unsupported bootstrap helper body", &denied);
    state.untouched();
    std::cout << "Module chain guards, signatures, limits and preflight OK\n";
    return 0;
} catch (const novaclr::ir::Error& error) {
    std::cerr << error.status << " IL " << error.il_offset << " " << error.reason << '\n';
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << error.status << " metadata " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
