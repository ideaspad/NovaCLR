#ifndef NOVACLR_BCL_NET10_MATH_SERVICES_H
#define NOVACLR_BCL_NET10_MATH_SERVICES_H

#include "types/binding.h"

#include <cstdint>
#include <string_view>

namespace novaclr::bcl::net10 {

enum class MathOp : std::uint8_t {
    None,
    Acos, Acosh, Asin, Asinh, Atan, Atanh, Atan2,
    Cbrt, Ceiling, Cos, Cosh, Exp, Floor, FusedMultiplyAdd,
    Log, Log2, Log10, Pow, Sin, Sinh, Sqrt, Tan, Tanh,
    Truncate, ReciprocalEstimate, ReciprocalSqrtEstimate,
    SinCos
};

struct MathDescriptor {
    MathOp op = MathOp::None;
    bool single = false;
    std::uint8_t arity = 0;
};

struct FloatToIntNativeDescriptor {
    bool matched = false;
    bool single = false;
};

inline constexpr std::uint32_t float_to_int_native_self_call_offset = 0x12u;

// Closed 11-primitive integer whitelist for Double/Single::ConvertToIntegerNative<T>:
// char (0x03), sbyte..ulong (0x04..0x0b), nint (0x18), nuint (0x19).
// Non-integer primitives (bool 0x02, float 0x0c, double 0x0d) are excluded.
constexpr bool is_float_to_int_native_primitive(std::uint8_t element) noexcept {
    return (element >= 0x03u && element <= 0x0bu) || element == 0x18u || element == 0x19u;
}

namespace math_detail {

inline bool matches_hex(Bytes bytes, std::string_view hex) noexcept {
    constexpr char digits[] = "0123456789abcdef";
    if (hex.size() % 2 || bytes.size != hex.size() / 2) {
        return false;
    }
    for (std::size_t i = 0; i < bytes.size; ++i) {
        if (digits[bytes.data[i] >> 4] != hex[2 * i] ||
            digits[bytes.data[i] & 15] != hex[2 * i + 1]) {
            return false;
        }
    }
    return true;
}

inline bool self_forwarding_unary(const metadata::CliImage& image,
                                  const metadata::MethodInfo& method) {
    if (!method.rva || method.parameter_count != 1) {
        return false;
    }
    const auto body = image.body(method.token);
    if (body.has_eh || body.local_signature || body.il.size != 7) {
        return false;
    }
    const auto* il = body.il.data;
    if (il[0] != 0x02 || il[1] != 0x28 || il[6] != 0x2a) {
        return false;
    }
    for (std::uint32_t i = 0; i < 4; ++i) {
        if (il[2 + i] != ((method.token >> (8 * i)) & 0xffu)) {
            return false;
        }
    }
    return true;
}

inline bool self_forwarding_ternary(const metadata::CliImage& image,
                                    const metadata::MethodInfo& method) {
    if (!method.rva || method.parameter_count != 3) {
        return false;
    }
    const auto body = image.body(method.token);
    if (body.has_eh || body.local_signature || body.il.size != 9) {
        return false;
    }
    const auto* il = body.il.data;
    if (il[0] != 0x02 || il[1] != 0x03 || il[2] != 0x04 || il[3] != 0x28 || il[8] != 0x2a) {
        return false;
    }
    for (std::uint32_t i = 0; i < 4; ++i) {
        if (il[4 + i] != ((method.token >> (8 * i)) & 0xffu)) {
            return false;
        }
    }
    return true;
}

inline bool truncate_modf_wrapper(const metadata::CliImage& image,
                                  const metadata::MethodInfo& method, bool single) {
    if (!method.rva || method.parameter_count != 1) {
        return false;
    }
    const auto body = image.body(method.token);
    if (body.has_eh || body.local_signature || body.il.size != 12) {
        return false;
    }
    const auto* il = body.il.data;
    // ldarg.0; ldarga.s 0; conv.u; call <ModF>; pop; ldarg.0; ret
    if (il[0] != 0x02 || il[1] != 0x0f || il[2] != 0x00 || il[3] != 0xe0 ||
        il[4] != 0x28 || il[9] != 0x26 || il[10] != 0x02 || il[11] != 0x2a) {
        return false;
    }
    const std::uint32_t callee =
        std::uint32_t{il[5]} | (std::uint32_t{il[6]} << 8) |
        (std::uint32_t{il[7]} << 16) | (std::uint32_t{il[8]} << 24);
    const auto rid = callee & 0x00ffffffu;
    if ((callee >> 24) != 6 || !rid || rid > image.tables().rows(6)) {
        return false;
    }
    const auto modf = image.method(callee);
    return modf.owner == method.owner && modf.name == "ModF" &&
           modf.flags == 0x91 && modf.impl_flags == 0x1000 && modf.rva == 0 &&
           matches_hex(modf.signature, single ? "00020c0c0f0c" : "00020d0d0f0d");
}

inline bool sincos_wrapper(const metadata::CliImage& image,
                           const metadata::MethodInfo& method, bool single) {
    if (!method.rva || method.parameter_count != 1) {
        return false;
    }
    const auto body = image.body(method.token);
    if (body.has_eh || !body.local_signature || body.il.size != 46) {
        return false;
    }
    const std::string_view expected_il = single
        ? "02288901002b2c120228ad0600060228a4060006735c01000a2a021200e01201e028b40600060607735c01000a2a"
        : "02287401002b2c1202282806000602281f060006735201000a2a021200e01201e0282f0600060607735201000a2a";
    if (!matches_hex(body.il, expected_il)) {
        return false;
    }
    const auto* il = body.il.data;
    const std::uint32_t callee =
        std::uint32_t{il[34]} | (std::uint32_t{il[35]} << 8) |
        (std::uint32_t{il[36]} << 16) | (std::uint32_t{il[37]} << 24);
    const auto rid = callee & 0x00ffffffu;
    if ((callee >> 24) != 6u || !rid || rid > image.tables().rows(6)) {
        return false;
    }
    const auto priv = image.method(callee);
    return priv.owner == method.owner && priv.name == "SinCos" &&
           priv.flags == 0x91 && priv.impl_flags == 0x1000 && priv.rva == 0 &&
           matches_hex(priv.signature, single ? "0003010c0f0c0f0c" : "0003010d0f0d0f0d");
}

}  // namespace math_detail

// Authenticate pinned .NET 10.0.14 System.Math / System.MathF leaf intrinsics
// (InternalCalls, self-calling reciprocal estimates, and the Truncate ModF wrapper).
// Raw-pointer InternalCalls (ModF, private SinCos) and non-CoreLib declarations
// never match.
inline MathDescriptor classify_math_intrinsic(const types::BindingScope& scope,
                                              types::Definition method) {
    if (scope.core_library() != method.image || !scope.is_framework(method.image) ||
        (method.token >> 24) != 6) {
        return {};
    }
    const auto& image = scope.image(method.image);
    const auto& tables = image.tables();
    const auto rid = method.token & 0x00ffffffu;
    if (!rid || rid > tables.rows(6) ||
        !math_detail::matches_hex(tables.guid(tables.column(1, 2)),
                                  "1676f84744ccdb4091dba39140060003")) {
        return {};
    }
    const auto info = image.method(method.token);
    if (info.flags != 0x96 || tables.string(tables.column(info.owner, 2)) != "System") {
        return {};
    }
    const auto type_name = tables.string(tables.column(info.owner, 1));
    if (type_name == "Single" || type_name == "Double") {
        const bool single = type_name == "Single";
        const auto ternary_sig = single ? "00030c0c0c0c" : "00030d0d0d0d";
        if (info.impl_flags == 0 && info.rva != 0 &&
            info.name == "MultiplyAddEstimate" &&
            math_detail::matches_hex(info.signature, ternary_sig) &&
            math_detail::self_forwarding_ternary(image, info)) {
            return {MathOp::FusedMultiplyAdd, single, 3};
        }
        return {};
    }
    if (type_name != "Math" && type_name != "MathF") {
        return {};
    }
    const bool single = type_name == "MathF";
    const auto unary_sig = single ? "00010c0c" : "00010d0d";
    const auto binary_sig = single ? "00020c0c0c" : "00020d0d0d";
    const auto ternary_sig = single ? "00030c0c0c0c" : "00030d0d0d0d";

    if (info.impl_flags == 0x1000 && info.rva == 0) {
        if (math_detail::matches_hex(info.signature, unary_sig)) {
            struct Entry { std::string_view name; MathOp op; };
            constexpr Entry unary[] = {
                {"Acos", MathOp::Acos}, {"Acosh", MathOp::Acosh},
                {"Asin", MathOp::Asin}, {"Asinh", MathOp::Asinh},
                {"Atan", MathOp::Atan}, {"Atanh", MathOp::Atanh},
                {"Cbrt", MathOp::Cbrt}, {"Ceiling", MathOp::Ceiling},
                {"Cos", MathOp::Cos}, {"Cosh", MathOp::Cosh},
                {"Exp", MathOp::Exp}, {"Floor", MathOp::Floor},
                {"Log", MathOp::Log}, {"Log2", MathOp::Log2}, {"Log10", MathOp::Log10},
                {"Sin", MathOp::Sin}, {"Sinh", MathOp::Sinh}, {"Sqrt", MathOp::Sqrt},
                {"Tan", MathOp::Tan}, {"Tanh", MathOp::Tanh},
            };
            for (const auto& entry : unary) {
                if (info.name == entry.name) return {entry.op, single, 1};
            }
            return {};
        }
        if (math_detail::matches_hex(info.signature, binary_sig)) {
            if (info.name == "Atan2") return {MathOp::Atan2, single, 2};
            if (info.name == "Pow") return {MathOp::Pow, single, 2};
            return {};
        }
        if (math_detail::matches_hex(info.signature, ternary_sig)) {
            if (info.name == "FusedMultiplyAdd") return {MathOp::FusedMultiplyAdd, single, 3};
            return {};
        }
        return {};
    }

    if (info.impl_flags == 0 && info.rva != 0 &&
        math_detail::matches_hex(info.signature, unary_sig)) {
        if (info.name == "ReciprocalEstimate" &&
            math_detail::self_forwarding_unary(image, info)) {
            return {MathOp::ReciprocalEstimate, single, 1};
        }
        if (info.name == "ReciprocalSqrtEstimate" &&
            math_detail::self_forwarding_unary(image, info)) {
            return {MathOp::ReciprocalSqrtEstimate, single, 1};
        }
        if (info.name == "Truncate" &&
            math_detail::truncate_modf_wrapper(image, info, single)) {
            return {MathOp::Truncate, single, 1};
        }
    }
    return {};
}

// Authenticate pinned .NET 10.0.14 public System.Math::SinCos(double) and
// System.MathF::SinCos(float) managed wrappers returning ValueTuple<T, T>.
// The private raw-pointer InternalCalls (0x0600062F / 0x060006B4) never match.
inline MathDescriptor classify_math_sincos(const types::BindingScope& scope,
                                           types::Definition method) {
    if (scope.core_library() != method.image || !scope.is_framework(method.image) ||
        (method.token >> 24) != 6u) {
        return {};
    }
    const auto& image = scope.image(method.image);
    const auto& tables = image.tables();
    const auto rid = method.token & 0x00ffffffu;
    if (!rid || rid > tables.rows(6) ||
        !math_detail::matches_hex(tables.guid(tables.column(1, 2)),
                                  "1676f84744ccdb4091dba39140060003")) {
        return {};
    }
    const auto info = image.method(method.token);
    if (info.flags != 0x96u || info.impl_flags != 0x100u || info.rva == 0 ||
        info.name != "SinCos" || tables.string(tables.column(info.owner, 2)) != "System") {
        return {};
    }
    const auto type_name = tables.string(tables.column(info.owner, 1));
    if (type_name != "Math" && type_name != "MathF") {
        return {};
    }
    const bool single = type_name == "MathF";
    const auto expected_sig = single ? "000115118850020c0c0c" : "000115118850020d0d0d";
    if (!math_detail::matches_hex(info.signature, expected_sig) ||
        !math_detail::sincos_wrapper(image, info, single)) {
        return {};
    }
    return {MathOp::SinCos, single, 1};
}

// Authenticate pinned .NET 10.0.14 System.Double::ConvertToIntegerNative<T>(double)
// and System.Single::ConvertToIntegerNative<T>(float) wrappers whose primitive
// branch self-calls at IL_0012 while non-primitive T flows to CreateSaturating.
inline FloatToIntNativeDescriptor classify_float_to_int_native(const types::BindingScope& scope,
                                                               types::Definition method) {
    if (scope.core_library() != method.image || !scope.is_framework(method.image) ||
        (method.token >> 24) != 6u) {
        return {};
    }
    const auto& image = scope.image(method.image);
    const auto& tables = image.tables();
    const auto rid = method.token & 0x00ffffffu;
    if (!rid || rid > tables.rows(6) ||
        !math_detail::matches_hex(tables.guid(tables.column(1, 2)),
                                  "1676f84744ccdb4091dba39140060003")) {
        return {};
    }
    const auto info = image.method(method.token);
    if (info.flags != 0x96u || info.impl_flags != 0u || info.rva == 0 ||
        info.parameter_count != 1u || info.name != "ConvertToIntegerNative" ||
        tables.string(tables.column(info.owner, 2)) != "System") {
        return {};
    }
    const auto type_name = tables.string(tables.column(info.owner, 1));
    if (type_name != "Double" && type_name != "Single") {
        return {};
    }
    const bool single = type_name == "Single";
    const auto expected_sig = single ? "1001011e000c" : "1001011e000d";
    const auto expected_il = single
        ? "d02b00001b28810a000628ca0a00062c070228ca04002b2a02fe162b00001b28c904002b2a"
        : "d02b00001b28810a000628ca0a00062c0702287302002b2a02fe162b00001b287202002b2a";
    if (!math_detail::matches_hex(info.signature, expected_sig)) {
        return {};
    }
    const auto body = image.body(method.token);
    if (body.has_eh || body.local_signature != 0 || !math_detail::matches_hex(body.il, expected_il)) {
        return {};
    }
    return {true, single};
}

}  // namespace novaclr::bcl::net10

#endif
