#include "vm/typed/delegate_bind.h"
#include "metadata/type_spec.h"
#include "vm/managed_calls.h"
#include "vm/typed/imported_closure.h"

#include <algorithm>

namespace novaclr::vm::typed {
namespace {

// Match only a concrete ReadOnlySpan<System.Delegate>. A span of a
// delegate subtype or a generic !0 does not establish this exact identity.
bool delegate_span(Shape& shape) {
    return shape.take({0x15, 0x11}) && shape.runtime("ReadOnlySpan`1") &&
           shape.take({1, 0x12}) && shape.runtime("Delegate");
}

bool delegate_conversion(const BindingRequest& request, Shape shape) {
    if ((request.parent & 7u) != 4 || request.name != "op_Implicit") {
        return false;
    }
    const auto& tables = request.module.tables;
    Shape owner(request.module, tables.blob(tables.get(0x1b, request.parent >> 3, 0)));
    return delegate_span(owner) && owner.end() &&
           shape.take({0, 1, 0x15, 0x11}) && shape.runtime("ReadOnlySpan`1") &&
           shape.end({1, 0x13, 0, 0x1d, 0x13, 0});
}

bool enumerator_owner(const Module& module, Shape& shape) {
    uint32_t token = 0;
    return shape.take({0x15, 0x11}) && shape.type_ref(token) && delegate_enumerator_type(module, token);
}

bool enumerator_member(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 4 || (request.name != "MoveNext" && request.name != "GetEnumerator" &&
                                      request.name != "get_Current")) return false;
    const auto& tables = request.module.tables;
    const auto blob = tables.blob(tables.get(0x1b, request.parent >> 3, 0));
    Shape owner(request.module, blob);
    if (!enumerator_owner(request.module, owner) || !owner.take({1})) return false;
    Type arg{Kind::Delegate};
    if (!owner.take({0x12})) {
        auto limit = blob.offset + blob.size;
        arg = iteration_delegate(request.module, limit - owner.remaining(), limit);
        if (!arg.token || limit != blob.offset + blob.size) return false;
    } else if (!owner.runtime("Delegate") || !owner.end()) return false;
    const Type iter{Kind::DelegateEnumerator, arg.token};
    auto shape = request.shape;
    if (!shape.take({0x20, 0})) return false;
    Type return_type;
    DelegateIteratorOp op;
    if (request.name == "MoveNext" && shape.end({2})) {
        op = DelegateIteratorOp::MoveNext;
        return_type = {Kind::I32};
    } else if (request.name == "get_Current" && shape.end({0x13, 0})) {
        op = DelegateIteratorOp::Current;
        return_type = arg;
    } else if (request.name == "GetEnumerator" && enumerator_owner(request.module, shape) &&
               shape.end({1, 0x13, 0})) {
        op = DelegateIteratorOp::Copy;
        return_type = iter;
    } else {
        return false;
    }
    result = {{return_type, {}, true}, iter, request.token, Builtin::DelegateEnumerator,
              static_cast<uint32_t>(op)};
    return true;
}

// MemberRef signatures use the original !n parameters, not the closed types.
bool delegate_result(Shape& shape, DelegateFamily family, uint8_t count) {
    switch (family) {
    case DelegateFamily::Predicate: return shape.take({2});
    case DelegateFamily::Comparison: return shape.take({8});
    case DelegateFamily::Resolve: return shape.take({0x12}) && shape.runtime("Assembly", "System.Reflection");
    case DelegateFamily::FuncPredicate:
    case DelegateFamily::Func:
    case DelegateFamily::Converter: return shape.take({0x13, count});
    default: return shape.take({1});
    }
}

bool delegate_parameters(const Module& module, Shape& shape, DelegateFamily family, uint8_t count) {
    if (family == DelegateFamily::SpanAction || family == DelegateFamily::ReadOnlySpanAction) {
        return shape.take({0x15, 0x11}) &&
               shape.runtime(family == DelegateFamily::SpanAction ? "Span`1" : "ReadOnlySpan`1") &&
               shape.take({1, 0x13, 0, 0x13, 1});
    }
    const auto event = event_argument(family);
    if (family == DelegateFamily::Handled || family == DelegateFamily::Refresh) {
        uint32_t token = 0;
        return (family == DelegateFamily::Refresh || shape.take({0x1c})) &&
               shape.take({0x12}) && shape.type_ref(token) &&
               component_event_type(module, token).kind == Kind::ComponentEvent &&
               module.tables.string(module.tables.get(1, token & 0xffffffu, 1)) == event;
    }
    if (!event.empty()) return shape.take({0x1c, 0x12}) && shape.runtime(event);
    if (family == DelegateFamily::Comparison) return shape.take({0x13, 0, 0x13, 0});
    if (family == DelegateFamily::Event) return shape.take({0x1c, 0x13, 0});
    for (uint8_t i = 0; i < count; ++i) {
        if (!shape.take({0x13, i})) return false;
    }
    return true;
}

bool callback(const BindingRequest& request, Call& result) {
    const bool begin = request.name == "BeginInvoke";
    const bool end = request.name == "EndInvoke";
    if (!begin && !end && request.name != ".ctor" && request.name != "Invoke") return false;
    const auto rid = request.parent >> 3;
    const auto& tables = request.module.tables;
    Signature sig{{}, {}, true};
    DelegateFamily family = DelegateFamily::Action;
    Type owner;
    if ((request.parent & 7u) == 4) {
        if (!delegate_invocation(request.module, 0x1b000000u | rid, sig, &family, request.token)) return false;
        const auto blob = tables.blob(tables.get(0x1b, rid, 0));
        owner = delegate_spec(request.module, blob.offset, blob.offset + blob.size);
        if (owner.kind != Kind::Delegate) return false;
    } else if ((begin || end) && request.runtime_owner("Action")) {
        owner = {Kind::Delegate, 0x01000000u | rid};
    } else if ((request.parent & 7u) == 1) {
        owner = {Kind::Delegate, 0x01000000u | rid};
        family = event_family(request.module, rid);
        if (family == DelegateFamily::Unbound) return false;
        if (!nongeneric_delegate_invocation(request.module, owner.token, sig)) return false;
    } else {
        return false;
    }
    auto shape = request.shape;
    const auto count = static_cast<uint8_t>(sig.parameters.size());
    if (request.name == ".ctor") {
        if (!shape.end({0x20, 2, 1, 0x1c, 0x18})) return false;
        // Zero is reserved for non-generic delegate constructors.
        result = {{{}, {{Kind::Object}, {Kind::Function}}, true}, owner, request.token,
                  Builtin::DelegateCtor, (owner.token >> 24) == 0x1b ? count + 1u : 0u};
        return true;
    }
    if (family == DelegateFamily::Application || family == DelegateFamily::ApplicationPredicate) {
        // The MemberRef has already matched the actual open Invoke signature.
        if (begin || end) return false;
        result = {std::move(sig), owner, request.token, Builtin::DelegateInvoke};
        return true;
    }
    if (begin) {
        if (!shape.take({0x20, static_cast<uint8_t>(count + 2), 0x12}) ||
            !shape.runtime("IAsyncResult") || !delegate_parameters(request.module, shape, family, count) ||
            !shape.take({0x12}) || !shape.runtime("AsyncCallback") || !shape.end({0x1c})) return false;
        sig.result = {Kind::AsyncResult};
        sig.parameters.push_back({Kind::Null}); // only a null callback is projected
        sig.parameters.push_back({Kind::Object});
    } else if (end) {
        if (!shape.take({0x20, 1}) || !delegate_result(shape, family, count) ||
            !shape.take({0x12}) || !shape.runtime("IAsyncResult") || !shape.end()) return false;
        sig.parameters = {{Kind::AsyncResult}};
    } else {
        if (!shape.take({0x20, count}) || !delegate_result(shape, family, count) ||
            !delegate_parameters(request.module, shape, family, count) || !shape.end()) return false;
    }
    result = {std::move(sig), owner, request.token,
              begin || end ? Builtin::DelegateAsync : Builtin::DelegateInvoke};
    return true;
}

bool component_event(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1) return false;
    using Op = ComponentEventOp;
    constexpr Type object{Kind::Object}, runtime{Kind::RuntimeType}, delegate{Kind::Delegate}, i32{Kind::I32};
    const auto name = request.name;
    auto shape = request.shape;
    if ((name == "op_Equality" || name == "op_Inequality") && request.runtime_owner("Type") &&
        shape.take({0, 2, 2, 0x12}) && shape.runtime("Type") && shape.take({0x12}) &&
        shape.runtime("Type") && shape.end()) {
        result = {{i32, {runtime, runtime}, false}, runtime, request.token, Builtin::ComponentEvent,
                  static_cast<uint32_t>(name == "op_Equality" ? Op::TypeEqual : Op::TypeNotEqual)};
        return true;
    }
    const auto rid = request.parent >> 3;
    const auto owner = component_event_type(request.module, 0x01000000u | rid);
    if (owner.kind != Kind::ComponentEvent) return false;
    const auto& tables = request.module.tables;
    const auto type = tables.string(tables.get(1, rid, 1));
    auto bind = [&](Op op, Type output, std::initializer_list<Type> parameters) {
        result = {{output, parameters, true}, owner, request.token,
                  name == ".ctor" ? Builtin::ComponentEventCtor : Builtin::ComponentEvent,
                  static_cast<uint32_t>(op)};
        return true;
    };
    if (type == "ContractFailedEventArgs") {
        constexpr Type text{Kind::String};
        uint32_t ref;
        const auto kind = [&] {
            return shape.type_ref(ref) && assembly_type_ref(request.module, ref & 0xffffffu,
                "ContractFailureKind", "System.Diagnostics.Contracts", contract_event_identity);
        };
        if (name == ".ctor" && shape.take({0x20, 4, 1, 0x11}) && kind() &&
            shape.take({14, 14, 0x12}) && shape.runtime("Exception", "System", &ref) && shape.end())
            return bind(Op::NewContractFailure, {}, {i32, text, text, {Kind::Exception, ref}});
        if (name == "get_FailureKind" && shape.take({0x20, 0, 0x11}) && kind() && shape.end())
            return bind(Op::ContractKind, i32, {});
        if (name == "get_OriginalException" && shape.take({0x20, 0, 0x12}) &&
            shape.runtime("Exception", "System", &ref) && shape.end())
            return bind(Op::ContractOriginal, {Kind::Exception, ref}, {});
        if (name == "get_Message" && shape.end({0x20, 0, 14})) return bind(Op::ContractMessage, text, {});
        if (name == "get_Condition" && shape.end({0x20, 0, 14})) return bind(Op::ContractCondition, text, {});
        if (name == "get_Handled" && shape.end({0x20, 0, 2})) return bind(Op::GetHandled, i32, {});
        if (name == "get_Unwind" && shape.end({0x20, 0, 2})) return bind(Op::GetUnwind, i32, {});
        if (name == "SetHandled" && shape.end({0x20, 0, 1})) return bind(Op::ContractHandled, {}, {});
        if (name == "SetUnwind" && shape.end({0x20, 0, 1})) return bind(Op::ContractUnwind, {}, {});
        return false;
    }
    if (type == "HandledEventArgs") {
        if (name == ".ctor") {
            if (shape.end({0x20, 0, 1})) return bind(Op::NewHandled, {}, {});
            return shape.end({0x20, 1, 1, 2}) && bind(Op::NewHandled, {}, {i32});
        }
        if (name == "get_Handled") return shape.end({0x20, 0, 2}) && bind(Op::GetHandled, i32, {});
        return name == "set_Handled" && shape.end({0x20, 1, 1, 2}) && bind(Op::SetHandled, {}, {i32});
    }
    if (type == "RefreshEventArgs") {
        if (name == ".ctor") {
            if (shape.end({0x20, 1, 1, 0x1c})) return bind(Op::NewComponent, {}, {object});
            return shape.take({0x20, 1, 1, 0x12}) && shape.runtime("Type") && shape.end() &&
                   bind(Op::NewType, {}, {runtime});
        }
        if (name == "get_ComponentChanged") {
            return shape.end({0x20, 0, 0x1c}) && bind(Op::ComponentChanged, object, {});
        }
        return name == "get_TypeChanged" && shape.take({0x20, 0, 0x12}) &&
               shape.runtime("Type") && shape.end() && bind(Op::TypeChanged, runtime, {});
    }
    if (name == ".ctor") return shape.end({0x20, 0, 1}) && bind(Op::NewList, {}, {});
    if (name == "Dispose") return shape.end({0x20, 0, 1}) && bind(Op::Dispose, {}, {});
    if (name == "AddHandlers") {
        uint32_t token = 0;
        return shape.take({0x20, 1, 1, 0x12}) && shape.type_ref(token) && token == owner.token &&
               shape.end() && bind(Op::AddMany, {}, {owner});
    }
    if (name == "get_Item") {
        return shape.take({0x20, 1, 0x12}) && shape.runtime("Delegate") &&
               shape.end({0x1c}) && bind(Op::Read, delegate, {object});
    }
    if (!shape.take({0x20, 2, 1, 0x1c, 0x12}) || !shape.runtime("Delegate") || !shape.end()) return false;
    if (name == "set_Item") return bind(Op::Write, {}, {object, delegate});
    if (name == "AddHandler") return bind(Op::Add, {}, {object, delegate});
    return name == "RemoveHandler" && bind(Op::Remove, {}, {object, delegate});
}

