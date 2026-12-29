#ifndef NOVACLR_VM_TYPED_DELEGATE_BIND_H
#define NOVACLR_VM_TYPED_DELEGATE_BIND_H

#include "vm/typed/ambient.h"
#include "vm/typed/assembly_context.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/delegate_type_key.h"
#include "vm/typed/regex_types.h"
#include "vm/typed/runtime_cleanup.h"
#include "vm/typed/numeric_query.h"
#include "vm/typed/linked_convertible.h"
#include "vm/typed/sync_primitive.h"
#include "vm/typed/strings.h"

#include <cstring>
#include <string>
#include <utility>

namespace novaclr::vm::typed {

enum class DelegateFamily {
    Unbound, Action, Func, Predicate, Comparison, Converter, Event, SenderEvent,
    PlainEvent, AssemblyLoad, Resolve, Unhandled, Handled, Refresh, SpanAction, ReadOnlySpanAction,
    FuncPredicate, Application, ApplicationPredicate
};

inline bool delegate_boolean_result(DelegateFamily family) {
    return family == DelegateFamily::Predicate || family == DelegateFamily::FuncPredicate ||
           family == DelegateFamily::ApplicationPredicate;
}

// The argument range contains closed primitive slots in the calling image.
// The declaration and every !n in its Invoke signature belong to the owner.
bool application_delegate(const Module& caller, uint32_t owner, metadata::FileRange arguments,
                          Signature& result, DelegateFamily* family, uint32_t member, ManagedCalls* images);
enum class DelegateProtectedOp : uint32_t {
    ObjectCtor, TypeCtor, Combine, Remove, Method, Dynamic
};
bool delegate_family_access(const Module& module, uint32_t caller_method, uint32_t receiver_type);
enum class ComponentEventOp : uint32_t {
    NewList, NewHandled, NewComponent, NewType, GetHandled, SetHandled,
    ComponentChanged, TypeChanged, Add, AddMany, Remove, Read, Write, Dispose,
    TypeEqual, TypeNotEqual,
    NewContractFailure, ContractKind, ContractMessage, ContractCondition, ContractOriginal,
    ContractHandled, ContractUnwind, GetUnwind,
};

inline constexpr auto contract_event_identity =
    "System.Diagnostics.Contracts, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

inline Type component_event_type(const Module& module, uint32_t token) {
    const auto row = token & 0xffffffu;
    const auto& tables = module.tables;
    if ((token >> 24) == 1 && row && row <= tables.count(1) &&
        assembly_type_ref(module, row, "ContractFailedEventArgs", "System.Diagnostics.Contracts",
                          contract_event_identity)) return {Kind::ComponentEvent, token};
    if ((token >> 24) != 1 || !row || row > tables.count(1) ||
        tables.string(tables.get(1, row, 2)) != "System.ComponentModel") return {};
    const auto name = tables.string(tables.get(1, row, 1));
    const bool handler = name == "HandledEventHandler" || name == "RefreshEventHandler";
    const bool list = name == "EventHandlerList";
    if (!list && !handler && name != "HandledEventArgs" && name != "RefreshEventArgs") return {};
    const auto scope = tables.get(1, row, 0);
    if ((scope & 3u) != 2 || !(scope >> 2) || (scope >> 2) > tables.count(35)) return {};
    const auto identity = metadata::read_assembly_ref(module.pe, tables, scope >> 2);
    if (identity != (list ?
        "System.ComponentModel.Primitives, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0" :
        "System.ComponentModel.TypeConverter, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0")) {
        return {};
    }
    return {handler ? Kind::Delegate : Kind::ComponentEvent, token};
}
enum class DelegateIteratorOp : uint32_t { Copy, MoveNext, Current };
enum DelegateCreateFlags : uint32_t {
    HasFirstArgument = 1, HasThrowFlag = 2, ByMethodName = 4, HasIgnoreCase = 8, StaticTarget = 16
};

// The loader stores metadata names as UTF-8 and user strings as UTF-16. Keep
// the supported ordinal lookup domain explicit until Unicode casing is shared.
template <typename Char>
inline bool delegate_name_key(const std::basic_string<Char>& name, std::string& key) {
    key.clear();
    for (const auto c : name) {
        const auto value = static_cast<uint32_t>(c);
        if (!value || value > 127) return false;
        key.push_back(static_cast<char>(value >= 'A' && value <= 'Z' ? value + ('a' - 'A') : value));
    }
    return true;
}

inline bool delegate_enumerator_type(const Module& module, uint32_t token) {
    const auto row = token & 0xffffffu;
    const auto& tables = module.tables;
    if ((token >> 24) != 1 || !row || row > tables.count(1)) return false;
    const auto scope = tables.get(1, row, 0);
    return (scope & 3u) == 3 && (scope >> 2) != 0 && (scope >> 2) <= tables.count(1) &&
           tables.string(tables.get(1, row, 1)) == "InvocationListEnumerator`1" &&
           tables.string(tables.get(1, row, 2)).empty() && runtime_type(module, scope >> 2, "Delegate");
}

inline std::string_view event_argument(DelegateFamily family) {
    switch (family) {
    case DelegateFamily::PlainEvent: return "EventArgs";
    case DelegateFamily::AssemblyLoad: return "AssemblyLoadEventArgs";
    case DelegateFamily::Resolve: return "ResolveEventArgs";
    case DelegateFamily::Unhandled: return "UnhandledExceptionEventArgs";
    case DelegateFamily::Handled: return "HandledEventArgs";
    case DelegateFamily::Refresh: return "RefreshEventArgs";
    default: return {};
    }
}

inline DelegateFamily event_family(const Module& module, uint32_t row) {
    if (runtime_type(module, row, "EventHandler")) return DelegateFamily::PlainEvent;
    if (runtime_type(module, row, "AssemblyLoadEventHandler")) return DelegateFamily::AssemblyLoad;
    if (runtime_type(module, row, "ResolveEventHandler")) return DelegateFamily::Resolve;
    if (runtime_type(module, row, "UnhandledExceptionEventHandler")) return DelegateFamily::Unhandled;
    if (component_event_type(module, 0x01000000u | row).kind == Kind::Delegate) {
        const auto name = module.tables.string(module.tables.get(1, row, 1));
        return name == "HandledEventHandler" ? DelegateFamily::Handled : DelegateFamily::Refresh;
    }
    return DelegateFamily::Unbound;
}

inline bool nongeneric_delegate_invocation(const Module& module, uint32_t type, Signature& result) {
    const auto row = type & 0xffffffu;
    if ((type >> 24) != 1 || !row || row > module.tables.count(1)) return false;
    if (regex_bcl::evaluator(module, row)) {
        result = {{Kind::String}, {{Kind::RegexReference, regex_bcl::Match}}, true};
        return true;
    }
    if (const auto nested = runtime_cleanup::name(module, type); !nested.empty()) {
        result = runtime_cleanup::invocation(nested == "CleanupCode");
        return true;
    }
    if (runtime_type(module, row, "AsyncCallback")) {
        result = {{}, {{Kind::AsyncResult}}, true};
        return true;
    }
    if (runtime_type(module, row, "Action")) {
        result = {{}, {}, true};
        return true;
    }
    constexpr auto threading_assembly =
        "System.Threading, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (ambient::wait_callback(module, row) ||
        assembly_type_ref(module, row, "ContextCallback", "System.Threading", threading_assembly) ||
        assembly_type_ref(module, row, "SendOrPostCallback", "System.Threading", threading_assembly)) {
        result = {{}, {{Kind::Object}}, true};
        return true;
    }
    const auto family = event_family(module, row);
    if (family == DelegateFamily::Unbound) return false;
    Type argument, output;
    const auto count = module.tables.count(1);
    for (uint32_t id = 1; id <= count; ++id) {
        const auto token = 0x01000000u | id;
        if (family == DelegateFamily::Handled || family == DelegateFamily::Refresh) {
            if (module.tables.string(module.tables.get(1, id, 1)) != event_argument(family)) continue;
            argument = component_event_type(module, token);
            if (argument.kind != Kind::ComponentEvent) continue;
            result = {{}, {}, true};
            if (family == DelegateFamily::Handled) result.parameters.push_back({Kind::Object});
            result.parameters.push_back(argument);
            return true;
        }
        if (argument.kind == Kind::Void && runtime_type(module, id, event_argument(family))) {
            if (family == DelegateFamily::PlainEvent) argument = {Kind::Object, token};
            else if (family == DelegateFamily::Unhandled) argument = {Kind::UnhandledEvent};
            else argument = {Kind::AssemblyContext, token};
        }
        if (family == DelegateFamily::Resolve && output.kind == Kind::Void &&
            runtime_type(module, id, "Assembly", "System.Reflection")) {
            output = {Kind::AssemblyContext, token};
        }
        if (argument.kind != Kind::Void && (family != DelegateFamily::Resolve || output.kind != Kind::Void)) {
            result = {output, {{Kind::Object}, argument}, true};
            return true;
        }
    }
    return false;
}

