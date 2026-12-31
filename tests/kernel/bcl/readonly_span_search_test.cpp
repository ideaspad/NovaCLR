#include "aot/mixed_manifest.h"
#include "bcl/net10/readonly_bytes.h"
#include "bcl/net10/service_catalog.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "prepare/obligations.h"
#include "runtime/call_driver.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using Id = std::uint32_t;
using ir::Kind;

void check(bool ok, const char* msg) {
    if (!ok) {
        throw std::runtime_error(msg);
    }
}

template<class Action>
void rejects(Action action, Error expected = Error::Unsupported,
             const char* msg = "expected failure did not occur") {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw std::runtime_error(std::string(msg) + ": unexpected error (" + failure.reason + ")");
    }
    throw std::runtime_error(msg);
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::uint8_t> data(std::istreambuf_iterator<char>{file}, {});
    check(!data.empty() && data.size() <= UINT32_MAX, "invalid input DLL");
    return data;
}

Bytes view(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Id>(data.size())};
}

void check_obligations(const types::InstantiationTable& table, const prepare::CallPlan& plan) {
    Id work = 1u << 24;
    prepare::validate_obligations(table, plan, work);
    std::vector<readonly_bytes::CheckedEntry> ro_methods;
    ro_methods.reserve(plan.methods.size());
    for (const auto& method : plan.methods) {
        readonly_bytes::verify(table, method.id, method.checked);
        ro_methods.push_back({method.id, &method.checked});
        for (const auto& site : method.checked.sites) {
            if (site.binding.service) {
                validate_restricted_site(table, method.id, site);
            }
        }
        const auto encoded = interp::encode(method.checked);
        interp::verify_encoding(method.checked, encoded);
    }
    readonly_bytes::verify_plan(
        table, ro_methods,
        [&](Id caller, Id il_offset, Id slot, Id receiver, Id) -> Id {
            const auto d = plan.dispatch.select(caller, il_offset, slot, receiver);
            return d.receiver == types::ReceiverAction::BorrowValue ? d.method : 0u;
        },
        &work);
    const auto proof = aot::describe_mixed(plan, table, aot::win_x64);
    check(!proof.words.empty(), "describe_mixed produced empty proof");
}

void test_callee_proof_matrix(types::InstantiationTable& table) {
    const auto core = table.scope().core_library().value();

    struct ElemArg {
        Id idx;
        std::uint8_t elem;
    };
    auto run_proof = [&](Id token, const std::vector<std::uint8_t>& targs,
                         std::uint64_t mask, const std::vector<ElemArg>& elems,
                         Id budget = 1u << 16, Id* remaining = nullptr) -> bool {
        std::array<std::uint8_t, 64> tracked_elems{};
        for (const auto& e : elems) {
            tracked_elems[e.idx] = e.elem;
        }
        std::vector<readonly_bytes::detail::ReadonlyCalleeKey> active;
        std::vector<readonly_bytes::detail::ReadonlyCalleeKey> proven;
        return readonly_bytes::detail::prove_callee_readonly(
            table, core, token, false,
            targs.empty() ? nullptr : targs.data(), targs.size(),
            mask, tracked_elems, active, proven, 0u, budget, remaining);
    };

    // Positive: non-generic transitive read-only helper (SpanHelpers::SequenceEqual byte& -> LoadUShort/UInt/NUInt).
    check(run_proof(0x06001e9eu, {}, 0x3ull, {{0u, 0x05u}, {1u, 0x05u}}),
          "SpanHelpers::SequenceEqual(ref byte, ref byte, nuint) must prove read-only");

    // Positive: generic CoreLib SpanHelpers loops across 4B int, 8B long, and non-bitwise double.
    const std::uint8_t prim_elems[] = {0x05u, 0x03u, 0x08u, 0x0au, 0x0du};
    for (const auto el : prim_elems) {
        // Single tracked ByRef parameter (arg 0)
        for (const auto tok : {0x06001ec0u, 0x06001ec1u, 0x06001ec5u, 0x06001ec6u,
                               0x06001ecau, 0x06001ecbu, 0x06001eccu, 0x06001ecdu,
                               0x06001ebfu, 0x06001ec4u, 0x06001f00u, 0x06001f01u,
                               0x06001f06u, 0x06001f07u, 0x06001f0bu, 0x06001f0cu,
                               0x06001ed6u, 0x06001edfu}) {
            check(run_proof(tok, {el}, 0x1ull, {{0u, el}}),
                  "read-only single-ref SpanHelpers callee must prove read-only");
        }
        // Dual tracked ByRef parameters: (0, 2) for span+values & SequenceCompareTo; (0, 1) for SequenceEqual.
        for (const auto tok : {0x06001ec2u, 0x06001ec7u, 0x06001ebdu, 0x06001ec3u, 0x06001ed1u}) {
            check(run_proof(tok, {el}, 0x5ull, {{0u, el}, {2u, el}}),
                  "read-only dual-ref (0,2) SpanHelpers callee must prove read-only");
        }
        check(run_proof(0x06001ed0u, {el}, 0x3ull, {{0u, el}, {1u, el}}),
              "read-only dual-ref (0,1) SpanHelpers::SequenceEqual must prove read-only");
    }

    // Negative: mutating CoreLib static helpers MUST reject!
    check(!run_proof(0x06001ebcu, {0x08u}, 0x1ull, {{0u, 0x08u}}),
          "SpanHelpers::Fill<int> mutates ref and must reject");
    check(!run_proof(0x06001ebau, {0x08u}, 0x1ull, {{0u, 0x08u}}),
          "SpanHelpers::Reverse<int> mutates ref and must reject");
    check(!run_proof(0x06001eacu, {}, 0x1ull, {{0u, 0x05u}}),
          "SpanHelpers::ClearWithoutReferences mutates ref and must reject");
    check(!run_proof(0x06003df5u, {}, 0x1ull, {{0u, 0x08u}}),
          "Interlocked::Increment(ref int) mutates ref transitively and must reject");

    // Negative: element-type mismatch on tracked ref (passing int& into byte& SequenceEqual) MUST reject!
    check(!run_proof(0x06001e9eu, {}, 0x3ull, {{0u, 0x08u}, {1u, 0x08u}}),
          "type-mismatched tracked ref must reject");

    // Negative: non-primitive generic argument (elem = 0) MUST reject!
    check(!run_proof(0x06001ec2u, {0u}, 0x5ull, {{0u, 0u}, {2u, 0u}}),
          "non-primitive generic arg must reject");

    // Negative: budget exhaustion MUST throw Error::LimitExceeded!
    rejects([&] {
        (void)run_proof(0x06001ecau, {0x08u}, 0x1ull, {{0u, 0x08u}}, 2u);
    }, Error::LimitExceeded, "exhausted prove_callee_readonly budget must throw LimitExceeded");
}

