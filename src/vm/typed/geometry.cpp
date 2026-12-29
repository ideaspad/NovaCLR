#include "vm/typed/geometry.h"
#include "vm/typed/builder.h"
#include "vm/typed/color_value.h"
#include "vm/typed/storage.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>

namespace novaclr::vm::typed {
namespace {
enum Tag : uint8_t {
    Void = 1, Bool, Byte = 5, Int = 8, Real = 12, String = 14, Midpoint = 17,
    Point = 21, PointF, Size, SizeF, Rectangle, RectangleF, V2, V3, V4,
    Mat3, Mat4, Quat, Plane, Object, OutMat3, OutMat4, OutQuat, OutV3
};
constexpr std::string_view names[]{"Point", "PointF", "Size", "SizeF", "Rectangle", "RectangleF"};
struct Member {
    Tag owner;
    std::string_view name;
    bool instance;
    Tag result;
    Tag args[16];
};
constexpr Member specific_members[] = {
#include "vm/typed/geometry_members.inc"
#include "vm/typed/geometry_transform_members.inc"
    {V2, ".ctor", true, Void, {Real, Real}},
    {V2, "Create", false, V2, {Real, Real}},
    {V2, "Cross", false, Real, {V2, V2}},
    {V2, "Reflect", false, V2, {V2, V2}},
    {V2, "Shuffle", false, V2, {V2, Byte, Byte}},
    {V3, "Shuffle", false, V3, {V3, Byte, Byte, Byte}},
    {V4, "Shuffle", false, V4, {V4, Byte, Byte, Byte, Byte}},
    {V3, "Reflect", false, V3, {V3, V3}},
    {V3, ".ctor", true, Void, {V2, Real}},
    {V3, ".ctor", true, Void, {Real, Real, Real}},
    {V3, "Create", false, V3, {V2, Real}},
    {V3, "Create", false, V3, {Real, Real, Real}},
    {V3, "Cross", false, V3, {V3, V3}},
    {V4, "Cross", false, V4, {V4, V4}},
    {V3, "get_UnitZ", false, V3, {}},
    {V4, "get_UnitZ", false, V4, {}},
    {V4, ".ctor", true, Void, {V3, Real}},
    {V4, ".ctor", true, Void, {V2, Real, Real}},
    {V4, ".ctor", true, Void, {Real, Real, Real, Real}},
    {V4, "Create", false, V4, {V3, Real}},
    {V4, "Create", false, V4, {V2, Real, Real}},
    {V4, "Create", false, V4, {Real, Real, Real, Real}},
    {V4, "get_UnitW", false, V4, {}},
};

template<Tag V>
constexpr Member vector_members[] = {
    {V, ".ctor", true, Void, {Real}},
    {V, "Abs", false, V, {V}},
    {V, "Add", false, V, {V, V}},
    {V, "All", false, Bool, {V, Real}},
    {V, "AllWhereAllBitsSet", false, Bool, {V}},
    {V, "AndNot", false, V, {V, V}},
    {V, "Any", false, Bool, {V, Real}},
    {V, "AnyWhereAllBitsSet", false, Bool, {V}},
    {V, "BitwiseAnd", false, V, {V, V}},
    {V, "BitwiseOr", false, V, {V, V}},
    {V, "Clamp", false, V, {V, V, V}},
    {V, "ClampNative", false, V, {V, V, V}},
    {V, "ConditionalSelect", false, V, {V, V, V}},
    {V, "CopySign", false, V, {V, V}},
    {V, "Cos", false, V, {V}},
    {V, "Count", false, Int, {V, Real}},
    {V, "CountWhereAllBitsSet", false, Int, {V}},
    {V, "Create", false, V, {Real}},
    {V, "CreateScalar", false, V, {Real}},
    {V, "DegreesToRadians", false, V, {V}},
    {V, "Distance", false, Real, {V, V}},
    {V, "DistanceSquared", false, Real, {V, V}},
    {V, "Divide", false, V, {V, Real}},
    {V, "Divide", false, V, {V, V}},
    {V, "Dot", false, Real, {V, V}},
    {V, "Equals", false, V, {V, V}},
    {V, "Equals", true, Bool, {Object}},
    {V, "Equals", true, Bool, {V}},
    {V, "EqualsAll", false, Bool, {V, V}},
    {V, "EqualsAny", false, Bool, {V, V}},
    {V, "Exp", false, V, {V}},
    {V, "FusedMultiplyAdd", false, V, {V, V, V}},
    {V, "GreaterThan", false, V, {V, V}},
    {V, "GreaterThanAll", false, Bool, {V, V}},
    {V, "GreaterThanAny", false, Bool, {V, V}},
    {V, "GreaterThanOrEqual", false, V, {V, V}},
    {V, "GreaterThanOrEqualAll", false, Bool, {V, V}},
    {V, "GreaterThanOrEqualAny", false, Bool, {V, V}},
    {V, "Hypot", false, V, {V, V}},
    {V, "IndexOf", false, Int, {V, Real}},
    {V, "IndexOfWhereAllBitsSet", false, Int, {V}},
    {V, "IsEvenInteger", false, V, {V}},
    {V, "IsFinite", false, V, {V}},
    {V, "IsInfinity", false, V, {V}},
    {V, "IsInteger", false, V, {V}},
    {V, "IsNaN", false, V, {V}},
    {V, "IsNegative", false, V, {V}},
    {V, "IsNegativeInfinity", false, V, {V}},
    {V, "IsNormal", false, V, {V}},
    {V, "IsOddInteger", false, V, {V}},
    {V, "IsPositive", false, V, {V}},
    {V, "IsPositiveInfinity", false, V, {V}},
    {V, "IsSubnormal", false, V, {V}},
    {V, "IsZero", false, V, {V}},
    {V, "LastIndexOf", false, Int, {V, Real}},
    {V, "LastIndexOfWhereAllBitsSet", false, Int, {V}},
    {V, "Length", true, Real, {}},
    {V, "LengthSquared", true, Real, {}},
    {V, "Lerp", false, V, {V, V, Real}},
    {V, "Lerp", false, V, {V, V, V}},
    {V, "LessThan", false, V, {V, V}},
    {V, "LessThanAll", false, Bool, {V, V}},
    {V, "LessThanAny", false, Bool, {V, V}},
    {V, "LessThanOrEqual", false, V, {V, V}},
    {V, "LessThanOrEqualAll", false, Bool, {V, V}},
    {V, "LessThanOrEqualAny", false, Bool, {V, V}},
    {V, "Log", false, V, {V}},
    {V, "Log2", false, V, {V}},
    {V, "Max", false, V, {V, V}},
    {V, "MaxMagnitude", false, V, {V, V}},
    {V, "MaxMagnitudeNumber", false, V, {V, V}},
    {V, "MaxNative", false, V, {V, V}},
    {V, "MaxNumber", false, V, {V, V}},
    {V, "Min", false, V, {V, V}},
    {V, "MinMagnitude", false, V, {V, V}},
    {V, "MinMagnitudeNumber", false, V, {V, V}},
    {V, "MinNative", false, V, {V, V}},
    {V, "MinNumber", false, V, {V, V}},
    {V, "Multiply", false, V, {Real, V}},
    {V, "Multiply", false, V, {V, Real}},
    {V, "Multiply", false, V, {V, V}},
    {V, "MultiplyAddEstimate", false, V, {V, V, V}},
    {V, "Negate", false, V, {V}},
    {V, "None", false, Bool, {V, Real}},
    {V, "NoneWhereAllBitsSet", false, Bool, {V}},
    {V, "Normalize", false, V, {V}},
    {V, "OnesComplement", false, V, {V}},
    {V, "RadiansToDegrees", false, V, {V}},
    {V, "Round", false, V, {V}},
    {V, "Round", false, V, {V, Midpoint}},
    {V, "Sin", false, V, {V}},
    {V, "SquareRoot", false, V, {V}},
    {V, "Subtract", false, V, {V, V}},
    {V, "Sum", false, Real, {V}},
    {V, "Truncate", false, V, {V}},
    {V, "Xor", false, V, {V, V}},
    {V, "op_Addition", false, V, {V, V}},
    {V, "op_BitwiseAnd", false, V, {V, V}},
    {V, "op_BitwiseOr", false, V, {V, V}},
    {V, "op_Division", false, V, {V, Real}},
    {V, "op_Division", false, V, {V, V}},
    {V, "op_Equality", false, Bool, {V, V}},
    {V, "op_ExclusiveOr", false, V, {V, V}},
    {V, "op_Inequality", false, Bool, {V, V}},
    {V, "op_LeftShift", false, V, {V, Int}},
    {V, "op_Multiply", false, V, {Real, V}},
    {V, "op_Multiply", false, V, {V, Real}},
    {V, "op_Multiply", false, V, {V, V}},
    {V, "op_OnesComplement", false, V, {V}},
    {V, "op_RightShift", false, V, {V, Int}},
    {V, "op_Subtraction", false, V, {V, V}},
    {V, "op_UnaryNegation", false, V, {V}},
    {V, "op_UnaryPlus", false, V, {V}},
    {V, "op_UnsignedRightShift", false, V, {V, Int}},
    {V, "get_AllBitsSet", false, V, {}},
    {V, "get_E", false, V, {}},
    {V, "get_Epsilon", false, V, {}},
    {V, "get_Item", true, Real, {Int}},
    {V, "set_Item", true, Void, {Int, Real}},
    {V, "ToString", true, String, {}},
    {V, "GetHashCode", true, Int, {}},
    {V, "get_NaN", false, V, {}},
    {V, "get_NegativeInfinity", false, V, {}},
    {V, "get_NegativeZero", false, V, {}},
    {V, "get_One", false, V, {}},
    {V, "get_Pi", false, V, {}},
    {V, "get_PositiveInfinity", false, V, {}},
    {V, "get_Tau", false, V, {}},
    {V, "get_UnitX", false, V, {}},
    {V, "get_UnitY", false, V, {}},
    {V, "get_Zero", false, V, {}},
};

constexpr auto members = [] {
    std::array<Member, std::size(specific_members) + 3 * std::size(vector_members<V2>)> table{};
    size_t i = 0;
    for (auto m : specific_members) table[i++] = m;
    for (auto m : vector_members<V2>) table[i++] = m;
    for (auto m : vector_members<V3>) table[i++] = m;
    for (auto m : vector_members<V4>) table[i++] = m;
    return table;
}();
Type type(Tag tag) {
    if (tag == String) return {Kind::String};
    if (tag == Object) return {Kind::Object};
    if (tag >= OutMat3) {
        constexpr Tag targets[] = {Mat3, Mat4, Quat, V3};
        return {Kind::GeometryAddress, targets[tag - OutMat3]};
    }
    if (tag >= Point) return {Kind::GeometryValue, tag};
    return {tag == Void ? Kind::Void : tag == Real ? Kind::F32 : Kind::I32};
}

bool match(Shape& shape, const Module& m, Tag tag) {
    if (tag == Midpoint) return shape.take({0x11}) && shape.runtime("MidpointRounding");
    if (tag == Object) return shape.take({0x1c});
    if (tag >= OutMat3) return shape.take({0x10}) && match(shape, m, static_cast<Tag>(type(tag).token));
    if (tag < Point) return shape.take({static_cast<uint8_t>(tag)});
    uint32_t token;
    return shape.take({0x11}) && shape.type_ref(token) && geometry_type(m, token & 0xffffff) == type(tag);
}

using Values = std::array<double, 4>;
bool real(Tag t) { return t == Real || t == SizeF || t == PointF || t == RectangleF || (t >= V2 && t <= Plane); }

double decode(uint32_t bits, bool fp) {
    if (!fp) return static_cast<int32_t>(bits);
    float f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

uint32_t encode(double number, bool fp) {
    if (!fp) return static_cast<uint32_t>(static_cast<int64_t>(number));
    float f = static_cast<float>(number);
    uint32_t bits;
    std::memcpy(&bits, &f, sizeof(bits));
    return bits;
}

double narrow(double n, bool fp) { return decode(encode(n, fp), fp); }
// System.Math propagates either NaN and distinguishes the signs of equal zeros.
double extreme(double x, double y, bool maximum) {
    if (std::isnan(x)) return x;
    if (std::isnan(y)) return y;
    if (x == y) return std::signbit(x) == maximum ? y : x;
    return (x > y) == maximum ? x : y;
}

double convert(double n, std::string_view op) {
    if (std::isnan(n)) return 0;
    if (op == "Round") n = std::nearbyint(n);
    else if (op == "Ceiling") n = std::ceil(n);
    return std::clamp(n, static_cast<double>(INT32_MIN), static_cast<double>(INT32_MAX));
}

#include "vm/typed/geometry_vector.inc"
#include "vm/typed/geometry_transform.inc"

}  // namespace

Type geometry_type(const Module& module, uint32_t row) {
    for (uint32_t i = 0; i < std::size(names); ++i) {
        if (assembly_type_ref(module, row, names[i], "System.Drawing", drawing_identity))
            return {Kind::GeometryValue, Point + i};
    }
    constexpr std::string_view vectors[] = {"Vector2", "Vector3", "Vector4", "Matrix3x2", "Matrix4x4",
                                            "Quaternion", "Plane"};
    constexpr auto identity = "System.Numerics.Vectors, Version=10.0.0.0, Culture=neutral, "
                              "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    for (uint32_t i = 0; i < std::size(vectors); ++i) {
        if (assembly_type_ref(module, row, vectors[i], "System.Numerics", identity))
            return {Kind::GeometryValue, V2 + i};
    }
    return {};
}

bool bind_geometry_field(const Module& m, uint32_t token, Call& call) {
    const auto& t = m.tables;
    const auto row = token & 0xffffff;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 1) return false;
    const auto owner = geometry_type(m, parent >> 3);
    const auto name = t.string(t.get(10, row, 1));
    if (owner.kind == Kind::GeometryValue && owner.token >= V2) {
        uint32_t index = 0;
        Tag result = Real;
        if (owner.token == Mat3 || owner.token == Mat4) {
            const auto cols = owner.token == Mat3 ? 2u : 4u;
            if (name.size() != 3 || name[0] != 'M' || name[1] < '1' || name[2] < '1' ||
                name[1] > (owner.token == Mat3 ? '3' : '4') || name[2] > (owner.token == Mat3 ? '2' : '4')) return false;
            index = static_cast<uint32_t>(name[1] - '1') * cols + static_cast<uint32_t>(name[2] - '1');
        } else if (owner.token == Plane) {
            if (name == "Normal") result = V3;
            else if (name == "D") index = 3;
            else return false;
        } else {
            const auto component = std::string_view("XYZW").find(name);
            if (name.size() != 1 || component >= (owner.token == Quat ? 4u : owner.token - V2 + 2u)) return false;
            index = static_cast<uint32_t>(component);
        }
        Shape field(m, t.blob(t.get(10, row, 2)));
        if (!field.take({6}) || !match(field, m, result) || !field.end()) return false;
        call = {{type(result), {}, true}, owner, token, Builtin::GeometryField, index};
        return true;
    }
    if (name != "Empty") return false;
    if (owner.kind == Kind::Void || owner.token >= V2) return false;
    Shape sig(m, t.blob(t.get(10, row, 2)));
    if (!sig.take({6}) || !match(sig, m, static_cast<Tag>(owner.token)) || !sig.end()) return false;
    call = {{owner, {}, false}, {}, token, Builtin::GeometryField, 0};
    return true;
}

