// Exercise the real mutually recursive .cctor bodies from Statics.dll while
// preloading the per-image cause budget. The public host has no budget setter.
#include "metadata/image.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/generic.h"
#include "vm/typed/plan.h"

#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using vm::typed::StaticState;

void check(bool value) {
    if (!value) throw std::runtime_error("initializer retry or accounting mismatch");
}

vm::typed::Plan entry(const metadata::Image& image, const char* name,
                      const char* owner = "Cycle") {
    const metadata::Method* method = nullptr;
    check(metadata::resolve_method(image, owner, name, "i32(i32)", method) == 0);
    return vm::typed::compile(image, *method);
}

void exercise(const vm::typed::Plan& cause, const vm::typed::Plan& order, size_t nodes, size_t text) {
    StaticState state;
    state.failure_nodes = nodes;
    state.failure_text = text;
    int32_t select = 0;
    for (unsigned call = 0; call < 3; ++call) {
        bool refused = false;
        try {
            vm::typed::execute(cause, &select, 1, 100000, 64, &state);
        } catch (const ir::Error& error) {
            if (error.status != 7 || std::string_view(error.reason) != "initializer exception cache limit")
                throw;
            refused = true;
        }
        check(refused);
        // Outer writes digit 3 before entering Inner, which writes digit 4.
        check(vm::typed::execute(order, &select, 1, 100000, 64, &state) == 34);
        check(state.failures.size() == 2 && state.failure_nodes == nodes && state.failure_text == text);
    }
}
// The root plus four aggregate slots and the singleton's one slot count
// six, even though two edges reuse an exception already in the graph.
void graph_limits(const vm::typed::Plan& group, const vm::typed::Plan& count,
                  size_t available_nodes, size_t available_text, bool should_fit) {
    StaticState state;
    const auto nodes = state.failure_nodes = 65536 - available_nodes;
    const auto text = state.failure_text = 1048576 - available_text;
    int32_t select = 0;
    for (unsigned call = 0; call < 3; ++call) {
        bool refused = false;
        try {
            check(vm::typed::execute(group, &select, 1, 100000, 64, &state) == 41);
        } catch (const ir::Error& error) {
            if (error.status != 7 || std::string_view(error.reason) != "initializer exception cache limit")
                throw;
            refused = true;
        }
        check(refused != should_fit);
        check(vm::typed::execute(count, &select, 1, 100000, 64, &state) == 1);
        check(state.failures.size() == 1);
        check(state.failure_nodes == (should_fit ? 65536 : nodes));
        check(state.failure_text == (should_fit ? 1048576 : text));
    }
}

