#include "managed_values.h"

#include "base/kernel.h"
#include "types/layout_table.h"
#include "resource_windows.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <utility>

namespace novaclr::vm {
namespace {

// An execution slot is always 64 bits, but embedded object references and
// borrowed addresses use the target pointer width, including on wasm32.
constexpr std::uint32_t word = sizeof(std::uintptr_t);
static_assert(sizeof(Slot) >= word && (word == 4 || word == 8), "unsupported managed pointer width");
using types::StorageKind;
using types::ManagedLayout;
using gc::ObjectRef;

void require(bool condition) {
    if (!condition) {
        throw Failure{Error::InternalError, "inconsistent managed slot metadata"};
    }
}

void require_range(std::uint32_t offset, std::uint32_t width, std::uint32_t size) {
    if (offset > size || width > size - offset) {
        throw Failure{Error::BadArgument, "managed slot range exceeded"};
    }
}

void require_numeric(std::uint32_t size) {
    if (size != 1 && size != 2 && size != 4 && size != 8) {
        throw Failure{Error::BadArgument, "invalid scalar storage width"};
    }
}

void require_native_layout(const ManagedLayout& layout) {
    if (layout.target().pointer_bytes != word || layout.target().align64_bytes != 8) {
        throw Failure{Error::Unsupported, "frame storage requires a native managed layout"};
    }
}

std::uint32_t piece_width(std::uint32_t position, std::uint32_t remaining, bool reverse) {
    const auto boundary = reverse ? (position - 1) % word + 1 : word - position % word;
    const auto span = std::min(remaining, boundary);
    return span >= 8 ? 8u : span >= 4 ? 4u : span >= 2 ? 2u : 1u;
}

}  // namespace

ManagedValues::ManagedValues(CallStack& stack, gc::PreciseHeap& heap, std::uint32_t value_limit)
    : stack_(stack), heap_(heap), value_limit_(value_limit) {}

std::uint32_t ManagedValues::top() const {
    require(!frames_.empty() && frames_.size() == stack_.depth());
    return stack_.depth() - 1;
}

const ManagedValues::Cell& ManagedValues::cell(std::uint32_t frame, std::uint32_t slot) const {
    require(frame < frames_.size() && slot < frames_[frame].cells.size());
    return frames_[frame].cells[slot];
}

ManagedValues::Cell& ManagedValues::cell(std::uint32_t frame, std::uint32_t slot) {
    return const_cast<Cell&>(std::as_const(*this).cell(frame, slot));
}

ManagedValues::Cell& ManagedValues::address_cell(std::uint32_t frame, std::uint32_t slot) {
    require(frame < frames_.size());
    auto& owner = frames_[frame];
    if (slot < owner.cells.size()) {
        return owner.cells[slot];
    }
    const auto index = slot - owner.cells.size();
    require(index < owner.blocks.size());
    return owner.blocks[index]->storage;
}

ManagedValues::LocalBlock::LocalBlock(std::uint32_t size)
    : layout(ManagedLayout::sized_block({word, 8}, std::max(1u, size))) {
    storage.layout = &layout;
    storage.bytes.resize(size);
}

ManagedAddress ManagedValues::allocate_local(std::uint64_t bytes, std::uint32_t max_live_bytes) {
    const auto frame = top();
    auto& owner = frames_[frame];
    // A stream of tiny or empty allocations must still consume a finite
    // budget. Charge its descriptors separately from the payload limit.
    constexpr auto overhead = sizeof(LocalBlock) + 2 * sizeof(std::unique_ptr<LocalBlock>);
    if (local_bytes_ > max_live_bytes || bytes > max_live_bytes - local_bytes_ ||
        bytes > UINT32_MAX - overhead || owner.blocks.size() >= no_slot - owner.cells.size()) {
        throw Failure{Error::LimitExceeded, "frame local allocation limit"};
    }
    const auto size = static_cast<std::uint32_t>(bytes);
    const auto charge = static_cast<std::uint32_t>(bytes + overhead);
    check_room(charge, 0);
    const auto slot = static_cast<std::uint32_t>(owner.cells.size() + owner.blocks.size());
    auto block = std::make_unique<LocalBlock>(size);
    block->storage.position_epoch = owner.epoch;
    owner.blocks.push_back(std::move(block));
    owner.local_charge += charge;
    owner.local_bytes += size;
    value_bytes_ += charge;
    local_bytes_ += size;
    auto address = ManagedAddress(*this, frame, slot, owner.epoch, owner.blocks.back()->layout);
    // The empty range has a null position and no accessible backing byte.
    address.size_ = size;
    return address;
}

void ManagedValues::push() {
    require(stack_.depth() == frames_.size() + 1);
    if (epoch_ == UINT64_MAX) {
        throw Failure{Error::LimitExceeded, "managed frame generation exhausted"};
    }
    frames_.push_back({std::vector<Cell>(stack_.top().spec.slot_count), ++epoch_});
}

void ManagedValues::check_room(std::uint32_t added, std::uint32_t removed) const {
    require(removed <= value_bytes_);
    if (added > value_limit_ - (value_bytes_ - removed)) {
        throw Failure{Error::LimitExceeded, "managed frame value budget exhausted"};
    }
}

void ManagedValues::install(std::uint32_t frame, std::uint32_t slot, Cell value, Slot bits) {
    auto& old = cell(frame, slot);
    const auto before = static_cast<std::uint32_t>(old.bytes.size());
    const auto after = static_cast<std::uint32_t>(value.bytes.size());
    check_room(after, before);
    if (old.layout == value.layout && old.is_reference == value.is_reference && !old.address && !value.address &&
        !old.resource && !value.resource) {
        value.position_epoch = old.position_epoch;
        require(old.borrows.size() == value.borrows.size());
        for (std::size_t i = 0; i < value.borrows.size(); ++i) {
            require(old.borrows[i].offset == value.borrows[i].offset);
        }
    } else {
        value.position_epoch = 0;
    }
    if (value.argument_epoch) {
        const auto origin = canonical(frame, slot);
        const auto end = frames_.begin() + origin + 1;
        if (std::none_of(frames_.begin(), end, [&](const auto& owner) {
                return owner.epoch == value.argument_epoch && owner.argument_start != no_slot;
            })) {
            throw Failure{Error::Unsupported, "variable argument handle escaped its frame"};
        }
    }
    for (const auto& borrow : value.borrows) {
        if (borrow.address) {
            borrow.address->validate_transport();
            const auto origin = canonical(frame, slot);
            if ((borrow.address->scoped() && borrow.address->frame_ > origin) ||
                (!borrow.address->heap_ && borrow.address->frame_ == origin && borrow.address->slot_ == slot)) {
                throw Failure{Error::Unsupported, "embedded local address escapes its frame"};
            }
        }
    }
    if (value.resource) {
        require(!value.address && !value.layout && !value.is_reference);
        if (!value.resource->belongs_to(heap_)) {
            throw Failure{Error::StaleHandle, "expired or foreign resource argument"};
        }
        if (bits != 1) {
            throw Failure{Error::Unsupported, "resource presence bit changed"};
        }
        // The presence bit is never a root. A borrowed field instead
        // publishes its exact owner. Unbound image windows have none.
        value.reference = value.resource->frame_owner(heap_);
        stack_.set_owner(frame, slot, value.reference.address, value.reference.generation);
    } else if (value.address) {
        value.address->validate_transport();
        const auto origin = canonical(frame, slot);
        if ((value.address->scoped() && value.address->frame_ > origin) ||
            (!value.address->heap_ && origin == value.address->frame_ && slot == value.address->slot_)) {
            throw Failure{Error::Unsupported, "local address escapes its storage"};
        }
        bits = value.address->storage_bits();
        value.reference = value.address->owner();
        stack_.set_owner(frame, slot, value.reference.address, value.reference.generation);
    } else if (value.is_reference) {
        const auto ref = value.reference;
        if (ref != ObjectRef{} && !heap_.alive(ref)) {
            throw Failure{Error::StaleHandle, "unrooted reference assigned to frame"};
        }
        stack_.set_reference(frame, slot, ref.address, ref.generation);
        bits = ref.address;
    } else {
        stack_.clear_root(frame, slot);
    }
    // Existing local aliases keep the same physical address after stloc.
    if (value.layout && old.layout == value.layout) {
        require(before == after);
        std::memcpy(old.bytes.data(), value.bytes.data(), after);
        old.borrows = std::move(value.borrows);
        old.typed_type = value.typed_type;
        old.argument_epoch = value.argument_epoch;
    } else {
        old = std::move(value);
    }
    value_bytes_ = value_bytes_ - before + after;
    stack_.at(frame).slots[slot] = bits;
}

void ManagedValues::assign(std::uint32_t dst_frame, std::uint32_t dst,
                           std::uint32_t src_frame, std::uint32_t src) {
    const auto& source = cell(src_frame, src);
    const auto& target = cell(dst_frame, dst);
    if (dst_frame != src_frame || src != dst) {
        check_room(static_cast<std::uint32_t>(source.bytes.size()),
                   static_cast<std::uint32_t>(target.bytes.size()));
        install(dst_frame, dst, source, stack_.at(src_frame).slots[src]);
    }
}

void ManagedValues::enter(std::uint32_t first_arg, std::uint32_t count) {
    require(!frames_.empty() && stack_.top().spec.argument_count == count);
    push();
    const auto target = top();
    require_range(first_arg, count, stack_.at(target - 1).spec.slot_count);
    for (std::uint32_t i = 0; i < count; ++i) {
        assign(target, i, target - 1, first_arg + i);
    }
}

void ManagedValues::enter_constructor(std::uint32_t receiver, std::uint32_t first_arg, std::uint32_t count) {
    require(!frames_.empty() && count != UINT32_MAX && stack_.top().spec.argument_count == count + 1);
    push();
    const auto target = top();
    require_range(first_arg, count, stack_.at(target - 1).spec.slot_count);
    assign(target, 0, target - 1, receiver);
    for (std::uint32_t i = 0; i < count; ++i) {
        assign(target, i + 1, target - 1, first_arg + i);
    }
}

void ManagedValues::discard() {
    const auto last = top();
    local_bytes_ -= frames_[last].local_bytes;
    value_bytes_ -= frames_[last].local_charge;
    for (const auto& value : frames_[last].cells) {
        value_bytes_ -= static_cast<std::uint32_t>(value.bytes.size());
    }
    frames_.pop_back();
}

void ManagedValues::returned(std::uint32_t from, std::uint32_t to, bool read_only_borrows) {
    const auto current = top();
    require(current > 0 && (from == no_slot) == (to == no_slot));
    if (from != no_slot) {
        const auto& source = cell(current, from);
        if (source.address) {
            source.address->require_ordinary();
        }
        // Check the full original grant, not just the current cursor.
        // A callee cannot hide a prefix behind an empty tail and then
        // have the caller walk back into the String length or terminator.
        if (source.address && source.address->heap_) {
            source.address->heap_->check_return();
        }
        for (const auto& borrow : source.borrows) {
            if (borrow.address) {
                borrow.address->require_ordinary();
            }
            if (borrow.address && borrow.address->heap_) {
                borrow.address->heap_->check_return();
            }
        }
    }
    if (from != no_slot && cell(current, from).typed_type) {
        // Only a live optional argument of the caller may back the trusted
        // ArgIterator.GetNextArg return. Never export a callee-local borrow.
        const auto& source = cell(current, from);
        const auto& borrow = source.borrows.at(0).address;
        const auto& caller = frames_[current - 1];
        const auto start = caller.cells.size() + caller.argument_start;
        if (!borrow || borrow->heap_ || borrow->frame_ != current - 1 ||
            caller.argument_start == no_slot || borrow->slot_ < start ||
            borrow->slot_ - start >= caller.argument_count) {
            throw Failure{Error::Unsupported, "typed reference escape across return"};
        }
    }
    if (from != no_slot && read_only_borrows) {
        // Narrow the returned copy only. An array or caller-owned local may
        // still have a separate, writable Span in the suspended activation.
        const auto& source = cell(current, from);
        if (!source.layout || source.borrows.empty()) {
            throw Failure{Error::Unsupported, "span return lacks borrow information"};
        }
        check_room(static_cast<std::uint32_t>(source.bytes.size()),
                   static_cast<std::uint32_t>(cell(current - 1, to).bytes.size()));
        auto result = source;
        for (auto& borrow : result.borrows) {
            if (borrow.address) {
                borrow.address = borrow.address->read_only();
            }
        }
        install(current - 1, to, std::move(result), stack_.at(current).slots[from]);
    } else if (from != no_slot) {
        assign(current - 1, to, current, from);
    }
    discard();
}

std::uint32_t ManagedValues::canonical(std::uint32_t frame, std::uint32_t slot) const {
    while (frames_[frame].filter_parent != no_slot && slot < frames_[frame].shared_count) {
        frame = frames_[frame].filter_parent;
    }
    return frame;
}

std::uint32_t ManagedValues::active(std::uint32_t frame, std::uint32_t slot) const {
    while (frames_[frame].filter_child != no_slot) {
        const auto child = frames_[frame].filter_child;
        if (slot >= frames_[child].shared_count) {
            break;
        }
        frame = child;
    }
    return frame;
}

// Only one authoritative copy is active. The filter owns the shared prefix
// until it finishes, while the suspended evaluation stack remains separate.
// Moving vector storage preserves aggregate field addresses. No stop occurs
// between moving the active contents and publishing the new root locations.
void ManagedValues::move_shared(std::uint32_t source, std::uint32_t target, std::uint32_t count) {
    for (std::uint32_t i = 0; i < count; ++i) {
        auto& value = cell(target, i);
        std::swap(value, cell(source, i));
        stack_.at(target).slots[i] = stack_.at(source).slots[i];
        if (value.is_reference) {
            stack_.set_reference(target, i, value.reference.address, value.reference.generation);
        } else if (value.reference.address) {
            stack_.set_owner(target, i, value.reference.address, value.reference.generation);
        } else {
            stack_.clear_root(target, i);
        }
        stack_.clear_root(source, i);
    }
}

void ManagedValues::filter(std::uint32_t frame_index, std::uint32_t shared_count) {
    require(frame_index < frames_.size() && shared_count <= frames_[frame_index].cells.size() &&
            shared_count <= stack_.top().spec.slot_count);
    const auto parent = active(frame_index, 0);
    require(frames_[parent].filter_child == no_slot &&
            (parent == frame_index || frames_[parent].shared_count == shared_count));
    push();
    const auto current = top();
    frames_[parent].filter_child = current;
    frames_[current].filter_parent = parent;
    frames_[current].shared_count = shared_count;
    move_shared(parent, current, shared_count);
}

void ManagedValues::finish_filter(std::uint32_t frame_index, std::uint32_t shared_count) {
    const auto current = top();
    const auto parent = frames_[current].filter_parent;
    require(frame_index < current && parent < current && frames_[current].shared_count == shared_count &&
            frames_[parent].filter_child == current && (frame_index == parent || active(frame_index, 0) == current));
    move_shared(current, parent, shared_count);
    frames_[parent].filter_child = no_slot;
    frames_[current].filter_parent = no_slot;
    discard();
}

void ManagedValues::copy(std::uint32_t to, std::uint32_t from) {
    assign(top(), to, top(), from);
}

void ManagedValues::clear_at(std::uint32_t frame, std::uint32_t slot) {
    auto& value = cell(frame, slot);
    // stop maps omit plain numeric locals even when a byref still points
    // there. Their storage remains valid for the entire activation.
    if (!value.layout && !value.is_reference && !value.address && !value.resource) {
        return;
    }
    value_bytes_ -= static_cast<std::uint32_t>(value.bytes.size());
    value = {};
    stack_.clear_root(frame, slot);
}

void ManagedValues::clear(std::uint32_t slot) {
    clear_at(top(), slot);
}

std::uint64_t ManagedValues::load_bits(std::uint32_t slot) const {
    const auto& value = cell(top(), slot);
    if (value.resource) {
        throw Failure{Error::Unsupported, "resource is not a numeric value"};
    }
    require(!value.is_reference && !value.layout && !value.address);
    return stack_.top().slots[slot];
}

void ManagedValues::set_bits(std::uint32_t slot, std::uint64_t bits) {
    install(top(), slot, {}, bits);
}

ObjectRef ManagedValues::reference(std::uint32_t slot) const {
    const auto& value = cell(top(), slot);
    if (value.resource) {
        throw Failure{Error::Unsupported, "resource is not a managed object"};
    }
    require(!value.layout && !value.address && stack_.top().slots[slot] == value.reference.address);
    return value.reference;
}

bool ManagedValues::is_null(std::uint32_t slot) const {
    const auto& value = cell(top(), slot);
    return !value.resource && !value.layout && !value.address && stack_.top().slots[slot] == 0;
}

void ManagedValues::set_resource(std::uint32_t slot, const ResourceWindow& window) {
    Cell next;
    next.resource = std::make_shared<const ResourceWindow>(window);
    install(top(), slot, std::move(next), 1);
}

bool ManagedValues::is_resource(std::uint32_t slot) const {
    return static_cast<bool>(cell(top(), slot).resource);
}

bool ManagedValues::call_chain(std::uint32_t caller_method, std::uint32_t caller_offset,
                               std::uint32_t method, std::uint32_t offset) const {
    const auto depth = stack_.depth();
    if (depth < 2 || depth != frames_.size()) {
        return false;
    }
    const auto& caller = stack_.at(depth - 2);
    const auto& current = stack_.at(depth - 1);
    return caller.spec.method == caller_method && caller.il_offset == caller_offset &&
           current.spec.method == method && current.il_offset == offset;
}

ResourceWindow ManagedValues::resource(std::uint32_t slot) const {
    const auto& value = cell(top(), slot);
    if (!value.resource || stack_.top().slots[slot] != 1) {
        throw Failure{Error::Unsupported, "expected a non-null resource capability"};
    }
    if (value.resource->frame_owner(heap_) != value.reference) {
        throw Failure{Error::StaleHandle, "mismatched resource frame owner"};
    }
    return *value.resource;
}

void ManagedValues::set_reference(std::uint32_t slot, ObjectRef value) {
    Cell next;
    next.reference = value;
    next.is_reference = true;
    install(top(), slot, std::move(next), value.address);
}

void ManagedValues::set_address(std::uint32_t slot, const ManagedAddress& address) {
    require(address.values_ == this);
    Cell next;
    next.address = address;
    install(top(), slot, std::move(next), 0);
}

void ManagedValues::set_address(std::uint32_t slot, ManagedAccess address) {
    set_address(slot, view(address));
}

ManagedValues::Cell& ManagedValues::local_cell(const ManagedAddress& address) {
    if (address.values_ != this || address.heap_ || address.image_.data || address.offset_ || !address.layout_) {
        throw Failure{Error::Unsupported, "expected a complete local in the active invocation"};
    }
    // A discarded local allocation may already have released its layout.
    // Validate the activation epoch before inspecting the descriptor.
    address.require_write();
    require(address.size_ == address.layout_->size_bytes());
    return cell(address.active_frame(), address.slot_);
}

void ManagedValues::write_typed(const ManagedAddress& output, const ManagedAddress& source,
                                std::uint32_t type) {
    auto& target = local_cell(output);
    if (!type || source.values_ != this || !source.writable_ || source.image_.data ||
        output.size_ != 2 * word || target.borrows.size() != 1 || target.borrows[0].offset ||
        (!source.heap_ && source.frame_ == output.frame_ && source.slot_ == output.slot_)) {
        throw Failure{Error::Unsupported, "invalid typed reference origin or destination"};
    }
    output.slice(0, word).store_address(source);
    output.slice(word, word).store_bits(type);
    target.typed_type = type;
}

std::uint32_t ManagedValues::typed_type(std::uint32_t slot, const types::StackLayout& layout) const {
    const auto& value = cell(top(), slot);
    if (value.layout != &layout.layout || value.bytes.size() != 2 * word ||
        value.borrows.size() != 1 || value.borrows[0].offset) {
        throw Failure{Error::Unsupported, "invalid typed reference layout"};
    }
    std::uintptr_t type = 0;
    std::memcpy(&type, value.bytes.data() + word, word);
    const auto& borrow = value.borrows[0].address;
    if (!type && !borrow) {
        return 0;
    }
    if (!borrow || borrow->values_ != this || type != value.typed_type || !type) {
        throw Failure{Error::Unsupported, "invalid typed reference payload"};
    }
    borrow->validate();
    return value.typed_type;
}

ManagedAddress ManagedValues::typed_address(std::uint32_t slot, const types::StackLayout& layout) const {
    if (!typed_type(slot, layout)) {
        throw Failure{Error::Unsupported, "empty typed reference"};
    }
    return *cell(top(), slot).borrows[0].address;
}

void ManagedValues::capture_arguments(std::uint32_t first, std::uint32_t count) {
    const auto frame = top();
    require(frame && frames_[frame].argument_start == no_slot);
    require_range(first, count, stack_.at(frame - 1).spec.slot_count);
    auto& owner = frames_[frame];
    // Reuse the frame block directory and its allocation budget. Only I4
    // copies are admitted. No root can be hidden in these four-byte cells.
    owner.argument_start = static_cast<std::uint32_t>(owner.blocks.size());
    owner.argument_count = count;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto& input = cell(frame - 1, first + i);
        require(!input.is_reference && !input.layout && !input.address);
        const auto bits = stack_.at(frame - 1).slots[first + i];
        allocate_local(4, UINT32_MAX).store_bits(static_cast<std::uint32_t>(bits));
    }
}

