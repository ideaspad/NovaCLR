#ifndef NOVACLR_VM_TYPED_STATIC_CLASS_GRAPH_H
#define NOVACLR_VM_TYPED_STATIC_CLASS_GRAPH_H

#include "vm/typed/array_identity.h"
#include "vm/typed/imported_static_value.h"
#include "vm/typed/plan.h"

#include <algorithm>
#include <map>
#include <set>
#include <vector>

namespace novaclr::vm::typed::static_class_graph {

// A view has one concrete descriptor in each image. A subclass, a custom
// finalizer or a user-defined type initializer needs another execution path.
inline bool supported(const Class& type) {
    return type.instance_supported && type.sealed && type.extends_object && !type.abstract &&
           !type.generic && !type.initializer && !type.enclosing && (type.attributes & 7u) == 1;
}

inline bool scalar(Type type) {
    return type == Type{Kind::I32} || type == Type{Kind::I64} ||
           type == Type{Kind::F32} || type == Type{Kind::F64};
}

inline bool projected_initializer(const Plan& plan) {
    if (!plan.reference_statics || !plan.dependencies || !plan.methods.at(plan.entry).owner_instance) return false;
    return std::any_of(plan.fields.begin(), plan.fields.end(), [](const auto& entry) {
        return imported_static_value::projected(entry.second.type);
    });
}

// Start at closed static values, not every TypeRef loaded by the
// instance importer. Projected fields and constructors must be reachable
// from a persistent slot even when a class graph contains a cycle.
struct InitializerViews {
    std::set<uint32_t> values, classes;

