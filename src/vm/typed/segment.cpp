#include "vm/typed/segment.h"

#include "interp/arithmetic.h"
#include "vm/typed/binary.h"

namespace novaclr::vm::typed {
namespace {

enum class Op : uint32_t {
    Construct, Convert, Empty, Array, Offset, Count, Item, Set, Slice, CopyArray,
    CopySegment, ToArray, Equals, EqualsObject, Equal, NotEqual, HashCode,
    GetEnumerator, MoveNext, Current, Dispose
};

constexpr Type segment{Kind::Segment};
constexpr Type array{Kind::Array};
constexpr Type i32{Kind::I32};

bool enumerator(const Module& module, Shape& shape) {
    uint32_t token = 0;
    if (!shape.type_ref(token)) return false;
    const auto& t = module.tables;
    const auto rid = token & 0xffffffu;
    const auto scope = t.get(1, rid, 0);
    return (scope & 3u) == 3 && runtime_type(module, scope >> 2, "ArraySegment`1") &&
           t.string(t.get(1, rid, 1)) == "Enumerator" && t.string(t.get(1, rid, 2)).empty();
}

bool owner(const BindingRequest& request, Type& type) {
    const auto& tables = request.module.tables;
    const auto rid = request.parent >> 3;
    if ((request.parent & 7u) != 4 || !rid || rid > tables.count(27)) return false;
    Shape parent(request.module, tables.blob(tables.get(27, rid, 0)));
    if (!parent.take({0x15, 0x11})) return false;
    auto copy = parent;
    if (enumerator(request.module, copy) && copy.end({1, 8})) {
        type = {Kind::SegmentEnumerator};
        return true;
    }
    if (!parent.runtime("ArraySegment`1")) return false;
    if (parent.end({1, 5})) {
        type = {Kind::ByteSegment};
        return true;
    }
    return parent.end({1, 8});
}

// The closed owner specifies Int32 or Byte, but the MemberRef still spells !0.
bool view(Shape& shape) {
    return shape.take({0x15, 0x11}) && shape.runtime("ArraySegment`1") &&
           shape.take({1, 0x13, 0});
}

Number integer(int32_t value) {
    return {Kind::I32, static_cast<uint32_t>(value)};
}

[[noreturn]] void out_of_range() {
    throw StorageError{6, "System.ArgumentOutOfRangeException"};
}

[[noreturn]] void invalid_view() {
    throw StorageError{6, "System.InvalidOperationException"};
}

// A separate descriptor pool keeps byte handles out of the managed
// Int32 heap's root set, even when both pools allocate the same numeric ID.
struct ByteStorage {
    Bytes& bytes;
    uint32_t array(int32_t count) { return bytes.create(count); }
    int32_t length(uint32_t id) const { return static_cast<int32_t>(bytes.size(id)); }
    int32_t element(uint32_t id, int32_t i) const { return bytes.read(id, i); }
    void set_element(uint32_t id, int32_t i, int32_t value) { bytes.write(id, i, static_cast<uint8_t>(value)); }
    void copy(uint32_t from, int32_t start, uint32_t to, int32_t offset, int32_t count) {
        if (!to) throw StorageError{6, "System.ArgumentNullException"};
        if (offset < 0) out_of_range();
        if (count > length(to) - offset) throw StorageError{6, "System.ArgumentException"};
        const bool backwards = from == to && offset > start;
        for (int32_t i = 0; i < count; ++i) {
            const auto index = backwards ? count - i - 1 : i;
            bytes.write(to, offset + index, bytes.read(from, start + index));
        }
    }
};

}  // namespace

bool bind_segment(const BindingRequest& request, Call& result) {
    auto type = segment;
    if (request.instantiated || !owner(request, type)) return false;
    const auto bind = [&](Op op, Type output, std::initializer_list<Type> args = {}, bool instance = true) {
        result = {{output, std::vector<Type>(args), instance}, type, request.token,
                  Builtin::Segment, static_cast<uint32_t>(op)};
        if (type.kind == Kind::ByteSegment) {
            const auto project = [](Type& t) {
                if (t == array) t = {Kind::ByteArray};
                else if (t == segment) t = {Kind::ByteSegment};
            };
            project(result.signature.result);
            for (auto& parameter : result.signature.parameters) project(parameter);
        }
        return true;
    };
    const auto name = request.name;
    auto s = request.shape;
    if (type.kind == Kind::SegmentEnumerator) {
        if (name == "MoveNext" && s.end({0x20, 0, 2})) return bind(Op::MoveNext, i32);
        if (name == "get_Current" && s.end({0x20, 0, 0x13, 0})) return bind(Op::Current, i32);
        if (name == "Dispose" && s.end({0x20, 0, 1})) return bind(Op::Dispose, {});
        return false;
    }
    if (type == segment && name == "GetEnumerator" && s.take({0x20, 0, 0x15, 0x11}) &&
        enumerator(request.module, s) && s.end({1, 0x13, 0})) {
        return bind(Op::GetEnumerator, {Kind::SegmentEnumerator});
    }
    if (name == ".ctor") {
        if (s.end({0x20, 1, 1, 0x1d, 0x13, 0})) return bind(Op::Construct, {}, {array});
        if (s.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8})) return bind(Op::Construct, {}, {array, i32, i32});
    } else if (name == "op_Implicit" && s.take({0, 1}) && view(s) && s.end({0x1d, 0x13, 0})) {
        return bind(Op::Convert, segment, {array}, false);
    } else if (name == "get_Empty" && s.take({0, 0}) && view(s) && s.end()) {
        return bind(Op::Empty, segment, {}, false);
    } else if (name == "get_Array" && s.end({0x20, 0, 0x1d, 0x13, 0})) {
        return bind(Op::Array, array);
    } else if (name == "get_Offset" && s.end({0x20, 0, 8})) {
        return bind(Op::Offset, i32);
    } else if (name == "get_Count" && s.end({0x20, 0, 8})) {
        return bind(Op::Count, i32);
    } else if (name == "get_Item" && s.end({0x20, 1, 0x13, 0, 8})) {
        return bind(Op::Item, i32, {i32});
    } else if (name == "set_Item" && s.end({0x20, 2, 1, 8, 0x13, 0})) {
        return bind(Op::Set, {}, {i32, i32});
    } else if (name == "Slice") {
        auto short_form = s;
        if (short_form.take({0x20, 1}) && view(short_form) && short_form.end({8})) {
            return bind(Op::Slice, segment, {i32});
        }
        if (s.take({0x20, 2}) && view(s) && s.end({8, 8})) return bind(Op::Slice, segment, {i32, i32});
    } else if (name == "CopyTo") {
        if (s.end({0x20, 1, 1, 0x1d, 0x13, 0})) return bind(Op::CopyArray, {}, {array});
        if (s.end({0x20, 2, 1, 0x1d, 0x13, 0, 8})) return bind(Op::CopyArray, {}, {array, i32});
        if (s.take({0x20, 1, 1}) && view(s) && s.end()) return bind(Op::CopySegment, {}, {segment});
    } else if (name == "ToArray" && s.end({0x20, 0, 0x1d, 0x13, 0})) {
        return bind(Op::ToArray, array);
    } else if (name == "Equals") {
        if (s.end({0x20, 1, 2, 0x1c})) return bind(Op::EqualsObject, i32, {{Kind::Object}});
        if (s.take({0x20, 1, 2}) && view(s) && s.end()) return bind(Op::Equals, i32, {segment});
    } else if (name == "GetHashCode" && s.end({0x20, 0, 8})) {
        return bind(Op::HashCode, i32);
    } else if ((name == "op_Equality" || name == "op_Inequality") &&
               s.take({0, 2, 2}) && view(s) && view(s) && s.end()) {
        return bind(name == "op_Equality" ? Op::Equal : Op::NotEqual, i32, {segment, segment}, false);
    }
    return false;
}

