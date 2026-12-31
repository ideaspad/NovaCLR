// Permanent DESIGN-036 §7 / TASK-080 / Wave 8 R6 Sub-option B-1 regression suite
// for the static AOT, mixed-mode static+interpreter, NCB1, and R9 profile boundary.
//
// Proves without any special-case hacks (under ADR-0032 Accepted Option C with
// R6 Static AOT retaining Sub-option B-1: strictly non-finalizable, non-lifetime,
// and non-tracing):
// 1. Static AOT preparation & proof emission (plan_managed / describe_mixed)
//    reject finalizable allocations (direct, inherited, MethodImpl, framework),
//    unauthorized lifetime/tracing services (incl. ArrayPoolEventSource 0x060039e8),
//    direct Finalize() invocations, finalizable instance-field bindings (NCB1),
//    and finalizable dispatch targets.
// 2. Crafted or opt-in lifetime/tracing CallPlans are rejected by describe_mixed,
//    compile_calls, and compile_mixed_plan with zero static-state mutation.
// 3. Tampered NCB1 metadata (stripped trailer, mutated words incl. non-finalizable
//    witness, or Plain-to-Final NCB1 transplant) is rejected on load/bind.
// 4. Mixed-mode static+interpreter hosts (All / Root / Callees) and public C ABI
//    seal_static hosts cannot smuggle finalizable objects across the static or
//    interpreter boundary (neither with active FinalizerExecutor nor post-detach).
// 5. Public C ABI R9 seal_profile / R6 seal_static mutual exclusion, failed
//    seal_profile rollback, and active/post-detach TracingRuntime refusal.
#include <novaclr/api.h>

#include "aot/managed_ir.h"
#include "aot/mixed_manifest.h"
#include "aot/static_package.h"
#include "base/kernel.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "metadata/cli_image.h"
#include "prepare/call_plan.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/cooperative_driver.h"
#include "runtime/mixed_calls.h"
#include "runtime/static_binding.h"
#include "runtime/tracing_session.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <string_view>
#include <thread>
#include <vector>

namespace novaclr::aot {
namespace {
const StaticPackage* active_static_package = nullptr;
}  // namespace

const StaticPackage* linked_package() noexcept {
    return active_static_package;
}
}  // namespace novaclr::aot

namespace {

using namespace novaclr;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using Id = std::uint32_t;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "finalizer_aot_test FAILED: %s\n", message);
        std::exit(1);
    }
}

template<class F>
Failure expect_failure(Error expected, F action, const char* label) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return failure;
        }
        std::fprintf(stderr, "finalizer_aot_test FAILED (%s): expected error %d, got %d (%s)\n",
                     label, static_cast<int>(expected), static_cast<int>(failure.code),
                     failure.reason);
        std::exit(1);
    }
    std::fprintf(stderr, "finalizer_aot_test FAILED (%s): expected error %d, succeeded\n",
                 label, static_cast<int>(expected));
    std::exit(1);
}

std::vector<U8> read_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    check(size > 0 && size <= UINT32_MAX, "invalid fixture file size");
    std::vector<U8> data(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
    check(input.good(), "failed to read fixture file");
    return data;
}

Bytes view(const std::vector<U8>& data) noexcept {
    return {data.data(), static_cast<U32>(data.size())};
}

NCR_Bytes ncr_bytes(const char* text) noexcept {
    return {reinterpret_cast<const std::uint8_t*>(text), static_cast<std::uint32_t>(std::strlen(text))};
}

struct ScopedLinkedPackage {
    explicit ScopedLinkedPackage(const aot::StaticPackage* pkg) noexcept {
        aot::active_static_package = pkg;
    }
    ~ScopedLinkedPackage() {
        aot::active_static_package = nullptr;
    }
    ScopedLinkedPackage(const ScopedLinkedPackage&) = delete;
    ScopedLinkedPackage& operator=(const ScopedLinkedPackage&) = delete;
};

// Generic MixedEntry stepper matching tools/aot/kernel/emit.cpp's ABI so test
// bodies execute through LinkedBody::resume with full charge/slot verification
// without hardcoding brittle IR register indices.
struct CheckedSlots {
    static constexpr std::size_t kMax = 32;
    static const ir::CheckedMethod* methods[kMax];

