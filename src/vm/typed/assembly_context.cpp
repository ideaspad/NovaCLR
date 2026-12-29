#include "vm/typed/assembly_context.h"

#include "metadata/assembly_refs.h"
#include "metadata/type_spec.h"
#include "vm/managed_calls.h"
#include "vm/typed/appdomain.h"
#include "vm/typed/binary.h"
#include "vm/typed/delegate_bind.h"
#include "vm/typed/delegates.h"
#include "vm/typed/finalization.h"
#include "vm/typed/io_record.h"
#include "vm/typed/storage.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <set>

namespace novaclr::vm::typed {
namespace {

enum class Op : uint32_t {
    NewContext = context_named_ctor, Default, ContextName, Collectible, Current, Enter, EnterAssembly, Dispose,
    GetContext, Executing, FullName, IsDynamic, Location, LoadName, LoadBytes,
    ResolveArgs, LoadedArgs, EventName, EventAssembly, Equal, NotEqual,
    DomainAssemblies, ReflectionOnly, AllContexts, InContext, ToArray, Contains, Count, Any,
    BaseLoad, BaseNativeLoad, Describe, ProfileRoot, ProfileStart,
    NewName, SimpleName, DisplayName, LoadAssemblyName,
    GetName, MatchNames, NameVersion, NameCulture,
    Finalize = context_finalizer, Unload = context_unload, BaseCtor = context_base_ctor,
    LoadStream = context_load_stream
};

// Handles are meaningful only inside the owning image. The three families
// are disjoint even when the verifier sees a null through a branch merge.
constexpr uint32_t first_context = 1;
// Arrays can flow through IEnumerable<T>. Keep snapshots and lazy queries
// disjoint even after a branch merge has widened the static reference type.
constexpr uint32_t first_query = 0x01000000u;
constexpr uint32_t entry_assembly = embedded_assembly;
constexpr uint32_t first_event = 0x20000000u;
constexpr uint32_t first_name = 0x40000000u;
constexpr size_t max_items = 65536;
constexpr uint32_t subscription = 0x80000000u;

struct DomainEvent {
    std::string_view name;
    std::string_view handler;
    AssemblyEvent event;
};

constexpr DomainEvent domain_events[] = {
    {"AssemblyLoad", "AssemblyLoadEventHandler", AssemblyEvent::Loaded},
    {"AssemblyResolve", "ResolveEventHandler", AssemblyEvent::Resolve},
    {"ReflectionOnlyAssemblyResolve", "ResolveEventHandler", AssemblyEvent::ResolveReflection},
    {"TypeResolve", "ResolveEventHandler", AssemblyEvent::ResolveType},
    {"ResourceResolve", "ResolveEventHandler", AssemblyEvent::ResolveResource},
    {"DomainUnload", "EventHandler", AssemblyEvent::DomainUnload},
    {"ProcessExit", "EventHandler", AssemblyEvent::ProcessExit},
    {"UnhandledException", "UnhandledExceptionEventHandler", AssemblyEvent::Unhandled}
};

bool bind_event(const BindingRequest& request, Type owner, Call& result) {
    const bool remove = request.name.substr(0, 7) == "remove_";
    const auto name = request.name.substr(remove ? 7 : 4);
    auto shape = request.shape;
    if (!shape.take({0x20, 1, 1})) return false;
    const auto bind = [&](AssemblyEvent event, Type handler) {
        const auto id = subscription | (static_cast<uint32_t>(event) << 1) | (remove ? 1u : 0u);
        result = {{{}, {handler}, true}, owner, request.token, Builtin::AssemblyContext, id};
        return true;
    };
    if (owner.kind == Kind::AppDomain) {
        if (name == "FirstChanceException") {
            if (!shape.take({0x15, 0x12}) || !shape.runtime("EventHandler`1") ||
                !shape.take({1, 0x12}) ||
                !shape.runtime("FirstChanceExceptionEventArgs", "System.Runtime.ExceptionServices") ||
                !shape.end()) return false;
            const auto handler = first_chance_delegate_spec(request.module);
            return handler.kind == Kind::Delegate && bind(AssemblyEvent::FirstChance, handler);
        }
        for (const auto& event : domain_events) {
            if (event.name != name) continue;
            uint32_t ref = 0;
            return shape.take({0x12}) && shape.runtime(event.handler, "System", &ref) && shape.end() &&
                   bind(event.event, {Kind::Delegate, ref});
        }
    } else if (loader_context_ref(request.module, owner.token & 0xffffffu)) {
        uint32_t ref = 0;
        if (name == "Resolving" || name == "ResolvingUnmanagedDll") {
            const bool native = name == "ResolvingUnmanagedDll";
            if (!shape.take({0x15, 0x12}) || !shape.runtime("Func`3") || !shape.take({3, 0x12})) return false;
            if (native) {
                if (!shape.runtime("Assembly", "System.Reflection") || !shape.end({0x0e, 0x18})) return false;
            } else if (!shape.type_ref(ref) || ref != owner.token || !shape.take({0x12}) ||
                       !shape.runtime("AssemblyName", "System.Reflection") || !shape.take({0x12}) ||
                       !shape.runtime("Assembly", "System.Reflection") || !shape.end()) return false;
            const auto handler = resolving_delegate_spec(request.module, native);
            return handler.kind == Kind::Delegate &&
                   bind(native ? AssemblyEvent::ResolvingNative : AssemblyEvent::Resolving, handler);
        }
        if (name != "Unloading") return false;
        if (!shape.take({0x15, 0x12}) || !shape.runtime("Action`1") || !shape.take({1, 0x12}) ||
            !shape.type_ref(ref) || ref != owner.token || !shape.end()) return false;
        const auto action = unloading_delegate_spec(request.module);
        return action.kind == Kind::Delegate && bind(AssemblyEvent::Unloading, action);
    }
    return false;
}

bool simple_identity(std::u16string_view value) {
    return !value.empty() && value.size() <= 1024 &&
           value.find_first_not_of(u"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") ==
               std::u16string::npos;
}

[[noreturn]] void invalid_identity() {
    throw StorageError{6, "System.IO.FileLoadException"};
}

bool identity_space(char16_t c) {
    return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r';
}

// Consume one field and leave its separator to the caller. A quoted empty
// token has meaning for Culture and PublicKeyToken; a missing token does not.
std::u16string read_identity_field(std::u16string_view& text) {
    while (!text.empty() && identity_space(text.front())) text.remove_prefix(1);
    if (text.empty()) invalid_identity();
    const char16_t quote = text.front() == u'"' || text.front() == u'\'' ? text.front() : 0;
    if (quote) text.remove_prefix(1);
    std::u16string value;
    while (!text.empty()) {
        auto c = text.front();
        if (!quote && (c == u',' || c == u'=')) break;
        text.remove_prefix(1);
        if (quote && c == quote) {
            while (!text.empty() && identity_space(text.front())) text.remove_prefix(1);
            if (!text.empty() && text.front() != u',' && text.front() != u'=') invalid_identity();
            return value;
        }
        if (!quote && (c == u'"' || c == u'\'')) invalid_identity();
        if (c == u'\\') {
            if (text.empty()) invalid_identity();
            c = text.front();
            text.remove_prefix(1);
            switch (c) {
            case u',': case u'=': case u'\\': case u'"': case u'\'': break;
            case u't': c = u'\t'; break;
            case u'r': c = u'\r'; break;
            case u'n': c = u'\n'; break;
            default: invalid_identity();
            }
        }
        value.push_back(c);
    }
    if (quote) invalid_identity();
    while (!value.empty() && identity_space(value.back())) value.pop_back();
    if (value.empty()) invalid_identity();
    return value;
}

// Metadata stores a raw UTF-8 name. Reflection receives UTF-16. Only ASCII
// delimiters need escaping, so both use the same reversible projection.
template<class Char>
std::basic_string<Char> display_simple(std::basic_string_view<Char> name) {
    const bool quote = !name.empty() && (identity_space(name.front()) || identity_space(name.back()) ||
        name.find('"') != name.npos || name.find('\'') != name.npos);
    std::basic_string<Char> result;
    if (quote) result.push_back('"');
    for (auto c : name) {
        switch (c) {
        case ',': case '=': case '\\': case '"': case '\'': result.push_back('\\'); break;
        case '\t': result.push_back('\\'); c = 't'; break;
        case '\r': result.push_back('\\'); c = 'r'; break;
        case '\n': result.push_back('\\'); c = 'n'; break;
        }
        result.push_back(c);
    }
    if (quote) result.push_back('"');
    return result;
}

// Only normalize the spelling of an ASCII assembly culture. No parent
// lookup, locale database or process culture participates in this key.
std::u16string assembly_culture(std::u16string_view text) {
    if (compare_char_text(text, u"neutral", true) == 0) return u"neutral";
    std::u16string result(text);
    size_t begin = 0;
    for (size_t index = 0; begin < result.size(); ++index) {
        const auto end = std::min(result.find(u'-', begin), result.size());
        const auto size = end - begin;
        const bool language = index == 0 && (size == 2 || size == 3);
        const bool script = index == 1 && size == 4;
        const bool region = index > 0 && size == 2 && end == result.size();
        const bool numeric = index > 0 && size == 3 && end == result.size();
        // Preserve opaque identifiers beyond the supported tag shapes.
        if (!language && !script && !region && !numeric) return std::u16string(text);
        for (size_t i = begin; i < end; ++i) {
            auto& c = result[i];
            if (numeric && c >= u'0' && c <= u'9') continue;
            if (c >= u'A' && c <= u'Z') c = static_cast<char16_t>(c + 32);
            if (numeric || c < u'a' || c > u'z') return std::u16string(text);
            if (region || (script && i == begin)) c = static_cast<char16_t>(c - 32);
        }
        begin = end + 1;
    }
    return result;
}

struct DisplayName {
    std::u16string simple;
    std::array<uint16_t, 4> version{};
    size_t components = 0;
    std::u16string culture;
    std::u16string token;

