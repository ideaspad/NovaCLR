#ifndef NOVACLR_VM_TYPED_LINKED_SCALAR_H
#define NOVACLR_VM_TYPED_LINKED_SCALAR_H

#include "metadata/member_ref.h"
#include "vm/typed/linked_convertible.h"
#include "vm/typed/linked_integer_text.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/value_comparer_type.h"

#include <deque>
#include <functional>
#include <memory>

namespace novaclr::metadata {
struct ClosedMethodSpec;
}

namespace novaclr::vm::typed {

// UInt32 and UInt64 share stack carriers with their signed counterparts.
// Keep the original CLI tag through generic substitution and boxing.
inline bool linked_range_integer(uint8_t tag) {
    return tag >= 8 && tag <= 11;
}

// These nine public generic guards execute CoreLib IL. Their helper names
// are distinct even when the metadata signatures are byte-for-byte identical.
inline std::string_view linked_range_helper(std::string_view name) {
    if (name == "ThrowIfNegative") return "ThrowNegative";
    if (name == "ThrowIfNegativeOrZero") return "ThrowNegativeOrZero";
    if (name == "ThrowIfZero") return "ThrowZero";
    if (name == "ThrowIfEqual") return "ThrowEqual";
    if (name == "ThrowIfNotEqual") return "ThrowNotEqual";
    if (name == "ThrowIfLessThan") return "ThrowLess";
    if (name == "ThrowIfGreaterThan") return "ThrowGreater";
    if (name == "ThrowIfLessThanOrEqual") return "ThrowLessEqual";
    if (name == "ThrowIfGreaterThanOrEqual") return "ThrowGreaterEqual";
    return {};
}

// Math.DivRem(Int64, Int64) returns a closed pair with two 64-bit fields.
inline constexpr uint8_t linked_i8_pair = metadata::record_shape::pair_tag(
    metadata::record_shape::i8, metadata::record_shape::i8);
inline constexpr Type linked_i8_pair_address{Kind::IntPairAddress, linked_i8_pair};

// Only the address of MemoryStream._lastReadTask can create this
// projection. The receiver stays rooted in the suspended parent frame.
inline constexpr Type linked_task_cache{Kind::LinkedU32Reference, 0x100u};

enum class StreamValueField : uint32_t { Object, Result, Token, Continue };

enum class StreamMemoryOp : uint32_t {
    Convert, Span, Extract, Array, Offset, Count, Initialize, Construct
};

namespace stream_work_slot {
constexpr Type singleton{Kind::TaskService, 0x6101}, action{Kind::TaskService, 0x6102};
constexpr Type pointer{Kind::TaskService, 0x6103};
}  // namespace stream_work_slot

namespace stream_apm_slot {
constexpr Type singleton{Kind::TaskService, 0x6201};
constexpr Type begin_fn{Kind::TaskService, 0x6202};
constexpr Type end_fn{Kind::TaskService, 0x6203};
constexpr Type work_fn{Kind::TaskService, 0x6204};
constexpr Type ready_fn{Kind::TaskService, 0x6205};
constexpr Type callback{Kind::TaskService, 0x6206};
constexpr Type context_fn{Kind::TaskService, 0x6207};
constexpr Type pointer{Kind::TaskService, 0x6208};
constexpr Type params{Kind::TaskService, 0x6209};
constexpr Type params_addr{Kind::TaskService, 0x620A};
constexpr Type promise{Kind::TaskService, 0x620B};
constexpr Type rw_task{Kind::TaskService, 0x620C};
constexpr Type semaphore{Kind::TaskService, 0x620D};
constexpr Type context{Kind::TaskService, 0x620E};
constexpr Type void_result{Kind::TaskService, 0x620F};
constexpr Type void_addr{Kind::TaskService, 0x6210};
constexpr Type completion{Kind::TaskService, 0x6211};
constexpr Type promise_stream_addr{Kind::TaskService, 0x6212};
constexpr Type scheduler{Kind::TaskService, 2};
inline bool valid(Type type) {
    return type.kind == Kind::TaskService && type.token >= 0x6201u && type.token <= 0x6212u;
}
}  // namespace stream_apm_slot

// Private stream APM frames only. Types describe the signed CoreLib
// methods below, never application arguments or additional ABI slots.
enum class StreamApmRole : uint8_t {
    None, BeginEndRead, BeginEndWrite, Trim, PromiseCtor, PromiseCallback, PromiseComplete,
    BeginReadDelegate, BeginWriteDelegate, EndReadDelegate, EndWriteDelegate,
    ReadDelegate, WriteDelegate, ReadyDelegate,
    SyncBeginRead, SyncBeginWrite, SyncEndRead, SyncEndWrite,
    NullBeginRead, NullBeginWrite, NullEndRead, NullEndWrite,
    BaseBeginRead, BaseBeginWrite, BeginRead, BeginWrite, EndRead, EndWrite,
    WorkCtor, WorkComplete, WorkInvoke, Clear, Ready, Start, Release
};

enum class StreamApmOp : uint32_t {
    Call, HasOverride, InitParams, SetBuffer, SetOffset, SetCount,
    GetBuffer, GetOffset, GetCount,
    Closure, Cached, Publish, Function, Delegate,
    NewPromise, BasePromiseCtor, SetPromiseStream, SetPromiseEnd,
    GetPromiseStream, GetPromiseEnd, AddrPromiseStream, InitPromiseStream,
    AsyncCallback, InvokeBegin, InvokeEnd, InvokeAsyncCallback,
    CompletedSync, AsyncState, IsPromise,
    TrySetResult, DangerousSetResult, TrySetCanceled, TrySetException,
    InnerStream, InitVoid,
    DefaultTask, AdapterBegin, AdapterEnd, AdapterEndInt,
    Semaphore, LoadSemaphore, WaitAsync, WaitSync, Release,
    NewWork, BaseWorkCtor, SetWorkField, GetWorkField, CaptureContext, AddCompletion,
    IsCompleted, InitCancel, ContinueWith, SetScheduler, Schedule,
    IsWork, CastWork, GetAwaiter, GetResult,
    RunContext, ContextCached, ContextPublish, ContextDelegate,
    Guard
};

enum class StreamApmWorkField : uint32_t {
    IsRead = 0, Apm = 1, EndCalled = 2, Stream = 3, Buffer = 4,
    Offset = 5, Count = 6, Callback = 7, Context = 8
};
StreamApmRole stream_apm_role(const Method& method);

enum class StreamWorkOp : uint32_t {
    Call, Factory, Scheduler, Current, Closure, Cached, Publish, Function, Delegate,
    CastStream, Create, Schedule, Guard
};

enum class LinkedTaskOp : uint32_t {
    Source, State, Token, Completed, CacheAddress, CacheRead, CacheWrite,
    InitToken, InitResult, Pending, Canceled, SetFault, SetCanceled, Result, FromResult
};

// A private address to the signed or unsigned two-word value under construction.
inline constexpr Type linked_int128_address{Kind::NativeAddress, 0x102u};
inline constexpr Type linked_uint128_address{Kind::NativeAddress, 0x103u};
inline constexpr Type linked_wide_int_span{Kind::LinkedU32Span, 0x109u};
inline constexpr Type linked_wide_ro_span{Kind::LinkedU32Span, 0x119u};
inline constexpr Type linked_wide_span_address{Kind::LinkedU32SpanAddress, 0x109u};
inline constexpr Type linked_wide_ro_span_address{Kind::LinkedU32SpanAddress, 0x119u};
inline constexpr Type linked_wide_u4_ref{Kind::LinkedU32Reference, 0x109u};
inline constexpr Type linked_wide_ro_u4_ref{Kind::LinkedU32Reference, 0x119u};
inline constexpr uint8_t linked_int128_tag = 0x91;
inline constexpr uint8_t linked_uint128_tag = 0x92;
inline constexpr uint8_t linked_wide_span_tag = 0x99;
struct LinkedInt128Fields {
    uint32_t low = 0;
    uint32_t high = 0;
};
LinkedInt128Fields linked_int128_fields(const Module& module, uint32_t owner);

// Only the original ValueTuple<T,T> constructor can use this receiver.
// It constructs a NativePair by value, with the element tag retained.
inline Type linked_tuple_address(uint8_t tag) {
    if (tag == 9) return {Kind::ValueTupleAddress, 2};
    if (tag == 10) return linked_i8_pair_address;
    if (tag == 12 || tag == 13) return {Kind::IntPairAddress, tag};
    return {};
}

// Closed caller-visible integer pairs reuse the same tags and field
// order as MethodDef slots. A nested pair is one by-value argument.
inline uint8_t linked_integer_tuple_tag(const std::vector<uint8_t>& fields) {
    return fields.size() == 2 ? metadata::record_shape::tuple_tag(fields[0], fields[1]) : 0;
}

uint8_t linked_integer_tuple_request(const Module& module, uint32_t token, uint32_t* type_ref = nullptr);

struct LinkedFunction;
class LinkedBitConverter;
struct LinkedModules;
class LinkedScalarConversion;
class LinkedSpanOrder;
class LinkedGuid;
class LinkedStreamArray;
class LinkedInternalSubstring;
class LinkedSpanTransfer;
struct SpanTransferRequest;
struct TimeComparerRequest;
struct TimeComparerTarget;

// Borrowed from the binding registry. An enum uses its defining TypeDef.
// A closed framework pair retains the TypeRef in the original caller.
// Each token only has meaning within the accompanying image.
struct LinkedEnum {
    const Image* image = nullptr;
    uint32_t token = 0;

    bool operator==(const LinkedEnum& other) const {
        return image == other.image && token == other.token;
    }
    bool operator<(const LinkedEnum& other) const {
        return image == other.image ? token < other.token : std::less<const Image*>{}(image, other.image);
    }
};

// Preserve exact CLI storage identities. Several tags have the same stack
// width, and !0 and !!0 are independent even when their values coincide.
struct LinkedArguments {
    std::vector<uint8_t> declaring;
    std::vector<uint8_t> method;
    // Named slot origins, in declaring then method order. Keep the legacy
    // field name for existing scalar/enum consumers. Pair slots require
    // both a verified TypeRef and the private closed-pair storage tag.
    std::vector<LinkedEnum> enum_types{};

    uint32_t enum_token(size_t slot) const noexcept {
        return slot < enum_types.size() ? enum_types[slot].token : 0;
    }

    bool empty() const noexcept { return declaring.empty() && method.empty(); }
    bool operator==(const LinkedArguments& other) const {
        return declaring == other.declaring && method == other.method && enum_types == other.enum_types;
    }
};

// An explicit enum declaration has a position even when no generic
// argument names it. Number result, parameters, then locals in that order.
// The owner is the resolved TypeDef, never the referring module's RID.
struct LinkedEnumSlot {
    uint32_t position;
    LinkedEnum definition;

