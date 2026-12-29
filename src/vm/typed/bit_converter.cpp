#include "vm/typed/bit_converter.h"

#include "vm/typed/bind_extension.h"
#include "vm/typed/blocks.h"
#include "vm/typed/strings.h"

#include <cstring>
#include <string>
#include <string_view>

namespace novaclr::vm::typed {
namespace {

constexpr Type integer{Kind::I32}, byte_array{Kind::ByteArray};
enum class Operation : uint32_t { GetBytes, TryWrite, ReadArray, ReadSpan, Reinterpret, Hex };

struct Scalar {
    std::string_view reader;
    uint8_t tag;
    Kind kind;
    uint32_t width;
    std::string_view named = {};

    bool take(Shape& shape) const {
        return shape.take({tag}) && (named.empty() || shape.runtime(named));
    }
};

constexpr Scalar types[] = {
    {"ToBoolean", 2, Kind::I32, 1},
    {"ToChar", 3, Kind::I32, 2},
    {"ToInt16", 6, Kind::I32, 2},
    {"ToUInt16", 7, Kind::I32, 2},
    {"ToInt32", 8, Kind::I32, 4},
    {"ToUInt32", 9, Kind::I32, 4},
    {"ToInt64", 10, Kind::I64, 8},
    {"ToUInt64", 11, Kind::I64, 8},
    {"ToSingle", 12, Kind::F32, 4},
    {"ToDouble", 13, Kind::F64, 8},
    {"ToHalf", 0x11, Kind::HalfBits, 2, "Half"},
    {"ToInt128", 0x11, Kind::Int128Bits, 16, "Int128"},
    {"ToUInt128", 0x11, Kind::UInt128Bits, 16, "UInt128"}
};
constexpr uint32_t type_count = sizeof(types) / sizeof(types[0]);

struct Reinterpret {
    std::string_view name;
    std::string_view from;
    std::string_view to;
};

constexpr Reinterpret conversions[] = {
    {"HalfToInt16Bits", "ToHalf", "ToInt16"},
    {"HalfToUInt16Bits", "ToHalf", "ToUInt16"},
    {"Int16BitsToHalf", "ToInt16", "ToHalf"},
    {"UInt16BitsToHalf", "ToUInt16", "ToHalf"},
    {"Int32BitsToSingle", "ToInt32", "ToSingle"},
    {"Int64BitsToDouble", "ToInt64", "ToDouble"}
};

bool span(Shape& signature, bool read_only) {
    return signature.take({0x15, 0x11}) && signature.runtime(read_only ? "ReadOnlySpan`1" : "Span`1") &&
           signature.take({1, 5});
}

ConverterValue normalized(const Scalar& type, ConverterValue value) {
    if (type.tag == 2) return {value.bits != 0};
    if (type.width == 2) {
        const auto word = static_cast<uint32_t>(value.bits) & 0xffffu;
        return {type.tag == 6 ? (word ^ 0x8000u) - 0x8000u : word};
    }
    return value;
}

[[noreturn]] void range_error() {
    throw StorageError{6, "System.ArgumentOutOfRangeException"};
}

uint32_t hex_bytes(Bytes& bytes, StringPool& strings, uint32_t array, uint32_t start,
                   uint32_t length, size_t arity) {
    if (!array) throw StorageError{6, "System.ArgumentNullException"};
    const auto size = bytes.size(array);
    // Zero is valid on an empty array, but end-of-array is not a valid
    // positive start even when the requested length is zero.
    if (start && start >= size) range_error();
    if (arity < 3) length = size - start;
    if (length > INT32_MAX) range_error();
    if (length > size - start) throw StorageError{6, "System.ArgumentException"};
    if (!length) return strings.create(u"");

    // Bound the temporary before allocation; StringPool enforces its own
    // remaining per-image budget when the result is published.
    constexpr size_t max_units = (16u * 1024 * 1024) / sizeof(char16_t);
    if (length > (max_units + 1) / 3) throw StorageError{7, "typed string budget exhausted"};
    constexpr char16_t digits[] = u"0123456789ABCDEF";
    std::u16string result(length * 3u - 1u, u'-');
    for (uint32_t i = 0; i < length; ++i) {
        const uint8_t b = bytes.read(array, start + i);
        result[i * 3] = digits[b >> 4];
        result[i * 3 + 1] = digits[b & 15];
    }
    return strings.create(result);
}

}  // namespace

bool bit_converter_little_endian() noexcept {
    const uint16_t word = 1;
    uint8_t first;
    std::memcpy(&first, &word, 1);
    return first == 1;
}

bool bind_bit_converter_endian(const Module& module, uint32_t token, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0x00ffffffu;
    if ((token >> 24) != 10 || !row || row > tables.count(10)) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7) != 1 || !runtime_type(module, parent >> 3, "BitConverter") ||
        tables.string(tables.get(10, row, 1)) != "IsLittleEndian" ||
        !Shape(module, tables.blob(tables.get(10, row, 2))).end({6, 2})) return false;
    result = {{integer, {}, false}, {}, token, Builtin::BitConverterEndian};
    return true;
}