bool protected_member(const BindingRequest& request, Call& result) {
    const bool base = request.runtime_owner("Delegate");
    if (!base && !request.runtime_owner("MulticastDelegate")) return false;
    using Op = DelegateProtectedOp;
    constexpr Type delegate{Kind::Delegate};
    const auto name = request.name;
    auto shape = request.shape;
    const auto bind = [&](Op op, Type output, std::initializer_list<Type> args) {
        result = {{output, args, true}, delegate, request.token,
                  name == ".ctor" ? Builtin::DelegateBaseCtor : Builtin::DelegateFamily,
                  static_cast<uint32_t>(op)};
        return true;
    };
    if (name == ".ctor") {
        if (shape.end({0x20, 2, 1, 0x1c, 0x0e})) {
            return bind(Op::ObjectCtor, {}, {{Kind::Object}, {Kind::String}});
        }
        return shape.take({0x20, 2, 1, 0x12}) && shape.runtime("Type") && shape.end({0x0e}) &&
               bind(Op::TypeCtor, {}, {{Kind::RuntimeType}, {Kind::String}});
    }
    if (name == "GetMethodImpl") {
        return shape.take({0x20, 0, 0x12}) && shape.runtime("MethodInfo", "System.Reflection") &&
               shape.end() && bind(Op::Method, {Kind::MethodInfo}, {});
    }
    if (base && name == "DynamicInvokeImpl") {
        return shape.end({0x20, 1, 0x1c, 0x1d, 0x1c}) &&
               bind(Op::Dynamic, {Kind::Object}, {{Kind::ObjectArray}});
    }
    if (name != "CombineImpl" && name != "RemoveImpl") return false;
    return shape.take({0x20, 1, 0x12}) && shape.runtime("Delegate") && shape.take({0x12}) &&
           shape.runtime("Delegate") && shape.end() &&
           bind(name == "CombineImpl" ? Op::Combine : Op::Remove, delegate, {delegate});
}

