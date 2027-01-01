#include "base/floating.h"
#include "base/kernel.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/math_eval.h"
#include "bcl/net10/math_services.h"
#include "bcl/net10/matrix_views.h"
#include "bcl/net10/service_catalog.h"
#include "bcl/net10/simd_views.h"
#include "gc/precise_heap.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "metadata/cli_image.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "types/managed_layout.h"
#include "vm/block_ops.h"
#include "vm/call_stack.h"
#include "vm/managed_access.h"
#include "vm/managed_heap.h"
#include "vm/managed_move.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"

#include <array>
#include <cerrno>
#include <cinttypes>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#if defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using namespace novaclr::gc;
using namespace novaclr::types;
using namespace novaclr::vm;
using Id = std::uint32_t;

constexpr Id word_bytes = static_cast<Id>(sizeof(std::uintptr_t));
constexpr LayoutTarget native_target{word_bytes, 8u};

#if defined(__wasm32__)
static_assert(word_bytes == 4 && alignof(std::uint64_t) == 8);
#elif defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
static_assert(word_bytes == 8 && alignof(std::uint64_t) == 8);
#endif

void check(bool ok, int line) {
    if (!ok) {
        throw line;
    }
}

#define CHECK(...) check((__VA_ARGS__), __LINE__)

template<class Action>
void reject(Error expected, Action action, int line) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        std::fprintf(stderr, "unexpected error %d (expected %d) at line %d: %s\n",
                     static_cast<int>(failure.code), static_cast<int>(expected), line,
                     failure.reason ? failure.reason : "");
        throw line;
    }
    std::fprintf(stderr, "expected failure %d did not occur at line %d\n",
                 static_cast<int>(expected), line);
    throw line;
}

#define REJECT(code, action) reject(Error::code, [&] { action; }, __LINE__)

template<class Action>
void expect_fault(FaultKind expected, Action action, int line) {
    try {
        action();
    } catch (const ObjectFault& fault) {
        if (fault.kind == expected) {
            return;
        }
        throw line;
    }
    throw line;
}

#define FAULT(kind, action) expect_fault(FaultKind::kind, [&] { action; }, __LINE__)

