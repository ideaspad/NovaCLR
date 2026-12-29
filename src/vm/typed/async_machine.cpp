#include "vm/typed/async_closed.h"
#include "vm/typed/async_machine.h"

#include "vm/typed/ambient.h"
#include "vm/typed/async_bind.h"
#include "vm/typed/custom_exception.h"
#include "vm/typed/delegate_bind.h"
#include "vm/typed/observer.h"

#include <algorithm>
#include <optional>
#include <string>

namespace novaclr::vm::typed {
namespace {

constexpr auto compiler = "System.Runtime.CompilerServices";
constexpr uint32_t mask = 0xffffffu;
// Preserve existing indices. Additional inputs, spills and distinct
// awaiter shapes all consume the same bounded set of extra indices.
constexpr uint32_t named_slots = static_cast<uint32_t>(AsyncField::ThirdSpill);
constexpr uint32_t field_limit = named_slots + 8;
constexpr uint32_t type_def = 0x02000000u;
constexpr uint32_t field_def = 0x04000000u;
constexpr uint32_t method_def = 0x06000000u;

struct Machine {
    uint32_t move_next = 0;
    uint32_t kickoff = 0;
    uint32_t constructor = 0;
    uint32_t fields[field_limit]{};
    Type types[field_limit]{};
    uint32_t inputs = 0;
    uint32_t input_slots[field_limit]{};
    const AsyncScalar* argument = nullptr;
    bool variable[field_limit]{};
    Type builder;
    Type awaiter;