void ManagedValues::argument_list(std::uint32_t output, const types::StackLayout& layout) {
    auto owner = top();
    while (frames_[owner].filter_parent != no_slot) {
        owner = frames_[owner].filter_parent;
    }
    const auto& frame = frames_[owner];
    if (frame.argument_start == no_slot || layout.layout.size_bytes() != word ||
        frame.epoch > UINTPTR_MAX) {
        throw Failure{Error::Unsupported, "missing active variable argument frame"};
    }
    set_value(output, layout);
    local(output, layout.layout).store_bits(frame.epoch);
    cell(top(), output).argument_epoch = frame.epoch;
}

void ManagedValues::iterator_init(const ManagedAddress& iterator, IteratorFields fields,
                                  std::uint64_t cookie) {
    auto& target = local_cell(iterator);
    const auto& frame = frames_[iterator.frame_];
    // Init is called by the authenticated instance constructor. Its argument
    // still carries the side metadata through ldarga and get_Value.
    if (!cookie || frame.epoch != cookie || frame.argument_start == no_slot ||
        cell(top(), 1).argument_epoch != cookie) {
        throw Failure{Error::Unsupported, "invalid or expired variable argument handle"};
    }
    iterator.slice(fields.cookie, word).store_bits(cookie);
    iterator.slice(fields.remaining, 4).store_bits(frame.argument_count);
    target.argument_epoch = cookie;
}

