#ifndef NOVACLR_VM_TYPED_ARRAY_BIND_H
#define NOVACLR_VM_TYPED_ARRAY_BIND_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

#include <functional>
#include <map>

namespace novaclr::vm::typed {

// Bind only supported System.Array signatures. Int32[] and rectangular
// Int32 arrays keep distinct runtime handles even through a System.Array local.
bool bind_array_extension(const BindingRequest& request, Call& result);

// References remain store handles. The caller supplies zero for static calls.
Number invoke_array_extension(Storage& storage, uint32_t op, uint32_t receiver,
                              const std::vector<Number>& args);

enum class ArrayOp : uint32_t {
    Length, LongLength, Rank, FixedSize, ReadOnly, Synchronized, SyncRoot,
    GetLength = 8, GetLongLength, LowerBound, UpperBound, Clone, Initialize, GetValue,
    SetValue, CopyTo, Copy, IndexOf, LastIndexOf, BinarySearch, Sort, Create,
    SortPairs, SortComparer, SortPairsComparer, BinarySearchComparer, CreateFromArrayType,
    Wrap, Enumerate, MoveNext, Reset, Current, Item, Contains, CreateMatrix,
    MatrixCtor, MatrixGet, MatrixSet, MatrixAddress,
};

inline const char* array_dimension_method(const Call& call) {
    if (call.builtin != Builtin::ArrayExtension || !call.signature.instance) return nullptr;
    switch (static_cast<ArrayOp>(call.id)) {
    case ArrayOp::Length: return "get_Length";
    case ArrayOp::LongLength: return "get_LongLength";
    case ArrayOp::Rank: return "get_Rank";
    case ArrayOp::GetLength: return "GetLength";
    case ArrayOp::GetLongLength: return "GetLongLength";
    case ArrayOp::LowerBound: return "GetLowerBound";
    case ArrayOp::UpperBound: return "GetUpperBound";
    default: return nullptr;
    }
}

// Keep both Array overloads distinct from ReadOnlyCollection.CopyTo.
inline bool array_copy_to(const Call& call) {
    const auto& args = call.signature.parameters;
    return call.builtin == Builtin::ArrayExtension && call.id == static_cast<uint32_t>(ArrayOp::CopyTo) &&
           call.owner == Type{Kind::Array} && call.signature.instance && call.signature.result == Type{} &&
           args.size() == 2 && args[0] == Type{Kind::Array} &&
           (args[1] == Type{Kind::I32} || args[1] == Type{Kind::I64});
}

// The extension binder uses ArrayOp::Copy for both Int64 Copy and the
// five-argument ConstrainedCopy. Keep the original MemberRef identity.
inline bool constrained_array_copy(const Call& call) {
    const auto& args = call.signature.parameters;
    return call.builtin == Builtin::ArrayExtension && call.id == static_cast<uint32_t>(ArrayOp::Copy) &&
           !call.signature.instance && args.size() == 5 && args[1] == Type{Kind::I32} &&
           args[3] == args[1] && args[4] == args[1];
}

// Reflection handles are disjoint from metadata tokens. The upper half of
// the 16-bit projection space records ELEMENT_TYPE_ARRAY as tag | element | rank.
// Rank one here is [*], not the vector []. Extents and lower bounds are instance data.
inline constexpr uint32_t matrix_tag = 0x8000u;
static_assert(static_cast<uint32_t>(Kind::U32Array) < matrix_tag);

inline constexpr uint32_t matrix_id(uint8_t element, uint32_t rank) {
    return matrix_tag | (static_cast<uint32_t>(element) << 8) | rank;
}

// A concrete System.Object matrix has no local TypeDef. Retain the
// projected ELEMENT_TYPE_OBJECT handle for both storage and reflection.
inline Type object_matrix_type(uint32_t rank) {
    return rank && rank <= 32 ? Type{Kind::SystemArray, matrix_id(0x1c, rank)} : Type{};
}
inline bool object_matrix(Type type) {
    return type.kind == Kind::SystemArray && type == object_matrix_type(type.token & 0xffu);
}

// Zero denotes erased System.Array. Keep the Int32 rank in the low byte
// and preserve wide signedness for typed constructors and boxed reads.
inline Type matrix_type(Kind element, uint32_t rank) {
    const auto tag = element == Kind::I64 ? 0x100u : element == Kind::U64 ? 0x200u : 0u;
    return {Kind::SystemArray, tag | rank};
}
// Local reference matrices use projection tags 0x30..0x4f, below the
// registered assembly range. Preserve all 24 TypeDef RID bits. Rank one
// denotes [*], not a vector. Bounds and lengths belong to each instance.
inline uint32_t reference_matrix_rank(uint32_t id) {
    const auto tag = id >> 24;
    return tag >= 0x30 && tag < 0x50 && (id & 0xffffffu) ? tag - 0x2f : 0;
}
inline uint32_t reference_matrix_element(uint32_t id) {
    return reference_matrix_rank(id) ? 0x02000000u | (id & 0xffffffu) : 0;
}
inline Type reference_matrix_type(uint32_t element, uint32_t rank) {
    if (!rank || rank > 32 || element >> 24 != 2 || !(element & 0xffffffu)) return {};
    return {Kind::SystemArray, ((0x2fu + rank) << 24) | (element & 0xffffffu)};
}
inline bool reference_matrix(Type type) {
    return object_matrix(type) || (type.kind == Kind::SystemArray && reference_matrix_rank(type.token));
}
inline uint32_t matrix_type_rank(Type type) {
    const auto local = reference_matrix_rank(type.token);
    return local ? local : type.token & 0xffu;
}
inline Kind matrix_element(Type type) {
    if (reference_matrix(type)) return Kind::Object;
    const auto rank = type.token & 0xffu;
    if (type.kind != Kind::SystemArray || rank < 2 || rank > 32) return Kind::Void;
    switch (type.token >> 8) {
    case 0: return Kind::I32;
    case 1: return Kind::I64;
    case 2: return Kind::U64;
    default: return Kind::Void;
    }
}
inline bool rectangular_type(Type type) {
    return matrix_element(type) != Kind::Void;
}
inline bool rectangular_ctor(const Call& call) {
    return call.builtin == Builtin::ArrayExtension && call.id == static_cast<uint32_t>(ArrayOp::MatrixCtor);
}

// Struct vectors carry their element token (0x02 local TypeDef, 0xc0 closed
// generic struct, or 0x01 imported TypeRef). For rectangular arrays (rank 2..32):
// - local non-generic 0x02xxxxxx -> 0x80 | rank (0x82..0xa0)
// - local closed generic 0xc0xxxxxx -> 0xc0 + rank (0xc2..0xe0)
// - imported cross-assembly 0x01xxxxxx -> 0x0f + rank (0x11..0x2f)
// These internal tags are never used as metadata tokens or GC handles.
inline uint32_t struct_matrix_rank(Type type) {
    if (type.kind != Kind::StructArray) return 0;
    const auto tag = type.token >> 24;
    if (tag >= 0x82 && tag <= 0xa0) return tag - 0x80;
    if (tag >= 0xc2 && tag <= 0xe0) return tag - 0xc0;
    if (tag >= 0x11 && tag <= 0x2f) return tag - 0x0f;
    return 0;
}
inline Type struct_matrix_type(uint32_t element, uint32_t rank) {
    if (rank < 2 || rank > 32) return {};
    const auto table = element >> 24;
    if (table == 0xc0) return {Kind::StructArray, ((0xc0u + rank) << 24) | (element & 0xffffffu)};
    if (table == 0x01) return {Kind::StructArray, ((0x0fu + rank) << 24) | (element & 0xffffffu)};
    return {Kind::StructArray, ((0x80u | rank) << 24) | (element & 0xffffffu)};
}
inline uint32_t struct_element_token(Type type) {
    if (type.kind != Kind::StructArray) return type.token;
    const auto tag = type.token >> 24;
    if (tag >= 0x82 && tag <= 0xa0) return 0x02000000u | (type.token & 0xffffffu);
    if (tag >= 0xc2 && tag <= 0xe0) return 0xc0000000u | (type.token & 0xffffffu);
    if (tag >= 0x11 && tag <= 0x2f) return 0x01000000u | (type.token & 0xffffffu);
    return type.token;
}
inline bool matrix_dimension(ArrayOp op) {
    return op == ArrayOp::Length || op == ArrayOp::LongLength || op == ArrayOp::Rank ||
           op == ArrayOp::GetLength || op == ArrayOp::GetLongLength ||
           op == ArrayOp::LowerBound || op == ArrayOp::UpperBound;
}

enum class BufferOp : uint32_t {
    ByteLength, GetByte, SetByte, BlockCopy, CopySigned, CopyUnsigned
};
bool bind_buffer(const BindingRequest& request, Call& result);
bool bind_array_view(const BindingRequest& request, Call& result);

// Shapes belong to this invocation. Int32 and reference matrices use
// regular GC handles for their private row-major payloads.
class ValuePool;
class ArrayViews final {
public:
    void attach_arrays(const std::shared_ptr<ArrayStatics>& arrays) { linked_arrays_ = arrays; }
    uint32_t read_only_data(uint32_t id) const { return wrappers_.at(id - 1); }
    uint32_t matrix_rank(uint32_t id) const {
        if (!id || id > matrices_.size()) return 0;
        return static_cast<uint32_t>(matrices_[id - 1].shape.size());
    }
    Kind element_kind(uint32_t id) const { return matrices_.at(id - 1).element; }
    uint32_t matrix_identity(const Storage& storage, uint32_t id) const;
    int32_t matrix_length(const Storage& storage, uint32_t id) const;
    int32_t matrix_header_word(uint32_t id, uint32_t index) const;
    int32_t first_lower_bound(uint32_t id) const { return matrices_.at(id - 1).shape.front().lower; }
    bool matches(const Storage& storage, uint32_t id, Type type) const;
    void clear(Storage& storage, Number target, int32_t index, int32_t count, bool whole);
    struct Cell { uint32_t array, index; };
    Cell matrix_address(const Storage& storage, const Call& call, Number receiver,
                        const std::vector<Number>& args) const;
    uint32_t create_long(int32_t size);
    uint32_t long_length(uint32_t id) const;
    uint64_t read_long(uint32_t id, uint32_t index) const;
    void write_long(uint32_t id, uint32_t index, uint64_t bits);
    // Project live descriptors only. Private wide vectors have no GC owner.
    uint32_t matrix_root(uint32_t id) const;
    // Reacquire for each intrinsic or import. No cached payload survives a call.
    bool borrow_matrix_bytes(Storage& storage, uint32_t id, size_t offset, size_t count, uint8_t*& out);
    Number enumerated_root(uint32_t cursor) const;
    Number memberwise_clone(Storage& storage, Number receiver);
    Number invoke(Storage& storage, const Call& call, Number receiver, const std::vector<Number>& args,
                  ValuePool* values = nullptr);

private:
    friend class StructMatrices;
    struct Dimension { int32_t length, lower; };
    struct Matrix {
        uint32_t data = 0;
        Kind element = Kind::I32;
        std::vector<Dimension> shape;
        int32_t construct(uint32_t rank, const std::vector<Number>& args);
        int32_t header_word(uint32_t index) const;
        int32_t position(const int32_t* indices, size_t count) const;
        int32_t position(const Number* indices, size_t count) const;
        Number dimension(ArrayOp op, int32_t total, const std::vector<Number>& args) const;
    };
    struct Enumerator { uint32_t array; int32_t index; Kind element; };
    std::vector<std::vector<uint64_t>> longs_;
    std::shared_ptr<ArrayStatics> linked_arrays_;
    std::vector<Matrix> matrices_;
    std::vector<uint32_t> wrappers_;
    std::vector<Enumerator> enumerators_;
    uint32_t empty_wrapper_ = 0;
    uint32_t wide_budget_ = 2u * 1024 * 1024;
    Number publish_matrix(Storage& storage, Matrix matrix, int32_t total, uint32_t vector = 0);
    Number create_matrix(Storage& storage, const Call& call, const std::vector<Number>& args);
    Number matrix_call(Storage& storage, const Call& call, Number receiver, const std::vector<Number>& args);
};

// ValuePool owns all elements and scans their references as for vectors.
// Keep only per-invocation dimension metadata here, keyed by value array ID.
class StructMatrices final {
public:
    Type type(const ValuePool& values, uint32_t id) const;
    int32_t matrix_header_word(uint32_t id, uint32_t index) const;
    void copy(Storage& storage, ValuePool& values, ArrayViews& views,
              Number source, Number destination, Number length,
              const Number* source_index = nullptr, const Number* destination_index = nullptr) const;
    Number memberwise_clone(ValuePool& values, uint32_t id);
    Number invoke(ValuePool& values, const Call& call, uint32_t id, const std::vector<Number>& args);
    void clear(ValuePool& values, uint32_t id, int32_t index, int32_t count, bool whole) const;

private:
    std::map<uint32_t, ArrayViews::Matrix> matrices_;
};

using ArrayComparison = std::function<int32_t(int32_t, int32_t)>;
void sort_with_callback(Storage& storage, uint32_t ref, const ArrayComparison& compare);
void sort_with_callback(Storage& storage, std::vector<int32_t>& values, const ArrayComparison& compare);
void sort_with_callback(Storage& storage, std::vector<int32_t>& values, int32_t count,
                        const ArrayComparison& compare);

}  // namespace novaclr::vm::typed

#endif