    static aot::Action run(std::size_t slot_idx, U64* r, U32 count, U32 resume,
                           void* user, aot::Charge charge) noexcept {
        using aot::Stop;
        using ir::Op;
        constexpr aot::Action invalid{Stop::Invalid, 0, 0, 0, UINT32_MAX, UINT32_MAX};
        const auto* method = slot_idx < kMax ? methods[slot_idx] : nullptr;
        if (!method || !charge || count != method->slot_count || (count && !r)) {
            return invalid;
        }
        const auto& code = method->instructions;
        if (resume >= code.size()) {
            return invalid;
        }
        U32 i = resume;
        for (;;) {
            if (i >= code.size()) {
                return invalid;
            }
            const auto& ins = code[i];
            if (!charge(user, i, ins.il_offset)) {
                return {Stop::Budget, 0, 0, 0, i, ins.il_offset};
            }
            switch (ins.op) {
            case Op::Nop:
                ++i;
                break;
            case Op::ConstI32:
                r[ins.x] = ins.y;
                ++i;
                break;
            case Op::ConstI64:
                r[ins.x] = U64{ins.y} | (U64{ins.z} << 32);
                ++i;
                break;
            case Op::Move:
                r[ins.x] = static_cast<U32>(r[ins.y]);
                ++i;
                break;
            case Op::Move64:
                r[ins.x] = r[ins.y];
                ++i;
                break;
            case Op::Add:
                r[ins.x] = static_cast<U32>(r[ins.y]) + static_cast<U32>(r[ins.z]);
                ++i;
                break;
            case Op::Sub:
                r[ins.x] = static_cast<U32>(r[ins.y]) - static_cast<U32>(r[ins.z]);
                ++i;
                break;
            case Op::Br:
                i = ins.z;
                break;
            case Op::Brtrue:
                i = r[ins.x] != 0u ? ins.z : i + 1;
                break;
            case Op::Brfalse:
                i = r[ins.x] == 0u ? ins.z : i + 1;
                break;
            case Op::Beq:
                i = r[ins.x] == r[ins.y] ? ins.z : i + 1;
                break;
            case Op::BneUn:
                i = r[ins.x] != r[ins.y] ? ins.z : i + 1;
                break;
            case Op::Call:
                return {Stop::Call, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::LoadStatic:
                return {Stop::LoadStatic, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::StoreStatic:
                return {Stop::StoreStatic, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::Ret:
                return {Stop::Ret, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::RetVoid:
                return {Stop::RetVoid, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::Managed:
                return {Stop::Managed, ins.x, ins.y, ins.z, i, ins.il_offset};
            default:
                return invalid;
            }
        }
    }

    template<std::size_t N>
    static aot::Action entry(U64* r, U32 count, U32 resume, void* user, aot::Charge charge) noexcept {
        return run(N, r, count, resume, user, charge);
    }

    static aot::MixedEntry fn(std::size_t idx) {
        static constexpr aot::MixedEntry table[kMax] = {
            &entry<0>,  &entry<1>,  &entry<2>,  &entry<3>,
            &entry<4>,  &entry<5>,  &entry<6>,  &entry<7>,
            &entry<8>,  &entry<9>,  &entry<10>, &entry<11>,
            &entry<12>, &entry<13>, &entry<14>, &entry<15>,
            &entry<16>, &entry<17>, &entry<18>, &entry<19>,
            &entry<20>, &entry<21>, &entry<22>, &entry<23>,
            &entry<24>, &entry<25>, &entry<26>, &entry<27>,
            &entry<28>, &entry<29>, &entry<30>, &entry<31>
        };
        check(idx < kMax, "exceeded test MixedEntry slot table");
        return table[idx];
    }
};

const ir::CheckedMethod* CheckedSlots::methods[CheckedSlots::kMax] = {};

struct BuiltPackage {
    prepare::CallPlan plan{};
    aot::MixedProof proof{};
    std::vector<aot::StaticImage> static_images;
    std::vector<aot::StaticSymbol> static_symbols;
    aot::StaticPackage static_pkg{};

    aot::MixedPackage mixed_for(const std::vector<Id>& selected) const {
        aot::MixedPackage pkg{aot::runtime_target(), 3u, proof, {}};
        for (const auto& sym : static_symbols) {
            if (std::find(selected.begin(), selected.end(), sym.method) != selected.end()) {
                pkg.symbols.push_back({sym.method, sym.token, sym.entry});
            }
        }
        return pkg;
    }

    void bind_entries() const {
        check(plan.methods.size() <= CheckedSlots::kMax, "too many methods in test package");
        for (std::size_t i = 0; i < CheckedSlots::kMax; ++i) {
            CheckedSlots::methods[i] = i < plan.methods.size() ? &plan.methods[i].checked : nullptr;
        }
    }
};

BuiltPackage build_package(const types::BindingScope& scope, types::InstantiationTable& table,
                           Id entry_token, U32 package_id, aot::Selection selection) {
    BuiltPackage out;
    const auto entry = table.entry({0, entry_token});
    out.plan = prepare::plan_managed(table, entry);
    out.proof = aot::describe_mixed(out.plan, table, aot::runtime_target());
    check(out.plan.methods.size() <= CheckedSlots::kMax, "fixture plan exceeded CheckedSlots");
    for (const auto& img : out.proof.images) {
        out.static_images.push_back({img.data, img.size});
    }
    for (std::size_t i = 0; i < out.plan.methods.size(); ++i) {
        const auto& m = out.plan.methods[i];
        if (selection == aot::Selection::All ||
            (selection == aot::Selection::Root) == (m.id == out.plan.entry)) {
            out.static_symbols.push_back({m.id, m.definition.token, CheckedSlots::fn(i)});
        }
    }
    out.static_pkg = aot::StaticPackage{
        package_id,
        aot::runtime_target(),
        3u,
        scope.core_library().has_value() ? 1u : 0u,
        entry_token,
        selection,
        out.static_images.data(),
        static_cast<U32>(out.static_images.size()),
        out.proof.words.data(),
        static_cast<U32>(out.proof.words.size()),
        out.static_symbols.data(),
        static_cast<U32>(out.static_symbols.size())
    };
    return out;
}

// Self-contained ECMA-335 PE32+ builder generating matched Plain.dll and Final.dll
// assemblies with IDENTICAL TypeDef/FieldDef/MethodDef tokens for PlainBase,
// NewSlotFake, Probe, and Item::{Tag,.ctor}. In Final.dll, Item overrides
// Object::Finalize and appends DerivedItem, ExplicitFin (MethodImpl), FinalSub,
// and FinalProbe after Item so every shared token collides 100%.
struct PeFixture {
    std::vector<U8> pe;

    U32 t_plain_base = 0;
    U32 t_newslot_fake = 0;
    U32 t_probe = 0;
    U32 t_item = 0;
    U32 t_derived_item = 0;
    U32 t_explicit_fin = 0;
    U32 t_final_sub = 0;
    U32 t_final_probe = 0;

    U32 f_plain_tag = 0;
    U32 f_newslot_val = 0;
    U32 f_shared_base = 0;
    U32 f_shared_item = 0;
    U32 f_item_tag = 0;
    U32 f_shared_final_sub = 0;

    U32 m_plain_ctor = 0;
    U32 m_plain_read_tag = 0;
    U32 m_plain_dup = 0;
    U32 m_newslot_ctor = 0;
    U32 m_newslot_fin = 0;

    U32 m_alloc_plain_base = 0;
    U32 m_read_shared_base = 0;
    U32 m_read_base_via_callee = 0;
    U32 m_collect_shared_base = 0;
    U32 m_clone_shared_base = 0;
    U32 m_alloc_newslot_fake = 0;
    U32 m_read_shared_item = 0;
    U32 m_alloc_item = 0;
    U32 m_call_suppress = 0;
    U32 m_call_reregister = 0;
    U32 m_call_wait = 0;
    U32 m_alloc_weak = 0;
    U32 m_alloc_dep = 0;
    U32 m_call_obj_fin = 0;

    U32 m_item_ctor = 0;
    U32 m_item_fin = 0;
    U32 m_item_direct_call_fin = 0;
    U32 m_derived_ctor = 0;
    U32 m_explicit_ctor = 0;
    U32 m_explicit_fin = 0;
    U32 m_final_sub_ctor = 0;
    U32 m_final_sub_fin = 0;
    U32 m_alloc_derived = 0;
    U32 m_alloc_explicit_fin = 0;
    U32 m_alloc_final_sub = 0;
    U32 m_read_final_sub_tag = 0;
    U32 m_call_plain_on_final_sub = 0;
    U32 m_cast_and_call_final_sub = 0;
    U32 m_just_return_null_final_sub = 0;
    U32 m_rent_array_pool = 0;
    U32 m_alloc_event_source = 0;

    PeFixture(const loader::FrameworkInput& core_fx, const loader::FrameworkInput& runtime_fx,
              bool item_finalizable) {
        std::vector<U8> strings(1, 0);
        auto add_str = [&](const char* s) -> U16 {
            const auto off = static_cast<U16>(strings.size());
            while (*s) strings.push_back(static_cast<U8>(*s++));
            strings.push_back(0);
            return off;
        };
        std::vector<U8> blobs(1, 0);
        auto add_blob = [&](const std::vector<U8>& data) -> U16 {
            const auto off = static_cast<U16>(blobs.size());
            check(data.size() < 128, "blob too large");
            blobs.push_back(static_cast<U8>(data.size()));
            blobs.insert(blobs.end(), data.begin(), data.end());
            return off;
        };

        const auto& rt_tables = runtime_fx.image().tables();
        const U16 rt_maj = static_cast<U16>(rt_tables.column(0x20000001u, 1));
        const U16 rt_min = static_cast<U16>(rt_tables.column(0x20000001u, 2));
        const U16 rt_bld = static_cast<U16>(rt_tables.column(0x20000001u, 3));
        const U16 rt_rev = static_cast<U16>(rt_tables.column(0x20000001u, 4));
        const auto rt_tok = runtime_fx.token();
        const U16 rt_pkt_blob = add_blob({rt_tok.begin(), rt_tok.end()});
        const auto& core_tables = core_fx.image().tables();
        const U16 core_maj = static_cast<U16>(core_tables.column(0x20000001u, 1));
        const U16 core_min = static_cast<U16>(core_tables.column(0x20000001u, 2));
        const U16 core_bld = static_cast<U16>(core_tables.column(0x20000001u, 3));
        const U16 core_rev = static_cast<U16>(core_tables.column(0x20000001u, 4));
        const auto core_tok = core_fx.token();
        const U16 core_pkt_blob = add_blob({core_tok.begin(), core_tok.end()});

        // Signatures
        const U16 sig_ivoid = add_blob({0x20, 0x00, 0x01});            // instance void()
        const U16 sig_ii32 = add_blob({0x20, 0x00, 0x08});             // instance int32()
        const U16 sig_iobj = add_blob({0x20, 0x00, 0x1c});             // instance object()
        const U16 sig_ivoid_obj = add_blob({0x20, 0x01, 0x01, 0x1c});  // instance void(object)
        const U16 sig_ivoid_str = add_blob({0x20, 0x01, 0x01, 0x0e});  // instance void(string)
        const U16 sig_ivoid_2obj = add_blob({0x20, 0x02, 0x01, 0x1c, 0x1c});
        const U16 sig_svoid = add_blob({0x00, 0x00, 0x01});            // static void()
        const U16 sig_svoid_obj = add_blob({0x00, 0x01, 0x01, 0x1c});  // static void(object)
        const U16 sig_entry = add_blob({0x00, 0x01, 0x08, 0x08});      // static int32(int32)
        const U16 sig_f_i32 = add_blob({0x06, 0x08});
        // TypeDef 2 = PlainBase -> coded (2 << 2) | 0 = 0x08
        const U16 sig_f_plain_base = add_blob({0x06, 0x12, 0x08});
        // TypeDef 5 = Item -> coded (5 << 2) | 0 = 0x14
        const U16 sig_f_item = add_blob({0x06, 0x12, 0x14});
        // TypeDef 8 = FinalSub -> coded (8 << 2) | 0 = 0x20
        const U16 sig_f_final_sub = add_blob({0x06, 0x12, 0x20});
        // TypeRef 5 = System.Buffers.ArrayPool`1 -> TypeDefOrRef coded (5 << 2) | 1 = 0x15
        const U16 sig_ts_pool_i32 = add_blob({0x15, 0x12, 0x15, 0x01, 0x08});
        const U16 sig_pool_shared = add_blob({0x00, 0x00, 0x15, 0x12, 0x15, 0x01, 0x13, 0x00});
        const U16 sig_pool_rent = add_blob({0x20, 0x01, 0x1d, 0x13, 0x00, 0x08});

        struct FieldRow { U16 flags; U16 name; U16 sig; };
        struct MethodRow { U32 rva; U16 impl; U16 flags; U16 name; U16 sig; U16 param; std::vector<U8> il; };
        struct TypeRow { U32 flags; U16 name; U16 ns; U16 extends; U16 field_list; U16 method_list; };
        struct ImplRow { U16 owner; U16 body; U16 decl; };

        std::vector<FieldRow> fields;
        std::vector<MethodRow> methods;
        std::vector<TypeRow> types;
        std::vector<ImplRow> impls;

        const U16 ns_test = add_str("Nova.AotFin");
        const U16 name_ctor = add_str(".ctor");
        const U16 name_fin = add_str("Finalize");
        const U16 name_clone = add_str("MemberwiseClone");

        auto push_field = [&](U16 flags, const char* name, U16 sig) -> U32 {
            fields.push_back({flags, add_str(name), sig});
            return 0x04000000u | static_cast<U32>(fields.size());
        };
        auto push_method = [&](U16 flags, U16 name, U16 sig) -> U32 {
            methods.push_back({0, 0, flags, name, sig, 1, {}});
            return 0x06000000u | static_cast<U32>(methods.size());
        };
        auto set_il = [&](U32 token, std::vector<U8> il) {
            const auto idx = (token & 0x00ffffffu) - 1;
            check(il.size() > 0 && il.size() < 64, "tiny IL size out of range");
            methods.at(idx).il = std::move(il);
        };
        auto begin_type = [&](U32 flags, const char* name, U16 ns, U16 extends) -> U32 {
            const auto fl = static_cast<U16>(fields.size() + 1);
            const auto ml = static_cast<U16>(methods.size() + 1);
            types.push_back({flags, add_str(name), ns, extends, fl, ml});
            return 0x02000000u | static_cast<U32>(types.size());
        };

        auto emit_tok = [](std::vector<U8>& il, U8 op, U32 tok) {
            il.push_back(op);
            for (U32 i = 0; i < 4; ++i) il.push_back(static_cast<U8>(tok >> (8 * i)));
        };

        // Fixed MemberRef tokens (1..9):
        constexpr U32 mr_obj_ctor = 0x0a000001u;
        constexpr U32 mr_obj_fin = 0x0a000002u;
        constexpr U32 mr_obj_clone = 0x0a000003u;
        constexpr U32 mr_gc_collect = 0x0a000004u;
        constexpr U32 mr_gc_suppress = 0x0a000005u;
        constexpr U32 mr_gc_rereg = 0x0a000006u;
        constexpr U32 mr_gc_wait = 0x0a000007u;
        constexpr U32 mr_weak_ctor = 0x0a000008u;
        constexpr U32 mr_dep_ctor = 0x0a000009u;
        constexpr U32 mr_pool_shared = 0x0a00000au;
        constexpr U32 mr_pool_rent = 0x0a00000bu;
        constexpr U32 mr_es_ctor = 0x0a00000cu;

        // TypeRef 1 = System.Object -> TypeDefOrRef coded (1 << 2) | 1 = 5
        constexpr U16 obj_extends = 5;
        constexpr U32 pub_bfi = 0x00100001u;
        constexpr U32 pub_sealed_bfi = 0x00100101u;
        constexpr U16 f_inst = 0x0006u;
        constexpr U16 f_static = 0x0016u;
        constexpr U16 m_ctor = 0x1886u;
        constexpr U16 m_inst = 0x0086u;
        constexpr U16 m_static = 0x0096u;
        constexpr U16 m_fin = 0x00c4u;           // Family | Virtual | HideBySig
        constexpr U16 m_newslot_fin_f = 0x01c4u; // Family | Virtual | NewSlot | HideBySig
        constexpr U16 m_priv_fin = 0x01c1u;      // Private | Virtual | NewSlot | HideBySig

        // TypeDef 1: <Module>
        begin_type(0, "<Module>", 0, 0);

        // TypeDef 2: PlainBase (non-finalizable, non-sealed)
        t_plain_base = begin_type(pub_bfi, "PlainBase", ns_test, obj_extends);
        f_plain_tag = push_field(f_inst, "Tag", sig_f_i32);
        m_plain_ctor = push_method(m_ctor, name_ctor, sig_ivoid);
        m_plain_read_tag = push_method(0x01c6u, add_str("ReadTag"), sig_ii32);
        m_plain_dup = push_method(m_inst, add_str("Dup"), sig_iobj);

        // TypeDef 3: NewSlotFake (declares newslot virtual Finalize — NOT a finalizer override!)
        t_newslot_fake = begin_type(pub_sealed_bfi, "NewSlotFake", ns_test, obj_extends);
        f_newslot_val = push_field(f_inst, "Val", sig_f_i32);
        m_newslot_ctor = push_method(m_ctor, name_ctor, sig_ivoid);
        m_newslot_fin = push_method(m_newslot_fin_f, name_fin, sig_ivoid);

        // TypeDef 4: Probe (IDENTICAL tokens in Plain.dll and Final.dll)
        t_probe = begin_type(pub_sealed_bfi, "Probe", ns_test, obj_extends);
        f_shared_base = push_field(f_static, "SharedBase", sig_f_plain_base);
        f_shared_item = push_field(f_static, "SharedItem", sig_f_item);
        m_alloc_plain_base = push_method(m_static, add_str("AllocPlainBase"), sig_entry);
        m_read_shared_base = push_method(m_static, add_str("ReadSharedBase"), sig_entry);
        m_read_base_via_callee = push_method(m_static, add_str("ReadBaseViaCallee"), sig_entry);
        m_collect_shared_base = push_method(m_static, add_str("CollectSharedBase"), sig_entry);
        m_clone_shared_base = push_method(m_static, add_str("CloneSharedBase"), sig_entry);
        m_alloc_newslot_fake = push_method(m_static, add_str("AllocNewSlotFake"), sig_entry);
        m_read_shared_item = push_method(m_static, add_str("ReadSharedItem"), sig_entry);
        m_alloc_item = push_method(m_static, add_str("AllocItem"), sig_entry);
        m_call_suppress = push_method(m_static, add_str("CallSuppress"), sig_entry);
        m_call_reregister = push_method(m_static, add_str("CallReRegister"), sig_entry);
        m_call_wait = push_method(m_static, add_str("CallWait"), sig_entry);
        m_alloc_weak = push_method(m_static, add_str("AllocWeak"), sig_entry);
        m_alloc_dep = push_method(m_static, add_str("AllocDep"), sig_entry);
        m_call_obj_fin = push_method(m_static, add_str("CallObjectFinalize"), sig_entry);

        // TypeDef 5: Item (Plain in Plain.dll; overrides Object::Finalize in Final.dll)
        t_item = begin_type(pub_bfi, "Item", ns_test, obj_extends);
        f_item_tag = push_field(f_inst, "Tag", sig_f_i32);
        m_item_ctor = push_method(m_ctor, name_ctor, sig_ivoid);
        if (item_finalizable) {
            m_item_fin = push_method(m_fin, name_fin, sig_ivoid);
            m_item_direct_call_fin = push_method(m_static, add_str("DirectCallFinalize"), sig_entry);

            // TypeDef 6: DerivedItem : Item (inherits Item::Finalize)
            t_derived_item = begin_type(pub_sealed_bfi, "DerivedItem", ns_test,
                                        static_cast<U16>((t_item & 0x00ffffffu) << 2));
            m_derived_ctor = push_method(m_ctor, name_ctor, sig_ivoid);

            // TypeDef 7: ExplicitFin (MethodImpl override of Object::Finalize)
            t_explicit_fin = begin_type(pub_sealed_bfi, "ExplicitFin", ns_test, obj_extends);
            m_explicit_ctor = push_method(m_ctor, name_ctor, sig_ivoid);
            m_explicit_fin = push_method(m_priv_fin, add_str("ImplFinalize"), sig_ivoid);
            impls.push_back({
                static_cast<U16>(t_explicit_fin & 0x00ffffffu),
                static_cast<U16>((m_explicit_fin & 0x00ffffffu) << 1),
                static_cast<U16>(((mr_obj_fin & 0x00ffffffu) << 1) | 1u)
            });

            // TypeDef 8: FinalSub : PlainBase (finalizable subclass of non-finalizable PlainBase)
            t_final_sub = begin_type(pub_sealed_bfi, "FinalSub", ns_test,
                                     static_cast<U16>((t_plain_base & 0x00ffffffu) << 2));
            m_final_sub_ctor = push_method(m_ctor, name_ctor, sig_ivoid);
            m_final_sub_fin = push_method(m_fin, name_fin, sig_ivoid);

            // TypeDef 9: FinalProbe
            t_final_probe = begin_type(pub_sealed_bfi, "FinalProbe", ns_test, obj_extends);
            f_shared_final_sub = push_field(f_static, "SharedFinalSub", sig_f_final_sub);
            m_alloc_derived = push_method(m_static, add_str("AllocDerived"), sig_entry);
            m_alloc_explicit_fin = push_method(m_static, add_str("AllocExplicitFin"), sig_entry);
            m_alloc_final_sub = push_method(m_static, add_str("AllocFinalSub"), sig_entry);
            m_read_final_sub_tag = push_method(m_static, add_str("ReadFinalSubTag"), sig_entry);
            m_call_plain_on_final_sub = push_method(m_static, add_str("CallPlainOnFinalSub"), sig_entry);
            m_cast_and_call_final_sub = push_method(m_static, add_str("CastAndCallFinalSub"), sig_entry);
            m_just_return_null_final_sub = push_method(m_static, add_str("JustReturnNullFinalSub"), sig_entry);
            m_rent_array_pool = push_method(m_static, add_str("RentArrayPool"), sig_entry);
            m_alloc_event_source = push_method(m_static, add_str("AllocEventSource"), sig_entry);
        }

        // Populate IL bodies
        auto make_ctor_il = [&](U32 base_ctor) {
            std::vector<U8> il{0x02};
            emit_tok(il, 0x28, base_ctor);
            il.push_back(0x2a);
            return il;
        };
        auto make_alloc_set_read = [&](U32 ctor, U32 fld) {
            std::vector<U8> il;
            emit_tok(il, 0x73, ctor);
            il.push_back(0x25);
            il.push_back(0x02);
            emit_tok(il, 0x7d, fld);
            emit_tok(il, 0x7b, fld);
            il.push_back(0x2a);
            return il;
        };
        auto make_read_shared_field = [&](U32 sfld, U32 ifld) {
            std::vector<U8> il;
            emit_tok(il, 0x7e, sfld);
            il.push_back(0x25);
            il.push_back(0x2d);
            il.push_back(0x03);
            il.push_back(0x26);
            il.push_back(0x02);
            il.push_back(0x2a);
            emit_tok(il, 0x7b, ifld);
            il.push_back(0x2a);
            return il;
        };

        set_il(m_plain_ctor, make_ctor_il(mr_obj_ctor));
        {
            std::vector<U8> il{0x02};
            emit_tok(il, 0x7b, f_plain_tag);
            il.push_back(0x2a);
            set_il(m_plain_read_tag, std::move(il));
        }
        {
            std::vector<U8> il{0x02};
            emit_tok(il, 0x28, mr_obj_clone);
            il.push_back(0x2a);
            set_il(m_plain_dup, std::move(il));
        }
        set_il(m_newslot_ctor, make_ctor_il(mr_obj_ctor));
        set_il(m_newslot_fin, {0x2a});

        set_il(m_alloc_plain_base, make_alloc_set_read(m_plain_ctor, f_plain_tag));
        set_il(m_read_shared_base, make_read_shared_field(f_shared_base, f_plain_tag));
        {
            std::vector<U8> il;
            emit_tok(il, 0x7e, f_shared_base);
            il.push_back(0x25);
            il.push_back(0x2d);
            il.push_back(0x03);
            il.push_back(0x26);
            il.push_back(0x02);
            il.push_back(0x2a);
            emit_tok(il, 0x28, m_plain_read_tag);
            il.push_back(0x2a);
            set_il(m_read_base_via_callee, std::move(il));
        }
        {
            std::vector<U8> il;
            emit_tok(il, 0x28, mr_gc_collect);
            emit_tok(il, 0x7e, f_shared_base);
            il.push_back(0x25);
            il.push_back(0x2d);
            il.push_back(0x03);
            il.push_back(0x26);
            il.push_back(0x02);
            il.push_back(0x2a);
            emit_tok(il, 0x7b, f_plain_tag);
            il.push_back(0x2a);
            set_il(m_collect_shared_base, std::move(il));
        }
        {
            std::vector<U8> il;
            emit_tok(il, 0x7e, f_shared_base);
            il.push_back(0x25);
            il.push_back(0x2d);
            il.push_back(0x03);
            il.push_back(0x26);
            il.push_back(0x02);
            il.push_back(0x2a);
            emit_tok(il, 0x28, m_plain_dup);
            emit_tok(il, 0x74, t_plain_base);
            emit_tok(il, 0x7b, f_plain_tag);
            il.push_back(0x2a);
            set_il(m_clone_shared_base, std::move(il));
        }
        set_il(m_alloc_newslot_fake, make_alloc_set_read(m_newslot_ctor, f_newslot_val));
        set_il(m_read_shared_item, make_read_shared_field(f_shared_item, f_item_tag));
        set_il(m_alloc_item, make_alloc_set_read(m_item_ctor, f_item_tag));
        {
            std::vector<U8> il;
            emit_tok(il, 0x73, m_plain_ctor);
            emit_tok(il, 0x28, mr_gc_suppress);
            il.push_back(0x02);
            il.push_back(0x2a);
            set_il(m_call_suppress, std::move(il));
        }
        {
            std::vector<U8> il;
            emit_tok(il, 0x73, m_plain_ctor);
            emit_tok(il, 0x28, mr_gc_rereg);
            il.push_back(0x02);
            il.push_back(0x2a);
            set_il(m_call_reregister, std::move(il));
        }
        {
            std::vector<U8> il;
            emit_tok(il, 0x28, mr_gc_wait);
            il.push_back(0x02);
            il.push_back(0x2a);
            set_il(m_call_wait, std::move(il));
        }
        {
            std::vector<U8> il;
            emit_tok(il, 0x73, m_plain_ctor);
            emit_tok(il, 0x73, mr_weak_ctor);
            il.push_back(0x26);
            il.push_back(0x02);
            il.push_back(0x2a);
            set_il(m_alloc_weak, std::move(il));
        }
        {
            std::vector<U8> il{0x14, 0x14};
            emit_tok(il, 0x73, mr_dep_ctor);
            il.push_back(0x26);
            il.push_back(0x02);
            il.push_back(0x2a);
            set_il(m_alloc_dep, std::move(il));
        }
        {
            std::vector<U8> il{0x14};
            emit_tok(il, 0x28, mr_obj_fin);
            il.push_back(0x02);
            il.push_back(0x2a);
            set_il(m_call_obj_fin, std::move(il));
        }
        set_il(m_item_ctor, make_ctor_il(mr_obj_ctor));

        if (item_finalizable) {
            set_il(m_item_fin, make_ctor_il(mr_obj_fin));
            {
                std::vector<U8> il{0x14};
                emit_tok(il, 0x28, m_item_fin);
                il.push_back(0x02);
                il.push_back(0x2a);
                set_il(m_item_direct_call_fin, std::move(il));
            }
            set_il(m_derived_ctor, make_ctor_il(m_item_ctor));
            set_il(m_explicit_ctor, make_ctor_il(mr_obj_ctor));
            set_il(m_explicit_fin, make_ctor_il(mr_obj_fin));
            set_il(m_final_sub_ctor, make_ctor_il(m_plain_ctor));
            set_il(m_final_sub_fin, make_ctor_il(mr_obj_fin));
            auto make_alloc_drop = [&](U32 ctor) {
                std::vector<U8> il;
                emit_tok(il, 0x73, ctor);
                il.push_back(0x26);
                il.push_back(0x02);
                il.push_back(0x2a);
                return il;
            };
            set_il(m_alloc_derived, make_alloc_drop(m_derived_ctor));
            set_il(m_alloc_explicit_fin, make_alloc_drop(m_explicit_ctor));
            set_il(m_alloc_final_sub, make_alloc_drop(m_final_sub_ctor));
            set_il(m_read_final_sub_tag, make_read_shared_field(f_shared_final_sub, f_plain_tag));
            {
                // ldsfld SharedFinalSub; dup; brtrue.s +3; pop; ldarg.0; ret; call PlainBase::ReadTag; ret
                std::vector<U8> il;
                emit_tok(il, 0x7e, f_shared_final_sub);
                il.push_back(0x25);
                il.push_back(0x2d);
                il.push_back(0x03);
                il.push_back(0x26);
                il.push_back(0x02);
                il.push_back(0x2a);
                emit_tok(il, 0x28, m_plain_read_tag);
                il.push_back(0x2a);
                set_il(m_call_plain_on_final_sub, std::move(il));
            }
            {
                // ldsfld Probe::SharedBase; dup; brtrue.s +3; pop; ldarg.0; ret; castclass FinalSub; call PlainBase::ReadTag; ret
                std::vector<U8> il;
                emit_tok(il, 0x7e, f_shared_base);
                il.push_back(0x25);
                il.push_back(0x2d);
                il.push_back(0x03);
                il.push_back(0x26);
                il.push_back(0x02);
                il.push_back(0x2a);
                emit_tok(il, 0x74, t_final_sub);
                emit_tok(il, 0x28, m_plain_read_tag);
                il.push_back(0x2a);
                set_il(m_cast_and_call_final_sub, std::move(il));
            }
            {
                // ldsfld SharedFinalSub; brfalse.s +2; ldc.i4.1; ret; ldarg.0; ret
                std::vector<U8> il;
                emit_tok(il, 0x7e, f_shared_final_sub);
                il.push_back(0x2c);
                il.push_back(0x02);
                il.push_back(0x17);
                il.push_back(0x2a);
                il.push_back(0x02);
                il.push_back(0x2a);
                set_il(m_just_return_null_final_sub, std::move(il));
            }
            {
                // call ArrayPool<int>::get_Shared; ldc.i4.s 16; callvirt Rent(int32); pop; ldarg.0; ret
                std::vector<U8> il;
                emit_tok(il, 0x28, mr_pool_shared);
                il.push_back(0x1f);
                il.push_back(0x10);
                emit_tok(il, 0x6f, mr_pool_rent);
                il.push_back(0x26);
                il.push_back(0x02);
                il.push_back(0x2a);
                set_il(m_rent_array_pool, std::move(il));
            }
            {
                // ldstr "Nova.AotFin.Src"; newobj EventSource::.ctor(string); pop; ldarg.0; ret
                std::vector<U8> il;
                emit_tok(il, 0x72, 0x70000001u);
                emit_tok(il, 0x73, mr_es_ctor);
                il.push_back(0x26);
                il.push_back(0x02);
                il.push_back(0x2a);
                set_il(m_alloc_event_source, std::move(il));
            }
        }

        // Lay out method bodies starting at file offset 0x280 (RVA 0x2080).
        std::vector<U8> code_area;
        for (auto& m : methods) {
            m.rva = 0x2080u + static_cast<U32>(code_area.size());
            code_area.push_back(static_cast<U8>((m.il.size() << 2) | 0x02u));
            code_area.insert(code_area.end(), m.il.begin(), m.il.end());
        }
        check(code_area.size() <= 0x380u, "method bodies exceeded reserved .text slice");

        // Strings for Module, TypeRefs, MemberRefs, Assembly, AssemblyRef
        const U16 s_mod = add_str("AotFinFixture.dll");
        const U16 s_asm = add_str("AotFinFixture");
        const U16 s_rt = add_str("System.Runtime");
        const U16 s_sys = add_str("System");
        const U16 s_obj = add_str("Object");
        const U16 s_gc = add_str("GC");
        const U16 s_wr = add_str("WeakReference");
        const U16 s_dh = add_str("DependentHandle");
        const U16 s_collect = add_str("Collect");
        const U16 s_suppress = add_str("SuppressFinalize");
        const U16 s_rereg = add_str("ReRegisterForFinalize");
        const U16 s_wait = add_str("WaitForPendingFinalizers");
        const U16 s_buf = add_str("System.Buffers");
        const U16 s_pool = add_str("ArrayPool`1");
        const U16 s_get_shared = add_str("get_Shared");
        const U16 s_rent = add_str("Rent");
        const U16 s_corelib = add_str("System.Private.CoreLib");
        const U16 s_trc = add_str("System.Diagnostics.Tracing");
        const U16 s_es = add_str("EventSource");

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
        put(0, 0x424a5342u);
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

        const U32 til_start = static_cast<U32>(md.size());
        app(0, 4);
        app(0x01000002u, 4);
        U64 valid_mask = (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) |
                         (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 10) |
                         (U64{1} << 27) | (U64{1} << 32) | (U64{1} << 35);
        if (!impls.empty()) {
            valid_mask |= (U64{1} << 25);
        }
        app64(valid_mask);
        app64(0);
        app(1);                                // Module
        app(6);                                // TypeRef
        app(static_cast<U32>(types.size()));   // TypeDef
        app(static_cast<U32>(fields.size()));  // Field
        app(static_cast<U32>(methods.size())); // MethodDef
        app(12);                               // MemberRef
        if (!impls.empty()) {
            app(static_cast<U32>(impls.size()));  // MethodImpl
        }
        app(1);                                // TypeSpec
        app(1);                                // Assembly
        app(2);                                // AssemblyRef

        // Table 0: Module
        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        // Table 1: TypeRef (AssemblyRef 1 -> coded 6; AssemblyRef 2 -> coded 10)
        app(6, 2); app(s_obj, 2); app(s_sys, 2);   // 1: System.Object
        app(6, 2); app(s_gc, 2); app(s_sys, 2);    // 2: System.GC
        app(6, 2); app(s_wr, 2); app(s_sys, 2);    // 3: System.WeakReference
        app(6, 2); app(s_dh, 2); app(s_rt, 2);     // 4: System.Runtime.DependentHandle
        app(6, 2); app(s_pool, 2); app(s_buf, 2);  // 5: System.Buffers.ArrayPool`1
        app(10, 2); app(s_es, 2); app(s_trc, 2);   // 6: System.Diagnostics.Tracing.EventSource
        // Table 2: TypeDef
        for (const auto& t : types) {
            app(t.flags, 4); app(t.name, 2); app(t.ns, 2);
            app(t.extends, 2); app(t.field_list, 2); app(t.method_list, 2);
        }
        // Table 4: Field
        for (const auto& f : fields) {
            app(f.flags, 2); app(f.name, 2); app(f.sig, 2);
        }
        // Table 6: MethodDef
        for (const auto& m : methods) {
            app(m.rva, 4); app(m.impl, 2); app(m.flags, 2);
            app(m.name, 2); app(m.sig, 2); app(m.param, 2);
        }
        // Table 10: MemberRef (TypeRef k -> coded (k << 3) | 1)
        app((1u << 3) | 1u, 2); app(name_ctor, 2); app(sig_ivoid, 2);       // 1: Object::.ctor
        app((1u << 3) | 1u, 2); app(name_fin, 2); app(sig_ivoid, 2);        // 2: Object::Finalize
        app((1u << 3) | 1u, 2); app(name_clone, 2); app(sig_iobj, 2);       // 3: Object::MemberwiseClone
        app((2u << 3) | 1u, 2); app(s_collect, 2); app(sig_svoid, 2);       // 4: GC::Collect
        app((2u << 3) | 1u, 2); app(s_suppress, 2); app(sig_svoid_obj, 2);  // 5: GC::SuppressFinalize
        app((2u << 3) | 1u, 2); app(s_rereg, 2); app(sig_svoid_obj, 2);     // 6: GC::ReRegisterForFinalize
        app((2u << 3) | 1u, 2); app(s_wait, 2); app(sig_svoid, 2);          // 7: GC::WaitForPendingFinalizers
        app((3u << 3) | 1u, 2); app(name_ctor, 2); app(sig_ivoid_obj, 2);   // 8: WeakReference::.ctor
        app((4u << 3) | 1u, 2); app(name_ctor, 2); app(sig_ivoid_2obj, 2);  // 9: DependentHandle::.ctor
        // TypeSpec 1 -> MemberRefParent coded (1 << 3) | 4 = 0x0c
        app((1u << 3) | 4u, 2); app(s_get_shared, 2); app(sig_pool_shared, 2);  // 10: ArrayPool<int>::get_Shared
        app((1u << 3) | 4u, 2); app(s_rent, 2); app(sig_pool_rent, 2);          // 11: ArrayPool<int>::Rent
        app((6u << 3) | 1u, 2); app(name_ctor, 2); app(sig_ivoid_str, 2);       // 12: EventSource::.ctor(string)
        // Table 25: MethodImpl (optional)
        for (const auto& imp : impls) {
            app(imp.owner, 2); app(imp.body, 2); app(imp.decl, 2);
        }
        // Table 27: TypeSpec
        app(sig_ts_pool_i32, 2);
        // Table 32: Assembly
        app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
        app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
        // Table 35: AssemblyRef (1: System.Runtime, 2: System.Private.CoreLib)
        app(rt_maj, 2); app(rt_min, 2); app(rt_bld, 2); app(rt_rev, 2);
        app(0, 4); app(rt_pkt_blob, 2); app(s_rt, 2); app(0, 2); app(0, 2);
        app(core_maj, 2); app(core_min, 2); app(core_bld, 2); app(core_rev, 2);
        app(0, 4); app(core_pkt_blob, 2); app(s_corelib, 2); app(0, 2); app(0, 2);
        close_stream(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close_stream(h_str, str_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close_stream(h_blb, blb_start);

        const U32 guid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16; ++i) {
            md.push_back(static_cast<U8>((item_finalizable ? 0x70u : 0x60u) + i));
        }
        close_stream(h_gds, guid_start);

        const U32 us_start = static_cast<U32>(md.size());
        md.push_back(0);
        // User string 0x70000001: "Nova.AotFin.Src"
        constexpr std::string_view src_name = "Nova.AotFin.Src";
        md.push_back(static_cast<U8>(src_name.size() * 2 + 1));
        for (char ch : src_name) {
            md.push_back(static_cast<U8>(ch));
            md.push_back(0);
        }
        md.push_back(0);
        close_stream(h_us, us_start);

        check(md.size() <= 0x1a00u, "metadata exceeded .text capacity");
        pe.assign(0x2200u, 0);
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
        w(cli + 8, 0x2400u, 4);
        w(cli + 12, static_cast<U32>(md.size()), 4);
        w(cli + 16, 1, 4);
        std::memcpy(pe.data() + 0x280, code_area.data(), code_area.size());
        std::memcpy(pe.data() + 0x600, md.data(), md.size());
    }

    Bytes bytes() const noexcept { return view(pe); }
};

struct FrameworkPack {
    std::vector<U8> core_bytes;
    std::vector<U8> rt_bytes;
    std::vector<U8> col_bytes;
    std::unique_ptr<loader::FrameworkInput> core;
    std::unique_ptr<loader::FrameworkInput> runtime;
    std::unique_ptr<loader::FrameworkInput> collections;

    explicit FrameworkPack(const std::filesystem::path& dir) {
        core_bytes = read_file(dir / "System.Private.CoreLib.dll");
        rt_bytes = read_file(dir / "System.Runtime.dll");
        col_bytes = read_file(dir / "System.Collections.dll");
        core = std::make_unique<loader::FrameworkInput>(view(core_bytes), "win-x64", loader::FrameworkRole::CoreLib);
        runtime = std::make_unique<loader::FrameworkInput>(view(rt_bytes), "win-x64", loader::FrameworkRole::Runtime);
        collections = std::make_unique<loader::FrameworkInput>(view(col_bytes), "win-x64", loader::FrameworkRole::Collections);
    }

    types::BindingScope scope_with(const metadata::CliImage& user) const {
        return types::BindingScope(
            {&user, &core->image(), &runtime->image(), &collections->image()},
            {core.get(), runtime.get(), collections.get()});
    }
};

std::size_t find_ncb1_trailer(const std::vector<U32>& words) {
    for (std::size_t i = 0; i + 2 <= words.size(); ++i) {
        if (words[i] == 0x4e434231u && i + 2 + words[i + 1] == words.size()) {
            return i;
        }
    }
    return words.size();
}

// 1. Default static AOT preparation (plan_managed + describe_mixed, exact path
//    used by ncr_aot and bind_static) must reject every finalizable allocation,
//    unauthorized lifetime service, direct Finalize call, and finalizable field.
void test_static_aot_rejections(const FrameworkPack& fx, const PeFixture& plain_fx,
                                const PeFixture& final_fx) {
    const metadata::CliImage plain_img(plain_fx.bytes());
    const metadata::CliImage final_img(final_fx.bytes());
    const auto plain_scope = fx.scope_with(plain_img);
    const auto final_scope = fx.scope_with(final_img);

    // Positive controls on Plain.dll and NewSlotFake (newslot virtual Finalize is NOT an override).
    for (const U32 tok : {plain_fx.m_alloc_plain_base, plain_fx.m_read_shared_base,
                          plain_fx.m_read_base_via_callee, plain_fx.m_alloc_newslot_fake,
                          plain_fx.m_read_shared_item, plain_fx.m_alloc_item}) {
        types::InstantiationTable table(plain_scope);
        const auto entry = table.entry({0, tok});
        const auto plan = prepare::plan_managed(table, entry);
        const auto proof = aot::describe_mixed(plan, table);
        check(!proof.words.empty(), "valid non-finalizable static proof empty");
    }

    // Positive control: NewSlotFake in Final.dll still passes (newslot does not override Object::Finalize).
    {
        types::InstantiationTable table(final_scope);
        const auto entry = table.entry({0, final_fx.m_alloc_newslot_fake});
        const auto plan = prepare::plan_managed(table, entry);
        const auto proof = aot::describe_mixed(plan, table);
        check(find_ncb1_trailer(proof.words) < proof.words.size(), "NewSlotFake missing NCB1");
    }

    // Strict rejections in plan_managed (exact ncr_aot front-end path):
    const struct { U32 tok; const char* name; } plan_rejected[] = {
        {final_fx.m_alloc_item, "AllocItem (direct ~Item)"},
        {final_fx.m_alloc_derived, "AllocDerived (inherited ~Item)"},
        {final_fx.m_alloc_explicit_fin, "AllocExplicitFin (MethodImpl Finalize)"},
        {final_fx.m_alloc_final_sub, "AllocFinalSub (subclass of PlainBase)"},
        {final_fx.m_call_suppress, "GC.SuppressFinalize"},
        {final_fx.m_call_reregister, "GC.ReRegisterForFinalize"},
        {final_fx.m_call_wait, "GC.WaitForPendingFinalizers"},
        {final_fx.m_alloc_weak, "new System.WeakReference"},
        {final_fx.m_alloc_dep, "new System.Runtime.DependentHandle"},
        {final_fx.m_item_direct_call_fin, "direct call Item::Finalize"},
        {final_fx.m_call_obj_fin, "direct call Object::Finalize"},
        {final_fx.m_rent_array_pool, "ArrayPool<int>.Shared.Rent (0x060039e8 PlatformEventTracing)"},
        {final_fx.m_alloc_event_source, "new System.Diagnostics.Tracing.EventSource (PlatformEventTracing)"},
    };
    for (const auto& item : plan_rejected) {
        types::InstantiationTable table(final_scope);
        const auto entry = table.entry({0, item.tok});
        expect_failure(Error::Unsupported, [&] {
            (void)prepare::plan_managed(table, entry);
        }, item.name);
    }

    // Finalizable field reads (direct owner Item::Tag AND inherited PlainBase::Tag on FinalSub),
    // non-virtual calls on finalizable subclasses (CallPlainOnFinalSub / CastClass -> FinalSub),
    // and finalizable static field declarations (JustReturnNullFinalSub) must ALL be rejected at
    // static proof emission (describe_mixed) even without newobj!
    for (const auto& item : {
             std::pair{final_fx.m_read_shared_item, "ReadSharedItem (finalizable field owner)"},
             std::pair{final_fx.m_read_final_sub_tag, "ReadFinalSubTag (finalizable receiver on PlainBase::Tag)"},
             std::pair{final_fx.m_call_plain_on_final_sub, "CallPlainOnFinalSub (non-virtual base call on FinalSub)"},
             std::pair{final_fx.m_cast_and_call_final_sub, "CastAndCallFinalSub (castclass FinalSub -> base call)"},
             std::pair{final_fx.m_just_return_null_final_sub, "JustReturnNullFinalSub (finalizable static field)"}}) {
        types::InstantiationTable table(final_scope);
        const auto entry = table.entry({0, item.first});
        expect_failure(Error::Unsupported, [&] {
            const auto plan = prepare::plan_managed(table, entry);
            (void)aot::describe_mixed(plan, table);
        }, item.second);
    }

    std::puts("[1/5] Static AOT plan_managed + describe_mixed finalizer/tracing rejections OK");
}

// 2. Synthetic / crafted CallPlans carrying LifetimeOp services, finalizable
//    NewObject, finalizable field access, Finalize methods, or finalizable
//    dispatch receivers must be rejected by describe_mixed, compile_calls,
//    and compile_mixed_plan with zero static state mutation.
void test_crafted_plan_and_compile_guards(const FrameworkPack& fx, const PeFixture& final_fx) {
    const metadata::CliImage final_img(final_fx.bytes());
    const auto scope = fx.scope_with(final_img);
    types::InstantiationTable table(scope);

    const Id mod = table.module_type(0);
    const Id i32_t = table.primitive(0x08);
    const Id obj_t = table.primitive(0x1c);
    const Id t_probe = table.bind_type_in(mod, final_fx.t_probe);
    const Id t_item = table.bind_type_in(mod, final_fx.t_item);
    const Id t_derived = table.bind_type_in(mod, final_fx.t_derived_item);
    const Id t_explicit = table.bind_type_in(mod, final_fx.t_explicit_fin);
    const Id t_final_sub = table.bind_type_in(mod, final_fx.t_final_sub);
    const Id m_entry = table.entry({0, final_fx.m_alloc_plain_base});
    const Id m_item_ctor = table.declared_method(t_item, final_fx.m_item_ctor);
    const Id m_item_fin = table.declared_method(t_item, final_fx.m_item_fin);
    const Id m_derived_ctor = table.declared_method(t_derived, final_fx.m_derived_ctor);
    const Id m_explicit_ctor = table.declared_method(t_explicit, final_fx.m_explicit_ctor);
    const Id m_explicit_fin = table.declared_method(t_explicit, final_fx.m_explicit_fin);
    const Id m_plain_base = table.bind_type_in(mod, final_fx.t_plain_base);
    const Id m_plain_read = table.declared_method(m_plain_base, final_fx.m_plain_read_tag);
    (void)table.relations(0);
    for (Id t : {mod, t_probe, t_item, t_derived, t_explicit, t_final_sub, m_plain_base}) {
        (void)table.initializer(t);
    }

    auto make_base = [&](Id entry_id, Id owner_id, U32 tok) {
        prepare::CallPlan plan{};
        plan.entry = entry_id;
        plan.instances = &table;
        plan.types = {
            {mod, 0, 0, false},
            {t_probe, mod, 0, true},
            {m_plain_base, mod, 0, true},
            {t_item, mod, 0, true},
            {t_derived, mod, 0, true},
            {t_explicit, mod, 0, true},
            {t_final_sub, mod, 0, true},
        };
        prepare::PlannedMethod pm{entry_id, owner_id, {0, tok}, {}};
        pm.checked.argument_count = 1;
        pm.checked.local_count = 0;
        pm.checked.slot_count = 4;
        pm.checked.returns_value = true;
        plan.methods.push_back(std::move(pm));
        return plan;
    };

    auto make_void_method = [](Id id, Id owner, U32 tok) {
        prepare::PlannedMethod pm{id, owner, {0, tok}, {}};
        pm.checked.argument_count = 1;
        pm.checked.local_count = 0;
        pm.checked.slot_count = 2;
        pm.checked.returns_value = false;
        pm.checked.instructions = {{ir::Op::RetVoid, 0, 0, 0, 0}};
        pm.checked.blocks = {{0, 1, 0}};
        return pm;
    };

    // 2a. Every high-bit lifetime/tracing service tag (LifetimeOp + Wave 6
    //     0x80000100u range + Wave 8 Phase C2 0x80000200u range) must be
    //     rejected by describe_mixed and compile_calls.
    for (const U32 tag : {
             static_cast<U32>(runtime::LifetimeOp::WaitForPendingFinalizers),
             static_cast<U32>(runtime::LifetimeOp::SuppressFinalize),
             static_cast<U32>(runtime::LifetimeOp::ReRegisterForFinalize),
             0x80000101u,
             0x8000010au,
             0x80000201u,
             0x80000215u,
             0x80000216u,
             0x80000217u,
             0x80000218u}) {
        auto plan = make_base(m_entry, t_probe, final_fx.m_alloc_plain_base);
        auto& body = plan.methods.front().checked;
        ir::ManagedSite call{};
        call.op = ir::ManagedOp::Call;
        call.il_offset = 0;
        call.source = 1;
        call.count = tag == static_cast<U32>(runtime::LifetimeOp::WaitForPendingFinalizers) ? 0u : 1u;
        call.destination = 0;
        call.binding.service = tag;
        if (call.count == 1) {
            call.binding.parameters = {{ir::Kind::Ref, obj_t}};
            call.roots = {{1, {ir::Kind::Ref, obj_t}}};
        }
        body.sites = {call};
        body.instructions = {{ir::Op::Managed, 1, 0, call.count, 0}, {ir::Op::Ret, 0, 0, 0, 5}};
        body.blocks = {{0, 2, 0}};
        expect_failure(Error::Unsupported, [&] { (void)aot::describe_mixed(plan, table); },
                       "describe_mixed accepted lifetime service tag");
        vm::StaticState statics;
        const auto before = statics.retained_bytes();
        expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(plan, statics); },
                       "compile_calls accepted lifetime service tag");
        check(statics.retained_bytes() == before, "failed compile_calls mutated StaticState");
    }

    // 2b. Crafted CallPlan with NewObject on direct/inherited/MethodImpl finalizable classes
    //     must be rejected by BOTH describe_mixed and compile_calls.
    const struct { Id type_id; Id ctor_id; U32 ctor_tok; const char* name; } newobjs[] = {
        {t_item, m_item_ctor, final_fx.m_item_ctor, "crafted NewObject Item"},
        {t_derived, m_derived_ctor, final_fx.m_derived_ctor, "crafted NewObject DerivedItem"},
        {t_explicit, m_explicit_ctor, final_fx.m_explicit_ctor, "crafted NewObject ExplicitFin"},
    };
    for (const auto& item : newobjs) {
        auto plan = make_base(m_entry, t_probe, final_fx.m_alloc_plain_base);
        auto& body = plan.methods.front().checked;
        ir::ManagedSite alloc{};
        alloc.op = ir::ManagedOp::NewObject;
        alloc.il_offset = 0;
        alloc.source = 1;
        alloc.count = 0;
        alloc.destination = 1;
        alloc.result = {ir::Kind::Ref, item.type_id};
        alloc.binding.symbol = item.ctor_id;
        alloc.binding.owner = {ir::Kind::Ref, item.type_id};
        alloc.binding.value = {ir::Kind::Ref, item.type_id};
        alloc.binding.constructor = true;
        body.sites = {alloc};
        body.instructions = {{ir::Op::Managed, 1, 0, 0, 0}, {ir::Op::Ret, 0, 0, 0, 5}};
        body.blocks = {{0, 2, 0}};
        plan.methods.push_back(make_void_method(item.ctor_id, item.type_id, item.ctor_tok));
        expect_failure(Error::Unsupported, [&] { (void)aot::describe_mixed(plan, table); }, item.name);
        vm::StaticState statics;
        const auto before = statics.retained_bytes();
        expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(plan, statics); }, item.name);
        check(statics.retained_bytes() == before, "failed finalizable NewObject mutated StaticState");
    }

    // 2c. Crafted CallPlan containing a Finalize override in plan.methods (direct or MethodImpl)
    //     or a Call site targeting Finalize must be rejected by describe_mixed and compile_calls.
    for (const auto& fin : {
             std::tuple{t_item, m_item_fin, final_fx.m_item_fin, "crafted plan with Item::Finalize"},
             std::tuple{t_explicit, m_explicit_fin, final_fx.m_explicit_fin, "crafted plan with ExplicitFin::ImplFinalize"}}) {
        auto plan = make_base(m_entry, t_probe, final_fx.m_alloc_plain_base);
        auto& body = plan.methods.front().checked;
        ir::ManagedSite call{};
        call.op = ir::ManagedOp::Call;
        call.il_offset = 0;
        call.source = 1;
        call.count = 1;
        call.destination = 0;
        call.binding.symbol = std::get<1>(fin);
        call.binding.owner = {ir::Kind::Ref, std::get<0>(fin)};
        call.roots = {{1, {ir::Kind::Ref, std::get<0>(fin)}}};
        body.sites = {call};
        body.instructions = {{ir::Op::Managed, 1, 0, 1, 0}, {ir::Op::Ret, 0, 0, 0, 5}};
        body.blocks = {{0, 2, 0}};
        plan.methods.push_back(make_void_method(std::get<1>(fin), std::get<0>(fin), std::get<2>(fin)));
        expect_failure(Error::Unsupported, [&] { (void)aot::describe_mixed(plan, table); }, std::get<3>(fin));
        vm::StaticState statics;
        const auto before = statics.retained_bytes();
        expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(plan, statics); }, std::get<3>(fin));
        check(statics.retained_bytes() == before, "failed Finalize plan mutated StaticState");
    }

