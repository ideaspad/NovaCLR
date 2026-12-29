#include "interp/execute.h"
#include "ir/stack_types.h"
#include "metadata/image.h"
#include "novaclr.h"
#ifdef NOVACLR_TEST_FRAME_AOT
#include "aot/bridge.h"
#endif

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::ir::stack;

void check(bool condition, int line) {
    if (!condition) {
        std::fprintf(stderr, "frame_layout_test.cpp:%d failed\n", line);
        std::exit(1);
    }
}

#define CHECK(expression) check((expression), __LINE__)

constexpr uint32_t token = 0x06000001;
constexpr ir::Optimization modes[] = {ir::Optimization::None, ir::Optimization::CopyPropagation,
                                      ir::Optimization::RedundantConstants};

template<class Operation>
void reject(Operation operation, uint32_t il, int32_t status) {
    try {
        operation();
        CHECK(false);
    } catch (const ir::Error& error) {
        CHECK(error.status == status && error.token == token && error.il_offset == il);
        CHECK(error.reason && *error.reason);
    }
}

void test_live_slots() {
    constexpr Type object{Element::Class, 1, 12};
    constexpr Type aggregate{Element::ValueType, 1, 13, 27};
    constexpr Type address{Element::I4, 0, 0, 0, Access::Writable};
    constexpr Type readonly_address{Element::I4, 0, 0, 0, Access::ReadOnly};
    constexpr Type native{Element::NativeInt};
    State state(token, 4, {{object, address, native}, readonly_address}, {aggregate, address, object});
    auto layout = state.layout();
    CHECK(layout.valid() && !layout.returns_void() && !layout.init_locals);
    CHECK(layout.argument_count == 3 && layout.local_count == 3 && layout.stack_begin() == 6);
    CHECK(layout.stack_capacity == 4 && layout.register_count() == 10);
    CHECK(layout.result.kind == Kind::ByRef && layout.result.root == Root::Interior);
    CHECK(layout.result.access == Access::ReadOnly && layout.result.lifetime == Lifetime::External);
    const auto initial = state.slots();
    CHECK(initial.size() == 6 && initial[0].root == Root::Object);
    CHECK(initial[1].root == Root::Interior && initial[1].lifetime == Lifetime::External);
    CHECK(initial[2].kind == Kind::NativeInt && initial[2].root == Root::None);
    CHECK(!initial[3].initialized && initial[3].root == Root::Aggregate && initial[3].root_layout == 27);
    CHECK(!initial[4].initialized && initial[4].root == Root::Interior);
    CHECK(!initial[5].initialized && initial[5].root == Root::Object);
    for (const auto& slot : initial) {
        CHECK(slot.valid());
    }

    auto other = state;
    state.push(aggregate, 1);
    state.store_local(0, 2);
    state.push_null(3);
    other.load_argument(0, 4);
    CHECK(state.merge(other, 5));
    const auto merged = state.slots();
    CHECK(merged.size() == 7 && merged.back().kind == Kind::Reference && merged.back().root == Root::Object);
    CHECK(!merged[3].initialized && merged[3].root == Root::Aggregate && merged[3].root_layout == 27);
    reject([&] { state.load_local(0, 6); }, 6, 3);
    state.call({{object}, {}}, 7);
    CHECK(state.slots().size() == layout.stack_begin());

    // A successful join shortens the address lifetime and preserves read-only access.
    State pass(token, 2, {{address}, readonly_address}, {{Element::I4}}, true);
    auto branch = pass;
    pass.load_argument(0, 8);
    pass.check_return(9);
    branch.address_local(0, 10, true);
    CHECK(pass.merge(branch, 11));
    const auto retained = pass.slots().back();
    CHECK(retained.valid() && retained.root == Root::Interior && retained.access == Access::ReadOnly);
    CHECK(retained.lifetime == Lifetime::Frame);
    reject([&] { pass.call({{address}, {}}, 12); }, 12, 3);
    pass.call({{readonly_address}, readonly_address}, 13);
    reject([&] { pass.check_return(14); }, 14, 3);
    layout.result = retained;
    CHECK(!layout.valid());
    layout = state.layout();
    layout.stack_capacity = UINT32_MAX;
    CHECK(!layout.valid());

    State empty(token, 1, {});
    CHECK(empty.layout().returns_void() && empty.slots().empty());
    auto incompatible = empty;
    empty.push(native, 15);
    incompatible.push({Element::I4}, 16);
    reject([&] { (void)empty.merge(incompatible, 17); }, 17, 3);
    CHECK(empty.slots().back().kind == Kind::NativeInt);
    empty.call({{native}, {}}, 18);
    empty.check_return(19);
}

