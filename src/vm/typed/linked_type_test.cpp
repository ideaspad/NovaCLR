#include "vm/typed/linked_type_test.h"
#include "vm/typed/linked_decimal_calc.h"
#include "vm/typed/array_statics.h"
#include "vm/typed/linked_format.h"
#include "vm/typed/linked_big_integer.h"
#include "vm/typed/big_integer_bind.h"
#include "vm/typed/binary.h"
#include "vm/typed/blocks.h"
#include "vm/typed/linked_time_comparer.h"
#include "vm/typed/linked_type_query.h"
#include "vm/typed/linked_array_empty.h"
#include "vm/typed/linked_interpolation.h"
#include "vm/typed/exception_extra.h"
#include "vm/typed/char_span.h"
#include "vm/typed/linked_span_order.h"
#include "vm/typed/initializer_handle.h"
#include "vm/typed/type_attributes.h"
#include "vm/semantics/exceptions.h"
#include "vm/typed/member_query.h"

#include "interp/wide.h"
#include "metadata/field_data.h"
#include "metadata/user_string.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/delegate_bind.h"
#include "vm/typed/storage.h"

#include "vm/typed/linked_scalar.h"
#include "vm/typed/reflection_property.h"
#include "vm/typed/rune.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <initializer_list>
#include <map>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace novaclr::vm::typed {
namespace {

constexpr uint32_t mask = 0xffffffu;
constexpr uint32_t max_frames = 16;
constexpr uint32_t stack_limit = 8;
constexpr uint32_t max_locals = 6;
constexpr uint32_t max_args = 3;

void require(bool valid, const char* reason) {
    if (!valid) throw metadata::ParseError{5, 0, reason};
}

enum class Slot : uint8_t {
    Void, Integer, Native, Wide, Object, RuntimeType, NativeAddress, ObjectAddress, HandleAddress,
    ObjectPointer, Handle, Table, Raw, ByteAddress, IntAddress, EntryAddress, VersionAddress, WordAddress,
    VolatileUIntAddress, VolatileWordAddress
};

enum class Service : uint8_t {
    Managed, MethodTable, ObjectPointer, Raw, Reinterpret, AddByte, AddInt, AddEntry, InstanceOf
};

enum class Field : uint8_t { None, Handle, Table, Data, Pointer, Version, Source, Target, VolatileUInt, VolatileWord };

// A descriptor matches an entire signature blob, including custom modifiers.
// Entries above 0xff stand for TypeDefOrRef encodings resolved in this image.
enum Named : uint32_t {
    MethodTable = 0x100, CastResult, CastEntry, ObjectHandle, RawData, VolatileUInt, VolatileWord, IsVolatile,
    TypeClass, RuntimeClass, CacheClass, HandleType, NativeType, GCHandleType, RuntimeModule, QCallType,
    QCallModule, CorElement, TypeCode, InteropBool, AuxiliaryData, TypeDescription,
    DelegateType, MulticastType, MethodInfoType,
    RuntimeMethodInfoType, MethodInterface, MethodHandleType, BindingFlagsType,
    MetaImport, MdUtf8, EncodingClass, Utf8Default, ByteSpan, Vector128Type, Vector256Type, Vector512Type,
    MethodBaseClass, MethodHandleClass, MethodCache, RuntimeCtor, CacheKind,
    MethodFlags, BindFlags, ResolverClass, MemberClass, MemberKinds, TypeInfoClass, ListKind,
    TypeLoadClass, ExceptionClass, TypeNameFlags, StringHandle,
    FmtSpan, FmtInAttribute, FmtRuntimeFieldHandle, FmtDefaultInterpolatedStringHandler,
    FmtValueStringBuilder, FmtIFormatProvider, FmtICustomFormatter, FmtISpanFormattable,
    FmtIFormattable, FmtSpanHelpersDontNegate, FmtIEqualityOperators3, FmtSpanHelpersINegator,
    FmtIUtfChar, VerificationClass, LoaderAllocator, CerTable, CerStorage, LeaveAction, VolatileObject, NativeStatus,
    FmtInlineArray2, FmtInlineArray3, FmtTwoObjects, EqualityField, HashState, HashStrategy
};
constexpr const char* names[] = {
    "System.Runtime.CompilerServices.MethodTable",
    "System.Runtime.CompilerServices.CastResult",
    "System.Runtime.CompilerServices.CastCache+CastCacheEntry",
    "System.Runtime.CompilerServices.ObjectHandleOnStack",
    "System.Runtime.CompilerServices.RawData",
    "System.Threading.Volatile+VolatileUInt32",
    "System.Threading.Volatile+VolatileUIntPtr",
    "System.Runtime.CompilerServices.IsVolatile",
    "System.Type",
    "System.RuntimeType",
    "System.RuntimeType+RuntimeTypeCache",
    "System.RuntimeTypeHandle",
    "System.Runtime.CompilerServices.TypeHandle",
    "System.Runtime.InteropServices.GCHandleType",
    "System.Reflection.RuntimeModule",
    "System.Runtime.CompilerServices.QCallTypeHandle",
    "System.Runtime.CompilerServices.QCallModule",
    "System.Reflection.CorElementType",
    "System.TypeCode",
    "Interop+BOOL",
    "System.Runtime.CompilerServices.MethodTableAuxiliaryData",
    "System.Runtime.CompilerServices.TypeDesc",
    "System.Delegate",
    "System.MulticastDelegate",
    "System.Reflection.MethodInfo",
    "System.Reflection.RuntimeMethodInfo",
    "System.IRuntimeMethodInfo",
    "System.RuntimeMethodHandleInternal",
    "System.DelegateBindingFlags",
    "System.Reflection.MetadataImport",
    "System.MdUtf8String",
    "System.Text.Encoding",
    "System.Text.UTF8Encoding+UTF8EncodingSealed",
    "System.ReadOnlySpan`1",
    "System.Runtime.Intrinsics.Vector128`1",
    "System.Runtime.Intrinsics.Vector256`1",
    "System.Runtime.Intrinsics.Vector512`1",
    "System.Reflection.MethodBase",
    "System.RuntimeMethodHandle",
    "System.RuntimeType+RuntimeTypeCache+MemberInfoCache`1",
    "System.Reflection.RuntimeConstructorInfo",
    "System.RuntimeType+RuntimeTypeCache+CacheType",
    "System.Reflection.MethodAttributes",
    "System.Reflection.BindingFlags",
    "System.Resolver",
    "System.Reflection.MemberInfo",
    "System.Reflection.MemberTypes",
    "System.Reflection.TypeInfo",
    "System.RuntimeType+MemberListType",
    "System.TypeLoadException",
    "System.Exception",
    "System.TypeNameFormatFlags",
    "System.Runtime.CompilerServices.StringHandleOnStack",
    "System.Span`1",
    "System.Runtime.InteropServices.InAttribute",
    "System.RuntimeFieldHandle",
    "System.Runtime.CompilerServices.DefaultInterpolatedStringHandler",
    "System.Text.ValueStringBuilder",
    "System.IFormatProvider",
    "System.ICustomFormatter",
    "System.ISpanFormattable",
    "System.IFormattable",
    "System.SpanHelpers+DontNegate`1",
    "System.Numerics.IEqualityOperators`3",
    "System.SpanHelpers+INegator`1",
    "System.IUtfChar`1",
    "System.Security.VerificationException",
    "System.Reflection.LoaderAllocator",
    "System.Reflection.CerHashtable`2",
    "System.Reflection.CerHashtable`2+Table",
    "System.Threading.Monitor+LeaveHelperAction",
    "System.Threading.Volatile+VolatileObject",
    "Interop+BCrypt+NTSTATUS",
    "<>y__InlineArray2`1",
    "<>y__InlineArray3`1",
    "System.TwoObjects",
    "System.Reflection.FieldInfo",
    "System.HashCode",
    "System.ValueType+ValueTypeHashCodeStrategy"
};
using Pattern = std::vector<uint32_t>;
using Slots = std::vector<Slot>;
using S = Slot;

struct Contract {
    const char* owner;
    const char* name;
    Pattern signature;
    S result;
    Slots args;
    Pattern locals{};
    Slots slots{};
    Service service = Service::Managed;
    Pattern instantiation{};
};

constexpr auto runtime_type = "System.RuntimeType";
constexpr auto helpers = "System.Runtime.CompilerServices.CastHelpers";
constexpr auto runtime = "System.Runtime.CompilerServices.RuntimeHelpers";
constexpr auto cache_type = "System.Runtime.CompilerServices.CastCache";
constexpr auto unsafe_type = "System.Runtime.CompilerServices.Unsafe";
constexpr auto volatile_type = "System.Threading.Volatile";
constexpr auto bit_ops = "System.Numerics.BitOperations";
constexpr auto handle = names[ObjectHandle - MethodTable];

// These are frame and service contracts, never substitutes for MethodDef IL.
// Specializations of the same Unsafe MethodDef retain distinct pointer types.
const std::vector<Contract>& contracts() {
    static const std::vector<Contract> entries{
        {runtime_type, "IsInstanceOfType", {0x20,1,2,0x1c}, S::Integer, {S::RuntimeType,S::Object},
         {7,1,0x18}, {S::Native}},
        {runtime_type, "GetUnderlyingNativeHandle", {0x20,0,0x18}, S::Native, {S::RuntimeType}},
        {"System.IntPtr", "ToPointer", {0x20,0,0x0f,1}, S::Native, {S::NativeAddress}},
        {helpers, "IsInstanceOfAny", {0,2,0x1c,0x0f,1,0x1c}, S::Object, {S::Native,S::Object},
         {7,2,0x0f,1,0x11,CastResult}, {S::Native,S::Integer}},
        {"System.GC", "KeepAlive", {0,1,1,0x1c}, S::Void, {S::RuntimeType}},
        {runtime, "GetMethodTable", {0,1,0x0f,0x11,MethodTable,0x1c}, S::Native, {S::Object},
         {}, {}, Service::MethodTable},
        {cache_type, "TryGet", {0,3,0x11,CastResult,0x1d,8,0x19,0x19}, S::Integer, {S::Table,S::Native,S::Native},
         {7,6,0x10,8,8,8,0x10,0x11,CastEntry,9,0x19},
         {S::IntAddress,S::Integer,S::Integer,S::EntryAddress,S::Integer,S::Native}},
        {helpers, "IsInstanceOfAny_NoCacheLookup", {0,2,0x1c,0x0f,1,0x1c}, S::Object, {S::Native,S::Object}},
        {cache_type, "TableData", {0,1,0x10,8,0x1d,8}, S::IntAddress, {S::Table}},
        {cache_type, "KeyToBucket", {0,3,8,0x10,8,0x19,0x19}, S::Integer, {S::IntAddress,S::Native,S::Native},
         {7,1,8}, {S::Integer}},
        {cache_type, "Element", {0,2,0x10,0x11,CastEntry,0x10,8,8}, S::EntryAddress, {S::IntAddress,S::Integer}},
        {volatile_type, "Read", {0,1,9,0x10,9}, S::Integer, {S::VersionAddress}},
        {volatile_type, "Read", {0,1,0x19,0x10,0x19}, S::Native, {S::WordAddress}},
        {cache_type, "TableMask", {0,1,0x10,8,0x10,8}, S::IntAddress, {S::IntAddress}},
        {handle, "Create", {0x10,1,1,0x11,ObjectHandle,0x10,0x1e,0}, S::Handle, {S::ObjectAddress},
         {}, {}, Service::Managed, {0x0a,1,0x1c}},
        {helpers, "IsInstanceOf_NoCacheLookup", {0,3,2,0x0f,1,2,0x11,ObjectHandle}, S::Integer,
         {S::Native,S::Integer,S::Handle}, {7,1,8}, {S::Integer}},
        {runtime, "GetRawData", {0,1,0x10,5,0x1c}, S::ByteAddress, {S::Table}},
        {cache_type, "HashShift", {0,1,0x10,8,0x10,8}, S::IntAddress, {S::IntAddress}},
        {bit_ops, "RotateLeft", {0,2,0x19,0x19,8}, S::Native, {S::Native,S::Integer}},
        {bit_ops, "RotateLeft", {0,2,0x0b,0x0b,8}, S::Wide, {S::Wide,S::Integer}},
        {handle, ".ctor", {0x20,1,1,0x0f,1}, S::Void, {S::HandleAddress,S::ObjectPointer}},
        {helpers, "<IsInstanceOf_NoCacheLookup>g____PInvoke|4_0", {0,3,8,0x0f,1,8,0x11,ObjectHandle},
         S::Integer, {S::Native,S::Integer,S::Handle}, {}, {}, Service::InstanceOf},
        {unsafe_type, "AsPointer", {0x10,1,1,0x0f,1,0x10,0x1e,0}, S::ObjectPointer, {S::ObjectAddress},
         {}, {}, Service::ObjectPointer, {0x0a,1,0x1e,0}},
        {unsafe_type, "As", {0x10,1,1,0x1e,0,0x1c}, S::Raw, {S::Table},
         {}, {}, Service::Raw, {0x0a,1,0x12,RawData}},
        {unsafe_type, "AddByteOffset", {0x10,1,2,0x10,0x1e,0,0x10,0x1e,0,0x18}, S::ByteAddress,
         {S::ByteAddress,S::Native}, {}, {}, Service::AddByte, {0x0a,1,5}},
        {unsafe_type, "Add", {0x10,1,2,0x10,0x1e,0,0x10,0x1e,0,8}, S::IntAddress,
         {S::IntAddress,S::Integer}, {}, {}, Service::AddInt, {0x0a,1,8}},
        {unsafe_type, "Add", {0x10,1,2,0x10,0x1e,0,0x10,0x1e,0,8}, S::EntryAddress,
         {S::EntryAddress,S::Integer}, {}, {}, Service::AddEntry, {0x0a,1,0x11,CastEntry}},
        {unsafe_type, "AsRef", {0x10,1,1,0x10,0x1e,0,0x10,0x1e,0}, S::VersionAddress,
         {S::VersionAddress}, {}, {}, Service::Reinterpret, {0x0a,1,9}},
        {unsafe_type, "AsRef", {0x10,1,1,0x10,0x1e,0,0x10,0x1e,0}, S::WordAddress,
         {S::WordAddress}, {}, {}, Service::Reinterpret, {0x0a,1,0x19}},
        {unsafe_type, "As", {0x10,2,1,0x10,0x1e,1,0x10,0x1e,0}, S::IntAddress, {S::ByteAddress},
         {}, {}, Service::Reinterpret, {0x0a,2,5,8}},
        {unsafe_type, "As", {0x10,2,1,0x10,0x1e,1,0x10,0x1e,0}, S::EntryAddress, {S::IntAddress},
         {}, {}, Service::Reinterpret, {0x0a,2,8,0x11,CastEntry}},
        {unsafe_type, "As", {0x10,2,1,0x10,0x1e,1,0x10,0x1e,0}, S::VolatileUIntAddress, {S::VersionAddress},
         {}, {}, Service::Reinterpret, {0x0a,2,9,0x11,VolatileUInt}},
        {unsafe_type, "As", {0x10,2,1,0x10,0x1e,1,0x10,0x1e,0}, S::VolatileWordAddress, {S::WordAddress},
         {}, {}, Service::Reinterpret, {0x0a,2,0x19,0x11,VolatileWord}}
    };
    return entries;
}

struct Bound;
struct Operation {
    const Bound* call = nullptr;
    Field field = Field::None;
};
struct Bound {
    const Contract* contract = nullptr;
    Function fn;
    std::vector<Operation> operations;
    bool ready = false;
};

struct FieldContract {
    const char* owner;
    const char* name;
    Pattern signature;
    uint32_t flags;
    Field field;
};

struct CoreIndex {
    const Module& core;
    std::map<std::string, uint32_t, std::less<>> types;
    std::set<uint32_t> intrinsics;

