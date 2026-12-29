#include "vm/typed/value_layout.h"

#include "metadata/type_spec.h"
#include "vm/typed/array_identity.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <numeric>
#include <set>
#include <utility>

namespace novaclr::vm::typed {
namespace {

using bcl::net10::TypeLayout;
using metadata::ElementType;
using metadata::ParseError;
constexpr size_t type_ref = 1, type_def = 2, field = 4, member_ref = 10, custom_attribute = 12;
constexpr size_t class_layout = 15, field_layout = 16, generic_param = 42;
constexpr uint32_t max_size = 1024 * 1024;
constexpr uint32_t slot_size = sizeof(gc::RefSlot);

struct Shape {
    uint32_t size;
    uint32_t alignment;
    bool nested;
    std::vector<uint32_t> refs;
};

uint32_t aligned(uint32_t size, uint32_t alignment) {
    // Payloads never exceed 1 MiB. Alignment is a power of two up to 8.
    return (size + alignment - 1) & ~(alignment - 1);
}

struct Member {
    Shape shape;
    uint32_t rid;
    size_t at;
};

struct Description {
    TypeLayout layout;
    bool is_enum = false;
    bool integer_storage = true;
    bool numeric_storage = true;
    bool pool_storage = true;
    bool static_storage = true;
    bool array_element = false;
    bool byref_like = false;
    std::vector<ValueMember> members;
};

class Builder {
public:
    using Active = std::set<std::pair<const metadata::Image*, uint32_t>>;
    explicit Builder(const metadata::Image& image, const ValueLayout::Children* children = nullptr,
                     const ValueLayout::Resolver* resolver = nullptr, Active* shared_active = nullptr)
        : image_(image), pe_(image.bytes), tables_(pe_), children_(children), resolver_(resolver),
          active_(shared_active ? *shared_active : owned_active_) {}

