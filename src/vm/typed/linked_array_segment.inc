#include "vm/typed/linked_array_segment.h"

#include "metadata/user_string.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/linked_format.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/storage.h"

#include <array>
#include <cstring>
#include <limits>
#include <random>

namespace novaclr::vm::typed {
namespace array_segment_detail {

constexpr uint32_t mask = 0xffffffu;

inline void require(bool ok, size_t at = 0) {
    if (!ok) throw metadata::ParseError{5, at, "unsupported linked array segment body"};
}

inline bool named(const Module& core, uint32_t token, std::string_view name, std::string_view space = "System") {
    if ((token >> 24) != 2) return false;
    const auto row = token & mask;
    const auto& t = core.tables;
    return row && row <= t.count(2) && t.string(t.get(2, row, 1)) == name &&
           t.string(t.get(2, row, 2)) == space;
}

inline bool system_type(Shape& sig, bool core, std::string_view name, std::string_view space = "System") {
    if (!core) return sig.runtime(name, space);
    uint32_t token = 0;
    return sig.type_def(token) && named(sig.module(), token, name, space);
}

inline bool segment_shape(Shape& sig, bool core, uint32_t owner) {
    if (!sig.take({0x15, 0x11})) return false;
    if (core) {
        uint32_t token = 0;
        if (!sig.type_def(token) || token != owner) return false;
    } else {
        if (!sig.runtime("ArraySegment`1")) return false;
    }
    return sig.take({1, 0x13, 0});
}

inline bool resolve_element(const Module& source, uint32_t spec_token, const Function& scope,
                            LinkedArraySegment::Element& element) {
    const auto& t = source.tables;
    const auto row = spec_token & mask;
    if ((spec_token >> 24) != 27 || !row || row > t.count(27)) return false;
    Shape spec(source, t.blob(t.get(27, row, 0)));
    if (!spec.take({0x15, 0x11}) || !spec.runtime("ArraySegment`1") || !spec.take({1})) return false;
    if (spec.end({8})) {
        element = LinkedArraySegment::Element::Int32;
        return true;
    }
    if (spec.end({5})) {
        element = LinkedArraySegment::Element::Byte;
        return true;
    }
    if (spec.end({0x0e})) {
        element = LinkedArraySegment::Element::String;
        return true;
    }
    const bool type_var = spec.take({0x13});
    if (!type_var && !spec.take({0x1e})) return false;
    const auto& args = type_var ? scope.declaring_arguments : scope.method_arguments;
    for (size_t i = 0; i < args.size() && i < 128; ++i) {
        if (!spec.end({static_cast<uint8_t>(i)})) continue;
        if (args[i] == Type{Kind::I32}) {
            element = LinkedArraySegment::Element::Int32;
            return true;
        }
        if (args[i] == Type{Kind::I32, 5}) {
            element = LinkedArraySegment::Element::Byte;
            return true;
        }
        if (args[i] == Type{Kind::String}) {
            element = LinkedArraySegment::Element::String;
            return true;
        }
    }
    return false;
}

inline Type segment_type(LinkedArraySegment::Element element) {
    switch (element) {
    case LinkedArraySegment::Element::Int32: return {Kind::Segment};
    case LinkedArraySegment::Element::Byte: return {Kind::ByteSegment};
    case LinkedArraySegment::Element::String: return {Kind::StringSegment};
    }
    return {};
}

inline Type array_type(LinkedArraySegment::Element element) {
    switch (element) {
    case LinkedArraySegment::Element::Int32: return {Kind::Array};
    case LinkedArraySegment::Element::Byte: return {Kind::ByteArray};
    case LinkedArraySegment::Element::String: return {Kind::StringArray};
    }
    return {};
}

inline Type item_type(LinkedArraySegment::Element element) {
    return element == LinkedArraySegment::Element::String ? Type{Kind::String} : Type{Kind::I32};
}

inline LinkedArraySegment::Element element_of(Type owner) {
    if (owner == Type{Kind::Segment}) return LinkedArraySegment::Element::Int32;
    if (owner == Type{Kind::ByteSegment}) return LinkedArraySegment::Element::Byte;
    require(owner == Type{Kind::StringSegment});
    return LinkedArraySegment::Element::String;
}

inline metadata::ElementType metadata_element(LinkedArraySegment::Element element) {
    switch (element) {
    case LinkedArraySegment::Element::Int32: return metadata::ElementType::I4;
    case LinkedArraySegment::Element::Byte: return metadata::ElementType::U1;
    case LinkedArraySegment::Element::String: return metadata::ElementType::String;
    }
    return metadata::ElementType::Void;
}

inline LinkedArraySegment::Op match_operation(std::string_view name, Shape sig, bool core, uint32_t owner,
                                              bool object_slot) {
    using Op = LinkedArraySegment::Op;
    if (object_slot) {
        if (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})) return Op::EqualsObject;
        if (name == "GetHashCode" && sig.end({0x20, 0, 8})) return Op::GetHashCode;
        return Op::None;
    }
    if (name == ".ctor") {
        if (sig.end({0x20, 1, 1, 0x1d, 0x13, 0})) return Op::Ctor1;
        if (sig.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8})) return Op::Ctor3;
    } else if (name == "get_Empty") {
        if (sig.take({0, 0}) && segment_shape(sig, core, owner) && sig.end()) return Op::Empty;
    } else if (name == "get_Array") {
        if (sig.end({0x20, 0, 0x1d, 0x13, 0})) return Op::Array;
    } else if (name == "get_Offset") {
        if (sig.end({0x20, 0, 8})) return Op::Offset;
    } else if (name == "get_Count") {
        if (sig.end({0x20, 0, 8})) return Op::Count;
    } else if (name == "get_Item") {
        if (sig.end({0x20, 1, 0x13, 0, 8})) return Op::GetItem;
    } else if (name == "set_Item") {
        if (sig.end({0x20, 2, 1, 8, 0x13, 0})) return Op::SetItem;
    } else if (name == "Slice") {
        if (sig.take({0x20, 1}) && segment_shape(sig, core, owner) && sig.end({8})) return Op::Slice1;
        auto s2 = sig;
        if (s2.take({0x20, 2}) && segment_shape(s2, core, owner) && s2.end({8, 8})) return Op::Slice2;
    } else if (name == "CopyTo") {
        if (sig.end({0x20, 1, 1, 0x1d, 0x13, 0})) return Op::CopyArray;
        if (sig.end({0x20, 2, 1, 0x1d, 0x13, 0, 8})) return Op::CopyArrayAt;
        auto s3 = sig;
        if (s3.take({0x20, 1, 1}) && segment_shape(s3, core, owner) && s3.end()) return Op::CopySegment;
    } else if (name == "ToArray") {
        if (sig.end({0x20, 0, 0x1d, 0x13, 0})) return Op::ToArray;
    } else if (name == "Equals") {
        if (sig.end({0x20, 1, 2, 0x1c})) return Op::EqualsObject;
        auto s2 = sig;
        if (s2.take({0x20, 1, 2}) && segment_shape(s2, core, owner) && s2.end()) return Op::EqualsSegment;
    } else if (name == "op_Equality") {
        if (sig.take({0, 2, 2}) && segment_shape(sig, core, owner) && segment_shape(sig, core, owner) && sig.end())
            return Op::OpEquality;
    } else if (name == "op_Inequality") {
        if (sig.take({0, 2, 2}) && segment_shape(sig, core, owner) && segment_shape(sig, core, owner) && sig.end())
            return Op::OpInequality;
    } else if (name == "op_Implicit") {
        if (sig.take({0, 1}) && segment_shape(sig, core, owner) && sig.end({0x1d, 0x13, 0})) return Op::OpImplicit;
    } else if (name == "GetHashCode") {
        if (sig.end({0x20, 0, 8})) return Op::GetHashCode;
    }
    return Op::None;
}

inline Call make_binding(LinkedArraySegment::Element element, LinkedArraySegment::Op op, uint32_t token) {
    using Op = LinkedArraySegment::Op;
    const Type seg = segment_type(element);
    const Type arr = array_type(element);
    const Type item = item_type(element);
    const Type i32{Kind::I32};
    const Type obj{Kind::Object};
    const auto make = [&](bool instance, Type ret, std::initializer_list<Type> params) {
        return Call{{ret, params, instance}, seg, token, Builtin::LinkedArraySegment, static_cast<uint32_t>(op)};
    };
    switch (op) {
    case Op::Ctor1: return make(true, {}, {arr});
    case Op::Ctor3: return make(true, {}, {arr, i32, i32});
    case Op::Empty: return make(false, seg, {});
    case Op::Array: return make(true, arr, {});
    case Op::Offset: return make(true, i32, {});
    case Op::Count: return make(true, i32, {});
    case Op::GetItem: return make(true, item, {i32});
    case Op::SetItem: return make(true, {}, {i32, item});
    case Op::Slice1: return make(true, seg, {i32});
    case Op::Slice2: return make(true, seg, {i32, i32});
    case Op::CopyArray: return make(true, {}, {arr});
    case Op::CopyArrayAt: return make(true, {}, {arr, i32});
    case Op::CopySegment: return make(true, {}, {seg});
    case Op::ToArray: return make(true, arr, {});
    case Op::EqualsSegment: return make(true, i32, {seg});
    case Op::EqualsObject: return make(true, i32, {obj});
    case Op::OpEquality: return make(false, i32, {seg, seg});
    case Op::OpInequality: return make(false, i32, {seg, seg});
    case Op::OpImplicit: return make(false, seg, {arr});
    case Op::GetHashCode: return make(true, i32, {});
    case Op::None: break;
    }
    return {};
}

inline const Method& method_def(const Module& core, uint32_t token, bool allow_no_il = false) {
    const auto row = token & mask;
    require((token >> 24) == 6 && row && row <= core.image.methods.size());
    const auto& m = core.image.methods[row - 1];
    require(m.token == token && (allow_no_il || (m.rva && m.il_size)));
    return m;
}

