#ifndef NOVACLR_VM_TYPED_LINKED_LINQ_SETOPS_H
#define NOVACLR_VM_TYPED_LINKED_LINQ_SETOPS_H

#include "metadata/type_spec.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/linq.h"
#include "vm/typed/network_option.h"
#include "vm/typed/plan.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

namespace linq_setops {

inline constexpr std::string_view linq_assembly =
    "System.Linq, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view collections_ns = "System.Collections.Generic";

// Approved .NET 10.0.14 Windows x64 assembly digests.
inline constexpr std::string_view linq_sha256 =
    "1c6886fb239a6af59da0dc1561d9f010e2e983a1e826d6e8f8a61f7ea42a3af1";
inline constexpr std::string_view core_sha256 =
    "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
inline constexpr std::string_view runtime_sha256 =
    "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445";

// Tag bit distinguishing LinkedLinqSetOps managed heap handles inside
// Kind::IntEnumerable / Kind::IntMap / Kind::IoRecord slots.
inline constexpr uint32_t handle_bit = 0x40000000u;

// Projected types using existing Kind enum slots (zero plan.h changes).
inline constexpr Type string_sequence{Kind::IoRecord, network_option::header_values};
inline constexpr Type string_enumerator{Kind::IntEnumerable, 301};
inline constexpr Type zip_ii_seq{Kind::IntEnumerable, 302};
inline constexpr Type zip_ii_enum{Kind::IntEnumerable, 303};
inline constexpr Type zip_ss_seq{Kind::IntEnumerable, 304};
inline constexpr Type zip_ss_enum{Kind::IntEnumerable, 305};
inline constexpr Type zip_is_seq{Kind::IntEnumerable, 306};
inline constexpr Type zip_is_enum{Kind::IntEnumerable, 307};
inline constexpr Type zip_si_seq{Kind::IntEnumerable, 308};
inline constexpr Type zip_si_enum{Kind::IntEnumerable, 309};

inline constexpr Type tuple_ii{Kind::ValueTuple, 2};
inline constexpr Type tuple_ss{Kind::ValueTuple, 201};
inline constexpr Type tuple_is{Kind::ValueTuple, 202};
inline constexpr Type tuple_si{Kind::ValueTuple, 203};

inline bool type(Type t) noexcept {
    return t.kind == Kind::IntEnumerable && t.token >= 301u && t.token <= 309u;
}
inline bool enumerator_type(Type t) noexcept {
    return t == string_enumerator || t == zip_ii_enum || t == zip_ss_enum ||
           t == zip_is_enum || t == zip_si_enum;
}
inline bool zip_seq_type(Type t) noexcept {
    return t == zip_ii_seq || t == zip_ss_seq || t == zip_is_seq || t == zip_si_seq;
}
inline bool tuple_type(Type t) noexcept {
    return t.kind == Kind::ValueTuple && t.token >= 201u && t.token <= 203u;
}
inline bool tuple_has_ref(Type t) noexcept {
    return tuple_type(t);
}
inline Type tuple_field(Type owner, uint32_t index) noexcept {
    if (index > 1u) return {};
    if (owner == tuple_ss) return {Kind::String};
    if (owner == tuple_is) return index == 0u ? Type{Kind::I32} : Type{Kind::String};
    if (owner == tuple_si) return index == 0u ? Type{Kind::String} : Type{Kind::I32};
    return {};
}

// Element domain tag for generic specialization.
enum class Elem : uint8_t {
    Int = 0,
    String = 1,
    PairII = 2,
    PairSS = 3,
    PairIS = 4,
    PairSI = 5,
};

inline Type elem_value_type(Elem e) noexcept {
    switch (e) {
    case Elem::Int: return {Kind::I32};
    case Elem::String: return {Kind::String};
    case Elem::PairII: return tuple_ii;
    case Elem::PairSS: return tuple_ss;
    case Elem::PairIS: return tuple_is;
    case Elem::PairSI: return tuple_si;
    }
    return {};
}
inline Type elem_seq_type(Elem e) noexcept {
    switch (e) {
    case Elem::Int: return {Kind::IntEnumerable};
    case Elem::String: return string_sequence;
    case Elem::PairII: return zip_ii_seq;
    case Elem::PairSS: return zip_ss_seq;
    case Elem::PairIS: return zip_is_seq;
    case Elem::PairSI: return zip_si_seq;
    }
    return {};
}
inline Type elem_enum_type(Elem e) noexcept {
    switch (e) {
    case Elem::Int: return {Kind::IntMap, 18u}; // map_element_iterator
    case Elem::String: return string_enumerator;
    case Elem::PairII: return zip_ii_enum;
    case Elem::PairSS: return zip_ss_enum;
    case Elem::PairIS: return zip_is_enum;
    case Elem::PairSI: return zip_si_enum;
    }
    return {};
}
inline Type elem_array_type(Elem e) noexcept {
    switch (e) {
    case Elem::Int: return {Kind::Array};
    case Elem::String: return {Kind::StringArray};
    default: return {};
    }
}

// Call::id namespace under Builtin::LinqArray (disjoint from LinqOp, grouping, queryable).
inline constexpr uint32_t op_base = 0x0c000000u;
inline constexpr uint32_t op_mask = 0xff000000u;

enum class Action : uint8_t {
    None = 0,
    Distinct = 1,
    DistinctCmp,
    Union,
    UnionCmp,
    Intersect,
    IntersectCmp,
    Except,
    ExceptCmp,
    Concat,
    Append,
    Prepend,
    ZipFunc,
    ZipTuple,
    ToArray,
    Count,
    Any,
    TryGetNonEnumeratedCount,
    First,
    FirstOrDefault,
    FirstOrDefaultVal,
    Last,
    LastOrDefault,
    LastOrDefaultVal,
    Single,
    SingleOrDefault,
    SingleOrDefaultVal,
    Empty,
    GetEnumerator,
    GetCurrent,
};

inline constexpr uint32_t encode_op(Action act, Elem elem, uint8_t flags = 0) noexcept {
    return op_base | (static_cast<uint32_t>(flags) << 16) |
           (static_cast<uint32_t>(elem) << 8) | static_cast<uint32_t>(act);
}
inline constexpr bool operation(uint32_t id) noexcept {
    return (id & op_mask) == op_base;
}
inline constexpr Action action(uint32_t id) noexcept {
    return static_cast<Action>(id & 0xffu);
}
inline constexpr Elem elem_code(uint32_t id) noexcept {
    return static_cast<Elem>((id >> 8) & 0xffu);
}
inline constexpr uint8_t zip_flags(uint32_t id) noexcept {
    return static_cast<uint8_t>((id >> 16) & 0xffu);
}

// A name view shares these MethodSpecs with ordinary IEnumerable<string>.
// The verifier decides whether the actual argument is such a view.
inline bool name_consumer(const Call& call) noexcept {
    const auto& sig = call.signature;
    if (call.builtin != Builtin::LinqArray || !operation(call.id) || sig.instance ||
        elem_code(call.id) != Elem::String || sig.parameters.size() != 1 ||
        sig.parameters.front() != string_sequence)
        return false;
    switch (action(call.id)) {
    case Action::Count: case Action::Any:
        return sig.result == Type{Kind::I32};
    case Action::First: case Action::Last: case Action::FirstOrDefault: case Action::LastOrDefault:
        return sig.result == Type{Kind::String};
    default: return false;
    }
}

inline bool is_int_combinator(const Call& call) noexcept {
    if (call.builtin != Builtin::LinqArray || call.owner != Type{} || call.signature.instance) return false;
    const auto op = static_cast<LinqOp>(call.id);
    return op == LinqOp::Distinct || op == LinqOp::Union || op == LinqOp::Intersect ||
           op == LinqOp::Except || op == LinqOp::Concat || op == LinqOp::Append ||
           op == LinqOp::Prepend || op == LinqOp::Zip;
}

inline bool is_int_consumer(const Call& call) noexcept {
    if (call.builtin != Builtin::LinqArray || call.owner != Type{} || call.signature.instance) return false;
    const auto op = static_cast<LinqOp>(call.id);
    return op == LinqOp::ToArray || op == LinqOp::Count || op == LinqOp::Any ||
           op == LinqOp::TryGetNonEnumeratedCount ||
           op == LinqOp::First || op == LinqOp::FirstOrDefault ||
           op == LinqOp::Last || op == LinqOp::LastOrDefault ||
           op == LinqOp::Single || op == LinqOp::SingleOrDefault ||
           op == LinqOp::Empty;
}

// Parse ValueTuple<T1, T2> where T1, T2 in {I4, String} at shape cursor.
inline Elem match_pair_shape(Shape& s, bool allow_ii) {
    auto probe = s;
    if (!probe.take({0x15, 0x11}) || !probe.runtime("ValueTuple`2") || !probe.take({2})) return Elem::Int;
    const bool a_int = probe.take({8});
    const bool a_str = !a_int && probe.take({0x0e});
    if (!a_int && !a_str) return Elem::Int;
    const bool b_int = probe.take({8});
    const bool b_str = !b_int && probe.take({0x0e});
    if (!b_int && !b_str) return Elem::Int;
    if (a_int && b_int && !allow_ii) return Elem::Int;
    s.commit(probe);
    if (a_int && b_int) return Elem::PairII;
    if (a_str && b_str) return Elem::PairSS;
    if (a_int && b_str) return Elem::PairIS;
    return Elem::PairSI;
}

// Recognize IEnumerable<ValueTuple<T1,T2>> / IEnumerator<ValueTuple<T1,T2>> / IEnumerator<string>
// in signatures.cpp (cursor positioned just after GenericInst Class token arity=1).
inline Type match_sequence_or_cursor_arg(const Module& module, uint32_t type_token, bool is_enumerator,
                                         Shape& s) {
    if (!runtime_type(module, type_token & 0xffffffu, is_enumerator ? "IEnumerator`1" : "IEnumerable`1",
                      collections_ns)) return {};
    if (is_enumerator) {
        auto p = s;
        if (p.take({0x0e})) { s.commit(p); return string_enumerator; }
    }
    auto p = s;
    const auto pair = match_pair_shape(p, true);
    if (pair != Elem::Int) {
        s.commit(p);
        return is_enumerator ? elem_enum_type(pair) : elem_seq_type(pair);
    }
    return {};
}

// Match Func<TFirst, TSecond, TResult> TypeSpec in module for Zip<T1, T2, T3>.
inline Type find_zip_func_type(const Module& module, uint8_t a_tag, uint8_t b_tag, uint8_t r_tag) {
    const auto& tables = module.tables;
    for (uint32_t row = 1; row <= tables.count(27); ++row) {
        Shape shape(module, tables.blob(tables.get(27, row, 0)));
        if (shape.take({0x15, 0x12}) && shape.runtime("Func`3") &&
            shape.end({3, a_tag, b_tag, r_tag})) {
            return {Kind::Delegate, 0x1b000000u | row};
        }
    }
    return {Kind::Null};
}

// Match IEnumerable<T>::GetEnumerator() and IEnumerator<T>::get_Current() for string & ValueTuple pairs.
inline bool bind_interface_call(const BindingRequest& request, Call& result) {
    if (request.instantiated || (request.parent & 7u) != 4u) return false;
    const auto row = request.parent >> 3;
    const auto& tables = request.module.tables;
    if (!row || row > tables.count(27)) return false;
    Shape owner(request.module, tables.blob(tables.get(27, row, 0)));
    uint32_t ref = 0;
    if (!owner.take({0x15, 0x12}) || !owner.type_ref(ref) || !owner.take({1})) return false;
    const auto rid = ref & 0xffffffu;
    if ((ref >> 24) != 1u || !rid || rid > tables.count(1)) return false;
    const bool is_enum_face = runtime_type(request.module, rid, "IEnumerable`1", collections_ns);
    const bool is_cur_face = !is_enum_face && runtime_type(request.module, rid, "IEnumerator`1", collections_ns);
    if (!is_enum_face && !is_cur_face) return false;
    Elem elem = Elem::Int;
    if (owner.end({0x0e})) {
        elem = Elem::String;
    } else {
        elem = match_pair_shape(owner, true);
        if (elem == Elem::Int || !owner.end()) return false;
    }
    auto sig = request.shape;
    if (is_enum_face && request.name == "GetEnumerator") {
        if (!sig.take({0x20, 0, 0x15, 0x12}) || !sig.runtime("IEnumerator`1", collections_ns) ||
            !sig.end({1, 0x13, 0})) return false;
        result = {{elem_enum_type(elem), {}, true}, elem_seq_type(elem), request.token,
                  Builtin::LinqArray, encode_op(Action::GetEnumerator, elem)};
        return true;
    }
    if (is_cur_face && request.name == "get_Current") {
        if (!sig.end({0x20, 0, 0x13, 0})) return false;
        result = {{elem_value_type(elem), {}, true}, elem_enum_type(elem), request.token,
                  Builtin::LinqArray, encode_op(Action::GetCurrent, elem)};
        return true;
    }
    return false;
}

// Match Enumerable.* MethodSpec calls with String / ValueTuple / mixed int+string substitutions.
inline bool bind_method_spec(const Module& module, uint32_t spec_token, uint32_t member_token,
                             const std::vector<metadata::TypeNode>& args, Call& result) {
    using E = metadata::ElementType;
    const auto& tables = module.tables;
    const auto rid = member_token & 0xffffffu;
    if ((member_token >> 24) != 10u || !rid || rid > tables.count(10)) return false;
    const auto parent = tables.get(10, rid, 0);
    if ((parent & 7u) != 1u ||
        !assembly_type_ref(module, parent >> 3, "Enumerable", "System.Linq", linq_assembly)) return false;
    const auto name = tables.string(tables.get(10, rid, 1));
    Shape sig(module, tables.blob(tables.get(10, rid, 2)));

    const auto seq_mvar = [](Shape& sh, uint8_t idx) {
        return sh.take({0x15, 0x12}) && sh.runtime("IEnumerable`1", collections_ns) &&
               sh.take({1, 0x1e, idx});
    };
    const auto cmp_mvar = [](Shape& sh, uint8_t idx) {
        return sh.take({0x15, 0x12}) && sh.runtime("IEqualityComparer`1", collections_ns) &&
               sh.take({1, 0x1e, idx});
    };
    const auto is_int_or_str = [](const metadata::TypeNode& n) {
        return (n.kind == E::I4 || n.kind == E::String) && n.children.empty();
    };
    const auto node_elem = [&](const metadata::TypeNode& n, Elem& out) -> bool {
        if (n.kind == E::I4 && n.children.empty()) { out = Elem::Int; return true; }
        if (n.kind == E::String && n.children.empty()) { out = Elem::String; return true; }
        if (n.kind == E::GenericInst && n.children.size() == 3 &&
            n.children[0].kind == E::ValueType && (n.children[0].type_token >> 24) == 1u &&
            runtime_type(module, n.children[0].type_token & 0xffffffu, "ValueTuple`2") &&
            is_int_or_str(n.children[1]) && is_int_or_str(n.children[2])) {
            const bool a = n.children[1].kind == E::String;
            const bool b = n.children[2].kind == E::String;
            out = (!a && !b) ? Elem::PairII : (a && b) ? Elem::PairSS :
                  (!a && b) ? Elem::PairIS : Elem::PairSI;
            return true;
        }
        return false;
    };

    // 1. 2-arg Zip<TFirst, TSecond>(IEnumerable<TFirst>, IEnumerable<TSecond>) -> IEnumerable<(TFirst, TSecond)>
    if (name == "Zip" && args.size() == 2 && is_int_or_str(args[0]) && is_int_or_str(args[1])) {
        const bool a_str = args[0].kind == E::String;
        const bool b_str = args[1].kind == E::String;
        const Elem pair_e = (!a_str && !b_str) ? Elem::PairII : (a_str && b_str) ? Elem::PairSS :
                            (!a_str && b_str) ? Elem::PairIS : Elem::PairSI;
        if (sig.take({0x10, 2, 2, 0x15, 0x12}) && sig.runtime("IEnumerable`1", collections_ns) &&
            sig.take({1, 0x15, 0x11}) && sig.runtime("ValueTuple`2") &&
            sig.take({2, 0x1e, 0, 0x1e, 1}) && seq_mvar(sig, 0) && seq_mvar(sig, 1) && sig.end()) {
            const Type t1 = a_str ? string_sequence : Type{Kind::IntEnumerable};
            const Type t2 = b_str ? string_sequence : Type{Kind::IntEnumerable};
            const uint8_t flags = static_cast<uint8_t>((a_str ? 1u : 0u) | (b_str ? 2u : 0u));
            result = {{elem_seq_type(pair_e), {t1, t2}, false}, {}, member_token,
                      Builtin::LinqArray, encode_op(Action::ZipTuple, pair_e, flags)};
            return true;
        }
        return false;
    }

    // 2. 3-arg Zip<TFirst, TSecond, TResult>(..., Func<TFirst, TSecond, TResult>)
    // Only bind here when at least one type arg is String (all-int stays on existing LinqOp::Zip).
    if (name == "Zip" && args.size() == 3 &&
        is_int_or_str(args[0]) && is_int_or_str(args[1]) && is_int_or_str(args[2]) &&
        (args[0].kind == E::String || args[1].kind == E::String || args[2].kind == E::String)) {
        if (sig.take({0x10, 3, 3}) && seq_mvar(sig, 2) && seq_mvar(sig, 0) && seq_mvar(sig, 1) &&
            sig.take({0x15, 0x12}) && sig.runtime("Func`3") &&
            sig.end({3, 0x1e, 0, 0x1e, 1, 0x1e, 2})) {
            const bool a_str = args[0].kind == E::String;
            const bool b_str = args[1].kind == E::String;
            const bool r_str = args[2].kind == E::String;
            const Type t1 = a_str ? string_sequence : Type{Kind::IntEnumerable};
            const Type t2 = b_str ? string_sequence : Type{Kind::IntEnumerable};
            const Type tr = r_str ? string_sequence : Type{Kind::IntEnumerable};
            const Type fn = find_zip_func_type(module, a_str ? 0x0eu : 8u, b_str ? 0x0eu : 8u, r_str ? 0x0eu : 8u);
            const uint8_t flags = static_cast<uint8_t>((a_str ? 1u : 0u) | (b_str ? 2u : 0u) | (r_str ? 4u : 0u));
            result = {{tr, {t1, t2, fn}, false}, {}, member_token,
                      Builtin::LinqArray, encode_op(Action::ZipFunc, r_str ? Elem::String : Elem::Int, flags)};
            return true;
        }
        return false;
    }

    // 3. 1-arity methods on String or ValueTuple<T1, T2> (all-Int32 stays on existing bind_linq_value / linq_call).
    if (args.size() != 1) return false;
    Elem elem = Elem::Int;
    if (!node_elem(args[0], elem) || elem == Elem::Int) return false;
    const Type seq = elem_seq_type(elem);
    const Type val = elem_value_type(elem);
    const Type i32{Kind::I32};
    const Type cmp{Kind::StringComparer}; // Accepts null or StringComparer / EqualityComparer<string>
    (void)spec_token;

    if (elem == Elem::String) {
        if (name == "Distinct") {
            auto s1 = sig;
            if (s1.take({0x10, 1, 1}) && seq_mvar(s1, 0) && seq_mvar(s1, 0) && s1.end()) {
                result = {{seq, {seq}, false}, {}, member_token, Builtin::LinqArray,
                          encode_op(Action::Distinct, elem)};
                return true;
            }
            if (sig.take({0x10, 1, 2}) && seq_mvar(sig, 0) && seq_mvar(sig, 0) && cmp_mvar(sig, 0) && sig.end()) {
                result = {{seq, {seq, cmp}, false}, {}, member_token, Builtin::LinqArray,
                          encode_op(Action::DistinctCmp, elem)};
                return true;
            }
            return false;
        }
        if (name == "Union" || name == "Intersect" || name == "Except") {
            const Action a1 = name == "Union" ? Action::Union :
                              name == "Intersect" ? Action::Intersect : Action::Except;
            const Action a2 = name == "Union" ? Action::UnionCmp :
                              name == "Intersect" ? Action::IntersectCmp : Action::ExceptCmp;
            auto s1 = sig;
            if (s1.take({0x10, 1, 2}) && seq_mvar(s1, 0) && seq_mvar(s1, 0) && seq_mvar(s1, 0) && s1.end()) {
                result = {{seq, {seq, seq}, false}, {}, member_token, Builtin::LinqArray, encode_op(a1, elem)};
                return true;
            }
            if (sig.take({0x10, 1, 3}) && seq_mvar(sig, 0) && seq_mvar(sig, 0) && seq_mvar(sig, 0) &&
                cmp_mvar(sig, 0) && sig.end()) {
                result = {{seq, {seq, seq, cmp}, false}, {}, member_token, Builtin::LinqArray, encode_op(a2, elem)};
                return true;
            }
            return false;
        }
        if (name == "Concat") {
            if (sig.take({0x10, 1, 2}) && seq_mvar(sig, 0) && seq_mvar(sig, 0) && seq_mvar(sig, 0) && sig.end()) {
                result = {{seq, {seq, seq}, false}, {}, member_token, Builtin::LinqArray,
                          encode_op(Action::Concat, elem)};
                return true;
            }
            return false;
        }
        if (name == "Append" || name == "Prepend") {
            if (sig.take({0x10, 1, 2}) && seq_mvar(sig, 0) && seq_mvar(sig, 0) && sig.end({0x1e, 0})) {
                result = {{seq, {seq, val}, false}, {}, member_token, Builtin::LinqArray,
                          encode_op(name == "Append" ? Action::Append : Action::Prepend, elem)};
                return true;
            }
            return false;
        }
        if (name == "ToArray" && sig.take({0x10, 1, 1, 0x1d, 0x1e, 0}) && seq_mvar(sig, 0) && sig.end()) {
            result = {{elem_array_type(elem), {seq}, false}, {}, member_token, Builtin::LinqArray,
                      encode_op(Action::ToArray, elem)};
            return true;
        }
        if (name == "Empty" && sig.take({0x10, 1, 0}) && seq_mvar(sig, 0) && sig.end()) {
            result = {{seq, {}, false}, {}, member_token, Builtin::LinqArray, encode_op(Action::Empty, elem)};
            return true;
        }
    }

    // Shared consumers on both String and ValueTuple<(T1,T2)> sequences:
    if (name == "Count" && sig.take({0x10, 1, 1, 8}) && seq_mvar(sig, 0) && sig.end()) {
        result = {{i32, {seq}, false}, {}, member_token, Builtin::LinqArray, encode_op(Action::Count, elem)};
        return true;
    }
    if (name == "Any" && sig.take({0x10, 1, 1, 2}) && seq_mvar(sig, 0) && sig.end()) {
        result = {{i32, {seq}, false}, {}, member_token, Builtin::LinqArray, encode_op(Action::Any, elem)};
        return true;
    }
    if (name == "TryGetNonEnumeratedCount" && sig.take({0x10, 1, 2, 2}) && seq_mvar(sig, 0) && sig.end({0x10, 8})) {
        result = {{i32, {seq, {Kind::ByRef}}, false}, {}, member_token, Builtin::LinqArray,
                  encode_op(Action::TryGetNonEnumeratedCount, elem)};
        return true;
    }
    if (name == "First" || name == "Last" || name == "Single" ||
        name == "FirstOrDefault" || name == "LastOrDefault" || name == "SingleOrDefault") {
        auto s1 = sig;
        if (s1.take({0x10, 1, 1, 0x1e, 0}) && s1.take({0x15, 0x12}) &&
            s1.runtime("IEnumerable`1", collections_ns) && s1.end({1, 0x1e, 0})) {
            const Action act = name == "First" ? Action::First :
                               name == "Last" ? Action::Last :
                               name == "Single" ? Action::Single :
                               name == "FirstOrDefault" ? Action::FirstOrDefault :
                               name == "LastOrDefault" ? Action::LastOrDefault : Action::SingleOrDefault;
            result = {{val, {seq}, false}, {}, member_token, Builtin::LinqArray, encode_op(act, elem)};
            return true;
        }
        if ((name == "FirstOrDefault" || name == "LastOrDefault" || name == "SingleOrDefault") &&
            sig.take({0x10, 1, 2, 0x1e, 0}) && seq_mvar(sig, 0) && sig.end({0x1e, 0})) {
            const Action act = name == "FirstOrDefault" ? Action::FirstOrDefaultVal :
                               name == "LastOrDefault" ? Action::LastOrDefaultVal : Action::SingleOrDefaultVal;
            result = {{val, {seq, val}, false}, {}, member_token, Builtin::LinqArray, encode_op(act, elem)};
            return true;
        }
    }
    return false;
}

// Resolve a local sealed class implementing IEnumerable<string> + IEnumerator<string> + IDisposable.
// Mirrors local_cursor::resolve(module, owner, 8) without touching local_int_cursor.h.
inline std::map<uint32_t, uint32_t> resolve_string_cursor(const Module& module, uint32_t owner) {
    std::map<uint32_t, uint32_t> targets;
    const auto found = module.classes.find(owner);
    if (found == module.classes.end()) return {};
    const auto& info = found->second;
    if (!info.sealed || info.abstract || info.value_type || info.generic || info.is_interface) return {};
    const auto& t = module.tables;
    const auto rid = owner & 0xffffffu;
    const auto base = t.get(2, rid, 3);
    if ((base & 3u) != 1u || !runtime_type(module, base >> 2, "Object")) return {};
    bool has_src = false, has_cur = false, has_move = false, has_disp = false;
    const auto str_face = [&](Shape s, std::string_view n) {
        return s.take({0x15, 0x12}) && s.runtime(n, collections_ns) && s.end({1, 0x0e});
    };
    for (uint32_t i = 1; i <= t.count(9); ++i) {
        if (t.get(9, i, 0) != rid) continue;
        const auto face = t.get(9, i, 1);
        if ((face & 3u) == 2u) {
            Shape s(module, t.blob(t.get(27, face >> 2, 0)));
            has_src |= str_face(s, "IEnumerable`1");
            has_cur |= str_face(s, "IEnumerator`1");
        } else if ((face & 3u) == 1u) {
            has_move |= runtime_type(module, face >> 2, "IEnumerator", "System.Collections");
            has_disp |= runtime_type(module, face >> 2, "IDisposable");
        }
    }
    if (!has_src || !has_cur || !has_move || !has_disp) return {};
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    for (auto row = t.get(2, rid, 5); row < end; ++row) {
        const auto& m = module.image.methods.at(row - 1);
        if ((m.flags & 0x2457u) != 0x46u || m.calling_convention != 0x20 ||
            m.impl_flags || !m.il_size || m.parameter_count) continue;
        Shape s(module, t.blob(t.get(6, row, 4)));
        if (!s.take({0x20, 0})) continue;
        uint32_t slot = UINT32_MAX;
        if (m.name == "GetEnumerator" && str_face(s, "IEnumerator`1")) slot = 0; // Open
        else if (m.name == "MoveNext" && s.end({2})) slot = 1;                  // Move
        else if (m.name == "get_Current" && s.end({0x0e})) slot = 2;            // Current
        else if (m.name == "Dispose" && s.end({1})) slot = 3;                   // Dispose
        else continue;
        if (!targets.emplace(slot, m.token).second) return {};
    }
    return targets.size() == 4 ? targets : std::map<uint32_t, uint32_t>{};
}

inline bool verified_string_cursor(const Module& module, const Plan& plan, uint32_t owner) {
    if ((owner >> 24) != 2u) return false;
    const auto it = plan.overrides.find(owner);
    if (it == plan.overrides.end() || it->second.size() != 4) return false;
    const auto expected = resolve_string_cursor(module, owner);
    if (expected.size() != 4 || it->second != expected) return false;
    for (const auto& [slot, tok] : expected) {
        const auto fn = plan.methods.find(tok);
        if (fn == plan.methods.end() || fn->second.owner != owner) return false;
        const auto& sig = fn->second.signature;
        if (!sig.instance || !sig.parameters.empty()) return false;
        if (slot == 0 && sig.result != Type{Kind::Object, owner}) return false;
        if (slot == 1 && sig.result != Type{Kind::I32}) return false;
        if (slot == 2 && sig.result != Type{Kind::String}) return false;
        if (slot == 3 && sig.result != Type{}) return false;
    }
    return true;
}

}  // namespace linq_setops

