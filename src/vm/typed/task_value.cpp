#include "vm/typed/async_closed.h"
#include "vm/typed/task_value.h"
#include "vm/typed/storage.h"
#include "vm/typed/delegate_bind.h"
#include "interp/arithmetic.h"

#include <algorithm>
#include <atomic>
#include <utility>

namespace novaclr::vm::typed {
namespace {
constexpr std::string_view tasks = "System.Threading.Tasks";
constexpr std::string_view compiler = "System.Runtime.CompilerServices";
constexpr Type integer{Kind::I32};
constexpr Type task{Kind::TaskValue};
constexpr Type clock_service{Kind::TaskService, 1};
constexpr Type scheduler{Kind::TaskService, 2};
constexpr Type scheduler_pair{Kind::TaskService, 11};
constexpr Type unobserved_event{Kind::TaskService, 12};
constexpr Type factory{Kind::TaskService, 3};
constexpr Type int_factory{Kind::TaskService, 4};
constexpr Type task_int = async_i32.task;
constexpr Type nested{Kind::TaskValue, 2};
constexpr Type nested_plain{Kind::TaskValue, 4};
constexpr Type value_task = async_i32.value;
constexpr Type plain_value{Kind::ValueTaskInt, 1};
constexpr Type plain_awaiter{Kind::TaskAwaiter, 6};

bool generic_task(Shape& cursor) {
    return cursor.take({0x15, 0x12}) && cursor.runtime("Task`1", tasks) && cursor.take({1});
}

bool task_parameter(Shape& cursor) {
    return generic_task(cursor) && cursor.take({0x1e, 0});
}

bool task_reference(Shape& cursor) {
    return cursor.take({0x12}) && cursor.runtime("Task", tasks);
}

// The IEnumerable overloads are lowered only for actual SZARRAY operands.
// This preserves the same snapshot semantics without bypassing user iterators.
bool task_collection(Shape shape, bool plain) {
    if (!shape.take({0x1d}) &&
        (!shape.take({0x15, 0x12}) || !shape.runtime("IEnumerable`1", "System.Collections.Generic") ||
         !shape.take({1}))) return false;
    return (plain ? task_reference(shape) : task_parameter(shape)) && shape.end();
}

// Distinguish the exact timeout and cancellation-token signatures. A trailing
// modifier, an unknown TypeRef or an invalid argument count must fail binding.
bool wait_arguments(Shape& shape, size_t count, bool allow_integer, bool allow_token,
                    bool allow_span_token, std::vector<Type>& args) {
    if (count == 0) return shape.end();
    if (allow_integer && shape.take({8})) {
        args.push_back(integer);
    } else {
        if (!shape.take({0x11})) return false;
        if (shape.runtime("TimeSpan")) {
            if (count > 1 && !allow_span_token) return false;
            args.push_back({Kind::TimeSpan});
        } else {
            if (!allow_token || count != 1 || !shape.runtime("CancellationToken", "System.Threading")) {
                return false;
            }
            args.push_back({Kind::CancelToken});
        }
    }
    if (count == 2) {
        if (!shape.take({0x11}) || !shape.runtime("CancellationToken", "System.Threading")) return false;
        args.push_back({Kind::CancelToken});
    }
    return count <= 2 && shape.end();
}

bool provider_arguments(Shape shape, bool token, std::vector<Type>& args) {
    if (!shape.take({0x11}) || !shape.runtime("TimeSpan") || !shape.take({0x12}) ||
        !shape.runtime("TimeProvider")) return false;
    if (token && (!shape.take({0x11}) || !shape.runtime("CancellationToken", "System.Threading"))) return false;
    if (!shape.end()) return false;
    args = {{Kind::TimeSpan}, clock_service};
    if (token) args.push_back({Kind::CancelToken});
    return true;
}

Type constructed_type(Shape shape) {
    auto service = shape;
    if (service.take({0x15, 0x12}) && service.runtime("TaskFactory`1", tasks) && service.end({1, 8}))
        return int_factory;
    auto cursor = shape;
    if (generic_task(cursor)) {
        if (const auto* family = async_scalar_tail(cursor)) return family->task;
        if (cursor.end({0x1d, 8})) return {Kind::TaskValue, 3};
        auto plain = cursor;
        if (task_reference(plain) && plain.end()) return nested_plain;
        if (generic_task(cursor) && cursor.end({8})) return nested;
        return {};
    }
    if (!shape.take({0x15, 0x11})) return {};
    auto awaiter = shape;
    if (awaiter.runtime("TaskAwaiter`1", compiler) && awaiter.take({1})) {
        if (const auto* family = async_scalar_tail(awaiter)) return family->task_awaiter;
        if (awaiter.end({0x1d, 8})) return {Kind::TaskAwaiter, 4};
        auto plain = awaiter;
        if (task_reference(plain) && plain.end()) return {Kind::TaskAwaiter, 5};
        if (generic_task(awaiter) && awaiter.end({8})) return {Kind::TaskAwaiter, 2};
        return {};
    }
    auto value = shape;
    if (value.runtime("ValueTask`1", tasks) && value.take({1})) {
        if (const auto* family = async_scalar_tail(value)) return family->value;
    }
    if (shape.runtime("ValueTaskAwaiter`1", compiler) && shape.take({1})) {
        if (const auto* family = async_scalar_tail(shape)) return family->value_awaiter;
    }
    return {};
}

Type owner_type(const BindingRequest& request) {
    if (request.runtime_owner("Task", tasks)) return task;
    if (request.runtime_owner("TimeProvider")) return clock_service;
    if (request.runtime_owner("TaskScheduler", tasks)) return scheduler;
    if (request.runtime_owner("ConcurrentExclusiveSchedulerPair", tasks)) return scheduler_pair;
    if (request.runtime_owner("UnobservedTaskExceptionEventArgs", tasks)) return unobserved_event;
    if (request.runtime_owner("TaskFactory", tasks)) return factory;

    if (request.runtime_owner("ValueTask", tasks)) return plain_value;
    if (request.runtime_owner("ValueTaskAwaiter", compiler)) return plain_awaiter;
    if (request.runtime_owner("TaskAwaiter", compiler)) return {Kind::TaskAwaiter};
    const auto rid = request.parent >> 3;
    const auto& t = request.module.tables;
    if ((request.parent & 7u) != 4 || !rid || rid > t.count(27)) return {};
    return constructed_type(Shape(request.module, t.blob(t.get(27, rid, 0))));
}

#include "vm/typed/task_work_bind.inc"
#include "vm/typed/task_each_bind.inc"
#include "vm/typed/task_adapter_bind.inc"
#include "vm/typed/task_apm_bind.inc"
}  // namespace

bool task_each_dispose(const Module& module, const Call& call, Type actual) {
    if (actual.kind != Kind::TaskService || (actual.token != 9 && actual.token != 10)) return false;
    if (call.builtin == Builtin::TaskValue) return call.id == static_cast<uint32_t>(TaskOp::EachDispose);
    // IAsyncDisposable is shared with LINQ enumerators. Check the actual
    // MemberRef before accepting an alternate interface implementation.
    if (call.builtin != Builtin::LinqArray || call.method >> 24 != 10 || !call.signature.instance ||
        !call.signature.parameters.empty() || call.signature.result != Type{Kind::ValueTaskInt, 1}) return false;
    const auto row = call.method & 0xffffffu;
    const auto& tables = module.tables;
    if (!row || row > tables.count(10) || tables.string(tables.get(10, row, 1)) != "DisposeAsync") return false;
    const auto owner = tables.get(10, row, 0);
    return (owner & 7u) == 1 && runtime_type(module, owner >> 3, "IAsyncDisposable");
}

bool bind_task_value(const BindingRequest& request, Call& result) {
    if (bind_task_each(request, result) || bind_task_adapter(request, result)) return true;
    return closed_async::bind_task_owner(request, result, {});
}

bool closed_async::bind_task_owner(const BindingRequest& request, Call& result, Type projection) {
    const bool value_factory = request.instantiated && request.runtime_owner("ValueTask", tasks);
    const bool unwrap = request.name == "Unwrap" && request.runtime_owner("TaskExtensions", tasks);
    const bool source = request.runtime_owner("CancellationTokenSource", "System.Threading");
    const auto owner = projection.kind != Kind::Void ? projection :
                       request.runtime_owner("IAsyncResult") ? apm_result :
                       request.runtime_owner("AsyncCallback") ? apm_callback :
                       unwrap ? task : source ? Type{Kind::CancelSource} :
                       value_factory ? value_task : owner_type(request);
    if (owner.kind == Kind::Void) return false;
    const auto name = request.name;
    const auto bind = [&](TaskOp op, Type output, std::vector<Type> args = {}, bool instance = true) {
        result = {{output, std::move(args), instance}, owner, request.token,
                  op == TaskOp::ValueCtor ? Builtin::TaskValueCtor : Builtin::TaskValue,
                  static_cast<uint32_t>(op)};
        return true;
    };
    auto shape = request.shape;
    if ((owner == apm_result || owner == apm_callback || name == "FromAsync" || name == "Run") &&
        bind_apm_call(request, owner, result)) return true;
    if ((owner == task || owner == task_int) && (name == ".ctor" || name == "Run" || name == "ContinueWith"))
        return bind_task_work(request, owner, result);
    if ((owner == factory || owner == int_factory) && name == "StartNew")
        return bind_task_work(request, owner, result);
    if ((owner == factory || owner == int_factory) && (name == "ContinueWhenAny" || name == "ContinueWhenAll"))
        return bind_factory_join(request, owner, result);
    if (owner == task && name == "get_CurrentId" && !request.instantiated && !request.method_arity) {
        return shape.take({0, 0, 0x15, 0x11}) && shape.runtime("Nullable`1") && shape.end({1, 8}) &&
               bind(TaskOp::CurrentId, {Kind::NullableInt}, {}, false);
    }
    if (owner.kind == Kind::TaskService) {
        if (request.method_arity || request.instantiated) return false;
        if (owner == clock_service) {
            return name == "get_System" && shape.take({0, 0, 0x12}) && shape.runtime("TimeProvider") &&
                   shape.end() && bind(TaskOp::Service, owner, {}, false);
        }
        if (owner == scheduler) {
            if (name == "get_MaximumConcurrencyLevel" && shape.end({0x20, 0, 8}))
                return bind(TaskOp::SchedulerLimit, integer);
            if (name == "get_Id" && shape.end({0x20, 0, 8})) return bind(TaskOp::SchedulerId, integer);
            if (!shape.take({0, 0, 0x12}) || !shape.runtime("TaskScheduler", tasks) || !shape.end()) return false;
            if (name == "FromCurrentSynchronizationContext") return bind(TaskOp::SchedulerContext, owner, {}, false);
            if (name == "get_Current") return bind(TaskOp::SchedulerCurrent, owner, {}, false);
            return name == "get_Default" && bind(TaskOp::Service, owner, {}, false);
        }
        if (owner == scheduler_pair) {
            if (!shape.take({0x20})) return false;
            if (name == ".ctor") {
                if (shape.end({0, 1})) return bind(TaskOp::PairCtor, {});
                const uint8_t count = shape.take({1}) ? 1 : shape.take({2}) ? 2 : shape.take({3}) ? 3 : 0;
                if (!count || !shape.take({1, 0x12}) || !shape.runtime("TaskScheduler", tasks)) return false;
                std::vector<Type> args{scheduler};
                for (uint8_t i = 1; i < count; ++i) {
                    if (!shape.take({8})) return false;
                    args.push_back(integer);
                }
                return shape.end() && bind(TaskOp::PairCtor, {}, std::move(args));
            }
            if (name == "Complete") return shape.end({0, 1}) && bind(TaskOp::PairComplete, {});
            if (!shape.take({0})) return false;
            if (name == "get_Completion")
                return task_reference(shape) && shape.end() && bind(TaskOp::PairCompletion, task);
            if (!shape.take({0x12}) || !shape.runtime("TaskScheduler", tasks) || !shape.end()) return false;
            if (name == "get_ConcurrentScheduler") return bind(TaskOp::PairConcurrent, scheduler);
            return name == "get_ExclusiveScheduler" && bind(TaskOp::PairExclusive, scheduler);
        }
        if (owner == unobserved_event) {
            uint32_t token = 0;
            if (name == ".ctor")
                return shape.take({0x20, 1, 1, 0x12}) && shape.runtime("AggregateException", "System", &token) &&
                       shape.end() && bind(TaskOp::EventCtor, {}, {{Kind::Exception, token}});
            if (name == "get_Exception")
                return shape.take({0x20, 0, 0x12}) && shape.runtime("AggregateException", "System", &token) &&
                       shape.end() && bind(TaskOp::EventException, {Kind::Exception, token});
            if (name == "get_Observed") return shape.end({0x20, 0, 2}) && bind(TaskOp::EventObserved, integer);
            return name == "SetObserved" && shape.end({0x20, 0, 1}) && bind(TaskOp::EventObserve, {});
        }
        if (owner != factory && owner != int_factory) return false;
        if (name == ".ctor") {
            if (!shape.take({0x20})) return false;
            if (shape.end({0, 1})) return bind(TaskOp::FactoryCtor, {});
            if (shape.take({1, 1})) {
                if (shape.take({0x12})) return shape.runtime("TaskScheduler", tasks) && shape.end() &&
                    bind(TaskOp::FactoryCtor, {}, {scheduler});
                return shape.take({0x11}) && shape.runtime("CancellationToken", "System.Threading") &&
                       shape.end() && bind(TaskOp::FactoryCtor, {}, {{Kind::CancelToken}});
            }
            const bool full = shape.take({4, 1});
            if (full ? !shape.take({0x11}) || !shape.runtime("CancellationToken", "System.Threading")
                     : !shape.take({2, 1})) return false;
            if (!shape.take({0x11}) || !shape.runtime("TaskCreationOptions", tasks) ||
                !shape.take({0x11}) || !shape.runtime("TaskContinuationOptions", tasks)) return false;
            if (!full) return shape.end() && bind(TaskOp::FactoryCtor, {}, {integer, integer});
            return shape.take({0x12}) && shape.runtime("TaskScheduler", tasks) && shape.end() &&
                   bind(TaskOp::FactoryCtor, {}, {{Kind::CancelToken}, integer, integer, scheduler});
        }
        if (name == "get_Scheduler") return shape.take({0x20, 0, 0x12}) &&
            shape.runtime("TaskScheduler", tasks) && shape.end() && bind(TaskOp::FactoryScheduler, scheduler);
        if (!shape.take({0x20, 0, 0x11})) return false;
        if (name == "get_CancellationToken") return shape.runtime("CancellationToken", "System.Threading") &&
            shape.end() && bind(TaskOp::FactoryToken, {Kind::CancelToken});
        if (name == "get_CreationOptions") return shape.runtime("TaskCreationOptions", tasks) &&
            shape.end() && bind(TaskOp::FactoryCreation, integer);
        return name == "get_ContinuationOptions" && shape.runtime("TaskContinuationOptions", tasks) &&
               shape.end() && bind(TaskOp::FactoryContinuation, integer);
    }
    if (unwrap) {
        if (!request.instantiated) {
            return !request.method_arity && shape.take({0, 1}) && task_reference(shape) &&
                   generic_task(shape) && task_reference(shape) && shape.end() &&
                   bind(TaskOp::Unwrap, task, {nested_plain}, false);
        }
        return request.method_arity == 1 && request.method_argument_tag == 8 &&
               shape.take({0x10, 1, 1}) && task_parameter(shape) && generic_task(shape) &&
               task_parameter(shape) && shape.end() && bind(TaskOp::Unwrap, task_int, {nested}, false);
    }
    if (source) {
        if (request.instantiated || request.method_arity) return false;
        if (name == "CancelAsync") {
            return shape.take({0x20, 0}) && task_reference(shape) && shape.end() &&
                   bind(TaskOp::CancelAsync, task);
        }
        if (name != "CancelAfter" || !shape.take({0x20, 1, 1})) return false;
        if (shape.end({8})) return bind(TaskOp::CancelAfter, {}, {integer});
        return shape.take({0x11}) && shape.runtime("TimeSpan") && shape.end() &&
               bind(TaskOp::CancelAfter, {}, {{Kind::TimeSpan}});
    }
    if (request.instantiated) {
        if (request.method_arity != 1 || request.method_argument_tag != 8) return false;
        if (value_factory) {
            if (!shape.take({0x10, 1, 1, 0x15, 0x11}) || !shape.runtime("ValueTask`1", tasks) ||
                !shape.take({1, 0x1e, 0})) return false;
            if (name == "FromResult") {
                return shape.end({0x1e, 0}) && bind(TaskOp::ValueFromResult, value_task, {integer}, false);
            }
            if (name == "FromCanceled") {
                return shape.take({0x11}) && shape.runtime("CancellationToken", "System.Threading") &&
                       shape.end() && bind(TaskOp::ValueFromCanceled, value_task, {{Kind::CancelToken}}, false);
            }
            uint32_t token = 0;
            return name == "FromException" && shape.take({0x12}) &&
                   shape.runtime("Exception", "System", &token) && shape.end() &&
                   bind(TaskOp::ValueFromException, value_task, {{Kind::Exception, token}}, false);
        }
        if (owner != task) return false;
        if (name == "WhenAll") {
            if (!shape.take({0x10, 1, 1}) || !generic_task(shape) || !shape.take({0x1d, 0x1e, 0})) return false;
            if (task_collection(shape, false)) {
                return bind(TaskOp::WhenAll, {Kind::TaskValue, 3}, {{Kind::TaskArray}}, false);
            }
            return shape.take({0x15, 0x11}) && shape.runtime("ReadOnlySpan`1") && shape.take({1}) &&
                   task_parameter(shape) && shape.end() &&
                   bind(TaskOp::WhenAllSpan, {Kind::TaskValue, 3}, {{Kind::TaskSpan}}, false);
        }
        if (name == "WhenAny") {
            if (!shape.take({0x10, 1})) return false;
            const bool pair = shape.take({2});
            if ((!pair && !shape.take({1})) || !generic_task(shape) || !task_parameter(shape)) return false;
            if (pair) {
                return task_parameter(shape) && task_parameter(shape) && shape.end() &&
                       bind(TaskOp::WhenAny, nested, {task_int, task_int}, false);
            }
            if (task_collection(shape, false)) {
                return bind(TaskOp::WhenAnyArray, nested, {{Kind::TaskArray}}, false);
            }
            return shape.take({0x15, 0x11}) && shape.runtime("ReadOnlySpan`1") && shape.take({1}) &&
                   task_parameter(shape) && shape.end() &&
                   bind(TaskOp::WhenAnySpan, nested, {{Kind::TaskSpan}}, false);
        }
        if (!shape.take({0x10, 1, 1}) || !task_parameter(shape)) return false;
        if (name == "FromResult" && shape.end({0x1e, 0})) return bind(TaskOp::FromResult, task_int, {integer}, false);
        uint32_t exception = 0;
        return name == "FromException" && shape.take({0x12}) && shape.runtime("Exception", "System", &exception) &&
               shape.end() && bind(TaskOp::FromException, task_int, {{Kind::Exception, exception}}, false);
    }
    if (request.method_arity) return false;
    if (name == "get_Factory" && (owner == task || owner == task_int)) {
        if (owner == task) return shape.take({0, 0, 0x12}) && shape.runtime("TaskFactory", tasks) &&
            shape.end() && bind(TaskOp::Service, factory, {}, false);
        return shape.take({0, 0, 0x15, 0x12}) && shape.runtime("TaskFactory`1", tasks) &&
               shape.end({1, 0x13, 0}) && bind(TaskOp::Service, int_factory, {}, false);
    }
    if (owner == task && (name == "RunSynchronously" || name == "Start") &&
        request.shape.remaining() > 3) {
        return shape.take({0x20, 1, 1, 0x12}) && shape.runtime("TaskScheduler", tasks) &&
               shape.end() && bind(name == "Start" ? TaskOp::Start : TaskOp::RunSynchronously, {}, {scheduler});
    }
    if (owner.kind == Kind::TaskValue && name == "WaitAsync") {
        if (!shape.take({0x20})) return false;
        const bool triple = shape.take({3});
        const bool pair = !triple && shape.take({2});
        if (!triple && !pair && !shape.take({1})) return false;
        if (owner.token) {
            if (!generic_task(shape) || !shape.take({0x13, 0})) return false;
        } else if (!task_reference(shape)) return false;
        std::vector<Type> args;
        if ((triple || pair) && provider_arguments(shape, triple, args))
            return bind(TaskOp::WaitAsync, owner, std::move(args));
        return !triple && wait_arguments(shape, pair ? 2 : 1, false, true, true, args) &&
               bind(TaskOp::WaitAsync, owner, std::move(args));
    }
    if (owner == task) {
        if (name == "Delay") {
            if (!shape.take({0})) return false;
            const bool triple = shape.take({3});
            const bool pair = !triple && shape.take({2});
            if ((!triple && !pair && !shape.take({1})) || !task_reference(shape)) return false;
            std::vector<Type> args;
            if ((triple || pair) && provider_arguments(shape, triple, args))
                return bind(TaskOp::Delay, task, std::move(args), false);
            return !triple && wait_arguments(shape, pair ? 2 : 1, true, false, true, args) &&
                   bind(TaskOp::Delay, task, std::move(args), false);
        }
        if (name == "WaitAll" || name == "WaitAny") {
            const bool race = name == "WaitAny";
            if (!shape.take({0})) return false;
            const size_t count = shape.take({1}) ? 1 : shape.take({2}) ? 2 : shape.take({3}) ? 3 : 0;
            if (!count) return false;
            const bool returns_void = !race && shape.take({1});
            if (!returns_void && !shape.take({static_cast<uint8_t>(race ? 8 : 2)})) return false;
            auto array = shape;
            if (array.take({0x1d}) && task_reference(array)) {
                std::vector<Type> args{{Kind::TaskArray, 1}};
                if (!wait_arguments(array, count - 1, true, true, false, args)) return false;
                const bool no_timeout = args.size() == 1 || args[1].kind == Kind::CancelToken;
                if (!race && no_timeout != returns_void) return false;
                return bind(race ? TaskOp::WaitAny : TaskOp::WaitAll, returns_void ? Type{} : integer,
                            std::move(args), false);
            }
            if (!returns_void || !shape.take({0x15})) return false;
            if (count == 1) {
                return shape.take({0x11}) && shape.runtime("ReadOnlySpan`1") && shape.take({1}) &&
                       task_reference(shape) && shape.end() &&
                       bind(TaskOp::WaitAll, {}, {{Kind::TaskSpan, 1}}, false);
            }
            // As in WhenAll, the verifier only admits actual Task[] operands.
            return count == 2 && shape.take({0x12}) &&
                   shape.runtime("IEnumerable`1", "System.Collections.Generic") && shape.take({1}) &&
                   task_reference(shape) && shape.take({0x11}) &&
                   shape.runtime("CancellationToken", "System.Threading") && shape.end() &&
                   bind(TaskOp::WaitAll, {}, {{Kind::TaskArray, 1}, {Kind::CancelToken}}, false);
        }
        if (name == "get_AsyncState" && shape.end({0x20, 0, 0x1c})) return bind(TaskOp::State, {Kind::Object});
        if (name == "get_Id" && shape.end({0x20, 0, 8})) return bind(TaskOp::Id, integer);
        if (name == "get_CreationOptions") {
            return shape.take({0x20, 0, 0x11}) && shape.runtime("TaskCreationOptions", tasks) &&
                   shape.end() && bind(TaskOp::CreationOptions, integer);
        }
        if (name == "Dispose" && shape.end({0x20, 0, 1})) return bind(TaskOp::Dispose, {});
        if (name == "Start" && shape.end({0x20, 0, 1})) return bind(TaskOp::Start, {});
        if (name == "RunSynchronously" && shape.end({0x20, 0, 1})) return bind(TaskOp::RunSynchronously, {});
        if (name == "WhenAll" || name == "WhenAny") {
            const bool race = name == "WhenAny";
            if (!shape.take({0})) return false;
            const bool pair = race && shape.take({2});
            if ((!pair && !shape.take({1})) || (race && !generic_task(shape)) ||
                !task_reference(shape)) return false;
            if (pair) {
                return task_reference(shape) && task_reference(shape) && shape.end() &&
                       bind(TaskOp::WhenAny, nested_plain, {task, task}, false);
            }
            const auto output = race ? nested_plain : task;
            if (task_collection(shape, true)) {
                return bind(race ? TaskOp::WhenAnyArray : TaskOp::WhenAllVoid,
                            output, {{Kind::TaskArray, 1}}, false);
            }
            return shape.take({0x15, 0x11}) && shape.runtime("ReadOnlySpan`1") && shape.take({1}) &&
                   task_reference(shape) && shape.end() &&
                   bind(race ? TaskOp::WhenAnySpan : TaskOp::WhenAllVoidSpan,
                        output, {{Kind::TaskSpan, 1}}, false);
        }
        if (name == "get_CompletedTask") {
            return shape.take({0, 0, 0x12}) && shape.runtime("Task", tasks) && shape.end() &&
                   bind(TaskOp::Completed, task, {}, false);
        }
        if (name == "FromException") {
            uint32_t token = 0;
            return shape.take({0, 1, 0x12}) && shape.runtime("Task", tasks) && shape.take({0x12}) &&
                   shape.runtime("Exception", "System", &token) && shape.end() &&
                   bind(TaskOp::FromException, task, {{Kind::Exception, token}}, false);
        }
        if (name == "get_Exception") {
            uint32_t token = 0;
            return shape.take({0x20, 0, 0x12}) && shape.runtime("AggregateException", "System", &token) &&
                   shape.end() && bind(TaskOp::Error, {Kind::Exception, token});
        }
        if (name == "GetAwaiter") {
            return shape.take({0x20, 0, 0x11}) && shape.runtime("TaskAwaiter", compiler) && shape.end() &&
                   bind(TaskOp::GetAwaiter, {Kind::TaskAwaiter});
        }
        if (name == "Wait") {
            if (shape.end({0x20, 0, 1})) return bind(TaskOp::Wait, {});
            if (!shape.take({0x20})) return false;
            const bool pair = shape.take({2});
            if (!pair && !shape.take({1})) return false;
            const bool returns_void = shape.take({1});
            if (!returns_void && !shape.take({2})) return false;
            std::vector<Type> args;
            if (!wait_arguments(shape, pair ? 2 : 1, true, true, true, args) ||
                returns_void != (args.front().kind == Kind::CancelToken)) return false;
            return bind(TaskOp::Wait, returns_void ? Type{} : integer, std::move(args));
        }
        if (name == "get_Status") {
            return shape.take({0x20, 0, 0x11}) && shape.runtime("TaskStatus", tasks) &&
                   shape.end() && bind(TaskOp::Status, integer);
        }
    }
    if (owner == plain_value) {
        const auto self = [](Shape& sig) {
            return sig.take({0x11}) && sig.runtime("ValueTask", tasks);
        };
        if (name == "get_CompletedTask") {
            return shape.take({0, 0}) && self(shape) && shape.end() &&
                   bind(TaskOp::ValueCompleted, plain_value, {}, false);
        }
        if (name == "FromException" || name == "FromCanceled") {
            if (!shape.take({0, 1}) || !self(shape)) return false;
            if (name == "FromCanceled") {
                return shape.take({0x11}) && shape.runtime("CancellationToken", "System.Threading") &&
                       shape.end() && bind(TaskOp::ValueFromCanceled, plain_value, {{Kind::CancelToken}}, false);
            }
            uint32_t token = 0;
            return shape.take({0x12}) && shape.runtime("Exception", "System", &token) && shape.end() &&
                   bind(TaskOp::ValueFromException, plain_value, {{Kind::Exception, token}}, false);
        }
        if (name == ".ctor") {
            return shape.take({0x20, 1, 1}) && task_reference(shape) && shape.end() &&
                   bind(TaskOp::ValueCtor, {}, {task});
        }
        if (name == "GetAwaiter") {
            return shape.take({0x20, 0, 0x11}) && shape.runtime("ValueTaskAwaiter", compiler) &&
                   shape.end() && bind(TaskOp::GetAwaiter, plain_awaiter);
        }
        if (name == "AsTask") {
            return shape.take({0x20, 0}) && task_reference(shape) && shape.end() &&
                   bind(TaskOp::AsTask, task);
        }
        if (name == "Preserve") {
            return shape.take({0x20, 0}) && self(shape) && shape.end() && bind(TaskOp::Preserve, plain_value);
        }
        if (name == "Equals") {
            return shape.take({0x20, 1, 2}) && self(shape) && shape.end() &&
                   bind(TaskOp::Equals, integer, {plain_value});
        }
        if (name == "op_Equality" || name == "op_Inequality") {
            return shape.take({0, 2, 2}) && self(shape) && self(shape) && shape.end() &&
                   bind(name == "op_Equality" ? TaskOp::Equals : TaskOp::NotEquals,
                        integer, {plain_value, plain_value}, false);
        }
    }
    if ((owner == task || owner.kind == Kind::ValueTaskInt) && shape.end({0x20, 0, 2})) {
        if (name == "get_IsCompleted") return bind(TaskOp::IsCompleted, integer);
        if (name == "get_IsCompletedSuccessfully") return bind(TaskOp::IsCompletedSuccessfully, integer);
        if (name == "get_IsFaulted") return bind(TaskOp::IsFaulted, integer);
        if (name == "get_IsCanceled") return bind(TaskOp::IsCanceled, integer);
    }
    const auto* family = async_scalar(owner);
    const bool scalar_value = family && owner == family->value;
    if (scalar_value || (owner.kind == Kind::TaskValue && owner.token)) {
        if (scalar_value) {
            const auto self = [](Shape& sig) {
                return sig.take({0x15, 0x11}) && sig.runtime("ValueTask`1", tasks) && sig.take({1, 0x13, 0});
            };
            if (name == "AsTask") {
                return shape.take({0x20, 0}) && generic_task(shape) && shape.end({0x13, 0}) &&
                       bind(TaskOp::AsTask, family->task);
            }
            if (name == "Preserve") {
                return shape.take({0x20, 0}) && self(shape) && shape.end() && bind(TaskOp::Preserve, owner);
            }
            if (owner == value_task && name == "Equals") {
                return shape.take({0x20, 1, 2}) && self(shape) && shape.end() &&
                       bind(TaskOp::Equals, integer, {value_task});
            }
            if (owner == value_task && (name == "op_Equality" || name == "op_Inequality")) {
                return shape.take({0, 2, 2}) && self(shape) && self(shape) && shape.end() &&
                       bind(name == "op_Equality" ? TaskOp::Equals : TaskOp::NotEquals,
                            integer, {value_task, value_task}, false);
            }
            auto wrapped = shape;
            if (name == ".ctor" && wrapped.take({0x20, 1, 1}) && generic_task(wrapped) &&
                wrapped.end({0x13, 0})) return bind(TaskOp::ValueCtor, {}, {family->task});
        }
        if (name == ".ctor" && scalar_value && shape.end({0x20, 1, 1, 0x13, 0})) {
            return bind(TaskOp::ValueCtor, {}, {family->payload});
        }
        if (name == "get_Result" && shape.end({0x20, 0, 0x13, 0})) {
            if (family) return bind(TaskOp::Result, family->payload);
            if (owner == nested_plain) return bind(TaskOp::Result, task);
            return bind(TaskOp::Result, owner.token == 3 ? Type{Kind::Array} : owner == nested ? task_int : integer);
        }
        if (name == "GetAwaiter") {
            const auto awaiter = family ? (scalar_value ? family->value_awaiter : family->task_awaiter) :
                Type{Kind::TaskAwaiter, owner.token >= 3 ? owner.token + 1u : owner.token};
            return shape.take({0x20, 0, 0x15, 0x11}) &&
                   shape.runtime(scalar_value ? "ValueTaskAwaiter`1" : "TaskAwaiter`1", compiler) &&
                   shape.end({1, 0x13, 0}) && bind(TaskOp::GetAwaiter, awaiter);
        }
    }
    if (owner.kind == Kind::TaskAwaiter) {
        if (name == "OnCompleted" || name == "UnsafeOnCompleted") {
            uint32_t action = 0;
            return shape.take({0x20, 1, 1, 0x12}) && shape.runtime("Action", "System", &action) && shape.end() &&
                   bind(name == "OnCompleted" ? TaskOp::Observe : TaskOp::ObserveUnsafe,
                        {}, {{Kind::Delegate, action}});
        }
        if (name == "get_IsCompleted" && shape.end({0x20, 0, 2})) return bind(TaskOp::IsCompleted, integer);
        if (name != "GetResult") return false;
        if (!owner.token || owner == plain_awaiter) return shape.end({0x20, 0, 1}) && bind(TaskOp::GetResult, {});
        if (owner.token && shape.end({0x20, 0, 0x13, 0})) {
            if (const auto* scalar = async_awaiter(owner)) return bind(TaskOp::GetResult, scalar->payload);
            if (owner.token == 5) return bind(TaskOp::GetResult, task);
            const auto type = owner.token == 4 ? Type{Kind::Array} : owner.token == 2 ? task_int : integer;
            return bind(TaskOp::GetResult, type);
        }
    }
    return false;
}

uint32_t TaskValues::create(uint32_t value, uint32_t fault, uint32_t high) {
    if (tasks_.size() >= 65536) throw StorageError{7, "task identity limit"};
    tasks_.push_back({value, fault});
    tasks_.back().result_high = high;
    return static_cast<uint32_t>(tasks_.size());
}

uint32_t TaskValues::pending(bool iterator_source) {
    const auto id = create(0, 0);
    tasks_.back().pending = true;
    tasks_.back().iterator_source = iterator_source;
    return id;
}

bool TaskValues::complete(uint32_t id, uint32_t value, uint32_t fault, bool canceled, uint32_t cancellation,
                          uint32_t high) {
    if (!get(id).pending) return false;
    tasks_[id - 1] = {value, fault, false, false, canceled, cancellation};
    tasks_[id - 1].result_high = high;
    return true;
}

bool TaskValues::fail(uint32_t id, const std::vector<uint32_t>& causes) {
    if (!get(id).pending) return false;
    if (causes.empty()) throw StorageError{3, "empty fault list"};
    if (causes.size() > remaining_) throw StorageError{7, "task aggregate limit"};
    // Take the snapshot before any continuation can mutate the caller's array.
    failures_.emplace(id, causes);
    remaining_ -= static_cast<uint32_t>(causes.size());
    return complete(id, 0, causes.front());
}

bool TaskValues::transfer(uint32_t id, uint32_t parent, bool copy_result) {
    const auto source = get(parent);
    if (source.pending) throw StorageError{6, "System.ArgumentException"};
    if (!get(id).pending) return false;
    // Preserve every exception in a failed WhenAll, not just the first
    // exception used by GetAwaiter().GetResult().
    const auto found = failures_.find(parent);
    if (found != failures_.end()) {
        const auto count = static_cast<uint32_t>(found->second.size());
        if (count > remaining_) throw StorageError{7, "task aggregate limit"};
        failures_.emplace(id, found->second);
        remaining_ -= count;
    }
    if (!complete(id, copy_result ? source.value : 0, source.fault, source.canceled, source.cancellation)) {
        return false;
    }
    // A WaitAsync proxy may outlive its parent. Preserve the tags used by
    // root traversal for arrays and nested Task results.
    if (copy_result) {
        tasks_[id - 1].result_high = source.result_high;
        tasks_[id - 1].array_result = source.array_result;
        tasks_[id - 1].nested_result = source.nested_result;
    }
    return true;
}

uint32_t TaskValues::retain_task(TaskValues& destination, uint32_t id, uint32_t winner,
                                 const std::vector<uint32_t>& causes) const {
    const auto& record = get(id);
    if (record.array_result || record.cancellation > 1 || joins_.count(id) ||
        record.nested_result != (winner != 0) || (record.fault != 0) != !causes.empty() ||
        (winner && (record.pending || record.canceled || record.fault || destination.get(winner).pending)))
        throw StorageError{5, "unsupported deferred task payload"};
    const auto aggregate = failures_.find(id);
    uint32_t copy;
    if (aggregate != failures_.end()) {
        if (record.pending || record.canceled || causes.size() != aggregate->second.size())
            throw StorageError{3, "invalid deferred task failures"};
        // Preserve every occurrence in notification order. fail also charges
        // the destination for the retained exception list.
        copy = destination.pending();
        destination.fail(copy, causes);
    } else {
        copy = destination.create(winner ? winner : record.value, causes.empty() ? 0 : causes.front());
    }
    auto& target = destination.tasks_.at(copy - 1);
    target.pending = record.pending;
    target.canceled = record.canceled;
    target.cancellation = record.cancellation;
    target.result_high = record.result_high;
    target.nested_result = record.nested_result;
    if (id == completed_) destination.completed_ = copy;
    const auto found = task_ids_.find(id);
    if (found != task_ids_.end()) destination.task_ids_.emplace(copy, found->second);
    const auto index = record.value + 1u;
    if (index < integers_.size() && integers_[index] == id) destination.integers_[index] = copy;
    if (record.value < booleans_.size() && booleans_[record.value] == id)
        destination.booleans_[record.value] = copy;
    for (size_t i = 0; i < wide_defaults_.size(); ++i)
        if (wide_defaults_[i] == id) destination.wide_defaults_[i] = copy;
    return copy;
}

uint32_t TaskValues::retain_join(TaskValues& destination, uint32_t id,
                                 const std::map<uint32_t, uint32_t>& identities) const {
    const auto found = joins_.find(id);
    if (found == joins_.end() || !get(id).pending || !found->second.outstanding)
        throw StorageError{3, "invalid deferred task join"};
    const auto& source = found->second;
    if (source.charge > destination.remaining_) throw StorageError{7, "task join limit"};

    // Preserve the original input and failure order, including duplicate
    // inputs. Only notifications not yet delivered need a new registration.
    Join copy;
    copy.race = source.race;
    copy.collect_values = source.collect_values;
    copy.charge = source.charge;
    copy.outstanding = source.outstanding;
    for (const auto input : source.inputs) copy.inputs.push_back(identities.at(input));
    for (const auto input : source.failed) copy.failed.push_back(identities.at(input));
    std::vector<std::pair<uint32_t, uint32_t>> pending;
    for (size_t i = 0; i < source.waiting.size(); ++i) {
        const auto parent = source.waiting[i];
        if (source.notified.at(i) == get(parent).pending)
            throw StorageError{3, "invalid deferred join notification"};
        if (source.notified[i]) continue;
        const auto count = source.collect_values ? 0u : source.multiplicities.at(i);
        pending.emplace_back(identities.at(parent), count);
    }
    if (pending.size() != source.outstanding) throw StorageError{3, "missing deferred join input"};
    // resolve_join uses lower_bound in the new identity space.
    std::sort(pending.begin(), pending.end());
    for (const auto& item : pending) {
        copy.waiting.push_back(item.first);
        if (!copy.collect_values) copy.multiplicities.push_back(item.second);
    }
    copy.notified.resize(copy.waiting.size());
    const auto child = destination.pending();
    destination.remaining_ -= copy.charge;
    destination.joins_.emplace(child, std::move(copy));
    const auto identity = task_ids_.find(id);
    if (identity != task_ids_.end()) destination.task_ids_.emplace(child, identity->second);
    return child;
}

int32_t TaskValues::identity(uint32_t task_id) {
    (void)get(task_id);
    // Allocate on first observation, independently of the invocation-local
    // record index. Multiple observations and wrappers share one identity.
    static std::atomic<uint32_t> next{0};
    auto& id = task_ids_[task_id];
    while (!id) id = interp::signed_bits(next.fetch_add(1, std::memory_order_relaxed) + 1u);
    return id;
}

uint32_t TaskValues::create_factory(Factory value) {
    if (factories_.size() >= 65536) throw StorageError{7, "task factory limit"};
    factories_.push_back(value);
    return 4 + static_cast<uint32_t>(factories_.size());
}

TaskValues::Factory TaskValues::factory(uint32_t id) const {
    if (id == 3 || id == 4) return {};
    if (id < 5 || id - 5 >= factories_.size()) throw StorageError{3, "invalid task factory"};
    return factories_[id - 5];
}

uint32_t TaskValues::completed() {
    if (!completed_) completed_ = create(0, 0);
    return completed_;
}

uint32_t TaskValues::from_result(uint32_t value) {
    // .NET caches successful Task<int> results from -1 through 8.
    const uint32_t index = value + 1u;
    if (index >= integers_.size()) return create(value, 0);
    if (!integers_[index]) integers_[index] = create(value, 0);
    return integers_[index];
}

uint32_t TaskValues::from_scalar(const AsyncScalar& family, uint32_t low, uint32_t high) {
    if (family.element == async_bool.element) return from_boolean(low);
    if (family.element == async_i32.element) return from_result(low);
    if (!family.wide()) throw StorageError{3, "unsupported task payload"};
    // A closed default task is shared only for the all-zero bit pattern.
    // In particular, negative zero must retain its sign and its own payload.
    if (low || high) return create(low, 0, high);
    auto& id = wide_defaults_[family.payload.kind == Kind::F64 ? 1 : 0];
    if (!id) id = create(0, 0);
    return id;
}

uint32_t TaskValues::from_boolean(uint32_t value) {
    if (value >= booleans_.size()) throw StorageError{3, "invalid Boolean task result"};
    if (!booleans_[value]) booleans_[value] = create(value, 0);
    return booleans_[value];
}

const TaskValues::Record& TaskValues::get(uint32_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (id > tasks_.size()) throw StorageError{3, "invalid task identity"};
    return tasks_[id - 1];
}

uint32_t TaskValues::new_array(int32_t length) {
    if (length < 0) throw StorageError{6, "System.OverflowException"};
    const auto count = static_cast<uint32_t>(length);
    if (count > remaining_ || arrays_.size() == 65536) throw StorageError{7, "task array limit"};
    arrays_.emplace_back(count, 0u);
    remaining_ -= count;
    return static_cast<uint32_t>(arrays_.size());
}

const std::vector<uint32_t>& TaskValues::array(uint32_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (id > arrays_.size()) throw StorageError{3, "invalid task array"};
    return arrays_[id - 1];
}

uint32_t TaskValues::read(uint32_t id, int32_t index) const {
    const auto& items = array(id);
    if (static_cast<uint32_t>(index) >= items.size()) throw StorageError{6, "System.IndexOutOfRangeException"};
    return items[static_cast<uint32_t>(index)];
}

void TaskValues::write(uint32_t id, int32_t index, uint32_t task_id) {
    (void)read(id, index);
    if (task_id) (void)get(task_id);
    arrays_[id - 1][static_cast<uint32_t>(index)] = task_id;
}

uint32_t TaskValues::when_all(uint32_t array_id, Storage& storage, bool collect_values) {
    if (!array_id) throw StorageError{6, "System.ArgumentNullException"};
    return when_all_span(array_id, 0, static_cast<uint32_t>(array(array_id).size()), storage, collect_values);
}

uint32_t TaskValues::when_all_span(uint32_t array_id, uint32_t offset, uint32_t length,
                                   Storage& storage, bool collect_values) {
    return start_join(snapshot(array_id, offset, length), &storage, collect_values);
}

uint32_t TaskValues::when_any(uint32_t first, uint32_t second) {
    if (!first || !second) throw StorageError{6, "System.ArgumentNullException"};
    return start_join({first, second}, nullptr);
}

uint32_t TaskValues::when_any_array(uint32_t array_id) {
    if (!array_id) throw StorageError{6, "System.ArgumentNullException"};
    return when_any_span(array_id, 0, static_cast<uint32_t>(array(array_id).size()));
}

uint32_t TaskValues::when_any_span(uint32_t array_id, uint32_t offset, uint32_t length) {
    return start_join(snapshot(array_id, offset, length), nullptr);
}

std::vector<uint32_t> TaskValues::snapshot(uint32_t array_id, uint32_t offset, uint32_t length) const {
    const auto size = array_id ? array(array_id).size() : 0u;
    if (offset > size || length > size - offset) throw StorageError{3, "invalid task span"};
    if (!length) return {};
    const auto first = array(array_id).begin() + offset;
    return {first, first + length};
}

uint32_t TaskValues::start_join(std::vector<uint32_t> inputs, Storage* all, bool collect_values) {
    if (!all && inputs.empty()) throw StorageError{6, "System.ArgumentException"};
    if (all && !collect_values && inputs.empty()) return completed();
    Join join;
    join.collect_values = collect_values;
    uint32_t winner = 0;
    for (auto item : inputs) {
        // Inspect all entries even after a winner: a later null is an error.
        if (!item) throw StorageError{6, "System.ArgumentException"};
        if (get(item).pending) join.waiting.push_back(item);
        else if (!winner) winner = item;
    }
    if (!all && winner) {
        const auto child = create(winner, 0);
        tasks_[child - 1].nested_result = true;
        return child;
    }
    if (join.waiting.empty()) {
        const auto child = pending();
        finish_all(child, inputs, *all, collect_values);
        return child;
    }
    auto& waiting = join.waiting;
    std::sort(waiting.begin(), waiting.end());
    waiting.erase(std::unique(waiting.begin(), waiting.end()), waiting.end());
    join.charge = static_cast<uint32_t>(inputs.size() + waiting.size());
    if (join.charge > remaining_) throw StorageError{7, "task join limit"};
    remaining_ -= join.charge;
    join.outstanding = static_cast<uint32_t>(waiting.size());
    join.notified.resize(waiting.size());
    join.race = !all;
    if (!collect_values) {
        // Non-generic WhenAll records unsuccessful tasks on notification.
        // Already completed inputs are observed in enumeration order.
        join.multiplicities.resize(waiting.size());
        for (const auto id : inputs) {
            const auto& input = get(id);
            if (input.pending) {
                const auto it = std::lower_bound(waiting.begin(), waiting.end(), id);
                ++join.multiplicities[static_cast<size_t>(it - waiting.begin())];
            } else if (input.fault || input.canceled) join.failed.push_back(id);
        }
    }
    if (all) join.inputs = std::move(inputs);
    const auto child = pending();
    joins_.emplace(child, std::move(join));
    return child;
}

const std::vector<uint32_t>& TaskValues::join_inputs(uint32_t child) const {
    static const std::vector<uint32_t> empty;
    const auto found = joins_.find(child);
    return found == joins_.end() ? empty : found->second.waiting;
}

const std::vector<uint32_t>& TaskValues::join_roots(uint32_t child) const {
    const auto found = joins_.find(child);
    if (found == joins_.end() || found->second.race) return join_inputs(child);
    return found->second.inputs;
}

bool TaskValues::resolve_join(uint32_t child, uint32_t parent, Storage& storage) {
    if (!get(child).pending) return false;
    const auto found = joins_.find(child);
    if (found == joins_.end() || get(parent).pending) throw StorageError{3, "invalid task join notification"};
    auto& join = found->second;
    const auto it = std::lower_bound(join.waiting.begin(), join.waiting.end(), parent);
    if (it == join.waiting.end() || *it != parent) throw StorageError{3, "unregistered task join input"};
    const auto index = static_cast<size_t>(it - join.waiting.begin());
    if (join.notified[index]) return false;
    join.notified[index] = true;
    if (join.race) {
        complete(child, parent, 0);
        tasks_[child - 1].nested_result = true;
        return true;
    }
    if (!join.collect_values && (get(parent).fault || get(parent).canceled)) {
        join.failed.insert(join.failed.end(), join.multiplicities[index], parent);
    }
    if (--join.outstanding) return false;
    finish_all(child, join.collect_values ? join.inputs : join.failed, storage, join.collect_values);
    return true;
}

void TaskValues::release_join(uint32_t child) {
    const auto found = joins_.find(child);
    if (found == joins_.end()) return;
    if (get(child).pending) throw StorageError{3, "release of pending task join"};
    remaining_ += found->second.charge;
    joins_.erase(found);
}

void TaskValues::finish_all(uint32_t child, const std::vector<uint32_t>& items, Storage& storage,
                            bool collect_values) {
    std::vector<uint32_t> faults;
    uint32_t first_canceled = 0;
    for (const auto item : items) {
        const auto& input = get(item);
        if (input.pending) throw StorageError{3, "incomplete task join"};
        if (input.canceled) {
            if (!first_canceled) first_canceled = item;
        } else if (input.fault) {
            const auto nested_errors = failures_.find(item);
            if (nested_errors == failures_.end()) faults.push_back(input.fault);
            else {
                const auto& errors = nested_errors->second;
                if (errors.size() + faults.size() > remaining_) throw StorageError{7, "task aggregate limit"};
                faults.insert(faults.end(), errors.begin(), errors.end());
            }
        }
    }
    if (!faults.empty()) {
        if (faults.size() > remaining_) throw StorageError{7, "task aggregate limit"};
        remaining_ -= static_cast<uint32_t>(faults.size());
        complete(child, 0, faults.front());
        failures_.emplace(child, std::move(faults));
        return;
    }
    if (first_canceled) {
        const auto cause = get(first_canceled);
        complete(child, 0, cause.fault, true, cause.cancellation);
        return;
    }
    if (!collect_values) {
        complete(child, 0, 0);
        return;
    }
    const auto length = static_cast<uint32_t>(items.size());
    const auto result = !length ? storage.empty_array() : storage.array(static_cast<int32_t>(length));
    for (uint32_t i = 0; i < length; ++i) {
        storage.set_element(result, static_cast<int32_t>(i), interp::signed_bits(get(items[i]).value));
    }
    complete(child, result, 0);
    tasks_[child - 1].array_result = true;
}

std::vector<uint32_t> TaskValues::errors(uint32_t id) const {
    const auto found = failures_.find(id);
    if (found != failures_.end()) return found->second;
    return {get(id).fault};
}
}  // namespace novaclr::vm::typed
