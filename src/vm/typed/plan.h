#ifndef NOVACLR_VM_TYPED_PLAN_H
#define NOVACLR_VM_TYPED_PLAN_H

#include "ir/program.h"
#include "metadata/tables.h"

#include <cstdint>
#include <map>
#include <set>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace novaclr::vm {
class ManagedCalls;
class ManagedBody;
}

namespace novaclr::vm::typed {

using metadata::Image;
using metadata::Method;

// Named types carry full module-relative TypeDef or TypeRef tokens.
// ByRef is a managed address of an i32. SpanAddress points to a span slot.
enum class Kind : uint16_t {
    Void, I32, Object, Array, Null, ByRef, Span, ReadOnlySpan, SpanAddress,
    Function, FieldHandle, Delegate, String, Exception,
    // Operand identities only. Their evaluation stack representation is I32.
    Character, Boolean, I8, U8, I16, U16, U32,
    Struct, StructAddress, I64, F32, F64, BoxedStruct, StackPtr, TypedRef, TypeHandle,
    DelegateArray, StructArray, FunctionLocal, ReferenceAddress, Attribute, Tuple, NativeAddress,
    RuntimeType, ReadOnlyDelegateSpan, TypedRefAddress,
    FieldInfo, FieldInfoArray, Builder, Rune, RuneAddress, Segment, SegmentAddress,
    AppDomain, ValueTuple, ValueTupleAddress, ByteArray, ByteSpan, ReadOnlyByteSpan,
    ByteSpanAddress, IndexValue, RangeValue, IndexAddress, RangeAddress, ReadOnlyCharSpan,
    Memory, ReadOnlyMemory, MemoryAddress, ReadOnlyMemoryAddress,
    CharArray, CharSpan, CharSpanAddress, CharAddress, ObjectArray, StringArray,
    DelegateEnumerator, DelegateEnumeratorAddress,
    NullableInt, NullableAddress, AsyncResult, AssemblyContext, ReflectionScope, ReflectionScopeAddress,
    NativePair, Interpolated, InterpolatedAddress, AppendHandler, AppendHandlerAddress, DynamicHandle,
    ExceptionDispatch, ExceptionArray, ExceptionList, ExceptionEvent, UnhandledEvent,
    HalfBits, Int128Bits, UInt128Bits, BinarySpan, BinaryReadOnlySpan,
    CharMemory, ReadOnlyCharMemory, CharMemoryAddress, ReadOnlyCharMemoryAddress,
    StringRuneEnumerator, SpanRuneEnumerator, SpanLineEnumerator, TextEnumeratorAddress,
    CharEnumerator, StringComparer, WriteHandler, WriteHandlerAddress, ITuple,
    LongArray, SystemArray, ReadOnlyArray, ArrayEnumerator, PrimitiveArray, ExceptionData,
    ExceptionMethod, CancelToken, CancelAddress, IntComparer, MethodInfo,
    CompositeFormat, SpanSplitEnumerator, SpanSplitAddress, RangeArray, RangeSpan, RangeSpanAddress,
    ReadOnlyObjectSpan, ReadOnlyStringSpan, ObjectSpanAddress, StringSpanAddress,
    ReadOnlyObjectAddress, ReadOnlyStringAddress, InvariantCulture,
    Formattable, ChunkEnumerator, ChunkAddress, SerializationInfo, StreamingContext,
    StreamingAddress, FormatterConverter, AssemblyArray, AssemblyEnumerable, ComponentEvent,
    CompareInfo, CompareInfoAddress, ArgIterator, ArgIteratorAddress, ArgumentHandle, ArgumentHandleAddress,
    SegmentEnumerator, SegmentEnumeratorAddress, BoxedInterval,
    CancelSource, TaskArray, TaskValue, TaskAwaiter, TaskAwaiterAddress, ValueTaskInt, ValueTaskAddress,
    IntList, IntListEnumerator, IntListEnumeratorAddress, StringList, Uri,
    IntStack, IntQueue, IntSortedSet, IntHashSet, IntCollection, IntSortedList,
    SafeSerializationEvent, LiteralOwner, Decimal, DecimalAddress, NullableBool, NullableBoolAddress, TimeSpan, TimeSpanAddress,
    StrongBox, SpanEnumerator, ReadOnlySpanEnumerator, SpanEnumeratorAddress,
    ReadOnlySpanEnumeratorAddress, MemoryHandle, MemoryHandleAddress, PinPointer,
    GCHandle, GCHandleAddress, SearchChars, SearchStrings, VoidType, BooleanArray, BooleanList,
    TraceListeners, DateTime, DateTimeAddress, IntEnumerable,
    TaskSpan, TaskSpanAddress, TaskInline, TaskInlineAddress, TaskElementAddress,
    TaskSource, AsyncBuilder, AsyncBuilderAddress, ConfiguredTask, ConfiguredTaskAddress,
    ConfiguredAwaiter, ConfiguredAwaiterAddress, AsyncMachine, AsyncMachineAddress,
    OSPlatform, OSPlatformAddress, UriBuilder, U64, BoxedDecimal, ByteAddress,
    XmlSettings,
    ProcessStartInfo,
    IoRecord,
    BoxedOSPlatform, UriAddress,
    ByteMemory, ReadOnlyByteMemory, ByteMemoryAddress, ReadOnlyByteMemoryAddress,
    ByteSegment, ByteSegmentAddress, Encoding, UnicodeRange, EncoderFallback, DecoderFallback,
    DateOnly, TimeOnly, DateOnlyAddress, TimeOnlyAddress, IntOrdered,
    DateTimeOffset, DateTimeOffsetAddress,
    IPAddress, IPAddressAddress, EndPoint, IPEndPoint, DnsEndPoint, IPEndPointAddress,
    ColorValue, ColorAddress,
    GeometryValue, GeometryAddress,
    GuidValue, GuidAddress,
    NFloatBits,
    IsaValue, IsaAddress,
    EmitCode, EmitAddress,
    HttpMethod,
    DesignCommand,
    RvaBytes = 255, // opaque token for readonly static data; append new kinds below this one
    TaskService,
    CalendarReference,
    SqlScalar,
    RuntimeModule, ModuleHandle, ModuleHandleAddress, MethodHandle, MethodHandleAddress,
    SocketAddress, UnixEndpoint, IPNetwork, IPNetworkAddress,
    PhysicalAddress, PhysicalAddressRef,
    IntImmutableList, IntImmutableBuilder,
    ComplexValue, ComplexAddress,
    ClaimsReference,
    AmbientReference, AmbientValue, AmbientAddress,
    BufferOwner,
    BufferCursor, BufferCursorAddress,
    QueryNumbers, NullableNumeric, NullableNumericAddress,
    AsyncCursor,
    PersistentQueue, PersistentStack, PersistentHash, PersistentSorted,
    PersistentHashBuilder, PersistentSortedBuilder, PersistentQueueInterface,
    PersistentStackInterface, PersistentSetInterface,
    DesignService,
    PackedBits, BitVector, BitVectorAddress, BitSection, BitSectionAddress, BoxQueue, BoxStack, BoxSource,
    InteropWrapper,
    IntImmutableArray, IntImmutableArrayAddress, IntArrayBuilder, IntArrayIterator, IntArrayIteratorAddress,
    SqlAddress,
    SqlByteBuffer, SqlCharBuffer,
    Validation, ValidationRules,
    MemoryReport, MemoryReportAddress, GenerationRecord, GenerationRecordAddress,
    GenerationView, GenerationViewAddress, GenerationItem, PauseView, PauseViewAddress, PauseItem,
    RegexReference,
    RegexMatchCursor, RegexSplitCursor, RegexValueMatch,
    InteropValue, InteropAddress, InteropPartAddress,
    InteropIntegerAddress,
    DependentRoot, DependentRootAddress, WeakTarget, WeakTable,
    TraceValue, TraceAddress,
    RuleData, IdentityArray,
    LegacyZone, LegacyDaylight,
    SymbolBuilder, SymbolValue, SymbolAddress,
    SymbolMetadata,
    MetadataValue, MetadataAddress, MetadataComparer,
    SingleArray, SingleSpan, ReadOnlySingleSpan, SingleSpanAddress, SingleAddress,
    TypeConverter, ConverterValues, MaskedText,
    BigValue, BigAddress,
    TotalOrder,
    JsonDoc, JsonDocOptions, JsonDocOptionsAddress, JsonElement, JsonElementAddress,
    JsonProperty, JsonPropertyAddress, JsonArrayIter, JsonArrayIterAddress, JsonObjectIter, JsonObjectIterAddress,
    JsonNode, JsonNodeSettings, JsonNodeSettingsAddress, NullableJsonSettings, NullableJsonSettingsAddress,
    JsonReader, JsonReaderAddress, JsonReadSettings, JsonReadSettingsAddress, JsonState, JsonStateAddress,
    JsonNaming,
    JsonWriter, JsonOptions, JsonOptionsAddress, JsonText, JsonTextAddress,
    CertificateData, CertificateArray,
    DataContainer,
    DbCommon,
    ReflectedProperty, ReflectedEvent, ReflectedCtor, MemberArray,
    StandardFormat, StandardFormatAddress,
    TextEncoder, TextDecoder, EncoderBuffer, DecoderBuffer,
    WebEncoder, UnicodeRangeArray,
    StringInfo, TextElementEnumerator, IdnMapping,
    IntMap, MapCursor, MapCursorAddress, IntPair, IntPairAddress, IntPairArray,
    ReadOnlyBuilder,
    DateFormatInfo,
    DateZoneInfo,
    ZoneTransition, ZoneTransitionAddress, ZoneRule, ZoneRuleArray,
    TimeSpanArray,
    DateZoneInfoAddress,
    LegacyList, LegacyView, LegacyCollection,
    LegacyMap, LegacyMapCursor, LegacyEntry, LegacyEntryAddress,
    BasicError,
    VbCollection, VbCursor,
    SyncPrimitive,
    SyncArray, SpinValue, SpinAddress,
    LockCookie, LockCookieAddress,
    LockScope, LockScopeAddress, WaitOptions, WaitOptionsAddress,
    HttpRecordRef,
    // Internal linked IL only. References never cross the application boundary.
    LinkedU64Address, LinkedU32Span, LinkedU32SpanAddress, LinkedU32Reference,
    // Stack-only interior address. The token identifies the exact FieldDef.
    StructReferenceAddress,
    // Same element width as CharArray with distinct closed array identities.
    I16Array, U16Array,
    ULongArray,
    // A non-escaping, readonly array borrow within one linked frame.
    LinkedI32Array,
    DecimalArray,
    I8Array, U32Array,
    // Stack-only address. A plan field token proves the pointee type.
    StaticReferenceAddress,
    // Type.token carries the exact CLI element, even for equal-width cells.
    NumericSpan, ReadOnlyNumericSpan, DoubleArray, NarrowElementAddress,
    ValueSpan, ReadOnlyValueSpan, SpanElementAddress,
    // Invocation-owned Nullable<Int32>[] or Nullable<Int64>[], token is the payload tag.
    NullableIntegerArray,
    // ParameterInfo carries an invocation-local metadata handle.
    ReflectedParameter,
    // Internal, non-escaping projections of an immutable JSON continuation.
    LinkedJsonPart, LinkedJsonStackAddress,
    // Object identities only. Native integers use the platform width on the stack.
    BoxIntPtr, BoxUIntPtr,
    // A frame-local borrow. Type.token is the exact boxed Kind.
    BoxAddress,
    LinkedJsonFieldAddress,
    // The token names the exact local payload layout, including a closed owner.
    NullableStruct, NullableStructAddress,
    // Concrete invocation-local List<T> handles, distinct from List<Int32> views.
    SingleList, DoubleList, U32List, I64List, U64List, TextList,
    // Closed KeyValuePair<TKey, TValue> values and their managed slot addresses.
    ClosedPair, ClosedPairAddress,
    // Writable reference span views and their borrowed element addresses.
    ObjectSpan, StringSpan, ObjectElementAddress, StringElementAddress,
    Stopwatch,
    StringSegment, StringSegmentAddress,
    // Concrete invocation-local Queue<String> and Queue<Object> handles.
    StringQueue, ObjectQueue,
    RandomValue,
    // GC-backed System.Collections.Generic.LinkedList<T> (token: 8=Int32, 14=String).
    LinkedList, LinkedListNode, LinkedListEnumerator, LinkedListEnumeratorAddress,
    // Framework InlineArray2..16<T> buffers and user-defined inline-array values.
    InlineBuffer, InlineBufferAddress,
    // Linked CoreLib System.Lazy<T> / System.Lazy<int, int> reference.
    LazyRef,
    // Verified System.Collections.Generic.PriorityQueue<TElement, TPriority> handles.
    LinkedPriorityQueue,
    // System.HashCode mutable value struct and its managed slot address.
    HashCode, HashCodeAddress,
    // Invocation-local SortedList<Int32, String> and SortedList<String, Int32>.
    IntStringSortedList, StringIntSortedList,
    // Memory<object>, ReadOnlyMemory<object> and their addresses.
    ObjectMemory, ReadOnlyObjectMemory, ObjectMemoryAddress, ReadOnlyObjectMemoryAddress,
    // Linked SortedSet<T> GC-managed handles and iterators.
    SortedSet, SortedSetEnumerator, SortedSetEnumeratorAddress, SortedSetReverse, SortedSetStringEnum,
};

// Non-FieldDef discriminator for invocation-owned Decimal[] element borrows.
inline constexpr uint32_t decimal_element_borrow = UINT32_MAX;
inline constexpr uint32_t wide_element_borrow = UINT32_MAX - 1;

// Projected identities use the low 16 bits. A metadata token always has
// a nonzero table byte here. Box tags occupy their own storage namespace.
inline constexpr bool projected_kind_id(uint32_t id) { return id <= UINT16_MAX; }
inline constexpr uint32_t boxed_kind_tag(Kind kind) {
    return 0xff000000u | static_cast<uint32_t>(kind);
}
inline constexpr bool is_boxed_kind_tag(uint32_t tag) { return (tag & 0xffff0000u) == 0xff000000u; }
inline constexpr Kind boxed_kind(uint32_t tag) {
    return is_boxed_kind_tag(tag) ? static_cast<Kind>(tag & UINT16_MAX) : Kind::Void;
}
constexpr bool codec_stream_kind(Kind kind) {
    return kind == Kind::TextEncoder || kind == Kind::TextDecoder ||
           kind == Kind::EncoderBuffer || kind == Kind::DecoderBuffer;
}
constexpr bool endpoint_kind(Kind kind) {
    if (kind == Kind::UnixEndpoint) return true;
    return kind == Kind::EndPoint || kind == Kind::IPEndPoint || kind == Kind::DnsEndPoint;
}
constexpr bool boxable(Kind kind) {
    return kind == Kind::I32 || kind == Kind::Character || kind == Kind::Boolean ||
           kind == Kind::I8 || kind == Kind::U8 || kind == Kind::I16 ||
           kind == Kind::U16 || kind == Kind::U32;
}
constexpr bool native_box(Kind kind) {
    return kind == Kind::BoxIntPtr || kind == Kind::BoxUIntPtr;
}
constexpr Kind wide_box_stack(Kind kind) {
    if (native_box(kind)) return sizeof(void*) == 4 ? Kind::I32 : Kind::I64;
    return kind == Kind::U64 ? Kind::I64 : kind;
}
struct Type {
    Kind kind = Kind::Void;
    uint32_t token = 0;
    bool operator==(Type rhs) const { return kind == rhs.kind && token == rhs.token; }
    bool operator!=(Type rhs) const { return !(*this == rhs); }
};
inline constexpr Kind numeric_span_array(uint32_t element) {
    return element == 2 ? Kind::BooleanArray : element == 4 ? Kind::I8Array :
           element == 6 ? Kind::I16Array : element == 7 ? Kind::U16Array :
           element == 10 ? Kind::LongArray : element == 11 ? Kind::ULongArray :
           element == 13 ? Kind::DoubleArray : Kind::Void;
}
inline constexpr uint32_t numeric_span_width(uint32_t element) {
    return element == 2 || element == 4 ? 1u : element == 6 || element == 7 ? 2u :
           numeric_span_array(element) != Kind::Void ? 8u : 0u;
}
inline constexpr bool narrow_access(uint32_t element, uint32_t op) {
    switch (element) {
    case 2: return op == 0x47 || op == 0x52;
    case 4: return op == 0x46 || op == 0x52;
    case 6: return op == 0x48 || op == 0x53;
    case 7: return op == 0x49 || op == 0x53;
    default: return false;
    }
}
// I1, U1, I2 and U2 retain their distinct ECMA element tags on a
// managed scalar address. U1 array spans use a different storage model.
inline constexpr bool narrow_integer_element(uint32_t element) {
    return element >= 4 && element <= 7;
}
inline constexpr bool narrow_integer_reference(Type type) {
    return type.kind == Kind::ByRef && narrow_integer_element(type.token);
}
inline constexpr bool narrow_integer_access(uint32_t element, uint32_t op) {
    return element == 5 ? op == 0x47 || op == 0x52 : narrow_integer_element(element) && narrow_access(element, op);
}
inline constexpr bool numeric_span_kind(Kind kind) {
    return kind == Kind::NumericSpan || kind == Kind::ReadOnlyNumericSpan;
}
// Closed runtime value types with invocation-owned array pools. Range has
// an existing writable identity shared with the split operations.
inline constexpr bool value_span_kind(Kind kind) {
    return kind == Kind::ValueSpan || kind == Kind::ReadOnlyValueSpan;
}
inline constexpr Type value_span_type(Kind element, bool readonly) {
    if (element == Kind::RangeValue && !readonly) return {Kind::RangeSpan};
    if (element == Kind::TimeSpan && readonly) return {Kind::PauseView};
    if (element != Kind::Decimal && element != Kind::RangeValue && element != Kind::TimeSpan) return {};
    return {readonly ? Kind::ReadOnlyValueSpan : Kind::ValueSpan, static_cast<uint32_t>(element)};
}
inline constexpr Kind value_span_array(Type view) {
    if (view.kind == Kind::PauseView) return Kind::TimeSpanArray;
    if (view.kind == Kind::RangeSpan) return Kind::RangeArray;
    if (!value_span_kind(view.kind)) return Kind::Void;
    if (view.token == static_cast<uint32_t>(Kind::Decimal)) return Kind::DecimalArray;
    if (view.token == static_cast<uint32_t>(Kind::TimeSpan) && view.kind == Kind::ValueSpan)
        return Kind::TimeSpanArray;
    if (view.token == static_cast<uint32_t>(Kind::RangeValue) && view.kind == Kind::ReadOnlyValueSpan)
        return Kind::RangeArray;
    return Kind::Void;
}
inline constexpr Type span_element_address(Kind element) {
    return {Kind::SpanElementAddress, static_cast<uint32_t>(element)};
}
inline constexpr bool report_view(Kind kind) {
    return kind == Kind::GenerationView || kind == Kind::PauseView;
}
struct Signature {
    Type result;
    std::vector<Type> parameters; // excludes this
    bool instance = false;
};
struct Field {
    Type type;
    uint32_t owner = 0;
    bool is_static = false;
    bool read_only = false;
    uint8_t storage_element = 0; // Exact tag when fixed and native integer fields share a width.
    uint32_t owner_instance = 0;
    uint32_t definition = 0;
};
enum class HandleBase : uint8_t { None, Safe, SafeMinus, SafeZero, Critical, CriticalMinus, CriticalZero };
struct HandleCallbacks {
    uint32_t invalid = 0;
    uint32_t release = 0;
};
struct Class {
    uint32_t base = 0;
    uint32_t initializer = 0;
    bool delegate = false;
    bool abstract = false;
    bool sealed = false;
    bool instance_supported = false;
    bool is_interface = false;
    bool generic = false;
    bool value_type = false;
    uint8_t observer_contracts = 0;
    std::vector<uint32_t> interfaces; // sorted transitive local interface closure
    uint32_t attributes = 0; // TypeDef.Flags retained for local reflection
    uint32_t enclosing = 0; // enclosing TypeDef from NestedClass
    bool extends_object = false;
    HandleBase handle_base = HandleBase::None;
};
struct Module {
    explicit Module(const Image& source);
    const Image& image;
    metadata::PeView pe;
    metadata::Tables tables;
    std::map<uint32_t, Class> classes; // TypeDef token
    std::map<uint32_t, uint32_t> owners; // MethodDef and FieldDef tokens
    Type type(uint32_t token) const;
    Signature standalone(uint32_t token) const;
    Signature signature(uint32_t method) const; // MethodDef, MemberRef, MethodSpec
    std::vector<Type> locals(const Method& method) const;
    Field field(uint32_t token) const;
    bool assignable(Type expected, Type actual) const;
};

enum class Builtin : uint16_t {
    None, ObjectCtor, Calendar, Integer, ArrayToSpan, ArrayToReadOnlySpan, SpanItem,
    SpanLength, CreateSpan, DelegateCtor, DelegateInvoke, Combine, Remove,
    StringLength, StringChar, StringEqual, StringNotEqual, StringConcat,
    StringSubstring, StringIsNullOrEmpty, StringEquals, StringIndexOf,
    SpanSlice, SpanIsEmpty, SpanArrayCtor, DelegateEqual, DelegateNotEqual,
    ExceptionCtor, StringInstanceEquals, StringStartsWith, StringEndsWith,
    // Keep the retired Contains(String) trace slot 0x1f unassigned.
    StringContainsChar = 0x20, StringReplace, StringReplaceChar, StringToString,
    ArrayCopy, ArrayClear, ArrayReverse, DelegateTarget, DelegateHasSingleTarget, DelegateEquals,
    StringCompareOrdinal, StringCompare, StringIndexOfString, StringLastIndexOf, RemoveAll, LinqArray,
    StringRemove, StringInsert, StringPadLeft, StringPadRight, StringTrim, StringTrimStart, StringTrimEnd,
    DelegateGetInvocationList, DelegateCombineArray, DelegateClone, SpanPointerCtor, SpanToReadOnlySpan,
    StringLastIndexOfString, StringContainsOrdinal, StringContainsCharOrdinal, StringEqualsOrdinal,
    StringStartsWithChar, StringEndsWithChar, StringIsNullOrWhiteSpace,
    ArrayFill, ArrayIndexOf, ArrayLastIndexOf, ArrayEmpty,
    ExceptionInner, ExceptionMessage, ExceptionBase, ExceptionHResult,
    ObjectReferenceEquals, ObjectStaticEquals, ObjectEquals, ObjectMemberwiseClone,
    TypedReferenceGetTargetType, TypedReferenceTargetTypeToken, TypedReferenceSet, TypeGetTypeFromHandle,
    DelegateArraySpan, DelegateCombineSpan, TypedReferenceToObject, ArrayExtension, NativeInteger, DelegateHashCode,
    AttributeCtor, AttributeGet, TupleCtor, TupleCreate, TupleItem, Char, SpanOperation,
    StringClone, StringCopy, StringGetTypeCode, StringIntern, StringIsInterned,
    StringIndexOfCharOrdinal, StringReplaceOrdinal, StringReplaceLineEndings, StringConcatObjects,
    StringToStringProvider, StringRepeatCtor, StringFormatObjects, StringFormatProviderObjects,
    StringToUpperInvariant, StringToLowerInvariant,
    TupleDeconstruct, NativeIntegerCtor, NativeTryParse, ObjectGetType,
    TypedReferenceEquals, TypedReferenceHashCode, ThrowHelper,
    TypeGetField, MakeTypedReference, ObjectFinalize, GCCollect, GCWaitForPendingFinalizers,
    GCMaxGeneration, GCGetGeneration, GCCollectionCount,
    GCSuppressFinalize, GCReRegisterForFinalize, GCKeepAlive, Builder, Rune, Segment,
    AppDomain, ValueTuple, ValueTupleField, Binary, NativeBigMul, ExceptionExtra,
    MemoryView, ArrayCallback, DynamicInvoke, Dynamic, DynamicCtor, DynamicField, DelegateAsync,
    DelegateEnumerate, DelegateEnumerator,
    Nullable, CharSpan, CharInstance, NativeDivRem, NativePairField, NativeZero, Interpolated,
    StringExtra, StringExtraCtor, StringEmpty, AssemblyContextCtor, AssemblyContext,
    EnumOperation, ExceptionEventCtor,
    StringToCharSpan, NativeTryFormat,
    BitConverter, BitConverterEndian, StringComparer, Buffer, ArrayView, TupleObject, TextEnumerator,
    Composite, SpanSplit, ReferenceSpan, StringJoin, AttributeSet, AttributeField,
    ComponentEventCtor, ComponentEvent, LateBinding, VarArgs,
    DelegateFamily, DelegateBaseCtor, TimeField, ConvertValue, IntList, RuntimeHelper,
    TaskValue, TaskValueCtor, StringList, CustomConstantCtor, CustomConstantValue,
    UriCtor, Uri, AppDomainCtor,
    ValueBaseConstructor, FieldRawConstant, LiteralLoad, MemoryManager, Observer, Decimal, DecimalField, DelegateSerialize, TimeValue,
    StrongBox, StrongBoxCtor, StrongField, StringCreateSpan, MissingField,
    BooleanList, AttributeStatic, AttributeEquals, AttributeHash, EventArgsCtor,
    DelegateMethod, DelegateCreate,
    TraceListenerCtor, TraceDispatch, DateValue, DateField, TaskSpan,
    AsyncOperation, AsyncSourceCtor, AsyncField, UriBuilderCtor,
    XmlSettings,
    ProcessStart,
    IoRecord,
    FieldDetails, TextCodec, MathScalar,
    TypeProperty,
    IPAddressCtor, UriField,
    ColorValue, ColorField,
    Geometry, GeometryField,
    GuidValue, GuidField,
    DataStringField,
    PathValue,
    Atomic,
    IsaUnsupported,
    CommandField, Command,
    EmitField, EmitQuery,
    RvaSpanCtor,
    VectorOp,
    CalendarInstance,
    SqlScalar,
    Complex, ComplexField,
    Claims,
    Ambient,
    BufferOwner,
    ByteSequence,
    DesignService,
    BitCollections,
    InteropWrapper,
    IntImmutableArray,
    SqlField,
    SqlBuffer,
    Validation, ValidationSuccess,
    MemoryStatistics,
    RegexMember,
    InteropField,
    InteropMethod,
    RootOperation,
    TraceValue,
    RuleData, SidLength,
    SymbolData,
    MetadataQuery, MetadataField,
    SingleBuffer,
    TypeConverter, MaskedText,
    HandleLifetime, HandleField,
    GenericNumber,
    WideMember,
    BigInteger,
    TotalOrder,
    JsonDocument,
    JsonNode,
    JsonReader,
    JsonSerializer,
    JsonWriter,
    CertificateData,
    DataContainer,
    DbCommon,
    ImageQuery,
    Utf8Text,
    WebCodec,
    GlobalText,
    IntMap,
    LegacyList,
    LegacyMap,
    DbNullField, DbNullValue,
    BasicError, BasicSpecial,
    VbCollection,
    SyncPrimitive,
    LinkedTypeTest,
    LinkedManifest,
    LinkedTypeQuery,
    LinkedArrayEmpty,
    LinkedVectorIO,
    LinkedRecord,
    LinkedSpanTransfer,
    LinkedValueAwaiter,
    LinkedTimeDefault,
    LinkedExitCode,
    LinkedNullable,
    LinkedPath,
    ModuleStatic, // direct managed call during module initialization
    LinkedCurrentManagedThreadId,
    LinkedThreadPool,
    LinkedJitInfo,
    LinkedMarshalCleanup,
    LinkedKeyValuePair,
    LinkedBinaryPrimitives,
    LinkedDecimalCalc,
    LinkedCrypto,
    LinkedEnvironment,
    LinkedJsonWriter,
    LinkedStopwatch,
    LinkedArraySegment,
    LinkedRandom,
    LinkedLinkedList,
    LinkedVersion,
    LinkedBinaryIO,
    InlineArray,
    LinkedLazy,
    LinkedPriorityQueue,
    LinkedOs,
    LinkedHashCode,
    LinkedShaHash,
    LinkedHmacHash,
    LinkedBigInteger,
    LinkedEnumParse,
    LinkedStringFormat,
    LinkedMemoryOps,
    LinkedSortedSet,
    TypeEmptyTypes,
    LinkedCtorInvoke,
    LinkedStreamText,
    LinkedRuntimeInfo,
    UserInlineArray,
    LinkedLock,
};
struct Call {
    Signature signature;
    Type owner; // receiver type for instance calls
    uint32_t method = 0; // normalized MethodDef or original MemberRef
    Builtin builtin = Builtin::None;
    uint32_t id = 0; // IntegerOp, etc.
    uint32_t specialization = 0; // plan-local closed method key, never a metadata token
};
bool allowed_instance(const Module& module, uint32_t owner);
Call bind_call(const Module& module, uint32_t token, uint32_t caller = 0, bool int_context = true);
struct Instruction {
    uint32_t il = 0;
    uint32_t op = 0; // ECMA-335 opcode, FE prefix in high byte
    uint32_t operand = 0; // original token, sign-extended ldc.i4.s or index
    uint32_t target = 0; // instruction index
    std::vector<uint32_t> targets; // switch
    uint64_t wide = 0;
    uint32_t constraint = 0;
    uint32_t implementation = 0;
    bool read_only = false;
    bool is_volatile = false;
    uint8_t alignment = 0;
    bool tail = false;
};
struct Handler {
    uint32_t begin, end, handler, handler_end; // instruction indices, exclusive ends
    uint32_t catch_type; // TypeRef for catch, zero for filter, finally or fault
    uint32_t filter = UINT32_MAX;
    bool fault = false;
};
class LinkedGraph;
class LinkedSequence;
struct FrameMap;
struct Function {
    const Method* method = nullptr;
    uint32_t owner = 0;
    Signature signature;
    std::vector<Type> locals;
    std::vector<Instruction> code;
    std::vector<Handler> handlers;
    uint32_t owner_instance = 0;
    std::vector<Type> method_arguments;
    const Image* origin = nullptr; // set only for a verified foreign frame
    std::shared_ptr<const FrameMap> frame_map = nullptr; // published after dataflow reaches a fixed point
    std::vector<Type> declaring_arguments{}; // !n scope for outgoing closed calls
    std::vector<uint8_t> storage{}; // optional closed storage tags, result then explicit parameters
};
struct ClosedOwner {
    std::vector<uint64_t> identity; // TypeDef and module-relative type arguments
    // Imported owners keep their defining MethodDef. The corresponding
    // verified specialization is prepared in that image before execution.
    uint32_t initializer = 0; // local owners keep a plan-local specialization
    bool before_field_init = false;
    // For imported field owners, identity is expressed in the defining
    // module. Both witnesses are valid only within the plan's registry.
    const Image* defining_image = nullptr;
    const ManagedCalls* generation = nullptr;
};
class ArrayStatics;
std::shared_ptr<ArrayStatics> create_array_statics();
struct ImageHeap;
struct InitializationFailure;
// One embedded runtime owns its managed process status. All caller images
// share it until context teardown, including across registration changes.
// The host process and its native exit mechanism are never affected.
struct ManagedProcessState {
    int32_t exit_code = 0;
};
struct StaticState {
    std::shared_ptr<ImageHeap> heap;
    std::map<uint32_t, int32_t> integers;
    std::map<uint32_t, uint64_t> wide_bits;
    enum class Phase { Running, Complete, Failed };
    std::map<uint32_t, Phase> initializers;
    // Shared by all entry plans for one image. Plan-local IDs never persist.
    std::map<std::vector<uint64_t>, uint32_t> closed_keys;
    std::map<uint32_t, std::shared_ptr<const InitializationFailure>> failures;
    size_t failure_nodes = 0;
    size_t failure_text = 0;
    // Shared only by images executing against the same runtime context.
    // Declaring image identity is checked again on every linked static read.
    std::shared_ptr<ArrayStatics> arrays;
    std::shared_ptr<ManagedProcessState> process;
};

// Invocation-local access to the registered images' persistent statics.
struct StaticImages {
    const ManagedCalls* generation = nullptr;
    std::map<const Image*, StaticState*> states;
};

struct EnumInfo {
    struct Member {
        uint32_t bits;
        std::u16string name;
    };
    std::vector<Member> members; // sorted by unsigned underlying value
    bool flags = false;
};

struct Plan {
    const Image* image = nullptr;
    // Borrowed immutable images from this invocation's owning registry.
    std::shared_ptr<ManagedCalls> dependencies;
    std::map<uint32_t, std::shared_ptr<const ManagedBody>> external;
    std::map<uint32_t, std::shared_ptr<const LinkedGraph>> linked_calls;
    std::map<uint32_t, std::shared_ptr<const LinkedSequence>> sequences;
    uint32_t entry = 0;
    bool reference_statics = false;
    std::map<uint32_t, ClosedOwner> closed_owners;
    std::map<uint32_t, Function> methods; // MethodDef token
    std::map<uint32_t, Call> calls; // original call token
    std::map<uint32_t, Field> fields;
    std::map<uint32_t, Class> classes;
    std::map<uint32_t, Type> types; // IL type tokens and catch types
    std::map<uint32_t, std::vector<int32_t>> data;
    std::map<uint32_t, std::vector<uint8_t>> byte_data;
    std::map<uint32_t, Signature> delegate_signatures;
    std::map<std::string, std::vector<uint32_t>> named_delegate_targets;
    std::map<uint32_t, EnumInfo> enums; // full local TypeDef token
    std::map<std::string, metadata::FileRange> resource_files;
    std::map<uint32_t, std::string> resource_types;
    std::map<uint32_t, std::u16string> literals;
    std::map<uint32_t, std::string> exceptions;
    std::map<uint32_t, uint32_t> exception_bases;
    std::map<uint32_t, uint32_t> async_targets; // state machine TypeDef to MoveNext MethodDef
    std::map<uint32_t, uint32_t> finalizers;
    std::map<uint32_t, HandleCallbacks> handles;
    std::map<std::pair<uint32_t, uint32_t>, std::string> field_names;
    std::map<uint32_t, std::pair<Kind, uint64_t>> field_constants;
    std::map<uint32_t, std::u16string> field_strings;
    std::map<uint32_t, uint32_t> field_attributes;
    std::map<uint32_t, uint32_t> field_enum_types;
    std::set<uint32_t> literal_types;
    std::map<uint32_t, uint32_t> validation_rules;
    // Full metadata name, enum flag, value-type flag, keyed by the TypeRef.
    std::map<uint32_t, std::tuple<std::string, bool, bool>> literal_type_names;
    std::map<uint32_t, Kind> enum_underlying; // checked literal enum TypeRef to primitive
    std::map<uint32_t, std::map<uint32_t, uint32_t>> overrides;
};
[[noreturn]] inline void fail(uint32_t method, uint32_t il, int32_t status, const char* reason) {
    throw ir::Error{status, method, il, reason};
}
void decode(const Module& module, Function& function);
void decode(const Image& image, const metadata::Tables& tables, Function& function);
const char* exception_reason(std::string_view name) noexcept;
bool exception_assignable(std::string_view expected, std::string_view actual) noexcept;
bool catches(const Plan&, uint32_t catch_type, const char* reason) noexcept;
void decode_handlers(const Module& module, Function& function);
void verify(const Module& module, const Plan& plan, const Function& function);
bool bind_scoped_scalar_span(const Module& module, uint32_t token, const Function& caller, Call& result);
Plan compile(const Image& image, const Method& entry);
Plan compile_with_targets(const Plan& base, const std::vector<uint32_t>& targets);
Plan compile_imported_initializer(const Plan& caller, const ClosedOwner& owner);
bool valid_module_static(const Module& module, const Plan& plan, const Call& call);
Plan compile_module_static(const Plan& caller, const Call& call);
Plan compile_private_module(const Image& image, const std::shared_ptr<ManagedCalls>& scope);
int32_t execute_with_images(const Plan& plan, const int32_t* args, uint32_t count, uint64_t budget,
                            uint32_t depth_limit, StaticState& persistent, const StaticImages& images);
// A registered initializer can discover a transitive image absent from
// the entry plan. Only consult its owning context after generation checks.
using StaticResolver = StaticState* (*)(const Image&);
int32_t execute_with_images(const Plan& plan, const int32_t* args, uint32_t count, uint64_t budget,
                            uint32_t depth_limit, StaticState& persistent, const StaticImages& images,
                            StaticResolver resolve);
int32_t execute(const Plan& plan, const int32_t* args, uint32_t count,
                uint64_t budget, uint32_t depth_limit, StaticState* persistent = nullptr); // throws ir::Error
}  // namespace novaclr::vm::typed

#endif