    // 2d. Crafted CallPlan with a Finalize method as the entry (no calls) still fails describe_mixed.
    {
        prepare::CallPlan fin_plan{};
        fin_plan.entry = m_item_fin;
        fin_plan.instances = &table;
        fin_plan.types = {{mod, 0, 0, false}, {t_item, mod, 0, true}};
        fin_plan.methods.push_back(make_void_method(m_item_fin, t_item, final_fx.m_item_fin));
        expect_failure(Error::Unsupported, [&] { (void)aot::describe_mixed(fin_plan, table); },
                       "describe_mixed accepted Finalize entry plan");
    }

    // 2e. CallPlan lifetime/tracing/experiment opt-in flags (even with 0 service sites)
    //     must be rejected by describe_mixed, compile_calls, AND compile_mixed_plan.
    {
        types::InstantiationTable clean_table(scope);
        const auto clean_built = build_package(scope, clean_table, final_fx.m_alloc_plain_base,
                                               299u, aot::Selection::All);
        const std::vector<Id> sel = {clean_built.plan.entry};
        const auto clean_pkg = clean_built.mixed_for(sel);

        for (int variant = 0; variant < 5; ++variant) {
            auto flagged = clean_built.plan;
            const char* label = "";
            if (variant == 0) {
                flagged.lifetime_enabled = true;
                label = "plan.lifetime_enabled=true";
            } else if (variant == 1) {
                flagged.lifetime_enabled = true;
                flagged.resource_key_experiment = true;
                label = "plan.resource_key_experiment=true";
            } else if (variant == 2) {
                flagged.lifetime_enabled = true;
                flagged.com_absent_experiment = true;
                label = "plan.com_absent_experiment=true";
            } else if (variant == 3) {
                flagged.tracing_enabled = true;
                label = "plan.tracing_enabled=true (standalone)";
            } else {
                flagged.lifetime_enabled = true;
                flagged.tracing_enabled = true;
                label = "plan.lifetime_enabled+tracing_enabled=true";
            }
            expect_failure(Error::Unsupported, [&] { (void)aot::describe_mixed(flagged, clean_table); }, label);
            vm::StaticState statics;
            const auto before = statics.retained_bytes();
            expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(flagged, statics); }, label);
            check(statics.retained_bytes() == before, "flagged compile_calls mutated StaticState");
            expect_failure(Error::Unsupported, [&] {
                (void)runtime::compile_mixed_plan(flagged, clean_table, statics, sel, clean_pkg);
            }, label);
            check(statics.retained_bytes() == before, "flagged compile_mixed_plan mutated StaticState");
            if (variant == 3 || variant == 4) {
                expect_failure(Error::Unsupported, [&] {
                    (void)runtime::compile_lifetime(flagged, statics, false);
                }, "compile_lifetime(allow_tracing=false) accepted plan.tracing_enabled");
                check(statics.retained_bytes() == before, "failed compile_lifetime mutated StaticState");
            }
            if (variant == 3) {
                expect_failure(Error::Unsupported, [&] {
                    (void)runtime::compile_lifetime(flagged, statics, true);
                }, "compile_lifetime(allow_tracing=true) accepted tracing without lifetime_enabled");
                check(statics.retained_bytes() == before, "failed C2 compile_lifetime mutated StaticState");
            } else if (variant == 4) {
                const auto opt_in = runtime::compile_lifetime(flagged, statics, true);
                check(opt_in.needs_finalizers() && opt_in.needs_tracing() && !opt_in.has_compiled(),
                      "opt-in C2 compile_lifetime flags unexpected");
            }
        }
    }

    // 2f. Crafted CallPlan with a Finalize delegate target or a finalizable dispatch
    //     receiver (FinalSub dispatching inherited PlainBase::ReadTag), or null instances
    //     with a LifetimeOp site, must be rejected by describe_mixed.
    {
        auto del_plan = make_base(m_entry, t_probe, final_fx.m_alloc_plain_base);
        del_plan.methods.front().checked.instructions = {{ir::Op::Ret, 0, 0, 0, 0}};
        del_plan.methods.front().checked.blocks = {{0, 1, 0}};
        del_plan.dispatch.include_delegate(obj_t, m_item_fin);
        expect_failure(Error::Unsupported, [&] { (void)aot::describe_mixed(del_plan, table); },
                       "describe_mixed accepted Finalize delegate target");

        auto disp_plan = make_base(m_entry, t_probe, final_fx.m_alloc_plain_base);
        {
            ir::CheckedMethod probe_body{};
            probe_body.argument_count = 1;
            probe_body.slot_count = 4;
            probe_body.returns_value = true;
            ir::ManagedSite lds{};
            lds.op = ir::ManagedOp::LoadStatic;
            lds.il_offset = 0;
            lds.source = 1;
            lds.destination = 1;
            lds.result = {ir::Kind::Ref, m_plain_base};
            lds.binding.owner = {ir::Kind::Ref, t_probe};
            lds.binding.value = {ir::Kind::Ref, m_plain_base};
            ir::ManagedSite vcall{};
            vcall.op = ir::ManagedOp::CallVirt;
            vcall.il_offset = 5;
            vcall.source = 1;
            vcall.count = 1;
            vcall.destination = 1;
            vcall.result = {ir::Kind::I32, i32_t};
            vcall.binding.symbol = m_plain_read;
            vcall.binding.owner = {ir::Kind::Ref, m_plain_base};
            vcall.binding.value = {ir::Kind::I32, i32_t};
            vcall.binding.receiver_type = m_plain_base;
            vcall.roots = {{1, {ir::Kind::Ref, m_plain_base}}};
            probe_body.sites = {lds, vcall};
            const std::set<Id> known_recv{t_final_sub};
            prepare::DispatchClosure closure(&known_recv, m_entry);
            (void)closure.observe(table, m_entry, probe_body, disp_plan.dispatch);
        }
        check(!disp_plan.dispatch.targets().empty(), "expected populated FinalSub dispatch target");
        // Keep body sites empty so ONLY dispatch.targets() carries FinalSub!
        disp_plan.methods.front().checked.instructions = {{ir::Op::Ret, 0, 0, 0, 0}};
        disp_plan.methods.front().checked.blocks = {{0, 1, 0}};
        expect_failure(Error::Unsupported, [&] { (void)aot::describe_mixed(disp_plan, table); },
                       "describe_mixed accepted FinalSub dispatch target receiver");

        auto null_inst = make_base(m_entry, t_probe, final_fx.m_alloc_plain_base);
        null_inst.instances = nullptr;
        ir::ManagedSite call{};
        call.op = ir::ManagedOp::Call;
        call.il_offset = 0;
        call.source = 1;
        call.count = 0;
        call.destination = 0;
        call.binding.service = static_cast<U32>(runtime::LifetimeOp::WaitForPendingFinalizers);
        null_inst.methods.front().checked.sites = {call};
        null_inst.methods.front().checked.instructions = {{ir::Op::Managed, 1, 0, 0, 0}, {ir::Op::Ret, 0, 0, 0, 5}};
        null_inst.methods.front().checked.blocks = {{0, 2, 0}};
        expect_failure(Error::Unsupported, [&] { (void)aot::describe_mixed(null_inst, table); },
                       "describe_mixed accepted null-instances lifetime plan");
    }

    std::puts("[2/5] Crafted/opt-in CallPlan describe_mixed + compile_calls guards OK");
}

