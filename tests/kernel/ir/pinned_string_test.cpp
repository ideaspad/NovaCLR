#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/local_alloc.h"
#include "prepare/managed_plan.h"
#include "prepare/obligations.h"
#include "prepare/pinned_string.h"
#include "runtime/call_driver.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using Index = std::uint32_t;

void check(bool condition, const char* detail) {
    if (!condition) {
        throw std::runtime_error(detail);
    }
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    check(static_cast<bool>(in), path);
    std::vector<std::uint8_t> data(std::istreambuf_iterator<char>{in}, {});
    check(!data.empty() && data.size() <= UINT32_MAX, "invalid image size");
    return data;
}

Bytes view(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Index>(data.size())};
}

template<class Action>
void rejects(Action action, Error expected = Error::Unsupported) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected && failure.steps == 0) {
            return;
        }
        throw;
    }
    throw std::runtime_error("expected failure did not occur");
}

void verify_plan_encode(const types::InstantiationTable& table, const prepare::CallPlan& plan) {
    Index budget = 1000000;
    prepare::validate_obligations(table, plan, budget);
    for (const auto& method : plan.methods) {
        (void)interp::encode(method.checked);
    }
}

void verify_tamper_site(types::InstantiationTable& table,
                        types::MethodId caller,
                        types::MethodId other_caller,
                        const ir::ManagedSite& genuine,
                        bool check_readonly_flip) {
    check(prepare::valid_pinned_string_site(table, caller, genuine),
          "genuine pinned string site rejected");
    check(!prepare::valid_pinned_string_site(table, other_caller, genuine),
          "cross-method pinned string site accepted");

    {
        auto bad = genuine;
        bad.il_offset += 1;
        check(!prepare::valid_pinned_string_site(table, caller, bad), "forged il_offset accepted");
    }
    {
        auto bad = genuine;
        bad.binding.symbol = (genuine.binding.symbol == other_caller)
            ? (other_caller + 1) : other_caller;
        check(!prepare::valid_pinned_string_site(table, caller, bad), "forged symbol accepted");
    }
    {
        auto bad = genuine;
        bad.binding.host_callback = true;
        check(!prepare::valid_pinned_string_site(table, caller, bad), "forged host_callback accepted");
    }
    {
        auto bad = genuine;
        bad.binding.function = 1;
        check(!prepare::valid_pinned_string_site(table, caller, bad), "forged function accepted");
    }
    {
        auto bad = genuine;
        bad.binding.vararg_start = 0;
        check(!prepare::valid_pinned_string_site(table, caller, bad), "forged vararg_start accepted");
    }
    {
        auto bad = genuine;
        bad.binding.unaligned = 1;
        check(!prepare::valid_pinned_string_site(table, caller, bad), "forged unaligned accepted");
    }
    {
        auto bad = genuine;
        bad.binding.writes_last_argument = true;
        check(!prepare::valid_pinned_string_site(table, caller, bad), "forged writes_last_argument accepted");
    }
    {
        auto bad = genuine;
        bad.binding.writes_receiver = true;
        check(!prepare::valid_pinned_string_site(table, caller, bad), "forged writes_receiver accepted");
    }
    {
        auto bad = genuine;
        bad.binding.readonly_element = true;
        check(!prepare::valid_pinned_string_site(table, caller, bad), "forged readonly_element accepted");
    }
    {
        auto bad = genuine;
        bad.binding.transfer = ir::CallTransfer::Tail;
        check(!prepare::valid_pinned_string_site(table, caller, bad), "forged tail transfer accepted");
    }
    {
        auto bad = genuine;
        bad.roots.clear();
        check(!prepare::valid_pinned_string_site(table, caller, bad), "missing input roots accepted");
    }
    {
        auto bad = genuine;
        for (auto& r : bad.roots) {
            if (r.slot == bad.source) {
                r.value.type = table.primitive(8);
            }
        }
        check(!prepare::valid_pinned_string_site(table, caller, bad), "forged input root type accepted");
    }
    {
        auto bad = genuine;
        bad.roots.push_back({bad.source + bad.count - 1, {ir::Kind::Ref, table.core_type("String")}});
        check(!prepare::valid_pinned_string_site(table, caller, bad), "extra input root accepted");
    }
    {
        auto bad = genuine;
        bad.source = UINT32_MAX;
        check(!prepare::valid_pinned_string_site(table, caller, bad), "overflowing site.source accepted");
    }
    if (check_readonly_flip) {
        auto bad = genuine;
        bad.result.readonly_byref = !bad.result.readonly_byref;
        bad.binding.value.readonly_byref = bad.result.readonly_byref;
        check(!prepare::valid_pinned_string_site(table, caller, bad), "flipped readonly_byref accepted");
    }
}

