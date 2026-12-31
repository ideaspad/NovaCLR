#include "bcl/net10/array_assignment.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/service_catalog.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "metadata/cli_image.h"
#include "prepare/call_plan.h"
#include "prepare/managed_plan.h"
#include "prepare/obligations.h"
#include "runtime/call_driver.h"
#include "runtime/host_values.h"
#include "types/layout_table.h"
#include "vm/call_stack.h"
#include "vm/managed_access.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"
#include "vm/static_state.h"

#include <algorithm>
#include <array>
#include <cstdint>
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
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using ir::Fact;
using ir::FactKind;
using ir::Kind;
using ir::ManagedOp;
using ir::Op;
using ir::ValueType;

constexpr U32 kInternalGetValue = 0x06000266u;
constexpr U32 kCanAssignArrayType = 0x06000265u;
constexpr U32 kCopyCastEach = 0x06000284u;
constexpr U32 kGetValueInt = 0x0600028eu;
constexpr U32 kGetValueIntArray = 0x0600028du;
constexpr U32 kGetValueLong = 0x06000295u;
constexpr U32 kGetValueLongArray = 0x06000298u;
constexpr U32 kArrayEnumeratorCurrent = 0x06000cc0u;

void check(bool ok, const char* msg) {
    if (!ok) {
        throw std::runtime_error(msg);
    }
}

template<class Action>
void expect_failure(Action action, Error expected = Error::Unsupported, const char* detail = "expected failure") {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw std::runtime_error(std::string(detail) + ": wrong error code (" + failure.reason + ")");
    }
    throw std::runtime_error(std::string(detail) + ": unexpectedly succeeded");
}

template<class Action>
void expect_object_fault(Action action, vm::FaultKind expected, const char* detail) {
    try {
        action();
    } catch (const vm::ObjectFault& fault) {
        if (fault.kind == expected) {
            return;
        }
        throw std::runtime_error(std::string(detail) + ": wrong ObjectFault kind");
    }
    throw std::runtime_error(std::string(detail) + ": expected ObjectFault");
}

std::vector<U8> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    check(file.good(), "cannot open fixture");
    std::vector<U8> data(std::istreambuf_iterator<char>{file}, {});
    check(!data.empty() && data.size() <= UINT32_MAX, "invalid fixture size");
    return data;
}

Bytes view(const std::vector<U8>& data) {
    return {data.data(), static_cast<U32>(data.size())};
}

void push_u16(std::vector<U8>& out, U16 v) {
    out.push_back(static_cast<U8>(v & 0xffu));
    out.push_back(static_cast<U8>(v >> 8));
}

void push_u32(std::vector<U8>& out, U32 v) {
    for (U32 i = 0; i < 4; ++i) {
        out.push_back(static_cast<U8>(v >> (8u * i)));
    }
}

void push_u64(std::vector<U8>& out, U64 v) {
    push_u32(out, static_cast<U32>(v));
    push_u32(out, static_cast<U32>(v >> 32));
}

void push_cu(std::vector<U8>& out, U32 v) {
    if (v < 0x80u) {
        out.push_back(static_cast<U8>(v));
    } else if (v < 0x4000u) {
        out.push_back(static_cast<U8>(0x80u | (v >> 8)));
        out.push_back(static_cast<U8>(v & 0xffu));
    } else {
        check(false, "compressed uint too large");
    }
}

U32 tdr_coded(U32 token) {
    const U32 row = token & 0x00ffffffu;
    const U32 table = token >> 24;
    if (table == 0x02u) return (row << 2) | 0u;
    if (table == 0x01u) return (row << 2) | 1u;
    if (table == 0x1bu) return (row << 2) | 2u;
    check(false, "invalid TypeDefOrRef token");
    return 0;
}

U16 mrp_coded(U32 token) {
    const U32 row = token & 0x00ffffffu;
    const U32 table = token >> 24;
    if (table == 0x02u) return static_cast<U16>((row << 3) | 0u);
    if (table == 0x01u) return static_cast<U16>((row << 3) | 1u);
    if (table == 0x1bu) return static_cast<U16>((row << 3) | 4u);
    check(false, "invalid MemberRefParent token");
    return 0;
}

// Self-contained minimal ECMA-335 PE32/CLI test assembly bound directly against
// the authenticated .NET 10.0.14 System.Private.CoreLib image.
struct GetValueAssembly {
    std::vector<U8> pe;

    U32 t_pair_with_ref = 0;
    U32 f_pair_key = 0;
    U32 f_pair_tag = 0;
    U32 t_padded_pair = 0;
    U32 f_padded_tag = 0;
    U32 f_padded_val = 0;
    U32 t_harness = 0;

    U32 m_get_int_const = 0;
    U32 m_get_float_bits = 0;
    U32 m_get_double_bits = 0;
    U32 m_get_enum_box = 0;
    U32 m_get_ref_identity = 0;
    U32 m_get_string_identity = 0;
    U32 m_get_nullable_int = 0;
    U32 m_get_ref_struct = 0;
    U32 m_get_padded_struct = 0;
    U32 m_get_nullable_ref_struct = 0;
    U32 m_get_polymorphic = 0;
    U32 m_get_range_guarded = 0;
    U32 m_box_loop_oom = 0;
    U32 m_empty_nullable_zero_alloc = 0;
    U32 m_tamper_box_entry = 0;
    U32 m_tamper_box_scalar = 0;

