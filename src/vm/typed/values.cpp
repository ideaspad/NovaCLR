#include "vm/typed/values.h"
#include "vm/typed/imported_static_value.h"

#include "vm/typed/struct_field_borrow.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace novaclr::vm::typed {
namespace {

bool bound_span(Type type) {
    switch (type.kind) {
    case Kind::Span: case Kind::ReadOnlySpan:
    case Kind::ByteSpan: case Kind::ReadOnlyByteSpan:
    case Kind::CharSpan: case Kind::ReadOnlyCharSpan:
    case Kind::SingleSpan: case Kind::ReadOnlySingleSpan:
    case Kind::NumericSpan: case Kind::ReadOnlyNumericSpan:
    case Kind::ReadOnlyStringSpan: case Kind::ReadOnlyObjectSpan:
        return true;
    default:
        return false;
    }
}

bool bound_reference(ReferenceField field, Type type) {
    switch (field) {
    case ReferenceField::Object: return type.kind == Kind::Object && !type.token;
    case ReferenceField::String: return type.kind == Kind::String;
    case ReferenceField::Array: return type.kind == Kind::Array;
    case ReferenceField::ReferenceVector:
        return struct_field_borrow::reference_vector(type);
    case ReferenceField::Delegate: return type.kind == Kind::Delegate;
    case ReferenceField::WeakTarget: return type.kind == Kind::WeakTarget;
    case ReferenceField::Local:
        return type.token && (type.kind == Kind::Object || type.kind == Kind::Delegate);
    default: return false;
    }
}

}  // namespace

void ValuePool::charge(size_t bytes) {
    if (bytes > remaining_) {
        throw StorageError{7, "value pool budget exhausted"};
    }
    remaining_ -= bytes;
}

const ValueLayout& ValuePool::layout(uint32_t token) {
    const auto found = layouts_.find(token);
    if (found != layouts_.end()) {
        return found->second;
    }
    if (!plan_.image) {
        throw StorageError{3, "missing value pool image"};
    }
    try {
        auto built = imported_static_value::imported_value_type(plan_, token)
            ? imported_static_value::imported_layout(Module(*plan_.image), plan_, token)
            : (imported_static_value::projected({Kind::Struct, token})
                ? imported_static_value::layout(Module(*plan_.image), plan_, token)
                : imported_static_value::local_layout(*plan_.image, plan_, token));
        const auto& type = built.descriptor();
        if (!built.pool_storage()) {
            throw StorageError{5, "unsupported value pool layout"};
        }
        charge(512 + type.name.size() + type.assembly.size() +
               type.reference_offsets.size() * sizeof(uint32_t));
        for (const auto& field : type.fields) {
            charge(160 + field.name.size() + field.signature_hex.size());
        }
        return layouts_.emplace(token, std::move(built)).first->second;
    } catch (const metadata::ParseError& error) {
        throw StorageError{error.status, error.reason};
    }
}

uint32_t ValuePool::size_of(uint32_t type_token) {
    return static_cast<uint32_t>(layout(type_token).descriptor().size_bytes);
}

void ValuePool::validate(uint32_t type_token) {
    (void)layout(type_token);
}

const ValueLayout& ValuePool::layout_of(uint32_t type_token) {
    return layout(type_token);
}

uint32_t ValuePool::new_array(uint32_t type_token, int32_t length) {
    if (length < 0) {
        throw StorageError{6, "System.OverflowException"};
    }
    const auto& element = layout(type_token);
    if (element.byref_like()) {
        throw StorageError{3, "cannot create array of byref-like value type"};
    }
    if (!element.array_storage()) {
        throw StorageError{5, "unsupported value array element layout"};
    }
    // Each element occupies at least one byte. The 16 MiB pool budget also
    // bounds the reserved ID ranges, including the headers of empty arrays.
    const size_t stride = element.descriptor().size_bytes;
    const auto count = static_cast<uint32_t>(length);
    if (count > remaining_ / stride) {
        throw StorageError{7, "value array exceeds pool budget"};
    }
    const size_t bytes = count * stride;
    charge(192 + bytes);
    const auto page = static_cast<uint32_t>(pages_.size());
    pages_.emplace_back(bytes);
    arrays_.push_back({&element, page, next_element_, length});
    next_element_ += count;
    return array_tag + static_cast<uint32_t>(arrays_.size());
}