    const Description& build(uint32_t token, size_t depth = 0) {
        // Keep the closed identity on the physical layout. Only table reads
        // use the open TypeDef, never the compact execution token.
        const bool pair = (token >> 24) == (closed_tag >> 24) && closed_pair_value(token) &&
                          closed_pair_arg0(token) && closed_pair_arg1(token);
        const auto tag = (token >> 19) & 31u;
        const bool closed = pair || ((token >> 24) == (closed_tag >> 24) && closed_argument(tag));
        const uint32_t arity = pair ? 2u : (closed ? 1u : 0u);
        const auto definition = closed ? closed_definition(token) : token;
        const auto rid = definition & 0xffffffu;
        if ((definition >> 24) != type_def || rid <= 1 || rid > tables_.count(type_def)) {
            throw ParseError{3, tables_.count_offset(type_def), "invalid value type token"};
        }
        const size_t at = tables_.offset(type_def, rid, 0);
        if (depth >= 64) {
            throw ParseError{7, at, "value layout depth limit"};
        }
        const std::pair<const metadata::Image*, uint32_t> active_key{&image_, token};
        if (active_.count(active_key)) {
            throw ParseError{3, at, "recursive value type"};
        }
        const auto found = cache_.find(token);
        if (found != cache_.end()) {
            return found->second;
        }
        active_.insert(active_key);
        Description result;
        auto& layout = result.layout;
        const auto flags = tables_.get(type_def, rid, 0);
        const auto base = tables_.get(type_def, rid, 3);
        result.is_enum = runtime(base, "Enum");
        if ((!result.is_enum && !runtime(base, "ValueType")) || (flags & 0x11a0) != 0x100) {
            throw ParseError{5, at, "expected local sealed System.ValueType or System.Enum"};
        }
        const auto kind = flags & 0x18;
        result.array_element = (kind == 0x08 || kind == 0x10) && !result.is_enum;
        if (kind == 0x18) {
            throw ParseError{3, at, "invalid layout flags"};
        }
        if (kind == 0 && !result.is_enum) {
            throw ParseError{5, at, "auto layout value type"};
        }
        if (closed && (kind != 0x08 || result.is_enum))
            throw ParseError{5, at, "expected sequential generic value type"};
        result.byref_like = inspect_special_types(rid, arity);
        if (result.byref_like) {
            result.array_element = false;
            result.static_storage = false;
        }
        const auto ns = tables_.string(tables_.get(type_def, rid, 2));
        const auto name = tables_.string(tables_.get(type_def, rid, 1));
        charge(image_.assembly_identity.size() + ns.size() + name.size() + 256, at);
        layout.assembly = image_.assembly_identity;
        layout.mvid = image_.mvid;
        layout.name = ns;
        if (!layout.name.empty()) {
            layout.name += '.';
        }
        layout.name += name;
        layout.base = result.is_enum ? "System.Enum" : "System.ValueType";
        layout.token = token;
        layout.before_field_init = (flags & 0x100000) != 0;
        const auto end = [&](size_t col, size_t table) {
            return rid == tables_.count(type_def) ? tables_.count(table) + 1 :
                                                   tables_.get(type_def, rid + 1, col);
        };
        for (auto method = tables_.get(type_def, rid, 5); method < end(5, 6); ++method) {
            if (tables_.string(tables_.get(6, method, 3)) == ".cctor") {
                layout.has_initializer = true;
            }
        }
        const auto first = tables_.get(type_def, rid, 4);
        const auto limit = end(4, field);
        const uint8_t arg_tags[2] = {
            pair ? closed_pair_arg_tag(closed_pair_arg0(token)) : static_cast<uint8_t>(closed ? tag : 0u),
            pair ? closed_pair_arg_tag(closed_pair_arg1(token)) : uint8_t{0}
        };
        const auto members = fields(result, first, limit, depth, arity, arg_tags);
        place(layout, members, rid, first, limit, kind == 0x10);
        if (kind == 0x10 && !layout.reference_offsets.empty()) {
            // Placement has already rejected scalar overlap and misalignment.
            // A shared reference slot between two projections could change its
            // declared type. Keep such aliases out of the typed value pool.
            size_t declared_slots = 0;
            for (const auto& member : members) declared_slots += member.shape.refs.size();
            result.pool_storage &= declared_slots == layout.reference_offsets.size();
        }
        for (size_t i = 0; i < result.members.size(); ++i) {
            result.members[i].offset = layout.fields[i].offset_bytes;
        }
        active_.erase(active_key);
        return cache_.emplace(token, std::move(result)).first->second;
    }

private:
    bool runtime(uint32_t coded, std::string_view name) const {
        return (coded & 3) == 1 &&
            bcl::net10::is_runtime_ref(tables_, coded >> 2, image_.bytes, "System", name);
    }

    void charge(size_t amount, size_t at) {
        if (amount > remaining_) {
            throw ParseError{7, at, "value layout expansion limit"};
        }
        remaining_ -= amount;
    }

    bool inspect_special_types(uint32_t rid, uint32_t arity) {
        charge(tables_.count(generic_param) + tables_.count(custom_attribute),
               tables_.offset(type_def, rid, 0));
        uint32_t found_mask = 0;
        uint32_t count = 0;
        for (uint32_t row = 1; row <= tables_.count(generic_param); ++row) {
            if (tables_.get(generic_param, row, 2) == (rid << 1)) {
                const auto index = tables_.get(generic_param, row, 0);
                if (!arity || index >= arity || (found_mask & (1u << index)))
                    throw ParseError{5, tables_.offset(generic_param, row, 2), "generic value layout"};
                found_mask |= 1u << index;
                ++count;
            }
        }
        if (count != arity)
            throw ParseError{3, tables_.offset(type_def, rid, 0), "invalid value layout arity"};
        bool is_byref_like = false;
        for (uint32_t row = 1; row <= tables_.count(custom_attribute); ++row) {
            if (tables_.get(custom_attribute, row, 0) != ((rid << 5) | 3)) {
                continue;
            }
            const auto ctor = tables_.get(custom_attribute, row, 1);
            if ((ctor & 7) != 3) {
                continue;
            }
            const auto parent = tables_.get(member_ref, ctor >> 3, 0);
            if ((parent & 7) != 1) {
                continue;
            }
            const auto name = tables_.string(tables_.get(type_ref, parent >> 3, 1));
            if (tables_.string(tables_.get(type_ref, parent >> 3, 2)) != "System.Runtime.CompilerServices") {
                continue;
            }
            if (name == "InlineArrayAttribute") {
                throw ParseError{5, tables_.offset(custom_attribute, row, 1), "special value layout"};
            }
            if (name == "IsByRefLikeAttribute") {
                if (arity) {
                    throw ParseError{5, tables_.offset(custom_attribute, row, 1), "generic byref-like layout"};
                }
                is_byref_like = true;
            }
        }
        return is_byref_like;
    }

