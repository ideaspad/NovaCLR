#include "bcl/net10/bit_cast.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/read_view.h"
#include "il/borrow.h"
#include "il/verify.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/call_stack.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr;
using bcl::net10::Service;
using U32 = std::uint32_t;
using Buffer = std::vector<std::uint8_t>;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Buffer read_bytes(const char* path) {
    std::ifstream file(path, std::ios::binary);
    check(file.good(), "cannot open fixture");
    return Buffer(std::istreambuf_iterator<char>(file), {});
}

Bytes view(const Buffer& bytes) {
    return {bytes.data(), static_cast<U32>(bytes.size())};
}

template<class Action>
void expect_failure(Action action, Error expected = Error::Unsupported) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code != expected) {
            throw std::runtime_error(std::string("unexpected failure code: ") + failure.reason);
        }
        return;
    }
    throw std::runtime_error("expected failure but succeeded");
}

template<class Action>
void expect_any_failure(Action action) {
    try {
        action();
    } catch (const Failure&) {
        return;
    }
    throw std::runtime_error("expected failure but succeeded");
}

U32 find_method_token(const metadata::CliImage& image, U32 type_token, std::string_view name,
                      U32 param_count = UINT32_MAX) {
    const auto& tables = image.tables();
    const U32 row = type_token & 0x00ffffffu;
    const U32 begin = tables.column(type_token, 5);
    const U32 end = row < tables.rows(2) ? tables.column(type_token + 1, 5) : tables.rows(6) + 1;
    for (U32 i = begin; i < end; ++i) {
        const auto m = image.method(0x06000000u | i);
        if (m.name == name && (param_count == UINT32_MAX || m.parameter_count == param_count)) {
            return m.token;
        }
    }
    return 0;
}

U32 find_bit_cast_spec(const metadata::CliImage& image, bool wants_mvar_to_i4,
                       bool wants_ros_char_to_mvar) {
    const auto& tables = image.tables();
    const U32 rows = tables.rows(0x2b);
    for (U32 r = 1; r <= rows; ++r) {
        const U32 spec = 0x2b000000u | r;
        const U32 coded = tables.column(spec, 0);
        if ((coded & 1u) != 0 || (0x06000000u | (coded >> 1)) != 0x06008369u) continue;
        const auto sig = tables.blob(tables.column(spec, 1));
        if (sig.size < 4 || sig.data[0] != 0x0a || sig.data[1] != 2) continue;
        // BitCast<!!0, int32>: 0x0a 0x02 0x1e 0x00 0x08
        if (wants_mvar_to_i4 && sig.size == 5 &&
            sig.data[2] == 0x1e && sig.data[3] == 0x00 && sig.data[4] == 0x08) {
            return spec;
        }
        // BitCast<ReadOnlySpan<char>, ReadOnlySpan<!!0>>: contains 0x15 ... 0x03 ... 0x15 ... 0x1e 0x00
        if (wants_ros_char_to_mvar && sig.size >= 10 && sig.data[2] == 0x15 &&
            sig.data[sig.size - 2] == 0x1e && sig.data[sig.size - 1] == 0x00) {
            return spec;
        }
    }
    return 0;
}

