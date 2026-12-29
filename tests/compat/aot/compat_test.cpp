#include "aot/bridge.h"
#include "vm/managed_calls.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace novaclr;
using ir::Op;

void require(bool condition, const char* reason) {
    if (!condition) {
        throw std::runtime_error(reason);
    }
}

struct Sample {
    uint32_t arity;
    std::array<int32_t, 3> args;
    int32_t value;
    std::string exception;
};

using Key = std::pair<std::string, std::string>;
using Cases = std::map<Key, std::vector<Sample>>;

Cases read_oracle(const char* path) {
    std::ifstream file(path);
    require(file.good(), "cannot read reference");
    Cases cases;
    std::string type, name;
    while (file >> type) {
        Sample sample{};
        file >> name >> sample.arity >> sample.args[0] >> sample.args[1] >> sample.args[2]
             >> sample.value >> sample.exception;
        require(!file.fail() && sample.arity >= 1 && sample.arity <= 3, "invalid reference");
        cases[{type, name}].push_back(std::move(sample));
    }
    require(file.eof() && cases.size() == 50, "reference inventory changed");
    return cases;
}

struct Runner : aot::Plan {
    using Plan::Plan;
    uint32_t hits = 0;
    uint32_t token = 0;

    interp::Result invoke(const ir::Program& program, const Sample& sample, bool compiled,
                          uint64_t budget = 1000000) {
        hits = token = 0;
        on_aot = [](aot::Trace* user, uint32_t entered) noexcept {
            auto* run = static_cast<Runner*>(user);
            ++run->hits;
            run->token = entered;
        };
        auto opts = options();
        opts.budget = budget;
        auto result = interp::execute(program, sample.args.data(), sample.arity, opts);
        require(hits == (compiled ? 1u : 0u) &&
                (!compiled || token == program.functions.front().method->token), "wrong backend");
        return result;
    }
};

void compare(const interp::Result& reference, const interp::Result& actual) {
    require(reference.status == actual.status && reference.value == actual.value &&
            reference.method == actual.method && reference.il_offset == actual.il_offset &&
            reference.steps == actual.steps, "interpreter and AOT differ");
    if (reference.status) {
        require(reference.reason && actual.reason && std::string(reference.reason) == actual.reason,
                "fault type mismatch");
    }
}

struct Totals {
    size_t rows = 0;
    size_t exceptions = 0;
    size_t budgets = 0;
    size_t rejected = 0;
    size_t bad_images = 0;
    std::set<uint32_t> checked;
    std::set<uint32_t> conversions;
    std::set<uint32_t> members;
    size_t switches = 0;
};

void reject_bad_switch(const metadata::Image& image, const metadata::Method& method,
                       uint32_t il_offset, Totals& totals) {
    const auto start = method.il_offset + il_offset;
    require(image.bytes.at(start) == 0x45 && method.il_size >= il_offset + 9u,
            "unexpected switch encoding");
    // Change either the length to UINT32_MAX or the first destination to
    // end-of-table minus one, which lies inside the final switch operand.
    for (size_t field : {1u, 5u}) {
        auto bytes = image.bytes;
        std::fill_n(bytes.data() + start + field, 4, uint8_t{0xff});
        const auto corrupt = metadata::parse_image(bytes.data(), bytes.size());
        require(!aot::compatible(aot::generated(), corrupt), "stale DLL fingerprint");
        try {
            const auto& entry = corrupt.methods.at((method.token & 0xffffffu) - 1);
            ir::compile(corrupt, entry);
            throw std::runtime_error("invalid switch body accepted");
        } catch (const ir::Error& error) {
            require(error.status == 3 && error.token == method.token &&
                    error.il_offset == il_offset, "invalid switch diagnostic");
            ++totals.bad_images;
        }
    }
}

