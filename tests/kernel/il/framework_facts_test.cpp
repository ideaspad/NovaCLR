#include "bcl/net10/core_bootstrap.h"
#include "bcl/net10/type_queries.h"
#include "il/decode.h"
#include "il/facts.h"
#include "il/verify.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/field_facts.h"
#include "prepare/managed_plan.h"
#include "types/instantiation.h"
#include "types/layout_table.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>

namespace {

using novaclr::il::branch_taken;
using novaclr::il::Code;
using novaclr::il::Decoded;
using novaclr::il::fold;
using novaclr::ir::Fact;
using novaclr::ir::FactKind;
using novaclr::ir::Op;
using novaclr::metadata::CliImage;
using std::uint32_t;

void check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "framework branch fixture mismatch: %s\n", message);
        std::exit(1);
    }
}

struct ImageFile {
    std::vector<std::uint8_t> bytes;
    explicit ImageFile(const char* path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const std::streamoff size = file.tellg();
        check(size > 0 && size <= UINT32_MAX, "file size");
        bytes.resize(static_cast<std::size_t>(size));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(bytes.data()), size);
        check(file.good(), "short read");
    }
    novaclr::Bytes view() const {
        return {bytes.data(), static_cast<uint32_t>(bytes.size())};
    }
};

uint32_t expect(const std::vector<Decoded>& body, uint32_t il, Code expected) {
    for (const auto& item : body) {
        if (item.il_offset == il) {
            check(item.code == expected, "changed opcode");
            return item.operand;
        }
    }
    check(false, "absent IL position");
    return 0;
}

Fact number(uint32_t bits) {
    return {FactKind::I32, bits};
}

struct Observation {
    std::array<uint32_t, 8> offsets{};
    uint32_t count = 0;
    uint32_t position = novaclr::unknown_offset;
    std::int32_t result = -77;

    static void record(void* user, uint32_t, uint32_t il) noexcept {
        auto& self = *static_cast<Observation*>(user);
        if (self.count < self.offsets.size()) {
            self.offsets[self.count] = il;
        }
        ++self.count;
    }
};

Observation observe(const novaclr::interp::SlotCode& code, std::int32_t arg, uint32_t budget) {
    Observation seen;
    std::vector<uint32_t> slots(code.slot_count);
    novaclr::interp::Execution execution{budget};
    execution.trace = &Observation::record;
    execution.user = &seen;
    try {
        seen.result = novaclr::interp::execute(code, &arg, 1, slots.data(), execution);
    } catch (const novaclr::Failure& failure) {
        check(failure.code == novaclr::Error::LimitExceeded &&
              failure.steps == budget && execution.il_offset == failure.il_offset, "budget diagnosis");
        seen.position = failure.il_offset;
    }
    check(seen.count == execution.executed && seen.count <= seen.offsets.size(), "execution trace");
    return seen;
}

void proof_preserves_charge(const CliImage& cases) {
    const auto token = cases.resolve_i32("Nova.Tests.KernelCases", "Clamp", "i32(i32)");
    const auto body = cases.scalar_body(token);
    novaclr::il::ManagedInput managed{};
    managed.result = {novaclr::ir::Kind::I32, 0};
    managed.arguments = {managed.result};
    const novaclr::il::VerifyInput input{body.il, body.argument_count, body.local_count,
        body.max_stack, body.init_locals, true, nullptr, nullptr, &managed};
    const auto baseline = novaclr::interp::encode(novaclr::il::verify(input));

    struct Path { std::int32_t arg, result; uint32_t steps; };
    constexpr Path paths[] = {{-1, 0, 5}, {4, 4, 8}, {11, 10, 8}};
    for (const auto& path : paths) {
        // Test-only assumptions, valid exclusively for this exact input.
        // Runtime planners must source facts from proven caller operations.
        managed.argument_facts = {number(static_cast<uint32_t>(path.arg))};
        const auto specialized = novaclr::il::verify(input);
        check(!specialized.proofs.empty(), "missing branch proof");
        const auto code = novaclr::interp::encode(specialized);
        const auto expected = observe(baseline, path.arg, path.steps);
        check(expected.result == path.result && expected.count == path.steps, "baseline charge");
        for (uint32_t budget = 0; budget <= path.steps; ++budget) {
            const auto ordinary = observe(baseline, path.arg, budget);
            const auto reduced = observe(code, path.arg, budget);
            const bool done = budget == path.steps;
            check(reduced.result == (done ? path.result : -77) && reduced.count == budget &&
                  reduced.position == (done ? novaclr::unknown_offset : expected.offsets[budget]),
                  "first unpaid IL position");
            check(ordinary.result == reduced.result && ordinary.offsets == reduced.offsets &&
                  ordinary.count == reduced.count && ordinary.position == reduced.position,
                  "folded and ordinary traces disagree");
        }
    }
}

// These RVAs and IL offsets are observations of the pinned 10.0.14 win-x64
// implementation, used only as test coordinates. Check the official image
// before reading its method bodies. No native entry is executed.
void fill(const CliImage& cases, const CliImage& core) {
    const auto token = cases.resolve_i32("Nova.Tests.KernelCases", "Fill", "i32(i32)");
    const auto il = novaclr::il::decode(cases.body(token).il);
    const auto capacity = expect(il, 0xd, Code::LdcI4);
    expect(il, 0xe, Code::Newarr);
    const auto start = number(expect(il, 0x26, Code::LdcI4));
    const auto count = number(expect(il, 0x27, Code::LdcI4));
    expect(il, 0x28, Code::Call);
    check(capacity == 4 && start.bits == 1 && count.bits == 2, "Fill arguments");

    const auto array = novaclr::il::decode(core.pe().body(0x8241b8).il);
    check(expect(array, 1, Code::Brtrue) == 9 &&
          branch_taken(Op::Brtrue, {FactKind::Array, capacity}) == true, "array non-null");
    expect(array, 0xb, Code::Ldlen);
    expect(array, 0xc, Code::ConvI4);
    const auto length = fold(Op::ConvI4, {FactKind::NativeUInt32, capacity});
    check(expect(array, 0xd, Code::BleUn) == 0x14 &&
          branch_taken(Op::BleUn, start, length) == true, "array start");
    expect(array, 0x16, Code::Ldlen);
    expect(array, 0x17, Code::ConvI4);
    expect(array, 0x19, Code::Sub);
    check(expect(array, 0x1a, Code::BleUn) == 0x21 &&
          branch_taken(Op::BleUn, count, fold(Op::Sub, length, start)) == true, "array count");
    check(branch_taken(Op::BleUn, number(UINT32_MAX), length) == false &&
          !branch_taken(Op::BleUn, {}, length), "negative and unknown start");

    const auto span = novaclr::il::decode(core.pe().body(0x8805fc).il);
    expect(span, 7, Code::Ldfld);
    expect(span, 0xc, Code::ConvU);
    expect(span, 0xe, Code::Call);
    const auto helper = novaclr::il::decode(core.pe().body(0x8839c8).il);
    const auto eight = number(expect(helper, 0x239, Code::LdcI4));
    expect(helper, 0x23a, Code::ConvI);
    check(expect(helper, 0x23b, Code::BltUn) == 0x2d4, "span threshold target");
    const auto threshold = fold(Op::ConvI, eight);
    // This is a conditional proof. If the planner cannot prove the length
    // field of the Span, the unknown case must keep both edges executable.
    check(branch_taken(Op::BltUn, fold(Op::ConvU, count), threshold) == true &&
          !branch_taken(Op::BltUn, {}, threshold), "known vs unknown span length");
}

void dispatch(const CliImage& cases, const CliImage& core) {
    const auto token = cases.resolve_i32("Nova.Tests.KernelCases", "Dispatch", "i32(i32)");
    const auto il = novaclr::il::decode(cases.body(token).il);
    expect(il, 0x17, Code::Callvirt);
    expect(il, 0x3c, Code::Callvirt);
    check(expect(il, 0x41, Code::Brtrue) == 0x2b &&
          !branch_taken(Op::Brtrue, {}), "dynamic enumeration must not be folded");
    const auto add = novaclr::il::decode(core.pe().body(0x9d4978).il);
    expect(add, 9, Code::Stfld);
    expect(add, 0x1e, Code::Ldlen);
    expect(add, 0x1f, Code::ConvI4);
    check(expect(add, 0x20, Code::BgeUn) == 0x34, "list resize branch");
    const auto growth = novaclr::il::decode(core.pe().body(0x9d4d78).il);
    const auto factor = number(expect(growth, 9, Code::LdcI4));
    expect(growth, 0x12, Code::Mul);
    const auto initial = number(expect(growth, 0x15, Code::LdcI4));
    expect(growth, 0x18, Code::ConvU8);
    const auto limit = number(expect(growth, 0x19, Code::LdcI4));
    expect(growth, 0x1e, Code::ConvI8);
    check(expect(growth, 0x1f, Code::Ble) == 0x27 && limit.bits == 2147483591u,
          "wide capacity limit");
    // A wrapped i4 product with bit 31 set becomes positive after conv.u8.
    // Comparing the original i4 as signed would choose the incorrect edge.
    const auto over = fold(Op::Mul, factor, number(0x40000000u));
    const auto extended_limit = fold(Op::ConvI, limit);
    check(branch_taken(Op::Ble64, fold(Op::ConvU, over), extended_limit) == false &&
          branch_taken(Op::Ble64, fold(Op::ConvU, initial), extended_limit) == true &&
          !branch_taken(Op::Ble64, {}, extended_limit), "growth without sign confusion");
    const auto next = novaclr::il::decode(core.pe().body(0x9d5834).il);
    expect(next, 0x26, Code::Ldfld);
    check(expect(next, 0x2b, Code::BgeUn) == 0x54, "enumerator size branch");
    check(!branch_taken(Op::BgeUn, {}, number(0)) &&
          branch_taken(Op::BgeUn, number(0), number(0)) == true &&
          branch_taken(Op::BgeUn, number(0), number(1)) == false &&
          branch_taken(Op::BgeUn, number(1), number(1)) == true, "mutable size evidence");
}

