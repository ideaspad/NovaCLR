// Included by src/vm/managed_calls.cpp.
// Executes original .NET 10.0.14 System.Private.CoreLib IL for System.DateTimeOffset
// formatting (ToString overloads, constrained Object.ToString, and Char/UTF-8 TryFormat).

#include "vm/typed/linked_dto_format.h"
#include "vm/typed/linked_resource.h"
#include "metadata/field_data.h"
#include "metadata/user_string.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <limits>
#include <stdexcept>
#include <utility>

namespace novaclr::vm::typed {
namespace linked_dto_format_detail {

constexpr std::string_view core_sha256 =
    "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";

// CoreLib TypeDef tokens (pinned to .NET 10.0.14 System.Private.CoreLib.dll).
constexpr uint32_t tok_byte = 0x02000109u;
constexpr uint32_t tok_char = 0x0200010bu;
constexpr uint32_t tok_date_time = 0x02000117u;
constexpr uint32_t tok_dto = 0x0200011au;
constexpr uint32_t tok_int32 = 0x0200016eu;
constexpr uint32_t tok_int64 = 0x0200016fu;
constexpr uint32_t tok_time_span = 0x020001e9u;
constexpr uint32_t tok_rune = 0x020004f8u;
constexpr uint32_t tok_string = 0x020000c9u;
constexpr uint32_t tok_value_type = 0x020000cfu;
constexpr uint32_t tok_runtime_type = 0x020000b5u;
constexpr uint32_t tok_culture_info = 0x020002acu;
constexpr uint32_t tok_dtfi = 0x020002b2u;
constexpr uint32_t tok_gregorian = 0x020002c0u;
constexpr uint32_t tok_nfi = 0x020002d9u;

// Generic TypeSpec parameter markers inside CoreLib IL.
constexpr uint32_t spec_tvar0 = 0x1b000004u; // !0
constexpr uint32_t spec_mvar0 = 0x1b00002bu; // !!0
constexpr uint32_t spec_tarr0 = 0x1b0000b8u; // !0[]

// RVA static data FieldDefs in CoreLib.
constexpr uint32_t fld_count_digits = 0x04002570u;
constexpr uint32_t fld_log2_debruijn = 0x04002576u;
constexpr uint32_t fld_two_digits_bytes = 0x0400258au;
constexpr uint32_t fld_pow10_fraction = 0x040025c6u;

bool known_core_image(const Image& image) {
    constexpr auto hex = "0123456789abcdef";
    size_t i = 0;
    for (const auto b : image.sha256) {
        if (core_sha256[i++] != hex[b >> 4] || core_sha256[i++] != hex[b & 15u]) return false;
    }
    return i == core_sha256.size();
}

void check(bool cond, const char* message, int32_t status = 5) {
    if (!cond) throw metadata::ParseError{status, 0, message};
}

const Method& core_method(const Image& image, uint32_t token) {
    const auto row = token & 0xffffffu;
    check((token >> 24) == 6u && row && row <= image.methods.size(), "invalid DateTimeOffset format MethodDef");
    const auto& m = image.methods[row - 1];
    check(m.token == token, "DateTimeOffset format MethodDef token mismatch");
    return m;
}

uint32_t elem_size_of(uint32_t type_token) {
    switch (type_token) {
    case tok_byte: return 1u;
    case tok_char: return 2u;
    case tok_int32: return 4u;
    case tok_int64: return 8u;
    default: return 0u;
    }
}

// Genuine VM/runtime/SIMD/resource/exception service boundaries.
// Never includes pure BCL DateTimeOffset/DateTimeFormat/Number formatting logic.
bool is_service_method(uint32_t token) {
    switch (token) {
    case 0x060006ebu: // Object::GetType (InternalCall)
    case 0x060006ecu: // Object::MemberwiseClone (InternalCall)
    case 0x06000965u: // String::FastAllocateString(MethodTable*, IntPtr) (InternalCall)
    case 0x060009aeu: // String::.ctor(ReadOnlySpan<Char>) (InternalCall)
    case 0x06001310u: // FormatException::.ctor(String)
    case 0x06001eabu: // SpanHelpers::Memmove (native block move)
    case 0x06001f56u: // SR::GetResourceString (CoreLib .resources lookup)
    case 0x06001f57u: // SR::Format(String, Object)
    case 0x06001f58u: // SR::Format(String, Object, Object)
    case 0x06003a16u: // SharedArrayPool`1::Rent (runtime pool allocation)
    case 0x06003a17u: // SharedArrayPool`1::Return (runtime pool return)
    case 0x06004c31u: // Utf16Utility::GetPointerToFirstInvalidChar (SIMD transcode helper)
    case 0x06004c78u: // Utf8Utility::TranscodeToUtf8 (SIMD transcode helper)
    case 0x06006c15u: // X86Base::get_IsSupported (ISA query -> false)
    case 0x06007833u: // Lzcnt::get_IsSupported (ISA query -> false)
    case 0x06007ba9u: // MemoryMarshal::GetArrayDataReference (JIT intrinsic)
    case 0x0600812fu: // RuntimeHelpers::CreateSpan (FieldRVA intrinsic)
    case 0x06008134u: // RuntimeHelpers::IsReferenceOrContainsReferences (JIT intrinsic)
    case 0x0600835fu: // Unsafe::AsPointer (JIT intrinsic)
    case 0x06008362u: // Unsafe::As (JIT intrinsic)
    case 0x06008363u: // Unsafe::Add(ref T, int) (JIT intrinsic)
    case 0x06008364u: // Unsafe::Add(ref T, nint) (JIT intrinsic)
    case 0x06008366u: // Unsafe::Add(ref T, nuint) (JIT intrinsic)
    case 0x06008368u: // Unsafe::AreSame (JIT intrinsic)
    case 0x06008369u: // Unsafe::BitCast (JIT intrinsic)
    case 0x0600836fu: // Unsafe::CopyBlockUnaligned (JIT intrinsic)
    case 0x06008380u: // Unsafe::AsRef (JIT intrinsic)
    case 0x060005e0u: // GC::KeepAlive (JIT intrinsic)
        return true;
    default:
        return false;
    }
}

bool allowed_entry_token(uint32_t token, const Call& binding) {
    const auto& p = binding.signature.parameters;
    switch (token) {
    case 0x060011acu: // ToString()
        return binding.signature.result == Type{Kind::String} && p.empty();
    case 0x060011adu: // ToString(String)
        return binding.signature.result == Type{Kind::String} && p.size() == 1 && p[0] == Type{Kind::String};
    case 0x060011aeu: // ToString(IFormatProvider)
        return binding.signature.result == Type{Kind::String} && p.size() == 1 &&
               p[0] == Type{Kind::InvariantCulture};
    case 0x060011afu: // ToString(String, IFormatProvider)
        return binding.signature.result == Type{Kind::String} && p.size() == 2 &&
               p[0] == Type{Kind::String} && p[1] == Type{Kind::InvariantCulture};
    case 0x060011b0u: // TryFormat(Span<Char>, out int, ReadOnlySpan<Char>, IFormatProvider)
        return binding.signature.result == Type{Kind::I32} && p.size() == 4 &&
               p[0] == Type{Kind::CharSpan} && p[1] == Type{Kind::ByRef} &&
               p[2] == Type{Kind::ReadOnlyCharSpan} && p[3] == Type{Kind::InvariantCulture};
    case 0x060011b1u: // TryFormat(Span<Byte>, out int, ReadOnlySpan<Char>, IFormatProvider)
        return binding.signature.result == Type{Kind::I32} && p.size() == 4 &&
               p[0] == Type{Kind::ByteSpan} && p[1] == Type{Kind::ByRef} &&
               p[2] == Type{Kind::ReadOnlyCharSpan} && p[3] == Type{Kind::InvariantCulture};
    default:
        return false;
    }
}

// Resolve closed call/callvirt/newobj targets for prepare() graph closure.
// Unreachable branches (e.g. Hebrew/Japanese calendars, TimeZoneInfo.Local,
// out-of-memory throws) return an empty list and fail if ever executed dynamically.
void collect_targets(uint32_t caller, uint32_t op, uint32_t operand, uint32_t constraint,
                     std::vector<uint32_t>& out) {
    (void)op;
    const auto add = [&](uint32_t t) { out.push_back(t); };
    // Constrained / virtual dispatches with closed runtime receivers:
    if (operand == 0x060006efu) { // Object::ToString
        if (constraint == tok_dto) { add(0x060011acu); return; }
        if (constraint == 0x1b00000bu) { add(0x06001ce8u); return; } // ReadOnlySpan<Char>::ToString
        if (constraint == 0x1b000006u) { add(0x06001e8au); return; } // Span<Char>::ToString
        return;
    }
    if (operand == 0x060015a6u) { // IFormatProvider::GetFormat(Type)
        add(0x0600350au); // CultureInfo::GetFormat
        add(0x0600354cu); // DateTimeFormatInfo::GetFormat
        return;
    }
    if (operand == 0x060032e3u) { add(0x06003620u); return; } // Calendar::get_ID -> GregorianCalendar::get_ID
    if (operand == 0x060032f5u) { add(0x06003625u); return; } // Calendar::GetDayOfMonth
    if (operand == 0x060032f6u) { add(0x06003626u); return; } // Calendar::GetDayOfWeek
    if (operand == 0x060032fcu) { add(0x0600362au); return; } // Calendar::GetEra
    if (operand == 0x06003301u) { add(0x0600362cu); return; } // Calendar::GetMonth
    if (operand == 0x0600330au) { add(0x0600362eu); return; } // Calendar::GetYear
    if (operand == 0x06000acdu) { add(0x06000880u); return; } // Type::IsValueTypeImpl -> RuntimeType
    if (operand == 0x06000b0du) { add(0x060008c0u); return; } // Type::get_TypeHandle -> RuntimeType
    if (operand == 0x060049f7u) { add(0x06004bcdu); return; } // Encoding::GetByteCount(ROS<char>) -> UTF8Encoding
    if (operand == 0x060049ffu) { add(0x06004bd3u); return; } // Encoding::GetBytes(ROS<char>, Span<byte>) -> UTF8Encoding
    if (operand == 0x060049fbu) { add(0x06004bf3u); return; } // Encoding::GetBytes(String) -> UTF8EncodingSealed
    if (operand == 0x06004a29u) { add(0x06004bcfu); return; } // Encoding::GetByteCountFast -> UTF8Encoding
    if (operand == 0x06004a2eu) { add(0x06004bd6u); return; } // Encoding::GetBytesFast -> UTF8Encoding

    switch (operand) {
    // MemberRefs (0x0A...)
    case 0x0a000009u: case 0x0a000010u: case 0x0a000130u: case 0x0a000437u:
        add(0x06001e76u); return; // Span::.ctor(void*, int)
    case 0x0a00000cu: case 0x0a00007eu: case 0x0a001f67u: add(0x06001e8cu); return; // Span::Slice(int, int)
    case 0x0a000011u: case 0x0a000443u: case 0x0a0007a7u: add(0x06001cdau); return; // ROS::get_Length
    case 0x0a00003cu: case 0x0a000067u: case 0x0a000275u: case 0x0a000444u: case 0x0a000826u: case 0x0a001244u:
        add(0x06001cd9u); return; // ROS::get_Item
    case 0x0a000056u: case 0x0a000430u: add(0x06001cd6u); return; // ROS::.ctor(void*, int)
    case 0x0a00007fu: case 0x0a000f8bu: add(0x06001e89u); return; // Span::op_Implicit(Span<T>) -> ROS<T>
    case 0x0a0000b9u: case 0x0a00043fu: case 0x0a000763u: add(0x06001e7au); return; // Span::get_Length
    case 0x0a0000bau: case 0x0a000957u: add(0x06001e79u); return; // Span::get_Item
    case 0x0a0000fau: case 0x0a000157u: add(0x06002a7fu); return; // ValueTuple::.ctor
    case 0x0a000128u: add(0x06001cdbu); return; // ROS::get_IsEmpty
    case 0x0a000133u: case 0x0a000764u: case 0x0a001567u: add(0x06001e78u); return; // Span::.ctor(ref T, int)
    case 0x0a000135u: add(0x06000e96u); add(0x06000dbfu); return; // IEqualityOperators::op_Equality
    case 0x0a0001f0u: add(0x06001cd7u); return; // ROS<Char>::.ctor(in char)
    case 0x0a0001f5u: case 0x0a000819u: case 0x0a0019d5u: add(0x06001cd8u); return; // ROS::.ctor(ref T, int)
    case 0x0a000248u: add(0x06001cdfu); return; // ROS<Byte>::op_Implicit(byte[])
    case 0x0a00042eu: add(0x0600a4e5u); return; // VLB::Append(T)
    case 0x0a00042fu: add(0x0600a4e9u); return; // VLB::AppendSpan(int)
    case 0x0a000431u: add(0x0600a4e6u); return; // VLB::Append(ROS<T>)
    case 0x0a000432u: add(0x06000ed1u); add(0x06000e06u); return; // IUtfChar::CastFrom(Char)
    case 0x0a000433u: add(0x0600a4e2u); return; // VLB::get_Length
    case 0x0a000434u: add(0x0600a4e4u); return; // VLB::get_Item
    case 0x0a000435u: add(0x0600a4e3u); return; // VLB::set_Length
    case 0x0a000436u: add(0x06000ed2u); add(0x06000e07u); return; // IUtfChar::CastFrom(Int32)
    case 0x0a000438u: case 0x0a00043bu: add(0x0600a4e0u); return; // VLB::.ctor(Span<T>)
    case 0x0a000439u: case 0x0a00043cu: add(0x0600a4ecu); return; // VLB::AsSpan()
    case 0x0a00043au: case 0x0a00043eu: add(0x0600a4eeu); return; // VLB::Dispose()
    case 0x0a00043du: add(0x0600a4edu); return; // VLB::TryCopyTo
    case 0x0a000765u: add(0x06001e86u); return; // Span::CopyTo
    case 0x0a000766u: add(0x06001e87u); return; // Span::TryCopyTo
    case 0x0a0007bfu: add(0x06000ed3u); add(0x06000e08u); return; // IUtfChar::CastFrom(UInt32)
    case 0x0a000812u: add(0x06001e7bu); return; // Span<Byte>::get_IsEmpty
    case 0x0a00081au: add(0x06001ce5u); return; // ROS::CopyTo
    case 0x0a000820u: add(0x06001cd4u); return; // ROS::.ctor(T[])
    case 0x0a000952u: add(0x06001e74u); return; // Span::.ctor(T[])
    case 0x0a0010cfu: add(0x06003a17u); return; // ArrayPool::Return -> SharedArrayPool::Return
    case 0x0a001230u: add(0x06001e8du); return; // Span<Byte>::ToArray
    case 0x0a001b04u: add(0x06001e7fu); return; // Span::op_Implicit(T[])
    case 0x0a001f6eu: add(0x06001e8bu); return; // Span::Slice(int)
    case 0x0a002083u: add(0x0600a4efu); return; // VLB::Grow
    case 0x0a002084u: add(0x0600a4ebu); return; // VLB::AddWithResize
    case 0x0a002085u: add(0x0600a4e7u); return; // VLB::AppendMultiChar
    case 0x0a002086u: add(0x0600a4eau); return; // VLB::AppendSpanWithGrow
    case 0x0a002087u: add(0x060039d8u); return; // ArrayPool::get_Shared
    case 0x0a002089u: add(0x06003a16u); return; // ArrayPool::Rent -> SharedArrayPool::Rent

    // MethodSpecs (0x2B...)
    case 0x2b000006u: case 0x2b00015au: case 0x2b00029fu: add(0x06007bafu); return; // MemoryMarshal::GetReference(ROS)
    case 0x2b00002fu: add(0x06008366u); return; // Unsafe::Add(ref T, nuint)
    case 0x2b000055u: case 0x2b0004b9u: add(0x06008362u); return; // Unsafe::As
    case 0x2b000092u: case 0x2b0004b4u: add(0x06008134u); return; // RuntimeHelpers::IsReferenceOrContainsReferences
    case 0x2b0004b5u: add(0x06008380u); return; // Unsafe::AsRef
    case 0x2b0000a2u: case 0x2b00027eu: add(0x06007baeu); return; // MemoryMarshal::GetReference(Span)
    case 0x2b0001a8u: add(0x060002bcu); return; // Array::Empty
    case 0x2b0001beu: add(0x06008170u); return; // TypeHandle::TypeHandleOf
    case 0x2b0001bfu: case 0x2b0004b3u: add(0x06008364u); return; // Unsafe::Add(ref T, nint)
    case 0x2b0001c0u: add(0x06008363u); return; // Unsafe::Add(ref T, int)
    case 0x2b0001c4u: case 0x2b0004b7u: add(0x0600036bu); return; // Buffer::Memmove<T>
    case 0x2b000246u: add(0x06000df2u); return; // Byte::TryConvertFromTruncating
    case 0x2b000247u: case 0x2b000838u: add(0x060016d1u); return; // Int32::TryConvertToTruncating
    case 0x2b00026au: case 0x2b00026bu: case 0x2b000299u: add(0x06001390u); return; // DateTimeFormat::TryFormat(6)
    case 0x2b00027du: add(0x0600327eu); add(0x06000dd6u); return; // CreateTruncating
    case 0x2b00027fu: add(0x06001b08u); return; // Number::WriteTwoDigits<TChar>
    case 0x2b000280u: add(0x06001b09u); return; // Number::WriteFourDigits<TChar>
    case 0x2b000281u: case 0x2b00044cu: add(0x06001b0cu); return; // Number::UInt32ToDecChars(3)
    case 0x2b000282u: add(0x06001387u); return; // DateTimeFormat::AppendChar<TChar>
    case 0x2b000283u: add(0x06001388u); return; // DateTimeFormat::AppendString<TChar>
    case 0x2b000284u: add(0x0600137eu); return; // DateTimeFormat::FormatDigits<TChar>
    case 0x2b000285u: add(0x06001389u); return; // DateTimeFormat::FormatFraction<TChar>
    case 0x2b000286u: add(0x0600356du); return; // DateTimeFormatInfo::PMDesignatorTChar<TChar>
    case 0x2b000287u: add(0x06003550u); return; // DateTimeFormatInfo::AMDesignatorTChar<TChar>
    case 0x2b000289u: add(0x0600138au); return; // DateTimeFormat::FormatCustomizedTimeZone<TChar>
    case 0x2b00028au: add(0x0600138bu); return; // DateTimeFormat::FormatCustomizedRoundripTimeZone<TChar>
    case 0x2b00028bu: add(0x0600357bu); return; // DateTimeFormatInfo::TimeSeparatorTChar<TChar>
    case 0x2b00028cu: add(0x0600355cu); return; // DateTimeFormatInfo::DateSeparatorTChar<TChar>
    case 0x2b00028du: add(0x06001383u); return; // DateTimeFormat::ParseQuoteString<TChar>
    case 0x2b00028eu: case 0x2b000298u: add(0x06001386u); return; // DateTimeFormat::FormatCustomized<TChar>
    case 0x2b00028fu: add(0x06007babu); return; // MemoryMarshal::AsBytes(Span<T>)
    case 0x2b000290u: case 0x2b000291u: case 0x2b000292u: case 0x2b0002c2u:
        add(0x06008369u); return; // Unsafe::BitCast
    case 0x2b000293u: case 0x2b00029au: add(0x0600139au); return; // DateTimeFormat::TryFormatS
    case 0x2b000294u: case 0x2b00029bu: add(0x0600139du); return; // DateTimeFormat::TryFormatInvariantG
    case 0x2b000295u: case 0x2b00029cu: add(0x06001399u); return; // DateTimeFormat::TryFormatO
    case 0x2b000296u: case 0x2b00029du: add(0x0600139cu); return; // DateTimeFormat::TryFormatR
    case 0x2b000297u: case 0x2b00029eu: add(0x0600139bu); return; // DateTimeFormat::TryFormatu
    case 0x2b0002a0u: add(0x06008368u); return; // Unsafe::AreSame
    case 0x2b0002a1u: add(0x06001b0au); return; // Number::WriteDigits<TChar>
    case 0x2b0002eau: case 0x2b0002ebu: add(0x06001af2u); return; // Number::TryFormatInt32<TChar>
    case 0x2b00032cu: add(0x06007ba9u); return; // MemoryMarshal::GetArrayDataReference
    case 0x2b00042fu: add(0x06007bacu); return; // MemoryMarshal::AsBytes(ROS<T>)
    case 0x2b000433u: add(0x06001b5cu); return; // Number::NumberToStringFormat<TChar>
    case 0x2b000434u: add(0x06001b0cu); return; // Number::UInt32ToDecChars<Byte>(3)
    case 0x2b000441u: add(0x06001b11u); return; // Number::TryUInt32ToDecStr(3)
    case 0x2b000442u: add(0x06001b74u); return; // Number::TryFormatInt32Slow
    case 0x2b000451u: case 0x2b000452u: add(0x06001b0bu); return; // Number::UInt32ToDecChars(2)
    case 0x2b000497u: add(0x06001b12u); return; // Number::TryUInt32ToDecStr(4)
    case 0x2b00049fu: case 0x2b0009f2u: add(0x0600812fu); return; // RuntimeHelpers::CreateSpan
    case 0x2b0004a5u: add(0x0600835fu); return; // Unsafe::AsPointer<Byte>
    case 0x2b000837u: add(0x06000ebeu); return; // Char::TryConvertFromTruncating
    default: break;
    }

    if (operand >> 24 != 6u) return;
    switch (operand & 0xffffffu) {
    // Allowed direct MethodDef targets in the verified closure:
    case 0x02adu: case 0x05e0u: case 0x063au: case 0x064bu: case 0x064cu: case 0x0667u:
    case 0x0675u: case 0x06ebu: case 0x06ecu: case 0x06edu: case 0x06fdu: case 0x0705u:
    case 0x0706u: case 0x084du: case 0x08c0u: case 0x0965u: case 0x0966u: case 0x09aeu:
    case 0x09bcu: case 0x09beu: case 0x09bfu: case 0x09e1u: case 0x09e2u: case 0x09e7u:
    case 0x09efu: case 0x09f0u: case 0x09f1u: case 0x0a81u: case 0x0accu: case 0x0b35u:
    case 0x0b36u: case 0x0dbfu: case 0x0e19u: case 0x0e2cu: case 0x0e2fu: case 0x0e35u:
    case 0x0e36u: case 0x0e96u: case 0x10adu: case 0x10aeu: case 0x10ccu: case 0x10cdu:
    case 0x10f2u: case 0x10f3u: case 0x10f4u: case 0x10f6u: case 0x10f7u: case 0x10f8u:
    case 0x10fbu: case 0x1101u: case 0x1102u: case 0x1104u: case 0x1105u: case 0x1108u:
    case 0x1109u: case 0x112fu: case 0x1171u: case 0x117cu: case 0x1180u: case 0x11acu:
    case 0x11adu: case 0x11aeu: case 0x11afu: case 0x11b0u: case 0x11b1u: case 0x1310u:
    case 0x137eu: case 0x137fu: case 0x1380u: case 0x1381u: case 0x1383u: case 0x1384u:
    case 0x1385u: case 0x1386u: case 0x1387u: case 0x1388u: case 0x1389u: case 0x138au:
    case 0x138bu: case 0x138cu: case 0x138du: case 0x138eu: case 0x138fu: case 0x1390u:
    case 0x1391u: case 0x1392u: case 0x1393u: case 0x1399u: case 0x139au: case 0x139bu:
    case 0x139cu: case 0x139du: case 0x13a0u: case 0x1660u: case 0x1661u: case 0x1662u:
    case 0x1663u: case 0x194du: case 0x1ae5u: case 0x1ae6u: case 0x1ae7u: case 0x1af1u:
    case 0x1af2u: case 0x1afdu: case 0x1b0au: case 0x1b0du: case 0x1b0eu: case 0x1b0fu:
    case 0x1b10u: case 0x1b11u: case 0x1b12u: case 0x1b5au: case 0x1b5cu: case 0x1b65u:
    case 0x1b66u: case 0x1b73u: case 0x1b74u: case 0x1b7fu: case 0x1b81u: case 0x1bcau:
    case 0x1bcbu: case 0x1bccu: case 0x1eabu: case 0x1f56u: case 0x1f57u: case 0x1f58u: case 0x2052u: case 0x21e9u:
    case 0x21f0u: case 0x2201u: case 0x249du: case 0x251au: case 0x251fu: case 0x2521u:
    case 0x2525u: case 0x254bu: case 0x256eu: case 0x2815u: case 0x2a7fu: case 0x2cebu:
    case 0x2cf8u: case 0x2cfbu: case 0x32eau: case 0x34ecu: case 0x34f6u: case 0x350au:
    case 0x350fu: case 0x353cu: case 0x3540u: case 0x3542u: case 0x3544u: case 0x3549u:
    case 0x354au: case 0x354bu: case 0x354cu: case 0x354eu: case 0x3550u: case 0x3551u:
    case 0x3555u: case 0x3556u: case 0x355au: case 0x3561u: case 0x3563u: case 0x3566u:
    case 0x3569u: case 0x356bu: case 0x356du: case 0x356eu: case 0x356fu: case 0x3572u:
    case 0x3575u: case 0x3576u: case 0x3577u: case 0x3578u: case 0x3579u: case 0x357bu:
    case 0x357cu: case 0x357du: case 0x3581u: case 0x3587u: case 0x358du: case 0x358eu:
    case 0x3590u: case 0x3595u: case 0x3596u: case 0x3597u: case 0x35b1u: case 0x35b3u:
    case 0x35c2u: case 0x3795u: case 0x37aau: case 0x37c1u: case 0x37e3u: case 0x38efu:
    case 0x3d11u: case 0x4a1au: case 0x4abau: case 0x4ac9u:
    case 0x4aceu: case 0x4acfu: case 0x4ad7u: case 0x4aecu: case 0x4aedu: case 0x4b6eu:
    case 0x4b6fu: case 0x4b72u: case 0x4b74u: case 0x4bcdu: case 0x4bceu: case 0x4bcfu:
    case 0x4bd3u: case 0x4bd5u: case 0x4bd6u: case 0x4bf3u: case 0x4bf4u: case 0x4c31u:
    case 0x4c78u: case 0x6c15u: case 0x7833u: case 0x814cu: case 0x816bu: case 0x816du:
    case 0x816eu: case 0x836fu:
        add(operand);
        return;
    default:
        (void)caller;
        return;
    }
}

std::u16string format_sr_string(std::u16string_view pattern, const std::vector<std::u16string>& args) {
    std::u16string out;
    out.reserve(pattern.size() + 32);
    for (size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] == u'{' && i + 1 < pattern.size()) {
            if (pattern[i + 1] == u'{') { out.push_back(u'{'); ++i; continue; }
            if (pattern[i + 1] >= u'0' && pattern[i + 1] <= u'9' &&
                i + 2 < pattern.size() && pattern[i + 2] == u'}') {
                const size_t idx = static_cast<size_t>(pattern[i + 1] - u'0');
                if (idx < args.size()) out.append(args[idx]);
                i += 2;
                continue;
            }
        } else if (pattern[i] == u'}' && i + 1 < pattern.size() && pattern[i + 1] == u'}') {
            out.push_back(u'}');
            ++i;
            continue;
        }
        out.push_back(pattern[i]);
    }
    return out;
}

}  // namespace linked_dto_format_detail