void test_manifest(const metadata::Image& image, const ir::Program& program,
                   const Sample& sample, Totals& totals) {
    const auto& function = program.functions.front();
    const auto& original = aot::generated();
    auto mutate = [&](auto change) {
        auto copy = original;
        auto method = std::find_if(copy.methods.begin(), copy.methods.end(),
            [&](const auto& item) { return item.token == function.method->token; });
        require(method != copy.methods.end(), "missing compiled entry");
        change(copy, *method);
        Runner rejected(image, program, copy);
        require(rejected.slots().size() == 1 && !rejected.slots()[0].entry &&
                rejected.slots()[0].reason == aot::Reason::Incompatible, "accepted tampered method");
        compare(interp::execute(program, sample.args.data(), sample.arity),
                rejected.invoke(program, sample, false));
        ++totals.rejected;
    };
    mutate([](auto& package, auto&) { package.sha256[0] ^= 1; });
    mutate([](auto& package, auto&) { package.ir_version = 1; });
    mutate([](auto&, auto& method) { method.name += "Changed"; });
    mutate([](auto&, auto& method) { method.signature = "i32()"; });
    mutate([](auto&, auto& method) { ++method.register_count; });
    mutate([](auto&, auto& method) { ++method.code.front().il_offset; });

    for (size_t pc = 0; pc < function.code.size(); ++pc) {
        const auto& ins = function.code[pc];
        switch (ins.op) {
        case Op::Switch: {
            const auto& targets = function.switches.at(ins.target);
            require(targets.size() == 8 && targets[1] == targets[6] && targets[0] != targets[1],
                    "switch shape changed");
            ++totals.switches;
            reject_bad_switch(image, *function.method, ins.il_offset, totals);
            mutate([&](auto&, auto& item) { ++item.code[pc].target; });
            mutate([](auto&, auto& item) { item.switches.clear(); });
            mutate([](auto&, auto& item) { item.switches.front().pop_back(); });
            mutate([](auto&, auto& item) {
                auto& table = item.switches.front();
                std::swap(table[0], table[1]);
            });
            mutate([](auto&, auto& item) { item.switches.front()[6] = item.switches.front()[0]; });
            mutate([](auto&, auto& item) { item.switches.front().back() = UINT32_MAX; });
            break;
        }
        case Op::Intrinsic:
            require((ins.target >> 24) == 0x0au, "intrinsic lost MemberRef");
            totals.members.insert(ins.target);
            mutate([&](auto&, auto& item) { ++item.code[pc].target; });
            mutate([&](auto&, auto& item) { ++item.code[pc].immediate; });
            mutate([&](auto&, auto& item) { ++item.code[pc].b; });
            break;
        case Op::Checked:
        case Op::Convert:
            (ins.op == Op::Checked ? totals.checked : totals.conversions).insert(ins.immediate);
            mutate([&](auto&, auto& item) { item.code[pc].immediate ^= 1u; });
            break;
        default:
            break;
        }
    }
}

metadata::Image load(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    require(file.good(), "cannot open DLL");
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(file), {});
    return metadata::parse_image(bytes.data(), bytes.size());
}

// A single-image AOT package cannot own an external method. Require
// explicit rejection before verifying the same row through the real graph.
void check_external(vm::typed::ModuleIndex& index, const metadata::Image& image,
                    const metadata::Image& runtime, const metadata::Image& core,
                    const metadata::Method& method, const std::vector<Sample>& rows, size_t& stops) {
    const auto arity = method.parameter_count;
    try {
        ir::compile(image, method);
        throw std::runtime_error("retired intrinsic compiled without its dependency");
    } catch (const ir::Error& error) {
        require(error.status == 5 && error.token == method.token && error.il_offset == arity &&
                image.bytes.at(method.il_offset + arity) == 0x28, "wrong missing dependency diagnostic");
    }
    const auto plan = index.compile(image, method, {&image, &runtime, &core});
    require(plan.calls.size() == 1 && plan.calls.begin()->second.builtin == vm::typed::Builtin::None &&
            plan.external.size() + plan.linked_calls.size() == 1, "expected a managed call");
    const auto& call = *plan.calls.begin();
    metadata::MemberIdentity ref;
    require(metadata::read_member_identity(image, call.first, ref) == 0, "missing wrapper MemberRef");
    if (!plan.external.empty()) {
        const auto& root = plan.external.at(call.first)->program().functions.front();
        require(root.image == &core && root.method->type == ref.type && root.method->name == ref.name,
                "wrong CoreLib scalar body");
    } else {
        const auto& root = plan.linked_calls.at(call.first)->root().function;
        require(root.origin == &core && root.method->type == ref.type && root.method->name == ref.name,
                "wrong CoreLib typed body");
    }
    for (const auto& sample : rows) {
        require(sample.arity == arity, "wrong managed arity");
        // Cover the argument loads, the call and the first CoreLib instruction.
        for (uint32_t limit = 0; limit <= arity + 1; ++limit) {
            try {
                vm::typed::execute(plan, sample.args.data(), arity, limit, 64);
                throw std::runtime_error("managed budget not enforced");
            } catch (const ir::Error& error) {
                require(error.status == 7, "managed budget error");
                if (limit <= arity)
                    require(error.token == method.token && error.il_offset == limit, "wrong local budget stop");
                else
                    require(error.image == &core && error.il_offset == 0, "wrong external budget stop");
                ++stops;
            }
        }
        try {
            const auto value = vm::typed::execute(plan, sample.args.data(), arity, 1000000, 64);
            require(sample.exception == "-" && sample.value == value, "managed result mismatch");
        } catch (const ir::Error& error) {
            require(error.status == 6 && error.image == &core && error.reason &&
                    sample.exception == error.reason && error.caller_image == &image &&
                    error.caller_token == method.token && error.caller_il == arity,
                    "managed error mismatch");
            const auto& origin = core.methods.at((error.token & 0xffffffu) - 1);
            require(origin.token == error.token && error.il_offset < origin.il_size &&
                    core.bytes.at(origin.il_offset + error.il_offset) == 0x7a, "not a CoreLib throw");
        }
    }
}

