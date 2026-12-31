#include "static_state.h"

#include "thread_identity.h"
#include "types/managed_layout.h"
#include "vm/managed_heap.h"

namespace novaclr::vm {

std::uint64_t StaticState::native_mask(const types::ManagedLayout& layout) {
    const auto width = layout.target().pointer_bytes;
    if (layout.kind() != types::StorageKind::NativeInt || layout.size_bytes() != width ||
        (width != 4 && width != 8) || !layout.reference_offsets().empty()) {
        throw Failure{Error::Unsupported, "Native static field requires an integer layout"};
    }
    return width == 4 ? UINT32_MAX : UINT64_MAX;
}

std::uint64_t StaticState::current_owner_identity() {
    return current_thread_identity();
}

StaticState::StaticState(std::uint32_t max_id)
    : max_id_(max_id), thread_owner_(current_thread_identity()) {}

void StaticState::check_owner() const {
    const auto owner = thread_owner_.load(std::memory_order_acquire);
    if (owner == 0 || owner != current_thread_identity()) {
        throw Failure{Error::WrongState, "Static scope belongs to another thread"};
    }
}

void StaticState::suspend_owner() {
    check_owner();
    if (!paired_) {
        parked_values_.resize(thread_values_.size());
        paired_ = true;
    }
    thread_owner_.store(0, std::memory_order_release);
}

void StaticState::resume_owner(std::uint64_t identity, bool swap_thread_statics) {
    const auto caller = current_thread_identity();
    if (identity == 0 || identity != caller) {
        throw Failure{Error::WrongState, "Static scope resume identity mismatch"};
    }
    std::uint64_t expected = 0;
    if (!thread_owner_.compare_exchange_strong(expected, identity, std::memory_order_acq_rel,
                                               std::memory_order_acquire)) {
        throw Failure{Error::WrongState, "Static scope is already owned"};
    }
    if (swap_thread_statics) {
        std::swap(thread_values_, parked_values_);
    }
}

bool StaticState::failed_precise_initializer(std::uint32_t owner, std::uint32_t expected_method,
                                             bool expected_bfi) const {
    check_live();
    if (owner == 0 || owner > types_.size()) {
        return false;
    }
    const TypeSlot& slot = types_[owner - 1];
    if (slot.status == Status::Missing) {
        return false;
    }
    if (slot.cctor != expected_method || slot.before_field_init != expected_bfi) {
        throw Failure{Error::InternalError, "Static type changed within sealed scope"};
    }
    if (expected_bfi) {
        return false;
    }
    if (slot.status == Status::Running) {
        throw Failure{Error::Unsupported, "Initializer is active on precise failure check"};
    }
    if (slot.status == Status::Failed) {
        return true;
    }
    return slot.module != 0 && type(slot.module).status == Status::Failed;
}

void StaticState::check_live() const {
    check_owner();
    if (aborted_) {
        throw *aborted_;
    }
}

void StaticState::check_id(std::uint32_t id) const {
    if (id == 0) {
        throw Failure{Error::BadArgument, "Missing static instance ID"};
    }
    if (id > max_id_) {
        throw Failure{Error::LimitExceeded, "Static instance ID limit exceeded"};
    }
}

const StaticState::TypeSlot& StaticState::type(std::uint32_t id) const {
    if (id == 0 || id > types_.size() || types_[id - 1].status == Status::Missing) {
        throw Failure{Error::WrongState, "Static type has not been prepared"};
    }
    return types_[id - 1];
}

void StaticState::prepare_type(std::uint32_t type_id, std::uint32_t module_type_id,
                               std::uint32_t cctor_method_id, bool before_field_init) {
    check_live();
    check_id(type_id);
    if (module_type_id != 0) {
        if (module_type_id == type_id || type(module_type_id).module != 0) {
            throw Failure{Error::InternalError, "Invalid module initializer dependency"};
        }
    }
    if (cctor_method_id != 0) {
        check_id(cctor_method_id);
    }
    if (type_id > types_.size()) {
        types_.resize(type_id);
    }
    TypeSlot& slot = types_[type_id - 1];
    if (slot.status != Status::Missing) {
        if (slot.module != module_type_id || slot.cctor != cctor_method_id ||
            slot.before_field_init != before_field_init) {
            throw Failure{Error::InternalError, "Static type changed within sealed scope"};
        }
        return;
    }
    slot.module = module_type_id;
    slot.cctor = cctor_method_id;
    slot.before_field_init = before_field_init;
    slot.status = Status::Uninitialized;
}

void StaticState::prepare_field(std::uint32_t field_id, std::uint32_t type_id, bool thread_static) {
    declare_field(field_id, type_id, false, false, thread_static);
}

void StaticState::prepare_reference(std::uint32_t field_id, std::uint32_t type_id, bool immutable_null,
                                    bool thread_static) {
    declare_field(field_id, type_id, true, immutable_null, thread_static);
}

void StaticState::declare_field(std::uint32_t field_id, std::uint32_t type_id,
                                bool is_reference, bool immutable_null, bool thread_static) {
    check_live();
    check_id(field_id);
    type(type_id);
    if (immutable_null && thread_static) {
        throw Failure{Error::Unsupported, "Immutable configuration cannot be thread static"};
    }
    if (field_id > fields_.size()) {
        fields_.resize(field_id);
    }
    FieldSlot& field = fields_[field_id - 1];
    if (field.owner != 0 && (field.owner != type_id || field.is_reference != is_reference ||
                             field.thread_static != thread_static)) {
        throw Failure{Error::InternalError, "Static field changed declaring type or storage"};
    }
    if (field.owner != 0 && field.immutable_null != immutable_null) {
        throw Failure{Error::Unsupported, "Static null guarantee changed within sealed scope"};
    }
    if (!field.owner) {
        // Allocate before publishing the declaration. Recompilation must
        // preserve the existing owner, index and value across code eviction.
        if (thread_static) {
            const auto index = static_cast<std::uint32_t>(thread_values_.size());
            if (paired_) {
                thread_values_.reserve(index + 1);
                parked_values_.reserve(index + 1);
                thread_values_.emplace_back();
                parked_values_.emplace_back();
            } else {
                thread_values_.emplace_back();
            }
            field = {type_id, index, is_reference, immutable_null, thread_static};
        } else {
            const auto index = static_cast<std::uint32_t>(domain_values_.size());
            domain_values_.emplace_back();
            field = {type_id, index, is_reference, immutable_null, thread_static};
        }
    }
}

InitCall StaticState::enter(std::uint32_t id) {
    // begin() has checked the type. Running implies the same execution
    // chain here, so recursion can see the writes already made.
    TypeSlot& slot = types_[id - 1];
    if (slot.status == Status::Failed) {
        throw slot.failure;
    }
    if (slot.status != Status::Uninitialized) {
        return {};
    }
    if (slot.cctor == 0) {
        slot.status = Status::Complete;
        return {};
    }
    slot.status = Status::Running;
    slot.previous = active_;
    active_ = id;
    return {id, slot.cctor};
}

InitCall StaticState::begin(std::uint32_t type_id, StaticTrigger trigger) {
    check_live();
    const TypeSlot& slot = type(type_id);
    // Never bypass a module failure, even if its initializer reentered this
    // type and completed the type initializer before the module failed.
    if (slot.module != 0) {
        const InitCall call = enter(slot.module);
        if (call.method != 0) {
            return call;
        }
    }
    if (trigger == StaticTrigger::Method && slot.before_field_init) {
        return {};
    }
    return enter(type_id);
}

StaticState::TypeSlot& StaticState::pop(std::uint32_t owner) {
    check_live();
    if (owner == 0 || owner != active_) {
        throw Failure{Error::WrongState, "Initializer frame is not current"};
    }
    TypeSlot& slot = types_[owner - 1];
    active_ = slot.previous;
    slot.previous = 0;
    return slot;
}

void StaticState::complete(std::uint32_t owner) {
    pop(owner).status = Status::Complete;
}

void StaticState::fail(std::uint32_t owner, Failure failure, gc::ObjectRef exception) {
    if ((exception.address == 0) != (exception.generation == 0)) {
        throw Failure{Error::InternalError, "Invalid initializer exception reference"};
    }
    TypeSlot& slot = pop(owner);
    if (failure.code != Error::ManagedException) {
        abort(failure);
        return;
    }
    slot.failure = failure;
    slot.exception = exception;
    slot.status = Status::Failed;
}

gc::ObjectRef StaticState::failure_root(std::uint32_t type_id) const {
    check_live();
    const TypeSlot& slot = type(type_id);
    if (slot.module != 0 && type(slot.module).status == Status::Failed) {
        return type(slot.module).exception;
    }
    return slot.exception;
}

void StaticState::abort(Failure failure) {
    check_owner();
    if (!aborted_) {
        aborted_ = failure;
    }
}

const StaticState::FieldSlot& StaticState::check_field(std::uint32_t type_id, std::uint32_t field_id,
                                                       bool is_reference) const {
    check_live();
    const TypeSlot& slot = type(type_id);
    if (field_id == 0 || field_id > fields_.size() || fields_[field_id - 1].owner != type_id) {
        throw Failure{Error::WrongState, "Static field is missing or belongs to another type"};
    }
    if (fields_[field_id - 1].is_reference != is_reference) {
        throw Failure{Error::InternalError, "Incorrect static field access kind"};
    }
    const auto require_ready = [](const TypeSlot& entry) {
        if (entry.status == Status::Failed) {
            throw entry.failure;
        }
        if (entry.status != Status::Running && entry.status != Status::Complete) {
            throw Failure{Error::WrongState, "Static access before initialization check"};
        }
    };
    if (slot.module != 0) {
        require_ready(type(slot.module));
    }
    require_ready(slot);
    return fields_[field_id - 1];
}

std::uint32_t StaticState::load(std::uint32_t type_id, std::uint32_t field_id) const {
    return static_cast<std::uint32_t>(load_bits(type_id, field_id));
}

void StaticState::store(std::uint32_t type_id, std::uint32_t field_id, std::uint32_t bits) {
    store_bits(type_id, field_id, bits);
}

std::uint64_t StaticState::load_bits(std::uint32_t type_id, std::uint32_t field_id) const {
    const auto& field = check_field(type_id, field_id, false);
    const auto& slot = (field.thread_static ? thread_values_ : domain_values_)[field.index];
    return slot.storage ? slot.storage->load_bits() : slot.bits;
}

void StaticState::store_bits(std::uint32_t type_id, std::uint32_t field_id, std::uint64_t bits) {
    const auto& field = check_field(type_id, field_id, false);
    auto& slot = (field.thread_static ? thread_values_ : domain_values_)[field.index];
    if (slot.storage) {
        slot.storage->store_bits(bits);
    } else {
        slot.bits = bits;
    }
}

gc::ObjectRef StaticState::load_reference(std::uint32_t type_id, std::uint32_t field_id) const {
    const auto& field = check_field(type_id, field_id, true);
    const auto& slot = (field.thread_static ? thread_values_ : domain_values_)[field.index];
    return slot.storage ? slot.storage->load_reference() : slot.reference;
}

void StaticState::store_reference(std::uint32_t type_id, std::uint32_t field_id, gc::ObjectRef value) {
    const auto& field = check_field(type_id, field_id, true);
    if (field.immutable_null) {
        throw Failure{Error::Unsupported, "Cannot write a static field proven immutable null"};
    }
    if ((value.address == 0) != (value.generation == 0)) {
        throw Failure{Error::InternalError, "Invalid static reference"};
    }
    auto& slot = (field.thread_static ? thread_values_ : domain_values_)[field.index];
    if (slot.storage) {
        slot.storage->store_reference(value);
    } else {
        slot.reference = value;
    }
}

bool StaticState::has_storage(std::uint32_t type_id, std::uint32_t field_id, bool reference) const {
    const auto& field = check_field(type_id, field_id, reference);
    if (field.thread_static || field.immutable_null) {
        throw Failure{Error::Unsupported, "Static field has no addressable domain storage"};
    }
    return domain_values_[field.index].storage.has_value();
}

ManagedAccess StaticState::storage(ManagedHeap& heap, std::uint32_t type_id, std::uint32_t field_id,
                                   std::uint32_t array_type, bool reference, bool aggregate) {
    const auto& field = check_field(type_id, field_id, reference);
    const auto& definition = heap.instances().field(field_id);
    const auto& array = heap.instances().type(array_type);
    if (field.thread_static || field.immutable_null || definition.owner != type_id ||
        !(definition.flags & 0x10) || array.element != 0x1d || array.arguments.size() != 1 ||
        array.arguments[0] != definition.value) {
        throw Failure{Error::Unsupported, "Invalid static storage identity"};
    }
    auto& slot = domain_values_[field.index];
    const auto& layout = heap.layouts().storage(definition.value);
    if (reference != (layout.kind() == types::StorageKind::Reference) ||
        aggregate != (layout.kind() == types::StorageKind::Value) ||
        (!reference && !aggregate && layout.size_bytes() > sizeof(slot.bits)) ||
        layout.size_bytes() > ManagedAccess::max_batch_bytes) {
        throw Failure{Error::Unsupported, "Invalid addressable static storage"};
    }
    if (slot.storage) {
        if (heap.type_id(slot.storage->owner()) != array_type) {
            throw Failure{Error::InternalError, "Static storage changed type"};
        }
        return *slot.storage;
    }

    // The existing inline slot remains authoritative through every fallible
    // allocation. No poll, callback or managed execution during migration.
    // Backing 1-element storage cells are internal and must not pollute known receivers.
    const auto owner = heap.allocate(array_type, 1, false);
    const auto cell = ManagedAccess::elements(heap.heap(), owner, 0, 1);
    if (reference) {
        cell.store_reference(slot.reference);
    } else if (!aggregate) {
        cell.store_bits(slot.bits);
    }
    slot.storage = cell;
    slot.reference = {};
    slot.bits = 0;
    return cell;
}

std::uint64_t StaticState::retained_bytes() const {
    check_owner();
    return static_cast<std::uint64_t>(types_.capacity()) * sizeof(TypeSlot) +
           static_cast<std::uint64_t>(fields_.capacity()) * sizeof(FieldSlot) +
           static_cast<std::uint64_t>(thread_values_.capacity() + parked_values_.capacity()) * sizeof(Value) +
           static_cast<std::uint64_t>(domain_values_.capacity()) * sizeof(Value);
}

}  // namespace novaclr::vm