    // FullName preserves omitted properties. A request sent to the loader
    // supplies neutral culture and the null token when not specified.
    std::u16string display(bool resolving = false) const {
        auto result = display_simple<char16_t>(simple);
        if (components) result.append(u", Version=");
        for (size_t i = 0; i < components; ++i) {
            if (i) result.push_back(u'.');
            for (const auto c : std::to_string(version[i])) result.push_back(static_cast<char16_t>(c));
        }
        if (resolving || !culture.empty())
            result.append(u", Culture=").append(culture.empty() ? u"neutral" : culture);
        if (resolving || !token.empty()) {
            result.append(u", PublicKeyToken=");
            if (token.empty()) result.append(u"null");
            for (const auto c : token)
                result.push_back(c >= u'A' && c <= u'F' ? static_cast<char16_t>(c + 32) : c);
        }
        return result;
    }

    // A resolver authorizes the requested spelling. Omitted and explicitly
    // null tokens identify the same unsigned request, but an explicit
    // neutral culture is distinct from an omitted culture in this cache.
    std::u16string resolver_key() const {
        auto key = *this;
        if (key.token == u"null") key.token = {};
        return key.display();
    }
};

void parse_version(DisplayName& name, std::u16string_view text) {
    // The two high components are mandatory. Validate every component
    // before dropping an unspecified build or revision (0xffff).
    for (;;) {
        const auto dot = text.find(u'.');
        const auto digits = text.substr(0, dot);
        if (digits.empty() || name.components == name.version.size()) invalid_identity();
        uint32_t value = 0;
        for (const auto c : digits) {
            if (c < u'0' || c > u'9') invalid_identity();
            value = value * 10 + (c - u'0');
            if (value > UINT16_MAX) invalid_identity();
        }
        name.version[name.components++] = static_cast<uint16_t>(value);
        if (dot == text.npos) break;
        text.remove_prefix(dot + 1);
    }
    if (name.components < 2 || name.version[0] == UINT16_MAX || name.version[1] == UINT16_MAX) invalid_identity();
    if (name.version[2] == UINT16_MAX) {
        name.components = 2;
        name.version[2] = name.version[3] = 0;
    } else if (name.version[3] == UINT16_MAX) {
        name.components = 3;
        name.version[3] = 0;
    }
}

// Limit requests to the supported identity fields. Unknown properties must
// not silently reduce a qualified host registration to a simple lookup.
DisplayName parse_display_name(std::u16string_view name) {
    if (name.size() > 4096) throw StorageError{5, "unsupported assembly display name"};
    DisplayName result{};
    result.simple = read_identity_field(name);
    if (result.simple.empty()) invalid_identity();
    if (result.simple.size() > 1024 || result.simple.find_first_not_of(
            u"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-+,=\\\"' \t\r\n") != name.npos)
        throw StorageError{5, "unsupported assembly display name"};
    while (!name.empty()) {
        if (name.front() != u',') invalid_identity();
        name.remove_prefix(1);
        const auto key = read_identity_field(name);
        if (key.empty() || name.empty() || name.front() != u'=') invalid_identity();
        name.remove_prefix(1);
        const auto value = read_identity_field(name);
        if (compare_char_text(key, u"Version", true) == 0) {
            if (result.components) invalid_identity();
            parse_version(result, value);
        } else if (compare_char_text(key, u"Culture", true) == 0) {
            if (!result.culture.empty()) invalid_identity();
            if (!value.empty() && !simple_identity(value)) throw StorageError{5, "unsupported assembly culture"};
            result.culture = value.empty() ? u"neutral" : assembly_culture(value);
        } else if (compare_char_text(key, u"PublicKeyToken", true) == 0) {
            if (!result.token.empty()) invalid_identity();
            result.token = value.empty() || compare_char_text(value, u"null", true) == 0 ? u"null" : value;
            if (result.token != u"null" && (result.token.size() != 16 ||
                result.token.find_first_not_of(u"0123456789abcdefABCDEF") != name.npos)) invalid_identity();
        } else {
            throw StorageError{5, "unsupported assembly display name"};
        }
    }
    return result;
}

// The image reader appends a canonical identity suffix to the unescaped
// simple name. Start after that name and end at the last public-key marker
// so embedded delimiters do not become fields. Versions share a culture slot.
std::string_view stream_culture(const Image& image) {
    constexpr std::string_view marker = ", Culture=";
    const std::string_view identity = image.assembly_identity;
    const auto field = identity.find(marker, image.assembly_name.size());
    const auto end = identity.rfind(", PublicKey=");
    if (field == identity.npos || end == identity.npos || field + marker.size() >= end)
        throw StorageError{3, "invalid assembly culture field"};
    const auto value = identity.substr(field + marker.size(), end - field - marker.size());
    return value == "neutral" ? std::string_view{} : value;
}

bool compatible_loaded_name(const DisplayName& request, std::u16string_view definition) {
    // Owned images and the entry have already been admitted. Host registry
    // bindings and executable MemberRefs keep their separate identity policy.
    // A comma in the escaped simple name is data. Only a delimiter after
    // the complete encoded name can introduce the definition's version.
    const auto simple = display_simple<char16_t>(request.simple);
    if (definition.size() <= simple.size() || definition[simple.size()] != u',' ||
        compare_char_text(simple, definition.substr(0, simple.size()), true) != 0) return false;
    const auto actual = parse_display_name(definition);
    if (!request.components && request.culture.empty() && request.token.empty())
        return compare_char_text(actual.culture, u"neutral", true) == 0;
    const auto culture = request.culture.empty() ? std::u16string_view(u"neutral") : request.culture;
    return actual.version >= request.version && compare_char_text(culture, actual.culture, true) == 0 &&
           (actual.token == u"null" || compare_char_text(request.token, actual.token, true) == 0);
}

}  // namespace

uint32_t assembly_display_name(const Image& image, StringPool& strings) {
    // An Assembly definition stores the full key. A display name exposes
    // the same public-key token used for binding AssemblyRef rows.
    constexpr std::string_view suffix = ", PublicKey=null, Flags=0";
    const auto& name = image.assembly_identity;
    if (name.size() >= suffix.size() && !name.compare(name.size() - suffix.size(), suffix.size(), suffix)) {
        auto display = name.substr(0, name.size() - suffix.size());
        display.replace(0, image.assembly_name.size(), display_simple<char>(image.assembly_name));
        return domain_metadata_string(strings, display + ", PublicKeyToken=null");
    }
    if (image.assembly_name.find_first_of(",=\"'\\") != std::string::npos)
        throw StorageError{5, "unsupported signed assembly display name"};
    try {
        const metadata::PeView pe(image.bytes);
        const metadata::Tables tables(pe);
        constexpr std::string_view flags = ", Flags=0";
        auto display = metadata::token_identity(pe, tables);
        if (display.size() < flags.size() || display.compare(display.size() - flags.size(), flags.size(), flags))
            throw StorageError{5, "unsupported assembly display flags"};
        display.resize(display.size() - flags.size());
        return domain_metadata_string(strings, display);
    } catch (const metadata::ParseError& error) {
        throw StorageError{error.status, error.reason};
    }
}

bool bind_assembly_enumeration(const Module& module, uint32_t token, Call& result) {
    const auto spec = metadata::read_method_spec(module.pe, module.tables, token);
    if ((spec.method_token >> 24) != 10 || spec.arguments.size() != 1) return false;
    const auto& arg = spec.arguments.front();
    if (arg.kind != metadata::ElementType::Class || (arg.type_token >> 24) != 1) return false;
    const auto element = arg.type_token & 0xffffffu;
    if (!loader_context_ref(module, element) && !runtime_type(module, element, "Assembly", "System.Reflection")) {
        return false;
    }
    const auto& tables = module.tables;
    const auto row = spec.method_token & 0xffffffu;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7u) != 1 || tables.string(tables.get(1, parent >> 3, 1)) != "Enumerable" ||
        tables.string(tables.get(1, parent >> 3, 2)) != "System.Linq") return false;
    const auto scope = tables.get(1, parent >> 3, 0);
    if ((scope & 3u) != 2 || metadata::read_assembly_ref(module.pe, tables, scope >> 2) !=
        "System.Linq, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0") return false;
    const auto name = tables.string(tables.get(10, row, 1));
    Shape shape(module, tables.blob(tables.get(10, row, 2)));
    Op op;
    if (name == "ToArray" && shape.take({0x10, 1, 1, 0x1d, 0x1e, 0})) op = Op::ToArray;
    else if (name == "Contains" && shape.take({0x10, 1, 2, 2})) op = Op::Contains;
    else if (name == "Count" && shape.take({0x10, 1, 1, 8})) op = Op::Count;
    else if (name == "Any" && shape.take({0x10, 1, 1, 2})) op = Op::Any;
    else return false;
    if (!shape.take({0x15, 0x12}) || !shape.runtime("IEnumerable`1", "System.Collections.Generic") ||
        !shape.take({1, 0x1e, 0}) || (op == Op::Contains && !shape.take({0x1e, 0})) || !shape.end()) return false;
    const Type output = op == Op::ToArray ? Type{Kind::AssemblyArray, arg.type_token} : Type{Kind::I32};
    Signature signature{output, {{Kind::AssemblyEnumerable, arg.type_token}}, false};
    if (op == Op::Contains) signature.parameters.push_back({Kind::AssemblyContext, arg.type_token});
    result = {std::move(signature), {}, spec.method_token, Builtin::AssemblyContext, static_cast<uint32_t>(op)};
    return true;
}