const ValuePool::Array& ValuePool::array(uint32_t id) const {
    if (!id) {
        throw StorageError{6, "System.NullReferenceException"};
    }
    if (id <= array_tag || id - array_tag > arrays_.size()) {
        throw StorageError{3, "invalid value array ID"};
    }
    return arrays_[id - array_tag - 1];
}

uint32_t ValuePool::clone_array(uint32_t id) {
    // new_array may move both tables. Array pages contain value bytes and
    // reference slots, so copying the page preserves referenced identities.
    const auto source = array(id);
    const auto result = new_array(source.layout->descriptor().token, source.length);
    const auto& bytes = pages_.at(source.page);
    std::copy(bytes.begin(), bytes.end(), pages_.at(array(result).page).begin());
    return result;
}

void ValuePool::copy_array(uint32_t source, int32_t start, uint32_t destination, int32_t target, int32_t count) {
    const auto& from = array(source);
    const auto& to = array(destination);
    if (start < 0 || target < 0 || count < 0 || start > from.length || count > from.length - start ||
        target > to.length || count > to.length - target || from.layout != to.layout) {
        throw StorageError{3, "invalid value array copy"};
    }
    if (!count) return;
    // new_array bounds both products by the pool budget. Move complete
    // elements including reference slots, preserving aliases on either page.
    const size_t stride = from.layout->descriptor().size_bytes;
    if (!from.layout->descriptor().reference_offsets.empty() && stride % sizeof(gc::RefSlot) == 0) {
        transfer_root_words(destination, stride * target, source, stride * start, stride * count);
        return;
    }
    std::memmove(pages_.at(to.page).data() + stride * target,
                 pages_.at(from.page).data() + stride * start, stride * count);
}

void ValuePool::clear_array(uint32_t id, int32_t index, int32_t count) {
    const auto& owner = array(id);
    if (index < 0 || count < 0 || index > owner.length || count > owner.length - index) {
        throw StorageError{6, "System.IndexOutOfRangeException"};
    }
    if (!count) return;
    // new_array checked length * stride against the page budget. Preserve
    // the page and all outstanding interior addresses while zeroing slots.
    const size_t stride = owner.layout->descriptor().size_bytes;
    if (!owner.layout->descriptor().reference_offsets.empty() && stride % sizeof(gc::RefSlot) == 0) {
        transfer_root_words(id, stride * index, 0, 0, stride * count);
        return;
    }
    std::memset(pages_.at(owner.page).data() + stride * index, 0, stride * count);
}

void ValuePool::transfer_root_words(uint32_t target, size_t to, uint32_t source, size_t from, size_t bytes) {
    // These pages hold typed root IDs (including strings, boxes and weak
    // handles), not Heap::RefArray cells. append_roots rescans the current
    // pages at each collection. Never pass encoded IDs to a heap field barrier.
    struct Region {
        const ValueLayout* layout;
        uint8_t* data;
        size_t size;
    };
    const auto region = [&](uint32_t id) -> Region {
        if (id > array_tag) {
            const auto& value = array(id);
            auto& page = pages_.at(value.page);
            return {value.layout, page.data(), page.size()};
        }
        // A box shares a page with unrelated records. Its extent ends at
        // the last byte of this payload, even for a split barrier batch.
        if (!std::binary_search(boxes_.begin(), boxes_.end(), id))
            throw StorageError{3, "invalid boxed root owner"};
        const auto* value = record(id).layout;
        return {value, data(id), value->descriptor().size_bytes};
    };
    const auto output = region(target);
    const auto& layout = output.layout->descriptor();
    const auto stride = layout.size_bytes;
    constexpr size_t word = sizeof(gc::RefSlot);
    if (!stride || stride % word || layout.reference_offsets.empty() || to % word || bytes % word ||
        to > output.size || bytes > output.size - to) {
        throw StorageError{3, "invalid value array root range"};
    }
    if (!source) {
        if (from || target <= array_tag) throw StorageError{3, "invalid zero source"};
        if (bytes) std::memset(output.data + to, 0, bytes);
        return;
    }
    const auto input = region(source);
    // A CoreLib batch may end inside a value. Equal layout and equal
    // intra-element offset preserve the complete GC slots in every batch.
    if (input.layout != output.layout || from % stride != to % stride ||
        from > input.size || bytes > input.size - from) {
        throw StorageError{3, "invalid value array root source"};
    }
    // No callbacks or safepoints inside a store. The next poll sees the same
    // owners and aliases, with all words of this batch already published.
    if (bytes) std::memmove(output.data + to, input.data + from, bytes);
}

