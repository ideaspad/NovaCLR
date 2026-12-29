#include "vm/typed/async_closed.h"
#include "vm/typed/async_bind.h"

#include "metadata/type_spec.h"
#include "vm/typed/async_machine.h"

namespace novaclr::vm::typed {
namespace {

constexpr auto tasks = "System.Threading.Tasks";
constexpr auto compiler = "System.Runtime.CompilerServices";
constexpr uint32_t mask = 0x00ffffff;
constexpr Type integer{Kind::I32};

Type owner_type(const Module& module, uint32_t parent) {
    const auto& t = module.tables;
    const auto row = parent >> 3;
    if ((parent & 7u) == 1) {
        const auto builder = async_builder_ref(module, 0x01000000u | row);
        if (builder.kind == Kind::AsyncBuilder) return builder;
        if (runtime_type(module, row, "Task", tasks)) return {Kind::TaskValue};
        if (runtime_type(module, row, "ValueTask", tasks)) return {Kind::ValueTaskInt, 1};
        return configured_plain_type(module, 0x01000000u | row);
    }
    if ((parent & 7u) != 4 || !row || row > t.count(27)) return {};
    const auto blob = t.blob(t.get(27, row, 0));
    Shape sig(module, blob);
    const auto type = async_type(sig, module);
    if (type.kind != Kind::Void) return sig.end() ? type : Type{};
    Shape task(module, blob);
    const auto result = take_async_result(task);
    return task.end() ? result : Type{};
}

bool runtime_value(const Module& module, uint32_t token, std::string_view name) {
    return (token >> 24) == 1 && runtime_type(module, token & mask, name, compiler);
}

Type awaiter_address(const Module& module, const metadata::TypeNode& arg) {
    using E = metadata::ElementType;
    if (arg.kind == E::ValueType) {
        const auto plain = configured_plain_type(module, arg.type_token);
        if (plain.kind == Kind::ConfiguredAwaiter) return {Kind::ConfiguredAwaiterAddress, plain.token};
        if (runtime_value(module, arg.type_token, "ValueTaskAwaiter")) return {Kind::TaskAwaiterAddress, 6};
    }
    if (arg.kind == E::ValueType && runtime_value(module, arg.type_token, "TaskAwaiter")) {
        return {Kind::TaskAwaiterAddress};
    }
    if (arg.kind != E::GenericInst || arg.children.size() != 2 || arg.children[0].kind != E::ValueType) return {};
    const auto token = arg.children[0].type_token;
    const auto& result = arg.children[1];
    if (const auto* family = async_scalar(static_cast<uint8_t>(result.kind))) {
        if (configured_awaiter_ref(module, token)) return {Kind::ConfiguredAwaiterAddress, family->configured};
        if (configured_awaiter_ref(module, token, 2)) return {Kind::ConfiguredAwaiterAddress, family->configured | 2};
        if (runtime_value(module, token, "ValueTaskAwaiter`1"))
            return {Kind::TaskAwaiterAddress, family->value_awaiter.token};
        if (runtime_value(module, token, "TaskAwaiter`1"))
            return {Kind::TaskAwaiterAddress, family->task_awaiter.token};
        return {};
    }
    if (!runtime_value(module, token, "TaskAwaiter`1")) return {};
    if (result.kind == E::Class && (result.type_token >> 24) == 1 &&
        runtime_type(module, result.type_token & mask, "Task", tasks)) return {Kind::TaskAwaiterAddress, 5};
    if (result.kind == E::SzArray && result.children.size() == 1 && result.children[0].kind == E::I4) {
        return {Kind::TaskAwaiterAddress, 4};
    }
    if (result.kind == E::GenericInst && result.children.size() == 2 && result.children[0].kind == E::Class &&
        result.children[1].kind == E::I4) {
        const auto ref = result.children[0].type_token;
        if ((ref >> 24) == 1 && runtime_type(module, ref & mask, "Task`1", tasks)) return {Kind::TaskAwaiterAddress, 2};
    }
    return {};
}

}  // namespace

Type async_builder_ref(const Module& module, uint32_t token) {
    if (runtime_value(module, token, "AsyncTaskMethodBuilder")) return {Kind::AsyncBuilder, 1};
    if (runtime_value(module, token, "AsyncValueTaskMethodBuilder")) return {Kind::AsyncBuilder, 3};
    if (runtime_value(module, token, "PoolingAsyncValueTaskMethodBuilder")) return {Kind::AsyncBuilder, 5};
    if (runtime_value(module, token, "AsyncVoidMethodBuilder")) return {Kind::AsyncBuilder, 6};
    return {};
}

Type configured_plain_type(const Module& module, uint32_t token) {
    if (runtime_value(module, token, "YieldAwaitable")) return yield_awaitable;
    if (configured_awaiter_ref(module, token, yield_awaiter.token)) return yield_awaiter;
    if (runtime_value(module, token, "ConfiguredTaskAwaitable")) return {Kind::ConfiguredTask, 1};
    if (runtime_value(module, token, "ConfiguredValueTaskAwaitable")) return {Kind::ConfiguredTask, 3};
    if (configured_awaiter_ref(module, token, 1)) return {Kind::ConfiguredAwaiter, 1};
    if (configured_awaiter_ref(module, token, 3)) return {Kind::ConfiguredAwaiter, 3};
    return {};
}

bool configured_awaiter_ref(const Module& module, uint32_t token, uint32_t shape) {
    const auto& t = module.tables;
    const auto row = token & mask;
    if ((token >> 24) != 1 || !row || row > t.count(1)) return false;
    const auto parent = t.get(1, row, 0);
    if (shape == yield_awaiter.token)
        return (parent & 3u) == 3 && t.string(t.get(1, row, 1)) == "YieldAwaiter" &&
               t.string(t.get(1, row, 2)).empty() && runtime_type(module, parent >> 2, "YieldAwaitable", compiler);
    constexpr const char* outer[] = {"ConfiguredTaskAwaitable`1", "ConfiguredTaskAwaitable",
                                     "ConfiguredValueTaskAwaitable`1", "ConfiguredValueTaskAwaitable"};
    const auto nested = shape & 2 ? "ConfiguredValueTaskAwaiter" : "ConfiguredTaskAwaiter";
    return shape < 4 && (parent & 3u) == 3 && t.string(t.get(1, row, 1)) == nested &&
           t.string(t.get(1, row, 2)).empty() && runtime_type(module, parent >> 2, outer[shape], compiler);
}

Type take_async_result(Shape& shape) {
    auto sig = shape;
    if (!sig.take({0x15})) return {};
    const bool value = sig.take({0x11});
    if (!value && !sig.take({0x12})) return {};
    if (!sig.runtime(value ? "ValueTask`1" : "Task`1", tasks)) return {};
    const auto* family = take_async_scalar(sig);
    if (!family) return {};
    shape.commit(sig);
    return value ? family->value : family->task;
}

Type async_type(Shape& shape, const Module& module) {
    if (!shape.take({0x15})) return {};
    if (shape.take({0x12})) {
        if (!shape.runtime("TaskCompletionSource`1", tasks)) return {};
        const auto* family = take_async_scalar(shape);
        return family ? family->source : Type{};
    }
    uint32_t ref = 0;
    if (!shape.take({0x11}) || !shape.type_ref(ref)) return {};
    const auto* family = take_async_scalar(shape);
    if (!family) return {};
    if (runtime_value(module, ref, "AsyncTaskMethodBuilder`1")) return family->task_builder;
    if (runtime_value(module, ref, "AsyncValueTaskMethodBuilder`1")) return family->value_builder;
    if (family == &async_i32 && runtime_value(module, ref, "PoolingAsyncValueTaskMethodBuilder`1"))
        return {Kind::AsyncBuilder, 4};
    if (runtime_value(module, ref, "ConfiguredTaskAwaitable`1"))
        return {Kind::ConfiguredTask, family->configured};
    if (configured_awaiter_ref(module, ref)) return {Kind::ConfiguredAwaiter, family->configured};
    if (runtime_value(module, ref, "ConfiguredValueTaskAwaitable`1"))
        return {Kind::ConfiguredTask, family->configured | 2};
    if (configured_awaiter_ref(module, ref, 2)) return {Kind::ConfiguredAwaiter, family->configured | 2};
    return {};
}

static bool bind_operation(const BindingRequest& request, Call& result, Type owner) {
    if (owner.kind == Kind::Void) return false;
    const auto bind = [&](AsyncOp op, Type output, std::initializer_list<Type> args = {}, bool instance = true) {
        result = {{output, args, instance}, owner, request.token,
                  op == AsyncOp::SourceCtor ? Builtin::AsyncSourceCtor : Builtin::AsyncOperation,
                  static_cast<uint32_t>(op)};
        return true;
    };
    auto sig = request.shape;
    const auto name = request.name;
    const auto* family = async_scalar(owner);
    if (owner.kind == Kind::ConfiguredAwaiter && (name == "OnCompleted" || name == "UnsafeOnCompleted")) {
        uint32_t action = 0;
        return sig.take({0x20, 1, 1, 0x12}) && sig.runtime("Action", "System", &action) && sig.end() &&
               bind(name == "OnCompleted" ? AsyncOp::Observe : AsyncOp::ObserveUnsafe,
                    {}, {{Kind::Delegate, action}});
    }
    if (owner == Type{Kind::TaskValue} && name == "Yield")
        return sig.take({0, 0, 0x11}) && sig.runtime("YieldAwaitable", compiler) && sig.end() &&
               bind(AsyncOp::Yield, yield_awaitable, {}, false);
    if (owner == yield_awaitable) {
        uint32_t ref = 0;
        return name == "GetAwaiter" && sig.take({0x20, 0, 0x11}) && sig.type_ref(ref) &&
               configured_awaiter_ref(request.module, ref, yield_awaiter.token) && sig.end() &&
               bind(AsyncOp::GetAwaiter, yield_awaiter);
    }
    if (owner == yield_awaiter && name == "GetResult")
        return sig.end({0x20, 0, 1}) && bind(AsyncOp::GetResult, {});
    if (owner.kind == Kind::TaskValue || owner.kind == Kind::ValueTaskInt) {
        if (name != "ConfigureAwait" || !sig.take({0x20, 1})) return false;
        const bool value = owner.kind == Kind::ValueTaskInt;
        const bool plain = value ? owner.token == 1 : owner.token == 0;
        const auto result_flag = family ? family->configured : 0u;
        const Type output{Kind::ConfiguredTask, result_flag | (value ? 2u : 0u) | (plain ? 1u : 0u)};
        if (plain) {
            if (!sig.take({0x11}) ||
                !sig.runtime(value ? "ConfiguredValueTaskAwaitable" : "ConfiguredTaskAwaitable", compiler)) return false;
        } else if (!sig.take({0x15, 0x11}) ||
                   !sig.runtime(value ? "ConfiguredValueTaskAwaitable`1" : "ConfiguredTaskAwaitable`1", compiler) ||
                   !sig.take({1, 0x13, 0})) return false;
        if (sig.end({2})) return bind(AsyncOp::ConfigureAwait, output, {integer});
        return !value && sig.take({0x11}) && sig.runtime("ConfigureAwaitOptions", tasks) &&
               sig.end() && bind(AsyncOp::ConfigureOptions, output, {integer});
    }
    if (owner.kind == Kind::ConfiguredTask) {
        uint32_t ref = 0;
        const bool plain = (owner.token & 1) != 0;
        if (name != "GetAwaiter" || !sig.take({0x20, 0}) || (!plain && !sig.take({0x15}))) return false;
        return sig.take({0x11}) && sig.type_ref(ref) &&
               configured_awaiter_ref(request.module, ref, owner.token & 3u) &&
               (plain ? sig.end() : sig.end({1, 0x13, 0})) &&
               bind(AsyncOp::GetAwaiter, {Kind::ConfiguredAwaiter, owner.token});
    }
    if (owner.kind == Kind::ConfiguredAwaiter) {
        if (name == "get_IsCompleted" && sig.end({0x20, 0, 2})) return bind(AsyncOp::IsCompleted, integer);
        if (name != "GetResult") return false;
        if (owner.token & 1) return sig.end({0x20, 0, 1}) && bind(AsyncOp::GetResult, {});
        const auto* shape = configured_scalar(owner.token);
        return shape && sig.end({0x20, 0, 0x13, 0}) && bind(AsyncOp::GetResult, shape->payload);
    }
    const bool builder = owner.kind == Kind::AsyncBuilder;
    const bool nongeneric = builder ? async_builder_void(owner) : owner.token == 1;
    if (!builder && (owner.kind != Kind::TaskSource || (!nongeneric && !family))) return false;
    if (name == "get_Task") {
        if (owner.token == 6) return false;
        if (builder && async_builder_result(owner).kind == Kind::ValueTaskInt) {
            if (nongeneric)
                return sig.take({0x20, 0, 0x11}) && sig.runtime("ValueTask", tasks) && sig.end() &&
                       bind(AsyncOp::BuilderTask, async_builder_result(owner));
            return sig.take({0x20, 0, 0x15, 0x11}) && sig.runtime("ValueTask`1", tasks) &&
                   sig.end({1, 0x13, 0}) && bind(AsyncOp::BuilderTask, async_builder_result(owner));
        }
        if (nongeneric) {
            return sig.take({0x20, 0, 0x12}) && sig.runtime("Task", tasks) && sig.end() &&
                   bind(builder ? AsyncOp::BuilderTask : AsyncOp::SourceTask, {Kind::TaskValue});
        }
        return sig.take({0x20, 0, 0x15, 0x12}) && sig.runtime("Task`1", tasks) && sig.end({1, 0x13, 0}) &&
               bind(builder ? AsyncOp::BuilderTask : AsyncOp::SourceTask,
                    builder ? async_builder_result(owner) : family->task);
    }
    if (builder && name == "Create") {
        constexpr const char* builders[] = {
            "AsyncTaskMethodBuilder`1", "AsyncTaskMethodBuilder",
            "AsyncValueTaskMethodBuilder`1", "AsyncValueTaskMethodBuilder",
            "PoolingAsyncValueTaskMethodBuilder`1", "PoolingAsyncValueTaskMethodBuilder", "AsyncVoidMethodBuilder",
            "AsyncTaskMethodBuilder`1", "AsyncValueTaskMethodBuilder`1"
        };
        if (nongeneric) {
            return sig.take({0, 0, 0x11}) && sig.runtime(builders[owner.token], compiler) && sig.end() &&
                   bind(AsyncOp::Create, owner, {}, false);
        }
        const auto* generic = family ? (owner == family->value_builder ? "AsyncValueTaskMethodBuilder`1" :
                                       "AsyncTaskMethodBuilder`1") : builders[owner.token];
        return sig.take({0, 0, 0x15, 0x11}) && sig.runtime(generic, compiler) &&
               sig.end({1, 0x13, 0}) && bind(AsyncOp::Create, owner, {}, false);
    }
    if (!builder && name == ".ctor") {
        if (sig.end({0x20, 0, 1})) return bind(AsyncOp::SourceCtor, {});
        if (sig.end({0x20, 1, 1, 0x1c})) return bind(AsyncOp::SourceCtor, {}, {{Kind::Object}});
        const bool state = sig.take({0x20, 2, 1, 0x1c});
        if ((!state && !sig.take({0x20, 1, 1})) || !sig.take({0x11}) ||
            !sig.runtime("TaskCreationOptions", tasks) || !sig.end()) return false;
        return state ? bind(AsyncOp::SourceCtor, {}, {{Kind::Object}, integer})
                     : bind(AsyncOp::SourceCtor, {}, {integer});
    }
    if (!builder && name == "SetCanceled" && sig.end({0x20, 0, 1})) return bind(AsyncOp::SetCanceled, {});
    if (!builder && name == "TrySetCanceled" && sig.end({0x20, 0, 2})) return bind(AsyncOp::TrySetCanceled, integer);
    if (!builder && (name == "SetCanceled" || name == "TrySetCanceled")) {
        const bool attempt = name == "TrySetCanceled";
        return sig.take({0x20, 1, static_cast<uint8_t>(attempt ? 2 : 1), 0x11}) &&
               sig.runtime("CancellationToken", "System.Threading") && sig.end() &&
               bind(attempt ? AsyncOp::TrySetCanceled : AsyncOp::SetCanceled,
                    attempt ? integer : Type{}, {{Kind::CancelToken}});
    }
    if (!builder && (name == "SetFromTask" || name == "TrySetFromTask")) {
        const bool attempt = name == "TrySetFromTask";
        if (!sig.take({0x20, 1, static_cast<uint8_t>(attempt ? 2 : 1)})) return false;
        if (nongeneric) {
            if (!sig.take({0x12}) || !sig.runtime("Task", tasks) || !sig.end()) return false;
        } else if (!sig.take({0x15, 0x12}) || !sig.runtime("Task`1", tasks) ||
                   !sig.end({1, 0x13, 0})) return false;
        return bind(attempt ? AsyncOp::TrySetFromTask : AsyncOp::SetFromTask,
                    attempt ? integer : Type{}, {nongeneric ? Type{Kind::TaskValue} : family->task});
    }
    if (nongeneric && name == "SetResult") {
        return sig.end({0x20, 0, 1}) && bind(builder ? AsyncOp::BuilderSetResult : AsyncOp::SetResult, {});
    }
    if (nongeneric && name == "TrySetResult") {
        return !builder && sig.end({0x20, 0, 2}) && bind(AsyncOp::TrySetResult, integer);
    }
    if (name == "SetResult" && sig.end({0x20, 1, 1, 0x13, 0})) {
        return bind(builder ? AsyncOp::BuilderSetResult : AsyncOp::SetResult, {}, {family ? family->payload : integer});
    }
    if (!builder && name == "TrySetResult" && sig.end({0x20, 1, 2, 0x13, 0})) {
        return family && bind(AsyncOp::TrySetResult, integer, {family->payload});
    }
    const bool attempt = !builder && name == "TrySetException";
    if (!builder && (attempt || name == "SetException")) {
        auto collection = sig;
        // Only concrete Exception[] reaches this lowered IEnumerable overload.
        if (collection.take({0x20, 1, static_cast<uint8_t>(attempt ? 2 : 1), 0x15, 0x12}) &&
            collection.runtime("IEnumerable`1", "System.Collections.Generic") &&
            collection.take({1, 0x12}) && collection.runtime("Exception") && collection.end()) {
            return bind(attempt ? AsyncOp::TrySetExceptions : AsyncOp::SetExceptions,
                        attempt ? integer : Type{}, {{Kind::ExceptionArray}});
        }
    }
    uint32_t ref = 0;
    if ((name == "SetException" || attempt) && sig.take({0x20, 1, static_cast<uint8_t>(attempt ? 2 : 1), 0x12}) &&
        sig.runtime("Exception", "System", &ref) && sig.end()) {
        const auto op = builder ? AsyncOp::BuilderSetException : attempt ? AsyncOp::TrySetException : AsyncOp::SetException;
        return bind(op, attempt ? integer : Type{}, {{Kind::Exception, ref}});
    }
    return false;
}

bool bind_async_operation(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity) return false;
    const auto owner = request.runtime_owner("TaskCompletionSource", tasks)
        ? Type{Kind::TaskSource, 1} : owner_type(request.module, request.parent);
    return bind_operation(request, result, owner);
}

