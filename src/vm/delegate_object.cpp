#include "delegate_object.h"

#include <cstring>

namespace novaclr::vm {
namespace {

// The first slot distinguishes a bound target from the two Invoke
// adapters. All identities belong to the heap's instantiation table.
constexpr std::uint32_t open_tag = 0x40000000u;
constexpr std::uint32_t multicast_tag = 0x80000000u;

std::uint32_t entry_word(types::MethodId method, std::uint32_t tag = 0) {
    if (!method || method >= open_tag) {
        throw Failure{Error::LimitExceeded, "Method ID exceeds delegate representation"};
    }
    return tag | method;
}

types::MethodId method_id(const gc::PreciseHeap& heap, gc::ObjectRef object, std::uint32_t offset) {
    // The native-int field contains an opaque scope-local ID, never an
    // address. Widened slots are zero-filled and must stay canonical.
    const auto data = heap.data(object);
    const auto width = heap.layout(object).target().pointer_bytes;
    if (width > sizeof(std::uint64_t) || offset > data.size || width > data.size - offset) {
        throw Failure{Error::InternalError, "Invalid method ID slot"};
    }
    std::uint64_t id = 0;
    std::memcpy(&id, data.data + offset, width);
    if (id > UINT32_MAX) {
        throw Failure{Error::BadImage, "Noncanonical delegate target ID"};
    }
    return static_cast<types::MethodId>(id);
}

}  // namespace

const types::DelegateLayout& ManagedHeap::delegate_layout(types::TypeId owner) {
    const auto found = delegates_.find(owner);
    if (found != delegates_.end()) {
        return found->second;
    }
    const auto layout = types::delegate_layout(instances_, layouts_, owner);
    return delegates_.emplace(owner, layout).first->second;
}

void initialize_delegate(ManagedHeap& heap, gc::ObjectRef object, gc::ObjectRef receiver,
                         types::MethodId target) {
    const auto& layout = heap.delegate_layout(heap.type_id(object));
    const auto actual = receiver == gc::ObjectRef{} ? 0 : heap.type_id(receiver);
    const auto kind = types::delegate_binding(heap.instances(), layout.shape, target, actual, false);
    const bool open = kind == types::DelegateBinding::OpenStatic || kind == types::DelegateBinding::OpenInstance;
    const auto identity = entry_word(target);
    const auto primary = open ? entry_word(layout.shape.invoke, open_tag) : identity;
    auto& memory = heap.heap();
    if (method_id(memory, object, layout.method_offset) || method_id(memory, object, layout.count_offset) ||
        method_id(memory, object, layout.auxiliary_offset) ||
        memory.read_reference(object, layout.list_offset) != gc::ObjectRef{} ||
        memory.read_reference(object, layout.receiver_offset) != gc::ObjectRef{}) {
        throw Failure{Error::WrongState, "Delegate is already initialized"};
    }
    // Grow the conservative per-scope index before changing managed storage.
    // Collection never requires walking or keeping the delegate objects here.
    auto& known = heap.delegate_targets_[layout.shape.owner];
    if (!known.count(target)) {
        if (heap.delegate_pairs_ == 65536) {
            throw Failure{Error::LimitExceeded, "Delegate target index is full"};
        }
        known.insert(target);
        ++heap.delegate_pairs_;
    }
    memory.write_reference(object, layout.receiver_offset, open ? object : receiver);
    if (open) memory.write_bytes(object, layout.auxiliary_offset, &identity, sizeof(identity));
    memory.write_bytes(object, layout.method_offset, &primary, sizeof(primary));
}

BoundDelegate read_delegate(ManagedHeap& heap, gc::ObjectRef object, types::TypeId expected) {
    if (heap.type_id(object) != expected) {
        throw Failure{Error::Unsupported, "Delegate invocation requires exact closed identity"};
    }
    const auto& layout = heap.delegate_layout(expected);
    const auto& memory = heap.heap();
    const auto primary = method_id(memory, object, layout.method_offset);
    const auto auxiliary = method_id(memory, object, layout.auxiliary_offset);
    if (!primary) {
        throw Failure{Error::WrongState, "Uninitialized delegate"};
    }
    const bool open = auxiliary != 0;
    if ((open && (primary != entry_word(layout.shape.invoke, open_tag) || auxiliary >= open_tag)) ||
        (!open && primary >= open_tag)) {
        throw Failure{Error::BadImage, "Invalid delegate call adapter"};
    }
    const auto target = open ? auxiliary : primary;
    const auto known = heap.delegate_targets().find(expected);
    if (known == heap.delegate_targets().end() || !known->second.count(target)) {
        throw Failure{Error::BadImage, "Delegate target was never bound"};
    }
    const auto stored = memory.read_reference(object, layout.receiver_offset);
    if (open && !(stored == object)) throw Failure{Error::BadImage, "Missing open delegate anchor"};
    const auto receiver = open ? gc::ObjectRef{} : stored;
    if (memory.read_reference(object, layout.list_offset).address ||
        method_id(memory, object, layout.count_offset)) {
        throw Failure{Error::BadImage, "Inconsistent delegate payload"};
    }
    const auto type = receiver.address ? heap.type_id(receiver) : 0;
    const auto kind = types::delegate_binding(heap.instances(), layout.shape, target, type, false);
    if (open != (kind == types::DelegateBinding::OpenStatic || kind == types::DelegateBinding::OpenInstance)) {
        throw Failure{Error::BadImage, "Wrong delegate binding mode"};
    }
    return {receiver, target, kind};
}

namespace {

std::uint32_t stride(ManagedHeap& heap, gc::ObjectRef list, std::uint32_t count) {
    if (!list.address || count < 2) throw Failure{Error::BadImage, "Invalid delegate list"};
    const auto& array = heap.instances().type(heap.type_id(list));
    if (array.element != 0x1d || array.arguments.size() != 1 ||
        array.arguments.front() != heap.instances().primitive(0x1c) || count > heap.heap().length(list)) {
        throw Failure{Error::BadImage, "Expected a bounded delegate object array"};
    }
    const auto width = heap.heap().layout(list).target().pointer_bytes;
    // One native word for the array length precedes the first reference.
    if (!width || count >= UINT32_MAX / width || heap.heap().layout(list).size_bytes() != width) {
        throw Failure{Error::BadImage, "Invalid delegate array layout"};
    }
    return width;
}

}  // namespace

void initialize_multicast(ManagedHeap& heap, gc::ObjectRef object, gc::ObjectRef list,
                          std::uint32_t count) {
    const auto expected = heap.type_id(object);
    const auto& layout = heap.delegate_layout(expected);
    auto& memory = heap.heap();
    if (method_id(memory, object, layout.method_offset) || method_id(memory, object, layout.count_offset) ||
        method_id(memory, object, layout.auxiliary_offset) ||
        memory.read_reference(object, layout.list_offset).address ||
        memory.read_reference(object, layout.receiver_offset).address) {
        throw Failure{Error::WrongState, "Delegate is already initialized"};
    }
    const auto width = stride(heap, list, count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto item = memory.read_reference(list, (i + 1) * width);
        if (!item.address || item == object) throw Failure{Error::BadImage, "Invalid delegate element"};
        read_delegate(heap, item, expected);
    }
    const auto primary = entry_word(layout.shape.invoke, multicast_tag);
    memory.write_bytes(object, layout.method_offset, &primary, sizeof(primary));
    memory.write_bytes(object, layout.auxiliary_offset, &layout.shape.invoke, sizeof(layout.shape.invoke));
    memory.write_reference(object, layout.receiver_offset, object);
    memory.write_reference(object, layout.list_offset, list);
    memory.write_bytes(object, layout.count_offset, &count, sizeof(count));
}

std::uint32_t delegate_count(ManagedHeap& heap, gc::ObjectRef object, types::TypeId expected) {
    if (heap.type_id(object) != expected) {
        throw Failure{Error::Unsupported, "Delegate invocation requires exact closed identity"};
    }
    const auto& layout = heap.delegate_layout(expected);
    const auto& memory = heap.heap();
    const auto list = memory.read_reference(object, layout.list_offset);
    const auto count = method_id(memory, object, layout.count_offset);
    const auto method = method_id(memory, object, layout.method_offset);
    if (!list.address && !count) {
        if (!method) throw Failure{Error::WrongState, "Uninitialized delegate"};
        return 1;
    }
    if (method != entry_word(layout.shape.invoke, multicast_tag) ||
        method_id(memory, object, layout.auxiliary_offset) != layout.shape.invoke ||
        !(memory.read_reference(object, layout.receiver_offset) == object)) {
        throw Failure{Error::BadImage, "Invalid multicast identity"};
    }
    stride(heap, list, count);
    return count;
}

DelegateEntries delegate_entries(ManagedHeap& heap, gc::ObjectRef source) {
    const auto owner = heap.type_id(source);
    if (delegate_count(heap, source, owner) == 1) read_delegate(heap, source, owner);
    const auto method = heap.delegate_layout(owner).shape.invoke;
    return {entry_word(method, multicast_tag), method};
}

gc::ObjectRef allocate_delegate_like(ManagedHeap& heap, gc::ObjectRef source) {
    (void)delegate_entries(heap, source);
    return heap.allocate(heap.type_id(source));
}

BoundDelegate delegate_at(ManagedHeap& heap, gc::ObjectRef object, types::TypeId expected,
                          std::uint32_t index) {
    const auto count = delegate_count(heap, object, expected);
    if (index >= count) throw Failure{Error::BadImage, "Invalid delegate list position"};
    if (count == 1) return read_delegate(heap, object, expected);
    const auto& memory = heap.heap();
    const auto list = memory.read_reference(object, heap.delegate_layout(expected).list_offset);
    const auto item = memory.read_reference(list, (index + 1) * memory.layout(list).target().pointer_bytes);
    if (!item.address || item == object) throw Failure{Error::BadImage, "Invalid delegate element"};
    return read_delegate(heap, item, expected);
}

}  // namespace novaclr::vm