int32_t ValuePool::array_length(uint32_t id) const {
    return array(id).length;
}

uint32_t ValuePool::array_element_type(uint32_t id) const {
    return array(id).layout->descriptor().token;
}

uint32_t ValuePool::element_address(uint32_t id, int32_t index) const {
    const auto& owner = array(id);
    if (index < 0 || index >= owner.length) {
        throw StorageError{6, "System.IndexOutOfRangeException"};
    }
    return owner.first + static_cast<uint32_t>(index);
}

ValuePool::Record ValuePool::record(uint32_t id) const {
    if (id > element_tag && id < next_element_) {
        // Empty arrays reserve no element IDs and may have identical starts.
        // The last start <= id is the unique non-empty range owning it.
        const auto next = std::upper_bound(arrays_.begin(), arrays_.end(), id,
            [](uint32_t key, const Array& candidate) { return key < candidate.first; });
        const auto& owner = *(next - 1);
        const auto offset = (id - owner.first) * owner.layout->descriptor().size_bytes;
        return {owner.layout, owner.page, offset};
    }
    if (!id || id > records_.size()) {
        throw StorageError{3, "invalid value record"};
    }
    return records_[id - 1];
}

uint32_t ValuePool::type(uint32_t id) const {
    return id ? record(id).layout->descriptor().token : 0;
}

uint8_t* ValuePool::data(uint32_t id) {
    const auto& value = record(id);
    return pages_[value.page].data() + value.offset;
}

uint32_t ValuePool::append(Record value) {
    // Account for vector growth and bound the 1-based IDs below UINT32_MAX.
    charge(2 * sizeof(Record));
    records_.push_back(value);
    return static_cast<uint32_t>(records_.size());
}

uint32_t ValuePool::create(uint32_t type_token) {
    const auto& type = layout(type_token);
    const auto size = type.descriptor().size_bytes;
    if (size > page_size - used_) {
        // A large root gets its own page without discarding the active tail.
        const auto bytes = size > page_size ? size : page_size;
        charge(96 + bytes);
        const auto page = static_cast<uint32_t>(pages_.size());
        pages_.emplace_back(bytes);
        if (size > page_size) {
            return append({&type, page, 0});
        }
        active_page_ = page;
        used_ = 0;
    }
    const auto id = append({&type, active_page_, used_});
    used_ += size;
    return id;
}

void ValuePool::copy(uint8_t* destination, uint32_t token, size_t size, uint32_t source) {
    if (!source) {
        std::memset(destination, 0, size);
        return;
    }
    if (type(source) != token) {
        throw StorageError{3, "value copy type mismatch"};
    }
    // Explicit-layout fields may alias the same bytes, even partially.
    std::memmove(destination, data(source), size);
}

void ValuePool::copy_into(uint32_t destination, uint32_t source) {
    const auto& target = record(destination).layout->descriptor();
    copy(data(destination), target.token, target.size_bytes, source);
}

uint32_t ValuePool::clone(uint32_t id) {
    if (!id) {
        return 0;
    }
    const uint32_t result = create(type(id));
    copy_into(result, id);
    return result;
}

uint32_t ValuePool::new_box(uint32_t type_token) {
    if (layout(type_token).byref_like()) {
        throw StorageError{3, "cannot box byref-like value type"};
    }
    charge(2 * sizeof(uint32_t));
    const auto result = create(type_token);
    boxes_.push_back(result);
    return result;
}