ManagedAddress ManagedValues::iterator_next(const ManagedAddress& iterator, IteratorFields fields,
                                            bool advance) {
    const auto& target = local_cell(iterator);
    auto& frame = frames_[iterator.frame_];
    const auto cookie = iterator.slice(fields.cookie, word).load_bits();
    const auto remaining = iterator.slice(fields.remaining, 4);
    const auto count = static_cast<std::uint32_t>(remaining.load_bits());
    if (!cookie || cookie != frame.epoch || cookie != target.argument_epoch ||
        frame.argument_start == no_slot || !count || count > frame.argument_count) {
        throw Failure{Error::Unsupported, "inactive or exhausted variable argument iterator"};
    }
    const auto index = frame.argument_start + (frame.argument_count - count);
    require(index < frame.blocks.size());
    const auto slot = static_cast<std::uint32_t>(frame.cells.size()) + index;
    ManagedAddress argument(*this, iterator.frame_, slot, frame.epoch, frame.blocks[index]->layout);
    argument.validate();
    if (advance) {
        remaining.store_bits(count - 1);
    }
    return argument;
}

ManagedAddress ManagedValues::view(ManagedAccess access) {
    if (!heap_.alive(access.owner())) {
        throw Failure{Error::StaleHandle, "invalid managed address owner"};
    }
    return ManagedAddress(*this, access);
}