namespace {
bool bind_member(const Module& module, Type owner, uint32_t token, std::string_view name,
                 const Shape& original, bool constrained, Call& call) {
    if (owner.kind == Kind::Void) return false;
    for (uint32_t i = 0; i < std::size(members); ++i) {
        const auto& m = members[i];
        if (owner.token != m.owner || name != m.name) continue;
        if (constrained && name != "ToString" && name != "GetHashCode" &&
            !(name == "Equals" && m.args[0] == Object)) continue;
        auto shape = original;
        uint8_t n = 0;
        for (auto tag : m.args) if (tag) ++n;
        const uint8_t cc = m.instance ? 0x20 : 0;
        if (!shape.take({cc, n}) || !match(shape, module, m.result)) continue;
        Signature sig{type(m.result), {}, m.instance};
        for (auto arg : m.args) {
            if (!arg || !match(shape, module, arg)) break;
            sig.parameters.push_back(type(arg));
        }
        if (sig.parameters.size() != n || !shape.end()) continue;
        call = {std::move(sig), m.instance ? owner : Type{}, token, Builtin::Geometry, i};
        return true;
    }
    return false;
}

std::u16string format(Tag tag, const Geometry::Components& components) {
    const auto part = [&](size_t i) { return builder_scalar(real(tag) ? Real : Int, components[i]); };
    if (tag >= V2) {
        auto result = u"<" + part(0) + u", " + part(1);
        if (tag >= V3) result += u", " + part(2);
        if (tag == V4) result += u", " + part(3);
        return result + u">";
    }
    if (tag == Size || tag == SizeF) return u"{Width=" + part(0) + u", Height=" + part(1) + u"}";
    auto text = u"{X=" + part(0) + (tag == PointF ? u", Y=" : u",Y=") + part(1);
    if (tag == Rectangle || tag == RectangleF) text += u",Width=" + part(2) + u",Height=" + part(3);
    return text + u"}";
}

uint32_t hash_components(Tag tag, const Geometry::Components& values) {
    uint32_t hash = tag;
    for (const auto bits : values) {
        // Equal values must hash equally, including both representations of zero.
        const auto part = tag >= V2 && (bits & 0x7fffffff) > 0x7f800000 ? 0x7fc00000u :
                          real(tag) && (bits << 1) == 0 ? 0u : bits;
        hash = (hash * 16777619u) ^ part;
    }
    return hash;
}
}  // namespace