uint32_t ValuePool::box(uint32_t id) {
    if (!id) throw StorageError{3, "missing value to box"};
    const auto result = new_box(type(id));
    copy_into(result, id);
    return result;
}

bool ValuePool::is_byref_like(uint32_t type_token) {
    return layout(type_token).byref_like();
}

const ValueMember& ValuePool::member(uint32_t id, uint32_t field, Access access) {
    const auto declared = plan_.fields.find(field);
    if (!id && declared == plan_.fields.end()) {
        throw StorageError{3, "default value requires a bound field"};
    }
    const auto& owner = id ? *record(id).layout : layout(declared->second.owner);
    const auto* member = owner.member(field);
    const bool is_span = member && member->reference == ReferenceField::Span;
    const bool is_ref = member && member->reference != ReferenceField::None && !is_span;
    if (!member || (member->nested_type != 0) != (access == Access::Nested) ||
        is_ref != (access == Access::Reference) || is_span != (access == Access::Span) ||
        (declared != plan_.fields.end() && (declared->second.is_static ||
         declared->second.owner != owner.descriptor().token))) {
        throw StorageError{3, "invalid value field or field type"};
    }
    if (access == Access::Reference && (declared == plan_.fields.end() ||
        member->size != sizeof(gc::RefSlot) || !bound_reference(member->reference, declared->second.type))) {
        throw StorageError{3, "unbound or inconsistent reference field"};
    }
    if (access == Access::Span && (declared == plan_.fields.end() ||
        member->size != 8 || !owner.byref_like() || !bound_span(declared->second.type))) {
        throw StorageError{3, "unbound or inconsistent span field"};
    }
    return *member;
}

uint64_t ValuePool::load(uint32_t id, const ValueMember& slot) {
    if (!id) {
        return 0;
    }
    const uint8_t* start = data(id) + slot.offset;
    uint64_t bits = 0;
    for (uint32_t i = 0; i < slot.size; ++i) {
        bits |= static_cast<uint64_t>(start[i]) << (i * 8);
    }
    return bits;
}

void ValuePool::store(uint32_t id, const ValueMember& slot, uint64_t bits) {
    uint8_t* start = data(id) + slot.offset;
    for (uint32_t i = 0; i < slot.size; ++i) {
        start[i] = static_cast<uint8_t>(bits >> (i * 8));
    }
}

uint64_t ValuePool::read_bits(uint32_t id, uint32_t field) {
    return load(id, member(id, field, Access::Scalar));
}

void ValuePool::write_bits(uint32_t id, uint32_t field, uint64_t bits) {
    store(id, member(id, field, Access::Scalar), bits);
}

ValueReference ValuePool::read_ref(uint32_t id, uint32_t field) {
    return decode_reference(load(id, member(id, field, Access::Reference)));
}

ValueReference ValuePool::inspect_ref(uint32_t id, uint32_t field) {
    if (!id) return {};
    const auto* slot = record(id).layout->member(field);
    if (!slot || slot->reference == ReferenceField::None || slot->reference == ReferenceField::Span ||
        slot->size != sizeof(gc::RefSlot)) {
        throw StorageError{3, "invalid inspected reference field"};
    }
    return decode_reference(load(id, *slot));
}

uint32_t ValuePool::read_span_index(uint32_t id, uint32_t field) {
    return static_cast<uint32_t>(load(id, member(id, field, Access::Span)));
}

void ValuePool::write_span_index(uint32_t id, uint32_t field, uint32_t index) {
    store(id, member(id, field, Access::Span), index);
}