void run_corelib_matrix(const char* core_path) {
    const auto core_buf = read_file(core_path);
    const loader::FrameworkInput core(view(core_buf), "win-x64");
    const types::BindingScope scope({&core.image()}, {&core});
    types::InstantiationTable table(scope);

    const types::TypeId char_t = table.primitive(3);
    const types::TypeId byte_t = table.primitive(5);
    const types::TypeId u32_t = table.primitive(9);
    const types::TypeId string_t = table.core_type("String");

    // 1. String::GetNonRandomizedHashCode() (0x06000991, StandAloneSig 0x110001e4).
    const auto hash_id = table.entry({0, 0x06000991});
    const auto comparer_id = table.entry({0, 0x0600a4cd});
    const auto ordinal_id = table.entry({0, 0x0600a4d5});
    {
        // table.locals() must remain strictly unchanged (pinned_count contract).
        rejects([&] { (void)table.locals(hash_id); }, Error::Unsupported);

        // Budget exhaustion fails with LimitExceeded and zero steps.
        Index zero_budget = 0;
        rejects([&] { (void)prepare::PinnedStringView::prove(table, hash_id, false, zero_budget); },
                Error::LimitExceeded);
        Index tiny_budget = 50;
        rejects([&] { (void)prepare::PinnedStringView::prove(table, hash_id, false, tiny_budget); },
                Error::LimitExceeded);

        Index budget = 100000;
        const auto view_proof = prepare::PinnedStringView::prove(table, hash_id, false, budget);
        check(view_proof.active() && view_proof.has_locals() && !view_proof.returns_pointer_argument(),
              "GetNonRandomizedHashCode proof inactive");
        check(view_proof.ordinary_locals().size() == 5 &&
              view_proof.ordinary_locals()[0] == 0 && view_proof.ordinary_locals()[3] == 0 &&
              view_proof.ordinary_locals()[1] == u32_t && view_proof.ordinary_locals()[2] == u32_t,
              "GetNonRandomizedHashCode local split mismatch");
        const auto loc0 = view_proof.projected_local(0);
        const auto loc3 = view_proof.projected_local(3);
        check(loc0 && *loc0 == ir::ValueType{ir::Kind::ByRef, char_t, true}, "loc0 projection mismatch");
        check(loc3 && *loc3 == ir::ValueType{ir::Kind::ByRef, u32_t, true}, "loc3 projection mismatch");

        // Per-offset arithmetic scoping: only proven pointer add/mul offsets are authorized.
        check(view_proof.allows_pointer_arithmetic(0x3a, false), "missing ptr+4 offset");
        check(view_proof.allows_pointer_arithmetic(0x43, false), "missing ptr+2*4 offset");
        check(view_proof.allows_pointer_arithmetic(0x42, true), "missing 2*4 scale offset");
        check(!view_proof.allows_pointer_arithmetic(0x2a, false), "unrelated scalar add authorized");
        check(!view_proof.allows_pointer_arithmetic(0x37, false), "unrelated scalar add2 authorized");
        check(!view_proof.allows_pointer_arithmetic(0x57, false), "unrelated scalar add3 authorized");
        check(!view_proof.allows_pointer_arithmetic(0x61, true), "unrelated scalar mul authorized");
        check(!view_proof.allows_pointer_arithmetic(0x00, false), "offset 0 authorized");

        const auto hash_plan = prepare::plan_managed(table, hash_id);
        check(hash_plan.methods.size() == 3, "unexpected GetNonRandomizedHashCode closure size");
        verify_plan_encode(table, hash_plan);

        // Locate and tamper-test the live FieldAddress StringTerminatedView site at IL_0001.
        bool found_view_site = false;
        for (const auto& m : hash_plan.methods) {
            if (m.id != hash_id) continue;
            for (const auto& site : m.checked.sites) {
                if (site.binding.service == static_cast<Index>(Service::StringTerminatedView)) {
                    found_view_site = true;
                    check(site.op == ir::ManagedOp::FieldAddress && site.il_offset == 0x01,
                          "unexpected StringTerminatedView site");
                    verify_tamper_site(table, hash_id, comparer_id, site, false);
                }
            }
        }
        check(found_view_site, "missing StringTerminatedView site in GetNonRandomizedHashCode");
    }

    // 2. NonRandomizedStringEqualityComparer::GetHashCode & OrdinalComparer::GetHashCode.
    for (const auto id : {comparer_id, ordinal_id}) {
        const auto plan = prepare::plan_managed(table, id);
        check(plan.methods.size() == 4, "unexpected comparer hash closure size");
        verify_plan_encode(table, plan);
    }

    // 3. Mode B (FreshStringWrite): 0x1100034a (NegativeInt{32,64}ToDecStr) & 0x1100034c (UInt*ToDecStr*).
    types::MethodId uint32_to_dec_chars = 0;
    for (const Index tok : {0x06001affu, 0x06001b15u, 0x06001b0fu, 0x06001b10u, 0x06001b20u, 0x06001b21u}) {
        const auto id = table.entry({0, tok});
        rejects([&] { (void)table.locals(id); }, Error::Unsupported);
        Index budget = 100000;
        const auto view_proof = prepare::PinnedStringView::prove(table, id, false, budget);
        check(view_proof.active() && view_proof.has_locals() && !view_proof.returns_pointer_argument(),
              "Number::*ToDecStr* proof inactive");
        if (tok == 0x06001affu) {
            Index pin_tok = 0;
            for (const auto& ins : il::decode(core.image().body(tok).il)) {
                if (ins.il_offset == 0x2c) {
                    pin_tok = ins.operand;
                } else if (ins.il_offset == 0x3c) {
                    const auto b = view_proof.binding(ir::ManagedOp::Call, ins.operand, 0x3c);
                    check(b && b->symbol != 0, "missing UInt32ToDecChars<char> binding");
                    uint32_to_dec_chars = b->symbol;
                }
            }
            check(pin_tok != 0, "missing GetPinnableReference call at IL_002c");
            const auto fill = view_proof.binding(ir::ManagedOp::Call, pin_tok, 0x2c);
            check(fill && fill->service == static_cast<Index>(Service::StringFill) &&
                  fill->value == ir::ValueType{ir::Kind::ByRef, char_t, false},
                  "NegativeInt32ToDecStr missing StringFill binding");
            check(view_proof.is_pointer_helper_call(0x3c), "missing UInt32ToDecChars helper call");
            // Construct genuine StringFill site and run full tamper matrix on valid_pinned_string_site.
            ir::ManagedSite fill_site;
            fill_site.op = ir::ManagedOp::Call;
            fill_site.il_offset = 0x2c;
            fill_site.source = 8;
            fill_site.destination = 8;
            fill_site.count = 1;
            fill_site.result = {ir::Kind::ByRef, char_t, false};
            fill_site.binding = *fill;
            fill_site.roots = {{8, {ir::Kind::Ref, string_t}}};
            verify_tamper_site(table, id, hash_id, fill_site, true);
        }
    }
    check(uint32_to_dec_chars != 0, "failed to resolve UInt32ToDecChars<char>");

    // 4. Mode C (PointerHelper): UInt32ToDecChars<char> and WriteTwoDigits<char>.
    {
        Index budget = 100000;
        // Entry mode MUST NOT admit PointerHelper.
        const auto entry_view = prepare::PinnedStringView::prove(table, uint32_to_dec_chars, true, budget);
        check(!entry_view.active(), "PointerHelper admitted as entry method");

        const auto helper_view = prepare::PinnedStringView::prove(table, uint32_to_dec_chars, false, budget);
        check(helper_view.active() && helper_view.returns_pointer_argument(),
              "UInt32ToDecChars<char> proof inactive");
        check(helper_view.parameter(0) == ir::ValueType{ir::Kind::ByRef, char_t, false} &&
              helper_view.result() == ir::ValueType{ir::Kind::ByRef, char_t, false},
              "UInt32ToDecChars<char> signature projection mismatch");

        // Find WriteTwoDigits<char> call at IL_002c and verify its CopyBlockUnaligned site.
        types::MethodId write_two_digits = 0;
        const auto def = table.method(uint32_to_dec_chars).definition;
        for (const auto& ins : il::decode(core.image().body(def.token).il)) {
            if (helper_view.is_pointer_helper_call(ins.il_offset)) {
                const auto b = helper_view.binding(ir::ManagedOp::Call, ins.operand, ins.il_offset);
                check(b && b->symbol != 0, "missing WriteTwoDigits<char> binding");
                write_two_digits = b->symbol;
                break;
            }
        }
        check(write_two_digits != 0, "failed to locate WriteTwoDigits<char>");
        const auto wtd_entry = prepare::PinnedStringView::prove(table, write_two_digits, true, budget);
        check(!wtd_entry.active(), "WriteTwoDigits<char> admitted as entry method");
        const auto wtd_view = prepare::PinnedStringView::prove(table, write_two_digits, false, budget);
        check(wtd_view.active() && !wtd_view.returns_pointer_argument(),
              "WriteTwoDigits<char> proof inactive");
        const auto wtd_def = table.method(write_two_digits).definition;
        bool found_copy = false;
        for (const auto& ins : il::decode(core.image().body(wtd_def.token).il)) {
            if (ins.il_offset == 0x37) {
                const auto b = wtd_view.binding(ir::ManagedOp::Call, ins.operand, 0x37);
                check(b && b->service == static_cast<Index>(Service::CopyBlockUnaligned) &&
                      b->parameters.size() == 3 &&
                      b->parameters[0] == ir::ValueType{ir::Kind::ByRef, char_t, false} &&
                      b->parameters[1] == ir::ValueType{ir::Kind::ByRef, byte_t, true} &&
                      b->parameters[2] == ir::ValueType{ir::Kind::I32, u32_t},
                      "WriteTwoDigits<char> CopyBlockUnaligned binding mismatch");
                ir::ManagedSite copy_site;
                copy_site.op = ir::ManagedOp::Call;
                copy_site.il_offset = 0x37;
                copy_site.source = 4;
                copy_site.destination = 0;
                copy_site.count = 3;
                copy_site.result = {};
                copy_site.binding = *b;
                copy_site.roots = {{4, {ir::Kind::ByRef, char_t, false}},
                                   {5, {ir::Kind::ByRef, byte_t, true}}};
                verify_tamper_site(table, write_two_digits, hash_id, copy_site, false);
                // Readonly destination on CopyBlockUnaligned MUST be rejected.
                auto ro_dst = copy_site;
                ro_dst.roots[0].value.readonly_byref = true;
                check(!prepare::valid_pinned_string_site(table, write_two_digits, ro_dst),
                      "CopyBlockUnaligned accepted readonly destination root");
                found_copy = true;
            }
        }
        check(found_copy, "missing CopyBlockUnaligned site in WriteTwoDigits<char>");
    }

    // 5. Mode A with finally-only EH: String::GetNonRandomizedHashCodeOrdinalIgnoreCase (0x06000993 / 0x110001e6).
    {
        const auto ignore_case = table.entry({0, 0x06000993});
        rejects([&] { (void)table.locals(ignore_case); }, Error::Unsupported);

        Index zero_budget = 0;
        rejects([&] { (void)prepare::PinnedStringView::prove(table, ignore_case, false, zero_budget); },
                Error::LimitExceeded);
        Index tiny_budget = 100;
        rejects([&] { (void)prepare::PinnedStringView::prove(table, ignore_case, false, tiny_budget); },
                Error::LimitExceeded);

        Index budget = 200000;
        const auto v = prepare::PinnedStringView::prove(table, ignore_case, false, budget);
        check(v.active() && v.has_locals() && !v.returns_pointer_argument(),
              "0x06000993 finally-only proof inactive");
        check(v.ordinary_locals().size() == 8 && v.ordinary_locals()[3] == 0 && v.ordinary_locals()[4] == 0,
              "0x06000993 local split mismatch");
        check(v.projected_local(3) == ir::ValueType{ir::Kind::ByRef, char_t, true} &&
              v.projected_local(4) == ir::ValueType{ir::Kind::ByRef, u32_t, true},
              "0x06000993 projected locals mismatch");
        check(v.convert(0x17, {ir::Kind::ByRef, char_t, true}) == ir::ValueType{ir::Kind::ByRef, u32_t, true},
              "0x06000993 conv.u cast mismatch");
        check(v.convert(0x97, {ir::Kind::I32, table.primitive(8)}) == ir::ValueType{ir::Kind::ByRef, char_t, true},
              "0x06000993 finally conv.u null mismatch");
        check(v.allows_pointer_arithmetic(0x24, false) && v.allows_pointer_arithmetic(0x66, false) &&
              v.allows_pointer_arithmetic(0x65, true), "0x06000993 missing pointer arithmetic offsets");
        check(!v.allows_pointer_arithmetic(0x42, false) && !v.allows_pointer_arithmetic(0x55, false) &&
              !v.allows_pointer_arithmetic(0x89, false) && !v.allows_pointer_arithmetic(0xa2, false) &&
              !v.allows_pointer_arithmetic(0xa1, true) && !v.allows_pointer_arithmetic(0x00, false),
              "0x06000993 authorized unrelated scalar arithmetic");

        // Locate StringTerminatedView binding at IL_0010 and run full tamper matrix.
        Index first_char_tok = 0;
        for (const auto& ins : il::decode(core.image().body(0x06000993).il)) {
            if (ins.il_offset == 0x10) {
                first_char_tok = ins.operand;
                break;
            }
        }
        check(first_char_tok != 0, "missing ldflda at 0x06000993 IL_0010");
        const auto view_b = v.binding(ir::ManagedOp::FieldAddress, first_char_tok, 0x10);
        check(view_b && view_b->service == static_cast<Index>(Service::StringTerminatedView),
              "missing StringTerminatedView binding on 0x06000993");
        ir::ManagedSite eh_view_site;
        eh_view_site.op = ir::ManagedOp::FieldAddress;
        eh_view_site.il_offset = 0x10;
        eh_view_site.source = 9;
        eh_view_site.destination = 9;
        eh_view_site.count = 1;
        eh_view_site.result = {ir::Kind::ByRef, char_t, false};
        eh_view_site.binding = *view_b;
        eh_view_site.roots = {{9, {ir::Kind::Ref, string_t}}};
        verify_tamper_site(table, ignore_case, comparer_id, eh_view_site, false);

        // StringFill / CopyBlockUnaligned remain strictly forbidden on EH-bearing methods.
        auto forged_fill = eh_view_site;
        forged_fill.op = ir::ManagedOp::Call;
        forged_fill.binding.service = static_cast<Index>(Service::StringFill);
        check(!prepare::valid_pinned_string_site(table, ignore_case, forged_fill),
              "StringFill accepted on EH-bearing method");

        // plan_managed(0x06000993) must clear both 0x110001e6 and 0x110001e8 cleanly.
        bool cleared_both = false;
        try {
            const auto p = prepare::plan_managed(table, ignore_case);
            verify_plan_encode(table, p);
            cleared_both = true;
        } catch (const Failure& f) {
            cleared_both = (f.code == Error::Unsupported && f.steps == 0 &&
                            f.token != 0x110001e6 && f.token != 0x110001e8 && f.token != 0x06000993);
        }
        check(cleared_both, "0x06000993 did not clear both 0x110001e6 and 0x110001e8");
    }

    // 5b. Generic LocalAllocPlan + PinnedStringView composition (0x06000995, local sig 0x110001e8).
    {
        Index budget = 200000;
        const auto slow_id = table.entry({0, 0x06000995});
        const auto v = prepare::PinnedStringView::prove(table, slow_id, false, budget);
        check(v.active() && v.ordinary_locals().size() == 6,
              "0x06000995 PinnedStringView failed to prove");
        const auto p4 = v.projected_local(4);
        const auto p5 = v.projected_local(5);
        check(p4 && p4->kind == ir::Kind::ByRef && p4->type == char_t && p4->readonly_byref,
              "0x06000995 pinned local 4 wrong projection");
        check(p5 && p5->kind == ir::Kind::ByRef && p5->type == u32_t && p5->readonly_byref,
              "0x06000995 uint32* local 5 wrong projection");
        check(v.ordinary_locals()[0] == table.primitive(8) &&
              v.ordinary_locals()[1] == table.szarray(char_t) &&
              v.ordinary_locals()[2] != 0 && v.ordinary_locals()[2] == v.ordinary_locals()[3] &&
              v.ordinary_locals()[4] == 0 && v.ordinary_locals()[5] == 0,
              "0x06000995 ordinary_locals mismatch");
        check(v.convert(0x5b, {ir::Kind::ByRef, char_t, true}) ==
                  ir::ValueType{ir::Kind::ByRef, u32_t, true},
              "0x06000995 conv.u at IL_005b mismatch");
        check(v.convert(0xb7, {ir::Kind::I32, 0}) ==
                  ir::ValueType{ir::Kind::ByRef, char_t, true},
              "0x06000995 AddressNull unpin at IL_00b7 mismatch");
        check(v.allows_pointer_arithmetic(0x85, false) &&
              v.allows_pointer_arithmetic(0x95, true) &&
              v.allows_pointer_arithmetic(0x96, false),
              "0x06000995 pointer arithmetic offsets mismatch");

        types::LayoutTable layouts(table);
        const auto lap = prepare::LocalAllocPlan::prove(table, layouts, slow_id, v.ordinary_locals(), budget);
        const auto* site = lap.at_localloc(0x18);
        check(lap.active() && site && site->element == char_t && site->count == 256,
              "0x06000995 LocalAllocPlan failed to compose with PinnedStringView");

        // plan_managed(0x06000995) must verify 0x06000995's entire body (0x110001e8, localloc IL_0018,
        // Span<char>::GetPinnableReference IL_0052, conv.u IL_005b, ldind.u4) and stop only downstream.
        bool slow_cleared = false;
        try {
            const auto p = prepare::plan_managed(table, slow_id);
            verify_plan_encode(table, p);
            slow_cleared = true;
        } catch (const Failure& f) {
            slow_cleared = (f.code == Error::Unsupported && f.steps == 0 &&
                            f.token != 0x06000995 && f.token != 0x110001e8);
        }
        check(slow_cleared, "0x06000995 body did not verify cleanly end-to-end");

        Index zero_budget = 0;
        rejects([&] { (void)prepare::PinnedStringView::prove(table, slow_id, false, zero_budget); },
                Error::LimitExceeded);
    }

    // 5c. Multi-pinned read-only reinterpret loads (0x06000970 CompareOrdinalHelper, sig 0x110001df).
    {
        const auto ord_id = table.entry({0, 0x06000970});
        const types::TypeId i32_t = table.primitive(8);
        const types::TypeId i64_t = table.primitive(10);

        // table.locals() must remain strictly unchanged (pinned_count contract).
        rejects([&] { (void)table.locals(ord_id); }, Error::Unsupported);

        Index zero_budget = 0;
        rejects([&] { (void)prepare::PinnedStringView::prove(table, ord_id, false, zero_budget); },
                Error::LimitExceeded);
        Index tiny_budget = 50;
        rejects([&] { (void)prepare::PinnedStringView::prove(table, ord_id, false, tiny_budget); },
                Error::LimitExceeded);

        Index budget = 200000;
        const auto v = prepare::PinnedStringView::prove(table, ord_id, false, budget);
        check(v.active() && v.has_locals() && !v.returns_pointer_argument() &&
              v.ordinary_locals().size() == 6,
              "0x06000970 PinnedStringView failed to prove");
        check(v.ordinary_locals()[0] == i32_t &&
              v.ordinary_locals()[1] == 0 && v.ordinary_locals()[2] == 0 &&
              v.ordinary_locals()[3] == 0 && v.ordinary_locals()[4] == 0 &&
              v.ordinary_locals()[5] == 0,
              "0x06000970 ordinary_locals mismatch");
        for (const Index loc : {1u, 2u, 3u, 4u, 5u}) {
            const auto proj = v.projected_local(loc);
            check(proj && *proj == ir::ValueType{ir::Kind::ByRef, char_t, true},
                  "0x06000970 projected local mismatch");
        }

        // Exact 10 authorized reinterpret load offsets (6x ldind.i8, 4x ldind.i4).
        const ir::ValueType ro_char{ir::Kind::ByRef, char_t, true};
        const ir::ValueType rw_char{ir::Kind::ByRef, char_t, false};
        for (const Index off : {0x53u, 0x56u, 0x63u, 0x6bu, 0x75u, 0x7du}) {
            check(v.load(off, ro_char, 10) == ir::ValueType{ir::Kind::I64, i64_t},
                  "0x06000970 missing ldind.i8 reinterpret load");
            check(v.load(off, rw_char, 10).kind == ir::Kind::Void &&
                  v.load(off, ro_char, 8).kind == ir::Kind::Void &&
                  v.load(off, {ir::Kind::ByRef, byte_t, true}, 10).kind == ir::Kind::Void,
                  "0x06000970 ldind.i8 accepted mismatched source/element");
        }
        for (const Index off : {0xa2u, 0xa5u, 0xf6u, 0xf9u}) {
            check(v.load(off, ro_char, 8) == ir::ValueType{ir::Kind::I32, i32_t},
                  "0x06000970 missing ldind.i4 reinterpret load");
            check(v.load(off, rw_char, 8).kind == ir::Kind::Void &&
                  v.load(off, ro_char, 10).kind == ir::Kind::Void,
                  "0x06000970 ldind.i4 accepted mismatched source/element");
        }
        // Ordinary ldind.u2 & unrelated offsets must never be authorized as reinterpret loads.
        for (const Index off : {0x00u, 0x2eu, 0x110u}) {
            check(v.load(off, ro_char, 7).kind == ir::Kind::Void &&
                  v.load(off, ro_char, 8).kind == ir::Kind::Void &&
                  v.load(off, ro_char, 10).kind == ir::Kind::Void,
                  "0x06000970 authorized non-reinterpret load offset");
        }

        // Dual StringTerminatedView bindings at IL_0013 and IL_001c pass full tamper matrix.
        for (const Index off : {0x13u, 0x1cu}) {
            Index fld_tok = 0;
            for (const auto& ins : il::decode(core.image().body(0x06000970).il)) {
                if (ins.il_offset == off) {
                    fld_tok = ins.operand;
                    break;
                }
            }
            check(fld_tok != 0, "missing ldflda in 0x06000970");
            const auto b = v.binding(ir::ManagedOp::FieldAddress, fld_tok, off);
            check(b && b->service == static_cast<Index>(Service::StringTerminatedView),
                  "missing StringTerminatedView binding in 0x06000970");
            ir::ManagedSite st;
            st.op = ir::ManagedOp::FieldAddress;
            st.il_offset = off;
            st.source = 9;
            st.destination = 9;
            st.count = 1;
            st.result = {ir::Kind::ByRef, char_t, false};
            st.binding = *b;
            st.roots = {{9, {ir::Kind::Ref, string_t}}};
            verify_tamper_site(table, ord_id, comparer_id, st, false);
        }

        // Full plan_managed + validate_obligations + interp::encode on 0x06000970 & 0x0600097b.
        for (const Index tok : {0x06000970u, 0x0600097bu}) {
            const auto plan = prepare::plan_managed(table, table.entry({0, tok}));
            verify_plan_encode(table, plan);
        }
    }

    // 5d. String::Trim / TrimStart / TrimEnd (0x06000a5a ReadOnlyPointerHelper + 9 overloads).
    {
        const types::TypeId i32_t = table.primitive(8);
        const auto trim_helper = table.entry({0, 0x06000a5a});
        {
            Index zero_budget = 0;
            rejects([&] { (void)prepare::PinnedStringView::prove(table, trim_helper, false, zero_budget); },
                    Error::LimitExceeded);
            Index tiny_budget = 40;
            rejects([&] { (void)prepare::PinnedStringView::prove(table, trim_helper, false, tiny_budget); },
                    Error::LimitExceeded);

            Index budget = 100000;
            // Entry mode MUST refuse ReadOnlyPointerHelper.
            check(!prepare::PinnedStringView::prove(table, trim_helper, true, budget).active(),
                  "TrimHelper admitted as entry method");

            const auto helper_view = prepare::PinnedStringView::prove(table, trim_helper, false, budget);
            check(helper_view.active() && !helper_view.has_locals() &&
                  !helper_view.returns_pointer_argument(), "TrimHelper proof shape mismatch");
            check(!helper_view.parameter(0).has_value() &&
                  helper_view.parameter(1) == ir::ValueType{ir::Kind::ByRef, char_t, true} &&
                  !helper_view.parameter(2).has_value() &&
                  !helper_view.parameter(3).has_value() &&
                  !helper_view.result().has_value(),
                  "TrimHelper parameter/result projection mismatch");

            // Per-offset pointer arithmetic scoping in TrimHelper:
            // IL_0026/0027 (head loop mul/add) and IL_006b/006c (tail loop mul/add) only.
            check(helper_view.allows_pointer_arithmetic(0x27, false) &&
                  helper_view.allows_pointer_arithmetic(0x6c, false) &&
                  helper_view.allows_pointer_arithmetic(0x26, true) &&
                  helper_view.allows_pointer_arithmetic(0x6b, true),
                  "TrimHelper missing pointer arithmetic offsets");
            check(!helper_view.allows_pointer_arithmetic(0x2e, false) &&
                  !helper_view.allows_pointer_arithmetic(0x3a, false) &&
                  !helper_view.allows_pointer_arithmetic(0x75, false) &&
                  !helper_view.allows_pointer_arithmetic(0x00, false) &&
                  !helper_view.allows_pointer_arithmetic(0x27, true),
                  "TrimHelper authorized unrelated scalar arithmetic");
        }

        for (const Index tok : {0x06000a4fu, 0x06000a50u, 0x06000a53u,
                                0x06000a54u, 0x06000a57u, 0x06000a58u}) {
            const auto id = table.entry({0, tok});
            // table.locals() must continue rejecting pinned StandAloneSig 0x11000021.
            rejects([&] { (void)table.locals(id); }, Error::Unsupported);

            Index budget = 100000;
            const auto v = prepare::PinnedStringView::prove(table, id, false, budget);
            check(v.active() && v.has_locals() && !v.returns_pointer_argument(),
                  "Trim*(char[]/ROS) proof inactive");
            check(v.ordinary_locals().size() == 2 &&
                  v.ordinary_locals()[0] == 0 && v.ordinary_locals()[1] == 0 &&
                  v.projected_local(0) == ir::ValueType{ir::Kind::ByRef, char_t, true} &&
                  v.projected_local(1) == ir::ValueType{ir::Kind::ByRef, char_t, true},
                  "0x11000021 projected locals mismatch");
        }

        for (const Index tok : {0x06000a4eu, 0x06000a52u, 0x06000a56u}) {
            const auto id = table.entry({0, tok});
            Index budget = 100000;
            const auto v = prepare::PinnedStringView::prove(table, id, false, budget);
            check(v.active() && !v.has_locals() && !v.returns_pointer_argument(),
                  "Trim*(char) proof shape mismatch");
            const Index conv_off = (tok == 0x06000a4eu) ? 0x27u : 0x03u;
            check(v.convert(conv_off, {ir::Kind::ByRef, char_t, false}) ==
                      ir::ValueType{ir::Kind::ByRef, char_t, true},
                  "Trim*(char) conv.u projection mismatch");
            check(v.convert(0x00, {ir::Kind::ByRef, char_t, false}).kind == ir::Kind::Void,
                  "Trim*(char) unauthorized offset converted");
        }

        // All 9 String::Trim / TrimStart / TrimEnd overloads must pass full
        // plan_managed + validate_obligations + interp::encode cleanly on the
        // default ADR-0032 host (0x11000021, TrimHelper 0x06000a5a, and downstream
        // bounds/whitespace checks all cleared end-to-end).
        for (const Index tok : {0x06000a4eu, 0x06000a4fu, 0x06000a50u,
                                0x06000a52u, 0x06000a53u, 0x06000a54u,
                                0x06000a56u, 0x06000a57u, 0x06000a58u}) {
            const auto plan = prepare::plan_managed(table, table.entry({0, tok}));
            verify_plan_encode(table, plan);
        }

        // Full PinnedArrayView tamper matrix on Trim(char[]) (0x06000a4f, IL_0011).
        {
            const auto trim_arr_id = table.entry({0, 0x06000a4fu});
            Index budget = 100000;
            const auto v = prepare::PinnedStringView::prove(table, trim_arr_id, false, budget);
            Index ldelema_tok = 0;
            for (const auto& ins : il::decode(core.image().body(0x06000a4fu).il)) {
                if (ins.il_offset == 0x11u) {
                    ldelema_tok = ins.operand;
                    break;
                }
            }
            check(ldelema_tok != 0, "missing ldelema at 0x06000a4f IL_0011");
            const auto arr_b = v.binding(ir::ManagedOp::ElementAddress, ldelema_tok, 0x11u);
            check(arr_b && arr_b->service == static_cast<Index>(Service::PinnedArrayView),
                  "missing PinnedArrayView binding on 0x06000a4f");
            ir::ManagedSite site;
            site.op = ir::ManagedOp::ElementAddress;
            site.il_offset = 0x11u;
            site.source = 9;
            site.destination = 9;
            site.count = 2;
            site.result = {ir::Kind::ByRef, char_t, false};
            site.binding = *arr_b;
            site.roots = {{9, {ir::Kind::Ref, table.szarray(char_t)}}};
            verify_tamper_site(table, trim_arr_id, comparer_id, site, true);

            auto bad_op = site;
            bad_op.op = ir::ManagedOp::Call;
            check(!prepare::valid_pinned_string_site(table, trim_arr_id, bad_op),
                  "PinnedArrayView accepted Call op");

            auto bad_owner = site;
            bad_owner.binding.owner = {ir::Kind::Ref, table.szarray(byte_t)};
            check(!prepare::valid_pinned_string_site(table, trim_arr_id, bad_owner),
                  "PinnedArrayView accepted byte[] owner");

            auto bad_elem = site;
            bad_elem.result.type = i32_t;
            bad_elem.binding.symbol = i32_t;
            bad_elem.binding.value.type = i32_t;
            check(!prepare::valid_pinned_string_site(table, trim_arr_id, bad_elem),
                  "PinnedArrayView accepted int32 element");

            auto bad_idx_root = site;
            bad_idx_root.roots.push_back({site.source + 1, {ir::Kind::Ref, string_t}});
            check(!prepare::valid_pinned_string_site(table, trim_arr_id, bad_idx_root),
                  "PinnedArrayView accepted root on index slot");
        }
    }

    // 6. Negative controls: non-char pinned locals (0x06000994 / 0x0600a4b6).
    {
        Index budget = 200000;
        for (const Index tok : {0x06000994u, 0x0600a4b6u}) {
            const auto id = table.entry({0, tok});
            const auto v = prepare::PinnedStringView::prove(table, id, false, budget);
            check(!v.active(), "non-string pinned method unexpectedly proved");
            rejects([&] { (void)prepare::plan_managed(table, id); }, Error::Unsupported);
        }
    }
}

