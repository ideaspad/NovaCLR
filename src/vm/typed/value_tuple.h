#ifndef NOVACLR_VM_TYPED_VALUE_TUPLE_H
#define NOVACLR_VM_TYPED_VALUE_TUPLE_H

#include <cstdint>

namespace novaclr::vm::typed {

struct BindingRequest;
struct Call;
struct Module;

// ValueTuple.token is 0 for System.ValueTuple and otherwise the number
// of Int32 elements. Rest holds the remaining elements after the first seven.
enum class ValueTupleOp : uint32_t { Ctor, Create, ToTuple, ToValueTuple, Equals, CompareTo };

bool bind_value_tuple(const BindingRequest& request, Call& result);
// A field binding retains the original MemberRef token and its closed owner.
// Call.id is the zero-based physical field index. The result is the field type.
bool bind_value_tuple_field(const Module& module, uint32_t token, Call& result);

}  // namespace novaclr::vm::typed
#endif