inline uint32_t find_override_slot(const Module& core, uint32_t owner, std::string_view name,
                                   const std::vector<uint8_t>& sig) {
    const auto& t = core.tables;
    const auto rid = owner & mask;
    require((owner >> 24) == 2 && rid && rid <= t.count(2));
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    uint32_t selected = 0;
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        if (t.string(t.get(6, i, 3)) != name) continue;
        const auto blob = t.blob(t.get(6, i, 4));
        if (blob.size != sig.size() ||
            !std::equal(sig.begin(), sig.end(), core.image.bytes.data() + blob.offset))
            continue;
        const auto& m = method_def(core, 0x06000000u | i);
        require(!selected && m.flags == 0xc6 && !m.impl_flags && core.owners.at(m.token) == owner);
        selected = m.token;
    }
    require(selected != 0);
    return selected;
}

inline uint32_t system_type_def(const Module& core, std::string_view name, std::string_view space = "System") {
    uint32_t found = 0;
    for (const auto& entry : core.classes) {
        if (entry.second.enclosing || entry.second.generic || !named(core, entry.first, name, space)) continue;
        require(!found);
        found = entry.first;
    }
    require(found != 0);
    return found;
}

inline uint16_t expected_segment_flags(LinkedArraySegment::Op op) {
    using Op = LinkedArraySegment::Op;
    switch (op) {
    case Op::Ctor1: case Op::Ctor3: return 0x1886;
    case Op::Empty: case Op::OpEquality: case Op::OpInequality: case Op::OpImplicit: return 0x896;
    case Op::Array: case Op::Offset: case Op::GetItem: case Op::SetItem: return 0x886;
    case Op::Count: return 0x9e6;
    case Op::CopyArrayAt: return 0x1e6;
    case Op::EqualsObject: case Op::GetHashCode: return 0xc6;
    case Op::Slice1: case Op::Slice2: case Op::CopyArray: case Op::CopySegment:
    case Op::ToArray: case Op::EqualsSegment: return 0x86;
    case Op::None: break;
    }
    return 0;
}

}  // namespace array_segment_detail

Call LinkedArraySegment::candidate(const Module& source, uint32_t token, const Function& scope, uint32_t constraint) {
    using namespace array_segment_detail;
    const auto& t = source.tables;
    const auto row = token & mask;
    if ((token >> 24) != 10 || !row || row > t.count(10) || scope.origin) return {};
    const auto parent = t.get(10, row, 0);
    uint32_t spec = 0;
    if (constraint) {
        if ((constraint >> 24) != 27 || (parent & 7u) != 1 || !runtime_type(source, parent >> 3, "Object"))
            return {};
        spec = constraint;
    } else {
        if ((parent & 7u) != 4) return {};
        spec = 0x1b000000u | (parent >> 3);
    }
    Element element = Element::Int32;
    if (!resolve_element(source, spec, scope, element)) return {};
    const auto name = t.string(t.get(10, row, 1));
    const Shape sig(source, t.blob(t.get(10, row, 2)));
    const auto op = match_operation(name, sig, false, 0, constraint != 0);
    if (op == Op::None) return {};
    return make_binding(element, op, token);
}

bool LinkedArraySegment::matches(const Call& other) const {
    return other.method == binding_.method && other.builtin == Builtin::LinkedArraySegment &&
           other.owner == binding_.owner && other.id == binding_.id && !other.specialization &&
           other.signature.instance == binding_.signature.instance &&
           other.signature.result == binding_.signature.result &&
           other.signature.parameters == binding_.signature.parameters;
}

struct LinkedArraySegment::Binder {
    LinkedArraySegment& graph;
    const Module& core;
    uint32_t owner = 0;

    static void check(bool ok, size_t at = 0) { array_segment_detail::require(ok, at); }

    void check_layout() const {
        using namespace array_segment_detail;
        const auto& t = core.tables;
        const auto row = owner & mask;
        check((owner >> 24) == 2 && row && row <= t.count(2) && t.get(2, row, 0) == 0x102109u &&
              t.string(t.get(2, row, 1)) == "ArraySegment`1" && t.string(t.get(2, row, 2)) == "System");
        const auto base = t.get(2, row, 3);
        check(!(base & 3u) && (base >> 2) && (base >> 2) <= t.count(2) &&
              t.string(t.get(2, base >> 2, 1)) == "ValueType" && t.string(t.get(2, base >> 2, 2)) == "System");
        const auto first = t.get(2, row, 4);
        const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
        bool has_empty = false, has_array = false, has_offset = false, has_count = false;
        for (auto f = first; f < end; ++f) {
            const auto flags = t.get(4, f, 0);
            const auto fname = t.string(t.get(4, f, 1));
            Shape fsig(core, t.blob(t.get(4, f, 2)));
            if (fname == "<Empty>k__BackingField") {
                check(!has_empty && flags == 0x31 && fsig.take({6}) && segment_shape(fsig, true, owner) && fsig.end());
                has_empty = true;
            } else if (fname == "_array") {
                check(!has_array && flags == 0x21 && fsig.end({6, 0x1d, 0x13, 0}));
                has_array = true;
            } else if (fname == "_offset") {
                check(!has_offset && flags == 0x21 && fsig.end({6, 8}));
                has_offset = true;
            } else if (fname == "_count") {
                check(!has_count && flags == 0x21 && fsig.end({6, 8}));
                has_count = true;
            } else {
                check(false);
            }
        }
        check(has_empty && has_array && has_offset && has_count);
    }

    bool self_spec(uint32_t token) const {
        const auto& t = core.tables;
        const auto row = token & array_segment_detail::mask;
        if ((token >> 24) != 27 || !row || row > t.count(27)) return false;
        Shape s(core, t.blob(t.get(27, row, 0)));
        return array_segment_detail::segment_shape(s, true, owner) && s.end();
    }

    bool element_spec(uint32_t token) const {
        const auto& t = core.tables;
        const auto row = token & array_segment_detail::mask;
        if ((token >> 24) != 27 || !row || row > t.count(27)) return false;
        return Shape(core, t.blob(t.get(27, row, 0))).end({0x13, 0});
    }

    bool mvar_spec(uint32_t token, uint8_t max_index) const {
        const auto& t = core.tables;
        const auto row = token & array_segment_detail::mask;
        if ((token >> 24) != 27 || !row || row > t.count(27)) return false;
        Shape s(core, t.blob(t.get(27, row, 0)));
        if (!s.take({0x1e})) return false;
        for (uint8_t k = 0; k < max_index; ++k) {
            if (s.end({k})) return true;
        }
        return false;
    }

    const Method& find_segment_method(std::string_view name, metadata::FileRange expected) const {
        const auto& t = core.tables;
        const auto rid = owner & array_segment_detail::mask;
        const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        const Method* found = nullptr;
        for (auto r = t.get(2, rid, 5); r < end; ++r) {
            const auto& m = core.image.methods.at(r - 1);
            if (m.name != name) continue;
            const auto blob = t.blob(t.get(6, r, 4));
            if (blob.size != expected.size ||
                !std::equal(core.image.bytes.data() + blob.offset,
                            core.image.bytes.data() + blob.offset + blob.size,
                            core.image.bytes.data() + expected.offset))
                continue;
            check(!found);
            found = &m;
        }
        check(found != nullptr);
        return *found;
    }

    const Method& find_type_method(uint32_t type_token, std::string_view name,
                                   std::initializer_list<uint8_t> sig_bytes) const {
        const auto& t = core.tables;
        const auto rid = type_token & array_segment_detail::mask;
        const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        const Method* found = nullptr;
        for (auto r = t.get(2, rid, 5); r < end; ++r) {
            const auto& m = core.image.methods.at(r - 1);
            if (m.name != name) continue;
            if (!Shape(core, {m.signature_offset, m.signature_size}).end(sig_bytes)) continue;
            check(!found);
            found = &m;
        }
        check(found != nullptr);
        return *found;
    }

    void check_entropy_import(const Method& method, size_t il) const {
        const auto& t = core.tables;
        check(!method.rva && !method.il_size && method.flags == 0x2093 && method.impl_flags == 0x80, il);
        bool found = false;
        for (uint32_t row = 1; row <= t.count(28); ++row) {
            if (t.get(28, row, 1) != (((method.token & array_segment_detail::mask) << 1) | 1u)) continue;
            const auto mod = t.get(28, row, 3);
            check(!found && mod && mod <= t.count(26) && t.get(28, row, 0) == 0x101 &&
                  t.string(t.get(28, row, 2)) == "BCryptGenRandom" &&
                  t.string(t.get(26, mod, 0)) == "BCrypt.dll", il);
            found = true;
        }
        check(found, il);
    }

