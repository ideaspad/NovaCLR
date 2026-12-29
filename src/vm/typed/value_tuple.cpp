#include "vm/typed/value_tuple.h"
#include "vm/typed/linked_linq_setops.h"

#include "vm/typed/bind_extension.h"
#include "vm/typed/isa_shape.h"
#include "vm/typed/mixed_tuple.h"
#include "vm/typed/tuple_bind.h"

#include <string_view>
#include <vector>

namespace novaclr::vm::typed {
namespace {

constexpr Type integer{Kind::I32};
constexpr std::string_view names[] = {
    "ValueTuple", "ValueTuple`1", "ValueTuple`2", "ValueTuple`3", "ValueTuple`4",
    "ValueTuple`5", "ValueTuple`6", "ValueTuple`7", "ValueTuple`8"
};

constexpr uint32_t id(ValueTupleOp op) { return static_cast<uint32_t>(op); }

bool variables(Shape& signature, uint8_t tag, uint8_t n) {
    for (uint8_t i = 0; i < n; ++i) {
        if (!signature.take({tag, i})) return false;
    }
    return true;
}

// Method variables on Create/ToValueTuple describe logical elements. Type
// variables on instance methods describe physical fields, including TRest.
bool value_signature(Shape& shape, uint8_t n, bool method) {
    if (!n) return shape.take({0x11}) && shape.runtime(names[0]);
    if (method) return generic_tuple_signature(shape, n, true);
    const auto fields = physical_arity(n);
    return shape.take({0x15, 0x11}) && shape.runtime(names[fields]) &&
           shape.take({fields}) && variables(shape, 0x13, fields);
}

uint8_t mixed_owner(const Module& module, uint32_t parent) {
    const auto rid = parent >> 3;
    if ((parent & 7) != 4 || !rid || rid > module.tables.count(27)) return 0;
    Shape shape(module, module.tables.blob(module.tables.get(27, rid, 0)));
    const auto tag = mixed_tuple(shape);
    return shape.end() ? tag : 0;
}

Type linq_pair_owner(const Module& module, uint32_t parent) {
    const auto rid = parent >> 3;
    if ((parent & 7) != 4 || !rid || rid > module.tables.count(27)) return {};
    Shape shape(module, module.tables.blob(module.tables.get(27, rid, 0)));
    const auto pair = linq_setops::match_pair_shape(shape, false);
    return (pair != linq_setops::Elem::Int && shape.end()) ? linq_setops::elem_value_type(pair) : Type{};
}

bool factory(const BindingRequest& request, Call& result) {
    if (request.method_arity > tuple_limit || request.instantiated != (request.method_arity != 0)) return false;
    const auto n = static_cast<uint8_t>(request.method_arity);
    auto sig = request.shape;
    const Type value{Kind::ValueTuple, n};
    if (request.name == "Create" && request.runtime_owner(names[0])) {
        if (n > 8 || !(n ? sig.take({0x10, n, n}) : sig.take({0, 0})) || !value_signature(sig, n, true) ||
            !variables(sig, 0x1e, n) || !sig.end()) return false;
        result = {{value, std::vector<Type>(n, integer), false}, {},
                  request.token, Builtin::ValueTuple, id(ValueTupleOp::Create)};
        return true;
    }
    if (!n || !request.runtime_owner("TupleExtensions") || !sig.take({0x10, n, 1})) return false;
    const Type tuple{Kind::Tuple, n};
    if (request.name == "ToTuple" && generic_tuple_signature(sig, n) &&
        value_signature(sig, n, true) && sig.end()) {
        result = {{tuple, {value}, false}, {}, request.token, Builtin::ValueTuple, id(ValueTupleOp::ToTuple)};
        return true;
    }
    if (request.name == "ToValueTuple" && value_signature(sig, n, true) &&
        generic_tuple_signature(sig, n) && sig.end()) {
        result = {{value, {tuple}, false}, {}, request.token, Builtin::ValueTuple, id(ValueTupleOp::ToValueTuple)};
        return true;
    }
    return false;
}

}  // namespace

bool bind_value_tuple(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.name == "Create") return factory(request, result);
    const bool ctor = request.name == ".ctor";
    const bool equals = request.name == "Equals";
    if (!ctor && !equals && request.name != "CompareTo") return false;
    if (ctor) {
        if (const auto tag = mixed_owner(request.module, request.parent)) {
            if (!request.shape.end({0x20, 2, 1, 0x13, 0, 0x13, 1})) return false;
            result = {{{}, {mixed_field(tag, 0), mixed_field(tag, 1)}, true}, {Kind::ValueTuple, tag},
                      request.token, Builtin::ValueTuple, id(ValueTupleOp::Ctor)};
            return true;
        }
        if (const auto pair = linq_pair_owner(request.module, request.parent); pair.kind == Kind::ValueTuple) {
            if (!request.shape.end({0x20, 2, 1, 0x13, 0, 0x13, 1})) return false;
            result = {{{}, {linq_setops::tuple_field(pair, 0), linq_setops::tuple_field(pair, 1)}, true}, pair,
                      request.token, Builtin::ValueTuple, id(ValueTupleOp::Ctor)};
            return true;
        }
    }
    const auto n = closed_tuple_arity(request.module, request.parent, true);
    if (!n && !request.runtime_owner(names[0])) return false;
    const Type owner{Kind::ValueTuple, n};
    auto sig = request.shape;
    if (ctor) {
        const auto fields = physical_arity(n);
        if (!n || !sig.take({0x20, fields, 1}) || !variables(sig, 0x13, fields) || !sig.end()) return false;
        result = {{{}, std::vector<Type>(fields, integer), true}, owner,
                  request.token, Builtin::ValueTuple, id(ValueTupleOp::Ctor)};
        if (n >= 8) result.signature.parameters.back() = {Kind::ValueTuple, n - 7u};
        return true;
    }
    const uint8_t ret = equals ? 2 : 8;
    if (!sig.take({0x20, 1, ret}) || !value_signature(sig, n, false) || !sig.end()) return false;
    result = {{integer, {owner}, true}, owner, request.token, Builtin::ValueTuple,
              id(equals ? ValueTupleOp::Equals : ValueTupleOp::CompareTo)};
    return true;
}

