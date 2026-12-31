#include "bcl/net10/intrinsic_call.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/read_view.h"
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

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using Index = std::uint32_t;

void check(bool ok, const char* detail) {
    if (!ok) {
        throw std::runtime_error(detail);
    }
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::uint8_t> data(std::istreambuf_iterator<char>{file}, {});
    check(!data.empty() && data.size() <= UINT32_MAX, "invalid fixture");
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
        if (failure.code == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error("expected failure did not occur");
}

void check_obligations(const types::InstantiationTable& table, const prepare::CallPlan& plan) {
    Index work = 1u << 24;
    prepare::validate_obligations(table, plan, work);
}

struct MemoryExtTokens {
    types::TypeId owner = 0;
    Index ioae_1 = 0;
    Index ioae_2 = 0;
    Index ioae_3 = 0;
    Index ioae_4 = 0;
    Index ioae_span = 0;
    Index ioae_1_cmp = 0;
    Index lioae_1 = 0;
    Index lioae_2 = 0;
    Index lioae_3 = 0;
    Index lioae_4 = 0;
    Index lioae_span = 0;
    Index contains_1 = 0;
    Index common_prefix = 0;
    Index seq_equal = 0;
    Index starts_with = 0;
    Index ends_with = 0;
    Index overlaps = 0;
    Index count_1 = 0;
    Index ioa_in_range = 0;
};

Index find_me_unary_overload(types::InstantiationTable& table, types::TypeId me_owner,
                             types::TypeId ros_char, types::TypeId t_char,
                             std::string_view name, Index param_count,
                             bool second_is_span, bool rest_are_elem) {
    const auto& scope = table.scope();
    const auto core = scope.core_library().value();
    const auto& image = scope.image(core);
    const auto& tables = image.tables();
    const auto me_tok = table.type(me_owner).definition.token;
    const Index row = me_tok & 0x00ffffffu;
    const Index begin = tables.column(me_tok, 5);
    const Index end = row < tables.rows(2) ? tables.column(me_tok + 1, 5) : tables.rows(6) + 1;

    Index found = 0;
    for (Index r = begin; r < end; ++r) {
        const Index tok = 0x06000000u | r;
        const auto info = image.method(tok);
        if (info.name != name || info.parameter_count != param_count) continue;
        if (info.signature.size < 2u || (info.signature.data[0] & 0x10u) == 0u || info.signature.data[1] != 1u) {
            continue;
        }
        const auto mid = table.instantiate_method(me_owner, tok, {t_char});
        const auto& m = table.method(mid);
        if (m.parameters.size() != param_count || m.parameters[0] != ros_char) continue;
        if (second_is_span) {
            if (param_count != 2u || m.parameters[1] != ros_char) continue;
        } else if (rest_are_elem) {
            bool all_elem = true;
            for (Index i = 1; i < param_count; ++i) {
                if (m.parameters[i] != t_char) {
                    all_elem = false;
                    break;
                }
            }
            if (!all_elem) continue;
        } else {
            // (ROS<T>, T, IEqualityComparer<T>) style overload: param[1] == T, param[2] != T.
            if (param_count < 3u || m.parameters[1] != t_char || m.parameters[2] == t_char) continue;
        }
        check(found == 0, "ambiguous MemoryExtensions overload lookup");
        found = tok;
    }
    check(found != 0, "missing MemoryExtensions overload lookup");
    return found;
}

MemoryExtTokens resolve_me_tokens(types::InstantiationTable& table) {
    const auto& scope = table.scope();
    const auto core = scope.core_library().value();
    const auto t_char = table.primitive(0x03);
    const auto anchor = table.entry({core, 0x06000b35u});  // System.Type::op_Equality
    const auto open_ros = table.bind_type_token(anchor, scope.find_type(core, "System", "ReadOnlySpan`1").token);
    const auto ros_char = table.construct_unary(open_ros, t_char);
    const auto me_owner = table.bind_type(anchor, scope.find_type(core, "System", "MemoryExtensions").token);

    MemoryExtTokens tok{};
    tok.owner = me_owner;
    tok.ioae_1 = find_me_unary_overload(table, me_owner, ros_char, t_char, "IndexOfAnyExcept", 2, false, true);
    tok.ioae_2 = find_me_unary_overload(table, me_owner, ros_char, t_char, "IndexOfAnyExcept", 3, false, true);
    tok.ioae_3 = find_me_unary_overload(table, me_owner, ros_char, t_char, "IndexOfAnyExcept", 4, false, true);
    tok.ioae_4 = find_me_unary_overload(table, me_owner, ros_char, t_char, "IndexOfAnyExcept", 5, false, true);
    tok.ioae_span = find_me_unary_overload(table, me_owner, ros_char, t_char, "IndexOfAnyExcept", 2, true, false);
    tok.ioae_1_cmp = find_me_unary_overload(table, me_owner, ros_char, t_char, "IndexOfAnyExcept", 3, false, false);
    tok.lioae_1 = find_me_unary_overload(table, me_owner, ros_char, t_char, "LastIndexOfAnyExcept", 2, false, true);
    tok.lioae_2 = find_me_unary_overload(table, me_owner, ros_char, t_char, "LastIndexOfAnyExcept", 3, false, true);
    tok.lioae_3 = find_me_unary_overload(table, me_owner, ros_char, t_char, "LastIndexOfAnyExcept", 4, false, true);
    tok.lioae_4 = find_me_unary_overload(table, me_owner, ros_char, t_char, "LastIndexOfAnyExcept", 5, false, true);
    tok.lioae_span = find_me_unary_overload(table, me_owner, ros_char, t_char, "LastIndexOfAnyExcept", 2, true, false);
    tok.contains_1 = find_me_unary_overload(table, me_owner, ros_char, t_char, "Contains", 2, false, true);
    tok.common_prefix = find_me_unary_overload(table, me_owner, ros_char, t_char, "CommonPrefixLength", 2, true, false);
    tok.seq_equal = find_me_unary_overload(table, me_owner, ros_char, t_char, "SequenceEqual", 2, true, false);
    tok.starts_with = find_me_unary_overload(table, me_owner, ros_char, t_char, "StartsWith", 2, true, false);
    tok.ends_with = find_me_unary_overload(table, me_owner, ros_char, t_char, "EndsWith", 2, true, false);
    tok.overlaps = find_me_unary_overload(table, me_owner, ros_char, t_char, "Overlaps", 2, true, false);
    tok.count_1 = find_me_unary_overload(table, me_owner, ros_char, t_char, "Count", 2, false, true);
    tok.ioa_in_range = find_me_unary_overload(table, me_owner, ros_char, t_char, "IndexOfAnyInRange", 3, false, true);

    // Pin the exact .NET 10.0.14 CoreLib surface tokens targeted by Track 3A.
    check(tok.ioae_1 == 0x06001982u, "unexpected token for MemoryExtensions::IndexOfAnyExcept(ROS<T>, T)");
    check(tok.starts_with == 0x060019ccu, "unexpected token for MemoryExtensions::StartsWith(ROS<T>, ROS<T>)");
    return tok;
}

void test_readonly_bytes_predicates(types::InstantiationTable& table, const MemoryExtTokens& tok) {
    const auto& scope = table.scope();
    const auto core = scope.core_library().value();
    const auto anchor = table.entry({core, 0x06000b35u});

    const std::vector<types::TypeId> allowed_primitives = {
        table.primitive(0x02),  // bool
        table.primitive(0x03),  // char
        table.primitive(0x04),  // sbyte
        table.primitive(0x05),  // byte
        table.primitive(0x06),  // short
        table.primitive(0x07),  // ushort
        table.primitive(0x08),  // int
        table.primitive(0x09),  // uint
        table.primitive(0x0a),  // long
        table.primitive(0x0b),  // ulong
    };
    const std::vector<types::TypeId> rejected_types = {
        table.primitive(0x0c),  // float
        table.primitive(0x0d),  // double
        table.primitive(0x0e),  // string
        table.primitive(0x18),  // nint
        table.primitive(0x19),  // nuint
        table.primitive(0x1c),  // object
        table.szarray(table.primitive(0x08)),
        table.bind_type(anchor, scope.find_type(core, "System", "Guid").token),
        table.bind_type(anchor, scope.find_type(core, "System", "StringComparison").token),
    };

    const Index pair_allowed[] = {tok.seq_equal, tok.starts_with};
    const Index search_allowed[] = {
        tok.ioae_1, tok.ioae_2, tok.ioae_3, tok.ioae_4, tok.ioae_span,
        tok.lioae_1, tok.lioae_2, tok.lioae_3, tok.lioae_4, tok.lioae_span,
        tok.contains_1, tok.common_prefix,
    };
    const Index excluded[] = {
        tok.ends_with, tok.overlaps, tok.count_1, tok.ioa_in_range, tok.ioae_1_cmp,
    };

    for (const auto elem : allowed_primitives) {
        for (const auto mtok : pair_allowed) {
            const auto mid = table.instantiate_method(tok.owner, mtok, {elem});
            check(readonly_bytes::pair(table, mid), "pair() must admit SequenceEqual/StartsWith for primitives");
            check(!readonly_bytes::span_search(table, mid), "span_search() must not admit pair() methods");
        }
        for (const auto mtok : search_allowed) {
            const auto mid = table.instantiate_method(tok.owner, mtok, {elem});
            check(readonly_bytes::span_search(table, mid), "span_search() must admit read-only search family");
            check(!readonly_bytes::pair(table, mid), "pair() must not admit span_search() methods");
        }
        for (const auto mtok : excluded) {
            const auto mid = table.instantiate_method(tok.owner, mtok, {elem});
            check(!readonly_bytes::pair(table, mid), "pair() must exclude Overlaps/EndsWith/Count/comparer");
            check(!readonly_bytes::span_search(table, mid),
                  "span_search() must exclude Overlaps/EndsWith/Count/IndexOfAnyInRange/comparer");
        }
    }

    for (const auto bad : rejected_types) {
        for (const auto mtok : pair_allowed) {
            const auto mid = table.instantiate_method(tok.owner, mtok, {bad});
            check(!readonly_bytes::pair(table, mid), "pair() must reject non-integral element types");
            check(!readonly_bytes::span_search(table, mid), "span_search() must reject non-integral pair types");
        }
        for (const auto mtok : search_allowed) {
            const auto mid = table.instantiate_method(tok.owner, mtok, {bad});
            check(!readonly_bytes::pair(table, mid), "pair() must reject non-integral search types");
            check(!readonly_bytes::span_search(table, mid), "span_search() must reject non-integral element types");
        }
    }
}

prepare::CallPlan plan_and_verify_me(types::InstantiationTable& table, const MemoryExtTokens& tok,
                                     Index method_tok, types::TypeId elem) {
    const auto mid = table.instantiate_method(tok.owner, method_tok, {elem});
    prepare::CallPlan plan{};
    try {
        plan = prepare::plan_managed(table, mid);
    } catch (const Failure& failure) {
        std::fprintf(stderr, "plan_and_verify_me failed on mtok=%08x elem=%u (el=%u): %s token=%08x IL=%08x\n",
                     method_tok, elem, table.type(elem).element, failure.reason, failure.token, failure.il_offset);
        throw;
    }
    check_obligations(table, plan);

    bool saw_root = false;
    Index ro_sites = 0;
    for (const auto& m : plan.methods) {
        // SIMD Vector128::LoadUnsafe must stay folded away.
        check(table.method(m.id).definition.token != 0x06004fe3u,
              "SIMD Vector128::LoadUnsafe leaked into MemoryExtensions search plan");
        const auto encoded = interp::encode(m.checked);
        interp::verify_encoding(m.checked, encoded);
        if (m.id != mid) continue;
        saw_root = true;
        readonly_bytes::verify(table, m.id, m.checked);
        for (const auto& s : m.checked.sites) {
            if (s.binding.service == static_cast<Index>(Service::ReadonlyBytes)) {
                ++ro_sites;
                check(valid_readonly_byref_view(table, m.id, s), "valid_readonly_byref_view failed");
                validate_restricted_site(table, m.id, s);
            }
        }
    }
    check(saw_root && ro_sites >= 1u, "expected root method with validated ReadonlyBytes site");
    return plan;
}

void test_corelib_plans_and_tamper(types::InstantiationTable& table, const MemoryExtTokens& tok) {
    const auto& scope = table.scope();
    const auto core = scope.core_library().value();

    const auto t_bool = table.primitive(0x02);
    const auto t_char = table.primitive(0x03);
    const auto t_i1 = table.primitive(0x04);
    const auto t_u1 = table.primitive(0x05);
    const auto t_i2 = table.primitive(0x06);
    const auto t_u2 = table.primitive(0x07);
    const auto t_i4 = table.primitive(0x08);
    const auto t_u4 = table.primitive(0x09);
    const auto t_i8 = table.primitive(0x0a);
    const auto t_u8 = table.primitive(0x0b);

    // 1. Primary target 0x06001982 IndexOfAnyExcept<T>(ROS<T>, T) across ALL 10 primitives.
    prepare::CallPlan ioae_char_plan{};
    for (const auto elem : {t_bool, t_i1, t_u1, t_char, t_i2, t_u2, t_i4, t_u4, t_i8, t_u8}) {
        auto plan = plan_and_verify_me(table, tok, tok.ioae_1, elem);
        if (elem == t_char) {
            ioae_char_plan = std::move(plan);
        }
        (void)plan_and_verify_me(table, tok, tok.lioae_1, elem);
    }

    // 2. 2-val, 3-val, and private 4-val IndexOfAnyExcept / LastIndexOfAnyExcept for 1B & 2B primitives.
    for (const auto elem : {t_bool, t_i1, t_u1, t_char, t_i2, t_u2}) {
        for (const auto mtok : {tok.ioae_2, tok.ioae_3, tok.ioae_4, tok.lioae_2, tok.lioae_3, tok.lioae_4}) {
            (void)plan_and_verify_me(table, tok, mtok, elem);
        }
    }

    // 3. 2-span IndexOfAnyExcept (0x06001989) / LastIndexOfAnyExcept (0x06001998):
    //    - 1B primitives (bool/sbyte/byte) clear MemoryExtensions completely and stop ONLY at ADR-0032
    //      0x060039e8 (via ReadOnlySpan<T>::get_Item -> ThrowIndexOutOfRangeException -> SR).
    //    - 4B/8B primitives clear 0x06001989/0x06001998 and stop on the unspecialized 2-value fallback.
    for (const auto elem : {t_bool, t_i1, t_u1}) {
        for (const auto mtok : {tok.ioae_span, tok.lioae_span}) {
            const auto mid = table.instantiate_method(tok.owner, mtok, {elem});
            try {
                (void)prepare::plan_managed(table, mid);
            } catch (const Failure& failure) {
                check(failure.token == 0x060039e8u,
                      "1B 2-span IndexOfAnyExcept/LastIndexOfAnyExcept failed before ADR-0032");
            }
        }
    }
    for (const auto elem : {t_i4, t_u4, t_i8, t_u8}) {
        for (const auto mtok : {tok.ioae_span, tok.lioae_span}) {
            const auto mid = table.instantiate_method(tok.owner, mtok, {elem});
            try {
                (void)prepare::plan_managed(table, mid);
            } catch (const Failure& failure) {
                check(failure.token != mtok,
                      "4B/8B 2-span IndexOfAnyExcept/LastIndexOfAnyExcept rejected at entry");
            }
        }
    }

    // 4. Contains, CommonPrefixLength, SequenceEqual, and StartsWith (0x060019cc) across 1B/2B/4B/8B.
    prepare::CallPlan sw_byte_plan{};
    for (const auto elem : {t_bool, t_u1, t_char, t_i2, t_i4, t_u4, t_i8, t_u8}) {
        (void)plan_and_verify_me(table, tok, tok.contains_1, elem);
        (void)plan_and_verify_me(table, tok, tok.common_prefix, elem);
        (void)plan_and_verify_me(table, tok, tok.seq_equal, elem);
        auto plan = plan_and_verify_me(table, tok, tok.starts_with, elem);
        if (elem == t_u1) {
            sw_byte_plan = std::move(plan);
        }
    }

    // 5. Tamper controls on 0x06001982 (IndexOfAnyExcept<char>) and 0x060019cc (StartsWith<byte>).
    const auto verify_ro_tamper = [&](const prepare::CallPlan& plan, types::MethodId target_id,
                                      types::TypeId widen_target) {
        const prepare::PlannedMethod* planned = nullptr;
        for (const auto& m : plan.methods) {
            if (m.id == target_id) {
                planned = &m;
                break;
            }
        }
        check(planned != nullptr, "missing target method for tamper check");
        Index site_index = UINT32_MAX;
        for (Index i = 0; i < planned->checked.sites.size(); ++i) {
            if (planned->checked.sites[i].binding.service == static_cast<Index>(Service::ReadonlyBytes)) {
                site_index = i;
                break;
            }
        }
        check(site_index != UINT32_MAX, "missing ReadonlyBytes site for tamper check");
        const auto& orig = planned->checked.sites[site_index];

        // Tamper A: mutated il_offset -> reject at view, restricted-site, and verify.
        {
            auto bad_site = orig;
            bad_site.il_offset += 1u;
            check(!valid_readonly_byref_view(table, target_id, bad_site), "tampered il_offset accepted");
            rejects([&] { validate_restricted_site(table, target_id, bad_site); });
            auto bad_method = planned->checked;
            bad_method.sites[site_index].il_offset += 1u;
            rejects([&] { readonly_bytes::verify(table, target_id, bad_method); });
        }
        // Tamper B: swap ReadonlyBytes -> ReinterpretByRef -> reject everywhere.
        {
            auto bad_site = orig;
            bad_site.binding.service = static_cast<Index>(Service::ReinterpretByRef);
            check(!valid_readonly_byref_view(table, target_id, bad_site), "ReinterpretByRef accepted");
            rejects([&] { validate_restricted_site(table, target_id, bad_site); });
            auto bad_method = planned->checked;
            bad_method.sites[site_index].binding.service = static_cast<Index>(Service::ReinterpretByRef);
            rejects([&] { readonly_bytes::verify(table, target_id, bad_method); });
        }
        // Tamper C: host_callback = true -> reject.
        {
            auto bad_site = orig;
            bad_site.binding.host_callback = true;
            check(!valid_readonly_byref_view(table, target_id, bad_site), "tampered host_callback accepted");
            rejects([&] { validate_restricted_site(table, target_id, bad_site); });
        }
        // Tamper D: widen target type (byte/char -> int) -> reject everywhere.
        {
            auto bad_site = orig;
            bad_site.binding.value.type = widen_target;
            bad_site.result = bad_site.binding.value;
            check(!valid_readonly_byref_view(table, target_id, bad_site), "widening ReadonlyBytes accepted");
            rejects([&] { validate_restricted_site(table, target_id, bad_site); });
            auto bad_method = planned->checked;
            bad_method.sites[site_index].binding.value.type = widen_target;
            bad_method.sites[site_index].result = bad_method.sites[site_index].binding.value;
            rejects([&] { readonly_bytes::verify(table, target_id, bad_method); });
        }
        // Tamper E: clear ReadonlyBytes service -> breaks GetReference +5 narrowing invariant.
        {
            auto bad_method = planned->checked;
            bad_method.sites[site_index].binding.service = 0u;
            rejects([&] { readonly_bytes::verify(table, target_id, bad_method); });
        }
        // Tamper F: exhausted scan budget -> Error::LimitExceeded.
        {
            Index tiny = 1u;
            rejects([&] { readonly_bytes::verify(table, target_id, planned->checked, &tiny); },
                    Error::LimitExceeded);
        }
    };

    const auto ioae_char_id = table.instantiate_method(tok.owner, tok.ioae_1, {t_char});
    const auto sw_byte_id = table.instantiate_method(tok.owner, tok.starts_with, {t_u1});
    verify_ro_tamper(ioae_char_plan, ioae_char_id, t_i4);
    verify_ro_tamper(sw_byte_plan, sw_byte_id, t_i4);

    // 6. Non-bitwise direct-load path (double IEEE-754 equality) and 4B 2-value
    //    read-only ByRef consumer path plan cleanly without Service::ReadonlyBytes
    //    bitwise-punning sites; string and char 2-span ProbabilisticMap stay fail-closed.
    {
        const auto mid = table.instantiate_method(tok.owner, tok.ioae_1, {table.primitive(0x0d)});  // double
        const auto plan = prepare::plan_managed(table, mid);
        check_obligations(table, plan);
        bool saw_root = false;
        for (const auto& m : plan.methods) {
            const auto encoded = interp::encode(m.checked);
            interp::verify_encoding(m.checked, encoded);
            if (m.id != mid) continue;
            saw_root = true;
            for (const auto& s : m.checked.sites) {
                check(s.binding.service != static_cast<Index>(Service::ReadonlyBytes),
                      "non-bitwise double IndexOfAnyExcept must not use ReadonlyBytes");
            }
        }
        check(saw_root, "missing root method in non-bitwise double IndexOfAnyExcept plan");
    }
    {
        const auto m = table.instantiate_method(tok.owner, tok.ioae_2, {t_i4});
        const auto plan = prepare::plan_managed(table, m);
        check_obligations(table, plan);
        for (const auto& pm : plan.methods) {
            const auto encoded = interp::encode(pm.checked);
            interp::verify_encoding(pm.checked, encoded);
        }
    }
    rejects([&] {
        const auto m = table.instantiate_method(tok.owner, tok.ioae_1, {table.primitive(0x0e)});  // string
        (void)prepare::plan_managed(table, m);
    });
    rejects([&] {
        const auto m = table.instantiate_method(tok.owner, tok.ioae_span, {t_char});  // ProbabilisticMap
        (void)prepare::plan_managed(table, m);
    });

    // 7. Honest boundary check: 0x06003b19 SearchValues::Create(ReadOnlySpan<char>) stays
    //    cleanly rejected at IL_026f (ProbabilisticCharSearchValues unmanaged ReadOnlySpan<char>*).
    {
        bool saw_expected = false;
        try {
            (void)prepare::plan_managed(table, table.entry({core, 0x06003b19u}));
        } catch (const Failure& failure) {
            check(failure.code == Error::Unsupported &&
                  failure.token == 0x06003b19u && failure.il_offset == 0x026fu,
                  "SearchValues::Create(ROS<char>) shifted away from expected IL_026f boundary");
            saw_expected = true;
        }
        check(saw_expected, "SearchValues::Create(ROS<char>) must remain rejected");
    }

    // 8. Surface progression check: representative numeric Parse / Convert.To* / UTF-8 TryParse
    //    callers must NEVER regress back to 0x06001982 (IndexOfAnyExcept) or 0x060019cc (StartsWith).
    for (const auto surf_tok : {0x06001664u, 0x0600287du, 0x06000f7cu, 0x0600166bu}) {
        try {
            (void)prepare::plan_managed(table, table.entry({core, surf_tok}));
        } catch (const Failure& failure) {
            check(failure.token != 0x06001982u && failure.token != 0x060019ccu,
                  "numeric/UTF-8 caller regressed back into 0x06001982 or 0x060019cc");
        }
    }
}

void run_core_suite(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    const auto tok = resolve_me_tokens(table);
    test_readonly_bytes_predicates(table, tok);
    test_corelib_plans_and_tamper(table, tok);
}

std::int32_t run_user_method(types::InstantiationTable& table, types::LayoutTable& layouts,
                             Index token, std::int32_t arg, bool stress_gc) {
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
        return user.resolve_i32("IoaeCases", name, "i32(i32)");
    };

    // Expected values captured directly from live win-x64 .NET 10.0.14 (C# 14 /optimize+).
    const struct {
        const char* name;
        std::int32_t arg;
        std::int32_t expected;
    } positives[] = {
        {"CharIndexOfAnyExcept1", 0, 1150},
        {"CharIndexOfAnyExcept1", 1, 1911},
        {"CharIndexOfAnyExcept1", 2, 321},
        {"CharIndexOfAnyExcept1", 3, 10},
        {"CharIndexOfAnyExcept234", 0, 416},
        {"CharIndexOfAnyExcept234", 1, 611},
        {"CharIndexOfAnyExcept234", 2, 101},
        {"CharLastIndexOfAnyExcept1234", 0, 1131},
        {"CharLastIndexOfAnyExcept1234", 1, 231},
        {"CharLastIndexOfAnyExcept1234", 2, 119},
        {"ByteSearchFamily", 0, 2433},
        {"ByteSearchFamily", 1, 4410},
        {"ByteSearchFamily", 2, 1012},
        {"ByteSearchFamily", 3, 3511},
        {"SByteBoolSearch", 0, 23311},
        {"SByteBoolSearch", 1, 2212},
        {"Int16UInt16Search", 0, 12211},
        {"Int16UInt16Search", 1, 2312},
        {"Int32UInt32Search", 0, 24131},
        {"Int32UInt32Search", 1, 13112},
        {"Int64UInt64Search", 0, 23111},
        {"Int64UInt64Search", 1, 23113},
        {"DoubleNonBitwise", 0, 203},
        {"DoubleNonBitwise", 1, 101},
        {"StressGcLoop", 5, 115},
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

    for (const auto* neg : {"NegStringIndexOfAnyExcept",
                            "NegCharSpanIndexOfAnyExcept", "NegUserStructIndexOfAnyExcept",
                            "NegSearchValuesCreateChar"}) {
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
              "usage: index_of_any_except_test System.Private.CoreLib.dll "
              "[System.Runtime.dll System.Memory.dll IoaeCases.dll]");
        const loader::FrameworkInput core(view(read_file(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        if (argc == 2) {
            run_core_suite(types::BindingScope({&core.image()}, {&core}));
            std::puts("IndexOfAnyExcept and read-only MemoryExtensions CoreLib tests OK");
            return 0;
        }
        const loader::FrameworkInput runtime(view(read_file(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        const loader::FrameworkInput memory(view(read_file(argv[3])), "win-x64", loader::FrameworkRole::Additional);
        const metadata::CliImage user(view(read_file(argv[4])));
        const types::BindingScope scope({&user, &core.image(), &runtime.image(), &memory.image()},
                                        {&core, &runtime, &memory});
        run_core_suite(scope);
        run_user_suite(scope);
        std::puts("IndexOfAnyExcept and read-only MemoryExtensions CoreLib + user tests OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
