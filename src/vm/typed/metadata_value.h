#ifndef NOVACLR_VM_TYPED_METADATA_VALUE_H
#define NOVACLR_VM_TYPED_METADATA_VALUE_H

#include "vm/typed/metadata_handle.h"
#include "vm/typed/numbers.h"
#include "vm/typed/storage.h"

#include <string>

namespace novaclr::vm::typed::metadata_handle {

// Concrete values store their own 32-bit payload. Handle has a separate
// discriminator byte because the payload may contain a full heap offset.
// Boxed values add the declared type tag in the remaining high bits.
constexpr uint32_t row_mask = 0x00ffffffu, offset_mask = 0x1fffffffu, virtual_bit = 0x80000000u;
constexpr uint64_t payload_mask = 0xffffffffffull;
constexpr uint64_t box(uint32_t type, uint64_t payload) {
    return (uint64_t{type} << 40) | (payload & payload_mask);
}
constexpr uint64_t general(uint32_t kind, uint32_t id) {
    return (uint64_t{kind} << 32) | id;
}
constexpr uint32_t high(uint64_t raw) { return static_cast<uint32_t>(raw >> 32); }
constexpr uint32_t low(uint64_t raw) { return static_cast<uint32_t>(raw); }

constexpr uint32_t kind_of(uint32_t type) {
    type &= 0x7fu;
    return (type & 0x7cu) == string ? string : type;
}
constexpr uint32_t hash(uint32_t tag, uint64_t raw) {
    return tag == handle ? (high(raw) << 24) ^ low(raw) : low(raw);
}
constexpr bool nil(uint32_t tag, uint64_t raw) {
    if (tag == handle) return !low(raw) && !(high(raw) & 0x80u);
    if (tag == entity) return !(low(raw) & (row_mask | virtual_bit));
    if (tag == string) return !(low(raw) & (offset_mask | virtual_bit));
    return !low(raw);
}

inline uint64_t convert(uint32_t from, uint32_t to, uint64_t raw) {
    const auto data = low(raw);
    if (from == document_name) return data;
    if (to == document_name) {
        if (data & virtual_bit) throw StorageError{6, "System.InvalidCastException"};
        return data;
    }
    if (to == handle) {
        if (from == entity) return general(data >> 24, data & row_mask);
        if (from == string)
            return general(string | ((data >> 29) & 3u) | ((data >> 24) & 0x80u), data & offset_mask);
        if (from == blob) return general(blob | ((data >> 24) & 0x80u), data & offset_mask);
        if (from == 0x23) return general(from | ((data >> 24) & 0x80u), data & row_mask);
        return general(from, data);
    }
    if (to == entity) {
        if (from == handle) {
            if ((high(raw) & 0x7fu) >= user_string) throw StorageError{6, "System.InvalidCastException"};
            return (high(raw) << 24) | data;
        }
        return (from << 24) | data;
    }
    const auto source = from == handle ? high(raw) : data >> 24;
    if (kind_of(source) != to ||
        ((source & 0x80u) && to != 0x23 && to != string && to != blob))
        throw StorageError{6, "System.InvalidCastException"};
    if (to == string) return data | ((source & 3u) << 29) | ((source & 0x80u) << 24);
    if (to == blob) return data | ((source & 0x80u) << 24);
    if (to == 0x23) return (data & row_mask) | ((source & 0x80u) << 24);
    if (to < user_string) return data & row_mask;
    return data;
}

inline uint32_t offset(uint32_t type, uint64_t raw) {
    if (type == handle) {
        if ((high(raw) & 0x7fu) < user_string) throw StorageError{6, "System.ArgumentException"};
        return high(raw) & 0x80u ? UINT32_MAX : low(raw);
    }
    if (type == blob || type == string) {
        if (low(raw) & virtual_bit) return UINT32_MAX;
        if (type == string) return low(raw) & offset_mask;
    }
    return low(raw);
}

inline uint32_t encode(const Coded& layout, uint32_t token) {
    for (uint32_t tag = 0; tag < layout.size; ++tag) {
        if (layout.tags[tag] == ((token >> 24) & 0x7fu))
            return ((token & row_mask) << layout.shift) | tag;
    }
    throw StorageError{6, "System.ArgumentException"};
}

constexpr bool index_for(Op operation, uint32_t kind, uint32_t& result) {
    result = 0;
    if (operation == Op::TryTable) {
        // Reserved Enc and portable-PDB gaps do not designate a table.
        if (!(kind <= 32 || kind == 35 || (kind >= 38 && kind <= 44) || (kind >= 48 && kind <= 55)))
            return false;
        result = kind;
        return true;
    }
    switch (kind) {
    case user_string: return true;
    case string: case name_space: result = 1; return true;
    case blob: result = 2; return true;
    case guid: result = 3; return true;
    default: return false;
    }
}

// Method headers use calling convention values 0..5 and 9. All other
// low nibbles represent the signature kind, even if the kind is unknown.
constexpr uint32_t signature_kind(uint32_t raw) {
    const auto kind = raw & 15u;
    return kind <= 5 || kind == 9 ? 0u : kind;
}

inline std::string format_header(uint32_t raw) {
    constexpr const char* names[] = {
        "Method,Default", "Method,CDecl", "Method,StdCall", "Method,ThisCall", "Method,FastCall",
        "Method,VarArgs", "Field", "LocalVariables", "Property", "Method,Unmanaged", "MethodSpecification"
    };
    const auto code = raw & 15u;
    std::string text = code < std::size(names) ? names[code] : std::to_string(code);
    if (raw & 0x80u) return text + "," + std::to_string(raw & 0xf0u);
    if (raw & 0x10u) text += ",Generic";
    if (raw & 0x20u) text += raw & 0x10u ? ", Instance" : ",Instance";
    if (raw & 0x40u) text += raw & 0x30u ? ", ExplicitThis" : ",ExplicitThis";
    return text;
}

inline Number invoke(const Call& call, uint64_t self, uint64_t a, uint64_t b, const Storage& storage) {
    const auto op = static_cast<Op>(call.id);
    const auto out = call.signature.result;
    const auto input = call.signature.parameters.empty() ? unknown : call.signature.parameters.front().token;
    const auto tag = call.owner.token;
    const auto raw = low(a);
    if (call.owner == comparer && !self) throw StorageError{6, "System.NullReferenceException"};
    switch (op) {
    case Op::Create:
        return {out.kind, out.token <= user_string ? raw & row_mask : raw};
    case Op::Parse: {
        const auto type = (raw >> 24) & 0x7fu;
        if (type > user_string || (out.token == entity && type == user_string))
            throw StorageError{6, "System.ArgumentException"};
        return {out.kind, out.token == entity ? raw : general(raw >> 24, raw & row_mask)};
    }
    case Op::Pair: {
        const auto token = (raw << 24) | low(b);
        if (((token >> 24) & 0x7fu) > user_string)
            throw StorageError{6, "System.ArgumentOutOfRangeException"};
        return {out.kind, token};
    }
    case Op::Convert: return {out.kind, convert(input, out.token, a)};
    case Op::DebugMapping: return {out.kind, self};
    case Op::Row: return {out.kind, raw & virtual_bit ? UINT32_MAX : raw & row_mask};
    case Op::ToToken:
        if (input == entity) return {out.kind, raw & virtual_bit ? 0u : raw};
        if ((high(a) & 0x7fu) > user_string) throw StorageError{6, "System.ArgumentException"};
        return {out.kind, high(a) & 0x80u ? 0u : (high(a) << 24) | raw};
    case Op::Offset: return {out.kind, offset(input, a)};
    case Op::RawValue: return {out.kind, self};
    case Op::HeaderKind: return {out.kind, signature_kind(low(self))};
    case Op::HeaderAttributes: return {out.kind, self & 0xf0u};
    case Op::CallingConvention: return {out.kind, signature_kind(low(self)) ? 0u : self & 15u};
    case Op::Instance: return {out.kind, (self >> 5) & 1u};
    case Op::ExplicitThis: return {out.kind, (self >> 6) & 1u};
    case Op::Generic: return {out.kind, (self >> 4) & 1u};
    case Op::Nil: return {out.kind, nil(tag, self)};
    case Op::KindOf: return {out.kind, kind_of(tag == handle ? high(self) : low(self) >> 24)};
    case Op::Id: return {out.kind, self};
    case Op::Hash: return {out.kind, hash(tag, self)};
    case Op::ObjectEqual:
        return {out.kind, storage.boxed(raw, Kind::MetadataValue) &&
                          storage.unbox_i64(raw, Kind::MetadataValue) == box(tag, self)};
    case Op::Equal: return {out.kind, call.signature.instance ? self == a : a == b};
    case Op::Unequal: return {out.kind, a != b};
    case Op::DefaultComparer: return {out.kind, 1};
    case Op::Compare: return {out.kind, a == b ? 0u : a < b ? UINT32_MAX : 1u};
    case Op::ComparerHash: return {out.kind, hash(input, a)};
    case Op::ComparerEqual: return {out.kind, a == b};
    default: {
        const auto index = call.id - static_cast<uint32_t>(Op::CodedBase);
        if (index >= std::size(coded)) throw StorageError{3, "invalid metadata handle operation"};
        return {out.kind, encode(coded[index], raw)};
    }
    }
}
}  // namespace novaclr::vm::typed::metadata_handle
#endif
