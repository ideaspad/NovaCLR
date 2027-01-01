#ifndef NOVACLR_BCL_NET10_SIMD_VIEWS_H
#define NOVACLR_BCL_NET10_SIMD_VIEWS_H

#include "bcl/net10/service_catalog.h"
#include "types/binding.h"

#include <cstdint>

namespace novaclr::ir {
struct ManagedBinding;
struct ManagedSite;
}

namespace novaclr::types {
class InstantiationTable;
class LayoutTable;
}

namespace novaclr::vm {
class ManagedHeap;
class ManagedValues;
}

namespace novaclr::bcl::net10 {

enum class SimdOp : std::uint8_t {
    None,
    Vector64GetElementUnsafe,
    Vector64SetElementUnsafe,
    Vector128GetElementUnsafe,
    Vector128SetElementUnsafe,
    Vector128SetLowerUnsafe,
    Vector128SetUpperUnsafe,
    Vector64BitwiseAnd,
    Vector64BitwiseOr,
    Vector64ExclusiveOr,
    Vector64OnesComplement,
    Vector128AsVector2,
    Vector2AsVector128Unsafe,
    Vector128AsVector3,
    Vector3AsVector128Unsafe,
};

// Closed 12-primitive Vector64/Vector128 IsSupported whitelist (ADR-0033):
// sbyte, byte, short, ushort, int, uint, long, ulong, float, double, nint, nuint.
constexpr bool is_supported_simd_primitive(std::uint8_t element) noexcept {
    return (element >= 0x04u && element <= 0x0du) || element == 0x18u || element == 0x19u;
}

// Authenticate a pinned .NET 10.0.14 System.Private.CoreLib SIMD leaf method
// (Groups 1-3: lane/half accessors, Vector64 bitwise ops, Vector128<->Vector2/3 casts).
SimdOp classify_simd_op(const types::BindingScope& scope, types::Definition method);
Service simd_service_for(SimdOp op) noexcept;
bool is_simd_service(Service service) noexcept;

// True for Vector64/Vector128::GetElementUnsafe where parameter 0 is an `in`
// read-only byref (accepts both writable and readonly_byref callers).
bool simd_readonly_receiver(const types::BindingScope& scope, types::Definition method);

// Prepare-time validation of closed 12-primitive T, exact vector/scalar shapes,
// readonly_byref discipline, and target layouts.
void validate_simd_binding(types::InstantiationTable& table, types::LayoutTable& layouts,
                           const ir::ManagedBinding& binding, Service service);

// Pure-const publication-time & restricted-site validator: exact CoreLib target,
// closed 12-primitive T, exact parameter/result ValueTypes, exact site.roots,
// static_call, symbol != 0, and exact caller IL call_operand != 0.
bool valid_simd_service_site(const types::InstantiationTable& table, std::uint32_t caller,
                             types::Definition caller_definition, const ir::ManagedSite& site);

// Pure-software deterministic executor for Service::Simd* leaves (Win-x64 & Wasm32).
void execute_simd_service(const ir::ManagedSite& site, vm::ManagedValues& values,
                          vm::ManagedHeap& heap, types::LayoutTable& layouts);

}  // namespace novaclr::bcl::net10

#endif