    std::string full_name(uint32_t token, uint32_t depth = 0) const {
        require(depth < 32, "type nesting limit");
        const auto& t = core.tables;
        const auto name = t.string(t.get(2, token & mask, 1));
        const auto space = t.string(t.get(2, token & mask, 2));
        if (const auto parent = core.classes.at(token).enclosing)
            return full_name(parent, depth + 1) + "+" + std::string(name);
        return space.empty() ? std::string(name) : std::string(space) + "." + std::string(name);
    }

    uint32_t type(std::string_view name) const {
        const auto it = types.find(name);
        const auto generic = name == names[FmtSpan - MethodTable] ||
                             name == names[FmtSpanHelpersDontNegate - MethodTable] ||
                             name == names[FmtIEqualityOperators3 - MethodTable] ||
                             name == names[FmtSpanHelpersINegator - MethodTable] ||
                             name == names[FmtInlineArray2 - MethodTable] ||
                             name == names[FmtInlineArray3 - MethodTable] ||
                             name == names[FmtIUtfChar - MethodTable] ||
                             name == names[MethodCache - MethodTable] ||
                             name == names[CerTable - MethodTable] || name == names[CerStorage - MethodTable] ||
                             name == names[ByteSpan - MethodTable] || name == names[Vector128Type - MethodTable] ||
                             name == names[Vector256Type - MethodTable] || name == names[Vector512Type - MethodTable];
        require(it != types.end() && it->second && core.classes.at(it->second).generic == generic,
                "missing or ambiguous type in cast graph");
        return it->second;
    }

