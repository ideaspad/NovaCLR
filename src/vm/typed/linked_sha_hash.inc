#include "vm/typed/linked_sha_hash.h"

#include "metadata/user_string.h"
#include "vm/typed/binary.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <deque>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef GetMessage
#undef GetMessage
#endif
#ifdef FormatMessage
#undef FormatMessage
#endif
#ifdef Yield
#undef Yield
#endif
#ifndef LOAD_LIBRARY_SEARCH_SYSTEM32
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800u
#endif
#endif

namespace novaclr::vm::typed {
namespace sha_hash_il {

constexpr uint32_t kMask = 0x00ffffffu;
constexpr size_t kMaxBodies = 64;
constexpr size_t kMaxBytes = 65536;
constexpr uint32_t kMaxStack = 64;
constexpr uint32_t kMaxScratchBytes = 65536;

inline void require(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

inline bool iequals_ascii(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) return false;
    }
    return true;
}

// Dynamic Windows CNG (bcrypt.dll) + ntdll/kernel32 OS service boundaries.
// Uses LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32) so no link-library
// or CMakeLists.txt changes are needed and DLL search stays pinned to System32.
struct OsCryptoApi {
#ifdef _WIN32
    using FnBCryptHash = LONG(WINAPI*)(void*, uint8_t*, ULONG, uint8_t*, ULONG, uint8_t*, ULONG);
    using FnBCryptOpenAlgorithmProvider = LONG(WINAPI*)(void**, LPCWSTR, LPCWSTR, ULONG);
    using FnBCryptGetProperty = LONG(WINAPI*)(void*, LPCWSTR, uint8_t*, ULONG, ULONG*, ULONG);
    using FnBCryptCreateHash = LONG(WINAPI*)(void*, void**, uint8_t*, ULONG, uint8_t*, ULONG, ULONG);
    using FnBCryptHashData = LONG(WINAPI*)(void*, uint8_t*, ULONG, ULONG);
    using FnBCryptFinishHash = LONG(WINAPI*)(void*, uint8_t*, ULONG, ULONG);
    using FnBCryptDestroyHash = LONG(WINAPI*)(void*);
    using FnBCryptCloseAlgorithmProvider = LONG(WINAPI*)(void*, ULONG);

    struct RtlOsVersionInfoW {
        ULONG dwOSVersionInfoSize;
        ULONG dwMajorVersion;
        ULONG dwMinorVersion;
        ULONG dwBuildNumber;
        ULONG dwPlatformId;
        wchar_t szCSDVersion[128];
    };
    using FnRtlGetVersion = LONG(WINAPI*)(RtlOsVersionInfoW*);

    HMODULE bcrypt = nullptr;
    HMODULE ntdll = nullptr;
    FnBCryptHash hash = nullptr;
    FnBCryptOpenAlgorithmProvider open_alg = nullptr;
    FnBCryptGetProperty get_prop = nullptr;
    FnBCryptCreateHash create_hash = nullptr;
    FnBCryptHashData hash_data = nullptr;
    FnBCryptFinishHash finish_hash = nullptr;
    FnBCryptDestroyHash destroy_hash = nullptr;
    FnBCryptCloseAlgorithmProvider close_alg = nullptr;
    FnRtlGetVersion rtl_get_version = nullptr;
    bool ok = false;

    template <typename Fn>
    static Fn proc(HMODULE mod, const char* name) {
        if (!mod) return nullptr;
        const auto raw = GetProcAddress(mod, name);
        return reinterpret_cast<Fn>(reinterpret_cast<void*>(raw));
    }

    OsCryptoApi() {
        bcrypt = LoadLibraryExW(L"bcrypt.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (bcrypt) {
            hash = proc<FnBCryptHash>(bcrypt, "BCryptHash");
            open_alg = proc<FnBCryptOpenAlgorithmProvider>(bcrypt, "BCryptOpenAlgorithmProvider");
            get_prop = proc<FnBCryptGetProperty>(bcrypt, "BCryptGetProperty");
            create_hash = proc<FnBCryptCreateHash>(bcrypt, "BCryptCreateHash");
            hash_data = proc<FnBCryptHashData>(bcrypt, "BCryptHashData");
            finish_hash = proc<FnBCryptFinishHash>(bcrypt, "BCryptFinishHash");
            destroy_hash = proc<FnBCryptDestroyHash>(bcrypt, "BCryptDestroyHash");
            close_alg = proc<FnBCryptCloseAlgorithmProvider>(bcrypt, "BCryptCloseAlgorithmProvider");
            ok = hash && open_alg && get_prop && create_hash && hash_data && finish_hash &&
                 destroy_hash && close_alg;
        }
        ntdll = LoadLibraryExW(L"ntdll.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (ntdll) rtl_get_version = proc<FnRtlGetVersion>(ntdll, "RtlGetVersion");
    }
#else
    bool ok = false;
#endif
};

inline const OsCryptoApi& os_crypto() {
    static const OsCryptoApi api;
    return api;
}

inline bool os_is_windows_version_at_least(int32_t major, int32_t minor, int32_t build, int32_t revision) {
#ifdef _WIN32
    if (major < 0 || minor < 0 || build < 0 || revision < 0) return false;
    const auto& api = os_crypto();
    if (!api.rtl_get_version) return false;
    OsCryptoApi::RtlOsVersionInfoW info{};
    info.dwOSVersionInfoSize = sizeof(info);
    if (api.rtl_get_version(&info) != 0) return false;
    const std::array<uint64_t, 4> cur{info.dwMajorVersion, info.dwMinorVersion, info.dwBuildNumber, 0u};
    const std::array<uint64_t, 4> req{static_cast<uint64_t>(major), static_cast<uint64_t>(minor),
                                      static_cast<uint64_t>(build), static_cast<uint64_t>(revision)};
    return cur >= req;
#else
    (void)major;
    (void)minor;
    (void)build;
    (void)revision;
    return false;
#endif
}

struct BlobReader {
    const uint8_t* ptr = nullptr;
    const uint8_t* end = nullptr;

    explicit BlobReader(std::string_view blob)
        : ptr(reinterpret_cast<const uint8_t*>(blob.data())),
          end(reinterpret_cast<const uint8_t*>(blob.data()) + blob.size()) {}

    bool eof() const { return ptr >= end; }

    bool byte(uint8_t& out) {
        if (ptr >= end) return false;
        out = *ptr++;
        return true;
    }

    bool uint(uint32_t& out) {
        if (ptr >= end) return false;
        const uint8_t b0 = *ptr++;
        if ((b0 & 0x80u) == 0) {
            out = b0;
            return true;
        }
        if ((b0 & 0xc0u) == 0x80u) {
            if (ptr >= end) return false;
            out = (static_cast<uint32_t>(b0 & 0x3fu) << 8) | *ptr++;
            return true;
        }
        if ((b0 & 0xe0u) == 0xc0u) {
            if (end - ptr < 3) return false;
            out = (static_cast<uint32_t>(b0 & 0x1fu) << 24) |
                  (static_cast<uint32_t>(ptr[0]) << 16) |
                  (static_cast<uint32_t>(ptr[1]) << 8) | ptr[2];
            ptr += 3;
            return true;
        }
        return false;
    }

    bool skip_type() {
        uint8_t tag = 0;
        if (!byte(tag)) return false;
        while (tag == 0x1fu || tag == 0x20u || tag == 0x45u) { // CMOD_REQD, CMOD_OPT, PINNED
            if (tag == 0x1fu || tag == 0x20u) {
                uint32_t dummy = 0;
                if (!uint(dummy)) return false;
            }
            if (!byte(tag)) return false;
        }
        switch (tag) {
        case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
        case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x0e:
        case 0x16: case 0x18: case 0x19: case 0x1c:
            return true;
        case 0x0f: case 0x10: case 0x1d:
            return skip_type();
        case 0x11: case 0x12: {
            uint32_t tok = 0;
            return uint(tok);
        }
        case 0x13: case 0x1e: {
            uint32_t idx = 0;
            return uint(idx);
        }
        case 0x15: {
            if (!skip_type()) return false;
            uint32_t argc = 0;
            if (!uint(argc)) return false;
            for (uint32_t i = 0; i < argc; ++i) {
                if (!skip_type()) return false;
            }
            return true;
        }
        default:
            return false;
        }
    }
};

struct TypeName {
    std::string ns;
    std::string name;
    std::string full() const { return ns.empty() ? name : (ns + "." + name); }
};

inline TypeName type_ref_name(const metadata::Tables& tables, uint32_t rid, int depth = 0) {
    if (rid == 0 || rid > tables.count(1) || depth > 8) return {};
    const auto scope = tables.get(1, rid, 0);
    std::string nm(tables.string(tables.get(1, rid, 1)));
    std::string ns(tables.string(tables.get(1, rid, 2)));
    if ((scope & 3u) == 3u) {
        auto enc = type_ref_name(tables, scope >> 2, depth + 1);
        return {enc.ns, enc.name.empty() ? nm : (enc.name + "+" + nm)};
    }
    return {std::move(ns), std::move(nm)};
}

inline TypeName type_def_name(const metadata::Tables& tables, uint32_t rid) {
    if (rid == 0 || rid > tables.count(2)) return {};
    return {std::string(tables.string(tables.get(2, rid, 2))),
            std::string(tables.string(tables.get(2, rid, 1)))};
}

inline TypeName coded_type_name(const metadata::Tables& tables, uint32_t coded) {
    const uint32_t tag = coded & 3u;
    const uint32_t rid = coded >> 2;
    if (tag == 0) return type_def_name(tables, rid);
    if (tag == 1) return type_ref_name(tables, rid);
    return {};
}

inline bool read_span_type(const metadata::Tables& tables, BlobReader& r, bool writable, uint8_t elem_tag) {
    uint8_t b0 = 0, b1 = 0;
    uint32_t coded = 0, argc = 0;
    uint8_t elem = 0;
    if (!r.byte(b0) || b0 != 0x15u) return false;
    if (!r.byte(b1) || b1 != 0x11u) return false;
    if (!r.uint(coded)) return false;
    const auto tn = coded_type_name(tables, coded);
    if (tn.ns != "System" || tn.name != (writable ? "Span`1" : "ReadOnlySpan`1")) return false;
    if (!r.uint(argc) || argc != 1) return false;
    if (!r.byte(elem) || elem != elem_tag) return false;
    return true;
}

struct MethodSigInfo {
    bool instance = false;
    bool has_return = false;
    uint32_t param_count = 0;
};

inline MethodSigInfo parse_method_sig(std::string_view blob) {
    BlobReader r(blob);
    uint8_t cc = 0;
    require(r.byte(cc), "empty method signature");
    MethodSigInfo info{};
    info.instance = (cc & 0x20u) != 0;
    if (cc & 0x10u) {
        uint32_t gen = 0;
        require(r.uint(gen), "truncated generic method arity");
    }
    require(r.uint(info.param_count), "truncated method parameter count");
    require(!r.eof(), "truncated method return type");
    // Skip any custom modifiers before testing for ELEMENT_TYPE_VOID (0x01).
    auto peek = r;
    uint8_t ret0 = 0;
    while (peek.byte(ret0) && (ret0 == 0x1fu || ret0 == 0x20u)) {
        uint32_t mod_tok = 0;
        require(peek.uint(mod_tok), "truncated return modifier");
    }
    info.has_return = (ret0 != 0x01u);
    require(r.skip_type(), "invalid method return signature");
    for (uint32_t i = 0; i < info.param_count; ++i) {
        require(r.skip_type(), "invalid method parameter signature");
    }
    return info;
}

inline std::string_view blob_view(const Module& mod, uint32_t blob_index) {
    const auto range = mod.tables.blob(blob_index);
    require(range.offset <= mod.image.bytes.size() && range.size <= mod.image.bytes.size() - range.offset,
            "metadata blob range out of bounds");
    return {reinterpret_cast<const char*>(mod.image.bytes.data() + range.offset), range.size};
}

inline uint32_t parse_local_count(const Module& mod, uint32_t stand_alone_sig) {
    if (!stand_alone_sig) return 0;
    require((stand_alone_sig >> 24) == 0x11u, "invalid local signature token");
    const uint32_t rid = stand_alone_sig & kMask;
    require(rid >= 1 && rid <= mod.tables.count(17), "local signature row out of range");
    BlobReader r(blob_view(mod, mod.tables.get(17, rid, 0)));
    uint8_t tag = 0;
    uint32_t count = 0;
    require(r.byte(tag) && tag == 0x07u && r.uint(count), "invalid local signature header");
    return count;
}

struct TypeSpecInfo {
    TypeName base;
    uint8_t first_elem = 0;       // primitive element tag if primitive (e.g. 0x05=U1, 0x03=Char)
    TypeName first_arg_type;      // resolved class/valuetype for first generic arg if applicable
};

inline TypeSpecInfo parse_type_spec(const Module& mod, uint32_t rid) {
    require(rid >= 1 && rid <= mod.tables.count(27), "TypeSpec row out of range");
    BlobReader r(blob_view(mod, mod.tables.get(27, rid, 0)));
    uint8_t b0 = 0, b1 = 0;
    uint32_t coded = 0, argc = 0;
    require(r.byte(b0) && b0 == 0x15u, "unsupported TypeSpec form");
    require(r.byte(b1) && (b1 == 0x11u || b1 == 0x12u), "unsupported TypeSpec kind");
    require(r.uint(coded), "truncated TypeSpec target");
    TypeSpecInfo out{};
    out.base = coded_type_name(mod.tables, coded);
    require(r.uint(argc) && argc >= 1, "empty TypeSpec arguments");
    uint8_t a0 = 0;
    require(r.byte(a0), "truncated TypeSpec arg0");
    if (a0 == 0x11u || a0 == 0x12u) {
        uint32_t acoded = 0;
        require(r.uint(acoded), "truncated TypeSpec arg0 token");
        out.first_arg_type = coded_type_name(mod.tables, acoded);
    } else {
        out.first_elem = a0;
    }
    return out;
}

enum class PInvokeKind : uint8_t {
    None,
    BCryptHash,
    BCryptOpenAlgorithmProvider,
    BCryptGetProperty,
    BCryptCreateHash,
    BCryptHashData,
    BCryptFinishHash,
    FormatMessageW,
};

enum class EdgeKind : uint8_t {
    None,
    Body,
    ArgNullThrowIfNull,
    GcAllocUninitializedBytes,
    MemoryExtAsSpanBytes,
    RoSpanByteCtorArray,
    SpanByteLength,
    RoSpanByteLength,
    MemMarshalGetRefRoByte,
    MemMarshalGetRefByte,
    UnsafeAsRefByte,
    StringOpEquality,
    ArgExCtorMsgParam,
    CryptoExCtor0,
    CryptoExCtorMsg,
    ExSetHResult,
    TypeGetTypeFromHandle,
    ResMgrCtor,
    ResMgrGetString,
    OsIsWindowsVersionAtLeast,
    AppCtxTryGetSwitch,
    ValueTuple2Ctor,
    ConcDictCtor,
    ConcDictTryGetValue,
    ConcDictTryAdd,
    SafeHandleDispose,
    ShOutCtor,
    ShOutFromUnmanaged,
    ShOutToManaged,
    ShOutFree,
    ShInFromManaged,
    ShInToUnmanaged,
    ShInFree,
    Utf16GetPinnableRef,
    RoSpanMarshGetPinRef,
    SpanMarshGetPinRef,
    // Cold error-formatting path (Kernel32::GetMessage / GetAndTrimString)
    SpanCharCtorPtrLen,
    RoSpanCharCtorPtrLen,
    SpanCharGetPinRef,
    SpanCharLength,
    RoSpanCharLength,
    SpanCharSlice,
    RoSpanCharSlice,
    SpanCharToRoSpan,
    RoSpanCharGetItem,
    RoSpanCharToString,
    MarshalSetLastSystemError,
    MarshalGetLastSystemError,
    MarshalSetLastPInvokeError,
    MarshalGetLastWin32Error,
    MarshalFreeHGlobal,
    InterpCtor,
    InterpAppendLiteral,
    InterpAppendFormattedInt,
    InterpToStringAndClear,
};

enum class FieldKind : uint8_t {
    None,
    BCryptPseudoHandlesSupported,
    CacheHandles,
    CacheOtherDict,
    SrUsingResourceKeys,
    SrResourceManager,
    IntPtrZero,
    TupleItem1,
    TupleItem2,
};

struct Edge {
    EdgeKind kind = EdgeKind::None;
    FieldKind field = FieldKind::None;
    size_t child = 0;             // index into Graph::bodies for EdgeKind::Body
    const Method* core_callee = nullptr; // CoreLib service MethodDef when applicable
    uint32_t literal_index = 0;   // 1-based index into Graph::literals
    uint32_t token_value = 0;     // for ldtoken / initobj
    int32_t extra = 0;            // e.g. is_hash flag for SafeHandleMarshaller
    uint32_t arg_pop = 0;         // total stack slots popped by call/newobj
    bool has_result = false;      // whether call/newobj pushes a result
};

struct Body {
    Function function;
    PInvokeKind pinvoke = PInvokeKind::None;
    uint32_t param_count = 0;     // total arguments including 'this' if instance
    uint32_t local_count = 0;
    bool has_return = false;
    std::vector<Edge> edges;
    bool complete = false;
};

struct Graph {
    const Module& crypto;
    const Module& core;
    LinkedShaHash::Request request;
    std::deque<Body> bodies;
    std::map<uint32_t, size_t> body_by_token;
    std::vector<std::u16string> literals;
    size_t bytes = 0;

