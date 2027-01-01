#ifndef NOVACLR_BCL_NET10_BITCONVERTER_WRITE_H
#define NOVACLR_BCL_NET10_BITCONVERTER_WRITE_H

#include "bcl/net10/service_catalog.h"
#include "types/binding.h"

#include <cstdint>

namespace novaclr::ir {
struct CheckedMethod;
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

// Authenticate the 13 pinned .NET 10.0.14 System.BitConverter::TryWriteBytes
// overloads (0x06000D13..0x06000D2B) by CoreLib MVID, owner, flags, exact
// signature, and exact IL bytes. Never widens Unsafe::WriteUnaligned to user
// code or arbitrary CoreLib callers.
bool is_bitconverter_write_caller(const types::BindingScope& scope, types::Definition caller);
std::uint32_t bitconverter_write_offset(const types::BindingScope& scope, types::Definition caller);

// Pure-const complete CheckedMethod body validator for all 13 CoreLib
// System.BitConverter::TryWriteBytes overloads. Verifies exact 3-block CFG,
// Span<byte>::get_Length bounds check, exact width constant or SizeOf(Half),
// Op::Bge guard, false-return path, MemoryMarshal::GetReference<byte> producer,
// value load/bool normalization, WriteUnaligned site, roots, and true-return path.
bool valid_bitconverter_write_body(const types::InstantiationTable& table, std::uint32_t caller,
                                   types::Definition caller_definition,
                                   const ir::CheckedMethod& checked);

// Pure-const publication-time & call-driver validator for BitConverter's
// bounded Service::WriteUnaligned site (exact offset, target MethodSpec,
// writable byte& root, typed Value root for Half/Int128/UInt128, and complete
// body + exact site identity verification when checked != nullptr).
bool valid_bitconverter_write_site(const types::InstantiationTable& table, std::uint32_t caller,
                                   types::Definition caller_definition, const ir::ManagedSite& site,
                                   const ir::CheckedMethod* checked = nullptr);

// Prepare-time, publication-time, and runtime handlers for Math/MathF::SinCos
// returning ValueTuple<T, T> under deterministic FloatingEnvironment + errno hygiene.
void validate_math_sincos_binding(types::InstantiationTable& table, types::LayoutTable& layouts,
                                  const ir::ManagedBinding& binding);
bool valid_math_sincos_site(const types::InstantiationTable& table, std::uint32_t caller,
                            types::Definition caller_definition, const ir::ManagedSite& site);
void execute_math_sincos(const ir::ManagedSite& site, vm::ManagedValues& values,
                         vm::ManagedHeap& heap, types::LayoutTable& layouts);

// Prepare-time, publication-time, and runtime handlers for the primitive self-call
// branch (IL_0012) of Double/Single::ConvertToIntegerNative<T>.
void validate_float_to_int_native_binding(types::InstantiationTable& table,
                                          types::LayoutTable& layouts, std::uint32_t caller,
                                          const ir::ManagedBinding& binding);
bool valid_float_to_int_native_site(const types::InstantiationTable& table, std::uint32_t caller,
                                    types::Definition caller_definition,
                                    const ir::ManagedSite& site);
void execute_float_to_int_native(const ir::ManagedSite& site, vm::ManagedValues& values,
                                 vm::ManagedHeap& heap, types::LayoutTable& layouts,
                                 std::uint32_t caller);

}  // namespace novaclr::bcl::net10

#endif