    bool operator==(const LinkedEnumSlot& other) const {
        return position == other.position && definition == other.definition;
    }
};

// The closed method path must preserve explicit named slots alongside
// evaluation-stack types. Signature projection replaces names on success.
// Locals append to the same list. A rejection leaves the outputs intact.
bool linked_closed_signature(const Module&, const LinkedModules&, const std::vector<uint8_t>& blob,
                             const LinkedArguments&, LinkedSignature&, std::vector<LinkedEnumSlot>& names);
bool linked_locals(const Module&, const Method&, const LinkedModules&, const LinkedArguments&,
                   std::vector<Type>& locals, std::vector<LinkedEnumSlot>& names);

// Returns zero for unsupported or non-enum declarations.
uint8_t linked_enum_tag(const Module& module, uint32_t token);

struct LinkedTarget {
    const Image* image = nullptr;
    const Method* method = nullptr;
    LinkedArguments arguments;
    bool inherited = false;
};

// Shared by the two interpreters. Only managed IL with optimization hints
// is admissible. A synchronized or runtime-provided method needs another
// execution contract even when its signature matches a known operation.
inline bool linked_static_body(const Method& method) {
    constexpr uint32_t hints = 0x0348u; // NoInlining, NoOptimization, AggressiveInlining/Optimization
    constexpr uint32_t attributes = 0x0887u; // visibility, HideBySig, SpecialName
    return method.il_size && !(method.impl_flags & ~hints) &&
        (method.flags & ~attributes) == 0x10u && (method.flags & 7u) != 7u &&
        method.name != ".cctor" && method.name != ".ctor";
}

inline bool linked_module_access(const Method& target, bool same_owner) {
    const auto access = target.flags & 7u;
    return same_owner || access == 3u || access == 5u || access == 6u;
}

enum class LinkedKind {
    Call, BitCast, Capability, Resource, Format, Box, Construct, Literal,
    ValueCtor, LoadValue, StoreValue, LoadField, StoreField,
    FieldToken, CreateSpan, AddOffset, ByteSpan, ByteOffset, ReadUnalignedU2, LittleEndian, ExceptionService,
    AsElementReference, ReadUnalignedR8, CopyBytes, ByteElementOffset,
    MonitorEnter, MonitorTry, MonitorOwned, MonitorSlow,
    ClearBytes, EmptyBytes, NewBytes,
    MonitorExit, MonitorHandle, MonitorLeave,
    TypeLiteral, TypeFromHandle, ObjectType, RuntimeTypeCast, TypeName, UnsupportedBranch, InitializeValue,
    MonitorPulse, MonitorPulseAll, MonitorWait, JsonAdvance, JsonReadFailure,
    ModF, Floor, Ceiling, TypeToken, HandleType, ExceptionCtor, StreamSpan, StreamArray,
    TaskField, TaskService, TaskInitialize,
    GlobalizationMode, ReinterpretBytes, WordOffset, ConstrainedValue, Trigonometric, StreamInstance, CurrentManagedThreadId,
    StringPointer, StringPoolCall, SkipInitialization, ReinterpretUnsigned, StreamMemory, StringSlice,
    ThreadHandle, GetCurrentThread,
    ThreadStateQuery, JsonSpanCall, JsonEscapedText, JsonCopyValue,
    ThreadYield, ThreadSleep, ThreadSpin, RangeComparer, StreamWork, JsonStringValue, StreamApm, GCCollect,
    WriteUnalignedU4, ClearU4Span, AsByteReference, RandomBytes, WideBox
};

inline bool linked_monitor_service(LinkedKind kind) {
    return kind == LinkedKind::MonitorEnter || kind == LinkedKind::MonitorTry ||
           kind == LinkedKind::MonitorOwned || kind == LinkedKind::MonitorSlow ||
           kind == LinkedKind::MonitorExit || kind == LinkedKind::MonitorHandle ||
           kind == LinkedKind::MonitorLeave || kind == LinkedKind::MonitorPulse ||
           kind == LinkedKind::MonitorPulseAll || kind == LinkedKind::MonitorWait;
}

enum class LinkedField {
    None, DecimalFlags, DecimalHigh, DecimalLow64, SpanLength, SpanReference, StringLength, ListSize, ListItems, StringData,
    HalfValue, NFloatValue, StringFirstChar, StreamOpen, StreamWritable, StreamOrigin, StreamPosition,
    StreamLength, StreamCapacity, StreamBuffer, PackedBytes,
    JsonFinal, JsonSequence, JsonEscaped, JsonStart, JsonConsumed, JsonTotal, JsonTextValue, StringEmpty, JsonToken,
    JsonOptions, JsonMaxDepth, JsonComments, JsonTrailing, JsonMultiple,
    DateData, TimeTicks, TupleItem1, TupleItem2, DateNumber, ClockTicks,
    BuilderChars, BuilderPrevious, BuilderLength, BuilderOffset, BuilderMaximum,
    JsonLine, JsonBytePosition, JsonInObject, JsonContainer, JsonStateEscaped,
    JsonBeforeComment, JsonStateToken, JsonPreviousToken, JsonStateOptions, JsonStack,
    JsonBuffer, JsonIsFinal, JsonInputSequence, JsonUsed, JsonEarlierBytes,
    JsonLastSegment, JsonMultiSegment, JsonNext, JsonPosition, JsonSource,
    JsonValueSpan, JsonTokenStart, JsonHasSequence, JsonValueSequence, JsonEmptySequence,
    StreamExpandable, RuneValue, CalendarReadOnly, JsonStackDepth,
    StreamExposable, ExceptionMessage, ExceptionCode, ExceptionResult,
    OffsetMinutes, OffsetDate, OffsetDateData, WideLower, WideUpper, TimeSpanMaximum, DecimalStatic,
    Int128Low, Int128High, ManagedThreadId, StringHandlePointer, SynchronizedStream, CurrentThread,
    ThreadIdentity, ThreadHandleValue, NativeZero, ExceptionInner, HashSeed
};

inline bool linked_wide_integer(Kind kind) {
    return kind == Kind::Int128Bits || kind == Kind::UInt128Bits;
}

// Both creation and comparison consume the same two immutable UInt64 fields.
struct LinkedWideLayout {
    Kind kind = Kind::Void;
    uint32_t owner = 0, low = 0, high = 0;
    void layout(const Module& core, uint32_t type);
};

// These types expose public CompareTo(Object). DateTimeOffset implements
// the interface member explicitly and must not bind to this public shape.
inline bool linked_time_object_order(Kind kind) {
    return kind == Kind::DateOnly || kind == Kind::TimeOnly ||
           kind == Kind::TimeSpan || kind == Kind::DateTime;
}

// A read-only ldflda into DateTimeOffset never becomes an ordinary
// DateTime variable address. Only its underlying date data can be read.
inline constexpr Type linked_offset_date_address{
    Kind::DateTimeAddress, static_cast<uint32_t>(LinkedField::OffsetDate)};

constexpr uint32_t json_part_index(LinkedField field) {
    return static_cast<uint32_t>(field) - static_cast<uint32_t>(LinkedField::JsonLine);
}

constexpr uint32_t json_part_count = json_part_index(LinkedField::JsonStack) + 1;
constexpr uint32_t json_reader_count = json_part_index(LinkedField::JsonValueSequence) + 1;

// The private reader continuation lives in the immutable cursor pool. An
// opaque component may only flow to the same component of another snapshot.
constexpr Type json_part_type(LinkedField field) {
    if (field == LinkedField::JsonStateOptions) return {Kind::JsonReadSettings};
    if (field == LinkedField::JsonStateEscaped || field == LinkedField::JsonStateToken)
        return {Kind::I32};
    return {Kind::LinkedJsonPart, static_cast<uint32_t>(field)};
}

// A char borrow is a view of the active string receiver. Distinguish
// it from a UInt32 FieldRVA reference even when both use the same value slot.
inline constexpr Type linked_char_reference{Kind::LinkedU32Reference, 3};

// A writable reference to the String argument, never a user-visible pointer.
// AsPointer qualifies this address with the declaring handle's TypeDef.
inline constexpr Type linked_string_slot{Kind::NativeAddress, 0x0e};

// A Char* into a suspended caller's single Char argument. Keep it distinct
// from managed Char& and from a reference into a string or span.
inline constexpr Type linked_trim_pointer{Kind::CharAddress, 0x0f03};

// Only a frame-local view of a builder chunk. It must never enter the char[] pool.
inline constexpr Type linked_builder_chars{Kind::CharArray, 3};

// Preserve the element type even for immutable data. No implicit conversion
// between a byte table and Decimal's UInt32 table is allowed.
inline constexpr Type linked_byte_reference{Kind::LinkedU32Reference, 5};
inline constexpr Type linked_i2_reference{Kind::LinkedU32Reference, 6};
inline constexpr Type linked_u2_reference{Kind::LinkedU32Reference, 7};
inline bool linked_word_reference(Type type) {
    return type == linked_i2_reference || type == linked_u2_reference;
}
inline constexpr Type linked_byte_span_address{Kind::LinkedU32SpanAddress, 5};
inline constexpr Type linked_byte_span{Kind::LinkedU32Span, 5};
inline constexpr Type linked_byte_handle{Kind::FieldHandle, 5};

struct LinkedEdge {
    LinkedKind kind = LinkedKind::Call;
    LinkedField field = LinkedField::None;
    Signature signature;
    const LinkedFunction* target = nullptr;
    const Method* service = nullptr;
    uint8_t element = 0;
    const char* exception = nullptr;
    std::u16string text;
    std::vector<uint32_t> data;
};

// Operands, handler tokens and locals belong to this frame's module. All
// pointers into the image set are borrowed for the lifetime of the registry.
// An immutable projection of one closed span receiver. A CLI tag alone
// cannot distinguish two valuetypes or Task from Task<Int32>. The declaring
// TypeSpec and forwarding chain are checked before a graph receives a borrow.
struct LinkedSpanBorrow {
    Type view;
    Type reference;
    uint8_t tag;
    const char* name = nullptr;
    const char* ns = nullptr;

    Type element_address() const {
        if (tag == 2 && (view == Type{Kind::NumericSpan, 2} || view == Type{Kind::ReadOnlyNumericSpan, 2}))
            return {Kind::ByRef, 2};
        if (tag == 3 && (view == Type{Kind::CharSpan} || view == Type{Kind::ReadOnlyCharSpan}))
            return {Kind::CharAddress};
        if (tag == 4 && (view == Type{Kind::NumericSpan, 4} || view == Type{Kind::ReadOnlyNumericSpan, 4}))
            return {Kind::ByRef, 4};
        if (tag == 5 && (view == Type{Kind::ByteSpan} || view == Type{Kind::ReadOnlyByteSpan}))
            return {Kind::ByteAddress};
        if (tag == 6 && (view == Type{Kind::NumericSpan, 6} || view == Type{Kind::ReadOnlyNumericSpan, 6}))
            return {Kind::ByRef, 6};
        if (tag == 7 && (view == Type{Kind::NumericSpan, 7} || view == Type{Kind::ReadOnlyNumericSpan, 7}))
            return {Kind::ByRef, 7};
        if (tag == 8 && (view == Type{Kind::Span} || view == Type{Kind::ReadOnlySpan}))
            return {Kind::ByRef};
        if (tag == 9 && (view == Type{Kind::Span, 9} || view == Type{Kind::ReadOnlySpan, 9}))
            return {Kind::ByRef, 9};
        if ((tag == 10 || tag == 11 || tag == 13) &&
            (view == Type{Kind::NumericSpan, tag} || view == Type{Kind::ReadOnlyNumericSpan, tag}))
            return {Kind::NativeAddress, tag};
        if (tag == 12 && (view == Type{Kind::SingleSpan} || view == Type{Kind::ReadOnlySingleSpan}))
            return {Kind::NativeAddress, 12};
        if (tag == 14 && view == Type{Kind::ReadOnlyStringSpan})
            return {Kind::ReferenceAddress};
        if (tag == 28 && view == Type{Kind::ReadOnlyObjectSpan})
            return {Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)};
        return {};
    }

    bool writable() const {
        return view.kind == Kind::ByteSpan || view.kind == Kind::CharSpan || view.kind == Kind::Span ||
               view.kind == Kind::SingleSpan || view.kind == Kind::RangeSpan || view.kind == Kind::NumericSpan ||
               view.kind == Kind::ValueSpan;
    }
};

// Each route fixes the exact receiver and, for a SyncStream, its inner stream.
enum class StreamRoute : uint8_t { Memory, NullSource, NullSink, SyncMemory, SyncNull };

struct LinkedFunction {
    Function function;
    LinkedArguments arguments;
    const LinkedModules* bindings = nullptr; // borrowed from the plan's owning registry
    LinkedSignature slots;
    Type receiver; // implicit this, if any
    StreamRoute stream_route = StreamRoute::Memory;
    const Module* module = nullptr;
    Plan scope;
    std::map<uint32_t, LinkedEdge> edges; // original IL offset
    const LinkedSpanBorrow* borrow = nullptr; // static descriptor, never a storage address
    std::vector<LinkedEnumSlot> enum_slots{};

