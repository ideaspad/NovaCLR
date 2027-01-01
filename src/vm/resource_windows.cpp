#include "resource_windows.h"

#include "managed_access.h"
#include "managed_heap.h"
#include "managed_values.h"

#include <cstring>

namespace novaclr::vm {
namespace {

void range(std::uint64_t start, std::uint64_t count, std::uint32_t limit) {
    if (start > limit || count > limit - start) {
        throw Failure{Error::BadArgument, "resource interval exceeds its window"};
    }
}

}  // namespace

bool ResourceWindow::expired() const noexcept {
    if (lease_.expired()) return true;
    if (!bound_) return false;
    const auto current = publication_.lock();
    return !current || (current->derived && current->source.expired());
}

gc::ObjectRef ResourceWindow::frame_owner(const gc::PreciseHeap& heap) const {
    // The directory revokes its lease before destruction. Access is
    // exclusive to the VM owner throughout this check and slot handoff.
    const auto grant = lease_.lock();
    if (!grant || grant->issuer != &heap) {
        throw Failure{Error::StaleHandle, "resource belongs to a different execution"};
    }
    if (!bound_) return {};
    const auto current = publication_.lock();
    if (!current || !heap.alive(current->owner)) {
        throw Failure{Error::StaleHandle, "expired resource frame owner"};
    }
    grant->windows.check_origin(*this);
    return current->owner;
}

std::uint32_t ResourceWindow::size_bytes() const {
    if (expired()) {
        throw Failure{Error::StaleHandle, "expired resource window"};
    }
    return end_ - position_;
}

ResourceWindow ResourceWindow::slice(std::uint64_t start, std::uint64_t count) const {
    range(start, count, size_bytes());
    auto result = *this;
    result.position_ += static_cast<std::uint32_t>(start);
    result.start_ = result.position_;
    result.end_ = result.position_ + static_cast<std::uint32_t>(count);
    return result;
}

ResourceWindow ResourceWindow::advance(std::int64_t delta) const {
    const auto available = size_bytes();
    if (delta < -static_cast<std::int64_t>(position_ - start_) || delta > available) {
        throw Failure{Error::BadArgument, "resource position outside its window"};
    }
    auto result = *this;
    result.position_ = static_cast<std::uint32_t>(position_ + delta);
    return result;
}

void ResourceWindows::require_open() const {
    if (revoked_) {
        throw Failure{Error::StaleHandle, "resource scope has been revoked"};
    }
}

ResourceWindow ResourceWindows::open(std::uint32_t image, const metadata::ManifestResource& resource) {
    require_open();
    const auto& scope = heap_.instances().scope();
    if (image >= scope.image_count()) {
        throw Failure{Error::BadArgument, "resource image index out of scope"};
    }
    // Reject even a descriptor from another copy of the same authenticated
    // DLL. Its weak directory identity must match this exact image.
    const auto location = resource.location(scope.image(image));
    if (!lease_) {
        lease_ = std::make_shared<ResourceWindow::Lease>(heap_.heap(), *this);
    }
    const ResourceWindow::Key key{image, resource.token()};
    images_.try_emplace(key, resource);
    return ResourceWindow(lease_, key, location.length);
}

Bytes ResourceWindows::read(const ResourceWindow& window, std::uint64_t start, std::uint64_t count) const {
    require_open();
    if (!lease_ || window.lease_.lock() != lease_) {
        throw Failure{Error::StaleHandle, "resource belongs to another execution scope"};
    }
    const auto found = images_.find(window.key_);
    if (found == images_.end()) {
        throw Failure{Error::StaleHandle, "unknown resource identity"};
    }
    range(start, count, window.size_bytes());
    check_origin(window);
    const auto& image = heap_.instances().scope().image(window.key_.first);
    return found->second.read(image, window.position_ + start, count);
}

std::uint64_t ResourceWindows::read_unsigned(const ResourceWindow& window, std::uint64_t offset,
                                             std::uint32_t width) const {
    if (width != 1 && width != 2 && width != 4 && width != 8) {
        throw Failure{Error::BadArgument, "invalid resource read width"};
    }
    const auto bytes = read(window, offset, width);
    std::uint64_t result = 0;
    for (std::uint32_t i = 0; i < width; ++i) {
        result |= static_cast<std::uint64_t>(bytes.data[i]) << (8 * i);
    }
    return result;
}

void ResourceWindows::copy_to(const ResourceWindow& window, std::uint64_t start, gc::ObjectRef byte_array,
                              std::uint64_t destination, std::uint64_t count) const {
    const auto bytes = read(window, start, count);
    auto& table = heap_.instances();
    if (heap_.type_id(byte_array) != table.szarray(table.primitive(5))) {
        throw Failure{Error::Unsupported, "resource copy requires a byte array"};
    }
    auto& heap = heap_.heap();
    range(destination, count, heap.length(byte_array));
    if (count > ManagedAccess::max_batch_bytes) {
        throw Failure{Error::LimitExceeded, "resource copy exceeds one managed batch"};
    }
    if (count) {
        const auto target = ManagedAccess::elements(heap, byte_array,
            static_cast<std::uint32_t>(destination), bytes.size);
        heap.write_bytes(byte_array, target.offset_bytes(), bytes.data, bytes.size);
    }
}

void ResourceWindows::copy_to_address(ResourceWindow window, std::uint32_t start,
                                      const ManagedAddress& dst, std::uint32_t count) const {
    const auto bytes = read(window, start, count);
    if (count > ManagedAccess::max_batch_bytes) {
        throw Failure{Error::LimitExceeded, "resource copy exceeds one managed batch"};
    }
    if (!dst.belongs_to(heap_.heap())) {
        throw Failure{Error::StaleHandle, "resource copy destination belongs to another heap"};
    }
    dst.check_block_permission(true);
    if (dst.contains_reference() || dst.contains_function()) {
        throw Failure{Error::Unsupported, "resource copy destination overlaps reference or function pointer"};
    }
    const auto target = dst.slice(0, count);
    if (target.contains_reference() || target.contains_function()) {
        throw Failure{Error::Unsupported, "resource copy target overlaps reference or function pointer"};
    }
    for (std::uint32_t pos = 0; pos < count;) {
        const auto rem = count - pos;
        const std::uint32_t width = rem >= 8u ? 8u : rem >= 4u ? 4u : rem >= 2u ? 2u : 1u;
        std::uint64_t bits = 0;
        std::memcpy(&bits, bytes.data + pos, width);
        target.slice(pos, width).store_bits(bits);
        pos += width;
    }
}

std::uint32_t ResourceWindows::checked_offset(gc::ObjectRef owner, types::FieldId field) const {
    require_open();
    auto& table = heap_.instances();
    const auto offset = heap_.layouts().resource_offset(field);
    const auto actual = heap_.type_id(owner);
    const auto& info = table.field(field);
    const auto& scope = table.scope();
    const auto type = table.type(actual).definition;
    if (heap_.heap().type(owner).shape != gc::HeapShape::Object || type.image != info.definition.image ||
        !type.token || offset % sizeof(std::uintptr_t) != 0) {
        throw Failure{Error::Unsupported, "invalid resource field receiver or layout"};
    }
    if (info.definition.token == 0x04001fb8) {
        // The pointer word is inherited. An arbitrary subclass of
        // UnmanagedMemoryStream is not a manifest resource stream.
        const auto& rows = scope.image(type.image).tables();
        if (table.base_type(actual) != info.owner ||
            rows.string(rows.column(type.token, 1)) != "ManifestResourceStream" ||
            scope.enclosing(type) != scope.find_type(type.image, "System.Reflection", "RuntimeAssembly").token) {
            throw Failure{Error::Unsupported, "unverified manifest stream type"};
        }
    } else if (actual != info.owner) {
        throw Failure{Error::Unsupported, "unverified resource reader type"};
    }
    if (heap_.heap().contains_reference(owner, offset, sizeof(std::uintptr_t))) {
        throw Failure{Error::Unsupported, "resource field intersects a managed reference"};
    }
    return offset;
}

// Only after resource_offset established a private framework layout.
// Follow the one physical reference of this exact closed owner type.
// A compatible base, a hidden shadow or a second match gives no grant.
gc::ObjectRef ResourceWindows::owner_reference(gc::ObjectRef owner, types::Definition target) const {
    auto& table = heap_.instances();
    types::FieldId match = 0;
    for (auto id : table.instance_fields(heap_.type_id(owner))) {
        const auto& value = table.type(table.field(id).value);
        if (value.definition != target || !value.arguments.empty()) continue;
        if (match) throw Failure{Error::Unsupported, "ambiguous resource owner"};
        match = id;
    }
    if (!match) throw Failure{Error::Unsupported, "missing resource owner"};
    return ManagedAccess::payload(heap_.heap(), owner)
        .slice(heap_.layouts().field_offset(match), sizeof(std::uintptr_t)).load_reference();
}

void ResourceWindows::check_origin(const ResourceWindow& window) const {
    if (!window.bound_) return;
    auto publication = window.publication_.lock();
    while (publication) {
        const auto owner = publication->owner;
        const auto offset = checked_offset(owner, publication->field);
        std::uintptr_t marker;
        std::memcpy(&marker, heap_.heap().data(owner).data + offset, sizeof(marker));
        if (marker != publication->marker) {
            throw Failure{Error::StaleHandle, "resource owner marker was replaced"};
        }
        auto& table = heap_.instances();
        if (!publication->derived) {
            // The base constructor initializes the storage before the
            // derived constructor publishes its assembly. Require the
            // canonical assembly on first use and every subsequent read.
            const auto assembly = owner_reference(owner, table.type(heap_.runtime_assembly_type()).definition);
            if (!assembly.address || heap_.assembly_image(assembly) != window.key_.first) {
                throw Failure{Error::StaleHandle, "wrong manifest stream assembly"};
            }
            return;
        }
        publication = publication->source.lock();
        if (publication && owner_reference(owner, table.type(table.field(publication->field).owner).definition)
                            != publication->owner) {
            throw Failure{Error::StaleHandle, "reader no longer owns the originating stream"};
        }
    }
    throw Failure{Error::StaleHandle, "resource publication has expired"};
}

std::optional<ResourceWindow> ResourceWindows::load(gc::ObjectRef owner, types::FieldId field) const {
    const auto offset = checked_offset(owner, field);
    std::uintptr_t marker;
    std::memcpy(&marker, heap_.heap().data(owner).data + offset, sizeof(marker));
    const auto found = fields_.find({owner.generation, field});
    if (!marker && found == fields_.end()) {
        return std::nullopt;
    }
    if (found == fields_.end() || found->second.publication->owner != owner ||
        found->second.publication->marker != marker) {
        throw Failure{Error::StaleHandle, "resource field does not match its slot identity"};
    }
    // Never reconstruct a grant from the scalar marker, even if its value
    // was copied verbatim from another live object's otherwise valid slot.
    const auto& result = found->second.window;
    read(result, 0, 0);
    return result;
}

void ResourceWindows::store(gc::ObjectRef owner, types::FieldId field, const ResourceWindow& window) {
    read(window, 0, 0);
    const auto offset = checked_offset(owner, field);
    if (serial_ == UINTPTR_MAX) {
        throw Failure{Error::LimitExceeded, "resource field marker limit"};
    }
    const auto marker = serial_ + 1;
    const auto source = window.publication_.lock();
    auto& table = heap_.instances();
    const bool derived = heap_.type_id(owner) == table.field(field).owner;
    if (derived != static_cast<bool>(source) || (source && source->derived)) {
        throw Failure{Error::Unsupported, "expected image to stream to reader provenance"};
    }
    if (source && owner_reference(owner, table.type(table.field(source->field).owner).definition) != source->owner) {
        throw Failure{Error::StaleHandle, "resource window belongs to a different stream"};
    }
    using Publication = ResourceWindow::Publication;
    auto publication = std::make_shared<const Publication>(Publication{owner, field, marker, source, derived});
    // A cursor may retreat in the original window, never before the
    // position published into a field or a slice derived from that field.
    auto bound = window.slice(0, window.size_bytes());
    bound.publication_ = publication;
    bound.bound_ = true;
    const Slot next{publication, bound};
    // Prepare storage before mutating the heap. Updating an existing weak
    // handle cannot allocate or throw. No poll splits the two publications.
    const auto inserted = fields_.try_emplace({owner.generation, field}, next);
    try {
        heap_.heap().write_bytes(owner, offset, &marker, sizeof(marker));
    } catch (...) {
        if (inserted.second) {
            fields_.erase(inserted.first);
        }
        throw;
    }
    inserted.first->second = next;
    serial_ = marker;
}

void ResourceWindows::clear(gc::ObjectRef owner, types::FieldId field) {
    const auto offset = checked_offset(owner, field);
    const std::uintptr_t zero = 0;
    heap_.heap().write_bytes(owner, offset, &zero, sizeof(zero));
    fields_.erase({owner.generation, field});
}

void ResourceWindows::sweep() noexcept {
    for (auto it = fields_.begin(); it != fields_.end();) {
        if (heap_.heap().alive(it->second.publication->owner)) {
            ++it;
        } else {
            it = fields_.erase(it);
        }
    }
}

void ResourceWindows::revoke() noexcept {
    revoked_ = true;
    lease_.reset();
    fields_.clear();
    images_.clear();
}

}  // namespace novaclr::vm
