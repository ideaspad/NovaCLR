#include "bcl/net10/core_bootstrap.h"
#include "aot/managed_ir.h"
#include "il/facts.h"
#include "il/verify.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/field_facts.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {
using namespace novaclr;
using ir::Fact;
using ir::FactKind;
using ir::Kind;
using ir::ManagedOp;
using ir::Op;
using std::uint32_t;
using IL = std::vector<std::uint8_t>;
constexpr ir::ValueType i32{Kind::I32, 1};
constexpr ir::ValueType array{Kind::Ref, 2};

void check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "Proof test failed: %s\n", message);
        std::exit(1);
    }
}

template<class Action>
void reject(Action action, Error error, uint32_t il) {
    try {
        action();
    } catch (const Failure& failure) {
        check(failure.code == error && failure.il_offset == il, failure.reason);
        return;
    }
    check(false, "invalid proof or binding accepted");
}

// Re-evaluate the claimed predicate, then follow the encoded successor in
// physical units. Missing branches must never also erase a charged operation.
void check_proofs(const ir::CheckedMethod& method, const interp::SlotCode& code) {
    for (const auto& proof : method.proofs) {
        const auto taken = il::branch_taken(proof.op, proof.left, proof.right);
        check(taken.has_value() && *taken == proof.taken, "unsupported branch argument");
        const auto ins = interp::decode(code, interp::pc_for_il(code, proof.il_offset));
        check(ins.op == (proof.taken ? Op::Br : Op::Nop), "lost proof location");
        const auto next = proof.taken ? ins.z : ins.next;
        check(code.il_offsets.at(next) == (proof.taken ? proof.target_il : proof.fallthrough_il),
              "wrong successor after encoding");
    }
}

ir::CheckedMethod verify(const IL& il_bytes, const il::ManagedInput& input) {
    const auto result = il::verify({{il_bytes.data(), static_cast<uint32_t>(il_bytes.size())},
        static_cast<uint32_t>(input.arguments.size()), static_cast<uint32_t>(input.locals.size()),
        4, true, true, nullptr, nullptr, &input});
    check_proofs(result, interp::encode(result));
    return result;
}

std::int32_t scalar(const interp::SlotCode& code, std::int32_t arg, std::uint64_t& steps) {
    interp::Execution state{100};
    std::vector<uint32_t> slots(code.slot_count);
    const auto result = interp::execute(code, &arg, code.argument_count, slots.data(), state);
    steps = state.executed;
    return result;
}

