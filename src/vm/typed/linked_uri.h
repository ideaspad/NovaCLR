#ifndef NOVACLR_VM_TYPED_LINKED_URI_H
#define NOVACLR_VM_TYPED_LINKED_URI_H

#include "metadata/member_ref.h"
#include "vm/typed/plan.h"

#include <cstdio>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

class StringPool;

namespace uri_sig_detail {
inline bool read_comp(const uint8_t* data, size_t len, size_t& pos, uint32_t& out) {
    if (pos >= len) return false;
    const uint8_t b0 = data[pos];
    if ((b0 & 0x80u) == 0) { out = b0; pos += 1; return true; }
    if ((b0 & 0xc0u) == 0x80u) {
        if (pos + 2 > len) return false;
        out = ((uint32_t{b0 & 0x3fu}) << 8) | data[pos + 1];
        pos += 2;
        return true;
    }
    if ((b0 & 0xe0u) == 0xc0u) {
        if (pos + 4 > len) return false;
        out = ((uint32_t{b0 & 0x1fu}) << 24) | (uint32_t{data[pos + 1]} << 16) |
              (uint32_t{data[pos + 2]} << 8) | data[pos + 3];
        pos += 4;
        return true;
    }
    return false;
}
inline uint32_t decode_type_def_or_ref(uint32_t coded) {
    const uint32_t tag = coded & 3u;
    const uint32_t rid = coded >> 2;
    if (!rid) return 0;
    if (tag == 0) return 0x02000000u | rid;
    if (tag == 1) return 0x01000000u | rid;
    if (tag == 2) return 0x1b000000u | rid;
    return 0;
}
}  // namespace uri_sig_detail

inline constexpr std::string_view uri_runtime_identity =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view uri_private_identity =
    "System.Private.Uri, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view uri_core_identity =
    "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0";

// Disjoint high bit separates System.Private.Uri.dll-backed Uri objects from
// standalone/2-pack legacy UriValues handles (1..65535).
inline constexpr uint32_t linked_uri_handle_bit = 0x40000000u;

enum class UriOverrideKind : uint8_t {
    ToString = 0,
    EqualsObject = 1,
    GetHashCode = 2
};