bool segment_constructor(const Call& call) noexcept {
    return call.builtin == Builtin::Segment && call.id == static_cast<uint32_t>(Op::Construct);
}

Number Segments::create(View value, Kind kind) {
    if (views_.size() >= 65536) throw StorageError{7, "array segment limit"};
    views_.push_back(value);
    return {kind, static_cast<uint32_t>(views_.size())};
}

Segments::View Segments::get(uint32_t handle) const {
    if (!handle) return {};
    if (handle > views_.size()) throw StorageError{3, "invalid array segment handle"};
    return views_[handle - 1];
}

// Position is one-based in the value itself so copied enumerators advance independently.
Number Segments::step(Storage& storage, const Call& call, uint32_t receiver, uint32_t& position) const {
    const auto view = get(receiver);
    const auto length = static_cast<uint32_t>(view.count);
    switch (static_cast<Op>(call.id)) {
    case Op::MoveNext:
        if (position <= length) ++position;
        return integer(position <= length);
    case Op::Current:
        if (!position || position > length) invalid_view();
        return integer(storage.element(view.array, view.offset + static_cast<int32_t>(position - 1)));
    case Op::Dispose: return {Kind::Void, 0};
    default: throw StorageError{3, "unknown array segment enumerator operation"};
    }
}

Number Segments::invoke(Storage& storage, const Call& call, uint32_t receiver,
                        const std::vector<Number>& args) {
    return invoke_core(storage, call, receiver, args);
}