ManagedAddress ManagedValues::address(std::uint32_t slot) const {
    const auto& item = cell(top(), slot);
    if (!item.address) {
        throw Failure{Error::Unsupported, "expected managed address"};
    }
    item.address->validate_transport();
    return *item.address;
}

ObjectRef ManagedValues::read_embedded(const Cell& value, std::uint32_t offset) const {
    std::uintptr_t bits;
    std::memcpy(&bits, value.bytes.data() + offset, sizeof(bits));
    return heap_.checked_ref(bits);
}

void ManagedValues::set_value(std::uint32_t slot, const ManagedLayout& layout) {
    require_native_layout(layout);
    require(layout.kind() == StorageKind::Value);
    check_room(layout.size_bytes(), static_cast<std::uint32_t>(cell(top(), slot).bytes.size()));
    Cell next;
    next.layout = &layout;
    next.bytes.resize(layout.size_bytes());
    install(top(), slot, std::move(next), 0);
}

void ManagedValues::load_value(std::uint32_t slot, const ManagedLayout& layout, const ManagedAddress& source) {
    load_value(slot, types::StackLayout{layout, {}}, source);
}

void ManagedValues::load_value(std::uint32_t slot, const types::StackLayout& value, const ManagedAddress& source) {
    const auto& layout = value.layout;
    require_native_layout(layout);
    require(source.values_ == this && layout.kind() == StorageKind::Value && source.size_ == layout.size_bytes());
    check_room(layout.size_bytes(), static_cast<std::uint32_t>(cell(top(), slot).bytes.size()));
    Cell next;
    next.layout = &layout;
    next.bytes.resize(layout.size_bytes());
    const auto& refs = layout.reference_offsets();
    std::size_t next_borrow = 0;
    for (std::uint32_t i = 0; i < source.size_;) {
        const auto width = piece_width(i, source.size_ - i, false);
        const auto piece = source.slice(i, width);
        if (next_borrow < value.borrow_offsets.size() && value.borrow_offsets[next_borrow] == i) {
            require(width == word && i % word == 0 && !std::binary_search(refs.begin(), refs.end(), i));
            const auto* borrow = piece.borrow_slot();
            if (!borrow) {
                throw Failure{Error::Unsupported, "value source lacks borrow information"};
            }
            next.borrows.push_back({i, *borrow});
            if (*borrow) {
                const auto bits = (*borrow)->storage_bits();
                std::memcpy(next.bytes.data() + i, &bits, sizeof(bits));
            }
            ++next_borrow;
        } else if (std::binary_search(refs.begin(), refs.end(), i)) {
            const auto ref = piece.load_reference();
            std::memcpy(next.bytes.data() + i, &ref.address, sizeof(ref.address));
        } else {
            const auto bits = piece.load_bits();
            std::memcpy(next.bytes.data() + i, &bits, width);
        }
        i += width;
    }
    require(next_borrow == value.borrow_offsets.size());
    install(top(), slot, std::move(next), 0);
}