void run_user_suite(const std::string& fx_dir, const std::string& rel_dll, const std::string& dbg_dll) {
    const auto core_buf = read_file((fx_dir + "/System.Private.CoreLib.dll").c_str());
    const auto rt_buf = read_file((fx_dir + "/System.Runtime.dll").c_str());
    const auto col_buf = read_file((fx_dir + "/System.Collections.dll").c_str());
    const loader::FrameworkInput core(view(core_buf), "win-x64");
    const loader::FrameworkInput rt(view(rt_buf), "win-x64");
    const loader::FrameworkInput col(view(col_buf), "win-x64");

    auto run_one = [&](const std::string& dll_path, const char* tag) {
        const auto user_buf = read_file(dll_path.c_str());
        const metadata::CliImage user_img(view(user_buf));
        const types::BindingScope scope({&user_img, &core.image(), &rt.image(), &col.image()},
                                        {&core, &rt, &col});
        types::InstantiationTable table(scope);

        const auto pos_tok = user_img.resolve_i32("PinnedStringCases.Positive", "EntryPositive", "i32(i32)");
        const auto pos_plan = prepare::plan_managed(table, table.entry({0, pos_tok}));
        verify_plan_encode(table, pos_plan);

        for (bool stress : {false, true}) {
            vm::StaticState statics;
            const auto program = runtime::compile_calls(pos_plan, statics);
            types::LayoutTable layouts(table);
            vm::ManagedHeap heap(table, layouts);
            runtime::ManagedServices services{table, layouts, heap, stress};
            for (std::int32_t i = 0; i <= 16; ++i) {
                interp::Execution exec{1000000};
                runtime::CallStatus status;
                const auto v = runtime::invoke_calls(program, statics, &i, 1, exec, {}, &status, &services);
                check(!status.faulted, "EntryPositive faulted");
                std::printf("USER_%s%s %d %d\n", tag, stress ? "_GC" : "", i, v);
            }
        }

        // OOB runtime refusal & NUL read.
        {
            const auto oob_tok = user_img.resolve_i32("PinnedStringCases.Positive", "EntryOob", "i32(i32)");
            const auto oob_plan = prepare::plan_managed(table, table.entry({0, oob_tok}));
            vm::StaticState statics;
            const auto program = runtime::compile_calls(oob_plan, statics);
            types::LayoutTable layouts(table);
            vm::ManagedHeap heap(table, layouts);
            runtime::ManagedServices services{table, layouts, heap, false};
            std::int32_t zero = 0, one = 1;
            interp::Execution exec0{1000000};
            runtime::CallStatus status0;
            check(runtime::invoke_calls(program, statics, &zero, 1, exec0, {}, &status0, &services) == 0 &&
                  !status0.faulted, "trailing NUL read failed");
            bool refused = false;
            try {
                interp::Execution exec1{1000000};
                runtime::CallStatus status1;
                (void)runtime::invoke_calls(program, statics, &one, 1, exec1, {}, &status1, &services);
            } catch (const Failure& f) {
                refused = (f.code == Error::BadArgument);
            }
            check(refused, "out-of-bounds pinned string read was not refused");
        }

        // Null string & null pointer cast dereference both throw NullReferenceException.
        for (const char* name : {"EntryNull", "EntryNullCast"}) {
            const auto tok = user_img.resolve_i32("PinnedStringCases.Positive", name, "i32(i32)");
            const auto plan = prepare::plan_managed(table, table.entry({0, tok}));
            vm::StaticState statics;
            const auto program = runtime::compile_calls(plan, statics);
            types::LayoutTable layouts(table);
            vm::ManagedHeap heap(table, layouts);
            runtime::ManagedServices services{table, layouts, heap, false};
            std::int32_t zero = 0;
            bool faulted = false;
            try {
                interp::Execution exec{1000000};
                runtime::CallStatus status;
                (void)runtime::invoke_calls(program, statics, &zero, 1, exec, {}, &status, &services);
                faulted = status.faulted;
            } catch (const Failure& f) {
                faulted = (f.code == Error::ManagedException);
            }
            check(faulted, name);
        }

        // All 7 negative C# cases must reject at Stage 8 with zero steps.
        for (const char* name : {"WriteThroughFixed", "PinCharArray", "LeakPointerAsInt",
                                 "PointerDifference", "UserPointerHelper",
                                 "AddressOfPtrLocal", "NonZeroConstPtr"}) {
            const auto tok = user_img.resolve_i32("PinnedStringCases.Negative", name, "i32(i32)");
            rejects([&] { (void)prepare::plan_managed(table, table.entry({0, tok})); }, Error::Unsupported);
        }

        // Adversarial binary IL hijack test (#148 item 1):
        // Patch HijackByRefTarget(string s, ref int x) so the `ldarg.1; ldind.i4` tail
        // becomes `ldarg.1; ldc.i4.4; add; ldind.i4` while a dummy `fixed (char* p = s)`
        // sits earlier in the same method. Must reject at Stage 8!
        {
            const auto entry_tok = user_img.resolve_i32("PinnedStringCases.Positive", "EntryHijackBaseline", "i32(i32)");
            // Baseline without patch plans and runs cleanly.
            const auto base_plan = prepare::plan_managed(table, table.entry({0, entry_tok}));
            verify_plan_encode(table, base_plan);

            // Locate HijackByRefTarget in the user image and patch `ldarg.1; nop; nop; ldind.i4` -> `ldarg.1; ldc.i4.4; add; ldind.i4`.
            const auto& tables = user_img.tables();
            Index target_tok = 0;
            for (Index r = 1; r <= tables.rows(6); ++r) {
                const Index tok = 0x06000000u | r;
                if (user_img.method(tok).name == "HijackByRefTarget") {
                    target_tok = tok;
                    break;
                }
            }
            check(target_tok != 0, "missing HijackByRefTarget");
            const auto body = user_img.body(target_tok);
            auto patched = user_buf;
            auto* il = patched.data() + body.file_offset;
            // Find `0x03 (ldarg.1), 0x4A (ldind.i4)` preceded by `0x00, 0x00` or replace `ldarg.1; ldind.i4; ldc.i4.4; add` -> `ldarg.1; ldc.i4.4; add; ldind.i4`!
            bool patched_ok = false;
            for (Index k = 0; k + 4 <= body.il.size; ++k) {
                if (il[k] == 0x03 && il[k + 1] == 0x4a && il[k + 2] == 0x1a && il[k + 3] == 0x58) {
                    // Rewrite `ldarg.1; ldind.i4; ldc.i4.4; add` -> `ldarg.1; ldc.i4.4; add; ldind.i4`
                    il[k] = 0x03;
                    il[k + 1] = 0x1a;
                    il[k + 2] = 0x58;
                    il[k + 3] = 0x4a;
                    patched_ok = true;
                    break;
                }
            }
            check(patched_ok, "could not locate hijack pattern in HijackByRefTarget");
            const metadata::CliImage bad_img(view(patched));
            const types::BindingScope bad_scope({&bad_img, &core.image(), &rt.image(), &col.image()},
                                                {&core, &rt, &col});
            types::InstantiationTable bad_table(bad_scope);
            rejects([&] { (void)prepare::plan_managed(bad_table, bad_table.entry({0, entry_tok})); },
                    Error::Unsupported);
        }
    };

    run_one(rel_dll, "REL");
    run_one(dbg_dll, "DBG");
}

