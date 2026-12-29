#ifndef NOVACLR_VM_TYPED_BYTE_SEQUENCE_H
#define NOVACLR_VM_TYPED_BYTE_SEQUENCE_H

#include "vm/typed/bind_extension.h"

#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::vm::typed::byte_sequence {

inline constexpr Type sequence{Kind::BufferCursor, 0};
inline constexpr Type reader{Kind::BufferCursor, 1};
inline constexpr Type position{Kind::BufferCursor, 2};
inline constexpr Type iterator{Kind::BufferCursor, 3};
inline constexpr auto identity = "System.Memory, Version=10.0.0.0, Culture=neutral, "
                                 "PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";

inline Type owner(const Module& module, uint32_t token) {
    if ((token >> 24) != 1) return {};
    const auto row = token & 0xffffff;
    if (assembly_type_ref(module, row, "ReadOnlySequence`1", "System.Buffers", identity)) return sequence;
    if (assembly_type_ref(module, row, "SequenceReader`1", "System.Buffers", identity)) return reader;
    if (assembly_type_ref(module, row, "SequencePosition", "System", identity)) return position;
    const auto& tables = module.tables;
    if (!row || row > tables.count(1)) return {};
    const auto scope = tables.get(1, row, 0);
    if ((scope & 3u) == 3 && tables.string(tables.get(1, row, 1)) == "Enumerator" &&
        tables.string(tables.get(1, row, 2)).empty() &&
        assembly_type_ref(module, scope >> 2, "ReadOnlySequence`1", "System.Buffers", identity)) return iterator;
    return {};
}

enum class Op : uint32_t {
    Construct, Length, First, FirstSpan, Single, Empty, Start, End, Offset, Position, Slice,
    Enumerate, MoveNext, Current, TryGet, Equal, Integer, Sequence, UnreadSequence, CurrentSpan,
    CurrentIndex, UnreadSpan, Consumed, Remaining, AtEnd, CurrentPosition, Advance, Rewind, Finish,
    AdvancePast, AdvanceAny, Next, Find, FindAny, Copy, Peek, Read, Exact, ReadTo, ReadAny,
    Big, Little, ToArray, CopyAll
};

struct Entry {
    Type receiver;
    std::string_view name;
    Op op;
    std::string_view signature;
};

