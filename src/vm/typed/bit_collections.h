#ifndef NOVACLR_VM_TYPED_BIT_COLLECTIONS_H
#define NOVACLR_VM_TYPED_BIT_COLLECTIONS_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

enum class BitCollectionOp : uint32_t {
    Construct, Get, Set, Length, Resize, ReadOnly, Sync, SyncRoot, Copy, Clone, Cursor,
    And, Or, Xor, Not, All, Any, Fill, Left, Right, Mask, Section, Equal, EqualOp, UnequalOp,
    Hash, Text, Data, ReadSection, WriteSection, Offset, SectionMask, Wrap, Contains, Insert,
    Remove, Peek, Clear, Trim, Snapshot
};

inline Kind bit_collection_kind(const Module& module, uint32_t token) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 1 || !row || row > t.count(1)) return Kind::Void;
    constexpr auto bits = "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    constexpr auto old = "System.Collections.NonGeneric, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    constexpr auto specialized = "System.Collections.Specialized, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    constexpr auto ns = "System.Collections.Specialized";
    if (assembly_type_ref(module, row, "BitArray", "System.Collections", bits)) return Kind::PackedBits;
    if (assembly_type_ref(module, row, "Queue", "System.Collections", old)) return Kind::BoxQueue;
    if (assembly_type_ref(module, row, "Stack", "System.Collections", old)) return Kind::BoxStack;
    if (assembly_type_ref(module, row, "BitVector32", ns, specialized)) return Kind::BitVector;
    const auto scope = t.get(1, row, 0);
    if ((scope & 3u) == 3 && t.string(t.get(1, row, 1)) == "Section" && t.string(t.get(1, row, 2)).empty() &&
        assembly_type_ref(module, scope >> 2, "BitVector32", ns, specialized)) return Kind::BitSection;
    return Kind::Void;
}