metadata::Image synthetic(std::initializer_list<uint8_t> il) {
    metadata::Image image;
    image.bytes.assign(il);
    auto& method = image.methods.emplace_back();
    method.il_size = image.bytes.size();
    method.token = token;
    method.parameter_count = 1;
    method.local_count = 1;
    method.max_stack = 8;
    method.supported = true;
    return image;
}

void test_assignment() {
    // ldarg.0; brtrue.s right; ldc.i4.3; stloc.0; br.s join;
    // right: ldc.i4.s 10; stloc.0; join: ldloc.0; ret.
    const auto assigned = synthetic({0x02, 0x2d, 4, 0x19, 0x0a, 0x2b, 3, 0x1f, 10, 0x0a, 0x06, 0x2a});
    // The assigned edge reaches IL_0009 before a longer, unassigned edge.
    auto delayed = synthetic({0x02, 0x2d, 4, 0x2b, 0, 0x2b, 2, 0x17, 0x0a, 0x06, 0x2a});
    // The loop body writes local zero, but the first branch can skip it.
    const auto skipped = synthetic({0x02, 0x2c, 5, 0x17, 0x0a, 0x02, 0x2d, 0xfb, 0x06, 0x2a});
    const int32_t zero = 0, one = 1;
    for (const auto mode : modes) {
        const auto program = ir::compile(assigned, assigned.methods[0], mode);
        const auto& fn = program.functions.at(0);
        CHECK(ir::is_valid_frame(fn) && fn.frame.stack_capacity == 1 && fn.frame.stack_begin() == 2);
        CHECK(fn.frame.register_count() == 3 && fn.register_count == 3 && !fn.frame.init_locals);
        const auto left = interp::execute(program, &zero, 1);
        const auto right = interp::execute(program, &one, 1);
        CHECK(left.status == 0 && left.value == 3 && right.status == 0 && right.value == 10);
        delayed.methods[0].init_locals = false;
        reject([&] { ir::compile(delayed, delayed.methods[0], mode); }, 9, 5);
        reject([&] { ir::compile(skipped, skipped.methods[0], mode); }, 8, 5);
        delayed.methods[0].init_locals = true;
        const auto initialized = ir::compile(delayed, delayed.methods[0], mode);
        const auto result = interp::execute(initialized, &zero, 1);
        CHECK(result.status == 0 && result.value == 0);
    }
}

