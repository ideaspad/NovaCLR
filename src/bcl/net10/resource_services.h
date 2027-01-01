#ifndef NOVACLR_BCL_NET10_RESOURCE_SERVICES_H
#define NOVACLR_BCL_NET10_RESOURCE_SERVICES_H

#include "bcl/net10/lifetime_services.h"
#include "ir/checked.h"
#include "types/instantiation.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace novaclr::types {
class LayoutTable;
}

namespace novaclr::vm {
class ManagedHeap;
class ManagedValues;
}

namespace novaclr::bcl::net10 {

// High-bit namespace reserved for opt-in Win-x64 R9 embedded manifest resource
// services (ADR-0034 Accepted Option B). Carries lifetime_service_flag
// (0x80000000u) while remaining strictly disjoint from ordinary Service::*
// (< 0x80000000u), legacy LifetimeOp (0x80000001u..03u), LifetimeService
// (0x80000101u..1bu), and TracingService (0x80000201u..18u). Default R0..R8
// hosts, R6 static AOT, and Wasm32 reject every tag in this range.
inline constexpr std::uint32_t resource_service_tag_base = 0x80000300u;

enum class ResourceService : std::uint32_t {
    None = 0,
    OpenManifestResourceStream = 1,  // 0x80000301u: RuntimeAssembly::GetManifestResourceStream(string) (0x060085e6)
    GetManifestResourceNames = 2,    // 0x80000302u: RuntimeAssembly::GetManifestResourceNames() (0x060085f6)
    GetManifestResourceInfo = 3,     // 0x80000303u: RuntimeAssembly::GetManifestResourceInfo(string) (0x060085fa)
    ManifestStreamReadCore = 4,      // 0x80000304u: UnmanagedMemoryStream::ReadCore(Span<byte>) (0x0600978c)
    ManifestStreamReadByte = 5,      // 0x80000305u: UnmanagedMemoryStream::ReadByte() (0x0600978f)
    ManifestStreamDispose = 6,       // 0x80000306u: UnmanagedMemoryStream::Dispose(bool) (0x0600977e)
    ManifestStreamSetPosition = 7,   // 0x80000307u: UnmanagedMemoryStream::set_Position(long) (0x06009787)
    ManifestStreamReadArray = 8,     // 0x80000308u: UnmanagedMemoryStream::Read(byte[], int, int) (0x0600978a)
    ManifestStreamSeek = 9,          // 0x80000309u: UnmanagedMemoryStream::Seek(long, SeekOrigin) (0x06009790)
    ManifestStreamThrowClosed = 10,  // 0x8000030au: cold StreamClosed throw in 0x0600977f@0x09 & 0x06009786@0x09
    ThrowIfNullResourceArg = 11,     // 0x8000030bu: cold ArgumentNullException guard in 0x060085e5@0x09
    ConcatResourceName = 12          // 0x8000030cu: namespace + '.' + name concat in 0x060085e5@0x43
};

constexpr std::uint32_t resource_service_tag(ResourceService service) noexcept {
    const auto raw = static_cast<std::uint32_t>(service);
    if (raw == 0u || raw > static_cast<std::uint32_t>(ResourceService::ConcatResourceName)) {
        return 0u;
    }
    return resource_service_tag_base | raw;
}

constexpr ResourceService resource_service_from_tag(std::uint32_t tag) noexcept {
    if ((tag & ~0xffu) != resource_service_tag_base) {
        return ResourceService::None;
    }
    const auto raw = tag & 0xffu;
    if (raw == 0u || raw > static_cast<std::uint32_t>(ResourceService::ConcatResourceName)) {
        return ResourceService::None;
    }
    return static_cast<ResourceService>(raw);
}

constexpr bool is_resource_service_tag(std::uint32_t tag) noexcept {
    return resource_service_from_tag(tag) != ResourceService::None;
}

struct ResourceServiceDescriptor {
    ResourceService service = ResourceService::None;
    bool caller_restricted = true;
    bool wrapper_projected = true;
    bool non_null_result = false;
    // Always false: default R0..R8 hosts, R6 static AOT, and Wasm32 refuse.
    bool default_authorized = false;
};

struct ResourceWrapperBinding {
    ir::ManagedOp op = ir::ManagedOp::Call;
    std::uint32_t offset = UINT32_MAX;
    std::uint32_t token = 0;
    ir::ManagedBinding binding{};
};

// Verified IL projection for the pinned CoreLib 10.0.14 embedded manifest
// resource wrappers and UnmanagedMemoryStream operations. Eliminates raw
// uint8* pointers, QCallAssembly handles, and cold SR/StackFrameHelper paths
// without exposing native addresses or altering SR.UsingResourceKeys().
struct ResourceWrapperProof {
    std::vector<std::uint8_t> code;
    std::vector<ResourceWrapperBinding> bindings;
    std::vector<types::TypeId> locals;
    bool replace_locals = false;
    bool strip_regions = false;
    std::uint32_t min_max_stack = 0;

