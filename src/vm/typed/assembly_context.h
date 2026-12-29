#ifndef NOVACLR_VM_TYPED_ASSEMBLY_CONTEXT_H
#define NOVACLR_VM_TYPED_ASSEMBLY_CONTEXT_H

#include "metadata/assembly_refs.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

#include <array>
#include <functional>
#include <map>
#include <string>

namespace novaclr::vm::typed {

class AppDomainState;
class StringPool;
class Bytes;
class Delegates;
class Storage;
struct DelegateDependency;
namespace io_record { class MemoryStreams; }

inline bool loader_type_ref(const Module& module, uint32_t rid, std::string_view name) {
    const auto& tables = module.tables;
    if (!rid || rid > tables.count(1) ||
        tables.string(tables.get(1, rid, 1)) != name ||
        tables.string(tables.get(1, rid, 2)) != "System.Runtime.Loader") return false;
    const auto scope = tables.get(1, rid, 0);
    return (scope & 3u) == 2 && (scope >> 2) && (scope >> 2) <= tables.count(35) &&
           metadata::read_assembly_ref(module.pe, tables, scope >> 2) ==
               "System.Runtime.Loader, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
}

inline bool loader_context_ref(const Module& module, uint32_t rid) {
    return loader_type_ref(module, rid, "AssemblyLoadContext");
}

inline Type assembly_context_type(const Module& module, uint32_t token) {
    const auto rid = token & 0xffffffu;
    if ((token >> 24) != 1 || !rid || rid > module.tables.count(1)) return {};
    const auto name = module.tables.string(module.tables.get(1, rid, 1));
    if (name == "ContextualReflectionScope") {
        const auto scope = module.tables.get(1, rid, 0);
        if ((scope & 3u) == 3 && module.tables.string(module.tables.get(1, rid, 2)).empty() &&
            loader_context_ref(module, scope >> 2)) return {Kind::ReflectionScope, token};
    }
    if ((name == "AssemblyLoadContext" && loader_context_ref(module, rid)) ||
        (name == "AssemblyDependencyResolver" && loader_type_ref(module, rid, name)) ||
        ((name == "Assembly" || name == "AssemblyName") && runtime_type(module, rid, name, "System.Reflection")) ||
        ((name == "ResolveEventArgs" || name == "AssemblyLoadEventArgs") && runtime_type(module, rid, name))) {
        return {Kind::AssemblyContext, token};
    }
    return {};
}

uint32_t assembly_display_name(const Image& image, StringPool& strings);
constexpr uint32_t embedded_assembly = 0x10000000u;

// Borrowed only during a synchronous metadata query. TypeDef numbers are
// relative to the originating module. The handle retains its load generation.
struct RuntimeTypeDefinition {
    uint32_t assembly;
    uint32_t token;
    const metadata::Tables& tables;
    const std::map<uint32_t, Class>& classes;
};

bool bind_assembly_context(const BindingRequest& request, Call& result);
bool bind_reflection_scope_dispose(const Module& module, uint32_t token, uint32_t constraint, Call& result);
const char* assembly_name_error(const Call& call, uint32_t first, const StringPool& strings);
// A single MemberRef for .ctor(string, bool) can be used by both newobj
// and call. The latter must initialize the existing derived GC object.
constexpr uint32_t context_named_ctor = 0;
inline bool named_context_constructor(const Call& call) {
    return call.builtin == Builtin::AssemblyContextCtor && call.id == context_named_ctor;
}

constexpr uint32_t context_finalizer = 0x10000000u;
constexpr uint32_t context_unload = 0x10000001u;
constexpr uint32_t context_base_ctor = 0x10000002u;
constexpr uint32_t context_load_stream = 0x10000003u;
// One VM slot for the framework's protected Load(AssemblyName) method.
// This key cannot name a local MethodDef, MemberRef or closed call site.
constexpr uint32_t context_load_slot = 0x10000004u;
bool context_name_probe(const Call& call);
bool private_context_query(const Call& call);
bool context_base_load(const Call& call);
std::map<uint32_t, uint32_t> context_load_targets(const Module& module);
bool bind_assembly_enumeration(const Module& module, uint32_t token, Call& result);

enum class AssemblyEvent : uint32_t {
    Loaded, Resolve, ResolveReflection, ResolveType, ResolveResource,
    DomainUnload, ProcessExit, Unhandled, FirstChance, Unloading, Resolving, ResolvingNative, LoadOverride
};
using AssemblyNotification = std::function<uint32_t(AssemblyEvent, uint32_t, uint32_t)>;

// Metadata handles belong to one embedded image. They never represent a
// native library, process path or object-heap address. A scope value stores
// its captured ambient context, so copying it does not mutate the original.
class AssemblyContexts final {
public:
    uint32_t register_image(const Image& source, const Image& entry);
    const Image* registered_image(uint32_t id) const {
        const auto item = loaded_.find(id);
        return item == loaded_.end() ? nullptr : item->second.registered;
    }
    const Image& image_of(uint32_t assembly, const Image& entry) const;
    const Image* private_image(uint32_t assembly) const;
    bool private_collectible(uint32_t assembly) const;
    uint32_t private_reference(uint32_t assembly, const metadata::PeView& pe,
                               const metadata::Tables& rows, uint32_t reference, StringPool& strings);
    std::vector<const Image*> private_scope(uint32_t assembly) const;
    // Scope membership is a loaded definition, never a display name or MVID.
    uint32_t private_peer(uint32_t assembly, const Image& image) const {
        if (!private_image(assembly)) return 0;
        const auto owner = loaded_.at(assembly).context;
        for (const auto& item : loaded_) {
            if (item.second.context == owner && !item.second.registered && &item.second.image == &image)
                return item.first;
        }
        return 0;
    }
    uint32_t project_owner(const AssemblyContexts& source, uint32_t assembly,
                           const StringPool& caller, StringPool& strings);
    uint32_t resolve_resource(uint32_t requester, std::string_view name, StringPool& strings,
                              const AssemblyNotification& notify);
    Number invoke(const Call& call, uint32_t receiver, uint32_t first, uint32_t second,
                  AppDomainState& domain, StringPool& strings, const Image& image, const Bytes& bytes,
                  Delegates& delegates, const AssemblyNotification& notify, bool local_receiver,
                  ManagedCalls* dependencies = nullptr, io_record::MemoryStreams* streams = nullptr,
                  bool dispatch_load = false, uint32_t entry_context = 0);
    void drain_finalizers(const AssemblyNotification& notify);
    void begin_collection();
    void retain(Kind kind, uint32_t id);
    void finish_collection(const Storage& storage, bool full);
    void append_roots(std::vector<uint64_t>& roots, const Delegates& delegates,
                      std::vector<DelegateDependency>& subscriptions) const;
    uint32_t references(const metadata::PeView& pe, const metadata::Tables& tables, StringPool& strings);
    uint32_t array_length(uint32_t id) const;
    uint32_t array_element(uint32_t id, int32_t index) const;
    uint32_t describe(uint32_t id, StringPool& strings) const;
    uint32_t simple_name(uint32_t id) const;
    uint32_t requesting_context(uint32_t id) const;
    uint32_t context_of_derived(uint32_t object) const;
    uint32_t finalizable_owner(uint32_t context) const;
    std::vector<uint32_t> retained_load_targets(const Storage& storage,
        const std::map<uint32_t, uint32_t>& slots) const;
    void register_derived(uint32_t object, bool has_finalizer, std::string_view type, StringPool& strings,
                          Storage& storage);
    void finalize_derived(uint32_t object, const AssemblyNotification& notify);
    uint32_t unhandled_handlers() const noexcept {
        return handlers_[static_cast<size_t>(AssemblyEvent::Unhandled)];
    }
    uint32_t first_chance_handlers() const noexcept {
        return handlers_[static_cast<size_t>(AssemblyEvent::FirstChance)];
    }

private:
    void unload(uint32_t receiver, const AssemblyNotification& notify);
    uint32_t managed_owner(uint32_t context) const;
    struct Context {
        uint32_t name;
        bool collectible;
        bool unloading;
        bool pending_finalizer = false;
        uint32_t handlers = 0;
        uint32_t resolving = 0;
        uint32_t native_resolving = 0;
        uint32_t profile_root = 0;
        uint32_t profile = 0;
        bool has_finalizer = false;
        // A live context or deferred query can outlast the images it loaded.
        bool retained = false;
        bool images_retained = false;
        bool individual = false;
        uint32_t derived_name = 0;
    };
    struct AssemblyName {
        uint32_t simple;
        uint32_t display;
        uint32_t context;
        uint32_t version = 0;
        uint32_t culture = 0;
    };
    std::vector<AssemblyName> names_;
    struct Event {
        uint32_t name;
        uint32_t assembly;
    };
    uint32_t publish(AssemblyEvent event, Event values, const AssemblyNotification& notify);
    struct Loaded {
        Image image;
        uint32_t context;
        uint32_t full_name;
        // Registry images stay immutable until the owning host closes.
        // Byte-array and stream loads own an independent copy in image.
        const Image* registered = nullptr;
        const Image& definition() const { return registered ? *registered : image; }
    };
    std::vector<Context> contexts_{{0, false, false}};
    // The actual derived object remains a GC reference. Only the projected
    // base API uses an internal context ID to access its load state.
    std::map<uint32_t, uint32_t> derived_;
    std::vector<Event> events_;
    // Bound live storage independently of the monotonically increasing
    // handle. Retiring an image never makes an older snapshot alias a new one.
    std::map<uint32_t, Loaded> loaded_;
    uint32_t next_assembly_ = embedded_assembly + 1;
    void check_capacity() const;
    // Deferred queries capture a context, never a borrowed vector or frame.
    // Zero denotes all live contexts. Array snapshots own their element IDs.
    std::vector<uint32_t> queries_;
    std::vector<std::vector<uint32_t>> snapshots_;
    uint32_t empty_assemblies_ = 0;
    size_t snapshot_elements_ = 0;
    uint32_t snapshot(std::vector<uint32_t> items);
    std::array<uint32_t, static_cast<size_t>(AssemblyEvent::Unloading)> handlers_{};
    std::map<std::pair<uint32_t, std::u16string>, uint32_t> resolved_;
    size_t image_bytes_ = 0;
    uint32_t ambient_ = 0;
    uint32_t full_name_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
