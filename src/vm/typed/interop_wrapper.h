#ifndef NOVACLR_VM_TYPED_INTEROP_WRAPPER_H
#define NOVACLR_VM_TYPED_INTEROP_WRAPPER_H

#include "vm/typed/bind_extension.h"

#include <iterator>

namespace novaclr::vm::typed::wrapper {

inline constexpr auto space = "System.Runtime.InteropServices";
inline constexpr auto identity = "System.Runtime.InteropServices, Version=10.0.0.0, Culture=neutral, "
                                 "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
enum Tag : uint32_t { BStr, Currency, Error, Unknown, Variant, Signal, Collector };
inline constexpr std::string_view names[]{
    "BStrWrapper", "CurrencyWrapper", "ErrorWrapper", "UnknownWrapper", "VariantWrapper",
    "PosixSignalContext", "HandleCollector"
};

enum Operation : uint32_t {
    NewValue, NewObject, NewException, NewCollector,
    Get, Cancel, SetCancel, Add, Remove, Count, Initial, Maximum, Name,
};

inline bool constructor(const Call& call) {
    return call.builtin == Builtin::InteropWrapper && call.id <= NewCollector;
}

inline Type type(const Module& module, uint32_t row) {
    for (uint32_t i = 0; i < std::size(names); ++i) {
        if (assembly_type_ref(module, row, names[i], space, identity)) return {Kind::InteropWrapper, i};
    }
    return {};
}

inline bool bind(const BindingRequest& req, Call& call) {
    if ((req.parent & 7) != 1 || req.instantiated || req.int_comparer ||
        req.forwarding_exception || req.method_arity) return false;
    const auto owner = type(req.module, req.parent >> 3);
    if (owner.kind != Kind::InteropWrapper) return false;
    const auto name = req.name;
    auto shape = req.shape;
    const Type text{Kind::String}, integer{Kind::I32}, money{Kind::Decimal}, object{Kind::Object};
    const auto bind_call = [&](Operation op, Type result, std::initializer_list<Type> parameters = {}) {
        call = {{result, parameters, true}, owner, req.token, Builtin::InteropWrapper, op};
        return true;
    };
    const auto signal = [&] {
        uint32_t token;
        return shape.type_ref(token) && shape.end() &&
            assembly_type_ref(req.module, token & 0xffffff, "PosixSignal", space, identity);
    };
    if (owner.token == Collector) {
        if (name == ".ctor") {
            if (shape.end({0x20, 2, 1, 14, 8})) return bind_call(NewCollector, {}, {text, integer});
            if (shape.end({0x20, 3, 1, 14, 8, 8})) return bind_call(NewCollector, {}, {text, integer, integer});
        }
        if (name == "get_Name" && shape.end({0x20, 0, 14})) return bind_call(Name, text);
        if (name == "get_Count" && shape.end({0x20, 0, 8})) return bind_call(Count, integer);
        if (name == "get_InitialThreshold" && shape.end({0x20, 0, 8})) return bind_call(Initial, integer);
        if (name == "get_MaximumThreshold" && shape.end({0x20, 0, 8})) return bind_call(Maximum, integer);
        if (name == "Add" && shape.end({0x20, 0, 1})) return bind_call(Add, {});
        if (name == "Remove" && shape.end({0x20, 0, 1})) return bind_call(Remove, {});
        return false;
    }
    if (owner.token == Signal) {
        if (name == ".ctor" && shape.take({0x20, 1, 1, 0x11}) && signal()) return bind_call(NewValue, {}, {integer});
        if (name == "get_Signal" && shape.take({0x20, 0, 0x11}) && signal()) return bind_call(Get, integer);
        if (name == "get_Cancel" && shape.end({0x20, 0, 2})) return bind_call(Cancel, integer);
        if (name == "set_Cancel" && shape.end({0x20, 1, 1, 2})) return bind_call(SetCancel, {}, {integer});
        return false;
    }
    if (name == ".ctor") {
        if (shape.end({0x20, 1, 1, 0x1c})) return bind_call(NewObject, {}, {object});
        if (owner.token == BStr && shape.end({0x20, 1, 1, 14})) return bind_call(NewValue, {}, {text});
        if (owner.token == Currency && shape.take({0x20, 1, 1, 0x11}) && shape.runtime("Decimal") && shape.end())
            return bind_call(NewValue, {}, {money});
        if (owner.token == Error) {
            if (shape.end({0x20, 1, 1, 8})) return bind_call(NewValue, {}, {integer});
            uint32_t exception;
            if (shape.take({0x20, 1, 1, 0x12}) && shape.runtime("Exception", "System", &exception) && shape.end())
                return bind_call(NewException, {}, {{Kind::Exception, exception}});
        }
        return false;
    }
    if (owner.token == Error && name == "get_ErrorCode" && shape.end({0x20, 0, 8})) return bind_call(Get, integer);
    if (name != "get_WrappedObject") return false;
    if (owner.token == BStr && shape.end({0x20, 0, 14})) return bind_call(Get, text);
    if (owner.token == Currency && shape.take({0x20, 0, 0x11}) && shape.runtime("Decimal") && shape.end())
        return bind_call(Get, money);
    if ((owner.token == Unknown || owner.token == Variant) && shape.end({0x20, 0, 0x1c}))
        return bind_call(Get, object);
    return false;
}

}  // namespace novaclr::vm::typed::wrapper
#endif
