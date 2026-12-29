// Included by managed_calls.cpp. Verifies and binds original .NET 10.0.14
// CoreLib IL graphs for Memory<T>, ReadOnlyMemory<T>, MemoryExtensions.AsMemory/CopyTo,
// and writable Span<object>.
#include "vm/typed/linked_memory_ops.h"
#include "vm/typed/linked_array_empty.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/span_bind.h"
#include "vm/typed/storage.h"
#include "metadata/user_string.h"

#include <array>
#include <cstring>
#include <limits>

namespace novaclr::vm::typed {
namespace memory_ops_detail {

using Op = MemoryOpsRequest::Operation;

inline bool core_system(Shape& sig, bool core, std::string_view name, std::string_view space = "System") {
    if (!core) return sig.runtime(name, space);
    uint32_t tok = 0;
    if (!sig.type_def(tok)) return false;
    const auto& t = sig.module().tables;
    const auto row = tok & 0xffffffu;
    return (tok >> 24) == 2 && row && row <= t.count(2) &&
           t.string(t.get(2, row, 2)) == space && t.string(t.get(2, row, 1)) == name;
}

inline bool mem_type(Shape& sig, bool core, bool readonly, uint8_t var) {
    return sig.take({0x15, 0x11}) &&
           core_system(sig, core, readonly ? "ReadOnlyMemory`1" : "Memory`1") &&
           sig.take({1, var, 0});
}

inline bool mem_char_type(Shape& sig, bool core, bool readonly) {
    return sig.take({0x15, 0x11}) &&
           core_system(sig, core, readonly ? "ReadOnlyMemory`1" : "Memory`1") &&
           sig.take({1, 3});
}

inline bool sp_type(Shape& sig, bool core, bool readonly, uint8_t var) {
    return sig.take({0x15, 0x11}) &&
           core_system(sig, core, readonly ? "ReadOnlySpan`1" : "Span`1") &&
           sig.take({1, var, 0});
}

inline uint8_t element_from_shape(Shape sig, const std::vector<Type>& method_args,
                                  const std::vector<Type>& declaring_args) {
    if (sig.end({3})) return 3;
    if (sig.end({5})) return 5;
    if (sig.end({8})) return 8;
    if (sig.end({0x1c})) return 0x1c;
    const bool from_decl = sig.take({0x13});
    if (!from_decl && !sig.take({0x1e})) return 0;
    const auto& args = from_decl ? declaring_args : method_args;
    for (size_t i = 0; i < args.size() && i < 128; ++i) {
        if (!sig.end({static_cast<uint8_t>(i)})) continue;
        if (args[i] == Type{Kind::I32, 3}) return 3;
        if (args[i] == Type{Kind::I32, 5}) return 5;
        if (args[i] == Type{Kind::I32}) return 8;
        if (args[i] == Type{Kind::Object}) return 0x1c;
    }
    return 0;
}

inline bool memory_member_sig(Shape sig, std::string_view name, bool core, bool readonly, Op op, uint8_t arity) {
    switch (op) {
    case Op::MemoryCtor:
        return name == ".ctor" && sig.take({0x20, arity, 1, 0x1d, 0x13, 0}) &&
               (arity == 1 ? sig.end() : arity == 2 ? sig.end({8}) : arity == 3 && sig.end({8, 8}));
    case Op::MemorySlice:
        return name == "Slice" && sig.take({0x20, arity}) && mem_type(sig, core, readonly, 0x13) &&
               (arity == 1 ? sig.end({8}) : arity == 2 && sig.end({8, 8}));
    case Op::MemorySpan:
        return name == "get_Span" && !arity && sig.take({0x20, 0}) && sp_type(sig, core, readonly, 0x13) && sig.end();
    case Op::MemoryLength:
        return name == "get_Length" && !arity && sig.end({0x20, 0, 8});
    case Op::MemoryIsEmpty:
        return name == "get_IsEmpty" && !arity && sig.end({0x20, 0, 2});
    case Op::MemoryEmpty:
        return name == "get_Empty" && !arity && sig.take({0, 0}) && mem_type(sig, core, readonly, 0x13) && sig.end();
    case Op::MemoryArray:
        return name == "op_Implicit" && arity == 1 && sig.take({0, 1}) &&
               mem_type(sig, core, readonly, 0x13) && sig.end({0x1d, 0x13, 0});
    case Op::MemoryReadOnly:
        return !readonly && name == "op_Implicit" && arity == 1 && sig.take({0, 1}) &&
               mem_type(sig, core, true, 0x13) && mem_type(sig, core, false, 0x13) && sig.end();
    case Op::MemoryToArray:
        return name == "ToArray" && !arity && sig.end({0x20, 0, 0x1d, 0x13, 0});
    case Op::MemoryCopyTo:
        return name == "CopyTo" && arity == 1 && sig.take({0x20, 1, 1}) &&
               mem_type(sig, core, false, 0x13) && sig.end();
    case Op::MemoryTryCopyTo:
        return name == "TryCopyTo" && arity == 1 && sig.take({0x20, 1, 2}) &&
               mem_type(sig, core, false, 0x13) && sig.end();
    case Op::MemoryEquals:
        return name == "Equals" && arity == 1 && sig.take({0x20, 1, 2}) &&
               mem_type(sig, core, readonly, 0x13) && sig.end();
    case Op::MemoryEqualsObject:
        return name == "Equals" && arity == 1 && sig.end({0x20, 1, 2, 0x1c});
    case Op::MemoryGetHashCode:
        return name == "GetHashCode" && !arity && sig.end({0x20, 0, 8});
    default: return false;
    }
}

inline bool span_member_sig(Shape sig, std::string_view name, bool core, bool readonly, Op op, uint8_t arity) {
    switch (op) {
    case Op::ObjectSpanCtor:
        return name == ".ctor" && sig.take({0x20, arity, 1, 0x1d, 0x13, 0}) &&
               (arity == 1 ? sig.end() : arity == 3 && sig.end({8, 8}));
    case Op::ObjectSpanImplicitArray:
        return name == "op_Implicit" && arity == 1 && sig.take({0, 1}) &&
               sp_type(sig, core, readonly, 0x13) && sig.end({0x1d, 0x13, 0});
    case Op::ObjectSpanToReadOnly:
        return !readonly && name == "op_Implicit" && arity == 1 && sig.take({0, 1}) &&
               sp_type(sig, core, true, 0x13) && sp_type(sig, core, false, 0x13) && sig.end();
    case Op::ObjectSpanEmpty:
        return name == "get_Empty" && !arity && sig.take({0, 0}) && sp_type(sig, core, readonly, 0x13) && sig.end();
    case Op::ObjectSpanLength:
        return name == "get_Length" && !arity && sig.end({0x20, 0, 8});
    case Op::ObjectSpanIsEmpty:
        return name == "get_IsEmpty" && !arity && sig.end({0x20, 0, 2});
    case Op::ObjectSpanItem:
        return !readonly && name == "get_Item" && arity == 1 && sig.end({0x20, 1, 0x10, 0x13, 0, 8});
    case Op::ObjectSpanSlice:
        return name == "Slice" && sig.take({0x20, arity}) && sp_type(sig, core, readonly, 0x13) &&
               (arity == 1 ? sig.end({8}) : arity == 2 && sig.end({8, 8}));
    case Op::ObjectSpanCopyTo:
        return name == "CopyTo" && arity == 1 && sig.take({0x20, 1, 1}) &&
               sp_type(sig, core, false, 0x13) && sig.end();
    case Op::ObjectSpanTryCopyTo:
        return name == "TryCopyTo" && arity == 1 && sig.take({0x20, 1, 2}) &&
               sp_type(sig, core, false, 0x13) && sig.end();
    case Op::ObjectSpanToArray:
        return name == "ToArray" && !arity && sig.end({0x20, 0, 0x1d, 0x13, 0});
    default: return false;
    }
}

inline bool extension_sig(Shape sig, std::string_view name, bool core, Op op, uint8_t arity) {
    switch (op) {
    case Op::ExtAsMemoryString:
        return name == "AsMemory" && arity == 1 && sig.take({0, 1}) &&
               mem_char_type(sig, core, true) && sig.end({0x0e});
    case Op::ExtAsMemoryStringStart:
        return name == "AsMemory" && arity == 2 && sig.take({0, 2}) &&
               mem_char_type(sig, core, true) && sig.end({0x0e, 8});
    case Op::ExtAsMemoryStringIndex:
        return name == "AsMemory" && arity == 2 && sig.take({0, 2}) &&
               mem_char_type(sig, core, true) && sig.take({0x0e, 0x11}) &&
               core_system(sig, core, "Index") && sig.end();
    case Op::ExtAsMemoryStringRange:
        return name == "AsMemory" && arity == 2 && sig.take({0, 2}) &&
               mem_char_type(sig, core, true) && sig.take({0x0e, 0x11}) &&
               core_system(sig, core, "Range") && sig.end();
    case Op::ExtAsMemoryStringStartLen:
        return name == "AsMemory" && arity == 3 && sig.take({0, 3}) &&
               mem_char_type(sig, core, true) && sig.end({0x0e, 8, 8});
    case Op::ExtAsMemoryArray:
        return name == "AsMemory" && arity == 1 && sig.take({0x10, 1, 1}) &&
               mem_type(sig, core, false, 0x1e) && sig.end({0x1d, 0x1e, 0});
    case Op::ExtAsMemoryArrayStart:
        return name == "AsMemory" && arity == 2 && sig.take({0x10, 1, 2}) &&
               mem_type(sig, core, false, 0x1e) && sig.end({0x1d, 0x1e, 0, 8});
    case Op::ExtAsMemoryArrayIndex:
        return name == "AsMemory" && arity == 2 && sig.take({0x10, 1, 2}) &&
               mem_type(sig, core, false, 0x1e) && sig.take({0x1d, 0x1e, 0, 0x11}) &&
               core_system(sig, core, "Index") && sig.end();
    case Op::ExtAsMemoryArrayRange:
        return name == "AsMemory" && arity == 2 && sig.take({0x10, 1, 2}) &&
               mem_type(sig, core, false, 0x1e) && sig.take({0x1d, 0x1e, 0, 0x11}) &&
               core_system(sig, core, "Range") && sig.end();
    case Op::ExtAsMemoryArrayStartLen:
        return name == "AsMemory" && arity == 3 && sig.take({0x10, 1, 3}) &&
               mem_type(sig, core, false, 0x1e) && sig.end({0x1d, 0x1e, 0, 8, 8});
    case Op::ExtCopyToMemory:
        return name == "CopyTo" && arity == 2 && sig.take({0x10, 1, 2, 1, 0x1d, 0x1e, 0}) &&
               mem_type(sig, core, false, 0x1e) && sig.end();
    default: return false;
    }
}

}  // namespace memory_ops_detail

bool MemoryOpsRequest::parse(const Module& source, uint32_t token, const std::vector<Type>& method_args,
                             const std::vector<Type>& declaring_args, MemoryOpsRequest& request) {
    using namespace memory_ops_detail;
    const auto& t = source.tables;
    uint32_t row = token & 0xffffffu;
    if (!row) return false;
    const bool is_spec = (token >> 24) == 43;
    if (is_spec) {
        if (row > t.count(43)) return false;
        const auto member = t.get(43, row, 0);
        if (!(member & 1u)) return false;
        row = member >> 1;
    } else if ((token >> 24) != 10) {
        return false;
    }
    if (!row || row > t.count(10)) return false;
    const auto name = t.string(t.get(10, row, 1));
    const auto parent = t.get(10, row, 0);
    const auto owner = parent >> 3;
    if (!owner) return false;
    Shape sig(source, t.blob(t.get(10, row, 2)));

    // 1. Generic MemoryExtensions: AsMemory<T>(T[], ...) and CopyTo<T>(T[], Memory<T>)
    if (is_spec) {
        if ((name != "AsMemory" && name != "CopyTo") || (parent & 7u) != 1 || owner > t.count(1) ||
            !memory_extensions_owner({source, token, 0, parent, name, sig, true, false}))
            return false;
        Shape spec(source, t.blob(t.get(43, token & 0xffffffu, 1)));
        if (!spec.take({10, 1})) return false;
        const uint8_t tag = element_from_shape(spec, method_args, declaring_args);
        if (!tag) return false;
        for (const auto op : {Op::ExtAsMemoryArray, Op::ExtAsMemoryArrayStart, Op::ExtAsMemoryArrayIndex,
                              Op::ExtAsMemoryArrayRange, Op::ExtAsMemoryArrayStartLen, Op::ExtCopyToMemory}) {
            const uint8_t ar = op == Op::ExtAsMemoryArray ? 1u : op == Op::ExtAsMemoryArrayStartLen ? 3u : 2u;
            if (!extension_sig(sig, name, false, op, ar)) continue;
            request = {token, tag, op, false, false, ar};
            return true;
        }
        return false;
    }

    // 2. Non-generic MemoryExtensions: AsMemory(string, ...)
    if (name == "AsMemory" && (parent & 7u) == 1 && owner <= t.count(1) &&
        memory_extensions_owner({source, token, 0, parent, name, sig, false, false})) {
        for (const auto op : {Op::ExtAsMemoryString, Op::ExtAsMemoryStringStart, Op::ExtAsMemoryStringIndex,
                              Op::ExtAsMemoryStringRange, Op::ExtAsMemoryStringStartLen}) {
            const uint8_t ar = op == Op::ExtAsMemoryString ? 1u : op == Op::ExtAsMemoryStringStartLen ? 3u : 2u;
            if (!extension_sig(sig, name, false, op, ar)) continue;
            request = {token, 3, op, true, false, ar};
            return true;
        }
        return false;
    }

    // 3. Closed MemberRef on Memory<T>, ReadOnlyMemory<T>, Span<object>, or ReadOnlySpan<object>.
    if ((parent & 7u) != 4 || owner > t.count(27)) return false;
    Shape spec(source, t.blob(t.get(27, owner, 0)));
    if (!spec.take({0x15, 0x11})) return false;

    auto mem_spec = spec;
    const bool ro_mem = mem_spec.runtime("ReadOnlyMemory`1");
    if ((ro_mem || mem_spec.runtime("Memory`1")) && mem_spec.take({1})) {
        const uint8_t tag = element_from_shape(mem_spec, method_args, declaring_args);
        if (!tag) return false;
        // ReadOnlyMemory<char> can point into a string. Its Span getter must run
        // Object.GetType and its nested calls before projecting the backing store.
        if (tag == 3 && ro_mem && memory_member_sig(sig, name, false, true, Op::MemorySpan, 0)) {
            request = {token, tag, Op::MemorySpan, true, false, 0};
            return true;
        }
        // Other scalar views retain their existing LinkedSpanTransfer paths.
        if (tag == 0x1c) {
            for (const auto op : {Op::MemoryCtor, Op::MemorySlice, Op::MemorySpan, Op::MemoryLength,
                                  Op::MemoryIsEmpty, Op::MemoryEmpty, Op::MemoryArray, Op::MemoryReadOnly,
                                  Op::MemoryToArray, Op::MemoryCopyTo, Op::MemoryTryCopyTo,
                                  Op::MemoryEquals, Op::MemoryEqualsObject, Op::MemoryGetHashCode}) {
                for (uint8_t ar = 0; ar <= 3; ++ar) {
                    if (op == Op::MemoryCtor && ar == 2) continue;
                    if (!memory_member_sig(sig, name, false, ro_mem, op, ar)) continue;
                    request = {token, tag, op, ro_mem, false, ar};
                    return true;
                }
            }
            return false;
        }
        for (const auto op : {Op::MemoryCopyTo, Op::MemoryTryCopyTo, Op::MemoryEquals,
                              Op::MemoryEqualsObject, Op::MemoryGetHashCode}) {
            const uint8_t ar = op == Op::MemoryGetHashCode ? 0u : 1u;
            if (!memory_member_sig(sig, name, false, ro_mem, op, ar)) continue;
            request = {token, tag, op, ro_mem, false, ar};
            return true;
        }
        return false;
    }

    auto sp_spec = spec;
    const bool ro_sp = sp_spec.runtime("ReadOnlySpan`1");
    if ((ro_sp || sp_spec.runtime("Span`1")) && sp_spec.take({1})) {
        const uint8_t tag = element_from_shape(sp_spec, method_args, declaring_args);
        if (tag != 0x1c) return false;
        if (ro_sp) {
            for (const auto op : {Op::ObjectSpanCopyTo, Op::ObjectSpanTryCopyTo, Op::ObjectSpanToArray}) {
                const uint8_t ar = op == Op::ObjectSpanToArray ? 0u : 1u;
                if (!span_member_sig(sig, name, false, true, op, ar)) continue;
                request = {token, tag, op, true, false, ar};
                return true;
            }
            return false;
        }
        for (const auto op : {Op::ObjectSpanCtor, Op::ObjectSpanImplicitArray, Op::ObjectSpanToReadOnly,
                              Op::ObjectSpanEmpty, Op::ObjectSpanLength, Op::ObjectSpanIsEmpty,
                              Op::ObjectSpanItem, Op::ObjectSpanSlice, Op::ObjectSpanCopyTo,
                              Op::ObjectSpanTryCopyTo, Op::ObjectSpanToArray}) {
            for (uint8_t ar = 0; ar <= 3; ++ar) {
                if (!span_member_sig(sig, name, false, false, op, ar)) continue;
                request = {token, tag, op, false, false, ar};
                return true;
            }
        }
    }
    return false;
}

bool MemoryOpsRequest::parse_constrained(const Module& source, uint32_t token, uint32_t constraint,
                                         const std::vector<Type>& method_args,
                                         const std::vector<Type>& declaring_args,
                                         MemoryOpsRequest& request) {
    using namespace memory_ops_detail;
    const auto& t = source.tables;
    const auto row = token & 0xffffffu;
    const auto c_row = constraint & 0xffffffu;
    if ((token >> 24) != 10 || !row || row > t.count(10)) return false;
    if ((constraint >> 24) != 27 || !c_row || c_row > t.count(27)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1 || !runtime_type(source, parent >> 3, "Object")) return false;
    const auto name = t.string(t.get(10, row, 1));
    Shape sig(source, t.blob(t.get(10, row, 2)));
    const bool eq = name == "Equals" && sig.end({0x20, 1, 2, 0x1c});
    const bool hash = !eq && name == "GetHashCode" && sig.end({0x20, 0, 8});
    if (!eq && !hash) return false;
    Shape spec(source, t.blob(t.get(27, c_row, 0)));
    if (!spec.take({0x15, 0x11})) return false;
    const bool ro = spec.runtime("ReadOnlyMemory`1");
    if ((!ro && !spec.runtime("Memory`1")) || !spec.take({1})) return false;
    const uint8_t tag = element_from_shape(spec, method_args, declaring_args);
    if (!tag) return false;
    request = {token, tag, eq ? Op::MemoryEqualsObject : Op::MemoryGetHashCode, ro, true, eq ? uint8_t{1} : uint8_t{0}};
    return true;
}

Call MemoryOpsRequest::binding() const {
    Call call{};
    call.builtin = Builtin::LinkedMemoryOps;
    call.id = cache_key();
    call.method = token;
    auto& sig = call.signature;

    if (string_extension()) {
        sig.result = {Kind::ReadOnlyCharMemory};
        sig.parameters.push_back({Kind::String});
        if (operation == Operation::ExtAsMemoryStringIndex) sig.parameters.push_back({Kind::IndexValue});
        else if (operation == Operation::ExtAsMemoryStringRange) sig.parameters.push_back({Kind::RangeValue});
        else while (sig.parameters.size() < arity) sig.parameters.push_back({Kind::I32});
        return call;
    }
    if (array_extension()) {
        sig.result = memory_type(false);
        sig.parameters.push_back({array_kind()});
        if (operation == Operation::ExtAsMemoryArrayIndex) sig.parameters.push_back({Kind::IndexValue});
        else if (operation == Operation::ExtAsMemoryArrayRange) sig.parameters.push_back({Kind::RangeValue});
        else while (sig.parameters.size() < arity) sig.parameters.push_back({Kind::I32});
        return call;
    }
    if (operation == Operation::ExtCopyToMemory) {
        sig.parameters = {{array_kind()}, memory_type(false)};
        return call;
    }
    if (object_span()) {
        const auto owner_t = span_type(readonly);
        sig.instance = operation != Operation::ObjectSpanImplicitArray &&
                       operation != Operation::ObjectSpanToReadOnly &&
                       operation != Operation::ObjectSpanEmpty;
        if (sig.instance) call.owner = owner_t;
        switch (operation) {
        case Operation::ObjectSpanCtor:
            sig.parameters.push_back({Kind::ObjectArray});
            if (arity == 3) {
                sig.parameters.push_back({Kind::I32});
                sig.parameters.push_back({Kind::I32});
            }
            break;
        case Operation::ObjectSpanImplicitArray:
            sig.result = owner_t;
            sig.parameters = {{Kind::ObjectArray}};
            break;
        case Operation::ObjectSpanToReadOnly:
            sig.result = {Kind::ReadOnlyObjectSpan};
            sig.parameters = {{Kind::ObjectSpan}};
            break;
        case Operation::ObjectSpanEmpty:
            sig.result = owner_t;
            break;
        case Operation::ObjectSpanLength:
        case Operation::ObjectSpanIsEmpty:
            sig.result = {Kind::I32};
            break;
        case Operation::ObjectSpanItem:
            sig.result = {Kind::ObjectElementAddress};
            sig.parameters = {{Kind::I32}};
            break;
        case Operation::ObjectSpanSlice:
            sig.result = owner_t;
            sig.parameters.push_back({Kind::I32});
            if (arity == 2) sig.parameters.push_back({Kind::I32});
            break;
        case Operation::ObjectSpanCopyTo:
            sig.parameters = {{Kind::ObjectSpan}};
            break;
        case Operation::ObjectSpanTryCopyTo:
            sig.result = {Kind::I32};
            sig.parameters = {{Kind::ObjectSpan}};
            break;
        case Operation::ObjectSpanToArray:
            sig.result = {Kind::ObjectArray};
            break;
        default: break;
        }
        return call;
    }

    const auto owner_t = memory_type(readonly);
    sig.instance = operation != Operation::MemoryEmpty && operation != Operation::MemoryArray &&
                   operation != Operation::MemoryReadOnly;
    if (sig.instance) call.owner = owner_t;
    switch (operation) {
    case Operation::MemoryCtor:
        sig.parameters.push_back({array_kind()});
        if (arity == 3) {
            sig.parameters.push_back({Kind::I32});
            sig.parameters.push_back({Kind::I32});
        }
        break;
    case Operation::MemoryArray:
        sig.result = owner_t;
        sig.parameters = {{array_kind()}};
        break;
    case Operation::MemoryReadOnly:
        sig.result = memory_type(true);
        sig.parameters = {memory_type(false)};
        break;
    case Operation::MemoryEmpty:
        sig.result = owner_t;
        break;
    case Operation::MemoryLength:
    case Operation::MemoryIsEmpty:
    case Operation::MemoryGetHashCode:
        sig.result = {Kind::I32};
        break;
    case Operation::MemorySpan:
        sig.result = span_type(readonly);
        break;
    case Operation::MemorySlice:
        sig.result = owner_t;
        sig.parameters.push_back({Kind::I32});
        if (arity == 2) sig.parameters.push_back({Kind::I32});
        break;
    case Operation::MemoryToArray:
        sig.result = {array_kind()};
        break;
    case Operation::MemoryCopyTo:
        sig.parameters = {memory_type(false)};
        break;
    case Operation::MemoryTryCopyTo:
        sig.result = {Kind::I32};
        sig.parameters = {memory_type(false)};
        break;
    case Operation::MemoryEquals:
        sig.result = {Kind::I32};
        sig.parameters = {owner_t};
        break;
    case Operation::MemoryEqualsObject:
        sig.result = {Kind::I32};
        sig.parameters = {{Kind::Object}};
        break;
    default: break;
    }
    return call;
}

struct LinkedMemoryOps::Builder {
    using Op = MemoryOpsRequest::Operation;
    LinkedMemoryOps& graph;
    const Module& core;