bool bind_geometry(const BindingRequest& req, Call& call) {
    if ((req.parent & 7) != 1 || req.instantiated || req.method_arity ||
        req.int_comparer || req.forwarding_exception) return false;
    return bind_member(req.module, geometry_type(req.module, req.parent >> 3), req.token,
                       req.name, req.shape, false, call);
}

bool bind_constrained_geometry(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& t = module.tables;
    const auto row = token & 0xffffff;
    if (token >> 24 != 10 || !row || row > t.count(10) || constraint >> 24 != 1) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    return bind_member(module, geometry_type(module, constraint & 0xffffff), token,
                       t.string(t.get(10, row, 1)), Shape(module, t.blob(t.get(10, row, 2))), true, result);
}

bool geometry_ctor(const Call& call) {
    return call.id < std::size(members) && members[call.id].name == ".ctor";
}
bool geometry_readonly(const Call& call) {
    return call.id < std::size(members) && members[call.id].result != Void;
}

static uint32_t geometry_words(uint32_t token) {
    if (token < Point || token > Plane) throw StorageError{3, "invalid geometry tag"};
    return token == Mat4 ? 16u : token == Mat3 ? 6u : 4u;
}

uint32_t Geometry::box(Storage& storage, uint32_t token, uint32_t id) const {
    const auto count = geometry_words(token);
    std::array<uint32_t, 16> words{};
    if (id) {
        if (id >= values_.size() || (count + 3) / 4 > values_.size() - id)
            throw StorageError{3, "invalid geometry value"};
        for (uint32_t i = 0; i < count; ++i) words[i] = values_[id + i / 4][i % 4];
    }
    return storage.box_geometry(token, words, count);
}

