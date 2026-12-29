#ifndef NOVACLR_VM_TYPED_SYMBOL_VALUE_H
#define NOVACLR_VM_TYPED_SYMBOL_VALUE_H

#include "vm/typed/symbol_bind.h"
#include "vm/typed/binary.h"
#include "vm/typed/char_span.h"
#include "vm/typed/decimal_value.h"
#include "vm/typed/guid_value.h"
#include "vm/typed/segment.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <vector>

namespace novaclr::vm::typed::symbols {

using Buffer = std::vector<uint8_t>;
constexpr uint32_t limit = 16u * 1024u * 1024u;
constexpr uint32_t low(uint64_t v) { return static_cast<uint32_t>(v); }
constexpr uint32_t high(uint64_t v) { return static_cast<uint32_t>(v >> 32); }
constexpr uint64_t pair(uint32_t id, uint32_t position) { return id | (uint64_t{position} << 32); }

[[noreturn]] inline void range_error() { throw StorageError{6, "System.ArgumentOutOfRangeException"}; }
[[noreturn]] inline void null_error() { throw StorageError{6, "System.ArgumentNullException"}; }
[[noreturn]] inline void invalid() { throw StorageError{6, "System.InvalidOperationException"}; }
[[noreturn]] inline void exhausted() { throw StorageError{7, "blob storage limit"}; }

inline void check_slice(uint32_t size, uint32_t start, uint32_t count) {
    if (start > size || count > size - start) range_error();
}

inline void write_word(Buffer& output, uint64_t data, unsigned size, bool big = false) {
    for (unsigned i = 0; i < size; ++i) {
        const auto shift = big ? size - 1 - i : i;
        output.push_back(static_cast<uint8_t>(data >> (8u * shift)));
    }
}

// ECMA-335 II.23.2: signed values rotate the sign bit to the low bit.
// A negative value may require a longer form even when the payload is small.
inline void compressed(Buffer& output, uint32_t n, bool sign = false) {
    uint32_t width;
    if (sign) {
        if (n + 64u < 128u) width = 1;
        else if (n + 8192u < 16384u) width = 2;
        else if (n + 0x10000000u < 0x20000000u) width = 4;
        else range_error();
        const uint32_t mask = width == 1 ? 0x7fu : width == 2 ? 0x3fffu : 0x1fffffffu;
        n = ((n << 1) | (n >> 31)) & mask;
    } else {
        if (n > 0x1fffffffu) range_error();
        width = n < 128 ? 1u : n < 16384 ? 2u : 4u;
    }
    const auto prefix = width == 1 ? 0u : width == 2 ? 0x8000u : 0xc0000000u;
    write_word(output, n | prefix, width, true);
}

inline void utf8(Buffer& output, std::u16string_view input, bool preserve) {
    if (input.size() > limit / 3) exhausted();
    for (size_t i = 0; i < input.size(); ++i) {
        uint32_t c = input[i];
        if (c >= 0xd800 && c < 0xe000) {
            if (c < 0xdc00 && i + 1 < input.size() && input[i+1] >= 0xdc00 && input[i+1] <= 0xdfff) {
                c = 0x10000u + ((c - 0xd800u) << 10) + (input[++i] - 0xdc00u);
            } else if (!preserve) c = 0xfffd;
        }
        if (c <= 0x7f) output.push_back(static_cast<uint8_t>(c));
        else {
            if (c <= 0x7ff) output.push_back(static_cast<uint8_t>(0xc0u | (c >> 6)));
            else {
                if (c <= 0xffff) output.push_back(static_cast<uint8_t>(0xe0u | (c >> 12)));
                else {
                    output.push_back(static_cast<uint8_t>(0xf0u | (c >> 18)));
                    output.push_back(static_cast<uint8_t>(0x80u | ((c >> 12) & 63u)));
                }
                output.push_back(static_cast<uint8_t>(0x80u | ((c >> 6) & 63u)));
            }
            output.push_back(static_cast<uint8_t>(0x80u | (c & 63u)));
        }
    }
}

inline void write_text(Buffer& output, Op op, std::u16string_view input, bool preserve) {
    if (op == Op::Utf8) return utf8(output, input, preserve);
    if (op == Op::Serialized) {
        Buffer bytes;
        utf8(bytes, input, true);
        compressed(output, static_cast<uint32_t>(bytes.size()));
        output.insert(output.end(), bytes.begin(), bytes.end());
        return;
    }
    if (input.size() > (limit - 5) / 2) exhausted();
    if (op == Op::UserString) compressed(output, 2u * static_cast<uint32_t>(input.size()) + 1);
    bool special = false;
    for (const auto c : input) {
        write_word(output, c, 2);
        special |= (c >= 1 && c <= 8) || (c >= 14 && c <= 31) || c == 39 || c == 45 || c >= 127;
    }
    if (op == Op::UserString) output.push_back(special ? 1 : 0);
}

inline void constant(Buffer& output, Number input, Storage& storage, StringPool& strings) {
    const auto id = low(input.bits);
    if (input.kind == Kind::Null || (input.kind == Kind::Object && !id)) {
        write_word(output, 0, 4);
        return;
    }
    if (input.kind == Kind::String) return write_text(output, Op::Utf16, strings.text(id), false);
    if (input.kind == Kind::Object) {
        for (auto kind : {Kind::I8, Kind::U8, Kind::Boolean, Kind::Character, Kind::I16, Kind::U16, Kind::I32, Kind::U32}) {
            if (!storage.boxed(id, kind)) continue;
            const auto size = kind == Kind::I32 || kind == Kind::U32 ? 4u :
                              kind == Kind::Character || kind == Kind::I16 || kind == Kind::U16 ? 2u : 1u;
            write_word(output, static_cast<uint32_t>(storage.unbox(id, kind)), size);
            return;
        }
        for (auto kind : {Kind::I64, Kind::U64, Kind::F32, Kind::F64}) {
            if (!storage.boxed(id, kind)) continue;
            write_word(output, storage.unbox_i64(id, kind), kind == Kind::F32 ? 4u : 8u);
            return;
        }
    }
    throw StorageError{6, "System.ArgumentException"};
}

// A writer copies its cursor by value. Descriptors are immutable, and contain
// only checked IDs into Bytes. Reserved slices alias their builder's storage.
class Blobs final {
    struct Slice { uint32_t id, start, length; };
    struct Builder {
        std::vector<Slice> chunks;
        uint32_t capacity, count;
        bool linked;
    };
    std::vector<Builder> builders_;
    std::vector<Slice> views_;

