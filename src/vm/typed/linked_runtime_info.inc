// Included by managed_calls.cpp after ManagedCalls definitions.
#include "metadata/field_data.h"
#include "metadata/generic_constraints.h"
#include "metadata/user_string.h"
#include "vm/typed/linked_runtime_info.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace novaclr::vm::typed {
namespace runtime_info_il {

constexpr uint32_t token_mask = 0x00ffffffu;
constexpr uint32_t max_bodies = 128;
constexpr uint32_t max_rva_tables = 8;
constexpr uint32_t max_buffers = 64;
constexpr uint32_t max_buffer_bytes = 65536;

// Opaque handles returned by Kernel32 / NativeLibrary P/Invoke leaves.
// Real Win32 HMODULE / FARPROC / HANDLE values never enter managed IL slots.
constexpr uint64_t opaque_kernel32 = 1u;
constexpr uint64_t opaque_is_wow64_process2 = 2u;
constexpr uint64_t opaque_current_process = 3u;

// Element tags used to distinguish generic specializations of CoreLib helpers.
constexpr uint8_t elem_none = 0;
constexpr uint8_t elem_char = 0x03;
constexpr uint8_t elem_byte = 0x05;
constexpr uint8_t elem_i32 = 0x08;
constexpr uint8_t elem_u32 = 0x09;
constexpr uint8_t elem_i64 = 0x0a;
constexpr uint8_t elem_os = 0xf0; // System.OperatingSystem

// Synthetic RuntimeType identities for typeof(T) inside CoreLib IL.
constexpr uint32_t rt_type_char = 1;
constexpr uint32_t rt_type_byte = 2;
constexpr uint32_t rt_type_i32 = 3;
constexpr uint32_t rt_type_u32 = 4;
constexpr uint32_t rt_type_i64 = 5;
constexpr uint32_t rt_type_os = 6;
constexpr uint32_t rt_type_enum = 7;
constexpr uint32_t rt_type_value_type = 8;
constexpr uint32_t rt_type_object = 9;

inline void require(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

inline void check_core_image(const Module& core) {
    require(linked_core_module(core), "invalid runtime info CoreLib identity");
    constexpr std::string_view hash = sizeof(void*) == 8
        ? "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
        : "d905ac7b156baf8de3e698f8d55ab615efe10f31945b8cb109e52c02dbc5aa9f";
    constexpr auto hex = "0123456789abcdef";
    size_t i = 0;
    for (const auto b : core.image.sha256) {
        require(hash[i++] == hex[b >> 4] && hash[i++] == hex[b & 15],
                "unverified runtime info CoreLib image");
    }
}

enum class EdgeKind : uint8_t {
    None,
    Dead,
    Body,
    ConstructBody,
    VirtualCall, // CoreLib callvirt resolved to a verified CoreLib override
    // Genuine OS / VM service leaves
    ResourceLookup,
    BCryptGenRandom,
    LoadLibraryExPInvoke,
    GetSymbolPInvoke,
    GetCurrentProcessPInvoke,
    GetNativeSystemInfoPInvoke,
    SetLastErrorPInvoke,
    GetLastErrorPInvoke,
    SetLastPInvokeError,
    RtlGetVersionPInvoke,
    NewStringFromSpan,
    NewStringFromCharPtr,
    UnsafeAs,
    UnsafeAdd,
    UnsafeAddByteOffset,
    UnsafeReadUnaligned,
    UnsafeCopyBlockUnaligned,
    UnsafeIsNullRef,
    IsReferenceOrContainsReferences,
    GetSpanDataFrom,
    SpanHelpersMemmove,
    CompareExchangeObject,
    HardwareFalse,
    TypeGetTypeHandle,
    TypeIsValueTypeImpl,
    TypeGetBaseType,
    OrdinalCompareNonAscii,
    OrdinalToUpper,
    MemoryOverlaps,
    ArrayPoolShared,
    ArrayPoolRent,
    ArrayPoolReturn,
    // Calli (StandAloneSig) in get_OSArchitecture
    CalliIsWow64Process2,
};

enum class FieldKind : uint8_t {
    None,
    OSPlatformFreeBSD,
    OSPlatformLinux,
    OSPlatformOSX,
    OSPlatformWindows,
    OSPlatformName,
    OSDescriptionStatic,
    OSArchPlusOneStatic,
    EnvOSVersionStatic,
    StringEmpty,
    StringLength,
    StringFirstChar,
    BitConverterIsLittleEndian,
    IntPtrZero,
    MarvinDefaultSeed,
    OrdinalComparerIgnoreCase,
    OrdinalIgnoreCaseInstance,
    ExceptionMessage,
    ExceptionXcode,
    ExceptionHResult,
    ArgumentParamName,
    OperatingSystemPlatform,
    OperatingSystemVersion,
    OperatingSystemServicePack,
    VersionMajor,
    VersionMinor,
    VersionBuild,
    VersionRevision,
    RtlVersionSize,
    RtlVersionMajor,
    RtlVersionMinor,
    RtlVersionBuild,
    RtlVersionCsd,
    RtlVersionCsdFirstChar,
    SystemInfoArch,
    HandlerProvider,
    HandlerArray,
    HandlerChars,
    HandlerPos,
    HandlerHasCustom,
    SpanRef,
    SpanLen,
    RosRef,
    RosLen,
    TupleItem1,
    TupleItem2,
    RuntimeTypeHandleType,
    RvaDigitsTable,
    RvaDeBruijnTable,
};

enum class TypeKind : uint8_t {
    None,
    OSPlatform,
    Char,
    Byte,
    Int32,
    UInt32,
    Int64,
    OperatingSystem,
    EnumType,
    RuntimeType,
    IFormattable,
    ISpanFormattable,
    SpanChar,
    RosChar,
    RtlOsVersionInfoEx,
    SystemInfo,
    MethodVar0,
    TypeVar0,
};

struct Edge {
    EdgeKind kind = EdgeKind::None;
    FieldKind field = FieldKind::None;
    TypeKind type = TypeKind::None;
    const Method* callee = nullptr;
    size_t child = 0;
    uint32_t literal_index = 0; // 1-based into Graph::literals
    int32_t extra = 0;          // element width or type tag for Unsafe/services
};

struct Body {
    Function function;
    uint8_t elem_tag = elem_none;
    std::vector<Edge> edges;
    bool complete = false;
};

struct Types {
    uint32_t os_platform = 0;
    uint32_t runtime_info = 0;
    uint32_t architecture = 0;
    uint32_t object = 0;
    uint32_t string = 0;
    uint32_t char_t = 0;
    uint32_t byte_t = 0;
    uint32_t i32_t = 0;
    uint32_t u32_t = 0;
    uint32_t i64_t = 0;
    uint32_t intptr_t = 0;
    uint32_t enum_t = 0;
    uint32_t type_t = 0;
    uint32_t runtime_type = 0;
    uint32_t runtime_type_handle = 0;
    uint32_t bit_converter = 0;
    uint32_t exception = 0;
    uint32_t system_exception = 0;
    uint32_t arg_ex = 0;
    uint32_t arg_null = 0;
    uint32_t arg_range = 0;
    uint32_t sr = 0;
    uint32_t string_comparer = 0;
    uint32_t ordinal_comparer = 0;
    uint32_t ordinal_ic_comparer = 0;
    uint32_t marvin = 0;
    uint32_t bit_ops = 0;
    uint32_t ordinal = 0;
    uint32_t utf16_util = 0;
    uint32_t operating_system = 0;
    uint32_t environment = 0;
    uint32_t version = 0;
    uint32_t native_library = 0;
    uint32_t handler = 0;
    uint32_t number = 0;
    uint32_t formatting_helpers = 0;
    uint32_t span = 0;
    uint32_t ros = 0;
    uint32_t value_tuple2 = 0;
    uint32_t memory_marshal = 0;
    uint32_t memory_ext = 0;
    uint32_t unsafe_t = 0;
    uint32_t buffer = 0;
    uint32_t span_helpers = 0;
    uint32_t runtime_helpers = 0;
    uint32_t interlocked = 0;
    uint32_t math = 0;
    uint32_t array_pool = 0;
    uint32_t i_formattable = 0;
    uint32_t i_span_formattable = 0;
    uint32_t i_number_base = 0;
    uint32_t i_utf_char = 0;
    uint32_t interop = 0;
    uint32_t kernel32 = 0;
    uint32_t ntdll = 0;
    uint32_t bcrypt = 0;
    uint32_t rtl_os_version = 0;
    uint32_t rtl_csd_buf = 0;
    uint32_t system_info = 0;
    uint32_t utf16_marshaller = 0;
    uint32_t marshal = 0;
    uint32_t vector128 = 0;
    uint32_t lzcnt = 0;
    uint32_t x86base = 0;
};

struct Graph {
    const Module& core;
    uint32_t entry_token = 0;
    uint32_t owner_token = 0;
    bool constrained_obj = false;
    Signature signature{};
    Type receiver{};
    Types types{};
    size_t bytes = 0;

    std::vector<Body> bodies;
    std::map<std::pair<uint32_t, uint8_t>, size_t> body_map;
    std::deque<size_t> pending;

    std::vector<std::u16string> literals;
    std::map<uint32_t, uint32_t> literal_map;

    // Optional .cctor body indices (UINT32_MAX when not needed by this graph).
    size_t os_platform_cctor = SIZE_MAX;
    size_t comparer_cctor = SIZE_MAX;
    size_t marvin_cctor = SIZE_MAX;

    // Optional CoreLib FieldRVA byte tables read via metadata::read_core_*.
    std::vector<uint8_t> digits_rva;   // 04002570 (32 x 8 = 256 bytes)
    std::vector<uint8_t> debruijn_rva; // 04002576 (32 bytes)

    Graph(const Module& core_module, uint32_t declaration, uint32_t owner, bool constrained)
        : core(core_module), entry_token(declaration), owner_token(owner), constrained_obj(constrained) {
        check_core_image(core);
        discover_types();
        validate_entry_and_signature();
        const auto root_idx = enqueue_body(entry_token, elem_none);
        require(root_idx == 0, "unexpected root body index");
        while (!pending.empty()) {
            const auto idx = pending.front();
            pending.pop_front();
            analyze_body(idx);
        }
    }

    uint32_t find_type(std::string_view ns, std::string_view name, uint32_t enclosing = 0) const {
        const auto& t = core.tables;
        const auto n = t.count(2);
        if (!enclosing) {
            for (uint32_t rid = 1; rid <= n; ++rid) {
                if (t.string(t.get(2, rid, 1)) == name && t.string(t.get(2, rid, 2)) == ns) {
                    const auto flags = t.get(2, rid, 0) & 7u;
                    if (flags <= 1u) return 0x02000000u | rid;
                }
            }
            return 0;
        }
        const auto enc_rid = enclosing & token_mask;
        const auto nc = t.count(41);
        for (uint32_t row = 1; row <= nc; ++row) {
            if (t.get(41, row, 1) != enc_rid) continue;
            const auto nested = t.get(41, row, 0);
            if (t.string(t.get(2, nested, 1)) == name) return 0x02000000u | nested;
        }
        return 0;
    }

    uint32_t require_type(std::string_view ns, std::string_view name, uint32_t enclosing = 0) const {
        const auto tok = find_type(ns, name, enclosing);
        require(tok != 0, "missing CoreLib type for runtime info");
        return tok;
    }

    const Method* find_method(uint32_t owner_td, std::string_view name,
                              std::initializer_list<uint8_t> sig) const {
        const auto& t = core.tables;
        const auto row = owner_td & token_mask;
        const auto first = t.get(2, row, 5);
        const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
        for (uint32_t rid = first; rid < end; ++rid) {
            const auto& m = core.image.methods.at(rid - 1);
            if (m.name != name || m.signature_size != sig.size()) continue;
            if (std::equal(sig.begin(), sig.end(), core.image.bytes.data() + m.signature_offset))
                return &m;
        }
        return nullptr;
    }

    const Method* find_method_by_name(uint32_t owner_td, std::string_view name, uint32_t param_count,
                                      uint8_t call_conv = 0xffu) const {
        const auto& t = core.tables;
        const auto row = owner_td & token_mask;
        const auto first = t.get(2, row, 5);
        const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
        for (uint32_t rid = first; rid < end; ++rid) {
            const auto& m = core.image.methods.at(rid - 1);
            if (m.name != name || m.parameter_count != param_count) continue;
            if (call_conv != 0xffu && m.calling_convention != call_conv) continue;
            return &m;
        }
        return nullptr;
    }

    void discover_types() {
        types.os_platform = require_type("System.Runtime.InteropServices", "OSPlatform");
        types.runtime_info = require_type("System.Runtime.InteropServices", "RuntimeInformation");
        types.architecture = require_type("System.Runtime.InteropServices", "Architecture");
        types.object = require_type("System", "Object");
        types.string = require_type("System", "String");
        types.char_t = require_type("System", "Char");
        types.byte_t = require_type("System", "Byte");
        types.i32_t = require_type("System", "Int32");
        types.u32_t = require_type("System", "UInt32");
        types.i64_t = require_type("System", "Int64");
        types.intptr_t = require_type("System", "IntPtr");
        types.enum_t = require_type("System", "Enum");
        types.type_t = require_type("System", "Type");
        types.runtime_type = require_type("System", "RuntimeType");
        types.runtime_type_handle = require_type("System", "RuntimeTypeHandle");
        types.bit_converter = require_type("System", "BitConverter");
        types.exception = require_type("System", "Exception");
        types.system_exception = require_type("System", "SystemException");
        types.arg_ex = require_type("System", "ArgumentException");
        types.arg_null = require_type("System", "ArgumentNullException");
        types.arg_range = require_type("System", "ArgumentOutOfRangeException");
        types.sr = require_type("System", "SR");
        types.string_comparer = require_type("System", "StringComparer");
        types.ordinal_comparer = require_type("System", "OrdinalComparer");
        types.ordinal_ic_comparer = require_type("System", "OrdinalIgnoreCaseComparer");
        types.marvin = require_type("System", "Marvin");
        types.bit_ops = require_type("System.Numerics", "BitOperations");
        types.ordinal = require_type("System.Globalization", "Ordinal");
        types.utf16_util = require_type("System.Text.Unicode", "Utf16Utility");
        types.operating_system = require_type("System", "OperatingSystem");
        types.environment = require_type("System", "Environment");
        types.version = require_type("System", "Version");
        types.native_library = require_type("System.Runtime.InteropServices", "NativeLibrary");
        types.handler = require_type("System.Runtime.CompilerServices", "DefaultInterpolatedStringHandler");
        types.number = require_type("System", "Number");
        types.formatting_helpers = require_type("System.Buffers.Text", "FormattingHelpers");
        types.span = require_type("System", "Span`1");
        types.ros = require_type("System", "ReadOnlySpan`1");
        types.value_tuple2 = require_type("System", "ValueTuple`2");
        types.memory_marshal = require_type("System.Runtime.InteropServices", "MemoryMarshal");
        types.memory_ext = require_type("System", "MemoryExtensions");
        types.unsafe_t = require_type("System.Runtime.CompilerServices", "Unsafe");
        types.buffer = require_type("System", "Buffer");
        types.span_helpers = require_type("System", "SpanHelpers");
        types.runtime_helpers = require_type("System.Runtime.CompilerServices", "RuntimeHelpers");
        types.interlocked = require_type("System.Threading", "Interlocked");
        types.math = require_type("System", "Math");
        types.array_pool = require_type("System.Buffers", "ArrayPool`1");
        types.i_formattable = require_type("System", "IFormattable");
        types.i_span_formattable = require_type("System", "ISpanFormattable");
        types.i_number_base = require_type("System.Numerics", "INumberBase`1");
        types.i_utf_char = require_type("System", "IUtfChar`1");
        types.interop = require_type("", "Interop");
        types.kernel32 = require_type("", "Kernel32", types.interop);
        types.ntdll = require_type("", "NtDll", types.interop);
        types.bcrypt = require_type("", "BCrypt", types.interop);
        types.rtl_os_version = require_type("", "RTL_OSVERSIONINFOEX", types.ntdll);
        types.rtl_csd_buf = require_type("", "<szCSDVersion>e__FixedBuffer", types.rtl_os_version);
        types.system_info = require_type("", "SYSTEM_INFO", types.kernel32);
        types.utf16_marshaller = require_type("System.Runtime.InteropServices.Marshalling", "Utf16StringMarshaller");
        types.marshal = require_type("System.Runtime.InteropServices", "Marshal");
        types.vector128 = require_type("System.Runtime.Intrinsics", "Vector128");
        types.lzcnt = require_type("System.Runtime.Intrinsics.X86", "Lzcnt");
        types.x86base = require_type("System.Runtime.Intrinsics.X86", "X86Base");
    }

    const Method& method_at(uint32_t token) const {
        const auto rid = token & token_mask;
        require((token >> 24) == 6 && rid && rid <= core.image.methods.size(), "invalid CoreLib MethodDef");
        const auto& m = core.image.methods.at(rid - 1);
        require(m.token == token, "corrupt CoreLib MethodDef token");
        return m;
    }

    bool sig_matches(const Method& m, std::initializer_list<uint8_t> expected) const {
        if (m.signature_size != expected.size() || m.signature_offset > core.image.bytes.size() ||
            m.signature_size > core.image.bytes.size() - m.signature_offset) return false;
        return std::equal(expected.begin(), expected.end(), core.image.bytes.data() + m.signature_offset);
    }

    void validate_entry_and_signature() {
        const auto& m = method_at(entry_token);
        require(core.owners.at(entry_token) == owner_token && m.rva && m.il_size &&
                !(m.impl_flags & 0x1007u) && !(m.flags & 0x2400u),
                "runtime info entry is not ordinary CoreLib IL");
        const Type os_t{Kind::OSPlatform};
        const Type str_t{Kind::String};
        const Type i32_t{Kind::I32};
        const Type obj_t{Kind::Object};
        if (owner_token == types.os_platform) {
            const auto& cls = core.classes.at(types.os_platform);
            // CoreLib defines System.ValueType locally. ClassInfo::value_type is
            // set only for value types with an external TypeRef base.
            require(cls.base == require_type("System", "ValueType") &&
                    cls.sealed && !cls.abstract && !cls.generic, "invalid OSPlatform definition");
            if (m.name == "get_FreeBSD" || m.name == "get_Linux" ||
                m.name == "get_OSX" || m.name == "get_Windows") {
                require(!constrained_obj && !m.calling_convention && m.parameter_count == 0,
                        "invalid OSPlatform static getter");
                signature = {os_t, {}, false};
            } else if (m.name == "Create") {
                require(!constrained_obj && !m.calling_convention && m.parameter_count == 1,
                        "invalid OSPlatform.Create");
                signature = {os_t, {str_t}, false};
            } else if (m.name == "op_Equality" || m.name == "op_Inequality") {
                require(!constrained_obj && !m.calling_convention && m.parameter_count == 2,
                        "invalid OSPlatform operator");
                signature = {i32_t, {os_t, os_t}, false};
            } else if (m.name == "Equals" && m.calling_convention == 0x20 && m.parameter_count == 1) {
                if (sig_matches(m, {0x20, 1, 2, 0x1c})) {
                    signature = {i32_t, {obj_t}, true};
                    receiver = os_t;
                } else {
                    require(!constrained_obj, "constrained Object.Equals requires object parameter");
                    signature = {i32_t, {os_t}, true};
                    receiver = os_t;
                }
            } else if (m.name == "GetHashCode" && sig_matches(m, {0x20, 0, 8})) {
                signature = {i32_t, {}, true};
                receiver = os_t;
            } else if (m.name == "ToString" && sig_matches(m, {0x20, 0, 0x0e})) {
                signature = {str_t, {}, true};
                receiver = os_t;
            } else {
                require(false, "unsupported OSPlatform entry");
            }
            return;
        }
        require(owner_token == types.runtime_info && !constrained_obj && !m.calling_convention,
                "unsupported runtime info owner");
        if (m.name == "get_ProcessArchitecture" || m.name == "get_OSArchitecture") {
            require(m.parameter_count == 0, "invalid Architecture getter");
            signature = {i32_t, {}, false};
        } else if (m.name == "get_FrameworkDescription" || m.name == "get_OSDescription") {
            require(sig_matches(m, {0, 0, 0x0e}), "invalid description getter");
            signature = {str_t, {}, false};
        } else if (m.name == "IsOSPlatform") {
            require(m.parameter_count == 1, "invalid IsOSPlatform signature");
            signature = {i32_t, {os_t}, false};
        } else {
            require(false, "unsupported RuntimeInformation entry");
        }
    }

    uint32_t intern_literal(uint32_t us_token) {
        const auto it = literal_map.find(us_token);
        if (it != literal_map.end()) return it->second;
        const metadata::UserStringHeap us(core.pe);
        const auto text = us.read_with_control_flags(us_token, 0, 1024);
        literals.push_back(text);
        const auto idx = static_cast<uint32_t>(literals.size());
        literal_map.emplace(us_token, idx);
        return idx;
    }

    size_t enqueue_body(uint32_t token, uint8_t elem) {
        const auto key = std::make_pair(token, elem);
        const auto it = body_map.find(key);
        if (it != body_map.end()) return it->second;
        require(bodies.size() < max_bodies, "runtime info body limit");
        const auto& m = method_at(token);
        const auto rid = token & token_mask;
        const auto& t = core.tables;
        const auto header = core.pe.method_body(m.rva, t.offset(6, rid, 0),
                                                {t.count(1), t.count(2), t.count(27)});
        require(m.rva && m.il_size && m.il_size <= 2048 && !(m.impl_flags & 0x1007u) &&
                !(m.flags & 0x2400u) && !m.has_sections && !header.has_sections &&
                header.il.offset == m.il_offset && header.il.size == m.il_size &&
                header.max_stack == m.max_stack && m.max_stack <= 16,
                "invalid CoreLib method body in runtime info graph");
        Body body;
        body.elem_tag = elem;
        body.function.method = &m;
        body.function.owner = core.owners.at(token);
        body.function.origin = &core.image;
        decode(core, body.function);
        bytes += m.il_size;
        const auto idx = bodies.size();
        bodies.push_back(std::move(body));
        body_map.emplace(key, idx);
        pending.push_back(idx);
        return idx;
    }

    uint8_t decode_spec_elem(uint32_t mspec_token, uint8_t caller_elem, uint8_t* second = nullptr) const {
        const auto rid = mspec_token & token_mask;
        require((mspec_token >> 24) == 43 && rid && rid <= core.tables.count(43), "invalid MethodSpec");
        const auto blob = core.tables.blob(core.tables.get(43, rid, 1));
        const auto* p = core.image.bytes.data() + blob.offset;
        require(blob.size >= 3 && p[0] == 0x0a && (p[1] == 1 || p[1] == 2), "unsupported MethodSpec arity");
        size_t pos = 2;
        const auto read_one = [&]() -> uint8_t {
            require(pos < blob.size, "truncated MethodSpec");
            const uint8_t tag = p[pos++];
            if (tag == 0x1e) {
                require(pos < blob.size && p[pos] == 0, "unsupported MVAR index");
                ++pos;
                return caller_elem;
            }
            if (tag == 0x13) {
                require(pos < blob.size && p[pos] == 0, "unsupported VAR index");
                ++pos;
                return caller_elem;
            }
            if (tag == 0x03 || tag == 0x05 || tag == 0x07 || tag == 0x08 || tag == 0x09 ||
                tag == 0x0a || tag == 0x0b || tag == 0x1c) {
                return tag;
            }
            if (tag == 0x12) {
                // Class coded token (e.g. System.OperatingSystem in Interlocked.CompareExchange<OperatingSystem>)
                uint32_t coded = 0;
                const uint8_t b0 = p[pos++];
                if ((b0 & 0x80u) == 0) coded = b0;
                else if ((b0 & 0xc0u) == 0x80u) {
                    require(pos < blob.size, "truncated class token");
                    coded = (uint32_t(b0 & 0x3fu) << 8) | p[pos++];
                } else {
                    require(pos + 2 < blob.size, "truncated 4-byte class token");
                    coded = (uint32_t(b0 & 0x1fu) << 24) | (uint32_t(p[pos]) << 16) |
                            (uint32_t(p[pos + 1]) << 8) | p[pos + 2];
                    pos += 3;
                }
                if ((coded & 3u) == 0 && (0x02000000u | (coded >> 2)) == types.operating_system)
                    return elem_os;
                return elem_none;
            }
            return elem_none;
        };
        const auto first = read_one();
        if (p[1] == 2) {
            const auto s = read_one();
            if (second) *second = s;
        }
        return first;
    }

    uint32_t typespec_head(uint32_t tspec_token, uint8_t caller_elem, uint8_t& arg_elem) const {
        const auto rid = tspec_token & token_mask;
        require((tspec_token >> 24) == 27 && rid && rid <= core.tables.count(27), "invalid TypeSpec");
        const auto blob = core.tables.blob(core.tables.get(27, rid, 0));
        const auto* p = core.image.bytes.data() + blob.offset;
        arg_elem = elem_none;
        if (blob.size == 2 && p[0] == 0x1e && p[1] == 0) {
            arg_elem = caller_elem;
            return 0x1e00u;
        }
        if (blob.size == 2 && p[0] == 0x13 && p[1] == 0) {
            arg_elem = caller_elem;
            return 0x1300u;
        }
        if (blob.size < 5 || p[0] != 0x15 || (p[1] != 0x11 && p[1] != 0x12)) return 0;
        size_t pos = 2;
        uint32_t coded = 0;
        const uint8_t b0 = p[pos++];
        if ((b0 & 0x80u) == 0) coded = b0;
        else if ((b0 & 0xc0u) == 0x80u) {
            require(pos < blob.size, "truncated TypeSpec");
            coded = (uint32_t(b0 & 0x3fu) << 8) | p[pos++];
        } else {
            return 0;
        }
        if ((coded & 3u) != 0) return 0;
        const uint32_t def = 0x02000000u | (coded >> 2);
        if (pos >= blob.size) return def;
        const uint8_t arity = p[pos++];
        if (arity >= 1 && pos < blob.size) {
            const uint8_t a = p[pos++];
            if (a == 0x1e || a == 0x13) arg_elem = caller_elem;
            else arg_elem = a;
        }
        return def;
    }

    TypeKind resolve_type_operand(uint32_t tok, uint8_t elem) const {
        if ((tok >> 24) == 2) {
            if (tok == types.os_platform) return TypeKind::OSPlatform;
            if (tok == types.char_t) return TypeKind::Char;
            if (tok == types.byte_t) return TypeKind::Byte;
            if (tok == types.i32_t) return TypeKind::Int32;
            if (tok == types.u32_t) return TypeKind::UInt32;
            if (tok == types.i64_t) return TypeKind::Int64;
            if (tok == types.operating_system) return TypeKind::OperatingSystem;
            if (tok == types.enum_t) return TypeKind::EnumType;
            if (tok == types.runtime_type) return TypeKind::RuntimeType;
            if (tok == types.i_formattable) return TypeKind::IFormattable;
            if (tok == types.i_span_formattable) return TypeKind::ISpanFormattable;
            if (tok == types.rtl_os_version) return TypeKind::RtlOsVersionInfoEx;
            if (tok == types.system_info) return TypeKind::SystemInfo;
            return TypeKind::None;
        }
        if ((tok >> 24) == 27) {
            uint8_t arg = elem_none;
            const auto head = typespec_head(tok, elem, arg);
            if (head == 0x1e00u) return TypeKind::MethodVar0;
            if (head == 0x1300u) return TypeKind::TypeVar0;
            if (head == types.span && arg == elem_char) return TypeKind::SpanChar;
            if (head == types.ros && arg == elem_char) return TypeKind::RosChar;
        }
        return TypeKind::None;
    }

    FieldKind resolve_field(uint32_t tok, uint8_t elem) {
        const auto& t = core.tables;
        if ((tok >> 24) == 4) {
            const auto rid = tok & token_mask;
            require(rid && rid <= t.count(4), "invalid CoreLib FieldDef");
            const auto owner = core.owners.at(tok);
            const auto name = t.string(t.get(4, rid, 1));
            const auto flags = t.get(4, rid, 0);
            if (owner == types.os_platform) {
                if (name == "<FreeBSD>k__BackingField") {
                    ensure_cctor(types.os_platform, os_platform_cctor);
                    return FieldKind::OSPlatformFreeBSD;
                }
                if (name == "<Linux>k__BackingField") {
                    ensure_cctor(types.os_platform, os_platform_cctor);
                    return FieldKind::OSPlatformLinux;
                }
                if (name == "<OSX>k__BackingField") {
                    ensure_cctor(types.os_platform, os_platform_cctor);
                    return FieldKind::OSPlatformOSX;
                }
                if (name == "<Windows>k__BackingField") {
                    ensure_cctor(types.os_platform, os_platform_cctor);
                    return FieldKind::OSPlatformWindows;
                }
                if (name == "<Name>k__BackingField") return FieldKind::OSPlatformName;
            }
            if (owner == types.runtime_info) {
                if (name == "s_osDescription") return FieldKind::OSDescriptionStatic;
                if (name == "s_osArchPlusOne") return FieldKind::OSArchPlusOneStatic;
            }
            if (owner == types.environment && name == "s_osVersion") return FieldKind::EnvOSVersionStatic;
            if (owner == types.string) {
                if (name == "Empty") return FieldKind::StringEmpty;
                if (name == "_stringLength") return FieldKind::StringLength;
                if (name == "_firstChar") return FieldKind::StringFirstChar;
            }
            if (owner == types.bit_converter && name == "IsLittleEndian") return FieldKind::BitConverterIsLittleEndian;
            if (owner == types.runtime_type_handle && name == "m_type") return FieldKind::RuntimeTypeHandleType;
            if (owner == types.intptr_t && name == "Zero") return FieldKind::IntPtrZero;
            if (owner == types.marvin && name == "<DefaultSeed>k__BackingField") {
                ensure_cctor(types.marvin, marvin_cctor);
                return FieldKind::MarvinDefaultSeed;
            }
            if (owner == types.ordinal_comparer && name == "_ignoreCase") return FieldKind::OrdinalComparerIgnoreCase;
            if (owner == types.ordinal_ic_comparer && name == "Instance") {
                ensure_cctor(types.ordinal_ic_comparer, comparer_cctor);
                return FieldKind::OrdinalIgnoreCaseInstance;
            }
            if (owner == types.exception) {
                if (name == "_message") return FieldKind::ExceptionMessage;
                if (name == "_xcode") return FieldKind::ExceptionXcode;
                if (name == "_HResult") return FieldKind::ExceptionHResult;
            }
            if (owner == types.arg_ex && name == "_paramName") return FieldKind::ArgumentParamName;
            if (owner == types.operating_system) {
                if (name == "_platform") return FieldKind::OperatingSystemPlatform;
                if (name == "_version") return FieldKind::OperatingSystemVersion;
                if (name == "_servicePack") return FieldKind::OperatingSystemServicePack;
            }
            if (owner == types.version) {
                if (name == "_Major") return FieldKind::VersionMajor;
                if (name == "_Minor") return FieldKind::VersionMinor;
                if (name == "_Build") return FieldKind::VersionBuild;
                if (name == "_Revision") return FieldKind::VersionRevision;
            }
            if (owner == types.rtl_os_version) {
                if (name == "dwOSVersionInfoSize") return FieldKind::RtlVersionSize;
                if (name == "dwMajorVersion") return FieldKind::RtlVersionMajor;
                if (name == "dwMinorVersion") return FieldKind::RtlVersionMinor;
                if (name == "dwBuildNumber") return FieldKind::RtlVersionBuild;
                if (name == "szCSDVersion") return FieldKind::RtlVersionCsd;
            }
            if (owner == types.rtl_csd_buf && name == "FixedElementField") return FieldKind::RtlVersionCsdFirstChar;
            if (owner == types.system_info && name == "wProcessorArchitecture") return FieldKind::SystemInfoArch;
            if (owner == types.handler) {
                if (name == "_provider") return FieldKind::HandlerProvider;
                if (name == "_arrayToReturnToPool") return FieldKind::HandlerArray;
                if (name == "_chars") return FieldKind::HandlerChars;
                if (name == "_pos") return FieldKind::HandlerPos;
                if (name == "_hasCustomFormatter") return FieldKind::HandlerHasCustom;
            }
            // FieldRVA tables (0x100 HasFieldRVA | 0x30 Static+InitOnly)
            if ((flags & 0x130u) == 0x130u) {
                const auto owner_name = t.string(t.get(2, owner & token_mask, 1));
                if (owner_name == "<PrivateImplementationDetails>") {
                    // Distinguish 256-byte (32xInt64) CountDigits table vs 32-byte Log2DeBruijn table
                    try {
                        auto u64_bytes = metadata::read_core_u64_bytes(core.pe, core.tables, tok, 32);
                        if (u64_bytes.size() == 256) {
                            if (digits_rva.empty()) digits_rva = std::move(u64_bytes);
                            return FieldKind::RvaDigitsTable;
                        }
                    } catch (const metadata::ParseError&) {
                        // A byte-table FieldRVA has a different extent. Validate it below.
                    }
                    auto byte_data = metadata::read_core_byte_data(core.pe, core.tables, tok, 32);
                    if (byte_data.size() == 32) {
                        if (debruijn_rva.empty()) debruijn_rva = std::move(byte_data);
                        return FieldKind::RvaDeBruijnTable;
                    }
                }
            }
            return FieldKind::None;
        }
        if ((tok >> 24) == 10) {
            const auto rid = tok & token_mask;
            require(rid && rid <= t.count(10), "invalid CoreLib field MemberRef");
            const auto parent = t.get(10, rid, 0);
            const auto name = t.string(t.get(10, rid, 1));
            if ((parent & 7u) == 4) {
                uint8_t arg = elem_none;
                const auto head = typespec_head(0x1b000000u | (parent >> 3), elem, arg);
                if (head == types.span) {
                    if (name == "_reference") return FieldKind::SpanRef;
                    if (name == "_length") return FieldKind::SpanLen;
                }
                if (head == types.ros) {
                    if (name == "_reference") return FieldKind::RosRef;
                    if (name == "_length") return FieldKind::RosLen;
                }
                if (head == types.value_tuple2) {
                    if (name == "Item1") return FieldKind::TupleItem1;
                    if (name == "Item2") return FieldKind::TupleItem2;
                }
            }
        }
        return FieldKind::None;
    }

    void ensure_cctor(uint32_t owner_td, size_t& slot) {
        if (slot != SIZE_MAX) return;
        const auto* m = find_method(owner_td, ".cctor", {0, 0, 1});
        require(m != nullptr, "missing CoreLib .cctor");
        slot = enqueue_body(m->token, elem_none);
    }

    Edge resolve_call(const Body& caller, const Instruction& ins) {
        const auto op = ins.op;
        const auto tok = ins.operand;
        const auto table = tok >> 24;
        const auto rid = tok & token_mask;
        const bool is_ctor = op == 0x73;
        const auto& t = core.tables;

        // Helper for body edges
        const auto body_edge = [&](uint32_t mtok, uint8_t elem, EdgeKind kind = EdgeKind::None) -> Edge {
            const auto& target = method_at(mtok);
            const auto idx = enqueue_body(mtok, elem);
            EdgeKind k = kind != EdgeKind::None ? kind : (is_ctor ? EdgeKind::ConstructBody : EdgeKind::Body);
            return {k, FieldKind::None, TypeKind::None, &target, idx};
        };
        const auto svc_edge = [&](EdgeKind kind, const Method& target, int32_t extra = 0) -> Edge {
            return {kind, FieldKind::None, TypeKind::None, &target, 0, 0, extra};
        };

        // 1. MethodSpec (0x2Bxxxxxx)
        if (table == 43) {
            require(rid && rid <= t.count(43), "invalid CoreLib MethodSpec");
            const auto coded = t.get(43, rid, 0);
            require((coded & 1u) == 0, "unexpected MemberRef in CoreLib MethodSpec");
            const uint32_t base_tok = 0x06000000u | (coded >> 1);
            const auto& target = method_at(base_tok);
            const auto owner = core.owners.at(base_tok);
            uint8_t second = elem_none;
            const auto first = decode_spec_elem(tok, caller.elem_tag, &second);
            if (owner == types.unsafe_t) {
                if (target.name == "As") return svc_edge(EdgeKind::UnsafeAs, target, second);
                if (target.name == "Add") return svc_edge(EdgeKind::UnsafeAdd, target, first);
                if (target.name == "AddByteOffset") return svc_edge(EdgeKind::UnsafeAddByteOffset, target, first);
                if (target.name == "ReadUnaligned") return svc_edge(EdgeKind::UnsafeReadUnaligned, target, first);
                if (target.name == "IsNullRef") return svc_edge(EdgeKind::UnsafeIsNullRef, target, first);
                return {EdgeKind::Dead, FieldKind::None, TypeKind::None, &target};
            }
            if (owner == types.runtime_helpers) {
                if (target.name == "IsReferenceOrContainsReferences")
                    return svc_edge(EdgeKind::IsReferenceOrContainsReferences, target, first);
                if (target.name == "CreateSpan" && first == elem_i64)
                    return body_edge(base_tok, elem_i64);
                return {EdgeKind::Dead, FieldKind::None, TypeKind::None, &target};
            }
            if (owner == types.buffer && target.name == "Memmove" && first == elem_char)
                return body_edge(base_tok, elem_char);
            if (owner == types.interlocked && target.name == "CompareExchange" && first == elem_os)
                return body_edge(base_tok, elem_os);
            if (owner == types.arg_range && target.name == "ThrowIfNegative" && first == elem_i32)
                return body_edge(base_tok, elem_i32);
            if (owner == types.handler && target.name == "AppendFormatted" && first == elem_u32)
                return body_edge(base_tok, elem_u32);
            if (owner == types.number) {
                if ((target.name == "TryFormatUInt32" || target.name == "TryUInt32ToDecStr" ||
                     target.name == "UInt32ToDecChars" || target.name == "WriteTwoDigits") && first == elem_char)
                    return body_edge(base_tok, elem_char);
                return {EdgeKind::Dead, FieldKind::None, TypeKind::None, &target};
            }
            if (owner == types.memory_marshal) {
                if (target.name == "GetReference" && (first == elem_char || first == elem_byte))
                    return body_edge(base_tok, first);
                if (target.name == "AsBytes" && first == elem_char)
                    return body_edge(base_tok, elem_char);
                return {EdgeKind::Dead, FieldKind::None, TypeKind::None, &target};
            }
            if (owner == types.memory_ext && target.name == "Overlaps" && first == elem_char)
                return svc_edge(EdgeKind::MemoryOverlaps, target, elem_char);
            return {EdgeKind::Dead, FieldKind::None, TypeKind::None, &target};
        }

        // 2. MemberRef (0x0Axxxxxx) — generic Span<T>/ReadOnlySpan<T>/ValueTuple<uint,uint>/ArrayPool<char>
        //    or constrained interface calls (INumberBase<T>::IsNegative, IUtfChar<T>::CastFrom)
        if (table == 10) {
            require(rid && rid <= t.count(10), "invalid CoreLib MemberRef");
            const auto parent = t.get(10, rid, 0);
            const auto name = t.string(t.get(10, rid, 1));
            const auto mref_sig = t.blob(t.get(10, rid, 2));
            require((parent & 7u) == 4, "expected TypeSpec parent for CoreLib MemberRef");
            uint8_t arg = elem_none;
            const auto head = typespec_head(0x1b000000u | (parent >> 3), caller.elem_tag, arg);

            // Constrained static abstract interface calls inside generic CoreLib methods
            if (ins.constraint) {
                if (head == types.i_number_base && name == "IsNegative" && arg == elem_i32) {
                    const auto* m = find_method(types.i32_t, "IsNegative", {0, 1, 2, 8});
                    require(m != nullptr, "missing Int32::IsNegative");
                    return body_edge(m->token, elem_none);
                }
                if (head == types.i_utf_char && name == "CastFrom" && arg == elem_char) {
                    const auto* m = find_method(types.char_t, "System.IUtfChar<System.Char>.CastFrom", {0, 1, 3, 9});
                    require(m != nullptr, "missing Char::CastFrom(uint)");
                    return body_edge(m->token, elem_none);
                }
                return {EdgeKind::Dead};
            }

            if (head == types.array_pool && arg == elem_char) {
                const auto* m = find_method_by_name(types.array_pool, name,
                    name == "get_Shared" ? 0u : name == "Rent" ? 1u : 2u);
                require(m != nullptr, "missing ArrayPool<char> method");
                if (name == "get_Shared") return svc_edge(EdgeKind::ArrayPoolShared, *m);
                if (name == "Rent") return svc_edge(EdgeKind::ArrayPoolRent, *m);
                if (name == "Return") return svc_edge(EdgeKind::ArrayPoolReturn, *m);
            }

            if (head == types.span || head == types.ros || head == types.value_tuple2) {
                // Match exact MemberRef signature against the generic TypeDef's MethodDefs
                const auto row = head & token_mask;
                const auto first = t.get(2, row, 5);
                const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
                for (uint32_t mrid = first; mrid < end; ++mrid) {
                    const auto& m = core.image.methods.at(mrid - 1);
                    if (m.name != name || m.signature_size != mref_sig.size) continue;
                    if (std::equal(core.image.bytes.data() + mref_sig.offset,
                                   core.image.bytes.data() + mref_sig.offset + mref_sig.size,
                                   core.image.bytes.data() + m.signature_offset)) {
                        return body_edge(m.token, arg);
                    }
                }
            }
            return {EdgeKind::Dead};
        }

        // 3. MethodDef (0x06xxxxxx)
        require(table == 6, "unexpected call operand table");
        const auto& target = method_at(tok);
        const auto owner = core.owners.at(tok);

        // Genuine OS / VM service leaves
        if (owner == types.sr && target.name == "GetResourceString" && target.parameter_count == 1)
            return svc_edge(EdgeKind::ResourceLookup, target);
        if (owner == types.bcrypt && target.name == "BCryptGenRandom")
            return svc_edge(EdgeKind::BCryptGenRandom, target);
        if (owner == types.kernel32) {
            if (target.name.find("LoadLibraryEx") != std::string::npos && !target.rva)
                return svc_edge(EdgeKind::LoadLibraryExPInvoke, target);
            if (target.name == "GetCurrentProcess" && !target.rva)
                return svc_edge(EdgeKind::GetCurrentProcessPInvoke, target);
            if (target.name == "GetNativeSystemInfo" && !target.rva)
                return svc_edge(EdgeKind::GetNativeSystemInfoPInvoke, target);
            if (target.name == "SetLastError" && !target.rva)
                return svc_edge(EdgeKind::SetLastErrorPInvoke, target);
            if (target.name == "GetLastError" && !target.rva)
                return svc_edge(EdgeKind::GetLastErrorPInvoke, target);
            if (target.name == "LoadLibraryEx" && target.rva)
                return body_edge(tok, elem_none);
        }
        if (owner == types.native_library) {
            if (target.name.find("GetSymbol") != std::string::npos && !target.rva)
                return svc_edge(EdgeKind::GetSymbolPInvoke, target);
            if ((target.name == "TryGetExport" || target.name == "GetSymbol") && target.rva)
                return body_edge(tok, elem_none);
        }
        if (owner == types.marshal) {
            if (target.name == "SetLastPInvokeError" && !target.rva)
                return svc_edge(EdgeKind::SetLastPInvokeError, target);
            if ((target.name == "SetLastSystemError" || target.name == "GetLastSystemError") && target.rva)
                return body_edge(tok, elem_none);
        }
        if (owner == types.ntdll) {
            if (target.name.find("RtlGetVersion") != std::string::npos && !target.rva)
                return svc_edge(EdgeKind::RtlGetVersionPInvoke, target);
            if ((target.name == "RtlGetVersionEx" || target.name == "RtlGetVersion") && target.rva)
                return body_edge(tok, elem_none);
        }
        if (owner == types.string && target.name == ".ctor" && !target.rva) {
            if (sig_matches(target, {0x20, 1, 1, 0x0f, 3}))
                return svc_edge(EdgeKind::NewStringFromCharPtr, target);
            if (target.parameter_count == 1)
                return svc_edge(EdgeKind::NewStringFromSpan, target);
        }
        if (owner == types.unsafe_t && target.name == "CopyBlockUnaligned")
            return svc_edge(EdgeKind::UnsafeCopyBlockUnaligned, target);
        if (owner == types.runtime_helpers && target.name == "GetSpanDataFrom")
            return svc_edge(EdgeKind::GetSpanDataFrom, target);
        if (owner == types.span_helpers && target.name == "Memmove")
            return svc_edge(EdgeKind::SpanHelpersMemmove, target);
        if (owner == types.interlocked && target.name == "CompareExchangeObject")
            return svc_edge(EdgeKind::CompareExchangeObject, target);
        if ((owner == types.vector128 && target.name == "get_IsHardwareAccelerated") ||
            ((owner == types.lzcnt || owner == types.x86base) && target.name == "get_IsSupported"))
            return svc_edge(EdgeKind::HardwareFalse, target);
        if (owner == types.type_t) {
            if (target.name == "get_TypeHandle") return svc_edge(EdgeKind::TypeGetTypeHandle, target);
            if (target.name == "IsValueTypeImpl") return svc_edge(EdgeKind::TypeIsValueTypeImpl, target);
            if (target.name == "get_BaseType") return svc_edge(EdgeKind::TypeGetBaseType, target);
            if (target.name == "GetTypeFromHandle" || target.name == "op_Equality" ||
                target.name == "op_Inequality" || target.name == "get_IsEnum" ||
                target.name == "IsSubclassOf" || target.name == "get_IsValueType")
                return body_edge(tok, elem_none);
            return {EdgeKind::Dead, FieldKind::None, TypeKind::None, &target};
        }
        if (owner == types.ordinal) {
            if (target.name == "CompareStringIgnoreCaseNonAscii")
                return svc_edge(EdgeKind::OrdinalCompareNonAscii, target);
            if (target.name == "ToUpperOrdinal")
                return svc_edge(EdgeKind::OrdinalToUpper, target);
            if (target.name == "EqualsIgnoreCase" || target.name == "EqualsIgnoreCase_Scalar" ||
                target.name == "CompareStringIgnoreCase")
                return body_edge(tok, elem_none);
            return {EdgeKind::Dead, FieldKind::None, TypeKind::None, &target};
        }

        // Virtual dispatch in CoreLib -> CoreLib (PE-verified override!)
        if (op == 0x6f && owner == types.string_comparer && target.name == "GetHashCode" &&
            sig_matches(target, {0x20, 1, 8, 0x0e})) {
            const auto* impl = find_method(types.ordinal_ic_comparer, "GetHashCode", {0x20, 1, 8, 0x0e});
            require(impl != nullptr, "missing OrdinalIgnoreCaseComparer::GetHashCode");
            return body_edge(impl->token, elem_none, EdgeKind::VirtualCall);
        }
        if (op == 0x6f && owner == types.i_span_formattable && target.name == "TryFormat" &&
            caller.elem_tag == elem_u32) {
            const auto* impl = find_method_by_name(types.u32_t, "TryFormat", 4, 0x20);
            require(impl != nullptr, "missing UInt32::TryFormat");
            return body_edge(impl->token, elem_none, EdgeKind::VirtualCall);
        }

        // Ordinary CoreLib IL bodies in the verified closure
        if (owner == types.os_platform || owner == types.runtime_info ||
            owner == types.object || owner == types.exception || owner == types.system_exception ||
            owner == types.arg_ex || owner == types.arg_null ||
            owner == types.string_comparer || owner == types.ordinal_comparer ||
            owner == types.ordinal_ic_comparer || owner == types.marvin || owner == types.bit_ops ||
            owner == types.utf16_util || owner == types.operating_system ||
            owner == types.version || owner == types.formatting_helpers ||
            owner == types.utf16_marshaller) {
            if (target.rva && !target.has_sections) return body_edge(tok, elem_none);
            return {EdgeKind::Dead, FieldKind::None, TypeKind::None, &target};
        }
        if (owner == types.sr) {
            if (target.name == "get_Argument_EmptyString" || target.name == "get_ArgumentNull_Generic")
                return body_edge(tok, elem_none);
            return {EdgeKind::Dead, FieldKind::None, TypeKind::None, &target};
        }
        if (owner == types.string) {
            if (target.name == "IsNullOrEmpty" || target.name == "get_Length" ||
                target.name == "GetRawStringData" || target.name == "GetPinnableReference" ||
                target.name == "Equals" || target.name == "CheckStringComparison" ||
                target.name == "EqualsOrdinalIgnoreCaseNoLengthCheck" ||
                target.name == "GetHashCodeOrdinalIgnoreCase" ||
                target.name == "TryCopyTo" || target.name == "Create") {
                if (target.rva && !target.has_sections) return body_edge(tok, elem_none);
            }
            return {EdgeKind::Dead, FieldKind::None, TypeKind::None, &target};
        }
        if (owner == types.environment) {
            if (target.name == "get_OSVersion" || target.name == "GetOSVersion")
                return body_edge(tok, elem_none);
            return {EdgeKind::Dead, FieldKind::None, TypeKind::None, &target};
        }
        if (owner == types.interop && target.name == "GetRandomBytes")
            return body_edge(tok, elem_none);
        if (owner == types.handler) {
            if (target.name == ".ctor" || target.name == "ToStringAndClear" ||
                target.name == "Clear" || target.name == "get_Text" ||
                target.name == "AppendLiteral" || target.name == "AppendFormatted") {
                if (target.rva && !target.has_sections) return body_edge(tok, elem_none);
            }
            return {EdgeKind::Dead, FieldKind::None, TypeKind::None, &target};
        }
        if (owner == types.u32_t && target.name == "Log2") return body_edge(tok, elem_none);
        if (owner == types.number && (target.name == "GetTwoDigitsBytesRef" || target.name == "get_TwoDigitsCharsAsBytes"))
            return body_edge(tok, elem_none);
        if (owner == types.memory_ext && target.name == "AsSpan") return body_edge(tok, elem_none);
        if (owner == types.math && (target.name == "DivRem" || target.name == "Min"))
            return body_edge(tok, elem_none);
        if (owner == types.char_t && (target.name == "IsAsciiLetter" || target.name == "IsAsciiLetterLower" ||
                                      target.name == "IsBetween"))
            return body_edge(tok, elem_none);
        if (owner == types.interlocked && target.name == "CompareExchange" &&
            sig_matches(target, {0, 3, 0x1c, 0x10, 0x1c, 0x1c, 0x1c}))
            return body_edge(tok, elem_none);

        return {EdgeKind::Dead, FieldKind::None, TypeKind::None, &target};
    }

    void analyze_body(size_t idx) {
        if (bodies[idx].complete) return;
        const auto count = bodies[idx].function.code.size();
        bodies[idx].edges.resize(count);
        for (size_t i = 0; i < count; ++i) {
            const auto ins = bodies[idx].function.code[i];
            const auto elem = bodies[idx].elem_tag;
            Edge edge{};
            switch (ins.op) {
            case 0x28: case 0x6f: case 0x73:
                edge = resolve_call(bodies[idx], ins);
                break;
            case 0x29: { // calli StandAloneSig
                const auto rid = ins.operand & token_mask;
                require((ins.operand >> 24) == 0x11 && rid && rid <= core.tables.count(17),
                        "invalid calli StandAloneSig");
                const auto blob = core.tables.blob(core.tables.get(17, rid, 0));
                constexpr uint8_t expected[] = {0x09, 0x03, 0x08, 0x18, 0x0f, 0x07, 0x0f, 0x07};
                require(blob.size == sizeof(expected) &&
                        std::equal(std::begin(expected), std::end(expected),
                                   core.image.bytes.data() + blob.offset),
                        "unsupported calli signature in runtime info");
                edge.kind = EdgeKind::CalliIsWow64Process2;
                break;
            }
            case 0x72: // ldstr
                edge.literal_index = intern_literal(ins.operand);
                break;
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: case 0x80:
                edge.field = resolve_field(ins.operand, elem);
                if (edge.field == FieldKind::None) edge.kind = EdgeKind::Dead;
                break;
            case 0xd0: // ldtoken
                if ((ins.operand >> 24) == 4) {
                    edge.field = resolve_field(ins.operand, elem);
                    if (edge.field == FieldKind::None) edge.kind = EdgeKind::Dead;
                } else {
                    edge.type = resolve_type_operand(ins.operand, elem);
                    if (edge.type == TypeKind::None) edge.kind = EdgeKind::Dead;
                }
                break;
            case 0x71: case 0x74: case 0x75: case 0x81: case 0x8c: case 0xa5: case 0xfe15: case 0xfe1c:
                edge.type = resolve_type_operand(ins.operand, elem);
                if (edge.type == TypeKind::None) edge.kind = EdgeKind::Dead;
                break;
            default:
                break;
            }
            bodies[idx].edges[i] = edge;
        }
        bodies[idx].complete = true;
    }
};

enum class MemKind : uint8_t {
    None,
    String,
    Scratch,
    RvaDigits,
    RvaDeBruijn,
    Slot,
    StaticOSVersion,
    RtlCsd,
};

enum class Tag : uint8_t {
    Empty, // Null reference, including a real return slot.
    Void, // No return slot.
    Int,
    Int64,
    Native,
    String,
    OSPlatform,
    BoxedOSPlatform,
    BoxedU32,
    OtherObject,
    Ref,
    Span,
    OperatingSystem,
    VersionObj,
    Handler,
    RtlVersion,
    SystemInfo,
    TupleU32,
    TypeObj,
    TypeHandle,
    FieldHandle,
    Comparer,
    ExceptionObj,
    ArrayPoolObj,
    CharArray,
};

struct Val {
    Tag tag = Tag::Empty;
    MemKind mem = MemKind::None;
    bool writable = false;
    uint32_t id = 0;
    uint32_t offset = 0; // byte offset for Ref / Span
    uint32_t count = 0;  // element count for Span
    uint64_t bits = 0;

    static Val i32(uint32_t v) { Val x{}; x.tag = Tag::Int; x.bits = v; return x; }
    static Val i64(uint64_t v) { Val x{}; x.tag = Tag::Int64; x.bits = v; return x; }
    static Val native(uint64_t v) { Val x{}; x.tag = Tag::Native; x.bits = v; return x; }
    static Val str(uint32_t sid) { Val x{}; x.tag = Tag::String; x.id = sid; return x; }
    static Val os_platform(uint32_t sid) { Val x{}; x.tag = Tag::OSPlatform; x.id = sid; return x; }
    static Val boxed_os_platform(uint32_t sid) { Val x{}; x.tag = Tag::BoxedOSPlatform; x.id = sid; return x; }
    static Val other_object(uint32_t oid) { Val x{}; x.tag = Tag::OtherObject; x.id = oid; return x; }
    static Val ref(MemKind m, uint32_t ref_id, uint32_t byte_off, bool wr = false) {
        Val x{}; x.tag = Tag::Ref; x.mem = m; x.id = ref_id; x.offset = byte_off; x.writable = wr; return x;
    }
};

struct ExceptionRec {
    const char* type_name = nullptr;
    uint32_t message = 0;
    uint32_t param = 0;
    int32_t hresult = 0;
    int32_t xcode = 0;
};

struct VersionRec {
    int32_t major = 0, minor = 0, build = -1, revision = -1;
};

struct OperatingSystemRec {
    int32_t platform = 0;
    uint32_t version_id = 0;
    uint32_t service_pack = 0;
};

struct RtlVersionRec {
    uint32_t size = 0;
    uint32_t major = 0;
    uint32_t minor = 0;
    uint32_t build = 0;
    std::array<char16_t, 128> csd{};
};

struct HandlerRec {
    Val chars{};
    uint32_t pos = 0;
    bool has_custom = false;
};

struct Run {
    const Graph& graph;
    LinkedRuntimeInfo::State& state;
    StringPool& strings;
    uint64_t& budget;
    const LinkedRuntimeInfo::Trace& trace;
    const LinkedRuntimeInfo::Resource& resource;

    std::vector<Val> slots;
    std::vector<std::vector<uint8_t>> buffers;
    std::vector<ExceptionRec> exceptions;
    std::vector<VersionRec> versions;
    std::vector<OperatingSystemRec> os_objects;
    std::vector<RtlVersionRec> rtl_versions;
    std::vector<HandlerRec> handlers;
    std::vector<uint16_t> sys_info_archs;
    std::vector<std::pair<uint32_t, uint32_t>> tuples;

    uint32_t active_method = 0;
    uint32_t active_il = 0;
    uint32_t last_win32_error = 0;
    uint32_t cached_os_obj = 0;
    bool os_platform_cctor_active = false;
    bool comparer_cctor_active = false;
    bool marvin_cctor_active = false;

#if defined(_WIN32)
    HMODULE kernel32_mod = nullptr;
    FARPROC is_wow64_proc2 = nullptr;
#endif

    Run(const Graph& g, LinkedRuntimeInfo::State& st, StringPool& sp, uint64_t& bud,
        const LinkedRuntimeInfo::Trace& tr, const LinkedRuntimeInfo::Resource& res)
        : graph(g), state(st), strings(sp), budget(bud), trace(tr), resource(res) {
        if (state.has_os_version) {
            versions.push_back({state.os_version_parts[0], state.os_version_parts[1],
                                state.os_version_parts[2], state.os_version_parts[3]});
            os_objects.push_back({state.os_version_platform, 1u, state.os_version_service_pack});
            cached_os_obj = 1u;
        }
    }

    ~Run() {
#if defined(_WIN32)
        if (kernel32_mod) ::FreeLibrary(kernel32_mod);
#endif
    }

    [[noreturn]] void fail(int32_t status, const char* reason) const {
        throw ir::Error{status, active_method, active_il, reason, &graph.core.image};
    }

    void check(bool ok, const char* reason = "invalid runtime info state") const {
        if (!ok) fail(3, reason);
    }

    Val& slot_at(uint32_t idx) {
        check(idx < slots.size(), "runtime info slot out of range");
        return slots[idx];
    }

    static uint32_t elem_width(uint8_t tag) {
        switch (tag) {
        case elem_byte: return 1;
        case elem_char: return 2;
        case elem_i32: case elem_u32: return 4;
        case elem_i64: return 8;
        default: return 0;
        }
    }

    uint32_t resolve_rt_type(TypeKind tk, uint8_t elem) const {
        switch (tk) {
        case TypeKind::Char: return rt_type_char;
        case TypeKind::Byte: return rt_type_byte;
        case TypeKind::Int32: return rt_type_i32;
        case TypeKind::UInt32: return rt_type_u32;
        case TypeKind::Int64: return rt_type_i64;
        case TypeKind::OperatingSystem: return rt_type_os;
        case TypeKind::EnumType: return rt_type_enum;
        case TypeKind::MethodVar0:
        case TypeKind::TypeVar0:
            if (elem == elem_char) return rt_type_char;
            if (elem == elem_byte) return rt_type_byte;
            if (elem == elem_i32) return rt_type_i32;
            if (elem == elem_u32) return rt_type_u32;
            if (elem == elem_i64) return rt_type_i64;
            if (elem == elem_os) return rt_type_os;
            fail(5, "unsupported generic runtime type");
        default:
            fail(5, "unsupported runtime type token");
        }
    }

    uint8_t read_byte(MemKind mem, uint32_t id, uint32_t byte_off) const {
        switch (mem) {
        case MemKind::String: {
            check(id != 0, "null string memory read");
            const auto& text = strings.text(id);
            const auto total = text.size() * 2;
            if (byte_off == total || byte_off == total + 1) return 0; // trailing NUL for GetPinnableReference
            check(byte_off < total, "string byte read out of bounds");
            const uint16_t ch = static_cast<uint16_t>(text[byte_off / 2]);
            return static_cast<uint8_t>((byte_off & 1u) ? (ch >> 8) : (ch & 0xffu));
        }
        case MemKind::Scratch: {
            check(id < buffers.size() && byte_off < buffers[id].size(), "scratch read out of bounds");
            return buffers[id][byte_off];
        }
        case MemKind::RvaDigits:
            check(byte_off < graph.digits_rva.size(), "digits FieldRVA read out of bounds");
            return graph.digits_rva[byte_off];
        case MemKind::RvaDeBruijn:
            check(byte_off < graph.debruijn_rva.size(), "DeBruijn FieldRVA read out of bounds");
            return graph.debruijn_rva[byte_off];
        case MemKind::RtlCsd: {
            check(id > 0 && id <= rtl_versions.size() && byte_off < 256u, "RTL CSD read out of bounds");
            const uint16_t ch = static_cast<uint16_t>(rtl_versions[id - 1].csd[byte_off / 2]);
            return static_cast<uint8_t>((byte_off & 1u) ? (ch >> 8) : (ch & 0xffu));
        }
        default:
            fail(3, "unsupported byte read target");
        }
    }

    uint16_t read_u16(MemKind mem, uint32_t id, uint32_t byte_off) const {
        return static_cast<uint16_t>(read_byte(mem, id, byte_off)) |
               static_cast<uint16_t>(uint16_t{read_byte(mem, id, byte_off + 1)} << 8);
    }

    uint32_t read_u32(MemKind mem, uint32_t id, uint32_t byte_off) const {
        uint32_t v = 0;
        for (uint32_t i = 0; i < 4; ++i) v |= uint32_t{read_byte(mem, id, byte_off + i)} << (i * 8);
        return v;
    }

    uint64_t read_u64(MemKind mem, uint32_t id, uint32_t byte_off) const {
        uint64_t v = 0;
        for (uint32_t i = 0; i < 8; ++i) v |= uint64_t{read_byte(mem, id, byte_off + i)} << (i * 8);
        return v;
    }

    void write_byte(MemKind mem, uint32_t id, uint32_t byte_off, uint8_t value) {
        check(mem == MemKind::Scratch && id < buffers.size() && byte_off < buffers[id].size(),
              "scratch write out of bounds");
        buffers[id][byte_off] = value;
    }

    void write_u16(MemKind mem, uint32_t id, uint32_t byte_off, uint16_t value) {
        write_byte(mem, id, byte_off, static_cast<uint8_t>(value & 0xffu));
        write_byte(mem, id, byte_off + 1, static_cast<uint8_t>(value >> 8));
    }

    std::u16string read_utf16_string(const Val& ref_val) const {
        check(ref_val.tag == Tag::Ref, "expected UTF-16 char pointer");
        if (ref_val.mem == MemKind::String && ref_val.id) {
            check((ref_val.offset & 1u) == 0, "unaligned string char pointer");
            const auto& text = strings.text(ref_val.id);
            const auto start = ref_val.offset / 2;
            check(start <= text.size(), "string pointer out of bounds");
            return text.substr(start);
        }
        if (ref_val.mem == MemKind::RtlCsd && ref_val.id > 0 && ref_val.id <= rtl_versions.size()) {
            const auto& arr = rtl_versions[ref_val.id - 1].csd;
            std::u16string out;
            for (size_t i = ref_val.offset / 2; i < arr.size() && arr[i] != 0; ++i) out.push_back(arr[i]);
            return out;
        }
        fail(3, "unsupported UTF-16 string pointer");
    }

    uint32_t ensure_handler(Val& slot) {
        if (slot.tag != Tag::Handler || !slot.id) {
            handlers.emplace_back();
            slot = {};
            slot.tag = Tag::Handler;
            slot.id = static_cast<uint32_t>(handlers.size());
        }
        return slot.id - 1;
    }

    uint32_t ensure_rtl_version(Val& slot) {
        if (slot.tag != Tag::RtlVersion || !slot.id) {
            rtl_versions.emplace_back();
            slot = {};
            slot.tag = Tag::RtlVersion;
            slot.id = static_cast<uint32_t>(rtl_versions.size());
        }
        return slot.id - 1;
    }

    uint32_t ensure_sys_info(Val& slot) {
        if (slot.tag != Tag::SystemInfo || !slot.id) {
            sys_info_archs.push_back(0);
            slot = {};
            slot.tag = Tag::SystemInfo;
            slot.id = static_cast<uint32_t>(sys_info_archs.size());
        }
        return slot.id - 1;
    }

    void trigger_cctor(const Method& caller, const Instruction& ins, size_t cctor_idx,
                       bool& done, bool& active, uint32_t depth) {
        if (done || active) return;
        check(cctor_idx != SIZE_MAX && cctor_idx < graph.bodies.size(), "missing CoreLib .cctor body");
        if (depth < 2) fail(7, "runtime info .cctor depth limit");
        const auto& cctor_body = graph.bodies[cctor_idx];
        const auto& cctor_method = *cctor_body.function.method;
        active = true;
        if (trace) trace(caller, ins, cctor_method, "enter");
        try {
            (void)run(cctor_body, {}, depth - 1);
        } catch (...) {
            active = false;
            if (trace) trace(caller, ins, cctor_method, "unwind");
            throw;
        }
        active = false;
        done = true;
        if (trace) trace(caller, ins, cctor_method, "return");
    }

    [[noreturn]] void throw_exception(const Method& method, const Instruction& ins, const ExceptionRec& ex) {
        if (trace) trace(method, ins, method, "throw");
        LinkedRuntimeInfo::Failure failure{};
        failure.status = 6;
        failure.token = method.token;
        failure.il_offset = ins.il;
        failure.reason = ex.type_name ? ex.type_name : "System.Exception";
        failure.image = &graph.core.image;
        failure.parameter = ex.param;
        failure.message = ex.message;
        failure.hresult = ex.hresult;
        throw failure;
    }

    Val execute_service(const Body& node, const Instruction& ins, const Edge& edge,
                        std::vector<Val>& stack) {
        const auto& method = *node.function.method;
        const auto& callee = *edge.callee;
        const auto pop = [&]() {
            check(!stack.empty(), "service stack underflow");
            Val v = stack.back();
            stack.pop_back();
            return v;
        };
        const auto record = [&]() {
            if (trace) trace(method, ins, callee, "service");
        };

        switch (edge.kind) {
        case EdgeKind::ResourceLookup: {
            const auto key = pop();
            check(key.tag == Tag::String && key.id != 0 && resource, "invalid SR.GetResourceString call");
            record();
            return Val::str(resource(graph.core, key.id));
        }
        case EdgeKind::BCryptGenRandom: {
            const auto flags = pop();
            const auto cb = pop();
            const auto buf = pop();
            const auto alg = pop();
            check(alg.bits == 0 && flags.bits == 2 && cb.bits == 8 &&
                  buf.tag == Tag::Ref && buf.mem == MemKind::Slot,
                  "invalid BCryptGenRandom call");
            record();
            uint64_t seed = 0;
            uint32_t status = 0xc0000001u;
#if defined(_WIN32)
            using BCryptGenRandomFn = LONG(WINAPI*)(void*, unsigned char*, unsigned long, unsigned long);
            HMODULE hmod = ::LoadLibraryExW(L"bcrypt.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (hmod) {
                auto proc = ::GetProcAddress(hmod, "BCryptGenRandom");
                BCryptGenRandomFn fn = nullptr;
                static_assert(sizeof(fn) == sizeof(proc));
                std::memcpy(&fn, &proc, sizeof(fn));
                if (fn) {
                    status = static_cast<uint32_t>(fn(nullptr, reinterpret_cast<unsigned char*>(&seed),
                                                      static_cast<unsigned long>(sizeof(seed)), 0x00000002ul));
                }
                ::FreeLibrary(hmod);
            }
#endif
            // Preserve the failing OS status for the CoreLib error path.
            if (!status) slot_at(buf.id) = Val::i64(seed);
            return Val::i32(status);
        }
        case EdgeKind::LoadLibraryExPInvoke: {
            const auto flags = pop();
            const auto hfile = pop();
            const auto name_ptr = pop();
            check(hfile.bits == 0 && flags.bits == 0x800u, "unsupported LoadLibraryEx flags");
            const auto lib_name = read_utf16_string(name_ptr);
            check(lib_name == u"kernel32.dll", "unsupported LoadLibraryEx module");
            record();
#if defined(_WIN32)
            if (kernel32_mod) {
                ::FreeLibrary(kernel32_mod);
                kernel32_mod = nullptr;
            }
            kernel32_mod = ::LoadLibraryExW(L"kernel32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            last_win32_error = kernel32_mod ? 0u : static_cast<uint32_t>(::GetLastError());
            return Val::native(kernel32_mod ? opaque_kernel32 : 0u);
#else
            return Val::native(0u);
#endif
        }
        case EdgeKind::GetSymbolPInvoke: {
            const auto throw_on_err = pop();
            const auto name_ptr = pop();
            const auto handle = pop();
            check(handle.bits == opaque_kernel32 && throw_on_err.bits == 0, "unsupported GetSymbol handle");
            const auto sym = read_utf16_string(name_ptr);
            check(sym == u"IsWow64Process2", "unsupported GetSymbol target");
            record();
#if defined(_WIN32)
            check(kernel32_mod != nullptr, "missing kernel32 module handle");
            is_wow64_proc2 = ::GetProcAddress(kernel32_mod, "IsWow64Process2");
            return Val::native(is_wow64_proc2 ? opaque_is_wow64_process2 : 0u);
#else
            return Val::native(0u);
#endif
        }
        case EdgeKind::GetCurrentProcessPInvoke: {
            record();
            return Val::native(opaque_current_process);
        }
        case EdgeKind::GetNativeSystemInfoPInvoke: {
            const auto ptr = pop();
            check(ptr.tag == Tag::Ref && ptr.mem == MemKind::Slot, "invalid GetNativeSystemInfo argument");
            record();
            const auto idx = ensure_sys_info(slot_at(ptr.id));
#if defined(_WIN32)
            SYSTEM_INFO si{};
            ::GetNativeSystemInfo(&si);
            sys_info_archs[idx] = si.wProcessorArchitecture;
#elif defined(_M_X64) || defined(__x86_64__)
            sys_info_archs[idx] = 9;
#elif defined(_M_ARM64) || defined(__aarch64__)
            sys_info_archs[idx] = 12;
#else
            sys_info_archs[idx] = 0;
#endif
            return Val{Tag::Void};
        }
        case EdgeKind::SetLastErrorPInvoke: {
            last_win32_error = static_cast<uint32_t>(pop().bits);
            record();
            return Val{Tag::Void};
        }
        case EdgeKind::GetLastErrorPInvoke: {
            record();
            return Val::i32(last_win32_error);
        }
        case EdgeKind::SetLastPInvokeError: {
            last_win32_error = static_cast<uint32_t>(pop().bits);
            record();
            return Val{Tag::Void};
        }
        case EdgeKind::RtlGetVersionPInvoke: {
            const auto ptr = pop();
            check(ptr.tag == Tag::Ref && ptr.mem == MemKind::Slot, "invalid RtlGetVersion pointer");
            auto& slot = slot_at(ptr.id);
            check(slot.tag == Tag::RtlVersion && slot.id > 0 && slot.id <= rtl_versions.size(),
                  "uninitialized RTL_OSVERSIONINFOEX");
            auto& rec = rtl_versions[slot.id - 1];
            check(rec.size == 284u, "invalid RTL_OSVERSIONINFOEX size");
            record();
#if defined(_WIN32)
            using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
            HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");
            if (ntdll) {
                auto proc = ::GetProcAddress(ntdll, "RtlGetVersion");
                RtlGetVersionFn fn = nullptr;
                static_assert(sizeof(fn) == sizeof(proc));
                std::memcpy(&fn, &proc, sizeof(fn));
                if (fn) {
                    OSVERSIONINFOEXW info{};
                    info.dwOSVersionInfoSize = sizeof(info);
                    const LONG status = fn(reinterpret_cast<OSVERSIONINFOW*>(&info));
                    if (status == 0) {
                        rec.major = info.dwMajorVersion;
                        rec.minor = info.dwMinorVersion;
                        rec.build = info.dwBuildNumber;
                        for (size_t i = 0; i < rec.csd.size(); ++i)
                            rec.csd[i] = static_cast<char16_t>(info.szCSDVersion[i]);
                        return Val::i32(0u);
                    }
                    return Val::i32(static_cast<uint32_t>(status));
                }
            }
            fail(5, "RtlGetVersion unavailable");
#else
            fail(5, "RtlGetVersion unavailable");
#endif
        }
        case EdgeKind::NewStringFromSpan: {
            const auto sp = pop();
            check(sp.tag == Tag::Span, "invalid String(ReadOnlySpan<char>) operand");
            record();
            std::u16string out;
            out.reserve(sp.count);
            for (uint32_t i = 0; i < sp.count; ++i)
                out.push_back(static_cast<char16_t>(read_u16(sp.mem, sp.id, sp.offset + i * 2u)));
            return Val::str(strings.create(out));
        }
        case EdgeKind::NewStringFromCharPtr: {
            const auto ptr = pop();
            record();
            return Val::str(strings.create(read_utf16_string(ptr)));
        }
        case EdgeKind::UnsafeAs: {
            const auto src = pop();
            check(src.tag == Tag::Ref, "Unsafe.As requires ref");
            record();
            return src;
        }
        case EdgeKind::UnsafeAdd: {
            const auto delta = pop();
            auto r = pop();
            check(r.tag == Tag::Ref, "Unsafe.Add requires ref");
            const auto width = elem_width(static_cast<uint8_t>(edge.extra));
            check(width != 0, "unsupported Unsafe.Add element width");
            record();
            const int64_t signed_delta = (delta.tag == Tag::Int)
                ? static_cast<int64_t>(static_cast<int32_t>(delta.bits))
                : static_cast<int64_t>(delta.bits);
            const int64_t next = static_cast<int64_t>(r.offset) + signed_delta * static_cast<int64_t>(width);
            check(next >= 0 && next <= INT32_MAX, "Unsafe.Add offset overflow");
            r.offset = static_cast<uint32_t>(next);
            return r;
        }
        case EdgeKind::UnsafeAddByteOffset: {
            const auto delta = pop();
            auto r = pop();
            check(r.tag == Tag::Ref, "Unsafe.AddByteOffset requires ref");
            record();
            const int64_t next = static_cast<int64_t>(r.offset) + static_cast<int64_t>(delta.bits);
            check(next >= 0 && next <= INT32_MAX, "Unsafe.AddByteOffset overflow");
            r.offset = static_cast<uint32_t>(next);
            return r;
        }
        case EdgeKind::UnsafeReadUnaligned: {
            const auto r = pop();
            check(r.tag == Tag::Ref, "Unsafe.ReadUnaligned requires ref");
            record();
            if (edge.extra == 0x07) return Val::i32(read_u16(r.mem, r.id, r.offset));
            if (edge.extra == 0x09) return Val::i32(read_u32(r.mem, r.id, r.offset));
            if (edge.extra == 0x0b) return Val::i64(read_u64(r.mem, r.id, r.offset));
            fail(5, "unsupported Unsafe.ReadUnaligned type");
        }
        case EdgeKind::UnsafeCopyBlockUnaligned: {
            const auto count = pop();
            const auto src = pop();
            const auto dst = pop();
            check(dst.tag == Tag::Ref && dst.writable && src.tag == Tag::Ref && count.bits <= max_buffer_bytes,
                  "invalid Unsafe.CopyBlockUnaligned");
            record();
            const auto n = static_cast<uint32_t>(count.bits);
            std::vector<uint8_t> tmp(n);
            for (uint32_t i = 0; i < n; ++i) tmp[i] = read_byte(src.mem, src.id, src.offset + i);
            for (uint32_t i = 0; i < n; ++i) write_byte(dst.mem, dst.id, dst.offset + i, tmp[i]);
            return Val{Tag::Void};
        }
        case EdgeKind::UnsafeIsNullRef: {
            const auto r = pop();
            record();
            return Val::i32((r.tag != Tag::Ref || r.mem == MemKind::None) ? 1u : 0u);
        }
        case EdgeKind::IsReferenceOrContainsReferences: {
            record();
            const auto t = static_cast<uint8_t>(edge.extra);
            const bool is_ref = (t != elem_char && t != elem_byte && t != elem_i32 && t != elem_u32 && t != elem_i64);
            return Val::i32(is_ref ? 1u : 0u);
        }
        case EdgeKind::GetSpanDataFrom: {
            const auto out_len = pop();
            const auto type_h = pop();
            const auto field_h = pop();
            check(field_h.tag == Tag::FieldHandle && field_h.id == static_cast<uint32_t>(FieldKind::RvaDigitsTable) &&
                  type_h.tag == Tag::TypeHandle && type_h.id == rt_type_i64 &&
                  out_len.tag == Tag::Ref && out_len.mem == MemKind::Slot && graph.digits_rva.size() == 256,
                  "invalid RuntimeHelpers.GetSpanDataFrom");
            record();
            slot_at(out_len.id) = Val::i32(32u);
            return Val::ref(MemKind::RvaDigits, 0, 0, false);
        }
        case EdgeKind::SpanHelpersMemmove: {
            const auto count = pop();
            const auto src = pop();
            const auto dst = pop();
            check(dst.tag == Tag::Ref && dst.writable && src.tag == Tag::Ref && count.bits <= max_buffer_bytes,
                  "invalid SpanHelpers.Memmove");
            record();
            const auto n = static_cast<uint32_t>(count.bits);
            std::vector<uint8_t> tmp(n);
            for (uint32_t i = 0; i < n; ++i) tmp[i] = read_byte(src.mem, src.id, src.offset + i);
            for (uint32_t i = 0; i < n; ++i) write_byte(dst.mem, dst.id, dst.offset + i, tmp[i]);
            return Val{Tag::Void};
        }
        case EdgeKind::CompareExchangeObject: {
            const auto comparand = pop();
            const auto value = pop();
            const auto location = pop();
            check(location.tag == Tag::Ref && location.mem == MemKind::StaticOSVersion,
                  "unsupported Interlocked.CompareExchange location");
            record();
            const auto prev_id = cached_os_obj;
            const auto cmp_id = comparand.tag == Tag::OperatingSystem ? comparand.id : 0u;
            if (prev_id == cmp_id) {
                check(value.tag == Tag::OperatingSystem && value.id > 0 && value.id <= os_objects.size(),
                      "invalid OperatingSystem for CompareExchange");
                cached_os_obj = value.id;
                const auto& os = os_objects[value.id - 1];
                check(os.version_id > 0 && os.version_id <= versions.size(), "invalid OperatingSystem version");
                const auto& v = versions[os.version_id - 1];
                state.has_os_version = true;
                state.os_version_platform = os.platform;
                state.os_version_parts = {v.major, v.minor, v.build, v.revision};
                state.os_version_service_pack = os.service_pack;
            }
            if (!prev_id) return {};
            Val out{}; out.tag = Tag::OperatingSystem; out.id = prev_id;
            return out;
        }
        case EdgeKind::HardwareFalse: {
            record();
            return Val::i32(0u);
        }
        case EdgeKind::TypeGetTypeHandle: {
            const auto ty = pop();
            check(ty.tag == Tag::TypeObj, "invalid Type.TypeHandle receiver");
            record();
            Val h{}; h.tag = Tag::TypeHandle; h.id = ty.id;
            return h;
        }
        case EdgeKind::TypeIsValueTypeImpl: {
            const auto ty = pop();
            check(ty.tag == Tag::TypeObj, "invalid Type.IsValueTypeImpl receiver");
            record();
            const bool vt = (ty.id == rt_type_char || ty.id == rt_type_byte ||
                             ty.id == rt_type_i32 || ty.id == rt_type_u32 || ty.id == rt_type_i64);
            return Val::i32(vt ? 1u : 0u);
        }
        case EdgeKind::TypeGetBaseType: {
            const auto ty = pop();
            check(ty.tag == Tag::TypeObj, "invalid Type.BaseType receiver");
            record();
            uint32_t base = 0;
            if (ty.id == rt_type_char || ty.id == rt_type_byte ||
                ty.id == rt_type_i32 || ty.id == rt_type_u32 || ty.id == rt_type_i64)
                base = rt_type_value_type;
            else if (ty.id == rt_type_value_type || ty.id == rt_type_os)
                base = rt_type_object;
            if (!base) return {};
            Val b{}; b.tag = Tag::TypeObj; b.id = base;
            return b;
        }
        case EdgeKind::OrdinalCompareNonAscii: {
            const auto len_b = static_cast<uint32_t>(pop().bits);
            const auto ref_b = pop();
            const auto len_a = static_cast<uint32_t>(pop().bits);
            const auto ref_a = pop();
            check(ref_a.tag == Tag::Ref && ref_b.tag == Tag::Ref && len_a <= 65536 && len_b <= 65536,
                  "invalid Ordinal.CompareStringIgnoreCaseNonAscii");
            record();
            std::u16string a(len_a, u'\0'), b(len_b, u'\0');
            for (uint32_t i = 0; i < len_a; ++i) a[i] = static_cast<char16_t>(read_u16(ref_a.mem, ref_a.id, ref_a.offset + i * 2u));
            for (uint32_t i = 0; i < len_b; ++i) b[i] = static_cast<char16_t>(read_u16(ref_b.mem, ref_b.id, ref_b.offset + i * 2u));
#if defined(_WIN32)
            const int cmp = ::CompareStringOrdinal(reinterpret_cast<const wchar_t*>(a.data()), static_cast<int>(a.size()),
                                                   reinterpret_cast<const wchar_t*>(b.data()), static_cast<int>(b.size()), TRUE);
            check(cmp != 0, "CompareStringOrdinal failed");
            return Val::i32(static_cast<uint32_t>(cmp - 2));
#else
            return Val::i32(static_cast<uint32_t>(compare_char_text(a, b, true)));
#endif
        }
        case EdgeKind::OrdinalToUpper: {
            const auto dst = pop();
            const auto src = pop();
            check(src.tag == Tag::Span && dst.tag == Tag::Span && dst.writable && dst.count >= src.count,
                  "invalid Ordinal.ToUpperOrdinal");
            record();
            std::u16string in(src.count, u'\0');
            for (uint32_t i = 0; i < src.count; ++i)
                in[i] = static_cast<char16_t>(read_u16(src.mem, src.id, src.offset + i * 2u));
            std::u16string out = in;
#if defined(_WIN32)
            if (!in.empty()) {
                const int written = ::LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE,
                    reinterpret_cast<const wchar_t*>(in.data()), static_cast<int>(in.size()),
                    reinterpret_cast<wchar_t*>(out.data()), static_cast<int>(out.size()),
                    nullptr, nullptr, 0);
                if (written != static_cast<int>(in.size())) {
                    for (auto& ch : out) {
                        if (ch >= u'a' && ch <= u'z') ch = static_cast<char16_t>(ch - 32);
                    }
                }
            }
#else
            for (auto& ch : out) {
                if (ch >= u'a' && ch <= u'z') ch = static_cast<char16_t>(ch - 32);
            }
#endif
            for (uint32_t i = 0; i < out.size(); ++i)
                write_u16(dst.mem, dst.id, dst.offset + i * 2u, static_cast<uint16_t>(out[i]));
            return Val::i32(src.count);
        }
        case EdgeKind::MemoryOverlaps: {
            const auto b = pop();
            const auto a = pop();
            check(a.tag == Tag::Span && b.tag == Tag::Span, "invalid MemoryExtensions.Overlaps");
            record();
            const bool overlap = (a.mem == b.mem && a.id == b.id && a.count && b.count &&
                                  a.offset < b.offset + b.count * 2u && b.offset < a.offset + a.count * 2u);
            return Val::i32(overlap ? 1u : 0u);
        }
        case EdgeKind::ArrayPoolShared: {
            record();
            Val p{}; p.tag = Tag::ArrayPoolObj; p.id = 1u;
            return p;
        }
        case EdgeKind::ArrayPoolRent: {
            const auto min_len = static_cast<uint32_t>(pop().bits);
            const auto pool = pop();
            check(pool.tag == Tag::ArrayPoolObj && min_len <= max_buffer_bytes / 2 && buffers.size() < max_buffers,
                  "invalid ArrayPool.Rent");
            record();
            const auto bid = static_cast<uint32_t>(buffers.size());
            buffers.emplace_back(static_cast<size_t>(min_len) * 2u, uint8_t{0});
            Val arr{}; arr.tag = Tag::CharArray; arr.mem = MemKind::Scratch; arr.writable = true;
            arr.id = bid; arr.count = min_len;
            return arr;
        }
        case EdgeKind::ArrayPoolReturn: {
            (void)pop(); // clearArray
            (void)pop(); // array
            const auto pool = pop();
            check(pool.tag == Tag::ArrayPoolObj, "invalid ArrayPool.Return");
            record();
            return Val{Tag::Void};
        }
        default:
            fail(5, "unsupported runtime info service");
        }
    }

    Val run(const Body& node, const std::vector<Val>& args, uint32_t depth) {
        const auto& fn = node.function;
        const auto& method = *fn.method;
        if (!depth) throw ir::Error{7, method.token, 0, "runtime info call depth", &graph.core.image};
        const auto prev_method = active_method;
        const auto prev_il = active_il;
        active_method = method.token;

        const size_t base_slot = slots.size();
        const size_t arg_count = args.size();
        const size_t local_count = method.local_count;
        slots.resize(base_slot + arg_count + local_count);
        for (size_t i = 0; i < arg_count; ++i) slots[base_slot + i] = args[i];

        struct FrameGuard {
            Run& self;
            size_t base;
            uint32_t pm, pil;
            ~FrameGuard() {
                self.slots.resize(base);
                self.active_method = pm;
                self.active_il = pil;
            }
        } guard{*this, base_slot, prev_method, prev_il};

        std::vector<Val> stack;
        stack.reserve(method.max_stack);
        const auto push = [&](Val v) {
            check(stack.size() < method.max_stack, "runtime info stack overflow");
            stack.push_back(v);
        };
        const auto pop = [&]() {
            check(!stack.empty(), "runtime info stack underflow");
            Val v = stack.back();
            stack.pop_back();
            return v;
        };

        const auto& code = fn.code;
        for (size_t pc = 0; pc < code.size();) {
            const auto& ins = code[pc];
            const auto& edge = node.edges[pc];
            active_il = ins.il;
            if (!budget) throw ir::Error{7, method.token, ins.il, "runtime info instruction limit", &graph.core.image};
            --budget;
            size_t next_pc = pc + 1;

            switch (ins.op) {
            case 0x00: break; // nop
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0xfe09: // ldarg
                push(slots[base_slot + ins.operand]);
                break;
            case 0x0f: case 0xfe0a: // ldarga
                push(Val::ref(MemKind::Slot, static_cast<uint32_t>(base_slot + ins.operand), 0, true));
                break;
            case 0x10: case 0xfe0b: // starg
                slots[base_slot + ins.operand] = pop();
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0xfe0c: // ldloc
                push(slots[base_slot + arg_count + ins.operand]);
                break;
            case 0x12: case 0xfe0d: // ldloca
                push(Val::ref(MemKind::Slot, static_cast<uint32_t>(base_slot + arg_count + ins.operand), 0, true));
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0xfe0e: // stloc
                slots[base_slot + arg_count + ins.operand] = pop();
                break;
            case 0x14: // ldnull
                push({});
                break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
            case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                push(Val::i32(ins.operand));
                break;
            case 0x21: // ldc.i8
                push(Val::i64(ins.wide));
                break;
            case 0x25: { // dup
                check(!stack.empty(), "dup on empty stack");
                push(stack.back());
                break;
            }
            case 0x26: // pop
                (void)pop();
                break;
            case 0x2a: // ret
                return stack.empty() ? Val{Tag::Void} : pop();
            case 0x2b: case 0x38: case 0xdd: case 0xde: // br / leave
                next_pc = ins.target;
                break;
            case 0x2c: case 0x39: case 0x2d: case 0x3a: { // brfalse / brtrue
                const auto v = pop();
                bool truthy = false;
                if (v.tag == Tag::Empty) truthy = false;
                else if (v.tag == Tag::Int || v.tag == Tag::Int64 || v.tag == Tag::Native) truthy = v.bits != 0;
                else if (v.tag == Tag::String || v.tag == Tag::OSPlatform || v.tag == Tag::OperatingSystem ||
                         v.tag == Tag::VersionObj || v.tag == Tag::TypeObj || v.tag == Tag::CharArray)
                    truthy = v.id != 0;
                else if (v.tag == Tag::BoxedOSPlatform || v.tag == Tag::BoxedU32 ||
                         v.tag == Tag::OtherObject || v.tag == Tag::Comparer || v.tag == Tag::ExceptionObj)
                    truthy = true;
                else if (v.tag == Tag::Ref) truthy = v.mem != MemKind::None;
                else truthy = true;
                const bool want = (ins.op == 0x2d || ins.op == 0x3a);
                if (truthy == want) next_pc = ins.target;
                break;
            }
            case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32:
            case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
            case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f:
            case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: {
                const auto rhs = pop();
                const auto lhs = pop();
                const uint32_t norm = ins.op >= 0x3b ? (ins.op - 0x3b + 0x2e) : ins.op;
                bool taken = false;
                const bool is_ref_eq = (lhs.tag == Tag::String || rhs.tag == Tag::String ||
                                        lhs.tag == Tag::TypeObj || rhs.tag == Tag::TypeObj ||
                                        lhs.tag == Tag::Empty || rhs.tag == Tag::Empty);
                if (is_ref_eq && (norm == 0x2e || norm == 0x33)) {
                    const auto lid = (lhs.tag == Tag::Empty) ? 0u : lhs.id;
                    const auto rid = (rhs.tag == Tag::Empty) ? 0u : rhs.id;
                    const bool same = (lid == rid) && (lid == 0 || lhs.tag == rhs.tag);
                    taken = norm == 0x2e ? same : !same;
                } else {
                    const bool wide = lhs.tag == Tag::Int64 || rhs.tag == Tag::Int64 ||
                                      lhs.tag == Tag::Native || rhs.tag == Tag::Native;
                    const uint64_t lu = wide ? lhs.bits : static_cast<uint32_t>(lhs.bits);
                    const uint64_t ru = wide ? rhs.bits : static_cast<uint32_t>(rhs.bits);
                    const int64_t ls = wide ? static_cast<int64_t>(lhs.bits) : static_cast<int32_t>(lhs.bits);
                    const int64_t rs = wide ? static_cast<int64_t>(rhs.bits) : static_cast<int32_t>(rhs.bits);
                    switch (norm) {
                    case 0x2e: taken = lu == ru; break;
                    case 0x2f: taken = ls >= rs; break;
                    case 0x30: taken = ls > rs; break;
                    case 0x31: taken = ls <= rs; break;
                    case 0x32: taken = ls < rs; break;
                    case 0x33: taken = lu != ru; break;
                    case 0x34: taken = lu >= ru; break;
                    case 0x35: taken = lu > ru; break;
                    case 0x36: taken = lu <= ru; break;
                    case 0x37: taken = lu < ru; break;
                    default: fail(5, "unsupported branch");
                    }
                }
                if (taken) next_pc = ins.target;
                break;
            }
            case 0x45: { // switch
                const auto v = static_cast<uint32_t>(pop().bits);
                if (v < ins.targets.size()) next_pc = ins.targets[v];
                break;
            }
            case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: {
                const auto rhs = pop();
                const auto lhs = pop();
                const bool wide = lhs.tag == Tag::Int64 || rhs.tag == Tag::Int64 ||
                                  lhs.tag == Tag::Native || rhs.tag == Tag::Native;
                const uint64_t lu = wide ? lhs.bits : static_cast<uint32_t>(lhs.bits);
                const uint64_t ru = wide ? rhs.bits : static_cast<uint32_t>(rhs.bits);
                const int64_t ls = wide ? static_cast<int64_t>(lhs.bits) : static_cast<int32_t>(lhs.bits);
                const int64_t rs = wide ? static_cast<int64_t>(rhs.bits) : static_cast<int32_t>(rhs.bits);
                bool res = false;
                if (ins.op == 0xfe01) res = lu == ru;
                else if (ins.op == 0xfe02) res = ls > rs;
                else if (ins.op == 0xfe03) res = lu > ru;
                else if (ins.op == 0xfe04) res = ls < rs;
                else res = lu < ru;
                push(Val::i32(res ? 1u : 0u));
                break;
            }
            case 0x58: case 0x59: case 0x5a: case 0x5c: case 0x5f: case 0x60: case 0x61:
            case 0x62: case 0x63: case 0x64: case 0xd8: {
                const auto rhs = pop();
                const auto lhs = pop();
                // Pointer +/- integer offset (e.g. TryUInt32ToDecStr / UInt32ToDecChars)
                if ((ins.op == 0x58 || ins.op == 0x59) && lhs.tag == Tag::Ref) {
                    Val r = lhs;
                    const int64_t d = (rhs.tag == Tag::Int)
                        ? static_cast<int64_t>(static_cast<int32_t>(rhs.bits))
                        : static_cast<int64_t>(rhs.bits);
                    const int64_t next = ins.op == 0x58 ? (int64_t{r.offset} + d) : (int64_t{r.offset} - d);
                    check(next >= 0 && next <= INT32_MAX, "pointer arithmetic out of range");
                    r.offset = static_cast<uint32_t>(next);
                    push(r);
                    break;
                }
                const bool is64 = lhs.tag == Tag::Int64 || rhs.tag == Tag::Int64;
                const bool is_nat = !is64 && (lhs.tag == Tag::Native || rhs.tag == Tag::Native);
                if (is64 || is_nat) {
                    const uint64_t a = lhs.bits;
                    const uint64_t b = (ins.op == 0x62 || ins.op == 0x63 || ins.op == 0x64)
                        ? (rhs.bits & 63u) : rhs.bits;
                    uint64_t out = 0;
                    switch (ins.op) {
                    case 0x58: out = a + b; break;
                    case 0x59: out = a - b; break;
                    case 0x5a: out = a * b; break;
                    case 0xd8:
                        if (b && a > UINT64_MAX / b) fail(6, "System.OverflowException");
                        out = a * b;
                        break;
                    case 0x5c: check(b != 0, "divide by zero"); out = a / b; break;
                    case 0x5f: out = a & b; break;
                    case 0x60: out = a | b; break;
                    case 0x61: out = a ^ b; break;
                    case 0x62: out = a << b; break;
                    case 0x63: out = static_cast<uint64_t>(static_cast<int64_t>(a) >> b); break;
                    case 0x64: out = a >> b; break;
                    default: fail(5, "unsupported wide op");
                    }
                    push(is64 ? Val::i64(out) : Val::native(out));
                } else {
                    const uint32_t a = static_cast<uint32_t>(lhs.bits);
                    const uint32_t b = static_cast<uint32_t>(rhs.bits);
                    uint32_t out = 0;
                    switch (ins.op) {
                    case 0x58: out = a + b; break;
                    case 0x59: out = a - b; break;
                    case 0x5a: out = a * b; break;
                    case 0xd8: {
                        const uint64_t prod = uint64_t{a} * uint64_t{b};
                        if (prod > UINT32_MAX) fail(6, "System.OverflowException");
                        out = static_cast<uint32_t>(prod);
                        break;
                    }
                    case 0x5c: check(b != 0, "divide by zero"); out = a / b; break;
                    case 0x5f: out = a & b; break;
                    case 0x60: out = a | b; break;
                    case 0x61: out = a ^ b; break;
                    case 0x62: out = a << (b & 31u); break;
                    case 0x63: out = static_cast<uint32_t>(static_cast<int32_t>(a) >> (b & 31u)); break;
                    case 0x64: out = a >> (b & 31u); break;
                    default: fail(5, "unsupported int32 op");
                    }
                    push(Val::i32(out));
                }
                break;
            }
            case 0x66: { // not
                const auto v = pop();
                if (v.tag == Tag::Int64) push(Val::i64(~v.bits));
                else if (v.tag == Tag::Native) push(Val::native(~v.bits));
                else push(Val::i32(~static_cast<uint32_t>(v.bits)));
                break;
            }
            case 0x69: { // conv.i4
                const auto v = pop();
                push(Val::i32(static_cast<uint32_t>(v.bits)));
                break;
            }
            case 0x6a: { // conv.i8
                const auto v = pop();
                const uint64_t ext = (v.tag == Tag::Int)
                    ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits)))
                    : v.bits;
                push(Val::i64(ext));
                break;
            }
            case 0x6d: { // conv.u4
                const auto v = pop();
                push(Val::i32(static_cast<uint32_t>(v.bits)));
                break;
            }
            case 0x6e: { // conv.u8
                const auto v = pop();
                const uint64_t ext = (v.tag == Tag::Int)
                    ? static_cast<uint64_t>(static_cast<uint32_t>(v.bits))
                    : v.bits;
                push(Val::i64(ext));
                break;
            }
            case 0xd1: { // conv.u2
                const auto v = pop();
                push(Val::i32(static_cast<uint32_t>(v.bits & 0xffffu)));
                break;
            }
            case 0xd3: case 0xe0: { // conv.i / conv.u
                const auto v = pop();
                if (v.tag == Tag::Ref) {
                    push(v); // keep managed ref tagged through pinning / pointer conversion
                } else {
                    const uint64_t ext = (v.tag == Tag::Int)
                        ? (ins.op == 0xd3
                            ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits)))
                            : static_cast<uint64_t>(static_cast<uint32_t>(v.bits)))
                        : v.bits;
                    push(Val::native(ext));
                }
                break;
            }
            case 0x47: case 0x49: case 0x4b: case 0x4c: case 0x4d: { // ldind.u1/u2/u4/i8/i
                const auto r = pop();
                check(r.tag == Tag::Ref, "ldind requires ref");
                if (r.mem == MemKind::Slot) {
                    const auto& target = slot_at(r.id);
                    if (ins.op == 0x4d) push(Val::native(target.bits));
                    else if (ins.op == 0x4c) push(Val::i64(target.bits));
                    else push(Val::i32(static_cast<uint32_t>(target.bits)));
                } else {
                    if (ins.op == 0x47) push(Val::i32(read_byte(r.mem, r.id, r.offset)));
                    else if (ins.op == 0x49) push(Val::i32(read_u16(r.mem, r.id, r.offset)));
                    else if (ins.op == 0x4b) push(Val::i32(read_u32(r.mem, r.id, r.offset)));
                    else if (ins.op == 0x4c) push(Val::i64(read_u64(r.mem, r.id, r.offset)));
                    else fail(3, "unsupported ldind.i target");
                }
                break;
            }
            case 0x54: case 0xdf: { // stind.i4 / stind.i
                const auto val = pop();
                const auto r = pop();
                check(r.tag == Tag::Ref && r.mem == MemKind::Slot && r.writable, "stind requires writable slot ref");
                slot_at(r.id) = (ins.op == 0xdf) ? Val::native(val.bits) : Val::i32(static_cast<uint32_t>(val.bits));
                break;
            }
            case 0x71: { // ldobj
                const auto r = pop();
                check(r.tag == Tag::Ref && r.mem == MemKind::Slot, "ldobj requires slot ref");
                push(slot_at(r.id));
                break;
            }
            case 0x81: { // stobj
                const auto val = pop();
                const auto r = pop();
                check(r.tag == Tag::Ref && r.writable, "stobj requires writable ref");
                if (edge.type == TypeKind::MethodVar0 && node.elem_tag == elem_char) {
                    write_u16(r.mem, r.id, r.offset, static_cast<uint16_t>(val.bits & 0xffffu));
                } else if (r.mem == MemKind::Slot) {
                    slot_at(r.id) = val;
                } else {
                    fail(5, "unsupported stobj target");
                }
                break;
            }
            case 0x72: // ldstr
                check(edge.literal_index > 0 && edge.literal_index <= graph.literals.size(), "missing literal");
                push(Val::str(strings.create(graph.literals[edge.literal_index - 1])));
                break;
            case 0x75: { // isinst
                const auto obj = pop();
                if (edge.type == TypeKind::OSPlatform) {
                    push(obj.tag == Tag::BoxedOSPlatform ? obj : Val{});
                } else if (edge.type == TypeKind::IFormattable || edge.type == TypeKind::ISpanFormattable) {
                    push(obj.tag == Tag::BoxedU32 ? obj : Val{});
                } else if (edge.type == TypeKind::RuntimeType) {
                    push(obj.tag == Tag::TypeObj ? obj : Val{});
                } else {
                    fail(5, "unsupported isinst target");
                }
                break;
            }
            case 0x74: { // castclass
                const auto obj = pop();
                if ((edge.type == TypeKind::IFormattable || edge.type == TypeKind::ISpanFormattable) &&
                    obj.tag == Tag::BoxedU32) {
                    push(obj);
                } else {
                    fail(6, "System.InvalidCastException");
                }
                break;
            }
            case 0x8c: { // box
                const auto v = pop();
                if (edge.type == TypeKind::MethodVar0 && node.elem_tag == elem_u32) {
                    Val b{}; b.tag = Tag::BoxedU32; b.bits = static_cast<uint32_t>(v.bits);
                    push(b);
                } else if (edge.type == TypeKind::MethodVar0 && node.elem_tag == elem_os) {
                    push(v); // reference type box is identity
                } else {
                    fail(5, "unsupported box operand");
                }
                break;
            }
            case 0xa5: { // unbox.any
                const auto obj = pop();
                if (edge.type == TypeKind::OSPlatform) {
                    check(obj.tag == Tag::BoxedOSPlatform, "unbox.any OSPlatform failed");
                    push(Val::os_platform(obj.id));
                } else {
                    fail(5, "unsupported unbox.any target");
                }
                break;
            }
            case 0xd0: { // ldtoken
                if (edge.field != FieldKind::None) {
                    Val h{}; h.tag = Tag::FieldHandle; h.id = static_cast<uint32_t>(edge.field);
                    push(h);
                } else {
                    Val h{}; h.tag = Tag::TypeHandle; h.id = resolve_rt_type(edge.type, node.elem_tag);
                    push(h);
                }
                break;
            }
            case 0xfe0f: { // localloc
                const auto size = pop().bits;
                check(size <= max_buffer_bytes && buffers.size() < max_buffers, "localloc limit exceeded");
                const auto bid = static_cast<uint32_t>(buffers.size());
                buffers.emplace_back(static_cast<size_t>(size), uint8_t{0});
                push(Val::ref(MemKind::Scratch, bid, 0, true));
                break;
            }
            case 0xfe15: { // initobj
                const auto r = pop();
                check(r.tag == Tag::Ref && r.mem == MemKind::Slot && r.writable, "initobj requires writable slot");
                if (edge.type == TypeKind::RtlOsVersionInfoEx) {
                    const auto idx = ensure_rtl_version(slot_at(r.id));
                    rtl_versions[idx] = {};
                } else if (edge.type == TypeKind::SpanChar || edge.type == TypeKind::RosChar) {
                    Val sp{}; sp.tag = Tag::Span; sp.mem = MemKind::None; sp.writable = (edge.type == TypeKind::SpanChar);
                    slot_at(r.id) = sp;
                } else {
                    slot_at(r.id) = {};
                }
                break;
            }
            case 0xfe1c: { // sizeof
                if (edge.type == TypeKind::RtlOsVersionInfoEx) {
                    push(Val::i32(284u));
                } else if (edge.type == TypeKind::MethodVar0 || edge.type == TypeKind::TypeVar0) {
                    const auto w = elem_width(node.elem_tag);
                    check(w != 0, "unsupported generic sizeof");
                    push(Val::i32(w));
                } else {
                    fail(5, "unsupported sizeof operand");
                }
                break;
            }
            case 0x7a: { // throw
                const auto ex = pop();
                check(ex.tag == Tag::ExceptionObj && ex.id > 0 && ex.id <= exceptions.size(),
                      "invalid throw operand");
                throw_exception(method, ins, exceptions[ex.id - 1]);
            }
            case 0x7e: { // ldsfld
                if (edge.kind == EdgeKind::Dead) fail(5, "dead static field load");
                switch (edge.field) {
                case FieldKind::OSPlatformFreeBSD:
                case FieldKind::OSPlatformLinux:
                case FieldKind::OSPlatformOSX:
                case FieldKind::OSPlatformWindows: {
                    trigger_cctor(method, ins, graph.os_platform_cctor,
                                  state.os_platform_cctor_done, os_platform_cctor_active, depth);
                    const auto idx = static_cast<size_t>(edge.field) - static_cast<size_t>(FieldKind::OSPlatformFreeBSD);
                    push(Val::os_platform(state.os_platforms[idx]));
                    break;
                }
                case FieldKind::OSDescriptionStatic:
                    push(Val::str(state.os_description));
                    break;
                case FieldKind::OSArchPlusOneStatic:
                    push(Val::i32(static_cast<uint32_t>(state.os_arch_plus_one)));
                    break;
                case FieldKind::EnvOSVersionStatic: {
                    if (!cached_os_obj) { push({}); break; }
                    Val o{}; o.tag = Tag::OperatingSystem; o.id = cached_os_obj;
                    push(o);
                    break;
                }
                case FieldKind::StringEmpty:
                    push(Val::str(strings.create(u"")));
                    break;
                case FieldKind::BitConverterIsLittleEndian:
                    push(Val::i32(1u));
                    break;
                case FieldKind::IntPtrZero:
                    push(Val::native(0u));
                    break;
                case FieldKind::MarvinDefaultSeed:
                    trigger_cctor(method, ins, graph.marvin_cctor,
                                  state.marvin_cctor_done, marvin_cctor_active, depth);
                    push(Val::i64(state.marvin_seed));
                    break;
                case FieldKind::OrdinalIgnoreCaseInstance: {
                    trigger_cctor(method, ins, graph.comparer_cctor,
                                  state.comparer_cctor_done, comparer_cctor_active, depth);
                    Val c{}; c.tag = Tag::Comparer; c.id = 1u;
                    push(c);
                    break;
                }
                default:
                    fail(5, "unsupported static field load");
                }
                break;
            }
            case 0x7f: { // ldsflda
                if (edge.field == FieldKind::EnvOSVersionStatic) {
                    push(Val::ref(MemKind::StaticOSVersion, 0, 0, true));
                } else if (edge.field == FieldKind::RvaDeBruijnTable) {
                    check(graph.debruijn_rva.size() == 32, "missing Log2DeBruijn FieldRVA");
                    push(Val::ref(MemKind::RvaDeBruijn, 0, 0, false));
                } else {
                    fail(5, "unsupported ldsflda");
                }
                break;
            }
            case 0x80: { // stsfld
                const auto val = pop();
                switch (edge.field) {
                case FieldKind::OSPlatformFreeBSD:
                case FieldKind::OSPlatformLinux:
                case FieldKind::OSPlatformOSX:
                case FieldKind::OSPlatformWindows: {
                    check(val.tag == Tag::OSPlatform, "invalid OSPlatform static store");
                    const auto idx = static_cast<size_t>(edge.field) - static_cast<size_t>(FieldKind::OSPlatformFreeBSD);
                    state.os_platforms[idx] = val.id;
                    break;
                }
                case FieldKind::OSDescriptionStatic:
                    check(val.tag == Tag::String, "invalid OSDescription store");
                    state.os_description = val.id;
                    break;
                case FieldKind::OSArchPlusOneStatic:
                    state.os_arch_plus_one = static_cast<int32_t>(val.bits);
                    break;
                case FieldKind::MarvinDefaultSeed:
                    state.marvin_seed = val.bits;
                    break;
                case FieldKind::OrdinalIgnoreCaseInstance:
                    check(val.tag == Tag::Comparer, "invalid OrdinalIgnoreCaseComparer store");
                    break;
                default:
                    fail(5, "unsupported stsfld");
                }
                break;
            }
            case 0x7b: case 0x7c: { // ldfld / ldflda
                const bool addr = ins.op == 0x7c;
                const auto obj = pop();
                if (edge.kind == EdgeKind::Dead) fail(5, "dead field load");
                switch (edge.field) {
                case FieldKind::OSPlatformName: {
                    check(!addr, "unexpected ldflda OSPlatform.Name");
                    const auto& target = (obj.tag == Tag::Ref && obj.mem == MemKind::Slot) ? slot_at(obj.id) : obj;
                    check(target.tag == Tag::OSPlatform, "invalid OSPlatform receiver");
                    push(Val::str(target.id));
                    break;
                }
                case FieldKind::StringLength:
                    check(!addr && obj.tag == Tag::String && obj.id != 0, "null String._stringLength");
                    push(Val::i32(static_cast<uint32_t>(strings.text(obj.id).size())));
                    break;
                case FieldKind::StringFirstChar:
                    check(addr && obj.tag == Tag::String && obj.id != 0, "null String._firstChar");
                    push(Val::ref(MemKind::String, obj.id, 0, false));
                    break;
                case FieldKind::RuntimeTypeHandleType: {
                    check(!addr, "unexpected ldflda RuntimeTypeHandle.m_type");
                    const auto& th = (obj.tag == Tag::Ref && obj.mem == MemKind::Slot) ? slot_at(obj.id) : obj;
                    check(th.tag == Tag::TypeHandle, "invalid RuntimeTypeHandle");
                    Val ty{}; ty.tag = Tag::TypeObj; ty.id = th.id;
                    push(ty);
                    break;
                }
                case FieldKind::OperatingSystemVersion: {
                    check(!addr && obj.tag == Tag::OperatingSystem && obj.id > 0 && obj.id <= os_objects.size(),
                          "invalid OperatingSystem._version");
                    Val v{}; v.tag = Tag::VersionObj; v.id = os_objects[obj.id - 1].version_id;
                    push(v);
                    break;
                }
                case FieldKind::OperatingSystemServicePack:
                    check(!addr && obj.tag == Tag::OperatingSystem && obj.id > 0 && obj.id <= os_objects.size(),
                          "invalid OperatingSystem._servicePack");
                    push(Val::str(os_objects[obj.id - 1].service_pack));
                    break;
                case FieldKind::VersionMajor: case FieldKind::VersionMinor:
                case FieldKind::VersionBuild: case FieldKind::VersionRevision: {
                    check(!addr && obj.tag == Tag::VersionObj && obj.id > 0 && obj.id <= versions.size(),
                          "invalid Version field load");
                    const auto& v = versions[obj.id - 1];
                    const int32_t part = edge.field == FieldKind::VersionMajor ? v.major
                                       : edge.field == FieldKind::VersionMinor ? v.minor
                                       : edge.field == FieldKind::VersionBuild ? v.build : v.revision;
                    push(Val::i32(static_cast<uint32_t>(part)));
                    break;
                }
                case FieldKind::RtlVersionMajor: case FieldKind::RtlVersionMinor: case FieldKind::RtlVersionBuild: {
                    check(!addr, "unexpected ldflda on RTL_OSVERSIONINFOEX numeric field");
                    const auto& target = (obj.tag == Tag::Ref && obj.mem == MemKind::Slot) ? slot_at(obj.id) : obj;
                    check(target.tag == Tag::RtlVersion && target.id > 0 && target.id <= rtl_versions.size(),
                          "invalid RTL_OSVERSIONINFOEX");
                    const auto& r = rtl_versions[target.id - 1];
                    const uint32_t val = edge.field == FieldKind::RtlVersionMajor ? r.major
                                       : edge.field == FieldKind::RtlVersionMinor ? r.minor : r.build;
                    push(Val::i32(val));
                    break;
                }
                case FieldKind::RtlVersionCsd: {
                    check(addr && obj.tag == Tag::Ref && obj.mem == MemKind::Slot, "invalid ldflda szCSDVersion");
                    const auto& target = slot_at(obj.id);
                    check(target.tag == Tag::RtlVersion && target.id > 0 && target.id <= rtl_versions.size(),
                          "invalid RTL_OSVERSIONINFOEX CSD");
                    push(Val::ref(MemKind::RtlCsd, target.id, 0, false));
                    break;
                }
                case FieldKind::RtlVersionCsdFirstChar:
                    check(addr && obj.tag == Tag::Ref && obj.mem == MemKind::RtlCsd, "invalid FixedElementField");
                    push(obj);
                    break;
                case FieldKind::SystemInfoArch: {
                    check(!addr, "unexpected ldflda SYSTEM_INFO");
                    const auto& target = (obj.tag == Tag::Ref && obj.mem == MemKind::Slot) ? slot_at(obj.id) : obj;
                    check(target.tag == Tag::SystemInfo && target.id > 0 && target.id <= sys_info_archs.size(),
                          "invalid SYSTEM_INFO");
                    push(Val::i32(sys_info_archs[target.id - 1]));
                    break;
                }
                case FieldKind::HandlerProvider:
                    check(!addr && obj.tag == Tag::Ref && obj.mem == MemKind::Slot, "invalid handler _provider");
                    (void)ensure_handler(slot_at(obj.id));
                    push({}); // provider is always null in OSDescription
                    break;
                case FieldKind::HandlerArray:
                    check(!addr && obj.tag == Tag::Ref && obj.mem == MemKind::Slot, "invalid handler _array");
                    (void)ensure_handler(slot_at(obj.id));
                    push({}); // initial 256-char stackalloc buffer never overflows
                    break;
                case FieldKind::HandlerChars: {
                    check(obj.tag == Tag::Ref && obj.mem == MemKind::Slot, "invalid handler _chars");
                    const auto hidx = ensure_handler(slot_at(obj.id));
                    if (addr) {
                        const auto tmp_slot = static_cast<uint32_t>(slots.size());
                        slots.push_back(handlers[hidx].chars);
                        push(Val::ref(MemKind::Slot, tmp_slot, 0, true));
                    } else {
                        push(handlers[hidx].chars);
                    }
                    break;
                }
                case FieldKind::HandlerPos: {
                    check(!addr && obj.tag == Tag::Ref && obj.mem == MemKind::Slot, "invalid handler _pos");
                    const auto hidx = ensure_handler(slot_at(obj.id));
                    push(Val::i32(handlers[hidx].pos));
                    break;
                }
                case FieldKind::HandlerHasCustom: {
                    check(!addr && obj.tag == Tag::Ref && obj.mem == MemKind::Slot, "invalid handler _hasCustom");
                    const auto hidx = ensure_handler(slot_at(obj.id));
                    push(Val::i32(handlers[hidx].has_custom ? 1u : 0u));
                    break;
                }
                case FieldKind::SpanRef: case FieldKind::RosRef: {
                    check(!addr, "unexpected ldflda Span._reference");
                    const auto& sp = (obj.tag == Tag::Ref && obj.mem == MemKind::Slot) ? slot_at(obj.id) : obj;
                    check(sp.tag == Tag::Span, "invalid Span._reference load");
                    push(Val::ref(sp.mem, sp.id, sp.offset, sp.writable));
                    break;
                }
                case FieldKind::SpanLen: case FieldKind::RosLen: {
                    check(!addr, "unexpected ldflda Span._length");
                    const auto& sp = (obj.tag == Tag::Ref && obj.mem == MemKind::Slot) ? slot_at(obj.id) : obj;
                    check(sp.tag == Tag::Span, "invalid Span._length load");
                    push(Val::i32(sp.count));
                    break;
                }
                case FieldKind::TupleItem1: case FieldKind::TupleItem2: {
                    check(!addr && obj.tag == Tag::TupleU32 && obj.id > 0 && obj.id <= tuples.size(),
                          "invalid ValueTuple field load");
                    const auto& pair = tuples[obj.id - 1];
                    push(Val::i32(edge.field == FieldKind::TupleItem1 ? pair.first : pair.second));
                    break;
                }
                default:
                    fail(5, "unsupported field load");
                }
                break;
            }
            case 0x7d: { // stfld
                const auto val = pop();
                const auto obj = pop();
                if (edge.kind == EdgeKind::Dead) fail(5, "dead field store");
                switch (edge.field) {
                case FieldKind::OSPlatformName: {
                    check(obj.tag == Tag::Ref && obj.mem == MemKind::Slot && val.tag == Tag::String,
                          "invalid OSPlatform.<Name> store");
                    slot_at(obj.id) = Val::os_platform(val.id);
                    break;
                }
                case FieldKind::OrdinalComparerIgnoreCase:
                    check(obj.tag == Tag::Comparer, "invalid OrdinalComparer._ignoreCase store");
                    break;
                case FieldKind::ExceptionMessage:
                    check(obj.tag == Tag::ExceptionObj && obj.id > 0 && obj.id <= exceptions.size(),
                          "invalid Exception._message store");
                    exceptions[obj.id - 1].message = val.id;
                    break;
                case FieldKind::ExceptionXcode:
                    check(obj.tag == Tag::ExceptionObj && obj.id > 0 && obj.id <= exceptions.size(),
                          "invalid Exception._xcode store");
                    exceptions[obj.id - 1].xcode = static_cast<int32_t>(val.bits);
                    break;
                case FieldKind::ExceptionHResult:
                    check(obj.tag == Tag::ExceptionObj && obj.id > 0 && obj.id <= exceptions.size(),
                          "invalid Exception._HResult store");
                    exceptions[obj.id - 1].hresult = static_cast<int32_t>(val.bits);
                    break;
                case FieldKind::ArgumentParamName:
                    check(obj.tag == Tag::ExceptionObj && obj.id > 0 && obj.id <= exceptions.size(),
                          "invalid ArgumentException._paramName store");
                    exceptions[obj.id - 1].param = val.id;
                    break;
                case FieldKind::OperatingSystemPlatform:
                    check(obj.tag == Tag::OperatingSystem && obj.id > 0 && obj.id <= os_objects.size(),
                          "invalid OperatingSystem._platform store");
                    os_objects[obj.id - 1].platform = static_cast<int32_t>(val.bits);
                    break;
                case FieldKind::OperatingSystemVersion:
                    check(obj.tag == Tag::OperatingSystem && obj.id > 0 && obj.id <= os_objects.size() &&
                          val.tag == Tag::VersionObj, "invalid OperatingSystem._version store");
                    os_objects[obj.id - 1].version_id = val.id;
                    break;
                case FieldKind::OperatingSystemServicePack:
                    check(obj.tag == Tag::OperatingSystem && obj.id > 0 && obj.id <= os_objects.size(),
                          "invalid OperatingSystem._servicePack store");
                    os_objects[obj.id - 1].service_pack = val.tag == Tag::String ? val.id : 0u;
                    break;
                case FieldKind::VersionMajor: case FieldKind::VersionMinor:
                case FieldKind::VersionBuild: case FieldKind::VersionRevision: {
                    check(obj.tag == Tag::VersionObj && obj.id > 0 && obj.id <= versions.size(),
                          "invalid Version store");
                    auto& v = versions[obj.id - 1];
                    const int32_t part = static_cast<int32_t>(val.bits);
                    if (edge.field == FieldKind::VersionMajor) v.major = part;
                    else if (edge.field == FieldKind::VersionMinor) v.minor = part;
                    else if (edge.field == FieldKind::VersionBuild) v.build = part;
                    else v.revision = part;
                    break;
                }
                case FieldKind::RtlVersionSize: {
                    check(obj.tag == Tag::Ref && obj.mem == MemKind::Slot, "invalid RTL_OSVERSIONINFOEX size store");
                    const auto idx = ensure_rtl_version(slot_at(obj.id));
                    rtl_versions[idx].size = static_cast<uint32_t>(val.bits);
                    break;
                }
                case FieldKind::HandlerProvider:
                case FieldKind::HandlerArray:
                    check(obj.tag == Tag::Ref && obj.mem == MemKind::Slot, "invalid handler store");
                    (void)ensure_handler(slot_at(obj.id));
                    break;
                case FieldKind::HandlerChars: {
                    check(obj.tag == Tag::Ref && obj.mem == MemKind::Slot && val.tag == Tag::Span,
                          "invalid handler _chars store");
                    const auto hidx = ensure_handler(slot_at(obj.id));
                    handlers[hidx].chars = val;
                    break;
                }
                case FieldKind::HandlerPos: {
                    check(obj.tag == Tag::Ref && obj.mem == MemKind::Slot, "invalid handler _pos store");
                    const auto hidx = ensure_handler(slot_at(obj.id));
                    handlers[hidx].pos = static_cast<uint32_t>(val.bits);
                    break;
                }
                case FieldKind::HandlerHasCustom: {
                    check(obj.tag == Tag::Ref && obj.mem == MemKind::Slot, "invalid handler _hasCustom store");
                    const auto hidx = ensure_handler(slot_at(obj.id));
                    handlers[hidx].has_custom = val.bits != 0;
                    break;
                }
                case FieldKind::SpanRef: case FieldKind::RosRef: {
                    check(obj.tag == Tag::Ref && obj.mem == MemKind::Slot && val.tag == Tag::Ref,
                          "invalid Span._reference store");
                    auto& dst = slot_at(obj.id);
                    dst.tag = Tag::Span;
                    dst.mem = val.mem;
                    dst.id = val.id;
                    dst.offset = val.offset;
                    dst.writable = (edge.field == FieldKind::SpanRef) && val.writable;
                    break;
                }
                case FieldKind::SpanLen: case FieldKind::RosLen: {
                    check(obj.tag == Tag::Ref && obj.mem == MemKind::Slot, "invalid Span._length store");
                    auto& dst = slot_at(obj.id);
                    dst.tag = Tag::Span;
                    dst.count = static_cast<uint32_t>(val.bits);
                    break;
                }
                case FieldKind::TupleItem1: case FieldKind::TupleItem2: {
                    check(obj.tag == Tag::Ref && obj.mem == MemKind::Slot, "invalid ValueTuple store");
                    auto& dst = slot_at(obj.id);
                    if (dst.tag != Tag::TupleU32 || !dst.id) {
                        tuples.emplace_back(0u, 0u);
                        dst = {}; dst.tag = Tag::TupleU32; dst.id = static_cast<uint32_t>(tuples.size());
                    }
                    auto& pair = tuples[dst.id - 1];
                    if (edge.field == FieldKind::TupleItem1) pair.first = static_cast<uint32_t>(val.bits);
                    else pair.second = static_cast<uint32_t>(val.bits);
                    break;
                }
                default:
                    fail(5, "unsupported field store");
                }
                break;
            }
            case 0x29: { // calli IsWow64Process2(hProcess, &processMachine, &nativeMachine)
                check(edge.kind == EdgeKind::CalliIsWow64Process2, "unsupported calli target");
                const auto fn_ptr = pop();
                const auto nm_ptr = pop();
                const auto pm_ptr = pop();
                const auto hproc = pop();
                check(fn_ptr.bits == opaque_is_wow64_process2 && hproc.bits == opaque_current_process &&
                      pm_ptr.tag == Tag::Ref && pm_ptr.mem == MemKind::Slot &&
                      nm_ptr.tag == Tag::Ref && nm_ptr.mem == MemKind::Slot,
                      "invalid IsWow64Process2 calli operands");
#if defined(_WIN32)
                check(is_wow64_proc2 != nullptr, "missing IsWow64Process2 entry");
                using IsWow64Process2Fn = BOOL(WINAPI*)(HANDLE, USHORT*, USHORT*);
                IsWow64Process2Fn proc_fn = nullptr;
                static_assert(sizeof(proc_fn) == sizeof(is_wow64_proc2));
                std::memcpy(&proc_fn, &is_wow64_proc2, sizeof(proc_fn));
                USHORT pm = 0, nm = 0;
                const BOOL ok = proc_fn(::GetCurrentProcess(), &pm, &nm);
                slot_at(pm_ptr.id) = Val::i32(pm);
                slot_at(nm_ptr.id) = Val::i32(nm);
                push(Val::i32(ok ? 1u : 0u));
#else
                push(Val::i32(0u));
#endif
                break;
            }
            case 0x28: case 0x6f: case 0x73: {
                if (edge.kind == EdgeKind::Dead || !edge.callee)
                    fail(5, "unavailable runtime info CoreLib edge");
                if (edge.kind != EdgeKind::Body && edge.kind != EdgeKind::ConstructBody &&
                    edge.kind != EdgeKind::VirtualCall) {
                    const auto res = execute_service(node, ins, edge, stack);
                    if (res.tag != Tag::Void) push(res);
                    break;
                }
                const auto& callee = *edge.callee;
                const auto& child_body = graph.bodies.at(edge.child);
                const bool instance = !(callee.flags & 0x10u);
                const bool construct = edge.kind == EdgeKind::ConstructBody;
                const size_t total = callee.parameter_count + (instance ? 1u : 0u);
                std::vector<Val> child_args(total);
                for (size_t i = total; i > (construct ? 1u : 0u); --i) child_args[i - 1] = pop();

                uint32_t ctor_slot = 0;
                bool has_ctor_slot = false;
                bool ctor_heap = false;
                if (construct) {
                    const auto owner = graph.core.owners.at(callee.token);
                    if (owner == graph.types.arg_null || owner == graph.types.arg_ex) {
                        const char* name = owner == graph.types.arg_null
                            ? "System.ArgumentNullException" : "System.ArgumentException";
                        exceptions.push_back({name, 0, 0, 0, 0});
                        Val ex{}; ex.tag = Tag::ExceptionObj; ex.id = static_cast<uint32_t>(exceptions.size());
                        child_args[0] = ex;
                        ctor_heap = true;
                    } else if (owner == graph.types.ordinal_ic_comparer) {
                        Val c{}; c.tag = Tag::Comparer; c.id = 1u;
                        child_args[0] = c;
                        ctor_heap = true;
                    } else if (owner == graph.types.version) {
                        versions.emplace_back();
                        Val v{}; v.tag = Tag::VersionObj; v.id = static_cast<uint32_t>(versions.size());
                        child_args[0] = v;
                        ctor_heap = true;
                    } else if (owner == graph.types.operating_system) {
                        os_objects.emplace_back();
                        Val o{}; o.tag = Tag::OperatingSystem; o.id = static_cast<uint32_t>(os_objects.size());
                        child_args[0] = o;
                        ctor_heap = true;
                    } else {
                        ctor_slot = static_cast<uint32_t>(slots.size());
                        has_ctor_slot = true;
                        slots.push_back({});
                        child_args[0] = Val::ref(MemKind::Slot, ctor_slot, 0, true);
                    }
                } else if (edge.kind == EdgeKind::VirtualCall &&
                           graph.core.owners.at(callee.token) == graph.types.u32_t) {
                    // BoxedU32 -> unboxed ref uint32 receiver for UInt32::TryFormat
                    check(child_args[0].tag == Tag::BoxedU32, "invalid UInt32::TryFormat receiver");
                    ctor_slot = static_cast<uint32_t>(slots.size());
                    has_ctor_slot = true;
                    slots.push_back(Val::i32(static_cast<uint32_t>(child_args[0].bits)));
                    child_args[0] = Val::ref(MemKind::Slot, ctor_slot, 0, false);
                } else if (instance && ins.op == 0x6f && !ins.constraint &&
                           child_args[0].tag == Tag::String && !child_args[0].id) {
                    fail(6, "System.NullReferenceException");
                }

                if (trace) trace(method, ins, callee, "enter");
                Val res{};
                try {
                    res = run(child_body, child_args, depth - 1);
                } catch (...) {
                    if (trace) trace(method, ins, callee, "unwind");
                    throw;
                }
                if (trace) trace(method, ins, callee, "return");

                if (construct) {
                    if (ctor_heap) {
                        push(child_args[0]);
                    } else {
                        const Val created = slots[ctor_slot];
                        slots.resize(ctor_slot);
                        push(created);
                    }
                } else {
                    if (has_ctor_slot) slots.resize(ctor_slot);
                    if (res.tag != Tag::Void) push(res);
                }
                break;
            }
            default:
                fail(5, "unsupported runtime info IL opcode");
            }
            pc = next_pc;
        }
        fail(3, "missing return in runtime info CoreLib IL");
    }
};

}  // namespace runtime_info_il