    // Static type initializers (index + 1 into bodies, 0 if unused)
    size_t cctor_bcrypt = 0;
    size_t cctor_cache = 0;
    size_t cctor_sr = 0;

    // Resource owner TypeDef in System.Security.Cryptography.dll
    uint32_t sr_resource_type = 0;

    // Resolved CoreLib MethodDefs for accurate service audit logging
    const Method* core_gc_alloc = nullptr;
    const Method* core_arg_null_throw = nullptr;
    const Method* core_os_win_ver = nullptr;
    const Method* core_app_ctx_switch = nullptr;
    const Method* core_res_get_string = nullptr;
    const Method* core_safe_handle_dispose = nullptr;

    const Method* find_method(const Module& mod, uint32_t token) const {
        for (const auto& m : mod.image.methods) {
            if (m.token == token) return &m;
        }
        return nullptr;
    }

    const Method* find_core_service(std::string_view type_name, std::string_view method_name,
                                    uint32_t param_count, bool is_static) const {
        for (const auto& m : core.image.methods) {
            if (m.type != type_name || m.name != method_name) continue;
            const bool m_static = (m.flags & 0x0010u) != 0;
            if (m_static != is_static) continue;
            if (m.parameter_count != param_count) continue;
            return &m;
        }
        return nullptr;
    }

    uint32_t find_cctor_by_owner(uint32_t owner_typedef) const {
        for (const auto& m : crypto.image.methods) {
            if (m.name != ".cctor" || m.parameter_count != 0) continue;
            const auto it = crypto.owners.find(m.token);
            if (it != crypto.owners.end() && it->second == owner_typedef) return m.token;
        }
        return 0;
    }

    size_t enqueue(uint32_t method_token) {
        const auto it = body_by_token.find(method_token);
        if (it != body_by_token.end()) return it->second;
        require(bodies.size() < kMaxBodies, "linked sha hash body limit");
        const auto* m = find_method(crypto, method_token);
        require(m != nullptr, "missing System.Security.Cryptography method");
        const size_t idx = bodies.size();
        bodies.emplace_back();
        auto& body = bodies.back();
        body.function.method = m;
        body.function.origin = &crypto.image;
        const auto owner_it = crypto.owners.find(method_token);
        body.function.owner = (owner_it != crypto.owners.end()) ? owner_it->second : 0;
        const auto sig_blob = blob_view(crypto, crypto.tables.get(6, method_token & kMask, 4));
        const auto sig = parse_method_sig(sig_blob);
        body.param_count = sig.param_count + (sig.instance ? 1u : 0u);
        body.has_return = sig.has_return;
        body_by_token.emplace(method_token, idx);
        return idx;
    }

    PInvokeKind classify_pinvoke(uint32_t method_token) const {
        const uint32_t rid = method_token & kMask;
        const uint32_t coded = (rid << 1) | 1u;
        const uint32_t rows = crypto.tables.count(28);
        for (uint32_t r = 1; r <= rows; ++r) {
            if (crypto.tables.get(28, r, 1) != coded) continue;
            const auto imp_name = crypto.tables.string(crypto.tables.get(28, r, 2));
            const uint32_t scope_rid = crypto.tables.get(28, r, 3);
            require(scope_rid >= 1 && scope_rid <= crypto.tables.count(26), "invalid ImplMap ModuleRef");
            const auto dll_name = crypto.tables.string(crypto.tables.get(26, scope_rid, 0));
            if (iequals_ascii(dll_name, "BCrypt.dll")) {
                if (imp_name == "BCryptHash") return PInvokeKind::BCryptHash;
                if (imp_name == "BCryptOpenAlgorithmProvider") return PInvokeKind::BCryptOpenAlgorithmProvider;
                if (imp_name == "BCryptGetProperty") return PInvokeKind::BCryptGetProperty;
                if (imp_name == "BCryptCreateHash") return PInvokeKind::BCryptCreateHash;
                if (imp_name == "BCryptHashData") return PInvokeKind::BCryptHashData;
                if (imp_name == "BCryptFinishHash") return PInvokeKind::BCryptFinishHash;
            } else if (iequals_ascii(dll_name, "kernel32.dll")) {
                if (imp_name == "FormatMessageW") return PInvokeKind::FormatMessageW;
            }
            require(false, "unsupported P/Invoke target in SHA closure");
        }
        require(false, "missing ImplMap entry for P/Invoke method");
        return PInvokeKind::None;
    }

