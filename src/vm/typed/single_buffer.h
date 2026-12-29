#ifndef NOVACLR_VM_TYPED_SINGLE_BUFFER_H
#define NOVACLR_VM_TYPED_SINGLE_BUFFER_H

#include "vm/typed/geometry_bridge.h"

namespace novaclr::vm::typed {

// Managed Single arrays share Storage's 32-bit cells. A distinct verifier
// kind prevents passing their bit patterns to Int32[] methods or ref int.
class SingleBuffer {
    using Bridge = GeometryBridge;
    enum Op : uint32_t {
        Array, AsReadOnly, Length, Empty, Item, Slice,
        EmptySpan, EmptyArray, ToArray, Clear, Fill, SpanCopy, TrySpanCopy,
        Load, Store, Construct, Create, Copy, TryCopy
    };
    static constexpr Type integer{Kind::I32}, array{Kind::SingleArray};
    static constexpr Type span{Kind::SingleSpan}, readonly_span{Kind::ReadOnlySingleSpan};
    static constexpr Type address{Kind::SingleAddress};

    static bool span_member(const BindingRequest& req, Call& call) {
        const auto& t = req.module.tables;
        const auto row = req.parent >> 3;
        if (!row || row > t.count(27)) return false;
        Shape owner(req.module, t.blob(t.get(27, row, 0)));
        if (!owner.take({0x15, 0x11})) return false;
        const bool ro = owner.runtime("ReadOnlySpan`1");
        if ((!ro && !owner.runtime("Span`1")) || !owner.end({1, 12})) return false;
        const auto type = ro ? readonly_span : span;
        const auto name = ro ? "ReadOnlySpan`1" : "Span`1";
        const auto set = [&](Op op, Type result, std::vector<Type> parameters, bool instance = true) {
            call = {{result, std::move(parameters), instance}, instance ? type : Type{},
                    req.token, Builtin::SingleBuffer, op};
            return true;
        };
        auto sig = req.shape;
        if (req.name == "op_Implicit" && sig.take({0, 1, 0x15, 0x11})) {
            auto same = sig;
            if (same.runtime(name) && same.end({1, 0x13, 0, 0x1d, 0x13, 0}))
                return set(Array, type, {array}, false);
            if (!ro && sig.runtime("ReadOnlySpan`1") && sig.take({1, 0x13, 0, 0x15, 0x11}) &&
                sig.runtime("Span`1") && sig.end({1, 0x13, 0}))
                return set(AsReadOnly, readonly_span, {span}, false);
        }
        if (req.name == ".ctor") {
            if (sig.end({0x20, 1, 1, 0x1d, 0x13, 0})) return set(Array, {}, {array});
            if (sig.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8})) return set(Array, {}, {array, integer, integer});
        }
        if (req.name == "get_Length" && sig.end({0x20, 0, 8})) return set(Length, integer, {});
        if (req.name == "get_IsEmpty" && sig.end({0x20, 0, 2})) return set(Empty, integer, {});
        if (req.name == "get_Empty" && sig.take({0, 0, 0x15, 0x11}) && sig.runtime(name) && sig.end({1, 0x13, 0}))
            return set(EmptySpan, type, {}, false);
        if (req.name == "ToArray" && sig.end({0x20, 0, 0x1d, 0x13, 0})) return set(ToArray, array, {});
        if (!ro && req.name == "Clear" && sig.end({0x20, 0, 1})) return set(Clear, {}, {});
        if (!ro && req.name == "Fill" && sig.end({0x20, 1, 1, 0x13, 0})) return set(Fill, {}, {{Kind::F32}});
        if (req.name == "CopyTo" || req.name == "TryCopyTo") {
            const bool attempt = req.name == "TryCopyTo";
            if (sig.take({0x20, 1, static_cast<uint8_t>(attempt ? 2 : 1), 0x15, 0x11}) &&
                sig.runtime("Span`1") && sig.end({1, 0x13, 0}))
                return set(attempt ? TrySpanCopy : SpanCopy, attempt ? integer : Type{}, {span});
        }
        if (req.name == "get_Item" && sig.take({0x20, 1}) &&
            (!ro || (sig.take({0x1f}) && sig.runtime("InAttribute", "System.Runtime.InteropServices"))) &&
            sig.end({0x10, 0x13, 0, 8})) return set(Item, address, {integer});
        if (req.name == "Slice") {
            for (const auto n : {uint8_t{1}, uint8_t{2}}) {
                auto s = sig;
                if (s.take({0x20, n, 0x15, 0x11}) && s.runtime(name) &&
                    s.take({1, 0x13, 0, 8}) && (n == 1 ? s.end() : s.end({8})))
                    return set(Slice, type, std::vector<Type>(n, integer));
            }
        }
        return false;
    }