    static void check(bool ok, size_t at = 0) {
        if (!ok) throw metadata::ParseError{5, at, "unsupported memory operation IL"};
    }

    bool named(uint32_t tok, std::string_view name, std::string_view space = "System") const {
        if ((tok >> 24) != 2) return false;
        const auto row = tok & 0xffffffu;
        const auto& t = core.tables;
        return row && row <= t.count(2) && t.string(t.get(2, row, 1)) == name &&
               t.string(t.get(2, row, 2)) == space;
    }

    uint32_t find_type(std::string_view name, std::string_view space = "System") const {
        uint32_t found = 0;
        for (const auto& c : core.classes) {
            if (c.second.enclosing || !named(c.first, name, space)) continue;
            check(!found);
            found = c.first;
        }
        check(found != 0);
        return found;
    }

    const Method& find_method_on(uint32_t owner_rid, std::function<bool(const Method&, Shape)> pred) const {
        const auto& t = core.tables;
        check(owner_rid && owner_rid <= t.count(2));
        const auto end = owner_rid < t.count(2) ? t.get(2, owner_rid + 1, 5) : t.count(6) + 1;
        const Method* found = nullptr;
        for (auto rid = t.get(2, owner_rid, 5); rid < end; ++rid) {
            const auto& m = core.image.methods.at(rid - 1);
            Shape sig(core, {m.signature_offset, m.signature_size});
            if (!pred(m, sig)) continue;
            check(!found);
            found = &m;
        }
        check(found != nullptr);
        return *found;
    }

