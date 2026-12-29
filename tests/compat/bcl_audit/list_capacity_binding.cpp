#include "vm/typed/linked_list_add.h"
#include "vm/typed/list_array_views.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;
using CapacityPlan = LinkedListAdd;

void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

Image read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    require(file.good(), "missing framework");
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct State {
    std::vector<int32_t> data;
    uint32_t count;
    uint32_t capacity;
    uint32_t version;
    uint64_t key;
    uint32_t allocated;
    uint32_t limit = 1u << 20;
    ListAddStorage storage(ListArrayViews* views = nullptr) {
        return {data, count, capacity, version, key, allocated, limit, true, views};
    }
};

void compare(const CapacityPlan& ensure, const CapacityPlan& setter, std::istream& input) {
    size_t cases = 0, failures = 0, copied = 0, unchanged = 0, resets = 0;
    bool reserve;
    while (input >> reserve) {
        const auto& plan = reserve ? ensure : setter;
        State state{};
        int32_t request;
        require(bool(input >> state.count >> state.capacity >> request >> state.version) &&
                state.count <= state.capacity && state.capacity <= 1024, "invalid oracle row");
        state.key = 17;
        state.allocated = state.capacity + 11;
        state.data.resize(state.capacity);
        for (auto& word : state.data) input >> word;
        std::string parameter;
        int32_t value;
        uint32_t count, capacity, version;
        bool same;
        require(bool(input >> parameter >> value >> count >> capacity >> version >> same) &&
                count <= capacity && capacity <= 2048, "missing oracle result");
        std::vector<int32_t> expected(capacity);
        for (auto& word : expected) input >> word;
        const auto* previous = state.data.data();
        CapacityPlan::Trace trace;
        const auto outcome = plan.execute(state.storage(), request, {}, &trace);
        require(input && state.count == count && state.capacity == capacity && state.data == expected &&
                state.version == version && state.key == (same ? 17u : 0u) && state.allocated == capacity + 11,
                "list capacity state drift");
        if (same) {
            require(previous == state.data.data(), "unnecessary reallocation");
            ++unchanged;
        } else if (!capacity) {
            ++resets;
        }
        if (parameter != "-") {
            const auto* fault = plan.failure();
            require(outcome.status == 6 && outcome.method && fault && outcome.method == fault->exception_helper() &&
                    outcome.image == &plan.image() && outcome.il_offset == 7 &&
                    fault->parameter() == std::u16string(parameter.begin(), parameter.end()) &&
                    !fault->message().empty() && same, "wrong range exception");
            ++failures;
        } else {
            require(!outcome.status && outcome.value == value, "wrong capacity return");
        }
        size_t copy_enter = 0, copy_exit = 0, move = 0;
        for (size_t i = 0; i < trace.used; ++i) {
            const auto& event = trace.at(i);
            if (event.callee->type == "System.Array" && event.callee->name == "Copy") {
                require(event.callee->parameter_count == 3 && event.caller->name == "set_Capacity",
                        "wrong copy overload");
                if (std::string_view(event.event) == "enter") ++copy_enter;
                else if (std::string_view(event.event) == "return") ++copy_exit;
                else throw std::runtime_error("native Array.Copy");
            }
            if (event.callee->type == "System.SpanHelpers" && event.callee->name == "Memmove" &&
                std::string_view(event.event) == "enter") ++move;
        }
        const size_t expect_copy = !same && count ? 1u : 0u;
        require(copy_enter == expect_copy && copy_exit == expect_copy && move == expect_copy,
                "wrong managed array path");
        copied += copy_enter;
        ++cases;
    }
    require(input.eof() && cases == 700 && failures && copied && resets && unchanged, "incomplete capacity matrix");
    std::cout << "PASS states=" << cases << " errors=" << failures << " copied=" << copied
              << " same=" << unchanged << " reset=" << resets << '\n';
}

void budgets(const CapacityPlan& plan, int32_t request) {
    const State seed{{11, 23, 37, -1, -2}, 3, 5, UINT32_MAX, 17, 16};
    auto normal = seed;
    const auto complete = plan.execute(normal.storage(), request);
    require((request < 0 ? complete.status == 6 : complete.status == 0) && complete.steps, "baseline failed");
    bool before = false, after = false;
    for (uint64_t n = 0; n < complete.steps; ++n) {
        auto state = seed;
        interp::Options options;
        options.budget = n;
        const auto result = plan.execute(state.storage(), request, options);
        require(result.status == 7 && result.steps == n && result.method && result.image == &plan.image() &&
                result.il_offset < result.method->il_size && state.version == seed.version &&
                state.count == seed.count && state.allocated == state.capacity + 11, "wrong budget origin or mutation");
        if (state.key == seed.key) {
            require(state.data == seed.data && state.capacity == seed.capacity, "early write");
            before = true;
        } else {
            require(request >= 0 && !state.key && state.data == normal.data && state.capacity == normal.capacity,
                    "invalid final array");
            after = true;
        }
    }
    require(before && (after == (request >= 0)), "missing capacity publication point");
    bool recovered = false;
    for (uint32_t depth = 0; depth < 20; ++depth) {
        auto state = seed;
        interp::Options options;
        options.max_depth = depth;
        const auto result = plan.execute(state.storage(), request, options);
        if (result.status == complete.status) {
            require(depth >= 2 && state.data == normal.data, "depth recovery state");
            recovered = true;
            break;
        }
        require(result.status == 7 && state.data == seed.data && state.allocated == seed.allocated &&
                result.image == &plan.image(), "partial capacity change on depth failure");
    }
    require(recovered, "capacity call depth never recovered");
    std::cout << "PASS " << plan.target().name << " request=" << request << " budgets=" << complete.steps << '\n';
}