    explicit GetValueAssembly(const loader::FrameworkInput& core_fx) {
        std::vector<U8> strings(1, 0);
        auto add_str = [&](std::string_view s) -> U16 {
            const auto off = static_cast<U16>(strings.size());
            strings.insert(strings.end(), s.begin(), s.end());
            strings.push_back(0);
            return off;
        };
        std::vector<U8> blobs(1, 0);
        auto add_blob = [&](const std::vector<U8>& data) -> U16 {
            const auto off = static_cast<U16>(blobs.size());
            push_cu(blobs, static_cast<U32>(data.size()));
            blobs.insert(blobs.end(), data.begin(), data.end());
            return off;
        };

        const auto& core_tables = core_fx.image().tables();
        const U16 c_maj = static_cast<U16>(core_tables.column(0x20000001u, 1));
        const U16 c_min = static_cast<U16>(core_tables.column(0x20000001u, 2));
        const U16 c_bld = static_cast<U16>(core_tables.column(0x20000001u, 3));
        const U16 c_rev = static_cast<U16>(core_tables.column(0x20000001u, 4));
        const auto c_name = core_tables.string(core_tables.column(0x20000001u, 7));
        const auto c_tok = core_fx.token();
        const U16 c_pkt = add_blob({c_tok.begin(), c_tok.end()});

        const U16 s_mod = add_str("ArrayGetValueFixture.dll");
        const U16 s_asm = add_str("ArrayGetValueFixture");
        const U16 s_core = add_str(c_name);
        const U16 s_sys = add_str("System");
        const U16 s_ns = add_str("Nova.GetValueTests");

        struct TypeRefRow { U16 scope; U16 name; U16 ns; };
        std::vector<TypeRefRow> type_refs;
        auto add_type_ref = [&](const char* name) -> U32 {
            type_refs.push_back({6u, add_str(name), s_sys}); // AssemblyRef 1 = (1<<2)|2 = 6
            return 0x01000000u | static_cast<U32>(type_refs.size());
        };

        const U32 tr_object = add_type_ref("Object");       // 0x01000001
        const U32 tr_valuetype = add_type_ref("ValueType"); // 0x01000002
        const U32 tr_array = add_type_ref("Array");         // 0x01000003
        const U32 tr_int32 = add_type_ref("Int32");         // 0x01000004
        const U32 tr_single = add_type_ref("Single");       // 0x01000005
        const U32 tr_double = add_type_ref("Double");       // 0x01000006
        const U32 tr_dayofweek = add_type_ref("DayOfWeek"); // 0x01000007
        const U32 tr_nullable = add_type_ref("Nullable`1"); // 0x01000008
        const U32 tr_string = add_type_ref("String");       // 0x01000009

        // TypeDefs are assigned sequentially:
        //   1: <Module>, 2: PairWithRef, 3: PaddedPair, 4: Harness
        constexpr U32 td_pair_with_ref = 0x02000002u;
        constexpr U32 td_padded_pair = 0x02000003u;

        // TypeSpecs
        std::vector<U16> type_specs;
        auto add_type_spec = [&](const std::vector<U8>& sig) -> U32 {
            type_specs.push_back(add_blob(sig));
            return 0x1b000000u | static_cast<U32>(type_specs.size());
        };
        std::vector<U8> ts_null_i4_sig = {0x15, 0x11};
        push_cu(ts_null_i4_sig, tdr_coded(tr_nullable));
        ts_null_i4_sig.push_back(0x01);
        ts_null_i4_sig.push_back(0x08);
        const U32 ts_nullable_i4 = add_type_spec(ts_null_i4_sig);

        std::vector<U8> ts_null_pair_sig = {0x15, 0x11};
        push_cu(ts_null_pair_sig, tdr_coded(tr_nullable));
        ts_null_pair_sig.push_back(0x01);
        ts_null_pair_sig.push_back(0x11);
        push_cu(ts_null_pair_sig, tdr_coded(td_pair_with_ref));
        const U32 ts_nullable_pair = add_type_spec(ts_null_pair_sig);

        // MemberRefs
        struct MemberRefRow { U16 parent; U16 name; U16 sig; };
        std::vector<MemberRefRow> member_refs;
        auto add_member_ref = [&](U32 parent, const char* name, const std::vector<U8>& sig) -> U32 {
            member_refs.push_back({mrp_coded(parent), add_str(name), add_blob(sig)});
            return 0x0a000000u | static_cast<U32>(member_refs.size());
        };

        const U32 mr_array_get_value_int =
            add_member_ref(tr_array, "GetValue", {0x20, 0x01, 0x1c, 0x08});
        const U32 mr_null_i4_ctor =
            add_member_ref(ts_nullable_i4, ".ctor", {0x20, 0x01, 0x01, 0x13, 0x00});
        const U32 mr_null_pair_ctor =
            add_member_ref(ts_nullable_pair, ".ctor", {0x20, 0x01, 0x01, 0x13, 0x00});

        // StandAloneSigs (LocalVarSigs)
        std::vector<U16> stand_alone_sigs;
        auto add_local_sig = [&](const std::vector<U8>& sig) -> U32 {
            stand_alone_sigs.push_back(add_blob(sig));
            return 0x11000000u | static_cast<U32>(stand_alone_sigs.size());
        };

        const U32 ls_int_arr_obj = add_local_sig({0x07, 0x02, 0x1d, 0x08, 0x1c});
        const U32 ls_f32_arr_obj = add_local_sig({0x07, 0x02, 0x1d, 0x0c, 0x1c});
        const U32 ls_f64_arr_obj = add_local_sig({0x07, 0x02, 0x1d, 0x0d, 0x1c});

        std::vector<U8> sig_enum_arr_obj = {0x07, 0x02, 0x1d, 0x11};
        push_cu(sig_enum_arr_obj, tdr_coded(tr_dayofweek));
        sig_enum_arr_obj.push_back(0x1c);
        const U32 ls_enum_arr_obj = add_local_sig(sig_enum_arr_obj);

        const U32 ls_obj_arr_obj = add_local_sig({0x07, 0x02, 0x1d, 0x1c, 0x1c});
        const U32 ls_str_arr_obj = add_local_sig({0x07, 0x02, 0x1d, 0x0e, 0x1c});

        std::vector<U8> sig_null_i4_arr_obj = {0x07, 0x02, 0x1d};
        sig_null_i4_arr_obj.insert(sig_null_i4_arr_obj.end(), ts_null_i4_sig.begin(), ts_null_i4_sig.end());
        sig_null_i4_arr_obj.push_back(0x1c);
        const U32 ls_null_i4_arr_obj = add_local_sig(sig_null_i4_arr_obj);

        std::vector<U8> sig_pair_arr_obj = {0x07, 0x02, 0x1d, 0x11};
        push_cu(sig_pair_arr_obj, tdr_coded(td_pair_with_ref));
        sig_pair_arr_obj.push_back(0x1c);
        const U32 ls_pair_arr_obj = add_local_sig(sig_pair_arr_obj);

        std::vector<U8> sig_padded_arr_obj = {0x07, 0x02, 0x1d, 0x11};
        push_cu(sig_padded_arr_obj, tdr_coded(td_padded_pair));
        sig_padded_arr_obj.push_back(0x1c);
        const U32 ls_padded_arr_obj = add_local_sig(sig_padded_arr_obj);

        std::vector<U8> sig_null_pair_arr_obj_pair = {0x07, 0x03, 0x1d};
        sig_null_pair_arr_obj_pair.insert(sig_null_pair_arr_obj_pair.end(),
                                          ts_null_pair_sig.begin(), ts_null_pair_sig.end());
        sig_null_pair_arr_obj_pair.push_back(0x1c);
        sig_null_pair_arr_obj_pair.push_back(0x11);
        push_cu(sig_null_pair_arr_obj_pair, tdr_coded(td_pair_with_ref));
        const U32 ls_null_pair_arr = add_local_sig(sig_null_pair_arr_obj_pair);

        const U32 ls_int_arr_loop = add_local_sig({0x07, 0x02, 0x1d, 0x08, 0x08});

        std::vector<U8> sig_padded_loop = {0x07, 0x04, 0x1d, 0x11};
        push_cu(sig_padded_loop, tdr_coded(td_padded_pair));
        sig_padded_loop.push_back(0x08);
        sig_padded_loop.push_back(0x08);
        sig_padded_loop.push_back(0x1d);
        sig_padded_loop.push_back(0x1c);
        const U32 ls_padded_loop = add_local_sig(sig_padded_loop);

        std::vector<U8> sig_null_i4_loop = {0x07, 0x03, 0x1d};
        sig_null_i4_loop.insert(sig_null_i4_loop.end(), ts_null_i4_sig.begin(), ts_null_i4_sig.end());
        sig_null_i4_loop.push_back(0x08);
        sig_null_i4_loop.push_back(0x08);
        const U32 ls_null_i4_loop = add_local_sig(sig_null_i4_loop);

        // Method bodies packed starting at RVA 0x2080 (file offset 0x280)
        std::vector<U8> body_bytes;
        auto emit_body = [&](const std::vector<U8>& il, U32 local_sig) -> U32 {
            while (body_bytes.size() % 4 != 0) body_bytes.push_back(0);
            const U32 rva = 0x2080u + static_cast<U32>(body_bytes.size());
            if (!local_sig && il.size() < 64u) {
                body_bytes.push_back(static_cast<U8>((il.size() << 2) | 2u));
            } else {
                push_u16(body_bytes, 0x3013u); // FatFormat | InitLocals | HeaderSize=3
                push_u16(body_bytes, 8u);      // MaxStack=8
                push_u32(body_bytes, static_cast<U32>(il.size()));
                push_u32(body_bytes, local_sig);
            }
            body_bytes.insert(body_bytes.end(), il.begin(), il.end());
            return rva;
        };

        auto op_tok = [](std::vector<U8>& il, U8 op, U32 tok) {
            il.push_back(op);
            push_u32(il, tok);
        };
        auto op_fe_tok = [](std::vector<U8>& il, U8 op2, U32 tok) {
            il.push_back(0xfeu);
            il.push_back(op2);
            push_u32(il, tok);
        };

        struct FieldRow { U16 flags; U16 name; U16 sig; };
        struct MethodRow { U32 rva; U16 impl; U16 flags; U16 name; U16 sig; };
        struct TypeRow { U32 flags; U16 name; U16 ns; U16 extends; U16 fl; U16 ml; };

        std::vector<FieldRow> fields;
        std::vector<MethodRow> methods;
        std::vector<TypeRow> types;

        auto push_field = [&](const char* name, const std::vector<U8>& sig) -> U32 {
            fields.push_back({0x0006u, add_str(name), add_blob(sig)});
            return 0x04000000u | static_cast<U32>(fields.size());
        };
        auto push_method = [&](const char* name, const std::vector<U8>& sig,
                               const std::vector<U8>& il, U32 local_sig) -> U32 {
            const U32 rva = emit_body(il, local_sig);
            methods.push_back({rva, 0, 0x0096u, add_str(name), add_blob(sig)});
            return 0x06000000u | static_cast<U32>(methods.size());
        };
        auto begin_type = [&](U32 flags, const char* name, U16 ns_idx, U16 extends) -> U32 {
            const auto fl = static_cast<U16>(fields.size() + 1);
            const auto ml = static_cast<U16>(methods.size() + 1);
            types.push_back({flags, add_str(name), ns_idx, extends, fl, ml});
            return 0x02000000u | static_cast<U32>(types.size());
        };

        constexpr U32 kStructFlags = 0x00100109u; // Public | SequentialLayout | Sealed | BeforeFieldInit
        constexpr U32 kClassFlags = 0x00100101u;  // Public | Sealed | BeforeFieldInit

        // 1: <Module>
        begin_type(0, "<Module>", 0, 0);

        // 2: PairWithRef { public int Key; public object Tag; }
        t_pair_with_ref = begin_type(kStructFlags, "PairWithRef", s_ns,
                                     static_cast<U16>(tdr_coded(tr_valuetype)));
        check(t_pair_with_ref == td_pair_with_ref, "PairWithRef token mismatch");
        f_pair_key = push_field("Key", {0x06, 0x08});
        f_pair_tag = push_field("Tag", {0x06, 0x1c});

        // 3: PaddedPair { public byte Tag; public long Value; } (16B with 7B interior padding)
        t_padded_pair = begin_type(kStructFlags, "PaddedPair", s_ns,
                                   static_cast<U16>(tdr_coded(tr_valuetype)));
        check(t_padded_pair == td_padded_pair, "PaddedPair token mismatch");
        f_padded_tag = push_field("Tag", {0x06, 0x05});
        f_padded_val = push_field("Value", {0x06, 0x0a});

        // 4: Harness
        t_harness = begin_type(kClassFlags, "Harness", s_ns,
                               static_cast<U16>(tdr_coded(tr_object)));

        // 1. object GetIntConst(int v)
        {
            std::vector<U8> il;
            il.push_back(0x18); // ldc.i4.2
            op_tok(il, 0x8d, tr_int32);
            il.push_back(0x0a); // stloc.0
            il.push_back(0x06); // ldloc.0
            il.push_back(0x17); // ldc.i4.1
            il.push_back(0x02); // ldarg.0
            il.push_back(0x9e); // stelem.i4
            il.push_back(0x06); // ldloc.0
            il.push_back(0x17); // ldc.i4.1
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0x0b); // stloc.1
            // Mutate source after GetValue to prove deep-copy isolation.
            il.push_back(0x06); // ldloc.0
            il.push_back(0x17); // ldc.i4.1
            il.push_back(0x02); // ldarg.0
            il.push_back(0x20); push_u32(il, 0x5555u);
            il.push_back(0x61); // xor
            il.push_back(0x9e); // stelem.i4
            il.push_back(0x07); // ldloc.1
            il.push_back(0x2a); // ret
            m_get_int_const = push_method("GetIntConst", {0x00, 0x01, 0x1c, 0x08}, il, ls_int_arr_obj);
        }