    bool round_mode() const {
        return function.method && function.method->name == "Round" &&
               (slots.parameters.size() == 2 || slots.parameters.size() == 3) &&
               slots.parameters.back() == 0x11 &&
               ((slots.result == 12 && (function.method->type == "System.MathF" ||
                                        function.method->type == "System.Single")) ||
                (slots.result == 13 && (function.method->type == "System.Math" ||
                                        function.method->type == "System.Double")));
    }

    bool sincos_pair() const {
        const auto type = function.signature.result;
        return function.method && function.method->name == "SinCos" &&
               ((type == Type{Kind::NativePair, 12} && function.method->type == "System.MathF") ||
                (type == Type{Kind::NativePair, 13} && function.method->type == "System.Math")) &&
               slots.result == 0x15 && slots.parameters.size() == 1 && slots.parameters[0] == type.token;
    }

    bool truncation() const {
        return function.method && function.method->name == "Truncate" &&
               (function.method->type == "System.Math" || function.method->type == "System.MathF") &&
               (slots.result == 12 || slots.result == 13);
    }

    bool enum_error() const {
        return function.method && function.method->type == "System.ThrowHelper" &&
               function.method->name == "ThrowArgumentException_InvalidEnumValue";
    }

    bool type_from_handle() const {
        return function.method && function.method->type == "System.Type" &&
               function.method->name == "GetTypeFromHandle";
    }

    bool string_pool_call() const {
        return function.method && function.method->type == "System.String" &&
               (function.method->name == "Intern" || function.method->name == "IsInterned") &&
               module && linked_core_module(*module);
    }

    bool string_handle_ctor() const {
        return function.method && function.method->name == ".ctor" &&
               function.method->type == "System.Runtime.CompilerServices.StringHandleOnStack" &&
               module && linked_core_module(*module);
    }

    bool thread_alive() const {
        return function.method && function.method->type == "System.Threading.Thread" &&
               function.method->name == "get_IsAlive" && module && linked_core_module(*module);
    }

    bool thread_state() const {
        return function.method && function.method->type == "System.Threading.Thread" &&
               function.method->name == "get_ThreadState" && module && linked_core_module(*module);
    }

    bool thread_native() const {
        return function.method && function.method->type == "System.Threading.Thread" &&
               function.method->name == "GetNativeHandle" && module && linked_core_module(*module);
    }

    bool thread_handle_ctor() const {
        return function.method && function.method->type == "System.Threading.ThreadHandle" &&
               function.method->name == ".ctor" && module && linked_core_module(*module);
    }

    bool thread_keep_alive() const {
        return function.method && function.method->type == "System.GC" &&
               function.method->name == "KeepAlive" && module && linked_core_module(*module) &&
               function.signature.parameters.size() == 1 &&
               function.signature.parameters.front().kind == Kind::SyncPrimitive;
    }

    bool thread_state_frame() const {
        return thread_alive() || thread_state() || thread_native() || thread_handle_ctor() || thread_keep_alive();
    }

    bool current_thread(bool initialize = false) const {
        return function.method && function.method->type == "System.Threading.Thread" &&
               function.method->name == (initialize ? "InitializeCurrentThread" : "get_CurrentThread") &&
               module && linked_core_module(*module);
    }

    bool thread_schedule() const {
        return function.method && function.method->type == "System.Threading.Thread" &&
               (function.method->name == "Yield" || function.method->name == "Sleep" ||
                function.method->name == "SpinWait" || function.method->name == "LongSpinWait") &&
               module && linked_core_module(*module);
    }

    bool monitor() const {
        return function.method && function.method->type == "System.Threading.Monitor" &&
               module && linked_core_module(*module);
    }

    bool monitor_wait_wrapper() const {
        return monitor() && function.method->name == "Wait" && function.method->flags == 0x96 &&
               slots.parameters.size() == 2 && slots.parameters[0] == 28 && slots.parameters[1] == 8;
    }

    bool monitor_wait_bridge() const {
        return monitor() && function.method->name == "Wait" && function.method->flags == 0x91 &&
               function.signature.parameters.size() == 2 &&
               function.signature.parameters[0].kind == Kind::ReadOnlyObjectAddress &&
               function.signature.parameters[0].token != 0;
    }

    bool monitor_object_slot(size_t index) const {
        if (!monitor()) return false;
        const auto& name = function.method->name;
        return (index == 0 && (name == "TryEnter_Slowpath" || name == "Enter_Slowpath" ||
                                name == "Pulse" || name == "PulseAll" || monitor_wait_wrapper())) ||
               (index == 1 && name == "Exit_Slowpath");
    }

    // A checked interface call can borrow a private scalar box or a managed heap box.
    bool boxed_receiver() const {
        return receiver == Type{Kind::Object} && function.signature.instance;
    }

    // ILogB owns its argument. Only the three instance readers may borrow
    // it, and only get_Exponent may forward it to get_BiasedExponent.
    Kind exponent_kind() const {
        return function.method ? linked_exponent_kind(*function.method) : Kind::Void;
    }

    Type exponent_address() const {
        switch (exponent_kind()) {
        case Kind::F32: return {Kind::NativeAddress, 12};
        case Kind::F64: return {Kind::NativeAddress, 13};
        case Kind::HalfBits: return {Kind::NativeAddress, 0x101};
        default: return {};
        }
    }

    bool exponent_reader() const {
        return function.signature.instance && receiver.kind == Kind::NativeAddress &&
               receiver == exponent_address();
    }

    bool exponent_argument() const {
        return !function.signature.instance && exponent_kind() != Kind::Void &&
               function.method->name == "ILogB";
    }

    bool exponent_call(const LinkedFunction& target) const {
        if (!target.exponent_reader() || module != target.module || exponent_kind() != target.exponent_kind())
            return false;
        if (target.function.method->name == "get_BiasedExponent")
            return exponent_reader() && function.method->name == "get_Exponent";
        return exponent_argument();
    }

    Kind boxed_kind() const;
    uint8_t boxed_load() const;

    bool comparison_receiver() const {
        return linked_integer_address(receiver);
    }

    bool range_check() const {
        return function.method && function.method->type == "System.ArgumentOutOfRangeException" &&
               !linked_range_helper(function.method->name).empty();
    }

    bool equality_guard() const {
        return range_check() && (function.method->name == "ThrowIfEqual" ||
                                 function.method->name == "ThrowIfNotEqual");
    }

    // Only an ordering guard may borrow its first scalar for CompareTo.
    bool comparison_guard() const {
        return range_check() && !equality_guard() && slots.parameters.size() == 3 &&
               linked_range_integer(slots.parameters.front());
    }

    bool list_receiver() const {
        return receiver == Type{Kind::IntList} && arguments.enum_types.empty() && arguments.method.empty() &&
               arguments.declaring.size() == 1 && arguments.declaring.front() == 8;
    }

    bool calendar_receiver() const {
        return receiver.kind == Kind::CalendarReference && arguments.empty() && !borrow;
    }

    bool calendar_algorithm_slot() const {
        return receiver == Type{Kind::CalendarReference} && function.method &&
               function.method->name == "get_AlgorithmType";
    }

    bool char_receiver() const {
        return receiver == Type{Kind::CharAddress} && arguments.empty() &&
               slots.signature.instance && slots.parameters.size() == 1 && slots.parameters.front() == 3;
    }

    Type json_value() const {
        if (receiver == Type{Kind::JsonReaderAddress}) return {Kind::JsonReader};
        if (receiver == Type{Kind::JsonTextAddress}) return {Kind::JsonText};
        if (receiver == Type{Kind::JsonReadSettingsAddress}) return {Kind::JsonReadSettings};
        if (receiver == Type{Kind::JsonStateAddress}) return {Kind::JsonState};
        return {};
    }

    bool json_setter() const {
        return slots.result == 1 && slots.parameters.size() == 1 &&
               ((receiver == Type{Kind::JsonReadSettingsAddress} &&
                 (slots.parameters.front() == 2 || slots.parameters.front() == 8)) ||
                receiver == Type{Kind::JsonReaderAddress});
    }

    bool reader_ctor() const {
        return receiver == Type{Kind::JsonReaderAddress} && slots.result == 1 && function.method &&
               function.method->name == ".ctor" && (slots.parameters.size() == 2 || slots.parameters.size() == 3);
    }

    bool reader_writer() const {
        return receiver == Type{Kind::JsonReaderAddress} && json_setter();
    }

    bool json_depth_setter() const {
        return receiver == Type{Kind::JsonReadSettingsAddress} && json_setter() && slots.parameters.front() == 8;
    }

    bool json_span_empty() const {
        return function.method && function.method->type == "System.ReadOnlySpan`1" &&
               function.method->name == "get_Empty" && slots.signature.result.kind == Kind::ReadOnlyByteSpan;
    }

    static bool numeric_resource(std::string_view name) {
        return name == "get_FormatByte" || name == "get_FormatSByte" ||
               name == "get_FormatInt16" || name == "get_FormatInt32" || name == "get_FormatInt64" ||
               name == "get_FormatInt128" || name == "get_FormatUInt16" || name == "get_FormatUInt32" ||
               name == "get_FormatUInt64" || name == "get_FormatUInt128" || name == "get_FormatHalf" ||
               name == "get_FormatSingle" || name == "get_FormatDouble" || name == "get_FormatDecimal";
    }

    bool json_error_helper() const {
        const auto* method = function.method;
        return method && (method->type == "System.Text.Json.ThrowHelper" ||
                          (method->type == "System.SR" && (method->name == "get_MaxDepthMustBePositive" ||
                                                          method->name == "get_CannotSkip" ||
                                                          method->name == "get_InvalidCast" ||
                                                          method->name == "get_InvalidComparison" ||
                                                          numeric_resource(method->name))));
    }

    bool reader_boolean() const {
        return function.method && receiver == Type{Kind::JsonReaderAddress} && function.method->name == "GetBoolean";
    }

    bool utf8_parser() const {
        return function.method && function.method->type == "System.Buffers.Text.Utf8Parser";
    }

    bool utf8_helper() const {
        return function.method && function.method->type == "System.Buffers.Text.ParserHelpers";
    }

    bool utf8_formats() const {
        return function.method && function.method->type == "System.ThrowHelper" &&
               function.method->name == "ThrowFormatException_BadFormatSpecifier";
    }

    bool utf8_input() const {
        return utf8_parser() || (utf8_helper() && function.method->name == "TryParseThrowFormatException");
    }

    uint8_t utf8_tag() const {
        if (!utf8_input() || slots.signature.parameters.size() < 2) return 0;
        const auto type = slots.signature.parameters[1];
        if (!linked_integer_address(type)) return 0;
        return type == Type{Kind::ByRef} ? 8 : static_cast<uint8_t>(type.token);
    }

    bool utf8_hex() const {
        return utf8_parser() && (function.method->name == "TryParseUInt32X" ||
                                 function.method->name == "TryParseUInt64X");
    }

    uint8_t reader_integer() const {
        if (!function.method || receiver != Type{Kind::JsonReaderAddress}) return 0;
        return linked_integer_text::reader_tag(function.method->name, &linked_integer_text::Overload::getter);
    }

    uint8_t reader_try_integer() const {
        if (!function.method || receiver != Type{Kind::JsonReaderAddress}) return 0;
        return linked_integer_text::reader_tag(function.method->name, &linked_integer_text::Overload::attempt);
    }

    uint8_t json_parse_integer() const {
        if (!function.method || function.method->type != "System.Text.Json.Utf8JsonReader" ||
            function.signature.instance) return 0;
        return linked_integer_text::reader_tag(function.method->name, &linked_integer_text::Overload::core);
    }

    bool json_format_error() const {
        return function.method && function.method->type == "System.Text.Json.ThrowHelper" &&
               function.method->name == "ThrowFormatException" && function.method->parameter_count == 1;
    }

    bool json_number_thrower() const {
        return function.method && function.method->type == "System.Text.Json.ThrowHelper" &&
               function.method->name == "ThrowInvalidOperationException_ExpectedNumber";
    }

    bool reader_string() const {
        return function.method && receiver == Type{Kind::JsonReaderAddress} &&
               (function.method->name == "GetString" || function.method->name == "GetComment");
    }