    bool is_span_field(const metadata::TypeNode& node) const {
        using E = ElementType;
        if (node.kind != E::GenericInst || node.children.size() != 2) return false;
        const auto& owner = node.children[0];
        if (owner.kind != E::ValueType || (owner.type_token >> 24) != type_ref) return false;
        const auto coded = ((owner.type_token & 0xffffffu) << 2) | 1u;
        const bool rw = runtime(coded, "Span`1");
        const bool ro = !rw && runtime(coded, "ReadOnlySpan`1");
        if (!rw && !ro) return false;
        const auto& elem = node.children[1];
        switch (elem.kind) {
        case E::Boolean: case E::Char: case E::I1: case E::U1:
        case E::I2: case E::U2: case E::I4: case E::I8: case E::U8:
        case E::R4: case E::R8:
            return true;
        case E::String: case E::Object:
            return ro;
        default:
            return false;
        }
    }

    Shape shape(const metadata::TypeNode& node, size_t depth, bool allow_byref_like) {
        using E = ElementType;
        switch (node.kind) {
        case E::Boolean: case E::I1: case E::U1: return {1, 1, false, {}};
        case E::Char: case E::I2: case E::U2: return {2, 2, false, {}};
        case E::I4: case E::U4: case E::R4: return {4, 4, false, {}};
        case E::I8: case E::U8: case E::R8: return {8, 8, false, {}};
        case E::NativeInt: case E::NativeUInt: return {slot_size, slot_size, false, {}};
        case E::GenericInst:
            if (is_span_field(node)) {
                if (!allow_byref_like)
                    throw ParseError{3, node.file_offset, "byref-like field in non-byref-like struct"};
                return {8, 8, false, {}};
            }
            if (reference_field(node) == ReferenceField::WeakTarget)
                return {slot_size, slot_size, false, {0}};
            throw ParseError{5, node.file_offset, "unsupported generic value field signature"};
        case E::Class:
            if ((node.type_token >> 24) == type_def) {
                const auto base = tables_.get(type_def, node.type_token & 0xffffffu, 3);
                if (runtime(base, "ValueType") || runtime(base, "Enum")) {
                    throw ParseError{3, node.file_offset, "class signature targets value type"};
                }
            }
            [[fallthrough]];
        case E::String: case E::Object: case E::SzArray: case E::Array:
            return {slot_size, slot_size, false, {0}};
        case E::ValueType: {
            const bool local = (node.type_token >> 24) == type_def;
            if (!local && !cache_.count(node.type_token)) {
                if (resolver_ && *resolver_) {
                    const auto child = (*resolver_)(image_, node.type_token, false);
                    if (!child.first)
                        throw ParseError{5, node.file_offset, "external value layout"};
                    Builder source(*child.first, nullptr, resolver_, &active_);
                    const auto before = source.remaining_;
                    const auto& value = source.build(child.second, depth + 1);
                    if (!value.pool_storage || (!value.array_element && !value.is_enum))
                        throw ParseError{5, node.file_offset, "unsupported external value layout"};
                    charge(before - source.remaining_, node.file_offset);
                    cache_.emplace(node.type_token, value);
                } else {
                    if (!children_ || !children_->count(node.type_token))
                        throw ParseError{5, node.file_offset, "external value layout"};
                    const auto& child = children_->at(node.type_token);
                    // This builder has no external edges. Recursive imports cannot
                    // start another walk or reset the value depth limit.
                    if (!child.first || child.first == &image_)
                        throw ParseError{3, node.file_offset, "invalid external value image"};
                    Builder source(*child.first);
                    const auto before = source.remaining_;
                    const auto& value = source.build(child.second, depth + 1);
                    if (!value.static_storage || !value.array_element || !value.pool_storage)
                        throw ParseError{5, node.file_offset, "unsupported external static value"};
                    charge(before - source.remaining_, node.file_offset);
                    cache_.emplace(node.type_token, value);
                }
            }
            const auto& nested = local ? build(node.type_token, depth + 1) : cache_.at(node.type_token);
            if (nested.byref_like && !allow_byref_like)
                throw ParseError{3, node.file_offset, "byref-like field in non-byref-like struct"};
            const auto& layout = nested.layout;
            charge(layout.reference_offsets.size() * sizeof(uint32_t), node.file_offset);
            return {layout.size_bytes, layout.alignment_bytes, !nested.is_enum, layout.reference_offsets};
        }
        default: throw ParseError{5, node.file_offset, "unsupported value field signature"};
        }
    }