void test_initializer_frames() {
    // Entry: ldc.i4.1, ret. Initializer: ret. Signature: static void().
    auto image = synthetic({0x17, 0x2a, 0x2a, 0, 0, 1});
    image.methods[0].type = "Frame";
    image.methods[0].il_size = 2;
    image.methods[0].parameter_count = 0;
    image.methods[0].local_count = 0;
    auto& init = image.methods.emplace_back();
    init.token = token + 1;
    init.name = ".cctor";
    init.flags = 0x1810;
    init.il_offset = 2;
    init.il_size = 1;
    init.signature_offset = 3;
    init.signature_size = 3;
    for (const bool module : {false, true}) {
        init.type = module ? "<Module>" : "Frame";
        ir::Linker linker;
        linker.resolve = [](void*, const metadata::Image&, uint32_t, const metadata::MemberIdentity&,
                            const metadata::Image*&, const metadata::Method*&) { return 5; };
        if (module) {
            linker.module_initializer = [](void*, const metadata::Image& owner) { return &owner.methods[1]; };
        } else {
            linker.initializer = [](void*, const metadata::Image& owner, const metadata::Method&) {
                return &owner.methods[1];
            };
        }
        const auto program = ir::compile_linked(image, image.methods[0], linker);
        CHECK(program.functions.size() == 2 && program.functions[1].initializer_body);
        CHECK(program.functions[1].frame.returns_void() && program.functions[1].frame.register_count() == 0);
        interp::Initialization state;
        interp::Options options;
        options.user = &state;
        options.initialization = [](void* user, const ir::Function&) noexcept {
            return static_cast<interp::Initialization*>(user);
        };
        auto invalid = program;
        auto& body = invalid.functions[1];
        (module ? body.module_initializer : body.initializer) = 1;
        const auto error = interp::execute(invalid, nullptr, 0, options);
        CHECK(error.status == 6 && error.steps == 0 && error.method == &init && error.image == &image);
        CHECK(state.phase == interp::Initialization::Phase::Cold);
        const auto first = interp::execute(program, nullptr, 0, options);
        CHECK(first.status == 0 && first.value == 1 && first.steps == 3);
        CHECK(state.phase == interp::Initialization::Phase::Ready);
        const auto second = interp::execute(program, nullptr, 0, options);
        CHECK(second.status == 0 && second.value == 1 && second.steps == 2);
    }
}

struct Case {
    int32_t args[2];
    std::string outcome;
    int32_t value;
};

using Cases = std::array<Case, 8>;

Cases read_reference(std::istream& rows, const ir::Program& program) {
    CHECK(program.functions.size() == 2);
    for (size_t i = 0; i < program.functions.size(); ++i) {
        const auto& fn = program.functions[i];
        const auto& layout = fn.frame;
        std::string name;
        uint32_t method_token, argument_count, local_count, max_stack;
        bool init;
        CHECK(bool(rows >> name >> method_token >> argument_count >> local_count >> max_stack >> init));
        CHECK(name == (i ? "Quotient" : "Route") && argument_count == 2 && local_count == 1 && init == (i == 1));
        CHECK(ir::is_valid_frame(fn) && fn.method->token == method_token && fn.method->name == name);
        CHECK(layout.argument_count == argument_count && layout.local_count == local_count);
        CHECK(layout.init_locals == init && fn.method->max_stack == max_stack);
        CHECK(layout.stack_capacity == 2 && layout.stack_capacity <= max_stack && layout.register_count() == 5);
        CHECK(layout.uniform.kind == Kind::I32 && layout.uniform.root == Root::None);
        CHECK(layout.result.kind == Kind::I32 && layout.result.root == Root::None);
#ifdef NOVACLR_TEST_FRAME_AOT
        CHECK(aot::supports_frame(fn));
#endif
    }

    Cases cases{};
    uint32_t divisions = 0, overflows = 0;
    for (auto& row : cases) {
        CHECK(bool(rows >> row.args[0] >> row.args[1] >> row.outcome >> row.value));
        if (row.outcome == "DivideByZeroException") {
            ++divisions;
        } else if (row.outcome == "OverflowException") {
            ++overflows;
        } else {
            CHECK(row.outcome == "Value");
        }
    }
    CHECK(divisions == 1 && overflows == 1);
    CHECK((rows >> std::ws).eof());
    return cases;
}

void check_outcome(const interp::Result& result, const Case& row, const ir::Program& program) {
    CHECK(result.steps > 0);
    if (row.outcome == "Value") {
        CHECK(result.status == 0 && result.value == row.value);
    } else {
        const auto& child = program.functions[1];
        CHECK(result.status == 6 && result.method == child.method && result.image == child.image);
        CHECK(result.reason && "System." + row.outcome == result.reason);
        const auto division = std::find_if(child.code.begin(), child.code.end(),
                                          [](const auto& op) { return op.op == ir::Op::Div; });
        CHECK(division != child.code.end() && result.il_offset == division->il_offset);
    }
}