void test_corelib_plans_and_tamper(types::InstantiationTable& table) {
    const auto core = table.scope().core_library().value();
    const auto anchor = table.entry({core, 0x06000a25u});
    const auto me_owner = table.bind_type_token(
        anchor, table.scope().find_type(core, "System", "MemoryExtensions").token);

    const auto t_u1 = table.primitive(0x05u);
    const auto t_char = table.primitive(0x03u);
    const auto t_i4 = table.primitive(0x08u);
    const auto t_u4 = table.primitive(0x09u);
    const auto t_i8 = table.primitive(0x0au);
    const auto t_u8 = table.primitive(0x0bu);
    const auto t_f64 = table.primitive(0x0du);
    const auto t_str = table.primitive(0x0eu);
    const auto t_obj = table.primitive(0x1cu);
    const auto t_guid = table.bind_type_token(
        anchor, table.scope().find_type(core, "System", "Guid").token);

    // 1. All 12 former "Missing immediate readonly byte projection" tokens +
    //    4 *Any[Except]InRange tokens + EndsWith (060019CF) + SequenceCompareTo (060019C9, 060019A5) +
    //    SequenceEqual (060019A4) + StartsWith (060019CC) across 4B, 8B, and non-bitwise double.
    const Id all_targets[] = {
        0x06001984u, 0x06001986u, 0x06001993u, 0x06001995u,
        0x060019a8u, 0x060019acu, 0x060019b3u, 0x060019b5u,
        0x060019b7u, 0x060019bfu, 0x060019c1u, 0x060019c3u,
        0x0600199cu, 0x0600199eu, 0x060019a0u, 0x060019a2u,
        0x060019cfu, 0x060019c9u, 0x060019a5u, 0x060019a4u, 0x060019ccu
    };
    const Id core_types[] = {t_i4, t_i8, t_f64};
    for (const auto tok : all_targets) {
        for (const auto pt : core_types) {
            const auto mid = table.instantiate_method(me_owner, tok, {pt});
            const auto plan = prepare::plan_managed(table, mid);
            check_obligations(table, plan);
        }
    }
    const Id extra_targets[] = {
        0x06001984u, 0x060019a8u, 0x060019b7u, 0x060019c3u,
        0x0600199cu, 0x060019cfu, 0x060019c9u
    };
    const Id extra_types[] = {t_u1, t_char, t_u4, t_u8};
    for (const auto tok : extra_targets) {
        for (const auto pt : extra_types) {
            const auto mid = table.instantiate_method(me_owner, tok, {pt});
            const auto plan = prepare::plan_managed(table, mid);
            check_obligations(table, plan);
        }
    }

    // 2. Progression checks: Count (06001A0F/1A10), SequenceEqual w/ comparer (060019C8),
    //    IndexOf w/ comparer (060019A7) MUST clear readonly_bytes::verify on the caller token.
    //    (Pre-W12-3 Count stops at Unsafe::IsAddressLessThan -> 060039E8; post-W12-3 Count succeeds.)
    for (const auto tok : {0x06001a0fu, 0x06001a10u, 0x060019c8u, 0x060019a7u}) {
        const auto mid = table.instantiate_method(me_owner, tok, {t_i4});
        try {
            const auto plan = prepare::plan_managed(table, mid);
            check_obligations(table, plan);
        } catch (const Failure& failure) {
            check(failure.token != tok,
                  "caller regressed into readonly_bytes::verify failure on caller token");
        }
    }

    // 3. Non-primitive element types (string, Guid satisfy IEquatable/IComparable) MUST remain rejected!
    for (const auto tok : {0x06001984u, 0x060019b7u, 0x0600199cu, 0x060019cfu, 0x060019c9u}) {
        for (const auto bad_t : {t_str, t_guid}) {
            const std::string label = "non-primitive tok=" + std::to_string(tok) +
                                      " elem=" + std::to_string(bad_t);
            rejects([&] {
                const auto mid = table.instantiate_method(me_owner, tok, {bad_t});
                const auto plan = prepare::plan_managed(table, mid);
                check_obligations(table, plan);
            }, Error::Unsupported, label.c_str());
        }
        (void)t_obj;
    }

    // 4. Publication-time tamper matrix on newly unlocked 4B int & transitive byte paths.
    auto tamper_helper_method = [&](Id me_tok, Id elem_t, Id expected_callee_tok) {
        const auto mid = table.instantiate_method(me_owner, me_tok, {elem_t});
        const auto plan = prepare::plan_managed(table, mid);
        check_obligations(table, plan);
        const prepare::PlannedMethod* root = nullptr;
        for (const auto& m : plan.methods) {
            if (m.id == mid) {
                root = &m;
                break;
            }
        }
        check(root != nullptr, "missing root method for tamper test");
        Id helper_site_idx = UINT32_MAX;
        Id getref_site_idx = UINT32_MAX;
        for (Id s = 0; s < root->checked.sites.size(); ++s) {
            const auto& site = root->checked.sites[s];
            if (site.op == ir::ManagedOp::Call && !site.binding.service && site.binding.symbol) {
                const auto ctok = table.method(site.binding.symbol).definition.token;
                if (ctok == expected_callee_tok && helper_site_idx == UINT32_MAX) {
                    helper_site_idx = s;
                }
                if (ctok == 0x06007bafu && getref_site_idx == UINT32_MAX) {
                    getref_site_idx = s;
                }
            }
        }
        check(helper_site_idx != UINT32_MAX && getref_site_idx != UINT32_MAX,
              "expected GetReference and SpanHelpers helper sites");

        // Tamper A: shifted il_offset on helper site (and matching instruction) -> REJECT!
        {
            auto bad = root->checked;
            const Id old_off = bad.sites[helper_site_idx].il_offset;
            bad.sites[helper_site_idx].il_offset = old_off + 1u;
            for (auto& ins : bad.instructions) {
                if (ins.op == ir::Op::Managed && ins.y == helper_site_idx) {
                    ins.il_offset = old_off + 1u;
                }
            }
            rejects([&] { readonly_bytes::verify(table, mid, bad); }, Error::Unsupported, "Tamper A");
        }

        // Tamper B: dropped roots on tracked ByRef -> REJECT!
        {
            auto bad = root->checked;
            bad.sites[helper_site_idx].roots.clear();
            rejects([&] { readonly_bytes::verify(table, mid, bad); }, Error::Unsupported, "Tamper B");
        }

        // Tamper C: corrupted root type on tracked ByRef -> REJECT!
        {
            auto bad = root->checked;
            bool mutated_root = false;
            const Id tracked_slot = bad.sites[helper_site_idx].source;
            for (auto& r : bad.sites[helper_site_idx].roots) {
                if (r.slot == tracked_slot) {
                    r.value.type = (r.value.type == t_i8) ? t_i4 : t_i8;
                    mutated_root = true;
                    break;
                }
            }
            check(mutated_root, "expected tracked ByRef root entry");
            rejects([&] { readonly_bytes::verify(table, mid, bad); }, Error::Unsupported, "Tamper C");
        }

        // Tamper D: host_callback / writes_receiver / writes_last_argument / readonly_byref result -> REJECT!
        {
            auto bad = root->checked;
            bad.sites[helper_site_idx].binding.host_callback = true;
            rejects([&] { readonly_bytes::verify(table, mid, bad); }, Error::Unsupported, "Tamper D1");
        }
        {
            auto bad = root->checked;
            bad.sites[helper_site_idx].binding.writes_receiver = true;
            rejects([&] { readonly_bytes::verify(table, mid, bad); }, Error::Unsupported, "Tamper D2");
        }
        {
            auto bad = root->checked;
            bad.sites[helper_site_idx].binding.writes_last_argument = true;
            rejects([&] { readonly_bytes::verify(table, mid, bad); }, Error::Unsupported, "Tamper D3");
        }
        {
            auto bad = root->checked;
            bad.sites[helper_site_idx].binding.value.readonly_byref = true;
            bad.sites[helper_site_idx].result.readonly_byref = true;
            rejects([&] { readonly_bytes::verify(table, mid, bad); }, Error::Unsupported, "Tamper D4");
        }

        // Tamper E: substitute mutating CoreLib static method (Interlocked::Increment / SpanHelpers::Fill) -> REJECT!
        {
            const auto inc_sym = table.entry({core, 0x06003df5u});
            auto bad = root->checked;
            bad.sites[helper_site_idx].binding.symbol = inc_sym;
            bad.sites[helper_site_idx].binding.parameters = {{Kind::ByRef, t_i4}};
            bad.sites[helper_site_idx].count = 1u;
            bad.sites[helper_site_idx].binding.value = {Kind::I32, t_i4};
            bad.sites[helper_site_idx].result = {Kind::I32, t_i4};
            for (auto& ins : bad.instructions) {
                if (ins.op == ir::Op::Managed && ins.y == helper_site_idx) {
                    ins.z = 1u;
                }
            }
            rejects([&] { readonly_bytes::verify(table, mid, bad); }, Error::Unsupported, "Tamper E");
        }

        // Tamper F: indirect LoadFunction targeting GetReference -> REJECT!
        {
            auto bad = root->checked;
            bad.sites[getref_site_idx].op = ir::ManagedOp::LoadFunction;
            rejects([&] { readonly_bytes::verify(table, mid, bad); }, Error::Unsupported, "Tamper F");
        }

        // Tamper G: exhausted scan budget -> Error::LimitExceeded!
        {
            Id tiny = 1u;
            rejects([&] { readonly_bytes::verify(table, mid, root->checked, &tiny); },
                    Error::LimitExceeded, "Tamper G");
        }
    };

    tamper_helper_method(0x06001984u, t_i4, 0x06001ecau);   // IndexOfAnyExcept<int> (2-val)
    tamper_helper_method(0x060019b7u, t_u1, 0x06001ec2u);   // IndexOfAny<byte> (values-span)
    tamper_helper_method(0x0600199cu, t_i4, 0x06001f00u);   // IndexOfAnyInRange<int>
    tamper_helper_method(0x060019cfu, t_i4, 0x06001e9eu);   // EndsWith<int> -> non-generic SequenceEqual

    // 5. Slot-type confusion tamper on verify_readonly_ref:
    //    GetReference<int> -> diamond CFG where one arm casts int& -> byte& -> join must REJECT!
    {
        const auto mid = table.instantiate_method(me_owner, 0x06001984u, {t_i4});
        const auto plan = prepare::plan_managed(table, mid);
        const prepare::PlannedMethod* root = nullptr;
        for (const auto& m : plan.methods) {
            if (m.id == mid) {
                root = &m;
                break;
            }
        }
        check(root != nullptr, "missing 06001984<int> root");
        ir::ManagedSite s_get{};
        bool found = false;
        for (const auto& s : root->checked.sites) {
            if (s.op == ir::ManagedOp::Call && !s.binding.service && s.binding.symbol &&
                table.method(s.binding.symbol).definition.token == 0x06007bafu) {
                s_get = s;
                found = true;
                break;
            }
        }
        check(found, "missing GetReference<int> site in 06001984<int>");
        s_get.source = 3;
        s_get.destination = 3;
        ir::ManagedSite s_cast{};
        s_cast.op = ir::ManagedOp::AddressCast;
        s_cast.il_offset = s_get.il_offset + 5u;
        s_cast.source = 3;
        s_cast.destination = 3;
        s_cast.count = 1;
        s_cast.result = {Kind::ByRef, t_u1, true};
        ir::ManagedSite s_ld{};
        s_ld.op = ir::ManagedOp::LoadIndirect;
        s_ld.il_offset = s_get.il_offset + 10u;
        s_ld.source = 3;
        s_ld.destination = 3;
        s_ld.count = 1;
        s_ld.result = {Kind::I32, t_i4};

        ir::CheckedMethod diamond{};
        diamond.argument_count = 3;
        diamond.slot_count = 5;
        diamond.returns_value = true;
        diamond.sites = {s_get, s_cast, s_ld};
        diamond.instructions = {
            {ir::Op::Managed, 3, 0, 1, s_get.il_offset},          // pc 0: block 0 (int&)
            {ir::Op::Brtrue, 1, 0, 4, s_get.il_offset + 1u},      // pc 1 -> block 2 (int&)
            {ir::Op::Managed, 3, 1, 1, s_cast.il_offset},         // pc 2: block 1 (cast -> byte&)
            {ir::Op::Br, 0, 0, 4, s_cast.il_offset + 1u},         // pc 3 -> block 2 (byte&)
            {ir::Op::Managed, 3, 2, 1, s_ld.il_offset},           // pc 4: block 2 (join int& vs byte&!)
            {ir::Op::Ret, 3, 0, 0, s_ld.il_offset + 1u},          // pc 5
        };
        diamond.blocks = {{0, 2, 0}, {2, 2, 1}, {4, 2, 2}};
        rejects([&] { readonly_bytes::verify(table, mid, diamond); },
                Error::Unsupported, "conflicting ByRef slot types at CFG join must reject");

        // Tamper: tracked ByRef stored via StoreIndirect -> MUST REJECT!
        ir::CheckedMethod write_cm{};
        write_cm.argument_count = 3;
        write_cm.slot_count = 5;
        write_cm.returns_value = false;
        ir::ManagedSite s_st{};
        s_st.op = ir::ManagedOp::StoreIndirect;
        s_st.il_offset = s_get.il_offset + 5u;
        s_st.source = 3;
        s_st.destination = 0;
        s_st.count = 2;
        write_cm.sites = {s_get, s_st};
        write_cm.instructions = {
            {ir::Op::Managed, 3, 0, 1, s_get.il_offset},
            {ir::Op::Managed, 3, 1, 2, s_st.il_offset},
            {ir::Op::RetVoid, 0, 0, 0, s_st.il_offset + 1u},
        };
        write_cm.blocks = {{0, 3, 0}};
        rejects([&] { readonly_bytes::verify(table, mid, write_cm); },
                Error::Unsupported, "StoreIndirect on tracked ByRef must reject");
    }
}