bool context_base_load(const Call& call) {
    return call.builtin == Builtin::AssemblyContext && static_cast<Op>(call.id) == Op::BaseLoad;
}

bool context_name_probe(const Call& call) {
    if (call.builtin != Builtin::AssemblyContext) return false;
    const auto op = static_cast<Op>(call.id);
    return op == Op::LoadAssemblyName || (op == Op::LoadName && !call.signature.instance);
}

std::map<uint32_t, uint32_t> context_load_targets(const Module& module) {
    struct Slot {
        bool loader = false;
        bool hidden = false;
        bool sealed = false;
        uint32_t method = 0;
    };
    const auto& tables = module.tables;
    std::map<uint32_t, Slot> cache;
    std::map<uint32_t, uint32_t> targets;
    // Walk each hierarchy from its external base down. A newslot Load
    // starts a separate family and cannot replace the inherited VM slot.
    for (const auto& [token, type] : module.classes) {
        if (!type.instance_supported || type.abstract) continue;
        std::vector<uint32_t> path;
        auto owner = token;
        while ((owner >> 24) == 2 && !cache.count(owner)) {
            if (path.size() >= 256) throw metadata::ParseError{7, 0, "load override depth"};
            path.push_back(owner);
            owner = module.classes.at(owner).base;
        }
        Slot slot;
        if ((owner >> 24) == 2) slot = cache.at(owner);
        else slot.loader = (owner >> 24) == 1 && loader_context_ref(module, owner & 0xffffffu);
        for (auto it = path.rbegin(); it != path.rend(); ++it) {
            if (slot.loader && !slot.hidden) {
                const auto row = *it & 0xffffffu;
                const auto end = row == tables.count(2) ? tables.count(6) + 1 : tables.get(2, row + 1, 5);
                bool declared = false;
                for (auto index = tables.get(2, row, 5); index < end; ++index) {
                    const auto& candidate = module.image.methods.at(index - 1);
                    if (candidate.name != "Load" || !(candidate.flags & 0x40u)) continue;
                    Shape shape(module, tables.blob(tables.get(6, index, 4)));
                    if (!shape.take({0x20, 1, 0x12}) || !shape.runtime("Assembly", "System.Reflection") ||
                        !shape.take({0x12}) || !shape.runtime("AssemblyName", "System.Reflection") || !shape.end())
                        continue;
                    const bool fresh = (candidate.flags & 0x100u) != 0;
                    if (declared || (!fresh && (slot.sealed || (candidate.flags & 0x17u) != 4u)))
                        throw metadata::ParseError{3, tables.offset(6, index, 2), "invalid load override"};
                    declared = true;
                    slot.hidden = fresh;
                    if (!fresh) {
                        slot.sealed = (candidate.flags & 0x20u) != 0;
                        slot.method = candidate.token;
                    }
                }
            }
            cache.emplace(*it, slot);
        }
        if (slot.method) {
            if (targets.size() >= 4096) throw metadata::ParseError{7, 0, "load override target limit"};
            targets.emplace(token, slot.method);
        }
    }
    return targets;
}

// C# using emits a constrained call to IDisposable rather than a direct
// MemberRef on ContextualReflectionScope. Both restore the same captured owner.
bool bind_reflection_scope_dispose(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto row = token & 0xffffffu;
    const auto& tables = module.tables;
    if ((constraint >> 24) != 1 || (token >> 24) != 10 || !row || row > tables.count(10)) return false;
    const auto owner = assembly_context_type(module, constraint);
    if (owner.kind != Kind::ReflectionScope) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "IDisposable") ||
        tables.string(tables.get(10, row, 1)) != "Dispose" ||
        !Shape(module, tables.blob(tables.get(10, row, 2))).end({0x20, 0, 1})) return false;
    result = {{{}, {}, true}, owner, token, Builtin::AssemblyContext, static_cast<uint32_t>(Op::Dispose)};
    return true;
}

