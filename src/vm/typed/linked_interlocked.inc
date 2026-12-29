// Included at file scope in src/vm/managed_calls.cpp.
#include "vm/typed/enum_bind.h"
#include "vm/typed/linked_interlocked.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace novaclr::vm::typed {

bool LinkedInterlocked::process_wide_barrier() noexcept {
#ifdef _WIN32
    ::FlushProcessWriteBuffers();
    return true;
#else
    return false;
#endif
}

namespace {

std::string interlocked_hex(const Module& core, metadata::FileRange range) {
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    if (range.size > 64) return {};
    result.reserve(range.size * 2);
    for (size_t i = 0; i < range.size; ++i) {
        const auto b = core.image.bytes.at(range.offset + i);
        result += hex[b >> 4];
        result += hex[b & 15];
    }
    return result;
}

std::string interlocked_owner(const Module& core, uint32_t type) {
    const auto& t = core.tables;
    const auto row = type & 0xffffffu;
    const auto enclosing = core.classes.at(type).enclosing;
    const std::string name(t.string(t.get(2, row, 1)));
    if (enclosing) return interlocked_owner(core, enclosing) + "+" + name;
    const std::string ns(t.string(t.get(2, row, 2)));
    return ns.empty() ? name : ns + "." + name;
}

void interlocked_qcall_import(const Module& core, const Method& method) {
    const auto& t = core.tables;
    unsigned found = 0;
    for (uint32_t i = 1; i <= t.count(28); ++i) {
        if (t.get(28, i, 1) != (((method.token & 0xffffffu) << 1) | 1u)) continue;
        const auto library = t.get(28, i, 3);
        if (!library || library > t.count(26) || t.get(28, i, 0) != 0x101u ||
            t.string(t.get(26, library, 0)) != "QCall" ||
            t.string(t.get(28, i, 2)) != "Interlocked_MemoryBarrierProcessWide")
            throw metadata::ParseError{4, method.signature_offset, "unexpected Interlocked QCall import"};
        ++found;
    }
    if (found != 1)
        throw metadata::ParseError{4, method.signature_offset, "invalid Interlocked QCall import count"};
}

bool interlocked_volatile_field(LinkedInterlocked::Field f) noexcept {
    using F = LinkedInterlocked::Field;
    return f >= F::VolBool && f <= F::VolObj;
}

}  // namespace

bool LinkedInterlocked::Graph::is_self_intrinsic(Routine id) noexcept {
    using R = Routine;
    switch (id) {
    case R::ExchI4: case R::ExchI8:
    case R::CasI4: case R::CasI8:
    case R::ExchAddI4: case R::ExchAddI8:
    case R::ExchU1: case R::ExchU2:
    case R::CasU1: case R::CasU2:
    case R::MemBarrier:
    case R::VolReadBarrier: case R::VolWriteBarrier:
        return true;
    default:
        return false;
    }
}

bool LinkedInterlocked::candidate(std::string_view assembly, std::string_view type,
                                  std::string_view name) noexcept {
    if (assembly != atomic_threading_assembly) return false;
    if (type == "System.Threading.Interlocked") {
        return name == "Increment" || name == "Decrement" || name == "Add" ||
               name == "Exchange" || name == "CompareExchange" || name == "Read" ||
               name == "And" || name == "Or" || name == "MemoryBarrier" ||
               name == "MemoryBarrierProcessWide";
    }
    if (type == "System.Threading.Volatile") {
        return name == "Read" || name == "Write" ||
               name == "ReadBarrier" || name == "WriteBarrier";
    }
    return false;
}