void test_switch_charges() {
    // The two relative offsets share a base after the entire switch table.
    const IL choose = {2, 0x45, 2, 0, 0, 0, 2, 0, 0, 0, 4, 0, 0, 0,
                       0x16, 0x2a, 0x17, 0x2a, 0x18, 0x2a};
    il::ManagedInput input;
    input.arguments = {i32};
    input.result = i32;
    const auto code = interp::encode(verify(choose, input));
    check(code.sites.size() == 1 && code.sites[0].op == ManagedOp::Switch &&
          code.sites[0].switch_targets == std::vector<uint32_t>{16, 18}, "wrong switch IL base");
    for (uint32_t selector : {0u, 1u, 2u, 0x80000000u, UINT32_MAX}) {
        const auto expected = selector < 2 ? selector + 1 : 0u;
        for (uint32_t limit : {1u, 2u, 4u}) {
            std::vector<std::uint64_t> slots(code.slot_count);
            slots[0] = selector;
            interp::Execution state{limit};
            uint32_t pc = 0;
            try {
                const auto ins = interp::resume(code, slots.data(), pc, state);
                check(state.executed == 2 && state.il_offset == 1 && ins.op == Op::Managed,
                      "switch charge or suspension");
                pc = interp::switch_target(code, ins, static_cast<uint32_t>(slots[ins.x]));
                const auto ret = interp::resume(code, slots.data(), pc, state);
                check(limit == 4 && ret.op == Op::Ret && slots[ret.x] == expected &&
                      state.executed == 4, "wrong switch arm or duplicate charge");
            } catch (const Failure& failure) {
                check(failure.code == Error::LimitExceeded && limit < 4 && state.executed == limit &&
                      failure.steps == limit && failure.il_offset == (limit == 1 ? 1 : 14 + 2 * expected),
                      "budget stop lost the selected switch successor");
            }
        }
    }
    auto malformed = choose;
    malformed[6] = 0xf9;
    malformed[7] = malformed[8] = malformed[9] = 0xff; // IL_0007, inside the switch
    reject([&] { verify(malformed, input); }, Error::BadImage, 1);
    reject([&] { verify({2, 0x45, 2, 0, 0, 0, 4}, input); }, Error::BadImage, 1);
    const auto empty = verify({2, 0x45, 0, 0, 0, 0, 0x17, 0x2a}, input);
    check(empty.sites.size() == 1 && empty.sites[0].switch_targets.empty(), "empty switch");

    for (uint32_t selector : {0u, 1u, 2u, UINT32_MAX}) {
        input.argument_facts = {{FactKind::I32, selector}};
        const auto checked = verify(choose, input);
        const auto folded = interp::encode(checked);
        const auto& site = folded.sites.at(0);
        check(site.switch_selector == selector && site.switch_fallthrough == 14 &&
              site.switch_targets == code.sites[0].switch_targets && folded.units.size() == 4,
              "constant switch lost IL evidence or retained dead successors");
        const auto ins = interp::decode(folded, interp::pc_for_il(folded, 1));
        const auto pc = interp::switch_target(folded, ins, selector);
        check(folded.il_offsets.at(pc) == (selector < 2 ? 16 + 2 * selector : 14),
              "constant switch reached the wrong arm");
        reject([&] { interp::switch_target(folded, ins, selector ^ 1u); }, Error::InternalError, 1);
        auto bad = folded;
        const uint32_t dead = selector == 0 ? 1u : 0u;
        bad.switch_pcs[bad.switch_pcs[0] + dead] = pc;
        reject([&] { interp::verify_encoding(checked, bad); }, Error::InternalError, 1);
    }
    // A known selector cannot hide underflow on a dead default arm.
    input.argument_facts = {{FactKind::I32, 0}};
    malformed = choose;
    malformed[14] = 0x26;
    reject([&] { verify(malformed, input); }, Error::BadImage, 14);
    // First visit selects case 0, which overwrites the local and loops.
    // The second visit widens the selector and must restore the default.
    input.argument_facts.clear();
    input.arguments.clear();
    input.locals = {i32};
    const auto loop = verify({0x16, 0x0a, 6, 0x45, 1, 0, 0, 0, 2, 0, 0, 0,
                              0x18, 0x2a, 0x17, 0x0a, 0x2b, 0xf0}, input);
    const auto dynamic = interp::encode(loop);
    const auto ins = interp::decode(dynamic, interp::pc_for_il(dynamic, 3));
    check(dynamic.sites.at(ins.y).switch_selector > UINT32_MAX &&
          dynamic.il_offsets.at(interp::switch_target(dynamic, ins, 0)) == 14 &&
          dynamic.il_offsets.at(interp::switch_target(dynamic, ins, 1)) == 12,
          "late loop input failed to invalidate the initial selector");
}

void test_branch_and_loop() {
    // ldarg.0; brtrue.s L; ldc.i4.1; ret; L: ldc.i4.2; ret
    const IL choice = {2, 0x2d, 2, 0x17, 0x2a, 0x18, 0x2a};
    il::ManagedInput input;
    input.result = i32;
    input.arguments = {i32};
    const auto baseline = verify(choice, input);
    check(baseline.proofs.empty(), "unknown root argument specialized");
    // A known edge never licenses hiding an invalid argument index on the other edge.
    reject([&] { verify({0x17, 0x2d, 2, 3, 0x2a, 0x18, 0x2a}, input); },
           Error::BadImage, 3);
    // Even with a trusted incoming constant, the cold pop is an underflow.
    input.argument_facts = {{FactKind::I32, 1}};
    reject([&] { verify({2, 0x2d, 1, 0x26, 0x17, 0x2a}, input); }, Error::BadImage, 3);
    const auto generic = interp::encode(baseline);
    for (std::int32_t arg : {0, 1, -1, INT32_MIN, INT32_MAX}) {
        // A different internal precondition each time. Never inject a value
        // into a public plan based on any of its past or future invocations.
        input.argument_facts = {{FactKind::I32, static_cast<uint32_t>(arg)}};
        auto specialized = verify(choice, input);
        check(specialized.proofs.size() == 1, "constant proof missing");
        const auto code = interp::encode(specialized);
        std::uint64_t direct = 0, folded = 0;
        check(scalar(generic, arg, direct) == (arg ? 2 : 1) &&
              scalar(code, arg, folded) == (arg ? 2 : 1) && direct == 4 && folded == direct,
              "folded value or budget changed");
        auto& proof = specialized.proofs.front();
        proof.taken = !proof.taken;
        reject([&] { interp::verify_encoding(specialized, code); }, Error::InternalError, 1);
        proof.taken = !proof.taken;
        if (proof.taken) {
            proof.target_il = proof.fallthrough_il;
        } else {
            proof.fallthrough_il = proof.target_il;
        }
        reject([&] { interp::verify_encoding(specialized, code); }, Error::InternalError, 1);
    }
    input.argument_facts.clear();
    const auto merge = verify({2, 0x2c, 3, 0x16, 0x2b, 1, 0x17,
                               0x2c, 2, 0x18, 0x2a, 0x19, 0x2a}, input);
    check(merge.proofs.empty(), "conflicting constants survived a join");
    std::uint64_t steps = 0;
    const auto joined = interp::encode(merge);
    check(scalar(joined, 0, steps) == 2 && scalar(joined, 1, steps) == 3, "wrong merged result");

    // i=0; loop: if (i) return 2; i=1; goto loop. The backedge invalidates
    // the provisional zero at the first visit to the branch.
    input.arguments.clear();
    input.locals = {i32};
    const auto loop = verify({0x16, 0x0a, 6, 0x2d, 4, 0x17, 0x0a, 0x2b, 0xf9, 0x18, 0x2a}, input);
    check(loop.proofs.empty() && scalar(interp::encode(loop), 0, steps) == 2 && steps == 11,
          "late loop path did not invalidate proof");
}