    // The precise projection and visibility are checked by Module::field.
    static bool local_reference(const metadata::TypeNode& node) {
        using E = ElementType;
        const auto& head = node.kind == E::GenericInst && node.children.size() == 2 ?
            node.children.front() : node;
        return head.kind == E::Class && (head.type_token >> 24) == type_def;
    }

    // Every field is covered even when a plan only copies the enclosing
    // value. Erased Object may contain a per-call box. Weak and delegate
    // descriptors need additional lifetime protocols and stay out of statics.
    bool static_reference(ReferenceField field_kind, const metadata::TypeNode& node) const {
        if (field_kind == ReferenceField::String || field_kind == ReferenceField::Array) return true;
        if (field_kind == ReferenceField::ReferenceVector) return local_reference(node.children.front());
        if (field_kind != ReferenceField::Local) return false;
        if ((node.type_token >> 24) != type_def) return false;
        const auto row = node.type_token & 0xffffffu;
        const auto base = tables_.get(type_def, row, 3);
        return !(tables_.get(type_def, row, 0) & 0x20u) && !runtime(base, "MulticastDelegate") &&
               !runtime(base, "Delegate");
    }

    ReferenceField reference_field(const metadata::TypeNode& node) const {
        using E = ElementType;
        switch (node.kind) {
        case E::Object: return ReferenceField::Object;
        case E::String: return ReferenceField::String;
        case E::SzArray: {
            if (node.children.size() != 1) return ReferenceField::Unsupported;
            const auto& item = node.children.front();
            if (item.kind == E::I4) return ReferenceField::Array;
            // A typed reference vector stores one heap ID in a value. The
            // bound FieldDef supplies its exact element type and constraints.
            // Object[] also lives on the traced heap. Unlike a local class
            // vector it is excluded by static_reference above.
            if (item.kind == E::Object || local_reference(item)) return ReferenceField::ReferenceVector;
            if ((item.kind == E::GenericInst || item.kind == E::Class) &&
                reference_field(item) == ReferenceField::WeakTarget)
                return ReferenceField::ReferenceVector;
            return ReferenceField::Unsupported;
        }
        case E::GenericInst: {
            if (is_span_field(node)) return ReferenceField::Span;
            // Layout only classifies the slot. Module::field also checks
            // the local target and binds the exact WeakReference<T> identity.
            if (node.children.size() != 2) return ReferenceField::Unsupported;
            const auto& owner = node.children[0];
            const auto& target = node.children[1];
            if (owner.kind != E::Class || (owner.type_token >> 24) != type_ref ||
                !runtime(((owner.type_token & 0xffffffu) << 2) | 1, "WeakReference`1"))
                return ReferenceField::Unsupported;
            if (target.kind == E::Object || target.kind == E::String || local_reference(target) ||
                (target.kind == E::Class && reference_field(target) == ReferenceField::WeakTarget) ||
                (target.kind == E::SzArray && target.children.size() == 1 &&
                 (target.children.front().kind == E::I4 || target.children.front().kind == E::U4 ||
                  target.children.front().kind == E::R4 || target.children.front().kind == E::Object)))
                return ReferenceField::WeakTarget;
            return ReferenceField::Unsupported;
        }
        case E::Class: {
            const auto table = node.type_token >> 24;
            if (table == type_def) return ReferenceField::Local;
            if (table != type_ref) return ReferenceField::Unsupported;
            const auto coded = ((node.type_token & 0xffffffu) << 2) | 1;
            if (runtime(coded, "Object")) return ReferenceField::Object;
            if (runtime(coded, "String")) return ReferenceField::String;
            if (runtime(coded, "WeakReference")) return ReferenceField::WeakTarget;
            if (runtime(coded, "Action") || runtime(coded, "Delegate") ||
                runtime(coded, "MulticastDelegate")) {
                return ReferenceField::Delegate;
            }
            if (resolver_ && *resolver_) {
                const auto resolved = (*resolver_)(image_, node.type_token, true);
                if (resolved.first) return ReferenceField::Local;
            }
            return ReferenceField::Unsupported;
        }
        case E::Array: return ReferenceField::Unsupported;
        default: return ReferenceField::None;
        }
    }

