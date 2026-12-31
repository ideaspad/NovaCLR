// Wave 10 Scope 2A regression suite for first-class 0x1b managed function pointers:
// 1. il::transfer rules (address_of, Ldftn, Ldvirtftn, NewDelegate, typed 0x1b Calli,
//    equality Ceq/Beq/BneUn, truth Brfalse/Brtrue, LdelemI/StelemI/LdindI/StindI, cpblk/initblk refusal).
// 2. DispatchPlan closed 0x1b function_targets / invoked_functions / supports_functions.
// 3. With CalliCases.dll + framework dir: LayoutTable 0x1b storage (Win64 8B + Wasm32 4B,
//    fields, arrays, finalizer_method == 0), CallProgram::compile + invoke_calls multi-target
//    CallIndirect, null 0 -> NullReferenceException, forged MethodId -> Error::BadImage,
//    static 0x1b field round-trip, finalizer target refusal, and aot::describe_mixed NCP1
//    trailer + tamper checks + non-fnptr digest stability.
#include "aot/mixed_manifest.h"
#include "base/kernel.h"
#include "bcl/net10/array_assignment.h"
#include "bcl/net10/bit_cast.h"
#include "bcl/net10/inline_element.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/service_catalog.h"
#include "bcl/net10/type_queries.h"
#include "bcl/net10/zero_window.h"
#include "gc/precise_heap.h"
#include "il/decode.h"
#include "il/transfer.h"
#include "il/verify.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "metadata/cli_image.h"
#include "prepare/call_plan.h"
#include "prepare/dispatch_plan.h"
#include "prepare/managed_calli.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "types/managed_layout.h"
#include "vm/block_ops.h"
#include "vm/call_stack.h"
#include "vm/managed_heap.h"
#include "vm/managed_move.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using U32 = std::uint32_t;
using il::Code;
using il::Decoded;
using il::ManagedInput;
using il::transfer;
using ir::Kind;
using ir::ManagedBinding;
using ir::ManagedOp;
using ir::ManagedSite;
using ir::Op;
using ir::ValueType;

void check(bool condition, const char* what) {
    if (!condition) {
        std::fprintf(stderr, "fnptr_aot_test FAILED: %s\n", what);
        std::exit(1);
    }
}

template<class Action>
void expect_error(const char* label, Error expected, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        std::fprintf(stderr, "fnptr_aot_test FAILED (%s): expected error %d, got %d (%s)\n",
                     label, static_cast<int>(expected), static_cast<int>(failure.code),
                     failure.reason);
        std::exit(1);
    }
    std::fprintf(stderr, "fnptr_aot_test FAILED (%s): expected error %d, succeeded\n",
                 label, static_cast<int>(expected));
    std::exit(1);
}

void test_transfer_fnptr() {
    constexpr U32 kSigA = 901;
    constexpr U32 kSigB = 902;
    constexpr U32 kArrA = 910;
    constexpr U32 kObj = 50;
    constexpr U32 kDel = 60;
    constexpr U32 kI32 = 8;
    constexpr U32 kNative = 24;

    const ValueType fn_a{Kind::Function, kSigA};
    const ValueType fn_b{Kind::Function, kSigB};
    const ValueType fn_del_only{Kind::Function, 0};
    const ValueType arr_a{Kind::Ref, kArrA};
    const ValueType byref_a{Kind::ByRef, kSigA};
    const ValueType ro_byref_a{Kind::ByRef, kSigA, true};
    const ValueType i32{Kind::I32, kI32};
    const ValueType native{Kind::NativeInt, kNative};
    const ValueType obj{Kind::Ref, kObj};
    const ValueType del{Kind::Ref, kDel};

    struct Context {
        U32 arr_a;
        U32 sig_a;
        U32 i32;
        U32 native;
    } ctx{kArrA, kSigA, kI32, kNative};

    ManagedInput input;
    input.arguments = {i32, fn_a};
    input.locals = {fn_a, fn_del_only};
    input.result = i32;
    input.primitive = [](void* raw, std::uint8_t elem) -> U32 {
        const auto& c = *static_cast<const Context*>(raw);
        if (elem == 0x08) return c.i32;
        if (elem == 0x18) return c.native;
        return 0;
    };
    input.describe = [](void* raw, U32 id) -> ValueType {
        const auto& c = *static_cast<const Context*>(raw);
        if (id == c.sig_a) return {Kind::Function, c.sig_a};
        if (id == c.i32) return {Kind::I32, c.i32};
        if (id == c.native) return {Kind::NativeInt, c.native};
        return {};
    };
    input.element = [](void* raw, U32 id) -> ValueType {
        const auto& c = *static_cast<const Context*>(raw);
        return id == c.arr_a ? ValueType{Kind::Function, c.sig_a} : ValueType{};
    };
    input.compatible = [](void*, ValueType actual, ValueType expected) -> bool {
        if (actual.kind != expected.kind) return false;
        if (actual.kind == Kind::Function) return actual.type != 0 && actual.type == expected.type;
        return actual.type == expected.type;
    };

    const auto ins = [](Code code, U32 operand = 0, U32 il = 0) -> Decoded {
        Decoded out{};
        out.code = code;
        out.il_offset = il;
        out.operand = operand;
        out.next_offset = il + 1;
        return out;
    };

    // 1. Ldloca / Ldarga on closed 0x1b Function succeeds; delegate-only {Function, 0} fails.
    {
        const auto t = transfer(input, ins(Code::Ldloca, 0, 0), {}, nullptr, &ctx);
        check(t.managed == ManagedOp::Address && t.output == byref_a, "ldloca on 0x1b local");
        expect_error("ldloca on delegate-only function", Error::BadImage, [&] {
            (void)transfer(input, ins(Code::Ldloca, 1, 4), {}, nullptr, &ctx);
        });
    }

    // 2. Ldftn / Ldvirtftn / NewDelegate.
    {
        ManagedBinding ldftn{};
        ldftn.symbol = 42;
        ldftn.value = fn_a;
        const auto t = transfer(input, ins(Code::Ldftn, 0x06000001u, 8), {}, &ldftn, &ctx);
        check(t.managed == ManagedOp::LoadFunction && t.output == fn_a, "first-class ldftn");

        ManagedBinding ldftn_del{};
        ldftn_del.symbol = 43;
        ldftn_del.owner = obj;
        ldftn_del.value = fn_del_only;
        const auto t_del = transfer(input, ins(Code::Ldftn, 0x06000002u, 12), {}, &ldftn_del, &ctx);
        check(t_del.managed == ManagedOp::LoadFunction && t_del.output == fn_del_only, "delegate-only ldftn");

        ManagedBinding ldvirt{};
        ldvirt.symbol = 44;
        ldvirt.owner = obj;
        const auto t_virt = transfer(input, ins(Code::Ldvirtftn, 0x06000003u, 16), {obj}, &ldvirt, &ctx);
        check(t_virt.managed == ManagedOp::LoadVirtualFunction &&
              t_virt.output == ValueType{Kind::Function, 44}, "ldvirtftn");

        ManagedBinding new_del{};
        new_del.symbol = 45;
        new_del.owner = del;
        new_del.delegate = true;
        new_del.constructor = true;
        const auto t_nd1 = transfer(input, ins(Code::Newobj, 0x06000004u, 20), {obj, fn_del_only}, &new_del, &ctx);
        const auto t_nd2 = transfer(input, ins(Code::Newobj, 0x06000004u, 24), {obj, fn_a}, &new_del, &ctx);
        check(t_nd1.managed == ManagedOp::NewDelegate && t_nd2.managed == ManagedOp::NewDelegate,
              "NewDelegate accepts both delegate-only and 0x1b function values");
    }

    // 3. Typed 0x1b Calli accepts exact signature and rejects mismatch / NativeInt / delegate-only / symbol!=0.
    {
        ManagedBinding calli{};
        calli.owner = fn_a;
        calli.value = i32;
        calli.parameters = {i32};
        const auto calli_ins = ins(Code::Calli, 0x11000001u, 28);
        const auto ok = transfer(input, calli_ins, {i32, fn_a}, &calli, &ctx);
        check(ok.managed == ManagedOp::CallIndirect && ok.pop == 2 && ok.output == i32, "typed 0x1b calli");
        expect_error("calli wrong 0x1b sig", Error::BadImage, [&] {
            (void)transfer(input, calli_ins, {i32, fn_b}, &calli, &ctx);
        });
        expect_error("calli native int", Error::BadImage, [&] {
            (void)transfer(input, calli_ins, {i32, native}, &calli, &ctx);
        });
        expect_error("calli delegate-only", Error::BadImage, [&] {
            (void)transfer(input, calli_ins, {i32, fn_del_only}, &calli, &ctx);
        });
        calli.symbol = 42;
        expect_error("typed calli nonzero symbol", Error::BadImage, [&] {
            (void)transfer(input, calli_ins, {i32, fn_a}, &calli, &ctx);
        });
    }

    // 4. Function equality & truth checks.
    {
        for (const auto op : {Code::Ceq, Code::Beq, Code::BneUn}) {
            const auto t = transfer(input, ins(op, 0, 32), {fn_a, fn_a}, nullptr, &ctx);
            check(t.pop == 2, "matching fnptr equality");
            expect_error("different 0x1b sig compare", Error::BadImage, [&] {
                (void)transfer(input, ins(op, 0, 36), {fn_a, fn_b}, nullptr, &ctx);
            });
            expect_error("fnptr vs native int compare", Error::BadImage, [&] {
                (void)transfer(input, ins(op, 0, 40), {fn_a, native}, nullptr, &ctx);
            });
            expect_error("delegate-only fnptr compare", Error::BadImage, [&] {
                (void)transfer(input, ins(op, 0, 44), {fn_del_only, fn_del_only}, nullptr, &ctx);
            });
        }
        for (const auto op : {Code::Clt, Code::Cgt, Code::Blt, Code::Bgt}) {
            expect_error("ordered fnptr compare", Error::BadImage, [&] {
                (void)transfer(input, ins(op, 0, 48), {fn_a, fn_a}, nullptr, &ctx);
            });
        }
        for (const auto op : {Code::Brfalse, Code::Brtrue}) {
            const auto t = transfer(input, ins(op, 0, 52), {fn_a}, nullptr, &ctx);
            check(t.pop == 1, "fnptr truth branch");
            expect_error("delegate-only truth branch", Error::BadImage, [&] {
                (void)transfer(input, ins(op, 0, 56), {fn_del_only}, nullptr, &ctx);
            });
        }
    }

    // 5. LdelemI / StelemI / LdindI / StindI preserve exact 0x1b signature and reject coercion.
    {
        const auto ldelem = transfer(input, ins(Code::LdelemI, 0, 60), {arr_a, i32}, nullptr, &ctx);
        check(ldelem.managed == ManagedOp::LoadElement && ldelem.output == fn_a && ldelem.storage == fn_a,
              "ldelem.i preserves 0x1b");
        const auto stelem = transfer(input, ins(Code::StelemI, 0, 64), {arr_a, i32, fn_a}, nullptr, &ctx);
        check(stelem.managed == ManagedOp::StoreElement && stelem.storage == fn_a, "stelem.i accepts 0x1b");
        expect_error("stelem.i rejects NativeInt into 0x1b[]", Error::BadImage, [&] {
            (void)transfer(input, ins(Code::StelemI, 0, 68), {arr_a, i32, native}, nullptr, &ctx);
        });
        expect_error("stelem.i rejects wrong 0x1b sig", Error::BadImage, [&] {
            (void)transfer(input, ins(Code::StelemI, 0, 72), {arr_a, i32, fn_b}, nullptr, &ctx);
        });
        const auto ldind = transfer(input, ins(Code::LdindI, 0, 76), {ro_byref_a}, nullptr, &ctx);
        check(ldind.managed == ManagedOp::LoadIndirect && ldind.output == fn_a, "ldind.i preserves 0x1b");
        const auto stind = transfer(input, ins(Code::StindI, 0, 80), {byref_a, fn_a}, nullptr, &ctx);
        check(stind.managed == ManagedOp::StoreIndirect && stind.storage == fn_a, "stind.i accepts 0x1b");
        expect_error("stind.i rejects readonly byref", Error::BadImage, [&] {
            (void)transfer(input, ins(Code::StindI, 0, 84), {ro_byref_a, fn_a}, nullptr, &ctx);
        });
        expect_error("stind.i rejects NativeInt into ByRef<0x1b>", Error::BadImage, [&] {
            (void)transfer(input, ins(Code::StindI, 0, 88), {byref_a, native}, nullptr, &ctx);
        });
    }

    // 6. Cpblk / Initblk directly on ByRef<0x1b> rejected.
    {
        expect_error("cpblk on ByRef<0x1b>", Error::Unsupported, [&] {
            (void)transfer(input, ins(Code::Cpblk, 0, 92), {byref_a, byref_a, i32}, nullptr, &ctx);
        });
        expect_error("initblk on ByRef<0x1b>", Error::Unsupported, [&] {
            (void)transfer(input, ins(Code::Initblk, 0, 96), {byref_a, i32, i32}, nullptr, &ctx);
        });
    }

    // 7. DEFECT-4: Box / Unbox / UnboxAny / IsInstance / CastClass / MkRefAny / RefAnyVal reject 0x1b.
    {
        ManagedBinding box_fn{};
        box_fn.symbol = kSigA;
        box_fn.value = fn_a;
        expect_error("box 0x1b rejected", Error::BadImage, [&] {
            (void)transfer(input, ins(Code::Box, 0x1b000001u, 100), {fn_a}, &box_fn, &ctx);
        });
        expect_error("unbox 0x1b rejected", Error::BadImage, [&] {
            (void)transfer(input, ins(Code::Unbox, 0x1b000001u, 104), {obj}, &box_fn, &ctx);
        });
        expect_error("unbox.any 0x1b rejected", Error::BadImage, [&] {
            (void)transfer(input, ins(Code::UnboxAny, 0x1b000001u, 108), {obj}, &box_fn, &ctx);
        });
        expect_error("isinst 0x1b rejected", Error::BadImage, [&] {
            (void)transfer(input, ins(Code::Isinst, 0x1b000001u, 112), {obj}, &box_fn, &ctx);
        });
        expect_error("castclass 0x1b rejected", Error::BadImage, [&] {
            (void)transfer(input, ins(Code::Castclass, 0x1b000001u, 116), {obj}, &box_fn, &ctx);
        });

        static constexpr U32 kTypedRef = 22;
        ManagedInput tr_input = input;
        tr_input.primitive = [](void* raw, std::uint8_t elem) -> U32 {
            if (elem == 0x16) return kTypedRef;
            const auto& c = *static_cast<const Context*>(raw);
            if (elem == 0x08) return c.i32;
            if (elem == 0x18) return c.native;
            return 0;
        };
        ManagedBinding mkref{};
        mkref.symbol = kSigA;
        mkref.owner = byref_a;
        mkref.value = {Kind::TypedRef, kTypedRef};
        expect_error("mkrefany 0x1b rejected", Error::BadImage, [&] {
            (void)transfer(tr_input, ins(Code::Mkrefany, 0x1b000001u, 120), {byref_a}, &mkref, &ctx);
        });
        ManagedBinding refval{};
        refval.symbol = kSigA;
        refval.owner = {Kind::TypedRef, kTypedRef};
        refval.value = byref_a;
        expect_error("refanyval 0x1b rejected", Error::BadImage, [&] {
            (void)transfer(tr_input, ins(Code::Refanyval, 0x1b000001u, 124), {{Kind::TypedRef, kTypedRef}}, &refval, &ctx);
        });
    }

    // 8. DEFECT-5: CallIndirect rejects RuntimeArgumentHandle, ArgIterator, and TypedRef parameters.
    {
        constexpr U32 kArgHandle = 77;
        constexpr U32 kArgIter = 78;
        ManagedInput frame_input = input;
        frame_input.argument_handle_type = kArgHandle;
        frame_input.argument_iterator_type = kArgIter;
        const ValueType handle_val{Kind::Value, kArgHandle};
        const ValueType iter_val{Kind::Value, kArgIter};
        const ValueType typed_ref{Kind::TypedRef, 22};

        ManagedBinding calli_handle{};
        calli_handle.owner = fn_a;
        calli_handle.value = i32;
        calli_handle.parameters = {handle_val};
        expect_error("calli RuntimeArgumentHandle rejected", Error::Unsupported, [&] {
            (void)transfer(frame_input, ins(Code::Calli, 0x11000002u, 128), {handle_val, fn_a}, &calli_handle, &ctx);
        });

        ManagedBinding calli_iter{};
        calli_iter.owner = fn_a;
        calli_iter.value = i32;
        calli_iter.parameters = {iter_val};
        expect_error("calli ArgIterator rejected", Error::Unsupported, [&] {
            (void)transfer(frame_input, ins(Code::Calli, 0x11000003u, 132), {iter_val, fn_a}, &calli_iter, &ctx);
        });

        ManagedBinding calli_tr{};
        calli_tr.owner = fn_a;
        calli_tr.value = i32;
        calli_tr.parameters = {typed_ref};
        expect_error("calli TypedRef rejected", Error::Unsupported, [&] {
            (void)transfer(frame_input, ins(Code::Calli, 0x11000004u, 136), {typed_ref, fn_a}, &calli_tr, &ctx);
        });
    }
}