ir::ManagedBinding bind(void*, ManagedOp op, uint32_t token, uint32_t il) {
    if (op == ManagedOp::Call && token == 0x06000001) {
        return {token, {}, {}, {{Kind::ByRef, i32.type}}};
    }
    if (op == ManagedOp::Call && token == 0x06000002) {
        return {token, {}, i32, {i32}};
    }
    throw Failure{Error::ResolutionFailed, "missing test binding", unknown_offset, il};
}

void test_effects_and_aliases() {
    il::ManagedInput input;
    input.result = i32;
    input.bind = bind;
    input.locals = {i32};
    // x=0; Modify(ref x); if (x) ... . Copying the old fact across the
    // call would be wrong even when all declared arguments are exact.
    auto alias = verify({0x16, 0x0a, 0x12, 0, 0x28, 1, 0, 0, 6,
                          6, 0x2d, 2, 0x17, 0x2a, 0x18, 0x2a}, input);
    check(alias.proofs.empty(), "address-taken local remained constant");
    input.locals.clear();
    input.arguments = {i32};
    input.argument_facts = {{FactKind::I32, 0}};
    alias = verify({0x0f, 0, 0x28, 1, 0, 0, 6, 2, 0x2d, 2, 0x17, 0x2a, 0x18, 0x2a}, input);
    check(alias.proofs.empty(), "address-taken parameter remained constant");
    input.argument_facts.clear();
    reject([&] { verify({2, 0x2c, 7, 0x17, 0x28, 3, 0, 0, 6, 0x2a, 0x17, 0x2a}, input); },
           Error::ResolutionFailed, 4);

    // Return value unused, side effect required. A later proven branch does
    // not authorize deleting the preceding call or charging it twice.
    const auto effect = verify({0x17, 0x28, 2, 0, 0, 6, 0x26, 0x16,
                               0x2d, 2, 0x17, 0x2a, 0x18, 0x2a}, input);
    check(effect.proofs.size() == 1 && effect.sites.size() == 1, "call erased by folding");
    auto code = interp::encode(effect);
    check(code.sites[0].input_facts == std::vector<Fact>{{FactKind::I32, 1}},
          "missing call input fact");
    code.sites[0].input_facts[0].bits = 0;
    reject([&] { interp::verify_encoding(effect, code); }, Error::InternalError, 1);
}