    Edge classify_external_call(const Instruction& ins) {
        uint32_t mref_token = ins.operand;
        uint8_t method_spec_elem = 0;
        if ((mref_token >> 24) == 0x2bu) { // MethodSpec
            const uint32_t ms_rid = mref_token & kMask;
            require(ms_rid >= 1 && ms_rid <= crypto.tables.count(43), "MethodSpec row out of range");
            const uint32_t method_coded = crypto.tables.get(43, ms_rid, 0);
            require((method_coded & 1u) == 1u, "unsupported MethodSpec parent");
            mref_token = 0x0a000000u | (method_coded >> 1);
            BlobReader mr(blob_view(crypto, crypto.tables.get(43, ms_rid, 1)));
            uint8_t tag = 0;
            uint32_t argc = 0;
            require(mr.byte(tag) && tag == 0x0au && mr.uint(argc) && argc == 1 && mr.byte(method_spec_elem),
                    "unsupported MethodSpec instantiation");
        }
        require((mref_token >> 24) == 0x0au, "unsupported call token kind");
        const uint32_t rid = mref_token & kMask;
        require(rid >= 1 && rid <= crypto.tables.count(10), "MemberRef row out of range");
        const uint32_t parent = crypto.tables.get(10, rid, 0);
        const std::string_view name = crypto.tables.string(crypto.tables.get(10, rid, 1));
        const std::string_view sig_blob = blob_view(crypto, crypto.tables.get(10, rid, 2));
        const auto sig = parse_method_sig(sig_blob);

        Edge edge{};
        const bool is_newobj = (ins.op == 0x73u);
        edge.arg_pop = is_newobj ? sig.param_count : (sig.param_count + (sig.instance ? 1u : 0u));
        edge.has_result = is_newobj ? true : sig.has_return;

        const uint32_t ptag = parent & 7u;
        const uint32_t prid = parent >> 3;
        TypeName owner{};
        TypeSpecInfo spec{};
        if (ptag == 1u) {
            owner = type_ref_name(crypto.tables, prid);
        } else if (ptag == 4u) {
            spec = parse_type_spec(crypto, prid);
            owner = spec.base;
        } else {
            require(false, "unsupported MemberRef parent in SHA closure");
        }

        const std::string full = owner.full();
        if (full == "System.ArgumentNullException" && name == "ThrowIfNull" && sig.param_count == 2) {
            edge.kind = EdgeKind::ArgNullThrowIfNull;
            edge.core_callee = core_arg_null_throw;
            return edge;
        }
        if (full == "System.GC" && name == "AllocateUninitializedArray" && sig.param_count == 2 &&
            method_spec_elem == 0x05u) {
            edge.kind = EdgeKind::GcAllocUninitializedBytes;
            edge.core_callee = core_gc_alloc;
            return edge;
        }
        if (full == "System.MemoryExtensions" && name == "AsSpan" && sig.param_count == 1 &&
            method_spec_elem == 0x05u) {
            edge.kind = EdgeKind::MemoryExtAsSpanBytes;
            return edge;
        }
        if (full == "System.ReadOnlySpan`1" && spec.first_elem == 0x05u) {
            if (name == ".ctor" && sig.param_count == 1) { edge.kind = EdgeKind::RoSpanByteCtorArray; return edge; }
            if (name == "get_Length" && sig.param_count == 0) { edge.kind = EdgeKind::RoSpanByteLength; return edge; }
        }
        if (full == "System.Span`1" && spec.first_elem == 0x05u) {
            if (name == "get_Length" && sig.param_count == 0) { edge.kind = EdgeKind::SpanByteLength; return edge; }
        }
        if (full == "System.Runtime.InteropServices.MemoryMarshal" && name == "GetReference" &&
            sig.param_count == 1 && method_spec_elem == 0x05u) {
            // Distinguish ReadOnlySpan<T> vs Span<T> by checking parameter blob
            BlobReader br(sig_blob);
            uint8_t b = 0;
            uint32_t u = 0;
            require(br.byte(b) && br.uint(u) && br.uint(u) && br.skip_type(), "bad MemoryMarshal sig");
            uint8_t p0 = 0, p1 = 0;
            uint32_t pcoded = 0;
            require(br.byte(p0) && p0 == 0x15u && br.byte(p1) && p1 == 0x11u && br.uint(pcoded),
                    "bad MemoryMarshal parameter");
            const auto ptn = coded_type_name(crypto.tables, pcoded);
            if (ptn.name == "ReadOnlySpan`1") { edge.kind = EdgeKind::MemMarshalGetRefRoByte; return edge; }
            if (ptn.name == "Span`1") { edge.kind = EdgeKind::MemMarshalGetRefByte; return edge; }
        }
        if (full == "System.Runtime.CompilerServices.Unsafe" && name == "AsRef" && sig.param_count == 1 &&
            method_spec_elem == 0x05u) {
            edge.kind = EdgeKind::UnsafeAsRefByte;
            return edge;
        }
        if (full == "System.String" && name == "op_Equality" && sig.param_count == 2) {
            edge.kind = EdgeKind::StringOpEquality;
            return edge;
        }
        if (full == "System.ArgumentException" && name == ".ctor" && sig.param_count == 2) {
            edge.kind = EdgeKind::ArgExCtorMsgParam;
            return edge;
        }
        if (full == "System.Security.Cryptography.CryptographicException" && name == ".ctor") {
            if (sig.param_count == 0) { edge.kind = EdgeKind::CryptoExCtor0; return edge; }
            if (sig.param_count == 1) { edge.kind = EdgeKind::CryptoExCtorMsg; return edge; }
        }
        if (full == "System.Exception" && name == "set_HResult" && sig.param_count == 1) {
            edge.kind = EdgeKind::ExSetHResult;
            return edge;
        }
        if (full == "System.Type" && name == "GetTypeFromHandle" && sig.param_count == 1) {
            edge.kind = EdgeKind::TypeGetTypeFromHandle;
            return edge;
        }
        if (full == "System.Resources.ResourceManager") {
            if (name == ".ctor" && sig.param_count == 1) { edge.kind = EdgeKind::ResMgrCtor; return edge; }
            if (name == "GetString" && sig.param_count == 1) {
                edge.kind = EdgeKind::ResMgrGetString;
                edge.core_callee = core_res_get_string;
                return edge;
            }
        }
        if (full == "System.OperatingSystem" && name == "IsWindowsVersionAtLeast" && sig.param_count == 4) {
            edge.kind = EdgeKind::OsIsWindowsVersionAtLeast;
            edge.core_callee = core_os_win_ver;
            return edge;
        }
        if (full == "System.AppContext" && name == "TryGetSwitch" && sig.param_count == 2) {
            edge.kind = EdgeKind::AppCtxTryGetSwitch;
            edge.core_callee = core_app_ctx_switch;
            return edge;
        }
        if (full == "System.ValueTuple`2" && name == ".ctor" && sig.param_count == 2) {
            edge.kind = EdgeKind::ValueTuple2Ctor;
            return edge;
        }
        if (full == "System.Collections.Concurrent.ConcurrentDictionary`2") {
            if (name == ".ctor" && sig.param_count == 0) { edge.kind = EdgeKind::ConcDictCtor; return edge; }
            if (name == "TryGetValue" && sig.param_count == 2) { edge.kind = EdgeKind::ConcDictTryGetValue; return edge; }
            if (name == "TryAdd" && sig.param_count == 2) { edge.kind = EdgeKind::ConcDictTryAdd; return edge; }
        }
        if ((full == "System.Runtime.InteropServices.SafeHandle" || full == "System.IDisposable") &&
            name == "Dispose" && sig.param_count == 0) {
            edge.kind = EdgeKind::SafeHandleDispose;
            edge.core_callee = core_safe_handle_dispose;
            return edge;
        }
        if (full == "System.Runtime.InteropServices.Marshalling.SafeHandleMarshaller`1+ManagedToUnmanagedOut") {
            edge.extra = (spec.first_arg_type.name == "SafeBCryptHashHandle") ? 1 : 0;
            if (name == ".ctor" && sig.param_count == 0) { edge.kind = EdgeKind::ShOutCtor; return edge; }
            if (name == "FromUnmanaged" && sig.param_count == 1) { edge.kind = EdgeKind::ShOutFromUnmanaged; return edge; }
            if (name == "ToManaged" && sig.param_count == 0) { edge.kind = EdgeKind::ShOutToManaged; return edge; }
            if (name == "Free" && sig.param_count == 0) { edge.kind = EdgeKind::ShOutFree; return edge; }
        }
        if (full == "System.Runtime.InteropServices.Marshalling.SafeHandleMarshaller`1+ManagedToUnmanagedIn") {
            if (name == "FromManaged" && sig.param_count == 1) { edge.kind = EdgeKind::ShInFromManaged; return edge; }
            if (name == "ToUnmanaged" && sig.param_count == 0) { edge.kind = EdgeKind::ShInToUnmanaged; return edge; }
            if (name == "Free" && sig.param_count == 0) { edge.kind = EdgeKind::ShInFree; return edge; }
        }
        if (full == "System.Runtime.InteropServices.Marshalling.Utf16StringMarshaller" &&
            name == "GetPinnableReference" && sig.param_count == 1) {
            edge.kind = EdgeKind::Utf16GetPinnableRef;
            return edge;
        }
        if (full == "System.Runtime.InteropServices.Marshalling.ReadOnlySpanMarshaller`2+ManagedToUnmanagedIn" &&
            name == "GetPinnableReference" && sig.param_count == 1 && spec.first_elem == 0x05u) {
            edge.kind = EdgeKind::RoSpanMarshGetPinRef;
            return edge;
        }
        if (full == "System.Runtime.InteropServices.Marshalling.SpanMarshaller`2+ManagedToUnmanagedIn" &&
            name == "GetPinnableReference" && sig.param_count == 1 && spec.first_elem == 0x05u) {
            edge.kind = EdgeKind::SpanMarshGetPinRef;
            return edge;
        }
        // Cold error-formatting path (Kernel32::GetMessage / FormatMessage / GetAndTrimString)
        if (full == "System.Span`1" && spec.first_elem == 0x03u) {
            if (name == ".ctor" && sig.param_count == 2) { edge.kind = EdgeKind::SpanCharCtorPtrLen; return edge; }
            if (name == "GetPinnableReference" && sig.param_count == 0) { edge.kind = EdgeKind::SpanCharGetPinRef; return edge; }
            if (name == "get_Length" && sig.param_count == 0) { edge.kind = EdgeKind::SpanCharLength; return edge; }
            if (name == "Slice" && sig.param_count == 2) { edge.kind = EdgeKind::SpanCharSlice; return edge; }
            if (name == "op_Implicit" && sig.param_count == 1) { edge.kind = EdgeKind::SpanCharToRoSpan; return edge; }
        }
        if (full == "System.ReadOnlySpan`1" && spec.first_elem == 0x03u) {
            if (name == ".ctor" && sig.param_count == 2) { edge.kind = EdgeKind::RoSpanCharCtorPtrLen; return edge; }
            if (name == "get_Length" && sig.param_count == 0) { edge.kind = EdgeKind::RoSpanCharLength; return edge; }
            if (name == "Slice" && sig.param_count == 2) { edge.kind = EdgeKind::RoSpanCharSlice; return edge; }
            if (name == "get_Item" && sig.param_count == 1) { edge.kind = EdgeKind::RoSpanCharGetItem; return edge; }
        }
        if (full == "System.Object" && name == "ToString" && sig.param_count == 0 && ins.constraint) {
            require((ins.constraint >> 24) == 0x1bu, "expected TypeSpec constraint for ToString");
            const auto cs = parse_type_spec(crypto, ins.constraint & kMask);
            require(cs.base.full() == "System.ReadOnlySpan`1" && cs.first_elem == 0x03u,
                    "unsupported constrained ToString type");
            edge.kind = EdgeKind::RoSpanCharToString;
            return edge;
        }
        if (full == "System.Runtime.InteropServices.Marshal") {
            if (name == "SetLastSystemError" && sig.param_count == 1) { edge.kind = EdgeKind::MarshalSetLastSystemError; return edge; }
            if (name == "GetLastSystemError" && sig.param_count == 0) { edge.kind = EdgeKind::MarshalGetLastSystemError; return edge; }
            if (name == "SetLastPInvokeError" && sig.param_count == 1) { edge.kind = EdgeKind::MarshalSetLastPInvokeError; return edge; }
            if (name == "GetLastWin32Error" && sig.param_count == 0) { edge.kind = EdgeKind::MarshalGetLastWin32Error; return edge; }
            if (name == "FreeHGlobal" && sig.param_count == 1) { edge.kind = EdgeKind::MarshalFreeHGlobal; return edge; }
        }
        if (full == "System.Runtime.CompilerServices.DefaultInterpolatedStringHandler") {
            if (name == ".ctor" && sig.param_count == 2) { edge.kind = EdgeKind::InterpCtor; return edge; }
            if (name == "AppendLiteral" && sig.param_count == 1) { edge.kind = EdgeKind::InterpAppendLiteral; return edge; }
            if (name == "AppendFormatted" && sig.param_count == 2 && method_spec_elem == 0x08u) {
                edge.kind = EdgeKind::InterpAppendFormattedInt;
                return edge;
            }
            if (name == "ToStringAndClear" && sig.param_count == 0) { edge.kind = EdgeKind::InterpToStringAndClear; return edge; }
        }
        require(false, "unsupported external call in SHA closure");
        return edge;
    }

    FieldKind classify_field(uint32_t token) {
        const uint32_t table = token >> 24;
        const uint32_t rid = token & kMask;
        if (table == 0x04u) { // FieldDef
            require(rid >= 1 && rid <= crypto.tables.count(4), "FieldDef out of range");
            const auto name = crypto.tables.string(crypto.tables.get(4, rid, 1));
            const auto owner_it = crypto.owners.find(token);
            require(owner_it != crypto.owners.end(), "missing FieldDef owner");
            const auto owner = type_def_name(crypto.tables, owner_it->second & kMask);
            if (owner.name == "BCrypt" && name == "<PseudoHandlesSupported>k__BackingField") {
                if (!cctor_bcrypt) {
                    const auto ct = find_cctor_by_owner(owner_it->second);
                    require(ct != 0, "missing BCrypt..cctor");
                    cctor_bcrypt = enqueue(ct) + 1;
                }
                return FieldKind::BCryptPseudoHandlesSupported;
            }
            if (owner.name == "BCryptAlgorithmCache") {
                if (!cctor_cache) {
                    const auto ct = find_cctor_by_owner(owner_it->second);
                    require(ct != 0, "missing BCryptAlgorithmCache..cctor");
                    cctor_cache = enqueue(ct) + 1;
                }
                if (name == "s_handles") return FieldKind::CacheHandles;
                return FieldKind::CacheOtherDict;
            }
            if (owner.ns == "System" && owner.name == "SR") {
                if (name == "s_usingResourceKeys") {
                    if (!cctor_sr) {
                        const auto ct = find_cctor_by_owner(owner_it->second);
                        require(ct != 0, "missing System.SR..cctor");
                        cctor_sr = enqueue(ct) + 1;
                    }
                    return FieldKind::SrUsingResourceKeys;
                }
                if (name == "s_resourceManager") return FieldKind::SrResourceManager;
            }
            require(false, "unsupported FieldDef in SHA closure");
        }
        if (table == 0x0au) { // MemberRef field
            require(rid >= 1 && rid <= crypto.tables.count(10), "Field MemberRef out of range");
            const uint32_t parent = crypto.tables.get(10, rid, 0);
            const auto name = crypto.tables.string(crypto.tables.get(10, rid, 1));
            const uint32_t ptag = parent & 7u;
            const uint32_t prid = parent >> 3;
            if (ptag == 1u) {
                const auto tn = type_ref_name(crypto.tables, prid);
                if (tn.full() == "System.IntPtr" && name == "Zero") return FieldKind::IntPtrZero;
            } else if (ptag == 4u) {
                const auto sp = parse_type_spec(crypto, prid);
                if (sp.base.full() == "System.ValueTuple`2") {
                    if (name == "Item1") return FieldKind::TupleItem1;
                    if (name == "Item2") return FieldKind::TupleItem2;
                }
            }
        }
        require(false, "unsupported field reference in SHA closure");
        return FieldKind::None;
    }

    void verify_body(Body& body) {
        const auto& code = body.function.code;
        const auto& handlers = body.function.handlers;
        const auto n = code.size();
        require(n > 0, "empty IL body in SHA closure");

        for (const auto& h : handlers) {
            require(h.begin < h.end && h.end <= n && h.handler < h.handler_end && h.handler_end <= n,
                    "invalid EH clause bounds in SHA closure");
            require(!h.fault && h.filter == UINT32_MAX, "unsupported EH clause kind in SHA closure");
        }

        // Bind-time CFG + stack-height verification across all reachable blocks & handlers.
        std::vector<int32_t> depth(n, -1);
        std::vector<size_t> work;
        const auto seed = [&](size_t idx, int32_t d) {
            require(idx < n && d >= 0 && static_cast<uint32_t>(d) <= kMaxStack,
                    "stack depth out of bounds in SHA closure");
            if (depth[idx] == -1) {
                depth[idx] = d;
                work.push_back(idx);
            } else {
                require(depth[idx] == d, "inconsistent stack height at merge in SHA closure");
            }
        };
        seed(0, 0);
        for (const auto& h : handlers) {
            seed(h.handler, h.catch_type ? 1 : 0);
        }

        while (!work.empty()) {
            const size_t pc = work.back();
            work.pop_back();
            int32_t d = depth[pc];
            const auto& ins = code[pc];
            const auto& edge = body.edges[pc];
            const uint32_t op = ins.op;

            auto pop_n = [&](int32_t k) {
                require(d >= k, "stack underflow in SHA closure");
                d -= k;
            };
            auto push_n = [&](int32_t k) {
                d += k;
                require(d >= 0 && static_cast<uint32_t>(d) <= kMaxStack, "stack overflow in SHA closure");
            };

            if (op == 0x00u) {
                // nop
            } else if ((op >= 0x02u && op <= 0x05u) || op == 0x0eu || op == 0x0fu ||
                       op == 0xfe09u || op == 0xfe0au) {
                const uint32_t idx = (op <= 0x05u) ? (op - 0x02u) : ins.operand;
                require(idx < body.param_count, "argument index out of range in SHA closure");
                push_n(1);
            } else if ((op >= 0x06u && op <= 0x09u) || op == 0x11u || op == 0x12u ||
                       op == 0xfe0cu || op == 0xfe0du) {
                const uint32_t idx = (op <= 0x09u) ? (op - 0x06u) : ins.operand;
                require(idx < body.local_count, "local index out of range in SHA closure");
                push_n(1);
            } else if ((op >= 0x0au && op <= 0x0du) || op == 0x13u || op == 0xfe0eu) {
                const uint32_t idx = (op <= 0x0du) ? (op - 0x0au) : ins.operand;
                require(idx < body.local_count, "stloc index out of range in SHA closure");
                pop_n(1);
            } else if (op == 0x10u || op == 0xfe0bu) {
                require(ins.operand < body.param_count, "starg index out of range in SHA closure");
                pop_n(1);
            } else if (op == 0x14u || (op >= 0x15u && op <= 0x20u) || op == 0x72u ||
                       op == 0x7eu || op == 0xd0u) {
                push_n(1);
            } else if (op == 0x25u) { // dup
                pop_n(1);
                push_n(2);
            } else if (op == 0x26u || op == 0x80u || op == 0xfe15u) { // pop, stsfld, initobj
                pop_n(1);
            } else if (op == 0x28u || op == 0x6fu || op == 0x73u) {
                pop_n(static_cast<int32_t>(edge.arg_pop));
                if (edge.has_result) push_n(1);
            } else if (op == 0x2au) { // ret
                if (body.has_return) pop_n(1);
                require(d == 0, "non-empty stack at ret in SHA closure");
                continue;
            } else if (op == 0x2bu || op == 0x38u) { // br
                seed(ins.target, d);
                continue;
            } else if (op == 0x2cu || op == 0x2du || op == 0x39u || op == 0x3au) { // brfalse/brtrue
                pop_n(1);
                seed(ins.target, d);
            } else if ((op >= 0x2eu && op <= 0x37u) || (op >= 0x3bu && op <= 0x44u)) { // binary cond branch
                pop_n(2);
                seed(ins.target, d);
            } else if (op == 0x49u || op == 0x7bu || op == 0xd3u || op == 0xe0u || op == 0xfe0fu) {
                // ldind.u2, ldfld, conv.i, conv.u, localloc
                pop_n(1);
                push_n(1);
            } else if (op == 0x51u || op == 0x54u) { // stind.ref, stind.i4
                pop_n(2);
            } else if (op == 0x58u || op == 0x59u || op == 0x5fu || op == 0x60u || op == 0x61u ||
                       (op >= 0xfe01u && op <= 0xfe05u)) {
                pop_n(2);
                push_n(1);
            } else if (op == 0x7au) { // throw
                pop_n(1);
                continue;
            } else if (op == 0xdcu) { // endfinally
                require(d == 0, "non-empty stack at endfinally in SHA closure");
                continue;
            } else if (op == 0xddu || op == 0xdeu) { // leave
                seed(ins.target, 0);
                continue;
            } else {
                require(false, "unsupported IL opcode in SHA closure");
            }
            require(pc + 1 < n, "fallthrough past end of IL in SHA closure");
            seed(pc + 1, d);
        }
    }

