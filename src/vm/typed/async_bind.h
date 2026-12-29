#ifndef NOVACLR_VM_TYPED_ASYNC_BIND_H
#define NOVACLR_VM_TYPED_ASYNC_BIND_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

enum class AsyncOp : uint32_t {
    SourceCtor, SourceTask, SetResult, SetException, SetCanceled,
    TrySetResult, TrySetException, TrySetCanceled,
    ConfigureAwait, GetAwaiter, IsCompleted, GetResult,
    Create, BuilderTask, BuilderSetResult, BuilderSetException, Start, AwaitUnsafeOnCompleted,
    SetFromTask, TrySetFromTask, ConfigureOptions, SetExceptions, TrySetExceptions,
    Yield, MachineCtor, Observe, ObserveUnsafe
};

// Consume one complete closed generic instance, beginning at GENERICINST.
// Use a copy when probing alternatives: a miss can consume a partial prefix.
Type async_type(Shape& shape, const Module& module);
// The metadata element identifies the closed family even for equal-width
// results. The stack kind controls the payload and source argument layout.
// Plain, pooled and nested shapes stay separate.
struct AsyncScalar {
    uint8_t element;
    Type source, task, value, task_awaiter, value_awaiter, task_builder, value_builder;
    uint32_t configured;
    Type payload{Kind::I32};
    bool wide() const { return payload.kind == Kind::I64 || payload.kind == Kind::F64; }
};
inline constexpr AsyncScalar async_scalars[] = {
    {8, {Kind::TaskSource}, {Kind::TaskValue, 1}, {Kind::ValueTaskInt},
     {Kind::TaskAwaiter, 1}, {Kind::TaskAwaiter, 3}, {Kind::AsyncBuilder}, {Kind::AsyncBuilder, 2}, 0},
    {2, {Kind::TaskSource, 2}, {Kind::TaskValue, 5}, {Kind::ValueTaskInt, 2},
     {Kind::TaskAwaiter, 8}, {Kind::TaskAwaiter, 7}, {Kind::AsyncBuilder, 7}, {Kind::AsyncBuilder, 8}, 8},
    {10, {Kind::TaskSource, 3}, {Kind::TaskValue, 6}, {Kind::ValueTaskInt, 3},
     {Kind::TaskAwaiter, 9}, {Kind::TaskAwaiter, 10}, {Kind::AsyncBuilder, 9}, {Kind::AsyncBuilder, 10},
     16, {Kind::I64}},
    {13, {Kind::TaskSource, 4}, {Kind::TaskValue, 7}, {Kind::ValueTaskInt, 4},
     {Kind::TaskAwaiter, 11}, {Kind::TaskAwaiter, 12}, {Kind::AsyncBuilder, 11}, {Kind::AsyncBuilder, 12},
     32, {Kind::F64}}
};
inline constexpr auto& async_i32 = async_scalars[0];
inline constexpr auto& async_bool = async_scalars[1];

inline const AsyncScalar* async_scalar(uint8_t element) {
    for (const auto& family : async_scalars)
        if (family.element == element) return &family;
    return nullptr;
}

inline const AsyncScalar* async_scalar(Type type) {
    for (const auto& family : async_scalars) {
        if (type == family.source || type == family.task || type == family.value ||
            type == family.task_builder || type == family.value_builder) return &family;
    }
    return nullptr;
}

inline const AsyncScalar* async_awaiter(Type type) {
    for (const auto& family : async_scalars)
        if (type == family.value_awaiter || type == family.task_awaiter) return &family;
    return nullptr;
}

inline bool async_value_awaiter(Type type) {
    const auto* family = async_awaiter(type);
    return type == Type{Kind::TaskAwaiter, 6} || (family && type == family->value_awaiter);
}

inline const AsyncScalar* take_async_scalar(Shape& sig) {
    for (const auto& family : async_scalars)
        if (sig.take({1, family.element})) return &family;
    return nullptr;
}

inline const AsyncScalar* async_scalar_tail(const Shape& sig) {
    for (const auto& family : async_scalars)
        if (sig.end({family.element})) return &family;
    return nullptr;
}

// Start at GENERICINST. A failed probe leaves the original shape untouched.
Type take_async_result(Shape& shape);

inline bool async_result_value(Type type) {
    return type.kind == Kind::ValueTaskInt && async_scalar(type);
}

inline bool async_builder_void(Type builder) {
    return builder.token == 1 || builder.token == 3 || builder.token == 5 || builder.token == 6;
}

// Preserve the original Task, ValueTask, pooled and async void builder
// indices. Generic results have distinct closed builders.
Type async_builder_ref(const Module& module, uint32_t token);
inline Type async_builder_result(Type builder) {
    if (builder.kind != Kind::AsyncBuilder) return {};
    if (const auto* family = async_scalar(builder))
        return builder == family->task_builder ? family->task : family->value;
    if (builder.token == 1) return {Kind::TaskValue};
    if (builder.token == 3 || builder.token == 5) return {Kind::ValueTaskInt, 1};
    if (builder.token == 4) return async_i32.value;
    return {};
}
// ConfiguredTask and ConfiguredAwaiter share a shape tag. Bit 0 denotes
// void and bit 1 denotes ValueTask instead of Task. The upper bits
// select a closed scalar. Token 4 is the independent YieldAwaitable.
inline const AsyncScalar* configured_scalar(uint32_t token) {
    for (const auto& family : async_scalars)
        if (token == family.configured || token == (family.configured | 2)) return &family;
    return nullptr;
}

inline bool configured_shape(uint32_t token) {
    return token <= 4 || configured_scalar(token);
}
constexpr Type yield_awaitable{Kind::ConfiguredTask, 4};
constexpr Type yield_awaiter{Kind::ConfiguredAwaiter, 4};
Type configured_plain_type(const Module& module, uint32_t token);
bool configured_awaiter_ref(const Module& module, uint32_t token, uint32_t shape = 0);
bool bind_async_call(const Module& module, uint32_t token, Call& result);
bool bind_async_operation(const BindingRequest& request, Call& result);

}  // namespace novaclr::vm::typed
#endif
