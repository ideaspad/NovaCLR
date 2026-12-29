#ifndef NOVACLR_VM_TYPED_ASYNC_CLOSED_H
#define NOVACLR_VM_TYPED_ASYNC_CLOSED_H

#include "vm/typed/async_bind.h"
#include "vm/typed/async_machine.h"

namespace novaclr::vm::typed::closed_async {

// Internal keys only. The same TypeDef, FieldDef or MoveNext MethodDef can be
// active in two closures in one plan. Preserve the row and the signed type
// independently of plan construction order and the caller's MemberRef.
constexpr uint32_t row_mask = 0x00ffffffu;
constexpr uint32_t machine_i32 = 0xb0000000u;
constexpr uint32_t machine_i64 = 0xb1000000u;
constexpr uint32_t field_base = 0xb2000000u;
constexpr uint32_t body_base = 0xb4000000u;
constexpr uint32_t call_base = 0xb6000000u;

inline const AsyncScalar* scalar(Type argument) {
    if (argument == Type{Kind::I32}) return &async_i32;
    if (argument == Type{Kind::I64}) return async_scalar(10);
    return nullptr;
}

inline const AsyncScalar* family(uint32_t key) {
    if ((key & ~row_mask) == machine_i32) return &async_i32;
    if ((key & ~row_mask) == machine_i64) return async_scalar(10);
    return nullptr;
}

inline uint32_t machine(uint32_t definition, Type argument) {
    if (definition >> 24 != 2 || !(definition & row_mask) || !scalar(argument)) return 0;
    return (argument.kind == Kind::I32 ? machine_i32 : machine_i64) | (definition & row_mask);
}

inline uint32_t definition(uint32_t key) {
    return family(key) ? 0x02000000u | (key & row_mask) : key;
}

inline uint32_t owner(const Function& fn) {
    if (fn.declaring_arguments.size() == 1 && fn.method_arguments.empty()) {
        const auto key = machine(fn.owner, fn.declaring_arguments.front());
        if (key) return key;
    }
    return fn.owner;
}

inline uint32_t field(uint32_t machine_key, uint32_t token) {
    return field_base | (machine_key & 0x01000000u) | (token & row_mask);
}

inline uint32_t body(uint32_t machine_key, uint32_t token) {
    return family(machine_key) ? body_base | (machine_key & 0x01000000u) | (token & row_mask) : token;
}

inline bool retained(uint32_t key) { return (key & 0xfe000000u) == body_base; }

inline Type take_task(Shape& shape, const AsyncScalar& argument, uint8_t variable) {
    auto sig = shape;
    if (!sig.take({0x15})) return {};
    const bool value = sig.take({0x11});
    if (!value && !sig.take({0x12})) return {};
    if (!sig.runtime(value ? "ValueTask`1" : "Task`1", "System.Threading.Tasks") ||
        !sig.take({1, variable, 0})) return {};
    shape.commit(sig);
    return value ? argument.value : argument.task;
}

// Resolve the sole generic slot in a verified static kickoff (!!0) or its
// nested MoveNext (!0). No caller may supply both scopes or use an open type.
uint32_t scope(const Module&, const Function&);
bool bind_field(const Module&, const Function&, uint32_t token, Call&, bool& input);
bool bind_call(const Module&, const Function&, uint32_t token, Call&);
bool bind_task_owner(const BindingRequest&, Call&, Type owner);

}  // namespace novaclr::vm::typed::closed_async

#endif