inline Type external_callback_argument(const Module& module, DelegateFamily family, uint32_t token) {
    const auto rid = token & 0xffffffu;
    if (family == DelegateFamily::Func && runtime_type(module, rid, "IFormatProvider")) return number_provider;
    if (family == DelegateFamily::Action && loader_context_ref(module, rid)) {
        return {Kind::AssemblyContext, token};
    }
    if (family == DelegateFamily::Action && sync_primitive::identity(module, rid) == sync_primitive::Barrier)
        return {Kind::SyncPrimitive, sync_primitive::Barrier};
    if (family == DelegateFamily::Event &&
        runtime_type(module, rid, "FirstChanceExceptionEventArgs", "System.Runtime.ExceptionServices")) {
        return {Kind::ExceptionEvent};
    }
    if (family == DelegateFamily::Event &&
        runtime_type(module, rid, "SafeSerializationEventArgs", "System.Runtime.Serialization")) {
        return {Kind::SafeSerializationEvent};
    }
    return {};
}

inline Type external_callback_spec(const Module& module, DelegateFamily family, Kind expected) {
    const auto count = module.tables.count(0x1b);
    for (uint32_t rid = 1; rid <= count; ++rid) {
        Shape shape(module, module.tables.blob(module.tables.get(0x1b, rid, 0)));
        uint32_t token = 0;
        if (shape.take({0x15, 0x12}) &&
            shape.runtime(family == DelegateFamily::Action ? "Action`1" : "EventHandler`1") &&
            shape.take({1, 0x12}) && shape.type_ref(token) && shape.end() &&
            external_callback_argument(module, family, token).kind == expected) {
            return {Kind::Delegate, 0x1b000000u | rid};
        }
    }
    return {};
}