static Type projected_owner(const Module& module, uint32_t parent, uint32_t key, bool kickoff) {
    const auto* arg = closed_async::family(key);
    const auto row = parent >> 3;
    if (!arg || (parent & 7u) != 4 || !row || row > module.tables.count(27)) return {};
    Shape sig(module, module.tables.blob(module.tables.get(27, row, 0)));
    const uint8_t var = kickoff ? 0x1e : 0x13;
    auto task = sig;
    if (!kickoff && closed_async::take_task(task, *arg, var) == arg->task && task.end()) return arg->task;
    uint32_t ref = 0;
    if (!sig.take({0x15, 0x11}) || !sig.type_ref(ref) || !sig.end({1, var, 0})) return {};
    if (runtime_value(module, ref, "AsyncTaskMethodBuilder`1")) return arg->task_builder;
    if (runtime_value(module, ref, "AsyncValueTaskMethodBuilder`1")) return arg->value_builder;
    if (!kickoff && runtime_value(module, ref, "TaskAwaiter`1")) return arg->task_awaiter;
    return {};
}

static bool bind_transition(const Module& module, uint32_t token, Call& result, uint32_t key) {
    const auto& t = module.tables;
    const auto index = token & mask;
    if ((token >> 24) != 0x2b || !index || index > t.count(43)) return false;
    const auto target = t.get(43, index, 0);
    const auto row = target >> 1;
    if (!(target & 1) || !row || row > t.count(10)) return false;
    const auto name = t.string(t.get(10, row, 1));
    const bool start = name == "Start";
    if (!start && name != "AwaitUnsafeOnCompleted" && name != "AwaitOnCompleted") return false;
    const auto parent = t.get(10, row, 0);
    const auto owner = key ? projected_owner(module, parent, key, start) : owner_type(module, parent);
    if (owner.kind != Kind::AsyncBuilder) return false;
    const Shape sig(module, t.blob(t.get(10, row, 2)));
    if (start ? !sig.end({0x30, 1, 1, 1, 0x10, 0x1e, 0}) :
                !sig.end({0x30, 2, 2, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 1})) return false;
    const metadata::GenericScope scope{key && !start ? 1u : 0u, key && start ? 1u : 0u};
    auto spec = metadata::read_method_spec(module.pe, t, token, scope);
    if (spec.arguments.size() != (start ? 1u : 2u)) return false;
    const auto& machine = spec.arguments.back();
    using Element = metadata::ElementType;
    if (key) {
        const auto& args = machine.children;
        if (machine.kind != Element::GenericInst || args.size() != 2 || args[0].kind != Element::ValueType ||
            args[0].type_token != closed_async::definition(key) || args[1].variable ||
            args[1].kind != (start ? Element::MethodVar : Element::Var))
            throw metadata::ParseError{3, 0, "mismatched closed async transition"};
        if (!start) {
            auto& awaiter = spec.arguments.front();
            if (awaiter.kind == Element::GenericInst && awaiter.children.size() == 2 &&
                awaiter.children[1].kind == Element::Var && !awaiter.children[1].variable)
                awaiter.children[1].kind = static_cast<Element>(closed_async::family(key)->element);
        }
    } else {
        key = machine.type_token;
        if (key >> 24 != 2 || machine.kind != (async_machine_class(module, key)
            ? Element::Class : Element::ValueType)) return false;
    }
    if (async_machine_builder(module, key) != owner) return false;
    const auto field = async_machine_awaiter(module, key);
    if (field.kind == Kind::Void) return false;
    Signature signature{{}, {}, true};
    if (!start) {
        const auto awaiter = awaiter_address(module, spec.arguments.front());
        const Type value{awaiter.kind == Kind::ConfiguredAwaiterAddress ? Kind::ConfiguredAwaiter : Kind::TaskAwaiter,
                         awaiter.token};
        if (awaiter.kind == Kind::Void || !async_machine_has_awaiter(module, key, value)) return false;
        signature.parameters.push_back(awaiter);
    }
    signature.parameters.push_back({Kind::AsyncMachineAddress, key});
    result = {signature, owner, token, Builtin::AsyncOperation,
              static_cast<uint32_t>(start ? AsyncOp::Start : AsyncOp::AwaitUnsafeOnCompleted)};
    return true;
}

bool bind_async_call(const Module& module, uint32_t token, Call& result) {
    return bind_transition(module, token, result, 0);
}

bool closed_async::bind_call(const Module& module, const Function& fn, uint32_t token, Call& result) {
    if (token >> 24 != 43 && token >> 24 != 10) return false;
    const auto key = scope(module, fn);
    if (!key) return false;
    if (token >> 24 == 43) return bind_transition(module, token, result, key);
    const auto& t = module.tables;
    const auto row = token & mask;
    if (!row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    const auto type = projected_owner(module, parent, key, !fn.signature.instance);
    if (type.kind == Kind::Void) return false;
    const auto name = t.string(t.get(10, row, 1));
    const BindingRequest request{module, token, fn.method->token, parent, name,
                                 Shape(module, t.blob(t.get(10, row, 2))), false, false};
    if (type.kind == Kind::AsyncBuilder && type == async_machine_builder(module, key))
        return bind_operation(request, result, type);
    if ((type.kind == Kind::TaskValue && name == "GetAwaiter") ||
        (type.kind == Kind::TaskAwaiter && (name == "GetResult" || name == "get_IsCompleted")))
        return bind_task_owner(request, result, type);
    return false;
}

}  // namespace novaclr::vm::typed