LinkedInterlocked::GenericArg LinkedInterlocked::describe_generic(const Module& source, Type type, uint8_t tag) {
    GenericArg arg{};
    arg.type = type;
    // Check local enum value types BEFORE primitive tags because an enum shares
    // its underlying CLI tag in Call::id while remaining Type.IsEnum == true, IsPrimitive == false.
    if (const auto etag = enum_slot_storage(source, type)) {
        arg.valid = true;
        arg.is_value_type = true;
        arg.is_enum = true;
        arg.element_tag = etag;
        arg.is_signed = (etag == 4 || etag == 6 || etag == 8 || etag == 10);
        arg.size_bytes = (etag <= 5) ? 1u : (etag <= 7) ? 2u : (etag <= 9) ? 4u : 8u;
        return arg;
    }
    // Primitive value types
    switch (tag) {
    case 2: case 5: // bool, byte
        arg.valid = true; arg.is_value_type = true; arg.is_primitive = true;
        arg.is_signed = false; arg.size_bytes = 1; arg.element_tag = tag;
        return arg;
    case 4: // sbyte
        arg.valid = true; arg.is_value_type = true; arg.is_primitive = true;
        arg.is_signed = true; arg.size_bytes = 1; arg.element_tag = tag;
        return arg;
    case 3: case 7: // char, ushort
        arg.valid = true; arg.is_value_type = true; arg.is_primitive = true;
        arg.is_signed = false; arg.size_bytes = 2; arg.element_tag = tag;
        return arg;
    case 6: // short
        arg.valid = true; arg.is_value_type = true; arg.is_primitive = true;
        arg.is_signed = true; arg.size_bytes = 2; arg.element_tag = tag;
        return arg;
    case 8: case 9: case 12: // int, uint, float
        arg.valid = true; arg.is_value_type = true; arg.is_primitive = true;
        arg.is_signed = (tag == 8); arg.size_bytes = 4; arg.element_tag = tag;
        return arg;
    case 10: case 11: case 13: // long, ulong, double
        arg.valid = true; arg.is_value_type = true; arg.is_primitive = true;
        arg.is_signed = (tag == 10); arg.size_bytes = 8; arg.element_tag = tag;
        return arg;
    case 0x18: case 0x19: // nint, nuint
        arg.valid = true; arg.is_value_type = true; arg.is_primitive = true;
        arg.is_signed = (tag == 0x18); arg.size_bytes = static_cast<uint8_t>(sizeof(void*));
        arg.element_tag = tag;
        return arg;
    default: break;
    }
    // Reference types (object, string, class, delegate, array)
    if (type.kind == Kind::Object || type.kind == Kind::String || type.kind == Kind::Delegate ||
        type.kind == Kind::Array || type.kind == Kind::ObjectArray || type.kind == Kind::StringArray ||
        type.kind == Kind::ByteArray || type.kind == Kind::CharArray || type.kind == Kind::LongArray ||
        type.kind == Kind::ULongArray || type.kind == Kind::SingleArray || type.kind == Kind::DoubleArray ||
        type.kind == Kind::U32Array || type.kind == Kind::I8Array || type.kind == Kind::I16Array ||
        type.kind == Kind::U16Array || type.kind == Kind::BooleanArray || type.kind == Kind::StructArray) {
        arg.valid = true;
        arg.is_value_type = false;
        arg.element_tag = type.kind == Kind::String ? 0x0eu : 0x1cu;
        return arg;
    }
    // Non-primitive local struct (for CoreLib Exchange<T>/CompareExchange<T> NotSupportedException path)
    if (type.kind == Kind::Struct && (type.token >> 24) == 2) {
        arg.valid = true;
        arg.is_value_type = true;
        arg.is_primitive = false;
        arg.is_enum = false;
        arg.size_bytes = 0;
        return arg;
    }
    return arg;
}