struct LinkedLinqSetOps {
    const Module* linq = nullptr;
    const Module* core = nullptr;
    const Module* runtime = nullptr;
    size_t il_bytes = 0;

    // Resolved TypeDefs in System.Linq.dll
    uint32_t td_enumerable = 0;
    uint32_t td_iterator = 0;
    uint32_t td_ap_base = 0;
    uint32_t td_ap1 = 0;
    uint32_t td_apn = 0;
    uint32_t td_concat_base = 0;
    uint32_t td_concat2 = 0;
    uint32_t td_concatn = 0;
    uint32_t td_distinct = 0;
    uint32_t td_union_base = 0;
    uint32_t td_union2 = 0;
    uint32_t td_unionn = 0;
    uint32_t td_except_sm = 0;
    uint32_t td_intersect_sm = 0;
    uint32_t td_zip2_sm = 0;
    uint32_t td_zip3_sm = 0;
    uint32_t td_node = 0;
    uint32_t td_seg_builder = 0;
    uint32_t td_utilities = 0;
    uint32_t td_throw_helper = 0;
    uint32_t td_sr = 0;

    // Resolved TypeDefs in System.Private.CoreLib.dll
    uint32_t td_core_hashset = 0;
    uint32_t td_core_hash_helpers = 0;
    uint32_t td_core_string = 0;
    uint32_t td_core_nonrand = 0;
    uint32_t td_core_ordinal_cmp = 0;
    uint32_t td_core_bitops = 0;
    uint32_t td_core_throw_helper = 0;
    uint32_t td_core_sr = 0;