inline Type unloading_delegate_spec(const Module& module) {
    return external_callback_spec(module, DelegateFamily::Action, Kind::AssemblyContext);
}

inline Type first_chance_delegate_spec(const Module& module) {
    return external_callback_spec(module, DelegateFamily::Event, Kind::ExceptionEvent);
}

inline Type safe_serialization_spec(const Module& module) {
    return external_callback_spec(module, DelegateFamily::Event, Kind::SafeSerializationEvent);
}

inline bool resolver_invocation(const Module& module, uint32_t token, bool unmanaged, Signature& result) {
    const auto rid = token & 0xffffffu;
    if ((token >> 24) != 0x1b || !rid || rid > module.tables.count(0x1b)) return false;
    Shape shape(module, module.tables.blob(module.tables.get(0x1b, rid, 0)));
    uint32_t context, name, assembly;
    if (!shape.take({0x15, 0x12}) || !shape.runtime("Func`3") || !shape.take({3, 0x12})) return false;
    if (unmanaged) {
        if (!shape.runtime("Assembly", "System.Reflection", &assembly) || !shape.end({0x0e, 0x18})) return false;
        result = {{sizeof(void*) == 8 ? Kind::I64 : Kind::I32},
                  {{Kind::AssemblyContext, assembly}, {Kind::String}}, true};
        return true;
    }
    if (!shape.type_ref(context) || !loader_context_ref(module, context & 0xffffffu) ||
        !shape.take({0x12}) || !shape.runtime("AssemblyName", "System.Reflection", &name) ||
        !shape.take({0x12}) || !shape.runtime("Assembly", "System.Reflection", &assembly) ||
        !shape.end()) return false;
    result = {{Kind::AssemblyContext, assembly},
              {{Kind::AssemblyContext, context}, {Kind::AssemblyContext, name}}, true};
    return true;
}

inline bool unmanaged_resolver_delegate(const Module& module, uint32_t token) {
    Signature sig;
    return resolver_invocation(module, token, true, sig);
}

inline Type resolving_delegate_spec(const Module& module, bool unmanaged) {
    Signature sig;
    const auto count = module.tables.count(0x1b);
    for (uint32_t row = 1; row <= count; ++row) {
        const auto token = 0x1b000000u | row;
        if (resolver_invocation(module, token, unmanaged, sig)) return {Kind::Delegate, token};
    }
    return {};
}

// The nested Task<int> must be a class instantiation, with its own
// System.Runtime TypeRef. A Task, ValueTask<int> or Task<uint> is distinct.
inline bool task_continuation_delegate(const Module& module, uint32_t type_spec_token) {
    const auto row = type_spec_token & 0xffffffu;
    if ((type_spec_token >> 24) != 0x1b || !row || row > module.tables.count(0x1b)) return false;
    Shape shape(module, module.tables.blob(module.tables.get(0x1b, row, 0)));
    return shape.take({0x15, 0x12}) && shape.runtime("Func`2") &&
           shape.take({2, 0x15, 0x12}) && shape.runtime("Task`1", "System.Threading.Tasks") &&
           shape.end({1, 8, 8});
}

#include "vm/typed/task_apm_delegate.inc"

