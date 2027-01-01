#include "service_catalog.h"

#include "bitconverter_write.h"
#include "metadata/cli_image.h"
#include "il/decode.h"
#include "intrinsic_call.h"
#include "math_services.h"
#include "pal/windows_thread_id.h"
#include "simd_views.h"

namespace novaclr::bcl::net10 {
namespace {

using metadata::CliTables;
using metadata::MethodInfo;

// System.Private.CoreLib from the .NET 10.0.14 win-x64 implementation.
// Signature blobs are ECMA-335 MethodDefSig bytes without the heap prefix.
// Embedded TypeDefOrRef indices apply only to this exact authenticated image.
constexpr std::string_view compiler_services = "System.Runtime.CompilerServices";
constexpr std::string_view interop = "System.Runtime.InteropServices";

struct Rule {
    std::string_view name_space;
    std::string_view type;
    std::string_view name;
    std::string_view signature;
    std::uint32_t flags;
    std::uint32_t impl;
    Service operation;
    std::string_view qcall{};
};

// These declarations in the pinned image have no executable software
// fallback. Some forward directly to themselves (including via MethodSpec),
// others throw from placeholder bodies. Keep the contract
// independent of the active registrations. IntrinsicAttribute by itself is
// insufficient: Unsafe.SizeOf<T>, for example, has a real IL implementation.
constexpr Rule array_data{interop, "MemoryMarshal", "GetArrayDataReference", "100101101e001d1e00",
                          0x96, 0, Service::ArrayData};
constexpr Rule contains_references{compiler_services, "RuntimeHelpers", "IsReferenceOrContainsReferences",
                                   "10010002", 0x96, 0, Service::ContainsReferences};
constexpr Rule vector_acceleration{"System.Numerics", "Vector", "get_IsHardwareAccelerated",
                                   "000002", 0x896, 0, Service::VectorAcceleration};
// These three getters are self-calling intrinsic placeholders in this build.
// Vector64 has a real constant IL implementation and remains managed.
constexpr Rule acceleration(std::string_view name) {
    return {"System.Runtime.Intrinsics", name, "get_IsHardwareAccelerated", "000002",
            0x896, 0, Service::VectorAcceleration};
}
constexpr Rule method_table{compiler_services, "RuntimeHelpers", "GetMethodTable",
                            "00010f119c341c", 0x93, 0, Service::ContainsGcPointers};
constexpr Rule poll_gc{"System.Threading", "Thread", "FastPollGC", "000001", 0x93, 0, Service::PollGc};
constexpr Rule bitwise_equatable{compiler_services, "RuntimeHelpers", "IsBitwiseEquatable",
                                 "10010002", 0x93, 0, Service::BitwiseEquatable};

constexpr Rule unsafe(std::string_view name, std::string_view signature, Service operation) {
    return {compiler_services, "Unsafe", name, signature, 0x96, 0x100, operation};
}

constexpr auto add_int = unsafe("Add", "100102101e00101e0008", Service::AddInt32);
constexpr auto add_native = unsafe("Add", "100102101e00101e0018", Service::AddNativeInt);
constexpr auto add_unsigned = unsafe("Add", "100102101e00101e0019", Service::AddNativeUInt);
constexpr auto subtract_int = unsafe("Subtract", "100102101e00101e0008", Service::SubtractByRefInt32);
constexpr auto subtract_native = unsafe("Subtract", "100102101e00101e0018", Service::SubtractByRefNativeInt);
constexpr auto subtract_unsigned = unsafe("Subtract", "100102101e00101e0019", Service::SubtractByRefNativeUInt);
constexpr auto address_less_than = unsafe("IsAddressLessThan", "10010202101e00101e00", Service::AddressLessThan);
constexpr auto address_greater_than = unsafe("IsAddressGreaterThan", "10010202101e00101e00", Service::AddressGreaterThan);
constexpr auto reinterpret_ref = unsafe("As", "100201101e01101e00", Service::ReinterpretByRef);
constexpr auto inline_borrow = unsafe("AsRef", "100101101e00101e00", Service::InlineBorrow);
constexpr auto add_bytes = unsafe("AddByteOffset", "100102101e00101e0018", Service::AddBytesNativeInt);
constexpr auto add_bytes_unsigned = unsafe("AddByteOffset", "100102101e00101e0019", Service::AddBytesNativeUInt);
constexpr auto same_address = unsafe("AreSame", "10010202101e00101e00", Service::SameAddress);
constexpr auto byte_distance = unsafe("ByteOffset", "10010218101e00101e00", Service::ByteDistance);
constexpr auto borrow_slot = unsafe("AsPointer", "1001010f01101e00", Service::BorrowSlot);
constexpr auto read_unaligned = unsafe("ReadUnaligned", "1001011e001005", Service::ReadUnaligned);
constexpr auto write_unaligned = unsafe("WriteUnaligned", "1001020110051e00", Service::WriteUnaligned);

constexpr auto cast_object = unsafe("As", "1001011e001c", Service::VolatileResult);
constexpr auto null_location = unsafe("NullRef", "100100101e00", Service::NullLocation);
constexpr auto is_null_location = unsafe("IsNullRef", "10010102101e00", Service::IsNullLocation);
constexpr auto skip_init = unsafe("SkipInit", "10010101101e00", Service::SkipInit);

constexpr Rule required_intrinsics[] = {
    acceleration("Vector128"), acceleration("Vector256"), acceleration("Vector512"),
    array_data, contains_references, vector_acceleration, method_table, poll_gc, bitwise_equatable,
    add_int, add_native, add_unsigned, subtract_int, subtract_native, subtract_unsigned,
    address_less_than, address_greater_than, reinterpret_ref, inline_borrow, add_bytes, add_bytes_unsigned,
    same_address, byte_distance, borrow_slot, read_unaligned, write_unaligned, cast_object,
    null_location, is_null_location, skip_init
};

constexpr Rule rules[] = {
    {compiler_services, "MethodTable", "GetPrimitiveCorElementType", "200011a080",
     0x86, 0x1000, Service::PrimitiveElement},
    {"System", "Array", "GetCorElementTypeOfElementType", "200011a080",
     0x83, 0x1000, Service::ArrayElementCorType},
    {"System", "RuntimeType", "Box", "20011c1005", 0x83, 0, Service::BoxValue},
    {"System.Buffers", "ProbabilisticMap", "IndexOfAny", "000408100308100308",
     0x96, 0, Service::ProbabilisticCharSearch},
    {"System.Buffers", "ProbabilisticMap", "LastIndexOfAny", "000408100308100308",
     0x96, 0, Service::ProbabilisticCharSearch},
    {compiler_services, "RuntimeHelpers", "<AreTypesEquivalent>g____PInvoke|36_0",
     "0002080f119c340f119c34", 0x2093, 0x80, Service::TypeEquivalent, "MethodTable_AreTypesEquivalent"},
    {"System", "Buffer", "ZeroMemoryInternal", "0002010f0119", 0x2091, 0x80,
     Service::ClearBytes, "Buffer_Clear"},
    acceleration("Vector128"), acceleration("Vector256"), acceleration("Vector512"),
    {"System", "RuntimeFieldHandle", "<GetRVAFieldInfo>g____PInvoke|24_0",
     "0003081182b40f0f010f09", 0x2093, 0x80, Service::RvaFieldData, "RuntimeFieldHandle_GetRVAFieldInfo"},
    // Declaration grants only. No delegate entrypoint, MethodTable pointer
    // or native allocation capability is exposed by this catalog.
    {"System", "Delegate", "GetMulticastInvoke", "00010f010f119c34", 0x91, 0x1000,
     Service::DelegateMulticastInvoke},
    {"System", "Delegate", "GetInvokeMethod", "00010f010f119c34", 0x91, 0x1000,
     Service::DelegateInvokeMethod},
    {"System", "Delegate", "GetMulticastInvokeSlow", "00010f010f119c34", 0x2091, 0x80,
     Service::DelegateMulticastSlow, "Delegate_GetMulticastInvokeSlow"},
    {"System", "Delegate", "<InternalEqualMethodHandles>g____PInvoke|34_0", "000208119efc119efc",
     0x2093, 0x80, Service::DelegateEqualHandles, "Delegate_InternalEqualMethodHandles"},
    {"System", "RuntimeTypeHandle", "InternalAllocNoChecks", "0002010f119c34119efc", 0x2091, 0x80,
     Service::InternalAllocNoChecks, "RuntimeTypeHandle_InternalAllocNoChecks"},
    {"System", "RuntimeTypeHandle", "InternalAllocNoChecks_FastPath", "00011c0f119c34", 0x91, 0x1000,
     Service::InternalAllocFast},
    // Private QCalls only. The public ArgIterator IL remains executable.
    {"System", "ArgIterator", "Init", "0002010f1181c818", 0x2091, 0x80,
     Service::ArgIteratorInit, "ArgIterator_Init"},
    {"System", "ArgIterator", "GetNextArg", "0002010f1181c80f16", 0x2091, 0x80,
     Service::ArgIteratorNext, "ArgIterator_GetNextArg"},
    {"System", "ArgIterator", "GetNextArgType", "0001180f1181c8", 0x2091, 0x80,
     Service::ArgIteratorNextType, "ArgIterator_GetNextArgType"},
    // .NET 10.0.14 System.Math.Tanh / Sqrt(double): public static InternalCall,
    // no managed body. MathF and user-defined names do not match.
    {"System", "Math", "Tanh", "00010d0d", 0x96, 0x1000, Service::MathTanh},
    {"System", "Math", "Sqrt", "00010d0d", 0x96, 0x1000, Service::MathSqrt},
    {"System.Threading", "Interlocked", "Exchange", "000205100505", 0x96, 0x100, Service::AtomicExchange},
    {"System.Threading", "Interlocked", "Exchange", "000207100707", 0x96, 0x100, Service::AtomicExchange},
    {"System.Threading", "Interlocked", "Exchange", "000208100808", 0x96, 0x100, Service::AtomicExchange},
    {"System.Threading", "Interlocked", "Exchange", "00020a100a0a", 0x96, 0x100, Service::AtomicExchange},
    {"System.Threading", "Interlocked", "CompareExchange", "00030510050505", 0x96, 0x100,
     Service::AtomicCompareExchange},
    {"System.Threading", "Interlocked", "CompareExchange", "00030710070707", 0x96, 0x100,
     Service::AtomicCompareExchange},
    {"System.Threading", "Interlocked", "CompareExchange", "00030810080808", 0x96, 0x100,
     Service::AtomicCompareExchange},
    {"System.Threading", "Interlocked", "CompareExchange", "00030a100a0a0a", 0x96, 0x100,
     Service::AtomicCompareExchange},
    {"System.Threading", "Interlocked", "ExchangeAdd", "000208100808", 0x91, 0x100, Service::AtomicExchangeAdd},
    {"System.Threading", "Interlocked", "ExchangeAdd", "00020a100a0a", 0x91, 0x100, Service::AtomicExchangeAdd},
    {"System.Threading", "Interlocked", "MemoryBarrier", "000001", 0x96, 0, Service::AtomicBarrier},
    {"System.Threading", "Volatile", "ReadBarrier", "000001", 0x96, 0, Service::AtomicBarrier},
    {"System.Threading", "Volatile", "WriteBarrier", "000001", 0x96, 0, Service::AtomicBarrier},
    {"System.Threading", "Interlocked", "ExchangeObject", "00021c101c1c", 0x91, 0x1000, Service::ExchangeObject},
    {"System.Threading", "Interlocked", "CompareExchangeObject", "00031c101c1c1c", 0x91, 0x1000,
     Service::CompareExchangeObject},
    null_location, is_null_location, skip_init,
    cast_object,
    array_data, contains_references, vector_acceleration, method_table, poll_gc, bitwise_equatable,
    add_int, add_native, add_unsigned, subtract_int, subtract_native, subtract_unsigned,
    address_less_than, address_greater_than, reinterpret_ref, inline_borrow, add_bytes, add_bytes_unsigned,
    same_address, byte_distance, borrow_slot, read_unaligned, write_unaligned,
    {compiler_services, "RuntimeHelpers", "TryGetHashCode", "0001081c", 0x93, 0x1000,
     Service::TryIdentityHash},
    {compiler_services, "RuntimeHelpers", "GetHashCodeSlow", "000108119efc", 0x2091, 0x80,
     Service::IdentityHash, "ObjectNative_GetHashCodeSlow"},
    {compiler_services, "ObjectHandleOnStack", "Create", "100101119efc101e00", 0x93, 0,
     Service::IdentityHashBorrow},
    {"System", "Buffer", "BulkMoveWithWriteBarrierInternal", "0003011005100519", 0x91, 0x1000,
     Service::MoveReferences},
    {"System", "Buffer", "MemmoveInternal", "0003010f050f0519", 0x2091, 0x80, Service::MoveBytes,
     "Buffer_MemMove"},
    {"System.Threading", "Monitor", "TryEnter_FastPath", "0001021c", 0x91, 0x1000, Service::MonitorEnter},
    {"System.Threading", "Monitor", "Exit_FastPath", "0001118e4c1c", 0x91, 0x1000, Service::MonitorExit},
    {"System", "String", "FastAllocateString", "00020e0f119c3418", 0x93, 0x1000, Service::FastAllocateString},
    {"System", "Environment", "<FailFast>g____PInvoke|11_0", "000401119f080f07119efc0f07",
     0x2093, 0x80, Service::RefuseFailFast, "Environment_FailFast"},
    {"System", "RuntimeTypeHandle", "GetAssemblyIfExists", "0001129fa81282d4", 0x91, 0x1000,
     Service::GetAssemblyIfExists},
    {"System.Reflection", "RuntimeAssembly", "<GetResource>g____PInvoke|36_0", "00030f05119f100f070f09",
     0x2093, 0x80, Service::ManifestResource, "AssemblyNative_GetResource"},
    {"System", "GC", "<_Collect>g____PInvoke|8_0", "000301080805", 0x2093, 0x80,
     Service::Collect, "GCInterface_Collect"},
    {compiler_services, "RuntimeHelpers", "AllocateUninitializedClone", "000101119efc", 0x2093, 0x80,
     Service::AllocateClone, "ObjectNative_AllocateUninitializedClone"}
};

constexpr Rule contains_pointers = {
    compiler_services, "MethodTable", "get_ContainsGCPointers", "200002", 0x886, 0,
    Service::ContainsGcPointers
};

// Standalone calls retain their original managed implementations. The
// verifier may certify a complete, non-escaping type comparison.
constexpr Rule type_projections[] = {
    {"System", "Object", "GetType", "200012832c", 0x86, 0, Service::ObjectGetType},
    {"System", "Type", "op_Inequality", "00020212832c12832c", 0x896, 0, Service::TypeInequality},
    {"System", "Type", "op_Equality", "00020212832c12832c", 0x896, 0, Service::TypeEquality},
    {"System", "Type", "GetTypeFromHandle", "000112832c11829c", 0x96, 0, Service::TypeFromHandle},
    {"System", "Type", "get_IsValueType", "200002", 0x886, 0, Service::TypeIsValue},
    {"System", "Type", "get_IsPrimitive", "200002", 0x886, 0, Service::TypeIsPrimitive}
};

constexpr Rule array_projections[] = {
    {interop, "MemoryMarshal", "GetArrayDataReference", "000110051281d0", 0x96, 0x100,
     Service::ArrayPayload},
    {compiler_services, "MethodTable", "AreSameType", "0002020f119c340f119c34", 0x93, 0, Service::ArraySameType},
    {compiler_services, "MethodTable", "get_IsSzArray", "200002", 0x886, 0x100, Service::ArrayIsVector},
    {compiler_services, "MethodTable", "get_ContainsGCPointers", "200002", 0x886, 0, Service::ArrayContainsReferences},
    {compiler_services, "MethodTable", "get_MultiDimensionalArrayRank", "200008", 0x886, 0x100,
     Service::ArrayMultiDimensionalRank},
    {compiler_services, "Unsafe", "As", "1001011e001c", 0x96, 0x100, Service::ArrayRawView}
};

constexpr Rule field_projections[] = {
    {compiler_services, "RawData", "Data", "0605", 6, 0, Service::RawObjectData},
    {compiler_services, "RawArrayData", "Length", "0609", 6, 0, Service::ArrayLength},
    {compiler_services, "RawArrayData", "Data", "0605", 6, 0, Service::ArrayPayload}
};

// Only these original, digest-pinned callers use a modular address difference
// solely to choose a direction. Never give arbitrary callers a pointer oracle.
constexpr Rule byte_move = {
    "System", "SpanHelpers", "Memmove", "0003011005100519", 0x93, 0, Service::Managed
};
constexpr Rule byte_wrapper = {
    "System", "Buffer", "MemmoveInternal", "0003011005100519", 0x93, 8, Service::Managed
};
constexpr Rule reference_move = {
    "System", "Buffer", "BulkMoveWithWriteBarrier", "0003011005100519", 0x93, 0, Service::Managed
};
constexpr Rule reference_batch = {
    "System", "Buffer", "BulkMoveWithWriteBarrierBatch", "0003011005100519", 0x91, 8, Service::Managed
};
constexpr Rule overlaps = {
    "System", "MemoryExtensions", "Overlaps",
    "1001020215118700011e0015118700011e00", 0x96, 0, Service::Managed
};
constexpr Rule overlaps_offset = {
    "System", "MemoryExtensions", "Overlaps",
    "1001030215118700011e0015118700011e001008", 0x96, 0, Service::Managed
};
constexpr Rule last_index = {
    "System", "Array", "LastIndexOf", "100104081d1e001e000808", 0x96, 0, Service::Managed
};
constexpr Rule enter = {
    "System.Threading", "Monitor", "Enter", "0001011c", 0x96, 0, Service::Managed
};
constexpr Rule enter_taken = {
    "System.Threading", "Monitor", "Enter", "0002011c1002", 0x96, 0, Service::Managed
};
constexpr Rule leave = {
    "System.Threading", "Monitor", "Exit", "0001011c", 0x96, 0, Service::Managed
};
constexpr Rule typed_move = {
    "System", "Buffer", "Memmove", "10010301101e00101e0019", 0x93, 0x100, Service::Managed
};
constexpr Rule string_ctor = {
    "System", "String", ".ctor", "200101151187000103", 0x1886, 0x1000, Service::Managed
};
constexpr Rule string_factory = {
    "System", "String", "Ctor", "00010e151187000103", 0x91, 0, Service::Managed
};
constexpr Rule array_string_ctor = {
    "System", "String", ".ctor", "2001011d03", 0x1886, 0x1000, Service::Managed
};
constexpr Rule array_string_factory_decl = {
    "System", "String", "Ctor", "00010e1d03", 0x91, 0, Service::Managed
};
constexpr Rule array_slice_string_ctor = {
    "System", "String", ".ctor", "2003011d030808", 0x1886, 0x1000, Service::Managed
};
constexpr Rule array_slice_string_factory_decl = {
    "System", "String", "Ctor", "00030e1d030808", 0x91, 0, Service::Managed
};
constexpr Rule repeat_char_string_ctor = {
    "System", "String", ".ctor", "2002010308", 0x1886, 0x1000, Service::Managed
};
constexpr Rule repeat_char_string_factory_decl = {
    "System", "String", "Ctor", "00020e0308", 0x91, 0, Service::Managed
};
constexpr Rule string_allocator = {
    "System", "String", "FastAllocateString", "00010e18", 0x93, 0, Service::Managed
};
constexpr Rule get_assembly = {
    "System", "RuntimeTypeHandle", "GetAssembly", "0001129fa81282d4", 0x93, 0, Service::Managed
};
constexpr Rule termination_wrapper = {
    "System", "Environment", "FailFast", "000401119f080e119efc0e", 0x91, 0, Service::Managed
};
constexpr std::string_view details = "<PrivateImplementationDetails>";
constexpr Rule inline_read_only = {
    "", details, "InlineArrayAsReadOnlySpan", "10020215118700011e01101e0008", 0x93, 0, Service::Managed
};
constexpr Rule inline_span = {
    "", details, "InlineArrayAsSpan", "1002021511871c011e01101e0008", 0x93, 0, Service::Managed
};
constexpr Rule inline_at = {
    "", details, "InlineArrayElementRef", "100202101e01101e0008", 0x93, 0, Service::Managed
};
constexpr Rule inline_first = {
    "", details, "InlineArrayFirstElementRef", "100201101e01101e00", 0x93, 0, Service::Managed
};
constexpr Rule create_span = {
    interop, "MemoryMarshal", "CreateSpan", "1001021511871c011e00101e0008", 0x96, 0x100, Service::Managed
};
constexpr Rule create_read_only = {
    interop, "MemoryMarshal", "CreateReadOnlySpan", "10010215118700011e00101e0008", 0x96, 0x100,
    Service::Managed
};
constexpr Rule single_read_only = {
    "System", "ReadOnlySpan`1", ".ctor", "200101101300", 0x1886, 0x100, Service::Managed
};

bool matches_hex(Bytes bytes, std::string_view hex) {
    constexpr char digits[] = "0123456789abcdef";
    if (hex.size() % 2 || bytes.size != hex.size() / 2) {
        return false;
    }
    for (std::size_t i = 0; i < bytes.size; ++i) {
        if (digits[bytes.data[i] >> 4] != hex[2 * i] ||
            digits[bytes.data[i] & 15] != hex[2 * i + 1]) {
            return false;
        }
    }
    return true;
}

bool target_build(const CliTables& tables) {
    // FrameworkInput verifies the complete file first. This MVID selects
    // the version-specific signatures used by every declaration below.
    return matches_hex(tables.guid(tables.column(1, 2)), "1676f84744ccdb4091dba39140060003");
}

detail::MethodTableFields method_table_fields(const types::BindingScope& scope, std::uint32_t image) {
    const auto owner = scope.find_type(image, compiler_services, "MethodTable");
    return detail::inspect_method_table(scope.image(image).tables(), owner.token);
}

bool matches(const CliTables& tables, const MethodInfo& method, const Rule& rule) {
    return method.name == rule.name &&
           tables.string(tables.column(method.owner, 1)) == rule.type &&
           tables.string(tables.column(method.owner, 2)) == rule.name_space &&
           matches_hex(method.signature, rule.signature);
}

bool matches_import(const CliTables& tables, std::uint32_t token, std::string_view expected,
                    std::string_view library = "QCall") {
    // ImplMap.MemberForwarded is a coded index. Require exactly one MethodDef
    // mapping, NoMangle and Winapi. The QCall namespace is never a DLL search.
    const auto forwarded = ((token & 0xffffffu) << 1) | 1u;
    bool found = false;
    for (std::uint32_t i = 1; i <= tables.rows(28); ++i) {
        const auto row = 0x1c000000u | i;
        if (tables.column(row, 1) != forwarded) {
            continue;
        }
        const auto module = 0x1a000000u | tables.column(row, 3);
        if (found || tables.column(row, 0) != 0x101 ||
            tables.string(tables.column(row, 2)) != expected ||
            tables.string(tables.column(module, 0)) != library) {
            return false;
        }
        found = true;
    }
    return found;
}

bool valid_form(const CliTables& tables, const MethodInfo& method, const Rule& rule) {
    if (method.flags != rule.flags || method.impl_flags != rule.impl) {
        return false;
    }
    if (rule.impl == 0x1000) {
        return method.rva == 0;
    }
    if (rule.qcall.empty()) {
        return method.rva != 0;
    }
    return method.rva == 0 && matches_import(tables, method.token, rule.qcall);
}

bool declaration(const types::BindingScope& scope, types::Definition method, const Rule& rule) {
    if (scope.core_library() != method.image || !scope.is_framework(method.image) ||
        (method.token >> 24) != 6) {
        return false;
    }
    const auto& image = scope.image(method.image);
    const auto& tables = image.tables();
    const auto rid = method.token & 0xffffff;
    if (!rid || rid > tables.rows(6) || !target_build(tables)) {
        return false;
    }
    const auto info = image.method(method.token);
    return matches(tables, info, rule) && valid_form(tables, info, rule);
}

// The authenticated win-x64 CoreLib uses self-recursive IL as a request to
// the VM. X64/VL/V512 may be nested; an unqualified type name is not an ISA.
bool x86_owner(const types::BindingScope& scope, types::Definition owner) {
    const auto& tables = scope.image(owner.image).tables();
    while (const auto enclosing = scope.enclosing(owner)) {
        owner.token = enclosing;
    }
    return tables.string(tables.column(owner.token, 2)) == "System.Runtime.Intrinsics.X86";
}

bool forwards_to_self(const metadata::CliImage& image, const MethodInfo& method) {
    if (!method.rva || !(method.flags & 0x10) || method.parameter_count > 4) {
        return false;
    }
    const auto body = image.body(method.token);
    const auto count = method.parameter_count;
    if (body.has_eh || body.local_signature || body.il.size != count + 6) {
        return false;
    }
    const auto* il = body.il.data;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (il[i] != 0x02 + i) return false;  // ldarg.0 .. ldarg.3
    }
    il += count;
    for (std::uint32_t i = 0; i < 4; ++i) {
        if (il[i + 1] != ((method.token >> (8 * i)) & 0xffu)) return false;
    }
    return il[0] == 0x28 && il[5] == 0x2a;  // call <this MethodDef>; ret
}

bool identity_self_method_spec(const CliTables& tables, const MethodInfo& method, std::uint32_t token) {
    if ((token >> 24) != 0x2bu) return false;
    const auto rid = token & 0x00ffffffu;
    if (!rid || rid > tables.rows(0x2b)) return false;
    const auto coded = tables.column(token, 0);
    if ((coded & 1u) || (0x06000000u | (coded >> 1)) != method.token) return false;
    if (method.signature.size < 2u || method.signature.data[0] != 0x10u) return false;
    const auto arity = method.signature.data[1];
    if (!arity || arity > 16u) return false;
    const auto blob = tables.blob(tables.column(token, 1));
    if (blob.size != 2u + 2u * arity || blob.data[0] != 0x0au || blob.data[1] != arity) {
        return false;
    }
    for (std::uint32_t i = 0; i < arity; ++i) {
        if (blob.data[2u + 2u * i] != 0x1eu || blob.data[3u + 2u * i] != i) return false;
    }
    return true;
}

// A CoreLib static branch that reloads all formal arguments unchanged and
// tail-calls itself (directly or via an identity generic MethodSpec) is an
// unbound JIT intrinsic placeholder (e.g. Double/Single::ConvertToIntegerNative<T>
// when T is primitive). Executing it would infinitely recurse at runtime.
bool forwards_branch_to_self(const metadata::CliImage& image, const MethodInfo& method,
                             std::uint32_t offset, std::uint32_t* remaining,
                             types::Definition caller) {
    if (offset == unknown_offset || !method.rva || !(method.flags & 0x10u) ||
        method.parameter_count > 8u) {
        return false;
    }
    const auto body = image.body(method.token);
    if (remaining) intrinsic_call::reserve_scans(caller, offset, body.il.size, *remaining);
    const auto code = il::decode(body.il);
    const auto count = method.parameter_count;
    for (std::size_t i = count; i + 1 < code.size(); ++i) {
        if (code[i].il_offset != offset) continue;
        if (code[i].code != il::Code::Call || !code[i].prefixes.empty() ||
            code[i + 1].code != il::Code::Ret || !code[i + 1].prefixes.empty()) {
            return false;
        }
        const auto op = code[i].operand;
        if (op != method.token && !identity_self_method_spec(image.tables(), method, op)) {
            return false;
        }
        for (std::uint32_t k = 0; k < count; ++k) {
            const auto& arg = code[i - count + k];
            if (arg.code != il::Code::Ldarg || arg.operand != k || !arg.prefixes.empty()) {
                return false;
            }
        }
        return true;
    }
    return false;
}

// Grant only a candidate when a MethodSpec for this exact operation exists.
// The closed arguments, call boundary and uses are checked at publication.
bool references_query(const types::BindingScope& scope, types::Definition caller,
                      types::Definition target, std::uint32_t offset, std::uint32_t* remaining) {
    if (!caller.token) return false;
    const auto& image = scope.image(caller.image);
    if (!image.method(caller.token).rva) return false;
    const auto& tables = image.tables();
    const auto body = image.body(caller.token);
    if (remaining) intrinsic_call::reserve_scans(caller, offset, body.il.size, *remaining);
    for (const auto& ins : il::decode(body.il)) {
        if (remaining && ins.il_offset != offset) continue;
        if (ins.code != il::Code::Call || !ins.prefixes.empty() || (ins.operand >> 24) != 0x2b) continue;
        const auto raw = tables.column(ins.operand, 0);
        if (!(raw & 1u)) {
            if (caller.image == target.image && (raw >> 1) == (target.token & 0x00ffffffu)) return true;
        } else {
            const auto member = 0x0a000000u | (raw >> 1);
            if (tables.string(tables.column(member, 1)) == scope.image(target.image).method(target.token).name &&
                scope.method(caller.image, member) == target) return true;
        }
    }
    return false;
}

bool ordinary_service(Service service) {
    switch (service) {
    case Service::X86IsSupported:
    case Service::MathTanh:
    case Service::MathSqrt:
    case Service::MathIntrinsic:
    case Service::MathSinCos:
    case Service::AtomicExchange:
    case Service::AtomicCompareExchange:
    case Service::AtomicBarrier:
    case Service::Collect:
    case Service::ArrayData:
    case Service::AddInt32:
    case Service::AddNativeInt:
    case Service::AddNativeUInt:
    case Service::SubtractByRefInt32:
    case Service::SubtractByRefNativeInt:
    case Service::SubtractByRefNativeUInt:
    case Service::AddressLessThan:
    case Service::AddressGreaterThan:
    case Service::ContainsReferences:
    case Service::VectorAcceleration:
    case Service::SkipInit:
    case Service::SimdLaneGet:
    case Service::SimdLaneSet:
    case Service::SimdHalfSet:
    case Service::SimdBitwise64:
    case Service::SimdVectorCast:
        return true;
    default:
        return false;
    }
}

bool permitted_caller(const CliTables& tables, const MethodInfo& caller, Service service) {
    const auto is = [&](const Rule& rule) {
        return matches(tables, caller, rule) && valid_form(tables, caller, rule);
    };
    switch (service) {
    case Service::RvaFieldData:
        return is({"System", "RuntimeFieldHandle", "GetRVAFieldInfo", "0003021182b4100f011009",
                   0x93, 0, Service::Managed});
    case Service::ArgIteratorInit:
        return is({"System", "ArgIterator", ".ctor", "200101118298", 0x1886, 0, Service::Managed});
    case Service::ArgIteratorNext:
        return is({"System", "ArgIterator", "GetNextArg", "200016", 0x86, 0, Service::Managed});
    case Service::ArgIteratorNextType:
        return is({"System", "ArgIterator", "GetNextArgType", "200011829c", 0x86, 0, Service::Managed});
    // MethodDef identities below apply only to target_build's authenticated
    // image. A user method or another CoreLib cannot inherit these grants.
    case Service::VolatileBorrow:
        return caller.token >= 0x060042c1 && caller.token <= 0x060042db &&
               (caller.token & 1u) != 0;
    case Service::VolatileView:
        return caller.token >= 0x060042c1 && caller.token <= 0x060042dc;
    case Service::VolatileResult:
        return caller.token == 0x060042db;
    case Service::ExchangeObject:
        return caller.token == 0x06003dfb;
    case Service::CompareExchangeObject:
        return caller.token == 0x06003dff;
    case Service::AtomicExchangeAdd:
        return caller.token == 0x06003e01 || caller.token == 0x06003e02;
    case Service::TryIdentityHash:
        return caller.token == 0x06008108 && is({compiler_services, "RuntimeHelpers", "GetHashCode",
                                                "0001081c", 0x96, 0, Service::Managed});
    case Service::IdentityHashBorrow:
    case Service::IdentityHash:
        return caller.token == 0x06008135 && is({compiler_services, "RuntimeHelpers",
            "<GetHashCode>g__GetHashCodeWorker|15_0", "0001081c", 0x93, 8, Service::Managed});
    case Service::ByteDistance:
        return is(byte_move) || is(reference_batch) ||
               (caller.token == 0x060019e9 && is(overlaps)) ||
               (caller.token == 0x060019ea && is(overlaps_offset));
    case Service::ReadUnaligned:
        return is(byte_move) ||
               is({interop, "MemoryMarshal", "Read", "1001011e00151187000105", 0x96, 0x100, Service::Managed});
    case Service::WriteUnaligned:
        return is(byte_move) ||
               is({interop, "MemoryMarshal", "Write", "100102011511871c0105101e00", 0x96, 0x100, Service::Managed}) ||
               is({interop, "MemoryMarshal", "TryWrite", "100102021511871c0105101e00", 0x96, 0x100, Service::Managed});
    case Service::MoveBytes:
        return is(byte_wrapper);
    case Service::ClearBytes:
        return is({"System", "Buffer", "ZeroMemoryInternal", "000201100519",
                   0x93, 8, Service::Managed});
    case Service::PollGc:
    case Service::MoveReferences:
        return is(reference_move) || is(reference_batch);
    case Service::MonitorEnter:
        return is(enter) || is(enter_taken);
    case Service::MonitorExit:
        return is(leave);
    case Service::FastAllocateString:
        return is(string_allocator);
    case Service::GetAssemblyIfExists:
        return is(get_assembly);
    case Service::RefuseFailFast:
        return is(termination_wrapper);
    case Service::BitwiseEquatable:
        return is(last_index);
    case Service::ReinterpretByRef:
        return is(typed_move);
    case Service::InlineElement:
        return is(inline_at) || is(inline_first) || is(inline_span) || is(inline_read_only);
    case Service::InlineBorrow:
        return is(inline_read_only) || is(create_span) || is(create_read_only) || is(single_read_only);
    case Service::ArrayElementCorType: {
        const auto type = tables.string(tables.column(caller.owner, 1));
        const auto ns = tables.string(tables.column(caller.owner, 2));
        return ns == "System" && (type == "Array" || type == "Buffer");
    }
    case Service::BoxValue:
        return caller.token == 0x06008124 &&
               is({compiler_services, "RuntimeHelpers", "Box", "00021c100511829c", 0x96, 0, Service::Managed});
    case Service::ProbabilisticCharSearch:
        return (caller.token == 0x060019b7 &&
                is({"System", "MemoryExtensions", "IndexOfAny",
                    "1001020815118700011e0015118700011e00", 0x96, 0x100, Service::Managed})) ||
               (caller.token == 0x060019c3 &&
                is({"System", "MemoryExtensions", "LastIndexOfAny",
                    "1001020815118700011e0015118700011e00", 0x96, 0x100, Service::Managed}));
    default:
        return false;
    }
}

Service classify(const types::BindingScope& scope, types::Definition definition, ServiceGrant grant,
                 bool use_profile, types::Definition caller = {}, std::uint32_t offset = unknown_offset,
                 std::uint32_t* remaining = nullptr) {
    const auto& image = scope.image(definition.image);
    const auto token = definition.token;
    const auto method = image.method(token);
    if (scope.core_library() == definition.image && scope.is_framework(definition.image)) {
        const auto& tables = image.tables();
        // FrameworkInput pins the actual bytes and target. Keep raw TypeDefOrRef
        // indices here specific to this module even as loader support expands.
        if (!target_build(tables)) {
            throw Failure{Error::Unsupported, "No service catalog for this CoreLib build"};
        }
        if (pal::windows_thread_id_available && use_profile && caller.token &&
            caller.image == definition.image && method.rva == 0 && method.flags == 0x2096 &&
            method.impl_flags == 0x80 && matches(tables, method,
                {"", "Kernel32", "GetCurrentThreadId", "000008", 0x2096, 0x80, Service::WindowsThreadId}) &&
            scope.enclosing({definition.image, method.owner}) ==
                scope.find_type(definition.image, "", "Interop").token &&
            matches_import(tables, token, "GetCurrentThreadId", "kernel32.dll")) {
            return Service::WindowsThreadId;
        }
        if (pal::windows_tick_count64_available && use_profile && caller.token &&
            caller.image == definition.image && method.rva == 0 && method.flags == 0x2093 &&
            method.impl_flags == 0x80 && matches(tables, method,
                {"", "Kernel32", "GetTickCount64", "00000b", 0x2093, 0x80, Service::WindowsTickCount64}) &&
            scope.enclosing({definition.image, method.owner}) ==
                scope.find_type(definition.image, "", "Interop").token &&
            matches_import(tables, token, "GetTickCount64", "kernel32.dll")) {
            return Service::WindowsTickCount64;
        }
        if (x86_owner(scope, {definition.image, method.owner}) && forwards_to_self(image, method)) {
            // All 74 reviewed ISA probes in this build have this exact form.
            // Never substitute BitOperations or any software fallback body.
            const bool probe = method.name == "get_IsSupported" && method.flags == 0x896 &&
                               !method.impl_flags && matches_hex(method.signature, "000002");
            if (probe && (use_profile || (grant.operation == Service::X86IsSupported && !grant.consumer))) {
                return Service::X86IsSupported;
            }
            // A direct request for an unavailable self-recursive ISA operation
            // cannot fall back to its placeholder body.
            throw Failure{Error::Unsupported, "No authorized x86 hardware intrinsic",
                          tables.file_offset(token), unknown_offset, token};
        }
        for (const auto& rule : type_projections) {
            if (grant.operation == rule.operation && !grant.consumer &&
                matches(tables, method, rule) && valid_form(tables, method, rule)) {
                return rule.operation;
            }
        }
        for (const auto& rule : rules) {
            if (!matches(tables, method, rule)) {
                continue;
            }
            if (!valid_form(tables, method, rule)) {
                throw Failure{Error::ResolutionFailed, "CoreLib service form mismatch",
                              tables.file_offset(token), unknown_offset, token};
            }
            // A closed array projection still needs the registered placeholder.
            // Direct grants have no caller. Preserve the volatile consumer.
            if (!use_profile && caller.token && !grant.consumer &&
                grant.operation == Service::ExactArrayIdentity &&
                rule.operation == Service::VolatileResult &&
                supports_service(Service::ExactArrayIdentity)) {
                const auto& source = scope.image(caller.image);
                const auto use = source.method(caller.token);
                if (caller.image != definition.image ||
                    !permitted_caller(source.tables(), use, Service::VolatileResult)) {
                    return Service::ExactArrayIdentity;
                }
                return Service::VolatileResult;
            }
            if (use_profile && rule.operation == Service::InlineBorrow && caller.token &&
                caller.image == definition.image &&
                permitted_caller(tables, image.method(caller.token), Service::VolatileBorrow)) {
                return Service::VolatileBorrow;
            }
            if (use_profile && rule.operation == Service::ReinterpretByRef && caller.token &&
                caller.image == definition.image &&
                permitted_caller(tables, image.method(caller.token), Service::VolatileView)) {
                return Service::VolatileView;
            }
            // The inline-buffer and raw-byte views have different runtime
            // bounds. Their callers share Unsafe.As, never their grants.
            if (use_profile && rule.operation == Service::ReinterpretByRef && caller.token &&
                caller.image == definition.image &&
                permitted_caller(tables, image.method(caller.token), Service::InlineElement)) {
                return Service::InlineElement;
            }
            // Do not expose a MethodTable pointer. Only the complete certified
            // producer/consumer pair may become a boolean layout query.
            const bool allowed = use_profile
                ? (ordinary_service(rule.operation) ||
                   ((rule.operation == Service::SameAddress ||
                     rule.operation == Service::AddBytesNativeInt ||
                     rule.operation == Service::AddBytesNativeUInt ||
                     rule.operation == Service::NullLocation ||
                     rule.operation == Service::IsNullLocation) &&
                    references_query(scope, caller, definition, offset, remaining)) ||
                   (rule.operation == Service::BitwiseEquatable && caller.token &&
                    caller.image == definition.image &&
                    references_query(scope, caller, definition, offset, remaining)) ||
                   (caller.token && caller.image == definition.image &&
                    (permitted_caller(tables, image.method(caller.token), rule.operation) ||
                     (rule.operation == Service::WriteUnaligned &&
                      is_bitconverter_write_caller(scope, caller) &&
                      (offset == unknown_offset || offset == bitconverter_write_offset(scope, caller))))))
                : (grant.operation == rule.operation && rule.operation != Service::MonitorEnter &&
                   rule.operation != Service::MonitorExit && rule.operation != Service::FastAllocateString &&
                   rule.operation != Service::AtomicExchangeAdd && rule.operation != Service::IsNullLocation &&
                   rule.operation != Service::NullLocation &&
                   rule.operation != Service::ExchangeObject && rule.operation != Service::CompareExchangeObject &&
                   rule.operation != Service::VolatileResult && rule.operation != Service::PollGc &&
                   rule.operation != Service::MoveBytes && rule.operation != Service::MoveReferences &&
                   rule.operation != Service::InlineBorrow && rule.operation != Service::RefuseFailFast &&
                   rule.operation != Service::BitwiseEquatable && rule.operation != Service::GetAssemblyIfExists &&
                   rule.operation != Service::ArgIteratorInit && rule.operation != Service::ArgIteratorNext &&
                   rule.operation != Service::ArgIteratorNextType &&
                   rule.operation != Service::TryIdentityHash && rule.operation != Service::IdentityHash &&
                   rule.operation != Service::IdentityHashBorrow &&
                   rule.operation != Service::RvaFieldData && rule.operation != Service::ClearBytes &&
                   rule.operation != Service::TypeEquivalent && rule.operation != Service::PrimitiveElement &&
                   rule.operation != Service::ArrayElementCorType && rule.operation != Service::BoxValue &&
                   rule.operation != Service::ProbabilisticCharSearch);
            if (!allowed ||
                (rule.operation == Service::ContainsGcPointers) != (grant.consumer != 0)) {
                throw Failure{Error::Unsupported, "Service use is not authorized",
                              tables.file_offset(token), unknown_offset, token};
            }
            if (grant.consumer) {
                const auto use = image.method(grant.consumer);
                if (!matches(tables, use, contains_pointers) || !valid_form(tables, use, contains_pointers) ||
                    !method_table_fields(scope, definition.image).flags) {
                    throw Failure{Error::Unsupported, "Unapproved method table consumer",
                                  tables.file_offset(grant.consumer), unknown_offset, grant.consumer};
                }
            }
            return rule.operation;
        }
        if (const auto math = classify_math_intrinsic(scope, definition); math.op != MathOp::None) {
            if (!use_profile && (grant.operation != Service::MathIntrinsic || grant.consumer)) {
                throw Failure{Error::Unsupported, "Service use is not authorized",
                              tables.file_offset(token), unknown_offset, token};
            }
            return Service::MathIntrinsic;
        }
        if (const auto sc = classify_math_sincos(scope, definition); sc.op != MathOp::None) {
            if (!use_profile && (grant.operation != Service::MathSinCos || grant.consumer)) {
                throw Failure{Error::Unsupported, "Service use is not authorized",
                              tables.file_offset(token), unknown_offset, token};
            }
            return Service::MathSinCos;
        }
        if (const auto simd = classify_simd_op(scope, definition); simd != SimdOp::None) {
            const auto op = simd_service_for(simd);
            if (!use_profile && (grant.operation != op || grant.consumer)) {
                throw Failure{Error::Unsupported, "Service use is not authorized",
                              tables.file_offset(token), unknown_offset, token};
            }
            return op;
        }
        if (caller == definition && offset == float_to_int_native_self_call_offset &&
            classify_float_to_int_native(scope, definition).matched) {
            if (!use_profile) {
                throw Failure{Error::Unsupported, "Service use is not authorized",
                              tables.file_offset(token), unknown_offset, token};
            }
            return Service::FloatToIntegerNative;
        }
        // Any unbound CoreLib static method whose body (or live self-call branch)
        // simply reloads its parameters and tail-calls itself is an unbound JIT
        // intrinsic stub. Refuse it cleanly at Stage 8 rather than recursing.
        if (forwards_to_self(image, method) ||
            (caller == definition &&
             forwards_branch_to_self(image, method, offset, remaining, caller))) {
            throw Failure{Error::Unsupported, "Required CoreLib intrinsic is not bound",
                          tables.file_offset(token), unknown_offset, token};
        }
        for (const auto& required : required_intrinsics) {
            if (matches(tables, method, required)) {
                throw Failure{Error::Unsupported, "Required CoreLib intrinsic is not bound",
                              tables.file_offset(token), unknown_offset, token};
            }
        }
    }
    // Never route unrecognized imports, runtime/native implementations or
    // abstract declarations into either a VM service or the IL interpreter.
    if (!method.rva || (method.flags & 0x2400) || (method.impl_flags & 0x1007)) {
        throw Failure{Error::Unsupported, "No verified service or managed body",
                      image.tables().file_offset(token), unknown_offset, token};
    }
    return Service::Managed;
}

}  // namespace

