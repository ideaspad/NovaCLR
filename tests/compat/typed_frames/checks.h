#ifndef NOVACLR_TESTS_TYPED_FRAMES_CHECKS_H
#define NOVACLR_TESTS_TYPED_FRAMES_CHECKS_H

#include "vm/typed/frame_map.h"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace typed_frames {

namespace typed = novaclr::vm::typed;
using novaclr::ir::stack::Access;
using novaclr::ir::stack::Lifetime;
using novaclr::ir::stack::Root;
using StackKind = novaclr::ir::stack::Kind;

inline void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

inline const typed::FramePoint& point(const typed::FrameMap& map, uint32_t pc, size_t height) {
    const auto* result = map.point(pc);
    check(result != nullptr, "missing frame at reachable instruction");
    check(result->slots.size() == map.layout.stack_begin() + height, "wrong evaluation stack height");
    return *result;
}

inline const typed::FrameVariable& slot(const typed::FramePoint& state, size_t index, typed::Kind storage,
                                       StackKind kind, Root root, bool initialized = true) {
    const auto& value = state.slots.at(index);
    check(value.type.kind == storage, "wrong verified storage type");
    check(value.slot.valid() && value.slot.kind == kind, "wrong frame slot type");
    check(value.slot.root == root, "lost or spurious root");
    check(value.slot.initialized == initialized, "wrong definite assignment");
    return value;
}

inline void address(const typed::FramePoint& state, size_t index, Lifetime lifetime) {
    const auto& value = slot(state, index, typed::Kind::ByRef, StackKind::ByRef, Root::Interior);
    check(value.slot.lifetime == lifetime, "wrong managed address lifetime");
    check(value.slot.access == Access::Writable, "wrong managed address access");
}

inline typed::Instruction instruction(uint32_t il, uint32_t op, uint32_t operand = 0, uint32_t target = 0) {
    return {il, op, operand, target, {}};
}

inline bool is_collection(const typed::Plan& plan, const typed::Instruction& ins) {
    return ins.op == 0x28 && plan.calls.at(ins.operand).builtin == typed::Builtin::GCCollect;
}

const typed::Function& method(const typed::Plan& plan, std::string_view name);
uint32_t call_index(const typed::Function& caller, const typed::Function& callee);
void reject(const typed::Module& module, const typed::Plan& plan, const typed::Function& function,
            uint32_t il, int32_t status = 3);
void check_flow(const typed::Module& module, const typed::Plan& plan);
void check_sequences(const typed::Module& module, const typed::Plan& plan);

}  // namespace typed_frames

#endif