    Graph(const Module& crypto_mod, const Module& core_mod, uint32_t declaration,
          const LinkedShaHash::Request& req)
        : crypto(crypto_mod), core(core_mod), request(req) {
        core_gc_alloc = find_core_service("System.GC", "AllocateUninitializedArray", 2, true);
        core_arg_null_throw = find_core_service("System.ArgumentNullException", "ThrowIfNull", 2, true);
        core_os_win_ver = find_core_service("System.OperatingSystem", "IsWindowsVersionAtLeast", 4, true);
        core_app_ctx_switch = find_core_service("System.AppContext", "TryGetSwitch", 2, true);
        core_res_get_string = find_core_service("System.Resources.ResourceManager", "GetString", 1, false);
        core_safe_handle_dispose = find_core_service("System.Runtime.InteropServices.SafeHandle", "Dispose", 0, false);
        require(core_gc_alloc && core_arg_null_throw && core_os_win_ver &&
                core_app_ctx_switch && core_res_get_string && core_safe_handle_dispose,
                "missing required System.Private.CoreLib service methods for SHA");

        // Locate FxResources.System.Security.Cryptography.SR TypeDef for neutral SR resource loading.
        for (uint32_t rid = 1; rid <= crypto.tables.count(2); ++rid) {
            const auto tn = type_def_name(crypto.tables, rid);
            if (tn.ns == "FxResources.System.Security.Cryptography" && tn.name == "SR") {
                sr_resource_type = 0x02000000u | rid;
                break;
            }
        }
        require(sr_resource_type != 0, "missing FxResources.System.Security.Cryptography.SR");

        enqueue(declaration);
        for (size_t cursor = 0; cursor < bodies.size(); ++cursor) {
            auto& body = bodies[cursor];
            if (body.complete) continue;
            const auto& m = *body.function.method;
            if ((m.flags & 0x2000u) != 0 && m.il_size == 0) {
                body.pinvoke = classify_pinvoke(m.token);
                body.complete = true;
                continue;
            }
            require(m.il_size > 0, "missing IL body in SHA closure");
            bytes += m.il_size;
            require(bytes <= kMaxBytes, "SHA IL byte limit exceeded");
            decode(crypto, body.function);
            decode_handlers(crypto, body.function);
            body.local_count = parse_local_count(crypto, m.local_signature);
            body.edges.resize(body.function.code.size());

            metadata::UserStringHeap user_strings(crypto.pe);
            for (size_t i = 0; i < body.function.code.size(); ++i) {
                const auto& ins = body.function.code[i];
                auto& edge = body.edges[i];
                const uint32_t op = ins.op;
                if (op == 0x28u || op == 0x6fu || op == 0x73u) {
                    if ((ins.operand >> 24) == 0x06u) {
                        const size_t child = enqueue(ins.operand);
                        edge.kind = EdgeKind::Body;
                        edge.child = child;
                        edge.arg_pop = bodies[child].param_count;
                        edge.has_result = bodies[child].has_return;
                    } else {
                        edge = classify_external_call(ins);
                    }
                } else if (op == 0x7bu || op == 0x7eu || op == 0x80u) {
                    edge.field = classify_field(ins.operand);
                } else if (op == 0x72u) {
                    literals.push_back(user_strings.read_with_control_flags(ins.operand, ins.il, 4096));
                    edge.literal_index = static_cast<uint32_t>(literals.size());
                } else if (op == 0xd0u) {
                    require(ins.operand == sr_resource_type, "unsupported ldtoken in SHA closure");
                    edge.token_value = ins.operand;
                } else if (op == 0xfe15u) {
                    require((ins.operand >> 24) == 0x1bu, "unsupported initobj target in SHA closure");
                    const auto sp = parse_type_spec(crypto, ins.operand & kMask);
                    const auto full = sp.base.full();
                    if (full == "System.ReadOnlySpan`1" && sp.first_elem == 0x05u) {
                        edge.token_value = 1;
                    } else if (full == "System.Runtime.InteropServices.Marshalling.SafeHandleMarshaller`1+ManagedToUnmanagedIn") {
                        edge.token_value = 2;
                    } else {
                        require(false, "unsupported initobj TypeSpec in SHA closure");
                    }
                }
            }
            verify_body(body);
            body.complete = true;
        }
    }
};

enum class BufKind : uint8_t {
    None,
    DummyNonNull,
    InputSpan,
    ManagedArray,
    CharScratch,
    Utf16String,
};

enum class Tag : uint8_t {
    Empty,
    Int,
    Native,
    String,
    ByteArray,
    SpanByte,
    RoSpanByte,
    BytePtr,
    SlotAddr,
    TypeHandle,
    TypeObj,
    ResMgr,
    ExceptionObj,
    Tuple2,
    ConcDict,
    SafeHandle,
    MarshallerOut,
    MarshallerIn,
    CharSpan,
    RoCharSpan,
    CharPtr,
    InterpHandler,
};

struct Val {
    Tag tag = Tag::Empty;
    BufKind buf = BufKind::None;
    bool writable = false;
    uint32_t id = 0;      // array id / input idx / slot idx / string id / handle idx / tuple idx / ex idx
    uint32_t offset = 0;  // element offset
    uint32_t count = 0;   // length
    uint64_t bits = 0;    // int32 / intptr / native integer

    static Val i32(uint32_t v) {
        Val x{};
        x.tag = Tag::Int;
        x.bits = v;
        return x;
    }
    static Val native(uint64_t v) {
        Val x{};
        x.tag = Tag::Native;
        x.bits = v;
        return x;
    }
    static Val str(uint32_t sid) {
        Val x{};
        x.tag = Tag::String;
        x.id = sid;
        return x;
    }
    static Val null_val() { return Val{}; }
    static Val slot_addr(uint32_t slot_id) {
        Val x{};
        x.tag = Tag::SlotAddr;
        x.id = slot_id;
        return x;
    }
    static Val empty_ro_span() {
        Val x{};
        x.tag = Tag::RoSpanByte;
        x.buf = BufKind::None;
        return x;
    }
};

struct ExceptionData {
    const char* type_name = "System.Exception";
    uint32_t message = 0;
    uint32_t param = 0;
    int32_t hresult = 0;
};

struct NativeHandle {
    void* raw = nullptr;
    bool is_hash = false;
    bool closed = false;
};

struct MarshallerOutState {
    void* raw = nullptr;
    bool is_hash = false;
    bool taken = false;
};

struct MarshallerInState {
    uint32_t handle_id = 0;
};

struct Tuple2Data {
    Val item1;
    Val item2;
};

struct DictEntry {
    std::u16string alg;
    int32_t flags = 0;
    Val value;
};

struct PendingLeave {
    size_t dest = 0;
    std::vector<size_t> finally_indices; // next to execute is at back()
};

struct ActiveException {
    bool active = false;
    LinkedShaHash::Failure failure{};
    size_t search_from = 0; // next handler index to inspect
};

struct Run {
    const Graph& graph;
    const std::vector<LinkedShaHash::Input>& inputs;
    Bytes& bytes;
    StringPool& strings;
    uint64_t& budget;
    const LinkedShaHash::Trace& trace;

    std::vector<Val> slots;
    std::vector<ExceptionData> exceptions;
    std::vector<NativeHandle> handles;
    std::vector<MarshallerOutState> marsh_out;
    std::vector<MarshallerInState> marsh_in;
    std::vector<Tuple2Data> tuples;
    std::vector<std::vector<DictEntry>> dicts;
    std::vector<std::vector<char16_t>> char_scratches;
    std::vector<std::u16string> interp_buffers;
    std::vector<uint32_t> literal_ids;

    // Type-initializer static state (scoped cleanly per invocation)
    bool bcrypt_cctor_done = false;
    bool cache_cctor_done = false;
    bool sr_cctor_done = false;
    int32_t pseudo_handles_supported = 0;
    Val cache_handles{};
    Val cache_other{};
    int32_t sr_using_resource_keys = 0;
    Val sr_resource_manager{};
    int32_t last_system_error = 0;
    int32_t last_pinvoke_error = 0;

    uint32_t active_method = 0;
    uint32_t active_il = 0;

    Run(const Graph& g, const std::vector<LinkedShaHash::Input>& in, Bytes& b, StringPool& s,
        uint64_t& bud, const LinkedShaHash::Trace& tr)
        : graph(g), inputs(in), bytes(b), strings(s), budget(bud), trace(tr),
          literal_ids(g.literals.size(), 0) {}

    ~Run() {
        close_all_handles();
    }

    void close_handle(NativeHandle& h) noexcept {
        if (h.closed || !h.raw) return;
        h.closed = true;
#ifdef _WIN32
        const auto& api = os_crypto();
        if (api.ok) {
            if (h.is_hash) {
                (void)api.destroy_hash(h.raw);
            } else {
                (void)api.close_alg(h.raw, 0);
            }
        }
#endif
        h.raw = nullptr;
    }

    void close_all_handles() noexcept {
        // Close hash handles before algorithm handles.
        for (auto& h : handles) {
            if (h.is_hash) close_handle(h);
        }
        for (auto& h : handles) {
            if (!h.is_hash) close_handle(h);
        }
    }

    [[noreturn]] void fail(int32_t status, const char* reason) const {
        throw ir::Error{status, active_method, active_il, reason, &graph.crypto.image};
    }

    void check(bool ok, const char* reason) const {
        if (!ok) fail(3, reason);
    }

    uint32_t alloc_slot(Val init = {}) {
        const auto id = static_cast<uint32_t>(slots.size());
        slots.push_back(init);
        return id;
    }

    uint32_t literal_string(uint32_t one_based) {
        check(one_based >= 1 && one_based <= literal_ids.size(), "literal index out of range");
        auto& cached = literal_ids[one_based - 1];
        if (!cached) cached = strings.create(graph.literals[one_based - 1]);
        return cached;
    }

    void read_byte_buf(const Val& ptr, uint32_t len, std::vector<uint8_t>& out) const {
        out.resize(len);
        if (len == 0) return;
        if (ptr.buf == BufKind::InputSpan) {
            check(ptr.id < inputs.size(), "input span index out of range");
            const auto& in = inputs[ptr.id];
            check(ptr.offset <= in.count && len <= in.count - ptr.offset, "input span read out of range");
            in.read_bytes(ptr.offset, out.data(), len);
            return;
        }
        if (ptr.buf == BufKind::ManagedArray) {
            check(ptr.id != 0, "null managed byte array read");
            const uint32_t sz = bytes.size(ptr.id);
            check(ptr.offset <= sz && len <= sz - ptr.offset, "managed byte array read out of range");
            for (uint32_t i = 0; i < len; ++i) {
                out[i] = bytes.read(ptr.id, ptr.offset + i);
            }
            return;
        }
        fail(3, "invalid byte buffer for CNG read");
    }

    void write_byte_buf(const Val& ptr, const uint8_t* data, uint32_t len) const {
        if (len == 0) return;
        if (ptr.buf == BufKind::InputSpan) {
            check(ptr.id < inputs.size() && ptr.writable, "destination span not writable");
            const auto& in = inputs[ptr.id];
            check(in.writable && ptr.offset <= in.count && len <= in.count - ptr.offset,
                  "destination span write out of range");
            in.write_bytes(ptr.offset, data, len);
            return;
        }
        if (ptr.buf == BufKind::ManagedArray) {
            check(ptr.id != 0 && ptr.writable, "destination array not writable");
            const uint32_t sz = bytes.size(ptr.id);
            check(ptr.offset <= sz && len <= sz - ptr.offset, "destination array write out of range");
            for (uint32_t i = 0; i < len; ++i) {
                bytes.write(ptr.id, ptr.offset + i, data[i]);
            }
            return;
        }
        fail(3, "invalid byte buffer for CNG write");
    }

    std::wstring utf16_to_wide(const Val& ptr) const {
        if (ptr.tag == Tag::Empty || ptr.buf == BufKind::None) return {};
        check(ptr.buf == BufKind::Utf16String && ptr.id != 0, "invalid UTF-16 marshalled string pointer");
        const auto& text = strings.text(ptr.id);
        std::wstring w;
        w.reserve(text.size());
        for (const char16_t ch : text) w.push_back(static_cast<wchar_t>(ch));
        return w;
    }