        // 2. object GetFloatBitExact(float f)
        {
            std::vector<U8> il;
            il.push_back(0x18);
            op_tok(il, 0x8d, tr_single);
            il.push_back(0x0a);
            il.push_back(0x06); il.push_back(0x16); il.push_back(0x02); il.push_back(0xa0); // stelem.r4
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0x0b);
            il.push_back(0x06); il.push_back(0x16); il.push_back(0x22); push_u32(il, 0u); il.push_back(0xa0);
            il.push_back(0x07); il.push_back(0x2a);
            m_get_float_bits = push_method("GetFloatBitExact", {0x00, 0x01, 0x1c, 0x0c}, il, ls_f32_arr_obj);
        }

        // 3. object GetDoubleBitExact(double d)
        {
            std::vector<U8> il;
            il.push_back(0x18);
            op_tok(il, 0x8d, tr_double);
            il.push_back(0x0a);
            il.push_back(0x06); il.push_back(0x16); il.push_back(0x02); il.push_back(0xa1); // stelem.r8
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0x0b);
            il.push_back(0x06); il.push_back(0x16); il.push_back(0x23); push_u64(il, 0u); il.push_back(0xa1);
            il.push_back(0x07); il.push_back(0x2a);
            m_get_double_bits = push_method("GetDoubleBitExact", {0x00, 0x01, 0x1c, 0x0d}, il, ls_f64_arr_obj);
        }

        // 4. object GetEnumBox(int v)
        {
            std::vector<U8> il;
            il.push_back(0x18);
            op_tok(il, 0x8d, tr_dayofweek);
            il.push_back(0x0a);
            il.push_back(0x06); il.push_back(0x16); il.push_back(0x02); il.push_back(0x9e);
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0x0b);
            il.push_back(0x06); il.push_back(0x16); il.push_back(0x16); il.push_back(0x9e);
            il.push_back(0x07); il.push_back(0x2a);
            m_get_enum_box = push_method("GetEnumBox", {0x00, 0x01, 0x1c, 0x08}, il, ls_enum_arr_obj);
        }

        // 5. object GetRefIdentity(object s)
        {
            std::vector<U8> il;
            il.push_back(0x18);
            op_tok(il, 0x8d, tr_object);
            il.push_back(0x0a);
            il.push_back(0x06); il.push_back(0x17); il.push_back(0x02); il.push_back(0xa2); // stelem.ref
            il.push_back(0x06); il.push_back(0x17);
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0x0b);
            il.push_back(0x06); il.push_back(0x17); il.push_back(0x14); il.push_back(0xa2);
            il.push_back(0x07); il.push_back(0x2a);
            m_get_ref_identity = push_method("GetRefIdentity", {0x00, 0x01, 0x1c, 0x1c}, il, ls_obj_arr_obj);
        }

        // 6. object GetStringIdentity(object s)
        {
            std::vector<U8> il;
            il.push_back(0x18);
            op_tok(il, 0x8d, tr_string);
            il.push_back(0x0a);
            il.push_back(0x06); il.push_back(0x16); il.push_back(0x02);
            op_tok(il, 0x74, tr_string); // castclass string
            il.push_back(0xa2);
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0x0b);
            il.push_back(0x06); il.push_back(0x16); il.push_back(0x14); il.push_back(0xa2);
            il.push_back(0x07); il.push_back(0x2a);
            m_get_string_identity = push_method("GetStringIdentity", {0x00, 0x01, 0x1c, 0x1c}, il, ls_str_arr_obj);
        }

        // 7. object GetNullableInt(int present, int v)
        {
            std::vector<U8> il;
            il.push_back(0x18);
            op_tok(il, 0x8d, ts_nullable_i4);
            il.push_back(0x0a);
            il.push_back(0x02); // ldarg.0 (present)
            il.push_back(0x2c); // brfalse.s L_get
            const std::size_t fix = il.size();
            il.push_back(0);
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x8f, ts_nullable_i4); // ldelema Nullable<int>
            il.push_back(0x03);               // ldarg.1 (v)
            op_tok(il, 0x28, mr_null_i4_ctor);
            il[fix] = static_cast<U8>(il.size() - (fix + 1));
            // L_get:
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0x0b);
            // Overwrite source cell with initobj after GetValue.
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x8f, ts_nullable_i4);
            op_fe_tok(il, 0x15, ts_nullable_i4);
            il.push_back(0x07); il.push_back(0x2a);
            m_get_nullable_int = push_method("GetNullableInt", {0x00, 0x02, 0x1c, 0x08, 0x08},
                                             il, ls_null_i4_arr_obj);
        }

        // 8. object GetRefStruct(int k, object tag)
        {
            std::vector<U8> il;
            il.push_back(0x18);
            op_tok(il, 0x8d, td_pair_with_ref);
            il.push_back(0x0a);
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x8f, td_pair_with_ref);
            il.push_back(0x25); // dup
            il.push_back(0x02); // ldarg.0 (k)
            op_tok(il, 0x7d, f_pair_key);
            il.push_back(0x03); // ldarg.1 (tag)
            op_tok(il, 0x7d, f_pair_tag);
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0x0b);
            // Mutate source struct fields after GetValue.
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x8f, td_pair_with_ref);
            il.push_back(0x25);
            il.push_back(0x15); // ldc.i4.m1
            op_tok(il, 0x7d, f_pair_key);
            il.push_back(0x14); // ldnull
            op_tok(il, 0x7d, f_pair_tag);
            il.push_back(0x07); il.push_back(0x2a);
            m_get_ref_struct = push_method("GetRefStruct", {0x00, 0x02, 0x1c, 0x08, 0x1c},
                                           il, ls_pair_arr_obj);
        }

        // 9. object GetPaddedStruct(int tag, long val)
        {
            std::vector<U8> il;
            il.push_back(0x18);
            op_tok(il, 0x8d, td_padded_pair);
            il.push_back(0x0a);
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x8f, td_padded_pair);
            il.push_back(0x25);
            il.push_back(0x02); il.push_back(0xd2); // conv.u1
            op_tok(il, 0x7d, f_padded_tag);
            il.push_back(0x03);
            op_tok(il, 0x7d, f_padded_val);
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0x0b);
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x8f, td_padded_pair);
            op_fe_tok(il, 0x15, td_padded_pair);
            il.push_back(0x07); il.push_back(0x2a);
            m_get_padded_struct = push_method("GetPaddedStruct", {0x00, 0x02, 0x1c, 0x08, 0x0a},
                                              il, ls_padded_arr_obj);
        }

        // 10. object GetNullableRefStruct(int present, int k, object tag)
        {
            std::vector<U8> il;
            il.push_back(0x18);
            op_tok(il, 0x8d, ts_nullable_pair);
            il.push_back(0x0a);
            il.push_back(0x02); // ldarg.0 (present)
            il.push_back(0x2c); // brfalse.s L_get
            const std::size_t fix = il.size();
            il.push_back(0);
            il.push_back(0x12); il.push_back(0x02); // ldloca.s 2 (PairWithRef)
            il.push_back(0x25);
            il.push_back(0x03); // ldarg.1 (k)
            op_tok(il, 0x7d, f_pair_key);
            il.push_back(0x04); // ldarg.2 (tag)
            op_tok(il, 0x7d, f_pair_tag);
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x8f, ts_nullable_pair);
            il.push_back(0x08); // ldloc.2
            op_tok(il, 0x28, mr_null_pair_ctor);
            il[fix] = static_cast<U8>(il.size() - (fix + 1));
            // L_get:
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0x0b);
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x8f, ts_nullable_pair);
            op_fe_tok(il, 0x15, ts_nullable_pair);
            il.push_back(0x07); il.push_back(0x2a);
            m_get_nullable_ref_struct = push_method(
                "GetNullableRefStruct", {0x00, 0x03, 0x1c, 0x08, 0x08, 0x1c}, il, ls_null_pair_arr);
        }

        // 11. object GetPolymorphic(int pick, object tag)
        // Calls Array.GetValue(0) on int[2] in one arm and object[2] in the other so
        // 0x0600028e/0x06000266 receive merged Fact{Array, 2, element_type=0}:
        // IsSzArray still folds to 1, bounds 0 < 2 fold, and Query::Value stays dynamic!
        {
            std::vector<U8> il;
            il.push_back(0x02); // ldarg.0 (pick)
            il.push_back(0x2d); // brtrue.s L_ref
            const std::size_t fix_ref = il.size();
            il.push_back(0);
            // pick == 0 -> int[2]{77, 88}.GetValue(0)
            il.push_back(0x18);
            op_tok(il, 0x8d, tr_int32);
            il.push_back(0x25); il.push_back(0x16); il.push_back(0x1f); il.push_back(77); il.push_back(0x9e);
            il.push_back(0x16);
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0x2a);
            // L_ref: pick != 0 -> object[2]{tag, null}.GetValue(0)
            il[fix_ref] = static_cast<U8>(il.size() - (fix_ref + 1));
            il.push_back(0x18);
            op_tok(il, 0x8d, tr_object);
            il.push_back(0x25); il.push_back(0x16); il.push_back(0x03); il.push_back(0xa2);
            il.push_back(0x16);
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0x2a);
            m_get_polymorphic = push_method("GetPolymorphic", {0x00, 0x02, 0x1c, 0x08, 0x1c},
                                            il, 0);
        }

        // 12. object GetRangeGuarded(int len_seed, int idx)
        // Allocates runtime-length int[(len_seed & 3) + 1], writes element 0 = 11,
        // and calls a.GetValue(idx) strictly under if ((uint)idx < (uint)a.Length).
        {
            std::vector<U8> il;
            // loc0 = new int[(len_seed & 3) + 1]
            il.push_back(0x02); il.push_back(0x19); il.push_back(0x5f); // (len_seed & 3)
            il.push_back(0x17); il.push_back(0x58);                     // + 1
            op_tok(il, 0x8d, tr_int32);
            il.push_back(0x0a); // stloc.0
            il.push_back(0x06); il.push_back(0x16); il.push_back(0x1f); il.push_back(11); il.push_back(0x9e);
            // if ((uint)idx >= (uint)a.Length) return null;
            il.push_back(0x03); il.push_back(0x06); il.push_back(0x8e); il.push_back(0x69);
            il.push_back(0x34); // bge.un.s L_null
            const std::size_t fix_null = il.size();
            il.push_back(0);
            il.push_back(0x06); il.push_back(0x03);
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0x2a);
            il[fix_null] = static_cast<U8>(il.size() - (fix_null + 1));
            il.push_back(0x14); il.push_back(0x2a);
            m_get_range_guarded = push_method("GetRangeGuarded", {0x00, 0x02, 0x1c, 0x08, 0x08},
                                              il, ls_int_arr_loop);
        }

        // 13. int BoxLoopOom(int count)
        // Retains each boxed PaddedPair in object[count] so tight heap caps truly trigger OOM.
        {
            std::vector<U8> il;
            il.push_back(0x17);
            op_tok(il, 0x8d, td_padded_pair);
            il.push_back(0x0a); // loc0 = new PaddedPair[1]
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x8f, td_padded_pair);
            il.push_back(0x1d); // ldc.i4.7
            op_tok(il, 0x7d, f_padded_tag);
            il.push_back(0x02); // ldarg.0 (count)
            op_tok(il, 0x8d, tr_object);
            il.push_back(0x0d); // loc3 = new object[count] (retains live boxes!)
            il.push_back(0x16); il.push_back(0x0b); // loc1 = sum = 0
            il.push_back(0x16); il.push_back(0x0c); // loc2 = i = 0
            il.push_back(0x2b);
            const std::size_t fix_cond = il.size();
            il.push_back(0);
            const std::size_t loop_body = il.size();
            il.push_back(0x09); il.push_back(0x08); // keep, i
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0xa2); // keep[i] = a.GetValue(0)
            il.push_back(0x07); il.push_back(0x17); il.push_back(0x58); il.push_back(0x0b); // ++sum
            il.push_back(0x08); il.push_back(0x17); il.push_back(0x58); il.push_back(0x0c); // ++i
            il[fix_cond] = static_cast<U8>(il.size() - (fix_cond + 1));
            il.push_back(0x08); il.push_back(0x02); il.push_back(0x32);
            il.push_back(static_cast<U8>(static_cast<int>(loop_body) - static_cast<int>(il.size() + 1)));
            il.push_back(0x07); il.push_back(0x2a);
            m_box_loop_oom = push_method("BoxLoopOom", {0x00, 0x01, 0x08, 0x08}, il, ls_padded_loop);
        }

        // 14. int EmptyNullableZeroAllocLoop(int count)
        {
            std::vector<U8> il;
            il.push_back(0x17);
            op_tok(il, 0x8d, ts_nullable_i4);
            il.push_back(0x0a); // loc0 = new Nullable<int>[1] (empty!)
            il.push_back(0x16); il.push_back(0x0b); // loc1 = nulls = 0
            il.push_back(0x16); il.push_back(0x0c); // loc2 = i = 0
            il.push_back(0x2b);
            const std::size_t fix_cond = il.size();
            il.push_back(0);
            const std::size_t loop_body = il.size();
            il.push_back(0x06); il.push_back(0x16);
            op_tok(il, 0x6f, mr_array_get_value_int);
            il.push_back(0x2d); // brtrue.s skip_inc
            const std::size_t fix_skip = il.size();
            il.push_back(0);
            il.push_back(0x07); il.push_back(0x17); il.push_back(0x58); il.push_back(0x0b);
            il[fix_skip] = static_cast<U8>(il.size() - (fix_skip + 1));
            il.push_back(0x08); il.push_back(0x17); il.push_back(0x58); il.push_back(0x0c);
            il[fix_cond] = static_cast<U8>(il.size() - (fix_cond + 1));
            il.push_back(0x08); il.push_back(0x02); il.push_back(0x32);
            il.push_back(static_cast<U8>(static_cast<int>(loop_body) - static_cast<int>(il.size() + 1)));
            il.push_back(0x07); il.push_back(0x2a);
            m_empty_nullable_zero_alloc = push_method(
                "EmptyNullableZeroAllocLoop", {0x00, 0x01, 0x08, 0x08}, il, ls_null_i4_loop);
        }

        // 15. object TamperBoxEntry(object arr, object addr_arr, int mode) (trivial body for CallPlan harness)
        m_tamper_box_entry = push_method("TamperBoxEntry", {0x00, 0x03, 0x1c, 0x1c, 0x1c, 0x08},
                                         {0x14, 0x2a}, 0);
        // 16. int TamperBoxScalar(int x) (trivial scalar body for static AOT !table harness)
        m_tamper_box_scalar = push_method("TamperBoxScalar", {0x00, 0x01, 0x08, 0x08},
                                          {0x02, 0x2a}, 0);

        check(body_bytes.size() <= 0x0780u, "method bodies overflow");

        // Metadata stream layout
        std::vector<U8> md;
        auto put = [&](U32 pos, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) md[pos + i] = static_cast<U8>(val >> (8u * i));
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
        auto align4 = [&] { while (md.size() % 4 != 0) md.push_back(0); };

        md.resize(28, 0);
        put(0, 0x424a5342u);
        put(4, 1, 2);
        put(6, 1, 2);
        put(12, 8);
        md[16] = 'v'; md[17] = '4'; md[18] = '.'; md[19] = '0';
        put(26, 5, 2);

        auto add_stream = [&](const char* name) -> U32 {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + 8, 0);
            while (*name) md.push_back(static_cast<U8>(*name++));
            md.push_back(0);
            align4();
            return pos;
        };
        const U32 h_til = add_stream("#~");
        const U32 h_str = add_stream("#Strings");
        const U32 h_blb = add_stream("#Blob");
        const U32 h_gds = add_stream("#GUID");
        const U32 h_us = add_stream("#US");
        auto close_stream = [&](U32 hdr, U32 start) {
            align4();
            put(hdr, start);
            put(hdr + 4, static_cast<U32>(md.size()) - start);
        };

        const U32 til_start = static_cast<U32>(md.size());
        app(0, 4);
        app(0x01000002u, 4);
        constexpr U64 valid_mask = (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) |
                                   (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 10) |
                                   (U64{1} << 17) | (U64{1} << 27) |
                                   (U64{1} << 32) | (U64{1} << 35);
        app64(valid_mask);
        app64(0);
        app(1);                                          // 0: Module
        app(static_cast<U32>(type_refs.size()));         // 1: TypeRef
        app(static_cast<U32>(types.size()));             // 2: TypeDef
        app(static_cast<U32>(fields.size()));            // 4: Field
        app(static_cast<U32>(methods.size()));           // 6: MethodDef
        app(static_cast<U32>(member_refs.size()));       // 10: MemberRef
        app(static_cast<U32>(stand_alone_sigs.size()));  // 17: StandAloneSig
        app(static_cast<U32>(type_specs.size()));        // 27: TypeSpec
        app(1);                                          // 32: Assembly
        app(1);                                          // 35: AssemblyRef

        // 0: Module
        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        // 1: TypeRef
        for (const auto& tr : type_refs) {
            app(tr.scope, 2); app(tr.name, 2); app(tr.ns, 2);
        }
        // 2: TypeDef
        for (const auto& td : types) {
            app(td.flags, 4); app(td.name, 2); app(td.ns, 2);
            app(td.extends, 2); app(td.fl, 2); app(td.ml, 2);
        }
        // 4: Field
        for (const auto& f : fields) {
            app(f.flags, 2); app(f.name, 2); app(f.sig, 2);
        }
        // 6: MethodDef
        for (const auto& m : methods) {
            app(m.rva, 4); app(m.impl, 2); app(m.flags, 2);
            app(m.name, 2); app(m.sig, 2); app(1, 2);
        }
        // 10: MemberRef
        for (const auto& mr : member_refs) {
            app(mr.parent, 2); app(mr.name, 2); app(mr.sig, 2);
        }
        // 17: StandAloneSig
        for (const auto sig : stand_alone_sigs) {
            app(sig, 2);
        }
        // 27: TypeSpec
        for (const auto sig : type_specs) {
            app(sig, 2);
        }
        // 32: Assembly
        app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
        app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
        // 35: AssemblyRef (System.Private.CoreLib)
        app(c_maj, 2); app(c_min, 2); app(c_bld, 2); app(c_rev, 2);
        app(0, 4); app(c_pkt, 2); app(s_core, 2); app(0, 2); app(0, 2);
        close_stream(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close_stream(h_str, str_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close_stream(h_blb, blb_start);

        const U32 guid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x31u + i));
        close_stream(h_gds, guid_start);

        const U32 us_start = static_cast<U32>(md.size());
        md.push_back(0);
        close_stream(h_us, us_start);

        check(md.size() <= 0x1600u, "metadata overflow");
        pe.assign(0x2200u, 0);
        auto w = [&](U32 off, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) pe[off + i] = static_cast<U8>(val >> (8u * i));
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
        w(opt + 56, 0x4000u, 4);
        w(opt + 60, 0x0200u, 4);
        w(opt + 92, 16, 4);
        w(opt + 96 + 14 * 8, 0x2000u, 4);
        w(opt + 96 + 14 * 8 + 4, 72, 4);
        constexpr U32 sec = opt + 224;
        std::memcpy(pe.data() + sec, ".text", 5);
        w(sec + 8, 0x2000u, 4);
        w(sec + 12, 0x2000u, 4);
        w(sec + 16, 0x2000u, 4);
        w(sec + 20, 0x0200u, 4);
        w(sec + 36, 0x60000020u, 4);
        constexpr U32 cli = 0x200;
        w(cli + 0, 72, 4);
        w(cli + 4, 2, 2);
        w(cli + 6, 5, 2);
        w(cli + 8, 0x2800u, 4);
        w(cli + 12, static_cast<U32>(md.size()), 4);
        w(cli + 16, 1, 4);

        std::memcpy(pe.data() + 0x280u, body_bytes.data(), body_bytes.size());
        std::memcpy(pe.data() + 0xa00u, md.data(), md.size());
    }
};