// Two failed owners cache two and three chained causes respectively.
// Three original Data entries plus one on each wrapper bring the cost to ten.
void mutable_limits(const vm::typed::Plan& edit, const vm::typed::Plan& count,
                    const vm::typed::Plan& pressure) {
    const auto invoke = [](const vm::typed::Plan& plan, StaticState& state, int32_t arg) {
        return vm::typed::execute(plan, &arg, 1, 100000, 64, &state);
    };
    StaticState exact;
    exact.failure_nodes = 65536 - 10;
    check(invoke(edit, exact, 1) == 100 && exact.failure_nodes == 65536);
    const auto full = exact.failure_text;
    check(invoke(edit, exact, 3) == 101 && exact.failure_nodes == 65536 && exact.failure_text == full);
    check(invoke(edit, exact, 4) == 101 && invoke(edit, exact, 5) == 101);
    // Remove tags and aliases, clear both wrappers, and release three
    // UTF-16 code units from HelpLink. Keep the two surviving entries.
    check(exact.failure_nodes == 65536 - 3 && exact.failure_text + 19 == full);
    check(invoke(count, exact, 0) == 2);

    const auto refuse = [&](const vm::typed::Plan& plan, StaticState& state) {
        try {
            invoke(plan, state, 1);
        } catch (const ir::Error& error) {
            if (error.status != 7 || std::string_view(error.reason) != "initializer exception cache limit")
                throw;
            return;
        }
        throw std::runtime_error("expected initializer metadata budget rejection");
    };
    // A failed mutation must leave prior completed writes visible without
    // publishing the failing outer wrapper's "ready"/"yes" pair.
    for (bool nodes : {false, true}) {
        StaticState state;
        state.failure_nodes = nodes ? 65536 - 9 : 0;
        state.failure_text = nodes ? 0 : 1048576 - (full - 1);
        const auto initial_text = state.failure_text;
        refuse(edit, state);
        check(invoke(edit, state, 2) == -4 && invoke(count, state, 0) == 2);
        check(state.failure_nodes == (nodes ? 65536u : 9u));
        check(state.failure_text == initial_text + full - 8);
    }
    // Even an enclosing initializer that fails during a later mutation
    // must not repeat the writes that preceded the refusal.
    StaticState active;
    active.failure_nodes = 65536 - 9;
    for (unsigned i = 0; i < 3; ++i) {
        refuse(pressure, active);
        if (invoke(count, active, 0) != 3 || active.failures.size() != 3)
            throw std::runtime_error("mutation failure not cached in enclosing initializer");
    }
    // Rejection during the initial graph copy publishes neither data nor
    // charges. Both enclosing initializers must refuse without retries.
    StaticState rejected;
    rejected.failure_nodes = 65536 - 4;
    for (unsigned i = 0; i < 3; ++i) {
        refuse(edit, rejected);
        check(invoke(count, rejected, 0) == 2 && rejected.failures.size() == 2);
        check(rejected.failure_nodes == 65536 - 4 && rejected.failure_text == 0);
    }
}
// The branch, its InnerException and one additional cause reached only
// through Data cost three nodes. Six entries and seven exception links
// bring capture to sixteen. Two wrapper links and a scalar add five more.
void link_limits(const metadata::Image& image) {
    const auto record = entry(image, "Record", "Journal");
    const auto count = entry(image, "Count", "Journal");
    const auto connect = entry(image, "Connect", "Journal");
    const auto disconnect = entry(image, "Disconnect", "Journal");
    const auto follow = entry(image, "Follow", "Journal");
    const auto attach = entry(image, "Attach", "Journal");
    const auto invoke = [](const vm::typed::Plan& plan, StaticState& state, int32_t arg) {
        return vm::typed::execute(plan, &arg, 1, 100000, 64, &state);
    };
    const auto refuse = [&](const vm::typed::Plan& plan, StaticState& state) {
        try {
            invoke(plan, state, 1);
        } catch (const ir::Error& error) {
            if (error.status != 7 || std::string_view(error.reason) != "initializer exception cache limit")
                throw;
            return;
        }
        throw std::runtime_error("expected exception link budget refusal");
    };
    StaticState exact;
    exact.failure_nodes = 65536 - 46;
    check(invoke(record, exact, 1) == 31 && invoke(record, exact, -1) == 29);
    check(exact.failure_nodes == 65536 - 4);
    const auto text = exact.failure_text;
    for (unsigned i = 0; i < 3; ++i) {
        check(invoke(connect, exact, 0) == 7 && exact.failure_nodes == 65536);
        check(exact.failure_text > text);
        check(invoke(follow, exact, 1) == 49 && invoke(follow, exact, -1) == 51);
        check(invoke(disconnect, exact, 1) == 1 && exact.failure_nodes == 65536 - 2);
        check(invoke(follow, exact, 1) == 0 && invoke(follow, exact, -1) == -1);
        check(invoke(disconnect, exact, -1) == 1 && exact.failure_nodes == 65536 - 4);
        check(exact.failure_text == text && invoke(count, exact, 0) == 2);
    }
    StaticState capture;
    capture.failure_nodes = 65536 - 15;
    for (unsigned i = 0; i < 3; ++i) {
        refuse(record, capture);
        check(capture.failure_nodes == 65536 - 15 && capture.failure_text == 0);
        check(invoke(count, capture, 0) == 1 && capture.failures.size() == 1);
    }
    StaticState mutation;
    mutation.failure_nodes = 65536 - 43;
    check(invoke(record, mutation, 1) == 31 && invoke(record, mutation, -1) == 29);
    refuse(connect, mutation);
    check(mutation.failure_nodes == 65536 - 1 && mutation.failure_text == text);
    check(invoke(follow, mutation, 1) == 0 && invoke(follow, mutation, -1) == 0);

    // The last two wrapper links own five slots. Losing both links must
    // also reclaim the disconnected cycle and all eight slots in that graph.
    StaticState late;
    late.failure_nodes = 65536 - 34;
    check(invoke(record, late, 1) == 31 && invoke(attach, late, 1) == 17);
    check(late.failure_nodes == 65536 && invoke(attach, late, 2) == 17);
    check(invoke(attach, late, 3) == 1 && invoke(attach, late, 2) == 0);
    if (late.failure_nodes != 65536 - 13 || late.failures.size() != 1)
        throw std::runtime_error("unreachable exception graph still charged");
    const auto initial_text = late.failure_text;
    for (unsigned i = 0; i < 16; ++i) {
        check(invoke(attach, late, 1) == 17 && late.failure_nodes == 65536);
        check(invoke(attach, late, 3) == 1 && late.failure_nodes == 65536 - 13);
        check(late.failure_text == initial_text);
    }
    StaticState tight;
    tight.failure_nodes = 65536 - 30;
    check(invoke(record, tight, 1) == 31);
    const auto before = tight.failure_text;
    for (unsigned i = 0; i < 3; ++i) {
        refuse(attach, tight);
        check(invoke(attach, tight, 2) == 0 && invoke(count, tight, 0) == 1);
        check(tight.failure_nodes == 65536 - 9 && tight.failure_text == before);
    }
}
// Dropping the original edge must preserve aliases, including a child that
// outlives its parent and a cause independently retained by another failure.
void link_lifetime(const metadata::Image& image) {
    const auto record = entry(image, "Record", "Journal");
    const auto lifetime = entry(image, "Lifetime", "Journal");
    const auto drain = entry(image, "Drain", "Journal");
    const auto drop = entry(image, "Drop", "Journal");
    const auto relay = entry(image, "Relay", "Journal");
    const auto survives = entry(image, "Survives", "Journal");
    StaticState state;
    const auto invoke = [&](const vm::typed::Plan& plan, int32_t arg) {
        return vm::typed::execute(plan, &arg, 1, 100000, 64, &state);
    };
    check(invoke(record, 1) == 31 && state.failure_nodes == 21);
    const auto text = state.failure_text;
    for (int32_t i = 0; i < 4; ++i) {
        check(invoke(lifetime, 1) == 1 && state.failure_nodes == 31);
        check(invoke(lifetime, 2) == 2 && state.failure_nodes == 30);
        check(invoke(lifetime, 3) == 3 && state.failure_nodes == 30);
        check(invoke(drain, 0) == 11 * i);
        check(invoke(lifetime, 4) == 4 && state.failure_nodes == 26);
        check(invoke(drain, 0) == 11 * i + 1);
        check(invoke(lifetime, 5) == 31 && state.failure_nodes == 21);
        check(invoke(drain, 0) == 11 * (i + 1) && state.failure_text == text);
    }
    // Reuse a freed slot while a child of the old graph remains live.
    // Removing the child precedes a divide failure, so the next execution
    // must finish the deferred sweep before its collection runs.
    const auto attach = entry(image, "Attach", "Journal");
    const auto divide = entry(image, "Divide", "Journal");
    check(invoke(lifetime, 1) == 1 && invoke(lifetime, 2) == 2);
    check(invoke(lifetime, 3) == 3 && invoke(lifetime, 4) == 4);
    check(invoke(attach, 1) == 17 && invoke(attach, 2) == 17 && invoke(attach, 3) == 2);
    check(state.failure_nodes == 26);
    try {
        invoke(divide, 0);
        throw std::runtime_error("missing divide failure after removing leaf");
    } catch (const ir::Error& error) {
        if (error.status != 6 || std::string_view(error.reason) != "System.DivideByZeroException")
            throw;
    }
    check(invoke(drain, 0) == 55 && state.failure_nodes == 21 && state.failure_text == text);
    const auto fork = entry(image, "Fork", "Journal");
    check(invoke(fork, 1) == 1 && state.failure_nodes == 32);
    if (invoke(fork, 2) != 2 || state.failure_nodes != 28)
        throw std::runtime_error("duplicate child edge retained after parent deletion");
    check(invoke(fork, 3) == 3 && state.failure_nodes == 22);
    check(invoke(fork, 4) == 1 && state.failure_nodes == 21 && state.failure_text == text);
    check(invoke(record, -1) == 29 && state.failure_nodes == 42);
    check(invoke(relay, 1) == 11 && state.failure_nodes == 43);
    check(invoke(drop, 1) == 1 && state.failure_nodes == 39);
    check(invoke(drop, -1) == -1 && state.failure_nodes == 28);
    check(invoke(drain, 0) == 155 && invoke(survives, 0) == 1000);
}

