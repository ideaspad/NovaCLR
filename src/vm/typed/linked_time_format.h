#ifndef NOVACLR_VM_TYPED_LINKED_TIME_FORMAT_H
#define NOVACLR_VM_TYPED_LINKED_TIME_FORMAT_H

#include "vm/typed/plan.h"

#include <cstdint>
#include <string>
#include <vector>

namespace novaclr::vm {
class ManagedCalls;
}

namespace novaclr::vm::typed {

// Verified CoreLib IL graph for System.TimeOnly formatting (ToString,
// ToShortTimeString, ToLongTimeString, TryFormat<char>, TryFormat<byte>).
// All methods, fields, RVA tables, and SR messages are bound by metadata
// identity against the explicitly loaded System.Private.CoreLib image.
class LinkedTimeFormat final {
public:
    enum class EntryKind : uint8_t {
        ToLongTimeString,
        ToShortTimeString,
        ToString0,
        ToStringFormat,
        ToStringProvider,
        ToStringFormatProvider,
        TryFormatChars,
        TryFormatBytes,
    };

    enum class LocalKind : uint8_t {
        Scalar,
        ValueListBuilder,
        Span,
        ReadOnlySpan,
        TimeOnly,
        DateTime,
        TimeSpan,
        Tuple2,
    };

    enum class FieldId : uint8_t {
        None,
        TimeOnly_Ticks,
        DateTime_DateData,
        TimeSpan_Ticks,
        Vlb_Span,
        Vlb_Array,
        Vlb_Pos,
        Tuple_Item1,
        Tuple_Item2,
        String_Empty,
        Dtf_InvariantInfo,
        Dtf_AbbrevMonths,
        Dtf_AbbrevDays,
        Dtf_FixedNumberFormats,
        TimeOnly_C9,
        TimeOnly_C90_0,
        TimeOnly_C90_1,
        Dtfi_AmUtf8,
        Dtfi_PmUtf8,
        Dtfi_SepUtf8,
        Rva_TwoDigitsBytes,
    };

    enum class TypeKind : uint8_t {
        None,
        Char,
        Byte,
        TChar,
        TimeOnly,
        DateTime,
        TimeSpan,
        String,
        SpanTChar,
        ReadOnlySpanChar,
        ReadOnlySpanTChar,
        ValueListBuilderTChar,
        DateTimeFormatInfo,
        CultureInfo,
        RvaPow10,
    };

    enum class ServiceOp : uint8_t {
        None,
        String_GetLength,
        String_GetChars,
        String_GetRawStringData,
        String_FastAllocateString,
        String_Concat2,
        String_Concat3,
        Span_CtorPtr,
        Span_CtorRef,
        Span_GetLength,
        Span_GetItem,
        Span_Slice1,
        Span_Slice2,
        Span_CopyTo,
        Span_TryCopyTo,
        Span_OpImplicitArray,
        Span_OpImplicitReadOnly,
        Span_ToString,
        RoSpan_CtorPtr,
        RoSpan_CtorRef,
        RoSpan_GetLength,
        RoSpan_GetIsEmpty,
        RoSpan_GetItem,
        RoSpan_CopyTo,
        RoSpan_OpImplicitArray,
        RoSpan_ToString,
        MemoryExtensions_AsSpan,
        MemoryMarshal_GetReferenceSpan,
        MemoryMarshal_GetReferenceRoSpan,
        MemoryMarshal_AsBytesSpan,
        MemoryMarshal_AsBytesRoSpan,
        RuntimeHelpers_CreateSpan,
        RuntimeHelpers_IsRefOrContainsRef,
        Unsafe_Add,
        Unsafe_AreSame,
        Unsafe_BitCast,
        Unsafe_CopyBlockUnaligned,
        Type_GetTypeFromHandle,
        Type_OpEquality,
        UtfChar_CastFrom,
        NumberBase_CreateTruncating,
        EqOps_OpEquality,
        SpanAction_Invoke,
        ArrayPool_GetShared,
        ArrayPool_Rent,
        ArrayPool_Return,
        Dtfi_GetInstance,
        Dtfi_GetInvariantInfo,
        Dtfi_GetCurrentInfo,
        Dtfi_GetShortTimePattern,
        Dtfi_GetLongTimePattern,
        Dtfi_GetTimeSeparator,
        Dtfi_GetAMDesignator,
        Dtfi_GetPMDesignator,
        Dtfi_GetEraName,
        Dtfi_GetCalendar,
        Dtfi_GetAbbrevMonths,
        Dtfi_GetAbbrevDays,
        CultureInfo_GetInvariant,
        CultureInfo_GetDateTimeFormat,
        Calendar_GetId,
        Calendar_GetEra,
        Encoding_GetUtf8,
        Encoding_GetByteCount,
        Encoding_GetBytesSpan,
        Encoding_GetBytesString,
        Rune_CtorChar,
        Rune_GetUtf8Len,
        Rune_EncodeToUtf8,
        Int32_TryFormatChars,
        Int32_TryFormatBytes,
        Tuple2_Ctor,
        SR_GetResource,
        SR_Format1,
        SR_Format2,
        FormatException_Ctor,
        SystemException_Ctor,
        Exception_SetHResult,
        Throw_ArgumentNull,
        Throw_ArgumentOutOfRange,
    };

    struct Step {
        enum class Kind : uint8_t {
            None,
            CallBody,
            Service,
            Field,
            StringLiteral,
            MethodPtr,
            TypeToken,
            DelegateCtor,
            UnsupportedBranch,
        };
        Kind kind = Kind::None;
        uint32_t index = 0;            // body index, literal index, or resource index
        ServiceOp service = ServiceOp::None;
        FieldId field = FieldId::None;
        TypeKind type = TypeKind::None;
        uint8_t arg_size = 0;          // element byte width for Unsafe.Add / BitCast / CreateSpan / Span
        const Method* target = nullptr;
    };

    struct Body {
        const Method* method = nullptr;
        uint8_t char_size = 0;         // 0 = non-generic, 2 = char, 1 = byte
        uint8_t arg_count = 0;         // total args including hidden 'this'
        bool instance = false;
        bool returns_value = false;
        Function fn;
        std::vector<LocalKind> locals;
        std::vector<Step> steps;
    };

    EntryKind kind() const noexcept { return kind_; }
    const metadata::Image& image() const noexcept { return *image_; }
    const Method& target() const noexcept { return *bodies_.at(entry_index_).method; }
    uint32_t entry_index() const noexcept { return entry_index_; }
    uint32_t cctor_index() const noexcept { return cctor_index_; }
    const std::vector<Body>& bodies() const noexcept { return bodies_; }
    const std::vector<std::u16string>& literals() const noexcept { return literals_; }
    const std::vector<uint8_t>& two_digits_bytes() const noexcept { return two_digits_bytes_; }
    const std::vector<uint8_t>& pow10_table() const noexcept { return pow10_table_; }
    size_t bytes() const noexcept { return bytes_; }

    static bool candidate(const Call& call) noexcept;

private:
    friend class novaclr::vm::ManagedCalls;
    EntryKind kind_ = EntryKind::ToString0;
    const metadata::Image* image_ = nullptr;
    uint32_t entry_index_ = 0;
    uint32_t cctor_index_ = UINT32_MAX;
    std::vector<Body> bodies_;
    std::vector<std::u16string> literals_;
    std::vector<uint8_t> two_digits_bytes_;
    std::vector<uint8_t> pow10_table_;
    size_t bytes_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
