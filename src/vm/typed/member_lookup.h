#ifndef NOVACLR_VM_TYPED_MEMBER_LOOKUP_H
#define NOVACLR_VM_TYPED_MEMBER_LOOKUP_H

#include "vm/typed/array_identity.h"
#include "vm/typed/field_ref.h"
#include "vm/typed/linked_type_query.h"
#include "vm/typed/image_lookup.h"
#include "vm/typed/imported_instance.h"
#include "vm/typed/member_query.h"
#include "vm/typed/member_imports.h"
#include "vm/typed/index_parameters.h"
#include "vm/typed/parameter_signature.h"
#include "vm/typed/property_signature.h"
#include "vm/typed/parameter_constant.h"

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <vector>

namespace novaclr::vm::typed::member_query {

// Reflection only exposes metadata identities. An inherited member retains
// the queried type separately from its definition token. No new field storage
// is allocated, including for non-public fields and compiler-generated fields.
class Lookup final {
    using Tables = metadata::Tables;
    struct Info {
        uint32_t owner, flags, metadata_token;
        std::string_view name;
        std::vector<std::pair<uint32_t, uint32_t>> semantics;
    };
    struct Array { Kind item; std::vector<uint64_t> values; };
    struct Parameter {
        uint32_t position, type, flags;
        std::string name;
        uint32_t row_id, owner;
        uint8_t enum_tag;
        bool no_default;
        // A collectible module is never cached in MemberImports. Keep the
        // live MethodInfo handle so every metadata access can recheck it.
        uint32_t private_method;
    };
    std::vector<Parameter> parameters_;
    std::map<uint32_t, Info> members_;
    std::map<uint32_t, std::vector<uint32_t>> declared_;
    std::map<uint32_t, uint32_t> field_sources_;
    std::map<uint64_t, uint32_t> field_overrides_;
    std::map<uint64_t, uint32_t> field_accessors_;
    struct CatalogField {
        uint32_t owner, flags;
        std::string_view name;
    };
    std::map<uint32_t, CatalogField> catalog_fields_;
    std::map<uint64_t, uint32_t> declaring_types_;
    std::map<uint32_t, uint32_t> parents_;
    MemberImports imports_;
    // Field/property enumeration still uses the existing imported scope.
    // Return the canonical Type handle when exposing that scope to IL.
    std::map<uint32_t, uint32_t> reflected_imports_;
    uint32_t exposed(uint32_t scope) const {
        const auto item = reflected_imports_.find(scope);
        return item == reflected_imports_.end() ? scope : item->second;
    }
    std::vector<Array> arrays_;
    uint32_t empty_types_ = 0;
    uint32_t empty_parameters_ = 0;
    std::map<uint64_t, uint32_t> property_parameters_;
    std::map<uint64_t, uint32_t> method_parameters_;
    size_t remaining_ = 32u << 20;
    bool indexed_ = false;

    void charge(size_t count) {
        if (count > remaining_) throw StorageError{7, "reflection query budget"};
        remaining_ -= count;
    }
    static uint32_t token(uint64_t value) { return static_cast<uint32_t>(value); }
    static uint32_t reflected(uint64_t value) { return static_cast<uint32_t>(value >> 32); }
    static uint64_t identity(uint32_t id, uint32_t source) { return id | (uint64_t{source} << 32); }
    static uint32_t row(uint32_t id) { return id & 0xffffffu; }
    uint32_t declaring(uint64_t member, uint32_t owner) const {
        const auto it = declaring_types_.find(identity(owner, reflected(member)));
        return it == declaring_types_.end() ? owner : it->second;
    }
    bool inherited_private(uint64_t member, uint32_t owner, uint32_t accessor) const {
        const auto source = reflected(member) ? reflected(member) : owner;
        return source != declaring(member, owner) && (info(accessor).flags & 7u) <= 1;
    }
    static bool constructor(const Info& m) { return (m.flags & 0x1000) && (m.name == ".ctor" || m.name == ".cctor"); }
    static Type category(const Info& info) {
        switch (info.metadata_token >> 24) {
        case 4: return field;
        case 6: return constructor(info) ? ctor : method;
        case 20: return event;
        case 23: return property;
        default: throw StorageError{3, "invalid member table"};
        }
    }
    static uint32_t category_id(Type t) {
        return t == ctor ? 1u : t == event ? 2u : t == field ? 4u : t == method ? 8u : 16u;
    }
    void index(const Tables& t, const Module* image = nullptr) {
        if (image ? !imports_.begin(*image) : indexed_) return;
        const auto scan = [&](uint32_t map, uint32_t col, uint32_t target, uint32_t attr) {
            for (uint32_t r = 1; r <= t.count(map); ++r) {
                charge(8);
                const auto owner = imports_.owner(image, 0x02000000u | (map == 2 ? r : t.get(map, r, 0)));
                const auto begin = t.get(map, r, col);
                const auto end = r < t.count(map) ? t.get(map, r + 1, col) : t.count(target) + 1;
                if (!begin || end < begin || end > t.count(target) + 1)
                    throw StorageError{3, "invalid reflected member range"};
                for (auto i = begin; i < end; ++i) {
                    const auto raw = (target << 24) | i;
                    const auto id = imports_.member(image, raw);
                    const auto name = t.string(t.get(target, i, attr + 1));
                    charge(160 + name.size());
                    if (!members_.emplace(id, Info{owner, t.get(target, i, attr), raw, name, {}}).second)
                        throw StorageError{3, "duplicate reflected member"};
                    declared_[owner].push_back(id);
                }
            }
        };
        scan(2, 4, 4, 0);
        scan(2, 5, 6, 2);
        scan(18, 1, 20, 0);
        scan(21, 1, 23, 0);
        for (uint32_t r = 1; r <= t.count(24); ++r) {
            charge(32);
            const auto target = t.get(24, r, 2);
            const auto id = imports_.member(image, ((target & 1u) ? 0x17000000u : 0x14000000u) | (target >> 1));
            const auto accessor = imports_.member(image, 0x06000000u | t.get(24, r, 1));
            auto found = members_.find(id);
            if (found == members_.end() || info(accessor).owner != found->second.owner)
                throw StorageError{3, "invalid reflected method semantics"};
            found->second.semantics.emplace_back(t.get(24, r, 0), accessor);
        }
        if (!image) indexed_ = true;
    }
    const Info& info(uint32_t id) const {
        auto i = members_.find(id);
        if (i == members_.end()) throw StorageError{5, "member outside reflected image"};
        return i->second;
    }
    bool matches(StringPool& strings, std::string_view candidate, std::u16string_view name, bool ignore) {
        charge(candidate.size() + name.size() + 1);
        const auto id = domain_metadata_string(strings, candidate);
        return !compare_char_text(strings.text(id), name, ignore);
    }
    bool included(Type item, const Info& value, uint32_t flags, bool inherited) const {
        auto access = value.flags & 7u;
        bool stat = (value.flags & 16u) != 0;
        if (item == property || item == event) {
            access = 0;
            for (const auto& semantic : value.semantics) {
                const auto bits = info(semantic.second).flags;
                if (inherited && (bits & 7u) <= 1u) continue;
                access = std::max(access, bits & 7u);
                stat = (bits & 16u) != 0;
            }
            if (!access) return false;
        }
        if (inherited && (access <= 1 || item == ctor || (stat && !(flags & 64)))) return false;
        if (!(flags & (access == 6 ? 16 : 32))) return false;
        return (flags & (stat ? 8 : 4)) != 0;
    }
    Number list(Type item, uint32_t source, const std::vector<uint32_t>& ids, FieldRefs& fields) {
        charge(64 + ids.size() * 12);
        if (item == field) {
            const auto id = fields.array(static_cast<int32_t>(ids.size()));
            for (size_t i = 0; i < ids.size(); ++i) fields.set(id, static_cast<int32_t>(i), ids[i]);
            field_sources_.emplace(id, source);
            return {Kind::FieldInfoArray, id};
        }
        Array result{item.kind, {}};
        result.values.reserve(ids.size());
        for (const auto id : ids) result.values.push_back(identity(id, item == type ? 0u : source));
        arrays_.push_back(std::move(result));
        return {Kind::MemberArray, arrays_.size()};
    }
    static uint32_t local_type(uint32_t coded, const Plan& plan) {
        const auto id = (coded & 3u) == 0 ? 0x02000000u | (coded >> 2) : 0x01000000u | (coded >> 2);
        if ((coded & 3u) < 2 && (plan.classes.count(id) || plan.literal_type_names.count(id))) return id;
        throw StorageError{5, "external or constructed member type"};
    }
    uint32_t value_type(const Plan& plan, const Tables& local, uint32_t id, uint32_t owner) {
        const auto* image = imported_type(owner) ? &imports_.image(owner) : nullptr;
        const auto& t = image ? image->tables : local;
        const auto table = id >> 24;
        if (table == 20) return local_type(t.get(table, row(id), 2), plan);
        const auto sig = t.blob(t.get(table, row(id), table == 6 ? 4 : 2));
        const metadata::ByteReader data(image ? image->image.bytes : plan.image->bytes);
        size_t at = sig.offset;
        const auto read = [&]() {
            if (at >= sig.offset + sig.size) throw StorageError{3, "truncated member signature"};
            return uint32_t{data.read8(at++)};
        };
        const auto compressed = [&]() {
            const auto first = read();
            if (first >= 224) throw StorageError{3, "invalid member signature integer"};
            if (first < 128) return first;
            auto value = first & (first < 192 ? 63u : 31u);
            for (auto i = first < 192 ? 1 : 3; i > 0; --i) value = (value << 8) | read();
            return value;
        };
        const auto prefix = read();
        if (table != 4) {
            if (prefix & 16) compressed();
            compressed();
        }
        const auto resolve = [&](uint32_t code) {
            if (code == static_cast<uint32_t>(metadata::ElementType::Var))
                return imports_.argument(plan, owner, compressed());
            if (code == 17 || code == 18) {
                const auto coded = compressed();
                const auto ref = 0x01000000u | (coded >> 2);
                if (code == 18 && (image || ((coded & 3u) == 1u && !plan.literal_type_names.count(ref))))
                    return imports_.named(plan, owner, coded);
                if (image) throw StorageError{5, "named imported member type"};
                return local_type(coded, plan);
            }
            return member_scalar(code);
        };
        const auto code = read();
        if ((table == 6 || table == 23) &&
            (code == static_cast<uint32_t>(metadata::ElementType::ByRef) ||
             code == static_cast<uint32_t>(metadata::ElementType::RequiredModifier))) {
            charge(sig.size);
            return ParameterSignature(t, image ? image->image : *plan.image, sig, table == 23).result.type;
        }
        if ((constructed(owner) || image) && code == static_cast<uint32_t>(metadata::ElementType::SzArray))
            return member_vector(plan, resolve(read()));
        return resolve(code);
    }
    bool external_ancestry(const Plan& plan, uint32_t source) {
        if (imported_type(source)) return true;
        for (uint32_t depth = 0; depth <= 512; ++depth) {
            charge(8);
            const auto cls = plan.classes.find(source);
            if (cls == plan.classes.end() || cls->second.extends_object) return false;
            source = cls->second.base;
            if ((source >> 24) != 2)
                return (source & 0xff000000u) == imported_instance_tag ||
                       (source >> 24) == 1 || (source >> 24) == 27;
        }
        throw StorageError{7, "reflected base depth"};
    }