public:
    static bool bind(const BindingRequest& req, Call& call) {
        if (req.int_comparer || req.forwarding_exception) return false;
        const auto row = req.parent >> 3;
        auto sig = req.shape;
        if (req.instantiated || req.method_arity) {
            if ((req.parent & 7) == 1 && req.method_arity == 1 && req.method_argument_tag == 12 &&
                req.name == "Empty" && runtime_type(req.module, row, "Array") &&
                sig.end({0x10, 1, 0, 0x1d, 0x1e, 0})) {
                call = {{array, {}, false}, {}, req.token, Builtin::SingleBuffer, EmptyArray};
                return true;
            }
            if ((req.parent & 7) != 1 || req.method_arity != 1 || req.method_argument_tag != 12 ||
                req.name != "AsSpan" || !assembly_type_ref(req.module, row, "MemoryExtensions", "System",
                    "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0"))
                return false;
            for (uint8_t n = 1; n <= 3; ++n) {
                auto s = sig;
                if (!s.take({0x10, 1, n, 0x15, 0x11}) || !s.runtime("Span`1") ||
                    !s.take({1, 0x1e, 0, 0x1d, 0x1e, 0}) ||
                    !(n == 1 ? s.end() : n == 2 ? s.end({8}) : s.end({8, 8}))) continue;
                std::vector<Type> params(n, integer);
                params[0] = array;
                call = {{span, std::move(params), false}, {}, req.token, Builtin::SingleBuffer, Array};
                return true;
            }
            return false;
        }
        if ((req.parent & 7) == 4) return span_member(req, call);
        if ((req.parent & 7) != 1) return false;
        const auto name = req.name;
        const bool store = name == "StoreUnsafe";
        const bool load = name == "LoadUnsafe";
        const bool ctor = name == ".ctor";
        const bool create = name == "Create";
        const bool attempt = name == "TryCopyTo";
        if (!store && !load && !ctor && !create && !attempt && name != "CopyTo") return false;
        const bool instance = !store && !load && !create;
        if (!sig.take({static_cast<uint8_t>(instance ? 0x20 : 0)})) return false;
        const uint8_t arity = store ? 2 : 1;
        const bool offset = !sig.take({arity});
        if (offset && !sig.take({static_cast<uint8_t>(arity + 1)})) return false;
        if (!load && !create && !sig.take({static_cast<uint8_t>(attempt ? 2 : 1)})) return false;
        if (store && !hardware_detail::numerics_vector(req.module, row, false)) return false;
        const auto shape = store ? Bridge::operand(sig) : Bridge::geometry(req.module, row);
        if (!shape.vector() || ((load || create) && Bridge::operand(sig).type != shape.type)) return false;
        const auto set = [&](Op op, std::vector<Type> params) {
            const auto result = load || create ? shape.type : attempt ? integer : Type{};
            call = {{result, std::move(params), instance}, instance ? shape.type : Type{}, req.token,
                    Builtin::SingleBuffer, (shape.count() << 8) | op};
            return true;
        };
        if (store || load) {
            if (!sig.take({0x10, 12}) || !(offset ? sig.end({0x19}) : sig.end())) return false;
            std::vector<Type> params;
            if (store) params.push_back(shape.type);
            params.push_back(address);
            if (offset) params.push_back({sizeof(void*) == 8 ? Kind::I64 : Kind::I32});
            return set(load ? Load : Store, std::move(params));
        }
        if (!ctor && !create && !attempt && sig.take({0x1d, 12})) {
            if (offset) return sig.end({8}) && set(Copy, {array, integer});
            return sig.end() && set(Copy, {array});
        }
        if (offset || !sig.take({0x15, 0x11}) || !sig.runtime((ctor || create) ? "ReadOnlySpan`1" : "Span`1") ||
            !sig.end({1, 12})) return false;
        if (ctor || create) return set(ctor ? Construct : Create, {readonly_span});
        return set(attempt ? TryCopy : Copy, {span});
    }

    struct ShortDestination {};

    template<class Value, class StorageType, class Site, class RangeError>
    static Value invoke(const Call& call, const std::vector<Value>& args, Value* self, Geometry& geo,
                        StorageType& storage, uint32_t& empty_array, Site site, RangeError range_error) {
        const auto op = static_cast<Op>(call.id & 0xffu);
        const auto width = call.id >> 8;
        const auto publish = [&](Value value) {
            if (self) *self = value;
            return value;
        };
        if (op == Array || op == Slice || op == AsReadOnly) {
            Value result = op == Slice ? *self : args.at(0);
            result.kind = call.signature.result.kind == Kind::Void ? call.owner.kind : call.signature.result.kind;
            if (op == Array) {
                result.count = result.bits ? static_cast<uint32_t>(storage.length(result.bits)) : 0u;
                result.index = 0;
            }
            const auto first = op == Slice ? 0u : 1u;
            if (args.size() > first) {
                const auto start = args.at(first).bits;
                const auto length = args.size() == first + 2 ? args.back().bits : result.count - start;
                if (start > result.count || length > result.count - start)
                    throw StorageError{6, "System.ArgumentOutOfRangeException"};
                result.index += start;
                result.count = length;
            }
            return op == Array ? publish(result) : result;
        }
        if (op == Length) return {self->count};
        if (op == Empty) return {self->count == 0};
        if (op == EmptySpan) return {0, call.signature.result.kind};
        if (op == EmptyArray || (op == ToArray && !self->count)) {
            if (!empty_array) empty_array = storage.array(0);
            return {empty_array, Kind::SingleArray};
        }
        if (op == Fill || op == Clear) {
            if (self->kind != Kind::SingleSpan || self->read_only) site.error(3, "readonly Single span");
            const auto bits = op == Clear ? 0 : args.at(0).integer();
            for (uint32_t i = 0; i < self->count; ++i)
                storage.set_element(self->bits, static_cast<int32_t>(self->index + i), bits);
            return {};
        }
        if (op == SpanCopy || op == TrySpanCopy || op == ToArray) {
            const auto dest = op == ToArray ?
                Value{storage.array(static_cast<int32_t>(self->count)), Kind::SingleSpan, 0, 0, false, self->count}
                : args.at(0);
            if (dest.kind != Kind::SingleSpan || dest.read_only) site.error(3, "readonly Single span");
            if (dest.count < self->count) {
                if (op == TrySpanCopy) return {0};
                throw ShortDestination{};
            }
            // Match memmove semantics, including partially overlapping slices.
            const bool reverse = dest.bits == self->bits && dest.index > self->index;
            for (uint32_t n = 0; n < self->count; ++n) {
                const auto i = reverse ? self->count - n - 1 : n;
                storage.set_element(dest.bits, static_cast<int32_t>(dest.index + i),
                    storage.element(self->bits, static_cast<int32_t>(self->index + i)));
            }
            if (op == ToArray) return {dest.bits, Kind::SingleArray};
            return {1};
        }
        if (op == Item) {
            const auto i = args.at(0).bits;
            if (i >= self->count) throw StorageError{6, "System.IndexOutOfRangeException"};
            return {self->bits, Kind::SingleAddress, self->index + i, 0, self->kind == Kind::ReadOnlySingleSpan};
        }
        const auto& buffer = args.at(op == Store ? 1 : 0);
        auto start = buffer.index;
        auto count = buffer.count;
        if (op == Load || op == Store) {
            if (buffer.kind != Kind::SingleAddress || (op == Store && buffer.read_only))
                site.error(3, "invalid Single vector address");
            const auto length = static_cast<uint32_t>(storage.length(buffer.bits));
            const auto offset = args.size() == (op == Store ? 3u : 2u) ? args.back().numeric().bits : 0;
            // Prove the complete range before any element is read or written.
            if (start > length || offset > length - start || width > length - start - offset)
                site.error(5, "vector range outside managed Single array");
            start += static_cast<uint32_t>(offset);
            count = width;
        } else if (call.signature.parameters.front() == array) {
            site.nonnull(buffer);
            count = static_cast<uint32_t>(storage.length(buffer.bits));
            start = args.size() == 2 ? args.at(1).bits : 0;
            if (args.size() == 2 && start >= count) range_error(u"startIndex");
            count -= start;
        }
        if (op == Load || op == Create || op == Construct) {
            if (count < width) range_error(u"values");
            Geometry::Components data{};
            for (uint32_t i = 0; i < width; ++i)
                data[i] = static_cast<uint32_t>(storage.element(buffer.bits, static_cast<int32_t>(start + i)));
            if (geo.values_.size() >= 1048576) throw StorageError{6, "System.OutOfMemoryException"};
            const auto handle = static_cast<uint32_t>(geo.values_.size());
            geo.values_.push_back(data);
            return publish({handle, Kind::GeometryValue});
        }
        if (count < width) {
            if (op == TryCopy) return {0};
            throw ShortDestination{};
        }
        const auto& data = geo.values_.at(op == Store ? args.at(0).bits : self->bits);
        for (uint32_t i = 0; i < width; ++i) {
            const Value lane{data[i], Kind::F32};
            storage.set_element(buffer.bits, static_cast<int32_t>(start + i), lane.integer());
        }
        return {op == TryCopy ? 1u : 0u};
    }
};

}  // namespace novaclr::vm::typed
#endif
