#include "precise_heap.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <new>
#include <utility>

namespace novaclr::gc {
namespace {

constexpr std::uint32_t word_bytes = sizeof(std::uintptr_t);
constexpr std::uint32_t header_bytes = 2 * word_bytes;
constexpr std::uint32_t block_alignment = 8;
constexpr std::uint32_t max_heap_type_alignment = 16;

std::uint32_t effective_heap_alignment(std::uint32_t align) {
    if (!align || align > max_heap_type_alignment || (align & (align - 1u)) != 0) {
        throw Failure{Error::Unsupported, "unsupported heap type alignment"};
    }
    return align > block_alignment ? block_alignment : align;
}
#if defined(__wasm32__)
// Only native-width component storage is enabled here. This does not grant
// the x64 framework package any execution rights on a 32-bit target.
constexpr std::uint32_t target_word_bytes = 4;
#else
constexpr std::uint32_t target_word_bytes = 8;
#endif

std::uint64_t next_generation() {
    // Generations also distinguish a new heap reusing a former heap's storage.
    static std::atomic<std::uint64_t> next{1};
    auto value = next.load(std::memory_order_relaxed);
    for (;;) {
        if (value == UINT64_MAX) {
            throw Failure{Error::LimitExceeded, "allocation generation exhausted"};
        }
        if (next.compare_exchange_weak(value, value + 1, std::memory_order_relaxed)) {
            return value;
        }
    }
}

std::uint32_t payload_size(const HeapType& type, std::uint32_t length, std::uint32_t method = 0) {
    const auto& layout = type.layout;
    const auto target = layout.target();
    if (word_bytes != target_word_bytes || target.pointer_bytes != word_bytes || target.align64_bytes != 8 ||
        type.requires_finalization != (method != 0) ||
        (type.requires_finalization && (type.shape != HeapShape::Object || !type.type_id))) {
        throw Failure{Error::Unsupported, "unsupported heap type or target"};
    }
    if (type.shape != HeapShape::Array && type.shape != HeapShape::String && length != 0) {
        throw Failure{Error::BadArgument, "length on non-array allocation"};
    }
    using types::StorageKind;
    switch (type.shape) {
    case HeapShape::Array: {
        if (length > INT32_MAX) {
            throw Failure{Error::BadArgument, "invalid array length"};
        }
        // B is 8-aligned and D = B + 2P is 8-aligned. Array elements begin at
        // D + array_prefix(layout), preserving alignment up to block_alignment.
        // 16-byte SIMD vectors (Vector128<T>) keep logical 16-byte layout
        // alignment while using 8-byte heap alignment (matching CoreCLR x64).
        const auto align = layout.alignment_bytes();
        if (!align || align > max_heap_type_alignment || (align & (align - 1u)) != 0) {
            throw Failure{Error::Unsupported, "array header cannot guarantee element alignment"};
        }
        const auto heap_align = align > block_alignment ? block_alignment : align;
        const auto prefix = PreciseHeap::array_prefix(layout);
        if ((header_bytes + prefix) % heap_align != 0) {
            throw Failure{Error::Unsupported, "array header cannot guarantee element alignment"};
        }
        if (layout.kind() != StorageKind::ObjectData) {
            return prefix + layout.array_bytes(length, UINT32_MAX - prefix);
        }
        break;
    }
    case HeapShape::String:
        // data = int32 length, UTF-16 units and one additional zero unit.
        if (layout.kind() == StorageKind::ObjectData && layout.size_bytes() == 6 &&
            layout.reference_offsets().empty() && layout.field_offsets().size() == 2 &&
            layout.field_offsets()[0] == 0 && layout.field_offsets()[1] == 4) {
            static_assert(max_string_units <= (UINT32_MAX - 6) / 2);
            if (length > max_string_units) {
                throw Failure{Error::LimitExceeded, "string length exceeds target limit"};
            }
            return 6 + length * 2;
        }
        break;
    case HeapShape::Object:
        if (layout.kind() == StorageKind::ObjectData) {
            (void)effective_heap_alignment(layout.alignment_bytes());
            return layout.size_bytes();
        }
        break;
    case HeapShape::Box:
        if (layout.kind() != StorageKind::ObjectData && layout.kind() != StorageKind::Reference) {
            (void)effective_heap_alignment(layout.alignment_bytes());
            return layout.size_bytes();
        }
        break;
    }
    throw Failure{Error::Unsupported, "invalid storage kind for heap shape"};
}

std::uint64_t allocation_bytes(std::uint32_t data_bytes) noexcept {
    const std::uint64_t unrounded = static_cast<std::uint64_t>(data_bytes) + header_bytes;
    return (unrounded + block_alignment - 1) / block_alignment * block_alignment;
}

std::uintptr_t read_address(const std::uint8_t* slot) noexcept {
    std::uintptr_t address;
    std::memcpy(&address, slot, sizeof(address));
    return address;
}

}  // namespace

PreciseHeap::PreciseHeap(std::uint64_t heap_budget_bytes, std::uint32_t object_limit)
    : heap_budget_bytes_(heap_budget_bytes), object_limit_(object_limit) {}

void PreciseHeap::require_mutable() const {
    if (tracing_) {
        throw Failure{Error::InternalError, "heap mutation during collection"};
    }
}

ObjectRef PreciseHeap::allocate(const HeapType& type, std::uint32_t length) {
    if (type.shape == HeapShape::String) {
        throw Failure{Error::Unsupported, "string requires a verified initialization source"};
    }
    return allocate_block(type, length, {});
}

ObjectRef PreciseHeap::allocate_finalizable(const HeapType& type, std::uint32_t method) {
    if (!method) {
        throw Failure{Error::Unsupported, "missing finalizer method"};
    }
    return allocate_block(type, 0, {}, false, method);
}

bool PreciseHeap::should_collect_finalizable(const HeapType& type, std::uint32_t method) const {
    return method && !finalizers_closed_ && pressure(type, 0, nullptr, method);
}

bool PreciseHeap::has_finalizer(ObjectRef object) const {
    // Suppression and completion leave a class eligible for registration.
    return require(object).type->requires_finalization;
}

std::uint32_t PreciseHeap::finalizer_method(ObjectRef object) const {
    const auto& block = require(object);
    if (!block.type->requires_finalization) {
        return 0;
    }
    const auto it = finalizers_.find(object.address);
    if (it == finalizers_.end() || it->second.object != object) {
        throw Failure{Error::InternalError, "inconsistent finalization registration"};
    }
    return it->second.method;
}

ObjectRef PreciseHeap::allocate_string(const HeapType& type, Bytes utf16_le) {
    if (type.shape != HeapShape::String || utf16_le.size % 2 != 0 || (utf16_le.size && !utf16_le.data)) {
        throw Failure{Error::BadArgument, "invalid UTF-16 storage"};
    }
    return allocate_block(type, utf16_le.size / 2, utf16_le);
}

ObjectRef PreciseHeap::begin_string(const HeapType& type, std::uint32_t length) {
    // String.Ctor returns the interned Empty before calling FastAllocateString.
    if (type.shape != HeapShape::String || length == 0) {
        throw Failure{Error::BadArgument, "expected a nonempty string construction"};
    }
    return allocate_block(type, length, {}, true);
}

bool PreciseHeap::building_string(ObjectRef owner) const {
    return require(owner).construction != nullptr;
}

PreciseHeap::Block& PreciseHeap::require_building(ObjectRef owner) {
    require_mutable();
    const auto it = blocks_.find(owner.address);
    if (it == blocks_.end() || it->second.generation != owner.generation) {
        throw Failure{Error::StaleHandle, "invalid string owner"};
    }
    if (!it->second.construction) {
        throw Failure{Error::Unsupported, "expected unpublished string"};
    }
    return it->second;
}

void PreciseHeap::begin_string_write(ObjectRef owner) {
    auto& state = *require_building(owner).construction;
    if (state.claimed) {
        throw Failure{Error::Unsupported, "string writer already issued"};
    }
    state.claimed = true;
}

void PreciseHeap::write_string_bytes(ObjectRef owner, std::uint32_t offset, const void* source,
                                     std::uint32_t count) {
    auto& block = require_building(owner);
    auto& state = *block.construction;
    if (!state.claimed) {
        throw Failure{Error::Unsupported, "missing string writer"};
    }
    const auto end = block.data_bytes - 2;  // Exclude trailing NUL and alignment padding.
    if (!source || count == 0 || offset < 4 || offset > end || count > end - offset) {
        throw Failure{Error::BadArgument, "invalid string construction range"};
    }
    std::memmove(block.storage.get() + header_bytes + offset, source, count);
    // The VM submits bounded copy segments, with no poll between copying
    // and accounting. Each byte contributes exactly once, even if zero.
    for (std::uint32_t i = offset - 4; i < offset - 4 + count; ++i) {
        auto& group = state.covered[i / 8];
        const auto bit = static_cast<std::uint8_t>(1u << (i % 8));
        if ((group & bit) == 0) {
            group |= bit;
            --state.remaining;
        }
    }
}

void PreciseHeap::finish_string(ObjectRef owner) {
    auto& block = require_building(owner);
    if (block.construction->remaining != 0) {
        throw Failure{Error::Unsupported, "incomplete string construction"};
    }
    block.construction.reset();
}

void PreciseHeap::finish_zero_string(ObjectRef owner) {
    auto& block = require_building(owner);
    const auto& state = *block.construction;
    if (!state.claimed || state.remaining != block.length * 2) {
        throw Failure{Error::Unsupported, "incomplete string construction"};
    }
    block.construction.reset();
}

ObjectRef PreciseHeap::allocate_block(const HeapType& type, std::uint32_t length, Bytes utf16_le,
                                      bool constructing, std::uint32_t method) {
    require_mutable();
    const auto data_bytes = payload_size(type, length, method);
    if (method && finalizers_closed_) {
        throw Failure{Error::WrongState, "finalization service closed"};
    }
    if (method && registrations_ == object_limit_) {
        throw Failure{Error::LimitExceeded, "finalizer registration limit"};
    }
    const auto bytes = allocation_bytes(data_bytes);
    if (bytes > UINT32_MAX || bytes > heap_budget_bytes_ - live_bytes_ || blocks_.size() >= object_limit_) {
        throw Failure{Error::LimitExceeded, "managed heap allocation limit"};
    }

    // The block is still private. Zero the state word, all managed slots and
    // padding before publishing O. No charge is committed if insertion fails.
    const auto block_bytes = static_cast<std::uint32_t>(bytes);
    auto storage = std::make_unique<std::uint8_t[]>(block_bytes);
    auto* const object = storage.get() + word_bytes;
    auto* const data = storage.get() + header_bytes;
    const auto prefix = type.shape == HeapShape::Array ? array_prefix(type.layout) : 0;
    const auto heap_align = effective_heap_alignment(type.layout.alignment_bytes());
    if (reinterpret_cast<std::uintptr_t>(storage.get()) % block_alignment != 0 ||
        reinterpret_cast<std::uintptr_t>(data + prefix) % heap_align != 0) {
        throw Failure{Error::Unsupported, "unaligned heap storage"};
    }
    const HeapType* descriptor = &type;
    std::memcpy(object, &descriptor, sizeof(descriptor));
    if (type.shape == HeapShape::Array || type.shape == HeapShape::String) {
        std::memcpy(data, &length, sizeof(length));
    }
    if (utf16_le.size) {
        std::memcpy(data + sizeof(length), utf16_le.data, utf16_le.size);
    }
    const ObjectRef result{reinterpret_cast<std::uintptr_t>(object), next_generation()};
    Block block{std::move(storage), descriptor, result.generation, length, data_bytes, block_bytes};
    if (constructing) {
        // Allocate scratch only after all size/limit checks, before committing
        // a live block. Its lifetime ends on freeze or on failed-frame sweep.
        auto state = std::make_unique<Construction>();
        state->remaining = length * 2;
        state->covered = std::make_unique<std::uint8_t[]>((length + 3) / 4);
        block.construction = std::move(state);
    }
    const auto allocated = blocks_.emplace(result.address, std::move(block));
    if (!allocated.second) {
        throw Failure{Error::InternalError, "duplicate live heap address"};
    }
    if (method) {
        // Publish both records or neither. No stop or user code is allowed
        // between insertion and registration, including allocation failure.
        try {
            if (!finalizers_.emplace(result.address, Finalizer{result, method}).second) {
                throw Failure{Error::InternalError, "duplicate finalizer registration"};
            }
        } catch (...) {
            blocks_.erase(allocated.first);
            throw;
        }
        ++registrations_;
        if (active_) {
            fallback_ = true;
        }
    }
    live_bytes_ += bytes;
    return result;
}

bool PreciseHeap::should_collect() const noexcept {
    // After each successful sweep allow 75% of the remaining capacity to be
    // allocated again. Subtracting a quarter avoids multiplying large limits.
    if (tracing_ || live_objects() == survivor_count_) {
        return false;
    }
    return live_bytes_ >= heap_budget_bytes_ - (heap_budget_bytes_ - survivor_bytes_) / 4 ||
           live_objects() >= object_limit_ - (object_limit_ - survivor_count_) / 4;
}

bool PreciseHeap::should_collect(const HeapType& type, std::uint32_t length) const {
    return pressure(type, length, nullptr);
}

bool PreciseHeap::should_collect(const HeapType& first, std::uint32_t length, const HeapType& second) const {
    return pressure(first, length, &second);
}

bool PreciseHeap::should_collect_batch(const AllocationRequest* requests, std::size_t count) const {
    if (tracing_ || blocks_.empty() || !requests || !count) {
        return false;
    }
    if (count > object_limit_) {
        return false;
    }
    std::uint64_t total_bytes = 0;
    try {
        for (std::size_t i = 0; i < count; ++i) {
            if (!requests[i].type) {
                return false;
            }
            const auto bytes = allocation_bytes(payload_size(*requests[i].type, requests[i].length));
            if (bytes > UINT32_MAX || bytes > heap_budget_bytes_ - total_bytes) {
                return false;
            }
            total_bytes += bytes;
        }
    } catch (const Failure&) {
        return false;
    }
    return should_collect() || total_bytes > heap_budget_bytes_ - live_bytes_ ||
           count > object_limit_ - live_objects();
}

bool PreciseHeap::pressure(const HeapType& type, std::uint32_t length, const HeapType* second,
                           std::uint32_t method) const {
    if (tracing_ || blocks_.empty()) {
        return false;
    }
    std::uint64_t bytes;
    try {
        bytes = allocation_bytes(payload_size(type, length, method));
        if (bytes > UINT32_MAX) {
            return false;
        }
        if (second) {
            const auto additional = allocation_bytes(payload_size(*second, 0));
            if (additional > UINT32_MAX) {
                return false;
            }
            bytes += additional;
        }
    } catch (const Failure&) {
        // Invalid shapes and lengths are reported by the actual operation.
        // No collection can make an invalid request admissible.
        return false;
    }
    const auto count = second ? 2u : 1u;
    if (count > object_limit_ || bytes > heap_budget_bytes_) {
        return false;
    }
    // A large request may fail before the soft threshold. Even without
    // intervening allocations, roots can have been released since a sweep.
    return should_collect() || bytes > heap_budget_bytes_ - live_bytes_ ||
           count > object_limit_ - live_objects() || (method && registrations_ == object_limit_);
}

bool PreciseHeap::alive(ObjectRef object) const noexcept {
    const auto it = blocks_.find(object.address);
    return it != blocks_.end() && it->second.generation == object.generation;
}

const PreciseHeap::Block& PreciseHeap::require(ObjectRef object) const {
    const auto it = blocks_.find(object.address);
    if (it == blocks_.end() || it->second.generation != object.generation) {
        throw Failure{Error::StaleHandle, "invalid heap owner"};
    }
    return it->second;
}

std::uint32_t PreciseHeap::try_identity_hash(ObjectRef object) const {
    return object == ObjectRef{} ? 0 : require(object).identity_hash;
}

std::uint32_t PreciseHeap::identity_hash(ObjectRef object) {
    if (object == ObjectRef{}) return 0;
    require_mutable();
    const auto it = blocks_.find(object.address);
    if (it == blocks_.end() || it->second.generation != object.generation) {
        throw Failure{Error::StaleHandle, "invalid identity hash owner"};
    }
    auto& value = it->second.identity_hash;
    // The sequence belongs to this heap. Neither an address nor an allocation
    // generation enters the result. Keep the stamp on the allocation record,
    // outside cloneable payload and GC roots. Collisions are intentional.
    if (!value) {
        do {
            hash_sequence_ += 0x9e3779b9u;
            value = hash_sequence_ >> 6;
        } while (!value);
    }
    return value;
}

ObjectRef PreciseHeap::checked_ref(std::uintptr_t address) const {
    if (!address) {
        return {};
    }
    const auto it = blocks_.find(address);
    if (it == blocks_.end()) {
        throw Failure{Error::InternalError, "unrecognized managed reference"};
    }
    return {address, it->second.generation};
}

const HeapType& PreciseHeap::type(ObjectRef object) const {
    return *require(object).type;
}

const types::ManagedLayout& PreciseHeap::layout(ObjectRef object) const {
    return type(object).layout;
}

std::uint32_t PreciseHeap::length(ObjectRef array) const {
    const auto& block = require(array);
    if (block.type->shape != HeapShape::Array) {
        throw Failure{Error::BadArgument, "array expected"};
    }
    return block.length;
}

std::uint32_t PreciseHeap::string_length(ObjectRef string) const {
    const auto& block = require(string);
    if (block.type->shape != HeapShape::String) {
        throw Failure{Error::BadArgument, "string expected"};
    }
    return block.length;
}

std::uint32_t PreciseHeap::array_prefix(const types::ManagedLayout& layout) noexcept {
    const auto align = layout.alignment_bytes();
    const auto capped = align > block_alignment ? block_alignment : align;
    const auto step = capped > word_bytes ? capped : word_bytes;
    return (word_bytes + step - 1u) & ~(step - 1u);
}

Bytes PreciseHeap::data(ObjectRef object) const {
    const auto& block = require(object);
    return {block.storage.get() + header_bytes, block.data_bytes};
}

bool PreciseHeap::overlaps_slots(const Block& block, std::uint32_t offset, std::uint32_t count,
                                 const std::vector<std::uint32_t>& slots) {
    if (offset > block.data_bytes || count > block.data_bytes - offset) {
        throw Failure{Error::BadArgument, "heap payload range out of bounds"};
    }
    const auto& layout = block.type->layout;
    const auto prefix = block.type->shape == HeapShape::Array ? array_prefix(layout) : 0;
    const auto end = offset + count;
    if (count == 0 || slots.empty() || end <= prefix) {
        return false;
    }
    // Look for the first candidate in this element or its successor. Rounding
    // down includes a slot straddling the left edge of the byte range.
    const auto start = (std::max)(offset, prefix) - prefix;
    const auto stride = layout.size_bytes();
    const auto local = start % stride;
    const auto position = std::lower_bound(slots.begin(), slots.end(), local - local % word_bytes);
    const std::uint64_t base = prefix + start - local;
    const auto next = position == slots.end() ? base + stride + slots.front() : base + *position;
    return next < end;
}

bool PreciseHeap::straddles_slot(const Block& block, std::uint32_t pos,
                                 const std::vector<std::uint32_t>& slots) {
    const auto prefix = block.type->shape == HeapShape::Array ? array_prefix(block.type->layout) : 0;
    if (slots.empty() || pos <= prefix || pos >= block.data_bytes) {
        return false;
    }
    const auto stride = block.type->layout.size_bytes();
    const auto local = (pos - prefix) % stride;
    if (!local) {
        return false;
    }
    const auto it = std::lower_bound(slots.begin(), slots.end(), local);
    return it != slots.begin() && (*(it - 1) + word_bytes > local);
}

bool PreciseHeap::overlaps_reference(const Block& block, std::uint32_t offset, std::uint32_t count) {
    return overlaps_slots(block, offset, count, block.type->layout.reference_offsets());
}

bool PreciseHeap::contains_reference(ObjectRef object, std::uint32_t offset, std::uint32_t count) const {
    return overlaps_reference(require(object), offset, count);
}

bool PreciseHeap::function_slot(ObjectRef object, std::uint32_t offset) const {
    const auto& block = require(object);
    const auto& slots = block.type->layout.function_offsets();
    const auto prefix = block.type->shape == HeapShape::Array ? array_prefix(block.type->layout) : 0;
    if (slots.empty() || offset < prefix || offset % word_bytes != 0 ||
        offset > block.data_bytes || word_bytes > block.data_bytes - offset) {
        return false;
    }
    const auto local = (offset - prefix) % block.type->layout.size_bytes();
    return std::binary_search(slots.begin(), slots.end(), local);
}

bool PreciseHeap::contains_function(ObjectRef object, std::uint32_t offset, std::uint32_t count) const {
    const auto& block = require(object);
    return overlaps_slots(block, offset, count, block.type->layout.function_offsets());
}

bool PreciseHeap::complete_function_slots(ObjectRef object, std::uint32_t offset,
                                          std::uint32_t count) const {
    const auto& block = require(object);
    if (offset > block.data_bytes || count > block.data_bytes - offset) {
        throw Failure{Error::BadArgument, "heap payload range out of bounds"};
    }
    const auto& slots = block.type->layout.function_offsets();
    if (!count || slots.empty()) {
        return true;
    }
    return !straddles_slot(block, offset, slots) && !straddles_slot(block, offset + count, slots);
}

bool PreciseHeap::reference_slot(ObjectRef object, std::uint32_t offset) const {
    const auto& block = require(object);
    return offset % word_bytes == 0 && offset < block.data_bytes && overlaps_reference(block, offset, 1);
}

void PreciseHeap::check_reference(const Block& block, std::uint32_t offset) {
    if (offset % word_bytes != 0 || !overlaps_reference(block, offset, word_bytes)) {
        throw Failure{Error::BadArgument, "complete managed reference slot expected"};
    }
}

ObjectRef PreciseHeap::read_reference(ObjectRef object, std::uint32_t offset) const {
    const auto& block = require(object);
    check_reference(block, offset);
    return checked_ref(read_address(block.storage.get() + header_bytes + offset));
}

void PreciseHeap::write_reference(ObjectRef object, std::uint32_t offset, ObjectRef value) {
    require_mutable();
    const auto& block = require(object);
    check_reference(block, offset);
    if (value != ObjectRef{}) {
        const auto target = blocks_.find(value.address);
        if (target == blocks_.end() || target->second.generation != value.generation) {
            throw Failure{Error::StaleHandle, "invalid heap reference target"};
        }
        if (target->second.construction) {
            throw Failure{Error::Unsupported, "cannot publish unfinished string"};
        }
        // Includes grey objects. A partially scanned array may be modified
        // behind its cursor. Enqueue or request full tracing before the store.
        // Neither transition allocates or permits a poll in the write section.
        if (active_ && block.marked && enqueue(target->second)) {
            ++cycle_.barrier_marks;
        }
    }
    std::memcpy(block.storage.get() + header_bytes + offset, &value.address, word_bytes);
}

void PreciseHeap::write_bytes(ObjectRef object, std::uint32_t offset, const void* source, std::uint32_t count) {
    require_mutable();
    const auto& block = require(object);
    if (overlaps_reference(block, offset, count)) {
        throw Failure{Error::BadArgument, "byte store overlaps a reference"};
    }
    if (count == 0) {
        return;
    }
    if (block.type->shape == HeapShape::String) {
        throw Failure{Error::Unsupported, "published strings are immutable"};
    }
    if (!source || (block.type->shape == HeapShape::Array && offset < array_prefix(block.type->layout))) {
        throw Failure{Error::BadArgument, "invalid byte store or array length mutation"};
    }
    std::memmove(block.storage.get() + header_bytes + offset, source, count);
}

void PreciseHeap::check_weak_target(ObjectRef target) const {
    if (target != ObjectRef{} && building_string(target)) {
        throw Failure{Error::Unsupported, "cannot expose unfinished string"};
    }
}

WeakHandle PreciseHeap::make_weak(WeakKind kind, ObjectRef primary, ObjectRef secondary) {
    require_mutable();
    if ((kind != WeakKind::Short && kind != WeakKind::TrackResurrection && kind != WeakKind::Dependent) ||
        (secondary != ObjectRef{} && kind != WeakKind::Dependent)) {
        throw Failure{Error::BadArgument, "Invalid weak target shape"};
    }
    check_weak_target(primary);
    check_weak_target(secondary);
    if (primary == ObjectRef{}) {
        secondary = {};
    }
    if (weak_.size() >= object_limit_) {
        throw Failure{Error::LimitExceeded, "Weak handle capacity exceeded"};
    }
    const auto id = next_generation();
    if (!weak_.emplace(id, WeakEntry{kind, {primary, secondary}}).second) {
        throw Failure{Error::InternalError, "duplicate weak identity"};
    }
    if (active_) {
        fallback_ = true;
    }
    return {id};
}

WeakKind PreciseHeap::weak_kind(WeakHandle handle) const {
    require_mutable();
    const auto it = weak_.find(handle.serial);
    if (it == weak_.end()) {
        throw Failure{Error::StaleHandle, "Expired weak handle"};
    }
    return it->second.kind;
}

WeakTargets PreciseHeap::weak_targets(WeakHandle handle) const {
    require_mutable();
    const auto it = weak_.find(handle.serial);
    if (it == weak_.end()) {
        throw Failure{Error::StaleHandle, "Expired weak handle"};
    }
    return it->second.targets;
}

WeakTargets PreciseHeap::weak_targets(WeakHandle handle, WeakKind expected) const {
    require_mutable();
    const auto it = weak_.find(handle.serial);
    if (it == weak_.end() || it->second.kind != expected) {
        throw Failure{Error::StaleHandle, "Mismatched weak handle"};
    }
    return it->second.targets;
}

PreciseHeap::WeakEntry& PreciseHeap::mutable_weak(WeakHandle handle) {
    require_mutable();
    const auto it = weak_.find(handle.serial);
    if (it == weak_.end()) {
        throw Failure{Error::StaleHandle, "Expired weak handle"};
    }
    return it->second;
}

PreciseHeap::WeakEntry& PreciseHeap::mutable_weak(WeakHandle handle, WeakKind expected) {
    auto& entry = mutable_weak(handle);
    if (entry.kind != expected) {
        throw Failure{Error::StaleHandle, "mismatched weak handle"};
    }
    return entry;
}

void PreciseHeap::set_dependent_value(WeakHandle handle, ObjectRef value) {
    auto& pair = mutable_weak(handle, WeakKind::Dependent).targets;
    check_weak_target(value);
    if (pair.primary.address) {
        pair.secondary = value;
    }
}

void PreciseHeap::clear_dependent_target(WeakHandle handle) {
    mutable_weak(handle, WeakKind::Dependent).targets = {};
}

void PreciseHeap::set_weak_target(WeakHandle handle, ObjectRef value) {
    auto& entry = mutable_weak(handle);
    if (entry.kind == WeakKind::Dependent) {
        throw Failure{Error::BadArgument, "dependent primary cannot be replaced"};
    }
    check_weak_target(value);
    entry.targets.primary = value;
}

void PreciseHeap::set_weak_target(WeakHandle handle, WeakKind expected, ObjectRef value) {
    auto& entry = mutable_weak(handle, expected);
    if (expected == WeakKind::Dependent) {
        throw Failure{Error::BadArgument, "dependent primary cannot be replaced"};
    }
    check_weak_target(value);
    entry.targets.primary = value;
}

ObjectRef PreciseHeap::compare_exchange_weak_target(WeakHandle handle, ObjectRef value,
                                                    ObjectRef comparand) {
    auto& entry = mutable_weak(handle);
    if (entry.kind == WeakKind::Dependent) {
        throw Failure{Error::BadArgument, "dependent primary cannot be replaced"};
    }
    check_weak_target(value);
    check_weak_target(comparand);
    const auto previous = entry.targets.primary;
    if (previous == comparand) {
        entry.targets.primary = value;
    }
    return previous;
}

ObjectRef PreciseHeap::compare_exchange_weak_target(WeakHandle handle, WeakKind expected,
                                                    ObjectRef value, ObjectRef comparand) {
    auto& target = mutable_weak(handle, expected).targets.primary;
    if (expected == WeakKind::Dependent) {
        throw Failure{Error::BadArgument, "dependent primary cannot be replaced"};
    }
    check_weak_target(value);
    check_weak_target(comparand);
    const auto previous = target;
    if (previous == comparand) {
        target = value;
    }
    return previous;
}

void PreciseHeap::release_weak(WeakHandle handle, WeakKind expected) {
    require_mutable();
    const auto it = weak_.find(handle.serial);
    if (it == weak_.end() || it->second.kind != expected) {
        throw Failure{Error::StaleHandle, "Mismatched weak handle"};
    }
    weak_.erase(it);
}

void PreciseHeap::release_weak(WeakHandle handle) {
    require_mutable();
    if (!weak_.erase(handle.serial)) {
        throw Failure{Error::StaleHandle, "Expired weak handle"};
    }
}

PreciseHeap::Finalizer* PreciseHeap::finalizer_target(ObjectRef object) {
    require_mutable();
    const bool eligible = has_finalizer(object);
    if (finalizers_closed_) {
        throw Failure{Error::WrongState, "finalization service closed"};
    }
    if (!eligible) {
        return nullptr;
    }
    const auto it = finalizers_.find(object.address);
    if (it == finalizers_.end() || it->second.object != object) {
        throw Failure{Error::InternalError, "inconsistent finalization registration"};
    }
    return &it->second;
}

void PreciseHeap::dequeue_registration() noexcept {
    auto& entry = *ready_;
    --registrations_;
    --ready_count_;
    if (--entry.queued == 0) {
        ready_ = entry.next;
        entry.next = nullptr;
        if (!ready_) {
            tail_ = nullptr;
        }
    }
}

void PreciseHeap::suppress_finalize(ObjectRef object) {
    if (auto* entry = finalizer_target(object)) {
        entry->suppressed = true;
    }
}

void PreciseHeap::reregister_finalize(ObjectRef object) {
    auto* entry = finalizer_target(object);
    if (!entry) {
        return;
    }
    // Suppression is one bit, not one bit per outstanding registration.
    // Clearing it does not add a duplicate. Otherwise register independently.
    if (entry->suppressed) {
        entry->suppressed = false;
        return;
    }
    if (registrations_ == object_limit_) {
        throw Failure{Error::LimitExceeded, "finalizer registration limit"};
    }
    ++entry->registered;
    ++registrations_;
}

void PreciseHeap::close_finalizers() {
    require_mutable();
    if (!finalizers_closed_) {
        canceled_finalizers_ = {ready_count_, registrations_ - ready_count_};
    }
    finalizers_closed_ = true;
    // Stop admitting work and release every unclaimed item. A claimed
    // receiver remains a root until the owner acknowledges completion.
    for (auto& item : finalizers_) {
        auto& entry = item.second;
        entry.registered = 0;
        entry.queued = 0;
        entry.suppressed = false;
        entry.next = nullptr;
    }
    ready_ = nullptr;
    tail_ = nullptr;
    ready_count_ = 0;
    registrations_ = 0;
}

bool PreciseHeap::take_finalizer(FinalizerWork& out) {
    require_mutable();
    if (finalizers_closed_ || running_) {
        throw Failure{Error::WrongState, "finalization closed or already executing"};
    }
    while (ready_ && ready_->suppressed) {
        ready_->suppressed = false;
        dequeue_registration();
    }
    if (!ready_) {
        out = {};
        finalizer_drain_epoch_ = collection_epoch_;
        return false;
    }
    // A re-registered object keeps its generation. Give each handoff a
    // separate receipt, acquired before detaching the selected work.
    const auto ticket = next_generation();
    running_ = ready_;
    dequeue_registration();
    running_ticket_ = ticket;
    out = {running_->object, running_->method, ticket};
    return true;
}

bool PreciseHeap::owns_finalizer(FinalizerWork work) const noexcept {
    return running_ && running_ticket_ == work.ticket && running_->object == work.object &&
           running_->method == work.method;
}

void PreciseHeap::complete_finalizer(FinalizerWork work, bool succeeded) {
    require_mutable();
    if (!owns_finalizer(work)) {
        throw Failure{Error::StaleHandle, "mismatched finalizer receipt"};
    }
    if (!succeeded) {
        close_finalizers();
    }
    // This receipt retires exactly one invocation. A separate registration
    // requested during its execution remains eligible at a later sweep.
    running_ = nullptr;
    running_ticket_ = 0;
}

void PreciseHeap::prepare_incremental(std::size_t queue_bytes) {
    require_mutable();
    if (active_) {
        throw Failure{Error::WrongState, "cannot resize a live mark queue"};
    }
    const auto limit = (std::min)(static_cast<std::size_t>(object_limit_), queue_bytes / sizeof(Work));
    queue_.reset();
    capacity_ = 0;
    if (limit && limit <= PTRDIFF_MAX / sizeof(Work)) {
        queue_.reset(new (std::nothrow) Work[limit]);
        if (queue_) {
            capacity_ = limit;
        }
    }
}

bool PreciseHeap::enqueue(Block& block) noexcept {
    if (block.marked || fallback_) {
        return false;
    }
    if (pending_ == capacity_) {
        // Cannot sweep this partial closure. Keep every object available to
        // the mutator until a new full trace at the final synchronized stop.
        fallback_ = true;
        return false;
    }
    // References to unordered_map entries survive insertion and rehash.
    // The collector is the only eraser and only sweeps with an empty queue.
    queue_[pending_++] = {&block, 0, 0};
    block.marked = true;
    ++cycle_.objects_marked;
    return true;
}

void PreciseHeap::mark_roots(const void* source, RootSource enumerate) {
    cycle_.roots = 0;
    enumerate(source, this, [](void* context, ObjectRef root) {
        if (root == ObjectRef{}) {
            return;
        }
        auto& heap = *static_cast<PreciseHeap*>(context);
        const auto it = heap.blocks_.find(root.address);
        if (it == heap.blocks_.end() || it->second.generation != root.generation) {
            throw Failure{Error::InternalError, "invalid incremental root"};
        }
        ++heap.cycle_.roots;
        heap.enqueue(it->second);
    });
}

void PreciseHeap::drain(std::uint64_t budget) {
    while (pending_ && budget && !fallback_) {
        --budget;
        auto& work = queue_[pending_ - 1];
        const auto& block = *work.block;
        const auto& layout = block.type->layout;
        const auto& refs = layout.reference_offsets();
        const bool array = block.type->shape == HeapShape::Array;
        const auto count = array ? block.length : 1u;
        if (refs.empty() || !count) {
            --pending_;
            continue;
        }
        const auto start = header_bytes + (array ? array_prefix(layout) : 0) + work.element * layout.size_bytes();
        const auto address = read_address(block.storage.get() + start + refs[work.field]);
        ++cycle_.references_scanned;
        // Retire the task before discovering the child. A single-slot queue
        // can follow a simple chain, but a branching graph may need fallback.
        if (++work.field == refs.size()) {
            work.field = 0;
            if (++work.element == count) {
                --pending_;
            }
        }
        if (address) {
            const auto it = blocks_.find(address);
            if (it == blocks_.end()) {
                throw Failure{Error::InternalError, "invalid incremental heap edge"};
            }
            enqueue(it->second);
        }
    }
}

void PreciseHeap::reset_marks() noexcept {
    for (auto& entry : blocks_) {
        entry.second.marked = false;
        entry.second.next = nullptr;
        entry.second.dependents = nullptr;
    }
    for (auto& entry : finalizers_) {
        entry.second.stage = false;
    }
    for (auto& entry : weak_) {
        entry.second.next = nullptr;
        entry.second.clear = false;
    }
    pending_ = 0;
    active_ = false;
    fallback_ = false;
    cycle_ = {};
}

bool PreciseHeap::mark_slice(std::uint32_t budget) {
    require_mutable();
    if (!active_) {
        throw Failure{Error::WrongState, "incremental mark has not started"};
    }
    if (!budget) {
        throw Failure{Error::BadArgument, "zero mark budget"};
    }
    ++cycle_.slices;
    try {
        drain(budget);
    } catch (...) {
        reset_marks();
        throw;
    }
    return !pending_ || fallback_;
}

CollectionStats PreciseHeap::snapshot(const ObjectRef* roots, std::size_t count, CollectionPhase phase) {
    if (count != 0 && !roots) {
        throw Failure{Error::BadArgument, "missing heap root snapshot"};
    }
    return collect_from([&](auto visit) {
        for (std::size_t i = 0; i < count; ++i) {
            visit(roots[i]);
        }
    }, phase);
}

CollectionStats PreciseHeap::collect(const ObjectRef* roots, std::size_t count) {
    return snapshot(roots, count, CollectionPhase::Full);
}

void PreciseHeap::begin_incremental(const ObjectRef* roots, std::size_t count) {
    snapshot(roots, count, CollectionPhase::Begin);
}

CollectionStats PreciseHeap::finish_incremental(const ObjectRef* roots, std::size_t count) {
    return snapshot(roots, count, CollectionPhase::Finish);
}

CollectionStats PreciseHeap::trace(const void* source, RootSource enumerate, CollectionPhase phase) {
    require_mutable();
    if ((phase == CollectionPhase::Begin && active_) || (phase == CollectionPhase::Finish && !active_)) {
        throw Failure{Error::WrongState, "invalid incremental collection transition"};
    }
    if (phase != CollectionPhase::Full && phase != CollectionPhase::Begin && phase != CollectionPhase::Finish) {
        throw Failure{Error::BadArgument, "unknown collection phase"};
    }
    if (phase != CollectionPhase::Begin && collection_epoch_ == UINT64_MAX) {
        throw Failure{Error::LimitExceeded, "collection epoch exhausted"};
    }
    tracing_ = true;
    try {
        if (phase == CollectionPhase::Begin) {
            active_ = true;
            // An incremental mark may retain floating garbage. Resolve
            // weak and finalizable reachability from a fresh exact closure.
            fallback_ = !capacity_ || !finalizers_.empty() || !weak_.empty();
            mark_roots(source, enumerate);
            tracing_ = false;
            return cycle_;
        }
        if (phase == CollectionPhase::Finish && !fallback_) {
            // New frame, static, temporary, and pool references are all
            // covered here. Newly allocated blocks start white and survive
            // only through these roots, normal tracing, or a store barrier.
            mark_roots(source, enumerate);
            drain(UINT64_MAX);
        }
        CollectionStats result = cycle_;
        if (phase == CollectionPhase::Full || fallback_) {
            const bool interrupted = active_;
            if (interrupted) {
                reset_marks();
            }
            const auto full = full_mark(source, enumerate);
            result.roots = full.roots;
            result.objects_marked = full.objects_marked;
            result.references_scanned += full.references_scanned;
            result.fell_back = interrupted;
        }
        sweep(result);
        active_ = false;
        cycle_ = {};
        tracing_ = false;
        return result;
    } catch (...) {
        reset_marks();
        tracing_ = false;
        throw;
    }
}

CollectionStats PreciseHeap::full_mark(const void* source, RootSource enumerate) {
    CollectionStats stats;
    // The work list uses side records, avoiding recursion and allocations at
    // a stop. No sweep is allowed on an incomplete trace.
    Block* pending = nullptr;
    auto mark = [&](std::uintptr_t address, std::uint64_t generation, bool is_root) {
        if (address == 0 && generation == 0) {
            return;
        }
        const auto it = blocks_.find(address);
        if (it == blocks_.end() || (is_root && generation != it->second.generation)) {
            throw Failure{Error::InternalError, "invalid root or managed heap edge"};
        }
        auto& block = it->second;
        if (!block.marked) {
            block.marked = true;
            block.next = pending;
            pending = &block;
            ++stats.objects_marked;
        }
    };
    auto add_root = [&](ObjectRef root) {
        mark(root.address, root.generation, true);
        if (root.address) {
            ++stats.roots;
        }
    };
    enumerate(source, &add_root, [](void* state, ObjectRef root) {
        (*static_cast<decltype(add_root)*>(state))(root);
    });
    for (auto& pair : weak_) {
        auto& item = pair.second;
        item.clear = false;
        item.next = nullptr;
        const auto primary = item.targets.primary;
        if (primary == ObjectRef{}) {
            continue;
        }
        require(primary);
        if (item.kind == WeakKind::Dependent) {
            auto& block = blocks_.find(primary.address)->second;
            item.next = block.dependents;
            block.dependents = &item;
        }
    }
    // Queued objects and the outstanding receiver retain their complete graph.
    for (auto* item = ready_; item; item = item->next) {
        add_root(item->object);
    }
    if (running_) {
        add_root(running_->object);
    }
    const auto close_graph = [&] {
        while (pending) {
            auto& block = *pending;
            pending = block.next;
            block.next = nullptr;
            // Following the auxiliary edges at mark time computes their
            // transitive closure, even through cycles and arbitrary chains.
            for (auto* edge = block.dependents; edge; edge = edge->next) {
                const auto target = edge->targets.secondary;
                mark(target.address, target.generation, true);
            }
            const auto& layout = block.type->layout;
            const auto& refs = layout.reference_offsets();
            if (refs.empty()) {
                continue;
            }
            const bool array = block.type->shape == HeapShape::Array;
            const auto repeats = array ? block.length : 1u;
            auto* element = block.storage.get() + header_bytes + (array ? array_prefix(layout) : 0);
            for (std::uint32_t i = 0; i < repeats; ++i) {
                for (const auto offset : refs) {
                    mark(read_address(element + offset), 0, false);
                    ++stats.references_scanned;
                }
                element += layout.size_bytes();
            }
        }
    };
    close_graph();
    if (finalizers_.empty() && weak_.empty()) {
        return stats;
    }
    // Decide short weak visibility before promotion but defer mutation.
    for (auto& pair : weak_) {
        auto& item = pair.second;
        if (item.kind == WeakKind::Short && item.targets.primary.address) {
            item.clear = !require(item.targets.primary).marked;
        }
    }
    // Identify every candidate before tracing any outgoing edge. Otherwise
    // an adjacent finalizable object could be skipped based on hash order.
    for (auto& pair : finalizers_) {
        auto& entry = pair.second;
        if (entry.registered && !require(entry.object).marked) {
            entry.stage = true;
            if (!entry.suppressed || entry.registered > 1) {
                mark(entry.object.address, entry.object.generation, true);
            }
        }
    }
    close_graph();
    for (auto& pair : weak_) {
        auto& item = pair.second;
        if (item.kind != WeakKind::Short && item.targets.primary.address) {
            item.clear = !require(item.targets.primary).marked;
        }
    }

    // Commit only after both traversals succeeded. All links are embedded:
    // no callback, poll, lookup or allocation is needed during commit.
    for (auto& pair : weak_) {
        auto& item = pair.second;
        item.next = nullptr;
        if (item.clear) {
            item.targets = {};
        }
    }
    for (auto& pair : finalizers_) {
        auto& entry = pair.second;
        if (entry.stage) {
            entry.stage = false;
            if (entry.suppressed) {
                --registrations_;
                --entry.registered;
                entry.suppressed = false;
            }
            if (!entry.registered) {
                continue;
            }
            entry.queued = entry.registered;
            entry.registered = 0;
            if (tail_) {
                tail_->next = &entry;
            } else {
                ready_ = &entry;
            }
            tail_ = &entry;
            ready_count_ += entry.queued;
        }
    }
    return stats;
}

void PreciseHeap::sweep(CollectionStats& stats) {
    for (auto it = blocks_.begin(); it != blocks_.end();) {
        auto& block = it->second;
        if (block.marked) {
            block.marked = false;
            block.dependents = nullptr;
            ++it;
        } else {
            ++stats.objects_freed;
            stats.bytes_freed += block.block_bytes;
            if (block.type->requires_finalization) {
                finalizers_.erase(it->first);
            }
            it = blocks_.erase(it);
        }
    }
    live_bytes_ -= stats.bytes_freed;
    survivor_bytes_ = live_bytes_;
    survivor_count_ = live_objects();
    ++collection_epoch_;
    if (!finalizers_closed_ && !ready_ && !running_) {
        finalizer_drain_epoch_ = collection_epoch_;
    }
}

}  // namespace novaclr::gc