    bool matches(metadata::FileRange blob, const Pattern& pattern) const {
        size_t pos = 0;
        const auto next = [&](uint32_t expected) {
            return pos < blob.size && core.image.bytes.at(blob.offset + pos++) == expected;
        };
        for (auto part : pattern) {
            if (part < MethodTable) {
                if (!next(part)) return false;
            } else {
                const auto coded = (type(names[part - MethodTable]) & mask) << 2;
                if (coded < 0x80) {
                    if (!next(coded)) return false;
                } else if (coded < 0x4000) {
                    if (!next(0x80 | (coded >> 8)) || !next(coded & 255)) return false;
                } else if (!next(0xc0 | (coded >> 24)) || !next((coded >> 16) & 255) ||
                           !next((coded >> 8) & 255) || !next(coded & 255)) return false;
            }
        }
        return pos == blob.size;
    }

    const Method& definition(uint32_t token) const {
        const auto rid = token & mask;
        require(token >> 24 == 6 && rid && rid <= core.image.methods.size(), "cast requires MethodDef");
        const auto& method = core.image.methods.at(rid - 1);
        const auto& t = core.tables;
        const auto sig = t.blob(t.get(6, rid, 4));
        require(method.token == token && method.rva == t.get(6, rid, 0) && method.impl_flags == t.get(6, rid, 1) &&
                method.flags == t.get(6, rid, 2) && method.name == t.string(t.get(6, rid, 3)) &&
                sig.offset == method.signature_offset && sig.size == method.signature_size &&
                type(method.type) == core.owners.at(token), "invalid cast MethodDef");
        return method;
    }