    std::vector<Member> fields(Description& result, uint32_t first, uint32_t end, size_t depth,
                               uint32_t arity, const uint8_t (&arg_tags)[2]) {
        std::vector<Member> members;
        for (auto row = first; row < end; ++row) {
            const auto flags = tables_.get(field, row, 0);
            if (flags & 0x10) {
                continue;
            }
            const size_t at = tables_.offset(field, row, 0);
            const auto blob = tables_.blob(tables_.get(field, row, 2));
            if ((flags & 0x140) || blob.size < 2 || image_.bytes[blob.offset] != 6) {
                throw ParseError{3, at, "invalid value instance field"};
            }
            const auto name = tables_.string(tables_.get(field, row, 1));
            charge(128 + name.size() + blob.size * 2, at);
            auto node = metadata::decode_type_spec(image_.bytes.data() + blob.offset + 1,
                blob.size - 1, blob.offset + 1, {tables_.count(type_def), tables_.count(type_ref), arity, 0});
            const bool substituted = arity && node.kind == ElementType::Var && node.variable < arity;
            const uint8_t sub_tag = substituted ? arg_tags[node.variable] : uint8_t{0};
            if (substituted) {
                if (sub_tag == 29u) {
                    node.kind = ElementType::SzArray;
                    node.children.emplace_back().kind = ElementType::I4;
                } else {
                    node.kind = static_cast<ElementType>(sub_tag);
                }
            }
            if (result.is_enum && (name != "value__" || node.kind < ElementType::I1 ||
                                    node.kind > ElementType::U8)) {
                throw ParseError{3, at, "invalid enum backing field"};
            }
            auto storage = shape(node, depth, result.byref_like);
            charge(storage.size, at);
            // Preserve the exact field identity even when two struct types
            // have identical sizes and underlying scalar representations.
            const auto child = node.kind == ElementType::ValueType ? node.type_token : 0u;
            const bool native = node.kind == ElementType::NativeInt || node.kind == ElementType::NativeUInt;
            const bool i32 = (node.kind >= ElementType::Boolean && node.kind <= ElementType::U4) ||
                             (native && slot_size == 4);
            const auto reference = reference_field(node);
            if (child) {
                const auto& nested = cache_.at(child);
                result.integer_storage &= nested.integer_storage;
                result.numeric_storage &= nested.numeric_storage;
                result.pool_storage &= nested.pool_storage;
                result.static_storage &= nested.static_storage;
                result.array_element &= !nested.byref_like;
            } else if (reference == ReferenceField::Span) {
                result.integer_storage = false;
                result.numeric_storage = false;
                result.pool_storage &= result.byref_like;
                result.static_storage = false;
                result.array_element = false;
            } else {
                const bool numeric = native || (node.kind >= ElementType::Boolean && node.kind <= ElementType::R8);
                result.integer_storage &= i32;
                result.numeric_storage &= numeric;
                result.pool_storage &= numeric || (reference != ReferenceField::None &&
                                                   reference != ReferenceField::Unsupported);
                result.static_storage &= numeric || static_reference(reference, node);
            }
            const auto key = arity ? closed_instance_field(result.layout.token, 0x04000000u | row) : 0x04000000u | row;
            result.members.push_back({key, 0, storage.size, child,
                node.kind == ElementType::I1 || node.kind == ElementType::I2, i32, reference});
            members.push_back({std::move(storage), row, at});
            std::string signature;
            constexpr char hex[] = "0123456789ABCDEF";
            if (substituted && sub_tag == 29u) {
                signature = "061D08";
            } else {
                for (size_t index = 0; index < (substituted ? 2 : blob.size); ++index) {
                    const uint8_t byte = substituted && index ? sub_tag : image_.bytes[blob.offset + index];
                    signature += hex[byte >> 4];
                    signature += hex[byte & 15];
                }
            }
            result.layout.fields.push_back({key, std::string(name), std::move(signature), 0});
        }
        if (result.is_enum && members.size() != 1) {
            throw ParseError{3, tables_.count_offset(field), "invalid enum field count"};
        }
        return members;
    }