void test_layout_block_move_fnptr() {
    using types::LayoutRule;
    using types::LayoutTarget;
    using types::ManagedLayout;
    using types::StorageKind;

    // DEFECT-1: ManagedLayout tracks function_offsets() and forbids explicit overlap / aliasing / misalignment.
    for (const auto target : {LayoutTarget{8, 8}, LayoutTarget{4, 8}}) {
        const auto ptr = target.pointer_bytes;
        const auto fn_leaf = ManagedLayout::function_pointer(target);
        const auto raw_word = ManagedLayout::primitive(target, StorageKind::NativeInt);
        const auto i32_leaf = ManagedLayout::primitive(target, StorageKind::Int32);
        const auto byte_leaf = ManagedLayout::primitive(target, StorageKind::Byte);
        check(fn_leaf.kind() == StorageKind::NativeInt && fn_leaf.size_bytes() == ptr &&
              fn_leaf.reference_offsets().empty() && fn_leaf.contains_functions() &&
              fn_leaf.function_offsets() == std::vector<U32>({0u}),
              "function_pointer leaf tracks function_offsets");

        const auto fn_holder = ManagedLayout::aggregate(target, {&fn_leaf});
        check(fn_holder.contains_functions() && fn_holder.function_offsets() == std::vector<U32>({0u}),
              "Sequential struct propagates function_offsets");

        // Explicit union overlapping raw word and function pointer -> BadImage.
        expect_error("explicit union raw+fnptr rejected", Error::BadImage, [&] {
            (void)ManagedLayout::explicit_value(target, {&raw_word, &fn_leaf}, {0u, 0u}, 0u, 0u);
        });
        // Explicit union aliasing two function pointers -> Unsupported.
        expect_error("explicit union fnptr+fnptr rejected", Error::Unsupported, [&] {
            (void)ManagedLayout::explicit_value(target, {&fn_leaf, &fn_leaf}, {0u, 0u}, 0u, 0u);
        });
        // Partial overlap at sub-word offset -> BadImage.
        expect_error("explicit union partial byte overlap rejected", Error::BadImage, [&] {
            (void)ManagedLayout::explicit_value(target, {&fn_leaf, &byte_leaf}, {0u, 1u}, 0u, 0u);
        });
        // Misaligned explicit function pointer -> BadImage.
        expect_error("misaligned explicit fnptr rejected", Error::BadImage, [&] {
            (void)ManagedLayout::explicit_value(target, {&fn_leaf}, {1u}, 0u, 0u);
        });
        // Misaligned sequential pack=1 struct with byte + fnptr -> Unsupported.
        expect_error("pack=1 misaligned sequential fnptr rejected", Error::Unsupported, [&] {
            (void)ManagedLayout::aggregate(target, {&byte_leaf, &fn_leaf}, LayoutRule::Sequential, 1u);
        });
        // #981: Sequential pack=1 struct with fnptr + byte forces pointer alignment so arrays/InlineArray stay aligned.
        const auto pack1_fn = ManagedLayout::aggregate(target, {&fn_leaf, &byte_leaf}, LayoutRule::Sequential, 1u);
        check(pack1_fn.alignment_bytes() == ptr && pack1_fn.size_bytes() == 2u * ptr &&
              pack1_fn.function_offsets() == std::vector<U32>({0u}),
              "pack=1 sequential fnptr+byte forces pointer alignment");
        const auto pack1_inl = ManagedLayout::inline_array(pack1_fn, 3u);
        check(pack1_inl.function_offsets() == std::vector<U32>({0u, 2u * ptr, 4u * ptr}),
              "pack=1 sequential fnptr inline_array keeps all slots pointer-aligned");
        // Non-overlapping explicit struct is accepted and tracks function_offsets.
        const auto ok_explicit = ManagedLayout::explicit_value(target, {&fn_leaf, &i32_leaf}, {0u, ptr}, 0u, 0u);
        check(ok_explicit.contains_functions() && ok_explicit.function_offsets() == std::vector<U32>({0u}),
              "non-overlapping explicit fnptr struct accepted");
        // Inline array propagates function_offsets.
        const auto inl = ManagedLayout::inline_array(fn_holder, 3u);
        check(inl.function_offsets() == std::vector<U32>({0u, ptr, 2u * ptr}),
              "inline_array propagates function_offsets");
        if (ptr == 8u) {
            expect_error("fixed_vector rejects fnptr field", Error::Unsupported, [&] {
                (void)ManagedLayout::fixed_vector(target, {&fn_leaf}, 8u);
            });
        }
    }

    // DEFECT-3: Host-width PreciseHeap + ManagedAddress + block_ops + managed_move enforce function_offsets.
    constexpr U32 word = static_cast<U32>(sizeof(std::uintptr_t));
    const LayoutTarget host{word, 8u};
    const auto fn_leaf = ManagedLayout::function_pointer(host);
    const auto fn_holder = ManagedLayout::aggregate(host, {&fn_leaf});
    const auto raw_word = ManagedLayout::primitive(host, StorageKind::NativeInt);
    const auto byte_leaf = ManagedLayout::primitive(host, StorageKind::Byte);

    gc::PreciseHeap heap(1u << 20, 1024);
    vm::CallStack stack(16, 1024);
    vm::ManagedValues values(stack, heap);
    stack.enter({1, 0x06000001u, 8u, 0u}, nullptr, 0);
    values.push();

    values.set_value(0, fn_holder);
    values.set_value(1, fn_holder);
    values.set_bits(2, 0x1234u);
    const auto fn_addr0 = values.local(0, fn_holder);
    const auto fn_addr1 = values.local(1, fn_holder);
    const auto raw_addr = values.local(2, raw_word);
    check(fn_addr0.contains_function() && !fn_addr0.contains_reference(), "local fn_holder contains_function");
    check(!raw_addr.contains_function(), "local raw_word does not contain function");

    expect_error("cpblk fn_holder -> raw rejected", Error::Unsupported, [&] {
        vm::copy_block(raw_addr, fn_addr0, word, 0);
    });
    expect_error("cpblk raw -> fn_holder rejected", Error::Unsupported, [&] {
        vm::copy_block(fn_addr0, raw_addr, word, 0);
    });
    expect_error("initblk 0x41 on fn_holder rejected", Error::Unsupported, [&] {
        vm::init_block(fn_addr0, 0x41, word, 0);
    });
    expect_error("initblk 0x00 on fn_holder rejected", Error::Unsupported, [&] {
        vm::init_block(fn_addr0, 0x00, word, 0);
    });
    expect_error("cpobj raw layout on fn_holder rejected", Error::Unsupported, [&] {
        vm::copy_object(fn_addr0, raw_addr, raw_word);
    });
    expect_error("cpobj fn_holder layout on raw rejected", Error::Unsupported, [&] {
        vm::copy_object(raw_addr, fn_addr0, fn_holder);
    });
    vm::copy_object(fn_addr1, fn_addr0, fn_holder); // Same-layout cpobj succeeds.

    // DEFECT-W11-4: stage_byte_window rejects fnptr layout, AND byte-staged materialize_zero_window
    // unconditionally rejects views containing any function pointer (even complete slots).
    expect_error("stage_byte_window rejects FnHolder layout", Error::Unsupported, [&] {
        (void)fn_addr0.stage_byte_window(fn_holder);
    });
    expect_error("DEFECT-W11-4 materialize_zero_window byte-clear rejects complete fnptr slot",
                 Error::Unsupported, [&] {
        const auto staged = fn_addr0.stage_byte_window(byte_leaf);
        (void)staged.materialize_zero_window(word);
    });

    // #981: Pack=1 sequential fnptr+byte array elements 0 and 1 are both pointer-aligned fnptr slots.
    {
        const auto pack1_fn = ManagedLayout::aggregate(host, {&fn_leaf, &byte_leaf}, LayoutRule::Sequential, 1u);
        const gc::HeapType pack1_arr_t{gc::HeapShape::Array, pack1_fn, false, 599u};
        const auto pack1_arr = heap.allocate(pack1_arr_t, 2);
        const auto pfx = gc::PreciseHeap::array_prefix(pack1_fn);
        check(heap.function_slot(pack1_arr, pfx) &&
              heap.function_slot(pack1_arr, pfx + pack1_fn.size_bytes()),
              "#981 Pack=1 fnptr+byte array elements 0 and 1 are both valid function slots");
    }

    const gc::HeapType fn_arr_a{gc::HeapShape::Array, fn_leaf, false, 501u};
    const gc::HeapType fn_arr_b{gc::HeapShape::Array, fn_leaf, false, 502u};
    const gc::HeapType byte_arr{gc::HeapShape::Array, byte_leaf, false, 503u};
    const auto arr_a1 = heap.allocate(fn_arr_a, 2);
    const auto arr_a2 = heap.allocate(fn_arr_a, 2);
    const auto arr_b = heap.allocate(fn_arr_b, 2);
    const auto arr_bytes = heap.allocate(byte_arr, 2 * word);
    values.set_reference(3, arr_a1);
    values.set_reference(4, arr_a2);
    values.set_reference(5, arr_b);
    values.set_reference(6, arr_bytes);
    const auto view_a1 = values.view(vm::ManagedAccess::elements(heap, arr_a1, 0, 2));
    const auto view_a2 = values.view(vm::ManagedAccess::elements(heap, arr_a2, 0, 2));
    const auto view_b = values.view(vm::ManagedAccess::elements(heap, arr_b, 0, 2));
    const auto view_bytes = values.view(vm::ManagedAccess::elements(heap, arr_bytes, 0, 2 * word));
    check(view_a1.contains_function() && !view_bytes.contains_function(), "heap array contains_function");

    // Same-type element-aligned Array.Copy of delegate*[] works.
    view_a1.slice(0, word).store_bits(77u);
    vm::buffer_move(view_a2, view_a1, 2 * word, false);
    check(view_a2.slice(0, word).load_bits() == 77u, "same-type fnptr Array.Copy preserved");

    // Cross-signature / raw-byte / stack-to-byte buffer_move all rejected.
    expect_error("buffer_move fnptr[] -> byte[] rejected", Error::Unsupported, [&] {
        vm::buffer_move(view_bytes, view_a1, word, false);
    });
    expect_error("buffer_move byte[] -> fnptr[] rejected", Error::Unsupported, [&] {
        vm::buffer_move(view_a1, view_bytes, word, false);
    });
    expect_error("buffer_move fnptrA[] -> fnptrB[] rejected", Error::Unsupported, [&] {
        vm::buffer_move(view_b, view_a1, word, false);
    });
    expect_error("buffer_move local fn_holder -> byte[] rejected", Error::Unsupported, [&] {
        vm::buffer_move(view_bytes, fn_addr0, word, false);
    });
    // Partial buffer_clear on a fnptr slot rejected; complete clear zeros it cleanly.
    expect_error("partial buffer_clear on fnptr[] rejected", Error::Unsupported, [&] {
        vm::buffer_clear(view_a2, word / 2);
    });
    vm::buffer_clear(view_a2, word);
    check(view_a2.slice(0, word).load_bits() == 0u, "complete buffer_clear zeros fnptr slot");

    // REG-W10C-1: Barrier buffer_move (with_barrier == true) for delegate*[], FnHolder[], and
    // Mixed { object Obj; delegate*<int,int> Fn; }[] (same-type, large, overlapping fwd/bwd, GC).
    {
        const auto ref_leaf = ManagedLayout::primitive(host, StorageKind::Reference);
        const auto i32_box_layout = ManagedLayout::primitive(host, StorageKind::Int32);
        const auto mixed_layout = ManagedLayout::aggregate(host, {&ref_leaf, &fn_leaf});
        const auto fake_layout = ManagedLayout::aggregate(host, {&ref_leaf, &raw_word});
        check(mixed_layout.reference_offsets() == std::vector<U32>({0u}) &&
              mixed_layout.function_offsets() == std::vector<U32>({word}),
              "Mixed layout tracks both reference_offsets and function_offsets");

        // Same-type delegate*[] barrier move (len=1 and len=100, overlapping fwd & bwd).
        const auto fn_big1 = heap.allocate(fn_arr_a, 100);
        const auto fn_big2 = heap.allocate(fn_arr_a, 100);
        values.set_reference(3, fn_big1);
        values.set_reference(4, fn_big2);
        const auto vbig1 = values.view(vm::ManagedAccess::elements(heap, fn_big1, 0, 100));
        const auto vbig2 = values.view(vm::ManagedAccess::elements(heap, fn_big2, 0, 100));
        for (U32 i = 0; i < 100; ++i) {
            vbig1.slice(i * word, word).store_bits(500u + i);
        }
        vm::buffer_move(vbig2, vbig1, word, true); // len=1
        check(vbig2.slice(0, word).load_bits() == 500u, "barrier move len=1 delegate*[]");
        vm::buffer_move(vbig2, vbig1, 100u * word, true); // len=100
        check(vbig2.slice(0, word).load_bits() == 500u &&
              vbig2.slice(99u * word, word).load_bits() == 599u,
              "barrier move len=100 delegate*[]");
        // Overlapping forward (src=0 -> dst=5, count=20)
        vm::buffer_move(vbig1.slice(5u * word, 20u * word),
                        vbig1.slice(0u, 20u * word), 20u * word, true);
        check(vbig1.slice(5u * word, word).load_bits() == 500u &&
              vbig1.slice(10u * word, word).load_bits() == 505u &&
              vbig1.slice(24u * word, word).load_bits() == 519u,
              "barrier move overlapping forward delegate*[]");
        // Overlapping backward (src=5 -> dst=0, count=20)
        vm::buffer_move(vbig1.slice(0u, 20u * word),
                        vbig1.slice(5u * word, 20u * word), 20u * word, true);
        check(vbig1.slice(0u, word).load_bits() == 500u &&
              vbig1.slice(19u * word, word).load_bits() == 519u,
              "barrier move overlapping backward delegate*[]");

        // Negative barrier moves: cross-sig delegate*[], raw bytes, Mixed <-> Fake, misaligned.
        expect_error("barrier move fnptrA[] -> fnptrB[] rejected", Error::Unsupported, [&] {
            vm::buffer_move(view_b, vbig1.slice(0, 2 * word), 2 * word, true);
        });
        expect_error("barrier move fnptr[] -> byte[] rejected", Error::Unsupported, [&] {
            vm::buffer_move(view_bytes, vbig1.slice(0, word), word, true);
        });
        expect_error("barrier move byte[] -> fnptr[] rejected", Error::Unsupported, [&] {
            vm::buffer_move(vbig1.slice(0, word), view_bytes, word, true);
        });

        // Mixed { object Obj; delegate*<int,int> Fn; }[] barrier move + overlap + GC survival.
        const gc::HeapType box_i32{gc::HeapShape::Box, i32_box_layout, false, 600u};
        const gc::HeapType mixed_arr_t{gc::HeapShape::Array, mixed_layout, false, 601u};
        const gc::HeapType fake_arr_t{gc::HeapShape::Array, fake_layout, false, 602u};
        const auto m1 = heap.allocate(mixed_arr_t, 6);
        const auto m2 = heap.allocate(mixed_arr_t, 6);
        const auto fake_arr = heap.allocate(fake_arr_t, 6);
        values.set_reference(3, m1);
        values.set_reference(4, m2);
        values.set_reference(5, fake_arr);
        const auto vm1 = values.view(vm::ManagedAccess::elements(heap, m1, 0, 6));
        const auto vm2 = values.view(vm::ManagedAccess::elements(heap, m2, 0, 6));
        const auto vfake = values.view(vm::ManagedAccess::elements(heap, fake_arr, 0, 6));
        const U32 stride = 2u * word;
        gc::ObjectRef objs[4]{};
        for (U32 i = 0; i < 4; ++i) {
            objs[i] = heap.allocate(box_i32);
            vm::ManagedAccess::payload(heap, objs[i]).store_bits(10u + i);
            vm1.slice(i * stride, word).store_reference(objs[i]);
            vm1.slice(i * stride + word, word).store_bits(700u + i);
        }
        // Reject Mixed <-> Fake (same reference map {0}, different fnptr/raw_word slot!).
        expect_error("barrier move Mixed[] -> Fake[] rejected", Error::Unsupported, [&] {
            vm::buffer_move(vfake, vm1, stride, true);
        });
        expect_error("barrier move Fake[] -> Mixed[] rejected", Error::Unsupported, [&] {
            vm::buffer_move(vm1, vfake, stride, true);
        });
        // Reject phase-mismatched or sub-word misaligned slice on Mixed[].
        expect_error("barrier move phase-mismatched Mixed[] rejected", Error::Unsupported, [&] {
            vm::buffer_move(vm2.slice(0, stride), vm1.slice(word, stride), stride, true);
        });
        expect_error("barrier move sub-word misaligned Mixed[] rejected", Error::Unsupported, [&] {
            vm::buffer_move(vm2.slice(word / 2, word), vm1.slice(word / 2, word), word, true);
        });
        // Disjoint copy m1 -> m2, then overlapping forward (0->2, 4) & backward (2->0, 4).
        vm::buffer_move(vm2, vm1, 6u * stride, true);
        vm::buffer_move(vm1.slice(2u * stride, 4u * stride),
                        vm1.slice(0u, 4u * stride), 4u * stride, true);
        check(vm1.slice(4u * stride, word).load_reference() == objs[2] &&
              vm1.slice(4u * stride + word, word).load_bits() == 702u,
              "barrier move overlapping forward Mixed[]");
        vm::buffer_move(vm1.slice(0u, 4u * stride),
                        vm1.slice(2u * stride, 4u * stride), 4u * stride, true);
        check(vm1.slice(0u, word).load_reference() == objs[0] &&
              vm1.slice(2u * stride, word).load_reference() == objs[2] &&
              vm1.slice(2u * stride + word, word).load_bits() == 702u,
              "barrier move overlapping backward Mixed[]");
        // Drop m1 root and collect GC: objects copied into m2 must stay alive & intact.
        values.clear(3);
        std::vector<gc::ObjectRef> roots;
        values.visit_roots([&](std::uintptr_t addr, std::uint64_t gen) {
            roots.push_back({addr, gen});
        });
        (void)heap.collect(roots.data(), roots.size());
        for (U32 i = 0; i < 4; ++i) {
            const auto copied = vm2.slice(i * stride, word).load_reference();
            check(copied == objs[i] && heap.alive(copied) &&
                  vm::ManagedAccess::payload(heap, copied).load_bits() == 10u + i &&
                  vm2.slice(i * stride + word, word).load_bits() == 700u + i,
                  "Mixed[] barrier move preserves live GC refs and fnptr across collection");
        }
    }
}

void test_verify_zero_fnptr() {
    static constexpr U32 kSig = 901;
    static constexpr U32 kI32 = 8;
    static constexpr U32 kNative = 24;
    const ValueType fn_t{Kind::Function, kSig};
    const ValueType i32_t{Kind::I32, kI32};

    auto make_managed = [&](std::vector<ValueType> args, std::vector<ValueType> locs, ValueType res) {
        ManagedInput m;
        m.arguments = std::move(args);
        m.locals = std::move(locs);
        m.result = res;
        m.primitive = [](void*, std::uint8_t elem) -> U32 {
            if (elem == 0x08) return kI32;
            if (elem == 0x18) return kNative;
            return 0;
        };
        m.compatible = [](void*, ValueType actual, ValueType expected) -> bool {
            if (actual.kind != expected.kind) return false;
            if (actual.kind == Kind::Function) return actual.type != 0 && actual.type == expected.type;
            return actual.type == expected.type;
        };
        m.bind = [](void*, ManagedOp op, U32, U32) -> ManagedBinding {
            ManagedBinding b{};
            if (op == ManagedOp::Call) {
                b.symbol = 55;
                b.value = {Kind::I32, kI32};
                b.parameters = {{Kind::I32, kI32}, {Kind::Function, kSig}};
            }
            return b;
        };
        return m;
    };

    // DEFECT-7: Apply(x, null) -> ldarg.0; ldc.i4.0; conv.u; call 0x06000001; ret.
    {
        const std::uint8_t il[] = {0x02, 0x16, 0xe0, 0x28, 0x01, 0x00, 0x00, 0x06, 0x2a};
        auto m = make_managed({i32_t}, {}, i32_t);
        il::VerifyInput in{{il, sizeof(il)}, 1, 0, 4, true, true, nullptr, nullptr, &m};
        const auto checked = il::verify(in);
        check(!checked.sites.empty(), "Apply(x, null) verified");
    }
    // Non-zero literal Apply(x, 1) -> ldarg.0; ldc.i4.1; conv.u; call 0x06000001; ret -> BadImage.
    {
        const std::uint8_t il[] = {0x02, 0x17, 0xe0, 0x28, 0x01, 0x00, 0x00, 0x06, 0x2a};
        auto m = make_managed({i32_t}, {}, i32_t);
        il::VerifyInput in{{il, sizeof(il)}, 1, 0, 4, true, true, nullptr, nullptr, &m};
        expect_error("non-zero ldc.i4.1 conv.u to Call fnptr arg rejected", Error::BadImage, [&] {
            (void)il::verify(in);
        });
    }
    // Dynamic int Apply(x, (nuint)x) -> ldarg.0; ldarg.0; conv.u; call 0x06000001; ret -> BadImage.
    {
        const std::uint8_t il[] = {0x02, 0x02, 0xe0, 0x28, 0x01, 0x00, 0x00, 0x06, 0x2a};
        auto m = make_managed({i32_t}, {}, i32_t);
        il::VerifyInput in{{il, sizeof(il)}, 1, 0, 4, true, true, nullptr, nullptr, &m};
        expect_error("dynamic ldarg conv.u to Call fnptr arg rejected", Error::BadImage, [&] {
            (void)il::verify(in);
        });
    }
    // DEFECT-7: a = b = null -> ldc.i4.0; conv.u; dup; stloc.1; stloc.0; ldc.i4.0; conv.u; ldloc.0; ceq; ret.
    {
        const std::uint8_t il[] = {0x16, 0xe0, 0x25, 0x0b, 0x0a, 0x16, 0xe0, 0x06, 0xfe, 0x01, 0x2a};
        auto m = make_managed({}, {fn_t, fn_t}, i32_t);
        il::VerifyInput in{{il, sizeof(il)}, 0, 2, 4, true, true, nullptr, nullptr, &m};
        const auto checked = il::verify(in);
        check(!checked.instructions.empty(), "dup null store and LHS null==p verified");
    }
}