void reject_handle(const vm::typed::Module& module, const vm::typed::Plan& plan,
                   const vm::typed::Function& function, const vm::typed::Instruction* source = nullptr) {
    try {
        vm::typed::verify(module, plan, function);
    } catch (const ir::Error& error) {
        if (error.status != 3) throw;
        if (source && (error.token != function.method->token || error.il_offset != source->il ||
                       std::string_view(error.reason) != "invalid initializer operand")) throw;
        return;
    }
    throw std::runtime_error("accepted wrong closed handle");
}

void handle_bindings(const metadata::Image& image) {
    const vm::typed::Module module(image);
    auto plan = entry(image, "Schedule", "Startup");
    // The two specializations use a single TypeSpec with both !0 and !!0.
    // A different closed owner must be rejected even for the same TypeDef.
    uint32_t first = 0;
    uint32_t token = 0;
    unsigned count = 0;
    for (auto& method : plan.methods) {
        auto& function = method.second;
        for (auto& ins : function.code) {
            if (ins.op != 0xd0 || !ins.target) continue;
            ++count;
            vm::typed::verify(module, plan, function);
            if (!first) {
                first = ins.target;
                token = ins.operand;
                continue;
            }
            const auto reject = [&] { reject_handle(module, plan, function); };
            const auto handle = ins.target;
            check(handle != first && token == ins.operand);
            ins.target = first;
            reject();
            ins.target = 0;
            reject();
            ins.target = handle;
            ins.operand = 0x1b000000u;
            reject();
            ins.operand = token;
            auto& binding = plan.types.at(handle);
            const auto instance = binding.token;
            binding.token = plan.types.at(first).token;
            reject();
            binding.token = instance;
            auto& closed = plan.closed_owners.at(instance);
            check(closed.before_field_init && closed.identity.size() == 3 && closed.initializer);
            closed.before_field_init = false;
            reject();
            closed.before_field_init = true;
            closed.identity[1] ^= 1;
            reject();
            closed.identity[1] ^= 1;
            const auto init = closed.initializer;
            closed.initializer = plan.closed_owners.at(plan.types.at(first).token).initializer;
            reject();
            closed.initializer = 0;
            reject();
            closed.initializer = init;
            vm::typed::verify(module, plan, function);
        }
    }
    check(count == 2);

    // Reflection alone must not introduce an executable edge to a .cctor.
    const auto inspect = entry(image, "Inspect", "Begin");
    check(inspect.closed_owners.size() == 2);
    for (const auto& item : inspect.closed_owners) {
        const auto type = static_cast<uint32_t>(item.second.identity.front());
        check(module.classes.at(type).initializer && !item.second.initializer);
    }

    // Two array ranks project the same generic element. Changing the rank
    // in a prepared instruction must not pass just because the owner matches.
    auto arrays = entry(image, "Indirect", "Begin");
    check(arrays.closed_owners.size() == 1 && arrays.closed_owners.begin()->second.initializer);
    auto& method = arrays.methods.at(arrays.entry);
    unsigned ranks = 0;
    for (auto& ins : method.code) {
        if (ins.op != 0xd0 || !ins.target) continue;
        ++ranks;
        ins.target ^= 0x03000000u;
        reject_handle(module, arrays, method);
        ins.target ^= 0x03000000u;
    }
    check(ranks == 2);
    vm::typed::verify(module, arrays, method);
}