enum class UriCoreService : uint16_t {
    None = 0,
    ObjectCtor,
    ObjectGetType,
    ObjectToString,
    ObjectGetHashCode,
    ObjectEquals,
    ArgumentNullThrowIfNull,
    ArgumentExceptionCtor1,
    ArgumentExceptionCtor2,
    ArgumentOutOfRangeCtor1,
    ArgumentOutOfRangeCtor3,
    ArgumentOutOfRangeThrowIf,
    InvalidOperationCtor1,
    FormatExceptionCtor1,
    FormatExceptionCtor0,
    TypeGetTypeFromHandle,
    TypeOpEquality,
    TypeGetIsPrimitive,
    ArrayClear,
    ArrayEmpty,
    OperatingSystemIsWindows,
    AppContextTryGetSwitch,
    CultureInfoInvariant,
    StringComparerOrdinalIgnoreCase,
    StringComparerGetHashCode,
    RuntimeHelpersInitializeArray,
    ResourceManagerCtor,
    ResourceManagerGetString,
    InterlockedOrU64,
    InterlockedCompareExchange,
    MonitorEnter,
    MonitorExit,
    UnsafeAs,
    UnsafeAsRef,
    UnsafeAdd,
    UnsafeAreSame,
    MemoryMarshalGetReference,
    MemoryMarshalCreateSpan,
    MemoryMarshalCreateReadOnlySpan,
    SearchValuesCreate,
    SearchValuesContains,
    IdnMappingCtor,
    IdnMappingGetAscii1,
    IdnMappingGetAscii,
    IdnMappingGetUnicode1,
    IdnMappingGetUnicode3,
    HashtableCtor,
    HashtableGetCount,
    HashtableGetItem,
    HashtableSetItem,
    HashtableAdd,
    HashtableRemove,
    ArrayPoolShared,
    ArrayPoolRent,
    ArrayPoolReturn,
    SpanActionCtor,
    CharIsAscii,
    CharIsAsciiDigit,
    CharIsAsciiHexDigit,
    CharIsAsciiLetter,
    CharIsAsciiLetterOrDigit,
    CharIsBetween,
    CharIsHighSurrogate,
    CharIsLetter,
    CharToLowerInvariant,
    AsciiIsValid,
    BinaryReadInt32BigEndian,
    NumberCreateTruncating,
    GenericEqualityOpEq,
    GenericEqualityOpNeq,
    MathMaxU32,
    MathMinU32,
    MathMaxI32,
    StringCtorSpan,
    StringCtorCharArray3,
    StringGetChars,
    StringGetLength,
    StringGetPinnableReference,
    StringIsNullOrEmpty,
    StringEquals1,
    StringEquals2Inst,
    StringEquals3,
    StringCompare3,
    StringOpEquality,
    StringOpInequality,
    StringConcat2,
    StringConcat3,
    StringConcatArray,
    StringConcatSpans2,
    StringConcatSpans3,
    StringConcatSpans4,
    StringContainsChar,
    StringCopyTo,
    StringIndexOfChar,
    StringIndexOfCharFrom,
    StringStartsWith,
    StringStartsWithChar,
    StringEndsWithChar,
    StringSubstring1,
    StringSubstring2,
    StringToLowerInvariant,
    StringRemove2,
    StringInsert2,
    StringReplaceChar,
    StringReplaceStrComp,
    StringTrimChars,
    StringFormat2,
    StringFormat3,
    StringJoinSpan,
    StringCreate,
    StringNormalizationTryNormalize,
    MemExtAsSpan1,
    MemExtAsSpan2,
    MemExtAsSpan3,
    MemExtAsSpanArray2,
    MemExtAsSpanArray3,
    MemExtEquals,
    MemExtStartsWith,
    MemExtToLowerInvariant,
    MemExtContainsAnySearch,
    MemExtContainsAnyExcept,
    MemExtContainsAnyInRange,
    MemExtIndexOf,
    MemExtIndexOfAnySpan,
    MemExtIndexOfAnySearch,
    MemExtIndexOfAny2,
    MemExtIndexOfAnyExceptSearch,
    MemExtIndexOfAnyInRange,
    MemExtLastIndexOfAnySearch,
    MemExtReplace,
    MemExtSequenceEqual,
    MemExtOverlaps,
    SpanCtorPtrLen,
    SpanCopyTo,
    SpanTryCopyTo,
    SpanSlice1,
    SpanSlice2,
    SpanClear,
    SpanToArray,
    SpanGetIsEmpty,
    SpanGetEmpty,
    SpanGetItem,
    SpanGetLength,
    SpanOpImplicitFromArray,
    SpanOpImplicitToReadOnly,
    UInt16ToStringProvider,
    UInt16TryFormat,
    Int32TryFormat,
    ByteTryFormat,
    RuneCtor2,
    RuneDecodeFromUtf16,
    RuneDecodeFromUtf8,
    RuneEncodeToUtf8,
    RuneTryCreate1,
    RuneTryCreate2,
    RuneTryEncodeToUtf8,
    RuneGetReplacementChar,
    RuneGetValue,
    ValueTupleCtor2,
    GenericEqualityDefault,
    BitConverterIsLittleEndian,
    StringEmptyField
};

struct UriCell;

struct UriStruct {
    uint32_t type_token = 0;
    std::vector<UriCell> fields;
};

enum class UriCellTag : uint8_t {
    Null = 0,
    I32,
    I64,
    String,
    Obj,
    Struct,
    Span,
    ByRef,
    TypeHandle,
    FieldHandle,
    MethodPtr,
    Boxed
};

enum class UriSpanBacking : uint8_t {
    Empty = 0,
    String,
    CharArray,
    ByteArray,
    U16Array,
    ObjArray,
    StackBytes,
    RvaBytes,
    InlineStruct
};

enum class UriRefKind : uint8_t {
    Null = 0,
    FrameLocal,
    FrameArg,
    ObjField,
    StructField,
    StaticField,
    StringChar,
    CharArrayElem,
    ByteArrayElem,
    U16ArrayElem,
    ObjArrayElem,
    StackBytes,
    RvaBytes,
    OutUriSlot
};

struct UriSpan {
    UriSpanBacking backing = UriSpanBacking::Empty;
    uint32_t id = 0;          // string_id, obj_id, frame_idx, or rva_file_offset
    uint32_t sub_id = 0;      // slab_idx for StackBytes, rva_size for RvaBytes
    uint32_t offset = 0;      // element offset (or byte offset for StackBytes/RvaBytes)
    uint32_t length = 0;      // element count
    uint8_t elem_size = 2;    // 1=byte, 2=char/ushort, 4/8=obj/struct
    bool read_only = false;
    std::shared_ptr<UriStruct> inline_owner;
};

