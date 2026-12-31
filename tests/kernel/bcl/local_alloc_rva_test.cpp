#include "bcl/net10/field_span.h"
#include "il/decode.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/local_alloc.h"
#include "prepare/managed_plan.h"
#include "prepare/obligations.h"
#include "prepare/pinned_string.h"
#include "runtime/call_driver.h"
#include "runtime/tracing_session.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "vm/exception_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using Index = std::uint32_t;

void check(bool condition, const char* detail) {
    if (!condition) {
        throw std::runtime_error(detail);
    }
}

std::vector<U8> read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    check(static_cast<bool>(in), path);
    std::vector<U8> data(std::istreambuf_iterator<char>{in}, {});
    check(!data.empty() && data.size() <= UINT32_MAX, "invalid image size");
    return data;
}

Bytes view(const std::vector<U8>& data) {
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

template<class Action>
void rejects_runtime(Action action, Error expected = Error::BadArgument) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error("expected runtime failure did not occur");
}

void verify_plan_encode(const types::InstantiationTable& table, const prepare::CallPlan& plan) {
    Index budget = 5000000;
    prepare::validate_obligations(table, plan, budget);
    for (const auto& method : plan.methods) {
        (void)interp::encode(method.checked);
    }
}

prepare::CallPlan plan_rk(types::InstantiationTable& table, types::MethodId entry) {
    prepare::LifetimePlanOptions opts{};
    opts.resource_key_experiment = true;
    return prepare::plan_managed_lifetime(table, entry, {}, {}, {}, opts, true);
}

// Encode a TypeDefOrRef coded index into a CLI signature compressed uint (1 byte when < 0x80).
std::vector<U8> enc_u32(U32 v) {
    if (v < 0x80u) return {static_cast<U8>(v)};
    if (v < 0x4000u) return {static_cast<U8>((v >> 8) | 0x80u), static_cast<U8>(v & 0xffu)};
    return {static_cast<U8>((v >> 24) | 0xc0u), static_cast<U8>((v >> 16) & 0xffu),
            static_cast<U8>((v >> 8) & 0xffu), static_cast<U8>(v & 0xffu)};
}

void append_bytes(std::vector<U8>& dst, std::initializer_list<U8> src) {
    dst.insert(dst.end(), src.begin(), src.end());
}

void append_vec(std::vector<U8>& dst, const std::vector<U8>& src) {
    dst.insert(dst.end(), src.begin(), src.end());
}

void append_u32(std::vector<U8>& dst, U32 v) {
    dst.push_back(static_cast<U8>(v & 0xffu));
    dst.push_back(static_cast<U8>((v >> 8) & 0xffu));
    dst.push_back(static_cast<U8>((v >> 16) & 0xffu));
    dst.push_back(static_cast<U8>((v >> 24) & 0xffu));
}

// ============================================================================
// Part 1: Real .NET 10.0.14 CoreLib proof, lowering, tamper & binary IL attacks
// ============================================================================
void run_corelib_matrix(const std::vector<U8>& core_buf) {
    const loader::FrameworkInput core(view(core_buf), "win-x64", loader::FrameworkRole::CoreLib);
    const types::BindingScope scope({&core.image()}, {&core});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);

    const auto u32_t = table.primitive(0x09);
    const auto u8_t = table.primitive(0x05);
    const auto i32_t = table.primitive(0x08);
    const auto obj_t = table.primitive(0x1c);

    // 1. Authenticate both CoreLib Unsafe::WriteUnaligned<T> overloads (0x0600837a void*, 0x0600837b ref byte).
    {
        const auto unsafe_def = scope.find_type(0, "System.Runtime.CompilerServices", "Unsafe");
        const auto unsafe_id = table.bind_type_token(table.entry({0, 0x060029ba}), unsafe_def.token);
        const auto wu_ptr = table.instantiate_method(unsafe_id, 0x0600837au, {u32_t});
        const auto wu_ref = table.instantiate_method(unsafe_id, 0x0600837bu, {u32_t});
        types::TypeId elem = 0;
        check(prepare::is_unsafe_write_unaligned(table, wu_ptr, &elem) && elem == u32_t,
              "Unsafe::WriteUnaligned(void*, T) not authenticated");
        elem = 0;
        check(prepare::is_unsafe_write_unaligned(table, wu_ref, &elem) && elem == u32_t,
              "Unsafe::WriteUnaligned(ref byte, T) not authenticated");
        elem = 0;
        check(!prepare::is_unsafe_write_unaligned(table, table.entry({0, 0x060029ba}), &elem) && elem == 0,
              "unrelated method authenticated as WriteUnaligned");
    }

    // 2. Design A on 0x060029ba (System.UInt128::<op_Division>g__DivideSlow|110_2):
    //    Proves ALL 3 localloc sites (2 scoped uint* locals + 1 immediate Span<uint>).
    {
        Index budget = 200000;
        const auto div_id = table.entry({0, 0x060029ba});
        const auto lp = prepare::LocalAllocPlan::prove(table, layouts, div_id, table.locals(div_id), budget);
        const auto* s0 = lp.at_localloc(0x03);
        const auto* s1 = lp.at_localloc(0x62);
        const auto* s2 = lp.at_localloc(0xc1);
        check(lp.active() && s0 && s1 && s2, "DivideSlow missing proved localloc sites");
        check(s0->scoped_local && s0->ctor_in_place && s0->local_index == 0 && s0->span_local_index == 1 &&
              s0->element == u32_t && s0->element_size == 4 && s0->count == 4 && s0->byte_size == 16 &&
              s0->ctor_offset == 0x5a,
              "DivideSlow IL_0003 scoped site mismatch");
        check(s1->scoped_local && s1->ctor_in_place && s1->local_index == 2 && s1->span_local_index == 3 &&
              s1->element == u32_t && s1->element_size == 4 && s1->count == 4 && s1->byte_size == 16 &&
              s1->ctor_offset == 0xb9,
              "DivideSlow IL_0062 scoped site mismatch");
        check(!s2->scoped_local && !s2->ctor_in_place && s2->element == u32_t &&
              s2->count == 4 && s2->ctor_offset == 0xc4,
              "DivideSlow IL_00c1 immediate site mismatch");
        check(lp.projected_local(0) == ir::ValueType{ir::Kind::ByRef, u32_t} &&
              lp.projected_local(2) == ir::ValueType{ir::Kind::ByRef, u32_t} &&
              !lp.projected_local(1) && !lp.projected_local(3),
              "DivideSlow projected_local mismatch");
        check(lp.scoped_elements(0x03) == 4 && lp.scoped_elements(0x62) == 4 &&
              lp.scoped_elements(0xc1) == 0 && lp.scoped_elements(0x00) == 0,
              "DivideSlow scoped_elements mismatch");
        check(!lp.allows_pointer_arithmetic(0x00, false) && !lp.allows_pointer_arithmetic(0x00, true),
              "DivideSlow unexpected pointer arithmetic at IL_0000");

        // Full plan + validate_obligations + encode + Shape 5 tamper matrix on 0x060029ba.
        const auto plan = plan_rk(table, div_id);
        verify_plan_encode(table, plan);
        const prepare::PlannedMethod* div_pm = nullptr;
        for (const auto& pm : plan.methods) {
            if (pm.id == div_id) {
                div_pm = &pm;
                break;
            }
        }
        check(div_pm != nullptr, "DivideSlow missing from plan");

        std::size_t loc0_idx = SIZE_MAX;
        std::size_t stloc0_idx = SIZE_MAX;
        std::size_t wu_idx = SIZE_MAX;
        std::size_t add_idx = SIZE_MAX;
        std::size_t scale_idx = SIZE_MAX;
        std::size_t ctor0_idx = SIZE_MAX;
        std::size_t addr1_idx = SIZE_MAX;
        Index localloc_count = 0;
        Index unaligned_store_count = 0;
        for (std::size_t i = 0; i < div_pm->checked.sites.size(); ++i) {
            const auto& site = div_pm->checked.sites[i];
            if (site.op == ir::ManagedOp::LocalAlloc) {
                ++localloc_count;
                check(prepare::valid_local_alloc_site(table, div_id, div_pm->checked, site),
                      "genuine DivideSlow LocalAlloc rejected");
                if (site.il_offset == 0x03) loc0_idx = i;
            } else if (site.il_offset == 0x05 && site.op == ir::ManagedOp::Copy) {
                stloc0_idx = i;
            } else if (site.op == ir::ManagedOp::StoreIndirect && site.binding.unaligned == 1) {
                ++unaligned_store_count;
                check(site.input_facts.empty(), "lowered WriteUnaligned retained input_facts");
                if (wu_idx == SIZE_MAX) wu_idx = i;
            } else if (site.op == ir::ManagedOp::AddressAdd && add_idx == SIZE_MAX) {
                add_idx = i;
            } else if (site.op == ir::ManagedOp::AddressScale && scale_idx == SIZE_MAX) {
                scale_idx = i;
            } else if (site.il_offset == 0x5a && site.op == ir::ManagedOp::Call) {
                ctor0_idx = i;
            } else if (site.il_offset == 0x4c && site.op == ir::ManagedOp::Address) {
                addr1_idx = i;
            }
        }
        check(localloc_count == 3 && unaligned_store_count == 8,
              "DivideSlow expected 3 LocalAlloc and 8 lowered WriteUnaligned StoreIndirect sites");
        check(loc0_idx != SIZE_MAX && stloc0_idx != SIZE_MAX && wu_idx != SIZE_MAX &&
              add_idx != SIZE_MAX && scale_idx != SIZE_MAX && ctor0_idx != SIZE_MAX &&
              addr1_idx != SIZE_MAX,
              "DivideSlow missing expected Shape 5 IR sites");

        const auto other_id = table.entry({0, 0x06002967});
        check(!prepare::valid_local_alloc_site(table, other_id, div_pm->checked,
                                               div_pm->checked.sites[loc0_idx]),
              "cross-method Shape 5 LocalAlloc accepted");

        auto check_shape5_reject = [&](auto mutate, const char* msg) {
            auto bad = div_pm->checked;
            mutate(bad);
            check(!prepare::valid_local_alloc_site(table, div_id, bad, bad.sites[loc0_idx]), msg);
        };
        check_shape5_reject([&](ir::CheckedMethod& b) {
            b.sites[wu_idx].binding.unaligned = 0;
        }, "WriteUnaligned StoreIndirect with unaligned=0 accepted");
        check_shape5_reject([&](ir::CheckedMethod& b) {
            b.sites[wu_idx].op = ir::ManagedOp::Call;
        }, "unlowered WriteUnaligned Call accepted");
        check_shape5_reject([&](ir::CheckedMethod& b) {
            b.sites[wu_idx].input_facts.push_back({ir::FactKind::NonNull, 0});
        }, "lowered WriteUnaligned with stale input_facts accepted");
        check_shape5_reject([&](ir::CheckedMethod& b) {
            b.sites[wu_idx].roots.clear();
        }, "lowered WriteUnaligned missing pointer root accepted");
        check_shape5_reject([&](ir::CheckedMethod& b) {
            b.sites[ctor0_idx].binding.writes_receiver = false;
        }, "in-place Span ctor without writes_receiver accepted");
        check_shape5_reject([&](ir::CheckedMethod& b) {
            b.sites[ctor0_idx].roots.clear();
        }, "in-place Span ctor missing roots accepted");
        check_shape5_reject([&](ir::CheckedMethod& b) {
            b.sites[ctor0_idx].destination = 1;
        }, "in-place void Span ctor with nonzero destination accepted");
        check_shape5_reject([&](ir::CheckedMethod& b) {
            b.locals[0] = {ir::Kind::I32, i32_t};
        }, "tampered scoped local type accepted");
        check_shape5_reject([&](ir::CheckedMethod& b) {
            b.locals[1] = {ir::Kind::Ref, obj_t};
        }, "tampered Span local type accepted");
        check_shape5_reject([&](ir::CheckedMethod& b) {
            b.sites[stloc0_idx].destination += 1;
        }, "tampered stloc destination accepted");
        check_shape5_reject([&](ir::CheckedMethod& b) {
            b.sites[add_idx].op = ir::ManagedOp::AddressSub;
        }, "tampered AddressAdd -> AddressSub accepted");
        check_shape5_reject([&](ir::CheckedMethod& b) {
            b.sites[scale_idx].result = {ir::Kind::I32, i32_t};
        }, "tampered AddressScale result kind accepted");
        check_shape5_reject([&](ir::CheckedMethod& b) {
            b.sites[addr1_idx].count = 0;
        }, "tampered ldloca span address count accepted");
    }

    // 3. Design B on all 3 CoreLib 4-op in-place local RVA span sites:
    //    0x06003d10 (CountDigits), 0x060032d8 (HtmlEntities), 0x06009b34 (EventSource).
    {
        struct ExpectRva { Index tok; Index count; Index ctor_off; };
        const ExpectRva rva_sites[] = {
            {0x06003d10u, 64u, 0x09u},
            {0x060032d8u, 2530u, 0x0cu},
            {0x06009b34u, 16u, 0x09u},
        };
        for (const auto& ex : rva_sites) {
            const auto mid = table.entry({0, ex.tok});
            const auto rva = bcl::net10::prove_rva_spans(table, mid);
            const auto* s = rva.at_address(0x02);
            check(rva.sites.size() == 1 && s != nullptr && s->in_place && s->local_index == 0 &&
                  s->element == u8_t && s->count == ex.count && s->constructor_offset == ex.ctor_off &&
                  rva.matches_constructor(s->constructor, ex.ctor_off),
                  "CoreLib 4-op in-place RVA span proof mismatch");
        }

        // Full plan + validate_obligations + encode + 4-op valid_rva_span_site tamper matrix on 0x06003d10.
        const auto cd_id = table.entry({0, 0x06003d10});
        const auto cd_plan = plan_rk(table, cd_id);
        verify_plan_encode(table, cd_plan);
        const prepare::PlannedMethod* cd_pm = nullptr;
        for (const auto& pm : cd_plan.methods) {
            if (pm.id == cd_id) {
                cd_pm = &pm;
                break;
            }
        }
        check(cd_pm != nullptr, "CountDigits missing from plan");

        std::size_t addr_idx = SIZE_MAX;
        std::size_t rva_idx = SIZE_MAX;
        std::size_t ctor_idx = SIZE_MAX;
        for (std::size_t i = 0; i < cd_pm->checked.sites.size(); ++i) {
            const auto& site = cd_pm->checked.sites[i];
            if (site.il_offset == 0x00 && site.op == ir::ManagedOp::Address) addr_idx = i;
            if (site.il_offset == 0x02 &&
                site.binding.service == static_cast<Index>(bcl::net10::Service::RvaFieldAddress)) {
                rva_idx = i;
            }
            if (site.il_offset == 0x09 && site.op == ir::ManagedOp::Call) ctor_idx = i;
        }
        check(addr_idx != SIZE_MAX && rva_idx != SIZE_MAX && ctor_idx != SIZE_MAX,
              "CountDigits missing expected 4-op RVA sites");
        check(bcl::net10::valid_rva_span_site(table, cd_id, cd_pm->checked, cd_pm->checked.sites[rva_idx]),
              "genuine 4-op RVA site rejected");
        check(!bcl::net10::valid_rva_span_site(table, table.entry({0, 0x060032d8}),
                                               cd_pm->checked, cd_pm->checked.sites[rva_idx]),
              "cross-method 4-op RVA site accepted");

        auto check_rva_reject = [&](auto mutate, const char* msg) {
            auto bad = cd_pm->checked;
            mutate(bad);
            check(!bcl::net10::valid_rva_span_site(table, cd_id, bad, bad.sites[rva_idx]), msg);
        };
        check_rva_reject([&](ir::CheckedMethod& b) {
            b.sites[ctor_idx].binding.writes_receiver = false;
        }, "4-op RVA ctor without writes_receiver accepted");
        check_rva_reject([&](ir::CheckedMethod& b) {
            b.sites[addr_idx].count = 0;
        }, "4-op RVA ldloca with count=0 accepted");
        check_rva_reject([&](ir::CheckedMethod& b) {
            b.sites[addr_idx].source += 1;
        }, "4-op RVA ldloca wrong local accepted");
        check_rva_reject([&](ir::CheckedMethod& b) {
            b.locals[0] = {ir::Kind::I32, i32_t};
        }, "4-op RVA wrong local type accepted");
        check_rva_reject([&](ir::CheckedMethod& b) {
            b.sites[ctor_idx].roots.clear();
        }, "4-op RVA ctor missing roots accepted");
        check_rva_reject([&](ir::CheckedMethod& b) {
            b.sites[ctor_idx].destination = 1;
        }, "4-op RVA void ctor nonzero destination accepted");
        check_rva_reject([&](ir::CheckedMethod& b) {
            for (auto& ins : b.instructions) {
                if (ins.op == ir::Op::ConstI32 && ins.il_offset == 0x07) {
                    ins.y = 65;
                    break;
                }
            }
        }, "4-op RVA oversized ConstI32 length accepted");
    }
}