detail::MethodTableFields detail::inspect_method_table(const CliTables& tables, std::uint32_t owner) {
    // II.22.16 FieldLayout indexes a Field by RID. The explicitly overlaid
    // ushort and uint at zero are distinct declarations, not interchangeable.
    const auto rid = owner & 0xffffffu;
    if ((owner >> 24) != 2 || !rid || rid > tables.rows(2) ||
        (tables.column(owner, 0) & 0x18u) != 0x10u ||
        tables.string(tables.column(owner, 1)) != "MethodTable" ||
        tables.string(tables.column(owner, 2)) != compiler_services) return {};

    const auto first = tables.column(owner, 4);
    const auto end = rid == tables.rows(2) ? tables.rows(4) + 1 : tables.column(owner + 1, 4);
    MethodTableFields fields;
    for (auto i = first; i < end; ++i) {
        const auto field = 0x04000000u | i;
        const auto name = tables.string(tables.column(field, 1));
        const auto flags = tables.column(field, 0);
        const auto signature = tables.blob(tables.column(field, 2));
        if (name == "ComponentSize") {
            if (fields.component_size || flags != 6 || !matches_hex(signature, "0607")) return {};
            fields.component_size = field;
        } else if (name == "Flags") {
            if (fields.flags || flags != 1 || !matches_hex(signature, "0609")) return {};
            fields.flags = field;
        } else if (name == "BaseSize") {
            if (fields.base_size || flags != 6 || !matches_hex(signature, "0609")) return {};
            fields.base_size = field;
        }
    }
    if (!fields.component_size || !fields.flags || !fields.base_size) return {};
    bool component = false, flags = false, base = false;
    for (std::uint32_t i = 1; i <= tables.rows(16); ++i) {
        const auto row = 0x10000000u | i;
        const auto field = 0x04000000u | tables.column(row, 1);
        if (field == fields.component_size) {
            if (component || tables.column(row, 0) != 0) return {};
            component = true;
        } else if (field == fields.flags) {
            if (flags || tables.column(row, 0) != 0) return {};
            flags = true;
        } else if (field == fields.base_size) {
            if (base || tables.column(row, 0) != 4) return {};
            base = true;
        }
    }
    return component && flags && base ? fields : MethodTableFields{};
}

