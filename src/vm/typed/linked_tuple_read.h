#ifndef NOVACLR_VM_TYPED_LINKED_TUPLE_READ_H
#define NOVACLR_VM_TYPED_LINKED_TUPLE_READ_H

#include "vm/typed/plan.h"
#include "vm/typed/value_tuple.h"

#include <memory>

namespace novaclr::vm::typed {

// Closed reference tuples share an existing immutable handle store. A Rest
// getter returns a handle to its physical child, never a flattened index.
struct LinkedTupleRead {
    struct Getter {
        Function body;
        uint32_t length = 0;
        uint32_t field = 0;
    };
    std::vector<Getter> getters;
    Function unpack;
    std::vector<size_t> targets;  // getter index for each decoded callvirt
    uint32_t member = 0;  // original MemberRef, before MethodSpec instantiation
    size_t bytes = 0;

    // Flat Tuple and ValueTuple share the same verified construction chain.
    // Keep the extension optional so Create can be the root or a nested edge.
    struct Factory {
        Function extension, create, ctor, object_ctor;
        std::vector<size_t> fields;  // physical slots in stfld order
        Builtin builtin = Builtin::None;
        uint32_t id = 0;
    };
    std::unique_ptr<Factory> factory;

    static bool construction(const Call& call) {
        if (!call.signature.result.token || call.signature.result.token > 7) return false;
        if (call.builtin == Builtin::TupleCreate) return true;
        if (call.builtin != Builtin::ValueTuple) return false;
        const auto op = static_cast<ValueTupleOp>(call.id);
        return op == ValueTupleOp::Create || op == ValueTupleOp::ToValueTuple || op == ValueTupleOp::ToTuple;
    }

    static bool candidate(const Call& call) {
        return call.builtin == Builtin::TupleItem || call.builtin == Builtin::TupleDeconstruct ||
               construction(call);
    }

    const Function& entry() const {
        if (factory) return factory->extension.method ? factory->extension : factory->create;
        return unpack.method ? unpack : getters.front().body;
    }

    bool matches(const Call& call) const {
        const auto& expected = entry().signature;
        if (!member || call.method != member || call.signature.instance != expected.instance ||
            call.signature.result != expected.result ||
            call.signature.parameters != expected.parameters || call.specialization) return false;
        if (factory) return call.builtin == factory->builtin && call.id == factory->id && call.owner == Type{};
        if (unpack.method)
            return call.builtin == Builtin::TupleDeconstruct && call.owner == Type{} &&
                   call.id == unpack.method_arguments.size();
        return call.builtin == Builtin::TupleItem && call.owner == Type{Kind::Tuple, getters.front().length} &&
               call.id == getters.front().field;
    }
};

}  // namespace novaclr::vm::typed
#endif