    Edge bind_field(const Method& caller, const Instruction& ins) {
        using namespace array_segment_detail;
        const auto& t = core.tables;
        if ((ins.operand >> 24) == 10) {
            const auto row = ins.operand & mask;
            check(row && row <= t.count(10) && caller.type == "System.ArraySegment`1", ins.il);
            const auto parent = t.get(10, row, 0);
            check((parent & 7u) == 4 && self_spec(0x1b000000u | (parent >> 3)), ins.il);
            const auto name = t.string(t.get(10, row, 1));
            Shape sig(core, t.blob(t.get(10, row, 2)));
            if (name == "<Empty>k__BackingField") {
                check((ins.op == 0x7e || ins.op == 0x80) && sig.take({6}) && segment_shape(sig, true, owner) && sig.end(), ins.il);
                if (ins.op == 0x7e && graph.segment_cctor_ == SIZE_MAX) {
                    const auto& cctor = find_type_method(owner, ".cctor", {0, 0, 1});
                    check(cctor.flags == 0x1891 && !cctor.impl_flags, ins.il);
                    graph.segment_cctor_ = bind_node(cctor);
                }
                return {Action::EmptyField, graph.segment_cctor_,
                        graph.segment_cctor_ == SIZE_MAX ? nullptr : graph.nodes_[graph.segment_cctor_].body.method};
            }
            check(ins.op == 0x7b || (ins.op == 0x7d && caller.name == ".ctor"), ins.il);
            if (name == "_array") {
                check(sig.end({6, 0x1d, 0x13, 0}), ins.il);
                return {Action::ArrayField};
            }
            if (name == "_offset") {
                check(sig.end({6, 8}), ins.il);
                return {Action::OffsetField};
            }
            check(name == "_count" && sig.end({6, 8}), ins.il);
            return {Action::CountField};
        }
        check((ins.operand >> 24) == 4, ins.il);
        const auto row = ins.operand & mask;
        check(row && row <= t.count(4), ins.il);
        const auto fowner = core.owners.at(ins.operand);
        const auto flags = t.get(4, row, 0);
        const auto name = t.string(t.get(4, row, 1));
        Shape sig(core, t.blob(t.get(4, row, 2)));
        if (named(core, fowner, "HashCode") && name == "s_seed") {
            check((ins.op == 0x7e || ins.op == 0x80) && flags == 0x31 && sig.end({6, 9}), ins.il);
            if (ins.op == 0x7e && graph.hash_cctor_ == SIZE_MAX) {
                const auto& cctor = find_type_method(fowner, ".cctor", {0, 0, 1});
                check(cctor.flags == 0x1891 && !cctor.impl_flags, ins.il);
                graph.hash_cctor_ = bind_node(cctor);
            }
            return {Action::HashSeedField, graph.hash_cctor_,
                    graph.hash_cctor_ == SIZE_MAX ? nullptr : graph.nodes_[graph.hash_cctor_].body.method};
        }
        if (named(core, fowner, "IntPtr") && name == "Zero") {
            check(ins.op == 0x7e && (flags & 0x30u) == 0x30u && sig.end({6, 0x18}), ins.il);
            return {Action::IntPtrZeroField};
        }
        constexpr auto cs = "System.Runtime.CompilerServices";
        if (named(core, fowner, "MethodTable", cs)) {
            check(ins.op == 0x7b, ins.il);
            if (name == "Flags" && flags == 1 && sig.end({6, 9})) return {Action::MtFlagsField};
            if (name == "ComponentSize" && flags == 6 && sig.end({6, 7})) return {Action::MtComponentSizeField};
            if (name == "BaseSize" && flags == 6 && sig.end({6, 9})) return {Action::MtBaseSizeField};
        }
        if (named(core, fowner, "RawArrayData", cs)) {
            if (name == "Length" && ins.op == 0x7b && flags == 6 && sig.end({6, 9})) return {Action::RawArrayLengthField};
            if (name == "Data" && ins.op == 0x7c && flags == 6 && sig.end({6, 5})) return {Action::RawArrayDataField};
        }
        check(false, ins.il);
        return {};
    }