// ============================================================================
// Part 2: Minimal in-memory CLI user assembly referencing System.Private.CoreLib
//         for live end-to-end execution, GC stress, runtime bounds & negatives.
// ============================================================================
struct SyntheticFixture {
    std::vector<U8> pe;

    // Method tokens in type Cases (all `static int32(int32)` except NegReturnLocalSpan).
    U32 m_scoped_stind_len = 0;
    U32 m_scoped_stind_sum = 0;
    U32 m_scoped_wu_ptr_sum = 0;
    U32 m_scoped_wu_ref_sum = 0;
    U32 m_scoped_byte_newobj_sum = 0;
    U32 m_scoped_shape5b_sum = 0;
    U32 m_neg_oob_write = 0;
    U32 m_neg_misaligned_write = 0;
    U32 m_neg_post_ctor_reuse = 0;
    U32 m_neg_address_taken = 0;
    U32 m_neg_double_store = 0;
    U32 m_neg_branch_window = 0;
    U32 m_neg_return_local_span = 0;
    U32 m_rva_inplace_len = 0;
    U32 m_rva_inplace_read = 0;
    U32 m_neg_rva_mutable = 0;
    U32 m_neg_rva_oversized = 0;
    U32 m_neg_rva_negative = 0;
    U32 m_neg_rva_bad_local = 0;
    U32 m_neg_rva_owner_cctor = 0;
    U32 m_neg_rva_branch_ldsflda = 0;
    U32 m_call_u128_div_slow = 0;
    U32 m_helper_dead_stind = 0;
    U32 m_entry_dead_stind = 0;
    U32 m_helper_dead_wu = 0;
    U32 m_entry_dead_wu = 0;
    U32 m_pinned_string_rva = 0;