    // Inherited GetMethod(name) compares the projected signatures. Raw
    // bytes can hide a different module's class or miss a substituted VAR.
    std::vector<uint64_t> method_signature(const Plan& plan, const metadata::PeView& pe, const Tables& tables,
                                           uint32_t id, uint32_t scope) try {
        using E = metadata::ElementType;
        const auto* image = imported_type(scope) ? &imports_.image(scope) : nullptr;
        const auto& rows = image ? image->tables : tables;
        const auto sig = rows.blob(rows.get(6, row(id), 4));
        charge(64u + size_t{sig.size} * 8 + rows.count(42));
        const auto tree = metadata::read_method_signature(image ? image->pe : pe, rows, id);
        const auto& root = tree.signature;
        if (root.calling_convention & ~0x30u) throw StorageError{5, "unsupported reflected calling convention"};
        std::vector<uint64_t> result{root.calling_convention, tree.generic_arity};
        for (const auto& value : root.children) {
            const bool byref = value.kind == E::ByRef;
            const auto& part = byref ? value.children.at(0) : value;
            uint64_t key = 0;
            if (part.kind == E::Var) key = imports_.argument(plan, scope, part.variable);
            else if (part.kind == E::MethodVar) key = (uint64_t{1} << 32) | part.variable;
            else if (part.kind == E::Class) {
                const auto tag = part.type_token >> 24;
                if (tag != 1 && tag != 2) throw StorageError{5, "unsupported reflected class operand"};
                const auto coded = (row(part.type_token) << 2) | (tag == 1u);
                key = image || tag == 1 ? imports_.named(plan, scope, coded) : local_type(coded, plan);
            } else key = member_scalar(static_cast<uint32_t>(part.kind));
            result.push_back(key | (uint64_t{byref} << 33));
        }
        return result;
    } catch (const metadata::ParseError& error) {
        throw StorageError{error.status, error.reason};
    }

    ParameterResolver parameter_resolver(const Plan& plan, uint32_t scope, bool foreign) {
        ParameterResolver resolver;
        if (imported_type(scope)) {
            resolver.type_arity = static_cast<uint32_t>(imports_.arity(scope));
        } else if (constructed(scope)) {
            resolver.type_arity = closed_identity(scope) ? 1u :
                static_cast<uint32_t>(owner_key(plan, scope).size() - 1);
        }
        resolver.type_var = [this, &plan, scope](uint32_t index) {
            return imports_.argument(plan, scope, index);
        };
        resolver.class_token = [this, &plan, scope, foreign](uint32_t token_id) {
            const auto tag = token_id >> 24;
            if (tag != 1 && tag != 2) throw StorageError{5, "unsupported reflected class operand"};
            const auto coded = (row(token_id) << 2) | (tag == 1u);
            if (foreign || (tag == 1u && !plan.literal_type_names.count(token_id)))
                return imports_.named(plan, scope, coded);
            return local_type(coded, plan);
        };
        resolver.vector_element = [&plan](uint32_t elem) {
            return member_vector(plan, elem);
        };
        return resolver;
    }

    struct Property {
        uint32_t id, scope;
        std::string_view signature;
    };
    bool same_property(const Plan& plan, const Tables& tables, const Property& a, const Property& b) {
        charge(16);
        const auto unit = [&](uint32_t scope) {
            return imported_type(scope) ? imports_.unit(scope) : image_query::local_module;
        };
        if (unit(a.scope) == unit(b.scope)) return a.signature == b.signature;
        // Matching class signature bytes can designate different TypeDefs in
        // different images, or a TypeRef and TypeDef can denote the same class.
        // Preserve the original VAR signatures when comparing generic members.
        const auto named = [](std::string_view sig) {
            return sig.size() >= 4 && (sig[0] == 0x28 || sig[0] == 8) && sig[1] == 0 && sig[2] == 0x12;
        };
        if (named(a.signature) && named(b.signature) && a.signature[0] == b.signature[0])
            return value_type(plan, tables, a.id, a.scope) == value_type(plan, tables, b.id, b.scope);
        if (a.signature.size() >= 3 && b.signature.size() >= 3 &&
            (static_cast<uint8_t>(a.signature[1]) > 0 || static_cast<uint8_t>(b.signature[1]) > 0)) {
            if (a.signature[0] != b.signature[0] || a.signature[1] != b.signature[1]) return false;
            const auto decode = [&](const Property& item) {
                const auto* image = imported_type(item.scope) ? &imports_.image(item.scope) : nullptr;
                const auto& t = image ? image->tables : tables;
                const auto blob = t.blob(t.get(23, row(item.id), 2));
                charge(blob.size);
                const auto resolver = parameter_resolver(plan, item.scope, image != nullptr);
                return ParameterSignature(t, image ? image->image : *plan.image, blob, true,
                                          image ? nullptr : &plan, &resolver);
            };
            const auto left = decode(a);
            const auto right = decode(b);
            return left.instance == right.instance && left.count == right.count &&
                   left.result == right.result &&
                   std::equal(left.arguments.begin(), left.arguments.begin() + left.count, right.arguments.begin());
        }
        if (a.signature != b.signature) return false;
        if (property_signature::declaration(a.signature) != Kind::Void) return true;
        if (a.signature.size() < 3 || a.signature[1] != 0 ||
            (!closed_argument(static_cast<uint8_t>(a.signature[2])) && a.signature[2] != 0x13))
            throw StorageError{5, "unsupported imported property signature"};
        return true;
    }
public:
    // A frame exposes the MethodDef's declaring type, not a new lookup by
    // name in the entry image. Reuse the same keys as a direct TypeRef.
    uint32_t diagnostic_owner(const Plan& plan, const Module& module, const Method& frame_method) {
        charge(64);
        const auto owner = module.owners.find(frame_method.token);
        if (owner == module.owners.end()) throw StorageError{3, "missing diagnostic owner"};
        const auto& cls = module.classes.at(owner->second);
        if (cls.enclosing || cls.is_interface || cls.value_type || cls.delegate ||
            (cls.attributes & 7u) != 1u)
            throw StorageError{5, "unsupported diagnostic owner"};
        if (cls.generic) return imports_.reflected_owner(plan, imports_.owner(&module, owner->second));
        return imports_.owner(&module, owner->second);
    }

    const Image& imported_image(uint32_t id) const {
        return imports_.image(imported_member(id) ? info(id).owner : id).image;
    }
    uint32_t member_scope(const Plan& plan, uint32_t id, bool methods = false) {
        const auto* ref = plan.dependencies && plan.image
            ? plan.dependencies->reflected_generic(*plan.image, id) : nullptr;
        if (!ref || !ref->module || (!ref->direct && (!methods || !ref->definition))) return id;
        charge(128);
        const auto scope = ref->direct ? imported(plan, ref->direct) : imports_.reflected_scope(plan, *ref);
        reflected_imports_.emplace(scope, ref->handle);
        return scope;
    }
    const Module& imported_definition(uint32_t id, uint32_t& owner) const {
        owner = imports_.token(id);
        return imports_.image(id);
    }
    uint32_t type_definition(const Plan& plan, uint32_t id) {
        if (const auto* ref = plan.dependencies && plan.image
                ? plan.dependencies->reflected_generic(*plan.image, id) : nullptr; ref && ref->definition)
            return ref->definition;
        return imported_type(id) ? imports_.definition(id) : properties::identity(plan, definition(plan, id));
    }
    bool same_view(const Tables& t, uint64_t left, uint64_t right) {
        if (token(left) != token(right)) return false;
        if (!token(left) || reflected(left) == reflected(right)) return true;
        index(t);
        const auto owner = info(token(left)).owner;
        return (reflected(left) ? reflected(left) : owner) == (reflected(right) ? reflected(right) : owner);
    }
    const metadata::Method& imported_method(uint32_t id) const {
        const auto& m = info(id);
        if (category(m) != method && category(m) != ctor) throw StorageError{3, "invalid imported accessor"};
        return imports_.image(m.owner).image.methods.at(row(m.metadata_token) - 1);
    }
    struct CtorMeta {
        uint32_t owner = 0;
        uint32_t flags = 0;
        uint32_t raw_token = 0;
        bool is_static = false;
        const Module* module = nullptr;
    };
    std::vector<uint32_t> declared_ctors(const Tables& local, uint32_t type_id) {
        std::vector<uint32_t> ids;
        if (imported_type(type_id)) {
            const auto& img = imports_.image(type_id);
            index(img.tables, &img);
            const auto owner = imports_.definition(type_id);
            const auto group = declared_.find(owner);
            if (group != declared_.end()) {
                for (const auto id : group->second) {
                    charge(8);
                    if (category(info(id)) == ctor) ids.push_back(id);
                }
            }
            return ids;
        }
        index(local);
        const auto group = declared_.find(type_id);
        if (group != declared_.end()) {
            for (const auto id : group->second) {
                charge(8);
                if (category(info(id)) == ctor) ids.push_back(id);
            }
        }
        return ids;
    }
    CtorMeta ctor_meta(const Tables& local, uint32_t id) {
        if (!imported_member(id)) index(local);
        const auto& m = info(id);
        if (category(m) != ctor) throw StorageError{3, "invalid reflected constructor"};
        return {m.owner, m.flags, m.metadata_token, m.name == ".cctor",
                imported_member(id) ? &imports_.image(m.owner) : nullptr};
    }
    uint32_t resolve_named_param(const Plan& plan, uint32_t owner_scope, uint32_t token_id) {
        const auto tag = token_id >> 24;
        if (tag != 1 && tag != 2) throw StorageError{5, "unsupported reflected constructor parameter type"};
        const auto coded = (row(token_id) << 2) | (tag == 1u);
        if (imported_type(owner_scope) || (tag == 1u && !plan.literal_type_names.count(token_id)))
            return imports_.named(plan, owner_scope, coded);
        return local_type(coded, plan);
    }
    uint64_t publish_ctor_handle(uint32_t source, uint32_t id) const {
        return id ? identity(id, source) : 0u;
    }
    uint32_t ctor_array(uint32_t source, const std::vector<uint32_t>& ids, FieldRefs& fields) {
        return static_cast<uint32_t>(list(ctor, source, ids, fields).bits);
    }
    struct MethodView {
        const Image& image;
        const Method& target;
        uint32_t owner;
        uint32_t reflected;
    };

