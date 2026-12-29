#ifndef NOVACLR_VM_TYPED_LINKED_RUNTIME_INFO_H
#define NOVACLR_VM_TYPED_LINKED_RUNTIME_INFO_H

#include "vm/typed/linked_manifest.h"
#include "vm/typed/numbers.h"
#include "vm/typed/plan.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

namespace novaclr::vm::typed {

class StringPool;

// Executes original .NET 10.0.14 System.Private.CoreLib IL for
// System.Runtime.InteropServices.OSPlatform and RuntimeInformation.
// Only genuine OS/VM leaves (P/Invoke, InternalCall, JIT intrinsics,
// CoreLib resources, and FieldRVA tables) cross out of CoreLib IL.
class LinkedRuntimeInfo final {
public:
    // Per-context persistent CoreLib static fields (stored inside private
    // ImageHeap in execute.cpp so every context/domain is isolated and GC-rooted).
    struct State {
        bool os_platform_cctor_done = false;
        std::array<uint32_t, 4> os_platforms{}; // FreeBSD, Linux, OSX, Windows
        bool comparer_cctor_done = false;
        bool marvin_cctor_done = false;
        uint64_t marvin_seed = 0;
        int32_t os_arch_plus_one = 0;
        uint32_t os_description = 0;
        // Cached Environment.s_osVersion (OperatingSystem + Version payload).
        bool has_os_version = false;
        int32_t os_version_platform = 0;
        std::array<int32_t, 4> os_version_parts{};
        uint32_t os_version_service_pack = 0;

        template<class Visit>
        void append_string_roots(Visit&& visit) const {
            for (const auto id : os_platforms) {
                if (id) visit(id);
            }
            if (os_description) visit(os_description);
            if (os_version_service_pack) visit(os_version_service_pack);
        }
    };

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        int32_t hresult = 0;
    };

    using Trace = LinkedManifest::Trace;
    using Resource = std::function<uint32_t(const Module&, uint32_t)>;

    LinkedRuntimeInfo(const Module& core, uint32_t declaration, uint32_t owner,
                      bool constrained_object = false);

    const Image& image() const;
    const Method& target() const;
    const Signature& signature() const;
    Type receiver() const;
    bool instance() const;
    bool constrained_object() const;
    size_t bytes() const;

    Number execute(State& state, StringPool& strings, uint32_t receiver_bits,
                   const std::array<uint32_t, 2>& args, Kind arg0_kind,
                   uint64_t& budget, uint32_t depth,
                   const Trace& trace, const Resource& resource) const;

private:
    struct Graph;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
