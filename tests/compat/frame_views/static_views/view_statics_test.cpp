#include "metadata/image.h"
#include "vm/typed/frame_map.h"

#include <array>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

namespace typed = novaclr::vm::typed;
namespace stack = novaclr::ir::stack;
using novaclr::ir::Error;
using typed::Kind;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Row {
    int32_t input, prime, stored, filtered, replaced, fresh;
};

// Logical int[] payload, excluding allocation metadata. Prime writes two
// and three cells. Store replaces the selected field with four cells.
constexpr int32_t seed_bytes = 4 * (2 + 3);
constexpr int32_t replaced_bytes = 4 * (4 + 3);

int32_t stored_bytes(int32_t input) {
    return (input & 1) ? replaced_bytes : 4 * (2 + 4);
}

typed::Plan compile(const typed::Image& image, const char* name) {
    const typed::Method* method = nullptr;
    check(novaclr::metadata::resolve_method(image, "StaticProbe", name, "i32(i32)", method) == 0 &&
          method, "missing probe method");
    auto plan = typed::compile(image, *method);
    check(plan.reference_statics, "probe does not use the shared image heap");
    return plan;
}

struct Probes {
    typed::Plan prime, store, filter, read, clear, live;
    explicit Probes(const typed::Image& image)
        : prime(compile(image, "Prime")), store(compile(image, "Store")), filter(compile(image, "Filter")),
          read(compile(image, "Read")), clear(compile(image, "Clear")), live(compile(image, "Live")) {}
};

int32_t invoke(const typed::Plan& plan, typed::StaticState& state, int32_t input,
               uint64_t budget = 100000, uint32_t depth = 64) {
    return typed::execute(plan, &input, 1, budget, depth, &state);
}

const typed::Function& entry(const typed::Plan& plan) {
    return plan.methods.at(plan.entry);
}

bool calls(const typed::Plan& plan, const typed::Instruction& operation, std::string_view name) {
    if (operation.op != 0x28) return false;
    const auto& binding = plan.calls.at(operation.operand);
    if (binding.builtin != typed::Builtin::None) return false;
    const auto found = plan.methods.find(binding.specialization ? binding.specialization : binding.method);
    return found != plan.methods.end() && found->second.method->name == name;
}

void check_maps(const Probes& probes) {
    const auto& prime = entry(probes.prime);
    unsigned openings = 0;
    for (uint32_t pc = 0; pc < prime.code.size(); ++pc) {
        if (!calls(probes.prime, prime.code[pc], "Open")) continue;
        const auto* point = prime.frame_map->point(pc);
        check(point != nullptr, "missing initialization frame");
        const auto& owner = point->slots.at(prime.frame_map->layout.stack_begin());
        check(owner.type.kind == Kind::SingleAddress && owner.slot.root == stack::Root::Interior,
              "initializer lost the floating element address");
        ++openings;
    }
    check(openings == 2, "missing closed initializer calls");
    for (const auto* plan : {&probes.store, &probes.filter}) {
        const auto& fn = entry(*plan);
        unsigned found = 0;
        for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
            if (!calls(*plan, fn.code[pc], plan == &probes.store ? "Deferred" : "Fault")) continue;
            const auto* point = fn.frame_map->point(pc);
            check(point != nullptr, "missing suspended frame");
            const auto base = fn.frame_map->layout.stack_begin();
            const auto& address = point->slots.at(base);
            check(address.type.kind == Kind::StaticReferenceAddress &&
                  address.slot.root == stack::Root::Interior && address.slot.lifetime == stack::Lifetime::External &&
                  address.slot.access == stack::Access::Writable, "wrong static slot projection");
            const auto& data = point->slots.at(base + 1);
            check(data.type.kind == Kind::Array && data.slot.root == stack::Root::Object,
                  "missing suspended array root");
            ++found;
        }
        check(found == 1, "missing suspended static write");
    }
}

template<class Work>
void joined(Work work) {
    std::exception_ptr failure;
    std::thread worker([&] {
        try {
            work();
        } catch (...) {
            failure = std::current_exception();
        }
    });
    worker.join();
    if (failure) std::rethrow_exception(failure);
}

void reject_depth(const typed::Plan& plan, typed::StaticState& state, int32_t input,
                  uint32_t limit, std::string_view target) {
    for (const auto& ins : entry(plan).code) {
        if (!calls(plan, ins, target)) continue;
        try {
            (void)invoke(plan, state, input, 100000, limit);
        } catch (const Error& error) {
            if (error.status != 7 || std::string_view(error.reason) != "call depth limit" ||
                error.token != entry(plan).method->token || error.il_offset != ins.il) throw;
            return;
        }
        throw std::runtime_error("shallow stack accepted");
    }
    throw std::runtime_error("missing expected depth refusal site");
}

