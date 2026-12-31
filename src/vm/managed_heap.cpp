#include "managed_heap.h"

#include "metadata/string_literal.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <atomic>

namespace novaclr::vm {
namespace {

constexpr std::uint64_t host_tag = UINT64_C(5) << 56;
constexpr std::uint64_t serial_mask = (UINT64_C(1) << 56) - 1;
constexpr std::uint32_t host_capacity = 4096;
constexpr std::uint32_t receiver_capacity = 65536;
constexpr std::uint64_t lifetime_tag_mask = UINT64_C(3);
constexpr std::uint64_t lifetime_max_serial = static_cast<std::uint64_t>(UINTPTR_MAX) >> 3;
constexpr std::uint32_t lifetime_handle_capacity = 65536;

std::uint64_t next_lifetime_handle() {
    // Low 2 bits remain zero so CoreLib WeakReference/GCHandle tag bits fit
    // cleanly; high 2 bits remain zero so values stay positive 64-bit nint.
    static std::atomic<std::uint64_t> next{1};
    auto serial = next.load(std::memory_order_relaxed);
    for (;;) {
        if (serial > lifetime_max_serial) {
            throw Failure{Error::LimitExceeded, "Lifetime handle serial exhausted"};
        }
        if (next.compare_exchange_weak(serial, serial + 1, std::memory_order_relaxed)) {
            return serial << 2;
        }
    }
}

std::uint64_t next_host_handle() {
    // Across heap destruction and address reuse, an old handle must never
    // acquire meaning in a later context. A failed reservation may skip IDs.
    static std::atomic<std::uint64_t> next{1};
    auto serial = next.load(std::memory_order_relaxed);
    for (;;) {
        if (serial > serial_mask) {
            throw Failure{Error::LimitExceeded, "Host object serial exhausted"};
        }
        if (next.compare_exchange_weak(serial, serial + 1, std::memory_order_relaxed)) {
            return host_tag | serial;
        }
    }
}

void check_host_handle(std::uint64_t handle) {
    if ((handle & ~serial_mask) != host_tag || !(handle & serial_mask)) {
        throw Failure{Error::BadArgument, "Expected a host object handle"};
    }
}

gc::HeapType closed_descriptor(types::InstantiationTable& instances,
                               types::LayoutTable& layouts, types::TypeId id) {
    const auto& type = instances.type(id);
    if (type.element == 0x1d) {  // ELEMENT_TYPE_SZARRAY
        if (type.arguments.size() != 1) {
            throw Failure{Error::InternalError, "missing array element identity"};
        }
        return {gc::HeapShape::Array, layouts.storage(type.arguments.front()), false, id};
    }
    if (type.element == 0x0e) {
        return {gc::HeapShape::String, layouts.object_data(id), false, id};
    }
    if (type.element == 0x01 || type.element == 0x0f || type.element == 0x10) {
        throw Failure{Error::Unsupported, "unsupported heap allocation type"};
    }
    if (instances.is_value_type(id)) {
        // Nullable<T> must be unwrapped before boxing. The ordinary box shape
        // can only be used for its actual underlying value, never Nullable<T>.
        const auto core = instances.scope().core_library();
        if (core && type.definition.image == *core && type.arguments.size() == 1 &&
            type.definition == instances.scope().find_type(*core, "System", "Nullable`1")) {
            throw Failure{Error::Unsupported, "nullable requires special boxing"};
        }
        return {gc::HeapShape::Box, layouts.storage(id), false, id};
    }
    // LayoutTable admits only concrete class payloads that can be allocated
    // without finalization. It rejects unsupported base layouts and borrows.
    return {gc::HeapShape::Object, layouts.object_data(id), false, id};
}

}  // namespace

ManagedHeap::ManagedHeap(types::InstantiationTable& instances, types::LayoutTable& layouts,
                         std::uint64_t heap_bytes, std::uint32_t object_limit)
    : instances_(instances), layouts_(layouts), heap_(heap_bytes, object_limit) {
    if (!layouts_.belongs_to(instances_)) {
        throw Failure{Error::BadArgument, "layout registry belongs to another scope"};
    }
}

const gc::HeapType& ManagedHeap::descriptor(types::TypeId type) {
    const auto found = descriptors_.find(type);
    if (found != descriptors_.end()) {
        if (found->second.requires_finalization) {
            throw Failure{Error::Unsupported, "Finalizable object requires lifetime services"};
        }
        return found->second;
    }
    // One descriptor per closed identity, independent of shared layout or
    // code. References to the map's records remain stable across rehashes.
    const auto record = closed_descriptor(instances_, layouts_, type);
    return descriptors_.emplace(type, record).first->second;
}

types::MethodId ManagedHeap::finalizer_method(types::TypeId type, bool allow_framework) {
    const auto info = layouts_.finalizable_object_data(type);
    if (!info.finalizer) {
        return 0;
    }
    const auto& body = instances_.method(info.finalizer);
    const auto def = body.definition;
    const auto& rows = instances_.scope().image(def.image).tables();
    constexpr std::uint32_t excluded = 0x10u | 0x400u | 0x2000u;  // static, abstract, pinvokeimpl
    if ((!allow_framework && instances_.scope().is_framework(def.image)) || (body.flags & excluded) ||
        !(body.flags & 0x40u) || body.vararg || !body.arguments.empty() ||
        !body.parameters.empty() || instances_.type(body.result).element != 1 ||
        !rows.column(def.token, 0) || (rows.column(def.token, 1) & 0x1027u)) {
        throw Failure{Error::Unsupported, "Finalization requires a closed managed body"};
    }
    if (!allow_framework) {
        const auto root = instances_.primitive(0x1c);
        for (auto cur = type; cur != root; cur = instances_.base_type(cur)) {
            if (!cur) {
                throw Failure{Error::BadImage, "Missing root in finalizable class hierarchy"};
            }
            const auto cur_def = instances_.type(cur).definition;
            if (!cur_def.token || instances_.scope().is_framework(cur_def.image)) {
                throw Failure{Error::Unsupported, "Framework finalizable base requires lifetime boundary check"};
            }
        }
    }
    return info.finalizer;
}

const gc::HeapType& ManagedHeap::finalizable_descriptor(types::TypeId type, types::MethodId approved,
                                                        bool allow_framework) {
    if (!approved || approved != finalizer_method(type, allow_framework)) {
        throw Failure{Error::Unsupported, "Unapproved finalization target"};
    }
    const auto info = layouts_.finalizable_object_data(type);
    const auto& record = descriptors_.try_emplace(type, gc::HeapType{
        gc::HeapShape::Object, info.layout, true, type
    }).first->second;
    if (!record.requires_finalization || &record.layout != &info.layout) {
        throw Failure{Error::InternalError, "Inconsistent finalization storage"};
    }
    has_finalizable_descriptors_ = true;
    return record;
}

bool ManagedHeap::finalizable_pressure(types::TypeId type, types::MethodId approved,
                                       bool allow_framework) {
    return heap_.should_collect_finalizable(finalizable_descriptor(type, approved, allow_framework),
                                            approved);
}

void ManagedHeap::check_receiver_capacity(types::TypeId type) const {
    if (known_receivers_.size() >= receiver_capacity && !known_receivers_.count(type)) {
        throw Failure{Error::LimitExceeded, "Managed receiver type limit exceeded"};
    }
}

void ManagedHeap::record_receiver(types::TypeId type) {
    known_receivers_.insert(type);
}

gc::ObjectRef ManagedHeap::allocate_finalizable(types::TypeId type, types::MethodId approved,
                                                bool allow_framework) {
    check_receiver_capacity(type);
    const auto object = heap_.allocate_finalizable(
        finalizable_descriptor(type, approved, allow_framework), approved);
    record_receiver(type);
    return object;
}

void ManagedHeap::require_finalizable_clone_source(gc::ObjectRef source) const {
    const auto id = type_id(source);
    const auto& record = heap_.type(source);
    if (!record.requires_finalization || record.shape != gc::HeapShape::Object || !heap_.has_finalizer(source)) {
        throw Failure{Error::Unsupported, "Expected registered finalizable clone source"};
    }
    const auto root = instances_.primitive(0x1c);
    for (auto current = id; current != root; current = instances_.base_type(current)) {
        if (!current) throw Failure{Error::BadImage, "Missing root in class hierarchy"};
        const auto def = instances_.type(current).definition;
        if (!def.token || instances_.scope().is_framework(def.image)) {
            throw Failure{Error::Unsupported, "No clone contract for runtime-owned state"};
        }
    }
}

gc::ObjectRef ManagedHeap::allocate_finalizable_clone_shell(gc::ObjectRef source, types::MethodId approved) {
    require_finalizable_clone_source(source);
    // Fresh allocation supplies a new generation, zeroed payload and an
    // independent finalizer registration. Never copy suppression, monitor or hash.
    return allocate_finalizable(type_id(source), approved);
}

gc::ObjectRef ManagedHeap::clone_finalizable(gc::ObjectRef source, types::MethodId approved) {
    const auto destination = allocate_finalizable_clone_shell(source, approved);
    const auto& layout = heap_.layout(source);
    const auto raw = heap_.data(source);
    const auto& refs = layout.reference_offsets();
    constexpr std::uint32_t word = sizeof(std::uintptr_t);
    std::uint32_t pos = 0;
    for (const auto ref_offset : refs) {
        if (ref_offset > pos) {
            heap_.write_bytes(destination, pos, raw.data + pos, ref_offset - pos);
        }
        heap_.write_reference(destination, ref_offset, heap_.read_reference(source, ref_offset));
        pos = ref_offset + word;
    }
    if (pos < raw.size) {
        heap_.write_bytes(destination, pos, raw.data + pos, raw.size - pos);
    }
    return destination;
}

bool ManagedHeap::skip_failed_initializer(gc::FinalizerWork work, const StaticState& state) {
    if (!heap_.owns_finalizer(work)) {
        throw Failure{Error::StaleHandle, "Expected a current finalization ticket"};
    }
    const auto actual = type_id(work.object);
    if (finalizer_method(actual, true) != work.method) {
        throw Failure{Error::InternalError, "Finalization receiver no longer matches the slot"};
    }
    // Walk the receiver hierarchy, including derived classes that inherit
    // the override. Inspect state without starting or retrying an initializer.
    const auto root = instances_.primitive(0x1c);
    for (auto id = actual; id != root; id = instances_.base_type(id)) {
        if (!id) throw Failure{Error::BadImage, "Missing root in class hierarchy"};
        const auto owner = instances_.type(id).definition;
        const auto flags = instances_.scope().image(owner.image).tables().column(owner.token, 0);
        const bool bfi = (flags & 0x100000u) != 0;
        if (!bfi) {
            const auto mod = instances_.module_type(owner.image);
            if (const auto mod_init = instances_.initializer(mod)) {
                if (state.failed_precise_initializer(mod, mod_init, false)) {
                    return true;
                }
            }
        }
        const auto method = instances_.initializer(id);
        if (!method) continue;
        if (state.failed_precise_initializer(id, method, bfi)) {
            return true;
        }
    }
    return false;
}

void ManagedHeap::check_weak_target(gc::ObjectRef target) const {
    if (target.address) {
        (void)type_id(target);
        if (heap_.building_string(target)) {
            throw Failure{Error::Unsupported, "Cannot expose unfinished string"};
        }
    } else if (target.generation) {
        throw Failure{Error::StaleHandle, "Invalid null weak target generation"};
    }
}

gc::WeakHandle ManagedHeap::make_weak(gc::WeakKind kind, gc::ObjectRef primary, gc::ObjectRef secondary) {
    if (collecting_) throw Failure{Error::InternalError, "Weak handle creation during collection"};
    check_weak_target(primary);
    check_weak_target(secondary);
    return heap_.make_weak(kind, primary, secondary);
}

gc::WeakKind ManagedHeap::weak_kind(gc::WeakHandle handle) const {
    if (collecting_) throw Failure{Error::InternalError, "Weak handle query during collection"};
    return heap_.weak_kind(handle);
}

gc::WeakTargets ManagedHeap::weak_targets(gc::WeakHandle handle) const {
    if (collecting_) throw Failure{Error::InternalError, "Weak handle read during collection"};
    return heap_.weak_targets(handle);
}

gc::WeakTargets ManagedHeap::weak_targets(gc::WeakHandle handle, gc::WeakKind expected) const {
    if (collecting_) throw Failure{Error::InternalError, "Weak handle read during collection"};
    return heap_.weak_targets(handle, expected);
}

void ManagedHeap::set_weak_target(gc::WeakHandle handle, gc::ObjectRef value) {
    if (collecting_) throw Failure{Error::InternalError, "Weak handle update during collection"};
    check_weak_target(value);
    heap_.set_weak_target(handle, value);
}

void ManagedHeap::set_weak_target(gc::WeakHandle handle, gc::WeakKind expected, gc::ObjectRef value) {
    if (collecting_) throw Failure{Error::InternalError, "Weak handle update during collection"};
    check_weak_target(value);
    heap_.set_weak_target(handle, expected, value);
}

gc::ObjectRef ManagedHeap::compare_exchange_weak_target(gc::WeakHandle handle, gc::ObjectRef value,
                                                        gc::ObjectRef comparand) {
    if (collecting_) throw Failure{Error::InternalError, "Weak handle update during collection"};
    check_weak_target(value);
    check_weak_target(comparand);
    return heap_.compare_exchange_weak_target(handle, value, comparand);
}

gc::ObjectRef ManagedHeap::compare_exchange_weak_target(gc::WeakHandle handle, gc::WeakKind expected,
                                                        gc::ObjectRef value, gc::ObjectRef comparand) {
    if (collecting_) throw Failure{Error::InternalError, "Weak handle update during collection"};
    check_weak_target(value);
    check_weak_target(comparand);
    return heap_.compare_exchange_weak_target(handle, expected, value, comparand);
}

void ManagedHeap::set_dependent_value(gc::WeakHandle handle, gc::ObjectRef value) {
    if (collecting_) throw Failure{Error::InternalError, "Dependent handle update during collection"};
    check_weak_target(value);
    heap_.set_dependent_value(handle, value);
}

void ManagedHeap::clear_dependent_target(gc::WeakHandle handle) {
    if (collecting_) throw Failure{Error::InternalError, "Dependent handle clear during collection"};
    heap_.clear_dependent_target(handle);
}

void ManagedHeap::release_weak(gc::WeakHandle handle) {
    if (collecting_) throw Failure{Error::InternalError, "Weak handle release during collection"};
    heap_.release_weak(handle);
}

void ManagedHeap::release_weak(gc::WeakHandle handle, gc::WeakKind expected) {
    if (collecting_) throw Failure{Error::InternalError, "Weak handle release during collection"};
    heap_.release_weak(handle, expected);
}

std::unordered_map<std::uint64_t, ManagedHeap::LifetimeHandleEntry>::iterator
ManagedHeap::require_lifetime_handle(std::uint64_t handle, bool dependent) {
    if (collecting_) {
        throw Failure{Error::InternalError, "Lifetime handle access during collection"};
    }
    if (!handle) {
        throw Failure{Error::StaleHandle, "Null lifetime handle"};
    }
    if ((handle & lifetime_tag_mask) != 0) {
        throw Failure{Error::BadArgument, "Tagged or misaligned lifetime handle"};
    }
    const auto it = lifetime_handles_.find(handle);
    if (it == lifetime_handles_.end()) {
        throw Failure{Error::StaleHandle, "Expired or foreign lifetime handle"};
    }
    const bool is_dep = it->second.kind == LifetimeHandleKind::Dependent;
    if (is_dep != dependent) {
        throw Failure{Error::StaleHandle, "Mismatched lifetime handle kind"};
    }
    return it;
}

std::unordered_map<std::uint64_t, ManagedHeap::LifetimeHandleEntry>::const_iterator
ManagedHeap::require_lifetime_handle(std::uint64_t handle, bool dependent) const {
    if (collecting_) {
        throw Failure{Error::InternalError, "Lifetime handle access during collection"};
    }
    if (!handle) {
        throw Failure{Error::StaleHandle, "Null lifetime handle"};
    }
    if ((handle & lifetime_tag_mask) != 0) {
        throw Failure{Error::BadArgument, "Tagged or misaligned lifetime handle"};
    }
    const auto it = lifetime_handles_.find(handle);
    if (it == lifetime_handles_.end()) {
        throw Failure{Error::StaleHandle, "Expired or foreign lifetime handle"};
    }
    const bool is_dep = it->second.kind == LifetimeHandleKind::Dependent;
    if (is_dep != dependent) {
        throw Failure{Error::StaleHandle, "Mismatched lifetime handle kind"};
    }
    return it;
}

std::uint64_t ManagedHeap::alloc_dependent_handle(gc::ObjectRef target, gc::ObjectRef dependent) {
    if (collecting_) {
        throw Failure{Error::InternalError, "Dependent handle allocation during collection"};
    }
    if (lifetime_handles_.size() >= lifetime_handle_capacity) {
        throw Failure{Error::LimitExceeded, "Lifetime handle capacity exceeded"};
    }
    check_weak_target(target);
    check_weak_target(dependent);
    const auto weak = heap_.make_weak(gc::WeakKind::Dependent, target, dependent);
    try {
        const auto word = next_lifetime_handle();
        if (!lifetime_handles_.emplace(word, LifetimeHandleEntry{LifetimeHandleKind::Dependent, weak, {}}).second) {
            throw Failure{Error::InternalError, "Duplicate lifetime handle"};
        }
        has_lifetime_handles_ = true;
        return word;
    } catch (...) {
        heap_.release_weak(weak, gc::WeakKind::Dependent);
        throw;
    }
}

gc::ObjectRef ManagedHeap::dependent_handle_target(std::uint64_t handle) const {
    const auto it = require_lifetime_handle(handle, true);
    return heap_.weak_targets(it->second.weak, gc::WeakKind::Dependent).primary;
}

gc::ObjectRef ManagedHeap::dependent_handle_value(std::uint64_t handle) const {
    const auto it = require_lifetime_handle(handle, true);
    return heap_.weak_targets(it->second.weak, gc::WeakKind::Dependent).secondary;
}

gc::WeakTargets ManagedHeap::dependent_handle_targets(std::uint64_t handle) const {
    const auto it = require_lifetime_handle(handle, true);
    return heap_.weak_targets(it->second.weak, gc::WeakKind::Dependent);
}

void ManagedHeap::set_dependent_handle_value(std::uint64_t handle, gc::ObjectRef dependent) {
    const auto it = require_lifetime_handle(handle, true);
    check_weak_target(dependent);
    heap_.set_dependent_value(it->second.weak, dependent);
}

void ManagedHeap::clear_dependent_handle_target(std::uint64_t handle) {
    const auto it = require_lifetime_handle(handle, true);
    heap_.clear_dependent_target(it->second.weak);
}

void ManagedHeap::free_dependent_handle(std::uint64_t handle) {
    const auto it = require_lifetime_handle(handle, true);
    heap_.release_weak(it->second.weak, gc::WeakKind::Dependent);
    lifetime_handles_.erase(it);
}

std::uint64_t ManagedHeap::alloc_gc_handle(gc::ObjectRef value, GcHandleKind kind) {
    if (collecting_) {
        throw Failure{Error::InternalError, "GCHandle allocation during collection"};
    }
    if (kind == GcHandleKind::Pinned) {
        throw Failure{Error::Unsupported, "Pinned GCHandle is not supported"};
    }
    if (kind != GcHandleKind::Weak && kind != GcHandleKind::WeakTrackResurrection &&
        kind != GcHandleKind::Normal) {
        throw Failure{Error::BadArgument, "Invalid GCHandleType"};
    }
    if (lifetime_handles_.size() >= lifetime_handle_capacity) {
        throw Failure{Error::LimitExceeded, "Lifetime handle capacity exceeded"};
    }
    check_weak_target(value);
    if (kind == GcHandleKind::Normal) {
        const auto word = next_lifetime_handle();
        if (!lifetime_handles_.emplace(word, LifetimeHandleEntry{LifetimeHandleKind::GcNormal, {}, value}).second) {
            throw Failure{Error::InternalError, "Duplicate lifetime handle"};
        }
        has_lifetime_handles_ = true;
        return word;
    }
    const auto weak_kind = kind == GcHandleKind::Weak ? gc::WeakKind::Short : gc::WeakKind::TrackResurrection;
    const auto entry_kind = kind == GcHandleKind::Weak ? LifetimeHandleKind::GcWeakShort
                                                       : LifetimeHandleKind::GcWeakLong;
    const auto weak = heap_.make_weak(weak_kind, value);
    try {
        const auto word = next_lifetime_handle();
        if (!lifetime_handles_.emplace(word, LifetimeHandleEntry{entry_kind, weak, {}}).second) {
            throw Failure{Error::InternalError, "Duplicate lifetime handle"};
        }
        has_lifetime_handles_ = true;
        return word;
    } catch (...) {
        heap_.release_weak(weak, weak_kind);
        throw;
    }
}

void ManagedHeap::free_gc_handle(std::uint64_t handle) {
    const auto it = require_lifetime_handle(handle, false);
    if (it->second.kind == LifetimeHandleKind::GcWeakShort) {
        heap_.release_weak(it->second.weak, gc::WeakKind::Short);
    } else if (it->second.kind == LifetimeHandleKind::GcWeakLong) {
        heap_.release_weak(it->second.weak, gc::WeakKind::TrackResurrection);
    }
    lifetime_handles_.erase(it);
}

gc::ObjectRef ManagedHeap::gc_handle_target(std::uint64_t handle) const {
    const auto it = require_lifetime_handle(handle, false);
    if (it->second.kind == LifetimeHandleKind::GcNormal) {
        if (it->second.strong.address && !heap_.alive(it->second.strong)) {
            throw Failure{Error::InternalError, "Strong GCHandle root lost"};
        }
        return it->second.strong;
    }
    const auto expected = it->second.kind == LifetimeHandleKind::GcWeakShort
        ? gc::WeakKind::Short : gc::WeakKind::TrackResurrection;
    return heap_.weak_targets(it->second.weak, expected).primary;
}

void ManagedHeap::check_gc_handle(std::uint64_t handle) const {
    (void)require_lifetime_handle(handle, false);
}

void ManagedHeap::set_gc_handle_target(std::uint64_t handle, gc::ObjectRef value) {
    const auto it = require_lifetime_handle(handle, false);
    check_weak_target(value);
    if (it->second.kind == LifetimeHandleKind::GcNormal) {
        it->second.strong = value;
        return;
    }
    const auto expected = it->second.kind == LifetimeHandleKind::GcWeakShort
        ? gc::WeakKind::Short : gc::WeakKind::TrackResurrection;
    heap_.set_weak_target(it->second.weak, expected, value);
}

gc::ObjectRef ManagedHeap::compare_exchange_gc_handle_target(std::uint64_t handle, gc::ObjectRef value,
                                                             gc::ObjectRef comparand) {
    const auto it = require_lifetime_handle(handle, false);
    check_weak_target(value);
    check_weak_target(comparand);
    if (it->second.kind == LifetimeHandleKind::GcNormal) {
        const auto previous = it->second.strong;
        if (previous == comparand) {
            it->second.strong = value;
        }
        return previous;
    }
    const auto expected = it->second.kind == LifetimeHandleKind::GcWeakShort
        ? gc::WeakKind::Short : gc::WeakKind::TrackResurrection;
    return heap_.compare_exchange_weak_target(it->second.weak, expected, value, comparand);
}

std::uint64_t ManagedHeap::host_reserve() {
    if (collecting_) throw Failure{Error::InternalError, "Host reservation during collection"};
    if (host_roots_.size() >= host_capacity) {
        throw Failure{Error::LimitExceeded, "Host object handle limit exceeded"};
    }
    const auto handle = next_host_handle();
    host_roots_.try_emplace(handle);
    return handle;
}

bool ManagedHeap::host_publish(std::uint64_t handle, gc::ObjectRef value) noexcept {
    const auto root = host_roots_.find(handle);
    if (collecting_ || root == host_roots_.end() || root->second.address || !heap_.alive(value)) {
        return false;
    }
    // The stop owner cannot collect between alive() and these lookups.
    // Exclude incomplete strings and descriptors external to this scope.
    const auto& type = heap_.type(value);
    const auto resident = descriptors_.find(type.type_id);
    if (resident == descriptors_.end() || &resident->second != &type || heap_.building_string(value)) {
        return false;
    }
    root->second = value;
    return true;
}

gc::ObjectRef ManagedHeap::host_read(std::uint64_t handle) const {
    if (!handle) return {};
    check_host_handle(handle);
    const auto root = host_roots_.find(handle);
    if (root == host_roots_.end() || !root->second.address || !heap_.alive(root->second)) {
        throw Failure{Error::StaleHandle, "Missing live host object"};
    }
    return root->second;
}

void ManagedHeap::host_release(std::uint64_t handle) {
    check_host_handle(handle);
    if (collecting_) throw Failure{Error::InternalError, "Host release during collection"};
    if (!host_roots_.erase(handle)) {
        throw Failure{Error::StaleHandle, "Host object handle already released or foreign"};
    }
}

gc::ObjectRef ManagedHeap::allocate(types::TypeId type, std::uint32_t length, bool track_receiver) {
    if (track_receiver) {
        check_receiver_capacity(type);
    }
    const auto object = heap_.allocate(descriptor(type), length);
    if (track_receiver) {
        record_receiver(type);
    }
    return object;
}

void ManagedHeap::require_clone_source(gc::ObjectRef source) const {
    const auto id = type_id(source);
    const auto& record = heap_.type(source);
    if (record.requires_finalization || record.shape == gc::HeapShape::String ||
        (record.shape == gc::HeapShape::Array && record.layout.size_bytes() > UINT16_MAX)) {
        throw Failure{Error::Unsupported, "No ordinary shallow copy for this storage"};
    }
    if (record.shape != gc::HeapShape::Object) return;
    // An ordinary subclass can still inherit storage with state outside
    // its payload. No contract yet duplicates such resources or bindings.
    const auto root = instances_.primitive(0x1c);
    for (auto current = id; current != root; current = instances_.base_type(current)) {
        if (!current) throw Failure{Error::BadImage, "Missing root in class hierarchy"};
        const auto def = instances_.type(current).definition;
        if (!def.token || instances_.scope().is_framework(def.image)) {
            throw Failure{Error::Unsupported, "No clone contract for runtime-owned state"};
        }
    }
}

gc::ObjectRef ManagedHeap::allocate_clone_shell(gc::ObjectRef source) {
    require_clone_source(source);
    const auto& record = heap_.type(source);
    const auto length = record.shape == gc::HeapShape::Array ? heap_.length(source) : 0;
    check_receiver_capacity(record.type_id);
    // Reuse only the immutable descriptor. The allocator supplies a new
    // generation and zeroed storage. No constructor, monitor or hash is copied.
    const auto object = heap_.allocate(record, length);
    record_receiver(record.type_id);
    return object;
}

void ManagedHeap::require_clone_pair(gc::ObjectRef source, gc::ObjectRef destination,
                                     bool allow_finalizable) const {
    const auto& record = heap_.type(source);
    if (allow_finalizable && record.requires_finalization) {
        require_finalizable_clone_source(source);
    } else {
        require_clone_source(source);
    }
    if (source == destination || &record != &heap_.type(destination) ||
        (record.shape == gc::HeapShape::Array && heap_.length(source) != heap_.length(destination))) {
        throw Failure{Error::InternalError, "Inconsistent clone identity or storage extent"};
    }
}

gc::ObjectRef ManagedHeap::allocate_string(types::TypeId type, Bytes utf16_le) {
    check_receiver_capacity(type);
    const auto object = heap_.allocate_string(descriptor(type), utf16_le);
    record_receiver(type);
    return object;
}

bool ManagedHeap::string_pressure(std::uint32_t length) {
    return length != 0 && heap_.should_collect(descriptor(instances_.primitive(0x0e)), length);
}

gc::ObjectRef ManagedHeap::begin_string(std::uint32_t length) {
    const auto type = instances_.primitive(0x0e);
    check_receiver_capacity(type);
    const auto object = heap_.begin_string(descriptor(type), length);
    record_receiver(type);
    return object;
}

void ManagedHeap::finish_string(gc::ObjectRef owner) {
    if (type_id(owner) != instances_.primitive(0x0e)) {
        throw Failure{Error::Unsupported, "invalid string constructor result"};
    }
    heap_.finish_string(owner);
}

void ManagedHeap::finish_zero_string(gc::ObjectRef owner) {
    if (type_id(owner) != instances_.primitive(0x0e)) {
        throw Failure{Error::Unsupported, "invalid string constructor result"};
    }
    heap_.finish_zero_string(owner);
}

bool ManagedHeap::literal_pressure(std::uint32_t image, std::uint32_t token) {
    const auto bytes = image == 0 && token == 0 ? Bytes{}
        : metadata::string_literal(instances_.scope().image(image), token);
    return !literals_.contains(bytes) &&
           heap_.should_collect(descriptor(instances_.primitive(0x0e)), bytes.size / 2);
}

gc::ObjectRef ManagedHeap::literal(std::uint32_t image, std::uint32_t token) {
    return literals_.get(*this, image, token);
}

gc::ObjectRef ManagedHeap::empty_string() {
    return literals_.empty(*this);
}

bool ManagedHeap::has_runtime_type(types::TypeId represented) const {
    return runtime_types_.find(represented) != runtime_types_.end();
}

gc::ObjectRef ManagedHeap::runtime_type(types::TypeId represented) {
    // A published RuntimeType always has an associated, rooted assembly.
    runtime_assembly(type_image(represented));
    const auto entry = runtime_types_.try_emplace(represented);
    if (entry.second) {
        try {
            entry.first->second = allocate(instances_.core_type("RuntimeType"));
        } catch (...) {
            runtime_types_.erase(entry.first);
            throw;
        }
    }
    return entry.first->second;
}

bool ManagedHeap::has_runtime_type_cache(types::TypeId represented) const {
    return runtime_type_caches_.find(represented) != runtime_type_caches_.end();
}

gc::ObjectRef ManagedHeap::runtime_type_cache(gc::ObjectRef runtime_type, types::TypeId cache_type,
                                              types::FieldId runtime_type_field,
                                              types::FieldId is_global_field) {
    const auto rep = represented_type(runtime_type);
    const auto entry = runtime_type_caches_.try_emplace(rep);
    if (entry.second) {
        try {
            const auto cache = allocate(cache_type);
            heap_.write_reference(cache, layouts_.field_offset(runtime_type_field), runtime_type);
            const std::uint8_t global = rep == instances_.module_type(type_image(rep)) ? 1u : 0u;
            heap_.write_bytes(cache, layouts_.field_offset(is_global_field), &global, 1);
            entry.first->second = cache;
        } catch (...) {
            runtime_type_caches_.erase(entry.first);
            throw;
        }
    }
    return entry.first->second;
}

types::TypeId ManagedHeap::type_id(gc::ObjectRef object) const {
    const auto& record = heap_.type(object);
    const auto found = descriptors_.find(record.type_id);
    if (found == descriptors_.end() || &found->second != &record) {
        throw Failure{Error::InternalError, "object lacks a resident type in this scope"};
    }
    return record.type_id;
}

void ManagedHeap::record_function(types::TypeId signature, types::MethodId target) {
    if (!signature || !target || instances_.type(signature).element != 0x1bu) {
        throw Failure{Error::InternalError, "Invalid function target identity"};
    }
    auto& known = function_targets_[signature];
    if (!known.count(target)) {
        if (function_pairs_ == 65536) {
            throw Failure{Error::LimitExceeded, "Function target index is full"};
        }
        known.insert(target);
        ++function_pairs_;
    }
}

gc::CollectionStats ManagedHeap::collect(const StaticState& statics, const ManagedValues& values,
                                        const gc::ObjectRef* extra, std::size_t count,
                                        gc::CollectionPhase phase) {
    if (!values.belongs_to(heap_) || (count && !extra)) {
        throw Failure{Error::InternalError, "invalid managed root source"};
    }
    return collect_from([&](auto visit) {
        const auto add = [&](std::uintptr_t address, std::uint64_t generation) {
            visit(gc::ObjectRef{address, generation});
        };
        values.visit_roots(add);
        statics.visit_roots(add);
        for (std::size_t i = 0; i < count; ++i) {
            visit(extra[i]);
        }
    }, phase);
}

}  // namespace novaclr::vm
