// Included by managed_calls.cpp. Executes original .NET 10.0.14 CoreLib IL
// for System.Buffers.Binary.BinaryPrimitives without substituting C++ logic.
#include "vm/typed/linked_binary.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/storage.h"
#include "metadata/assembly_refs.h"
#include "metadata/user_string.h"

#include <array>
#include <limits>
#include <string_view>

namespace novaclr::vm::typed {
namespace linked_binary_detail {

using Op = BinaryPrimitiveRequest::Op;
constexpr auto native_kind = sizeof(void*) == 8 ? Kind::I64 : Kind::I32;
static_assert(sizeof(void*) == 4 || sizeof(void*) == 8);

struct Scalar {
    std::string_view name;
    uint8_t tag;
    Kind kind;
    uint32_t size;

    bool named() const noexcept { return tag >= 0x80; }
    uint32_t identity() const noexcept { return named() ? tag + 0x80u : tag; }
    bool integer_type() const noexcept {
        return kind != Kind::F32 && kind != Kind::F64 && kind != Kind::HalfBits;
    }
    Type output_address() const noexcept {
        switch (kind) {
        case Kind::I32:
            return {Kind::ByRef, tag == 6 || tag == 7 || tag == 9 ? identity() : 0u};
        case Kind::I64: return {Kind::NativeAddress};
        default: return {Kind::NativeAddress, identity()};
        }
    }
};

constexpr Scalar scalars[] = {
    {"SByte", 4, Kind::I32, 1}, {"Byte", 5, Kind::I32, 1},
    {"Int16", 6, Kind::I32, 2}, {"UInt16", 7, Kind::I32, 2},
    {"Int32", 8, Kind::I32, 4}, {"UInt32", 9, Kind::I32, 4},
    {"Int64", 10, Kind::I64, 8}, {"UInt64", 11, Kind::I64, 8},
    {"Single", 12, Kind::F32, 4}, {"Double", 13, Kind::F64, 8},
    {"IntPtr", 0x18, native_kind, sizeof(void*)}, {"UIntPtr", 0x19, native_kind, sizeof(void*)},
    {"Half", 0x81, Kind::HalfBits, 2}, {"Int128", 0x82, Kind::Int128Bits, 16},
    {"UInt128", 0x83, Kind::UInt128Bits, 16},
};

inline const Scalar* find_scalar(uint8_t tag) noexcept {
    for (const auto& s : scalars)
        if (s.tag == tag) return &s;
    return nullptr;
}

inline bool core_named(const Module& core, uint32_t type, std::string_view name,
                       std::string_view space = "System") {
    if (type >> 24 != 2) return false;
    const auto row = type & 0xffffffu;
    const auto& t = core.tables;
    return row && row <= t.count(2) && t.string(t.get(2, row, 1)) == name &&
           t.string(t.get(2, row, 2)) == space;
}

inline bool match_system(Shape& shape, bool core, std::string_view name) {
    if (!core) return shape.runtime(name);
    uint32_t token = 0;
    return shape.type_def(token) && core_named(shape.module(), token, name);
}

inline bool match_scalar(Shape& shape, bool core, const Scalar& scalar) {
    return scalar.named() ? shape.take({0x11}) && match_system(shape, core, scalar.name)
                          : shape.take({scalar.tag});
}

inline bool match_byte_span(Shape& shape, bool core, bool readonly) {
    return shape.take({0x15, 0x11}) &&
           match_system(shape, core, readonly ? "ReadOnlySpan`1" : "Span`1") &&
           shape.take({1, 5});
}

inline bool remove_prefix(std::string_view& name, std::string_view prefix) {
    if (name.substr(0, prefix.size()) != prefix) return false;
    name.remove_prefix(prefix.size());
    return true;
}

inline bool match_entry_signature(Shape sig, bool core, const BinaryPrimitiveRequest& req) {
    const auto* scalar = find_scalar(req.tag);
    if (!scalar) return false;
    switch (req.op) {
    case Op::Reverse:
        return scalar->integer_type() && !req.big && sig.take({0, 1}) &&
               match_scalar(sig, core, *scalar) && match_scalar(sig, core, *scalar) && sig.end();
    case Op::Read:
        return scalar->size > 1 && sig.take({0, 1}) && match_scalar(sig, core, *scalar) &&
               match_byte_span(sig, core, true) && sig.end();
    case Op::TryRead:
        return scalar->size > 1 && sig.take({0, 2, 2}) && match_byte_span(sig, core, true) &&
               sig.take({0x10}) && match_scalar(sig, core, *scalar) && sig.end();
    case Op::Write:
        return scalar->size > 1 && sig.take({0, 2, 1}) && match_byte_span(sig, core, false) &&
               match_scalar(sig, core, *scalar) && sig.end();
    case Op::TryWrite:
        return scalar->size > 1 && sig.take({0, 2, 2}) && match_byte_span(sig, core, false) &&
               match_scalar(sig, core, *scalar) && sig.end();
    }
    return false;
}

inline std::string entry_name(const BinaryPrimitiveRequest& req) {
    const auto* scalar = find_scalar(req.tag);
    if (!scalar) return {};
    if (req.op == Op::Reverse) return "ReverseEndianness";
    std::string result;
    switch (req.op) {
    case Op::Read: result = "Read"; break;
    case Op::TryRead: result = "TryRead"; break;
    case Op::Write: result = "Write"; break;
    case Op::TryWrite: result = "TryWrite"; break;
    default: return {};
    }
    result += scalar->name;
    result += req.big ? "BigEndian" : "LittleEndian";
    return result;
}

inline uint8_t parse_core_type_arg_end(Shape args) {
    for (const auto& s : scalars) {
        auto probe = args;
        if (match_scalar(probe, true, s) && probe.end()) return s.tag;
    }
    return 0;
}

}  // namespace linked_binary_detail

Kind BinaryPrimitiveRequest::scalar_kind() const noexcept {
    const auto* s = linked_binary_detail::find_scalar(tag);
    return s ? s->kind : Kind::Void;
}

uint32_t BinaryPrimitiveRequest::width() const noexcept {
    const auto* s = linked_binary_detail::find_scalar(tag);
    return s ? s->size : 0u;
}

Call BinaryPrimitiveRequest::binding() const {
    const auto* scalar = linked_binary_detail::find_scalar(tag);
    if (!scalar) throw metadata::ParseError{3, 0, "invalid binary primitive scalar"};
    Call bound{};
    bound.builtin = Builtin::LinkedBinaryPrimitives;
    bound.method = token;
    bound.id = (static_cast<uint32_t>(op) << 16) | (uint32_t{tag} << 8) | (big ? 1u : 0u);
    auto& sig = bound.signature;
    constexpr Type integer{Kind::I32};
    constexpr Type span{Kind::ByteSpan};
    constexpr Type read_only{Kind::ReadOnlyByteSpan};
    switch (op) {
    case Op::Reverse:
        sig = {{scalar->kind}, {{scalar->kind}}, false};
        break;
    case Op::Read:
        sig = {{scalar->kind}, {read_only}, false};
        break;
    case Op::TryRead:
        sig = {integer, {read_only, scalar->output_address()}, false};
        break;
    case Op::Write:
        sig = {{}, {span, {scalar->kind}}, false};
        break;
    case Op::TryWrite:
        sig = {integer, {span, {scalar->kind}}, false};
        break;
    }
    return bound;
}

bool BinaryPrimitiveRequest::parse(const Module& source, uint32_t token, BinaryPrimitiveRequest& request) {
    const auto& t = source.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    const auto owner = parent >> 3;
    if ((parent & 7u) != 1 || !owner || owner > t.count(1) ||
        t.string(t.get(1, owner, 1)) != "BinaryPrimitives" ||
        t.string(t.get(1, owner, 2)) != "System.Buffers.Binary") return false;
    const auto scope = t.get(1, owner, 0);
    if ((scope & 3u) != 2 || !(scope >> 2) || (scope >> 2) > t.count(35)) return false;
    const auto asm_id = metadata::read_assembly_ref(source.pe, t, scope >> 2);
    constexpr std::string_view memory_id =
        "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    const bool is_core = asm_id == linked_core_identity;
    if (asm_id != memory_id && !is_core) return false;

    auto name = t.string(t.get(10, row, 1));
    const auto sig_blob = t.blob(t.get(10, row, 2));
    if (name == "ReverseEndianness") {
        for (const auto& scalar : linked_binary_detail::scalars) {
            if (!scalar.integer_type()) continue;
            BinaryPrimitiveRequest cand{token, Op::Reverse, scalar.tag, false, is_core};
            if (linked_binary_detail::match_entry_signature(Shape(source, sig_blob), false, cand)) {
                request = cand;
                return true;
            }
        }
        return false;
    }

    const bool attempt = linked_binary_detail::remove_prefix(name, "Try");
    const bool is_read = linked_binary_detail::remove_prefix(name, "Read");
    if (!is_read && !linked_binary_detail::remove_prefix(name, "Write")) return false;

    for (const auto& scalar : linked_binary_detail::scalars) {
        if (scalar.size == 1) continue;
        auto suffix = name;
        if (!linked_binary_detail::remove_prefix(suffix, scalar.name)) continue;
        const bool big = suffix == "BigEndian";
        if (!big && suffix != "LittleEndian") continue;
        const Op op = is_read ? (attempt ? Op::TryRead : Op::Read)
                              : (attempt ? Op::TryWrite : Op::Write);
        BinaryPrimitiveRequest cand{token, op, scalar.tag, big, is_core};
        if (linked_binary_detail::match_entry_signature(Shape(source, sig_blob), false, cand)) {
            request = cand;
            return true;
        }
        return false;
    }
    return false;
}

struct LinkedBinaryPrimitives::Builder {
    LinkedBinaryPrimitives& graph;
    const Module& core;

