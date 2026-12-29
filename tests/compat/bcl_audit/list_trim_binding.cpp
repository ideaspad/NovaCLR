#include "vm/typed/linked_list_add.h"
#include "vm/typed/linked_list_item.h"
#include "vm/typed/list_array_views.h"
#include "vm/typed/list_value.h"

#include "metadata/linked_generic.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;
using TrimPlan = LinkedListAdd;

void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

Image read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    require(file.good(), "missing assembly");
    std::vector<uint8_t> data{std::istreambuf_iterator<char>(file), {}};
    return metadata::parse_image(data.data(), data.size());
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

void compare(const TrimPlan& plan, std::istream& oracle) {
    uint32_t cases = 0, copied = 0, cleared = 0, retained = 0;
    State list{};
    while (oracle >> list.capacity) {
        oracle >> list.count >> list.version;
        list.allocated = list.capacity + 53;
        list.key = 39;
        list.data.resize(list.capacity);
        for (auto& word : list.data) oracle >> word;
        uint32_t capacity, count, version;
        bool same;
        require(bool(oracle >> capacity >> count >> version >> same), "missing oracle state");
        std::vector<int32_t> expected(capacity);
        for (auto& word : expected) oracle >> word;
        require(bool(oracle), "incomplete oracle array");
        const auto* original = list.data.data();
        TrimPlan::Trace trace;
        const auto result = plan.execute(list.storage(), 0, {}, &trace);
        require(!result.status && list.count == count && list.capacity == capacity &&
                list.version == version && list.data == expected && list.allocated == capacity + 53 &&
                list.key == (same ? 39u : 0u), "TrimExcess storage mismatch");
        if (same) {
            require(list.data.data() == original && !trace.used, "unchanged array was replaced");
            ++retained;
        } else if (capacity) {
            require(trace.used > 3 && trace.at(1).callee->name == "Copy" && trace.at(1).callee->parameter_count == 3 &&
                    std::string(trace.at(1).event) == "enter" && std::string(trace.at(trace.used - 2).event) == "return" &&
                    trace.at(trace.used - 2).callee == trace.at(1).callee, "missing managed copy");
            ++copied;
        } else {
            require(trace.used == 2 && list.data.empty(), "empty array release");
            ++cleared;
        }
        ++cases;
    }
    require(oracle.eof() && retained && cleared && copied, "incomplete trim oracle");
    std::cout << "PASS rows=" << cases << " retained=" << retained << " copied=" << copied
              << " released=" << cleared << '\n';
}

void workloads(const Module& core, const TrimPlan& trim, std::istream& input) {
    uint32_t add_token, clear_token;
    require(bool(input >> add_token >> clear_token), "missing storage methods");
    const auto target = [&](uint32_t token) {
        const auto& method = core.image.methods.at((token & 0xffffffu) - 1);
        require(method.token == token && method.type == trim.target().type, "invalid storage entry");
        return LinkedTarget{&core.image, &method, {{8}, {}}};
    };
    const TrimPlan add(core, target(add_token));
    const LinkedListItem clear(core, target(clear_token));
    require(clear.writes() && clear.target().name == "Clear", "expected List<Int32>.Clear");
    for (const std::string label : {"Fresh", "Refill", "TrimRefill"}) {
        std::string actual;
        require(bool(input >> actual) && actual == label, "storage case order");
        IntLists lists;
        uint32_t id = 0, steps = 0, allocations = 0, releases = 0, slots = 0, retained = 0;
        const auto step = [&](char op, int32_t item) {
            char action;
            int32_t value;
            uint32_t count, capacity, version;
            bool same;
            require(bool(input >> action >> value >> count >> capacity >> version >> same) &&
                    op == action && item == value && capacity <= 32, "unexpected storage operation");
            std::vector<int32_t> expected(capacity);
            for (auto& word : expected) input >> word;
            auto state = lists.add_storage(id);
            const auto old_capacity = state.capacity;
            const auto* original = state.data.data();
            // The array identity marker is cleared at a managed field store.
            state.array_key = 17;
            const auto result = op == 'A' ? add.execute(state, item) :
                                op == 'T' ? trim.execute(state, 0) : clear.execute_write(lists, id, 0, 0);
            require(input && !result.status && state.count == count && state.capacity == capacity &&
                    state.version == version && state.data == expected &&
                    state.array_key == (same ? 17u : 0u), "storage state or backing drift");
            if (same) {
                require(state.data.data() == original && state.capacity == old_capacity, "lost reused storage");
            } else {
                retained = retained - old_capacity + state.capacity;
                if (state.capacity) {
                    ++allocations;
                    slots += state.capacity;
                } else {
                    ++releases;
                }
            }
            require(state.allocated == retained, "wrong retained slot charge");
            ++steps;
        };
        for (int n = 0; n < 16; ++n) {
            if (!n || label == "Fresh") id = static_cast<uint32_t>(lists.materialize({}, true).bits);
            if (label != "Fresh") step('C', 0);
            if (label == "TrimRefill") step('T', 0);
            for (int i = 0; i < 32; ++i) step('A', 1 + n + i);
        }
        std::cout << "PASS " << label << " steps=" << steps << " positive_arrays=" << allocations
                  << " new_slots=" << slots << " zero_releases=" << releases
                  << " retained_slots=" << retained << '\n';
    }
    input >> std::ws;
    require(input.eof(), "unexpected storage rows");
}