// Continuations accept exactly Task or Task<Int32>, an optional Object
// state and either Void (Action) or Int32 (Func) as the return type.
inline bool task_listener_signature(const Module& module, uint32_t token, Signature& result) {
    const auto row = token & 0xffffffu;
    if ((token >> 24) != 0x1b || !row || row > module.tables.count(0x1b)) return false;
    Shape owner(module, module.tables.blob(module.tables.get(0x1b, row, 0)));
    if (!owner.take({0x15, 0x12})) return false;
    auto probe = owner;
    const bool func = probe.runtime("Func`2") || probe.runtime("Func`3");
    const bool stateful = owner.runtime(func ? "Func`3" : "Action`2");
    if (!stateful && !owner.runtime(func ? "Func`2" : "Action`1")) return false;
    if (!owner.take({static_cast<uint8_t>(1 + func + stateful)})) return false;
    constexpr auto ns = "System.Threading.Tasks";
    const bool array = owner.take({0x1d});
    if (array && stateful) return false;
    const bool generic = owner.take({0x15, 0x12});
    if (generic ? !owner.runtime("Task`1", ns) || !owner.take({1, 8})
                : !owner.take({0x12}) || !owner.runtime("Task", ns)) return false;
    if (stateful && !owner.take({0x1c})) return false;
    if (func ? !owner.end({8}) : !owner.end()) return false;
    const Type first = array ? Type{Kind::TaskArray, generic ? 0u : 1u}
                             : Type{Kind::TaskValue, generic ? 1u : 0u};
    result = {func ? Type{Kind::I32} : Type{}, {first}, true};
    if (stateful) result.parameters.push_back({Kind::Object});
    return true;
}

inline Type exception_predicate_spec(const Module& module) {
    const auto count = module.tables.count(0x1b);
    for (uint32_t rid = 1; rid <= count; ++rid) {
        Shape shape(module, module.tables.blob(module.tables.get(0x1b, rid, 0)));
        if (shape.take({0x15, 0x12}) && shape.runtime("Func`2") &&
            shape.take({2, 0x12}) && shape.runtime("Exception") && shape.end({2})) {
            return {Kind::Delegate, 0x1b000000u | rid};
        }
    }
    return {};
}

// Generic family identity includes the assembly and its exact declared arity.
// Nested framework callbacks are identified through the enclosing TypeRef.
inline bool table_value_callback(const Module& module, uint32_t token) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if ((token >> 24) != 1 || !row || row > t.count(1) ||
        t.string(t.get(1, row, 1)) != "CreateValueCallback" || !t.string(t.get(1, row, 2)).empty()) return false;
    const auto enclosing = t.get(1, row, 0);
    return (enclosing & 3) == 3 && runtime_type(module, enclosing >> 2, "ConditionalWeakTable`2",
                                                "System.Runtime.CompilerServices");
}

inline DelegateFamily delegate_family(const Module& module, uint32_t token, uint32_t arity) {
    const uint32_t row = token & 0xffffffu;
    if ((token >> 24) != 1 || !row || row > module.tables.count(1) || !arity || arity > 17) {
        return DelegateFamily::Unbound;
    }
    const auto suffix = std::to_string(arity);
    if (runtime_type(module, row, "Func`" + suffix)) return DelegateFamily::Func;
    if (arity <= 16 && runtime_type(module, row, "Action`" + suffix)) return DelegateFamily::Action;
    if (arity == 1) {
        if (runtime_type(module, row, "Predicate`1")) return DelegateFamily::Predicate;
        if (runtime_type(module, row, "Comparison`1")) return DelegateFamily::Comparison;
        if (runtime_type(module, row, "EventHandler`1")) return DelegateFamily::Event;
    }
    if (arity == 2) {
        if (runtime_type(module, row, "SpanAction`2", "System.Buffers")) return DelegateFamily::SpanAction;
        if (runtime_type(module, row, "ReadOnlySpanAction`2", "System.Buffers")) {
            return DelegateFamily::ReadOnlySpanAction;
        }
        // Both signatures are !1 Invoke(!0). The TypeSpec retains delegate identity.
        if (table_value_callback(module, token)) return DelegateFamily::Converter;
        if (runtime_type(module, row, "Converter`2")) return DelegateFamily::Converter;
        if (runtime_type(module, row, "EventHandler`2")) return DelegateFamily::SenderEvent;
    }
    return DelegateFamily::Unbound;
}

inline bool delegate_family(const Module& module, uint32_t token, uint32_t arity, bool& func) {
    const auto family = delegate_family(module, token, arity);
    func = family == DelegateFamily::Func || family == DelegateFamily::Converter;
    return family != DelegateFamily::Unbound;
}