    bool reader_comment() const {
        return reader_string() && function.method->name == "GetComment";
    }

    // These methods select between ValueSpan and a copy of ValueSequence.
    bool reader_value_buffer() const {
        return reader_string() || reader_try_integer();
    }

    bool reader_copy() const {
        return function.method && receiver == Type{Kind::JsonReaderAddress} && function.method->name == "CopyString";
    }

    bool reader_text() const {
        return function.method && receiver == Type{Kind::JsonReaderAddress} &&
               (function.method->name == "ValueTextEquals" || function.method->name == "TextEqualsHelper" ||
                function.method->name == "UnescapeAndCompare");
    }

    bool reader_text_helper() const {
        return reader_text() && function.method->name == "TextEqualsHelper";
    }

    bool reader_escape() const {
        return reader_text() && function.method->name == "UnescapeAndCompare";
    }

    bool json_string_test() const {
        return function.method && function.method->type == "System.Text.Json.Utf8JsonReader" &&
               function.method->name == "IsTokenTypeString";
    }

    bool json_comparison_thrower() const {
        return function.method && function.method->type == "System.Text.Json.ThrowHelper" &&
               function.method->name == "ThrowInvalidOperationException_ExpectedStringComparison";
    }

    bool json_string_thrower() const {
        return function.method && function.method->type == "System.Text.Json.ThrowHelper" &&
               (function.method->name == "ThrowInvalidOperationException_ExpectedString" ||
                function.method->name == "ThrowInvalidOperationException_ExpectedComment");
    }

    bool json_boolean_thrower() const {
        return function.method && function.method->type == "System.Text.Json.ThrowHelper" &&
               function.method->name == "ThrowInvalidOperationException_ExpectedBoolean";
    }

    bool json_token_error() const {
        return function.method && function.method->type == "System.Text.Json.ThrowHelper" &&
               function.method->name == "GetInvalidOperationException" &&
               (function.method->parameter_count == 2 ||
                (function.method->parameter_count == 1 && slots.parameters.size() == 1 &&
                 slots.parameters.front() == 0x11));
    }

    bool reader_skip() const {
        if (!function.method || receiver != Type{Kind::JsonReaderAddress}) return false;
        const auto& name = function.method->name;
        return name == "TrySkip" || name == "Skip" || name == "SkipHelper" || name == "TrySkipPartial";
    }

    bool reader_read() const {
        return function.method && receiver == Type{Kind::JsonReaderAddress} && function.method->name == "Read";
    }

    bool reader_scan() const {
        if (!function.method || receiver != Type{Kind::JsonReaderAddress}) return false;
        const auto& name = function.method->name;
        return name == "ReadSingleSegment" || name == "SkipWhiteSpace" || name == "HasMoreData" ||
               name == "get_IsLastSpan" || name == "ConsumeNextTokenOrRollback";
    }

    bool reader_diagnostic() const {
        return reader_read() || (reader_scan() && (function.method->name == "ReadSingleSegment" ||
                                                   function.method->name == "HasMoreData"));
    }

    // A diagnostic span is initialized by initobj. SkipWhiteSpace instead
    // takes a readonly address of the span it copied from the reader.
    bool reader_span_local(const Instruction& ins) const {
        if (reader_diagnostic())
            return ins.op == 0x12 || ins.op == 0xfe15 ||
                   ins.op == (function.method->name == "ReadSingleSegment" ? 0x08u : 0x06u);
        return reader_scan() && function.method->name == "SkipWhiteSpace" && ins.op == 0x12;
    }

    bool reader_mutates() const {
        return reader_skip() || reader_read() || (reader_scan() && function.method->name != "get_IsLastSpan" &&
                                                  function.method->name != "HasMoreData");
    }

    bool reader_thrower() const {
        return function.method && function.method->type == "System.Text.Json.ThrowHelper" &&
               function.method->name == "ThrowJsonReaderException";
    }

    bool reader_iteration() const {
        if (!function.method) return false;
        if (receiver.kind == Kind::LinkedJsonStackAddress)
            return function.method->type == "System.Text.Json.BitStack" && function.method->name == "get_CurrentDepth";
        return reader_mutates() || reader_scan() || reader_boolean() || reader_text() || reader_copy() ||
               reader_integer() || reader_value_buffer() ||
               (receiver == Type{Kind::JsonReaderAddress} &&
               (function.method->name == "get_CurrentDepth" || function.method->name == "get_ValueSpan"));
    }

    bool json_ctor() const {
        return receiver == Type{Kind::JsonStateAddress} && slots.result == 1 &&
               function.method && function.method->name == ".ctor" &&
               (slots.parameters.size() == 1 || slots.parameters.size() == json_part_count);
    }

    bool json_capture() const {
        return receiver == Type{Kind::JsonReaderAddress} && slots.signature.result == Type{Kind::JsonState};
    }

    bool json_receiver() const {
        return arguments.empty() && slots.signature.instance && !borrow &&
               (reader_iteration() || (json_value() != Type{} &&
                (json_ctor() || reader_ctor() || json_setter() || (slots.parameters.empty() && slots.result != 1))));
    }

    Kind time_kind() const {
        if (!arguments.empty() || !slots.signature.instance) return Kind::Void;
        if (receiver == Type{Kind::DateTimeAddress}) return Kind::DateTime;
        if (receiver == Type{Kind::DateTimeOffsetAddress}) return Kind::DateTimeOffset;
        if (receiver == Type{Kind::TimeSpanAddress}) return Kind::TimeSpan;
        if (receiver == Type{Kind::DateOnlyAddress}) return Kind::DateOnly;
        if (receiver == Type{Kind::TimeOnlyAddress}) return Kind::TimeOnly;
        if (receiver == linked_int128_address && function.method && function.method->name == ".ctor")
            return Kind::Int128Bits;
        return Kind::Void;
    }

    Kind wide_int_kind() const {
        if (!arguments.empty() || !slots.signature.instance) return Kind::Void;
        if (receiver == linked_int128_address) return Kind::Int128Bits;
        if (receiver == linked_uint128_address) return Kind::UInt128Bits;
        return Kind::Void;
    }

    bool wide_int_receiver() const { return wide_int_kind() != Kind::Void; }

    bool wide_int_ctor() const {
        return wide_int_receiver() && function.method && function.method->name == ".ctor" &&
               slots.result == 1 && slots.signature.result == Type{};
    }

    bool wide_int_object_argument() const {
        return wide_int_receiver() && (slots.result == 2 || slots.result == 8) &&
               slots.parameters.size() == 1 && slots.parameters.front() == 0x1c &&
               slots.signature.parameters.size() == 1 && slots.signature.parameters.front() == Type{Kind::Object};
    }

    bool wide_int_typed_compare() const {
        return wide_int_receiver() && (slots.result == 2 || slots.result == 8) &&
               slots.parameters.size() == 1 && slots.parameters.front() == 0x11 &&
               slots.signature.parameters.size() == 1 &&
               slots.signature.parameters.front() == Type{wide_int_kind()};
    }

    bool wide_int_owner_method() const {
        return function.method && module && linked_core_module(*module) &&
               (function.method->type == "System.Int128" || function.method->type == "System.UInt128");
    }

    bool wide_int_static() const {
        return !slots.signature.instance && receiver == Type{} && arguments.empty() &&
               (wide_int_owner_method() ||
                (function.method && module && linked_core_module(*module) &&
                 ((function.method->type == "System.Math" &&
                   (function.method->name == "BigMul" && slots.result == 0x11 &&
                    slots.signature.result == Type{Kind::UInt128Bits})) ||
                  // Only the parameterless throw helpers belong to this graph.
                  // Stream and Task use overloads with ExceptionArgument/ExceptionResource.
                  (function.method->type == "System.Math" && !function.method->parameter_count &&
                   function.method->name == "ThrowNegateTwosCompOverflow") ||
                  (function.method->type == "System.ThrowHelper" && !function.method->parameter_count &&
                   (function.method->name == "ThrowOverflowException" ||
                    function.method->name == "ThrowDivideByZeroException" ||
                    function.method->name == "ThrowArgumentOutOfRangeException" ||
                    function.method->name == "ThrowIndexOutOfRangeException")))));
    }

    bool wide_int_div_slow() const {
        return wide_int_owner_method() && !slots.signature.instance &&
               function.method->type == "System.UInt128" &&
               (function.method->name == "<op_Division>g__DivideSlow|110_2" ||
                function.method->name == "<op_Division>g__AddDivisor|110_0" ||
                function.method->name == "<op_Division>g__DivideGuessTooBig|110_1" ||
                function.method->name == "<op_Division>g__SubtractDivisor|110_3");
    }

    bool wide_int_span() const {
        return module && linked_core_module(*module) && !borrow &&
               arguments.declaring.size() == 1 && arguments.declaring.front() == linked_wide_span_tag &&
               arguments.method.empty() && arguments.enum_types.empty() && function.method &&
               (function.method->type == "System.Span`1" || function.method->type == "System.ReadOnlySpan`1");
    }

    bool wide_int_span_ctor() const {
        return wide_int_span() && function.signature.instance && function.method->name == ".ctor";
    }

    bool wide_int_span_receiver() const {
        return wide_int_span() && function.signature.instance &&
               (receiver == linked_wide_span_address || receiver == linked_wide_ro_span_address);
    }

    bool wide_int_tuple_ctor() const {
        return slots.signature.instance && arguments.declaring.size() == 2 && arguments.method.empty() &&
               arguments.enum_types.empty() && arguments.declaring[0] == arguments.declaring[1] &&
               (arguments.declaring[0] == linked_int128_tag || arguments.declaring[0] == linked_uint128_tag) &&
               function.method && function.method->type == "System.ValueTuple`2" &&
               function.method->name == ".ctor" && module && linked_core_module(*module);
    }

    bool wide_int_min_max() const {
        return function.method && module && linked_core_module(*module) &&
               function.method->type == "System.Math" && function.method->name == "ThrowMinMaxException" &&
               slots.parameters.size() == 2 && slots.parameters[0] == slots.parameters[1] &&
               (slots.parameters[0] == linked_int128_tag || slots.parameters[0] == linked_uint128_tag);
    }

    bool wide_int_hash_combine() const {
        return function.method && module && linked_core_module(*module) &&
               function.method->type == "System.HashCode" && function.method->name == "Combine" &&
               arguments.declaring.empty() && arguments.method.size() == 2 &&
               arguments.method[0] == 11 && arguments.method[1] == 11;
    }

    bool wide_int_hash_helper() const {
        return function.method && module && linked_core_module(*module) &&
               function.method->type == "System.HashCode" &&
               (function.method->name == "MixEmptyState" || function.method->name == "QueueRound" ||
                function.method->name == "MixFinal" || function.method->name == "GenerateGlobalSeed" ||
                function.method->name == ".cctor");
    }

    bool wide_int_call() const {
        return wide_int_receiver() || wide_int_static() || wide_int_span() ||
               wide_int_tuple_ctor() || wide_int_min_max() || wide_int_hash_combine() || wide_int_hash_helper();
    }

    bool time_receiver() const { return time_kind() != Kind::Void; }

    bool time_comparer() const {
        return comparer_reference(receiver) && receiver.token >= 2;
    }
    bool local_comparer() const { return local_comparer_owner(receiver) != 0; }

    bool time_object_argument() const {
        return time_receiver() && (slots.result == 2 || (slots.result == 8 && linked_time_object_order(time_kind()))) &&
               slots.parameters.size() == 1 &&
               slots.parameters.front() == 0x1c && slots.signature.parameters.size() == 1 &&
               slots.signature.parameters.front() == Type{Kind::Object};
    }

    bool time_ctor() const {
        return time_receiver() && function.method && function.method->name == ".ctor" &&
               slots.result == 1 && slots.signature.result == Type{};
    }

    bool offset_ticks_ctor() const {
        const auto& params = slots.signature.parameters;
        return time_ctor() && time_kind() == Kind::DateTimeOffset && function.method->flags == 0x1886 &&
               slots.parameters.size() == 2 && slots.parameters[0] == 10 && slots.parameters[1] == 0x11 &&
               params.size() == 2 && params[0] == Type{Kind::I64} && params[1] == Type{Kind::TimeSpan};
    }