void test_unit_and_tamper(const loader::FrameworkInput& core) {
    const types::BindingScope scope({&core.image()}, {&core});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    const auto core_img = *scope.core_library();
    const auto& image = core.image();

    const auto t_void = table.primitive(0x01);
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
    const auto t_r4 = table.primitive(0x0c);
    const auto t_r8 = table.primitive(0x0d);
    const auto t_str = table.primitive(0x0e);
    const auto t_typed = table.primitive(0x16);
    const auto t_nint = table.primitive(0x18);
    const auto t_nuint = table.primitive(0x19);
    const auto t_obj = table.primitive(0x1c);

    // Seed closed CoreLib method for token binding.
    const auto bc_type_def = scope.find_type(core_img, "System", "BitConverter");
    const auto single_to_i32_tok = find_method_token(image, bc_type_def.token, "SingleToInt32Bits", 1);
    check(single_to_i32_tok != 0, "missing BitConverter::SingleToInt32Bits");
    const auto single_to_i32 = table.entry({core_img, single_to_i32_tok});

    const auto open_ros = table.bind_type_token(single_to_i32, scope.find_type(core_img, "System", "ReadOnlySpan`1").token);
    const auto open_span = table.bind_type_token(single_to_i32, scope.find_type(core_img, "System", "Span`1").token);
    const auto t_ros_char = table.construct_unary(open_ros, t_char);
    const auto t_ros_byte = table.construct_unary(open_ros, t_u1);
    const auto t_span_char = table.construct_unary(open_span, t_char);
    const auto t_span_byte = table.construct_unary(open_span, t_u1);
    const auto t_half = table.core_type("Half");
    const auto t_i128 = table.core_type("Int128");
    const auto t_u128 = table.core_type("UInt128");
    const auto t_dec = table.core_type("Decimal");
    const auto t_dow = table.core_type("DayOfWeek");
    const auto t_arg_handle = table.core_type("RuntimeArgumentHandle");
    const auto t_arg_iter = table.core_type("ArgIterator");
    const auto t_byte_arr = table.szarray(t_u1);
    const auto t_ref_i4 = table.byref(t_i4);

    // 1. Positive bit_cast_identity_type coverage.
    for (const auto id : {t_bool, t_char, t_i1, t_u1, t_i2, t_u2, t_i4, t_u4, t_i8, t_u8,
                          t_r4, t_r8, t_nint, t_nuint, t_ros_char, t_ros_byte, t_span_char,
                          t_span_byte, t_half, t_i128, t_u128, t_dec, t_dow}) {
        check(bcl::net10::bit_cast_identity_type(table, id), "expected valid identity BitCast type");
    }

    // 2. Negative bit_cast_identity_type coverage.
    for (const auto id : {types::TypeId{0}, t_void, t_typed, t_str, t_obj, t_arg_handle,
                          t_arg_iter, t_byte_arr, t_ref_i4, open_ros, open_span}) {
        check(!bcl::net10::bit_cast_identity_type(table, id), "expected rejected identity BitCast type");
    }

    // 3. Scan closed CoreLib MethodSpecs of 0x06008369: cross-type ordinary values pass,
    //    cross-type byreflike (Span<char> -> Span<ushort>, ReadOnlySpan<char> -> ReadOnlySpan<ushort>) reject!
    U32 closed_cross_ok = 0;
    U32 closed_byref_rejected = 0;
    types::MethodId m_f32_to_i32 = 0;
    {
        const auto& tables = image.tables();
        for (U32 r = 1; r <= tables.rows(0x2b); ++r) {
            const U32 spec = 0x2b000000u | r;
            const U32 coded = tables.column(spec, 0);
            if ((coded & 1u) != 0 || (0x06000000u | (coded >> 1)) != 0x06008369u) continue;
            const auto sig = tables.blob(tables.column(spec, 1));
            bool open_sig = false;
            for (U32 i = 2; i < sig.size; ++i) {
                if (sig.data[i] == 0x13 || sig.data[i] == 0x1e) {
                    open_sig = true;
                    break;
                }
            }
            if (open_sig) continue;
            const auto m_id = table.bind_method(single_to_i32, spec);
            const auto& m = table.method(m_id);
            check(bcl::net10::bit_cast_body(table, m_id), "expected BitCast body");
            const auto from = m.arguments[0];
            const auto to = m.arguments[1];
            if (from != to && (types::is_byref_like(table, from) || types::is_byref_like(table, to))) {
                check(!bcl::net10::bit_cast_identity(table, m_id), "cross-type byreflike is not identity");
                expect_failure([&] { bcl::net10::require_bit_cast_layout(table, layouts, m_id); });
                ++closed_byref_rejected;
            } else if (from == t_r4 && to == t_i4) {
                bcl::net10::require_bit_cast_layout(table, layouts, m_id);
                m_f32_to_i32 = m_id;
                ++closed_cross_ok;
            } else if (from != to && !types::is_byref_like(table, from) && !types::is_byref_like(table, to)) {
                try {
                    bcl::net10::require_bit_cast_layout(table, layouts, m_id);
                    ++closed_cross_ok;
                } catch (const Failure&) {
                    // SIMD Vector128/256/512 or over-aligned types may be rejected by layout rules.
                }
            }
        }
    }
    check(closed_cross_ok >= 4, "expected closed cross-type CoreLib BitCast specs");
    check(closed_byref_rejected >= 2, "expected HexConverter Span<char>->Span<uint16> cross-type byreflike rejections");
    check(m_f32_to_i32 != 0, "expected BitCast<float, int> MethodSpec in CoreLib");

    // 4. Bind real CoreLib identity BitCast<int, int> and BitCast<ReadOnlySpan<char>, ReadOnlySpan<char>>
    //    via CoreLib MethodSpecs inside closed generic CoreLib callers!
    const U32 spec_t_to_i4 = find_bit_cast_spec(image, true, false);
    check(spec_t_to_i4 != 0, "missing BitCast<!!0, int32> MethodSpec in CoreLib");
    // Find a closed CoreLib method instantiated with <int32> (e.g., MemoryExtensions::IndexOf<int32> or Array::IndexOf<int32>).
    types::MethodId m_i4_to_i4 = 0;
    types::MethodId m_str_to_i4 = 0;
    types::MethodId m_i8_to_i4 = 0;
    {
        const auto& tables = image.tables();
        for (U32 r = 1; r <= tables.rows(0x2b); ++r) {
            const U32 spec = 0x2b000000u | r;
            const auto sig = tables.blob(tables.column(spec, 1));
            if (sig.size == 3 && sig.data[0] == 0x0a && sig.data[1] == 1) {
                if (!m_i4_to_i4 && sig.data[2] == 0x08) {
                    const auto caller_i4 = table.bind_method(single_to_i32, spec);
                    m_i4_to_i4 = table.bind_method(caller_i4, spec_t_to_i4);
                } else if (!m_str_to_i4 && sig.data[2] == 0x0e) {
                    const auto caller_str = table.bind_method(single_to_i32, spec);
                    m_str_to_i4 = table.bind_method(caller_str, spec_t_to_i4);
                } else if (!m_i8_to_i4 && sig.data[2] == 0x0a) {
                    const auto caller_i8 = table.bind_method(single_to_i32, spec);
                    m_i8_to_i4 = table.bind_method(caller_i8, spec_t_to_i4);
                }
            }
            if (m_i4_to_i4 && m_str_to_i4 && m_i8_to_i4) break;
        }
    }
    check(m_i4_to_i4 && m_str_to_i4 && m_i8_to_i4, "failed to bind BitCast<int/string/long, int>");
    check(bcl::net10::bit_cast_identity(table, m_i4_to_i4), "BitCast<int,int> must be identity");
    bcl::net10::require_bit_cast_layout(table, layouts, m_i4_to_i4);
    expect_failure([&] { bcl::net10::require_bit_cast_layout(table, layouts, m_str_to_i4); });
    expect_failure([&] { bcl::net10::require_bit_cast_layout(table, layouts, m_i8_to_i4); });

    // Also bind BitCast<ReadOnlySpan<char>, ReadOnlySpan<char>> and BitCast<ReadOnlySpan<char>, ReadOnlySpan<byte>>!
    const U32 spec_ros_char_to_t = find_bit_cast_spec(image, false, true);
    check(spec_ros_char_to_t != 0, "missing BitCast<ReadOnlySpan<char>, ReadOnlySpan<!!0>> MethodSpec");
    types::MethodId m_ros_char_id = 0;
    types::MethodId m_ros_char_to_byte = 0;
    {
        const auto& tables = image.tables();
        for (U32 r = 1; r <= tables.rows(0x2b); ++r) {
            const U32 spec = 0x2b000000u | r;
            const auto sig = tables.blob(tables.column(spec, 1));
            if (sig.size == 3 && sig.data[0] == 0x0a && sig.data[1] == 1) {
                if (!m_ros_char_id && sig.data[2] == 0x03) {
                    const auto caller_ch = table.bind_method(single_to_i32, spec);
                    m_ros_char_id = table.bind_method(caller_ch, spec_ros_char_to_t);
                } else if (!m_ros_char_to_byte && sig.data[2] == 0x05) {
                    const auto caller_u1 = table.bind_method(single_to_i32, spec);
                    m_ros_char_to_byte = table.bind_method(caller_u1, spec_ros_char_to_t);
                }
            }
            if (m_ros_char_id && m_ros_char_to_byte) break;
        }
    }
    check(m_ros_char_id && m_ros_char_to_byte, "failed to bind BitCast<ReadOnlySpan<char>, ReadOnlySpan<char/byte>>");
    check(bcl::net10::bit_cast_identity(table, m_ros_char_id),
          "BitCast<ReadOnlySpan<char>, ReadOnlySpan<char>> must be identity");
    bcl::net10::require_bit_cast_layout(table, layouts, m_ros_char_id);
    check(!bcl::net10::bit_cast_identity(table, m_ros_char_to_byte),
          "BitCast<ReadOnlySpan<char>, ReadOnlySpan<byte>> must not be identity");
    expect_failure([&] { bcl::net10::require_bit_cast_layout(table, layouts, m_ros_char_to_byte); });

    // 5. Plan + compile + tamper matrix on identity BitCast<int, int> and cross-type BitCast<float, int>.
    vm::StaticState state;
    {
        auto plan = prepare::plan_managed(table, m_i4_to_i4);
        check(plan.methods.size() == 1, "BitCast<int,int> should plan as 1 method");
        auto& method = plan.methods.front();
        check(method.checked.proofs.size() == 3, "expected 3 closed branch proofs");
        U32 view_idx = UINT32_MAX;
        U32 load_idx = UINT32_MAX;
        for (U32 i = 0; i < method.checked.sites.size(); ++i) {
            const auto& s = method.checked.sites[i];
            if (!s.binding.service) continue;
            const auto svc = static_cast<Service>(s.binding.service);
            if (s.il_offset == 0x37u) {
                check(svc == Service::BitCastIdentityView, "expected BitCastIdentityView at 0x37");
                check(bcl::net10::valid_bit_cast_identity_site(table, method.id, s, &method.checked),
                      "expected valid BitCastIdentityView site");
                view_idx = i;
            } else if (s.il_offset == 0x3cu) {
                check(svc == Service::BitCastIdentity, "expected BitCastIdentity at 0x3c");
                check(!bcl::net10::unaligned_word_read(table, method.id, s.binding, s.il_offset),
                      "unaligned_word_read must exclude BitCast");
                check(bcl::net10::valid_bit_cast_identity_site(table, method.id, s, &method.checked),
                      "expected valid BitCastIdentity site");
                load_idx = i;
            } else {
                check(false, "unexpected service site in BitCast<int,int>");
            }
        }
        check(view_idx != UINT32_MAX && load_idx != UINT32_MAX, "missing identity BitCast services");
        (void)runtime::compile_calls(plan, state);

        // Tamper 1: swap services between 0x37 and 0x3c.
        {
            auto tampered = plan;
            tampered.methods[0].checked.sites[view_idx].binding.service = static_cast<U32>(Service::BitCastIdentity);
            expect_failure([&] { (void)runtime::compile_calls(tampered, state); });
        }
        // Tamper 2: replace 0x3c BitCastIdentity with ReadUnaligned (padding-leak attack!).
        {
            auto tampered = plan;
            tampered.methods[0].checked.sites[load_idx].binding.service = static_cast<U32>(Service::ReadUnaligned);
            check(!bcl::net10::valid_bit_cast_identity_site(
                table, tampered.methods[0].id, tampered.methods[0].checked.sites[view_idx],
                &tampered.methods[0].checked), "view site must reject tampered 0x3c consumer");
            expect_failure([&] { (void)runtime::compile_calls(tampered, state); });
        }
        // Tamper 3: drop site.roots entry on BitCastIdentity.
        {
            auto tampered = plan;
            tampered.methods[0].checked.sites[load_idx].roots.clear();
            check(!bcl::net10::valid_bit_cast_identity_site(
                table, tampered.methods[0].id, tampered.methods[0].checked.sites[load_idx],
                &tampered.methods[0].checked), "missing root must fail validator");
            expect_failure([&] { (void)runtime::compile_calls(tampered, state); });
        }
        // Tamper 4: stray ManagedBinding flag (readonly_receiver = true).
        {
            auto tampered = plan;
            tampered.methods[0].checked.sites[load_idx].binding.readonly_receiver = true;
            check(!bcl::net10::valid_bit_cast_identity_site(
                table, tampered.methods[0].id, tampered.methods[0].checked.sites[load_idx],
                &tampered.methods[0].checked), "stray flag must fail validator");
            expect_any_failure([&] { (void)runtime::compile_calls(tampered, state); });
        }
        // Tamper 5: plan.instances = nullptr.
        {
            auto tampered = plan;
            tampered.instances = nullptr;
            expect_failure([&] { (void)runtime::compile_calls(tampered, state); });
        }
        // Tamper 6: wrong il_offset.
        {
            auto tampered = plan;
            tampered.methods[0].checked.sites[load_idx].il_offset = 0x3du;
            check(!bcl::net10::valid_bit_cast_identity_site(
                table, tampered.methods[0].id, tampered.methods[0].checked.sites[load_idx],
                &tampered.methods[0].checked), "shifted il_offset must fail validator");
        }
        // Tamper 7: cross-type BitCast<float, int> must keep ReinterpretByRef + ReadUnaligned
        //           and reject BitCastIdentity tamper!
        {
            auto cross_plan = prepare::plan_managed(table, m_f32_to_i32);
            bool saw_ref = false;
            bool saw_read = false;
            for (auto& s : cross_plan.methods[0].checked.sites) {
                if (s.il_offset == 0x37u) {
                    check(static_cast<Service>(s.binding.service) == Service::ReinterpretByRef,
                          "cross-type 0x37 must stay ReinterpretByRef");
                    saw_ref = true;
                } else if (s.il_offset == 0x3cu) {
                    check(static_cast<Service>(s.binding.service) == Service::ReadUnaligned,
                          "cross-type 0x3c must stay ReadUnaligned");
                    saw_read = true;
                    s.binding.service = static_cast<U32>(Service::BitCastIdentity);
                }
            }
            check(saw_ref && saw_read, "expected ReinterpretByRef + ReadUnaligned in cross-type BitCast");
            expect_failure([&] { (void)runtime::compile_calls(cross_plan, state); });
        }
    }

    // 6. Runtime execute_service tamper checks (wrong slot, sliced address, mismatched scalar kind).
    {
        vm::ManagedHeap heap(table, layouts);
        vm::CallStack stack(8, 32);
        vm::ManagedValues values(stack, heap.heap());
        stack.enter_typed({1, 0, 4, 1});
        values.push();
        values.set_bits(0, 0x12345678u);
        values.set_bits(1, 0x0badf00du);
        const auto plan = prepare::plan_managed(table, m_i4_to_i4);
        ir::ManagedSite view_site{};
        ir::ManagedSite load_site{};
        for (const auto& s : plan.methods[0].checked.sites) {
            if (s.il_offset == 0x37u) view_site = s;
            if (s.il_offset == 0x3cu) load_site = s;
        }
        // Address pointing to slot 1 (local 0) instead of slot 0 (arg 0) must reject!
        values.set_address(2, values.local(1, layouts.stack(t_i4).layout));
        view_site.source = 2;
        view_site.destination = 2;
        expect_any_failure([&] {
            bcl::net10::execute_service(view_site, values, heap, layouts);
        });
        load_site.source = 2;
        load_site.destination = 2;
        expect_any_failure([&] {
            bcl::net10::execute_service(load_site, values, heap, layouts);
        });
        // Sliced address on slot 0 (size 2 != 4) must reject!
        values.set_address(2, values.local(0, layouts.stack(t_i4).layout).slice(0, 2));
        expect_any_failure([&] {
            bcl::net10::execute_service(load_site, values, heap, layouts);
        });
        // Mismatched scalar kind (F32 for int) must reject!
        values.set_address(2, values.local(0, layouts.stack(t_i4).layout));
        auto bad_kind = load_site;
        bad_kind.result.kind = ir::Kind::F32;
        bad_kind.binding.value.kind = ir::Kind::F32;
        expect_any_failure([&] {
            bcl::net10::execute_service(bad_kind, values, heap, layouts);
        });
        // Valid slot 0 address succeeds and copies slot 0 verbatim!
        bcl::net10::execute_service(view_site, values, heap, layouts);
        bcl::net10::execute_service(load_site, values, heap, layouts);
        check(values.load_bits(2) == 0x12345678u, "BitCastIdentity must copy arg 0 bits");
        values.discard();
        stack.discard();
    }

    // 7. Raw-IL borrow.cpp negative test: frame-local Span<int> escaping through BitCast<Span<int>, Span<int>>
    //    (ReturnOrigins{values = 1}) MUST reject in il::verify!
    {
        const auto t_span_i4 = table.construct_unary(open_span, t_i4);
        struct BorrowEnv {
            types::TypeId span_type;
            types::TypeId i4_type;
            il::ReturnOrigins bitcast_origins;
        } env{t_span_i4, t_i4, {}};
        env.bitcast_origins.values = 1;

        // IL: ldloca.s 0; newobj 0x0a000001 (Span<int>(ref int)); call 0x06000001 (BitCast<Span<int>,Span<int>>); ret
        constexpr std::uint8_t il_bytes[] = {
            0x12, 0x00,
            0x73, 0x01, 0x00, 0x00, 0x0a,
            0x28, 0x01, 0x00, 0x00, 0x06,
            0x2a
        };
        il::ManagedInput mi{};
        mi.locals = {{ir::Kind::I32, t_i4}};
        mi.result = {ir::Kind::Value, t_span_i4};
        mi.verify_borrow_return = true;
        mi.is_byref_like = [](void* ctx, types::TypeId id) {
            return id == static_cast<BorrowEnv*>(ctx)->span_type;
        };
        mi.bind = [](void* ctx, ir::ManagedOp op, U32 token, U32) -> ir::ManagedBinding {
            auto& e = *static_cast<BorrowEnv*>(ctx);
            ir::ManagedBinding b{};
            if (op == ir::ManagedOp::NewObject && token == 0x0a000001u) {
                b.symbol = 100;
                b.constructor = true;
                b.owner = {ir::Kind::Value, e.span_type};
                b.value = {ir::Kind::Void, 0};
                b.parameters = {{ir::Kind::ByRef, e.i4_type}};
                return b;
            }
            if (op == ir::ManagedOp::Call && token == 0x06000001u) {
                b.symbol = 200;
                b.value = {ir::Kind::Value, e.span_type};
                b.parameters = {{ir::Kind::Value, e.span_type}};
                return b;
            }
            throw Failure{Error::Unsupported, "unexpected token"};
        };
        U32 budget = 100000;
        il::BorrowReview review{
            [](void* ctx, const ir::ManagedBinding& call, const il::Decoded&, U32) -> const il::ReturnOrigins* {
                auto& e = *static_cast<BorrowEnv*>(ctx);
                return call.symbol == 200 ? &e.bitcast_origins : nullptr;
            },
            budget
        };
        expect_failure([&] {
            (void)il::verify({{il_bytes, static_cast<U32>(sizeof(il_bytes))}, 0, 1, 4, true, true,
                              &env, nullptr, &mi}, &review);
        });
    }

    // 8. CoreLib Parse progression check: Int32::Parse(string, IFormatProvider) must NEVER fail on 06008369!
    {
        const auto i32_def = scope.find_type(core_img, "System", "Int32");
        const auto fmt_type = table.core_type("IFormatProvider");
        const auto& tables = image.tables();
        const U32 rid = i32_def.token & 0x00ffffffu;
        const U32 first = tables.column(i32_def.token, 5);
        const U32 end = rid == tables.rows(2) ? tables.rows(6) + 1 : tables.column(i32_def.token + 1, 5);
        types::MethodId parse_id = 0;
        for (U32 r = first; r < end; ++r) {
            const U32 tok = 0x06000000u | r;
            if (tables.string(tables.column(tok, 3)) != "Parse") continue;
            const auto candidate = table.entry({core_img, tok});
            const auto& m = table.method(candidate);
            if (m.parameters.size() == 2 && m.parameters[0] == t_str && m.parameters[1] == fmt_type) {
                parse_id = candidate;
                break;
            }
        }
        check(parse_id != 0, "could not find Int32::Parse(string, IFormatProvider)");
        try {
            (void)prepare::plan_managed(table, parse_id);
        } catch (const Failure& f) {
            check(f.token != 0x06008369u, "Int32::Parse must no longer fail on Unsafe::BitCast (06008369)");
        }
    }

    // 9. Wave 7.1B CoreLib Group A progression: UInt64::Parse(string, NumberStyles),
    //    Convert::ToUInt64(string), Int128::Parse(string, NumberStyles), and
    //    Number::TryParseBinaryIntegerStyle<char, ulong> (calling NumberFormatInfo::Positive/NegativeSignTChar<char>
    //    0x060037cb/0x060037bb) must ALL clear 0x06008369 cleanly while direct
    //    BitCast<ReadOnlySpan<byte>, ReadOnlySpan<char>> remains strictly rejected!
    {
        const auto num_styles = table.bind_type_token(
            single_to_i32, scope.find_type(core_img, "System.Globalization", "NumberStyles").token);
        const auto find_overload = [&](const char* ns, const char* type_name, const char* method_name,
                                       std::initializer_list<types::TypeId> params) -> types::MethodId {
            const auto tdef = scope.find_type(core_img, ns, type_name);
            const auto& tables = image.tables();
            const U32 rid = tdef.token & 0x00ffffffu;
            const U32 first = tables.column(tdef.token, 5);
            const U32 end = rid == tables.rows(2) ? tables.rows(6) + 1 : tables.column(tdef.token + 1, 5);
            for (U32 r = first; r < end; ++r) {
                const U32 tok = 0x06000000u | r;
                if (tables.string(tables.column(tok, 3)) != method_name) continue;
                const auto candidate = table.entry({core_img, tok});
                const auto& m = table.method(candidate);
                if (m.parameters.size() != params.size()) continue;
                bool same = true;
                std::size_t idx = 0;
                for (const auto p : params) {
                    if (m.parameters[idx++] != p) {
                        same = false;
                        break;
                    }
                }
                if (same) return candidate;
            }
            return 0;
        };
        const auto u64_parse = find_overload("System", "UInt64", "Parse", {t_str, num_styles});
        const auto i128_parse = find_overload("System", "Int128", "Parse", {t_str, num_styles});
        const auto conv_u64 = find_overload("System", "Convert", "ToUInt64", {t_str});
        check(u64_parse && i128_parse && conv_u64, "missing UInt64/Int128 Parse or Convert::ToUInt64");
        for (const auto entry_id : {u64_parse, i128_parse, conv_u64}) {
            try {
                (void)prepare::plan_managed(table, entry_id);
            } catch (const Failure& f) {
                check(f.token != 0x06008369u && f.token != 0x060037cbu && f.token != 0x060037bbu,
                      "Parse/Convert wrapper regressed into BitCast or SignTChar");
                check(f.token == 0x060039e8u || f.token == 0x11000374u,
                      "Parse/Convert wrapper expected to advance to ADR-0032 0x060039e8 or TryStringToNumber 0x11000374");
            }
        }
        // Directly exercise Number::TryParseBinaryIntegerStyle<char, ulong> (0x06001b49),
        // which calls both NumberFormatInfo::PositiveSignTChar<char> (0x060037cb) and
        // NegativeSignTChar<char> (0x060037bb) with dead UTF-8 BitCast<ROS<byte>, ROS<char>> arms.
        const auto num_owner = table.bind_type_token(
            single_to_i32, scope.find_type(core_img, "System", "Number").token);
        const auto try_parse_u64 = table.instantiate_method(num_owner, 0x06001b49u, {t_char, t_u8});
        try {
            const auto tp_plan = prepare::plan_managed(table, try_parse_u64);
            bool saw_pos_sign = false;
            bool saw_neg_sign = false;
            for (const auto& m : tp_plan.methods) {
                const auto tok = table.method(m.id).definition.token;
                if (tok == 0x060037cbu) saw_pos_sign = true;
                if (tok == 0x060037bbu) saw_neg_sign = true;
                if (tok == 0x06008369u) {
                    const auto& args = table.method(m.id).arguments;
                    check(!(args[0] == t_ros_byte && args[1] == t_ros_char) &&
                          !(args[0] == t_ros_char && args[1] == t_ros_byte),
                          "cross-type ReadOnlySpan BitCast leaked into TryParseBinaryIntegerStyle plan");
                }
            }
            check(saw_pos_sign && saw_neg_sign,
                  "expected PositiveSignTChar<char> and NegativeSignTChar<char> in plan");
            (void)runtime::compile_calls(tp_plan, state);
        } catch (const Failure& f) {
            check(f.token != 0x06008369u && f.token != 0x060037cbu && f.token != 0x060037bbu,
                  "TryParseBinaryIntegerStyle<char, ulong> failed on BitCast or SignTChar");
        }
        // Cross-type ReadOnlySpan<byte> -> ReadOnlySpan<char> (the exact dead-branch args) MUST stay rejected!
        const auto unsafe_owner = table.bind_type_token(
            single_to_i32, scope.find_type(core_img, "System.Runtime.CompilerServices", "Unsafe").token);
        const auto m_ros_byte_to_char = table.instantiate_method(
            unsafe_owner, 0x06008369u, {t_ros_byte, t_ros_char});
        check(!bcl::net10::bit_cast_identity(table, m_ros_byte_to_char),
              "BitCast<ROS<byte>, ROS<char>> must not be identity");
        expect_failure([&] { bcl::net10::require_bit_cast_layout(table, layouts, m_ros_byte_to_char); });
        expect_failure([&] { (void)prepare::plan_managed(table, m_ros_byte_to_char); });
    }

    // 10. Wave 7.1B bit-exact -0.0 and distinct qNaN/sNaN payload preservation across
    //     BitCast<uint, float>/<float, uint>, BitCast<ulong, double>/<double, ulong>,
    //     and BitCast<ushort, Half>/<Half, ushort> (Kind::Value 2-byte struct).
    {
        const auto unsafe_owner = table.bind_type_token(
            single_to_i32, scope.find_type(core_img, "System.Runtime.CompilerServices", "Unsafe").token);
        const auto plan_cross = [&](types::TypeId from, types::TypeId to) {
            const auto mid = table.instantiate_method(unsafe_owner, 0x06008369u, {from, to});
            bcl::net10::require_bit_cast_layout(table, layouts, mid);
            const auto p = prepare::plan_managed(table, mid);
            check(p.methods.size() == 1 && p.methods[0].checked.proofs.size() == 3,
                  "cross-type BitCast must plan as 1 method with 3 closed proofs");
            return p;
        };
        const auto p_u32_f32 = plan_cross(t_u4, t_r4);
        const auto p_f32_u32 = plan_cross(t_r4, t_u4);
        const auto p_u64_f64 = plan_cross(t_u8, t_r8);
        const auto p_f64_u64 = plan_cross(t_r8, t_u8);
        const auto p_u16_half = plan_cross(t_u2, t_half);
        const auto p_half_u16 = plan_cross(t_half, t_u2);

        const auto find_bc_sites = [](const prepare::CallPlan& p,
                                      ir::ManagedSite& view_out, ir::ManagedSite& read_out) {
            bool got_v = false, got_r = false;
            for (const auto& s : p.methods[0].checked.sites) {
                if (s.il_offset == 0x37u) { view_out = s; got_v = true; }
                else if (s.il_offset == 0x3cu) { read_out = s; got_r = true; }
            }
            check(got_v && got_r, "missing BitCast ReinterpretByRef/ReadUnaligned sites");
            view_out.source = 1; view_out.destination = 1;
            read_out.source = 1; read_out.destination = 1;
        };
        ir::ManagedSite v_u32_f32{}, r_u32_f32{}, v_f32_u32{}, r_f32_u32{};
        ir::ManagedSite v_u64_f64{}, r_u64_f64{}, v_f64_u64{}, r_f64_u64{};
        ir::ManagedSite v_u16_half{}, r_u16_half{}, v_half_u16{}, r_half_u16{};
        find_bc_sites(p_u32_f32, v_u32_f32, r_u32_f32);
        find_bc_sites(p_f32_u32, v_f32_u32, r_f32_u32);
        find_bc_sites(p_u64_f64, v_u64_f64, r_u64_f64);
        find_bc_sites(p_f64_u64, v_f64_u64, r_f64_u64);
        find_bc_sites(p_u16_half, v_u16_half, r_u16_half);
        find_bc_sites(p_half_u16, v_half_u16, r_half_u16);

        vm::ManagedHeap heap(table, layouts);
        vm::CallStack stack(8, 32);
        vm::ManagedValues values(stack, heap.heap());
        stack.enter_typed({1, 0, 4, 1});
        values.push();

        // float32: +0.0, -0.0, canonical qNaN, custom qNaN, negative qNaN, sNaN, negative sNaN
        for (const U32 bits : {0x00000000u, 0x80000000u, 0x7fc00000u, 0x7fc01234u,
                               0xffc0beefu, 0x7f800001u, 0xff805678u}) {
            values.set_bits(0, bits);
            values.set_address(1, values.local(0, layouts.stack(t_u4).layout));
            bcl::net10::execute_service(v_u32_f32, values, heap, layouts);
            bcl::net10::execute_service(r_u32_f32, values, heap, layouts);
            check(static_cast<U32>(values.load_bits(1)) == bits, "BitCast<uint, float> altered bits");
            values.set_bits(0, values.load_bits(1));
            values.set_address(1, values.local(0, layouts.stack(t_r4).layout));
            bcl::net10::execute_service(v_f32_u32, values, heap, layouts);
            bcl::net10::execute_service(r_f32_u32, values, heap, layouts);
            check(static_cast<U32>(values.load_bits(1)) == bits, "BitCast<float, uint> altered bits");
        }
        // float64: +0.0, -0.0, canonical qNaN, custom qNaN, negative qNaN, sNaN, negative sNaN
        for (const std::uint64_t bits : {0x0000000000000000ull, 0x8000000000000000ull,
                                         0x7ff8000000000000ull, 0x7ff80123456789abull,
                                         0xfff8deadbeefcafeull, 0x7ff0000000000001ull,
                                         0xfff00123456789abull}) {
            values.set_bits(0, bits);
            values.set_address(1, values.local(0, layouts.stack(t_u8).layout));
            bcl::net10::execute_service(v_u64_f64, values, heap, layouts);
            bcl::net10::execute_service(r_u64_f64, values, heap, layouts);
            check(values.load_bits(1) == bits, "BitCast<ulong, double> altered bits");
            values.set_bits(0, values.load_bits(1));
            values.set_address(1, values.local(0, layouts.stack(t_r8).layout));
            bcl::net10::execute_service(v_f64_u64, values, heap, layouts);
            bcl::net10::execute_service(r_f64_u64, values, heap, layouts);
            check(values.load_bits(1) == bits, "BitCast<double, ulong> altered bits");
        }
        // Half (2B value struct): +0.0h, -0.0h, qNaNs, sNaNs
        for (const U32 bits : {0x0000u, 0x8000u, 0x7e00u, 0x7e55u, 0xfeaau, 0x7c01u, 0xfc01u}) {
            values.set_bits(0, bits);
            values.set_address(1, values.local(0, layouts.stack(t_u2).layout));
            bcl::net10::execute_service(v_u16_half, values, heap, layouts);
            bcl::net10::execute_service(r_u16_half, values, heap, layouts);
            values.copy(0, 1);
            values.set_address(1, values.local(0, layouts.stack(t_half).layout));
            bcl::net10::execute_service(v_half_u16, values, heap, layouts);
            bcl::net10::execute_service(r_half_u16, values, heap, layouts);
            check((values.load_bits(1) & 0xffffu) == bits, "BitCast<ushort, Half> round-trip altered bits");
        }
        values.discard();
        stack.discard();
    }

    // 11. Wave 7.1B raw-IL verify_borrow_return closed-branch pruning positive + negative controls (#578 #4):
    //     - Both brtrue / brfalse polarities (taken=true & taken=false) prune proven-dead closed arms.
    //     - Caller-fact-only argument_facts, caller-only fold_call, runtime branch, live bad arm,
    //       structurally broken dead arm (check_unfolded), and non-monotone fold_closed_call vs fold_call
    //       (MUST-FIX #2 InternalError) MUST ALL REJECT!
    {
        const auto t_span_i4 = table.construct_unary(open_span, t_i4);
        struct ClosedBranchEnv {
            types::TypeId span_type;
            types::TypeId i4_type;
            il::ReturnOrigins id_origins;
            ir::Fact closed_result;
            ir::Fact main_result;
            U32 bad_callee_lookups = 0;
        };
        const auto bind_cb = [](void* ctx, ir::ManagedOp op, U32 token, U32) -> ir::ManagedBinding {
            auto& e = *static_cast<ClosedBranchEnv*>(ctx);
            ir::ManagedBinding b{};
            if (op == ir::ManagedOp::NewObject && token == 0x0a000001u) {
                b.symbol = 100;
                b.constructor = true;
                b.owner = {ir::Kind::Value, e.span_type};
                b.value = {ir::Kind::Void, 0};
                b.parameters = {{ir::Kind::ByRef, e.i4_type}};
                return b;
            }
            if (op == ir::ManagedOp::Call && token == 0x06000001u) {
                b.symbol = 200; // live identity BitCast<Span<int>, Span<int>>
                b.value = {ir::Kind::Value, e.span_type};
                b.parameters = {{ir::Kind::Value, e.span_type}};
                return b;
            }
            if (op == ir::ManagedOp::Call && token == 0x06000002u) {
                b.symbol = 201; // illegal cross-type BitCast<ROS<byte>, ROS<char>>
                b.value = {ir::Kind::Value, e.span_type};
                b.parameters = {{ir::Kind::Value, e.span_type}};
                return b;
            }
            if (op == ir::ManagedOp::Call && token == 0x06000003u) {
                b.symbol = 202; // closed query (simulating typeof(T) == typeof(char))
                b.value = {ir::Kind::I32, e.i4_type};
                return b;
            }
            throw Failure{Error::Unsupported, "unexpected token"};
        };
        const auto make_mi = [&](ClosedBranchEnv& env) {
            il::ManagedInput mi{};
            mi.arguments = {{ir::Kind::Value, t_span_i4}, {ir::Kind::I32, t_i4}};
            mi.locals = {{ir::Kind::I32, t_i4}};
            mi.result = {ir::Kind::Value, t_span_i4};
            mi.verify_borrow_return = true;
            mi.bind = bind_cb;
            mi.bind_signature = bind_cb;
            mi.is_byref_like = [](void* ctx, types::TypeId id) {
                return id == static_cast<ClosedBranchEnv*>(ctx)->span_type;
            };
            mi.fold_closed_call = [](void* ctx, const ir::ManagedBinding& b, const ir::Fact*, U32) -> ir::Fact {
                auto& e = *static_cast<ClosedBranchEnv*>(ctx);
                return b.symbol == 202 ? e.closed_result : ir::Fact{};
            };
            mi.fold_call = [](void* ctx, const ir::ManagedBinding& b, const ir::Fact*, U32) -> ir::Fact {
                auto& e = *static_cast<ClosedBranchEnv*>(ctx);
                return b.symbol == 202 ? e.main_result : ir::Fact{};
            };
            (void)env;
            return mi;
        };
        const auto run_branch_il = [&](const std::uint8_t* il_ptr, U32 il_len, ClosedBranchEnv& env,
                                       const std::vector<ir::Fact>& arg_facts = {}) {
            auto mi = make_mi(env);
            mi.argument_facts = arg_facts;
            U32 budget = 100000;
            il::BorrowReview review{
                [](void* ctx, const ir::ManagedBinding& call, const il::Decoded&, U32) -> const il::ReturnOrigins* {
                    auto& e = *static_cast<ClosedBranchEnv*>(ctx);
                    if (call.symbol == 200) return &e.id_origins;
                    if (call.symbol == 201) {
                        ++e.bad_callee_lookups;
                        return nullptr;
                    }
                    return nullptr;
                },
                budget
            };
            auto checked = il::verify({{il_ptr, il_len}, 2, 1, 4, true, true, &env, nullptr, &mi}, &review);
            return std::pair<ir::CheckedMethod, il::BorrowReview>{std::move(checked), review};
        };

        // IL A (brtrue.s -> live target; fallthrough = dead illegal cross-type BitCast 0x06000002):
        //   00: call 06000003   (5B)
        //   05: brtrue.s +7     (2B -> 0e)
        //   07: ldarg.0         (1B)
        //   08: call 06000002   (5B)  <-- illegal dead arm
        //   0d: ret             (1B)
        //   0e: ldarg.0         (1B)
        //   0f: call 06000001   (5B)  <-- live identity arm
        //   14: ret             (1B)
        constexpr std::uint8_t il_brtrue_target_live[] = {
            0x28, 0x03, 0x00, 0x00, 0x06,
            0x2d, 0x07,
            0x02, 0x28, 0x02, 0x00, 0x00, 0x06, 0x2a,
            0x02, 0x28, 0x01, 0x00, 0x00, 0x06, 0x2a
        };
        // IL B (brfalse.s -> dead illegal target; fallthrough = live identity arm):
        constexpr std::uint8_t il_brfalse_fallthrough_live[] = {
            0x28, 0x03, 0x00, 0x00, 0x06,
            0x2c, 0x07,
            0x02, 0x28, 0x01, 0x00, 0x00, 0x06, 0x2a,
            0x02, 0x28, 0x02, 0x00, 0x00, 0x06, 0x2a
        };
        // IL C (brtrue.s -> dead illegal target; fallthrough = live identity arm when closed_result==0):
        constexpr std::uint8_t il_brtrue_fallthrough_live[] = {
            0x28, 0x03, 0x00, 0x00, 0x06,
            0x2d, 0x07,
            0x02, 0x28, 0x01, 0x00, 0x00, 0x06, 0x2a,
            0x02, 0x28, 0x02, 0x00, 0x00, 0x06, 0x2a
        };
        // IL D (brfalse.s -> live identity target; fallthrough = dead local escape when closed_result==0):
        //   00: call 06000003   (5B)
        //   05: brfalse.s +8    (2B -> 0f)
        //   07: ldloca.s 0      (2B)
        //   09: newobj 0a000001 (5B)  <-- dead local escape
        //   0e: ret             (1B)
        //   0f: ldarg.0         (1B)
        //   10: call 06000001   (5B)
        //   15: ret             (1B)
        constexpr std::uint8_t il_brfalse_target_live[] = {
            0x28, 0x03, 0x00, 0x00, 0x06,
            0x2c, 0x08,
            0x12, 0x00, 0x73, 0x01, 0x00, 0x00, 0x0a, 0x2a,
            0x02, 0x28, 0x01, 0x00, 0x00, 0x06, 0x2a
        };

        // 11.1..11.4 Positives: all 4 (brtrue/brfalse x taken=true/false) prune dead arm cleanly!
        {
            ClosedBranchEnv e{t_span_i4, t_i4, {}, {ir::FactKind::I32, 1}, {ir::FactKind::I32, 1}, 0};
            e.id_origins.values = 1;
            const auto [cm1, rev1] = run_branch_il(il_brtrue_target_live, sizeof(il_brtrue_target_live), e);
            check(rev1.missing == 0 && e.bad_callee_lookups == 0 && rev1.origins.values == 1 &&
                  cm1.proofs.size() == 1 && cm1.proofs[0].taken,
                  "brtrue(1) must prune dead illegal fallthrough");
            const auto [cm2, rev2] = run_branch_il(il_brfalse_fallthrough_live, sizeof(il_brfalse_fallthrough_live), e);
            check(rev2.missing == 0 && e.bad_callee_lookups == 0 && rev2.origins.values == 1 &&
                  cm2.proofs.size() == 1 && !cm2.proofs[0].taken,
                  "brfalse(1) must prune dead illegal target");
        }
        {
            ClosedBranchEnv e{t_span_i4, t_i4, {}, {ir::FactKind::I32, 0}, {ir::FactKind::I32, 0}, 0};
            e.id_origins.values = 1;
            const auto [cm3, rev3] = run_branch_il(il_brtrue_fallthrough_live, sizeof(il_brtrue_fallthrough_live), e);
            check(rev3.missing == 0 && e.bad_callee_lookups == 0 && rev3.origins.values == 1 &&
                  cm3.proofs.size() == 1 && !cm3.proofs[0].taken,
                  "brtrue(0) must prune dead illegal target");
            const auto [cm4, rev4] = run_branch_il(il_brfalse_target_live, sizeof(il_brfalse_target_live), e);
            check(rev4.missing == 0 && e.bad_callee_lookups == 0 && rev4.origins.values == 1 &&
                  cm4.proofs.size() == 1 && cm4.proofs[0].taken,
                  "brfalse(0) must prune dead local escape fallthrough");
        }

        // 11.5 Negative: caller-fact-only argument_facts MUST NOT prune in verify_borrow_return!
        {
            // 00: ldarg.1 (1B), 01: brtrue.s +8 (2B -> 0b), 03: ldloca.s 0; newobj 0a000001; ret (8B),
            // 0b: ldarg.0; call 06000001; ret (7B)
            constexpr std::uint8_t il_arg_branch[] = {
                0x03, 0x2d, 0x08,
                0x12, 0x00, 0x73, 0x01, 0x00, 0x00, 0x0a, 0x2a,
                0x02, 0x28, 0x01, 0x00, 0x00, 0x06, 0x2a
            };
            ClosedBranchEnv e{t_span_i4, t_i4, {}, {}, {}, 0};
            e.id_origins.values = 1;
            expect_failure([&] {
                (void)run_branch_il(il_arg_branch, sizeof(il_arg_branch), e,
                                    {{}, {ir::FactKind::I32, 1}});
            });
            // Runtime unknown condition MUST also reject!
            expect_failure([&] {
                (void)run_branch_il(il_arg_branch, sizeof(il_arg_branch), e);
            });
        }

        // 11.6 Negative: caller-dependent fold_call (with fold_closed_call == Unknown) MUST NOT prune!
        {
            ClosedBranchEnv e{t_span_i4, t_i4, {}, {}, {ir::FactKind::I32, 1}, 0};
            e.id_origins.values = 1;
            const auto [cm, rev] = run_branch_il(il_brtrue_target_live, sizeof(il_brtrue_target_live), e);
            (void)cm;
            check(rev.missing == 201 && e.bad_callee_lookups == 1,
                  "fold_call-only constant must NOT prune illegal arm in verify_borrow_return");
        }

        // 11.7 Negative: live T=byte arm (closed_result == 0 on il_brtrue_target_live) MUST NOT prune!
        {
            ClosedBranchEnv e{t_span_i4, t_i4, {}, {ir::FactKind::I32, 0}, {ir::FactKind::I32, 0}, 0};
            e.id_origins.values = 1;
            const auto [cm, rev] = run_branch_il(il_brtrue_target_live, sizeof(il_brtrue_target_live), e);
            (void)cm;
            check(rev.missing == 201 && e.bad_callee_lookups == 1,
                  "live T=byte arm must demand callee 201 and never prune");
            // Live local-escape arm (closed_result == 1 on il_brfalse_target_live) MUST reject!
            e.closed_result = {ir::FactKind::I32, 1};
            e.main_result = {ir::FactKind::I32, 1};
            expect_failure([&] {
                (void)run_branch_il(il_brfalse_target_live, sizeof(il_brfalse_target_live), e);
            });
        }

        // 11.8 Negative: structurally invalid dead arm MUST still be rejected by check_unfolded!
        {
            // Dead arm has stack underflow (pop on empty stack before ret)
            constexpr std::uint8_t il_bad_dead_arm[] = {
                0x28, 0x03, 0x00, 0x00, 0x06,
                0x2d, 0x02,
                0x26, 0x2a,
                0x02, 0x28, 0x01, 0x00, 0x00, 0x06, 0x2a
            };
            ClosedBranchEnv e{t_span_i4, t_i4, {}, {ir::FactKind::I32, 1}, {ir::FactKind::I32, 1}, 0};
            e.id_origins.values = 1;
            expect_failure([&] {
                (void)run_branch_il(il_bad_dead_arm, sizeof(il_bad_dead_arm), e);
            }, Error::BadImage);
        }

        // 11.9 Negative (#578 MUST-FIX #2): non-monotone main fold_call failing to preserve closed_flow proof
        //      MUST fail closed with Error::InternalError!
        {
            ClosedBranchEnv e{t_span_i4, t_i4, {}, {ir::FactKind::I32, 1}, {}, 0};
            e.id_origins.values = 1;
            expect_failure([&] {
                (void)run_branch_il(il_brtrue_target_live, sizeof(il_brtrue_target_live), e);
            }, Error::InternalError);
        }
    }

    std::printf("Mode 1 unit + tamper + borrow + CoreLib BitCastIdentity checks: ALL PASS\n");
}