struct LinkedRuntimeInfo::Graph final : runtime_info_il::Graph {
    using runtime_info_il::Graph::Graph;
};

LinkedRuntimeInfo::LinkedRuntimeInfo(const Module& core, uint32_t declaration, uint32_t owner,
                                     bool constrained_object)
    : graph_(std::make_shared<Graph>(core, declaration, owner, constrained_object)) {}

const Image& LinkedRuntimeInfo::image() const { return graph_->core.image; }
const Method& LinkedRuntimeInfo::target() const { return *graph_->bodies.front().function.method; }
const Signature& LinkedRuntimeInfo::signature() const { return graph_->signature; }
Type LinkedRuntimeInfo::receiver() const { return graph_->receiver; }
bool LinkedRuntimeInfo::instance() const { return graph_->signature.instance; }
bool LinkedRuntimeInfo::constrained_object() const { return graph_->constrained_obj; }
size_t LinkedRuntimeInfo::bytes() const { return graph_->bytes; }

Number LinkedRuntimeInfo::execute(State& state, StringPool& strings, uint32_t receiver_bits,
                                  const std::array<uint32_t, 2>& args, Kind arg0_kind,
                                  uint64_t& budget, uint32_t depth,
                                  const Trace& trace, const Resource& resource) const {
    using namespace runtime_info_il;
    Run runner{*graph_, state, strings, budget, trace, resource};
    std::vector<Val> call_args;
    const auto& sig = graph_->signature;
    if (sig.instance) {
        // Struct instance methods take 'ref OSPlatform' as arg 0.
        runner.slots.push_back(Val::os_platform(receiver_bits));
        call_args.push_back(Val::ref(MemKind::Slot, 0u, 0u, false));
    }
    for (size_t i = 0; i < sig.parameters.size(); ++i) {
        const auto pk = sig.parameters[i].kind;
        if (pk == Kind::String) {
            call_args.push_back(Val::str(args[i]));
        } else if (pk == Kind::OSPlatform) {
            call_args.push_back(Val::os_platform(args[i]));
        } else if (pk == Kind::Object) {
            if (arg0_kind == Kind::BoxedOSPlatform && args[i] > 0)
                call_args.push_back(Val::boxed_os_platform(args[i] - 1u));
            else if (args[i] != 0)
                call_args.push_back(Val::other_object(args[i]));
            else
                call_args.push_back({});
        } else {
            runner.fail(3, "unsupported runtime info argument kind");
        }
    }

    const Val out = runner.run(graph_->bodies.front(), call_args, depth);
    const auto rk = sig.result.kind;
    if (rk == Kind::OSPlatform) {
        runner.check(out.tag == Tag::OSPlatform, "expected OSPlatform result");
        return {Kind::OSPlatform, out.id};
    }
    if (rk == Kind::String) {
        if (out.tag == Tag::Empty) return {Kind::String, 0};
        runner.check(out.tag == Tag::String, "expected String result");
        return {Kind::String, out.id};
    }
    if (rk == Kind::I32) {
        runner.check(out.tag == Tag::Int, "expected Int32 result");
        return {Kind::I32, static_cast<uint32_t>(out.bits)};
    }
    runner.fail(3, "unsupported runtime info return kind");
}

}  // namespace novaclr::vm::typed