    void check_layout(Named id, std::initializer_list<std::string_view> fields) const {
        const auto& t = core.tables;
        const auto owner = type(names[id - MethodTable]);
        const auto row = owner & mask;
        const auto first = t.get(2, row, 4);
        const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
        require((t.get(2, row, 0) & 0x18) == 8 && end >= first && end - first == fields.size() &&
                t.get(2, row, 3) == ((type("System.ValueType") & mask) << 2), "invalid cast value layout");
        uint32_t current = first;
        for (const auto name : fields) {
            require(t.string(t.get(4, current, 1)) == name && !(t.get(4, current, 0) & 0x10),
                    "invalid cast field order");
            ++current;
        }
        for (uint32_t i = 1; i <= t.count(15); ++i)
            require(t.get(15, i, 2) != row, "unsupported explicit cast packing");
        for (uint32_t i = 1; i <= t.count(16); ++i) {
            const auto field_row = t.get(16, i, 1);
            require(field_row < first || field_row >= end, "unsupported explicit cast offset");
        }
    }

    void index() {
        require(linked_core_module(core), "linked type queries require System.Private.CoreLib");
        const metadata::ByteReader bytes(core.image.bytes);
        const auto pe = static_cast<size_t>(bytes.read32(0x3c));
        require(sizeof(uintptr_t) == 8 && bytes.read16(pe + 4) == 0x8664 &&
                bytes.read16(pe + 24) == 0x20b, "linked type queries require an x64 PE32+ CoreLib");
        for (const auto& entry : core.classes) {
            const auto result = types.emplace(full_name(entry.first), entry.first);
            if (!result.second) result.first->second = 0;
        }
        const auto& t = core.tables;
        check_layout(ObjectHandle, {"_ptr"});
        const auto attribute = type("System.Runtime.CompilerServices.IntrinsicAttribute");
        for (uint32_t row = 1; row <= t.count(12); ++row) {
            const auto parent = t.get(12, row, 0);
            if ((parent & 31) != 0) continue;
            const auto ctor = t.get(12, row, 1);
            if ((ctor & 7) != 2 || core.owners.at(0x06000000u | (ctor >> 3)) != attribute) continue;
            const auto& method = definition(0x06000000u | (ctor >> 3));
            if (method.name == ".ctor" && matches(t.blob(t.get(6, ctor >> 3, 4)), {0x20,0,1}) &&
                matches(t.blob(t.get(12, row, 2)), {1,0,0,0}))
                intrinsics.insert(0x06000000u | (parent >> 5));
        }
    }

    void check_import(const Method& method, std::string_view entry) const {
        const auto& t = core.tables;
        require(!method.rva && !method.il_size && (method.flags == 0x2093 || method.flags == 0x2091) &&
                method.impl_flags == 0x80,
                "invalid cast import");
        bool found = false;
        for (uint32_t row = 1; row <= t.count(28); ++row) {
            if (t.get(28, row, 1) != (((method.token & mask) << 1) | 1u)) continue;
            require(!found && t.get(28, row, 0) == 0x101 &&
                    t.string(t.get(28, row, 2)) == entry &&
                    t.string(t.get(26, t.get(28, row, 3), 0)) == "QCall", "invalid cast QCall mapping");
            found = true;
        }
        require(found, "missing cast QCall");
    }

};

struct Linker : CoreIndex {
    std::map<const Contract*, Bound>& graph;
    size_t total = 0;

