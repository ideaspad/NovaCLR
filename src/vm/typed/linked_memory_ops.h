#ifndef NOVACLR_VM_TYPED_LINKED_MEMORY_OPS_H
#define NOVACLR_VM_TYPED_LINKED_MEMORY_OPS_H

#include "vm/typed/linked_byte_move.h"
#include "vm/typed/plan.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

class LinkedArrayEmpty;

// Request descriptor for Memory<T>, ReadOnlyMemory<T>, MemoryExtensions.AsMemory/CopyTo,
// and writable Span<object> operations executed via original .NET 10.0.14 CoreLib IL.
struct MemoryOpsRequest {
    enum class Operation : uint8_t {
        MemoryCtor, MemorySlice, MemorySpan, MemoryLength, MemoryIsEmpty,
        MemoryEmpty, MemoryArray, MemoryReadOnly, MemoryToArray,
        MemoryCopyTo, MemoryTryCopyTo,
        MemoryEquals, MemoryEqualsObject, MemoryGetHashCode,
        ExtAsMemoryArray, ExtAsMemoryArrayStart, ExtAsMemoryArrayIndex,
        ExtAsMemoryArrayRange, ExtAsMemoryArrayStartLen,
        ExtAsMemoryString, ExtAsMemoryStringStart, ExtAsMemoryStringIndex,
        ExtAsMemoryStringRange, ExtAsMemoryStringStartLen,
        ExtCopyToMemory,
        ObjectSpanCtor, ObjectSpanImplicitArray, ObjectSpanToReadOnly,
        ObjectSpanEmpty, ObjectSpanLength, ObjectSpanIsEmpty,
        ObjectSpanItem, ObjectSpanSlice, ObjectSpanCopyTo, ObjectSpanTryCopyTo, ObjectSpanToArray
    };

    uint32_t token = 0;
    uint8_t element = 0; // CLI element tag: 3 (Char), 5 (Byte), 8 (Int32), 0x1c (Object)
    Operation operation = Operation::MemoryCopyTo;
    bool readonly = false;
    bool constrained = false;
    uint8_t arity = 0;

    bool is_object() const { return element == 0x1c; }
    uint32_t width() const {
        return element == 5 ? 1u : element == 3 ? 2u : element == 8 ? 4u : static_cast<uint32_t>(sizeof(void*));
    }
    Kind array_kind() const {
        return element == 3 ? Kind::CharArray : element == 5 ? Kind::ByteArray :
               element == 8 ? Kind::Array : Kind::ObjectArray;
    }
    Type memory_type(bool ro) const {
        if (element == 3) return {ro ? Kind::ReadOnlyCharMemory : Kind::CharMemory};
        if (element == 5) return {ro ? Kind::ReadOnlyByteMemory : Kind::ByteMemory};
        if (element == 8) return {ro ? Kind::ReadOnlyMemory : Kind::Memory};
        return {ro ? Kind::ReadOnlyObjectMemory : Kind::ObjectMemory};
    }
    Type span_type(bool ro) const {
        if (element == 3) return {ro ? Kind::ReadOnlyCharSpan : Kind::CharSpan};
        if (element == 5) return {ro ? Kind::ReadOnlyByteSpan : Kind::ByteSpan};
        if (element == 8) return {ro ? Kind::ReadOnlySpan : Kind::Span};
        return {ro ? Kind::ReadOnlyObjectSpan : Kind::ObjectSpan};
    }
    bool extension() const {
        return operation >= Operation::ExtAsMemoryArray && operation <= Operation::ExtCopyToMemory;
    }
    bool string_extension() const {
        return operation >= Operation::ExtAsMemoryString && operation <= Operation::ExtAsMemoryStringStartLen;
    }
    bool array_extension() const {
        return operation >= Operation::ExtAsMemoryArray && operation <= Operation::ExtAsMemoryArrayStartLen;
    }
    bool object_span() const {
        return operation >= Operation::ObjectSpanCtor && operation <= Operation::ObjectSpanToArray;
    }
    bool uses_empty_array() const {
        return operation == Operation::MemoryToArray || operation == Operation::ObjectSpanToArray;
    }
    bool uses_copy() const {
        return operation == Operation::MemoryCopyTo || operation == Operation::MemoryTryCopyTo ||
               operation == Operation::MemoryToArray || operation == Operation::ExtCopyToMemory ||
               operation == Operation::ObjectSpanCopyTo || operation == Operation::ObjectSpanTryCopyTo ||
               operation == Operation::ObjectSpanToArray;
    }
    bool uses_hash() const { return operation == Operation::MemoryGetHashCode; }
    bool constructs() const { return operation == Operation::MemoryCtor || operation == Operation::ObjectSpanCtor; }
    bool returns_memory() const {
        return operation == Operation::MemoryCtor || operation == Operation::MemorySlice ||
               operation == Operation::MemoryEmpty || operation == Operation::MemoryArray ||
               operation == Operation::MemoryReadOnly || array_extension() || string_extension();
    }
    uint32_t cache_key() const {
        return static_cast<uint32_t>(element) | (readonly ? 0x100u : 0u) |
               (static_cast<uint32_t>(operation) << 9) | (constrained ? 0x100000u : 0u) |
               (static_cast<uint32_t>(arity) << 21);
    }

    Call binding() const;
    static bool parse(const Module& source, uint32_t token, const std::vector<Type>& method,
                      const std::vector<Type>& declaring, MemoryOpsRequest& request);
    static bool parse_constrained(const Module& source, uint32_t token, uint32_t constraint,
                                  const std::vector<Type>& method, const std::vector<Type>& declaring,
                                  MemoryOpsRequest& request);
};