// Array methods refer to their callback through a MethodSpec. Resolve the
// corresponding concrete delegate, preserving the first identical TypeSpec.
inline Type int_delegate_spec(const Module& module, std::string_view name) {
    if (name != "Action`1" && name != "Predicate`1" && name != "Comparison`1" &&
        name != "Converter`2") return {};
    const auto count = module.tables.count(0x1b);
    for (uint32_t rid = 1; rid <= count; ++rid) {
        Shape shape(module, module.tables.blob(module.tables.get(0x1b, rid, 0)));
        if (!shape.take({0x15, 0x12}) || !shape.runtime(name)) continue;
        if (name == "Converter`2" ? shape.end({2, 8, 8}) : shape.end({1, 8})) {
            return {Kind::Delegate, 0x1b000000u | rid};
        }
    }
    return {};
}

// A local, field or method parameter has an inline GenericInst. Give identical
// encodings the same module-local identity as the constructor's TypeSpec.
inline Type delegate_spec(const Module& module, size_t start, size_t end) {
    const auto& bytes = module.image.bytes;
    if (end <= start || end > bytes.size()) return {};
    const auto count = module.tables.count(0x1b);
    for (uint32_t rid = 1; rid <= count; ++rid) {
        const auto blob = module.tables.blob(module.tables.get(0x1b, rid, 0));
        if (blob.size == end - start &&
            !std::memcmp(bytes.data() + start, bytes.data() + blob.offset, blob.size)) {
            return {Kind::Delegate, 0x1b000000u | rid};
        }
    }
    return {};
}

inline constexpr uint32_t inline_delegate_tag = 0x6e000000u;
inline constexpr bool inline_delegate(uint32_t key) {
    return (key & 0xff000000u) == inline_delegate_tag && (key & 0xffffffu);
}

// When no TypeSpec or MethodSpec exists (e.g. a variant local or MemberRef
// signature for a standard Func/Action/Converter/Comparison/Predicate),
// canonicalize to the first matching inline GenericInst byte offset in #Blob.
inline uint32_t inline_delegate_key(const Module& module, size_t start, size_t end) {
    const auto& bytes = module.image.bytes;
    if (end > bytes.size() || end <= start || end - start < 5 ||
        bytes[start] != 0x15 || bytes[start + 1] != 0x12) return 0;
    const size_t len = end - start;
    const auto* needle = bytes.data() + start;
    const auto& tables = module.tables;
    constexpr uint32_t sources[4][2] = {{10, 2}, {17, 0}, {6, 4}, {4, 2}};
    for (const auto& src : sources) {
        const uint32_t count = tables.count(src[0]);
        for (uint32_t row = 1; row <= count; ++row) {
            const auto blob = tables.blob(tables.get(src[0], row, src[1]));
            if (blob.size < len || blob.offset + blob.size > bytes.size()) continue;
            for (size_t off = 0; off + len <= blob.size; ++off) {
                if (bytes[blob.offset + off] == 0x15 && bytes[blob.offset + off + 1] == 0x12 &&
                    !std::memcmp(bytes.data() + blob.offset + off, needle, len)) {
                    const size_t match = blob.offset + off;
                    return match && match <= 0xffffffu ? (inline_delegate_tag | static_cast<uint32_t>(match)) : 0;
                }
            }
        }
    }
    return start && start <= 0xffffffu ? (inline_delegate_tag | static_cast<uint32_t>(start)) : 0;
}

// When no TypeSpec exists, intern the entire GenericInst. Two delegate
// families can share one Invoke signature, and two factory overloads can
// refer to the same closed delegate from different MethodSpecs.
inline uint32_t embedded_delegate_key(const Module& module, size_t start, size_t end) {
    const auto& bytes = module.image.bytes;
    if (end > bytes.size() || end <= start || end - start < 5 ||
        bytes[start] != 0x15 || bytes[start + 1] != 0x12) return 0;
    const auto& tables = module.tables;
    const auto count = tables.count(43);
    if (count > 0xffffffu) return 0;
    for (uint32_t row = 1; row <= count; ++row) {
        const auto blob = tables.blob(tables.get(43, row, 1));
        if (blob.size >= 2 && blob.size - 2 == end - start && bytes[blob.offset] == 0x0a &&
            bytes[blob.offset + 1] == 1 &&
            !std::memcmp(bytes.data() + start, bytes.data() + blob.offset + 2, end - start))
            return embedded_delegate_tag | row;
    }
    return 0;
}

// A boxed method and its delegate must agree on the CLI result, even
// when several primitive tags share the same evaluation-stack slot.
inline const linked_convertible::Primitive* provider_result(Shape& shape) {
    if (!shape.take({0x15, 0x12}) || !shape.runtime("Func`2") ||
        !shape.take({2, 0x12}) || !shape.runtime("IFormatProvider")) return nullptr;
    for (const auto& type : linked_convertible::types)
        if (shape.take({type.tag})) return &type;
    return nullptr;
}

