#ifndef NOVACLR_VM_TYPED_GEOMETRY_BRIDGE_H
#define NOVACLR_VM_TYPED_GEOMETRY_BRIDGE_H

#include "vm/typed/geometry.h"
#include "vm/typed/geometry_pair.h"
#include "vm/typed/vector_value.h"

#include <algorithm>
#include <utility>

namespace novaclr::vm::typed {

// Geometry snapshots and SIMD blocks have separate handle spaces. The
// original MemberRef determines the dimensions and direction of each copy.
class GeometryBridge {
    friend class SingleBuffer;
    enum ShapeId : uint8_t { Invalid, Scalar, V2, V3, V4, Plane, Quaternion, Fixed };
    enum Operation : uint32_t { Convert, Get, With, Mask, First, CreateScalar, Format, SinCos };
    static constexpr uint32_t marker = 0x47000000u;

    struct Operand {
        Type type{};
        ShapeId id = Invalid;
        uint32_t count() const {
            return id == Invalid ? 0u : id >= V4 ? 4u : static_cast<uint32_t>(id);
        }
        bool vector() const { return id >= V2 && id <= V4; }
    };

    static Operand geometry(const Module& module, uint32_t row) {
        const auto type = geometry_type(module, row);
        if (type.kind != Kind::GeometryValue) return {};
        const auto name = module.tables.string(module.tables.get(1, row, 1));
        if (name == "Vector2") return {type, V2};
        if (name == "Vector3") return {type, V3};
        if (name == "Vector4") return {type, V4};
        if (name == "Plane") return {type, Plane};
        if (name == "Quaternion") return {type, Quaternion};
        return {};
    }

    static Operand operand(Shape& sig) {
        uint32_t ref = 0;
        if (sig.take({0x11})) {
            if (!sig.type_ref(ref)) return {};
            return geometry(sig.module(), ref & 0xffffffu);
        }
        const auto token = isa_detail::vector_token(sig);
        constexpr auto lanes = isa_detail::element_count;
        if (!token || (token - 1) / lanes != 1 || isa_detail::elements[(token - 1) % lanes].tag != 12)
            return {};
        return {{Kind::IsaValue, token}, Fixed};
    }

    static bool conversion(std::string_view name, bool fixed, Operand from, Operand to) {
        if (from.id == Invalid || to.id == Invalid || from.id == to.id ||
            (from.id == Fixed || to.id == Fixed) != fixed) return false;
        if (to.id == Fixed)
            return name == "AsVector128" ||
                   (name == "AsVector128Unsafe" && (from.id == V2 || from.id == V3));
        if (to.id == Plane || to.id == Quaternion)
            return (from.id == Fixed || from.id == V4) && name == (to.id == Plane ? "AsPlane" : "AsQuaternion");
        if (from.id == Plane || from.id == Quaternion) return to.id == V4 && name == "AsVector4";
        if (to.id == V2) return name == "AsVector2";
        if (to.id == V3) return name == "AsVector3" || (from.id == V2 && name == "AsVector3Unsafe");
        return to.id == V4 && (name == "AsVector4" || (from.id != Fixed && name == "AsVector4Unsafe"));
    }

public:
    static bool bind(const BindingRequest& req, Call& call) {
        if ((req.parent & 7u) != 1 || req.instantiated || req.method_arity ||
            req.int_comparer || req.forwarding_exception) return false;
        const auto name = req.name;
        const auto row = req.parent >> 3;
        auto sig = req.shape;
        const auto set = [&](Operation op, Operand input, Operand output, std::vector<Type> args) {
            const auto id = marker | (input.count() << 8) | (output.count() << 4) | op;
            call = {{output.type, std::move(args), false}, {}, req.token, Builtin::VectorOp, id};
            return true;
        };
        const Operand scalar{{Kind::F32}, Scalar};
        const Type integer{Kind::I32};
        if (name == "SinCos") {
            const auto owner = geometry(req.module, row);
            if (!owner.vector() || !sig.take({0, 1}) || geometry_pair::signature(sig) != owner.type ||
                operand(sig).type != owner.type || !sig.end()) return false;
            call = {{geometry_pair::pair(owner.type), {owner.type}, false}, {}, req.token,
                    Builtin::VectorOp, marker | (owner.count() << 8) | SinCos};
            return true;
        }
        if (name == "ToString") {
            const auto owner = geometry(req.module, row);
            if (!owner.vector()) return false;
            std::vector<Type> args{{Kind::String}};
            if (!sig.end({0x20, 1, 14, 14})) {
                if (!sig.take({0x20, 2, 14, 14, 0x12}) || !sig.runtime("IFormatProvider") || !sig.end())
                    return false;
                args.push_back({Kind::InvariantCulture});
            }
            call = {{{Kind::String}, std::move(args), true}, owner.type, req.token, Builtin::VectorOp,
                    marker | (owner.count() << 8) | Format};
            return true;
        }
        if (name == "CreateScalarUnsafe") {
            const auto owner = geometry(req.module, row);
            if (!owner.vector() || !sig.take({0, 1}) || operand(sig).type != owner.type || !sig.end({12}))
                return false;
            return set(CreateScalar, scalar, owner, {scalar.type});
        }
        const bool convert = name.substr(0, 2) == "As";
        const bool mask = name == "ExtractMostSignificantBits";
        const bool get = name == "GetElement";
        const bool change = name == "WithElement";
        if (!convert && !mask && !get && !change && name != "ToScalar") return false;
        const bool fixed = hardware_detail::vector_bytes(req.module, row, false) == 16;
        if (!hardware_detail::numerics_vector(req.module, row, false) && (!convert || !fixed)) return false;
        if (convert) {
            if (!sig.take({0, 1})) return false;
            const auto output = operand(sig);
            const auto input = operand(sig);
            return sig.end() && conversion(name, fixed, input, output) && set(Convert, input, output, {input.type});
        }
        if (change) {
            if (!sig.take({0, 3})) return false;
            const auto output = operand(sig);
            if (!output.vector() || operand(sig).type != output.type || !sig.end({8, 12})) return false;
            return set(With, output, output, {output.type, integer, scalar.type});
        }
        if (!sig.take({0, static_cast<uint8_t>(get ? 2 : 1), static_cast<uint8_t>(mask ? 9 : 12)})) return false;
        const auto input = operand(sig);
        if (!input.vector()) return false;
        if (get) return sig.end({8}) && set(Get, input, scalar, {input.type, integer});
        return sig.end() && set(mask ? Mask : First, input, mask ? Operand{integer, Scalar} : scalar, {input.type});
    }