void test_bounds() {
    const Fact zero{FactKind::I32, 0};
    const Fact limit{FactKind::I32, 0x80000000u};
    const Fact nonnegative{FactKind::BelowUnsigned, 0x80000000u};
    const Fact crosses{FactKind::BelowUnsigned, 0x80000001u};
    const Fact maximum{FactKind::I32AtLeast, 0x7fffffffu};
    const Fact negative{FactKind::I32AtLeast, 0x80000000u};
    const Fact first{FactKind::BelowUnsigned, 5};
    const Fact second{FactKind::I32AtLeast, 5};
    check(il::branch_taken(Op::Ble, nonnegative, maximum) == true &&
          il::branch_taken(Op::BgeUn, maximum, nonnegative) == true &&
          il::branch_taken(Op::Bgt, nonnegative, maximum) == false &&
          !il::branch_taken(Op::Blt, nonnegative, maximum).has_value() &&
          !il::branch_taken(Op::Beq, maximum, nonnegative).has_value() &&
          !il::branch_taken(Op::Ble, crosses, maximum).has_value() &&
          !il::branch_taken(Op::BgtUn, negative, first).has_value() &&
          !il::branch_taken(Op::Bge, second, nonnegative).has_value() &&
          il::branch_taken(Op::Blt, first, second) == true &&
          il::branch_taken(Op::BgtUn, second, first) == true &&
          il::branch_taken(Op::Bge, first, second) == false &&
          il::branch_taken(Op::BneUn, first, second) == true,
          "incompatible limits or equality at the interval boundary");
    check(il::branch_taken(Op::BltUn, nonnegative, limit) == true &&
          il::branch_taken(Op::BgeUn, nonnegative, limit) == false &&
          il::branch_taken(Op::Ble, zero, nonnegative) == true &&
          !il::branch_taken(Op::Bgt, nonnegative, zero).has_value() &&
          !il::branch_taken(Op::Blt, crosses, zero).has_value() &&
          !il::branch_taken(Op::BltUn, crosses, limit).has_value(), "unsigned interval overflow");

    auto length = [](uint32_t key, uint32_t n) {
        Fact f{FactKind::Array, n};
        f.length_key = key;
        return f;
    };
    const auto array_fact = ir::meet_fact(length(1, 0), length(1, 17));
    const auto scalar = il::fold(Op::ConvI4, il::fold_length(array_fact));
    auto other = scalar;
    other.length_key = 2;
    const auto merged = ir::meet_fact(other, scalar);
    check(scalar.length_key && !merged.length_key &&
          il::fold(Op::Sub, scalar, scalar) == zero &&
          il::fold(Op::Sub, scalar, other).kind == FactKind::Unknown &&
          !il::branch_taken(Op::BleUn, scalar, merged).has_value(),
          "method-local relations survived a conflicting edge");

    il::ManagedInput input;
    input.arguments = {array, i32};
    input.result = i32;
    input.argument_facts = {array_fact, scalar};
    input.element = [](void*, uint32_t) { return i32; };
    const IL compare = {3, 2, 0x8e, 0x69, 0x36, 2, 0x16, 0x2a, 0x17, 0x2a};
    check(verify(compare, input).proofs.size() == 1, "missing end-of-array relation");
    auto reassigned = compare;
    reassigned.insert(reassigned.begin(), {0x15, 0x10, 1}); // starg.s 1
    check(verify(reassigned, input).proofs.empty(), "starg inherited the original length");
    auto exposed = compare;
    exposed.insert(exposed.begin(), {0x0f, 1, 0x26}); // ldarga.s 1; pop
    check(verify(exposed, input).proofs.empty(), "address-exposed length was reused");
    input.argument_facts[1] = other;
    check(verify(compare, input).proofs.empty(), "length borrowed from another array");
}

void test_guarded_read() {
    // if (a.n > 0) return consume(a.n); else return 0;
    const IL code = {2, 0x7b, 1, 0, 0, 4, 0x16, 0x31, 12,
                     2, 0x7b, 1, 0, 0, 4, 0x28, 1, 0, 0, 6, 0x2a, 0x16, 0x2a};
    il::ManagedInput input;
    input.arguments = {{Kind::Ref, 7}};
    input.result = i32;
    input.bind = [](void*, ManagedOp op, uint32_t, uint32_t) {
        ir::ManagedBinding binding{};
        binding.symbol = 1;
        binding.value = i32;
        if (op == ManagedOp::LoadField) {
            binding.owner = {Kind::Ref, 7};
        } else {
            binding.parameters = {i32};
        }
        return binding;
    };
    const auto shared = verify(code, input);
    auto fact = [](const ir::CheckedMethod& checked) {
        for (const auto& site : checked.sites) {
            if (site.op == ManagedOp::Call) return site.input_facts.at(0);
        }
        check(false, "missing consumption of the guarded read");
        return Fact{};
    };
    check(fact(shared) == Fact{}, "possibly shared field was reused");
    input.exclusive_owner = true;
    const auto exclusive = verify(code, input);
    check(fact(exclusive) == Fact{FactKind::I32AtLeast, 1} &&
          shared.instructions.size() == exclusive.instructions.size(), "conditional field read");
    auto prefixed = code;
    prefixed[8] += 2;
    prefixed.insert(prefixed.begin() + 10, {0xfe, 0x13}); // volatile. ldfld
    check(fact(verify(prefixed, input)) == Fact{}, "volatile read inherited a stale bound");

    // An unoptimized comparison may store its exact Boolean result before
    // branching. A later overwrite disconnects the tested value.
    auto temporary = code;
    temporary.erase(temporary.begin() + 7);
    temporary.insert(temporary.begin() + 7, {0xfe, 2, 0x0a, 6, 0x2c});
    input.locals = {i32};
    check(fact(verify(temporary, input)) == Fact{FactKind::I32AtLeast, 1},
          "temporary comparison result lost its receiver");
    temporary.insert(temporary.begin() + 10, {0x17, 0x0a});
    check(fact(verify(temporary, input)) == Fact{}, "overwritten comparison still proved a range");
}