inline const linked_convertible::Primitive* provider_result(const Module& module, uint32_t spec) {
    const auto rid = spec & 0xffffffu;
    if (spec >> 24 != 27 || !rid || rid > module.tables.count(27)) return nullptr;
    Shape shape(module, module.tables.blob(module.tables.get(27, rid, 0)));
    const auto* result = provider_result(shape);
    return shape.end() ? result : nullptr;
}

inline bool provider_slots(const Signature& invoke, uint8_t tag) {
    const auto* type = linked_convertible::scalar(tag);
    // Local Invoke preserves narrow storage tags. A constructed Func has
    // already been projected to its stack slot by delegate_invocation.
    return type && invoke.instance && invoke.parameters.size() == 1 && invoke.parameters.front() == number_provider &&
        (invoke.result == Type{type->stack()} || (tag >= 3 && tag <= 7 && invoke.result == Type{Kind::I32, tag}));
}

inline bool provider_invoke(const Module& module, uint32_t token, uint8_t result) {
    const auto rid = token & 0xffffffu;
    if (token >> 24 != 6 || !rid || rid > module.image.methods.size() ||
        !module.classes.at(module.owners.at(token)).delegate) return false;
    const auto& method = module.image.methods.at(rid - 1);
    Shape shape(module, {method.signature_offset, method.signature_size});
    return method.name == "Invoke" && method.impl_flags == 3 && !method.rva &&
        shape.take({0x20, 1, result, 0x12}) && shape.runtime("IFormatProvider") && shape.end();
}