    // Resolved MethodDefs in System.Linq.dll
    uint32_t m_append = 0, m_prepend = 0, m_concat = 0;
    uint32_t m_distinct1 = 0, m_distinct2 = 0;
    uint32_t m_except1 = 0, m_except2 = 0, m_except_iter = 0;
    uint32_t m_intersect1 = 0, m_intersect2 = 0, m_intersect_iter = 0;
    uint32_t m_union1 = 0, m_union2 = 0;
    uint32_t m_zip2 = 0, m_zip3 = 0, m_zip2_iter = 0, m_zip3_iter = 0;
    uint32_t m_is_empty_array = 0, m_is_size_opt = 0, m_empty = 0;
    uint32_t m_to_array = 0, m_icoll_to_array = 0, m_enum_to_array = 0;
    uint32_t m_count = 0, m_any = 0, m_try_non_enum_count = 0;
    uint32_t m_first = 0, m_first_or_def1 = 0, m_first_or_def2 = 0, m_try_first = 0, m_try_first_non = 0;
    uint32_t m_last = 0, m_last_or_def1 = 0, m_last_or_def2 = 0, m_try_last = 0, m_try_last_non = 0;
    uint32_t m_single = 0, m_single_or_def1 = 0, m_single_or_def2 = 0, m_try_single = 0;
    uint32_t m_are_cmp_equal = 0;
    uint32_t m_throw_arg_null = 0, m_throw_arg_oor = 0, m_throw_no_elem = 0, m_throw_more_one = 0;
    uint32_t m_throw_not_supp = 0, m_throw_overflow = 0, m_get_arg_str = 0;
    uint32_t m_sr_no_elem = 0, m_sr_more_one = 0;

