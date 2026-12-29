#ifndef NOVACLR_VM_TYPED_VECTOR_VALUE_H
#define NOVACLR_VM_TYPED_VECTOR_VALUE_H

#include "vm/typed/isa_shape.h"
#include "vm/typed/math_scalar.h"
#include "vm/typed/numbers.h"
#include "vm/typed/strings.h"
#include "vm/typed/vector_op.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

// Immutable vector cells belong to one invocation. A copied slot keeps the
// original handle. The all-zero value has no allocation and uses handle zero.
class VectorValues {
    friend class GeometryBridge;
    using Op = VectorOp;
    using Block = std::array<uint8_t, 64>;

    struct Layout {
        uint32_t size;
        uint32_t width;
        uint8_t tag;

        uint32_t count() const { return size / width; }
        bool signed_lane() const { return tag == 4 || tag == 6 || tag == 8 || tag == 10 || tag == 0x18; }
        uint64_t sign() const { return uint64_t{1} << (width * 8 - 1); }
        uint64_t mask() const { return UINT64_MAX >> (64 - width * 8); }

        uint64_t read(const Block& block, uint32_t index) const {
            uint64_t value = 0;
            for (uint32_t j = 0; j < width; ++j)
                value |= uint64_t{block[index * width + j]} << (j * 8);
            return value;
        }

        void write(Block& block, uint32_t index, uint64_t value) const {
            for (uint32_t j = 0; j < width; ++j)
                block[index * width + j] = static_cast<uint8_t>(value >> (j * 8));
        }

        Number scalar(Kind kind, uint64_t value) const {
            value &= mask();
            if (signed_lane() && (value & sign())) value |= ~mask();
            if (width <= 4) value &= UINT32_MAX;
            return {kind, value};
        }
    };

    static Layout layout(uint32_t token) {
        if (!token || token > isa_detail::vector_count)
            throw StorageError{3, "invalid vector shape"};
        const auto type = (token - 1) % isa_detail::element_count;
        const auto tag = isa_detail::elements[type].tag;
        const auto family = (token - 1) / isa_detail::element_count;
        const auto size = family == isa_detail::family_count - 1
                          ? static_cast<uint32_t>(hardware_detail::numerics_width) : 8u << family;
        constexpr uint32_t widths[] = {1, 1, 2, 2, 4, 4, 8, 8, 4, 8, sizeof(void*), sizeof(void*)};
        return {size, widths[type], tag};
    }

    // Saturating conversions test powers of two before the cast. Comparing
    // against a rounded Int64.MaxValue would permit undefined C++ conversion.
    template<class T>
    static uint64_t convert_lane(Layout output, Layout source, uint64_t bits, bool native) {
        if (output.tag == 12 || output.tag == 13) {
            if (source.signed_lane() && (bits & source.sign()))
                return floating_bits(-static_cast<T>((uint64_t{0} - bits) & source.mask()));
            return floating_bits(static_cast<T>(bits));
        }
        T value;
        std::memcpy(&value, &bits, sizeof(T));
        const auto sign = output.sign();
        const T boundary = static_cast<T>(sign);
        if (std::isnan(value)) return native && output.signed_lane() ? sign : 0;
        if (output.signed_lane()) {
            if (value >= boundary) return native ? sign : sign - 1;
            if (value <= -boundary) return sign;
            return static_cast<uint64_t>(static_cast<int64_t>(value));
        }
        if (value <= 0) return 0;
        if (value >= boundary * T{2}) return output.mask();
        return static_cast<uint64_t>(value);
    }

    template<class T>
    static uint64_t ternary(Op op, uint64_t a, uint64_t b, uint64_t c) {
        T x, y, z;
        std::memcpy(&x, &a, sizeof(T));
        std::memcpy(&y, &b, sizeof(T));
        std::memcpy(&z, &c, sizeof(T));
        if (op == Op::FusedMultiplyAdd) return floating_bits(std::fma(x, y, z));
        // The software path rounds the multiplication before addition.
        if (op == Op::Lerp) return floating_bits(x * (T{1} - z) + y * z);
        return floating_bits(x * y + z);
    }