bool delegate_method(const BindingRequest& request, Call& result) {
    if (!request.runtime_owner("Delegate")) return false;
    constexpr Type delegate{Kind::Delegate}, info{Kind::MethodInfo};
    auto shape = request.shape;
    if (request.name == "get_Method" && shape.take({0x20, 0, 0x12}) &&
        shape.runtime("MethodInfo", "System.Reflection") && shape.end()) {
        result = {{info, {}, true}, delegate, request.token, Builtin::DelegateMethod};
        return true;
    }
    if (request.name != "CreateDelegate") return false;
    for (uint8_t count = 3; count <= 5; ++count) {
        auto candidate = shape;
        if (!candidate.take({0, count, 0x12}) || !candidate.runtime("Delegate") ||
            !candidate.take({0x12}) || !candidate.runtime("Type")) continue;
        const bool by_type = candidate.take({0x12});
        if (by_type ? !candidate.runtime("Type") : !candidate.take({0x1c})) continue;
        if (!candidate.take({0x0e}) || (count >= 4 && !candidate.take({2})) ||
            (count == 5 && !candidate.take({2})) || !candidate.end()) continue;
        const Type receiver{by_type ? Kind::RuntimeType : Kind::Object};
        Signature signature{delegate, {{Kind::RuntimeType}, receiver, {Kind::String}}, false};
        uint32_t flags = ByMethodName | (by_type ? StaticTarget : HasFirstArgument);
        if (count >= 4) {
            flags |= HasIgnoreCase;
            signature.parameters.push_back({Kind::I32});
        }
        if (count == 5) {
            flags |= HasThrowFlag;
            signature.parameters.push_back({Kind::I32});
        }
        result = {std::move(signature), {}, request.token, Builtin::DelegateCreate, flags};
        return true;
    }
    for (uint32_t flags = 0; flags != 4; ++flags) {
        const bool first = (flags & HasFirstArgument) != 0;
        const bool policy = (flags & HasThrowFlag) != 0;
        auto candidate = shape;
        const auto count = static_cast<uint8_t>(2 + first + policy);
        if (!candidate.take({0, count, 0x12}) || !candidate.runtime("Delegate") ||
            !candidate.take({0x12}) || !candidate.runtime("Type") ||
            (first && !candidate.take({0x1c})) || !candidate.take({0x12}) ||
            !candidate.runtime("MethodInfo", "System.Reflection") ||
            (policy && !candidate.take({2})) || !candidate.end()) continue;
        Signature signature{delegate, {{Kind::RuntimeType}}, false};
        if (first) signature.parameters.push_back({Kind::Object});
        signature.parameters.push_back(info);
        if (policy) signature.parameters.push_back({Kind::I32});
        result = {std::move(signature), {}, request.token, Builtin::DelegateCreate, flags};
        return true;
    }
    return false;
}

}  // namespace