void test_dispatch_plan_fnptr() {
    prepare::DispatchPlan plan;
    const auto base_bytes = plan.retained_bytes();
    check(!plan.has_function(10, 100), "empty dispatch plan");
    expect_error("include_function zero sig", Error::InternalError, [&] { plan.include_function(0, 100); });
    expect_error("include_function zero target", Error::InternalError, [&] { plan.include_function(10, 0); });
    expect_error("invoke_function zero sig", Error::InternalError, [&] { plan.invoke_function(0); });

    plan.include_function(10, 100);
    plan.include_function(10, 101);
    plan.invoke_function(10);
    check(plan.has_function(10, 100) && plan.has_function(10, 101) && !plan.has_function(10, 102),
          "function target lookup");
    check(plan.invoked_functions().count(10) == 1 && plan.function_targets().at(10).size() == 2,
          "function target sets");
    check(plan.retained_bytes() > base_bytes, "retained_bytes tracks function targets");

    types::DelegateTargets known;
    known[10] = {100, 101};
    known[20] = {200}; // Uninvoked signature does not invalidate.
    check(plan.supports_functions(known), "supports_functions subset");
    known[10].insert(102);
    check(!plan.supports_functions(known), "supports_functions detects new cross-call target");
}

#ifndef __EMSCRIPTEN__
std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto length = file.tellg();
    check(length > 0 && length <= UINT32_MAX, "unreadable fixture");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(length));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(data.data()), length);
    check(file.good(), "fixture read failed");
    return data;
}

Bytes view(const std::vector<std::uint8_t>& data) noexcept {
    return {data.data(), static_cast<U32>(data.size())};
}

ir::CheckedMethod make_scale_body(U32 factor) {
    ir::CheckedMethod body;
    body.argument_count = 1;
    body.slot_count = 3;
    body.returns_value = true;
    body.instructions = {
        {Op::ConstI32, 1, factor, 0, 0},
        {Op::Mul, 2, 0, 1, 1},
        {Op::Ret, 2, 0, 0, 2},
    };
    return body;
}

