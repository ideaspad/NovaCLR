#ifndef NOVACLR_VM_TYPED_ATOMIC_ACCESS_H
#define NOVACLR_VM_TYPED_ATOMIC_ACCESS_H

#include "vm/typed/bind_extension.h"

#include <atomic>
#include <mutex>

namespace novaclr::vm::typed {

enum class AtomicOp : uint8_t {
    Fence, ReadFence, WriteFence, Load, Store, Read, Add, Increment, Decrement,
    Exchange, CompareExchange, And, Or,
    Enter, TryEnter, Exit, IsEntered, Pulse, PulseAll, Wait,
};

// The embedding context has one owner. Keep all managed synchronization calls
// ordered, including aliases into the same slot, without treating ordinary
// payload bytes as std::atomic objects. This does not permit sharing a context.
inline std::mutex& atomic_access_lock() {
    static std::mutex gate;
    return gate;
}

inline constexpr auto atomic_threading_assembly =
    "System.Threading, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

inline bool bind_atomic_access(const BindingRequest& request, Call& result, Type delegate_argument = {}) {
    if (request.method_arity > 1 || request.int_comparer ||
        request.forwarding_exception || (request.parent & 7u) != 1) return false;
    constexpr auto assembly = atomic_threading_assembly;
    constexpr auto threads = "System.Threading.Thread, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    const auto owner = [&](std::string_view name, std::string_view identity) {
        return assembly_type_ref(request.module, request.parent >> 3, name, "System.Threading", identity);
    };
    const auto name = request.name;
    const bool locked = owner("Interlocked", assembly);
    const bool thread = owner("Thread", threads);
    const bool access = owner("Volatile", assembly);
    const bool monitor = owner("Monitor", assembly);
    if (!locked && !thread && !access && !monitor) return false;
    using Op = AtomicOp;
    const auto sig = request.shape;
    const auto bind = [&](Op op, uint8_t tag, Type output, std::initializer_list<Type> args) {
        const uint32_t id = (uint32_t{tag} << 8) | static_cast<uint32_t>(op);
        result = {{output, args, false}, {}, request.token, Builtin::Atomic, id};
        return true;
    };
    // MethodSpec supplies the exact storage type. Never substitute a primitive
    // signature for a generic call, even when the stack types happen to agree.
    const bool generic = request.instantiated;
    const auto substitution = request.method_argument_tag;
    const auto exchange = [&](uint8_t tag, Type value, Type address) {
        if (name == "Exchange" && sig.end({0x10, 1, 2, 0x1e, 0, 0x10, 0x1e, 0, 0x1e, 0}))
            return bind(Op::Exchange, tag, value, {address, value});
        if (name == "CompareExchange" && sig.end({0x10, 1, 3, 0x1e, 0, 0x10, 0x1e, 0, 0x1e, 0, 0x1e, 0}))
            return bind(Op::CompareExchange, tag, value, {address, value, value});
        return false;
    };
    if (generic && ((!access && !locked) || request.method_arity != 1)) return false;
    // A closed delegate still occupies one object-reference slot. Keep
    // the exact type on the address and operands, including the comparand.
    if (generic && locked && (substitution == 0x12 || substitution == 0x15) &&
        delegate_argument.kind == Kind::Delegate && delegate_argument.token) {
        return exchange(0x1c, delegate_argument, {Kind::ReferenceAddress, delegate_argument.token});
    }
    if (generic && (substitution == 0x0e || substitution == 0x1c)) {
        const Type value{substitution == 0x0e ? Kind::String : Kind::Object};
        const Type address{Kind::ReferenceAddress, substitution == 0x0e ? 0u : static_cast<uint32_t>(Kind::Object)};
        if (locked) return exchange(substitution, value, address);
        if (name == "Read" && sig.end({0x10, 1, 1, 0x1e, 0, 0x10, 0x1e, 0}))
            return bind(Op::Load, substitution, value, {address});
        if (name == "Write" && sig.end({0x10, 1, 2, 1, 0x10, 0x1e, 0, 0x1e, 0}))
            return bind(Op::Store, substitution, {}, {address, value});
        return false;
    }
    if (generic && !locked) return false;
    if (generic && substitution == 3) return exchange(3, {Kind::I32}, {Kind::CharAddress});
    if (!generic && (locked || thread)) {
        constexpr Type obj{Kind::Object};
        constexpr Type address{Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)};
        if (thread && name == "VolatileRead" && sig.end({0, 1, 0x1c, 0x10, 0x1c}))
            return bind(Op::Load, 0x1c, obj, {address});
        if (thread && name == "VolatileWrite" && sig.end({0, 2, 1, 0x10, 0x1c, 0x1c}))
            return bind(Op::Store, 0x1c, {}, {address, obj});
        if (locked && name == "Exchange" && sig.end({0, 2, 0x1c, 0x10, 0x1c, 0x1c}))
            return bind(Op::Exchange, 0x1c, obj, {address, obj});
        if (locked && name == "CompareExchange" && sig.end({0, 3, 0x1c, 0x10, 0x1c, 0x1c, 0x1c}))
            return bind(Op::CompareExchange, 0x1c, obj, {address, obj, obj});
    }
    if (monitor) {
        constexpr Type obj{Kind::Object}, integer{Kind::I32}, taken{Kind::ByRef, 2}, time{Kind::TimeSpan};
        if (sig.end({0, 1, 1, 0x1c})) {
            if (name == "Enter") return bind(Op::Enter, 0, {}, {obj});
            if (name == "Exit") return bind(Op::Exit, 0, {}, {obj});
            if (name == "Pulse") return bind(Op::Pulse, 0, {}, {obj});
            if (name == "PulseAll") return bind(Op::PulseAll, 0, {}, {obj});
        }
        if (sig.end({0, 1, 2, 0x1c})) {
            if (name == "IsEntered") return bind(Op::IsEntered, 0, integer, {obj});
            if (name == "TryEnter") return bind(Op::TryEnter, 0, integer, {obj});
            if (name == "Wait") return bind(Op::Wait, 0, integer, {obj});
        }
        if (sig.end({0, 2, 1, 0x1c, 0x10, 2})) {
            if (name == "Enter") return bind(Op::Enter, 0, {}, {obj, taken});
            if (name == "TryEnter") return bind(Op::TryEnter, 0, {}, {obj, taken});
        }
        if (name != "TryEnter" && name != "Wait") return false;
        const bool wait = name == "Wait";
        auto timed = sig;
        const bool pair = timed.take({0, 2, 2, 0x1c});
        if (!pair && !(wait ? timed.take({0, 3, 2, 0x1c}) : timed.take({0, 3, 1, 0x1c}))) return false;
        const bool ms = timed.take({8});
        if (!ms && !(timed.take({0x11}) && timed.runtime("TimeSpan"))) return false;
        const auto interval = ms ? integer : time;
        if (pair && timed.end()) return bind(wait ? Op::Wait : Op::TryEnter, 0, integer, {obj, interval});
        if (!pair && wait && timed.end({2})) return bind(Op::Wait, 0, integer, {obj, interval, integer});
        if (!pair && !wait && timed.end({0x10, 2})) return bind(Op::TryEnter, 0, {}, {obj, interval, taken});
        return false;
    }
    if (!generic && sig.end({0, 0, 1})) {
        if ((locked || thread) && name == "MemoryBarrier") return bind(Op::Fence, 0, {}, {});
        if (access && name == "ReadBarrier") return bind(Op::ReadFence, 0, {}, {});
        if (access && name == "WriteBarrier") return bind(Op::WriteFence, 0, {}, {});
        return false;
    }
    constexpr uint8_t tags[]{2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0x18, 0x19};
    for (const uint8_t tag : tags) {
        if (generic && substitution != tag) continue;
        const bool native = tag == 0x18 || tag == 0x19;
        const bool wide = tag == 10 || tag == 11 || (native && sizeof(void*) == 8);
        const auto kind = wide ? Kind::I64 : tag == 12 ? Kind::F32 : tag == 13 ? Kind::F64 : Kind::I32;
        const Type value{kind};
        const Type address = kind == Kind::I32 ? Type{Kind::ByRef, tag == 8 || native ? 0u : tag}
                          : Type{Kind::NativeAddress, wide ? 0u : tag};
        if (generic) return exchange(tag, value, address);
        if (sig.end({0, 1, tag, 0x10, tag})) {
            if ((access && name == "Read") || (thread && tag != 2 && name == "VolatileRead"))
                return bind(Op::Load, tag, value, {address});
            if (!locked || tag < 8 || tag > 11) return false;
            if (name == "Read" && wide) return bind(Op::Read, tag, value, {address});
            if (name == "Increment") return bind(Op::Increment, tag, value, {address});
            if (name == "Decrement") return bind(Op::Decrement, tag, value, {address});
        }
        if (((access && name == "Write") || (thread && tag != 2 && name == "VolatileWrite")) &&
            sig.end({0, 2, 1, 0x10, tag, tag})) return bind(Op::Store, tag, {}, {address, value});
        if (!locked || tag == 2) continue;
        if (name == "CompareExchange" && sig.end({0, 3, tag, 0x10, tag, tag, tag}))
            return bind(Op::CompareExchange, tag, value, {address, value, value});
        if (!sig.end({0, 2, tag, 0x10, tag, tag})) continue;
        if (name == "Exchange") return bind(Op::Exchange, tag, value, {address, value});
        if (tag < 8 || tag > 11) return false;
        if (name == "Add") return bind(Op::Add, tag, value, {address, value});
        if (name == "And") return bind(Op::And, tag, value, {address, value});
        if (name == "Or") return bind(Op::Or, tag, value, {address, value});
    }
    return false;
}

}  // namespace novaclr::vm::typed

#endif