void check_obligations(const types::InstantiationTable& table, const prepare::CallPlan& plan) {
    U32 work = 1u << 24;
    prepare::validate_obligations(table, plan, work);
}

// Section 1: prove_assignment, fold_assignment, ArrayAssignmentProof::fold on 0x06000266.
void test_proof_and_folding(const types::BindingScope& scope, const GetValueAssembly& fixture) {
    types::InstantiationTable table(scope);
    const auto core = *scope.core_library();
    const auto array_type = table.core_type("Array");
    const auto t_i4 = table.primitive(0x08);
    const auto t_str = table.primitive(0x0e);
    const auto t_u1 = table.primitive(0x05);
    const auto t_obj = table.primitive(0x1c);

    const auto internal_get_value = table.declared_method(array_type, kInternalGetValue);
    const auto user_method = table.entry_values({0, fixture.m_get_int_const});
    const auto locals = table.locals(internal_get_value);
    check(locals.size() == 6u, "unexpected 0x06000266 local count");

    check(supports_service(Service::ArrayGetValueQuery), "ArrayGetValueQuery must be non-collecting service");
    check(!supports_service(Service::BoxArrayElement), "BoxArrayElement must NOT be non-collecting service");

    const ValueType vt_array{Kind::Ref, array_type};
    const auto check_local_mask = [&](const ArrayAssignmentProof& proof) {
        check(proof.local(0) == vt_array && proof.local(1) == vt_array &&
              !proof.local(2) && !proof.local(3) && proof.local(4) == vt_array && !proof.local(5),
              "unexpected projected local mask on 0x06000266");
    };

    const Fact arg_i4_arr{FactKind::Array, 4, t_i4};
    const Fact arg_str_arr{FactKind::Array, 4, t_str};
    const Fact arg_reduced{FactKind::MaybeReducedArray, 0x08u};
    const Fact arg_unknown{};

    const auto proof_i4 = prove_assignment(table, internal_get_value, locals, {arg_i4_arr, arg_unknown});
    const auto proof_str = prove_assignment(table, internal_get_value, locals, {arg_str_arr, arg_unknown});
    const auto proof_red = prove_assignment(table, internal_get_value, locals, {arg_reduced, arg_unknown});
    const auto proof_poly = prove_assignment(table, internal_get_value, locals, {arg_unknown, arg_unknown});
    check_local_mask(proof_i4);
    check_local_mask(proof_str);
    check_local_mask(proof_red);
    check_local_mask(proof_poly);

    // Check nullable and ref-bearing struct arrays also prove and fold IsValueType == 1.
    const auto open_nullable = table.bind_type_token(
        internal_get_value, scope.find_type(core, "System", "Nullable`1").token);
    const auto t_null_i4 = table.construct_unary(open_nullable, t_i4);
    const auto t_pair = table.bind_type_token(user_method, fixture.t_pair_with_ref);
    const auto proof_null_i4 = prove_assignment(
        table, internal_get_value, locals, {Fact{FactKind::Array, 2, t_null_i4}, arg_unknown});
    const auto proof_pair = prove_assignment(
        table, internal_get_value, locals, {Fact{FactKind::Array, 2, t_pair}, arg_unknown});

    // Negative prove_assignment controls
    expect_failure([&] { (void)prove_assignment(table, internal_get_value, {}, {arg_i4_arr, arg_unknown}); },
                   Error::Unsupported, "empty locals must reject");
    expect_failure([&] { (void)prove_assignment(table, internal_get_value, locals, {arg_i4_arr}); },
                   Error::Unsupported, "1-arg inputs must reject");
    expect_failure([&] { (void)prove_assignment(table, internal_get_value, locals, {arg_i4_arr, {}, {}}); },
                   Error::Unsupported, "3-arg inputs must reject");
    check(!prove_assignment(table, user_method, table.locals(user_method), {arg_i4_arr})
               .binding(ManagedOp::Call, 0x0600811bu, 0x01u),
          "user method received 0x06000266 projection");

    // Verify all 9 projected sites on 0x06000266 exist with expected service codes.
    const auto b_view = proof_i4.binding(ManagedOp::Call, 0x0600811bu, 0x01u);
    const auto b_elem = proof_i4.binding(ManagedOp::Call, 0x06008157u, 0x08u);
    const auto b_tdesc = proof_i4.binding(ManagedOp::Call, 0x0600816du, 0x10u);
    const auto b_pay = proof_i4.binding(ManagedOp::Call, 0x06007baau, 0x1fu);
    const auto b_tview = proof_i4.binding(ManagedOp::Call, 0x0600816eu, 0x27u);
    const auto b_val = proof_i4.binding(ManagedOp::Call, 0x0600814cu, 0x30u);
    const auto b_csize = proof_i4.binding(ManagedOp::LoadField, 0x04001606u, 0x3au);
    const auto b_box = proof_i4.binding(ManagedOp::Call, 0x0600811au, 0x4cu);
    const auto b_ref = proof_i4.binding(ManagedOp::Call, 0x2b000029u, 0x55u);
    check(b_view && static_cast<Service>(b_view->service) == Service::ArrayTypeView, "bad IL_0001");
    check(b_elem && static_cast<Service>(b_elem->service) == Service::ArrayGetValueQuery, "bad IL_0008");
    check(b_tdesc && static_cast<Service>(b_tdesc->service) == Service::ArrayGetValueQuery, "bad IL_0010");
    check(b_pay && static_cast<Service>(b_pay->service) == Service::ArrayPayload, "bad IL_001f");
    check(b_tview && static_cast<Service>(b_tview->service) == Service::ArrayGetValueQuery, "bad IL_0027");
    check(b_val && static_cast<Service>(b_val->service) == Service::ArrayGetValueQuery, "bad IL_0030");
    check(b_csize && static_cast<Service>(b_csize->service) == Service::ArrayComponentSize, "bad IL_003a");
    check(b_box && static_cast<Service>(b_box->service) == Service::BoxArrayElement &&
          b_box->parameters.size() == 2u &&
          b_box->parameters[0] == ValueType{Kind::Ref, array_type} &&
          b_box->parameters[1] == ValueType{Kind::ByRef, t_u1} &&
          b_box->value == ValueType{Kind::Ref, t_obj}, "bad IL_004c BoxArrayElement binding");
    check(b_ref && static_cast<Service>(b_ref->service) == Service::ArrayGetValueQuery &&
          b_ref->parameters.size() == 1u &&
          b_ref->parameters[0] == ValueType{Kind::ByRef, t_u1} &&
          b_ref->value == ValueType{Kind::ByRef, t_obj}, "bad IL_0055 ReferenceView binding");

    // Wrong op or token at binding site must reject.
    expect_failure([&] { (void)proof_i4.binding(ManagedOp::CallVirt, 0x0600811au, 0x4cu); },
                   Error::Unsupported, "wrong op at IL_004c");
    expect_failure([&] { (void)proof_i4.binding(ManagedOp::Call, 0x06008157u, 0x4cu); },
                   Error::Unsupported, "wrong token at IL_004c");

    // Verify folding rules:
    // - Query::TypeDesc always folds to I32(0) via fold_assignment.
    check(fold_assignment(table, *b_tdesc, &arg_unknown, 1) == Fact{FactKind::I32, 0},
          "TypeDesc must fold to 0");
    // - Query::Value folds to 1 for value/reduced/nullable/ref-struct arrays, 0 for ref arrays,
    //   and stays dynamic (nullopt) for polymorphic System.Array!
    check(proof_i4.fold(table, *b_val, &arg_unknown, 1) == Fact{FactKind::I32, 1}, "i4 Value fold != 1");
    check(proof_red.fold(table, *b_val, &arg_unknown, 1) == Fact{FactKind::I32, 1}, "reduced Value fold != 1");
    check(proof_null_i4.fold(table, *b_val, &arg_unknown, 1) == Fact{FactKind::I32, 1}, "nullable Value fold != 1");
    check(proof_pair.fold(table, *b_val, &arg_unknown, 1) == Fact{FactKind::I32, 1}, "pair Value fold != 1");
    check(proof_str.fold(table, *b_val, &arg_unknown, 1) == Fact{FactKind::I32, 0}, "str Value fold != 0");
    check(!proof_poly.fold(table, *b_val, &arg_unknown, 1).has_value(),
          "polymorphic System.Array Value fold must remain dynamic");
    check(!fold_assignment(table, *b_val, &arg_unknown, 1).has_value(),
          "fold_assignment must not over-fold Value without proof");
}