#ifdef NOVACLR_TEST_FRAME_AOT
struct TracedPlan : aot::Plan {
    using Plan::Plan;
    uint32_t mask = 0;
};

void record_entry(uint32_t& observed, uint32_t method_token) noexcept {
    CHECK(method_token >= token && method_token <= token + 1);
    const uint32_t bit = 1u << (method_token - token);
    CHECK(!(observed & bit));
    observed |= bit;
}

void observe_aot(aot::Trace* trace, uint32_t method_token) noexcept {
    record_entry(static_cast<TracedPlan*>(trace)->mask, method_token);
}

void check_limits(const ir::Program& program, TracedPlan& plan, const Case& row,
                  uint32_t mask, uint64_t complete_steps) {
    const auto check_stop = [&](uint64_t budget, uint32_t depth) {
        uint32_t entered = 0;
        interp::Options plain;
        plain.user = &entered;
        plain.on_enter = [](void* user, const metadata::Method& method, uint32_t) noexcept {
            record_entry(*static_cast<uint32_t*>(user), method.token);
        };
        plain.budget = budget;
        plain.max_depth = depth;
        auto mixed = plan.options();
        mixed.budget = budget;
        mixed.max_depth = depth;
        plan.mask = 0;
        const auto baseline = interp::execute(program, row.args, 2, plain);
        const auto actual = interp::execute(program, row.args, 2, mixed);
        CHECK(actual.status == 7 && baseline.status == 7 && actual.steps == baseline.steps);
        CHECK(actual.method == baseline.method && actual.image == baseline.image &&
              actual.il_offset == baseline.il_offset);
        CHECK(actual.reason && baseline.reason && std::strcmp(actual.reason, baseline.reason) == 0);
        CHECK((entered & 1u) && plan.mask == (mask & entered));
        if (depth == 1) {
            CHECK(actual.method == program.functions[0].method && entered == 1u);
        } else {
            CHECK(actual.steps == budget);
        }
    };
    for (uint64_t budget = 0; budget < complete_steps; ++budget) {
        check_stop(budget, 2);
    }
    check_stop(complete_steps, 1);
}

// A stale package descriptor must not authorize its own argument/register
// counts. The verified graph is still sound and can interpret that slot.
void test_package_counts(const metadata::Image& image, const ir::Program& program, const Cases& cases) {
    for (uint32_t i = 0; i < 2; ++i) {
        for (const bool arguments : {false, true}) {
            auto stale = aot::generated();
            auto& item = stale.methods.at(i);
            CHECK(item.token == program.functions[i].method->token);
            if (arguments) {
                --item.parameter_count;
            } else {
                --item.register_count;
            }
            CHECK(!aot::matches(item, program.functions[i]));
            TracedPlan plan(image, program, stale);
            plan.on_aot = observe_aot;
            CHECK(plan.slots().at(i).reason == aot::Reason::Incompatible && !plan.slots()[i].entry);
            CHECK(plan.slots()[1 - i].reason == aot::Reason::Compiled);
            for (const auto& row : cases) {
                plan.mask = 0;
                check_outcome(interp::execute(program, row.args, 2, plan.options()), row, program);
                CHECK(plan.mask == (1u << (1 - i)));
            }
        }
    }
}
#endif