// Decode only literal arguments whose complete identities survive projection.
// In particular Boolean and UInt32 must not become interchangeable with Int32.
inline bool declared_delegate_invocation(const Module& module, uint32_t type, Signature& result,
                                         DelegateFamily* family_out = nullptr, uint32_t member = 0,
                                         ManagedCalls* images = nullptr) {
    const uint32_t rid = type & 0xffffffu;
    const bool embedded = embedded_delegate(type);
    const bool inlined = inline_delegate(type);
    const uint8_t* p = nullptr;
    const uint8_t* end = nullptr;
    if (inlined) {
        if (!rid || rid >= module.image.bytes.size()) return false;
        p = module.image.bytes.data() + rid;
        end = module.image.bytes.data() + module.image.bytes.size();
    } else {
        const auto table = embedded ? 43u : 27u;
        if ((!embedded && type >> 24 != 27) || !rid || rid > module.tables.count(table)) return false;
        const auto blob = module.tables.blob(module.tables.get(table, rid, embedded ? 1 : 0));
        p = module.image.bytes.data() + blob.offset;
        end = p + blob.size;
        if (embedded && (end - p < 2 || *p++ != 0x0a || *p++ != 1)) return false;
    }
    auto named = [&](uint32_t table, uint32_t& token) {
        if (p == end || *p >= 0xe0) return false;
        const auto width = *p < 0x80 ? 1 : *p < 0xc0 ? 2 : 4;
        if (end - p < width) return false;
        uint32_t value = *p++ & (width == 1 ? 0x7fu : width == 2 ? 0x3fu : 0x1fu);
        for (int i = 1; i < width; ++i) value = (value << 8) | *p++;
        if ((width == 2 && value < 0x80) || (width == 4 && value < 0x4000) ||
            (value & 3) != (table == 1 ? 1u : 0u) || !(value >> 2) ||
            (value >> 2) > module.tables.count(table)) return false;
        token = (table << 24) | (value >> 2);
        return true;
    };
    uint32_t owner;
    if (end - p < 4 || *p++ != 0x15 || *p++ != 0x12 || !named(1, owner) || p == end) return false;
    const auto arity = *p++;
    const auto family = delegate_family(module, owner, arity);
    if (family == DelegateFamily::Unbound) {
        if (inlined || !arity || arity > 16 || end - p != arity) return false;
        const auto offset = static_cast<size_t>(p - module.image.bytes.data());
        return application_delegate(module, owner, {offset, arity}, result, family_out, member, images);
    }
    const bool variant_family =
        family == DelegateFamily::Func || family == DelegateFamily::Action ||
        family == DelegateFamily::Converter || family == DelegateFamily::Comparison ||
        family == DelegateFamily::Predicate || family == DelegateFamily::Event;
    if (inlined && !variant_family) return false;
    // The specialized readers below take a physical TypeSpec RID. Never
    // use a MethodSpec row or inline offset as an index into the TypeSpec table.
    if (!embedded && !inlined && family == DelegateFamily::Func && arity == 2) {
        if (const auto* scalar = provider_result(module, type)) {
            result = {{scalar->stack()}, {number_provider}, true};
            if (family_out) *family_out = scalar->tag == 2 ? DelegateFamily::FuncPredicate : family;
            return true;
        }
        if (const auto tag = numeric_query::selector(module, rid)) {
            result = {numeric_query::value_type(tag), {{Kind::I32}}, true};
            if (family_out) *family_out = family;
            return true;
        }
    }
    if (!inlined && family == DelegateFamily::Func && arity == 1 && end - p == 1 && p[0] == 2) {
        result = {{Kind::I32}, {}, true};
        if (family_out) *family_out = DelegateFamily::FuncPredicate;
        return true;
    }
    if (!embedded && family == DelegateFamily::Func && arity == 1) {
        if (end - p == 1) {
            Type ret{};
            switch (p[0]) {
            case 3: case 4: case 5: case 6: case 7: case 9: ret = {Kind::I32}; break;
            case 10: case 11: ret = {Kind::I64}; break;
            case 12: ret = {Kind::F32}; break;
            case 13: ret = {Kind::F64}; break;
            default: break;
            }
            if (ret.kind != Kind::Void) {
                result = {ret, {}, true};
                if (family_out) *family_out = family;
                return true;
            }
        } else if (p < end && *p == 0x11) {
            auto* saved = p++;
            uint32_t token = 0;
            if (named(2, token) && p == end) {
                const auto found = module.classes.find(token);
                if (found != module.classes.end() && found->second.value_type && !found->second.generic) {
                    result = {{Kind::Struct, token}, {}, true};
                    if (family_out) *family_out = family;
                    return true;
                }
            }
            p = saved;
        }
    }
    if (!embedded && !inlined && (family == DelegateFamily::Func || family == DelegateFamily::Action) &&
        (task_listener_signature(module, type, result) || apm_listener(module, type, result))) {
        if (family_out) *family_out = family;
        return true;
    }
    if (!embedded && !inlined && family == DelegateFamily::Func && arity == 3 &&
        (resolver_invocation(module, type, false, result) || resolver_invocation(module, type, true, result))) {
        if (family_out) *family_out = family;
        return true;
    }
    if (!inlined && family == DelegateFamily::Func && arity == 3 && end - p == 3 &&
        p[0] == 8 && p[1] == 8 && p[2] == 2) {
        result = {{Kind::I32}, {{Kind::I32}, {Kind::I32}}, true};
        if (family_out) *family_out = DelegateFamily::FuncPredicate;
        return true;
    }
    if (!inlined && family == DelegateFamily::Func && arity == 2 && end - p == 2 && p[0] == 8 && p[1] == 2) {
        result = {{Kind::I32}, {{Kind::I32}}, true};
        if (family_out) *family_out = DelegateFamily::FuncPredicate;
        return true;
    }
    if (family == DelegateFamily::Func && arity == 2 && p != end && *p == 0x12) {
        auto* saved = p++;
        uint32_t token;
        // Handle Exception / ExceptionDispatchInfo inputs, and restore p for
        // IFormatProvider or imported class/interface arguments below.
        if (named(1, token)) {
            const bool error = runtime_type(module, token & 0xffffffu, "Exception");
            const bool dispatch = runtime_type(module, token & 0xffffffu, "ExceptionDispatchInfo",
                                               "System.Runtime.ExceptionServices");
            if (error || dispatch) {
                if ((!inlined && end - p != 1) || (inlined && end - p < 1)) return false;
                if (!(error && (*p == 2 || *p == 8)) && !(dispatch && *p == 8)) return false;
                const Type argument = error ? Type{Kind::Exception, token} : Type{Kind::ExceptionDispatch};
                result = {{Kind::I32}, {argument}, true};
                if (family_out) *family_out = *p == 2 ? DelegateFamily::FuncPredicate : DelegateFamily::Func;
                return true;
            }
        }
        p = saved;
    }
    Signature sig{{}, {}, true};
    if (family == DelegateFamily::Event) sig.parameters.push_back({Kind::Object});
    const bool func = family == DelegateFamily::Func || family == DelegateFamily::Converter;
    bool func_predicate = false;
    for (uint32_t i = 0; i < arity; ++i) {
        if (p == end) return false;
        if (!i && (family == DelegateFamily::SpanAction || family == DelegateFamily::ReadOnlySpanAction)) {
            const bool writable = family == DelegateFamily::SpanAction;
            switch (*p++) {
            case 3: sig.parameters.push_back({writable ? Kind::CharSpan : Kind::ReadOnlyCharSpan}); break;
            case 5: sig.parameters.push_back({writable ? Kind::ByteSpan : Kind::ReadOnlyByteSpan}); break;
            case 8: sig.parameters.push_back({writable ? Kind::Span : Kind::ReadOnlySpan}); break;
            default: return false;
            }
            continue;
        }
        Type arg;
        switch (*p++) {
        case 2:
            if (family != DelegateFamily::Func || i + 1 != arity) return false;
            arg = {Kind::I32};
            func_predicate = true;
            break;
        case 8: arg = {Kind::I32}; break;
        case 0x0e: arg = {Kind::String}; break;
        case 0x1c: arg = {Kind::Object}; break;
        case 0x1d:
            if (!func || p == end || *p++ != 8) return false;
            arg = {Kind::Array};
            break;
        case 0x12: {
            uint32_t token;
            auto* saved = p;
            if (named(1, token)) {
                if (((family == DelegateFamily::Action || family == DelegateFamily::Event) && arity == 1) ||
                    (family == DelegateFamily::Func && i + 1 < arity)) {
                    arg = external_callback_argument(module, family, token);
                    if (arg.kind != Kind::Void) break;
                }
            } else {
                p = saved;
                if (!named(2, token)) return false;
            }
            const auto found = module.classes.find(token);
            if (found == module.classes.end()) return false;
            const auto& info = found->second;
            // Permit local or imported interfaces in any slot of the standard
            // variant delegate families; keep other families restricted.
            if (info.value_type || info.generic || info.delegate ||
                (info.is_interface && !variant_family)) return false;
            arg = {Kind::Object, token};
            break;
        }
        default: return false;
        }
        if (func && i + 1 == arity) sig.result = arg;
        else sig.parameters.push_back(arg);
    }
    if (!inlined && p != end) return false;
    if (family == DelegateFamily::Comparison) sig.parameters.push_back(sig.parameters.front());
    if (family == DelegateFamily::Comparison || family == DelegateFamily::Predicate) {
        sig.result = {Kind::I32};
    }
    if (family_out) *family_out = func_predicate ? DelegateFamily::FuncPredicate : family;
    result = std::move(sig);
    return true;
}