void generic_bounds_and_string_indexing(const novaclr::loader::FrameworkInput& core) {
    using namespace novaclr;
    const types::BindingScope scope({&core.image()}, {&core});
    types::InstantiationTable table(scope);
    prepare::FieldFacts ff(table);

    // 1. Generic pure-IL folding (Int32.IsNegative / IsPositive / CompareTo,
    //    UInt32.CompareTo, and all ArgumentOutOfRangeException::ThrowIf* wrappers).
    const auto aor = table.core_type("ArgumentOutOfRangeException");
    const auto i32 = table.primitive(8);
    const auto u32 = table.primitive(9);
    const auto boolean = table.primitive(2);
    const auto find_method = [&](types::TypeId owner, std::string_view name) {
        const auto def = table.type(owner).definition;
        const auto& img = scope.image(def.image);
        const auto& rows = img.tables();
        const auto first = rows.column(def.token, 5);
        const auto last = (def.token & 0xffffffu) == rows.rows(2) ? rows.rows(6) + 1
                                                                  : rows.column(def.token + 1, 5);
        for (uint32_t row = first; row < last; ++row) {
            const uint32_t tok = 0x06000000u | row;
            if (img.method(tok).name == name) {
                return table.declared_method(owner, tok);
            }
        }
        check(false, "missing framework method");
        return types::MethodId{0};
    };

    // Locate closed MethodSpec instantiations in CoreLib by owner, name, and single type arg.
    const auto find_spec = [&](types::TypeId owner, std::string_view name, types::TypeId arg) {
        const auto& img = scope.image(0);
        const auto& rows = img.tables();
        const auto owner_tok = table.type(owner).definition.token;
        const auto mod = table.module_type(0);
        for (uint32_t row = 1; row <= rows.rows(0x2b); ++row) {
            const uint32_t spec = 0x2b000000u | row;
            const uint32_t raw = rows.column(spec, 0);
            if (raw & 1u) continue;
            const uint32_t mdef = 0x06000000u | (raw >> 1);
            const auto info = img.method(mdef);
            if (info.owner != owner_tok || info.name != name) continue;
            const auto sig = rows.blob(rows.column(spec, 1));
            if (sig.size != 3 || sig.data[0] != 0x0a || sig.data[1] != 1 ||
                sig.data[2] != table.type(arg).element) {
                continue;
            }
            const auto id = table.bind_method_in(mod, spec);
            if (table.method(id).arguments.size() == 1 && table.method(id).arguments[0] == arg) {
                return id;
            }
        }
        check(false, "missing generic framework MethodSpec");
        return types::MethodId{0};
    };

    const auto throw_neg_i32 = find_spec(aor, "ThrowIfNegative", i32);
    const auto throw_less_i32 = find_spec(aor, "ThrowIfLessThan", i32);
    const auto throw_gt_i32 = find_spec(aor, "ThrowIfGreaterThan", i32);
    const auto throw_gt_u32 = find_spec(aor, "ThrowIfGreaterThan", u32);
    const auto is_negative = find_method(i32, "IsNegative");
    const auto is_positive = find_method(i32, "IsPositive");

    const Fact low{FactKind::I32, 0x80000000u}, high{FactKind::I32, 0x7fffffffu};
    const Fact yes{FactKind::I32, 1}, no{FactKind::I32, 0};
    const Fact nonnegative{FactKind::I32AtLeast, 0}, mixed{FactKind::I32AtLeast, UINT32_MAX};

    ir::ManagedBinding neg_binding{};
    neg_binding.constrained_type = i32;
    neg_binding.symbol = is_negative;
    neg_binding.value = {ir::Kind::I32, boolean};
    const Fact below10{FactKind::BelowUnsigned, 10};
    check(ff.fold_call(throw_neg_i32, {low, {}}, neg_binding, &low, 1) == yes &&
          ff.fold_call(throw_neg_i32, {high, {}}, neg_binding, &high, 1) == no &&
          ff.fold_call(throw_neg_i32, {nonnegative, {}}, neg_binding, &nonnegative, 1) == no &&
          ff.fold_call(throw_neg_i32, {mixed, {}}, neg_binding, &mixed, 1) == Fact{} &&
          ff.fold_call(throw_neg_i32, {below10, {}}, neg_binding, &below10, 1) == no,
          "generic Int32.IsNegative folding");

    ir::ManagedBinding pos_binding{};
    pos_binding.constrained_type = i32;
    pos_binding.symbol = is_positive;
    pos_binding.value = {ir::Kind::I32, boolean};
    check(ff.fold_call(throw_neg_i32, {no, {}}, pos_binding, &no, 1) == yes &&
          ff.fold_call(throw_neg_i32, {nonnegative, {}}, pos_binding, &nonnegative, 1) == yes &&
          ff.fold_call(throw_neg_i32, {mixed, {}}, pos_binding, &mixed, 1) == Fact{},
          "generic Int32.IsPositive folding");

    // Extract the IComparable<T>::CompareTo MemberRef from ThrowIfLessThan<T>.
    const auto call_token_in = [&](types::MethodId caller) {
        const auto def = table.method(caller).definition;
        for (const auto& ins : il::decode(scope.image(def.image).body(def.token).il)) {
            if (ins.code == Code::Callvirt) return table.bind_method(caller, ins.operand);
        }
        check(false, "missing callvirt in ThrowIf*");
        return types::MethodId{0};
    };

    ir::ManagedBinding cmp_i32{};
    cmp_i32.constrained_type = i32;
    cmp_i32.symbol = call_token_in(throw_less_i32);
    cmp_i32.value = {ir::Kind::I32, i32};
    const auto cmp = [&](types::MethodId wrapper, Fact a, Fact b) {
        const Fact args[] = {{FactKind::NonNull}, b};
        return ff.fold_call(wrapper, {a, b, {}}, cmp_i32, args, 2);
    };
    check(cmp(throw_less_i32, low, high) == Fact{FactKind::I32, UINT32_MAX} &&
          cmp(throw_less_i32, high, low) == yes &&
          cmp(throw_less_i32, high, high) == no &&
          cmp(throw_less_i32, {}, low) == Fact{} &&
          cmp(throw_less_i32, low, {}) == Fact{} &&
          cmp(throw_less_i32, nonnegative, no) == nonnegative &&
          cmp(throw_less_i32, nonnegative, low) == yes &&
          cmp(throw_less_i32, mixed, no) == Fact{} &&
          cmp(throw_less_i32, nonnegative, high) == Fact{} &&
          cmp(throw_less_i32, {FactKind::I32AtLeast, high.bits}, high) == no,
          "generic Int32.CompareTo folding in ThrowIfLessThan");
    // Same generic evaluator works for ThrowIfGreaterThan<int> too!
    check(cmp(throw_gt_i32, low, high) == Fact{FactKind::I32, UINT32_MAX} &&
          cmp(throw_gt_i32, nonnegative, no) == nonnegative &&
          cmp(throw_gt_i32, mixed, no) == Fact{},
          "generic Int32.CompareTo folding in ThrowIfGreaterThan");
    // Wrong constraint (UInt32 does not implement IComparable<Int32>) must not fold.
    cmp_i32.constrained_type = u32;
    check(cmp(throw_less_i32, low, high) == Fact{}, "mismatched constraint must reject");
    // Unrelated caller (does not call CompareTo via ldarga) must not fold.
    cmp_i32.constrained_type = i32;
    check(cmp(throw_neg_i32, low, high) == Fact{}, "unrelated caller must not fold byref");

    // UInt32.CompareTo via ThrowIfGreaterThan<uint>:
    ir::ManagedBinding cmp_u32{};
    cmp_u32.constrained_type = u32;
    cmp_u32.symbol = call_token_in(throw_gt_u32);
    cmp_u32.value = {ir::Kind::I32, i32};
    const Fact u_args[] = {{FactKind::NonNull}, Fact{FactKind::I32, 5}};
    check(ff.fold_call(throw_gt_u32, {{FactKind::BelowUnsigned, 5}, Fact{FactKind::I32, 5}, {}},
                       cmp_u32, u_args, 2) == Fact{FactKind::I32, UINT32_MAX} &&
          ff.fold_call(throw_gt_u32, {Fact{FactKind::I32, 5}, Fact{FactKind::I32, 5}, {}},
                       cmp_u32, u_args, 2) == no &&
          ff.fold_call(throw_gt_u32, {Fact{FactKind::I32, 10}, Fact{FactKind::I32, 5}, {}},
                       cmp_u32, u_args, 2) == yes,
          "generic UInt32.CompareTo folding");

    // Exhausted result budget must conservatively return Unknown.
    prepare::FieldFacts empty_budget(table);
    empty_budget.restrict_budget({0, 0, 0, 0});
    check(empty_budget.fold_call(throw_neg_i32, {low, {}}, neg_binding, &low, 1) == Fact{} &&
          empty_budget.fold_call(throw_less_i32, {low, high, {}}, cmp_i32, u_args, 2) == Fact{},
          "exhausted budget must not fold");

    // 2. String::get_Chars with FieldFacts::step and relational order_key (positive & negative).
    const auto str = table.core_type("String");
    const auto get_chars = find_method(str, "get_Chars");
    types::FieldId str_len_field = 0, first_char_field = 0;
    for (const auto fid : table.instance_fields(str)) {
        const auto kind = bcl::CoreBootstrap::string_field(table, fid);
        if (kind == bcl::StringField::Length) str_len_field = fid;
        if (kind == bcl::StringField::FirstChar) first_char_field = fid;
    }
    check(str_len_field && first_char_field, "missing String fields");

    const auto def = table.method(get_chars).definition;
    const auto body = scope.image(def.image).body(def.token);
    struct Binder {
        types::InstantiationTable* table;
        types::MethodId caller;
    } binder{&table, get_chars};
    il::ManagedInput managed{};
    managed.arguments = {{ir::Kind::Ref, str}, {ir::Kind::I32, i32}};
    managed.result = {ir::Kind::I32, table.primitive(3)};
    managed.compatible = [](void*, ir::ValueType a, ir::ValueType b) { return a == b; };
    managed.primitive = [](void* ctx, std::uint8_t el) {
        return static_cast<Binder*>(ctx)->table->primitive(el);
    };
    managed.describe = [](void*, uint32_t id) -> ir::ValueType {
        return {ir::Kind::I32, id};
    };
    managed.bind = [](void* ctx, ir::ManagedOp op, uint32_t tok, uint32_t) -> ir::ManagedBinding {
        auto& b = *static_cast<Binder*>(ctx);
        ir::ManagedBinding out{};
        if (op == ir::ManagedOp::LoadField || op == ir::ManagedOp::FieldAddress) {
            out.symbol = b.table->bind_field(b.caller, tok);
            const auto& f = b.table->field(out.symbol);
            out.owner = {ir::Kind::Ref, f.owner};
            out.value = {ir::Kind::I32, f.value};
        } else if (op == ir::ManagedOp::Call) {
            out.symbol = b.table->bind_method(b.caller, tok);
            const auto& m = b.table->method(out.symbol);
            for (const auto p : m.parameters) {
                const auto& pt = b.table->type(p);
                out.parameters.push_back(pt.element == 0x10
                    ? ir::ValueType{ir::Kind::ByRef, pt.arguments[0]}
                    : ir::ValueType{pt.element == 0x18 ? ir::Kind::NativeInt : ir::Kind::I32, p});
            }
            const auto& rt = b.table->type(m.result);
            out.value = rt.element == 1 ? ir::ValueType{}
                      : rt.element == 0x10 ? ir::ValueType{ir::Kind::ByRef, rt.arguments[0]}
                      : ir::ValueType{ir::Kind::I32, m.result};
        }
        return out;
    };
    ff.configure(managed);

    const auto has_throw_site = [&](const ir::CheckedMethod& checked) {
        for (const auto& site : checked.sites) {
            if (site.op == ir::ManagedOp::Call && site.binding.symbol) {
                const auto tdef = table.method(site.binding.symbol).definition;
                if (scope.image(tdef.image).method(tdef.token).name == "ThrowIndexOutOfRangeException") {
                    return true;
                }
            }
        }
        return false;
    };

    // Positive: proven (uint)index < (uint)this._stringLength prunes ThrowIndexOutOfRangeException!
    managed.argument_facts = {
        {FactKind::NonNull, str_len_field, 0, 0, 0, 2},
        {FactKind::I32AtLeast, 0, 0, 0, 0, 1}
    };
    const auto folded = il::verify({body.il, 2, 0, body.max_stack, body.init_locals, true,
                                    &binder, nullptr, &managed});
    check(!has_throw_site(folded) && folded.proofs.size() == 1 && folded.proofs[0].taken,
          "proven String::get_Chars bounds must fold throw branch");

    // Negative 1: unchecked call keeps ThrowIndexOutOfRangeException reachable!
    managed.argument_facts = {{}, {}};
    const auto unchecked = il::verify({body.il, 2, 0, body.max_stack, body.init_locals, true,
                                       &binder, nullptr, &managed});
    check(has_throw_site(unchecked) && unchecked.proofs.empty(),
          "unchecked String::get_Chars must keep throw path");

    // Negative 2: wrong FieldId (_firstChar instead of _stringLength) must NOT fold!
    managed.argument_facts = {
        {FactKind::NonNull, first_char_field, 0, 0, 0, 2},
        {FactKind::I32AtLeast, 0, 0, 0, 0, 1}
    };
    const auto wrong_field = il::verify({body.il, 2, 0, body.max_stack, body.init_locals, true,
                                         &binder, nullptr, &managed});
    check(has_throw_site(wrong_field) && wrong_field.proofs.empty(),
          "wrong FieldId must not fold String::get_Chars");

    // Negative 3: reversed order_key (index > length) keeps ThrowIndexOutOfRangeException reachable!
    managed.argument_facts = {
        {FactKind::NonNull, str_len_field, 0, 0, 0, 1},
        {FactKind::I32AtLeast, 0, 0, 0, 0, 2}
    };
    const auto reversed = il::verify({body.il, 2, 0, body.max_stack, body.init_locals, true,
                                      &binder, nullptr, &managed});
    check(has_throw_site(reversed) && reversed.proofs.size() == 1 && !reversed.proofs[0].taken,
          "out-of-range order_key must keep throw path");

    // 3. Static initonly NativeInt without .cctor folds to NativeUInt32(0) (e.g. IntPtr.Zero / UIntPtr.Zero).
    const auto find_static_field = [&](types::TypeId owner, const char* name) -> types::FieldId {
        for (const auto fid : table.static_fields(owner)) {
            const auto fd = table.field(fid).definition;
            const auto& tables = scope.image(fd.image).tables();
            if (tables.string(tables.column(fd.token, 1)) == name) return fid;
        }
        return 0;
    };
    const auto intptr_zero = find_static_field(table.primitive(0x18), "Zero");
    const auto uintptr_zero = find_static_field(table.primitive(0x19), "Zero");
    check(intptr_zero && uintptr_zero, "missing IntPtr/UIntPtr Zero");
    ir::ManagedBinding load_zero{};
    load_zero.symbol = intptr_zero;
    load_zero.value = {ir::Kind::NativeInt, table.primitive(0x18)};
    check(managed.field_step(managed.field_context, ir::ManagedOp::LoadStatic, load_zero, nullptr, 0, 0) ==
              Fact{FactKind::NativeUInt32, 0},
          "IntPtr.Zero static initonly without .cctor must fold to 0");
    load_zero.symbol = uintptr_zero;
    load_zero.value = {ir::Kind::NativeInt, table.primitive(0x19)};
    check(managed.field_step(managed.field_context, ir::ManagedOp::LoadStatic, load_zero, nullptr, 0, 0) ==
              Fact{FactKind::NativeUInt32, 0},
          "UIntPtr.Zero static initonly without .cctor must fold to 0");
    // Non-NativeInt static initonly (e.g. String.Empty) must NOT fold via the NativeInt rule.
    const auto str_empty = find_static_field(str, "Empty");
    check(str_empty != 0, "missing String.Empty");
    ir::ManagedBinding load_empty{};
    load_empty.symbol = str_empty;
    load_empty.value = {ir::Kind::NativeInt, table.primitive(0x18)};
    check(managed.field_step(managed.field_context, ir::ManagedOp::LoadStatic, load_empty, nullptr, 0, 0) ==
              Fact{},
          "mismatched element type must not fold as NativeUInt32(0)");

    // 4. Static CoreLib capability queries (X86IsSupported / VectorAcceleration) fold inside immutable calls
    //    (e.g. PackedSpanHelpers::get_PackedIndexOfIsSupported() -> 0 on scalar-only profile).
    const auto packed_helpers = table.core_type("PackedSpanHelpers");
    const auto packed_supported = find_method(packed_helpers, "get_PackedIndexOfIsSupported");
    check(packed_supported != 0, "missing PackedSpanHelpers::get_PackedIndexOfIsSupported");
    ir::ManagedBinding packed_binding{};
    packed_binding.symbol = packed_supported;
    packed_binding.value = {ir::Kind::I32, table.primitive(2)};
    check(ff.fold_call(get_chars, {}, packed_binding, nullptr, 0) == Fact{FactKind::I32, 0},
          "PackedSpanHelpers::get_PackedIndexOfIsSupported must fold to 0");
}

