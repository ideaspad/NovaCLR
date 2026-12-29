#include "vm/typed/appdomain.h"

#include "metadata/utf8.h"
#include "threading/identity.h"
#include "vm/typed/configuration_text.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__EMSCRIPTEN__)
#include <emscripten.h>
#elif defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

namespace novaclr::vm::typed {
namespace {
using Version = std::array<int32_t, 4>;
constexpr uint32_t version_tag = 0x10000000u;
constexpr uint32_t system_tag = 0x20000000u;
constexpr uint32_t framework_tag = 0x30000000u;
constexpr uint32_t max_versions = 65536;
enum class PlatformOp : uint32_t {
    NewVersion, Major, Minor, Build, Revision, MajorRevision, MinorRevision, Format, Compare, Equals,
    Equal, NotEqual, Less, LessEqual, Greater, GreaterEqual, Hash,
    NewSystem, SystemVersion, SystemPlatform, ServicePack, SystemText, CurrentSystem,
    IsPlatform, PlatformAtLeast, WindowsAtLeast, Newline, PageSize, ProcessId, Ticks, LongTicks,
    Process64, System64, ProcessArchitecture, SystemArchitecture, RuntimeId, ParseVersion,
    Windows, OSX, Linux, FreeBSD, CreatePlatform, PlatformEqual, PlatformNotEqual, PlatformEquals, OSDescription,
    PlatformText, PlatformHash, MatchesPlatform,
    NewFramework, ParseFramework, FrameworkVersion, FrameworkProfile, FrameworkName,
    FrameworkIdentifier, FrameworkEqual, FrameworkNotEqual
};

bool platform_name(std::u16string_view value) {
#if defined(_WIN32)
    constexpr std::u16string_view expected = u"windows";
#elif defined(__EMSCRIPTEN__)
    constexpr std::u16string_view expected = u"browser";
#elif defined(__wasi__)
    constexpr std::u16string_view expected = u"wasi";
#elif defined(__linux__)
    constexpr std::u16string_view expected = u"linux";
#else
    throw StorageError{5, "unsupported platform identity"};
#endif
#if defined(_WIN32) || defined(__EMSCRIPTEN__) || defined(__wasi__) || defined(__linux__)
    if (value.size() != expected.size()) return false;
    for (size_t i = 0; i < expected.size(); ++i) {
        const auto c = value[i];
        if (c != expected[i] && c != expected[i] - 32) return false;
    }
    return true;
#else
    (void)value;
#endif
}

Version windows_version() {
#if defined(_WIN32)
    // Read the actual NT version independently of the host EXE's manifest.
    using VersionQuery = LONG (WINAPI*)(OSVERSIONINFOW*);
    auto module = GetModuleHandleW(L"ntdll.dll");
    if (module) {
        auto address = GetProcAddress(module, "RtlGetVersion");
        VersionQuery query = nullptr;
        static_assert(sizeof(query) == sizeof(address));
        std::memcpy(&query, &address, sizeof(query));
        OSVERSIONINFOW version{};
        version.dwOSVersionInfoSize = sizeof(version);
        if (query && query(&version) == 0) {
            return {static_cast<int32_t>(version.dwMajorVersion), static_cast<int32_t>(version.dwMinorVersion),
                    static_cast<int32_t>(version.dwBuildNumber), 0};
        }
    }
#endif
    throw StorageError{5, "Windows version unavailable"};
}

uint32_t architecture(bool system) {
#if defined(_WIN32)
    if (system) {
        SYSTEM_INFO info{};
        GetNativeSystemInfo(&info);
        switch (info.wProcessorArchitecture) {
        case PROCESSOR_ARCHITECTURE_INTEL: return 0;
        case PROCESSOR_ARCHITECTURE_AMD64: return 1;
        case PROCESSOR_ARCHITECTURE_ARM: return 2;
        case PROCESSOR_ARCHITECTURE_ARM64: return 3;
        default: throw StorageError{5, "unknown native architecture"};
        }
    }
#else
    (void)system;
#endif
#if defined(__wasm32__)
    return 4;
#elif defined(_M_X64) || defined(__x86_64__)
    return 1;
#elif defined(_M_ARM64) || defined(__aarch64__)
    return 3;
#elif defined(_M_IX86) || defined(__i386__)
    return 0;
#else
    throw StorageError{5, "unsupported target architecture"};
#endif
}

Version parse_version(std::u16string_view text) {
    const auto dots = std::count(text.begin(), text.end(), u'.');
    if (dots < 1 || dots > 3) throw DomainFailure{"System.ArgumentException", u"input"};
    const auto whitespace = [](char16_t c) { return c == u' ' || (c >= u'\t' && c <= u'\r'); };
    constexpr const char16_t* parameters[] = {u"input", u"input", u"build", u"revision"};
    Version value{0, 0, -1, -1};
    for (size_t i = 0; i <= static_cast<size_t>(dots); ++i) {
        const auto end = text.find(u'.');
        auto part = text.substr(0, end);
        if (end != std::u16string_view::npos) text.remove_prefix(end + 1);
        while (!part.empty() && whitespace(part.front())) part.remove_prefix(1);
        while (!part.empty() && !part.back()) part.remove_suffix(1);
        while (!part.empty() && whitespace(part.back())) part.remove_suffix(1);
        const bool negative = !part.empty() && part.front() == u'-';
        if (negative || (!part.empty() && part.front() == u'+')) part.remove_prefix(1);
        if (part.empty()) throw StorageError{6, "System.FormatException"};
        const auto limit = static_cast<uint32_t>(INT32_MAX) + (negative ? 1u : 0u);
        bool overflow = false;
        uint32_t number = 0;
        for (auto c : part) {
            if (c < u'0' || c > u'9') throw StorageError{6, "System.FormatException"};
            const auto digit = static_cast<uint32_t>(c - u'0');
            if (number > (limit - digit) / 10u) overflow = true;
            if (!overflow) number = 10u * number + digit;
        }
        if (overflow) throw StorageError{6, "System.OverflowException"};
        if (negative && number) throw DomainFailure{"System.ArgumentOutOfRangeException", parameters[i]};
        value[i] = static_cast<int32_t>(number);
    }
    return value;
}

// Parsing does not publish handles until every component is valid. Keep the
// temporary views inside the lifetime of the input, before pool insertion.
struct Moniker {
    std::u16string_view identifier, profile;
    Version version{};
};

Moniker parse_framework(std::u16string_view input) {
    using configuration_text::matches;
    using configuration_text::trim;
    constexpr DomainFailure invalid{"System.ArgumentException", u"frameworkName"};
    const auto count = std::count(input.begin(), input.end(), u',');
    if (count < 1 || count > 2) throw invalid;
    Moniker result{};
    const auto cut = input.find(u',');
    result.identifier = trim(input.substr(0, cut));
    if (result.identifier.empty()) throw invalid;
    input.remove_prefix(cut + 1);
    bool found = false;
    for (;;) {
        const auto end = input.find(u',');
        const auto item = input.substr(0, end);
        const auto equal = item.find(u'=');
        if (equal == item.npos || item.find(u'=', equal + 1) != item.npos) throw invalid;
        const auto key = trim(item.substr(0, equal));
        auto value = trim(item.substr(equal + 1));
        if (matches(key, u"Version")) {
            if (!value.empty() && (value.front() == u'v' || value.front() == u'V')) value.remove_prefix(1);
            try {
                result.version = parse_version(value);
            } catch (const DomainFailure&) {
                throw invalid;
            } catch (const StorageError& error) {
                if (error.status != 6) throw;
                throw invalid;
            }
            found = true;
        } else if (matches(key, u"Profile")) result.profile = value;
        else throw invalid;
        if (end == input.npos) break;
        input.remove_prefix(end + 1);
    }
    if (!found) throw invalid;
    return result;
}

enum class Operation : uint32_t {
    Current, Setup, Framework, Friendly, True, False, NullString, Legacy, Monitoring,
    Policy, Create, Unload, GetData, SetData, BaseDirectory, ApplicationBase,
    ThreadId, SetPrincipalPolicy, PermissionSet, PermissionZero, Allocated, Survived, Describe, DomainId
};

constexpr uint32_t current_domain = 1;

enum class Boundary : uint32_t {
    Path, File, DisplayName, AssemblyRef, PartialName, AssemblyPath,
    Absolute, NativeAbsolute, Culture, HashExecution, HashLoad, Module, Principal, Unmanaged
};

// Check the original CLI signature, including return type and enum identities.
// A null-only parameter cannot carry an opaque binder, stream or culture handle.
bool bind_boundary(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1) return false;
    const auto token = 0x01000000u | (request.parent >> 3);
    const bool domain = request.runtime_owner("AppDomain");
    const bool assembly = request.runtime_owner("Assembly", "System.Reflection");
    if (!domain && !assembly && !loader_context_ref(request.module, request.parent >> 3)) return false;
    const Type owner{domain ? Kind::AppDomain : Kind::AssemblyContext, token};
    const Type integer{Kind::I32}, text{Kind::String}, object{Kind::Object}, nil{Kind::Null};
    const Type strings{Kind::StringArray}, bytes{Kind::ByteArray}, objects{Kind::ObjectArray};
    const auto bind = [&](Boundary op, Type ret, std::initializer_list<Type> args, bool instance = true) {
        result = {{ret, args, instance}, instance ? owner : Type{}, request.token,
                  domain ? Builtin::AppDomain : Builtin::AssemblyContext,
                  domain_boundary_tag | static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    auto shape = request.shape;
    if (!domain && !assembly && name == "LoadUnmanagedDllFromPath" &&
        shape.end({0x20, 1, 0x18, 0x0e})) {
        bind(Boundary::Unmanaged, {sizeof(void*) == 8 ? Kind::I64 : Kind::I32}, {text});
        result.owner = {Kind::Object, token}; // Protected, direct base call only.
        return true;
    }
    const auto read_count = [&]() -> uint8_t {
        for (const auto tag : {1, 2, 3, 8}) {
            const auto count = static_cast<uint8_t>(tag);
            auto copy = shape;
            if (copy.take({count}) && shape.take({count})) return count;
        }
        return 0;
    };
    const auto hash = [&] {
        return shape.take({0x11}) && shape.runtime("AssemblyHashAlgorithm", "System.Configuration.Assemblies") &&
               shape.end();
    };
    const auto named = [&] {
        return shape.take({0x12}) && shape.runtime("AssemblyName", "System.Reflection");
    };
    if (domain) {
        if (name == "ExecuteAssembly") {
            if (shape.end({0x20, 1, 8, 0x0e})) return bind(Boundary::File, integer, {text});
            if (shape.end({0x20, 2, 8, 0x0e, 0x1d, 0x0e})) return bind(Boundary::File, integer, {text, strings});
            return shape.take({0x20, 4, 8, 0x0e, 0x1d, 0x0e, 0x1d, 5}) && hash() &&
                   bind(Boundary::HashExecution, integer, {text, strings, bytes, integer});
        }
        if (name == "ExecuteAssemblyByName") {
            if (shape.end({0x20, 1, 8, 0x0e})) return bind(Boundary::DisplayName, integer, {text});
            if (!shape.take({0x20, 2, 8})) return false;
            if (shape.end({0x0e, 0x1d, 0x0e})) return bind(Boundary::DisplayName, integer, {text, strings});
            return named() && shape.end({0x1d, 0x0e}) && bind(Boundary::AssemblyRef, integer, {nil, strings});
        }
        if (name == "SetThreadPrincipal") {
            return shape.take({0x20, 1, 1, 0x12}) && shape.runtime("IPrincipal", "System.Security.Principal") &&
                   shape.end() && bind(Boundary::Principal, {}, {nil});
        }
        const bool file = name == "CreateInstanceFrom" || name == "CreateInstanceFromAndUnwrap";
        if (file || name == "CreateInstance" || name == "CreateInstanceAndUnwrap") {
            const auto op = file ? Boundary::File : Boundary::DisplayName;
            const bool unwrap = name == "CreateInstanceAndUnwrap" || name == "CreateInstanceFromAndUnwrap";
            if (!shape.take({0x20})) return false;
            const auto count = read_count();
            if ((count != 2 && count != 3 && count != 8) || (unwrap ? !shape.take({0x1c}) :
                !(shape.take({0x12}) && shape.runtime("ObjectHandle", "System.Runtime.Remoting"))) ||
                !shape.take({0x0e, 0x0e})) return false;
            if (count == 2) return shape.end() && bind(op, object, {text, text});
            if (count == 3) return shape.end({0x1d, 0x1c}) && bind(op, object, {text, text, objects});
            return shape.take({2, 0x11}) && shape.runtime("BindingFlags", "System.Reflection") &&
                   shape.take({0x12}) && shape.runtime("Binder", "System.Reflection") &&
                   shape.take({0x1d, 0x1c, 0x12}) && shape.runtime("CultureInfo", "System.Globalization") &&
                   shape.end({0x1d, 0x1c}) && bind(op, object, {text, text, integer, integer, nil, objects, nil, objects});
        }
        if (name != "Load") return false;
    }
    const auto class_type = [&](std::string_view type) {
        return shape.take({0x12}) && shape.runtime(type, "System.Reflection");
    };
    if (assembly && name == "LoadModule") {
        if (!shape.take({0x20})) return false;
        const auto count = read_count();
        if ((count != 2 && count != 3) || !class_type("Module") || !shape.take({0x0e, 0x1d, 5})) return false;
        if (count == 2) return shape.end() && bind(Boundary::Module, object, {text, bytes});
        return shape.end({0x1d, 5}) && bind(Boundary::Module, object, {text, bytes, bytes});
    }
    if (!domain && !assembly && name == "GetAssemblyName") {
        return shape.take({0, 1}) && named() && shape.end({0x0e}) &&
               bind(Boundary::AssemblyPath, object, {text}, false);
    }
    const bool instance = !assembly || name == "GetSatelliteAssembly";
    if (!shape.take({static_cast<uint8_t>(instance ? 0x20 : 0)})) return false;
    const auto count = read_count();
    uint32_t target = 0;
    if (!count || !shape.take({0x12}) || !shape.runtime("Assembly", "System.Reflection", &target) ||
        (assembly && target != token)) return false;
    const Type ret{Kind::AssemblyContext, target};
    // Static Assembly.Load(AssemblyName) carries the actual name through
    // the context binder. Only the AppDomain overload is null-only here.
    if (domain && name == "Load") {
        return count == 1 && named() && shape.end() && bind(Boundary::AssemblyRef, ret, {nil}, instance);
    }
    if (assembly) {
        if (name == "LoadFrom" && count == 3) {
            return shape.take({0x0e, 0x1d, 5}) && hash() &&
                   bind(Boundary::HashLoad, ret, {text, bytes, integer}, false);
        }
        if (name == "GetSatelliteAssembly") {
            if (!shape.take({0x12}) || !shape.runtime("CultureInfo", "System.Globalization")) return false;
            if (count == 1) return shape.end() && bind(Boundary::Culture, ret, {nil});
            return count == 2 && shape.take({0x12}) && shape.runtime("Version") && shape.end() &&
                   bind(Boundary::Culture, ret, {nil, nil});
        }
        if (count != 1 || !shape.end({0x0e})) return false;
        if (name == "LoadFile") return bind(Boundary::Path, ret, {text}, false);
        if (name == "LoadFrom") return bind(Boundary::File, ret, {text}, false);
        if (name == "LoadWithPartialName") return bind(Boundary::PartialName, ret, {text}, false);
        return false;
    }
    if (name == "LoadFromAssemblyPath") {
        return count == 1 && shape.end({0x0e}) && bind(Boundary::Absolute, ret, {text});
    }
    return name == "LoadFromNativeImagePath" && count == 2 && shape.end({0x0e, 0x0e}) &&
           bind(Boundary::NativeAbsolute, ret, {text, text});
}
}  // namespace

DomainFailure domain_failure(const Call& call, uint32_t first, const StringPool& strings) {
    const auto op = static_cast<Boundary>(call.id & ~domain_boundary_tag);
    std::u16string_view parameter;
    bool null_only = false;
    switch (op) {
    case Boundary::HashExecution: return {"System.PlatformNotSupportedException"};
    case Boundary::HashLoad: return {"System.NotSupportedException"};
    case Boundary::Module: return {"System.NotImplementedException"};
    case Boundary::Principal: parameter = u"principal"; null_only = true; break;
    case Boundary::Culture: parameter = u"culture"; null_only = true; break;
    case Boundary::AssemblyRef: parameter = u"assemblyRef"; null_only = true; break;
    case Boundary::DisplayName: parameter = u"assemblyName"; break;
    case Boundary::PartialName: parameter = u"partialName"; break;
    case Boundary::AssemblyPath: case Boundary::Absolute: parameter = u"assemblyPath"; break;
    case Boundary::NativeAbsolute: parameter = u"nativeImagePath"; break;
    case Boundary::Unmanaged: parameter = u"unmanagedDllPath"; break;
    case Boundary::File: parameter = u"assemblyFile"; break;
    case Boundary::Path: parameter = u"path"; break;
    default: throw StorageError{5, "unknown domain operation"};
    }
    if (!first) return {"System.ArgumentNullException", parameter};
    if (null_only) throw StorageError{5, "unsupported non-null framework handle"};
    const auto& value = strings.text(first);
    if (op == Boundary::DisplayName || op == Boundary::PartialName) {
        if (value.empty()) return {"System.ArgumentException", parameter};
        if (value.find_first_not_of(u" ") == std::u16string::npos) return {"System.IO.FileLoadException"};
    } else if (op == Boundary::Absolute || op == Boundary::NativeAbsolute || op == Boundary::Unmanaged) {
        // Simple relative paths are invalid on both supported path models.
        if (value.find_first_of(u":/\\") == std::u16string::npos) return {"System.ArgumentException", parameter};
    } else if (value.empty() || value.find(u'\0') != std::u16string::npos) {
        return {"System.ArgumentException", u"path"};
    }
    throw StorageError{5, "assembly activation or host path required"};
}

// Convert metadata UTF-8, including supplementary characters in assembly names.
uint32_t domain_metadata_string(StringPool& strings, std::string_view text) {
    if (!metadata::valid_utf8(text)) throw StorageError{3, "invalid domain metadata string"};
    std::u16string decoded;
    for (size_t i = 0; i < text.size();) {
        uint32_t point = static_cast<uint8_t>(text[i++]);
        if (point >= 0x80) {
            unsigned trailing = point < 0xe0 ? 1 : point < 0xf0 ? 2 : 3;
            point &= 0x3fu >> trailing;
            for (unsigned n = 0; n < trailing; ++n) {
                point = (point << 6) | (text[i++] & 0x3fu);
            }
        }
        if (point >= 0x10000) {
            point -= 0x10000;
            decoded.push_back(static_cast<char16_t>(0xd800 + (point >> 10)));
            point = 0xdc00 + (point & 0x3ffu);
        }
        decoded.push_back(static_cast<char16_t>(point));
    }
    return strings.create(decoded);
}

namespace {
// The embedded entry image supplies its own assembly-level TargetFrameworkAttribute.
// Read only the fixed string argument. No attribute constructor is executed.
uint32_t framework_name(StringPool& strings, const Image& image) try {
    const metadata::PeView pe(image.bytes);
    const metadata::Tables tables(pe);
    for (uint32_t row = 1; row <= tables.count(12); ++row) {
        if (tables.get(12, row, 0) != ((1u << 5) | 14u)) continue; // Assembly #1
        const uint32_t ctor = tables.get(12, row, 1);
        if ((ctor & 7u) != 3) continue; // MemberRef
        const auto parent = tables.get(10, ctor >> 3, 0);
        if ((parent & 7u) != 1 || !bcl::net10::is_runtime_ref(tables, parent >> 3, image.bytes,
                "System.Runtime.Versioning", "TargetFrameworkAttribute")) continue;
        const auto signature = tables.blob(tables.get(10, ctor >> 3, 2));
        const auto* sig = image.bytes.data() + signature.offset;
        if (tables.string(tables.get(10, ctor >> 3, 1)) != ".ctor" || signature.size != 4 ||
            sig[0] != 0x20 || sig[1] != 1 || sig[2] != 1 || sig[3] != 0x0e) continue;
        const auto blob = tables.blob(tables.get(12, row, 2));
        const auto* data = image.bytes.data() + blob.offset;
        if (blob.size < 5 || data[0] != 1 || data[1] != 0 || data[2] >= 0xe0) {
            throw StorageError{3, "invalid framework attribute"};
        }
        const size_t width = data[2] < 0x80 ? 1 : data[2] < 0xc0 ? 2 : 4;
        if (blob.size < 4 + width) throw StorageError{3, "truncated framework attribute"};
        size_t size = data[2] & (width == 1 ? 0x7fu : width == 2 ? 0x3fu : 0x1fu);
        for (size_t i = 1; i < width; ++i) size = (size << 8) | data[2 + i];
        if (size > blob.size - 4 - width || (width == 2 && size < 128) || (width == 4 && size < 16384)) {
            throw StorageError{3, "invalid framework name size"};
        }
        return domain_metadata_string(strings, {reinterpret_cast<const char*>(data + 2 + width), size});
    }
    return 0;
} catch (const metadata::ParseError& error) {
    throw StorageError{error.status, error.reason};
}
}  // namespace

bool bind_os_platform_virtual(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& tables = module.tables;
    const auto rid = token & 0xffffffu;
    const auto type = constraint & 0xffffffu;
    if (token >> 24 != 10 || !rid || rid > tables.count(10) ||
        constraint >> 24 != 1 || !type || type > tables.count(1) ||
        !runtime_type(module, type, "OSPlatform", "System.Runtime.InteropServices")) return false;
    const auto parent = tables.get(10, rid, 0);
    if ((parent & 7u) != 1 || !(parent >> 3) || (parent >> 3) > tables.count(1) ||
        !runtime_type(module, parent >> 3, "Object")) return false;
    const auto name = tables.string(tables.get(10, rid, 1));
    Shape shape(module, tables.blob(tables.get(10, rid, 2)));
    if (name == "Equals" && shape.end({0x20, 1, 2, 0x1c})) {
        result = {{{Kind::I32}, {{Kind::Object}}, true}, {Kind::OSPlatform}, token,
                  Builtin::AppDomain, domain_platform_tag | static_cast<uint32_t>(PlatformOp::PlatformEquals)};
        return true;
    }
    const bool text = name == "ToString" && shape.end({0x20, 0, 0x0e});
    if (!text && !(name == "GetHashCode" && shape.end({0x20, 0, 8}))) return false;
    const auto op = text ? PlatformOp::PlatformText : PlatformOp::PlatformHash;
    result = {{{text ? Kind::String : Kind::I32}, {}, true}, {Kind::OSPlatform}, token,
              Builtin::AppDomain, domain_platform_tag | static_cast<uint32_t>(op)};
    return true;
}

bool bind_appdomain(const BindingRequest& request, Call& result) {
    if (request.instantiated) return false;
    if (bind_boundary(request, result)) return true;
    const bool framework = request.runtime_owner("FrameworkName", "System.Runtime.Versioning");
    const bool setup = request.runtime_owner("AppDomainSetup");
    const bool permission = request.runtime_owner("PermissionSet", "System.Security");
    const bool environment = request.runtime_owner("Environment");
    const bool context = request.runtime_owner("AppContext");
    const bool version = request.runtime_owner("Version");
    const bool system = request.runtime_owner("OperatingSystem");
    const bool info = request.runtime_owner("RuntimeInformation", "System.Runtime.InteropServices");
    const bool os = request.runtime_owner("OSPlatform", "System.Runtime.InteropServices");
    const bool thread = (request.name == "GetDomain" || request.name == "GetDomainID") &&
        (request.parent & 7) == 1 && !request.method_arity &&
        assembly_type_ref(request.module, request.parent >> 3, "Thread", "System.Threading",
            "System.Threading.Thread, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
    if (!framework && !setup && !permission && !environment && !context && !version && !system && !info && !os && !thread &&
        !request.runtime_owner("AppDomain")) return false;
    const Type owner = os ? Type{Kind::OSPlatform} : Type{Kind::AppDomain, 0x01000000u | (request.parent >> 3)};
    const Type text{Kind::String}, integer{Kind::I32}, object{Kind::Object};
    const auto bind = [&](Operation op, Type ret, std::initializer_list<Type> args = {}, bool instance = true) {
        result = {{ret, args, instance}, instance ? owner : Type{}, request.token,
                  Builtin::AppDomain, static_cast<uint32_t>(op)};
        return true;
    };
    auto shape = request.shape;
    const auto name = request.name;
    if (thread) {
        // Resolve against the same singleton and ID as AppDomain.CurrentDomain.Id.
        if (name == "GetDomainID" && shape.end({0, 0, 8})) return bind(Operation::DomainId, integer, {}, false);
        uint32_t domain = 0;
        return name == "GetDomain" && shape.take({0, 0, 0x12}) &&
               shape.runtime("AppDomain", "System", &domain) && shape.end() &&
               bind(Operation::Current, {Kind::AppDomain, domain}, {}, false);
    }
    using P = PlatformOp;
    const auto platform = [&](P op, Type ret, std::initializer_list<Type> args = {}, bool instance = false) {
        const auto builtin = name == ".ctor" ? Builtin::AppDomainCtor : Builtin::AppDomain;
        result = {{ret, args, instance}, instance ? owner : Type{}, request.token, builtin,
                  domain_platform_tag | static_cast<uint32_t>(op)};
        return true;
    };
    if (framework) {
        uint32_t token = 0;
        if (name == ".ctor") {
            if (shape.end({0x20, 1, 1, 14})) return platform(P::ParseFramework, {}, {text}, true);
            const bool profile = shape.take({0x20, 3, 1, 14, 0x12});
            if (!profile && !shape.take({0x20, 2, 1, 14, 0x12})) return false;
            if (!shape.runtime("Version", "System", &token)) return false;
            const Type version_type{Kind::AppDomain, token};
            return profile ? shape.end({14}) && platform(P::NewFramework, {}, {text, version_type, text}, true)
                           : shape.end() && platform(P::NewFramework, {}, {text, version_type}, true);
        }
        if (name == "get_Version" && shape.take({0x20, 0, 0x12}) &&
            shape.runtime("Version", "System", &token) && shape.end())
            return platform(P::FrameworkVersion, {Kind::AppDomain, token}, {}, true);
        if (shape.end({0x20, 0, 14})) {
            if (name == "get_FullName" || name == "ToString") return platform(P::FrameworkName, text, {}, true);
            if (name == "get_Identifier") return platform(P::FrameworkIdentifier, text, {}, true);
            if (name == "get_Profile") return platform(P::FrameworkProfile, text, {}, true);
        }
        const auto self = [&]() { return shape.take({0x12}) && shape.type_ref(token) && token == owner.token; };
        if (name == "Equals" && shape.take({0x20, 1, 2}) && self() && shape.end())
            return platform(P::FrameworkEqual, integer, {owner}, true);
        if ((name == "op_Equality" || name == "op_Inequality") && shape.take({0, 2, 2}) &&
            self() && self() && shape.end())
            return platform(name == "op_Equality" ? P::FrameworkEqual : P::FrameworkNotEqual, integer, {owner, owner});
        return false;
    }
    if (context) {
        if (name == "get_BaseDirectory" && shape.end({0, 0, 0x0e})) return bind(Operation::BaseDirectory, text, {}, false);
        if (name == "get_TargetFrameworkName" && shape.end({0, 0, 0x0e})) return bind(Operation::Framework, text, {}, false);
        if (name == "GetData" && shape.end({0, 1, 0x1c, 0x0e})) return bind(Operation::GetData, object, {text}, false);
        return name == "SetData" && shape.end({0, 2, 1, 0x0e, 0x1c}) &&
               bind(Operation::SetData, {}, {text, object}, false);
    }
    if (environment) {
        if (name == "get_OSVersion" && shape.take({0, 0, 0x12})) {
            uint32_t ref = 0;
            return shape.runtime("OperatingSystem", "System", &ref) && shape.end() &&
                   platform(P::CurrentSystem, {Kind::AppDomain, ref});
        }
        if (name == "get_NewLine" && shape.end({0, 0, 0x0e})) return platform(P::Newline, text);
        if (name == "get_TickCount64" && shape.end({0, 0, 0x0a})) return platform(P::LongTicks, {Kind::I64});
        if (shape.end({0, 0, 2})) {
            if (name == "get_Is64BitProcess") return platform(P::Process64, integer);
            if (name == "get_Is64BitOperatingSystem") return platform(P::System64, integer);
            if (name == "get_HasShutdownStarted") return bind(Operation::False, integer, {}, false);
        }
        if (shape.end({0, 0, 8})) {
            if (name == "get_CurrentManagedThreadId") return bind(Operation::ThreadId, integer, {}, false);
            if (name == "get_SystemPageSize") return platform(P::PageSize, integer);
            if (name == "get_ProcessId") return platform(P::ProcessId, integer);
            if (name == "get_TickCount") return platform(P::Ticks, integer);
        }
        return false;
    }
    if (os) {
        const auto self = [&] {
            uint32_t type = 0;
            return shape.take({0x11}) && shape.type_ref(type) && type == (0x01000000u | (request.parent >> 3));
        };
        if (name == "Create") {
            return shape.take({0, 1}) && self() && shape.end({0x0e}) && platform(P::CreatePlatform, owner, {text});
        }
        if (name == "op_Equality" || name == "op_Inequality") {
            return shape.take({0, 2, 2}) && self() && self() && shape.end() &&
                   platform(name == "op_Equality" ? P::PlatformEqual : P::PlatformNotEqual, integer, {owner, owner});
        }
        if (name == "Equals") {
            if (shape.end({0x20, 1, 2, 0x1c})) return platform(P::PlatformEquals, integer, {object}, true);
            return shape.take({0x20, 1, 2}) && self() && shape.end() && platform(P::PlatformEquals, integer, {owner}, true);
        }
        if (name == "ToString") return shape.end({0x20, 0, 0x0e}) && platform(P::PlatformText, text, {}, true);
        if (name == "GetHashCode") return shape.end({0x20, 0, 8}) && platform(P::PlatformHash, integer, {}, true);
        if (!shape.take({0, 0}) || !self() || !shape.end()) return false;
        if (name == "get_Windows") return platform(P::Windows, owner);
        if (name == "get_OSX") return platform(P::OSX, owner);
        if (name == "get_Linux") return platform(P::Linux, owner);
        return name == "get_FreeBSD" && platform(P::FreeBSD, owner);
    }
    if (info) {
        if (name == "get_OSDescription" && shape.end({0, 0, 0x0e})) return platform(P::OSDescription, text);
        if (name == "IsOSPlatform") {
            return shape.take({0, 1, 2, 0x11}) && shape.runtime("OSPlatform", "System.Runtime.InteropServices") &&
                   shape.end() && platform(P::MatchesPlatform, integer, {{Kind::OSPlatform}});
        }
        if (name == "get_RuntimeIdentifier" && shape.end({0, 0, 0x0e})) return platform(P::RuntimeId, text);
        if (!shape.take({0, 0, 0x11}) || !shape.runtime("Architecture", "System.Runtime.InteropServices") ||
            !shape.end()) return false;
        if (name == "get_OSArchitecture") return platform(P::SystemArchitecture, integer);
        return name == "get_ProcessArchitecture" && platform(P::ProcessArchitecture, integer);
    }
    if (version) {
        const auto span_version = [&](VersionOperation op, Type ret, std::initializer_list<Type> args) {
            const bool instance = op == VersionOperation::TryFormat;
            result = {{ret, args, instance}, instance ? owner : Type{}, request.token, Builtin::AppDomain,
                      domain_version_tag | static_cast<uint32_t>(op)};
            return true;
        };
        const auto version_ref = [&](Shape& current) {
            uint32_t ref = 0;
            return current.take({0x12}) && current.type_ref(ref) && ref == owner.token;
        };
        const auto span_kind = [](Shape& current, bool read_only) -> Type {
            if (!current.take({0x15, 0x11}) || !current.runtime(read_only ? "ReadOnlySpan`1" : "Span`1") ||
                !current.take({1})) return {};
            auto character = current;
            if (character.take({3})) {
                current.take({3});
                return {read_only ? Kind::ReadOnlyCharSpan : Kind::CharSpan};
            }
            if (current.take({5})) return {read_only ? Kind::ReadOnlyByteSpan : Kind::ByteSpan};
            return {};
        };
        if (name == "TryFormat") {
            auto copy = shape;
            const bool count = copy.take({0x20, 3, 2});
            if (!shape.take({0x20, static_cast<uint8_t>(count ? 3 : 2), 2})) return false;
            const auto target = span_kind(shape, false);
            if (target.kind == Kind::Void || (count && !shape.take({8})) || !shape.end({0x10, 8})) return false;
            return count ? span_version(VersionOperation::TryFormat, integer, {target, integer, {Kind::ByRef}}) :
                           span_version(VersionOperation::TryFormat, integer, {target, {Kind::ByRef}});
        }
        if (name == "TryParse") {
            if (!shape.take({0, 2, 2})) return false;
            auto copy = shape;
            Type input = text;
            if (copy.take({0x0e})) shape.take({0x0e});
            else input = span_kind(shape, true);
            return input.kind != Kind::Void && shape.take({0x10}) && version_ref(shape) && shape.end() &&
                   span_version(VersionOperation::TryParse, integer, {input, {Kind::ReferenceAddress, owner.token}});
        }
        if (name == "Parse" && shape.take({0, 1, 0x12})) {
            uint32_t ref = 0;
            if (!shape.type_ref(ref) || ref != owner.token) return false;
            if (shape.end({0x0e})) return platform(P::ParseVersion, owner, {text});
            const auto input = span_kind(shape, true);
            return input.kind != Kind::Void && shape.end() && span_version(VersionOperation::Parse, owner, {input});
        }
        if (name == ".ctor") {
            if (shape.end({0x20, 1, 1, 0x0e})) return platform(P::ParseVersion, {}, {text}, true);
            if (shape.end({0x20, 0, 1})) return platform(P::NewVersion, {}, {}, true);
            if (shape.end({0x20, 2, 1, 8, 8})) return platform(P::NewVersion, {}, {integer, integer}, true);
            if (shape.end({0x20, 3, 1, 8, 8, 8})) return platform(P::NewVersion, {}, {integer, integer, integer}, true);
            return shape.end({0x20, 4, 1, 8, 8, 8, 8}) &&
                   platform(P::NewVersion, {}, {integer, integer, integer, integer}, true);
        }
        if (shape.end({0x20, 0, 8})) {
            if (name == "get_Major") return platform(P::Major, integer, {}, true);
            if (name == "get_Minor") return platform(P::Minor, integer, {}, true);
            if (name == "get_Build") return platform(P::Build, integer, {}, true);
            if (name == "get_Revision") return platform(P::Revision, integer, {}, true);
            if (name == "GetHashCode") return platform(P::Hash, integer, {}, true);
        }
        if (shape.end({0x20, 0, 6})) {
            if (name == "get_MajorRevision") return platform(P::MajorRevision, integer, {}, true);
            if (name == "get_MinorRevision") return platform(P::MinorRevision, integer, {}, true);
        }
        if (name == "ToString") {
            if (shape.end({0x20, 0, 0x0e})) return platform(P::Format, text, {}, true);
            return shape.end({0x20, 1, 0x0e, 8}) && platform(P::Format, text, {integer}, true);
        }
        if (name == "CompareTo" && shape.end({0x20, 1, 8, 0x1c})) return platform(P::Compare, integer, {object}, true);
        if (name == "Equals" && shape.end({0x20, 1, 2, 0x1c})) return platform(P::Equals, integer, {object}, true);
        const auto same = [&] {
            uint32_t ref = 0;
            return shape.take({0x12}) && shape.type_ref(ref) && ref == owner.token;
        };
        if (name == "CompareTo") return shape.take({0x20, 1, 8}) && same() && shape.end() &&
                                       platform(P::Compare, integer, {owner}, true);
        if (name == "Equals") return shape.take({0x20, 1, 2}) && same() && shape.end() &&
                                    platform(P::Equals, integer, {owner}, true);
        if (!shape.take({0, 2, 2}) || !same() || !same() || !shape.end()) return false;
        if (name == "op_Equality") return platform(P::Equal, integer, {owner, owner});
        if (name == "op_Inequality") return platform(P::NotEqual, integer, {owner, owner});
        if (name == "op_LessThan") return platform(P::Less, integer, {owner, owner});
        if (name == "op_LessThanOrEqual") return platform(P::LessEqual, integer, {owner, owner});
        if (name == "op_GreaterThan") return platform(P::Greater, integer, {owner, owner});
        return name == "op_GreaterThanOrEqual" && platform(P::GreaterEqual, integer, {owner, owner});
    }
    if (system) {
        uint32_t ref = 0;
        if (name == ".ctor") {
            return shape.take({0x20, 2, 1, 0x11}) && shape.runtime("PlatformID") && shape.take({0x12}) &&
                   shape.runtime("Version", "System", &ref) && shape.end() &&
                   platform(P::NewSystem, {}, {integer, {Kind::AppDomain, ref}}, true);
        }
        if (name == "get_Version" && shape.take({0x20, 0, 0x12}) &&
            shape.runtime("Version", "System", &ref) && shape.end()) {
            return platform(P::SystemVersion, {Kind::AppDomain, ref}, {}, true);
        }
        if (name == "get_Platform" && shape.take({0x20, 0, 0x11}) && shape.runtime("PlatformID") && shape.end()) {
            return platform(P::SystemPlatform, integer, {}, true);
        }
        if (shape.end({0x20, 0, 0x0e})) {
            if (name == "get_ServicePack") return platform(P::ServicePack, text, {}, true);
            if (name == "get_VersionString" || name == "ToString") return platform(P::SystemText, text, {}, true);
        }
        if (shape.end({0, 0, 2})) {
            for (const auto item : {u"Windows", u"Browser", u"Wasi", u"Linux", u"Android", u"FreeBSD", u"IOS",
                                    u"MacCatalyst", u"MacOS", u"TvOS", u"WatchOS"}) {
                const std::u16string_view value(item);
                if (name.size() == value.size() + 2 && name.substr(0, 2) == "Is" &&
                    std::equal(value.begin(), value.end(), name.begin() + 2)) {
                    return bind(platform_name(value) ? Operation::True : Operation::False, integer, {}, false);
                }
            }
        }
        if (name == "IsOSPlatform" && shape.end({0, 1, 2, 0x0e})) return platform(P::IsPlatform, integer, {text});
        if (name == "IsWindowsVersionAtLeast" && shape.end({0, 4, 2, 8, 8, 8, 8})) {
            return platform(P::WindowsAtLeast, integer, {integer, integer, integer, integer});
        }
        // Non-matching platforms always fail the version gate. A matching
        // platform must supply its own version provider before being bound.
        if (shape.end({0, 4, 2, 8, 8, 8, 8}) &&
            ((name == "IsFreeBSDVersionAtLeast" && !platform_name(u"freebsd")) ||
             (name == "IsAndroidVersionAtLeast" && !platform_name(u"android")))) {
            return bind(Operation::False, integer, {integer, integer, integer, integer}, false);
        }
        if (shape.end({0, 3, 2, 8, 8, 8}) &&
            ((name == "IsIOSVersionAtLeast" && !platform_name(u"ios")) ||
             (name == "IsMacOSVersionAtLeast" && !platform_name(u"macos")) ||
             (name == "IsMacCatalystVersionAtLeast" && !platform_name(u"maccatalyst")) ||
             (name == "IsTvOSVersionAtLeast" && !platform_name(u"tvos")) ||
             (name == "IsWatchOSVersionAtLeast" && !platform_name(u"watchos")))) {
            return bind(Operation::False, integer, {integer, integer, integer}, false);
        }
        return name == "IsOSPlatformVersionAtLeast" && shape.end({0, 5, 2, 0x0e, 8, 8, 8, 8}) &&
               platform(P::PlatformAtLeast, integer, {text, integer, integer, integer, integer});
    }
    if (permission) {
        // The .NET 10 legacy CAS implementation has no active permissions.
        if (name == "get_Count" && shape.end({0x20, 0, 8})) return bind(Operation::PermissionZero, integer);
        if ((name == "IsUnrestricted" || name == "IsEmpty" || name == "get_IsReadOnly" ||
             name == "get_IsSynchronized") && shape.end({0x20, 0, 2})) {
            return bind(Operation::PermissionZero, integer);
        }
        return false;
    }
    if (setup) {
        if (name == "get_ApplicationBase" && shape.end({0x20, 0, 0x0e})) {
            return bind(Operation::ApplicationBase, text);
        }
        return name == "get_TargetFrameworkName" && shape.end({0x20, 0, 0x0e}) &&
               bind(Operation::Framework, text);
    }
    uint32_t token = 0;
    if (name == "GetCurrentThreadId" && shape.end({0, 0, 8})) {
        return bind(Operation::ThreadId, integer, {}, false);
    }
    if (name == "get_PermissionSet" && shape.take({0x20, 0, 0x12}) &&
        shape.runtime("PermissionSet", "System.Security", &token) && shape.end()) {
        return bind(Operation::PermissionSet, {Kind::AppDomain, token});
    }
    if (name == "SetPrincipalPolicy" && shape.take({0x20, 1, 1, 0x11}) &&
        shape.runtime("PrincipalPolicy", "System.Security.Principal") && shape.end()) {
        return bind(Operation::SetPrincipalPolicy, {}, {integer});
    }
    if (name == "get_MonitoringSurvivedProcessMemorySize" && shape.end({0, 0, 0x0a})) {
        return bind(Operation::Survived, {Kind::I64}, {}, false);
    }
    if (name == "get_MonitoringSurvivedMemorySize" && shape.end({0x20, 0, 0x0a})) {
        return bind(Operation::Survived, {Kind::I64});
    }
    if (name == "get_MonitoringTotalAllocatedMemorySize" && shape.end({0x20, 0, 0x0a})) {
        return bind(Operation::Allocated, {Kind::I64});
    }
    if (name == "get_CurrentDomain" && shape.take({0, 0, 0x12}) &&
        shape.runtime("AppDomain", "System", &token) && token == owner.token && shape.end()) {
        return bind(Operation::Current, owner, {}, false);
    }
    if (name == "get_SetupInformation" && shape.take({0x20, 0, 0x12}) &&
        shape.runtime("AppDomainSetup", "System", &token) && shape.end()) {
        return bind(Operation::Setup, {Kind::AppDomain, token});
    }
    if (name == "CreateDomain" && shape.take({0, 1, 0x12}) &&
        shape.runtime("AppDomain", "System", &token) && token == owner.token && shape.end({0x0e})) {
        return bind(Operation::Create, owner, {text}, false);
    }
    if (name == "Unload" && shape.take({0, 1, 1, 0x12}) &&
        shape.runtime("AppDomain", "System", &token) && token == owner.token && shape.end()) {
        return bind(Operation::Unload, {}, {owner}, false);
    }
    if (name == "GetData" && shape.end({0x20, 1, 0x1c, 0x0e})) return bind(Operation::GetData, object, {text});
    if (name == "SetData" && shape.end({0x20, 2, 1, 0x0e, 0x1c})) return bind(Operation::SetData, {}, {text, object});
    if (name == "ApplyPolicy" && shape.end({0x20, 1, 0x0e, 0x0e})) return bind(Operation::Policy, text, {text});
    if (name == "get_Id" && shape.end({0x20, 0, 8})) return bind(Operation::DomainId, integer);
    if (name == "get_MonitoringIsEnabled" && shape.end({0, 0, 2})) return bind(Operation::True, integer, {}, false);
    if (name == "set_MonitoringIsEnabled" && shape.end({0, 1, 1, 2})) {
        return bind(Operation::Monitoring, {}, {integer}, false);
    }
    if (shape.end({0x20, 0, 2})) {
        if (name == "get_IsFullyTrusted" || name == "get_IsHomogenous" || name == "IsDefaultAppDomain") {
            return bind(Operation::True, integer);
        }
        if (name == "IsFinalizingForUnload" || name == "get_ShadowCopyFiles") return bind(Operation::False, integer);
    }
    if (shape.end({0x20, 0, 0x0e})) {
        if (name == "ToString") return bind(Operation::Describe, text);
        if (name == "get_FriendlyName") return bind(Operation::Friendly, text);
        if (name == "get_BaseDirectory") return bind(Operation::BaseDirectory, text);
        if (name == "get_RelativeSearchPath" || name == "get_DynamicDirectory") return bind(Operation::NullString, text);
    }
    if ((name == "ClearPrivatePath" || name == "ClearShadowCopyPath" || name == "SetShadowCopyFiles") &&
        shape.end({0x20, 0, 1})) return bind(Operation::Legacy, {});
    if ((name == "AppendPrivatePath" || name == "SetCachePath" || name == "SetDynamicBase" ||
         name == "SetShadowCopyPath") && shape.end({0x20, 1, 1, 0x0e})) return bind(Operation::Legacy, {}, {text});
    return false;
}

// These synchronous scheduler hints neither park a managed wait nor release
// VM ownership. Sleep(0) and SwitchToThread have distinct Windows semantics.
uint32_t AppDomainState::thread_yield() {
#if defined(_WIN32)
    return static_cast<uint32_t>(::SwitchToThread());
#else
    throw StorageError{5, "thread yield service unavailable"};
#endif
}

void AppDomainState::thread_sleep_zero() {
#if defined(_WIN32)
    ::Sleep(0);
#else
    throw StorageError{5, "zero duration sleep service unavailable"};
#endif
}

void AppDomainState::thread_spin_batch(uint32_t iterations) {
    if (iterations > spin_batch_size) throw StorageError{3, "invalid spin batch size"};
#if defined(_WIN32)
    // A processor pause does not hand the thread to the OS scheduler.
    for (uint32_t i = 0; i < iterations; ++i) YieldProcessor();
#else
    throw StorageError{5, "processor spin service unavailable"};
#endif
}

uint32_t AppDomainState::managed_thread_id() {
    const auto id = threading::managed_thread_id();
    if (!id) throw StorageError{7, "managed thread identity limit"};
    return id;
}

Number AppDomainState::invoke(const Call& call, uint32_t receiver, Number first, Number second,
                              StringPool& strings, const Image& image, uint64_t allocated, uint64_t survived) {
    const auto op = static_cast<Operation>(call.id);
    if (call.signature.instance) {
        if (!receiver) throw StorageError{6, "System.NullReferenceException"};
        const bool setup = op == Operation::Framework || op == Operation::ApplicationBase;
        if (op == Operation::PermissionZero) {
            if (receiver < 0x40000000u || receiver >= next_permission_) {
                throw StorageError{5, "invalid permission set receiver"};
            }
        } else if (setup ? receiver < 2 || receiver >= next_setup_ : receiver != current_domain) {
            throw StorageError{5, "invalid domain receiver"};
        }
    }
    const auto require = [&] {
        if (!first.bits) throw StorageError{6, "System.ArgumentNullException"};
    };
    switch (op) {
    case Operation::Current: return {Kind::AppDomain, current_domain};
    case Operation::DomainId: return {Kind::I32, current_domain};
    case Operation::Describe: return {Kind::String, describe(receiver, strings, image)};
    case Operation::ThreadId: return {Kind::I32, managed_thread_id()};
    case Operation::SetPrincipalPolicy:
        principal_policy_ = static_cast<uint32_t>(first.bits);
        return {};
    case Operation::PermissionSet:
        if (next_permission_ == UINT32_MAX) throw StorageError{7, "permission set identity limit"};
        return {Kind::AppDomain, next_permission_++};
    case Operation::PermissionZero: return {Kind::I32, 0};
    case Operation::Allocated: return {Kind::I64, allocated};
    case Operation::Survived: return {Kind::I64, survived};
    case Operation::BaseDirectory: case Operation::ApplicationBase: {
        // An explicitly configured embedded value is visible to both APIs.
        // Never fall back to the host executable's working directory.
        const auto it = data_.find(u"APP_CONTEXT_BASE_DIRECTORY");
        if (it == data_.end() || it->second.kind != Kind::String) {
            throw StorageError{5, "embedded application base is not configured"};
        }
        return it->second;
    }
    case Operation::Setup:
        if (next_setup_ == version_tag) throw StorageError{7, "domain setup identity limit"};
        return {Kind::AppDomain, next_setup_++};
    case Operation::Framework:
        if (!framework_read_) {
            framework_ = framework_name(strings, image);
            framework_read_ = true;
        }
        return {Kind::String, framework_};
    case Operation::Friendly:
        if (!friendly_name_) friendly_name_ = domain_metadata_string(strings, image.assembly_name);
        return {Kind::String, friendly_name_};
    case Operation::True: return {Kind::I32, 1};
    case Operation::False: return {Kind::I32, 0};
    case Operation::NullString: return {Kind::String, 0};
    case Operation::Legacy: return {};
    case Operation::Monitoring:
        if (!first.bits) throw StorageError{6, "System.ArgumentException"};
        return {};
    case Operation::Policy:
        require();
        if (strings.text(static_cast<uint32_t>(first.bits)).empty()) throw StorageError{6, "System.ArgumentException"};
        return first;
    case Operation::Create:
        require();
        throw StorageError{6, "System.PlatformNotSupportedException"};
    case Operation::Unload:
        require();
        throw StorageError{6, "System.CannotUnloadAppDomainException"};
    case Operation::GetData:
    case Operation::SetData: {
        if (!first.bits) throw DomainFailure{"System.ArgumentNullException", u"name"};
        const auto& key = strings.text(static_cast<uint32_t>(first.bits));
        const auto it = data_.find(key);
        if (op == Operation::GetData) return it == data_.end() ? Number{Kind::Object, 0} : it->second;
        if (!second.bits) {
            if (it != data_.end()) {
                key_units_ -= it->first.size();
                data_.erase(it);
            }
            return {};
        }
        if (second.kind != Kind::Object && second.kind != Kind::Array && second.kind != Kind::String) {
            throw StorageError{5, "unsupported domain data value"};
        }
        if (it != data_.end()) {
            it->second = second;
        } else {
            if (data_.size() >= 65536 || key.size() > 1048576 - key_units_) {
                throw StorageError{7, "domain data limit"};
            }
            data_.emplace(key, second);
            key_units_ += key.size();
        }
        return {};
    }
    default: throw StorageError{5, "invalid domain operation"};
    }
}

uint32_t AppDomainState::add_version(std::array<int32_t, 4> value) {
    if (versions_.size() >= max_versions) throw StorageError{7, "version limit"};
    versions_.push_back(value);
    return version_tag + static_cast<uint32_t>(versions_.size() - 1);
}

uint32_t AppDomainState::read_version(std::u16string_view text, bool attempt) {
    try {
        return add_version(parse_version(text));
    } catch (const DomainFailure&) {
        if (!attempt) throw;
    } catch (const StorageError& error) {
        if (!attempt || error.status != 6) throw;
    }
    return 0;
}

bool AppDomainState::version_handle(uint32_t id) const {
    return id >= version_tag && id - version_tag < versions_.size();
}

bool AppDomainState::system_handle(uint32_t id) const {
    return id >= system_tag && id - system_tag < systems_.size();
}

const std::array<int32_t, 4>& AppDomainState::version_fields(uint32_t id) const {
    if (!version_handle(id)) throw StorageError{3, "invalid version reference"};
    return versions_.at(id - version_tag);
}

uint32_t AppDomainState::version_field_count(uint32_t id) const {
    const auto& value = versions_.at(id - version_tag);
    return value[3] >= 0 ? 4u : value[2] >= 0 ? 3u : 2u;
}

std::u16string AppDomainState::version_text(uint32_t id, uint32_t count) const {
    const auto& value = versions_.at(id - version_tag);
    if (count > 4 || (count && value[count - 1] < 0)) throw DomainFailure{"System.ArgumentException", u"fieldCount"};
    std::u16string text;
    for (uint32_t i = 0; i < count; ++i) {
        if (i) text.push_back(u'.');
        const auto part = std::to_string(value[i]);
        text.append(part.begin(), part.end());
    }
    return text;
}

uint32_t AppDomainState::format_version(uint32_t id, uint32_t count, StringPool& strings) const {
    return strings.create(version_text(id, count));
}

uint32_t AppDomainState::format_framework(uint32_t receiver, StringPool& strings) {
    auto& entry = frameworks_.at(receiver - framework_tag);
    if (!entry.full_name) {
        std::u16string full = strings.text(entry.identifier);
        full += u",Version=v";
        full += version_text(entry.version, version_field_count(entry.version));
        if (!strings.text(entry.profile).empty()) {
            full += u",Profile=";
            full += strings.text(entry.profile);
        }
        entry.full_name = strings.create(full);
    }
    return entry.full_name;
}

uint32_t AppDomainState::format_system(uint32_t id, StringPool& strings) {
    auto& data = systems_.at(id - system_tag);
    if (!data.description) {
        constexpr const char16_t* names[] = {u"Microsoft Win32S", u"Microsoft Windows 98", u"Microsoft Windows NT",
            u"Microsoft Windows CE", u"Unix", u"Xbox", u"Mac OS X", u"Other"};
        const auto& value = versions_.at(data.version - version_tag);
        std::u16string text = data.platform == 1 && value[0] == 4 && value[1] == 0
            ? u"Microsoft Windows 95" : names[data.platform];
        text.push_back(u' ');
        text += version_text(data.version, version_field_count(data.version));
        data.description = strings.create(text);
    }
    return data.description;
}

Number AppDomainState::platform(const Call& call, uint32_t receiver, const std::array<uint32_t, 5>& args,
                                Kind first_kind, StringPool& strings) {
    using P = PlatformOp;
    const auto op = static_cast<P>(call.id & ~domain_platform_tag);
    if (call.signature.instance && call.owner.kind != Kind::OSPlatform &&
        call.builtin != Builtin::AppDomainCtor && !receiver) {
        throw StorageError{6, "System.NullReferenceException"};
    }
    const auto version = [&](uint32_t id) -> const Version& { return versions_.at(id - version_tag); };
    const auto add_system = [&](uint32_t platform_id, uint32_t version_id) {
        if (systems_.size() >= max_versions) throw StorageError{7, "operating system limit"};
        systems_.push_back({platform_id, version_id});
        return system_tag + static_cast<uint32_t>(systems_.size() - 1);
    };
    const auto number = [](uint32_t bits) { return Number{Kind::I32, bits}; };
    switch (op) {
    case P::ParseFramework:
    case P::NewFramework: {
        if (frameworks_.size() >= max_versions) throw StorageError{7, "framework name limit"};
        if (!args[0]) throw DomainFailure{"System.ArgumentNullException",
                                          op == P::NewFramework ? u"identifier" : u"frameworkName"};
        Framework item{};
        if (op == P::ParseFramework) {
            const auto parsed = parse_framework(strings.text(args[0]));
            const std::u16string profile(parsed.profile);
            item.identifier = strings.create(parsed.identifier);
            item.profile = strings.create(profile);
            item.version = add_version(parsed.version);
        } else {
            const auto identifier = configuration_text::trim(strings.text(args[0]));
            if (identifier.empty()) throw DomainFailure{"System.ArgumentException", u"identifier"};
            if (!args[1]) throw DomainFailure{"System.ArgumentNullException", u"version"};
            if (args[1] - version_tag >= versions_.size()) throw StorageError{3, "invalid framework version"};
            item.identifier = strings.create(identifier);
            item.profile = strings.create(args[2] ? configuration_text::trim(strings.text(args[2])) : u"");
            item.version = args[1];
        }
        frameworks_.push_back(item);
        return {Kind::AppDomain, framework_tag + static_cast<uint32_t>(frameworks_.size() - 1)};
    }
    case P::FrameworkVersion: return {Kind::AppDomain, frameworks_.at(receiver - framework_tag).version};
    case P::FrameworkProfile: return {Kind::String, frameworks_.at(receiver - framework_tag).profile};
    case P::FrameworkIdentifier: return {Kind::String, frameworks_.at(receiver - framework_tag).identifier};
    case P::FrameworkName: return {Kind::String, format_framework(receiver, strings)};
    case P::FrameworkEqual:
    case P::FrameworkNotEqual: {
        const auto left = call.signature.instance ? receiver : args[0];
        const auto right = call.signature.instance ? args[0] : args[1];
        bool same = left == right;
        if (!same && left && right) {
            const auto& a = frameworks_.at(left - framework_tag);
            const auto& b = frameworks_.at(right - framework_tag);
            same = strings.equal(a.identifier, b.identifier) && strings.equal(a.profile, b.profile) &&
                   version(a.version) == version(b.version);
        }
        return number(op == P::FrameworkEqual ? same : !same);
    }
    case P::Windows: case P::OSX: case P::Linux: case P::FreeBSD: {
        constexpr const char16_t* names[] = {u"WINDOWS", u"OSX", u"LINUX", u"FREEBSD"};
        const auto index = static_cast<uint32_t>(op) - static_cast<uint32_t>(P::Windows);
        auto& id = platform_names_.at(index);
        if (!id) id = strings.create(names[index]);
        return {Kind::OSPlatform, id};
    }
    case P::CreatePlatform:
        if (!args[0]) throw DomainFailure{"System.ArgumentNullException", u"osPlatform"};
        if (strings.text(args[0]).empty()) throw DomainFailure{"System.ArgumentException", u"osPlatform"};
        return {Kind::OSPlatform, args[0]};
    case P::OSDescription:
        if (!os_description_) {
            if (!current_system_) current_system_ = add_system(2, add_version(windows_version()));
            const auto version_id = systems_.at(current_system_ - system_tag).version;
            os_description_ = strings.create(u"Microsoft Windows " + version_text(version_id, 3));
        }
        return {Kind::String, os_description_};
    case P::PlatformEqual: case P::PlatformNotEqual: case P::PlatformEquals: {
        const auto left = call.signature.instance ? receiver : args[0];
        auto right = call.signature.instance ? args[0] : args[1];
        if (call.signature.instance && call.signature.parameters.front().kind == Kind::Object) {
            if (first_kind != Kind::BoxedOSPlatform || !right) return number(0);
            --right;
        }
        const bool equal = left == right || (left && right &&
            compare_char_text(strings.text(left), strings.text(right), true) == 0);
        return number(op == P::PlatformNotEqual ? !equal : equal);
    }
    case P::PlatformText: return {Kind::String, receiver ? receiver : strings.create(u"")};
    case P::PlatformHash: return number(receiver ? ordinal_string_hash(strings.text(receiver), true) : 0u);
    case P::MatchesPlatform:
        if (!args[0]) throw DomainFailure{"System.ArgumentNullException", u"platform"};
        return number(platform_name(strings.text(args[0])));
    case P::ParseVersion:
        if (!args[0]) throw DomainFailure{"System.ArgumentNullException", u"input"};
        return {Kind::AppDomain, add_version(parse_version(strings.text(args[0])))};
    case P::NewVersion: {
        constexpr const char16_t* fields[] = {u"major", u"minor", u"build", u"revision"};
        Version value{0, 0, -1, -1};
        for (size_t i = 0; i < call.signature.parameters.size(); ++i) {
            if (args[i] > INT32_MAX) throw DomainFailure{"System.ArgumentOutOfRangeException", fields[i]};
            value[i] = static_cast<int32_t>(args[i]);
        }
        return {Kind::AppDomain, add_version(value)};
    }
    case P::Major: case P::Minor: case P::Build: case P::Revision:
        return number(static_cast<uint32_t>(version(receiver)[static_cast<uint32_t>(op) - static_cast<uint32_t>(P::Major)]));
    case P::MajorRevision: case P::MinorRevision: {
        const auto bits = static_cast<uint32_t>(version(receiver)[3]);
        const auto part = op == P::MajorRevision ? bits >> 16 : bits & 0xffffu;
        return number((part ^ 0x8000u) - 0x8000u);
    }
    case P::Format: {
        const auto count = call.signature.parameters.empty() ? version_field_count(receiver) : args[0];
        return {Kind::String, format_version(receiver, count, strings)};
    }
    case P::Hash: {
        const auto& v = version(receiver);
        return number(((v[0] & 15u) << 28) | ((v[1] & 255u) << 20) | ((v[2] & 255u) << 12) | (v[3] & 4095u));
    }
    case P::Compare: case P::Equals: case P::Equal: case P::NotEqual:
    case P::Less: case P::LessEqual: case P::Greater: case P::GreaterEqual: {
        const auto left = call.signature.instance ? receiver : args[0];
        const auto right = call.signature.instance ? args[0] : args[1];
        if (call.signature.instance && call.signature.parameters.front().kind == Kind::Object && right &&
            (first_kind != Kind::AppDomain || right < version_tag || right - version_tag >= versions_.size())) {
            if (op == P::Compare) throw DomainFailure{"System.ArgumentException", u"version"};
            return number(0);
        }
        const int cmp = left == right ? 0 : !left ? -1 : !right ? 1 :
                        version(left) < version(right) ? -1 : version(right) < version(left) ? 1 : 0;
        if (op == P::Compare) return number(static_cast<uint32_t>(cmp));
        if (op == P::NotEqual) return number(cmp != 0);
        if (op == P::Less) return number(cmp < 0);
        if (op == P::LessEqual) return number(cmp <= 0);
        if (op == P::Greater) return number(cmp > 0);
        if (op == P::GreaterEqual) return number(cmp >= 0);
        return number(cmp == 0);
    }
    case P::NewSystem:
        if (args[0] >= 8) throw DomainFailure{"System.ArgumentOutOfRangeException", u"platform"};
        if (!args[1]) throw DomainFailure{"System.ArgumentNullException", u"version"};
        return {Kind::AppDomain, add_system(args[0], args[1])};
    case P::SystemVersion: return {Kind::AppDomain, systems_.at(receiver - system_tag).version};
    case P::SystemPlatform: return number(systems_.at(receiver - system_tag).platform);
    case P::ServicePack: return {Kind::String, strings.create(u"")};
    case P::SystemText: return {Kind::String, format_system(receiver, strings)};
    case P::CurrentSystem:
        if (!current_system_) current_system_ = add_system(2, add_version(windows_version()));
        return {Kind::AppDomain, current_system_};
    case P::IsPlatform: case P::WindowsAtLeast: case P::PlatformAtLeast: {
        const auto offset = op == P::WindowsAtLeast ? 0u : 1u;
        if (offset && !args[0]) throw DomainFailure{"System.ArgumentNullException", u"platform"};
        if (!(offset ? platform_name(strings.text(args[0])) : platform_name(u"windows"))) return number(0);
        if (op == P::IsPlatform) return number(1);
        Version minimum{};
        for (uint32_t i = 0; i < 4; ++i) minimum[i] = static_cast<int32_t>(args[offset + i]);
        return number(windows_version() >= minimum);
    }
    case P::Newline:
#if defined(_WIN32)
        if (!newline_) newline_ = strings.create(u"\r\n");
#else
        if (!newline_) newline_ = strings.create(u"\n");
#endif
        return {Kind::String, newline_};
    case P::Process64: return number(sizeof(void*) == 8);
    case P::System64: {
        const auto arch = architecture(true);
        return number(arch == 1 || arch == 3);
    }
    case P::ProcessArchitecture: case P::SystemArchitecture:
        return number(architecture(op == P::SystemArchitecture));
    case P::RuntimeId:
#if defined(_WIN32)
        if (architecture(false) == 0) return {Kind::String, strings.create(u"win-x86")};
        if (architecture(false) == 1) return {Kind::String, strings.create(u"win-x64")};
        if (architecture(false) == 3) return {Kind::String, strings.create(u"win-arm64")};
#elif defined(__EMSCRIPTEN__) && defined(__wasm32__)
        return {Kind::String, strings.create(u"browser-wasm")};
#endif
        throw StorageError{5, "runtime identifier unavailable"};
    case P::PageSize:
#if defined(_WIN32)
        {
            SYSTEM_INFO info{};
            GetSystemInfo(&info);
            return number(info.dwPageSize);
        }
#elif defined(__wasm32__)
        return number(65536); // WebAssembly linear memory page.
#elif defined(_SC_PAGESIZE)
        return number(static_cast<uint32_t>(sysconf(_SC_PAGESIZE)));
#else
        throw StorageError{5, "page size unavailable"};
#endif
    case P::ProcessId:
#if defined(_WIN32)
        return number(GetCurrentProcessId());
#elif (defined(__unix__) || defined(__APPLE__)) && !defined(__wasm32__)
        return number(static_cast<uint32_t>(getpid()));
#else
        throw StorageError{5, "no independent process identity"};
#endif
    case P::Ticks: case P::LongTicks: {
#if defined(_WIN32)
        const auto ticks = GetTickCount64();
#elif defined(__EMSCRIPTEN__)
        const auto ticks = static_cast<uint64_t>(emscripten_get_now());
#else
        const auto ticks = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
        return op == P::Ticks ? number(static_cast<uint32_t>(ticks)) : Number{Kind::I64, ticks};
    }
    }
    throw StorageError{5, "invalid platform operation"};
}

uint32_t AppDomainState::describe(uint32_t receiver, StringPool& strings, const Image& image) {
    if (receiver >= framework_tag && receiver < 0x40000000u) return format_framework(receiver, strings);
    if (receiver >= system_tag && receiver < framework_tag) return format_system(receiver, strings);
    if (receiver >= version_tag && receiver < system_tag) {
        return format_version(receiver, version_field_count(receiver), strings);
    }
    if (!friendly_name_) friendly_name_ = domain_metadata_string(strings, image.assembly_name);
    std::u16string text = u"Name:";
    text += strings.text(friendly_name_);
#ifdef _WIN32
    text += u'\r';
#endif
    text += u"\nThere are no context policies.";
    return strings.create(text);
}

void AppDomainState::append_roots(std::vector<uint64_t>& roots) const {
    for (const auto& item : data_) {
        const auto& value = item.second;
        if (value.kind == Kind::Object || value.kind == Kind::Array) roots.push_back(value.bits);
    }
}

}  // namespace novaclr::vm::typed
