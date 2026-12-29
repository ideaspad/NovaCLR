#include "vm/typed/linked_scalar.h"
#include "ir/intrinsic.h"
#include "metadata/image.h"
#include <iostream>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace t = novaclr::vm::typed;
namespace md = novaclr::metadata;
using K = t::Kind;
using Bytes = std::vector<uint8_t>;
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

int main(int argc, char** argv) try {
    check(argc == 2, "need DLL");
    std::ifstream file(argv[1], std::ios::binary);
    Bytes data{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    auto image = md::parse_image(data.data(), data.size());
    const t::Module module(image);
    const auto method = [&](uint32_t row) -> const md::Method& { return image.methods.at(row - 1); };
    const auto raw = [&](uint32_t row) {
        auto& m = method(row);
        auto p = data.data() + m.signature_offset;
        return Bytes(p, p + m.signature_size);
    };

    // Pin the public platform surface to real .NET 10.0.14 MethodDefs.
    // CLI tags matter here even when two slots project to the same VM kind.
    md::MemberIdentity ref{
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0", {}, {}, {}};
    std::set<std::tuple<std::string, std::string, Bytes>> remaining;
    constexpr uint32_t roots[] = {
        0x151c, 0x7ded,                         // Half.Sign and NFloat.Sign
        0x661, 0x6bb, 0x1270, 0x1df8, 0x14fe, // ILogB through Math, MathF, Double, Single and Half
        0x694, 0x6c9, 0x1274, 0x1dfc,         // ScaleB takes a signed Int32 exponent
        // Direct bit classification, including the two uses inside Half.Sign.
        0x1480, 0x1481, 0x1482, 0x1484, 0x1485, 0x1486, 0x1487, 0x1488, 0x152a,
        0x14d5, 0x152b, // Half.IsPow2 and Half.IsRealNumber use additional CoreLib bodies.
        // NFloat forwards these predicates to Double on the x64 target.
        0x7d8c, 0x7d8d, 0x7d8e, 0x7d8f, 0x7d90, 0x7d91, 0x7d92, 0x7d93, 0x7dab, 0x7dfb, 0x7dfc,
        0x63a, 0x63b,                             // Math.BigMul(UInt32, UInt32) and (Int32, Int32)
        0x1658, 0x27de,                           // Int32.BigMul and UInt32.BigMul
        // PopCount excluding the two existing Int32 and BitOperations(UInt32) intrinsics.
        0x1d25, 0xda7, 0x15f1, 0x2778, 0x2809, 0x1715, 0x289a,
        // The signed Log2 wrappers also link the negative-argument throw graph.
        0xdb3, 0x2784, 0x2815, 0x28a6, 0x29fd, 0x2cf9, 0x2cfa,
        0x1d31, 0x15fd, 0x1721, 0x1871,
        // TrailingZeroCount wrappers and all non-IR BitOperations overloads.
        0x1d28, 0xdaa, 0x15f4, 0x277b, 0x280c, 0x1718, 0x289d, 0x1868, 0x29f4,
        0x2d00, 0x2d02, 0x2d03, 0x2d04, 0x2d05,
        // LeadingZeroCount wrappers and the wide BitOperations definitions.
        0x1d24, 0xda6, 0x15f0, 0x2777, 0x2808, 0x1714, 0x2899, 0x1864, 0x29f0, 0x2cf6, 0x2cf7,
        0x1870, 0x29fc, 0x18a4, 0x18a6,           // Native IsPow2 and signed magnitudes
        0x2cec, 0x2ced, 0x2cee, 0x2cef, 0x2cf0, 0x2cf1, // All BitOperations.IsPow2 overloads
        0x1865, 0x29f1, 0x2cfe, 0x2cff,
        // Native-width sign, parity and rotations.
        0x189b, 0x189f, 0x1895, 0x189e, 0x2a21, 0x2a2a, 0x1866, 0x1867, 0x29f2, 0x29f3,
        // Signed fixed-width MaxMagnitude and MinMagnitude.
        0x1d66, 0x1d68, 0x1632, 0x1634, 0x16c4, 0x16c6, 0x1756, 0x1758,
        // Integer Max, Min and Sign. Int32 keeps its existing IR path.
        0x1d49, 0x1d4b, 0x1d4d, 0xdcb, 0xdcd, 0xdcf,
        0x1615, 0x1617, 0x1619, 0x279c, 0x279e, 0x27a0,
        0x282d, 0x282f, 0x2831, 0x1739, 0x173b, 0x173d, 0x28be, 0x28c0, 0x28c2,
        0x1887, 0x1889, 0x188b, 0x2a13, 0x2a15, 0x2a17,
        // Corresponding Math overloads, including only signed Sign arguments.
        0x66a, 0x678, 0x68f, 0x663, 0x671, 0x666, 0x674, 0x68b, 0x66c, 0x67a,
        0x66d, 0x67b, 0x668, 0x676, 0x68d, 0x66e, 0x67c, 0x669, 0x677, 0x68e, 0x66f, 0x67d,
        // RotateLeft/Right, including registered Int32 wrappers.
        0x1d26, 0x1d27, 0xda8, 0xda9, 0x15f2, 0x15f3, 0x2779, 0x277a,
        0x1684, 0x1685, 0x280a, 0x280b, 0x1716, 0x1717, 0x289b, 0x289c,
        0x2d06, 0x2d09, 0x2d07, 0x2d0a, 0x2d08, 0x2d0b, // BitOperations UInt32, UInt64 and UIntPtr
        0x665, 0x66b, 0x673, 0x679, 0x6bd, 0x6bf, // Math and MathF extrema
        0x128a, 0x128d, 0x1e12, 0x1e15,           // Double and Single extrema
        0x128b, 0x128e, 0x1e13, 0x1e16,           // Double and Single MaxNative / MinNative
        0x128c, 0x128f, 0x1e14, 0x1e17,           // Double and Single MaxNumber / MinNumber
        0x642, 0x643, 0x6b7, 0x6b8,              // Math/MathF BitDecrement and BitIncrement
        0x126c, 0x126d, 0x1df4, 0x1df5,           // Double/Single step wrappers
        0x12c0, 0x12c1, 0x1e48, 0x1e49,           // Double/Single angle conversions
        0x1e22, 0x1243, 0x1dcb,                   // Single.IsEvenInteger and Double/Single.IsPow2
        0x68a, 0x690, 0x6c7, 0x1290, 0x1e18,    // Math, MathF, Double and Single floating Sign
        0x670, 0x67e, 0x6be, 0x6c0,              // Math and MathF MaxMagnitude / MinMagnitude
        0x12a1, 0x12a3, 0x1e29, 0x1e2b,           // Double and Single MaxMagnitude / MinMagnitude
        0x12a2, 0x12a4, 0x1e2a, 0x1e2c,           // MaxMagnitudeNumber / MinMagnitudeNumber
        0x120d, 0x1d95,                           // Double and Single IsNaN
        0xd4f, 0xd50, 0xd51, 0xd52,              // unsigned bit conversions
        0x120f, 0x1d97,                           // Double and Single IsNegative
        0xd49, 0xd4b,                             // DoubleToInt64Bits and SingleToInt32Bits
        // Single and Double classification, including the positive sign predicate.
        0x1d93, 0x1d94, 0x1e26, 0x1d9a, 0x1d98, 0x1d99, 0x1d9b, 0x1e27,
        0x120b, 0x120c, 0x129e, 0x1212, 0x1210, 0x1211, 0x1213, 0x129f,
        // Fixed-width integer parity, and sign only for signed primitives.
        0x1d57, 0x1d60, 0x1d5d, 0x1d61, 0x0dd9, 0x0de2,
        0x1623, 0x162c, 0x1629, 0x162d, 0x27aa, 0x27b3,
        0x16b5, 0x16be, 0x16bb, 0x16bf, 0x283b, 0x2844,
        0x1747, 0x1750, 0x174d, 0x1751, 0x28cc, 0x28d5,
        // IsPow2 for each fixed-width integer. BitOperations is a nested call.
        0x1d30, 0x0db2, 0x15fc, 0x2783, 0x168e, 0x2814, 0x1720, 0x28a5,
        // Char includes a binary surrogate pair and a ternary range check.
        0xe19, 0xe2f, 0xe2c, 0xe2d, 0xe30, 0xe2e, 0xe35, 0xe57, 0xe70, 0xe72, 0xe65, 0xe75,
        0xe31, 0xe32, 0xe33 // Char.IsAsciiHexDigit, Upper and Lower
    };
    // Keep the existing Single.IsEvenInteger in roots. Half.IsEvenInteger
    // is an existing nominal route and is checked separately below.
    constexpr uint32_t integrality_roots[] = {
        0x129c, 0x129d, 0x129a, // Double
        0x1e24, 0x1e25,         // Single
        0x1528, 0x1529          // Half
    };
    const auto add_root = [&](uint32_t row) {
        const auto& m = method(row);
        ref.type = m.type;
        ref.name = m.name;
        ref.signature = raw(row);
        remaining.emplace(ref.type, ref.name, ref.signature);
        ref.signature[0] = 0x20;
        check(!t::linked_candidate(ref), "instance form selected");
        ref.signature[0] = 0;
        const auto parameter = ref.signature.back();
        ref.signature.push_back(parameter);
        check(!t::linked_candidate(ref), "trailing signature byte selected");
        ++ref.signature[1];
        check(!t::linked_candidate(ref), "extra argument selected");
    };
    for (auto row : roots) add_root(row);
    for (auto row : integrality_roots) add_root(row);
    constexpr auto scalar_count = std::size(roots) + std::size(integrality_roots);
    check(remaining.size() == scalar_count, "duplicate public target");
    const auto probe = [&](Bytes signature) {
        ref.signature = std::move(signature);
        if (t::linked_candidate(ref) && !remaining.erase({ref.type, ref.name, ref.signature}))
            throw std::runtime_error("unexpected public candidate " + ref.type + "::" + ref.name);
    };
    constexpr uint8_t tags[] = {2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 24, 25};
    for (auto owner : {"Math", "MathF", "Single", "Double", "BitConverter", "Half", "Decimal",
                       "SByte", "Byte", "Int16", "UInt16", "Int32", "UInt32", "Int64", "UInt64", "IntPtr", "UIntPtr",
                       "Char", "Runtime.InteropServices.NFloat", "Numerics.BitOperations"}) {
        ref.type = std::string("System.") + owner;
        for (auto name : {"Min", "Max", "MinNative", "MaxNative", "MinNumber", "MaxNumber",
                          "BigMul", "RotateLeft", "RotateRight", "Sign", "PopCount", "Log2", "LeadingZeroCount",
                          "TrailingZeroCount",
                          "ILogB", "ScaleB", "BitDecrement", "BitIncrement", "DegreesToRadians", "RadiansToDegrees",
                          "MaxMagnitude", "MinMagnitude", "MaxMagnitudeNumber", "MinMagnitudeNumber",
                          "IsInteger", "IsNaN", "IsNegative",
                          "SingleToUInt32Bits", "UInt32BitsToSingle",
                          "DoubleToUInt64Bits", "UInt64BitsToDouble", "SingleToInt32Bits", "Int32BitsToSingle",
                          "DoubleToInt64Bits", "Int64BitsToDouble", "IsEvenInteger", "IsOddInteger", "IsPow2",
                          "IsFinite", "IsInfinity", "IsPositive", "IsPositiveInfinity", "IsNegativeInfinity",
                          "IsNormal", "IsSubnormal", "IsRealNumber", "IsAscii", "IsAsciiDigit", "IsAsciiLetter",
                          "IsAsciiLetterLower", "IsAsciiLetterOrDigit", "IsAsciiLetterUpper", "IsBetween",
                          "IsAsciiHexDigit", "IsAsciiHexDigitUpper", "IsAsciiHexDigitLower",
                          "IsControl", "IsHighSurrogate", "IsLowSurrogate", "IsSurrogate", "IsSurrogatePair"}) {
            ref.name = name;
            for (auto result : tags) {
                for (auto a : tags) {
                    probe({0, 1, result, a});
                    for (auto b : tags) {
                        probe({0, 2, result, a, b});
                        if (ref.name == "IsBetween")
                            for (auto c : tags) probe({0, 3, result, a, b, c});
                    }
                }
            }
        }
    }
    const auto probe_wrapped = [&](uint32_t row) {
        if (method(row).type != "System.Half" && method(row).type != "System.Runtime.InteropServices.NFloat")
            return;
        ref.type = method(row).type;
        ref.name = method(row).name;
        probe(raw(row));
        const uint8_t tag = ref.name == "Sign" || ref.name == "ILogB" ? 8 : 2;
        ref.signature = {0, 1, tag, 17, 57};
        check(t::linked_candidate(ref), "missing floating value TypeRef");
        ref.signature[2] = tag == 2 ? 8 : 2;
        check(!t::linked_candidate(ref), "wrong floating result");
        ref.signature = {0, 1, tag, 16, 17, 57};
        check(!t::linked_candidate(ref), "borrowed floating value parameter");
        ref.signature = {0, 1, tag, 17, 0};
        check(!t::linked_candidate(ref), "nil floating value parameter");
    };
    for (auto row : roots) probe_wrapped(row);
    for (auto row : integrality_roots) probe_wrapped(row);
    if (!remaining.empty())
        throw std::runtime_error("missing public candidate " + std::get<0>(*remaining.begin()) +
                                 "::" + std::get<1>(*remaining.begin()));
    // Probe the actual value-type signatures omitted from the primitive tag matrix.
    // Signed reverse conversions must also stay outside the public root set.
    for (auto row : {0x1489u, 0x147eu, 0x1494u, 0x1478u, 0x1479u, 0xd53u, 0x7df9u,
                     0x1205u, 0x1206u, 0x1208u, 0x1209u, 0x120au, 0x1d8du, 0x1d8eu, 0x1d90u,
                     0x1d91u, 0x1d92u, 0x1474u, 0x1475u, 0x1477u,
                     0xd4du, 0xd4eu, 0xd4au, 0xd4cu}) {
        ref.type = method(row).type;
        ref.name = method(row).name;
        probe(raw(row));
    }
    // Operators in both directions share op_Explicit. Only a Half operand and a
    // supported primitive result enter the scalar graph. Producers use a separate
    // graph, and their TypeRef is resolved independently from the method owner.
    const auto conversion = [&](uint32_t row, const char* owner, const char* name, uint16_t flags,
                                uint16_t impl, const Bytes& signature) {
        const auto& m = method(row);
        check(m.type == owner && m.name == name && m.flags == flags && m.impl_flags == impl &&
                  m.il_size && raw(row) == signature, "wrong Half conversion MethodDef");
        ref.type = m.type;
        ref.name = m.name;
        probe(signature);
        t::LinkedSignature slots;
        slots.result = 42;
        const bool cast = m.name == "op_Explicit" || m.name == "op_CheckedExplicit";
        check(t::linked_core_candidate(m, 0) == cast, "wrong Half conversion name filter");
        check(!t::linked_core_signature(module, m, 0, slots) && slots.result == 42,
              "non-scalar Half conversion acquired scalar slots");
    };
    const auto excluded = [&](uint32_t row, const char* owner, const char* name, uint16_t flags,
                              uint16_t impl, const Bytes& signature) {
        conversion(row, owner, name, flags, impl, signature);
        t::LinkedSignature slots;
        check(!t::linked_half_result(owner, name, signature, slots), "unexpected Half producer");
    };
    const Bytes create_half{0x10, 1, 1, 0x11, 0x85, 0x64, 0x1e, 0};
    excluded(0x1521, "System.Half", "CreateChecked", 0x96, 0x100, create_half);
    excluded(0x1522, "System.Half", "CreateSaturating", 0x96, 0x100, create_half);
    excluded(0x1523, "System.Half", "CreateTruncating", 0x96, 0x100, create_half);
    excluded(0x1535, "System.Half", "TryConvertFrom", 0x91, 0x100,
             {0x10, 1, 2, 2, 0x1e, 0, 0x10, 0x11, 0x85, 0x64});
    excluded(0xd54, "System.BitConverter", "UInt16BitsToHalf", 0x96, 0x100, {0, 1, 0x11, 0x85, 0x64, 7});
    excluded(0xd4e, "System.BitConverter", "Int16BitsToHalf", 0x96, 0x100, {0, 1, 0x11, 0x85, 0x64, 6});
    excluded(0x1472, "System.Half", ".ctor", 0x1883, 0, {0x20, 1, 1, 7});
    excluded(0x1473, "System.Half", ".ctor", 0x1881, 0, {0x20, 3, 1, 2, 7, 7});
    excluded(0x14a1, "System.Half", "op_Explicit", 0x896, 0, {0, 1, 17, 0x85, 0x64, 17, 0x82, 4});
    excluded(0x14b0, "System.Half", "op_Explicit", 0x896, 0, {0, 1, 17, 0x82, 4, 17, 0x85, 0x64});
    excluded(0x14c9, "System.Half", "op_Explicit", 0x896, 0, {0, 1, 13, 17, 0x85, 0x64});
    for (auto name : {"op_Explicit", "op_CheckedExplicit"}) {
        const uint32_t checked = std::string_view(name) == "op_CheckedExplicit" ? 1 : 0;
        excluded(0x14b7 + checked, "System.Half", name, 0x896, 0, {0, 1, 17, 0x85, 0xc0, 17, 0x85, 0x64});
        excluded(0x14c3 + checked, "System.Half", name, 0x896, 0, {0, 1, 17, 0x88, 0x2c, 17, 0x85, 0x64});
    }
    ref.type = "System.Half";
    ref.name = "op_Explicit";
    probe({0, 1, 13, 17, 57}); // Half to Double is still outside the scalar graph.
    probe({0, 1, 17, 61, 17, 57});
    ref.name = "op_CheckedExplicit";
    probe({0, 1, 12, 17, 57});
    probe({0, 1, 17, 61, 17, 57});

    constexpr K word = sizeof(void*) == 4 ? K::I32 : K::I64;
    std::set<uint32_t> producers;
    const auto producer = [&](uint32_t row, const char* name, uint8_t tag, K input, uint8_t count = 1) {
        Bytes def{0, count, 17, 0x85, 0x64}, use{0, count, 17, 57};
        for (uint8_t i = 0; i < count; ++i) {
            def.push_back(tag);
            use.push_back(tag);
            if (tag == 17) {
                def.insert(def.end(), {0x85, 0x64});
                use.push_back(57);
            }
        }
        conversion(row, "System.Half", name, 0x896, 0, def);
        t::LinkedSignature slots;
        const auto project = [&](const Bytes& blob, uint32_t token) {
            check(t::linked_half_result(ref.type, name, blob, slots) == token && slots.result == 17 &&
                      slots.parameters == Bytes(count, tag) && !slots.signature.instance &&
                      slots.signature.result.kind == K::HalfBits && slots.signature.parameters.size() == count,
                  "wrong Half producer projection");
            for (const auto& p : slots.signature.parameters) check(p.kind == input, "wrong Half input");
        };
        producers.insert(row);
        project(def, 0x02000159);
        project(use, 0x0100000e);
        probe(use);
        check(!t::linked_half_result("System.Single", name, use, slots), "wrong Half producer owner");
        auto bad = use;
        bad[3] = 0;
        check(!t::linked_half_result(ref.type, name, bad, slots), "nil Half producer result");
        bad = use;
        bad.back() = tag == 17 ? 61 : 2;
        check(!t::linked_half_result(ref.type, name, bad, slots), "mismatched Half producer operand");
        bad = use;
        bad[0] = 0x20;
        check(!t::linked_half_result(ref.type, name, bad, slots), "instance Half producer");
        bad = use;
        bad.push_back(0);
        check(!t::linked_half_result(ref.type, name, bad, slots), "trailing Half producer bytes");
        if (tag != 17) {
            const auto other = ref.name == "op_Explicit" ? "op_Implicit" : "op_Explicit";
            check(!t::linked_half_result(ref.type, other, use, slots), "wrong Half cast name");
        }
    };
    producer(0x14a0, "op_Explicit", 3, K::I32);
    producer(0x14a2, "op_Explicit", 13, K::F64);
    producer(0x14a3, "op_Explicit", 6, K::I32);
    producer(0x14a4, "op_Explicit", 8, K::I32);
    producer(0x14a5, "op_Explicit", 10, K::I64);
    producer(0x14a6, "op_Explicit", 24, word);
    producer(0x14a7, "op_Explicit", 12, K::F32);
    producer(0x14a8, "op_Explicit", 7, K::I32);
    producer(0x14a9, "op_Explicit", 9, K::I32);
    producer(0x14aa, "op_Explicit", 11, K::I64);
    producer(0x14ab, "op_Explicit", 25, word);
    producer(0x14c7, "op_Implicit", 5, K::I32);
    producer(0x14c8, "op_Implicit", 4, K::I32);
    producer(0x14d2, "op_Addition", 17, K::HalfBits, 2);
    producer(0x14dc, "op_Division", 17, K::HalfBits, 2);
    producer(0x1510, "op_Modulus", 17, K::HalfBits, 2);
    producer(0x1512, "op_Multiply", 17, K::HalfBits, 2);
    producer(0x1543, "op_Subtraction", 17, K::HalfBits, 2);
    producer(0x14db, "op_Decrement", 17, K::HalfBits);
    producer(0x1509, "op_Increment", 17, K::HalfBits);
    producer(0x1554, "op_UnaryNegation", 17, K::HalfBits);
    producer(0x1555, "op_UnaryPlus", 17, K::HalfBits);

    check(producers.size() == 22, "missing Half producers");
    // ScaleB shares the mixed (Half, Int32) signature with Round(value, digits).
    // Only Round can replace that Int32 with the named mode or append a mode.
    {
        const Bytes def{0, 2, 17, 0x85, 0x64, 17, 0x85, 0x64, 8};
        const Bytes use{0, 2, 17, 57, 17, 57, 8};
        conversion(0x1502, "System.Half", "ScaleB", 0x96, 0, def);
        t::LinkedSignature slots;
        check(t::linked_half_result(ref.type, ref.name, def, slots) == 0x02000159 &&
              t::linked_half_result(ref.type, ref.name, use, slots) == 0x0100000e &&
              slots.result == 17 && slots.parameters == Bytes{17, 8} && !slots.signature.instance &&
              slots.signature.result.kind == K::HalfBits && slots.signature.parameters.size() == 2 &&
              slots.signature.parameters[0].kind == K::HalfBits && slots.signature.parameters[1].kind == K::I32,
              "wrong Half scaling slots");
        for (const auto& bad : {Bytes{0, 1, 17, 57, 17, 57}, Bytes{0, 2, 17, 57, 17, 57, 9},
                                Bytes{0, 2, 17, 57, 17, 61, 8}, Bytes{0, 2, 17, 57, 17, 57, 17, 61},
                                Bytes{0, 3, 17, 57, 17, 57, 8, 17, 61}}) {
            check(!t::linked_half_result(ref.type, ref.name, bad, slots), "invalid Half scaling signature");
        }
    }
    std::set<std::tuple<uint32_t, uint8_t, K, uint8_t>> half_roots;
    const auto operand = [&](uint32_t row, const char* name, uint8_t tag, K output) {
        const auto& m = method(row);
        const uint8_t count = tag == 2 ? 2 : 1;
        Bytes def{0, count, tag}, use{0, count, tag};
        for (uint8_t i = 0; i < count; ++i) {
            def.insert(def.end(), {17, 0x85, 0x64});
            use.insert(use.end(), {17, 57});
        }
        check(m.type == "System.Half" && m.name == name && m.flags == 0x896 && !m.impl_flags &&
                  m.il_size && raw(row) == def, "wrong Half scalar operator definition");
        ref.type = m.type;
        ref.name = m.name;
        probe(def);
        ref.signature = use;
        t::LinkedSignature slots;
        check(t::linked_candidate(ref) && t::linked_half_operand(name, use, slots) == 0x0100000e &&
                  slots.result == tag && slots.parameters == Bytes(count, 17) && !slots.signature.instance &&
                  slots.signature.result.kind == output && slots.signature.parameters.size() == count,
              "wrong Half operator TypeRef");
        for (const auto& p : slots.signature.parameters) check(p.kind == K::HalfBits, "wrong Half operand");
        check(!t::linked_half_result(ref.type, name, use, slots), "Half scalar entered producer graph");
        ref.signature.back() = count == 2 ? 61 : 0;
        check(!t::linked_candidate(ref), "mismatched Half operator argument");
        ref.signature = use;
        ref.signature[2] = tag == 2 ? 8 : 13;
        check(!t::linked_candidate(ref), "wrong Half operator result");
        ref.signature = use;
        ref.signature[0] = 0x20;
        check(!t::linked_candidate(ref), "instance Half operator");
        half_roots.emplace(row, tag, output, count);
    };
    const auto pair = [&](uint32_t row, uint8_t tag, K output) {
        operand(row, "op_Explicit", tag, output);
        operand(row + 1, "op_CheckedExplicit", tag, output);
    };
    pair(0x14ac, 5, K::I32);
    pair(0x14ae, 3, K::I32);
    pair(0x14b1, 6, K::I32);
    pair(0x14b3, 8, K::I32);
    pair(0x14b5, 10, K::I64);
    pair(0x14b9, 24, word);
    pair(0x14bb, 4, K::I32);
    pair(0x14bd, 7, K::I32);
    pair(0x14bf, 9, K::I32);
    pair(0x14c1, 11, K::I64);
    pair(0x14c5, 25, word);
    operand(0x14ca, "op_Explicit", 12, K::F32);
    operand(0x147a, "op_LessThan", 2, K::I32);
    operand(0x147b, "op_GreaterThan", 2, K::I32);
    operand(0x147c, "op_LessThanOrEqual", 2, K::I32);
    operand(0x147d, "op_GreaterThanOrEqual", 2, K::I32);
    operand(0x147e, "op_Equality", 2, K::I32);
    operand(0x147f, "op_Inequality", 2, K::I32);
    check(half_roots.size() == 29, "missing Half operator roots");
    // Keep the IR catalog for exact integer signatures, including the
    // operations also selected through an explicit System.Runtime route.
    using Op = novaclr::bcl::IntegerOp;
    const auto integer = [&](uint32_t row, Op op, uint32_t count, bool linked = true) {
        ref.type = method(row).type;
        ref.name = method(row).name;
        ref.signature = raw(row);
        uint32_t id = 0, arity = 0;
        check(t::linked_candidate(ref) == linked &&
              novaclr::ir::resolve_intrinsic(ref, id, arity) == 0 &&
              id == static_cast<uint32_t>(op) && arity == count, "missing integer route");
    };
    integer(0x2ced, Op::UnsignedIsPow2, 1);
    integer(0x2d06, Op::RotateLeft, 2);
    integer(0x2d09, Op::RotateRight, 2);
    integer(0x1684, Op::RotateLeft, 2);
    integer(0x1685, Op::RotateRight, 2);
    // Direct UInt32 BitOperations calls stay in IR. Their bodies can also
    // appear inside already linked wide or primitive overloads.
    integer(0x2cf5, Op::LeadingZeroCount, 1, false);
    integer(0x2cf8, Op::UnsignedLog2, 1, false);
    integer(0x2d01, Op::TrailingZeroCount, 1, false);
    integer(0x1686, Op::TrailingZeroCount, 1, false);
    integer(0x1682, Op::LeadingZeroCount, 1, false);
    integer(0x168f, Op::Log2, 1, false);
    for (auto row : {0x2cfdu, 0x2b4bu, 0x2b4cu, 0x2b4du}) {
        ref.type = method(row).type;
        ref.name = method(row).name;
        probe(raw(row));
    }
    // Only the public UInt64 out overload can borrow an application slot.
    ref.type = "System.Math";
    ref.name = "BigMul";
    for (auto row : {0x63cu, 0x63fu, 0x640u}) probe(raw(row));
    ref.signature = raw(0x63e);
    check(t::linked_candidate(ref), "lost BigMul UInt64 out");
    ref.signature.back() = 10;
    check(!t::linked_candidate(ref), "selected Int64 storage for UInt64 output");
    ref.name = "CopySign";
    ref.signature = {0, 2, 13, 13, 13};
    check(t::linked_candidate(ref), "lost Math.CopySign(Double, Double)");
    probe({0, 2, 12, 12, 12});
    ref.type = "System.MathF";
    check(t::linked_candidate(ref), "lost MathF.CopySign(Single, Single)");
    std::cout << "PASS " << scalar_count + half_roots.size() << " public scalar targets and signature boundaries\n";

    int positives = 0;
    const auto tested = [&](uint32_t row, uint8_t result, K output, Bytes params, std::vector<K> types,
                            bool instance = false, uint8_t arg = 0) {
        auto& m = method(row);
        t::LinkedSignature s;
        check(t::linked_core_candidate(m, arg), "missed internal candidate");
        if (!t::linked_core_signature(module, m, arg, s))
            throw std::runtime_error("missing " + m.type + "::" + m.name);
        check(s.result == result && s.parameters == params && s.signature.result.kind == output &&
                  s.signature.parameters.size() == types.size() && s.signature.instance == instance,
              "wrong projection");
        for (size_t i = 0; i < types.size(); i++)
            check(s.signature.parameters[i].kind == types[i], "wrong parameter");
        auto detached = m;
        check(!t::linked_core_signature(module, detached, arg, s), "detached metadata accepted");
        check(!t::linked_core_signature(module, m, arg ? 0 : 0x11, s), "open or wrong generic accepted");
        check(s.result == result && s.parameters == params, "failed call changed output");
        std::cout << "PASS " << m.type << "::" << m.name << " " << m.token << "\n";
        ++positives;
    };
    for (auto row : {0x661u, 0x1270u}) tested(row, 8, K::I32, {13}, {K::F64});
    for (auto row : {0x6bbu, 0x1df8u}) tested(row, 8, K::I32, {12}, {K::F32});
    tested(0x14fe, 8, K::I32, {17}, {K::HalfBits});
    for (auto row : {0x1d8du, 0x1474u}) tested(row, 5, K::I32, {}, {}, true);
    for (auto row : {0x1d8eu, 0x1475u}) tested(row, 4, K::I32, {}, {}, true);
    tested(0x1205, 7, K::I32, {}, {}, true);
    tested(0x1206, 6, K::I32, {}, {}, true);
    tested(0x1208, 11, K::I64, {}, {}, true);
    tested(0x1d90, 9, K::I32, {}, {}, true);
    tested(0x1477, 7, K::I32, {}, {}, true);
    tested(0x1209, 7, K::I32, {11}, {K::I64});
    tested(0x120a, 11, K::I64, {11}, {K::I64});
    tested(0x1d91, 5, K::I32, {9}, {K::I32});
    tested(0x1d92, 9, K::I32, {9}, {K::I32});
    for (auto row : {0x129cu, 0x129du, 0x129au}) tested(row, 2, K::I32, {13}, {K::F64});
    for (auto row : {0x1e24u, 0x1e25u, 0x1e22u}) tested(row, 2, K::I32, {12}, {K::F32});
    for (auto row : {0x1528u, 0x1529u, 0x1526u}) tested(row, 2, K::I32, {17}, {K::HalfBits});
    check(t::linked_candidate({ref.assembly, "System.Half", "IsEvenInteger", raw(0x1526)}),
          "lost Half.IsEvenInteger");
    tested(0x151c, 8, K::I32, {17}, {K::HalfBits});
    tested(0x7ded, 8, K::I32, {17}, {K::NFloatBits});
    tested(0x1489, 2, K::I32, {17}, {K::HalfBits});
    tested(0xd4d, 6, K::I32, {17}, {K::HalfBits});
    tested(0xd53, 7, K::I32, {17}, {K::HalfBits});
    tested(0x1478, 5, K::I32, {7}, {K::I32});
    tested(0x1479, 7, K::I32, {7}, {K::I32});
    for (const auto& [row, tag, output, count] : half_roots)
        tested(row, tag, output, Bytes(count, 17), std::vector<K>(count, K::HalfBits));
    tested(0x1494, 2, K::I32, {17, 17}, {K::HalfBits, K::HalfBits});
    for (auto row : roots) {
        const auto& m = method(row);
        if (m.name == "Sign" || m.name == "ILogB") continue;
        if (m.type == "System.Half") tested(row, 2, K::I32, {17}, {K::HalfBits});
        if (m.type == "System.Runtime.InteropServices.NFloat") tested(row, 2, K::I32, {17}, {K::NFloatBits});
    }
    for (auto row : {0x3f1u, 0x3f3u})
        tested(row, 2, K::I32, {17, 17}, {K::Decimal, K::Decimal});
    tested(0x44b, 9, K::I32, {}, {}, true);
    tested(0x44e, 11, K::I64, {}, {}, true);
    for (auto row : {0x473u, 0x474u})
        tested(row, 8, K::I32, {16, 16}, {K::DecimalAddress, K::DecimalAddress});
    tested(0x63c, 11, K::I64, {11, 9, 16}, {K::I64, K::I32, K::LinkedU64Address});
    for (auto row : {0x63eu, 0x699u})
        tested(row, 11, K::I64, {11, 11, 16}, {K::I64, K::I64, K::LinkedU64Address});
    tested(0x693, 1, K::Void, {17, 17}, {K::Decimal, K::Decimal}, false, 17);
    t::LinkedSignature none;
    check(!t::linked_signature(raw(0x693), 17, true, none), "bare generic admitted");
    check(t::linked_signature(raw(0x693), 8, true, none), "i32 throw regression");
    check(t::linked_signature(raw(0x63a), 0, true, none), "u32 BigMul regression");
    t::DecimalShape dec;
    check(t::decimal_shape(raw(0x398), true, dec) && dec.slots.signature.instance &&
              dec.slots.signature.parameters.at(0).kind == K::DecimalAddress,
          "private ctor regression");
    check(!t::decimal_shape(raw(0x473), false, dec), "external readonly addresses");
    check(!t::decimal_shape(raw(0x398), false, dec), "external constructor");
    tested(0x399, 5, K::I32, {}, {}, true);
    tested(0x39e, 8, K::I32, {0x1c}, {K::Object}, true);
    tested(0x3a1, 2, K::I32, {0x1c}, {K::Object}, true);
    for (auto row : {0x399u, 0x39eu, 0x3a1u}) {
        md::MemberIdentity id{ref.assembly, method(row).type, method(row).name, raw(row)};
        check(t::linked_candidate(id), "missing scalar or object Decimal receiver");
        id.signature.back() = 8;
        check(!t::linked_candidate(id), "wrong Decimal receiver slot");
        id.signature = raw(row);
        id.assembly = "Other, Version=10.0.0.0, Culture=neutral, PublicKeyToken=null, Flags=0";
        check(!t::linked_candidate(id), "untrusted owner of a tokenless signature");
    }
    for (auto row : {0x39fu, 0x3a2u}) {
        const uint8_t result = row == 0x39f ? 8 : 2;
        tested(row, result, K::I32, {17}, {K::Decimal}, true);
        md::MemberIdentity id{ref.assembly, method(row).type, method(row).name, raw(row)};
        check(t::linked_candidate(id), "missing Decimal instance comparison");
        id.signature = {0x20, 1, result, 17, 57};
        check(t::linked_candidate(id), "missing Decimal instance TypeRef");
        id.signature[2] = result == 2 ? 8 : 2;
        check(!t::linked_candidate(id), "wrong instance result");
        id.signature = {0, 1, result, 17, 57};
        check(!t::linked_candidate(id), "static comparison with one argument");
        id.signature = {0x20, 1, result, 0x1c};
        check(t::linked_candidate(id), "missing object overload");
        id.signature[2] = result == 2 ? 8 : 2;
        check(!t::linked_candidate(id), "wrong object comparison result");
        id.signature = {0x20, 1, result, 16, 17, 57};
        check(!t::linked_candidate(id), "byref instance parameter");
        id.signature = raw(row);
        id.type = "System.Math";
        check(!t::linked_candidate(id), "wrong receiver owner");
    }
    for (auto row : {0x39du, 0x3a4u, 0x3efu, 0x3f0u, 0x3f1u, 0x3f2u, 0x3f3u, 0x3f4u}) {
        const uint8_t result = row == 0x39d ? 8 : 2;
        t::LinkedSignature comparison;
        check(t::linked_core_signature(module, method(row), 0, comparison) &&
                  comparison.result == result && comparison.parameters == Bytes{17, 17},
              "wrong Decimal comparison slots");
        md::MemberIdentity id{ref.assembly, method(row).type, method(row).name, raw(row)};
        check(t::linked_candidate(id), "missing Decimal comparison MethodDef shape");
        id.signature = {0, 2, result, 17, 57, 17, 57};
        check(t::linked_candidate(id), "missing Decimal comparison TypeRef shape");
        id.signature[2] = result == 2 ? 8 : 2;
        check(!t::linked_candidate(id), "wrong Boolean/Int32 comparison result accepted");
        id.signature = {0, 2, result, 17, 57, 8};
        check(!t::linked_candidate(id), "wrong comparison argument accepted");
        id.signature = {0, 2, result, 17, 57, 17, 57};
        id.type = "System.Math";
        check(!t::linked_candidate(id), "wrong comparison owner accepted");
    }
    for (auto row : {0x416u, 0x653u}) {
        md::MemberIdentity id{
            "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0",
            method(row).type, method(row).name, raw(row)};
        check(t::linked_decimal_candidate(id), "missing decimal clamp candidate");
        id.signature = {0, 3, 17, 57, 17, 57, 17, 57, 17, 57};
        check(t::linked_decimal_candidate(id), "missing typeref candidate");
        id.signature.back() = 0;
        check(!t::linked_decimal_candidate(id), "zero decimal token");
    }
    auto& tbl = module.tables;
    int rejected = 0;
    const auto refusal = [&](uint32_t row, size_t offset, uint8_t from, uint8_t to, const char* label,
                             uint8_t high = 0) {
        check(data.at(offset) == from, "mutation drift");
        const auto prior = data.at(offset + 1);
        if (high) data[offset + 1] = high;
        data[offset] = to;
        const auto bad = md::parse_image(data.data(), data.size());
        data[offset] = from;
        data[offset + 1] = prior;
        t::Module view(bad);
        t::LinkedSignature old;
        old.result = 42;
        check(!t::linked_core_signature(view, bad.methods.at(row - 1), row == 0x693 ? 17 : 0, old), label);
        check(old.result == 42, "rejection wrote projected type");
        std::cout << "REJECT " << label << "\n";
        ++rejected;
    };
    refusal(0x399, tbl.offset(6, 0x399, 2), 0x86, 0x83, "nonpublic Decimal.Scale");
    refusal(0x399, method(0x399).signature_offset + 2, 5, 8, "wide Decimal.Scale");
    refusal(0x39e, tbl.offset(6, 0x39e, 2), 0xe6, 0xc6, "non-final CompareTo(object)");
    refusal(0x3a1, tbl.offset(6, 0x3a1, 2), 0xc6, 0xe6, "final Equals(object)");
    refusal(0x39e, method(0x39e).signature_offset + 3, 0x1c, 0x0e, "CompareTo(string)");
    refusal(0x3a1, method(0x3a1).signature_offset + 2, 2, 8, "wide Equals(object)");
    refusal(0x661, method(0x661).signature_offset + 3, 13, 12, "Math.ILogB wrong width");
    refusal(0x6bb, method(0x6bb).signature_offset + 2, 8, 9, "MathF.ILogB unsigned result");
    refusal(0x14fe, method(0x14fe).signature_offset + 5, 0x64, 0x68, "Half.ILogB wrong owner");
    refusal(0x1206, tbl.offset(6, 0x1206, 2), 0x83, 0x86, "public Double exponent reader");
    refusal(0x1d8e, method(0x1d8e).signature_offset + 2, 4, 5, "unsigned Single exponent");
    refusal(0x1477, method(0x1477).signature_offset + 2, 7, 6, "signed Half significand");
    refusal(0x120a, method(0x120a).signature_offset + 3, 11, 10, "signed Double bits");
    refusal(0x129c, method(0x129c).signature_offset + 3, 13, 12, "Double.IsInteger wrong argument");
    refusal(0x1e25, method(0x1e25).signature_offset + 2, 2, 8, "Single.IsOddInteger non-Boolean result");
    refusal(0x1528, method(0x1528).signature_offset + 5, 0x64, 0x68, "Half.IsInteger wrong owner");
    refusal(0x129a, tbl.offset(6, 0x129a, 2), 0x96, 0x93, "private Double.IsEvenInteger");
    refusal(0x1529, tbl.offset(6, 0x1529, 1) + 1, 0, 1, "Half.IsOddInteger wrong implementation flags");
    const auto even_locals = tbl.blob(tbl.get(17, method(0x1e22).local_signature & 0xffffffu, 0));
    refusal(0x1e22, even_locals.offset + 2, 9, 8, "signed Single.IsEvenInteger bit storage");
    refusal(0x151c, method(0x151c).signature_offset + 5, 0x64, 0x68, "wrong Half TypeDef");
    refusal(0x7ded, method(0x7ded).signature_offset + 5, 0x48, 0x44, "wrong NFloat TypeDef");
    refusal(0x151c, method(0x151c).signature_offset + 2, 8, 2, "wrong Half Sign result");
    refusal(0x1489, tbl.offset(6, 0x1489, 2), 0x93, 0x96, "widened Half.IsZero access");
    refusal(0x1482, tbl.offset(6, 0x1482, 1), 0, 32, "synchronized Half.IsNaN");
    refusal(0x1480, method(0x1480).signature_offset + 2, 2, 8, "wrong Half predicate result");
    refusal(0x152a, tbl.offset(6, 0x152a, 1) + 1, 0, 1, "wrong Half.IsPositive implementation flags");
    refusal(0x7d8f, method(0x7d8f).signature_offset + 5, 0x48, 0x44, "wrong NFloat predicate parameter");
    refusal(0x7d8e, tbl.offset(6, 0x7d8e, 2), 0x96, 0x93, "narrowed NFloat.IsNaN access");
    refusal(0x147e, method(0x147e).signature_offset + 8, 0x64, 0x68, "wrong second Half equality operand");
    refusal(0x14b3, method(0x14b3).signature_offset + 5, 0x64, 0x68, "wrong Half cast TypeDef");
    refusal(0x14b4, method(0x14b4).signature_offset + 2, 8, 12, "checked Half to Single");
    refusal(0x14ca, method(0x14ca).signature_offset + 2, 12, 13, "Half to Double");
    refusal(0x14b4, tbl.offset(6, 0x14b4, 2), 0x96, 0x93, "nonpublic checked Half conversion");
    refusal(0xd4d, method(0xd4d).signature_offset + 2, 6, 7, "unsigned HalfToInt16Bits result");
    refusal(0x1494, tbl.offset(6, 0x1494, 2), 0x91, 0x96, "public Half.AreZero");
    refusal(0xd53, method(0xd53).signature_offset + 5, 0x64, 0x68, "wrong Half payload owner");
    refusal(0x1478, method(0x1478).signature_offset + 3, 7, 6, "signed Half exponent argument");
    refusal(0x7ded, tbl.offset(2, 0x652, 0), 0x09, 0x11, "wrong NFloat layout");
    refusal(0x39f, tbl.offset(6, 0x39f, 2), 0xe6, 0xc6, "non-final Decimal instance comparison");
    refusal(0x3a2, method(0x3a2).signature_offset + 5, 4, 8, "wrong Decimal instance parameter");
    refusal(0x39f, method(0x39f).signature_offset + 2, 8, 2, "wrong Decimal instance result");
    refusal(0x3a2, tbl.offset(8, tbl.get(6, 0x3a2, 5), 0), 0, 1, "unexpected Decimal parameter flag");
    refusal(0x473, tbl.offset(8, tbl.get(6, 0x473, 5), 0), 1, 2, "in swapped to out");
    refusal(0x474, tbl.offset(8, tbl.get(6, 0x474, 5) + 1, 1), 2, 1, "duplicate parameter number");
    refusal(0x63c, tbl.offset(8, tbl.get(6, 0x63c, 5) + 2, 0), 2, 0, "out removed");
    refusal(0x63e, method(0x63e).signature_offset + 6, 11, 10, "signed out");
    refusal(0x699, tbl.offset(6, 0x699, 1), 0, 32, "synchronized fallback");
    refusal(0x473, method(0x473).signature_offset + 10, 4, 8, "wrong comparison TypeDef");
    refusal(0x3f3, method(0x3f3).signature_offset + 2, 2, 8, "wrong operator result");
    refusal(0x44b, method(0x44b).signature_offset + 2, 9, 8, "signed getter");
    refusal(0x44e, tbl.offset(6, 0x44e, 2), 0x83, 0x86, "wrong getter access");
    refusal(0x693, tbl.offset(6, 0x693, 1), 0, 32, "synchronized generic");
    refusal(0x693, tbl.offset(2, 0xa2, 0), 0x81, 0x01, "not abstract Math");
    refusal(0x63c, tbl.offset(2, 0xa2, 3), 0x94, 0x4c, "wrong Math base");
    refusal(0x473, tbl.offset(2, 0x82, 0), 0x13, 0x0b, "wrong nested DecCalc layout");
    refusal(0x474, tbl.offset(2, 0x82, 3), 0x3c, 0x94, "wrong nested DecCalc base", 2);
    refusal(0x44b, tbl.offset(2, 0x81, 0), 0x09, 0x11, "wrong Decimal layout");
    std::cout << "PASS " << positives << " registered helpers, " << rejected
              << " reloaded mutations, ownership, tags, constructor and external gates\n";
    return 0;
} catch (const md::ParseError& e) {
    std::cerr << e.status << " " << e.reason << "\n";
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