void dead_block_pointer_conversion(const novaclr::loader::FrameworkInput& core) {
    namespace il = novaclr::il;
    namespace ir = novaclr::ir;
    namespace types = novaclr::types;
    using novaclr::Error;
    using novaclr::Failure;

    // 1. Raw-IL ADR-0029 #1 positive & negative matrix for dead-block conv.u/conv.i on ByRef.
    static constexpr ir::ValueType u64{ir::Kind::I64, 11};
    static constexpr ir::ValueType i32{ir::Kind::I32, 8};
    static constexpr ir::ValueType ptr{ir::Kind::NativeInt, 100};
    il::ManagedInput managed{};
    managed.arguments = {u64, u64, i32};
    managed.locals = {u64};
    managed.result = u64;
    managed.compatible = [](void*, ir::ValueType a, ir::ValueType b) {
        return a.kind == b.kind &&
               (a.type == b.type || a.kind == ir::Kind::I32 ||
                a.kind == ir::Kind::I64 || a.kind == ir::Kind::NativeInt);
    };
    managed.bind_signature = [](void*, ir::ManagedOp, uint32_t tok, uint32_t) -> ir::ManagedBinding {
        ir::ManagedBinding out{};
        out.symbol = tok;
        if (tok == 0x06000001u) {
            out.parameters = {u64, u64, ptr};
            out.value = u64;
        } else {
            out.parameters = {i32};
            out.value = i32;
        }
        return out;
    };
    managed.bind = [](void*, ir::ManagedOp, uint32_t tok, uint32_t offset) -> ir::ManagedBinding {
        if (tok == 0x06000001u) {
            throw Failure{Error::Unsupported, "Unrepresented managed value type",
                          novaclr::unknown_offset, offset};
        }
        ir::ManagedBinding out{};
        out.symbol = tok;
        out.parameters = {i32};
        out.value = i32;
        return out;
    };
    const auto run_il = [&](const std::vector<std::uint8_t>& bytes) {
        return il::verify({{bytes.data(), static_cast<uint32_t>(bytes.size())},
                           3, 1, 4, false, true, nullptr, nullptr, &managed});
    };
    const auto expect_reject = [&](const std::vector<std::uint8_t>& bytes, Error code,
                                   uint32_t offset, const char* label) {
        try {
            (void)run_il(bytes);
        } catch (const Failure& f) {
            check(f.code == code && f.il_offset == offset, label);
            return;
        }
        check(false, label);
    };

    // Dead arm: ldc.i4.0; brfalse.s 16; ldarg.0; ldarg.1; ldloca.s 0; conv.u; call PtrFn; pop; ldloc.0; ret; ldarg.0; ret
    std::vector<std::uint8_t> dead_conv_u{
        0x16, 0x2c, 0x0d,
        0x02, 0x03, 0x12, 0x00, 0xe0, 0x28, 0x01, 0x00, 0x00, 0x06, 0x26, 0x06, 0x2a,
        0x02, 0x2a
    };
    const auto no_calls = [](const ir::CheckedMethod& m) {
        for (const auto& s : m.sites) {
            if (s.op == ir::ManagedOp::Call) return false;
        }
        return true;
    };
    const auto ok_u = run_il(dead_conv_u);
    check(ok_u.proofs.size() == 1 && ok_u.proofs[0].taken && no_calls(ok_u),
          "dead-block conv.u must pass and prune call");

    auto dead_conv_i = dead_conv_u;
    dead_conv_i[7] = 0xd3; // conv.i
    const auto ok_i = run_il(dead_conv_i);
    check(ok_i.proofs.size() == 1 && ok_i.proofs[0].taken && no_calls(ok_i),
          "dead-block conv.i must pass and prune call");

    // Live arm conv.u / conv.i / unknown branch must reject with Unsupported at offset 7.
    auto live_conv_u = dead_conv_u;
    live_conv_u[0] = 0x17; // ldc.i4.1
    expect_reject(live_conv_u, Error::Unsupported, 7, "live conv.u must reject");
    auto live_conv_i = dead_conv_i;
    live_conv_i[0] = 0x17;
    expect_reject(live_conv_i, Error::Unsupported, 7, "live conv.i must reject");
    auto unknown_conv_u = dead_conv_u;
    unknown_conv_u[0] = 0x04; // ldarg.2 (unknown i32)
    expect_reject(unknown_conv_u, Error::Unsupported, 7, "unknown-branch conv.u must reject");

    // Invalid dead-block conv.i4 on ByRef must still reject.
    expect_reject({0x16, 0x2c, 0x06, 0x12, 0x00, 0x69, 0x26, 0x02, 0x2a, 0x02, 0x2a},
                  Error::Unsupported, 5, "dead conv.i4 on ByRef must reject");
    // Invalid dead-block conv.u on null/Ref must still reject with BadImage.
    expect_reject({0x16, 0x2c, 0x05, 0x14, 0xe0, 0x26, 0x02, 0x2a, 0x02, 0x2a},
                  Error::BadImage, 4, "dead conv.u on Ref must reject BadImage");
    // Dead-block wrong call arg type (NativeInt -> I32) must still reject with BadImage.
    expect_reject({0x16, 0x2c, 0x0b, 0x12, 0x00, 0xe0, 0x28, 0x02, 0x00, 0x00, 0x06, 0x26, 0x02, 0x2a, 0x02, 0x2a},
                  Error::BadImage, 6, "dead NativeInt->I32 arg mismatch must reject BadImage");
    // Dead-block missing conv.u (ByRef -> NativeInt) must still reject with BadImage.
    expect_reject({0x16, 0x2c, 0x0c, 0x02, 0x03, 0x12, 0x00, 0x28, 0x01, 0x00, 0x00, 0x06, 0x26, 0x02, 0x2a, 0x02, 0x2a},
                  Error::BadImage, 7, "dead ByRef->ptr missing conv.u must reject BadImage");
    // Dead-block ldloca+conv.u merging into live uninitialized ldloc.0 must reject.
    expect_reject({0x16, 0x2c, 0x04, 0x12, 0x00, 0xe0, 0x26, 0x06, 0x2a},
                  Error::Unsupported, 7, "dead conv.u must not leak local init to live merge");
    // Dead-block plain uninitialized ldloc.0 without conv.u must reject.
    expect_reject({0x16, 0x2c, 0x02, 0x06, 0x2a, 0x02, 0x2a},
                  Error::Unsupported, 3, "dead plain uninit local read must reject");
    // Live pointer call without ByRef (ldc.i4.0; conv.u; call PtrFn) must reject.
    expect_reject({0x02, 0x03, 0x16, 0xe0, 0x28, 0x01, 0x00, 0x00, 0x06, 0x2a},
                  Error::Unsupported, 4, "live pointer-param call must reject");

    // 2. End-to-end CoreLib planning of Math::BigMul (0x0600063e), UInt128::op_Multiply, Int128::op_Multiply.
    const types::BindingScope scope({&core.image()}, {&core});
    types::InstantiationTable table(scope);
    const auto math = table.core_type("Math");
    const auto u128 = table.core_type("UInt128");
    const auto i128 = table.core_type("Int128");
    const auto bigmul_u64 = table.declared_method(math, 0x0600063eu);
    const auto plan_u64 = novaclr::prepare::plan_managed(table, bigmul_u64);
    bool saw_fallback = false, saw_multiply_no_flags = false;
    for (const auto& m : plan_u64.methods) {
        const auto name = scope.image(m.definition.image).method(m.definition.token).name;
        if (name.find("SoftwareFallback") != std::string_view::npos) saw_fallback = true;
        if (name == "MultiplyNoFlags") saw_multiply_no_flags = true;
    }
    check(saw_fallback && !saw_multiply_no_flags,
          "Math::BigMul must plan software fallback and prune Bmi2 MultiplyNoFlags");

    // Plan Math::BigMul(uint64, uint64)->UInt128, Math::BigMul(int64, int64)->Int128,
    // and UInt128/Int128::op_Multiply (all call 0x0600063e via uninitialized local out param).
    const auto find_by_sig = [&](types::TypeId owner, std::string_view name, uint32_t arity,
                                 types::TypeId result_type) -> types::MethodId {
        const auto td = table.type(owner).definition;
        const auto& tables = scope.image(td.image).tables();
        const uint32_t first = tables.column(td.token, 5);
        const uint32_t next_row = (td.token & 0xffffffu) + 1;
        const uint32_t end = next_row <= tables.rows(2)
            ? tables.column(0x02000000u | next_row, 5) : tables.rows(6) + 1;
        for (uint32_t row = first; row < end; ++row) {
            const uint32_t tok = 0x06000000u | row;
            if (scope.image(td.image).method(tok).name != name) continue;
            const auto id = table.declared_method(owner, tok);
            const auto& mi = table.method(id);
            if (mi.parameters.size() == arity && mi.result == result_type) return id;
        }
        return 0;
    };
    const auto bigmul_u128 = find_by_sig(math, "BigMul", 2, u128);
    const auto bigmul_i128 = find_by_sig(math, "BigMul", 2, i128);
    const auto u128_mul = find_by_sig(u128, "op_Multiply", 2, u128);
    const auto i128_mul = find_by_sig(i128, "op_Multiply", 2, i128);
    check(bigmul_u128 && bigmul_i128 && u128_mul && i128_mul, "missing 128-bit BigMul/op_Multiply");
    (void)novaclr::prepare::plan_managed(table, bigmul_u128);
    (void)novaclr::prepare::plan_managed(table, bigmul_i128);
    (void)novaclr::prepare::plan_managed(table, u128_mul);
    (void)novaclr::prepare::plan_managed(table, i128_mul);
}