uint64_t Geometry::unbox(const Storage& storage, uint32_t ref) {
    const auto header = storage.unbox_i64(ref, Kind::GeometryValue);
    const auto token = static_cast<uint32_t>(header >> 32);
    const auto count = geometry_words(token);
    std::array<uint32_t, 16> words{};
    storage.read_geometry(ref, words, count);
    const uint64_t tag = uint64_t{token} << 32;
    if (std::all_of(words.begin(), words.end(), [](uint32_t x) { return !x; })) return tag;
    const uint32_t slots = (count + 3) / 4;
    if (values_.size() > 1048576 - slots) throw StorageError{7, "geometry snapshot budget exhausted"};
    const auto id = static_cast<uint32_t>(values_.size());
    values_.resize(id + slots);
    for (uint32_t i = 0; i < count; ++i) values_[id + i / 4][i % 4] = words[i];
    return tag | id;
}

Number Geometry::invoke_box(uint64_t box, bool hash, StringPool& strings) const {
    const auto tag = static_cast<Tag>(box >> 32);
    if (tag >= Mat3) return transform::describe(tag, static_cast<uint32_t>(box), values_, hash, strings);
    const auto& components = values_.at(static_cast<uint32_t>(box));
    if (hash) return {Kind::I32, hash_components(tag, components)};
    return {Kind::String, strings.create(format(tag, components))};
}

