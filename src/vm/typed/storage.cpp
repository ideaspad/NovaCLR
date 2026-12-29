#include "vm/typed/storage.h"
#include "vm/typed/linked_linked_list.h"
#include "vm/typed/linked_sorted_set.h"
#include "vm/typed/imported_static_value.h"
#include "vm/typed/array_statics.h"
#include "vm/typed/boxed_address.h"
#include "vm/typed/sync_primitive.h"
#include "interp/arithmetic.h"
#include "metadata/type_spec.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/frame_map.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/instance_imports.h"
#include "vm/typed/imported_derived.h"
#include "vm/typed/managed_roots.h"
#include "vm/typed/memory_manager.h"
#include "vm/typed/observer.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>

namespace novaclr::vm::typed {
namespace {

// Account for heap records, finalizer metadata, and map entries even for zero-size
// allocations. These are logical charges, not a measurement of allocator RSS.
constexpr std::size_t allocation_charge = 384;
constexpr std::size_t field_charge = 96;
// Private storage identity for an opaque wrapper reached via an Object slot.
// The actual WeakReference<T> type stays in the image-owned descriptor.
constexpr uint32_t weak_wrapper_tag = 0xa5000000u;
constexpr uint32_t lazy_wrapper_tag = 0xa6000000u;
constexpr std::size_t class_charge = 160;
constexpr std::size_t inheritance_limit = 64;  // Same bound as Module::validate_hierarchy.

[[noreturn]] void exhausted() {
    throw StorageError{7, "typed invocation storage budget exhausted"};
}

bool reference(Kind kind) {
    return kind == Kind::Object || kind == Kind::Array || kind == Kind::ObjectArray ||
           kind == Kind::Stopwatch || kind == Kind::LinkedList || kind == Kind::LinkedListNode ||
           kind == Kind::SortedSet || kind == Kind::IntSortedSet || kind == Kind::SortedSetReverse;
}

// Plan::classes includes one synthetic descriptor for each closed
// struct whose fields this method reaches. These layout witnesses and
// their fields belong to ValuePool. They differ across plans of one image.
bool closed_value_layout(uint32_t token, const Class& type) {
    if ((token >> 24) != (closed_tag >> 24) || !type.value_type || !type.sealed || type.instance_supported)
        return false;
    if (closed_pair_value(token))
        return closed_pair_arg0(token) && closed_pair_arg1(token) && (token & closed_pair_rid_mask);
    return (token & closed_rid_mask) && closed_argument((token >> 19) & 31u);
}

bool imported_value_layout(uint32_t token, const Class& type) {
    return (instance_projection(token) || imported_static_value::synthetic_nested(token)) &&
           type.value_type && !type.instance_supported && !type.is_interface &&
           !type.generic && !type.delegate && type.sealed;
}

bool bit_field(Kind kind) {
    return kind == Kind::I64 || kind == Kind::F32 || kind == Kind::F64;
}

uint32_t field_width(Type type) {
    // Only Thread identities have an image-stable representation. Other
    // synchronization handles remain confined to their invocation.
    if (type == Type{Kind::SyncPrimitive, sync_primitive::ActiveThread}) return sizeof(uint32_t);
    switch (type.kind) {
    case Kind::IntList:
    case Kind::LinkedList: case Kind::LinkedListNode:
    case Kind::SortedSet: case Kind::IntSortedSet: case Kind::SortedSetReverse:
    case Kind::Object: case Kind::Array: case Kind::ObjectArray: case Kind::WeakTarget:
    case Kind::Stopwatch:
    case Kind::LazyRef:
        return sizeof(gc::RefSlot);
    case Kind::TaskSource:
        return 2 * sizeof(gc::RefSlot);
    case Kind::Decimal:
        return 4 * sizeof(uint32_t);
    case Kind::I64: case Kind::F64:
        return sizeof(uint64_t);
    case Kind::Struct: case Kind::StructArray: // Invocation-local ValuePool identifiers.
    case Kind::AmbientReference: // Invocation cookie, never a managed pointer.
    case Kind::I32: case Kind::F32: case Kind::Delegate: case Kind::String: case Kind::StringArray:
        return sizeof(uint32_t);
    default:
        throw StorageError{5, "unsupported instance field type"};
    }
}

uint32_t read_word(const gc::Heap& heap, gc::Ref ref, uint32_t offset) {
    int32_t value = 0;
    if (!heap.read_i32(ref, offset, value)) {
        throw StorageError{3, "invalid scalar field read"};
    }
    return static_cast<uint32_t>(value);
}

void write_word(gc::Heap& heap, gc::Ref ref, uint32_t offset, uint32_t bits) {
    int32_t value = 0;
    std::memcpy(&value, &bits, sizeof(value));
    if (!heap.write_i32(ref, offset, value)) {
        throw StorageError{3, "invalid scalar field write"};
    }
}

void check_array_range(int32_t size, int32_t index, int32_t count) {
    if (index < 0 || count < 0) {
        throw StorageError{6, "System.ArgumentOutOfRangeException"};
    }
    if (index > size || count > size - index) {
        throw StorageError{6, "System.ArgumentException"};
    }
}

[[noreturn]] void invalid_array_argument() {
    throw StorageError{6, "System.ArgumentOutOfRangeException"};
}

// start and count have been validated against the same live Int32 array.
int32_t find_value(const gc::Heap& heap, uint32_t ref, int32_t value, int32_t start,
                   int32_t count, bool backwards) {
    for (int32_t i = 0; i < count; ++i) {
        const auto index = backwards ? start - i : start + i;
        int32_t current = 0;
        if (!heap.read_i32(ref, static_cast<std::size_t>(index) * sizeof(int32_t), current)) {
            throw StorageError{3, "invalid array search"};
        }
        if (current == value) {
            return index;
        }
    }
    return -1;
}

}  // namespace

Storage::Storage(const Plan& plan) : image_(plan.image) {
    // All entry plans have the full class table but may reach different fields.
    std::unique_ptr<Module> module;
    for (const auto& entry : plan.classes) {
        if (closed_value_layout(entry.first, entry.second)) continue;
        if (imported_value_layout(entry.first, entry.second)) continue;
        if (instance_projection(entry.first) && plan.exception_bases.count(entry.first) &&
            !entry.second.instance_supported) continue;
        charge(class_charge);
        const auto count = entry.second.interfaces.size();
        if (count > remaining_ / sizeof(uint32_t)) {
            exhausted();
        }
        charge(count * sizeof(uint32_t));
        auto& stored = classes_.emplace(entry.first, Descriptor{entry.second}).first->second.type;
        // The sealed subclass owns all VM fields. Its exact external
        // MemoryManager<int> base has no instance storage of its own.
        if (stored.instance_supported && stored.sealed && !stored.abstract &&
            stored.base >> 24 == 0x1b && plan.image) {
            if (!module) module = std::make_unique<Module>(*plan.image);
            if (memory_manager_base(*module, stored.base)) stored.base = 0;
        }
    }
    attach(plan);
}

void Storage::attach(const Plan& plan) {
    if (plan.image != image_) throw StorageError{3, "mismatched typed storage image"};
    // Stage new descriptors before publishing either index or charging the
    // shared budget. A failed attach must leave existing objects usable.
    decltype(fields_) fields;
    decltype(declared_) declared;
    decltype(finalizers_) finalizers;
    std::size_t cost = 0;
    decltype(classes_) additions;
    std::vector<Descriptor*> promotions;
    std::vector<std::pair<Descriptor*, std::vector<uint32_t>>> widened;
    const auto projected = [](const auto& types) {
        if (!types.empty() && (instance_projection(types.begin()->first) ||
                               instance_projection(types.rbegin()->first))) return true;
        const auto face = types.lower_bound(0x1b000001u);
        return face != types.end() && face->first >> 24 == 27;
    };
    const bool imported = projected(classes_) || projected(plan.classes);
    if (imported) {
        // The ordinary plan and the plan with resolved application TypeRefs
        // share one image heap. Permit additions only for projected bases and
        // a one-way transition for their previously unallocatable subclasses.
        for (const auto& entry : plan.classes) {
            const auto tag = entry.first >> 24;
            const auto& type = entry.second;
            if (closed_value_layout(entry.first, type)) continue;
            const auto old = classes_.find(entry.first);
            // Imported value types live in ValuePool, never in heap class descriptors.
            if (imported_value_layout(entry.first, type) && old == classes_.end()) continue;
            // Exception identities belong to the dispatch plan. They have
            // no ordinary object descriptor or persistent field layout.
            if (instance_projection(entry.first) && plan.exception_bases.count(entry.first) &&
                !type.instance_supported && old == classes_.end()) continue;
            // Keep grants monotonic when a later plan resolves additional
            // application interfaces. Never replace, reorder or reinterpret
            // existing local interface identities or a physical base.
            if (!std::is_sorted(type.interfaces.begin(), type.interfaces.end()))
                throw StorageError{3, "unordered imported interfaces"};
            std::vector<uint32_t> extra;
            for (const auto face : type.interfaces) {
                if (tag == 2 && face >> 24 == 2) continue;
                const auto declaration = plan.classes.find(face);
                if ((face >> 24 != 1 && face >> 24 != 27) || declaration == plan.classes.end() ||
                    !declaration->second.is_interface || declaration->second.instance_supported ||
                    declaration->second.generic)
                    throw StorageError{3, "invalid imported interface"};
                if (old == classes_.end() || !std::binary_search(old->second.type.interfaces.begin(),
                        old->second.type.interfaces.end(), face)) extra.push_back(face);
            }
            if (extra.size() > (remaining_ - cost) / sizeof(uint32_t)) exhausted();
            cost += extra.size() * sizeof(uint32_t);
            if (old != classes_.end() && !extra.empty()) {
                const auto& known = old->second.type.interfaces;
                extra.insert(extra.end(), known.begin(), known.end());
                std::sort(extra.begin(), extra.end());
                widened.emplace_back(&old->second, std::move(extra));
            }
            if (tag == 2) {
                if (old == classes_.end()) throw StorageError{3, "missing local instance type"};
                if (type.instance_supported && !old->second.type.instance_supported) {
                    if (old->second.frozen || old->second.type.base != type.base)
                        throw StorageError{3, "changed inherited layout"};
                    promotions.push_back(&old->second);
                }
                continue;
            }
            if (tag == 27 || (tag == 1 && type.is_interface)) {
                if (!type.is_interface || !type.abstract || type.instance_supported || type.generic ||
                    type.base || type.value_type || type.delegate || type.initializer)
                    throw StorageError{3, "invalid imported interface descriptor"};
            } else if (!instance_projection(entry.first) || !type.instance_supported || type.is_interface) {
                throw StorageError{3, "invalid imported class"};
            }
            if (old != classes_.end()) {
                if (old->second.type.base != type.base || old->second.type.attributes != type.attributes)
                    throw StorageError{3, "conflicting imported class"};
                continue;
            }
            if (remaining_ - cost < class_charge) exhausted();
            cost += class_charge;
            additions.emplace(entry.first, Descriptor{type});
        }
        for (const auto& item : classes_) {
            if (item.first >> 24 == 2 && !plan.classes.count(item.first))
                throw StorageError{3, "incomplete local class table"};
        }
    } else {
        auto persistent = plan.classes.size();
        if (persistent && plan.classes.rbegin()->first >= closed_tag) {
            for (auto it = plan.classes.lower_bound(closed_tag); it != plan.classes.end(); ++it) {
                if (closed_value_layout(it->first, it->second)) --persistent;
            }
        }
        if (persistent != classes_.size()) throw StorageError{3, "mismatched typed storage image"};
    }
    for (const auto& entry : plan.finalizers) {
        auto owner = entry.first;
        if (closed_identity(owner)) {
            // The verified first argument binds the stable job key to one
            // concrete receiver, even when another body uses the same IL.
            const auto body = plan.methods.find(entry.second);
            if (entry.second != owner || closed_rank(owner) || body == plan.methods.end() || !plan.image)
                throw StorageError{3, "invalid closed finalizer key"};
            const auto& fn = body->second;
            const auto* first = fn.frame_map ? fn.frame_map->point(0) : nullptr;
            if (!first || first->slots.empty() || first->slots.front().type != Type{Kind::Object, owner} ||
                !fn.owner_instance || fn.owner != closed_definition(owner) || !fn.method ||
                fn.method->name != "Finalize" || !fn.frame_map->belongs_to(*plan.image, fn))
                throw StorageError{3, "invalid closed finalizer frame"};
            owner = fn.owner;
        }
        const auto old = finalizers_.find(entry.first);
        if (old != finalizers_.end()) {
            if (old->second != entry.second) {
                throw StorageError{3, "inconsistent object finalizer"};
            }
            continue;
        }
        if (!entry.second || !classes_.count(owner) || layouts_.count(entry.first)) {
            throw StorageError{3, "invalid object finalizer"};
        }
        if (remaining_ - cost < field_charge) exhausted();
        cost += field_charge;
        finalizers.emplace(entry);
    }
    for (const auto& entry : plan.fields) {
        const auto& field = entry.second;
        if (imported_static_value::member(entry.first)) {
            // Layout witnesses for ValuePool, never ordinary class fields.
            if ((field.owner >> 24 != 1 && field.owner >> 24 != 0xe1 &&
                 !imported_static_value::synthetic_nested(field.owner)) ||
                field.is_static || field.owner_instance ||
                !(entry.first & 0xff0000u) || !(entry.first & 0xffffu) ||
                field.definition != (0x04000000u | (entry.first & 0xffffu)))
                throw StorageError{3, "invalid imported value field layout"};
            continue;
        }
        if ((field.owner >> 24) == (closed_tag >> 24)) {
            const auto layout = plan.classes.find(field.owner);
            if (layout == plan.classes.end() || !closed_value_layout(field.owner, layout->second) ||
                field.is_static || field.owner_instance || (field.definition >> 24) != 4 ||
                !(field.definition & 0xffffffu) ||
                entry.first != closed_instance_field(field.owner, field.definition))
                throw StorageError{3, "invalid closed value field layout"};
            continue;
        }
        const auto owner = classes_.find(field.owner);
        if (instance_projection(field.owner) && plan.exception_bases.count(field.owner) &&
            owner == classes_.end() && entry.first >> 24 == 0xe3 && !field.is_static &&
            !field.read_only && field.type == Type{Kind::I32} && field.storage_element == 8) continue;
        // Persistent plans also materialize fields not reached by IL. Never
        // admit a ValuePool ID into a class layout retained by the image.
        if (plan.reference_statics && !field.is_static &&
            (field.type.kind == Kind::StructArray || field.type.kind == Kind::Struct) &&
            (owner == classes_.end() || !owner->second.type.value_type))
            throw StorageError{5, "persistent instance value field"};
        const auto previous = fields_.find(entry.first);
        if (previous != fields_.end()) {
            if (field.is_static || previous->second.owner != field.owner ||
                previous->second.type != field.type || previous->second.read_only != field.read_only ||
                previous->second.storage_element != field.storage_element ||
                previous->second.definition != field.definition) {
                throw StorageError{3, "inconsistent instance field"};
            }
            continue;
        }
        if (field.is_static) {
            continue;
        }
        uint32_t layout_key = field.owner;
        if (field.owner_instance) {
            const auto rid = field.owner & 0xffffffu;
            if (owner != classes_.end() && !owner->second.type.extends_object) {
                // Reconstruct the exact declaration from a durable field key.
                // Receiver keys follow the projected base chain in the caller.
                const auto tag = entry.first & 31u;
                auto types = imported_pair_types(tag);
                if (tag == 8 || tag == 14) types.push_back({tag == 8 ? Kind::I32 : Kind::String});
                const auto projected_owner = derived_key(field.owner, types);
                const auto known = classes_.find(projected_owner);
                const auto instance = plan.closed_owners.find(field.owner_instance);
                if (!owner->second.type.generic || (entry.first >> 29) != 2 || (field.definition >> 24) != 4 ||
                    !projected_owner || !plan.classes.count(projected_owner) ||
                    (known == classes_.end() ? !additions.count(projected_owner) : known->second.frozen) ||
                    instance == plan.closed_owners.end() ||
                    !matches_closed_owner(instance->second.identity, field.owner, types) ||
                    entry.first != (0x40000000u | ((field.definition & 0xffffffu) << 5) | tag))
                    throw StorageError{3, "inconsistent derived field layout"};
                layout_key = projected_owner;
            } else {
                if ((entry.first & 0xf0000000u) == imported_field_tag) {
                    const auto arg = entry.first & imported_mask;
                    const auto token = 0x01000000u | arg;
                    const auto cls = plan.classes.find(token);
                    const auto instance = plan.closed_owners.find(field.owner_instance);
                    const auto value = (static_cast<uint64_t>(Kind::Object) << 32) | token;
                    if (!rid || rid > imported_mask || !arg || cls == plan.classes.end() ||
                        !local_reference_argument(cls->second) || instance == plan.closed_owners.end() ||
                        instance->second.identity.size() != 2 || instance->second.identity.front() != field.owner ||
                        instance->second.identity.back() != value)
                        throw StorageError{3, "inconsistent imported class argument"};
                    layout_key = closed_tag | (arg << 10) | rid;
                } else if ((entry.first & 0xe0000000u) == nested_field_tag) {
                    if (!rid || rid > nested_mask) throw StorageError{3, "invalid nested field owner"};
                    layout_key = closed_tag | nested_tag | ((entry.first & 0x3fffu) << 7) | rid;
                    const auto child = nested_argument(layout_key);
                    const auto instance = plan.closed_owners.find(field.owner_instance);
                    const auto value = (static_cast<uint64_t>(Kind::Object) << 32) | child;
                    if (!child || instance == plan.closed_owners.end() || instance->second.identity.size() != 2 ||
                        instance->second.identity.front() != field.owner || instance->second.identity.back() != value)
                        throw StorageError{3, "inconsistent nested field argument"};
                } else if ((entry.first >> 29) == 3u) {
                    const auto arg = entry.first & class_pair_mask;
                    const auto cls = classes_.find(0x02000000u | arg);
                    const auto instance = plan.closed_owners.find(field.owner_instance);
                    const auto value = (static_cast<uint64_t>(Kind::Object) << 32) | 0x02000000u | arg;
                    if (rid > class_pair_mask || !arg || cls == classes_.end() ||
                        !local_reference_argument(cls->second.type) || instance == plan.closed_owners.end() ||
                        instance->second.identity.size() != 2 || instance->second.identity.front() != field.owner ||
                        instance->second.identity.back() != value)
                        throw StorageError{3, "inconsistent closed class argument"};
                    layout_key = closed_tag | class_pair_tag | (arg << 11) | rid;
                } else {
                    const auto tag = entry.first & 31u;
                    if (!closed_slot_tag(tag)) throw StorageError{3, "inconsistent closed field argument"};
                    layout_key = closed_tag | (tag << 19) | rid;
                }
                if (owner == classes_.end() || !owner->second.type.generic || rid > closed_rid_mask ||
                    (field.definition >> 24) != 4 || entry.first != closed_instance_field(layout_key, field.definition))
                    throw StorageError{3, "inconsistent closed field layout"};
            }
            if (layouts_.count(layout_key)) throw StorageError{3, "inconsistent closed field layout"};
        } else if (owner == classes_.end() ? !additions.count(field.owner) : owner->second.frozen) {
            throw StorageError{3, "incomplete instance layout"};
        }
        if (remaining_ - cost < 2 * field_charge) {
            exhausted();
        }
        cost += 2 * field_charge;
        fields.emplace(entry);
        declared.emplace(layout_key, entry.first);
    }
    charge(cost);
    classes_.merge(additions);
    for (auto& entry : widened) entry.first->type.interfaces.swap(entry.second);
    for (auto* descriptor : promotions) descriptor->type.instance_supported = true;
    fields_.merge(fields);
    declared_.merge(declared);
    finalizers_.merge(finalizers);
}

void Storage::charge(std::size_t bytes) {
    if (bytes > remaining_) {
        exhausted();
    }
    remaining_ -= bytes;
}

const Storage::Layout& Storage::layout(uint32_t token) {
    const auto cached = layouts_.find(token);
    if (cached != layouts_.end()) {
        return cached->second;
    }
    std::array<uint32_t, inheritance_limit> chain{};
    std::size_t depth = 0;
    for (uint32_t current = token; current; ) {
        const bool closed = !depth && closed_identity(current) && !closed_rank(current);
        const auto it = classes_.find(closed ? closed_definition(current) : current);
        if (it == classes_.end()) {
            // A resolved external base (System.Object) contributes no VM slots.
            if (depth && current >> 24 == 1) {
                break;
            }
            throw StorageError{3, "missing instance type"};
        }
        const auto& cls = it->second.type;
        const bool supported = closed ? cls.generic && cls.sealed && cls.extends_object && !(cls.attributes & 0x1038u)
                                      : cls.instance_supported && !cls.generic;
        if (!supported || cls.delegate || cls.value_type || cls.is_interface || (!depth && cls.abstract)) {
            throw StorageError{5, "type cannot be instantiated as a plain object"};
        }
        if (depth && cls.sealed) {
            throw StorageError{3, "sealed base type"};
        }
        if (depth == chain.size()) {
            exhausted();
        }
        if (std::find(chain.begin(), chain.begin() + depth, current) != chain.begin() + depth) {
            throw StorageError{3, "cyclic instance layout"};
        }
        chain[depth++] = current;
        current = cls.base;
    }
    if (!depth) {
        throw StorageError{3, "missing instance type"};
    }

    // Internal auto layout for the fields represented by the checked plan.
    // Preserve the entire inherited prefix, including hidden base fields.
    Layout result;
    // The scalar handle value and lifetime bits are part of the GC allocation.
    if (!closed_identity(token) && classes_.at(token).type.handle_base != HandleBase::None) result.size = 12;
    charge(allocation_charge);
    for (auto i = depth; i != 0; --i) {
        const auto range = declared_.equal_range(chain[i - 1]);
        for (auto it = range.first; it != range.second; ++it) {
            const auto field = it->second;
            const auto& info = fields_.at(field);
            const Type member = info.type;
            // The tail word of an erased Object field holds an image-owned
            // string ID. Only the first slot participates in GC and barriers.
            const auto width = erased_object_field(info)
                ? 2u * static_cast<uint32_t>(sizeof(gc::RefSlot)) : field_width(member);
            // The field charge exceeds the largest slot plus alignment padding.
            // Thus even an inherited layout fits the store's 16 MiB limit.
            charge(field_charge);
            const uint32_t offset = (result.size + width - 1) & ~(width - 1);
            result.size = offset + width;
            result.slots.emplace(field, Slot{offset, member});
            if (reference(member.kind) || member.kind == Kind::WeakTarget || member.kind == Kind::IntList ||
                member.kind == Kind::LazyRef) {
                result.references.push_back(offset);
            } else if (member.kind == Kind::TaskSource) {
                result.references.push_back(offset + static_cast<uint32_t>(sizeof(gc::RefSlot)));
            }
        }
    }
    const auto added = layouts_.emplace(token, std::move(result)).first;
    // A later entry may not change an inherited prefix of a live object.
    for (std::size_t i = 0; i < depth; ++i) {
        if (!closed_identity(chain[i])) classes_.at(chain[i]).frozen = true;
    }
    return added->second;
}

uint32_t Storage::publish(gc::Ref ref, uint32_t token) {
    // Collection only runs at explicit typed safepoints. This identity
    // index must not itself root the entire heap.
    // Never truncate a wide process ID into a valid older reference.
    if (!ref || ref > std::numeric_limits<uint32_t>::max()) {
        exhausted();
    }
    const auto id = static_cast<uint32_t>(ref);
    objects_.emplace(id, token);
    count_publication();
    const auto finalizer = finalizers_.find(token);
    if (finalizer != finalizers_.end() && !heap_.register_finalizer(ref, finalizer->second)) {
        throw StorageError{3, "object finalizer registration failed"};
    }
    return id;
}

uint32_t Storage::wrap_handle(uint32_t token) {
    if (token >> 24 != 1) throw StorageError{3, "invalid handle TypeRef"};
    charge(allocation_charge + 12);
    wrapper_types_.insert(token);
    return publish(heap_.allocate(12), token);
}

uint32_t Storage::handle_part(uint32_t ref, uint32_t part) const {
    const auto cls = classes_.find(type(ref));
    int32_t value{};
    if (((cls == classes_.end() || cls->second.type.handle_base == HandleBase::None) &&
         !wrapped_handle_type(type(ref))) || part >= 3 || !heap_.read_i32(ref, part * 4, value))
        throw StorageError{3, "invalid handle storage"};
    return static_cast<uint32_t>(value);
}

void Storage::set_handle_part(uint32_t ref, uint32_t part, uint32_t value) {
    const auto cls = classes_.find(type(ref));
    if (((cls == classes_.end() || cls->second.type.handle_base == HandleBase::None) &&
         !wrapped_handle_type(type(ref))) || part >= 3 ||
        !heap_.write_i32(ref, part * 4, interp::signed_bits(value)))
        throw StorageError{3, "invalid handle storage"};
}

uint32_t Storage::object(uint32_t token) {
    if (!token) {
        charge(allocation_charge);
        return publish(heap_.allocate(0), 0);
    }
    const auto& descriptor = layout(token);
    charge(allocation_charge + descriptor.size + descriptor.references.size() * sizeof(uint32_t));
    return publish(heap_.allocate(descriptor.size, descriptor.references), token);
}

uint32_t Storage::memberwise_clone(uint32_t ref) {
    const auto token = type(ref);
    if (!token && !is_array(ref) && !is_object_array(ref)) {
        return object(0);
    }
    const auto descriptor = layouts_.find(token);
    if (descriptor == layouts_.end()) {
        throw StorageError{5, "expected a plain object for MemberwiseClone"};
    }
    const auto copy = object(token);
    // Both objects share the frozen layout, including inherited slots.
    // The heap applies its write barrier to every shallow reference edge.
    if (!heap_.copy_fields({copy, 0}, {ref, 0}, descriptor->second.size)) {
        throw StorageError{3, "invalid clone layout"};
    }
    return copy;
}

// Internal storage tag outside all valid TypeDef and TypeRef tables.
static uint32_t box_tag(Kind kind) {
    // Scalar payloads with distinct stack types retain their exact box tag.
    if (!boxable(kind) && kind != Kind::Rune && kind != Kind::BitVector &&
        kind != Kind::BitSection && kind != Kind::GCHandle && kind != Kind::HalfBits &&
        kind != Kind::TotalOrder) {
        throw StorageError{5, "unsupported box type"};
    }
    return boxed_kind_tag(kind);
}

static int32_t normalized_payload(int32_t value, Kind kind) {
    // Keep the normalized stack bits. Sign extend without an out-of-range
    // signed conversion, and preserve U32 bit patterns even above INT32_MAX.
    switch (kind) {
    case Kind::Rune:
        if (value < 0 || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) {
            throw StorageError{3, "invalid boxed Rune scalar"};
        }
        break;
    case Kind::I8: value = (static_cast<uint8_t>(value) ^ 128) - 128; break;
    case Kind::I16: value = (static_cast<uint16_t>(value) ^ 32768) - 32768; break;
    case Kind::Character: case Kind::U16: case Kind::HalfBits: value = static_cast<uint16_t>(value); break;
    case Kind::Boolean: case Kind::U8: value = static_cast<uint8_t>(value); break;
    default: break;
    }
    return value;
}

uint32_t Storage::new_struct_box_handle() {
    // This edge gives a boxed ValuePool record an ordinary heap identity.
    // No invocation-local record number is encoded in the managed payload.
    charge(allocation_charge);
    return publish(heap_.allocate(0), boxed_kind_tag(Kind::BoxedStruct));
}

uint32_t Storage::box(int32_t value, Kind kind) {
    const auto tag = box_tag(kind);
    value = normalized_payload(value, kind);
    charge(allocation_charge + sizeof(value));
    const auto ref = publish(heap_.allocate(sizeof(value)), tag);
    if (!heap_.write_i32(ref, 0, value)) {
        throw StorageError{3, "invalid boxed payload write"};
    }
    return ref;
}

// Equal-width payloads are not interchangeable. In particular, TimeSpan
// carries signed ticks but must never pass a boxed Int64 type check.
static bool wide_box(Kind kind) {
    if (kind == Kind::StandardFormat) return true;
    // Floating boxes contain IEEE bits. Single occupies the low word,
    // retaining its distinct tag even when the payload fits in an Int32.
    return kind == Kind::I64 || kind == Kind::U64 || native_box(kind) || kind == Kind::TimeSpan ||
           kind == Kind::ZoneTransition ||
           kind == Kind::F32 || kind == Kind::F64 ||
           kind == Kind::InteropValue ||
           kind == Kind::TraceValue ||
           kind == Kind::MetadataValue ||
           kind == Kind::GeometryValue || kind == Kind::ColorValue ||
           kind == Kind::ClosedPair || kind == Kind::IntPair;
}

static uint32_t wide_box_tag(Kind kind) {
    if (!wide_box(kind)) {
        throw StorageError{5, "expected a 64-bit box"};
    }
    return boxed_kind_tag(kind);
}

uint32_t Storage::box_i64(uint64_t bits, Kind kind) {
    const auto tag = wide_box_tag(kind);
    charge(allocation_charge + sizeof(bits));
    const auto ref = publish(heap_.allocate(sizeof(bits)), tag);
    write_word(heap_, ref, 0, static_cast<uint32_t>(bits));
    write_word(heap_, ref, 4, static_cast<uint32_t>(bits >> 32));
    return ref;
}

uint32_t Storage::box_interop(uint32_t token, uint32_t width, const InteropCells& cells, uint32_t edge) {
    if (!width || width > cells.size()) throw StorageError{3, "invalid interop record width"};
    // Keep the immutable payload in the GC box. Only the final, aligned slot is a reference.
    const uint32_t offset = 8 + 8 * width;
    const auto size = offset + sizeof(gc::RefSlot);
    charge(allocation_charge + size);
    const auto ref = publish(heap_.allocate(size, {offset}), wide_box_tag(Kind::InteropValue));
    write_word(heap_, ref, 0, width);
    write_word(heap_, ref, 4, token);
    for (uint32_t i = 0; i < width; ++i) {
        write_word(heap_, ref, 8 + 8 * i, static_cast<uint32_t>(cells[i]));
        write_word(heap_, ref, 12 + 8 * i, static_cast<uint32_t>(cells[i] >> 32));
    }
    if (edge && !heap_.write_ref(ref, offset, edge)) throw StorageError{3, "invalid interop record edge"};
    return ref;
}

uint32_t Storage::read_interop(uint32_t ref, uint32_t width, InteropCells& cells) const {
    if (!width || width > cells.size() ||
        static_cast<uint32_t>(unbox_i64(ref, Kind::InteropValue)) != width)
        throw StorageError{3, "invalid interop record width"};
    for (uint32_t i = 0; i < width; ++i) {
        cells[i] = read_word(heap_, ref, 8 + 8 * i) |
                   (uint64_t{read_word(heap_, ref, 12 + 8 * i)} << 32);
    }
    gc::Ref edge = 0;
    if (!heap_.read_ref(ref, 8 + 8 * width, edge) || edge > UINT32_MAX)
        throw StorageError{3, "invalid interop record edge"};
    return static_cast<uint32_t>(edge);
}

uint64_t Storage::unbox_i64(uint32_t ref, Kind kind) const {
    if (type(ref) != wide_box_tag(kind)) throw StorageError{6, "System.InvalidCastException"};
    const uint64_t low = read_word(heap_, ref, 0);
    return low | (uint64_t{read_word(heap_, ref, 4)} << 32);
}

uint32_t Storage::box_complex(uint64_t real, uint64_t imaginary) {
    charge(allocation_charge + 16);
    const auto ref = publish(heap_.allocate(16), boxed_kind_tag(Kind::ComplexValue));
    write_word(heap_, ref, 0, static_cast<uint32_t>(real));
    write_word(heap_, ref, 4, static_cast<uint32_t>(real >> 32));
    write_word(heap_, ref, 8, static_cast<uint32_t>(imaginary));
    write_word(heap_, ref, 12, static_cast<uint32_t>(imaginary >> 32));
    return ref;
}

std::array<uint64_t, 2> Storage::unbox_complex(uint32_t ref) const {
    if (!boxed(ref, Kind::ComplexValue)) throw StorageError{6, "System.InvalidCastException"};
    return {read_word(heap_, ref, 0) | (uint64_t{read_word(heap_, ref, 4)} << 32),
            read_word(heap_, ref, 8) | (uint64_t{read_word(heap_, ref, 12)} << 32)};
}

uint32_t Storage::box_wide(const std::array<uint32_t, 4>& words, Kind kind) {
    if (kind != Kind::Int128Bits && kind != Kind::UInt128Bits) throw StorageError{3, "invalid wide integer kind"};
    charge(allocation_charge + 16);
    const auto ref = publish(heap_.allocate(16), boxed_kind_tag(kind));
    for (uint32_t i = 0; i < 4; ++i) write_word(heap_, ref, i * 4, words[i]);
    return ref;
}

std::array<uint32_t, 4> Storage::unbox_wide(uint32_t ref, Kind kind) const {
    if ((kind != Kind::Int128Bits && kind != Kind::UInt128Bits) || !boxed(ref, kind))
        throw StorageError{6, "System.InvalidCastException"};
    return {read_word(heap_, ref, 0), read_word(heap_, ref, 4), read_word(heap_, ref, 8), read_word(heap_, ref, 12)};
}

// The invocation-local integer arena is not a managed root. Copy both
// sign and limbs into managed storage for independent boxed lifetimes.
uint32_t Storage::box_big_integer(const std::vector<uint32_t>& words, bool negative) {
    if (words.size() > 512) throw StorageError{7, "BigInteger box limit"};
    const auto count = static_cast<uint32_t>(words.size());
    const uint32_t size = (count + 1) * 4;
    charge(allocation_charge + size);
    const auto ref = publish(heap_.allocate(size), boxed_kind_tag(Kind::BigValue));
    write_word(heap_, ref, 0, count | (negative ? 0x80000000u : 0u));
    for (uint32_t i = 0; i < count; ++i) write_word(heap_, ref, (i + 1) * 4, words[i]);
    return ref;
}

std::vector<uint32_t> Storage::unbox_big_integer(uint32_t ref, bool& negative) const {
    if (!boxed(ref, Kind::BigValue)) throw StorageError{6, "System.InvalidCastException"};
    const auto header = read_word(heap_, ref, 0);
    const auto count = header & 0x7fffffffu;
    if (count > 512) throw StorageError{3, "invalid BigInteger box size"};
    negative = (header >> 31) != 0;
    std::vector<uint32_t> words(count);
    for (uint32_t i = 0; i < count; ++i) words[i] = read_word(heap_, ref, (i + 1) * 4);
    return words;
}

// The wide header preserves the exact managed type test. Coordinates follow
// inline, so a surviving box never borrows the previous invocation's arena.
uint32_t Storage::box_geometry(uint32_t token, const std::array<uint32_t, 16>& words, uint32_t count) {
    if (!count || count > words.size()) throw StorageError{3, "invalid geometry payload"};
    const uint32_t size = 8 + 4 * count;
    charge(allocation_charge + size);
    const auto ref = publish(heap_.allocate(size), wide_box_tag(Kind::GeometryValue));
    write_word(heap_, ref, 0, count);
    write_word(heap_, ref, 4, token);
    for (uint32_t i = 0; i < count; ++i) write_word(heap_, ref, 8 + 4 * i, words[i]);
    return ref;
}

void Storage::read_geometry(uint32_t ref, std::array<uint32_t, 16>& words, uint32_t count) const {
    if (!count || count > words.size() ||
        static_cast<uint32_t>(unbox_i64(ref, Kind::GeometryValue)) != count)
        throw StorageError{3, "invalid geometry payload"};
    for (uint32_t i = 0; i < count; ++i) words[i] = read_word(heap_, ref, 8 + 4 * i);
}

static constexpr uint32_t guid_box_tag = boxed_kind_tag(Kind::GuidValue);

uint32_t Storage::box_guid(const std::array<uint8_t, 16>& bytes) {
    charge(allocation_charge + 16);
    const auto ref = publish(heap_.allocate(16), guid_box_tag);
    for (uint32_t i = 0; i < 16; i += 4) {
        const auto word = uint32_t{bytes[i]} | (uint32_t{bytes[i + 1]} << 8) |
            (uint32_t{bytes[i + 2]} << 16) | (uint32_t{bytes[i + 3]} << 24);
        write_word(heap_, ref, i, word);
    }
    return ref;
}

std::array<uint8_t, 16> Storage::unbox_guid(uint32_t ref) const {
    if (type(ref) != guid_box_tag) throw StorageError{6, "System.InvalidCastException"};
    std::array<uint8_t, 16> result{};
    for (uint32_t i = 0; i < 16; i += 4) {
        const auto word = read_word(heap_, ref, i);
        for (uint32_t j = 0; j < 4; ++j) result[i + j] = static_cast<uint8_t>(word >> (j * 8));
    }
    return result;
}

bool Storage::boxed(uint32_t ref, Kind kind) const {
    if (!ref) return false;
    if (kind == Kind::ComplexValue) return type(ref) == boxed_kind_tag(kind);
    if (kind == Kind::Int128Bits || kind == Kind::UInt128Bits) return type(ref) == boxed_kind_tag(kind);
    if (kind == Kind::BigValue) return type(ref) == boxed_kind_tag(kind);
    if (kind == Kind::GuidValue) return type(ref) == guid_box_tag;
    const auto tag = wide_box(kind) ? wide_box_tag(kind) : box_tag(kind);
    return type(ref) == tag;
}

int32_t Storage::unbox(uint32_t ref, Kind kind) const {
    if (type(ref) != box_tag(kind)) {
        throw StorageError{6, "System.InvalidCastException"};
    }
    int32_t value = 0;
    if (!heap_.read_i32(ref, 0, value)) {
        throw StorageError{3, "invalid boxed payload"};
    }
    return value;
}

void Storage::store_box_payload(uint32_t ref, Kind kind, uint64_t bits) {
    if (!boxed_address::supports({kind}) || !boxed(ref, kind))
        throw StorageError{3, "invalid box address"};
    if (boxed_address::narrow(kind)) {
        const auto value = normalized_payload(interp::signed_bits(static_cast<uint32_t>(bits)), kind);
        if (!heap_.write_i32(ref, 0, value)) throw StorageError{3, "invalid box address write"};
        return;
    }
    write_word(heap_, ref, 0, static_cast<uint32_t>(bits));
    write_word(heap_, ref, 4, static_cast<uint32_t>(bits >> 32));
}

void Storage::set_box(uint32_t ref, int32_t value) {
    if (type(ref) != box_tag(Kind::I32) || !heap_.write_i32(ref, 0, value)) {
        throw StorageError{3, "invalid boxed payload write"};
    }
}

uint32_t Storage::array(int32_t size) {
    if (size < 0) {
        throw StorageError{6, "System.OverflowException"};
    }
    const auto count = static_cast<std::size_t>(size);
    if (count > remaining_ / sizeof(int32_t)) {
        exhausted();
    }
    charge(allocation_charge + count * sizeof(int32_t));
    return publish(heap_.allocate_i32_array(count), 0);
}

uint32_t Storage::empty_array() {
    if (!empty_array_) {
        empty_array_ = array(0);
    }
    return empty_array_;
}

uint32_t Storage::object_array(int32_t size) {
    return object_array(size, 0);
}

uint32_t Storage::object_array(int32_t size, uint32_t identity) {
    if (size < 0) {
        throw StorageError{6, "System.OverflowException"};
    }
    const auto count = static_cast<std::size_t>(size);
    constexpr auto width = sizeof(gc::RefSlot) + sizeof(uint32_t);
    if (count > remaining_ / width) {
        exhausted();
    }
    charge(allocation_charge + count * width);
    std::vector<uint32_t> strings(count);
    const auto id = publish(heap_.allocate_ref_array(count), identity);
    array_strings_.emplace(id, std::move(strings));
    return id;
}

bool Storage::is_object_array(uint32_t ref) const {
    if (linked_arrays_ && linked_arrays_->find(Kind::ObjectArray, ref)) return true;
    return array_strings_.count(ref) != 0;
}

bool Storage::local_i32_vector(uint32_t ref) const {
    if (!ref || (linked_arrays_ && linked_arrays_->gc_array(ref))) return false;
    uint32_t length = 0;
    return heap_.i32_array_length(ref, length);
}

bool Storage::local_object_vector(uint32_t ref) const {
    if (!ref || !array_strings_.count(ref)) return false;
    const auto identity = type(ref);
    return !identity || local_vector_element(identity) || closed_rank(identity) == 1;
}

bool Storage::disjoint_object_vectors(uint32_t source, uint32_t destination) const {
    // Distinct sealed classes cannot overlap. Object and interfaces must
    // instead reach the general assignability / per-element cast path.
    const auto sealed = [&](uint32_t identity) {
        const auto element = reference_element(identity);
        const auto owner = closed_identity(element) ? closed_definition(element) : element;
        const auto found = classes_.find(owner);
        return found != classes_.end() && found->second.type.sealed && !found->second.type.is_interface;
    };
    const auto a = type(source);
    const auto b = type(destination);
    return a != b && sealed(a) && sealed(b);
}

uint32_t Storage::object_vector_element(uint32_t ref) const {
    if (!local_object_vector(ref)) throw StorageError{5, "expected local reference vector"};
    const auto identity = type(ref);
    const auto element = identity ? reference_element(identity) : 0;
    if (identity && !element) throw StorageError{5, "unresolved reference vector element"};
    return element;
}

bool Storage::object_vector_interface(uint32_t ref) const {
    const auto element = object_vector_element(ref);
    if (!element) return false;
    const auto cls = classes_.find(closed_identity(element) ? closed_definition(element) : element);
    if (cls == classes_.end()) throw StorageError{5, "unresolved reference interface"};
    return cls->second.type.is_interface;
}

bool Storage::can_cast_vector(uint32_t source, uint32_t destination) const {
    return local_object_vector(source) && local_object_vector(destination) &&
           accepts({Kind::ObjectArray, type(destination)}, source);
}

bool Storage::matches_vector_slot(uint32_t destination, ObjectElement value) const {
    const auto expected = object_vector_element(destination);
    return !value.bits || !expected || (value.kind == Kind::Object && accepts({Kind::Object, expected}, value.bits));
}

void Storage::copy_object_slots(uint32_t destination, size_t to, uint32_t source, size_t from, size_t count) {
    if (!can_cast_vector(source, destination))
        throw StorageError{3, "invalid bulk reference array owners"};
    const auto& input = array_strings_.at(source);
    auto& output = array_strings_.at(destination);
    // String IDs live outside the heap. Publish the checked GC edges and
    // matching side slots as one operation, with no allocation or poll.
    if (from > input.size() || count > input.size() - from || to > output.size() ||
        count > output.size() - to || !heap_.copy_refs(destination, to, source, from, count))
        throw StorageError{3, "invalid bulk reference array range"};
    if (count) std::memmove(output.data() + to, input.data() + from, count * sizeof(uint32_t));
}

std::size_t Storage::object_index(uint32_t ref, int32_t index) const {
    const auto count = length(ref);
    if (!is_object_array(ref)) {
        throw StorageError{3, "expected an object array"};
    }
    if (index < 0 || index >= count) {
        throw StorageError{6, "System.IndexOutOfRangeException"};
    }
    return static_cast<std::size_t>(index);
}

Storage::ObjectElement Storage::object_element(uint32_t ref, int32_t index) const {
    const auto i = object_index(ref, index);
    return read_object_slot(ref, i * sizeof(gc::RefSlot), array_strings_.at(ref)[i]);
}

Storage::ObjectElement Storage::object_field(uint32_t ref, uint32_t field) const {
    const auto& member = slot(ref, field);
    if (member.type != Type{Kind::Object}) throw StorageError{3, "invalid erased field read"};
    const auto text = erased_object_field(fields_.at(field))
        ? read_word(heap_, ref, member.offset + static_cast<uint32_t>(sizeof(gc::RefSlot))) : 0;
    return read_object_slot(ref, member.offset, text);
}

void Storage::set_object_field(uint32_t ref, uint32_t field, ObjectElement value) {
    const auto& member = slot(ref, field);
    if (member.type != Type{Kind::Object} || !erased_object_field(fields_.at(field)))
        throw StorageError{3, "invalid erased field write"};
    const auto text = write_object_slot(ref, member.offset, value);
    write_word(heap_, ref, member.offset + static_cast<uint32_t>(sizeof(gc::RefSlot)), text);
}

Storage::ObjectElement Storage::read_object_slot(uint32_t ref, std::size_t offset, uint32_t text) const {
    if (text) {
        return {text, Kind::String};
    }
    gc::Ref value = 0;
    if (!heap_.read_ref(ref, offset, value)) {
        throw StorageError{3, "invalid object slot read"};
    }
    if (!value) {
        return {0, Kind::Null};
    }
    const auto id = static_cast<uint32_t>(value);
    const auto tag = type(id);
    if (tag == weak_wrapper_tag) return {read_word(heap_, id, 0), Kind::WeakTarget};
    if (tag == boxed_kind_tag(Kind::Stopwatch)) return {id, Kind::Stopwatch};
    if (is_linked_list_gc_tag(tag)) return {id, Kind::LinkedList};
    if (is_linked_node_gc_tag(tag)) return {id, Kind::LinkedListNode};
    if (tag == lazy_wrapper_tag) return {read_word(heap_, id, 2 * sizeof(gc::RefSlot)), Kind::LazyRef};
    if (is_sorted_set_gc_tag(tag)) return {id, Kind::SortedSet};
    if (is_sorted_rev_gc_tag(tag)) return {id, Kind::SortedSetReverse};
    if (is_sorted_boxed_enum_gc_tag(tag)) return {id, Kind::SortedSetStringEnum};
    return {id, is_array(id) ? Kind::Array : Kind::Object};
}

bool Storage::object_element_assignable(uint32_t ref, ObjectElement value) const {
    const auto identity = type(ref);
    if (!value.bits || !identity) return true;
    const auto expected = reference_element(identity);
    return value.kind == Kind::Object && expected && accepts({Kind::Object, expected}, value.bits);
}

void Storage::set_object_element(uint32_t ref, int32_t index, ObjectElement value) {
    const auto i = object_index(ref, index);
    if (value.kind != Kind::Object && value.kind != Kind::Array && value.kind != Kind::String &&
        value.kind != Kind::Stopwatch &&
        value.kind != Kind::LinkedList && value.kind != Kind::LinkedListNode &&
        value.kind != Kind::SortedSet && value.kind != Kind::SortedSetReverse &&
        value.kind != Kind::SortedSetStringEnum &&
        !(value.kind == Kind::Null && !value.bits)) {
        throw StorageError{5, "unsupported object array element"};
    }
    // Check against the allocated array, not the signature of the current
    // view. Null and bounds checks precede the type test and no edge changes
    // before a successful match.
    if (!object_element_assignable(ref, value)) throw StorageError{6, "System.ArrayTypeMismatchException"};
    array_strings_.at(ref)[i] = write_object_slot(ref, i * sizeof(gc::RefSlot), value);
}

uint32_t Storage::set_exception_element(uint32_t ref, int32_t index) {
    // Check bounds and the actual array type before allocating or changing
    // a slot. An invocation-local exception cannot enter a peer image.
    object_index(ref, index);
    if (type(ref)) throw StorageError{6, "System.ArrayTypeMismatchException"};
    if (!local_object_vector(ref)) throw StorageError{5, "foreign exception array slot"};
    charge(allocation_charge);
    const auto wrapper = publish(heap_.allocate(0), boxed_kind_tag(Kind::Exception));
    set_object_element(ref, index, {wrapper, Kind::Object});
    return wrapper;
}

uint32_t Storage::write_object_slot(uint32_t ref, std::size_t offset, ObjectElement value) {
    if (value.bits && value.kind != Kind::Object && value.kind != Kind::Array &&
        value.kind != Kind::String && value.kind != Kind::Stopwatch &&
        value.kind != Kind::LinkedList && value.kind != Kind::LinkedListNode &&
                value.kind != Kind::SortedSet && value.kind != Kind::SortedSetReverse &&
                value.kind != Kind::SortedSetStringEnum)
        throw StorageError{5, "unsupported Object slot value"};
    const auto text = value.kind == Kind::String ? value.bits : 0;
    if (value.bits && !text) {
        if (value.kind == Kind::Stopwatch && !is_stopwatch(value.bits)) {
            throw StorageError{3, "invalid stopwatch slot type"};
        }
        if (is_object_array(value.bits) || (value.kind == Kind::Array && !is_array(value.bits))) {
            throw StorageError{3, "invalid object slot type"};
        }
    }
    // Clear the old GC edge even when the replacement is an out-of-heap
    // string with the same numeric ID as the old object.
    if (!heap_.write_ref(ref, offset, text ? 0 : value.bits)) {
        throw StorageError{3, "invalid object slot write"};
    }
    return text;
}

uint32_t Storage::type(uint32_t ref) const {
    if (!ref) {
        throw StorageError{6, "System.NullReferenceException"};
    }
    if (linked_arrays_) {
        if (const auto* linked = linked_arrays_->gc_array(ref)) {
            if (linked->projections.empty()) return 0;
            const auto projection = linked->projections.find(image_);
            if (projection == linked->projections.end()) throw StorageError{3, "foreign named array reference"};
            return projection->second.identity;
        }
    }
    const auto it = objects_.find(ref);
    if (it == objects_.end()) {
        throw StorageError{3, "invalid invocation reference"};
    }
    return it->second;
}

bool Storage::is_array(uint32_t ref) const {
    uint32_t count = 0;
    if (linked_arrays_) {
        if (const auto* value = linked_arrays_->gc_array(ref)) return value->kind != Kind::ObjectArray;
    }
    return ref && !type(ref) && heap_.i32_array_length(ref, count);
}

int32_t Storage::length(uint32_t ref) const {
    if (linked_arrays_) {
        if (const auto* value = linked_arrays_->gc_array(ref)) return value->objects->length(ref);
    }
    const auto it = array_strings_.find(ref);
    return it != array_strings_.end() ? static_cast<int32_t>(it->second.size()) : i32_length(ref);
}

int32_t Storage::i32_length(uint32_t ref) const {
    uint32_t count = 0;
    if (linked_arrays_) {
        if (const auto* value = linked_arrays_->gc_array(ref)) return value->objects->i32_length(ref);
    }
    if (type(ref) != 0 || !heap_.i32_array_length(ref, count)) {
        throw StorageError{3, "expected an i32 array"};
    }
    return static_cast<int32_t>(count);
}

std::size_t Storage::element_offset(uint32_t ref, int32_t index) const {
    const auto count = i32_length(ref);
    if (index < 0 || index >= count) {
        throw StorageError{6, "System.IndexOutOfRangeException"};
    }
    return static_cast<std::size_t>(index) * sizeof(int32_t);
}

int32_t Storage::element(uint32_t ref, int32_t index) const {
    int32_t value = 0;
    if (!heap_.read_i32(ref, element_offset(ref, index), value)) {
        throw StorageError{3, "invalid array read"};
    }
    return value;
}

void Storage::set_element(uint32_t ref, int32_t index, int32_t value) {
    if (!heap_.write_i32(ref, element_offset(ref, index), value)) {
        throw StorageError{3, "invalid array write"};
    }
}

void Storage::copy(uint32_t src, int32_t src_index, uint32_t dest, int32_t dest_index,
                   int32_t count) {
    if (!src || !dest) {
        throw StorageError{6, "System.ArgumentNullException"};
    }
    // System.Array checks the entire source range before the destination
    // index. Validate both before any mutation, including same-array copies.
    check_array_range(i32_length(src), src_index, count);
    check_array_range(i32_length(dest), dest_index, count);
    if (src == dest && src_index == dest_index) {
        return;
    }
    // Stay within the GC's scalar access API. Copy backwards for rightward
    // overlap so writes cannot destroy elements still needed by the loop.
    const bool backwards = src == dest && dest_index > src_index && dest_index - src_index < count;
    for (int32_t i = 0; i < count; ++i) {
        const auto delta = backwards ? count - 1 - i : i;
        const auto from = static_cast<std::size_t>(src_index + delta) * sizeof(int32_t);
        const auto to = static_cast<std::size_t>(dest_index + delta) * sizeof(int32_t);
        int32_t value = 0;
        if (!heap_.read_i32(src, from, value) || !heap_.write_i32(dest, to, value)) {
            throw StorageError{3, "invalid array copy"};
        }
    }
}

int32_t Storage::array_argument_length(uint32_t ref) const {
    if (!ref) {
        throw StorageError{6, "System.ArgumentNullException"};
    }
    return i32_length(ref);
}

void Storage::fill_range(uint32_t ref, int32_t value, int32_t start, int32_t count) {
    for (int32_t i = 0; i < count; ++i) {
        const auto offset = static_cast<std::size_t>(start + i) * sizeof(int32_t);
        if (!heap_.write_i32(ref, offset, value)) {
            throw StorageError{3, "invalid array fill"};
        }
    }
}

void Storage::clear(uint32_t ref, int32_t index, int32_t count) {
    const auto size = array_argument_length(ref);
    if (index < 0 || count < 0 || index > size || count > size - index) {
        throw StorageError{6, "System.IndexOutOfRangeException"};
    }
    fill_range(ref, 0, index, count);
}

void Storage::clear(uint32_t ref) {
    fill_range(ref, 0, 0, array_argument_length(ref));
}

void Storage::fill(uint32_t ref, int32_t value) {
    fill_range(ref, value, 0, array_argument_length(ref));
}

void Storage::fill(uint32_t ref, int32_t value, int32_t start, int32_t count) {
    const auto size = array_argument_length(ref);
    if (start < 0 || start > size || count < 0 || count > size - start) {
        invalid_array_argument();
    }
    fill_range(ref, value, start, count);
}

int32_t Storage::index_of(uint32_t ref, int32_t value, int32_t start,
                          std::optional<int32_t> count) const {
    const auto size = array_argument_length(ref);
    if (start < 0 || start > size) {
        invalid_array_argument();
    }
    const auto available = size - start;
    const auto n = count.value_or(available);
    if (n < 0 || n > available) {
        invalid_array_argument();
    }
    return find_value(heap_, ref, value, start, n, false);
}

int32_t Storage::last_index_of(uint32_t ref, int32_t value, std::optional<int32_t> start,
                               std::optional<int32_t> count) const {
    const auto size = array_argument_length(ref);
    const auto index = start.value_or(size - 1);
    if (!size) {
        // .NET accepts both -1 and 0 on an empty array with a zero count.
        if ((index != -1 && index != 0) || count.value_or(0) != 0) {
            invalid_array_argument();
        }
        return -1;
    }
    if (index < 0 || index >= size) {
        invalid_array_argument();
    }
    const auto n = count.value_or(index + 1);
    if (n < 0 || n > index + 1) {
        invalid_array_argument();
    }
    return find_value(heap_, ref, value, index, n, true);
}

void Storage::reverse(uint32_t ref, int32_t index, int32_t count) {
    if (!ref) {
        throw StorageError{6, "System.ArgumentNullException"};
    }
    check_array_range(i32_length(ref), index, count);
    for (int32_t i = 0; i < count / 2; ++i) {
        const auto left = static_cast<std::size_t>(index + i) * sizeof(int32_t);
        const auto right = static_cast<std::size_t>(index + count - 1 - i) * sizeof(int32_t);
        int32_t first = 0;
        int32_t last = 0;
        if (!heap_.read_i32(ref, left, first) || !heap_.read_i32(ref, right, last) ||
            !heap_.write_i32(ref, left, last) || !heap_.write_i32(ref, right, first)) {
            throw StorageError{3, "invalid array reverse"};
        }
    }
}

void Storage::reverse(uint32_t ref) {
    reverse(ref, 0, ref ? i32_length(ref) : 0);
}

const Storage::Slot& Storage::slot(uint32_t ref, uint32_t field) const {
    const auto descriptor = layouts_.find(type(ref));
    if (descriptor == layouts_.end()) {
        throw StorageError{3, "expected an instance receiver"};
    }
    const auto& slots = descriptor->second.slots;
    const auto found = slots.find(field);
    if (found == slots.end()) {
        throw StorageError{3, "field is not part of the instance"};
    }
    return found->second;
}

bool Storage::array_accepts(uint32_t ref, uint32_t expected) const {
    if (!is_object_array(ref)) return false;
    const auto identity = type(ref);
    if (!expected || expected == identity) return true;
    const auto target = named_vector_element(expected);
    const auto source = reference_element(identity);
    if (!target || !source) return false;
    if ((target >> 24) == 1) {
        const auto* linked = linked_arrays_ ? linked_arrays_->gc_array(ref) : nullptr;
        if (linked && (source >> 24) == 1) {
            const auto& views = linked->projections.at(image_).views;
            return std::binary_search(views.begin(), views.end(), expected);
        }
    }
    return vector_element_match(target, source, [&](uint32_t key) -> const Class* {
        const auto found = classes_.find(key);
        return found == classes_.end() ? nullptr : &found->second.type;
    });
}

std::vector<uint32_t> Storage::sorted_set_edges(uint32_t id, uint32_t tag) const {
    std::vector<uint32_t> out;
    SortedSetStorage::visit_gc_references(*this, id, tag, [&](uint32_t child) { out.push_back(child); });
    return out;
}

bool Storage::accepts(Type expected, uint32_t ref) const {
    if (expected.kind == Kind::Stopwatch) return is_stopwatch(ref);
    if (expected.kind == Kind::ObjectArray) return array_accepts(ref, expected.token);
    if (is_object_array(ref)) return false;
    if (expected.kind == Kind::LinkedList || expected.kind == Kind::LinkedListNode) {
        return type(ref) == linked_list_gc_tag(expected.kind, expected.token);
    }
    if (expected.kind == Kind::Array) {
        return is_array(ref);
    }
    auto actual = type(ref);
    if (expected.kind == Kind::SortedSet) {
        return is_sorted_set_gc_tag(actual) && sorted_set_tag_element(actual) == expected.token;
    }
    if (expected.kind == Kind::IntSortedSet) {
        return is_sorted_set_gc_tag(actual) && sorted_set_tag_element(actual) == 8u;
    }
    if (expected.kind == Kind::SortedSetReverse) {
        return is_sorted_rev_gc_tag(actual);
    }
    if (!expected.token) {
        return true;
    }
    while (actual) {
        if (actual == expected.token) {
            return true;
        }
        const auto cls = classes_.find(closed_identity(actual) ? closed_definition(actual) : actual);
        if (cls == classes_.end()) {
            return false;
        }
        if (observer_contract(cls->second.type, expected)) return true;
        const auto& interfaces = cls->second.type.interfaces;
        if (std::binary_search(interfaces.begin(), interfaces.end(), expected.token)) {
            return true;
        }
        actual = cls->second.type.base;
    }
    return false;
}

std::array<uint32_t, 4> Storage::read_decimal(uint32_t ref, uint32_t field) const {
    const auto& member = slot(ref, field);
    if (member.type != Type{Kind::Decimal}) throw StorageError{3, "expected a Decimal field"};
    std::array<uint32_t, 4> words{};
    for (uint32_t i = 0; i < words.size(); ++i)
        words[i] = read_word(heap_, ref, member.offset + 4 * i);
    return words;
}

void Storage::write_decimal(uint32_t ref, uint32_t field, const std::array<uint32_t, 4>& words) {
    const auto& member = slot(ref, field);
    if (member.type != Type{Kind::Decimal}) throw StorageError{3, "expected a Decimal field"};
    for (uint32_t i = 0; i < words.size(); ++i)
        write_word(heap_, ref, member.offset + 4 * i, words[i]);
}

uint32_t Storage::read(uint32_t ref, uint32_t field) const {
    const auto& member = slot(ref, field);
    if (member.type.kind == Kind::IntList) throw StorageError{3, "expected managed list read"};
    if (reference(member.type.kind) || member.type.kind == Kind::WeakTarget || member.type.kind == Kind::LazyRef) {
        gc::Ref target = 0;
        if (!heap_.read_ref(ref, member.offset, target)) {
            throw StorageError{3, "invalid reference field read"};
        }
        // An escaping weak wrapper is a normal heap edge. Its opaque
        // descriptor is never an edge to the target.
        if (target && member.type.kind == Kind::WeakTarget) return read_word(heap_, target, 0);
        if (target && member.type.kind == Kind::LazyRef) return read_word(heap_, target, 2 * sizeof(gc::RefSlot));
        return static_cast<uint32_t>(target);
    }
    if (member.type.kind == Kind::Decimal || bit_field(member.type.kind)) {
        throw StorageError{3, "wide field requires a bit-preserving read"};
    }
    return read_word(heap_, ref, member.offset);
}

gc::Ref ManagedRoots::materialize(WeakSlot& slot) {
    if (slot.wrapper) return slot.wrapper;
    storage_.charge(allocation_charge + sizeof(uint32_t));
    const auto object = storage_.publish(heap_.allocate(sizeof(uint32_t)), weak_wrapper_tag);
    write_word(heap_, object, 0, slot.descriptor);
    const auto monitor = heap_.retain(object, gc::RootKind::Weak);
    if (!monitor.id) exhausted();
    slot.wrapper = object;
    slot.monitor = monitor;
    return object;
}

void ManagedRoots::write_field(Storage& storage, uint32_t owner, uint32_t field, uint32_t descriptor) {
    const auto& member = storage.slot(owner, field);
    if (&storage != &storage_ || (member.type != Type{Kind::Object} &&
        (member.type.kind != Kind::WeakTarget || (descriptor && wrapper_type(descriptor) != member.type))))
        throw StorageError{3, "invalid weak wrapper field"};
    auto* slot = descriptor ? &weak_[weak_index(descriptor)] : nullptr;
    const auto wrapper = slot ? materialize(*slot) : 0;
    if (member.type == Type{Kind::Object} && erased_object_field(storage.fields_.at(field))) {
        // The erased field can still hold the string tag of its previous value.
        storage.set_object_field(owner, field, {static_cast<uint32_t>(wrapper), Kind::Object});
    } else if (!heap_.write_ref(owner, member.offset, wrapper)) {
        throw StorageError{3, "invalid weak wrapper store"};
    }
    if (slot) slot->escaped = true;
}

void ManagedRoots::write_element(uint32_t array, int32_t index, uint32_t descriptor) {
    const auto i = storage_.object_index(array, index);
    const auto identity = storage_.type(array);
    auto& slot = weak_[weak_index(descriptor)];
    // Bounds and covariance checks must precede materialization and any
    // mutation, including the out-of-heap string tag in an Object[] view.
    if (identity && root_bind::wrapper_element({Kind::ObjectArray, identity}) != wrapper_type(descriptor))
        throw StorageError{6, "System.ArrayTypeMismatchException"};
    if (!heap_.write_ref(array, i * sizeof(gc::RefSlot), materialize(slot)))
        throw StorageError{3, "invalid weak wrapper array store"};
    storage_.array_strings_.at(array)[i] = 0;
    slot.escaped = true;
}

void Storage::write_task_source(uint32_t ref, uint32_t field, uint32_t cookie, uint32_t state) {
    const auto& member = slot(ref, field);
    if (member.type.kind != Kind::TaskSource || (!cookie && state))
        throw StorageError{3, "invalid task source field"};
    const auto edge = member.offset + static_cast<uint32_t>(sizeof(gc::RefSlot));
    if (!heap_.write_ref(ref, edge, state)) throw StorageError{3, "invalid task state edge"};
    write_word(heap_, ref, member.offset, cookie);
}

void Storage::write(uint32_t ref, uint32_t field, uint32_t bits) {
    const auto& member = slot(ref, field);
    if (member.type.kind == Kind::IntList) throw StorageError{3, "expected managed list store"};
    if (member.type.kind == Kind::TaskSource) throw StorageError{3, "expected task source store"};
    if (member.type.kind == Kind::WeakTarget) throw StorageError{3, "expected weak wrapper store"};
    if (member.type.kind == Kind::LazyRef) throw StorageError{3, "expected lazy wrapper store"};
    if (reference(member.type.kind)) {
        if ((bits && !accepts(member.type, bits)) ||
            !heap_.write_ref(ref, member.offset, bits)) {
            throw StorageError{3, "invalid reference field write"};
        }
    } else if (member.type.kind == Kind::Decimal || bit_field(member.type.kind)) {
        throw StorageError{3, "wide field requires a bit-preserving write"};
    } else {
        // A narrow scalar occupies a private word in auto-layout objects.
        // Store its CLI stack representation without changing adjacent roots.
        if (member.type.kind == Kind::I32 &&
            member.type.token >= static_cast<uint32_t>(metadata::ElementType::Boolean) &&
            member.type.token <= static_cast<uint32_t>(metadata::ElementType::U2)) {
            bits = static_cast<uint32_t>(linked_narrow(static_cast<uint8_t>(member.type.token), bits));
        }
        write_word(heap_, ref, member.offset, bits);
    }
}

uint64_t Storage::read_bits(uint32_t ref, uint32_t field) const {
    const auto& member = slot(ref, field);
    if (!bit_field(member.type.kind)) {
        throw StorageError{3, "expected an I64, F32 or F64 field"};
    }
    const uint64_t low = read_word(heap_, ref, member.offset);
    if (member.type.kind == Kind::F32) {
        return low;
    }
    const uint64_t high = read_word(heap_, ref, member.offset + 4);
    return low | (high << 32);
}

void Storage::write_bits(uint32_t ref, uint32_t field, uint64_t bits) {
    const auto& member = slot(ref, field);
    if (!bit_field(member.type.kind)) {
        throw StorageError{3, "expected an I64, F32 or F64 field"};
    }
    // The heap accepts 32-bit scalar operations only. Preflight the upper
    // word before changing the lower one. Heap ownership is exclusive and
    // layout is immutable throughout this operation.
    if (member.type.kind != Kind::F32) {
        (void)read_word(heap_, ref, member.offset + 4);
    }
    write_word(heap_, ref, member.offset, static_cast<uint32_t>(bits));
    if (member.type.kind != Kind::F32) {
        write_word(heap_, ref, member.offset + 4, static_cast<uint32_t>(bits >> 32));
    }
}

uint32_t Storage::new_stopwatch() {
    charge(allocation_charge + 24);
    return publish(heap_.allocate(24), boxed_kind_tag(Kind::Stopwatch));
}

bool Storage::is_stopwatch(uint32_t ref) const {
    if (!ref) return false;
    const auto it = objects_.find(ref);
    return it != objects_.end() && it->second == boxed_kind_tag(Kind::Stopwatch);
}

uint64_t Storage::read_stopwatch_i64(uint32_t ref, uint32_t index) const {
    if (index >= 2 || !is_stopwatch(ref)) {
        throw StorageError{3, "invalid stopwatch i64 read"};
    }
    const uint32_t offset = index * 8u;
    const uint64_t low = read_word(heap_, ref, offset);
    const uint64_t high = read_word(heap_, ref, offset + 4u);
    return low | (high << 32);
}

void Storage::write_stopwatch_i64(uint32_t ref, uint32_t index, uint64_t value) {
    if (index >= 2 || !is_stopwatch(ref)) {
        throw StorageError{3, "invalid stopwatch i64 write"};
    }
    const uint32_t offset = index * 8u;
    write_word(heap_, ref, offset, static_cast<uint32_t>(value));
    write_word(heap_, ref, offset + 4u, static_cast<uint32_t>(value >> 32));
}

bool Storage::read_stopwatch_bool(uint32_t ref) const {
    if (!is_stopwatch(ref)) {
        throw StorageError{3, "invalid stopwatch bool read"};
    }
    return read_word(heap_, ref, 16u) != 0;
}

void Storage::write_stopwatch_bool(uint32_t ref, bool value) {
    if (!is_stopwatch(ref)) {
        throw StorageError{3, "invalid stopwatch bool write"};
    }
    write_word(heap_, ref, 16u, value ? 1u : 0u);
}

uint32_t Storage::create_lazy_wrapper(uint32_t lazy_id) {
    constexpr uint32_t slot = static_cast<uint32_t>(sizeof(gc::RefSlot));
    constexpr uint32_t size = 2u * slot + static_cast<uint32_t>(sizeof(uint32_t));
    charge(allocation_charge + size);
    const auto ref = publish(heap_.allocate(size, {0u, slot}), lazy_wrapper_tag);
    write_word(heap_, ref, 2u * slot, lazy_id);
    return ref;
}

void Storage::set_lazy_value_ref(uint32_t wrapper, uint32_t value_ref) {
    if (!wrapper || type(wrapper) != lazy_wrapper_tag) throw StorageError{3, "invalid lazy wrapper"};
    if (!heap_.write_ref(wrapper, 0u, value_ref)) throw StorageError{3, "invalid lazy value ref write"};
}

void Storage::set_lazy_state_ref(uint32_t wrapper, uint32_t state_ref) {
    if (!wrapper || type(wrapper) != lazy_wrapper_tag) throw StorageError{3, "invalid lazy wrapper"};
    if (!heap_.write_ref(wrapper, static_cast<uint32_t>(sizeof(gc::RefSlot)), state_ref))
        throw StorageError{3, "invalid lazy state ref write"};
}

uint32_t Storage::read_lazy_id(uint32_t wrapper) const {
    if (!wrapper || type(wrapper) != lazy_wrapper_tag) throw StorageError{3, "invalid lazy wrapper"};
    return read_word(heap_, wrapper, 2u * static_cast<uint32_t>(sizeof(gc::RefSlot)));
}

bool Storage::is_lazy_wrapper(uint32_t ref) const {
    return ref != 0u && objects_.count(ref) != 0u && type(ref) == lazy_wrapper_tag;
}

void Storage::write_lazy_field(uint32_t owner, uint32_t field, uint32_t wrapper) {
    const auto& member = slot(owner, field);
    if (member.type != Type{Kind::Object} && member.type.kind != Kind::LazyRef)
        throw StorageError{3, "invalid lazy field store"};
    if (wrapper && type(wrapper) != lazy_wrapper_tag) throw StorageError{3, "invalid lazy wrapper"};
    if (member.type == Type{Kind::Object} && erased_object_field(fields_.at(field))) {
        set_object_field(owner, field, {wrapper, wrapper ? Kind::Object : Kind::Null});
    } else if (!heap_.write_ref(owner, member.offset, wrapper)) {
        throw StorageError{3, "invalid lazy reference store"};
    }
}

void Storage::write_lazy_element(uint32_t array, int32_t index, uint32_t wrapper) {
    const auto i = object_index(array, index);
    if (type(array)) throw StorageError{6, "System.ArrayTypeMismatchException"};
    if (wrapper && type(wrapper) != lazy_wrapper_tag) throw StorageError{3, "invalid lazy wrapper"};
    if (!heap_.write_ref(array, i * sizeof(gc::RefSlot), wrapper))
        throw StorageError{3, "invalid lazy array store"};
    array_strings_.at(array)[i] = 0;
}

}  // namespace novaclr::vm::typed