    const Method& find_memory(uint32_t owner_rid, Op op, bool readonly, uint8_t arity, bool internal = false) const {
        return find_method_on(owner_rid, [&](const Method& m, Shape sig) {
            if (internal && arity == 3) {
                return m.name == ".ctor" && m.flags == 0x1883 && m.impl_flags == 0x100 &&
                       sig.end({0x20, 3, 1, 0x1c, 8, 8});
            }
            if (internal && arity == 2) {
                return !readonly && m.name == ".ctor" && m.flags == 0x1883 && m.impl_flags == 0x100 &&
                       sig.end({0x20, 2, 1, 0x1d, 0x13, 0, 8});
            }
            if (!memory_ops_detail::memory_member_sig(sig, m.name, true, readonly, op, arity)) return false;
            const uint32_t flags = op == Op::MemoryCtor ? 0x1886u :
                (op == Op::MemoryEmpty || op == Op::MemoryArray || op == Op::MemoryReadOnly) ? 0x0896u :
                (op == Op::MemoryLength || op == Op::MemoryIsEmpty || op == Op::MemorySpan) ? 0x0886u :
                (op == Op::MemoryEqualsObject || op == Op::MemoryGetHashCode) ? 0x00c6u :
                op == Op::MemoryEquals ? 0x01e6u : 0x0086u;
            const uint32_t impl = (op == Op::MemoryCtor || op == Op::MemorySlice || op == Op::MemorySpan) ? 0x100u : 0u;
            return m.flags == flags && m.impl_flags == impl;
        });
    }