bool supports_service(Service operation) noexcept {
    if (ordinary_service(operation)) {
        return operation != Service::Collect;
    }
    switch (operation) {
    case Service::WindowsThreadId:
        return pal::windows_thread_id_available;
    case Service::WindowsTickCount64:
        return pal::windows_tick_count64_available;
    case Service::AtomicIntegerView:
    case Service::ClearBytes:
    case Service::ExactArrayIdentity:
    case Service::MetadataView:
    case Service::MetadataFlags:
    case Service::RawObjectData:
    case Service::RawObjectView:
    case Service::EnumIntegerView:
    case Service::PrimitiveElement:
    case Service::TypeEquivalent:
    case Service::StageZeroWindow:
    case Service::ArgIteratorInit:
    case Service::ArgIteratorNext:
    case Service::ArgIteratorNextType:
    case Service::TryIdentityHash:
    case Service::IdentityHashBorrow:
    case Service::IdentityHash:
    case Service::ArrayTypeView:
    case Service::ArrayAssignmentQuery:
    case Service::VolatileResult:
    case Service::VolatileBorrow:
    case Service::VolatileView:
    case Service::NullLocation:
    case Service::IsNullLocation:
    case Service::ExchangeObject:
    case Service::CompareExchangeObject:
    case Service::AtomicExchangeAdd:
    case Service::InlineElement:
    case Service::InlineBorrow:
    case Service::BitwiseEquatable:
    case Service::FieldSpanData:
    case Service::FieldSpanCast:
    case Service::InitializeArrayData:
    case Service::RvaFieldAddress:
    case Service::ArrayTypeMismatch:
    case Service::ArrayDifferentType:
    case Service::ArraySameType:
    case Service::ArrayIsVector:
    case Service::ArrayContainsReferences:
    case Service::ArrayComponentSize:
    case Service::ArrayRawView:
    case Service::ArrayLength:
    case Service::ArrayPayload:
    case Service::ArrayMultiDimensionalRank:
    case Service::AddressAlignment:
    case Service::MonitorEnter:
    case Service::MonitorExit:
    case Service::ReinterpretByRef:
    case Service::ReinterpretValue:
    case Service::SpanCovariance:
    case Service::ReadonlyBytes:
    case Service::IdentityByRef:
    case Service::AtomicReferenceView:
    case Service::ReadUnaligned:
    case Service::WriteUnaligned:
    case Service::MoveReferences:
    case Service::MoveBytes:
    case Service::ByteDistance:
    case Service::SameAddress:
    case Service::AddBytesNativeInt:
    case Service::AddBytesNativeUInt:
    case Service::ProbabilisticCharSearch:
    case Service::BitCastIdentityView:
    case Service::BitCastIdentity:
    case Service::ReadonlyByteWiden:
    case Service::BoxedPrimitiveData:
    case Service::BoxedPrimitiveView:
    case Service::ArrayElementReinterpret:
    case Service::ArrayPrimitiveAssignmentQuery:
    case Service::ArrayGetValueQuery:
    case Service::MatrixImplView:
    case Service::MatrixReadonlyBorrow:
    case Service::MatrixReadonlyImplView:
    case Service::FloatToIntegerNative:
    case Service::GuidReadonlyIntView:
    case Service::GuidReadonlyAddInt:
    case Service::SameRootByteOffset:
    case Service::ReadonlySpanGetReference:
    case Service::ArrayRawDataReference:
        return true;
    default:
        return false;
    }
}