void ManagedValues::load_nullable(std::uint32_t slot, const ManagedLayout& layout,
                                  const types::NullableLayout& shape, ObjectRef object) {
    if (!object.address) {
        require(object == ObjectRef{});
        set_value(slot, layout);
        return;
    }
    require_native_layout(layout);
    const auto& box = heap_.type(object);
    require(layout.kind() == StorageKind::Value && box.shape == gc::HeapShape::Box &&
            box.type_id == shape.underlying);
    const auto data = heap_.data(object);
    require_range(shape.value_offset, data.size, layout.size_bytes());
    require_range(shape.has_value_offset, 1, layout.size_bytes());
    require(shape.has_value_offset < shape.value_offset ||
            shape.has_value_offset >= shape.value_offset + data.size);
    require(data.size == box.layout.size_bytes() && data.size <= ManagedAccess::max_batch_bytes);
    const auto& refs = box.layout.reference_offsets();
    const auto& target_refs = layout.reference_offsets();
    require(refs.size() == target_refs.size());
    for (std::size_t i = 0; i < refs.size(); ++i) {
        require(target_refs[i] == shape.value_offset + refs[i]);
        heap_.read_reference(object, refs[i]);
    }
    // Only a stack cell is initialized here. Its root map is installed
    // together with the bytes, never published halfway through a copy.
    check_room(layout.size_bytes(), static_cast<std::uint32_t>(cell(top(), slot).bytes.size()));
    Cell next;
    next.layout = &layout;
    next.bytes.resize(layout.size_bytes());
    std::memcpy(next.bytes.data() + shape.value_offset, data.data, data.size);
    next.bytes[shape.has_value_offset] = 1;
    install(top(), slot, std::move(next), 0);
}

ManagedAddress ManagedValues::local(std::uint32_t slot, const ManagedLayout& layout) {
    const auto frame = top();
    auto& item = cell(frame, slot);
    if (item.resource) {
        throw Failure{Error::Unsupported, "cannot borrow raw storage of a resource capability"};
    }
    require_native_layout(layout);
    require(!item.address && layout.kind() != StorageKind::ObjectData);
    if (layout.kind() == StorageKind::Value) {
        if (!item.layout && !item.is_reference && stack_.top().slots[slot] == 0) {
            set_value(slot, layout);
        }
        require(item.layout == &layout);
    } else if (layout.kind() == StorageKind::Reference) {
        if (!item.is_reference && !item.layout && stack_.top().slots[slot] == 0) {
            set_reference(slot, {});
        }
        require(item.is_reference);
    } else {
        require(!item.layout && !item.is_reference);
    }
    if (!item.position_epoch) {
        if (epoch_ == UINT64_MAX) {
            throw Failure{Error::LimitExceeded, "managed local generation exhausted"};
        }
        item.position_epoch = ++epoch_;
    }
    const auto origin = canonical(frame, slot);
    return ManagedAddress(*this, origin, slot, frames_[origin].epoch, layout);
}

ManagedAddress ManagedValues::borrow(std::uint32_t slot, std::uint32_t offset, std::uint32_t width) {
    const auto& item = cell(top(), slot);
    if (item.address) {
        return item.address->slice(offset, width);
    }
    if (item.layout) {
        return local(slot, *item.layout).slice(offset, width);
    }
    const auto ref = reference(slot);
    if (ref == ObjectRef{}) {
        throw Failure{Error::ManagedException, "null managed receiver"};
    }
    return view(ManagedAccess::payload(heap_, ref).slice(offset, width));
}

ManagedAddress ManagedValues::image_data(Bytes bytes) {
    if (!bytes.data || !bytes.size) throw Failure{Error::BadArgument, "empty image borrow"};
    return ManagedAddress(*this, bytes);
}

ManagedAddress::ManagedAddress(ManagedValues& values) noexcept
    : values_(&values), frame_(no_slot), size_(0), writable_(false), null_(true) {}

ManagedAddress::ManagedAddress(ManagedValues& values, Bytes bytes)
    : values_(&values), image_(bytes), frame_(no_slot), size_(bytes.size), writable_(false) {}

ManagedAddress::ManagedAddress(ManagedValues& values, ManagedAccess access)
    : values_(&values), heap_(access), offset_(access.offset_bytes()), start_(offset_), size_(access.size_bytes()) {
    // Unlike a regular heap interior, a string write window can be lent only
    // to synchronous descendants of the authorized constructor activation.
    if (access.constructing_string()) {
        frame_ = values.top();
        epoch_ = values.frames_[frame_].epoch;
    }
}

ManagedAddress::ManagedAddress(ManagedValues& values, std::uint32_t frame, std::uint32_t slot,
                               std::uint64_t epoch, const ManagedLayout& layout)
    : values_(&values), frame_(frame), slot_(slot), epoch_(epoch),
      position_epoch_(values.address_cell(values.active(frame, slot), slot).position_epoch), layout_(&layout),
      size_(layout.size_bytes()) {}

ObjectRef ManagedAddress::owner() const noexcept {
    return heap_ ? heap_->owner() : ObjectRef{};
}

bool ManagedAddress::is_caller_local(std::uint32_t index) const {
    if (heap_ || image_.data || !layout_ || offset_ || start_) return false;
    validate();
    const auto depth = values_->stack_.depth();
    if (depth < 2 || values_->frames_.size() != depth || frame_ != depth - 2 ||
        active_frame() != frame_ || size_ != layout_->size_bytes()) {
        return false;
    }
    const auto& caller = values_->stack_.at(frame_).spec;
    return slot_ >= caller.argument_count && slot_ < caller.slot_count &&
           slot_ - caller.argument_count == index;
}

bool ManagedAddress::scoped() const noexcept {
    return !null_ && !image_.data && (!heap_ || heap_->constructing_string());
}

// Only checked copies of the byref value itself can represent null. Keep
// validate() strict for all projections, including zero-byte operations.
void ManagedAddress::validate_transport() const {
    if (!null_) {
        validate();
    }
}

std::uintptr_t ManagedAddress::storage_bits() const {
    return null_ ? 0 : position();
}

void ManagedAddress::validate() const {
    if (null_) {
        throw Failure{Error::Unsupported, "null managed address has no storage"};
    }
    if (image_.data) {
        require_range(offset_, size_, image_.size);
        return;
    }
    if (scoped() && (frame_ >= values_->frames_.size() || values_->frames_[frame_].epoch != epoch_)) {
        throw Failure{Error::StaleHandle, "expired frame borrow"};
    }
    if (heap_) {
        if (!values_->heap_.alive(owner())) {
            throw Failure{Error::StaleHandle, "expired heap borrow"};
        }
        return;
    }
    const auto& item = values_->address_cell(active_frame(), slot_);
    if (item.position_epoch != position_epoch_) {
        throw Failure{Error::StaleHandle, "expired local storage"};
    }
    require(!item.address && (item.is_reference == (layout_->kind() == StorageKind::Reference)));
    require(item.layout == (layout_->kind() == StorageKind::Value ? layout_ : nullptr));
}