void test_references() {
    il::ManagedInput input;
    input.result = i32;
    input.arguments = {array};
    input.element = [](void*, uint32_t) { return i32; };
    const IL non_null = {2, 0x2d, 2, 0x17, 0x2a, 0x18, 0x2a};
    const IL length = {2, 0x8e, 0x69, 0x2d, 2, 0x17, 0x2a, 0x18, 0x2a};
    check(verify(non_null, input).proofs.empty() && verify(length, input).proofs.empty(),
          "unknown array assumed non-null or constant length");
    input.argument_facts = {{FactKind::Null, 0}};
    const auto null_case = verify(non_null, input);
    check(null_case.proofs.size() == 1 && !null_case.proofs[0].taken, "null reference");
    for (const uint32_t size : {0u, 1u, 4096u}) {
        input.argument_facts = {{FactKind::Array, size}};
        const auto ref = verify(non_null, input);
        const auto len = verify(length, input);
        check(ref.proofs.size() == 1 && ref.proofs[0].taken, "empty array treated as null");
        check(len.proofs.size() == 1 && len.proofs[0].taken == (size != 0) &&
              len.sites.size() == 2 && len.sites[1].op == ManagedOp::ArrayLength,
              "array length proof lost null check or extent");
    }
    input.arguments = {array, array};
    input.argument_facts = {{FactKind::Array, 0}, {FactKind::Array, 0}};
    const auto same_length = verify({2, 3, 0x2e, 2, 0x17, 0x2a, 0x18, 0x2a}, input);
    check(same_length.proofs.empty(), "array length implied object identity");
}

}  // namespace

// Integration cases. ProofCases.dll is compiled from the adjacent C# file.
namespace {

struct ImageBytes {
    std::vector<std::uint8_t> storage;

    explicit ImageBytes(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const std::streamoff size = file.tellg();
        check(size > 0 && size <= UINT32_MAX, "invalid proof fixture");
        storage.resize(static_cast<std::size_t>(size));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(storage.data()), size);
        check(file.good(), "proof fixture read failed");
    }

    Bytes view() const { return {storage.data(), static_cast<uint32_t>(storage.size())}; }
};

void test_ordinary_statics(types::InstantiationTable& table, types::TypeId owner) {
    prepare::FieldFacts fields(table);
    il::ManagedInput input;
    fields.configure(input);
    unsigned references = 0;
    for (const auto id : table.static_fields(owner)) {
        const auto type = table.field(id).value;
        if (table.is_value_type(type)) {
            continue;
        }
        ++references;
        ir::ManagedBinding binding{};
        binding.symbol = id;
        binding.owner = {Kind::Ref, owner};
        binding.value = {Kind::Ref, type};
        const auto fact = input.field_step(input.field_context, ManagedOp::LoadStatic,
                                           binding, nullptr, 0, 0);
        check(fact.kind == FactKind::MaybeReference && fact.object_type == type &&
              !il::branch_taken(Op::Brtrue, fact).has_value() &&
              !il::branch_taken(Op::Brfalse, fact).has_value() &&
              !il::branch_taken(Op::Beq, fact, fact).has_value() &&
              !il::branch_taken(Op::Beq, fact, {FactKind::Null}).has_value(),
              "mutable sealed reference acquired a value, truth or identity");
        prepare::FieldFacts casts(table);
        il::ManagedInput flow;
        casts.configure(flow);
        auto budget = casts.remaining();
        budget.casts = 1;
        casts.restrict_budget(budget);
        ir::ManagedBinding test{};
        test.symbol = type;
        test.value = {Kind::Ref, type};
        const auto evaluate = [&](ir::Fact value) {
            return flow.field_step(flow.field_context, ManagedOp::IsInstance, test, &value, 1, 1);
        };
        check(evaluate({}).kind == FactKind::Unknown && casts.remaining().casts == 1,
              "unknown input guessed a class");
        check(evaluate({FactKind::StringLiteral, 3}).kind == FactKind::Null &&
              casts.remaining().casts == 0 &&
              evaluate({FactKind::NonEmptyString}).kind == FactKind::Null,
              "failed type test not cached");
        casts.restrict_budget(budget);
        check(evaluate(fact).kind == FactKind::Unknown && casts.remaining().casts == 0,
              "optional cast proof refilled its budget");
    }
    check(references != 0, "fixture missing mutable reference static");
}