    MethodView method_view(const Plan& plan, uint64_t self) {
        charge(64);
        const auto& entry = info(token(self));
        const auto& target = imported_method(token(self));
        const auto& module = imports_.image(entry.owner);
        const auto declaration = declaring(self, entry.owner);
        if (!imported_type(declaration) || &imports_.image(declaration) != &module ||
            imports_.token(declaration) != module.owners.at(target.token))
            throw StorageError{3, "inconsistent reflected method owner"};
        const auto owner = imports_.reflected_owner(plan, declaration);
        const auto view = reflected(self) ? exposed(reflected(self)) : owner;
        // Only a constructed type has a separate declaring handle. An open
        // MethodInfo and the same definition from a stack frame compare equal.
        return {module.image, target, declaration != entry.owner ? owner : 0u, view == owner ? 0u : view};
    }
    struct Accessor {
        uint32_t method, owner, arity;
        bool dispatch;
        Kind value;
        uint64_t declaration;
        std::string_view signature;
    };
    Accessor accessor(const Plan& plan, const Tables& local, uint64_t self, bool write) {
        const auto id = token(self);
        const auto& m = info(id);
        if (category(m) != property) throw StorageError{3, "expected reflected property"};
        uint32_t selected = 0;
        for (const auto& item : m.semantics) {
            charge(8);
            if (item.first != (write ? 1u : 2u) || inherited_private(self, m.owner, item.second)) continue;
            if (selected) throw StorageError{3, "duplicate property accessor"};
            selected = item.second;
        }
        if (!selected) throw StorageError{6, "System.ArgumentException"};
        const auto* source = imported_member(id) ? &imports_.image(m.owner) : nullptr;
        const auto& image = source ? source->image : *plan.image;
        const auto& method_info = info(selected);
        if (category(method_info) != method || method_info.owner != m.owner)
            throw StorageError{3, "invalid property method identity"};
        const auto& target = image.methods.at(row(method_info.metadata_token) - 1);
        const bool is_static = (target.flags & 0x10u) != 0;
        if ((target.flags & 7u) != 6 || (is_static && (target.flags & 0x440u)))
            throw StorageError{5, "unsupported imported property accessor"};
        const auto& t = source ? source->tables : local;
        const auto blob = t.blob(t.get(23, row(m.metadata_token), 2));
        const auto* sig = image.bytes.data() + blob.offset;
        Kind argument = Kind::Void;
        if (source && source->classes.at(source->owners.at(target.token)).generic) {
            const auto constructed = declaring(self, m.owner);
            if (!is_static || constructed == m.owner || !imported_type(constructed) ||
                &imports_.image(constructed) != source || imports_.token(constructed) != source->owners.at(target.token))
                throw StorageError{5, "unsupported generic property owner"};
            argument = static_cast<Kind>(imports_.argument(plan, constructed, 0));
            if (argument != Kind::I32 && argument != Kind::String)
                throw StorageError{5, "unsupported generic property argument"};
        }
        const auto value = property_signature::declaration({reinterpret_cast<const char*>(sig), blob.size}, argument);
        if (value == Kind::Void) throw StorageError{5, "unsupported imported property signature"};
        const auto* body = image.bytes.data() + target.signature_offset;
        const auto count = sig[1] + static_cast<uint32_t>(write);
        // Also compare the raw method signature. The typed evaluation stack
        // can widen a narrow CLI primitive to I4.
        const bool variable = sig[2] == 0x13;
        if (sig[0] != (is_static ? 0x08 : 0x28) || target.signature_size != 3u + count + variable ||
            property_signature::accessor(body, target.signature_size, write, is_static, argument) != value)
            throw StorageError{3, "property and accessor signatures disagree"};
        // A supported index tag is not interchangeable with another one.
        // The setter appends its value after these indices.
        if (!std::equal(sig + 3, sig + 3 + sig[1], body + 3))
            throw StorageError{5, "unsupported imported property signature"};
        const std::string_view signature{reinterpret_cast<const char*>(body), target.signature_size};
        const auto declaration = identity(selected, reflected(self) ? reflected(self) : m.owner);
        if (target.flags & 0x40u) {
            if (!plan.dependencies) throw StorageError{3, "missing property registry"};
            const auto slot = plan.dependencies->property_slot(*plan.image, target);
            if (!slot.first || !plan.overrides.count(slot.first) || !plan.classes.count(slot.second))
                throw StorageError{5, "unplanned virtual property accessor"};
            return {slot.first, slot.second, count, true, value, declaration, signature};
        }
        // A MethodDef RID is scoped to its image. A nonvirtual accessor
        // must identify the original admitted method directly.
        charge(plan.methods.size());
        const auto bound = std::find_if(plan.methods.begin(), plan.methods.end(), [&](const auto& item) {
            const auto& fn = item.second;
            if (fn.origin != (source ? &image : nullptr) || fn.method != &target ||
                (!source && item.first != target.token)) return false;
            // Different closed declarations share the physical MethodDef.
            if (argument == Kind::Void) return fn.declaring_arguments.empty();
            return fn.declaring_arguments.size() == 1 && fn.declaring_arguments.front() == Type{argument};
        });
        if (bound == plan.methods.end()) throw StorageError{5, "unplanned imported property accessor"};
        return {bound->first, bound->second.owner, count, false, value, declaration, signature};
    }
    uint32_t imported(const Plan& plan, uint32_t token) {
        charge(64);
        return imports_.bind(plan, 0, token);
    }
    int32_t field_attribute(uint32_t value, FieldDetail detail) const {
        const auto& m = info(value);
        if (category(m) != field) throw StorageError{3, "invalid imported field"};
        return field_attributes(m.flags, detail);
    }
    uint32_t declaration_name(const Module& image, uint32_t owner, properties::Id op, StringPool& strings) {
        if (image.classes.at(owner).enclosing)
            throw StorageError{5, "unsupported nested member owner"};
        const auto name = image.tables.string(image.tables.get(2, row(owner), 1));
        const auto space = image.tables.string(image.tables.get(2, row(owner), 2));
        charge(1 + space.size() + 2 * name.size());
        if (op == properties::Id::Name) return domain_metadata_string(strings, name);
        if (op == properties::Id::Namespace) return space.empty() ? 0 : domain_metadata_string(strings, space);
        std::u16string full;
        if (!space.empty()) {
            full = strings.text(domain_metadata_string(strings, space));
            full += u'.';
        }
        for (auto ch : strings.text(domain_metadata_string(strings, name))) {
            if (std::u16string_view(u"\\+,&*[]").find(ch) != std::u16string_view::npos) full += u'\\';
            full += ch;
        }
        return strings.create(full);
    }
    Number type_property(uint32_t source, properties::Id op, StringPool& strings) {
        const auto& image = imports_.image(source);
        const auto owner = imports_.token(source);
        switch (op) {
        case properties::Id::MetadataToken: return {Kind::I32, owner};
        case properties::Id::MemberModule: return {Kind::RuntimeModule, imports_.unit(source)};
        case properties::Id::Name: case properties::Id::Namespace: case properties::Id::FullName: {
            if (op == properties::Id::FullName && image.classes.at(owner).generic)
                throw StorageError{5, "unsupported imported full name"};
            const auto value = declaration_name(image, owner, op, strings);
            return {value ? Kind::String : Kind::Null, value};
        }
        case properties::Id::IsGenericType: case properties::Id::IsConstructedGenericType:
            return {Kind::I32, image.classes.at(owner).generic};
        case properties::Id::ContainsGenericParameters: case properties::Id::IsGenericTypeDefinition:
        case properties::Id::IsCollectible: return {Kind::I32, 0};
        case properties::Id::TypeAttributes: return {Kind::I32, image.classes.at(owner).attributes};
        default: {
            const auto flag = properties::local_flag(op, image.classes.at(owner), false);
            if (flag >= 0) return {Kind::I32, static_cast<uint32_t>(flag)};
            throw StorageError{5, "unsupported registered type property"};
        }
        }
    }
    uint32_t base(const Plan& plan, const metadata::PeView& pe, const Tables& tables, uint32_t source) {
        const bool foreign = imported_type(source);
        const auto& cls = foreign ? imports_.image(source).classes.at(imports_.token(source)) :
                                    plan.classes.at(definition(plan, source));
        if (cls.extends_object) return static_cast<uint32_t>(Kind::Object);
        auto token = cls.base;
        if (!foreign && (token & 0xff000000u) == imported_instance_tag) {
            // Instance planning projected this edge for dispatch. Reflection
            // must resolve the original TypeSpec in the caller's metadata.
            const auto coded = tables.get(2, row(definition(plan, source)), 3);
            if ((coded & 3u) != 2 || !(coded >> 2))
                throw StorageError{3, "invalid reflected constructed base"};
            token = 0x1b000000u | (coded >> 2);
        }
        if (!foreign && (token >> 24) == 2) return token;
        const auto found = parents_.find(source);
        if (found != parents_.end()) return found->second;
        uint32_t parent = 0;
        if (!foreign && (token >> 24) == 27) {
            const auto sig = tables.blob(tables.get(27, row(token), 0));
            charge(64 + sig.size + plan.closed_owners.size() * 64);
            const auto arity = constructed(source) ? static_cast<uint32_t>(owner_key(plan, source).size() - 1) : 0;
            const auto spec = metadata::read_type_spec(pe, tables, token, {arity, 0});
            if (!spec.type.children.empty() && (spec.type.children.front().type_token >> 24) == 2)
                parent = constructed_base(plan, spec, source);
        }
        if (!parent) {
            charge(128);
            parent = imports_.bind(plan, source, token);
        }
        parents_.emplace(source, parent);
        return parent;
    }
    // Keep enumeration and publication separate. A stream image must
    // remap every TypeDef to its own loader handle before returning Type[].
    std::vector<uint32_t> declared_types(const Plan& plan, uint32_t parent, uint32_t flags, bool exported) {
        std::vector<uint32_t> ids;
        for (const auto& entry : plan.classes) {
            charge(4);
            if (entry.first == image_query::local_module) continue;
            if (parent) {
                if (entry.second.enclosing != parent) continue;
                const auto access = (entry.second.attributes & 7u) == 2 ? 16u : 32u;
                if (!(flags & access)) continue;
            } else if (exported && !properties::visible(plan, entry.first)) {
                continue;
            }
            ids.push_back(entry.first);
        }
        return ids;
    }
    Number type_arguments(const std::vector<uint32_t>& ids, FieldRefs& fields) {
        if (ids.empty() && empty_types_) return {Kind::MemberArray, empty_types_};
        const auto result = list(type, 0, ids, fields);
        if (ids.empty()) empty_types_ = static_cast<uint32_t>(arrays_.size());
        return result;
    }
    Number new_types(int32_t count) {
        if (count < 0) throw StorageError{6, "System.OverflowException"};
        const auto size = static_cast<size_t>(count);
        if (size > remaining_ / 12) throw StorageError{7, "reflection query budget"};
        charge(64 + size * 12);
        // newarr always produces a distinct identity, including new Type[0].
        arrays_.push_back({Kind::RuntimeType, std::vector<uint64_t>(size)});
        return {Kind::MemberArray, arrays_.size()};
    }
    template<class Visit>
    void trace_owners(uint32_t id, Visit visit) const {
        if (!id || id > arrays_.size()) throw StorageError{3, "invalid reflected array"};
        const auto& values = arrays_[id - 1];
        if (values.item == Kind::RuntimeType) {
            for (const auto value : values.values) visit(token(value));
        } else if (values.item == Kind::ReflectedParameter) {
            for (const auto value : values.values) {
                const auto owner = parameter_fields(token(value)).private_method;
                if (owner) visit(owner);
            }
        }
    }
    void set_type(uint32_t id, int32_t index, uint32_t value) {
        if (static_cast<uint32_t>(index) >= length(id)) throw StorageError{6, "System.IndexOutOfRangeException"};
        auto& values = arrays_[id - 1];
        if (values.item != Kind::RuntimeType) throw StorageError{3, "expected reflected type array"};
        values.values[static_cast<uint32_t>(index)] = value;
    }
    void set_element(uint32_t id, int32_t index, Kind kind, uint32_t value) {
        if (static_cast<uint32_t>(index) >= length(id)) throw StorageError{6, "System.IndexOutOfRangeException"};
        auto& values = arrays_[id - 1];
        if (values.item == Kind::RuntimeType) {
            if (kind != Kind::RuntimeType && kind != Kind::Null) throw StorageError{3, "expected reflected type"};
            values.values[static_cast<uint32_t>(index)] = value;
            return;
        }
        if (values.item == Kind::ReflectedParameter) {
            if (kind != Kind::ReflectedParameter && kind != Kind::Null)
                throw StorageError{3, "expected reflected parameter"};
            if (value && value > parameters_.size()) throw StorageError{3, "invalid parameter handle"};
            values.values[static_cast<uint32_t>(index)] = value;
            return;
        }
        throw StorageError{3, "readonly reflected member array"};
    }
    uint32_t empty_parameters() const { return empty_parameters_; }
    void set_empty_parameters(uint32_t id) {
        if (!id || id > arrays_.size() || empty_parameters_)
            throw StorageError{3, "invalid empty parameter array"};
        const auto& arr = arrays_[id - 1];
        if (arr.item != Kind::ReflectedParameter || !arr.values.empty())
            throw StorageError{3, "invalid empty parameter array"};
        empty_parameters_ = id;
    }
    uint32_t new_parameters(uint32_t count) {
        if (count > 64) throw StorageError{7, "reflection query budget"};
        charge(64 + size_t{count} * 12);
        arrays_.push_back({Kind::ReflectedParameter, std::vector<uint64_t>(count)});
        return static_cast<uint32_t>(arrays_.size());
    }
    void copy_parameters(uint32_t dst, uint32_t src, uint32_t count) {
        if (!dst || dst > arrays_.size() || !src || src > arrays_.size() || dst == src)
            throw StorageError{3, "invalid parameter array copy"};
        auto& to = arrays_[dst - 1];
        const auto& from = arrays_[src - 1];
        if (to.item != Kind::ReflectedParameter || from.item != Kind::ReflectedParameter ||
            count > to.values.size() || count > from.values.size())
            throw StorageError{3, "invalid parameter array copy"};
        charge(size_t{count} * 8);
        std::copy_n(from.values.begin(), count, to.values.begin());
    }
    uint32_t cached_property_parameters(uint64_t self) const {
        const auto it = property_parameters_.find(self);
        return it == property_parameters_.end() ? 0u : it->second;
    }
    void cache_property_parameters(uint64_t self, uint32_t array_id) {
        if (!array_id || array_id > arrays_.size() || arrays_[array_id - 1].item != Kind::ReflectedParameter)
            throw StorageError{3, "invalid cached property parameter array"};
        charge(32);
        property_parameters_[self] = array_id;
    }
    uint32_t cached_method_parameters(uint64_t self) const {
        const auto it = method_parameters_.find(self);
        return it == method_parameters_.end() ? 0u : it->second;
    }
    void cache_method_parameters(uint64_t self, uint32_t array_id) {
        if (!array_id || array_id > arrays_.size() || arrays_[array_id - 1].item != Kind::ReflectedParameter)
            throw StorageError{3, "invalid cached method parameter array"};
        charge(32);
        method_parameters_[self] = array_id;
    }
    uint64_t property_accessor(const Tables& local, uint64_t self, bool setter) {
        index(local);
        const auto id = token(self);
        const auto& member = info(id);
        if (category(member) != property) throw StorageError{3, "expected reflected property"};
        uint32_t selected = 0;
        const uint32_t wanted = setter ? 1u : 2u;
        for (const auto& entry : member.semantics) {
            charge(8);
            if (entry.first != wanted || inherited_private(self, member.owner, entry.second)) continue;
            if (selected) throw StorageError{3, "duplicate index parameter accessor"};
            selected = entry.second;
        }
        return selected ? identity(selected, reflected(self) ? reflected(self) : member.owner) : 0u;
    }
    uint32_t index_accessor_parameters(const Plan& plan, const Tables& local, uint64_t prop_self,
                                       uint64_t method_self, bool setter, FieldRefs& fields) {
        index(local);
        const auto prop_id = token(prop_self);
        const auto& member = info(prop_id);
        if (category(member) != property) throw StorageError{3, "expected reflected property"};
        const auto expected = property_accessor(local, prop_self, setter);
        if (!expected || expected != method_self) throw StorageError{3, "mismatched index parameter accessor"};
        const auto& declaration = info(token(method_self));
        if (category(declaration) != method || declaration.owner != member.owner)
            throw StorageError{3, "invalid parameter method"};
        const auto* source = imported_member(prop_id) ? &imports_.image(member.owner) : nullptr;
        const auto& image = source ? source->image : *plan.image;
        const auto& t = source ? source->tables : local;
        const auto scope = declaring(prop_self, member.owner);
        const auto resolver = parameter_resolver(plan, scope, source != nullptr);
        const auto result = parameter_rows(t, image, source ? nullptr : &plan, declaration.metadata_token,
                                           member.owner, 0, member.metadata_token, setter, false, &resolver, fields);
        return static_cast<uint32_t>(result.bits);
    }
    uint32_t create_property_parameter(const IndexParameterInvocation::Draft& draft) {
        const auto& src = parameter_fields(draft.source_param);
        if (draft.position != src.position || draft.type != src.type || draft.flags != src.flags ||
            draft.token != (0x08000000u | src.row_id) || draft.has_name != !src.name.empty())
            throw StorageError{3, "inconsistent property index parameter"};
        charge(sizeof(Parameter) + src.name.size());
        parameters_.push_back({draft.position, draft.type, draft.flags, src.name, src.row_id,
                               src.owner, src.enum_tag, false, src.private_method});
        return static_cast<uint32_t>(parameters_.size());
    }
    uint32_t length(uint32_t id) const {
        if (!id || id > arrays_.size()) throw StorageError{3, "invalid reflected array"};
        return static_cast<uint32_t>(arrays_[id - 1].values.size());
    }
    Number get(uint32_t id, int32_t index) const {
        if (static_cast<uint32_t>(index) >= length(id)) throw StorageError{6, "System.IndexOutOfRangeException"};
        const auto& a = arrays_[id - 1];
        return {a.item, a.values[static_cast<uint32_t>(index)]};
    }
    const Parameter& parameter_fields(uint32_t id) const {
        if (!id || id > parameters_.size()) throw StorageError{3, "invalid parameter handle"};
        return parameters_[id - 1];
    }
    void cache_no_default(uint32_t id) {
        if (!id || id > parameters_.size()) throw StorageError{3, "invalid parameter cache handle"};
        parameters_[id - 1].no_default = true;
    }
    ParameterConstant parameter_constant(const Plan& plan, const Tables& local, uint32_t id,
                                         const Module* private_source) {
        const auto& data = parameter_fields(id);
        if ((private_source != nullptr) != (data.private_method != 0))
            throw StorageError{3, "inconsistent parameter scope"};
        const auto* source = imported_type(data.owner) ? &imports_.image(data.owner) : private_source;
        const auto storage = data.enum_tag ? member_scalar(data.enum_tag) : data.type;
        const bool allow_null_ref = !data.enum_tag && (
            array_identity(storage) != nullptr || struct_array_rank(storage) != 0 ||
            imported_type(storage) ||
            ((storage >> 24) == 2u && plan.classes.count(storage) && !plan.classes.at(storage).value_type));
        auto result = read_parameter_constant(source ? source->image : *plan.image, source ? source->tables : local,
                                              data.row_id, data.flags, storage, remaining_, allow_null_ref);
        if (data.enum_tag) result.enum_token = data.type;
        return result;
    }
    Number parameters(const Plan& plan, const Tables& local, uint64_t self, Type receiver, FieldRefs& fields) {
        index(local);
        const auto id = token(self);
        const auto& member = info(id);
        const bool indices = receiver == property;
        if ((!indices && receiver != method && receiver != ctor) || category(member) != receiver)
            throw StorageError{3, "invalid parameter owner"};
        const auto* source = imported_member(id) ? &imports_.image(member.owner) : nullptr;
        const auto& image = source ? source->image : *plan.image;
        const auto& t = source ? source->tables : local;
        uint32_t selected = id;
        bool setter = false;
        if (indices) {
            uint32_t get = 0, set = 0;
            for (const auto& entry : member.semantics) {
                charge(8);
                if ((entry.first != 1 && entry.first != 2) || inherited_private(self, member.owner, entry.second))
                    continue;
                auto& slot = entry.first == 2 ? get : set;
                if (slot) throw StorageError{3, "duplicate index parameter accessor"};
                slot = entry.second;
            }
            if (!get && !set) throw StorageError{5, "missing index parameter accessor"};
            selected = get ? get : set;
            setter = !get;
        }
        const auto& declaration = info(selected);
        if (category(declaration) != (indices ? method : receiver) || declaration.owner != member.owner)
            throw StorageError{3, "invalid parameter method"};
        const auto scope = declaring(self, member.owner);
        const auto resolver = parameter_resolver(plan, scope, source != nullptr);
        return parameter_rows(t, image, source ? nullptr : &plan, declaration.metadata_token,
                              member.owner, 0, indices ? member.metadata_token : 0, setter, true, &resolver, fields);
    }