#include "vm/typed/application_delegate.inc"

bool delegate_family_access(const Module& module, uint32_t caller_method, uint32_t receiver_type) {
    if ((caller_method >> 24) != 6 || !module.owners.count(caller_method)) return false;
    const auto& tables = module.tables;
    const auto derives = [&](uint32_t type) {
        const auto found = module.classes.find(type);
        if (found == module.classes.end()) return false;
        const auto& info = found->second;
        if (!info.delegate || !info.sealed || info.abstract || info.generic || info.is_interface ||
            (info.base >> 24) != 1 || !runtime_type(module, info.base & 0xffffffu, "MulticastDelegate")) {
            return false;
        }
        // An arbitrary TypeDef with a forged Extends row does not constitute
        // a delegate. Require the same runtime slots as a normal local bind.
        const auto row = type & 0xffffffu;
        const auto end = row == tables.count(2) ? tables.count(6) + 1 : tables.get(2, row + 1, 5);
        bool ctor = false, invoke = false;
        for (uint32_t id = tables.get(2, row, 5); id < end; ++id) {
            const auto& method = module.image.methods.at(id - 1);
            if (method.name != ".ctor" && method.name != "Invoke") continue;
            if (method.impl_flags != 3 || method.rva || (method.flags & 0x17) != 6 ||
                method.calling_convention != 0x20) return false;
            if (method.name == ".ctor") {
                if (ctor || (method.flags & 0x1800) != 0x1800 ||
                    !Shape(module, {method.signature_offset, method.signature_size}).end(
                        {0x20, 2, 1, 0x1c, 0x18})) return false;
                ctor = true;
            } else {
                if (invoke || !(method.flags & 0x40)) return false;
                invoke = true;
            }
        }
        return ctor && invoke;
    };
    // Check the actual receiver independently. The CLR permits a nested
    // caller in one delegate type to operate on a different delegate.
    if (receiver_type) {
        Signature signature;
        if (!derives(receiver_type) && !nongeneric_delegate_invocation(module, receiver_type, signature) &&
            !delegate_invocation(module, receiver_type, signature)) return false;
    }
    // An enclosing type can grant family access. Do not cache this decision
    // on MemberRef: a single reference may be used by unrelated methods.
    uint32_t type = module.owners.at(caller_method);
    for (uint32_t depth = 0; depth < 32; ++depth) {
        const auto found = module.classes.find(type);
        if (found == module.classes.end() || found->second.generic) return false;
        if (derives(type)) return true;
        const auto rid = type & 0xffffffu;
        if ((tables.get(2, rid, 0) & 7u) < 2) return false;
        uint32_t parent = 0;
        for (uint32_t i = 1; i <= tables.count(41); ++i) {
            if (tables.get(41, i, 0) != rid) continue;
            if (parent) return false;
            parent = tables.get(41, i, 1);
            if (!parent || parent > tables.count(2) || parent == rid) return false;
        }
        if (!parent) return false;
        type = 0x02000000u | parent;
    }
    return false;
}