void test_literal_fields(types::InstantiationTable& table) {
    prepare::FieldFacts fields(table);
    il::ManagedInput input;
    fields.configure(input);
    const auto owner = table.core_type("String");
    unsigned lengths = 0, characters = 0;
    for (const auto id : table.instance_fields(owner)) {
        const auto field = bcl::CoreBootstrap::string_field(table, id);
        ir::ManagedBinding binding{};
        binding.symbol = id;
        binding.owner = {Kind::Ref, owner};
        binding.value = {Kind::I32, table.field(id).value};
        const auto read = [&](Fact fact) {
            return input.field_step(input.field_context, ManagedOp::LoadField, binding, &fact, 1, 1);
        };
        check(read({FactKind::NonNull}).kind == FactKind::Unknown, "reference supplied a length");
        if (field == bcl::StringField::Length) {
            ++lengths;
            for (uint32_t n : {0u, 1u, 4u}) {
                check(read({FactKind::StringLiteral, n}) == Fact{FactKind::I32, n},
                      "literal lost exact UTF-16 extent");
            }
        } else {
            ++characters;
            check(read({FactKind::StringLiteral, 4}).kind == FactKind::Unknown,
                  "literal length leaked into another field");
        }
    }
    check(lengths == 1 && characters != 0, "missing authenticated string fields");
}