    void ensure_cctor(size_t cctor_plus_one, bool& flag, const Method& caller, const Instruction& site,
                      uint32_t depth) {
        if (flag || !cctor_plus_one) return;
        flag = true;
        const auto& cbody = graph.bodies[cctor_plus_one - 1];
        const auto& callee = *cbody.function.method;
        if (trace) trace(graph.crypto.image, caller, site, callee, "enter");
        try {
            (void)run(cbody, {}, depth);
        } catch (...) {
            if (trace) trace(graph.crypto.image, caller, site, callee, "unwind");
            throw;
        }
        if (trace) trace(graph.crypto.image, caller, site, callee, "return");
    }

    LinkedShaHash::Failure make_failure(const Method& method, const Instruction& ins,
                                        const ExceptionData& ex) const {
        LinkedShaHash::Failure f{};
        f.status = 6;
        f.token = method.token;
        f.il_offset = ins.il;
        f.reason = ex.type_name ? ex.type_name : "System.Exception";
        f.image = &graph.crypto.image;
        f.parameter = ex.param;
        f.message = ex.message;
        f.hresult = ex.hresult;
        return f;
    }

    Val execute_pinvoke(const Body& pbody, const Method& caller, const Instruction& site,
                        const std::vector<Val>& args) {
        const auto& callee = *pbody.function.method;
        if (trace) trace(graph.crypto.image, caller, site, callee, "service");
#ifdef _WIN32
        const auto& api = os_crypto();
        switch (pbody.pinvoke) {
        case PInvokeKind::BCryptHash: {
            check(api.ok, "unavailable bcrypt.dll CNG API");
            check(args.size() == 7, "invalid BCryptHash arity");
            void* alg = reinterpret_cast<void*>(static_cast<uintptr_t>(args[0].bits));
            const uint32_t cb_secret = static_cast<uint32_t>(args[2].bits);
            const uint32_t cb_input = static_cast<uint32_t>(args[4].bits);
            const uint32_t cb_output = static_cast<uint32_t>(args[6].bits);
            check(cb_secret <= 4096u && cb_output <= 1024u, "CNG BCryptHash size out of bounds");
            std::vector<uint8_t> secret_buf;
            if (cb_secret) read_byte_buf(args[1], cb_secret, secret_buf);
            std::vector<uint8_t> input_buf;
            if (cb_input) read_byte_buf(args[3], cb_input, input_buf);
            std::vector<uint8_t> output_buf(cb_output, 0);
            uint8_t dummy = 0;
            uint8_t* p_secret = cb_secret ? secret_buf.data() : nullptr;
            uint8_t* p_input = cb_input ? input_buf.data() : &dummy;
            uint8_t* p_output = cb_output ? output_buf.data() : &dummy;
            const LONG nt = api.hash(alg, p_secret, cb_secret, p_input, cb_input, p_output, cb_output);
            if (nt == 0 && cb_output) {
                write_byte_buf(args[5], output_buf.data(), cb_output);
            }
            return Val::i32(static_cast<uint32_t>(nt));
        }
        case PInvokeKind::BCryptOpenAlgorithmProvider: {
            check(api.ok, "unavailable bcrypt.dll CNG API");
            check(args.size() == 4, "invalid BCryptOpenAlgorithmProvider arity");
            check(args[0].tag == Tag::SlotAddr && args[0].id < slots.size(), "invalid phAlgorithm slot");
            const std::wstring alg_id = utf16_to_wide(args[1]);
            const bool has_impl = (args[2].tag != Tag::Empty && args[2].buf == BufKind::Utf16String && args[2].id != 0);
            const std::wstring impl_id = has_impl ? utf16_to_wide(args[2]) : std::wstring{};
            const ULONG flags = static_cast<ULONG>(args[3].bits);
            void* raw = nullptr;
            const LONG nt = api.open_alg(&raw, alg_id.c_str(), has_impl ? impl_id.c_str() : nullptr, flags);
            slots[args[0].id] = Val::native(reinterpret_cast<uintptr_t>(raw));
            return Val::i32(static_cast<uint32_t>(nt));
        }
        case PInvokeKind::BCryptGetProperty: {
            check(api.ok, "unavailable bcrypt.dll CNG API");
            check(args.size() == 6, "invalid BCryptGetProperty arity");
            void* hobj = reinterpret_cast<void*>(static_cast<uintptr_t>(args[0].bits));
            const std::wstring prop = utf16_to_wide(args[1]);
            const ULONG cb_out = static_cast<ULONG>(args[3].bits);
            const ULONG flags = static_cast<ULONG>(args[5].bits);
            check(args[2].tag == Tag::SlotAddr && args[2].id < slots.size() && cb_out == 4u,
                  "unsupported BCryptGetProperty output buffer");
            check(args[4].tag == Tag::SlotAddr && args[4].id < slots.size(), "invalid pcbResult slot");
            uint32_t dword_val = 0;
            ULONG cb_res = 0;
            const LONG nt = api.get_prop(hobj, prop.c_str(), reinterpret_cast<uint8_t*>(&dword_val),
                                         4u, &cb_res, flags);
            slots[args[2].id] = Val::i32(dword_val);
            slots[args[4].id] = Val::i32(static_cast<uint32_t>(cb_res));
            return Val::i32(static_cast<uint32_t>(nt));
        }
        case PInvokeKind::BCryptCreateHash: {
            check(api.ok, "unavailable bcrypt.dll CNG API");
            check(args.size() == 7, "invalid BCryptCreateHash arity");
            void* halg = reinterpret_cast<void*>(static_cast<uintptr_t>(args[0].bits));
            check(args[1].tag == Tag::SlotAddr && args[1].id < slots.size(), "invalid phHash slot");
            const ULONG cb_secret = static_cast<ULONG>(args[5].bits);
            const ULONG flags = static_cast<ULONG>(args[6].bits);
            check(cb_secret <= 4096u, "BCryptCreateHash secret size out of bounds");
            std::vector<uint8_t> secret_buf;
            if (cb_secret) read_byte_buf(args[4], cb_secret, secret_buf);
            void* hhash = nullptr;
            const LONG nt = api.create_hash(halg, &hhash, nullptr, 0,
                                            cb_secret ? secret_buf.data() : nullptr, cb_secret, flags);
            slots[args[1].id] = Val::native(reinterpret_cast<uintptr_t>(hhash));
            return Val::i32(static_cast<uint32_t>(nt));
        }
        case PInvokeKind::BCryptHashData: {
            check(api.ok, "unavailable bcrypt.dll CNG API");
            check(args.size() == 4, "invalid BCryptHashData arity");
            void* hhash = reinterpret_cast<void*>(static_cast<uintptr_t>(args[0].bits));
            const ULONG cb_in = static_cast<ULONG>(args[2].bits);
            const ULONG flags = static_cast<ULONG>(args[3].bits);
            std::vector<uint8_t> in_buf;
            if (cb_in) read_byte_buf(args[1], cb_in, in_buf);
            uint8_t dummy = 0;
            const LONG nt = api.hash_data(hhash, cb_in ? in_buf.data() : &dummy, cb_in, flags);
            return Val::i32(static_cast<uint32_t>(nt));
        }
        case PInvokeKind::BCryptFinishHash: {
            check(api.ok, "unavailable bcrypt.dll CNG API");
            check(args.size() == 4, "invalid BCryptFinishHash arity");
            void* hhash = reinterpret_cast<void*>(static_cast<uintptr_t>(args[0].bits));
            const ULONG cb_out = static_cast<ULONG>(args[2].bits);
            const ULONG flags = static_cast<ULONG>(args[3].bits);
            check(cb_out <= 1024u, "BCryptFinishHash output size out of bounds");
            std::vector<uint8_t> out_buf(cb_out, 0);
            uint8_t dummy = 0;
            const LONG nt = api.finish_hash(hhash, cb_out ? out_buf.data() : &dummy, cb_out, flags);
            if (nt == 0 && cb_out) write_byte_buf(args[1], out_buf.data(), cb_out);
            return Val::i32(static_cast<uint32_t>(nt));
        }
        case PInvokeKind::FormatMessageW: {
            check(args.size() == 7, "invalid FormatMessageW arity");
            const DWORD dw_flags = static_cast<DWORD>(args[0].bits);
            const DWORD msg_id = static_cast<DWORD>(args[2].bits);
            const DWORD lang_id = static_cast<DWORD>(args[3].bits);
            const DWORD n_size = static_cast<DWORD>(args[5].bits);
            // Support direct stack char buffer mode (not FORMAT_MESSAGE_ALLOCATE_BUFFER) safely.
            if ((dw_flags & 0x00000100u) == 0 && args[4].buf == BufKind::CharScratch &&
                args[4].id < char_scratches.size()) {
                auto& scratch = char_scratches[args[4].id];
                const DWORD cap = std::min<DWORD>(n_size, static_cast<DWORD>(scratch.size()));
                std::vector<wchar_t> wbuf(cap ? cap : 1u, 0);
                const DWORD got = ::FormatMessageW(dw_flags, nullptr, msg_id, lang_id,
                                                   wbuf.data(), cap, nullptr);
                last_system_error = static_cast<int32_t>(::GetLastError());
                for (DWORD i = 0; i < got && i < scratch.size(); ++i) {
                    scratch[i] = static_cast<char16_t>(wbuf[i]);
                }
                return Val::i32(static_cast<uint32_t>(got));
            }
            last_system_error = 87; // ERROR_INVALID_PARAMETER -> triggers clean "Unknown error (0x...)" fallback
            return Val::i32(0);
        }
        default:
            fail(5, "unsupported CNG P/Invoke");
        }
#else
        (void)args;
        fail(5, "CNG bcrypt.dll is only available on Windows");
#endif
    }