    Field field(const Instruction& ins) const {
        static const FieldContract fields[] = {
            {runtime_type, "m_handle", {6,0x18}, 3, Field::Handle},
            {helpers, "s_table", {6,0x1d,8}, 0x13, Field::Table},
            {names[RawData - MethodTable], "Data", {6,5}, 6, Field::Data},
            {handle, "_ptr", {6,0x0f,1}, 1, Field::Pointer},
            {names[CastEntry - MethodTable], "_version", {6,9}, 3, Field::Version},
            {names[CastEntry - MethodTable], "_source", {6,0x19}, 3, Field::Source},
            {names[CastEntry - MethodTable], "_targetAndResult", {6,0x19}, 3, Field::Target},
            {names[VolatileUInt - MethodTable], "Value", {6,0x1f,IsVolatile,9}, 6, Field::VolatileUInt},
            {names[VolatileWord - MethodTable], "Value", {6,0x1f,IsVolatile,0x19}, 6, Field::VolatileWord}
        };
        const auto& t = core.tables;
        const auto row = ins.operand & mask;
        require(ins.operand >> 24 == 4 && row && row <= t.count(4), "invalid cast field");
        const auto owner = core.owners.at(ins.operand);
        for (const auto& spec : fields) {
            if (owner != type(spec.owner) || t.string(t.get(4, row, 1)) != spec.name) continue;
            require(t.get(4, row, 0) == spec.flags && matches(t.blob(t.get(4, row, 2)), spec.signature) &&
                    ins.is_volatile == (spec.field == Field::VolatileUInt || spec.field == Field::VolatileWord),
                    "invalid cast field signature or memory order");
            return spec.field;
        }
        throw metadata::ParseError{5, 0, "unsupported cast field"};
    }

    const Bound& bind(uint32_t token, const Contract* caller = nullptr, uint32_t depth = 1) {
        const auto& t = core.tables;
        require(depth <= max_frames, "cast graph too deep");
        metadata::FileRange spec{};
        if (token >> 24 == 43) {
            const auto row = token & mask;
            const auto coded = t.get(43, row, 0);
            require(!(coded & 1u), "external cast MethodSpec");
            spec = t.blob(t.get(43, row, 1));
            require(spec.size != 0, "empty cast MethodSpec");
            token = 0x06000000u | (coded >> 1);
        }
        const auto& method = definition(token);
        const Contract* selected = nullptr;
        for (const auto& entry : contracts()) {
            if (entry.owner == method.type && entry.name == method.name &&
                matches(t.blob(t.get(6, token & mask, 4)), entry.signature) && matches(spec, entry.instantiation)) {
                require(!selected, "ambiguous cast signature");
                selected = &entry;
            }
        }
        require(selected, "unsupported cast signature");
        const auto& c = *selected;
        if (c.service == Service::ObjectPointer)
            require(caller && std::string_view(caller->owner) == handle && !caller->instantiation.empty(),
                    "cast MethodSpec needs a closed method argument");
        const auto inserted = graph.try_emplace(selected);
        auto& node = inserted.first->second;
        if (!inserted.second) {
            require(node.ready && node.fn.method == &method, "recursive or ambiguous cast graph");
            return node;
        }
        node.contract = selected;
        auto& fn = node.fn;
        fn.method = &method;
        fn.origin = &core.image;
        fn.owner = core.owners.at(token);
        const bool instance = c.signature.front() == 0x20;
        require(c.args.size() <= max_args && c.args.size() == method.parameter_count + (instance ? 1u : 0u) &&
                instance == !(method.flags & 0x10), "invalid cast parameters");
        if (c.service == Service::InstanceOf) {
            require(method.flags == 0x2093, "invalid cast import flags");
            check_import(method, "IsInstanceOf_NoCacheLookup");
        } else {
            if (instance) {
                const auto flags = method.name == ".ctor" ? 0x1881u : method.name == "IsInstanceOfType" ? 0xc6u :
                                   method.name == "GetUnderlyingNativeHandle" ? 0x83u : 0x86u;
                require(method.il_size && !method.impl_flags && method.flags == flags, "invalid cast instance method");
            } else require(linked_static_body(method), "invalid cast static method");
            if (c.service != Service::Managed) {
                require(intrinsics.count(token) != 0, "missing cast intrinsic attribute");
            } else {
                const auto header = core.pe.method_body(method.rva, t.offset(6, token & mask, 0),
                                                        {t.count(1),t.count(2),t.count(27)});
                require(!method.has_sections && !header.has_sections && header.il.offset == method.il_offset &&
                        header.il.size == method.il_size && method.il_size <= 256 &&
                        header.max_stack == method.max_stack && method.max_stack <= stack_limit &&
                        header.local_signature == method.local_signature && c.slots.size() == method.local_count &&
                        c.slots.size() <= max_locals, "unsupported cast frame");
                if (method.local_signature) {
                    require(header.init_locals == method.init_locals && method.local_signature >> 24 == 17 &&
                            matches(t.blob(t.get(17, method.local_signature & mask, 0)), c.locals),
                            "invalid cast local signature");
                } else require(c.locals.empty(), "missing cast locals");
                total += method.il_size;
                decode(core, fn);
                for (const auto& ins : fn.code) {
                    require(!ins.tail && !ins.constraint && !ins.read_only && !ins.alignment &&
                            (!ins.is_volatile || ins.op == 0x7b), "unsupported cast prefix");
                    Operation op;
                    if (ins.op == 0x28 || ins.op == 0x73) {
                        op.call = &bind(ins.operand, selected, depth + 1);
                        require((ins.op == 0x73) == (op.call->fn.method->name == ".ctor"),
                                "invalid cast construction");
                    } else if (ins.op >= 0x7b && ins.op <= 0x7e) op.field = field(ins);
                    else if (ins.op == 0xfe1c) require(ins.operand == type("System.IntPtr"), "invalid cast size");
                    node.operations.push_back(op);
                }
            }
        }
        node.ready = true;
        return node;
    }