struct UriRef {
    UriRefKind kind = UriRefKind::Null;
    uint32_t id = 0;          // frame_idx, obj_id, string_id, field_token, or rva_file_offset
    uint32_t sub_id = 0;      // slab_idx for StackBytes, rva_size for RvaBytes
    int64_t index = 0;        // slot index, element index, or byte offset
    uint8_t elem_size = 2;    // byte stride for pointer arithmetic
    std::shared_ptr<UriStruct> struct_owner;
};

struct UriCell {
    UriCellTag tag = UriCellTag::Null;
    uint64_t bits = 0;
    uint32_t aux = 0;
    std::shared_ptr<UriStruct> struct_val;
    UriSpan span;
    UriRef ref;

    static UriCell null_ref() { return UriCell{}; }
    static UriCell i32(uint32_t v) {
        UriCell c;
        c.tag = UriCellTag::I32;
        c.bits = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v)));
        return c;
    }
    static UriCell i64(uint64_t v) {
        UriCell c;
        c.tag = UriCellTag::I64;
        c.bits = v;
        return c;
    }
    static UriCell str(uint32_t id) {
        if (!id) return null_ref();
        UriCell c;
        c.tag = UriCellTag::String;
        c.bits = id;
        return c;
    }
    static UriCell obj(uint32_t id) {
        if (!id) return null_ref();
        UriCell c;
        c.tag = UriCellTag::Obj;
        c.bits = id;
        return c;
    }
    uint32_t u32() const noexcept { return static_cast<uint32_t>(bits); }
    int32_t s32() const noexcept { return static_cast<int32_t>(static_cast<uint32_t>(bits)); }
    bool is_null() const noexcept { return tag == UriCellTag::Null || (tag == UriCellTag::String && !bits) || (tag == UriCellTag::Obj && !bits); }
};

enum class UriObjKind : uint8_t {
    Class = 0,
    CharArray,
    ByteArray,
    U16Array,
    ObjArray,
    SearchValues,
    Hashtable,
    ResourceManager,
    IdnMapping,
    Delegate,
    Exception,
    ArrayPool
};

struct UriObj {
    UriObjKind kind = UriObjKind::Class;
    uint32_t type_def = 0;
    std::vector<UriCell> fields;
    std::vector<char16_t> chars;
    std::vector<uint8_t> bytes;
    std::vector<uint16_t> u16s;
    std::map<std::u16string, UriCell> table; // Hashtable keyed by lowercase scheme string
    uint32_t delegate_target = 0;            // MethodDef token in System.Private.Uri.dll
    UriCell delegate_receiver;
    std::string exception_type;
    uint32_t exception_message = 0;
    uint32_t exception_param = 0;
    uint32_t resource_type_def = 0;
};

struct LinkedUriState {
    const Image* uri_image = nullptr;
    std::deque<UriObj> objects; // 1-based IDs; deque preserves element addresses
    std::map<uint32_t, UriCell> statics;
    std::set<uint32_t> initialized_types;

    static bool owns(uint32_t handle) noexcept {
        return (handle & linked_uri_handle_bit) != 0;
    }
    static uint32_t encode(uint32_t id) noexcept {
        return id ? (id | linked_uri_handle_bit) : 0u;
    }
    static uint32_t decode(uint32_t handle) noexcept {
        return handle & ~linked_uri_handle_bit;
    }
    void bind_image(const Image* img) {
        if (uri_image != img) {
            uri_image = img;
            objects.clear();
            statics.clear();
            initialized_types.clear();
        }
    }
};

class LinkedUri;

struct LinkedUriSite {
    const LinkedUri* graph = nullptr;
    uint32_t method_token = 0;
    bool is_ctor = false;
    bool has_out_uri = false;
    bool returns_uri = false;
    bool returns_string = false;
    bool returns_void = false;
    bool has_this = false;
    size_t charged_bytes = 0;
};

class LinkedUri final {
public:
    struct ExternalTarget {
        enum class Kind : uint8_t {
            Invalid = 0,
            CoreService,
            CoreThrowIfNull,
            CoreStringCreate,
            CoreStaticField,
            LocalMethodSpec,
            LocalFieldSpec
        };
        Kind kind = Kind::Invalid;
        UriCoreService service = UriCoreService::None;
        uint32_t target_token = 0;
        uint32_t helper_token = 0;
        uint32_t helper_il = 0;
        uint32_t helper_ctor_token = 0;
        uint32_t helper_throw_il = 0;
        uint32_t local_type_def = 0;
        uint8_t span_elem_size = 2;
        bool span_read_only = false;
        uint16_t param_count = 0;
        bool has_this = false;
        bool returns_void = false;
        std::string owner_type;
        std::string member_name;
    };