    template<class T>
    static uint64_t floating(Op op, uint64_t a, uint64_t b, uint64_t mask) {
        T left, right, result;
        std::memcpy(&left, &a, sizeof(T));
        std::memcpy(&right, &b, sizeof(T));
        // The .NET 10 x64 software path quiets the left NaN when both
        // operands are NaNs. A native compiler can swap commutative operands.
        if ((op == Op::Add || op == Op::Multiply) && std::isnan(left) && std::isnan(right)) {
            constexpr uint64_t quiet = sizeof(T) == 4 ? 0x00400000u : 0x0008000000000000ull;
            return a | quiet;
        }
        const bool negative = (a & ((mask >> 1) + 1)) != 0;
        switch (op) {
        case Op::Sin: result = std::sin(left); break;
        case Op::Cos: result = std::cos(left); break;
        case Op::Log: result = std::log(left); break;
        case Op::Log2: result = std::log2(left); break;
        case Op::Exp: result = std::exp(left); break;
        case Op::Hypot: result = std::hypot(left, right); break;
        case Op::DegreesToRadians: result = (left * static_cast<T>(3.14159265358979323846)) / T{180}; break;
        case Op::RadiansToDegrees: result = (left * T{180}) / static_cast<T>(3.14159265358979323846); break;
        case Op::RoundMode:
            switch (b) {
            case 0: result = std::nearbyint(left); break;
            case 1: result = std::round(left); break;
            case 2: result = std::trunc(left); break;
            case 3: result = std::floor(left); break;
            case 4: result = std::ceil(left); break;
            default: throw StorageError{6, "System.ArgumentException"};
            }
            break;
        case Op::Ceiling: result = std::ceil(left); break;
        case Op::Floor: result = std::floor(left); break;
        case Op::Round: result = std::nearbyint(left); break;
        case Op::Truncate: result = std::trunc(left); break;
        case Op::Sqrt: result = std::sqrt(left); break;
        case Op::IsFinite: return std::isfinite(left) ? mask : 0;
        case Op::IsInfinity: return std::isinf(left) ? mask : 0;
        case Op::IsInteger: return std::isfinite(left) && std::trunc(left) == left ? mask : 0;
        case Op::IsEvenInteger: return std::isfinite(left) && std::fmod(left, T{2}) == 0 ? mask : 0;
        case Op::IsOddInteger: return std::isfinite(left) && std::fmod(std::fabs(left), T{2}) == 1 ? mask : 0;
        case Op::IsNaN: return std::isnan(left) ? mask : 0;
        case Op::IsNegative: return negative ? mask : 0;
        case Op::IsPositive: return !negative ? mask : 0;
        case Op::IsNegativeInfinity: return negative && std::isinf(left) ? mask : 0;
        case Op::IsPositiveInfinity: return !negative && std::isinf(left) ? mask : 0;
        case Op::IsNormal: return std::isnormal(left) ? mask : 0;
        case Op::IsSubnormal: return std::fpclassify(left) == FP_SUBNORMAL ? mask : 0;
        case Op::IsZero: return left == 0 ? mask : 0;
        case Op::GreaterThan: return left > right ? mask : 0;
        case Op::GreaterThanOrEqual: return left >= right ? mask : 0;
        case Op::LessThan: return left < right ? mask : 0;
        case Op::LessThanOrEqual: return left <= right ? mask : 0;
        case Op::MinNative: return left < right ? a : b;
        case Op::MaxNative: return left > right ? a : b;
        case Op::MinNumber:
        case Op::MaxNumber:
        case Op::MaxMagnitudeNumber:
        case Op::MinMagnitudeNumber:
            if (std::isnan(right)) return a;
            if (std::isnan(left)) return b;
            [[fallthrough]];
        case Op::MaxMagnitude:
        case Op::MinMagnitude:
        case Op::Max:
        case Op::Min: {
            if (std::isnan(left)) return a;
            if (std::isnan(right)) return b;
            const bool magnitude = op == Op::MaxMagnitude || op == Op::MinMagnitude ||
                                   op == Op::MaxMagnitudeNumber || op == Op::MinMagnitudeNumber;
            const bool maximum = op == Op::Max || op == Op::MaxNumber ||
                                 op == Op::MaxMagnitude || op == Op::MaxMagnitudeNumber;
            const T x = magnitude ? std::fabs(left) : left;
            const T y = magnitude ? std::fabs(right) : right;
            if (x == y) return maximum ? a & b : a | b;
            return (maximum ? x > y : x < y) ? a : b;
        }
        case Op::AddSaturate:
        case Op::Add: result = left + right; break;
        case Op::SubtractSaturate:
        case Op::Subtract: result = left - right; break;
        case Op::Multiply: result = left * right; break;
        case Op::Divide: result = left / right; break;
        case Op::Equals: return left == right ? mask : 0;
        default: throw StorageError{3, "unsupported floating vector operation"};
        }
        uint64_t bits = 0;
        std::memcpy(&bits, &result, sizeof(T));
        return bits;
    }