bool bind_string_create_span(const Module& module, uint32_t method_spec, Call& result) {
    const auto& tables = module.tables;
    const auto spec = metadata::read_method_spec(module.pe, tables, method_spec);
    if ((spec.method_token >> 24) != 10 || spec.arguments.size() != 1) return false;
    const auto rid = spec.method_token & 0xffffffu;
    const auto parent = tables.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "String") ||
        tables.string(tables.get(10, rid, 1)) != "Create") return false;
    Shape shape(module, tables.blob(tables.get(10, rid, 2)));
    if (!shape.take({0x10, 1, 3, 0x0e, 8, 0x1e, 0, 0x15, 0x12}) ||
        !shape.runtime("SpanAction`2", "System.Buffers") || !shape.end({2, 3, 0x1e, 0})) return false;

    using Element = metadata::ElementType;
    const auto& arg = spec.arguments.front();
    Type state;
    switch (arg.kind) {
    case Element::I4: state = {Kind::I32}; break;
    case Element::Object: state = {Kind::Object}; break;
    case Element::String: state = {Kind::String}; break;
    case Element::Class: {
        const auto found = module.classes.find(arg.type_token);
        if (found == module.classes.end()) return false;
        const auto& info = found->second;
        if (info.value_type || info.generic || info.delegate || info.is_interface) return false;
        state = {Kind::Object, arg.type_token};
        break;
    }
    default: return false;
    }

    // A null-only call can omit the concrete callback TypeSpec altogether.
    // For a non-null argument the verified token must include the exact state.
    Type callback_type{Kind::Null};
    for (uint32_t row = 1; row <= tables.count(0x1b); ++row) {
        const auto token = 0x1b000000u | row;
        Signature invocation;
        DelegateFamily family;
        if (delegate_invocation(module, token, invocation, &family) &&
            family == DelegateFamily::SpanAction && invocation.parameters[0] == Type{Kind::CharSpan} &&
            invocation.parameters[1] == state) {
            callback_type = {Kind::Delegate, token};
            break;
        }
    }
    result = {{{Kind::String}, {{Kind::I32}, state, callback_type}, false}, {}, spec.method_token,
              Builtin::StringCreateSpan};
    return true;
}