    const Bound& root(uint32_t declaration) {
        index();
        check_layout(CastEntry, {"_version", "_source", "_targetAndResult"});
        check_layout(VolatileUInt, {"Value"});
        check_layout(VolatileWord, {"Value"});
        const auto& base = definition(declaration);
        const auto& c = contracts().front();
        const auto& t = core.tables;
        const auto owner = type(runtime_type);
        const auto middle = type("System.Reflection.TypeInfo");
        const auto parent = type("System.Type");
        require(core.owners.at(declaration) == parent && base.flags == 0x1c6 && base.name == c.name &&
                matches(t.blob(t.get(6, declaration & mask, 4)), c.signature) &&
                core.classes.at(owner).sealed && t.get(2, owner & mask, 3) == ((middle & mask) << 2) &&
                t.get(2, middle & mask, 3) == ((parent & mask) << 2), "invalid RuntimeType virtual slot");
        uint32_t token = 0;
        for (const auto& method : core.image.methods) {
            if (method.name != c.name || (method.type != runtime_type && method.type != "System.Reflection.TypeInfo"))
                continue;
            if (matches(t.blob(t.get(6, method.token & mask, 4)), c.signature)) {
                require(method.flags == 0xc6 && core.owners.at(method.token) == owner && !token,
                        "ambiguous RuntimeType override");
                token = method.token;
            }
        }
        const auto& entry = bind(token);
        require(entry.contract == &c, "missing RuntimeType override");
        return entry;
    }
};

struct Cell {
    S kind = S::Void;
    uint64_t value = 0;
};

struct Stack {
    std::array<Cell, stack_limit> slots{};
    uint32_t used = 0;
    bool initialized = false;
    uint32_t assigned = 0;
};
using Arguments = std::array<Cell, max_args>;

uint64_t table_id(uint32_t type) {
    // Stable and low-bit-aligned for the managed CastCache representation.
    return uint64_t{type} << 3;
}

int64_t signed_int(uint64_t value) {
    const auto low = static_cast<uint32_t>(value);
    return low <= INT32_MAX ? low : int64_t{low} - (int64_t{1} << 32);
}

struct Interpreter {
    const Plan* plan = nullptr;
    LinkedTypeTest::Cache* cache = nullptr;
    uint32_t target = 0;
    uint32_t source = 0;
    const interp::Options* options = nullptr;
    LinkedTypeTest::Trace* trace = nullptr;
    interp::Result result{};
    size_t candidate = 0;
    uint32_t caller_depth = 0;

    // RawData.Data starts at the vector length. The IntPtr-sized prefix is
    // skipped by TableData's own IL. One entry-sized header then holds the
    // hash shift and mask. Offsets never become pointers into native memory.
    static constexpr size_t prefix = 8;
    static constexpr size_t stride = 24;

    size_t index(uint64_t offset) const {
        require(offset >= prefix + stride && offset < prefix + stride * (cache->entries.size() + 1),
                "cast cache offset out of range");
        return static_cast<size_t>((offset - prefix) / stride - 1);
    }

    uint64_t field_value(Field field, uint64_t offset) {
        if (field == Field::Handle) {
            require(offset == target && target, "invalid type handle");
            return table_id(target);
        }
        if (field == Field::Data) return 0;
        const auto bucket = index(offset);
        const auto& entry = cache->entries[bucket];
        const auto part = (offset - prefix) % stride;
        if (field == Field::VolatileWord) {
            require(part == 8 || part == 16, "invalid cast word");
            return part == 8 ? entry.source : entry.target_and_result;
        }
        require(!part, "misaligned cast entry");
        if (field == Field::VolatileUInt || field == Field::Version) {
            candidate = bucket;
            return entry.version;
        }
        return offset + (field == Field::Source ? 8 : field == Field::Target ? 16 : 0);
    }

    uint64_t service(Service operation, const Arguments& args) {
        const auto first = args[0].value;
        const auto second = args[1].value;
        switch (operation) {
        case Service::MethodTable:
            require(first && first == source, "missing object method table");
            return table_id(source);
        case Service::ObjectPointer:
            require(first == source && source, "invalid object handle");
            return first;
        case Service::Raw: case Service::Reinterpret:
            return first;
        case Service::AddByte: case Service::AddEntry: case Service::AddInt: {
            const auto width = operation == Service::AddEntry ? stride : operation == Service::AddInt ? 4u : 1u;
            const auto end = prefix + stride * (cache->entries.size() + 1);
            require(first < end && second <= (end - 1 - first) / width, "invalid cast address arithmetic");
            return first + second * width;
        }
        case Service::InstanceOf: {
            // The only native assignability query. The source is the live
            // ObjectHandleOnStack created by the managed caller.
            require(first == table_id(target) && !second && args[2].value == source && source,
                    "invalid IsInstanceOf_NoCacheLookup arguments");
            const auto nullable = properties::nullable_element(*plan, target);
            const auto compatible = nullable ? static_cast<int>(source == nullable)
                : properties::relation(*plan, properties::Id::AssignableFrom, target, source);
            require(compatible == 0 || compatible == 1, "unsupported cast relation");
            auto& entry = cache->entries.at(candidate);
            entry.source = table_id(source);
            entry.target_and_result = table_id(target) | static_cast<unsigned>(compatible);
            entry.version += 2;
            if (!entry.version) entry.version = 2;
            return static_cast<uint64_t>(compatible);
        }
        default: throw metadata::ParseError{5, 0, "unexpected cast service"};
        }
    }