    // Work on unsigned lane bits to avoid signed overflow and C++ shifts
    // outside the width of the promoted operand.
    static uint64_t apply(Op op, Layout shape, uint64_t a, uint64_t b) {
        const auto mask = shape.mask();
        const auto sign = shape.sign();
        a &= mask;
        b &= mask;
        const auto shift = static_cast<uint32_t>(b) & (shape.width * 8 - 1);
        const bool fp = shape.tag == 12 || shape.tag == 13;
        switch (op) {
        case Op::BitwiseAnd: return a & b;
        case Op::BitwiseOr: return a | b;
        case Op::AndNot: return a & ~b;
        case Op::Xor: return a ^ b;
        case Op::OnesComplement: return mask ^ a;
        case Op::ShiftLeft: return (a << shift) & mask;
        case Op::ShiftRightLogical: return a >> shift;
        case Op::ShiftRightArithmetic:
            return (a >> shift) | ((a & sign) ? mask ^ (mask >> shift) : 0);
        case Op::Negate: return fp ? a ^ sign : (uint64_t{0} - a) & mask;
        case Op::CopySign:
            if (fp) return (a & ~sign) | (b & sign);
            if (!shape.signed_lane() || !((a ^ b) & sign)) return a;
            // In the software path a positive signed minimum is not representable.
            if (a == sign) throw StorageError{6, "System.OverflowException"};
            return (uint64_t{0} - a) & mask;
        case Op::Abs:
            if (fp) return a & ~sign;
            return shape.signed_lane() && (a & sign) ? (uint64_t{0} - a) & mask : a;
        default: break;
        }
        if (shape.tag == 12) return floating<float>(op, a, b, mask);
        if (shape.tag == 13) return floating<double>(op, a, b, mask);
        const auto bias = shape.signed_lane() ? sign : 0;
        switch (op) {
        case Op::Equals: return a == b ? mask : 0;
        case Op::Add: return (a + b) & mask;
        case Op::Subtract: return (a - b) & mask;
        case Op::Multiply: return (a * b) & mask;
        case Op::GreaterThan: return (a ^ bias) > (b ^ bias) ? mask : 0;
        case Op::GreaterThanOrEqual: return (a ^ bias) >= (b ^ bias) ? mask : 0;
        case Op::LessThan: return (a ^ bias) < (b ^ bias) ? mask : 0;
        case Op::LessThanOrEqual: return (a ^ bias) <= (b ^ bias) ? mask : 0;
        case Op::IsNegative: return a & bias ? mask : 0;
        case Op::IsPositive: return a & bias ? 0 : mask;
        case Op::IsNormal: return a ? mask : 0;
        case Op::IsZero: return a ? 0 : mask;
        case Op::IsOddInteger: return a & 1 ? mask : 0;
        case Op::IsEvenInteger: return a & 1 ? 0 : mask;
        case Op::IsFinite:
        case Op::IsInteger: return mask;
        case Op::IsSubnormal:
        case Op::IsNaN:
        case Op::IsInfinity:
        case Op::IsNegativeInfinity:
        case Op::IsPositiveInfinity: return 0;
        case Op::AddSaturate:
        case Op::SubtractSaturate: {
            const bool add = op == Op::AddSaturate;
            const auto value = (add ? a + b : a - b) & mask;
            if (!bias) return add ? (value < a ? mask : value) : (a < b ? 0 : value);
            const bool same = ((a ^ b) & sign) == 0;
            if (same == add && ((a ^ value) & sign)) return a & sign ? sign : sign - 1;
            return value;
        }
        case Op::Sqrt:
            if (a & bias) return 0;
            return static_cast<uint64_t>(std::sqrt(static_cast<double>(a))) & mask;
        case Op::MinMagnitude:
        case Op::MinMagnitudeNumber:
        case Op::MaxMagnitude:
        case Op::MaxMagnitudeNumber: {
            const auto x = apply(Op::Abs, shape, a, 0);
            const auto y = apply(Op::Abs, shape, b, 0);
            const bool maximum = op == Op::MaxMagnitude || op == Op::MaxMagnitudeNumber;
            if (x == y) return maximum ? ((a & bias) ? b : a) : ((a & bias) ? a : b);
            return (maximum ? x > y : x < y) ? a : b;
        }
        case Op::MaxNative:
        case Op::MaxNumber:
        case Op::Max: return (a ^ bias) > (b ^ bias) ? a : b;
        case Op::MinNative:
        case Op::MinNumber:
        case Op::Min: return (a ^ bias) < (b ^ bias) ? a : b;
        case Op::Divide: {
            if (!b) throw StorageError{6, "System.DivideByZeroException"};
            if (!bias) return a / b;
            if (shape.width >= 4 && a == sign && b == mask)
                throw StorageError{6, "System.OverflowException"};
            const auto left = a & sign ? (uint64_t{0} - a) & mask : a;
            const auto right = b & sign ? (uint64_t{0} - b) & mask : b;
            const auto quotient = left / right;
            return (a ^ b) & sign ? (uint64_t{0} - quotient) & mask : quotient;
        }
        default: throw StorageError{3, "unsupported integer vector operation"};
        }
    }