void generic_limits(const metadata::Image& image) {
    const auto recover = entry(image, "Recover", "Startup");
    const auto count = entry(image, "ReadStarts", "Startup");
    StaticState state;
    state.failure_nodes = 65536;
    for (int32_t input : {0, 4, 8}) {
        try {
            vm::typed::execute(recover, &input, 1, 100000, 64, &state);
            throw std::runtime_error("missing closed initializer budget refusal");
        } catch (const ir::Error& error) {
            if (error.status != 7 || std::string_view(error.reason) != "initializer exception cache limit")
                throw;
        }
        check(state.failures.size() == 1 && state.failure_nodes == 65536 && state.failure_text == 0);
        check(vm::typed::execute(count, &input, 1, 100000, 64, &state) == 1);
    }
}

// Leave just enough space for the inner failure. Rejection of the outer
// wrapper must not roll back an already published payload or retry its IL.
void wrapped_limits(const metadata::Image& image) {
    const auto inspect = entry(image, "Inspect", "WrappedState");
    const auto recover = entry(image, "Recover", "WrappedState");
    const auto count = entry(image, "Count", "WrappedState");
    const auto probe = entry(image, "Probe", "WrappedState");
    check(inspect.reference_statics && recover.reference_statics && probe.reference_statics);
    StaticState state;
    state.failure_nodes = 65535;
    size_t text = 0;
    for (int32_t input : {37, 18, 9}) {
        try {
            vm::typed::execute(inspect, &input, 1, 100000, 64, &state);
            throw std::runtime_error("outer wrapper exceeded its budget");
        } catch (const ir::Error& error) {
            if (error.status != 7 || std::string_view(error.reason) != "initializer exception cache limit")
                throw;
        }
        if (!text) text = state.failure_text;
        check(text && text == state.failure_text && state.failure_nodes == 65536 && state.failures.size() == 2);
        check(vm::typed::execute(probe, &input, 1, 100000, 64, &state) == 37);
        check(vm::typed::execute(count, &input, 1, 100000, 64, &state) == 11110);
    }
}