struct Trace {
    std::vector<U32> methods;
    U32 count = 0;
    std::vector<U32> offsets;
};

void observe_bitcast(void* data, U32 method, U32, U32 il) noexcept {
    auto& trace = *static_cast<Trace*>(data);
    for (const auto id : trace.methods) {
        if (method == id) {
            trace.offsets.push_back(il);
            ++trace.count;
            break;
        }
    }
}

void test_e2e(const loader::FrameworkInput& core, const loader::FrameworkInput& runtime_asm,
              const loader::FrameworkInput& memory_asm, const loader::FrameworkInput& collections_asm,
              const metadata::CliImage& cases) {
    const types::BindingScope scope(
        {&cases, &core.image(), &runtime_asm.image(), &memory_asm.image(), &collections_asm.image()},
        {&core, &runtime_asm, &memory_asm, &collections_asm});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);

    struct OracleCase {
        const char* name;
        bool check_identity_il;
        std::int32_t expected[4];
    };
    constexpr std::int32_t seeds[4] = {0, 7, -13, 1024};
    const OracleCase positive_cases[] = {
        {"IdReadOnlySpanChar", true, {15991, 15984, -15996, 14967}},
        {"IdReadOnlySpanByte", true, {550, 550, 550, 550}},
        {"IdSpanCharWrite", true, {1604, 1716, 1652, 1604}},
        {"IdSpanIntWrite", true, {1604, 1716, 1396, 17988}},
        {"IdUserRefStruct", true, {57, 85, 5, 4153}},
        {"IdPlainRefStruct", true, {7, 7000035, -13000046, 1024004103}},
        {"IdGcRefStruct", true, {237, 288, 108, 9453}},
        {"IdKeyValuePair", true, {430, 444, 404, 2478}},
        {"IdPaddedStruct", true, {5, 7096, 242836, 13317}},
        {"IdScalarsAndEnums", true, {-1975577722, -1975970896, 1958381948, -2109791354}},
        {"IdLargeValueTypes", true, {-2063121656, -2063121635, -2063121439, -2063119608}},
        {"CrossPrimitives", false, {-9437093, -9437055, -7339728, -9434021}},
        {"CrossPack1Gapless", false, {16909112, 16910981, 16908189, 17172328}},
    };

    const OracleCase parse_cases[] = {
        {"ParseInt32Invariant", false, {2147471344, 2147471351, 2147471331, 2147472368}},
        {"ParseInt32Default", false, {5556, 5563, 5543, 6580}},
        {"ParseUInt64Invariant", false, {1016012179, 1016012186, 1016012166, 1016013203}},
        {"ParseSmallIntsInvariant", false, {-2146450755, -2146450748, -2146450768, -2146449731}},
        {"ParseInt128Invariant", false, {-4, 3, -17, 1020}},
        {"ConvertToInts", false, {-704966045, -704966038, -704966058, -704965021}},
    };

    constexpr U32 expected_path[] = {0, 6, 12, 14, 19, 24, 29, 31, 36, 41, 46, 53, 55, 60, 65};

    for (const bool stress_gc : {false, true}) {
        vm::ManagedHeap heap(table, layouts);
        vm::StaticState state;
        runtime::ManagedServices services{table, layouts, heap, true};
        services.collect_at_stops = stress_gc;
        U32 pos_passed = 0;
        for (const auto& tc : positive_cases) {
            const auto token = cases.resolve_i32("Nova.Tests.BitCastIdentityCases", tc.name, "i32(i32)");
            try {
                auto plan = prepare::plan_managed(table, table.entry({0, token}));
                std::vector<U32> identity_methods;
                for (const auto& m : plan.methods) {
                    if (bcl::net10::bit_cast_identity(table, m.id)) {
                        identity_methods.push_back(m.id);
                        check(m.checked.proofs.size() == 3, "identity BitCast must have 3 closed proofs");
                    }
                }
                if (tc.check_identity_il) {
                    check(!identity_methods.empty(), "expected at least one identity BitCast method");
                }
                const auto program = runtime::compile_calls(plan, state);
                for (std::size_t i = 0; i < 4; ++i) {
                    Trace trace{identity_methods, 0, {}};
                    interp::Execution exec{2000000};
                    if (!stress_gc && tc.check_identity_il) {
                        exec.user = &trace;
                        exec.method_trace = observe_bitcast;
                    }
                    runtime::CallStatus status{};
                    const auto got = runtime::invoke_calls(program, state, &seeds[i], 1, exec, {}, &status, &services);
                    if (got != tc.expected[i]) {
                        std::fprintf(stderr, "MISMATCH %s seed=%d stress=%d got=%d expected=%d\n",
                                     tc.name, seeds[i], stress_gc ? 1 : 0, got, tc.expected[i]);
                        check(false, "differential mismatch");
                    }
                    if (!stress_gc && tc.check_identity_il) {
                        check(trace.count > 0 && trace.count % std::size(expected_path) == 0,
                              "unexpected identity BitCast IL step count");
                        for (U32 step = 0; step < trace.count; ++step) {
                            check(trace.offsets[step] == expected_path[step % std::size(expected_path)],
                                  "unexpected identity BitCast IL offset");
                        }
                    }
                }
                ++pos_passed;
                if (!stress_gc) {
                    std::printf("  [PASS] %s (4/4 seeds, identity_bodies=%zu)\n", tc.name, identity_methods.size());
                }
            } catch (const Failure& f) {
                std::fprintf(stderr, "FAIL %s: %s (code=%u token=%08x il=%08x)\n",
                             tc.name, f.reason, static_cast<unsigned>(f.code), f.token, f.il_offset);
                throw;
            }
        }
        check(pos_passed == std::size(positive_cases), "all positive BitCast cases must pass");
        std::printf("Mode 2 positive cases (%u/%zu methods x 4 seeds, stress_gc=%d): ALL PASS\n",
                    pos_passed, std::size(positive_cases), stress_gc ? 1 : 0);
        std::fflush(stdout);

        U32 parse_passed = 0;
        for (const auto& tc : parse_cases) {
            const auto token = cases.resolve_i32("Nova.Tests.BitCastIdentityCases", tc.name, "i32(i32)");
            try {
                auto plan = prepare::plan_managed(table, table.entry({0, token}));
                const auto program = runtime::compile_calls(plan, state);
                for (std::size_t i = 0; i < 4; ++i) {
                    interp::Execution exec{5000000};
                    runtime::CallStatus status{};
                    const auto got = runtime::invoke_calls(program, state, &seeds[i], 1, exec, {}, &status, &services);
                    if (got != tc.expected[i]) {
                        std::fprintf(stderr, "PARSE MISMATCH %s seed=%d stress=%d got=%d expected=%d\n",
                                     tc.name, seeds[i], stress_gc ? 1 : 0, got, tc.expected[i]);
                        check(false, "parse differential mismatch");
                    }
                }
                ++parse_passed;
                if (!stress_gc) {
                    std::printf("  LIVE PARSE MATCH: %s (4/4 seeds)\n", tc.name);
                }
            } catch (const Failure& f) {
                check(f.token != 0x06008369u, "Parse/Convert case must NOT fail on 06008369 BitCast");
                if (!stress_gc) {
                    std::printf("  PARSE CLEARED BitCast -> downstream token=%08x il=%08x (%s): %s\n",
                                f.token, f.il_offset, tc.name, f.reason);
                }
            }
        }
        if (!stress_gc) {
            std::printf("Mode 2 Parse/Convert summary: %u/6 full E2E MATCH, 6/6 cleared 06008369 BitCast\n",
                        parse_passed);
        }
    }

    // Negative controls (must all reject at plan time with Error::Unsupported).
    const char* negative_cases[] = {
        "NegStringIdentity", "NegObjectIdentity", "NegWrongSize",
        "NegReadOnlyToWritableSpan", "NegWritableToReadOnlySpan", "NegDifferentSpanElem",
        "NegCrossPaddedToLong", "NegCrossValueTupleToLong", "NegCrossGcRefStruct",
        "NegCrossAutoStruct", "NegCrossEmptyStruct", "NegWidenReadonlyWrap"
    };
    for (const auto* name : negative_cases) {
        const auto token = cases.resolve_i32("Nova.Tests.BitCastIdentityCases", name, "i32(i32)");
        expect_failure([&] { (void)prepare::plan_managed(table, table.entry({0, token})); });
    }
    std::printf("Mode 2 negative controls (12/12 rejected before execution): ALL PASS\n");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2 || argc == 4, "usage: bit_cast_identity_test <CoreLib.dll> [<fx_dir> <Cases.dll>]");
        const loader::FrameworkInput core(view(read_bytes(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        if (argc == 2) {
            test_unit_and_tamper(core);
        } else {
            const std::string fx_dir(argv[2]);
            const loader::FrameworkInput runtime_asm(
                view(read_bytes((fx_dir + "/System.Runtime.dll").c_str())), "win-x64",
                loader::FrameworkRole::Runtime);
            const loader::FrameworkInput memory_asm(
                view(read_bytes((fx_dir + "/System.Memory.dll").c_str())), "win-x64",
                loader::FrameworkRole::Additional);
            const loader::FrameworkInput collections_asm(
                view(read_bytes((fx_dir + "/System.Collections.dll").c_str())), "win-x64",
                loader::FrameworkRole::Collections);
            const metadata::CliImage cases(view(read_bytes(argv[3])));
            test_e2e(core, runtime_asm, memory_asm, collections_asm, cases);
        }
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Failure: %s code=%u token=%08x il=%08x\n",
                     failure.reason, static_cast<unsigned>(failure.code), failure.token, failure.il_offset);
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "Error: %s\n", failure.what());
    }
    return 1;
}
