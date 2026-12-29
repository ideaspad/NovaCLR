#include "vm/typed/observer.h"

#include "vm/typed/dispatch.h"
#include "vm/typed/linq.h"

#include <utility>

namespace novaclr::vm::typed {
namespace {

enum class Operation : uint32_t { Next, Completed, Error, Subscribe, Dispose, DisposeAsync };
constexpr uint32_t mask = 0x00ffffffu;

Type contract(const Module& module, uint32_t table, uint32_t rid) {
    if (!rid || rid > module.tables.count(table)) return {};
    if (table == 1) {
        if (runtime_type(module, rid, "IAsyncDisposable")) return async_disposable;
        return runtime_type(module, rid, "IDisposable") ? subscription : Type{};
    }
    Shape type(module, module.tables.blob(module.tables.get(27, rid, 0)));
    if (!type.take({0x15, 0x12})) return {};
    auto observer = type;
    if (observer.runtime("IObserver`1") && observer.end({1, 8})) return observer_int;
    if (type.runtime("IObservable`1") && type.end({1, 8})) return observable_int;
    return {};
}

bool subscribe_signature(Shape shape, bool implementation) {
    if (!shape.take({0x20, 1, 0x12}) || !shape.runtime("IDisposable") ||
        !shape.take({0x15, 0x12}) || !shape.runtime("IObserver`1")) return false;
    return implementation ? shape.end({1, 8}) : shape.end({1, 0x13, 0});
}

bool dispose_async_signature(Shape shape) {
    return shape.take({0x20, 0, 0x11}) && shape.runtime("ValueTask", "System.Threading.Tasks") && shape.end();
}

bool matches(const Module& module, uint32_t row, Operation op) {
    Shape shape(module, module.tables.blob(module.tables.get(6, row, 4)));
    switch (op) {
    case Operation::Next: return shape.end({0x20, 1, 1, 8});
    case Operation::Completed:
    case Operation::Dispose: return shape.end({0x20, 0, 1});
    case Operation::DisposeAsync: return dispose_async_signature(shape);
    case Operation::Error:
        return shape.take({0x20, 1, 1, 0x12}) && shape.runtime("Exception") && shape.end();
    case Operation::Subscribe: return subscribe_signature(shape, true);
    }
    return false;
}

bool virtual_disposal(Operation op, uint16_t flags) {
    return (op == Operation::Dispose || op == Operation::DisposeAsync) && !(flags & 0x0020u);
}

uint32_t checked_body(const Module& module, uint32_t row, uint32_t type, Operation op, bool explicit_body) {
    if (!row || row > module.image.methods.size()) {
        throw metadata::ParseError{3, module.tables.count_offset(6), "observer: invalid implementation"};
    }
    const auto& body = module.image.methods[row - 1];
    // A public implicit disposal method may declare a class slot. Its body
    // and all overrides are checked by the ordinary class dispatcher.
    const bool class_slot = !explicit_body && virtual_disposal(op, body.flags);
    if (module.owners.at(body.token) != type || (body.flags & (class_slot ? 0x0050u : 0x0450u)) != 0x0040u ||
        (!explicit_body && (body.flags & 7u) != 6u) || !matches(module, row, op)) {
        throw metadata::ParseError{3, body.signature_offset, "observer: invalid implementation signature"};
    }
    if (!class_slot && (!body.il_size || (body.impl_flags & 0x27) || !(body.flags & 0x0020u))) {
        throw metadata::ParseError{5, body.signature_offset, "observer: non-final or external implementation"};
    }
    return body.token;
}

}  // namespace

void index_observer_contracts(Module& module) {
    const auto& tables = module.tables;
    for (uint32_t row = 1; row <= tables.count(9); ++row) {
        const auto coded = tables.get(9, row, 1);
        if ((coded & 3) != 1 && (coded & 3) != 2) continue;
        const auto face = contract(module, (coded & 3) == 1 ? 1u : 27u, coded >> 2);
        if (!observer_type(face)) continue;
        auto& cls = module.classes.at(0x02000000u | tables.get(9, row, 0));
        if (cls.generic || cls.value_type || cls.is_interface) continue;
        if (observer_contract(cls, face)) {
            throw metadata::ParseError{3, tables.offset(9, row, 1), "observer: duplicate contract"};
        }
        cls.observer_contracts |= static_cast<uint8_t>(1u << (face.token - observer_int.token));
    }
}

bool bind_observer(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity) return false;
    const auto parent = request.parent & 7;
    if (parent != 1 && parent != 4) return false;
    const auto owner = contract(request.module, parent == 1 ? 1u : 27u, request.parent >> 3);
    auto shape = request.shape;
    const auto bind = [&](Operation op, Type output, std::vector<Type> parameters) {
        result = {{output, std::move(parameters), true}, owner, request.token,
                  Builtin::Observer, static_cast<uint32_t>(op)};
        return true;
    };
    if (owner == observer_int) {
        if (request.name == "OnNext" && shape.end({0x20, 1, 1, 0x13, 0})) {
            return bind(Operation::Next, {}, {{Kind::I32}});
        }
        if (request.name == "OnCompleted" && shape.end({0x20, 0, 1})) {
            return bind(Operation::Completed, {}, {});
        }
        uint32_t exception = 0;
        if (request.name == "OnError" && shape.take({0x20, 1, 1, 0x12}) &&
            shape.runtime("Exception", "System", &exception) && shape.end()) {
            return bind(Operation::Error, {}, {{Kind::Exception, exception}});
        }
    } else if (owner == observable_int && request.name == "Subscribe" && subscribe_signature(shape, false)) {
        return bind(Operation::Subscribe, subscription, {observer_int});
    } else if (owner == subscription && request.name == "Dispose" && shape.end({0x20, 0, 1})) {
        return bind(Operation::Dispose, {}, {});
    } else if (owner == async_disposable && request.name == "DisposeAsync" && dispose_async_signature(shape)) {
        return bind(Operation::DisposeAsync, {Kind::ValueTaskInt, 1}, {});
    }
    return false;
}

