#ifndef NOVACLR_VM_TYPED_HARDWARE_H
#define NOVACLR_VM_TYPED_HARDWARE_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/runtime_helper.h"

namespace novaclr::vm::typed {
namespace hardware_detail {

constexpr auto assembly = "System.Runtime.Intrinsics, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
constexpr auto ns = "System.Runtime.Intrinsics";

// Only the exact public ISA owners in the 10.0.14 contract are capability probes.
// Nested TypeRefs carry their namespace on the outermost row.
inline bool isa_owner(const Module& module, uint32_t row) {
    const auto& t = module.tables;
    std::string_view parts[3];
    for (size_t i = 0; i < 3; ++i) {
        if (!row || row > t.count(1)) return false;
        parts[i] = t.string(t.get(1, row, 1));
        const auto scope = t.get(1, row, 0);
        if ((scope & 3u) == 3) {
            if (!t.string(t.get(1, row, 2)).empty()) return false;
            row = scope >> 2;
            continue;
        }
        struct Owner { std::string_view space, root, inner, leaf; };
        static constexpr Owner owners[] = {
            {"System.Runtime.Intrinsics.Arm", "AdvSimd", "", ""},
            {"System.Runtime.Intrinsics.Arm", "AdvSimd", "Arm64", ""},
            {"System.Runtime.Intrinsics.Arm", "Aes", "", ""},
            {"System.Runtime.Intrinsics.Arm", "Aes", "Arm64", ""},
            {"System.Runtime.Intrinsics.Arm", "ArmBase", "", ""},
            {"System.Runtime.Intrinsics.Arm", "ArmBase", "Arm64", ""},
            {"System.Runtime.Intrinsics.Arm", "Crc32", "", ""},
            {"System.Runtime.Intrinsics.Arm", "Crc32", "Arm64", ""},
            {"System.Runtime.Intrinsics.Arm", "Dp", "", ""},
            {"System.Runtime.Intrinsics.Arm", "Dp", "Arm64", ""},
            {"System.Runtime.Intrinsics.Arm", "Rdm", "", ""},
            {"System.Runtime.Intrinsics.Arm", "Rdm", "Arm64", ""},
            {"System.Runtime.Intrinsics.Arm", "Sha1", "", ""},
            {"System.Runtime.Intrinsics.Arm", "Sha1", "Arm64", ""},
            {"System.Runtime.Intrinsics.Arm", "Sha256", "", ""},
            {"System.Runtime.Intrinsics.Arm", "Sha256", "Arm64", ""},
            {"System.Runtime.Intrinsics.Arm", "Sve", "", ""},
            {"System.Runtime.Intrinsics.Arm", "Sve", "Arm64", ""},
            {"System.Runtime.Intrinsics.Arm", "Sve2", "", ""},
            {"System.Runtime.Intrinsics.Arm", "Sve2", "Arm64", ""},
            {"System.Runtime.Intrinsics.Wasm", "PackedSimd", "", ""},
            {"System.Runtime.Intrinsics.X86", "Aes", "", ""},
            {"System.Runtime.Intrinsics.X86", "Aes", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Avx", "", ""},
            {"System.Runtime.Intrinsics.X86", "Avx", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Avx10v1", "", ""},
            {"System.Runtime.Intrinsics.X86", "Avx10v1", "V512", ""},
            {"System.Runtime.Intrinsics.X86", "Avx10v1", "V512", "X64"},
            {"System.Runtime.Intrinsics.X86", "Avx10v1", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Avx10v2", "", ""},
            {"System.Runtime.Intrinsics.X86", "Avx10v2", "V512", ""},
            {"System.Runtime.Intrinsics.X86", "Avx10v2", "V512", "X64"},
            {"System.Runtime.Intrinsics.X86", "Avx10v2", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Avx2", "", ""},
            {"System.Runtime.Intrinsics.X86", "Avx2", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512BW", "", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512BW", "VL", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512BW", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512CD", "", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512CD", "VL", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512CD", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512DQ", "", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512DQ", "VL", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512DQ", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512F", "", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512F", "VL", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512F", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512Vbmi", "", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512Vbmi", "VL", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512Vbmi", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512Vbmi2", "", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512Vbmi2", "VL", ""},
            {"System.Runtime.Intrinsics.X86", "Avx512Vbmi2", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "AvxVnni", "", ""},
            {"System.Runtime.Intrinsics.X86", "AvxVnni", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "AvxVnniInt16", "", ""},
            {"System.Runtime.Intrinsics.X86", "AvxVnniInt16", "V512", ""},
            {"System.Runtime.Intrinsics.X86", "AvxVnniInt16", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "AvxVnniInt8", "", ""},
            {"System.Runtime.Intrinsics.X86", "AvxVnniInt8", "V512", ""},
            {"System.Runtime.Intrinsics.X86", "AvxVnniInt8", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Bmi1", "", ""},
            {"System.Runtime.Intrinsics.X86", "Bmi1", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Bmi2", "", ""},
            {"System.Runtime.Intrinsics.X86", "Bmi2", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Fma", "", ""},
            {"System.Runtime.Intrinsics.X86", "Fma", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Gfni", "", ""},
            {"System.Runtime.Intrinsics.X86", "Gfni", "V256", ""},
            {"System.Runtime.Intrinsics.X86", "Gfni", "V512", ""},
            {"System.Runtime.Intrinsics.X86", "Gfni", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Lzcnt", "", ""},
            {"System.Runtime.Intrinsics.X86", "Lzcnt", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Pclmulqdq", "", ""},
            {"System.Runtime.Intrinsics.X86", "Pclmulqdq", "V256", ""},
            {"System.Runtime.Intrinsics.X86", "Pclmulqdq", "V512", ""},
            {"System.Runtime.Intrinsics.X86", "Pclmulqdq", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Popcnt", "", ""},
            {"System.Runtime.Intrinsics.X86", "Popcnt", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Sse", "", ""},
            {"System.Runtime.Intrinsics.X86", "Sse", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Sse2", "", ""},
            {"System.Runtime.Intrinsics.X86", "Sse2", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Sse3", "", ""},
            {"System.Runtime.Intrinsics.X86", "Sse3", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Sse41", "", ""},
            {"System.Runtime.Intrinsics.X86", "Sse41", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Sse42", "", ""},
            {"System.Runtime.Intrinsics.X86", "Sse42", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "Ssse3", "", ""},
            {"System.Runtime.Intrinsics.X86", "Ssse3", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "X86Base", "", ""},
            {"System.Runtime.Intrinsics.X86", "X86Base", "X64", ""},
            {"System.Runtime.Intrinsics.X86", "X86Serialize", "", ""},
            {"System.Runtime.Intrinsics.X86", "X86Serialize", "X64", ""},

        };
        const auto space = t.string(t.get(1, row, 2));
        for (const auto& allowed : owners) {
            if (allowed.space == space && allowed.root == parts[i] &&
                allowed.inner == (i ? parts[i - 1] : std::string_view{}) &&
                allowed.leaf == (i == 2 ? parts[0] : std::string_view{}) &&
                (i == 0 || !allowed.inner.empty()) && (i != 2 || !allowed.leaf.empty())) {
                return assembly_type_ref(module, row, allowed.root, space, assembly);
            }
        }
        return false;
    }
    return false;
}

// Vector<T> keeps its own identity even when its storage size equals Vector128<T>.
#ifdef NOVACLR_NUMERICS_AVX2
inline constexpr int numerics_width = 32;
#else
inline constexpr int numerics_width = 16;
#endif

inline bool numerics_vector(const Module& module, uint32_t row, bool generic) {
    constexpr auto vectors = "System.Numerics.Vectors, Version=10.0.0.0, Culture=neutral, "
                             "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    return assembly_type_ref(module, row, generic ? "Vector`1" : "Vector", "System.Numerics", vectors);
}

inline int vector_bytes(const Module& module, uint32_t row, bool generic) {
    const auto vector = [&](std::string_view name) {
        return assembly_type_ref(module, row, name, ns, assembly);
    };
    if (vector(generic ? "Vector64`1" : "Vector64")) return 8;
    if (vector(generic ? "Vector128`1" : "Vector128")) return 16;
    if (vector(generic ? "Vector256`1" : "Vector256")) return 32;
    if (vector(generic ? "Vector512`1" : "Vector512")) return 64;
    return 0;
}

}  // namespace hardware_detail

inline bool bind_hardware(const BindingRequest& req, Call& result) {
    using Op = RuntimeHelperOp;
    const bool supported = req.name == "get_IsSupported";
    const bool accelerated = req.name == "get_IsHardwareAccelerated";
    const bool count = req.name == "get_Count";
    if ((!supported && !accelerated && !count) || req.instantiated || req.forwarding_exception ||
        req.int_comparer || !req.shape.end({0, 0, static_cast<uint8_t>(count ? 8 : 2)})) return false;
    const auto bind = [&](Op op) {
        result = {{{Kind::I32}, {}, false}, {}, req.token, Builtin::RuntimeHelper, static_cast<uint32_t>(op)};
        return true;
    };
    const auto row = req.parent >> 3;
    if ((req.parent & 7u) == 1) {
        if (accelerated && hardware_detail::numerics_width == 32 &&
            hardware_detail::numerics_vector(req.module, row, false)) {
            return bind(Op::NumericsAccelerated);
        }
        if ((supported && hardware_detail::isa_owner(req.module, row)) ||
            (accelerated && (hardware_detail::vector_bytes(req.module, row, false) ||
                             hardware_detail::numerics_vector(req.module, row, false)))) {
            // ISA-specific entry points are independent of the Numerics profile.
            return bind(Op::HardwareUnavailable);
        }
        return false;
    }
    const auto& t = req.module.tables;
    if (accelerated || (req.parent & 7u) != 4 || !row || row > t.count(27)) return false;
    Shape spec(req.module, t.blob(t.get(27, row, 0)));
    uint32_t owner = 0;
    if (!spec.take({0x15, 0x11}) || !spec.type_ref(owner) || !spec.take({1})) return false;
    const auto rid = owner & 0xffffff;
    const int bytes = hardware_detail::numerics_vector(req.module, rid, true)
                      ? hardware_detail::numerics_width : hardware_detail::vector_bytes(req.module, rid, true);
    if (!bytes) return false;
    int width = 0;
    if (spec.end({4}) || spec.end({5})) width = 1;
    else if (spec.end({6}) || spec.end({7})) width = 2;
    else if (spec.end({8}) || spec.end({9}) || spec.end({12})) width = 4;
    else if (spec.end({10}) || spec.end({11}) || spec.end({13})) width = 8;
    else if (spec.end({0x18}) || spec.end({0x19})) width = sizeof(void*);
    else if (supported && (spec.end({2}) || spec.end({3}))) return bind(Op::HardwareUnavailable);
    else return false;
    if (supported) return bind(Op::VectorElementSupported);
    return bind(static_cast<Op>(static_cast<uint32_t>(Op::VectorCountBase) + bytes / width));
}

}  // namespace novaclr::vm::typed

#endif