    // External MethodInfo values hold a physical MethodDef, not an index
    // into this Lookup's local member table. Only registered modules can
    // be interned here. An unloadable method keeps its loader identity.
    Number method_parameters(const Module& module, uint32_t token_id, Type receiver,
                             uint32_t private_method, FieldRefs& fields) {
        const auto rid = row(token_id);
        const auto found = module.owners.find(token_id);
        if ((token_id >> 24) != 6 || !rid || rid > module.image.methods.size() ||
            found == module.owners.end() || module.image.methods[rid - 1].token != token_id)
            throw StorageError{3, "invalid parameter definition"};
        const auto& fn = module.image.methods[rid - 1];
        const bool constructor = (fn.flags & 0x1000u) && (fn.name == ".ctor" || fn.name == ".cctor");
        if (receiver != (constructor ? ctor : method))
            throw StorageError{3, "invalid parameter member kind"};
        const auto owner = private_method ? found->second : imports_.owner(&module, found->second);
        return parameter_rows(module.tables, module.image, nullptr, token_id, owner, private_method, 0, false, true,
                              nullptr, fields);
    }

private:
    Number parameter_rows(const Tables& t, const Image& image, const Plan* local_plan, uint32_t method_token,
                          uint32_t owner, uint32_t private_method, uint32_t indices, bool setter, bool trim_setter,
                          const ParameterResolver* resolver, FieldRefs& fields) {
        const auto rid = row(method_token);
        const auto& fn = image.methods.at(rid - 1);
        charge(fn.signature_size);
        const ParameterSignature sig(t, image, {fn.signature_offset, fn.signature_size}, false, local_plan, resolver);
        const auto count = fn.parameter_count;
        if (sig.count != count || sig.instance != ((fn.flags & 16u) == 0) || (setter && !count))
            throw StorageError{3, "parameter method signature mismatch"};
        const auto arity = count - static_cast<uint32_t>(setter);
        if (indices) {
            const auto blob = t.blob(t.get(23, row(indices), 2));
            charge(blob.size);
            const ParameterSignature prop(t, image, blob, true, local_plan, resolver);
            if (prop.count != arity || prop.instance != sig.instance ||
                !(prop.result == (setter ? sig.arguments[arity] : sig.result)) ||
                (setter && sig.result.type != static_cast<uint32_t>(Kind::VoidType)) ||
                !std::equal(prop.arguments.begin(), prop.arguments.begin() + arity, sig.arguments.begin()))
                throw StorageError{3, "indexer and parameter signatures disagree"};
        }
        const auto begin = t.get(6, rid, 5);
        const auto end = rid < t.count(6) ? t.get(6, rid + 1, 5) : t.count(8) + 1;
        if (!begin || end < begin || end > t.count(8) + 1 || end - begin > count + 1)
            throw StorageError{3, "invalid parameter range"};
        charge(64 + sizeof(Parameter) * count);
        std::array<uint32_t, 65> rows{};
        for (auto i = begin; i < end; ++i) {
            const auto seq = t.get(8, i, 1);
            if (seq > count || rows[seq]) throw StorageError{3, "invalid parameter sequence"};
            rows[seq] = i;
        }
        // Sequence zero describes the return value. Missing Param rows are
        // legal. The signature still defines their position and type.
        const auto published = trim_setter ? arity : count;
        std::vector<uint32_t> result;
        for (uint32_t i = 0; i < published; ++i) {
            const auto row_id = rows[i + 1];
            const auto flags = row_id ? t.get(8, row_id, 0) : 0u;
            if (sig.arguments[i].required_in && (flags & 3u) != 1u)
                throw StorageError{5, "inconsistent readonly parameter direction"};
            const auto name = row_id ? t.string(t.get(8, row_id, 2)) : std::string_view{};
            charge(name.size());
            // The lookup can outlive a detached private image. Own the name
            // so disposal of the #Strings heap leaves no dangling view.
            parameters_.push_back({i, sig.arguments[i].type, flags, std::string(name), row_id, owner,
                                   sig.arguments[i].enum_tag, false, private_method});
            result.push_back(static_cast<uint32_t>(parameters_.size()));
        }
        return list(parameter_info, 0, result, fields);
    }

public:
    void store_field(uint32_t id, int32_t pos, uint32_t source) {
        charge(48);
        field_overrides_[identity(id, static_cast<uint32_t>(pos))] = source;
    }
    Number field_element(uint32_t id, int32_t pos, uint32_t item) const {
        const auto override_type = field_overrides_.find(identity(id, static_cast<uint32_t>(pos)));
        if (override_type != field_overrides_.end()) return {Kind::FieldInfo, identity(item, override_type->second)};
        const auto i = field_sources_.find(id);
        return {Kind::FieldInfo, !item || i == field_sources_.end() ? item : identity(item, i->second)};
    }
    Number common(const Tables& t, StringPool& strings, uint64_t self, properties::Id op) {
        if (!token(self)) throw StorageError{6, "System.NullReferenceException"};
        index(t);
        const auto& entry = info(token(self));
        switch (op) {
        case properties::Id::Name:
            charge(entry.name.size());
            return {Kind::String, domain_metadata_string(strings, entry.name)};
        case properties::Id::MetadataToken: return {Kind::I32, entry.metadata_token};
        case properties::Id::MemberModule:
            return {Kind::RuntimeModule, imported_type(entry.owner) ? imports_.unit(entry.owner) : image_query::local_module};
        case properties::Id::IsCollectible: return {Kind::I32, 0};
        case properties::Id::MemberType: return {Kind::I32, category_id(category(entry))};
        case properties::Id::DeclaringType: return {Kind::RuntimeType, exposed(declaring(self, entry.owner))};
        case properties::Id::ReflectedType:
            return {Kind::RuntimeType, exposed(reflected(self) ? reflected(self) : entry.owner)};
        default: throw StorageError{5, "unsupported reflected member property"};
        }
    }
    // RuntimeTypeCache borrows this lookup's name index and physical
    // signatures. The linked RuntimeType and binder IL filter and select.
    void property_search(LinkedTypeQuery::Search& request, const Plan& plan,
                         const metadata::PeView& pe, const Tables& local,
                         StringPool& strings, FieldRefs& fields) {
        request.owner = member_scope(plan, request.owner);
        const auto source = request.owner;
        if (request.name) request.key = strings.text(request.name);
        const auto signature = [this, &plan, &local, source](uint32_t id) {
            const auto& entry = info(id);
            if (category(entry) != property) throw StorageError{3, "invalid property candidate"};
            const auto* image = imported_member(id) ? &imports_.image(entry.owner) : nullptr;
            const auto& t = image ? image->tables : local;
            const auto blob = t.blob(t.get(23, row(entry.metadata_token), 2));
            charge(blob.size);
            const auto scope = declaring(identity(id, source), entry.owner);
            const auto resolver = parameter_resolver(plan, scope, image != nullptr);
            return ParameterSignature(t, image ? image->image : *plan.image, blob, true,
                                      image ? nullptr : &plan, &resolver);
        };
        request.members = [this, &request, &plan, &pe, &local, &strings, &fields, signature, source](bool constructor,
                                                                                                 bool ignore,
                                                                                                 std::u16string_view key) {
            if (constructor || ignore || key != request.key) throw StorageError{3, "wrong property cache view"};
            const Call call{{property, {text, integer}, true}, type, 0, Builtin::ImageQuery,
                            static_cast<uint32_t>(Op::One)};
            const uint64_t args[] = {request.name, 124}; // all visibilities, including inherited statics
            std::vector<uint32_t> ids;
            invoke(call, source, args, plan, pe, local, strings, fields, &ids);
            std::vector<LinkedTypeQuery::Candidate> found;
            for (const auto id : ids) {
                const auto& entry = info(id);
                const bool inherited = declaring(identity(id, source), entry.owner) != source;
                const auto sig = signature(id);
                const auto access = included(property, entry, 92u, inherited) ? 16u : 32u;
                const auto scope = sig.instance ? 4u : 8u;
                const auto flags = access | scope | (inherited ? (sig.instance ? 2u : 66u) : 0u);
                if (found.size() >= 64) throw StorageError{7, "property candidate limit"};
                found.push_back({id, flags, sig.count});
            }
            return found;
        };
        request.parameters = [signature](uint32_t id) {
            const auto sig = signature(id);
            std::vector<uint32_t> types;
            for (uint32_t i = 0; i < sig.count; ++i) types.push_back(sig.arguments[i].type);
            return types;
        };
        request.return_type = [signature](uint32_t id) { return signature(id).result.type; };
        request.method_name = [this](uint32_t id) { return info(id).name; };
        request.can_cast = [this, &plan, &pe, &local](uint32_t from, uint32_t to) {
            if (from == to || to == static_cast<uint32_t>(Kind::Object)) return true;
            if (byref_element(from) || byref_element(to)) return false;
            if (imported_type(to)) {
                if (imported_type(from) ||
                    ((from >> 24) == 2u && plan.classes.count(from) &&
                     !plan.classes.at(from).is_interface && !plan.classes.at(from).value_type)) {
                    auto current = from;
                    for (uint32_t depth = 0; depth < 64; ++depth) {
                        const auto next = base(plan, pe, local, current);
                        if (next == to) return true;
                        if (!next || next == static_cast<uint32_t>(Kind::Object)) break;
                        current = next;
                    }
                }
                return false;
            }
            if (imported_type(from)) {
                if ((to >> 24) == 2u && plan.classes.count(to) && plan.classes.at(to).is_interface)
                    throw StorageError{5, "unsupported property parameter relationship"};
                return false;
            }
            const auto answer = properties::relation(plan, properties::Id::AssignableFrom, to, from);
            if (answer < 0) throw StorageError{5, "unsupported property parameter relationship"};
            return answer != 0;
        };
        request.element = [this, &plan, &local, source](uint32_t id) {
            if (byref_element(id)) return 0x10u;
            if (struct_array_element(plan, id)) return 0x1du;
            if (id == source || imported_type(id) || constructed(id)) return 0x12u;
            if (id == static_cast<uint32_t>(Kind::Decimal) || id == static_cast<uint32_t>(Kind::DateTime))
                return 0x11u;
            if (id == static_cast<uint32_t>(Kind::Object)) return 0x12u;
            if ((id >> 24) == 2u && plan.classes.count(id)) {
                const auto tag = enum_storage_tag(local, *plan.image, plan.classes, id);
                if (tag) return static_cast<uint32_t>(tag);
                return plan.classes.at(id).value_type ? 0x11u : 0x12u;
            }
            throw StorageError{5, "unsupported property search type"};
        };
        request.enclosing = [&plan](uint32_t id) {
            const auto cls = plan.classes.find(id);
            return cls == plan.classes.end() ? 0u : cls->second.enclosing;
        };
        request.component = [&plan](uint32_t id) {
            if (const auto ref = byref_element(id)) return ref;
            if (const auto* part = array_identity(id)) return static_cast<uint32_t>(part->element_kind);
            return struct_array_element(plan, id);
        };
        request.type_name = [this, &plan, &strings, &local, source](uint32_t id, bool full) -> std::u16string {
            auto format = [&](const auto& self, uint32_t item) -> std::u16string {
                if (const auto ref = byref_element(item)) return self(self, ref) + u"&";
                if (const auto elem = struct_array_element(plan, item)) return self(self, elem) + u"[]";
                if (item == static_cast<uint32_t>(Kind::Decimal)) return full ? u"System.Decimal" : u"Decimal";
                if (item == static_cast<uint32_t>(Kind::DateTime)) return full ? u"System.DateTime" : u"DateTime";
                for (const auto& part : array_identities) {
                    if (item != static_cast<uint32_t>(part.element_kind)) continue;
                    auto name = part.name.substr(0, part.name.size() - 2);
                    if (!full) name.remove_prefix(name.rfind('.') + 1);
                    return strings.text(domain_metadata_string(strings, name));
                }
                if (const auto* arr = array_identity(item)) {
                    auto name = arr->name;
                    if (!full) name.remove_prefix(name.rfind('.') + 1);
                    return strings.text(domain_metadata_string(strings, name));
                }
                const auto target = constructed(item) ? definition(plan, item) : item;
                if (target != source && !imported_type(target) && !plan.classes.count(target))
                    throw StorageError{5, "unsupported property display type"};
                const auto* image = imported_type(target) ? &imports_.image(target) : nullptr;
                const auto& t = image ? image->tables : local;
                const auto rid = row(image ? imports_.token(target) : target);
                const auto name = t.string(t.get(2, rid, 1));
                const auto ns = t.string(t.get(2, rid, 2));
                const auto display = full && !ns.empty() ? std::string(ns) + "." + std::string(name) : std::string(name);
                return strings.text(domain_metadata_string(strings, display));
            };
            return format(format, id);
        };
        request.publish = [](uint32_t id) { return id; };
    }

