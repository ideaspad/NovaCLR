#include "prepare/plan_graph.h"

#include "il/decode.h"
#include "interp/slot_machine.h"
#include "runtime/call_driver.h"
#include "vm/static_state.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace {

using namespace novaclr;
using namespace novaclr::prepare;
using Id = std::uint32_t;

void check(bool value, const char* why) {
    if (!value) throw std::runtime_error(why);
}

template<class Run>
Failure rejects(Error code, Run run) {
    try {
        run();
    } catch (const Failure& error) {
        if (error.code != code) throw;
        check(!error.steps, "preflight ran user code");
        return error;
    }
    throw std::runtime_error("missing rejection");
}

void write_u32(std::uint8_t* out, Id value) {
    for (unsigned i = 0; i < 4; ++i) {
        out[i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
}

void lengths() {
    using ir::Fact;
    using ir::FactKind;
    const auto array_count = [](Id i) { return i ? 8u : 0x1du; };
    const auto arguments = [&](Id array, Id count) {
        std::vector<Fact> facts{{FactKind::Array, array}, {FactKind::I32, count}};
        detail::rebase_lengths(facts, array_count);
        return facts;
    };
    auto facts = arguments(3, 3);
    check(facts[0].length_key == 1 && facts[1].length_key == 1, "missing entry equality");
    check(ir::meet_facts(facts, arguments(0, 0)) && facts[0].length_key == 1 &&
          facts[1].length_key == 1, "equal incoming lengths lost");
    check(ir::meet_facts(facts, arguments(3, 4)) && !facts[0].length_key && !facts[1].length_key,
          "mixed lengths retained an invalid equality");
    check(!arguments(UINT32_MAX, UINT32_MAX)[1].length_key, "negative length");
    facts = arguments(0, 0);
    detail::rebase_lengths(facts, [](Id) { return 0x1cu; });
    check(!facts[0].length_key && !facts[1].length_key, "object parameter used as a vector");
    facts = {{FactKind::NativeLength, 0, 0, 0, 1, 2}};
    detail::rebase_lengths(facts, array_count);
    check(facts[0] == Fact{}, "foreign symbolic length survived a call");

    // Canonical order_key rebasing for string/array/field bounds across callers.
    const auto string_index = [](Id i) { return i ? 8u : 0x0eu; };
    std::vector<Fact> caller_a{{FactKind::NonNull, 0, 0, 0, 0, 10},
                               {FactKind::I32AtLeast, 0, 0, 0, 0, 4}};
    std::vector<Fact> caller_b{{FactKind::NonNull, 0, 0, 0, 0, 99},
                               {FactKind::I32AtLeast, 0, 0, 0, 0, 5}};
    detail::rebase_lengths(caller_a, string_index);
    detail::rebase_lengths(caller_b, string_index);
    check(caller_a[0].order_key == 2 && caller_a[1].order_key == 1 &&
          caller_b[0].order_key == 2 && caller_b[1].order_key == 1,
          "string order keys did not rebase canonically");
    check(!ir::meet_facts(caller_a, caller_b) &&
          caller_a[0].order_key == 2 && caller_a[1].order_key == 1,
          "canonical order keys disagreed across callers");
    // A single eligible slot drops order_key and clears any stale NonNull::bits.
    std::vector<Fact> orphan{{FactKind::NonNull, 42, 0, 0, 0, 7}, {FactKind::Unknown}};
    detail::rebase_lengths(orphan, [](Id i) { return i ? 8u : 0x12u; });
    check(!orphan[0].order_key && !orphan[0].bits, "stale NonNull field id survived");
    // Ordinary class NonNull with field id + BelowUnsigned preserves order_key and field id.
    std::vector<Fact> class_field{{FactKind::NonNull, 17, 0, 0, 0, 8},
                                  {FactKind::BelowUnsigned, 16, 0, 0, 0, 3}};
    detail::rebase_lengths(class_field, [](Id i) { return i ? 9u : 0x12u; });
    check(class_field[0].order_key == 2 && class_field[0].bits == 17 &&
          class_field[1].order_key == 1, "class field order key lost");
    // Ordinary class NonNull without a field id is ineligible.
    std::vector<Fact> class_no_field{{FactKind::NonNull, 0, 0, 0, 0, 8},
                                     {FactKind::I32, 1, 0, 0, 0, 3}};
    detail::rebase_lengths(class_no_field, [](Id i) { return i ? 8u : 0x12u; });
    check(!class_no_field[0].order_key && !class_no_field[1].order_key,
          "class without field id retained order key");
    // StringLiteral + I32 preserves canonical order.
    std::vector<Fact> literal{{FactKind::StringLiteral, 5, 0, 0, 0, 9},
                              {FactKind::I32, 2, 0, 0, 0, 4}};
    detail::rebase_lengths(literal, string_index);
    check(literal[0].order_key == 2 && literal[1].order_key == 1,
          "string literal order key lost");
    // Arity above 16 drops order keys and clears NonNull::bits.
    std::vector<Fact> wide(17, Fact{FactKind::I32, 0, 0, 0, 0, 1});
    wide[0] = Fact{FactKind::NonNull, 55, 0, 0, 0, 2};
    detail::rebase_lengths(wide, [](Id i) { return i ? 8u : 0x12u; });
    check(!wide[0].order_key && !wide[0].bits && !wide[1].order_key,
          "wide call retained order keys");
}

void cycles() {
    using detail::RankChange;
    const types::Definition a{0, 0x06000001}, b{1, 0x06000001};
    metadata::TypeSignature formal0, formal1, formal2, vector0, vector1;
    formal0.element = 0x1e;
    formal0.index = 0;
    formal1.element = 0x1e;
    formal1.index = 1;
    formal2.element = 0x1e;
    formal2.index = 2;
    vector0.element = 0x1d;
    vector0.children.push_back(formal0);
    vector1.element = 0x1d;
    vector1.children.push_back(formal1);

    const types::SymbolicCall grow{b, {}, {vector0}};
    const types::SymbolicCall back{a, {}, {formal0}};
    detail::Substitutions finite;
    const auto original = finite.remaining_work();
    finite.record(a, grow, RankChange::Equal);
    finite.record(b, back, RankChange::Decreasing);
    const auto available = finite.remaining_work();
    check(available < original, "cycle checked without charge");
    const auto exact_cost = original - available;

    // Exact substitution work boundary: limit_work never refills, exact succeeds, exact - 1 -> LimitExceeded.
    detail::Substitutions exact;
    exact.limit_work(exact_cost);
    exact.record(a, grow, RankChange::Equal);
    exact.record(b, back, RankChange::Decreasing);
    check(exact.remaining_work() == 0, "exact substitution cost drift");
    detail::Substitutions short_work;
    short_work.limit_work(exact_cost - 1);
    rejects(Error::LimitExceeded, [&] {
        short_work.record(a, grow, RankChange::Equal);
        short_work.record(b, back, RankChange::Decreasing);
    });

    detail::Substitutions retry;
    retry.limit_work(available);
    retry.limit_work(original);
    check(retry.remaining_work() == available, "restart replenished generic work");
    retry.limit_work(0);
    retry.limit_work(available);
    rejects(Error::LimitExceeded, [&] { retry.record(a, grow); });
    // A later unknown path must revoke that proof, including a possible
    // rank reset in a loop whose own type transformation is not growing.
    rejects(Error::Unsupported, [&] { finite.record(b, back, RankChange::Unknown); });
    detail::Substitutions reset;
    reset.record(a, grow, RankChange::Decreasing);
    reset.record(b, back, RankChange::Equal);
    rejects(Error::Unsupported, [&] { reset.record(a, back, RankChange::Unknown); });
    detail::Substitutions stuck;
    stuck.record(a, grow, RankChange::Equal);
    rejects(Error::Unsupported, [&] { stuck.record(b, back, RankChange::Equal); });

    // Multi-parameter permutations without growth have finite order (no false positive).
    detail::Substitutions swap2;
    swap2.record(a, {a, {}, {formal1, formal0}}, RankChange::Unknown);
    detail::Substitutions perm3;
    perm3.record(a, {a, {}, {formal1, formal2, formal0}}, RankChange::Unknown);

    // Non-cyclic growth (U is a sink: M<T, U> -> M<T, T[]>) is finite (no false positive).
    detail::Substitutions sink;
    sink.record(a, {a, {}, {formal0, vector0}}, RankChange::Equal);

    // Multi-parameter permutation with growth on one leg:
    // Equal or Unknown must reject; Decreasing is finite until a rank reset hits either parameter.
    detail::Substitutions swap_grow_bad;
    rejects(Error::Unsupported, [&] {
        swap_grow_bad.record(a, {a, {}, {formal1, vector0}}, RankChange::Equal);
    });
    const auto i32_sig = [] {
        metadata::TypeSignature s{};
        s.element = 0x08;
        return s;
    }();
    detail::Substitutions swap_grow_dec;
    swap_grow_dec.record(a, {a, {}, {formal1, vector0}}, RankChange::Decreasing);
    // Resetting rank on the other parameter U -> U (Unknown) breaks well-foundedness.
    rejects(Error::Unsupported, [&] {
        swap_grow_dec.record(a, {a, {}, {i32_sig, formal1}}, RankChange::Unknown);
    });

    // Disconnected concrete reset: T grows with Decreasing, U resets with Unknown (no cycle between T and U).
    detail::Substitutions disconnected;
    disconnected.record(a, {a, {}, {vector0, formal1}}, RankChange::Decreasing);
    disconnected.record(a, {a, {}, {i32_sig, formal1}}, RankChange::Unknown);
    // Adding a swap connects the rank reset on U to the growth on T -> must reject.
    rejects(Error::Unsupported, [&] {
        disconnected.record(a, {a, {}, {formal1, formal0}}, RankChange::Unknown);
    });

    // Cross-method rank-resetting sub-cycle must reject in BOTH edge insertion orders.
    const types::SymbolicCall self_b{b, {}, {formal0}};
    {
        detail::Substitutions order1;
        order1.record(a, grow, RankChange::Decreasing);
        order1.record(b, self_b, RankChange::Unknown);
        rejects(Error::Unsupported, [&] { order1.record(b, back, RankChange::Decreasing); });
    }
    {
        detail::Substitutions order2;
        order2.record(b, self_b, RankChange::Unknown);
        order2.record(b, back, RankChange::Decreasing);
        rejects(Error::Unsupported, [&] { order2.record(a, grow, RankChange::Decreasing); });
    }
}

// Queue, revisit, instruction budget, and cycle invariants only. These synthetic
// dependencies never become executable methods and do not authorize writes.
class Invalidation final : public detail::PlanGraph {
public:
    using PlanGraph::PlanGraph;

    void test(Id entry, Id middle, Id leaf) {
        enqueue(leaf, {{ir::FactKind::I32, 1}});
        enqueue(middle);
        enqueue(entry);
        queue_.clear();
        pending_.clear();
        current_ = entry;
        record_write(7, middle);
        record_write(7, middle);
        current_ = middle;
        record_write(8, leaf);
        current_ = leaf;
        record_write(9, entry);
        enqueue(leaf, {{ir::FactKind::I32, 1}});
        check(queue_.empty(), "unchanged inputs invalidated a cycle");
        enqueue(leaf, {{ir::FactKind::I32, 2}});
        check(queue_.size() == 3 && pending_.size() == 3 && left_.methods == 0,
              "missed a consumer or double charged a method");
        // Further weakening to unrestricted {} must also invalidate dependents,
        // and subsequent calls to an unrestricted entry must not re-queue.
        queue_.clear();
        pending_.clear();
        enqueue(leaf);
        check(queue_.size() == 3 && pending_.size() == 3, "unrestricted weakening missed dependents");
        queue_.clear();
        pending_.clear();
        enqueue(leaf, {{ir::FactKind::I32, 9}});
        check(queue_.empty(), "narrower call weakened an unrestricted entry");

        current_ = middle;
        reset_writes();
        invalidate_dependents(leaf);
        check(queue_.empty(), "obsolete reader retained");
        record_write(8, leaf);
        rejects(Error::Unsupported, [&] { record_write(8, entry); });
        // A writer whose recorded IL offset disappeared from checked IR must reject.
        ir::CheckedMethod empty_checked{};
        empty_checked.instructions.push_back({ir::Op::RetVoid, 0, 0, 0, 0});
        rejects(Error::Unsupported, [&] { validate_writes(empty_checked); });

        remaining_work_ = 0;
        rejects(Error::LimitExceeded, [&] { invalidate_dependents(leaf); });
        rejects(Error::LimitExceeded, [&] { enqueue(entry); });
    }

    // Verify revisit instruction budget: published capacity replaces prior size
    // without double-charging or uint32 overflow, while analysis work never refills.
    void test_revisit_budget(Id entry, Id first_size, Id second_size) {
        const auto start_work = remaining_work_;
        const auto start_ins = left_.instructions;
        unsigned pass = 0;
        build(entry, [&](const types::MethodInstance&) {
            ++pass;
            const auto count = pass == 1 ? first_size : second_size;
            ir::CheckedMethod body{};
            for (Id i = 0; i < count; ++i) {
                body.instructions.push_back({i + 1 == count ? ir::Op::RetVoid : ir::Op::Nop, 0, 0, 0, i});
            }
            if (pass == 1) {
                if (pending_.insert(entry).second) queue_.push_back(entry);
            }
            return body;
        });
        check(pass == 2, "revisit did not execute twice");
        check(start_work - remaining_work_ >= first_size + second_size,
              "analysis work refilled on revisit");
        if (start_ins != UINT32_MAX) {
            check(left_.instructions == start_ins - second_size,
                  "published instruction budget miscounted revisit");
        }
    }

    void test_zero_work(Id entry) {
        remaining_work_ = 0;
        rejects(Error::LimitExceeded, [&] {
            build(entry, [](const types::MethodInstance&) {
                ir::CheckedMethod body{};
                body.instructions.push_back({ir::Op::RetVoid, 0, 0, 0, 0});
                return body;
            });
        });
    }
};

void malformed(std::vector<std::uint8_t> bytes, const metadata::CliImage& original) {
    const auto token = original.resolve_i32("Nova.Tests.KernelCases", "Clamp", "i32(i32)");
    const auto body = original.scalar_body(token);
    check(body.il.size >= 10, "fixture missing room for malformed tests");

    const auto run_patched = [&](auto patch, Error expected) {
        auto mutated = bytes;
        auto* il = mutated.data() + body.file_offset;
        std::fill_n(il, body.il.size, std::uint8_t{0});
        patch(il, body.il.size);
        const metadata::CliImage image({mutated.data(), static_cast<Id>(mutated.size())});
        const types::BindingScope scope({&image});
        types::InstantiationTable table(scope);
        const auto clean = table.entry({0, image.resolve_i32("Nova.Tests.KernelCases", "Wrap", "i32(i32)")});
        check(plan_calls(table, clean).methods.size() == 1, "unrelated method was prepared");
        const auto bad = rejects(expected, [&] { plan_calls(table, table.entry({0, token})); });
        check(bad.token == token && bad.image_index == 0, "bad branch attributed to wrong method");
    };

    // 1. A never-taken edge targets the middle of ldc.i4.s.
    run_patched([](std::uint8_t* il, Id size) {
        il[0] = 0x16;
        il[1] = 0x2d;
        il[2] = 1;
        il[3] = 0x1f;
        il[4] = 1;
        il[size - 1] = 0x2a;
    }, Error::BadImage);

    // 2. A constant-false cold branch has a stack underflow (add on empty stack).
    run_patched([](std::uint8_t* il, Id size) {
        il[0] = 0x16; // ldc.i4.0
        il[1] = 0x2d; // brtrue.s +2 -> il[5]
        il[2] = 2;
        il[3] = 0x16; // ldc.i4.0
        il[4] = 0x2a; // ret
        il[5] = 0x58; // add (stack underflow in cold arm)
        il[size - 1] = 0x2a;
    }, Error::BadImage);

    // 3. Unreachable block after ret carries an illegal prefix target (no. nop -> BadImage)
    //    and a valid-target no. prefix (no.nullcheck ldind.i4 -> Unsupported).
    run_patched([](std::uint8_t* il, Id) {
        il[0] = 0x16; // ldc.i4.0
        il[1] = 0x2a; // ret
        il[2] = 0xfe;
        il[3] = 0x19; // no.
        il[4] = 0x01;
        il[5] = 0x00; // nop (illegal target for no.)
        il[6] = 0x2a; // ret
    }, Error::BadImage);
    run_patched([](std::uint8_t* il, Id) {
        il[0] = 0x16; // ldc.i4.0
        il[1] = 0x2a; // ret
        il[2] = 0xfe;
        il[3] = 0x19; // no.nullcheck
        il[4] = 0x04;
        il[5] = 0x94; // ldelem.i4 (valid ECMA target, outside .NET 10 profile)
        il[6] = 0x2a; // ret
    }, Error::Unsupported);

    // 4. Unreachable block after ret references an out-of-range local slot.
    run_patched([](std::uint8_t* il, Id) {
        il[0] = 0x16; // ldc.i4.0
        il[1] = 0x2a; // ret
        il[2] = 0x11; // ldloc.s 99
        il[3] = 99;
        il[4] = 0x2a; // ret
    }, Error::BadImage);
}

// P03: Writing a static field before a fixed missing callee must fail at
// preparation with zero user writes and without touching StaticState.
void write_before_missing_callee(std::vector<std::uint8_t> bytes, const metadata::CliImage& original) {
    const auto unwind = original.resolve_i32("Nova.Tests.KernelCases", "Unwind", "i32(i32)");
    Id writes_field = 0;
    for (const auto& ins : il::decode(original.body(unwind).il)) {
        if (ins.code == il::Code::Stsfld) {
            writes_field = ins.operand;
            break;
        }
    }
    const auto interior = original.resolve_i32("Nova.Tests.KernelCases", "Interior", "i32(i32)");
    Id missing_member = 0;
    for (const auto& ins : il::decode(original.body(interior).il)) {
        if (ins.code == il::Code::Call && (ins.operand >> 24) == 0x06u) {
            for (const auto& nested : il::decode(original.body(ins.operand).il)) {
                if (nested.code == il::Code::Call && (nested.operand >> 24) == 0x0au) {
                    missing_member = nested.operand;
                    break;
                }
            }
            if (missing_member) break;
        }
    }
    check(writes_field && missing_member, "missing KernelCases field or external MemberRef");

    const auto clamp = original.resolve_i32("Nova.Tests.KernelCases", "Clamp", "i32(i32)");
    const auto body = original.scalar_body(clamp);
    check(body.il.size >= 13, "Clamp body too small for P03 probe");
    // Patch Clamp: ldc.i4.1; stsfld writes; call <missing System.Runtime MemberRef>; ldc.i4.0; ret
    auto* il = bytes.data() + body.file_offset;
    std::fill_n(il, body.il.size, std::uint8_t{0});
    il[0] = 0x17; // ldc.i4.1
    il[1] = 0x80; // stsfld
    write_u32(il + 2, writes_field);
    il[6] = 0x28; // call missing external MemberRef
    write_u32(il + 7, missing_member);
    il[11] = 0x16; // ldc.i4.0
    il[body.il.size - 1] = 0x2a; // ret

    // Also patch Statics to read `writes` cleanly so we can verify zero writes on StaticState.
    const auto statics = original.resolve_i32("Nova.Tests.KernelCases", "Statics", "i32(i32)");
    const auto reader_body = original.scalar_body(statics);
    check(reader_body.il.size >= 6, "Statics body too small for reader");
    auto* ril = bytes.data() + reader_body.file_offset;
    std::fill_n(ril, reader_body.il.size, std::uint8_t{0});
    ril[0] = 0x7e; // ldsfld writes
    write_u32(ril + 1, writes_field);
    ril[reader_body.il.size - 1] = 0x2a; // ret

    const metadata::CliImage image({bytes.data(), static_cast<Id>(bytes.size())});
    const types::BindingScope scope({&image});
    types::InstantiationTable table(scope);
    vm::StaticState state;
    const auto reader = runtime::compile_calls(plan_calls(table, table.entry({0, statics})), state);

    const auto err = rejects(Error::ResolutionFailed, [&] {
        (void)plan_calls(table, table.entry({0, clamp}));
    });
    check(err.token == clamp && err.image_index == 0 && err.il_offset == 6,
          "P03 missing callee attributed to wrong location");

    const std::int32_t arg = 0;
    interp::Execution execution{100};
    runtime::CallStatus report;
    check(runtime::invoke_calls(reader, state, &arg, 1, execution, {}, &report) == 0 &&
          !report.wrote_statics, "P03 failed preparation mutated static state");
}

// DESIGN-033 §6.2 item 5: deterministic error selection regardless of method
// discovery order, MethodId interning order, instruction order, or image load order.
void deterministic_order(const std::vector<std::uint8_t>& bytes, const metadata::CliImage& image,
                         const CallPlan& plan, types::InstantiationTable& table,
                         const std::vector<CallObligation>& calls) {
    // 1. Permuting plan.methods must not change which invalid method is reported.
    check(plan.methods.size() == 3, "expected 3 methods in Statics plan");
    const auto first_error = [&](CallPlan copy) {
        Id budget = 4096;
        return rejects(Error::Unsupported, [&] { validate_obligations(table, copy, budget); });
    };
    auto both_bad_a = plan;
    both_bad_a.methods[1].owner = both_bad_a.types.front().id;
    both_bad_a.methods[2].owner = both_bad_a.types.front().id;
    auto both_bad_b = both_bad_a;
    std::swap(both_bad_b.methods[1], both_bad_b.methods[2]);
    auto both_bad_c = both_bad_b;
    std::swap(both_bad_c.methods[0], both_bad_c.methods[2]);
    const auto e_a = first_error(both_bad_a);
    const auto e_b = first_error(both_bad_b);
    const auto e_c = first_error(both_bad_c);
    check(e_a.token == e_b.token && e_a.token == e_c.token &&
          e_a.image_index == e_b.image_index && e_a.image_index == e_c.image_index,
          "method identity error depended on plan.methods order");

    // 2. Permuting plan.methods with missing static fields reports the same canonical site.
    auto no_fields_a = plan;
    no_fields_a.fields.clear();
    auto no_fields_b = no_fields_a;
    std::swap(no_fields_b.methods[1], no_fields_b.methods[2]);
    auto no_fields_c = no_fields_b;
    std::swap(no_fields_c.methods[0], no_fields_c.methods[2]);
    const auto f_a = first_error(no_fields_a);
    const auto f_b = first_error(no_fields_b);
    const auto f_c = first_error(no_fields_c);
    check(f_a.token == f_b.token && f_a.token == f_c.token &&
          f_a.il_offset == f_b.il_offset && f_a.il_offset == f_c.il_offset,
          "missing field error depended on plan.methods order");

    // 3. Entry precedes callees and earliest IL call site wins even if instructions are out of order.
    auto reordered_ins = plan;
    reordered_ins.methods.erase(reordered_ins.methods.begin() + 1, reordered_ins.methods.end());
    std::reverse(reordered_ins.methods[0].checked.instructions.begin(),
                 reordered_ins.methods[0].checked.instructions.end());
    const auto earliest = first_error(reordered_ins);
    check(earliest.token == table.method(plan.entry).definition.token &&
          earliest.il_offset == calls.front().il_offset,
          "earliest call site did not win over reversed instruction order");

    // 4. Reversed image load order and inverted MethodId interning order report the exact same assembly + token.
    auto bytes_z = bytes;
    const auto name = image.assembly_name();
    check(name.size() >= 2 && name.back() < 'z', "unexpected KernelCases assembly name");
    const auto offset = static_cast<std::size_t>(name.data() - reinterpret_cast<const char*>(image.file().data));
    check(offset + name.size() <= bytes_z.size() &&
          std::memcmp(bytes_z.data() + offset, name.data(), name.size()) == 0,
          "could not locate assembly name in image copy");
    bytes_z[offset + name.size() - 1] = 'z';
    const metadata::CliImage img_a({bytes.data(), static_cast<Id>(bytes.size())});
    const metadata::CliImage img_z({bytes_z.data(), static_cast<Id>(bytes_z.size())});
    const auto wrap_tok = img_a.resolve_i32("Nova.Tests.KernelCases", "Wrap", "i32(i32)");
    const auto clamp_tok = img_a.resolve_i32("Nova.Tests.KernelCases", "Clamp", "i32(i32)");

    const auto probe_load_order = [&](bool reverse_load, bool reverse_intern, bool reverse_vec) {
        const types::BindingScope scope = reverse_load
            ? types::BindingScope({&img_z, &img_a})
            : types::BindingScope({&img_a, &img_z});
        const Id idx_a = reverse_load ? 1u : 0u;
        const Id idx_z = reverse_load ? 0u : 1u;
        types::InstantiationTable local(scope);
        const auto entry_id = local.entry({idx_a, clamp_tok});
        const auto id_first = local.entry({reverse_intern ? idx_z : idx_a, wrap_tok});
        const auto id_second = local.entry({reverse_intern ? idx_a : idx_z, wrap_tok});
        auto combined = plan_calls(local, entry_id);
        const auto plan_first = plan_calls(local, id_first);
        const auto plan_second = plan_calls(local, id_second);
        auto append_types = [&](const CallPlan& part) {
            for (const auto& t : part.types) {
                const bool exists = std::any_of(combined.types.begin(), combined.types.end(),
                    [&](const PlannedType& x) { return x.id == t.id; });
                if (!exists) combined.types.push_back(t);
            }
        };
        append_types(plan_first);
        append_types(plan_second);
        auto bad1 = plan_first.methods.front();
        auto bad2 = plan_second.methods.front();
        bad1.checked.instructions.clear();
        bad2.checked.instructions.clear();
        if (reverse_vec) {
            combined.methods.push_back(std::move(bad2));
            combined.methods.push_back(std::move(bad1));
        } else {
            combined.methods.push_back(std::move(bad1));
            combined.methods.push_back(std::move(bad2));
        }
        Id budget = 4096;
        const auto err = rejects(Error::Unsupported, [&] { validate_obligations(local, combined, budget); });
        return std::pair<std::string_view, Id>{scope.image(err.image_index).assembly_name(), err.token};
    };

    const auto r1 = probe_load_order(false, false, false);
    const auto r2 = probe_load_order(true, true, true);
    const auto r3 = probe_load_order(true, false, true);
    const auto r4 = probe_load_order(false, true, false);
    check(r1 == r2 && r1 == r3 && r1 == r4 && r1.first == img_a.assembly_name() && r1.second == wrap_tok,
          "error reporting depended on load order or MethodId interning order");

    // 5. Multiple delegate targets at one call site emit in canonical declaration -> target
    //    order regardless of MethodId interning order or image load order.
    const auto probe_delegate_order = [&](bool reverse_load, bool reverse_intern) {
        const types::BindingScope scope = reverse_load
            ? types::BindingScope({&img_z, &img_a})
            : types::BindingScope({&img_a, &img_z});
        const Id idx_a = reverse_load ? 1u : 0u;
        const Id idx_z = reverse_load ? 0u : 1u;
        types::InstantiationTable local(scope);
        const auto entry_id = local.entry({idx_a, clamp_tok});
        const auto target_1 = local.entry({reverse_intern ? idx_z : idx_a, wrap_tok});
        const auto target_2 = local.entry({reverse_intern ? idx_a : idx_z, wrap_tok});
        auto synthetic = plan_calls(local, entry_id);
        const auto delegate_owner = local.method(entry_id).owner;
        synthetic.dispatch.include_delegate(delegate_owner, target_1);
        synthetic.dispatch.include_delegate(delegate_owner, target_2);
        ir::ManagedSite invoke{};
        invoke.op = ir::ManagedOp::InvokeDelegate;
        invoke.il_offset = 0x10;
        invoke.binding.symbol = entry_id;
        invoke.binding.owner = {ir::Kind::Ref, delegate_owner};
        synthetic.methods[0].checked.sites.push_back(invoke);
        synthetic.methods[0].checked.instructions.push_back(
            {ir::Op::Managed, 0, static_cast<Id>(synthetic.methods[0].checked.sites.size() - 1), 0, 0x10});
        std::vector<std::string_view> emitted;
        Id budget = 4096;
        collect_obligations(local, synthetic, [&](const CallObligation& item) {
            if (item.kind == ObligationKind::Delegate) {
                emitted.push_back(scope.image(local.method(item.target).definition.image).assembly_name());
            }
        }, budget);
        check(emitted.size() == 2 && emitted[0] == img_a.assembly_name() && emitted[1] == img_z.assembly_name(),
              "delegate obligation order depended on interning or load order");
        budget = 4096;
        const auto err = rejects(Error::Unsupported, [&] { validate_obligations(local, synthetic, budget); });
        check(err.token == clamp_tok && err.il_offset == 0x10, "wrong delegate obligation error site");
    };
    probe_delegate_order(false, false);
    probe_delegate_order(true, true);
    probe_delegate_order(true, false);
    probe_delegate_order(false, true);
}

void test(const char* path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto length = static_cast<std::streamoff>(input.tellg());
    check(length > 0 && length <= UINT32_MAX, "unreadable KernelCases.dll");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(bytes.data()), length);
    check(input.good(), "short fixture");
    const metadata::CliImage image({bytes.data(), static_cast<Id>(bytes.size())});
    const types::BindingScope scope({&image});
    types::InstantiationTable table(scope);
    const auto token = image.resolve_i32("Nova.Tests.KernelCases", "Statics", "i32(i32)");
    const auto entry = table.entry({0, token});
    const auto zero = rejects(Error::LimitExceeded, [&] { plan_calls(table, entry, {0}); });
    check(zero.token == token && zero.image_index == 0 && zero.il_offset == unknown_offset,
          "missing zero-budget entry identity");
    const auto plan = plan_calls(table, entry, {3, 7});
    Id work = 4096;
    std::vector<CallObligation> calls;
    Id accesses = 0;
    collect_obligations(table, plan, [&](const CallObligation& item) {
        if (item.kind == ObligationKind::Direct) calls.push_back(item);
        if (item.kind == ObligationKind::StaticField) ++accesses;
    }, work);
    check(calls.size() == 3 && accesses == 4 && calls[0].target == calls[2].target &&
          calls[0].target != calls[1].target && calls[0].il_offset != calls[2].il_offset,
          "site or closed method identity lost");
    const auto first = calls[0].target;
    check(table.method(first).definition == table.method(calls[1].target).definition,
          "expected distinct instantiations of the same definition");
    Invalidation(table, {3}).test(entry, first, calls[1].target);
    Invalidation(table, {1, 0, 8}).test_revisit_budget(entry, 5, 8);
    rejects(Error::LimitExceeded, [&] {
        Invalidation(table, {1, 0, 7}).test_revisit_budget(entry, 5, 8);
    });
    Invalidation(table, {1, 0, UINT32_MAX}).test_revisit_budget(entry, 8, 5);
    Invalidation(table, {1}).test_zero_work(entry);

    // Validate declaration claims independently of the subsequent runtime
    // checks. A declaration from this same plan is not freely substitutable.
    const auto reject_claim = [&](const auto& edit) {
        auto changed = plan;
        edit(changed);
        Id budget = 4096;
        rejects(Error::Unsupported, [&] { validate_obligations(table, changed, budget); });
    };
    check(!plan.fields.empty() && plan.types.size() > 1, "missing initialization controls");
    reject_claim([](CallPlan& p) { p.fields.front().reference = true; });
    reject_claim([](CallPlan& p) { p.fields.front().thread_static = true; });
    reject_claim([](CallPlan& p) { p.fields.front().immutable_null = true; });
    reject_claim([](CallPlan& p) { p.types.back().module = 0; });
    reject_claim([](CallPlan& p) { p.types.front().before_field_init = true; });
    reject_claim([](CallPlan& p) {
        auto& type = p.types.back();
        type.before_field_init = !type.before_field_init;
    });
    reject_claim([](CallPlan& p) { p.methods.front().owner = p.types.front().id; });

    Id remaining = 4096;
    validate_obligations(table, plan, remaining);
    Id exact = 4096 - remaining, short_by_one = exact - 1;
    validate_obligations(table, plan, exact);
    check(!exact, "non-deterministic obligation cost");
    rejects(Error::LimitExceeded, [&] { validate_obligations(table, plan, short_by_one); });

    auto broken = plan;
    broken.methods.erase(std::remove_if(broken.methods.begin(), broken.methods.end(),
        [&](const auto& m) { return m.id == first; }), broken.methods.end());
    const auto failure = rejects(Error::Unsupported, [&] { validate_obligations(table, broken, work); });
    check(failure.token == token && failure.image_index == 0 &&
          failure.il_offset == calls.front().il_offset, "lost fixed call site");
    broken = plan;
    broken.fields.clear();
    rejects(Error::Unsupported, [&] { validate_obligations(table, broken, work); });
    broken = plan;
    broken.types.front().initializer = first;
    broken.types.front().before_field_init = false;
    rejects(Error::Unsupported, [&] { validate_obligations(table, broken, work); });
    broken = plan;
    broken.instances = &table;
    types::InstantiationTable other(scope);
    rejects(Error::Unsupported, [&] { validate_obligations(other, broken, work); });
    Id exhausted = 0;
    rejects(Error::LimitExceeded, [&] { validate_obligations(table, plan, exhausted); });
    rejects(Error::LimitExceeded, [&] { plan_calls(table, entry, {2}); });
    check(plan_calls(table, entry, {3, 7}).methods.size() == 3, "failed request polluted next plan");
    validate_obligations(table, plan, work);
    deterministic_order(bytes, image, plan, table, calls);
    malformed(bytes, image);
    write_before_missing_callee(bytes, image);
    lengths();
    cycles();
}
}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected KernelCases.dll");
        test(argv[1]);
        std::puts("Fixed calls, identity, invalidation, budgets and malformed edge OK");
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%08x+%08x %s\n", error.token, error.il_offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