// A matching signature alone cannot reinstate a withdrawn declaration.
static bool registered_projection(const types::BindingScope& scope, types::Definition method, Service operation) {
    for (const auto& rule : rules) {
        if (rule.operation == operation && declaration(scope, method, rule)) {
            return operation != method_table.operation || method_table_fields(scope, method.image).flags;
        }
    }
    return false;
}

bool matches_bitwise_query(const types::BindingScope& scope, types::Definition method) {
    return supports_service(Service::BitwiseEquatable) &&
           registered_projection(scope, method, Service::BitwiseEquatable);
}

bool matches_skip_init(const types::BindingScope& scope, types::Definition method) {
    return supports_service(Service::SkipInit) && declaration(scope, method, skip_init);
}

bool matches_inline_projection(const types::BindingScope& scope, types::Definition method, Service expected) {
    if (expected != Service::InlineElement && expected != Service::InlineBorrow) return false;
    const auto operation = expected == Service::InlineElement ? Service::ReinterpretByRef : Service::InlineBorrow;
    return supports_service(operation) && supports_service(expected) && registered_projection(scope, method, operation);
}

bool atomic_integer_wrapper(const types::BindingScope& scope, types::Definition caller) {
    if (caller.image != scope.core_library() || !scope.is_framework(caller.image)) return false;
    const auto& image = scope.image(caller.image);
    return target_build(image.tables()) &&
           permitted_caller(image.tables(), image.method(caller.token), Service::AtomicExchangeAdd);
}