    Number selected_property(uint32_t id, uint32_t source) const {
        if (id && category(info(id)) != property) throw StorageError{3, "invalid selected property"};
        return {Kind::ReflectedProperty, id ? identity(id, source) : 0};
    }

    uint32_t field_accessor_state(uint64_t self) const {
        const auto id = token(self);
        const auto ref = reflected(self) ? reflected(self) :
                         (catalog_fields_.count(id) ? catalog_fields_.at(id).owner : info(id).owner);
        const auto it = field_accessors_.find(identity(id, ref));
        return it == field_accessors_.end() ? 0u : it->second;
    }

    void set_field_accessor_state(uint64_t self, uint32_t state) {
        const auto id = token(self);
        const auto ref = reflected(self) ? reflected(self) :
                         (catalog_fields_.count(id) ? catalog_fields_.at(id).owner : info(id).owner);
        charge(16);
        field_accessors_[identity(id, ref)] = state;
    }

    struct FieldDescriptor {
        uint64_t member_id = 0;
        uint32_t metadata_token = 0;
        uint32_t flags = 0;
        std::string_view name;
        uint32_t field_type = 0;
        uint32_t declaring_type = 0;
        uint32_t reflected_type = 0;
        const Module* source_module = nullptr;
        bool is_imported = false;
        bool is_literal = false;
        bool is_static = false;
        bool is_init_only = false;
        bool is_catalog = false;
        uint32_t enum_type_token = 0;
        uint8_t cor_element = 0;
        uint32_t plan_key = 0;
    };

    struct FieldConstant {
        uint32_t tag = 0;
        uint64_t bits = 0;
        std::u16string text;
    };

private:
    static bool is_local_enum(const Plan& plan, const Tables& local, uint32_t tid) {
        if (plan.enums.count(tid)) return true;
        const auto cls = plan.classes.find(tid);
        if (cls == plan.classes.end() || (cls->second.base >> 24) != 1) return false;
        const auto r = cls->second.base & 0xffffffu;
        return r && r <= local.count(1) && local.string(local.get(1, r, 1)) == "Enum" &&
               local.string(local.get(1, r, 2)) == "System";
    }

