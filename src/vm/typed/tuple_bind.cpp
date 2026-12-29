#include "vm/typed/tuple_bind.h"

#include "vm/typed/bind_extension.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {
namespace {

constexpr Type integer{Kind::I32};
constexpr std::string_view names[][9] = {
    {{}, "Tuple`1", "Tuple`2", "Tuple`3", "Tuple`4", "Tuple`5", "Tuple`6", "Tuple`7", "Tuple`8"},
    {{}, "ValueTuple`1", "ValueTuple`2", "ValueTuple`3", "ValueTuple`4",
     "ValueTuple`5", "ValueTuple`6", "ValueTuple`7", "ValueTuple`8"}
};

bool variables(Shape& shape, uint8_t tag, uint8_t count) {
    for (uint8_t i = 0; i < count; ++i) {
        if (!shape.take({tag, i})) return false;
    }
    return true;
}

bool object_method(uint32_t token, Type owner, std::string_view name, Shape sig, Call& result) {
    using Op = TupleObjectOp;
    const auto bind = [&](Op op, Type type, std::initializer_list<Type> args) {
        result = {{type, args, true}, owner, token, Builtin::TupleObject, static_cast<uint32_t>(op)};
        return true;
    };
    if (owner.kind == Kind::ITuple) {
        if (name == "get_Length" && sig.end({0x20, 0, 8})) return bind(Op::Length, integer, {});
        if (name == "get_Item" && sig.end({0x20, 1, 0x1c, 8})) return bind(Op::Item, {Kind::Object}, {integer});
        return false;
    }
    if (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})) return bind(Op::Equals, integer, {{Kind::Object}});
    if (name == "GetHashCode" && sig.end({0x20, 0, 8})) return bind(Op::HashCode, integer, {});
    if (name == "ToString" && sig.end({0x20, 0, 0x0e})) return bind(Op::ToString, {Kind::String}, {});
    return false;
}

bool generic_method(const BindingRequest& request, Call& result) {
    // The dispatcher has checked the actual MethodSpec arguments are I4.
    // The MemberRef must still declare matching !!i in both the return
    // type and the parameter list, before stack normalization.
    if (!request.method_arity || request.method_arity > tuple_limit) return false;
    const auto n = static_cast<uint8_t>(request.method_arity);
    auto signature = request.shape;
    if (request.name == "Deconstruct" && request.runtime_owner("TupleExtensions")) {
        const auto count = static_cast<uint8_t>(n + 1);
        if (!signature.take({0x10, n, count, 1}) || !generic_tuple_signature(signature, n)) return false;
        for (uint8_t i = 0; i < n; ++i) {
            if (!signature.take({0x10, 0x1e, i})) return false;  // BYREF MVAR i
        }
        if (!signature.end()) return false;
        result = {{{}, std::vector<Type>(count, Type{Kind::ByRef}), false}, {},
                  request.token, Builtin::TupleDeconstruct, n};
        result.signature.parameters.front() = {Kind::Tuple, n};
        return true;
    }
    if (n > 8 || request.name != "Create" || !request.runtime_owner("Tuple") ||
        !signature.take({0x10, n, n}) || !generic_tuple_signature(signature, n) ||
        !variables(signature, 0x1e, n) || !signature.end()) {
        return false;
    }
    result = {{{Kind::Tuple, n}, std::vector<Type>(n, integer), false}, {},
              request.token, Builtin::TupleCreate, n};
    return true;
}

// At most three levels. Infer the family-specific arity from the runtime
// TypeRef and check the physical argument count before reading its fields.
uint8_t closed_shape(Shape shape, bool value, uint8_t consumed) {
    const uint8_t tag = value ? 0x11 : 0x12;
    if (consumed >= tuple_limit || !shape.take({0x15, tag})) return 0;
    for (uint8_t n = 1; n <= 8; ++n) {
        auto current = shape;
        if (!current.runtime(names[value][n])) continue;
        if (!current.take({n})) return 0;
        for (uint8_t i = 0; i < n && i < 7; ++i) {
            if (!current.take({8})) return 0;
        }
        if (n == 8) return closed_shape(current, value, static_cast<uint8_t>(consumed + 7));
        return current.end() ? static_cast<uint8_t>(consumed + n) : 0;
    }
    return 0;
}

}  // namespace