    const Block& block(uint32_t id) const {
        if (!id) return zero_;
        if (id > blocks_.size()) throw StorageError{3, "invalid vector handle"};
        return blocks_[id - 1];
    }

    uint32_t save(const Block& result) {
        if (result == zero_) return 0;
        if (blocks_.size() >= 65536) throw StorageError{7, "vector storage limit"};
        blocks_.push_back(result);
        return static_cast<uint32_t>(blocks_.size());
    }

    Block zero_{};
    std::vector<Block> blocks_;

public:
    struct InvalidIndex {};

    // A view is borrowed only for this invocation. Read the complete source
    // before publishing a new immutable cell, and check the entire destination
    // range before the first store (including TryCopyTo's false path).
    template<class Value, class View, class RangeError>
    Value transfer(const Call& call, Value* self, const std::vector<Value>& args,
                   const View& view, RangeError range_error) {
        const auto op = static_cast<Op>(call.id);
        const bool load = op == Op::FromBuffer;
        const auto& signature = call.signature;
        const auto vector = signature.instance ? call.owner : load ? signature.result : signature.parameters.at(0);
        if (self && vector != Type{self->kind, self->index})
            throw StorageError{3, "invalid vector receiver"};
        const auto shape = layout(vector.token);
        const uint32_t size = view.element_size;
        if (size != 1 && (size != 4 || (shape.tag != 8 && shape.tag != 12)))
            throw StorageError{3, "unsupported vector span type"};
        const Layout storage{shape.size, size, static_cast<uint8_t>(size == 1 ? 5 : 8)};
        const size_t position = load || signature.instance ? 0u : 1u;
        const bool indexed = args.size() > position + 1;
        const auto start = indexed ? args.back().bits : 0u;
        const auto address = signature.parameters.at(position).kind;
        // The Unsafe overloads do not define managed exceptions for an
        // overrun. Reject one before touching any element, including offsets
        // too large to represent in the VM's bounded buffer index.
        if ((address == Kind::ByRef || address == Kind::ByteAddress || address == Kind::SingleAddress) &&
            ((indexed && args.back().high) || start > view.length || storage.count() > view.length - start)) {
            throw StorageError{5, "vector transfer exceeds managed storage"};
        }
        if (!load && indexed && start >= view.length) range_error(u"startIndex");
        if (start > view.length || storage.count() > view.length - start) {
            if (load) {
                const auto kind = signature.parameters.at(position).kind;
                range_error(kind == Kind::Array || kind == Kind::ByteArray || kind == Kind::SingleArray
                            ? u"index" : u"values");
            }
            if (op == Op::TryCopyTo) return Value::number(0);
            throw StorageError{6, "System.ArgumentException"};
        }
        if (load) {
            const Value value{transfer_lanes(vector.token, true, 0, view, start), Kind::IsaValue, vector.token};
            if (self) *self = value;
            return value;
        }
        const auto& input = self ? *self : args.at(0);
        if (vector != Type{input.kind, input.index}) throw StorageError{3, "invalid vector copy source"};
        transfer_lanes(vector.token, false, input.bits, view, start);
        return Value::number(1);
    }

    // A vector cell is an immutable little-endian payload. The view supplies
    // only invocation-scoped, checked access to its backing storage.
    template<class Store>
    void store_lanes(uint32_t token, uint32_t handle, uint32_t width, uint32_t length, const Store& store) const {
        const auto shape = layout(token);
        if (width != shape.width || shape.count() > length)
            throw StorageError{5, "vector transfer exceeds managed storage"};
        const auto& source = block(handle);
        for (uint32_t i = 0; i < shape.count(); ++i) store(i, shape.read(source, i));
    }

    template<class View>
    uint32_t transfer_lanes(uint32_t token, bool load, uint32_t handle, const View& view, uint32_t start) {
        const auto shape = layout(token);
        const auto size = view.element_size;
        if (size != 1 && (size != 4 || (shape.tag != 8 && shape.tag != 12)))
            throw StorageError{3, "unsupported vector element size"};
        const Layout storage{shape.size, size, static_cast<uint8_t>(size == 1 ? 5 : 8)};
        if (start > view.length || storage.count() > view.length - start)
            throw StorageError{5, "vector transfer exceeds managed storage"};
        if (load) {
            Block result{};
            for (uint32_t i = 0; i < storage.count(); ++i)
                storage.write(result, i, static_cast<uint32_t>(view.get(start + i)));
            return save(result);
        }
        const auto& source = block(handle);
        for (uint32_t i = 0; i < storage.count(); ++i) {
            const auto bits = static_cast<uint32_t>(storage.read(source, i));
            int32_t value;
            std::memcpy(&value, &bits, sizeof(value));
            view.set(start + i, value);
        }
        return 0;
    }