    // Framework TypeRefs belong to the loaded catalog. The application member
    // importer cannot represent their forwarding chains or their defining image.
    static uint32_t framework_field_class(const Plan& plan, const Tables& local, uint32_t token) try {
        if ((token >> 24) != 1 || !plan.dependencies) return 0;
        const auto rid = row(token);
        if (!bcl::net10::is_runtime_ref(local, rid, plan.image->bytes, local.string(local.get(1, rid, 2)),
                                       local.string(local.get(1, rid, 1)))) return 0;
        const auto id = plan.dependencies->reflected_declaration(*plan.image, *plan.image, token);
        const auto* resolved = plan.dependencies->reflected_generic(*plan.image, id);
        if (!resolved || !resolved->framework || resolved->value_type || resolved->definition || resolved->element)
            throw StorageError{5, "invalid reflected framework class"};
        return id;
    } catch (const metadata::ParseError& error) {
        throw StorageError{error.status, error.reason};
    }

    void decode_field_signature(const Plan& plan, const Tables& local, uint32_t raw_token, uint32_t scope,
                                uint32_t& out_type, uint8_t& out_elem, uint32_t& out_enum) {
        using E = metadata::ElementType;
        const auto* image = imported_type(scope) ? &imports_.image(scope) : nullptr;
        const auto& t = image ? image->tables : local;
        const auto& bytes = image ? image->image.bytes : plan.image->bytes;
        const auto blob = t.blob(t.get(4, row(raw_token), 2));
        charge(16 + blob.size);
        if (blob.size < 2 || bytes[blob.offset] != 6) throw StorageError{3, "invalid field signature"};
        auto node = metadata::decode_type_spec(bytes.data() + blob.offset + 1, blob.size - 1, blob.offset + 1,
                                               {t.count(2), t.count(1), 0x10000u, 0});
        while ((node.kind == E::RequiredModifier || node.kind == E::OptionalModifier) && !node.children.empty()) {
            node = node.children.front();
        }
        out_enum = 0;
        if (node.kind == E::Var) {
            out_type = imports_.argument(plan, scope, node.variable);
            out_elem = static_cast<uint8_t>(E::Object);
            return;
        }
        if (node.kind == E::SzArray && node.children.size() == 1) {
            const auto& child = node.children.front();
            const auto code = static_cast<uint32_t>(child.kind);
            if (child.kind == E::Class) {
                const auto tag = child.type_token >> 24;
                const auto coded = (row(child.type_token) << 2) | (tag == 1u ? 1u : 0u);
                const auto elem_t = (image || tag == 1u) ? exposed(imports_.named(plan, scope, coded))
                                                         : local_type(coded, plan);
                out_type = member_vector(plan, elem_t);
            } else {
                out_type = member_vector(plan, member_scalar(code));
            }
            out_elem = static_cast<uint8_t>(E::SzArray);
            return;
        }
        if (node.kind == E::Class || node.kind == E::ValueType) {
            const auto tag = node.type_token >> 24;
            const auto coded = (row(node.type_token) << 2) | (tag == 1u ? 1u : 0u);
            if (!image && tag == 2u) {
                out_type = local_type(coded, plan);
                out_elem = static_cast<uint8_t>(node.kind);
                if (node.kind == E::ValueType && is_local_enum(plan, local, out_type)) out_enum = out_type;
                return;
            }
            if (!image && tag == 1u && plan.literal_type_names.count(node.type_token)) {
                out_type = node.type_token;
                out_elem = static_cast<uint8_t>(node.kind);
                if (std::get<1>(plan.literal_type_names.at(node.type_token))) out_enum = node.type_token;
                return;
            }
            if (node.kind == E::Class) {
                out_type = image ? 0u : framework_field_class(plan, local, node.type_token);
                if (!out_type) out_type = exposed(imports_.named(plan, scope, coded));
                out_elem = static_cast<uint8_t>(E::Class);
                return;
            }
            throw StorageError{5, "unsupported external value field type"};
        }
        const auto code = static_cast<uint32_t>(node.kind);
        out_elem = static_cast<uint8_t>(code);
        out_type = member_scalar(code);
    }

    uint32_t resolve_plan_field_key(const Plan& plan, const Module* source, uint32_t raw_token,
                                    uint32_t owner_def, bool is_static) {
        if (!source) return plan.fields.count(raw_token) ? raw_token : 0u;
        for (const auto& item : plan.fields) {
            const auto& f = item.second;
            if (f.is_static != is_static || f.definition != raw_token) continue;
            if (is_static) {
                if (!f.owner_instance) continue;
                const auto owner = plan.closed_owners.find(f.owner_instance);
                if (owner != plan.closed_owners.end() && owner->second.defining_image == &source->image &&
                    f.owner == owner_def) {
                    return item.first;
                }
            } else if ((item.first >> 24) == 0xe3u && (f.owner >> 24) == 1u) {
                const auto mapped = imports_.bind(plan, 0, f.owner);
                if (&imports_.image(mapped) == source && imports_.token(mapped) == owner_def) {
                    return item.first;
                }
            }
        }
        return 0u;
    }

    static uint32_t kind_to_cor_element(Kind kind) {
        switch (kind) {
        case Kind::Boolean: return 2u;
        case Kind::Character: return 3u;
        case Kind::I8: return 4u;
        case Kind::U8: return 5u;
        case Kind::I16: return 6u;
        case Kind::U16: return 7u;
        case Kind::I32: return 8u;
        case Kind::U32: return 9u;
        case Kind::I64: return 10u;
        case Kind::U64: return 11u;
        case Kind::F32: return 12u;
        case Kind::F64: return 13u;
        case Kind::String: return 14u;
        case Kind::Null: return 18u;
        default: return 0u;
        }
    }

    void ensure_catalog_fields(const Plan& plan) {
        if (!catalog_fields_.empty() || plan.literal_types.empty()) return;
        for (const auto& item : plan.field_names) {
            const auto tok = item.first.second;
            if ((tok >> 24) != 0xf9u) continue;
            const auto attr = plan.field_attributes.find(tok);
            catalog_fields_.emplace(tok, CatalogField{
                item.first.first, attr == plan.field_attributes.end() ? 0x8056u : attr->second, item.second});
        }
    }

public:
    FieldDescriptor field_descriptor(const Plan& plan, const Tables& local, uint64_t self) {
        index(local);
        ensure_catalog_fields(plan);
        const auto id = token(self);
        FieldDescriptor desc;
        desc.member_id = self;
        if (const auto cat = catalog_fields_.find(id); cat != catalog_fields_.end()) {
            desc.is_catalog = true;
            desc.metadata_token = id;
            desc.flags = cat->second.flags;
            desc.name = cat->second.name;
            desc.declaring_type = cat->second.owner;
            desc.reflected_type = reflected(self) ? reflected(self) : cat->second.owner;
            desc.is_literal = (desc.flags & 0x40u) != 0;
            desc.is_static = (desc.flags & 0x10u) != 0;
            desc.is_init_only = (desc.flags & 0x20u) != 0;
            const auto enum_it = plan.field_enum_types.find(id);
            if (enum_it != plan.field_enum_types.end()) {
                desc.field_type = enum_it->second;
                desc.enum_type_token = enum_it->second;
                desc.cor_element = 0x11u;
            } else {
                const auto c = plan.field_constants.at(id);
                desc.field_type = static_cast<uint32_t>(c.first == Kind::Null ? Kind::String : c.first);
                desc.cor_element = static_cast<uint8_t>(kind_to_cor_element(c.first == Kind::Null ? Kind::String : c.first));
            }
            return desc;
        }
        const auto& m = info(id);
        if (category(m) != field) throw StorageError{3, "invalid reflected field"};
        desc.metadata_token = m.metadata_token;
        desc.flags = m.flags;
        desc.name = m.name;
        desc.is_imported = imported_member(id);
        desc.source_module = desc.is_imported ? &imports_.image(m.owner) : nullptr;
        desc.is_literal = (m.flags & 0x40u) != 0;
        desc.is_static = (m.flags & 0x10u) != 0;
        desc.is_init_only = (m.flags & 0x20u) != 0;
        const auto decl_scope = declaring(self, m.owner);
        desc.declaring_type = exposed(decl_scope);
        desc.reflected_type = exposed(reflected(self) ? reflected(self) : m.owner);
        decode_field_signature(plan, local, m.metadata_token, decl_scope,
                               desc.field_type, desc.cor_element, desc.enum_type_token);
        if (!desc.is_literal) {
            const auto owner_def = desc.is_imported ? imports_.token(m.owner) : m.owner;
            desc.plan_key = resolve_plan_field_key(plan, desc.source_module, m.metadata_token,
                                                   owner_def, desc.is_static);
        }
        return desc;
    }

    FieldConstant field_constant(const Plan& plan, const Tables& local, const FieldDescriptor& desc) {
        FieldConstant out;
        if (desc.is_catalog) {
            const auto it = plan.field_constants.find(desc.metadata_token);
            if (it == plan.field_constants.end()) throw StorageError{3, "missing catalog constant"};
            out.tag = kind_to_cor_element(it->second.first);
            out.bits = it->second.second;
            if (it->second.first == Kind::String) out.text = plan.field_strings.at(desc.metadata_token);
            return out;
        }
        if (!desc.is_literal || (desc.flags & 0x8030u) != 0x8010u)
            throw StorageError{3, "invalid literal field declaration"};
        const auto& t = desc.source_module ? desc.source_module->tables : local;
        const auto& bytes = desc.source_module ? desc.source_module->image.bytes : plan.image->bytes;
        const auto field_rid = row(desc.metadata_token);
        uint32_t match = 0;
        charge(t.count(11) + 1);
        for (uint32_t r = 1; r <= t.count(11); ++r) {
            if (t.get(11, r, 1) != (field_rid << 2)) continue;
            if (match) throw StorageError{3, "duplicate field constant"};
            match = r;
        }
        if (!match) throw StorageError{3, "missing field constant"};
        const auto tag = t.get(11, match, 0);
        const auto blob = t.blob(t.get(11, match, 2));
        const auto* data = bytes.data() + blob.offset;
        if (tag == 0x0eu) {
            if (desc.cor_element != 0x0eu || (blob.size & 1u))
                throw StorageError{3, "invalid string constant"};
            charge(blob.size);
            out.tag = tag;
            out.text.reserve(blob.size / 2);
            for (size_t i = 0; i < blob.size; i += 2) {
                out.text.push_back(static_cast<char16_t>(data[i] | (uint16_t{data[i + 1]} << 8)));
            }
            return out;
        }
        if (tag == 0x12u) {
            const bool ref_ok = desc.cor_element == 0x0eu || desc.cor_element == 0x1cu ||
                                desc.cor_element == 0x12u || desc.cor_element == 0x1du;
            if (!ref_ok || blob.size != 4 || data[0] || data[1] || data[2] || data[3])
                throw StorageError{3, "invalid null constant"};
            out.tag = tag;
            return out;
        }
        if (tag < 2u || tag > 13u) throw StorageError{3, "unsupported field constant tag"};
        constexpr size_t widths[]{1, 2, 1, 1, 2, 2, 4, 4, 8, 8, 4, 8};
        if (blob.size != widths[tag - 2]) throw StorageError{3, "invalid field constant size"};
        if (desc.enum_type_token) {
            // Enum literal constant must match the enum's underlying primitive tag.
            uint32_t expected_tag = 8u;
            if (const auto u = plan.enum_underlying.find(desc.enum_type_token); u != plan.enum_underlying.end()) {
                expected_tag = kind_to_cor_element(u->second);
            } else if ((desc.enum_type_token >> 24) == 2u) {
                const auto er = row(desc.enum_type_token);
                const auto first = t.get(2, er, 4);
                const auto end = er < t.count(2) ? t.get(2, er + 1, 4) : t.count(4) + 1;
                for (auto i = first; i < end; ++i) {
                    if ((t.get(4, i, 0) & 0x10u) == 0 && t.string(t.get(4, i, 1)) == "value__") {
                        const auto eb = t.blob(t.get(4, i, 2));
                        if (eb.size >= 2 && bytes[eb.offset] == 6) expected_tag = bytes[eb.offset + 1];
                    }
                }
            }
            if (tag != expected_tag) throw StorageError{3, "enum constant type mismatch"};
        } else if (desc.cor_element != tag) {
            throw StorageError{3, "field constant type mismatch"};
        }
        uint64_t bits = 0;
        for (size_t i = 0; i < blob.size; ++i) bits |= uint64_t{data[i]} << (i * 8);
        out.tag = tag;
        out.bits = bits;
        return out;
    }