    struct TypeInfo {
        uint32_t token = 0;
        uint32_t base_type_def = 0;
        uint32_t cctor_token = 0;
        bool is_value_type = false;
        bool is_enum = false;
        uint8_t enum_elem_tag = 0;
        uint32_t inline_array_len = 0;
        uint32_t instance_field_count = 0;
        std::vector<uint32_t> instance_field_struct_types;
        std::map<uint32_t, uint32_t> field_slot;
        std::string full_name;
    };

    struct FieldInfo {
        uint32_t token = 0;
        uint32_t owner_type_def = 0;
        uint32_t slot = 0;
        bool is_static = false;
        bool is_rva = false;
        uint32_t rva_file_offset = 0;
        uint32_t rva_size = 0;
        uint32_t struct_type = 0;
        bool is_i64 = false;
    };

    struct VerifiedMethod {
        const Method* method = nullptr;
        uint32_t owner_type_def = 0;
        bool has_this = false;
        bool returns_void = false;
        bool returns_i64 = false;
        uint16_t param_count = 0;
        uint16_t local_count = 0;
        std::vector<uint32_t> local_struct_types;
        std::vector<Instruction> code;
        std::vector<Handler> handlers;
    };

    struct Fault {
        std::string type;
        uint32_t message = 0;
        uint32_t parameter = 0;
        const Image* image = nullptr;
        uint32_t token = 0;
        uint32_t il = 0;
    };

    struct AuditEvent {
        const Image* source_image = nullptr;
        uint32_t caller_token = 0;
        uint32_t caller_il = 0;
        uint32_t operand = 0;
        const Image* target_image = nullptr;
        uint32_t callee_token = 0;
        const char* callee_type = nullptr;
        const char* callee_name = nullptr;
        const char* event = nullptr;
    };

    using TraceFn = std::function<void(const AuditEvent&)>;
    using ResourceFn = std::function<uint32_t(const Module&, uint32_t, const std::u16string&)>;

    LinkedUri(const Module& uri_module, const Module& core_module);

    const Module& uri_module() const noexcept { return uri_module_; }
    const Module& core_module() const noexcept { return core_module_; }
    const Image& uri_image() const noexcept { return uri_module_.image; }
    const Image& core_image() const noexcept { return core_module_.image; }
    uint32_t uri_type_def() const noexcept { return uri_type_def_; }
    uint32_t uri_format_exception_def() const noexcept { return uri_format_exception_def_; }
    size_t total_verified_bytes() const noexcept { return verified_bytes_; }

    const Method& method_at(uint32_t token) const;
    size_t verify_reachable(uint32_t entry_method_token);
    uint32_t find_uri_override(UriOverrideKind kind) const;

    static bool is_supported_uri_member(const metadata::MemberIdentity& ref);
    static bool direct_uri_member_call(const Module& module, uint32_t token, Call& result);

    struct Result {
        UriCell value;
        uint32_t out_uri_handle = 0;
    };

    Result execute(uint32_t entry_token, bool is_ctor, const std::vector<UriCell>& args,
                   LinkedUriState& state, StringPool& strings, uint64_t& budget, uint32_t depth_limit,
                   const TraceFn& trace, const ResourceFn& resource) const;

private:
    const Module& uri_module_;
    const Module& core_module_;
    uint32_t uri_type_def_ = 0;
    uint32_t uri_format_exception_def_ = 0;
    uint32_t string_type_ref_ = 0;
    uint32_t arg_exception_ref_ = 0;
    uint32_t missing_manifest_ref_ = 0;
    size_t verified_bytes_ = 0;

    std::map<uint32_t, TypeInfo> types_;
    std::map<uint32_t, FieldInfo> fields_;
    std::map<uint32_t, VerifiedMethod> methods_;
    std::map<uint32_t, ExternalTarget> externals_;
    std::map<uint32_t, std::u16string> user_strings_;
    std::map<uint32_t, uint32_t> method_owner_;

    void index_metadata();
    void verify_method(uint32_t token, std::vector<uint32_t>& worklist);
    ExternalTarget resolve_external(uint32_t token);
    uint32_t resolve_core_method(std::string_view type_name, std::string_view method_name,
                                 const std::vector<uint8_t>& uri_sig, uint32_t generic_arity,
                                 bool is_ctor_or_instance) const;
    std::u16string read_user_string(uint32_t token) const;
    std::string resolve_type_name(uint32_t token) const;
    uint32_t type_from_sig(const uint8_t* data, size_t len, size_t& pos) const;
};

}  // namespace novaclr::vm::typed

#endif