    Edge bind_call_edge(const Method& caller, const Instruction& ins) {
        using namespace array_segment_detail;
        const auto& t = core.tables;
        const bool construct = ins.op == 0x73;

        // 1. MemberRef calls (internal ArraySegment<T> calls or constrained IComparable/INumberBase)
        if ((ins.operand >> 24) == 10) {
            const auto row = ins.operand & mask;
            check(row && row <= t.count(10), ins.il);
            const auto parent = t.get(10, row, 0);
            const auto name = t.string(t.get(10, row, 1));
            const auto blob = t.blob(t.get(10, row, 2));
            Shape sig(core, blob);
            if (ins.constraint) {
                check(caller.type == "System.ArgumentOutOfRangeException" && mvar_spec(ins.constraint, 1) &&
                      (parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27), ins.il);
                Shape iface(core, t.blob(t.get(27, parent >> 3, 0)));
                const auto i32_type = system_type_def(core, "Int32");
                if (name == "IsNegative" && ins.op == 0x28 &&
                    iface.take({0x15, 0x12}) && system_type(iface, true, "INumberBase`1", "System.Numerics") &&
                    iface.end({1, 0x1e, 0}) && sig.end({0, 1, 2, 0x13, 0})) {
                    const auto& target = find_type_method(i32_type, "IsNegative", {0, 1, 2, 8});
                    check(target.flags == 0x96 && !target.impl_flags, ins.il);
                    return {Action::Call, bind_node(target), &target};
                }
                if (name == "CompareTo" && ins.op == 0x6f &&
                    iface.take({0x15, 0x12}) && system_type(iface, true, "IComparable`1") &&
                    iface.end({1, 0x1e, 0}) && sig.end({0x20, 1, 8, 0x13, 0})) {
                    const auto& target = find_type_method(i32_type, "CompareTo", {0x20, 1, 8, 8});
                    check(target.flags == 0x1e6 && !target.impl_flags, ins.il);
                    return {Action::Call, bind_node(target), &target};
                }
                check(false, ins.il);
            }
            check(caller.type == "System.ArraySegment`1" && (parent & 7u) == 4 &&
                  self_spec(0x1b000000u | (parent >> 3)), ins.il);
            const auto& callee = find_segment_method(name, blob);
            if (name == "ThrowInvalidOperationIfDefault") {
                check(!construct && callee.flags == 0x81 && !callee.impl_flags && sig.end({0x20, 0, 1}), ins.il);
            } else {
                const auto op = match_operation(name, sig, true, owner, false);
                check(op != Op::None && callee.flags == expected_segment_flags(op) && !callee.impl_flags, ins.il);
                check(construct == (op == Op::Ctor1 || op == Op::Ctor3), ins.il);
            }
            return {construct ? Action::Construct : Action::Call, bind_node(callee), &callee};
        }

        // 2. MethodSpec calls (HashCode.Combine, Unsafe.*, ThrowIfNegative/Less, ThrowNegative/Less)
        if ((ins.operand >> 24) == 43) {
            check(ins.op == 0x28 && !ins.constraint, ins.il);
            const auto row = ins.operand & mask;
            check(row && row <= t.count(43), ins.il);
            const auto raw = t.get(43, row, 0);
            check(!(raw & 1u) && (raw >> 1) && (raw >> 1) <= core.image.methods.size(), ins.il);
            const auto& m = core.image.methods.at((raw >> 1) - 1);
            Shape inst(core, t.blob(t.get(43, row, 1)));
            Shape sig(core, {m.signature_offset, m.signature_size});
            if (m.type == "System.HashCode" && m.name == "Combine") {
                check(m.flags == 0x96 && !m.impl_flags &&
                      sig.end({0x10, 3, 3, 8, 0x1e, 0, 0x1e, 1, 0x1e, 2}) &&
                      inst.end({0x0a, 3, 8, 8, 8}), ins.il);
                return {Action::Call, bind_node(m), &m};
            }
            if (m.type == "System.Runtime.CompilerServices.Unsafe" && m.flags == 0x96 && m.impl_flags == 0x100) {
                if (m.name == "As" && sig.end({0x10, 1, 1, 0x1e, 0, 0x1c}) &&
                    inst.take({0x0a, 1, 0x12}) && system_type(inst, true, "RawArrayData", "System.Runtime.CompilerServices") &&
                    inst.end())
                    return {Action::UnsafeAsRawArray, 0, &m};
                if (m.name == "AddByteOffset" && sig.end({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}) &&
                    inst.end({0x0a, 1, 5}))
                    return {Action::UnsafeAddByteOffset, 0, &m};
                if (m.name == "AreSame" && sig.end({0x10, 1, 2, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0}) &&
                    inst.end({0x0a, 1, 5}))
                    return {Action::UnsafeAreSame, 0, &m};
                if (m.name == "ByteOffset" && sig.end({0x10, 1, 2, 0x18, 0x10, 0x1e, 0, 0x10, 0x1e, 0}) &&
                    inst.end({0x0a, 1, 5}))
                    return {Action::UnsafeByteOffset, 0, &m};
                if (m.name == "Add" && caller.type == "System.Array" && caller.name == "GetLowerBound" &&
                    sig.end({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8}) && inst.end({0x0a, 1, 8}))
                    return {Action::Unreachable, 0, &m};
            }
            if (m.type == "System.ArgumentOutOfRangeException") {
                if (m.name == "ThrowIfNegative" && m.flags == 0x96 && !m.impl_flags &&
                    sig.end({0x10, 1, 2, 1, 0x1e, 0, 0x0e}) && inst.end({0x0a, 1, 8}))
                    return {Action::Call, bind_node(m), &m};
                if (m.name == "ThrowIfLessThan" && m.flags == 0x96 && !m.impl_flags &&
                    sig.end({0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 0x0e}) && inst.end({0x0a, 1, 8}))
                    return {Action::Call, bind_node(m), &m};
                if (m.name == "ThrowNegative" && m.flags == 0x91 && !m.impl_flags &&
                    sig.end({0x10, 1, 2, 1, 0x1e, 0, 0x0e}) && inst.end({0x0a, 1, 0x1e, 0}))
                    return {Action::Call, bind_node(m), &m};
                if (m.name == "ThrowLess" && m.flags == 0x91 && !m.impl_flags &&
                    sig.end({0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 0x0e}) && inst.end({0x0a, 1, 0x1e, 0}))
                    return {Action::Call, bind_node(m), &m};
            }
            check(false, ins.il);
        }

        // 3. Direct MethodDef calls
        const auto& m = method_def(core, ins.operand, true);
        Shape sig(core, {m.signature_offset, m.signature_size});

        if (ins.constraint) {
            check(caller.type == "System.HashCode" && caller.name == "Combine" &&
                  ins.op == 0x6f && mvar_spec(ins.constraint, 3) &&
                  m.type == "System.Object" && m.name == "GetHashCode" && m.flags == 0x1c6 &&
                  sig.end({0x20, 0, 8}), ins.il);
            const auto i32_type = system_type_def(core, "Int32");
            const auto& target = find_type_method(i32_type, "GetHashCode", {0x20, 0, 8});
            check(target.flags == 0xc6 && !target.impl_flags, ins.il);
            return {Action::Call, bind_node(target), &target};
        }

        if (construct) {
            check(m.name == ".ctor" && m.flags == 0x1886 && !m.impl_flags, ins.il);
            if (m.type == "System.ArgumentNullException" && sig.end({0x20, 1, 1, 0x0e}))
                return {Action::ArgNullCtor, 0, &m};
            if (m.type == "System.ArgumentOutOfRangeException" && sig.end({0x20, 2, 1, 0x0e, 0x0e}))
                return {Action::ArgRangeCtor2, 0, &m};
            if (m.type == "System.ArgumentOutOfRangeException" && sig.end({0x20, 3, 1, 0x0e, 0x1c, 0x0e}))
                return {Action::ArgRangeCtor3, 0, &m};
            if (m.type == "System.ArgumentException" && sig.end({0x20, 1, 1, 0x0e}))
                return {Action::ArgCtor1, 0, &m};
            if (m.type == "System.ArgumentException" && sig.end({0x20, 2, 1, 0x0e, 0x0e}))
                return {Action::ArgCtor2, 0, &m};
            if (m.type == "System.InvalidOperationException" && sig.end({0x20, 1, 1, 0x0e}))
                return {Action::InvalidOpCtor1, 0, &m};
            if (m.type == "System.InvalidOperationException" && sig.end({0x20, 0, 1}))
                return {Action::InvalidOpCtor0, 0, &m};
            if (m.type == "System.OutOfMemoryException" && sig.end({0x20, 0, 1}))
                return {Action::OutOfMemoryCtor0, 0, &m};
            if ((m.type == "System.RankException" || m.type == "System.ArrayTypeMismatchException" ||
                 m.type == "System.IndexOutOfRangeException") && sig.end({0x20, 1, 1, 0x0e}))
                return {Action::Unreachable, 0, &m};
            check(false, ins.il);
        }

        // System.ThrowHelper
        if (m.type == "System.ThrowHelper") {
            check(ins.op == 0x28 && !m.impl_flags, ins.il);
            if (m.name == "ThrowArgumentNullException" && m.flags == 0x93 &&
                sig.take({0, 1, 1, 0x11}) && system_type(sig, true, "ExceptionArgument") && sig.end())
                return {Action::Call, bind_node(m), &m};
            if (m.name == "ThrowArraySegmentCtorValidationFailedExceptions" && m.flags == 0x93 &&
                sig.take({0, 3, 1, 0x12}) && system_type(sig, true, "Array") && sig.end({8, 8}))
                return {Action::Call, bind_node(m), &m};
            if (m.name == "GetArraySegmentCtorValidationFailedException" && m.flags == 0x91 &&
                sig.take({0, 3, 0x12}) && system_type(sig, true, "Exception") &&
                sig.take({0x12}) && system_type(sig, true, "Array") && sig.end({8, 8}))
                return {Action::Call, bind_node(m), &m};
            if ((m.name == "ThrowArgumentOutOfRange_IndexMustBeLessException" ||
                 m.name == "ThrowArgumentOutOfRange_IndexMustBeLessOrEqualException" ||
                 m.name == "ThrowArgumentException_DestinationTooShort") &&
                m.flags == 0x93 && sig.end({0, 0, 1}))
                return {Action::Call, bind_node(m), &m};
            if (m.name == "GetArgumentOutOfRangeException" && m.flags == 0x91 &&
                sig.take({0, 2, 0x12}) && system_type(sig, true, "ArgumentOutOfRangeException") &&
                sig.take({0x11}) && system_type(sig, true, "ExceptionArgument") &&
                sig.take({0x11}) && system_type(sig, true, "ExceptionResource") && sig.end())
                return {Action::Call, bind_node(m), &m};
            if (m.name == "ThrowInvalidOperationException" && m.flags == 0x93 &&
                sig.take({0, 1, 1, 0x11}) && system_type(sig, true, "ExceptionResource") && sig.end())
                return {Action::Call, bind_node(m), &m};
            if (m.name == "GetInvalidOperationException" && m.flags == 0x91 &&
                sig.take({0, 1, 0x12}) && system_type(sig, true, "InvalidOperationException") &&
                sig.take({0x11}) && system_type(sig, true, "ExceptionResource") && sig.end())
                return {Action::Call, bind_node(m), &m};
            if (m.name == "GetArgumentName" && m.flags == 0x91 &&
                sig.take({0, 1, 0x0e, 0x11}) && system_type(sig, true, "ExceptionArgument") && sig.end())
                return {Action::Call, bind_node(m), &m};
            if (m.name == "GetResourceString" && m.flags == 0x91 &&
                sig.take({0, 1, 0x0e, 0x11}) && system_type(sig, true, "ExceptionResource") && sig.end())
                return {Action::Call, bind_node(m), &m};
            check(false, ins.il);
        }

        // System.SR
        if (m.type == "System.SR") {
            check(ins.op == 0x28 && !m.impl_flags, ins.il);
            if (m.name == "GetResourceString" && m.flags == 0x93 && sig.end({0, 1, 0x0e, 0x0e}))
                return {Action::ResourceLookup, 0, &m};
            if (m.name == "Format" && m.flags == 0x93 &&
                (sig.end({0, 3, 0x0e, 0x0e, 0x1c, 0x1c}) || sig.end({0, 4, 0x0e, 0x0e, 0x1c, 0x1c, 0x1c})) &&
                linked_guard_format(core, caller.token, m.token))
                return {Action::ResourceFormat, 0, &m};
            if (m.name.rfind("get_", 0) == 0 && m.flags == 0x893 && sig.end({0, 0, 0x0e}))
                return {Action::Call, bind_node(m), &m};
            check(false, ins.il);
        }

        // System.Object & System.Runtime.CompilerServices.RuntimeHelpers (hash)
        if (m.type == "System.Object" && m.name == "GetHashCode" && ins.op == 0x6f &&
            m.flags == 0x1c6 && !m.impl_flags && sig.end({0x20, 0, 8}))
            return {Action::Call, bind_node(m), &m};
        if (m.type == "System.Runtime.CompilerServices.RuntimeHelpers" && m.name == "GetHashCode" &&
            ins.op == 0x28 && m.flags == 0x96 && !m.impl_flags && sig.end({0, 1, 8, 0x1c}))
            return {Action::RuntimeHashCode, 0, &m};

        // System.HashCode & System.Numerics.BitOperations & Interop entropy
        if (m.type == "System.HashCode") {
            check(ins.op == 0x28, ins.il);
            if ((m.name == "MixEmptyState" && m.flags == 0x91 && !m.impl_flags && sig.end({0, 0, 9})) ||
                (m.name == "QueueRound" && m.flags == 0x91 && m.impl_flags == 0x100 && sig.end({0, 2, 9, 9, 9})) ||
                (m.name == "MixFinal" && m.flags == 0x91 && m.impl_flags == 0x100 && sig.end({0, 1, 9, 9})) ||
                (m.name == "GenerateGlobalSeed" && m.flags == 0x91 && !m.impl_flags && sig.end({0, 0, 9})))
                return {Action::Call, bind_node(m), &m};
            check(false, ins.il);
        }
        if (m.type == "System.Numerics.BitOperations" && m.name == "RotateLeft" && ins.op == 0x28 &&
            m.flags == 0x96 && m.impl_flags == 0x100 && sig.end({0, 2, 9, 9, 8}))
            return {Action::Call, bind_node(m), &m};
        if (m.type == "Interop" && m.name == "GetRandomBytes" && ins.op == 0x28 &&
            m.flags == 0x93 && !m.impl_flags && sig.end({0, 2, 1, 0x0f, 5, 8}))
            return {Action::Call, bind_node(m), &m};
        if (m.name == "BCryptGenRandom" && ins.op == 0x28 && caller.type == "Interop") {
            const auto owner_tok = core.owners.at(m.token);
            const auto enclosing = core.classes.at(owner_tok).enclosing;
            check(enclosing && named(core, enclosing, "Interop", "") &&
                  t.string(t.get(2, owner_tok & mask, 1)) == "BCrypt" &&
                  t.string(t.get(2, owner_tok & mask, 2)).empty(), ins.il);
            check_entropy_import(m, ins.il);
            return {Action::EntropyRandom, 0, &m};
        }

        // System.Array::Copy & helpers
        if (m.type == "System.Array") {
            if (m.name == "Copy" && ins.op == 0x28 && m.flags == 0x96 && !m.impl_flags &&
                sig.take({0, 5, 1, 0x12}) && system_type(sig, true, "Array") && sig.take({8, 0x12}) &&
                system_type(sig, true, "Array") && sig.end({8, 8}))
                return {Action::Call, bind_node(m), &m};
            if (m.name == "CopyImpl" && ins.op == 0x28 && m.flags == 0x91 && !m.impl_flags &&
                sig.take({0, 6, 1, 0x12}) && system_type(sig, true, "Array") && sig.take({8, 0x12}) &&
                system_type(sig, true, "Array") && sig.end({8, 8, 2}))
                return {Action::Call, bind_node(m), &m};
            if (m.name == "get_NativeLength" && ins.op == 0x6f && m.flags == 0x883 && !m.impl_flags &&
                sig.end({0x20, 0, 0x19}))
                return {Action::Call, bind_node(m), &m};
            if (m.name == "GetLowerBound" && ins.op == 0x6f && m.flags == 0x86 && !m.impl_flags &&
                sig.end({0x20, 1, 8, 8}))
                return {Action::Call, bind_node(m), &m};
            if ((m.name == "get_Rank" || m.name == "CanAssignArrayType" || m.name == "CopySlow") &&
                caller.type == "System.Array" && caller.name == "CopyImpl")
                return {Action::Unreachable, 0, &m};
            check(false, ins.il);
        }
        if (m.type == "System.Runtime.CompilerServices.RuntimeHelpers") {
            if (m.name == "GetMethodTable" && ins.op == 0x28 && m.flags == 0x93 &&
                sig.take({0, 1, 0x0f, 0x11}) && system_type(sig, true, "MethodTable", "System.Runtime.CompilerServices") &&
                sig.end({0x1c}))
                return {Action::GetMethodTable, 0, &m};
            if (m.name == "GetMultiDimensionalArrayRank" && ins.op == 0x28 && m.flags == 0x93 &&
                sig.take({0, 1, 8, 0x12}) && system_type(sig, true, "Array") && sig.end())
                return {Action::MultiDimRank, 0, &m};
            if (m.name == "GetMultiDimensionalArrayBounds" && caller.type == "System.Array" &&
                caller.name == "GetLowerBound")
                return {Action::Unreachable, 0, &m};
            check(false, ins.il);
        }
        if (m.type == "System.Runtime.CompilerServices.MethodTable") {
            check(ins.op == 0x28, ins.il);
            if (m.name == "AreSameType" && m.flags == 0x93 && !m.impl_flags &&
                sig.take({0, 2, 2, 0x0f, 0x11}) && system_type(sig, true, "MethodTable", "System.Runtime.CompilerServices") &&
                sig.take({0x0f, 0x11}) && system_type(sig, true, "MethodTable", "System.Runtime.CompilerServices") && sig.end())
                return {Action::Call, bind_node(m), &m};
            if (m.name == "get_IsSzArray" && m.flags == 0x886 && m.impl_flags == 0x100 && sig.end({0x20, 0, 2}))
                return {Action::Call, bind_node(m), &m};
            if (m.name == "get_ContainsGCPointers" && m.flags == 0x886 && !m.impl_flags && sig.end({0x20, 0, 2}))
                return {Action::Call, bind_node(m), &m};
            check(false, ins.il);
        }
        if (m.type == "System.SpanHelpers" && m.name == "Memmove" && ins.op == 0x28 &&
            m.flags == 0x93 && !m.impl_flags && sig.end({0, 3, 1, 0x10, 5, 0x10, 5, 0x19})) {
            if (graph.element_ == Element::String) return {Action::Unreachable, 0, &m};
            if (!graph.move_) {
                graph.move_ = std::make_unique<LinkedByteMove>(core, m);
                graph.bytes_ += graph.move_->bytes();
            }
            return {Action::SpanMemmove, 0, &m};
        }
        if (m.type == "System.Buffer") {
            check(ins.op == 0x28, ins.il);
            if (m.name == "BulkMoveWithWriteBarrier" && m.flags == 0x93 && !m.impl_flags &&
                sig.end({0, 3, 1, 0x10, 5, 0x10, 5, 0x19})) {
                if (graph.element_ != Element::String) return {Action::Unreachable, 0, &m};
                return {Action::Call, bind_node(m), &m};
            }
            if (m.name == "BulkMoveWithWriteBarrierBatch" && m.flags == 0x91 && m.impl_flags == 8 &&
                sig.end({0, 3, 1, 0x10, 5, 0x10, 5, 0x19}))
                return {Action::Call, bind_node(m), &m};
            if (m.name == "BulkMoveWithWriteBarrierInternal" && m.flags == 0x91 && m.impl_flags == 0x1000 &&
                !m.rva && !m.il_size && sig.end({0, 3, 1, 0x10, 5, 0x10, 5, 0x19}))
                return {Action::BulkMoveInternal, 0, &m};
            check(false, ins.il);
        }
        if (m.type == "System.Threading.Thread" && m.name == "FastPollGC" && ins.op == 0x28 &&
            m.flags == 0x93 && !m.impl_flags && sig.end({0, 0, 1}))
            return {Action::FastPollGC, 0, &m};
        if (m.type == "System.Runtime.InteropServices.MemoryMarshal" && m.name == "GetArrayDataReference" &&
            caller.type == "System.Array" && caller.name == "CopyImpl")
            return {Action::Unreachable, 0, &m};
        if (m.type == "System.Object" && m.name == "GetType" && ins.op == 0x6f &&
            m.flags == 0x86 && !m.impl_flags &&
            sig.take({0x20, 0, 0x12}) && system_type(sig, true, "Type") && sig.end())
            return {Action::ObjectGetType, 0, &m};
        if (m.type == "System.Type" && (m.name == "op_Equality" || m.name == "op_Inequality") &&
            ins.op == 0x28 && m.flags == 0x896 && !m.impl_flags &&
            sig.take({0, 2, 2, 0x12}) && system_type(sig, true, "Type") &&
            sig.take({0x12}) && system_type(sig, true, "Type") && sig.end())
            return {m.name == "op_Equality" ? Action::TypeEquality : Action::TypeInequality, 0, &m};
        if (m.type == "System.ArgumentNullException" && ins.op == 0x28 && !m.impl_flags) {
            if (m.name == "ThrowIfNull" && m.flags == 0x96 && sig.end({0, 2, 1, 0x1c, 0x0e}))
                return {Action::Call, bind_node(m), &m};
            if (m.name == "Throw" && m.flags == 0x93 && sig.end({0, 1, 1, 0x0e}))
                return {Action::Call, bind_node(m), &m};
        }

        check(false, ins.il);
        return {};
    }