void run_eh_suite(const std::string& fx_dir, const std::string& rel_dll, const std::string& dbg_dll) {
    const auto core_buf = read_file((fx_dir + "/System.Private.CoreLib.dll").c_str());
    const auto rt_buf = read_file((fx_dir + "/System.Runtime.dll").c_str());
    const auto col_buf = read_file((fx_dir + "/System.Collections.dll").c_str());
    const loader::FrameworkInput core(view(core_buf), "win-x64");
    const loader::FrameworkInput rt(view(rt_buf), "win-x64");
    const loader::FrameworkInput col(view(col_buf), "win-x64");

    auto run_one = [&](const std::string& dll_path, const char* tag) {
        const auto user_buf = read_file(dll_path.c_str());
        const metadata::CliImage user_img(view(user_buf));
        const types::BindingScope scope({&user_img, &core.image(), &rt.image(), &col.image()},
                                        {&core, &rt, &col});
        types::InstantiationTable table(scope);

        const auto entry_tok = user_img.resolve_i32("PinnedEhCases.Positive", "Entry", "i32(i32)");
        const auto plan = prepare::plan_managed(table, table.entry({0, entry_tok}));
        verify_plan_encode(table, plan);

        for (bool stress : {false, true}) {
            vm::StaticState statics;
            const auto program = runtime::compile_calls(plan, statics);
            types::LayoutTable layouts(table);
            vm::ManagedHeap heap(table, layouts);
            runtime::ManagedServices services{table, layouts, heap, stress};
            for (std::int32_t i = 0; i <= 12; ++i) {
                interp::Execution exec{1000000};
                runtime::CallStatus status;
                const auto v = runtime::invoke_calls(program, statics, &i, 1, exec, {}, &status, &services);
                check(!status.faulted, "EhCases.Positive faulted");
                std::printf("EH_%s%s %d %d\n", tag, stress ? "_GC" : "", i, v);
            }
        }

        for (const char* neg : {"CatchInFixedMethod", "WriteInFinally"}) {
            const auto ntok = user_img.resolve_i32("PinnedEhCases.Negative", neg, "i32(i32)");
            rejects([&] { (void)prepare::plan_managed(table, table.entry({0, ntok})); }, Error::Unsupported);
        }

        // Locate GotoOutOfFixed for binary EH/IL adversarial corruption tests.
        Index goto_tok = 0;
        const auto& tables = user_img.tables();
        for (Index r = 1; r <= tables.rows(6); ++r) {
            const Index tok = 0x06000000u | r;
            if (user_img.method(tok).name == "GotoOutOfFixed") {
                goto_tok = tok;
                break;
            }
        }
        check(goto_tok != 0, "missing GotoOutOfFixed");
        const auto body = user_img.body(goto_tok);
        check(body.has_eh && body.clauses.size() == 1 && body.clauses[0].flags == 2,
              "expected single finally clause in GotoOutOfFixed");

        // Attack A: flip EH clause flags from FINALLY (2) -> FAULT (4); must reject at Stage 8.
        {
            auto patched = user_buf;
            const Index off = body.clauses[0].file_offset;
            check(off + 2 <= patched.size() && patched[off] == 2, "unexpected EH clause flag byte");
            patched[off] = 4;
            const metadata::CliImage bad_img(view(patched));
            const types::BindingScope bad_scope({&bad_img, &core.image(), &rt.image(), &col.image()},
                                                {&core, &rt, &col});
            types::InstantiationTable bad_table(bad_scope);
            rejects([&] { (void)prepare::plan_managed(bad_table, bad_table.entry({0, entry_tok})); },
                    Error::Unsupported);
        }

        // Attack B: rewrite finally unpin (`ldc.i4.0; conv.u; stloc.X; endfinally`) into
        // reading the pinned local (`ldloc.X; ldind.u2; pop; endfinally`) — must fail closed
        // because pinned local is Uninit at finally entry!
        {
            auto patched = user_buf;
            const Index h_off = body.clauses[0].handler_offset;
            const Index h_len = body.clauses[0].handler_length;
            auto* h_il = patched.data() + body.file_offset + h_off;
            if (h_len == 4 && h_il[0] == 0x16 && h_il[1] == 0xe0 &&
                h_il[2] >= 0x0a && h_il[2] <= 0x0d && h_il[3] == 0xdc) {
                const std::uint8_t ldloc_short = static_cast<std::uint8_t>(0x06u + (h_il[2] - 0x0au));
                h_il[0] = ldloc_short;  // ldloc.<pin>
                h_il[1] = 0x49;         // ldind.u2
                h_il[2] = 0x26;         // pop
                h_il[3] = 0xdc;         // endfinally
            } else if (h_len == 5 && h_il[0] == 0x16 && h_il[1] == 0xe0 &&
                       h_il[2] == 0x13 && h_il[4] == 0xdc) {
                const std::uint8_t loc_idx = h_il[3];
                h_il[0] = 0x11;         // ldloc.s <pin>
                h_il[1] = loc_idx;
                h_il[2] = 0x49;         // ldind.u2
                h_il[3] = 0x26;         // pop
                h_il[4] = 0xdc;         // endfinally
            } else {
                check(false, "unexpected unpin finally shape");
            }
            const metadata::CliImage bad_img(view(patched));
            const types::BindingScope bad_scope({&bad_img, &core.image(), &rt.image(), &col.image()},
                                                {&core, &rt, &col});
            types::InstantiationTable bad_table(bad_scope);
            Index budget = 200000;
            const auto bad_view = prepare::PinnedStringView::prove(
                bad_table, bad_table.entry({0, goto_tok}), false, budget);
            check(!bad_view.active(), "uninitialized pinned read in finally was not rejected");
            rejects([&] { (void)prepare::plan_managed(bad_table, bad_table.entry({0, entry_tok})); },
                    Error::Unsupported);
        }

        // Nested-finally exceptional-unwind & duplicate-handler attacks (C0..C3) on NestedUnwindReadTarget.
        Index nested_tok = 0;
        for (Index r = 1; r <= tables.rows(6); ++r) {
            const Index tok = 0x06000000u | r;
            if (user_img.method(tok).name == "NestedUnwindReadTarget") {
                nested_tok = tok;
                break;
            }
        }
        check(nested_tok != 0, "missing NestedUnwindReadTarget");
        const auto nbody = user_img.body(nested_tok);
        check(nbody.has_eh && nbody.clauses.size() == 2 &&
              nbody.clauses[0].flags == 2 && nbody.clauses[1].flags == 2,
              "expected two finally clauses in NestedUnwindReadTarget");
        const auto& cl0 = nbody.clauses[0];
        const auto& cl1 = nbody.clauses[1];
        check(cl0.handler_length >= 4 && cl1.handler_length >= 5,
              "nested finally handlers too small for binary attack rewrite");
        check(cl1.file_offset + 8 <= user_buf.size() &&
              user_buf[cl1.file_offset + 4] == cl1.try_length &&
              user_buf[cl1.file_offset + 5] == static_cast<std::uint8_t>(cl1.handler_offset & 0xffu) &&
              user_buf[cl1.file_offset + 6] == static_cast<std::uint8_t>((cl1.handler_offset >> 8) & 0xffu) &&
              user_buf[cl1.file_offset + 7] == cl1.handler_length,
              "expected small EH clause layout in NestedUnwindReadTarget");

        // Helper: prepare a copy where loc.1 (pinned char&) is definitely initialized before outer try,
        // inner try exits only via throw (zero leave instructions), and outer finally reads loc.1.
        auto make_nested_base = [&](bool shrink_outer_try, bool unpin_in_inner) {
            auto patched = user_buf;
            auto* il = patched.data() + nbody.file_offset;
            // 1. NOP out the null-string bypass (`ldarg.0; brtrue.s +4; ldc.i4.0; conv.u; br.s +9`)
            //    so loc.1 is definitely PinnedRef on all paths entering outer try.
            bool found_null_skip = false;
            for (Index k = 0; k + 7 <= cl1.try_offset; ++k) {
                if (il[k] == 0x02 && il[k + 1] == 0x2d && il[k + 2] == 0x04 &&
                    il[k + 3] == 0x16 && il[k + 4] == 0xe0 && il[k + 5] == 0x2b && il[k + 6] == 0x09) {
                    std::memset(il + k, 0x00, 7);
                    found_null_skip = true;
                    break;
                }
            }
            check(found_null_skip, "could not locate fixed null-skip prologue");

            // 2. Replace inner try's `leave.s` (`0xde XX`) with `ldnull; throw` (`0x14 0x7a`)
            //    so inner try has zero leave edges exiting outer try (exceptional unwind only).
            bool replaced_leave = false;
            for (const auto& ins : il::decode(nbody.il)) {
                if (ins.il_offset >= cl0.try_offset && ins.il_offset < cl0.try_offset + cl0.try_length &&
                    ins.code == il::Code::Leave && ins.next_offset - ins.il_offset == 2) {
                    il[ins.il_offset] = 0x14;      // ldnull
                    il[ins.il_offset + 1] = 0x7a;  // throw
                    replaced_leave = true;
                }
            }
            check(replaced_leave, "could not locate inner try leave.s");

            // 3. Rewrite outer finally (cl1) to read loc.1: `ldloc.1; conv.u; ldind.u2; pop; nop...; endfinally`.
            auto* h1 = il + cl1.handler_offset;
            std::memset(h1, 0x00, cl1.handler_length);
            h1[0] = 0x07;  // ldloc.1
            h1[1] = 0xe0;  // conv.u
            h1[2] = 0x49;  // ldind.u2
            h1[3] = 0x26;  // pop
            h1[cl1.handler_length - 1] = 0xdc;  // endfinally

            // 4. Optionally rewrite inner finally (cl0) to unpin loc.1: `ldc.i4.0; conv.u; stloc.1; nop...; endfinally`.
            if (unpin_in_inner) {
                auto* h0 = il + cl0.handler_offset;
                std::memset(h0, 0x00, cl0.handler_length);
                h0[0] = 0x16;  // ldc.i4.0
                h0[1] = 0xe0;  // conv.u
                h0[2] = 0x0b;  // stloc.1
                h0[cl0.handler_length - 1] = 0xdc;  // endfinally
            }

            // 5. Optionally shrink cl1.try_end to cl0.handler_offset so cl1.try encloses cl0.try
            //    without enclosing cl0.handler (same try span in Release, strictly wider in Debug).
            if (shrink_outer_try) {
                const Index shrunk_len = cl0.handler_offset - cl1.try_offset;
                check(shrunk_len > 0 && shrunk_len <= 255, "invalid shrunk outer try length");
                patched[cl1.file_offset + 4] = static_cast<std::uint8_t>(shrunk_len);
            }
            return patched;
        };

        auto prove_nested = [&](const std::vector<std::uint8_t>& buf) -> bool {
            const metadata::CliImage img(view(buf));
            const types::BindingScope sc({&img, &core.image(), &rt.image(), &col.image()},
                                         {&core, &rt, &col});
            types::InstantiationTable tbl(sc);
            Index budget = 200000;
            return prepare::PinnedStringView::prove(tbl, tbl.entry({0, nested_tok}), false, budget).active();
        };

        // Control C0: outer finally reads definitely-pinned loc.1 while inner finally leaves it pinned -> MUST prove!
        check(prove_nested(make_nested_base(true, false)),
              "nested-finally C0 positive control unexpectedly rejected");

        // Attack C1: valid ECMA-335 nesting — inner finally unpins loc.1, outer finally reads loc.1 -> MUST reject!
        {
            const auto c1 = make_nested_base(false, true);
            check(!prove_nested(c1), "nested-finally C1 (valid nesting unpin->read) was not rejected");
            const metadata::CliImage img(view(c1));
            const types::BindingScope sc({&img, &core.image(), &rt.image(), &col.image()},
                                         {&core, &rt, &col});
            types::InstantiationTable tbl(sc);
            rejects([&] { (void)prepare::plan_managed(tbl, tbl.entry({0, entry_tok})); }, Error::Unsupported);
        }

        // Attack C2: outer try encloses inner try without enclosing inner handler, zero leave edges —
        // inner finally unpins loc.1, exceptional unwind enters outer finally reading loc.1 -> MUST reject!
        check(!prove_nested(make_nested_base(true, true)),
              "nested-finally C2 (exceptional unwind edge unpin->read) was not rejected");

        // Attack C3: identical handler intervals across two finally clauses -> MUST reject!
        {
            auto c3 = make_nested_base(true, false);
            c3[cl1.file_offset + 5] = user_buf[cl0.file_offset + 5];
            c3[cl1.file_offset + 6] = user_buf[cl0.file_offset + 6];
            c3[cl1.file_offset + 7] = user_buf[cl0.file_offset + 7];
            check(!prove_nested(c3), "nested-finally C3 (duplicate handler interval) was not rejected");
        }
    };

    run_one(rel_dll, "REL");
    run_one(dbg_dll, "DBG");
}

