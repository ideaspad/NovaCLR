#ifndef NOVACLR_VM_TYPED_LINKED_SPAN_TRANSFER_H
#define NOVACLR_VM_TYPED_LINKED_SPAN_TRANSFER_H

#include "vm/typed/span_element.h"
#include "vm/typed/linked_byte_move.h"

#include <functional>

namespace novaclr::vm::typed {

class LinkedArrayEmpty;

struct SpanTransferRequest {
    enum class Operation : uint8_t {
        Array, ReadOnly, Slice, Length, Copy, TryCopy, ArrayCtor, ImplicitArray, String, StringIndex, StringRange,
        SegmentCtor, MemoryCtor, MemorySlice, MemorySpan, MemoryLength, MemoryIsEmpty,
        MemoryEmpty, MemoryArray, MemoryReadOnly, MemoryToArray, StringToArray,
        MemorySegment, SegmentArray, SegmentOffset, SegmentCount,
        StringCopy, StringTryCopy, SpanToArray,
        IndexOffset, IndexValue, IndexFromEnd, RangeStart, RangeEnd, RangeOffsets, SubArray
    };
    uint32_t token = 0;
    SpanElement element{};
    Operation operation = Operation::Array;
    bool readonly = false;
    uint8_t arity = 0;
    bool range_receiver() const {
        return operation == Operation::RangeStart || operation == Operation::RangeEnd ||
               operation == Operation::RangeOffsets;
    }
    bool interval() const {
        return range_receiver() || operation == Operation::IndexOffset || operation == Operation::IndexValue ||
               operation == Operation::IndexFromEnd;
    }
    bool extract() const { return operation == Operation::MemorySegment; }
    bool segment_getter() const {
        return operation == Operation::SegmentArray || operation == Operation::SegmentOffset ||
               operation == Operation::SegmentCount;
    }
    bool memory() const { return operation >= Operation::MemoryCtor && operation <= Operation::MemoryToArray; }
    Type span_type(bool read) const {
        if (element.tag == 3) return {read ? Kind::ReadOnlyCharSpan : Kind::CharSpan};
        return element.span(read);
    }
    uint32_t width() const { return element.tag == 3 ? 2u : element.width(); }
    bool string_to_span() const {
        return operation == Operation::StringCopy || operation == Operation::StringTryCopy;
    }
    bool string_copy() const { return operation == Operation::StringToArray || string_to_span(); }
    bool subarray() const { return operation == Operation::SubArray; }
    bool span_snapshot() const { return operation == Operation::SpanToArray; }
    bool snapshot() const {
        return span_snapshot() || operation == Operation::MemoryToArray || operation == Operation::StringToArray ||
               subarray();
    }
    bool from_array() const { return operation == Operation::MemoryCtor || operation == Operation::MemoryArray; }
    bool array() const { return operation == Operation::Array || operation == Operation::ImplicitArray; }
    bool text() const {
        return operation == Operation::String || operation == Operation::StringIndex ||
               operation == Operation::StringRange;
    }
    bool extension() const { return operation == Operation::Array || text(); }
    bool char_transfer() const {
        return element.tag == 3 && (array() || span_snapshot() || operation == Operation::ReadOnly ||
               operation == Operation::Slice || operation == Operation::Length ||
               operation == Operation::Copy || operation == Operation::TryCopy);
    }
    bool copy() const { return operation == Operation::Copy || operation == Operation::TryCopy || string_to_span(); }
    bool view() const {
        return array() || text() || operation == Operation::ArrayCtor ||
               operation == Operation::ReadOnly || operation == Operation::Slice;
    }
    Call binding() const;
    static bool parse(const Module& source, uint32_t token, const std::vector<Type>& method,
                      const std::vector<Type>& declaring, SpanTransferRequest& request);
};

// Only verified, reference-free element types reach the byte movement service.
// No managed address or borrowed span is retained between invocations.
class LinkedSpanTransfer final {
public:
    using Observer = void (*)(const Image&, const Method&, const Instruction&, const Method&, const char*);
    // Offsets are bytes, length is in elements. Accessors accept element
    // indices relative to this view and must check storage lifetime on access.
    struct Region {
        uint64_t storage = 0;
        uint64_t offset = 0;
        uint32_t length = 0;
        std::function<uint64_t(uint32_t)> read;
        std::function<void(uint32_t, uint64_t)> write;
    };
    // A closed segment constructor returns the managed array handle in scalar.
    struct Result { uint32_t start = 0, length = 0, scalar = 0; };
    // A window borrows an existing storage identity only for this run. The
    // manager callback reacquires its span at the virtual GetSpan instruction.
    struct MemoryWindow {
        uint32_t start = 0;
        uint32_t length = 0;
        bool string_owner = false;
        std::function<uint32_t()> manager;
        // The allocator and projected storage only live for this invocation.
        std::function<Region(uint32_t, uint32_t)> borrow;
        std::function<Region(uint32_t)> allocate;
        std::function<uint32_t(const LinkedArrayEmpty&)> empty;
        // Fields of ArraySegment<byte>.Empty live in the invoking VM.
        uint32_t* empty_segment = nullptr;
    };
    struct Failure : ir::Error {
        std::u16string message;
        std::u16string parameter;
    };

    LinkedSpanTransfer(const Module& core, uint32_t owner, const SpanTransferRequest& request);
    const SpanTransferRequest& request() const { return request_; }
    const Method& target() const { return *nodes_.front().body.method; }
    const Image& image() const { return *nodes_.front().body.origin; }
    size_t bytes() const { return bytes_; }
    Result run(const Region& source, const Region& destination, uint32_t start, uint32_t count,
               uint64_t& budget, uint32_t depth, Observer trace = nullptr, const MemoryWindow* window = nullptr) const;

private:
    enum class Action : uint8_t {
        None, Call, Construct, Length, Reference, TypeField, NativeField, AddressField, TableFlags,
        ArrayReference, SegmentArray, SegmentOffset, Add, As,
        ContainsReferences, Move, Message, RangeException, ShortException, MismatchException, Unreachable,
        StringLength, StringReference, IndexValue, RangeStart, RangeEnd, Item1, Item2,
        NamedRangeException, NullException, MemoryObject, MemoryIndex, MemoryCount,
        ObjectType, TypeLiteral, RuntimeType, StringCast, NullRef, ArrayCast, ManagerCast,
        StringAs, ComponentTable, ComponentFlags, ManagerView, ArrayEmpty, EmptySegmentRead, EmptySegmentWrite,
        ArrayTable, AuxiliaryData, ExposedClass, ClassPointer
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
    SpanTransferRequest request_;
    std::vector<Node> nodes_;
    std::unique_ptr<LinkedByteMove> move_;
    size_t bytes_ = 0;
    std::shared_ptr<const LinkedArrayEmpty> empty_;
    uint32_t type_id_ = 0; // aligned logical TypeDef identity, never a machine pointer
};

}  // namespace novaclr::vm::typed
#endif
