#ifndef NOVACLR_VM_TYPED_LINKED_ARRAY_SEGMENT_H
#define NOVACLR_VM_TYPED_LINKED_ARRAY_SEGMENT_H

#include "vm/typed/linked_byte_move.h"
#include "vm/typed/plan.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

// Execute System.ArraySegment<T> (T in {Int32, Byte, String}) and its helper
// graph directly from the registered .NET 10 System.Private.CoreLib IL.
// No raw VM pointer escapes across any IL or callback boundary.
class LinkedArraySegment final {
public:
    using Observer = void (*)(const Image&, const Method&, const Instruction&, const Method&, const char*);

    enum class Element : uint8_t { Int32, Byte, String };

    enum class Op : uint32_t {
        None = 0,
        Ctor1,
        Ctor3,
        Empty,
        Array,
        Offset,
        Count,
        GetItem,
        SetItem,
        Slice1,
        Slice2,
        CopyArray,
        CopyArrayAt,
        CopySegment,
        ToArray,
        EqualsSegment,
        EqualsObject,
        OpEquality,
        OpInequality,
        OpImplicit,
        GetHashCode,
    };

    struct View {
        uint32_t array = 0;
        int32_t offset = 0;
        int32_t count = 0;
    };

    struct Runtime {
        std::function<uint32_t(uint32_t)> array_length;
        std::function<uint32_t(uint32_t, uint32_t)> array_get;
        std::function<void(uint32_t, uint32_t, uint32_t)> array_set;
        std::function<uint32_t(uint32_t)> array_new;
        std::function<uint32_t(uint32_t)> array_hash;
        std::function<void(const LinkedByteMove&, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                           uint64_t&, uint32_t, const LinkedByteMove::Trace&)> scalar_move;
        std::function<void(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)> ref_move;
        uint32_t* empty_array = nullptr;
        uint32_t* hash_seed = nullptr;
        bool* hash_initialized = nullptr;
        std::function<bool(uint32_t, View&)> unbox_segment;
    };

    struct Outcome {
        View view{};
        uint32_t scalar = 0;
        bool has_view = false;
        bool has_scalar = false;
    };

    struct Failure : ir::Error {
        std::u16string message;
        std::u16string parameter;
        int32_t actual = 0;
        bool has_actual = false;
        uint8_t arity = 0;
        bool param_only = false;
    };

    LinkedArraySegment(const Module& core, uint32_t owner, uint32_t target, const Call& call,
                       uint32_t declaration = 0);

    static Call candidate(const Module& caller, uint32_t token, const Function& scope, uint32_t constraint);

    bool matches(const Call& other) const;
    bool constructor() const {
        const auto op = static_cast<Op>(binding_.id);
        return op == Op::Ctor1 || op == Op::Ctor3;
    }
    bool dispatch() const { return declaration_ != 0; }
    Op operation() const { return static_cast<Op>(binding_.id); }
    Element element() const { return element_; }
    const Call& call() const { return binding_; }
    const Module& core() const { return core_; }
    const Method& target() const { return *target_; }
    const Image& image() const { return core_.image; }
    size_t bytes() const { return bytes_; }

    Outcome run(const View& receiver, const View& other_segment, const uint32_t* scalars, size_t scalar_count,
                uint32_t object_arg, const Runtime& runtime, uint64_t& budget, uint32_t depth,
                Observer trace = nullptr) const;

private:
    enum class Action : uint8_t {
        None,
        Call,
        Construct,
        EmptyField,
        ArrayField,
        OffsetField,
        CountField,
        HashSeedField,
        IntPtrZeroField,
        MtFlagsField,
        MtComponentSizeField,
        MtBaseSizeField,
        RawArrayLengthField,
        RawArrayDataField,
        RuntimeHashCode,
        ResourceLookup,
        ResourceFormat,
        EntropyRandom,
        GetMethodTable,
        UnsafeAsRawArray,
        UnsafeAddByteOffset,
        UnsafeAreSame,
        UnsafeByteOffset,
        SpanMemmove,
        BulkMoveInternal,
        FastPollGC,
        ObjectGetType,
        TypeEquality,
        TypeInequality,
        MultiDimRank,
        ArgNullCtor,
        ArgRangeCtor2,
        ArgRangeCtor3,
        ArgCtor1,
        ArgCtor2,
        InvalidOpCtor1,
        InvalidOpCtor0,
        OutOfMemoryCtor0,
        Unreachable,
    };

    struct Edge {
        Action action = Action::None;
        size_t child = 0;
        const Method* callee = nullptr;
    };

    struct Node {
        Function body;
        std::vector<Edge> edges;
        bool returns = false;
        uint8_t params = 0;
    };

    struct Binder;
    const Module& core_;
    Call binding_;
    uint32_t declaration_ = 0;
    Element element_ = Element::Int32;
    const Method* target_ = nullptr;
    std::vector<Node> nodes_;
    std::map<uint32_t, size_t> index_;
    size_t segment_cctor_ = SIZE_MAX;
    size_t hash_cctor_ = SIZE_MAX;
    std::unique_ptr<LinkedByteMove> move_;
    size_t bytes_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