bool Geometry::equal_boxes(uint64_t left, uint64_t right) const {
    if ((left >> 32) != (right >> 32)) return false;
    if ((left >> 32) >= Mat3) {
        const auto tag = static_cast<Tag>(left >> 32);
        return transform::equal(transform::load(values_, static_cast<uint32_t>(left), tag),
                                transform::load(values_, static_cast<uint32_t>(right), tag), tag, true);
    }
    const bool fp = real(static_cast<Tag>(left >> 32));
    const auto& a = values_.at(static_cast<uint32_t>(left));
    const auto& b = values_.at(static_cast<uint32_t>(right));
    for (size_t i = 0; i < a.size(); ++i) {
        if ((left >> 32) >= V2 && std::isnan(decode(a[i], fp)) && std::isnan(decode(b[i], fp))) continue;
        if (decode(a[i], fp) != decode(b[i], fp)) return false;
    }
    return true;
}

Number Geometry::field(const Call& call, uint32_t& receiver, const Number* write) {
    const auto owner = static_cast<Tag>(call.owner.token);
    auto current = transform::load(values_, receiver, owner);
    const bool normal = call.signature.result.kind == Kind::GeometryValue;
    if (!write) {
        if (normal) return {Kind::GeometryValue, transform::save(values_, current, V3)};
        return {Kind::F32, transform::bits(current.at(call.id))};
    }
    if (normal) {
        const auto vector = transform::load(values_, static_cast<uint32_t>(write->bits), V3);
        std::copy_n(vector.begin(), 3, current.begin());
    } else {
        current.at(call.id) = transform::component(static_cast<uint32_t>(write->bits));
    }
    receiver = transform::save(values_, current, owner);
    return {};
}