void boundaries(const TrimPlan& plan) {
    const State seed{{11, 22, 33, 44, 55, 66}, 2, 6, UINT32_MAX, 11, 8};
    auto sample = seed;
    const auto total = plan.execute(sample.storage(), 0);
    require(!total.status && total.steps && sample.capacity == 2 && sample.allocated == 4, "trim baseline");
    bool old_seen = false, new_seen = false;
    for (uint64_t fuel = 0; fuel < total.steps; ++fuel) {
        auto list = seed;
        interp::Options options;
        options.budget = fuel;
        const auto failure = plan.execute(list.storage(), 0, options);
        require(failure.status == 7 && failure.steps == fuel && failure.method && failure.image &&
                failure.il_offset < failure.method->il_size && list.count == 2 &&
                list.version == UINT32_MAX && list.allocated == list.capacity + 2, "bad interrupted trim");
        if (list.key == seed.key) {
            require(list.data == seed.data && list.capacity == 6, "early publication");
            old_seen = true;
        } else {
            require(list.key == 0 && list.data == sample.data && list.capacity == 2, "partial publication");
            new_seen = true;
        }
    }
    require(old_seen && new_seen, "missing commit boundary");
    for (uint32_t depth = 0; depth < 2; ++depth) {
        auto list = seed;
        interp::Options options;
        options.max_depth = depth;
        require(plan.execute(list.storage(), 0, options).status == 7 && list.data == seed.data &&
                list.key == seed.key && list.allocated == 8, "missed depth limit");
    }

    auto list = seed;
    ListArrayViews views;
    auto span = views.acquire(list.allocated);
    list.limit = 9;
    const auto denied = plan.execute(list.storage(&views), 0);
    require(denied.status == 7 && denied.method && denied.method->name == "set_Capacity" &&
            denied.il_offset == 0x21 && !span->detached && list.data == seed.data &&
            list.key == seed.key && list.allocated == 8, "borrowed capacity incorrectly refunded");
    list.limit = 10;
    require(!plan.execute(list.storage(&views), 0).status && list.data == sample.data && span->detached &&
            span->retired == seed.data && list.allocated == 10 && list.version == seed.version, "borrowed trim");
    span->retired[0] = 999;
    require(list.data[0] == 11, "retired array still aliases list");
    span.reset();
    require(list.allocated == 4, "retired array not refunded");
    list.count = 0;
    span = views.acquire(list.allocated);
    list.limit = 4;
    require(!plan.execute(list.storage(&views), 0).status && list.data.empty() && list.allocated == 4 &&
            span->detached && span->retired == sample.data, "empty release lost borrowed storage");
    span.reset();
    require(list.allocated == 2, "last borrowed release");
    std::cout << "PASS budgets=" << total.steps << " depths=2 exact/short allocation, retired storage\n";
}

