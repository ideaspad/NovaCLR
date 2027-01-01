#ifndef NOVACLR_VM_RESOURCE_WINDOWS_H
#define NOVACLR_VM_RESOURCE_WINDOWS_H

#include "gc/precise_heap.h"
#include "metadata/manifest_resource.h"
#include "types/instantiation.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <utility>

namespace novaclr::vm {

class ManagedAddress;
class ManagedHeap;
class ManagedValues;
class ResourceWindows;

// A capability, not a native pointer. Copies do not extend the scope's
// lifetime. Even a zero-length slice must belong to a live scope.
class ResourceWindow {
public:
    std::uint32_t size_bytes() const;
    ResourceWindow slice(std::uint64_t start, std::uint64_t count) const;
    ResourceWindow advance(std::int64_t delta) const;
    bool expired() const noexcept;
    bool belongs_to(const gc::PreciseHeap& heap) const noexcept {
        const auto grant = lease_.lock();
        return grant && grant->issuer == &heap && !expired();
    }

private:
    friend class ResourceWindows;
    friend class ManagedValues;
    gc::ObjectRef frame_owner(const gc::PreciseHeap& heap) const;
    struct Lease {
        Lease(const gc::PreciseHeap& heap, const ResourceWindows& directory)
            : issuer(&heap), windows(directory) {}
        const gc::PreciseHeap* issuer; // Identity only, never dereferenced.
        const ResourceWindows& windows;
    };
    // Copies outside active VM slots are weak. A live frame roots the
    // owner, but cannot keep a revoked publication valid.
    struct Publication {
        gc::ObjectRef owner;
        types::FieldId field;
        std::uintptr_t marker;
        std::weak_ptr<const Publication> source;
        bool derived;
    };
    using Key = std::pair<std::uint32_t, std::uint32_t>; // Image index and resource token.
    ResourceWindow(const std::shared_ptr<Lease>& lease, Key key, std::uint32_t length)
        : lease_(lease), key_(key), end_(length) {}

    std::weak_ptr<Lease> lease_;
    std::weak_ptr<const Publication> publication_;
    bool bound_ = false;
    Key key_;
    std::uint32_t start_ = 0;
    std::uint32_t position_ = 0;
    std::uint32_t end_;
};

// Owned by one ManagedHeap. Sealed image storage outlives the heap. Methods
// run with exclusive VM access, and no returned object contains a raw address.
class ResourceWindows {
public:
    ResourceWindows(const ResourceWindows&) = delete;
    ResourceWindows& operator=(const ResourceWindows&) = delete;
    ~ResourceWindows() noexcept { revoke(); }

    // Called only after the resource lookup authenticated the requesting
    // assembly. No host path, external file, or user-supplied mapping.
    ResourceWindow open(std::uint32_t image, const metadata::ManifestResource& resource);
    std::uint64_t read_unsigned(const ResourceWindow& window, std::uint64_t offset,
                                std::uint32_t width) const;
    void copy_to(const ResourceWindow& window, std::uint64_t start, gc::ObjectRef byte_array,
                 std::uint64_t destination, std::uint64_t count) const;
    void copy_to_address(ResourceWindow window, std::uint32_t start, const ManagedAddress& dst,
                         std::uint32_t count) const;

    // Only the authenticated reader and stream fields have resource offsets.
    void store(gc::ObjectRef owner, types::FieldId field, const ResourceWindow& window);
    std::optional<ResourceWindow> load(gc::ObjectRef owner, types::FieldId field) const;
    void clear(gc::ObjectRef owner, types::FieldId field);
    void revoke() noexcept;
    void sweep() noexcept;
    std::size_t field_count() const noexcept { return fields_.size(); }

private:
    friend class ManagedHeap;
    friend class ResourceWindow;
    explicit ResourceWindows(ManagedHeap& heap) noexcept : heap_(heap) {}
    using FieldKey = std::pair<std::uint64_t, types::FieldId>; // Allocation generation and field.
    struct Slot {
        std::shared_ptr<const ResourceWindow::Publication> publication;
        ResourceWindow window;
    };
    void require_open() const;
    std::uint32_t checked_offset(gc::ObjectRef owner, types::FieldId field) const;
    gc::ObjectRef owner_reference(gc::ObjectRef owner, types::Definition target) const;
    void check_origin(const ResourceWindow& window) const;
    Bytes read(const ResourceWindow& window, std::uint64_t start, std::uint64_t count) const;

    ManagedHeap& heap_;
    std::shared_ptr<ResourceWindow::Lease> lease_;
    std::map<ResourceWindow::Key, metadata::ManifestResource> images_;
    std::map<FieldKey, Slot> fields_;
    std::uintptr_t serial_ = 0;
    bool revoked_ = false;
};

}  // namespace novaclr::vm

#endif
