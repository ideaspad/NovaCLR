#include "vm/typed/plan.h"
#include "vm/typed/module_index.h"
#include "vm/typed/method_invoke.h"
#include "vm/typed/linked_array_empty.h"
#include "vm/managed_calls.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace {
namespace md = novaclr::metadata;
namespace typed = novaclr::vm::typed;
#define CHECK(value) do { if (!(value)) throw std::runtime_error(#value); } while (0)

md::Image load(const char* path) {
    std::ifstream input(path, std::ios::binary);
    CHECK(input);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
    return md::parse_image(bytes.data(), bytes.size());
}

typed::Plan entry(const md::Image& image, std::string_view owner, std::string_view name) {
    const auto item = std::find_if(image.methods.begin(), image.methods.end(), [&](const auto& m) {
        return m.type == owner && m.name == name;
    });
    CHECK(item != image.methods.end());
    return typed::compile(image, *item);
}

// Every probe starts with a clean image state. A failing depth or instruction
// probe must raise a limit error rather than completing in an unchecked child.
uint32_t minimum(const typed::Plan& plan, int32_t input, int32_t expected, bool depth) {
    const auto attempt = [&](uint32_t limit) {
        try {
            const auto value = typed::execute(plan, &input, 1, depth ? 65536 : limit, depth ? limit : 64);
            CHECK(value == expected);
            return true;
        } catch (const novaclr::ir::Error& e) {
            if (e.status != 7) throw;
            return false;
        }
    };
    uint32_t low = 0, high = depth ? 64 : 65536;
    CHECK(attempt(high));
    while (high - low > 1) {
        const auto mid = (low + high) / 2;
        if (attempt(mid)) high = mid;
        else low = mid;
    }
    CHECK(!attempt(high - 1));
    CHECK(attempt(high));
    return high;
}

template<class Plan>
auto reflection_site(Plan& plan, bool wrapped) {
    const auto entry = std::find_if(plan.calls.begin(), plan.calls.end(), [](const auto& item) {
        return item.second.builtin == typed::Builtin::ImageQuery &&
               item.second.id == typed::MethodInvocation::operation;
    });
    CHECK(entry != plan.calls.end() && plan.dependencies);
    const auto* site = plan.dependencies->invocation(*plan.image, entry->first);
    CHECK(site && site->wrapped() == wrapped);
    return entry;
}

void check_reflection(const md::Image& app, const md::Image& runtime, const md::Image& core,
                      const md::Image& probe) {
    const auto compile = [&](typed::ModuleIndex& index, const md::Image& image, std::string_view owner,
                             std::string_view name) {
        const auto target = std::find_if(image.methods.begin(), image.methods.end(), [&](const auto& m) {
            return m.type == owner && m.name == name;
        });
        CHECK(target != image.methods.end());
        return index.compile(image, *target, {&image, &runtime, &core});
    };
    typed::ModuleIndex index;
    auto ordinary = compile(index, app, "InvokePrivate", "Ordinary");
    const auto direct = compile(index, app, "InvokePrivate", "Virtual");
    const typed::Module module(app);
    const auto& caller = ordinary.methods.at(ordinary.entry);
    typed::verify(module, ordinary, caller);
    const auto entry = reflection_site(ordinary, true);
    reflection_site(direct, false);
    const auto valid = entry->second;
    entry->second.signature.parameters.at(1) = {typed::Kind::I32};
    bool rejected = false;
    try {
        typed::verify(module, ordinary, caller);
    } catch (const novaclr::ir::Error& error) {
        CHECK(error.status == 3);
        rejected = true;
    }
    CHECK(rejected);
    entry->second = valid;
    typed::verify(module, ordinary, caller);

    // Both original Next calls load an embedded image before reaching Invoke.
    // Measure the shared lookup separately, without invoking the target.
    typed::ModuleIndex isolated;
    const auto fixture = [&](std::string_view name) {
        return compile(isolated, probe, "InvokeBudget", name);
    };
    const auto prepare = fixture("Prepare");
    const auto wrapped = fixture("Ordinary");
    const auto slot = fixture("Virtual");
    reflection_site(wrapped, true);
    reflection_site(slot, false);
    const auto lookup = minimum(prepare, 0, 1, true);
    const auto original_depth = minimum(ordinary, 0, 20, true);
    const auto direct_depth = minimum(direct, 0, 74, true);
    const auto original_steps = minimum(ordinary, 0, 20, false);
    const auto direct_steps = minimum(direct, 0, 74, false);
    std::cout << "Lookup depth " << lookup << ", Next depth " << original_depth << "/" << direct_depth
              << ", instructions " << original_steps << "/" << direct_steps << '\n';
    CHECK(original_depth == lookup && direct_depth == lookup);
    CHECK(original_steps == direct_steps + 5);

    // Equal minima alone do not prove that the same managed call ran out
    // of depth. All three paths must stop at the very same CoreLib edge.
    CHECK(lookup > 1);
    const auto boundary = [&](const typed::Plan& plan) {
        const int32_t input = 0;
        try {
            typed::execute(plan, &input, 1, 65536, lookup - 1);
        } catch (const novaclr::ir::Error& error) {
            CHECK(error.status == 7 && error.image == &core && (error.token >> 24) == 6);
            return std::make_pair(error.token, error.il_offset);
        }
        throw std::runtime_error("lookup completed below its minimum depth");
    };
    const auto edge = boundary(prepare);
    CHECK(edge == boundary(ordinary) && edge == boundary(direct));
    const auto& method = core.methods.at((edge.first & 0xffffffu) - 1);
    CHECK(method.token == edge.first && edge.second < method.il_size);
    std::cout << "Shared limit at " << method.type << "::" << method.name << " IL " << edge.second << '\n';

    // The same Worker.Walk recursion on both paths must outgrow the lookup.
    // Each additional recursive call must then take one more real frame.
    uint32_t previous_depth = 0;
    int32_t previous_input = 0;
    for (const int32_t input : {8, 12}) {
        const auto outer_depth = minimum(wrapped, input, input + 1, true);
        const auto inner_depth = minimum(slot, input, input + 1, true);
        const auto outer_steps = minimum(wrapped, input, input + 1, false);
        const auto inner_steps = minimum(slot, input, input + 1, false);
        std::cout << "Walk(" << input << ") depth " << outer_depth << "/" << inner_depth
                  << ", instructions " << outer_steps << "/" << inner_steps << '\n';
        CHECK(inner_depth > lookup);
        CHECK(outer_depth == inner_depth + 1);
        // The .NET 10.0.14 wrapper executes eight instructions. The explicit
        // five-argument C# caller instead supplies three more values itself.
        CHECK(outer_steps == inner_steps + 5);
        if (previous_depth)
            CHECK(inner_depth == previous_depth + static_cast<uint32_t>(input - previous_input));
        previous_depth = inner_depth;
        previous_input = input;
    }
    std::cout << "Verified reflection binding and budget limits\n";
}