void threads(const Probes& p, const Row& row) {
    typed::StaticState state;
    const auto x = row.input;
    const int32_t base = invoke(p.live, state, 0);
    const auto bytes = [&] { return invoke(p.live, state, 0) - base; };
    check(invoke(p.prime, state, x) == row.prime && bytes() == seed_bytes, "cold closure initialization");
    const auto keys = state.closed_keys.size();
    // Nested joins transfer exclusive execution. All owners are still alive
    // in the innermost worker. Its failed filter must leave no stack roots.
    joined([&] {
        check(invoke(p.read, state, x) == row.fresh && bytes() == seed_bytes, "inherited thread fields");
        check(invoke(p.prime, state, x) == row.prime && bytes() == 2 * seed_bytes, "lost first thread roots");
        reject_depth(p.store, state, x, 1, "Deferred");
        check(invoke(p.read, state, x) == row.prime && bytes() == 2 * seed_bytes, "partial static write");
        check(invoke(p.store, state, x, 100000, 2) == row.stored, "static store recovery");
        const int32_t shared = seed_bytes + stored_bytes(x);
        check(bytes() == shared, "wrong closure replaced");
        joined([&] {
            check(invoke(p.read, state, x) == row.fresh, "nested worker inherited fields");
            check(invoke(p.prime, state, x) == row.prime, "nested closure initialization");
            reject_depth(p.filter, state, x, 2, "Replace");
            check(invoke(p.read, state, x) == row.prime && bytes() == shared + seed_bytes,
                  "rejected filter retained a temporary or changed its destination");
        });
        check(invoke(p.read, state, x) == row.stored && bytes() == shared, "dead thread roots retained");
    });
    check(invoke(p.read, state, x) == row.prime && bytes() == seed_bytes && state.closed_keys.size() == keys,
          "thread exit affected another owner");
    check(invoke(p.filter, state, x, 100000, 3) == row.filtered, "filter or finally lost old cursor");
    check(invoke(p.read, state, x) == row.replaced && bytes() == replaced_bytes, "filter write lost");
    check(invoke(p.clear, state, x) == row.fresh && !bytes(), "last static owner still live");
}

// Execute every instruction prefix of a warmed plan. The instruction at
// which the budget runs out has not executed. Only the prefix after a
// completed stind.ref (or the filter's stsfld) may see the new array.
void prefixes(const Probes& p, const Row& row, bool filter) {
    const auto& plan = filter ? p.filter : p.store;
    const auto& fn = entry(plan);
    const auto x = row.input;
    typed::StaticState state;
    const auto base = invoke(p.live, state, 0);
    bool published = false;
    bool child = false;
    for (uint64_t budget = 0; budget < 512; ++budget) {
        check(invoke(p.prime, state, x) == row.prime, "warm-up mismatch");
        bool returned = false;
        bool at_write = false;
        try {
            const auto result = invoke(plan, state, x, budget, filter ? 3 : 2);
            check(result == (filter ? row.filtered : row.stored), "wrong exact-budget value");
            returned = true;
        } catch (const Error& error) {
            if (error.status != 7 || std::string_view(error.reason) != "typed instruction budget") throw;
            const auto& failed = plan.methods.at(error.token);
            bool matched = false;
            for (const auto& ins : failed.code) {
                if (ins.il != error.il_offset) continue;
                matched = true;
                if (failed.method->name == (filter ? "Replace" : "Deferred")) child = true;
                at_write = filter ? (failed.method->name == "Replace" && ins.op == 0x80)
                                  : (&failed == &fn && ins.op == 0x51);
                break;
            }
            check(matched, "missing budget instruction");
        }
        const auto expected = published ? (filter ? row.replaced : row.stored) : row.prime;
        const auto bytes = published ? (filter ? replaced_bytes : stored_bytes(x)) : seed_bytes;
        check(invoke(p.read, state, x) == expected, "static write committed at wrong instruction");
        check(invoke(p.live, state, 0) - base == bytes, "interrupted execution leaked array roots");
        if (at_write) {
            check(!published, "static write replayed");
            published = true;
        }
        if (returned) {
            check(published && child && budget > 1, "missing child or publish boundary");
            std::cout << "PASS " << fn.method->name << " x=" << x
                      << " rejected prefixes=" << budget << " exact budget=" << budget << '\n';
            return;
        }
    }
    throw std::runtime_error("fixture exceeded prefix bound");
}

void run(const typed::Image& image, const char* path) {
    const Probes probes(image);
    check_maps(probes);
    std::ifstream rows(path);
    for (const int32_t input : std::array<int32_t, 5>{0, 1, -1, INT32_MIN, INT32_MAX}) {
        Row row{};
        check((rows >> row.input >> row.prime >> row.stored >> row.filtered >> row.replaced >> row.fresh)
                  && row.input == input, "missing or shuffled reference row");
        threads(probes, row);
        if (input == 0 || input == 1) {
            prefixes(probes, row, false);
            prefixes(probes, row, true);
        }
    }
    rows >> std::ws;
    check(rows.eof(), "extra reference rows");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "expected ViewStatics.dll probe.tsv");
        std::ifstream file(argv[1], std::ios::binary);
        const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
        check(!file.bad() && !bytes.empty() && bytes.size() <= UINT32_MAX, "invalid DLL");
        run(novaclr::metadata::parse_image(bytes.data(), bytes.size()), argv[2]);
        std::cout << "PASS static slot roots, filter, finally, 10 worker exits and recovery\n";
        return 0;
    } catch (const novaclr::metadata::ParseError& error) {
        std::cerr << error.reason << '\n';
    } catch (const Error& error) {
        std::cerr << "status " << error.status << " method " << std::hex << error.token
                  << " IL_" << error.il_offset << ' ' << error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
