#ifndef NOVACLR_VM_TYPED_NULLABLE_H
#define NOVACLR_VM_TYPED_NULLABLE_H

#include <cstdint>

namespace novaclr::vm::typed {

struct BindingRequest;
struct Call;
struct Module;

enum class NullableOp : uint32_t {
    Ctor, HasValue, Value, Default, DefaultFallback, Equals, HashCode, ToString,
    Implicit, Explicit, Compare, StaticEquals, ValueRef, UnderlyingType
};

bool bind_nullable(const BindingRequest& request, Call& result);
bool bind_constrained_nullable(const Module& module, uint32_t token, uint32_t constraint, Call& result);

}  // namespace novaclr::vm::typed
#endif