    Val execute_external(const Body& node, const Instruction& ins, const Edge& edge,
                         std::vector<Val>& stack, ActiveException& pending_ex) {
        const auto& method = *node.function.method;
        const auto pop = [&]() {
            check(!stack.empty(), "SHA external call stack underflow");
            Val v = stack.back();
            stack.pop_back();
            return v;
        };
        const auto core_service = [&]() {
            if (trace && edge.core_callee) {
                trace(graph.core.image, method, ins, *edge.core_callee, "service");
            }
        };

        switch (edge.kind) {
        case EdgeKind::ArgNullThrowIfNull: {
            const auto param_name = pop();
            const auto arg = pop();
            core_service();
            if (arg.tag == Tag::Empty || (arg.tag == Tag::ByteArray && arg.id == 0)) {
                ExceptionData ex{};
                ex.type_name = "System.ArgumentNullException";
                ex.param = (param_name.tag == Tag::String) ? param_name.id : 0;
                pending_ex.active = true;
                pending_ex.failure = make_failure(method, ins, ex);
                pending_ex.search_from = 0;
                if (trace) trace(graph.crypto.image, method, ins, method, "throw");
            }
            return {};
        }
        case EdgeKind::GcAllocUninitializedBytes: {
            const auto pinned = pop();
            const auto len_val = pop();
            (void)pinned;
            const auto len = static_cast<int32_t>(len_val.bits);
            check(len >= 0 && len <= 1024 * 1024, "invalid GC.AllocateUninitializedArray<byte> length");
            core_service();
            const uint32_t arr_id = bytes.create(len);
            Val r{};
            r.tag = Tag::ByteArray;
            r.buf = BufKind::ManagedArray;
            r.writable = true;
            r.id = arr_id;
            r.count = static_cast<uint32_t>(len);
            return r;
        }
        case EdgeKind::MemoryExtAsSpanBytes: {
            const auto arr = pop();
            if (arr.tag == Tag::Empty || arr.id == 0) {
                Val r{};
                r.tag = Tag::SpanByte;
                r.writable = true;
                return r;
            }
            check(arr.tag == Tag::ByteArray, "MemoryExtensions.AsSpan expected byte[]");
            Val r{};
            r.tag = Tag::SpanByte;
            r.buf = BufKind::ManagedArray;
            r.writable = true;
            r.id = arr.id;
            r.offset = 0;
            r.count = bytes.size(arr.id);
            return r;
        }
        case EdgeKind::RoSpanByteCtorArray: {
            const auto arr = pop();
            if (arr.tag == Tag::Empty || arr.id == 0) return Val::empty_ro_span();
            check(arr.tag == Tag::ByteArray, "ReadOnlySpan<byte>.ctor expected byte[]");
            Val r{};
            r.tag = Tag::RoSpanByte;
            r.buf = BufKind::ManagedArray;
            r.writable = false;
            r.id = arr.id;
            r.offset = 0;
            r.count = bytes.size(arr.id);
            return r;
        }
        case EdgeKind::SpanByteLength:
        case EdgeKind::RoSpanByteLength: {
            const auto recv = pop();
            const Val& sp = (recv.tag == Tag::SlotAddr) ? (check(recv.id < slots.size(), "bad span addr"), slots[recv.id]) : recv;
            if (sp.tag == Tag::Empty) return Val::i32(0);
            check(sp.tag == Tag::SpanByte || sp.tag == Tag::RoSpanByte, "get_Length expected byte span");
            return Val::i32(sp.count);
        }
        case EdgeKind::MemMarshalGetRefRoByte:
        case EdgeKind::MemMarshalGetRefByte:
        case EdgeKind::RoSpanMarshGetPinRef:
        case EdgeKind::SpanMarshGetPinRef: {
            const auto sp = pop();
            Val ptr{};
            ptr.tag = Tag::BytePtr;
            if (sp.tag == Tag::Empty || sp.buf == BufKind::None || sp.count == 0) {
                ptr.buf = BufKind::None;
            } else {
                ptr.buf = sp.buf;
                ptr.writable = sp.writable;
                ptr.id = sp.id;
                ptr.offset = sp.offset;
                ptr.count = sp.count;
            }
            return ptr;
        }
        case EdgeKind::UnsafeAsRefByte: {
            (void)pop();
            Val ptr{};
            ptr.tag = Tag::BytePtr;
            ptr.buf = BufKind::DummyNonNull;
            ptr.writable = true;
            return ptr;
        }
        case EdgeKind::StringOpEquality: {
            const auto b = pop();
            const auto a = pop();
            const uint32_t aid = (a.tag == Tag::String) ? a.id : 0;
            const uint32_t bid = (b.tag == Tag::String) ? b.id : 0;
            if (aid == bid) return Val::i32(1);
            if (!aid || !bid) return Val::i32(0);
            const auto& sa = strings.text(aid);
            const auto& sb = strings.text(bid);
            return Val::i32(sa == sb ? 1u : 0u);
        }
        case EdgeKind::ArgExCtorMsgParam: {
            const auto param = pop();
            const auto msg = pop();
            ExceptionData ex{};
            ex.type_name = "System.ArgumentException";
            ex.message = (msg.tag == Tag::String) ? msg.id : 0;
            ex.param = (param.tag == Tag::String) ? param.id : 0;
            const auto id = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back(ex);
            Val r{};
            r.tag = Tag::ExceptionObj;
            r.id = id;
            return r;
        }
        case EdgeKind::CryptoExCtor0: {
            ExceptionData ex{};
            ex.type_name = "System.Security.Cryptography.CryptographicException";
            const auto id = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back(ex);
            Val r{};
            r.tag = Tag::ExceptionObj;
            r.id = id;
            return r;
        }
        case EdgeKind::CryptoExCtorMsg: {
            const auto msg = pop();
            ExceptionData ex{};
            ex.type_name = "System.Security.Cryptography.CryptographicException";
            ex.message = (msg.tag == Tag::String) ? msg.id : 0;
            const auto id = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back(ex);
            Val r{};
            r.tag = Tag::ExceptionObj;
            r.id = id;
            return r;
        }
        case EdgeKind::ExSetHResult: {
            const auto hr = pop();
            const auto ex_val = pop();
            check(ex_val.tag == Tag::ExceptionObj && ex_val.id < exceptions.size(), "invalid exception for set_HResult");
            exceptions[ex_val.id].hresult = static_cast<int32_t>(hr.bits);
            return {};
        }
        case EdgeKind::TypeGetTypeFromHandle: {
            const auto h = pop();
            check(h.tag == Tag::TypeHandle, "GetTypeFromHandle expected RuntimeTypeHandle");
            Val r{};
            r.tag = Tag::TypeObj;
            r.id = h.id;
            return r;
        }
        case EdgeKind::ResMgrCtor: {
            const auto t = pop();
            check(t.tag == Tag::TypeObj && t.id == graph.sr_resource_type, "ResourceManager.ctor expected SR type");
            Val r{};
            r.tag = Tag::ResMgr;
            r.id = t.id;
            return r;
        }
        case EdgeKind::ResMgrGetString: {
            const auto key = pop();
            const auto mgr = pop();
            check(mgr.tag == Tag::ResMgr && mgr.id == graph.sr_resource_type, "invalid ResourceManager receiver");
            check(key.tag == Tag::String && key.id != 0, "invalid ResourceManager.GetString key");
            core_service();
            try {
                const auto& key_text = strings.text(key.id);
                const auto value = linked_resource(graph.crypto, mgr.id, key_text);
                return Val::str(strings.create(value));
            } catch (const StorageError& err) {
                if (err.status == 6 && std::string_view(err.reason) == "System.Resources.MissingManifestResourceException") {
                    ExceptionData ex{};
                    ex.type_name = "System.Resources.MissingManifestResourceException";
                    pending_ex.active = true;
                    pending_ex.failure = make_failure(method, ins, ex);
                    pending_ex.search_from = 0;
                    if (trace) trace(graph.crypto.image, method, ins, method, "throw");
                    return {};
                }
                fail(err.status, err.reason);
            }
        }
        case EdgeKind::OsIsWindowsVersionAtLeast: {
            const auto rev = static_cast<int32_t>(pop().bits);
            const auto bld = static_cast<int32_t>(pop().bits);
            const auto min = static_cast<int32_t>(pop().bits);
            const auto maj = static_cast<int32_t>(pop().bits);
            core_service();
            return Val::i32(os_is_windows_version_at_least(maj, min, bld, rev) ? 1u : 0u);
        }
        case EdgeKind::AppCtxTryGetSwitch: {
            const auto out_flag = pop();
            const auto name = pop();
            (void)name;
            check(out_flag.tag == Tag::SlotAddr && out_flag.id < slots.size(), "invalid AppContext.TryGetSwitch out");
            core_service();
            slots[out_flag.id] = Val::i32(0);
            return Val::i32(0);
        }
        case EdgeKind::ValueTuple2Ctor: {
            const auto i2 = pop();
            const auto i1 = pop();
            if (ins.op == 0x28u) { // call .ctor on address
                const auto addr = pop();
                check(addr.tag == Tag::SlotAddr && addr.id < slots.size(), "invalid ValueTuple.ctor target");
                const auto tid = static_cast<uint32_t>(tuples.size());
                tuples.push_back({i1, i2});
                Val tv{};
                tv.tag = Tag::Tuple2;
                tv.id = tid;
                slots[addr.id] = tv;
                return {};
            }
            const auto tid = static_cast<uint32_t>(tuples.size());
            tuples.push_back({i1, i2});
            Val tv{};
            tv.tag = Tag::Tuple2;
            tv.id = tid;
            return tv;
        }
        case EdgeKind::ConcDictCtor: {
            const auto did = static_cast<uint32_t>(dicts.size());
            dicts.emplace_back();
            Val r{};
            r.tag = Tag::ConcDict;
            r.id = did;
            return r;
        }
        case EdgeKind::ConcDictTryGetValue: {
            const auto out_val = pop();
            const auto key = pop();
            const auto dict = pop();
            check(dict.tag == Tag::ConcDict && dict.id < dicts.size(), "invalid ConcurrentDictionary receiver");
            check(key.tag == Tag::Tuple2 && key.id < tuples.size(), "invalid ConcurrentDictionary key");
            check(out_val.tag == Tag::SlotAddr && out_val.id < slots.size(), "invalid TryGetValue out");
            const auto& kt = tuples[key.id];
            const std::u16string alg = (kt.item1.tag == Tag::String && kt.item1.id) ? strings.text(kt.item1.id) : std::u16string{};
            const auto flags = static_cast<int32_t>(kt.item2.bits);
            for (const auto& entry : dicts[dict.id]) {
                if (entry.alg == alg && entry.flags == flags) {
                    slots[out_val.id] = entry.value;
                    return Val::i32(1);
                }
            }
            slots[out_val.id] = {};
            return Val::i32(0);
        }
        case EdgeKind::ConcDictTryAdd: {
            const auto val = pop();
            const auto key = pop();
            const auto dict = pop();
            check(dict.tag == Tag::ConcDict && dict.id < dicts.size(), "invalid ConcurrentDictionary receiver");
            check(key.tag == Tag::Tuple2 && key.id < tuples.size(), "invalid ConcurrentDictionary key");
            const auto& kt = tuples[key.id];
            const std::u16string alg = (kt.item1.tag == Tag::String && kt.item1.id) ? strings.text(kt.item1.id) : std::u16string{};
            const auto flags = static_cast<int32_t>(kt.item2.bits);
            for (const auto& entry : dicts[dict.id]) {
                if (entry.alg == alg && entry.flags == flags) return Val::i32(0);
            }
            dicts[dict.id].push_back({alg, flags, val});
            return Val::i32(1);
        }
        case EdgeKind::SafeHandleDispose: {
            const auto sh = pop();
            core_service();
            if (sh.tag == Tag::SafeHandle && sh.id < handles.size()) {
                close_handle(handles[sh.id]);
            }
            return {};
        }
        case EdgeKind::ShOutCtor: {
            const auto addr = pop();
            check(addr.tag == Tag::SlotAddr && addr.id < slots.size(), "invalid ManagedToUnmanagedOut.ctor");
            const auto mid = static_cast<uint32_t>(marsh_out.size());
            marsh_out.push_back({nullptr, edge.extra != 0, false});
            Val mv{};
            mv.tag = Tag::MarshallerOut;
            mv.id = mid;
            slots[addr.id] = mv;
            return {};
        }
        case EdgeKind::ShOutFromUnmanaged: {
            const auto raw = pop();
            const auto addr = pop();
            check(addr.tag == Tag::SlotAddr && addr.id < slots.size(), "invalid FromUnmanaged receiver");
            const auto& mv = slots[addr.id];
            check(mv.tag == Tag::MarshallerOut && mv.id < marsh_out.size(), "invalid ManagedToUnmanagedOut slot");
            marsh_out[mv.id].raw = reinterpret_cast<void*>(static_cast<uintptr_t>(raw.bits));
            return {};
        }
        case EdgeKind::ShOutToManaged: {
            const auto addr = pop();
            check(addr.tag == Tag::SlotAddr && addr.id < slots.size(), "invalid ToManaged receiver");
            const auto& mv = slots[addr.id];
            check(mv.tag == Tag::MarshallerOut && mv.id < marsh_out.size(), "invalid ManagedToUnmanagedOut slot");
            auto& st = marsh_out[mv.id];
            st.taken = true;
            const auto hid = static_cast<uint32_t>(handles.size());
            handles.push_back({st.raw, st.is_hash, st.raw == nullptr});
            Val sh{};
            sh.tag = Tag::SafeHandle;
            sh.id = hid;
            return sh;
        }
        case EdgeKind::ShOutFree: {
            const auto addr = pop();
            check(addr.tag == Tag::SlotAddr && addr.id < slots.size(), "invalid ManagedToUnmanagedOut.Free");
            const auto& mv = slots[addr.id];
            if (mv.tag == Tag::MarshallerOut && mv.id < marsh_out.size()) {
                auto& st = marsh_out[mv.id];
                if (!st.taken && st.raw) {
                    NativeHandle tmp{st.raw, st.is_hash, false};
                    close_handle(tmp);
                    st.raw = nullptr;
                }
            }
            return {};
        }
        case EdgeKind::ShInFromManaged: {
            const auto sh = pop();
            const auto addr = pop();
            check(addr.tag == Tag::SlotAddr && addr.id < slots.size(), "invalid FromManaged receiver");
            check(sh.tag == Tag::SafeHandle && sh.id < handles.size(), "invalid SafeHandle in FromManaged");
            const auto mid = static_cast<uint32_t>(marsh_in.size());
            marsh_in.push_back({sh.id});
            Val mv{};
            mv.tag = Tag::MarshallerIn;
            mv.id = mid;
            slots[addr.id] = mv;
            return {};
        }
        case EdgeKind::ShInToUnmanaged: {
            const auto addr = pop();
            check(addr.tag == Tag::SlotAddr && addr.id < slots.size(), "invalid ToUnmanaged receiver");
            const auto& mv = slots[addr.id];
            check(mv.tag == Tag::MarshallerIn && mv.id < marsh_in.size(), "invalid ManagedToUnmanagedIn slot");
            const auto hid = marsh_in[mv.id].handle_id;
            check(hid < handles.size() && !handles[hid].closed, "closed SafeHandle in ToUnmanaged");
            return Val::native(reinterpret_cast<uintptr_t>(handles[hid].raw));
        }
        case EdgeKind::ShInFree: {
            (void)pop();
            return {};
        }
        case EdgeKind::Utf16GetPinnableRef: {
            const auto s = pop();
            Val ptr{};
            ptr.tag = Tag::CharPtr;
            if (s.tag == Tag::String && s.id != 0) {
                ptr.buf = BufKind::Utf16String;
                ptr.id = s.id;
            }
            return ptr;
        }
        case EdgeKind::SpanCharCtorPtrLen:
        case EdgeKind::RoSpanCharCtorPtrLen: {
            const auto len = static_cast<uint32_t>(pop().bits);
            const auto ptr = pop();
            Val r{};
            r.tag = (edge.kind == EdgeKind::SpanCharCtorPtrLen) ? Tag::CharSpan : Tag::RoCharSpan;
            r.buf = ptr.buf;
            r.id = ptr.id;
            r.offset = ptr.offset;
            r.count = len;
            return r;
        }
        case EdgeKind::SpanCharGetPinRef: {
            const auto recv = pop();
            const Val& sp = (recv.tag == Tag::SlotAddr) ? slots[recv.id] : recv;
            Val ptr{};
            ptr.tag = Tag::CharPtr;
            ptr.buf = sp.buf;
            ptr.id = sp.id;
            ptr.offset = sp.offset;
            ptr.count = sp.count;
            return ptr;
        }
        case EdgeKind::SpanCharLength:
        case EdgeKind::RoSpanCharLength: {
            const auto recv = pop();
            const Val& sp = (recv.tag == Tag::SlotAddr) ? slots[recv.id] : recv;
            return Val::i32(sp.count);
        }
        case EdgeKind::SpanCharSlice:
        case EdgeKind::RoSpanCharSlice: {
            const auto len = static_cast<uint32_t>(pop().bits);
            const auto start = static_cast<uint32_t>(pop().bits);
            const auto recv = pop();
            const Val& sp = (recv.tag == Tag::SlotAddr) ? slots[recv.id] : recv;
            check(start <= sp.count && len <= sp.count - start, "char span slice out of range");
            Val r = sp;
            r.offset += start;
            r.count = len;
            return r;
        }
        case EdgeKind::SpanCharToRoSpan: {
            Val r = pop();
            r.tag = Tag::RoCharSpan;
            return r;
        }
        case EdgeKind::RoSpanCharGetItem: {
            const auto idx = static_cast<uint32_t>(pop().bits);
            const auto recv = pop();
            const Val& sp = (recv.tag == Tag::SlotAddr) ? slots[recv.id] : recv;
            check(idx < sp.count, "char span index out of range");
            Val ptr{};
            ptr.tag = Tag::CharPtr;
            ptr.buf = sp.buf;
            ptr.id = sp.id;
            ptr.offset = sp.offset + idx;
            ptr.count = 1;
            return ptr;
        }
        case EdgeKind::RoSpanCharToString: {
            const auto recv = pop();
            const Val& sp = (recv.tag == Tag::SlotAddr) ? slots[recv.id] : recv;
            if (!sp.count || sp.buf != BufKind::CharScratch || sp.id >= char_scratches.size()) {
                return Val::str(strings.create(u""));
            }
            const auto& buf = char_scratches[sp.id];
            check(sp.offset <= buf.size() && sp.count <= buf.size() - sp.offset, "char span ToString bounds");
            return Val::str(strings.create(std::u16string(buf.data() + sp.offset, sp.count)));
        }
        case EdgeKind::MarshalSetLastSystemError:
            last_system_error = static_cast<int32_t>(pop().bits);
            return {};
        case EdgeKind::MarshalGetLastSystemError:
            return Val::i32(static_cast<uint32_t>(last_system_error));
        case EdgeKind::MarshalSetLastPInvokeError:
            last_pinvoke_error = static_cast<int32_t>(pop().bits);
            return {};
        case EdgeKind::MarshalGetLastWin32Error:
            return Val::i32(static_cast<uint32_t>(last_pinvoke_error));
        case EdgeKind::MarshalFreeHGlobal:
            (void)pop();
            return {};
        case EdgeKind::InterpCtor: {
            (void)pop();
            (void)pop();
            const auto addr = pop();
            check(addr.tag == Tag::SlotAddr && addr.id < slots.size(), "invalid InterpHandler.ctor");
            const auto iid = static_cast<uint32_t>(interp_buffers.size());
            interp_buffers.emplace_back();
            Val iv{};
            iv.tag = Tag::InterpHandler;
            iv.id = iid;
            slots[addr.id] = iv;
            return {};
        }
        case EdgeKind::InterpAppendLiteral: {
            const auto lit = pop();
            const auto addr = pop();
            check(addr.tag == Tag::SlotAddr && addr.id < slots.size(), "invalid AppendLiteral target");
            const auto& iv = slots[addr.id];
            check(iv.tag == Tag::InterpHandler && iv.id < interp_buffers.size(), "invalid InterpHandler");
            if (lit.tag == Tag::String && lit.id) {
                const auto& txt = strings.text(lit.id);
                interp_buffers[iv.id].append(txt);
            }
            return {};
        }
        case EdgeKind::InterpAppendFormattedInt: {
            const auto fmt = pop();
            const auto num = static_cast<uint32_t>(pop().bits);
            const auto addr = pop();
            (void)fmt;
            check(addr.tag == Tag::SlotAddr && addr.id < slots.size(), "invalid AppendFormatted target");
            const auto& iv = slots[addr.id];
            check(iv.tag == Tag::InterpHandler && iv.id < interp_buffers.size(), "invalid InterpHandler");
            static constexpr char16_t kHex[] = u"0123456789abcdef";
            std::u16string hex;
            uint32_t v = num;
            do {
                hex.push_back(kHex[v & 0xfu]);
                v >>= 4;
            } while (v);
            std::reverse(hex.begin(), hex.end());
            interp_buffers[iv.id].append(hex);
            return {};
        }
        case EdgeKind::InterpToStringAndClear: {
            const auto addr = pop();
            check(addr.tag == Tag::SlotAddr && addr.id < slots.size(), "invalid ToStringAndClear target");
            const auto& iv = slots[addr.id];
            check(iv.tag == Tag::InterpHandler && iv.id < interp_buffers.size(), "invalid InterpHandler");
            const auto id = strings.create(interp_buffers[iv.id]);
            interp_buffers[iv.id].clear();
            return Val::str(id);
        }
        default:
            fail(5, "unsupported external edge in SHA runtime");
        }
    }