void test_routes(const metadata::Image& image, const ir::Program& program, const Cases& cases) {
    for (const auto mode : modes) {
        const auto optimized = ir::compile(image, *program.functions[0].method, mode);
        for (const auto& row : cases) {
            check_outcome(interp::execute(optimized, row.args, 2), row, optimized);
        }
    }
#ifdef NOVACLR_TEST_FRAME_AOT
    const auto& package = aot::generated();
    CHECK(package.methods.size() == 2 && package.ir_version == 2 && aot::compatible(package, image));
    test_package_counts(image, program, cases);
    for (uint32_t mask = 0; mask < 4; ++mask) {
        std::vector<uint32_t> interpret;
        for (uint32_t i = 0; i < 2; ++i) {
            if (!(mask & (1u << i))) {
                interpret.push_back(program.functions[i].method->token);
            }
        }
        TracedPlan plan(image, program, package, interpret);
        plan.on_aot = observe_aot;
        for (const auto& row : cases) {
            plan.mask = 0;
            const auto actual = interp::execute(program, row.args, 2, plan.options());
            check_outcome(actual, row, program);
            const auto baseline = interp::execute(program, row.args, 2);
            CHECK(plan.mask == mask && actual.steps == baseline.steps);
            check_limits(program, plan, row, mask, actual.steps);
        }
    }
#endif
}

void test_abi(const std::vector<uint8_t>& bytes, const Cases& cases) {
    uint64_t context = 0, assembly = 0, method = 0;
    CHECK(bytes.size() <= UINT32_MAX && novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0);
    CHECK(novaclr_resolve(context, assembly, "FrameProbe", "Route", "i32(i32,i32)", &method) == 0);
    constexpr int32_t sentinel = 0x12345678;
    for (const auto& row : cases) {
        int32_t value = sentinel;
        const auto status = novaclr_invoke_i32(context, method, row.args, 2, &value);
        if (row.outcome == "Value") {
            CHECK(status == 0 && value == row.value);
        } else {
            CHECK(status == 6 && value == sentinel);
        }
    }
    const int32_t batch[] = {9, 3, -1, 0};
    int32_t results[] = {sentinel, sentinel};
    CHECK(novaclr_invoke_i32_batch(context, method, batch, 2, 2, results) == 6);
    CHECK(results[0] == sentinel && results[1] == sentinel);
    CHECK(novaclr_invoke_i32_batch(context, method, batch, 2, 1, results) == 0);
    CHECK(results[0] == cases.front().value && results[1] == sentinel);
    CHECK(novaclr_destroy(context) == 0);
}

