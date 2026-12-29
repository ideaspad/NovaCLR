#ifndef NOVACLR_VM_TYPED_LOCAL_INT_CURSOR_H
#define NOVACLR_VM_TYPED_LOCAL_INT_CURSOR_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/linq.h"
#include "vm/typed/numeric_query.h"

#include <cstdint>
#include <map>
#include <string_view>

namespace novaclr::vm::typed::local_cursor {

// MethodDef and MemberRef keys in Plan::overrides represent call sites.
// A TypeDef key represents this sealed receiver's external interface slots.
enum Slot : uint32_t { Open, Move, Current, Dispose, Count, Item, Contains };
using Targets = std::map<uint32_t, uint32_t>;

uint32_t imported_target(const Plan& plan, const Call& call, uint32_t receiver);

inline bool slice_producer(uint32_t id) {
    return id == static_cast<uint32_t>(LinqOp::Skip) ||
           id == static_cast<uint32_t>(LinqOp::Take);
}

inline bool contains_terminal(uint32_t id) {
    return id == static_cast<uint32_t>(LinqOp::Contains);
}

inline bool producer(const Call& call) {
    const auto& sig = call.signature;
    if (call.builtin != Builtin::LinqArray || sig.instance || sig.parameters.size() != 2 ||
        sig.parameters.front() != Type{Kind::IntEnumerable}) return false;
    const auto listener = sig.parameters.back();
    if (slice_producer(call.id))
        return call.owner == Type{} && sig.result == Type{Kind::IntEnumerable} &&
               listener == Type{Kind::I32};
    if (call.id == static_cast<uint32_t>(LinqOp::Select) ||
        call.id == static_cast<uint32_t>(LinqOp::Where))
        return call.owner == Type{} && sig.result == Type{Kind::IntEnumerable} &&
               (listener.kind == Kind::Delegate || listener == Type{Kind::Null});
    const auto tag = call.owner.token;
    return call.id == static_cast<uint32_t>(LinqOp::NumericSelect) && listener.kind == Kind::Delegate &&
           call.owner.kind == Kind::QueryNumbers && sig.result == call.owner &&
           (tag == 10 || tag == (numeric_query::optional | 8u) || tag == (numeric_query::optional | 10u));
}

inline bool element_terminal(uint32_t id) {
    return id == static_cast<uint32_t>(LinqOp::ElementAt) ||
           id == static_cast<uint32_t>(LinqOp::ElementAtOrDefault);
}

inline bool count_terminal(uint32_t id) {
    return id == static_cast<uint32_t>(LinqOp::Any) || id == static_cast<uint32_t>(LinqOp::Count) ||
           id == static_cast<uint32_t>(LinqOp::TryGetNonEnumeratedCount);
}

inline bool long_count_terminal(uint32_t id) {
    return id == static_cast<uint32_t>(LinqOp::LongCount) ||
           id == static_cast<uint32_t>(LinqOp::LongCountMatch);
}

inline bool enumeration_terminal(uint32_t id) {
    return long_count_terminal(id) || id == static_cast<uint32_t>(LinqOp::AnyMatch) ||
           id == static_cast<uint32_t>(LinqOp::All);
}

inline bool value_terminal(uint32_t id) {
    return id == static_cast<uint32_t>(LinqOp::First) || id == static_cast<uint32_t>(LinqOp::FirstOrDefault) ||
           id == static_cast<uint32_t>(LinqOp::Last) || id == static_cast<uint32_t>(LinqOp::LastOrDefault) ||
           id == static_cast<uint32_t>(LinqOp::Single) || id == static_cast<uint32_t>(LinqOp::SingleOrDefault);
}

inline bool single_value(uint32_t id) {
    return id == static_cast<uint32_t>(LinqOp::Single) ||
           id == static_cast<uint32_t>(LinqOp::SingleOrDefault);
}

inline bool single_predicate(uint32_t id) {
    return id == static_cast<uint32_t>(LinqOp::SingleMatch) ||
           id == static_cast<uint32_t>(LinqOp::SingleMatchOrDefault);
}

inline bool last_predicate(uint32_t id) {
    return id == static_cast<uint32_t>(LinqOp::LastMatch) ||
           id == static_cast<uint32_t>(LinqOp::LastMatchOrDefault);
}

inline bool predicate_default(uint32_t id) {
    return id == static_cast<uint32_t>(LinqOp::FirstMatchOrDefault) ||
           id == static_cast<uint32_t>(LinqOp::SingleMatchOrDefault) ||
           id == static_cast<uint32_t>(LinqOp::LastMatchOrDefault);
}

inline bool predicate_terminal(uint32_t id) {
    return id == static_cast<uint32_t>(LinqOp::AnyMatch) || id == static_cast<uint32_t>(LinqOp::All) ||
           id == static_cast<uint32_t>(LinqOp::CountMatch) || id == static_cast<uint32_t>(LinqOp::LongCountMatch) ||
           id == static_cast<uint32_t>(LinqOp::FirstMatch) || id == static_cast<uint32_t>(LinqOp::SingleMatch) ||
           id == static_cast<uint32_t>(LinqOp::LastMatch) || predicate_default(id);
}

// The cursor implements the element type. LongCount has an Int32
// input even though its return type is Int64.
inline uint8_t source_tag(const Call& call) {
    return call.signature.parameters.front().kind == Kind::LongArray ? 10 : 8;
}

inline Kind floating_selector(const Call& call) {
    const auto& sig = call.signature;
    if (call.builtin != Builtin::LinqArray || sig.instance || sig.parameters.size() != 2 ||
        sig.parameters[0] != Type{Kind::IntEnumerable} ||
        (sig.parameters[1].kind != Kind::Delegate && sig.parameters[1] != Type{Kind::Null}) ||
        (call.id != static_cast<uint32_t>(LinqOp::NumericMin) &&
         call.id != static_cast<uint32_t>(LinqOp::NumericMax))) return Kind::Void;
    if (call.owner == Type{Kind::QueryNumbers, 12} && sig.result == Type{Kind::F32}) return Kind::F32;
    if (call.owner == Type{Kind::QueryNumbers, 13} && sig.result == Type{Kind::F64}) return Kind::F64;
    return Kind::Void;
}

// The source of these selectors remains Int32 regardless of result width.
inline bool numeric_selector(const Call& call) {
    if (floating_selector(call) != Kind::Void) return true;
    const auto& sig = call.signature;
    if (sig.parameters.size() != 2 || sig.parameters[0] != Type{Kind::IntEnumerable}) return false;
    const bool average = call.id == static_cast<uint32_t>(LinqOp::AverageSelect);
    if (average || call.id == static_cast<uint32_t>(LinqOp::MinSelect) ||
        call.id == static_cast<uint32_t>(LinqOp::MaxSelect))
        return call.owner == Type{} && sig.result == Type{average ? Kind::F64 : Kind::I32} &&
               (sig.parameters[1].kind == Kind::Delegate || sig.parameters[1] == Type{Kind::Null});
    if (call.id == static_cast<uint32_t>(LinqOp::NumericAverage) &&
        (call.owner == Type{Kind::QueryNumbers, numeric_query::optional | 8u} ||
         call.owner == Type{Kind::QueryNumbers, numeric_query::optional | 10u}))
        return sig.result == Type{Kind::NullableNumeric, 13} &&
               (sig.parameters[1].kind == Kind::Delegate || sig.parameters[1] == Type{Kind::Null});
    if (call.owner != Type{Kind::QueryNumbers, 10} || sig.parameters[1].kind != Kind::Delegate) return false;
    if (call.id == static_cast<uint32_t>(LinqOp::NumericAverage)) return sig.result == Type{Kind::F64};
    return (call.id == static_cast<uint32_t>(LinqOp::NumericMin) ||
            call.id == static_cast<uint32_t>(LinqOp::NumericMax) ||
            call.id == static_cast<uint32_t>(LinqOp::NumericSum)) && sig.result == Type{Kind::I64};
}

inline bool consumer(const Call& call) {
    const auto& sig = call.signature;
    if (call.builtin != Builtin::LinqArray || sig.instance) return false;
    if (numeric_selector(call)) return true;
    if (call.id == static_cast<uint32_t>(LinqOp::LongCount))
        return call.owner == Type{} && sig.result == Type{Kind::I64} && sig.parameters.size() == 1 &&
               sig.parameters.front() == Type{Kind::IntEnumerable};
    if (count_terminal(call.id)) {
        const bool probe = call.id == static_cast<uint32_t>(LinqOp::TryGetNonEnumeratedCount);
        return call.owner == Type{} && sig.result == Type{Kind::I32} &&
               sig.parameters.size() == (probe ? 2u : 1u) && sig.parameters[0] == Type{Kind::IntEnumerable} &&
               (!probe || sig.parameters[1] == Type{Kind::ByRef});
    }
    if (contains_terminal(call.id)) {
        return call.owner == Type{} && sig.result == Type{Kind::I32} && sig.parameters.size() == 2 &&
               sig.parameters[0] == Type{Kind::IntEnumerable} && sig.parameters[1] == Type{Kind::I32};
    }
    if (element_terminal(call.id)) {
        return call.owner == Type{} && sig.result == Type{Kind::I32} && sig.parameters.size() == 2 &&
               sig.parameters[0] == Type{Kind::IntEnumerable} &&
               (sig.parameters[1] == Type{Kind::I32} || sig.parameters[1] == Type{Kind::IndexValue});
    }
    if (value_terminal(call.id)) {
        const bool fallback = call.id == static_cast<uint32_t>(LinqOp::FirstOrDefault) ||
                              call.id == static_cast<uint32_t>(LinqOp::LastOrDefault) ||
                              call.id == static_cast<uint32_t>(LinqOp::SingleOrDefault);
        return call.owner == Type{} && sig.result == Type{Kind::I32} &&
               (sig.parameters.size() == 1 || (fallback && sig.parameters.size() == 2 &&
                                                sig.parameters[1] == Type{Kind::I32})) &&
               sig.parameters.front() == Type{Kind::IntEnumerable};
    }
    if (call.id == static_cast<uint32_t>(LinqOp::NumericSum)) {
        const auto tag = call.owner.token;
        if (call.owner.kind != Kind::QueryNumbers ||
            (tag != (numeric_query::optional | 8u) && tag != (numeric_query::optional | 10u)) ||
            sig.result != numeric_query::value_type(tag)) return false;
        if (sig.parameters.size() == 1) return sig.parameters[0] == call.owner;
        return sig.parameters.size() == 2 && sig.parameters[0] == Type{Kind::IntEnumerable} &&
               sig.parameters[1].kind == Kind::Delegate;
    }
    if (call.id == static_cast<uint32_t>(LinqOp::SumSelect) || predicate_terminal(call.id)) {
        const auto result = call.id == static_cast<uint32_t>(LinqOp::LongCountMatch) ? Kind::I64 : Kind::I32;
        const bool fallback = predicate_default(call.id) && sig.parameters.size() == 3 &&
                              sig.parameters[2] == Type{Kind::I32};
        return (sig.parameters.size() == 2 || fallback) && sig.parameters[0] == Type{Kind::IntEnumerable} &&
               (sig.parameters[1].kind == Kind::Delegate || sig.parameters[1] == Type{Kind::Null}) &&
               sig.result == Type{result};
    }
    if (sig.parameters.size() != 1) return false;
    if (call.id == static_cast<uint32_t>(LinqOp::LongSum))
        return sig.parameters.front() == Type{Kind::LongArray} && sig.result == Type{Kind::I64};
    return call.id == static_cast<uint32_t>(LinqOp::Sum) &&
           sig.parameters.front() == Type{Kind::IntEnumerable} && sig.result == Type{Kind::I32};
}

inline bool int_interface(Shape shape, std::string_view name, uint8_t tag) {
    return shape.take({0x15, 0x12}) && shape.runtime(name, "System.Collections.Generic") && shape.end({1, tag});
}

// Either one sealed class implements the entire contract, or a verified
// GetEnumerator produces a distinct sealed iterator in the same image.
enum class Role { Combined, Source, Iterator, Indexed, CountOnly, ContainsOnly };

inline bool implements(const Module& module, uint32_t owner, uint8_t tag, Role role, Targets& targets,
                       bool counted, bool enumeration_only) {
    if (tag != 8 && tag != 10) return false;
    const auto& t = module.tables;
    const auto found = module.classes.find(owner);
    if (found == module.classes.end()) return false;
    const auto& type = found->second;
    if (!type.sealed || type.abstract || type.value_type || type.generic || type.is_interface) return false;
    const auto rid = owner & 0xffffffu;
    const auto base = t.get(2, rid, 3);
    if ((base & 3) != 1 || !runtime_type(module, base >> 2, "Object")) return false;
    bool source = false, cursor = false, move = false, dispose = false;
    for (uint32_t i = 1; i <= t.count(9); ++i) {
        if (t.get(9, i, 0) != rid) continue;
        const auto face = t.get(9, i, 1);
        if ((face & 3) == 2) {
            Shape shape(module, t.blob(t.get(27, face >> 2, 0)));
            source |= int_interface(shape, "IEnumerable`1", tag);
            cursor |= int_interface(shape, "IEnumerator`1", tag);
        } else if ((face & 3) == 1) {
            move |= runtime_type(module, face >> 2, "IEnumerator", "System.Collections");
            dispose |= runtime_type(module, face >> 2, "IDisposable");
        }
    }
    const bool getters = role == Role::Indexed || role == Role::CountOnly || role == Role::ContainsOnly;
    if (getters) {
        if (!source || !counted || tag != 8) return false;
    } else if (role == Role::Source ? (!source || cursor || move || dispose) :
               (source != (role == Role::Combined) || !cursor || !move || !dispose)) return false;
    for (uint32_t i = 1; i <= t.count(25); ++i) {
        if (t.get(25, i, 0) != rid) continue;
        const auto decl = t.get(25, i, 2);
        if (!(decl & 1)) return false;
        const auto parent = t.get(10, decl >> 1, 0);
        const auto name = t.string(t.get(10, decl >> 1, 1));
        // Only resolve the getters used by this lookup. In particular an
        // explicit setter or enumerator never participates in this lookup.
        const bool item = role == Role::Indexed && name == "get_Item";
        const bool contains_slot = role == Role::ContainsOnly && name == "Contains";
        if (getters && !item && !contains_slot && (role == Role::ContainsOnly || name != "get_Count")) continue;
        // These terminals never inspect a count or an index, including on
        // receivers that implement those interfaces explicitly.
        if (enumeration_only && (parent & 7) == 4) {
            Shape face(module, t.blob(t.get(27, parent >> 3, 0)));
            if (int_interface(face, "ICollection`1", 8) || int_interface(face, "IList`1", 8)) continue;
        }
        if ((parent & 7) == 1 && name == "GetEnumerator" &&
            runtime_type(module, parent >> 3, "IEnumerable", "System.Collections")) continue;
        if ((parent & 7) == 1 && name == "get_Current" &&
            runtime_type(module, parent >> 3, "IEnumerator", "System.Collections")) continue;
        const auto body = t.get(25, i, 1);
        const auto row = body >> 1;
        if ((body & 1) || !row || row > t.count(6)) return false;
        const auto& method = module.image.methods.at(row - 1);
        if (method.token != (0x06000000u | row) || module.owners.at(method.token) != owner ||
            method.impl_flags || !method.il_size || method.parameter_count != (item || contains_slot ? 1u : 0u) ||
            method.calling_convention != 0x20)
            return false;
        Shape declaration(module, t.blob(t.get(10, decl >> 1, 2)));
        Shape signature(module, t.blob(t.get(6, row, 4)));
        Slot slot;
        if ((parent & 7) == 1 && name == "Dispose" && runtime_type(module, parent >> 3, "IDisposable")) {
            if (role == Role::Source || method.flags != 0x1e1 || method.name != "System.IDisposable.Dispose" ||
                !declaration.end({0x20, 0, 1}) || !signature.end({0x20, 0, 1})) return false;
            slot = Dispose;
        } else if (counted && role != Role::ContainsOnly && (parent & 7) == 4 && name == "get_Count") {
            Shape face(module, t.blob(t.get(27, parent >> 3, 0)));
            if (method.flags != 0x9e1 || !int_interface(face, "ICollection`1", 8) ||
                !declaration.end({0x20, 0, 8}) || !signature.end({0x20, 0, 8})) return false;
            slot = Count;
        } else if (contains_slot && (parent & 7) == 4) {
            Shape face(module, t.blob(t.get(27, parent >> 3, 0)));
            if (method.flags != 0x1e1 || !int_interface(face, "ICollection`1", 8) ||
                !declaration.end({0x20, 1, 2, 0x13, 0}) || !signature.end({0x20, 1, 2, 8})) return false;
            slot = Contains;
        } else if (item && (parent & 7) == 4) {
            Shape face(module, t.blob(t.get(27, parent >> 3, 0)));
            if (method.flags != 0x9e1 || !int_interface(face, "IList`1", 8) ||
                !declaration.end({0x20, 1, 0x13, 0, 8}) || !signature.end({0x20, 1, 8, 8})) return false;
            slot = Item;
        } else if (role == Role::Iterator && (parent & 7) == 1 &&
                   runtime_type(module, parent >> 3, "IEnumerator", "System.Collections")) {
            if (method.flags != 0x1e1) return false;
            if (name == "Reset" && method.name == "System.Collections.IEnumerator.Reset" &&
                declaration.end({0x20, 0, 1}) && signature.end({0x20, 0, 1})) continue;
            if (name != "MoveNext" || method.name != name ||
                !declaration.end({0x20, 0, 2}) || !signature.end({0x20, 0, 2})) return false;
            slot = Move;
        } else if (role == Role::Iterator && (parent & 7) == 4 && name == "get_Current") {
            // MemberRef returns VAR 0. Its owning TypeSpec fixes the element
            // type and the implementing MethodDef must return that exact type.
            Shape face(module, t.blob(t.get(27, parent >> 3, 0)));
            if (method.flags != 0x9e1 || !int_interface(face, "IEnumerator`1", tag) ||
                !declaration.end({0x20, 0, 0x13, 0}) || !signature.end({0x20, 0, tag})) return false;
            slot = Current;
        } else {
            return false;
        }
        if (!targets.emplace(slot, method.token).second) return false;
    }
    return true;
}

inline Targets resolve(const Module& module, uint32_t owner, uint8_t tag = 8, Role role = Role::Combined,
                       bool counted = false, bool enumeration_only = false) {
    if (counted && (tag != 8 || role == Role::Iterator)) return {};
    Targets targets;
    if (!implements(module, owner, tag, role, targets, counted, enumeration_only)) return {};
    const bool explicit_count = targets.count(Count) != 0;
    const bool explicit_item = targets.count(Item) != 0;
    const bool explicit_contains = targets.count(Contains) != 0;
    const bool explicit_close = targets.count(Dispose) != 0;
    const auto& t = module.tables;
    const auto rid = owner & 0xffffffu;
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    for (auto row = t.get(2, rid, 5); row < end; ++row) {
        const auto& method = module.image.methods.at(row - 1);
        if ((method.flags & 0x2457u) != 0x46u || method.calling_convention != 0x20 ||
            method.impl_flags || !method.il_size) continue;
        Shape shape(module, t.blob(t.get(6, row, 4)));
        if (role == Role::ContainsOnly) {
            if (!explicit_contains && method.name == "Contains" && method.parameter_count == 1 &&
                shape.end({0x20, 1, 2, 8}) && !targets.emplace(Contains, method.token).second) return {};
            continue;
        }
        if (role == Role::CountOnly && method.name != "get_Count") continue;
        if (role == Role::Indexed) {
            if (method.flags != 0x9e6) continue;
            if (!explicit_item && method.name == "get_Item" && method.parameter_count == 1 &&
                shape.end({0x20, 1, 8, 8}) && !targets.emplace(Item, method.token).second) return {};
            if (method.name != "get_Count") continue;
        }
        if (method.parameter_count || !shape.take({0x20, 0})) continue;
        Slot slot;
        if (role != Role::Iterator && method.name == "GetEnumerator" &&
            int_interface(shape, "IEnumerator`1", tag)) slot = Open;
        else if (counted && !explicit_count && method.name == "get_Count" &&
                 method.flags == 0x9e6 && shape.end({8})) slot = Count;
        else if (role == Role::Source) continue;
        else if (method.name == "MoveNext" && shape.end({2})) slot = Move;
        else if (method.name == "get_Current" && shape.end({tag})) slot = Current;
        else if (!explicit_close && method.name == "Dispose" && shape.end({1})) slot = Dispose;
        else continue;
        if (!targets.emplace(slot, method.token).second) return {};
    }
    if (role == Role::ContainsOnly) return targets.size() == 1 && targets.count(Contains) ? targets : Targets{};
    if (role == Role::CountOnly) return targets.size() == 1 && targets.count(Count) ? targets : Targets{};
    if (role == Role::Indexed) return targets.size() == 2 ? targets : Targets{};
    const size_t count = role == Role::Combined ? 4 : (role == Role::Source ? 1 : 3);
    return targets.size() == count + counted ? targets : Targets{};
}

inline const Targets* find(const Plan& plan, uint32_t owner) {
    if (owner >> 24 != 2 && owner >> 24 != 1) return nullptr;
    const auto it = plan.overrides.find(owner);
    return it == plan.overrides.end() ? nullptr : &it->second;
}

inline bool collection_source(const Module& module, const Plan& plan, uint32_t owner);
inline bool verified_slots(const Module& module, const Plan& plan, uint32_t owner, Targets required);

inline bool verified(const Module& module, const Plan& plan, uint32_t owner, uint8_t tag = 8) {
    if (owner >> 24 != 2) return false;
    const auto* slots = find(plan, owner);
    if (!slots) return false;
    const bool has_contains = slots->count(Contains) != 0;
    // An index-only table has no enumerator slots. A six-slot table
    // additionally proves the original combined cursor on this receiver.
    if (slots->count(Item))
        return tag == 8 && slots->size() == 6u + has_contains && !resolve(module, owner).empty() &&
               collection_source(module, plan, owner);
    // Other consumers keep their original four-slot eligibility when a
    // separate ElementAt or Contains call has also requested collection slots.
    const bool counted = slots->count(Count) != 0;
    if (has_contains)
        return tag == 8 && !resolve(module, owner, 8).empty() &&
               verified_slots(module, plan, owner, resolve(module, owner, 8, Role::Combined, counted));
    if (slots->size() != 4u + counted || (counted && resolve(module, owner, tag).empty()) ||
        *slots != resolve(module, owner, tag, Role::Combined, counted)) return false;
    for (const auto& slot : *slots) {
        const auto fn = plan.methods.find(slot.second);
        if (fn == plan.methods.end() || fn->second.owner != owner ||
            fn->second.method != &module.image.methods.at((slot.second & 0xffffffu) - 1)) return false;
        const auto& sig = fn->second.signature;
        if (!sig.instance || !sig.parameters.empty()) return false;
        if (slot.first == Open) {
            if (sig.result != Type{Kind::Object, owner}) return false;
        } else if (sig.result != module.signature(slot.second).result) {
            return false;
        }
    }
    return true;
}

// An additional interface can imply ICollection<Int32> transitively.
// Only dispatch the iterator path when every implemented face is known.
enum class Range { Unknown, Cursor, Collection, List };

inline Range range_kind(const Module& module, uint32_t owner) {
    if (owner >> 24 != 2) return Range::Unknown;
    bool collection = false, list = false;
    const auto& t = module.tables;
    for (uint32_t i = 1; i <= t.count(9); ++i) {
        if (t.get(9, i, 0) != (owner & 0xffffffu)) continue;
        const auto face = t.get(9, i, 1);
        if ((face & 3) == 2) {
            Shape shape(module, t.blob(t.get(27, face >> 2, 0)));
            if (int_interface(shape, "IEnumerable`1", 8) || int_interface(shape, "IEnumerator`1", 8)) continue;
            if (!list && int_interface(shape, "IList`1", 8)) {
                list = true;
                continue;
            }
            if (!collection && int_interface(shape, "ICollection`1", 8)) {
                collection = true;
                continue;
            }
        }
        if ((face & 3) == 1 && (runtime_type(module, face >> 2, "IEnumerable", "System.Collections") ||
                              runtime_type(module, face >> 2, "IEnumerator", "System.Collections") ||
                              runtime_type(module, face >> 2, "IDisposable"))) continue;
        return Range::Unknown;
    }
    if (list) return collection ? Range::List : Range::Unknown;
    return collection ? Range::Collection : Range::Cursor;
}

inline bool range_interfaces(const Module& module, uint32_t owner) {
    return range_kind(module, owner) == Range::Cursor;
}

// Neither Count nor its non-enumerating probe requires a concrete
// enumerator or list indexer once ICollection<int> has matched.
inline Targets count_slots(const Module& module, uint32_t owner) {
    const auto kind = range_kind(module, owner);
    if (kind != Range::Collection && kind != Range::List) return {};
    return resolve(module, owner, 8, Role::CountOnly, true);
}

inline bool counted_source(const Module& module, const Plan& plan, uint32_t owner) {
    const auto* slots = find(plan, owner);
    if (!slots || !slots->count(Count)) return false;
    const auto getter = slots->at(Count);
    const auto actual = count_slots(module, owner);
    if (actual.empty() || actual.at(Count) != getter) return false;
    const auto found = plan.methods.find(getter);
    if (found == plan.methods.end() || found->second.owner != owner ||
        found->second.method != &module.image.methods.at((getter & 0xffffffu) - 1)) return false;
    const auto& sig = found->second.signature;
    return sig.instance && sig.parameters.empty() && sig.result == Type{Kind::I32};
}

// MoveNext, Current and Dispose may belong to a distinct, sealed enumerator
// allocated by Open.
// Derive the result type from a real newobj. The normal verifier checks all
// reachable returns against the selected MethodDef owner before execution.
inline Targets with_iterator(const Module& module, uint32_t owner, Targets slots) {
    if (slots.empty()) return {};
    Function factory;
    factory.owner = owner;
    factory.method = &module.image.methods.at((slots.at(Open) & 0xffffffu) - 1);
    if (factory.method->il_size > 256 || factory.method->has_sections) return {};
    decode(module, factory);
    uint32_t selected = 0;
    for (const auto& ins : factory.code) {
        if (ins.op != 0x73 || ins.operand >> 24 != 6) continue;
        const auto it = module.owners.find(ins.operand);
        if (it == module.owners.end() || it->second == owner || (selected && selected != it->second)) return {};
        selected = it->second;
    }
    if (!selected || !range_interfaces(module, selected)) return {};
    auto iterator = resolve(module, selected, 8, Role::Iterator);
    if (iterator.empty()) return {};
    slots.merge(iterator);
    return slots;
}

inline Targets enumeration_slots(const Module& module, uint32_t owner) {
    if (range_kind(module, owner) == Range::Unknown) return {};
    auto combined = resolve(module, owner, 8, Role::Combined, false, true);
    if (!combined.empty()) return combined;
    return with_iterator(module, owner, resolve(module, owner, 8, Role::Source, false, true));
}

inline Targets collection_slots(const Module& module, uint32_t owner) {
    const auto kind = range_kind(module, owner);
    if (kind == Range::List) {
        auto slots = resolve(module, owner, 8, Role::Indexed, true);
        if (slots.empty()) return {};
        // Existing consumers may separately use a combined enumerator.
        // Never require a list indexer to produce a concrete iterator.
        slots.merge(resolve(module, owner));
        return slots;
    }
    if (kind != Range::Collection) return {};
    auto combined = resolve(module, owner, 8, Role::Combined, true);
    if (!combined.empty()) return combined;
    return with_iterator(module, owner, resolve(module, owner, 8, Role::Source, true));
}

inline Targets list_slots(const Module& module, uint32_t owner) {
    if (range_kind(module, owner) != Range::List) return {};
    return collection_slots(module, owner);
}

inline Targets contains_slots(const Module& module, uint32_t owner) {
    const auto kind = range_kind(module, owner);
    if (kind == Range::Collection || kind == Range::List)
        return resolve(module, owner, 8, Role::ContainsOnly, true);
    if (kind == Range::Cursor) return enumeration_slots(module, owner);
    return {};
}

inline Targets slice_slots(const Module& module, uint32_t owner) {
    const auto kind = range_kind(module, owner);
    if (kind == Range::List) return collection_slots(module, owner);
    if (kind == Range::Collection || kind == Range::Cursor) return enumeration_slots(module, owner);
    return {};
}

inline bool verified_slots(const Module& module, const Plan& plan, uint32_t owner, Targets required) {
    const auto* slots = find(plan, owner);
    if (!slots || required.empty()) return false;
    // A plan can request more than one terminal on the same source. Check
    // each additional slot against its own interface before accepting it.
    if (slots->count(Count) && !required.count(Count))
        required.merge(slots->count(Item) ? collection_slots(module, owner) : count_slots(module, owner));
    if (slots->count(Contains) && !required.count(Contains))
        required.merge(contains_slots(module, owner));
    if (slots->count(Open) && !required.count(Open)) required.merge(enumeration_slots(module, owner));
    if (*slots != required) return false;
    const auto iterator = slots->count(Current) ? module.owners.at(slots->at(Current)) : owner;
    for (const auto& slot : *slots) {
        const auto expected = slot.first == Count || slot.first == Item || slot.first == Contains ||
                              slot.first == Open ? owner : iterator;
        const auto fn = plan.methods.find(slot.second);
        if (fn == plan.methods.end() || fn->second.owner != expected ||
            fn->second.method != &module.image.methods.at((slot.second & 0xffffffu) - 1)) return false;
        const auto& sig = fn->second.signature;
        const auto type = slot.first == Open ? Type{Kind::Object, iterator} : module.signature(slot.second).result;
        if (!sig.instance || sig.result != type) return false;
        if (slot.first == Item || slot.first == Contains) {
            if (type != Type{Kind::I32} || sig.parameters.size() != 1 ||
                sig.parameters.front() != Type{Kind::I32}) return false;
        } else if (!sig.parameters.empty() || (slot.first == Count && type != Type{Kind::I32})) return false;
    }
    return true;
}

inline bool contains_source(const Module& module, const Plan& plan, uint32_t owner) {
    return verified_slots(module, plan, owner, contains_slots(module, owner));
}

inline bool slice_source(const Module& module, const Plan& plan, uint32_t owner) {
    return verified_slots(module, plan, owner, slice_slots(module, owner));
}

inline bool collection_source(const Module& module, const Plan& plan, uint32_t owner) {
    const auto* slots = find(plan, owner);
    return slots && slots->count(Count) && verified_slots(module, plan, owner, collection_slots(module, owner));
}

inline bool enumeration_source(const Module& module, const Plan& plan, uint32_t owner) {
    return verified_slots(module, plan, owner, enumeration_slots(module, owner));
}

inline bool single_source(const Module& module, const Plan& plan, uint32_t owner) {
    const auto kind = range_kind(module, owner);
    if (kind == Range::List) return collection_source(module, plan, owner);
    if (kind == Range::Collection || kind == Range::Cursor) return enumeration_source(module, plan, owner);
    return false;
}

inline bool range_source(const Module& module, const Plan& plan, uint32_t owner) {
    return verified(module, plan, owner) && range_interfaces(module, owner);
}

}  // namespace novaclr::vm::typed::local_cursor

#endif
