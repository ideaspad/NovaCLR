#include "vm/typed/reference_span.h"

#include "vm/typed/bind_extension.h"
#include "vm/typed/span_bind.h"

namespace novaclr::vm::typed {
namespace {

bool span_variable(Shape& shape, bool readonly, uint8_t variable = 0x13) {
    return shape.take({0x15, 0x11}) && shape.runtime(readonly ? "ReadOnlySpan`1" : "Span`1") &&
           shape.take({1, variable, 0});
}

bool bind_reference_span_member(const Module& module, uint32_t token, std::string_view name,
                                Shape sig, bool readonly, bool strings, bool instantiated,
                                uint32_t method_arity, uint8_t method_argument_tag, Call& result) {
    (void)module;
    using Op = ReferenceSpanOp;
    const Type owner{strings ? (readonly ? Kind::ReadOnlyStringSpan : Kind::StringSpan)
                             : (readonly ? Kind::ReadOnlyObjectSpan : Kind::ObjectSpan)};
    const Type writable{strings ? Kind::StringSpan : Kind::ObjectSpan};
    const Type ro_span{strings ? Kind::ReadOnlyStringSpan : Kind::ReadOnlyObjectSpan};
    const Type array{strings ? Kind::StringArray : Kind::ObjectArray};
    const Type element{strings ? Kind::String : Kind::Object};
    const Type address{strings ? (readonly ? Kind::ReadOnlyStringAddress : Kind::StringElementAddress)
                               : (readonly ? Kind::ReadOnlyObjectAddress : Kind::ObjectElementAddress)};
    constexpr Type integer{Kind::I32};
    const auto bind = [&](Op op, Type output, std::initializer_list<Type> params = {}, bool instance = true) {
        result = {{output, params, instance}, owner, token, Builtin::ReferenceSpan, static_cast<uint32_t>(op)};
        return true;
    };
    if (instantiated || method_arity) {
        return readonly && instantiated && method_arity == 1 && method_argument_tag == 0x0e &&
               !strings && name == "CastUp" && sig.take({0x10, 1, 1}) && span_variable(sig, true) &&
               sig.take({0x15, 0x11}) && sig.runtime("ReadOnlySpan`1") && sig.end({1, 0x1e, 0}) &&
               bind(Op::CastUp, owner, {{Kind::ReadOnlyStringSpan}}, false);
    }
    if (name == ".ctor") {
        if (sig.end({0x20, 1, 1, 0x1d, 0x13, 0})) return bind(Op::Construct, {}, {array});
        if (sig.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8})) {
            return bind(Op::Construct, {}, {array, integer, integer});
        }
    } else if (name == "op_Implicit" && sig.take({0, 1})) {
        auto from_array = sig;
        if (span_variable(from_array, readonly) && from_array.end({0x1d, 0x13, 0})) {
            return bind(Op::Convert, owner, {array}, false);
        }
        if (!readonly && span_variable(sig, true) && span_variable(sig, false) && sig.end()) {
            return bind(Op::ToReadOnly, ro_span, {owner}, false);
        }
    } else if (name == "get_Empty" && sig.take({0, 0}) && span_variable(sig, readonly) && sig.end()) {
        return bind(Op::Empty, owner, {}, false);
    } else if (name == "get_Length" && sig.end({0x20, 0, 8})) {
        return bind(Op::Length, integer);
    } else if (name == "get_IsEmpty" && sig.end({0x20, 0, 2})) {
        return bind(Op::IsEmpty, integer);
    } else if (name == "Slice") {
        auto tail = sig;
        if (tail.take({0x20, 1}) && span_variable(tail, readonly) && tail.end({8})) {
            return bind(Op::Slice, owner, {integer});
        }
        if (sig.take({0x20, 2}) && span_variable(sig, readonly) && sig.end({8, 8})) {
            return bind(Op::Slice, owner, {integer, integer});
        }
    } else if (name == "CopyTo" || name == "TryCopyTo") {
        const bool attempt = name == "TryCopyTo";
        if (sig.take({0x20, 1, static_cast<uint8_t>(attempt ? 2 : 1)}) &&
            span_variable(sig, false) && sig.end()) {
            return bind(attempt ? Op::TryCopyTo : Op::CopyTo, attempt ? integer : Type{}, {writable});
        }
    } else if (name == "ToArray" && sig.end({0x20, 0, 0x1d, 0x13, 0})) {
        return bind(Op::ToArray, array);
    } else if (!readonly && name == "Clear" && sig.end({0x20, 0, 1})) {
        return bind(Op::Clear, {});
    } else if (!readonly && name == "Fill" && sig.end({0x20, 1, 1, 0x13, 0})) {
        return bind(Op::Fill, {}, {element});
    } else if (name == "get_Item" || name == "GetPinnableReference") {
        const bool item = name == "get_Item";
        if (!sig.take({0x20, static_cast<uint8_t>(item ? 1 : 0)})) return false;
        if (readonly) {
            // modreq(InAttribute) is part of the signature. A plain writable
            // byref must not be normalized into the same instruction.
            if (!sig.take({0x1f}) || !sig.runtime("InAttribute", "System.Runtime.InteropServices")) {
                return false;
            }
        }
        if (!sig.take({0x10, 0x13, 0})) return false;
        if (item) return sig.end({8}) && bind(Op::Item, address, {integer});
        return sig.end() && bind(Op::Pinnable, address);
    } else if ((name == "op_Equality" || name == "op_Inequality") &&
               sig.take({0, 2, 2}) && span_variable(sig, readonly) && span_variable(sig, readonly) && sig.end()) {
        return bind(name == "op_Equality" ? Op::Equal : Op::NotEqual, integer, {owner, owner}, false);
    }
    return false;
}