bool bind_assembly_context(const BindingRequest& request, Call& result) {
    if (request.instantiated || (request.parent & 7u) != 1) return false;
    const auto& module = request.module;
    const auto rid = request.parent >> 3;
    const auto token = 0x01000000u | rid;
    const bool domain = request.runtime_owner("AppDomain");
    const auto owner = domain ? Type{Kind::AppDomain, token} : assembly_context_type(module, token);
    if (owner.kind == Kind::Void) return false;
    const auto name = request.name;
    if (name.substr(0, 4) == "add_" || name.substr(0, 7) == "remove_") {
        return bind_event(request, owner, result);
    }
    const auto type = module.tables.string(module.tables.get(1, rid, 1));
    auto shape = request.shape;
    const Type text{Kind::String}, integer{Kind::I32}, bytes{Kind::ByteArray};
    const auto bind = [&](Op op, Type ret, std::initializer_list<Type> args = {}, bool instance = true) {
        const auto builtin = name == ".ctor" ? Builtin::AssemblyContextCtor : Builtin::AssemblyContext;
        result = {{ret, args, instance}, instance ? owner : Type{}, request.token, builtin,
                  static_cast<uint32_t>(op)};
        return true;
    };
    Type assembly{};
    const auto take_assembly = [&] {
        uint32_t ref = 0;
        if (!shape.runtime("Assembly", "System.Reflection", &ref)) return false;
        assembly = {Kind::AssemblyContext, ref};
        return true;
    };
    if (domain && (name == "GetAssemblies" || name == "ReflectionOnlyGetAssemblies")) {
        if (!shape.take({0x20, 0, 0x1d, 0x12}) || !take_assembly() || !shape.end()) return false;
        return bind(name == "GetAssemblies" ? Op::DomainAssemblies : Op::ReflectionOnly,
                    {Kind::AssemblyArray, assembly.token});
    }
    if (type == "AssemblyName") {
        if (name == "ReferenceMatchesDefinition") {
            uint32_t first = 0, second = 0;
            return shape.take({0, 2, 2, 0x12}) && shape.runtime("AssemblyName", "System.Reflection", &first) &&
                   first == owner.token && shape.take({0x12}) &&
                   shape.runtime("AssemblyName", "System.Reflection", &second) && second == owner.token &&
                   shape.end() && bind(Op::MatchNames, integer, {owner, owner}, false);
        }
        if (name == ".ctor" && shape.end({0x20, 0, 1})) return bind(Op::NewName, {});
        if (name == ".ctor" && shape.end({0x20, 1, 1, 0x0e})) return bind(Op::NewName, {}, {text});
        if (name == "get_Name" && shape.end({0x20, 0, 0x0e})) return bind(Op::SimpleName, text);
        if (name == "get_FullName" && shape.end({0x20, 0, 0x0e})) return bind(Op::DisplayName, text);
        if (name == "get_CultureName" && shape.end({0x20, 0, 0x0e})) return bind(Op::NameCulture, text);
        if (name == "get_Version") {
            uint32_t version = 0;
            return shape.take({0x20, 0, 0x12}) && shape.runtime("Version", "System", &version) && shape.end() &&
                   bind(Op::NameVersion, {Kind::AppDomain, version});
        }
        return false;
    }
    if (type == "AssemblyLoadContext") {
        if (name == "LoadFromStream") {
            auto probe = shape;
            const bool symbols = probe.take({0x20, 2});
            const auto stream = [&] { return shape.take({0x12}) && shape.runtime("Stream", "System.IO"); };
            if (!shape.take({0x20, static_cast<uint8_t>(symbols ? 2 : 1), 0x12}) ||
                !take_assembly() || !stream()) return false;
            const auto input = io_record::stream_type;
            return symbols ? stream() && shape.end() && bind(Op::LoadStream, assembly, {input, input})
                           : shape.end() && bind(Op::LoadStream, assembly, {input});
        }
        if (name == "LoadFromAssemblyName") {
            uint32_t ref = 0;
            return shape.take({0x20, 1, 0x12}) && take_assembly() && shape.take({0x12}) &&
                   shape.runtime("AssemblyName", "System.Reflection", &ref) && shape.end() &&
                   bind(Op::LoadAssemblyName, assembly, {{Kind::AssemblyContext, ref}});
        }
        if (name == "SetProfileOptimizationRoot" && shape.end({0x20, 1, 1, 0x0e})) {
            return bind(Op::ProfileRoot, {}, {text});
        }
        if (name == "StartProfileOptimization" && shape.end({0x20, 1, 1, 0x0e})) {
            return bind(Op::ProfileStart, {}, {text});
        }
        const auto base = [&](Op op, Type ret, std::initializer_list<Type> args) {
            result = {{ret, args, true}, {Kind::Object, token}, request.token, Builtin::AssemblyContext,
                      static_cast<uint32_t>(op)};
            return true;
        };
        if (name == ".ctor" && shape.end({0x20, 0, 1})) return base(Op::BaseCtor, {}, {});
        if (name == "Finalize" && shape.end({0x20, 0, 1})) return base(Op::Finalize, {}, {});
        if (name == ".ctor" && shape.end({0x20, 1, 1, 2})) return base(Op::BaseCtor, {}, {integer});
        if (name == "LoadUnmanagedDll" && shape.end({0x20, 1, 0x18, 0x0e})) {
            return base(Op::BaseNativeLoad, {sizeof(void*) == 8 ? Kind::I64 : Kind::I32}, {text});
        }
        if (name == "Load") {
            uint32_t ref = 0;
            return shape.take({0x20, 1, 0x12}) && take_assembly() && shape.take({0x12}) &&
                   shape.runtime("AssemblyName", "System.Reflection", &ref) && shape.end() &&
                   base(Op::BaseLoad, assembly, {{Kind::AssemblyContext, ref}});
        }
        if (name == "get_All" || name == "get_Assemblies") {
            const bool all = name == "get_All";
            if (!shape.take({static_cast<uint8_t>(all ? 0 : 0x20), 0, 0x15, 0x12}) ||
                !shape.runtime("IEnumerable`1", "System.Collections.Generic") ||
                !shape.take({1, 0x12})) return false;
            uint32_t element = 0;
            if (all) {
                if (!shape.type_ref(element) || element != token) return false;
            } else {
                if (!take_assembly()) return false;
                element = assembly.token;
            }
            return shape.end() && bind(all ? Op::AllContexts : Op::InContext,
                                       {Kind::AssemblyEnumerable, element}, {}, !all);
        }
        if (name == ".ctor" && shape.end({0x20, 2, 1, 0x0e, 2})) {
            return bind(Op::NewContext, {}, {text, integer});
        }
        if (name == "get_Name" && shape.end({0x20, 0, 0x0e})) return bind(Op::ContextName, text);
        if (name == "ToString" && shape.end({0x20, 0, 0x0e})) return bind(Op::Describe, text);
        if (name == "get_IsCollectible" && shape.end({0x20, 0, 2})) return bind(Op::Collectible, integer);
        if (name == "Unload" && shape.end({0x20, 0, 1})) return bind(Op::Unload, {});
        uint32_t ref = 0;
        if (name == "get_Default" || name == "get_CurrentContextualReflectionContext") {
            return shape.take({0, 0, 0x12}) && shape.type_ref(ref) && ref == token && shape.end() &&
                   bind(name == "get_Default" ? Op::Default : Op::Current, owner, {}, false);
        }
        if (name == "GetLoadContext") {
            return shape.take({0, 1, 0x12}) && shape.type_ref(ref) && ref == token &&
                   shape.take({0x12}) && take_assembly() && shape.end() &&
                   bind(Op::GetContext, owner, {assembly}, false);
        }
        if (name == "EnterContextualReflection") {
            auto copy = shape;
            const bool instance = copy.take({0x20, 0, 0x11});
            if (!(instance ? shape.take({0x20, 0, 0x11}) : shape.take({0, 1, 0x11})) ||
                !shape.type_ref(ref)) return false;
            const auto scope = assembly_context_type(module, ref);
            if (scope.kind != Kind::ReflectionScope ||
                module.tables.get(1, ref & 0xffffffu, 0) != ((rid << 2) | 3u)) return false;
            if (instance) return shape.end() && bind(Op::Enter, scope);
            return shape.take({0x12}) && take_assembly() && shape.end() &&
                   bind(Op::EnterAssembly, scope, {assembly}, false);
        }
        return false;
    }
    if (owner.kind == Kind::ReflectionScope) {
        return name == "Dispose" && shape.end({0x20, 0, 1}) && bind(Op::Dispose, {});
    }
    if (type == "Assembly" || domain) {
        if (name == "Load") {
            if (!shape.take({static_cast<uint8_t>(domain ? 0x20 : 0)})) return false;
            auto copy = shape;
            const bool pair = copy.take({2});
            if (!shape.take({static_cast<uint8_t>(pair ? 2 : 1), 0x12}) || !take_assembly() ||
                (!domain && assembly != owner)) return false;
            if (pair) return shape.end({0x1d, 5, 0x1d, 5}) && bind(Op::LoadBytes, assembly, {bytes, bytes}, domain);
            if (shape.end({0x1d, 5})) return bind(Op::LoadBytes, assembly, {bytes}, domain);
            if (!domain && shape.take({0x12})) {
                uint32_t ref = 0;
                return shape.runtime("AssemblyName", "System.Reflection", &ref) && shape.end() &&
                       bind(Op::LoadAssemblyName, assembly, {{Kind::AssemblyContext, ref}}, false);
            }
            return shape.end({0x0e}) && bind(Op::LoadName, assembly, {text}, domain);
        }
        if (domain) return false;
        if (name == "op_Equality" || name == "op_Inequality") {
            return shape.take({0, 2, 2, 0x12}) && take_assembly() && assembly == owner &&
                   shape.take({0x12}) && take_assembly() && assembly == owner && shape.end() &&
                   bind(name == "op_Equality" ? Op::Equal : Op::NotEqual, integer, {owner, owner}, false);
        }
        if (name == "GetName") {
            uint32_t ref = 0;
            auto copy = shape;
            const bool argument = copy.take({0x20, 1});
            if (!shape.take({0x20, static_cast<uint8_t>(argument ? 1 : 0), 0x12}) ||
                !shape.runtime("AssemblyName", "System.Reflection", &ref)) return false;
            const Type identity{Kind::AssemblyContext, ref};
            if (argument) return shape.end({2}) && bind(Op::GetName, identity, {integer});
            return shape.end() && bind(Op::GetName, identity);
        }
        if (name == "GetExecutingAssembly") {
            return shape.take({0, 0, 0x12}) && take_assembly() && assembly == owner && shape.end() &&
                   bind(Op::Executing, assembly, {}, false);
        }
        if (name == "get_FullName" && shape.end({0x20, 0, 0x0e})) return bind(Op::FullName, text);
        if (name == "get_IsDynamic" && shape.end({0x20, 0, 2})) return bind(Op::IsDynamic, integer);
        if (name == "get_IsCollectible" && shape.end({0x20, 0, 2})) return bind(Op::Collectible, integer);
        if (name == "get_Location" && shape.end({0x20, 0, 0x0e})) return bind(Op::Location, text);
        return false;
    }
    if (type == "ResolveEventArgs") {
        if (name == ".ctor") {
            if (shape.end({0x20, 1, 1, 0x0e})) return bind(Op::ResolveArgs, {}, {text});
            return shape.take({0x20, 2, 1, 0x0e, 0x12}) && take_assembly() && shape.end() &&
                   bind(Op::ResolveArgs, {}, {text, assembly});
        }
        if (name == "get_Name" && shape.end({0x20, 0, 0x0e})) return bind(Op::EventName, text);
        if (name != "get_RequestingAssembly") return false;
    } else if (type == "AssemblyLoadEventArgs") {
        if (name == ".ctor") {
            return shape.take({0x20, 1, 1, 0x12}) && take_assembly() && shape.end() &&
                   bind(Op::LoadedArgs, {}, {assembly});
        }
        if (name != "get_LoadedAssembly") return false;
    } else {
        return false;
    }
    return shape.take({0x20, 0, 0x12}) && take_assembly() && shape.end() &&
           bind(Op::EventAssembly, assembly);
}

const char* assembly_name_error(const Call& call, uint32_t first, const StringPool& strings) {
    const auto op = static_cast<Op>(call.id);
    if ((op == Op::LoadAssemblyName || op == Op::LoadStream) && !first) return "System.ArgumentNullException";
    if (op == Op::NewName && !call.signature.parameters.empty()) {
        if (!first) return "System.ArgumentNullException";
        if (strings.text(first).empty()) return "System.ArgumentException";
    }
    return nullptr;
}

uint32_t AssemblyContexts::simple_name(uint32_t id) const {
    return names_.at(id - first_name - 1).simple;
}

uint32_t AssemblyContexts::context_of_derived(uint32_t object) const {
    if (!object) return 0;
    const auto it = derived_.find(object);
    if (it == derived_.end()) throw StorageError{3, "uninitialized load context"};
    return it->second;
}

uint32_t AssemblyContexts::managed_owner(uint32_t context) const {
    for (const auto& entry : derived_) {
        if (entry.second == context) return entry.first;
    }
    return 0;
}

uint32_t AssemblyContexts::finalizable_owner(uint32_t context) const {
    return contexts_.at(context - first_context).has_finalizer ? managed_owner(context) : 0;
}