    // Iterator<T>
    uint32_t m_iter_ctor = 0, m_iter_current = 0, m_iter_dispose = 0, m_iter_get_enum = 0;
    uint32_t m_iter_iface_get_enum = 0, m_iter_try_first = 0, m_iter_try_last = 0;
    // AppendPrepend*
    uint32_t m_ap_ctor = 0, m_ap_get_src = 0, m_ap_load = 0, m_ap_dispose = 0;
    uint32_t m_ap1_ctor = 0, m_ap1_clone = 0, m_ap1_move = 0, m_ap1_append = 0, m_ap1_prepend = 0;
    uint32_t m_ap1_lazy_to_arr = 0, m_ap1_to_arr = 0, m_ap1_get_count = 0, m_ap1_try_first = 0, m_ap1_try_last = 0;
    uint32_t m_apn_ctor = 0, m_apn_clone = 0, m_apn_move = 0, m_apn_append = 0, m_apn_prepend = 0;
    uint32_t m_apn_lazy_to_arr = 0, m_apn_to_arr = 0, m_apn_get_count = 0;
    // Concat*
    uint32_t m_cat_ctor = 0, m_cat_dispose = 0, m_cat_move = 0;
    uint32_t m_cat2_ctor = 0, m_cat2_clone = 0, m_cat2_concat = 0, m_cat2_get_enum = 0;
    uint32_t m_cat2_get_count = 0, m_cat2_to_arr = 0, m_cat2_try_first = 0, m_cat2_try_last = 0;
    uint32_t m_catn_ctor = 0, m_catn_prev = 0, m_catn_clone = 0, m_catn_concat = 0, m_catn_get_enum = 0;
    uint32_t m_catn_get_count = 0, m_catn_to_arr = 0, m_catn_lazy_arr = 0, m_catn_pre_arr = 0;
    uint32_t m_catn_try_first = 0, m_catn_try_last = 0;
    // Distinct
    uint32_t m_dist_ctor = 0, m_dist_clone = 0, m_dist_move = 0, m_dist_dispose = 0;
    uint32_t m_dist_to_arr = 0, m_dist_get_count = 0, m_dist_try_first = 0;
    // Union*
    uint32_t m_uni_ctor = 0, m_uni_dispose = 0, m_uni_set_enum = 0, m_uni_store_first = 0;
    uint32_t m_uni_get_next = 0, m_uni_move = 0, m_uni_fill_set = 0, m_uni_to_arr = 0;
    uint32_t m_uni_get_count = 0, m_uni_try_first = 0;
    uint32_t m_uni2_ctor = 0, m_uni2_clone = 0, m_uni2_get_enum = 0, m_uni2_union = 0;
    uint32_t m_unin_ctor = 0, m_unin_clone = 0, m_unin_get_enum = 0, m_unin_union = 0;
    // Except / Intersect / Zip2 / Zip3 state machines
    uint32_t m_exc_ctor = 0, m_exc_dispose = 0, m_exc_move = 0, m_exc_fin1 = 0, m_exc_cur = 0, m_exc_get_enum = 0;
    uint32_t m_int_ctor = 0, m_int_dispose = 0, m_int_move = 0, m_int_fin1 = 0, m_int_cur = 0, m_int_get_enum = 0;
    uint32_t m_zip2_ctor = 0, m_zip2_dispose = 0, m_zip2_move = 0, m_zip2_fin1 = 0, m_zip2_fin2 = 0, m_zip2_cur = 0, m_zip2_get_enum = 0;
    uint32_t m_zip3_ctor = 0, m_zip3_dispose = 0, m_zip3_move = 0, m_zip3_fin1 = 0, m_zip3_fin2 = 0, m_zip3_cur = 0, m_zip3_get_enum = 0;
    // SingleLinkedNode
    uint32_t m_node_ctor1 = 0, m_node_ctor2 = 0, m_node_item = 0, m_node_linked = 0;
    uint32_t m_node_add = 0, m_node_get = 0, m_node_to_arr = 0, m_node_fill = 0, m_node_fill_rev = 0;
    // SegmentedArrayBuilder
    uint32_t m_seg_ctor = 0, m_seg_dispose = 0, m_seg_return = 0, m_seg_count = 0;
    uint32_t m_seg_add = 0, m_seg_add_slow = 0, m_seg_add_range = 0, m_seg_add_non_icoll = 0;
    uint32_t m_seg_add_non_inlined = 0, m_seg_to_arr0 = 0, m_seg_to_arr1 = 0;
    uint32_t m_seg_to_span = 0, m_seg_to_span_inlined = 0, m_seg_expand = 0;