// The aggregate holds two wrappers and a shared leaf. Each wrapper owns
// an additional reference to the same leaf. Its Data holds one back link.
void wrapped_edges(const metadata::Image& image) {
    const auto graph = entry(image, "Graph", "ChainState");
    const auto late = entry(image, "Late", "ChainState");
    for (size_t available : {size_t{7}, size_t{8}}) {
        StaticState state;
        const auto nodes = state.failure_nodes = 65536 - available;
        int32_t input = 0;
        for (unsigned i = 0; i < 3; ++i) {
            bool refused = false;
            try { check(vm::typed::execute(graph, &input, 1, 100000, 64, &state) == 7); }
            catch (const ir::Error& error) {
                if (error.status != 7 || std::string_view(error.reason) != "initializer exception cache limit")
                    throw;
                refused = true;
            }
            check(refused == (available == 7));
            check(state.failures.size() == 1 && state.failure_nodes == (refused ? nodes : 65536));
        }
    }
    StaticState state;
    const auto invoke = [&](int32_t input) {
        return vm::typed::execute(late, &input, 1, 100000, 64, &state);
    };
    check(invoke(0) == 0 && state.failure_nodes == 8);
    const auto text = state.failure_text;
    for (unsigned i = 0; i < 8; ++i) {
        check(invoke(1) == 1);
        const auto full = state.failure_nodes;
        check(invoke(2) == 1 && state.failure_nodes < full);
        check(invoke(3) == 71);
        check(invoke(4) == 0 && state.failure_nodes == 8 && state.failure_text == text);
        check(invoke(0) == 0);
    }
}