void provenance(const Module& core, const LinkedTarget& target) {
    auto wrong = target;
    wrong.arguments.declaring = {9};
    for (unsigned i = 0; i < 2; ++i) {
        try {
            if (i == 0) {
                const TrimPlan rejected(core, wrong, TrimPlan::Entry::Trim);
            } else {
                const TrimPlan rejected(core, target, TrimPlan::Entry::Add);
            }
            throw std::runtime_error("accepted wrong List<T> binding");
        } catch (const metadata::ParseError& error) {
            require(error.status == 5, "unexpected refusal");
        }
    }
    // Change only the binary64 operand in a private in-memory copy. The
    // new threshold should retain an array the original method shrank.
    Function fn;
    fn.method = target.method;
    fn.origin = target.image;
    decode(core, fn);
    const auto literal = std::find_if(fn.code.begin(), fn.code.end(),
                                      [](const Instruction& ins) { return ins.op == 0x23; });
    require(literal != fn.code.end(), "missing binary64 IL literal");
    auto bytes = core.image.bytes;
    const double fraction = 0.5;
    std::memcpy(bytes.data() + target.method->il_offset + literal->il + 1, &fraction, sizeof(fraction));
    const auto copy = metadata::parse_image(bytes.data(), bytes.size());
    const Module module(copy);
    const auto& method = copy.methods.at((target.method->token & 0xffffffu) - 1);
    const TrimPlan altered(module, {&copy, &method, target.arguments}, TrimPlan::Entry::Trim);
    State list{{1, 2, 3, 4, 5, 6}, 3, 6, 10, 7, 6};
    require(!altered.execute(list.storage(), 0).status && list.capacity == 6 && list.key == 7,
            "ignored managed threshold");
    const auto& methods = core.image.methods;
    const auto cctor = std::find_if(methods.begin(), methods.end(), [&](const Method& candidate) {
        return candidate.type == target.method->type && candidate.name == ".cctor";
    });
    require(cctor != methods.end() && core.image.bytes.at(cctor->il_offset) == 0x16, "missing empty array seed");
    bytes = core.image.bytes;
    bytes[cctor->il_offset] = 0x17; // A new T[1] cannot use the zero-length projection.
    const auto nonempty = metadata::parse_image(bytes.data(), bytes.size());
    const Module other(nonempty);
    const auto& entry = nonempty.methods.at((target.method->token & 0xffffffu) - 1);
    try {
        const TrimPlan unsupported(other, {&nonempty, &entry, target.arguments}, TrimPlan::Entry::Trim);
        throw std::runtime_error("accepted nonempty list initializer");
    } catch (const metadata::ParseError& error) {
        require(error.status == 5, "wrong initializer refusal");
    }
    std::cout << "PASS wrong type, entry and initializer rejected, altered literal followed IL\n";
}
}  // namespace

int main(int argc, char** argv) try {
    require(argc == 7, "expected layout.tsv Caller.dll CoreLib Collections Runtime storage.tsv");
    std::ifstream oracle(argv[1]);
    uint32_t reference, target;
    require(bool(oracle >> reference >> target), "missing oracle method");
    const auto source = read(argv[2]), implementation = read(argv[3]);
    const auto collections = read(argv[4]), runtime = read(argv[5]);
    const Module caller(source), core(implementation);
    metadata::AssemblyCatalog catalog;
    for (const auto* image : {&source, &implementation, &collections, &runtime}) {
        const metadata::PeView pe(image->bytes);
        catalog.add_view(pe, metadata::Tables(pe));
    }
    const auto closed = metadata::close_instance_hierarchy(caller.pe, caller.tables, reference,
        core.pe, core.tables, {}, {}, catalog);
    require(closed.method_token == target && closed.target_mvid == implementation.mvid &&
            closed.declaring_arguments.size() == 1 &&
            closed.declaring_arguments.front().kind == metadata::ElementType::I4 &&
            closed.arguments.empty(), "wrong closure");
    const auto& method = implementation.methods.at((target & 0xffffffu) - 1);
    const LinkedTarget binding{&implementation, &method, {{8}, {}}};
    const TrimPlan plan(core, binding, TrimPlan::Entry::Trim);
    compare(plan, oracle);
    std::ifstream storage(argv[6]);
    workloads(core, plan, storage);
    boundaries(plan);
    provenance(core, binding);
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

