#ifndef NOVACLR_VM_TYPED_LINKED_DELEGATE_ITERATION_H
#define NOVACLR_VM_TYPED_LINKED_DELEGATE_ITERATION_H

#include "vm/typed/delegate_bind.h"

#include <array>

namespace novaclr::vm::typed {

// A closed InvocationListEnumerator<TDelegate> retains the source module's
// delegate identity. The open System.Delegate projection has no such token.
struct LinkedDelegateIteration {
    enum Part { Factory, Construct, Copy, Current, Move, GetAt, Equal, Count };
    std::array<Function, Count> bodies;
    Part entry = Factory;
    uint32_t member = 0;
    uint32_t delegate_type = 0;
    uint32_t current = 0, source = 0, index = 0, list = 0, length = 0;
    const Method* as = nullptr;
    size_t bytes = 0;

    static uint32_t argument(const Call& call) {
        if (call.builtin == Builtin::DelegateEnumerate) return call.signature.result.token;
        return call.builtin == Builtin::DelegateEnumerator ? call.owner.token : 0;
    }

    const Function& root() const { return bodies.at(entry); }

    bool matches(const Call& call) const {
        if (!member || member != call.method || call.specialization || !delegate_type ||
            delegate_type != argument(call)) return false;
        const auto& expected = root().signature;
        if (call.signature.instance != expected.instance || call.signature.result != expected.result ||
            call.signature.parameters != expected.parameters) return false;
        if (entry == Factory) return call.builtin == Builtin::DelegateEnumerate && call.owner == Type{} && !call.id;
        if (call.builtin != Builtin::DelegateEnumerator ||
            call.owner != Type{Kind::DelegateEnumerator, delegate_type}) return false;
        switch (static_cast<DelegateIteratorOp>(call.id)) {
        case DelegateIteratorOp::Copy: return entry == Copy;
        case DelegateIteratorOp::Current: return entry == Current;
        case DelegateIteratorOp::MoveNext: return entry == Move;
        }
        return false;
    }
};

}  // namespace novaclr::vm::typed
#endif