    explicit SyntheticFixture(const metadata::CliImage& core_image) {
        // Read exact System.Private.CoreLib Assembly row so AssemblyRef binds seamlessly.
        const auto& ct = core_image.tables();
        constexpr U32 core_asm = 0x20000001u;
        const U16 core_maj = static_cast<U16>(ct.column(core_asm, 1));
        const U16 core_min = static_cast<U16>(ct.column(core_asm, 2));
        const U16 core_bld = static_cast<U16>(ct.column(core_asm, 3));
        const U16 core_rev = static_cast<U16>(ct.column(core_asm, 4));
        const U32 core_flags = ct.column(core_asm, 5);
        const Bytes core_pk = ct.blob(ct.column(core_asm, 6));

        std::vector<U8> strings{0};
        auto add_str = [&](const char* s) -> U16 {
            const auto off = static_cast<U16>(strings.size());
            while (*s) strings.push_back(static_cast<U8>(*s++));
            strings.push_back(0);
            return off;
        };
        std::vector<U8> blobs{0};
        auto add_blob = [&](const std::vector<U8>& data) -> U16 {
            const auto off = static_cast<U16>(blobs.size());
            const auto len = enc_u32(static_cast<U32>(data.size()));
            append_vec(blobs, len);
            append_vec(blobs, data);
            return off;
        };

        const U16 b_core_pk = add_blob(std::vector<U8>(core_pk.data, core_pk.data + core_pk.size));

        // Strings
        const U16 s_mod = add_str("LocalAllocRvaFixture.dll");
        const U16 s_asm = add_str("LocalAllocRvaFixture");
        const U16 s_core = add_str("System.Private.CoreLib");
        const U16 s_sys = add_str("System");
        const U16 s_cs = add_str("System.Runtime.CompilerServices");
        const U16 s_is = add_str("System.Runtime.InteropServices");
        const U16 s_obj = add_str("Object");
        const U16 s_vt = add_str("ValueType");
        const U16 s_span = add_str("Span`1");
        const U16 s_rospan = add_str("ReadOnlySpan`1");
        const U16 s_unsafe = add_str("Unsafe");
        const U16 s_inattr = add_str("InAttribute");
        const U16 s_u128 = add_str("UInt128");
        const U16 s_str = add_str("String");
        const U16 s_get_pin = add_str("GetPinnableReference");
        const U16 s_ns = add_str("Nova.Tests");
        const U16 s_blob8 = add_str("RvaBlob8");
        const U16 s_holder = add_str("RvaHolder");
        const U16 s_holder_cc = add_str("RvaHolderWithCctor");
        const U16 s_cases = add_str("Cases");
        const U16 s_ctor = add_str(".ctor");
        const U16 s_get_len = add_str("get_Length");
        const U16 s_get_item = add_str("get_Item");
        const U16 s_wu = add_str("WriteUnaligned");
        const U16 s_op_div = add_str("op_Division");
        const U16 s_op_exp = add_str("op_Explicit");
        const U16 s_f_good = add_str("GoodRva");
        const U16 s_f_mut = add_str("MutableRva");
        const U16 s_f_cc = add_str("CctorRva");

        // TypeRefs (table 1, ResolutionScope = AssemblyRef 1 -> (1 << 2) | 2 = 6):
        //   1: System.Object
        //   2: System.ValueType
        //   3: System.Span`1
        //   4: System.ReadOnlySpan`1
        //   5: System.Runtime.CompilerServices.Unsafe
        //   6: System.Runtime.InteropServices.InAttribute
        //   7: System.UInt128
        //   8: System.String
        constexpr U32 tr_obj = (1u << 2) | 1u;
        constexpr U32 tr_vt = (2u << 2) | 1u;
        constexpr U32 tr_span = (3u << 2) | 1u;
        constexpr U32 tr_rospan = (4u << 2) | 1u;
        constexpr U32 tr_inattr = (6u << 2) | 1u;
        constexpr U32 tr_u128 = (7u << 2) | 1u;

        // TypeDef 2 = RvaBlob8 -> TypeDefOrRef coded = (2 << 2) | 0 = 8
        constexpr U32 td_blob8 = (2u << 2) | 0u;

        // Helper type signature fragments
        auto mk_gen1 = [&](U32 tdr_coded, U8 elem) {
            std::vector<U8> v{0x15, 0x11};
            append_vec(v, enc_u32(tdr_coded));
            v.push_back(1);
            v.push_back(elem);
            return v;
        };
        const auto ty_span_u32 = mk_gen1(tr_span, 0x09);
        const auto ty_rospan_u8 = mk_gen1(tr_rospan, 0x05);
        const auto ty_span_u8 = mk_gen1(tr_span, 0x05);
        std::vector<U8> ty_u128{0x11};
        append_vec(ty_u128, enc_u32(tr_u128));

        // TypeSpecs (table 0x1b):
        //   1 (0x1b000001): Span<uint32>
        //   2 (0x1b000002): ReadOnlySpan<byte>
        //   3 (0x1b000003): Span<byte>
        const U16 ts1_blob = add_blob(ty_span_u32);
        const U16 ts2_blob = add_blob(ty_rospan_u8);
        const U16 ts3_blob = add_blob(ty_span_u8);

        // Signatures
        const U16 sig_cctor = add_blob({0x00, 0x00, 0x01});
        const U16 sig_i32_i32 = add_blob({0x00, 0x01, 0x08, 0x08});
        std::vector<U8> sig_ret_span_u32_v{0x00, 0x01};
        append_vec(sig_ret_span_u32_v, ty_span_u32);
        sig_ret_span_u32_v.push_back(0x08);
        const U16 sig_ret_span_u32 = add_blob(sig_ret_span_u32_v);
        std::vector<U8> sig_f_blob8_v{0x06, 0x11};
        append_vec(sig_f_blob8_v, enc_u32(td_blob8));
        const U16 sig_f_blob8 = add_blob(sig_f_blob8_v);

        const U16 sig_span_ptr_ctor = add_blob({0x20, 0x02, 0x01, 0x0f, 0x01, 0x08});
        const U16 sig_span_get_len = add_blob({0x20, 0x00, 0x08});
        const U16 sig_span_get_item = add_blob({0x20, 0x01, 0x10, 0x13, 0x00, 0x08});
        std::vector<U8> sig_rospan_get_item_v{0x20, 0x01, 0x1f};
        append_vec(sig_rospan_get_item_v, enc_u32(tr_inattr));
        append_bytes(sig_rospan_get_item_v, {0x10, 0x13, 0x00, 0x08});
        const U16 sig_rospan_get_item = add_blob(sig_rospan_get_item_v);
        const U16 sig_wu_ptr = add_blob({0x10, 0x01, 0x02, 0x01, 0x0f, 0x01, 0x1e, 0x00});
        const U16 sig_wu_ref = add_blob({0x10, 0x01, 0x02, 0x01, 0x10, 0x05, 0x1e, 0x00});
        const U16 sig_u128_ctor = add_blob({0x20, 0x02, 0x01, 0x0b, 0x0b});
        std::vector<U8> sig_u128_div_v{0x00, 0x02};
        append_vec(sig_u128_div_v, ty_u128);
        append_vec(sig_u128_div_v, ty_u128);
        append_vec(sig_u128_div_v, ty_u128);
        const U16 sig_u128_div = add_blob(sig_u128_div_v);
        std::vector<U8> sig_u128_to_i32_v{0x00, 0x01, 0x08};
        append_vec(sig_u128_to_i32_v, ty_u128);
        const U16 sig_u128_to_i32 = add_blob(sig_u128_to_i32_v);
        std::vector<U8> sig_get_pinnable_v{0x20, 0x00, 0x1f};
        append_vec(sig_get_pinnable_v, enc_u32(tr_inattr));
        append_bytes(sig_get_pinnable_v, {0x10, 0x03});
        const U16 sig_get_pinnable = add_blob(sig_get_pinnable_v);

        // MemberRefs (table 0x0a, MemberRefParent: TypeRef=1, TypeSpec=4):
        //   1 (0x0a000001): Span<uint>::.ctor(void*, int32)             parent = (1<<3)|4 = 12
        //   2 (0x0a000002): Span<uint>::get_Length()                    parent = 12
        //   3 (0x0a000003): Span<uint>::get_Item(int32)                 parent = 12
        //   4 (0x0a000004): ReadOnlySpan<byte>::.ctor(void*, int32)     parent = (2<<3)|4 = 20
        //   5 (0x0a000005): ReadOnlySpan<byte>::get_Length()            parent = 20
        //   6 (0x0a000006): ReadOnlySpan<byte>::get_Item(int32)         parent = 20
        //   7 (0x0a000007): Span<byte>::.ctor(void*, int32)             parent = (3<<3)|4 = 28
        //   8 (0x0a000008): Unsafe::WriteUnaligned<T>(void*, T)         parent = (5<<3)|1 = 41
        //   9 (0x0a000009): Unsafe::WriteUnaligned<T>(ref byte, T)      parent = 41
        //  10 (0x0a00000a): UInt128::.ctor(ulong, ulong)                parent = (7<<3)|1 = 57
        //  11 (0x0a00000b): UInt128::op_Division(UInt128, UInt128)      parent = 57
        //  12 (0x0a00000c): UInt128::op_Explicit(UInt128) -> int32      parent = 57
        //  13 (0x0a00000d): String::GetPinnableReference()              parent = (8<<3)|1 = 65
        struct MemberRefRow { U16 parent; U16 name; U16 sig; };
        const std::vector<MemberRefRow> member_refs = {
            {12, s_ctor, sig_span_ptr_ctor},
            {12, s_get_len, sig_span_get_len},
            {12, s_get_item, sig_span_get_item},
            {20, s_ctor, sig_span_ptr_ctor},
            {20, s_get_len, sig_span_get_len},
            {20, s_get_item, sig_rospan_get_item},
            {28, s_ctor, sig_span_ptr_ctor},
            {41, s_wu, sig_wu_ptr},
            {41, s_wu, sig_wu_ref},
            {57, s_ctor, sig_u128_ctor},
            {57, s_op_div, sig_u128_div},
            {57, s_op_exp, sig_u128_to_i32},
            {65, s_get_pin, sig_get_pinnable},
        };
        constexpr U32 mr_span_u32_ctor = 0x0a000001u;
        constexpr U32 mr_span_u32_len = 0x0a000002u;
        constexpr U32 mr_span_u32_item = 0x0a000003u;
        constexpr U32 mr_rospan_u8_ctor = 0x0a000004u;
        constexpr U32 mr_rospan_u8_len = 0x0a000005u;
        constexpr U32 mr_rospan_u8_item = 0x0a000006u;
        constexpr U32 mr_span_u8_ctor = 0x0a000007u;
        constexpr U32 mr_u128_ctor = 0x0a00000au;
        constexpr U32 mr_u128_div = 0x0a00000bu;
        constexpr U32 mr_u128_to_i32 = 0x0a00000cu;
        constexpr U32 mr_str_get_pinnable = 0x0a00000du;

        // MethodSpecs (table 0x2b, MethodDefOrRef: MemberRef=1):
        //   1 (0x2b000001): WriteUnaligned<uint32>(void*, uint32)      (8<<1)|1 = 17
        //   2 (0x2b000002): WriteUnaligned<uint32>(ref byte, uint32)   (9<<1)|1 = 19
        const U16 mspec_u32 = add_blob({0x0a, 0x01, 0x09});
        struct MethodSpecRow { U16 method; U16 inst; };
        const std::vector<MethodSpecRow> method_specs = {
            {17, mspec_u32},
            {19, mspec_u32},
        };
        constexpr U32 ms_wu_ptr_u32 = 0x2b000001u;
        constexpr U32 ms_wu_ref_u32 = 0x2b000002u;

        // StandAloneSigs (table 0x11) for local signatures:
        //   1 (0x11000001): (uint*, Span<uint>, int32, int32)
        //   2 (0x11000002): (byte*, ReadOnlySpan<byte>, int32, int32)
        //   3 (0x11000003): (ReadOnlySpan<byte>)
        //   4 (0x11000004): (Span<byte>)
        //   5 (0x11000005): (pinned char&, ReadOnlySpan<byte>)
        std::vector<U8> loc1{0x07, 4, 0x0f, 0x09};
        append_vec(loc1, ty_span_u32);
        append_bytes(loc1, {0x08, 0x08});
        std::vector<U8> loc2{0x07, 4, 0x0f, 0x05};
        append_vec(loc2, ty_rospan_u8);
        append_bytes(loc2, {0x08, 0x08});
        std::vector<U8> loc3{0x07, 1};
        append_vec(loc3, ty_rospan_u8);
        std::vector<U8> loc4{0x07, 1};
        append_vec(loc4, ty_span_u8);
        std::vector<U8> loc5{0x07, 2, 0x45, 0x10, 0x03};
        append_vec(loc5, ty_rospan_u8);
        const std::vector<U16> standalone_sigs = {
            add_blob(loc1),
            add_blob(loc2),
            add_blob(loc3),
            add_blob(loc4),
            add_blob(loc5),
        };
        constexpr U32 lsig_u32_span = 0x11000001u;
        constexpr U32 lsig_u8_rospan = 0x11000002u;
        constexpr U32 lsig_rospan_u8 = 0x11000003u;
        constexpr U32 lsig_span_u8 = 0x11000004u;
        constexpr U32 lsig_pinned_rva = 0x11000005u;

        // Fields (table 0x04):
        //   1 (0x04000001): RvaHolder::GoodRva         flags = 0x0136 (Public|Static|InitOnly|HasFieldRVA)
        //   2 (0x04000002): RvaHolder::MutableRva      flags = 0x0116 (Public|Static|HasFieldRVA, NO InitOnly!)
        //   3 (0x04000003): RvaHolderWithCctor::CctorRva flags = 0x0136
        struct FieldRow { U16 flags; U16 name; U16 sig; };
        const std::vector<FieldRow> fields = {
            {0x0136u, s_f_good, sig_f_blob8},
            {0x0116u, s_f_mut, sig_f_blob8},
            {0x0136u, s_f_cc, sig_f_blob8},
        };
        constexpr U32 f_good_rva = 0x04000001u;
        constexpr U32 f_mut_rva = 0x04000002u;
        constexpr U32 f_cctor_rva = 0x04000003u;

        // Helper to build a fat method body blob in our .text code region (starts at RVA 0x2080, file 0x280).
        std::vector<U8> code_area;
        constexpr U32 code_base_rva = 0x2080u;
        constexpr U32 rva_data_rva = 0x2060u;  // 8-byte aligned RVA data {10,20,30,40,50,60,70,80} at file 0x260

        auto emit_body = [&](const std::vector<U8>& il, U32 local_sig, U16 max_stack = 8) -> U32 {
            while (code_area.size() % 4) code_area.push_back(0);
            const U32 rva = code_base_rva + static_cast<U32>(code_area.size());
            // Fat header (12 bytes): Flags = 0x3013 (FatFormat=3, InitLocals=0x10, HeaderSize=3<<12)
            const U16 hdr_flags = local_sig ? 0x3013u : 0x3003u;
            code_area.push_back(static_cast<U8>(hdr_flags & 0xffu));
            code_area.push_back(static_cast<U8>(hdr_flags >> 8));
            code_area.push_back(static_cast<U8>(max_stack & 0xffu));
            code_area.push_back(static_cast<U8>(max_stack >> 8));
            append_u32(code_area, static_cast<U32>(il.size()));
            append_u32(code_area, local_sig);
            append_vec(code_area, il);
            return rva;
        };

        // Helper IL builders for our scoped uint[4] buffer (writes 100, 200, 300, 400 at +0, +4, +8, +12).
        auto build_u32_scoped_il = [&](int write_mode, bool shape5b, bool return_len_only,
                                       int neg_mode = 0) -> std::vector<U8> {
            std::vector<U8> il;
            if (return_len_only && neg_mode == 0) {
                // Guard len >= 0 before localloc so Span<uint>::.ctor's negative-length
                // throw arm folds away on Default R0..R8 while len > 4 still triggers BadArgument!
                // ldarg.0; ldc.i4.0; bge.s +2; ldc.i4.m1; ret
                append_bytes(il, {0x02, 0x16, 0x2f, 0x02, 0x15, 0x2a});
            }
            // Allocate 16 bytes (or Shape 5b: 4 * sizeof(uint)) -> stloc.0
            if (shape5b) {
                // ldc.i4.4; conv.u; ldc.i4.4; mul.ovf.un; localloc; stloc.0
                append_bytes(il, {0x1a, 0xe0, 0x1a, 0xd9, 0xfe, 0x0f, 0x0a});
            } else {
                // ldc.i4.s 16; conv.u; localloc; stloc.0
                append_bytes(il, {0x1f, 16, 0xe0, 0xfe, 0x0f, 0x0a});
            }
            if (neg_mode == 5) {
                // Double store to local 0
                append_bytes(il, {0x06, 0x0a});
            }
            if (neg_mode == 4) {
                // Address-taken local 0 (`ldloca.s 0; pop`)
                append_bytes(il, {0x12, 0x00, 0x26});
            }
            if (neg_mode == 6) {
                // Branch landing inside [localloc .. ctor]
                append_bytes(il, {0x2b, 0x00});  // br.s +0 (target is next instruction!)
            }
            auto emit_write = [&](int slot_i, int val) {
                // Push base pointer + offset
                il.push_back(0x06);  // ldloc.0
                if (slot_i == 1) {
                    const U8 off_op = (neg_mode == 2) ? 0x18 : 0x1a;  // +2 (misaligned) vs +4
                    append_bytes(il, {off_op, 0x58});
                } else if (slot_i == 2) {
                    // + (nint)2 * 4
                    append_bytes(il, {0x18, 0xd3, 0x1a, 0x5a, 0x58});
                } else if (slot_i == 3) {
                    // + (nint)3 * 4 (or +4*4 = +16 OOB if neg_mode == 1)
                    const U8 idx_op = (neg_mode == 1) ? 0x1a : 0x19;
                    append_bytes(il, {idx_op, 0xd3, 0x1a, 0x5a, 0x58});
                }
                // Push i32 constant `val`
                il.push_back(0x20);
                append_u32(il, static_cast<U32>(val));
                if (write_mode == 0) {
                    il.push_back(0x54);  // stind.i4
                } else {
                    il.push_back(0x28);  // call WriteUnaligned<uint>
                    append_u32(il, write_mode == 1 ? ms_wu_ptr_u32 : ms_wu_ref_u32);
                }
            };
            emit_write(0, 100);
            emit_write(1, 200);
            emit_write(2, 300);
            emit_write(3, 400);

            if (neg_mode == 7) {
                // newobj Span<uint>::.ctor(void*, int32); ret (illegal escape of local span!)
                append_bytes(il, {0x06, 0x02, 0x73});
                append_u32(il, mr_span_u32_ctor);
                il.push_back(0x2a);
                return il;
            }

            // ldloca.s 1; ldloc.0; ldarg.0; call Span<uint>::.ctor(void*, int32)
            append_bytes(il, {0x12, 0x01, 0x06, 0x02, 0x28});
            append_u32(il, mr_span_u32_ctor);

            if (neg_mode == 3) {
                // Post-ctor reuse of local 0 (`ldloc.0; pop`)
                append_bytes(il, {0x06, 0x26});
            }

            if (return_len_only) {
                // ldloca.s 1; call Span<uint>::get_Length; ret
                append_bytes(il, {0x12, 0x01, 0x28});
                append_u32(il, mr_span_u32_len);
                il.push_back(0x2a);
                return il;
            }

            // sum = 0 (loc 2); i = 0 (loc 3); while (i < span.Length) { sum += span[i]; i++; } return sum;
            append_bytes(il, {0x16, 0x0c, 0x16, 0x0d});  // ldc.i4.0; stloc.2; ldc.i4.0; stloc.3
            const auto loop_hdr = static_cast<U32>(il.size());
            // br.s <cond> (placeholder 0)
            append_bytes(il, {0x2b, 0x00});
            const auto body_start = static_cast<U32>(il.size());
            // sum = sum + (int32)span[i]
            append_bytes(il, {0x08, 0x12, 0x01, 0x09, 0x28});
            append_u32(il, mr_span_u32_item);
            append_bytes(il, {0x4b, 0x58, 0x0c});  // ldind.u4; add; stloc.2
            // i = i + 1
            append_bytes(il, {0x09, 0x17, 0x58, 0x0d});
            const auto cond_start = static_cast<U32>(il.size());
            il[loop_hdr + 1] = static_cast<U8>(cond_start - body_start);
            // ldloc.3; ldloca.s 1; call Span<uint>::get_Length; blt.s body_start
            append_bytes(il, {0x09, 0x12, 0x01, 0x28});
            append_u32(il, mr_span_u32_len);
            const auto after_blt = static_cast<U32>(il.size() + 2);
            const auto rel = static_cast<std::int8_t>(static_cast<std::int32_t>(body_start) -
                                                      static_cast<std::int32_t>(after_blt));
            append_bytes(il, {0x32, static_cast<U8>(rel)});
            append_bytes(il, {0x08, 0x2a});  // ldloc.2; ret
            return il;
        };

        // Scoped byte* localloc(8) -> newobj ReadOnlySpan<byte>::.ctor(void*, int32) -> sum
        auto build_u8_newobj_il = [&]() -> std::vector<U8> {
            std::vector<U8> il;
            // ldc.i4.8; conv.u; localloc; stloc.0
            append_bytes(il, {0x1e, 0xe0, 0xfe, 0x0f, 0x0a});
            // p[0]=1, p[1]=2, p[5]=3, p[7]=4 (untouched slots stay 0)
            append_bytes(il, {0x06, 0x17, 0x52});              // +0 = 1
            append_bytes(il, {0x06, 0x17, 0x58, 0x18, 0x52});  // +1 = 2
            append_bytes(il, {0x06, 0x1b, 0x58, 0x19, 0x52});  // +5 = 3
            append_bytes(il, {0x06, 0x1d, 0x58, 0x1a, 0x52});  // +7 = 4
            // ldloc.0; ldarg.0; newobj ReadOnlySpan<byte>::.ctor(void*, int32); stloc.1
            append_bytes(il, {0x06, 0x02, 0x73});
            append_u32(il, mr_rospan_u8_ctor);
            il.push_back(0x0b);  // stloc.1
            // sum = 0; i = 0; while (i < ros.Length) { sum += ros[i]; i++; } return sum;
            append_bytes(il, {0x16, 0x0c, 0x16, 0x0d});
            const auto loop_hdr = static_cast<U32>(il.size());
            append_bytes(il, {0x2b, 0x00});
            const auto body_start = static_cast<U32>(il.size());
            append_bytes(il, {0x08, 0x12, 0x01, 0x09, 0x28});
            append_u32(il, mr_rospan_u8_item);
            append_bytes(il, {0x47, 0x58, 0x0c});  // ldind.u1; add; stloc.2
            append_bytes(il, {0x09, 0x17, 0x58, 0x0d});
            const auto cond_start = static_cast<U32>(il.size());
            il[loop_hdr + 1] = static_cast<U8>(cond_start - body_start);
            append_bytes(il, {0x09, 0x12, 0x01, 0x28});
            append_u32(il, mr_rospan_u8_len);
            const auto after_blt = static_cast<U32>(il.size() + 2);
            const auto rel = static_cast<std::int8_t>(static_cast<std::int32_t>(body_start) -
                                                      static_cast<std::int32_t>(after_blt));
            append_bytes(il, {0x32, static_cast<U8>(rel)});
            append_bytes(il, {0x08, 0x2a});
            return il;
        };

        // 4-op in-place local RVA span IL builder
        auto build_rva_inplace_il = [&](U32 field_tok, std::int32_t len, bool read_item,
                                        bool use_mutable_span_ctor, bool branch_to_ldsflda) -> std::vector<U8> {
            std::vector<U8> il;
            if (branch_to_ldsflda) {
                // br.s +2 -> jumps directly onto ldsflda (skipping ldloca.s 0)
                append_bytes(il, {0x2b, 0x02});
            }
            // ldloca.s 0; ldsflda <field>; ldc.i4 <len>; call (ReadOnly)Span<byte>::.ctor(void*, int32)
            append_bytes(il, {0x12, 0x00, 0x7f});
            append_u32(il, field_tok);
            il.push_back(0x20);
            append_u32(il, static_cast<U32>(len));
            il.push_back(0x28);
            append_u32(il, use_mutable_span_ctor ? mr_span_u8_ctor : mr_rospan_u8_ctor);
            if (read_item) {
                // ldloca.s 0; ldarg.0; call ReadOnlySpan<byte>::get_Item; ldind.u1; ret
                append_bytes(il, {0x12, 0x00, 0x02, 0x28});
                append_u32(il, mr_rospan_u8_item);
                append_bytes(il, {0x47, 0x2a});
            } else {
                // ldloca.s 0; call ReadOnlySpan<byte>::get_Length; ret
                append_bytes(il, {0x12, 0x00, 0x28});
                append_u32(il, mr_rospan_u8_len);
                il.push_back(0x2a);
            }
            return il;
        };

        // CallCoreUInt128DivSlow(int32 scale):
        //   num = new UInt128(upper = (ulong)(uint)scale * 1000000000UL + 7UL, lower = 0x123456789abcdef0UL)
        //   den = new UInt128(upper = 3UL, lower = 0x5555555555555555UL)
        //   q = UInt128.op_Division(num, den)   // BOTH upper != 0 -> MUST enter 0x060029BA DivideSlow!
        //   return (int32)q                     // op_Explicit(UInt128) -> int32
        auto build_u128_div_slow_il = [&]() -> std::vector<U8> {
            std::vector<U8> il;
            // num.upper = (ulong)(uint)arg0 * 1000000000UL + 7UL
            append_bytes(il, {0x02, 0x6e});  // ldarg.0; conv.u8
            il.push_back(0x21);  // ldc.i8 1000000000ULL
            append_u32(il, 1000000000u);
            append_u32(il, 0u);
            il.push_back(0x5a);  // mul
            append_bytes(il, {0x1d, 0x6e, 0x58});  // ldc.i4.7; conv.u8; add
            // num.lower = 0x123456789abcdef0ULL
            il.push_back(0x21);
            append_u32(il, 0x9abcdef0u);
            append_u32(il, 0x12345678u);
            il.push_back(0x73);  // newobj UInt128::.ctor(ulong, ulong)
            append_u32(il, mr_u128_ctor);
            // den.upper = 3UL
            append_bytes(il, {0x19, 0x6e});
            // den.lower = 0x5555555555555555ULL
            il.push_back(0x21);
            append_u32(il, 0x55555555u);
            append_u32(il, 0x55555555u);
            il.push_back(0x73);  // newobj UInt128::.ctor(ulong, ulong)
            append_u32(il, mr_u128_ctor);
            // call UInt128::op_Division
            il.push_back(0x28);
            append_u32(il, mr_u128_div);
            // call UInt128::op_Explicit(UInt128) -> int32; ret
            il.push_back(0x28);
            append_u32(il, mr_u128_to_i32);
            il.push_back(0x2a);
            return il;
        };

        struct MethodRow { U32 rva; U16 impl; U16 flags; U16 name; U16 sig; U16 param; };
        std::vector<MethodRow> methods;
        auto add_method = [&](U16 flags, const char* name, U16 sig, const std::vector<U8>& il,
                              U32 lsig) -> U32 {
            const U32 rva = emit_body(il, lsig);
            const U32 tok = 0x06000000u | static_cast<U32>(methods.size() + 1);
            methods.push_back({rva, 0, flags, add_str(name), sig, 1});
            return tok;
        };

        // Type 1: <Module>
        // Type 2: RvaBlob8 (value struct, ExplicitLayout | Sealed, 0 fields, ClassLayout pack=1 size=8)
        // Type 3: RvaHolder (fields 1..2, 0 methods)
        // Type 4: RvaHolderWithCctor (field 3, method 1 = .cctor)
        // Type 5: Cases (methods 2..N)
        struct TypeRow { U32 flags; U16 name; U16 ns; U16 extends; U16 flist; U16 mlist; };
        std::vector<TypeRow> types;
        types.push_back({0x00000000u, add_str("<Module>"), 0, 0, 1, 1});
        types.push_back({0x00000111u, s_blob8, s_ns, static_cast<U16>(tr_vt), 1, 1});
        types.push_back({0x00100181u, s_holder, s_ns, static_cast<U16>(tr_obj), 1, 1});
        types.push_back({0x00100181u, s_holder_cc, s_ns, static_cast<U16>(tr_obj), 3, 1});
        // Method 1: RvaHolderWithCctor::.cctor (`ret`)
        (void)add_method(0x1891u, ".cctor", sig_cctor, {0x2a}, 0);
        // Type 5: Cases
        types.push_back({0x00100181u, s_cases, s_ns, static_cast<U16>(tr_obj), 4, 2});

        constexpr U16 m_pub_stat = 0x0096u;
        m_scoped_stind_len = add_method(m_pub_stat, "ScopedStindLen", sig_i32_i32,
                                        build_u32_scoped_il(0, false, true, 0), lsig_u32_span);
        m_scoped_stind_sum = add_method(m_pub_stat, "ScopedStindSum", sig_i32_i32,
                                        build_u32_scoped_il(0, false, false, 0), lsig_u32_span);
        m_scoped_wu_ptr_sum = add_method(m_pub_stat, "ScopedWuPtrSum", sig_i32_i32,
                                         build_u32_scoped_il(1, false, false, 0), lsig_u32_span);
        m_scoped_wu_ref_sum = add_method(m_pub_stat, "ScopedWuRefSum", sig_i32_i32,
                                         build_u32_scoped_il(2, false, false, 0), lsig_u32_span);
        m_scoped_byte_newobj_sum = add_method(m_pub_stat, "ScopedByteNewObjSum", sig_i32_i32,
                                              build_u8_newobj_il(), lsig_u8_rospan);
        m_scoped_shape5b_sum = add_method(m_pub_stat, "ScopedShape5bSum", sig_i32_i32,
                                          build_u32_scoped_il(0, true, false, 0), lsig_u32_span);

        m_neg_oob_write = add_method(m_pub_stat, "NegOobWrite", sig_i32_i32,
                                     build_u32_scoped_il(0, false, true, 1), lsig_u32_span);
        m_neg_misaligned_write = add_method(m_pub_stat, "NegMisalignedWrite", sig_i32_i32,
                                            build_u32_scoped_il(0, false, true, 2), lsig_u32_span);
        m_neg_post_ctor_reuse = add_method(m_pub_stat, "NegPostCtorReuse", sig_i32_i32,
                                           build_u32_scoped_il(0, false, true, 3), lsig_u32_span);
        m_neg_address_taken = add_method(m_pub_stat, "NegAddressTaken", sig_i32_i32,
                                         build_u32_scoped_il(0, false, true, 4), lsig_u32_span);
        m_neg_double_store = add_method(m_pub_stat, "NegDoubleStore", sig_i32_i32,
                                        build_u32_scoped_il(0, false, true, 5), lsig_u32_span);
        m_neg_branch_window = add_method(m_pub_stat, "NegBranchWindow", sig_i32_i32,
                                         build_u32_scoped_il(0, false, true, 6), lsig_u32_span);
        m_neg_return_local_span = add_method(m_pub_stat, "NegReturnLocalSpan", sig_ret_span_u32,
                                             build_u32_scoped_il(0, false, true, 7), lsig_u32_span);

        m_rva_inplace_len = add_method(m_pub_stat, "RvaInPlaceLen", sig_i32_i32,
                                       build_rva_inplace_il(f_good_rva, 8, false, false, false), lsig_rospan_u8);
        m_rva_inplace_read = add_method(m_pub_stat, "RvaInPlaceRead", sig_i32_i32,
                                        build_rva_inplace_il(f_good_rva, 8, true, false, false), lsig_rospan_u8);
        m_neg_rva_mutable = add_method(m_pub_stat, "NegRvaMutable", sig_i32_i32,
                                       build_rva_inplace_il(f_mut_rva, 8, false, false, false), lsig_rospan_u8);
        m_neg_rva_oversized = add_method(m_pub_stat, "NegRvaOversized", sig_i32_i32,
                                         build_rva_inplace_il(f_good_rva, 9, false, false, false), lsig_rospan_u8);
        m_neg_rva_negative = add_method(m_pub_stat, "NegRvaNegative", sig_i32_i32,
                                        build_rva_inplace_il(f_good_rva, -1, false, false, false), lsig_rospan_u8);
        m_neg_rva_bad_local = add_method(m_pub_stat, "NegRvaBadLocal", sig_i32_i32,
                                         build_rva_inplace_il(f_good_rva, 8, false, true, false), lsig_span_u8);
        m_neg_rva_owner_cctor = add_method(m_pub_stat, "NegRvaOwnerCctor", sig_i32_i32,
                                           build_rva_inplace_il(f_cctor_rva, 8, false, false, false), lsig_rospan_u8);
        m_neg_rva_branch_ldsflda = add_method(m_pub_stat, "NegRvaBranchLdsflda", sig_i32_i32,
                                              build_rva_inplace_il(f_good_rva, 8, false, false, true), lsig_rospan_u8);
        m_call_u128_div_slow = add_method(m_pub_stat, "CallU128DivSlow", sig_i32_i32,
                                          build_u128_div_slow_il(), 0);

        // DEFECT-1 (#870) regressions: Shape 5 localloc (both stind and WriteUnaligned) inside
        // a branch pruned by constant folding from caller `EntryDead*` passing `0`.
        auto build_dead_branch_helper_il = [&](bool use_wu) -> std::vector<U8> {
            std::vector<U8> il;
            // if (arg0 == 0) goto ret7;
            append_bytes(il, {0x02, 0x2c, 0x00});  // ldarg.0; brfalse.s <patch>
            const auto branch_end = static_cast<U32>(il.size());
            // ldc.i4.s 16; conv.u; localloc; stloc.0
            append_bytes(il, {0x1f, 16, 0xe0, 0xfe, 0x0f, 0x0a});
            // Write 42 at +0 via stind.i4 or WriteUnaligned<uint>(ref byte, uint)
            append_bytes(il, {0x06, 0x1f, 42});
            if (use_wu) {
                il.push_back(0x28);
                append_u32(il, ms_wu_ref_u32);
            } else {
                il.push_back(0x54);  // stind.i4
            }
            // ldloca.s 1; ldloc.0; ldc.i4.4; call Span<uint>::.ctor(void*, int32)
            append_bytes(il, {0x12, 0x01, 0x06, 0x1a, 0x28});
            append_u32(il, mr_span_u32_ctor);
            // ldloca.s 1; call Span<uint>::get_Length; ret
            append_bytes(il, {0x12, 0x01, 0x28});
            append_u32(il, mr_span_u32_len);
            il.push_back(0x2a);
            const auto ret7_off = static_cast<U32>(il.size());
            il[branch_end - 1] = static_cast<U8>(ret7_off - branch_end);
            // return 7;
            append_bytes(il, {0x1d, 0x2a});  // ldc.i4.7; ret
            return il;
        };
        auto build_call_zero_il = [&](U32 callee_tok) -> std::vector<U8> {
            std::vector<U8> il{0x16, 0x28};  // ldc.i4.0; call <callee>; ret
            append_u32(il, callee_tok);
            il.push_back(0x2a);
            return il;
        };
        m_helper_dead_stind = add_method(m_pub_stat, "HelperDeadStind", sig_i32_i32,
                                         build_dead_branch_helper_il(false), lsig_u32_span);
        m_entry_dead_stind = add_method(m_pub_stat, "EntryDeadStind", sig_i32_i32,
                                        build_call_zero_il(m_helper_dead_stind), 0);
        m_helper_dead_wu = add_method(m_pub_stat, "HelperDeadWu", sig_i32_i32,
                                      build_dead_branch_helper_il(true), lsig_u32_span);
        m_entry_dead_wu = add_method(m_pub_stat, "EntryDeadWu", sig_i32_i32,
                                     build_call_zero_il(m_helper_dead_wu), 0);

        // DEFECT-2 (#870) regression: PinnedStringView (`pinned char&` local 0) composed with
        // 4-op in-place local RVA ReadOnlySpan<byte> (local 1) in the same method.
        auto build_pinned_string_rva_il = [&]() -> std::vector<U8> {
            std::vector<U8> il;
            // ldstr "AB" (0x70000001); call String::GetPinnableReference; stloc.0
            il.push_back(0x72);
            append_u32(il, 0x70000001u);
            il.push_back(0x28);
            append_u32(il, mr_str_get_pinnable);
            il.push_back(0x0a);  // stloc.0
            // ldloca.s 1; ldsflda GoodRva; ldc.i4.8; call ReadOnlySpan<byte>::.ctor(void*, int32)
            append_bytes(il, {0x12, 0x01, 0x7f});
            append_u32(il, f_good_rva);
            append_bytes(il, {0x1e, 0x28});
            append_u32(il, mr_rospan_u8_ctor);
            // return (int32)(*p) + ros.Length   (65 + 8 = 73)
            append_bytes(il, {0x06, 0xe0, 0x49, 0x12, 0x01, 0x28});  // ldloc.0; conv.u; ldind.u2; ldloca.s 1; call get_Length
            append_u32(il, mr_rospan_u8_len);
            append_bytes(il, {0x58, 0x2a});  // add; ret
            return il;
        };
        m_pinned_string_rva = add_method(m_pub_stat, "PinnedStringRva", sig_i32_i32,
                                         build_pinned_string_rva_il(), lsig_pinned_rva);

        // Build BSJB metadata root
        std::vector<U8> md;
        auto put = [&](U32 pos, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) md[pos + i] = static_cast<U8>(val >> (8 * i));
        };
        auto app = [&](U32 val, U32 width = 4) {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + width);
            put(pos, val, width);
        };
        auto app64 = [&](U64 val) {
            app(static_cast<U32>(val), 4);
            app(static_cast<U32>(val >> 32), 4);
        };
        auto align4 = [&] { while (md.size() % 4) md.push_back(0); };

        md.resize(28, 0);
        put(0, 0x424a5342u);  // BSJB
        put(4, 1, 2);
        put(6, 1, 2);
        put(12, 8);
        md[16] = 'v'; md[17] = '4'; md[18] = '.'; md[19] = '0';
        put(26, 5, 2);

        auto add_stream_hdr = [&](const char* name) -> U32 {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + 8, 0);
            while (*name) md.push_back(static_cast<U8>(*name++));
            md.push_back(0);
            align4();
            return pos;
        };
        const U32 h_til = add_stream_hdr("#~");
        const U32 h_str = add_stream_hdr("#Strings");
        const U32 h_blb = add_stream_hdr("#Blob");
        const U32 h_gds = add_stream_hdr("#GUID");
        const U32 h_us = add_stream_hdr("#US");
        auto close_stream = [&](U32 hdr, U32 start) {
            align4();
            put(hdr, start);
            put(hdr + 4, static_cast<U32>(md.size()) - start);
        };

        // #~ stream with tables:
        //   0 Module, 1 TypeRef, 2 TypeDef, 4 Field, 6 MethodDef, 10 MemberRef,
        //   15 ClassLayout, 17 StandAloneSig, 27 TypeSpec, 29 FieldRVA,
        //   32 Assembly, 35 AssemblyRef, 43 MethodSpec.
        const U32 til_start = static_cast<U32>(md.size());
        app(0, 4);
        app(0x01000002u, 4);
        constexpr U64 valid_mask = (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) |
                                   (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 10) |
                                   (U64{1} << 15) | (U64{1} << 17) | (U64{1} << 27) |
                                   (U64{1} << 29) | (U64{1} << 32) | (U64{1} << 35) |
                                   (U64{1} << 43);
        app64(valid_mask);
        app64(0);
        app(1);                                          // 0: Module
        app(8);                                          // 1: TypeRef
        app(static_cast<U32>(types.size()));             // 2: TypeDef
        app(static_cast<U32>(fields.size()));            // 4: Field
        app(static_cast<U32>(methods.size()));           // 6: MethodDef
        app(static_cast<U32>(member_refs.size()));       // 10: MemberRef
        app(1);                                          // 15: ClassLayout
        app(static_cast<U32>(standalone_sigs.size()));   // 17: StandAloneSig
        app(3);                                          // 27: TypeSpec
        app(3);                                          // 29: FieldRVA
        app(1);                                          // 32: Assembly
        app(1);                                          // 35: AssemblyRef
        app(static_cast<U32>(method_specs.size()));      // 43: MethodSpec

        // 0: Module
        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        // 1: TypeRef
        app(6, 2); app(s_obj, 2); app(s_sys, 2);
        app(6, 2); app(s_vt, 2); app(s_sys, 2);
        app(6, 2); app(s_span, 2); app(s_sys, 2);
        app(6, 2); app(s_rospan, 2); app(s_sys, 2);
        app(6, 2); app(s_unsafe, 2); app(s_cs, 2);
        app(6, 2); app(s_inattr, 2); app(s_is, 2);
        app(6, 2); app(s_u128, 2); app(s_sys, 2);
        app(6, 2); app(s_str, 2); app(s_sys, 2);
        // 2: TypeDef
        for (const auto& t : types) {
            app(t.flags, 4); app(t.name, 2); app(t.ns, 2);
            app(t.extends, 2); app(t.flist, 2); app(t.mlist, 2);
        }
        // 4: Field
        for (const auto& f : fields) {
            app(f.flags, 2); app(f.name, 2); app(f.sig, 2);
        }
        // 6: MethodDef
        for (const auto& m : methods) {
            app(m.rva, 4); app(m.impl, 2); app(m.flags, 2);
            app(m.name, 2); app(m.sig, 2); app(m.param, 2);
        }
        // 10: MemberRef
        for (const auto& r : member_refs) {
            app(r.parent, 2); app(r.name, 2); app(r.sig, 2);
        }
        // 15: ClassLayout (RvaBlob8 = TypeDef 2, pack = 1, size = 8)
        app(1, 2); app(8, 4); app(2, 2);
        // 17: StandAloneSig
        for (const auto sig : standalone_sigs) app(sig, 2);
        // 27: TypeSpec
        app(ts1_blob, 2); app(ts2_blob, 2); app(ts3_blob, 2);
        // 29: FieldRVA (all 3 RVA fields point to {10,20,30,40,50,60,70,80} at rva_data_rva)
        app(rva_data_rva, 4); app(1, 2);
        app(rva_data_rva, 4); app(2, 2);
        app(rva_data_rva, 4); app(3, 2);
        // 32: Assembly
        app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
        app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
        // 35: AssemblyRef (System.Private.CoreLib)
        app(core_maj, 2); app(core_min, 2); app(core_bld, 2); app(core_rev, 2);
        app(core_flags, 4); app(b_core_pk, 2); app(s_core, 2); app(0, 2); app(0, 2);
        // 43: MethodSpec
        for (const auto& ms : method_specs) {
            app(ms.method, 2); app(ms.inst, 2);
        }
        close_stream(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close_stream(h_str, str_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close_stream(h_blb, blb_start);

        const U32 guid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x70 + i));
        close_stream(h_gds, guid_start);

        const U32 us_start = static_cast<U32>(md.size());
        // #US stream: 0x00 sentinel + token 0x70000001 = "AB" (len=5: 'A',0,'B',0,0)
        append_bytes(md, {0x00, 0x05, 0x41, 0x00, 0x42, 0x00, 0x00});
        close_stream(h_us, us_start);

        // Layout PE32 image with 0x4000-byte .text section:
        //   0x200 (RVA 0x2000): CLI header (72 B)
        //   0x260 (RVA 0x2060): RVA static data {10, 20, 30, 40, 50, 60, 70, 80}
        //   0x280 (RVA 0x2080): Method bodies (up to 0x1580 B)
        //   0x1800 (RVA 0x3600): Metadata root (up to 0x2800 B)
        check(code_area.size() <= 0x1580, "synthetic IL code area overflow");
        check(md.size() <= 0x2800, "synthetic metadata overflow");
        pe.assign(0x4200, 0);
        auto w = [&](U32 off, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) pe[off + i] = static_cast<U8>(val >> (8 * i));
        };
        w(0, 0x5a4du, 2);
        w(60, 0x80u, 4);
        w(0x80, 0x4550u, 4);
        w(0x84, 0x014cu, 2);
        w(0x86, 1, 2);
        w(0x94, 224, 2);
        w(0x96, 0x2002u, 2);
        constexpr U32 opt = 0x98;
        w(opt + 0, 0x010bu, 2);
        w(opt + 32, 0x2000u, 4);
        w(opt + 36, 0x0200u, 4);
        w(opt + 56, 0x6000u, 4);
        w(opt + 60, 0x0200u, 4);
        w(opt + 92, 16, 4);
        w(opt + 96 + 14 * 8, 0x2000u, 4);
        w(opt + 96 + 14 * 8 + 4, 72, 4);
        constexpr U32 sec = opt + 224;
        std::memcpy(pe.data() + sec, ".text", 5);
        w(sec + 8, 0x4000u, 4);
        w(sec + 12, 0x2000u, 4);
        w(sec + 16, 0x4000u, 4);
        w(sec + 20, 0x0200u, 4);
        w(sec + 36, 0x60000020u, 4);
        constexpr U32 cli = 0x200;
        w(cli + 0, 72, 4);
        w(cli + 4, 2, 2);
        w(cli + 6, 5, 2);
        w(cli + 8, 0x3600u, 4);
        w(cli + 12, static_cast<U32>(md.size()), 4);
        w(cli + 16, 1, 4);

        constexpr U8 rva_payload[8] = {10, 20, 30, 40, 50, 60, 70, 80};
        std::memcpy(pe.data() + 0x260, rva_payload, sizeof(rva_payload));
        std::memcpy(pe.data() + 0x280, code_area.data(), code_area.size());
        std::memcpy(pe.data() + 0x1800, md.data(), md.size());
    }
};