    void field_search(LinkedTypeQuery::Search& request, const Plan& plan,
                      const metadata::PeView& pe, const Tables& local,
                      StringPool& strings, FieldRefs&) {
        ensure_catalog_fields(plan);
        uint32_t raw_owner = request.owner;
        if (raw_owner == static_cast<uint32_t>(Kind::I32)) {
            for (const auto tok : plan.literal_types) {
                if (plan.types.count(tok) && plan.types.at(tok) == Type{Kind::I32}) {
                    raw_owner = tok;
                    break;
                }
            }
        }
        const auto source = member_scope(plan, raw_owner);
        request.owner = source;
        if (request.name) request.key = strings.text(request.name);
        if (!imported_type(source) && !plan.classes.count(definition(plan, source)) &&
            !plan.literal_types.count(source)) {
            throw StorageError{5, "field search requires a local, imported or literal type"};
        }
        request.interface_owner = !imported_type(source) && plan.classes.count(definition(plan, source)) &&
                                  plan.classes.at(definition(plan, source)).is_interface;

        request.members = [this, &plan, &pe, &local, &strings, source](bool all, bool ignore,
                                                                      std::u16string_view key) {
            index(local);
            std::vector<LinkedTypeQuery::Candidate> found;
            if (plan.literal_types.count(source)) {
                for (const auto& entry : catalog_fields_) {
                    if (entry.second.owner != source) continue;
                    if (!all && !matches(strings, entry.second.name, key, ignore)) continue;
                    const auto flags = entry.second.flags;
                    const auto access = (flags & 7u) == 6u ? 16u : 32u;
                    const auto scope_flag = (flags & 0x10u) ? 8u : 4u;
                    found.push_back({entry.first, access | scope_flag, 0});
                }
                return found;
            }
            auto scope = source;
            for (uint32_t depth = 0; scope; ++depth) {
                if (depth > 512) throw StorageError{7, "reflected base depth"};
                const auto* image = imported_type(scope) ? &imports_.image(scope) : nullptr;
                if (image) index(image->tables, image);
                const auto owner = image ? imports_.definition(scope) : definition(plan, scope);
                if (owner != scope) {
                    charge(48);
                    declaring_types_.emplace(identity(owner, source), scope);
                }
                const auto& classes = image ? image->classes : plan.classes;
                const auto current = classes.find(image ? imports_.token(scope) : owner);
                if (current == classes.end()) throw StorageError{5, "unprojected field search base"};
                const auto start = found.size();
                const auto group = declared_.find(owner);
                if (group != declared_.end()) {
                    for (const auto id : group->second) {
                        charge(8);
                        const auto& m = info(id);
                        if (category(m) != field) continue;
                        const auto access_bits = m.flags & 7u;
                        if (depth > 0 && access_bits <= 1u) continue;
                        if (!all && !matches(strings, m.name, key, ignore)) continue;
                        const auto access = access_bits == 6u ? 16u : 32u;
                        const bool is_stat = (m.flags & 0x10u) != 0;
                        const auto bf = access | (is_stat ? 8u : 4u) | (depth > 0 ? (is_stat ? 66u : 2u) : 0u);
                        if (found.size() >= 128) throw StorageError{7, "field candidate limit"};
                        found.push_back({id, bf, 0});
                    }
                }
                // Match CLR RuntimeTypeCache field ordering within each declaring type:
                // instance fields, then static fields, then literal constants.
                const auto rank = [&](uint32_t id) {
                    const auto attr = info(id).flags;
                    return (attr & 64u) ? 2 : (attr & 16u) ? 1 : 0;
                };
                std::stable_sort(found.begin() + start, found.end(),
                                 [&](const auto& lhs, const auto& rhs) { return rank(lhs.token) < rank(rhs.token); });
                if (current->second.is_interface || !current->second.base || current->second.extends_object) break;
                // A struct's System.ValueType base contributes no inherited fields.
                // Check its defining image before stopping the field walk.
                const auto parent = current->second.base;
                if (!image && current->second.value_type && (parent >> 24) == 1 &&
                    bcl::net10::is_runtime_ref(local, row(parent), plan.image->bytes, "System", "ValueType") &&
                    framework_field_class(plan, local, parent)) break;
                scope = base(plan, pe, local, scope);
            }
            return found;
        };
        request.declaring_type = [this, source](uint32_t id) {
            if (const auto cat = catalog_fields_.find(id); cat != catalog_fields_.end()) return cat->second.owner;
            return declaring(identity(id, source), info(id).owner);
        };
        request.parent_type = [this, &plan, &pe, &local](uint32_t tid) -> uint32_t {
            if (!tid || tid == static_cast<uint32_t>(Kind::Object) || plan.literal_types.count(tid)) return 0u;
            if (imported_type(tid)) return base(plan, pe, local, tid);
            const auto cls = plan.classes.find(definition(plan, tid));
            if (cls == plan.classes.end() || cls->second.is_interface || !cls->second.base) return 0u;
            return base(plan, pe, local, tid);
        };
        request.return_type = [this, &plan, &local, source](uint32_t id) {
            return field_descriptor(plan, local, identity(id, source)).field_type;
        };
        request.method_name = [this](uint32_t id) {
            if (const auto cat = catalog_fields_.find(id); cat != catalog_fields_.end()) return cat->second.name;
            return info(id).name;
        };
        request.element = [&plan](uint32_t id) {
            if (const auto cls = plan.classes.find(id); cls != plan.classes.end() && cls->second.value_type)
                return 0x11u;
            return 0x12u;
        };
        request.enclosing = [&plan](uint32_t id) {
            const auto cls = plan.classes.find(id);
            return cls == plan.classes.end() ? 0u : cls->second.enclosing;
        };
        request.component = [](uint32_t id) {
            const auto* part = array_identity(id);
            return part ? static_cast<uint32_t>(part->element_kind) : 0u;
        };
        request.type_name = [this, &plan, &strings, &local](uint32_t id, bool full) -> std::u16string {
            for (const auto& part : array_identities) {
                if (id != static_cast<uint32_t>(part.element_kind)) continue;
                auto name = part.name.substr(0, part.name.size() - 2);
                if (!full) name.remove_prefix(name.rfind('.') + 1);
                return strings.text(domain_metadata_string(strings, name));
            }
            if (id == static_cast<uint32_t>(Kind::String)) return full ? u"System.String" : u"String";
            if (id == static_cast<uint32_t>(Kind::Object)) return full ? u"System.Object" : u"Object";
            if (const auto lit = plan.literal_type_names.find(id); lit != plan.literal_type_names.end()) {
                std::string_view name = std::get<0>(lit->second);
                if (!full) {
                    const auto dot = name.rfind('.');
                    if (dot != std::string_view::npos) name.remove_prefix(dot + 1);
                }
                return strings.text(domain_metadata_string(strings, name));
            }
            const auto* image = imported_type(id) ? &imports_.image(id) : nullptr;
            const auto& t = image ? image->tables : local;
            const auto rid = row(image ? imports_.token(id) : id);
            const auto name = t.string(t.get(2, rid, 1));
            const auto ns = t.string(t.get(2, rid, 2));
            const auto display = full && !ns.empty() ? std::string(ns) + "." + std::string(name) : std::string(name);
            return strings.text(domain_metadata_string(strings, display));
        };
        request.publish = [](uint32_t id) { return id; };
    }

    Number selected_field(uint32_t id, uint32_t source) const {
        return {Kind::FieldInfo, id ? identity(id, source) : 0};
    }

    Number selected_fields(const std::vector<uint32_t>& ids, uint32_t source, FieldRefs& fields) {
        return list(field, source, ids, fields);
    }