    static void check(bool ok, size_t at = 0) {
        if (!ok) throw metadata::ParseError{5, at, "unsupported binary primitive IL"};
    }

    bool named(uint32_t type, std::string_view name, std::string_view space = "System") const {
        return linked_binary_detail::core_named(core, type, name, space);
    }

    const Method& find_entry(uint32_t owner_rid) const {
        const auto& t = core.tables;
        check(owner_rid && owner_rid <= t.count(2));
        const auto end = owner_rid < t.count(2) ? t.get(2, owner_rid + 1, 5) : t.count(6) + 1;
        const auto want = linked_binary_detail::entry_name(graph.request_);
        const Method* found = nullptr;
        for (auto row = t.get(2, owner_rid, 5); row < end; ++row) {
            const auto& m = core.image.methods.at(row - 1);
            if (m.name != want) continue;
            Shape sig(core, {m.signature_offset, m.signature_size});
            if (!linked_binary_detail::match_entry_signature(sig, true, graph.request_)) continue;
            const bool no_inline_single =
                graph.request_.op == BinaryPrimitiveRequest::Op::TryRead && graph.request_.tag == 12;
            check(!found && m.type == "System.Buffers.Binary.BinaryPrimitives" && m.flags == 0x96 &&
                  m.impl_flags == (no_inline_single ? 0u : 0x100u));
            found = &m;
        }
        check(found != nullptr);
        return *found;
    }