// Consumers of CLI operands (casts, constructors and MemberRefs) require
// an actual TypeSpec. Only the factory and its stored values can use a key.
inline bool delegate_invocation(const Module& module, uint32_t type, Signature& result,
                                DelegateFamily* family_out = nullptr, uint32_t member = 0) {
    return type >> 24 == 27 && declared_delegate_invocation(module, type, result, family_out, member);
}

// The same closed identity must survive the MethodSpec, the local and
// every receiver MemberRef. Only consume scalar reference delegate shapes
// for which the complete declaration (including Invoke) can be proved.
inline Type iteration_delegate(const Module& module, size_t start, size_t& end) {
    Shape shape(module, {start, end - start});
    uint32_t owner = 0;
    if (!shape.take({0x15, 0x12}) || !shape.type_ref(owner) || !shape.remaining()) return {};
    const auto arguments = end - shape.remaining();
    const auto arity = module.image.bytes[arguments];
    if (!arity || arity > 17 || shape.remaining() <= arity) return {};
    const auto limit = arguments + 1 + arity;
    for (auto pos = arguments + 1; pos < limit; ++pos) {
        const auto tag = module.image.bytes[pos];
        if (tag != 2 && tag != 8 && tag != 0x0e && tag != 0x1c) return {};
    }
    auto type = delegate_spec(module, start, limit);
    if (!type.token) type = {Kind::Delegate, embedded_delegate_key(module, start, limit)};
    Signature sig;
    if (!declared_delegate_invocation(module, type.token, sig)) return {};
    end = limit;
    return type;
}

// Reflective binding compares the exact CLI return type. Invoke itself
// can consume or produce normalized evaluation-stack slots.
inline bool reflective_delegate_signature(const Module& module, uint32_t type, Signature& invoke) {
    DelegateFamily family;
    if (!declared_delegate_invocation(module, type, invoke, &family)) return false;
    if (const auto* result = provider_result(module, type)) invoke.result = {result->box};
    else if (delegate_boolean_result(family)) invoke.result = {Kind::Boolean};
    return true;
}

inline bool predicate_delegate(const Module& module, uint32_t type) {
    Signature sig;
    DelegateFamily family;
    return delegate_invocation(module, type, sig, &family) && delegate_boolean_result(family);
}

// An explicit implementation can be private, final and virtual. Once its
// concrete MethodDef is bound, it has no further receiver-specific override.
inline bool delegate_needs_dispatch(uint16_t flags) noexcept {
    constexpr uint16_t final_method = 0x0020, virtual_method = 0x0040;
    return (flags & (final_method | virtual_method)) == virtual_method;
}

// Local Invoke and the bound MethodDef share a module. A zero Invoke token
// denotes a closed generic delegate whose signature comes from its TypeSpec.
bool exact_open_delegate_signature(const Module& module, uint32_t method, uint32_t local_invoke,
                                   const Signature& signature);
bool bind_delegate(const BindingRequest& request, Call& result);
bool bind_delegate_enumerate(const Module& module, uint32_t method_spec, Call& result);
bool bind_string_create_span(const Module& module, uint32_t method_spec, Call& result);

}  // namespace novaclr::vm::typed

#endif