    bool unix_time_factory() const {
        const auto& sig = slots.signature;
        return function.method && function.method->type == "System.DateTimeOffset" &&
               (function.method->name == "FromUnixTimeSeconds" ||
                function.method->name == "FromUnixTimeMilliseconds") &&
               !sig.instance && receiver == Type{} && arguments.empty() &&
               slots.result == 0x11 && sig.result == Type{Kind::DateTimeOffset} &&
               slots.parameters.size() == 1 && slots.parameters.front() == 10 &&
               sig.parameters.size() == 1 && sig.parameters.front() == Type{Kind::I64};
    }

    // The first parameter of this generic thrower is the name. The value
    // and both limits use the same closed scalar type starting at slot one.
    bool range_thrower() const {
        return function.method && function.method->type == "System.ThrowHelper" &&
               function.method->name == "ThrowArgumentOutOfRange_Range" && module && linked_core_module(*module);
    }

    bool time_day_factory() const {
        const auto& sig = slots.signature;
        return !sig.instance && receiver == Type{} && arguments.empty() &&
               slots.result == 0x11 && sig.result == Type{Kind::DateOnly} &&
               slots.parameters.size() == 1 && slots.parameters.front() == 8 &&
               sig.parameters.size() == 1 && sig.parameters.front() == Type{Kind::I32};
    }

    bool time_interval_factory() const {
        const auto& sig = slots.signature;
        return !sig.instance && receiver == Type{} && arguments.empty() &&
               slots.result == 0x11 && sig.result == Type{Kind::TimeOnly} &&
               slots.parameters.size() == 1 && slots.parameters.front() == 0x11 &&
               sig.parameters.size() == 1 && sig.parameters.front() == Type{Kind::TimeSpan};
    }

    // Only the last by-value TimeSpan supplies the assembly-visible ticks.
    bool date_duration() const {
        const auto& sig = slots.signature;
        if (!arguments.empty() || sig.result != Type{Kind::DateTime} || slots.result != 0x11 ||
            sig.parameters.size() != (sig.instance ? 1u : 2u) || slots.parameters.size() != sig.parameters.size() ||
            slots.parameters.back() != 0x11 || sig.parameters.back() != Type{Kind::TimeSpan}) return false;
        return sig.instance ? time_kind() == Kind::DateTime :
            receiver == Type{} && slots.parameters[0] == 0x11 && sig.parameters[0] == Type{Kind::DateTime};
    }

    bool date_pair() const {
        const auto& sig = slots.signature;
        return time_kind() == Kind::DateTime && arguments.empty() && sig.instance && sig.result == Type{} &&
               slots.result == 1 && !slots.readonly_parameters && slots.out_parameters == 3 &&
               sig.parameters.size() == 2 && slots.parameters.size() == 2 &&
               slots.parameters[0] == 0x10 && slots.parameters[1] == 0x10 &&
               sig.parameters[0] == Type{Kind::DateOnlyAddress} && sig.parameters[1] == Type{Kind::TimeOnlyAddress} &&
               function.method && function.method->type == "System.DateTime" &&
               function.method->name == "Deconstruct" && module && linked_core_module(*module);
    }

    bool date_parts() const {
        if (date_pair()) return true;
        const auto& sig = slots.signature;
        const auto count = sig.parameters.size();
        if (!arguments.empty() || slots.result != 1 || sig.result != Type{} || slots.readonly_parameters ||
            slots.parameters.size() != count || count < 2 || count > 5) return false;
        // Require the CoreLib method as well as its byref shape. User methods
        // with the same signatures stay on the ordinary byref verifier.
        const auto* method = function.method;
        if (!method || !module || !linked_core_module(*module)) return false;
        if (sig.instance) {
            const bool date = method->type == "System.DateTime" && time_kind() == Kind::DateTime;
            const bool day = method->type == "System.DateOnly" && time_kind() == Kind::DateOnly;
            const bool clock = method->type == "System.TimeOnly" && time_kind() == Kind::TimeOnly;
            if (slots.out_parameters != (1u << count) - 1 ||
                !((date && method->name == "GetDate" && count == 3) ||
                  (date && method->name == "GetTime" && (count == 3 || count == 4)) ||
                  (method->name == "Deconstruct" && (clock || ((day || date) && count == 3))))) return false;
        } else if (method->type != "System.DateTime" || method->name != "GetDate" ||
                   receiver != Type{} || count != 4 || slots.out_parameters != 14 ||
                   slots.parameters[0] != 11 || sig.parameters[0] != Type{Kind::I64}) return false;
        for (size_t i = sig.instance ? 0u : 1u; i < count; ++i)
            if (slots.parameters[i] != 0x10 || sig.parameters[i] != Type{Kind::ByRef}) return false;
        return true;
    }

    bool clock_copy() const {
        return time_kind() == Kind::TimeOnly && slots.parameters.size() == 5 && date_parts();
    }

    bool clock_range() const {
        const auto& sig = slots.signature;
        return time_kind() == Kind::TimeOnly && sig.instance && arguments.empty() &&
               slots.result == 2 && sig.result == Type{Kind::I32} &&
               slots.parameters.size() == 2 && slots.parameters[0] == 0x11 && slots.parameters[1] == 0x11 &&
               sig.parameters.size() == 2 && sig.parameters[0] == Type{Kind::TimeOnly} &&
               sig.parameters[1] == Type{Kind::TimeOnly};
    }

    bool time_outputs() const { return time_wrap() || date_parts(); }

    bool date_shift() const {
        const auto& sig = slots.signature;
        return !sig.instance && receiver == Type{} && arguments.empty() && sig.result == Type{Kind::DateTime} &&
               slots.result == 0x11 && slots.parameters.size() == 2 && slots.parameters[0] == 0x11 &&
               slots.parameters[1] == 8 && sig.parameters.size() == 2 &&
               sig.parameters[0] == Type{Kind::DateTime} && sig.parameters[1] == Type{Kind::I32} &&
               function.method && function.method->type == "System.DateTime" && module && linked_core_module(*module);
    }

    // Identify the stack shape only. The binder and verifier separately
    // check the static member, owner, layout, parameter and result tokens.
    bool time_static() const {
        const auto& sig = slots.signature;
        if (sig.instance || receiver != Type{} || !arguments.empty()) return false;
        if (time_day_factory() || unix_time_factory() || date_duration() || date_shift() || date_parts()) return true;
        if (sig.parameters.empty()) {
            return slots.parameters.empty() && slots.result == 0x11 &&
                   (sig.result == Type{Kind::DateOnly} || sig.result == Type{Kind::TimeOnly});
        }
        if (sig.parameters.size() != slots.parameters.size()) return false;
        // Private Int128 intermediates retain all four words. The binder
        // verifies each named slot against its local TypeDef.
        const Type wide{Kind::Int128Bits};
        const auto input = sig.parameters.front();
        if (sig.result == wide || input == wide) {
            const auto count = sig.parameters.size();
            if (count > 2 || (input != wide && input != Type{Kind::I64})) return false;
            for (size_t i = 0; i < count; ++i)
                if (sig.parameters[i] != input || slots.parameters[i] != (input == wide ? 0x11 : 10)) return false;
            // Comparisons, Min/Max and unary plus use the general wide
            // projection, even when a duration calls a comparison.
            if (sig.result == wide)
                return slots.result == 0x11 && (input != wide || (count == 2 && function.method &&
                       function.method->name == "op_Addition"));
            if (count != 1) return false;
            return (slots.result == 10 && sig.result == Type{Kind::I64}) ||
                   (slots.result == 0x11 && sig.result == Type{Kind::TimeSpan});
        }
        if (slots.result == 0x11 && sig.result == Type{Kind::TimeSpan}) {
            const auto count = slots.parameters.size();
            const auto tag = slots.parameters.front();
            if (count == 1 && tag == 0x11) return sig.parameters.front() == Type{Kind::TimeSpan};
            if (count == 2 && tag != slots.parameters[1]) {
                // The duration is copied by value. Only its slot may be
                // borrowed by get_Ticks, in either multiplication order.
                const auto span = tag == 13 ? 1u : 0u;
                return slots.parameters[span] == 0x11 && sig.parameters[span] == Type{Kind::TimeSpan} &&
                       slots.parameters[1 - span] == 13 && sig.parameters[1 - span] == Type{Kind::F64};
            }
            if (tag == 8 || tag == 10 || tag == 13) {
                if (count > 6 || (tag == 13 && count > 2)) return false;
                for (size_t i = 0; i < count; ++i) {
                    const uint8_t expected = count == 1 || tag == 13 ? tag : count - i > 4 ? 8 : 10;
                    const Type type{expected == 8 ? Kind::I32 : expected == 10 ? Kind::I64 : Kind::F64};
                    if (slots.parameters[i] != expected || sig.parameters[i] != type) return false;
                }
                return true;
            }
        }
        if (sig.parameters.size() != 2 || slots.parameters.size() != 2 ||
            slots.parameters[0] != 0x11 || slots.parameters[1] != 0x11) return false;
        const auto value = sig.parameters[0];
        if (value != sig.parameters[1])
            return (value == Type{Kind::DateTimeOffset} || value == Type{Kind::DateTime}) &&
                   sig.parameters[1] == Type{Kind::TimeSpan} &&
                   slots.result == 0x11 && sig.result == Type{Kind::DateTimeOffset};
        if (value == Type{Kind::DateTimeOffset})
            return ((slots.result == 2 || slots.result == 8) && sig.result == Type{Kind::I32}) ||
                   (slots.result == 0x11 && sig.result == Type{Kind::TimeSpan});
        if (value == Type{Kind::TimeSpan})
            return ((slots.result == 2 || slots.result == 8) && sig.result == Type{Kind::I32}) ||
                   (slots.result == 13 && sig.result == Type{Kind::F64}) ||
                   (slots.result == 0x11 && sig.result == value);
        return (value == Type{Kind::DateTime} && (slots.result == 2 || slots.result == 8) &&
                sig.result == Type{Kind::I32}) ||
               (slots.result == 2 && sig.result == Type{Kind::I32} &&
                (value == Type{Kind::DateOnly} || value == Type{Kind::TimeOnly})) ||
               (slots.result == 0x11 && sig.result == Type{Kind::TimeSpan} &&
                (value == Type{Kind::TimeOnly} || value == Type{Kind::DateTime}));
    }

    bool time_call() const { return time_receiver() || time_conversion() || time_static(); }

    // Shape only. The defining module must also validate the method and
    // resolve both named types before the graph can use this argument.
    bool time_parameter() const {
        const auto& parameters = slots.signature.parameters;
        return arguments.empty() && slots.parameters.size() == 1 && slots.parameters.front() == 0x11 &&
               parameters.size() == 1 &&
               (parameters.front() == Type{Kind::DateTime} || parameters.front() == Type{Kind::DateOnly} ||
                parameters.front() == Type{Kind::TimeOnly} || parameters.front() == Type{Kind::DateTimeOffset} ||
                parameters.front() == Type{Kind::TimeSpan});
    }

    bool date_units() const {
        const auto& sig = slots.signature;
        return time_kind() == Kind::DateTime && sig.instance && arguments.empty() && slots.result == 0x11 &&
               sig.result == Type{Kind::DateTime} && sig.parameters.size() == 3 && slots.parameters.size() == 3 &&
               slots.parameters[0] == 13 && slots.parameters[1] == 10 && slots.parameters[2] == 10 &&
               sig.parameters[0] == Type{Kind::F64} && sig.parameters[1] == Type{Kind::I64} &&
               sig.parameters[2] == Type{Kind::I64} && function.method && function.method->name == "AddUnits" &&
               function.method->type == "System.DateTime" && module && linked_core_module(*module);
    }