    void place(TypeLayout& layout, const std::vector<Member>& members, uint32_t rid,
               uint32_t first, uint32_t limit, bool explicit_layout);

    const metadata::Image& image_;
    metadata::PeView pe_;
    metadata::Tables tables_;
    const ValueLayout::Children* children_;
    const ValueLayout::Resolver* resolver_;
    std::map<uint32_t, Description> cache_;
    Active owned_active_;
    Active& active_;
    size_t remaining_ = 16 * 1024 * 1024;
};

void Builder::place(TypeLayout& layout, const std::vector<Member>& members, uint32_t rid,
                    uint32_t first, uint32_t limit, bool explicit_layout) {
    const size_t at = tables_.offset(type_def, rid, 0);
    charge(tables_.count(class_layout) + tables_.count(field_layout), at);
    uint32_t pack = 8;
    uint32_t declared = 0;
    bool seen = false;
    for (uint32_t row = 1; row <= tables_.count(class_layout); ++row) {
        if (tables_.get(class_layout, row, 2) != rid) {
            continue;
        }
        pack = tables_.get(class_layout, row, 0);
        declared = tables_.get(class_layout, row, 1);
        if (seen || pack > 128 || (pack & (pack - 1))) {
            throw ParseError{3, tables_.offset(class_layout, row, 0), "invalid ClassLayout"};
        }
        seen = true;
        if (declared > max_size) {
            throw ParseError{7, tables_.offset(class_layout, row, 1), "value size limit"};
        }
        if (!pack) {
            pack = 8;
        }
    }
    std::map<uint32_t, uint32_t> offsets;
    for (uint32_t row = 1; row <= tables_.count(field_layout); ++row) {
        const uint32_t target = tables_.get(field_layout, row, 1);
        if (target >= first && target < limit) {
            if (!explicit_layout || (tables_.get(field, target, 0) & 0x10) ||
                !offsets.emplace(target, tables_.get(field_layout, row, 0)).second) {
                throw ParseError{3, tables_.offset(field_layout, row, 1), "unexpected FieldLayout"};
            }
        }
    }
    if (explicit_layout && offsets.size() != members.size()) {
        throw ParseError{3, at, "missing explicit field offset"};
    }

    std::vector<size_t> order(members.size());
    std::iota(order.begin(), order.end(), size_t{0});
    const bool has_refs = std::any_of(members.begin(), members.end(),
        [](const Member& member) { return !member.shape.refs.empty(); });
    if (has_refs && !explicit_layout) {
        // Managed sequential storage orders references before scalars and
        // nested records. Wide scalars may exceed a Wasm32 reference slot.
        if (declared) {
            throw ParseError{5, at, "fixed size with managed automatic placement"};
        }
        pack = slot_size;
        const auto rank = [&](size_t index) {
            const Shape& s = members[index].shape;
            return s.nested ? 0u : (s.refs.empty() ? s.size : 9u);
        };
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return rank(a) > rank(b);
        });
    }
    for (const auto index : order) {
        const Member& member = members[index];
        const auto& s = member.shape;
        const auto alignment = std::min(pack, s.alignment);
        const auto offset = explicit_layout ? offsets.at(member.rid) :
                                              aligned(layout.size_bytes, alignment);
        if (offset > max_size - s.size) {
            throw ParseError{7, member.at, "value field size limit"};
        }
        if (!s.refs.empty() && offset % slot_size) {
            throw ParseError{3, member.at, "misaligned managed reference"};
        }
        layout.fields[index].offset_bytes = offset;
        layout.size_bytes = std::max(layout.size_bytes, offset + s.size);
        layout.alignment_bytes = std::max(layout.alignment_bytes, alignment);
        for (auto ref : s.refs) {
            layout.reference_offsets.push_back(offset + ref);
        }
    }
    if (has_refs) {
        layout.alignment_bytes = slot_size;
    }
    if (declared) {
        layout.size_bytes = std::max(layout.size_bytes, declared);
    }
    if (!declared || has_refs) {
        layout.size_bytes = aligned(layout.size_bytes, layout.alignment_bytes);
    }
    layout.size_bytes = std::max(layout.size_bytes, 1u);
    if (!explicit_layout || !has_refs) {
        return;
    }
    // Explicit overlays may alias complete reference slots or scalar bytes,
    // never a reference with scalar storage (including nested padding).
    std::vector<uint8_t> occupied(layout.size_bytes);
    for (size_t i = 0; i < members.size(); ++i) {
        const auto& s = members[i].shape;
        const auto offset = layout.fields[i].offset_bytes;
        size_t next = 0;
        for (uint32_t byte = 0; byte < s.size; ++byte) {
            const bool traced = next < s.refs.size() && byte >= s.refs[next];
            const uint8_t kind = traced ? 2 : 1;
            auto& current = occupied[offset + byte];
            if (current) {
                if (current != kind) {
                    throw ParseError{3, members[i].at, "managed reference overlaps scalar storage"};
                }
                if (kind == 2) {
                    throw ParseError{3, members[i].at, "managed reference overlaps managed reference"};
                }
            }
            current = kind;
            if (traced && byte + 1 == s.refs[next] + slot_size) {
                ++next;
            }
        }
    }
    auto& refs = layout.reference_offsets;
    std::sort(refs.begin(), refs.end());
    refs.erase(std::unique(refs.begin(), refs.end()), refs.end());
}

}  // namespace