    const Method& find_span(uint32_t owner_rid, Op op, bool readonly, uint8_t arity, bool byref = false) const {
        return find_method_on(owner_rid, [&](const Method& m, Shape sig) {
            if (byref) {
                return m.name == ".ctor" && m.flags == 0x1883 && m.impl_flags == 0x100 &&
                       sig.end({0x20, 2, 1, 0x10, 0x13, 0, 8});
            }
            if (!memory_ops_detail::span_member_sig(sig, m.name, true, readonly, op, arity)) return false;
            const uint32_t flags = op == Op::ObjectSpanCtor ? 0x1886u :
                (op == Op::ObjectSpanImplicitArray || op == Op::ObjectSpanToReadOnly ||
                 op == Op::ObjectSpanEmpty) ? 0x0896u :
                (op == Op::ObjectSpanLength || op == Op::ObjectSpanIsEmpty ||
                 op == Op::ObjectSpanItem) ? 0x0886u : 0x0086u;
            const uint32_t impl = (op == Op::ObjectSpanCtor || op == Op::ObjectSpanItem ||
                op == Op::ObjectSpanSlice || op == Op::ObjectSpanCopyTo ||
                (op == Op::ObjectSpanToArray && !readonly)) ? 0x100u : 0u;
            return m.flags == flags && m.impl_flags == impl;
        });
    }