    bool time_offset() const {
        const auto& sig = slots.signature;
        if (!time_receiver() || slots.result != 0x11 || sig.result != Type{time_kind()} ||
            sig.parameters.size() != 1 || slots.parameters.size() != 1) return false;
        const auto tag = slots.parameters.front();
        const auto type = sig.parameters.front();
        return (time_kind() == Kind::TimeSpan && tag == 13 && type == Type{Kind::F64}) ||
               (time_kind() == Kind::DateOnly && tag == 8 && type == Type{Kind::I32}) ||
               ((time_kind() == Kind::DateTime || time_kind() == Kind::DateTimeOffset) &&
                ((tag == 8 && type == Type{Kind::I32}) || (tag == 10 && type == Type{Kind::I64}) ||
                 (tag == 13 && type == Type{Kind::F64}))) ||
               (time_kind() == Kind::TimeOnly && ((tag == 10 && type == Type{Kind::I64}) ||
                                                 (tag == 13 && type == Type{Kind::F64})));
    }

    // The second named argument is a checked DateTimeKind. Its underlying
    // Int32 is never addressable as a borrowed time value.
    bool time_with_kind() const {
        const auto& sig = slots.signature;
        return arguments.empty() && slots.result == 0x11 && sig.result == Type{Kind::DateTime} &&
               slots.parameters.size() == 2 && slots.parameters[0] == 0x11 && slots.parameters[1] == 0x11 &&
               sig.parameters.size() == 2 && sig.parameters[1] == Type{Kind::I32} &&
               (sig.instance ? time_kind() == Kind::DateOnly && sig.parameters[0] == Type{Kind::TimeOnly}
                             : receiver == Type{} && sig.parameters[0] == Type{Kind::DateTime});
    }

    bool time_conversion() const {
        return time_with_kind() || (!calendar_receiver() && time_parameter() && !time_static());
    }

    bool time_wrap() const {
        const auto& sig = slots.signature;
        if (time_kind() != Kind::TimeOnly || !sig.instance || slots.result != 0x11 ||
            sig.result != Type{Kind::TimeOnly} || slots.parameters.size() != 2 || sig.parameters.size() != 2 ||
            slots.out_parameters != 2 || slots.readonly_parameters || slots.parameters[1] != 0x10 ||
            sig.parameters[1] != Type{Kind::ByRef}) return false;
        const auto tag = slots.parameters.front();
        const auto type = sig.parameters.front();
        return (tag == 0x11 && type == Type{Kind::TimeSpan}) || (tag == 10 && type == Type{Kind::I64}) ||
               (tag == 13 && type == Type{Kind::F64});
    }

    bool time_argument(size_t position, Type value) const {
        if (time_with_kind())
            return position == (slots.signature.instance ? 1u : 0u) && value == slots.signature.parameters.front();
        // The split DateTime constructor borrows its two private argument
        // copies, never its receiver or the optional DateTimeKind enum.
        if (time_ctor() && time_kind() == Kind::DateTime && (position == 1 || position == 2))
            return position <= slots.parameters.size() && position <= slots.signature.parameters.size() &&
                   slots.parameters[position - 1] == 0x11 && slots.signature.parameters[position - 1] == value &&
                   value == Type{position == 1 ? Kind::DateOnly : Kind::TimeOnly};
        if (time_wrap())
            return position == 1 && value == Type{Kind::TimeSpan} && slots.signature.parameters.front() == value;
        if (time_comparer())
            return position && position <= slots.signature.parameters.size() &&
                   value == slots.signature.parameters[position - 1];
        if (time_static())
            return value.kind != Kind::Int128Bits && position < slots.parameters.size() &&
                   slots.parameters[position] == 0x11 && value == slots.signature.parameters[position];
        return time_parameter() && position == (slots.signature.instance ? 1u : 0u) &&
               value == slots.signature.parameters.front();
    }

    // A projected Int64 borrow keeps its enclosing frame and slot. In an
    // instance method that slot holds this, not a copy of the duration.
    bool time_tick_source(size_t position) const {
        return time_static() ? time_argument(position, {Kind::TimeSpan}) :
               !position && time_kind() == Kind::TimeSpan && !time_ctor();
    }

    bool time_copy_field() const {
        return (time_kind() == Kind::DateOnly || time_kind() == Kind::TimeOnly) &&
               (time_object_argument() || clock_range() ||
                (time_parameter() && slots.signature.parameters.front() == Type{time_kind()}));
    }

    Type time_storage_address(size_t position) const {
        if (time_tick_source(position)) return {Kind::NativeAddress, 10};
        if (position || !time_copy_field() || !time_parameter() || !function.method ||
            function.method->name != "CompareTo") return {};
        return time_kind() == Kind::DateOnly ? linked_u4_address : Type{Kind::NativeAddress, 11};
    }

    // Compare, CompareTo and GetHashCode copy UTC ticks into a signed
    // Int64 local. Its address belongs to this frame, not to an offset field.
    bool offset_tick_local() const {
        return function.method && function.method->type == "System.DateTimeOffset" &&
               (function.method->name == "Compare" || function.method->name == "CompareTo" ||
                function.method->name == "GetHashCode") &&
               function.locals.size() == 1 && function.locals.front() == Type{Kind::I64};
    }

    bool time_temporary(size_t position, Type value) const {
        const auto first = function.signature.parameters.size() + (function.signature.instance ? 1u : 0u);
        if (position < first || position - first >= function.locals.size() ||
            function.locals[position - first] != value) return false;
        if (time_kind() == Kind::TimeOnly && date_parts())
            return position == first && value == Type{clock_copy() ? Kind::TimeOnly : Kind::DateTime};
        return (time_object_argument() && time_kind() == Kind::DateTimeOffset && value == Type{Kind::DateTimeOffset}) ||
               ((time_kind() == Kind::DateOnly || time_kind() == Kind::DateTimeOffset) &&
                value == Type{Kind::DateTime}) ||
               (time_conversion() && slots.signature.result == Type{Kind::TimeOnly} && value == Type{Kind::TimeSpan});
    }

    bool time_tuple_ctor() const {
        if (!slots.signature.instance || arguments.declaring.size() != 2 ||
            !arguments.method.empty()) return false;
        if (const auto shape = linked_integer_tuple_tag(arguments.declaring))
            return receiver == Type{Kind::ValueTupleAddress, linked_record_type(shape).token};
        if (!arguments.enum_types.empty()) return false;
        const auto tag = arguments.declaring.front();
        return tag == arguments.declaring.back() && receiver != Type{} && receiver == linked_tuple_address(tag);
    }

    bool rune_last_utf8() const {
        return function.method && function.method->type == "System.Text.Rune" &&
               function.method->name == "DecodeLastFromUtf8";
    }

    bool rune_decoder() const {
        const auto span = rune_span_kind();
        return span == Kind::ReadOnlyByteSpan || span == Kind::ReadOnlyCharSpan;
    }

    bool rune_formatter() const {
        return function.method && function.method->type == "System.Text.Rune" &&
            (function.method->name == "System.IUtf8SpanFormattable.TryFormat" ||
             function.method->name == "System.ISpanFormattable.TryFormat");
    }

    bool rune_comparable() const {
        return function.method && function.method->type == "System.Text.Rune" &&
            function.method->name == "System.IComparable.CompareTo" &&
            slots.signature.instance && slots.result == 8 && slots.parameters == std::vector<uint8_t>{0x1c};
    }

    bool rune_instance_compare() const {
        return function.method && function.method->type == "System.Text.Rune" &&
            function.method->name == "CompareTo" && slots.signature.instance &&
            slots.result == 8 && slots.parameters == std::vector<uint8_t>{0x11};
    }

    bool rune_equals_typed() const {
        return function.method && function.method->type == "System.Text.Rune" &&
            function.method->name == "Equals" && slots.signature.instance &&
            slots.result == 2 && slots.parameters == std::vector<uint8_t>{0x11};
    }

    bool rune_equals_object() const {
        return function.method && function.method->type == "System.Text.Rune" &&
            function.method->name == "Equals" && slots.signature.instance &&
            slots.result == 2 && slots.parameters == std::vector<uint8_t>{0x1c};
    }

    bool rune_hash_override() const {
        return function.method && function.method->type == "System.Text.Rune" &&
            function.method->name == "GetHashCode" && slots.signature.instance &&
            slots.result == 8 && slots.parameters.empty();
    }

    bool rune_object_argument() const {
        return rune_equals_object() || rune_comparable();
    }

    bool rune_object_override() const {
        return rune_equals_object() || rune_hash_override();
    }

    bool rune_comparison_reader() const {
        return rune_instance_compare() || rune_equals_typed() || rune_object_argument() || rune_hash_override();
    }

    Kind rune_span_kind() const {
        if (!function.method || function.method->type != "System.Text.Rune") return Kind::Void;
        const auto& name = function.method->name;
        if (name == "DecodeFromUtf16" || name == "DecodeLastFromUtf16") return Kind::ReadOnlyCharSpan;
        if (name == "DecodeFromUtf8" || name == "DecodeLastFromUtf8") return Kind::ReadOnlyByteSpan;
        if (name == "TryEncodeToUtf8" || name == "EncodeToUtf8" ||
            name == "System.IUtf8SpanFormattable.TryFormat") return Kind::ByteSpan;
        if (name == "TryEncodeToUtf16" || name == "EncodeToUtf16" ||
            name == "System.ISpanFormattable.TryFormat") return Kind::CharSpan;
        return Kind::Void;
    }

    bool rune_encoder() const {
        const auto span = rune_span_kind();
        return span == Kind::ByteSpan || span == Kind::CharSpan;
    }

    // A classifier borrows its one Rune argument for IsAscii, IsBmp and
    // Value. An encoder helper borrows the first argument in the same way.
    bool rune_value_source() const {
        const auto& sig = function.signature;
        return function.method && function.method->type == "System.Text.Rune" && !sig.instance &&
               (sig.parameters.size() == 1 || (sig.parameters.size() == 3 && rune_writer())) &&
               sig.parameters.front() == Type{Kind::Rune};
    }

    bool rune_writer() const {
        return rune_encoder() && !function.signature.instance;
    }

    bool rune_surrogates() const {
        return function.method && function.method->type == "System.Text.UnicodeUtility" &&
               function.method->name == "GetUtf16SurrogatesFromSupplementaryPlaneScalar";
    }

    bool rune_ctor() const {
        return receiver == Type{Kind::RuneAddress} && function.method &&
            function.method->type == "System.Text.Rune" && function.method->name == ".ctor";
    }

    bool decimal_receiver() const {
        const auto* method = function.method;
        return method && receiver == Type{Kind::DecimalAddress} && arguments.empty() &&
               slots.signature.instance && linked_decimal_family(method->type, method->name, slots);
    }

    // Only the parameterless, single-Char and Char-array public overloads are roots.
    // Their private children keep the same invocation-owned string.
    bool trim_entry() const {
        return receiver == Type{Kind::String} && arguments.empty() && slots.signature.instance &&
               slots.result == 14 && function.method &&
               (slots.parameters.empty() ||
                (slots.parameters.size() == 1 &&
                 (slots.parameters.front() == 3 || slots.parameters.front() == 0x1d))) &&
               (function.method->name == "Trim" || function.method->name == "TrimStart" ||
                function.method->name == "TrimEnd");
    }

    bool trim_helper() const {
        return receiver == Type{Kind::String} && arguments.empty() && slots.signature.instance &&
               slots.result == 14 && function.method &&
               (function.method->name == "TrimWhiteSpaceHelper" || function.method->name == "TrimHelper" ||
                function.method->name == "CreateTrimmedString");
    }

    bool trim_char_entry() const {
        return trim_entry() && slots.parameters.size() == 1 && slots.parameters.front() == 3;
    }

    bool trim_array_entry() const {
        return trim_entry() && slots.parameters.size() == 1 && slots.parameters.front() == 0x1d;
    }

    bool trim_char_helper() const {
        return trim_helper() && function.method->name == "TrimHelper";
    }

    bool string_indexer() const {
        return receiver == Type{Kind::String} && arguments.empty() && slots.result == 3 &&
               slots.parameters.size() == 1 && slots.parameters.front() == 8;
    }

    bool string_char_test() const {
        return receiver == Type{Kind::String} && arguments.empty() && slots.signature.instance &&
               slots.result == 2 && slots.parameters.size() == 1 && slots.parameters.front() == 3;
    }