struct ValueLayout::Data {
    TypeLayout layout;
    std::array<uint8_t, 32> image_digest;
    bool integer_storage;
    bool numeric_storage;
    bool pool_storage;
    bool static_storage;
    bool array_element;
    bool byref_like;
    std::vector<ValueMember> members;
};

ValueLayout::ValueLayout(Data data) : data_(std::make_shared<const Data>(std::move(data))) {}

ValueLayout ValueLayout::load(const metadata::Image& image, uint32_t type_token) {
    return load_static(image, type_token, {});
}

ValueLayout ValueLayout::load_static(const metadata::Image& image, uint32_t type_token, const Children& children) {
    static_assert(slot_size == 4 || slot_size == 8, "unsupported managed reference width");
    Builder builder(image, &children);
    const auto& description = builder.build(type_token);
    return ValueLayout({description.layout, image.sha256, description.integer_storage,
                        description.numeric_storage, description.pool_storage,
                        description.static_storage, description.array_element,
                        description.byref_like, description.members});
}

ValueLayout ValueLayout::load_imported(const metadata::Image& image, uint32_t token, const Resolver& resolver) {
    static_assert(slot_size == 4 || slot_size == 8, "unsupported managed reference width");
    Builder builder(image, nullptr, &resolver);
    const auto& description = builder.build(token);
    return ValueLayout({description.layout, image.sha256, description.integer_storage,
                        description.numeric_storage, description.pool_storage,
                        description.static_storage, description.array_element,
                        description.byref_like, description.members});
}

// Keep the defining MVID and byte layout. Only the keys visible to the
// caller's value pool change. Resolve every nested TypeDef to that same
// caller's exact TypeRef before admitting a by-value or interior read.
ValueLayout ValueLayout::project(uint32_t reference, uint32_t field_prefix,
                                 const std::map<uint32_t, uint32_t>& nested) const {
    auto copy = *data_;
    copy.layout.token = reference;
    for (size_t i = 0; i < copy.members.size(); ++i) {
        auto& item = copy.members[i];
        if (item.nested_type) {
            const auto found = nested.find(item.nested_type);
            if (found == nested.end() || (found->second >> 24 != 1 && found->second >> 24 != 0xe1 &&
                                          found->second >> 24 != 0xea))
                throw metadata::ParseError{3, 0, "unbound imported nested layout"};
            item.nested_type = found->second;
        }
        if ((item.token >> 24) != 4 || (item.token & 0xff0000u))
            throw metadata::ParseError{5, 0, "unsupported imported value member"};
        item.token = field_prefix | (item.token & 0xffffu);
        copy.layout.fields.at(i).token = item.token;
    }
    return ValueLayout(std::move(copy));
}