void run_composed_suite(const std::string& fx_dir, const std::string& rel_dll, const std::string& dbg_dll) {
    const auto core_buf = read_file((fx_dir + "/System.Private.CoreLib.dll").c_str());
    const auto rt_buf = read_file((fx_dir + "/System.Runtime.dll").c_str());
    const auto col_buf = read_file((fx_dir + "/System.Collections.dll").c_str());
    const loader::FrameworkInput core(view(core_buf), "win-x64");
    const loader::FrameworkInput rt(view(rt_buf), "win-x64");
    const loader::FrameworkInput col(view(col_buf), "win-x64");

    struct Case {
        const char* name;
        std::int32_t arg;
    };
    const Case positives[] = {
        {"HashStackallocSpan", 0},
        {"HashStackallocSpan", 7},
        {"DynamicStackallocPin", 0},
        {"DynamicStackallocPin", 5},
        {"ReadOnlySpanPin", 11},
        {"DualStringAndSpanPin", 0},
        {"DualStringAndSpanPin", 3},
        {"TryFinallyStackallocPin", 4},
        {"CustomPinnablePin", 2},
    };

    auto run_one = [&](const std::string& dll_path, const char* tag) {
        const auto user_buf = read_file(dll_path.c_str());
        const metadata::CliImage user_img(view(user_buf));
        const types::BindingScope scope({&user_img, &core.image(), &rt.image(), &col.image()},
                                        {&core, &rt, &col});
        types::InstantiationTable table(scope);

        for (const auto& c : positives) {
            const auto tok = user_img.resolve_i32("ComposedCases.Positive", c.name, "i32(i32)");
            const auto plan = prepare::plan_managed(table, table.entry({0, tok}));
            verify_plan_encode(table, plan);
            for (bool stress : {false, true}) {
                vm::StaticState statics;
                const auto program = runtime::compile_calls(plan, statics);
                types::LayoutTable layouts(table);
                vm::ManagedHeap heap(table, layouts);
                runtime::ManagedServices services{table, layouts, heap, stress};
                interp::Execution exec{2000000};
                runtime::CallStatus status;
                std::int32_t arg = c.arg;
                const auto v = runtime::invoke_calls(program, statics, &arg, 1, exec, {}, &status, &services);
                check(!status.faulted, c.name);
                std::printf("COMPOSED_%s%s %s(%d) %d\n", tag, stress ? "_GC" : "", c.name, c.arg, v);
            }
        }

        for (const char* neg : {"WriteThroughPinnedSpan", "WriteThroughUintPtr", "UnmatchedRawLocallocWithPin"}) {
            const auto tok = user_img.resolve_i32("ComposedCases.Negative", neg, "i32(i32)");
            rejects([&] { (void)prepare::plan_managed(table, table.entry({0, tok})); }, Error::Unsupported);
        }

        // Binary local-sig tamper matrix for close_ordinary_local (#378):
        // S1-S3 on HashStackallocSpan (0x15 0x11 <Span`1> 01 03); S4-S5 on CustomPinnablePin (0x11 <CharSpanHolder>).
        {
            const auto& tables = user_img.tables();
            auto prove_user_tampered = [&](const std::vector<std::uint8_t>& patched, Index method_tok) -> bool {
                try {
                    const metadata::CliImage bad_img(view(patched));
                    const types::BindingScope bad_scope({&bad_img, &core.image(), &rt.image(), &col.image()},
                                                        {&core, &rt, &col});
                    types::InstantiationTable bad_table(bad_scope);
                    Index b = 200000;
                    return prepare::PinnedStringView::prove(
                        bad_table, bad_table.entry({0, method_tok}), false, b).active();
                } catch (const Failure& f) {
                    check(f.code == Error::BadImage || f.code == Error::Unsupported,
                          "unexpected failure code on tampered user local sig");
                    return false;
                }
            };

            // S1-S3: HashStackallocSpan has `15 11 <Span`1 TypeRef> 01 03`.
            const auto hash_tok = user_img.resolve_i32("ComposedCases.Positive", "HashStackallocSpan", "i32(i32)");
            const auto hash_sig = user_img.body(hash_tok).local_signature;
            check(hash_sig != 0, "HashStackallocSpan missing local sig");
            const auto hash_idx = tables.column(hash_sig, 0);
            const auto hash_blob = tables.blob(hash_idx);
            const auto hash_off = tables.blob_file_offset(hash_idx);
            check(hash_off != unknown_offset, "HashStackallocSpan missing blob offset");
            std::size_t gi_idx = 0;
            for (std::size_t i = 2; i + 3 < hash_blob.size; ++i) {
                if (hash_blob.data[i] == 0x15 && hash_blob.data[i + 1] == 0x11 &&
                    (hash_blob.data[i + 2] & 0x80u) == 0u) {
                    gi_idx = i;
                    break;
                }
            }
            check(gi_idx != 0, "could not locate 0x15 0x11 Span`1 local in HashStackallocSpan");

            // S1: flip generic_kind 0x11 -> 0x12 (CLASS on valuetype Span<char>).
            auto s1 = user_buf;
            s1[hash_off + gi_idx + 1] = 0x12;
            check(!prove_user_tampered(s1, hash_tok), "S1 0x15 CLASS on Span<char> was not rejected");

            // S2: replace open Span`1 TypeRef with non-open TypeDef (Positive, row 2 -> coded 0x08).
            auto s2 = user_buf;
            s2[hash_off + gi_idx + 2] = 0x08;
            check(!prove_user_tampered(s2, hash_tok), "S2 0x15 non-open TypeDef was not rejected");

            // S3: replace open Span`1 TypeRef with closed unary TypeSpec (0x1b, tag 2).
            Index unary_ts_row = 0;
            for (Index r = 1; r <= tables.rows(0x1b) && r < 32; ++r) {
                const auto tsb = tables.blob(tables.column(0x1b000000u | r, 0));
                if (tsb.size >= 4 && tsb.data[0] == 0x15 && tsb.data[1] == 0x11) {
                    unary_ts_row = r;
                    break;
                }
            }
            check(unary_ts_row != 0, "could not locate 1-byte closed unary TypeSpec in ComposedCases");
            auto s3 = user_buf;
            s3[hash_off + gi_idx + 2] = static_cast<std::uint8_t>((unary_ts_row << 2) | 2u);
            check(!prove_user_tampered(s3, hash_tok), "S3 0x15 closed TypeSpec was not rejected");

            // S4-S5: CustomPinnablePin has `11 <CharSpanHolder TypeDef>`.
            const auto cust_tok = user_img.resolve_i32("ComposedCases.Positive", "CustomPinnablePin", "i32(i32)");
            const auto cust_sig = user_img.body(cust_tok).local_signature;
            check(cust_sig != 0, "CustomPinnablePin missing local sig");
            const auto cust_idx = tables.column(cust_sig, 0);
            const auto cust_blob = tables.blob(cust_idx);
            const auto cust_off = tables.blob_file_offset(cust_idx);
            check(cust_off != unknown_offset, "CustomPinnablePin missing blob offset");
            std::size_t vt_idx = 0;
            for (std::size_t i = 2; i + 1 < cust_blob.size; ++i) {
                if (cust_blob.data[i] == 0x11 && (i == 2 || cust_blob.data[i - 1] != 0x15)) {
                    vt_idx = i;
                    break;
                }
            }
            check(vt_idx != 0, "could not locate 0x11 CharSpanHolder local in CustomPinnablePin");

            // S4: flip VALUETYPE (0x11) -> CLASS (0x12) on CharSpanHolder struct local.
            auto s4 = user_buf;
            s4[cust_off + vt_idx] = 0x12;
            check(!prove_user_tampered(s4, cust_tok), "S4 0x12 CLASS on struct local was not rejected");

            // S5: replace CharSpanHolder TypeDef token with TypeSpec token (0x1b, tag 2).
            check((cust_blob.data[vt_idx + 1] & 0x80u) == 0u, "expected 1-byte TypeDef token");
            auto s5 = user_buf;
            s5[cust_off + vt_idx + 1] = static_cast<std::uint8_t>((unary_ts_row << 2) | 2u);
            check(!prove_user_tampered(s5, cust_tok), "S5 0x11 TypeSpec token local was not rejected");
        }
    };

    run_one(rel_dll, "REL");
    run_one(dbg_dll, "DBG");
}