    bool string_data_reader() const {
        return string_indexer() || (string_char_test() && function.method && function.method->name == "EndsWith");
    }

    bool sync_factory() const {
        return function.method && function.method->type == "System.IO.Stream" &&
            function.method->name == "Synchronized";
    }

    // The unpublished receiver can only be lent to its base constructors.
    bool sync_initializer() const {
        return receiver.kind == Kind::IoRecord && function.method && function.method->name == ".ctor";
    }

    StreamApmRole apm_role() const {
        if ((stream_route != StreamRoute::SyncMemory && stream_route != StreamRoute::SyncNull) ||
            !function.method) return StreamApmRole::None;
        return stream_apm_role(*function.method);
    }

    bool apm_worker() const { return apm_role() != StreamApmRole::None; }

    bool apm_begin() const {
        return apm_role() == StreamApmRole::SyncBeginRead || apm_role() == StreamApmRole::SyncBeginWrite;
    }

    bool apm_sync() const {
        const auto r = apm_role();
        return r == StreamApmRole::SyncBeginRead || r == StreamApmRole::SyncBeginWrite ||
               r == StreamApmRole::SyncEndRead || r == StreamApmRole::SyncEndWrite;
    }

    bool apm_write() const { return (slots.readonly_parameters & (1u << 31)) != 0; }

    bool stream_receiver() const {
        return receiver.kind == Kind::IoRecord && arguments.empty() && !sync_initializer() && !apm_worker();
    }

    bool sync_stream_receiver() const {
        return stream_receiver() && function.method &&
            (stream_route == StreamRoute::SyncMemory || stream_route == StreamRoute::SyncNull) &&
            function.method->type == "System.IO.Stream+SyncStream";
    }

    bool null_stream_receiver() const {
        return stream_receiver() && (stream_route == StreamRoute::NullSource ||
            ((stream_route == StreamRoute::NullSink || stream_route == StreamRoute::SyncNull) &&
             function.method && function.method->type == "System.IO.Stream+NullStream"));
    }

    bool async_flush() const {
        return stream_receiver() && function.method && function.method->name == "FlushAsync";
    }

    bool synchronized_flush() const {
        return async_flush() && function.method->type == "System.IO.Stream" &&
            (stream_route == StreamRoute::SyncMemory || stream_route == StreamRoute::SyncNull);
    }

    bool flush_callback() const {
        return function.method && function.method->type == "System.IO.Stream+<>c" &&
            function.method->name == "<FlushAsync>b__38_0";
    }

    bool flush_worker() const {
        if (!function.method || (stream_route != StreamRoute::SyncMemory && stream_route != StreamRoute::SyncNull))
            return false;
        const auto& method = *function.method;
        return (synchronized_flush() && method.parameter_count == 1) || flush_callback() ||
            method.type == "System.Threading.Tasks.TaskFactory" ||
            method.type == "System.Threading.Tasks.TaskScheduler" ||
            (method.type == "System.Threading.Tasks.Task" &&
             (method.name == "get_Factory" || method.name == "get_InternalCurrent" ||
              method.name == "InternalCurrentIfAttached" || method.name == "InternalStartNew"));
    }

    bool task_helper() const {
        if (!function.method) return false;
        const auto& type = function.method->type;
        const bool helper = value_factory() || type == "System.Threading.Tasks.CachedCompletedInt32Task" ||
               type == "System.Threading.CancellationToken" ||
               type == "System.Threading.CancellationTokenSource" ||
               (type == "System.OperationCanceledException" && function.method->name == "get_CancellationToken") ||
               (type == "System.Threading.Tasks.Task" && (function.method->name == "FromCanceled" ||
                function.method->name == "FromException" || function.method->name == "get_CompletedTask"));
        return helper && module && linked_core_module(*module);
    }

    bool token_argument(uint32_t index) const {
        // Both virtual slots end with a by-value CancellationToken.
        return (task_override() && index == slots.parameters.size() && index &&
                function.signature.parameters.back() == Type{Kind::CancelToken}) ||
            (task_helper() && !index && !function.signature.instance &&
             function.signature.parameters.size() == 1 && function.signature.parameters[0] == Type{Kind::CancelToken});
    }

    bool async_stream() const {
        return stream_receiver() && function.method &&
               (function.method->name == "WriteAsync" || function.method->name == "ReadAsync");
    }

    bool synchronized_buffer() const {
        return async_stream() && function.method->type == "System.IO.Stream" &&
            (stream_route == StreamRoute::SyncMemory || stream_route == StreamRoute::SyncNull);
    }

    bool async_override() const {
        return async_stream() && (function.method->type != "System.IO.Stream" ||
            (synchronized_buffer() && slots.parameters.size() == 4));
    }

    bool async_memory() const {
        return async_stream() && slots.parameters.size() == 2 && slots.parameters[0] == 0x15;
    }

    bool value_factory() const {
        return function.method && function.method->type == "System.Threading.Tasks.ValueTask" &&
               (function.method->name == "FromCanceled" || function.method->name == "FromException");
    }

    bool async_copy() const {
        return stream_receiver() && function.method && function.method->name == "CopyToAsync";
    }

    bool async_copy_override() const {
        return async_copy() && function.method->type != "System.IO.Stream";
    }

    bool task_stream() const {
        return async_stream() || async_copy() || async_flush();
    }

    bool task_override() const {
        return task_stream() && (function.method->type != "System.IO.Stream" ||
            (synchronized_flush() && function.method->parameter_count == 1) ||
            (synchronized_buffer() && slots.parameters.size() == 4));
    }

    bool array_argument() const {
        return array_transfer() || exact_array() || (async_stream() && !async_memory()) ||
            apm_role() == StreamApmRole::BeginRead || apm_role() == StreamApmRole::BeginWrite;
    }

    bool readonly_array() const {
        return stream_writer() || (async_stream() && function.method->name == "WriteAsync") ||
            (apm_worker() && apm_write());
    }

    bool span_transfer() const {
        return stream_receiver() && function.method && slots.parameters.size() == 1 &&
            slots.parameters[0] == 0x15 &&
            (function.method->name == "Read" || function.method->name == "Write");
    }

    // The public entry points share the private, nonvirtual read loop.
    bool stream_read_loop() const {
        return stream_receiver() && function.method && function.method->type == "System.IO.Stream" &&
               function.method->name == "ReadAtLeastCore";
    }

    bool stream_read_entry() const {
        return stream_receiver() && function.method && function.method->type == "System.IO.Stream" &&
               (function.method->name == "ReadExactly" || function.method->name == "ReadAtLeast");
    }

    bool exact_array() const {
        return stream_read_entry() && slots.parameters.size() == 3 && slots.parameters.front() == 0x1d;
    }

    bool stream_span_argument() const {
        return span_transfer() || stream_read_loop() || (stream_read_entry() && !exact_array());
    }

    bool read_minimum_validator() const {
        return function.method && function.method->type == "System.IO.Stream" &&
            function.method->name == "ValidateReadAtLeastArguments";
    }

    bool end_of_file_helper() const {
        return function.method && function.method->type == "System.ThrowHelper" &&
            (function.method->name == "ThrowEndOfFileException" ||
             function.method->name == "CreateEndOfFileException" ||
             function.method->name == "ThrowNotSupportedException_UnreadableStream" ||
             function.method->name == "ThrowNotSupportedException_UnwritableStream");
    }

    bool array_reader() const {
        return stream_receiver() && function.method && function.method->name == "Read" && !span_transfer();
    }

    bool stream_writer() const {
        return stream_receiver() && function.method &&
            (function.method->name == "Write" || function.method->name == "WriteByte");
    }

    bool array_transfer() const {
        return array_reader() || (stream_writer() && function.method->name == "Write" && !span_transfer());
    }

    bool stream_snapshot() const {
        return stream_receiver() && function.method && function.method->type == "System.IO.MemoryStream" &&
               function.method->name == "ToArray";
    }

    bool stream_segment() const {
        return stream_receiver() && function.method && function.method->type == "System.IO.MemoryStream" &&
               function.method->name == "TryGetBuffer";
    }

    bool exposes_buffer() const {
        return stream_receiver() && function.method && function.method->type == "System.IO.MemoryStream" &&
               function.method->name == "GetBuffer";
    }

    // An unpublished exception is lent to its verified initializer chain.
    bool exception_initializer() const {
        return receiver == Type{Kind::Exception} && function.method && function.signature.instance;
    }

    bool stream_transfer() const {
        return stream_receiver() && function.method &&
            (function.method->name == "WriteTo" || function.method->name == "CopyTo" || async_copy());
    }

    bool string_guard() const {
        if (!function.method || function.method->type != "System.ArgumentException") return false;
        const auto& name = function.method->name;
        return name == "ThrowIfNullOrEmpty" || name == "ThrowIfNullOrWhiteSpace" ||
               name == "ThrowNullOrEmptyException" || name == "ThrowNullOrWhiteSpaceException";
    }

    bool copy_validator() const {
        return function.method && function.method->type == "System.IO.Stream" &&
            function.method->name == "ValidateCopyToArguments" && function.origin &&
            function.origin->assembly_name == "System.Private.CoreLib";
    }

    bool length_setter() const {
        return stream_receiver() && function.method && function.method->name == "SetLength";
    }

    // Only these methods receive a writable view for the verified Array.Clear
    // service. Element access still requires a directional read or write.
    bool changes_length() const {
        return stream_writer() || length_setter();
    }

    bool capacity_setter() const {
        return stream_receiver() && function.method && function.method->name == "set_Capacity";
    }

    bool buffer_validator() const {
        return function.method && function.method->type == "System.IO.Stream" &&
            function.method->name == "ValidateBufferArguments" && function.origin &&
            function.origin->assembly_name == "System.Private.CoreLib";
    }

    bool buffer_exception_helper() const {
        return function.method && function.method->type == "System.ThrowHelper" &&
            !slots.parameters.empty() && slots.parameters.front() == 0x11 && function.origin &&
            function.origin->assembly_name == "System.Private.CoreLib";
    }

    bool builder_receiver() const {
        return receiver == Type{Kind::Builder} && arguments.empty() && arguments.enum_types.empty() &&
               slots.signature.instance && !borrow;
    }

    bool builder_writer() const {
        return builder_receiver() && slots.result == 1 && function.method && function.method->name == "set_Chars";
    }

    bool reference_accessor() const {
        return (receiver == Type{Kind::String} && arguments.empty()) || list_receiver() ||
               stream_receiver() || builder_receiver() || calendar_receiver() || time_comparer();
    }

    // A caller-owned view and a CoreLib FieldRVA share an IL
    // body, never closure identity, address provenance or storage handles.
    bool borrowed_span_receiver() const {
        return borrow && receiver == Type{Kind::LinkedU32SpanAddress} &&
               arguments.enum_types.empty() && arguments.method.empty() &&
               arguments.declaring.size() == 1 && arguments.declaring.front() == borrow->tag &&
               ((slots.result == 0x10 && borrow->reference != Type{} &&
                 slots.parameters.size() == 1 && slots.parameters.front() == 8) ||
                ((slots.result == 8 || slots.result == 2) && slots.parameters.empty()) ||
                borrowed_span_slice());
    }

    bool borrowed_span_slice() const {
        return borrow && slots.result == 0x15 && (slots.parameters.size() == 1 || slots.parameters.size() == 2) &&
               slots.parameters.front() == 8 && slots.parameters.back() == 8;
    }

    bool borrowed_span_ctor() const {
        return borrow && receiver == Type{Kind::LinkedU32SpanAddress} && slots.result == 1 &&
               arguments.enum_types.empty() && arguments.method.empty() && arguments.declaring.size() == 1 &&
               arguments.declaring.front() == borrow->tag && !slots.parameters.empty() &&
               slots.parameters.front() == 0x10 &&
               ((slots.parameters.size() == 1 && borrow->element_address() != Type{}) ||
                (slots.parameters.size() == 2 && slots.parameters.back() == 8));
    }