    bool has_awaiter(Type type, std::optional<bool> projected = {}) const {
        if (type.kind != Kind::TaskAwaiter && type.kind != Kind::ConfiguredAwaiter) return false;
        for (uint32_t i = 0; i < field_limit; ++i)
            if (types[i] == type && (!projected || variable[i] == *projected)) return true;
        return false;
    }
};

bool plain_task(Shape& sig) {
    return sig.take({0x12}) && sig.runtime("Task", "System.Threading.Tasks");
}

bool kickoff_result(Shape& sig, Type builder) {
    const auto result = async_builder_result(builder);
    if (result.kind == Kind::Void) return sig.take({1});
    if (result == Type{Kind::TaskValue}) return plain_task(sig);
    if (result == Type{Kind::ValueTaskInt, 1})
        return sig.take({0x11}) && sig.runtime("ValueTask", "System.Threading.Tasks");
    return take_async_result(sig) == result;
}

Type source_argument(Shape& sig) {
    if (sig.take({0x12})) {
        if (sig.runtime("TaskCompletionSource", "System.Threading.Tasks")) return {Kind::TaskSource, 1};
        return {};
    }
    const auto type = async_type(sig, sig.module());
    return type.kind == Kind::TaskSource ? type : Type{};
}

Type input_type(Shape sig) {
    auto source = sig;
    const auto type = source_argument(source);
    if (type.kind == Kind::TaskSource && source.end()) return type;
    auto plain = sig;
    if (plain_task(plain) && plain.end()) return {Kind::TaskValue};
    const auto task = take_async_result(sig);
    return sig.end() ? task : Type{};
}

// Nested task and awaiter tags encode only Task<Task> and Task<Task<int>>.
// A Boolean input must not be interpreted as the existing nested Int32 tag.
bool nested_task_result(Type type) {
    return type == Type{Kind::TaskValue} || type == async_i32.task;
}

// A private spill or an exact kickoff parameter belongs to this invocation.
// A synchronization context remains restricted to private spills. The
// only public local class field is a checked instance method receiver.
Type captured_reference(const Module& m, Shape sig, metadata::FileRange field) {
    // An awaited cleanup can spill the active catch into a private
    // System.Object field. The verifier and executor both restrict its
    // contents to the original managed exception or null.
    auto spill = sig;
    if (spill.end({0x1c})) return {Kind::Object};
    // A named catch variable can survive an await independently of the
    // System.Object saved for a later rethrow. Preserve its declared token.
    auto caught = sig;
    uint32_t exception = 0;
    if (caught.take({0x12}) && (caught.type_ref(exception) || caught.type_def(exception)) &&
        caught.end() && exception_base(m, exception)) return {Kind::Exception, exception};
    // An await using resource can live in a private local class field
    // across both the body and its cleanup. Do not re-enter Module::type
    // while discovering the machine itself.
    auto resource = sig;
    if (resource.take({0x12}) && resource.runtime("IAsyncDisposable") && resource.end())
        return async_disposable;
    auto local = sig;
    uint32_t token = 0;
    if (local.take({0x12}) && local.type_def(token) && local.end() && allowed_instance(m, token)) {
        // Module construction already bounds and validates the local base
        // chain. Keep the exact leaf type and exclude special external bases.
        for (auto current = token; current >> 24 == 2; current = m.classes.at(current).base)
            if (m.classes.at(current).extends_object) return {Kind::Object, token};
    }
    auto flow = sig;
    const auto type = ambient::take_flow_reference(flow);
    if (type.kind != Kind::Void && flow.end()) return type;
    uint32_t ref = 0;
    if (sig.take({0x12}) && sig.type_ref(ref) && sig.end() &&
        ambient::framework(m, ref & mask) == ambient::sync) return ambient::sync;
    if (!sig.take({0x15, 0x12})) return {};
    // The field signature starts with FIELD. Match the remaining bytes to
    // the exact module-local TypeSpec used for construction and Invoke.
    const auto callback = delegate_spec(m, field.offset + 1, size_t{field.offset} + field.size);
    Signature invocation;
    DelegateFamily family{};
    if (!delegate_invocation(m, callback.token, invocation, &family) ||
        (family != DelegateFamily::Func && family != DelegateFamily::Action)) return {};
    return callback;
}

// Private locals can outlive a separate await. Keep the closed result,
// the awaiter and the corresponding reference or value task distinct.
Type task_spill(Shape sig, Type input) {
    if (input.kind == Kind::TaskValue || async_result_value(input)) return input;
    if (!sig.take({0x15, 0x12}) || !sig.runtime("Task`1", "System.Threading.Tasks") || !sig.take({1}))
        return {};
    const auto result = input_type(sig);
    if (!nested_task_result(result)) return {};
    return {Kind::TaskValue, result.token ? 2u : 4u};
}

// Plain scalars and fully checked task shapes can be mixed freely. Keep
// the existing restrictions on resources, delegate and context captures.
bool ordinary_input(Type type) {
    return type == Type{Kind::I32} || type == Type{Kind::I64} || type == Type{Kind::F64} ||
           type == Type{Kind::TaskValue} || type == Type{Kind::TaskSource, 1} || async_result_value(type) ||
           ((type.kind == Kind::TaskValue || type.kind == Kind::TaskSource) && async_scalar(type));
}

// Accept a single unconstrained parameter on both owners. A MethodSpec
// must also pass the ordinary metadata constraint and signature checks.
bool sole_parameter(const metadata::Tables& t, uint32_t owner) {
    uint32_t parameter = 0;
    for (uint32_t row = 1; row <= t.count(42); ++row) {
        if (t.get(42, row, 2) != owner) continue;
        if (parameter || t.get(42, row, 0) || t.get(42, row, 1)) return false;
        parameter = row;
    }
    if (!parameter) return false;
    for (uint32_t row = 1; row <= t.count(44); ++row)
        if (t.get(44, row, 0) == parameter) return false;
    return true;
}

// Field signatures use !0, even when accessed from a kickoff whose own
// local and MemberRef parents are constructed with !!0.
Type variable_field(Shape sig, const AsyncScalar* argument) {
    if (!argument) return {};
    if (sig.end({0x13, 0})) return argument->payload;
    auto task = sig;
    if (closed_async::take_task(task, *argument, 0x13) == argument->task && task.end()) return argument->task;
    if (!sig.take({0x15, 0x11})) return {};
    uint32_t ref = 0;
    if (!sig.type_ref(ref) || !sig.end({1, 0x13, 0})) return {};
    if (runtime_type(sig.module(), ref & mask, "AsyncTaskMethodBuilder`1", compiler))
        return argument->task_builder;
    if (runtime_type(sig.module(), ref & mask, "AsyncValueTaskMethodBuilder`1", compiler))
        return argument->value_builder;
    if (runtime_type(sig.module(), ref & mask, "TaskAwaiter`1", compiler)) return argument->task_awaiter;
    return {};
}

// Inspect the original field signatures without re-entering Module::type.
// Match public captures against the kickoff signature below.
bool fields(const Module& m, uint32_t first, uint32_t end, Machine& machine) {
    const auto& t = m.tables;
    uint32_t spills = 0;
    uint32_t next_extra = named_slots;
    bool ordinary = true;
    for (uint32_t row = first; row < end; ++row) {
        const auto field = t.blob(t.get(4, row, 2));
        Shape sig(m, field);
        if (!sig.take({6})) return false;
        const auto projected = variable_field(sig, machine.argument);
        const auto input = projected.kind == Kind::TaskValue ? projected : input_type(sig);
        auto plain = sig;
        auto non_generic = sig;
        auto yield = sig;
        uint32_t ref = 0;
        auto builder = sig;
        auto value = sig;
        auto value_awaiter = sig;
        Type type;
        AsyncField role;
        auto capture = t.get(4, row, 0) == 1 ? task_spill(sig, input) : Type{};
        if (projected.kind == Kind::I32 || projected.kind == Kind::I64) capture = projected;
        if (capture.kind == Kind::Void && input.kind == Kind::Void)
            capture = captured_reference(m, sig, field);
        // Keep the physical kind for both private spills and public
        // parameters. Only Int32 can be the state field.
        if (capture.kind == Kind::Void) {
            if (sig.end({10})) capture = {Kind::I64};
            else if (sig.end({13})) capture = {Kind::F64};
        }
        if (projected.kind == Kind::AsyncBuilder || projected.kind == Kind::TaskAwaiter) {
            type = projected;
            role = type.kind == Kind::AsyncBuilder ? AsyncField::Builder : AsyncField::Awaiter;
        } else if (capture.kind != Kind::Void || sig.end({8}) || (t.get(4, row, 0) == 1 && sig.end({2}))) {
            type = capture.kind != Kind::Void ? capture : Type{Kind::I32};
            if ((capture == ambient::sync || capture == Type{Kind::Object} || capture.kind == Kind::Exception) &&
                t.get(4, row, 0) != 1) return false;
            if (t.get(4, row, 0) == 1) {
                ++spills;
                role = spills == 1 ? AsyncField::Spill : spills == 2 ? AsyncField::SecondSpill : AsyncField::ThirdSpill;
            } else if (!machine.fields[0]) {
                if (type.kind != Kind::I32 || !sig.end({8})) return false;
                role = AsyncField::State;
            } else {
                role = ++machine.inputs == 1 ? AsyncField::Input : AsyncField::SecondInput;
            }
        } else if (yield.take({0x11}) && yield.type_ref(ref) && yield.end() &&
                   configured_plain_type(m, ref).kind == Kind::ConfiguredAwaiter) {
            type = configured_plain_type(m, ref);
            role = AsyncField::Awaiter;
        } else if (input.kind == Kind::TaskValue || input.kind == Kind::TaskSource ||
                   async_result_value(input)) {
            type = input;
            role = ++machine.inputs == 1 ? AsyncField::Input : AsyncField::SecondInput;
        } else if (builder.take({0x11}) && builder.type_ref(ref) && builder.end() &&
                   async_builder_ref(m, ref).kind == Kind::AsyncBuilder) {
            type = async_builder_ref(m, ref);
            role = AsyncField::Builder;
        } else if (value.take({0x11}) && value.runtime("ValueTaskAwaiter", compiler) && value.end()) {
            type = {Kind::TaskAwaiter, 6};
            role = AsyncField::Awaiter;
        } else if (value_awaiter.take({0x15, 0x11}) && value_awaiter.runtime("ValueTaskAwaiter`1", compiler) &&
                   value_awaiter.take({1})) {
            const auto* family = async_scalar_tail(value_awaiter);
            if (!family) return false;
            type = family->value_awaiter;
            role = AsyncField::Awaiter;
        } else if (non_generic.take({0x11}) && non_generic.runtime("TaskAwaiter", compiler) && non_generic.end()) {
            type = {Kind::TaskAwaiter};
            role = AsyncField::Awaiter;
        } else if (plain.take({0x15, 0x11}) && plain.runtime("TaskAwaiter`1", compiler) && plain.take({1})) {
            if (const auto* family = async_scalar_tail(plain)) type = family->task_awaiter;
            else if (plain.end({0x1d, 8})) type = {Kind::TaskAwaiter, 4};
            else {
                const auto result = input_type(plain);
                if (!nested_task_result(result)) return false;
                type = {Kind::TaskAwaiter, result.token ? 2u : 5u};
            }
            role = AsyncField::Awaiter;
        } else {
            type = async_type(sig, m);
            if (!sig.end()) return false;
            if (type.kind == Kind::AsyncBuilder) role = AsyncField::Builder;
            else if (type.kind == Kind::ConfiguredAwaiter) role = AsyncField::Awaiter;
            else return false;
        }
        if (role == AsyncField::Awaiter && machine.awaiter.kind != Kind::Void) {
            // TaskAwaiter<!0> and TaskAwaiter<int> remain distinct source
            // fields when T is int. Repeated declarations still fail.
            if (machine.has_awaiter(type, projected.kind != Kind::Void)) return false;
            role = AsyncField::SecondAwaiter;
        }
        const bool parameter = role == AsyncField::Input || role == AsyncField::SecondInput;
        if (parameter) ordinary = ordinary && ordinary_input(type);
        if (!ordinary && role == AsyncField::SecondInput) {
            const auto first_type = machine.types[machine.input_slots[0]];
            const bool resource_pair = (type == async_disposable && first_type == Type{Kind::I32}) ||
                                       (first_type == async_disposable && type == Type{Kind::I32});
            if (machine.inputs != 2 || (type != first_type && !resource_pair &&
                type.kind != Kind::Delegate && first_type.kind != Kind::Delegate &&
                !ambient::flow_reference(type) && !ambient::flow_reference(first_type))) return false;
        }
        auto index = static_cast<uint32_t>(role) - 1;
        if (machine.fields[index] && (role == AsyncField::ThirdSpill || role == AsyncField::SecondAwaiter ||
                                      role == AsyncField::SecondInput)) {
            if (next_extra == field_limit) return false;
            index = next_extra++;
        }
        if (parameter) machine.input_slots[machine.inputs - 1] = index;
        machine.variable[index] = projected.kind != Kind::Void;
        if (machine.argument && role == AsyncField::Builder && !machine.variable[index]) return false;
        if (role == AsyncField::Awaiter) machine.awaiter = type;
        if (role == AsyncField::Builder) machine.builder = type;
        const auto visibility = role == AsyncField::Awaiter || role >= AsyncField::Spill ? 1u : 6u;
        if (t.get(4, row, 0) != visibility || machine.fields[index]) return false;
        machine.fields[index] = field_def | row;
        machine.types[index] = type;
    }
    return machine.fields[0] && machine.fields[1] && machine.fields[3];
}

// A MemberRef to the external interface declares each slot. Resolve the
// local implementation by MethodImpl, never by a compiler-generated name.
bool dispatch(const Module& m, uint32_t rid, uint32_t first, Machine& machine) {
    const auto& t = m.tables;
    uint32_t contract = 0;
    for (uint32_t row = 1; row <= t.count(9); ++row) {
        if (t.get(9, row, 0) != rid) continue;
        const auto parent = t.get(9, row, 1);
        if (contract || (parent & 3u) != 1 || !runtime_type(m, parent >> 2, "IAsyncStateMachine", compiler)) {
            return false;
        }
        contract = parent >> 2;
    }
    if (!contract) return false;
    uint32_t setter = 0;
    for (uint32_t row = 1; row <= t.count(25); ++row) {
        if (t.get(25, row, 0) != rid) continue;
        const auto body = t.get(25, row, 1), declaration = t.get(25, row, 2);
        const auto method = body >> 1, member = declaration >> 1;
        if ((body & 1u) || !(declaration & 1u) || method < first || method >= first + 2 ||
            !member || member > t.count(10) || t.get(10, member, 0) != ((contract << 3) | 1u)) return false;
        const auto& impl = m.image.methods.at(method - 1);
        if (impl.flags != 0x1e1 || impl.impl_flags || !impl.il_size) return false;
        const auto name = t.string(t.get(10, member, 1));
        const auto matches = [&](Shape sig) {
            if (name == "MoveNext") return sig.end({0x20, 0, 1});
            uint32_t ref = 0;
            return name == "SetStateMachine" && sig.take({0x20, 1, 1, 0x12}) &&
                   sig.type_ref(ref) && (ref & mask) == contract && sig.end();
        };
        if (!matches(Shape(m, t.blob(t.get(10, member, 2)))) ||
            !matches(Shape(m, t.blob(t.get(6, method, 4))))) return false;
        auto& target = name == "MoveNext" ? machine.move_next : setter;
        if (target) return false;
        target = method_def | method;
    }
    return machine.move_next && setter && machine.move_next != setter;
}

// AsyncStateMachineAttribute serializes a System.Type as a UTF-8 SerString.
// Require the exact local nested type, canonical length and no named arguments.
bool serialized_type(const Module& m, metadata::FileRange data, const std::string& name) {
    if (data.size < 5) return false;
    const auto* p = m.image.bytes.data() + data.offset;
    if (p[0] != 1 || p[1] || p[data.size - 1] || p[data.size - 2] || p[2] >= 0xe0) return false;
    const size_t width = p[2] < 0x80 ? 1 : (p[2] < 0xc0 ? 2 : 4);
    if (data.size != name.size() + width + 4) return false;
    uint32_t length = p[2] & (width == 1 ? 0x7fu : width == 2 ? 0x3fu : 0x1fu);
    for (size_t i = 1; i < width; ++i) length = (length << 8) | p[2 + i];
    return !(width == 2 && length < 0x80) && !(width == 4 && length < 0x4000) &&
           length == name.size() && std::string_view(reinterpret_cast<const char*>(p + 2 + width), length) == name;
}

bool take_input(Shape& entry, Type input) {
    if (ambient::flow_reference(input)) return ambient::take_flow_reference(entry) == input;
    if (input.kind == Kind::Delegate) {
        // Compare the complete closed delegate including its TypeRef.
        const auto& m = entry.module();
        const auto spec = m.tables.blob(m.tables.get(0x1b, input.token & mask, 0));
        for (size_t byte = 0; byte < spec.size; ++byte)
            if (!entry.take({m.image.bytes[spec.offset + byte]})) return false;
        return true;
    }
    if (input == async_disposable) return entry.take({0x12}) && entry.runtime("IAsyncDisposable");
    if (input.kind == Kind::I32) return entry.take({8});
    if (input.kind == Kind::I64) return entry.take({10});
    if (input.kind == Kind::F64) return entry.take({13});
    if (input.kind == Kind::TaskSource) return source_argument(entry) == input;
    if (input == Type{Kind::TaskValue}) return plain_task(entry);
    return (input.kind == Kind::TaskValue || async_result_value(input)) && take_async_result(entry) == input;
}

// Release compilers may lay out captured parameters in first-use order.
// Each complete signature consumes exactly one remaining field, even for
// duplicate closed types. Verified stfld instructions determine the mapping.
bool kickoff_inputs(Shape entry, const Machine& machine) {
    bool matched[field_limit]{};
    for (uint32_t i = 0; i < machine.inputs; ++i) {
        uint32_t candidate = 0;
        for (; candidate < machine.inputs; ++candidate) {
            const auto slot = machine.input_slots[candidate];
            auto probe = entry;
            if (matched[slot]) continue;
            const auto type = machine.types[slot];
            if (machine.variable[slot]) {
                if (type == machine.argument->payload) {
                    if (!probe.take({0x1e, 0})) continue;
                } else if (closed_async::take_task(probe, *machine.argument, 0x1e) != type) continue;
            } else if (!take_input(probe, type)) continue;
            matched[slot] = true;
            entry.commit(probe);
            break;
        }
        if (candidate == machine.inputs) return false;
    }
    return entry.end();
}

// Reconstruct the exact serialized name of a machine nested inside a
// local resource class. The image reader validates the enclosing links.
bool machine_name(const Module& m, uint32_t outer, uint32_t rid, std::string& name) {
    const auto& t = m.tables;
    uint32_t path[64];
    uint32_t depth = 0;
    for (uint32_t token = type_def | outer; token; ) {
        const auto found = m.classes.find(token);
        if (depth == 64 || found == m.classes.end() || found->second.generic) return false;
        const auto parent = found->second.enclosing;
        const auto ns = t.string(t.get(2, token & mask, 2));
        if (((found->second.attributes & 7u) > 1) != (parent != 0) || (parent && !ns.empty())) return false;
        if (!parent && !ns.empty()) {
            name += ns;
            name += '.';
        }
        path[depth++] = token & mask;
        token = parent;
    }
    while (depth) {
        name += t.string(t.get(2, path[--depth], 1));
        name += '+';
    }
    name += t.string(t.get(2, rid, 1));
    return true;
}

bool provenance(const Module& m, uint32_t rid, Machine& machine) {
    const auto& t = m.tables;
    uint32_t outer = 0;
    for (uint32_t row = 1; row <= t.count(41); ++row) {
        if (t.get(41, row, 0) != rid) continue;
        if (outer) return false;
        outer = t.get(41, row, 1);
    }
    std::string name;
    if (!outer || outer == rid || outer > t.count(2) || !machine_name(m, outer, rid, name)) return false;
    const auto first = t.get(2, outer, 5);
    const auto end = outer == t.count(2) ? t.count(6) + 1 : t.get(2, outer + 1, 5);
    bool generated = false, kickoff = false;
    for (uint32_t row = 1; row <= t.count(12); ++row) {
        const auto owner = t.get(12, row, 0);
        const bool type = owner == ((rid << 5) | 3u);
        const auto method = owner >> 5;
        if (!type && ((owner & 31u) || method < first || method >= end)) continue;
        const auto ctor = t.get(12, row, 1);
        const auto member = ctor >> 3;
        if ((ctor & 7u) != 3 || !member || member > t.count(10)) continue;
        const auto parent = t.get(10, member, 0);
        if ((parent & 7u) != 1 || !runtime_type(m, parent >> 3,
            type ? "CompilerGeneratedAttribute" : "AsyncStateMachineAttribute", compiler)) continue;
        if (t.string(t.get(10, member, 1)) != ".ctor") return false;
        Shape sig(m, t.blob(t.get(10, member, 2)));
        const auto data = t.blob(t.get(12, row, 2));
        if (type) {
            if (generated || !sig.end({0x20, 0, 1}) || !Shape(m, data).end({1, 0, 0, 0})) return false;
            generated = true;
        } else if (serialized_type(m, data, name)) {
            Shape entry(m, t.blob(t.get(6, method, 4)));
            if (kickoff || !sig.take({0x20, 1, 1, 0x12}) || !sig.runtime("Type") || !sig.end()) return false;
            if (t.get(6, method, 2) & 0x10u) {
                const auto count = static_cast<uint8_t>(machine.inputs);
                if (machine.argument) {
                    if (!sole_parameter(t, (method << 1) | 1u) || !entry.take({0x10, 1, count}) ||
                        closed_async::take_task(entry, *machine.argument, 0x1e) !=
                            async_builder_result(machine.builder))
                        return false;
                } else if (!entry.take({0, count}) || !kickoff_result(entry, machine.builder)) return false;
                if (!kickoff_inputs(entry, machine)) return false;
            } else {
                if (machine.argument) return false;
                // Parameterless instance methods capture their receiver,
                // which is implicit in the signature. Bind its exact owner.
                constexpr auto input = static_cast<uint32_t>(AsyncField::Input) - 1;
                if (machine.inputs != 1 || machine.types[input] != Type{Kind::Object, type_def | outer} ||
                    !entry.take({0x20, 0}) || !kickoff_result(entry, machine.builder) || !entry.end())
                    return false;
            }
            machine.kickoff = method_def | method;
            kickoff = true;
        }
    }
    return generated && kickoff;
}

// An unoptimized C# state machine may be a sealed class. Only the
// compiler's empty System.Object forwarding constructor may be projected.
// Do not skip user instructions, initializers or exception regions.
bool forwarding_constructor(const Module& m, uint32_t row) {
    const auto& ctor = m.image.methods.at(row - 1);
    const auto& t = m.tables;
    if (ctor.name != ".ctor" || ctor.flags != 0x1886 || ctor.impl_flags || ctor.has_sections ||
        ctor.local_signature || !ctor.max_stack || (ctor.il_size != 7 && ctor.il_size != 8) ||
        !Shape(m, t.blob(t.get(6, row, 4))).end({0x20, 0, 1})) return false;
    const auto* il = m.image.bytes.data() + ctor.il_offset;
    if (il[0] != 0x02 || il[1] != 0x28 || il[5] != 0x0a ||
        (ctor.il_size == 8 && il[6]) || il[ctor.il_size - 1] != 0x2a) return false;
    const uint32_t ref = il[2] | (uint32_t{il[3]} << 8) | (uint32_t{il[4]} << 16);
    if (!ref || ref > t.count(10)) return false;
    const auto parent = t.get(10, ref, 0);
    return (parent & 7u) == 1 && runtime_type(m, parent >> 3, "Object") &&
           t.string(t.get(10, ref, 1)) == ".ctor" &&
           Shape(m, t.blob(t.get(10, ref, 2))).end({0x20, 0, 1});
}

bool inspect(const Module& m, uint32_t token, Machine& machine) {
    const auto& t = m.tables;
    machine.argument = closed_async::family(token);
    token = closed_async::definition(token);
    const auto rid = token & mask;
    if (token >> 24 != 2 || !rid || rid > t.count(2) || t.get(2, rid, 0) != 0x100103 ||
        !t.string(t.get(2, rid, 2)).empty()) return false;
    const auto base = t.get(2, rid, 3);
    if ((base & 3u) != 1) return false;
    const bool reference = runtime_type(m, base >> 2, "Object");
    if (!reference && !runtime_type(m, base >> 2, "ValueType")) return false;
    const auto field = t.get(2, rid, 4), method = t.get(2, rid, 5);
    const auto next_field = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    const auto next_method = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    if (!field || !method || next_field < field + 3 || next_field > field + field_limit ||
        next_method != method + (reference ? 3u : 2u) ||
        next_field - 1 > t.count(4) || next_method - 1 > m.image.methods.size()) return false;
    if (reference) {
        if (!forwarding_constructor(m, method)) return false;
        machine.constructor = method_def | method;
    }
    if (machine.argument) {
        if (reference || !sole_parameter(t, rid << 1)) return false;
    } else {
        for (uint32_t i = 1; i <= t.count(42); ++i)
            if (t.get(42, i, 2) == (rid << 1)) return false;
    }
    return fields(m, field, next_field, machine) && dispatch(m, rid, method + reference, machine) &&
           provenance(m, rid, machine);
}

}  // namespace

uint32_t async_move_next(const Module& module, uint32_t token) {
    Machine machine;
    return inspect(module, token, machine) ? machine.move_next : 0;
}

uint32_t async_machine_kickoff(const Module& module, uint32_t token) {
    Machine machine;
    return inspect(module, token, machine) ? machine.kickoff : 0;
}

bool async_machine_class(const Module& module, uint32_t token) {
    Machine machine;
    return inspect(module, token, machine) && machine.constructor;
}

bool bind_async_constructor(const Module& module, uint32_t token, Call& result) {
    if (token >> 24 != 6) return false;
    const auto owner = module.owners.find(token);
    Machine machine;
    if (owner == module.owners.end() || !inspect(module, owner->second, machine) || token != machine.constructor)
        return false;
    result = {{{}, {}, true}, {Kind::AsyncMachine, owner->second}, token, Builtin::AsyncOperation,
              static_cast<uint32_t>(AsyncOp::MachineCtor)};
    return true;
}

bool async_machine_type(const Module& module, uint32_t token) {
    return async_move_next(module, token) != 0;
}

Type async_machine_awaiter(const Module& module, uint32_t token) {
    Machine machine;
    return inspect(module, token, machine) ? machine.awaiter : Type{};
}

bool async_machine_has_awaiter(const Module& module, uint32_t token, Type type) {
    Machine machine;
    return inspect(module, token, machine) && machine.has_awaiter(type);
}

Type async_machine_builder(const Module& module, uint32_t token) {
    Machine machine;
    return inspect(module, token, machine) ? machine.builder : Type{};
}

bool bind_async_field(const Module& module, uint32_t token, Call& result) {
    bool input = false;
    return bind_async_field(module, token, result, input);
}

bool bind_async_field(const Module& module, uint32_t token, Call& result, bool& input) {
    if (token >> 24 != 4) return false;
    const auto owner = module.owners.find(token);
    if (owner == module.owners.end()) return false;
    Machine machine;
    if (!inspect(module, owner->second, machine)) return false;
    for (uint32_t i = 0; i < field_limit; ++i) {
        if (machine.fields[i] != token) continue;
        input = false;
        for (uint32_t j = 0; j < machine.inputs; ++j)
            if (machine.input_slots[j] == i) input = true;
        result = {{machine.types[i], {}, true}, {Kind::AsyncMachine, owner->second},
                  token, Builtin::AsyncField, i + 1};
        return true;
    }
    return false;
}

uint32_t closed_async::scope(const Module& module, const Function& fn) {
    if (fn.origin || !fn.method) return 0;
    if (fn.signature.instance) {
        const auto key = owner(fn);
        if (!family(key) || !fn.owner_instance || async_move_next(module, key) != fn.method->token) return 0;
        return key;
    }
    if (fn.method_arguments.size() != 1 || !fn.declaring_arguments.empty() ||
        fn.method->calling_convention != 0x10 || !(fn.method->flags & 0x10u)) return 0;
    const auto* argument = scalar(fn.method_arguments.front());
    if (!argument) return 0;
    uint32_t key = 0;
    for (const auto type : fn.locals) {
        if (type.kind != Kind::AsyncMachine || family(type.token) != argument) continue;
        if (key || async_machine_kickoff(module, type.token) != fn.method->token) return 0;
        key = type.token;
    }
    return key;
}

bool closed_async::bind_field(const Module& module, const Function& fn, uint32_t token, Call& result, bool& input) {
    const auto& t = module.tables;
    const auto row = token & mask;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    const auto spec = parent >> 3;
    if ((parent & 7u) != 4 || !spec || spec > t.count(27)) return false;
    Shape signature(module, t.blob(t.get(27, spec, 0)));
    const uint8_t variable = fn.signature.instance ? 0x13 : 0x1e;
    uint32_t type = 0;
    if (!signature.take({0x15, 0x11}) || !signature.type_def(type) || !signature.end({1, variable, 0}))
        return false;
    const auto key = scope(module, fn);
    if (!key) return false;
    if (definition(key) != type) {
        if (async_machine_type(module, machine(type, family(key)->payload)))
            throw metadata::ParseError{3, 0, "mismatched closed async field owner"};
        return false;
    }
    Machine info;
    if (!inspect(module, key, info)) return false;

    // Resolve the MemberRef on this exact constructed parent. The kickoff
    // and MoveNext normally use different references to the same field.
    const auto name = t.string(t.get(10, row, 1));
    const auto source = t.blob(t.get(10, row, 2));
    bool found = false;
    for (uint32_t i = 0; i < field_limit; ++i) {
        const auto rid = info.fields[i] & mask;
        if (!rid || t.string(t.get(4, rid, 1)) != name) continue;
        const auto def = t.blob(t.get(4, rid, 2));
        const auto* bytes = module.image.bytes.data();
        if (def.size != source.size || !std::equal(bytes + def.offset, bytes + def.offset + def.size,
                                                   bytes + source.offset)) continue;
        if (found) throw metadata::ParseError{3, 0, "ambiguous closed async field"};
        found = true;
        input = false;
        for (uint32_t j = 0; j < info.inputs; ++j)
            if (info.input_slots[j] == i) input = true;
        result = {{info.types[i], {}, true}, {Kind::AsyncMachine, key}, field(key, rid), Builtin::AsyncField, i + 1};
    }
    if (!found) throw metadata::ParseError{3, 0, "invalid closed async field signature"};
    return true;
}

}  // namespace novaclr::vm::typed
