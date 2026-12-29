#ifndef NOVACLR_VM_LOADING_LOAD_CONTEXT_H
#define NOVACLR_VM_LOADING_LOAD_CONTEXT_H

#include "metadata/image.h"
#include "metadata/type_spec.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace novaclr::vm::loading {

struct LoadedState;

struct ResourceDecimal {
    // Low, middle, high and flags, matching Decimal.GetBits.
    std::array<uint32_t, 4> bits;
};

struct ResourceTimeSpan {
    int64_t ticks;
};

struct ResourceDateTime {
    int64_t ticks;
    bool utc;  // False denotes Unspecified. Local requires a time zone adapter.
};

struct ResourceStream {
    std::vector<uint8_t> bytes;
};

using ResourceValue = std::variant<std::string, bool, char16_t, uint8_t, int8_t, int16_t,
                                   uint16_t, int32_t, uint32_t, int64_t, uint64_t, float,
                                   double, std::vector<uint8_t>, ResourceDecimal,
                                   ResourceTimeSpan, ResourceDateTime, ResourceStream>;

class AssemblyHandle {
public:
    AssemblyHandle() = default;

private:
    friend class LoadContext;
    AssemblyHandle(const std::shared_ptr<const LoadedState>& owner, size_t index)
        : owner_(owner), index_(index) {}
    std::weak_ptr<const LoadedState> owner_;
    size_t index_ = 0;
};

class TypeHandle {
public:
    TypeHandle() = default;

private:
    friend class LoadContext;
    TypeHandle(AssemblyHandle module, uint32_t rid) : module_(module), rid_(rid) {}
    AssemblyHandle module_;
    uint32_t rid_ = 0;
};

struct TypeLocation {
    std::string assembly;
    std::array<uint8_t, 16> mvid;
    uint32_t type_rid;
};

struct MethodInstantiation {
    TypeHandle declaring_type;
    std::vector<metadata::TypeNode> declaring_arguments;
    std::vector<metadata::TypeNode> arguments;
    // One generation-checked definition per nonzero type_token in preorder,
    // declaring trees first, then method trees. Raw tokens are module-local.
    std::vector<TypeHandle> named_types;
};

struct MethodLocation {
    TypeLocation type;
    uint32_t token;
    uint16_t flags;
    uint16_t impl_flags;
    std::vector<uint8_t> signature;
    std::optional<MethodInstantiation> instantiation = std::nullopt;
};

struct InvocationError {
    uint32_t token = 0;
    uint32_t il_offset = 0;
    std::array<uint8_t, 16> mvid{};
    uint32_t initializer_token = 0;
    std::array<uint8_t, 16> initializer_mvid{};
    bool cached = false;
};

enum class InitializationPolicy { Reject, ExplicitI32 };

struct ResolutionRequest {
    std::string caller;    // Assembly definition identity.
    std::string assembly;  // AssemblyRef identity, or expected satellite definition.
    uint32_t reference_rid;  // Zero for satellite requests.
};

enum class ResolutionDecision { Decline, Supply, Reject, Share };
enum class VersionPolicy {
    Exact,
    AllowHigherLoaded,
    // A resolving handler may choose the first version for the requested
    // local simple name. Later references consult the bound identities.
    ResolverCompatible
};

struct Resolution {
    ResolutionDecision decision = ResolutionDecision::Decline;
    std::vector<uint8_t> image;
    // Share is an explicit capability from an active generation on this
    // thread. No new image may accompany it. Supply still owns its bytes.
    std::optional<AssemblyHandle> shared = std::nullopt;
};

struct LoadEvents {
    std::vector<std::function<Resolution(const ResolutionRequest&)>> resolving;
    std::vector<std::function<void()>> unloading;
    // Internal frame observer, called after entry. The caller owns observer
    // throughout execution. The originating context rejects reentry.
    void* observer = nullptr;
    void (*on_enter)(void*, uint32_t token, uint32_t depth) noexcept = nullptr;
};

// A single owner serializes operations on one context. Only an explicit
// Share response retains another generation's modules and initialization
// cells. All returned descriptions are copies. ParseError aborts
// an operation before publication, including failed loads and lookups.
class LoadContext {
public:
    LoadContext();
    explicit LoadContext(LoadEvents events, VersionPolicy versions = VersionPolicy::Exact,
                         InitializationPolicy initialization = InitializationPolicy::Reject);
    LoadContext(const LoadContext&) = delete;
    LoadContext& operator=(const LoadContext&) = delete;

    // First image is the root. Each external identity must be supplied
    // explicitly in the exact read_assembly_ref() format.
    AssemblyHandle load(const std::vector<std::vector<uint8_t>>& images,
                        const std::vector<std::string>& platform,
                        const std::vector<std::vector<uint8_t>>& satellites = {});
    // Ask the configured handlers for a missing satellite. Success is cached
    // for this generation. Only the defining context may add a satellite.
    // Even late additions require the reader's own explicit platform grants.
    // No implicit requests are made by resource lookups.
    void resolve_satellite(const AssemblyHandle& source, std::string_view culture);
    // Empty culture reads the selected module. Nonempty cultures require an
    // exact satellite. The result owns its bytes.
    std::vector<uint8_t> resource(const AssemblyHandle& source, std::string_view name,
                                  std::string_view culture = {}) const;
    // ResourceWriter v2 keys are ordinal UTF-16. Strings are returned as UTF-8.
    // Missing keys fall back through the requested culture to the neutral set.
    std::optional<ResourceValue> get_resource(const AssemblyHandle& source, std::string_view base_name,
                                              std::u16string_view key, std::string_view culture = {}) const;
    AssemblyHandle dependency(const AssemblyHandle& source, uint32_t reference_rid) const;
    TypeHandle resolve(const AssemblyHandle& source, std::string_view type) const;
    TypeLocation describe(const TypeHandle& type) const;
    // Validate each handle with its own context. Reloading identical bytes
    // creates a new definition even when the MVID and TypeDef RID match.
    bool same_type(const TypeHandle& type, const LoadContext& other, const TypeHandle& other_type) const;
    // Failures preserve out. Diagnostics never borrow method or image pointers.
    int32_t invoke_i32(const TypeHandle& type, std::string_view method_name,
                       std::string_view signature, const int32_t* args, uint32_t count,
                       int32_t& out, uint64_t budget = 1000000, uint32_t max_depth = 64,
                       InvocationError* error = nullptr) const noexcept;
    int32_t unload() noexcept;
    // MemberRef returns the open declaration. A closed external MethodSpec
    // additionally identifies the public static instantiation. Neither lookup
    // runs type initializers or authorizes invocation.
    MethodLocation describe_member(const AssemblyHandle& source, uint32_t token) const;
    // Explicitly close a public instance MemberRef or MethodSpec on a
    // constructed external type. This describes the declaration, not an
    // override selected from a receiver or an executable call target.
    MethodLocation describe_instance(const AssemblyHandle& source, uint32_t token) const;

private:
    MethodLocation lookup_member(const AssemblyHandle& source, uint32_t token, bool instance) const;
    size_t check(const AssemblyHandle& handle) const;
    const std::shared_ptr<const uint8_t> owner_;
    const LoadEvents events_;
    const VersionPolicy versions_;
    const InitializationPolicy initialization_;
    mutable bool busy_ = false;
    std::shared_ptr<LoadedState> state_;
};

}  // namespace novaclr::vm::loading

#endif