const TypeLayout& ValueLayout::descriptor() const noexcept {
    return data_->layout;
}

bool ValueLayout::integer_storage() const noexcept {
    return data_->integer_storage;
}

bool ValueLayout::numeric_storage() const noexcept {
    return data_->numeric_storage;
}

bool ValueLayout::pool_storage() const noexcept {
    return data_->pool_storage;
}

bool ValueLayout::array_storage() const noexcept {
    return !data_->byref_like && data_->array_element && data_->pool_storage;
}

bool ValueLayout::static_storage() const noexcept {
    return array_storage() && data_->static_storage;
}

bool ValueLayout::byref_like() const noexcept {
    return data_->byref_like;
}

const ValueMember* ValueLayout::member(uint32_t field_token) const noexcept {
    const auto& members = data_->members;
    const auto it = std::lower_bound(members.begin(), members.end(), field_token,
        [](const ValueMember& item, uint32_t token) { return item.token < token; });
    return it != members.end() && it->token == field_token ? &*it : nullptr;
}

bool ValueLayout::matches(const ValueLayout& other) const noexcept {
    return data_ == other.data_ || (data_->image_digest == other.data_->image_digest &&
        bcl::net10::compare_layout(descriptor(), other.descriptor()) == bcl::net10::Error::None);
}

ValueSlot::ValueSlot(gc::Heap& heap, const ValueLayout& layout)
    : heap_(heap), layout_(layout), bytes_(layout.descriptor().size_bytes) {
    const auto count = layout_.descriptor().reference_offsets.size();
    if (count) {
        references_ = heap_.allocate_ref_array(count);
        root_ = heap_.retain(references_);
        if (!root_.id) {
            throw ParseError{7, 0, "value reference root limit"};
        }
    }
}

ValueSlot::~ValueSlot() {
    if (root_.id) {
        heap_.release(root_);
    }
}

bool ValueSlot::scalar_range(size_t offset, size_t size) const {
    if (offset > bytes_.size() || size > bytes_.size() - offset) {
        return false;
    }
    const auto& refs = layout_.descriptor().reference_offsets;
    const auto aligned_offset = offset - offset % slot_size;
    const auto it = std::lower_bound(refs.begin(), refs.end(), aligned_offset);
    return !size || it == refs.end() || *it >= offset + size;
}

bool ValueSlot::read_bytes(size_t offset, void* destination, size_t size) const {
    if (!destination || !scalar_range(offset, size)) {
        return false;
    }
    std::memcpy(destination, bytes_.data() + offset, size);
    return true;
}

bool ValueSlot::write_bytes(size_t offset, const void* source, size_t size) {
    if (!source || !scalar_range(offset, size)) {
        return false;
    }
    std::memcpy(bytes_.data() + offset, source, size);
    return true;
}

size_t ValueSlot::ref_index(size_t offset) const {
    const auto& refs = layout_.descriptor().reference_offsets;
    const auto it = std::lower_bound(refs.begin(), refs.end(), offset);
    return it == refs.end() || *it != offset ? SIZE_MAX : static_cast<size_t>(it - refs.begin());
}

bool ValueSlot::read_ref(size_t offset, gc::Ref& result) const {
    const auto index = ref_index(offset);
    return index != SIZE_MAX && heap_.read_ref(references_, index * slot_size, result);
}

bool ValueSlot::write_ref(size_t offset, gc::Ref value) {
    const auto index = ref_index(offset);
    return index != SIZE_MAX && heap_.write_ref(references_, index * slot_size, value);
}

bool ValueSlot::copy_from(const ValueSlot& source) {
    if (&source == this) {
        return true;
    }
    if (&heap_ != &source.heap_ || !layout_.matches(source.layout_)) {
        return false;
    }
    if (references_ && !heap_.copy_refs(references_, 0, source.references_, 0,
                                        layout_.descriptor().reference_offsets.size())) {
        return false;
    }
    std::memcpy(bytes_.data(), source.bytes_.data(), bytes_.size());
    return true;
}

}  // namespace novaclr::vm::typed
