#ifndef NOVACLR_VM_TYPED_LINKED_TIMESPAN_TEXT_H
#define NOVACLR_VM_TYPED_LINKED_TIMESPAN_TEXT_H

#include "metadata/tables.h"
#include "vm/typed/plan.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

// Verified .NET 10.0.14 System.Private.CoreLib.dll IL graph for
// System.TimeSpan formatting (ToString, TryFormat<char/byte>, constrained
// Object.ToString, boxed Object/IFormattable/ISpanFormattable/IUtf8SpanFormattable)
// and parsing (Parse, TryParse, ParseExact, TryParseExact over string/span/formats).
class LinkedTimeSpanText {
public:
    enum class EntryKind : uint8_t {
        ToString0,
        ToString1,
        ToString2,
        TryFormatChars,
        TryFormatBytes,
        ParseStr1,
        ParseStr2,
        ParseSpan2,
        TryParseStr2,
        TryParseStr3,
        TryParseSpan2,
        TryParseSpan3,
        ParseExactStr3,
        ParseExactStr4,
        ParseExactSpan4,
        ParseExactMultiStr3,
        ParseExactMultiStr4,
        ParseExactMultiSpan4,
        TryParseExactStr4,
        TryParseExactStr5,
        TryParseExactSpan4,
        TryParseExactSpan5,
        TryParseExactMultiStr4,
        TryParseExactMultiStr5,
        TryParseExactMultiSpan4,
        TryParseExactMultiSpan5,
    };

    enum class StructKind : uint8_t {
        None,
        FormatLiterals,
        TimeSpanToken,
        TimeSpanTokenizer,
        TimeSpanRawInfo,
        TimeSpanResult,
        StringParser,
        ValueListBuilder,
        ValueStringBuilder,
    };

    enum class LocalKind : uint8_t {
        Scalar,
        NullableChar,
        Span,
        ReadOnlySpan,
        Tuple2,
        FormatLiterals,
        TimeSpanToken,
        TimeSpanTokenizer,
        TimeSpanRawInfo,
        TimeSpanResult,
        StringParser,
        ValueListBuilder,
        ValueStringBuilder,
    };

    enum class FieldId : uint8_t {
        None,
        TimeSpan_Ticks,
        Tuple_Item1,
        Tuple_Item2,
        Vlb_Span,
        Vlb_Array,
        Vlb_Pos,
        String_Empty,
        Dtf_InvariantInfo,
        Dtf_AbbrevMonths,
        Dtf_AbbrevDays,
        Dtf_FixedNumberFormats,
        Tsf_PosInvariant,
        Tsf_NegInvariant,
        Dtfi_DecSep,
        Dtfi_DecSepUtf8,
        Dtfi_FullTsPos,
        Dtfi_FullTsNeg,
        ArgEx_ParamName,
        Rva_TwoDigitsBytes,
        // FormatLiterals (0..6)
        Fl_AppCompat,
        Fl_dd,
        Fl_hh,
        Fl_mm,
        Fl_ss,
        Fl_ff,
        Fl_Literals,
        // TimeSpanToken (0..3)
        Tok_ttt,
        Tok_num,
        Tok_zeroes,
        Tok_sep,
        // TimeSpanTokenizer (0..1)
        Tz_value,
        Tz_pos,
        // TimeSpanRawInfo (0..20)
        Raw_lastSeenTTT,
        Raw_tokenCount,
        Raw_sepCount,
        Raw_numCount,
        Raw_posLoc,
        Raw_negLoc,
        Raw_posLocInit,
        Raw_negLocInit,
        Raw_fullPosPattern,
        Raw_fullNegPattern,
        Raw_numbers0,
        Raw_numbers1,
        Raw_numbers2,
        Raw_numbers3,
        Raw_numbers4,
        Raw_literals0,
        Raw_literals1,
        Raw_literals2,
        Raw_literals3,
        Raw_literals4,
        Raw_literals5,
        // TimeSpanResult (0..2)
        Res_parsedTimeSpan,
        Res_throwOnFailure,
        Res_originalString,
        // StringParser (0..2)
        Sp_str,
        Sp_ch,
        Sp_pos,
    };

    enum class TypeKind : uint8_t {
        None,
        Char,
        Byte,
        String,
        TimeSpan,
        TChar,
        SpanTChar,
        ReadOnlySpanChar,
        ReadOnlySpanTChar,
        NullableChar,
        FormatLiterals,
        TimeSpanToken,
        TimeSpanTokenizer,
        TimeSpanRawInfo,
        TimeSpanResult,
        StringParser,
        ValueListBuilder,
        ValueStringBuilder,
        RvaPow10,
        RvaCountDigits,
    };