// The same ldtoken operand is used by multiple specializations. Resolve
// !0 and !!0 independently and reject a valid TypeDef from the wrong one.
void scope_handles(const metadata::Image& image) {
    const vm::typed::Module module(image);
    auto plan = entry(image, "Read", "PulseState");
    for (std::string_view name : {"Start", "Force"}) {
        uint32_t token = 0, first = 0;
        unsigned count = 0;
        for (auto& method : plan.methods) {
            auto& function = method.second;
            if (function.method->name != name) continue;
            for (auto& ins : function.code) {
                if (ins.op != 0xd0) continue;
                ++count;
                check((ins.operand >> 24) == 0x1b && (ins.target >> 24) == 2);
                vm::typed::verify(module, plan, function);
                if (!first) {
                    first = ins.target;
                    token = ins.operand;
                    continue;
                }
                const auto owner = ins.target;
                check(owner != first && ins.operand == token);
                ins.target = first;
                reject_handle(module, plan, function);
                ins.target = 0;
                reject_handle(module, plan, function);
                ins.target = owner;
                auto& init = plan.methods.at(module.classes.at(owner).initializer);
                check(init.owner == owner && !init.owner_instance);
                init.owner = first;
                reject_handle(module, plan, function);
                init.owner = owner;
                vm::typed::verify(module, plan, function);
            }
        }
        check(count == 2);
    }

    auto nested = entry(image, "Explicit", "PulseNest");
    auto& method = nested.methods.at(nested.entry);
    uint32_t first = 0;
    unsigned count = 0;
    for (auto& ins : method.code) {
        if (ins.op != 0xd0) continue;
        ++count;
        if (!first) {
            first = ins.target;
            continue;
        }
        const auto current = ins.target;
        check(first != current);
        auto& owner = nested.closed_owners.at(nested.types.at(current).token);
        const auto& other = nested.closed_owners.at(nested.types.at(first).token);
        check(owner.identity.size() == 2 && owner.identity.front() == other.identity.front());
        check(owner.identity.back() != other.identity.back());
        const auto key = owner.identity.back();
        owner.identity.back() = other.identity.back();
        reject_handle(module, nested, method);
        owner.identity.back() = key;
        ins.target = first;
        reject_handle(module, nested, method);
        ins.target = current;
    }
    check(count == 2);
    vm::typed::verify(module, nested, method);

    const auto instance = nested.types.at(first).token;
    const auto init = nested.closed_owners.at(instance).initializer;
    const auto argument = nested.methods.at(init).declaring_arguments.at(0);
    const auto node = vm::typed::generic_argument_node(module, argument);
    check(vm::typed::generic_argument_type(module, node) == argument);
    const auto invalid = [&](metadata::TypeNode type) {
        try { vm::typed::generic_argument_type(module, type); }
        catch (const metadata::ParseError& error) {
            if (error.status == 3 || error.status == 5) return;
            throw;
        }
        throw std::runtime_error("accepted malformed nested generic argument");
    };
    auto malformed = node;
    malformed.children.front().kind = metadata::ElementType::ValueType;
    invalid(malformed);
    malformed = node;
    malformed.children.back().kind = metadata::ElementType::MethodVar;
    invalid(malformed);
    malformed = node;
    malformed.children.push_back(node.children.back());
    invalid(malformed);
    malformed = node;
    malformed.children.front().type_token = 0x02000000u;
    invalid(malformed);

    // Metadata-only uses must retain identity without scheduling executable
    // initializers for the supplied arguments or the constructed outer type.
    const auto inspect = entry(image, "Inspect", "ScopeCheck");
    for (const auto& item : inspect.methods) check(item.second.method->name != ".cctor");
    for (const auto& item : inspect.closed_owners) check(!item.second.initializer);
}