    // Resolved MethodDefs in System.Private.CoreLib.dll (HashSet<T> + HashHelpers + String hashing)
    uint32_t c_hs_ctor0 = 0, c_hs_ctor_cmp = 0, c_hs_ctor_cap_cmp = 0, c_hs_ctor_enum_cmp = 0;
    uint32_t c_hs_add = 0, c_hs_add_if = 0, c_hs_remove = 0, c_hs_union_with = 0;
    uint32_t c_hs_get_count = 0, c_hs_copy2 = 0, c_hs_copy3 = 0;
    uint32_t c_hs_init = 0, c_hs_resize0 = 0, c_hs_resize2 = 0, c_hs_get_bucket = 0;
    uint32_t c_hs_trim0 = 0, c_hs_trim1 = 0, c_hs_construct_from = 0, c_hs_eq_cmp = 0;
    uint32_t c_hh_get_prime = 0, c_hh_expand_prime = 0, c_hh_is_prime = 0;
    uint32_t c_hh_get_mult = 0, c_hh_fast_mod = 0, c_hh_primes_prop = 0;
    uint32_t c_str_nonrand_hash = 0, c_bitops_rotl = 0;
    uint32_t c_nonrand_get_cmp = 0, c_nonrand_equals = 0, c_nonrand_hash = 0;
    uint32_t c_str_equals2 = 0;
    uint32_t c_th_arg_null = 0, c_th_arg_oor = 0, c_th_get_arg = 0;
    uint32_t c_sr_no_elem_key = 0;

