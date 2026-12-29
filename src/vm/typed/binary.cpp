#include "vm/typed/binary.h"

#include "metadata/assembly_refs.h"
#include "vm/typed/array_statics.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/blocks.h"
#include "vm/typed/memory_view.h"

#include <array>
#include <string_view>

namespace novaclr::vm::typed {
namespace {

using Op = BinaryOp;
constexpr Type integer{Kind::I32}, span{Kind::ByteSpan}, read_only{Kind::ReadOnlyByteSpan};
constexpr std::string_view mutable_name = "Span`1";
constexpr std::string_view readonly_name = "ReadOnlySpan`1";
constexpr auto native_kind = sizeof(void*) == 8 ? Kind::I64 : Kind::I32;
static_assert(sizeof(void*) == 4 || sizeof(void*) == 8);

struct Scalar {
    std::string_view name;
    uint8_t tag;
    Kind kind;
    uint32_t size;

    // Tags above 0x80 are internal IDs for named value types, not CLI tags.
    bool named() const { return tag >= 0x80; }
    uint32_t identity() const { return named() ? tag + 0x80u : tag; }
    bool integer_type() const {
        return kind != Kind::F32 && kind != Kind::F64 && kind != Kind::HalfBits;
    }
    bool matches(Shape& shape) const {
        return named() ? shape.take({0x11}) && shape.runtime(name) : shape.take({tag});
    }
    bool matches(const Module& module, const metadata::TypeNode& node) const {
        if (!named()) return static_cast<uint8_t>(node.kind) == tag;
        return node.kind == metadata::ElementType::ValueType && node.type_token >> 24 == 1 &&
               runtime_type(module, node.type_token & 0x00ffffffu, name);
    }
    Type output_address() const {
        switch (kind) {
        case Kind::I32:
            return {Kind::ByRef, tag == 6 || tag == 7 || tag == 9 ? identity() : 0};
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
    {"UInt128", 0x83, Kind::UInt128Bits, 16}
};

// The operation carries the exact CLI scalar tag, since stack normalization
// alone cannot distinguish signed values or the width of a narrow argument.
constexpr uint32_t encode(Op op, uint8_t tag = 0, bool big = false) {
    return (static_cast<uint32_t>(op) << 16) | (uint32_t{tag} << 8) | (big ? 1u : 0u);
}

bool span_member(const BindingRequest& request, Call& result) {
    const auto& t = request.module.tables;
    const auto rid = request.parent >> 3;
    if (!rid || rid > t.count(27)) return false;
    const auto blob = t.blob(t.get(27, rid, 0));
    Shape owner(request.module, blob);
    if (!owner.take({0x15, 0x11})) return false;
    auto read = owner;
    const bool ro = read.runtime(readonly_name) && read.end({1, 5});
    if (!ro && !(owner.runtime(mutable_name) && owner.end({1, 5}))) return false;
    const auto type = ro ? read_only : span;
    const auto name = ro ? readonly_name : mutable_name;
    auto shape = request.shape;
    if (request.name == "op_Implicit" && shape.take({0, 1, 0x15, 0x11})) {
        auto from = shape;
        if (from.runtime(name) && from.end({1, 0x13, 0, 0x1d, 0x13, 0})) {
            result = {{type, {{Kind::ByteArray}}, false}, {}, request.token, Builtin::Binary,
                      encode(Op::FromArray)};
            return true;
        }
        if (!ro && shape.runtime(readonly_name) && shape.take({1, 0x13, 0, 0x15, 0x11}) &&
            shape.runtime(mutable_name) && shape.end({1, 0x13, 0})) {
            result = {{read_only, {span}, false}, {}, request.token, Builtin::Binary, encode(Op::AsReadOnly)};
            return true;
        }
    }
    if (request.name == "get_Length" && shape.end({0x20, 0, 8})) {
        result = {{integer, {}, true}, type, request.token, Builtin::Binary, encode(Op::Length)};
        return true;
    }
    if (request.name == "get_IsEmpty" && shape.end({0x20, 0, 2})) {
        result = {{integer, {}, true}, type, request.token, Builtin::Binary, encode(Op::IsEmpty)};
        return true;
    }
    if (request.name == "get_Item" && shape.take({0x20, 1}) &&
        (!ro || (shape.take({0x1f}) && shape.runtime("InAttribute", "System.Runtime.InteropServices"))) &&
        shape.end({0x10, 0x13, 0, 8})) {
        result = {{{Kind::ByteAddress}, {integer}, true}, type, request.token, Builtin::Binary, encode(Op::Item)};
        return true;
    }
    if (request.name == "Slice") {
        for (const auto arity : {uint8_t{1}, uint8_t{2}}) {
            auto slice = shape;
            if (slice.take({0x20, arity, 0x15, 0x11}) && slice.runtime(name) &&
                slice.take({1, 0x13, 0, 8}) && (arity == 1 ? slice.end() : slice.end({8}))) {
                result = {{type, std::vector<Type>(arity, integer), true}, type, request.token,
                          Builtin::Binary, encode(Op::Slice)};
                return true;
            }
        }
    }
    return false;
}

bool binary_owner(const BindingRequest& request) {
    const auto& module = request.module;
    const auto& t = module.tables;
    const auto row = request.parent >> 3;
    if ((request.parent & 7) != 1 || !row || row > t.count(1) ||
        t.string(t.get(1, row, 1)) != "BinaryPrimitives" ||
        t.string(t.get(1, row, 2)) != "System.Buffers.Binary") return false;
    const auto scope = t.get(1, row, 0);
    return (scope & 3) == 2 && (scope >> 2) && (scope >> 2) <= t.count(35) &&
           metadata::read_assembly_ref(module.pe, t, scope >> 2) ==
               "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
}

bool remove(std::string_view& name, std::string_view prefix) {
    if (name.substr(0, prefix.size()) != prefix) return false;
    name.remove_prefix(prefix.size());
    return true;
}

bool byte_span(Shape& shape, bool ro) {
    return shape.take({0x15, 0x11}) && shape.runtime(ro ? readonly_name : mutable_name) &&
           shape.take({1, 5});
}

bool integer_span(Shape& shape, bool ro, const Scalar& scalar) {
    return shape.take({0x15, 0x11}) && shape.runtime(ro ? readonly_name : mutable_name) &&
           shape.take({1}) && scalar.matches(shape);
}

Number normalized(const Scalar& scalar, uint64_t bits) {
    if (scalar.size < 4) {
        const uint32_t width = scalar.size * 8;
        const uint32_t mask = (1u << width) - 1u;
        bits &= mask;
        if (!(scalar.tag & 1) && (bits & (uint64_t{1} << (width - 1)))) {
            bits |= uint64_t{UINT32_MAX} ^ mask;
        }
    }
    return {scalar.kind, bits};
}

}  // namespace

bool bind_memory_marshal(const BindingRequest& request, Call& result) {
    if (!request.instantiated || request.method_arity != 1 || request.int_comparer ||
        !request.runtime_owner("MemoryMarshal", "System.Runtime.InteropServices")) return false;
    const auto tag = request.method_argument_tag;
    const auto name = request.name;
    if (name == "CreateFromPinnedArray" && (tag == 3 || tag == 5 || tag == 8)) {
        auto sig = request.shape;
        if (!sig.take({0x10, 1, 3, 0x15, 0x11}) || !sig.runtime("Memory`1") ||
            !sig.end({1, 0x1e, 0, 0x1d, 0x1e, 0, 8, 8})) return false;
        const Type source{tag == 3 ? Kind::CharArray : tag == 5 ? Kind::ByteArray : Kind::Array};
        const Type view{tag == 3 ? Kind::CharMemory : tag == 5 ? Kind::ByteMemory : Kind::Memory};
        result = {{view, {source, integer, integer}, false}, {}, request.token,
                  Builtin::MemoryView, static_cast<uint32_t>(MemoryOp::FromPinnedArray)};
        return true;
    }
    if (name == "TryGetArray" && (tag == 5 || tag == 8)) {
        auto sig = request.shape;
        if (!sig.take({0x10, 1, 2, 2, 0x15, 0x11}) || !sig.runtime("ReadOnlyMemory`1") ||
            !sig.take({1, 0x1e, 0, 0x10, 0x15, 0x11}) || !sig.runtime("ArraySegment`1") ||
            !sig.end({1, 0x1e, 0})) return false;
        const Type input{tag == 5 ? Kind::ReadOnlyByteMemory : Kind::ReadOnlyMemory};
        const Type output{tag == 5 ? Kind::ByteSegmentAddress : Kind::SegmentAddress};
        result = {{integer, {input, output}, false}, {}, request.token,
                  Builtin::MemoryView, static_cast<uint32_t>(MemoryOp::TryGetArray)};
        return true;
    }
    if (name == "AsMemory" && (tag == 5 || tag == 8)) {
        auto sig = request.shape;
        if (!sig.take({0x10, 1, 1, 0x15, 0x11}) || !sig.runtime("Memory`1") ||
            !sig.take({1, 0x1e, 0, 0x15, 0x11}) || !sig.runtime("ReadOnlyMemory`1") ||
            !sig.end({1, 0x1e, 0})) return false;
        const Type output{tag == 5 ? Kind::ByteMemory : Kind::Memory};
        const Type input{tag == 5 ? Kind::ReadOnlyByteMemory : Kind::ReadOnlyMemory};
        result = {{output, {input}, false}, {}, request.token, Builtin::Binary, encode(Op::AsMemory)};
        return true;
    }
    if (tag == 5 && name == "GetArrayDataReference" &&
        request.shape.end({0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0})) {
        result = {{{Kind::ByteAddress}, {{Kind::ByteArray}}, false}, {}, request.token,
                  Builtin::Binary, encode(Op::ArrayReference)};
        return true;
    }
    if (tag == 5 && (name == "GetReference" || name == "AsRef")) {
        const bool cast = name == "AsRef";
        for (const bool ro : {false, true}) {
            auto sig = request.shape;
            if (!sig.take({0x10, 1, 1})) continue;
            if (cast && ro && (!sig.take({0x1f}) ||
                               !sig.runtime("InAttribute", "System.Runtime.InteropServices"))) continue;
            if (!sig.take({0x10, 0x1e, 0, 0x15, 0x11}) ||
                !sig.runtime(ro ? readonly_name : mutable_name) || !sig.take({1}) ||
                !(cast ? sig.end({5}) : sig.end({0x1e, 0}))) continue;
            result = {{{Kind::ByteAddress}, {ro ? read_only : span}, false}, {}, request.token,
                      Builtin::Binary, encode(cast ? Op::AsRef : Op::FirstReference)};
            return true;
        }
        return false;
    }
    if (tag == 5 && (name == "CreateSpan" || name == "CreateReadOnlySpan")) {
        const bool ro = name == "CreateReadOnlySpan";
        auto sig = request.shape;
        if (!sig.take({0x10, 1, 2, 0x15, 0x11}) || !sig.runtime(ro ? readonly_name : mutable_name) ||
            !sig.end({1, 0x1e, 0, 0x10, 0x1e, 0, 8})) return false;
        result = {{ro ? read_only : span, {{Kind::ByteAddress}, integer}, false}, {}, request.token,
                  Builtin::Binary, encode(Op::CreateSpan)};
        return true;
    }
    if (name == "AsBytes") {
        // Only binary spans produced by a byte-backed Cast may be projected
        // back. In particular, int spans use a different storage domain.
        const Scalar* source = nullptr;
        for (const auto& scalar : scalars) {
            if (scalar.tag == tag && tag != 8 && !scalar.named() && (tag == 5 || scalar.size > 1))
                source = &scalar;
        }
        if (!source) return false;
        for (const bool ro : {false, true}) {
            auto sig = request.shape;
            if (!sig.take({0x10, 1, 1}) || !byte_span(sig, ro) || !sig.take({0x15, 0x11}) ||
                !sig.runtime(ro ? readonly_name : mutable_name) || !sig.end({1, 0x1e, 0})) continue;
            const auto type = ro ? read_only : span;
            const Type input = tag == 5 ? type :
                Type{ro ? Kind::BinaryReadOnlySpan : Kind::BinarySpan, source->identity()};
            result = {{type, {input}, false}, {}, request.token, Builtin::Binary, encode(Op::AsBytes, tag)};
            return true;
        }
        return false;
    }
    for (const auto& scalar : scalars) {
        if (scalar.named() || scalar.tag != tag) continue;
        auto sig = request.shape;
        // The current execution targets (x64 and Wasm32) are little endian.
        // Reuse the bounded byte storage operations, never host addresses.
        if (name == "Read" && sig.take({0x10, 1, 1, 0x1e, 0}) &&
            byte_span(sig, true) && sig.end()) {
            result = {{{scalar.kind}, {read_only}, false}, {}, request.token, Builtin::Binary,
                      encode(Op::Read, tag)};
            return true;
        }
        // No variable-address projection for U1 or I1 yet.
        if (scalar.size == 1) return false;
        if (name == "TryRead" && sig.take({0x10, 1, 2, 2}) && byte_span(sig, true) &&
            sig.end({0x10, 0x1e, 0})) {
            result = {{integer, {read_only, scalar.output_address()}, false}, {}, request.token,
                      Builtin::Binary, encode(Op::TryRead, tag)};
            return true;
        }
        const bool attempt = name == "TryWrite";
        const uint8_t ret = attempt ? 2 : 1;
        if ((name == "Write" || attempt) && sig.take({0x10, 1, 2, ret}) &&
            byte_span(sig, false) && sig.end({0x10, 0x1e, 0})) {
            result = {{attempt ? integer : Type{}, {span, scalar.output_address()}, false},
                      {}, request.token, Builtin::Binary,
                      encode(attempt ? Op::TryWriteReference : Op::WriteReference, tag)};
            return true;
        }
        return false;
    }
    return false;
}

bool try_bind_binary_cast(const Module& module, const metadata::MethodSpec& spec, Call& result) {
    const auto row = spec.method_token & 0xffffffu;
    const auto& t = module.tables;
    if (spec.method_token >> 24 != 10 || !row || row > t.count(10) || spec.arguments.size() != 2 ||
        t.string(t.get(10, row, 1)) != "Cast") {
        return false;
    }
    const bool from_bytes = spec.arguments[0].kind == metadata::ElementType::U1;
    const bool to_bytes = spec.arguments[1].kind == metadata::ElementType::U1;
    if (!from_bytes && !to_bytes) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1 ||
        !runtime_type(module, parent >> 3, "MemoryMarshal", "System.Runtime.InteropServices")) {
        return false;
    }
    for (const auto& scalar : scalars) {
        // Span<Int32> already has distinct frame/array storage. Do not allow
        // byte storage to masquerade as one of those managed references.
        if ((scalar.size == 1 && scalar.tag != 5) || scalar.tag == 8 ||
            !scalar.matches(module, spec.arguments[from_bytes ? 1 : 0])) continue;
        for (const bool ro : {false, true}) {
            Shape shape(module, t.blob(t.get(10, row, 2)));
            const auto name = ro ? readonly_name : mutable_name;
            if (!shape.take({0x10, 2, 1, 0x15, 0x11}) || !shape.runtime(name) ||
                !shape.take({1, 0x1e, 1, 0x15, 0x11}) || !shape.runtime(name) ||
                !shape.end({1, 0x1e, 0})) continue;
            const auto bytes = ro ? read_only : span;
            const Type binary{ro ? Kind::BinaryReadOnlySpan : Kind::BinarySpan, scalar.identity()};
            result = {{to_bytes ? bytes : binary, {from_bytes ? bytes : binary}, false}, {},
                      spec.method_token, Builtin::Binary, encode(to_bytes ? Op::AsBytes : Op::CastBytes, scalar.tag)};
            return true;
        }
    }
    return false;
}

#include "vm/typed/security_value.inc"

bool bind_binary(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity) return false;
    if ((request.parent & 7) == 4) return span_member(request, result);
    if (request.name == "GetArrayDataReference" &&
        request.runtime_owner("MemoryMarshal", "System.Runtime.InteropServices")) {
        auto sig = request.shape;
        if (!sig.take({0, 1, 0x10, 5, 0x12}) || !sig.runtime("Array") || !sig.end()) return false;
        // The non-generic overload accepts System.Array, but only a proven
        // byte[] has the storage domain required by ByteAddress here.
        result = {{{Kind::ByteAddress}, {{Kind::ByteArray}}, false}, {}, request.token,
                  Builtin::Binary, encode(Op::ArrayReference)};
        return true;
    }
    if (bind_security_span(request, result)) return true;
    if (!binary_owner(request)) return false;