void test_frame_rejection(const ir::Program& program, const Case& control) {
    using Change = void (*)(ir::Function&);
    const Change changes[] = {
        [](auto& fn) { ++fn.register_count; },
        [](auto& fn) { --fn.frame.argument_count; },
        [](auto& fn) { ++fn.frame.local_count; },
        [](auto& fn) { --fn.frame.stack_capacity; },
        [](auto& fn) { --fn.frame.stack_capacity; --fn.register_count; },
        [](auto& fn) { ++fn.frame.local_count; --fn.frame.stack_capacity; },
        [](auto& fn) { fn.frame.init_locals = !fn.frame.init_locals; },
        [](auto& fn) { fn.frame.uniform.root = Root::Object; },
        [](auto& fn) { fn.frame.result.kind = Kind::I64; },
        [](auto& fn) { fn.frame.result.root_layout = 7; },
    };

    bool observed = false;
    interp::Options options;
    options.user = &observed;
    options.select = [](void* user, const ir::Program&, uint32_t) -> interp::Entry {
        *static_cast<bool*>(user) = true;
        return nullptr;
    };
    options.on_enter = [](void* user, const metadata::Method&, uint32_t) noexcept {
        *static_cast<bool*>(user) = true;
    };
    options.on_call = [](void* user, const metadata::Method&, const ir::Instruction&,
                         const metadata::Method&) noexcept {
        *static_cast<bool*>(user) = true;
    };
    const auto twin = *program.functions[0].image;
    for (size_t i = 0; i < program.functions.size(); ++i) {
        for (size_t change = 0; change <= std::size(changes); ++change) {
            auto copy = program;
            auto& fn = copy.functions[i];
            if (change == std::size(changes)) {
                // Identical contents and tokens still denote different live
                // images. Keep the original MethodDef to force an owner error.
                fn.image = &twin;
            } else {
                changes[change](fn);
            }
            CHECK(!ir::is_valid_frame(fn));
            const auto error = interp::execute(copy, control.args, 2, options);
            CHECK(error.status == 6 && error.method == fn.method && error.image == fn.image);
            CHECK(!observed && error.steps == 0 && error.il_offset == 0 && error.reason && *error.reason);
#ifdef NOVACLR_TEST_FRAME_AOT
            const auto& package = aot::generated();
            const auto method = std::find_if(package.methods.begin(), package.methods.end(),
                [&](const auto& entry) { return entry.token == fn.method->token; });
            CHECK(method != package.methods.end() && !aot::supports_frame(fn));
            CHECK(!aot::same_shape(*method, fn) && !aot::matches(*method, fn));
            aot::Plan plan(*program.functions.front().image, copy, package);
            CHECK(plan.slots().at(i).reason == aot::Reason::Incompatible && !plan.slots()[i].entry);
            const auto mixed = interp::execute(copy, control.args, 2, plan.options());
            CHECK(mixed.status == 6 && mixed.steps == 0 && mixed.method == fn.method);
#endif
        }
    }
    // Individually valid frames still need the original graph's owner.
    auto swapped = program;
    auto& other = swapped.functions[1];
    other.image = &twin;
    other.method = &twin.methods.at((other.method->token & 0x00ffffffu) - 1);
    CHECK(ir::is_valid_frame(other));
    const auto foreign = interp::execute(swapped, control.args, 2, options);
    CHECK(!observed && foreign.status == 6 && foreign.steps == 0 && foreign.image == &twin);
#ifdef NOVACLR_TEST_FRAME_AOT
    aot::Plan foreign_plan(*program.functions[0].image, swapped, aot::generated());
    CHECK(foreign_plan.slots().at(1).reason == aot::Reason::Incompatible);
    CHECK(interp::execute(swapped, control.args, 2, foreign_plan.options()).steps == 0);
#endif
    for (const bool linked : {false, true}) {
        for (const uint32_t index : {1u, 2u}) {
            auto misplaced = program;
            misplaced.linked = linked;
            misplaced.functions.front().module_initializer = index;
            const auto error = interp::execute(misplaced, control.args, 2, options);
            CHECK(!observed && error.status == 6 && error.steps == 0 && error.method == program.functions[0].method);
        }
    }
    const auto recovered = interp::execute(program, control.args, 2, options);
    CHECK(observed && recovered.status == 0 && recovered.value == control.value);
}

}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 3);
    test_live_slots();
    test_assignment();
    test_initializer_frames();
    std::ifstream dll(argv[1], std::ios::binary);
    std::ifstream rows(argv[2]);
    CHECK(dll && rows);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{dll}, {});
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const metadata::Method* root = nullptr;
    CHECK(metadata::resolve_method(image, "FrameProbe", "Route", "i32(i32,i32)", root) == 0);
    const auto program = ir::compile(image, *root);
    const auto cases = read_reference(rows, program);
    test_routes(image, program, cases);
    test_frame_rejection(program, cases.front());
    test_abi(bytes, cases);
    std::puts("Frame layout PASS: live slots, assignment, 8 CLR cases, 3 IR modes, "
              "22 layout and 7 graph refusals, ABI");
#ifdef NOVACLR_TEST_FRAME_AOT
    std::puts("Frame AOT PASS: v2, 4 routes x 8 CLR cases, budgets, depth, 22 refusals, 4 stale slots");
#endif
    return 0;
} catch (const metadata::ParseError& error) {
    std::fprintf(stderr, "metadata at %zu: %s\n", error.offset, error.reason);
    return 1;
} catch (const ir::Error& error) {
    std::fprintf(stderr, "IR %08x IL_%04x: %s\n", error.token, error.il_offset, error.reason);
    return 1;
}