bool atomic_object_wrapper(const types::BindingScope& scope, types::Definition caller, bool compare) {
    if (caller.image != scope.core_library() || !scope.is_framework(caller.image)) return false;
    const auto& image = scope.image(caller.image);
    const auto op = compare ? Service::CompareExchangeObject : Service::ExchangeObject;
    return target_build(image.tables()) && permitted_caller(image.tables(), image.method(caller.token), op);
}

bool matches_array_identity(const types::BindingScope& scope, types::Definition caller,
                            types::Definition method) {
    if (!matches_array_projection(scope, method, Service::ArrayRawView)) return false;
    return classify(scope, method, {Service::ExactArrayIdentity}, false, caller) ==
           Service::ExactArrayIdentity;
}

MetadataMember metadata_member(const types::BindingScope& scope, types::Definition member) {
    if (member.image != scope.core_library() || !scope.is_framework(member.image)) {
        return MetadataMember::Other;
    }
    if ((member.token >> 24) == 4) {
        return matches_array_projection(scope, member, Service::MetadataFlags)
            ? MetadataMember::Flags : MetadataMember::Other;
    }
    constexpr Rule has{compiler_services, "MethodTable", "get_HasTypeEquivalence", "200002",
                       0x886, 0, Service::Managed};
    constexpr Rule compare{compiler_services, "RuntimeHelpers", "AreTypesEquivalent",
                           "0002020f119c340f119c34", 0x93, 0, Service::Managed};
    if (registered_projection(scope, member, method_table.operation)) return MetadataMember::View;
    if (declaration(scope, member, has)) return MetadataMember::HasEquivalence;
    if (declaration(scope, member, compare)) return MetadataMember::Compare;
    if (registered_projection(scope, member, Service::PrimitiveElement)) return MetadataMember::Primitive;
    if (registered_projection(scope, member, Service::TypeEquivalent)) return MetadataMember::Import;
    return MetadataMember::Other;
}