    const Method& find_span_length(uint32_t owner_token, bool readonly) const {
        const auto& t = core.tables;
        const auto rid = owner_token & 0xffffffu;
        check(owner_token >> 24 == 2 && rid && rid <= t.count(2));
        const auto end = rid < t.count(2) ? t.get(2, rid + 1, 5) : t.count(6) + 1;
        const Method* found = nullptr;
        for (auto row = t.get(2, rid, 5); row < end; ++row) {
            const auto& m = core.image.methods.at(row - 1);
            if (m.name != "get_Length") continue;
            Shape sig(core, {m.signature_offset, m.signature_size});
            if (!sig.end({0x20, 0, 8})) continue;
            check(!found && m.type == (readonly ? "System.ReadOnlySpan`1" : "System.Span`1") &&
                  m.flags == 0x886 && !m.impl_flags);
            found = &m;
        }
        check(found != nullptr);
        return *found;
    }

    bool span_spec(uint32_t token, uint8_t expected_arg, bool expect_var, uint32_t& owner, bool& readonly) const {
        const auto& t = core.tables;
        const auto row = token & 0xffffffu;
        if (token >> 24 != 27 || !row || row > t.count(27)) return false;
        Shape sig(core, t.blob(t.get(27, row, 0)));
        if (!sig.take({0x15, 0x11}) || !sig.type_def(owner)) return false;
        readonly = named(owner, "ReadOnlySpan`1");
        if (!readonly && !named(owner, "Span`1")) return false;
        return expect_var ? sig.end({1, expected_arg, 0}) : sig.end({1, expected_arg});
    }