    uint32_t add_view(Slice part) {
        if (!part.id) return 0;
        if (views_.size() >= 65536) exhausted();
        views_.push_back(part);
        return static_cast<uint32_t>(views_.size());
    }
    Slice view(uint32_t id) const { return id ? views_.at(id - 1) : Slice{}; }
    Builder& get(uint32_t id) {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        return builders_.at(id - 1);
    }
    static Slice reserve(Bytes& bytes, Builder& target, uint32_t length) {
        if (target.linked) invalid();
        if (length > INT32_MAX) range_error();
        if (length > limit - target.count) exhausted();
        auto& chunks = target.chunks;
        if (chunks.empty() || length > bytes.size(chunks.back().id) - chunks.back().length) {
            const auto capacity = std::max(length, target.capacity);
            chunks.push_back({bytes.create(static_cast<int32_t>(capacity)), 0, 0});
        }
        auto& last = chunks.back();
        const Slice result{last.id, last.length, length};
        last.length += length;
        target.count += length;
        return result;
    }
    static void append(Buffer& output, const Bytes& bytes, Slice source) {
        if (source.length > limit - output.size()) exhausted();
        for (uint32_t i = 0; i < source.length; ++i) output.push_back(bytes.read(source.id, source.start + i));
    }
    static Buffer contents(const Bytes& bytes, const Builder& source) {
        if (source.linked) invalid();
        Buffer output;
        output.reserve(source.count);
        for (const auto part : source.chunks) append(output, bytes, part);
        return output;
    }
    static void fill(Bytes& bytes, Slice destination, const Buffer& input) {
        for (uint32_t i = 0; i < destination.length; ++i)
            bytes.write(destination.id, destination.start + i, input[i]);
    }
    static void link(Builder& target, Builder& part, bool prefix) {
        if (target.linked || part.linked || &part == &target) invalid();
        if (part.count > limit - target.count) exhausted();
        auto& chunks = target.chunks;
        chunks.insert(prefix ? chunks.begin() : chunks.end(), part.chunks.begin(), part.chunks.end());
        target.count += part.count;
        part.chunks.clear();
        part.linked = true;
    }
    uint64_t create(const Call& call, const Number* input, Bytes& bytes) {
        const auto a = low(input[0].bits), b = low(input[1].bits), c = low(input[2].bits);
        if (call.owner == builder) {
            if (a > INT32_MAX) range_error();
            if (a > limit || builders_.size() >= 16384) exhausted();
            builders_.push_back({{}, std::max(a, 16u), 0, false});
            return builders_.size();
        }
        if (call.owner.token == Encoder && !a) null_error();
        if (call.owner.token != Writer) return pair(a, b != 0);
        const auto type = call.signature.parameters[0];
        if (type == value(Blob)) return a;
        if (type == integer) {
            if (a > INT32_MAX) throw StorageError{6, "System.OverflowException"};
            return add_view({bytes.create(static_cast<int32_t>(a)), 0, a});
        }
        if (!a) throw StorageError{6, "System.NullReferenceException"};
        const auto size = bytes.size(a);
        if (call.signature.parameters.size() == 1) return add_view({a, 0, size});
        check_slice(size, b, c);
        return add_view({a, b, c});
    }