    // The verifier visits both successors and checks every stack join. The
    // interpreter uses the same typed operations but follows actual branches.
    template<bool verify>
    Cell run(const Bound& node, Arguments args, uint32_t depth) {
        const auto& contract = *node.contract;
        const auto& method = *node.fn.method;
        const auto& code = node.fn.code;
        if constexpr (!verify) {
            if (caller_depth >= options->max_depth || depth > options->max_depth - caller_depth ||
                depth > max_frames)
                throw metadata::ParseError{7, 0, "runtime type test call depth"};
            if (options->on_enter) options->on_enter(options->user, method, caller_depth + depth);
        }
        std::array<Cell, max_locals> locals{};
        for (size_t i = 0; i < contract.slots.size(); ++i) locals[i].kind = contract.slots[i];
        for (size_t i = 0; i < contract.args.size(); ++i) args[i].kind = contract.args[i];
        Cell constructed{S::Handle};
        Stack stack;
        if (method.init_locals) stack.assigned = (1u << method.local_count) - 1;
        std::vector<Stack> incoming;
        std::vector<uint32_t> pending;
        auto schedule = [&](uint32_t pc) {
            require(pc < code.size(), "cast falls off method");
            auto& at = incoming[pc];
            if (at.initialized) {
                require(at.used == stack.used, "cast stack height mismatch");
                for (uint32_t n = 0; n < at.used; ++n)
                    require(at.slots[n].kind == stack.slots[n].kind, "cast stack join mismatch");
                // CoreLib uses SkipLocalsInit. An address can only be read
                // after every incoming path has initialized the local.
                const auto common = at.assigned & stack.assigned;
                if (common != at.assigned) {
                    at.assigned = common;
                    pending.push_back(pc);
                }
            } else {
                at = stack;
                at.initialized = true;
                pending.push_back(pc);
            }
        };
        const auto push = [&](S kind, uint64_t value = 0) {
            require(stack.used < method.max_stack, "cast stack overflow");
            stack.slots[stack.used++] = {kind, kind == S::Integer ? static_cast<uint32_t>(value) : value};
        };
        const auto pop = [&]() {
            require(stack.used, "cast stack underflow");
            return stack.slots[--stack.used];
        };
        const auto take = [&](S kind) {
            const auto cell = pop();
            require(cell.kind == kind, "cast stack type mismatch");
            return cell.value;
        };
        if constexpr (verify) {
            incoming.resize(code.size());
            schedule(0);
        }
        uint32_t pc = 0;
        for (;;) {
            if constexpr (verify) {
                if (pending.empty()) {
                    for (const auto& at : incoming) require(at.initialized, "unreachable cast instruction");
                    return {};
                }
                pc = pending.back();
                pending.pop_back();
                stack = incoming[pc];
            }
            const auto& ins = code.at(pc);
            const auto& op = node.operations.at(pc);
            if constexpr (!verify) {
                result.method = &method;
                result.il_offset = ins.il;
                if (result.steps >= options->budget) throw metadata::ParseError{7, 0, "runtime type test step limit"};
                ++result.steps;
            }
            const auto id = ins.operand;
            bool jump = false;
            bool branch = false;
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                push(args[id].kind, args[id].value);
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                require(stack.assigned & (1u << id), "uninitialized cast local");
                push(locals[id].kind, locals[id].value);
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                locals[id].value = take(locals[id].kind);
                stack.assigned |= 1u << id;
                break;
            case 0x0f:
                require(args[id].kind == S::Object, "invalid cast argument address");
                push(S::ObjectAddress, args[id].value);
                break;
            case 0x10:
                require(args[id].kind == S::Object, "invalid cast argument store");
                args[id].value = take(S::Object);
                break;
            case 0x12:
                require(locals[id].kind == S::Native && (stack.assigned & (1u << id)), "invalid cast local address");
                push(S::NativeAddress, locals[id].value);
                break;
            case 0x14: push(S::Object); break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
            case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                push(S::Integer, id);
                break;
            case 0x21: push(S::Wide, ins.wide); break;
            case 0x28: case 0x73: {
                const auto& child = *op.call;
                const auto& sig = *child.contract;
                const bool ctor = ins.op == 0x73;
                Arguments inputs{};
                for (size_t n = sig.args.size(); n > (ctor ? 1u : 0u); --n)
                    inputs[n - 1] = {sig.args[n - 1], take(sig.args[n - 1])};
                const auto returns = ctor ? S::Handle : sig.result;
                Cell output{returns};
                if constexpr (!verify) {
                    const auto observe = [&](const char* event) {
                        if (trace) {
                            if (trace->size() >= 4096) throw metadata::ParseError{7, 0, "cast trace limit"};
                            trace->push_back({&method, &ins, child.fn.method, event});
                        }
                    };
                    if (sig.service == Service::Managed) {
                        observe("enter");
                        output = run<false>(child, inputs, depth + 1);
                        observe("return");
                    } else {
                        observe("service");
                        output.value = service(sig.service, inputs);
                    }
                    require(output.kind == returns, "invalid cast result");
                }
                if (returns != S::Void) push(returns, output.value);
                break;
            }
            case 0x2a: {
                Cell returned{contract.result};
                if (returned.kind != S::Void) returned.value = take(returned.kind);
                require(!stack.used, "unbalanced cast return");
                if constexpr (verify) continue;
                else return method.name == ".ctor" ? constructed : returned;
            }
            case 0x2b: branch = jump = true; break;
            case 0x2c: case 0x2d: {
                const auto condition = pop();
                require(condition.kind == S::Integer || condition.kind == S::Object, "invalid cast branch");
                branch = true;
                jump = (condition.value != 0) == (ins.op == 0x2d);
                break;
            }
            case 0x2e: case 0x32: case 0x33: case 0x35: case 0xfe01: case 0xfe03: {
                const auto right = pop();
                const auto left = take(right.kind);
                require(right.kind == S::Integer || right.kind == S::Native ||
                        (right.kind == S::Object && ins.op == 0xfe01), "invalid cast comparison");
                if (ins.op == 0xfe01 || ins.op == 0xfe03) {
                    push(S::Integer, ins.op == 0xfe01 ? left == right.value : left > right.value);
                } else {
                    branch = true;
                    if (ins.op == 0x32) {
                        require(right.kind == S::Integer, "invalid signed cast comparison");
                        jump = signed_int(left) < signed_int(right.value);
                    } else if (ins.op == 0x35) jump = left > right.value;
                    else jump = (left == right.value) == (ins.op == 0x2e);
                }
                break;
            }
            case 0x4a: {
                const auto address = take(S::IntAddress);
                if constexpr (!verify) require(address == prefix || address == prefix + 4, "invalid cast header");
                push(S::Integer, address == prefix ? 61 : 7);
                break;
            }
            case 0x4d: push(S::Native, take(S::NativeAddress)); break;
            case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5f: case 0x60: case 0x61: {
                const auto right = pop();
                const auto left = take(right.kind);
                require(right.kind == S::Integer || right.kind == S::Native || right.kind == S::Wide,
                        "invalid cast arithmetic");
                uint64_t value = 0;
                switch (ins.op) {
                case 0x58: value = left + right.value; break;
                case 0x59: value = left - right.value; break;
                case 0x5a: value = left * right.value; break;
                case 0x5b:
                    require(right.kind == S::Integer, "invalid cast divisor type");
                    if constexpr (!verify) {
                        require(right.value && !(left == 0x80000000u && right.value == UINT32_MAX),
                                "invalid cast division");
                        value = static_cast<uint64_t>(signed_int(left) / signed_int(right.value));
                    }
                    break;
                case 0x5f: value = left & right.value; break;
                case 0x60: value = left | right.value; break;
                default: value = left ^ right.value; break;
                }
                push(right.kind, value);
                break;
            }
            case 0x62: case 0x64: {
                const auto shift = take(S::Integer) & 63;
                const auto value = take(S::Wide);
                push(S::Wide, ins.op == 0x62 ? value << shift : value >> shift);
                break;
            }
            case 0x69: {
                const auto value = pop();
                require(value.kind == S::Native || value.kind == S::Wide, "invalid cast conversion");
                push(S::Integer, value.value);
                break;
            }
            case 0x6e: push(S::Wide, take(S::Native)); break;
            case 0xd3: push(S::Native, static_cast<uint64_t>(signed_int(take(S::Integer)))); break;
            case 0xe0: push(S::Native, take(S::Wide)); break;
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: {
                const auto load = [&](uint32_t code_op, S from, S to) {
                    require(ins.op == code_op, "invalid cast field opcode");
                    const auto offset = take(from);
                    push(to, verify ? 0 : field_value(op.field, offset));
                };
                switch (op.field) {
                case Field::Table:
                    require(ins.op == 0x7e, "invalid cast cache access");
                    push(S::Table, 1);
                    break;
                case Field::Pointer:
                    require(ins.op == 0x7d, "invalid cast pointer store");
                    constructed.value = take(S::ObjectPointer);
                    take(S::HandleAddress);
                    break;
                case Field::Handle: load(0x7b, S::RuntimeType, S::Native); break;
                case Field::Data: load(0x7c, S::Raw, S::ByteAddress); break;
                case Field::Version:
                    if (ins.op == 0x7b) load(0x7b, S::EntryAddress, S::Integer);
                    else {
                        require(ins.op == 0x7c, "invalid cast version address");
                        push(S::VersionAddress, take(S::EntryAddress));
                    }
                    break;
                case Field::Source: case Field::Target: load(0x7c, S::EntryAddress, S::WordAddress); break;
                case Field::VolatileUInt: load(0x7b, S::VolatileUIntAddress, S::Integer); break;
                case Field::VolatileWord: load(0x7b, S::VolatileWordAddress, S::Native); break;
                default: throw metadata::ParseError{5, 0, "unknown cast field"};
                }
                break;
            }
            case 0xfe1c: push(S::Integer, prefix); break;
            default: throw metadata::ParseError{5, 0, "unsupported cast instruction"};
            }
            if constexpr (verify) {
                if (branch) schedule(ins.target);
                if (ins.op != 0x2b) schedule(pc + 1);
            } else pc = jump ? ins.target : pc + 1;
        }
    }
};

}  // namespace