void test_w12_2b_remediation(types::InstantiationTable& table) {
    const auto core = table.scope().core_library().value();
    const auto& scope = table.scope();
    const auto& core_img = scope.image(core);
    const auto anchor = table.entry({core, 0x06000a25u});
    const auto me_owner = table.bind_type_token(
        anchor, scope.find_type(core, "System", "MemoryExtensions").token);

    const auto t_u1 = table.primitive(0x05u);
    const auto t_i4 = table.primitive(0x08u);
    const auto t_f64 = table.primitive(0x0du);

    auto verify_plan_with_dispatch = [&](const prepare::CallPlan& plan) {
        std::vector<readonly_bytes::CheckedEntry> ro;
        ro.reserve(plan.methods.size());
        for (const auto& m : plan.methods) {
            ro.push_back({m.id, &m.checked});
        }
        readonly_bytes::verify_plan(
            table, ro,
            [&](Id caller, Id il_offset, Id slot, Id receiver, Id) -> Id {
                const auto d = plan.dispatch.select(caller, il_offset, slot, receiver);
                return d.receiver == types::ReceiverAction::BorrowValue ? d.method : 0u;
            });
    };

    auto make_store_arg0_body = [](Id arg_count, Id val_type, bool returns_i32) {
        ir::CheckedMethod bad{};
        bad.argument_count = arg_count;
        bad.local_count = 0;
        bad.slot_count = arg_count + 3u;
        bad.returns_value = returns_i32;
        const Id s_addr = arg_count;
        const Id s_val = arg_count + 1u;
        ir::ManagedSite cp{};
        cp.op = ir::ManagedOp::Copy;
        cp.il_offset = 0u;
        cp.source = 0u;
        cp.count = 1u;
        cp.destination = s_addr;
        cp.result = {Kind::ByRef, val_type};
        ir::ManagedSite st{};
        st.op = ir::ManagedOp::StoreIndirect;
        st.il_offset = 2u;
        st.source = s_addr;
        st.count = 2u;
        st.destination = 0u;
        st.binding.value = {Kind::I32, val_type};
        bad.sites = {cp, st};
        bad.instructions = {
            {ir::Op::Managed, 0u, 0u, 1u, 0u},
            {ir::Op::ConstI32, s_val, 0x77u, 0u, 1u},
            {ir::Op::Managed, s_addr, 1u, 2u, 2u},
            {ir::Op::ConstI32, s_val, 0u, 0u, 3u},
            {returns_i32 ? ir::Op::Ret : ir::Op::RetVoid, returns_i32 ? s_val : 0u, 0u, 0u, 4u},
        };
        bad.blocks = {{0u, 5u, 0u}};
        return bad;
    };

    // DEFECT-W12-1-1A: Direct callee CheckedMethod body mutation (SpanHelpers::IndexOfAnyExcept<int>).
    {
        const auto mid = table.instantiate_method(me_owner, 0x06001984u, {t_i4});
        auto plan = prepare::plan_managed(table, mid);
        check_obligations(table, plan);
        bool mutated = false;
        for (auto& m : plan.methods) {
            if (m.definition.token == 0x06001ecau) {
                m.checked = make_store_arg0_body(m.checked.argument_count, t_i4, true);
                mutated = true;
                break;
            }
        }
        check(mutated, "expected 06001eca<int> callee in plan");
        vm::StaticState statics;
        rejects([&] { verify_plan_with_dispatch(plan); }, Error::Unsupported, "W12-1-1A verify_plan");
        rejects([&] { (void)runtime::compile_calls(plan, statics); }, Error::Unsupported, "W12-1-1A compile_calls");
        rejects([&] { (void)aot::describe_mixed(plan, table, aot::win_x64); },
                Error::Unsupported, "W12-1-1A describe_mixed");

        // Missing callee body from plan MUST also reject at verify_plan!
        std::vector<readonly_bytes::CheckedEntry> pruned;
        for (const auto& m : plan.methods) {
            if (m.definition.token != 0x06001ecau) {
                pruned.push_back({m.id, &m.checked});
            }
        }
        rejects([&] { readonly_bytes::verify_plan(table, pruned); },
                Error::Unsupported, "W12-1-1A missing callee body");
    }

    // DEFECT-W12-1-1B: Transitive callee body mutation (SpanHelpers::LoadUInt 0x06001ea2 inside EndsWith<int>).
    {
        const auto mid = table.instantiate_method(me_owner, 0x060019cfu, {t_i4});
        auto plan = prepare::plan_managed(table, mid);
        check_obligations(table, plan);
        bool mutated = false;
        for (auto& m : plan.methods) {
            if (m.definition.token == 0x06001ea2u) {
                m.checked = make_store_arg0_body(m.checked.argument_count, t_u1, true);
                mutated = true;
                break;
            }
        }
        check(mutated, "expected transitive callee 06001ea2 (LoadUInt) in EndsWith<int> plan");
        vm::StaticState statics;
        rejects([&] { verify_plan_with_dispatch(plan); }, Error::Unsupported, "W12-1-1B verify_plan");
        rejects([&] { (void)runtime::compile_calls(plan, statics); }, Error::Unsupported, "W12-1-1B compile_calls");
        rejects([&] { (void)aot::describe_mixed(plan, table, aot::win_x64); },
                Error::Unsupported, "W12-1-1B describe_mixed");
    }

    // DEFECT-W12-1-1C: Constrained virtual primitive target body mutation & dispatch tamper
    // (Double::CompareTo(double) inside SequenceCompareTo<double>, where `this` IS Unsafe.Add(ref first, i)!).
    {
        const auto mid = table.instantiate_method(me_owner, 0x060019c9u, {t_f64});
        auto plan = prepare::plan_managed(table, mid);
        check_obligations(table, plan);
        bool mutated = false;
        for (auto& m : plan.methods) {
            const auto info = core_img.method(m.definition.token);
            const auto& mi = table.method(m.id);
            if (m.owner == t_f64 && info.name == "CompareTo" && mi.parameters.size() == 1u &&
                mi.parameters[0] == t_f64) {
                m.checked = make_store_arg0_body(2u, t_f64, true);
                mutated = true;
                break;
            }
        }
        check(mutated, "expected Double::CompareTo(double) constrained target in SequenceCompareTo<double> plan");
        vm::StaticState statics;
        rejects([&] { verify_plan_with_dispatch(plan); }, Error::Unsupported, "W12-1-1C verify_plan");
        rejects([&] { (void)runtime::compile_calls(plan, statics); }, Error::Unsupported, "W12-1-1C compile_calls");
        rejects([&] { (void)aot::describe_mixed(plan, table, aot::win_x64); },
                Error::Unsupported, "W12-1-1C describe_mixed");

        // Forged dispatch target for constrained virtual call MUST also reject at verify_plan!
        const auto clean_plan = prepare::plan_managed(table, mid);
        std::vector<readonly_bytes::CheckedEntry> ro;
        for (const auto& m : clean_plan.methods) ro.push_back({m.id, &m.checked});
        rejects([&] {
            readonly_bytes::verify_plan(
                table, ro,
                [&](Id, Id, Id, Id, Id) -> Id { return mid; });
        }, Error::Unsupported, "W12-1-1C forged constrained dispatch target");
    }

    // DEFECT-W12-1-1D: Runtime defense-in-depth — ReadOnlySpan<int>::.ctor(int[]) narrows _reference
    // to read-only on return, while Span<int>::.ctor(int[]) stays writable!
    {
        auto find_array_ctor = [&](Id span_type_id) -> Id {
            const auto def = table.type(span_type_id).definition;
            const auto& tables = core_img.tables();
            const Id rid = def.token & 0x00ffffffu;
            const Id begin = tables.column(def.token, 5);
            const Id end = rid < tables.rows(2) ? tables.column(def.token + 1u, 5) : tables.rows(6) + 1u;
            for (Id r = begin; r < end; ++r) {
                const Id tok = 0x06000000u | r;
                const auto info = core_img.method(tok);
                if (info.name != ".ctor" || (info.flags & 0x10u)) continue;
                const auto sig = metadata::parse_signature(info.signature, metadata::SignatureKind::MethodDef);
                if (sig.parameters.size() == 1u && sig.parameters[0].element == 0x1du) {
                    return table.declared_method(span_type_id, tok);
                }
            }
            return 0u;
        };
        auto find_ref_field = [&](Id span_type_id) -> Id {
            for (const auto fid : table.instance_fields(span_type_id)) {
                if (table.type(table.field(fid).value).element == 0x10u) {
                    return fid;
                }
            }
            return 0u;
        };

        Id i32_entry = 0u;
        {
            const auto& tables = core_img.tables();
            for (Id r = 1; r <= tables.rows(6); ++r) {
                const Id tok = 0x06000000u | r;
                const auto info = core_img.method(tok);
                if (!(info.flags & 0x10u) || (info.flags & 0x400u) || info.name == ".cctor") continue;
                const auto sig = metadata::parse_signature(info.signature, metadata::SignatureKind::MethodDef);
                if (!(sig.calling_convention & 0x20u) && (sig.calling_convention & 0x0fu) != 5u &&
                    sig.generic_count == 0u && sig.parameters.empty() &&
                    sig.return_type.element == 0x08u && sig.return_type.modifiers.empty()) {
                    bool generic_owner = false;
                    for (Id g = 1; g <= tables.rows(42); ++g) {
                        const Id row = 0x2a000000u | g;
                        const Id owner_coded = tables.column(row, 2);
                        if ((owner_coded & 1u) == 0u && (owner_coded >> 1) == (info.owner & 0x00ffffffu)) {
                            generic_owner = true;
                            break;
                        }
                    }
                    if (!generic_owner) {
                        const Id cand = table.entry({core, tok});
                        if (table.initializer(table.method(cand).owner) == 0u) {
                            i32_entry = cand;
                            break;
                        }
                    }
                }
            }
            check(i32_entry != 0u, "failed to find cctor-free static i32() method in CoreLib");
        }

        auto test_span_ctor_write = [&](Id span_type_id, bool expect_read_only_reject) {
            const Id ctor_id = find_array_ctor(span_type_id);
            const Id ref_field = find_ref_field(span_type_id);
            check(ctor_id != 0u && ref_field != 0u, "failed to locate span array .ctor / _reference");
            const auto t_arr = table.szarray(t_i4);
            auto plan = prepare::plan_managed(table, ctor_id);

            // Build a synthetic caller using i32_entry's MethodId that constructs span from new int[4],
            // loads _reference, writes 0x55 through it, and reads back element 0.
            // Slots: 0 = unused, 1 = array / NewObject receiver, 2 = spare for NewObject arg shift,
            //        3 = byref _reference, 4 = const 0x55.
            ir::CheckedMethod caller{};
            caller.argument_count = 0;
            caller.local_count = 0;
            caller.slot_count = 6;
            caller.returns_value = true;

            ir::ManagedSite s_arr{};
            s_arr.op = ir::ManagedOp::NewArray;
            s_arr.il_offset = 1u;
            s_arr.source = 1u;
            s_arr.count = 1u;
            s_arr.destination = 1u;
            s_arr.binding.owner = {Kind::Ref, t_arr};
            s_arr.binding.value = {Kind::I32, t_i4};
            s_arr.result = {Kind::Ref, t_arr};

            ir::ManagedSite s_new{};
            s_new.op = ir::ManagedOp::NewObject;
            s_new.il_offset = 4u;
            s_new.source = 1u;
            s_new.count = 1u;
            s_new.destination = 1u;
            s_new.binding.symbol = ctor_id;
            s_new.binding.constructor = true;
            s_new.binding.owner = {Kind::Value, span_type_id};
            s_new.binding.parameters = {{Kind::Ref, t_arr}};
            s_new.binding.value = {Kind::Value, span_type_id};
            s_new.result = {Kind::Value, span_type_id};
            s_new.roots = {{1u, {Kind::Ref, t_arr}}};

            ir::ManagedSite s_ldfld{};
            s_ldfld.op = ir::ManagedOp::LoadField;
            s_ldfld.il_offset = 8u;
            s_ldfld.source = 1u;
            s_ldfld.count = 1u;
            s_ldfld.destination = 1u;
            s_ldfld.binding.symbol = ref_field;
            s_ldfld.binding.owner = {Kind::Value, span_type_id};
            s_ldfld.binding.value = {Kind::ByRef, t_i4};
            s_ldfld.result = {Kind::ByRef, t_i4};
            s_ldfld.roots = {{1u, {Kind::Value, span_type_id}}};

            ir::ManagedSite s_stind{};
            s_stind.op = ir::ManagedOp::StoreIndirect;
            s_stind.il_offset = 12u;
            s_stind.source = 1u;
            s_stind.count = 2u;
            s_stind.destination = 0u;
            s_stind.binding.value = {Kind::I32, t_i4};
            s_stind.roots = {{1u, {Kind::ByRef, t_i4}}};

            ir::ManagedSite s_ldind{};
            s_ldind.op = ir::ManagedOp::LoadIndirect;
            s_ldind.il_offset = 16u;
            s_ldind.source = 1u;
            s_ldind.count = 1u;
            s_ldind.destination = 1u;
            s_ldind.binding.value = {Kind::I32, t_i4};
            s_ldind.result = {Kind::I32, t_i4};
            s_ldind.roots = {{1u, {Kind::ByRef, t_i4}}};

            caller.sites = {s_arr, s_new, s_ldfld, s_stind, s_ldind};
            caller.instructions = {
                {ir::Op::ConstI32, 1u, 4u, 0u, 0u},
                {ir::Op::Managed, 1u, 0u, 1u, 1u},
                {ir::Op::Managed, 1u, 1u, 1u, 4u},
                {ir::Op::Managed, 1u, 2u, 1u, 8u},
                {ir::Op::ConstI32, 2u, 0x55u, 0u, 10u},
                {ir::Op::Managed, 1u, 3u, 2u, 12u},
                {ir::Op::Managed, 1u, 4u, 1u, 16u},
                {ir::Op::Ret, 1u, 0u, 0u, 20u},
            };
            caller.blocks = {{0u, 8u, 0u}};

            const auto& entry_m = table.method(i32_entry);
            bool has_owner = false;
            for (const auto& ty : plan.types) {
                if (ty.id == entry_m.owner) has_owner = true;
            }
            if (!has_owner) {
                const Id mod = table.module_type(core);
                const bool bfi = (core_img.tables().column(
                    table.type(entry_m.owner).definition.token, 0) & 0x100000u) != 0u;
                plan.types.push_back({entry_m.owner, mod, 0u, bfi, false});
            }
            plan.entry = i32_entry;
            plan.methods.push_back({i32_entry, entry_m.owner, entry_m.definition, caller, 0u});

            types::LayoutTable layouts(table);
            vm::ManagedHeap heap(table, layouts);
            vm::StaticState statics;
            runtime::ManagedServices services{table, layouts, heap, false};
            const auto program = runtime::compile_calls(plan, statics);
            interp::Execution exec{1000000};
            runtime::CallStatus status{};
            if (expect_read_only_reject) {
                rejects([&] {
                    (void)runtime::invoke_calls(program, statics, nullptr, 0, exec, {}, &status, &services);
                }, Error::Unsupported, "ReadOnlySpan<int>::.ctor(int[]) must narrow _reference read-only");
            } else {
                const auto val = runtime::invoke_calls(program, statics, nullptr, 0, exec, {}, &status, &services);
                check(!status.faulted && val == 0x55, "Span<int>::.ctor(int[]) must remain writable");
            }
        };

        const auto idx_id = table.instantiate_method(me_owner, 0x06001984u, {t_i4});
        const Id ros_int = table.method(idx_id).parameters[0];
        const auto span_tok = scope.find_type(core, "System", "Span`1").token;
        const auto span_proto = table.bind_type_token(anchor, span_tok);
        const Id span_int = table.construct_unary(span_proto, t_i4);
        test_span_ctor_write(ros_int, true);
        test_span_ctor_write(span_int, false);
    }

    // Grab a real GetReference<int> site from MemoryExtensions::IndexOfAnyExcept<int> (06001984<int>)
    const auto mid_i4 = table.instantiate_method(me_owner, 0x06001984u, {t_i4});
    const auto base_plan_i4 = prepare::plan_managed(table, mid_i4);
    const prepare::PlannedMethod* root_i4 = nullptr;
    for (const auto& m : base_plan_i4.methods) {
        if (m.id == mid_i4) {
            root_i4 = &m;
            break;
        }
    }
    check(root_i4 != nullptr, "missing 06001984<int> root");
    ir::ManagedSite s_get_i4{};
    Id helper_site_i4 = UINT32_MAX;
    bool found_get_i4 = false;
    for (Id s = 0; s < root_i4->checked.sites.size(); ++s) {
        const auto& site = root_i4->checked.sites[s];
        if (site.op == ir::ManagedOp::Call && !site.binding.service && site.binding.symbol) {
            const Id ctok = table.method(site.binding.symbol).definition.token;
            if (ctok == 0x06007bafu && !found_get_i4) {
                s_get_i4 = site;
                found_get_i4 = true;
            }
            if (ctok == 0x06001ecau && helper_site_i4 == UINT32_MAX) {
                helper_site_i4 = s;
            }
        }
    }
    check(found_get_i4 && helper_site_i4 != UINT32_MAX, "missing GetReference / helper site in 06001984<int>");
    s_get_i4.source = 3u;
    s_get_i4.destination = 3u;

    // DEFECT-W12-1-2: Stack-slot taint erasure via non-dup Copy(3 -> 5) then StoreIndirect(3, 0x66)
    // AND via LoadIndirect(3 -> 5) then StoreIndirect(3, 0x66) MUST REJECT at verify, compile_calls, describe_mixed!
    {
        ir::ManagedSite s_cp{};
        s_cp.op = ir::ManagedOp::Copy;
        s_cp.il_offset = s_get_i4.il_offset + 5u;
        s_cp.source = 3u;
        s_cp.destination = 5u;
        s_cp.count = 1u;
        s_cp.result = {Kind::ByRef, t_i4};

        ir::ManagedSite s_st{};
        s_st.op = ir::ManagedOp::StoreIndirect;
        s_st.il_offset = s_get_i4.il_offset + 7u;
        s_st.source = 3u;
        s_st.destination = 0u;
        s_st.count = 2u;
        s_st.binding.value = {Kind::I32, t_i4};

        ir::CheckedMethod bad{};
        bad.argument_count = 3u;
        bad.local_count = 0u;
        bad.slot_count = 7u;
        bad.returns_value = true;
        bad.sites = {s_get_i4, s_cp, s_st};
        bad.instructions = {
            {ir::Op::Managed, 3u, 0u, 1u, s_get_i4.il_offset},
            {ir::Op::Managed, 3u, 1u, 1u, s_cp.il_offset},
            {ir::Op::ConstI32, 4u, 0x66u, 0u, s_get_i4.il_offset + 6u},
            {ir::Op::Managed, 3u, 2u, 2u, s_st.il_offset},
            {ir::Op::ConstI32, 4u, 0u, 0u, s_st.il_offset + 1u},
            {ir::Op::Ret, 4u, 0u, 0u, s_st.il_offset + 2u},
        };
        bad.blocks = {{0u, 6u, 0u}};
        rejects([&] { readonly_bytes::verify(table, mid_i4, bad); },
                Error::Unsupported, "W12-1-2 Copy(3->5) taint erasure verify");

        auto bad_plan = base_plan_i4;
        for (auto& m : bad_plan.methods) {
            if (m.id == mid_i4) m.checked = bad;
        }
        vm::StaticState statics;
        rejects([&] { (void)runtime::compile_calls(bad_plan, statics); },
                Error::Unsupported, "W12-1-2 compile_calls");
        rejects([&] { (void)aot::describe_mixed(bad_plan, table, aot::win_x64); },
                Error::Unsupported, "W12-1-2 describe_mixed");

        // Also LoadIndirect(3 -> 5) followed by StoreIndirect(3, 0x66) MUST REJECT!
        ir::ManagedSite s_ld{};
        s_ld.op = ir::ManagedOp::LoadIndirect;
        s_ld.il_offset = s_get_i4.il_offset + 5u;
        s_ld.source = 3u;
        s_ld.destination = 5u;
        s_ld.count = 1u;
        s_ld.result = {Kind::I32, t_i4};
        bad.sites[1] = s_ld;
        rejects([&] { readonly_bytes::verify(table, mid_i4, bad); },
                Error::Unsupported, "W12-1-2 LoadIndirect(3->5) taint erasure verify");
    }

    // DEFECT-W12-1-3: Op::StoreStatic checks ins.x (value slot), NOT ins.y (FieldId)!
    {
        ir::ManagedSite s_ld{};
        s_ld.op = ir::ManagedOp::LoadIndirect;
        s_ld.il_offset = s_get_i4.il_offset + 7u;
        s_ld.source = 3u;
        s_ld.destination = 4u;
        s_ld.count = 1u;
        s_ld.result = {Kind::I32, t_i4};

        // 3A: untainted value slot x=4, FieldId y=3 (same numeric ID as tainted slot 3!) -> MUST PASS!
        ir::CheckedMethod ok_stsfld{};
        ok_stsfld.argument_count = 3u;
        ok_stsfld.slot_count = 6u;
        ok_stsfld.returns_value = true;
        ok_stsfld.sites = {s_get_i4, s_ld};
        ok_stsfld.instructions = {
            {ir::Op::Managed, 3u, 0u, 1u, s_get_i4.il_offset},
            {ir::Op::ConstI32, 4u, 7u, 0u, s_get_i4.il_offset + 5u},
            {ir::Op::StoreStatic, 4u, 3u, 0u, s_get_i4.il_offset + 6u},
            {ir::Op::Managed, 3u, 1u, 1u, s_ld.il_offset},
            {ir::Op::Ret, 4u, 0u, 0u, s_ld.il_offset + 1u},
        };
        ok_stsfld.blocks = {{0u, 5u, 0u}};
        readonly_bytes::verify(table, mid_i4, ok_stsfld);

        // 3B: tainted value slot x=3, FieldId y=999 -> MUST REJECT!
        ir::CheckedMethod bad_stsfld = ok_stsfld;
        bad_stsfld.instructions[2] = {ir::Op::StoreStatic, 3u, 999u, 0u, s_get_i4.il_offset + 6u};
        rejects([&] { readonly_bytes::verify(table, mid_i4, bad_stsfld); },
                Error::Unsupported, "W12-1-3B StoreStatic with tainted ins.x must reject");
    }

    // DEFECT-W12-1-4: Unconsumed Service::ReadonlyBytes in span_search verify_readonly_ref path MUST REJECT!
    {
        const auto mid_u1 = table.instantiate_method(me_owner, 0x060019b7u, {t_u1});
        const auto plan_u1 = prepare::plan_managed(table, mid_u1);
        const prepare::PlannedMethod* root_u1 = nullptr;
        for (const auto& m : plan_u1.methods) {
            if (m.id == mid_u1) {
                root_u1 = &m;
                break;
            }
        }
        check(root_u1 != nullptr, "missing 060019b7<byte> root");
        ir::ManagedSite s_get_u1{};
        bool found = false;
        for (const auto& s : root_u1->checked.sites) {
            if (s.op == ir::ManagedOp::Call && !s.binding.service && s.binding.symbol &&
                table.method(s.binding.symbol).definition.token == 0x06007bafu) {
                s_get_u1 = s;
                found = true;
                break;
            }
        }
        check(found, "missing GetReference<byte> in 060019b7<byte>");
        s_get_u1.source = 3u;
        s_get_u1.destination = 3u;
        ir::ManagedSite s_ro{};
        s_ro.op = ir::ManagedOp::Call;
        s_ro.il_offset = s_get_u1.il_offset + 6u;
        s_ro.source = 4u;  // Untracked slot!
        s_ro.destination = 4u;
        s_ro.count = 1u;
        s_ro.binding.service = static_cast<Id>(Service::ReadonlyBytes);
        s_ro.binding.parameters = {{Kind::ByRef, t_u1}};
        s_ro.binding.value = {Kind::ByRef, t_u1};
        s_ro.result = {Kind::ByRef, t_u1};

        ir::CheckedMethod bad{};
        bad.argument_count = 2u;
        bad.slot_count = 6u;
        bad.returns_value = true;
        bad.sites = {s_get_u1, s_ro};
        bad.instructions = {
            {ir::Op::Managed, 3u, 0u, 1u, s_get_u1.il_offset},
            {ir::Op::Nop, 0u, 0u, 0u, s_get_u1.il_offset + 5u},
            {ir::Op::Managed, 4u, 1u, 1u, s_ro.il_offset},
            {ir::Op::ConstI32, 5u, 0u, 0u, s_ro.il_offset + 1u},
            {ir::Op::Ret, 5u, 0u, 0u, s_ro.il_offset + 2u},
        };
        bad.blocks = {{0u, 5u, 0u}};
        rejects([&] { readonly_bytes::verify(table, mid_u1, bad); },
                Error::Unsupported, "W12-1-4 unconsumed Service::ReadonlyBytes must reject");
    }

    // DEFECT-W12-1-5: Service enum mismatch with Unsafe::Subtract<int> / Unsafe::IsAddressLessThan<int> MUST REJECT!
    {
        const auto unsafe_owner = table.bind_type_token(
            anchor, scope.find_type(core, "System.Runtime.CompilerServices", "Unsafe").token);
        const auto sub_sym = table.instantiate_method(unsafe_owner, 0x06008385u, {t_i4});
        const auto lt_sym = table.instantiate_method(unsafe_owner, 0x06008372u, {t_i4});

        auto build_svc_case = [&](Id sym, Service svc, ir::ValueType res_vt,
                                  std::vector<ir::ValueType> params, bool second_tainted) {
            ir::ManagedSite s_op{};
            s_op.op = ir::ManagedOp::Call;
            s_op.il_offset = s_get_i4.il_offset + 6u;
            s_op.source = 3u;
            s_op.destination = 5u;
            s_op.count = 2u;
            s_op.binding.symbol = sym;
            s_op.binding.service = static_cast<Id>(svc);
            s_op.binding.parameters = std::move(params);
            s_op.binding.value = res_vt;
            s_op.result = res_vt;

            ir::CheckedMethod cm{};
            cm.argument_count = 3u;
            cm.slot_count = 7u;
            cm.returns_value = true;
            cm.sites = {s_get_i4, s_op};
            if (second_tainted) {
                ir::ManagedSite s_cp{};
                s_cp.op = ir::ManagedOp::Copy;
                s_cp.il_offset = s_get_i4.il_offset + 5u;
                s_cp.source = 3u;
                s_cp.destination = 4u;
                s_cp.count = 1u;
                s_cp.result = {Kind::ByRef, t_i4};
                cm.sites = {s_get_i4, s_cp, s_op};
                cm.instructions = {
                    {ir::Op::Managed, 3u, 0u, 1u, s_get_i4.il_offset},
                    {ir::Op::Managed, 3u, 1u, 1u, s_cp.il_offset},
                    {ir::Op::Managed, 3u, 2u, 2u, s_op.il_offset},
                    {ir::Op::ConstI32, 6u, 0u, 0u, s_op.il_offset + 1u},
                    {ir::Op::Ret, 6u, 0u, 0u, s_op.il_offset + 2u},
                };
                cm.blocks = {{0u, 5u, 0u}};
            } else {
                cm.instructions = {
                    {ir::Op::Managed, 3u, 0u, 1u, s_get_i4.il_offset},
                    {ir::Op::ConstI32, 4u, 1u, 0u, s_get_i4.il_offset + 5u},
                    {ir::Op::Managed, 3u, 1u, 2u, s_op.il_offset},
                    {ir::Op::ConstI32, 6u, 0u, 0u, s_op.il_offset + 1u},
                    {ir::Op::Ret, 6u, 0u, 0u, s_op.il_offset + 2u},
                };
                cm.blocks = {{0u, 5u, 0u}};
            }
            return cm;
        };

        const auto bad_sub = build_svc_case(
            sub_sym, Service::WriteUnaligned, {Kind::ByRef, t_i4},
            {{Kind::ByRef, t_i4}, {Kind::I32, t_i4}}, false);
        rejects([&] { readonly_bytes::verify(table, mid_i4, bad_sub); },
                Error::Unsupported, "W12-1-5 WriteUnaligned with Subtract symbol must reject");

        const auto ok_sub = build_svc_case(
            sub_sym, Service::SubtractByRefInt32, {Kind::ByRef, t_i4},
            {{Kind::ByRef, t_i4}, {Kind::I32, t_i4}}, false);
        readonly_bytes::verify(table, mid_i4, ok_sub);

        const auto bad_lt = build_svc_case(
            lt_sym, Service::WriteUnaligned, {Kind::I32, table.primitive(0x02u)},
            {{Kind::ByRef, t_i4}, {Kind::ByRef, t_i4}}, true);
        rejects([&] { readonly_bytes::verify(table, mid_i4, bad_lt); },
                Error::Unsupported, "W12-1-5 WriteUnaligned with IsAddressLessThan symbol must reject");

        const auto ok_lt = build_svc_case(
            lt_sym, Service::AddressLessThan, {Kind::I32, table.primitive(0x02u)},
            {{Kind::ByRef, t_i4}, {Kind::ByRef, t_i4}}, true);
        readonly_bytes::verify(table, mid_i4, ok_lt);
    }

    // DEFECT-W12-1-6: 6a (64-element ReadonlyCalleeKey) & 6c (forged binding value/param types).
    {
        static_assert(std::tuple_size<decltype(readonly_bytes::detail::ReadonlyCalleeKey::tracked_elems)>::value == 64u);
        readonly_bytes::detail::ReadonlyCalleeKey k1{};
        readonly_bytes::detail::ReadonlyCalleeKey k2{};
        k1.tracked_mask = (std::uint64_t{1} << 20);
        k2.tracked_mask = (std::uint64_t{1} << 20);
        k1.tracked_elems[20] = 0x05u;
        k2.tracked_elems[20] = 0x08u;
        check(!(k1 == k2), "W12-1-6a ReadonlyCalleeKey must distinguish tracked_elems >= 16");

        // 6c: forged return type on readonly_verified_helper MUST REJECT!
        {
            auto bad = root_i4->checked;
            bad.sites[helper_site_i4].binding.value.type = t_u1;
            bad.sites[helper_site_i4].result.type = t_u1;
            rejects([&] { readonly_bytes::verify(table, mid_i4, bad); },
                    Error::Unsupported, "W12-1-6c forged return type must reject");
        }
        // 6c: forged non-tracked parameter type on readonly_verified_helper MUST REJECT!
        {
            auto bad = root_i4->checked;
            check(bad.sites[helper_site_i4].binding.parameters.size() >= 2u, "expected >=2 params");
            bad.sites[helper_site_i4].binding.parameters[1].type = t_u1;
            rejects([&] { readonly_bytes::verify(table, mid_i4, bad); },
                    Error::Unsupported, "W12-1-6c forged param type must reject");
        }
    }

    // DEFECT-W12-1-7: Scalar IR write taint erasure (SlotMachine vs ManagedValues dual-bank bypass)
    // MUST REJECT across verify_readonly_ref (7A), verify_checked_callee_readonly (7B), callee
    // unverified-call escape (7C), scalar Op::Ret escape (7D), and diamond CFG (7E), while allowing
    // legitimate scalar reuse NOT preserved in site.roots (7F)!
    {
        // 7A: Caller 0x06001984<int>: GetReference<int> -> slot 3; ConstI32(3, 0); StoreIndirect(3, 0x66, roots={3})
        {
            ir::ManagedSite s_st{};
            s_st.op = ir::ManagedOp::StoreIndirect;
            s_st.il_offset = s_get_i4.il_offset + 7u;
            s_st.source = 3u;
            s_st.destination = 0u;
            s_st.count = 2u;
            s_st.binding.value = {Kind::I32, t_i4};
            s_st.roots = {{3u, {Kind::ByRef, t_i4}}};

            ir::CheckedMethod bad{};
            bad.argument_count = 3u;
            bad.local_count = 0u;
            bad.slot_count = 6u;
            bad.returns_value = true;
            bad.sites = {s_get_i4, s_st};
            bad.instructions = {
                {ir::Op::Managed, 3u, 0u, 1u, s_get_i4.il_offset},
                {ir::Op::ConstI32, 3u, 0u, 0u, s_get_i4.il_offset + 5u},
                {ir::Op::ConstI32, 4u, 0x66u, 0u, s_get_i4.il_offset + 6u},
                {ir::Op::Managed, 3u, 1u, 2u, s_st.il_offset},
                {ir::Op::ConstI32, 4u, 0u, 0u, s_st.il_offset + 1u},
                {ir::Op::Ret, 4u, 0u, 0u, s_st.il_offset + 2u},
            };
            bad.blocks = {{0u, 6u, 0u}};
            rejects([&] { readonly_bytes::verify(table, mid_i4, bad); },
                    Error::Unsupported, "W12-1-7A verify");

            auto bad_plan = base_plan_i4;
            for (auto& m : bad_plan.methods) {
                if (m.id == mid_i4) m.checked = bad;
            }
            vm::StaticState statics;
            rejects([&] { verify_plan_with_dispatch(bad_plan); }, Error::Unsupported, "W12-1-7A verify_plan");
            rejects([&] { (void)runtime::compile_calls(bad_plan, statics); },
                    Error::Unsupported, "W12-1-7A compile_calls");
            rejects([&] { (void)aot::describe_mixed(bad_plan, table, aot::win_x64); },
                    Error::Unsupported, "W12-1-7A describe_mixed");
        }

        // 7B: Callee 0x06001eca<int>: ConstI32(0, 0); ConstI32(1, 0x77); StoreIndirect(0, 0x77, roots={0})
        {
            auto bad_plan = base_plan_i4;
            bool mutated = false;
            for (auto& m : bad_plan.methods) {
                if (m.definition.token == 0x06001ecau) {
                    ir::CheckedMethod bad{};
                    bad.argument_count = m.checked.argument_count;
                    bad.local_count = 0u;
                    bad.slot_count = m.checked.argument_count + 2u;
                    bad.returns_value = true;
                    ir::ManagedSite st{};
                    st.op = ir::ManagedOp::StoreIndirect;
                    st.il_offset = 2u;
                    st.source = 0u;
                    st.count = 2u;
                    st.destination = 0u;
                    st.binding.value = {Kind::I32, t_i4};
                    st.roots = {{0u, {Kind::ByRef, t_i4}}};
                    bad.sites = {st};
                    bad.instructions = {
                        {ir::Op::ConstI32, 0u, 0u, 0u, 0u},
                        {ir::Op::ConstI32, 1u, 0x77u, 0u, 1u},
                        {ir::Op::Managed, 0u, 0u, 2u, 2u},
                        {ir::Op::ConstI32, 1u, 0u, 0u, 3u},
                        {ir::Op::Ret, 1u, 0u, 0u, 4u},
                    };
                    bad.blocks = {{0u, 5u, 0u}};
                    m.checked = bad;
                    mutated = true;
                    break;
                }
            }
            check(mutated, "expected 06001eca<int> in W12-1-7B");
            vm::StaticState statics;
            rejects([&] { verify_plan_with_dispatch(bad_plan); }, Error::Unsupported, "W12-1-7B verify_plan");
            rejects([&] { (void)runtime::compile_calls(bad_plan, statics); },
                    Error::Unsupported, "W12-1-7B compile_calls");
            rejects([&] { (void)aot::describe_mixed(bad_plan, table, aot::win_x64); },
                    Error::Unsupported, "W12-1-7B describe_mixed");
        }

        // 7C: Callee 0x06001eca<int>: ConstI32(0, 0) -> ManagedOp::Call unverified mutating helper
        // (Interlocked::Increment 0x06003df5, roots={0}) MUST REJECT at verify_plan, compile_calls, describe_mixed!
        {
            const auto inc_sym = table.entry({core, 0x06003df5u});
            auto bad_plan = base_plan_i4;
            bool mutated = false;
            for (auto& m : bad_plan.methods) {
                if (m.definition.token == 0x06001ecau) {
                    ir::CheckedMethod bad{};
                    bad.argument_count = m.checked.argument_count;
                    bad.local_count = 0u;
                    bad.slot_count = m.checked.argument_count + 2u;
                    bad.returns_value = true;
                    ir::ManagedSite call{};
                    call.op = ir::ManagedOp::Call;
                    call.il_offset = 1u;
                    call.source = 0u;
                    call.count = 1u;
                    call.destination = 0u;
                    call.binding.symbol = inc_sym;
                    call.binding.parameters = {{Kind::ByRef, t_i4}};
                    call.binding.value = {Kind::I32, t_i4};
                    call.result = {Kind::I32, t_i4};
                    call.roots = {{0u, {Kind::ByRef, t_i4}}};
                    bad.sites = {call};
                    bad.instructions = {
                        {ir::Op::ConstI32, 0u, 0u, 0u, 0u},
                        {ir::Op::Managed, 0u, 0u, 1u, 1u},
                        {ir::Op::Ret, 0u, 0u, 0u, 2u},
                    };
                    bad.blocks = {{0u, 3u, 0u}};
                    m.checked = bad;
                    mutated = true;
                    break;
                }
            }
            check(mutated, "expected 06001eca<int> in W12-1-7C");
            vm::StaticState statics;
            rejects([&] { verify_plan_with_dispatch(bad_plan); }, Error::Unsupported, "W12-1-7C verify_plan");
            rejects([&] { (void)runtime::compile_calls(bad_plan, statics); },
                    Error::Unsupported, "W12-1-7C compile_calls");
            rejects([&] { (void)aot::describe_mixed(bad_plan, table, aot::win_x64); },
                    Error::Unsupported, "W12-1-7C describe_mixed");
        }

        // 7D: ManagedOp::Return(tainted_slot) and scalar Op::Call(tainted_slot, 1) after
        // ConstI32(tainted_slot, 0) MUST REJECT (neither wipes stale cell.address before escape)!
        {
            ir::ManagedSite s_ret{};
            s_ret.op = ir::ManagedOp::Return;
            s_ret.il_offset = s_get_i4.il_offset + 6u;
            s_ret.source = 3u;
            s_ret.count = 1u;
            s_ret.roots = {{3u, {Kind::ByRef, t_i4}}};

            ir::CheckedMethod bad_mret{};
            bad_mret.argument_count = 3u;
            bad_mret.slot_count = 5u;
            bad_mret.returns_value = true;
            bad_mret.sites = {s_get_i4, s_ret};
            bad_mret.instructions = {
                {ir::Op::Managed, 3u, 0u, 1u, s_get_i4.il_offset},
                {ir::Op::ConstI32, 3u, 0u, 0u, s_get_i4.il_offset + 5u},
                {ir::Op::Managed, 3u, 1u, 1u, s_ret.il_offset},
            };
            bad_mret.blocks = {{0u, 3u, 0u}};
            rejects([&] { readonly_bytes::verify(table, mid_i4, bad_mret); },
                    Error::Unsupported, "W12-1-7D ConstI32 + ManagedOp::Return escape must reject");

            ir::CheckedMethod bad_scall{};
            bad_scall.argument_count = 3u;
            bad_scall.slot_count = 5u;
            bad_scall.returns_value = true;
            bad_scall.sites = {s_get_i4};
            bad_scall.instructions = {
                {ir::Op::Managed, 3u, 0u, 1u, s_get_i4.il_offset},
                {ir::Op::ConstI32, 3u, 0u, 0u, s_get_i4.il_offset + 5u},
                {ir::Op::Call, 3u, mid_i4, 1u, s_get_i4.il_offset + 6u},
                {ir::Op::Ret, 3u, 0u, 0u, s_get_i4.il_offset + 7u},
            };
            bad_scall.blocks = {{0u, 4u, 0u}};
            rejects([&] { readonly_bytes::verify(table, mid_i4, bad_scall); },
                    Error::Unsupported, "W12-1-7D ConstI32 + scalar Op::Call escape must reject");
        }

        // 7E: Diamond CFG where one arm executes ConstI32(3, 0) and join preserves slot 3 in roots -> REJECT!
        {
            ir::ManagedSite s_ld{};
            s_ld.op = ir::ManagedOp::LoadIndirect;
            s_ld.il_offset = s_get_i4.il_offset + 8u;
            s_ld.source = 3u;
            s_ld.destination = 4u;
            s_ld.count = 1u;
            s_ld.result = {Kind::I32, t_i4};
            s_ld.roots = {{3u, {Kind::ByRef, t_i4}}};

            ir::CheckedMethod bad{};
            bad.argument_count = 3u;
            bad.slot_count = 6u;
            bad.returns_value = true;
            bad.sites = {s_get_i4, s_ld};
            bad.instructions = {
                {ir::Op::Managed, 3u, 0u, 1u, s_get_i4.il_offset},      // pc 0: block 0
                {ir::Op::Brtrue, 1u, 0u, 4u, s_get_i4.il_offset + 5u},  // pc 1 -> block 2 (state[3]=1)
                {ir::Op::ConstI32, 3u, 0u, 0u, s_get_i4.il_offset + 6u}, // pc 2: block 1 (stale[3]=1)
                {ir::Op::Br, 0u, 0u, 4u, s_get_i4.il_offset + 7u},      // pc 3 -> block 2
                {ir::Op::Managed, 3u, 1u, 1u, s_ld.il_offset},          // pc 4: block 2 (roots={3}!)
                {ir::Op::Ret, 4u, 0u, 0u, s_ld.il_offset + 1u},         // pc 5
            };
            bad.blocks = {{0u, 2u, 0u}, {2u, 2u, 1u}, {4u, 2u, 2u}};
            rejects([&] { readonly_bytes::verify(table, mid_i4, bad); },
                    Error::Unsupported, "W12-1-7E diamond stale_managed join must reject");
        }

        // 7F: Positive control — legitimate scalar reuse of dead ByRef slot NOT in site.roots PASSES!
        {
            ir::ManagedSite s_cp{};
            s_cp.op = ir::ManagedOp::Copy;
            s_cp.il_offset = s_get_i4.il_offset + 5u;
            s_cp.source = 3u;
            s_cp.destination = 4u;
            s_cp.count = 1u;
            s_cp.result = {Kind::ByRef, t_i4};
            s_cp.roots = {{3u, {Kind::ByRef, t_i4}}};

            ir::ManagedSite s_ld{};
            s_ld.op = ir::ManagedOp::LoadIndirect;
            s_ld.il_offset = s_get_i4.il_offset + 7u;
            s_ld.source = 4u;
            s_ld.destination = 5u;
            s_ld.count = 1u;
            s_ld.result = {Kind::I32, t_i4};
            s_ld.roots = {{4u, {Kind::ByRef, t_i4}}};  // slot 3 ABSENT -> prepare_roots clears values_[3]!

            ir::CheckedMethod ok{};
            ok.argument_count = 3u;
            ok.slot_count = 6u;
            ok.returns_value = true;
            ok.sites = {s_get_i4, s_cp, s_ld};
            ok.instructions = {
                {ir::Op::Managed, 3u, 0u, 1u, s_get_i4.il_offset},
                {ir::Op::Managed, 3u, 1u, 1u, s_cp.il_offset},
                {ir::Op::ConstI32, 3u, 99u, 0u, s_get_i4.il_offset + 6u},
                {ir::Op::Managed, 4u, 2u, 1u, s_ld.il_offset},
                {ir::Op::Ret, 3u, 0u, 0u, s_ld.il_offset + 1u},  // stale[3] was cleared by s_ld's prepare_roots!
            };
            ok.blocks = {{0u, 5u, 0u}};
            readonly_bytes::verify(table, mid_i4, ok);
        }
    }
}

