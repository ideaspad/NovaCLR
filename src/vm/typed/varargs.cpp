#include "vm/typed/varargs.h"

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

bool bind_varargs(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || !request.runtime_owner("ArgIterator")) {
        return false;
    }
    using Op = VarArgOp;
    constexpr Type integer{Kind::I32}, handle{Kind::ArgumentHandle};
    constexpr Type native{sizeof(void*) == 8 ? Kind::I64 : Kind::I32};
    const auto bind = [&](Op op, Type output, std::initializer_list<Type> inputs) {
        result = {{output, inputs, true}, {Kind::ArgIterator}, request.token, Builtin::VarArgs,
                  static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    auto shape = request.shape;
    if (name == ".ctor") {
        auto one = shape;
        if (one.take({0x20, 1, 1, 0x11}) && one.runtime("RuntimeArgumentHandle") && one.end()) {
            return bind(Op::Constructor, {}, {handle});
        }
        return shape.take({0x20, 2, 1, 0x11}) && shape.runtime("RuntimeArgumentHandle") &&
               shape.end({0x0f, 1}) && bind(Op::PointerConstructor, {}, {handle, native});
    }
    if (name == "End" && shape.end({0x20, 0, 1})) return bind(Op::End, {}, {});
    if (name == "Equals" && shape.end({0x20, 1, 2, 0x1c})) {
        return bind(Op::Equals, integer, {{Kind::Object}});
    }
    if (name == "GetHashCode" && shape.end({0x20, 0, 8})) return bind(Op::Hash, integer, {});
    if (name == "GetRemainingCount" && shape.end({0x20, 0, 8})) return bind(Op::Remaining, integer, {});
    if (name == "GetNextArg") {
        if (shape.end({0x20, 0, 0x16})) return bind(Op::Next, {Kind::TypedRef}, {});
        return shape.take({0x20, 1, 0x16, 0x11}) && shape.runtime("RuntimeTypeHandle") && shape.end() &&
               bind(Op::NextWithType, {Kind::TypedRef}, {{Kind::TypeHandle}});
    }
    return name == "GetNextArgType" && shape.take({0x20, 0, 0x11}) &&
           shape.runtime("RuntimeTypeHandle") && shape.end() && bind(Op::NextType, {Kind::TypeHandle}, {});
}

}  // namespace novaclr::vm::typed