// Section 2: valid_array_get_value_site & validate_restricted_site tamper matrix.
void test_site_validation_and_tampers(const types::BindingScope& scope, const GetValueAssembly& fixture) {
    types::InstantiationTable table(scope);
    const auto array_type = table.core_type("Array");
    const auto internal_get_value = table.declared_method(array_type, kInternalGetValue);
    const auto classify = table.declared_method(array_type, kCanAssignArrayType);
    const auto cast_each = table.declared_method(array_type, kCopyCastEach);
    const auto user_method = table.entry_values({0, fixture.m_get_int_const});

    const auto locals = table.locals(internal_get_value);
    const auto proof = prove_assignment(table, internal_get_value, locals, {Fact{}, Fact{}});

    auto make_site = [&](U32 token, U32 offset) {
        ir::ManagedSite s{};
        s.op = ManagedOp::Call;
        s.il_offset = offset;
        s.source = 0;
        s.destination = 0;
        s.binding = proof.binding(ManagedOp::Call, token, offset).value();
        s.result = s.binding.value;
        s.count = static_cast<U32>(s.binding.parameters.size());
        for (U32 i = 0; i < s.count; ++i) {
            if (s.binding.parameters[i].kind == Kind::Ref || s.binding.parameters[i].kind == Kind::ByRef) {
                s.roots.push_back({i, s.binding.parameters[i]});
            }
        }
        return s;
    };

    const auto s_elem = make_site(0x06008157u, 0x08u);
    const auto s_tdesc = make_site(0x0600816du, 0x10u);
    const auto s_tview = make_site(0x0600816eu, 0x27u);
    const auto s_val = make_site(0x0600814cu, 0x30u);
    const auto s_ref = make_site(0x2b000029u, 0x55u);
    const auto s_box = make_site(0x0600811au, 0x4cu);

    for (const auto* s : {&s_elem, &s_tdesc, &s_tview, &s_val, &s_ref, &s_box}) {
        check(valid_array_get_value_site(table, internal_get_value, *s), "valid site rejected");
        validate_restricted_site(table, internal_get_value, *s);
    }

    // 2.1 Wrong callers
    for (const auto bad_caller : {classify, cast_each, user_method}) {
        check(!valid_array_get_value_site(table, bad_caller, s_elem), "wrong caller accepted for query");
        check(!valid_array_get_value_site(table, bad_caller, s_box), "wrong caller accepted for box");
        expect_failure([&] { validate_restricted_site(table, bad_caller, s_elem); },
                       Error::Unsupported, "validate_restricted_site accepted wrong caller query");
        expect_failure([&] { validate_restricted_site(table, bad_caller, s_box); },
                       Error::Unsupported, "validate_restricted_site accepted wrong caller box");
    }

    // 2.2 Wrong IL offsets
    {
        auto bad = s_elem;
        bad.il_offset = 0x10u;
        check(!valid_array_get_value_site(table, internal_get_value, bad), "offset swap accepted");
        bad = s_box;
        bad.il_offset = 0x4du;
        check(!valid_array_get_value_site(table, internal_get_value, bad), "bad box offset accepted");
        bad.il_offset = 0x55u;
        check(!valid_array_get_value_site(table, internal_get_value, bad), "box at ref offset accepted");
        expect_failure([&] { validate_restricted_site(table, internal_get_value, bad); },
                       Error::Unsupported, "validate_restricted_site accepted bad box offset");
    }

    // 2.3 Missing roots on ArrayGetValueQuery and BoxArrayElement
    {
        auto bad_q = s_elem;
        bad_q.roots.clear();
        check(!valid_array_get_value_site(table, internal_get_value, bad_q), "missing query root accepted");

        auto bad_b0 = s_box;
        bad_b0.roots.erase(bad_b0.roots.begin()); // drop first (Ref(Array))
        check(!valid_array_get_value_site(table, internal_get_value, bad_b0), "missing box arg0 root accepted");

        auto bad_b1 = s_box;
        bad_b1.roots.pop_back(); // drop first+1 (ByRef<byte>)
        check(!valid_array_get_value_site(table, internal_get_value, bad_b1), "missing box arg1 root accepted");
    }

    // 2.4 Disallowed Query symbols inside ArrayGetValueQuery (Same, CanCast, Primitive, ElementKind, Interface, Check)
    const auto classify_proof = prove_assignment(
        table, classify, table.locals(classify),
        {Fact{FactKind::Array, 2, table.primitive(0x0e)}, Fact{FactKind::Array, 2, table.primitive(0x1c)}});
    for (const auto bad_tok : {0x06008171u, 0x06008173u, 0x0600814fu, 0x06008159u, 0x0600814bu, 0x06008096u}) {
        auto bad = s_val;
        bad.binding.symbol = table.bind_method(classify, bad_tok);
        check(!valid_array_get_value_site(table, internal_get_value, bad), "disallowed query accepted");
        expect_failure([&] { validate_restricted_site(table, internal_get_value, bad); },
                       Error::Unsupported, "validate_restricted_site accepted disallowed query");
    }

    // 2.5 Swap tampers: ArrayGetValueQuery <-> ArrayAssignmentQuery / PrimitiveAssignmentQuery, BoxArrayElement <-> BoxValue
    {
        auto swap_prim = s_val;
        swap_prim.binding.service = static_cast<U32>(Service::ArrayPrimitiveAssignmentQuery);
        check(!valid_primitive_assignment_site(table, internal_get_value, swap_prim),
              "primitive assignment accepted in 0x06000266");
        expect_failure([&] { validate_restricted_site(table, internal_get_value, swap_prim); },
                       Error::Unsupported, "swap to ArrayPrimitiveAssignmentQuery accepted");

        auto swap_box = s_box;
        swap_box.binding.service = static_cast<U32>(Service::BoxValue);
        expect_failure([&] { validate_restricted_site(table, internal_get_value, swap_box); },
                       Error::Unsupported, "swap BoxArrayElement -> BoxValue accepted");

        ir::ManagedSite from_classify{};
        from_classify.op = ManagedOp::Call;
        from_classify.il_offset = 0x08u;
        from_classify.binding = classify_proof.binding(ManagedOp::Call, 0x06008157u, 0x06u).value();
        from_classify.binding.service = static_cast<U32>(Service::ArrayGetValueQuery);
        from_classify.result = from_classify.binding.value;
        from_classify.count = 1;
        from_classify.roots.push_back({0, from_classify.binding.parameters[0]});
        check(!valid_array_get_value_site(table, classify, from_classify),
              "ArrayGetValueQuery accepted inside 0x06000265");
    }

    // 2.6 Structural flag / op / destination / duplicate IL_004c tamper
    {
        auto bad_op = s_box;
        bad_op.op = ManagedOp::CallVirt;
        check(!valid_array_get_value_site(table, internal_get_value, bad_op), "CallVirt box accepted");

        auto bad_dst = s_box;
        bad_dst.destination = 1;
        check(!valid_array_get_value_site(table, internal_get_value, bad_dst), "src != dst box accepted");

        auto bad_flag = s_box;
        bad_flag.binding.writes_receiver = true;
        check(!valid_array_get_value_site(table, internal_get_value, bad_flag), "writes_receiver box accepted");

        auto bad_ro = s_box;
        bad_ro.binding.readonly_receiver = true;
        check(!valid_array_get_value_site(table, internal_get_value, bad_ro), "readonly_receiver box accepted");

        auto bad_cons = s_elem;
        bad_cons.binding.constrained_type = array_type;
        check(!valid_array_get_value_site(table, internal_get_value, bad_cons), "constrained query accepted");

        ir::CheckedMethod dup_checked{};
        dup_checked.sites.push_back(s_box);
        dup_checked.instructions.push_back({Op::Managed, s_box.source, 0, s_box.count, s_box.il_offset});
        check(valid_array_get_value_site(table, internal_get_value, s_box, &dup_checked),
              "unique BoxArrayElement site rejected");
        dup_checked.instructions.push_back({Op::Managed, s_box.source, 0, s_box.count, s_box.il_offset});
        check(!valid_array_get_value_site(table, internal_get_value, s_box, &dup_checked),
              "duplicate BoxArrayElement site accepted");
    }
}

// Section 3: Direct execute_service(ArrayGetValueQuery) runtime positive & tamper matrix.
void test_execute_service_queries(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack(1, 16);
    vm::ManagedValues values(stack, heap.heap());

    const auto array_type = table.core_type("Array");
    const auto t_i4 = table.primitive(0x08);
    const auto t_str = table.primitive(0x0e);
    const auto t_obj = table.primitive(0x1c);
    const auto internal_get_value = table.declared_method(array_type, kInternalGetValue);
    const auto proof = prove_assignment(table, internal_get_value, table.locals(internal_get_value), {Fact{}, Fact{}});

    stack.enter({internal_get_value, kInternalGetValue, 16, 0}, nullptr, 0);
    values.push();

    const auto invoke = [&](U32 token, U32 offset) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.il_offset = offset;
        site.binding = proof.binding(ManagedOp::Call, token, offset).value();
        site.result = site.binding.value;
        site.count = static_cast<U32>(site.binding.parameters.size());
        execute_service(site, values, heap, layouts);
    };

    const auto ints = heap.allocate(table.szarray(t_i4), 3);
    const auto strings = heap.allocate(table.szarray(t_str), 2);
    const auto objs = heap.allocate(table.szarray(t_obj), 2);

    // Element / TableView / TypeDesc / Value positive checks
    values.set_reference(0, ints);
    invoke(0x06008157u, 0x08u);
    check(values.reference(0).address == ints.address, "Element changed int[] ref");

    values.set_reference(0, ints);
    invoke(0x0600814cu, 0x30u);
    check(values.load_bits(0) == 1u, "Value(int[]) != 1");

    values.set_reference(0, strings);
    invoke(0x0600814cu, 0x30u);
    check(values.load_bits(0) == 0u, "Value(string[]) != 0");

    values.set_reference(0, objs);
    invoke(0x0600814cu, 0x30u);
    check(values.load_bits(0) == 0u, "Value(object[]) != 0");

    values.set_reference(4, ints);
    values.set_address(0, values.local(4, layouts.storage(array_type)));
    invoke(0x0600816du, 0x10u);
    check(values.load_bits(0) == 0u, "TypeDesc(int[]) != 0");

    values.set_address(0, values.local(4, layouts.storage(array_type)));
    invoke(0x0600816eu, 0x27u);
    check(values.reference(0).address == ints.address, "TableView(int[]) mismatch");

    // Null array throws NullReference
    values.set_reference(0, {});
    expect_object_fault([&] { invoke(0x06008157u, 0x08u); }, vm::FaultKind::NullReference,
                        "Element(null)");
    values.set_reference(0, {});
    expect_object_fault([&] { invoke(0x0600814cu, 0x30u); }, vm::FaultKind::NullReference,
                        "Value(null)");
    values.set_reference(4, {});
    values.set_address(0, values.local(4, layouts.storage(array_type)));
    expect_object_fault([&] { invoke(0x0600816du, 0x10u); }, vm::FaultKind::NullReference,
                        "TypeDesc(null)");

    // ReferenceView positive: string[] full payload -> physically read-only ByRef<object>!
    const auto str_elem = heap.empty_string();
    vm::ManagedAccess::elements(heap.heap(), strings, 0, 1).store_reference(str_elem);
    values.set_address(0, vm::ManagedAccess::elements(heap.heap(), strings, 0, 2));
    invoke(0x2b000029u, 0x55u);
    const auto ro_view = values.address(0);
    check(!ro_view.writable_storage() && ro_view.is_read_only_plain(),
          "ReferenceView must return physically read-only ByRef<object>");
    check(ro_view.slice(0, layouts.storage(t_obj).size_bytes()).load_reference().address == str_elem.address,
          "ReferenceView lost element reference");
    expect_failure([&] {
        ro_view.slice(0, layouts.storage(t_obj).size_bytes()).store_reference(str_elem);
    }, Error::Unsupported, "write through ReferenceView must fail closed");

    // ReferenceView tamper 1: value-type int[] MUST be rejected!
    values.set_address(0, vm::ManagedAccess::elements(heap.heap(), ints, 0, 3));
    expect_failure([&] { invoke(0x2b000029u, 0x55u); },
                   Error::Unsupported, "ReferenceView on int[] must reject");

    // ReferenceView tamper 2: truncated slice of string[] MUST be rejected!
    values.set_address(0, vm::ManagedAccess::elements(heap.heap(), strings, 0, 1));
    expect_failure([&] { invoke(0x2b000029u, 0x55u); },
                   Error::Unsupported, "ReferenceView on truncated slice must reject");

    // ReferenceView tamper 3: shifted slice of string[] MUST be rejected!
    values.set_address(0, vm::ManagedAccess::elements(heap.heap(), strings, 1, 1));
    expect_failure([&] { invoke(0x2b000029u, 0x55u); },
                   Error::Unsupported, "ReferenceView on shifted slice must reject");

    // Calling execute_service directly with BoxArrayElement MUST fail closed!
    expect_failure([&] { invoke(0x0600811au, 0x4cu); },
                   Error::Unsupported, "execute_service must refuse BoxArrayElement");
}

