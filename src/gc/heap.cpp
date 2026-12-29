#include "gc/heap.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>

namespace novaclr::gc {
namespace {

constexpr std::size_t max_payload_bytes = 64 * 1024 * 1024;

// Share one native-width sequence across object and handle kinds and heaps.
detail::IdSequence ids;

Ref load_ref(const std::uint8_t* bytes) {
    RefSlot value;
    std::memcpy(&value, bytes, sizeof(value));
    return value;
}

bool weak(RootKind kind) {
    return kind == RootKind::Weak || kind == RootKind::WeakTrackResurrection;
}

bool managed_handle(RootKind kind) {
    return kind == RootKind::Strong || kind == RootKind::Pinned || weak(kind);
}

std::size_t element_width(PrimitiveElement element) {
    switch (element) {
        case PrimitiveElement::Boolean:
        case PrimitiveElement::Byte:
        case PrimitiveElement::SByte: return 1;
        case PrimitiveElement::Char:
        case PrimitiveElement::Int16:
        case PrimitiveElement::UInt16: return 2;
        case PrimitiveElement::Int32:
        case PrimitiveElement::UInt32:
        case PrimitiveElement::Single: return 4;
        case PrimitiveElement::Int64:
        case PrimitiveElement::UInt64:
        case PrimitiveElement::Double: return 8;
        case PrimitiveElement::IntPtr:
        case PrimitiveElement::UIntPtr: return sizeof(RefSlot);
        default: return 0;
    }
}

}  // namespace

Ref detail::IdSequence::issue() {
    // Unsigned wrap publishes zero after the last encodable ID. Leave it
    // there permanently to prevent reusing stale references or handles.
    auto id = next_.load(std::memory_order_relaxed);
    while (id != 0 && !next_.compare_exchange_weak(id, id + 1, std::memory_order_relaxed)) {
    }
    return id;
}

bool Heap::Object::accepts(std::size_t offset, bool reference) const {
    if (kind == Kind::String || (kind == Kind::PrimitiveArray && element != PrimitiveElement::Int32)) {
        return false;
    }
    const std::size_t width = reference ? sizeof(RefSlot) : sizeof(std::int32_t);
    if (offset % width != 0 || offset > bytes.size() || width > bytes.size() - offset) {
        return false;
    }
    // A scalar must not alias either half of a managed reference.
    const auto base = static_cast<std::uint32_t>(offset - offset % sizeof(RefSlot));
    const bool slot = kind == Kind::RefArray ||
                      std::binary_search(offsets.begin(), offsets.end(), base);
    return reference == slot;
}

Ref Heap::allocate(std::size_t size_bytes, std::vector<std::uint32_t> offsets,
                   std::uint32_t pointer_bits) {
    if (pointer_bits != sizeof(RefSlot) * 8) {
        return 0;
    }
    std::sort(offsets.begin(), offsets.end());
    if (size_bytes > max_payload_bytes ||
        std::adjacent_find(offsets.begin(), offsets.end()) != offsets.end()) {
        return 0;
    }
    for (const auto offset : offsets) {
        if (offset % sizeof(RefSlot) || offset > size_bytes || sizeof(RefSlot) > size_bytes - offset) {
            return 0;
        }
    }
    return create(Kind::Object, size_bytes, std::move(offsets));
}

Ref Heap::allocate_i32_array(std::size_t count) {
    return allocate_primitive_array(PrimitiveElement::Int32, count);
}

Ref Heap::allocate_string(std::u16string_view units) {
    static_assert(sizeof(char16_t) == 2);
    if (units.empty() && empty_string_) {
        return empty_string_;
    }
    // The zero-initialized final unit is readable by a pin, but never
    // participates in the string's logical length or indexed operations.
    if (units.size() >= max_payload_bytes / sizeof(char16_t)) {
        return 0;
    }
    const auto id = create(Kind::String, (units.size() + 1) * sizeof(char16_t), {});
    if (!id) {
        return 0;
    }
    auto& object = objects_.at(id);
    if (units.empty()) {
        empty_string_ = id;
        object.generation = max_generation;
        replace(0, id);
    } else {
        std::memcpy(object.bytes.data(), units.data(), units.size() * sizeof(char16_t));
    }
    return id;
}

bool Heap::string_length(Ref owner, std::uint32_t& out) const {
    const auto it = objects_.find(owner);
    if (it == objects_.end() || it->second.kind != Kind::String) {
        return false;
    }
    out = static_cast<std::uint32_t>(it->second.bytes.size() / sizeof(char16_t) - 1);
    return true;
}

bool Heap::read_string_unit(Ref owner, std::size_t index, char16_t& out) const {
    const auto it = objects_.find(owner);
    if (it == objects_.end() || it->second.kind != Kind::String ||
        index >= it->second.bytes.size() / sizeof(char16_t) - 1) {
        return false;
    }
    std::memcpy(&out, it->second.bytes.data() + index * sizeof(char16_t), sizeof(char16_t));
    return true;
}

Ref Heap::allocate_primitive_array(PrimitiveElement element, std::size_t count) {
    const auto width = element_width(element);
    if (!width || count > max_payload_bytes / width) {
        return 0;
    }
    return create(Kind::PrimitiveArray, count * width, {}, element);
}

Ref Heap::allocate_ref_array(std::size_t count) {
    if (count > max_payload_bytes / sizeof(RefSlot)) {
        return 0;
    }
    return create(Kind::RefArray, count * sizeof(RefSlot), {});
}

Ref Heap::create(Kind kind, std::size_t size_bytes, std::vector<std::uint32_t> offsets,
                 PrimitiveElement element) {
    const Ref id = ids.issue();
    if (id == 0) {
        return 0;
    }
    if (stress_ && !collect()) {
        return 0;
    }
    if (!objects_.emplace(id, Object{kind, element, std::vector<std::uint8_t>(size_bytes),
                                    std::move(offsets)}).second) return 0;
    stats_.allocated_bytes += size_bytes;
    return id;
}

bool Heap::i32_array_length(Ref owner, std::uint32_t& out) const {
    return primitive_array_length(owner, PrimitiveElement::Int32, out);
}

bool Heap::primitive_array_length(Ref owner, PrimitiveElement element, std::uint32_t& out) const {
    const auto it = objects_.find(owner);
    if (it == objects_.end() || it->second.kind != Kind::PrimitiveArray || it->second.element != element) {
        return false;
    }
    out = static_cast<std::uint32_t>(it->second.bytes.size() / element_width(element));
    return true;
}

bool Heap::read_primitive_bits(Ref owner, PrimitiveElement element, std::size_t index,
                               std::uint64_t& out) const {
    const auto it = objects_.find(owner);
    const auto width = element_width(element);
    if (it == objects_.end() || !width || it->second.element != element ||
        index >= it->second.bytes.size() / width) {
        return false;
    }
    const auto* data = it->second.bytes.data() + index * width;
    std::uint64_t bits = 0;
    for (std::size_t i = 0; i < width; ++i) {
        bits |= std::uint64_t{data[i]} << (i * 8);
    }
    out = bits;
    return true;
}

bool Heap::write_primitive_bits(Ref owner, PrimitiveElement element, std::size_t index,
                                std::uint64_t bits) {
    const auto it = objects_.find(owner);
    const auto width = element_width(element);
    if (it == objects_.end() || !width || it->second.element != element ||
        index >= it->second.bytes.size() / width || (width < 8 && (bits >> (width * 8))) ||
        (element == PrimitiveElement::Boolean && bits > 1)) {
        return false;
    }
    // The supported x64 and wasm32 payload layouts are little-endian.
    auto* data = it->second.bytes.data() + index * width;
    for (std::size_t i = 0; i < width; ++i) {
        data[i] = static_cast<std::uint8_t>(bits >> (i * 8));
    }
    return true;
}

bool Heap::write_i32(Ref owner, std::size_t offset, std::int32_t value) {
    const auto it = objects_.find(owner);
    if (it == objects_.end() || !it->second.accepts(offset, false)) {
        return false;
    }
    std::memcpy(it->second.bytes.data() + offset, &value, sizeof(value));
    return true;
}

bool Heap::read_i32(Ref owner, std::size_t offset, std::int32_t& out) const {
    const auto it = objects_.find(owner);
    if (it == objects_.end() || !it->second.accepts(offset, false)) {
        return false;
    }
    std::memcpy(&out, it->second.bytes.data() + offset, sizeof(out));
    return true;
}

bool Heap::write_ref(Ref owner, std::size_t offset, Ref value) {
    const auto it = objects_.find(owner);
    if (it == objects_.end() || !it->second.accepts(offset, true) || (value && !alive(value))) {
        return false;
    }
    auto* field = it->second.bytes.data() + offset;
    before_ref_write(it->second, field, value);
    const auto slot = static_cast<RefSlot>(value);  // Checked live ID, or null.
    std::memcpy(field, &slot, sizeof(slot));
    return true;
}

void Heap::before_ref_write(Object& owner, const std::uint8_t* field, Ref value) {
    if (owner.marked) {
        replace(load_ref(field), value);
    }
    remember_write(owner, value);
    ++stats_.barriers;
}

bool Heap::copy_fields(ByRef dst, ByRef src, std::size_t size_bytes) {
    using Iterator = std::vector<std::uint32_t>::const_iterator;
    struct Range {
        Object* owner;
        Iterator first;
        Iterator last;
    };
    const auto locate = [&](ByRef location, Range& out) {
        const auto it = objects_.find(location.owner);
        if (it == objects_.end() || it->second.kind != Kind::Object) {
            return false;
        }
        auto& owner = it->second;
        const auto offset = location.offset;
        if (offset > owner.bytes.size() || size_bytes > owner.bytes.size() - offset) {
            return false;
        }
        const auto& slots = owner.offsets;
        const auto first = std::lower_bound(slots.begin(), slots.end(), offset);
        const auto last = std::lower_bound(first, slots.end(), offset + size_bytes);
        if (size_bytes && ((first != slots.begin() && offset - first[-1] < sizeof(RefSlot)) ||
                           (first != last && offset + size_bytes - last[-1] < sizeof(RefSlot)))) {
            return false;
        }
        out = {&owner, first, last};
        return true;
    };
    Range from{}, to{};
    if (!locate(src, from) || !locate(dst, to) ||
        !std::equal(from.first, from.last, to.first, to.last,
                    [&](std::uint32_t a, std::uint32_t b) {
                        return a - src.offset == b - dst.offset;
                    })) {
        return false;
    }
    if (!size_bytes || (src.owner == dst.owner && src.offset == dst.offset)) {
        return true;
    }
    // Process every edge before mutation, while both original views are
    // intact. No allocation or safepoint separates the barriers and move.
    const auto* source = from.owner->bytes.data() + src.offset;
    auto* target = to.owner->bytes.data() + dst.offset;
    for (auto it = from.first; it != from.last; ++it) {
        const auto delta = *it - src.offset;
        before_ref_write(*to.owner, target + delta, load_ref(source + delta));
    }
    std::memmove(target, source, size_bytes);
    return true;
}

bool Heap::read_ref(Ref owner, std::size_t offset, Ref& out) const {
    const auto it = objects_.find(owner);
    if (it == objects_.end() || !it->second.accepts(offset, true)) {
        return false;
    }
    out = load_ref(it->second.bytes.data() + offset);
    return true;
}

bool Heap::copy_refs(Ref dst, std::size_t dst_index, Ref src, std::size_t src_index,
                     std::size_t count) {
    const auto fits = [&](Ref id, std::size_t index) {
        const auto it = objects_.find(id);
        if (it == objects_.end() || it->second.kind != Kind::RefArray) {
            return false;
        }
        const auto length = it->second.bytes.size() / sizeof(RefSlot);
        return index <= length && count <= length - index;
    };
    if (!fits(dst, dst_index) || !fits(src, src_index)) {
        return false;
    }
    const auto* bytes = objects_.at(src).bytes.data();
    for (std::size_t i = 0; i < count; ++i) {
        const auto j = src == dst && dst_index > src_index ? count - i - 1 : i;
        write_ref(dst, (dst_index + j) * sizeof(RefSlot),
                  load_ref(bytes + (src_index + j) * sizeof(RefSlot)));
    }
    return true;
}

Handle Heap::retain(Ref object, RootKind kind) {
    return object ? create_handle(object, kind) : Handle{};
}

Handle Heap::allocate_handle(Ref target, RootKind kind) {
    return managed_handle(kind) ? create_handle(target, kind) : Handle{};
}

bool Heap::accepts_target(Ref target, RootKind kind) const {
    if (!target) {
        return true;
    }
    const auto it = objects_.find(target);
    return it != objects_.end() && (kind != RootKind::Pinned ||
           it->second.kind == Kind::PrimitiveArray || it->second.kind == Kind::String);
}

Handle Heap::create_handle(Ref object, RootKind kind) {
    if (kind < RootKind::Static || kind > RootKind::Pinned || !accepts_target(object, kind)) {
        return {};
    }
    const Handle handle{ids.issue()};
    if (handle.id != 0) {
        handles_.emplace(handle.id, Root{object, kind});
        if (!weak(kind)) {
            replace(0, object);
        }
    }
    return handle;
}

bool Heap::set_handle_target(Handle handle, Ref target) {
    const auto it = handles_.find(handle.id);
    if (it == handles_.end() || !managed_handle(it->second.kind) ||
        !accepts_target(target, it->second.kind)) {
        return false;
    }
    auto& root = it->second;
    if (!weak(root.kind)) {
        replace(root.object, target);
    }
    root.object = target;
    return true;
}

bool Heap::resolve(Handle handle, Ref& out) const {
    const auto it = handles_.find(handle.id);
    if (it == handles_.end()) {
        return false;
    }
    out = it->second.object;
    return true;
}

bool Heap::release(Handle handle) {
    const auto it = handles_.find(handle.id);
    if (it == handles_.end()) {
        return false;
    }
    if (!weak(it->second.kind)) {
        replace(it->second.object, 0);
    }
    handles_.erase(it);
    return true;
}

bool Heap::set_weak_target(Handle handle, Ref target) {
    const auto it = handles_.find(handle.id);
    if (it == handles_.end() || !weak(it->second.kind) || (target && !alive(target))) {
        return false;
    }
    it->second.object = target;
    return true;
}

bool Heap::pinned_bytes(Handle handle, const std::uint8_t*& data, std::size_t& size_bytes) const {
    const auto it = handles_.find(handle.id);
    if (it == handles_.end() || it->second.kind != RootKind::Pinned) {
        return false;
    }
    if (!it->second.object) {
        data = nullptr;
        size_bytes = 0;
        return true;
    }
    const auto& object = objects_.at(it->second.object);
    data = object.bytes.empty() ? &object.empty_pin : object.bytes.data();
    size_bytes = object.bytes.size();
    return true;
}

DependentHandle Heap::retain_dependent(Ref primary, Ref secondary) {
    return primary ? allocate_dependent_handle(primary, secondary) : DependentHandle{};
}

DependentHandle Heap::allocate_dependent_handle(Ref primary, Ref secondary) {
    auto owner = objects_.find(primary);
    if ((primary && owner == objects_.end()) || (secondary && !alive(secondary))) {
        return {};
    }
    const DependentHandle result{ids.issue()};
    if (result.id && !primary) {
        dependencies_.emplace(result.id, Dependency{});
    } else if (result.id) {
        auto& target = owner->second;
        dependencies_.emplace(result.id, Dependency{primary, secondary, target.dependents});
        target.dependents = result.id;
        remember_write(target, secondary);
        if (target.marked) {
            replace(0, secondary);
        }
    }
    return result;
}

bool Heap::set_dependent_target(DependentHandle handle, Ref primary) {
    const auto it = dependencies_.find(handle.id);
    if (it == dependencies_.end() || primary) {
        return false;
    }
    detach_dependency(handle, it->second);
    return true;
}

bool Heap::set_dependent_value(DependentHandle handle, Ref secondary) {
    const auto it = dependencies_.find(handle.id);
    if (it == dependencies_.end() || (secondary && !alive(secondary))) {
        return false;
    }
    auto& edge = it->second;
    if (edge.primary) {
        auto& owner = objects_.at(edge.primary);
        if (owner.marked) {
            replace(edge.secondary, secondary);
        }
        remember_write(owner, secondary);
        edge.secondary = secondary;
    }
    return true;
}

bool Heap::resolve_dependent(DependentHandle handle, Ref& primary, Ref& secondary) const {
    const auto it = dependencies_.find(handle.id);
    if (it == dependencies_.end()) {
        return false;
    }
    primary = it->second.primary;
    secondary = it->second.secondary;
    return true;
}

bool Heap::release_dependent(DependentHandle handle) {
    const auto it = dependencies_.find(handle.id);
    if (it == dependencies_.end()) {
        return false;
    }
    detach_dependency(handle, it->second);
    dependencies_.erase(it);
    return true;
}

void Heap::detach_dependency(DependentHandle handle, Dependency& edge) {
    if (edge.primary) {
        auto& owner = objects_.at(edge.primary);
        auto* link = &owner.dependents;
        while (*link != handle.id) {
            link = &dependencies_.at(*link).next;
        }
        *link = edge.next;
        if (owner.marked) {
            replace(edge.secondary, 0);
        }
        edge = {};
    }
}

bool Heap::register_finalizer(Ref object, std::uint32_t method) {
    const auto it = objects_.find(object);
    if (!method || it == objects_.end() || it->second.kind != Kind::Object ||
        outstanding_ == (std::numeric_limits<std::size_t>::max)() ||
        !finalizers_.emplace(object, Finalizer{method}).second) {
        return false;
    }
    ++outstanding_;
    return true;
}

bool Heap::suppress_finalize(Ref object) {
    const auto it = finalizers_.find(object);
    if (it == finalizers_.end()) {
        return alive(object);  // Suppression on an ordinary live instance is a no-op.
    }
    auto& job = it->second;
    if (job.suppressed != Suppressed::None) {
        return true;
    }
    if (job.queued) {
        job.suppressed = Suppressed::Queued;
        --outstanding_;
        --queued_;
        if (--job.queued) {
            return true;
        }
        Ref* link = &queue_head_;
        while (*link != object) {
            link = &finalizers_.at(*link).next;
        }
        *link = job.next;
        job.next = 0;
        replace(object, 0);
    } else if (job.registered) {
        job.suppressed = Suppressed::Registered;
        --job.registered;
        --outstanding_;
    } else {
        // The object may be in its last callback or already resurrected.
        // There is no registration to subtract, but suppression still sticks.
        job.suppressed = Suppressed::Unregistered;
    }
    return true;
}

bool Heap::reregister_finalize(Ref object) {
    const auto it = finalizers_.find(object);
    if (it == finalizers_.end()) {
        return alive(object);
    }
    auto& job = it->second;
    if (job.suppressed == Suppressed::Unregistered) {
        // Clearing suppression cannot restore a registration that did not
        // exist. A subsequent ReRegisterForFinalize adds the next callback.
        job.suppressed = Suppressed::None;
        return true;
    }
    if (outstanding_ == (std::numeric_limits<std::size_t>::max)()) {
        return false;
    }
    // Undo a cancellation in the current batch before adding future calls.
    if (job.suppressed == Suppressed::Queued && (job.queued || running_ == object)) {
        if (!job.queued) {
            job.next = queue_head_;
            queue_head_ = object;
            replace(0, object);
        }
        ++job.queued;
        ++queued_;
    } else {
        ++job.registered;
    }
    job.suppressed = Suppressed::None;
    ++outstanding_;
    return true;
}

FinalizerScope::FinalizerScope(Heap& heap) : heap_(heap) {
    if (heap.marking_ || heap.running_ || !heap.queue_head_) {
        return;
    }
    object_ = heap.queue_head_;
    auto& job = heap.finalizers_.at(object_);
    method_ = job.method;
    if (!--job.queued) {
        heap.queue_head_ = job.next;
        job.next = 0;
    }
    job.suppressed = Heap::Suppressed::None;
    --heap.queued_;
    --heap.outstanding_;
    heap.running_ = object_;
}

FinalizerScope::~FinalizerScope() {
    if (object_) {
        // A suppression consumed by the last queued callback in this batch
        // cannot cancel a future operation on the resurrected object.
        auto& job = heap_.finalizers_.at(object_);
        if (!job.queued && job.suppressed == Heap::Suppressed::Queued)
            job.suppressed = Heap::Suppressed::None;
        heap_.replace(object_, 0);
        heap_.running_ = 0;
        ++heap_.stats_.finalizers_completed;
    }
}

void Heap::replace(Ref old_value, Ref new_value) {
    if (!marking_ || old_value == new_value) {
        return;
    }
    if (old_value && objects_.at(old_value).marked) {
        dirty_ = true;
    }
    mark(new_value);
}

void Heap::remember_write(Object& owner, Ref target) {
    if (target && owner.generation && !owner.remembered &&
        owner.generation > objects_.at(target).generation) {
        owner.remembered = true;
    }
}

void Heap::mark(Ref object, Object* owner) {
    if (!object) {
        return;
    }
    Object& target = objects_.at(object);
    if (owner && owner->generation > target.generation) {
        owner->remembered = true;
    }
    if (!target.marked) {
        target.marked = true;
        // Rehashing a node-based unordered_map preserves object addresses.
        target.next = gray_;
        gray_ = &target;
        ++pending_;
        peak_ = std::max(peak_, pending_);
        stats_.peak_frontier = std::max(stats_.peak_frontier, pending_);
    }
}

void Heap::begin(std::int32_t through) {
    if (marking_) {
        for (auto& entry : objects_) {
            entry.second.marked = false;
            entry.second.external = false;
            entry.second.next = nullptr;
        }
    }
    external_count_ = 0;
    gray_ = nullptr;
    peak_ = pending_ = 0;
    dirty_ = false;
    marking_ = true;
    // Older generations survive unconditionally. Only remembered owners
    // have to trace their outgoing edges. The metadata walk is still linear.
    if (through < max_generation) {
        for (auto& entry : objects_) {
            Object& owner = entry.second;
            if (owner.generation > through) {
                if (owner.remembered) {
                    ++stats_.remembered_scans;
                    mark(entry.first);
                } else {
                    owner.marked = true;
                }
            }
        }
    }
    mark(empty_string_);
    mark(running_);
    for (Ref current = queue_head_; current; current = finalizers_.at(current).next) {
        mark(current);
    }
    for (const Frame* frame = top_; frame; frame = frame->previous_) {
        for (Ref root : frame->slots_) {
            mark(root);
        }
    }
    for (const auto& entry : handles_) {
        if (!weak(entry.second.kind)) {
            mark(entry.second.object);
        }
    }
}

void Heap::scan() {
    Object& object = *gray_;
    gray_ = object.next;
    --pending_;
    object.next = nullptr;
    // Rebuild from the current outgoing edges. Promotion never inverts the
    // relative ages, so pre-promotion comparisons can only overretain a bit.
    object.remembered = false;
    // Conditional edges run only after their primary was marked. A cycle
    // through a secondary cannot by itself retain an unrooted primary.
    for (auto id = object.dependents; id; ) {
        const auto& edge = dependencies_.at(id);
        mark(edge.secondary, &object);
        id = edge.next;
    }
    if (object.kind == Kind::RefArray) {
        for (std::size_t i = 0; i < object.bytes.size(); i += sizeof(RefSlot)) {
            mark(load_ref(object.bytes.data() + i), &object);
        }
    } else {
        for (const auto offset : object.offsets) {
            mark(load_ref(object.bytes.data() + offset), &object);
        }
    }
}

void Heap::clear_weak(RootKind kind) {
    for (auto& entry : handles_) {
        Root& root = entry.second;
        if (root.kind == kind && root.object && !objects_.at(root.object).marked) {
            root.object = 0;
            ++stats_.weak_cleared;
        }
    }
}

void Heap::trace_finalizers() {
    clear_weak(RootKind::Weak);
    // Discover the entire unreachable set before tracing its edges. Otherwise
    // one member of a finalizable cycle could incorrectly hide its peers.
    for (auto& entry : finalizers_) {
        auto& job = entry.second;
        if (job.registered && !objects_.at(entry.first).marked) {
            job.queued = std::exchange(job.registered, 0);
            job.suppressed = Suppressed::None;
            job.next = queue_head_;
            queue_head_ = entry.first;
            queued_ += job.queued;
            stats_.finalizers_queued += job.queued;
            mark(entry.first);
        }
    }
}

void Heap::sweep(std::int32_t through) {
    clear_weak(RootKind::WeakTrackResurrection);
    std::uint64_t survivors = 0;
    SweepInfo snapshot;
    // Pinned handles can alias. Mark once per object without allocating during GC.
    for (const auto& item : handles_) {
        if (item.second.kind == RootKind::Pinned && item.second.object)
            objects_.at(item.second.object).pinned_at_sweep = true;
    }
    for (auto it = objects_.begin(); it != objects_.end();) {
        snapshot.before[it->second.generation] += it->second.bytes.size();
        if (!it->second.marked) {
            for (auto id = it->second.dependents; id; ) {
                auto& edge = dependencies_.at(id);
                id = edge.next;
                edge = {};
            }
            if (!finalizers_.empty()) {
                finalizers_.erase(it->first);
            }
            it = objects_.erase(it);
            ++stats_.reclaimed;
        } else {
            survivors += it->second.bytes.size();
            auto& age = it->second.generation;
            if (age <= through && age < max_generation) {
                ++age;
                ++stats_.promotions;
                snapshot.promoted += it->second.bytes.size();
            }
            snapshot.after[age] += it->second.bytes.size();
            snapshot.committed += it->second.bytes.capacity();
            if (it->second.pinned_at_sweep) ++snapshot.pinned;
            it->second.pinned_at_sweep = false;
            it->second.marked = false;
            it->second.external = false;
            ++it;
        }
    }
    stats_.last = snapshot;
    stats_.survived_bytes = survivors;
    for (std::int32_t i = 0; i <= through; ++i) {
        ++stats_.generation_collections[i];
    }
    marking_ = false;
    coordinated_ = false;
}

bool Heap::collect() {
    return !coordinated_ && collect({});
}

bool Heap::collect(const std::vector<Ref>& extra_roots, bool all_stopped) {
    return collect_generation(max_generation, extra_roots, all_stopped);
}

bool Heap::get_generation(Ref object, std::int32_t& out) const {
    const auto it = objects_.find(object);
    if (it == objects_.end()) {
        return false;
    }
    // .NET reports a frozen object separately from GC.MaxGeneration.
    out = object == empty_string_ ? INT32_MAX : it->second.generation;
    return true;
}

bool Heap::collection_count(std::int32_t generation, std::uint64_t& out) const {
    if (generation < 0) {
        return false;
    }
    out = generation > max_generation ? 0 : stats_.generation_collections[generation];
    return true;
}

bool Heap::collect_generation(std::int32_t generation) {
    return !coordinated_ && collect_generation(generation, {});
}

bool Heap::collect_generation(std::int32_t generation, const std::vector<Ref>& extra_roots,
                              bool all_stopped) {
    const auto through = std::min(generation, max_generation);
    if (!all_stopped || generation < 0 || (marking_ && through < max_generation)) {
        return false;
    }
    for (Ref root : extra_roots) {
        if (root && !alive(root)) {
            return false;
        }
    }
    begin(through);
    for (Ref root : extra_roots) {
        mark(root);
    }
    while (gray_) {
        scan();
    }
    trace_finalizers();
    while (gray_) {
        scan();
    }
    sweep(through);
    if (through == max_generation) {
        ++stats_.full;
    }
    return true;
}

Slice Heap::step(std::size_t object_budget, std::size_t frontier_bytes, bool all_stopped) {
    if (!all_stopped || coordinated_) {
        return Slice::Rejected;
    }
    return advance(object_budget, frontier_bytes, nullptr);
}

Slice Heap::step_with_roots(std::size_t object_budget, std::size_t frontier_bytes,
                            const std::vector<Ref>& extra_roots, bool all_stopped) {
    if (!all_stopped || stress_ || (marking_ && !coordinated_)) {
        return Slice::Rejected;
    }
    for (Ref root : extra_roots) {
        if (root && !alive(root)) {
            return Slice::Rejected;
        }
    }
    return advance(object_budget, frontier_bytes, &extra_roots);
}

void Heap::refresh_roots(const std::vector<Ref>& roots) {
    // Count the union of snapshots and this snapshot's distinct members.
    // A missing member requires a final retrace even if a new root replaces
    // it at the same index. Neither borrowed memory nor a root copy escapes.
    std::size_t current = 0;
    for (Ref root : roots) {
        if (!root) {
            continue;
        }
        auto& object = objects_.at(root);
        if (!object.external) {
            object.external = true;
            ++external_count_;
        }
        if (!object.in_snapshot) {
            object.in_snapshot = true;
            ++current;
            mark(root);
        }
    }
    for (Ref root : roots) {
        if (root) {
            objects_.at(root).in_snapshot = false;
        }
    }
    dirty_ = dirty_ || current < external_count_;
}

Slice Heap::advance(std::size_t object_budget, std::size_t frontier_bytes,
                    const std::vector<Ref>* roots) {
    if (!marking_) {
        begin();
        coordinated_ = roots != nullptr;
    }
    if (roots) {
        refresh_roots(*roots);
    }
    const auto fallback = [&] {
        ++stats_.fallbacks;
        // The same stop still owns this validated snapshot.
        if (roots) {
            collect(*roots);
        } else {
            collect();
        }
        return Slice::Fallback;
    };
    const auto capacity = frontier_bytes / sizeof(Object*);
    while (gray_ && object_budget && peak_ <= capacity) {
        --object_budget;
        scan();
    }
    if (peak_ > capacity) {
        return fallback();
    }
    if (gray_) {
        return Slice::Pending;
    }
    // Deletion can make an already visited cycle unreachable. Retrace at
    // the final stop so that this cycle's survivors match a full collection.
    if (dirty_) {
        ++stats_.retraces;
        begin();
        if (roots) {
            refresh_roots(*roots);
        }
        while (gray_ && peak_ <= capacity) {
            scan();
        }
        if (peak_ > capacity) {
            return fallback();
        }
    }
    trace_finalizers();
    while (gray_ && peak_ <= capacity) {
        scan();
    }
    if (peak_ > capacity) {
        return fallback();  // Queued jobs are strong roots throughout the retry.
    }
    sweep();
    ++stats_.incremental;
    return Slice::Complete;
}

Frame::Frame(Heap& heap, std::size_t slot_count, std::uint64_t method_version,
             std::uint64_t map_version) {
    if (method_version == 0 || method_version != map_version) {
        return;
    }
    slots_.resize(slot_count);
    heap_ = &heap;
    previous_ = heap.top_;
    heap.top_ = this;
    ++heap.depth_;
}

Frame::~Frame() {
    if (!heap_) {
        return;
    }
    for (Ref slot : slots_) {
        heap_->replace(slot, 0);
    }
    Frame** link = &heap_->top_;
    while (*link != this) {
        link = &(*link)->previous_;
    }
    *link = previous_;
    --heap_->depth_;
}

bool Frame::set(std::size_t index, Ref object) {
    if (index >= slots_.size() || (object && !heap_->alive(object))) {
        return false;
    }
    heap_->replace(slots_[index], object);
    slots_[index] = static_cast<RefSlot>(object);
    return true;
}

bool Frame::set_byref(std::size_t index, ByRef location) {
    if (!heap_) {
        return false;
    }
    const auto it = heap_->objects_.find(location.owner);
    return it != heap_->objects_.end() && location.offset < it->second.bytes.size() &&
           set(index, location.owner);
}

}  // namespace novaclr::gc