    bool borrowed_element_ctor() const {
        return borrowed_span_ctor() && slots.parameters.size() == 1;
    }

    bool borrowed_span_item() const {
        return borrowed_span_receiver() && slots.result == 0x10;
    }
};

struct LinkedModules {
    virtual const Module& checked(const Image&, const Method&) const = 0;
    virtual bool verified_scalar(const Image&, uint32_t token, const metadata::MemberIdentity&) = 0;
    virtual LinkedTarget resolve(const Image& source, uint32_t token, const metadata::MemberIdentity&) const = 0;
    // Only a previously verified, closed caller may supply a nonempty scope.
    virtual LinkedTarget close(const Image& source, uint32_t token, const LinkedArguments& caller,
                               uint32_t caller_method) const = 0;
    virtual bool signature(const Image&, const Method&, uint8_t instantiation,
                           bool internal, LinkedSignature&) const = 0;
    virtual uint8_t enum_storage(const LinkedEnum& value) const = 0;
    // Return the integral tag and publish the owning TypeDef together.
    // Registries without a catalog cannot authorize explicit enum slots.
    virtual uint8_t enum_definition(LinkedEnum, LinkedEnum&) const { return 0; }
    // A TypeRef is meaningful only in its own image. Standalone graph tests
    // without an assembly registry cannot grant access to a foreign CoreLib.
    virtual const Module* runtime_definition(const Module&, uint32_t, uint32_t&) const { return nullptr; }
    virtual const Module* memory_definition(const Module&, uint32_t, uint32_t&) const { return nullptr; }
    // The registry that owns CoreLib also owns any verified closed span
    // graphs. Execution only looks up previously bound MemberRefs.
    virtual const LinkedSpanTransfer* bind_stream_span(const Module&, uint32_t, const SpanTransferRequest&) {
        return nullptr;
    }
    virtual const LinkedSpanTransfer* stream_span(const Module&, uint32_t) const { return nullptr; }
    virtual const LinkedStreamArray* bind_stream_array(const Module&, uint32_t, const Method&) { return nullptr; }
    virtual const LinkedStreamArray* stream_array(const Module&, uint32_t) const { return nullptr; }
    virtual const LinkedInternalSubstring* bind_internal_substring(const Module&, const Method&) { return nullptr; }
    virtual const LinkedInternalSubstring* internal_substring(const Module&, uint32_t) const { return nullptr; }
protected:
    ~LinkedModules() = default;
};

// Only the dependency registry may seal an entry. Never rebind an edge to a
// different source image, MemberRef, or registry at execution time.
class LinkedGraph final {
public:
    const LinkedFunction& root() const { return functions_.front(); }
    const LinkedFunction* stream_entry(StreamRoute route) const;
    const LinkedFunction* calendar_override(uint32_t system) const;
    const LinkedFunction* boxed_override(Kind kind) const;
    const LinkedScalarConversion* conversion() const noexcept { return conversion_.get(); }
    const LinkedSpanOrder* span_order() const noexcept { return span_order_.get(); }
    const LinkedGuid* guid() const noexcept { return guid_.get(); }
    const LinkedBitConverter* bit_converter() const noexcept { return bit_converter_.get(); }
    static std::shared_ptr<const LinkedGraph> json_span_call(const LinkedFunction&, const Instruction&);
    uint32_t conversion_constraint() const noexcept { return constraint_; }
    size_t bytes() const { return bytes_; }
    size_t frame_bytes() const { return frame_bytes_; }
    // A constructed reference may project to a non-generic base. Conversely,
    // a plain reference may inherit a fixed construction independent of its caller.
    bool scoped() const { return !method_arguments_.empty() || !declaring_arguments_.empty(); }
    bool matches(const ManagedCalls* owner, const Image& source, uint32_t token,
                 const Function& caller) const {
        return owner == owner_ && &source == source_ && token == member_ &&
               (!constraint_ || (caller.method && caller.method->token == caller_token_)) &&
               (!constructed_ || (caller.method_arguments == method_arguments_ &&
                                  caller.declaring_arguments == declaring_arguments_));
    }

private:
    friend class novaclr::vm::ManagedCalls;
    LinkedGraph(const ManagedCalls*, const Module&, uint32_t, LinkedModules&, const metadata::MemberIdentity&);
    LinkedGraph(const ManagedCalls*, const Image&, uint32_t, const LinkedModules&, const Module&,
                const TimeComparerRequest&, const TimeComparerTarget&);
    void prepend_comparer(const TimeComparerRequest& site, const TimeComparerTarget& target,
                          const Module& core, const LinkedModules& bindings);
    LinkedGraph(const LinkedGraph&) = delete;
    LinkedGraph& operator=(const LinkedGraph&) = delete;
    LinkedGraph(const ManagedCalls*, const Image&, uint32_t, const Function&,
                std::shared_ptr<const LinkedSpanOrder>);
    LinkedGraph(const ManagedCalls*, const Image&, uint32_t, const Function&,
                std::shared_ptr<const LinkedGuid>);
    LinkedGraph(const ManagedCalls*, const Image&, uint32_t, const Function&,
                std::shared_ptr<const LinkedBitConverter>);
    LinkedGraph(const ManagedCalls*, const Image&, uint32_t, LinkedModules&, const LinkedTarget&,
                bool constructed, const Function* caller = nullptr, const LinkedSpanBorrow* borrow = nullptr,
                Type qualifier = {});
    // A constrained operator can select a private MethodImpl. Only this
    // constructor resolves its checked declaration before admitting that root.
    LinkedGraph(const ManagedCalls*, const Image&, const Instruction&, LinkedModules&, const Function&,
                const Module&, const metadata::ClosedMethodSpec&);
    LinkedGraph(const ManagedCalls*, const Image&, uint32_t, const Module&, const LinkedTarget&,
                const LinkedSignature&, const Function&, uint32_t constraint = 0,
                std::shared_ptr<const LinkedScalarConversion> conversion = {});
    const ManagedCalls* owner_;
    const Image* source_;
    uint32_t member_;
    bool constructed_;
    std::vector<Type> method_arguments_;
    std::vector<Type> declaring_arguments_;
    size_t bytes_ = 0;
    size_t frame_bytes_ = 0;
    std::deque<LinkedFunction> functions_;
    std::shared_ptr<const LinkedScalarConversion> conversion_;
    uint32_t constraint_ = 0;
    uint32_t caller_token_ = 0;
    std::shared_ptr<const LinkedSpanOrder> span_order_;
    // One separately verified graph per alternative receiver. Their IL and
    // retained frame maps count against the same caller's budgets.
    std::unique_ptr<std::deque<LinkedFunction>> null_source_;
    std::unique_ptr<std::deque<LinkedFunction>> null_sink_;
    std::unique_ptr<std::deque<LinkedFunction>> sync_memory_;
    std::unique_ptr<std::deque<LinkedFunction>> sync_null_;
    std::shared_ptr<const LinkedGuid> guid_;
    std::shared_ptr<const LinkedBitConverter> bit_converter_;
};

bool linked_convertible_member(const metadata::MemberIdentity& ref);
bool linked_rune_format_member(const metadata::MemberIdentity& ref);
LinkedTarget linked_rune_format_target(LinkedModules&, const Module&, uint32_t, const metadata::MemberIdentity&);
bool linked_rune_comparable_member(const metadata::MemberIdentity& ref);
LinkedTarget linked_rune_comparable_target(LinkedModules&, const Module&, uint32_t, const metadata::MemberIdentity&);
bool linked_char_comparison(const metadata::MemberIdentity& ref);
bool linked_casing_service(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge);
bool linked_utf8_parser_member(const metadata::MemberIdentity& ref);
LinkedTarget linked_utf8_parser(const Module& source, uint32_t token, const LinkedModules& modules,
                                uint8_t required = 0);
bool linked_json_sequence_gate(const LinkedFunction& body, const Instruction& ins);
bool linked_json_member(const metadata::MemberIdentity& ref);
bool linked_json_ctor(const Module& source, uint32_t member, const Module& target, const Method& method);
bool linked_json_result(const Module& source, uint32_t member, const Module& target, const Method& method);
bool linked_time_candidate(const metadata::MemberIdentity& ref);
bool linked_wide_int_candidate(const metadata::MemberIdentity& ref, const metadata::Tables* tables = nullptr);
bool linked_time_constructor(const LinkedFunction& body, const Instruction& ins, const LinkedFunction& target);
bool linked_string_order(const metadata::MemberIdentity& ref);
bool linked_string_instance(const metadata::MemberIdentity& ref);
// Each named slot retains the TypeRef RID in the caller's image.
struct LinkedCalendarMember {
    Type receiver;
    uint32_t result = 0;
    uint32_t date = 0;
    explicit operator bool() const { return receiver.kind == Kind::CalendarReference; }
};
LinkedCalendarMember linked_calendar_member(const metadata::MemberIdentity& ref);
bool linked_stream_service(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge);
bool valid_stream_memory_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge);
bool valid_stream_task_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge);
bool valid_stream_apm_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge);
bool valid_stream_pool_entry(const LinkedFunction& body, const Instruction& ins);
bool valid_stream_work_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge);
bool valid_string_slice_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge);
bool valid_stream_array_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge);
bool valid_stream_span_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge);
bool linked_stream_reader(const metadata::MemberIdentity& ref);
bool linked_literal_result(const LinkedFunction& body);
LinkedTarget linked_byte_helper(const LinkedFunction& body, const Instruction& ins);
LinkedTarget linked_json_helper(const LinkedFunction& body, const Instruction& ins);
bool linked_builder_instance(const metadata::MemberIdentity& ref);
// Return the unprojected enum token. A TypeRef and the target TypeDef
// must resolve to the same declaration before using Int32 stack storage.
uint32_t linked_sincos_result(std::string_view type, std::string_view name, const std::vector<uint8_t>& sig);
uint32_t linked_round_parameter(std::string_view type, std::string_view name, const std::vector<uint8_t>& sig);
bool linked_current_thread_member(const metadata::MemberIdentity& ref);
bool linked_current_thread_result(const Module& source, uint32_t member, const Module& target, const Method& method);
bool linked_thread_reader_member(const metadata::MemberIdentity& ref);
bool linked_thread_schedule_member(const metadata::MemberIdentity& ref);
bool linked_thread_receiver(const LinkedFunction& body);
bool linked_candidate(const metadata::MemberIdentity& ref);
bool linked_leaf_request(const metadata::MemberIdentity& ref);
bool linked_scalar_leaf(const Module& module, const Method& method);
bool linked_leaf_target(const LinkedModules& modules, const LinkedTarget& target);
bool linked_exception_call(const LinkedFunction& body, const Instruction& ins, Call& call);
bool linked_gc_collect_call(const LinkedFunction& body, const Instruction& ins);
// A linked user helper may pass an EDI handle by value in either direction.
// The caller and callee each resolve their own TypeRefs for dispatch
// handles and System.Exception before a handle crosses a frame.
bool linked_exception_signature(const Module& module, const std::vector<uint8_t>& blob,
                                LinkedSignature& result);
bool linked_decimal_candidate(const metadata::MemberIdentity& ref);
bool linked_exception_call(const LinkedFunction& caller, const Instruction& ins, const LinkedFunction& target);
bool linked_value_ctor(const LinkedFunction& body);
bool linked_constructor_instruction(const Instruction& ins, const LinkedFunction& body);
// Check an individual field use at a decoded ldfld offset. This does not
// authorize entry to the enclosing method or validate its other instructions.
bool linked_list_load(const Module& module, const Method& method, uint32_t offset, LinkedField field);
bool linked_list_reader(const Module& module, const Method& method);
bool valid_linked_value_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge);
bool valid_linked_internal(const LinkedFunction& body);
bool valid_linked_closure(const LinkedFunction& body);
bool valid_linked_closed_call(const LinkedFunction& body, const Instruction& ins,
                              const LinkedFunction& target);
bool valid_linked_internal_call(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge);
void verify_linked(const LinkedFunction& function);

}  // namespace novaclr::vm::typed

#endif