// Section 4: Static AOT (!plan.instances) refusal + direct BoxArrayElement runtime defense-in-depth guards.
void test_aot_refusal_and_box_runtime_guards(const types::BindingScope& scope,
                                             const GetValueAssembly& fixture) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    const auto core = *scope.core_library();
    const auto array_type = table.core_type("Array");
    const auto t_i4 = table.primitive(0x08);
    const auto t_u1 = table.primitive(0x05);
    const auto t_obj = table.primitive(0x1c);
    const auto t_nint = table.primitive(0x18);
    const auto internal_get_value = table.declared_method(array_type, kInternalGetValue);
    const auto proof = prove_assignment(table, internal_get_value, table.locals(internal_get_value), {Fact{}, Fact{}});

    // 4.1 Static AOT (!table) refusal:
    // Both a real scalar-entry plan containing 0x06000266 AND isolated 1-site plans with
    // instances = nullptr MUST be rejected by runtime::compile_calls!
    {
        const auto entry = table.entry({0, fixture.m_box_loop_oom});
        auto plan = prepare::plan_managed(table, entry);
        check_obligations(table, plan);
        {
            vm::StaticState statics;
            (void)runtime::compile_calls(plan, statics);
        }
        plan.instances = nullptr;
        vm::StaticState statics;
        expect_failure([&] { (void)runtime::compile_calls(plan, statics); },
                       Error::InternalError, "static AOT !table must refuse plan with virtual/0x06000266 sites");
    }

    auto build_single_service_aot_plan = [&](Service svc, U32 token, U32 offset) {
        prepare::CallPlan plan{};
        plan.entry = 1;
        plan.instances = nullptr; // Static AOT (no InstantiationTable)
        prepare::PlannedMethod m{};
        m.id = 1;
        m.owner = 1;
        m.definition = {0, fixture.m_tamper_box_scalar};
        m.checked.argument_count = 1;
        m.checked.slot_count = 4;
        m.checked.returns_value = true;
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.il_offset = offset;
        site.source = 0;
        site.destination = 0;
        site.binding = proof.binding(ManagedOp::Call, token, offset).value();
        site.binding.service = static_cast<U32>(svc);
        site.result = site.binding.value;
        site.count = static_cast<U32>(site.binding.parameters.size());
        for (U32 i = 0; i < site.count; ++i) {
            if (site.binding.parameters[i].kind == Kind::Ref || site.binding.parameters[i].kind == Kind::ByRef) {
                site.roots.push_back({i, site.binding.parameters[i]});
            }
        }
        m.checked.sites.push_back(site);
        m.checked.instructions.push_back({Op::Managed, site.source, 0, site.count, site.il_offset});
        m.checked.instructions.push_back({Op::Ret, 0, 0, 0, site.il_offset + 4u});
        plan.types.push_back({1, 0, 0, false, false});
        plan.methods.push_back(std::move(m));
        return plan;
    };

    {
        vm::StaticState statics;
        auto p_q = build_single_service_aot_plan(Service::ArrayGetValueQuery, 0x0600814cu, 0x30u);
        expect_failure([&] { (void)runtime::compile_calls(p_q, statics); },
                       Error::Unsupported, "static AOT !table must refuse ArrayGetValueQuery");
        auto p_b = build_single_service_aot_plan(Service::BoxArrayElement, 0x0600811au, 0x4cu);
        expect_failure([&] { (void)runtime::compile_calls(p_b, statics); },
                       Error::Unsupported, "static AOT !table must refuse BoxArrayElement");
    }

    // 4.2 Direct BoxArrayElement runtime defense-in-depth guards in call_driver.cpp.
    // Build a minimal verified CallPlan whose entry TamperBoxEntry(arr, addr_arr, mode) calls
    // a minimal 0x06000266 CheckedMethod executing:
    //   mode == 0: addr = ArrayPayload(addr_arr); BoxArrayElement(arr, addr)
    //   mode == 1: addr = AddBytesNativeInt(ArrayPayload(addr_arr), 1); BoxArrayElement(arr, addr)
    //   mode == 2: addr = NullLocation(); BoxArrayElement(arr, addr)
    const auto b_pay = proof.binding(ManagedOp::Call, 0x06007baau, 0x1fu).value();
    const auto b_box = proof.binding(ManagedOp::Call, 0x0600811au, 0x4cu).value();
    const auto entry_id = table.entry_values({0, fixture.m_tamper_box_entry});
    const auto entry_owner = table.method(entry_id).owner;
    const auto add_bytes_sym = table.bind_method(internal_get_value, 0x2b000028u);

    const auto seed_plan = prepare::plan_managed(table, table.entry({0, fixture.m_box_loop_oom}));

    auto run_direct_box = [&](vm::ManagedHeap& heap, gc::ObjectRef arr, gc::ObjectRef addr_arr,
                              int mode, runtime::CallStatus& status,
                              gc::ObjectRef* exc_out = nullptr) -> gc::ObjectRef {
        auto plan = prepare::plan_host(table, entry_id, {});
        for (const auto& t : seed_plan.types) {
            if (std::none_of(plan.types.begin(), plan.types.end(),
                             [&](const auto& x) { return x.id == t.id; })) {
                plan.types.push_back(t);
            }
        }
        plan.methods.clear();

        // Method 0: entry TamperBoxEntry(object arr, object addr_arr, int mode) -> object
        // Copies args directly to 0x06000266 stub (which accepts 3 slots: arr, addr_arr, mode).
        prepare::PlannedMethod pm_entry{};
        pm_entry.id = entry_id;
        pm_entry.owner = entry_owner;
        pm_entry.definition = {0, fixture.m_tamper_box_entry};
        pm_entry.checked.argument_count = 3;
        pm_entry.checked.slot_count = 4;
        pm_entry.checked.returns_value = true;
        ir::ManagedSite ret_obj{};
        ret_obj.op = ManagedOp::Return;
        ret_obj.il_offset = 4;
        ret_obj.source = 0;
        ret_obj.count = 1;
        ret_obj.destination = 0;
        ret_obj.roots.push_back({0, ValueType{Kind::Ref, t_obj}});
        pm_entry.checked.sites.push_back(ret_obj);
        // Call 0x06000266 with slots 0..2, return object in slot 0
        pm_entry.checked.instructions.push_back({Op::Call, 0, internal_get_value, 3, 0});
        pm_entry.checked.instructions.push_back({Op::Managed, 0, 0, 1, 4});
        plan.methods.push_back(std::move(pm_entry));

        // Method 1: genuine 0x06000266 id/definition with only the exact address setup + IL_004c BoxArrayElement.
        prepare::PlannedMethod pm_box{};
        pm_box.id = internal_get_value;
        pm_box.owner = array_type;
        pm_box.definition = table.method(internal_get_value).definition;
        pm_box.checked.argument_count = 3;
        pm_box.checked.slot_count = 6;
        pm_box.checked.returns_value = true;

        // Site 0: ArrayPayload(slot 1 -> slot 1)
        ir::ManagedSite s_pay{};
        s_pay.op = ManagedOp::Call;
        s_pay.il_offset = 0x1fu;
        s_pay.source = 1;
        s_pay.destination = 1;
        s_pay.count = 1;
        s_pay.binding = b_pay;
        s_pay.result = b_pay.value;
        s_pay.roots.push_back({0, ValueType{Kind::Ref, array_type}});
        s_pay.roots.push_back({1, ValueType{Kind::Ref, array_type}});

        // Site 1: AddBytesNativeInt(slot 1, slot 2 -> slot 1) with delta=1
        ir::ManagedSite s_add{};
        s_add.op = ManagedOp::Call;
        s_add.il_offset = 0x41u;
        s_add.source = 1;
        s_add.destination = 1;
        s_add.count = 2;
        s_add.binding.symbol = add_bytes_sym;
        s_add.binding.service = static_cast<U32>(Service::AddBytesNativeInt);
        s_add.binding.parameters = {ValueType{Kind::ByRef, t_u1}, ValueType{Kind::NativeInt, t_nint}};
        s_add.binding.value = ValueType{Kind::ByRef, t_u1};
        s_add.result = s_add.binding.value;
        s_add.roots.push_back({0, ValueType{Kind::Ref, array_type}});
        s_add.roots.push_back({1, ValueType{Kind::ByRef, t_u1}});

        // Site 2: NullLocation(-> slot 1)
        ir::ManagedSite s_null{};
        s_null.op = ManagedOp::Call;
        s_null.il_offset = 0x45u;
        s_null.source = 1;
        s_null.destination = 1;
        s_null.count = 0;
        s_null.binding.service = static_cast<U32>(Service::NullLocation);
        s_null.binding.value = ValueType{Kind::ByRef, t_u1};
        s_null.result = s_null.binding.value;
        s_null.roots.push_back({0, ValueType{Kind::Ref, array_type}});

        // Site 3: BoxArrayElement(slot 0 = arr, slot 1 = elem_addr -> slot 0) at IL_004c
        ir::ManagedSite s_box{};
        s_box.op = ManagedOp::Call;
        s_box.il_offset = 0x4cu;
        s_box.source = 0;
        s_box.destination = 0;
        s_box.count = 2;
        s_box.binding = b_box;
        s_box.result = b_box.value;
        s_box.roots.push_back({0, ValueType{Kind::Ref, array_type}});
        s_box.roots.push_back({1, ValueType{Kind::ByRef, t_u1}});

        if (mode == 2) {
            pm_box.checked.sites.push_back(s_null);
            pm_box.checked.sites.push_back(s_box);
            pm_box.checked.instructions.push_back({Op::Managed, s_null.source, 0, s_null.count, s_null.il_offset});
            pm_box.checked.instructions.push_back({Op::Managed, s_box.source, 1, s_box.count, s_box.il_offset});
        } else if (mode == 1) {
            pm_box.checked.sites.push_back(s_pay);
            pm_box.checked.sites.push_back(s_add);
            pm_box.checked.sites.push_back(s_box);
            pm_box.checked.instructions.push_back({Op::Managed, s_pay.source, 0, s_pay.count, s_pay.il_offset});
            pm_box.checked.instructions.push_back({Op::Managed, s_add.source, 1, s_add.count, s_add.il_offset});
            pm_box.checked.instructions.push_back({Op::Managed, s_box.source, 2, s_box.count, s_box.il_offset});
        } else {
            pm_box.checked.sites.push_back(s_pay);
            pm_box.checked.sites.push_back(s_box);
            pm_box.checked.instructions.push_back({Op::Managed, s_pay.source, 0, s_pay.count, s_pay.il_offset});
            pm_box.checked.instructions.push_back({Op::Managed, s_box.source, 1, s_box.count, s_box.il_offset});
        }
        ir::ManagedSite ret_box{};
        ret_box.op = ManagedOp::Return;
        ret_box.il_offset = 0x69u;
        ret_box.source = 0;
        ret_box.count = 1;
        ret_box.destination = 0;
        ret_box.roots.push_back({0, ValueType{Kind::Ref, t_obj}});
        const auto ret_idx = static_cast<U32>(pm_box.checked.sites.size());
        pm_box.checked.sites.push_back(ret_box);
        pm_box.checked.instructions.push_back({Op::Managed, 0, ret_idx, 1, 0x69u});
        plan.methods.push_back(std::move(pm_box));

        vm::StaticState statics;
        const auto program = runtime::compile_calls(plan, statics);
        runtime::ManagedServices services{table, layouts, heap};
        const runtime::HostValue args[3] = {
            {5, 0, arr},
            {5, 0, addr_arr},
            {1, static_cast<U64>(mode == 1 ? 1u : 0u), {}},
        };
        runtime::HostCall call{args, 3};
        interp::Execution exec{4096};
        try {
            runtime::invoke_values(program, statics, call, exec, {}, &status, &services);
        } catch (...) {
            if (exc_out) *exc_out = call.exception;
            throw;
        }
        if (exc_out) *exc_out = call.exception;
        return call.result.object;
    };

    const auto open_nullable = table.bind_type_token(
        internal_get_value, scope.find_type(core, "System", "Nullable`1").token);
    const auto t_null_i4 = table.construct_unary(open_nullable, t_i4);

    {
        vm::ManagedHeap heap(table, layouts);
        const auto ints1 = heap.allocate(table.szarray(t_i4), 2);
        const auto ints2 = heap.allocate(table.szarray(t_i4), 2);
        const auto empty_ints = heap.allocate(table.szarray(t_i4), 0);
        const auto objs = heap.allocate(table.szarray(t_obj), 2);
        const auto empty_null_arr = heap.allocate(table.szarray(t_null_i4), 1);

        const auto nre_type = table.core_type("NullReferenceException");

        // Guard 1: null array -> NullReferenceException (Error::ManagedException, faulted == true)
        {
            runtime::CallStatus st{};
            gc::ObjectRef exc{};
            expect_failure([&] { (void)run_direct_box(heap, {}, ints1, 0, st, &exc); },
                           Error::ManagedException, "BoxArrayElement(null) must fault with NullReference");
            check(exc.address && heap.type_id(exc) == nre_type,
                  "BoxArrayElement(null) expected NullReferenceException");
        }
        // Guard 2: reference-element array (object[]) -> Unsupported
        {
            runtime::CallStatus st{};
            expect_failure([&] { (void)run_direct_box(heap, objs, objs, 0, st); },
                           Error::Unsupported, "BoxArrayElement(object[]) must reject");
        }
        // Guard 3: empty value-type array (int[0]) -> Unsupported
        {
            runtime::CallStatus st{};
            expect_failure([&] { (void)run_direct_box(heap, empty_ints, empty_ints, 0, st); },
                           Error::Unsupported, "BoxArrayElement(int[0]) must reject");
        }
        // Guard 4: misaligned byte& (dist = 1 inside int[2]) -> Unsupported
        {
            runtime::CallStatus st{};
            expect_failure([&] { (void)run_direct_box(heap, ints1, ints1, 1, st); },
                           Error::Unsupported, "BoxArrayElement(misaligned byte&) must reject");
        }
        // Guard 5: cross-array byte& (owner == ints2 != ints1) -> Unsupported
        {
            runtime::CallStatus st{};
            expect_failure([&] { (void)run_direct_box(heap, ints1, ints2, 0, st); },
                           Error::Unsupported, "BoxArrayElement(cross-array byte&) must reject");
        }
        // Guard 6: null byref (NullLocation) -> rejected fail-closed by null-borrow obligation
        {
            runtime::CallStatus st{};
            expect_failure([&] { (void)run_direct_box(heap, ints1, ints1, 2, st); },
                           Error::Unsupported, "BoxArrayElement(null byref) must reject");
            check(!st.wrote_heap, "BoxArrayElement(null byref) must not write heap");
        }
        // Guard 7: empty Nullable<int> -> returns null with ZERO allocation and wrote_heap == false!
        {
            runtime::CallStatus st{};
            const auto res = run_direct_box(heap, empty_null_arr, empty_null_arr, 0, st);
            check(!st.faulted && !res.address && !st.wrote_heap,
                  "empty Nullable<int> must return null with wrote_heap == false");
        }
    }

    // Guard 8: OOM during BoxArrayElement -> Error::OutOfMemory and wrote_heap == false!
    {
        // Tight object_limit == 1: allocating ints1 uses the sole slot, so boxing fails OOM.
        vm::ManagedHeap tight_heap(table, layouts, 16u << 20, 1u);
        const auto ints1 = tight_heap.allocate(table.szarray(t_i4), 2);
        runtime::CallStatus st{};
        expect_failure([&] { (void)run_direct_box(tight_heap, ints1, ints1, 0, st); },
                       Error::LimitExceeded, "BoxArrayElement OOM must throw LimitExceeded");
        check(!st.wrote_heap, "BoxArrayElement OOM must leave wrote_heap == false");
    }
}