    Edge field_def(const Method& caller, const Instruction& ins) const {
        const auto& t = core.tables;
        const auto row = ins.operand & 0xffffffu;
        check(ins.operand >> 24 == 4 && row && row <= t.count(4), ins.il);
        const auto owner = core.owners.at(ins.operand);
        const auto flags = t.get(4, row, 0);
        const auto name = t.string(t.get(4, row, 1));
        Shape sig(core, t.blob(t.get(4, row, 2)));
        if (ins.op == 0x7e) {
            check(caller.type == "System.Buffers.Binary.BinaryPrimitives" &&
                  named(owner, "BitConverter") && name == "IsLittleEndian" &&
                  flags == 0x36 && sig.end({6, 2}), ins.il);
            return {Action::LittleEndian};
        }
        if (named(owner, "Half") && name == "_value" && flags == 0x23 && sig.end({6, 7})) {
            check((ins.op == 0x7b && caller.type == "System.BitConverter" && caller.name == "HalfToInt16Bits") ||
                  (ins.op == 0x7d && caller.type == "System.Half" && caller.name == ".ctor"), ins.il);
            return {Action::HalfValue};
        }
        if ((named(owner, "Int128") || named(owner, "UInt128")) && flags == 0x21 && sig.end({6, 0x0b}) &&
            owner == core.owners.at(caller.token)) {
            if (name == "_lower") {
                check((ins.op == 0x7b && caller.name == "get_Lower") ||
                      (ins.op == 0x7d && caller.name == ".ctor"), ins.il);
                return {Action::WideLower};
            }
            if (name == "_upper") {
                check((ins.op == 0x7b && caller.name == "get_Upper") ||
                      (ins.op == 0x7d && caller.name == ".ctor"), ins.il);
                return {Action::WideUpper};
            }
        }
        check(false, ins.il);
        return {};
    }

    Edge member_ref(const Method& caller, const Instruction& ins) {
        const auto& t = core.tables;
        const auto row = ins.operand & 0xffffffu;
        check(ins.operand >> 24 == 10 && row && row <= t.count(10), ins.il);
        const auto parent = t.get(10, row, 0);
        const auto name = t.string(t.get(10, row, 1));
        Shape sig(core, t.blob(t.get(10, row, 2)));
        check((parent & 7u) == 4, ins.il);
        const uint32_t spec_tok = 0x1b000000u | (parent >> 3);
        uint32_t owner = 0;
        bool readonly = false;
        if (ins.op == 0x7b) {
            if (name == "_length" && sig.end({6, 8}) && span_spec(spec_tok, 0x13, true, owner, readonly) &&
                caller.type == (readonly ? "System.ReadOnlySpan`1" : "System.Span`1") &&
                caller.name == "get_Length") {
                return {Action::SpanLength};
            }
            if (name == "_reference" && sig.end({6, 0x10, 0x13, 0}) &&
                span_spec(spec_tok, 0x1e, true, owner, readonly) &&
                caller.type == "System.Runtime.InteropServices.MemoryMarshal" &&
                caller.name == "GetReference") {
                return {Action::SpanReference};
            }
            check(false, ins.il);
        }
        check(ins.op == 0x28 && name == "get_Length" && sig.end({0x20, 0, 8}) &&
              caller.type == "System.Runtime.InteropServices.MemoryMarshal" &&
              span_spec(spec_tok, 5, false, owner, readonly), ins.il);
        const bool expect_ro = caller.name == "Read" || caller.name == "TryRead";
        check(readonly == expect_ro, ins.il);
        const auto& callee = find_span_length(owner, readonly);
        return {Action::Call, bind(callee, 0), &callee};
    }

