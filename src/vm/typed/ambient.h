#ifndef NOVACLR_VM_TYPED_AMBIENT_H
#define NOVACLR_VM_TYPED_AMBIENT_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::ambient {

constexpr Type registration{Kind::AmbientValue, 1}, control{Kind::AmbientValue, 2};
constexpr Type context{Kind::AmbientReference, 1}, sync{Kind::AmbientReference, 2};
constexpr Type local{Kind::AmbientReference, 3}, async{Kind::AmbientReference, 4};
constexpr Type cancel{Kind::CancelToken}, source{Kind::CancelSource};
constexpr auto threading =
    "System.Threading, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

constexpr auto pool_facade =
    "System.Threading.ThreadPool, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

inline bool wait_callback(const Module& module, uint32_t row) {
    return assembly_type_ref(module, row, "WaitCallback", "System.Threading", pool_facade);
}

inline bool valid(Type type) {
    return type == registration || type == control || type == context || type == sync ||
           type == local || type == async;
}

enum class Op : uint32_t {
    Construct, CreationStatus, Get, Set, Dispose, LocalText, Capture, Suppress, IsSuppressed,
    Restore, RestoreFlow, Copy, Current, SetCurrent, Operation, WaitRequired, Register, Token,
    Unregister, DisposeAsync, Equal, NotEqual, Hash, RegisterState, RegisterUnsafe, Run, Send
};

inline bool is(const Module& module, uint32_t row, std::string_view name) {
    return assembly_type_ref(module, row, name, "System.Threading", threading);
}

inline Type framework(const Module& module, uint32_t row) {
    if (runtime_type(module, row, "CancellationTokenRegistration", "System.Threading")) return registration;
    if (is(module, row, "ExecutionContext")) return context;
    if (is(module, row, "SynchronizationContext")) return sync;
    if (is(module, row, "AsyncFlowControl")) return control;
    if (is(module, row, "ContextCallback") || is(module, row, "SendOrPostCallback") || wait_callback(module, row))
        return {Kind::Delegate, 0x01000000u | row};
    return {};
}

inline Type generic(const Module& module, uint32_t row) {
    if (is(module, row, "ThreadLocal`1")) return local;
    if (is(module, row, "AsyncLocal`1")) return async;
    return {};
}

// Only these immutable snapshot IDs and logical-local keys can be handed to
// an in-image method or held by a delegate target. ThreadLocal<T>, flow
// controls and registration records have different ownership rules.
inline bool flow_reference(Type type) {
    return type == context || type == async;
}

inline Type take_flow_reference(Shape& sig) {
    uint32_t ref = 0;
    auto probe = sig;
    if (probe.take({0x12}) && probe.type_ref(ref) &&
        framework(sig.module(), ref & 0xffffffu) == context) {
        sig.commit(probe);
        return context;
    }
    auto closed = sig;
    if (closed.take({0x15, 0x12}) && closed.type_ref(ref) && closed.take({1, 8}) &&
        generic(sig.module(), ref & 0xffffffu) == async) {
        sig.commit(closed);
        return async;
    }
    return {};
}

inline Type delegate_type(const Module& module, bool factory) {
    for (uint32_t id = 1; id <= module.tables.count(27); ++id) {
        Shape spec(module, module.tables.blob(module.tables.get(27, id, 0)));
        if (spec.take({0x15, 0x12}) && spec.runtime(factory ? "Func`1" : "Action`1") &&
            spec.end({1, static_cast<uint8_t>(factory ? 8 : 0x1c)})) return {Kind::Delegate, 0x1b000000u | id};
    }
    return {};
}