Number Geometry::invoke(const Call& call, uint32_t& receiver, Number* args, StringPool& strings) {
    const auto& m = members[call.id];
    const auto op = m.name;
    if (m.owner >= Mat3 && (op == "ToString" || op == "GetHashCode"))
        return transform::describe(m.owner, receiver, values_, op == "GetHashCode", strings);
    if (op == "ToString") return {Kind::String, strings.create(format(m.owner, values_.at(receiver)))};
    if (op == "GetHashCode") return {Kind::I32, hash_components(m.owner, values_.at(receiver))};
    if (op == "Equals" && m.args[0] == Object) {
        const auto self = (uint64_t{m.owner} << 32) | receiver;
        return {Kind::I32, args[0].kind == Kind::GeometryValue && equal_boxes(self, args[0].bits) ? 1u : 0u};
    }
    if (m.owner >= Mat3 || op == "Transform" || op == "TransformNormal")
        return transform::invoke(m, receiver, args, values_);
    if (m.owner >= V2) return invoke_vector(m, receiver, args, values_);
    const bool ctor = geometry_ctor(call);
    const auto result = ctor ? m.owner : m.result;
    const bool rect = m.owner == Rectangle || m.owner == RectangleF;
    const bool fp = real(m.owner);
    const auto load = [&](uint32_t id, Tag tag) {
        Values out{};
        if (tag < Point) out[0] = decode(id, real(tag));
        else {
            if (id >= values_.size()) throw GeometryError{"System.InvalidOperationException"};
            for (size_t i = 0; i < 4; ++i) out[i] = decode(values_[id][i], real(tag));
        }
        return out;
    };
    const auto put = [&](Values data, Tag tag) {
        Components bits{};
        for (size_t i = 0; i < 4; ++i) bits[i] = encode(data[i], real(tag));
        if (bits == Components{}) return 0u;
        if (values_.size() >= 1048576) throw GeometryError{"System.OutOfMemoryException"};
        values_.push_back(bits);
        return static_cast<uint32_t>(values_.size() - 1);
    };
    const auto arg = [&](size_t i) { return load(static_cast<uint32_t>(args[i].bits), m.args[i]); };
    const auto truth = [](bool test) { return Number{Kind::I32, test ? 1u : 0u}; };
    const auto a = m.args[0] ? arg(0) : Values{};
    const auto b = m.args[1] ? arg(1) : Values{};
    auto v = m.instance ? load(receiver, m.owner) : a;
    const auto scalar = [&](double n) { return Number{fp ? Kind::F32 : Kind::I32, encode(n, fp)}; };
    const auto sum = [&](double x, double y) { return narrow(x + y, fp); };
    const auto pair = [&]() { return m.args[0] >= Point ? a : Values{a[0], b[0]}; };
    if (ctor || op == "FromLTRB") {
        if (m.owner == Point && m.args[0] == Int && !m.args[1]) {
            const auto bits = static_cast<uint32_t>(args[0].bits);
            v = {double(static_cast<int16_t>(bits)), double(static_cast<int16_t>(bits >> 16))};
        } else if (!rect) v = pair();
        else if (m.args[0] >= Point) v = {a[0], a[1], b[0], b[1]};
        else {
            v = {a[0], b[0], arg(2)[0], arg(3)[0]};
            if (!ctor) { v[2] -= v[0]; v[3] -= v[1]; }
        }
    } else if (op == "get_IsEmpty") {
        if (m.owner == RectangleF) return truth(v[2] <= 0 || v[3] <= 0);
        return truth(v == Values{});
    } else if (op == "get_Right" || op == "get_Bottom") {
        const auto i = op == "get_Right" ? 0 : 1;
        return scalar(sum(v[i], v[i + 2]));
    } else if (op.substr(0, 4) == "get_" || op.substr(0, 4) == "set_") {
        const auto name = op.substr(4);
        const auto i = (rect && (name == "Width" || name == "Height" || name == "Size") ? 2 : 0) +
                       (name == "Y" || name == "Top" || name == "Height" ? 1 : 0);
        const bool two = name == "Size" || name == "Location";
        if (result == Void) {
            v[i] = a[0];
            if (two) v[i + 1] = a[1];
        } else if (two) v = {v[i], v[i + 1]};
        else return scalar(v[i]);
    } else if (op == "op_Equality" || op == "Equals" || op == "op_Inequality") {
        return truth((v == (m.instance ? a : b)) != (op == "op_Inequality"));
    } else if (op == "Offset") {
        const auto d = pair();
        v[0] += d[0]; v[1] += d[1];
    } else if (op == "Inflate") {
        const auto d = m.instance ? pair() : Values{b[0], arg(2)[0]};
        for (size_t i = 0; i < 2; ++i) {
            v[i] -= d[i];
            v[i + 2] += narrow(2 * d[i], fp);
        }
    } else if (op == "Contains") {
        const auto d = pair();
        const auto right = sum(v[0], v[2]);
        const auto bottom = sum(v[1], v[3]);
        if (!(v[0] <= d[0] && v[1] <= d[1])) return truth(false);
        if (m.args[0] == m.owner) return truth(sum(d[0], d[2]) <= right && sum(d[1], d[3]) <= bottom);
        return truth(d[0] < right && d[1] < bottom);
    } else if (op == "Intersect" || op == "Union" || op == "IntersectsWith") {
        const auto other = m.instance ? a : b;
        const bool join = op == "Union";
        for (size_t i = 0; i < 2; ++i) {
            const double x = v[i], y = other[i];
            const double u = sum(x, v[i + 2]), w = sum(y, other[i + 2]);
            if (op == "IntersectsWith" && !(x < w && y < u)) return truth(false);
            const auto lo = extreme(x, y, !join);
            const auto hi = extreme(u, w, join);
            if (!join && op != "IntersectsWith" && !(lo <= hi)) { v = {}; break; }
            v[i] = lo;
            v[i + 2] = hi - lo;
        }
        if (op == "IntersectsWith") return truth(true);
    } else if (op == "Add" || op == "op_Addition" || op == "Subtract" || op == "op_Subtraction") {
        const bool add = op == "Add" || op == "op_Addition";
        for (size_t i = 0; i < 2; ++i) v[i] += add ? b[i] : -b[i];
    } else if (op == "op_Multiply" || op == "op_Division") {
        const bool left = m.args[0] >= Point;
        const auto factor = left ? b[0] : a[0];
        v = left ? a : b;
        for (size_t i = 0; i < 2; ++i) {
            if (real(result)) {
                const auto x = static_cast<float>(v[i]), y = static_cast<float>(factor);
                v[i] = op == "op_Multiply" ? x * y : x / y;
            } else if (op == "op_Multiply") {
                v[i] = static_cast<int32_t>(encode(v[i], false) * encode(factor, false));
            } else {
                if (!factor) throw GeometryError{"System.DivideByZeroException"};
                if (v[i] == INT32_MIN && factor == -1) throw GeometryError{"System.OverflowException"};
                v[i] = std::trunc(v[i] / factor);
            }
        }
    } else if (op == "Ceiling" || op == "Round" || op == "Truncate" || op == "ToSize") {
        for (auto& n : v) n = convert(n, op);
    } else if (op != "op_Explicit" && op != "op_Implicit" && op != "ToPointF") {
        throw GeometryError{"System.InvalidOperationException"};
    }
    const auto id = put(v, result == Void ? m.owner : result);
    if (m.result == Void) receiver = id;
    return {Kind::GeometryValue, id};
}

}  // namespace novaclr::vm::typed