void run(const metadata::Image& image, const Cases& cases, const metadata::Image& runtime,
         const metadata::Image& core) {
    const auto& package = aot::generated();
    const std::set<std::string> migrated{
        "MathAbs", "MathSign", "MathMax", "MathMin", "MathClamp", "IntMin",
        "IntMax", "IntClamp", "IntAbs", "IntSign", "IntCopySign", "IntIsPow2"
    };
    vm::typed::ModuleIndex index;
    size_t managed_methods = 0, managed_rows = 0, managed_errors = 0, managed_stops = 0;
    require(package.ir_version == 2 && package.methods.size() + migrated.size() == cases.size() &&
            image.methods.size() == cases.size(), "unexpected package inventory");
    Totals totals;
    for (const auto& method : image.methods) {
        const auto& rows = cases.at({method.type, method.name});
        const auto n = method.parameter_count;
        require(n >= 1 && n <= 3 && rows.size() == (n == 1 ? 31u : n == 2 ? 961u : 2883u),
                "reference row count mismatch");
        if (method.type == "IntrinsicProbe" && migrated.count(method.name)) {
            require(std::none_of(package.methods.begin(), package.methods.end(),
                                 [&](const auto& item) { return item.token == method.token; }),
                    "external wrapper unexpectedly selected for single-image AOT");
            check_external(index, image, runtime, core, method, rows, managed_stops);
            ++managed_methods;
            managed_rows += rows.size();
            for (const auto& row : rows) managed_errors += row.exception != "-";
            continue;
        }
        const auto program = ir::compile(image, method);
        require(program.functions.size() == 1, "fixture gained a managed call");
        test_manifest(image, program, rows.front(), totals);
        Runner runner(image, program, package);
        require(runner.slots().front().reason == aot::Reason::Compiled, "unexpected fallback");
        for (const auto& sample : rows) {
            require(sample.arity == n, "wrong arity");
            const auto actual = runner.invoke(program, sample, true);
            const auto interpreted = interp::execute(program, sample.args.data(), n);
            const bool success = sample.exception == "-";
            const bool matches = success ? actual.status == 0 && actual.value == sample.value
                : actual.status == 6 && actual.method == &method && actual.reason &&
                  sample.exception == actual.reason;
            if (!matches) {
                std::fprintf(stderr, "%s(%d,%d,%d): expected %s %d, got %d %s %d IL %u\n",
                             method.name.c_str(), sample.args[0], sample.args[1], sample.args[2],
                             sample.exception.c_str(), sample.value, actual.status,
                             actual.reason ? actual.reason : "-", actual.value, actual.il_offset);
                throw std::runtime_error("managed oracle mismatch");
            }
            compare(interpreted, actual);
            ++totals.rows;
            if (!success) {
                ++totals.exceptions;
            }
            for (uint64_t limit = 0; limit < interpreted.steps; ++limit) {
                interp::Options opts;
                opts.budget = limit;
                const auto stopped = runner.invoke(program, sample, true, limit);
                require(stopped.status == 7 && stopped.steps == limit, "budget not enforced");
                compare(interp::execute(program, sample.args.data(), n, opts), stopped);
                ++totals.budgets;
            }
        }
    }
    std::printf("AOT v%u: %zu methods, %zu rows, %zu exceptions, %zu budget stops, "
                "%zu manifest rejections, %zu bad images, switch %zu, checked %zu, "
                "convert %zu, MemberRef %zu\n",
                package.ir_version, package.methods.size(), totals.rows, totals.exceptions, totals.budgets,
                totals.rejected, totals.bad_images, totals.switches, totals.checked.size(), totals.conversions.size(),
                totals.members.size());
    // Retired intrinsics must keep every wrapper and input in the oracle.
    require(totals.members.size() + managed_methods == 28 && totals.rows + managed_rows == 22134,
            "lost original MemberRef or oracle inputs");
    require(totals.switches == 1 && totals.checked.size() == 6 &&
            totals.conversions.size() == 14 && totals.members.size() == 16 &&
            totals.rows == 11408 && totals.exceptions == 2224, "insufficient opcode coverage");
    std::printf("CoreLib interpreter: %zu methods, %zu rows, %zu exceptions, %zu budget stops\n",
                managed_methods, managed_rows, managed_errors, managed_stops);
    require(managed_methods == migrated.size() && managed_rows == 10726 && managed_errors == 3186 &&
            managed_stops == 48515,
            "managed coverage changed");
}

}  // namespace

int main(int argc, char** argv) try {
    require(argc == 5, "expected DLL, reference, System.Runtime and CoreLib");
    run(load(argv[1]), read_oracle(argv[2]), load(argv[3]), load(argv[4]));
    return 0;
} catch (const novaclr::metadata::ParseError& error) {
    std::fprintf(stderr, "metadata %s file %zu\n", error.reason, error.offset);
    return 1;
} catch (const novaclr::ir::Error& error) {
    std::fprintf(stderr, "IR %s method %08x IL %u\n", error.reason, error.token, error.il_offset);
    return 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "compatibility: %s\n", error.what());
    return 1;
}