void wave5_bitwise_rva_type_and_string_bounds(const novaclr::loader::FrameworkInput& core) {
    using namespace novaclr;
    const types::BindingScope scope({&core.image()}, {&core});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    prepare::FieldFacts ff(table);
    il::ManagedInput managed{};
    ff.configure(managed);

    const auto find_type = [&](const char* ns, const char* name) {
        return table.bind_type_in(table.module_type(0), scope.find_type(0, ns, name).token);
    };
    const auto find_methods = [&](types::TypeId owner, std::string_view name) {
        std::vector<types::MethodId> out;
        const auto td = table.type(owner).definition;
        const auto& rows = scope.image(td.image).tables();
        const uint32_t first = rows.column(td.token, 5);
        const uint32_t end = (td.token & 0xffffffu) == rows.rows(2)
            ? rows.rows(6) + 1u : rows.column(td.token + 1u, 5);
        for (uint32_t r = first; r < end; ++r) {
            const uint32_t tok = 0x06000000u | r;
            if (scope.image(td.image).method(tok).name == name) {
                out.push_back(table.declared_method(owner, tok));
            }
        }
        return out;
    };

    // 1. FieldFacts::step ManagedOp::Numeric RemUn/DivUn bounds + strict negatives.
    {
        ir::ManagedBinding rem_u{};
        rem_u.numeric = ir::Numeric::RemUn;
        rem_u.value = {ir::Kind::I32, table.primitive(8)};
        Fact slots[2]{};

        slots[0] = {}; slots[1] = {FactKind::I32, 10};
        check(managed.field_step(managed.field_context, ir::ManagedOp::Numeric, rem_u, slots, 2, 2) ==
                  Fact{FactKind::BelowUnsigned, 10}, "RemUn unknown % 10 -> BelowUnsigned(10)");
        slots[0] = {FactKind::BelowUnsigned, 5}; slots[1] = {FactKind::I32, 10};
        check(managed.field_step(managed.field_context, ir::ManagedOp::Numeric, rem_u, slots, 2, 2) ==
                  Fact{FactKind::BelowUnsigned, 5}, "RemUn tighter BelowUnsigned");
        slots[0] = {FactKind::I32, 23}; slots[1] = {FactKind::I32, 10};
        check(managed.field_step(managed.field_context, ir::ManagedOp::Numeric, rem_u, slots, 2, 2) ==
                  Fact{FactKind::I32, 3}, "RemUn exact fold");
        slots[0] = {}; slots[1] = {FactKind::I32, 1};
        check(managed.field_step(managed.field_context, ir::ManagedOp::Numeric, rem_u, slots, 2, 2) ==
                  Fact{FactKind::I32, 0}, "RemUn mod 1 -> 0");
        slots[0] = {}; slots[1] = {FactKind::I32, 0};
        check(managed.field_step(managed.field_context, ir::ManagedOp::Numeric, rem_u, slots, 2, 2) ==
                  Fact{}, "RemUn mod 0 must not fold");

        ir::ManagedBinding div_u = rem_u;
        div_u.numeric = ir::Numeric::DivUn;
        slots[0] = {}; slots[1] = {FactKind::I32, 2};
        check(managed.field_step(managed.field_context, ir::ManagedOp::Numeric, div_u, slots, 2, 2) ==
                  Fact{FactKind::BelowUnsigned, 0x80000000u}, "DivUn unknown / 2");
        slots[0] = {FactKind::BelowUnsigned, 32}; slots[1] = {FactKind::I32, 8};
        check(managed.field_step(managed.field_context, ir::ManagedOp::Numeric, div_u, slots, 2, 2) ==
                  Fact{FactKind::BelowUnsigned, 4}, "DivUn BelowUnsigned(32) / 8");
        slots[0] = {}; slots[1] = {FactKind::I32, 1};
        check(managed.field_step(managed.field_context, ir::ManagedOp::Numeric, div_u, slots, 2, 2) ==
                  Fact{}, "DivUn unknown / 1 cannot fit UINT32_MAX + 1");
        slots[0] = {}; slots[1] = {FactKind::I32, 0};
        check(managed.field_step(managed.field_context, ir::ManagedOp::Numeric, div_u, slots, 2, 2) ==
                  Fact{}, "DivUn / 0 must not fold");

        // Signed Rem and wide I64 RemUn must stay Unknown.
        ir::ManagedBinding signed_rem = rem_u;
        signed_rem.numeric = ir::Numeric::Rem;
        slots[0] = {}; slots[1] = {FactKind::I32, 10};
        check(managed.field_step(managed.field_context, ir::ManagedOp::Numeric, signed_rem, slots, 2, 2) ==
                  Fact{}, "signed Rem must stay unknown");
        ir::ManagedBinding wide_rem = rem_u;
        wide_rem.value = {ir::Kind::I64, table.primitive(11)};
        check(managed.field_step(managed.field_context, ir::ManagedOp::Numeric, wide_rem, slots, 2, 2) ==
                  Fact{}, "I64 RemUn must stay unknown");
    }

    // 2. Generic RVA byte-table upper bounds for BitOperations & UInt32::Log2 + CoreLib planning.
    {
        const auto bit_ops = find_type("System.Numerics", "BitOperations");
        const auto u32 = table.primitive(9);
        const auto u64 = table.primitive(11);
        const auto nuint = table.primitive(0x19);
        const Fact unknown{};
        for (const auto m : find_methods(bit_ops, "Log2")) {
            const auto p0 = table.method(m).parameters[0];
            const auto expected = p0 == u32 ? Fact{FactKind::BelowUnsigned, 32}
                                            : Fact{FactKind::BelowUnsigned, 64};
            check(ff.normal_result(m, &unknown, 1) == expected,
                  "BitOperations::Log2 RVA byte-table upper bound");
            (void)prepare::plan_managed(table, m);
        }
        for (const auto m : find_methods(bit_ops, "Log2SoftwareFallback")) {
            check(ff.normal_result(m, &unknown, 1) == Fact{FactKind::BelowUnsigned, 32},
                  "Log2SoftwareFallback RVA byte-table upper bound");
            (void)prepare::plan_managed(table, m);
        }
        for (const auto m : find_methods(bit_ops, "LeadingZeroCount")) {
            const auto p0 = table.method(m).parameters[0];
            const auto expected = p0 == u32 ? Fact{FactKind::BelowUnsigned, 33}
                                            : Fact{FactKind::BelowUnsigned, 65};
            check(ff.normal_result(m, &unknown, 1) == expected,
                  "BitOperations::LeadingZeroCount range bound");
            (void)prepare::plan_managed(table, m);
        }
        for (const auto m : find_methods(bit_ops, "TrailingZeroCount")) {
            const auto p0 = table.method(m).parameters[0];
            if (p0 == u32) {
                check(ff.normal_result(m, &unknown, 1) == Fact{FactKind::BelowUnsigned, 33},
                      "BitOperations::TrailingZeroCount(uint32) range bound");
            }
            (void)prepare::plan_managed(table, m);
        }
        const auto u32_log2 = find_methods(u32, "Log2").front();
        check(ff.normal_result(u32_log2, &unknown, 1) == Fact{FactKind::BelowUnsigned, 32},
              "UInt32::Log2 propagates BelowUnsigned(32)");
        // Exhausted budget must not fold BitOperations::Log2.
        prepare::FieldFacts zero_ff(table);
        zero_ff.restrict_budget({0, 0, 0, 0});
        check(zero_ff.normal_result(u32_log2, &unknown, 1) == Fact{},
              "exhausted budget must not fold RVA byte table");
        (void)u64;
        (void)nuint;

        // End-to-end CoreLib plans that previously failed 060039e8 (ThrowIndexOutOfRangeException):
        const auto fmt_helpers = find_type("System.Buffers.Text", "FormattingHelpers");
        bool saw_count_u32 = false;
        for (const auto m : find_methods(fmt_helpers, "CountDigits")) {
            if (table.method(m).parameters.size() == 1 && table.method(m).parameters[0] == u32) {
                saw_count_u32 = true;
                const auto plan = prepare::plan_managed(table, m);
                for (const auto& pm : plan.methods) {
                    const auto nm = scope.image(pm.definition.image).method(pm.definition.token).name;
                    check(nm != "ThrowIndexOutOfRangeException",
                          "CountDigits(uint32) must prune ThrowIndexOutOfRangeException");
                }
            }
        }
        check(saw_count_u32, "missing FormattingHelpers::CountDigits(uint32)");

        // UInt32::ToString() (060027e4), NFI::InitializeInvariantAndNegativeSignFlags (06003791),
        // Number::NegativeInt32ToDecStr (06001aff), CultureData::ConvertWin32GroupString (060034c4).
        bool saw_u32_tostring = false;
        for (const auto m : find_methods(u32, "ToString")) {
            if (table.method(m).parameters.empty()) {
                saw_u32_tostring = true;
                (void)prepare::plan_managed(table, m);
            }
        }
        check(saw_u32_tostring, "missing UInt32::ToString()");
        const auto nfi = find_type("System.Globalization", "NumberFormatInfo");
        (void)prepare::plan_managed(table, find_methods(nfi, "InitializeInvariantAndNegativeSignFlags").front());
        const auto number_type = find_type("System", "Number");
        (void)prepare::plan_managed(table, find_methods(number_type, "NegativeInt32ToDecStr").front());
        const auto culture_data = find_type("System.Globalization", "CultureData");
        (void)prepare::plan_managed(table, find_methods(culture_data, "ConvertWin32GroupString").front());
    }

    // 3. FactKind::Type propagation into CultureInfo::GetFormat & IsInstance in Type::op_Equality.
    {
        const auto ci = find_type("System.Globalization", "CultureInfo");
        const auto nfi = find_type("System.Globalization", "NumberFormatInfo");
        const auto dtfi = find_type("System.Globalization", "DateTimeFormatInfo");
        const auto rt = table.core_type("RuntimeType");
        const auto str = table.core_type("String");

        // FieldFacts::step IsInstance maps FactKind::Type -> RuntimeType (and rejects unrelated String).
        Fact type_slot{FactKind::Type, nfi};
        ir::ManagedBinding isinst{};
        isinst.symbol = rt;
        isinst.value = {ir::Kind::Ref, rt};
        check(managed.field_step(managed.field_context, ir::ManagedOp::IsInstance, isinst, &type_slot, 1, 1) ==
                  type_slot, "FactKind::Type isinst RuntimeType must succeed");
        isinst.symbol = str;
        isinst.value = {ir::Kind::Ref, str};
        check(managed.field_step(managed.field_context, ir::ManagedOp::IsInstance, isinst, &type_slot, 1, 1) ==
                  Fact{FactKind::Null}, "FactKind::Type isinst String must fold to Null");

        // CultureInfo::GetFormat prunes DateTimeFormatInfo when given Type(NumberFormatInfo),
        // prunes NumberFormatInfo when given Type(DateTimeFormatInfo), and keeps both on Unknown.
        const auto get_fmt = find_methods(ci, "GetFormat").front();
        const auto def = table.method(get_fmt).definition;
        const auto body = scope.image(def.image).body(def.token);
        struct Ctx {
            types::InstantiationTable* table;
            types::LayoutTable* layouts;
            types::MethodId m;
        } ctx{&table, &layouts, get_fmt};
        il::ManagedInput gf_in{};
        gf_in.arguments = {{ir::Kind::Ref, ci}, {ir::Kind::Ref, table.core_type("Type")}};
        gf_in.result = {ir::Kind::Ref, table.primitive(0x1c)};
        gf_in.compatible = [](void*, ir::ValueType a, ir::ValueType b) { return a.kind == b.kind; };
        gf_in.primitive = [](void* c, std::uint8_t el) { return static_cast<Ctx*>(c)->table->primitive(el); };
        gf_in.bind = [](void* c, ir::ManagedOp op, uint32_t tok, uint32_t) -> ir::ManagedBinding {
            auto& x = *static_cast<Ctx*>(c);
            ir::ManagedBinding b{};
            if (op == ir::ManagedOp::TypeToken) {
                b.symbol = x.table->bind_type_token(x.m, tok);
                b.value = {ir::Kind::Value, x.table->core_type("RuntimeTypeHandle")};
            } else if (op == ir::ManagedOp::Call || op == ir::ManagedOp::CallVirt) {
                b.symbol = x.table->bind_method(x.m, tok);
                const auto& mi = x.table->method(b.symbol);
                if (!(mi.flags & 0x10u)) b.owner = {ir::Kind::Ref, mi.owner};
                for (const auto p : mi.parameters) {
                    const auto& pt = x.table->type(p);
                    b.parameters.push_back({pt.element == 2 ? ir::Kind::I32
                                          : x.table->is_value_type(p) ? ir::Kind::Value : ir::Kind::Ref, p});
                }
                const auto& rt_type = x.table->type(mi.result);
                b.value = {rt_type.element == 2 ? ir::Kind::I32 : ir::Kind::Ref, mi.result};
            }
            return b;
        };
        gf_in.fold_call = [](void* c, const ir::ManagedBinding& binding, const Fact* args, uint32_t count) {
            auto& x = *static_cast<Ctx*>(c);
            return bcl::net10::fold_call(*x.table, binding, args, count, x.layouts, x.m, nullptr);
        };
        const auto has_call = [&](const ir::CheckedMethod& cm, std::string_view name) {
            for (const auto& s : cm.sites) {
                if ((s.op == ir::ManagedOp::Call || s.op == ir::ManagedOp::CallVirt) && s.binding.symbol) {
                    const auto d = table.method(s.binding.symbol).definition;
                    if (scope.image(d.image).method(d.token).name == name) return true;
                }
            }
            return false;
        };
        gf_in.argument_facts = {{FactKind::NonNull, 0, 0, ci}, {FactKind::Type, nfi}};
        const auto gf_nfi = il::verify({body.il, 2, 0, body.max_stack, body.init_locals, true, &ctx, nullptr, &gf_in});
        check(has_call(gf_nfi, "get_NumberFormat") && !has_call(gf_nfi, "get_DateTimeFormat"),
              "CultureInfo::GetFormat(NumberFormatInfo) must prune get_DateTimeFormat");

        gf_in.argument_facts = {{FactKind::NonNull, 0, 0, ci}, {FactKind::Type, dtfi}};
        const auto gf_dtfi = il::verify({body.il, 2, 0, body.max_stack, body.init_locals, true, &ctx, nullptr, &gf_in});
        check(!has_call(gf_dtfi, "get_NumberFormat") && has_call(gf_dtfi, "get_DateTimeFormat"),
              "CultureInfo::GetFormat(DateTimeFormatInfo) must prune get_NumberFormat");

        gf_in.argument_facts = {{FactKind::NonNull, 0, 0, ci}, {}};
        const auto gf_unk = il::verify({body.il, 2, 0, body.max_stack, body.init_locals, true, &ctx, nullptr, &gf_in});
        check(has_call(gf_unk, "get_NumberFormat") && has_call(gf_unk, "get_DateTimeFormat"),
              "CultureInfo::GetFormat(unknown) must keep both branches");
    }

    // 4. LocalAlloc -> Span<int>::get_Item (mutable receiver) + ConstI32 immediate == addr_slot + negative escape.
    {
        const auto caller = find_methods(find_type("System.Numerics", "BitOperations"), "Log2").front();
        const auto span_proto = table.bind_type_token(caller, scope.find_type(0, "System", "Span`1").token);
        const auto span_int = table.construct_unary(span_proto, table.primitive(8));
        types::MethodId span_ctor = 0;
        for (const auto m : find_methods(span_int, ".ctor")) {
            const auto& mi = table.method(m);
            if (mi.parameters.size() == 2 && table.type(mi.parameters[0]).element == 0x0fu &&
                table.type(mi.parameters[1]).element == 0x08u) {
                span_ctor = m;
                break;
            }
        }
        const auto get_item = find_methods(span_int, "get_Item").front();
        check(span_ctor && get_item, "missing Span<int>::.ctor(void*, int) or get_Item");

        auto make_cm = [&](bool escape_addr) {
            ir::CheckedMethod cm{};
            cm.argument_count = 1;
            cm.local_count = 1;
            cm.slot_count = 6;
            cm.locals = {{ir::Kind::Value, span_int}};
            ir::ManagedSite s_alloc{};
            s_alloc.op = ir::ManagedOp::LocalAlloc;
            s_alloc.source = 2;
            s_alloc.count = 1;
            s_alloc.destination = 2;
            s_alloc.result = {ir::Kind::ByRef, table.primitive(8)};

            ir::ManagedSite s_new{};
            s_new.op = ir::ManagedOp::NewObject;
            s_new.source = 2;
            s_new.count = 2;
            s_new.destination = 2;
            s_new.result = {ir::Kind::Value, span_int};
            s_new.binding.symbol = span_ctor;
            s_new.binding.constructor = true;
            s_new.binding.owner = {ir::Kind::Value, span_int};

            ir::ManagedSite s_store{};
            s_store.op = ir::ManagedOp::Copy;
            s_store.source = 2;
            s_store.destination = 1;

            ir::ManagedSite s_addr{};
            s_addr.op = ir::ManagedOp::Address;
            s_addr.source = 1;
            s_addr.destination = 3;

            ir::ManagedSite s_get{};
            s_get.op = ir::ManagedOp::Call;
            s_get.source = 3;
            s_get.count = 2;
            s_get.destination = 3;
            s_get.result = {ir::Kind::ByRef, table.primitive(8)};
            s_get.binding.symbol = get_item;
            s_get.binding.owner = {ir::Kind::Value, span_int};
            s_get.binding.parameters = {{ir::Kind::I32, table.primitive(8)}};
            s_get.binding.value = {ir::Kind::ByRef, table.primitive(8)};
            s_get.input_facts = {{}, {FactKind::BelowUnsigned, 4}};

            cm.sites = {s_alloc, s_new, s_store, s_addr, s_get};
            cm.instructions = {
                {ir::Op::Managed, 0, 0, 0, 0},
                {ir::Op::ConstI32, 3, 4, 0, 2},
                {ir::Op::Managed, 0, 1, 0, 4},
                {ir::Op::Managed, 0, 2, 0, 9},
                {ir::Op::Managed, 0, 3, 0, 10},
                {ir::Op::ConstI32, 4, 3, 0, 12}, // immediate 3 == addr_slot 3
                {ir::Op::Managed, 0, 4, 0, 14},
            };
            if (escape_addr) {
                ir::ManagedSite s_addr2{};
                s_addr2.op = ir::ManagedOp::Address;
                s_addr2.source = 1;
                s_addr2.destination = 4;
                ir::ManagedSite s_esc{};
                s_esc.op = ir::ManagedOp::Copy;
                s_esc.source = 4;
                s_esc.destination = 5;
                cm.sites.push_back(s_addr2);
                cm.sites.push_back(s_esc);
                cm.instructions.push_back({ir::Op::Managed, 0, 5, 0, 19});
                cm.instructions.push_back({ir::Op::Managed, 0, 6, 0, 21});
            }
            cm.instructions.push_back({ir::Op::RetVoid, 0, 0, 0, 25});
            cm.blocks.push_back({0, static_cast<uint32_t>(cm.instructions.size())});
            return cm;
        };

        auto cm_ok = make_cm(false);
        ff.refine_bounds(caller, {}, cm_ok, true);
        check(cm_ok.sites[4].input_facts[0] == Fact{FactKind::SpanLength, 4} &&
                  cm_ok.sites[4].input_facts[1] == Fact{FactKind::BelowUnsigned, 4},
              "LocalAlloc Span<int>::get_Item must propagate SpanLength(4) even when ConstI32 immediate == addr_slot");

        auto cm_esc = make_cm(true);
        ff.refine_bounds(caller, {}, cm_esc, true);
        check(cm_esc.sites[4].input_facts[0] == Fact{},
              "Escaped Span<int> address must NOT propagate SpanLength");
    }

    // 5. Speculative InstantiationTable depth limit inside NormalFields/fold_call must return Unknown
    // so PlanGraph reports LimitExceeded at the real call-site il_offset (never UINT32_MAX).
    {
        types::InstantiationTable shallow(scope, 65536, 1);
        const auto s_bit_ops = shallow.bind_type_in(
            shallow.module_type(0), scope.find_type(0, "System.Numerics", "BitOperations").token);
        types::MethodId s_log2 = 0;
        const auto td = shallow.type(s_bit_ops).definition;
        const auto& rows = scope.image(td.image).tables();
        const uint32_t first = rows.column(td.token, 5);
        const uint32_t end = (td.token & 0xffffffu) == rows.rows(2)
            ? rows.rows(6) + 1u : rows.column(td.token + 1u, 5);
        for (uint32_t r = first; r < end; ++r) {
            const uint32_t tok = 0x06000000u | r;
            if (scope.image(td.image).method(tok).name == "Log2") {
                const auto m = shallow.declared_method(s_bit_ops, tok);
                if (shallow.method(m).parameters.size() == 1 &&
                    shallow.method(m).parameters[0] == shallow.primitive(9)) {
                    s_log2 = m;
                    break;
                }
            }
        }
        check(s_log2 != 0, "missing shallow BitOperations::Log2(uint32)");
        bool saw_depth_limit = false;
        try {
            const auto ros = shallow.bind_type_token(
                s_log2, scope.find_type(0, "System", "ReadOnlySpan`1").token);
            (void)shallow.construct_unary(ros, shallow.primitive(5));
        } catch (const novaclr::Failure& f) {
            saw_depth_limit = f.code == novaclr::Error::LimitExceeded;
        }
        check(saw_depth_limit, "shallow InstantiationTable(max_depth=1) must hit LimitExceeded on ReadOnlySpan<byte>");
        prepare::FieldFacts s_ff(shallow);
        const Fact unk{};
        check(s_ff.normal_result(s_log2, &unk, 1) == Fact{},
              "normal_result must swallow speculative InstantiationTable LimitExceeded as Unknown");
        ir::ManagedBinding b{};
        b.symbol = s_log2;
        b.parameters = {{ir::Kind::I32, shallow.primitive(9)}};
        b.value = {ir::Kind::I32, shallow.primitive(8)};
        check(s_ff.fold_call(s_log2, {}, b, &unk, 1) == Fact{},
              "fold_call must swallow speculative InstantiationTable LimitExceeded as Unknown");

        // Pure read-only ManagedOp::AddressLoad must preserve field-keyed NonNull order facts.
        Fact order_slot{FactKind::NonNull, 1, 0, 0, 0, 2};
        ir::ManagedBinding addr_load{};
        addr_load.value = {ir::Kind::I32, table.primitive(8)};
        check(managed.field_step(managed.field_context, ir::ManagedOp::AddressLoad, addr_load,
                                 &order_slot, 1, 1) == Fact{} &&
                  order_slot == Fact{FactKind::NonNull, 1, 0, 0, 0, 2},
              "AddressLoad must not invalidate field-keyed order facts");

        // 6. Pure upper-bound predicates, Span<T>(ref T, int), !Span.IsEmpty -> [0],
        //    all 12 1-arg System.Char methods, and all 12 String::Trim* overloads.
        const auto ch_type = table.primitive(3);
        const auto char_type = find_type("System", "Char");
        for (const char* ch_fn : {"IsWhiteSpace", "IsUpper", "IsLower", "IsDigit", "IsLetter",
                                  "IsLetterOrDigit", "IsPunctuation", "IsControl", "IsNumber",
                                  "IsSeparator", "IsSymbol", "GetUnicodeCategory"}) {
            bool saw = false;
            for (const auto m : find_methods(char_type, ch_fn)) {
                const auto& mi = table.method(m);
                if (mi.parameters.size() == 1 && mi.parameters[0] == ch_type) {
                    const auto plan = prepare::plan_managed(table, m);
                    for (const auto& pm : plan.methods) {
                        const auto nm = scope.image(pm.definition.image).method(pm.definition.token).name;
                        check(nm != "ThrowIndexOutOfRangeException",
                              "1-arg System.Char method must prune ThrowIndexOutOfRangeException");
                    }
                    saw = true;
                }
            }
            check(saw, "missing System.Char 1-arg method");
        }

        // 6B. refine_predicates positive (char arg on true arm) + negatives (wrong arm, int32 width mismatch).
        {
            const auto is_latin1 = find_methods(char_type, "IsLatin1").front();
            const auto is_ws_char = [&]() -> types::MethodId {
                for (const auto m : find_methods(char_type, "IsWhiteSpace")) {
                    if (table.method(m).parameters.size() == 1 && table.method(m).parameters[0] == ch_type) return m;
                }
                return 0;
            }();
            const auto is_ws_latin1 = find_methods(char_type, "IsWhiteSpaceLatin1").front();
            const auto u32_caller = find_methods(find_type("System.Numerics", "BitOperations"), "Log2").front();
            check(is_latin1 && is_ws_char && is_ws_latin1 && u32_caller, "missing Char predicate fixtures");
            const auto make_pred_cm = [&](bool branch_true_to_use) {
                ir::CheckedMethod cm{};
                cm.argument_count = 1;
                cm.local_count = 0;
                cm.slot_count = 3;
                ir::ManagedSite s_pred{};
                s_pred.op = ir::ManagedOp::Call;
                s_pred.source = 1;
                s_pred.count = 1;
                s_pred.destination = 1;
                s_pred.result = {ir::Kind::I32, table.primitive(2)};
                s_pred.binding.symbol = is_latin1;
                s_pred.binding.parameters = {{ir::Kind::I32, ch_type}};
                s_pred.binding.value = {ir::Kind::I32, table.primitive(2)};
                s_pred.input_facts = {{}};
                ir::ManagedSite s_use{};
                s_use.op = ir::ManagedOp::Call;
                s_use.source = 1;
                s_use.count = 1;
                s_use.destination = 1;
                s_use.result = {ir::Kind::I32, table.primitive(2)};
                s_use.binding.symbol = is_ws_latin1;
                s_use.binding.parameters = {{ir::Kind::I32, ch_type}};
                s_use.binding.value = {ir::Kind::I32, table.primitive(2)};
                s_use.input_facts = {{}};
                cm.sites = {s_pred, s_use};
                cm.instructions = {
                    {ir::Op::ConvU2, 1, 0, 0, 0},
                    {ir::Op::Managed, 1, 0, 1, 1},
                    {branch_true_to_use ? ir::Op::Brtrue : ir::Op::Brfalse, 1, 0, 4, 6},
                    {ir::Op::RetVoid, 0, 0, 0, 8},
                    {ir::Op::ConvU2, 1, 0, 0, 9},
                    {ir::Op::Managed, 1, 1, 1, 10},
                    {ir::Op::RetVoid, 0, 0, 0, 15},
                };
                cm.blocks = {{0, 3, 0}, {3, 1, 0}, {4, 3, 0}};
                return cm;
            };
            auto pred_ok = make_pred_cm(true);
            ff.refine_bounds(is_ws_char, {}, pred_ok, true);
            check(pred_ok.sites[1].input_facts[0] == Fact{FactKind::BelowUnsigned, 256},
                  "Char::IsLatin1 true arm must annotate BelowUnsigned(256)");
            auto pred_false = make_pred_cm(false);
            ff.refine_bounds(is_ws_char, {}, pred_false, true);
            check(pred_false.sites[1].input_facts[0] == Fact{},
                  "Char::IsLatin1 false arm must NOT annotate BelowUnsigned(256)");
            auto pred_wide = make_pred_cm(true);
            pred_wide.instructions[0] = {ir::Op::Move, 1, 0, 0, 0};
            pred_wide.instructions[4] = {ir::Op::Move, 1, 0, 0, 9};
            ff.refine_bounds(u32_caller, {}, pred_wide, true);
            check(pred_wide.sites[1].input_facts[0] == Fact{},
                  "uint32 arg passed to char predicate must NOT annotate BelowUnsigned(256)");
        }

        // 6C. Span<int>::.ctor(ref int, int) via site.input_facts[1] + negative length / Unknown refusal.
        {
            const auto caller = find_methods(find_type("System.Numerics", "BitOperations"), "Log2").front();
            const auto span_proto = table.bind_type_token(caller, scope.find_type(0, "System", "Span`1").token);
            const auto span_int = table.construct_unary(span_proto, table.primitive(8));
            types::MethodId byref_ctor = 0;
            for (const auto m : find_methods(span_int, ".ctor")) {
                const auto& mi = table.method(m);
                if (mi.parameters.size() == 2 && table.type(mi.parameters[0]).element == 0x10u &&
                    table.type(mi.parameters[1]).element == 0x08u) {
                    byref_ctor = m;
                    break;
                }
            }
            const auto get_item = find_methods(span_int, "get_Item").front();
            check(byref_ctor && get_item, "missing Span<int>::.ctor(ref int, int) or get_Item");
            const auto run_byref_ctor = [&](Fact len_fact) {
                ir::CheckedMethod cm{};
                cm.argument_count = 1;
                cm.local_count = 1;
                cm.slot_count = 5;
                cm.locals = {{ir::Kind::Value, span_int}};
                ir::ManagedSite s_new{};
                s_new.op = ir::ManagedOp::NewObject;
                s_new.source = 2;
                s_new.count = 2;
                s_new.destination = 2;
                s_new.result = {ir::Kind::Value, span_int};
                s_new.binding.symbol = byref_ctor;
                s_new.binding.constructor = true;
                s_new.binding.owner = {ir::Kind::Value, span_int};
                s_new.input_facts = {{}, len_fact};
                ir::ManagedSite s_store{};
                s_store.op = ir::ManagedOp::Copy;
                s_store.source = 2;
                s_store.destination = 1;
                ir::ManagedSite s_addr{};
                s_addr.op = ir::ManagedOp::Address;
                s_addr.source = 1;
                s_addr.destination = 3;
                ir::ManagedSite s_get{};
                s_get.op = ir::ManagedOp::Call;
                s_get.source = 3;
                s_get.count = 2;
                s_get.destination = 3;
                s_get.result = {ir::Kind::ByRef, table.primitive(8)};
                s_get.binding.symbol = get_item;
                s_get.binding.owner = {ir::Kind::Value, span_int};
                s_get.binding.parameters = {{ir::Kind::I32, table.primitive(8)}};
                s_get.binding.value = {ir::Kind::ByRef, table.primitive(8)};
                s_get.input_facts = {{}, {FactKind::I32, 0}};
                cm.sites = {s_new, s_store, s_addr, s_get};
                cm.instructions = {
                    {ir::Op::Managed, 2, 0, 2, 0},
                    {ir::Op::Managed, 1, 1, 1, 5},
                    {ir::Op::Managed, 3, 2, 1, 6},
                    {ir::Op::ConstI32, 4, 0, 0, 7},
                    {ir::Op::Managed, 3, 3, 2, 8},
                    {ir::Op::RetVoid, 0, 0, 0, 13},
                };
                cm.blocks = {{0, 6, 0}};
                ff.refine_bounds(caller, {}, cm, true);
                return cm.sites[3].input_facts[0];
            };
            check(run_byref_ctor({FactKind::I32, 5}) == Fact{FactKind::SpanLength, 5},
                  "Span<int>(ref int, I32(5)) via input_facts[1] must propagate SpanLength(5)");
            check(run_byref_ctor({FactKind::I32, UINT32_MAX}) == Fact{},
                  "Span<int>(ref int, -1) must NOT propagate SpanLength");
            check(run_byref_ctor(Fact{}) == Fact{},
                  "Span<int>(ref int, Unknown) must NOT propagate SpanLength");
        }

        // 6D. !ReadOnlySpan<char>::get_IsEmpty -> get_Item(0) positive + negatives + FieldFacts::step invalidation.
        {
            const auto caller = find_methods(find_type("System.Numerics", "BitOperations"), "Log2").front();
            const auto ros_proto = table.bind_type_token(caller, scope.find_type(0, "System", "ReadOnlySpan`1").token);
            const auto ros_char = table.construct_unary(ros_proto, ch_type);
            const auto get_is_empty = find_methods(ros_char, "get_IsEmpty").front();
            const auto get_item = find_methods(ros_char, "get_Item").front();
            types::FieldId ros_len_field = 0;
            for (const auto fid : table.instance_fields(ros_char)) {
                const auto fdef = table.field(fid).definition;
                const auto& ft = scope.image(fdef.image).tables();
                if (ft.string(ft.column(fdef.token, 1)) == "_length") {
                    ros_len_field = fid;
                    break;
                }
            }
            check(get_is_empty && get_item && ros_len_field, "missing ReadOnlySpan<char> IsEmpty/get_Item/_length");
            const auto run_is_empty = [&](bool branch_false_to_use, uint32_t idx_const, bool overwrite_span) {
                ir::CheckedMethod cm{};
                cm.argument_count = 1;
                cm.local_count = 1;
                cm.slot_count = 5;
                cm.locals = {{ir::Kind::Value, ros_char}};
                ir::ManagedSite s_addr1{};
                s_addr1.op = ir::ManagedOp::Address;
                s_addr1.source = 1;
                s_addr1.destination = 2;
                ir::ManagedSite s_empty{};
                s_empty.op = ir::ManagedOp::Call;
                s_empty.source = 2;
                s_empty.count = 1;
                s_empty.destination = 2;
                s_empty.result = {ir::Kind::I32, table.primitive(2)};
                s_empty.binding.symbol = get_is_empty;
                s_empty.binding.owner = {ir::Kind::Value, ros_char};
                s_empty.binding.value = {ir::Kind::I32, table.primitive(2)};
                s_empty.input_facts = {{}};
                ir::ManagedSite s_clobber{};
                s_clobber.op = ir::ManagedOp::Copy;
                s_clobber.source = 3;
                s_clobber.destination = 1;
                ir::ManagedSite s_addr2{};
                s_addr2.op = ir::ManagedOp::Address;
                s_addr2.source = 1;
                s_addr2.destination = 2;
                ir::ManagedSite s_get{};
                s_get.op = ir::ManagedOp::Call;
                s_get.source = 2;
                s_get.count = 2;
                s_get.destination = 2;
                s_get.result = {ir::Kind::ByRef, ch_type};
                s_get.binding.symbol = get_item;
                s_get.binding.owner = {ir::Kind::Value, ros_char};
                s_get.binding.parameters = {{ir::Kind::I32, table.primitive(8)}};
                s_get.binding.value = {ir::Kind::ByRef, ch_type};
                s_get.input_facts = {{}, {FactKind::I32, idx_const}};
                cm.sites = {s_addr1, s_empty, s_clobber, s_addr2, s_get};
                cm.instructions = {
                    {ir::Op::Managed, 2, 0, 1, 0},
                    {ir::Op::Managed, 2, 1, 1, 2},
                    {overwrite_span ? ir::Op::Managed : ir::Op::Nop, overwrite_span ? 1u : 0u,
                     overwrite_span ? 2u : 0u, overwrite_span ? 1u : 0u, 7},
                    {branch_false_to_use ? ir::Op::Brfalse : ir::Op::Brtrue, 2, 0, 5, 8},
                    {ir::Op::RetVoid, 0, 0, 0, 10},
                    {ir::Op::Managed, 2, 3, 1, 11},
                    {ir::Op::ConstI32, 3, idx_const, 0, 13},
                    {ir::Op::Managed, 2, 4, 2, 14},
                    {ir::Op::RetVoid, 0, 0, 0, 19},
                };
                cm.blocks = {{0, 4, 0}, {4, 1, 0}, {5, 4, 0}};
                ff.refine_bounds(caller, {}, cm, true);
                return cm.sites[4].input_facts;
            };
            const auto ne_ok = run_is_empty(true, 0, false);
            check(ne_ok[0] == Fact{FactKind::NonNull, ros_len_field, 0, 0, 0, 2} &&
                  ne_ok[1] == Fact{FactKind::I32, 0, 0, 0, 0, 1},
                  "!ReadOnlySpan<char>.IsEmpty must annotate get_Item(0) with _length order relation");
            const auto ne_idx1 = run_is_empty(true, 1, false);
            check(!ne_idx1[0].order_key && !ne_idx1[1].order_key,
                  "!ReadOnlySpan<char>.IsEmpty must NOT annotate get_Item(1)");
            const auto ne_wrong_arm = run_is_empty(false, 0, false);
            check(!ne_wrong_arm[0].order_key && !ne_wrong_arm[1].order_key,
                  "ReadOnlySpan<char>.IsEmpty == true arm must NOT annotate get_Item(0)");
            const auto ne_clobber = run_is_empty(true, 0, true);
            check(!ne_clobber[0].order_key && !ne_clobber[1].order_key,
                  "overwriting span before branch must invalidate EmptyPred");

            // FieldFacts::step must invalidate value-type NonNull(bits=_length) on InitObject & StoreIndirect.
            Fact vt_slot{FactKind::NonNull, ros_len_field, 0, 0, 0, 2};
            ir::ManagedBinding dummy{};
            (void)managed.field_step(managed.field_context, ir::ManagedOp::InitObject, dummy, &vt_slot, 1, 1);
            check(vt_slot == Fact{FactKind::NonNull, 0, 0, 0, 0, 0},
                  "InitObject must invalidate value-type field-keyed order fact");
            vt_slot = {FactKind::NonNull, ros_len_field, 0, 0, 0, 2};
            (void)managed.field_step(managed.field_context, ir::ManagedOp::StoreIndirect, dummy, &vt_slot, 1, 1);
            check(vt_slot == Fact{FactKind::NonNull, 0, 0, 0, 0, 0},
                  "StoreIndirect must invalidate value-type field-keyed order fact");
        }

        // 6E. All 12 System.String::Trim* overloads must plan cleanly on the default ADR-0032 host.
        const auto str_type = table.core_type("String");
        int planned_trims = 0;
        for (const char* trim_name : {"Trim", "TrimStart", "TrimEnd"}) {
            for (const auto m : find_methods(str_type, trim_name)) {
                (void)prepare::plan_managed(table, m);
                ++planned_trims;
            }
        }
        check(planned_trims == 12, "all 12 String::Trim* overloads must plan cleanly");

        // 6F. FieldFacts::step Array::get_NativeLength preserves length/order keys on FactKind::Array & NonNull(bits=0).
        {
            const auto arr_type = table.core_type("Array");
            const auto get_native_len = find_methods(arr_type, "get_NativeLength").front();
            ir::ManagedBinding nl{};
            nl.symbol = get_native_len;
            nl.owner = {ir::Kind::Ref, arr_type};
            nl.value = {ir::Kind::NativeInt, table.primitive(0x19)};

            Fact arr_rel{FactKind::Array, 4, 0, 0, 1, 2};
            check(managed.field_step(managed.field_context, ir::ManagedOp::Call, nl, &arr_rel, 1, 1) ==
                      Fact{FactKind::NativeUInt32, 4, 0, 0, 1, 2},
                  "get_NativeLength Call must preserve length_key and order_key on FactKind::Array");
            check(managed.field_step(managed.field_context, ir::ManagedOp::CallVirt, nl, &arr_rel, 1, 1) ==
                      Fact{FactKind::NativeUInt32, 4, 0, 0, 1, 2},
                  "get_NativeLength CallVirt must preserve length_key and order_key on FactKind::Array");

            Fact arr_len_only{FactKind::Array, 7, 0, 0, 3, 0};
            check(managed.field_step(managed.field_context, ir::ManagedOp::Call, nl, &arr_len_only, 1, 1) ==
                      Fact{FactKind::NativeUInt32, 7, 0, 0, 3, 0},
                  "get_NativeLength must preserve length_key when order_key is 0");

            Fact nn_rel{FactKind::NonNull, 0, 0, 0, 1, 2};
            check(managed.field_step(managed.field_context, ir::ManagedOp::Call, nl, &nn_rel, 1, 1) ==
                      Fact{FactKind::NativeLength, 0, 0, 0, 1, 2},
                  "get_NativeLength must preserve relation keys on array NonNull(bits=0)");

            // Negatives: field-keyed NonNull, relationless Array, out-of-i32 Array bits, service != 0.
            Fact field_nn{FactKind::NonNull, 1, 0, 0, 1, 2};
            check(managed.field_step(managed.field_context, ir::ManagedOp::Call, nl, &field_nn, 1, 1) == Fact{},
                  "get_NativeLength must NOT fold field-keyed NonNull(bits!=0)");
            Fact arr_norel{FactKind::Array, 4, 0, 0, 0, 0};
            check(managed.field_step(managed.field_context, ir::ManagedOp::Call, nl, &arr_norel, 1, 1) == Fact{},
                  "get_NativeLength field_step must return Unknown for relationless FactKind::Array");
            Fact arr_hi{FactKind::Array, 0x80000000u, 0, 0, 1, 2};
            check(managed.field_step(managed.field_context, ir::ManagedOp::Call, nl, &arr_hi, 1, 1) ==
                      Fact{FactKind::NativeUInt32, 0x80000000u, 0, 0, 0, 0},
                  "get_NativeLength must drop relation keys when Array bits >= sign_bit");
            ir::ManagedBinding nl_svc = nl;
            nl_svc.service = 1;
            check(managed.field_step(managed.field_context, ir::ManagedOp::Call, nl_svc, &arr_rel, 1, 1) == Fact{},
                  "get_NativeLength must NOT fold when binding.service != 0");
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    check(argc == 3, "usage: framework_facts_test KernelCases.dll System.Private.CoreLib.dll");
    try {
        const CliImage cases(ImageFile(argv[1]).view());
        const novaclr::loader::FrameworkInput core(ImageFile(argv[2]).view(), "win-x64",
                                                  novaclr::loader::FrameworkRole::CoreLib);
        proof_preserves_charge(cases);
        fill(cases, core.image());
        dispatch(cases, core.image());
        generic_bounds_and_string_indexing(core);
        dead_block_pointer_conversion(core);
        wave5_bitwise_rva_type_and_string_bounds(core);
        std::puts("facts: pinned Fill/Dispatch coordinates, generic bounds folding, String::get_Chars, dead-block conv.u and Wave 5 range/RVA/Type proofs passed");
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "failure at token %08x IL %u: %s\n", failure.token,
                     failure.il_offset, failure.reason);
        return 1;
    }
}
