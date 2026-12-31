#ifndef NOVACLR_BCL_NET10_MATH_EVAL_H
#define NOVACLR_BCL_NET10_MATH_EVAL_H

#include "base/floating.h"
#include "base/kernel.h"
#include "math_services.h"

#include <cerrno>
#include <cmath>
#include <cstdint>

#if defined(_M_X64) || defined(__x86_64__) || defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace novaclr::bcl::net10 {
namespace math_detail {

constexpr std::uint64_t f64_mag = 0x7fffffffffffffffull;
constexpr std::uint64_t f64_exp = 0x7ff0000000000000ull;
constexpr std::uint64_t f64_qnan_bit = 0x0008000000000000ull;
constexpr std::uint64_t f64_one = 0x3ff0000000000000ull;

constexpr std::uint32_t f32_mag = 0x7fffffffu;
constexpr std::uint32_t f32_exp = 0x7f800000u;
constexpr std::uint32_t f32_qnan_bit = 0x00400000u;
constexpr std::uint32_t f32_one = 0x3f800000u;

inline bool is_nan_f64(std::uint64_t bits) noexcept { return (bits & f64_mag) > f64_exp; }
inline bool is_snan_f64(std::uint64_t bits) noexcept {
    return is_nan_f64(bits) && (bits & f64_qnan_bit) == 0;
}
inline bool is_nan_f32(std::uint32_t bits) noexcept { return (bits & f32_mag) > f32_exp; }
inline bool is_snan_f32(std::uint32_t bits) noexcept {
    return is_nan_f32(bits) && (bits & f32_qnan_bit) == 0;
}

inline std::uint64_t eval_f64(MathOp op, const std::uint64_t* args) {
    const std::uint64_t a = args[0];
    if (op != MathOp::Pow && op != MathOp::Atan2 && op != MathOp::FusedMultiplyAdd && is_nan_f64(a)) {
        return a | f64_qnan_bit;
    }
    if (op == MathOp::Pow) {
        const std::uint64_t b = args[1];
        if (is_snan_f64(a)) return a | f64_qnan_bit;
        if (is_snan_f64(b)) return b | f64_qnan_bit;
        if ((b & f64_mag) == 0 || a == f64_one) return f64_one;
        if (is_nan_f64(a)) return a | f64_qnan_bit;
        if (is_nan_f64(b)) return b | f64_qnan_bit;
    }
#if defined(_M_X64) || defined(__x86_64__)
    const floating::FloatingEnvironment environment;
#endif
    const int saved_errno = errno;
    const double x = floating::unpack<double>(a);
    double out = 0.0;
    switch (op) {
    case MathOp::Acos: out = std::acos(x); break;
    case MathOp::Acosh: out = std::acosh(x); break;
    case MathOp::Asin: out = std::asin(x); break;
    case MathOp::Asinh: out = std::asinh(x); break;
    case MathOp::Atan: out = std::atan(x); break;
    case MathOp::Atanh: out = std::atanh(x); break;
    case MathOp::Atan2: out = std::atan2(x, floating::unpack<double>(args[1])); break;
    case MathOp::Cbrt: out = std::cbrt(x); break;
    case MathOp::Ceiling: out = std::ceil(x); break;
    case MathOp::Cos: out = std::cos(x); break;
    case MathOp::Cosh: out = std::cosh(x); break;
    case MathOp::Exp: out = std::exp(x); break;
    case MathOp::Floor: out = std::floor(x); break;
    case MathOp::FusedMultiplyAdd:
        out = std::fma(x, floating::unpack<double>(args[1]), floating::unpack<double>(args[2]));
        break;
    case MathOp::Log: out = std::log(x); break;
    case MathOp::Log2: out = std::log2(x); break;
    case MathOp::Log10: out = std::log10(x); break;
    case MathOp::Pow: out = std::pow(x, floating::unpack<double>(args[1])); break;
    case MathOp::Sin: out = std::sin(x); break;
    case MathOp::Sinh: out = std::sinh(x); break;
    case MathOp::Sqrt: out = std::sqrt(x); break;
    case MathOp::Tan: out = std::tan(x); break;
    case MathOp::Tanh: out = std::tanh(x); break;
    case MathOp::Truncate: out = std::trunc(x); break;
    case MathOp::ReciprocalEstimate: out = 1.0 / x; break;
    case MathOp::ReciprocalSqrtEstimate: out = 1.0 / std::sqrt(x); break;
    default:
        errno = saved_errno;
        throw Failure{Error::InternalError, "Unknown double math intrinsic"};
    }
    const auto result = floating::pack(out);
    errno = saved_errno;
    return result;
}

inline std::uint64_t eval_f32(MathOp op, const std::uint64_t* args) {
    const auto a = static_cast<std::uint32_t>(args[0]);
    if (op != MathOp::Pow && op != MathOp::Atan2 && op != MathOp::FusedMultiplyAdd && is_nan_f32(a)) {
        return a | f32_qnan_bit;
    }
    if (op == MathOp::Pow) {
        const auto b = static_cast<std::uint32_t>(args[1]);
        if (is_snan_f32(a)) return a | f32_qnan_bit;
        if (is_snan_f32(b)) return b | f32_qnan_bit;
        if ((b & f32_mag) == 0 || a == f32_one) return f32_one;
        if (is_nan_f32(a)) return a | f32_qnan_bit;
        if (is_nan_f32(b)) return b | f32_qnan_bit;
    }
#if defined(_M_X64) || defined(__x86_64__)
    const floating::FloatingEnvironment environment;
#endif
    const int saved_errno = errno;
    const float x = floating::unpack<float>(a);
    // Keep Debug/Release UCRT parity with .NET 10.0.14 positive qNaN on log2f(x < 0).
    if (op == MathOp::Log2 && x < 0.0f) {
        errno = saved_errno;
        return 0x7fc00000u;
    }
    float out = 0.0f;
    switch (op) {
    case MathOp::Acos: out = std::acosf(x); break;
    case MathOp::Acosh: out = std::acoshf(x); break;
    case MathOp::Asin: out = std::asinf(x); break;
    case MathOp::Asinh: out = std::asinhf(x); break;
    case MathOp::Atan: out = std::atanf(x); break;
    case MathOp::Atanh: out = std::atanhf(x); break;
    case MathOp::Atan2: out = std::atan2f(x, floating::unpack<float>(args[1])); break;
    case MathOp::Cbrt: out = std::cbrtf(x); break;
    case MathOp::Ceiling: out = std::ceilf(x); break;
    case MathOp::Cos: out = std::cosf(x); break;
    case MathOp::Cosh: out = std::coshf(x); break;
    case MathOp::Exp: out = std::expf(x); break;
    case MathOp::Floor: out = std::floorf(x); break;
    case MathOp::FusedMultiplyAdd:
        out = std::fmaf(x, floating::unpack<float>(args[1]), floating::unpack<float>(args[2]));
        break;
    case MathOp::Log: out = std::logf(x); break;
    case MathOp::Log2: out = std::log2f(x); break;
    case MathOp::Log10: out = std::log10f(x); break;
    case MathOp::Pow: out = std::powf(x, floating::unpack<float>(args[1])); break;
    case MathOp::Sin: out = std::sinf(x); break;
    case MathOp::Sinh: out = std::sinhf(x); break;
    case MathOp::Sqrt: out = std::sqrtf(x); break;
    case MathOp::Tan: out = std::tanf(x); break;
    case MathOp::Tanh: out = std::tanhf(x); break;
    case MathOp::Truncate: out = std::truncf(x); break;
    case MathOp::ReciprocalEstimate:
#if defined(_M_X64) || defined(__x86_64__) || defined(__SSE__)
        out = _mm_cvtss_f32(_mm_rcp_ss(_mm_set_ss(x)));
#else
        out = 1.0f / x;
#endif
        break;
    case MathOp::ReciprocalSqrtEstimate:
#if defined(_M_X64) || defined(__x86_64__) || defined(__SSE__)
        out = _mm_cvtss_f32(_mm_rsqrt_ss(_mm_set_ss(x)));
#else
        out = 1.0f / std::sqrtf(x);
#endif
        break;
    default:
        errno = saved_errno;
        throw Failure{Error::InternalError, "Unknown float math intrinsic"};
    }
    const auto result = floating::pack(out);
    errno = saved_errno;
    return result;
}

}  // namespace math_detail

// Execute an already authenticated System.Math / System.MathF leaf intrinsic
// under the deterministic floating environment with exact NaN/errno hygiene.
inline std::uint64_t execute_math_intrinsic(MathDescriptor desc, const std::uint64_t* args) {
    if (desc.op == MathOp::None || !args) {
        throw Failure{Error::InternalError, "Invalid math intrinsic descriptor"};
    }
    return desc.single ? math_detail::eval_f32(desc.op, args)
                       : math_detail::eval_f64(desc.op, args);
}

}  // namespace novaclr::bcl::net10

#endif