// Executes verified original .NET 10.0.14 CoreLib IL graphs for Memory<T>,
// ReadOnlyMemory<T>, MemoryExtensions.AsMemory/CopyTo, and Span<object>.
class LinkedMemoryOps final {
public:
    using Observer = void (*)(const Image&, const Method&, const Instruction&, const Method&, const char*);

    // Backing owner descriptor borrowed strictly for the duration of one call.
    // owner_domain distinguishes disjoint VM storage pools so identities never alias:
    //   0 = GC heap (int[], object[], MemoryManager), 1 = byte[], 2 = char[],
    //   3 = string, 4 = covariant string[] (for ReadOnlyMemory<object> / ReadOnlySpan<object>).
    struct Backing {
        uint32_t id = 0;
        uint32_t length = 0;
        uint32_t start = 0;
        uint32_t count = 0;
        uint32_t domain = 0;
        bool exact_array = true; // false for covariant string[] or typed Derived[] passed as object[]
        bool is_string = false;
        bool is_manager = false;
        std::function<uint32_t()> manager_span;
    };

    // Unboxed view of an object argument passed to Memory<T>.Equals(object).
    struct BoxedTarget {
        bool valid = false;
        bool readonly = false;
        uint8_t element = 0;
        uint32_t id = 0;
        uint32_t domain = 0;
        uint32_t start = 0;
        uint32_t count = 0;
    };

    struct Region {
        uint64_t storage = 0;
        uint64_t offset = 0;
        uint32_t length = 0;
        std::function<uint64_t(uint32_t)> read;
        std::function<void(uint32_t, uint64_t)> write;
    };

    struct Context {
        Backing source;
        Backing destination;
        BoxedTarget boxed;
        uint32_t arg0 = 0;
        uint32_t arg1 = 0;
        std::function<bool(uint32_t&)> load_hash_seed;
        std::function<void(uint32_t)> store_hash_seed;
        std::function<uint32_t()> random_seed;
        std::function<Region(uint32_t slot, uint32_t offset, uint32_t length, bool writable)> borrow_scalar;
        std::function<void(uint32_t dst_slot, uint32_t dst_off, uint32_t src_slot, uint32_t src_off, uint32_t count)> copy_objects;
        std::function<uint32_t(uint32_t length)> allocate_array;
        std::function<uint32_t(const LinkedArrayEmpty&)> empty_array;
        std::function<uint32_t(uint64_t obj_key)> identity_hash;
    };

    struct Result {
        uint32_t start = 0;
        uint32_t length = 0;
        uint32_t scalar = 0;
        uint32_t backing = 0;
    };

    struct Failure : ir::Error {
        std::u16string message;
        std::u16string parameter;
        bool named_param = false;
    };

    LinkedMemoryOps(const Module& core, uint32_t owner, const MemoryOpsRequest& request);
    const MemoryOpsRequest& request() const { return request_; }
    const Method& target() const { return *nodes_.front().body.method; }
    const Image& image() const { return *nodes_.front().body.origin; }
    size_t bytes() const { return bytes_; }
    uint32_t hash_owner() const { return hash_owner_; }
    uint32_t seed_field() const { return seed_field_; }

    Result run(Context& ctx, uint64_t& budget, uint32_t depth, Observer trace = nullptr) const;

private:
    enum class Action : uint8_t {
        None, Call, Construct,
        MemoryObject, MemoryIndex, MemoryCount,
        SpanReference, SpanLength,
        StringLength, StringFirstChar,
        IndexValue, RangeStart, RangeEnd, Item1, Item2,
        TypeField, NativeField, AddressField, TableFlags, ComponentFlags,
        AuxiliaryData, ExposedClass, ClassPointer,
        ObjectType, TypeLiteral, TypeArrayLiteral, RuntimeTypeCast, StringCast,
        IsInstMemory, IsInstReadOnlyMemory, UnboxMemory, UnboxReadOnlyMemory,
        NullRef, StringAs, ArrayCast, ManagerCast, ManagerView,
        ComponentTable, ArrayReference, Add, AddByteOffset, As, AreSame, ByteOffset,
        ContainsReferences, ScalarMove, ObjectBulkMove, FastPollGC, ArrayEmpty,
        TryGetHashCode, HashSeedRead, HashSeedWrite, GetRandomBytes, Int32GetHashCode,
        Message, RangeException, NamedRangeException, NullException,
        ShortException, MismatchException, IndexOutOfRangeException, Unreachable
    };

    struct Edge {
        Action action = Action::None;
        size_t child = 0;
        const Method* callee = nullptr;
    };
    struct Node {
        Function body;
        std::vector<Edge> edges;
    };
    struct Builder;

    MemoryOpsRequest request_;
    std::vector<Node> nodes_;
    std::unique_ptr<LinkedByteMove> move_;
    std::shared_ptr<const LinkedArrayEmpty> empty_;
    size_t bytes_ = 0;
    uint32_t elem_type_id_ = 0;
    uint32_t array_type_id_ = 0;
    uint32_t char_type_id_ = 0;
    uint32_t string_type_id_ = 0;
    uint32_t hash_owner_ = 0;
    uint32_t seed_field_ = 0;
    uint32_t hash_cctor_ = 0; // node index + 1 for System.HashCode::.cctor when needed
};

}  // namespace novaclr::vm::typed

#endif