// Exact 128-bit unsigned division reference for CallU128DivSlow verification.
std::int32_t ref_u128_div_low32(std::int32_t scale) {
    const U64 num_hi = static_cast<U64>(static_cast<U32>(scale)) * 1000000000ULL + 7ULL;
    const U64 num_lo = 0x123456789abcdef0ULL;
    const U64 den_hi = 3ULL;
    const U64 den_lo = 0x5555555555555555ULL;
    U64 q_hi = 0, q_lo = 0, r_hi = 0, r_lo = 0;
    for (int bit = 127; bit >= 0; --bit) {
        r_hi = (r_hi << 1) | (r_lo >> 63);
        r_lo <<= 1;
        const U64 cur = bit >= 64 ? ((num_hi >> (bit - 64)) & 1ULL) : ((num_lo >> bit) & 1ULL);
        r_lo |= cur;
        if (r_hi > den_hi || (r_hi == den_hi && r_lo >= den_lo)) {
            const U64 borrow = r_lo < den_lo ? 1ULL : 0ULL;
            r_lo -= den_lo;
            r_hi -= den_hi + borrow;
            if (bit >= 64) q_hi |= (1ULL << (bit - 64));
            else q_lo |= (1ULL << bit);
        }
    }
    (void)q_hi;
    return static_cast<std::int32_t>(static_cast<U32>(q_lo));
}