// LINQ and Task.WhenEach already share this exact MemberRef. Preserve
// their binding and route only ordinary heap receivers to application IL.
bool async_dispose_slot(const Call& call) {
    return call.builtin == Builtin::LinqArray && call.id == static_cast<uint32_t>(LinqOp::AsyncDispose) &&
           call.owner == Type{Kind::AsyncCursor} && call.signature.instance && call.signature.parameters.empty() &&
           call.signature.result == Type{Kind::ValueTaskInt, 1};
}

std::map<uint32_t, uint32_t> observer_targets(const Module& module, const Call& bound) {
    const auto& t = module.tables;
    const auto face = async_dispose_slot(bound) ? async_disposable : bound.owner;
    const auto op = face == async_disposable ? Operation::DisposeAsync : static_cast<Operation>(bound.id);
    const auto name = t.string(t.get(10, bound.method & mask, 1));
    std::map<uint32_t, uint32_t> implementations;
    // MethodImpl binds the exact external declaration. Its body name is irrelevant.
    for (uint32_t row = 1; row <= t.count(25); ++row) {
        const auto type = 0x02000000u | t.get(25, row, 0);
        if (!observer_contract(module.classes.at(type), face)) continue;
        const auto declaration = t.get(25, row, 2);
        if (!(declaration & 1u)) continue;
        const auto ref = declaration >> 1;
        Call signature;
        if (!ref || ref > t.count(10) || t.string(t.get(10, ref, 1)) != name ||
            !bind_observer({module, 0x0a000000u | ref, 0, t.get(10, ref, 0), name,
                            Shape(module, t.blob(t.get(10, ref, 2))), false, false}, signature) ||
            signature.owner != face || signature.id != static_cast<uint32_t>(op)) continue;
        const auto body = t.get(25, row, 1);
        if ((body & 1) || !implementations.emplace(type, checked_body(module, body >> 1, type, op, true)).second) {
            throw metadata::ParseError{3, t.offset(25, row, 1), "observer: invalid MethodImpl"};
        }
    }
    for (const auto& [type, cls] : module.classes) {
        // Only local TypeDefs can index this module's MethodDef ranges.
        // Projected receivers carry slots checked in their own image.
        if (type >> 24 != 2 || !observer_contract(cls, face) || implementations.count(type)) continue;
        const auto rid = type & mask;
        const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        for (auto row = t.get(2, rid, 5); row < end; ++row) {
            if (t.string(t.get(6, row, 3)) != name || !matches(module, row, op)) continue;
            if (!implementations.emplace(type, checked_body(module, row, type, op, false)).second) {
                throw metadata::ParseError{3, t.offset(6, row, 3), "observer: ambiguous implementation"};
            }
        }
    }
    std::map<uint32_t, std::map<uint32_t, uint32_t>> slots;
    std::map<uint32_t, uint32_t> targets;
    for (const auto& [type, cls] : module.classes) {
        if (type >> 24 != 2 || !cls.instance_supported || cls.abstract || cls.value_type ||
            cls.is_interface) continue;
        for (auto owner = type; module.classes.count(owner); owner = module.classes.at(owner).base) {
            if (!observer_contract(module.classes.at(owner), face)) continue;
            const auto body = implementations.find(owner);
            if (body == implementations.end()) {
                const auto local = owner >> 24 == 2 ? owner : type;
                throw metadata::ParseError{5, t.offset(2, local & mask, 0),
                                           "observer: unsupported inherited implementation"};
            }
            auto method = body->second;
            if (virtual_disposal(op, module.image.methods.at((method & mask) - 1).flags)) {
                // A hidden method must not replace the inherited interface
                // slot. Resolve each declaration once for all receivers.
                auto [slot, inserted] = slots.try_emplace(method);
                if (inserted) slot->second = virtual_targets(module, method);
                const auto target = slot->second.find(type);
                if (target == slot->second.end() || dispatch_fault(target->second))
                    throw metadata::ParseError{3, t.offset(2, type & mask, 0), "observer: missing class slot"};
                method = target->second;
            }
            targets.emplace(type, method);
            break;
        }
    }
    return targets;
}

}  // namespace novaclr::vm::typed
