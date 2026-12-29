#ifndef NOVACLR_VM_TYPED_ASYNC_MACHINE_H
#define NOVACLR_VM_TYPED_ASYNC_MACHINE_H

#include <cstdint>

namespace novaclr::vm::typed {

struct Module;
struct Call;
struct Type;

enum class AsyncField : uint32_t {
    State = 1, Builder, Input, Awaiter, SecondInput, Spill, SecondAwaiter, SecondSpill, ThirdSpill
};

// Type and field arguments are full metadata tokens in the supplied module.
// A missing or unsupported machine has no dispatchable MoveNext MethodDef.
bool async_machine_type(const Module& module, uint32_t token);
bool async_machine_class(const Module& module, uint32_t token);
bool bind_async_constructor(const Module& module, uint32_t token, Call& result);
Type async_machine_awaiter(const Module& module, uint32_t token);
bool async_machine_has_awaiter(const Module& module, uint32_t token, Type type);
Type async_machine_builder(const Module& module, uint32_t token);
uint32_t async_move_next(const Module& module, uint32_t token);
// The unique attributed method allowed to initialize checked public captures.
uint32_t async_machine_kickoff(const Module& module, uint32_t token);
bool bind_async_field(const Module& module, uint32_t token, Call& result);
// Extra indices can represent public parameters or private spills. Report the
// exact role found by the same metadata inspection that produced the binding.
bool bind_async_field(const Module& module, uint32_t token, Call& result, bool& input);

}  // namespace novaclr::vm::typed

#endif