    Edge method_spec(const Method& caller, uint8_t caller_elem, const Instruction& ins) {
        const auto& t = core.tables;
        const auto row = ins.operand & 0xffffffu;
        check(ins.op == 0x28 && row && row <= t.count(43), ins.il);
        const auto method = t.get(43, row, 0);
        check(!(method & 1u) && method && (method >> 1) <= core.image.methods.size(), ins.il);
        const auto& m = core.image.methods.at((method >> 1) - 1);
        Shape args(core, t.blob(t.get(43, row, 1)));
        Shape sig(core, {m.signature_offset, m.signature_size});

        if (m.type == "System.Runtime.InteropServices.MemoryMarshal") {
            if (m.name == "Read" || m.name == "TryRead" || m.name == "Write" || m.name == "TryWrite") {
                check(caller.type == "System.Buffers.Binary.BinaryPrimitives" &&
                      m.flags == 0x96 && m.impl_flags == 0x100 && args.take({10, 1}), ins.il);
                const auto elem = linked_binary_detail::parse_core_type_arg_end(args);
                check(elem != 0, ins.il);
                const auto* scalar = linked_binary_detail::find_scalar(elem);
                check(scalar && scalar->size > 1, ins.il);
                if (m.name == "Read") {
                    check(sig.take({0x10, 1, 1, 0x1e, 0}) &&
                          linked_binary_detail::match_byte_span(sig, true, true) && sig.end(), ins.il);
                } else if (m.name == "TryRead") {
                    check(sig.take({0x10, 1, 2, 2}) &&
                          linked_binary_detail::match_byte_span(sig, true, true) &&
                          sig.end({0x10, 0x1e, 0}), ins.il);
                } else {
                    const uint8_t ret = m.name == "TryWrite" ? 2 : 1;
                    check(sig.take({0x10, 1, 2, ret}) &&
                          linked_binary_detail::match_byte_span(sig, true, false) &&
                          sig.end({0x10, 0x1e, 0}), ins.il);
                }
                return {Action::Call, bind(m, elem), &m};
            }
            if (m.name == "GetReference") {
                check(caller.type == "System.Runtime.InteropServices.MemoryMarshal" &&
                      m.flags == 0x96 && !m.impl_flags && args.end({10, 1, 5}), ins.il);
                const bool expect_ro = caller.name == "Read" || caller.name == "TryRead";
                uint32_t span_tok = 0;
                check(sig.take({0x10, 1, 1, 0x10, 0x1e, 0, 0x15, 0x11}) && sig.type_def(span_tok) &&
                      named(span_tok, expect_ro ? "ReadOnlySpan`1" : "Span`1") &&
                      sig.end({1, 0x1e, 0}), ins.il);
                return {Action::Call, bind(m, 5), &m};
            }
        }
        if (m.type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
            m.name == "IsReferenceOrContainsReferences" && m.flags == 0x96 && !m.impl_flags &&
            caller.type == "System.Runtime.InteropServices.MemoryMarshal" && caller_elem != 0 &&
            args.end({10, 1, 0x1e, 0}) && sig.end({0x10, 1, 0, 2})) {
            return {Action::ContainsReferences, 0, &m};
        }
        if (m.type == "System.Runtime.CompilerServices.Unsafe" && m.flags == 0x96 && m.impl_flags == 0x100) {
            if (m.name == "ReadUnaligned" && caller_elem != 0 &&
                (caller.name == "Read" || caller.name == "TryRead") &&
                caller.type == "System.Runtime.InteropServices.MemoryMarshal" &&
                args.end({10, 1, 0x1e, 0}) && sig.end({0x10, 1, 1, 0x1e, 0, 0x10, 5})) {
                return {Action::ReadUnaligned, 0, &m};
            }
            if (m.name == "WriteUnaligned" && caller_elem != 0 &&
                (caller.name == "Write" || caller.name == "TryWrite") &&
                caller.type == "System.Runtime.InteropServices.MemoryMarshal" &&
                args.end({10, 1, 0x1e, 0}) && sig.end({0x10, 1, 2, 1, 0x10, 5, 0x1e, 0})) {
                return {Action::WriteUnaligned, 0, &m};
            }
            if (m.name == "BitCast" && caller.type == "System.BitConverter" &&
                sig.end({0x10, 2, 1, 0x1e, 1, 0x1e, 0})) {
                const bool ok =
                    (caller.name == "SingleToInt32Bits" && args.end({10, 2, 12, 8})) ||
                    (caller.name == "Int32BitsToSingle" && args.end({10, 2, 8, 12})) ||
                    (caller.name == "DoubleToInt64Bits" && args.end({10, 2, 13, 10})) ||
                    (caller.name == "Int64BitsToDouble" && args.end({10, 2, 10, 13}));
                check(ok, ins.il);
                return {Action::BitCast, 0, &m};
            }
        }
        check(false, ins.il);
        return {};
    }