Number Segments::invoke(Bytes& bytes, const Call& call, uint32_t receiver,
                        const std::vector<Number>& args) {
    ByteStorage storage{bytes};
    return invoke_core(storage, call, receiver, args);
}

template<class Pool>
Number Segments::invoke_core(Pool& storage, const Call& call, uint32_t receiver,
                             const std::vector<Number>& args) {
    constexpr Number done{Kind::Void, 0};
    const auto kind = call.owner.kind;
    const auto array_kind = kind == Kind::ByteSegment ? Kind::ByteArray : Kind::Array;
    const auto handle = [&](size_t i) { return static_cast<uint32_t>(args.at(i).bits); };
    const auto index = [&](size_t i) { return interp::signed_bits(handle(i)); };
    const auto empty = [&]() {
        // Segment.Empty has its own shared array, distinct from Array.Empty.
        if (!empty_) empty_ = storage.array(0);
        return empty_;
    };
    const auto self = get(receiver);
    const auto op = static_cast<Op>(call.id);
    switch (op) {
    case Op::Construct: case Op::Convert: {
        const auto ref = handle(0);
        if (!ref) {
            if (op == Op::Convert) return {kind, 0};
            throw StorageError{6, "System.ArgumentNullException"};
        }
        const auto size = storage.length(ref);
        const auto offset = args.size() == 1 ? 0 : index(1);
        const auto count = args.size() == 1 ? size : index(2);
        if (offset < 0 || count < 0) out_of_range();
        if (count > size - offset) throw StorageError{6, "System.ArgumentException"};
        return create({ref, offset, count}, kind);
    }
    case Op::GetEnumerator:
        if (!self.array) invalid_view();
        return {Kind::SegmentEnumerator, receiver};
    case Op::Empty: return create({empty(), 0, 0}, kind);
    case Op::Array: return {array_kind, self.array};
    case Op::Offset: return integer(self.offset);
    case Op::Count: return integer(self.count);
    case Op::Item: case Op::Set: {
        const auto i = index(0);
        if (i < 0 || i >= self.count) out_of_range();
        if (op == Op::Item) return integer(storage.element(self.array, self.offset + i));
        storage.set_element(self.array, self.offset + i, index(1));
        return done;
    }
    case Op::Slice: {
        if (!self.array) invalid_view();
        const auto start = index(0);
        if (start < 0 || start > self.count) out_of_range();
        const auto count = args.size() == 1 ? self.count - start : index(1);
        if (count < 0 || count > self.count - start) out_of_range();
        return create({self.array, self.offset + start, count}, kind);
    }
    case Op::CopyArray:
        if (!self.array) invalid_view();
        storage.copy(self.array, self.offset, handle(0), args.size() == 1 ? 0 : index(1), self.count);
        return done;
    case Op::CopySegment: {
        const auto dest = get(handle(0));
        if (!self.array || !dest.array) invalid_view();
        if (self.count > dest.count) throw StorageError{6, "System.ArgumentException"};
        storage.copy(self.array, self.offset, dest.array, dest.offset, self.count);
        return done;
    }
    case Op::ToArray: {
        if (!self.array) invalid_view();
        if (!self.count) return {array_kind, empty()};
        const auto copy = storage.array(self.count);
        storage.copy(self.array, self.offset, copy, 0, self.count);
        return {array_kind, copy};
    }
    case Op::Equals: case Op::Equal: case Op::NotEqual: {
        const auto left = op == Op::Equals ? self : get(handle(0));
        const auto right = get(handle(op == Op::Equals ? 0 : 1));
        const bool equal = left.array == right.array && left.offset == right.offset && left.count == right.count;
        return integer(op == Op::NotEqual ? !equal : equal);
    }
    case Op::EqualsObject:
        // Segment boxing is rejected by the verifier. No other object can be a segment.
        return integer(0);
    case Op::HashCode:
        // Stable for equal descriptors. Hash values are process-local.
        return {Kind::I32, ((self.array * 31u + static_cast<uint32_t>(self.offset)) * 31u +
                            static_cast<uint32_t>(self.count))};
    default: throw StorageError{3, "unknown array segment operation"};
    }
}

}  // namespace novaclr::vm::typed