bool exact_open_delegate_signature(const Module& module, uint32_t method, uint32_t local_invoke,
                                   const Signature& signature) {
    const auto target = metadata::read_method_signature(module.pe, module.tables, method);
    const auto& body = target.signature;
    if (body.calling_convention != 0x20 || body.children.empty() ||
        body.children.size() != signature.parameters.size()) return false;
    if (!local_invoke) {
        // Generic return tags are checked by the constructor verifier. An
        // Int32 parameter must also remain Int32 after stack projection.
        for (size_t i = 1; i < body.children.size(); ++i) {
            if (signature.parameters[i].kind == Kind::I32 &&
                body.children[i].kind != metadata::ElementType::I4) return false;
        }
        return true;
    }
    const auto invoke = metadata::read_method_signature(module.pe, module.tables, local_invoke);
    const auto& declaration = invoke.signature;
    if (declaration.calling_convention != 0x20 || declaration.children.size() != body.children.size() + 1)
        return false;
    const auto& receiver = declaration.children[1];
    using Element = metadata::ElementType;
    if (signature.parameters.front().kind == Kind::StructAddress) {
        if (receiver.kind != Element::ByRef || receiver.children.size() != 1 ||
            receiver.children.front().kind != Element::ValueType ||
            receiver.children.front().type_token != module.owners.at(method)) return false;
        // Only ordinary ref is supported. Parameter rows are optional and
        // sequence zero describes the result, not the first argument.
        const auto& tables = module.tables;
        const auto row = local_invoke & 0xffffffu;
        const auto first = tables.get(6, row, 5);
        const auto end = row == tables.count(6) ? tables.count(8) + 1 : tables.get(6, row + 1, 5);
        if (!first || end < first || end > tables.count(8) + 1 || end - first > declaration.children.size())
            return false;
        uint32_t previous = 0;
        for (auto param = first; param < end; ++param) {
            const auto sequence = tables.get(8, param, 1);
            if (sequence >= declaration.children.size() || (param != first && sequence <= previous)) return false;
            if (sequence == 1 && tables.get(8, param, 0)) return false;
            previous = sequence;
        }
    } else if (receiver.kind != Element::Class) {
        return false;
    }
    // Compare the original return type and remaining parameters separately.
    // The first Invoke parameter supplies this and was checked for assignment.
    // All offsets below come from the same bounded signature reader.
    const auto offset = [](const auto& tree, size_t slot) {
        return slot < tree.signature.children.size() ? tree.signature.children[slot].file_offset :
            tree.origin.signature.offset + tree.origin.signature.size;
    };
    const auto* bytes = module.image.bytes.data();
    return std::equal(bytes + offset(target, 0), bytes + offset(target, 1),
                      bytes + offset(invoke, 0), bytes + offset(invoke, 1)) &&
           std::equal(bytes + offset(target, 1), bytes + offset(target, body.children.size()),
                      bytes + offset(invoke, 2), bytes + offset(invoke, declaration.children.size()));
}