bool bind_bit_converter(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || !request.runtime_owner("BitConverter")) return false;
    const auto bind = [&](Operation op, uint32_t index, Type output, std::initializer_list<Type> args) {
        result = {{output, args, false}, {}, request.token, Builtin::BitConverter,
                  static_cast<uint32_t>(op) * type_count + index};
        return true;
    };
    const auto name = request.name;
    if (name == "ToString") {
        constexpr Type text{Kind::String};
        if (request.shape.end({0, 1, 14, 0x1d, 5})) return bind(Operation::Hex, 0, text, {byte_array});
        if (request.shape.end({0, 2, 14, 0x1d, 5, 8})) return bind(Operation::Hex, 0, text, {byte_array, integer});
        if (request.shape.end({0, 3, 14, 0x1d, 5, 8, 8})) {
            return bind(Operation::Hex, 0, text, {byte_array, integer, integer});
        }
        return false;
    }
    for (uint32_t i = 0; i < type_count; ++i) {
        const auto& type = types[i];
        auto shape = request.shape;
        if (name == "GetBytes" && shape.take({0, 1, 0x1d, 5}) && type.take(shape) && shape.end()) {
            return bind(Operation::GetBytes, i, byte_array, {{type.kind}});
        }
        if (name == "TryWriteBytes" && shape.take({0, 2, 2}) && span(shape, false) &&
            type.take(shape) && shape.end()) {
            return bind(Operation::TryWrite, i, integer, {{Kind::ByteSpan}, {type.kind}});
        }
        if (name == type.reader) {
            auto one = shape;
            if (one.take({0, 1}) && type.take(one) && span(one, true) && one.end()) {
                return bind(Operation::ReadSpan, i, {type.kind}, {{Kind::ReadOnlyByteSpan}});
            }
            if (shape.take({0, 2}) && type.take(shape) && shape.end({0x1d, 5, 8})) {
                return bind(Operation::ReadArray, i, {type.kind}, {byte_array, integer});
            }
            return false;
        }
    }
    for (const auto& conversion : conversions) {
        if (conversion.name != name) continue;
        auto shape = request.shape;
        if (!shape.take({0, 1})) return false;
        for (uint32_t i = 0; i < type_count; ++i) {
            if (types[i].reader != conversion.to || !types[i].take(shape)) continue;
            for (const auto& from : types) {
                if (from.reader == conversion.from && from.take(shape) && shape.end()) {
                    return bind(Operation::Reinterpret, i, {types[i].kind}, {{from.kind}});
                }
            }
        }
    }
    return false;
}

ConverterValue run_bit_converter(const Call& call, Bytes& bytes, StringPool& strings,
                                 BinaryView input, ConverterValue value, uint32_t start, uint32_t count,
                                 FrameBlocks* blocks) {
    const auto op = static_cast<Operation>(call.id / type_count);
    if (blocks && op != Operation::TryWrite && op != Operation::ReadSpan)
        throw StorageError{3, "invalid frame-backed BitConverter operation"};
    const auto& type = types[call.id % type_count];
    const uint32_t n = type.width;
    switch (op) {
    case Operation::Reinterpret:
        return normalized(type, value);
    case Operation::Hex:
        return {hex_bytes(bytes, strings, input.array, start, count, call.signature.parameters.size())};
    case Operation::GetBytes:
        input = {bytes.create(static_cast<int32_t>(n)), 0, n};
        break;
    case Operation::ReadArray:
        if (!input.array) throw StorageError{6, "System.ArgumentNullException"};
        if (start >= bytes.size(input.array)) range_error();
        if (n > bytes.size(input.array) - start) throw StorageError{6, "System.ArgumentException"};
        input.index = start;
        break;
    case Operation::TryWrite:
    case Operation::ReadSpan: {
        const auto size = blocks ? blocks->size(input.array) : input.array ? bytes.size(input.array) : 0;
        if (input.index > size || input.count > size - input.index) throw StorageError{3, "invalid byte span"};
        if (input.count < n) {
            if (op == Operation::TryWrite) return {};
            range_error();
        }
        break;
    }
    default: throw StorageError{3, "invalid bit converter operation"};
    }

    const bool reading = op == Operation::ReadSpan || op == Operation::ReadArray;
    const bool little = bit_converter_little_endian();
    uint64_t words[2] = {0, 0};
    if (!reading) {
        words[0] = normalized(type, value).bits;
        words[1] = value.upper;
    }
    // Byte access handles unaligned starts and leaves floating-point payloads intact.
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t j = little ? i : n - 1 - i;
        auto& word = words[j / 8];
        const uint32_t shift = 8 * (j % 8);
        if (reading) {
            const uint64_t byte = blocks ? blocks->read(input.array, input.index + i, 1)
                                         : bytes.read(input.array, input.index + i);
            word |= byte << shift;
        } else if (blocks) {
            blocks->write(input.array, input.index + i, 1, word >> shift);
        } else {
            bytes.write(input.array, input.index + i, static_cast<uint8_t>(word >> shift));
        }
    }
    if (reading) return normalized(type, {words[0], words[1]});
    return {op == Operation::GetBytes ? input.array : 1u};
}

}  // namespace novaclr::vm::typed