void ManagedAddress::require_ordinary() const {
    if (zero_only_) {
        throw Failure{Error::Unsupported, "address permits only native-word zero stores"};
    }
}

void ManagedAddress::require_write() const {
    require_ordinary();
    validate();
    if (!writable_) {
        throw Failure{Error::Unsupported, "write through read-only slot"};
    }
}

void ManagedAddress::check_block_permission(bool writing) const {
    require_ordinary();
    validate();
    if (heap_ && (heap_->constructing_string() || heap_->clone_array_ || heap_->zero_padded_)) {
        throw Failure{Error::Unsupported, "special-purpose view excludes CIL block operations"};
    }
    if (writing) {
        require_write();
        if (heap_) {
            heap_->check_writable();
        }
    }
}

std::uint32_t ManagedAddress::active_frame() const {
    return values_->active(frame_, slot_);
}

std::uint8_t* ManagedAddress::local_data() const {
    const auto frame = active_frame();
    auto& item = values_->address_cell(frame, slot_);
    if (item.layout) {
        return item.bytes.empty() ? nullptr : item.bytes.data() + offset_;
    }
    auto* slot = values_->stack_.at(frame).slots + slot_;
    return reinterpret_cast<std::uint8_t*>(slot) + offset_;
}

std::uintptr_t ManagedAddress::position() const {
    validate();
    if (image_.data) return reinterpret_cast<std::uintptr_t>(image_.data + offset_);
    // Scalar slot identity remains that of the defining frame across filters.
    if (!heap_ && !values_->address_cell(active_frame(), slot_).layout) {
        return reinterpret_cast<std::uintptr_t>(values_->stack_.at(frame_).slots + slot_) + offset_;
    }
    const auto* pointer = heap_ ? values_->heap_.data(owner()).data + offset_ : local_data();
    return reinterpret_cast<std::uintptr_t>(pointer);
}

ManagedAddress ManagedAddress::slice(std::uint32_t offset, std::uint32_t size) const {
    validate();
    if (pending_zero_) {
        throw Failure{Error::Unsupported, "cannot slice an unbounded zero request"};
    }
    require_range(offset, size, size_);
    auto result = *this;
    if (heap_) {
        result.heap_ = heap_access().slice(offset, size);
    }
    result.offset_ += offset;
    result.start_ = result.offset_;
    result.size_ = size;
    return result;
}

ManagedAddress ManagedAddress::read_only() const noexcept {
    auto result = *this;
    result.writable_ = false;
    if (heap_) {
        result.heap_ = heap_->read_only();
    }
    return result;
}

ManagedAccess ManagedAddress::heap_access() const {
    return heap_->slice(offset_ - start_, size_);
}

ManagedAddress ManagedAddress::advance(std::int64_t delta_bytes) const {
    validate();
    if (pending_zero_) {
        throw Failure{Error::Unsupported, "cannot advance an unbounded zero request"};
    }
    if (delta_bytes < -static_cast<std::int64_t>(offset_ - start_) || delta_bytes > size_) {
        throw Failure{Error::BadArgument, "managed address outside authorized window"};
    }
    auto result = *this;
    result.offset_ = static_cast<std::uint32_t>(offset_ + delta_bytes);
    result.size_ = static_cast<std::uint32_t>(size_ - delta_bytes);
    return result;
}

bool ManagedAddress::reference_piece() const {
    if (image_.data) return false;
    validate();
    if (borrow_slot()) {
        throw Failure{Error::Unsupported, "numeric or reference access to byref field"};
    }
    if (size_ == 0) {
        return false;
    }
    bool overlaps;
    if (heap_) {
        if (heap_->zero_padded_) {
            if (values_->heap_.type(owner()).shape != gc::HeapShape::String ||
                values_->heap_.string_length(owner()) != 0 ||
                offset_ < 4u || offset_ > 8u || size_ > 8u - offset_) {
                throw Failure{Error::BadArgument, "invalid empty string terminated range"};
            }
            return false;
        }
        overlaps = values_->heap_.contains_reference(owner(), offset_, size_);
    } else {
        const auto& refs = layout_->reference_offsets();
        const auto it = std::lower_bound(refs.begin(), refs.end(), offset_ - offset_ % word);
        overlaps = it != refs.end() && *it < offset_ + size_;
    }
    if (overlaps && (offset_ % word != 0 || size_ != word)) {
        throw Failure{Error::Unsupported, "partial reference in managed slot"};
    }
    return overlaps;
}

ObjectRef ManagedAddress::load_reference() const {
    require_ordinary();
    if (!reference_piece()) {
        throw Failure{Error::Unsupported, "expected a managed reference"};
    }
    if (heap_) {
        return heap_access().load_reference();
    }
    const auto& item = values_->address_cell(active_frame(), slot_);
    return item.layout ? values_->read_embedded(item, offset_) : item.reference;
}

void ManagedAddress::store_reference(ObjectRef value) const {
    require_write();
    if (!reference_piece()) {
        throw Failure{Error::Unsupported, "expected a reference destination"};
    }
    if (heap_) {
        heap_access().store_reference(value);
        return;
    }
    if (value != ObjectRef{} && !values_->heap_.alive(value)) {
        throw Failure{Error::StaleHandle, "invalid local reference assignment"};
    }
    auto& item = values_->address_cell(active_frame(), slot_);
    if (item.layout) {
        std::memcpy(local_data(), &value.address, sizeof(value.address));
    } else {
        item.reference = value;
        values_->stack_.set_reference(active_frame(), slot_, value.address, value.generation);
    }
}

std::uint64_t ManagedAddress::load_bits() const {
    require_ordinary();
    if (heap_) {
        validate();
        return heap_access().load_bits();
    }
    require_numeric(size_);
    if (reference_piece()) {
        throw Failure{Error::Unsupported, "cannot reinterpret a managed reference"};
    }
    std::uint64_t bits = 0;
    validate();
    std::memcpy(&bits, image_.data ? image_.data + offset_ : local_data(), size_);
    return bits;
}

void ManagedAddress::store_bits(std::uint64_t bits) const {
    require_write();
    if (heap_) {
        heap_access().store_bits(bits);
        return;
    }
    require_numeric(size_);
    if (reference_piece()) {
        throw Failure{Error::Unsupported, "cannot overwrite a managed reference"};
    }
    std::memcpy(local_data(), &bits, size_);
}

void ManagedAddress::copy_from(const ManagedAddress& source) const {
    transfer(&source);
}