void ValuePool::append_span_indices(const std::set<uint32_t>& owners, std::vector<uint32_t>& out) const {
    const auto scan_layout = [&](const auto& self, const ValueLayout& layout, const uint8_t* bytes, size_t depth) -> void {
        if (!layout.byref_like() || depth >= 64) return;
        for (const auto& field : layout.descriptor().fields) {
            const auto* m = layout.member(field.token);
            if (!m) continue;
            if (m->reference == ReferenceField::Span) {
                uint32_t idx = 0;
                for (uint32_t i = 0; i < 4; ++i) idx |= uint32_t{bytes[m->offset + i]} << (8 * i);
                if (idx) out.push_back(idx);
            } else if (m->nested_type) {
                const auto nested = layouts_.find(m->nested_type);
                if (nested != layouts_.end()) self(self, nested->second, bytes + m->offset, depth + 1);
            }
        }
    };
    for (const auto owner : owners) {
        if (!owner || owner > array_tag) continue;
        const auto rec = record(owner);
        if (rec.layout->byref_like()) {
            scan_layout(scan_layout, *rec.layout, pages_[rec.page].data() + rec.offset, 0);
        }
    }
}

ValueReference ValuePool::decode_reference(uint64_t bits) const {
    if (!bits) return {};
#if UINTPTR_MAX == UINT32_MAX
    if (bits > references_.size()) {
        throw StorageError{3, "invalid value reference slot"};
    }
    return references_[static_cast<size_t>(bits - 1)];
#else
    return {static_cast<uint32_t>(bits), static_cast<Kind>(bits >> 32)};
#endif
}

void ValuePool::write_ref(uint32_t id, uint32_t field, ValueReference value) {
    const auto& slot = member(id, field, Access::Reference);
    const bool boxed = value.kind == Kind::BoxedStruct;
    if ((boxed && !std::binary_search(boxes_.begin(), boxes_.end(), value.bits)) ||
        value.kind == Kind::Exception ||
        value.kind == Kind::StructArray) {
        throw StorageError{5, "invocation-local value reference"};
    }
    const auto expected = plan_.fields.at(field).type;
    const bool reference = boxed || value.kind == Kind::Object || value.kind == Kind::String ||
                           value.kind == Kind::Array || value.kind == Kind::Delegate ||
                           (value.kind == Kind::ObjectArray && expected.kind == Kind::ObjectArray) ||
                           (value.kind == Kind::WeakTarget && expected.kind == Kind::WeakTarget);
    if ((!reference && (value.kind != Kind::Null || value.bits)) ||
        (value.bits && expected != Type{Kind::Object} && value.kind != expected.kind)) {
        throw StorageError{3, "invalid reference kind for value field"};
    }
    store(id, slot, encode_reference(value));
}

uint64_t ValuePool::encode_reference(ValueReference value) {
    // A typed null has the same all-zero encoding as a freshly initialized slot.
    const auto tag = static_cast<uint64_t>(value.kind) << 32;
    const auto packed = value.bits ? tag | value.bits : 0;
#if UINTPTR_MAX == UINT32_MAX
    // IDs can already use their high bits. Index the full pair for the
    // lifetime of this value pool, including any copies and boxed values.
    uint32_t index = 0;
    if (packed) {
        const auto it = reference_ids_.find(packed);
        if (it != reference_ids_.end()) {
            index = it->second;
        } else {
            charge(96 + 2 * sizeof(ValueReference));
            references_.push_back(value);
            index = static_cast<uint32_t>(references_.size());
            reference_ids_.emplace(packed, index);
        }
    }
    return index;
#else
    return packed;
#endif
}

int32_t ValuePool::read_i32(uint32_t id, uint32_t field) {
    const auto& slot = member(id, field, Access::Scalar);
    if (!slot.i32) {
        throw StorageError{3, "expected i32 value field"};
    }
    auto bits = static_cast<uint32_t>(load(id, slot));
    if (slot.sign_extend && (bits & (1u << (slot.size * 8 - 1)))) {
        bits |= UINT32_MAX << (slot.size * 8);
    }
    return bits <= INT32_MAX ? static_cast<int32_t>(bits) : -1 - static_cast<int32_t>(~bits);
}

void ValuePool::write_i32(uint32_t id, uint32_t field, int32_t value) {
    const auto& slot = member(id, field, Access::Scalar);
    if (!slot.i32) {
        throw StorageError{3, "expected i32 value field"};
    }
    store(id, slot, static_cast<uint32_t>(value));
}

