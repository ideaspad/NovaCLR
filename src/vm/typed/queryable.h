#ifndef NOVACLR_VM_TYPED_QUERYABLE_H
#define NOVACLR_VM_TYPED_QUERYABLE_H

#include "vm/typed/plan.h"

namespace novaclr::vm::typed::queryable {

// Distinguish query declarations from IEnumerable during
// verification. Execution reuses the checked, deferred Int32 query plans.
inline constexpr Type sequence{Kind::IntEnumerable, 5};
inline constexpr Type ordered{Kind::IntEnumerable, 6};
inline constexpr Type untyped{Kind::IntEnumerable, 7};

inline constexpr uint32_t operation = 0x40000000u;
inline constexpr uint32_t construct = operation | 0x01000000u;
inline constexpr uint32_t element_type = operation | 0x02000000u;
inline constexpr uint32_t cast = operation | 0x03000000u;
inline constexpr uint32_t opcode = 0xffu;
inline constexpr uint32_t binary_lambda(size_t parameter) { return 1u << (8 + parameter); }
inline constexpr uint32_t predicate(size_t parameter) { return 1u << (16 + parameter); }

}  // namespace novaclr::vm::typed::queryable
#endif