    static bool handles(uint32_t id) { return (id & 0xfffff000u) == marker; }

    template<class Value>
    static Value format(const Call& call, const std::vector<Value>& args, const Geometry& geo,
                        const Value& self, StringPool& strings) {
        if (self.kind != Kind::GeometryValue || call.owner.kind != Kind::GeometryValue ||
            (call.id & 15) != Format) throw StorageError{3, "invalid vector format receiver"};
        const auto count = (call.id >> 8) & 15;
        const auto& value = geo.values_.at(self.bits);
        const auto spec = args.at(0).bits ? std::u16string_view(strings.text(args[0].bits)) : std::u16string_view{};
        if (spec.size() > 64) throw StorageError{7, "vector format limit"};
        std::u16string text = u"<";
        for (uint32_t i = 0; i < count; ++i) {
            if (i) text += u", ";
            text += scalar_text(12, {Kind::F32, value.at(i)}, spec);
        }
        text += u'>';
        return {strings.create(text), Kind::String};
    }

    template<class Value>
    static Value invoke(const Call& call, const std::vector<Value>& args, Geometry& geo, VectorValues& vectors,
                        std::vector<std::array<Number, 2>>& pairs) {
        const auto op = static_cast<Operation>(call.id & 15);
        const auto count = (call.id >> 8) & 15;
        const auto width = (call.id >> 4) & 15;
        const auto& item = args.at(0);
        const auto source = call.signature.parameters.at(0);
        const auto target = call.signature.result;
        if (op == SinCos) {
            if (count < 2 || count > 4 || source.kind != Kind::GeometryValue || item.kind != source.kind ||
                target != geometry_pair::pair(source)) throw StorageError{3, "invalid vector pair"};
            if (pairs.size() >= 65536) throw StorageError{7, "native pair storage limit"};
            if (geo.values_.size() > 1048574) throw StorageError{6, "System.OutOfMemoryException"};
            const auto input = geo.values_.at(item.bits);
            const VectorValues::Layout shape{count * 4, 4, 12};
            const auto component = [&](VectorOp operation) {
                Geometry::Components output{};
                for (uint32_t i = 0; i < count; ++i)
                    output[i] = static_cast<uint32_t>(VectorValues::apply(operation, shape, input[i], 0));
                const auto handle = static_cast<uint32_t>(geo.values_.size());
                geo.values_.push_back(output);
                return Number{Kind::GeometryValue, handle};
            };
            pairs.push_back({component(VectorOp::Sin), component(VectorOp::Cos)});
            return {static_cast<uint32_t>(pairs.size()), Kind::NativePair};
        }
        if (!count || count > 4 || !width || width > 4 || source.kind != item.kind)
            throw StorageError{3, "invalid vector conversion"};
        Geometry::Components data{};
        if (source.kind == Kind::IsaValue) {
            if (item.index != source.token) throw StorageError{3, "invalid SIMD handle type"};
            const auto shape = VectorValues::layout(source.token);
            const auto& block = vectors.block(item.bits);
            for (uint32_t i = 0; i < count; ++i) data[i] = static_cast<uint32_t>(shape.read(block, i));
        } else if (op == CreateScalar) {
            data[0] = item.bits;
        } else {
            std::copy_n(geo.values_.at(item.bits).begin(), count, data.begin());
        }
        if (op == Mask) {
            uint32_t mask = 0;
            for (uint32_t i = 0; i < count; ++i) mask |= (data[i] >> 31) << i;
            return {mask};
        }
        if (op == First) return {data[0], Kind::F32};
        if (op == Get || op == With) {
            const auto index = args.at(1).bits;
            if (count == 4 && index >= count) throw StorageError{6, "System.ArgumentOutOfRangeException"};
            if (index >= count) throw VectorValues::InvalidIndex{};
            if (op == Get) return {data[index], Kind::F32};
            data[index] = args.at(2).bits;
        }
        // Preserve all four bytes of each selected component, including NaN
        // payloads and signed zeros. Discarded components must not leak through
        // a later widening conversion or participate in equality.
        std::fill(data.begin() + width, data.end(), 0u);
        if (target.kind == Kind::IsaValue) {
            VectorValues::Block block{};
            const auto shape = VectorValues::layout(target.token);
            for (uint32_t i = 0; i < width; ++i) shape.write(block, i, data[i]);
            return {vectors.save(block), Kind::IsaValue, target.token};
        }
        if (data == Geometry::Components{}) return {0, Kind::GeometryValue};
        if (geo.values_.size() >= 1048576) throw StorageError{6, "System.OutOfMemoryException"};
        const auto handle = static_cast<uint32_t>(geo.values_.size());
        geo.values_.push_back(data);
        return {handle, Kind::GeometryValue};
    }
};

}  // namespace novaclr::vm::typed
#endif