bool matches_array_projection(const types::BindingScope& scope, types::Definition member,
                              Service expected) {
    if (expected == Service::ArrayTypeView) {
        return registered_projection(scope, member, method_table.operation);
    }
    if (member.image != scope.core_library() || !scope.is_framework(member.image)) {
        return false;
    }
    const auto& image = scope.image(member.image);
    const auto& tables = image.tables();
    if (!target_build(tables)) {
        return false;
    }
    const auto rid = member.token & 0xffffff;
    if (rid == 0) {
        return false;
    }
    if ((member.token >> 24) == 6 && rid <= tables.rows(6)) {
        const auto method = image.method(member.token);
        for (const auto& rule : array_projections) {
            if (rule.operation == expected && matches(tables, method, rule) && valid_form(tables, method, rule)) {
                return true;
            }
        }
    }
    if ((member.token >> 24) == 4 && rid <= tables.rows(4)) {
        if (expected == Service::MetadataFlags || expected == Service::ArrayComponentSize ||
            expected == Service::CloneBaseSize) {
            const auto fields = method_table_fields(scope, member.image);
            if (expected == Service::MetadataFlags) return fields.flags == member.token;
            if (expected == Service::CloneBaseSize) return fields.base_size == member.token;
            return fields.component_size == member.token;
        }
        for (const auto& rule : field_projections) {
            if (rule.operation != expected) {
                continue;
            }
            const auto owner = scope.find_type(member.image, rule.name_space, rule.type).token;
            const auto end = (owner & 0xffffff) == tables.rows(2)
                ? tables.rows(4) + 1 : tables.column(owner + 1, 4);
            return rid >= tables.column(owner, 4) && rid < end &&
                   tables.column(member.token, 0) == rule.flags &&
                   tables.string(tables.column(member.token, 1)) == rule.name &&
                   matches_hex(tables.blob(tables.column(member.token, 2)), rule.signature);
        }
    }
    return false;
}