void test_layout_driver_and_aot(const std::filesystem::path& calli_dll,
                                const std::filesystem::path& framework_dir) {
    using loader::FrameworkInput;
    const auto user_bytes = read_file(calli_dll);
    const auto core_bytes = read_file(framework_dir / "System.Private.CoreLib.dll");
    const auto rt_bytes = read_file(framework_dir / "System.Runtime.dll");
    const metadata::CliImage image(view(user_bytes));
    const FrameworkInput core(view(core_bytes), "win-x64");
    const FrameworkInput runtime(view(rt_bytes), "win-x64");
    const types::BindingScope scope({&image, &core.image(), &runtime.image()}, {&core, &runtime});
    types::InstantiationTable table(scope);

    const auto find_method = [&](std::string_view name) -> types::MethodId {
        for (U32 i = 1; i <= image.tables().rows(6); ++i) {
            const auto token = 0x06000000u | i;
            if (image.method(token).name == name) return table.entry({0, token});
        }
        throw std::runtime_error("method not found");
    };
    const auto twice = find_method("Twice");
    const auto find_type = [&](std::string_view name) -> types::TypeId {
        const auto& tables = image.tables();
        for (U32 i = 1; i <= tables.rows(2); ++i) {
            const auto token = 0x02000000u | i;
            if (tables.string(tables.column(token, 1)) == name) return table.bind_type(twice, token);
        }
        throw std::runtime_error("type not found");
    };

    const auto i32 = table.primitive(0x08);
    const auto sig = table.function_pointer(i32, {i32});
    const auto arr_sig = table.szarray(sig);
    const auto holder = find_type("Holder");
    const auto cell = find_type("Cell");
    const auto cases_type = find_type("Cases");
    const auto static_fn_field = table.static_fields(cases_type).at(0);

    // 1. LayoutTable 0x1b checks on Win64 (8B, full framework scope) and Wasm32 (4B, AnyCPU scope).
    {
        types::LayoutTable layouts(table, types::LayoutTarget{8, 8});
        const auto& fn_layout = layouts.storage(sig);
        check(fn_layout.kind() == types::StorageKind::NativeInt &&
              fn_layout.size_bytes() == 8 && fn_layout.alignment_bytes() == 8,
              "0x1b win-x64 storage layout width");
        const auto& fn_stack = layouts.stack(sig);
        check(fn_stack.borrow_offsets.empty() && fn_stack.layout.size_bytes() == 8,
              "0x1b win-x64 stack layout");
        check(layouts.finalizer_method(sig) == 0, "0x1b has no finalizer");
        const auto& cell_layout = layouts.storage(cell);
        const auto& cell_stack = layouts.stack(cell);
        check(cell_layout.size_bytes() == 8 && cell_layout.alignment_bytes() == 8 &&
              cell_layout.reference_offsets().empty() && cell_stack.borrow_offsets.empty(),
              "struct containing 0x1b field");
        const auto& holder_data = layouts.object_data(holder);
        check(holder_data.size_bytes() >= 8 && holder_data.reference_offsets().empty(),
              "class containing 0x1b field");
        const auto& arr_storage = layouts.storage(arr_sig);
        const auto& elem_layout = layouts.storage(table.type(arr_sig).arguments.front());
        check(arr_storage.kind() == types::StorageKind::Reference &&
              elem_layout.kind() == types::StorageKind::NativeInt &&
              elem_layout.size_bytes() == 8, "SZArray<0x1b> win-x64 element layout");
    }
    {
        const auto wasm_fn = types::ManagedLayout::primitive({4, 8}, types::StorageKind::NativeInt);
        check(wasm_fn.kind() == types::StorageKind::NativeInt &&
              wasm_fn.size_bytes() == 4 && wasm_fn.alignment_bytes() == 4,
              "0x1b wasm32 primitive layout width");
    }

    // 2. CallProgram::compile + invoke_calls for multi-target typed 0x1b CallIndirect.
    const auto triple = find_method("Triple");
    const auto branch = find_method("Branch");
    const auto static_use = find_method("StaticUse");
    const auto null_default = find_method("NullDefault");
    const auto unauthorized = find_method("Managed");
    const auto& twice_info = table.method(twice);
    const auto& triple_info = table.method(triple);
    const auto& branch_info = table.method(branch);
    const auto& static_info = table.method(static_use);
    const auto& null_info = table.method(null_default);
    const auto& unauth_info = table.method(unauthorized);
    const ValueType vt_i32{Kind::I32, i32};
    const ValueType vt_sig{Kind::Function, sig};

    const auto mod_type = table.module_type(0);
    const auto mod_init = table.initializer(mod_type);
    const auto cases_init = table.initializer(cases_type);
    const bool cases_bfi = (image.tables().column(table.type(cases_type).definition.token, 0) & 0x100000u) != 0;
    const auto make_types = [&]() -> std::vector<prepare::PlannedType> {
        return {{mod_type, 0, mod_init, false, false}, {cases_type, mod_type, cases_init, cases_bfi, false}};
    };

    const auto make_dispatch_plan = [&](bool include_targets, U32 forced_target = 0,
                                        bool attach_instances = false) {
        prepare::CallPlan plan{};
        plan.entry = branch;
        plan.instances = attach_instances ? &table : nullptr;
        plan.types = make_types();
        plan.methods.push_back({twice, twice_info.owner, twice_info.definition, make_scale_body(2), 0});
        plan.methods.push_back({triple, triple_info.owner, triple_info.definition, make_scale_body(3), 0});

        // Slot 0 = x, slot 1 = tmp0/arg0, slot 2 = fnptr, slot 3 = zero/cmp.
        ir::CheckedMethod dispatch_body;
        dispatch_body.argument_count = 1;
        dispatch_body.slot_count = 4;
        dispatch_body.returns_value = true;
        ManagedSite load_twice{};
        load_twice.op = ManagedOp::LoadFunction;
        load_twice.il_offset = 4;
        load_twice.destination = 2;
        load_twice.result = vt_sig;
        load_twice.binding.symbol = forced_target ? forced_target : twice;
        load_twice.binding.value = vt_sig;

        ManagedSite load_triple{};
        load_triple.op = ManagedOp::LoadFunction;
        load_triple.il_offset = 10;
        load_triple.destination = 2;
        load_triple.result = vt_sig;
        load_triple.binding.symbol = forced_target ? forced_target : triple;
        load_triple.binding.value = vt_sig;

        ManagedSite calli{};
        calli.op = ManagedOp::CallIndirect;
        calli.il_offset = 16;
        calli.source = 1;
        calli.destination = 1;
        calli.count = 2;
        calli.result = vt_i32;
        calli.binding.owner = vt_sig;
        calli.binding.value = vt_i32;
        calli.binding.parameters = {vt_i32};

        dispatch_body.sites = {load_twice, load_triple, calli};
        dispatch_body.instructions = {
            {Op::ConstI32, 3, 0, 0, 0},
            {Op::Ble, 0, 3, 4, 2},        // if x <= 0 goto load_triple
            {Op::Managed, 0, 0, 0, 4},    // slot 2 = &Twice
            {Op::Br, 0, 0, 5, 8},
            {Op::Managed, 0, 1, 0, 10},   // slot 2 = &Triple
            {Op::Move, 1, 0, 0, 14},      // slot 1 = x
            {Op::Managed, 1, 2, 2, 16},   // slot 1 = calli(slot 1, slot 2)
            {Op::Ret, 1, 0, 0, 20},
        };
        plan.methods.push_back({branch, branch_info.owner, branch_info.definition,
                                std::move(dispatch_body), 0});
        if (include_targets) {
            plan.dispatch.include_function(sig, twice);
            plan.dispatch.include_function(sig, triple);
            plan.dispatch.invoke_function(sig);
        }
        return plan;
    };

    types::LayoutTable layouts(table, types::LayoutTarget{8, 8});

    // Multi-target execution + cross-call persistence on a shared ManagedHeap:
    // x=21 -> Twice(21)=42, x=-5 -> Triple(-5)=-15.
    {
        vm::ManagedHeap heap(table, layouts);
        runtime::ManagedServices services{table, layouts, heap};
        const auto plan = make_dispatch_plan(true, 0, true);
        vm::StaticState statics;
        const auto program = runtime::compile_calls(plan, statics);
        interp::Execution exec{100000};
        const std::int32_t pos = 21;
        check(runtime::invoke_calls(program, statics, &pos, 1, exec, {}, nullptr, &services) == 42,
              "typed 0x1b CallIndirect branch A");
        exec = interp::Execution{100000};
        const std::int32_t neg = -5;
        check(runtime::invoke_calls(program, statics, &neg, 1, exec, {}, nullptr, &services) == -15,
              "typed 0x1b CallIndirect branch B");

        // Cross-call persistence: heap now remembers {twice, triple} for sig,
        // so a stale program prepared with only {twice} must be rejected.
        auto stale_plan = make_dispatch_plan(false, 0, true);
        stale_plan.dispatch.include_function(sig, twice);
        stale_plan.dispatch.invoke_function(sig);
        vm::StaticState stale_statics;
        const auto stale_program = runtime::compile_calls(stale_plan, stale_statics);
        exec = interp::Execution{100000};
        expect_error("cross-call stale function target plan rejected", Error::Unsupported, [&] {
            (void)runtime::invoke_calls(stale_program, stale_statics, &pos, 1, exec, {}, nullptr, &services);
        });
    }

    // Null 0x1b function pointer throws ManagedException (NullReferenceException).
    {
        vm::ManagedHeap heap(table, layouts);
        runtime::ManagedServices services{table, layouts, heap};
        prepare::CallPlan plan{};
        plan.entry = null_default;
        plan.instances = &table;
        plan.types = make_types();
        ir::CheckedMethod body;
        body.argument_count = 1;
        body.slot_count = 3;
        body.returns_value = true;
        ManagedSite calli{};
        calli.op = ManagedOp::CallIndirect;
        calli.il_offset = 6;
        calli.source = 1;
        calli.destination = 1;
        calli.count = 2;
        calli.result = vt_i32;
        calli.binding.owner = vt_sig;
        calli.binding.value = vt_i32;
        calli.binding.parameters = {vt_i32};
        body.sites = {calli};
        body.instructions = {
            {Op::Move, 1, 0, 0, 0},
            {Op::ConstI64, 2, 0, 0, 2},   // null delegate*
            {Op::Managed, 1, 0, 2, 6},
            {Op::Ret, 1, 0, 0, 10},
        };
        plan.methods.push_back({null_default, null_info.owner, null_info.definition, std::move(body), 0});
        plan.dispatch.invoke_function(sig);
        vm::StaticState statics;
        const auto program = runtime::compile_calls(plan, statics);
        interp::Execution exec{100000};
        const std::int32_t arg = 7;
        expect_error("null 0x1b throws NullReferenceException", Error::ManagedException, [&] {
            (void)runtime::invoke_calls(program, statics, &arg, 1, exec, {}, nullptr, &services);
        });
    }

    // Forged / unauthorized MethodId in CallIndirect slot rejected with Error::BadImage.
    for (const U32 forged : {unauthorized, 999999u}) {
        vm::ManagedHeap heap(table, layouts);
        runtime::ManagedServices services{table, layouts, heap};
        auto plan = make_dispatch_plan(true, forged, false);
        plan.methods.push_back({unauthorized, unauth_info.owner, unauth_info.definition,
                                make_scale_body(5), 0});
        vm::StaticState statics;
        const auto program = runtime::compile_calls(plan, statics);
        interp::Execution exec{100000};
        const std::int32_t arg = 7;
        expect_error("forged MethodId rejected at CallIndirect", Error::BadImage, [&] {
            (void)runtime::invoke_calls(program, statics, &arg, 1, exec, {}, nullptr, &services);
        });
    }

    // Static 0x1b field validation & round-trip (StoreStatic -> LoadStatic -> CallIndirect).
    {
        vm::ManagedHeap heap(table, layouts);
        runtime::ManagedServices services{table, layouts, heap};
        prepare::CallPlan plan{};
        plan.entry = static_use;
        plan.instances = &table;
        plan.types = make_types();
        plan.fields = {{static_fn_field, cases_type, false, false, false}};
        plan.methods.push_back({triple, triple_info.owner, triple_info.definition, make_scale_body(3), 0});
        ir::CheckedMethod body;
        body.argument_count = 1;
        body.slot_count = 3;
        body.returns_value = true;
        ManagedSite load_fn{};
        load_fn.op = ManagedOp::LoadFunction;
        load_fn.il_offset = 0;
        load_fn.destination = 2;
        load_fn.result = vt_sig;
        load_fn.binding.symbol = triple;
        load_fn.binding.value = vt_sig;

        ManagedSite store_s{};
        store_s.op = ManagedOp::StoreStatic;
        store_s.il_offset = 4;
        store_s.source = 2;
        store_s.count = 1;
        store_s.binding.symbol = static_fn_field;
        store_s.binding.owner = {Kind::Ref, cases_type};
        store_s.binding.value = vt_sig;

        ManagedSite load_s{};
        load_s.op = ManagedOp::LoadStatic;
        load_s.il_offset = 8;
        load_s.destination = 2;
        load_s.result = vt_sig;
        load_s.binding.symbol = static_fn_field;
        load_s.binding.owner = {Kind::Ref, cases_type};
        load_s.binding.value = vt_sig;

        ManagedSite calli{};
        calli.op = ManagedOp::CallIndirect;
        calli.il_offset = 12;
        calli.source = 1;
        calli.destination = 1;
        calli.count = 2;
        calli.result = vt_i32;
        calli.binding.owner = vt_sig;
        calli.binding.value = vt_i32;
        calli.binding.parameters = {vt_i32};

        body.sites = {load_fn, store_s, load_s, calli};
        body.instructions = {
            {Op::Managed, 0, 0, 0, 0},
            {Op::Managed, 2, 1, 1, 4},
            {Op::ConstI64, 2, 0, 0, 6},
            {Op::Managed, 0, 2, 0, 8},
            {Op::Move, 1, 0, 0, 10},
            {Op::Managed, 1, 3, 2, 12},
            {Op::Ret, 1, 0, 0, 16},
        };
        plan.methods.push_back({static_use, static_info.owner, static_info.definition, std::move(body), 0});
        plan.dispatch.include_function(sig, triple);
        plan.dispatch.invoke_function(sig);

        // Forged NativeInt binding on a 0x1b static field must be rejected in validate_edges.
        {
            auto bad_native = plan;
            bad_native.methods.back().checked.sites[1].binding.value = {Kind::NativeInt, sig};
            vm::StaticState bad_statics;
            expect_error("validate_native_static rejects NativeInt on 0x1b field", Error::Unsupported, [&] {
                (void)runtime::compile_calls(bad_native, bad_statics);
            });
        }

        vm::StaticState statics;
        const auto program = runtime::compile_calls(plan, statics);
        interp::Execution exec{100000};
        const std::int32_t arg = 21;
        check(runtime::invoke_calls(program, statics, &arg, 1, exec, {}, nullptr, &services) == 63,
              "static 0x1b field round-trip");
    }

    // 3. Finalizer target refusal in both CallProgram::compile and aot::describe_mixed.
    {
        const auto obj_type = table.core_type("Object");
        types::MethodId object_finalize = 0;
        const auto& core_image = core.image();
        const auto& core_tables = core_image.tables();
        const auto obj_def = table.type(obj_type).definition;
        const U32 first_row = core_tables.column(obj_def.token, 5);
        const U32 end_row = (obj_def.token & 0x00ffffffu) == core_tables.rows(2)
            ? core_tables.rows(6) + 1 : core_tables.column(obj_def.token + 1, 5);
        for (U32 row = first_row; row < end_row; ++row) {
            const auto tok = 0x06000000u | row;
            if (core_image.method(tok).name == "Finalize") {
                object_finalize = table.declared_method(obj_type, tok);
                break;
            }
        }
        check(object_finalize != 0, "Object.Finalize lookup");
        auto bad_plan = make_dispatch_plan(true, 0, true);
        bad_plan.dispatch.include_function(sig, object_finalize);
        vm::StaticState statics;
        expect_error("compile_calls rejects finalizer function target", Error::Unsupported, [&] {
            (void)runtime::compile_calls(bad_plan, statics);
        });
        expect_error("describe_mixed rejects finalizer function target", Error::Unsupported, [&] {
            (void)aot::describe_mixed(bad_plan, table, aot::win_x64);
        });
    }

    // 4. aot::describe_mixed NCP1 trailer stability, presence, and tamper rejection.
    {
        constexpr U32 kNcp1Magic = 0x4e435031u;
        // Non-fnptr plan must NOT emit NCP1 trailer.
        prepare::CallPlan plain{};
        plain.entry = twice;
        plain.instances = &table;
        plain.types = make_types();
        plain.methods.push_back({twice, twice_info.owner, twice_info.definition, make_scale_body(2), 0});
        const auto plain_proof = aot::describe_mixed(plain, table, aot::win_x64);
        check(std::find(plain_proof.words.begin(), plain_proof.words.end(), kNcp1Magic) ==
              plain_proof.words.end(), "non-fnptr plan must not emit NCP1 trailer");

        // Fnptr plan emits NCP1 trailer and changes digest when target set changes.
        const auto fn_plan_ab = make_dispatch_plan(true, 0, true);
        const auto proof_ab = aot::describe_mixed(fn_plan_ab, table, aot::win_x64);
        check(std::find(proof_ab.words.begin(), proof_ab.words.end(), kNcp1Magic) !=
              proof_ab.words.end(), "fnptr plan must emit NCP1 trailer");

        auto fn_plan_a = make_dispatch_plan(false, 0, true);
        fn_plan_a.dispatch.include_function(sig, twice);
        fn_plan_a.dispatch.invoke_function(sig);
        const auto proof_a = aot::describe_mixed(fn_plan_a, table, aot::win_x64);
        check(proof_a.words != proof_ab.words, "adding function target must change mixed proof");

        // Non-0x1b signature in invoked_functions / function_targets rejected.
        auto bad_sig_plan = make_dispatch_plan(false, 0, true);
        bad_sig_plan.dispatch.invoke_function(i32);
        expect_error("describe_mixed rejects non-0x1b invoked signature", Error::BadImage, [&] {
            (void)aot::describe_mixed(bad_sig_plan, table, aot::win_x64);
        });
        auto bad_target_sig = make_dispatch_plan(false, 0, true);
        bad_target_sig.dispatch.include_function(i32, twice);
        expect_error("describe_mixed rejects non-0x1b target signature", Error::BadImage, [&] {
            (void)aot::describe_mixed(bad_target_sig, table, aot::win_x64);
        });
    }

    // 5. DEFECT-2 & DEFECT-6: BitCast / ReinterpretValue reject structs containing 0x1b,
    //    and Array.InternalGetValue rejects 0x1b[] at prepare time.
    {
        const auto i64_id = table.primitive(0x0a);
        check(!bcl::net10::value_reinterpret_layouts(table, layouts, cell, i64_id),
              "value_reinterpret_layouts rejects struct containing 0x1b");
        check(!bcl::net10::value_reinterpret_layouts(table, layouts, i64_id, cell),
              "value_reinterpret_layouts rejects target struct containing 0x1b");

        const auto core_idx = *scope.core_library();
        const auto unsafe_def = scope.find_type(core_idx, "System.Runtime.CompilerServices", "Unsafe");
        const auto unsafe_type = table.bind_type(twice, 0x02000000u | 1u); // unused fallback
        (void)unsafe_type;
        const auto& core_img = core.image();
        const auto& core_tbl = core_img.tables();
        const U32 u_first = core_tbl.column(unsafe_def.token, 5);
        const U32 u_end = (unsafe_def.token & 0x00ffffffu) == core_tbl.rows(2)
            ? core_tbl.rows(6) + 1 : core_tbl.column(unsafe_def.token + 1, 5);
        U32 bit_cast_tok = 0;
        for (U32 row = u_first; row < u_end; ++row) {
            const U32 tok = 0x06000000u | row;
            if (core_img.method(tok).name == "BitCast") {
                bit_cast_tok = tok;
                break;
            }
        }
        check(bit_cast_tok != 0, "Unsafe.BitCast lookup");
        const auto unsafe_owner = table.bind_type_in(table.core_type("Object"), unsafe_def.token);
        const auto bc_leak = table.instantiate_method(unsafe_owner, bit_cast_tok, {cell, i64_id});
        const auto bc_forge = table.instantiate_method(unsafe_owner, bit_cast_tok, {i64_id, cell});
        expect_error("Unsafe.BitCast<Cell, long> rejected", Error::Unsupported, [&] {
            bcl::net10::require_bit_cast_layout(table, layouts, bc_leak);
        });
        expect_error("Unsafe.BitCast<long, Cell> rejected", Error::Unsupported, [&] {
            bcl::net10::require_bit_cast_layout(table, layouts, bc_forge);
        });

        // DEFECT-6: Array.InternalGetValue on 0x1b[] fails closed at prepare time.
        const auto array_type = table.core_type("Array");
        const auto internal_get_value = table.declared_method(array_type, 0x06000266u);
        const auto gv_locals = table.locals(internal_get_value);
        const ir::Fact fn_arr_fact{ir::FactKind::Array, 0, sig};
        expect_error("Array.InternalGetValue rejects 0x1b[] at prepare time", Error::Unsupported, [&] {
            (void)bcl::net10::prove_assignment(table, internal_get_value, gv_locals,
                                               {fn_arr_fact, ir::Fact{}});
        });
    }

    // 6. REG-W10C-1: End-to-end CoreLib Array.Copy on delegate*[], FnHolder[], and
    //    Mixed { object Obj; delegate*<int,int> Fn; }[] (normal + GC stress), honest
    //    RuntimeHelpers.IsReferenceOrContainsReferences<FnHolder>() == false, and clean
    //    rejection of ArrayCopyDiffSig / ArrayCopyFnToLong.
    {
        auto push_u16 = [](std::vector<std::uint8_t>& out, std::uint16_t v) {
            out.push_back(static_cast<std::uint8_t>(v & 0xffu));
            out.push_back(static_cast<std::uint8_t>(v >> 8));
        };
        auto push_u32 = [](std::vector<std::uint8_t>& out, U32 v) {
            for (U32 i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8u * i)));
        };
        auto push_cu = [](std::vector<std::uint8_t>& out, U32 v) {
            if (v < 0x80u) {
                out.push_back(static_cast<std::uint8_t>(v));
            } else {
                check(v < 0x4000u, "compressed uint overflow");
                out.push_back(static_cast<std::uint8_t>(0x80u | (v >> 8)));
                out.push_back(static_cast<std::uint8_t>(v & 0xffu));
            }
        };
        auto tdr_coded = [](U32 tok) -> U32 {
            const U32 row = tok & 0x00ffffffu;
            const U32 tbl = tok >> 24;
            if (tbl == 0x02u) return (row << 2) | 0u;
            if (tbl == 0x01u) return (row << 2) | 1u;
            check(tbl == 0x1bu, "bad TypeDefOrRef");
            return (row << 2) | 2u;
        };
        auto mrp_coded = [](U32 tok) -> std::uint16_t {
            const U32 row = tok & 0x00ffffffu;
            const U32 tbl = tok >> 24;
            if (tbl == 0x02u) return static_cast<std::uint16_t>((row << 3) | 0u);
            if (tbl == 0x01u) return static_cast<std::uint16_t>((row << 3) | 1u);
            check(tbl == 0x1bu, "bad MemberRefParent");
            return static_cast<std::uint16_t>((row << 3) | 4u);
        };
        auto mdr_coded = [](U32 tok) -> std::uint16_t {
            const U32 row = tok & 0x00ffffffu;
            const U32 tbl = tok >> 24;
            check(tbl == 0x06u || tbl == 0x0au, "bad MethodDefOrRef");
            return static_cast<std::uint16_t>((row << 1) | (tbl == 0x0au ? 1u : 0u));
        };

        std::vector<std::uint8_t> strings(1, 0);
        auto add_str = [&](std::string_view s) -> std::uint16_t {
            const auto off = static_cast<std::uint16_t>(strings.size());
            strings.insert(strings.end(), s.begin(), s.end());
            strings.push_back(0);
            return off;
        };
        std::vector<std::uint8_t> blobs(1, 0);
        auto add_blob = [&](const std::vector<std::uint8_t>& d) -> std::uint16_t {
            const auto off = static_cast<std::uint16_t>(blobs.size());
            push_cu(blobs, static_cast<U32>(d.size()));
            blobs.insert(blobs.end(), d.begin(), d.end());
            return off;
        };

        const auto& ct = core.image().tables();
        const auto c_maj = static_cast<std::uint16_t>(ct.column(0x20000001u, 1));
        const auto c_min = static_cast<std::uint16_t>(ct.column(0x20000001u, 2));
        const auto c_bld = static_cast<std::uint16_t>(ct.column(0x20000001u, 3));
        const auto c_rev = static_cast<std::uint16_t>(ct.column(0x20000001u, 4));
        const auto c_name = ct.string(ct.column(0x20000001u, 7));
        const auto c_tok = core.token();
        const auto c_pkt = add_blob({c_tok.begin(), c_tok.end()});

        const auto s_mod = add_str("FnPtrArrayCopy.dll");
        const auto s_asm = add_str("FnPtrArrayCopy");
        const auto s_core = add_str(c_name);
        const auto s_sys = add_str("System");
        const auto s_rtcs = add_str("System.Runtime.CompilerServices");
        const auto s_ns = add_str("Nova.FnPtrCopy");

        struct TypeRefRow { std::uint16_t scope, name, ns; };
        std::vector<TypeRefRow> type_refs;
        auto add_tr = [&](std::uint16_t ns, const char* name) -> U32 {
            type_refs.push_back({6u, add_str(name), ns});
            return 0x01000000u | static_cast<U32>(type_refs.size());
        };
        const U32 tr_obj = add_tr(s_sys, "Object");
        const U32 tr_vt = add_tr(s_sys, "ValueType");
        const U32 tr_arr = add_tr(s_sys, "Array");
        const U32 tr_i32 = add_tr(s_sys, "Int32");
        const U32 tr_i64 = add_tr(s_sys, "Int64");
        const U32 tr_rh = add_tr(s_rtcs, "RuntimeHelpers");
        const U32 tr_span = add_tr(s_sys, "Span`1");
        const U32 tr_rospan = add_tr(s_sys, "ReadOnlySpan`1");
        const U32 tr_func1 = add_tr(s_sys, "Func`1");

        // TypeDefs: 1=<Module>, 2=FnHolder, 3=Mixed, 4=Fn24, 5=SecretHolder, 6=Harness
        constexpr U32 td_holder = 0x02000002u;
        constexpr U32 td_mixed = 0x02000003u;
        constexpr U32 td_fn24 = 0x02000004u;

        std::vector<std::uint16_t> type_specs;
        auto add_ts = [&](const std::vector<std::uint8_t>& s) -> U32 {
            type_specs.push_back(add_blob(s));
            return 0x1b000000u | static_cast<U32>(type_specs.size());
        };
        const std::vector<std::uint8_t> fn_i32_sig = {0x1b, 0x00, 0x01, 0x08, 0x08};
        const std::vector<std::uint8_t> fn_i64_sig = {0x1b, 0x00, 0x01, 0x0a, 0x0a};
        const U32 ts_fn_i32 = add_ts(fn_i32_sig);
        const U32 ts_fn_i64 = add_ts(fn_i64_sig);

        auto make_gen_val = [&](U32 open_tr, U32 arg_td) {
            std::vector<std::uint8_t> s = {0x15, 0x11};
            push_cu(s, tdr_coded(open_tr));
            s.push_back(0x01);
            s.push_back(0x11);
            push_cu(s, tdr_coded(arg_td));
            return s;
        };
        const auto sig_span_holder = make_gen_val(tr_span, td_holder);
        const auto sig_rospan_holder = make_gen_val(tr_rospan, td_holder);
        const auto sig_span_mixed = make_gen_val(tr_span, td_mixed);
        const auto sig_span_fn24 = make_gen_val(tr_span, td_fn24);
        const U32 ts_span_holder = add_ts(sig_span_holder);
        const U32 ts_rospan_holder = add_ts(sig_rospan_holder);
        const U32 ts_span_mixed = add_ts(sig_span_mixed);
        const U32 ts_span_fn24 = add_ts(sig_span_fn24);
        std::vector<std::uint8_t> sig_func_nint = {0x15, 0x12};
        push_cu(sig_func_nint, tdr_coded(tr_func1));
        sig_func_nint.insert(sig_func_nint.end(), {0x01, 0x18});
        const U32 ts_func_nint = add_ts(sig_func_nint);

        struct MemberRefRow { std::uint16_t parent, name, sig; };
        std::vector<MemberRefRow> member_refs;
        auto add_mr = [&](U32 parent, const char* name, const std::vector<std::uint8_t>& s) -> U32 {
            member_refs.push_back({mrp_coded(parent), add_str(name), add_blob(s)});
            return 0x0a000000u | static_cast<U32>(member_refs.size());
        };
        std::vector<std::uint8_t> copy3_sig = {0x00, 0x03, 0x01, 0x12};
        push_cu(copy3_sig, tdr_coded(tr_arr));
        copy3_sig.push_back(0x12);
        push_cu(copy3_sig, tdr_coded(tr_arr));
        copy3_sig.push_back(0x08);
        const U32 mr_copy3 = add_mr(tr_arr, "Copy", copy3_sig);

        std::vector<std::uint8_t> copy5_sig = {0x00, 0x05, 0x01, 0x12};
        push_cu(copy5_sig, tdr_coded(tr_arr));
        copy5_sig.push_back(0x08);
        copy5_sig.push_back(0x12);
        push_cu(copy5_sig, tdr_coded(tr_arr));
        copy5_sig.push_back(0x08);
        copy5_sig.push_back(0x08);
        const U32 mr_copy5 = add_mr(tr_arr, "Copy", copy5_sig);

        const U32 mr_is_ref_or_contains = add_mr(tr_rh, "IsReferenceOrContainsReferences",
                                                 {0x10, 0x01, 0x00, 0x02});

        std::vector<std::uint8_t> span_try_copy_sig = {0x20, 0x01, 0x02, 0x15, 0x11};
        push_cu(span_try_copy_sig, tdr_coded(tr_span));
        span_try_copy_sig.insert(span_try_copy_sig.end(), {0x01, 0x13, 0x00});
        const std::vector<std::uint8_t> span_ctor_arr = {0x20, 0x01, 0x01, 0x1d, 0x13, 0x00};
        const std::vector<std::uint8_t> span_ctor_ref = {0x20, 0x01, 0x01, 0x10, 0x13, 0x00};
        const std::vector<std::uint8_t> span_clear_sig = {0x20, 0x00, 0x01};

        const U32 mr_span_h_ctor = add_mr(ts_span_holder, ".ctor", span_ctor_arr);
        const U32 mr_span_h_ctor_ref = add_mr(ts_span_holder, ".ctor", span_ctor_ref);
        const U32 mr_span_h_try_copy = add_mr(ts_span_holder, "TryCopyTo", span_try_copy_sig);
        const U32 mr_span_h_clear = add_mr(ts_span_holder, "Clear", span_clear_sig);
        const U32 mr_rospan_h_ctor = add_mr(ts_rospan_holder, ".ctor", span_ctor_arr);
        const U32 mr_rospan_h_try_copy = add_mr(ts_rospan_holder, "TryCopyTo", span_try_copy_sig);
        const U32 mr_span_m_ctor = add_mr(ts_span_mixed, ".ctor", span_ctor_arr);
        const U32 mr_span_m_try_copy = add_mr(ts_span_mixed, "TryCopyTo", span_try_copy_sig);
        const U32 mr_span_m_clear = add_mr(ts_span_mixed, "Clear", span_clear_sig);
        const U32 mr_span_24_ctor = add_mr(ts_span_fn24, ".ctor", span_ctor_arr);
        const U32 mr_span_24_try_copy = add_mr(ts_span_fn24, "TryCopyTo", span_try_copy_sig);
        const U32 mr_func_nint_ctor = add_mr(ts_func_nint, ".ctor", {0x20, 0x02, 0x01, 0x1c, 0x18});
        const U32 mr_func_nint_invoke = add_mr(ts_func_nint, "Invoke", {0x20, 0x00, 0x13, 0x00});

        struct MethodSpecRow { std::uint16_t method, inst; };
        std::vector<MethodSpecRow> method_specs;
        auto add_ms = [&](U32 method_tok, const std::vector<std::uint8_t>& inst_sig) -> U32 {
            method_specs.push_back({mdr_coded(method_tok), add_blob(inst_sig)});
            return 0x2b000000u | static_cast<U32>(method_specs.size());
        };
        std::vector<std::uint8_t> ms_holder_sig = {0x0a, 0x01, 0x11};
        push_cu(ms_holder_sig, tdr_coded(td_holder));
        const U32 ms_is_ref_holder = add_ms(mr_is_ref_or_contains, ms_holder_sig);

        std::vector<std::uint16_t> stand_alone_sigs;
        auto add_ss = [&](const std::vector<std::uint8_t>& s) -> U32 {
            stand_alone_sigs.push_back(add_blob(s));
            return 0x11000000u | static_cast<U32>(stand_alone_sigs.size());
        };
        const U32 ss_calli = add_ss({0x00, 0x01, 0x08, 0x08});
        const U32 ss_calli_i64 = add_ss({0x00, 0x01, 0x0a, 0x0a});
        const U32 ss_calli_void_nint = add_ss({0x00, 0x00, 0x18});
        auto make_local2 = [&](const std::vector<std::uint8_t>& t0,
                               const std::vector<std::uint8_t>& t1) -> U32 {
            std::vector<std::uint8_t> s = {0x07, 0x02};
            s.insert(s.end(), t0.begin(), t0.end());
            s.insert(s.end(), t1.begin(), t1.end());
            return add_ss(s);
        };
        auto make_local3 = [&](const std::vector<std::uint8_t>& t0,
                               const std::vector<std::uint8_t>& t1,
                               const std::vector<std::uint8_t>& t2) -> U32 {
            std::vector<std::uint8_t> s = {0x07, 0x03};
            s.insert(s.end(), t0.begin(), t0.end());
            s.insert(s.end(), t1.begin(), t1.end());
            s.insert(s.end(), t2.begin(), t2.end());
            return add_ss(s);
        };
        std::vector<std::uint8_t> sz_fn_i32 = {0x1d};
        sz_fn_i32.insert(sz_fn_i32.end(), fn_i32_sig.begin(), fn_i32_sig.end());
        std::vector<std::uint8_t> sz_fn_i64 = {0x1d};
        sz_fn_i64.insert(sz_fn_i64.end(), fn_i64_sig.begin(), fn_i64_sig.end());
        std::vector<std::uint8_t> sz_holder = {0x1d, 0x11};
        push_cu(sz_holder, tdr_coded(td_holder));
        std::vector<std::uint8_t> sz_mixed = {0x1d, 0x11};
        push_cu(sz_mixed, tdr_coded(td_mixed));
        std::vector<std::uint8_t> sz_fn24 = {0x1d, 0x11};
        push_cu(sz_fn24, tdr_coded(td_fn24));
        std::vector<std::uint8_t> val_holder = {0x11};
        push_cu(val_holder, tdr_coded(td_holder));

        const U32 ls_fn_pair = make_local2(sz_fn_i32, sz_fn_i32);
        std::vector<std::uint8_t> ls_fn_one_sig = {0x07, 0x01};
        ls_fn_one_sig.insert(ls_fn_one_sig.end(), sz_fn_i32.begin(), sz_fn_i32.end());
        const U32 ls_fn_one = add_ss(ls_fn_one_sig);
        const U32 ls_holder_pair = make_local2(sz_holder, sz_holder);
        const U32 ls_mixed_pair = make_local2(sz_mixed, sz_mixed);
        const U32 ls_diff_sig = make_local2(sz_fn_i32, sz_fn_i64);
        const U32 ls_fn_long = make_local2(sz_fn_i32, {0x1d, 0x0a});
        const U32 ls_span_holder_pair = make_local3(sz_holder, sz_holder, sig_span_holder);
        std::vector<std::uint8_t> ls_span_ov_sig = {0x07, 0x03};
        ls_span_ov_sig.insert(ls_span_ov_sig.end(), sz_holder.begin(), sz_holder.end());
        ls_span_ov_sig.insert(ls_span_ov_sig.end(), sig_span_holder.begin(), sig_span_holder.end());
        ls_span_ov_sig.insert(ls_span_ov_sig.end(), sig_span_holder.begin(), sig_span_holder.end());
        const U32 ls_span_holder_ov = add_ss(ls_span_ov_sig);
        const U32 ls_rospan_holder_pair = make_local3(sz_holder, sz_holder, sig_rospan_holder);
        const U32 ls_span_holder_local = make_local2(val_holder, sig_span_holder);
        const U32 ls_span_mixed_pair = make_local3(sz_mixed, sz_mixed, sig_span_mixed);
        const U32 ls_span_fn24_pair = make_local3(sz_fn24, sz_fn24, sig_span_fn24);

        std::vector<std::uint8_t> body_bytes;
        auto emit_body = [&](const std::vector<std::uint8_t>& il, U32 local_sig) -> U32 {
            while (body_bytes.size() % 4 != 0) body_bytes.push_back(0);
            const U32 rva = 0x2080u + static_cast<U32>(body_bytes.size());
            if (!local_sig && il.size() < 64u) {
                body_bytes.push_back(static_cast<std::uint8_t>((il.size() << 2) | 2u));
            } else {
                push_u16(body_bytes, 0x3013u);
                push_u16(body_bytes, 8u);
                push_u32(body_bytes, static_cast<U32>(il.size()));
                push_u32(body_bytes, local_sig);
            }
            body_bytes.insert(body_bytes.end(), il.begin(), il.end());
            return rva;
        };
        auto op_tok = [&](std::vector<std::uint8_t>& il, std::uint8_t op, U32 tok) {
            il.push_back(op);
            push_u32(il, tok);
        };
        auto op_fe_tok = [&](std::vector<std::uint8_t>& il, std::uint8_t op2, U32 tok) {
            il.push_back(0xfeu);
            il.push_back(op2);
            push_u32(il, tok);
        };
        auto push_i4 = [&](std::vector<std::uint8_t>& il, std::int32_t v) {
            if (v >= 0 && v <= 8) {
                il.push_back(static_cast<std::uint8_t>(0x16u + v));
            } else if (v >= -128 && v <= 127) {
                il.push_back(0x1fu);
                il.push_back(static_cast<std::uint8_t>(v));
            } else {
                il.push_back(0x20u);
                push_u32(il, static_cast<U32>(v));
            }
        };

        struct FieldRow { std::uint16_t flags, name, sig; };
        struct MethodRow { U32 rva; std::uint16_t impl, flags, name, sig; };
        struct TypeRow { U32 flags; std::uint16_t name, ns, ext, fl, ml; };
        std::vector<FieldRow> fields;
        std::vector<MethodRow> methods;
        std::vector<TypeRow> types_tbl;

        auto push_field = [&](const char* name, const std::vector<std::uint8_t>& s) -> U32 {
            fields.push_back({0x0006u, add_str(name), add_blob(s)});
            return 0x04000000u | static_cast<U32>(fields.size());
        };
        auto push_method_flags = [&](const char* name, std::uint16_t flags,
                                     const std::vector<std::uint8_t>& s,
                                     const std::vector<std::uint8_t>& il, U32 lsig) -> U32 {
            methods.push_back({emit_body(il, lsig), 0u, flags, add_str(name), add_blob(s)});
            return 0x06000000u | static_cast<U32>(methods.size());
        };
        auto push_method = [&](const char* name, const std::vector<std::uint8_t>& s,
                               const std::vector<std::uint8_t>& il, U32 lsig) -> U32 {
            return push_method_flags(name, 0x0096u, s, il, lsig);
        };

        std::vector<std::uint8_t> f_fn_sig = {0x06};
        f_fn_sig.insert(f_fn_sig.end(), fn_i32_sig.begin(), fn_i32_sig.end());

        // TypeDef 1: <Module>
        types_tbl.push_back({0u, add_str("<Module>"), 0u, 0u, 1u, 1u});
        // TypeDef 2: FnHolder { public delegate*<int,int> Fn; }
        const auto fl_holder = static_cast<std::uint16_t>(fields.size() + 1);
        const U32 f_holder_fn = push_field("Fn", f_fn_sig);
        types_tbl.push_back({0x00000109u, add_str("FnHolder"), s_ns,
                             static_cast<std::uint16_t>(tdr_coded(tr_vt)), fl_holder, 1u});
        // TypeDef 3: Mixed { public object Obj; public delegate*<int,int> Fn; }
        const auto fl_mixed = static_cast<std::uint16_t>(fields.size() + 1);
        const U32 f_mixed_obj = push_field("Obj", {0x06, 0x1c});
        const U32 f_mixed_fn = push_field("Fn", f_fn_sig);
        types_tbl.push_back({0x00000109u, add_str("Mixed"), s_ns,
                             static_cast<std::uint16_t>(tdr_coded(tr_vt)), fl_mixed, 1u});
        // TypeDef 4: Fn24 { public long A; public delegate*<int,int> Fn; public long B; }
        const auto fl_fn24 = static_cast<std::uint16_t>(fields.size() + 1);
        const U32 f_fn24_a = push_field("A", {0x06, 0x0a});
        const U32 f_fn24_fn = push_field("Fn", f_fn_sig);
        const U32 f_fn24_b = push_field("B", {0x06, 0x0a});
        (void)f_fn24_a;
        (void)f_fn24_b;
        types_tbl.push_back({0x00000109u, add_str("Fn24"), s_ns,
                             static_cast<std::uint16_t>(tdr_coded(tr_vt)), fl_fn24, 1u});
        // TypeDef 5: SecretHolder { private static int Secret(int x) => x * 5; }
        const auto fl_secret = static_cast<std::uint16_t>(fields.size() + 1);
        const auto ml_secret = static_cast<std::uint16_t>(methods.size() + 1);
        const std::vector<std::uint8_t> m_i4_i4 = {0x00, 0x01, 0x08, 0x08};
        const U32 m_secret = push_method_flags("Secret", 0x0091u, m_i4_i4, {0x02, 0x1b, 0x5a, 0x2a}, 0);
        types_tbl.push_back({0x00000181u, add_str("SecretHolder"), s_ns,
                             static_cast<std::uint16_t>(tdr_coded(tr_obj)), fl_secret, ml_secret});
        // TypeDef 6: Harness
        const auto fl_harness = static_cast<std::uint16_t>(fields.size() + 1);
        const auto ml_harness = static_cast<std::uint16_t>(methods.size() + 1);
        types_tbl.push_back({0x00000181u, add_str("Harness"), s_ns,
                             static_cast<std::uint16_t>(tdr_coded(tr_obj)), fl_harness, ml_harness});

        const U32 m_twice = push_method("Twice", m_i4_i4, {0x02, 0x18, 0x5a, 0x2a}, 0);
        const U32 m_triple = push_method("Triple", m_i4_i4, {0x02, 0x19, 0x5a, 0x2a}, 0);

        // ArrayCopySameSig(int x): len=1 -> 42
        U32 m_copy_same1 = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 1); op_tok(il, 0x8d, ts_fn_i32); il.push_back(0x0a); // loc0 = new[1]
            il.push_back(0x06); push_i4(il, 0); op_fe_tok(il, 0x06, m_twice); il.push_back(0x9b); // stelem.i
            push_i4(il, 1); op_tok(il, 0x8d, ts_fn_i32); il.push_back(0x0b); // loc1 = new[1]
            il.push_back(0x06); il.push_back(0x07); push_i4(il, 1); op_tok(il, 0x28, mr_copy3);
            il.push_back(0x02); il.push_back(0x07); push_i4(il, 0); il.push_back(0x97); // ldelem.i
            op_tok(il, 0x29, ss_calli); il.push_back(0x2a);
            m_copy_same1 = push_method("ArrayCopySameSig", m_i4_i4, il, ls_fn_pair);
        }

        // ArrayCopySameSigLarge(int x): len=100 (800 B) -> b[0](x) + b[99](x) = 105
        U32 m_copy_large = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 100); op_tok(il, 0x8d, ts_fn_i32); il.push_back(0x0a);
            il.push_back(0x06); push_i4(il, 0); op_fe_tok(il, 0x06, m_twice); il.push_back(0x9b);
            il.push_back(0x06); push_i4(il, 99); op_fe_tok(il, 0x06, m_triple); il.push_back(0x9b);
            push_i4(il, 100); op_tok(il, 0x8d, ts_fn_i32); il.push_back(0x0b);
            il.push_back(0x06); il.push_back(0x07); push_i4(il, 100); op_tok(il, 0x28, mr_copy3);
            il.push_back(0x02); il.push_back(0x07); push_i4(il, 0); il.push_back(0x97);
            op_tok(il, 0x29, ss_calli);
            il.push_back(0x02); il.push_back(0x07); push_i4(il, 99); il.push_back(0x97);
            op_tok(il, 0x29, ss_calli);
            il.push_back(0x58); il.push_back(0x2a);
            m_copy_large = push_method("ArrayCopySameSigLarge", m_i4_i4, il, ls_fn_pair);
        }

        // ArrayCopyOverlapForward(int x): a=[Twice,Twice,Triple,...], Copy(a,0,a,2,4) -> a[2](x)*10+a[4](x) = 483
        U32 m_copy_ov_fwd = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 8); op_tok(il, 0x8d, ts_fn_i32); il.push_back(0x0a);
            il.push_back(0x06); push_i4(il, 0); op_fe_tok(il, 0x06, m_twice); il.push_back(0x9b);
            il.push_back(0x06); push_i4(il, 1); op_fe_tok(il, 0x06, m_twice); il.push_back(0x9b);
            il.push_back(0x06); push_i4(il, 2); op_fe_tok(il, 0x06, m_triple); il.push_back(0x9b);
            il.push_back(0x06); push_i4(il, 0); il.push_back(0x06); push_i4(il, 2); push_i4(il, 4);
            op_tok(il, 0x28, mr_copy5);
            il.push_back(0x02); il.push_back(0x06); push_i4(il, 2); il.push_back(0x97);
            op_tok(il, 0x29, ss_calli);
            push_i4(il, 10); il.push_back(0x5a);
            il.push_back(0x02); il.push_back(0x06); push_i4(il, 4); il.push_back(0x97);
            op_tok(il, 0x29, ss_calli);
            il.push_back(0x58); il.push_back(0x2a);
            m_copy_ov_fwd = push_method("ArrayCopyOverlapForward", m_i4_i4, il, ls_fn_one);
        }

        // ArrayCopyOverlapBackward(int x): a=[0,0,Triple,Twice,Twice,...], Copy(a,2,a,0,4) -> a[0](x)*10+a[2](x) = 672
        U32 m_copy_ov_bwd = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 8); op_tok(il, 0x8d, ts_fn_i32); il.push_back(0x0a);
            il.push_back(0x06); push_i4(il, 2); op_fe_tok(il, 0x06, m_triple); il.push_back(0x9b);
            il.push_back(0x06); push_i4(il, 3); op_fe_tok(il, 0x06, m_twice); il.push_back(0x9b);
            il.push_back(0x06); push_i4(il, 4); op_fe_tok(il, 0x06, m_twice); il.push_back(0x9b);
            il.push_back(0x06); push_i4(il, 2); il.push_back(0x06); push_i4(il, 0); push_i4(il, 4);
            op_tok(il, 0x28, mr_copy5);
            il.push_back(0x02); il.push_back(0x06); push_i4(il, 0); il.push_back(0x97);
            op_tok(il, 0x29, ss_calli);
            push_i4(il, 10); il.push_back(0x5a);
            il.push_back(0x02); il.push_back(0x06); push_i4(il, 2); il.push_back(0x97);
            op_tok(il, 0x29, ss_calli);
            il.push_back(0x58); il.push_back(0x2a);
            m_copy_ov_bwd = push_method("ArrayCopyOverlapBackward", m_i4_i4, il, ls_fn_one);
        }

        // ArrayCopySameFnHolder(int x): len=1 -> 42
        U32 m_copy_holder = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 1); op_tok(il, 0x8d, td_holder); il.push_back(0x0a);
            il.push_back(0x06); push_i4(il, 0); op_tok(il, 0x8f, td_holder);
            op_fe_tok(il, 0x06, m_twice); op_tok(il, 0x7d, f_holder_fn);
            push_i4(il, 1); op_tok(il, 0x8d, td_holder); il.push_back(0x0b);
            il.push_back(0x06); il.push_back(0x07); push_i4(il, 1); op_tok(il, 0x28, mr_copy3);
            il.push_back(0x02);
            il.push_back(0x07); push_i4(il, 0); op_tok(il, 0x8f, td_holder);
            op_tok(il, 0x7b, f_holder_fn); op_tok(il, 0x29, ss_calli); il.push_back(0x2a);
            m_copy_holder = push_method("ArrayCopySameFnHolder", m_i4_i4, il, ls_holder_pair);
        }

        // ArrayCopyMixed(int x): disjoint Mixed[] Copy under GC stress -> 30 + 63 + 10 + 42 = 145
        auto emit_init_mixed = [&](std::vector<std::uint8_t>& il, std::int32_t idx,
                                   std::int32_t boxed_val, U32 fn_tok) {
            il.push_back(0x06); push_i4(il, idx); op_tok(il, 0x8f, td_mixed);
            push_i4(il, boxed_val); op_tok(il, 0x8c, tr_i32); op_tok(il, 0x7d, f_mixed_obj);
            il.push_back(0x06); push_i4(il, idx); op_tok(il, 0x8f, td_mixed);
            op_fe_tok(il, 0x06, fn_tok); op_tok(il, 0x7d, f_mixed_fn);
        };
        auto emit_read_mixed = [&](std::vector<std::uint8_t>& il, std::uint8_t arr_ld,
                                   std::int32_t idx) {
            il.push_back(arr_ld); push_i4(il, idx); op_tok(il, 0x8f, td_mixed);
            op_tok(il, 0x7b, f_mixed_obj); op_tok(il, 0xa5, tr_i32);
            il.push_back(0x02);
            il.push_back(arr_ld); push_i4(il, idx); op_tok(il, 0x8f, td_mixed);
            op_tok(il, 0x7b, f_mixed_fn); op_tok(il, 0x29, ss_calli); il.push_back(0x58);
        };
        U32 m_copy_mixed = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 6); op_tok(il, 0x8d, td_mixed); il.push_back(0x0a);
            emit_init_mixed(il, 0, 10, m_twice);
            emit_init_mixed(il, 2, 30, m_triple);
            push_i4(il, 6); op_tok(il, 0x8d, td_mixed); il.push_back(0x0b);
            il.push_back(0x06); il.push_back(0x07); push_i4(il, 6); op_tok(il, 0x28, mr_copy3);
            emit_read_mixed(il, 0x07, 0);
            emit_read_mixed(il, 0x07, 2);
            il.push_back(0x58); il.push_back(0x2a);
            m_copy_mixed = push_method("ArrayCopyMixed", m_i4_i4, il, ls_mixed_pair);
        }
        // ArrayCopyMixedOverlapForward(int x): a=[10/Twice,20/Twice,30/Triple,...], Copy(a,0,a,2,4)
        // -> (10+42) + (30+63) = 145
        U32 m_copy_mixed_fwd = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 6); op_tok(il, 0x8d, td_mixed); il.push_back(0x0a);
            emit_init_mixed(il, 0, 10, m_twice);
            emit_init_mixed(il, 1, 20, m_twice);
            emit_init_mixed(il, 2, 30, m_triple);
            il.push_back(0x06); push_i4(il, 0); il.push_back(0x06); push_i4(il, 2); push_i4(il, 4);
            op_tok(il, 0x28, mr_copy5);
            emit_read_mixed(il, 0x06, 2);
            emit_read_mixed(il, 0x06, 4);
            il.push_back(0x58); il.push_back(0x2a);
            m_copy_mixed_fwd = push_method("ArrayCopyMixedOverlapForward", m_i4_i4, il, ls_mixed_pair);
        }
        // ArrayCopyMixedOverlapBackward(int x): a=[0,0,30/Triple,20/Twice,10/Twice,...], Copy(a,2,a,0,4)
        // -> (30+63) + (10+42) = 145
        U32 m_copy_mixed_bwd = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 6); op_tok(il, 0x8d, td_mixed); il.push_back(0x0a);
            emit_init_mixed(il, 2, 30, m_triple);
            emit_init_mixed(il, 3, 20, m_twice);
            emit_init_mixed(il, 4, 10, m_twice);
            il.push_back(0x06); push_i4(il, 2); il.push_back(0x06); push_i4(il, 0); push_i4(il, 4);
            op_tok(il, 0x28, mr_copy5);
            emit_read_mixed(il, 0x06, 0);
            emit_read_mixed(il, 0x06, 2);
            il.push_back(0x58); il.push_back(0x2a);
            m_copy_mixed_bwd = push_method("ArrayCopyMixedOverlapBackward", m_i4_i4, il, ls_mixed_pair);
        }

        // IsRefOrContainsRefsFnHolder(int x): RuntimeHelpers.IsReferenceOrContainsReferences<FnHolder>() -> 0
        U32 m_is_ref_holder = 0;
        {
            std::vector<std::uint8_t> il;
            op_tok(il, 0x28, ms_is_ref_holder);
            il.push_back(0x2a);
            m_is_ref_holder = push_method("IsRefOrContainsRefsFnHolder", m_i4_i4, il, 0);
        }

        // Negative: ArrayCopyDiffSig(int x) -> rejected at prepare time
        U32 m_copy_diff_sig = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 1); op_tok(il, 0x8d, ts_fn_i32); il.push_back(0x0a);
            push_i4(il, 1); op_tok(il, 0x8d, ts_fn_i64); il.push_back(0x0b);
            il.push_back(0x06); il.push_back(0x07); push_i4(il, 1); op_tok(il, 0x28, mr_copy3);
            il.push_back(0x02); il.push_back(0x2a);
            m_copy_diff_sig = push_method("ArrayCopyDiffSig", m_i4_i4, il, ls_diff_sig);
        }

        // Negative: ArrayCopyFnToLong(int x) -> rejected at prepare time
        U32 m_copy_fn_long = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 1); op_tok(il, 0x8d, ts_fn_i32); il.push_back(0x0a);
            push_i4(il, 1); op_tok(il, 0x8d, tr_i64); il.push_back(0x0b);
            il.push_back(0x06); il.push_back(0x07); push_i4(il, 1); op_tok(il, 0x28, mr_copy3);
            il.push_back(0x02); il.push_back(0x2a);
            m_copy_fn_long = push_method("ArrayCopyFnToLong", m_i4_i4, il, ls_fn_long);
        }

        // === REG-W10C-2: Span<FnHolder>.TryCopyTo / CopyTo / Clear, ReadOnlySpan, Mixed, Fn24 ===
        auto emit_set_holder = [&](std::vector<std::uint8_t>& il, std::uint8_t arr_ld,
                                   std::int32_t idx, U32 fn_tok) {
            il.push_back(arr_ld); push_i4(il, idx); op_tok(il, 0x8f, td_holder);
            op_fe_tok(il, 0x06, fn_tok); op_tok(il, 0x7d, f_holder_fn);
        };
        auto emit_call_holder = [&](std::vector<std::uint8_t>& il, std::uint8_t arr_ld,
                                    std::int32_t idx) {
            il.push_back(0x02);
            il.push_back(arr_ld); push_i4(il, idx); op_tok(il, 0x8f, td_holder);
            op_tok(il, 0x7b, f_holder_fn); op_tok(il, 0x29, ss_calli);
        };

        // SpanTryCopyTo1(int x): new Span<FnHolder>(a).TryCopyTo(new Span<FnHolder>(b)) -> 42
        U32 m_span_try1 = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 1); op_tok(il, 0x8d, td_holder); il.push_back(0x0a);
            emit_set_holder(il, 0x06, 0, m_twice);
            push_i4(il, 1); op_tok(il, 0x8d, td_holder); il.push_back(0x0b);
            il.push_back(0x06); op_tok(il, 0x73, mr_span_h_ctor); il.push_back(0x0c); // loc2 = Span(a)
            il.push_back(0x12); il.push_back(0x02); // ldloca.s 2
            il.push_back(0x07); op_tok(il, 0x73, mr_span_h_ctor);
            op_tok(il, 0x28, mr_span_h_try_copy); il.push_back(0x26); // pop bool
            emit_call_holder(il, 0x07, 0); il.push_back(0x2a);
            m_span_try1 = push_method("SpanTryCopyTo1", m_i4_i4, il, ls_span_holder_pair);
        }

        // SpanTryCopyTo100(int x): len=100 (800 B) -> b[0](x) + b[99](x) = 105
        U32 m_span_copy100 = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 100); op_tok(il, 0x8d, td_holder); il.push_back(0x0a);
            emit_set_holder(il, 0x06, 0, m_twice);
            emit_set_holder(il, 0x06, 99, m_triple);
            push_i4(il, 100); op_tok(il, 0x8d, td_holder); il.push_back(0x0b);
            il.push_back(0x06); op_tok(il, 0x73, mr_span_h_ctor); il.push_back(0x0c);
            il.push_back(0x12); il.push_back(0x02);
            il.push_back(0x07); op_tok(il, 0x73, mr_span_h_ctor);
            op_tok(il, 0x28, mr_span_h_try_copy);
            emit_call_holder(il, 0x07, 0); il.push_back(0x58);
            emit_call_holder(il, 0x07, 99);
            il.push_back(0x58); il.push_back(0x2a);
            m_span_copy100 = push_method("SpanTryCopyTo100", m_i4_i4, il, ls_span_holder_pair);
        }

        // SpanTryCopyTo2500(int x): len=2500 (20000 B > 16384 B multi-batch) -> 105
        U32 m_span_try2500 = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 2500); op_tok(il, 0x8d, td_holder); il.push_back(0x0a);
            emit_set_holder(il, 0x06, 0, m_twice);
            emit_set_holder(il, 0x06, 2499, m_triple);
            push_i4(il, 2500); op_tok(il, 0x8d, td_holder); il.push_back(0x0b);
            il.push_back(0x06); op_tok(il, 0x73, mr_span_h_ctor); il.push_back(0x0c);
            il.push_back(0x12); il.push_back(0x02);
            il.push_back(0x07); op_tok(il, 0x73, mr_span_h_ctor);
            op_tok(il, 0x28, mr_span_h_try_copy); il.push_back(0x26);
            emit_call_holder(il, 0x07, 0);
            emit_call_holder(il, 0x07, 2499);
            il.push_back(0x58); il.push_back(0x2a);
            m_span_try2500 = push_method("SpanTryCopyTo2500", m_i4_i4, il, ls_span_holder_pair);
        }

        // SpanOverlapSelf(int x): new Span<FnHolder>(a).TryCopyTo(new Span<FnHolder>(a)) -> 105
        U32 m_span_ov_self = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 8); op_tok(il, 0x8d, td_holder); il.push_back(0x0a); // loc0 = a
            emit_set_holder(il, 0x06, 0, m_twice);
            emit_set_holder(il, 0x06, 7, m_triple);
            il.push_back(0x06); op_tok(il, 0x73, mr_span_h_ctor); il.push_back(0x0b); // loc1 = Span(a)
            il.push_back(0x12); il.push_back(0x01); // ldloca.s 1
            il.push_back(0x06); op_tok(il, 0x73, mr_span_h_ctor); // Span(a)
            op_tok(il, 0x28, mr_span_h_try_copy); il.push_back(0x26);
            emit_call_holder(il, 0x06, 0);
            emit_call_holder(il, 0x06, 7); il.push_back(0x58); il.push_back(0x2a);
            m_span_ov_self = push_method("SpanOverlapSelf", m_i4_i4, il, ls_span_holder_ov);
        }

        // ArrayCopyFnHolderOverlapForward(int x): Array.Copy(a, 0, a, 2, 4) -> 483
        U32 m_holder_ov_fwd = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 8); op_tok(il, 0x8d, td_holder); il.push_back(0x0a);
            emit_set_holder(il, 0x06, 0, m_twice);
            emit_set_holder(il, 0x06, 1, m_twice);
            emit_set_holder(il, 0x06, 2, m_triple);
            il.push_back(0x06); push_i4(il, 0); il.push_back(0x06); push_i4(il, 2); push_i4(il, 4);
            op_tok(il, 0x28, mr_copy5);
            emit_call_holder(il, 0x06, 2); push_i4(il, 10); il.push_back(0x5a);
            emit_call_holder(il, 0x06, 4); il.push_back(0x58); il.push_back(0x2a);
            m_holder_ov_fwd = push_method("ArrayCopyFnHolderOverlapForward", m_i4_i4, il, ls_holder_pair);
        }

        // ArrayCopyFnHolderOverlapBackward(int x): Array.Copy(a, 2, a, 0, 4) -> 672
        U32 m_holder_ov_bwd = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 8); op_tok(il, 0x8d, td_holder); il.push_back(0x0a);
            emit_set_holder(il, 0x06, 2, m_triple);
            emit_set_holder(il, 0x06, 3, m_twice);
            emit_set_holder(il, 0x06, 4, m_twice);
            il.push_back(0x06); push_i4(il, 2); il.push_back(0x06); push_i4(il, 0); push_i4(il, 4);
            op_tok(il, 0x28, mr_copy5);
            emit_call_holder(il, 0x06, 0); push_i4(il, 10); il.push_back(0x5a);
            emit_call_holder(il, 0x06, 2); il.push_back(0x58); il.push_back(0x2a);
            m_holder_ov_bwd = push_method("ArrayCopyFnHolderOverlapBackward", m_i4_i4, il, ls_holder_pair);
        }

        // ReadOnlySpanTryCopyTo(int x): new ReadOnlySpan<FnHolder>(a).TryCopyTo(new Span<FnHolder>(b)) -> 105
        U32 m_rospan_try = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 100); op_tok(il, 0x8d, td_holder); il.push_back(0x0a);
            emit_set_holder(il, 0x06, 0, m_twice);
            emit_set_holder(il, 0x06, 99, m_triple);
            push_i4(il, 100); op_tok(il, 0x8d, td_holder); il.push_back(0x0b);
            il.push_back(0x06); op_tok(il, 0x73, mr_rospan_h_ctor); il.push_back(0x0c);
            il.push_back(0x12); il.push_back(0x02);
            il.push_back(0x07); op_tok(il, 0x73, mr_span_h_ctor);
            op_tok(il, 0x28, mr_rospan_h_try_copy); il.push_back(0x26);
            emit_call_holder(il, 0x07, 0);
            emit_call_holder(il, 0x07, 99);
            il.push_back(0x58); il.push_back(0x2a);
            m_rospan_try = push_method("ReadOnlySpanTryCopyTo", m_i4_i4, il, ls_rospan_holder_pair);
        }

        // SpanClear1(int x): new Span<FnHolder>(a).Clear(); return a[0].Fn == null ? 1 : 0 -> 1
        U32 m_span_clear1 = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 1); op_tok(il, 0x8d, td_holder); il.push_back(0x0a);
            emit_set_holder(il, 0x06, 0, m_twice);
            il.push_back(0x06); op_tok(il, 0x73, mr_span_h_ctor); il.push_back(0x0c);
            il.push_back(0x12); il.push_back(0x02); op_tok(il, 0x28, mr_span_h_clear);
            il.push_back(0x06); push_i4(il, 0); op_tok(il, 0x8f, td_holder);
            op_tok(il, 0x7b, f_holder_fn);
            push_i4(il, 0); il.push_back(0xe0); il.push_back(0xfe); il.push_back(0x01); // ceq null
            il.push_back(0x2a);
            m_span_clear1 = push_method("SpanClear1", m_i4_i4, il, ls_span_holder_pair);
        }

        // SpanClear100(int x): len=100 -> (a[0].Fn == null) + (a[99].Fn == null) = 2
        U32 m_span_clear100 = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 100); op_tok(il, 0x8d, td_holder); il.push_back(0x0a);
            emit_set_holder(il, 0x06, 0, m_twice);
            emit_set_holder(il, 0x06, 99, m_triple);
            il.push_back(0x06); op_tok(il, 0x73, mr_span_h_ctor); il.push_back(0x0c);
            il.push_back(0x12); il.push_back(0x02); op_tok(il, 0x28, mr_span_h_clear);
            il.push_back(0x06); push_i4(il, 0); op_tok(il, 0x8f, td_holder);
            op_tok(il, 0x7b, f_holder_fn);
            push_i4(il, 0); il.push_back(0xe0); il.push_back(0xfe); il.push_back(0x01);
            il.push_back(0x06); push_i4(il, 99); op_tok(il, 0x8f, td_holder);
            op_tok(il, 0x7b, f_holder_fn);
            push_i4(il, 0); il.push_back(0xe0); il.push_back(0xfe); il.push_back(0x01);
            il.push_back(0x58); il.push_back(0x2a);
            m_span_clear100 = push_method("SpanClear100", m_i4_i4, il, ls_span_holder_pair);
        }

        // SpanClearStackLocal(int x): FnHolder loc; loc.Fn = &Twice; new Span(ref loc).Clear(); loc.Fn == null -> 1
        U32 m_span_clear_local = 0;
        {
            std::vector<std::uint8_t> il;
            il.push_back(0x12); il.push_back(0x00); // ldloca.s 0 (FnHolder)
            op_fe_tok(il, 0x06, m_twice); op_tok(il, 0x7d, f_holder_fn);
            il.push_back(0x12); il.push_back(0x00);
            op_tok(il, 0x73, mr_span_h_ctor_ref); il.push_back(0x0b); // loc1 = Span(ref loc0)
            il.push_back(0x12); il.push_back(0x01); op_tok(il, 0x28, mr_span_h_clear);
            il.push_back(0x12); il.push_back(0x00); op_tok(il, 0x7b, f_holder_fn);
            push_i4(il, 0); il.push_back(0xe0); il.push_back(0xfe); il.push_back(0x01);
            il.push_back(0x2a);
            m_span_clear_local = push_method("SpanClearStackLocal", m_i4_i4, il, ls_span_holder_local);
        }

        // SpanMixedTryCopyTo(int x): new Span<Mixed>(a).TryCopyTo(new Span<Mixed>(b)) -> 145
        U32 m_span_mixed_copy = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 6); op_tok(il, 0x8d, td_mixed); il.push_back(0x0a);
            emit_init_mixed(il, 0, 10, m_twice);
            emit_init_mixed(il, 2, 30, m_triple);
            push_i4(il, 6); op_tok(il, 0x8d, td_mixed); il.push_back(0x0b);
            il.push_back(0x06); op_tok(il, 0x73, mr_span_m_ctor); il.push_back(0x0c);
            il.push_back(0x12); il.push_back(0x02);
            il.push_back(0x07); op_tok(il, 0x73, mr_span_m_ctor);
            op_tok(il, 0x28, mr_span_m_try_copy); il.push_back(0x26);
            emit_read_mixed(il, 0x07, 0);
            emit_read_mixed(il, 0x07, 2);
            il.push_back(0x58); il.push_back(0x2a);
            m_span_mixed_copy = push_method("SpanMixedTryCopyTo", m_i4_i4, il, ls_span_mixed_pair);
        }

        // SpanMixedClear(int x): new Span<Mixed>(a).Clear() -> (Obj==null)+(Fn==null) at 0 & 2 = 4
        U32 m_span_mixed_clear = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 6); op_tok(il, 0x8d, td_mixed); il.push_back(0x0a);
            emit_init_mixed(il, 0, 10, m_twice);
            emit_init_mixed(il, 2, 30, m_triple);
            il.push_back(0x06); op_tok(il, 0x73, mr_span_m_ctor); il.push_back(0x0c);
            il.push_back(0x12); il.push_back(0x02); op_tok(il, 0x28, mr_span_m_clear);
            auto emit_check_cleared = [&](std::int32_t idx) {
                il.push_back(0x06); push_i4(il, idx); op_tok(il, 0x8f, td_mixed);
                op_tok(il, 0x7b, f_mixed_obj); il.push_back(0x14); il.push_back(0xfe); il.push_back(0x01);
                il.push_back(0x06); push_i4(il, idx); op_tok(il, 0x8f, td_mixed);
                op_tok(il, 0x7b, f_mixed_fn); push_i4(il, 0); il.push_back(0xe0);
                il.push_back(0xfe); il.push_back(0x01);
                il.push_back(0x58);
            };
            emit_check_cleared(0);
            emit_check_cleared(2);
            il.push_back(0x58); il.push_back(0x2a);
            m_span_mixed_clear = push_method("SpanMixedClear", m_i4_i4, il, ls_span_mixed_pair);
        }

        // SpanFn24MultiBatch(int x): 24B struct * 700 = 16800 B (>16384 B non-pow2 stride!) -> 105
        U32 m_span_fn24 = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 700); op_tok(il, 0x8d, td_fn24); il.push_back(0x0a);
            il.push_back(0x06); push_i4(il, 0); op_tok(il, 0x8f, td_fn24);
            op_fe_tok(il, 0x06, m_twice); op_tok(il, 0x7d, f_fn24_fn);
            il.push_back(0x06); push_i4(il, 699); op_tok(il, 0x8f, td_fn24);
            op_fe_tok(il, 0x06, m_triple); op_tok(il, 0x7d, f_fn24_fn);
            push_i4(il, 700); op_tok(il, 0x8d, td_fn24); il.push_back(0x0b);
            il.push_back(0x06); op_tok(il, 0x73, mr_span_24_ctor); il.push_back(0x0c);
            il.push_back(0x12); il.push_back(0x02);
            il.push_back(0x07); op_tok(il, 0x73, mr_span_24_ctor);
            op_tok(il, 0x28, mr_span_24_try_copy); il.push_back(0x26);
            il.push_back(0x02);
            il.push_back(0x07); push_i4(il, 0); op_tok(il, 0x8f, td_fn24);
            op_tok(il, 0x7b, f_fn24_fn); op_tok(il, 0x29, ss_calli);
            il.push_back(0x02);
            il.push_back(0x07); push_i4(il, 699); op_tok(il, 0x8f, td_fn24);
            op_tok(il, 0x7b, f_fn24_fn); op_tok(il, 0x29, ss_calli);
            il.push_back(0x58); il.push_back(0x2a);
            m_span_fn24 = push_method("SpanFn24MultiBatch", m_i4_i4, il, ls_span_fn24_pair);
        }

        // === Scope 2B: M29Indirect / MFE06 + negative & tamper controls ===
        // static native int GetAddress() { ldftn Twice; ret; }
        const std::vector<std::uint8_t> m_void_nint = {0x00, 0x00, 0x18};
        U32 m_get_addr = 0;
        {
            std::vector<std::uint8_t> il;
            op_fe_tok(il, 0x06, m_twice); il.push_back(0x2a);
            m_get_addr = push_method("GetAddress", m_void_nint, il, 0);
        }
        // static native int GetSecretAddress() { ldftn SecretHolder.Secret; ret; } (inaccessible!)
        U32 m_get_priv_addr = 0;
        {
            std::vector<std::uint8_t> il;
            op_fe_tok(il, 0x06, m_secret); il.push_back(0x2a);
            m_get_priv_addr = push_method("GetSecretAddress", m_void_nint, il, 0);
        }
        // static native int BadNint() { ldc.i4.1; conv.i; ret; }
        const U32 m_bad_nint = push_method("BadNint", m_void_nint, {0x17, 0xd3, 0x2a}, 0);
        // M29Indirect(int x): ldarg.0; call GetAddress; calli int(int); ret -> 42
        U32 m_m29_indirect = 0;
        {
            std::vector<std::uint8_t> il;
            il.push_back(0x02); op_tok(il, 0x28, m_get_addr); op_tok(il, 0x29, ss_calli); il.push_back(0x2a);
            m_m29_indirect = push_method("M29Indirect", m_i4_i4, il, 0);
        }
        // MFE06(int x): ldftn Twice; pop; ldarg.0; ret -> 21
        U32 m_mfe06 = 0;
        {
            std::vector<std::uint8_t> il;
            op_fe_tok(il, 0x06, m_twice); il.push_back(0x26); il.push_back(0x02); il.push_back(0x2a);
            m_mfe06 = push_method("MFE06", m_i4_i4, il, 0);
        }
        // Negative LeakCast(int x): call GetAddress; conv.i4; ret -> BadImage
        U32 m_leak_cast = 0;
        {
            std::vector<std::uint8_t> il;
            op_tok(il, 0x28, m_get_addr); il.push_back(0x69); il.push_back(0x2a);
            m_leak_cast = push_method("LeakCast", m_i4_i4, il, 0);
        }
        // Negative LeakArith(int x): call GetAddress; ldc.i4.1; conv.i; add; conv.i4; ret -> BadImage
        U32 m_leak_arith = 0;
        {
            std::vector<std::uint8_t> il;
            op_tok(il, 0x28, m_get_addr); il.push_back(0x17); il.push_back(0xd3);
            il.push_back(0x58); il.push_back(0x69); il.push_back(0x2a);
            m_leak_arith = push_method("LeakArith", m_i4_i4, il, 0);
        }
        // Negative Indirect(native int fn): ldc.i4.7; ldarg.0; calli int(int); ret -> BadImage
        U32 m_indirect_neg = 0;
        {
            std::vector<std::uint8_t> il;
            push_i4(il, 7); il.push_back(0x02); op_tok(il, 0x29, ss_calli); il.push_back(0x2a);
            m_indirect_neg = push_method("Indirect", {0x00, 0x01, 0x08, 0x18}, il, 0);
        }
        // Negative Raw(int x): ldarg.0; ldc.i4.1; conv.i; calli int(int); ret -> BadImage
        U32 m_raw_neg = 0;
        {
            std::vector<std::uint8_t> il;
            il.push_back(0x02); il.push_back(0x17); il.push_back(0xd3);
            op_tok(il, 0x29, ss_calli); il.push_back(0x2a);
            m_raw_neg = push_method("Raw", m_i4_i4, il, 0);
        }
        // Negative Erased(int x): ldarg.0; conv.i8; call GetAddress; calli long(long); conv.i4; ret -> BadImage
        U32 m_erased_neg = 0;
        {
            std::vector<std::uint8_t> il;
            il.push_back(0x02); il.push_back(0x6a); op_tok(il, 0x28, m_get_addr);
            op_tok(il, 0x29, ss_calli_i64); il.push_back(0x69); il.push_back(0x2a);
            m_erased_neg = push_method("Erased", m_i4_i4, il, 0);
        }
        // Negative CallBadNint(int x): call BadNint; conv.i4; ret (used to tamper site.result -> Kind::Function)
        U32 m_call_bad_nint = 0;
        {
            std::vector<std::uint8_t> il;
            op_tok(il, 0x28, m_bad_nint); il.push_back(0x69); il.push_back(0x2a);
            m_call_bad_nint = push_method("CallBadNint", m_i4_i4, il, 0);
        }
        // Negative CallSecretProducer(int x): ldarg.0; call GetSecretAddress; calli int(int); ret -> BadImage
        U32 m_call_priv_prod = 0;
        {
            std::vector<std::uint8_t> il;
            il.push_back(0x02); op_tok(il, 0x28, m_get_priv_addr); op_tok(il, 0x29, ss_calli); il.push_back(0x2a);
            m_call_priv_prod = push_method("CallSecretProducer", m_i4_i4, il, 0);
        }

        // === Stage 11.2B (#984 DEFECT-W11-1 / W11-2 / W11-3) Security Regression Methods ===
        struct GenericParamRow { std::uint16_t number, flags, owner, name; };
        std::vector<GenericParamRow> generic_params;
        auto add_gp_method = [&](U32 method_tok, const char* gp_name) {
            const auto row = static_cast<std::uint16_t>(method_tok & 0x00ffffffu);
            generic_params.push_back({0u, 0u, static_cast<std::uint16_t>((row << 1) | 1u), add_str(gp_name)});
        };
        // GenTarget<T>(T x) { return x; }
        const U32 m_gen_target = push_method("GenTarget", {0x10, 0x01, 0x01, 0x1e, 0x00, 0x1e, 0x00}, {0x02, 0x2a}, 0);
        add_gp_method(m_gen_target, "T");
        const U32 ms_gen_target_i32 = add_ms(m_gen_target, {0x0a, 0x01, 0x08});
        const U32 ms_gen_target_mvar0 = add_ms(m_gen_target, {0x0a, 0x01, 0x1e, 0x00});
        // GetGenTargetIntAddr() { ldftn GenTarget<int>; ret; } (0x2b MethodSpec in non-generic producer)
        U32 m_get_gen_int_addr = 0;
        {
            std::vector<std::uint8_t> il;
            op_fe_tok(il, 0x06, ms_gen_target_i32); il.push_back(0x2a);
            m_get_gen_int_addr = push_method("GetGenTargetIntAddr", m_void_nint, il, 0);
        }
        // GetGenAddr<T>() { ldftn GenTarget<T>; ret; } (generic producer)
        U32 m_get_gen_addr = 0;
        {
            std::vector<std::uint8_t> il;
            op_fe_tok(il, 0x06, ms_gen_target_mvar0); il.push_back(0x2a);
            m_get_gen_addr = push_method("GetGenAddr", {0x10, 0x01, 0x00, 0x18}, il, 0);
            add_gp_method(m_get_gen_addr, "T");
        }
        const U32 ms_get_gen_addr_i32 = add_ms(m_get_gen_addr, {0x0a, 0x01, 0x08});
        // GetGetAddress() { ldftn GetAddress; ret; } (chained producer -> DEFECT-W11-1 Exploit 3)
        U32 m_get_get_addr = 0;
        {
            std::vector<std::uint8_t> il;
            op_fe_tok(il, 0x06, m_get_addr); il.push_back(0x2a);
            m_get_get_addr = push_method("GetGetAddress", m_void_nint, il, 0);
        }
        // Exploit1_LeakViaFnPtrOfProducer: call GetAddress + calli, THEN ldftn GetAddress; calli nint(); conv.i4
        U32 m_exp1_fnptr = 0;
        {
            std::vector<std::uint8_t> il;
            il.push_back(0x02); op_tok(il, 0x28, m_get_addr); op_tok(il, 0x29, ss_calli); il.push_back(0x26);
            op_fe_tok(il, 0x06, m_get_addr); op_tok(il, 0x29, ss_calli_void_nint); il.push_back(0x69); il.push_back(0x2a);
            m_exp1_fnptr = push_method("Exploit1_LeakViaFnPtrOfProducer", m_i4_i4, il, 0);
        }
        // Exploit2_LeakViaDelegateOfProducer: call GetAddress + calli, THEN new Func<nint>(GetAddress).Invoke(); conv.i4
        U32 m_exp2_del = 0;
        {
            std::vector<std::uint8_t> il;
            il.push_back(0x02); op_tok(il, 0x28, m_get_addr); op_tok(il, 0x29, ss_calli); il.push_back(0x26);
            il.push_back(0x14); op_fe_tok(il, 0x06, m_get_addr); op_tok(il, 0x73, mr_func_nint_ctor);
            op_tok(il, 0x6f, mr_func_nint_invoke); il.push_back(0x69); il.push_back(0x2a);
            m_exp2_del = push_method("Exploit2_LeakViaDelegateOfProducer", m_i4_i4, il, 0);
        }
        // Exploit3_LeakViaProducerOfProducer: call GetGetAddress; calli nint(); conv.i4
        U32 m_exp3_chain = 0;
        {
            std::vector<std::uint8_t> il;
            op_tok(il, 0x28, m_get_get_addr); op_tok(il, 0x29, ss_calli_void_nint); il.push_back(0x69); il.push_back(0x2a);
            m_exp3_chain = push_method("Exploit3_LeakViaProducerOfProducer", m_i4_i4, il, 0);
        }
        // Exploit4_LeakViaFnPtrReverseOrder: ldftn GetAddress; calli nint() BEFORE call GetAddress
        U32 m_exp4_rev = 0;
        {
            std::vector<std::uint8_t> il;
            op_fe_tok(il, 0x06, m_get_addr); op_tok(il, 0x29, ss_calli_void_nint); il.push_back(0x69);
            il.push_back(0x02); op_tok(il, 0x28, m_get_addr); op_tok(il, 0x29, ss_calli);
            il.push_back(0x58); il.push_back(0x2a);
            m_exp4_rev = push_method("Exploit4_LeakViaFnPtrReverseOrder", m_i4_i4, il, 0);
        }
        // Exploit14_LeakViaFnPtrOfGenProducer: call GetGenAddr<int> + ldftn GetGenAddr<int>; calli nint()
        U32 m_exp14_gen = 0;
        {
            std::vector<std::uint8_t> il;
            il.push_back(0x02); op_tok(il, 0x28, ms_get_gen_addr_i32); op_tok(il, 0x29, ss_calli); il.push_back(0x26);
            op_fe_tok(il, 0x06, ms_get_gen_addr_i32); op_tok(il, 0x29, ss_calli_void_nint); il.push_back(0x69); il.push_back(0x2a);
            m_exp14_gen = push_method("Exploit14_LeakViaFnPtrOfGenProducer", m_i4_i4, il, 0);
        }
        // DEFECT-W11-3: VARARG (0x05) static targets + producer
        const std::vector<std::uint8_t> m_vararg_i4_i4 = {0x05, 0x01, 0x08, 0x08};
        const U32 m_vararg_target = push_method("VarArgTarget", m_vararg_i4_i4, {0x02, 0x18, 0x5a, 0x2a}, 0);
        const U32 m_vararg_arglist = push_method("VarArgArglist", m_vararg_i4_i4, {0xfe, 0x00, 0x26, 0x02, 0x2a}, 0);
        U32 m_get_vararg_addr = 0;
        {
            std::vector<std::uint8_t> il;
            op_fe_tok(il, 0x06, m_vararg_target); il.push_back(0x2a);
            m_get_vararg_addr = push_method("GetVarArgAddr", m_void_nint, il, 0);
        }
        U32 m_exp6_vararg_direct = 0;
        {
            std::vector<std::uint8_t> il;
            il.push_back(0x02); op_fe_tok(il, 0x06, m_vararg_target); op_tok(il, 0x29, ss_calli); il.push_back(0x2a);
            m_exp6_vararg_direct = push_method("Exploit6_VarArgTargetDirect", m_i4_i4, il, 0);
        }
        U32 m_exp7_vararg_prod = 0;
        {
            std::vector<std::uint8_t> il;
            il.push_back(0x02); op_tok(il, 0x28, m_get_vararg_addr); op_tok(il, 0x29, ss_calli); il.push_back(0x2a);
            m_exp7_vararg_prod = push_method("Exploit7_VarArgTargetViaProducer", m_i4_i4, il, 0);
        }
        U32 m_exp8_vararg_arglist = 0;
        {
            std::vector<std::uint8_t> il;
            il.push_back(0x02); op_fe_tok(il, 0x06, m_vararg_arglist); op_tok(il, 0x29, ss_calli); il.push_back(0x2a);
            m_exp8_vararg_arglist = push_method("Exploit8_VarArgArglistDirect", m_i4_i4, il, 0);
        }

        check(body_bytes.size() <= 0x1780u, "ArrayCopyAssembly bodies overflow");

        std::vector<std::uint8_t> md;
        auto put = [&](U32 pos, U32 val, U32 w = 4) {
            for (U32 i = 0; i < w; ++i) md[pos + i] = static_cast<std::uint8_t>(val >> (8u * i));
        };
        auto app = [&](U32 val, U32 w = 4) {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + w);
            put(pos, val, w);
        };
        auto app64 = [&](std::uint64_t val) {
            app(static_cast<U32>(val), 4);
            app(static_cast<U32>(val >> 32), 4);
        };
        auto align4 = [&] { while (md.size() % 4 != 0) md.push_back(0); };

        md.resize(28, 0);
        put(0, 0x424a5342u); put(4, 1, 2); put(6, 1, 2); put(12, 8);
        md[16] = 'v'; md[17] = '4'; md[18] = '.'; md[19] = '0';
        put(26, 5, 2);
        auto add_stream = [&](const char* name) -> U32 {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + 8, 0);
            while (*name) md.push_back(static_cast<std::uint8_t>(*name++));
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
        app(0, 4); app(0x01000002u, 4);
        constexpr std::uint64_t valid_mask =
            (std::uint64_t{1} << 0) | (std::uint64_t{1} << 1) | (std::uint64_t{1} << 2) |
            (std::uint64_t{1} << 4) | (std::uint64_t{1} << 6) | (std::uint64_t{1} << 10) |
            (std::uint64_t{1} << 17) | (std::uint64_t{1} << 27) |
            (std::uint64_t{1} << 32) | (std::uint64_t{1} << 35) |
            (std::uint64_t{1} << 42) | (std::uint64_t{1} << 43);
        app64(valid_mask); app64(0);
        app(1);
        app(static_cast<U32>(type_refs.size()));
        app(static_cast<U32>(types_tbl.size()));
        app(static_cast<U32>(fields.size()));
        app(static_cast<U32>(methods.size()));
        app(static_cast<U32>(member_refs.size()));
        app(static_cast<U32>(stand_alone_sigs.size()));
        app(static_cast<U32>(type_specs.size()));
        app(1);
        app(1);
        app(static_cast<U32>(generic_params.size()));
        app(static_cast<U32>(method_specs.size()));

        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        for (const auto& r : type_refs) { app(r.scope, 2); app(r.name, 2); app(r.ns, 2); }
        for (const auto& r : types_tbl) {
            app(r.flags, 4); app(r.name, 2); app(r.ns, 2); app(r.ext, 2); app(r.fl, 2); app(r.ml, 2);
        }
        for (const auto& r : fields) { app(r.flags, 2); app(r.name, 2); app(r.sig, 2); }
        for (const auto& r : methods) {
            app(r.rva, 4); app(r.impl, 2); app(r.flags, 2); app(r.name, 2); app(r.sig, 2); app(1, 2);
        }
        for (const auto& r : member_refs) { app(r.parent, 2); app(r.name, 2); app(r.sig, 2); }
        for (const auto s : stand_alone_sigs) { app(s, 2); }
        for (const auto s : type_specs) { app(s, 2); }
        app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
        app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
        app(c_maj, 2); app(c_min, 2); app(c_bld, 2); app(c_rev, 2);
        app(0, 4); app(c_pkt, 2); app(s_core, 2); app(0, 2); app(0, 2);
        for (const auto& r : generic_params) { app(r.number, 2); app(r.flags, 2); app(r.owner, 2); app(r.name, 2); }
        for (const auto& r : method_specs) { app(r.method, 2); app(r.inst, 2); }
        close_stream(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close_stream(h_str, str_start);
        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close_stream(h_blb, blb_start);
        const U32 guid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<std::uint8_t>(0x51u + i));
        close_stream(h_gds, guid_start);
        const U32 us_start = static_cast<U32>(md.size());
        md.push_back(0);
        close_stream(h_us, us_start);

        check(md.size() <= 0x2400u, "ArrayCopyAssembly metadata overflow");
        std::vector<std::uint8_t> pe(0x4200u, 0);
        auto wpe = [&](U32 off, U32 val, U32 w = 4) {
            for (U32 i = 0; i < w; ++i) pe[off + i] = static_cast<std::uint8_t>(val >> (8u * i));
        };
        wpe(0, 0x5a4du, 2); wpe(60, 0x80u, 4); wpe(0x80, 0x4550u, 4);
        wpe(0x84, 0x014cu, 2); wpe(0x86, 1, 2); wpe(0x94, 224, 2); wpe(0x96, 0x2002u, 2);
        constexpr U32 opt = 0x98;
        wpe(opt + 0, 0x010bu, 2); wpe(opt + 32, 0x2000u, 4); wpe(opt + 36, 0x0200u, 4);
        wpe(opt + 56, 0x6000u, 4); wpe(opt + 60, 0x0200u, 4); wpe(opt + 92, 16, 4);
        wpe(opt + 96 + 14 * 8, 0x2000u, 4); wpe(opt + 96 + 14 * 8 + 4, 72, 4);
        constexpr U32 sec = opt + 224;
        std::memcpy(pe.data() + sec, ".text", 5);
        wpe(sec + 8, 0x4000u, 4); wpe(sec + 12, 0x2000u, 4); wpe(sec + 16, 0x4000u, 4);
        wpe(sec + 20, 0x0200u, 4); wpe(sec + 36, 0x60000020u, 4);
        constexpr U32 cli = 0x200;
        wpe(cli + 0, 72, 4); wpe(cli + 4, 2, 2); wpe(cli + 6, 5, 2);
        wpe(cli + 8, 0x3800u, 4); wpe(cli + 12, static_cast<U32>(md.size()), 4); wpe(cli + 16, 1, 4);
        std::memcpy(pe.data() + 0x280u, body_bytes.data(), body_bytes.size());
        std::memcpy(pe.data() + 0x1a00u, md.data(), md.size());

        const metadata::CliImage copy_img(Bytes{pe.data(), static_cast<U32>(pe.size())});
        const types::BindingScope copy_scope({&copy_img, &core.image(), &runtime.image()},
                                             {&core, &runtime});
        types::InstantiationTable copy_table(copy_scope);
        types::LayoutTable copy_layouts(copy_table, types::LayoutTarget{8, 8});

        // Verify ArrayContainsReferences vs ContainsReferences query separation on FnHolder.
        const auto m_twice_id = copy_table.entry_values({0, m_twice});
        const auto holder_tid = copy_table.bind_type(m_twice_id, td_holder);
        check(!bcl::net10::query_layout(copy_table, copy_layouts, holder_tid).contains_references &&
              copy_layouts.storage(holder_tid).contains_functions(),
              "FnHolder query_layout.contains_references stays honest false while contains_functions is true");

        auto run_copy_case = [&](const char* label, U32 method_tok, std::int32_t expected, bool gc_stress) {
            try {
                const auto entry = copy_table.entry_values({0, method_tok});
                const auto plan = prepare::plan_managed(copy_table, entry);
                vm::StaticState statics;
                const auto program = runtime::compile_calls(plan, statics);
                vm::ManagedHeap m_heap(copy_table, copy_layouts, 16u << 20, 4096);
                runtime::ManagedServices svc{copy_table, copy_layouts, m_heap, gc_stress};
                interp::Execution exec{500000};
                const std::int32_t arg = 21;
                const auto got = runtime::invoke_calls(program, statics, &arg, 1, exec, {}, nullptr, &svc);
                if (got != expected) {
                    std::fprintf(stderr, "fnptr_aot_test FAILED (%s, gc_stress=%d): expected %d, got %d\n",
                                 label, gc_stress ? 1 : 0, expected, got);
                    std::exit(1);
                }
            } catch (const Failure& f) {
                std::fprintf(stderr, "fnptr_aot_test FAILED (%s, gc_stress=%d): Failure(%d) %s offset=%u token=%08x\n",
                             label, gc_stress ? 1 : 0, static_cast<int>(f.code), f.reason,
                             static_cast<unsigned>(f.il_offset), static_cast<unsigned>(f.token));
                std::exit(1);
            }
        };

        for (const bool stress : {false, true}) {
            run_copy_case("ArrayCopySameSig", m_copy_same1, 42, stress);
            run_copy_case("ArrayCopySameSigLarge", m_copy_large, 105, stress);
            run_copy_case("ArrayCopyOverlapForward", m_copy_ov_fwd, 483, stress);
            run_copy_case("ArrayCopyOverlapBackward", m_copy_ov_bwd, 672, stress);
            run_copy_case("ArrayCopySameFnHolder", m_copy_holder, 42, stress);
            run_copy_case("ArrayCopyMixed", m_copy_mixed, 145, stress);
            run_copy_case("ArrayCopyMixedOverlapForward", m_copy_mixed_fwd, 145, stress);
            run_copy_case("ArrayCopyMixedOverlapBackward", m_copy_mixed_bwd, 145, stress);
            run_copy_case("IsRefOrContainsRefsFnHolder", m_is_ref_holder, 0, stress);
        }

        // Negative controls: ArrayCopyDiffSig & ArrayCopyFnToLong fail closed at prepare time (0 steps).
        expect_error("ArrayCopyDiffSig rejected at prepare time", Error::Unsupported, [&] {
            (void)prepare::plan_managed(copy_table, copy_table.entry_values({0, m_copy_diff_sig}));
        });
        expect_error("ArrayCopyFnToLong rejected at prepare time", Error::Unsupported, [&] {
            (void)prepare::plan_managed(copy_table, copy_table.entry_values({0, m_copy_fn_long}));
        });

        // 7. Wave 11 Stage 11.1A/B unit + E2E checks:
        //    (a) Direct proven_function_producer & bind_zero_window / bind_byte_clear checks.
        const auto harness_tid = copy_table.method(m_twice_id).owner;
        const auto get_addr_id = copy_table.declared_method(harness_tid, m_get_addr);
        const auto get_priv_id = copy_table.declared_method(harness_tid, m_get_priv_addr);
        const auto bad_nint_id = copy_table.declared_method(harness_tid, m_bad_nint);
        const auto prod = prepare::proven_function_producer(copy_table, get_addr_id);
        const auto copy_i32 = copy_table.primitive(0x08);
        const auto copy_sig_i32 = copy_table.function_pointer(copy_i32, {copy_i32});
        check(prod.has_value() && prod->target == m_twice_id && prod->signature == copy_sig_i32,
              "proven_function_producer proves static ldftn;ret helper");
        check(!prepare::proven_function_producer(copy_table, m_twice_id).has_value(),
              "proven_function_producer rejects non-native-int method");
        check(!prepare::proven_function_producer(copy_table, bad_nint_id).has_value(),
              "proven_function_producer rejects non-ldftn native-int method");
        check(!prepare::proven_function_producer(copy_table, get_priv_id).has_value(),
              "proven_function_producer rejects inaccessible private target");

        // bind_zero_window accepts FnHolder -> IntPtr; bind_byte_clear rejects FnHolder -> byte.
        {
            const auto core_idx = *copy_scope.core_library();
            const auto unsafe_def = copy_scope.find_type(core_idx, "System.Runtime.CompilerServices", "Unsafe");
            const auto& core_img = core.image();
            const auto& core_tbl = core_img.tables();
            const U32 u_first = core_tbl.column(unsafe_def.token, 5);
            const U32 u_end = (unsafe_def.token & 0x00ffffffu) == core_tbl.rows(2)
                ? core_tbl.rows(6) + 1 : core_tbl.column(unsafe_def.token + 1, 5);
            U32 unsafe_as_2_tok = 0;
            for (U32 row = u_first; row < u_end; ++row) {
                const U32 tok = 0x06000000u | row;
                const auto minfo = core_img.method(tok);
                if (minfo.name == "As" && minfo.signature.size >= 2 &&
                    minfo.signature.data[0] == 0x10u && minfo.signature.data[1] == 0x02u) {
                    unsafe_as_2_tok = tok;
                    break;
                }
            }
            check(unsafe_as_2_tok != 0, "Unsafe.As<TFrom,TTo> lookup");
            const auto unsafe_owner = copy_table.bind_type_in(copy_table.core_type("Object"), unsafe_def.token);
            const auto nint_tid = copy_table.primitive(0x18);
            const auto byte_tid = copy_table.primitive(0x05);
            ManagedBinding zw_b{};
            zw_b.symbol = copy_table.instantiate_method(unsafe_owner, unsafe_as_2_tok, {holder_tid, nint_tid});
            zw_b.parameters = {{Kind::ByRef, holder_tid}};
            zw_b.value = {Kind::ByRef, nint_tid};
            check(bcl::net10::bind_zero_window(copy_table, copy_layouts, zw_b) &&
                  zw_b.service == static_cast<U32>(bcl::net10::Service::StageZeroWindow),
                  "bind_zero_window accepts FnHolder -> IntPtr");
            ManagedBinding bc_b{};
            bc_b.symbol = copy_table.instantiate_method(unsafe_owner, unsafe_as_2_tok, {holder_tid, byte_tid});
            bc_b.parameters = {{Kind::ByRef, holder_tid}};
            bc_b.value = {Kind::ByRef, byte_tid};
            U32 rem = 100000u;
            const auto span_tid = copy_table.bind_type(m_twice_id, ts_span_holder);
            const auto span_clear_id = copy_table.declared_method(span_tid, 0x06001e84u);
            check(!bcl::net10::bind_byte_clear(copy_table, copy_layouts, span_clear_id, bc_b, 0x33u, rem),
                  "bind_byte_clear rejects FnHolder -> byte");
        }

        //    (b) REG-W10C-2 E2E: Span<FnHolder>.TryCopyTo/Clear, ReadOnlySpan, Mixed, Fn24,
        //        plus plan-level proof that Buffer.Memmove<FnHolder> routes to BulkMoveWithWriteBarrier
        //        and Span<FnHolder>.Clear routes to StageZeroWindow + ClearWithReferences!
        {
            const auto copy_plan = prepare::plan_managed(copy_table, copy_table.entry_values({0, m_span_copy100}));
            bool saw_move_refs = false;
            bool saw_move_bytes = false;
            for (const auto& m : copy_plan.methods) {
                for (const auto& s : m.checked.sites) {
                    if (s.binding.service == static_cast<U32>(bcl::net10::Service::MoveReferences)) {
                        saw_move_refs = true;
                    }
                    if (s.binding.service == static_cast<U32>(bcl::net10::Service::MoveBytes)) {
                        saw_move_bytes = true;
                    }
                }
            }
            check(saw_move_refs && !saw_move_bytes,
                  "Span<FnHolder>.TryCopyTo must route through MoveReferences, never MoveBytes");

            const auto clear_plan = prepare::plan_managed(copy_table, copy_table.entry_values({0, m_span_clear100}));
            bool saw_stage_zero = false;
            bool saw_clear_refs = false;
            bool saw_clear_bytes = false;
            for (const auto& m : clear_plan.methods) {
                const auto nm = copy_scope.image(m.definition.image).method(m.definition.token).name;
                if (nm == "ClearWithReferences") saw_clear_refs = true;
                if (nm == "ClearWithoutReferences") saw_clear_bytes = true;
                for (const auto& s : m.checked.sites) {
                    if (s.binding.service == static_cast<U32>(bcl::net10::Service::StageZeroWindow)) {
                        saw_stage_zero = true;
                    }
                }
            }
            check(saw_stage_zero && saw_clear_refs && !saw_clear_bytes,
                  "Span<FnHolder>.Clear must route through StageZeroWindow + ClearWithReferences");
        }
        for (const bool stress : {false, true}) {
            run_copy_case("SpanTryCopyTo1", m_span_try1, 42, stress);
            run_copy_case("SpanTryCopyTo100", m_span_copy100, 106, stress);
            run_copy_case("SpanTryCopyTo2500", m_span_try2500, 105, stress);
            run_copy_case("SpanOverlapSelf", m_span_ov_self, 105, stress);
            run_copy_case("ArrayCopyFnHolderOverlapForward", m_holder_ov_fwd, 483, stress);
            run_copy_case("ArrayCopyFnHolderOverlapBackward", m_holder_ov_bwd, 672, stress);
            run_copy_case("ReadOnlySpanTryCopyTo", m_rospan_try, 105, stress);
            run_copy_case("SpanClear1", m_span_clear1, 1, stress);
            run_copy_case("SpanClear100", m_span_clear100, 2, stress);
            run_copy_case("SpanClearStackLocal", m_span_clear_local, 1, stress);
            run_copy_case("SpanMixedTryCopyTo", m_span_mixed_copy, 145, stress);
            run_copy_case("SpanMixedClear", m_span_mixed_clear, 4, stress);
            run_copy_case("SpanFn24MultiBatch", m_span_fn24, 105, stress);
        }

        //    (c) Scope 2B E2E: M29Indirect & MFE06 + NCP1 + negative & tamper controls.
        for (const bool stress : {false, true}) {
            run_copy_case("M29Indirect", m_m29_indirect, 42, stress);
            run_copy_case("MFE06", m_mfe06, 21, stress);
        }
        {
            constexpr U32 kNcp1Magic = 0x4e435031u;
            const auto m29_plan = prepare::plan_managed(copy_table, copy_table.entry_values({0, m_m29_indirect}));
            const auto m29_proof = aot::describe_mixed(m29_plan, copy_table, aot::win_x64);
            check(std::find(m29_proof.words.begin(), m29_proof.words.end(), kNcp1Magic) !=
                  m29_proof.words.end(), "M29Indirect emits NCP1 trailer");
        }
        expect_error("GetAddress root entry rejected", Error::BadImage, [&] {
            (void)prepare::plan_managed(copy_table, get_addr_id);
        });
        expect_error("LeakCast (int)GetAddress() rejected", Error::BadImage, [&] {
            (void)prepare::plan_managed(copy_table, copy_table.entry_values({0, m_leak_cast}));
        });
        expect_error("LeakArith GetAddress()+1 rejected", Error::BadImage, [&] {
            (void)prepare::plan_managed(copy_table, copy_table.entry_values({0, m_leak_arith}));
        });
        expect_error("Indirect(nint) rejected", Error::BadImage, [&] {
            (void)prepare::plan_managed(copy_table, copy_table.declared_method(harness_tid, m_indirect_neg));
        });
        expect_error("Raw(int) rejected", Error::BadImage, [&] {
            (void)prepare::plan_managed(copy_table, copy_table.entry_values({0, m_raw_neg}));
        });
        expect_error("Erased GetAddress -> calli long(long) rejected", Error::BadImage, [&] {
            (void)prepare::plan_managed(copy_table, copy_table.entry_values({0, m_erased_neg}));
        });
        expect_error("CallSecretProducer inaccessible target rejected", Error::BadImage, [&] {
            (void)prepare::plan_managed(copy_table, copy_table.entry_values({0, m_call_priv_prod}));
        });
        // Anti-tamper: forging Call BadNint's site.result to Kind::Function must fail compile_calls.
        {
            auto forged = prepare::plan_managed(copy_table, copy_table.entry_values({0, m_call_bad_nint}));
            bool mutated = false;
            for (auto& m : forged.methods) {
                for (auto& s : m.checked.sites) {
                    if (s.op == ManagedOp::Call && s.binding.symbol == bad_nint_id) {
                        s.result = {Kind::Function, copy_sig_i32};
                        s.binding.value = {Kind::Function, copy_sig_i32};
                        mutated = true;
                    }
                }
            }
            check(mutated, "found BadNint call site to tamper");
            vm::StaticState bad_statics;
            expect_error("compile_calls rejects forged CallPlan native-int function producer",
                         Error::BadImage, [&] {
                (void)runtime::compile_calls(forged, bad_statics);
            });
        }

        //    (d) Stage 11.2B (#984) Security Regressions: DEFECT-W11-1, W11-2, W11-3.
        {
            auto expect_rejected = [&](const char* label, U32 tok) {
                bool threw = false;
                try {
                    (void)prepare::plan_managed(copy_table, copy_table.entry_values({0, tok}));
                } catch (const Failure& f) {
                    threw = (f.code == Error::Unsupported || f.code == Error::BadImage);
                }
                check(threw, label);
            };
            // DEFECT-W11-1: all 5 dual-mode MethodId leak exploits rejected at prepare time!
            expect_rejected("DEFECT-W11-1 Exploit1 (ldftn GetAddress; calli) rejected", m_exp1_fnptr);
            expect_rejected("DEFECT-W11-1 Exploit2 (Func<nint>(GetAddress)) rejected", m_exp2_del);
            expect_rejected("DEFECT-W11-1 Exploit3 (chained producer) rejected", m_exp3_chain);
            expect_rejected("DEFECT-W11-1 Exploit4 (reverse order ldftn before call) rejected", m_exp4_rev);
            expect_rejected("DEFECT-W11-1 Exploit14 (generic producer) rejected", m_exp14_gen);

            // DEFECT-W11-2a: generic 0x2b MethodSpec producer rejected by both prover and const validator.
            const auto get_gen_int_id = copy_table.declared_method(harness_tid, m_get_gen_int_addr);
            const auto gen_target_i32_id = copy_table.instantiate_method(harness_tid, m_gen_target, {copy_i32});
            check(!prepare::proven_function_producer(copy_table, get_gen_int_id).has_value(),
                  "DEFECT-W11-2a proven_function_producer rejects 0x2b MethodSpec target");
            check(!prepare::valid_function_producer(copy_table, get_gen_int_id, gen_target_i32_id, copy_sig_i32),
                  "DEFECT-W11-2a valid_function_producer rejects 0x2b MethodSpec target");

            // DEFECT-W11-3: VARARG targets rejected both direct and via producer, plus valid_function_producer.
            const auto get_vararg_id = copy_table.declared_method(harness_tid, m_get_vararg_addr);
            const auto vararg_id = copy_table.declared_method(harness_tid, m_vararg_target);
            check(!prepare::proven_function_producer(copy_table, get_vararg_id).has_value(),
                  "DEFECT-W11-3 proven_function_producer rejects VARARG target");
            check(!prepare::valid_function_producer(copy_table, get_vararg_id, vararg_id, copy_sig_i32),
                  "DEFECT-W11-3 valid_function_producer rejects VARARG target");
            expect_rejected("DEFECT-W11-3 Exploit6 (direct ldftn VARARG) rejected", m_exp6_vararg_direct);
            expect_rejected("DEFECT-W11-3 Exploit7 (producer -> VARARG) rejected", m_exp7_vararg_prod);
            expect_rejected("DEFECT-W11-3 Exploit8 (direct ldftn VARARG arglist) rejected", m_exp8_vararg_arglist);

            // DEFECT-W11-1 + W11-2b publication-time tamper controls in compile_calls!
            const auto clean_m29 = prepare::plan_managed(copy_table, copy_table.entry_values({0, m_m29_indirect}));
            const auto nint_tid = copy_table.primitive(0x18);
            // Tamper 1A: downgrade Call GetAddress site.result back to NativeInt -> rejected!
            {
                auto t1a = clean_m29;
                bool hit = false;
                for (auto& m : t1a.methods) {
                    for (auto& s : m.checked.sites) {
                        if (s.op == ManagedOp::Call && s.binding.symbol == get_addr_id) {
                            s.result = {Kind::NativeInt, nint_tid};
                            s.binding.value = {Kind::NativeInt, nint_tid};
                            hit = true;
                        }
                    }
                }
                check(hit, "Tamper 1A mutated GetAddress call site");
                vm::StaticState st;
                expect_error("DEFECT-W11-1 Tamper 1A: compile_calls rejects NativeInt Call to promoted producer",
                             Error::BadImage, [&] { (void)runtime::compile_calls(t1a, st); });
            }
            // Tamper 1B: inject promoted GetAddress into dispatch function_targets -> rejected!
            {
                auto t1b = clean_m29;
                const auto void_nint_sig = copy_table.function_pointer(nint_tid, {});
                t1b.dispatch.include_function(void_nint_sig, get_addr_id);
                vm::StaticState st;
                expect_error("DEFECT-W11-1 Tamper 1B: compile_calls rejects promoted producer in function_targets",
                             Error::BadImage, [&] { (void)runtime::compile_calls(t1b, st); });
            }
            // Tamper 2B: corrupt promoted GetAddress CheckedMethod body (dead LoadFunction + ConstI64) -> rejected!
            {
                auto t2b = clean_m29;
                bool hit = false;
                for (auto& m : t2b.methods) {
                    if (m.id == get_addr_id) {
                        m.checked.instructions.insert(
                            m.checked.instructions.begin() + 1,
                            ir::Instruction{ir::Op::ConstI64, 0u, 99u, 0u, 1u});
                        m.checked.blocks[0].count = static_cast<U32>(m.checked.instructions.size());
                        hit = true;
                    }
                }
                check(hit, "Tamper 2B injected ConstI64 into GetAddress CheckedMethod");
                vm::StaticState st;
                expect_error("DEFECT-W11-2b Tamper 2B: compile_calls rejects tampered producer CheckedMethod body",
                             Error::BadImage, [&] { (void)runtime::compile_calls(t2b, st); });
            }
            // Tamper 2B-2: mismatch LoadFunction site.result vs caller site.result -> rejected!
            {
                auto t2b2 = clean_m29;
                const auto copy_i64 = copy_table.primitive(0x0a);
                const auto copy_sig_i64 = copy_table.function_pointer(copy_i64, {copy_i64});
                bool hit = false;
                for (auto& m : t2b2.methods) {
                    if (m.id == get_addr_id) {
                        m.checked.sites[0].result = {Kind::Function, copy_sig_i64};
                        m.checked.sites[0].binding.value = {Kind::Function, copy_sig_i64};
                        hit = true;
                    }
                }
                check(hit, "Tamper 2B-2 mutated GetAddress LoadFunction signature");
                vm::StaticState st;
                expect_error("DEFECT-W11-2b Tamper 2B-2: compile_calls rejects mismatched LoadFunction signature",
                             Error::BadImage, [&] { (void)runtime::compile_calls(t2b2, st); });
            }
        }
    }
}
#endif

}  // namespace

int main(int argc, char** argv) {
    (void)argv;
    try {
        test_transfer_fnptr();
        test_layout_block_move_fnptr();
        test_verify_zero_fnptr();
        test_dispatch_plan_fnptr();
#ifndef __EMSCRIPTEN__
        if (argc == 3) {
            test_layout_driver_and_aot(argv[1], argv[2]);
            std::puts("First-class 0x1b transfer, layout, block/move, verify, dispatch, driver, and AOT NCP1 checks passed");
            return 0;
        }
#endif
        check(argc == 1, "expected 0 args or <CalliCases.dll> <framework_dir>");
        std::puts("First-class 0x1b transfer, layout, block/move, verify, and dispatch checks passed");
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "fnptr_aot_test unexpected Failure(%d): %s offset=%u token=%08x\n",
                     static_cast<int>(failure.code), failure.reason,
                     static_cast<unsigned>(failure.il_offset), static_cast<unsigned>(failure.token));
    } catch (const std::exception& error) {
        std::fprintf(stderr, "fnptr_aot_test unexpected exception: %s\n", error.what());
    }
    return 1;
}