    Number invoke(const Call& call, uint64_t self, const uint64_t* args, const Plan& plan,
                  const metadata::PeView& pe, const Tables& t,
                  StringPool& strings, FieldRefs& fields, std::vector<uint32_t>* property_ids = nullptr) {
        const bool non_public = call.id > static_cast<uint32_t>(Op::CurrentMethod);
        const auto op = static_cast<Op>(call.id - (non_public ? 64u : 0u));
        const auto result = call.signature.result;
        if (call.signature.instance && !token(self)) throw StorageError{6, "System.NullReferenceException"};
        if (op == Op::TypeInfo || op == Op::AsType) {
            const auto source = token(call.signature.instance ? self : args[0]);
            if (!source) throw StorageError{6, "System.ArgumentNullException"};
            return {Kind::RuntimeType, source};
        }
        if (op == Op::Assignable) {
            const auto lhs = token(call.signature.instance ? self : args[0]);
            const auto rhs = token(args[call.signature.instance ? 0 : 1]);
            if (!lhs) throw StorageError{6, "System.ArgumentNullException"};
            const auto flag = properties::relation(plan, properties::Id::AssignableFrom, lhs, rhs);
            if (flag < 0) throw StorageError{5, "unsupported type relationship"};
            return {Kind::I32, static_cast<uint32_t>(flag)};
        }
        if (op == Op::Equal || op == Op::NotEqual)
            return {Kind::I32, (op == Op::Equal) == same_view(t, args[0], args[1])};
        const bool module = call.owner.kind == Kind::RuntimeModule;
        if ((module && token(self) != image_query::local_module) ||
            (call.owner.kind == Kind::AssemblyContext && token(self) != embedded_assembly))
            throw StorageError{5, "metadata query for foreign image"};
        if (op == Op::BaseDefinition) {
            auto id = token(call.signature.instance ? self : args[0]);
            if (!id) throw StorageError{6, "System.ArgumentNullException"};
            if (imported_member(id)) throw StorageError{5, "imported method base definition"};
            index(t);
            const auto& original = info(id);
            if ((original.flags & 0x50) != 0x40 || plan.classes.at(original.owner).is_interface)
                return {Kind::MethodInfo, call.signature.instance ? self : args[0]};
            const auto signature = t.blob(t.get(6, row(id), 4));
            auto owner = original.owner;
            for (uint32_t depth = 0; !(info(id).flags & 0x100); ++depth) {
                if (depth > 512) throw StorageError{7, "reflected method override depth"};
                const auto base = plan.classes.find(owner);
                if (base == plan.classes.end() || (base->second.base >> 24) != 2)
                    throw StorageError{5, "external method base definition"};
                owner = base->second.base;
                const auto group = declared_.find(owner);
                if (group == declared_.end()) continue;
                for (const auto other : group->second) {
                    charge(8);
                    const auto& candidate = info(other);
                    if ((other >> 24) != 6 || candidate.name != original.name ||
                        (candidate.flags & 0x50) != 0x40) continue;
                    const auto sig = t.blob(t.get(6, row(other), 4));
                    if (sig.size != signature.size) continue;
                    charge(sig.size);
                    const auto* bytes = plan.image->bytes.data();
                    if (!std::equal(bytes + sig.offset, bytes + sig.offset + sig.size, bytes + signature.offset)) continue;
                    id = other;
                    break;
                }
            }
            return {Kind::MethodInfo, identity(id, info(id).owner)};
        }
        if (op == Op::Modules) {
            if (t.count(38)) throw StorageError{5, "multi-file assembly metadata"};
            return list({Kind::RuntimeModule}, 0, {image_query::local_module}, fields);
        }
        if (op == Op::Types || op == Op::ExportedTypes) {
            return list(type, 0, declared_types(plan, 0, 0, op == Op::ExportedTypes), fields);
        }
        if (op == Op::ResolveField || op == Op::ResolveMethod) {
            const auto id = token(args[0]);
            const auto table = id >> 24;
            if (op == Op::ResolveField && (table >= 45 || !row(id) || row(id) > t.count(table)))
                throw StorageError{6, "System.ArgumentOutOfRangeException"};
            if (table != (op == Op::ResolveField ? 4u : 6u)) {
                if (table == 10 || table == 43) throw StorageError{5, "external or specialized member token"};
                throw StorageError{6, "System.ArgumentException"};
            }
            if (!row(id) || row(id) > t.count(table)) throw StorageError{6, "System.ArgumentOutOfRangeException"};
            return {result.kind, id};
        }
        if (op == Op::One || op == Op::Declared || op == Op::Many || op == Op::RuntimeOne || op == Op::Initializer ||
            op == Op::Interfaces || op == Op::Interface) {
            const auto source = member_scope(plan, token(call.signature.instance ? self : args[0]),
                                             op == Op::One && result == method);
            if (!source) throw StorageError{6, "System.ArgumentNullException"};
            const auto item = op == Op::Many ? (result.kind == Kind::FieldInfoArray ? field : element(result)) : result;
            const bool reflected_method = item == method && op == Op::One && call.signature.instance &&
                                          call.signature.parameters.size() == 1 &&
                                          call.signature.parameters.front() == text && external_ancestry(plan, source);
            const bool scoped = item == field || item == property || reflected_method;
            const auto root = plan.classes.find(scoped ? definition(plan, source) : source);
            if (root == plan.classes.end() && !(scoped && imported_type(source)))
                throw StorageError{5, "member query requires a local type"};
            if (op == Op::Initializer) return {result.kind, root->second.initializer};
            const auto params = call.signature.parameters.size() - !call.signature.instance;
            if (!call.signature.instance) ++args;
            const bool many = op == Op::Many || op == Op::Interfaces;
            if (!many && !token(args[0])) throw StorageError{6, "System.ArgumentNullException"};
            const std::u16string key = many ? std::u16string{} : strings.text(token(args[0]));
            const auto flags = op == Op::Declared ? 62u : op == Op::RuntimeOne ? 28u : params > static_cast<size_t>(!many)
                             ? token(args[many ? 0 : 1]) : 28u;
            std::vector<uint32_t> ids;
            if (op == Op::Interfaces || op == Op::Interface) {
                for (auto id : root->second.interfaces) {
                    charge(4);
                    if ((id >> 24) != 2) throw StorageError{5, "external interface metadata"};
                    const auto name = t.string(t.get(2, row(id), 1));
                    const auto space = t.string(t.get(2, row(id), 2));
                    std::string full;
                    if (!space.empty() && key.find(u'.') != std::u16string::npos)
                        full = std::string(space) + "." + std::string(name);
                    if (many || matches(strings, full.empty() ? name : std::string_view(full), key, params > 1 && flags))
                        ids.push_back(id);
                }
                if (many) return type_arguments(ids, fields);
                if (ids.size() > 1) throw StorageError{6, "System.Reflection.AmbiguousMatchException"};
                return {Kind::RuntimeType, ids.empty() ? 0u : ids.front()};
            }
            if (item == type) {
                ids = declared_types(plan, source, flags, false);
                if (many) return type_arguments(ids, fields);
                ids.erase(std::remove_if(ids.begin(), ids.end(), [&](uint32_t id) {
                    return !matches(strings, t.string(t.get(2, row(id), 1)), key, (flags & 1) != 0);
                }), ids.end());
            } else {
                index(t);
                std::set<std::string_view> hidden_events;
                std::set<std::pair<std::string_view, std::string_view>> hidden_methods;
                std::map<std::string_view, std::vector<Property>> hidden_properties;
                uint32_t primary_scope = 0;
                auto scope = source;
                for (uint32_t depth = 0; scope; ++depth) {
                    if (depth > 512) throw StorageError{7, "reflected base depth"};
                    const auto* image = scoped && imported_type(scope) ? &imports_.image(scope) : nullptr;
                    if (image) index(image->tables, image);
                    const auto owner = image ? imports_.definition(scope) : scoped ? definition(plan, scope) : scope;
                    if (owner != scope) {
                        charge(48);
                        declaring_types_.emplace(identity(owner, source), scope);
                    }
                    const auto& classes = image ? image->classes : plan.classes;
                    const auto current = classes.find(image ? imports_.token(scope) : owner);
                    if (current == classes.end()) throw StorageError{5, "unprojected member base"};
                    const auto start = ids.size();
                    const auto group = declared_.find(owner);
                    if (group != declared_.end()) {
                        for (const auto id : group->second) {
                            charge(8);
                            const auto& m = info(id);
                            if (category(m) != item || !included(item, m, flags, depth != 0) ||
                                (!many && !matches(strings, m.name, key, (flags & 1) != 0))) continue;
                            if (item == event && !hidden_events.insert(m.name).second) continue;
                            if (reflected_method) {
                                if (!ids.empty()) {
                                    if (primary_scope == scope ||
                                        method_signature(plan, pe, t, info(ids.front()).metadata_token, primary_scope) !=
                                        method_signature(plan, pe, t, m.metadata_token, scope))
                                        throw StorageError{6, "System.Reflection.AmbiguousMatchException"};
                                    continue;
                                }
                                primary_scope = scope;
                            } else if (item == method) {
                                // A reflected key is not a row in the caller's MethodDef table.
                                const auto& origin = image ? image->tables : t;
                                const auto sig = origin.blob(origin.get(6, row(m.metadata_token), 4));
                                charge(sig.size);
                                const auto* bytes = (image ? image->image : *plan.image).bytes.data() + sig.offset;
                                const auto signature = std::make_pair(m.name,
                                    std::string_view(reinterpret_cast<const char*>(bytes), sig.size));
                                if (hidden_methods.count(signature)) continue;
                                if (!many || (m.flags & 0x140) == 0x40) hidden_methods.insert(signature);
                            }
                            if (item == property) {
                                const auto& origin = image ? image->tables : t;
                                const auto sig = origin.blob(origin.get(23, row(m.metadata_token), 2));
                                charge(sig.size);
                                const auto* data = (image ? image->image : *plan.image).bytes.data() + sig.offset;
                                const Property candidate{m.metadata_token, scope,
                                    std::string_view(reinterpret_cast<const char*>(data), sig.size)};
                                auto& seen = hidden_properties[m.name];
                                if (std::any_of(seen.begin(), seen.end(), [&](const Property& prior) {
                                        return same_property(plan, t, prior, candidate);
                                    })) continue;
                                seen.push_back(candidate);
                            }
                            ids.push_back(id);
                        }
                    }
                    // Runtime fields are grouped by storage class within
                    // each declaring type. Constants follow stored fields.
                    if (many && item == field) {
                        const auto rank = [&](uint32_t id) {
                            const auto attr = info(id).flags;
                            return (attr & 64) ? 2 : (attr & 16) ? 1 : 0;
                        };
                        std::stable_sort(ids.begin() + start, ids.end(),
                            [&](uint32_t lhs, uint32_t rhs) { return rank(lhs) < rank(rhs); });
                    }
                    if ((!many && ids.size() > start && item == field) || (flags & 2u) || item == ctor ||
                        current->second.is_interface || !current->second.base) break;
                    if (current->second.extends_object) {
                        if (item == method && (many || key == u"GetType" || key == u"ToString" ||
                            key == u"Finalize" || key == u"GetHashCode" || key == u"Equals" ||
                            key == u"MemberwiseClone" || key == u"ReferenceEquals"))
                            throw StorageError{5, "inherited System.Object methods"};
                        break;
                    }
                    scope = scoped ? base(plan, pe, t, scope) : current->second.base;
                }
            }
            if (property_ids) {
                if (many || item != property) throw StorageError{3, "invalid property cache request"};
                *property_ids = std::move(ids);
                return {Kind::ReflectedProperty, 0};
            }
            if (many) return list(item, source, ids, fields);
            if (ids.size() > 1) throw StorageError{6, "System.Reflection.AmbiguousMatchException"};
            return {result.kind, ids.empty() ? 0 : identity(ids.front(), item == type ? 0u : source)};
        }
        if (op == Op::MemberType) return {Kind::I32, category_id(call.owner)};
        if (op == Op::Critical || op == Op::SafeCritical || op == Op::Transparent)
            return {Kind::I32, op == Op::Critical};
        index(t);
        const auto id = token(self);
        const auto& m = info(id);
        const auto flags = m.flags;
        const auto access = flags & 7;
        switch (op) {
        case Op::Multicast: {
            const auto handler = value_type(plan, t, id, m.owner);
            const auto found = plan.classes.find(handler);
            if (found == plan.classes.end()) throw StorageError{5, "external event handler"};
            return {Kind::I32, found->second.delegate};
        }
        case Op::ValueType: return {Kind::RuntimeType, value_type(plan, t, m.metadata_token, declaring(self, m.owner))};
        case Op::Attributes: return {Kind::I32, flags};
        case Op::Special: return {Kind::I32, (flags & 0x200u) != 0};
        case Op::NonSerialized: return {Kind::I32, (flags & 0x80u) != 0};
        case Op::Pinvoke: return {Kind::I32, (flags & 0x2000u) != 0};
        case Op::Private: return {Kind::I32, access == 1};
        case Op::FamilyAssembly: return {Kind::I32, access == 2};
        case Op::Assembly: return {Kind::I32, access == 3};
        case Op::Family: return {Kind::I32, access == 4};
        case Op::FamilyOrAssembly: return {Kind::I32, access == 5};
        case Op::Public: return {Kind::I32, access == 6};
        default: break;
        }
        const bool allow = non_public || (!call.signature.parameters.empty() && token(args[0])) || op == Op::Read || op == Op::Write;
        const auto mask = op == Op::Getter || op == Op::Read ? 2u : op == Op::Setter || op == Op::Write ? 1u :
                          op == Op::Adder ? 8u : op == Op::Remover ? 16u : 32u;
        const auto source = reflected(self) ? reflected(self) : m.owner;
        std::vector<uint32_t> accessors;
        for (const auto& assoc : m.semantics) {
            charge(8);
            const auto attr = info(assoc.second).flags & 7;
            if ((!allow && attr != 6) || inherited_private(self, m.owner, assoc.second)) continue;
            if (op == Op::Accessors || op == Op::OtherMethods) {
                if (op == Op::Accessors || assoc.first == 4) accessors.push_back(assoc.second);
            } else if (mask == assoc.first) return {result.kind, result == integer ? 1 : identity(assoc.second, source)};
        }
        if (op == Op::Accessors || op == Op::OtherMethods) return list(method, source, accessors, fields);
        return {result.kind, 0};
    }
};

}  // namespace novaclr::vm::typed::member_query
#endif