    bool collect(const Plan& plan) {
        std::map<uint32_t, std::vector<Type>> children;
        std::vector<uint32_t> pending;
        for (const auto& item : plan.fields) {
            const auto& field = item.second;
            if (field.is_static) {
                if (field.owner_instance && field.type.kind == Kind::Struct && values.insert(field.type.token).second)
                    pending.push_back(field.type.token);
            } else if (field.type.token >> 24 == 1 && (field.type.kind == Kind::Struct ||
                       field.type.kind == Kind::Object)) {
                children[field.owner].push_back(field.type);
            }
        }
        for (size_t i = 0; i < pending.size(); ++i) {
            const auto found = children.find(pending[i]);
            if (found == children.end()) continue;
            for (const auto child : found->second) {
                if (child.kind == Kind::Struct) {
                    if (!values.insert(child.token).second) continue;
                } else {
                    if (!classes.insert(child.token).second) continue;
                    const auto info = plan.classes.find(child.token);
                    if (classes.size() > 256 || info == plan.classes.end() || !supported(info->second) ||
                        !info->second.interfaces.empty()) return false;
                }
                pending.push_back(child.token);
            }
        }
        return true;
    }
};

// A defining-image initializer may allocate complete local class graphs.
// Modules may use guarded scalar fields and verified scalar methods.
// An ordinary type may read an imported readonly string through the
// defining pool's checked projection, never through another heap's raw ID.
inline bool local_initializer(const Plan& plan) {
    const auto& entry = plan.methods.at(plan.entry);
    const bool module = entry.owner == 0x02000001u;
    if ((!module && !plan.reference_statics) || !plan.finalizers.empty()) return false;
    if (!plan.external.empty() || !plan.linked_calls.empty() || !plan.sequences.empty()) return false;
    // A .cctor can observe a sibling closure while it is still running.
    // During module initialization a peer may observe partially initialized
    // scalar slots. Never move an object ID into the suspended peer's heap.
    for (const auto& item : plan.closed_owners) {
        const auto& owner = item.second;
        if (!owner.defining_image && !owner.generation) continue;
        if (!owner.defining_image || owner.defining_image == plan.image ||
            !owner.generation || owner.generation != plan.dependencies.get()) return false;
        if (!module && (entry.owner_instance || owner.identity.size() != 1)) return false;
    }
    // Only a verified nested value can introduce a projected object into
    // a closed initializer. The declaring heap owns all its static slots.
    const bool projected = !module && projected_initializer(plan);
    InitializerViews views;
    if (projected && !views.collect(plan)) return false;
    bool root = false;
    for (const auto& item : plan.fields) {
        const auto& field = item.second;
        if (field.owner >> 24 == 1 && projected) {
            if (field.is_static || field.owner_instance ||
                field.definition != (0x04000000u | (item.first & 0xffffu))) return false;
            const bool value = imported_static_value::member(item.first);
            if (value ? !views.values.count(field.owner) :
                (item.first >> 24 != 0xe3 || !views.classes.count(field.owner))) return false;
            if (scalar(field.type) || (value && (field.type == Type{Kind::String} ||
                imported_static_value::projected(field.type)))) continue;
            if (field.type.kind != Kind::Object || !views.classes.count(field.type.token)) return false;
            continue;
        }
        if (field.owner >> 24 != 2) return false;
        if (field.owner_instance) {
            const auto& owner = plan.closed_owners.at(field.owner_instance);
            if (owner.defining_image) {
                // TypeDef rows are image-local. Do not index plan.classes
                // with a token belonging to a registered dependency.
                if (!field.is_static) return false;
                if (module && scalar(field.type)) continue;
                if (!module && field.read_only && field.type == Type{Kind::String} &&
                    owner.identity.front() == field.owner) continue;
                return false;
            }
        }
        const auto& declaring = plan.classes.at(field.owner);
        const bool value_member = !field.is_static && declaring.value_type && !declaring.generic &&
                                  declaring.sealed && !declaring.initializer;
        if (!field.is_static && (field.owner_instance || (!value_member && !supported(declaring)))) return false;
        if (scalar(field.type)) continue;
        // These strings use the defining image's pool. Their presence does
        // not by itself require sharing the heap with an imported initializer.
        if (field.type == Type{Kind::String} &&
            (!field.is_static || (field.read_only && !field.owner_instance && !declaring.generic &&
                                  !declaring.is_interface && !declaring.value_type))) continue;
        const bool static_value = field.is_static && !declaring.is_interface && !declaring.value_type &&
                                  (field.owner_instance ? declaring.generic : !declaring.generic);
        if (projected && (value_member || static_value) && imported_static_value::projected(field.type)) {
            root |= static_value;
            continue;
        }
        if ((value_member || static_value) && field.type.kind == Kind::Struct && field.type.token >> 24 == 2) {
            // An embedded struct contributes its fields to its containing
            // value. Only a static field on a closed owner supplies a root.
            const auto& type = plan.classes.at(field.type.token);
            if (!type.value_type || type.generic || !type.sealed || type.initializer) return false;
            root |= field.is_static;
            continue;
        }
        if (!field.is_static && field.type.kind == Kind::ObjectArray) {
            // An exact System.Object[] on a local sealed class is tracked
            // by Storage (including its per-element string identities).
            // No untyped array is exposed as a foreign class projection.
            if (!module && !entry.owner_instance && !value_member && item.first >> 24 == 4 &&
                field.type == Type{Kind::ObjectArray}) continue;
            const auto element = local_vector_element(field.type.token);
            if (!element || !supported(plan.classes.at(element))) return false;
            continue;
        }
        if (field.type.kind != Kind::Object || field.type.token >> 24 != 2 ||
            !supported(plan.classes.at(field.type.token))) return false;
        root |= field.is_static;
    }
    for (const auto& method : plan.methods) {
        const auto& fn = method.second;
        if (fn.origin) {
            if (!views.classes.count(fn.owner) || fn.method->name != ".ctor" || !fn.signature.instance ||
                fn.signature.result != Type{} || fn.owner_instance || !fn.method_arguments.empty() ||
                !fn.declaring_arguments.empty() || !fn.handlers.empty() || !fn.frame_map) return false;
            continue;
        }
        if (fn.owner >> 24 != 2) return false;
        const auto& type = plan.classes.at(fn.owner);
        if (fn.method->name == ".cctor") {
            if (fn.method->token != type.initializer) return false;
            if (fn.owner_instance && plan.closed_owners.at(fn.owner_instance).initializer != method.first)
                return false;
        } else if (fn.method->name == ".ctor") {
            if (!supported(type)) return false;
        } else {
            // The compiler emits calls to local static bootstrap methods
            // from <Module>..cctor. Verify their complete call graph here.
            if (!module || fn.signature.instance || fn.owner_instance || !fn.method_arguments.empty() ||
                (fn.signature.result != Type{} && !scalar(fn.signature.result))) return false;
            for (auto parameter : fn.signature.parameters) if (!scalar(parameter)) return false;
        }
    }
    for (const auto& item : plan.calls) {
        const auto& call = item.second;
        if (call.builtin == Builtin::ObjectCtor || (module && call.builtin == Builtin::ModuleStatic)) continue;
        if (call.builtin != Builtin::None || !plan.methods.count(call.method) ||
            plan.methods.at(call.method).method->name == ".cctor") return false;
    }
    return root || module;
}

}  // namespace novaclr::vm::typed::static_class_graph

#endif
