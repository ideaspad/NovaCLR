#ifndef NOVACLR_VM_TYPED_METER_LISTENER_H
#define NOVACLR_VM_TYPED_METER_LISTENER_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::metric {

inline constexpr auto identity =
    "System.Diagnostics.DiagnosticSource, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
inline constexpr auto ns = "System.Diagnostics.Metrics";
inline constexpr Type meter{Kind::ProcessStartInfo, 35};
inline constexpr Type listener{Kind::ProcessStartInfo, 39};
inline constexpr Type instrument{Kind::ProcessStartInfo, 40};
inline constexpr Type counter{Kind::ProcessStartInfo, 41};
inline constexpr Type balance{Kind::ProcessStartInfo, 42};
inline constexpr Type gauge{Kind::ProcessStartInfo, 43};
inline constexpr Type histogram{Kind::ProcessStartInfo, 44};

inline bool accepts(Type expected, Type actual) {
    return expected == instrument && (actual == counter || actual == balance || actual == gauge || actual == histogram);
}

inline Type family(const Module& module, uint32_t token) {
    if (token >> 24 != 1) return {};
    const auto row = token & 0xffffffu;
    if (assembly_type_ref(module, row, "Counter`1", ns, identity)) return counter;
    if (assembly_type_ref(module, row, "UpDownCounter`1", ns, identity)) return balance;
    if (assembly_type_ref(module, row, "Gauge`1", ns, identity)) return gauge;
    if (assembly_type_ref(module, row, "Histogram`1", ns, identity)) return histogram;
    return {};
}

inline Type owner(const Module& module, uint32_t row) {
    if (assembly_type_ref(module, row, "MeterListener", ns, identity)) return listener;
    if (assembly_type_ref(module, row, "Instrument", ns, identity)) return instrument;
    return {};
}

enum class Operation : uint32_t {
    Create, Factory = 0x20000, Enable, Disable, Dispose, Name, Unit, Description, Meter, Enabled, Observable
};

inline bool handles(const Call& call) {
    return call.builtin == Builtin::ProcessStart &&
           (call.owner == instrument || call.owner == listener ||
            (call.owner == meter && call.id == static_cast<uint32_t>(Operation::Factory)));
}

// The generic MethodSpec must close the one argument over Int32; the returned
// instrument has to use that same method parameter. Other numeric types must
// keep their own identity and are rejected before projecting a local handle.
inline bool bind(const BindingRequest& request, Call& result) {
    if (request.forwarding_exception || request.int_comparer || (request.parent & 7u) != 1) return false;
    using Op = Operation;
    const auto row = request.parent >> 3;
    const auto& module = request.module;
    const auto type = request.instantiated ? meter : owner(module, row);
    if (type.kind == Kind::Void) return false;
    const auto name = request.name;
    auto shape = request.shape;
    constexpr Type text{Kind::String}, integer{Kind::I32}, object{Kind::Object};
    const auto project = [&](Op op, Type returned, std::initializer_list<Type> args = {}) {
        result = {{returned, args, true}, type, request.token, Builtin::ProcessStart, static_cast<uint32_t>(op)};
        return true;
    };
    uint32_t token = 0;
    if (type == meter) {
        if (request.method_arity != 1 || request.method_argument_tag != 8 || request.method_argument_token ||
            !assembly_type_ref(module, row, "Meter", ns, identity)) return false;
        const bool single = shape.take({0x30, 1, 1});
        if ((!single && !shape.take({0x30, 1, 3})) || !shape.take({0x15, 0x12}) || !shape.type_ref(token) ||
            !shape.take({1, 0x1e, 0})) return false;
        const auto returned = family(module, token);
        if (single) {
            if (!shape.end({14}) || !((name == "CreateGauge" && returned == gauge) ||
                                     (name == "CreateHistogram" && returned == histogram))) return false;
            return project(Op::Factory, returned, {text});
        }
        if (!shape.end({14, 14, 14}) || !((name == "CreateCounter" && returned == counter) ||
                                          (name == "CreateUpDownCounter" && returned == balance) ||
                                          (name == "CreateHistogram" && returned == histogram))) return false;
        return project(Op::Factory, returned, {text, text, text});
    }
    if (type == listener) {
        if (name == ".ctor" && shape.end({0x20, 0, 1})) return project(Op::Create, {});
        if (name == "Dispose" && shape.end({0x20, 0, 1})) return project(Op::Dispose, {});
        if (name == "EnableMeasurementEvents" && shape.take({0x20, 2, 1, 0x12}) &&
            shape.type_ref(token) && owner(module, token & 0xffffffu) == instrument && shape.end({0x1c}))
            return project(Op::Enable, {}, {instrument, object});
        if (name == "DisableMeasurementEvents" && shape.take({0x20, 1, 0x1c, 0x12}) &&
            shape.type_ref(token) && owner(module, token & 0xffffffu) == instrument && shape.end())
            return project(Op::Disable, object, {instrument});
        return false;
    }
    if (shape.end({0x20, 0, 14})) {
        if (name == "get_Name") return project(Op::Name, text);
        if (name == "get_Unit") return project(Op::Unit, text);
        if (name == "get_Description") return project(Op::Description, text);
    }
    if (name == "get_Meter" && shape.take({0x20, 0, 0x12}) && shape.type_ref(token) &&
        assembly_type_ref(module, token & 0xffffffu, "Meter", ns, identity) && shape.end())
        return project(Op::Meter, meter);
    if (name == "get_Enabled" && shape.end({0x20, 0, 2})) return project(Op::Enabled, integer);
    if (name == "get_IsObservable" && shape.end({0x20, 0, 2})) return project(Op::Observable, integer);
    return false;
}

} // namespace novaclr::vm::typed::metric

#endif