bool resolve_caller_reference(Shape shape, const Function& caller, bool& strings) {
    const bool type_var = shape.take({0x13});
    if (!type_var && !shape.take({0x1e})) return false;
    const auto& args = type_var ? caller.declaring_arguments : caller.method_arguments;
    for (size_t i = 0; i < args.size() && i < 128; ++i) {
        if (!shape.end({static_cast<uint8_t>(i)})) continue;
        if (args[i] == Type{Kind::String}) {
            strings = true;
            return true;
        }
        if (args[i] == Type{Kind::Object}) {
            strings = false;
            return true;
        }
        return false;
    }
    return false;
}

}  // namespace

bool bind_reference_span(const BindingRequest& request, Call& result) {
    if (request.int_comparer || (request.parent & 7u) != 4) return false;
    const auto rid = request.parent >> 3;
    const auto& tables = request.module.tables;
    if (!rid || rid > tables.count(27)) return false;
    Shape parent(request.module, tables.blob(tables.get(27, rid, 0)));
    if (!parent.take({0x15, 0x11})) return false;
    const bool readonly = parent.runtime("ReadOnlySpan`1");
    if (!readonly && !parent.runtime("Span`1")) return false;
    const bool strings = parent.end({1, 0x0e});
    if (!strings && !parent.end({1, 0x1c})) return false;
    return bind_reference_span_member(request.module, request.token, request.name, request.shape,
                                      readonly, strings, request.instantiated, request.method_arity,
                                      request.method_argument_tag, result);
}

bool bind_scoped_reference_span(const Module& module, uint32_t token, const Function& caller, Call& result) {
    if (caller.method_arguments.empty() && caller.declaring_arguments.empty()) return false;
    const auto& tables = module.tables;
    const uint32_t table = token >> 24;
    const uint32_t rid = token & 0xffffffu;
    if (table == 43) {
        if (!rid || rid > tables.count(43)) return false;
        const auto coded = tables.get(43, rid, 0);
        if (!(coded & 1u)) return false;
        const auto member_rid = coded >> 1;
        if (!member_rid || member_rid > tables.count(10)) return false;
        if (tables.string(tables.get(10, member_rid, 1)) != "AsSpan") return false;
        const auto parent = tables.get(10, member_rid, 0);
        Shape sig(module, tables.blob(tables.get(10, member_rid, 2)));
        if (!memory_extensions_owner({module, token, 0, parent, "AsSpan", sig, true, false})) {
            return false;
        }
        Shape spec(module, tables.blob(tables.get(43, rid, 1)));
        bool strings = false;
        if (!spec.take({10, 1}) || !resolve_caller_reference(spec, caller, strings)) return false;
        const Type owner{strings ? Kind::StringSpan : Kind::ObjectSpan};
        const Type array{strings ? Kind::StringArray : Kind::ObjectArray};
        constexpr Type integer{Kind::I32};
        for (uint8_t n = 1; n <= 3; ++n) {
            auto candidate = sig;
            if (!candidate.take({0x10, 1, n}) || !span_variable(candidate, false, 0x1e) ||
                !candidate.take({0x1d, 0x1e, 0}) ||
                !(n == 1 ? candidate.end() : n == 2 ? candidate.end({8}) : candidate.end({8, 8}))) {
                continue;
            }
            std::vector<Type> params{array};
            for (uint8_t i = 1; i < n; ++i) params.push_back(integer);
            result = {{owner, std::move(params), false}, owner, token, Builtin::ReferenceSpan,
                      static_cast<uint32_t>(ReferenceSpanOp::Convert)};
            return true;
        }
        return false;
    }
    if (table != 10 || !rid || rid > tables.count(10)) return false;
    const auto parent = tables.get(10, rid, 0);
    if ((parent & 7u) != 4) return false;
    const auto spec_rid = parent >> 3;
    if (!spec_rid || spec_rid > tables.count(27)) return false;
    Shape type_spec(module, tables.blob(tables.get(27, spec_rid, 0)));
    if (!type_spec.take({0x15, 0x11})) return false;
    const bool readonly = type_spec.runtime("ReadOnlySpan`1");
    if ((!readonly && !type_spec.runtime("Span`1")) || !type_spec.take({1})) return false;
    bool strings = false;
    if (!resolve_caller_reference(type_spec, caller, strings)) return false;
    const auto name = tables.string(tables.get(10, rid, 1));
    Shape sig(module, tables.blob(tables.get(10, rid, 2)));
    return bind_reference_span_member(module, token, name, sig, readonly, strings, false, 0, 0, result);
}

}  // namespace novaclr::vm::typed