std::vector<uint32_t> AssemblyContexts::retained_load_targets(const Storage& storage,
    const std::map<uint32_t, uint32_t>& slots) const {
    std::set<uint32_t> methods;
    for (const auto& entry : derived_) {
        if (!storage.alive(entry.first)) continue;
        const auto slot = slots.find(storage.type(entry.first));
        if (slot != slots.end()) methods.insert(slot->second);
    }
    return {methods.begin(), methods.end()};
}

uint32_t AssemblyContexts::requesting_context(uint32_t id) const {
    return names_.at(id - first_name - 1).context;
}

void AssemblyContexts::register_derived(uint32_t object, bool has_finalizer, std::string_view type,
                                        StringPool& strings, Storage& storage) {
    auto& context = contexts_.at(derived_.at(object) - first_context);
    // The derived MethodDef, if present, already calls base.Finalize().
    // Otherwise inherit that job on the actual managed publisher.
    if (context.collectible && !has_finalizer)
        storage.register_inherited_finalizer(object, context_finalizer);
    context.has_finalizer = context.collectible || has_finalizer;
    context.derived_name = domain_metadata_string(strings, type);
}

void AssemblyContexts::finalize_derived(uint32_t object, const AssemblyNotification& notify) {
    const auto id = context_of_derived(object);
    const auto& owner = contexts_.at(id - first_context);
    if (owner.collectible && !owner.unloading) unload(id, notify);
}

// Both Assembly.Load and diagnostic metadata use the host registry's
// canonical image. A stream copy cannot acquire its identity via the MVID.
uint32_t AssemblyContexts::register_image(const Image& source, const Image& entry) {
    if (&source == &entry) return entry_assembly;
    for (const auto& [id, item] : loaded_) {
        if (item.registered == &source) return id;
    }
    check_capacity();
    loaded_.emplace(next_assembly_, Loaded{{}, first_context, 0, &source});
    return next_assembly_++;
}

const Image& AssemblyContexts::image_of(uint32_t assembly, const Image& entry) const {
    if (assembly == entry_assembly) return entry;
    const auto item = loaded_.find(assembly);
    if (item == loaded_.end()) throw StorageError{3, "invalid managed assembly handle"};
    return item->second.definition();
}

// Private execution can see only its own loader's definitions. A host
// registration and a sibling load of identical bytes are different scopes.
const Image* AssemblyContexts::private_image(uint32_t id) const {
    const auto it = loaded_.find(id);
    if (it == loaded_.end() || it->second.registered || it->second.context == first_context) return nullptr;
    return &it->second.image;
}

bool AssemblyContexts::private_collectible(uint32_t id) const {
    return contexts_.at(loaded_.at(id).context - first_context).collectible;
}

namespace {

uint32_t reference_display_name(const metadata::PeView& pe, const metadata::Tables& tables,
                                uint32_t row, StringPool& strings) {
    constexpr std::string_view suffix = ", Flags=0";
    if ((tables.get(35, row, 4) & ~1u) ||
        tables.string(tables.get(35, row, 6)).find_first_of(",=\"'\\") != std::string_view::npos)
        throw StorageError{5, "unsupported assembly reference display name"};
    auto display = metadata::token_reference_identity(pe, tables, row);
    if (display.size() < suffix.size() || display.compare(display.size() - suffix.size(), suffix.size(), suffix))
        throw StorageError{5, "unsupported assembly reference flags"};
    display.resize(display.size() - suffix.size());
    return domain_metadata_string(strings, display);
}

}  // namespace

uint32_t AssemblyContexts::private_reference(uint32_t assembly, const metadata::PeView& pe,
                                             const metadata::Tables& rows, uint32_t reference,
                                             StringPool& strings) {
    const auto* source = private_image(assembly);
    if (!source || &source->bytes != &pe.bytes() || !rows.belongs_to(pe))
        throw StorageError{3, "invalid private reference owner"};
    // Resolve metadata in the requesting module's loader, independently of
    // ambient reflection, registry order and any sibling carrying the same RID.
    // This does not authorize execution of a MemberRef in the selected image.
    const auto owner = loaded_.at(assembly).context;
    const auto request = parse_display_name(strings.text(reference_display_name(pe, rows, reference, strings)));
    for (auto& [id, candidate] : loaded_) {
        if (candidate.context != owner || candidate.registered) continue;
        if (!candidate.full_name) candidate.full_name = assembly_display_name(candidate.image, strings);
        if (compatible_loaded_name(request, strings.text(candidate.full_name))) return id;
    }
    // A missing stream-owned dependency may still require a managed resolver
    // or platform binding. Never claim a missing file without that distinction.
    const auto& context = contexts_.at(owner - first_context);
    if (context.derived_name || context.resolving || handlers_[static_cast<size_t>(AssemblyEvent::Resolve)] ||
        rows.blob(rows.get(35, reference, 5)).size != 0)
        throw StorageError{5, "private reference needs loader services"};
    throw StorageError{6, "System.IO.FileNotFoundException"};
}

std::vector<const Image*> AssemblyContexts::private_scope(uint32_t id) const {
    const auto owner = loaded_.at(id).context;
    std::vector<const Image*> images;
    for (const auto& item : loaded_) {
        if (item.second.context == owner && !item.second.registered) images.push_back(&item.second.image);
    }
    return images;
}

// A private frame has its own string pool. Copy only the owner identity
// visible through read-only queries, never the caller's IDs or callbacks.
uint32_t AssemblyContexts::project_owner(const AssemblyContexts& source, uint32_t assembly,
                                         const StringPool& caller, StringPool& strings) {
    const auto id = source.loaded_.at(assembly).context;
    const auto& owner = source.contexts_.at(id - first_context);
    if (contexts_.size() == 1) {
        const auto name = owner.name ? strings.create(caller.text(owner.name)) : 0;
        contexts_.push_back({name, owner.collectible, owner.unloading});
    }
    if (contexts_.size() != 2) throw StorageError{3, "invalid private loader projection"};
    contexts_.back().unloading = owner.unloading;
    return first_context + 1;
}

bool private_context_query(const Call& call) {
    switch (call.builtin) {
    case Builtin::AppDomain: case Builtin::AppDomainCtor: case Builtin::AssemblyContextCtor:
    case Builtin::GCWaitForPendingFinalizers:
        return false;
    case Builtin::GCCollect:
        // Allow isolated collection of the private image heap itself.
        // Finalizer draining, GCHandles and domain-wide loader mutations stay refused.
        return call.owner == Type{} && call.id == static_cast<uint32_t>(GCOperation::Collect);
    case Builtin::AssemblyContext:
        switch (static_cast<Op>(call.id)) {
        case Op::Executing: case Op::GetContext: case Op::Default: case Op::ContextName:
        case Op::Collectible: case Op::Equal: case Op::NotEqual: case Op::FullName:
        case Op::IsDynamic: case Op::Location: case Op::GetName: case Op::SimpleName:
        case Op::DisplayName: case Op::NameCulture: case Op::NameVersion: return true;
        default: return false;
        }
    default: return true;
    }
}

void AssemblyContexts::check_capacity() const {
    if (loaded_.size() >= 256 || next_assembly_ >= first_event)
        throw StorageError{7, "embedded assembly limit"};
}

uint32_t AssemblyContexts::publish(AssemblyEvent event, Event values, const AssemblyNotification& notify) {
    const auto handlers = handlers_.at(static_cast<size_t>(event));
    if (!handlers) return 0;
    if (events_.size() >= max_items) throw StorageError{7, "assembly notification limit"};
    events_.push_back(values);
    return notify(event, handlers, first_event + static_cast<uint32_t>(events_.size()));
}

uint32_t AssemblyContexts::resolve_resource(uint32_t requester, std::string_view name, StringPool& strings,
                                            const AssemblyNotification& notify) {
    const auto event = AssemblyEvent::ResolveResource;
    if (!handlers_.at(static_cast<size_t>(event))) return 0;
    // Rebuild the managed callback argument from the actual UTF-8 lookup key,
    // including replacement characters for unpaired UTF-16 surrogates.
    const auto result = publish(event, {domain_metadata_string(strings, name), requester}, notify);
    if (!result || result == entry_assembly) return result;
    // Handlers may load an image, unload a context or collect. Resolve the
    // returned handle against the current live set only after they finish.
    const auto image = loaded_.find(result);
    if (image == loaded_.end()) throw StorageError{3, "invalid resource resolver assembly"};
    if (contexts_.at(image->second.context - first_context).collectible)
        throw StorageError{6, "System.NotSupportedException"};
    return result;
}