    template<class Value>
    Value describe(const Call& call, const Value* self, const std::vector<Value>& args, StringPool& strings) const {
        if (!self || Type{self->kind, self->index} != call.owner)
            throw StorageError{3, "invalid vector receiver"};
        const auto shape = layout(call.owner.token);
        const auto& source = block(self->bits);
        if (static_cast<Op>(call.id) == Op::HashCode) {
            // Hash by value, never by allocation identity. Equals treats all
            // NaNs as equal and the two zero signs as interchangeable.
            uint32_t hash = 0;
            for (uint32_t i = 0; i < shape.count(); ++i) {
                auto bits = shape.read(source, i);
                if (shape.tag == 12 || shape.tag == 13) {
                    if (apply(Op::IsNaN, shape, bits, 0)) bits = shape.mask();
                    else if ((bits & ~shape.sign()) == 0) bits = 0;
                }
                hash = (hash * 33u) ^ static_cast<uint32_t>(bits ^ (bits >> 32));
            }
            return {hash};
        }
        const auto spec = args.empty() || !args.front().bits ? std::u16string_view{} :
                          std::u16string_view(strings.text(args.front().bits));
        if (spec.size() > 64) throw StorageError{7, "vector format limit"};
        const auto tag = static_cast<uint8_t>(shape.tag < 0x18 ? shape.tag :
                         (shape.width == 4 ? 8 : 10) + (shape.tag - 0x18));
        const auto kind = tag == 12 ? Kind::F32 : tag == 13 ? Kind::F64 : tag >= 10 ? Kind::I64 : Kind::I32;
        std::u16string text = u"<";
        for (uint32_t i = 0; i < shape.count(); ++i) {
            if (i) text += u", ";
            const auto lane = scalar_text(tag, shape.scalar(kind, shape.read(source, i)), spec);
            if (text.size() + lane.size() >= 0x800000u) throw StorageError{7, "vector text limit"};
            text += lane;
        }
        text += u'>';
        return {strings.create(text), Kind::String};
    }

    template<class Value>
    Value member(const Call& call, Value* self, const std::vector<Value>& args) {
        const auto op = static_cast<Op>(call.id);
        const auto shape = layout(call.owner.token);
        if (self && call.owner != Type{self->kind, self->index})
            throw StorageError{3, "invalid vector receiver"};
        const auto& arg = args.at(0);
        if (op == Op::BroadcastCtor) {
            Block result{};
            for (uint32_t i = 0; i < shape.count(); ++i) shape.write(result, i, arg.numeric().bits);
            const Value value{save(result), Kind::IsaValue, call.owner.token};
            if (self) *self = value;
            return value;
        }
        if (!self) throw StorageError{3, "missing vector receiver"};
        const auto& left = block(self->bits);
        if (op == Op::Item) {
            if (arg.bits >= shape.count()) throw InvalidIndex{};
            return Value::from(shape.scalar(call.signature.result.kind, shape.read(left, arg.bits)));
        }
        if (op != Op::ValueEquals || call.owner != Type{arg.kind, arg.index})
            throw StorageError{3, "invalid vector instance operation"};
        const auto& right = block(arg.bits);
        // Value equality treats two NaNs as equal. The == operator and
        // EqualsAll instead compare floating lanes with IEEE equality.
        for (uint32_t i = 0; i < shape.count(); ++i) {
            const auto a = shape.read(left, i);
            const auto b = shape.read(right, i);
            if (!apply(Op::Equals, shape, a, b) &&
                !(apply(Op::IsNaN, shape, a, 0) && apply(Op::IsNaN, shape, b, 0))) return Value::number(0);
        }
        return Value::number(1);
    }

    template<class Value>
    Value pair(const Call& call, const std::vector<Value>& args, Value* lower = nullptr, Value* upper = nullptr) {
        const auto op = static_cast<Op>(call.id);
        const bool byref = op == Op::WidenOut;
        const auto output = call.signature.result;
        const auto token = byref ? call.signature.parameters.at(1).token : output.token - isa_detail::vector_count;
        const Type component{Kind::IsaValue, token};
        if (byref && (!lower || !upper || Type{lower->kind, lower->index} != component ||
                      Type{upper->kind, upper->index} != component)) {
            throw StorageError{3, "invalid widening destination"};
        }
        // Evaluate both halves before publishing either destination. The caller
        // can pass the same writable variable to both out parameters.
        Call single = call;
        single.signature.parameters.resize(1);
        single.signature.result = component;
        const std::vector<Value> input{args.at(0)};
        single.id = static_cast<uint32_t>(op == Op::SinCos ? Op::Sin : Op::WidenLower);
        const auto first = invoke(single, input);
        single.id = static_cast<uint32_t>(op == Op::SinCos ? Op::Cos : Op::WidenUpper);
        const auto second = invoke(single, input);
        if (byref) {
            *lower = first;
            *upper = second;
            return {};
        }
        // Both handles are immutable. Copying a tuple copies the two handles,
        // so stfld on one copy cannot change the other's fields.
        Value tuple{first.bits, Kind::IsaValue, output.token};
        tuple.high = second.bits;
        return tuple;
    }