struct LinkedTypeTest::Graph {
    std::map<const Contract*, Bound> bodies;
    const Bound* root = nullptr;
    size_t bytes = 0;

    Graph(const Module& core, uint32_t declaration) {
        Linker linker{{core, {}, {}}, bodies};
        root = &linker.root(declaration);
        bytes = linker.total;
        Interpreter verifier;
        for (const auto& pair : bodies) {
            if (pair.first->service == Service::Managed) verifier.run<true>(pair.second, {}, 1);
        }
    }
};

LinkedTypeTest::LinkedTypeTest(const Module& core, uint32_t declaration)
    : graph_(std::make_shared<Graph>(core, declaration)) {}

const Method& LinkedTypeTest::target() const { return *graph_->root->fn.method; }
const Image& LinkedTypeTest::image() const { return *graph_->root->fn.origin; }
size_t LinkedTypeTest::bytes() const { return graph_->bytes; }

interp::Result LinkedTypeTest::execute(const Plan& plan, Cache& cache, uint32_t target_type,
                                      uint32_t source_type, const interp::Options& options, Trace* trace) const {
    Interpreter runner{&plan, &cache, properties::identity(plan, target_type),
                       properties::identity(plan, source_type), &options, trace};
    if (trace) trace->clear();
    runner.result.method = &target();
    try {
        require(runner.target, "missing runtime type target");
        Arguments args{{{S::RuntimeType, runner.target}, {S::Object, runner.source}}};
        const auto value = runner.run<false>(*graph_->root, args, 1);
        require(value.kind == S::Integer && value.value <= 1, "invalid runtime type test result");
        runner.result.method = nullptr;
        runner.result.il_offset = 0;
        runner.result.value = static_cast<int32_t>(value.value);
    } catch (const metadata::ParseError& error) {
        runner.result.image = &image();
        runner.result.status = error.status;
        runner.result.reason = error.reason;
    }
    return runner.result;
}

#include "vm/typed/linked_type_query.inc"
#include "vm/typed/linked_time_default.inc"
#include "vm/typed/linked_decimal_calc.inc"
#include "vm/typed/linked_big_integer.inc"

}  // namespace novaclr::vm::typed