Number AssemblyContexts::invoke(const Call& call, uint32_t receiver, uint32_t first, uint32_t second,
                                AppDomainState& domain, StringPool& strings, const Image& image, const Bytes& bytes,
                                Delegates& delegates, const AssemblyNotification& notify, bool local_receiver,
                                ManagedCalls* dependencies, io_record::MemoryStreams* streams,
                                bool dispatch_load, uint32_t entry_context) {
    const auto op = local_receiver && named_context_constructor(call)
        ? Op::BaseCtor : static_cast<Op>(call.id);
    if (call.signature.instance && call.builtin != Builtin::AssemblyContextCtor &&
        op != Op::Dispose && !receiver) throw StorageError{6, "System.NullReferenceException"};
    if (local_receiver && op != Op::BaseCtor) {
        receiver = context_of_derived(receiver);
    }
    if (call.id & subscription) {
        const auto event = static_cast<AssemblyEvent>((call.id & ~subscription) >> 1);
        auto& handlers = event == AssemblyEvent::Unloading ? contexts_.at(receiver - first_context).handlers :
                         event == AssemblyEvent::Resolving ? contexts_.at(receiver - first_context).resolving :
                         event == AssemblyEvent::ResolvingNative ? contexts_.at(receiver - first_context).native_resolving :
                         handlers_.at(static_cast<size_t>(event));
        if (first && delegates.type(first) != call.signature.parameters.at(0).token) {
            throw StorageError{3, "invalid assembly event delegate"};
        }
        handlers = (call.id & 1u) ? delegates.remove(handlers, first) : delegates.combine(handlers, first);
        return {};
    }
    const auto context_for = [&](uint32_t assembly) {
        if (!assembly) throw StorageError{6, "System.ArgumentNullException"};
        if (assembly == entry_assembly) return entry_context ? entry_context : first_context;
        image_of(assembly, image);
        return loaded_.at(assembly).context;
    };
    const auto add = [&](uint32_t name, bool collectible) {
        if (contexts_.size() >= max_items) throw StorageError{7, "assembly context limit"};
        contexts_.push_back({name, collectible, false});
        return static_cast<uint32_t>(contexts_.size());
    };
    const auto make_name = [&](uint32_t simple, uint32_t display, uint32_t context) {
        if (names_.size() >= max_items) throw StorageError{7, "assembly name limit"};
        names_.push_back({simple, display, context});
        return first_name + static_cast<uint32_t>(names_.size());
    };
    // A host registration is visible before the first managed query.
    // A stream must not replace it or disambiguate duplicate registrations.
    const auto registered = [&](std::string_view simple, std::string_view display,
                                std::string_view culture, const Image* supplied = nullptr) -> uint32_t {
        if (!dependencies) return 0;
        const Image* selected;
        try {
            selected = dependencies->loaded_assembly(image, simple, display, culture);
        } catch (const metadata::ParseError& error) {
            if (error.status == 4) throw StorageError{6, "System.IO.FileLoadException"};
            throw StorageError{error.status, error.reason};
        }
        if (!selected) return 0;
        if (supplied && supplied->sha256 != selected->sha256)
            throw StorageError{6, "System.IO.FileLoadException"};
        return register_image(*selected, image);
    };
    switch (op) {
    case Op::MatchNames: {
        if (!first || !second) throw StorageError{6, "System.ArgumentNullException"};
        const auto left = simple_name(first), right = simple_name(second);
        if (!left || !right) return {Kind::I32, left == right};
        return {Kind::I32, compare_char_text(strings.text(left), strings.text(right), true) == 0};
    }
    case Op::GetName: {
        const auto& actual = image_of(receiver, image);
        return {Kind::AssemblyContext, make_name(domain_metadata_string(strings, actual.assembly_name),
                                                 assembly_display_name(actual, strings), context_for(receiver))};
    }
    case Op::NewName: {
        if (!first) return {Kind::AssemblyContext, make_name(0, strings.create(u""), 0)};
        const auto& full = strings.text(first);
        const auto parsed = parse_display_name(full);
        const auto simple = parsed.simple.size() == full.size() ? first : strings.create(parsed.simple);
        const auto display = parsed.display();
        return {Kind::AssemblyContext, make_name(simple, display == full ? first : strings.create(display), 0)};
    }
    case Op::SimpleName: return {Kind::String, simple_name(receiver)};
    case Op::DisplayName: return {Kind::String, names_.at(receiver - first_name - 1).display};
    case Op::NameVersion: case Op::NameCulture: {
        auto& item = names_.at(receiver - first_name - 1);
        const bool version = op == Op::NameVersion;
        auto& value = version ? item.version : item.culture;
        // The stored display name has already been normalized by the
        // constructor, resolver or metadata reader. Keep omitted properties
        // null and reuse the same projected Version for successive reads.
        if (!value) {
            const auto label = version ? std::u16string_view(u", Version=") : std::u16string_view(u", Culture=");
            std::u16string_view display = strings.text(item.display);
            const auto start = display.find(label);
            if (start != display.npos) {
                display.remove_prefix(start + label.size());
                const auto text = display.substr(0, display.find(u','));
                if (version) value = domain.read_version(text, false);
                else value = strings.create(compare_char_text(text, u"neutral", true) == 0 ? u"" : text);
            }
        }
        return {version ? Kind::AppDomain : Kind::String, value};
    }
    // Optimization profiles are advisory. Retain each context's hints without
    // touching host paths or starting background compilation in the interpreter.
    case Op::ProfileRoot: contexts_.at(receiver - first_context).profile_root = first; return {};
    case Op::ProfileStart: contexts_.at(receiver - first_context).profile = first; return {};
    case Op::BaseCtor:
        if (!local_receiver || derived_.count(receiver)) throw StorageError{3, "invalid context base initialization"};
        if (named_context_constructor(call)) derived_.emplace(receiver, add(first, second != 0));
        else derived_.emplace(receiver, add(0, first != 0));
        return {};
    // Framework base implementations deliberately leave resolution to the
    // caller. No file or native library is opened for either base callback.
    case Op::BaseLoad: return {Kind::AssemblyContext, 0};
    case Op::BaseNativeLoad: return {call.signature.result.kind, 0};
    case Op::DomainAssemblies: {
        std::vector<uint32_t> items{entry_assembly};
        for (const auto& item : loaded_) items.push_back(item.first);
        return {Kind::AssemblyArray, snapshot(std::move(items))};
    }
    case Op::ReflectionOnly:
        if (!empty_assemblies_) empty_assemblies_ = snapshot({});
        return {Kind::AssemblyArray, empty_assemblies_};
    case Op::AllContexts: case Op::InContext:
        if (queries_.size() >= max_items) throw StorageError{7, "assembly query limit"};
        queries_.push_back(op == Op::AllContexts ? 0 : receiver);
        return {Kind::AssemblyEnumerable, first_query + queries_.size()};
    case Op::ToArray: case Op::Contains: case Op::Count: case Op::Any: {
        if (!first) throw StorageError{6, "System.ArgumentNullException"};
        std::vector<uint32_t> items;
        const bool frozen = first < first_query;
        const auto selected = frozen ? 0u : queries_.at(first - first_query - 1);
        if (frozen) {
            items = snapshots_.at(first - 1);
        } else if (!selected) {
            for (uint32_t i = 0; i < contexts_.size(); ++i) {
                if (!contexts_[i].unloading) items.push_back(first_context + i);
            }
        } else {
            if (selected == first_context) items.push_back(entry_assembly);
            for (const auto& [id, item] : loaded_) {
                if (item.context == selected) items.push_back(id);
            }
        }
        if (op == Op::Count) return {Kind::I32, items.size()};
        if (op == Op::Any) return {Kind::I32, !items.empty()};
        if (op == Op::Contains) return {Kind::I32, std::find(items.begin(), items.end(), second) != items.end()};
        if (items.empty() && (frozen || selected)) {
            if (!empty_assemblies_) empty_assemblies_ = snapshot({});
            return {Kind::AssemblyArray, empty_assemblies_};
        }
        return {Kind::AssemblyArray, snapshot(std::move(items))};
    }
    case Op::NewContext: return {Kind::AssemblyContext, add(first, second != 0)};
    case Op::Default: return {Kind::AssemblyContext, first_context};
    case Op::Describe: return {Kind::String, describe(receiver, strings)};
    case Op::ContextName: {
        auto& context = contexts_.at(receiver - first_context);
        if (receiver == first_context && !context.name) context.name = strings.create(u"Default");
        return {Kind::String, context.name};
    }
    case Op::Collectible: {
        const auto id = receiver >= entry_assembly ? context_for(receiver) : receiver;
        return {Kind::I32, contexts_.at(id - first_context).collectible};
    }
    case Op::Current: return {Kind::AssemblyContext, ambient_};
    case Op::Enter: case Op::EnterAssembly: {
        const auto previous = ambient_;
        ambient_ = op == Op::Enter ? receiver : first ? context_for(first) : 0;
        return {Kind::ReflectionScope, previous + 1u};
    }
    case Op::Dispose:
        if (receiver) ambient_ = receiver - 1;
        return {};
    case Op::Finalize: case Op::Unload: {
        auto& context = contexts_.at(receiver - first_context);
        if (op == Op::Finalize && (!context.collectible || context.unloading)) return {};
        if (!context.collectible) throw StorageError{6, "System.InvalidOperationException"};
        unload(receiver, notify);
        return {};
    }
    case Op::GetContext: return {Kind::AssemblyContext, context_for(first)};
    case Op::Equal: return {Kind::I32, first == second};
    case Op::NotEqual: return {Kind::I32, first != second};
    case Op::Executing: return {Kind::AssemblyContext, entry_assembly};
    case Op::IsDynamic: return {Kind::I32, 0};
    case Op::Location:
        if (receiver == entry_assembly) throw StorageError{5, "entry assembly location unavailable"};
        return {Kind::String, strings.create(u"")};
    case Op::FullName:
        if (receiver == entry_assembly) {
            if (!full_name_) full_name_ = assembly_display_name(image, strings);
            return {Kind::String, full_name_};
        } else {
            auto& loaded = loaded_.at(receiver);
            if (!loaded.full_name) loaded.full_name = assembly_display_name(image_of(receiver, image), strings);
            return {Kind::String, loaded.full_name};
        }
    case Op::LoadAssemblyName: case Op::LoadName: {
        if (!first) throw StorageError{6, "System.ArgumentNullException"};
        const auto context = op == Op::LoadAssemblyName && call.signature.instance
            ? receiver : ambient_ ? ambient_ : first_context;
        auto simple = op == Op::LoadAssemblyName ? simple_name(first) : first;
        if (!simple) throw StorageError{5, "assembly name has no simple name"};
        const auto& input = strings.text(op == Op::LoadAssemblyName ?
            names_.at(first - first_name - 1).display : first);
        if (input.empty()) throw StorageError{6, "System.ArgumentException"};
        // Unload removes a context from the global enumeration. A caller
        // that still holds it can continue to resolve names. Admitting new
        // bytes through LoadFromStream has a separate lifetime check.
        const auto request = parse_display_name(input);
        const auto& part = request.simple;
        // Negative probes use the loader's full, case-insensitive request,
        // including the number of version components. A NUL prefix keeps
        // these entries disjoint from spellings authorized by callbacks.
        const auto loader_name = request.display(true);
        std::u16string miss(1, u'\0');
        miss.reserve(loader_name.size() + 1);
        for (const auto c : loader_name)
            miss.push_back(c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c + 32) : c);
        const auto probe = [&](uint32_t owner) -> uint32_t {
            const bool failed = resolved_.count({owner, miss}) != 0;
            for (auto& [id, candidate] : loaded_) {
                if (candidate.context != owner || candidate.registered) continue;
                if (!candidate.full_name) candidate.full_name = assembly_display_name(candidate.image, strings);
                // Publishing the exact definition repairs a failed probe.
                // A compatible higher version alone cannot repair it.
                if (failed && compare_char_text(loader_name, strings.text(candidate.full_name), true) != 0)
                    continue;
                if (compatible_loaded_name(request, strings.text(candidate.full_name))) return id;
            }
            return 0;
        };
        if (const auto id = probe(context)) return {Kind::AssemblyContext, id};
        const auto checked_result = [&](uint32_t found) {
            const auto& actual = image_of(found, image);
            if (compare_char_text(part, strings.text(domain_metadata_string(strings, actual.assembly_name)),
                                  true) != 0)
                throw StorageError{6, "System.IO.FileLoadException"};
        };
        // Run the managed override before trying Default or Resolving.
        // Do not keep references to growable owner tables across this call.
        if (dispatch_load && contexts_.at(context - first_context).derived_name) {
            if (const auto publisher = managed_owner(context)) {
                const auto name = op == Op::LoadName ? strings.create(part) : simple;
                const auto argument = make_name(name, strings.create(loader_name), context);
                if (const auto result = notify(AssemblyEvent::LoadOverride, publisher, argument)) {
                    checked_result(result);
                    return {Kind::AssemblyContext, result};
                }
            }
        }
        // A private context may fall back to a Default stream image.
        // Never expose another private context or a host registration.
        if (context != first_context) {
            if (const auto id = probe(first_context)) return {Kind::AssemblyContext, id};
        }
        if (!full_name_) full_name_ = assembly_display_name(image, strings);
        if (compatible_loaded_name(request, strings.text(full_name_))) {
            return {Kind::AssemblyContext, entry_assembly};
        }
        // Static Load uses the calling assembly as the requesting image.
        // AppDomain.Load uses a framework requester outside this projection.
        if (op == Op::LoadName && call.signature.instance) {
            throw StorageError{5, "assembly name outside embedded image"};
        }
        // Keep host registration restricted to its original simple names.
        // Escaped delimiters are only compared inside the managed loader.
        if (context == first_context && dependencies && simple_identity(part)) {
            const auto ascii = [](std::u16string_view text) {
                std::string result;
                result.reserve(text.size());
                for (const auto c : text) result.push_back(static_cast<char>(c));
                return result;
            };
            // Use the same normalized request as Resolving. An omitted
            // token means null here. Never drop a version or explicit token
            // to obtain a different definition from the same culture slot.
            const auto culture = request.culture == u"neutral" ? std::string{} : ascii(request.culture);
            const bool qualified = request.components || !request.token.empty();
            if (const auto id = registered(ascii(part), qualified ? ascii(loader_name) : std::string{}, culture))
                return {Kind::AssemblyContext, id};
        }
        if (op == Op::LoadName && part.size() != input.size()) simple = strings.create(part);
        const auto key = std::make_pair(context, request.resolver_key());
        if (const auto hit = resolved_.find(key); hit != resolved_.end()) {
            return {Kind::AssemblyContext, hit->second};
        }
        // Record probes before notifying managed handlers. A successful
        // handler can authorize this spelling without clearing other misses.
        const auto remember = [&](uint32_t owner) {
            const auto failed = std::make_pair(owner, miss);
            if (resolved_.count(failed)) return;
            if (resolved_.size() >= 4096) throw StorageError{7, "assembly alias limit"};
            resolved_.emplace(failed, 0);
        };
        remember(context);
        if (context != first_context) remember(first_context);
        const auto requested = strings.create(loader_name);
        const auto handlers = contexts_.at(context - first_context).resolving;
        auto found = handlers ? notify(AssemblyEvent::Resolving, handlers, make_name(simple, requested, context)) : 0u;
        if (found) {
            checked_result(found);
        } else {
            const auto requester = !call.signature.instance && !ambient_ ? entry_assembly : 0u;
            found = publish(AssemblyEvent::Resolve, {requested, requester}, notify);
        }
        if (!found) throw StorageError{6, "System.IO.FileNotFoundException"};
        // An assembly offered by another loader belongs to its provider.
        // A subsequent request must consult the current invocation list.
        if (context_for(found) == context) {
            if (resolved_.size() >= 4096) throw StorageError{7, "assembly alias limit"};
            resolved_.emplace(key, found);
        }
        return {Kind::AssemblyContext, found};
    }
    case Op::LoadStream: case Op::LoadBytes: {
        if (!first) throw StorageError{6, "System.ArgumentNullException"};
        const auto available = (64u << 20) - image_bytes_;
        std::vector<uint8_t> raw;
        if (op == Op::LoadStream) {
            if (!streams) throw StorageError{5, "assembly streams unavailable"};
            try {
                raw = streams->read_remaining(bytes, first, available);
                if (second && !streams->read_remaining(bytes, second, available - raw.size()).empty())
                    throw StorageError{5, "assembly symbols unsupported"};
            } catch (const io_record::BadArgument& error) {
                throw StorageError{6, error.type};
            }
            if (contexts_.at(receiver - first_context).unloading)
                throw StorageError{6, "System.InvalidOperationException"};
        } else {
            const auto size = bytes.size(first);
            if (!size) throw StorageError{6, "System.BadImageFormatException"};
            if (second && bytes.size(second)) throw StorageError{5, "assembly symbols unsupported"};
            if (size > available) throw StorageError{7, "embedded assembly limit"};
            raw.resize(size);
            for (uint32_t i = 0; i < size; ++i) raw[i] = bytes.read(first, i);
        }
        if (raw.empty()) throw StorageError{6, "System.BadImageFormatException"};
        Image parsed;
        try {
            parsed = metadata::parse_image(raw.data(), raw.size());
        } catch (const metadata::ParseError& error) {
            if (error.status == 3) throw StorageError{6, "System.BadImageFormatException"};
            throw StorageError{error.status, error.reason};
        }
        if (op == Op::LoadStream) {
            const auto culture = stream_culture(parsed);
            if (receiver == first_context) {
                if (const auto id = registered(parsed.assembly_name, {}, culture, &parsed))
                    return {Kind::AssemblyContext, id};
            }
            const auto same = [&](const Image& other) {
                if (other.sha256 != parsed.sha256)
                    throw StorageError{6, "System.IO.FileLoadException"};
            };
            const auto& requested = strings.text(domain_metadata_string(strings, parsed.assembly_name));
            const auto matches = [&](const Image& other) {
                const auto actual = domain_metadata_string(strings, other.assembly_name);
                if (compare_char_text(requested, strings.text(actual), true) != 0) return false;
                const auto other_culture = stream_culture(other);
                if (culture == other_culture) return true;
                return compare_char_text(strings.text(domain_metadata_string(strings, culture)),
                                         strings.text(domain_metadata_string(strings, other_culture)), true) == 0;
            };
            if (receiver == first_context && matches(image)) {
                same(image);
                return {Kind::AssemblyContext, entry_assembly};
            }
            for (const auto& [id, item] : loaded_) {
                if (item.context == receiver && matches(item.definition())) {
                    same(item.definition());
                    return {Kind::AssemblyContext, id};
                }
            }
        }
        check_capacity();
        const auto context = op == Op::LoadStream ? receiver : add(strings.create(u"Assembly.Load(byte[], ...)"), false);
        if (op == Op::LoadBytes) contexts_.at(context - first_context).individual = true;
        const auto id = next_assembly_;
        loaded_.emplace(id, Loaded{std::move(parsed), context, 0});
        ++next_assembly_;
        image_bytes_ += raw.size();
        publish(AssemblyEvent::Loaded, {0, id}, notify);
        return {Kind::AssemblyContext, id};
    }
    case Op::ResolveArgs: case Op::LoadedArgs:
        if (events_.size() >= max_items) throw StorageError{7, "assembly event argument limit"};
        events_.push_back(op == Op::ResolveArgs ? Event{first, second} : Event{0, first});
        return {Kind::AssemblyContext, first_event + events_.size()};
    case Op::EventName: return {Kind::String, events_.at(receiver - first_event - 1).name};
    case Op::EventAssembly: return {Kind::AssemblyContext, events_.at(receiver - first_event - 1).assembly};
    default: throw StorageError{5, "invalid assembly operation"};
    }
}