inline bool constrained(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10) || constraint >> 24 != 1) return false;
    const auto owner = framework(module, constraint & 0xffffff);
    if (owner != registration && owner != control && !runtime_type(module, constraint & 0xffffff,
            "CancellationToken", "System.Threading")) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 1) return false;
    const auto name = t.string(t.get(10, row, 1));
    Shape sig(module, t.blob(t.get(10, row, 2)));
    if (runtime_type(module, parent >> 3, "Object") && name == "GetHashCode" && sig.end({0x20, 0, 8})) {
        result = {{{Kind::I32}, {}, true}, owner.kind == Kind::Void ? cancel : owner, token,
                  Builtin::Ambient, static_cast<uint32_t>(Op::Hash)};
        return true;
    }
    if (owner.kind == Kind::AmbientValue && runtime_type(module, parent >> 3, "IDisposable") &&
        name == "Dispose" && sig.end({0x20, 0, 1})) {
        result = {{{}, {}, true}, owner, token, Builtin::Ambient, static_cast<uint32_t>(Op::Dispose)};
        return true;
    }
    return false;
}

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || request.forwarding_exception || request.int_comparer)
        return false;
    const auto parent = request.parent & 7;
    const auto row = request.parent >> 3;
    const auto& module = request.module;
    const auto& table = module.tables;
    const auto name = request.name;
    auto shape = request.shape;
    Type owner;
    if (parent == 4 && row && row <= table.count(27)) {
        Shape spec(module, table.blob(table.get(27, row, 0)));
        uint32_t token;
        if (!spec.take({0x15, 0x12}) || !spec.type_ref(token) || !spec.end({1, 8})) return false;
        owner = generic(module, token & 0xffffff);
    } else if (request.runtime_owner("CancellationToken", "System.Threading")) owner = cancel;
    else if (request.runtime_owner("CancellationTokenSource", "System.Threading")) owner = source;
    else if (parent == 1) owner = framework(module, row);
    if (owner.kind == Kind::Void) return false;
    const Type integer{Kind::I32};
    if (owner.kind == Kind::Delegate) {
        if (name == ".ctor" && shape.end({0x20, 2, 1, 0x1c, 0x18})) {
            result = {{{}, {{Kind::Object}, {Kind::Function}}, true}, owner, request.token, Builtin::DelegateCtor};
            return true;
        }
        if (name == "Invoke" && shape.end({0x20, 1, 1, 0x1c})) {
            result = {{{}, {{Kind::Object}}, true}, owner, request.token, Builtin::DelegateInvoke};
            return true;
        }
        return false;
    }
    const auto call = [&](Op op, Type output, std::initializer_list<Type> args = {}, bool instance = true) {
        result = {{output, args, instance}, instance ? owner : Type{}, request.token, Builtin::Ambient,
                  static_cast<uint32_t>(op)};
        return true;
    };
    const auto identity = [&](Type target) {
        uint32_t token;
        return shape.type_ref(token) && framework(module, token & 0xffffff) == target;
    };
    if (name == ".ctor" && (owner == sync || owner == async || owner == local) && shape.end({0x20, 0, 1}))
        return call(Op::Construct, {});
    if (name == "Dispose" && (owner == registration || owner == context || owner == control || owner == local) &&
        shape.end({0x20, 0, 1})) return call(Op::Dispose, {});
    if (owner == local || owner == async) {
        if (name == "get_Value" && shape.end({0x20, 0, 0x13, 0})) return call(Op::Get, integer);
        if (name == "set_Value" && shape.end({0x20, 1, 1, 0x13, 0})) return call(Op::Set, {}, {integer});
        if (owner == local) {
            if (name == ".ctor" && shape.end({0x20, 1, 1, 2})) return call(Op::Construct, {}, {integer});
            if (name == ".ctor") {
                const bool tracked = shape.take({0x20, 2, 1});
                if ((!tracked && !shape.take({0x20, 1, 1})) || !shape.take({0x15, 0x12}) ||
                    !shape.runtime("Func`1") || !shape.take({1, 0x13, 0}) || (tracked && !shape.take({2})) ||
                    !shape.end()) return false;
                const auto factory = delegate_type(module, true);
                if (factory.kind == Kind::Void) return false;
                return tracked ? call(Op::Construct, {}, {factory, integer}) : call(Op::Construct, {}, {factory});
            }
            if (name == "get_IsValueCreated" && shape.end({0x20, 0, 2})) return call(Op::CreationStatus, integer);
            if (name == "ToString" && shape.end({0x20, 0, 0x0e})) return call(Op::LocalText, {Kind::String});
        }
    } else if (owner == sync) {
        if (name == "Send" && shape.take({0x20, 2, 1, 0x12})) {
            uint32_t callback;
            return shape.type_ref(callback) && is(module, callback & 0xffffff, "SendOrPostCallback") &&
                shape.end({0x1c}) && call(Op::Send, {}, {{Kind::Delegate, callback}, {Kind::Object}});
        }
        if (name == "get_Current" && shape.take({0, 0, 0x12}) && identity(sync) && shape.end())
            return call(Op::Current, sync, {}, false);
        if (name == "SetSynchronizationContext" && shape.take({0, 1, 1, 0x12}) && identity(sync) && shape.end())
            return call(Op::SetCurrent, {}, {sync}, false);
        if (name == "CreateCopy" && shape.take({0x20, 0, 0x12}) && identity(sync) && shape.end())
            return call(Op::Copy, sync);
        if (name == "IsWaitNotificationRequired" && shape.end({0x20, 0, 2})) return call(Op::WaitRequired, integer);
        if ((name == "OperationStarted" || name == "OperationCompleted") && shape.end({0x20, 0, 1}))
            return call(Op::Operation, {});
    } else if (owner == context) {
        if (name == "Run" && shape.take({0, 3, 1, 0x12}) && identity(context) && shape.take({0x12})) {
            uint32_t callback;
            return shape.type_ref(callback) && is(module, callback & 0xffffff, "ContextCallback") &&
                shape.end({0x1c}) && call(Op::Run, {}, {context, {Kind::Delegate, callback}, {Kind::Object}}, false);
        }
        if (name == "Capture" && shape.take({0, 0, 0x12}) && identity(context) && shape.end())
            return call(Op::Capture, context, {}, false);
        if (name == "Restore" && shape.take({0, 1, 1, 0x12}) && identity(context) && shape.end())
            return call(Op::Restore, {}, {context}, false);
        if (name == "CreateCopy" && shape.take({0x20, 0, 0x12}) && identity(context) && shape.end())
            return call(Op::Copy, context);
        if (name == "IsFlowSuppressed" && shape.end({0, 0, 2})) return call(Op::IsSuppressed, integer, {}, false);
        if (name == "RestoreFlow" && shape.end({0, 0, 1})) return call(Op::RestoreFlow, {}, {}, false);
        if (name == "SuppressFlow" && shape.take({0, 0, 0x11}) && identity(control) && shape.end())
            return call(Op::Suppress, control, {}, false);
    } else if (owner == source && name == ".ctor") {
        if (shape.end({0x20, 1, 1, 8})) return call(Op::Construct, {}, {integer});
        if (shape.take({0x20, 1, 1, 0x11}) && shape.runtime("TimeSpan")) {
            if (shape.end()) return call(Op::Construct, {}, {{Kind::TimeSpan}});
        }
        if (shape.take({0x20, 2, 1, 0x11}) && shape.runtime("TimeSpan") &&
            shape.take({0x12}) && shape.runtime("TimeProvider") && shape.end())
            return call(Op::Construct, {}, {{Kind::TimeSpan}, {Kind::TaskService, 1}});
    } else if (owner == cancel && (name == "Register" || name == "UnsafeRegister")) {
        auto stateful = shape;
        const bool with_sync = stateful.take({0x20, 3, 0x11});
        uint32_t registration_token;
        if ((with_sync || stateful.take({0x20, 2, 0x11})) && stateful.type_ref(registration_token) &&
            framework(module, registration_token & 0xffffff) == registration &&
            stateful.take({0x15, 0x12}) && stateful.runtime("Action`1") &&
            stateful.take({1, 0x1c, 0x1c}) && (!with_sync || stateful.take({2})) && stateful.end()) {
            const auto callback = delegate_type(module, false);
            if (callback.kind == Kind::Void) return false;
            if (with_sync) return name == "Register" &&
                call(Op::RegisterState, registration, {callback, {Kind::Object}, integer});
            return call(name == "Register" ? Op::RegisterState : Op::RegisterUnsafe,
                        registration, {callback, {Kind::Object}});
        }
        if (name == "UnsafeRegister") return false;
        const bool flag = shape.take({0x20, 2, 0x11});
        uint32_t action;
        if ((!flag && !shape.take({0x20, 1, 0x11})) || !identity(registration) || !shape.take({0x12}) ||
            !shape.runtime("Action", "System", &action)) return false;
        if (flag && shape.end({2})) return call(Op::Register, registration, {{Kind::Delegate, action}, integer});
        if (!flag && shape.end()) return call(Op::Register, registration, {{Kind::Delegate, action}});
    } else if (owner == registration || owner == control) {
        if (owner == registration && name == "get_Token" && shape.take({0x20, 0, 0x11}) &&
            shape.runtime("CancellationToken", "System.Threading") && shape.end()) return call(Op::Token, cancel);
        if (owner == registration && name == "Unregister" && shape.end({0x20, 0, 2}))
            return call(Op::Unregister, integer);
        if (owner == registration && name == "DisposeAsync" && shape.take({0x20, 0, 0x11}) &&
            shape.runtime("ValueTask", "System.Threading.Tasks") && shape.end())
            return call(Op::DisposeAsync, {Kind::ValueTaskInt, 1});
        if (owner == control && name == "Undo" && shape.end({0x20, 0, 1})) return call(Op::Dispose, {});
        if (name == "Equals" && shape.take({0x20, 1, 2, 0x11}) && identity(owner) && shape.end())
            return call(Op::Equal, integer, {owner});
        if ((name == "op_Equality" || name == "op_Inequality") && shape.take({0, 2, 2, 0x11}) &&
            identity(owner) && shape.take({0x11}) && identity(owner) && shape.end())
            return call(name == "op_Equality" ? Op::Equal : Op::NotEqual, integer, {owner, owner}, false);
        if (name == "GetHashCode" && shape.end({0x20, 0, 8})) return call(Op::Hash, integer);
    }
    return false;
}

}  // namespace novaclr::vm::typed::ambient
#endif