    auto name = request.name;
    if (name == "ReverseEndianness") {
        for (const auto& scalar : scalars) {
            if (!scalar.integer_type()) continue;
            auto single = request.shape;
            if (single.take({0, 1}) && scalar.matches(single) && scalar.matches(single) && single.end()) {
                result = {{{scalar.kind}, {{scalar.kind}}, false}, {}, request.token,
                          Builtin::Binary, encode(Op::Reverse, scalar.tag)};
                return true;
            }
            auto pair = request.shape;
            if (scalar.size == 1 || !pair.take({0, 2, 1}) || !integer_span(pair, true, scalar) ||
                !integer_span(pair, false, scalar) || !pair.end()) continue;
            const bool i32 = scalar.tag == 8;
            const Type source = i32 ? Type{Kind::ReadOnlySpan} :
                                      Type{Kind::BinaryReadOnlySpan, scalar.identity()};
            const Type dest = i32 ? Type{Kind::Span} : Type{Kind::BinarySpan, scalar.identity()};
            result = {{{}, {source, dest}, false}, {}, request.token, Builtin::Binary,
                      encode(i32 ? Op::ReverseInt32Span : Op::ReverseSpan, scalar.tag)};
            return true;
        }
        return false;
    }
    const bool attempt = remove(name, "Try");
    const bool read = remove(name, "Read");
    if (!read && !remove(name, "Write")) return false;
    for (const auto& scalar : scalars) {
        auto suffix = name;
        if (scalar.size == 1 || !remove(suffix, scalar.name)) continue;
        const bool big = suffix == "BigEndian";
        if (!big && suffix != "LittleEndian") continue;
        const auto tag = scalar.tag;
        auto shape = request.shape;
        Signature sig;
        Op op;
        if (read && !attempt) {
            if (!shape.take({0, 1}) || !scalar.matches(shape) ||
                !byte_span(shape, true) || !shape.end()) return false;
            sig = {{scalar.kind}, {read_only}, false};
            op = Op::Read;
        } else if (read) {
            if (!shape.take({0, 2, 2}) || !byte_span(shape, true) || !shape.take({0x10}) ||
                !scalar.matches(shape) || !shape.end()) return false;
            sig = {integer, {read_only, scalar.output_address()}, false};
            op = Op::TryRead;
        } else {
            const uint8_t ret = attempt ? 2 : 1;
            if (!shape.take({0, 2, ret}) || !byte_span(shape, false) ||
                !scalar.matches(shape) || !shape.end()) return false;
            sig = {attempt ? integer : Type{}, {span, {scalar.kind}}, false};
            op = attempt ? Op::TryWrite : Op::Write;
        }
        result = {sig, {}, request.token, Builtin::Binary, encode(op, tag, big)};
        return true;
    }
    return false;
}

uint32_t Bytes::create(int32_t size) {
    if (size < 0) throw StorageError{6, "System.OverflowException"};
    constexpr uint32_t budget = 16u * 1024 * 1024;
    constexpr uint32_t overhead = 64;
    const auto n = static_cast<uint32_t>(size);
    if (n + overhead > budget - used_) throw StorageError{7, "byte array storage limit"};
    arrays_.emplace_back(n);
    used_ += n + overhead;
    return static_cast<uint32_t>(arrays_.size());
}

uint32_t Bytes::size(uint32_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (linked_arrays_) {
        if (const auto* value = linked_arrays_->pool(id); value && value->bytes)
            return value->bytes->size(value->local_id);
    }
    if (id > arrays_.size()) throw StorageError{3, "invalid byte array"};
    return static_cast<uint32_t>(arrays_[id - 1].size());
}

uint8_t Bytes::read(uint32_t id, uint32_t index) const {
    if (index >= size(id)) throw StorageError{6, "System.IndexOutOfRangeException"};
    return arrays_[id - 1][index];
}

void Bytes::write(uint32_t id, uint32_t index, uint8_t value) {
    if (index >= size(id)) throw StorageError{6, "System.IndexOutOfRangeException"};
    arrays_[id - 1][index] = value;
}

BinaryOp binary_operation_kind(uint32_t id) {
    return static_cast<Op>(id >> 16);
}

uint32_t binary_element_size(uint32_t id) {
    for (const auto& scalar : scalars) {
        if (id == encode(binary_operation_kind(id), scalar.tag)) return scalar.size;
    }
    throw StorageError{3, "invalid binary span element"};
}

void reverse_binary_span(uint32_t id, Bytes& bytes, BinaryView source, BinaryView destination,
                         FrameBlocks* source_blocks, FrameBlocks* destination_blocks) {
    const auto n = binary_element_size(id);
    const auto validate = [&](BinaryView view, const FrameBlocks* blocks) {
        const auto size = blocks ? blocks->size(view.array) : view.array ? bytes.size(view.array) : 0;
        if (view.index > size || view.count > (size - view.index) / n) {
            throw StorageError{3, "invalid binary span"};
        }
    };
    validate(source, source_blocks);
    validate(destination, destination_blocks);
    if (destination.count < source.count) throw StorageError{6, "System.ArgumentException"};
    // MemoryMarshal.Cast may start at an arbitrary byte. Overlapping spans
    // must share element boundaries; traverse backwards for an upward move.
    const bool overlap = source_blocks == destination_blocks && source.array == destination.array &&
                         source.index < destination.index + uint64_t{destination.count} * n &&
                         destination.index < source.index + uint64_t{source.count} * n;
    if (source.count && overlap && source.index % n != destination.index % n) {
        throw StorageError{6, "System.ArgumentException"};
    }
    const bool backwards = overlap && destination.index > source.index;
    std::array<uint8_t, 16> item{};
    for (uint32_t i = 0; i < source.count; ++i) {
        const auto offset = (backwards ? source.count - 1 - i : i) * n;
        for (uint32_t j = 0; j < n; ++j) {
            const auto at = source.index + offset + j;
            item[j] = source_blocks ? static_cast<uint8_t>(source_blocks->read(source.array, at, 1))
                                    : bytes.read(source.array, at);
        }
        for (uint32_t j = 0; j < n; ++j) {
            const auto at = destination.index + offset + j;
            if (destination_blocks) destination_blocks->write(destination.array, at, 1, item[n - 1 - j]);
            else bytes.write(destination.array, at, item[n - 1 - j]);
        }
    }
}

BinaryResult run_binary(uint32_t id, Bytes& bytes, uint32_t array, uint32_t index,
                        uint32_t count, Number input, uint64_t upper, FrameBlocks* blocks) {
    const auto op = binary_operation_kind(id);
    const bool big = (id & 1) != 0;
    for (const auto& scalar : scalars) {
        if (id != encode(op, scalar.tag, big)) continue;
        const uint32_t n = scalar.size;
        // Keep both halves in little-significance order, independent of CPU
        // endianness. Half is opaque here, including NaN payloads and -0.
        const uint64_t value[] = {input.bits, upper};
        uint64_t bits[2]{};
        const auto byte_at = [&](uint32_t i) {
            return static_cast<uint8_t>(value[i / 8] >> (8 * (i % 8)));
        };
        const auto put = [&](uint32_t i, uint8_t byte) {
            bits[i / 8] |= uint64_t{byte} << (8 * (i % 8));
        };
        if (op == Op::Reverse) {
            for (uint32_t i = 0; i < n; ++i) {
                put(n - 1 - i, byte_at(i));
            }
            return {normalized(scalar, bits[0]), true, bits[1]};
        }
        const bool read = op == Op::Read || op == Op::TryRead;
        if (!read && op != Op::Write && op != Op::TryWrite &&
            op != Op::WriteReference && op != Op::TryWriteReference) break;

        // Validate the complete view before touching storage. In particular,
        // a short TryWrite leaves every destination byte unchanged.
        const auto available = blocks ? blocks->size(array) : array ? bytes.size(array) : 0u;
        if (index > available || count > available - index) {
            throw StorageError{3, "invalid byte span"};
        }
        if (n > count) {
            if (op == Op::TryWrite || op == Op::TryWriteReference || op == Op::TryRead)
                return {{scalar.kind, 0}, false};
            throw StorageError{6, "System.ArgumentOutOfRangeException"};
        }
        for (uint32_t i = 0; i < n; ++i) {
            const uint32_t position = big ? n - 1 - i : i;
            if (read) {
                put(position, blocks ? static_cast<uint8_t>(blocks->read(array, index + i, 1))
                                     : bytes.read(array, index + i));
            } else if (blocks) {
                blocks->write(array, index + i, 1, byte_at(position));
            } else {
                bytes.write(array, index + i, byte_at(position));
            }
        }
        return {normalized(scalar, bits[0]), true, bits[1]};
    }
    throw StorageError{3, "invalid binary primitive"};
}

}  // namespace novaclr::vm::typed
