#include "vm/typed/runtime_helper.h"
#include "vm/typed/checked_reference.h"

#include "vm/typed/bind_extension.h"
#include "vm/typed/binary.h"
#include "vm/typed/finalization.h"
#include "vm/typed/runtime_cleanup.h"
#include "metadata/type_spec.h"
#include "vm/typed/value_layout.h"
#include "vm/typed/strings.h"
#include "bcl/net10/encoding/utf8.h"
#include "interp/arithmetic.h"

#include <algorithm>
#include <atomic>

namespace novaclr::vm::typed {

uint64_t TypeMemory::allocate(Storage& storage, uint32_t owner, int32_t size) {
    if (!owner) throw StorageError{6, "System.ArgumentException"};
    if (size < 0) throw StorageError{6, "System.ArgumentOutOfRangeException"};
    return reserve(storage, Family::Type, owner, static_cast<uint32_t>(size));
}

uint64_t TypeMemory::reserve(Storage& storage, Family family, uint32_t owner, uint32_t count) {
    if (count > static_cast<uint32_t>(INT32_MAX)) throw StorageError{7, "virtual allocation exceeds limit"};
    storage.charge(128u + count);
    // One guard interval per allocation, including distinct zero-length blocks.
    static std::atomic<uintptr_t> next{0x10000u};
    const auto stride = (static_cast<uintptr_t>(count) + 31u) & ~uintptr_t{15};
    auto base = next.load(std::memory_order_relaxed);
    do {
        if (base > UINTPTR_MAX - stride) throw StorageError{7, "type memory address budget exhausted"};
    } while (!next.compare_exchange_weak(base, base + stride, std::memory_order_relaxed));
    blocks_.emplace(base, Block{family, owner, std::vector<uint8_t>(count)});
    return base;
}

uint8_t* TypeMemory::range(uint64_t address, int32_t offset, uint32_t width) {
    auto it = blocks_.upper_bound(address);
    if (it == blocks_.begin()) throw StorageError{5, "untracked type memory address"};
    --it;
    auto& bytes = it->second.bytes;
    const auto start = address - it->first;
    if (start > bytes.size() || width > bytes.size())
        throw StorageError{5, "invalid type memory range"};
    const auto index = static_cast<int64_t>(start) + offset;
    if (index < 0 || static_cast<uint64_t>(index) > bytes.size() - width)
        throw StorageError{5, "type memory offset out of range"};
    return width ? bytes.data() + static_cast<size_t>(index) : nullptr;
}

uint64_t TypeMemory::access(uint64_t address, int32_t offset, uint32_t width, bool write, uint64_t data) {
    if (!width || width > 8) throw StorageError{5, "invalid type memory width"};
    auto* ptr = range(address, offset, width);
    uint64_t result = 0;
    for (uint32_t i = 0; i < width; ++i) {
        if (write) ptr[i] = static_cast<uint8_t>(data >> (8 * i));
        else result |= static_cast<uint64_t>(ptr[i]) << (8 * i);
    }
    // A CLI Int16 load sign-extends to an Int32 evaluation-stack value.
    if (width == 2 && (result & 0x8000u)) result |= 0xffff0000u;
    return result;
}

#include "vm/typed/marshal_memory.inc"

namespace {

// Only classify a constructed type after resolving every argument. The CLASS
// tag alone cannot establish that an arbitrary local or foreign type exists.
enum class References { Unsupported, None, Contains, Reference };

bool runtime_array(uint8_t tag, Type& array) {
    switch (tag) {
    case 0x02: array = {Kind::BooleanArray}; break;
    case 0x03: array = {Kind::CharArray}; break;
    case 0x05: array = {Kind::ByteArray}; break;
    case 0x08: array = {Kind::Array}; break;
    case 0x0e: array = {Kind::StringArray}; break;
    case 0x1c: array = {Kind::ObjectArray}; break;
    default: return false;
    }
    return true;
}

References reference_kind(const Module& module, const metadata::TypeNode& type) {
    using E = metadata::ElementType;
    using R = References;
    if (type.kind == E::Object || type.kind == E::String) return R::Reference;
    if ((type.kind >= E::Boolean && type.kind <= E::R8) ||
        type.kind == E::NativeInt || type.kind == E::NativeUInt) return R::None;
    if (type.kind == E::SzArray && type.children.size() == 1) {
        return reference_kind(module, type.children[0]) == R::Unsupported ? R::Unsupported : R::Reference;
    }
    if (type.kind == E::ValueType || type.kind == E::Class) {
        const auto it = module.classes.find(type.type_token);
        if (it == module.classes.end() || it->second.generic) return R::Unsupported;
        const auto& info = it->second;
        if (type.kind == E::Class) {
            return (!info.value_type && (info.instance_supported || info.is_interface))
                ? R::Reference : R::Unsupported;
        }
        if (!info.value_type && ((info.base >> 24) != 1 ||
            !runtime_type(module, info.base & 0xffffffu, "Enum"))) return R::Unsupported;
        if ((type.type_token >> 24) != 2) return R::Unsupported;
        // Reuse the checked GC layout, including nested fields and enum storage.
        const auto layout = ValueLayout::load(module.image, type.type_token);
        return layout.descriptor().reference_offsets.empty() ? R::None : R::Contains;
    }
    const auto& parts = type.children;
    if (type.kind != E::GenericInst || parts.size() < 2 || parts.size() > 8 ||
        (parts[0].type_token >> 24) != 1) return R::Unsupported;
    const auto rid = parts[0].type_token & 0xffffffu;
    const bool value = parts[0].kind == E::ValueType;
    if (value && parts.size() == 2 && runtime_type(module, rid, "Nullable`1")) {
        const auto& argument = parts[1];
        if (argument.kind == E::GenericInst && !argument.children.empty() &&
            argument.children[0].type_token == parts[0].type_token) return R::Unsupported;
        const auto nested = reference_kind(module, argument);
        return nested == R::Reference ? R::Unsupported : nested;
    }
    const auto name = std::string(value ? "ValueTuple`" : "Tuple`") + std::to_string(parts.size() - 1);
    if (!runtime_type(module, rid, name)) return R::Unsupported;
    auto result = value ? R::None : R::Reference;
    for (size_t i = 1; i < parts.size(); ++i) {
        const auto nested = reference_kind(module, parts[i]);
        if (nested == R::Unsupported) return nested;
        if (value && nested != R::None) result = R::Contains;
    }
    return result;
}

}  // namespace

bool query_reference_layout(const Module& module, const metadata::TypeNode& type, bool& has_references) {
    const auto refs = reference_kind(module, type);
    if (refs == References::Unsupported) return false;
    has_references = refs != References::None;
    return true;
}

bool bind_reference_query(const Module& module, const metadata::MethodSpec& spec, Call& result) {
    const auto& t = module.tables;
    const auto row = spec.method_token & 0xffffffu;
    if (spec.arguments.size() != 1 || (spec.method_token >> 24) != 10 || !row || row > t.count(10) ||
        t.string(t.get(10, row, 1)) != "IsReferenceOrContainsReferences") return false;
    const auto owner = t.get(10, row, 0);
    if ((owner & 7u) != 1 || !runtime_type(module, owner >> 3, "RuntimeHelpers", "System.Runtime.CompilerServices") ||
        !Shape(module, t.blob(t.get(10, row, 2))).end({0x10, 1, 0, 2})) return false;
    bool has_references;
    if (!query_reference_layout(module, spec.arguments.front(), has_references)) return false;
    const auto op = has_references ? RuntimeHelperOp::HasReferences : RuntimeHelperOp::NoReferences;
    result = {{{Kind::I32}, {}, false}, {}, spec.method_token, Builtin::RuntimeHelper, static_cast<uint32_t>(op)};
    return true;
}

bool bind_runtime_helper(const BindingRequest& request, Call& result) {
    using Op = RuntimeHelperOp;
    constexpr Type integer{Kind::I32}, object{Kind::Object}, handle{Kind::TypeHandle};
    constexpr auto ns = "System.Runtime.CompilerServices";
    if (request.int_comparer || request.forwarding_exception) return false;
    if (!request.instantiated && (checked_reference::bind(request, result) ||
        checked_reference::bind_layout(request, result))) return true;
    const auto name = request.name;
    auto sig = request.shape;
    if (!request.instantiated && !request.method_arity && runtime_cleanup::bind(request, result)) return true;
    const auto bind = [&](Op op, Type output, std::initializer_list<Type> args = {}) {
        result = {{output, args, false}, {}, request.token, Builtin::RuntimeHelper, static_cast<uint32_t>(op)};
        return true;
    };
    if (request.instantiated && request.method_arity == 1) {
        if ((name == "AllocateArray" || name == "AllocateUninitializedArray") &&
            request.runtime_owner("GC") && sig.end({0x10, 1, 2, 0x1d, 0x1e, 0, 8, 2})) {
            Type array;
            if (!runtime_array(request.method_argument_tag, array)) return false;
            return bind(Op::AllocateArray, array, {integer, integer});
        }
        if (bind_memory_marshal(request, result)) return true;
        if ((name == "SizeOf" || name == "PtrToStructure" || name == "StructureToPtr") &&
            (request.parent & 7u) == 1 &&
            assembly_type_ref(request.module, request.parent >> 3, "Marshal", "System.Runtime.InteropServices",
                "System.Runtime.InteropServices, Version=10.0.0.0, Culture=neutral, "
                "PublicKeyToken=b03f5f7f11d50a3a, Flags=0")) {
            if (name != "SizeOf") {
                constexpr Type native{sizeof(void*) == 8 ? Kind::I64 : Kind::I32};
                Type element;
                switch (request.method_argument_tag) {
                case 8: case 9: element = integer; break;
                case 10: case 11: element = {Kind::I64}; break;
                case 12: element = {Kind::F32}; break;
                case 13: element = {Kind::F64}; break;
                case 0x18: case 0x19: element = native; break;
                default: return false;
                }
                if (name == "PtrToStructure")
                    return sig.end({0x10, 1, 1, 0x1e, 0, 0x18}) && bind(Op::ReadStructure, element, {native});
                return sig.end({0x10, 1, 3, 1, 0x1e, 0, 0x18, 2}) &&
                       bind(Op::WriteStructure, {}, {element, native, integer});
            }
            // Marshal.SizeOf uses the default unmanaged representation. In
            // particular, Boolean marshals as Win32 BOOL, and Char as ANSI.
            const auto size = [&](Op op, Kind value) {
                if (sig.end({0x10, 1, 0, 8})) return bind(op, integer);
                return sig.end({0x10, 1, 1, 8, 0x1e, 0}) && bind(op, integer, {{value}});
            };
            switch (request.method_argument_tag) {
            case 3: case 4: case 5: return size(Op::MarshalSize1, Kind::I32);
            case 6: case 7: return size(Op::MarshalSize2, Kind::I32);
            case 2: case 8: case 9: return size(Op::MarshalSize4, Kind::I32);
            case 10: case 11: return size(Op::MarshalSize8, Kind::I64);
            case 12: return size(Op::MarshalSize4, Kind::F32);
            case 13: return size(Op::MarshalSize8, Kind::F64);
            case 0x18: case 0x19:
                return sizeof(void*) == 8 ? size(Op::MarshalSize8, Kind::I64) : size(Op::MarshalSize4, Kind::I32);
            default: return false;
            }
        }
    }
    if (request.instantiated || request.method_arity) {
        if (!request.instantiated || request.method_arity != 1 || !request.runtime_owner("RuntimeHelpers", ns)) {
            return false;
        }
        const auto tag = request.method_argument_tag;
        if (name == "IsReferenceOrContainsReferences" && sig.end({0x10, 1, 0, 2})) {
            if (tag == 0x0e || tag == 0x1c) return bind(Op::HasReferences, integer);
            if ((tag >= 2 && tag <= 0x0d) || tag == 0x18 || tag == 0x19) return bind(Op::NoReferences, integer);
            return false;
        }
        if (name == "GetSubArray" && sig.take({0x10, 1, 2, 0x1d, 0x1e, 0, 0x1d, 0x1e, 0, 0x11}) &&
            sig.runtime("Range") && sig.end()) {
            Type array;
            if (!runtime_array(tag, array)) return false;
            return bind(Op::SubArray, array, {array, {Kind::RangeValue}});
        }
        return false;
    }
    if (request.runtime_owner("GCSettings", "System.Runtime")) {
        const auto setting = [&](GCOperation operation) {
            result = {{integer, {}, false}, {}, request.token, Builtin::GCCollect, static_cast<uint32_t>(operation)};
            return true;
        };
        if (name == "get_IsServerGC" && sig.end({0, 0, 2})) return setting(GCOperation::ServerGC);
        if (!sig.take({0, 0, 0x11})) return false;
        if (name == "get_LatencyMode" && sig.runtime("GCLatencyMode", "System.Runtime") && sig.end())
            return setting(GCOperation::LatencyMode);
        if (name == "get_LargeObjectHeapCompactionMode" &&
            sig.runtime("GCLargeObjectHeapCompactionMode", "System.Runtime") && sig.end())
            return setting(GCOperation::CompactionMode);
        return false;
    }
    if (request.runtime_owner("RuntimeFeature", ns)) {
        if (name == "IsSupported" && sig.end({0, 1, 2, 0x0e})) {
            return bind(Op::FeatureSupported, integer, {{Kind::String}});
        }
        if (name == "get_IsDynamicCodeSupported" && sig.end({0, 0, 2})) return bind(Op::DynamicSupported, integer);
        if (name == "get_IsDynamicCodeCompiled" && sig.end({0, 0, 2})) return bind(Op::DynamicCompiled, integer);
        return false;
    }
    if (name == "get_TypeHandle" && request.runtime_owner("Type") &&
        sig.take({0x20, 0, 0x11}) && sig.runtime("RuntimeTypeHandle") && sig.end()) {
        result = {{handle, {}, true}, {Kind::RuntimeType}, request.token, Builtin::RuntimeHelper,
                  static_cast<uint32_t>(Op::TypeHandle)};
        return true;
    }
    constexpr Type pointer{sizeof(void*) == 8 ? Kind::I64 : Kind::I32};
    if ((request.parent & 7u) == 1 &&
        assembly_type_ref(request.module, request.parent >> 3, "Marshal", "System.Runtime.InteropServices",
            "System.Runtime.InteropServices, Version=10.0.0.0, Culture=neutral, "
            "PublicKeyToken=b03f5f7f11d50a3a, Flags=0")) {
        if (bind_marshal_memory(request, result)) return true;
        if (checked_reference::bind_carrier(request, result)) return true;
        if (name == "Copy") {
            const auto copy = [&](uint8_t tag, Type array) {
                if (sig.end({0, 4, 1, 0x1d, tag, 8, 0x18, 8}))
                    return bind(Op::CopyFromArray, {}, {array, integer, pointer, integer});
                return sig.end({0, 4, 1, 0x18, 0x1d, tag, 8, 8}) &&
                    bind(Op::CopyToArray, {}, {pointer, array, integer, integer});
            };
            return copy(5, {Kind::ByteArray}) || copy(3, {Kind::CharArray}) ||
                   copy(8, {Kind::Array}) || copy(10, {Kind::LongArray});
        }
        const auto read = [&](Op op, uint8_t tag, Type type) {
            if (sig.end({0, 1, tag, 0x18})) return bind(op, type, {pointer});
            return sig.end({0, 2, tag, 0x18, 8}) && bind(op, type, {pointer, integer});
        };
        const auto write = [&](Op op, uint8_t tag, Type type) {
            if (sig.end({0, 2, 1, 0x18, tag})) return bind(op, {}, {pointer, type});
            return sig.end({0, 3, 1, 0x18, 8, tag}) && bind(op, {}, {pointer, integer, type});
        };
        if (name == "ReadByte") return read(Op::ReadByte, 5, integer);
        if (name == "ReadInt16") return read(Op::ReadInt16, 6, integer);
        if (name == "ReadInt32") return read(Op::ReadInt32, 8, integer);
        if (name == "ReadInt64") return read(Op::ReadInt64, 10, {Kind::I64});
        if (name == "ReadIntPtr") return read(Op::ReadIntPtr, 0x18, pointer);
        if (name == "WriteByte") return write(Op::WriteByte, 5, integer);
        if (name == "WriteInt16") return write(Op::WriteInt16, 6, integer) || write(Op::WriteInt16, 3, integer);
        if (name == "WriteInt32") return write(Op::WriteInt32, 8, integer);
        if (name == "WriteInt64") return write(Op::WriteInt64, 10, {Kind::I64});
        if (name == "WriteIntPtr") return write(Op::WriteIntPtr, 0x18, pointer);
    }
    const auto member = [&](Op op, Kind owner, Kind output) {
        result = {{{output}, {}, true}, {owner}, request.token, Builtin::RuntimeHelper, static_cast<uint32_t>(op)};
        return true;
    };
    constexpr auto reflection = "System.Reflection";
    if (name == "get_Module" && request.runtime_owner("Type") &&
        sig.take({0x20, 0, 0x12}) && sig.runtime("Module", reflection) && sig.end())
        return member(Op::TypeModule, Kind::RuntimeType, Kind::RuntimeModule);
    if (name == "get_ModuleHandle" && request.runtime_owner("Module", reflection) &&
        sig.take({0x20, 0, 0x11}) && sig.runtime("ModuleHandle") && sig.end())
        return member(Op::ModuleHandle, Kind::RuntimeModule, Kind::ModuleHandle);
    if (name == "get_MethodHandle" && request.runtime_owner("MethodBase", reflection) &&
        sig.take({0x20, 0, 0x11}) && sig.runtime("RuntimeMethodHandle") && sig.end())
        return member(Op::MethodHandle, Kind::MethodInfo, Kind::MethodHandle);
    if (!request.runtime_owner("RuntimeHelpers", ns)) return false;
    if (name == "AllocateTypeAssociatedMemory" && sig.take({0, 2, 0x18, 0x12}) &&
        sig.runtime("Type") && sig.end({8}))
        return bind(Op::AllocateTypeMemory, pointer, {{Kind::RuntimeType}, integer});
    if (name == "RunModuleConstructor" && sig.take({0, 1, 1, 0x11}) &&
        sig.runtime("ModuleHandle") && sig.end())
        return bind(Op::RunModuleConstructor, {}, {{Kind::ModuleHandle}});
    if (name == "PrepareMethod") {
        if (sig.take({0, 1, 1, 0x11}) && sig.runtime("RuntimeMethodHandle") && sig.end())
            return bind(Op::PrepareMethod, {}, {{Kind::MethodHandle}});
        // A null instantiation is valid for an already closed method. Don't
        // accept arbitrary arrays until their element handles are verified.
        if (sig.take({0, 2, 1, 0x11}) && sig.runtime("RuntimeMethodHandle") &&
            sig.take({0x1d, 0x11}) && sig.runtime("RuntimeTypeHandle") && sig.end())
            return bind(Op::PrepareMethod, {}, {{Kind::MethodHandle}, {Kind::Null}});
        return false;
    }
    if (name == "ExecuteCodeWithGuaranteedCleanup") {
        uint32_t work = 0, cleanup = 0;
        if (!sig.take({0, 3, 1, 0x12}) || !sig.type_ref(work) ||
            runtime_cleanup::name(request.module, work) != "TryCode" ||
            !sig.take({0x12}) || !sig.type_ref(cleanup) ||
            runtime_cleanup::name(request.module, cleanup) != "CleanupCode" || !sig.end({0x1c})) return false;
        return bind(Op::GuaranteedCleanup, {}, {{Kind::Delegate, work}, {Kind::Delegate, cleanup}, object});
    }
    if (name == "Box" && sig.take({0, 2, 0x1c, 0x10, 5, 0x11}) &&
        sig.runtime("RuntimeTypeHandle") && sig.end()) {
        return bind(Op::BoxBytes, object, {{Kind::ByteAddress}, handle});
    }
    if (name == "GetHashCode" && sig.end({0, 1, 8, 0x1c})) return bind(Op::Hash, integer, {object});
    if (name == "Equals" && sig.end({0, 2, 2, 0x1c, 0x1c})) return bind(Op::Equals, integer, {object, object});
    if (name == "GetObjectValue" && sig.end({0, 1, 0x1c, 0x1c})) return bind(Op::ObjectValue, object, {object});
    if (name == "get_OffsetToStringData" && sig.end({0, 0, 8})) return bind(Op::StringOffset, integer);
    if (name == "EnsureSufficientExecutionStack" && sig.end({0, 0, 1})) return bind(Op::EnsureStack, {});
    if (name == "TryEnsureSufficientExecutionStack" && sig.end({0, 0, 2})) return bind(Op::TryEnsureStack, integer);
    if ((name == "PrepareConstrainedRegions" || name == "PrepareConstrainedRegionsNoOP" ||
         name == "ProbeForSufficientStack") && sig.end({0, 0, 1})) return bind(Op::LegacyNoOp, {});
    if ((name == "PrepareDelegate" || name == "PrepareContractedDelegate") &&
        sig.take({0, 1, 1, 0x12}) && sig.runtime("Delegate") && sig.end()) {
        return bind(Op::PrepareDelegate, {}, {{Kind::Delegate}});
    }
    if (name == "InitializeArray" && sig.take({0, 2, 1, 0x12}) && sig.runtime("Array") &&
        sig.take({0x11}) && sig.runtime("RuntimeFieldHandle") && sig.end()) {
        return bind(Op::InitializeArray, {}, {{Kind::Array}, {Kind::FieldHandle}});
    }
    if (name == "GetUninitializedObject" && sig.take({0, 1, 0x1c, 0x12}) && sig.runtime("Type") && sig.end()) {
        return bind(Op::UninitializedObject, object, {{Kind::RuntimeType}});
    }
    if (name == "SizeOf" && sig.take({0, 1, 8, 0x11}) && sig.runtime("RuntimeTypeHandle") && sig.end()) {
        return bind(Op::SizeOf, integer, {handle});
    }
    if (name == "RunClassConstructor" && sig.take({0, 1, 1, 0x11}) &&
        sig.runtime("RuntimeTypeHandle") && sig.end()) return bind(Op::RunClassConstructor, {}, {handle});
    return false;
}

}  // namespace novaclr::vm::typed
