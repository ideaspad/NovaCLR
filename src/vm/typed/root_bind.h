#ifndef NOVACLR_VM_TYPED_ROOT_BIND_H
#define NOVACLR_VM_TYPED_ROOT_BIND_H

#include "vm/typed/array_identity.h"
#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::root_bind {

constexpr Type dependent{Kind::DependentRoot};
constexpr Type untyped{Kind::WeakTarget};
constexpr Type object_ref{Kind::WeakTarget, 1};
constexpr Type array_ref{Kind::WeakTarget, 2};
constexpr Type string_ref{Kind::WeakTarget, 3};
constexpr Type object_array_ref{Kind::WeakTarget, 4};
constexpr Type u32_array_ref{Kind::WeakTarget, 5};
constexpr Type single_array_ref{Kind::WeakTarget, 6};
constexpr Type weak_ref{Kind::WeakTarget, 7};
constexpr uint32_t builtin_weak_max = 7;
constexpr Type object_table{Kind::WeakTable, 1};
constexpr Type array_table{Kind::WeakTable, 2};

enum class Op : uint32_t {
    NewDependent, Allocated, Dispose, GetPrimary, SetPrimary, GetSecondary, SetSecondary,
    NewWeak, Alive, Tracks, GetTarget, SetTarget, TryGet, Generation,
    NewTable, Add, TryAdd, Update, Clear, GetOrAdd, GetOrCreate, Find, Remove, RemoveOut,
    Factory, StatefulFactory, HandleHash, HandleEqualsObject
};

// A constructed local target needs the same full identity as its out
// slot. The TypeDef by itself cannot distinguish two instantiations.
inline bool local_reference(Type type) {
    return type.kind == Kind::WeakTarget && ((type.token >> 24) == 2 ||
           (closed_identity(type.token) && !closed_rank(type.token)));
}

// A local delegate and a local class both have a TypeDef. Preserve the
// complete token and distinguish the two out-slot representations.
constexpr uint32_t delegate_tag = 0x80000000u;
inline bool delegate_reference(Type type) {
    const auto table = type.token >> 24;
    return type.kind == Kind::WeakTarget && (type.token & 0xffffffu) &&
           (table == 0x81 || table == 0x82 || table == 0x9b);
}

// These array values carry a gc::Heap reference. String, delegate and
// struct arrays have separate descriptor stores even when IDs coincide.
inline bool heap_array(Kind kind) {
    return kind == Kind::Array || kind == Kind::U32Array ||
           kind == Kind::SingleArray || kind == Kind::ObjectArray;
}

inline bool reference(Type type) {
    return (type.kind == Kind::WeakTarget && type.token <= builtin_weak_max) || local_reference(type) ||
           delegate_reference(type) || type == object_table || type == array_table;
}

// ObjectArray already owns traced reference slots. Preserve the exact
// wrapper type across plans even if the array is later viewed as Object[].
inline Type wrapper_vector(Type item) {
    if (item.kind != Kind::WeakTarget) return {};
    if (item.token <= builtin_weak_max) return {Kind::ObjectArray, 0xa2000000u | item.token};
    if (!local_reference(item)) return {};
    const auto tag = closed_identity(item.token) ? 0xa4000000u : 0xa3000000u;
    return {Kind::ObjectArray, tag | (item.token & 0xffffffu)};
}

inline Type wrapper_element(Type vector) {
    if (vector.kind != Kind::ObjectArray) return {};
    const auto bits = vector.token & 0xffffffu;
    switch (vector.token >> 24) {
    case 0xa2: if (bits <= builtin_weak_max) return {Kind::WeakTarget, bits}; break;
    case 0xa3: if (bits) return {Kind::WeakTarget, 0x02000000u | bits}; break;
    case 0xa4: if (closed_identity(closed_tag | bits)) return {Kind::WeakTarget, closed_tag | bits}; break;
    }
    return {};
}

bool closed(Shape& sig, Type& result);

inline Type read_wrapper_vector(Shape& sig) {
    auto next = sig;
    if (!next.take({0x1d})) return {};
    Type item;
    if (next.take({0x12})) {
        if (!next.runtime("WeakReference")) return {};
        item = untyped;
    } else if (!closed(next, item)) return {};
    const auto vector = wrapper_vector(item);
    if (vector != Type{}) sig.commit(next);
    return vector;
}

inline Type element(Type owner) {
    if (local_reference(owner)) return {Kind::Object, owner.token};
    if (delegate_reference(owner)) return {Kind::Delegate, owner.token & ~delegate_tag};
    switch (owner.token) {
    case 2: return {Kind::Array};
    case 3: return {Kind::String};
    case 4: return {Kind::ObjectArray};
    case 5: return {Kind::U32Array};
    case 6: return {Kind::SingleArray};
    case 7: return untyped;
    default: return {Kind::Object};
    }
}

inline bool reference_ctor(const Call& call) {
    return call.builtin == Builtin::RootOperation &&
           (call.id == static_cast<uint32_t>(Op::NewWeak) || call.id == static_cast<uint32_t>(Op::NewTable));
}

inline bool weak_ref_op(const Call& call) {
    if (call.builtin != Builtin::RootOperation || call.owner.kind != Kind::WeakTarget) return false;
    const auto op = static_cast<Op>(call.id);
    return op == Op::NewWeak || op == Op::Alive || op == Op::Tracks ||
           op == Op::GetTarget || op == Op::SetTarget || op == Op::TryGet;
}

bool constrained(const Module& module, uint32_t token, uint32_t constraint, Call& result);
bool bind(const BindingRequest& request, Call& result);

}  // namespace novaclr::vm::typed::root_bind

#endif