// Keep the validated rank when a type parameter supplies the element.
// The same TypeSpec token is shared between the two reversed specializations.
void scoped_arrays(const metadata::Image& image) {
    const vm::typed::Module module(image);
    auto plan = entry(image, "Touch", "ArrayCross");
    uint32_t elements[3]{}, operands[3]{};
    unsigned methods = 0;
    for (auto& item : plan.methods) {
        auto& method = item.second;
        if (method.method->name != "Touch" || method.method_arguments.empty()) continue;
        check(method.declaring_arguments.size() == 1 && method.method_arguments.size() == 1);
        unsigned ranks = 0;
        vm::typed::Instruction* arrays[3]{};
        for (auto& ins : method.code) {
            if (ins.op != 0xd0) continue;
            const auto rank = vm::typed::closed_rank(ins.target);
            if (!rank) continue;
            check(rank <= 2);
            if (ranks & (1u << rank)) continue;
            ranks |= 1u << rank;
            arrays[rank] = &ins;
            if (!methods) {
                elements[rank] = ins.target;
                operands[rank] = ins.operand;
                continue;
            }
            const auto current = ins.target;
            check(current != elements[rank] && ins.operand == operands[rank]);
            ins.target = elements[rank];
            reject_handle(module, plan, method);
            ins.target = vm::typed::closed_element(current);
            reject_handle(module, plan, method);
            ins.target = current;
        }
        check(ranks == 6);
        // A valid handle from another ldtoken remains wrong at this site.
        // Replace both the TypeSpec and the bound target, keeping them
        // internally consistent but inconsistent with the original IL.
        for (unsigned rank : {1u, 2u}) {
            auto& here = *arrays[rank];
            const auto& other = *arrays[3 - rank];
            const auto original = here;
            here.operand = other.operand;
            here.target = other.target;
            reject_handle(module, plan, method, &here);
            // Reject a substituted row before attempting to parse it.
            here.operand = 0x1bffffffu;
            reject_handle(module, plan, method, &here);
            here = original;
        }
        vm::typed::verify(module, plan, method);
        ++methods;
    }
    check(methods == 2);
}