// 3. Tampered NCB1 metadata claiming non-finalizable for a finalizable type
//    (stripped NCB1, mutated NCB1 words, and Plain.dll -> Final.dll NCB1
//    transplant) must be rejected cleanly on load/bind with zero state change.
void test_ncb1_tamper_and_transplant(const FrameworkPack& fx, const PeFixture& plain_fx,
                                     const PeFixture& final_fx) {
    const metadata::CliImage plain_img(plain_fx.bytes());
    const metadata::CliImage final_img(final_fx.bytes());
    const auto plain_scope = fx.scope_with(plain_img);
    const auto final_scope = fx.scope_with(final_img);

    // Build a valid NCB1-bearing static package from Plain.dll::ReadSharedItem.
    types::InstantiationTable plain_table(plain_scope);
    const auto built = build_package(plain_scope, plain_table, plain_fx.m_read_shared_item,
                                     301u, aot::Selection::All);
    built.bind_entries();
    const auto ncb1_pos = find_ncb1_trailer(built.proof.words);
    check(ncb1_pos < built.proof.words.size(), "Plain ReadSharedItem missing NCB1 trailer");
    const std::vector<Id> all_ids = {built.plan.entry};
    const auto valid_pkg = built.mixed_for(all_ids);

    // 3a. Valid Plain.dll package binds and executes with exact parity.
    {
        types::LayoutTable layouts(plain_table);
        vm::StaticState statics;
        vm::ManagedHeap heap(plain_table, layouts);
        runtime::ManagedServices services{plain_table, layouts, heap};
        const auto prog = runtime::compile_mixed(plain_table, built.plan.entry, statics,
                                                 all_ids, valid_pkg, true);
        check(prog.has_compiled(), "compile_mixed did not set has_compiled()");
        const std::int32_t arg = 42;
        interp::Execution exec{10000};
        runtime::CallStatus status{};
        const auto result = runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
        check(result == 42 && !status.faulted && status.compiled_entries == 1 &&
              status.interpreted_entries == 0, "valid Plain NCB1 static execution mismatch");
    }

    // 3b. Stripping the NCB1 trailer rejects cleanly with Error::BadImage.
    {
        auto stripped = valid_pkg;
        stripped.proof.words.resize(ncb1_pos);
        vm::StaticState statics;
        const auto before = statics.retained_bytes();
        expect_failure(Error::BadImage, [&] {
            (void)runtime::compile_mixed(plain_table, built.plan.entry, statics,
                                         all_ids, stripped, true);
        }, "stripped NCB1 trailer");
        check(statics.retained_bytes() == before, "stripped NCB1 mutated StaticState");
    }

    // 3c. Flipping every single word in the NCB1 trailer (including the owner
    //     non-finalizable witness word) rejects cleanly with Error::BadImage.
    for (std::size_t i = ncb1_pos; i < valid_pkg.proof.words.size(); ++i) {
        auto mutated = valid_pkg;
        mutated.proof.words[i] ^= 1u;
        vm::StaticState statics;
        const auto before = statics.retained_bytes();
        expect_failure(Error::BadImage, [&] {
            (void)runtime::compile_mixed(plain_table, built.plan.entry, statics,
                                         all_ids, mutated, true);
        }, "mutated NCB1 trailer word");
        check(statics.retained_bytes() == before, "mutated NCB1 mutated StaticState");
    }

    // 3d. Transplant attack #1: Plain.dll's StaticPackage (claiming Item is
    //     non-finalizable) bound against live Final.dll via bind_static -> BadImage.
    {
        ScopedLinkedPackage link(&built.static_pkg);
        types::InstantiationTable final_table(final_scope);
        vm::StaticState statics;
        const auto before = statics.retained_bytes();
        expect_failure(Error::BadImage, [&] {
            (void)runtime::bind_static(final_table, statics, 301u);
        }, "Plain StaticPackage bound against Final.dll");
        check(statics.retained_bytes() == before, "transplanted StaticPackage mutated StaticState");
    }

    // 3e. Transplant attack #2: Tampered StaticPackage whose embedded image bytes
    //     match Final.dll while its NCB1 proof words are copied from Plain.dll
    //     (claiming Item is non-finalizable!) -> rejected cleanly on bind_static
    //     AND compile_mixed!
    {
        auto forged_static = built.static_pkg;
        const aot::StaticImage final_static_img{final_fx.pe.data(), static_cast<U32>(final_fx.pe.size())};
        forged_static.images = &final_static_img;
        forged_static.image_count = 1u;
        ScopedLinkedPackage link(&forged_static);
        types::InstantiationTable final_table(final_scope);
        vm::StaticState statics;
        const auto before = statics.retained_bytes();
        expect_failure(Error::Unsupported, [&] {
            (void)runtime::bind_static(final_table, statics, 301u);
        }, "forged Final-image + Plain-NCB1 StaticPackage");
        check(statics.retained_bytes() == before, "forged StaticPackage mutated StaticState");

        auto forged_mixed = valid_pkg;
        forged_mixed.proof.images = {final_fx.bytes()};
        const auto final_entry = final_table.entry({0, final_fx.m_read_shared_item});
        expect_failure(Error::Unsupported, [&] {
            (void)runtime::compile_mixed(final_table, final_entry, statics,
                                         {final_entry}, forged_mixed, true);
        }, "forged Final-image + Plain-NCB1 compile_mixed");
        check(statics.retained_bytes() == before, "forged compile_mixed mutated StaticState");
    }

    // 3f. Same forged Plain-NCB1 + Final.dll attack on AllocItem (newobj).
    {
        types::InstantiationTable ptable(plain_scope);
        const auto alloc_built = build_package(plain_scope, ptable, plain_fx.m_alloc_item,
                                               302u, aot::Selection::All);
        auto forged = alloc_built.static_pkg;
        const aot::StaticImage final_static_img{final_fx.pe.data(), static_cast<U32>(final_fx.pe.size())};
        forged.images = &final_static_img;
        forged.image_count = 1u;
        ScopedLinkedPackage link(&forged);
        types::InstantiationTable ftable(final_scope);
        vm::StaticState statics;
        expect_failure(Error::Unsupported, [&] {
            (void)runtime::bind_static(ftable, statics, 302u);
        }, "forged Final-image + Plain-NCB1 AllocItem");
    }

    std::puts("[3/5] NCB1 tamper, strip, witness flip & Plain->Final transplant rejections OK");
}