uint32_t ValuePool::read_value(uint32_t id, uint32_t field) {
    const auto& slot = member(id, field, Access::Nested);
    if (!id) {
        return 0;
    }
    const auto result = create(slot.nested_type);
    std::memcpy(data(result), data(id) + slot.offset, slot.size);
    return result;
}

void ValuePool::write_value(uint32_t id, uint32_t field, uint32_t source) {
    const auto& slot = member(id, field, Access::Nested);
    copy(data(id) + slot.offset, slot.nested_type, slot.size, source);
}

uint32_t ValuePool::field_address(uint32_t id, uint32_t field) {
    const auto& slot = member(id, field, Access::Nested);
    const auto& value = record(id);
    // Flatten nested aliases. Explicit overlays can share an address while
    // requiring different type checks, so the key includes the nested token.
    const std::array<uint32_t, 3> key{value.page, value.offset + slot.offset, slot.nested_type};
    const auto found = addresses_.find(key);
    if (found != addresses_.end()) {
        return found->second;
    }
    const auto& child = layout(slot.nested_type);
    charge(160);
    const auto result = append({&child, key[0], key[1]});
    alias_owners_.emplace(result, root_owner(id));
    addresses_.emplace(key, result);
    return result;
}

uint32_t ValuePool::root_owner(uint32_t id) const {
    if (id > array_tag) return id;
    if (id > element_tag && id < next_element_) {
        const auto next = std::upper_bound(arrays_.begin(), arrays_.end(), id,
            [](uint32_t key, const Array& candidate) { return key < candidate.first; });
        return array_tag + static_cast<uint32_t>(next - arrays_.begin());
    }
    const auto found = alias_owners_.find(id);
    return found == alias_owners_.end() ? id : found->second;
}

void ValuePool::append_roots(uint32_t owner, std::vector<gc::Ref>& roots, std::set<uint32_t>& delegates) const {
    append_roots(std::set<uint32_t>{owner}, roots, delegates);
}

void ValuePool::append_roots(std::set<uint32_t> owners, std::vector<gc::Ref>& roots,
                             std::set<uint32_t>& delegates, std::set<uint32_t>* weak) const {
    // Boxes can share payloads, point back to earlier records or form cycles.
    // Keep the visited set local to this collection and never recurse on IL data.
    std::vector<uint32_t> pending(owners.begin(), owners.end());
    const auto scan = [&](const Record& value, uint32_t length) {
        const auto& layout = value.layout->descriptor();
        if (layout.reference_offsets.empty() || !length) return;
        const auto* bytes = pages_[value.page].data() + value.offset;
        for (uint32_t i = 0; i < length; ++i, bytes += layout.size_bytes) {
            for (const auto offset : layout.reference_offsets) {
                uint64_t bits = 0;
                for (size_t j = 0; j < sizeof(gc::RefSlot); ++j) {
                    bits |= uint64_t{bytes[offset + j]} << (8 * j);
                }
                const auto item = decode_reference(bits);
                if (!item.bits || item.kind == Kind::String) continue;
                if (item.kind == Kind::BoxedStruct) {
                    if (owners.insert(item.bits).second) pending.push_back(item.bits);
                } else if (item.kind == Kind::Delegate) delegates.insert(item.bits);
                else if (item.kind == Kind::WeakTarget && weak) weak->insert(item.bits);
                // Trace the vector itself. Its heap slots own the element
                // edges, including a weak wrapper's own strong identity.
                else if (item.kind == Kind::Object || item.kind == Kind::Array || item.kind == Kind::ObjectArray)
                    roots.push_back(item.bits);
                else throw StorageError{3, "invalid managed value root"};
            }
        }
    };
    while (!pending.empty()) {
        const auto owner = pending.back();
        pending.pop_back();
        if (owner > array_tag) {
            const auto& source = array(owner);
            scan({source.layout, source.page, 0}, static_cast<uint32_t>(source.length));
        } else {
            scan(record(owner), 1);
        }
    }
}

}  // namespace novaclr::vm::typed