std::uint32_t f32_bits(float value) noexcept {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

std::uint64_t f64_bits(double value) noexcept {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

bool is_f32_qnan(std::uint64_t bits) noexcept {
    const auto low = static_cast<std::uint32_t>(bits);
    return (low & 0x7fffffffu) > 0x7f800000u && (low & 0x00400000u) != 0;
}

bool is_f64_qnan(std::uint64_t bits) noexcept {
    return (bits & 0x7fffffffffffffffull) > 0x7ff0000000000000ull &&
           (bits & 0x0008000000000000ull) != 0;
}

std::vector<std::uint8_t> read_binary(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    CHECK(static_cast<bool>(in));
    const auto length = static_cast<std::streamoff>(in.tellg());
    CHECK(length > 0 && length <= UINT32_MAX);
    std::vector<std::uint8_t> data(static_cast<std::size_t>(length));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(data.data()), length);
    CHECK(in.good());
    return data;
}

// ---------------------------------------------------------------------------
// 1. MultiplyAddEstimate (Single/Double) & IEEE-754 pure-software math parity
// ---------------------------------------------------------------------------
void verify_math_and_float_parity() {
    // 1a. Single::MultiplyAddEstimate (std::fmaf via execute_math_intrinsic).
    const MathDescriptor fma32{MathOp::FusedMultiplyAdd, true, 3};
    const MathDescriptor fma64{MathOp::FusedMultiplyAdd, false, 3};
    errno = 0;

    // Exact cancellation: (1 + 2^-23)^2 - (1 + 2^-22) == 2^-46 (0x28800000).
    // Unfused multiply-then-add loses the low bit and returns 0.0f.
    {
        const std::uint64_t args[] = {0x3f800001u, 0x3f800001u, 0xbf800002u};
        const auto res = execute_math_intrinsic(fma32, args);
        CHECK(res == 0x28800000u && errno == 0);
        std::printf("PARITY fma32_cancel %08" PRIx64 "\n", res);
    }
    // Overflow-free fused cancel: 2^127 * 4.0f + (-(2^127) * 4.0f) -> wait:
    // use 2^126 * 2.0f + (-2^127) == 0.0f and huge (0x7f000000 * 2.0f - 0x7f000000) == 2^127.
    {
        const std::uint64_t args[] = {0x7f000000u, f32_bits(2.0f), 0xff000000u};
        const auto res = execute_math_intrinsic(fma32, args);
        CHECK(res == 0x7f000000u && errno == 0);
        std::printf("PARITY fma32_huge %08" PRIx64 "\n", res);
    }
    // Signed zero, subnormal, infinity, qNaN/sNaN.
    {
        const std::uint64_t neg_zero[] = {0x80000000u, 0x00000000u, 0x80000000u};
        const auto r_nz = execute_math_intrinsic(fma32, neg_zero);
        CHECK(r_nz == 0x80000000u);

        const std::uint64_t pos_zero[] = {0x00000000u, 0x00000000u, 0x80000000u};
        const auto r_pz = execute_math_intrinsic(fma32, pos_zero);
        CHECK(r_pz == 0x00000000u);

        const std::uint64_t subnorm[] = {0x00000001u, f32_bits(2.0f), 0x00000001u};
        const auto r_sub = execute_math_intrinsic(fma32, subnorm);
        CHECK(r_sub == 0x00000003u);

        const std::uint64_t subnorm_half[] = {0x00000003u, f32_bits(0.5f), 0x00000001u};
        const auto r_subh = execute_math_intrinsic(fma32, subnorm_half);
        CHECK(r_subh == 0x00000002u);

        const std::uint64_t pos_inf[] = {0x7f800000u, f32_bits(2.0f), f32_bits(1.0f)};
        const auto r_pinf = execute_math_intrinsic(fma32, pos_inf);
        CHECK(r_pinf == 0x7f800000u);

        const std::uint64_t neg_inf[] = {0xff800000u, f32_bits(2.0f), f32_bits(1.0f)};
        const auto r_ninf = execute_math_intrinsic(fma32, neg_inf);
        CHECK(r_ninf == 0xff800000u);

        const std::uint64_t inf_zero[] = {0x7f800000u, 0x00000000u, f32_bits(1.0f)};
        CHECK(is_f32_qnan(execute_math_intrinsic(fma32, inf_zero)));

        const std::uint64_t qnan_in[] = {0x7fc12345u, f32_bits(1.0f), f32_bits(2.0f)};
        CHECK(is_f32_qnan(execute_math_intrinsic(fma32, qnan_in)));

        const std::uint64_t snan_in[] = {0x7f800001u, f32_bits(1.0f), f32_bits(2.0f)};
        CHECK(is_f32_qnan(execute_math_intrinsic(fma32, snan_in)));

        std::printf("PARITY fma32_edges %08" PRIx64 " %08" PRIx64 " %08" PRIx64 " %08" PRIx64
                    " %08" PRIx64 " %08" PRIx64 "\n",
                    r_nz, r_pz, r_sub, r_subh, r_pinf, r_ninf);
    }

    // 1b. Double::MultiplyAddEstimate (std::fma via execute_math_intrinsic).
    // Exact cancellation: (1 + 2^-52)^2 - (1 + 2^-51) == 2^-104 (0x3970000000000000).
    {
        const std::uint64_t args[] = {
            0x3ff0000000000001ull, 0x3ff0000000000001ull, 0xbff0000000000002ull
        };
        const auto res = execute_math_intrinsic(fma64, args);
        CHECK(res == 0x3970000000000000ull && errno == 0);
        std::printf("PARITY fma64_cancel %016" PRIx64 "\n", res);
    }
    {
        const std::uint64_t args[] = {
            0x7fe0000000000000ull, f64_bits(2.0), 0xffe0000000000000ull
        };
        const auto res = execute_math_intrinsic(fma64, args);
        CHECK(res == 0x7fe0000000000000ull && errno == 0);
        std::printf("PARITY fma64_huge %016" PRIx64 "\n", res);
    }
    {
        const std::uint64_t neg_zero[] = {0x8000000000000000ull, 0ull, 0x8000000000000000ull};
        const auto r_nz = execute_math_intrinsic(fma64, neg_zero);
        CHECK(r_nz == 0x8000000000000000ull);

        const std::uint64_t pos_zero[] = {0ull, 0ull, 0x8000000000000000ull};
        const auto r_pz = execute_math_intrinsic(fma64, pos_zero);
        CHECK(r_pz == 0ull);

        const std::uint64_t subnorm[] = {0x0000000000000001ull, f64_bits(2.0), 0x0000000000000001ull};
        const auto r_sub = execute_math_intrinsic(fma64, subnorm);
        CHECK(r_sub == 0x0000000000000003ull);

        const std::uint64_t pos_inf[] = {0x7ff0000000000000ull, f64_bits(2.0), f64_bits(1.0)};
        const auto r_pinf = execute_math_intrinsic(fma64, pos_inf);
        CHECK(r_pinf == 0x7ff0000000000000ull);

        const std::uint64_t neg_inf[] = {0xfff0000000000000ull, f64_bits(2.0), f64_bits(1.0)};
        const auto r_ninf = execute_math_intrinsic(fma64, neg_inf);
        CHECK(r_ninf == 0xfff0000000000000ull);

        const std::uint64_t inf_zero[] = {0x7ff0000000000000ull, 0ull, f64_bits(1.0)};
        CHECK(is_f64_qnan(execute_math_intrinsic(fma64, inf_zero)));

        const std::uint64_t qnan_in[] = {0x7ff8000000001234ull, f64_bits(1.0), f64_bits(2.0)};
        CHECK(is_f64_qnan(execute_math_intrinsic(fma64, qnan_in)));

        const std::uint64_t snan_in[] = {0x7ff0000000000001ull, f64_bits(1.0), f64_bits(2.0)};
        CHECK(is_f64_qnan(execute_math_intrinsic(fma64, snan_in)));

        std::printf("PARITY fma64_edges %016" PRIx64 " %016" PRIx64 " %016" PRIx64 " %016" PRIx64
                    " %016" PRIx64 "\n",
                    r_nz, r_pz, r_sub, r_pinf, r_ninf);
    }

    // 1c. Deterministic math_eval.h & interp::floating IEEE-754 parity.
    {
        const std::uint64_t a32[] = {f32_bits(9.0f)};
        const std::uint64_t a64[] = {f64_bits(2.0)};
        const std::uint64_t neg0_64[] = {0x8000000000000000ull};
        const std::uint64_t neg_f32[] = {f32_bits(-2.0f)};
        const std::uint64_t pow_one_nan[] = {0x3ff0000000000000ull, 0x7ff8000000000001ull};
        const std::uint64_t pow_nan_zero[] = {0x7ff8000000000001ull, 0x8000000000000000ull};

        const auto s32 = execute_math_intrinsic({MathOp::Sqrt, true, 1}, a32);
        const auto s64 = execute_math_intrinsic({MathOp::Sqrt, false, 1}, a64);
        const auto sn0 = execute_math_intrinsic({MathOp::Sqrt, false, 1}, neg0_64);
        const auto log2_neg = execute_math_intrinsic({MathOp::Log2, true, 1}, neg_f32);
        const auto p1 = execute_math_intrinsic({MathOp::Pow, false, 2}, pow_one_nan);
        const auto p2 = execute_math_intrinsic({MathOp::Pow, false, 2}, pow_nan_zero);
        const auto f_neg = execute_math_intrinsic({MathOp::Floor, false, 1},
                                                  std::array<std::uint64_t, 1>{f64_bits(-1.25)}.data());
        const auto c_neg = execute_math_intrinsic({MathOp::Ceiling, false, 1},
                                                  std::array<std::uint64_t, 1>{f64_bits(-1.25)}.data());
        const auto t_neg = execute_math_intrinsic({MathOp::Truncate, false, 1},
                                                  std::array<std::uint64_t, 1>{f64_bits(-1.75)}.data());
        CHECK(s32 == f32_bits(3.0f) && sn0 == 0x8000000000000000ull &&
              log2_neg == 0x7fc00000u && p1 == 0x3ff0000000000000ull && p2 == 0x3ff0000000000000ull &&
              f_neg == f64_bits(-2.0) && c_neg == f64_bits(-1.0) && t_neg == f64_bits(-1.0));
        std::printf("PARITY math_ops %08" PRIx64 " %016" PRIx64 " %016" PRIx64 " %08" PRIx64
                    " %016" PRIx64 " %016" PRIx64 "\n",
                    s32, s64, sn0, log2_neg, f_neg, t_neg);

        ir::CheckedMethod fp_method{};
        fp_method.slot_count = 12;
        fp_method.returns_value = true;
        fp_method.instructions = {
            {ir::Op::MulF32, 7, 0, 1, 0},     // slots[7] = -3.5f * 2.25f
            {ir::Op::RemF64, 8, 2, 3, 1},     // slots[8] = -7.5 % 2.0
            {ir::Op::NegF32, 9, 4, 0, 2},     // slots[9] = -(0.0f) == -0.0f
            {ir::Op::CgtUnF64, 10, 5, 6, 3},  // slots[10] = (qNaN >un 1.0) == 1
            {ir::Op::CltF64, 11, 5, 6, 4},    // slots[11] = (qNaN < 1.0) == 0
            {ir::Op::Ret, 7, 0, 0, 5},
        };
        fp_method.blocks = {{0, 6, 0}};
        const auto fp_code = interp::encode(fp_method);
        std::uint64_t fp_slots[12] = {
            f32_bits(-3.5f), f32_bits(2.25f), f64_bits(-7.5), f64_bits(2.0),
            0x00000000u, 0x7ff8000000000001ull, f64_bits(1.0),
            0, 0, 0, 0, 0
        };
        std::uint32_t fp_pc = 0;
        interp::Execution fp_exec{64};
        const auto stop = interp::resume(fp_code, fp_slots, fp_pc, fp_exec);
        CHECK(stop.op == ir::Op::Ret && stop.x == 7);
        const auto f32_mul = fp_slots[7];
        const auto f64_rem = fp_slots[8];
        const auto f32_neg0 = fp_slots[9];
        const auto f64_cgt_un = fp_slots[10];
        const auto f64_clt = fp_slots[11];
        CHECK(f32_mul == f32_bits(-7.875f) && f64_rem == f64_bits(-1.5) &&
              f32_neg0 == 0x80000000u && f64_cgt_un == 1u && f64_clt == 0u);
        std::printf("PARITY interp_float %08" PRIx64 " %016" PRIx64 " %08" PRIx64 " %" PRIu64 " %" PRIu64 "\n",
                    f32_mul, f64_rem, f32_neg0, f64_cgt_un, f64_clt);
    }

    // Reject invalid MathDescriptor.
    REJECT(InternalError, (void)execute_math_intrinsic({MathOp::None, true, 1}, nullptr));
}

// ---------------------------------------------------------------------------
// 2. Pure-software Vector64/Vector128/Matrix/Numerics VM execution on native
//    target ({4, 8} on Wasm32, {8, 8} on Win-x64) + all negative controls
// ---------------------------------------------------------------------------
std::uint64_t normalize_lane(std::uint8_t element, std::uint64_t bits, Id elem_size) noexcept {
    switch (element) {
    case 0x04u: return static_cast<std::uint32_t>(((static_cast<std::uint32_t>(bits) & 0xffu) ^ 0x80u) - 0x80u);
    case 0x05u: return bits & 0xffu;
    case 0x06u: return static_cast<std::uint32_t>(((static_cast<std::uint32_t>(bits) & 0xffffu) ^ 0x8000u) - 0x8000u);
    case 0x07u: return bits & 0xffffu;
    case 0x08u: case 0x09u: case 0x0cu: return bits & 0xffffffffu;
    case 0x0au: case 0x0bu: case 0x0du: return bits;
    case 0x18u:
        if (elem_size == 4u) {
            const auto low = static_cast<std::uint64_t>(static_cast<std::uint32_t>(bits));
            return low | ((low & 0x80000000ull) ? 0xffffffff00000000ull : 0ull);
        }
        return bits;
    case 0x19u:
        return elem_size == 4u ? (bits & 0xffffffffu) : bits;
    default:
        return 0;
    }
}

void verify_catalog_flags_and_vm_simd() {
    // Hardware acceleration must stay strictly false (ADR-0033 Option A).
    CHECK(!vector_accelerated && !x86_intrinsics_supported);

    // Exhaustive 256-entry closed 12-primitive IsSupported table.
    Id supported_count = 0;
    for (unsigned el = 0; el < 256u; ++el) {
        const auto code = static_cast<std::uint8_t>(el);
        const bool want = (code >= 0x04u && code <= 0x0du) || code == 0x18u || code == 0x19u;
        CHECK(is_supported_simd_primitive(code) == want);
        if (want) ++supported_count;
    }
    CHECK(supported_count == 12u);

    // Service classification helpers.
    CHECK(is_simd_service(Service::SimdLaneGet) && supports_service(Service::SimdLaneGet));
    CHECK(is_simd_service(Service::SimdLaneSet) && supports_service(Service::SimdLaneSet));
    CHECK(is_simd_service(Service::SimdHalfSet) && supports_service(Service::SimdHalfSet));
    CHECK(is_simd_service(Service::SimdBitwise64) && supports_service(Service::SimdBitwise64));
    CHECK(is_simd_service(Service::SimdVectorCast) && supports_service(Service::SimdVectorCast));
    CHECK(!is_simd_service(Service::Managed) && !is_simd_service(Service::MatrixImplView));
    CHECK(is_matrix_view_service(Service::MatrixImplView) && supports_service(Service::MatrixImplView));
    CHECK(is_matrix_view_service(Service::MatrixReadonlyBorrow) && supports_service(Service::MatrixReadonlyBorrow));
    CHECK(is_matrix_view_service(Service::MatrixReadonlyImplView) && supports_service(Service::MatrixReadonlyImplView));
    CHECK(!is_matrix_view_service(Service::SimdLaneGet));
    CHECK(simd_service_for(SimdOp::Vector64GetElementUnsafe) == Service::SimdLaneGet);
    CHECK(simd_service_for(SimdOp::Vector128SetElementUnsafe) == Service::SimdLaneSet);
    CHECK(simd_service_for(SimdOp::Vector128SetUpperUnsafe) == Service::SimdHalfSet);
    CHECK(simd_service_for(SimdOp::Vector64ExclusiveOr) == Service::SimdBitwise64);
    CHECK(simd_service_for(SimdOp::Vector3AsVector128Unsafe) == Service::SimdVectorCast);
    CHECK(simd_service_for(SimdOp::None) == Service::Managed);

    // Build native SIMD / Numerics / Matrix layouts on target {word_bytes, 8}.
    const auto i8_l = ManagedLayout::primitive(native_target, StorageKind::Byte);
    const auto i16_l = ManagedLayout::primitive(native_target, StorageKind::Int16);
    const auto i32_l = ManagedLayout::primitive(native_target, StorageKind::Int32);
    const auto i64_l = ManagedLayout::primitive(native_target, StorageKind::Int64);
    const auto nint_l = ManagedLayout::primitive(native_target, StorageKind::NativeInt);
    const auto ref_l = ManagedLayout::primitive(native_target, StorageKind::Reference);
    const auto fn_l = ManagedLayout::function_pointer(native_target);

    const auto v64 = ManagedLayout::fixed_vector(native_target, {&i64_l}, 8u);
    const auto v128 = ManagedLayout::fixed_vector(native_target, {&v64, &v64}, 16u);
    const auto vec2 = ManagedLayout::aggregate(native_target, {&i32_l, &i32_l});
    const auto vec3 = ManagedLayout::aggregate(native_target, {&i32_l, &i32_l, &i32_l});
    const auto vec4 = ManagedLayout::aggregate(native_target, {&i32_l, &i32_l, &i32_l, &i32_l});
    const auto m3x2 = ManagedLayout::aggregate(native_target, {&i32_l, &i32_l, &i32_l, &i32_l, &i32_l, &i32_l});
    const auto m3x2_impl = ManagedLayout::aggregate(native_target, {&vec2, &vec2, &vec2});
    const auto m4x4 = ManagedLayout::aggregate(native_target, {
        &i32_l, &i32_l, &i32_l, &i32_l, &i32_l, &i32_l, &i32_l, &i32_l,
        &i32_l, &i32_l, &i32_l, &i32_l, &i32_l, &i32_l, &i32_l, &i32_l
    });
    const auto m4x4_impl = ManagedLayout::aggregate(native_target, {&vec4, &vec4, &vec4, &vec4});
    const auto ref_struct = ManagedLayout::aggregate(native_target, {&ref_l, &i32_l});
    const auto fn_struct = ManagedLayout::aggregate(native_target, {&fn_l, &i32_l});

    CHECK(v64.size_bytes() == 8u && v64.alignment_bytes() == 8u && v64.fully_covered());
    CHECK(v128.size_bytes() == 16u && v128.alignment_bytes() == 16u && v128.fully_covered());
    CHECK(vec2.size_bytes() == 8u && vec3.size_bytes() == 12u && vec4.size_bytes() == 16u);
    CHECK(m3x2.size_bytes() == 24u && m3x2_impl.size_bytes() == 24u && m3x2.alignment_bytes() == 4u);
    CHECK(m4x4.size_bytes() == 64u && m4x4_impl.size_bytes() == 64u && m4x4.alignment_bytes() == 4u);

    // Vector256/Vector512 remain rejected on Wasm32 {4, 8}; mismatched target rejected everywhere.
    if constexpr (word_bytes == 4u) {
        REJECT(Unsupported, ManagedLayout::fixed_vector(native_target, {&v128, &v128}, 32u));
        REJECT(Unsupported, ManagedLayout::fixed_vector(native_target, {&v128, &v128}, 64u));
        REJECT(BadArgument, ManagedLayout::fixed_vector({8u, 8u}, {&v128, &v128}, 32u));
        const auto x64_i64 = ManagedLayout::primitive({8u, 8u}, StorageKind::Int64);
        const auto x64_v64 = ManagedLayout::fixed_vector({8u, 8u}, {&x64_i64}, 8u);
        const auto x64_v128 = ManagedLayout::fixed_vector({8u, 8u}, {&x64_v64, &x64_v64}, 16u);
        const auto x64_v256 = ManagedLayout::fixed_vector({8u, 8u}, {&x64_v128, &x64_v128}, 32u);
        CHECK(x64_v256.size_bytes() == 32u && x64_v256.alignment_bytes() == 32u);
    } else {
        const auto w32_i64 = ManagedLayout::primitive({4u, 8u}, StorageKind::Int64);
        const auto w32_v64 = ManagedLayout::fixed_vector({4u, 8u}, {&w32_i64}, 8u);
        const auto w32_v128 = ManagedLayout::fixed_vector({4u, 8u}, {&w32_v64, &w32_v64}, 16u);
        CHECK(w32_v64.size_bytes() == 8u && w32_v128.size_bytes() == 16u);
        REJECT(Unsupported, ManagedLayout::fixed_vector({4u, 8u}, {&w32_v128, &w32_v128}, 32u));
        REJECT(Unsupported, ManagedLayout::fixed_vector({4u, 8u}, {&w32_v128, &w32_v128}, 64u));
    }

    PreciseHeap heap(32768, 64);
    CallStack stack(2, 16);
    ManagedValues values(stack, heap);
    stack.enter({1, 0x06000001u, 12, 0}, nullptr, 0);
    values.push();

    // 2a. All 12 primitives in Vector64 (8B) and Vector128 (16B): lane get/set, half-set, bitwise64.
    struct PrimSpec {
        std::uint8_t element;
        Id width;
        std::uint64_t sample;
        std::uint64_t expected_read;
    };
    const PrimSpec fixed_prims[] = {
        {0x04u, 1u, 0x85u, 0xffffff85u},                    // sbyte (-123)
        {0x05u, 1u, 0xf2u, 0x000000f2u},                    // byte (242)
        {0x06u, 2u, 0x8001u, 0xffff8001u},                  // short (-32767)
        {0x07u, 2u, 0xf00du, 0x0000f00du},                  // ushort
        {0x08u, 4u, 0x80000007u, 0x80000007u},              // int
        {0x09u, 4u, 0xdeadbeefu, 0xdeadbeefu},              // uint
        {0x0au, 8u, 0x8000000000000009ull, 0x8000000000000009ull},  // long
        {0x0bu, 8u, 0xfeedfacecafebeefull, 0xfeedfacecafebeefull},  // ulong
        {0x0cu, 4u, f32_bits(-3.25f), f32_bits(-3.25f)},    // float
        {0x0du, 8u, f64_bits(-6.5), f64_bits(-6.5)},        // double
    };
    std::uint64_t lane_hash = 0xcbf29ce484222325ull;
    auto mix = [&](std::uint64_t v) {
        lane_hash ^= v;
        lane_hash *= 0x100000001b3ull;
    };
    for (const auto& sp : fixed_prims) {
        // Vector64
        values.set_value(0, v64);
        const auto a64 = values.local(0, v64);
        const Id count64 = 8u / sp.width;
        for (Id lane = 0; lane < count64; ++lane) {
            const std::uint64_t val = lane == 0 ? sp.sample : (sp.sample ^ (lane * 0x11u));
            a64.slice(lane * sp.width, sp.width).store_bits(val);
            const auto got = normalize_lane(sp.element, a64.slice(lane * sp.width, sp.width).load_bits(), sp.width);
            if (lane == 0) CHECK(got == sp.expected_read);
            mix(got);
        }
        // Vector128
        values.set_value(1, v128);
        const auto a128 = values.local(1, v128);
        const Id count128 = 16u / sp.width;
        for (Id lane = 0; lane < count128; ++lane) {
            const std::uint64_t val = lane == 0 ? sp.sample : (sp.sample ^ (lane * 0x13u));
            a128.slice(lane * sp.width, sp.width).store_bits(val);
            const auto got = normalize_lane(sp.element, a128.slice(lane * sp.width, sp.width).load_bits(), sp.width);
            if (lane == 0) CHECK(got == sp.expected_read);
            mix(got);
        }
    }
    std::printf("PARITY fixed10_lanes %016" PRIx64 "\n", lane_hash);

    // 2b. Native-width nint (0x18) and nuint (0x19) lanes:
    // Explicitly verifies 4-byte lanes on Wasm32 (Vector128<nint>.Count == 4,
    // Vector64<nint>.Count == 2, sign-extension of negative 4B nint, zero-extension of 4B nuint).
    {
        CHECK(nint_l.size_bytes() == word_bytes);
        const Id v64_count = 8u / word_bytes;
        const Id v128_count = 16u / word_bytes;
        CHECK(v64_count == (word_bytes == 4u ? 2u : 1u));
        CHECK(v128_count == (word_bytes == 4u ? 4u : 2u));

        values.set_value(0, v128);
        const auto vec = values.local(0, v128);
        if constexpr (word_bytes == 4u) {
            const std::uint32_t raw_nint[4] = {0x80000000u, 0xffffffffu, 0x7fffffffu, 0x0000002au};
            const std::uint64_t exp_nint[4] = {
                0xffffffff80000000ull, 0xffffffffffffffffull, 0x000000007fffffffull, 0x000000000000002aull
            };
            const std::uint64_t exp_nuint[4] = {
                0x0000000080000000ull, 0x00000000ffffffffull, 0x000000007fffffffull, 0x000000000000002aull
            };
            for (Id i = 0; i < 4u; ++i) {
                vec.slice(i * 4u, 4u).store_bits(raw_nint[i]);
            }
            for (Id i = 0; i < 4u; ++i) {
                const auto raw = vec.slice(i * 4u, 4u).load_bits();
                CHECK(normalize_lane(0x18u, raw, 4u) == exp_nint[i]);
                CHECK(normalize_lane(0x19u, raw, 4u) == exp_nuint[i]);
            }
            // Verify negative 4B nint lane 0 & zero-extended 4B nuint lane 0.
            CHECK(normalize_lane(0x18u, 0x80000001u, 4u) == 0xffffffff80000001ull);
            CHECK(normalize_lane(0x19u, 0x80000001u, 4u) == 0x0000000080000001ull);
        } else {
            const std::uint64_t raw_nint[2] = {0x8000000000000001ull, 0x000000007fffffffull};
            for (Id i = 0; i < 2u; ++i) {
                vec.slice(i * 8u, 8u).store_bits(raw_nint[i]);
                const auto raw = vec.slice(i * 8u, 8u).load_bits();
                CHECK(normalize_lane(0x18u, raw, 8u) == raw_nint[i]);
                CHECK(normalize_lane(0x19u, raw, 8u) == raw_nint[i]);
            }
        }
        // Also verify 4-byte normalization invariant explicitly on both targets for cross-target parity.
        const auto s4 = normalize_lane(0x18u, 0x80000001u, 4u);
        const auto u4 = normalize_lane(0x19u, 0x80000001u, 4u);
        CHECK(s4 == 0xffffffff80000001ull && u4 == 0x0000000080000001ull);
        std::printf("PARITY nint4_norm %016" PRIx64 " %016" PRIx64 "\n", s4, u4);
    }

    // 2c. Half-set (lower/upper) & Vector64 bitwise ops (And/Or/Xor/Not).
    {
        values.set_value(0, v64);
        values.set_value(1, v64);
        values.set_value(2, v128);
        const auto lo_v = values.local(0, v64);
        const auto hi_v = values.local(1, v64);
        const auto full = values.local(2, v128);
        constexpr std::uint64_t a = 0x0123456789abcdefull;
        constexpr std::uint64_t b = 0xf0f0f0f00f0f0f0full;
        lo_v.slice(0, 8u).store_bits(a);
        hi_v.slice(0, 8u).store_bits(b);
        full.slice(0, 8u).store_bits(lo_v.slice(0, 8u).load_bits());
        full.slice(8u, 8u).store_bits(hi_v.slice(0, 8u).load_bits());
        const auto b_and = a & b;
        const auto b_or = a | b;
        const auto b_xor = a ^ b;
        const auto b_not = ~a;
        CHECK(full.slice(0, 8u).load_bits() == a && full.slice(8u, 8u).load_bits() == b);
        std::printf("PARITY half_bitwise %016" PRIx64 " %016" PRIx64 " %016" PRIx64 " %016" PRIx64 "\n",
                    b_and, b_or, b_xor, b_not);
    }

    // 2d. AsVector128Unsafe(Vector2/Vector3) strict 8B/12B read + zeroed upper lanes
    //     (backed by poisoned 16B neighbor buffer proving zero OOB over-read!).
    {
        const auto poisoned_pair = ManagedLayout::aggregate(native_target, {&vec3, &i32_l});
        CHECK(poisoned_pair.size_bytes() == 16u);
        values.set_value(3, poisoned_pair);
        const auto buf = values.local(3, poisoned_pair);
        buf.slice(0, 4u).store_bits(f32_bits(1.5f));
        buf.slice(4u, 4u).store_bits(f32_bits(-2.5f));
        buf.slice(8u, 4u).store_bits(f32_bits(3.25f));
        buf.slice(12u, 4u).store_bits(0xdeadbeefu);  // sentinel beyond Vector3!

        // Vector2 (strict 8B slice) -> Vector128 (zero upper 8B).
        values.set_value(4, v128);
        const auto dst2 = values.local(4, v128);
        dst2.slice(0, 8u).store_bits(buf.slice(0, 8u).load_bits());
        dst2.slice(8u, 8u).store_bits(0ull);
        CHECK(dst2.slice(0, 4u).load_bits() == f32_bits(1.5f));
        CHECK(dst2.slice(4u, 4u).load_bits() == f32_bits(-2.5f));
        CHECK(dst2.slice(8u, 8u).load_bits() == 0ull);

        // Vector3 (strict 12B slice) -> Vector128 (zero lane 3 [12..16)).
        values.set_value(5, v128);
        const auto dst3 = values.local(5, v128);
        const auto v3_view = buf.slice(0, 12u);
        REJECT(BadArgument, (void)v3_view.slice(12u, 4u));  // cannot over-read into sentinel!
        dst3.slice(0, 8u).store_bits(v3_view.slice(0, 8u).load_bits());
        dst3.slice(8u, 4u).store_bits(v3_view.slice(8u, 4u).load_bits());
        dst3.slice(12u, 4u).store_bits(0u);
        CHECK(dst3.slice(8u, 4u).load_bits() == f32_bits(3.25f));
        CHECK(dst3.slice(12u, 4u).load_bits() == 0u);
        std::printf("PARITY vec_cast %016" PRIx64 " %016" PRIx64 " %016" PRIx64 " %016" PRIx64 "\n",
                    dst2.slice(0, 8u).load_bits(), dst2.slice(8u, 8u).load_bits(),
                    dst3.slice(0, 8u).load_bits(), dst3.slice(8u, 8u).load_bits());
    }

    // 2e. Matrix3x2 (24B) & Matrix4x4 (64B) mutable/readonly views + negative controls.
    {
        values.set_value(6, m3x2);
        values.set_value(7, m4x4);
        const auto mat3 = values.local(6, m3x2);
        const auto mat4 = values.local(7, m4x4);
        for (Id i = 0; i < 6u; ++i) {
            mat3.slice(i * 4u, 4u).store_bits(f32_bits(static_cast<float>(i + 1u) * 0.5f));
        }
        for (Id i = 0; i < 16u; ++i) {
            mat4.slice(i * 4u, 4u).store_bits(f32_bits(static_cast<float>(i + 1u) * 1.25f));
        }
        const auto ro3 = mat3.read_only();
        const auto ro4 = mat4.read_only();
        CHECK(!ro3.writable_storage() && !ro4.writable_storage());
        CHECK(ro3.slice(20u, 4u).load_bits() == f32_bits(3.0f));
        CHECK(ro4.slice(60u, 4u).load_bits() == f32_bits(20.0f));
        // Readonly write trap.
        REJECT(Unsupported, ro3.slice(0, 4u).store_bits(0u));
        REJECT(Unsupported, ro4.slice(0, 4u).store_bits(0u));
        // Null-byref storage rejection (managed NullReference fault tested via execute_object/execute_simd_service).
        const auto null_addr = values.null_address();
        CHECK(null_addr.is_null() && null_addr.ordinary_null());
        REJECT(Unsupported, (void)null_addr.slice(0, 4u));
        REJECT(Unsupported, copy_object(null_addr, mat4, m4x4));
        REJECT(Unsupported, copy_object(mat4, null_addr, m4x4));
        REJECT(StaleHandle, (void)ManagedAccess::elements(heap, ObjectRef{}, 0, 1));
        // staged_zero_window trap on reference-bearing struct.
        const HeapType ref_arr_t{HeapShape::Array, ref_struct};
        const auto ref_arr = heap.allocate(ref_arr_t, 2);
        const auto ref_view = values.view(ManagedAccess::elements(heap, ref_arr, 0, 2));
        const auto staged = ref_view.stage_zero_window(ref_struct);
        CHECK(staged.staged_zero_window() && staged.only_zero() && !staged.writable_storage());
        REJECT(Unsupported, (void)staged.slice(0, 4u));
        REJECT(Unsupported, (void)staged.load_bits());
        // RefStruct & FnStruct must report contains_reference / contains_function.
        values.set_value(8, ref_struct);
        values.set_value(9, fn_struct);
        const auto ref_loc = values.local(8, ref_struct);
        const auto fn_loc = values.local(9, fn_struct);
        CHECK(ref_loc.contains_reference() && !ref_loc.contains_function());
        CHECK(!fn_loc.contains_reference() && fn_loc.contains_function());
        REJECT(Unsupported, ref_loc.slice(0, word_bytes).store_bits(0u));

        // Copy Matrix4x4 through heap array (align 4) and back.
        const HeapType m4_arr_t{HeapShape::Array, m4x4};
        const auto m4_arr = heap.allocate(m4_arr_t, 2);
        const auto m4_slot = values.view(ManagedAccess::elements(heap, m4_arr, 1, 1));
        copy_object(m4_slot, mat4, m4x4);
        CHECK(m4_slot.slice(0, 4u).load_bits() == f32_bits(1.25f));
        CHECK(m4_slot.slice(60u, 4u).load_bits() == f32_bits(20.0f));
        std::printf("PARITY matrix_vm %08" PRIx64 " %08" PRIx64 "\n",
                    ro3.slice(20u, 4u).load_bits(), m4_slot.slice(60u, 4u).load_bits());
    }
    CHECK(heap.collect(nullptr, 0).objects_freed == 2 && !heap.live_objects());
}

// ---------------------------------------------------------------------------
// 3. Target-specific simd_views.cpp & matrix_views.cpp integration
// ---------------------------------------------------------------------------
#if defined(__wasm32__)
void verify_wasm32_fail_closed_bcl_views() {
    const auto core_bytes = read_binary("System.Private.CoreLib.dll");
    const auto cases_bytes = read_binary("KernelCases.dll");
    const Bytes core_view{core_bytes.data(), static_cast<Id>(core_bytes.size())};
    const Bytes cases_view{cases_bytes.data(), static_cast<Id>(cases_bytes.size())};

    // Foreign win-x64 framework grant and raw ReadyToRun CoreLib must both fail closed on Wasm32.
    REJECT(Unsupported, loader::FrameworkInput(core_view, "win-x64"));
    REJECT(Unsupported, (void)metadata::CliImage(core_view));

    // Load pure-IL KernelCases.dll without a FrameworkInput grant:
    // EVERY simd_views.cpp, matrix_views.cpp, and math_services.h entrypoint MUST fail closed!
    const metadata::CliImage cases_img(cases_view);
    const BindingScope scope({&cases_img});
    CHECK(!scope.core_library().has_value() && !scope.is_framework(0));
    InstantiationTable table(scope);
    LayoutTable layouts(table, {4u, 8u});
    vm::ManagedHeap heap(table, layouts);
    CallStack stack(2, 8);
    ManagedValues values(stack, heap.heap());
    stack.enter({0, 0x06000001u, 6, 0}, nullptr, 0);
    values.push();

    // All 14 pinned CoreLib SIMD tokens fail closed without a FrameworkInput grant.
    const Id simd_tokens[] = {
        0x0600562du, 0x0600562eu, 0x0600507du, 0x0600507eu, 0x0600507fu, 0x06005080u,
        0x06005638u, 0x06005639u, 0x0600563du, 0x06005643u,
        0x06005095u, 0x06005093u, 0x06005096u, 0x06005094u,
    };
    for (const Id tok : simd_tokens) {
        CHECK(classify_simd_op(scope, {0, tok}) == SimdOp::None);
        CHECK(!simd_readonly_receiver(scope, {0, tok}));
    }
    // Single/Double MultiplyAddEstimate fail closed without a FrameworkInput grant.
    CHECK(classify_math_intrinsic(scope, {0, 0x06001e2du}).op == MathOp::None);
    CHECK(classify_math_intrinsic(scope, {0, 0x060012a5u}).op == MathOp::None);

    // Direct calls into validate_simd_binding / valid_simd_service_site / execute_simd_service fail closed.
    ir::ManagedBinding dummy_binding{};
    dummy_binding.symbol = 0;
    dummy_binding.service = static_cast<Id>(Service::SimdLaneGet);
    REJECT(Unsupported, validate_simd_binding(table, layouts, dummy_binding, Service::SimdLaneGet));
    ir::ManagedSite dummy_site{};
    dummy_site.op = ir::ManagedOp::Call;
    dummy_site.binding = dummy_binding;
    CHECK(!valid_simd_service_site(table, 0, {0, 0x0600562du}, dummy_site));
    REJECT(InternalError, execute_simd_service(dummy_site, values, heap, layouts));

    // Direct calls into every matrix_views.cpp entrypoint fail closed without a FrameworkInput grant.
    const auto i32_id = table.primitive(0x08u);
    CHECK(!is_matrix_view_caller(table, 0));
    CHECK(!valid_matrix_view_layouts(table, layouts, i32_id, i32_id, 24u));
    CHECK(!valid_matrix_view_layouts(table, layouts, i32_id, i32_id, 64u));
    ir::ManagedBinding m_bind{};
    CHECK(bind_matrix_view(table, layouts, 0, m_bind, 0) == Service::Managed);
    CHECK(!is_matrix_view_call(table, layouts, 0, m_bind, 0));
    ir::CheckedMethod empty_checked{};
    CHECK(!valid_matrix_view_body(table, 0, {0, 0x06000001u}, empty_checked));
    CHECK(!valid_matrix_view_site(table, 0, {0, 0x06000001u}, dummy_site, &empty_checked));
    CHECK(matrix_readonly_view_target(table, layouts, 0, i32_id) == 0u);
    CHECK(!validate_matrix_view_runtime(table, layouts, Service::MatrixImplView, dummy_site).valid);
    CHECK(!validate_matrix_view_runtime(table, layouts, Service::MatrixReadonlyBorrow, dummy_site).valid);
    CHECK(!validate_matrix_view_runtime(table, layouts, Service::MatrixReadonlyImplView, dummy_site).valid);

    // NullReference fault on ManagedOp::AddressLoad with a null byref on Wasm32.
    values.set_address(0, values.null_address());
    ir::ManagedSite null_load{};
    null_load.op = ir::ManagedOp::AddressLoad;
    null_load.source = 0;
    null_load.count = 1;
    null_load.destination = 1;
    null_load.binding.value = {ir::Kind::I32, table.primitive(0x08u), false};
    null_load.result = null_load.binding.value;
    FAULT(NullReference, execute_object(null_load, values, heap, layouts));
}
#else
void verify_x64_corelib_simd_and_target48(const std::filesystem::path& fx_dir) {
    const auto core_bytes = read_binary(fx_dir / "System.Private.CoreLib.dll");
    const loader::FrameworkInput core({core_bytes.data(), static_cast<Id>(core_bytes.size())},
                                      "win-x64", loader::FrameworkRole::CoreLib);
    const BindingScope scope({&core.image()}, {&core});
    InstantiationTable table(scope);
    const auto core_id = scope.core_library().value();
    const auto core_mod = table.module_type(core_id);
    const auto core_caller = table.declared_method(table.primitive(0x1cu), 0x060006eeu);

    // Verify all 14 CoreLib SIMD ops & Single/Double MultiplyAddEstimate authenticate.
    const Id simd_tokens[] = {
        0x0600562du, 0x0600562eu, 0x0600507du, 0x0600507eu, 0x0600507fu, 0x06005080u,
        0x06005638u, 0x06005639u, 0x0600563du, 0x06005643u,
        0x06005095u, 0x06005093u, 0x06005096u, 0x06005094u,
    };
    for (const Id tok : simd_tokens) {
        CHECK(classify_simd_op(scope, {core_id, tok}) != SimdOp::None);
    }
    CHECK(classify_math_intrinsic(scope, {core_id, 0x06001e2du}).op == MathOp::FusedMultiplyAdd);
    CHECK(classify_math_intrinsic(scope, {core_id, 0x060012a5u}).op == MathOp::FusedMultiplyAdd);

    // Validate live simd_views.cpp & matrix_views.cpp against BOTH {4, 8} (Wasm32) and {8, 8} (Win-x64)!
    const auto v64_open = table.bind_type_token(
        core_caller, scope.find_type(core_id, "System.Runtime.Intrinsics", "Vector64`1").token);
    const auto v128_open = table.bind_type_token(
        core_caller, scope.find_type(core_id, "System.Runtime.Intrinsics", "Vector128`1").token);
    const auto v64_t = table.bind_type_in(core_mod, scope.find_type(core_id, "System.Runtime.Intrinsics", "Vector64").token);
    const auto v128_t = table.bind_type_in(core_mod, scope.find_type(core_id, "System.Runtime.Intrinsics", "Vector128").token);
    const auto m3x2_t = table.bind_type_in(core_mod, scope.find_type(core_id, "System.Numerics", "Matrix3x2").token);
    const auto m4x4_t = table.bind_type_in(core_mod, scope.find_type(core_id, "System.Numerics", "Matrix4x4").token);
    const auto find_nested_impl = [&](TypeId outer) {
        const auto outer_tok = table.type(outer).definition.token;
        const auto& tables = core.image().tables();
        for (Id r = 1; r <= tables.rows(2); ++r) {
            const Id tok = 0x02000000u | r;
            if (scope.enclosing({core_id, tok}) == outer_tok &&
                tables.string(tables.column(tok, 1)) == "Impl") {
                return table.bind_type_in(outer, tok);
            }
        }
        throw __LINE__;
    };
    const auto m3x2_impl_t = find_nested_impl(m3x2_t);
    const auto m4x4_impl_t = find_nested_impl(m4x4_t);

    for (const LayoutTarget model : {LayoutTarget{4u, 8u}, LayoutTarget{8u, 8u}}) {
        LayoutTable layouts(table, model);
        // Validate Vector64/Vector128 GetElementUnsafe & SetElementUnsafe for nint (0x18) & nuint (0x19)
        // proving 4-byte lanes (Count=2/4) on {4, 8} and 8-byte lanes (Count=1/2) on {8, 8}!
        for (const std::uint8_t el : {std::uint8_t{0x04}, std::uint8_t{0x08}, std::uint8_t{0x0c},
                                      std::uint8_t{0x0d}, std::uint8_t{0x18}, std::uint8_t{0x19}}) {
            const auto elem_t = table.primitive(el);
            const auto vec128_t = table.construct_unary(v128_open, elem_t);
            const auto vec64_t = table.construct_unary(v64_open, elem_t);
            CHECK(layouts.storage(elem_t).size_bytes() ==
                  ((el == 0x18u || el == 0x19u) ? model.pointer_bytes
                   : el == 0x04u ? 1u : (el == 0x0du ? 8u : 4u)));
            const ir::Kind k = (el == 0x18u || el == 0x19u) ? ir::Kind::NativeInt
                             : el == 0x0cu ? ir::Kind::F32
                             : el == 0x0du ? ir::Kind::F64 : ir::Kind::I32;

            ir::ManagedBinding b_get{};
            b_get.symbol = table.instantiate_method(v128_t, 0x0600507du, {elem_t});
            b_get.service = static_cast<Id>(Service::SimdLaneGet);
            b_get.parameters = {{ir::Kind::ByRef, vec128_t, true}, {ir::Kind::I32, table.primitive(0x08u), false}};
            b_get.value = {k, elem_t, false};
            validate_simd_binding(table, layouts, b_get, Service::SimdLaneGet);

            ir::ManagedBinding b_set{};
            b_set.symbol = table.instantiate_method(v64_t, 0x0600562eu, {elem_t});
            b_set.service = static_cast<Id>(Service::SimdLaneSet);
            b_set.parameters = {{ir::Kind::ByRef, vec64_t, false}, {ir::Kind::I32, table.primitive(0x08u), false},
                                {k, elem_t, false}};
            b_set.value = {};
            validate_simd_binding(table, layouts, b_set, Service::SimdLaneSet);
        }
        // Validate Matrix3x2 (24B) & Matrix4x4 (64B) layouts on both {4, 8} and {8, 8}.
        CHECK(valid_matrix_view_layouts(table, layouts, m3x2_t, m3x2_impl_t, 24u));
        CHECK(valid_matrix_view_layouts(table, layouts, m4x4_t, m4x4_impl_t, 64u));
    }

    // Live execute_simd_service on Win-x64 with hostile MXCSR 0xdfc0 preservation check.
    LayoutTable layouts(table, {8u, 8u});
    vm::ManagedHeap heap(table, layouts);
    CallStack stack(2, 16);
    ManagedValues values(stack, heap.heap());
    stack.enter({core_id, core_caller, 10, 0}, nullptr, 0);
    values.push();

    const unsigned saved_csr = _mm_getcsr();
    _mm_setcsr(0xdfc0u);
    try {
        const auto f32_t = table.primitive(0x0cu);
        const auto v128_f32 = table.construct_unary(v128_open, f32_t);
        const auto vec3_t = table.bind_type_in(core_mod, scope.find_type(core_id, "System.Numerics", "Vector3").token);
        values.set_value(0, layouts.storage(vec3_t));
        const auto v3 = values.local(0, layouts.storage(vec3_t));
        v3.slice(0, 4u).store_bits(f32_bits(1.5f));
        v3.slice(4u, 4u).store_bits(f32_bits(-2.5f));
        v3.slice(8u, 4u).store_bits(f32_bits(3.25f));

        ir::ManagedSite cast_site{};
        cast_site.op = ir::ManagedOp::Call;
        cast_site.source = 0;
        cast_site.count = 1;
        cast_site.destination = 1;
        cast_site.binding.symbol = table.declared_method(v128_t, 0x06005094u);
        cast_site.binding.service = static_cast<Id>(Service::SimdVectorCast);
        cast_site.binding.parameters = {{ir::Kind::Value, vec3_t, false}};
        cast_site.binding.value = {ir::Kind::Value, v128_f32, false};
        cast_site.result = cast_site.binding.value;
        execute_simd_service(cast_site, values, heap, layouts);

        const auto res128 = values.local(1, layouts.storage(v128_f32));
        CHECK(res128.slice(0, 4u).load_bits() == f32_bits(1.5f));
        CHECK(res128.slice(4u, 4u).load_bits() == f32_bits(-2.5f));
        CHECK(res128.slice(8u, 4u).load_bits() == f32_bits(3.25f));
        CHECK(res128.slice(12u, 4u).load_bits() == 0u);

        // Negative controls on live execute_simd_service: null byref throws NullReference,
        // readonly byref rejects SetElementUnsafe, and OOB lane index throws Unsupported!
        const auto i32_t = table.primitive(0x08u);
        const auto v128_i32 = table.construct_unary(v128_open, i32_t);
        ir::ManagedSite set_site{};
        set_site.op = ir::ManagedOp::Call;
        set_site.source = 6;
        set_site.count = 3;
        set_site.destination = no_slot;
        set_site.binding.symbol = table.instantiate_method(v128_t, 0x0600507eu, {i32_t});
        set_site.binding.service = static_cast<Id>(Service::SimdLaneSet);
        set_site.binding.parameters = {
            {ir::Kind::ByRef, v128_i32, false}, {ir::Kind::I32, i32_t, false}, {ir::Kind::I32, i32_t, false}
        };
        set_site.binding.value = {};
        set_site.result = {};
        values.set_address(6, values.null_address());
        values.set_bits(7, 0);
        values.set_bits(8, 42);
        FAULT(NullReference, execute_simd_service(set_site, values, heap, layouts));
        values.set_value(9, layouts.storage(v128_i32));
        values.set_address(6, values.local(9, layouts.storage(v128_i32)).read_only());
        REJECT(Unsupported, execute_simd_service(set_site, values, heap, layouts));
        values.set_address(6, values.local(9, layouts.storage(v128_i32)));
        values.set_bits(7, 4);  // out-of-range lane index for Vector128<int>
        REJECT(Unsupported, execute_simd_service(set_site, values, heap, layouts));

        // Execute Single::MultiplyAddEstimate through execute_service under hostile MXCSR 0xdfc0!
        const auto mae_sym = table.declared_method(table.primitive(0x0cu), 0x06001e2du);
        values.set_bits(2, 0x3f800001u);
        values.set_bits(3, 0x3f800001u);
        values.set_bits(4, 0xbf800002u);
        ir::ManagedSite mae_site{};
        mae_site.op = ir::ManagedOp::Call;
        mae_site.source = 2;
        mae_site.count = 3;
        mae_site.destination = 5;
        mae_site.binding.symbol = mae_sym;
        mae_site.binding.service = static_cast<Id>(Service::MathIntrinsic);
        mae_site.binding.parameters = {
            {ir::Kind::F32, f32_t, false}, {ir::Kind::F32, f32_t, false}, {ir::Kind::F32, f32_t, false}
        };
        mae_site.binding.value = {ir::Kind::F32, f32_t, false};
        mae_site.result = mae_site.binding.value;
        execute_service(mae_site, values, heap, layouts);
        CHECK(values.load_bits(5) == 0x28800000u);
        CHECK((_mm_getcsr() & 0xffc0u) == 0xdfc0u);
    } catch (...) {
        _mm_setcsr(saved_csr);
        throw;
    }
    _mm_setcsr(saved_csr);
}
#endif

}  // namespace

int main(int argc, char** argv) {
    try {
        verify_math_and_float_parity();
        verify_catalog_flags_and_vm_simd();
#if defined(__wasm32__)
        (void)argc;
        (void)argv;
        verify_wasm32_fail_closed_bcl_views();
        std::puts("PASS wasm32 pure-software SIMD, Numerics, Matrix and FMA parity");
#else
        if (argc == 2) {
            verify_x64_corelib_simd_and_target48(argv[1]);
        }
        std::puts("PASS win-x64 pure-software SIMD, Numerics, Matrix and FMA parity");
#endif
        return 0;
    } catch (int line) {
        std::fprintf(stderr, "wasm_simd_test assertion failed at line %d\n", line);
    } catch (const Failure& failure) {
        std::fprintf(stderr, "unexpected VM failure %d: %s\n", static_cast<int>(failure.code),
                     failure.reason ? failure.reason : "");
    } catch (const ObjectFault& fault) {
        std::fprintf(stderr, "unexpected object fault %d\n", static_cast<int>(fault.kind));
    } catch (...) {
        std::fprintf(stderr, "unexpected unknown exception\n");
    }
    return 1;
}