template<class F>
void reject(F action) {
    try {
        action();
    } catch (const metadata::ParseError& error) {
        require(error.status == 3 || error.status == 5, "unexpected metadata failure");
        return;
    } catch (const ir::Error& error) {
        require(error.status == 3 || error.status == 5, "unexpected IL failure");
        return;
    }
    throw std::runtime_error("accepted invalid capacity plan");
}

void mutations(const Module& core, const LinkedTarget& ensure, const LinkedTarget& setter) {
    auto other = ensure;
    other.arguments.declaring = {9};
    reject([&] { CapacityPlan plan(core, other, CapacityPlan::Entry::Ensure); });
    reject([&] { CapacityPlan plan(core, setter, CapacityPlan::Entry::Ensure); });
    other = setter;
    other.inherited = true;
    reject([&] { CapacityPlan plan(core, other, CapacityPlan::Entry::Set); });
    const auto edit = [&](const LinkedTarget& source, CapacityPlan::Entry entry, uint32_t offset,
                          uint8_t expected, uint8_t changed, bool run) {
        auto bytes = core.image.bytes;
        auto& value = bytes.at(source.method->il_offset + offset);
        require(value == expected, "unexpected baseline opcode or token");
        value = changed;
        const auto image = metadata::parse_image(bytes.data(), bytes.size());
        const Module module(image);
        const auto& method = image.methods.at((source.method->token & 0xffffffu) - 1);
        const CapacityPlan plan(module, {&image, &method, source.arguments}, entry);
        if (!run) return;
        State list{};
        const auto result = plan.execute(list.storage(), 0);
        require(result.status == 6 && result.method == plan.failure()->exception_helper() &&
                plan.failure()->parameter() == u"capacity", "ignored changed argument check");
    };
    // Invalid overload, invalid range helper, incompatible operand stack.
    reject([&] { edit(setter, CapacityPlan::Entry::Set, 0x3e, 0x7e, 0x7f, false); });
    reject([&] { edit(ensure, CapacityPlan::Entry::Ensure, 9, 0x76, 0x75, false); });
    reject([&] { edit(ensure, CapacityPlan::Entry::Ensure, 0, 3, 2, false); });
    // Change ldc.i4.0 to ldc.i4.1. Only this in-memory copy enters the
    // managed range helper on a request of zero.
    edit(ensure, CapacityPlan::Entry::Ensure, 1, 0x16, 0x17, true);
    std::cout << "PASS invalid capacity bindings rejected=6, changed lower bound executed\n";
}

void quotas(const CapacityPlan& ensure, const CapacityPlan& setter) {
    State state{{11, 23, 37}, 3, 3, 7, 17, 8, 13};
    ListArrayViews views;
    auto held = views.acquire(state.allocated);
    const auto denied = ensure.execute(state.storage(&views), 4);
    require(denied.status == 7 && denied.method == &setter.target() && denied.il_offset == 0x21 &&
            state.key == 17 && state.allocated == 8 && !held->detached, "borrowed capacity refunded early");
    ++state.limit;
    const auto grown = ensure.execute(state.storage(&views), 4);
    require(!grown.status && grown.value == 6 && state.allocated == 14 && held->detached &&
            held->retired == std::vector<int32_t>({11, 23, 37}), "incorrect retirement");
    held.reset();
    require(state.allocated == 11, "old view refund");
    require(!setter.execute(state.storage(&views), 3).status && state.allocated == 8 && state.version == 7,
            "explicit shrink failed");
    for (const auto* operation : {&ensure, &setter}) {
        const auto large = operation->execute(state.storage(&views), INT32_MAX);
        require(large.status == 7 && large.method == &setter.target() && large.il_offset == 0x21 &&
                state.capacity == 3 && state.allocated == 8 && state.version == 7, "large positive bound");
    }
    std::cout << "PASS quota, live view credit, recovery and VM-only Int32.MaxValue refusal\n";
}
}  // namespace

int main(int argc, char** argv) try {
    require(argc == 3, "expected layout.tsv CoreLib");
    std::ifstream input(argv[1]);
    uint32_t ensure_token, setter_token;
    require(bool(input >> ensure_token >> setter_token), "missing oracle methods");
    const auto image = read(argv[2]);
    const Module core(image);
    const auto binding = [&](uint32_t token) {
        const auto& method = image.methods.at((token & 0xffffffu) - 1);
        require(method.token == token, "wrong method token");
        return LinkedTarget{&image, &method, {{8}, {}}};
    };
    const CapacityPlan ensure(core, binding(ensure_token), CapacityPlan::Entry::Ensure);
    const CapacityPlan setter(core, binding(setter_token), CapacityPlan::Entry::Set);
    compare(ensure, setter, input);
    budgets(ensure, 9);
    budgets(setter, 8);
    budgets(ensure, -1);
    budgets(setter, -1);
    quotas(ensure, setter);
    mutations(core, binding(ensure_token), binding(setter_token));
    return 0;
} catch (const metadata::ParseError& e) {
    std::cerr << e.status << " metadata " << e.reason << '\n';
    return 1;
} catch (const ir::Error& e) {
    std::cerr << e.status << " IL " << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