    size_t bind_node(const Method& m) {
        const auto existing = graph.index_.find(m.token);
        if (existing != graph.index_.end()) return existing->second;
        const size_t id = graph.nodes_.size();
        const bool big_switch = m.type == "System.ThrowHelper" &&
                                (m.name == "GetArgumentName" || m.name == "GetResourceString");
        const size_t max_il = big_switch ? 1536u : m.type == "System.Array" && m.name == "CopyImpl" ? 512u : 256u;
        check(id < 128 && m.il_size && m.il_size <= max_il && m.max_stack <= 8 && !m.has_sections);
        graph.index_.emplace(m.token, id);
        graph.nodes_.emplace_back();

        Function fn;
        fn.method = &m;
        fn.owner = core.owners.at(m.token);
        fn.origin = &core.image;
        decode(core, fn);
        check(!fn.code.empty());
        graph.bytes_ += m.il_size;

        const bool instance = (m.calling_convention & 0x20u) != 0;
        const uint8_t params = static_cast<uint8_t>(m.parameter_count + (instance ? 1u : 0u));
        const auto parsed_sig = metadata::MethodSignatureReader(core.pe, core.tables).read(m.token);
        const bool returns = !parsed_sig.signature.children.empty() &&
                             parsed_sig.signature.children.front().kind != metadata::ElementType::Void;

        std::vector<Edge> edges(fn.code.size());
        for (size_t i = 0; i < fn.code.size(); ++i) {
            const auto& ins = fn.code[i];
            auto& edge = edges[i];
            check(!ins.alignment && !ins.read_only && !ins.is_volatile && !ins.tail, ins.il);
            check(!ins.constraint || ins.op == 0x28 || ins.op == 0x6f, ins.il);
            switch (ins.op) {
            case 0x00: break;
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0x0f: case 0x10:
                check(ins.operand < params, ins.il);
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d:
            case 0x11: case 0x12: case 0x13:
                check(ins.operand < m.local_count && m.local_count <= 8, ins.il);
                break;
            case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
            case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
            case 0x25: case 0x26: case 0x2a: case 0x4a: case 0x58: case 0x59: case 0x5a:
            case 0x5f: case 0x60: case 0x61: case 0x62: case 0x64: case 0x69: case 0x7a:
            case 0x8e: case 0xd3: case 0xe0: case 0xfe01: case 0xfe03: case 0xfe04:
                break;
            case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x30: case 0x31:
            case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
            case 0x38: case 0x39: case 0x3a:
                check(ins.target < fn.code.size(), ins.il);
                break;
            case 0x45:
                check(big_switch && !ins.targets.empty(), ins.il);
                for (const auto target : ins.targets) check(target < fn.code.size(), ins.il);
                break;
            case 0x72:
                metadata::UserStringHeap(core.pe).payload(ins.operand, m.il_offset + ins.il + 1, 1024);
                break;
            case 0x75: case 0xa5:
                check(m.type == "System.ArraySegment`1" && m.name == "Equals" && self_spec(ins.operand), ins.il);
                break;
            case 0x71: case 0x8c:
                check((m.type == "System.HashCode" && m.name == "Combine" && mvar_spec(ins.operand, 3)) ||
                      (ins.op == 0x8c && m.type == "System.ArgumentOutOfRangeException" &&
                       (m.name == "ThrowNegative" || m.name == "ThrowLess") && mvar_spec(ins.operand, 1)), ins.il);
                break;
            case 0xfe15:
                check((m.type == "System.ArraySegment`1" && m.name == "op_Implicit" && self_spec(ins.operand)) ||
                      (m.type == "System.HashCode" && m.name == "Combine" && mvar_spec(ins.operand, 3)), ins.il);
                break;
            case 0x8d: case 0xa3: case 0xa4:
                check(m.type == "System.ArraySegment`1" && element_spec(ins.operand), ins.il);
                break;
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x80:
                edge = bind_field(m, ins);
                break;
            case 0x28: case 0x6f: case 0x73:
                edge = bind_call_edge(m, ins);
                break;
            default:
                check(false, ins.il);
            }
        }

        auto& node = graph.nodes_[id];
        node.body = std::move(fn);
        node.edges = std::move(edges);
        node.returns = returns;
        node.params = params;
        return id;
    }
};

LinkedArraySegment::LinkedArraySegment(const Module& core, uint32_t owner, uint32_t target, const Call& call,
                                       uint32_t declaration)
    : core_(core), binding_(call), declaration_(declaration),
      element_(array_segment_detail::element_of(call.owner)) {
    using namespace array_segment_detail;
    const auto& method = method_def(core, target);
    const auto op = static_cast<Op>(call.id);
    require(!call.specialization && op != Op::None && core.owners.at(target) == owner &&
            method.flags == expected_segment_flags(op) && !method.impl_flags);
    const Shape sig(core, {method.signature_offset, method.signature_size});
    require(match_operation(method.name, sig, true, owner, dispatch()) == op);
    require(matches(make_binding(element_, op, call.method)));
    target_ = &method;
    Binder binder{*this, core, owner};
    binder.check_layout();
    const auto root = binder.bind_node(method);
    require(root == 0);
}

namespace array_segment_detail {

enum class RunTag : uint8_t {
    Empty, Number, Array, Segment, SelfRef, SlotRef, Object, BoxedInt, String,
    MethodTable, ArrayRef, Type, Exception
};

struct RunSlot {
    RunTag tag = RunTag::Empty;
    uint64_t bits = 0;
    uint32_t extra = 0;
    bool wide = false;
    LinkedArraySegment::View view{};
    RunSlot* ref = nullptr;
};

struct RunError {
    const char* reason = nullptr;
    std::u16string message;
    std::u16string parameter;
    int32_t actual = 0;
    bool has_actual = false;
    uint8_t arity = 0;
    bool param_only = false;
};

}  // namespace array_segment_detail