struct TraceDivSlow {
    Index target_method = 0;
    Index hits = 0;
};

void trace_div_slow(void* user, U32 method, U32, U32) noexcept {
    auto& t = *static_cast<TraceDivSlow*>(user);
    if (method == t.target_method) ++t.hits;
}

struct StubFinalizerRuntime final : runtime::FinalizerRuntime {
    vm::ManagedHeap& heap;
    vm::StaticState& state;
    StubFinalizerRuntime(vm::ManagedHeap& h, vm::StaticState& s) : heap(h), state(s) {}
    types::MethodId approved_finalizer(types::TypeId) const noexcept override { return 0; }
    void suppress_finalize(gc::ObjectRef) override {
        throw Failure{Error::Unsupported, "unexpected suppress_finalize"};
    }
    void reregister_finalize(gc::ObjectRef) override {
        throw Failure{Error::Unsupported, "unexpected reregister_finalize"};
    }
    gc::CollectionStats collect(const runtime::ManagedStop& stop) override {
        std::vector<gc::ObjectRef> extra;
        if (stop.temporary.address) extra.push_back(stop.temporary);
        stop.exceptions.visit_roots([&](std::uintptr_t addr, std::uint64_t gen) {
            extra.push_back({addr, gen});
        });
        return heap.collect(state, stop.values, extra.data(), extra.size());
    }
    void wait_for_pending_finalizers(const runtime::ManagedStop&, std::uint64_t, bool,
                                     std::uint64_t&) override {
        throw Failure{Error::Unsupported, "unexpected wait_for_pending_finalizers"};
    }
    void check_active_finalizer(const gc::FinalizerWork&) const override {
        throw Failure{Error::Unsupported, "unexpected check_active_finalizer"};
    }
};