    template<class Value>
    Value invoke(const Call& call, const std::vector<Value>& args) {
        const auto op = static_cast<Op>(call.id);
        const auto output = call.signature.result;
        const bool vector_result = output.kind == Kind::IsaValue;
        const auto shape = layout(vector_result ? output.token : call.signature.parameters.at(0).token);
        for (size_t i = 0; i < args.size(); ++i) {
            const auto type = call.signature.parameters.at(i);
            if (type.kind == Kind::IsaValue || args[i].kind == Kind::IsaValue) {
                if (type != Type{args[i].kind, args[i].index}) throw StorageError{3, "invalid vector argument"};
                (void)layout(type.token);
            }
        }
        const auto whole = [&](size_t i) -> const Block& {
            if (args.at(i).kind != Kind::IsaValue) throw StorageError{3, "expected vector operand"};
            return block(args[i].bits);
        };
        const auto lane = [&](size_t i, uint32_t n) {
            const auto& arg = args.at(i);
            return arg.kind == Kind::IsaValue ? shape.read(block(arg.bits), n) : arg.numeric().bits;
        };
        const auto scalar = [&](uint64_t bits) { return Value::from(shape.scalar(output.kind, bits)); };
        const auto make_index = [&](uint32_t n) -> uint64_t {
            if (shape.tag == 12) return floating_bits(static_cast<float>(n));
            if (shape.tag == 13) return floating_bits(static_cast<double>(n));
            return n;
        };
        Block result{};
        const auto count = shape.count();
        const auto half = shape.size / 2;
        switch (op) {
        case Op::Convert:
        case Op::ConvertNative: {
            const auto source = layout(args.at(0).index);
            if (source.size != shape.size || source.width != shape.width)
                throw StorageError{3, "invalid vector conversion"};
            for (uint32_t i = 0; i < count; ++i) {
                const auto value = source.read(whole(0), i);
                const auto bits = shape.width == 4 ? convert_lane<float>(shape, source, value, op == Op::ConvertNative)
                                                   : convert_lane<double>(shape, source, value, op == Op::ConvertNative);
                shape.write(result, i, bits);
            }
            break;
        }
        case Op::FusedMultiplyAdd:
        case Op::MultiplyAddEstimate:
        case Op::Lerp:
            for (uint32_t i = 0; i < count; ++i) {
                const auto bits = shape.tag == 12 ? ternary<float>(op, lane(0, i), lane(1, i), lane(2, i))
                                                  : ternary<double>(op, lane(0, i), lane(1, i), lane(2, i));
                shape.write(result, i, bits);
            }
            break;
        case Op::ExtractMostSignificantBits: {
            uint64_t bits = 0;
            for (uint32_t i = 0; i < count; ++i) {
                if (lane(0, i) & shape.sign()) bits |= uint64_t{1} << i;
            }
            return Value::from(Number{output.kind, bits});
        }
        case Op::Resize: {
            // AsVectorN and AsVector retain the low bytes and zero-extend.
            const auto input = layout(args.at(0).index);
            if (input.tag != shape.tag) throw StorageError{3, "invalid vector element conversion"};
            std::copy_n(whole(0).begin(), std::min(input.size, shape.size), result.begin());
            break;
        }
        case Op::Extend:
            if (layout(args.at(0).index).size != half) throw StorageError{3, "invalid vector extension"};
            std::copy_n(whole(0).begin(), half, result.begin());
            break;
        case Op::ConditionalSelect:
            for (uint32_t i = 0; i < count; ++i) {
                const auto mask = lane(0, i);
                shape.write(result, i, (mask & lane(1, i)) | (~mask & lane(2, i)));
            }
            break;
        case Op::Clamp:
        case Op::ClampNative:
            for (uint32_t i = 0; i < count; ++i) {
                const auto low = apply(op == Op::Clamp ? Op::Max : Op::MaxNative, shape, lane(0, i), lane(1, i));
                shape.write(result, i, apply(op == Op::Clamp ? Op::Min : Op::MinNative, shape, low, lane(2, i)));
            }
            break;
        case Op::Any:
        case Op::AnyWhereAllBitsSet:
        case Op::All:
        case Op::AllWhereAllBitsSet:
        case Op::None:
        case Op::NoneWhereAllBitsSet:
        case Op::IndexOf:
        case Op::IndexOfWhereAllBitsSet:
        case Op::LastIndexOf:
        case Op::LastIndexOfWhereAllBitsSet:
        case Op::Count:
        case Op::CountWhereAllBitsSet: {
            int32_t first = -1, last = -1, matches = 0;
            for (uint32_t i = 0; i < count; ++i) {
                const bool equal = args.size() == 1 ? lane(0, i) == shape.mask() :
                                    apply(Op::Equals, shape, lane(0, i), lane(1, i)) != 0;
                if (equal) {
                    last = static_cast<int32_t>(i);
                    if (!matches) first = last;
                    ++matches;
                }
            }
            if (op == Op::IndexOf || op == Op::IndexOfWhereAllBitsSet) return Value::number(first);
            if (op == Op::LastIndexOf || op == Op::LastIndexOfWhereAllBitsSet) return Value::number(last);
            if (op == Op::Count || op == Op::CountWhereAllBitsSet) return Value::number(matches);
            if (op == Op::All || op == Op::AllWhereAllBitsSet)
                return Value::number(static_cast<uint32_t>(matches) == count);
            if (op == Op::None || op == Op::NoneWhereAllBitsSet) return Value::number(matches == 0);
            return Value::number(matches != 0);
        }
        case Op::Zero: break;
        case Op::AllBitsSet:
            std::fill_n(result.begin(), shape.size, uint8_t{0xff});
            break;
        case Op::One:
        case Op::Indices:
            for (uint32_t i = 0; i < count; ++i)
                shape.write(result, i, make_index(op == Op::One ? 1u : i));
            break;
        case Op::CreateSequence:
            for (uint32_t i = 0; i < count; ++i) {
                const auto product = apply(Op::Multiply, shape, make_index(i), lane(1, i));
                shape.write(result, i, apply(Op::Add, shape, lane(0, i), product));
            }
            break;
        case Op::Create:
            if (args.at(0).kind == Kind::IsaValue) {
                const auto input = layout(args[0].index);
                if (input.tag != shape.tag || !input.size || input.size > half ||
                    shape.size % input.size || args.size() > 2 ||
                    (args.size() == 2 && (input.size != half || args[1].index != args[0].index)))
                    throw StorageError{3, "invalid vector block"};
                for (uint32_t offset = 0; offset < shape.size; offset += input.size) {
                    const auto& block = whole(args.size() == 1 ? 0u : offset / input.size);
                    std::copy_n(block.begin(), input.size, result.begin() + offset);
                }
            } else {
                if (args.size() != 1 && args.size() != count) throw StorageError{3, "invalid vector length"};
                for (uint32_t i = 0; i < count; ++i)
                    shape.write(result, i, lane(args.size() == 1 ? 0u : i, i));
            }
            break;
        case Op::CreateScalar:
        case Op::CreateScalarUnsafe:
            // Unspecified upper lanes never expose host memory.
            shape.write(result, 0, lane(0, 0));
            break;
        case Op::As:
        case Op::Copy:
            if (layout(args.at(0).index).size != shape.size) throw StorageError{3, "invalid vector cast"};
            return {args[0].bits, Kind::IsaValue, output.token};
        case Op::ToScalar: return scalar(lane(0, 0));
        case Op::GetElement:
        case Op::WithElement: {
            const auto index = args.at(1).bits;
            if (index >= count) throw InvalidIndex{};
            if (op == Op::GetElement) return scalar(lane(0, index));
            result = whole(0);
            shape.write(result, index, lane(2, 0));
            break;
        }
        case Op::GetLower:
        case Op::GetUpper:
            if (layout(args.at(0).index).size != shape.size * 2)
                throw StorageError{3, "invalid vector half"};
            std::copy_n(whole(0).begin() + (op == Op::GetLower ? 0u : shape.size), shape.size, result.begin());
            break;
        case Op::Shuffle:
            for (uint32_t i = 0; i < count; ++i) {
                // Signed negative indices, viewed as unsigned, are out of
                // bounds as well. Such lanes keep the default value.
                const auto index = lane(1, i);
                if (index < count) shape.write(result, i, lane(0, static_cast<uint32_t>(index)));
            }
            break;
        case Op::NarrowWithSaturation:
        case Op::Narrow: {
            const auto source = layout(args.at(0).index);
            if (source.size != shape.size || source.width != shape.width * 2)
                throw StorageError{3, "invalid narrowing shape"};
            for (uint32_t i = 0; i < count; ++i) {
                auto value = source.read(whole(i / source.count()), i % source.count());
                if (shape.tag == 12) {
                    double wide;
                    std::memcpy(&wide, &value, sizeof(wide));
                    value = floating_bits(static_cast<float>(wide));
                } else if (op == Op::NarrowWithSaturation) {
                    if (!source.signed_lane()) {
                        value = std::min(value, shape.mask());
                    } else if (value & source.sign()) {
                        if (((uint64_t{0} - value) & source.mask()) > shape.sign()) value = shape.sign();
                    } else if (value >= shape.sign()) {
                        value = shape.sign() - 1;
                    }
                }
                shape.write(result, i, value);
            }
            break;
        }
        case Op::WidenLower:
        case Op::WidenUpper: {
            const auto source = layout(args.at(0).index);
            if (source.size != shape.size || source.width * 2 != shape.width)
                throw StorageError{3, "invalid widening shape"};
            const uint32_t first = op == Op::WidenUpper ? count : 0;
            for (uint32_t i = 0; i < count; ++i) {
                auto value = source.read(whole(0), first + i);
                if (shape.tag == 13) {
                    float narrow;
                    std::memcpy(&narrow, &value, sizeof(narrow));
                    value = floating_bits(static_cast<double>(narrow));
                } else if (source.signed_lane() && (value & source.sign())) {
                    value |= ~source.mask();
                }
                shape.write(result, i, value);
            }
            break;
        }
        case Op::WithLower:
        case Op::WithUpper:
            if (layout(args.at(1).index).size != half) throw StorageError{3, "invalid replacement vector half"};
            result = whole(0);
            std::copy_n(whole(1).begin(), half, result.begin() + (op == Op::WithLower ? 0u : half));
            break;
        case Op::Sum:
        case Op::Dot: {
            // The software path sums each Vector64 from positive zero and
            // combines adjacent halves. A flat fold changes floating results.
            std::array<uint64_t, 8> parts{};
            for (uint32_t i = 0; i < count; ++i) {
                const auto term = op == Op::Dot ? apply(Op::Multiply, shape, lane(0, i), lane(1, i))
                                                : lane(0, i);
                auto& part = parts[i * shape.width / 8];
                part = apply(Op::Add, shape, part, term);
            }
            for (uint32_t n = shape.size / 8; n > 1; n /= 2) {
                for (uint32_t i = 0; i < n / 2; ++i)
                    parts[i] = apply(Op::Add, shape, parts[2 * i], parts[2 * i + 1]);
            }
            return scalar(parts[0]);
        }
        case Op::GreaterThanAll:
        case Op::GreaterThanAny:
        case Op::LessThanAll:
        case Op::LessThanAny:
        case Op::GreaterThanOrEqualAll:
        case Op::GreaterThanOrEqualAny:
        case Op::LessThanOrEqualAll:
        case Op::LessThanOrEqualAny:
        case Op::EqualsAll:
        case Op::EqualsAny:
        case Op::NotEqualsAll: {
            auto compare = Op::Equals;
            if (op == Op::GreaterThanAll || op == Op::GreaterThanAny)
                compare = Op::GreaterThan;
            if (op == Op::LessThanAll || op == Op::LessThanAny)
                compare = Op::LessThan;
            if (op == Op::GreaterThanOrEqualAll || op == Op::GreaterThanOrEqualAny)
                compare = Op::GreaterThanOrEqual;
            if (op == Op::LessThanOrEqualAll || op == Op::LessThanOrEqualAny)
                compare = Op::LessThanOrEqual;
            const bool any = op == Op::EqualsAny || op == Op::GreaterThanAny || op == Op::LessThanAny ||
                             op == Op::GreaterThanOrEqualAny || op == Op::LessThanOrEqualAny;
            for (uint32_t i = 0; i < count; ++i) {
                const bool match = apply(compare, shape, lane(0, i), lane(1, i)) != 0;
                if (match == any) return Value::number(any || op == Op::NotEqualsAll);
            }
            return Value::number(!any && op != Op::NotEqualsAll);
        }
        default: {
            // Non-generic relational overloads can return integer masks
            // for floating operands. Interpret the bits using the input tag.
            const auto input = args.at(0).kind == Kind::IsaValue ? layout(args[0].index) : shape;
            if (input.width != shape.width || input.size != shape.size)
                throw StorageError{3, "invalid vector lane width"};
            for (uint32_t i = 0; i < count; ++i) {
                const auto right = args.size() == 1 ? 0 : lane(1, i);
                shape.write(result, i, apply(op, input, lane(0, i), right));
            }
            break;
        }
        }
        return {save(result), Kind::IsaValue, output.token};
    }

private:
    template<class T>
    static uint64_t floating_bits(T value) {
        uint64_t bits = 0;
        std::memcpy(&bits, &value, sizeof(T));
        return bits;
    }
};

}  // namespace novaclr::vm::typed

#endif
