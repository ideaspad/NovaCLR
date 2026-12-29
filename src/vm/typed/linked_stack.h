#ifndef NOVACLR_VM_TYPED_LINKED_STACK_H
#define NOVACLR_VM_TYPED_LINKED_STACK_H

#include "interp/execute.h"
#include "vm/typed/linked_array_empty.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/list_value.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

// Verified cross-assembly System.Collections.Generic.Stack<T> execution graph.
// Binds and executes genuine .NET 10 System.Collections.dll and CoreLib IL for
// Int32, Int64, String, and Object stacks without native collection fallbacks.
class LinkedStack final {
public:
    enum class Entry : uint8_t {
        Ctor0, CtorCap, GetCount, GetCapacity, Clear, Contains, CopyTo,
        TrimExcess0, TrimExcessCap, Peek, TryPeek, Pop, TryPop,
        Push, EnsureCapacity, ToArray
    };

    // Element payload carried across Stack<T> storage, arrays, and out parameters.
    struct Slot {
        uint64_t bits = 0;
        uint32_t kind = 0;
        uint32_t high = 0;
        uint32_t index = 0;
        uint32_t count = 0;
    };

    struct SlotStorage {
        std::vector<Slot>& data;
        uint32_t& size;
        uint32_t& version;
        uint32_t& allocated;
        uint32_t item_limit;
    };

    struct Trace {
        struct Event {
            const Image* caller_image = nullptr;
            const Method* caller = nullptr;
            uint32_t il = 0;
            uint32_t operand = 0;
            const Image* callee_image = nullptr;
            const Method* callee = nullptr;
            const char* event = nullptr;
        };
        std::vector<Event> events;
        void record(const Image* caller_image, const Method* caller, uint32_t il, uint32_t operand,
                    const Image* callee_image, const Method* callee, const char* kind) {
            events.push_back({caller_image, caller, il, operand, callee_image, callee, kind});
        }
    };

    struct Fault {
        bool active = false;
        const char* type = nullptr;
        std::u16string parameter;
        std::u16string message;
        bool has_actual = false;
        int32_t actual = 0;
    };

    struct Outcome {
        interp::Result status{};
        Slot result{};
        bool has_result = false;
        Slot out_value{};
        bool out_written = false;
        uint32_t returned_array = 0;
        Fault fault{};
    };

    // Host callbacks bridge managed strings, objects, and external arrays
    // without exposing Execution's internal tables to the binder or interpreter.
    struct Host {
        std::function<uint32_t(const LinkedArrayEmpty&, Trace*, uint64_t&, uint32_t, const Method&, uint32_t)> empty_array;
        std::function<uint32_t(int32_t)> new_array;
        std::function<int32_t(uint32_t)> array_length;
        std::function<void(uint32_t, int32_t, Slot)> set_array_element;
        std::function<int32_t(uint32_t)> string_length;
        std::function<bool(uint32_t, uint32_t)> string_equals;
        std::function<bool(Slot, Slot)> object_equals;
    };

    LinkedStack(const Module& collections, const Module& core, const Method& root, uint8_t element);

    Entry entry() const noexcept { return entry_; }
    uint8_t element() const noexcept { return element_; }
    bool constructs() const noexcept { return entry_ == Entry::Ctor0 || entry_ == Entry::CtorCap; }
    bool has_out_param() const noexcept { return entry_ == Entry::TryPeek || entry_ == Entry::TryPop; }
    bool returns_array() const noexcept { return entry_ == Entry::ToArray; }
    Type owner() const noexcept { return stack_type(element_); }
    const Signature& signature() const noexcept { return signature_; }
    const Method& target() const noexcept { return *bodies_[root_].fn.method; }
    const Image& image() const noexcept { return *collections_; }
    const Image& core_image() const noexcept { return *core_; }
    size_t bytes() const noexcept;

    static bool candidate_name(std::string_view name) noexcept;