    Number encode(const Call& call, uint64_t self, uint32_t a, uint32_t b, uint32_t c, Bytes& bytes) {
        const auto op = static_cast<Op>(call.id);
        const auto result = call.signature.result.kind;
        const auto id = low(self);
        if (op == Op::GetBuilder) return {result, id};
        if (op == Op::VarArgs) return {result, high(self)};
        Buffer code;
        bool varargs = false;
        switch (op) {
        case Op::Add: case Op::SignatureStart: break;
        case Op::FieldStart: code.push_back(6); break;
        case Op::PropertyStart: code.push_back(a ? 0x28 : 8); break;
        case Op::MethodStart:
            if (b > 65535) range_error();
            varargs = a == 5;
            code.push_back(static_cast<uint8_t>(a | (b ? 0x10u : 0u) | (c ? 0x20u : 0u)));
            if (b) compressed(code, b);
            break;
        case Op::EncodedType: case Op::Instantiation: case Op::Modifier: {
            const auto table = (a >> 24) & 127u;
            if (table != 1 && table != 2 && !(op == Op::Modifier && table == 27))
                throw StorageError{6, "System.ArgumentException"};
            if (op == Op::Instantiation && (b == 0 || b > 65535)) range_error();
            if (op == Op::Instantiation) code.push_back(0x15);
            const auto is_value = op == Op::Instantiation ? c : b;
            code.push_back(op == Op::Modifier ? (b ? 0x20 : 0x1f) : (is_value ? 0x11 : 0x12));
            const auto tag = table == 2 ? 0u : table == 1 ? 1u : 2u;
            compressed(code, ((a & 0xffffffu) << 2) | tag);
            if (op == Op::Instantiation) compressed(code, b);
            break;
        }
        case Op::ParameterList: compressed(code, a); break;
        case Op::LocalStart: case Op::MethodSpec:
            if (op == Op::MethodSpec && a > 65535) range_error();
            code.push_back(op == Op::LocalStart ? 7 : 10);
            compressed(code, a);
            break;
        case Op::VariableType: case Op::Type:
            if (b) code.push_back(0x45);
            if (a) code.push_back(0x10);
            break;
        case Op::Array: code.push_back(0x1d); break;
        case Op::Pointer: code.push_back(15); break;
        case Op::VoidPointer: code.push_back(15); code.push_back(1); break;
        case Op::GenericMethod: case Op::GenericType:
            if (a > 65535) range_error();
            code.push_back(op == Op::GenericMethod ? 0x1e : 0x13);
            compressed(code, a);
            break;
        case Op::StartVarArgs:
            if (!high(self)) invalid();
            code.push_back(0x41);
            break;
        case Op::Primitive:
            if (!((a >= 2 && a <= 14) || a == 22 || a == 24 || a == 25 || a == 28)) range_error();
            code.push_back(static_cast<uint8_t>(a));
            break;
        default:
            if (call.id <= static_cast<uint32_t>(Op::CodeBase)) throw StorageError{3, "invalid signature encoding"};
            code.push_back(static_cast<uint8_t>(call.id - static_cast<uint32_t>(Op::CodeBase)));
            break;
        }
        if (!code.empty()) fill(bytes, reserve(bytes, get(id), static_cast<uint32_t>(code.size())), code);
        return {result, result == Kind::Void ? 0u : pair(id, varargs)};
    }

public:
    Number invoke(const Call& call, uint64_t& self, const Number* input, Bytes& bytes, Segments& segments,
                  StringPool& strings, Chars& chars, GuidValues& guids, DecimalValues& decimals, Storage& storage) {
        if (ctor(call)) {
            self = create(call, input, bytes);
            return {call.owner.kind, self};
        }
        const auto op = static_cast<Op>(call.id);
        const auto result = call.signature.result.kind;
        const auto a = low(input[0].bits), b = low(input[1].bits), c = low(input[2].bits);
        if (call.owner.token >= Encoder) return encode(call, self, a, b, c, bytes);
        const bool build = call.owner == builder;
        const auto id = low(self);
        auto* current = build ? &get(id) : nullptr;
        const auto part = build ? Slice{} : view(id);
        const auto length = build ? current->count : part.length;
        const auto position = build ? length : high(self);
        if (op == Op::Length) return {result, length};
        if (build && current->linked) invalid();
        Buffer output;
        switch (op) {
        case Op::Offset: return {result, position};
        case Op::SetOffset:
            if (a > length) range_error();
            self = pair(id, a);
            return {};
        case Op::Remaining: return {result, length - position};
        case Op::View: return {result, id};
        case Op::IsDefault: return {result, id == 0};
        case Op::GetBytes:
            if (!part.id) null_error();
            return segments.create({part.id, static_cast<int32_t>(part.start), static_cast<int32_t>(part.length)}, result);
        case Op::Reserve: return {result, add_view(reserve(bytes, *current, a))};
        case Op::Clear:
            if (build) {
                if (!current->chunks.empty()) {
                    current->chunks.resize(1);
                    current->chunks.front().length = 0;
                }
                current->count = 0;
            } else self = id;
            return {};
        case Op::Copy: {
            const bool all = call.signature.parameters.empty();
            const auto start = all ? 0u : a;
            const auto count = all ? position : b;
            check_slice(length, start, count);
            const auto target = bytes.create(static_cast<int32_t>(count));
            if (build) {
                output = contents(bytes, *current);
                for (uint32_t i = 0; i < count; ++i) bytes.write(target, i, output[start + i]);
            } else {
                for (uint32_t i = 0; i < count; ++i) bytes.write(target, i, bytes.read(part.id, part.start + start + i));
            }
            return {result, target};
        }
        case Op::Equal: {
            if (build) return {result, a && contents(bytes, *current) == contents(bytes, get(a))};
            const auto other = view(a);
            if (length != other.length) return {result, 0};
            for (uint32_t i = 0; i < length; ++i)
                if (bytes.read(part.id, part.start + i) != bytes.read(other.id, other.start + i))
                    return {result, 0};
            return {result, 1};
        }
        case Op::Prefix: case Op::Suffix:
            if (!a) null_error();
            link(*current, get(a), op == Op::Prefix);
            return {};
        case Op::WriteInto:
            if (!a) null_error();
            output = contents(bytes, *current);
            fill(bytes, reserve(bytes, get(a), static_cast<uint32_t>(output.size())), output);
            return {};
        case Op::WriteCursor:
            output = contents(bytes, *current);
            break;
        case Op::WriteBuilder:
            if (!a) null_error();
            output = contents(bytes, get(a));
            break;
        case Op::WriteArray: {
            if (!a) null_error();
            const auto size = bytes.size(a);
            const auto count = call.signature.parameters.size() == 1 ? size : c;
            check_slice(size, b, count);
            append(output, bytes, {a, b, count});
            break;
        }
        case Op::Repeat: case Op::Align: case Op::Pad: {
            const auto end = op == Op::Align ? (position + a - 1u) & ~(a - 1u) : a;
            const auto count = op == Op::Repeat ? b : end - position;
            if (count > INT32_MAX) range_error();
            if (!build && count > length - position) throw StorageError{6, "System.BadImageFormatException"};
            if (count > limit) exhausted();
            output.assign(count, op == Op::Repeat ? static_cast<uint8_t>(a) : uint8_t{0});
            break;
        }
        case Op::Constant: constant(output, input[0], storage, strings); break;
        case Op::Boolean: output.push_back(a ? 1 : 0); break;
        case Op::Byte: output.push_back(static_cast<uint8_t>(a)); break;
        case Op::Short: case Op::ShortBE: write_word(output, a, 2, op == Op::ShortBE); break;
        case Op::Int: case Op::IntBE: write_word(output, a, 4, op == Op::IntBE); break;
        case Op::Long: write_word(output, input[0].bits, 8); break;
        case Op::Date: write_word(output, input[0].bits & 0x3fffffffffffffffull, 8); break;
        case Op::Decimal: {
            const auto words = decimals.get(a);
            output.push_back(static_cast<uint8_t>((words[3] >> 16) | (words[3] >> 24)));
            for (unsigned i = 0; i < 3; ++i) write_word(output, words[i], 4);
            break;
        }
        case Op::Guid: {
            const auto guid = guids.get(a).to_byte_array(false);
            output.insert(output.end(), guid.begin(), guid.end());
            break;
        }
        case Op::Reference: write_word(output, a, b ? 2 : 4); break;
        case Op::Signed: case Op::Unsigned: compressed(output, a, op == Op::Signed); break;
        case Op::Utf16: case Op::Utf8: case Op::Serialized: case Op::UserString:
            if (!a) {
                if (op != Op::Serialized) null_error();
                output.push_back(255);
            } else {
                const auto source = input[0].kind == Kind::CharArray ? chars.array(a) : std::u16string_view(strings.text(a));
                write_text(output, op, source, b != 0);
            }
            break;
        default: throw StorageError{3, "invalid blob operation"};
        }
        const auto size = static_cast<uint32_t>(output.size());
        if (op == Op::WriteCursor) {
            const auto destination = view(a);
            const auto cursor = high(input[0].bits);
            if (size > destination.length - cursor) throw StorageError{6, "System.BadImageFormatException"};
            fill(bytes, {destination.id, destination.start + cursor, size}, output);
            return {Kind::SymbolValue, pair(a, cursor + size)};
        }
        if (build) {
            fill(bytes, reserve(bytes, *current, size), output);
        } else {
            const auto available = length - position;
            if (size > available) {
                // A serialized string commits its length prefix separately, and
                // a user string commits the UTF-16 body before its final flag.
                uint32_t written = 0;
                if (op == Op::Serialized || op == Op::UserString) {
                    const auto prefix = output.front() < 128 ? 1u : output.front() < 192 ? 2u : 4u;
                    if (prefix <= available) written = prefix;
                    if (op == Op::UserString && size - 1 <= available) written = size - 1;
                }
                if (written) {
                    fill(bytes, {part.id, part.start + position, written}, output);
                    self = pair(id, position + written);
                }
                throw StorageError{6, "System.BadImageFormatException"};
            }
            fill(bytes, {part.id, part.start + position, size}, output);
            self = pair(id, position + size);
        }
        return {};
    }
};

}  // namespace novaclr::vm::typed::symbols
#endif