bool LinkedDtoFormat::candidate(const Call& binding) {
    return dto_format_call(binding);
}

LinkedDtoFormat::LinkedDtoFormat(const Module& core, const Method& entry, const Call& binding)
    : image_(core.image), entry_(entry) {
    using namespace linked_dto_format_detail;
    check(known_core_image(image_), "unexpected CoreLib image for DateTimeOffset formatting");
    check(entry.type == "System.DateTimeOffset" && (entry.flags & 0x17u) == 6u,
          "invalid DateTimeOffset formatting method");
    check(allowed_entry_token(entry.token, binding), "unsupported DateTimeOffset formatting signature");
    prepare(core, entry);
    // Ensure DateTimeFormat::.cctor is verified whenever DateTimeFormat is reachable.
    if (methods_.count(0x0600138eu) || methods_.count(0x06001390u) || methods_.count(0x0600139cu))
        prepare(core, core_method(image_, 0x060013a0u));
}

void LinkedDtoFormat::prepare(const Module& core, const Method& target) {
    using namespace linked_dto_format_detail;
    if (methods_.count(target.token)) return;
    const auto& tables = core.tables;
    const auto row = target.token & 0xffffffu;
    const auto blob = tables.blob(tables.get(6, row, 4));
    check(tables.get(6, row, 0) == target.rva && tables.get(6, row, 1) == target.impl_flags &&
          tables.get(6, row, 2) == target.flags && tables.string(tables.get(6, row, 3)) == target.name &&
          blob.offset == target.signature_offset && blob.size == target.signature_size,
          "inconsistent DateTimeOffset formatting method metadata");
    if (is_service_method(target.token)) return;
    check(!target.has_sections && target.il_size && target.il_size <= 4096u &&
          target.max_stack <= 16u && target.local_count <= 40u,
          "unsupported DateTimeOffset formatting body");
    auto& fn = methods_[target.token];
    fn.method = &target;
    fn.origin = &image_;
    fn.owner = core.owners.at(target.token);
    decode(core, fn);
    bytes_ += target.il_size;

    const metadata::UserStringHeap us(core.pe);
    std::vector<uint32_t> next_targets;
    for (const auto& ins : fn.code) {
        if (ins.op == 0x72u) {
            if (!literals_.count(ins.operand)) {
                auto text = us.read_with_control_flags(ins.operand, 0, 1024);
                bytes_ += text.size() * 2;
                literals_.emplace(ins.operand, std::move(text));
            }
        } else if (ins.op == 0x7fu || ins.op == 0xd0u) {
            if ((ins.operand == fld_count_digits || ins.operand == fld_log2_debruijn ||
                 ins.operand == fld_two_digits_bytes || ins.operand == fld_pow10_fraction) &&
                !rva_tables_.count(ins.operand)) {
                std::vector<uint8_t> data;
                if (ins.operand == fld_count_digits) {
                    data = metadata::read_core_u64_bytes(core.pe, tables, ins.operand, 32);
                } else if (ins.operand == fld_log2_debruijn) {
                    data = metadata::read_core_byte_data(core.pe, tables, ins.operand, 32);
                } else if (ins.operand == fld_two_digits_bytes) {
                    data = metadata::read_core_byte_data(core.pe, tables, ins.operand, 201);
                } else {
                    const auto words = metadata::read_core_u32_data(core.pe, tables, ins.operand);
                    check(words.size() == 8u, "unexpected Pow10 fraction table length");
                    data.resize(words.size() * 4u);
                    std::memcpy(data.data(), words.data(), data.size());
                }
                bytes_ += data.size();
                rva_tables_.emplace(ins.operand, std::move(data));
            }
        } else if (ins.op == 0x28u || ins.op == 0x6fu || ins.op == 0x73u) {
            next_targets.clear();
            collect_targets(target.token, ins.op, ins.operand, ins.constraint, next_targets);
            for (const auto callee : next_targets)
                prepare(core, core_method(image_, callee));
        }
    }
}

struct LinkedDtoFormat::Runner {
    enum class Role : uint8_t {
        Void, Null, I4, I8, DateTimeOffset, DateTime, TimeSpan, Rune, Pair,
        String, Pointer, Span, BufferArray, StringArray,
        CultureInfo, DateTimeFormatInfo, NumberFormatInfo, Calendar, Encoding,
        ValueListBuilder, NumberBuffer, ArrayPool,
        TypeHandle, Type, NativeTypeHandle, MethodTable, FieldHandle,
        Box, Exception, SlotRef
    };

    struct Word {
        Role role = Role::Void;
        uint64_t bits = 0;   // scalar value, DateTime/TimeSpan/UTC ticks, or byte offset for Pointer/Span
        uint32_t id = 0;     // buffer/string/array/provider/type/builder handle or offsetMinutes for DateTimeOffset
        uint32_t count = 0;  // element count for Span/BufferArray
        uint32_t scale = 0;  // element byte size (1, 2, 4, 8) or auxiliary flag
        Word* slot = nullptr;
    };

    struct Buffer {
        std::vector<uint8_t> data;
        uint32_t elem_size = 1;
        bool writable = false;
        bool is_string = false;
        uint32_t pool_string_id = 0;
    };

    struct BuilderSlot {
        Word array_from_pool{Role::Null};
        Word pos{Role::I4, 0};
        Word span{Role::Span};
        uint32_t elem_size = 2;
    };

    struct NumberBufferSlot {
        Word digits_count{Role::I4, 0};
        Word scale{Role::I4, 0};
        Word is_negative{Role::I4, 0};
        Word has_non_zero_tail{Role::I4, 0};
        Word kind{Role::I4, 0};
        Word digits{Role::Span};
    };

    struct ManagedUnwind {
        ManagedThrow thrown;
    };

    const LinkedDtoFormat& graph;
    StringPool& strings;
    DateFormatValues& formats;
    CalendarValues& calendars;
    Statics& statics;
    uint64_t& fuel;
    Observer observer;

    std::vector<Buffer> buffers;                                  // 1-based buffer ids
    std::map<uint32_t, uint32_t> string_bufs;                     // StringPool id -> read-only buffer id
    std::vector<std::vector<uint32_t>> sarrays;                   // 1-based string array ids
    std::deque<BuilderSlot> builders;                             // 1-based (index + 1) pointer-stable VLB slots
    std::deque<NumberBufferSlot> num_buffers;                     // 1-based pointer-stable NumberBuffer slots
    std::map<uint32_t, DtoFormatSnapshot> dtfi_cache;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> dtfi_lazy;  // (dtfi handle, field token) -> computed pattern

    static constexpr uint32_t max_buffers = 1024;
    static constexpr uint32_t max_buffer_bytes = 262144;

    [[noreturn]] void fail(const Method& m, uint32_t il, int32_t status, const char* reason) const {
        throw ir::Error{status, m.token, il, reason, &graph.image_};
    }

