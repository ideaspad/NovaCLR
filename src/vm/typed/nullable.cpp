#include "vm/typed/nullable.h"

#include "vm/typed/bind_extension.h"
#include "vm/typed/enum_bind.h"
#include "vm/typed/numeric_query.h"

namespace novaclr::vm::typed {
namespace {

constexpr Type integer{Kind::I32};
constexpr Type optional{Kind::NullableInt};
constexpr Type runtime{Kind::RuntimeType};

bool closed(const Module& module, uint32_t rid) {
    const auto& tables = module.tables;
    if (!rid || rid > tables.count(27)) return false;
    Shape type(module, tables.blob(tables.get(27, rid, 0)));
    return type.take({0x15, 0x11}) && type.runtime("Nullable`1") && type.end({1, 8});
}

bool generic(Shape& shape, uint8_t variable) {
    return shape.take({0x15, 0x11}) && shape.runtime("Nullable`1") && shape.take({1, variable, 0});
}

Call method(uint32_t token, NullableOp op, Type result, std::initializer_list<Type> args,
            bool instance = false) {
    return {{result, args, instance}, instance ? optional : Type{}, token,
            Builtin::Nullable, static_cast<uint32_t>(op)};
}

bool override_method(uint32_t token, std::string_view name, Shape sig, Call& result) {
    if (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})) {
        result = method(token, NullableOp::Equals, integer, {{Kind::Object}}, true);
    } else if (name == "GetHashCode" && sig.end({0x20, 0, 8})) {
        result = method(token, NullableOp::HashCode, integer, {}, true);
    } else if (name == "ToString" && sig.end({0x20, 0, 0x0e})) {
        result = method(token, NullableOp::ToString, {Kind::String}, {}, true);
    } else {
        return false;
    }
    return true;
}

bool utility(const BindingRequest& request, Call& result) {
    const auto name = request.name;
    auto sig = request.shape;
    if (!request.instantiated) {
        if (request.method_arity || name != "GetUnderlyingType" || !sig.take({0, 1, 0x12}) ||
            !sig.runtime("Type") || !sig.take({0x12}) || !sig.runtime("Type") || !sig.end()) return false;
        result = method(request.token, NullableOp::UnderlyingType, runtime, {runtime});
        return true;
    }
    if (request.method_arity != 1) return false;
    if (name == "GetValueRefOrDefaultRef") {
        // A missing modreq(InAttribute) would turn a readonly alias into
        // an unrestricted address of the backing value.
        if (!sig.take({0x10, 1, 1, 0x1f}) ||
            !sig.runtime("InAttribute", "System.Runtime.InteropServices") ||
            !sig.take({0x10, 0x1e, 0, 0x10}) || !generic(sig, 0x1e) || !sig.end()) return false;
        result = method(request.token, NullableOp::ValueRef, {Kind::ByRef}, {{Kind::NullableAddress}});
        return true;
    }
    const bool equals = name == "Equals";
    const uint8_t ret = equals ? 2 : 8;
    if ((!equals && name != "Compare") || !sig.take({0x10, 1, 2, ret}) ||
        !generic(sig, 0x1e) || !generic(sig, 0x1e) || !sig.end()) return false;
    result = method(request.token, equals ? NullableOp::StaticEquals : NullableOp::Compare,
                    integer, {optional, optional});
    return true;
}

}  // namespace

bool bind_nullable(const BindingRequest& request, Call& result) {
    if (request.runtime_owner("Nullable")) return utility(request, result);
    if (!request.instantiated && !request.method_arity && (request.parent & 7u) == 4 &&
        request.name == ".ctor" && request.shape.end({0x20, 1, 1, 0x13, 0})) {
        const auto& tables = request.module.tables;
        const auto row = request.parent >> 3;
        if (row && row <= tables.count(27)) {
            Shape type(request.module, tables.blob(tables.get(27, row, 0)));
            if (type.take({0x15, 0x11}) && type.runtime("Nullable`1") && type.end({1, 2})) {
                result = method(request.token, NullableOp::Ctor, {}, {integer}, true);
                result.owner = {Kind::NullableBool};
                return true;
            }
        }
    }
    if (request.instantiated || request.method_arity || (request.parent & 7) != 4) return false;
    const auto rid = request.parent >> 3;
    const auto& tables = request.module.tables;
    if (!rid || rid > tables.count(27)) return false;
    Shape owner(request.module, tables.blob(tables.get(27, rid, 0)));
    if (!owner.take({0x15, 0x11}) || !owner.runtime("Nullable`1") || !owner.take({1})) return false;
    // Closed enum receivers require a verified CoreLib method. Keep them
    // out of the primitive service and unrelated constructed receivers.
    auto argument = owner;
    uint32_t enum_token = 0;
    if (argument.take({0x11}) && argument.type_def(enum_token) && argument.end() &&
        enum_storage_tag(request.module, enum_token))
        fail(request.token, 0, 5, "nullable enum receiver requires linked method");
    const auto tag = numeric_query::read_nullable_scalar(owner);
    if (!tag || !owner.end()) return false;
    // The CLI stack normalizes signedness, the closed owner and box do not.
    const auto scalar = numeric_query::nullable_i4(tag) ? integer :
                        tag == 0x0b ? Type{Kind::I64} : numeric_query::scalar_type(tag);
    const auto value = numeric_query::value_type(numeric_query::optional | tag);
    const auto member = [&](NullableOp op, Type output, std::initializer_list<Type> parameters) {
        auto call = method(request.token, op, output, parameters, true);
        call.owner = value;
        return call;
    };
    const auto name = request.name;
    const auto token = request.token;
    auto sig = request.shape;
    if (name == ".ctor" && sig.end({0x20, 1, 1, 0x13, 0})) {
        result = member(NullableOp::Ctor, {}, {scalar});
    } else if (name == "get_HasValue" && sig.end({0x20, 0, 2})) {
        result = member(NullableOp::HasValue, integer, {});
    } else if (name == "get_Value" && sig.end({0x20, 0, 0x13, 0})) {
        result = member(NullableOp::Value, scalar, {});
    } else if (name == "GetValueOrDefault" && sig.end({0x20, 0, 0x13, 0})) {
        result = member(NullableOp::Default, scalar, {});
    } else if (name == "GetValueOrDefault" && sig.end({0x20, 1, 0x13, 0, 0x13, 0})) {
        result = member(NullableOp::DefaultFallback, scalar, {scalar});
    } else if (value != optional) {
        return false;
    } else if (name == "op_Implicit" && sig.take({0, 1}) && generic(sig, 0x13) && sig.end({0x13, 0})) {
        result = method(token, NullableOp::Implicit, optional, {integer});
    } else if (name == "op_Explicit" && sig.take({0, 1, 0x13, 0}) && generic(sig, 0x13) && sig.end()) {
        result = method(token, NullableOp::Explicit, integer, {optional});
    } else {
        return override_method(token, name, request.shape, result);
    }
    return true;
}

bool bind_constrained_nullable(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& tables = module.tables;
    const auto rid = token & 0x00ffffffu;
    if ((token >> 24) != 10 || !rid || rid > tables.count(10) ||
        (constraint >> 24) != 27 || !closed(module, constraint & 0x00ffffffu)) return false;
    const auto parent = tables.get(10, rid, 0);
    if ((parent & 7) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    return override_method(token, tables.string(tables.get(10, rid, 1)),
                           Shape(module, tables.blob(tables.get(10, rid, 2))), result);
}

}  // namespace novaclr::vm::typed