void ManagedAddress::clear() const {
    transfer(nullptr);
}

void ManagedAddress::transfer(const ManagedAddress* source) const {
    require_write();
    if (source) {
        source->require_ordinary();
        require(values_ == source->values_ && size_ == source->size_);
        source->validate();
        if (source->heap_ && source->heap_->constructing_string()) {
            throw Failure{Error::Unsupported, "unpublished string cannot be a transfer source"};
        }
    }
    if (heap_ && (!source || source->heap_)) {
        if (source) {
            heap_access().copy_from(source->heap_access());
        } else {
            heap_access().clear();
        }
        return;
    }
    if (size_ > ManagedAccess::max_batch_bytes) {
        throw Failure{Error::LimitExceeded, "managed slot transfer exceeds one batch"};
    }
    // Only the same local can overlap here. Heap-to-heap was handled above.
    const bool reverse = source && !heap_ && !source->heap_ && frame_ == source->frame_ &&
                         slot_ == source->slot_ && offset_ > source->offset_ &&
                         offset_ - source->offset_ < size_;
    // Check both projections before changing the first byte.
    for (unsigned pass = 0; pass < 2; ++pass) {
        for (std::uint32_t remaining = size_; remaining;) {
            const auto edge = reverse ? remaining : size_ - remaining;
            const auto width = piece_width(offset_ + edge, remaining, reverse);
            const auto i = reverse ? remaining - width : edge;
            const auto target = slice(i, width);
            if (auto* borrow = target.borrow_slot()) {
                const auto* input = source ? source->slice(i, width).borrow_slot() : nullptr;
                if (source && !input) {
                    throw Failure{Error::Unsupported, "missing borrow metadata in value copy"};
                }
                if (input && *input) {
                    const auto& address = **input;
                    address.validate_transport();
                    if (address.scoped() && address.frame_ > target.frame_) {
                        throw Failure{Error::Unsupported, "nested borrow escapes its frame"};
                    }
                    if (pass) {
                        target.store_address(address);
                    }
                } else if (pass) {
                    borrow->reset();
                    std::memset(target.local_data(), 0, word);
                }
                remaining -= width;
                continue;
            }
            const bool ref = target.reference_piece();
            if (pass == 0) {
                if (source && source->slice(i, width).reference_piece() != ref) {
                    throw Failure{Error::Unsupported, "inconsistent reference projections"};
                }
                // A reference held in a frame may still be private to a string
                // constructor. Reject before committing even the first field.
                if (heap_ && source && ref) {
                    const auto value = source->slice(i, width).load_reference();
                    if (value.address && values_->heap_.building_string(value)) {
                        throw Failure{Error::Unsupported, "cannot publish an unfinished string"};
                    }
                }
            } else if (ref) {
                target.store_reference(source ? source->slice(i, width).load_reference() : ObjectRef{});
            } else {
                target.store_bits(source ? source->slice(i, width).load_bits() : 0);
            }
            remaining -= width;
        }
    }
}

void ManagedValues::set_value(std::uint32_t slot, const types::StackLayout& value) {
    const auto& layout = value.layout;
    require_native_layout(layout);
    require(layout.kind() == StorageKind::Value);
    check_room(layout.size_bytes(), static_cast<std::uint32_t>(cell(top(), slot).bytes.size()));
    Cell next;
    next.layout = &layout;
    next.bytes.resize(layout.size_bytes());
    const auto& refs = layout.reference_offsets();
    for (const auto offset : value.borrow_offsets) {
        require_range(offset, word, layout.size_bytes());
        require(offset % word == 0 && !std::binary_search(refs.begin(), refs.end(), offset) &&
                (next.borrows.empty() || offset > next.borrows.back().offset));
        next.borrows.push_back({offset, std::nullopt});
    }
    install(top(), slot, std::move(next), 0);
}

std::optional<ManagedAddress>* ManagedAddress::borrow_slot() const {
    if (heap_ || image_.data || !size_) {
        return nullptr;
    }
    auto& borrows = values_->address_cell(active_frame(), slot_).borrows;
    const auto it = std::lower_bound(borrows.begin(), borrows.end(), offset_ - offset_ % word,
        [](const ManagedValues::Borrow& item, std::uint32_t offset) { return item.offset < offset; });
    if (it == borrows.end() || it->offset >= offset_ + size_) {
        return nullptr;
    }
    if (it->offset != offset_ || size_ != word) {
        throw Failure{Error::Unsupported, "partial access to a byref field"};
    }
    return &it->address;
}

ManagedAddress ManagedAddress::load_address() const {
    require_ordinary();
    validate();
    const auto* value = borrow_slot();
    if (!value || !*value) {
        throw Failure{Error::Unsupported, "missing address in a borrowed field"};
    }
    (*value)->validate_transport();
    return **value;
}

ManagedAddress ManagedAddress::load_address_or_null() const {
    require_ordinary();
    validate();
    const auto* value = borrow_slot();
    if (!value) {
        throw Failure{Error::Unsupported, "expected a complete managed byref field"};
    }
    if (*value) {
        (*value)->validate_transport();
        return **value;
    }
    // Only a typed load, after the verifier proved a defined value, can
    // read an initialized default field. Never synthesize a borrow from
    // missing metadata or nonzero bytes.
    std::uintptr_t bits;
    std::memcpy(&bits, local_data(), sizeof(bits));
    if (bits) {
        throw Failure{Error::Unsupported, "untracked byref field contents"};
    }
    return values_->null_address();
}

void ManagedAddress::store_address(const ManagedAddress& address) const {
    require_write();
    address.require_ordinary();
    address.validate_transport();
    auto* value = borrow_slot();
    if (!value || address.values_ != values_ || (address.scoped() && address.frame_ > frame_)) {
        throw Failure{Error::Unsupported, "address escapes its borrowing scope"};
    }
    const auto bits = address.storage_bits();
    *value = address;
    std::memcpy(local_data(), &bits, sizeof(bits));
}