// 4. Mixed-mode static+interpreter boundary & public C ABI seal_static:
//    - All 3 mixed selection modes (All, Root, Callees) reject active FinalizerExecutor.
//    - Post-detach smuggling (FinalSub allocated into SharedBase, then executor detached
//      so services.finalizers == nullptr) is rejected by static+mixed invoke_calls AND
//      by ordinary interpreted LoadField / MemberwiseClone.
//    - Public C ABI ncr_query -> seal_static cannot execute or fall back to finalizers
//      via sibling interpreted methods, and rejects forged NCB1 packages at NCR_STAGE_SEAL.
void test_mixed_mode_and_public_abi(const FrameworkPack& fx, const PeFixture& plain_fx,
                                    const PeFixture& final_fx) {
    const metadata::CliImage plain_img(plain_fx.bytes());
    const metadata::CliImage final_img(final_fx.bytes());
    const auto plain_scope = fx.scope_with(plain_img);
    const auto scope = fx.scope_with(final_img);

    // Helper to build a trivial opt-in Finalizer program for FinalSub::Finalize.
    auto register_final_sub = [&](types::InstantiationTable& table, vm::StaticState& statics,
                                  runtime::FinalizerExecutor& exec) -> Id {
        const Id mod = table.module_type(0);
        const Id t_sub = table.bind_type_in(mod, final_fx.t_final_sub);
        const Id m_fin = table.declared_method(t_sub, final_fx.m_final_sub_fin);
        (void)table.relations(0);
        (void)table.initializer(mod);
        (void)table.initializer(t_sub);
        prepare::CallPlan fin_plan{};
        fin_plan.entry = m_fin;
        fin_plan.instances = &table;
        fin_plan.types = {{mod, 0, 0, false}, {t_sub, mod, 0, true}};
        prepare::PlannedMethod pm{m_fin, t_sub, {0, final_fx.m_final_sub_fin}, {}};
        pm.checked.argument_count = 1;
        pm.checked.local_count = 0;
        pm.checked.slot_count = 2;
        pm.checked.returns_value = false;
        pm.checked.instructions = {{ir::Op::RetVoid, 0, 0, 0, 0}};
        pm.checked.blocks = {{0, 1, 0}};
        fin_plan.methods.push_back(std::move(pm));
        exec.register_finalizer(t_sub, runtime::compile_finalizer(fin_plan, statics));
        return t_sub;
    };

    // 4a. Test all 3 mixed modes (All, Root, Callees) on ReadBaseViaCallee (2 methods:
    //     Probe::ReadBaseViaCallee -> PlainBase::ReadTag).
    for (const auto mode : {aot::Selection::All, aot::Selection::Root, aot::Selection::Callees}) {
        types::InstantiationTable table(scope);
        const auto built = build_package(scope, table, final_fx.m_read_base_via_callee, 401u, mode);
        built.bind_entries();
        check(built.plan.methods.size() == 2, "expected 2 methods in ReadBaseViaCallee closure");

        std::vector<Id> selected;
        for (const auto& sym : built.static_symbols) selected.push_back(sym.method);
        const auto pkg = built.mixed_for(selected);

        types::LayoutTable layouts(table);
        vm::StaticState statics;
        vm::ManagedHeap heap(table, layouts);
        runtime::ManagedServices services{table, layouts, heap};
        const auto prog = runtime::compile_mixed(table, built.plan.entry, statics, selected, pkg, true);
        check(prog.has_compiled(), "mixed program must report has_compiled()");

        // Baseline without finalizers succeeds and exercises the exact requested backend mix.
        {
            const std::int32_t arg = 17;
            interp::Execution exec{10000};
            runtime::CallStatus status{};
            const auto v = runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
            check(v == 17 && !status.faulted, "clean mixed baseline failed");
        }

        // Active FinalizerExecutor attached -> MUST reject at entry with 0 steps!
        {
            runtime::FinalizerExecutor fin_exec(services, statics, {410u + static_cast<U64>(mode), 8, 50000});
            const Id t_sub = register_final_sub(table, statics, fin_exec);
            const auto sub_obj = fin_exec.allocate_finalizable(t_sub);
            const Id t_probe = table.bind_type_in(table.module_type(0), final_fx.t_probe);
            const Id f_shared = table.bind_field(built.plan.entry, final_fx.f_shared_base);
            statics.store_reference(t_probe, f_shared, sub_obj);

            const std::int32_t arg = 99;
            interp::Execution exec{10000};
            runtime::CallStatus status{};
            expect_failure(Error::Unsupported, [&] {
                (void)runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
            }, "mixed program invoked with active FinalizerExecutor");
            check(exec.executed == 0 && status.compiled_entries == 0 &&
                  status.interpreted_entries == 0, "refused mixed call executed instructions");

            // Close/detach FinalizerExecutor (services.finalizers is now nullptr!) while
            // the smuggled FinalSub instance remains stored in Probe.SharedBase!
            fin_exec.close();
            check(services.finalizers == nullptr, "executor did not detach");

            // 4b. Post-detach smuggling: mixed program with services.finalizers == nullptr
            //     MUST STILL reject at entry (0 steps) because the heap holds finalizable descriptors!
            interp::Execution exec2{10000};
            runtime::CallStatus status2{};
            expect_failure(Error::Unsupported, [&] {
                (void)runtime::invoke_calls(prog, statics, &arg, 1, exec2, {}, &status2, &services);
            }, "mixed program invoked post-detach on heap with smuggled FinalSub");
            check(exec2.executed == 0 && status2.compiled_entries == 0 &&
                  status2.interpreted_entries == 0, "post-detach mixed call executed instructions");
        }

        // 4b-ii. Handle-only lifetime state (DependentHandle / GCHandle allocated on a fresh
        //        heap with NO FinalizerExecutor and NO finalizable objects) MUST ALSO reject
        //        compiled mixed execution at 0 steps!
        for (const bool use_dep : {true, false}) {
            vm::StaticState statics_h;
            vm::ManagedHeap heap_h(table, layouts);
            runtime::ManagedServices services_h{table, layouts, heap_h};
            const auto prog_h = runtime::compile_mixed(table, built.plan.entry, statics_h, selected, pkg, true);
            const Id t_pb = table.bind_type_in(table.module_type(0), final_fx.t_plain_base);
            const auto plain_obj = heap_h.allocate(t_pb);
            if (use_dep) {
                const auto h = heap_h.alloc_dependent_handle(plain_obj, {});
                heap_h.free_dependent_handle(h);
            } else {
                const auto h = heap_h.alloc_gc_handle(plain_obj, vm::GcHandleKind::Weak);
                heap_h.free_gc_handle(h);
            }
            check(heap_h.has_lifetime_state(), "expected latched has_lifetime_state()");
            const std::int32_t arg = 19;
            interp::Execution exec_h{10000};
            runtime::CallStatus status_h{};
            expect_failure(Error::Unsupported, [&] {
                (void)runtime::invoke_calls(prog_h, statics_h, &arg, 1, exec_h, {}, &status_h, &services_h);
            }, use_dep ? "mixed program on DependentHandle-tainted heap"
                       : "mixed program on GCHandle-tainted heap");
            check(exec_h.executed == 0 && status_h.compiled_entries == 0 &&
                  status_h.interpreted_entries == 0, "handle-tainted mixed call executed steps");
        }
    }

    // 4c. Post-detach smuggling on CollectSharedBase & CloneSharedBase (MemberwiseClone)
    //     plus ordinary interpreted compile_calls field/clone guards!
    for (const auto tok : {final_fx.m_read_shared_base, final_fx.m_collect_shared_base,
                           final_fx.m_clone_shared_base}) {
        types::InstantiationTable table(scope);
        const auto built = build_package(scope, table, tok, 402u, aot::Selection::Root);
        built.bind_entries();
        std::vector<Id> selected;
        for (const auto& sym : built.static_symbols) selected.push_back(sym.method);
        const auto pkg = built.mixed_for(selected);

        types::LayoutTable layouts(table);
        vm::StaticState statics;
        vm::ManagedHeap heap(table, layouts);
        runtime::ManagedServices services{table, layouts, heap};
        const auto mixed_prog = runtime::compile_mixed(table, built.plan.entry, statics, selected, pkg, true);
        const auto interp_prog = runtime::compile_calls(built.plan, statics);

        // Allocate FinalSub (finalizable subclass of PlainBase!), write Tag = 777, store
        // into Probe.SharedBase, then test BOTH live detach (services.finalizers = nullptr)
        // AND post-close resumed StaticState!
        {
            runtime::FinalizerExecutor fin_exec(services, statics, {450u + (tok & 0xffu), 8, 50000});
            const Id t_sub = register_final_sub(table, statics, fin_exec);
            const auto sub_obj = fin_exec.allocate_finalizable(t_sub);
            const Id f_tag = table.bind_field(
                table.declared_method(table.bind_type_in(table.module_type(0), final_fx.t_plain_base),
                                      final_fx.m_plain_read_tag),
                final_fx.f_plain_tag);
            const U32 tag_val = 777u;
            heap.heap().write_bytes(sub_obj, layouts.field_offset(f_tag), &tag_val, sizeof(tag_val));
            const Id t_probe = table.bind_type_in(table.module_type(0), final_fx.t_probe);
            const Id f_shared = table.bind_field(built.plan.entry, final_fx.f_shared_base);
            const auto init = statics.begin(t_probe, vm::StaticTrigger::Field);
            check(init.method == 0, "unexpected Probe .cctor");
            statics.store_reference(t_probe, f_shared, sub_obj);

            // Live detach: clear services.finalizers while FinalSub stays rooted in SharedBase.
            services.finalizers = nullptr;
            {
                const std::int32_t arg = 5;
                interp::Execution exec{10000};
                expect_failure(Error::Unsupported, [&] {
                    (void)runtime::invoke_calls(mixed_prog, statics, &arg, 1, exec, {}, nullptr, &services);
                }, "live-detach static mixed Collect/Clone/ReadBase");
                check(exec.executed == 0, "live-detach mixed executed steps");
            }
            {
                const std::int32_t arg = 5;
                interp::Execution exec{10000};
                expect_failure(Error::Unsupported, [&] {
                    (void)runtime::invoke_calls(interp_prog, statics, &arg, 1, exec, {}, nullptr, &services);
                }, "ordinary interpreted program accessed smuggled FinalSub without FinalizerExecutor");
            }
            services.finalizers = &fin_exec;
            fin_exec.close();
        }
        check(services.finalizers == nullptr, "expected detached services.finalizers");

        // Even if a rogue host resumes StaticState ownership after fin_exec.close(),
        // BOTH mixed_prog (0 steps) and interp_prog still refuse access!
        statics.resume_owner(vm::StaticState::current_owner_identity(), false);
        {
            const std::int32_t arg = 5;
            interp::Execution exec{10000};
            expect_failure(Error::Unsupported, [&] {
                (void)runtime::invoke_calls(mixed_prog, statics, &arg, 1, exec, {}, nullptr, &services);
            }, "post-close resumed static mixed Collect/Clone/ReadBase");
            check(exec.executed == 0, "post-close mixed executed steps");
        }
        {
            const std::int32_t arg = 5;
            interp::Execution exec{10000};
            expect_failure(Error::Unsupported, [&] {
                (void)runtime::invoke_calls(interp_prog, statics, &arg, 1, exec, {}, nullptr, &services);
            }, "post-close resumed interpreted program accessed smuggled FinalSub");
        }
    }

    // 4d. Public C ABI ncr_query -> NCR_ApiR6::seal_static + mixed sibling interpreted methods:
    //     Verify seal_static binds AllocPlainBase cleanly, runs compiled AOT code,
    //     refuses resolve_values, and refuses every finalizable/lifetime sibling method
    //     with NCR_UNSUPPORTED (0 steps, 0 effects) without poisoning the healthy context!
    {
        const NCR_Api* base_api = nullptr;
        check(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR8), &base_api) == NCR_OK && base_api != nullptr,
              "ncr_query R8 failed");
        const auto* api8 = reinterpret_cast<const NCR_ApiR8*>(base_api);
        const auto* api6 = &api8->base.base;
        const auto* api3 = &api6->base;
        const auto* api1 = &api3->base;

        types::InstantiationTable table(scope);
        const auto built = build_package(scope, table, final_fx.m_alloc_plain_base,
                                         477u, aot::Selection::All);
        built.bind_entries();
        ScopedLinkedPackage link(&built.static_pkg);

        NCR_Handle ctx = 0;
        check(api1->base.create(&ctx) == NCR_OK && ctx != 0, "create_context failed");
        NCR_Handle user_img = 0;
        NCR_Handle fw_img = 0;
        check(api1->load(ctx, {final_fx.pe.data(), static_cast<U32>(final_fx.pe.size())}, &user_img) == NCR_OK,
              "load Final.dll failed");
        check(api3->load_framework(ctx, {fx.core_bytes.data(), static_cast<U32>(fx.core_bytes.size())}, &fw_img) == NCR_OK,
              "load CoreLib failed");
        check(api3->load_framework(ctx, {fx.rt_bytes.data(), static_cast<U32>(fx.rt_bytes.size())}, &fw_img) == NCR_OK,
              "load System.Runtime failed");
        check(api3->load_framework(ctx, {fx.col_bytes.data(), static_cast<U32>(fx.col_bytes.size())}, &fw_img) == NCR_OK,
              "load System.Collections failed");

        check(api6->seal_static(ctx, 477u) == NCR_OK, "seal_static AllocPlainBase failed");

        // Pinned static AOT method executes cleanly.
        NCR_Handle m_static = 0;
        check(api1->resolve(ctx, user_img, ncr_bytes("Nova.AotFin.Probe"),
                            ncr_bytes("AllocPlainBase"), ncr_bytes("i32(i32)"), &m_static) == NCR_OK,
              "resolve AllocPlainBase failed");
        std::int32_t input = 123;
        std::int32_t output = 0;
        check(api1->invoke_i32(ctx, m_static, &input, 1, &output) == NCR_OK && output == 123,
              "seal_static AllocPlainBase result mismatch");

        // resolve_values must stay refused on a seal_static context.
        NCR_Handle m_val = 0;
        check(api8->resolve_values(ctx, user_img, ncr_bytes("Nova.AotFin.Probe"),
                                   ncr_bytes("AllocPlainBase"), ncr_bytes("i32(i32)"), &m_val) == NCR_UNSUPPORTED,
              "resolve_values allowed on seal_static context");

        // Ordinary non-finalizable sibling interpreted method works on the same context.
        NCR_Handle m_sibling = 0;
        check(api1->resolve(ctx, user_img, ncr_bytes("Nova.AotFin.Probe"),
                            ncr_bytes("ReadSharedBase"), ncr_bytes("i32(i32)"), &m_sibling) == NCR_OK,
              "resolve ReadSharedBase failed");
        input = 55;
        output = 0;
        check(api1->invoke_i32(ctx, m_sibling, &input, 1, &output) == NCR_OK && output == 55,
              "sibling ReadSharedBase failed");

        // Every finalizable/lifetime sibling method must be refused at NCR_STAGE_PREPARE
        // with NCR_UNSUPPORTED, 0 steps, 0 effects, and context stays healthy!
        const struct { const char* type; const char* method; } forbidden_siblings[] = {
            {"Nova.AotFin.Probe", "AllocItem"},
            {"Nova.AotFin.Probe", "CallSuppress"},
            {"Nova.AotFin.Probe", "CallReRegister"},
            {"Nova.AotFin.Probe", "CallWait"},
            {"Nova.AotFin.Probe", "AllocWeak"},
            {"Nova.AotFin.Probe", "AllocDep"},
            {"Nova.AotFin.Probe", "CallObjectFinalize"},
            {"Nova.AotFin.Item", "DirectCallFinalize"},
            {"Nova.AotFin.FinalProbe", "AllocDerived"},
            {"Nova.AotFin.FinalProbe", "AllocExplicitFin"},
            {"Nova.AotFin.FinalProbe", "AllocFinalSub"},
            {"Nova.AotFin.FinalProbe", "RentArrayPool"},
            {"Nova.AotFin.FinalProbe", "AllocEventSource"},
        };
        for (const auto& entry : forbidden_siblings) {
            NCR_Handle m_bad = 0;
            check(api1->resolve(ctx, user_img, ncr_bytes(entry.type), ncr_bytes(entry.method),
                                ncr_bytes("i32(i32)"), &m_bad) == NCR_OK,
                  "resolve forbidden sibling failed");
            std::int32_t bad_in = 7;
            std::int32_t bad_out = -999;
            check(api1->invoke_i32(ctx, m_bad, &bad_in, 1, &bad_out) == NCR_UNSUPPORTED &&
                  bad_out == -999, "forbidden finalizer sibling was not rejected with NCR_UNSUPPORTED");
            NCR_FailureInfo info{};
            U32 needed = 0;
            check(api1->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK &&
                  info.status == NCR_UNSUPPORTED && info.stage == NCR_STAGE_PREPARE &&
                  info.steps == 0 && info.effects == 0 &&
                  info.health == NCR_HEALTH_HEALTHY &&
                  info.disposition == NCR_DISPOSITION_CONTINUE,
                  "forbidden sibling failure_info unexpected");
        }

        // Pinned static AOT method still works after all sibling refusals.
        input = 321;
        output = 0;
        check(api1->invoke_i32(ctx, m_static, &input, 1, &output) == NCR_OK && output == 321,
              "pinned static method broken after sibling refusals");
        check(api1->base.close(ctx) == NCR_OK, "close_context failed");
    }

    // 4e. Public C ABI seal_static MUST reject a forged StaticPackage whose
    //     embedded image matches Final.dll while its NCB1 words come from Plain.dll
    //     at NCR_STAGE_SEAL with 0 steps and 0 effects!
    {
        const NCR_Api* base_api = nullptr;
        check(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR6), &base_api) == NCR_OK && base_api != nullptr,
              "ncr_query R6 failed");
        const auto* api6 = reinterpret_cast<const NCR_ApiR6*>(base_api);
        const auto* api3 = &api6->base;
        const auto* api1 = &api3->base;

        types::InstantiationTable plain_table(plain_scope);
        const auto plain_built = build_package(plain_scope, plain_table, plain_fx.m_read_shared_item,
                                               478u, aot::Selection::All);
        auto forged = plain_built.static_pkg;
        const aot::StaticImage final_static_img{final_fx.pe.data(), static_cast<U32>(final_fx.pe.size())};
        forged.images = &final_static_img;
        forged.image_count = 1u;
        ScopedLinkedPackage link(&forged);

        NCR_Handle ctx = 0;
        check(api1->base.create(&ctx) == NCR_OK && ctx != 0, "create_context for forged seal failed");
        NCR_Handle user_img = 0;
        NCR_Handle fw_img = 0;
        check(api1->load(ctx, {final_fx.pe.data(), static_cast<U32>(final_fx.pe.size())}, &user_img) == NCR_OK,
              "load Final.dll for forged seal failed");
        check(api3->load_framework(ctx, {fx.core_bytes.data(), static_cast<U32>(fx.core_bytes.size())}, &fw_img) == NCR_OK,
              "load CoreLib for forged seal failed");
        check(api3->load_framework(ctx, {fx.rt_bytes.data(), static_cast<U32>(fx.rt_bytes.size())}, &fw_img) == NCR_OK,
              "load System.Runtime for forged seal failed");
        check(api3->load_framework(ctx, {fx.col_bytes.data(), static_cast<U32>(fx.col_bytes.size())}, &fw_img) == NCR_OK,
              "load System.Collections for forged seal failed");

        check(api6->seal_static(ctx, 478u) == NCR_UNSUPPORTED,
              "public C ABI seal_static accepted forged Final.dll + Plain.dll NCB1 package");
        NCR_FailureInfo info{};
        U32 needed = 0;
        check(api1->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK &&
              info.status == NCR_UNSUPPORTED && info.stage == NCR_STAGE_SEAL &&
              info.steps == 0 && info.effects == 0,
              "forged seal_static failure_info unexpected");
        check(api1->base.close(ctx) == NCR_OK, "close forged seal context failed");
    }

    std::puts("[4/5] Mixed-mode static+interpreter smuggling & public C ABI seal_static guards OK");
}