Service object_type_operation(const types::BindingScope& scope, types::Definition caller,
                              types::Definition method, std::uint32_t offset) {
    if (caller.token != 0x060006eb || caller.image != method.image ||
        classify_service(scope, caller, {Service::ObjectGetType}) != Service::ObjectGetType) {
        return Service::Managed;
    }
    // Only this straight-line pair consumes MethodTable*. Keep the receiver
    // in a tracked reference slot until the VM resolves its type. Never let
    // a native pointer reach IL or interpret CoreCLR fields on our heap.
    constexpr Rule consumer = {"System", "RuntimeTypeHandle", "GetRuntimeType",
                               "00011282d40f119c34", 0x93, 0x100, Service::ResolveRuntimeType};
    const types::Definition first{caller.image, 0x0600811b};
    const types::Definition second{caller.image, 0x060006fc};
    const auto& image = scope.image(caller.image);
    if (!registered_projection(scope, first, method_table.operation) || !declaration(scope, second, consumer) ||
        !matches_hex(image.body(caller.token).il, "02281b81000628fc0600060228e00500062a") ||
        !matches_hex(image.body(first.token).il, "02281b8100062a") ||
        !matches_hex(image.body(second.token).il, "027b0b1600042866810006252d07260228f90600062a")) {
        return Service::Managed;
    }
    if (offset == 1 && method == first) {
        return Service::TypeReceiver;
    }
    return offset == 6 && method == second ? consumer.operation : Service::Managed;
}