    const Method& find_extension(uint32_t owner_rid, Op op, uint8_t arity) const {
        return find_method_on(owner_rid, [&](const Method& m, Shape sig) {
            if (!memory_ops_detail::extension_sig(sig, m.name, true, op, arity)) return false;
            const uint32_t impl = op == Op::ExtCopyToMemory ? 0x100u : 0u;
            return m.flags == 0x0096u && m.impl_flags == impl;
        });
    }

    const Method& find_value_override(const Method& slot) const {
        const auto rt = find_type("RuntimeType");
        return find_method_on(rt & 0xffffffu, [&](const Method& m, Shape sig) {
            return m.name == slot.name && m.flags == 0x00c4u && !m.impl_flags && sig.end({0x20, 0, 2});
        });
    }

    const Method& find_int32_hash() const {
        const auto i32 = find_type("Int32");
        return find_method_on(i32 & 0xffffffu, [&](const Method& m, Shape sig) {
            return m.name == "GetHashCode" && m.flags == 0x00c6u && !m.impl_flags && sig.end({0x20, 0, 8});
        });
    }

    Edge nested(const Method& m, bool construct = false) {
        const auto id = bind(m);
        return {construct ? Action::Construct : Action::Call, id, &m};
    }

    bool parse_spec_owner(uint32_t spec_token, uint32_t& out_type, bool& out_ro, bool& out_is_mem) const {
        const auto& t = core.tables;
        const auto row = spec_token & 0xffffffu;
        if ((spec_token >> 24) != 27 || !row || row > t.count(27)) return false;
        Shape s(core, t.blob(t.get(27, row, 0)));
        if (!s.take({0x15, 0x11}) || !s.type_def(out_type)) return false;
        const bool is_mem = named(out_type, "Memory`1");
        const bool is_rom = named(out_type, "ReadOnlyMemory`1");
        const bool is_sp = named(out_type, "Span`1");
        const bool is_ros = named(out_type, "ReadOnlySpan`1");
        if (!is_mem && !is_rom && !is_sp && !is_ros) return false;
        out_is_mem = is_mem || is_rom;
        out_ro = is_rom || is_ros;
        return s.end({1, 0x13, 0}) || s.end({1, 0x1e, 0}) || s.end({1, 3});
    }

    Edge resolve_member(const Method& caller, const Instruction& ins) {
        const auto& t = core.tables;
        const auto row = ins.operand & 0xffffffu;
        check((ins.operand >> 24) == 10 && row && row <= t.count(10), ins.il);
        const auto parent = t.get(10, row, 0);
        const auto name = t.string(t.get(10, row, 1));
        Shape sig(core, t.blob(t.get(10, row, 2)));
        check((parent & 7u) == 4, ins.il);
        const uint32_t spec_tok = 0x1b000000u | (parent >> 3);

        // ValueTuple<int,int> ctor & Item1/Item2 (used by Range.GetOffsetAndLength / AsMemory(..., Range))
        Shape raw_spec(core, t.blob(t.get(27, parent >> 3, 0)));
        uint32_t raw_type = 0;
        if (raw_spec.take({0x15, 0x11}) && raw_spec.type_def(raw_type) && named(raw_type, "ValueTuple`2")) {
            if (ins.op == 0x73 && name == ".ctor" && sig.end({0x20, 2, 1, 0x13, 0, 0x13, 1})) {
                const auto& ctor = find_method_on(raw_type & 0xffffffu, [](const Method& m, Shape s) {
                    return m.name == ".ctor" && m.flags == 0x1886u && s.end({0x20, 2, 1, 0x13, 0, 0x13, 1});
                });
                return nested(ctor, true);
            }
            if ((ins.op == 0x7b || ins.op == 0x7d) && name == "Item1" && sig.end({6, 0x13, 0}))
                return {Action::Item1};
            if ((ins.op == 0x7b || ins.op == 0x7d) && name == "Item2" && sig.end({6, 0x13, 1}))
                return {Action::Item2};
            check(false, ins.il);
        }

        // MemoryManager<T>::GetSpan virtual call inside Memory<T>::get_Span
        if (ins.op == 0x6f && caller.name == "get_Span" && name == "GetSpan") {
            Shape ms(core, t.blob(t.get(27, parent >> 3, 0)));
            uint32_t mgr_type = 0;
            check(ms.take({0x15, 0x12}) && ms.type_def(mgr_type) &&
                  named(mgr_type, "MemoryManager`1", "System.Buffers") && ms.end({1, 0x13, 0}), ins.il);
            const auto& slot = find_method_on(mgr_type & 0xffffffu, [](const Method& m, Shape s) {
                return m.name == "GetSpan" && m.flags == 0x05c6u && !m.il_size &&
                       s.take({0x20, 0}) && memory_ops_detail::sp_type(s, true, false, 0x13) && s.end();
            });
            return {Action::ManagerView, 0, &slot};
        }

        uint32_t owner_type = 0;
        bool ro = false;
        bool is_mem = false;
        check(parse_spec_owner(spec_tok, owner_type, ro, is_mem), ins.il);
        const uint32_t rid = owner_type & 0xffffffu;

        if (is_mem) {
            if (ins.op == 0x7b || ins.op == 0x7d) {
                if (name == "_object" && sig.end({6, 0x1c})) return {Action::MemoryObject};
                if (name == "_index" && sig.end({6, 8})) return {Action::MemoryIndex};
                if (name == "_length" && sig.end({6, 8})) return {Action::MemoryCount};
                check(false, ins.il);
            }
            if (ins.op == 0x73 && name == ".ctor") {
                if (sig.end({0x20, 3, 1, 0x1c, 8, 8})) return nested(find_memory(rid, Op::MemoryCtor, ro, 3, true), true);
                if (sig.end({0x20, 2, 1, 0x1d, 0x13, 0, 8})) return nested(find_memory(rid, Op::MemoryCtor, ro, 2, true), true);
                if (sig.end({0x20, 1, 1, 0x1d, 0x13, 0})) return nested(find_memory(rid, Op::MemoryCtor, ro, 1), true);
                if (sig.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8})) return nested(find_memory(rid, Op::MemoryCtor, ro, 3), true);
                check(false, ins.il);
            }
            if (ins.op == 0x28) {
                if (name == "get_Span") return nested(find_memory(rid, Op::MemorySpan, ro, 0));
                if (name == "op_Implicit" && !ro) return nested(find_memory(rid, Op::MemoryReadOnly, false, 1));
                if (name == "Equals") return nested(find_memory(rid, Op::MemoryEquals, ro, 1));
            }
            check(false, ins.il);
        }

