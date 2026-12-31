#ifndef NOVACLR_BCL_NET10_PINNED_ARGUMENTS_H
#define NOVACLR_BCL_NET10_PINNED_ARGUMENTS_H

#include "il/decode.h"
#include "metadata/cli_signature.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace novaclr::bcl::net10::pinned_arguments {

using Index = std::uint32_t;

// This proof grants no service. It verifies a single restricted lifetime
// before the caller authenticates the import and its declaring wrapper.
struct Use {
    Index token;
    Index offset;
};

inline void require(bool ok, Index offset) {
    if (!ok) {
        throw Failure{Error::Unsupported, "Pinned buffer call lacks a complete borrow proof",
                      unknown_offset, offset};
    }
}

inline bool pinned_or_spill(const metadata::TypeSignature& local) {
    if (!local.modifiers.empty() || local.children.size() != 1 ||
        local.element != (local.pinned ? 0x10 : 0x0f)) {
        return false;
    }
    const auto& byte = local.children.front();
    return byte.element == 5 && byte.children.empty() && !byte.pinned && byte.modifiers.empty();
}

enum class Kind { Argument, Pin, Pointer, Length, Zero, Release };
struct Value {
    Kind kind;
    Index origin;
};

enum class State { Available, Assigned, Consumed, Released };
struct Local {
    State state = State::Available;
    Index origin = 0;
};

// The projection leaves the original ldarg instructions on the stack.
// Therefore each argument must be loaded once, in order. Temporary spills
// may preserve a projected pointer but cannot change its source.
inline Use prove(const std::vector<metadata::TypeSignature>& locals, Index count,
                 const std::vector<il::Decoded>& code, Index max_stack) {
    using il::Code;
    require((count == 2 || count == 3) && max_stack >= count && !code.empty() &&
            locals.size() >= count - 1 && locals.size() <= 3 &&
            std::all_of(locals.begin(), locals.end(), pinned_or_spill), 0);
    std::vector<Local> slots(locals.size());
    std::vector<Value> stack;
    Index loaded = 0;
    Use call{};
    for (const auto& ins : code) {
        const auto at = ins.il_offset;
        const auto operand = ins.operand;
        require(ins.prefixes.empty() && ins.targets.empty(), at);
        if (ins.code != Code::Call && ins.code != Code::Ldarg && ins.code != Code::Ret) {
            require(ins.next_offset == at + 1, at);
        }
        switch (ins.code) {
        case Code::Nop:
            break;
        case Code::Ldarg:
            require(!call.token && operand == loaded && loaded < count, at);
            ++loaded;
            stack.push_back({loaded == count ? Kind::Length : Kind::Argument, operand});
            break;
        case Code::LdcI4:
            require(call.token && !operand && stack.empty(), at);
            stack.push_back({Kind::Zero, 0});
            break;
        case Code::ConvU:
            require(!stack.empty() && stack.back().kind == (call.token ? Kind::Zero : Kind::Pin), at);
            stack.back().kind = call.token ? Kind::Release : Kind::Pointer;
            break;
        case Code::Stloc: {
            require(operand < slots.size() && !stack.empty(), at);
            auto& slot = slots[operand];
            const auto value = stack.back();
            stack.pop_back();
            if (call.token) {
                require(locals[operand].pinned && slot.state == State::Consumed &&
                        value.kind == Kind::Release, at);
                slot.state = State::Released;
            } else {
                const auto expected = locals[operand].pinned ? Kind::Argument : Kind::Pointer;
                require(slot.state == State::Available && value.kind == expected, at);
                slot = {State::Assigned, value.origin};
            }
            break;
        }
        case Code::Ldloc: {
            require(!call.token && operand < slots.size(), at);
            auto& slot = slots[operand];
            require(slot.state == State::Assigned, at);
            slot.state = State::Consumed;
            stack.push_back({locals[operand].pinned ? Kind::Pin : Kind::Pointer, slot.origin});
            break;
        }
        case Code::Call:
            require(!call.token && operand && loaded == count && stack.size() == count, at);
            for (Index i = 0; i < count; ++i) {
                require(stack[i].origin == i &&
                        stack[i].kind == (i + 1 == count ? Kind::Length : Kind::Pointer), at);
            }
            call = {operand, at};
            stack.clear();
            break;
        case Code::Ret:
            require(&ins == &code.back() && call.token && stack.empty(), at);
            for (Index i = 0; i < slots.size(); ++i) {
                require(slots[i].state == (locals[i].pinned ? State::Released : State::Consumed), at);
            }
            return call;
        default:
            require(false, at);
        }
        require(stack.size() <= max_stack, at);
    }
    throw Failure{Error::Unsupported, "Pinned buffer call lacks a return"};
}

}  // namespace novaclr::bcl::net10::pinned_arguments

#endif