void run_trim_suite(const std::string& fx_dir, const std::string& rel_dll, const std::string& dbg_dll) {
    const auto core_buf = read_file((fx_dir + "/System.Private.CoreLib.dll").c_str());
    const auto rt_buf = read_file((fx_dir + "/System.Runtime.dll").c_str());
    const auto col_buf = read_file((fx_dir + "/System.Collections.dll").c_str());
    const loader::FrameworkInput core(view(core_buf), "win-x64");
    const loader::FrameworkInput rt(view(rt_buf), "win-x64");
    const loader::FrameworkInput col(view(col_buf), "win-x64");

    struct Group {
        const char* name;
        std::int32_t count;
    };
    const Group groups[] = {
        {"TrimStartCharCases", 6},
        {"TrimStartCharArrayCases", 6},
        {"TrimStartSpanCases", 6},
    };

    auto run_one = [&](const std::string& dll_path, const char* tag) {
        const auto user_buf = read_file(dll_path.c_str());
        const metadata::CliImage user_img(view(user_buf));
        const types::BindingScope scope({&user_img, &core.image(), &rt.image(), &col.image()},
                                        {&core, &rt, &col});
        types::InstantiationTable table(scope);

        for (const auto& g : groups) {
            const auto tok = user_img.resolve_i32("TrimCases.Positive", g.name, "i32(i32)");
            const auto plan = prepare::plan_managed(table, table.entry({0, tok}));
            verify_plan_encode(table, plan);
            for (bool stress : {false, true}) {
                vm::StaticState statics;
                const auto program = runtime::compile_calls(plan, statics);
                types::LayoutTable layouts(table);
                vm::ManagedHeap heap(table, layouts);
                runtime::ManagedServices services{table, layouts, heap, stress};
                for (std::int32_t m = 0; m < g.count; ++m) {
                    interp::Execution exec{2000000};
                    runtime::CallStatus status;
                    const auto v = runtime::invoke_calls(program, statics, &m, 1, exec, {}, &status, &services);
                    check(!status.faulted, g.name);
                    std::printf("TRIM_%s%s %s(%d) %d\n", tag, stress ? "_GC" : "", g.name, m, v);
                }
            }
        }

        for (const char* neg : {"UserPinCharArray", "UserReadOnlySpanIndexerNoImmediateLoad",
                                "UserPointerHelperWithLdarga"}) {
            const auto tok = user_img.resolve_i32("TrimCases.Negative", neg, "i32(i32)");
            rejects([&] { (void)prepare::plan_managed(table, table.entry({0, tok})); }, Error::Unsupported);
        }
    };

    run_one(rel_dll, "REL");
    run_one(dbg_dll, "DBG");
}

