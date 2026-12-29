#ifndef NOVACLR_TESTS_AOT_WIDE_LOCALS_CASES_H
#define NOVACLR_TESTS_AOT_WIDE_LOCALS_CASES_H

#include "aot/bridge.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace novaclr;
using ir::Op;

constexpr unsigned root_count = 22;
constexpr unsigned rows_per_root = 81;

void check(bool condition, int line) {
    if (condition) return;
    std::fprintf(stderr, "wide local assertion failed at line %d\n", line);
    std::exit(1);
}
#define CHECK(expr) check(static_cast<bool>(expr), __LINE__)

struct TracePlan : aot::Plan {
    using Plan::Plan;
    std::array<uint32_t, 9> path{};
    unsigned frames = 0;
    unsigned hits = 0;
    unsigned polls = 0;
    unsigned mask = 0;

    interp::Options reset(uint64_t budget = 1000000) {
        frames = hits = polls = mask = 0;
        path.fill(0);
        on_aot = [](aot::Trace* trace, uint32_t token) noexcept {
            auto& plan = *static_cast<TracePlan*>(trace);
            CHECK(plan.frames && plan.path[plan.frames - 1] == token);
            const auto bit = 1u << (plan.frames - 1);
            CHECK(!(plan.mask & bit));
            plan.mask |= bit;
            ++plan.hits;
        };
        auto opts = options();
        opts.budget = budget;
        opts.on_enter = [](void* user, const metadata::Method& method, uint32_t) noexcept {
            auto& plan = *static_cast<TracePlan*>(static_cast<aot::Trace*>(user));
            CHECK(plan.frames < plan.path.size());
            plan.path[plan.frames++] = method.token;
        };
        opts.on_safepoint = [](void* user, const metadata::Method&, const ir::Instruction&, uint32_t) noexcept {
            ++static_cast<TracePlan*>(static_cast<aot::Trace*>(user))->polls;
        };
        return opts;
    }
};

struct Totals {
    unsigned rows = 0;
    unsigned hits = 0;
    unsigned interpreted = 0;
    unsigned budgets = 0;
    unsigned overflow = 0;
    unsigned divide = 0;
};

void same(const interp::Result& expected, const interp::Result& actual) {
    CHECK(expected.status == actual.status && expected.steps == actual.steps);
    CHECK(expected.value == actual.value && expected.method == actual.method);
    CHECK(expected.image == actual.image && expected.il_offset == actual.il_offset);
    if (expected.status) {
        CHECK(expected.reason && actual.reason && std::string(expected.reason) == actual.reason);
    }
}

// Change a high-word address or the rule for obtaining the high word.
// All ordinary registers and tokens still match.
aot::Package changed(const ir::Function& root, Op op) {
    auto package = aot::generated();
    for (auto& item : package.methods) {
        if (item.token != root.method->token) continue;
        for (auto& ins : item.code) {
            if (ins.op == op) {
                if (op == Op::Shl || op == Op::Shr || op == Op::ShrUn) {
                    ins.immediate = ir::wide_operands(ir::Extension::Signed64, ir::Extension::None);
                } else if (op == Op::Add || op == Op::Checked) {
                    if (!ir::has_wide_operands(ins)) continue;
                    // Corrupt the right proof or replace the checked opcode.
                    using ir::Extension;
                    ins.immediate = op == Op::Add ? ir::wide_operands(Extension::Pair64, Extension::Signed64)
                                                  : ir::wide_operands(Extension::Pair64, Extension::Pair64, 0xd6);
                } else if (op == Op::Clt) {
                    if (!ir::has_wide_operands(ins)) continue;
                    ins.immediate = ir::wide_operands(ir::Extension::Signed64, ir::Extension::Signed64);
                } else if (op == Op::Blt || op == Op::CltUn) {
                    if (!ir::has_wide_operands(ins)) continue;
                    const auto left = op == Op::Blt ? ir::Extension::Signed64 : ir::Extension::Unsigned64;
                    ins.immediate = ir::wide_operands(left, ir::Extension::Signed64);
                } else if (op == Op::Convert) {
                    if (ins.immediate != ir::wide_operands(ir::Extension::Unsigned64, ir::Extension::None, 0x6e)) {
                        continue;
                    }
                    ins.immediate = 0x6e;
                } else if (op == Op::Neg) {
                    ins.immediate = ir::wide_operands(ir::Extension::Signed64, ir::Extension::None);
                } else {
                    ++ins.b;
                }
                return package;
            }
        }
    }
    CHECK(false);
    return package;
}