    enum class ServiceOp : uint8_t {
        None,
        String_GetLength,
        String_GetChars,
        String_Concat2,
        String_Concat3,
        String_CtorRoCharSpan,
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
        RoSpan_CtorPtr,
        RoSpan_CtorRef,
        RoSpan_GetLength,
        RoSpan_GetIsEmpty,
        RoSpan_GetItem,
        RoSpan_Slice1,
        RoSpan_Slice2,
        RoSpan_CopyTo,
        RoSpan_OpImplicitArray,
        RoSpan_ToString,
        MemoryExtensions_AsSpan,
        MemoryExtensions_EqualsOrdinal,
        MemoryExtensions_Trim,
        MemoryExtensions_IndexOfAnyExceptInRange,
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
        ArrayPool_GetShared,
        ArrayPool_Rent,
        ArrayPool_Return,
        Dtfi_GetInstance,
        Dtfi_GetInvariantInfo,
        Dtfi_GetDecimalSeparator,
        Dtfi_GetAbbrevMonths,
        Dtfi_GetAbbrevDays,
        CultureInfo_GetInvariant,
        CultureInfo_GetDateTimeFormat,
        Encoding_GetUtf8,
        Encoding_GetByteCount,
        Encoding_GetBytesSpan,
        Encoding_GetBytesString,
        Rune_CtorChar,
        Rune_GetUtf8Len,
        Rune_EncodeToUtf8,
        Int32_TryFormatChars,
        Int32_TryFormatBytes,
        UInt32_Log2,
        Tuple2_Ctor,
        NullableChar_Ctor,
        Vsb_CtorCapacity,
        Vsb_CtorSpan,
        Vsb_AppendChar,
        Vsb_AsSpan,
        Vsb_Dispose,
        Vsb_SetLength,
        SR_GetResource,
        SR_Format1,
        SystemException_Ctor,
        ArithmeticException_Ctor,
        Exception_SetHResult,
        Throw_ArgumentOutOfRange,
    };

    struct Step {
        enum class Kind : uint8_t {
            None,
            CallBody,
            Service,
            Field,
            StringLiteral,
            TypeToken,
        };
        Kind kind = Kind::None;
        uint32_t index = 0;
        FieldId field = FieldId::None;
        TypeKind type = TypeKind::None;
        ServiceOp service = ServiceOp::None;
        uint8_t arg_size = 0;
        const metadata::Method* target = nullptr;
    };

    struct Body {
        const metadata::Method* method = nullptr;
        Function fn;
        std::vector<Step> steps;
        std::vector<LocalKind> locals;
        uint8_t char_size = 0;
        uint8_t arg_count = 0;
        bool instance = false;
        bool returns_value = false;
    };

    static bool candidate(const Call& call) noexcept;

    EntryKind entry_kind() const noexcept { return kind_; }
    const metadata::Image* core_image() const noexcept { return image_; }
    uint32_t entry_index() const noexcept { return entry_index_; }
    uint32_t tsf_cctor_index() const noexcept { return tsf_cctor_index_; }
    uint32_t dtf_cctor_index() const noexcept { return dtf_cctor_index_; }
    size_t bytes() const noexcept { return bytes_; }
    const std::vector<Body>& bodies() const noexcept { return bodies_; }
    const std::vector<std::u16string>& literals() const noexcept { return literals_; }
    const std::vector<uint8_t>& two_digits_bytes() const noexcept { return two_digits_bytes_; }
    const std::vector<uint8_t>& pow10_table() const noexcept { return pow10_table_; }
    const std::vector<uint8_t>& count_digits_table() const noexcept { return count_digits_table_; }

private:
    friend class ::novaclr::vm::ManagedCalls;
    EntryKind kind_ = EntryKind::ToString0;
    const metadata::Image* image_ = nullptr;
    uint32_t entry_index_ = 0;
    uint32_t tsf_cctor_index_ = UINT32_MAX;
    uint32_t dtf_cctor_index_ = UINT32_MAX;
    size_t bytes_ = 0;
    std::vector<Body> bodies_;
    std::vector<std::u16string> literals_;
    std::vector<uint8_t> two_digits_bytes_;
    std::vector<uint8_t> pow10_table_;
    std::vector<uint8_t> count_digits_table_;
};

}  // namespace novaclr::vm::typed
#endif