// 5. Wave 8 R9 seal_profile / R6 seal_static mutual exclusion (Sub-option B-1):
//    - Negotiating NCR_ApiR9 preserves R6 seal_static and StaticPackage protocol=3.
//    - Failed seal_profile calls roll back atomically (open healthy context) so a
//      subsequent seal_static succeeds cleanly.
//    - Sealed contexts (seal_static, seal, or empty) strictly reject seal_profile
//      with NCR_WRONG_STATE at NCR_STAGE_SEAL (0 steps, 0 effects) without disturbing
//      pinned static execution.
//    - Active or post-detach TracingRuntime / GcHandleNormal state rejects compiled
//      static/mixed execution at invoke_calls entry with 0 steps.
class StubTracingRuntime final : public runtime::TracingRuntime {
public:
    void execute_service(runtime::TracingCallContext&) override {
        throw Failure{Error::InternalError, "stub tracing service must never execute in static AOT"};
    }
    void unwind_init_scopes(std::uint32_t) noexcept override {}
    bool has_tracing_state() const noexcept override { return true; }
};

struct MockTracingState {
    U64 next_handle = 100u;
    U32 register_count = 0u;
    U32 revoke_count = 0u;
    U32 release_count = 0u;
};

NCR_Status NCR_CALL noop_trace_register(void* user, uint32_t, const uint8_t*, const uint8_t*,
                                        uint32_t, const NCR_TracingHostGate*, uint64_t,
                                        uint64_t* native_handle) {
    auto* state = static_cast<MockTracingState*>(user);
    if (state) {
        ++state->register_count;
    }
    if (native_handle) {
        *native_handle = state ? ++state->next_handle : 1u;
    }
    return NCR_OK;
}