using BudgetTrace = void (*)(uint64_t, const interp::Result&, const TracePlan&);

// Both targets verify the same generated slots against the scalar interpreter.
// A native host caller can additionally compare its own cached graph.
template<class Bind>
void run_method(const metadata::Image& image, std::ifstream& oracle, Totals& total,
                Bind bind, BudgetTrace trace_budget = nullptr) {
    std::string tag, name;
    uint32_t token = 0;
    CHECK(oracle >> tag >> std::hex >> token >> std::dec >> name);
    CHECK(tag == "token");
    const auto& method = image.methods.at((token & 0xffffffu) - 1);
    CHECK(method.token == token && method.type == "Wide" && method.name == name);
    auto observe = bind(method);

    const auto program = ir::compile(image, method);
    const auto copied = ir::compile(image, method, ir::Optimization::CopyPropagation);
    const auto reduced = ir::compile(image, method, ir::Optimization::RedundantConstants);
    const auto& root = program.functions.front();
    const bool magnitude = name == "Magnitude";
    const bool choice = name == "SelectSigned" || name == "SelectUnsigned";
    const bool compare = name == "CompareSigned" || name == "CompareUnsigned";
    const bool sum = name == "SumSigned" || name == "SumChecked";
    const bool shift = name == "ShiftSigned" || name == "ShiftChecked" || name == "ShiftLeft";
    const bool call = name == "CallShift" || name == "CallChecked" || name == "CallCompare";
    const bool stack_only = compare || name == "CallChecked" || name == "CallCompare";
    const bool chain = call || name == "Signed" || magnitude || name == "SelectSigned" ||
                       name == "CompareSigned" || name == "SumSigned" || name == "ShiftSigned";
    CHECK(!program.linked && program.functions.size() == (chain ? 3u : 1u));
    CHECK((stack_only ? method.local_count == 0 : !method.locals_i32) && ir::is_valid_frame(root));
    std::set<uint32_t> highs;
    for (const auto& ins : root.code) {
        if (ins.op != Op::LoadWideLocal && ins.op != Op::StoreWideLocal) continue;
        CHECK(ins.b >= root.register_count && ins.b < root.register_count + root.high_words());
        highs.insert(ins.b);
    }
    CHECK(highs.size() == (stack_only ? 0u : (name == "Mixed" ? 2u : 1u)));

    const auto consumer = name == "CallShift" ? Op::Shr : (name == "CallChecked" ? Op::Checked : Op::Clt);
    if (call) {
        using ir::Extension;
        // The selected pair stays below both arguments. Its right operand
        // can be the masked result, a shifted pair or a sign extension.
        const auto arg = std::find_if(root.code.begin(), root.code.end(),
            [](const ir::Instruction& ins) { return ins.op == Op::Call; });
        const auto slot = root.frame.stack_begin() + (name == "CallShift" ? 1u : 0u);
        CHECK(arg != root.code.end() && arg->b == 2 && arg->a == slot + 1 && arg->dst == arg->a);
        const auto op = std::find_if(arg + 1, root.code.end(),
            [consumer](const ir::Instruction& ins) { return ins.op == consumer; });
        const auto right = name == "CallShift" ? Extension::None :
                           (name == "CallChecked" ? Extension::Pair64 : Extension::Signed64);
        CHECK(op != root.code.end() && op->a == slot && op->b == slot + 1);
        CHECK(op->immediate == ir::wide_operands(Extension::Pair64, right, name == "CallChecked" ? 0xd8 : 0));
    }

    const auto movement = name == "ShiftSigned" ? Op::Shr : (name == "ShiftChecked" ? Op::ShrUn : Op::Shl);
    if (shift) {
        // The selected value is above a live accumulator. Its count is a
        // separate I4, either a literal or an expression containing a mask.
        const auto it = std::find_if(root.code.begin(), root.code.end(),
            [movement](const ir::Instruction& ins) { return ins.op == movement; });
        CHECK(it != root.code.end() && it->a == root.frame.stack_begin() + 1);
        CHECK(it->immediate == ir::wide_operands(ir::Extension::Pair64, ir::Extension::None));
    }
    const auto addition = name == "SumSigned" ? Op::Add : Op::Checked;
    if (sum) {
        using ir::Extension;
        const auto operands = ir::wide_operands(Extension::Pair64, Extension::Pair64, addition == Op::Add ? 0 : 0xd7);
        CHECK(std::any_of(root.code.begin(), root.code.end(), [=](const ir::Instruction& ins) {
            return ins.op == addition && ins.immediate == operands;
        }));
    }
    const auto comparison = name == "CompareSigned" ? Op::Blt : Op::CltUn;
    if (compare) {
        // A call result is live below the signed comparison. The unsigned
        // case uses clt.un and returns its I4 result directly.
        const auto left = name == "CompareSigned" ? ir::Extension::Signed64 : ir::Extension::Unsigned64;
        const auto where = std::find_if(root.code.begin(), root.code.end(),
            [comparison](const ir::Instruction& ins) {
                return ins.op == comparison && ir::has_wide_operands(ins);
            });
        CHECK(where != root.code.end() && where->immediate == ir::wide_operands(left, ir::Extension::Pair64));
        CHECK(root.high_words() == (name == "CompareSigned" ? 3u : 2u));
    }
    if (choice) {
        // Distinguish lazy extension from a conversion that writes both
        // words before stloc.0. The shifted arm already provides a pair.
        bool signed_arm = false, unsigned_arm = false, pair_store = false;
        for (const auto& ins : root.code) {
            if (ins.op == Op::StoreWideLocal) {
                pair_store = ins.immediate == static_cast<uint32_t>(ir::Extension::Pair64);
                break;
            }
            if (ins.op != Op::Convert) continue;
            signed_arm |= ins.immediate == ir::wide_operands(ir::Extension::Signed64, ir::Extension::None, 0x6a);
            unsigned_arm |= ins.immediate == ir::wide_operands(ir::Extension::Unsigned64, ir::Extension::None, 0x6e);
        }
        CHECK(pair_store && unsigned_arm && signed_arm == (name == "SelectSigned"));
    }

    if (magnitude || name == "CheckedMagnitude") {
        // Check the C# fixture really branches on the full I8. Unchecked
        // negation and checked subtraction from zero must remain distinct.
        bool branch = false, negate = false, checked_subtract = false;
        for (const auto& ins : root.code) {
            if (!ir::has_wide_operands(ins)) continue;
            branch |= ins.op == Op::Bge || ins.op == Op::Blt;
            negate |= ins.op == Op::Neg &&
                ins.immediate == ir::wide_operands(ir::Extension::Pair64, ir::Extension::None);
            checked_subtract |= ins.op == Op::Checked && (ins.immediate & 0xffu) == 0xda;
        }
        CHECK(branch && negate == magnitude && checked_subtract != magnitude);
    }

    TracePlan compiled(image, program, aot::generated());
    const auto mismatch = choice || compare || sum || shift || call ? Op::Convert : (magnitude ? Op::Neg : Op::StoreWideLocal);
    TracePlan fallback(image, program, changed(root, mismatch));
    TracePlan plain(image, program, aot::generated());
    using aot::Reason;
    CHECK(compiled.slots()[0].reason == Reason::Compiled);
    CHECK(fallback.slots()[0].reason == Reason::Incompatible);
    const auto second = call ? consumer : (shift ? movement : (compare ? comparison :
                        (sum ? addition : Op::LoadWideLocal)));
    CHECK(aot::Plan(image, program, changed(root, second)).slots()[0].reason == Reason::Incompatible);
    if (chain) {
        CHECK(program.functions[1].method->name == "Hop" && compiled.slots()[1].reason == Reason::Missing);
        CHECK(program.functions[2].method->name == "Leaf" && compiled.slots()[2].reason == Reason::Compiled);
    }

    for (unsigned row = 0; row < rows_per_root; ++row) {
        int32_t args[2]{};
        std::string label, expected;
        CHECK(oracle >> label >> args[0] >> args[1] >> expected);
        CHECK(label == name);
        const bool overflow = expected == "System.OverflowException";
        const bool divide = expected == "System.DivideByZeroException";
        if (magnitude) CHECK(!overflow && !divide);
        if (name == "CheckedMagnitude") CHECK(overflow == (args[0] == INT32_MIN && args[1] == 0));
        total.overflow += overflow;
        total.divide += divide;
        const int32_t status = overflow || divide ? 6 : 0;
        const auto baseline = interp::execute(program, args, 2);
        CHECK(baseline.status == status && baseline.steps > 0 && baseline.steps < 1000);
        if (status) {
            CHECK(baseline.reason && expected == baseline.reason && baseline.method == &method);
        } else {
            CHECK(std::stoi(expected) == baseline.value);
        }
        same(baseline, interp::execute(copied, args, 2));
        same(baseline, interp::execute(reduced, args, 2));

        const auto rounds = name == "Signed" ? (static_cast<uint32_t>(args[1]) & 3u) + 1
                                             : (name == "CallShift" ? 3u : static_cast<unsigned>(chain));
        same(baseline, interp::execute(program, args, 2, compiled.reset()));
        CHECK(compiled.frames == 1 + rounds * 2 && compiled.hits == 1 + rounds);
        same(baseline, interp::execute(program, args, 2, fallback.reset()));
        CHECK(fallback.frames == compiled.frames && fallback.hits == rounds);
        CHECK(fallback.path == compiled.path && fallback.mask + 1 == compiled.mask);
        observe(args, baseline, compiled, fallback);
        total.hits += compiled.hits;
        total.interpreted += compiled.frames - compiled.hits;
        ++total.rows;

        for (uint64_t budget = 0; budget <= baseline.steps; ++budget) {
            auto reference = plain.reset(budget);
            reference.select = nullptr;
            const auto interpreted = interp::execute(program, args, 2, reference);
            const auto actual = interp::execute(program, args, 2, compiled.reset(budget));
            same(interpreted, actual);
            CHECK(!plain.hits && plain.path == compiled.path && plain.polls == compiled.polls);
            CHECK(compiled.mask == (((1u << compiled.frames) - 1) & 0x155u));
            if (budget < baseline.steps) CHECK(actual.status == 7 && actual.steps == budget);
            if (trace_budget) trace_budget(budget, actual, compiled);
            ++total.budgets;
        }
    }
}