inline bool bind_bit_collections(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || (request.parent & 7u) != 1) return false;
    const auto owner = bit_collection_kind(request.module, (request.parent >> 3) | 0x01000000u);
    if (owner == Kind::Void) return false;
    using Op = BitCollectionOp;
    // Groups P/Q/S are reference projections. V and T are value types.
    const auto group = owner == Kind::PackedBits ? 'P' : owner == Kind::BoxQueue ? 'Q' :
                       owner == Kind::BoxStack ? 'S' : owner == Kind::BitVector ? 'V' : 'T';
    struct Entry {
        std::string_view groups;
        std::string_view name;
        Op op;
        char returned;
        std::string_view args;
        bool instance = true;
    };
    constexpr Entry entries[] = {
        {"PQS", ".ctor", Op::Construct, 'v', "i"}, {"P", ".ctor", Op::Construct, 'v', "ib"},
        {"P", ".ctor", Op::Construct, 'v', "p"}, {"P", ".ctor", Op::Construct, 'v', "X"},
        {"P", ".ctor", Op::Construct, 'v', "I"}, {"P", ".ctor", Op::Construct, 'v', "B"},
        {"PQS", "get_Count", Op::Length, 'i', ""}, {"P", "get_Length", Op::Length, 'i', ""},
        {"P", "set_Length", Op::Resize, 'v', "i"}, {"P", "get_IsReadOnly", Op::ReadOnly, 'b', ""},
        {"PQS", "get_IsSynchronized", Op::Sync, 'b', ""}, {"PQS", "get_SyncRoot", Op::SyncRoot, 'o', ""},
        {"PQS", "CopyTo", Op::Copy, 'v', "Ai"}, {"PQS", "Clone", Op::Clone, 'o', ""},
        {"PQS", "GetEnumerator", Op::Cursor, 'e', ""},
        {"PV", "get_Item", Op::Get, 'b', "i"}, {"PV", "set_Item", Op::Set, 'v', "ib"},
        {"P", "Get", Op::Get, 'b', "i"}, {"P", "Set", Op::Set, 'v', "ib"},
        {"P", "SetAll", Op::Fill, 'v', "b"}, {"P", "HasAllSet", Op::All, 'b', ""},
        {"P", "HasAnySet", Op::Any, 'b', ""}, {"P", "And", Op::And, 'p', "p"},
        {"P", "Or", Op::Or, 'p', "p"}, {"P", "Xor", Op::Xor, 'p', "p"}, {"P", "Not", Op::Not, 'p', ""},
        {"P", "LeftShift", Op::Left, 'p', "i"}, {"P", "RightShift", Op::Right, 'p', "i"},
        {"V", ".ctor", Op::Construct, 'v', "i"}, {"V", ".ctor", Op::Construct, 'v', "d"},
        {"V", "CreateMask", Op::Mask, 'i', "", false}, {"V", "CreateMask", Op::Mask, 'i', "i", false},
        {"V", "CreateSection", Op::Section, 's', "h", false},
        {"V", "CreateSection", Op::Section, 's', "hs", false},
        {"V", "get_Data", Op::Data, 'i', ""}, {"V", "get_Item", Op::ReadSection, 'i', "s"},
        {"V", "set_Item", Op::WriteSection, 'v', "si"}, {"V", "Equals", Op::Equal, 'b', "d"},
        {"T", "Equals", Op::Equal, 'b', "s"}, {"VT", "Equals", Op::Equal, 'b', "o"},
        {"VT", "GetHashCode", Op::Hash, 'i', ""}, {"VT", "ToString", Op::Text, 't', ""},
        {"V", "ToString", Op::Text, 't', "d", false}, {"T", "ToString", Op::Text, 't', "s", false},
        {"T", "op_Equality", Op::EqualOp, 'b', "ss", false}, {"T", "op_Inequality", Op::UnequalOp, 'b', "ss", false},
        {"T", "get_Mask", Op::SectionMask, 'h', ""}, {"T", "get_Offset", Op::Offset, 'h', ""},
        {"QS", ".ctor", Op::Construct, 'v', ""}, {"Q", ".ctor", Op::Construct, 'v', "if"},
        {"QS", ".ctor", Op::Construct, 'v', "c"}, {"QS", "Synchronized", Op::Wrap, 'r', "r", false},
        {"QS", "Clear", Op::Clear, 'v', ""}, {"QS", "Contains", Op::Contains, 'b', "o"},
        {"Q", "Enqueue", Op::Insert, 'v', "o"}, {"S", "Push", Op::Insert, 'v', "o"},
        {"Q", "Dequeue", Op::Remove, 'o', ""}, {"S", "Pop", Op::Remove, 'o', ""},
        {"QS", "Peek", Op::Peek, 'o', ""}, {"Q", "TrimToSize", Op::Trim, 'v', ""},
        {"QS", "ToArray", Op::Snapshot, 'O', ""}
    };
    const auto type_part = [&](Shape& s, char tag, Type& type) {
        uint32_t token = 0;
        switch (tag) {
        case 'v': type = {}; return s.take({1});
        case 'i': type = {Kind::I32}; return s.take({8});
        case 'b': type = {Kind::I32}; return s.take({2});
        case 'h': type = {Kind::I32}; return s.take({6});
        case 'f': type = {Kind::F32}; return s.take({12});
        case 't': type = {Kind::String}; return s.take({14});
        case 'o': type = {Kind::Object}; return s.take({28});
        case 'O': type = {Kind::ObjectArray}; return s.take({29, 28});
        case 'I': type = {Kind::Array}; return s.take({29, 8});
        case 'X': type = {Kind::ByteArray}; return s.take({29, 5});
        case 'B': type = {Kind::BooleanArray}; return s.take({29, 2});
        case 'A': type = {Kind::SystemArray}; return s.take({18}) && s.runtime("Array");
        case 'c': type = {Kind::BoxSource}; return s.take({18}) && s.runtime("ICollection", "System.Collections");
        case 'e': type = {Kind::ArrayEnumerator}; return s.take({18}) && s.runtime("IEnumerator", "System.Collections");
        case 'r': case 'p': type = {owner}; return s.take({18}) && s.type_ref(token) &&
            bit_collection_kind(request.module, token) == owner;
        case 'd': case 's':
            type = {tag == 'd' ? Kind::BitVector : Kind::BitSection};
            return s.take({17}) && s.type_ref(token) && bit_collection_kind(request.module, token) == type.kind;
        default: return false;
        }
    };
    for (const auto& e : entries) {
        if (e.name != request.name || e.groups.find(group) == std::string_view::npos) continue;
        auto s = request.shape;
        Signature sig{{}, {}, e.instance};
        if (!s.take({static_cast<uint8_t>(e.instance ? 0x20 : 0), static_cast<uint8_t>(e.args.size())}) ||
            !type_part(s, e.returned, sig.result)) continue;
        for (const auto arg : e.args) {
            Type type;
            if (!type_part(s, arg, type)) break;
            sig.parameters.push_back(type);
        }
        if (sig.parameters.size() != e.args.size() || !s.end()) continue;
        result = {std::move(sig), {owner}, request.token, Builtin::BitCollections, static_cast<uint32_t>(e.op)};
        return true;
    }
    return false;
}

inline bool bind_constrained_bits(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto owner = bit_collection_kind(module, constraint);
    if (owner != Kind::BitVector && owner != Kind::BitSection) return false;
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    const auto name = t.string(t.get(10, row, 1));
    Shape s(module, t.blob(t.get(10, row, 2)));
    Signature sig{{Kind::I32}, {}, true};
    BitCollectionOp op;
    if (name == "ToString" && s.end({0x20, 0, 14})) {
        sig.result = {Kind::String};
        op = BitCollectionOp::Text;
    } else if (name == "GetHashCode" && s.end({0x20, 0, 8})) {
        op = BitCollectionOp::Hash;
    } else if (name == "Equals" && s.end({0x20, 1, 2, 28})) {
        sig.parameters.push_back({Kind::Object});
        op = BitCollectionOp::Equal;
    } else return false;
    result = {std::move(sig), {owner}, token, Builtin::BitCollections, static_cast<uint32_t>(op)};
    return true;
}

}  // namespace novaclr::vm::typed
#endif