bool bind_value_tuple_field(const Module& module, uint32_t token, Call& result) {
    const auto rid = token & 0x00ffffffu;
    const auto& tables = module.tables;
    if ((token >> 24) != 10 || !rid || rid > tables.count(10)) return false;
    const auto name = tables.string(tables.get(10, rid, 1));
    const bool rest = name == "Rest";
    if (!rest && (name.size() != 5 || name.substr(0, 4) != "Item" ||
                  name[4] < '1' || name[4] > '7')) return false;
    const auto index = static_cast<uint8_t>(rest ? 7 : name[4] - '1');
    Shape sig(module, tables.blob(tables.get(10, rid, 2)));
    if (!sig.end({6, 0x13, index})) return false;
    const auto parent = tables.get(10, rid, 0);
    if (index < 2 && (parent & 7) == 4) {
        if (const auto tag = mixed_owner(module, parent)) {
            result = {{mixed_field(tag, index), {}, true}, {Kind::ValueTuple, tag},
                      token, Builtin::ValueTupleField, index};
            return true;
        }
        if (const auto pair = linq_pair_owner(module, parent); pair.kind == Kind::ValueTuple) {
            result = {{linq_setops::tuple_field(pair, index), {}, true}, pair,
                      token, Builtin::ValueTupleField, index};
            return true;
        }
        const auto owner = isa_operand_type(module, 0x1b000000u | (parent >> 3));
        constexpr auto count = isa_detail::vector_count;
        if (owner.kind == Kind::IsaValue && owner.token > count && owner.token <= count * 2) {
            result = {{{Kind::IsaValue, owner.token - count}, {}, true}, owner,
                      token, Builtin::ValueTupleField, index};
            return true;
        }
    }
    const auto n = closed_tuple_arity(module, parent, true);
    if (index >= n) return false;
    result = {{rest ? Type{Kind::ValueTuple, n - 7u} : integer, {}, true}, {Kind::ValueTuple, n},
              token, Builtin::ValueTupleField, index};
    return true;
}

}  // namespace novaclr::vm::typed