uint32_t AssemblyContexts::snapshot(std::vector<uint32_t> items) {
    if (snapshots_.size() >= max_items || items.size() > 1048576 - snapshot_elements_) {
        throw StorageError{7, "assembly snapshot limit"};
    }
    snapshots_.push_back(std::move(items));
    snapshot_elements_ += snapshots_.back().size();
    return static_cast<uint32_t>(snapshots_.size());
}

uint32_t AssemblyContexts::references(const metadata::PeView& pe, const metadata::Tables& tables,
                                      StringPool& strings) {
    const auto count = tables.count(35);
    if (count > max_items - names_.size()) throw StorageError{7, "assembly reference limit"};
    std::vector<uint32_t> items;
    items.reserve(count);
    size_t budget = 4u << 20;
    for (uint32_t row = 1; row <= count; ++row) {
        const auto simple = tables.string(tables.get(35, row, 6));
        const auto culture = tables.string(tables.get(35, row, 7));
        const auto key = tables.blob(tables.get(35, row, 5));
        if (simple.size() + culture.size() + key.size > budget)
            throw StorageError{7, "assembly display name budget"};
        budget -= simple.size() + culture.size() + key.size;
        const auto display = reference_display_name(pe, tables, row, strings);
        names_.push_back({domain_metadata_string(strings, simple), display, 0});
        items.push_back(first_name + static_cast<uint32_t>(names_.size()));
    }
    return snapshot(std::move(items));
}