    Edge method_def(const Method& caller, const Instruction& ins) {
        const auto row = ins.operand & 0xffffffu;
        check(ins.operand >> 24 == 6 && row && row <= core.image.methods.size(), ins.il);
        const auto& m = core.image.methods.at(row - 1);
        Shape sig(core, {m.signature_offset, m.signature_size});

        if (m.type == "System.Buffers.Binary.BinaryPrimitives" && m.name == "ReverseEndianness" &&
            ins.op == 0x28 && m.flags == 0x96 && m.impl_flags == 0x100) {
            bool matched = false;
            for (const auto& s : linked_binary_detail::scalars) {
                if (!s.integer_type()) continue;
                auto probe = sig;
                if (probe.take({0, 1}) && linked_binary_detail::match_scalar(probe, true, s) &&
                    linked_binary_detail::match_scalar(probe, true, s) && probe.end()) {
                    matched = true;
                    break;
                }
            }
            check(matched, ins.il);
            return {Action::Call, bind(m, 0), &m};
        }
        if (m.type == "System.Numerics.BitOperations" &&
            (m.name == "RotateLeft" || m.name == "RotateRight") &&
            ins.op == 0x28 && m.flags == 0x96 && m.impl_flags == 0x100 &&
            sig.end({0, 2, 9, 9, 8})) {
            return {Action::Call, bind(m, 0), &m};
        }
        if (m.type == "System.BitConverter" && ins.op == 0x28 && m.flags == 0x96) {
            if (!m.impl_flags &&
                ((m.name == "SingleToInt32Bits" && sig.end({0, 1, 8, 12})) ||
                 (m.name == "Int32BitsToSingle" && sig.end({0, 1, 12, 8})) ||
                 (m.name == "DoubleToInt64Bits" && sig.end({0, 1, 10, 13})) ||
                 (m.name == "Int64BitsToDouble" && sig.end({0, 1, 13, 10})))) {
                return {Action::Call, bind(m, 0), &m};
            }
            if (m.impl_flags == 0x100) {
                uint32_t half_tok = 0;
                if (m.name == "HalfToInt16Bits" && sig.take({0, 1, 6, 0x11}) &&
                    sig.type_def(half_tok) && named(half_tok, "Half") && sig.end()) {
                    return {Action::Call, bind(m, 0), &m};
                }
                auto probe = sig;
                if (m.name == "Int16BitsToHalf" && probe.take({0, 1, 0x11}) &&
                    probe.type_def(half_tok) && named(half_tok, "Half") && probe.end({6})) {
                    return {Action::Call, bind(m, 0), &m};
                }
            }
        }
        if (m.type == "System.Half" && m.name == ".ctor" && ins.op == 0x73 &&
            m.flags == 0x1883 && !m.impl_flags && sig.end({0x20, 1, 1, 7})) {
            return {Action::Construct, bind(m, 0), &m};
        }
        if ((m.type == "System.Int128" || m.type == "System.UInt128") && !m.impl_flags) {
            if (ins.op == 0x28 && (m.name == "get_Lower" || m.name == "get_Upper") &&
                m.flags == 0x883 && sig.end({0x20, 0, 0x0b})) {
                return {Action::Call, bind(m, 0), &m};
            }
            if (ins.op == 0x73 && m.name == ".ctor" && m.flags == 0x1886 &&
                sig.end({0x20, 2, 1, 0x0b, 0x0b})) {
                return {Action::Construct, bind(m, 0), &m};
            }
        }
        if (m.type == "System.ThrowHelper" && ins.op == 0x28 && !m.impl_flags) {
            uint32_t arg_type = 0;
            if (m.name == "ThrowArgumentOutOfRangeException" && m.flags == 0x93 &&
                sig.take({0, 1, 1, 0x11}) && sig.type_def(arg_type) &&
                named(arg_type, "ExceptionArgument") && sig.end()) {
                return {Action::Call, bind(m, 0), &m};
            }
            auto probe = sig;
            if (m.name == "GetArgumentName" && m.flags == 0x91 && caller.type == "System.ThrowHelper" &&
                probe.take({0, 1, 0x0e, 0x11}) && probe.type_def(arg_type) &&
                named(arg_type, "ExceptionArgument") && probe.end()) {
                return {Action::Call, bind(m, 0), &m};
            }
            auto ptr_probe = sig;
            if (m.name == "ThrowInvalidTypeWithPointersNotSupported" && m.flags == 0x93 &&
                caller.type == "System.Runtime.InteropServices.MemoryMarshal" &&
                ptr_probe.take({0, 1, 1, 0x12}) && ptr_probe.type_def(arg_type) &&
                named(arg_type, "Type") && ptr_probe.end()) {
                return {Action::Unreachable, 0, &m};
            }
        }
        if (m.type == "System.Type" && m.name == "GetTypeFromHandle" && ins.op == 0x28 &&
            caller.type == "System.Runtime.InteropServices.MemoryMarshal") {
            return {Action::Unreachable, 0, &m};
        }
        if (m.type == "System.ArgumentOutOfRangeException" && m.name == ".ctor" && ins.op == 0x73 &&
            caller.type == "System.ThrowHelper" && m.flags == 0x1886 && !m.impl_flags &&
            sig.end({0x20, 1, 1, 0x0e})) {
            return {Action::NamedRangeException, 0, &m};
        }
        check(false, ins.il);
        return {};
    }