    Bytes il() const noexcept {
        return {code.data(), static_cast<std::uint32_t>(code.size())};
    }

    std::optional<ir::ManagedBinding> binding(ir::ManagedOp op, std::uint32_t token,
                                              std::uint32_t offset) const;
};

// Closed CoreLib 10.0.14 resource type layouts and field offsets verified
// against the authenticated implementation image.
struct ResourceLayouts {
    types::TypeId runtime_assembly = 0;
    types::TypeId manifest_stream = 0;
    types::TypeId unmanaged_stream = 0;
    types::TypeId manifest_info = 0;
    types::TypeId span_byte = 0;
    types::TypeId string_type = 0;
    types::TypeId string_array = 0;
    types::TypeId byte_array = 0;

    types::TypeId argument_null_ex = 0;
    types::TypeId argument_ex = 0;
    types::TypeId argument_out_of_range_ex = 0;
    types::TypeId object_disposed_ex = 0;
    types::TypeId io_ex = 0;
    types::TypeId not_supported_ex = 0;
    types::TypeId null_reference_ex = 0;

    types::FieldId ums_mem_field = 0;

    std::uint32_t ref_bytes = 0;
    std::uint32_t nuint_bytes = 0;

    std::uint32_t mrs_manifest_assembly = 0;
    std::uint32_t ums_buffer = 0;
    std::uint32_t ums_capacity = 0;
    std::uint32_t ums_offset = 0;
    std::uint32_t ums_length = 0;
    std::uint32_t ums_position = 0;
    std::uint32_t ums_access = 0;
    std::uint32_t ums_is_open = 0;

    std::uint32_t mri_ref_assembly = 0;
    std::uint32_t mri_file_name = 0;
    std::uint32_t mri_location = 0;

    std::uint32_t span_ref_offset = 0;
    std::uint32_t span_len_offset = 0;

    std::uint32_t ex_hresult = 0;
    std::uint32_t ex_xcode = 0;
    std::uint32_t ex_message = 0;
    std::uint32_t arg_ex_param_name = 0;
};

// Execution context passed from call_driver.cpp into execute_resource_service
// when running an authenticated Win-x64 R9 resource service site.
struct ResourceCallContext {
    const ir::ManagedSite& site;
    vm::ManagedValues& values;
    vm::ManagedHeap& heap;
    types::LayoutTable& layouts;
    void (*before_alloc)(void* ctx, types::TypeId type, std::uint32_t length) = nullptr;
    void* alloc_ctx = nullptr;
    void (*charge_steps)(void* ctx, std::uint64_t steps) = nullptr;
    void* step_ctx = nullptr;
    bool wrote_heap = false;
    std::uintptr_t thrown_address = 0;
    std::uint64_t thrown_generation = 0;
};

// Immutable descriptor for any ResourceService enumerator.
const ResourceServiceDescriptor& describe_resource_service(ResourceService service) noexcept;

// Returns a verified IL projection for the pinned CoreLib 10.0.14 embedded
// manifest resource wrappers. Callers must gate use behind Win-x64 R9
// allow_lifetime && allow_resources.
std::optional<ResourceWrapperProof> prove_resource_wrapper(types::InstantiationTable& table,
                                                           types::MethodId caller);

// Pure-const re-verification of any planned ManagedSite carrying a
// ResourceService tag (0x80000301u..0x8000030cu). Enforces authenticated
// CoreLib MVID, exact caller/target/offset allowlists, exact raw CoreLib IL,
// locals and EH bytes, clean ManagedBinding flags, exact ValueTypes, and
// complete GC site.roots. Call ONLY when allow_lifetime && allow_resources.
bool valid_resource_service_site(const types::InstantiationTable& table,
                                 types::MethodId caller,
                                 const ir::ManagedSite& site);

// Concrete runtime allocation type produced by a ResourceService call, used by
// DispatchClosure::observe to introduce concrete receivers (such as
// RuntimeAssembly+ManifestResourceStream) without synthetic casts.
types::TypeId resource_service_allocation_type(types::InstantiationTable& table,
                                               std::uint32_t service_tag);

// All concrete managed exception types that a ResourceService call site can
// allocate and raise at runtime, used by managed_plan.cpp and
// DispatchClosure::observe to prepare layouts and virtual dispatch receivers.
std::vector<types::TypeId> resource_service_exception_types(types::InstantiationTable& table,
                                                            std::uint32_t service_tag);

// Verify closed layouts and field offsets for RuntimeAssembly,
// ManifestResourceStream, UnmanagedMemoryStream, ManifestResourceInfo,
// Span<byte>, and the CoreLib exception types used by R9 resource services.
ResourceLayouts verify_resource_layouts(types::InstantiationTable& table,
                                        types::LayoutTable& layouts);

// Execute one pre-verified ResourceService site (0x80000301u..0x8000030cu).
// Callers must enforce allow_resources && needs_resources && R9 runtime gate.
void execute_resource_service(ResourceCallContext& call);

}  // namespace novaclr::bcl::net10

#endif