bool bind_delegate_enumerate(const Module& module, uint32_t method_spec, Call& result) {
    const auto& tables = module.tables;
    const auto spec = metadata::read_method_spec(module.pe, tables, method_spec);
    if ((spec.method_token >> 24) != 10 || spec.arguments.size() != 1) return false;
    const auto& arg = spec.arguments[0];
    const auto rid = spec.method_token & 0xffffffu;
    const auto parent = tables.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "Delegate") ||
        tables.string(tables.get(10, rid, 1)) != "EnumerateInvocationList") return false;
    Shape shape(module, tables.blob(tables.get(10, rid, 2)));
    if (!shape.take({0x10, 1, 1}) || !enumerator_owner(module, shape) ||
        !shape.end({1, 0x1e, 0, 0x1e, 0})) return false;
    Type type{Kind::Delegate};
    if (arg.kind == metadata::ElementType::GenericInst) {
        const auto blob = tables.blob(tables.get(43, method_spec & 0xffffffu, 1));
        auto limit = blob.offset + blob.size;
        if (blob.size <= 2 || !Shape(module, blob).take({0x0a, 1})) return false;
        type = iteration_delegate(module, blob.offset + 2, limit);
        if (!type.token || limit != blob.offset + blob.size) return false;
    } else if (arg.kind != metadata::ElementType::Class || (arg.type_token >> 24) != 1 ||
               !runtime_type(module, arg.type_token & 0xffffffu, "Delegate")) return false;
    result = {{{Kind::DelegateEnumerator, type.token}, {type}, false}, {}, spec.method_token,
              Builtin::DelegateEnumerate};
    return true;
}