    Val run(const Body& body, const std::vector<Val>& incoming_args, uint32_t depth) {
        if (depth == 0) fail(7, "linked sha hash recursion depth limit");
        const auto& method = *body.function.method;
        const auto& code = body.function.code;
        const auto& handlers = body.function.handlers;
        check(incoming_args.size() == body.param_count, "mismatched SHA frame arity");

        const uint32_t arg_base = static_cast<uint32_t>(slots.size());
        for (const auto& a : incoming_args) slots.push_back(a);
        const uint32_t loc_base = static_cast<uint32_t>(slots.size());
        for (uint32_t i = 0; i < body.local_count; ++i) slots.push_back({});

        std::vector<Val> stack;
        stack.reserve(16);
        std::vector<PendingLeave> leaves;
        ActiveException active_ex{};

        const auto pop = [&]() {
            check(!stack.empty(), "SHA IL stack underflow");
            Val v = stack.back();
            stack.pop_back();
            return v;
        };

        auto dispatch_exception = [&](size_t fault_pc, size_t start_idx) -> size_t {
            for (size_t hi = start_idx; hi < handlers.size(); ++hi) {
                const auto& h = handlers[hi];
                if (fault_pc < h.begin || fault_pc >= h.end) continue;
                if (h.catch_type == 0) {
                    active_ex.search_from = hi + 1;
                    stack.clear();
                    return h.handler;
                }
                // Catch handler (System.Resources.MissingManifestResourceException in SR.GetResourceString)
                const std::string_view reason = active_ex.failure.reason ? active_ex.failure.reason : "";
                if (reason == "System.Resources.MissingManifestResourceException") {
                    active_ex.active = false;
                    stack.clear();
                    ExceptionData ex{};
                    ex.type_name = active_ex.failure.reason;
                    const auto eid = static_cast<uint32_t>(exceptions.size());
                    exceptions.push_back(ex);
                    Val ev{};
                    ev.tag = Tag::ExceptionObj;
                    ev.id = eid;
                    stack.push_back(ev);
                    return h.handler;
                }
            }
            throw active_ex.failure;
        };

        size_t pc = 0;
        size_t ex_origin_pc = 0;
        while (pc < code.size()) {
            if (!budget) fail(7, "linked sha hash fuel limit");
            --budget;
            const auto& ins = code[pc];
            active_method = method.token;
            active_il = ins.il;
            if (trace) trace(graph.crypto.image, method, ins, method, nullptr);
            const auto& edge = body.edges[pc];
            const uint32_t op = ins.op;

            if (op == 0x00u) {
                ++pc;
            } else if (op >= 0x02u && op <= 0x05u) {
                stack.push_back(slots[arg_base + (op - 0x02u)]);
                ++pc;
            } else if (op == 0x0eu || op == 0xfe09u) {
                stack.push_back(slots[arg_base + ins.operand]);
                ++pc;
            } else if (op == 0x0fu || op == 0xfe0au) {
                stack.push_back(Val::slot_addr(arg_base + ins.operand));
                ++pc;
            } else if (op == 0x10u || op == 0xfe0bu) {
                slots[arg_base + ins.operand] = pop();
                ++pc;
            } else if (op >= 0x06u && op <= 0x09u) {
                stack.push_back(slots[loc_base + (op - 0x06u)]);
                ++pc;
            } else if (op == 0x11u || op == 0xfe0cu) {
                stack.push_back(slots[loc_base + ins.operand]);
                ++pc;
            } else if (op == 0x12u || op == 0xfe0du) {
                stack.push_back(Val::slot_addr(loc_base + ins.operand));
                ++pc;
            } else if (op >= 0x0au && op <= 0x0du) {
                slots[loc_base + (op - 0x0au)] = pop();
                ++pc;
            } else if (op == 0x13u || op == 0xfe0eu) {
                slots[loc_base + ins.operand] = pop();
                ++pc;
            } else if (op == 0x14u) {
                stack.push_back(Val::null_val());
                ++pc;
            } else if (op >= 0x15u && op <= 0x1eu) {
                stack.push_back(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(op) - 0x16)));
                ++pc;
            } else if (op == 0x1fu || op == 0x20u) {
                stack.push_back(Val::i32(ins.operand));
                ++pc;
            } else if (op == 0x25u) { // dup
                check(!stack.empty(), "dup stack underflow");
                stack.push_back(stack.back());
                ++pc;
            } else if (op == 0x26u) { // pop
                (void)pop();
                ++pc;
            } else if (op == 0x72u) { // ldstr
                stack.push_back(Val::str(literal_string(edge.literal_index)));
                ++pc;
            } else if (op == 0xd0u) { // ldtoken
                Val h{};
                h.tag = Tag::TypeHandle;
                h.id = edge.token_value;
                stack.push_back(h);
                ++pc;
            } else if (op == 0xfe15u) { // initobj
                const auto addr = pop();
                check(addr.tag == Tag::SlotAddr && addr.id < slots.size(), "invalid initobj target");
                slots[addr.id] = (edge.token_value == 1) ? Val::empty_ro_span() : Val{};
                ++pc;
            } else if (op == 0xd3u || op == 0xe0u) { // conv.i, conv.u
                auto v = pop();
                if (v.tag == Tag::Int || v.tag == Tag::Native || v.tag == Tag::Empty) {
                    const uint64_t val = (v.tag == Tag::Empty) ? 0u :
                                         (op == 0xd3u ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits)))
                                                      : static_cast<uint64_t>(static_cast<uint32_t>(v.bits)));
                    v = Val::native(val);
                }
                // Preserve BytePtr / CharPtr / SlotAddr descriptors safely across unmanaged pointer conversions!
                stack.push_back(v);
                ++pc;
            } else if (op == 0x49u) { // ldind.u2
                const auto ptr = pop();
                check(ptr.tag == Tag::CharPtr && ptr.buf == BufKind::CharScratch &&
                      ptr.id < char_scratches.size() && ptr.offset < char_scratches[ptr.id].size(),
                      "invalid ldind.u2 pointer");
                stack.push_back(Val::i32(static_cast<uint32_t>(char_scratches[ptr.id][ptr.offset])));
                ++pc;
            } else if (op == 0x54u) { // stind.i4
                const auto val = pop();
                const auto addr = pop();
                check(addr.tag == Tag::SlotAddr && addr.id < slots.size(), "invalid stind.i4 target");
                slots[addr.id] = Val::i32(static_cast<uint32_t>(val.bits));
                ++pc;
            } else if (op == 0x51u) { // stind.ref
                const auto val = pop();
                const auto addr = pop();
                check(addr.tag == Tag::SlotAddr && addr.id < slots.size(), "invalid stind.ref target");
                slots[addr.id] = val;
                ++pc;
            } else if (op == 0x58u) { // add
                const auto b = static_cast<uint32_t>(pop().bits);
                const auto a = static_cast<uint32_t>(pop().bits);
                stack.push_back(Val::i32(a + b));
                ++pc;
            } else if (op == 0x59u) { // sub
                const auto b = static_cast<uint32_t>(pop().bits);
                const auto a = static_cast<uint32_t>(pop().bits);
                stack.push_back(Val::i32(a - b));
                ++pc;
            } else if (op == 0x5fu) { // and
                const auto b = static_cast<uint32_t>(pop().bits);
                const auto a = static_cast<uint32_t>(pop().bits);
                stack.push_back(Val::i32(a & b));
                ++pc;
            } else if (op == 0x60u) { // or
                const auto b = static_cast<uint32_t>(pop().bits);
                const auto a = static_cast<uint32_t>(pop().bits);
                stack.push_back(Val::i32(a | b));
                ++pc;
            } else if (op == 0x61u) { // xor
                const auto b = static_cast<uint32_t>(pop().bits);
                const auto a = static_cast<uint32_t>(pop().bits);
                stack.push_back(Val::i32(a ^ b));
                ++pc;
            } else if (op >= 0xfe01u && op <= 0xfe05u) {
                const auto b = pop();
                const auto a = pop();
                bool cond = false;
                if (op == 0xfe01u) cond = (a.bits == b.bits && a.id == b.id && a.tag == b.tag);
                else if (op == 0xfe02u) cond = static_cast<int32_t>(a.bits) > static_cast<int32_t>(b.bits);
                else if (op == 0xfe03u) cond = static_cast<uint32_t>(a.bits) > static_cast<uint32_t>(b.bits);
                else if (op == 0xfe04u) cond = static_cast<int32_t>(a.bits) < static_cast<int32_t>(b.bits);
                else cond = static_cast<uint32_t>(a.bits) < static_cast<uint32_t>(b.bits);
                stack.push_back(Val::i32(cond ? 1u : 0u));
                ++pc;
            } else if (op == 0xfe0fu) { // localloc
                const uint32_t nbytes = static_cast<uint32_t>(pop().bits);
                check(nbytes <= kMaxScratchBytes, "localloc size exceeds limit");
                const auto cid = static_cast<uint32_t>(char_scratches.size());
                char_scratches.emplace_back((nbytes + 1u) / 2u, u'\0');
                Val ptr{};
                ptr.tag = Tag::CharPtr;
                ptr.buf = BufKind::CharScratch;
                ptr.id = cid;
                ptr.offset = 0;
                ptr.count = static_cast<uint32_t>(char_scratches[cid].size());
                stack.push_back(ptr);
                ++pc;
            } else if (op == 0x7eu) { // ldsfld
                switch (edge.field) {
                case FieldKind::BCryptPseudoHandlesSupported:
                    ensure_cctor(graph.cctor_bcrypt, bcrypt_cctor_done, method, ins, depth - 1);
                    stack.push_back(Val::i32(static_cast<uint32_t>(pseudo_handles_supported)));
                    break;
                case FieldKind::CacheHandles:
                    ensure_cctor(graph.cctor_cache, cache_cctor_done, method, ins, depth - 1);
                    stack.push_back(cache_handles);
                    break;
                case FieldKind::CacheOtherDict:
                    ensure_cctor(graph.cctor_cache, cache_cctor_done, method, ins, depth - 1);
                    stack.push_back(cache_other);
                    break;
                case FieldKind::SrUsingResourceKeys:
                    ensure_cctor(graph.cctor_sr, sr_cctor_done, method, ins, depth - 1);
                    stack.push_back(Val::i32(static_cast<uint32_t>(sr_using_resource_keys)));
                    break;
                case FieldKind::SrResourceManager:
                    stack.push_back(sr_resource_manager);
                    break;
                case FieldKind::IntPtrZero:
                    stack.push_back(Val::native(0));
                    break;
                default:
                    fail(5, "unsupported ldsfld in SHA runtime");
                }
                ++pc;
            } else if (op == 0x80u) { // stsfld
                const auto val = pop();
                switch (edge.field) {
                case FieldKind::BCryptPseudoHandlesSupported:
                    pseudo_handles_supported = (val.bits != 0) ? 1 : 0;
                    break;
                case FieldKind::CacheHandles:
                    cache_handles = val;
                    break;
                case FieldKind::CacheOtherDict:
                    cache_other = val;
                    break;
                case FieldKind::SrUsingResourceKeys:
                    sr_using_resource_keys = (val.bits != 0) ? 1 : 0;
                    break;
                case FieldKind::SrResourceManager:
                    sr_resource_manager = val;
                    break;
                default:
                    fail(5, "unsupported stsfld in SHA runtime");
                }
                ++pc;
            } else if (op == 0x7bu) { // ldfld
                const auto obj = pop();
                const Val& tv = (obj.tag == Tag::SlotAddr) ? slots[obj.id] : obj;
                check(tv.tag == Tag::Tuple2 && tv.id < tuples.size(), "ldfld expected ValueTuple");
                if (edge.field == FieldKind::TupleItem1) stack.push_back(tuples[tv.id].item1);
                else if (edge.field == FieldKind::TupleItem2) stack.push_back(tuples[tv.id].item2);
                else fail(5, "unsupported ldfld in SHA runtime");
                ++pc;
            } else if (op == 0x2bu || op == 0x38u) { // br
                pc = ins.target;
            } else if (op == 0x2cu || op == 0x39u) { // brfalse
                const auto v = pop();
                const bool is_zero = (v.tag == Tag::Empty) ||
                                     ((v.tag == Tag::Int || v.tag == Tag::Native) && v.bits == 0) ||
                                     (v.tag == Tag::String && v.id == 0) ||
                                     (v.tag == Tag::ByteArray && v.id == 0);
                pc = is_zero ? ins.target : (pc + 1);
            } else if (op == 0x2du || op == 0x3au) { // brtrue
                const auto v = pop();
                const bool is_zero = (v.tag == Tag::Empty) ||
                                     ((v.tag == Tag::Int || v.tag == Tag::Native) && v.bits == 0) ||
                                     (v.tag == Tag::String && v.id == 0) ||
                                     (v.tag == Tag::ByteArray && v.id == 0);
                pc = !is_zero ? ins.target : (pc + 1);
            } else if ((op >= 0x2eu && op <= 0x37u) || (op >= 0x3bu && op <= 0x44u)) {
                const auto b = pop();
                const auto a = pop();
                const uint32_t kind = (op <= 0x37u) ? (op - 0x2eu) : (op - 0x3bu);
                const int32_t sa = static_cast<int32_t>(a.bits);
                const int32_t sb = static_cast<int32_t>(b.bits);
                const uint32_t ua = static_cast<uint32_t>(a.bits);
                const uint32_t ub = static_cast<uint32_t>(b.bits);
                bool take = false;
                switch (kind) {
                case 0: take = (a.bits == b.bits); break;    // beq
                case 1: take = (sa >= sb); break;            // bge
                case 2: take = (sa > sb); break;             // bgt
                case 3: take = (sa <= sb); break;            // ble
                case 4: take = (sa < sb); break;             // blt
                case 5: take = (a.bits != b.bits); break;    // bne.un
                case 6: take = (ua >= ub); break;            // bge.un
                case 7: take = (ua > ub); break;             // bgt.un
                case 8: take = (ua <= ub); break;            // ble.un
                case 9: take = (ua < ub); break;             // blt.un
                default: break;
                }
                pc = take ? ins.target : (pc + 1);
            } else if (op == 0x28u || op == 0x6fu || op == 0x73u) {
                if (edge.kind == EdgeKind::Body) {
                    const auto& child = graph.bodies[edge.child];
                    std::vector<Val> cargs(child.param_count);
                    for (size_t k = child.param_count; k > 0; --k) cargs[k - 1] = pop();
                    if (child.pinvoke != PInvokeKind::None) {
                        const auto res = execute_pinvoke(child, method, ins, cargs);
                        if (child.has_return) stack.push_back(res);
                        ++pc;
                    } else {
                        const auto& callee = *child.function.method;
                        if (trace) trace(graph.crypto.image, method, ins, callee, "enter");
                        try {
                            const auto res = run(child, cargs, depth - 1);
                            if (trace) trace(graph.crypto.image, method, ins, callee, "return");
                            if (child.has_return) stack.push_back(res);
                            ++pc;
                        } catch (const LinkedShaHash::Failure& f) {
                            if (trace) trace(graph.crypto.image, method, ins, callee, "unwind");
                            active_ex.active = true;
                            active_ex.failure = f;
                            ex_origin_pc = pc;
                            pc = dispatch_exception(ex_origin_pc, 0);
                        } catch (...) {
                            if (trace) trace(graph.crypto.image, method, ins, callee, "unwind");
                            throw;
                        }
                    }
                } else {
                    const auto res = execute_external(body, ins, edge, stack, active_ex);
                    if (active_ex.active) {
                        ex_origin_pc = pc;
                        pc = dispatch_exception(ex_origin_pc, 0);
                    } else {
                        if (edge.has_result) stack.push_back(res);
                        ++pc;
                    }
                }
            } else if (op == 0x7au) { // throw
                const auto ex_val = pop();
                check(ex_val.tag == Tag::ExceptionObj && ex_val.id < exceptions.size(), "throw expected exception");
                if (trace) trace(graph.crypto.image, method, ins, method, "throw");
                active_ex.active = true;
                active_ex.failure = make_failure(method, ins, exceptions[ex_val.id]);
                ex_origin_pc = pc;
                pc = dispatch_exception(ex_origin_pc, 0);
            } else if (op == 0xddu || op == 0xdeu) { // leave / leave.s
                const size_t dest = ins.target;
                stack.clear();
                std::vector<size_t> to_run;
                for (size_t hi = 0; hi < handlers.size(); ++hi) {
                    const auto& h = handlers[hi];
                    if (h.catch_type != 0) continue;
                    if (pc >= h.begin && pc < h.end && !(dest >= h.begin && dest < h.end)) {
                        to_run.push_back(hi);
                    }
                }
                if (to_run.empty()) {
                    pc = dest;
                } else {
                    // Handlers in metadata are innermost-first; reverse so back() is innermost.
                    std::reverse(to_run.begin(), to_run.end());
                    const size_t first_h = to_run.back();
                    to_run.pop_back();
                    leaves.push_back({dest, std::move(to_run)});
                    pc = handlers[first_h].handler;
                }
            } else if (op == 0xdcu) { // endfinally
                stack.clear();
                if (active_ex.active) {
                    pc = dispatch_exception(ex_origin_pc, active_ex.search_from);
                } else {
                    check(!leaves.empty(), "endfinally without active leave");
                    auto& lv = leaves.back();
                    if (!lv.finally_indices.empty()) {
                        const size_t next_h = lv.finally_indices.back();
                        lv.finally_indices.pop_back();
                        pc = handlers[next_h].handler;
                    } else {
                        const size_t dest = lv.dest;
                        leaves.pop_back();
                        pc = dest;
                    }
                }
            } else if (op == 0x2au) { // ret
                return body.has_return ? pop() : Val{};
            } else {
                fail(5, "unsupported IL opcode in SHA execution");
            }
        }
        fail(3, "fell off end of SHA IL method");
    }
};

}  // namespace sha_hash_il