bool ManagedAddress::same_root_distance(const ManagedAddress& target, std::int64_t& delta) const {
    require(values_ == target.values_);
    validate();
    target.validate();
    if (heap_) {
        if (!target.heap_ || owner() != target.owner()) {
            return false;
        }
        delta = static_cast<std::int64_t>(target.offset_) - static_cast<std::int64_t>(offset_);
        return true;
    }
    if (image_.data) {
        if (!target.image_.data) {
            return false;
        }
        if (image_.data == target.image_.data && image_.size == target.image_.size) {
            delta = static_cast<std::int64_t>(target.offset_) - static_cast<std::int64_t>(offset_);
            return true;
        }
        // Overlapping RVA slices (e.g. Roslyn suffix-shared static data in the
        // same sealed PE image) share one contiguous array object; disjoint
        // RVA fields or distinct images never subtract unrelated pointers.
        const std::less_equal<const std::uint8_t*> le{};
        const std::less<const std::uint8_t*> lt{};
        const auto* a0 = image_.data;
        const auto* a1 = a0 + image_.size;
        const auto* b0 = target.image_.data;
        const auto* b1 = b0 + target.image_.size;
        if (le(a0, b0) && lt(b0, a1)) {
            delta = static_cast<std::int64_t>(b0 - a0) +
                    static_cast<std::int64_t>(target.offset_) - static_cast<std::int64_t>(offset_);
            return true;
        }
        if (le(b0, a0) && lt(a0, b1)) {
            delta = -static_cast<std::int64_t>(a0 - b0) +
                    static_cast<std::int64_t>(target.offset_) - static_cast<std::int64_t>(offset_);
            return true;
        }
        return false;
    }
    if (target.heap_ || target.image_.data) {
        return false;
    }
    if (frame_ != target.frame_ || slot_ != target.slot_ ||
        epoch_ != target.epoch_ || position_epoch_ != target.position_epoch_) {
        return false;
    }
    delta = static_cast<std::int64_t>(target.offset_) - static_cast<std::int64_t>(offset_);
    return true;
}

std::uintptr_t ManagedAddress::byte_offset(const ManagedAddress& target) const {
    std::int64_t delta = 0;
    if (!same_root_distance(target, delta)) {
        return std::uintptr_t{1} << (sizeof(std::uintptr_t) * 8 - 1);
    }
    return static_cast<std::uintptr_t>(delta);
}

std::uint64_t ManagedAddress::byte_distance(const ManagedAddress& target) const {
    require_ordinary();
    target.require_ordinary();
    std::int64_t delta = 0;
    if (!same_root_distance(target, delta)) {
        return std::uint64_t{1} << 63;
    }
    return static_cast<std::uint64_t>(delta);
}

bool ManagedAddress::are_same(const ManagedAddress& target) const {
    std::int64_t delta = 0;
    return same_root_distance(target, delta) && delta == 0;
}

bool ManagedAddress::contains_reference() const {
    if (image_.data) return false;
    validate();
    if (!size_) {
        return false;
    }
    if (heap_) {
        if (heap_->zero_padded_) {
            if (values_->heap_.type(owner()).shape != gc::HeapShape::String ||
                values_->heap_.string_length(owner()) != 0 ||
                offset_ < 4u || offset_ > 8u || size_ > 8u - offset_) {
                throw Failure{Error::BadArgument, "invalid empty string terminated range"};
            }
            return false;
        }
        return values_->heap_.contains_reference(owner(), offset_, size_);
    }
    const auto first = offset_ - offset_ % word;
    const auto end = offset_ + size_;
    const auto& refs = layout_->reference_offsets();
    const auto ref = std::lower_bound(refs.begin(), refs.end(), first);
    if (ref != refs.end() && *ref < end) {
        return true;
    }
    const auto& borrows = values_->address_cell(active_frame(), slot_).borrows;
    const auto borrow = std::lower_bound(borrows.begin(), borrows.end(), first,
        [](const ManagedValues::Borrow& item, std::uint32_t offset) { return item.offset < offset; });
    return borrow != borrows.end() && borrow->offset < end;
}

bool ManagedAddress::contains_function() const {
    if (image_.data) return false;
    validate();
    if (!size_) {
        return false;
    }
    if (heap_) {
        if (heap_->zero_padded_) {
            return false;
        }
        return values_->heap_.contains_function(owner(), offset_, size_);
    }
    const auto first = offset_ - offset_ % word;
    const auto end = offset_ + size_;
    const auto& fns = layout_->function_offsets();
    const auto fn = std::lower_bound(fns.begin(), fns.end(), first);
    return fn != fns.end() && *fn < end;
}

bool ManagedAddress::is_exact_function_slot() const {
    if (image_.data || null_) return false;
    validate();
    if (size_ != word) {
        return false;
    }
    if (heap_) {
        return !heap_->zero_padded_ && values_->heap_.function_slot(owner(), offset_);
    }
    if (offset_ % word != 0) {
        return false;
    }
    const auto& fns = layout_->function_offsets();
    return std::binary_search(fns.begin(), fns.end(), offset_);
}

bool ManagedAddress::complete_function_slots() const {
    if (image_.data) return true;
    validate();
    if (!size_) {
        return true;
    }
    if (heap_) {
        return heap_->zero_padded_ ||
               values_->heap_.complete_function_slots(owner(), offset_, size_);
    }
    const auto& fns = layout_->function_offsets();
    if (fns.empty()) {
        return true;
    }
    const auto straddles = [&](std::uint32_t pos) {
        const auto it = std::lower_bound(fns.begin(), fns.end(), pos);
        return it != fns.begin() && (*(it - 1) + word > pos);
    };
    return !straddles(offset_) && !straddles(offset_ + size_);
}

bool ManagedAddress::same_typed_function_elements(const ManagedAddress& source,
                                                  std::uint32_t count) const {
    validate();
    source.validate();
    if (!heap_ || !source.heap_ || heap_->zero_padded_ || source.heap_->zero_padded_) {
        return false;
    }
    const auto dst_owner = owner();
    const auto src_owner = source.owner();
    const auto& dst_type = values_->heap_.type(dst_owner);
    const auto& src_type = values_->heap_.type(src_owner);
    if (dst_type.shape != gc::HeapShape::Array || !dst_type.type_id) {
        return false;
    }
    const auto stride = dst_type.layout.size_bytes();
    const auto prefix = gc::PreciseHeap::array_prefix(dst_type.layout);
    if (!stride || offset_ < prefix) {
        return false;
    }
    if (src_type.shape == gc::HeapShape::Box) {
        // Exact same-element-type Box -> aligned Array element unbox (CopyImplUnBoxEachElement).
        // LayoutTable interns one distinct ManagedLayout per closed TypeId, so pointer identity
        // proves exact nominal element-type equality without coupling VM values to InstantiationTable.
        if (!src_type.type_id || &dst_type.layout != &src_type.layout ||
            source.offset_ != 0u || count != stride ||
            ((offset_ - prefix) % stride) != 0u) {
            return false;
        }
        return count <= size_ && count <= source.size_ &&
               slice(0, count).complete_function_slots() &&
               source.slice(0, count).complete_function_slots();
    }
    if (src_type.shape != gc::HeapShape::Array || dst_type.type_id != src_type.type_id ||
        source.offset_ < prefix) {
        return false;
    }
    if ((offset_ - prefix) % stride != (source.offset_ - prefix) % stride) {
        return false;
    }
    return count <= size_ && count <= source.size_ &&
           slice(0, count).complete_function_slots() &&
           source.slice(0, count).complete_function_slots();
}

std::uint32_t ManagedAddress::alignment_bits() const {
    // position() validates the borrow before projecting its low bits.
    return static_cast<std::uint32_t>(position() & 63u);
}

}  // namespace novaclr::vm