void run_core_suite(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    test_callee_proof_matrix(table);
    test_corelib_plans_and_tamper(table);
    test_w12_2b_remediation(table);
}

std::int32_t run_user_method(types::InstantiationTable& table, types::LayoutTable& layouts,
                             Id token, std::int32_t arg, bool stress_gc) {
    const auto entry = table.entry({0, token});
    const auto plan = prepare::plan_managed(table, entry);
    check_obligations(table, plan);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState statics;
    runtime::ManagedServices services{table, layouts, heap, stress_gc};
    const auto program = runtime::compile_calls(plan, statics);
    interp::Execution exec{5000000};
    runtime::CallStatus status{};
    const std::int32_t args[1]{arg};
    const auto result = runtime::invoke_calls(program, statics, args, 1, exec, {}, &status, &services);
    check(!status.faulted, "managed execution faulted");
    if (stress_gc) {
        check(status.stress_collections > 0, "stress GC did not run");
    }
    return result;
}

void run_user_suite(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    const auto& user = scope.image(0);
    const auto resolve = [&](const char* name) {
        return user.resolve_i32("ReadonlySpanSearchCases", name, "i32(i32)");
    };

    // Expected values captured directly from live win-x64 .NET 10.0.14 (C# 14 /optimize+).
    const struct {
        const char* name;
        std::int32_t arg;
        std::int32_t expected;
    } positives[] = {
        {"Int32IndexOfAnyExcept23", 0, 9090936},
        {"Int32IndexOfAnyExcept23", 1, 1100114},
        {"Int64IndexOfAnyExcept23", 0, 169124},
        {"Int64IndexOfAnyExcept23", 1, 270596},
        {"Int32Int64SequenceIndexOf", 0, 199971},
        {"Int32Int64SequenceIndexOf", 1, 33825},
        {"Int32IndexOfAnyFamily", 0, 15113673},
        {"Int32IndexOfAnyFamily", 1, 15107352},
        {"ByteIndexOfAnySpanLong", 0, 336297},
        {"ByteIndexOfAnySpanLong", 1, 335905},
        {"InRangeFamily", 0, 269478},
        {"InRangeFamily", 1, 235716},
        {"EndsWithFamily", 0, 63},
        {"EndsWithFamily", 1, 48},
        {"SequenceCompareToFamily", 0, 222},
        {"SequenceCompareToFamily", 1, 111},
        {"SequenceCompareToFamily", 2, 333},
        {"DoubleSemantics", 0, 287829},
        {"DoubleSemantics", 1, 86818},
        {"StressGcLoop", 6, 158},
    };

    for (const auto& c : positives) {
        try {
            const auto token = resolve(c.name);
            const auto normal = run_user_method(table, layouts, token, c.arg, false);
            check(normal == c.expected, c.name);
            const auto stressed = run_user_method(table, layouts, token, c.arg, true);
            check(stressed == c.expected, c.name);
        } catch (const Failure& failure) {
            std::fprintf(stderr, "FAILED CASE %s(%d): %s token=%08x IL=%08x\n",
                         c.name, c.arg, failure.reason, failure.token, failure.il_offset);
            throw;
        }
    }

    for (const auto* neg : {"NegStringIndexOfAnyExcept2", "NegCustomStructIndexOfAnyExcept2",
                            "NegCustomStructInRange", "NegUserGetReferenceEscape"}) {
        const auto token = resolve(neg);
        rejects([&] {
            const auto plan = prepare::plan_managed(table, table.entry({0, token}));
            check_obligations(table, plan);
        });
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2 || argc == 5,
              "usage: readonly_span_search_test System.Private.CoreLib.dll "
              "[System.Runtime.dll System.Memory.dll ReadonlySpanSearchCases.dll]");
        const loader::FrameworkInput core(view(read_file(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        if (argc == 2) {
            run_core_suite(types::BindingScope({&core.image()}, {&core}));
            std::puts("General read-only ByRef consumer proof and MemoryExtensions CoreLib tests OK");
            return 0;
        }
        const loader::FrameworkInput runtime(view(read_file(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        const loader::FrameworkInput memory(view(read_file(argv[3])), "win-x64", loader::FrameworkRole::Additional);
        const metadata::CliImage user(view(read_file(argv[4])));
        const types::BindingScope scope({&user, &core.image(), &runtime.image(), &memory.image()},
                                        {&core, &runtime, &memory});
        run_core_suite(scope);
        run_user_suite(scope);
        std::puts("General read-only ByRef consumer proof and MemoryExtensions E2E tests OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", failure.reason, failure.token, failure.il_offset);
        return 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