bool LinkedShaHash::parse(const Module& source, uint32_t token, Request& request) {
    using namespace sha_hash_il;
    if ((token >> 24) != 0x0au) return false;
    const uint32_t rid = token & kMask;
    if (rid < 1 || rid > source.tables.count(10)) return false;
    const uint32_t parent = source.tables.get(10, rid, 0);
    if ((parent & 7u) != 1u) return false;
    const auto owner = type_ref_name(source.tables, parent >> 3);
    if (owner.ns != "System.Security.Cryptography") return false;
    const bool is_256 = (owner.name == "SHA256");
    const bool is_512 = (owner.name == "SHA512");
    if (!is_256 && !is_512) return false;

    const auto name = source.tables.string(source.tables.get(10, rid, 1));
    if (name != "HashData" && name != "TryHashData") return false;

    BlobReader r(blob_view(source, source.tables.get(10, rid, 2)));
    uint8_t cc = 0;
    uint32_t param_count = 0;
    if (!r.byte(cc) || cc != 0x00u || !r.uint(param_count)) return false;

    request = {};
    if (name == "HashData" && param_count == 1) {
        uint8_t r0 = 0, r1 = 0;
        if (!r.byte(r0) || !r.byte(r1) || r0 != 0x1du || r1 != 0x05u) return false;
        // Overload 1: HashData(byte[]) -> byte[]
        auto r_arr = r;
        uint8_t p0 = 0, p1 = 0;
        if (r_arr.byte(p0) && r_arr.byte(p1) && p0 == 0x1du && p1 == 0x05u && r_arr.eof()) {
            request.entry = is_256 ? Entry::Sha256HashArray : Entry::Sha512HashArray;
            request.signature.result = {Kind::ByteArray};
            request.signature.parameters = {{Kind::ByteArray}};
            return true;
        }
        // Overload 2: HashData(ReadOnlySpan<byte>) -> byte[]
        if (read_span_type(source.tables, r, false, 0x05u) && r.eof()) {
            request.entry = is_256 ? Entry::Sha256HashSpan : Entry::Sha512HashSpan;
            request.signature.result = {Kind::ByteArray};
            request.signature.parameters = {{Kind::ReadOnlyByteSpan}};
            return true;
        }
        return false;
    }
    if (name == "HashData" && param_count == 2) {
        uint8_t ret = 0;
        if (!r.byte(ret) || ret != 0x08u) return false;
        if (!read_span_type(source.tables, r, false, 0x05u)) return false;
        if (!read_span_type(source.tables, r, true, 0x05u) || !r.eof()) return false;
        request.entry = is_256 ? Entry::Sha256HashInto : Entry::Sha512HashInto;
        request.signature.result = {Kind::I32};
        request.signature.parameters = {{Kind::ReadOnlyByteSpan}, {Kind::ByteSpan}};
        return true;
    }
    if (name == "TryHashData" && param_count == 3) {
        uint8_t ret = 0, p2a = 0, p2b = 0;
        if (!r.byte(ret) || ret != 0x02u) return false;
        if (!read_span_type(source.tables, r, false, 0x05u)) return false;
        if (!read_span_type(source.tables, r, true, 0x05u)) return false;
        if (!r.byte(p2a) || !r.byte(p2b) || p2a != 0x10u || p2b != 0x08u || !r.eof()) return false;
        request.entry = is_256 ? Entry::Sha256TryHash : Entry::Sha512TryHash;
        request.signature.result = {Kind::I32};
        request.signature.parameters = {{Kind::ReadOnlyByteSpan}, {Kind::ByteSpan}, {Kind::ByRef}};
        return true;
    }
    return false;
}

struct LinkedShaHash::Graph final : sha_hash_il::Graph {
    using sha_hash_il::Graph::Graph;
};

LinkedShaHash::LinkedShaHash(const Module& crypto, const Module& core, uint32_t declaration,
                             const Request& request)
    : graph_(std::make_shared<Graph>(crypto, core, declaration, request)) {}

LinkedShaHash::Entry LinkedShaHash::entry() const { return graph_->request.entry; }
const Method& LinkedShaHash::target() const { return *graph_->bodies.front().function.method; }
const Image& LinkedShaHash::image() const { return *graph_->bodies.front().function.origin; }
const Signature& LinkedShaHash::signature() const { return graph_->request.signature; }
size_t LinkedShaHash::bytes() const { return graph_->bytes; }

LinkedShaHash::Output LinkedShaHash::execute(const std::vector<Input>& inputs, Bytes& bytes,
                                             StringPool& strings, uint64_t& budget, uint32_t depth,
                                             const Trace& trace) const {
    using namespace sha_hash_il;
    Run runner{*graph_, inputs, bytes, strings, budget, trace};
    std::vector<Val> args;
    args.reserve(inputs.size());
    uint32_t out_written_slot = UINT32_MAX;
    for (size_t i = 0; i < inputs.size(); ++i) {
        const auto& in = inputs[i];
        Val v{};
        if (in.kind == Kind::ByteArray) {
            if (in.id) {
                v.tag = Tag::ByteArray;
                v.buf = BufKind::ManagedArray;
                v.id = in.id;
                v.count = bytes.size(in.id);
            } else {
                v = Val::null_val();
            }
        } else if (in.kind == Kind::ReadOnlyByteSpan || in.kind == Kind::ByteSpan) {
            v.tag = (in.kind == Kind::ByteSpan) ? Tag::SpanByte : Tag::RoSpanByte;
            v.buf = in.count ? BufKind::InputSpan : BufKind::None;
            v.writable = in.writable;
            v.id = static_cast<uint32_t>(i);
            v.offset = 0;
            v.count = in.count;
        } else if (in.kind == Kind::ByRef) {
            out_written_slot = runner.alloc_slot(Val::i32(0));
            v = Val::slot_addr(out_written_slot);
        } else {
            runner.fail(3, "unsupported linked sha hash argument");
        }
        args.push_back(v);
    }

    const Val result = runner.run(graph_->bodies.front(), args, depth);
    Output out{};
    if (out_written_slot != UINT32_MAX) {
        out.bytes_written = static_cast<int32_t>(runner.slots[out_written_slot].bits);
    }
    const auto result_kind = graph_->request.signature.result.kind;
    if (result_kind == Kind::ByteArray) {
        runner.check(result.tag == Tag::ByteArray && result.id != 0, "expected byte[] result from SHA");
        out.value = result.id;
    } else if (result_kind == Kind::I32) {
        runner.check(result.tag == Tag::Int, "expected Int32/Boolean result from SHA");
        out.value = static_cast<uint32_t>(result.bits);
    } else {
        runner.fail(3, "unsupported linked sha hash result kind");
    }
    return out;
}

}  // namespace novaclr::vm::typed