LinkedInterlocked::Graph::Graph(const Module& core_module) : core(core_module) {
    using R = Routine;
    using F = Field;
    struct Target {
        R id;
        const char* type;
        const char* name;
        const char* signature;
        uint32_t flags;
        uint32_t impl;
        bool decode_body;
    };
    static constexpr Target targets[] = {
        // System.Threading.Interlocked (57)
        {R::IncI4, "System.Threading.Interlocked", "Increment", "0001081008", 0x0096, 0x0000, true},
        {R::IncI8, "System.Threading.Interlocked", "Increment", "00010a100a", 0x0096, 0x0000, true},
        {R::DecI4, "System.Threading.Interlocked", "Decrement", "0001081008", 0x0096, 0x0000, true},
        {R::DecI8, "System.Threading.Interlocked", "Decrement", "00010a100a", 0x0096, 0x0000, true},
        {R::ExchI4, "System.Threading.Interlocked", "Exchange", "000208100808", 0x0096, 0x0100, true},
        {R::ExchI8, "System.Threading.Interlocked", "Exchange", "00020a100a0a", 0x0096, 0x0100, true},
        {R::ExchObj, "System.Threading.Interlocked", "Exchange", "00021c101c1c", 0x0096, 0x0100, true},
        {R::ExchObjICall, "System.Threading.Interlocked", "ExchangeObject", "00021c101c1c", 0x0091, 0x1000, false},
        {R::CasI4, "System.Threading.Interlocked", "CompareExchange", "00030810080808", 0x0096, 0x0100, true},
        {R::CasI8, "System.Threading.Interlocked", "CompareExchange", "00030a100a0a0a", 0x0096, 0x0100, true},
        {R::CasObj, "System.Threading.Interlocked", "CompareExchange", "00031c101c1c1c", 0x0096, 0x0100, true},
        {R::CasObjICall, "System.Threading.Interlocked", "CompareExchangeObject", "00031c101c1c1c", 0x0091, 0x1000, false},
        {R::AddI4, "System.Threading.Interlocked", "Add", "000208100808", 0x0096, 0x0000, true},
        {R::AddI8, "System.Threading.Interlocked", "Add", "00020a100a0a", 0x0096, 0x0000, true},
        {R::ExchAddI4, "System.Threading.Interlocked", "ExchangeAdd", "000208100808", 0x0091, 0x0100, true},
        {R::ExchAddI8, "System.Threading.Interlocked", "ExchangeAdd", "00020a100a0a", 0x0091, 0x0100, true},
        {R::ReadI8, "System.Threading.Interlocked", "Read", "00010a100a", 0x0096, 0x0000, true},
        {R::MemBarrierProcWideQCall, "System.Threading.Interlocked", "_MemoryBarrierProcessWide", "000001", 0x2091, 0x0080, false},
        {R::MemBarrierProcWide, "System.Threading.Interlocked", "MemoryBarrierProcessWide", "000001", 0x0096, 0x0000, true},
        {R::IncU4, "System.Threading.Interlocked", "Increment", "0001091009", 0x0096, 0x0100, true},
        {R::IncU8, "System.Threading.Interlocked", "Increment", "00010b100b", 0x0096, 0x0100, true},
        {R::DecU4, "System.Threading.Interlocked", "Decrement", "0001091009", 0x0096, 0x0100, true},
        {R::DecU8, "System.Threading.Interlocked", "Decrement", "00010b100b", 0x0096, 0x0100, true},
        {R::ExchI1, "System.Threading.Interlocked", "Exchange", "000204100404", 0x0096, 0x0100, true},
        {R::ExchI2, "System.Threading.Interlocked", "Exchange", "000206100606", 0x0096, 0x0100, true},
        {R::ExchU1, "System.Threading.Interlocked", "Exchange", "000205100505", 0x0096, 0x0100, true},
        {R::ExchU2, "System.Threading.Interlocked", "Exchange", "000207100707", 0x0096, 0x0100, true},
        {R::ExchU4, "System.Threading.Interlocked", "Exchange", "000209100909", 0x0096, 0x0100, true},
        {R::ExchU8, "System.Threading.Interlocked", "Exchange", "00020b100b0b", 0x0096, 0x0100, true},
        {R::ExchR4, "System.Threading.Interlocked", "Exchange", "00020c100c0c", 0x0096, 0x0100, true},
        {R::ExchR8, "System.Threading.Interlocked", "Exchange", "00020d100d0d", 0x0096, 0x0100, true},
        {R::ExchI, "System.Threading.Interlocked", "Exchange", "000218101818", 0x0096, 0x0100, true},
        {R::ExchU, "System.Threading.Interlocked", "Exchange", "000219101919", 0x0096, 0x0100, true},
        {R::ExchGeneric, "System.Threading.Interlocked", "Exchange", "1001021e00101e001e00", 0x0096, 0x0100, true},
        {R::CasI1, "System.Threading.Interlocked", "CompareExchange", "00030410040404", 0x0096, 0x0100, true},
        {R::CasI2, "System.Threading.Interlocked", "CompareExchange", "00030610060606", 0x0096, 0x0100, true},
        {R::CasU1, "System.Threading.Interlocked", "CompareExchange", "00030510050505", 0x0096, 0x0100, true},
        {R::CasU2, "System.Threading.Interlocked", "CompareExchange", "00030710070707", 0x0096, 0x0100, true},
        {R::CasU4, "System.Threading.Interlocked", "CompareExchange", "00030910090909", 0x0096, 0x0100, true},
        {R::CasU8, "System.Threading.Interlocked", "CompareExchange", "00030b100b0b0b", 0x0096, 0x0100, true},
        {R::CasR4, "System.Threading.Interlocked", "CompareExchange", "00030c100c0c0c", 0x0096, 0x0100, true},
        {R::CasR8, "System.Threading.Interlocked", "CompareExchange", "00030d100d0d0d", 0x0096, 0x0100, true},
        {R::CasI, "System.Threading.Interlocked", "CompareExchange", "00031810181818", 0x0096, 0x0100, true},
        {R::CasU, "System.Threading.Interlocked", "CompareExchange", "00031910191919", 0x0096, 0x0100, true},
        {R::CasGeneric, "System.Threading.Interlocked", "CompareExchange", "1001031e00101e001e001e00", 0x0096, 0x0100, true},
        {R::AddU4, "System.Threading.Interlocked", "Add", "000209100909", 0x0096, 0x0100, true},
        {R::AddU8, "System.Threading.Interlocked", "Add", "00020b100b0b", 0x0096, 0x0100, true},
        {R::ReadU8, "System.Threading.Interlocked", "Read", "00010b100b", 0x0096, 0x0100, true},
        {R::AndI4, "System.Threading.Interlocked", "And", "000208100808", 0x0096, 0x0100, true},
        {R::AndU4, "System.Threading.Interlocked", "And", "000209100909", 0x0096, 0x0100, true},
        {R::AndI8, "System.Threading.Interlocked", "And", "00020a100a0a", 0x0096, 0x0100, true},
        {R::AndU8, "System.Threading.Interlocked", "And", "00020b100b0b", 0x0096, 0x0100, true},
        {R::OrI4, "System.Threading.Interlocked", "Or", "000208100808", 0x0096, 0x0100, true},
        {R::OrU4, "System.Threading.Interlocked", "Or", "000209100909", 0x0096, 0x0100, true},
        {R::OrI8, "System.Threading.Interlocked", "Or", "00020a100a0a", 0x0096, 0x0100, true},
        {R::OrU8, "System.Threading.Interlocked", "Or", "00020b100b0b", 0x0096, 0x0100, true},
        {R::MemBarrier, "System.Threading.Interlocked", "MemoryBarrier", "000001", 0x0096, 0x0000, true},
        // System.Threading.Volatile (30)
        {R::VolReadBool, "System.Threading.Volatile", "Read", "0001021002", 0x0096, 0x0000, true},
        {R::VolWriteBool, "System.Threading.Volatile", "Write", "000201100202", 0x0096, 0x0000, true},
        {R::VolReadU1, "System.Threading.Volatile", "Read", "0001051005", 0x0096, 0x0000, true},
        {R::VolWriteU1, "System.Threading.Volatile", "Write", "000201100505", 0x0096, 0x0000, true},
        {R::VolReadR8, "System.Threading.Volatile", "Read", "00010d100d", 0x0096, 0x0000, true},
        {R::VolWriteR8, "System.Threading.Volatile", "Write", "000201100d0d", 0x0096, 0x0000, true},
        {R::VolReadI2, "System.Threading.Volatile", "Read", "0001061006", 0x0096, 0x0000, true},
        {R::VolWriteI2, "System.Threading.Volatile", "Write", "000201100606", 0x0096, 0x0000, true},
        {R::VolReadI4, "System.Threading.Volatile", "Read", "0001081008", 0x0096, 0x0000, true},
        {R::VolWriteI4, "System.Threading.Volatile", "Write", "000201100808", 0x0096, 0x0000, true},
        {R::VolReadI8, "System.Threading.Volatile", "Read", "00010a100a", 0x0096, 0x0000, true},
        {R::VolWriteI8, "System.Threading.Volatile", "Write", "000201100a0a", 0x0096, 0x0000, true},
        {R::VolReadI, "System.Threading.Volatile", "Read", "0001181018", 0x0096, 0x0000, true},
        {R::VolWriteI, "System.Threading.Volatile", "Write", "000201101818", 0x0096, 0x0000, true},
        {R::VolReadI1, "System.Threading.Volatile", "Read", "0001041004", 0x0096, 0x0000, true},
        {R::VolWriteI1, "System.Threading.Volatile", "Write", "000201100404", 0x0096, 0x0000, true},
        {R::VolReadR4, "System.Threading.Volatile", "Read", "00010c100c", 0x0096, 0x0000, true},
        {R::VolWriteR4, "System.Threading.Volatile", "Write", "000201100c0c", 0x0096, 0x0000, true},
        {R::VolReadU2, "System.Threading.Volatile", "Read", "0001071007", 0x0096, 0x0000, true},
        {R::VolWriteU2, "System.Threading.Volatile", "Write", "000201100707", 0x0096, 0x0000, true},
        {R::VolReadU4, "System.Threading.Volatile", "Read", "0001091009", 0x0096, 0x0000, true},
        {R::VolWriteU4, "System.Threading.Volatile", "Write", "000201100909", 0x0096, 0x0000, true},
        {R::VolReadU8, "System.Threading.Volatile", "Read", "00010b100b", 0x0096, 0x0000, true},
        {R::VolWriteU8, "System.Threading.Volatile", "Write", "000201100b0b", 0x0096, 0x0000, true},
        {R::VolReadU, "System.Threading.Volatile", "Read", "0001191019", 0x0096, 0x0000, true},
        {R::VolWriteU, "System.Threading.Volatile", "Write", "000201101919", 0x0096, 0x0000, true},
        {R::VolReadGeneric, "System.Threading.Volatile", "Read", "1001011e00101e00", 0x0096, 0x0000, true},
        {R::VolWriteGeneric, "System.Threading.Volatile", "Write", "10010201101e001e00", 0x0096, 0x0000, true},
        {R::VolReadBarrier, "System.Threading.Volatile", "ReadBarrier", "000001", 0x0096, 0x0000, true},
        {R::VolWriteBarrier, "System.Threading.Volatile", "WriteBarrier", "000001", 0x0096, 0x0000, true},
        // CoreLib IL helpers (18)
        {R::BitConvDoubleToI64, "System.BitConverter", "DoubleToInt64Bits", "00010a0d", 0x0096, 0x0000, true},
        {R::BitConvI64ToDouble, "System.BitConverter", "Int64BitsToDouble", "00010d0a", 0x0096, 0x0000, true},
        {R::ThrowNullRef, "System.ThrowHelper", "ThrowNullReferenceException", "000001", 0x0093, 0x0000, true},
        {R::SrArgNullArgNullRef, "System.SR", "get_Arg_NullArgumentNullRef", "00000e", 0x0893, 0x0000, true},
        {R::SrArgNullRef, "System.SR", "get_Arg_NullReferenceException", "00000e", 0x0893, 0x0000, true},
        {R::SrArgNotSupported, "System.SR", "get_Arg_NotSupportedException", "00000e", 0x0893, 0x0000, true},
        {R::SrNotSupportedRefEnumPrim, "System.SR", "get_NotSupported_ReferenceEnumOrPrimitiveTypeRequired", "00000e", 0x0893, 0x0000, true},
        {R::NreCtorMsg, "System.NullReferenceException", ".ctor", "2001010e", 0x1886, 0x0000, true},
        {R::NseCtorMsg, "System.NotSupportedException", ".ctor", "2001010e", 0x1886, 0x0000, true},
        {R::SysExCtorMsg, "System.SystemException", ".ctor", "2001010e", 0x1886, 0x0000, true},
        {R::ExCtorMsg, "System.Exception", ".ctor", "2001010e", 0x1886, 0x0000, true},
        {R::ExCtorEmpty, "System.Exception", ".ctor", "200001", 0x1886, 0x0000, true},
        {R::ExSetHResult, "System.Exception", "set_HResult", "20010108", 0x0886, 0x0000, true},
        {R::ObjectCtor, "System.Object", ".ctor", "200001", 0x1886, 0x0000, true},
        {R::TypeGetFromHandle, "System.Type", "GetTypeFromHandle", "000112832c11829c", 0x0096, 0x0000, true},
        {R::TypeGetIsValueType, "System.Type", "get_IsValueType", "200002", 0x0886, 0x0000, true},
        {R::TypeGetIsPrimitive, "System.Type", "get_IsPrimitive", "200002", 0x0886, 0x0000, true},
        {R::TypeGetIsEnum, "System.Type", "get_IsEnum", "200002", 0x09c6, 0x0000, true},
        // CoreLib VM service boundaries (9)
        {R::SrGetResourceString, "System.SR", "GetResourceString", "00010e0e", 0x0093, 0x0000, false},
        {R::UnsafeAsObj, "System.Runtime.CompilerServices.Unsafe", "As", "1001011e001c", 0x0096, 0x0100, false},
        {R::UnsafeAsRef2, "System.Runtime.CompilerServices.Unsafe", "As", "100201101e01101e00", 0x0096, 0x0100, false},
        {R::UnsafeBitCast, "System.Runtime.CompilerServices.Unsafe", "BitCast", "1002011e011e00", 0x0096, 0x0100, false},
        {R::UnsafeAsRef1, "System.Runtime.CompilerServices.Unsafe", "AsRef", "100101101e00101e00", 0x0096, 0x0100, false},
        {R::UnsafeIsNullRef, "System.Runtime.CompilerServices.Unsafe", "IsNullRef", "10010102101e00", 0x0096, 0x0100, false},
        {R::TypeIsValueTypeImpl, "System.Type", "IsValueTypeImpl", "200002", 0x01c4, 0x0000, false},
        {R::TypeIsPrimitiveImpl, "System.Type", "IsPrimitiveImpl", "200002", 0x05c4, 0x0000, false},
        {R::TypeIsSubclassOf, "System.Type", "IsSubclassOf", "20010212832c", 0x01c6, 0x0000, false},
    };

    const auto& t = core.tables;
    for (uint32_t row = 1; row <= t.count(2); ++row) {
        if (t.string(t.get(2, row, 2)) != "System") continue;
        const auto name = t.string(t.get(2, row, 1));
        if (name == "Enum") enum_typedef = 0x02000000u | row;
        else if (name == "ValueType") valuetype_typedef = 0x02000000u | row;
    }
    if (!enum_typedef || !valuetype_typedef)
        throw metadata::ParseError{4, 0, "missing CoreLib Enum/ValueType TypeDef"};

    for (const auto& method : core.image.methods) {
        for (const auto& target : targets) {
            if (method.flags != target.flags || method.impl_flags != target.impl ||
                method.name != target.name || method.type != target.type ||
                interlocked_hex(core, {method.signature_offset, method.signature_size}) != target.signature)
                continue;
            if (!calls.emplace(method.token, target.id).second || functions.count(target.id))
                throw metadata::ParseError{4, method.signature_offset, "ambiguous Interlocked/Volatile declaration"};
            auto& fn = functions[target.id];
            fn.origin = &core.image;
            fn.method = &method;
            fn.owner = core.owners.at(method.token);
            if (target.id == R::MemBarrierProcWideQCall) {
                interlocked_qcall_import(core, method);
            } else if (target.decode_body) {
                if (method.has_sections || !method.il_size)
                    throw metadata::ParseError{5, method.il_offset, "unexpected Interlocked/Volatile method body"};
                decode(core, fn);
            }
            bytes += sizeof(Function) + fn.code.size() * sizeof(Instruction);
        }
    }
    if (functions.size() != std::size(targets))
        throw metadata::ParseError{4, 0, "missing Interlocked/Volatile CoreLib declaration"};

    struct Storage {
        F id;
        const char* type;
        const char* name;
        const char* signature;
        uint32_t flags;
    };
    static constexpr Storage storage[] = {
        {F::VolBool, "System.Threading.Volatile+VolatileBoolean", "Value", "061f9df402", 0x0006},
        {F::VolU1, "System.Threading.Volatile+VolatileByte", "Value", "061f9df405", 0x0006},
        {F::VolI2, "System.Threading.Volatile+VolatileInt16", "Value", "061f9df406", 0x0006},
        {F::VolI4, "System.Threading.Volatile+VolatileInt32", "Value", "061f9df408", 0x0006},
        {F::VolI, "System.Threading.Volatile+VolatileIntPtr", "Value", "061f9df418", 0x0006},
        {F::VolI1, "System.Threading.Volatile+VolatileSByte", "Value", "061f9df404", 0x0006},
        {F::VolR4, "System.Threading.Volatile+VolatileSingle", "Value", "061f9df40c", 0x0006},
        {F::VolU2, "System.Threading.Volatile+VolatileUInt16", "Value", "061f9df407", 0x0006},
        {F::VolU4, "System.Threading.Volatile+VolatileUInt32", "Value", "061f9df409", 0x0006},
        {F::VolU, "System.Threading.Volatile+VolatileUIntPtr", "Value", "061f9df419", 0x0006},
        {F::VolObj, "System.Threading.Volatile+VolatileObject", "Value", "061f9df41c", 0x0006},
        {F::RuntimeTypeHandleType, "System.RuntimeTypeHandle", "m_type", "061282d4", 0x0003},
        {F::ExceptionMessage, "System.Exception", "_message", "060e", 0x0003},
        {F::ExceptionHResult, "System.Exception", "_HResult", "0608", 0x0001},
        {F::ExceptionXcode, "System.Exception", "_xcode", "0608", 0x0021},
    };
    for (uint32_t row = 1; row <= t.count(4); ++row) {
        const auto name = t.string(t.get(4, row, 1));
        for (const auto& match : storage) {
            if (name != match.name || t.get(4, row, 0) != match.flags) continue;
            const auto token = 0x04000000u | row;
            if (interlocked_owner(core, core.owners.at(token)) == match.type &&
                interlocked_hex(core, t.blob(t.get(4, row, 2))) == match.signature) {
                fields.emplace(token, match.id);
            }
        }
    }
    if (fields.size() != std::size(storage))
        throw metadata::ParseError{4, 0, "missing Interlocked/Volatile CoreLib field"};

    const metadata::UserStringHeap strings(core.pe);
    for (const auto& entry : functions) {
        const auto routine = entry.first;
        const auto& fn = entry.second;
        for (const auto& ins : fn.code) {
            const auto op = ins.op;
            const auto token = ins.operand;
            const auto row = token & 0xffffffu;
            const auto fail_at = [&](const char* reason) {
                throw metadata::ParseError{5, fn.method->il_offset + ins.il, reason};
            };
            if (op == 0x2b || op == 0x2c || op == 0x2d || op == 0x33) {
                if (ins.target >= fn.code.size()) fail_at("invalid Interlocked branch target");
                continue;
            }
            if ((op >= 0x02 && op <= 0x0d) || op == 0x0e || op == 0x0f || op == 0x11 || op == 0x12 || op == 0x13 ||
                (op >= 0x14 && op <= 0x20) || op == 0x25 || op == 0x26 || op == 0x2a ||
                op == 0x4a || op == 0x4c || op == 0x58 || op == 0x5f || op == 0x60 ||
                op == 0x67 || op == 0x68 || op == 0x6a || op == 0x6e ||
                op == 0xd1 || op == 0xd2 || op == 0xd3 || op == 0xe0 || op == 0x7a) {
                continue;
            }
            if (op == 0x72) {
                auto text = strings.read(token, fn.method->il_offset + ins.il + 1, 1024);
                bytes += text.size() * sizeof(char16_t);
                literals.emplace(token, std::move(text));
                continue;
            }
            if (op == 0x7b || op == 0x7d) {
                const auto f = field(token);
                if (f == F::Unsupported) fail_at("unsupported Interlocked/Volatile field");
                if (interlocked_volatile_field(f) && !ins.is_volatile)
                    fail_at("missing volatile prefix on Volatile field");
                continue;
            }
            if (op == 0xd0 || op == 0x8c || op == 0x71 || op == 0xfe1c) {
                if (token == enum_typedef || token == valuetype_typedef) continue;
                if ((token >> 24) == 27 && row && row <= t.count(27) &&
                    interlocked_hex(core, t.blob(t.get(27, row, 0))) == "1e00") {
                    if (!mvar0_typespec) mvar0_typespec = token;
                    else if (mvar0_typespec != token) fail_at("inconsistent MVar0 TypeSpec");
                    continue;
                }
                fail_at("unsupported Interlocked/Volatile type token");
            }
            if (op == 0x28 || op == 0x6f || op == 0x73) {
                if ((token >> 24) == 6) {
                    const auto target_id = call(token);
                    if (target_id == R::Unsupported) fail_at("unsupported Interlocked/Volatile call target");
                    if (target_id == routine && !is_self_intrinsic(routine))
                        fail_at("unexpected recursive Interlocked call");
                    continue;
                }
                if ((token >> 24) == 43 && row && row <= t.count(43)) {
                    const auto coded = t.get(43, row, 0);
                    if (coded & 1u) fail_at("unexpected MemberRef in Interlocked MethodSpec");
                    const auto target_id = call(0x06000000u | (coded >> 1));
                    if (target_id != R::UnsafeAsObj && target_id != R::UnsafeAsRef2 &&
                        target_id != R::UnsafeBitCast && target_id != R::UnsafeAsRef1 &&
                        target_id != R::UnsafeIsNullRef)
                        fail_at("unsupported Interlocked MethodSpec target");
                    calls.emplace(token, target_id);
                    if (target_id == R::UnsafeBitCast) {
                        const auto spec = interlocked_hex(core, t.blob(t.get(43, row, 1)));
                        CastKind ck = CastKind::None;
                        if (spec == "0a020c08") ck = CastKind::R4ToI4;
                        else if (spec == "0a02080c") ck = CastKind::I4ToR4;
                        else if (spec == "0a020d0a") ck = CastKind::R8ToI8;
                        else if (spec == "0a020a0d") ck = CastKind::I8ToR8;
                        else if (spec == "0a021e0005") ck = CastKind::ToU1;
                        else if (spec == "0a021e0007") ck = CastKind::ToU2;
                        else if (spec == "0a021e0008") ck = CastKind::ToI4;
                        else if (spec == "0a021e000a") ck = CastKind::ToI8;
                        else if (spec == "0a02051e00") ck = CastKind::FromU1;
                        else if (spec == "0a02071e00") ck = CastKind::FromU2;
                        else if (spec == "0a02081e00") ck = CastKind::FromI4;
                        else if (spec == "0a020a1e00") ck = CastKind::FromI8;
                        else fail_at("unsupported Unsafe.BitCast instantiation");
                        casts.emplace(token, ck);
                    }
                    continue;
                }
                fail_at("unsupported Interlocked call operand");
            }
            fail_at("unsupported Interlocked/Volatile IL opcode");
        }
    }
    bytes += calls.size() * sizeof(decltype(calls)::value_type) +
             casts.size() * sizeof(decltype(casts)::value_type) +
             fields.size() * sizeof(decltype(fields)::value_type);
}

}  // namespace novaclr::vm::typed