void NCR_CALL noop_trace_revoke(void* user, uint64_t, uint32_t) {
    if (auto* state = static_cast<MockTracingState*>(user)) {
        ++state->revoke_count;
    }
}

NCR_Status NCR_CALL noop_trace_release(void* user, uint64_t, uint32_t, uint32_t* outcome) {
    if (auto* state = static_cast<MockTracingState*>(user)) {
        ++state->release_count;
    }
    if (outcome) {
        *outcome = NCR_TRACE_OUTCOME_COMPLETED;
    }
    return NCR_OK;
}

NCR_TracingProvider make_mock_tracing_provider(MockTracingState* state = nullptr) {
    NCR_TracingProvider provider{};
    provider.version = NCR_TRACING_PROVIDER_VERSION;
    provider.size = sizeof(NCR_TracingProvider);
    provider.quiescence_mode = NCR_TRACE_QUIESCENCE_LOCAL;
    provider.max_transfer_bytes = 4096u;
    provider.provider_mask = NCR_TRACE_PROVIDER_ETW | NCR_TRACE_PROVIDER_EVENTPIPE;
    provider.reserved = 0u;
    provider.user = state;
    provider.register_source = noop_trace_register;
    provider.revoke_source = noop_trace_revoke;
    provider.release_source = noop_trace_release;
    return provider;
}