bool bind_delegate(const BindingRequest& request, Call& result) {
    if (request.instantiated) {
        return false;
    }
    if (component_event(request, result) || callback(request, result) || enumerator_member(request, result) ||
        delegate_method(request, result) || protected_member(request, result)) return true;
    constexpr Type delegate{Kind::Delegate}, i32{Kind::I32}, span{Kind::ReadOnlyDelegateSpan};
    auto shape = request.shape;
    const auto name = request.name;
    const auto token = request.token;
    if (delegate_conversion(request, shape)) {
        result = {{span, {{Kind::DelegateArray}}, false}, span, token, Builtin::DelegateArraySpan};
        return true;
    }
    const bool base = request.runtime_owner("Delegate");
    if (base && name == "Combine" && shape.take({0, 1, 0x12}) && shape.runtime("Delegate") &&
        delegate_span(shape) && shape.end()) {
        result = {{delegate, {span}, false}, delegate, token, Builtin::DelegateCombineSpan};
        return true;
    }
    const bool multicast = request.runtime_owner("MulticastDelegate");
    if ((base || multicast) && name == "GetObjectData" && shape.take({0x20, 2, 1, 0x12}) &&
        shape.runtime("SerializationInfo", "System.Runtime.Serialization") && shape.take({0x11}) &&
        shape.runtime("StreamingContext", "System.Runtime.Serialization") && shape.end()) {
        result = {{{}, {{Kind::SerializationInfo}, {Kind::StreamingContext}}, true}, delegate, token,
                  Builtin::DelegateSerialize};
        return true;
    }
    // The SDK emits Object.GetHashCode for the virtual slot. The verifier
    // must require a delegate receiver and virtual dispatch for this binding.
    if (name == "GetHashCode" && shape.end({0x20, 0, 8}) &&
        (multicast || base || request.runtime_owner("Object"))) {
        result = {{i32, {}, true}, delegate, token, Builtin::DelegateHashCode};
        return true;
    }
    if ((base || multicast) && name == "Equals" && shape.end({0x20, 1, 2, 0x1c})) {
        result = {{i32, {{Kind::Object}}, true}, delegate, token, Builtin::DelegateEquals};
        return true;
    }
    if (!multicast) {
        return false;
    }
    if ((name == "op_Equality" || name == "op_Inequality") &&
        shape.take({0, 2, 2, 0x12}) && shape.runtime("MulticastDelegate") &&
        shape.take({0x12}) && shape.runtime("MulticastDelegate") && shape.end()) {
        result = {{i32, {delegate, delegate}, false}, delegate, token,
                  name == "op_Equality" ? Builtin::DelegateEqual : Builtin::DelegateNotEqual};
        return true;
    }
    if (name == "GetInvocationList" && shape.take({0x20, 0, 0x1d, 0x12}) &&
        shape.runtime("Delegate") && shape.end()) {
        result = {{{Kind::DelegateArray}, {}, true}, delegate, token, Builtin::DelegateGetInvocationList};
        return true;
    }
    return false;
}

}  // namespace novaclr::vm::typed