bool matches_string_constructor(const types::BindingScope& scope, types::Definition method, bool factory) {
    return declaration(scope, method, factory ? string_factory : string_ctor);
}

bool matches_array_string_constructor(const types::BindingScope& scope, types::Definition method, bool factory) {
    return declaration(scope, method, factory ? array_string_factory_decl : array_string_ctor);
}

bool matches_managed_string_constructor(const types::BindingScope& scope, types::Definition method, bool factory) {
    return declaration(scope, method, factory ? array_slice_string_factory_decl : array_slice_string_ctor) ||
           declaration(scope, method, factory ? repeat_char_string_factory_decl : repeat_char_string_ctor);
}

bool matches_string_allocator(const types::BindingScope& scope, types::Definition method) {
    return declaration(scope, method, string_allocator);
}

bool has_writable_reinterpret_grant(const types::BindingScope& scope, types::Definition caller) {
    if (!caller.token || (caller.token >> 24) != 6 ||
        scope.core_library() != caller.image || !scope.is_framework(caller.image)) {
        return false;
    }
    const auto& image = scope.image(caller.image);
    const auto& tables = image.tables();
    if (!target_build(tables)) {
        return false;
    }
    const auto method = image.method(caller.token);
    return permitted_caller(tables, method, Service::ReinterpretByRef) ||
           permitted_caller(tables, method, Service::VolatileView) ||
           permitted_caller(tables, method, Service::InlineElement);
}

bool volatile_readonly_receiver(const types::BindingScope& scope, types::Definition method) {
    if (!method.token || (method.token >> 24) != 6 ||
        scope.core_library() != method.image || !scope.is_framework(method.image)) {
        return false;
    }
    const auto& image = scope.image(method.image);
    const auto& tables = image.tables();
    if (!target_build(tables)) {
        return false;
    }
    return permitted_caller(tables, image.method(method.token), Service::VolatileBorrow);
}

bool is_volatile_wrapper(const types::BindingScope& scope, types::Definition method) {
    if (!method.token || (method.token >> 24) != 6 ||
        scope.core_library() != method.image || !scope.is_framework(method.image)) {
        return false;
    }
    const auto& image = scope.image(method.image);
    const auto& tables = image.tables();
    if (!target_build(tables)) {
        return false;
    }
    return permitted_caller(tables, image.method(method.token), Service::VolatileView);
}

Service classify_service(const types::BindingScope& scope, types::Definition method) {
    return classify(scope, method, {}, true);
}

Service classify_service(const types::BindingScope& scope, types::Definition method, ServiceGrant grant) {
    return classify(scope, method, grant, false);
}

Service classify_service_at(const types::BindingScope& scope, types::Definition caller,
                            types::Definition method) {
    return classify(scope, method, {}, true, caller);
}

Service classify_planned_service(const types::BindingScope& scope, types::Definition caller,
                                 types::Definition method, std::uint32_t offset, std::uint32_t& remaining) {
    return classify(scope, method, {}, true, caller, offset, &remaining);
}

void validate_collection(std::int32_t generation, std::int32_t mode, std::uint32_t low_memory_pressure) {
    // This collector supports a synchronous full collection only. The bool
    // has already been normalized to uint8 by the original managed wrapper.
    if (generation != -1 || mode != 2 || low_memory_pressure != 0) {
        throw Failure{Error::Unsupported, "Unsupported GC collection parameters"};
    }
}

}  // namespace novaclr::bcl::net10