void construction_limits(const metadata::Image& image) {
    const auto fail = entry(image, "ObjectFirst", "ClockState");
    const auto count = entry(image, "Count", "ClockState");
    const auto construct = entry(image, "Construct", "ClockState");
    const auto arrays = entry(image, "Touch", "ClockArrays");
    const auto scoped = entry(image, "Touch", "ArrayCross");
    StaticState state;
    for (int32_t index = 0; index < 4; ++index)
        check(vm::typed::execute(arrays, &index, 1, 100000, 64, &state) == 0);
    for (int32_t index = 0; index < 2; ++index)
        check(vm::typed::execute(scoped, &index, 1, 100000, 64, &state) == 0);
    check(state.initializers.empty() && state.failures.empty() && state.closed_keys.empty());
    state.failure_nodes = 65535;
    size_t text = 0;
    for (int32_t input : {0, 4, 2}) {
        try {
            vm::typed::execute(fail, &input, 1, 100000, 64, &state);
            throw std::runtime_error("missing constructor initialization refusal");
        } catch (const ir::Error& error) {
            if (error.status != 7 || std::string_view(error.reason) != "initializer exception cache limit")
                throw;
        }
        if (!text) text = state.failure_text;
        check(text && state.failure_text == text && state.failure_nodes == 65536 && state.failures.size() == 2);
        check(vm::typed::execute(count, &input, 1, 100000, 64, &state) == 1100);
    }
    // The beforefieldinit type failed, but its instance constructor still runs.
    const int32_t input = -1;
    check(vm::typed::execute(construct, &input, 1, 100000, 64, &state) == 99);
    check(vm::typed::execute(count, &input, 1, 100000, 64, &state) == 1110);
    for (int32_t index = 0; index < 4; ++index)
        check(vm::typed::execute(arrays, &index, 1, 100000, 64, &state) == 1110);
    for (int32_t index = 0; index < 2; ++index)
        check(vm::typed::execute(scoped, &index, 1, 100000, 64, &state) == 1110);
    check(state.failure_nodes == 65536 && state.failure_text == text && state.failures.size() == 2);
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 1;
    std::ifstream file(argv[1], std::ios::binary);
    if (!file) return 1;
    std::vector<unsigned char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const auto image = novaclr::metadata::parse_image(data.data(), data.size());
    scope_handles(image);
    std::cout << "Initializer scopes: 8 binding and 4 argument refusals, metadata-only requests deferred\n";
    scoped_arrays(image);
    std::cout << "Scoped array handles: 2 reversed scopes, 4 wrong bindings "
                 "and 8 substituted operands refused\n";
    construction_limits(image);
    std::cout << "Constructor timing: 12 array entry calls, 3 refusals, beforefieldinit newobj still succeeds\n";
    handle_bindings(image);
    generic_limits(image);
    std::cout << "Closed initializer handles: 2 scopes, 8 binding and 2 rank refusals, "
                 "2 deferred owners, 3 budget refusals without retry\n";
    wrapped_edges(image);
    std::cout << "Wrapped edges: graph budget 7/8, 8 remove/compact/rebind cycles\n";
    wrapped_limits(image);
    std::cout << "Wrapped initializer: 3 outer refusals, inner payload intact, no repeated writes\n";
    const auto cause = entry(image, "Cause");
    const auto order = entry(image, "ReadOrder");
    exercise(cause, order, 65536, 0);
    exercise(cause, order, 0, 1048576);
    const auto group = entry(image, "Group", "Snapshot");
    const auto count = entry(image, "Count", "Snapshot");
    // Each distinct node stores its reason and message. Flatten also needs
    // the two original aggregate messages without appended child messages.
    constexpr size_t text = 2 * std::string_view("System.AggregateException").size() +
        2 * std::string_view("System.Exception").size() +
        std::string_view("group (one (same)) (same) (one (same)) (same)").size() +
        std::string_view("one (same)").size() + 2 * std::string_view("same").size() +
        std::string_view("group").size() + std::string_view("one").size();
    graph_limits(group, count, 6, text, true);
    graph_limits(group, count, 5, text, false);
    graph_limits(group, count, 6, text - 1, false);
    mutable_limits(entry(image, "Edit", "MetadataState"), entry(image, "Count", "MetadataState"),
                   entry(image, "Read", "MetadataPressure"));
    link_limits(image);
    link_lifetime(image);
    std::cout << "Initializer reclamation: 16 reuse cycles, 5 partial releases, 1 failed exit, 1 shared child, 1 retained rethrow\n";
    std::cout << "Initializer links: 3 connect/remove cycles, 3 capture, 1 link and 3 late refusals\n";
    std::cout << "Mutable initializer limits: overwrite, release, 2 write, 3 enclosing, 3 capture refusals\n";
    std::cout << "Aggregate initializer limits: 3 exact fits, 6 refusals, stable counts\n";
    std::cout << "Nested initializer refusals: 2 budgets, 6 calls, no repeated writes\n";
} catch (const novaclr::ir::Error& error) {
    std::cerr << "initializer status " << error.status << " method 0x" << std::hex << std::setfill('0')
              << std::setw(8) << error.token << " IL_" << std::setw(4) << error.il_offset
              << " " << error.reason << '\n';
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << "initializer metadata status " << error.status << " offset " << error.offset
              << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
