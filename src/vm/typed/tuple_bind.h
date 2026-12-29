#ifndef NOVACLR_VM_TYPED_TUPLE_BIND_H
#define NOVACLR_VM_TYPED_TUPLE_BIND_H

#include <cstdint>

namespace novaclr::vm::typed {

struct BindingRequest;
struct Call;
struct Module;
class Shape;

enum class TupleObjectOp : uint32_t { Length, Item, Equals, HashCode, ToString };
bool bind_constrained_tuple(const Module& module, uint32_t token, uint32_t constraint, Call& result);

constexpr uint8_t tuple_limit = 21;
constexpr uint8_t physical_arity(uint8_t n) { return n > 7 ? 8 : n; }

// Closed owners carry the logical element count, not the physical field
// count. After seven elements each Rest is another tuple of the same family.
bool generic_tuple_signature(Shape& signature, uint8_t arity, bool value = false);
uint8_t closed_tuple_arity(const Module& module, uint32_t parent, bool value);

// Call.id is the logical arity for allocation and deconstruction, or the
// zero-based getter index. Index 7 is Rest. Tuple.Create wraps the eighth
// Int32 while TupleCtor receives an already constructed nested instance.
bool bind_tuple(const BindingRequest& request, Call& result);

}  // namespace novaclr::vm::typed

#endif