    Outcome execute_int(ListAddStorage* receiver, Slot arg0, Slot arg1, uint32_t external_array,
                        const Host& host, const interp::Options& options, Trace* trace) const;
    Outcome execute_slot(SlotStorage* receiver, Slot arg0, Slot arg1, uint32_t external_array,
                         const Host& host, const interp::Options& options, Trace* trace) const;

private:
    enum Body : uint8_t {
        // System.Collections.dll
        BCtor0, BCtorCap, BGetCount, BGetCapacity, BClear, BContains, BCopyTo,
        BTrimExcess0, BTrimExcessCap, BPeek, BTryPeek, BPop, BTryPop,
        BPush, BPushWithResize, BEnsureCapacity, BGrow, BToArray, BThrowEmpty,
        BSrEmptyStack, BSrIndexRange, BSrInvalidOffLen,
        // System.Private.CoreLib.dll
        BObjectCtor, BArrayEmpty, BArrayMaxLength, BArrayResize, BMathMin,
        BArrayClear, BArrayLastIndexOf3, BArrayLastIndexOf4,
        BEqLastIndexOf, BStringEqEquals, BStringEquals, BObjEqLastIndexOf,
        BArgNullThrowIfNull, BArgNullThrow,
        BArgRangeThrowIfNeg, BArgRangeThrowNeg, BArgRangeThrowIfLess, BArgRangeThrowLess,
        BInt32IsNegative, BInt32CompareTo, BCoreSrNonNeg, BCoreSrGreaterOrEq,
        BodyCount
    };

    enum class Service : uint8_t {
        None,
        IsRefOrContainsRefs,
        IsBitwiseEquatable,
        GetMethodTable,
        MtIsSzArray,
        MtContainsGCPointers,
        ArrayNativeLength,
        GetArrayDataRef,
        UnsafeAs,
        UnsafeAdd,
        UnsafeAddByteOffset,
        UnsafeBitCast,
        BufferMemmove,
        ClearWithReferences,
        ClearWithoutReferences,
        LastIndexOfValueType,
        EqDefault,
        EqLastIndexOfDead,
        StringLength,
        StringEqualsHelper,
        ObjectEquals,
        ColSrGetResource,
        CoreSrGetResource,
        CoreSrFormat2,
        CoreSrFormat3,
        CtorInvalidOp,
        CtorArgMsg,
        CtorArgNullParam,
        CtorArgRangeParamValMsg,
        ThrowHelperNull,
        ThrowHelperIndexRange,
        ThrowHelperArgRange,
        ThrowHelperStartIndex,
        ThrowHelperCount
    };

    enum class FieldTag : uint8_t {
        None, Array, Size, Version, RawData, MtComponentSize, EmptyArrayValue
    };

    struct Edge {
        Body callee = BodyCount;
        Service service = Service::None;
        FieldTag field = FieldTag::None;
        const Method* method = nullptr;
        const Image* image = nullptr;
        uint32_t text_index = 0; // 1-based index into strings_
    };

    struct Bound {
        Function fn;
        const Image* image = nullptr;
        uint32_t arg_count = 0;
        uint32_t local_count = 0;
        bool has_return = false;
        std::vector<Edge> edges;
    };

    Outcome run(ListAddStorage* int_receiver, SlotStorage* slot_receiver, Slot arg0, Slot arg1,
                uint32_t external_array, const Host& host, const interp::Options& options, Trace* trace) const;

    const Image* collections_ = nullptr;
    const Image* core_ = nullptr;
    Entry entry_ = Entry::Ctor0;
    Body root_ = BCtor0;
    uint8_t element_ = 8;
    Signature signature_{};
    std::array<Bound, BodyCount> bodies_{};
    std::unique_ptr<LinkedArrayEmpty> empty_array_;
    std::vector<std::u16string> strings_;
    std::vector<std::pair<std::u16string, std::u16string>> col_resources_;
    std::vector<std::pair<std::u16string, std::u16string>> core_resources_;
    struct Binder;
    struct Runner;
};

}  // namespace novaclr::vm::typed

#endif