        // Span<T> or ReadOnlySpan<T>
        if (ins.op == 0x7b || ins.op == 0x7d) {
            if (name == "_reference" && sig.end({6, 0x10, 0x13, 0})) return {Action::SpanReference};
            if (name == "_length" && sig.end({6, 8})) return {Action::SpanLength};
            check(false, ins.il);
        }
        if (ins.op == 0x73 && name == ".ctor") {
            if (sig.end({0x20, 2, 1, 0x10, 0x13, 0, 8})) return nested(find_span(rid, Op::ObjectSpanCtor, ro, 2, true), true);
            if (sig.end({0x20, 1, 1, 0x1d, 0x13, 0})) return nested(find_span(rid, Op::ObjectSpanCtor, ro, 1), true);
            if (sig.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8})) return nested(find_span(rid, Op::ObjectSpanCtor, ro, 3), true);
            check(false, ins.il);
        }
        if (ins.op == 0x28) {
            if (name == "get_Length" && !ro) return nested(find_span(rid, Op::ObjectSpanLength, false, 0));
            if (name == "CopyTo") return nested(find_span(rid, Op::ObjectSpanCopyTo, ro, 1));
            if (name == "TryCopyTo") return nested(find_span(rid, Op::ObjectSpanTryCopyTo, ro, 1));
            if (name == "ToArray") return nested(find_span(rid, Op::ObjectSpanToArray, ro, 0));
        }
        check(false, ins.il);
        return {};
    }

    Edge resolve_generic(const Method& caller, const Instruction& ins) {
        const auto& t = core.tables;
        const auto row = ins.operand & 0xffffffu;
        check(row && row <= t.count(43), ins.il);
        const auto mtok = t.get(43, row, 0);
        check(!(mtok & 1u) && mtok && (mtok >> 1) <= core.image.methods.size(), ins.il);
        const auto& m = core.image.methods.at((mtok >> 1) - 1);
        Shape args(core, t.blob(t.get(43, row, 1)));
        Shape sig(core, {m.signature_offset, m.signature_size});

        if (m.type == "System.HashCode" && m.name == "Combine" && m.flags == 0x0096u &&
            args.end({10, 3, 8, 8, 8}) && sig.end({0x10, 3, 3, 8, 0x1e, 0, 0x1e, 1, 0x1e, 2})) {
            return nested(m);
        }
        if (m.type == "System.MemoryExtensions" && m.name == "CopyTo" && m.flags == 0x0096u && m.impl_flags == 0x100u &&
            args.end({10, 1, 0x1e, 0}) && sig.take({0x10, 1, 2, 1, 0x1d, 0x1e, 0}) &&
            memory_ops_detail::sp_type(sig, true, false, 0x1e) && sig.end()) {
            return nested(m);
        }
        if (m.type == "System.Buffer" && m.name == "Memmove" && m.flags == 0x0093u && m.impl_flags == 0x100u &&
            sig.end({0x10, 1, 3, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19})) {
            return nested(m);
        }
        if (m.type == "System.Array" && m.name == "Empty" && m.flags == 0x0096u &&
            sig.end({0x10, 1, 0, 0x1d, 0x1e, 0})) {
            if (!graph.empty_) {
                graph.empty_ = std::make_shared<LinkedArrayEmpty>(core, m.token, core.owners.at(m.token),
                                                                  graph.request_.array_kind());
                graph.bytes_ += graph.empty_->bytes();
            }
            return {Action::ArrayEmpty, 0, &m};
        }
        if (m.type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
            m.name == "IsReferenceOrContainsReferences" && m.flags == 0x0096u && sig.end({0x10, 1, 0, 2})) {
            return {Action::ContainsReferences, 0, &m};
        }
        if (m.type == "System.Runtime.InteropServices.MemoryMarshal" && m.flags == 0x0096u) {
            if (m.name == "GetArrayDataReference" && sig.end({0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0}))
                return {Action::ArrayReference, 0, &m};
            if (m.name == "GetReference" && sig.take({0x10, 1, 1, 0x10, 0x1e, 0}) &&
                memory_ops_detail::sp_type(sig, true, false, 0x1e) && sig.end())
                return nested(m);
        }
        if (m.type == "System.Runtime.CompilerServices.Unsafe" && m.flags == 0x0096u && m.impl_flags == 0x100u) {
            if (m.name == "NullRef") return {Action::NullRef, 0, &m};
            if (m.name == "Add") return {Action::Add, 0, &m};
            if (m.name == "AddByteOffset") return {Action::AddByteOffset, 0, &m};
            if (m.name == "AreSame") return {Action::AreSame, 0, &m};
            if (m.name == "ByteOffset") return {Action::ByteOffset, 0, &m};
            if (m.name == "AsPointer" && caller.name == "get_ExposedClassObject" && args.end({10, 1, 0x18}))
                return {Action::ClassPointer, 0, &m};
            if (m.name == "As") {
                if (sig.end({0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0})) return {Action::As, 0, &m};
                check(sig.end({0x10, 1, 1, 0x1e, 0, 0x1c}), ins.il);
                if (args.end({10, 1, 0x0e})) return {Action::StringAs, 0, &m};
                if (args.end({10, 1, 0x1d, 0x13, 0})) return {Action::ArrayCast, 0, &m};
                uint32_t mgr = 0;
                check(args.take({10, 1, 0x15, 0x12}) && args.type_def(mgr) &&
                      named(mgr, "MemoryManager`1", "System.Buffers") && args.end({1, 0x13, 0}), ins.il);
                return {Action::ManagerCast, 0, &m};
            }
        }
        check(false, ins.il);
        return {};
    }

    Edge resolve_field(const Method& caller, const Instruction& ins) {
        const auto& t = core.tables;
        const auto row = ins.operand & 0xffffffu;
        check((ins.operand >> 24) == 4 && row && row <= t.count(4), ins.il);
        const auto owner = core.owners.at(ins.operand);
        const auto name = t.string(t.get(4, row, 1));
        Shape sig(core, t.blob(t.get(4, row, 2)));
        constexpr auto rcs = "System.Runtime.CompilerServices";
        if (named(owner, "String")) {
            if (name == "_stringLength" && sig.end({6, 8})) return {Action::StringLength};
            if (name == "_firstChar" && sig.end({6, 3})) return {Action::StringFirstChar};
        }
        if (named(owner, "Index") && name == "_value" && sig.end({6, 8})) return {Action::IndexValue};
        if (named(owner, "Range")) {
            if (name == "<Start>k__BackingField") return {Action::RangeStart};
            if (name == "<End>k__BackingField") return {Action::RangeEnd};
        }
        if (named(owner, "HashCode") && name == "s_seed" && sig.end({6, 9})) {
            check(!graph.seed_field_ || graph.seed_field_ == ins.operand, ins.il);
            graph.hash_owner_ = owner;
            graph.seed_field_ = ins.operand;
            if (ins.op == 0x7e) {
                if (!graph.hash_cctor_) {
                    const auto& cctor = find_method_on(owner & 0xffffffu, [](const Method& m, Shape s) {
                        return m.name == ".cctor" && m.flags == 0x1891u && s.end({0, 0, 1});
                    });
                    graph.hash_cctor_ = static_cast<uint32_t>(bind(cctor)) + 1u;
                }
                return {Action::HashSeedRead, graph.hash_cctor_ - 1u, graph.nodes_[graph.hash_cctor_ - 1u].body.method};
            }
            check(ins.op == 0x80 && caller.name == ".cctor", ins.il);
            return {Action::HashSeedWrite};
        }
        if (named(owner, "RuntimeTypeHandle") && name == "m_type") return {Action::TypeField};
        if (named(owner, "RuntimeType") && name == "m_handle") return {Action::NativeField};
        if (named(owner, "TypeHandle", rcs) && name == "m_asTAddr") return {Action::AddressField};
        if (named(owner, "MethodTable", rcs) && name == "Flags")
            return {caller.name == "get_HasComponentSize" ? Action::ComponentFlags : Action::TableFlags};
        if (named(owner, "MethodTable", rcs) && name == "AuxiliaryData") return {Action::AuxiliaryData};
        if (named(owner, "MethodTableAuxiliaryData", rcs) && name == "ExposedClassObjectRaw")
            return {Action::ExposedClass};
        check(false, ins.il);
        return {};
    }

    Edge resolve_method_def(const Method& caller, const Instruction& ins) {
        const auto row = ins.operand & 0xffffffu;
        check((ins.operand >> 24) == 6 && row && row <= core.image.methods.size(), ins.il);
        const auto& m = core.image.methods.at(row - 1);
        Shape sig(core, {m.signature_offset, m.signature_size});
        const auto svc = [&](Action act) -> Edge { return {act, 0, &m}; };

        // Constrained Object.GetHashCode inside HashCode.Combine<int, int, int>
        if (ins.constraint && ins.op == 0x6f && caller.type == "System.HashCode" &&
            m.type == "System.Object" && m.name == "GetHashCode") {
            return nested(find_int32_hash());
        }

        // HashCode & BitOperations & RuntimeHelpers.GetHashCode
        if (m.type == "System.HashCode") {
            if (m.name == "MixEmptyState" || m.name == "QueueRound" || m.name == "MixFinal" ||
                m.name == "GenerateGlobalSeed") return nested(m);
        }
        if (m.type == "System.Numerics.BitOperations" && m.name == "RotateLeft") return nested(m);
        if (m.type == "Interop" && m.name == "GetRandomBytes") return svc(Action::GetRandomBytes);
        if (m.type == "System.Runtime.CompilerServices.RuntimeHelpers") {
            if (m.name == "GetHashCode" && sig.end({0, 1, 8, 0x1c})) return nested(m);
            if (m.name == "TryGetHashCode" && sig.end({0, 1, 8, 0x1c})) return svc(Action::TryGetHashCode);
            if (m.name.find("GetHashCodeWorker") != std::string::npos) return svc(Action::Unreachable);
            if (m.name == "ObjectHasComponentSize") return nested(m);
            if (m.name == "GetMethodTable") return svc(Action::ComponentTable);
        }

        // String / Index / Range
        if (m.type == "System.String" && (m.name == "get_Length" || m.name == "GetRawStringData"))
            return nested(m);
        if (m.type == "System.Index" && (m.name == ".ctor" || m.name == "get_Start" ||
            m.name == "get_IsFromEnd" || m.name == "GetOffset" || m.name == "Equals"))
            return nested(m, ins.op == 0x73);
        if (m.type == "System.Range" && (m.name == "get_Start" || m.name == "get_End" ||
            m.name == "GetOffsetAndLength" || m.name == "ThrowArgumentOutOfRangeException"))
            return nested(m);

        // Buffer & SpanHelpers & Thread.FastPollGC
        if (m.type == "System.SpanHelpers" && m.name == "Memmove" && caller.type == "System.Buffer") {
            if (!graph.request_.is_object()) {
                if (!graph.move_) {
                    graph.move_ = std::make_unique<LinkedByteMove>(core, m);
                    graph.bytes_ += graph.move_->bytes();
                }
                return svc(Action::ScalarMove);
            }
            return svc(Action::Unreachable);
        }
        if (m.type == "System.Buffer") {
            if (m.name == "BulkMoveWithWriteBarrier" || m.name == "BulkMoveWithWriteBarrierBatch") {
                return graph.request_.is_object() ? nested(m) : svc(Action::Unreachable);
            }
            if (m.name == "BulkMoveWithWriteBarrierInternal") return svc(Action::ObjectBulkMove);
        }
        if (m.type == "System.Threading.Thread" && m.name == "FastPollGC") return svc(Action::FastPollGC);

        // Type / Object / RuntimeType / MethodTable / GC.KeepAlive
        if (m.type == "System.Type") {
            if (m.name == "GetTypeFromHandle" || m.name == "get_IsValueType" ||
                m.name == "op_Equality" || m.name == "op_Inequality") return nested(m);
            if (ins.op == 0x6f && m.name == "IsValueTypeImpl") return nested(find_value_override(m));
            if (m.name == "Equals" || m.name == "IsSubclassOf") return svc(Action::Unreachable);
        }
        if (m.type == "System.Object" && m.name == "GetType") return nested(m);
        if (m.type == "System.RuntimeType" && m.name == "GetNativeTypeHandle") return nested(m);
        if (m.type == "System.RuntimeTypeHandle") {
            if (m.name == "GetRuntimeType") return nested(m);
            if (m.name == "GetRuntimeTypeFromHandleSlow") return svc(Action::Unreachable);
        }
        if (m.type == "System.Runtime.CompilerServices.TypeHandle" &&
            (m.name == ".ctor" || m.name == "get_IsTypeDesc" || m.name == "AsMethodTable"))
            return nested(m, ins.op == 0x73);
        if (m.type == "System.Runtime.CompilerServices.MethodTable" &&
            (m.name == "get_IsValueType" || m.name == "get_HasComponentSize")) return nested(m);
        if (m.type == "System.Runtime.CompilerServices.MethodTableAuxiliaryData" &&
            m.name == "get_ExposedClassObject") return nested(m);
        if (m.type == "System.GC" && m.name == "KeepAlive") return nested(m);

        // ThrowHelper / SR / Exception ctors
        if (m.type == "System.ThrowHelper" &&
            (m.name == "ThrowArgumentOutOfRangeException" || m.name == "ThrowArrayTypeMismatchException" ||
             m.name == "ThrowArgumentException_DestinationTooShort" || m.name == "ThrowArgumentNullException" ||
             m.name == "ThrowIndexOutOfRangeException" || m.name == "GetArgumentName"))
            return nested(m);
        if (m.type == "System.SR" && m.name == "get_Argument_DestinationTooShort") return nested(m);
        if (m.type == "System.SR" && m.name == "GetResourceString" && caller.type == "System.SR")
            return svc(Action::Message);
        if (ins.op == 0x73 && m.name == ".ctor") {
            if (m.type == "System.ArgumentOutOfRangeException") {
                if (sig.end({0x20, 0, 1})) return svc(Action::RangeException);
                if (sig.end({0x20, 1, 1, 0x0e})) return svc(Action::NamedRangeException);
            }
            if (m.type == "System.ArgumentNullException" && sig.end({0x20, 1, 1, 0x0e}))
                return svc(Action::NullException);
            if (m.type == "System.ArgumentException" && sig.end({0x20, 2, 1, 0x0e, 0x0e}))
                return svc(Action::ShortException);
            if (m.type == "System.ArrayTypeMismatchException" && sig.end({0x20, 0, 1}))
                return svc(Action::MismatchException);
            if (m.type == "System.IndexOutOfRangeException" && sig.end({0x20, 0, 1}))
                return svc(Action::IndexOutOfRangeException);
        }
        check(false, ins.il);
        return {};
    }

    size_t bind(const Method& m) {
        for (size_t i = 0; i < graph.nodes_.size(); ++i)
            if (graph.nodes_[i].body.method == &m) return i;
        const size_t index = graph.nodes_.size();
        check(index < 48 && m.il_size && m.il_size <= 1024u && m.max_stack <= 8 && !m.has_sections);
        graph.nodes_.emplace_back();
        auto& node = graph.nodes_.back();
        auto& body = node.body;
        body.method = &m;
        body.owner = core.owners.at(m.token);
        body.origin = &core.image;
        graph.bytes_ += m.il_size;
        decode(core, body);
        node.edges.resize(body.code.size());
        const auto& t = core.tables;
        for (size_t i = 0; i < body.code.size(); ++i) {
            const auto& ins = body.code[i];
            auto& edge = node.edges[i];
            const bool allow_constrained = ins.constraint && ins.op == 0x6f && m.type == "System.HashCode";
            check((!ins.constraint || allow_constrained) && !ins.is_volatile && !ins.alignment &&
                  !ins.read_only && !ins.tail, ins.il);
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0f: case 0x10:
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b:
            case 0x0c: case 0x0d: case 0x11: case 0x12: case 0x13:
            case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
            case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
            case 0x25: case 0x26: case 0x2a: case 0x4a: case 0x50:
            case 0x58: case 0x59: case 0x5a: case 0x5f: case 0x60: case 0x61:
            case 0x62: case 0x64: case 0x66: case 0x69: case 0x6e:
            case 0x7a: case 0x8e: case 0xd3: case 0xe0:
            case 0xfe01: case 0xfe03: case 0xfe04: case 0xfe1c:
                break;
            case 0x2b: case 0x2c: case 0x2d: case 0x2f: case 0x33:
            case 0x35: case 0x36: case 0x37: case 0x38: case 0x39:
                check(ins.target < body.code.size(), ins.il);
                break;
            case 0x45:
                check(!ins.targets.empty(), ins.il);
                for (const auto tgt : ins.targets) check(tgt < body.code.size(), ins.il);
                break;
            case 0x72:
                metadata::UserStringHeap(core.pe).payload(ins.operand, m.il_offset + ins.il + 1, 1024);
                break;
            case 0x71: case 0x8c: case 0x8d: case 0xfe15:
                break;
            case 0x74:
                check(named(ins.operand, "String"), ins.il);
                edge.action = Action::StringCast;
                break;
            case 0x75: {
                if (named(ins.operand, "RuntimeType")) {
                    edge.action = Action::RuntimeTypeCast;
                    break;
                }
                uint32_t ot = 0;
                bool ro = false, is_mem = false;
                check(parse_spec_owner(ins.operand, ot, ro, is_mem) && is_mem, ins.il);
                edge.action = ro ? Action::IsInstReadOnlyMemory : Action::IsInstMemory;
                break;
            }
            case 0xa5: {
                uint32_t ot = 0;
                bool ro = false, is_mem = false;
                check(parse_spec_owner(ins.operand, ot, ro, is_mem) && is_mem, ins.il);
                edge.action = ro ? Action::UnboxReadOnlyMemory : Action::UnboxMemory;
                break;
            }
            case 0xd0: {
                if (named(ins.operand, "Char")) {
                    edge = {Action::TypeLiteral, graph.char_type_id_};
                    break;
                }
                if (named(ins.operand, "String")) {
                    edge = {Action::TypeLiteral, graph.string_type_id_};
                    break;
                }
                if (named(ins.operand, "ValueType")) {
                    edge = {Action::Unreachable};
                    break;
                }
                const auto rid = ins.operand & 0xffffffu;
                check((ins.operand >> 24) == 27 && rid && rid <= t.count(27), ins.il);
                Shape spec(core, t.blob(t.get(27, rid, 0)));
                if (spec.take({0x1d})) {
                    check(spec.end({0x13, 0}) || spec.end({0x1e, 0}), ins.il);
                    edge = {Action::TypeArrayLiteral, graph.array_type_id_};
                } else {
                    check(spec.end({0x13, 0}) || spec.end({0x1e, 0}), ins.il);
                    edge = {Action::TypeLiteral, graph.elem_type_id_};
                }
                break;
            }
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x80:
                edge = (ins.operand >> 24) == 4 ? resolve_field(m, ins) : resolve_member(m, ins);
                break;
            case 0x28: case 0x6f: case 0x73:
                if ((ins.operand >> 24) == 10) edge = resolve_member(m, ins);
                else if ((ins.operand >> 24) == 43) edge = resolve_generic(m, ins);
                else edge = resolve_method_def(m, ins);
                break;
            default:
                check(false, ins.il);
            }
        }
        return index;
    }
};

