#ifndef NOVACLR_VM_TYPED_REFERENCE_SPAN_H
#define NOVACLR_VM_TYPED_REFERENCE_SPAN_H

#include <cstdint>

namespace novaclr::vm::typed {

struct BindingRequest;
struct Call;
struct Function;
struct Module;

enum class ReferenceSpanOp : uint32_t {
    Construct = 1, Convert, Empty, Length, IsEmpty, Slice, Item, Pinnable, Equal, NotEqual, CastUp,
    CopyTo, TryCopyTo, ToArray, ToReadOnly, Clear, Fill
};

// Both element types are references, but object arrays live in the managed
// heap and string arrays in the string pool. Their handles are disjoint.
bool bind_reference_span(const BindingRequest& request, Call& result);
bool bind_scoped_reference_span(const Module& module, uint32_t token, const Function& caller, Call& result);

}  // namespace novaclr::vm::typed

#endif