void test_plans(const char* path, const std::filesystem::path& framework) {
    using loader::FrameworkInput;
    const metadata::CliImage image(ImageBytes(path).view());
    const FrameworkInput core(ImageBytes(framework / "System.Private.CoreLib.dll").view(), "win-x64");
    const FrameworkInput facade(ImageBytes(framework / "System.Runtime.dll").view(), "win-x64");
    const FrameworkInput collections(ImageBytes(framework / "System.Collections.dll").view(), "win-x64");
    const types::BindingScope scope({&image, &core.image(), &facade.image(), &collections.image()},
                                    {&core, &facade, &collections});
    types::InstantiationTable table(scope);
    test_literal_fields(table);
    const auto root = table.entry({0, image.resolve_i32("Nova.Tests.ProofCases", "Escaped", "i32(i32)")});
    test_ordinary_statics(table, table.method(root).owner);
    types::LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    const auto plan = [&](const char* name) {
        const auto token = image.resolve_i32("Nova.Tests.ProofCases", name, "i32(i32)");
        return prepare::plan_managed(table, table.entry({0, token}));
    };
    const auto compile = [&](const char* name) {
        const auto prepared = plan(name);
        const auto program = runtime::compile_calls(prepared, statics);
        for (const auto& method : prepared.methods) {
            const auto& code = program.method(method.id).code;
            interp::verify_encoding(method.checked, code);
            check_proofs(method.checked, code);
        }
        return program;
    };
    const auto invoke = [&](const runtime::CallProgram& program, std::int32_t input) {
        interp::Execution execution{1000};
        runtime::CallStatus status;
        const auto result = runtime::invoke_calls(program, statics, &input, 1, execution, {}, &status, &services);
        check(!status.faulted && execution.executed != 0, "invalid execution");
        return result;
    };
    const auto unsupported = [&](const char* name) {
        try {
            (void)plan(name);
        } catch (const Failure& failure) {
            if (failure.code == Error::Unsupported && failure.steps == 0 &&
                failure.token != 0 && image.method(failure.token).name == "Floating") {
                return;
            }
            throw;
        }
        check(false, name);
    };

    // A purely constant entry is prepared first. Pending and already emitted
    // methods must both widen if a later incoming edge contradicts the input.
    const auto first = compile("Constant");
    for (const auto name : {"Variable", "Mixed", "LateConflict"}) {
        unsupported(name);
    }
    check(invoke(first, -10) == 17 && invoke(first, 1) == 17 && invoke(first, INT32_MAX) == 17,
          "another request altered a published program");
    check(invoke(compile("LateAgreement"), 5) == 34, "identical inputs lost proof");
    check(invoke(compile("SameEnd"), 0) == 10, "equal lengths on distinct edges");
    const auto positive = compile("Positive");
    check(invoke(positive, -7) == 0 && invoke(positive, INT32_MAX) == INT32_MAX,
          "repeated field load lost the signed guard");
    const auto bounded_field = compile("Unsigned");
    check(invoke(bounded_field, 9) == 9 && invoke(bounded_field, 10) == -1 &&
          invoke(bounded_field, -1) == -1, "unsigned field bound");
    check(invoke(compile("ReadLoop"), 3) == 6, "loop did not recheck its field guard");
    for (const auto name : {"WrongEnd", "DifferentRoot", "DifferentField", "AliasStore",
                            "AliasCall", "AlternatePath"}) {
        unsupported(name);
    }
    unsupported("Variable");
    check(invoke(compile("Constant"), 10) == 17, "failed preparation poisoned independent entry");

    const auto separate = compile("Separate");
    const auto shared = compile("Shared");
    const auto reversed = compile("Reversed");
    const auto& calls = separate.entry().code.sites;
    check(calls.size() == 2 && calls[0].binding.symbol != calls[1].binding.symbol,
          "generic instances incorrectly merged");
    const auto& left = separate.method(calls[0].binding.symbol);
    const auto& right = separate.method(calls[1].binding.symbol);
    check(left.token == right.token && left.image == right.image, "fixture no longer shares MethodDef");
    check(interp::decode(left.code, interp::pc_for_il(left.code, 1)).op == Op::Br &&
          interp::decode(right.code, interp::pc_for_il(right.code, 1)).op == Op::Nop,
          "one generic instantiation overrode another");
    const auto& same = shared.entry().code.sites;
    check(same.size() == 2 && same[0].binding.symbol == same[1].binding.symbol,
          "same closed generic method has different symbols");
    const auto& merged = shared.method(same[0].binding.symbol).code;
    check(interp::decode(merged, interp::pc_for_il(merged, 1)).op == Op::Brfalse,
          "mixed arguments shared an invalid fact");
    check(invoke(reversed, 5) == 57 && invoke(shared, 6) == 57 && invoke(separate, -1) == 57,
          "changed plan leaked across roots");
    const auto effects = compile("Effects");
    check(invoke(effects, 0) == 12 && invoke(effects, 0) == 13, "missing or repeated static effect");

    const auto empty = compile("Empty");
    for (const auto name : {"NonEmpty", "UnknownSize", "MixedSize"}) {
        unsupported(name);
    }
    check(invoke(empty, 1) == 20, "empty array lost allocation or length");

    // Both constructors allocate the same closed class. The shared field
    // token alone cannot identify a value. Only the exact incoming state can.
    const auto fresh = compile("Fresh");
    const auto bounded = compile("SignedFloor");
    check(invoke(bounded, INT32_MAX) == 41 && invoke(bounded, -4) == 41,
          "signed floor lost on a wrapping input");
    unsupported("Early");
    unsupported("GreaterField");
    const auto zero = compile("FreshEmpty");
    const auto three = compile("FreshFull");
    const auto mixed = compile("FreshMixed");
    const auto write = compile("AfterWrite");
    uint32_t allocated = 0, readers = 0;
    for (const auto& site : write.entry().code.sites) {
        if (site.op == ManagedOp::NewObject) {
            allocated = site.result.type;
        }
        if (site.op == ManagedOp::Call || site.op == ManagedOp::CallVirt) {
            check(allocated && !site.input_facts.empty() &&
                  site.input_facts.front().object_type == allocated,
                  "field invalidation lost the allocated class");
            ++readers;
        }
    }
    check(readers == 2, "expected readers before and after field mutation");
    const auto probe = [&](const runtime::CallProgram& program) {
        for (const auto& site : program.entry().code.sites) {
            if (site.op == ManagedOp::Call || site.op == ManagedOp::CallVirt) {
                const auto& method = program.method(site.binding.symbol);
                check(image.method(method.token).name == "Inspect", "unexpected field reader");
                return interp::decode(method.code, interp::pc_for_il(method.code, 6)).op;
            }
        }
        check(false, "missing field reader");
        return Op::Nop;
    };
    check(probe(zero) == Op::Br && probe(three) == Op::Nop &&
          probe(mixed) == Op::Brfalse && probe(write) == Op::Brfalse, "field proof survived conflict");
    check(invoke(zero, 10) == 23 && invoke(three, 0) == 29 && invoke(mixed, 42) == 52 &&
          invoke(write, 1) == 52 && invoke(write, 0) == 46, "field proof crossed incoming edges");
    for (const auto name : {"AfterCall", "ViaAlias", "Escaped", "ConditionalWrite",
                            "ExposedAddress", "ConstructorEscape"}) {
        unsupported(name);
    }
    check(invoke(fresh, -1) == 31, "independent field store lost valid receiver evidence");
    const auto scalar_call = compile("ScalarCall");
    check(invoke(scalar_call, -7) == 24 && invoke(scalar_call, 42) == 73,
          "unrelated scalar call lost receiver proof or static effect");

    const auto repeated = compile("Repeated");
    check(invoke(repeated, -9) == 10 && invoke(repeated, 1) == 10,
          "equal normal exits or read-only alias lost field state");
    const auto normal = compile("NormalExit");
    check(invoke(normal, -7) == 1, "wrong transfer after a normal return");
    unsupported("Mutated");
    unsupported("Divergent");
    unsupported("Caught");
    const auto coexisting = compile("Coexisting");
    check(invoke(coexisting, 1) == 1 && invoke(coexisting, -1) == 1,
          "independent receiver rejected or retained the first receiver's fields");
    unsupported("HiddenConflict");
    const auto ordered = compile("Ordered");
    check(invoke(ordered, -2) == 7 && invoke(ordered, 4) == 13, "invalid repeated comparison");
    bool saw_order = false;
    for (const auto& method : plan("Ordered").methods) {
        auto copy = method.checked;
        for (const auto& site : copy.sites) {
            for (const auto& f : site.input_facts) check(!f.order_key, "foreign order key at call entry");
        }
        for (auto& proof : copy.proofs) {
            if (!proof.left.order_key || !proof.right.order_key) continue;
            saw_order = true;
            const auto before = aot::describe_managed_ir(copy);
            ++proof.left.order_key;
            check(before.front() == 7 && aot::describe_managed_ir(copy) != before,
                  "order evidence missing from AOT identity");
        }
    }
    check(saw_order, "relational proof was not exercised");
    unsupported("ReversedPair");
    unsupported("PartialTie");
    unsupported("MovedAlias");
    const auto with_delegate = compile("WithDelegate");
    check(invoke(with_delegate, -6) == -3, "unrelated delegate prevented ordinary fallback");

    const auto ordinary = plan("Coexisting");
    prepare::PlanLimits exact;
    exact.methods = static_cast<uint32_t>(ordinary.methods.size());
    exact.instructions = 0;
    exact.edges = 0;
    for (const auto& m : ordinary.methods) {
        exact.instructions += static_cast<uint32_t>(m.checked.instructions.size());
        for (const auto& site : m.checked.sites) if (site.binding.symbol) ++exact.edges;
    }
    (void)prepare::plan_managed(table, ordinary.entry, exact);
    for (int i : {0, 1, 2}) {
        auto short_limit = exact;
        if (i == 0) --short_limit.methods;
        else if (i == 1) --short_limit.instructions;
        else --short_limit.edges;
        try {
            (void)prepare::plan_managed(table, ordinary.entry, short_limit);
            check(false, "retry exceeded the publication limit");
        } catch (const Failure& f) {
            check(f.code == Error::LimitExceeded, "invalid retry failure");
        }
    }

    const auto cursor = compile("IndependentCursor");
    check(invoke(cursor, 1) == 10 && invoke(cursor, -3) == -6,
          "cursor captured the wrong receiver, generation or item");
    unsupported("WriteWhileReading");
    const auto producer = compile("ProducerLoop");
    check(invoke(producer, 2) == 44 && invoke(producer, -2) == 16,
          "producer transfer lost a normal loop iteration");
    unsupported("OtherProducer");
    unsupported("VariableLoop");

    const auto choose = compile("Choose");
    check(!choose.entry().code.switch_pcs.empty(), "fixture did not emit a switch");
    const int arms[] = {11, 7, 15, 3, 9};
    for (int selector : {INT32_MIN, -1, 0, 1, 2, 3, 4, 5, INT32_MAX}) {
        const auto expected = selector >= 0 && selector < 5 ? arms[selector] : -1;
        check(invoke(choose, selector) == expected, "wrong VM switch target");
    }
}

}  // namespace

int main(int argc, char** argv) {
    check(argc == 3, "expected ProofCases.dll and framework directory");
    try {
        test_branch_and_loop();
        test_switch_charges();
        std::puts("Switch selector bounds, IL targets and single-charge budgets passed");
        test_effects_and_aliases();
        test_references();
        test_bounds();
        test_guarded_read();
        std::puts("Branch proofs, budgets, joins, aliases, null and array lengths passed");
        test_plans(argv[1], argv[2]);
        std::puts("Cross-root proof isolation, delayed conflicts, generic calls and effects passed");
        std::puts("Fresh receiver fields, prior writes, escaped addresses and constructors passed");
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "unexpected proof failure %s token=%08x il=%08x\n",
                     failure.reason, failure.token, failure.il_offset);
        return 1;
    }
}