// Section 5: Live end-to-end CoreLib Array::GetValue(int32) execution (Normal + Stress GC + OOM).
void test_live_e2e_get_value(const types::BindingScope& scope, const GetValueAssembly& fixture) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    const auto core = *scope.core_library();
    const auto t_i4 = table.primitive(0x08);
    const auto t_f32 = table.primitive(0x0c);
    const auto t_f64 = table.primitive(0x0d);
    const auto t_obj = table.primitive(0x1c);

    const auto entry_seed = table.entry_values({0, fixture.m_get_int_const});
    const auto core_seed = table.declared_method(table.core_type("Array"), kInternalGetValue);
    const auto t_dayofweek = table.bind_type_token(
        core_seed, scope.find_type(core, "System", "DayOfWeek").token);
    const auto t_pair = table.bind_type_token(entry_seed, fixture.t_pair_with_ref);
    const auto t_padded = table.bind_type_token(entry_seed, fixture.t_padded_pair);

    auto compile_host_entry = [&](U32 token, vm::StaticState& statics) {
        const auto entry = table.entry_values({0, token});
        const auto plan = prepare::plan_host(table, entry, {});
        check_obligations(table, plan);
        for (const auto& m : plan.methods) {
            const auto code = interp::encode(m.checked);
            interp::verify_encoding(m.checked, code);
        }
        return runtime::compile_calls(plan, statics);
    };

    auto invoke_obj = [&](const runtime::CallProgram& program, vm::StaticState& statics,
                          vm::ManagedHeap& heap, const runtime::HostValue* args, U32 count,
                          bool stress_gc, runtime::CallStatus& status) -> gc::ObjectRef {
        runtime::ManagedServices services{table, layouts, heap, stress_gc};
        runtime::HostCall call{args, count};
        interp::Execution exec{500000};
        runtime::invoke_values(program, statics, call, exec, {}, &status, &services);
        check(!status.faulted && call.result.kind == 5u, "host call faulted or non-object result");
        if (stress_gc) {
            check(status.stress_collections > 0, "expected stress_collections > 0");
        }
        return call.result.object;
    };

    // 5.1 GetIntConst: deep-copy isolation + Normal & Stress GC
    {
        vm::StaticState statics;
        const auto program = compile_host_entry(fixture.m_get_int_const, statics);
        for (const bool stress : {false, true}) {
            for (const std::int32_t expected : {0x12345678, -42, 0, INT32_MIN}) {
                vm::ManagedHeap heap(table, layouts);
                runtime::CallStatus st{};
                const runtime::HostValue args[1] = {{1, static_cast<U32>(expected), {}}};
                const auto boxed = invoke_obj(program, statics, heap, args, 1, stress, st);
                check(boxed.address && heap.type_id(boxed) == t_i4, "GetIntConst wrong boxed type");
                const auto actual = static_cast<std::int32_t>(
                    vm::ManagedAccess::payload(heap.heap(), boxed).load_bits());
                check(actual == expected, "GetIntConst value mismatch or source mutation leaked");
            }
        }
    }

    // 5.2 GetFloatBitExact: -0.0f & distinct qNaN / sNaN 32-bit payloads
    {
        vm::StaticState statics;
        const auto program = compile_host_entry(fixture.m_get_float_bits, statics);
        const std::array<U32, 7> patterns = {
            0x00000000u, // +0.0f
            0x80000000u, // -0.0f
            0x7fc00000u, // canonical qNaN
            0x7fc12345u, // custom positive qNaN
            0xffc54321u, // custom negative qNaN
            0x7f800001u, // positive sNaN
            0xff800005u, // negative sNaN
        };
        for (const bool stress : {false, true}) {
            for (const U32 bits : patterns) {
                vm::ManagedHeap heap(table, layouts);
                runtime::CallStatus st{};
                const runtime::HostValue args[1] = {{3, bits, {}}};
                const auto boxed = invoke_obj(program, statics, heap, args, 1, stress, st);
                check(boxed.address && heap.type_id(boxed) == t_f32, "GetFloatBitExact wrong type");
                const auto actual = static_cast<U32>(
                    vm::ManagedAccess::payload(heap.heap(), boxed).load_bits());
                check(actual == bits, "GetFloatBitExact bit pattern altered");
            }
        }
    }

    // 5.3 GetDoubleBitExact: -0.0 & distinct qNaN / sNaN 64-bit payloads
    {
        vm::StaticState statics;
        const auto program = compile_host_entry(fixture.m_get_double_bits, statics);
        const std::array<U64, 7> patterns = {
            0x0000000000000000ull, // +0.0
            0x8000000000000000ull, // -0.0
            0x7ff8000000000000ull, // canonical qNaN
            0x7ff8123456789abcull, // custom positive qNaN
            0xfff8fedcba987654ull, // custom negative qNaN
            0x7ff0000000000001ull, // positive sNaN
            0xfff0000000000007ull, // negative sNaN
        };
        for (const bool stress : {false, true}) {
            for (const U64 bits : patterns) {
                vm::ManagedHeap heap(table, layouts);
                runtime::CallStatus st{};
                const runtime::HostValue args[1] = {{4, bits, {}}};
                const auto boxed = invoke_obj(program, statics, heap, args, 1, stress, st);
                check(boxed.address && heap.type_id(boxed) == t_f64, "GetDoubleBitExact wrong type");
                const auto actual = vm::ManagedAccess::payload(heap.heap(), boxed).load_bits();
                check(actual == bits, "GetDoubleBitExact bit pattern altered");
            }
        }
    }

    // 5.4 GetEnumBox: runtime type MUST be DayOfWeek (!= Int32)
    {
        vm::StaticState statics;
        const auto program = compile_host_entry(fixture.m_get_enum_box, statics);
        for (const bool stress : {false, true}) {
            vm::ManagedHeap heap(table, layouts);
            runtime::CallStatus st{};
            const runtime::HostValue args[1] = {{1, 5u, {}}}; // DayOfWeek.Friday
            const auto boxed = invoke_obj(program, statics, heap, args, 1, stress, st);
            check(boxed.address && heap.type_id(boxed) == t_dayofweek && heap.type_id(boxed) != t_i4,
                  "GetEnumBox lost DayOfWeek runtime type");
            check(vm::ManagedAccess::payload(heap.heap(), boxed).load_bits() == 5u,
                  "GetEnumBox wrong enum value");
        }
    }

    // 5.5 GetRefIdentity & GetStringIdentity: exact ReferenceEquals & null preservation
    {
        vm::StaticState statics_obj;
        const auto prog_obj = compile_host_entry(fixture.m_get_ref_identity, statics_obj);
        vm::StaticState statics_str;
        const auto prog_str = compile_host_entry(fixture.m_get_string_identity, statics_str);
        for (const bool stress : {false, true}) {
            {
                vm::ManagedHeap heap(table, layouts);
                const auto sentinel = heap.allocate(t_obj);
                runtime::CallStatus st{};
                const runtime::HostValue args[1] = {{5, 0, sentinel}};
                const auto res = invoke_obj(prog_obj, statics_obj, heap, args, 1, stress, st);
                check(res.address == sentinel.address, "GetRefIdentity broke ReferenceEquals");
            }
            {
                vm::ManagedHeap heap(table, layouts);
                runtime::CallStatus st{};
                const runtime::HostValue args[1] = {{5, 0, {}}};
                const auto res = invoke_obj(prog_obj, statics_obj, heap, args, 1, stress, st);
                check(!res.address, "GetRefIdentity(null) returned non-null");
            }
            {
                vm::ManagedHeap heap(table, layouts);
                const auto empty_str = heap.empty_string();
                runtime::CallStatus st{};
                const runtime::HostValue args[1] = {{5, 0, empty_str}};
                const auto res = invoke_obj(prog_str, statics_str, heap, args, 1, stress, st);
                check(res.address == empty_str.address, "GetStringIdentity broke ReferenceEquals");
            }
            {
                vm::ManagedHeap heap(table, layouts);
                runtime::CallStatus st{};
                const runtime::HostValue args[1] = {{5, 0, {}}};
                const auto res = invoke_obj(prog_str, statics_str, heap, args, 1, stress, st);
                check(!res.address, "GetStringIdentity(null) returned non-null");
            }
        }
    }

    // 5.6 GetNullableInt: empty -> null, present -> boxed System.Int32
    {
        vm::StaticState statics;
        const auto program = compile_host_entry(fixture.m_get_nullable_int, statics);
        for (const bool stress : {false, true}) {
            vm::ManagedHeap heap(table, layouts);
            runtime::CallStatus st{};
            {
                const runtime::HostValue args[2] = {{1, 0u, {}}, {1, 99u, {}}};
                const auto res = invoke_obj(program, statics, heap, args, 2, stress, st);
                check(!res.address, "empty Nullable<int> must box to null");
            }
            {
                const runtime::HostValue args[2] = {{1, 1u, {}}, {1, 0x33445566u, {}}};
                const auto res = invoke_obj(program, statics, heap, args, 2, stress, st);
                check(res.address && heap.type_id(res) == t_i4,
                      "non-empty Nullable<int> must unwrap to boxed Int32");
                check(vm::ManagedAccess::payload(heap.heap(), res).load_bits() == 0x33445566u,
                      "non-empty Nullable<int> wrong payload");
            }
        }
    }

    // 5.7 GetRefStruct: ref-bearing struct deep-copy isolation & GC-root preservation under Stress GC
    {
        vm::StaticState statics;
        const auto program = compile_host_entry(fixture.m_get_ref_struct, statics);
        const auto f_key_id = table.bind_field(entry_seed, fixture.f_pair_key);
        const auto f_tag_id = table.bind_field(entry_seed, fixture.f_pair_tag);
        const auto key_off = layouts.field_offset(f_key_id);
        const auto tag_off = layouts.field_offset(f_tag_id);
        const auto ref_width = layouts.storage(t_obj).size_bytes();

        for (const bool stress : {false, true}) {
            vm::ManagedHeap heap(table, layouts);
            const auto tag = heap.allocate(t_obj);
            runtime::CallStatus st{};
            const runtime::HostValue args[2] = {{1, 777u, {}}, {5, 0, tag}};
            const auto boxed = invoke_obj(program, statics, heap, args, 2, stress, st);
            check(boxed.address && heap.type_id(boxed) == t_pair, "GetRefStruct wrong boxed type");
            const auto pay = vm::ManagedAccess::payload(heap.heap(), boxed);
            check(pay.slice(key_off, 4).load_bits() == 777u, "GetRefStruct Key mutated or wrong");
            check(pay.slice(tag_off, ref_width).load_reference().address == tag.address,
                  "GetRefStruct Tag reference lost or mutated");
        }
    }

    // 5.8 GetPaddedStruct: interior-padded 16B struct deep-copy isolation
    {
        vm::StaticState statics;
        const auto program = compile_host_entry(fixture.m_get_padded_struct, statics);
        const auto f_tag_id = table.bind_field(entry_seed, fixture.f_padded_tag);
        const auto f_val_id = table.bind_field(entry_seed, fixture.f_padded_val);
        const auto tag_off = layouts.field_offset(f_tag_id);
        const auto val_off = layouts.field_offset(f_val_id);
        check(layouts.storage(t_padded).size_bytes() == 16u && val_off == 8u,
              "unexpected PaddedPair layout");

        for (const bool stress : {false, true}) {
            vm::ManagedHeap heap(table, layouts);
            runtime::CallStatus st{};
            const U64 expected_val = 0x1122334455667788ull;
            const runtime::HostValue args[2] = {{1, 0x5au, {}}, {2, expected_val, {}}};
            const auto boxed = invoke_obj(program, statics, heap, args, 2, stress, st);
            check(boxed.address && heap.type_id(boxed) == t_padded, "GetPaddedStruct wrong boxed type");
            const auto pay = vm::ManagedAccess::payload(heap.heap(), boxed);
            check(pay.slice(tag_off, 1).load_bits() == 0x5au &&
                  pay.slice(val_off, 8).load_bits() == expected_val,
                  "GetPaddedStruct field mismatch or source mutation leaked");
        }
    }

    // 5.9 GetNullableRefStruct: Nullable<PairWithRef> empty -> null, present -> boxed PairWithRef under Stress GC
    {
        vm::StaticState statics;
        const auto program = compile_host_entry(fixture.m_get_nullable_ref_struct, statics);
        const auto f_key_id = table.bind_field(entry_seed, fixture.f_pair_key);
        const auto f_tag_id = table.bind_field(entry_seed, fixture.f_pair_tag);
        const auto key_off = layouts.field_offset(f_key_id);
        const auto tag_off = layouts.field_offset(f_tag_id);
        const auto ref_width = layouts.storage(t_obj).size_bytes();

        for (const bool stress : {false, true}) {
            vm::ManagedHeap heap(table, layouts);
            const auto tag = heap.allocate(t_obj);
            runtime::CallStatus st{};
            {
                const runtime::HostValue args[3] = {{1, 0u, {}}, {1, 909u, {}}, {5, 0, tag}};
                const auto res = invoke_obj(program, statics, heap, args, 3, stress, st);
                check(!res.address, "empty Nullable<PairWithRef> must box to null");
            }
            {
                const runtime::HostValue args[3] = {{1, 1u, {}}, {1, 909u, {}}, {5, 0, tag}};
                const auto res = invoke_obj(program, statics, heap, args, 3, stress, st);
                check(res.address && heap.type_id(res) == t_pair,
                      "non-empty Nullable<PairWithRef> must box to PairWithRef");
                const auto pay = vm::ManagedAccess::payload(heap.heap(), res);
                check(pay.slice(key_off, 4).load_bits() == 909u &&
                      pay.slice(tag_off, ref_width).load_reference().address == tag.address,
                      "non-empty Nullable<PairWithRef> fields lost or mutated");
            }
        }
    }

    // 5.10 GetPolymorphic: calling Array.GetValue(0) on int[2] and object[2] in one method
    //      joins distinct element types to element_type == 0, so Array::GetValue(int) clears
    //      0x06000266 cleanly and stops at honest 0x06008117 (GetMultiDimensionalArrayBounds).
    {
        bool cleared_266 = false;
        try {
            vm::StaticState statics;
            (void)compile_host_entry(fixture.m_get_polymorphic, statics);
            cleared_266 = true;
        } catch (const Failure& f) {
            check(f.code == Error::Unsupported && f.token != kInternalGetValue,
                  "GetPolymorphic still blocked on 0x06000266");
            cleared_266 = true;
        }
        check(cleared_266, "GetPolymorphic progression check failed");
    }

    // 5.11 GetRangeGuarded: runtime-length int[(len_seed & 3) + 1] with (uint)idx < (uint)a.Length.
    //      Must clear 0x06000266 cleanly; if relational order_key propagates across System.Array
    //      (plan_graph.h + facts.cpp), verifies bit-exact execution under Normal + Stress GC.
    {
        bool compiled = false;
        vm::StaticState statics;
        try {
            const auto program = compile_host_entry(fixture.m_get_range_guarded, statics);
            compiled = true;
            for (const bool stress : {false, true}) {
                {
                    vm::ManagedHeap heap(table, layouts);
                    runtime::CallStatus st{};
                    const runtime::HostValue args[2] = {{1, 2u, {}}, {1, 0u, {}}};
                    const auto res = invoke_obj(program, statics, heap, args, 2, stress, st);
                    check(res.address && heap.type_id(res) == t_i4 &&
                          vm::ManagedAccess::payload(heap.heap(), res).load_bits() == 11u,
                          "GetRangeGuarded(0) mismatch");
                }
                for (const std::int32_t oob : {-1, 3, 100}) {
                    vm::ManagedHeap heap(table, layouts);
                    runtime::CallStatus st{};
                    const runtime::HostValue args[2] = {{1, 2u, {}}, {1, static_cast<U32>(oob), {}}};
                    const auto res = invoke_obj(program, statics, heap, args, 2, stress, st);
                    check(!res.address, "GetRangeGuarded OOB should return null");
                }
            }
        } catch (const Failure& f) {
            check(!compiled && f.code == Error::Unsupported && f.token != kInternalGetValue,
                  "GetRangeGuarded still blocked on 0x06000266");
        }
    }

    // 5.12 BoxLoopOom: Normal + Stress GC success, plus OOM (bytes & objects) + step budget LimitExceeded
    {
        const auto entry = table.entry({0, fixture.m_box_loop_oom});
        const auto plan = prepare::plan_managed(table, entry);
        check_obligations(table, plan);
        vm::StaticState statics;
        const auto program = runtime::compile_calls(plan, statics);

        for (const bool stress : {false, true}) {
            vm::ManagedHeap heap(table, layouts);
            runtime::ManagedServices services{table, layouts, heap, stress};
            interp::Execution exec{500000};
            runtime::CallStatus st{};
            const std::int32_t count = 12;
            const auto res = runtime::invoke_calls(program, statics, &count, 1, exec, {}, &st, &services);
            check(!st.faulted && res == 12 && (!stress || st.stress_collections > 0),
                  "BoxLoopOom normal/stress failed");
        }
        // Tight heap byte cap -> Error::OutOfMemory
        {
            vm::ManagedHeap tight_bytes(table, layouts, 512u, 65536u);
            runtime::ManagedServices services{table, layouts, tight_bytes};
            interp::Execution exec{500000};
            runtime::CallStatus st{};
            const std::int32_t count = 64;
            expect_failure([&] {
                (void)runtime::invoke_calls(program, statics, &count, 1, exec, {}, &st, &services);
            }, Error::LimitExceeded, "BoxLoopOom byte cap must throw LimitExceeded");
        }
        // Tight object count cap -> Error::LimitExceeded
        {
            vm::ManagedHeap tight_objs(table, layouts, 16u << 20, 4u);
            runtime::ManagedServices services{table, layouts, tight_objs};
            interp::Execution exec{500000};
            runtime::CallStatus st{};
            const std::int32_t count = 16;
            expect_failure([&] {
                (void)runtime::invoke_calls(program, statics, &count, 1, exec, {}, &st, &services);
            }, Error::LimitExceeded, "BoxLoopOom object cap must throw LimitExceeded");
        }
        // Tight step budget -> Error::LimitExceeded
        {
            vm::ManagedHeap heap(table, layouts);
            runtime::ManagedServices services{table, layouts, heap};
            interp::Execution exec{5};
            runtime::CallStatus st{};
            const std::int32_t count = 8;
            expect_failure([&] {
                (void)runtime::invoke_calls(program, statics, &count, 1, exec, {}, &st, &services);
            }, Error::LimitExceeded, "BoxLoopOom step cap must throw LimitExceeded");
        }
    }

    // 5.13 EmptyNullableZeroAllocLoop: 200 iterations under object_limit = 8 proves 0 allocs!
    {
        const auto entry = table.entry({0, fixture.m_empty_nullable_zero_alloc});
        const auto plan = prepare::plan_managed(table, entry);
        check_obligations(table, plan);
        vm::StaticState statics;
        const auto program = runtime::compile_calls(plan, statics);
        vm::ManagedHeap tiny_heap(table, layouts, 16u << 20, 8u);
        runtime::ManagedServices services{table, layouts, tiny_heap};
        interp::Execution exec{500000};
        runtime::CallStatus st{};
        const std::int32_t count = 200;
        const auto res = runtime::invoke_calls(program, statics, &count, 1, exec, {}, &st, &services);
        check(!st.faulted && res == 200, "EmptyNullableZeroAllocLoop allocated unexpectedly");
    }
}