LinkedArraySegment::Outcome LinkedArraySegment::run(const View& receiver, const View& other_segment,
                                                    const uint32_t* scalars, size_t scalar_count,
                                                    uint32_t object_arg, const Runtime& runtime,
                                                    uint64_t& budget, uint32_t depth, Observer trace) const {
    const auto check = [](bool ok) {
        if (!ok) throw StorageError{3, "invalid linked array segment operand"};
    };
    const uint32_t component_size = element_ == Element::Byte ? 1u : element_ == Element::Int32 ? 4u : 8u;
    const uint32_t mt_flags = element_ == Element::String ? 0x01000000u : 0u;
    const uint32_t mt_id = 0x5100u + static_cast<uint32_t>(element_);
    const uint32_t type_id = 0x6100u + static_cast<uint32_t>(element_);

    using Tag = array_segment_detail::RunTag;
    using Slot = array_segment_detail::RunSlot;
    using ErrorData = array_segment_detail::RunError;
    const auto slot_ptr = [](const Slot& s) -> Slot* { return s.ref; };

    std::vector<std::u16string> texts;
    std::vector<ErrorData> errors;
    const auto push_text = [&](std::u16string value) -> Slot {
        if (texts.size() >= 64) throw StorageError{7, "array segment string limit"};
        texts.push_back(std::move(value));
        return {Tag::String, texts.size() - 1};
    };
    const auto read_text = [&](const Slot& slot) -> const std::u16string& {
        check(slot.tag == Tag::String && slot.bits < texts.size());
        return texts[static_cast<size_t>(slot.bits)];
    };
    const auto read_literal = [&](uint32_t token) -> std::u16string {
        const metadata::PeView pe(image().bytes);
        return metadata::UserStringHeap(pe).read(token, 0, 1024);
    };
    const auto num = [](uint64_t bits, bool wide = false) -> Slot {
        return {Tag::Number, wide ? bits : static_cast<uint32_t>(bits), 0, wide, {}};
    };

    using Args = std::array<Slot, 8>;

    const auto exec = [&](auto& self, size_t node_id, Args args, View* receiver_view, uint32_t frames) -> Slot {
        if (!frames) throw StorageError{7, "array segment call depth"};
        const auto& node = nodes_.at(node_id);
        const auto& fn = node.body;
        const auto& method = *fn.method;
        std::array<Slot, 8> stack{};
        std::array<Slot, 8> locals{};
        size_t top = 0;

        const auto push = [&](Slot item) {
            check(top < stack.size() && top < method.max_stack && item.tag != Tag::Empty);
            stack[top++] = item;
        };
        const auto pop = [&]() -> Slot {
            check(top != 0);
            return stack[--top];
        };
        const auto view_of = [&](const Slot& slot) -> View {
            if (slot.tag == Tag::Segment) return slot.view;
            if (slot.tag == Tag::SelfRef) {
                check(receiver_view != nullptr);
                return *receiver_view;
            }
            if (slot.tag == Tag::SlotRef) {
                const auto* p = slot_ptr(slot);
                check(p != nullptr && p->tag == Tag::Segment);
                return p->view;
            }
            check(false);
            return {};
        };
        const auto call_node = [&](const Instruction& ins, size_t child_id, const Args& child_args,
                                   View* child_receiver) -> Slot {
            const auto& callee = *nodes_.at(child_id).body.method;
            if (trace) trace(image(), method, ins, callee, "enter");
            try {
                const auto result = self(self, child_id, child_args, child_receiver, frames - 1);
                if (trace) trace(image(), method, ins, callee, "return");
                return result;
            } catch (...) {
                if (trace) trace(image(), method, ins, callee, "unwind");
                throw;
            }
        };

        for (size_t pc = 0; pc < fn.code.size();) {
            if (!budget) throw StorageError{7, "array segment instruction budget"};
            --budget;
            const auto& edge = node.edges.at(pc);
            const auto& ins = fn.code[pc++];
            switch (ins.op) {
            case 0x00: break;
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                push(args.at(ins.operand));
                break;
            case 0x0f:
                push({Tag::SlotRef, 0, 0, false, {}, &args.at(ins.operand)});
                break;
            case 0x10:
                args.at(ins.operand) = pop();
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                push(locals.at(ins.operand));
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                locals.at(ins.operand) = pop();
                break;
            case 0x12:
                push({Tag::SlotRef, 0, 0, false, {}, &locals.at(ins.operand)});
                break;
            case 0x14:
                push({Tag::Object, 0});
                break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
            case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                push(num(ins.operand));
                break;
            case 0x25: {
                const auto item = pop();
                push(item);
                push(item);
                break;
            }
            case 0x26:
                (void)pop();
                break;
            case 0x2a:
                if (!node.returns) {
                    check(top == 0);
                    return {};
                }
                check(top == 1);
                return pop();
            case 0x2b: case 0x38:
                pc = ins.target;
                break;
            case 0x2c: case 0x2d: case 0x39: case 0x3a: {
                const auto v = pop();
                check(v.tag == Tag::Number || v.tag == Tag::Array || v.tag == Tag::Object ||
                      v.tag == Tag::BoxedInt || v.tag == Tag::String || v.tag == Tag::MethodTable);
                const bool truth = v.tag == Tag::String ? true : v.tag == Tag::BoxedInt ? true : (v.bits != 0);
                if (truth == (ins.op == 0x2d || ins.op == 0x3a)) pc = ins.target;
                break;
            }
            case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32:
            case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: {
                const auto r = pop();
                const auto l = pop();
                const bool wide = l.wide || r.wide;
                const uint64_t lu = wide ? l.bits : static_cast<uint32_t>(l.bits);
                const uint64_t ru = wide ? r.bits : static_cast<uint32_t>(r.bits);
                const int64_t ls = wide ? static_cast<int64_t>(l.bits) : static_cast<int32_t>(static_cast<uint32_t>(l.bits));
                const int64_t rs = wide ? static_cast<int64_t>(r.bits) : static_cast<int32_t>(static_cast<uint32_t>(r.bits));
                bool take = false;
                switch (ins.op) {
                case 0x2e: take = lu == ru; break;
                case 0x2f: take = ls >= rs; break;
                case 0x30: take = ls > rs; break;
                case 0x31: take = ls <= rs; break;
                case 0x32: take = ls < rs; break;
                case 0x33: take = lu != ru; break;
                case 0x34: take = lu >= ru; break;
                case 0x35: take = lu > ru; break;
                case 0x36: take = lu <= ru; break;
                case 0x37: take = lu < ru; break;
                }
                if (take) pc = ins.target;
                break;
            }
            case 0x45: {
                const auto key = pop();
                check(key.tag == Tag::Number);
                if (key.bits < ins.targets.size()) pc = ins.targets[static_cast<size_t>(key.bits)];
                break;
            }
            case 0x4a: {
                const auto addr = pop();
                const auto* p = slot_ptr(addr);
                check(addr.tag == Tag::SlotRef && p != nullptr && p->tag == Tag::Number);
                push(num(static_cast<uint32_t>(p->bits)));
                break;
            }
            case 0x58: case 0x59: case 0x5a: case 0x5f: case 0x60: case 0x61: case 0x62: case 0x64: {
                const auto r = pop();
                const auto l = pop();
                check(l.tag == Tag::Number && r.tag == Tag::Number);
                const bool wide = l.wide || r.wide;
                const uint64_t a = wide ? l.bits : static_cast<uint32_t>(l.bits);
                const uint64_t b = wide ? r.bits : static_cast<uint32_t>(r.bits);
                uint64_t res = 0;
                switch (ins.op) {
                case 0x58: res = a + b; break;
                case 0x59: res = a - b; break;
                case 0x5a: res = a * b; break;
                case 0x5f: res = a & b; break;
                case 0x60: res = a | b; break;
                case 0x61: res = a ^ b; break;
                case 0x62: res = wide ? (a << (b & 63u)) : (static_cast<uint32_t>(a) << (b & 31u)); break;
                case 0x64: res = wide ? (a >> (b & 63u)) : (static_cast<uint32_t>(a) >> (b & 31u)); break;
                }
                push(num(res, wide));
                break;
            }
            case 0x69: {
                const auto v = pop();
                check(v.tag == Tag::Number);
                push(num(static_cast<uint32_t>(v.bits), false));
                break;
            }
            case 0xd3: {
                const auto v = pop();
                check(v.tag == Tag::Number);
                const uint64_t bits = v.wide ? v.bits
                    : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(v.bits))));
                push(num(bits, true));
                break;
            }
            case 0xe0: {
                const auto v = pop();
                if (v.tag == Tag::SlotRef) {
                    push(v);
                } else {
                    check(v.tag == Tag::Number);
                    push(num(v.wide ? v.bits : static_cast<uint64_t>(static_cast<uint32_t>(v.bits)), true));
                }
                break;
            }
            case 0xfe01: case 0xfe03: case 0xfe04: {
                const auto r = pop();
                const auto l = pop();
                const bool wide = l.wide || r.wide;
                const uint64_t lu = wide ? l.bits : static_cast<uint32_t>(l.bits);
                const uint64_t ru = wide ? r.bits : static_cast<uint32_t>(r.bits);
                const int64_t ls = wide ? static_cast<int64_t>(l.bits) : static_cast<int32_t>(static_cast<uint32_t>(l.bits));
                const int64_t rs = wide ? static_cast<int64_t>(r.bits) : static_cast<int32_t>(static_cast<uint32_t>(r.bits));
                const uint32_t res = ins.op == 0xfe01 ? (lu == ru) : ins.op == 0xfe03 ? (lu > ru) : (ls < rs);
                push(num(res));
                break;
            }
            case 0x71: {
                const auto addr = pop();
                const auto* p = slot_ptr(addr);
                check(addr.tag == Tag::SlotRef && p != nullptr);
                push(*p);
                break;
            }
            case 0x72:
                push(push_text(read_literal(ins.operand)));
                break;
            case 0x75: {
                const auto obj = pop();
                check(obj.tag == Tag::Object);
                View unboxed{};
                const bool ok = obj.bits && runtime.unbox_segment && runtime.unbox_segment(static_cast<uint32_t>(obj.bits), unboxed);
                push(num(ok ? 1u : 0u));
                break;
            }
            case 0xa5: {
                const auto obj = pop();
                check(obj.tag == Tag::Object);
                View unboxed{};
                const bool ok = obj.bits && runtime.unbox_segment && runtime.unbox_segment(static_cast<uint32_t>(obj.bits), unboxed);
                check(ok);
                push({Tag::Segment, 0, 0, false, unboxed});
                break;
            }
            case 0x8c: {
                const auto v = pop();
                check(v.tag == Tag::Number);
                push({Tag::BoxedInt, static_cast<uint32_t>(v.bits)});
                break;
            }
            case 0xfe15: {
                const auto addr = pop();
                auto* p = slot_ptr(addr);
                check(addr.tag == Tag::SlotRef && p != nullptr);
                if (method.type == "System.ArraySegment`1") {
                    *p = {Tag::Segment, 0, 0, false, {}};
                } else {
                    *p = num(0);
                }
                break;
            }
            case 0x8d: {
                const auto len = pop();
                check(len.tag == Tag::Number && static_cast<int32_t>(len.bits) >= 0 && runtime.array_new);
                const auto arr = runtime.array_new(static_cast<uint32_t>(len.bits));
                check(arr != 0);
                push({Tag::Array, arr});
                break;
            }
            case 0x8e: {
                const auto arr = pop();
                check(arr.tag == Tag::Array && arr.bits && runtime.array_length);
                push(num(runtime.array_length(static_cast<uint32_t>(arr.bits)), true));
                break;
            }
            case 0xa3: {
                const auto idx = pop();
                const auto arr = pop();
                check(arr.tag == Tag::Array && arr.bits && idx.tag == Tag::Number && runtime.array_get);
                push(num(runtime.array_get(static_cast<uint32_t>(arr.bits), static_cast<uint32_t>(idx.bits))));
                break;
            }
            case 0xa4: {
                const auto val = pop();
                const auto idx = pop();
                const auto arr = pop();
                check(arr.tag == Tag::Array && arr.bits && idx.tag == Tag::Number && val.tag == Tag::Number && runtime.array_set);
                runtime.array_set(static_cast<uint32_t>(arr.bits), static_cast<uint32_t>(idx.bits),
                                  static_cast<uint32_t>(val.bits));
                break;
            }
            case 0x7b: case 0x7c: {
                const auto target = pop();
                switch (edge.action) {
                case Action::ArrayField: push({Tag::Array, view_of(target).array}); break;
                case Action::OffsetField: push(num(static_cast<uint32_t>(view_of(target).offset))); break;
                case Action::CountField: push(num(static_cast<uint32_t>(view_of(target).count))); break;
                case Action::MtFlagsField:
                    check(target.tag == Tag::MethodTable && target.bits == mt_id);
                    push(num(mt_flags));
                    break;
                case Action::MtComponentSizeField:
                    check(target.tag == Tag::MethodTable && target.bits == mt_id);
                    push(num(component_size));
                    break;
                case Action::MtBaseSizeField:
                    check(target.tag == Tag::MethodTable && target.bits == mt_id);
                    push(num(24u));
                    break;
                case Action::RawArrayLengthField:
                    check(target.tag == Tag::Array && target.bits && runtime.array_length);
                    push(num(runtime.array_length(static_cast<uint32_t>(target.bits))));
                    break;
                case Action::RawArrayDataField:
                    check(ins.op == 0x7c && target.tag == Tag::Array && target.bits);
                    push({Tag::ArrayRef, target.bits, 0});
                    break;
                default: check(false);
                }
                break;
            }
            case 0x7d: {
                const auto val = pop();
                const auto target = pop();
                check(target.tag == Tag::SelfRef && receiver_view != nullptr);
                switch (edge.action) {
                case Action::ArrayField:
                    check(val.tag == Tag::Array);
                    receiver_view->array = static_cast<uint32_t>(val.bits);
                    break;
                case Action::OffsetField:
                    check(val.tag == Tag::Number);
                    receiver_view->offset = static_cast<int32_t>(static_cast<uint32_t>(val.bits));
                    break;
                case Action::CountField:
                    check(val.tag == Tag::Number);
                    receiver_view->count = static_cast<int32_t>(static_cast<uint32_t>(val.bits));
                    break;
                default: check(false);
                }
                break;
            }
            case 0x7e: {
                if (edge.action == Action::EmptyField) {
                    check(runtime.empty_array != nullptr);
                    if (!*runtime.empty_array) {
                        check(segment_cctor_ != SIZE_MAX);
                        (void)call_node(ins, segment_cctor_, {}, nullptr);
                        check(*runtime.empty_array != 0);
                    }
                    push({Tag::Segment, 0, 0, false, {*runtime.empty_array, 0, 0}});
                } else if (edge.action == Action::HashSeedField) {
                    check(runtime.hash_seed != nullptr && runtime.hash_initialized != nullptr);
                    if (!*runtime.hash_initialized) {
                        check(hash_cctor_ != SIZE_MAX);
                        (void)call_node(ins, hash_cctor_, {}, nullptr);
                        check(*runtime.hash_initialized);
                    }
                    push(num(*runtime.hash_seed));
                } else if (edge.action == Action::IntPtrZeroField) {
                    push(num(0, true));
                } else {
                    check(false);
                }
                break;
            }
            case 0x80: {
                const auto val = pop();
                if (edge.action == Action::EmptyField) {
                    check(runtime.empty_array != nullptr && val.tag == Tag::Segment &&
                          val.view.array && !val.view.offset && !val.view.count);
                    *runtime.empty_array = val.view.array;
                } else if (edge.action == Action::HashSeedField) {
                    check(runtime.hash_seed != nullptr && runtime.hash_initialized != nullptr && val.tag == Tag::Number);
                    *runtime.hash_seed = static_cast<uint32_t>(val.bits);
                    *runtime.hash_initialized = true;
                } else {
                    check(false);
                }
                break;
            }
            case 0x7a: {
                const auto ex = pop();
                check(ex.tag == Tag::Exception && ex.bits < errors.size());
                const auto& err = errors[static_cast<size_t>(ex.bits)];
                if (trace) trace(image(), method, ins, method, "throw");
                Failure failure;
                failure.status = 6;
                failure.token = method.token;
                failure.il_offset = ins.il;
                failure.reason = err.reason;
                failure.image = &image();
                failure.message = err.message;
                failure.parameter = err.parameter;
                failure.actual = err.actual;
                failure.has_actual = err.has_actual;
                failure.arity = err.arity;
                failure.param_only = err.param_only;
                throw failure;
            }
            case 0x28: case 0x6f: case 0x73: {
                switch (edge.action) {
                case Action::Construct: {
                    const auto& child = nodes_.at(edge.child);
                    Args child_args{};
                    for (size_t k = child.params; k > 1; --k) child_args[k - 1] = pop();
                    View built{};
                    child_args[0] = {Tag::SelfRef};
                    (void)call_node(ins, edge.child, child_args, &built);
                    push({Tag::Segment, 0, 0, false, built});
                    break;
                }
                case Action::Call: {
                    const auto& child = nodes_.at(edge.child);
                    Args child_args{};
                    for (size_t k = child.params; k > 0; --k) child_args[k - 1] = pop();
                    View* child_receiver = nullptr;
                    View local_view{};
                    if (child.params && child.body.method->type == "System.ArraySegment`1" &&
                        (child.body.method->calling_convention & 0x20u)) {
                        if (child_args[0].tag == Tag::SelfRef) {
                            child_receiver = receiver_view;
                        } else {
                            local_view = view_of(child_args[0]);
                            child_args[0] = {Tag::SelfRef};
                            child_receiver = &local_view;
                        }
                    }
                    const auto res = call_node(ins, edge.child, child_args, child_receiver);
                    if (child.returns) push(res);
                    break;
                }
                case Action::RuntimeHashCode: {
                    const auto arr = pop();
                    check(arr.tag == Tag::Array && runtime.array_hash);
                    if (trace && edge.callee) trace(image(), method, ins, *edge.callee, "service");
                    const auto h = arr.bits ? runtime.array_hash(static_cast<uint32_t>(arr.bits)) : 0u;
                    push(num(h));
                    break;
                }
                case Action::ResourceLookup: {
                    const auto key = pop();
                    if (trace && edge.callee) trace(image(), method, ins, *edge.callee, "service");
                    push(push_text(linked_resource(core_, read_text(key))));
                    break;
                }
                case Action::ResourceFormat: {
                    const bool has_bound = edge.callee && edge.callee->parameter_count == 4;
                    const auto bound = has_bound ? pop() : Slot{};
                    const auto actual = pop();
                    const auto param = pop();
                    const auto pattern = pop();
                    check(actual.tag == Tag::BoxedInt && (!has_bound || bound.tag == Tag::BoxedInt));
                    if (trace && edge.callee) trace(image(), method, ins, *edge.callee, "service");
                    const auto formatted = has_bound
                        ? linked_format(read_text(pattern), static_cast<uint8_t>(8), actual.bits,
                                        static_cast<uint8_t>(8), bound.bits, nullptr, &read_text(param))
                        : linked_format(read_text(pattern), read_text(param), static_cast<uint8_t>(8),
                                        actual.bits, nullptr);
                    push(push_text(formatted));
                    break;
                }
                case Action::EntropyRandom: {
                    const auto flags = pop();
                    const auto count = pop();
                    const auto dest = pop();
                    const auto alg = pop();
                    auto* p = slot_ptr(dest);
                    check(alg.tag == Tag::Number && !alg.bits && dest.tag == Tag::SlotRef && p != nullptr &&
                          count.tag == Tag::Number && count.bits == 4 && flags.tag == Tag::Number && flags.bits == 2);
                    if (trace && edge.callee) trace(image(), method, ins, *edge.callee, "service");
                    uint32_t seed = 0;
                    try {
                        std::random_device rng;
                        seed = rng();
                    } catch (const std::exception&) {
                        throw StorageError{5, "array segment hash entropy unavailable"};
                    }
                    *p = num(seed);
                    push(num(0));
                    break;
                }
                case Action::GetMethodTable: {
                    const auto arr = pop();
                    check(arr.tag == Tag::Array && arr.bits);
                    push({Tag::MethodTable, mt_id});
                    break;
                }
                case Action::UnsafeAsRawArray: {
                    const auto arr = pop();
                    check(arr.tag == Tag::Array && arr.bits);
                    push(arr);
                    break;
                }
                case Action::UnsafeAddByteOffset: {
                    const auto delta = pop();
                    const auto ref = pop();
                    check(ref.tag == Tag::ArrayRef && delta.tag == Tag::Number && delta.bits <= UINT32_MAX - ref.extra);
                    push({Tag::ArrayRef, ref.bits, ref.extra + static_cast<uint32_t>(delta.bits)});
                    break;
                }
                case Action::UnsafeAreSame: {
                    const auto b = pop();
                    const auto a = pop();
                    check(a.tag == Tag::ArrayRef && b.tag == Tag::ArrayRef);
                    push(num(a.bits == b.bits && a.extra == b.extra ? 1u : 0u));
                    break;
                }
                case Action::UnsafeByteOffset: {
                    const auto target = pop();
                    const auto origin = pop();
                    check(origin.tag == Tag::ArrayRef && target.tag == Tag::ArrayRef);
                    if (origin.bits == target.bits) {
                        push(num(static_cast<uint64_t>(static_cast<int64_t>(target.extra) - static_cast<int64_t>(origin.extra)), true));
                    } else {
                        push(num(UINT64_MAX, true));
                    }
                    break;
                }
                case Action::SpanMemmove: {
                    const auto byte_count = pop();
                    const auto src = pop();
                    const auto dst = pop();
                    check(move_ != nullptr && runtime.scalar_move && src.tag == Tag::ArrayRef &&
                          dst.tag == Tag::ArrayRef && byte_count.tag == Tag::Number &&
                          byte_count.bits % component_size == 0 && src.extra % component_size == 0 &&
                          dst.extra % component_size == 0);
                    const auto elems = static_cast<uint32_t>(byte_count.bits / component_size);
                    const auto src_idx = src.extra / component_size;
                    const auto dst_idx = dst.extra / component_size;
                    LinkedByteMove::Trace events;
                    if (trace) {
                        events = [&](const Method& from, const Instruction& site, const Method& to, const char* kind) {
                            if (kind) trace(image(), from, site, to, kind);
                        };
                        trace(image(), method, ins, *edge.callee, "enter");
                    }
                    try {
                        runtime.scalar_move(*move_, static_cast<uint32_t>(src.bits), src_idx,
                                            static_cast<uint32_t>(dst.bits), dst_idx, elems,
                                            budget, frames - 1, events);
                    } catch (...) {
                        if (trace) trace(image(), method, ins, *edge.callee, "unwind");
                        throw;
                    }
                    if (trace) trace(image(), method, ins, *edge.callee, "return");
                    break;
                }
                case Action::BulkMoveInternal: {
                    const auto byte_count = pop();
                    const auto src = pop();
                    const auto dst = pop();
                    check(runtime.ref_move && src.tag == Tag::ArrayRef && dst.tag == Tag::ArrayRef &&
                          byte_count.tag == Tag::Number && byte_count.bits % component_size == 0 &&
                          src.extra % component_size == 0 && dst.extra % component_size == 0);
                    if (trace && edge.callee) trace(image(), method, ins, *edge.callee, "service");
                    const auto elems = static_cast<uint32_t>(byte_count.bits / component_size);
                    runtime.ref_move(static_cast<uint32_t>(src.bits), src.extra / component_size,
                                     static_cast<uint32_t>(dst.bits), dst.extra / component_size, elems);
                    break;
                }
                case Action::FastPollGC:
                    if (trace && edge.callee) trace(image(), method, ins, *edge.callee, "service");
                    break;
                case Action::ObjectGetType: {
                    const auto arr = pop();
                    check(arr.tag == Tag::Array && arr.bits);
                    push({Tag::Type, type_id});
                    break;
                }
                case Action::TypeEquality: case Action::TypeInequality: {
                    const auto r = pop();
                    const auto l = pop();
                    check(l.tag == Tag::Type && r.tag == Tag::Type);
                    push(num(edge.action == Action::TypeEquality ? (l.bits == r.bits) : (l.bits != r.bits)));
                    break;
                }
                case Action::MultiDimRank: {
                    const auto arr = pop();
                    check(arr.tag == Tag::Array && arr.bits);
                    push(num(0));
                    break;
                }
                case Action::ArgNullCtor: {
                    const auto param = pop();
                    errors.push_back({"System.ArgumentNullException", {}, read_text(param), 0, false, 1, true});
                    push({Tag::Exception, errors.size() - 1});
                    break;
                }
                case Action::ArgRangeCtor2: {
                    const auto msg = pop();
                    const auto param = pop();
                    errors.push_back({"System.ArgumentOutOfRangeException", read_text(msg), read_text(param), 0, false, 2, false});
                    push({Tag::Exception, errors.size() - 1});
                    break;
                }
                case Action::ArgRangeCtor3: {
                    const auto msg = pop();
                    const auto actual = pop();
                    const auto param = pop();
                    check(actual.tag == Tag::BoxedInt);
                    errors.push_back({"System.ArgumentOutOfRangeException", read_text(msg), read_text(param),
                                      static_cast<int32_t>(static_cast<uint32_t>(actual.bits)), true, 3, false});
                    push({Tag::Exception, errors.size() - 1});
                    break;
                }
                case Action::ArgCtor1: {
                    const auto msg = pop();
                    errors.push_back({"System.ArgumentException", read_text(msg), {}, 0, false, 1, false});
                    push({Tag::Exception, errors.size() - 1});
                    break;
                }
                case Action::ArgCtor2: {
                    const auto param = pop();
                    const auto msg = pop();
                    errors.push_back({"System.ArgumentException", read_text(msg), read_text(param), 0, false, 2, false});
                    push({Tag::Exception, errors.size() - 1});
                    break;
                }
                case Action::InvalidOpCtor1: {
                    const auto msg = pop();
                    errors.push_back({"System.InvalidOperationException", read_text(msg), {}, 0, false, 1, false});
                    push({Tag::Exception, errors.size() - 1});
                    break;
                }
                case Action::InvalidOpCtor0:
                    errors.push_back({"System.InvalidOperationException", {}, {}, 0, false, 0, false});
                    push({Tag::Exception, errors.size() - 1});
                    break;
                case Action::OutOfMemoryCtor0:
                    errors.push_back({"System.OutOfMemoryException", {}, {}, 0, false, 0, false});
                    push({Tag::Exception, errors.size() - 1});
                    break;
                default:
                    check(false);
                }
                break;
            }
            default:
                check(false);
            }
        }
        check(false);
        return {};
    };

    const auto op = operation();
    View self_view = receiver;
    Args root_args{};
    View* root_receiver = nullptr;
    switch (op) {
    case Op::Ctor1:
        check(scalar_count == 1);
        root_args[0] = {Tag::SelfRef};
        root_args[1] = {Tag::Array, scalars[0]};
        root_receiver = &self_view;
        break;
    case Op::Ctor3:
        check(scalar_count == 3);
        root_args[0] = {Tag::SelfRef};
        root_args[1] = {Tag::Array, scalars[0]};
        root_args[2] = num(scalars[1]);
        root_args[3] = num(scalars[2]);
        root_receiver = &self_view;
        break;
    case Op::Empty:
        check(scalar_count == 0);
        break;
    case Op::Array: case Op::Offset: case Op::Count: case Op::ToArray: case Op::GetHashCode:
        check(scalar_count == 0);
        root_args[0] = {Tag::SelfRef};
        root_receiver = &self_view;
        break;
    case Op::GetItem: case Op::Slice1:
        check(scalar_count == 1);
        root_args[0] = {Tag::SelfRef};
        root_args[1] = num(scalars[0]);
        root_receiver = &self_view;
        break;
    case Op::SetItem: case Op::Slice2:
        check(scalar_count == 2);
        root_args[0] = {Tag::SelfRef};
        root_args[1] = num(scalars[0]);
        root_args[2] = num(scalars[1]);
        root_receiver = &self_view;
        break;
    case Op::CopyArray:
        check(scalar_count == 1);
        root_args[0] = {Tag::SelfRef};
        root_args[1] = {Tag::Array, scalars[0]};
        root_receiver = &self_view;
        break;
    case Op::CopyArrayAt:
        check(scalar_count == 2);
        root_args[0] = {Tag::SelfRef};
        root_args[1] = {Tag::Array, scalars[0]};
        root_args[2] = num(scalars[1]);
        root_receiver = &self_view;
        break;
    case Op::CopySegment: case Op::EqualsSegment:
        check(scalar_count == 0);
        root_args[0] = {Tag::SelfRef};
        root_args[1] = {Tag::Segment, 0, 0, false, other_segment};
        root_receiver = &self_view;
        break;
    case Op::EqualsObject:
        check(scalar_count == 0);
        root_args[0] = {Tag::SelfRef};
        root_args[1] = {Tag::Object, object_arg};
        root_receiver = &self_view;
        break;
    case Op::OpEquality: case Op::OpInequality:
        check(scalar_count == 0);
        root_args[0] = {Tag::Segment, 0, 0, false, receiver};
        root_args[1] = {Tag::Segment, 0, 0, false, other_segment};
        break;
    case Op::OpImplicit:
        check(scalar_count == 1);
        root_args[0] = {Tag::Array, scalars[0]};
        break;
    case Op::None:
        check(false);
    }

    const auto result = exec(exec, 0, root_args, root_receiver, depth);
    Outcome out{};
    if (constructor()) {
        out.view = self_view;
        out.has_view = true;
    } else if (nodes_.front().returns) {
        if (result.tag == Tag::Segment) {
            out.view = result.view;
            out.has_view = true;
        } else {
            check(result.tag == Tag::Number || result.tag == Tag::Array);
            out.scalar = static_cast<uint32_t>(result.bits);
            out.has_scalar = true;
        }
    }
    return out;
}

}  // namespace novaclr::vm::typed