void check_array_factory(const md::Image& app, const md::Image& runtime, const md::Image& core) {
    typed::ModuleIndex index;
    const auto method = std::find_if(app.methods.begin(), app.methods.end(), [](const auto& m) {
        return m.type == "EmptyCalls" && m.name == "Bare";
    });
    CHECK(method != app.methods.end());
    auto plan = index.compile(app, *method, {&app, &runtime, &core});
    CHECK(plan.reference_statics && plan.dependencies && plan.calls.size() == 1);
    const typed::Module module(app);
    const auto& caller = plan.methods.at(plan.entry);
    auto& call = plan.calls.begin()->second;
    const auto token = plan.calls.begin()->first;
    const auto* body = plan.dependencies->array_empty(app, token);
    CHECK(body && body->image().sha256 == core.sha256 && body->result() == typed::Kind::ObjectArray);
    CHECK(body->entry().code.size() == 2 && body->initializer().code.size() == 4);
    typed::verify(module, plan, caller);
    const auto verified = call;
    const auto reject = [&] {
        try {
            typed::verify(module, plan, caller);
        } catch (const novaclr::ir::Error& error) {
            CHECK(error.status == 3 && error.token == method->token && error.il_offset == caller.code.front().il);
            call = verified;
            return;
        }
        throw std::runtime_error("accepted changed array factory binding");
    };
    call.signature.result = {typed::Kind::StringArray};
    reject();
    call.builtin = typed::Builtin::ArrayEmpty;
    reject();
    call.method ^= 1u;
    reject();
    plan.reference_statics = false;
    reject();
    plan.reference_statics = true;
    typed::verify(module, plan, caller);

    // A legal but unsupported Boolean substitution must not acquire the
    // object array slot even after a successful bind in the same index.
    const auto other = std::find_if(app.methods.begin(), app.methods.end(), [](const auto& m) {
        return m.type == "EmptyCalls" && m.name == "Wrong";
    });
    CHECK(other != app.methods.end());
    bool rejected = false;
    try {
        (void)index.compile(app, *other, {&app, &runtime, &core});
    } catch (const novaclr::ir::Error& error) {
        CHECK(error.status == 5 && error.token == other->token && error.il_offset == 0);
        CHECK(std::string_view(error.reason) == "unsupported MethodSpec substitution");
        rejected = true;
    }
    CHECK(rejected);
    typed::verify(module, plan, caller);

    // The MemberRefs have identical names and field signatures but use
    // different generic scopes. Change the operand in a private test copy,
    // check the decoder, and never execute the changed image.
    const auto load = body->entry().code.front().operand;
    const auto store = body->initializer().code.at(2).operand;
    CHECK(load != store);
    const typed::Module core_view(core);
    const auto declaration = core_view.owners.at(body->entry().method->token);
    const auto wrong_scope = [&](const typed::Function& fn, size_t instruction, uint32_t replacement) {
        auto copy = core;
        const auto offset = fn.method->il_offset + fn.code.at(instruction).il + 1;
        for (unsigned i = 0; i < 4; ++i)
            copy.bytes.at(offset + i) = static_cast<uint8_t>(replacement >> (8 * i));
        const typed::Module changed(copy);
        try {
            typed::LinkedArrayEmpty invalid(changed, body->entry().method->token, declaration, body->result());
            (void)invalid;
        } catch (const md::ParseError& error) {
            CHECK(error.status == 5 && std::string_view(error.reason) == "unsupported linked array initializer");
            return;
        }
        throw std::runtime_error("accepted a mismatched static field instantiation");
    };
    wrong_scope(body->entry(), 0, store);
    wrong_scope(body->initializer(), 2, load);

    const auto depth = minimum(plan, 17, 17, true);
    const auto steps = minimum(plan, 17, 17, false);
    CHECK(depth == 3 && steps == caller.code.size() + 6);
    typed::StaticState state;
    const int32_t arg = 17;
    const auto execute = [&](uint32_t budget, uint32_t limit, bool success) {
        try {
            const auto value = typed::execute(plan, &arg, 1, budget, limit, &state);
            CHECK(success && value == arg);
        } catch (const novaclr::ir::Error& error) {
            CHECK(!success && error.status == 7);
            if (budget == 5) {
                CHECK(error.token == body->initializer().method->token);
                CHECK(error.il_offset == body->initializer().code.back().il);
            }
        }
    };
    // A failed .cctor immediately after stsfld must not publish the array.
    // The retry still requires a third frame and four extra instructions.
    execute(5, depth, false);
    execute(steps, depth - 1, false);
    execute(steps, depth, true);
    execute(steps - 5, depth - 1, false);
    execute(steps - 4, depth - 1, true);
    execute(steps, depth - 2, false);
    execute(steps, depth - 1, true);
    std::cout << "Factory cold " << depth << "/" << steps << ", warm "
              << depth - 1 << "/" << steps - 4 << '\n';
    std::cout << "Verified closed array factory, interrupted initialization and retry\n";
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc == 3 && std::string_view(argv[1]) == "--initializers") {
        const auto app = load(argv[2]);
        const auto arm = entry(app, "Loader", "Arm");
        const auto probe = entry(app, "Loader", "Probe");
        const auto drop = entry(app, "Loader", "Drop");
        const int32_t input = 0;
        typed::StaticState state;
        CHECK(typed::execute(arm, &input, 1, 65536, 64, &state) == 1);
        const auto attempt = [&](uint32_t depth, uint32_t steps) {
            try {
                CHECK(typed::execute(probe, &input, 1, steps, depth, &state) == 2);
                return true;
            } catch (const novaclr::ir::Error& error) {
                CHECK(error.status == 7);
                return false;
            }
        };
        // Probe -> Failure -> private method -> type initializer.
        // An interrupted guard must retry on the same retained delegate.
        CHECK(!attempt(3, 65536));
        CHECK(!attempt(4, 5));
        CHECK(!attempt(3, 65536));
        CHECK(attempt(4, 65536));
        CHECK(attempt(3, 65536));
        CHECK(!attempt(2, 65536));
        CHECK(typed::execute(drop, &input, 1, 65536, 64, &state) == 1);
        std::cout << "Private initializer limits, retry and release OK\n";
        return 0;
    }
    if (argc == 5 && std::string_view(argv[1]) == "--empty") {
        check_array_factory(load(argv[2]), load(argv[3]), load(argv[4]));
        return 0;
    }
    if (argc == 5) {
        check_reflection(load(argv[1]), load(argv[2]), load(argv[3]), load(argv[4]));
        return 0;
    }
    CHECK(argc == 3);
    const auto caller = load(argv[1]);
    const auto worker = load(argv[2]);
    const auto outer = entry(caller, "PrivateCalls", "Depth");
    const auto target = entry(worker, "Tools.Entry", "Walk");
    const auto outer_depth = minimum(outer, 6, 1, true);
    const auto inner_depth = minimum(target, 6, 7, true);
    std::cout << "Depth caller " << outer_depth << ", direct " << inner_depth << '\n';
    CHECK(outer_depth == inner_depth + 1);
    const auto outer_base = minimum(outer, 2, 1, false);
    const auto outer_more = minimum(outer, 6, 1, false);
    const auto inner_base = minimum(target, 2, 3, false);
    const auto inner_more = minimum(target, 6, 7, false);
    std::cout << "Instructions caller " << outer_base << " -> " << outer_more
              << ", direct " << inner_base << " -> " << inner_more << '\n';
    CHECK(outer_more > inner_more && inner_more > inner_base);
    CHECK(outer_more - outer_base == inner_more - inner_base);
    std::cout << "Shared depth and instruction limits OK\n";
    return 0;
} catch (const novaclr::ir::Error& e) {
    std::cerr << e.status << " token " << std::hex << e.token << " IL " << e.il_offset << " " << e.reason << '\n';
    return 1;
} catch (const md::ParseError& e) {
    std::cerr << e.status << " " << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