void test_r9_profile_and_tracing_aot_boundary(const FrameworkPack& fx, const PeFixture& final_fx) {
    static_assert(sizeof(NCR_Profile) == 32, "NCR_Profile ABI size must remain 32 bytes");
    static_assert(sizeof(NCR_TraceEvent) == 96, "NCR_TraceEvent ABI size must remain 96 bytes");

    const NCR_Api* base_api = nullptr;
    check(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &base_api) == NCR_OK && base_api != nullptr &&
          base_api->size >= sizeof(NCR_ApiR9), "ncr_query R9 failed");
    const auto* api9 = reinterpret_cast<const NCR_ApiR9*>(base_api);
    const auto* api8 = &api9->base;
    const auto* api7 = &api8->base;
    const auto* api6 = &api7->base;
    const auto* api3 = &api6->base;
    const auto* api1 = &api3->base;
    check(api9->seal_profile != nullptr, "NCR_ApiR9::seal_profile pointer is null");

    auto check_seal_failure = [&](NCR_Status actual, NCR_Status expected, bool admitted, const char* label) {
        if (actual != expected) {
            std::fprintf(stderr, "finalizer_aot_test FAILED (%s): got status=%d expected=%d\n",
                         label, static_cast<int>(actual), static_cast<int>(expected));
            std::exit(1);
        }
        NCR_FailureInfo info{};
        U32 needed = 0;
        const U32 want_health = admitted ? NCR_HEALTH_HEALTHY : NCR_HEALTH_UNKNOWN;
        const U32 want_disp = admitted ? NCR_DISPOSITION_CONTINUE : NCR_DISPOSITION_UNKNOWN;
        check(api1->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK &&
              info.status == expected && info.stage == NCR_STAGE_SEAL &&
              info.steps == 0 && info.effects == 0 &&
              info.health == want_health &&
              info.disposition == want_disp,
              label);
    };

    const NCR_Profile valid_c1{
        NCR_PROFILE_VERSION, sizeof(NCR_Profile), NCR_CAP_RUNTIME_LIFETIME, 0u, 0u, 0u, 0u};
    const NCR_Profile valid_c2{
        NCR_PROFILE_VERSION, sizeof(NCR_Profile),
        NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING, 0u, 0u, 0u, 0u};
    const NCR_Profile unknown_cap{
        NCR_PROFILE_VERSION, sizeof(NCR_Profile), 0x4u, 0u, 0u, 0u, 0u};
    const NCR_TracingProvider mock_provider = make_mock_tracing_provider();

    // 5a. Empty open context rejects seal_profile with NCR_WRONG_STATE (both known and unknown caps).
    {
        NCR_Handle empty_ctx = 0;
        check(api1->base.create(&empty_ctx) == NCR_OK && empty_ctx != 0, "create empty_ctx failed");
        check_seal_failure(api9->seal_profile(empty_ctx, &valid_c1, nullptr),
                           NCR_WRONG_STATE, true, "empty ctx seal_profile C1");
        check_seal_failure(api9->seal_profile(empty_ctx, &unknown_cap, nullptr),
                           NCR_WRONG_STATE, true, "empty ctx seal_profile unknown cap");
        check(api1->base.close(empty_ctx) == NCR_OK, "close empty_ctx failed");
    }

    // 5b. Failed seal_profile calls (invalid descriptors + unknown capability bit) leave a
    //     populated open context healthy & unsealed so seal_static succeeds; afterward,
    //     seal_profile on the seal_static context returns NCR_WRONG_STATE without disturbing
    //     the pinned static AOT method.
    const metadata::CliImage final_img(final_fx.bytes());
    const auto scope = fx.scope_with(final_img);
    {
        types::InstantiationTable table(scope);
        const auto built = build_package(scope, table, final_fx.m_alloc_plain_base,
                                         479u, aot::Selection::All);
        built.bind_entries();
        ScopedLinkedPackage link(&built.static_pkg);

        NCR_Handle ctx = 0;
        check(api1->base.create(&ctx) == NCR_OK && ctx != 0, "create R9 rollback ctx failed");
        NCR_Handle user_img = 0;
        NCR_Handle fw_img = 0;
        check(api1->load(ctx, {final_fx.pe.data(), static_cast<U32>(final_fx.pe.size())}, &user_img) == NCR_OK,
              "load Final.dll in R9 rollback ctx failed");
        check(api3->load_framework(ctx, {fx.core_bytes.data(), static_cast<U32>(fx.core_bytes.size())}, &fw_img) == NCR_OK,
              "load CoreLib in R9 rollback ctx failed");
        check(api3->load_framework(ctx, {fx.rt_bytes.data(), static_cast<U32>(fx.rt_bytes.size())}, &fw_img) == NCR_OK,
              "load Runtime in R9 rollback ctx failed");
        check(api3->load_framework(ctx, {fx.col_bytes.data(), static_cast<U32>(fx.col_bytes.size())}, &fw_img) == NCR_OK,
              "load Collections in R9 rollback ctx failed");

        check_seal_failure(api9->seal_profile(ctx, nullptr, nullptr),
                           NCR_BAD_ARGUMENT, false, "seal_profile null profile");
        {
            auto p = valid_c1;
            p.version = 2u;
            check_seal_failure(api9->seal_profile(ctx, &p, nullptr),
                               NCR_VERSION_MISMATCH, false, "seal_profile bad version");
        }
        {
            auto p = valid_c1;
            p.size = sizeof(NCR_Profile) - 4u;
            check_seal_failure(api9->seal_profile(ctx, &p, nullptr),
                               NCR_BAD_ARGUMENT, false, "seal_profile bad size");
        }
        {
            auto p = valid_c1;
            p.reserved = 1u;
            check_seal_failure(api9->seal_profile(ctx, &p, nullptr),
                               NCR_BAD_ARGUMENT, false, "seal_profile nonzero reserved");
        }
        {
            auto p = valid_c1;
            p.capabilities = 0u;
            check_seal_failure(api9->seal_profile(ctx, &p, nullptr),
                               NCR_BAD_ARGUMENT, false, "seal_profile zero capabilities");
        }
        {
            auto p = valid_c1;
            p.capabilities = NCR_CAP_PLATFORM_EVENT_TRACING;
            check_seal_failure(api9->seal_profile(ctx, &p, &mock_provider),
                               NCR_BAD_ARGUMENT, false, "seal_profile tracing without lifetime");
        }
        {
            auto p = valid_c1;
            p.max_resources = 1u;
            check_seal_failure(api9->seal_profile(ctx, &p, nullptr),
                               NCR_BAD_ARGUMENT, false, "seal_profile C1 nonzero max_resources");
        }
        check_seal_failure(api9->seal_profile(ctx, &valid_c1, &mock_provider),
                           NCR_BAD_ARGUMENT, false, "seal_profile C1 non-null tracing provider");
        check_seal_failure(api9->seal_profile(ctx, &valid_c2, nullptr),
                           NCR_BAD_ARGUMENT, false, "seal_profile C2 null tracing provider");
        {
            auto bad_prov = mock_provider;
            bad_prov.version = 2u;
            check_seal_failure(api9->seal_profile(ctx, &valid_c2, &bad_prov),
                               NCR_VERSION_MISMATCH, false, "seal_profile C2 bad provider version");
        }
        {
            auto bad_prov = mock_provider;
            bad_prov.register_source = nullptr;
            check_seal_failure(api9->seal_profile(ctx, &valid_c2, &bad_prov),
                               NCR_BAD_ARGUMENT, false, "seal_profile C2 null register_source");
        }
        {
            auto bad_prov = mock_provider;
            bad_prov.quiescence_mode = NCR_TRACE_QUIESCENCE_EXTERNAL;
            bad_prov.poll_quiescent = nullptr;
            check_seal_failure(api9->seal_profile(ctx, &valid_c2, &bad_prov),
                               NCR_BAD_ARGUMENT, false, "seal_profile C2 external quiescence without poll");
        }
        check_seal_failure(api9->seal_profile(ctx, &unknown_cap, nullptr),
                           NCR_UNSUPPORTED, true, "seal_profile unknown capability bit");

        // Context remained OPEN and healthy -> seal_static succeeds cleanly!
        check(api6->seal_static(ctx, 479u) == NCR_OK,
              "seal_static failed after rolled-back seal_profile calls");
        NCR_Handle m_static = 0;
        check(api1->resolve(ctx, user_img, ncr_bytes("Nova.AotFin.Probe"),
                            ncr_bytes("AllocPlainBase"), ncr_bytes("i32(i32)"), &m_static) == NCR_OK,
              "resolve AllocPlainBase after R9 rollback failed");
        std::int32_t in = 123;
        std::int32_t out = 0;
        check(api1->invoke_i32(ctx, m_static, &in, 1, &out) == NCR_OK && out == 123,
              "seal_static invoke after R9 rollback mismatch");

        // Post-seal_static -> seal_profile MUST fail with NCR_WRONG_STATE (for C1, C2, AND unknown cap).
        check_seal_failure(api9->seal_profile(ctx, &valid_c1, nullptr),
                           NCR_WRONG_STATE, true, "post-seal_static seal_profile C1");
        check_seal_failure(api9->seal_profile(ctx, &valid_c2, &mock_provider),
                           NCR_WRONG_STATE, true, "post-seal_static seal_profile C2");
        check_seal_failure(api9->seal_profile(ctx, &unknown_cap, nullptr),
                           NCR_WRONG_STATE, true, "post-seal_static seal_profile unknown cap");

        // Pinned static AOT method remains 100% healthy after refused seal_profile attempts.
        in = 321;
        out = 0;
        check(api1->invoke_i32(ctx, m_static, &in, 1, &out) == NCR_OK && out == 321,
              "pinned static method broken after post-seal_static seal_profile refusals");
        check(api1->base.close(ctx) == NCR_OK, "close R9/R6 ctx failed");
    }

    // 5c. Ordinary seal -> seal_profile also returns NCR_WRONG_STATE cleanly.
    {
        NCR_Handle ctx = 0;
        check(api1->base.create(&ctx) == NCR_OK && ctx != 0, "create ordinary seal ctx failed");
        NCR_Handle user_img = 0;
        check(api1->load(ctx, {final_fx.pe.data(), static_cast<U32>(final_fx.pe.size())}, &user_img) == NCR_OK,
              "load Final.dll in ordinary ctx failed");
        check(api1->seal(ctx) == NCR_OK, "ordinary seal failed");
        check_seal_failure(api9->seal_profile(ctx, &valid_c1, nullptr),
                           NCR_WRONG_STATE, true, "post-ordinary-seal seal_profile C1");
        check_seal_failure(api9->seal_profile(ctx, &unknown_cap, nullptr),
                           NCR_WRONG_STATE, true, "post-ordinary-seal seal_profile unknown cap");
        check(api1->base.close(ctx) == NCR_OK, "close ordinary ctx failed");
    }

    // 5d. Internal active & post-detach TracingRuntime / GcHandleNormal guards on compiled
    //     static/mixed programs across all 3 selection modes (All, Root, Callees).
    for (const auto mode : {aot::Selection::All, aot::Selection::Root, aot::Selection::Callees}) {
        types::InstantiationTable table(scope);
        const auto built = build_package(scope, table, final_fx.m_read_base_via_callee, 480u, mode);
        built.bind_entries();
        std::vector<Id> selected;
        for (const auto& sym : built.static_symbols) selected.push_back(sym.method);
        const auto pkg = built.mixed_for(selected);

        types::LayoutTable layouts(table);
        vm::StaticState statics;
        vm::ManagedHeap heap(table, layouts);
        runtime::ManagedServices services{table, layouts, heap};
        const auto prog = runtime::compile_mixed(table, built.plan.entry, statics, selected, pkg, true);
        check(prog.has_compiled(), "expected has_compiled() for tracing boundary probe");

        StubTracingRuntime stub_tracing;
        const std::int32_t arg = 41;

        // Active TracingRuntime alone (services.finalizers == nullptr) -> Error::Unsupported at 0 steps.
        services.tracing = &stub_tracing;
        {
            interp::Execution exec{10000};
            runtime::CallStatus status{};
            expect_failure(Error::Unsupported, [&] {
                (void)runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
            }, "mixed program invoked with active TracingRuntime alone");
            check(exec.executed == 0 && status.compiled_entries == 0 &&
                  status.interpreted_entries == 0, "tracing-only mixed call executed steps");
        }

        // Active FinalizerExecutor + TracingRuntime together -> Error::Unsupported at 0 steps.
        {
            runtime::FinalizerExecutor fin_exec(services, statics, {490u + static_cast<U64>(mode), 8, 50000});
            interp::Execution exec{10000};
            runtime::CallStatus status{};
            expect_failure(Error::Unsupported, [&] {
                (void)runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
            }, "mixed program invoked with active FinalizerExecutor + TracingRuntime");
            check(exec.executed == 0 && status.compiled_entries == 0 &&
                  status.interpreted_entries == 0, "fin+tracing mixed call executed steps");
            fin_exec.close();
        }
        services.tracing = nullptr;
        check(services.finalizers == nullptr && services.tracing == nullptr,
              "expected both finalizers and tracing detached");

        // Post-detach GcHandleKind::Normal taint (same handle kind allocated by
        // TracingSession::listeners_lock_handle_) -> latched has_lifetime_state() -> 0 steps!
        const Id t_pb = table.bind_type_in(table.module_type(0), final_fx.t_plain_base);
        const auto obj = heap.allocate(t_pb);
        const auto h = heap.alloc_gc_handle(obj, vm::GcHandleKind::Normal);
        heap.free_gc_handle(h);
        check(heap.has_lifetime_state(), "expected GcHandleKind::Normal to latch has_lifetime_state()");
        {
            interp::Execution exec{10000};
            runtime::CallStatus status{};
            expect_failure(Error::Unsupported, [&] {
                (void)runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
            }, "post-detach GcHandleNormal-tainted mixed program");
            check(exec.executed == 0 && status.compiled_entries == 0 &&
                  status.interpreted_entries == 0, "GcHandleNormal-tainted mixed call executed steps");
        }
    }

    // 5e. Live R9 seal_profile (Phase C1 & Phase C2) -> R6 seal_static mutual exclusion,
    //     missing-CoreLib rollback, and clean request_close + advance retirement.
    auto retire_profiled = [&](NCR_Handle ctx, const char* label) {
        check(api7->request_close(ctx) == NCR_OK, label);
        NCR_AsyncProgress prog{};
        NCR_CloseReport report{};
        U32 needed = 0;
        for (int iter = 0; iter < 10000; ++iter) {
            const auto st = api7->advance(ctx, &prog, &report, sizeof(report), &needed);
            check(st == NCR_OK, label);
            if (prog.event == NCR_EVENT_CLOSED) {
                check(report.context == ctx && report.status == NCR_OK, label);
                return;
            }
            if (prog.event == NCR_EVENT_PENDING) {
                std::this_thread::yield();
            }
        }
        check(false, "profiled context did not reach NCR_EVENT_CLOSED");
    };

    // 5e-i. Missing CoreLib -> seal_profile returns NCR_UNSUPPORTED and leaves context OPEN
    //       so ordinary seal + close succeed cleanly.
    {
        NCR_Handle ctx = 0;
        check(api1->base.create(&ctx) == NCR_OK && ctx != 0, "create no-corelib R9 ctx failed");
        NCR_Handle user_img = 0;
        check(api1->load(ctx, {final_fx.pe.data(), static_cast<U32>(final_fx.pe.size())}, &user_img) == NCR_OK,
              "load Final.dll in no-corelib R9 ctx failed");
        check_seal_failure(api9->seal_profile(ctx, &valid_c1, nullptr),
                           NCR_UNSUPPORTED, true, "no-corelib seal_profile C1");
        check(api1->seal(ctx) == NCR_OK, "ordinary seal failed after no-corelib seal_profile rollback");
        check(api1->base.close(ctx) == NCR_OK, "close no-corelib ctx failed");
    }

    // 5e-ii. Live Phase C1 seal_profile -> seal_static returns NCR_WRONG_STATE while profiled
    //        domain stays healthy, executes finalizable AllocItem, and retires cleanly.
    {
        types::InstantiationTable table(scope);
        const auto built = build_package(scope, table, final_fx.m_alloc_plain_base,
                                         481u, aot::Selection::All);
        built.bind_entries();
        ScopedLinkedPackage link(&built.static_pkg);

        NCR_Handle ctx = 0;
        check(api1->base.create(&ctx) == NCR_OK && ctx != 0, "create C1 ctx failed");
        NCR_Handle user_img = 0;
        NCR_Handle fw_img = 0;
        check(api1->load(ctx, {final_fx.pe.data(), static_cast<U32>(final_fx.pe.size())}, &user_img) == NCR_OK,
              "load Final.dll in C1 ctx failed");
        check(api3->load_framework(ctx, {fx.core_bytes.data(), static_cast<U32>(fx.core_bytes.size())}, &fw_img) == NCR_OK,
              "load CoreLib in C1 ctx failed");
        check(api3->load_framework(ctx, {fx.rt_bytes.data(), static_cast<U32>(fx.rt_bytes.size())}, &fw_img) == NCR_OK,
              "load Runtime in C1 ctx failed");
        check(api3->load_framework(ctx, {fx.col_bytes.data(), static_cast<U32>(fx.col_bytes.size())}, &fw_img) == NCR_OK,
              "load Collections in C1 ctx failed");

        check(api9->seal_profile(ctx, &valid_c1, nullptr) == NCR_OK, "live C1 seal_profile failed");
        check_seal_failure(api6->seal_static(ctx, 481u),
                           NCR_WRONG_STATE, true, "post-C1-seal_profile seal_static");
        check_seal_failure(api1->seal(ctx),
                           NCR_WRONG_STATE, true, "post-C1-seal_profile ordinary seal");
        check_seal_failure(api9->seal_profile(ctx, &valid_c1, nullptr),
                           NCR_WRONG_STATE, true, "post-C1-seal_profile duplicate seal_profile");
        check(api1->base.close(ctx) == NCR_WRONG_STATE,
              "R0 close must return NCR_WRONG_STATE on C1 profiled context");

        // Finalizable AllocItem (strictly forbidden under R6 seal_static) succeeds under C1,
        // while PlatformEventTracing RentArrayPool stays refused under C1!
        NCR_Handle m_item = 0;
        check(api1->resolve(ctx, user_img, ncr_bytes("Nova.AotFin.Probe"),
                            ncr_bytes("AllocItem"), ncr_bytes("i32(i32)"), &m_item) == NCR_OK,
              "resolve AllocItem on C1 ctx failed");
        std::int32_t in = 77;
        std::int32_t out = 0;
        check(api1->invoke_i32(ctx, m_item, &in, 1, &out) == NCR_OK && out == 77,
              "C1 AllocItem execution mismatch");

        NCR_Handle m_pool = 0;
        check(api1->resolve(ctx, user_img, ncr_bytes("Nova.AotFin.FinalProbe"),
                            ncr_bytes("RentArrayPool"), ncr_bytes("i32(i32)"), &m_pool) == NCR_OK,
              "resolve RentArrayPool on C1 ctx failed");
        out = -1;
        check(api1->invoke_i32(ctx, m_pool, &in, 1, &out) == NCR_UNSUPPORTED && out == -1,
              "C1 must still refuse PlatformEventTracing RentArrayPool");

        NCR_Handle m_es_c1 = 0;
        check(api1->resolve(ctx, user_img, ncr_bytes("Nova.AotFin.FinalProbe"),
                            ncr_bytes("AllocEventSource"), ncr_bytes("i32(i32)"), &m_es_c1) == NCR_OK,
              "resolve AllocEventSource on C1 ctx failed");
        out = -1;
        check(api1->invoke_i32(ctx, m_es_c1, &in, 1, &out) == NCR_UNSUPPORTED && out == -1,
              "C1 must still refuse PlatformEventTracing EventSource");

        retire_profiled(ctx, "retire C1 ctx");
    }

    // 5e-iii. Live Phase C2 seal_profile -> seal_static returns NCR_WRONG_STATE while profiled
    //         domain executes AllocEventSource (strictly rejected by R6 seal_static & C1) and
    //         cleanly revokes & releases every native tracing handle on request_close + advance.
    {
        types::InstantiationTable table(scope);
        const auto built = build_package(scope, table, final_fx.m_alloc_plain_base,
                                         482u, aot::Selection::All);
        built.bind_entries();
        ScopedLinkedPackage link(&built.static_pkg);

        MockTracingState trace_state{};
        const NCR_TracingProvider live_provider = make_mock_tracing_provider(&trace_state);

        NCR_Handle ctx = 0;
        check(api1->base.create(&ctx) == NCR_OK && ctx != 0, "create C2 ctx failed");
        NCR_Handle user_img = 0;
        NCR_Handle fw_img = 0;
        check(api1->load(ctx, {final_fx.pe.data(), static_cast<U32>(final_fx.pe.size())}, &user_img) == NCR_OK,
              "load Final.dll in C2 ctx failed");
        check(api3->load_framework(ctx, {fx.core_bytes.data(), static_cast<U32>(fx.core_bytes.size())}, &fw_img) == NCR_OK,
              "load CoreLib in C2 ctx failed");
        check(api3->load_framework(ctx, {fx.rt_bytes.data(), static_cast<U32>(fx.rt_bytes.size())}, &fw_img) == NCR_OK,
              "load Runtime in C2 ctx failed");
        check(api3->load_framework(ctx, {fx.col_bytes.data(), static_cast<U32>(fx.col_bytes.size())}, &fw_img) == NCR_OK,
              "load Collections in C2 ctx failed");

        check(api9->seal_profile(ctx, &valid_c2, &live_provider) == NCR_OK, "live C2 seal_profile failed");
        check_seal_failure(api6->seal_static(ctx, 482u),
                           NCR_WRONG_STATE, true, "post-C2-seal_profile seal_static");
        check_seal_failure(api1->seal(ctx),
                           NCR_WRONG_STATE, true, "post-C2-seal_profile ordinary seal");
        check(api1->base.close(ctx) == NCR_WRONG_STATE,
              "R0 close must return NCR_WRONG_STATE on C2 profiled context");

        // AllocEventSource (strictly rejected by R6 seal_static & C1) runs cleanly under C2!
        NCR_Handle m_es = 0;
        check(api1->resolve(ctx, user_img, ncr_bytes("Nova.AotFin.FinalProbe"),
                            ncr_bytes("AllocEventSource"), ncr_bytes("i32(i32)"), &m_es) == NCR_OK,
              "resolve AllocEventSource on C2 ctx failed");
        std::int32_t in = 88;
        std::int32_t out = 0;
        const auto c2_st = api1->invoke_i32(ctx, m_es, &in, 1, &out);
        if (c2_st != NCR_OK || out != 88) {
            NCR_FailureInfo info{};
            U32 needed = 0;
            (void)api1->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed);
            U8 msg[256]{};
            U32 msg_len = 0;
            (void)api1->base.diagnostic(msg, sizeof(msg), &msg_len);
            std::fprintf(stderr, "C2 AllocEventSource failed: st=%d out=%d stage=%u tok=%08X il=%u diag=%s\n",
                         static_cast<int>(c2_st), out, info.stage, info.token, info.il_offset,
                         reinterpret_cast<const char*>(msg));
            std::exit(1);
        }
        check(trace_state.register_count == 2u, "expected C2 ETW + EventPipe EventSource registrations");

        retire_profiled(ctx, "retire C2 ctx");
        check(trace_state.revoke_count == 2u && trace_state.release_count == 2u,
              "expected both C2 tracing handles revoked and released on domain close");
    }

    std::puts("[5/5] Wave 8 R9 seal_profile / R6 seal_static mutual exclusion & tracing guards OK");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2 || argc == 3, "usage: kernel_finalizer_aot [KernelCases.dll] <framework-dir>");
        const std::filesystem::path fx_dir(argv[argc - 1]);
        const FrameworkPack fx(fx_dir);
        const PeFixture plain_fx(*fx.core, *fx.runtime, false);
        const PeFixture final_fx(*fx.core, *fx.runtime, true);

        test_static_aot_rejections(fx, plain_fx, final_fx);
        test_crafted_plan_and_compile_guards(fx, final_fx);
        test_ncb1_tamper_and_transplant(fx, plain_fx, final_fx);
        test_mixed_mode_and_public_abi(fx, plain_fx, final_fx);
        test_r9_profile_and_tracing_aot_boundary(fx, final_fx);

        std::puts("DESIGN-036 §7 + Wave 8 R6 B-1 static AOT, mixed-mode, NCB1, and R9 boundary suite OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "finalizer_aot_test uncaught Failure: %s (code=%d token=%08X IL=%u)\n",
                     failure.reason, static_cast<int>(failure.code), failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "finalizer_aot_test uncaught exception: %s\n", error.what());
    }
    return 1;
}