// Section 6: Direct CoreLib progression check - all 5 CoreLib callers clear 0x06000266.
void test_corelib_progression(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    const auto core = *scope.core_library();

    for (const U32 tok : {kGetValueInt, kGetValueIntArray, kGetValueLong,
                          kGetValueLongArray, kArrayEnumeratorCurrent}) {
        try {
            const auto plan = prepare::plan_managed(table, table.entry({core, tok}));
            check_obligations(table, plan);
        } catch (const Failure& failure) {
            check(failure.token != kInternalGetValue,
                  "CoreLib Array::GetValue caller still blocked on 0x06000266");
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "usage: array_get_value_test System.Private.CoreLib.dll");
        const auto core_bytes = read_file(argv[1]);
        const loader::FrameworkInput core(view(core_bytes), "win-x64", loader::FrameworkRole::CoreLib);
        const GetValueAssembly fixture(core);
        const metadata::CliImage user(view(fixture.pe));
        const types::BindingScope scope({&user, &core.image()}, {&core});

        test_proof_and_folding(scope, fixture);
        test_site_validation_and_tampers(scope, fixture);
        test_execute_service_queries(scope);
        test_aot_refusal_and_box_runtime_guards(scope, fixture);
        test_live_e2e_get_value(scope, fixture);
        test_corelib_progression(scope);

        std::puts("Array.InternalGetValue (0x06000266) unit, tamper, live E2E, GC-stress, and OOM checks passed");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "FAILURE: %s (code=%d token=%08x il=%08x)\n",
                     failure.reason, static_cast<int>(failure.code), failure.token, failure.il_offset);
        return 1;
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "ERROR: %s\n", ex.what());
        return 1;
    }
}