// Signature starts with the result. Uppercase letters are values, lowercase
// letters are managed byrefs. Generic operands are always !0 = Byte.
inline constexpr Entry entries[] = {
    {sequence, ".ctor", Op::Construct, "VA"},
    {sequence, ".ctor", Op::Construct, "VAII"},
    {sequence, ".ctor", Op::Construct, "VM"},
    {sequence, "get_Length", Op::Length, "L"},
    {sequence, "get_First", Op::First, "M"},
    {sequence, "get_FirstSpan", Op::FirstSpan, "X"},
    {sequence, "get_IsSingleSegment", Op::Single, "B"},
    {sequence, "get_IsEmpty", Op::Empty, "B"},
    {sequence, "get_Start", Op::Start, "P"},
    {sequence, "get_End", Op::End, "P"},
    {sequence, "GetOffset", Op::Offset, "LP"},
    {sequence, "GetPosition", Op::Position, "PL"},
    {sequence, "GetPosition", Op::Position, "PLP"},
    {sequence, "Slice", Op::Slice, "SL"},
    {sequence, "Slice", Op::Slice, "SP"},
    {sequence, "Slice", Op::Slice, "SII"},
    {sequence, "Slice", Op::Slice, "SIP"},
    {sequence, "Slice", Op::Slice, "SLL"},
    {sequence, "Slice", Op::Slice, "SLP"},
    {sequence, "Slice", Op::Slice, "SPI"},
    {sequence, "Slice", Op::Slice, "SPL"},
    {sequence, "Slice", Op::Slice, "SPP"},
    {sequence, "GetEnumerator", Op::Enumerate, "E"},
    {sequence, "TryGet", Op::TryGet, "BpmB"},
    {position, "Equals", Op::Equal, "BP"},
    {position, "GetInteger", Op::Integer, "I"},
    {iterator, ".ctor", Op::Construct, "Vs"},
    {iterator, "MoveNext", Op::MoveNext, "B"},
    {iterator, "get_Current", Op::Current, "M"},
    {reader, ".ctor", Op::Construct, "VS"},
    {reader, "get_Sequence", Op::Sequence, "S"},
    {reader, "get_UnreadSequence", Op::UnreadSequence, "S"},
    {reader, "get_CurrentSpan", Op::CurrentSpan, "X"},
    {reader, "get_CurrentSpanIndex", Op::CurrentIndex, "I"},
    {reader, "get_UnreadSpan", Op::UnreadSpan, "X"},
    {reader, "get_Consumed", Op::Consumed, "L"},
    {reader, "get_Remaining", Op::Remaining, "L"},
    {reader, "get_Length", Op::Length, "L"},
    {reader, "get_End", Op::AtEnd, "B"},
    {reader, "get_Position", Op::CurrentPosition, "P"},
    {reader, "Advance", Op::Advance, "VL"},
    {reader, "Rewind", Op::Rewind, "VL"},
    {reader, "AdvanceToEnd", Op::Finish, "V"},
    {reader, "AdvancePast", Op::AdvancePast, "LT"},
    {reader, "AdvancePastAny", Op::AdvanceAny, "LX"},
    {reader, "AdvancePastAny", Op::AdvanceAny, "LTT"},
    {reader, "AdvancePastAny", Op::AdvanceAny, "LTTT"},
    {reader, "AdvancePastAny", Op::AdvanceAny, "LTTTT"},
    {reader, "IsNext", Op::Next, "BTB"},
    {reader, "IsNext", Op::Next, "BXB"},
    {reader, "TryAdvanceTo", Op::Find, "BTB"},
    {reader, "TryAdvanceToAny", Op::FindAny, "BXB"},
    {reader, "TryCopyTo", Op::Copy, "BW"},
    {reader, "TryPeek", Op::Peek, "Bt"},
    {reader, "TryPeek", Op::Peek, "BLt"},
    {reader, "TryRead", Op::Read, "Bt"},
    {reader, "TryReadExact", Op::Exact, "BIs"},
    {reader, "TryReadTo", Op::ReadTo, "BsTB"},
    {reader, "TryReadTo", Op::ReadTo, "BsXB"},
    {reader, "TryReadTo", Op::ReadTo, "BxTB"},
    {reader, "TryReadTo", Op::ReadTo, "BxXB"},
    {reader, "TryReadTo", Op::ReadTo, "BsTTB"},
    {reader, "TryReadTo", Op::ReadTo, "BxTTB"},
    {reader, "TryReadToAny", Op::ReadAny, "BsXB"},
    {reader, "TryReadToAny", Op::ReadAny, "BxXB"}
};

inline bool read_generic(Shape& sig, Type type, uint8_t variable) {
    uint32_t token = 0;
    if (!sig.take({0x15, 0x11}) || !sig.type_ref(token) || owner(sig.module(), token) != type) return false;
    return variable ? sig.take({1, variable, 0}) : sig.take({1, 5});
}

inline bool part(Shape& sig, char code, Type& output) {
    const bool byref = code >= 'a' && code <= 'z';
    if (byref && !sig.take({0x10})) return false;
    const char key = byref ? static_cast<char>(code - 'a' + 'A') : code;
    switch (key) {
    case 'V': output = {}; return sig.take({1});
    case 'B': output = {Kind::I32}; return sig.take({2});
    case 'I': output = {Kind::I32}; return sig.take({8});
    case 'L': output = {Kind::I64}; return sig.take({10});
    case 'A': output = {Kind::ByteArray}; return sig.take({0x1d, 0x13, 0});
    case 'T': output = byref ? Type{Kind::ByRef, 5} : Type{Kind::I32}; return sig.take({0x13, 0});
    case 'P': {
        output = byref ? Type{Kind::BufferCursorAddress, position.token} : position;
        uint32_t token = 0;
        return sig.take({0x11}) && sig.type_ref(token) && owner(sig.module(), token) == position;
    }
    case 'S':
    case 'E': {
        const auto type = key == 'S' ? sequence : iterator;
        output = byref ? Type{Kind::BufferCursorAddress, type.token} : type;
        return read_generic(sig, type, 0x13);
    }
    case 'M':
        output = {byref ? Kind::ReadOnlyByteMemoryAddress : Kind::ReadOnlyByteMemory};
        return sig.take({0x15, 0x11}) && sig.runtime("ReadOnlyMemory`1") && sig.take({1, 0x13, 0});
    case 'X':
    case 'W':
        output = byref ? Type{Kind::ByteSpanAddress, static_cast<uint32_t>(Kind::ReadOnlyByteSpan)}
                       : Type{key == 'X' ? Kind::ReadOnlyByteSpan : Kind::ByteSpan};
        return sig.take({0x15, 0x11}) && sig.runtime(key == 'X' ? "ReadOnlySpan`1" : "Span`1") &&
               sig.take({1, 0x13, 0});
    default: return false;
    }
}