    void emit(const Method& caller, const Instruction& site, const Method& callee, const char* kind) const {
        if (!observer) return;
        if (site.constraint) {
            auto call_site = site;
            call_site.il += 6u; // Point to the call/callvirt opcode following constrained.
            observer(graph.image_, caller, call_site, callee, kind);
        } else {
            observer(graph.image_, caller, site, callee, kind);
        }
    }

    static Word i4(uint32_t v) { return {Role::I4, v}; }
    static Word i8(uint64_t v) { return {Role::I8, v}; }
    static Word null_word() { return {Role::Null}; }

    static uint32_t as_u32(const Word& w, const Method& m, uint32_t il, const Image& img) {
        if (w.role == Role::I4 || w.role == Role::I8) return static_cast<uint32_t>(w.bits);
        throw ir::Error{3, m.token, il, "expected integer operand", &img};
    }
    static uint64_t as_u64(const Word& w, const Method& m, uint32_t il, const Image& img) {
        if (w.role == Role::I8 || w.role == Role::MethodTable) return w.bits;
        if (w.role == Role::I4) return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(w.bits)));
        throw ir::Error{3, m.token, il, "expected 64-bit integer operand", &img};
    }

    uint32_t alloc_buffer(std::vector<uint8_t> data, uint32_t elem_size, bool writable,
                          bool is_string = false, uint32_t pool_id = 0) {
        if (buffers.size() >= max_buffers || data.size() > max_buffer_bytes)
            throw ir::Error{7, graph.entry_.token, 0, "DateTimeOffset format buffer budget", &graph.image_};
        buffers.push_back({std::move(data), elem_size, writable, is_string, pool_id});
        return static_cast<uint32_t>(buffers.size());
    }

    uint32_t buffer_for_string(const Word& str, const Method& m, uint32_t il) {
        if (str.role != Role::String) fail(m, il, 3, "expected string operand");
        if (str.scale == 1u) {
            if (!str.id || str.id > buffers.size()) fail(m, il, 3, "invalid mutable string buffer");
            return str.id;
        }
        if (!str.id) fail(m, il, 6, "System.NullReferenceException");
        const auto it = string_bufs.find(str.id);
        if (it != string_bufs.end()) return it->second;
        const auto& text = strings.text(str.id);
        std::vector<uint8_t> raw(text.size() * 2);
        if (!text.empty()) std::memcpy(raw.data(), text.data(), raw.size());
        const auto bid = alloc_buffer(std::move(raw), 2u, false, true, str.id);
        string_bufs[str.id] = bid;
        return bid;
    }

    uint32_t materialize_string(const Word& str, const Method& m, uint32_t il) {
        if (str.role == Role::Null) return 0u;
        if (str.role != Role::String) fail(m, il, 3, "expected string value");
        if (str.scale != 1u) return str.id;
        if (!str.id || str.id > buffers.size()) fail(m, il, 3, "invalid allocated string");
        const auto& raw = buffers[str.id - 1].data;
        if (raw.size() & 1u) fail(m, il, 3, "odd string byte size");
        std::u16string text(raw.size() / 2, u'\0');
        if (!raw.empty()) std::memcpy(text.data(), raw.data(), raw.size());
        return strings.create(std::move(text));
    }

    std::u16string string_text(const Word& str, const Method& m, uint32_t il) {
        const auto id = materialize_string(str, m, il);
        return id ? strings.text(id) : std::u16string{};
    }

    uint32_t string_length(const Word& str, const Method& m, uint32_t il) {
        if (str.role != Role::String || !str.id) fail(m, il, 6, "System.NullReferenceException");
        if (str.scale == 1u) {
            if (str.id > buffers.size()) fail(m, il, 3, "invalid string buffer");
            return static_cast<uint32_t>(buffers[str.id - 1].data.size() / 2);
        }
        return static_cast<uint32_t>(strings.text(str.id).size());
    }

    uint32_t alloc_string_array(std::vector<uint32_t> items) {
        if (sarrays.size() >= 256)
            throw ir::Error{7, graph.entry_.token, 0, "DateTimeOffset format string array budget", &graph.image_};
        sarrays.push_back(std::move(items));
        return static_cast<uint32_t>(sarrays.size());
    }

    const DtoFormatSnapshot& dtfi_snapshot(uint32_t handle, bool culture) {
        if (culture || !handle) {
            const auto snap = formats.dto_snapshot(handle, true, strings, calendars);
            dtfi_cache[snap.handle] = snap;
            return dtfi_cache[snap.handle];
        }
        const auto it = dtfi_cache.find(handle);
        if (it != dtfi_cache.end()) return it->second;
        const auto snap = formats.dto_snapshot(handle, false, strings, calendars);
        dtfi_cache[snap.handle] = snap;
        return dtfi_cache[snap.handle];
    }

    uint32_t rva_buffer(uint32_t field_token, const Method& m, uint32_t il) {
        using namespace linked_dto_format_detail;
        const auto it = graph.rva_tables_.find(field_token);
        if (it == graph.rva_tables_.end()) fail(m, il, 5, "missing CoreLib static data table");
        const uint32_t scale =
            field_token == fld_count_digits ? 8u :
            field_token == fld_pow10_fraction ? 4u : 1u;
        return alloc_buffer(it->second, scale, false);
    }

    uint64_t read_mem(const Word& ptr, uint32_t width, const Method& m, uint32_t il) {
        if (ptr.role == Role::SlotRef) {
            if (!ptr.slot) fail(m, il, 3, "null slot reference");
            const auto& v = *ptr.slot;
            if (v.role == Role::I4 || v.role == Role::I8) return v.bits;
            fail(m, il, 3, "invalid scalar slot read");
        }
        if (ptr.role != Role::Pointer || !ptr.id || ptr.id > buffers.size())
            fail(m, il, 3, "invalid memory read pointer");
        const auto& buf = buffers[ptr.id - 1];
        if (ptr.bits > buf.data.size() || width > buf.data.size() - ptr.bits)
            fail(m, il, 3, "memory read out of range");
        uint64_t out = 0;
        std::memcpy(&out, buf.data.data() + ptr.bits, width);
        return out;
    }

    void write_mem(const Word& ptr, uint64_t val, uint32_t width, const Method& m, uint32_t il) {
        if (ptr.role == Role::SlotRef) {
            if (!ptr.slot) fail(m, il, 3, "null slot reference");
            *ptr.slot = width == 8u ? i8(val) : i4(static_cast<uint32_t>(val));
            return;
        }
        if (ptr.role != Role::Pointer || !ptr.id || ptr.id > buffers.size())
            fail(m, il, 3, "invalid memory write pointer");
        auto& buf = buffers[ptr.id - 1];
        if (!buf.writable) fail(m, il, 3, "write to read-only buffer");
        if (ptr.bits > buf.data.size() || width > buf.data.size() - ptr.bits)
            fail(m, il, 3, "memory write out of range");
        std::memcpy(buf.data.data() + ptr.bits, &val, width);
    }

    Word deref(const Word& w, const Method& m, uint32_t il) {
        if (w.role == Role::SlotRef) {
            if (!w.slot) fail(m, il, 3, "null slot dereference");
            return *w.slot;
        }
        return w;
    }

    Word advance_ptr(Word ptr, int64_t byte_delta, const Method& m, uint32_t il) {
        if (ptr.role != Role::Pointer || !ptr.id || ptr.id > buffers.size())
            fail(m, il, 3, "invalid pointer arithmetic");
        const auto limit = static_cast<int64_t>(buffers[ptr.id - 1].data.size());
        const auto next = static_cast<int64_t>(ptr.bits) + byte_delta;
        if (next < 0 || next > limit) fail(m, il, 3, "pointer out of bounds");
        ptr.bits = static_cast<uint64_t>(next);
        return ptr;
    }

    void ensure_dtf_init(const Method& caller, const Instruction& site, uint32_t depth) {
        if (statics.dtf_init) return;
        statics.dtf_init = true;
        const auto& cctor = linked_dto_format_detail::core_method(graph.image_, 0x060013a0u);
        emit(caller, site, cctor, "enter");
        try {
            run_frame(cctor, {}, 0, 0, depth);
        } catch (...) {
            emit(caller, site, cctor, "unwind");
            throw;
        }
        emit(caller, site, cctor, "return");
    }

    uint32_t lookup_resource(const std::u16string& key) {
        const auto it = statics.resources.find(key);
        if (it != statics.resources.end()) return it->second;
        const auto value = linked_resource(graph.image_, key);
        const auto id = strings.create(value);
        statics.resources[key] = id;
        return id;
    }

    // Execute a genuine runtime/VM/SIMD service boundary and emit its "service" trace event.
    Word run_service(const Method& caller, const Instruction& site, const Method& svc,
                     const std::vector<Word>& args, uint32_t type_arg, uint32_t method_arg) {
        using namespace linked_dto_format_detail;
        emit(caller, site, svc, "service");
        switch (svc.token) {
        case 0x060006ebu: { // Object::GetType
            const auto& obj = args.at(0);
            if (obj.role == Role::CultureInfo) return {Role::Type, 0, tok_culture_info};
            if (obj.role == Role::DateTimeFormatInfo) return {Role::Type, 0, tok_dtfi};
            if (obj.role == Role::NumberFormatInfo) return {Role::Type, 0, tok_nfi};
            if (obj.role == Role::Calendar) return {Role::Type, 0, tok_gregorian};
            if (obj.role == Role::BufferArray) return {Role::Type, 0, obj.scale == 2u ? tok_char : tok_byte, 0, 1u};
            if (obj.role == Role::String) return {Role::Type, 0, tok_string};
            fail(caller, site.il, 5, "unsupported GetType receiver in DateTimeOffset format");
        }
        case 0x060006ecu: { // Object::MemberwiseClone (Array::Clone)
            const auto& obj = args.at(0);
            if (obj.role != Role::StringArray || !obj.id || obj.id > sarrays.size())
                fail(caller, site.il, 3, "invalid array clone receiver");
            auto copy = sarrays[obj.id - 1];
            return {Role::StringArray, 0, alloc_string_array(std::move(copy)),
                    static_cast<uint32_t>(sarrays.back().size())};
        }
        case 0x06000965u: { // String::FastAllocateString(MethodTable*, IntPtr)
            const auto len = as_u64(args.at(1), caller, site.il, graph.image_);
            if (len > 65536u) fail(caller, site.il, 7, "allocated string length limit");
            const auto bid = alloc_buffer(std::vector<uint8_t>(static_cast<size_t>(len) * 2, 0), 2u, true, true);
            return {Role::String, 0, bid, static_cast<uint32_t>(len), 1u};
        }
        case 0x060009aeu: { // String::.ctor(ReadOnlySpan<Char>)
            const auto& sp = args.at(0);
            if (sp.role != Role::Span) fail(caller, site.il, 3, "invalid span for String..ctor");
            if (!sp.count) return {Role::String, 0, strings.symbol(u"")};
            if (!sp.id || sp.id > buffers.size()) fail(caller, site.il, 3, "invalid span buffer");
            const auto& buf = buffers[sp.id - 1];
            const size_t bytes_needed = static_cast<size_t>(sp.count) * 2u;
            if (sp.bits > buf.data.size() || bytes_needed > buf.data.size() - sp.bits)
                fail(caller, site.il, 3, "span out of bounds for String..ctor");
            std::u16string text(sp.count, u'\0');
            std::memcpy(text.data(), buf.data.data() + sp.bits, bytes_needed);
            return {Role::String, 0, strings.create(std::move(text))};
        }
        case 0x06001310u: { // FormatException::.ctor(String)
            const auto msg = materialize_string(args.at(0), caller, site.il);
            return {Role::Exception, 0, msg, 0, 0};
        }
        case 0x06001eabu: { // SpanHelpers::Memmove(ref byte dst, ref byte src, nuint len)
            const auto& dst = args.at(0);
            const auto& src = args.at(1);
            const auto len = as_u64(args.at(2), caller, site.il, graph.image_);
            if (!len) return {};
            if (dst.role != Role::Pointer || src.role != Role::Pointer ||
                !dst.id || dst.id > buffers.size() || !src.id || src.id > buffers.size())
                fail(caller, site.il, 3, "invalid memmove pointer");
            auto& dbuf = buffers[dst.id - 1];
            const auto& sbuf = buffers[src.id - 1];
            if (!dbuf.writable) fail(caller, site.il, 3, "memmove into read-only buffer");
            if (dst.bits > dbuf.data.size() || len > dbuf.data.size() - dst.bits ||
                src.bits > sbuf.data.size() || len > sbuf.data.size() - src.bits)
                fail(caller, site.il, 3, "memmove out of bounds");
            std::memmove(dbuf.data.data() + dst.bits, sbuf.data.data() + src.bits, static_cast<size_t>(len));
            return {};
        }
        case 0x06001f56u: { // SR::GetResourceString(String)
            const auto key = string_text(args.at(0), caller, site.il);
            return {Role::String, 0, lookup_resource(key)};
        }
        case 0x06001f57u: case 0x06001f58u: { // SR::Format(String, Object[, Object])
            const auto fmt = string_text(args.at(0), caller, site.il);
            std::vector<std::u16string> parts;
            for (size_t k = 1; k < args.size(); ++k) {
                const auto& a = args[k];
                if (a.role == Role::String) parts.push_back(string_text(a, caller, site.il));
                else if (a.role == Role::Null) parts.push_back(u"");
                else if (a.role == Role::Box && a.id == tok_char)
                    parts.push_back(std::u16string(1, static_cast<char16_t>(a.bits)));
                else fail(caller, site.il, 5, "unsupported SR.Format argument");
            }
            return {Role::String, 0, strings.create(format_sr_string(fmt, parts))};
        }
        case 0x06003a16u: { // SharedArrayPool<T>::Rent(int minimumLength)
            const auto& pool = args.at(0);
            const auto req = static_cast<int32_t>(as_u32(args.at(1), caller, site.il, graph.image_));
            if (req < 0) fail(caller, site.il, 5, "negative ArrayPool rent length");
            const uint32_t esize = pool.id ? pool.id : (elem_size_of(type_arg) ? elem_size_of(type_arg) : 2u);
            uint32_t cap = 16u;
            while (cap < static_cast<uint32_t>(req) && cap < 65536u) cap <<= 1u;
            if (cap < static_cast<uint32_t>(req)) cap = static_cast<uint32_t>(req);
            const auto bid = alloc_buffer(std::vector<uint8_t>(static_cast<size_t>(cap) * esize, 0), esize, true);
            return {Role::BufferArray, 0, bid, cap, esize};
        }
        case 0x06003a17u: // SharedArrayPool<T>::Return(T[], bool)
            return {};
        case 0x06004c31u: { // Utf16Utility::GetPointerToFirstInvalidChar
            const auto& in_ptr = args.at(0);
            const auto len = static_cast<int32_t>(as_u32(args.at(1), caller, site.il, graph.image_));
            if (len < 0) fail(caller, site.il, 3, "negative UTF-16 input length");
            int64_t utf8_adj = 0;
            int32_t scalar_adj = 0;
            int32_t pos = 0;
            if (len > 0) {
                if (in_ptr.role != Role::Pointer || !in_ptr.id || in_ptr.id > buffers.size())
                    fail(caller, site.il, 3, "invalid UTF-16 input pointer");
                const auto& buf = buffers[in_ptr.id - 1];
                if (in_ptr.bits > buf.data.size() || static_cast<size_t>(len) * 2u > buf.data.size() - in_ptr.bits)
                    fail(caller, site.il, 3, "UTF-16 input out of bounds");
                while (pos < len) {
                    uint16_t c = 0;
                    std::memcpy(&c, buf.data.data() + in_ptr.bits + static_cast<size_t>(pos) * 2u, 2);
                    if (c <= 0x7fu) {
                        ++pos;
                    } else if (c <= 0x7ffu) {
                        utf8_adj += 1;
                        ++pos;
                    } else if (c >= 0xd800u && c <= 0xdbffu) {
                        if (pos + 1 >= len) break;
                        uint16_t low = 0;
                        std::memcpy(&low, buf.data.data() + in_ptr.bits + static_cast<size_t>(pos + 1) * 2u, 2);
                        if (low < 0xdc00u || low > 0xdfffu) break;
                        utf8_adj += 2;
                        scalar_adj -= 1;
                        pos += 2;
                    } else if (c >= 0xdc00u && c <= 0xdfffu) {
                        break;
                    } else {
                        utf8_adj += 2;
                        ++pos;
                    }
                }
            }
            write_mem(args.at(2), static_cast<uint64_t>(utf8_adj), 8u, caller, site.il);
            write_mem(args.at(3), static_cast<uint32_t>(scalar_adj), 4u, caller, site.il);
            return pos == 0 && in_ptr.role == Role::Null ? in_ptr :
                   advance_ptr(in_ptr, static_cast<int64_t>(pos) * 2, caller, site.il);
        }
        case 0x06004c78u: { // Utf8Utility::TranscodeToUtf8
            const auto& in_ptr = args.at(0);
            const auto in_len = static_cast<int32_t>(as_u32(args.at(1), caller, site.il, graph.image_));
            const auto& out_ptr = args.at(2);
            const auto out_len = static_cast<int32_t>(as_u32(args.at(3), caller, site.il, graph.image_));
            if (in_len < 0 || out_len < 0) fail(caller, site.il, 3, "negative UTF-8 transcode length");
            int32_t ipos = 0;
            int32_t opos = 0;
            uint32_t status = 0; // OperationStatus.Done
            if (in_len > 0) {
                if (in_ptr.role != Role::Pointer || !in_ptr.id || in_ptr.id > buffers.size())
                    fail(caller, site.il, 3, "invalid transcode source pointer");
                if (out_len > 0 && (out_ptr.role != Role::Pointer || !out_ptr.id || out_ptr.id > buffers.size()))
                    fail(caller, site.il, 3, "invalid transcode destination pointer");
                const auto& sbuf = buffers[in_ptr.id - 1];
                if (in_ptr.bits > sbuf.data.size() || static_cast<size_t>(in_len) * 2u > sbuf.data.size() - in_ptr.bits)
                    fail(caller, site.il, 3, "transcode source out of bounds");
                Buffer* dbuf = out_len > 0 ? &buffers[out_ptr.id - 1] : nullptr;
                if (dbuf) {
                    if (!dbuf->writable) fail(caller, site.il, 3, "transcode destination read-only");
                    if (out_ptr.bits > dbuf->data.size() ||
                        static_cast<size_t>(out_len) > dbuf->data.size() - out_ptr.bits)
                        fail(caller, site.il, 3, "transcode destination out of bounds");
                }
                while (ipos < in_len) {
                    uint16_t c = 0;
                    std::memcpy(&c, sbuf.data.data() + in_ptr.bits + static_cast<size_t>(ipos) * 2u, 2);
                    if (c <= 0x7fu) {
                        if (opos + 1 > out_len) { status = 1; break; }
                        dbuf->data[out_ptr.bits + static_cast<size_t>(opos++)] = static_cast<uint8_t>(c);
                        ++ipos;
                    } else if (c <= 0x7ffu) {
                        if (opos + 2 > out_len) { status = 1; break; }
                        dbuf->data[out_ptr.bits + static_cast<size_t>(opos++)] = static_cast<uint8_t>(0xc0u | (c >> 6));
                        dbuf->data[out_ptr.bits + static_cast<size_t>(opos++)] = static_cast<uint8_t>(0x80u | (c & 0x3fu));
                        ++ipos;
                    } else if (c >= 0xd800u && c <= 0xdbffu) {
                        if (ipos + 1 >= in_len) { status = 2; break; }
                        uint16_t low = 0;
                        std::memcpy(&low, sbuf.data.data() + in_ptr.bits + static_cast<size_t>(ipos + 1) * 2u, 2);
                        if (low < 0xdc00u || low > 0xdfffu) { status = 3; break; }
                        if (opos + 4 > out_len) { status = 1; break; }
                        const uint32_t cp = 0x10000u + ((uint32_t{c - 0xd800u} << 10) | (low - 0xdc00u));
                        dbuf->data[out_ptr.bits + static_cast<size_t>(opos++)] = static_cast<uint8_t>(0xf0u | (cp >> 18));
                        dbuf->data[out_ptr.bits + static_cast<size_t>(opos++)] = static_cast<uint8_t>(0x80u | ((cp >> 12) & 0x3fu));
                        dbuf->data[out_ptr.bits + static_cast<size_t>(opos++)] = static_cast<uint8_t>(0x80u | ((cp >> 6) & 0x3fu));
                        dbuf->data[out_ptr.bits + static_cast<size_t>(opos++)] = static_cast<uint8_t>(0x80u | (cp & 0x3fu));
                        ipos += 2;
                    } else if (c >= 0xdc00u && c <= 0xdfffu) {
                        status = 3;
                        break;
                    } else {
                        if (opos + 3 > out_len) { status = 1; break; }
                        dbuf->data[out_ptr.bits + static_cast<size_t>(opos++)] = static_cast<uint8_t>(0xe0u | (c >> 12));
                        dbuf->data[out_ptr.bits + static_cast<size_t>(opos++)] = static_cast<uint8_t>(0x80u | ((c >> 6) & 0x3fu));
                        dbuf->data[out_ptr.bits + static_cast<size_t>(opos++)] = static_cast<uint8_t>(0x80u | (c & 0x3fu));
                        ++ipos;
                    }
                }
            }
            const Word in_rem = ipos == 0 ? in_ptr : advance_ptr(in_ptr, static_cast<int64_t>(ipos) * 2, caller, site.il);
            const Word out_rem = opos == 0 ? out_ptr : advance_ptr(out_ptr, opos, caller, site.il);
            if (args.at(4).role != Role::SlotRef || !args.at(4).slot ||
                args.at(5).role != Role::SlotRef || !args.at(5).slot)
                fail(caller, site.il, 3, "invalid transcode out pointer slot");
            *args.at(4).slot = in_rem;
            *args.at(5).slot = out_rem;
            return i4(status);
        }
        case 0x06006c15u: // X86Base::get_IsSupported
        case 0x06007833u: // Lzcnt::get_IsSupported
        case 0x06008134u: // RuntimeHelpers::IsReferenceOrContainsReferences (Char/Byte/Int32/Int64 -> false)
            return i4(0);
        case 0x06007ba9u: { // MemoryMarshal::GetArrayDataReference<T>(T[])
            const auto& arr = args.at(0);
            if (arr.role != Role::BufferArray || !arr.id || arr.id > buffers.size())
                fail(caller, site.il, 3, "invalid array for GetArrayDataReference");
            return {Role::Pointer, 0, arr.id, 0, arr.scale};
        }
        case 0x0600835fu: // Unsafe::AsPointer<T>(ref T) -> void*
        case 0x06008380u: // Unsafe::AsRef<T>(in T)
            return args.at(0);
        case 0x0600812fu: { // RuntimeHelpers::CreateSpan<T>(RuntimeFieldHandle)
            const auto& fh = args.at(0);
            if (fh.role != Role::FieldHandle) fail(caller, site.il, 3, "invalid CreateSpan field handle");
            const auto bid = rva_buffer(fh.id, caller, site.il);
            const auto& buf = buffers[bid - 1];
            const auto cnt = static_cast<uint32_t>(buf.data.size() / buf.elem_size);
            return {Role::Span, 0, bid, cnt, buf.elem_size};
        }
        case 0x06008362u: { // Unsafe::As<TFrom, TTo>(ref TFrom) -> ref TTo
            auto p = args.at(0);
            if (p.role == Role::Pointer) {
                if (site.operand == 0x2b000055u) p.scale = 1u; // As<T, byte>
                else if (site.operand == 0x2b0004b9u) p.scale = 2u; // As<T, char>
            }
            return p;
        }
        case 0x06008363u: case 0x06008364u: case 0x06008366u: { // Unsafe::Add
            const auto& p = args.at(0);
            const uint32_t step = svc.token == 0x06008366u ? 1u :
                                  (p.scale ? p.scale : (elem_size_of(method_arg) ? elem_size_of(method_arg) : 2u));
            const int64_t delta = svc.token == 0x06008363u
                ? static_cast<int64_t>(static_cast<int32_t>(as_u32(args.at(1), caller, site.il, graph.image_)))
                : static_cast<int64_t>(as_u64(args.at(1), caller, site.il, graph.image_));
            return advance_ptr(p, delta * static_cast<int64_t>(step), caller, site.il);
        }
        case 0x06008368u: { // Unsafe::AreSame
            const auto& a = args.at(0);
            const auto& b = args.at(1);
            if (a.role == Role::Pointer && b.role == Role::Pointer)
                return i4(a.id == b.id && a.bits == b.bits ? 1u : 0u);
            if (a.role == Role::Null && b.role == Role::Null) return i4(1u);
            return i4(0u);
        }
        case 0x06008369u: { // Unsafe::BitCast<TFrom, TTo>
            auto v = args.at(0);
            if (v.role == Role::Span) {
                const uint32_t new_scale =
                    site.operand == 0x2b000291u ? 1u :
                    site.operand == 0x2b000292u ? 2u :
                    site.operand == 0x2b0002c2u ? (elem_size_of(method_arg) ? elem_size_of(method_arg) : 1u) :
                    (elem_size_of(method_arg) ? elem_size_of(method_arg) : 2u);
                if (v.scale != new_scale) {
                    const size_t total = static_cast<size_t>(v.count) * v.scale;
                    if (total % new_scale != 0) fail(caller, site.il, 3, "mismatched BitCast span size");
                    v.count = static_cast<uint32_t>(total / new_scale);
                    v.scale = new_scale;
                }
            }
            return v;
        }
        case 0x0600836fu: { // Unsafe::CopyBlockUnaligned(ref byte dst, ref byte src, uint byteCount)
            const auto& dst = args.at(0);
            const auto& src = args.at(1);
            const auto len = as_u32(args.at(2), caller, site.il, graph.image_);
            if (!len) return {};
            if (dst.role != Role::Pointer || src.role != Role::Pointer ||
                !dst.id || dst.id > buffers.size() || !src.id || src.id > buffers.size())
                fail(caller, site.il, 3, "invalid CopyBlockUnaligned pointer");
            auto& dbuf = buffers[dst.id - 1];
            const auto& sbuf = buffers[src.id - 1];
            if (!dbuf.writable) fail(caller, site.il, 3, "CopyBlockUnaligned into read-only buffer");
            if (dst.bits > dbuf.data.size() || len > dbuf.data.size() - dst.bits ||
                src.bits > sbuf.data.size() || len > sbuf.data.size() - src.bits)
                fail(caller, site.il, 3, "CopyBlockUnaligned out of bounds");
            std::memmove(dbuf.data.data() + dst.bits, sbuf.data.data() + src.bits, len);
            return {};
        }
        case 0x060005e0u: // GC::KeepAlive
            return {};
        default:
            fail(caller, site.il, 5, "unsupported DateTimeOffset format runtime service");
        }
    }

    // Resolve runtime call target + callee generic context (callee_type_arg, callee_method_arg).
    uint32_t resolve_call(const Method& caller, const Instruction& ins, const std::vector<Word>& args,
                          uint32_t type_arg, uint32_t method_arg,
                          uint32_t& callee_t, uint32_t& callee_m) {
        using namespace linked_dto_format_detail;
        callee_t = 0;
        callee_m = 0;
        const uint32_t op = ins.operand;
        // Constrained / virtual dispatches:
        if (op == 0x060006efu) { // Object::ToString
            if (ins.constraint == tok_dto) return 0x060011acu;
            if (ins.constraint == 0x1b00000bu) { callee_t = tok_char; return 0x06001ce8u; }
            if (ins.constraint == 0x1b000006u) { callee_t = tok_char; return 0x06001e8au; }
            fail(caller, ins.il, 5, "unsupported Object.ToString constraint");
        }
        if (op == 0x060015a6u) { // IFormatProvider::GetFormat(Type)
            if (args.at(0).role == Role::CultureInfo) return 0x0600350au;
            if (args.at(0).role == Role::DateTimeFormatInfo) return 0x0600354cu;
            fail(caller, ins.il, 5, "unsupported IFormatProvider receiver");
        }
        if (op == 0x060032e3u) return 0x06003620u;
        if (op == 0x060032f5u) return 0x06003625u;
        if (op == 0x060032f6u) return 0x06003626u;
        if (op == 0x060032fcu) return 0x0600362au;
        if (op == 0x06003301u) return 0x0600362cu;
        if (op == 0x0600330au) return 0x0600362eu;
        if (op == 0x06000acdu) return 0x06000880u;
        if (op == 0x06000b0du) return 0x060008c0u;
        if (op == 0x060049f7u) return 0x06004bcdu;
        if (op == 0x060049ffu) return 0x06004bd3u;
        if (op == 0x060049fbu) return 0x06004bf3u;
        if (op == 0x06004a29u) return 0x06004bcfu;
        if (op == 0x06004a2eu) return 0x06004bd6u;

        // Open generic propagation helper:
        const uint32_t current_tchar = method_arg ? method_arg : type_arg;

        switch (op) {
        // MemberRefs
        case 0x0a000009u: callee_t = tok_char; return 0x06001e76u;
        case 0x0a00000cu: callee_t = tok_char; return 0x06001e8cu;
        case 0x0a000010u: callee_t = tok_byte; return 0x06001e76u;
        case 0x0a000011u: callee_t = tok_char; return 0x06001cdau;
        case 0x0a00003cu: callee_t = tok_char; return 0x06001cd9u;
        case 0x0a000056u: callee_t = tok_byte; return 0x06001cd6u;
        case 0x0a000067u: callee_t = tok_int32; return 0x06001cd9u;
        case 0x0a00007eu: callee_t = current_tchar; return 0x06001e8cu;
        case 0x0a00007fu: callee_t = current_tchar; return 0x06001e89u;
        case 0x0a0000b9u: callee_t = tok_byte; return 0x06001e7au;
        case 0x0a0000bau: callee_t = tok_byte; return 0x06001e79u;
        case 0x0a0000fau: case 0x0a000157u: return 0x06002a7fu;
        case 0x0a000128u: callee_t = tok_char; return 0x06001cdbu;
        case 0x0a000130u: callee_t = tok_int32; return 0x06001e76u;
        case 0x0a000133u: callee_t = tok_char; return 0x06001e78u;
        case 0x0a000135u: return current_tchar == tok_byte ? 0x06000dbfu : 0x06000e96u;
        case 0x0a0001f0u: callee_t = tok_char; return 0x06001cd7u;
        case 0x0a0001f5u: callee_t = tok_char; return 0x06001cd8u;
        case 0x0a000248u: callee_t = tok_byte; return 0x06001cdfu;
        case 0x0a000275u: callee_t = tok_byte; return 0x06001cd9u;
        case 0x0a00042eu: callee_t = current_tchar; return 0x0600a4e5u;
        case 0x0a00042fu: callee_t = current_tchar; return 0x0600a4e9u;
        case 0x0a000430u: callee_t = current_tchar; return 0x06001cd6u;
        case 0x0a000431u: callee_t = current_tchar; return 0x0600a4e6u;
        case 0x0a000432u: return current_tchar == tok_byte ? 0x06000e06u : 0x06000ed1u;
        case 0x0a000433u: callee_t = current_tchar; return 0x0600a4e2u;
        case 0x0a000434u: callee_t = current_tchar; return 0x0600a4e4u;
        case 0x0a000435u: callee_t = current_tchar; return 0x0600a4e3u;
        case 0x0a000436u: return current_tchar == tok_byte ? 0x06000e07u : 0x06000ed2u;
        case 0x0a000437u: callee_t = current_tchar; return 0x06001e76u;
        case 0x0a000438u: callee_t = tok_char; return 0x0600a4e0u;
        case 0x0a000439u: callee_t = tok_char; return 0x0600a4ecu;
        case 0x0a00043au: callee_t = tok_char; return 0x0600a4eeu;
        case 0x0a00043bu: callee_t = current_tchar; return 0x0600a4e0u;
        case 0x0a00043cu: callee_t = current_tchar; return 0x0600a4ecu;
        case 0x0a00043du: callee_t = current_tchar; return 0x0600a4edu;
        case 0x0a00043eu: callee_t = current_tchar; return 0x0600a4eeu;
        case 0x0a00043fu: callee_t = current_tchar; return 0x06001e7au;
        case 0x0a000443u: callee_t = current_tchar; return 0x06001cdau;
        case 0x0a000444u: callee_t = current_tchar; return 0x06001cd9u;
        case 0x0a000763u: callee_t = type_arg; return 0x06001e7au;
        case 0x0a000764u: callee_t = type_arg; return 0x06001e78u;
        case 0x0a000765u: callee_t = type_arg; return 0x06001e86u;
        case 0x0a000766u: callee_t = type_arg; return 0x06001e87u;
        case 0x0a0007a7u: callee_t = type_arg; return 0x06001cdau;
        case 0x0a0007bfu: return current_tchar == tok_byte ? 0x06000e08u : 0x06000ed3u;
        case 0x0a000812u: callee_t = tok_byte; return 0x06001e7bu;
        case 0x0a000819u: callee_t = type_arg; return 0x06001cd8u;
        case 0x0a00081au: callee_t = type_arg; return 0x06001ce5u;
        case 0x0a000820u: callee_t = type_arg; return 0x06001cd4u;
        case 0x0a000826u: callee_t = type_arg; return 0x06001cd9u;
        case 0x0a000952u: callee_t = type_arg; return 0x06001e74u;
        case 0x0a000957u: callee_t = type_arg; return 0x06001e79u;
        case 0x0a000f8bu: callee_t = type_arg; return 0x06001e89u;
        case 0x0a0010cfu: callee_t = type_arg; return 0x06003a17u;
        case 0x0a001230u: callee_t = tok_byte; return 0x06001e8du;
        case 0x0a001244u: callee_t = tok_int64; return 0x06001cd9u;
        case 0x0a001567u: callee_t = tok_byte; return 0x06001e78u;
        case 0x0a0019d5u: callee_t = tok_byte; return 0x06001cd8u;
        case 0x0a001b04u: callee_t = type_arg; return 0x06001e7fu;
        case 0x0a001f67u: callee_t = type_arg; return 0x06001e8cu;
        case 0x0a001f6eu: callee_t = type_arg; return 0x06001e8bu;
        case 0x0a002083u: callee_t = type_arg; return 0x0600a4efu;
        case 0x0a002084u: callee_t = type_arg; return 0x0600a4ebu;
        case 0x0a002085u: callee_t = type_arg; return 0x0600a4e7u;
        case 0x0a002086u: callee_t = type_arg; return 0x0600a4eau;
        case 0x0a002087u: callee_t = type_arg; return 0x060039d8u;
        case 0x0a002089u: callee_t = type_arg; return 0x06003a16u;

        // MethodSpecs
        case 0x2b000006u: callee_m = tok_char; return 0x06007bafu;
        case 0x2b00002fu: callee_m = tok_byte; return 0x06008366u;
        case 0x2b000055u: callee_m = tok_byte; return 0x06008362u;
        case 0x2b000092u: callee_m = method_arg; return 0x06008134u;
        case 0x2b0000a2u: callee_m = tok_byte; return 0x06007baeu;
        case 0x2b00015au: callee_m = tok_byte; return 0x06007bafu;
        case 0x2b0001a8u: callee_m = type_arg; return 0x060002bcu;
        case 0x2b0001beu: callee_m = tok_string; return 0x06008170u;
        case 0x2b0001bfu: callee_m = tok_char; return 0x06008364u;
        case 0x2b0001c0u: callee_m = tok_char; return 0x06008363u;
        case 0x2b0001c4u: callee_m = tok_char; return 0x0600036bu;
        case 0x2b000246u: callee_m = method_arg; return 0x06000df2u;
        case 0x2b000247u: callee_m = tok_byte; return 0x060016d1u;
        case 0x2b00026au: callee_m = tok_char; return 0x06001390u;
        case 0x2b00026bu: callee_m = tok_byte; return 0x06001390u;
        case 0x2b00027du:
            if (current_tchar == tok_byte) { callee_m = tok_int32; return 0x06000dd6u; }
            callee_t = tok_char; callee_m = tok_int32; return 0x0600327eu;
        case 0x2b00027eu: callee_m = current_tchar; return 0x06007baeu;
        case 0x2b00027fu: callee_m = current_tchar; return 0x06001b08u;
        case 0x2b000280u: callee_m = current_tchar; return 0x06001b09u;
        case 0x2b000281u: callee_m = current_tchar; return 0x06001b0cu;
        case 0x2b000282u: callee_m = current_tchar; return 0x06001387u;
        case 0x2b000283u: callee_m = current_tchar; return 0x06001388u;
        case 0x2b000284u: callee_m = current_tchar; return 0x0600137eu;
        case 0x2b000285u: callee_m = current_tchar; return 0x06001389u;
        case 0x2b000286u: callee_m = current_tchar; return 0x0600356du;
        case 0x2b000287u: callee_m = current_tchar; return 0x06003550u;
        case 0x2b000289u: callee_m = current_tchar; return 0x0600138au;
        case 0x2b00028au: callee_m = current_tchar; return 0x0600138bu;
        case 0x2b00028bu: callee_m = current_tchar; return 0x0600357bu;
        case 0x2b00028cu: callee_m = current_tchar; return 0x0600355cu;
        case 0x2b00028du: callee_m = current_tchar; return 0x06001383u;
        case 0x2b00028eu: callee_m = current_tchar; return 0x06001386u;
        case 0x2b00028fu: callee_m = current_tchar; return 0x06007babu;
        case 0x2b000290u: callee_m = current_tchar; return 0x06008369u;
        case 0x2b000291u: callee_m = tok_byte; return 0x06008369u;
        case 0x2b000292u: callee_m = tok_char; return 0x06008369u;
        case 0x2b000293u: callee_m = tok_char; return 0x0600139au;
        case 0x2b000294u: callee_m = tok_char; return 0x0600139du;
        case 0x2b000295u: callee_m = tok_char; return 0x06001399u;
        case 0x2b000296u: callee_m = tok_char; return 0x0600139cu;
        case 0x2b000297u: callee_m = tok_char; return 0x0600139bu;
        case 0x2b000298u: callee_m = tok_char; return 0x06001386u;
        case 0x2b000299u: callee_m = current_tchar; return 0x06001390u;
        case 0x2b00029au: callee_m = current_tchar; return 0x0600139au;
        case 0x2b00029bu: callee_m = current_tchar; return 0x0600139du;
        case 0x2b00029cu: callee_m = current_tchar; return 0x06001399u;
        case 0x2b00029du: callee_m = current_tchar; return 0x0600139cu;
        case 0x2b00029eu: callee_m = current_tchar; return 0x0600139bu;
        case 0x2b00029fu: callee_m = current_tchar; return 0x06007bafu;
        case 0x2b0002a0u: callee_m = current_tchar; return 0x06008368u;
        case 0x2b0002a1u: callee_m = current_tchar; return 0x06001b0au;
        case 0x2b0002c2u: callee_m = current_tchar; return 0x06008369u;
        case 0x2b0002eau: callee_m = tok_char; return 0x06001af2u;
        case 0x2b0002ebu: callee_m = tok_byte; return 0x06001af2u;
        case 0x2b00032cu: callee_m = type_arg; return 0x06007ba9u;
        case 0x2b00042fu: callee_m = tok_char; return 0x06007bacu;
        case 0x2b000433u: callee_m = current_tchar; return 0x06001b5cu;
        case 0x2b000434u: callee_m = tok_byte; return 0x06001b0cu;
        case 0x2b000441u: callee_m = current_tchar; return 0x06001b11u;
        case 0x2b000442u: callee_m = current_tchar; return 0x06001b74u;
        case 0x2b00044cu: callee_m = tok_char; return 0x06001b0cu;
        case 0x2b000451u: callee_m = tok_char; return 0x06001b0bu;
        case 0x2b000452u: callee_m = current_tchar; return 0x06001b0bu;
        case 0x2b000497u: callee_m = current_tchar; return 0x06001b12u;
        case 0x2b00049fu: callee_m = tok_int32; return 0x0600812fu;
        case 0x2b0004a5u: callee_m = tok_byte; return 0x0600835fu;
        case 0x2b0004b3u: callee_m = type_arg; return 0x06008364u;
        case 0x2b0004b4u: callee_m = type_arg; return 0x06008134u;
        case 0x2b0004b5u: callee_m = type_arg; return 0x06008380u;
        case 0x2b0004b7u: callee_m = type_arg; return 0x0600036bu;
        case 0x2b0004b9u: callee_m = type_arg; return 0x06008362u;
        case 0x2b000837u: callee_m = method_arg; return 0x06000ebeu;
        case 0x2b000838u: callee_m = type_arg; return 0x060016d1u;
        case 0x2b0009f2u: callee_m = tok_int64; return 0x0600812fu;
        default: break;
        }

        if (op >> 24 == 6u) return op;
        fail(caller, ins.il, 5, "unsupported call in DateTimeOffset formatting graph");
    }

    Word load_utf8_cache(const Word& owner, uint32_t string_id,
                         std::map<std::pair<uint32_t, uint32_t>, std::vector<uint8_t>>& cache) {
        const auto it = cache.find({owner.id, string_id});
        if (it == cache.end()) return null_word();
        const auto bid = alloc_buffer(it->second, 1u, false);
        return {Role::BufferArray, 0, bid, static_cast<uint32_t>(it->second.size()), 1u};
    }

    void store_utf8_cache(const Word& owner, uint32_t string_id, const Word& value,
                          std::map<std::pair<uint32_t, uint32_t>, std::vector<uint8_t>>& cache,
                          const Method& m, uint32_t il) {
        if (value.role != Role::BufferArray || !value.id || value.id > buffers.size())
            fail(m, il, 3, "invalid byte[] for UTF-8 DateTimeFormatInfo cache");
        cache[{owner.id, string_id}] = buffers[value.id - 1].data;
    }

    Word load_field(const Word& raw_owner, uint32_t token, bool byref, const Method& m, uint32_t il) {
        using namespace linked_dto_format_detail;
        const Word owner = deref(raw_owner, m, il);
        switch (token) {
        case 0x04000402u: // DateTimeOffset::_dateTime (both ldfld and ldflda)
            if (owner.role != Role::DateTimeOffset) fail(m, il, 3, "expected DateTimeOffset for _dateTime");
            return {Role::DateTime, owner.bits};
        case 0x04000403u: // DateTimeOffset::_offsetMinutes (Int16 sign-extended)
            if (owner.role != Role::DateTimeOffset) fail(m, il, 3, "expected DateTimeOffset for _offsetMinutes");
            return i4(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(owner.id))));
        case 0x040003f5u: // DateTime::_dateData
            if (owner.role != Role::DateTime) fail(m, il, 3, "expected DateTime for _dateData");
            return i8(owner.bits);
        case 0x040006ecu: // TimeSpan::_ticks
            if (owner.role != Role::TimeSpan) fail(m, il, 3, "expected TimeSpan for _ticks");
            return i8(owner.bits);
        case 0x04001113u: // Rune::_value
            if (owner.role != Role::Rune) fail(m, il, 3, "expected Rune for _value");
            return i4(static_cast<uint32_t>(owner.bits));
        case 0x0a0000fbu: case 0x0a00035cu: case 0x0a000e8au: // ValueTuple::Item1
            if (owner.role != Role::Pair) fail(m, il, 3, "expected ValueTuple for Item1");
            return i4(static_cast<uint32_t>(owner.bits));
        case 0x0a0000fcu: case 0x0a00035du: case 0x0a000e8bu: // ValueTuple::Item2
            if (owner.role != Role::Pair) fail(m, il, 3, "expected ValueTuple for Item2");
            return i4(owner.id);
        case 0x04000382u: // String::_stringLength
            return i4(string_length(owner, m, il));
        case 0x04000383u: { // String::_firstChar
            const auto bid = buffer_for_string(owner, m, il);
            if (byref) return {Role::Pointer, 0, bid, 0, 2u};
            const auto& raw = buffers[bid - 1].data;
            uint16_t ch = 0;
            if (raw.size() >= 2) std::memcpy(&ch, raw.data(), 2);
            return i4(ch);
        }
        case 0x0a00081du: case 0x0a000823u: case 0x0a000788u: case 0x0a000789u: // Span/ROS::_reference
            if (owner.role != Role::Span) fail(m, il, 3, "expected Span for _reference");
            if (!owner.id) return {Role::Null};
            return {Role::Pointer, owner.bits, owner.id, 0, owner.scale};
        case 0x0a00081eu: case 0x0a000950u: // Span/ROS::_length
            if (owner.role != Role::Span) fail(m, il, 3, "expected Span for _length");
            return i4(owner.count);
        case 0x0a002080u: case 0x0a002081u: case 0x0a002082u: { // ValueListBuilder fields
            if (owner.role != Role::ValueListBuilder || !owner.id || owner.id > builders.size())
                fail(m, il, 3, "invalid ValueListBuilder receiver");
            auto& b = builders[owner.id - 1];
            Word* field = token == 0x0a002080u ? &b.array_from_pool :
                          token == 0x0a002081u ? &b.pos : &b.span;
            return byref ? Word{Role::SlotRef, 0, 0, 0, 0, field} : *field;
        }
        case 0x040005aeu: case 0x040005afu: case 0x040005b0u:
        case 0x040005b1u: case 0x040005b2u: case 0x040005b3u: { // NumberBuffer fields
            if (owner.role != Role::NumberBuffer || !owner.id || owner.id > num_buffers.size())
                fail(m, il, 3, "invalid NumberBuffer receiver");
            auto& nb = num_buffers[owner.id - 1];
            Word* field = token == 0x040005aeu ? &nb.digits_count :
                          token == 0x040005afu ? &nb.scale :
                          token == 0x040005b0u ? &nb.is_negative :
                          token == 0x040005b1u ? &nb.has_non_zero_tail :
                          token == 0x040005b2u ? &nb.kind : &nb.digits;
            return byref ? Word{Role::SlotRef, 0, 0, 0, 0, field} : *field;
        }
        case 0x04000988u: // CultureInfo::_numInfo
            if (owner.role != Role::CultureInfo) fail(m, il, 3, "expected CultureInfo");
            return {Role::NumberFormatInfo, 0, 1u};
        case 0x04000aadu: // NumberFormatInfo::_numberGroupSeparator
            if (owner.role != Role::NumberFormatInfo) fail(m, il, 3, "expected NumberFormatInfo");
            return {Role::String, 0, strings.symbol(u",")};
        case 0x040002f7u: // RuntimeTypeHandle::m_type
            if (owner.role != Role::TypeHandle) fail(m, il, 3, "expected RuntimeTypeHandle");
            return {Role::Type, 0, owner.id, 0, owner.scale};
        case 0x04000322u: // RuntimeType::m_handle
            if (owner.role != Role::Type) fail(m, il, 3, "expected RuntimeType");
            return {Role::MethodTable, static_cast<uint64_t>(owner.id) << 4, owner.id, 0, owner.scale};
        case 0x0400161eu: // TypeHandle::m_asTAddr
            if (owner.role != Role::NativeTypeHandle) fail(m, il, 3, "expected TypeHandle");
            return {Role::MethodTable, static_cast<uint64_t>(owner.id) << 4, owner.id, 0, owner.scale};
        case 0x04001607u: // MethodTable::_dwFlags (0x40000u = ValueType)
            if (owner.role != Role::MethodTable) fail(m, il, 3, "expected MethodTable");
            return i4(!owner.scale && (owner.id == tok_char || owner.id == tok_byte ||
                      owner.id == tok_int32 || owner.id == tok_int64 || owner.id == tok_dto ||
                      owner.id == tok_date_time || owner.id == tok_time_span)
                      ? 0x40000u : 0u);
        case 0x0400098cu: // CultureInfo::_isInherited
            if (owner.role != Role::CultureInfo) fail(m, il, 3, "expected CultureInfo");
            return i4(0);
        case 0x04000985u: // CultureInfo::_isReadOnly
            if (owner.role != Role::CultureInfo) fail(m, il, 3, "expected CultureInfo");
            return i4(owner.id <= 1u ? 1u : 0u);
        case 0x04000989u: { // CultureInfo::_dateTimeInfo
            if (owner.role != Role::CultureInfo) fail(m, il, 3, "expected CultureInfo");
            const auto& snap = dtfi_snapshot(owner.id, true);
            return {Role::DateTimeFormatInfo, 0, snap.handle};
        }
        case 0x040009cdu: // DateTimeFormatInfo::calendar
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return {Role::Calendar, 0, dtfi_snapshot(owner.id, false).calendar_type};
        case 0x04000a38u: // GregorianCalendar::_type
            if (owner.role != Role::Calendar) fail(m, il, 3, "expected Calendar");
            return i4(owner.id);
        case 0x040008a3u: // Calendar::_currentEraValue
            if (owner.role != Role::Calendar) fail(m, il, 3, "expected Calendar");
            return i4(1u);
        case 0x040009e7u: // DateTimeFormatInfo::formatFlags
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return i4(dtfi_snapshot(owner.id, false).format_flags);
        case 0x040009c1u: // amDesignator
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return {Role::String, 0, dtfi_snapshot(owner.id, false).am_designator};
        case 0x040009c2u: // pmDesignator
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return {Role::String, 0, dtfi_snapshot(owner.id, false).pm_designator};
        case 0x040009c3u: // dateSeparator
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return {Role::String, 0, dtfi_snapshot(owner.id, false).date_separator};
        case 0x040009c6u: // timeSeparator
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return {Role::String, 0, dtfi_snapshot(owner.id, false).time_separator};
        case 0x040009c7u: // monthDayPattern
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return {Role::String, 0, dtfi_snapshot(owner.id, false).month_day};
        case 0x040009d9u: // longDatePattern
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return {Role::String, 0, dtfi_snapshot(owner.id, false).long_date};
        case 0x040009dau: // shortDatePattern
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return {Role::String, 0, dtfi_snapshot(owner.id, false).short_date};
        case 0x040009dbu: // yearMonthPattern
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return {Role::String, 0, dtfi_snapshot(owner.id, false).year_month};
        case 0x040009dcu: // longTimePattern
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return {Role::String, 0, dtfi_snapshot(owner.id, false).long_time};
        case 0x040009ddu: // shortTimePattern
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return {Role::String, 0, dtfi_snapshot(owner.id, false).short_time};
        case 0x040009c4u: // generalShortTimePattern (lazy computed by CoreLib)
        case 0x040009c5u: // generalLongTimePattern (lazy computed by CoreLib)
        case 0x040009c8u: // dateTimeOffsetPattern (lazy computed by CoreLib)
        case 0x040009d0u: { // fullDateTimePattern (explicit or lazy computed by CoreLib)
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            const auto it = dtfi_lazy.find({owner.id, token});
            if (it != dtfi_lazy.end()) return it->second ? Word{Role::String, 0, it->second} : null_word();
            if (token == 0x040009d0u) {
                const auto fp = dtfi_snapshot(owner.id, false).full_pattern;
                if (fp) return {Role::String, 0, fp};
            }
            return null_word();
        }
        case 0x040009c9u: { // amDesignatorUtf8
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return load_utf8_cache(owner, dtfi_snapshot(owner.id, false).am_designator, statics.am_utf8);
        }
        case 0x040009cau: { // pmDesignatorUtf8
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return load_utf8_cache(owner, dtfi_snapshot(owner.id, false).pm_designator, statics.pm_utf8);
        }
        case 0x040009cbu: { // timeSeparatorUtf8
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return load_utf8_cache(owner, dtfi_snapshot(owner.id, false).time_separator, statics.time_sep_utf8);
        }
        case 0x040009ccu: { // dateSeparatorUtf8
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            return load_utf8_cache(owner, dtfi_snapshot(owner.id, false).date_separator, statics.date_sep_utf8);
        }
        case 0x040009d1u: // abbreviatedDayNames
        case 0x040009d3u: // dayNames
        case 0x040009d4u: // abbreviatedMonthNames
        case 0x040009d5u: // monthNames
        case 0x040009d6u: // genitiveMonthNames
        case 0x040009d7u: // m_genitiveAbbreviatedMonthNames
        case 0x040009e3u: { // m_eraNames
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            const auto& snap = dtfi_snapshot(owner.id, false);
            const uint32_t pool_arr =
                token == 0x040009d1u ? snap.abbreviated_days :
                token == 0x040009d3u ? snap.days :
                token == 0x040009d4u ? snap.abbreviated_months :
                token == 0x040009d5u ? snap.months :
                token == 0x040009d6u ? snap.genitive_months :
                token == 0x040009d7u ? snap.genitive_abbreviated_months : snap.era_names;
            auto vec = strings.array(pool_arr);
            const auto cnt = static_cast<uint32_t>(vec.size());
            return {Role::StringArray, 0, alloc_string_array(std::move(vec)), cnt};
        }
        default:
            fail(m, il, 5, "unsupported instance field in DateTimeOffset formatting");
        }
    }

    void store_field(const Word& raw_owner, uint32_t token, const Word& value, const Method& m, uint32_t il) {
        if (token == 0x040009c9u || token == 0x040009cau || token == 0x040009cbu || token == 0x040009ccu) {
            const Word owner = deref(raw_owner, m, il);
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            const auto& snap = dtfi_snapshot(owner.id, false);
            if (token == 0x040009c9u) store_utf8_cache(owner, snap.am_designator, value, statics.am_utf8, m, il);
            else if (token == 0x040009cau) store_utf8_cache(owner, snap.pm_designator, value, statics.pm_utf8, m, il);
            else if (token == 0x040009cbu) store_utf8_cache(owner, snap.time_separator, value, statics.time_sep_utf8, m, il);
            else store_utf8_cache(owner, snap.date_separator, value, statics.date_sep_utf8, m, il);
            return;
        }
        if (token == 0x040009c4u || token == 0x040009c5u || token == 0x040009c8u || token == 0x040009d0u) {
            const Word owner = deref(raw_owner, m, il);
            if (owner.role != Role::DateTimeFormatInfo) fail(m, il, 3, "expected DateTimeFormatInfo");
            dtfi_lazy[{owner.id, token}] = materialize_string(value, m, il);
            return;
        }
        if (token == 0x0a002080u || token == 0x0a002081u || token == 0x0a002082u) {
            const Word owner = deref(raw_owner, m, il);
            if (owner.role != Role::ValueListBuilder || !owner.id || owner.id > builders.size())
                fail(m, il, 3, "invalid ValueListBuilder for store");
            auto& b = builders[owner.id - 1];
            if (token == 0x0a002080u) b.array_from_pool = value;
            else if (token == 0x0a002081u) b.pos = value;
            else b.span = value;
            return;
        }
        if (token >= 0x040005aeu && token <= 0x040005b3u) {
            const Word owner = deref(raw_owner, m, il);
            if (owner.role != Role::NumberBuffer || !owner.id || owner.id > num_buffers.size())
                fail(m, il, 3, "invalid NumberBuffer for store");
            auto& nb = num_buffers[owner.id - 1];
            if (token == 0x040005aeu) nb.digits_count = value;
            else if (token == 0x040005afu) nb.scale = value;
            else if (token == 0x040005b0u) nb.is_negative = value;
            else if (token == 0x040005b1u) nb.has_non_zero_tail = value;
            else if (token == 0x040005b2u) nb.kind = value;
            else nb.digits = value;
            return;
        }
        if (raw_owner.role != Role::SlotRef || !raw_owner.slot)
            fail(m, il, 3, "expected mutable value receiver for stfld");
        Word& target = *raw_owner.slot;
        switch (token) {
        case 0x040003f5u: target = {Role::DateTime, as_u64(value, m, il, graph.image_)}; return;
        case 0x040006ecu: target = {Role::TimeSpan, as_u64(value, m, il, graph.image_)}; return;
        case 0x04001113u: target = {Role::Rune, as_u32(value, m, il, graph.image_)}; return;
        case 0x0a0000fbu: case 0x0a00035cu: case 0x0a000e8au:
            target.role = Role::Pair;
            target.bits = as_u32(value, m, il, graph.image_);
            return;
        case 0x0a0000fcu: case 0x0a00035du: case 0x0a000e8bu:
            target.role = Role::Pair;
            target.id = as_u32(value, m, il, graph.image_);
            return;
        case 0x0a00081du: case 0x0a000823u: { // Span/ROS::_reference
            target.role = Role::Span;
            if (value.role == Role::Pointer) {
                target.id = value.id;
                target.bits = value.bits;
                if (!target.scale && value.scale) target.scale = value.scale;
            } else if (value.role == Role::SlotRef && value.slot && value.slot->role == Role::I4) {
                std::vector<uint8_t> raw(2, 0);
                const uint16_t ch = static_cast<uint16_t>(value.slot->bits);
                std::memcpy(raw.data(), &ch, 2);
                target.id = alloc_buffer(std::move(raw), 2u, false);
                target.bits = 0;
                target.scale = 2u;
            } else if (value.role == Role::Null || (value.role == Role::I8 && value.bits == 0) ||
                       (value.role == Role::I4 && value.bits == 0)) {
                target.id = 0;
                target.bits = 0;
            } else {
                fail(m, il, 3, "invalid Span _reference store");
            }
            return;
        }
        case 0x0a00081eu: case 0x0a000950u: // Span/ROS::_length
            target.role = Role::Span;
            target.count = as_u32(value, m, il, graph.image_);
            return;
        case 0x040002f7u: // RuntimeTypeHandle::m_type
            target = {Role::TypeHandle, 0, value.id, 0, value.scale};
            return;
        case 0x0400161eu: // TypeHandle::m_asTAddr
            target = {Role::NativeTypeHandle, value.bits, value.id, 0, value.scale};
            return;
        default:
            fail(m, il, 5, "unsupported field store in DateTimeOffset formatting");
        }
    }

    Word load_static(const Method& caller, const Instruction& ins, uint32_t type_arg, uint32_t method_arg,
                     uint32_t depth) {
        using namespace linked_dto_format_detail;
        switch (ins.operand) {
        case 0x04000381u: return {Role::String, 0, strings.symbol(u"")}; // String::Empty
        case 0x04000453u:
            ensure_dtf_init(caller, ins, depth);
            return {Role::DateTimeFormatInfo, 0, statics.invariant_info};
        case 0x04000454u: {
            ensure_dtf_init(caller, ins, depth);
            auto copy = statics.invariant_abbr_months;
            const auto cnt = static_cast<uint32_t>(copy.size());
            return {Role::StringArray, 0, alloc_string_array(std::move(copy)), cnt};
        }
        case 0x04000455u: {
            ensure_dtf_init(caller, ins, depth);
            auto copy = statics.invariant_abbr_days;
            const auto cnt = static_cast<uint32_t>(copy.size());
            return {Role::StringArray, 0, alloc_string_array(std::move(copy)), cnt};
        }
        case 0x04000456u: {
            ensure_dtf_init(caller, ins, depth);
            auto copy = statics.fixed_number_formats;
            const auto cnt = static_cast<uint32_t>(copy.size());
            return {Role::StringArray, 0, alloc_string_array(std::move(copy)), cnt};
        }
        case 0x040005a3u: { // Number::s_smallNumberCache
            if (statics.small_number_cache.empty()) statics.small_number_cache.assign(300, 0);
            return {Role::StringArray, 0, UINT32_MAX, 300u};
        }
        case 0x04000993u: // CultureInfo::s_InvariantCultureInfo
        case 0x04000996u: // CultureInfo::s_currentThreadCulture
            return {Role::CultureInfo, 0, 1u};
        case 0x04001161u: // UTF8Encoding::s_default
            return {Role::Encoding, 0, 1u};
        case 0x0a0010cbu: { // ArrayPool<T>::s_shared
            const uint32_t esize = elem_size_of(type_arg) ? elem_size_of(type_arg) : 2u;
            return {Role::ArrayPool, 0, esize};
        }
        case 0x0a00006du: { // EmptyArray<T>::Value
            const uint32_t esize = elem_size_of(method_arg) ? elem_size_of(method_arg) :
                                   (elem_size_of(type_arg) ? elem_size_of(type_arg) : 1u);
            const auto bid = alloc_buffer({}, esize, false);
            return {Role::BufferArray, 0, bid, 0u, esize};
        }
        default:
            fail(caller, ins.il, 5, "unsupported static field in DateTimeOffset formatting");
        }
    }

    void store_static(const Method& caller, const Instruction& ins, const Word& value) {
        switch (ins.operand) {
        case 0x04000453u:
            if (value.role != Role::DateTimeFormatInfo) fail(caller, ins.il, 3, "expected DateTimeFormatInfo");
            statics.invariant_info = value.id;
            return;
        case 0x04000454u:
            if (value.role != Role::StringArray || !value.id || value.id > sarrays.size())
                fail(caller, ins.il, 3, "expected String[] for abbr months");
            statics.invariant_abbr_months = sarrays[value.id - 1];
            return;
        case 0x04000455u:
            if (value.role != Role::StringArray || !value.id || value.id > sarrays.size())
                fail(caller, ins.il, 3, "expected String[] for abbr days");
            statics.invariant_abbr_days = sarrays[value.id - 1];
            return;
        case 0x04000456u:
            if (value.role != Role::StringArray || !value.id || value.id > sarrays.size())
                fail(caller, ins.il, 3, "expected String[] for fixedNumberFormats");
            statics.fixed_number_formats = sarrays[value.id - 1];
            return;
        default:
            fail(caller, ins.il, 5, "unsupported static field store in DateTimeOffset formatting");
        }
    }

    static bool is_truthy(const Word& w) {
        switch (w.role) {
        case Role::Void: case Role::Null: return false;
        case Role::I4: case Role::I8: return w.bits != 0;
        case Role::Pointer: return w.id != 0;
        case Role::String: case Role::BufferArray: case Role::StringArray:
        case Role::CultureInfo: case Role::DateTimeFormatInfo: case Role::NumberFormatInfo: case Role::Calendar:
        case Role::Encoding: case Role::Type: case Role::ArrayPool: case Role::Exception:
            return w.id != 0;
        default: return true;
        }
    }

    static bool equal_words(const Word& a, const Word& b, const Method& m, uint32_t il, const Image& img) {
        if ((a.role == Role::I4 || a.role == Role::I8) && (b.role == Role::I4 || b.role == Role::I8)) {
            if (a.role == Role::I4 && b.role == Role::I4)
                return static_cast<uint32_t>(a.bits) == static_cast<uint32_t>(b.bits);
            return as_u64(a, m, il, img) == as_u64(b, m, il, img);
        }
        if (a.role == Role::Pointer && b.role == Role::Pointer)
            return a.id == b.id && a.bits == b.bits;
        if (a.role == Role::Pointer && (b.role == Role::Null || ((b.role == Role::I4 || b.role == Role::I8) && b.bits == 0)))
            return a.id == 0;
        if (b.role == Role::Pointer && (a.role == Role::Null || ((a.role == Role::I4 || a.role == Role::I8) && a.bits == 0)))
            return b.id == 0;
        if (a.role == Role::Null && b.role == Role::Null) return true;
        if (a.role == Role::Null) return !is_truthy(b);
        if (b.role == Role::Null) return !is_truthy(a);
        if (a.role == b.role) return a.id == b.id && a.scale == b.scale && a.bits == b.bits;
        return false;
    }

    static int compare_signed(const Word& a, const Word& b, const Method& m, uint32_t il, const Image& img) {
        if (a.role == Role::I4 && b.role == Role::I4) {
            const auto x = static_cast<int32_t>(a.bits);
            const auto y = static_cast<int32_t>(b.bits);
            return x < y ? -1 : x > y ? 1 : 0;
        }
        const auto x = static_cast<int64_t>(as_u64(a, m, il, img));
        const auto y = static_cast<int64_t>(as_u64(b, m, il, img));
        return x < y ? -1 : x > y ? 1 : 0;
    }

    static int compare_unsigned(const Word& a, const Word& b, const Method& m, uint32_t il, const Image& img) {
        if (a.role == Role::Pointer && b.role == Role::Pointer) {
            if (a.id != b.id) throw ir::Error{3, m.token, il, "cross-buffer pointer comparison", &img};
            return a.bits < b.bits ? -1 : a.bits > b.bits ? 1 : 0;
        }
        if (a.role == Role::I4 && b.role == Role::I4) {
            const auto x = static_cast<uint32_t>(a.bits);
            const auto y = static_cast<uint32_t>(b.bits);
            return x < y ? -1 : x > y ? 1 : 0;
        }
        const auto x = as_u64(a, m, il, img);
        const auto y = as_u64(b, m, il, img);
        return x < y ? -1 : x > y ? 1 : 0;
    }

    Word run_frame(const Method& method, std::vector<Word> args, uint32_t type_arg, uint32_t method_arg,
                   uint32_t depth) {
        using namespace linked_dto_format_detail;
        if (!depth) fail(method, 0, 7, "DateTimeOffset formatting call depth limit");
        const auto fit = graph.methods_.find(method.token);
        if (fit == graph.methods_.end()) fail(method, 0, 5, "missing verified DateTimeOffset formatting body");
        const auto& fn = fit->second;

        std::vector<Word> locals(method.local_count, Word{Role::I4, 0});
        // Initialize ValueListBuilder / NumberBuffer / Rune local slots cleanly when present.
        if (method.token == 0x0600138eu || method.token == 0x06001390u) {
            const uint32_t esize = method.token == 0x0600138eu ? 2u :
                                   (elem_size_of(method_arg) ? elem_size_of(method_arg) : 2u);
            builders.push_back({null_word(), i4(0), {Role::Span, 0, 0, 0, esize}, esize});
            locals.at(1) = {Role::ValueListBuilder, 0, static_cast<uint32_t>(builders.size()), 0, esize};
        } else if (method.token == 0x06001b74u) {
            num_buffers.push_back({});
            locals.at(5) = {Role::NumberBuffer, 0, static_cast<uint32_t>(num_buffers.size())};
            const uint32_t esize = elem_size_of(method_arg) ? elem_size_of(method_arg) : 2u;
            builders.push_back({null_word(), i4(0), {Role::Span, 0, 0, 0, esize}, esize});
            locals.at(7) = {Role::ValueListBuilder, 0, static_cast<uint32_t>(builders.size()), 0, esize};
        } else if (method.token == 0x06001387u) {
            locals.at(0) = {Role::Rune, 0};
        }

        std::array<Word, 20> stack{};
        size_t top = 0;
        const auto push = [&](Word w, uint32_t il) {
            if (top >= stack.size()) fail(method, il, 3, "DateTimeOffset formatting stack overflow");
            stack[top++] = w;
        };
        const auto pop = [&](uint32_t il) -> Word {
            if (!top) fail(method, il, 3, "DateTimeOffset formatting stack underflow");
            return stack[--top];
        };

        size_t pc = 0;
        while (pc < fn.code.size()) {
            const auto& ins = fn.code[pc++];
            if (!fuel) fail(method, ins.il, 7, "DateTimeOffset formatting instruction budget");
            --fuel;
            switch (ins.op) {
            case 0x00u: break;
            case 0x02u: case 0x03u: case 0x04u: case 0x05u: case 0x0eu: case 0xfe09u:
                if (ins.operand >= args.size()) fail(method, ins.il, 3, "invalid ldarg index");
                push(args[ins.operand], ins.il);
                break;
            case 0x0fu: case 0xfe0au:
                if (ins.operand >= args.size()) fail(method, ins.il, 3, "invalid ldarga index");
                push({Role::SlotRef, 0, 0, 0, 0, &args[ins.operand]}, ins.il);
                break;
            case 0x10u: case 0xfe0bu:
                if (ins.operand >= args.size()) fail(method, ins.il, 3, "invalid starg index");
                args[ins.operand] = pop(ins.il);
                break;
            case 0x06u: case 0x07u: case 0x08u: case 0x09u: case 0x11u: case 0xfe0cu:
                if (ins.operand >= locals.size()) fail(method, ins.il, 3, "invalid ldloc index");
                push(locals[ins.operand], ins.il);
                break;
            case 0x12u: case 0xfe0du:
                if (ins.operand >= locals.size()) fail(method, ins.il, 3, "invalid ldloca index");
                push({Role::SlotRef, 0, 0, 0, 0, &locals[ins.operand]}, ins.il);
                break;
            case 0x0au: case 0x0bu: case 0x0cu: case 0x0du: case 0x13u: case 0xfe0eu:
                if (ins.operand >= locals.size()) fail(method, ins.il, 3, "invalid stloc index");
                locals[ins.operand] = pop(ins.il);
                break;
            case 0x14u: push(null_word(), ins.il); break;
            case 0x15u: case 0x16u: case 0x17u: case 0x18u: case 0x19u:
            case 0x1au: case 0x1bu: case 0x1cu: case 0x1du: case 0x1eu:
            case 0x1fu: case 0x20u:
                push(i4(ins.operand), ins.il);
                break;
            case 0x21u: push(i8(ins.wide), ins.il); break;
            case 0x25u:
                if (!top) fail(method, ins.il, 3, "dup on empty stack");
                push(stack[top - 1], ins.il);
                break;
            case 0x26u: (void)pop(ins.il); break;
            case 0x2au: return top ? pop(ins.il) : Word{Role::Void};

            // Branches
            case 0x2bu: case 0x38u: pc = ins.target; break;
            case 0x2cu: case 0x39u: if (!is_truthy(pop(ins.il))) pc = ins.target; break;
            case 0x2du: case 0x3au: if (is_truthy(pop(ins.il))) pc = ins.target; break;
            case 0x2eu: case 0x3bu: {
                const auto b = pop(ins.il), a = pop(ins.il);
                if (equal_words(a, b, method, ins.il, graph.image_)) pc = ins.target;
                break;
            }
            case 0x33u: case 0x40u: {
                const auto b = pop(ins.il), a = pop(ins.il);
                if (!equal_words(a, b, method, ins.il, graph.image_)) pc = ins.target;
                break;
            }
            case 0x2fu: case 0x3cu: {
                const auto b = pop(ins.il), a = pop(ins.il);
                if (compare_signed(a, b, method, ins.il, graph.image_) >= 0) pc = ins.target;
                break;
            }
            case 0x34u: case 0x41u: {
                const auto b = pop(ins.il), a = pop(ins.il);
                if (compare_unsigned(a, b, method, ins.il, graph.image_) >= 0) pc = ins.target;
                break;
            }
            case 0x30u: case 0x3du: {
                const auto b = pop(ins.il), a = pop(ins.il);
                if (compare_signed(a, b, method, ins.il, graph.image_) > 0) pc = ins.target;
                break;
            }
            case 0x35u: case 0x42u: {
                const auto b = pop(ins.il), a = pop(ins.il);
                if (compare_unsigned(a, b, method, ins.il, graph.image_) > 0) pc = ins.target;
                break;
            }
            case 0x31u: case 0x3eu: {
                const auto b = pop(ins.il), a = pop(ins.il);
                if (compare_signed(a, b, method, ins.il, graph.image_) <= 0) pc = ins.target;
                break;
            }
            case 0x36u: case 0x43u: {
                const auto b = pop(ins.il), a = pop(ins.il);
                if (compare_unsigned(a, b, method, ins.il, graph.image_) <= 0) pc = ins.target;
                break;
            }
            case 0x32u: case 0x3fu: {
                const auto b = pop(ins.il), a = pop(ins.il);
                if (compare_signed(a, b, method, ins.il, graph.image_) < 0) pc = ins.target;
                break;
            }
            case 0x37u: case 0x44u: {
                const auto b = pop(ins.il), a = pop(ins.il);
                if (compare_unsigned(a, b, method, ins.il, graph.image_) < 0) pc = ins.target;
                break;
            }
            case 0x45u: {
                const auto idx = as_u32(pop(ins.il), method, ins.il, graph.image_);
                if (idx < ins.targets.size()) pc = ins.targets[idx];
                break;
            }

            // Indirect loads/stores
            case 0x46u: push(i4(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(read_mem(pop(ins.il), 1u, method, ins.il))))), ins.il); break;
            case 0x47u: push(i4(static_cast<uint32_t>(read_mem(pop(ins.il), 1u, method, ins.il))), ins.il); break;
            case 0x48u: push(i4(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(read_mem(pop(ins.il), 2u, method, ins.il))))), ins.il); break;
            case 0x49u: push(i4(static_cast<uint32_t>(read_mem(pop(ins.il), 2u, method, ins.il))), ins.il); break;
            case 0x4au: case 0x4bu: push(i4(static_cast<uint32_t>(read_mem(pop(ins.il), 4u, method, ins.il))), ins.il); break;
            case 0x4cu: case 0x4du: push(i8(read_mem(pop(ins.il), 8u, method, ins.il)), ins.il); break;
            case 0x50u: {
                const auto addr = pop(ins.il);
                if (addr.role == Role::SlotRef && addr.slot) push(*addr.slot, ins.il);
                else fail(method, ins.il, 3, "invalid ldind.ref");
                break;
            }
            case 0x51u: {
                const auto v = pop(ins.il), addr = pop(ins.il);
                if (addr.role == Role::SlotRef && addr.slot) *addr.slot = v;
                else fail(method, ins.il, 3, "invalid stind.ref");
                break;
            }
            case 0x52u: { const auto v = pop(ins.il), p = pop(ins.il); write_mem(p, as_u32(v, method, ins.il, graph.image_), 1u, method, ins.il); break; }
            case 0x53u: { const auto v = pop(ins.il), p = pop(ins.il); write_mem(p, as_u32(v, method, ins.il, graph.image_), 2u, method, ins.il); break; }
            case 0x54u: { const auto v = pop(ins.il), p = pop(ins.il); write_mem(p, as_u32(v, method, ins.il, graph.image_), 4u, method, ins.il); break; }
            case 0x55u: case 0xdfu: {
                const auto v = pop(ins.il), p = pop(ins.il);
                if (v.role == Role::Pointer && p.role == Role::SlotRef && p.slot) *p.slot = v;
                else write_mem(p, as_u64(v, method, ins.il, graph.image_), 8u, method, ins.il);
                break;
            }

            // Arithmetic / Bitwise
            case 0x58u: { // add (supports pointer + offset)
                const auto b = pop(ins.il), a = pop(ins.il);
                if (a.role == Role::Pointer)
                    push(advance_ptr(a, static_cast<int64_t>(as_u64(b, method, ins.il, graph.image_)), method, ins.il), ins.il);
                else if (b.role == Role::Pointer)
                    push(advance_ptr(b, static_cast<int64_t>(as_u64(a, method, ins.il, graph.image_)), method, ins.il), ins.il);
                else if (a.role == Role::Null && as_u64(b, method, ins.il, graph.image_) == 0)
                    push(null_word(), ins.il);
                else if (a.role == Role::I4 && b.role == Role::I4)
                    push(i4(static_cast<uint32_t>(a.bits) + static_cast<uint32_t>(b.bits)), ins.il);
                else
                    push(i8(as_u64(a, method, ins.il, graph.image_) + as_u64(b, method, ins.il, graph.image_)), ins.il);
                break;
            }
            case 0x59u: { // sub (supports ptr - offset and ptr - ptr)
                const auto b = pop(ins.il), a = pop(ins.il);
                if (a.role == Role::Pointer && b.role == Role::Pointer) {
                    if (a.id != b.id) fail(method, ins.il, 3, "cross-buffer pointer subtraction");
                    push(i8(static_cast<uint64_t>(static_cast<int64_t>(a.bits) - static_cast<int64_t>(b.bits))), ins.il);
                } else if (a.role == Role::Null && b.role == Role::Null) {
                    push(i8(0), ins.il);
                } else if (a.role == Role::Pointer) {
                    push(advance_ptr(a, -static_cast<int64_t>(as_u64(b, method, ins.il, graph.image_)), method, ins.il), ins.il);
                } else if (a.role == Role::I4 && b.role == Role::I4) {
                    push(i4(static_cast<uint32_t>(a.bits) - static_cast<uint32_t>(b.bits)), ins.il);
                } else {
                    push(i8(as_u64(a, method, ins.il, graph.image_) - as_u64(b, method, ins.il, graph.image_)), ins.il);
                }
                break;
            }
            case 0x5au: case 0xd8u: case 0xd9u: { // mul / mul.ovf / mul.ovf.un
                const auto b = pop(ins.il), a = pop(ins.il);
                if (a.role == Role::I4 && b.role == Role::I4) {
                    if (ins.op == 0xd8u) {
                        const int64_t prod = static_cast<int64_t>(static_cast<int32_t>(a.bits)) *
                                             static_cast<int64_t>(static_cast<int32_t>(b.bits));
                        if (prod < INT32_MIN || prod > INT32_MAX) fail(method, ins.il, 6, "System.OverflowException");
                        push(i4(static_cast<uint32_t>(static_cast<int32_t>(prod))), ins.il);
                    } else if (ins.op == 0xd9u) {
                        const uint64_t prod = static_cast<uint64_t>(static_cast<uint32_t>(a.bits)) *
                                              static_cast<uint64_t>(static_cast<uint32_t>(b.bits));
                        if (prod > UINT32_MAX) fail(method, ins.il, 6, "System.OverflowException");
                        push(i4(static_cast<uint32_t>(prod)), ins.il);
                    } else {
                        push(i4(static_cast<uint32_t>(a.bits) * static_cast<uint32_t>(b.bits)), ins.il);
                    }
                } else {
                    push(i8(as_u64(a, method, ins.il, graph.image_) * as_u64(b, method, ins.il, graph.image_)), ins.il);
                }
                break;
            }
            case 0x5bu: { // div
                const auto b = pop(ins.il), a = pop(ins.il);
                if (a.role == Role::I4 && b.role == Role::I4) {
                    const auto y = static_cast<int32_t>(b.bits);
                    if (!y) fail(method, ins.il, 6, "System.DivideByZeroException");
                    push(i4(static_cast<uint32_t>(static_cast<int32_t>(a.bits) / y)), ins.il);
                } else {
                    const auto y = static_cast<int64_t>(as_u64(b, method, ins.il, graph.image_));
                    if (!y) fail(method, ins.il, 6, "System.DivideByZeroException");
                    push(i8(static_cast<uint64_t>(static_cast<int64_t>(as_u64(a, method, ins.il, graph.image_)) / y)), ins.il);
                }
                break;
            }
            case 0x5cu: { // div.un
                const auto b = pop(ins.il), a = pop(ins.il);
                if (a.role == Role::I4 && b.role == Role::I4) {
                    const auto y = static_cast<uint32_t>(b.bits);
                    if (!y) fail(method, ins.il, 6, "System.DivideByZeroException");
                    push(i4(static_cast<uint32_t>(a.bits) / y), ins.il);
                } else {
                    const auto y = as_u64(b, method, ins.il, graph.image_);
                    if (!y) fail(method, ins.il, 6, "System.DivideByZeroException");
                    push(i8(as_u64(a, method, ins.il, graph.image_) / y), ins.il);
                }
                break;
            }
            case 0x5du: { // rem
                const auto b = pop(ins.il), a = pop(ins.il);
                if (a.role == Role::I4 && b.role == Role::I4) {
                    const auto y = static_cast<int32_t>(b.bits);
                    if (!y) fail(method, ins.il, 6, "System.DivideByZeroException");
                    push(i4(static_cast<uint32_t>(static_cast<int32_t>(a.bits) % y)), ins.il);
                } else {
                    const auto y = static_cast<int64_t>(as_u64(b, method, ins.il, graph.image_));
                    if (!y) fail(method, ins.il, 6, "System.DivideByZeroException");
                    push(i8(static_cast<uint64_t>(static_cast<int64_t>(as_u64(a, method, ins.il, graph.image_)) % y)), ins.il);
                }
                break;
            }
            case 0x5eu: { // rem.un
                const auto b = pop(ins.il), a = pop(ins.il);
                if (a.role == Role::I4 && b.role == Role::I4) {
                    const auto y = static_cast<uint32_t>(b.bits);
                    if (!y) fail(method, ins.il, 6, "System.DivideByZeroException");
                    push(i4(static_cast<uint32_t>(a.bits) % y), ins.il);
                } else {
                    const auto y = as_u64(b, method, ins.il, graph.image_);
                    if (!y) fail(method, ins.il, 6, "System.DivideByZeroException");
                    push(i8(as_u64(a, method, ins.il, graph.image_) % y), ins.il);
                }
                break;
            }
            case 0x5fu: { // and
                const auto b = pop(ins.il), a = pop(ins.il);
                if (a.role == Role::I4 && b.role == Role::I4) push(i4(static_cast<uint32_t>(a.bits & b.bits)), ins.il);
                else push(i8(as_u64(a, method, ins.il, graph.image_) & as_u64(b, method, ins.il, graph.image_)), ins.il);
                break;
            }
            case 0x60u: { // or
                const auto b = pop(ins.il), a = pop(ins.il);
                if (a.role == Role::I4 && b.role == Role::I4) push(i4(static_cast<uint32_t>(a.bits | b.bits)), ins.il);
                else push(i8(as_u64(a, method, ins.il, graph.image_) | as_u64(b, method, ins.il, graph.image_)), ins.il);
                break;
            }
            case 0x61u: { // xor
                const auto b = pop(ins.il), a = pop(ins.il);
                if (a.role == Role::I4 && b.role == Role::I4) push(i4(static_cast<uint32_t>(a.bits ^ b.bits)), ins.il);
                else push(i8(as_u64(a, method, ins.il, graph.image_) ^ as_u64(b, method, ins.il, graph.image_)), ins.il);
                break;
            }
            case 0x62u: { // shl
                const auto s = as_u32(pop(ins.il), method, ins.il, graph.image_);
                const auto a = pop(ins.il);
                if (a.role == Role::I4) push(i4(static_cast<uint32_t>(a.bits) << (s & 31u)), ins.il);
                else push(i8(as_u64(a, method, ins.il, graph.image_) << (s & 63u)), ins.il);
                break;
            }
            case 0x63u: { // shr
                const auto s = as_u32(pop(ins.il), method, ins.il, graph.image_);
                const auto a = pop(ins.il);
                if (a.role == Role::I4) push(i4(static_cast<uint32_t>(static_cast<int32_t>(a.bits) >> (s & 31u))), ins.il);
                else push(i8(static_cast<uint64_t>(static_cast<int64_t>(as_u64(a, method, ins.il, graph.image_)) >> (s & 63u))), ins.il);
                break;
            }
            case 0x64u: { // shr.un
                const auto s = as_u32(pop(ins.il), method, ins.il, graph.image_);
                const auto a = pop(ins.il);
                if (a.role == Role::I4) push(i4(static_cast<uint32_t>(a.bits) >> (s & 31u)), ins.il);
                else push(i8(as_u64(a, method, ins.il, graph.image_) >> (s & 63u)), ins.il);
                break;
            }
            case 0x65u: { // neg
                const auto a = pop(ins.il);
                if (a.role == Role::I4) push(i4(0u - static_cast<uint32_t>(a.bits)), ins.il);
                else push(i8(0ull - as_u64(a, method, ins.il, graph.image_)), ins.il);
                break;
            }
            case 0x66u: { // not
                const auto a = pop(ins.il);
                if (a.role == Role::I4) push(i4(~static_cast<uint32_t>(a.bits)), ins.il);
                else push(i8(~as_u64(a, method, ins.il, graph.image_)), ins.il);
                break;
            }

            // Conversions
            case 0x67u: push(i4(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(as_u32(pop(ins.il), method, ins.il, graph.image_))))), ins.il); break;
            case 0x68u: push(i4(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(as_u32(pop(ins.il), method, ins.il, graph.image_))))), ins.il); break;
            case 0x69u: case 0x6du: push(i4(as_u32(pop(ins.il), method, ins.il, graph.image_)), ins.il); break;
            case 0x6au: {
                const auto v = pop(ins.il);
                push(i8(v.role == Role::I8 ? v.bits : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits)))), ins.il);
                break;
            }
            case 0x6eu: {
                const auto v = pop(ins.il);
                if (v.role == Role::Pointer) push(v, ins.il);
                else push(i8(v.role == Role::I8 ? v.bits : static_cast<uint64_t>(static_cast<uint32_t>(v.bits))), ins.il);
                break;
            }
            case 0xd1u: push(i4(static_cast<uint16_t>(as_u32(pop(ins.il), method, ins.il, graph.image_))), ins.il); break;
            case 0xd2u: push(i4(static_cast<uint8_t>(as_u32(pop(ins.il), method, ins.il, graph.image_))), ins.il); break;
            case 0xd3u: { // conv.i
                const auto v = pop(ins.il);
                if (v.role == Role::Pointer) push(v, ins.il);
                else push(i8(v.role == Role::I8 ? v.bits : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits)))), ins.il);
                break;
            }
            case 0xe0u: { // conv.u
                const auto v = pop(ins.il);
                if (v.role == Role::Pointer || v.role == Role::Null) push(v, ins.il);
                else push(i8(v.role == Role::I8 ? v.bits : static_cast<uint64_t>(static_cast<uint32_t>(v.bits))), ins.il);
                break;
            }

            // Object / Struct / Generic memory ops
            case 0x71u: { // ldobj
                const auto addr = pop(ins.il);
                if (ins.operand == tok_time_span || ins.operand == tok_date_time ||
                    ins.operand == tok_dto || ins.operand == tok_rune) {
                    push(deref(addr, method, ins.il), ins.il);
                } else if (ins.operand == spec_tvar0 || ins.operand == spec_mvar0) {
                    const uint32_t t = ins.operand == spec_tvar0 ? type_arg : method_arg;
                    const uint32_t w = elem_size_of(t);
                    if (!w) fail(method, ins.il, 5, "unsupported generic ldobj");
                    const auto val = read_mem(addr, w, method, ins.il);
                    push(w == 8u ? i8(val) : i4(static_cast<uint32_t>(val)), ins.il);
                } else {
                    fail(method, ins.il, 5, "unsupported ldobj in DateTimeOffset formatting");
                }
                break;
            }
            case 0x81u: { // stobj
                const auto val = pop(ins.il);
                const auto addr = pop(ins.il);
                if (ins.operand == tok_time_span || ins.operand == tok_date_time || ins.operand == tok_dto) {
                    if (addr.role != Role::SlotRef || !addr.slot) fail(method, ins.il, 3, "invalid stobj target");
                    *addr.slot = val;
                } else if (ins.operand == spec_tvar0 || ins.operand == spec_mvar0) {
                    const uint32_t t = ins.operand == spec_tvar0 ? type_arg : method_arg;
                    const uint32_t w = elem_size_of(t);
                    if (!w) fail(method, ins.il, 5, "unsupported generic stobj");
                    write_mem(addr, as_u64(val, method, ins.il, graph.image_), w, method, ins.il);
                } else {
                    fail(method, ins.il, 5, "unsupported stobj in DateTimeOffset formatting");
                }
                break;
            }
            case 0xfe15u: { // initobj
                const auto addr = pop(ins.il);
                if (addr.role != Role::SlotRef || !addr.slot) fail(method, ins.il, 3, "invalid initobj target");
                if (ins.operand == 0x1b000250u || ins.operand == 0x1b00024fu || ins.operand == 0x1b00007eu) {
                    const uint32_t esize = elem_size_of(type_arg) ? elem_size_of(type_arg) : 2u;
                    *addr.slot = {Role::Span, 0, 0, 0, esize};
                } else if (ins.operand == tok_time_span) {
                    *addr.slot = {Role::TimeSpan, 0};
                } else if (ins.operand == tok_date_time) {
                    *addr.slot = {Role::DateTime, 0};
                } else {
                    *addr.slot = i4(0);
                }
                break;
            }
            case 0xfe1cu: { // sizeof
                uint32_t t = ins.operand;
                if (t == spec_tvar0) t = type_arg;
                else if (t == spec_mvar0) t = method_arg;
                const uint32_t w = elem_size_of(t);
                if (!w) fail(method, ins.il, 5, "unsupported sizeof in DateTimeOffset formatting");
                push(i4(w), ins.il);
                break;
            }
            case 0xfe0fu: { // localloc
                const auto n = as_u64(pop(ins.il), method, ins.il, graph.image_);
                if (n > 8192u) fail(method, ins.il, 7, "localloc budget exceeded");
                const auto bid = alloc_buffer(std::vector<uint8_t>(static_cast<size_t>(n), 0), 1u, true);
                push({Role::Pointer, 0, bid, 0, 1u}, ins.il);
                break;
            }

            // Strings, Casts, Boxing, Tokens, Arrays
            case 0x72u: {
                const auto lit = graph.literals_.find(ins.operand);
                if (lit == graph.literals_.end()) fail(method, ins.il, 5, "missing user string literal");
                push({Role::String, 0, strings.symbol(lit->second)}, ins.il);
                break;
            }
            case 0x74u: case 0x75u: { // castclass / isinst
                const auto v = pop(ins.il);
                bool ok = false;
                if (v.role == Role::Null) ok = (ins.op == 0x74u);
                else if (ins.operand == tok_culture_info) ok = v.role == Role::CultureInfo;
                else if (ins.operand == tok_dtfi) ok = v.role == Role::DateTimeFormatInfo;
                else if (ins.operand == tok_nfi) ok = v.role == Role::NumberFormatInfo;
                else if (ins.operand == tok_runtime_type) ok = v.role == Role::Type;
                else if (ins.operand == 0x1b000081u) ok = v.role == Role::StringArray; // String[]
                if (ok) push(v, ins.il);
                else if (ins.op == 0x75u) push(null_word(), ins.il);
                else fail(method, ins.il, 6, "System.InvalidCastException");
                break;
            }
            case 0x8cu: { // box
                const auto v = pop(ins.il);
                uint32_t t = ins.operand;
                if (t == spec_tvar0) t = type_arg;
                else if (t == spec_mvar0) t = method_arg;
                push({Role::Box, as_u64(v, method, ins.il, graph.image_), t}, ins.il);
                break;
            }
            case 0xa5u: { // unbox.any
                const auto v = pop(ins.il);
                uint32_t t = ins.operand;
                if (t == spec_tvar0) t = type_arg;
                else if (t == spec_mvar0) t = method_arg;
                if (v.role != Role::Box || v.id != t) fail(method, ins.il, 6, "System.InvalidCastException");
                push(t == tok_int64 ? i8(v.bits) : i4(static_cast<uint32_t>(v.bits)), ins.il);
                break;
            }
            case 0xd0u: { // ldtoken
                if ((ins.operand >> 24) == 4u) {
                    push({Role::FieldHandle, 0, ins.operand}, ins.il);
                } else if (ins.operand == spec_tvar0) {
                    push({Role::TypeHandle, 0, type_arg}, ins.il);
                } else if (ins.operand == spec_mvar0) {
                    push({Role::TypeHandle, 0, method_arg}, ins.il);
                } else if (ins.operand == spec_tarr0) {
                    push({Role::TypeHandle, 0, type_arg, 0, 1u}, ins.il);
                } else {
                    push({Role::TypeHandle, 0, ins.operand}, ins.il);
                }
                break;
            }
            case 0x8du: { // newarr
                const auto n = static_cast<int32_t>(as_u32(pop(ins.il), method, ins.il, graph.image_));
                if (n < 0 || n > 65536) fail(method, ins.il, 7, "array size limit");
                uint32_t elem = ins.operand;
                if (elem == spec_tvar0) elem = type_arg;
                else if (elem == spec_mvar0) elem = method_arg;
                if (elem == tok_string) {
                    push({Role::StringArray, 0, alloc_string_array(std::vector<uint32_t>(static_cast<size_t>(n), 0)),
                          static_cast<uint32_t>(n)}, ins.il);
                } else if (elem == tok_byte || elem == tok_char) {
                    const uint32_t esize = elem == tok_char ? 2u : 1u;
                    const auto bid = alloc_buffer(std::vector<uint8_t>(static_cast<size_t>(n) * esize, 0), esize, true);
                    push({Role::BufferArray, 0, bid, static_cast<uint32_t>(n), esize}, ins.il);
                } else {
                    fail(method, ins.il, 5, "unsupported newarr element in DateTimeOffset formatting");
                }
                break;
            }
            case 0x8eu: { // ldlen
                const auto a = pop(ins.il);
                if (a.role == Role::StringArray || a.role == Role::BufferArray) push(i8(a.count), ins.il);
                else fail(method, ins.il, 3, "invalid ldlen operand");
                break;
            }
            case 0x9au: { // ldelem.ref
                const auto idx = as_u32(pop(ins.il), method, ins.il, graph.image_);
                const auto arr = pop(ins.il);
                if (arr.role != Role::StringArray) fail(method, ins.il, 3, "expected String[] for ldelem.ref");
                const auto& vec = arr.id == UINT32_MAX ? statics.small_number_cache : sarrays.at(arr.id - 1);
                if (idx >= vec.size()) fail(method, ins.il, 6, "System.IndexOutOfRangeException");
                push(vec[idx] ? Word{Role::String, 0, vec[idx]} : null_word(), ins.il);
                break;
            }
            case 0xa2u: { // stelem.ref
                const auto val = pop(ins.il);
                const auto idx = as_u32(pop(ins.il), method, ins.il, graph.image_);
                const auto arr = pop(ins.il);
                if (arr.role != Role::StringArray) fail(method, ins.il, 3, "expected String[] for stelem.ref");
                auto& vec = arr.id == UINT32_MAX ? statics.small_number_cache : sarrays.at(arr.id - 1);
                if (idx >= vec.size()) fail(method, ins.il, 6, "System.IndexOutOfRangeException");
                vec[idx] = materialize_string(val, method, ins.il);
                break;
            }

            // Fields
            case 0x7bu: case 0x7cu:
                push(load_field(pop(ins.il), ins.operand, ins.op == 0x7cu, method, ins.il), ins.il);
                break;
            case 0x7du: {
                const auto v = pop(ins.il), o = pop(ins.il);
                store_field(o, ins.operand, v, method, ins.il);
                break;
            }
            case 0x7eu:
                push(load_static(method, ins, type_arg, method_arg, depth - 1), ins.il);
                break;
            case 0x7fu: { // ldsflda
                const auto bid = rva_buffer(ins.operand, method, ins.il);
                push({Role::Pointer, 0, bid, 0, buffers[bid - 1].elem_size}, ins.il);
                break;
            }
            case 0x80u:
                store_static(method, ins, pop(ins.il));
                break;

            // Comparisons
            case 0xfe01u: { const auto b = pop(ins.il), a = pop(ins.il); push(i4(equal_words(a, b, method, ins.il, graph.image_) ? 1u : 0u), ins.il); break; }
            case 0xfe02u: { const auto b = pop(ins.il), a = pop(ins.il); push(i4(compare_signed(a, b, method, ins.il, graph.image_) > 0 ? 1u : 0u), ins.il); break; }
            case 0xfe03u: { const auto b = pop(ins.il), a = pop(ins.il); push(i4(compare_unsigned(a, b, method, ins.il, graph.image_) > 0 ? 1u : 0u), ins.il); break; }
            case 0xfe04u: { const auto b = pop(ins.il), a = pop(ins.il); push(i4(compare_signed(a, b, method, ins.il, graph.image_) < 0 ? 1u : 0u), ins.il); break; }
            case 0xfe05u: { const auto b = pop(ins.il), a = pop(ins.il); push(i4(compare_unsigned(a, b, method, ins.il, graph.image_) < 0 ? 1u : 0u), ins.il); break; }

            // Throw
            case 0x7au: {
                const auto ex = pop(ins.il);
                if (ex.role != Role::Exception) fail(method, ins.il, 3, "invalid thrown object");
                Instruction site = ins;
                site.operand = 0;
                emit(method, site, method, "throw");
                throw ManagedUnwind{{"System.FormatException", ex.id, method.token, ins.il}};
            }

            // Calls & Constructors
            case 0x28u: case 0x6fu: case 0x73u: {
                uint32_t callee_t = 0, callee_m = 0;
                std::vector<Word> cargs;
                const auto dispatch_peek = [&](uint32_t prelim_tok) {
                    const auto& cm = core_method(graph.image_, prelim_tok);
                    const bool is_inst = (cm.flags & 0x10u) == 0u;
                    const size_t total = static_cast<size_t>(cm.parameter_count) + (is_inst && ins.op != 0x73u ? 1u : 0u);
                    cargs.resize(total);
                    for (size_t k = total; k > 0; --k) cargs[k - 1] = pop(ins.il);
                    return is_inst;
                };

                uint32_t prelim = 0;
                if (ins.operand == 0x060015a6u) {
                    // IFormatProvider::GetFormat(Type): instance + 1 arg
                    cargs.resize(2);
                    cargs[1] = pop(ins.il);
                    cargs[0] = pop(ins.il);
                    prelim = resolve_call(method, ins, cargs, type_arg, method_arg, callee_t, callee_m);
                } else {
                    prelim = resolve_call(method, ins, cargs, type_arg, method_arg, callee_t, callee_m);
                    (void)dispatch_peek(prelim);
                }

                const auto& callee = core_method(graph.image_, prelim);

                if (ins.op == 0x73u) {
                    if (is_service_method(callee.token)) {
                        push(run_service(method, ins, callee, cargs, callee_t, callee_m), ins.il);
                        break;
                    }
                    Word constructed{};
                    if (callee.token == 0x0600251au) constructed = {Role::TimeSpan, 0};
                    else if (callee.token == 0x060010adu) constructed = {Role::DateTime, 0};
                    else if (callee.token == 0x06002a7fu) constructed = {Role::Pair, 0};
                    else if (callee.token == 0x06000706u) constructed = {Role::TypeHandle, 0};
                    else if (callee.token == 0x0600816bu) constructed = {Role::NativeTypeHandle, 0};
                    else if (callee.token == 0x06001e74u || callee.token == 0x06001e76u || callee.token == 0x06001e78u ||
                             callee.token == 0x06001cd4u || callee.token == 0x06001cd6u ||
                             callee.token == 0x06001cd7u || callee.token == 0x06001cd8u) {
                        const uint32_t esize = elem_size_of(callee_t) ? elem_size_of(callee_t) : 2u;
                        constructed = {Role::Span, 0, 0, 0, esize};
                    } else {
                        fail(method, ins.il, 5, "unsupported newobj in DateTimeOffset formatting");
                    }
                    std::vector<Word> ctor_args;
                    ctor_args.reserve(cargs.size() + 1);
                    ctor_args.push_back(Word{Role::SlotRef, 0, 0, 0, 0, &constructed});
                    for (const auto& a : cargs) ctor_args.push_back(a);
                    emit(method, ins, callee, "enter");
                    try {
                        (void)run_frame(callee, std::move(ctor_args), callee_t, callee_m, depth - 1);
                    } catch (...) {
                        emit(method, ins, callee, "unwind");
                        throw;
                    }
                    emit(method, ins, callee, "return");
                    push(constructed, ins.il);
                    break;
                }

                if (is_service_method(callee.token)) {
                    const Word res = run_service(method, ins, callee, cargs, callee_t, callee_m);
                    if (callee.token != 0x06001eabu && callee.token != 0x06003a17u &&
                        callee.token != 0x0600836fu && callee.token != 0x060005e0u)
                        push(res, ins.il);
                    break;
                }

                emit(method, ins, callee, "enter");
                Word res{};
                try {
                    res = run_frame(callee, std::move(cargs), callee_t, callee_m, depth - 1);
                } catch (...) {
                    emit(method, ins, callee, "unwind");
                    throw;
                }
                emit(method, ins, callee, "return");
                if (res.role != Role::Void) push(res, ins.il);
                break;
            }
            default:
                fail(method, ins.il, 5, "unsupported IL opcode in DateTimeOffset formatting");
            }
        }
        fail(method, 0, 3, "missing return in DateTimeOffset formatting body");
    }
};