    // CoreLib HashHelpers.Primes 288-byte #RVA table & cached SR strings
    std::vector<uint8_t> primes_rva;
    std::u16string msg_no_elements;
    std::u16string msg_more_than_one;

    // Decoded IL functions (with EH handlers decoded!) keyed by MethodDef token
    std::map<uint32_t, Function> linq_bodies;
    std::map<uint32_t, Function> core_bodies;

    // Metadata MemberRef/MethodSpec/FieldDef fast resolution caches (built & validated at bind time)
    struct ResolvedRef {
        bool in_core = false;
        uint32_t def_token = 0; // MethodDef if local/CoreLib IL body, 0 if service
        std::string owner;
        std::string name;
        uint32_t param_count = 0;
        bool has_this = false;
    };
    std::map<uint32_t, ResolvedRef> linq_refs;  // keyed by 0x0A/0x2B/0x06 token in System.Linq.dll
    std::map<uint32_t, ResolvedRef> core_refs;  // keyed by 0x0A/0x2B/0x06 token in CoreLib

    struct ResolvedField {
        std::string owner;
        std::string name;
    };
    std::map<uint32_t, ResolvedField> linq_fields; // keyed by 0x04/0x0A token in System.Linq.dll
    std::map<uint32_t, ResolvedField> core_fields; // keyed by 0x04/0x0A token in CoreLib

    std::map<uint32_t, std::string> linq_types; // keyed by 0x01/0x02/0x1B token in System.Linq.dll
    std::map<uint32_t, std::string> core_types; // keyed by 0x01/0x02/0x1B token in CoreLib

    std::map<uint32_t, std::u16string> linq_strings; // UserString 0x70... cache in System.Linq.dll
    std::map<uint32_t, std::u16string> core_strings; // UserString 0x70... cache in CoreLib
    std::map<std::string, uint32_t> service_tokens;  // CoreLib MethodDef tokens for service audit events
};

}  // namespace novaclr::vm::typed

#endif