inline bool bind(const BindingRequest& req, Call& result) {
    if (req.int_comparer || req.forwarding_exception) return false;
    const auto row = req.parent >> 3;
    const auto& module = req.module;
    auto sig = req.shape;
    const auto name = req.name;
    if (req.instantiated) {
        if ((req.parent & 7u) != 1 || req.method_arity != 1 || req.method_argument_tag != 5 ||
            (name != "CopyTo" && name != "ToArray") ||
            !assembly_type_ref(module, row, "BuffersExtensions", "System.Buffers", identity)) return false;
        const Type input{Kind::BufferCursorAddress, sequence.token};
        if (name == "CopyTo") {
            if (!sig.take({0x10, 1, 2, 1, 0x10}) || !read_generic(sig, sequence, 0x1e) ||
                !sig.take({0x15, 0x11}) || !sig.runtime("Span`1") || !sig.end({1, 0x1e, 0})) return false;
            result = {{{}, {input, {Kind::ByteSpan}}, false}, {}, req.token,
                      Builtin::ByteSequence, static_cast<uint32_t>(Op::CopyAll)};
        } else {
            if (!sig.take({0x10, 1, 1, 0x1d, 0x1e, 0, 0x10}) || !read_generic(sig, sequence, 0x1e) ||
                !sig.end()) return false;
            result = {{{Kind::ByteArray}, {input}, false}, {}, req.token,
                      Builtin::ByteSequence, static_cast<uint32_t>(Op::ToArray)};
        }
        return true;
    }
    Type receiver;
    if ((req.parent & 7u) == 1) {
        if (name == "TryReadBigEndian" || name == "TryReadLittleEndian") {
            if (!assembly_type_ref(module, row, "SequenceReaderExtensions", "System.Buffers", identity) ||
                !sig.take({0, 2, 2, 0x10}) || !read_generic(sig, reader, 0) || !sig.take({0x10})) return false;
            const uint32_t width = sig.end({6}) ? 2 : sig.end({8}) ? 4 : sig.end({10}) ? 8 : 0;
            if (!width) return false;
            const auto op = name == "TryReadBigEndian" ? Op::Big : Op::Little;
            const Type target{width == 8 ? Kind::NativeAddress : Kind::ByRef, width == 2 ? 6u : 0u};
            result = {{{Kind::I32}, {{Kind::BufferCursorAddress, reader.token}, target}, false},
                      {}, req.token, Builtin::ByteSequence, static_cast<uint32_t>(op) | (width << 8)};
            return true;
        }
        if (owner(module, 0x01000000u | row) != position) return false;
        receiver = position;
    } else {
        if ((req.parent & 7u) != 4 || !row || row > module.tables.count(27)) return false;
        Shape parent(module, module.tables.blob(module.tables.get(27, row, 0)));
        uint32_t token = 0;
        if (!parent.take({0x15, 0x11}) || !parent.type_ref(token) || !parent.end({1, 5})) return false;
        receiver = owner(module, token);
        if (receiver != sequence && receiver != reader && receiver != iterator) return false;
    }
    for (const auto& entry : entries) {
        if (receiver != entry.receiver || name != entry.name) continue;
        auto cursor = sig;
        if (!cursor.take({0x20, static_cast<uint8_t>(entry.signature.size() - 1)})) continue;
        std::vector<Type> args;
        Type output;
        if (!part(cursor, entry.signature[0], output)) continue;
        for (size_t i = 1; i < entry.signature.size(); ++i) {
            Type input;
            if (!part(cursor, entry.signature[i], input)) break;
            args.push_back(input);
        }
        if (args.size() + 1 != entry.signature.size() || !cursor.end()) continue;
        result = {{output, std::move(args), true}, receiver, req.token, Builtin::ByteSequence,
                  static_cast<uint32_t>(entry.op)};
        return true;
    }
    return false;
}

}  // namespace novaclr::vm::typed::byte_sequence

#endif