LinkedDtoFormat::FormatOutput LinkedDtoFormat::invoke(
        FormatInput& input, StringPool& strings, DateFormatValues& formats,
        CalendarValues& calendars, Statics& statics, uint64_t& fuel,
        uint32_t depth, Observer observe) const {
    Runner runner{*this, strings, formats, calendars, statics, fuel, observe, {}, {}, {}, {}, {}, {}, {}};

    Runner::Word self{Runner::Role::DateTimeOffset, input.date_data, static_cast<uint32_t>(input.offset_minutes)};
    Runner::Word written_slot{Runner::Role::I4, 0};

    std::vector<Runner::Word> args;
    args.push_back({Runner::Role::SlotRef, 0, 0, 0, 0, &self});

    uint32_t dest_buf_id = 0;
    if (input.is_try_format) {
        const uint32_t esize = input.is_utf8 ? 1u : 2u;
        dest_buf_id = runner.alloc_buffer(input.dest_bytes, esize, true);
        args.push_back({Runner::Role::Span, 0, dest_buf_id, input.dest_length, esize});
        args.push_back({Runner::Role::SlotRef, 0, 0, 0, 0, &written_slot});
        std::vector<uint8_t> fmt_raw(input.format_span.size() * 2u);
        if (!input.format_span.empty())
            std::memcpy(fmt_raw.data(), input.format_span.data(), fmt_raw.size());
        const auto fmt_buf = runner.alloc_buffer(std::move(fmt_raw), 2u, false);
        args.push_back({Runner::Role::Span, 0, fmt_buf, static_cast<uint32_t>(input.format_span.size()), 2u});
        if (!input.provider_handle) args.push_back(Runner::null_word());
        else if (input.provider_is_info) args.push_back({Runner::Role::DateTimeFormatInfo, 0, input.provider_handle});
        else args.push_back({Runner::Role::CultureInfo, 0, input.provider_handle});
    } else {
        if (input.has_format_arg) {
            args.push_back(input.format_string
                ? Runner::Word{Runner::Role::String, 0, input.format_string}
                : Runner::null_word());
        }
        if (input.has_provider_arg) {
            if (!input.provider_handle) args.push_back(Runner::null_word());
            else if (input.provider_is_info) args.push_back({Runner::Role::DateTimeFormatInfo, 0, input.provider_handle});
            else args.push_back({Runner::Role::CultureInfo, 0, input.provider_handle});
        }
    }

    FormatOutput out{};
    try {
        const Runner::Word result = runner.run_frame(entry_, std::move(args), 0, 0, depth);
        if (input.is_try_format) {
            out.success = Runner::is_truthy(result);
            out.written = static_cast<uint32_t>(written_slot.bits);
            if (dest_buf_id && dest_buf_id <= runner.buffers.size())
                input.dest_bytes = runner.buffers[dest_buf_id - 1].data;
        } else {
            out.string_id = runner.materialize_string(result, entry_, 0);
        }
    } catch (const Runner::ManagedUnwind& u) {
        out.threw = true;
        out.thrown = u.thrown;
    }
    return out;
}

}  // namespace novaclr::vm::typed