void reject(const metadata::Image& image, const metadata::Method& entry, uint32_t il, const char* reason) {
    try {
        (void)ir::compile(image, entry);
        CHECK(false);
    } catch (const ir::Error& error) {
        CHECK(error.status == 5 && error.token == entry.token && error.il_offset == il);
        CHECK(error.reason && std::string(error.reason) == reason);
    }
}

void check_store_join(const metadata::Image& image) {
    const metadata::Method* entry = nullptr;
    CHECK(!metadata::resolve_method(image, "Wide", "SelectSigned", "i32(i32,i32)", entry));
    const auto index = (entry->token & 0xffffffu) - 1;
    // The short arm reaches stloc.0 first. Its block has already been
    // lowered when the longer signed arm arrives and changes the proof.
    const uint8_t code[] = {
        0x02, 0x2c, 6, 0x2b, 0, 0x03, 0x6a, 0x2b, 2, 0x03, 0x6e,
        0x0a, 0x06, 0x1f, 32, 0x63, 0x69
    };
    CHECK(entry->il_size > sizeof(code));
    auto data = image.bytes;
    auto* first = data.data() + entry->il_offset;
    std::copy(std::begin(code), std::end(code), first);
    std::fill(first + sizeof(code), first + entry->il_size - 1, uint8_t{0});
    first[entry->il_size - 1] = 0x2a;
    const auto late = metadata::parse_image(data.data(), data.size());
    for (auto mode : {ir::Optimization::None, ir::Optimization::CopyPropagation,
                      ir::Optimization::RedundantConstants}) {
        const auto program = ir::compile(late, late.methods.at(index), mode);
        for (int32_t x : {0, 1}) {
            const int32_t args[] = {x, -1};
            const auto result = interp::execute(program, args, 2);
            CHECK(!result.status && result.value == -x);
        }
    }

    // Neither a raw I4 nor a native int may borrow the complete high
    // word written by the other arm, even on a 64-bit target.
    for (const auto opcode : {0x00, 0xd3}) {
        first[6] = static_cast<uint8_t>(opcode);
        const auto wrong = metadata::parse_image(data.data(), data.size());
        reject(wrong, wrong.methods.at(index), 11, "incompatible wide stack at join");
    }
}