LinkedMemoryOps::LinkedMemoryOps(const Module& core, uint32_t owner, const MemoryOpsRequest& request)
    : request_(request) {
    // Locked .NET 10.0.14 x64 System.Private.CoreLib.dll digest gate.
    constexpr std::string_view digest = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
    constexpr char hex[] = "0123456789abcdef";
    size_t pos = 0;
    for (const auto b : core.image.sha256)
        Builder::check(digest[pos++] == hex[b >> 4] && digest[pos++] == hex[b & 15]);
    Builder::check(request.element == 3 || request.element == 5 ||
                   request.element == 8 || request.element == 0x1c);

    nodes_.reserve(48);
    Builder builder{*this, core};
    const auto elem_name = request.element == 3 ? "Char" : request.element == 5 ? "Byte" :
                           request.element == 8 ? "Int32" : "Object";
    elem_type_id_ = (builder.find_type(elem_name) & 0xffffffu) << 2;
    array_type_id_ = elem_type_id_ | 1u;
    char_type_id_ = (builder.find_type("Char") & 0xffffffu) << 2;
    string_type_id_ = (builder.find_type("String") & 0xffffffu) << 2;

    if (request.extension()) {
        builder.bind(builder.find_extension(owner, request.operation, request.arity));
    } else if (request.object_span()) {
        builder.bind(builder.find_span(owner, request.operation, request.readonly, request.arity));
    } else {
        builder.bind(builder.find_memory(owner, request.operation, request.readonly, request.arity));
    }
    if (request.uses_empty_array()) Builder::check(empty_ != nullptr);
    if (request.uses_copy() && !request.is_object()) Builder::check(move_ != nullptr);
}

}  // namespace novaclr::vm::typed

#include "vm/typed/linked_memory_ops_run.inc"