    size_t bind(const Method& m, uint8_t elem) {
        for (size_t i = 0; i < graph.nodes_.size(); ++i)
            if (graph.nodes_[i].body.method == &m && graph.nodes_[i].element_tag == elem) return i;
        const size_t index = graph.nodes_.size();
        const bool selector = m.type == "System.ThrowHelper" && m.name == "GetArgumentName";
        check(index < 20 && m.il_size && m.il_size <= (selector ? 1024u : 128u) &&
              m.max_stack <= 8 && !m.has_sections);
        graph.nodes_.emplace_back();
        auto& node = graph.nodes_.back();
        node.element_tag = elem;
        auto& body = node.body;
        body.method = &m;
        body.owner = core.owners.at(m.token);
        body.origin = &core.image;
        graph.bytes_ += m.il_size;

        const auto& t = core.tables;
        if (m.local_signature) {
            check(m.type == "System.Buffers.Binary.BinaryPrimitives" && m.local_count == 1 &&
                  m.local_signature >> 24 == 17);
            Shape locals(core, t.blob(t.get(17, m.local_signature & 0xffffffu, 0)));
            check(locals.take({7, 1}));
            const auto local_tag = linked_binary_detail::parse_core_type_arg_end(locals);
            check(local_tag != 0);
        }

        decode(core, body);
        node.edges.resize(body.code.size());
        const bool marshal = m.type == "System.Runtime.InteropServices.MemoryMarshal" &&
                             (m.name == "Read" || m.name == "TryRead" || m.name == "Write" || m.name == "TryWrite");
        const auto is_type_var0 = [&](uint32_t tok) {
            const auto rid = tok & 0xffffffu;
            return tok >> 24 == 27 && rid && rid <= t.count(27) &&
                   Shape(core, t.blob(t.get(27, rid, 0))).end({0x1e, 0});
        };

        for (size_t i = 0; i < body.code.size(); ++i) {
            const auto& ins = body.code[i];
            auto& edge = node.edges[i];
            check(!ins.constraint && !ins.is_volatile && !ins.alignment && !ins.read_only && !ins.tail, ins.il);
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: case 0x0f:
            case 0x16: case 0x17: case 0x1e: case 0x1f: case 0x20:
            case 0x26: case 0x2a:
            case 0x58: case 0x59: case 0x5f: case 0x60: case 0x62: case 0x63: case 0x64:
            case 0x68: case 0x6a: case 0x6d: case 0x6e: case 0xd1: case 0xd3: case 0xe0:
            case 0x7a:
                break;
            case 0x06: case 0x0a: case 0x12:
                check(ins.operand < m.local_count, ins.il);
                break;
            case 0x53: case 0x54: case 0x55: case 0x56: case 0x57: case 0xdf:
                check(m.type == "System.Buffers.Binary.BinaryPrimitives", ins.il);
                break;
            case 0x2c: case 0x2d: case 0x31: case 0x36:
                check(ins.target > i && ins.target < body.code.size(), ins.il);
                break;
            case 0x38:
                check(selector && ins.target > i && ins.target < body.code.size(), ins.il);
                break;
            case 0x45:
                check(selector && !ins.targets.empty(), ins.il);
                for (const auto target : ins.targets) check(target > i && target < body.code.size(), ins.il);
                break;
            case 0x72:
                check(selector, ins.il);
                metadata::UserStringHeap(core.pe).payload(ins.operand, m.il_offset + ins.il + 1, 1024);
                break;
            case 0x71: case 0xfe15: case 0xfe1c:
                check(marshal && elem != 0 && is_type_var0(ins.operand), ins.il);
                break;
            case 0xd0:
                check(marshal && is_type_var0(ins.operand), ins.il);
                edge.action = Action::Unreachable;
                break;
            case 0x81:
                if (marshal) {
                    check(elem != 0 && is_type_var0(ins.operand), ins.il);
                } else {
                    check(m.type == "System.Buffers.Binary.BinaryPrimitives" &&
                          (named(ins.operand, "Half") || named(ins.operand, "Int128") ||
                           named(ins.operand, "UInt128")), ins.il);
                }
                break;
            case 0x7b: case 0x7d: case 0x7e:
                if (ins.operand >> 24 == 4) edge = field_def(m, ins);
                else edge = member_ref(m, ins);
                break;
            case 0x28: case 0x73:
                if (ins.operand >> 24 == 6) edge = method_def(m, ins);
                else if (ins.operand >> 24 == 10) edge = member_ref(m, ins);
                else edge = method_spec(m, elem, ins);
                break;
            default:
                check(false, ins.il);
            }
        }
        return index;
    }
};

LinkedBinaryPrimitives::LinkedBinaryPrimitives(const Module& core, uint32_t owner_rid,
                                               const BinaryPrimitiveRequest& request)
    : request_(request) {
    // Only the pinned .NET 10.0.14 CoreLib has been audited for these IL graphs.
    constexpr std::string_view digest = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
    constexpr char digits[] = "0123456789abcdef";
    size_t pos = 0;
    for (const auto byte : core.image.sha256)
        Builder::check(digest[pos++] == digits[byte >> 4] && digest[pos++] == digits[byte & 15]);
    Builder::check(linked_binary_detail::find_scalar(request.tag) != nullptr);
    nodes_.reserve(20);
    Builder builder{*this, core};
    builder.bind(builder.find_entry(owner_rid), 0);
}

Call LinkedBinaryPrimitives::call(uint32_t token) const {
    auto copy = request_;
    copy.token = token;
    return copy.binding();
}

}  // namespace novaclr::vm::typed

#include "vm/typed/linked_binary_run.inc"