void check_compare_join(const metadata::Image& image) {
    const metadata::Method* entry = nullptr;
    CHECK(!metadata::resolve_method(image, "Wide", "CompareSigned", "i32(i32,i32)", entry));
    const auto index = (entry->token & 0xffffffu) - 1;
    // A delayed signed arm arrives after the unsigned arm has reached
    // clt. The comparison must retain the sign rule of its left input.
    const uint8_t code[] = {
        0x02, 0x6a, 0x02, 0x2c, 6, 0x2b, 0, 0x03, 0x6a, 0x2b, 2, 0x03, 0x6e, 0xfe, 4
    };
    CHECK(entry->il_size > sizeof(code));
    auto data = image.bytes;
    auto* first = data.data() + entry->il_offset;
    std::copy(std::begin(code), std::end(code), first);
    std::fill(first + sizeof(code), first + entry->il_size - 1, uint8_t{0});
    first[entry->il_size - 1] = 0x2a;
    const auto late = metadata::parse_image(data.data(), data.size());
    for (auto mode : {ir::Optimization::None, ir::Optimization::CopyPropagation,
                      ir::Optimization::RedundantConstants}) {
        const auto program = ir::compile(late, late.methods.at(index), mode);
        for (int32_t x : {0, 1}) {
            const int32_t args[] = {x, -1};
            const auto result = interp::execute(program, args, 2);
            CHECK(!result.status && result.value == 1 - x);
        }
    }
    // Reuse the delayed arm with add.ovf.un. A late change of the
    // right extension must leave the checked opcode and fault site intact.
    first[13] = 0xd7;
    first[14] = 0x69;
    const auto checked = metadata::parse_image(data.data(), data.size());
    for (auto mode : {ir::Optimization::None, ir::Optimization::CopyPropagation,
                      ir::Optimization::RedundantConstants}) {
        const auto program = ir::compile(checked, checked.methods.at(index), mode);
        const int32_t projected[] = {0, -1};
        const auto full = interp::execute(program, projected, 2);
        CHECK(!full.status && full.value == -1);
        const int32_t signed_arm[] = {1, -1};
        const auto overflow = interp::execute(program, signed_arm, 2);
        CHECK(overflow.status == 6 && overflow.il_offset == 13 && overflow.reason &&
              std::string(overflow.reason) == "System.OverflowException");
    }
    // A shift count must remain an I4 even if both arms provide I8.
    first[13] = 0x62;
    const auto shift = metadata::parse_image(data.data(), data.size());
    reject(shift, shift.methods.at(index), 12, "incompatible wide operands");
    first[13] = 0xfe;
    first[14] = 4;
    for (const auto opcode : {0x00, 0xd3}) {
        first[8] = static_cast<uint8_t>(opcode);
        const auto wrong = metadata::parse_image(data.data(), data.size());
        reject(wrong, wrong.methods.at(index), 13, "incompatible wide stack at join");
    }

    // Materializing the right operand cannot repair different implicit
    // extension rules for the left operand.
    const uint8_t both[] = {
        0x02, 0x2c, 6, 0x02, 0x6a, 0x03, 0x6a, 0x2b, 4, 0x02, 0x6e, 0x03, 0x6e
    };
    std::copy(std::begin(both), std::end(both), first);
    const auto wrong = metadata::parse_image(data.data(), data.size());
    reject(wrong, wrong.methods.at(index), 13, "incompatible wide stack at join");
}