uint32_t AssemblyContexts::array_length(uint32_t id) const {
    return static_cast<uint32_t>(snapshots_.at(id - 1).size());
}

uint32_t AssemblyContexts::array_element(uint32_t id, int32_t index) const {
    const auto& array = snapshots_.at(id - 1);
    if (static_cast<uint32_t>(index) >= array.size()) throw StorageError{6, "System.IndexOutOfRangeException"};
    return array[static_cast<uint32_t>(index)];
}

uint32_t AssemblyContexts::describe(uint32_t id, StringPool& strings) const {
    const auto& context = contexts_.at(id - first_context);
    std::u16string text = u"\"";
    if (id == first_context) text += u"Default";
    else if (context.name) text += strings.text(context.name);
    text += u"\" ";
    if (context.derived_name) {
        text += strings.text(context.derived_name);
    } else {
        text += u"System.Runtime.Loader.";
        if (id == first_context) text += u"Default";
        else if (context.individual) text += u"Individual";
        text += u"AssemblyLoadContext";
    }
    text += u" #";
    const auto index = std::to_string(id - first_context);
    text.append(index.begin(), index.end());
    return strings.create(text);
}

void AssemblyContexts::unload(uint32_t receiver, const AssemblyNotification& notify) {
    auto& context = contexts_.at(receiver - first_context);
    context.pending_finalizer = false;
    // Exchange the invocation list before calling managed code. Handlers
    // registered during the callback belong to the next Unload request.
    const auto handlers = context.handlers;
    context.handlers = 0;
    if (handlers) notify(AssemblyEvent::Unloading, handlers, receiver);
    // During the notification All still includes this context. A handler
    // may also grow contexts_, so reacquire the slot after reentry.
    contexts_.at(receiver - first_context).unloading = true;
}

void AssemblyContexts::drain_finalizers(const AssemblyNotification& notify) {
    // An Unloading listener may collect again, explicitly unload a peer or
    // add contexts. Reacquire by ID and never run a new batch recursively.
    std::vector<uint32_t> pending;
    for (uint32_t i = 0; i < contexts_.size(); ++i) {
        if (contexts_[i].pending_finalizer) pending.push_back(first_context + i);
    }
    for (const auto id : pending) {
        if (contexts_.at(id - first_context).pending_finalizer) unload(id, notify);
    }
}

void AssemblyContexts::begin_collection() {
    for (auto& context : contexts_) {
        context.retained = false;
        context.images_retained = false;
    }
    if (ambient_) contexts_.at(ambient_ - first_context).retained = true;
}

void AssemblyContexts::retain(Kind kind, uint32_t id) {
    if (!id) return;
    if (kind == Kind::AssemblyArray || (kind == Kind::AssemblyEnumerable && id < first_query)) {
        for (const auto item : snapshots_.at(id - 1)) retain(Kind::AssemblyContext, item);
        return;
    }
    if (kind == Kind::AssemblyEnumerable) id = queries_.at(id - first_query - 1);
    if (kind == Kind::ReflectionScope) --id;
    // Names and dependency resolvers contain independent data. Only a
    // notification's assembly (when present) keeps its defining owner alive.
    if (id > first_event && id - first_event <= events_.size()) id = events_[id - first_event - 1].assembly;
    // A real Assembly reference pins its loader's images together. Keeping
    // the loader itself alive only preserves the context and its callbacks.
    if (id > entry_assembly && id < first_event) {
        id = loaded_.at(id).context;
        auto& owner = contexts_.at(id - first_context);
        owner.images_retained = true;
        // A live Assembly keeps the image accessible after Unloading. It
        // does not postpone the initial notification. Once unloading has
        // begun, GetLoadContext still refers to the same managed publisher.
        if (!owner.derived_name || !owner.unloading) return;
    }
    if (id >= first_context && id - first_context < contexts_.size())
        contexts_[id - first_context].retained = true;
}

void AssemblyContexts::finish_collection(const Storage& storage, bool full) {
    for (auto it = derived_.begin(); it != derived_.end();) {
        if (storage.alive(it->first)) {
            retain(Kind::AssemblyContext, it->second);
            ++it;
        } else {
            // A young publisher can disappear before the next full sweep.
            // Do not expose its stale list or GC reference to a later trace.
            auto& context = contexts_.at(it->second - first_context);
            context.handlers = context.resolving = context.native_resolving = 0;
            it = derived_.erase(it);
        }
    }
    if (!full) return;
    const auto released = [&](uint32_t id) {
        const auto& owner = contexts_.at(id - first_context);
        return owner.unloading && !owner.images_retained;
    };
    // Aliases point only to definitions owned by the requesting context.
    for (auto it = resolved_.begin(); it != resolved_.end();) {
        if (released(it->first.first)) it = resolved_.erase(it);
        else ++it;
    }
    for (auto it = loaded_.begin(); it != loaded_.end();) {
        const auto& item = it->second;
        if (item.registered || !released(item.context)) {
            ++it;
            continue;
        }
        image_bytes_ -= item.image.bytes.size();
        it = loaded_.erase(it);
    }
    for (auto& context : contexts_) {
        // Derived objects follow the managed heap finalizer path. For
        // projected base contexts, discovering a dead owner only schedules
        // its notification. Never call managed listeners from a GC sweep.
        if (context.collectible && !context.derived_name && !context.unloading && !context.retained)
            context.pending_finalizer = true;
        if (context.unloading && !context.retained && !context.images_retained)
            context.handlers = context.resolving = context.native_resolving = 0;
    }
}

void AssemblyContexts::append_roots(std::vector<uint64_t>& roots, const Delegates& delegates,
                                    std::vector<DelegateDependency>& subscriptions) const {
    const auto add = [&](uint32_t id) {
        if (!id) return;
        delegates.append_roots(roots, id);
    };
    for (const auto id : handlers_) add(id);
    // Only derived contexts have a managed publisher. Link their listeners
    // with the same conditional edges as managed delegate fields, including
    // mutually subscribed publishers and cycles through other objects.
    std::vector<uint32_t> publishers;
    if (!derived_.empty()) publishers.resize(contexts_.size());
    for (const auto& entry : derived_) {
        const auto index = entry.second - first_context;
        const auto& context = contexts_.at(index);
        publishers[index] = entry.first;
        if (context.retained || !context.collectible) {
            roots.push_back(entry.first);
        }
    }
    for (size_t i = 0; i < contexts_.size(); ++i) {
        const auto& context = contexts_[i];
        const auto publisher = publishers.empty() ? 0u : publishers[i];
        for (const auto list : {context.handlers, context.resolving, context.native_resolving}) {
            if (!list) continue;
            if (publisher) subscriptions.push_back({publisher, list});
            else add(list);
        }
    }
}

}  // namespace novaclr::vm::typed