struct StubTracingRuntime final : runtime::TracingRuntime {
    void execute_service(runtime::TracingCallContext&) override {
        throw Failure{Error::Unsupported, "unexpected tracing service call"};
    }
    void unwind_init_scopes(std::uint32_t) noexcept override {}
    bool has_tracing_state() const noexcept override { return false; }
};

void run_synthetic_suite(const std::vector<U8>& core_buf) {
    const loader::FrameworkInput core(view(core_buf), "win-x64", loader::FrameworkRole::CoreLib);
    const SyntheticFixture fx(core.image());
    const metadata::CliImage user(view(fx.pe));
    const types::BindingScope scope({&user, &core.image()}, {&core});
    types::InstantiationTable table(scope);

    auto run_exec = [&](U32 tok, std::int32_t arg, bool use_rk, bool stress,
                        runtime::CallStatus& status_out, TraceDivSlow* trace_ctx = nullptr) -> std::int32_t {
        const auto entry = table.entry({0, tok});
        const auto plan = use_rk ? plan_rk(table, entry) : prepare::plan_managed(table, entry);
        verify_plan_encode(table, plan);
        vm::StaticState statics;
        const auto prog = use_rk ? runtime::compile_lifetime(plan, statics, true)
                                 : runtime::compile_calls(plan, statics);
        types::LayoutTable layouts(table);
        vm::ManagedHeap heap(table, layouts);
        runtime::ManagedServices services{table, layouts, heap, stress};
        StubFinalizerRuntime stub_fin(heap, statics);
        StubTracingRuntime stub_trace;
        if (use_rk) {
            services.finalizers = &stub_fin;
            services.tracing = &stub_trace;
        }
        interp::Execution exec{5000000};
        if (trace_ctx) {
            exec.user = trace_ctx;
            exec.method_trace = trace_div_slow;
        }
        status_out = {};
        return runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status_out, &services);
    };

    // 1. Design A: Default R0..R8 execution + runtime bounds guard (`len > N` -> Error::BadArgument!).
    {
        for (bool stress : {false, true}) {
            runtime::CallStatus st{};
            check(run_exec(fx.m_scoped_stind_len, 0, false, stress, st) == 0 && !st.faulted,
                  "ScopedStindLen(0) mismatch");
            check(run_exec(fx.m_scoped_stind_len, 4, false, stress, st) == 4 && !st.faulted,
                  "ScopedStindLen(4) mismatch");
            if (stress) check(st.stress_collections > 0, "expected GC stress collections");
        }
        runtime::CallStatus st{};
        rejects_runtime([&] { (void)run_exec(fx.m_scoped_stind_len, 5, false, false, st); }, Error::BadArgument);
        // Negative len: CoreLib Span<T>::.ctor throws ArgumentOutOfRangeException (Error::ManagedException).
        rejects_runtime([&] { (void)run_exec(fx.m_scoped_stind_sum, -1, true, false, st); },
                        Error::ManagedException);
    }

    // 2. Design A: Full element-read verification across stind.i4, WriteUnaligned(void*),
    //    WriteUnaligned(ref byte), byte* newobj ReadOnlySpan<byte>, and Shape 5b (mul.ovf.un).
    {
        for (const U32 tok : {fx.m_scoped_stind_sum, fx.m_scoped_wu_ptr_sum,
                              fx.m_scoped_wu_ref_sum, fx.m_scoped_shape5b_sum}) {
            for (bool stress : {false, true}) {
                runtime::CallStatus st{};
                check(run_exec(tok, 0, true, stress, st) == 0 && !st.faulted, "scoped uint sum(0) mismatch");
                check(run_exec(tok, 2, true, stress, st) == 300 && !st.faulted, "scoped uint sum(2) mismatch");
                check(run_exec(tok, 4, true, stress, st) == 1000 && !st.faulted, "scoped uint sum(4) mismatch");
            }
            runtime::CallStatus st{};
            rejects_runtime([&] { (void)run_exec(tok, 5, true, false, st); }, Error::BadArgument);
        }
        for (bool stress : {false, true}) {
            runtime::CallStatus st{};
            check(run_exec(fx.m_scoped_byte_newobj_sum, 0, true, stress, st) == 0 && !st.faulted,
                  "ScopedByteNewObjSum(0) mismatch");
            check(run_exec(fx.m_scoped_byte_newobj_sum, 2, true, stress, st) == 3 && !st.faulted,
                  "ScopedByteNewObjSum(2) mismatch");
            check(run_exec(fx.m_scoped_byte_newobj_sum, 8, true, stress, st) == 10 && !st.faulted,
                  "ScopedByteNewObjSum(8) mismatch");
        }
        runtime::CallStatus st{};
        rejects_runtime([&] { (void)run_exec(fx.m_scoped_byte_newobj_sum, 9, true, false, st); }, Error::BadArgument);
    }

    // 3. Design A negative controls: ALL strictly rejected at planning with Error::Unsupported.
    for (const U32 neg_tok : {fx.m_neg_oob_write, fx.m_neg_misaligned_write, fx.m_neg_post_ctor_reuse,
                              fx.m_neg_address_taken, fx.m_neg_double_store, fx.m_neg_branch_window,
                              fx.m_neg_return_local_span}) {
        rejects([&] { (void)prepare::plan_managed(table, table.entry({0, neg_tok})); }, Error::Unsupported);
    }

    // 3b. Binary IL adversarial attacks on user fixture ScopedStindLen:
    //     under-allocated size (16B -> 12B), non-multiple size (16B -> 14B), and tampered IR ConstI32 (16 -> 8).
    {
        const auto body = user.body(fx.m_scoped_stind_len);
        const Index alloc_off = 6;  // right after the 6-byte `if (len < 0) return -1;` guard
        check(fx.pe[body.file_offset + alloc_off] == 0x1f &&
              fx.pe[body.file_offset + alloc_off + 1] == 16,
              "expected ldc.i4.s 16 at ScopedStindLen IL_0006");
        for (const U8 bad_sz : {U8{12}, U8{14}, U8{0}}) {
            auto patched = fx.pe;
            patched[body.file_offset + alloc_off + 1] = bad_sz;
            const metadata::CliImage bad_user(view(patched));
            const types::BindingScope bad_scope({&bad_user, &core.image()}, {&core});
            types::InstantiationTable bad_table(bad_scope);
            rejects([&] { (void)prepare::plan_managed(bad_table, bad_table.entry({0, fx.m_scoped_stind_len})); },
                    Error::Unsupported);
        }
        // Runtime narrowing guard on in-place Call: shrink allocated LocalBlock bytes 16 -> 8 in IR
        // while Span<uint> length is 4 (16B) -> MUST throw Error::BadArgument!
        {
            auto tplan = prepare::plan_managed(table, table.entry({0, fx.m_scoped_stind_len}));
            verify_plan_encode(table, tplan);
            bool shrunk = false;
            for (auto& ins : tplan.methods.front().checked.instructions) {
                if (ins.op == ir::Op::ConstI32 && ins.y == 16) {
                    ins.y = 8;
                    shrunk = true;
                    break;
                }
            }
            check(shrunk, "could not locate ConstI32 16 in ScopedStindLen IR");
            vm::StaticState statics;
            const auto prog = runtime::compile_calls(tplan, statics);
            types::LayoutTable layouts(table);
            vm::ManagedHeap heap(table, layouts);
            runtime::ManagedServices services{table, layouts, heap, false};
            interp::Execution exec{1000000};
            std::int32_t arg = 4;
            rejects_runtime([&] {
                (void)runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, nullptr, &services);
            }, Error::BadArgument);
        }
    }

    // 4. Design B: 4-op in-place local RVA span positive execution (Default R0..R8 + R9+RK GC stress).
    {
        for (bool stress : {false, true}) {
            runtime::CallStatus st{};
            check(run_exec(fx.m_rva_inplace_len, 0, false, stress, st) == 8 && !st.faulted,
                  "RvaInPlaceLen mismatch on default R0..R8");
            check(run_exec(fx.m_rva_inplace_read, 0, true, stress, st) == 10 && !st.faulted,
                  "RvaInPlaceRead(0) mismatch");
            check(run_exec(fx.m_rva_inplace_read, 3, true, stress, st) == 40 && !st.faulted,
                  "RvaInPlaceRead(3) mismatch");
            check(run_exec(fx.m_rva_inplace_read, 7, true, stress, st) == 80 && !st.faulted,
                  "RvaInPlaceRead(7) mismatch");
        }
        runtime::CallStatus st{};
        rejects_runtime([&] { (void)run_exec(fx.m_rva_inplace_read, 8, true, false, st); },
                        Error::ManagedException);
    }

    // 5. Design B negative controls: ALL strictly rejected at planning with Error::Unsupported.
    for (const U32 neg_tok : {fx.m_neg_rva_mutable, fx.m_neg_rva_oversized, fx.m_neg_rva_negative,
                              fx.m_neg_rva_bad_local, fx.m_neg_rva_owner_cctor,
                              fx.m_neg_rva_branch_ldsflda}) {
        rejects([&] { (void)prepare::plan_managed(table, table.entry({0, neg_tok})); }, Error::Unsupported);
    }

    // 6. Live end-to-end execution of real .NET 10.0.14 CoreLib System.UInt128::op_Division ->
    //    0x060029BA <op_Division>g__DivideSlow|110_2 under normal & GC stress modes!
    {
        const auto div_slow_id = table.entry({1, 0x060029ba});
        for (const std::int32_t scale : {1, 17, 12345}) {
            const std::int32_t expected = ref_u128_div_low32(scale);
            for (bool stress : {false, true}) {
                TraceDivSlow trace{div_slow_id, 0};
                runtime::CallStatus st{};
                const auto actual = run_exec(fx.m_call_u128_div_slow, scale, true, stress, st, &trace);
                check(!st.faulted && actual == expected, "UInt128::DivideSlow live quotient mismatch");
                check(trace.hits > 0, "expected UInt128::DivideSlow (0x060029BA) to execute");
                if (stress) check(st.stress_collections > 0, "expected GC stress in DivideSlow");
            }
        }
    }

    // 7. W10-D Stage 10.2B audit regressions (#870 DEFECT-1 & DEFECT-2):
    //    (a) EntryDeadStind & EntryDeadWu: Shape 5 localloc inside constant-folded dead branch -> 7,
    //        and direct live-branch invocation of HelperDeadStind(1)/HelperDeadWu(1) -> 4.
    //    (b) Orphaned WriteUnaligned tamper: LocalAlloc removed while WriteUnaligned Call stays -> rejected!
    //    (c) PinnedStringRva: PinnedStringView (`pinned char&`) + 4-op in-place RVA ReadOnlySpan<byte> -> 73.
    {
        for (bool stress : {false, true}) {
            runtime::CallStatus st{};
            check(run_exec(fx.m_entry_dead_stind, 0, false, stress, st) == 7 && !st.faulted,
                  "EntryDeadStind pruned branch mismatch");
            check(run_exec(fx.m_entry_dead_wu, 0, false, stress, st) == 7 && !st.faulted,
                  "EntryDeadWu pruned branch mismatch");
            check(run_exec(fx.m_helper_dead_stind, 1, false, stress, st) == 4 && !st.faulted,
                  "HelperDeadStind live branch mismatch");
            check(run_exec(fx.m_helper_dead_wu, 1, false, stress, st) == 4 && !st.faulted,
                  "HelperDeadWu live branch mismatch");
            check(run_exec(fx.m_pinned_string_rva, 0, false, stress, st) == 73 && !st.faulted,
                  "PinnedStringRva composed PinnedStringView + 4-op RVA mismatch");
        }

        // Direct unit check on prove_rva_spans(table, mid, ordinary_locals) with pinned char&.
        {
            const auto ps_id = table.entry({0, fx.m_pinned_string_rva});
            Index budget = 200000;
            const auto ps = prepare::PinnedStringView::prove(table, ps_id, true, budget);
            check(ps.active() && ps.has_locals() && ps.ordinary_locals().size() == 2 &&
                  ps.ordinary_locals()[0] == 0 && ps.ordinary_locals()[1] != 0,
                  "PinnedStringView did not prove pinned char& + ReadOnlySpan<byte>");
            const auto rva = bcl::net10::prove_rva_spans(table, ps_id, ps.ordinary_locals());
            check(rva.sites.size() == 1 && rva.sites[0].in_place && rva.sites[0].local_index == 1 &&
                  rva.sites[0].count == 8,
                  "prove_rva_spans(locals) failed on PinnedStringView ordinary_locals");
        }

        // Orphaned WriteUnaligned tamper: remove LocalAlloc while leaving a Call at a proved wu_offset.
        {
            const auto wu_id = table.entry({0, fx.m_helper_dead_wu});
            types::LayoutTable layouts(table);
            Index budget = 200000;
            const auto lp = prepare::LocalAllocPlan::prove(
                table, layouts, wu_id, table.locals(wu_id), budget);
            const auto plan = prepare::plan_managed(table, wu_id);
            auto tampered = plan.methods.front().checked;
            bool removed_alloc = false;
            bool restored_wu = false;
            for (auto& ins : tampered.instructions) {
                if (ins.op != ir::Op::Managed || ins.y >= tampered.sites.size()) continue;
                auto& s = tampered.sites[ins.y];
                if (s.op == ir::ManagedOp::LocalAlloc) {
                    ins.op = ir::Op::Nop;
                    removed_alloc = true;
                } else if (s.op == ir::ManagedOp::StoreIndirect && s.binding.unaligned == 1) {
                    s.op = ir::ManagedOp::Call;
                    restored_wu = true;
                }
            }
            check(removed_alloc && restored_wu, "failed to craft orphaned WriteUnaligned site");
            rejects([&] { lp.lower(table, wu_id, tampered); }, Error::Unsupported);
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "usage: kernel_local_alloc_rva <System.Private.CoreLib.dll>");
        const auto core_buf = read_file(argv[1]);
        run_corelib_matrix(core_buf);
        run_synthetic_suite(core_buf);
        std::puts("Scoped localloc buffer locals and 4-op in-place RVA spans OK");
        return 0;
    } catch (const Failure& f) {
        std::fprintf(stderr, "Failure err=%d '%s' img=%u tok=0x%08x IL_%04x\n",
                     static_cast<int>(f.code), f.reason, f.image_index, f.token, f.il_offset);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Exception: %s\n", e.what());
    }
    return 1;
}