void check_storage(const metadata::Image& image) {
    check_compare_join(image);
    check_store_join(image);
    const auto& method = image.methods.front();
    CHECK(method.name == "Signed" && method.init_locals);
    const auto start = method.il_offset;
    CHECK(image.bytes.at(start) == 2 && image.bytes.at(start + 1) == 0x6a && image.bytes.at(start + 2) == 0x0a);
    // An I4 or native int cannot be stored into I8 even on a 64-bit host.
    for (const auto opcode : {0x00, 0xd3}) {
        auto data = image.bytes;
        data[start + 1] = static_cast<uint8_t>(opcode);
        const auto wrong = metadata::parse_image(data.data(), data.size());
        reject(wrong, wrong.methods.front(), 2, "expected I8 for wide local");
    }

    // Discard the initial I8 instead of writing it. With InitLocals the
    // first read must see both zero words. Without it the read is invalid.
    auto data = image.bytes;
    data[start + 2] = 0x26;
    const auto cleared = metadata::parse_image(data.data(), data.size());
    const auto initial = ir::compile(cleared, cleared.methods.front());
    const auto original = ir::compile(image, method);
    const int32_t args[] = {0, 3};
    const auto a = interp::execute(initial, args, 2);
    const auto b = interp::execute(original, args, 2);
    CHECK(!a.status && a.value == b.value && a.steps == b.steps);
    CHECK((data.at(method.body_offset) & 0x10u) != 0);
    data[method.body_offset] &= 0xefu;
    const auto unassigned = metadata::parse_image(data.data(), data.size());
    reject(unassigned, unassigned.methods.front(), 7, "read of unassigned IL local");
    const metadata::Method* floating = nullptr;
    CHECK(!metadata::resolve_method(image, "Wide", "Float", "i32(i32,i32)", floating));
    reject(image, *floating, 0, "unsupported scalar integer type");
}

}  // namespace

#endif