void run_ordinal_suite(const std::string& fx_dir, const std::string& rel_dll, const std::string& dbg_dll) {
    const auto core_buf = read_file((fx_dir + "/System.Private.CoreLib.dll").c_str());
    const auto rt_buf = read_file((fx_dir + "/System.Runtime.dll").c_str());
    const auto col_buf = read_file((fx_dir + "/System.Collections.dll").c_str());
    const loader::FrameworkInput core(view(core_buf), "win-x64");
    const loader::FrameworkInput rt(view(rt_buf), "win-x64");
    const loader::FrameworkInput col(view(col_buf), "win-x64");

    struct Group {
        const char* name;
        std::int32_t count;
    };
    const Group groups[] = {
        {"CompareOrdinalMatrix", 30},
        {"DualPinnedReinterpretLoad", 2},
    };

    auto run_one = [&](const std::string& dll_path, const char* tag) {
        const auto user_buf = read_file(dll_path.c_str());
        const metadata::CliImage user_img(view(user_buf));
        const types::BindingScope scope({&user_img, &core.image(), &rt.image(), &col.image()},
                                        {&core, &rt, &col});
        types::InstantiationTable table(scope);

        for (const auto& g : groups) {
            const auto tok = user_img.resolve_i32("OrdinalCases.Positive", g.name, "i32(i32)");
            const auto plan = prepare::plan_managed(table, table.entry({0, tok}));
            verify_plan_encode(table, plan);
            for (bool stress : {false, true}) {
                vm::StaticState statics;
                const auto program = runtime::compile_calls(plan, statics);
                types::LayoutTable layouts(table);
                vm::ManagedHeap heap(table, layouts);
                runtime::ManagedServices services{table, layouts, heap, stress};
                for (std::int32_t m = 0; m < g.count; ++m) {
                    interp::Execution exec{2000000};
                    runtime::CallStatus status;
                    const auto v = runtime::invoke_calls(program, statics, &m, 1, exec, {}, &status, &services);
                    check(!status.faulted, g.name);
                    std::printf("ORD_%s%s %s(%d) %d\n", tag, stress ? "_GC" : "", g.name, m, v);
                }
            }
        }

        // Runtime OOB controls must fail closed with Error::BadArgument (never read past bounds).
        for (const char* oob : {"OobLongReadOnShortString", "OobPastEmptyZeroPad"}) {
            const auto tok = user_img.resolve_i32("OrdinalCases.RuntimeOob", oob, "i32(i32)");
            const auto plan = prepare::plan_managed(table, table.entry({0, tok}));
            verify_plan_encode(table, plan);
            vm::StaticState statics;
            const auto program = runtime::compile_calls(plan, statics);
            types::LayoutTable layouts(table);
            vm::ManagedHeap heap(table, layouts);
            runtime::ManagedServices services{table, layouts, heap, false};
            std::int32_t zero = 0;
            bool rejected = false;
            try {
                interp::Execution exec{1000000};
                runtime::CallStatus status;
                (void)runtime::invoke_calls(program, statics, &zero, 1, exec, {}, &status, &services);
            } catch (const Failure& f) {
                rejected = (f.code == Error::BadArgument);
            }
            check(rejected, oob);
        }

        for (const char* neg : {"WriteThroughIntPtr", "WriteThroughLongPtr",
                                "OrderedPointerCompare", "PointerSubtract"}) {
            const auto tok = user_img.resolve_i32("OrdinalCases.Negative", neg, "i32(i32)");
            rejects([&] { (void)prepare::plan_managed(table, table.entry({0, tok})); }, Error::Unsupported);
        }
    };

    run_one(rel_dll, "REL");
    run_one(dbg_dll, "DBG");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2) {
            run_corelib_matrix(argv[1]);
            std::puts("Pinned string analysis OK");
            return 0;
        }
        if (argc == 5 && std::string_view(argv[1]) == "--user") {
            run_user_suite(argv[2], argv[3], argv[4]);
            std::puts("Pinned string user suite OK");
            return 0;
        }
        if (argc == 5 && std::string_view(argv[1]) == "--eh") {
            run_eh_suite(argv[2], argv[3], argv[4]);
            std::puts("Pinned string EH suite OK");
            return 0;
        }
        if (argc == 5 && std::string_view(argv[1]) == "--composed") {
            run_composed_suite(argv[2], argv[3], argv[4]);
            std::puts("Pinned string composed suite OK");
            return 0;
        }
        if (argc == 5 && std::string_view(argv[1]) == "--trim") {
            run_trim_suite(argv[2], argv[3], argv[4]);
            std::puts("Pinned string trim suite OK");
            return 0;
        }
        if (argc == 5 && std::string_view(argv[1]) == "--ordinal") {
            run_ordinal_suite(argv[2], argv[3], argv[4]);
            std::puts("Pinned string ordinal suite OK");
            return 0;
        }
        std::fprintf(stderr, "usage: kernel_pinned_string <CoreLib.dll> | --user|--eh|--composed|--trim|--ordinal <fx> <Rel.dll> <Dbg.dll>\n");
        return 2;
    } catch (const Failure& f) {
        std::fprintf(stderr, "Failure err=%d '%s' img=%u tok=0x%08x IL_%04x\n",
                     static_cast<int>(f.code), f.reason, f.image_index, f.token, f.il_offset);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Exception: %s\n", e.what());
    }
    return 1;
}