uint8_t closed_tuple_arity(const Module& module, uint32_t parent, bool value) {
    const auto& tables = module.tables;
    const auto rid = parent >> 3;
    if ((parent & 7u) != 4 || !rid || rid > tables.count(27)) return 0;
    return closed_shape(Shape(module, tables.blob(tables.get(27, rid, 0))), value, 0);
}

bool generic_tuple_signature(Shape& signature, uint8_t n, bool value) {
    if (!n || n > tuple_limit) return false;
    const uint8_t tag = value ? 0x11 : 0x12;
    for (uint8_t i = 0; i < n; ++i) {
        if (i % 7 == 0) {
            const auto arity = physical_arity(static_cast<uint8_t>(n - i));
            if (!signature.take({0x15, tag}) || !signature.runtime(names[value][arity]) ||
                !signature.take({arity})) return false;
        }
        if (!signature.take({0x1e, i})) return false;
    }
    return true;
}

bool bind_constrained_tuple(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& tables = module.tables;
    const auto rid = token & 0xffffffu;
    if (token >> 24 != 10 || !rid || rid > tables.count(10)) return false;
    const auto parent = tables.get(10, rid, 0);
    if ((parent & 7) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    const auto type = constraint & 0xffffffu;
    uint32_t n = 0;
    if (constraint >> 24 == 27) {
        n = closed_tuple_arity(module, (type << 3) | 4, true);
        if (!n) return false;
    } else if (constraint >> 24 != 1 || !type || type > tables.count(1) ||
               !runtime_type(module, type, "ValueTuple")) {
        return false;
    }
    return object_method(token, {Kind::ValueTuple, n}, tables.string(tables.get(10, rid, 1)),
                         Shape(module, tables.blob(tables.get(10, rid, 2))), result);
}

bool bind_tuple(const BindingRequest& request, Call& result) {
    if (request.instantiated) return generic_method(request, result);
    if (request.runtime_owner("ITuple", "System.Runtime.CompilerServices")) {
        return object_method(request.token, {Kind::ITuple}, request.name, request.shape, result);
    }
    if (request.name == "Equals" || request.name == "GetHashCode" || request.name == "ToString") {
        Type owner;
        if (request.runtime_owner("ValueType")) {
            owner = {Kind::Object};
        } else if (request.runtime_owner("ValueTuple")) {
            owner = {Kind::ValueTuple};
        } else if (const auto n = closed_tuple_arity(request.module, request.parent, true)) {
            owner = {Kind::ValueTuple, n};
        } else {
            const auto length = closed_tuple_arity(request.module, request.parent, false);
            if (!length) return false;
            owner = {Kind::Tuple, length};
        }
        return object_method(request.token, owner, request.name, request.shape, result);
    }
    constexpr std::string_view getter = "get_Item";
    const bool ctor = request.name == ".ctor";
    const bool get_rest = request.name == "get_Rest";
    if (!ctor && !get_rest && (request.name.size() != getter.size() + 1 ||
                               request.name.substr(0, getter.size()) != getter ||
                               request.name.back() < '1' || request.name.back() > '7')) {
        return false;
    }
    const auto n = closed_tuple_arity(request.module, request.parent, false);
    if (!n) return false;
    const Type receiver{Kind::Tuple, n};
    auto signature = request.shape;
    const auto fields = physical_arity(n);
    const Type rest_type{Kind::Tuple, n > 7 ? n - 7u : 0u};
    if (ctor) {
        if (!signature.take({0x20, fields, 1}) || !variables(signature, 0x13, fields) || !signature.end()) {
            return false;
        }
        result = {{{}, std::vector<Type>(fields, integer), true}, receiver,
                  request.token, Builtin::TupleCtor, n};
        if (n >= 8) result.signature.parameters.back() = rest_type;
        return true;
    }
    const auto index = static_cast<uint8_t>(get_rest ? 7 : request.name.back() - '1');
    if (index >= n || !signature.end({0x20, 0, 0x13, index})) {
        return false;
    }
    result = {{get_rest ? rest_type : integer, {}, true}, receiver, request.token, Builtin::TupleItem, index};
    return true;
}

}  // namespace novaclr::vm::typed
