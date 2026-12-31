#include "layout_table.h"

#include "assignability.h"
#include "relation_index.h"
#include "base/kernel.h"

#include <algorithm>
#include <map>
#include <utility>

namespace novaclr::types {
namespace {

using Id = std::uint32_t;
using metadata::CliTables;
constexpr Id row_mask = 0x00ffffff;
constexpr Id max_depth = 64;

[[noreturn]] void reject(Error code, const char* reason, Id token) {
    throw Failure{code, reason, unknown_offset, unknown_offset, token};
}

StorageKind storage_leaf(const TypeInstance& type) {
    switch (type.element) {
        case 0x02: case 0x04: case 0x05: return StorageKind::Byte;
        case 0x03: case 0x06: case 0x07: return StorageKind::Int16;
        case 0x08: case 0x09: case 0x0c: return StorageKind::Int32;
        case 0x0a: case 0x0b: case 0x0d: return StorageKind::Int64;
        case 0x18: case 0x19: case 0x1b: return StorageKind::NativeInt;
        case 0x0e: case 0x1c: case 0x1d: return StorageKind::Reference;
        default: reject(Error::Unsupported, "No managed storage for this element type", type.definition.token);
    }
}

// The layout annotation belongs to a TypeDef. A field list must come from
// the closed owner, not from the signature of a particular MemberRef.
struct Declaration {
    LayoutRule rule;
    Id packing;
    Id declared_size;
};

struct LayoutRows {
    RelationIndex::Rows classes;
    RelationIndex::Rows fields;
    explicit LayoutRows(const CliTables& tables) : classes(tables, 15, 2), fields(tables, 16, 1) {}
};

Declaration declaration(const CliTables& tables, const LayoutRows& rows, Id token) {
    const Id flags = tables.column(token, 0);
    const Id layout = flags & 0x18;
    if (layout == 0x18) {
        reject(Error::BadImage, "Invalid type layout flags", token);
    }
    if ((flags & 0x1020) != 0) {
        reject(Error::Unsupported, "Imported or interface data layout", token);
    }
    Declaration result{layout == 0x10 ? LayoutRule::Explicit :
                       layout == 8 ? LayoutRule::Sequential : LayoutRule::Auto, 0, 0};
    bool found = false;
    rows.classes.visit(token & row_mask, [&](Id entry) {
        if (found) {
            reject(Error::BadImage, "Duplicate ClassLayout declaration", token);
        }
        found = true;
        result.declared_size = tables.column(entry, 1);
        result.packing = tables.column(entry, 0);
    });
    return result;
}

Id method_impl_token(const CliTables& tables, Id coded, Id row) {
    const Id rid = coded >> 1;
    const bool member_ref = (coded & 1u) != 0;
    const Id table_id = member_ref ? 10u : 6u;
    if (!rid || rid > tables.rows(table_id)) {
        reject(Error::BadImage, "Invalid MethodImpl method token", row);
    }
    return (table_id << 24) | rid;
}

bool is_finalize_signature_tree(const metadata::SignatureTree& sig) noexcept {
    return sig.calling_convention == 0x20 &&
           sig.generic_count == 0 &&
           sig.parameters.empty() &&
           sig.return_type.element == 0x01 &&
           sig.return_type.modifiers.empty() &&
           sig.return_type.children.empty();
}

struct FinalizerSlot {
    // Exact closed MethodId occupying the System.Object::Finalize vtable slot.
    MethodId slot = 0;
    // Nonzero iff the resolved slot differs from System.Object::Finalize.
    MethodId override_method = 0;
    // True once an ancestor introduced a `newslot virtual void Finalize()`
    // without overriding Object::Finalize, hiding implicit name-based overrides.
    bool implicit_hidden = false;
    // Closed MethodIds along the inheritance chain that have occupied the
    // Object::Finalize vtable slot (always starts with System.Object::Finalize).
    std::vector<MethodId> lineage;
};

Id inline_length(InstantiationTable& table, TypeId owner, const CliTables& tables) {
    const auto attrs = core_type_attributes(table, owner, "System.Runtime.CompilerServices", "InlineArrayAttribute");
    if (attrs.empty()) {
        return 0;
    }
    const Id attr = attrs.front();
    const Id ctor = tables.column(attr, 1);
    const bool member = (ctor & 7) == 3;
    const Id method = (member ? 0x0a000000 : 0x06000000) | (ctor >> 3);
    const auto signature = tables.blob(tables.column(method, member ? 2 : 4));
    const auto blob = tables.blob(tables.column(attr, 2));
    // instance void .ctor(int32), one little-endian argument, no named data
    if (attrs.size() != 1 || signature.size != 4 || signature.data[0] != 0x20 ||
        signature.data[1] != 1 || signature.data[2] != 1 || signature.data[3] != 8 ||
        blob.size != 8 || blob.data[0] != 1 || blob.data[1] || blob.data[6] || blob.data[7]) {
        reject(Error::BadImage, "Invalid inline array declaration", attr);
    }
    const Id count = Id{blob.data[2]} | (Id{blob.data[3]} << 8) |
                     (Id{blob.data[4]} << 16) | (Id{blob.data[5]} << 24);
    if (!count || count > INT32_MAX) {
        reject(Error::BadImage, "Invalid inline array length", attr);
    }
    return count;
}

// Only the three audited win-x64 CoreLib fields may reserve a non-GC
// word for a VM resource window identifier. This does not create a layout
// for PTR itself. Access requires resource_offset and a checked window.
bool resource_word(InstantiationTable& table, const FieldInstance& field) {
    const auto& scope = table.scope();
    const auto def = field.definition;
    const auto& owner = table.type(field.owner);
    if (field.flags != 1 || def.image != scope.core_library() || !scope.is_framework(def.image) ||
        owner.definition.image != def.image || !owner.arguments.empty()) {
        return false;
    }
    const auto& rows = scope.image(def.image).tables();
    const auto& pointer = table.type(field.value);
    const auto check = [&](const char* ns, const char* type, const char* name, std::uint8_t element) {
        const auto sig = rows.blob(rows.column(def.token, 2));
        return scope.find_type(def.image, ns, type) == owner.definition &&
               rows.string(rows.column(def.token, 1)) == name && sig.size == 3 &&
               sig.data[0] == 6 && sig.data[1] == 0x0f && sig.data[2] == element &&
               pointer.element == 0x0f && pointer.arguments.size() == 1 &&
               pointer.arguments[0] == table.primitive(element);
    };
    switch (def.token) {
    case 0x04000838: return check("System.Resources", "ResourceReader", "_nameHashesPtr", 8);
    case 0x0400083a: return check("System.Resources", "ResourceReader", "_namePositionsPtr", 8);
    case 0x04001fb8: return check("System.IO", "UnmanagedMemoryStream", "_mem", 5);
    default: return false;
    }
}

// The four intrinsic fixed-width vector value types have alignment requirements
// independent of ordinary field packing. Size alone never grants these rules.
bool fixed_vector(InstantiationTable& table, TypeId id, const std::vector<FieldId>& fields,
                  const Declaration& spec) {
    const auto& scope = table.scope();
    const auto& type = table.type(id);
    const bool single = spec.declared_size == 8;
    const bool paired = spec.declared_size == 16 || spec.declared_size == 32 || spec.declared_size == 64;
    if (scope.core_library() != type.definition.image || !scope.is_framework(type.definition.image) ||
        type.arguments.size() != 1 || spec.packing || (!single && !paired) ||
        fields.size() != (single ? 1u : 2u)) {
        return false;
    }
    const auto element = table.type(type.arguments[0]).element;
    if (!((element >= 4 && element <= 0x0d) || element == 0x18 || element == 0x19)) {
        return false;
    }
    constexpr auto ns = "System.Runtime.Intrinsics";
    const auto core = type.definition.image;
    const auto first = table.field(fields.front()).value;
    if (single) {
        if (!(type.definition == scope.find_type(core, ns, "Vector64`1")) ||
            first != table.primitive(0x0b)) {
            return false;
        }
    } else {
        const char* expected_name = spec.declared_size == 16 ? "Vector128`1"
                                  : spec.declared_size == 32 ? "Vector256`1"
                                                             : "Vector512`1";
        const char* half_name = spec.declared_size == 16 ? "Vector64`1"
                              : spec.declared_size == 32 ? "Vector128`1"
                                                         : "Vector256`1";
        const auto& half = table.type(first);
        if (!(type.definition == scope.find_type(core, ns, expected_name)) ||
            first != table.field(fields[1]).value ||
            !(half.definition == scope.find_type(core, ns, half_name)) ||
            half.arguments != type.arguments) {
            return false;
        }
    }
    return core_type_attributes(table, id, "System.Runtime.CompilerServices", "IntrinsicAttribute").size() == 1;
}

struct Entry {
    ManagedLayout layout;
    StackLayout view;
    std::vector<FieldId> fields;
    bool stack_only;
    Id repeat;

    Entry(const ManagedLayout& value, std::vector<FieldId> declared, bool restricted,
          std::vector<Id> borrows, Id count = 0)
        : layout(value), view{layout, std::move(borrows)}, fields(std::move(declared)),
          stack_only(restricted), repeat(count) {}
    Entry(const Entry&) = delete;
};

struct ActiveLayout {
    std::vector<TypeId>& path;
    ActiveLayout(std::vector<TypeId>& active, TypeId id, Id token,
                 const char* cycle_reason = "Recursive inline value layout") : path(active) {
        if (std::find(path.begin(), path.end(), id) != path.end()) {
            reject(Error::BadImage, cycle_reason, token);
        }
        if (path.size() >= max_depth) {
            reject(Error::LimitExceeded, "Managed layout nesting limit", token);
        }
        path.push_back(id);
    }
    ~ActiveLayout() { path.pop_back(); }
};

}  // namespace

struct LayoutTable::State {
    InstantiationTable& table;
    LayoutTarget target;
    std::map<TypeId, Entry> slots;
    std::map<TypeId, Entry> classes;
    std::map<TypeId, FinalizerSlot> finalizers;
    std::map<TypeId, NullableLayout> nullables;
    std::map<Id, LayoutRows> indices;
    std::vector<TypeId> pending;
    std::vector<TypeId> pending_finalizers;
    MethodId object_finalize_method = 0;

    State(InstantiationTable& owner, LayoutTarget model) : table(owner), target(model) {
        if ((target.pointer_bytes != 4 && target.pointer_bytes != 8) || target.align64_bytes != 8) {
            throw Failure{Error::Unsupported, "Metadata layout requires a supported 32-bit or 64-bit target"};
        }
    }

    MethodId object_finalize() {
        if (object_finalize_method) {
            return object_finalize_method;
        }
        const auto root = table.primitive(0x1c);
        const auto def = table.type(root).definition;
        if (!def.token) {
            reject(Error::Unsupported, "Missing System.Object definition", 0);
        }
        const auto& image = table.scope().image(def.image);
        const auto& tables = image.tables();
        const Id first = tables.column(def.token, 5);
        const Id end = (def.token & row_mask) == tables.rows(2)
            ? tables.rows(6) + 1 : tables.column(def.token + 1, 5);
        MethodId found = 0;
        for (Id row = first; row < end; ++row) {
            const Id token = 0x06000000u | row;
            const auto info = image.method(token);
            if (info.name != "Finalize") {
                continue;
            }
            const auto sig = metadata::parse_signature(info.signature, metadata::SignatureKind::MethodDef);
            // System.Object::Finalize must be a single family virtual newslot
            // non-final non-abstract non-PInvoke instance void() without modifiers.
            if (found || (info.flags & 0x2577u) != 0x0144u || !is_finalize_signature_tree(sig)) {
                reject(Error::BadImage, "Invalid System.Object::Finalize declaration", token);
            }
            found = table.declared_method(root, token);
        }
        if (!found) {
            reject(Error::BadImage, "Missing System.Object::Finalize declaration", def.token);
        }
        object_finalize_method = found;
        return found;
    }

    FinalizerSlot resolve_finalizer(TypeId id, const FinalizerSlot& parent) {
        const auto def = table.type(id).definition;
        const auto& image = table.scope().image(def.image);
        const auto& tables = image.tables();
        const auto& relations = table.relations(def.image);
        const bool is_abstract_type = (tables.column(def.token, 0) & 0x80u) != 0;

        FinalizerSlot result = parent;
        const auto& parent_method = table.method(parent.slot);
        const bool parent_final = (parent_method.flags & 0x20u) != 0;

        const auto lineage_matches_name = [&](std::string_view name) {
            for (const MethodId ancestor : parent.lineage) {
                const auto adef = table.method(ancestor).definition;
                if (table.scope().image(adef.image).method(adef.token).name == name) {
                    return true;
                }
            }
            return false;
        };
        const auto in_lineage = [&](MethodId candidate) {
            return std::find(parent.lineage.begin(), parent.lineage.end(), candidate) != parent.lineage.end();
        };

        // Step 1: Explicit MethodImpl overrides targeting System.Object::Finalize
        // or any inherited override in its slot lineage.
        MethodId explicit_body = 0;
        Id explicit_row = 0;
        relations.implementations.visit(def.token & row_mask, [&](Id impl) {
            const Id decl_coded = tables.column(impl, 2);
            const Id decl_token = method_impl_token(tables, decl_coded, impl);
            const bool decl_ref = (decl_coded & 1u) != 0;
            const auto decl_blob = tables.blob(tables.column(decl_token, decl_ref ? 2 : 4));
            const auto decl_kind = decl_ref ? metadata::SignatureKind::MemberRef
                                            : metadata::SignatureKind::MethodDef;
            const auto decl_sig = metadata::parse_signature(decl_blob, decl_kind);
            if (decl_sig.kind == metadata::SignatureKind::Field) {
                reject(Error::BadImage, "MethodImpl declaration is a field", impl);
            }
            const auto decl_name = tables.string(tables.column(decl_token, decl_ref ? 1 : 3));
            if (!lineage_matches_name(decl_name) || !is_finalize_signature_tree(decl_sig)) {
                return;
            }
            const MethodId declared = table.bind_method_in(id, decl_token);
            if (!in_lineage(declared)) {
                // Interface methods named Finalize() or unrelated newslot slots
                // are not in the System.Object::Finalize vtable slot lineage.
                return;
            }
            if (explicit_body) {
                reject(Error::BadImage, "Duplicate finalizer MethodImpl override", impl);
            }
            if (parent_final) {
                reject(Error::BadImage, "Cannot override a final finalizer", impl);
            }
            const Id body_coded = tables.column(impl, 1);
            const Id body_token = method_impl_token(tables, body_coded, impl);
            const bool body_ref = (body_coded & 1u) != 0;
            const auto body_blob = tables.blob(tables.column(body_token, body_ref ? 2 : 4));
            const auto body_kind = body_ref ? metadata::SignatureKind::MemberRef
                                            : metadata::SignatureKind::MethodDef;
            const auto body_sig = metadata::parse_signature(body_blob, body_kind);
            if (body_sig.kind == metadata::SignatureKind::Field || !is_finalize_signature_tree(body_sig)) {
                reject(Error::BadImage, "Finalizer MethodImpl body signature mismatch", impl);
            }
            const MethodId body = table.bind_method_in(id, body_token);
            const auto& body_info = table.method(body);
            if (body_info.owner != id) {
                reject(Error::BadImage, "Finalizer MethodImpl body must belong to the declaring type", impl);
            }
            if (body_info.flags & 0x10u) {
                reject(Error::BadImage, "Finalizer MethodImpl body must be an instance method", impl);
            }
            if (!(body_info.flags & 0x40u)) {
                reject(Error::BadImage, "Finalizer MethodImpl body must be virtual", impl);
            }
            if (body_info.flags & 0x2000u) {
                reject(Error::BadImage, "Finalizer cannot be a PInvoke method", impl);
            }
            explicit_body = body;
            explicit_row = impl;
        });

        // Step 2: Declared virtual instance void Finalize() methods on this type.
        const Id first = tables.column(def.token, 5);
        const Id end = (def.token & row_mask) == tables.rows(2)
            ? tables.rows(6) + 1 : tables.column(def.token + 1, 5);
        MethodId implicit_reuse = 0;
        bool declared_newslot_finalize = false;
        for (Id row = first; row < end; ++row) {
            const Id method_token = 0x06000000u | row;
            const auto info = image.method(method_token);
            if (info.name != "Finalize") {
                continue;
            }
            if ((info.flags & 0x10u) || !(info.flags & 0x40u)) {
                continue;
            }
            const auto sig = metadata::parse_signature(info.signature, metadata::SignatureKind::MethodDef);
            if (!is_finalize_signature_tree(sig)) {
                continue;
            }
            const MethodId closed = table.declared_method(id, method_token);
            if (info.flags & 0x100u) {
                if (closed != explicit_body) {
                    if (declared_newslot_finalize || implicit_reuse) {
                        reject(Error::BadImage, "Duplicate Finalize method declaration", method_token);
                    }
                    declared_newslot_finalize = true;
                }
                continue;
            }
            if (implicit_reuse || declared_newslot_finalize) {
                reject(Error::BadImage, "Duplicate Finalize method declaration", method_token);
            }
            implicit_reuse = closed;
        }

        if (declared_newslot_finalize) {
            result.implicit_hidden = true;
        }

        if (explicit_body) {
            if (implicit_reuse && implicit_reuse != explicit_body && !parent.implicit_hidden) {
                reject(Error::BadImage, "Conflicting implicit and explicit finalizer overrides", explicit_row);
            }
            result.slot = explicit_body;
            result.override_method = explicit_body;
            result.lineage.push_back(explicit_body);
        } else if (implicit_reuse && !parent.implicit_hidden) {
            const auto& info = table.method(implicit_reuse);
            const Id access = info.flags & 0x07u;
            if (access == 0u || access == 1u) {
                reject(Error::BadImage, "Inaccessible implicit finalizer override", info.definition.token);
            }
            if (info.flags & 0x2000u) {
                reject(Error::BadImage, "Finalizer cannot be a PInvoke method", info.definition.token);
            }
            if (parent_final) {
                reject(Error::BadImage, "Cannot override a final finalizer", info.definition.token);
            }
            result.slot = implicit_reuse;
            result.override_method = implicit_reuse;
            result.lineage.push_back(implicit_reuse);
        }

        if (!is_abstract_type && (table.method(result.slot).flags & 0x400u)) {
            reject(Error::BadImage, "Concrete class has an abstract finalizer",
                   table.method(result.slot).definition.token);
        }
        return result;
    }

    const FinalizerSlot& finalizer_slot(TypeId id) {
        const auto existing = finalizers.find(id);
        if (existing != finalizers.end()) {
            return existing->second;
        }
        const auto& type = table.type(id);
        const auto definition = type.definition;
        const Id token = definition.token;
        const ActiveLayout guard(pending_finalizers, id, token, "Cyclic class hierarchy in finalizer lookup");
        if (type.open_definition || !table.scope().core_library() || !token ||
            (type.element && type.element != 0x1c && type.element != 0x0e)) {
            reject(Error::Unsupported, "Aggregate requires a bound ordinary type", token);
        }
        const auto& tables = table.scope().image(definition.image).tables();
        const Id flags = tables.column(token, 0);
        if ((flags & 0x1020u) != 0) {
            reject(Error::Unsupported, "Imported or interface data layout", token);
        }
        const auto root = table.primitive(0x1c);
        if (id == root) {
            const MethodId obj_fin = object_finalize();
            return finalizers.emplace(id, FinalizerSlot{obj_fin, 0, false, {obj_fin}}).first->second;
        }
        const auto base = table.base_type(id);
        if (!base || table.is_value_type(id)) {
            reject(Error::Unsupported, "Invalid object layout", token);
        }
        FinalizerSlot parent;
        if (base == root) {
            const MethodId obj_fin = object_finalize();
            parent = FinalizerSlot{obj_fin, 0, false, {obj_fin}};
        } else {
            const auto parent_def = table.type(base).definition;
            if (!parent_def.token || (table.scope().image(parent_def.image).tables().column(parent_def.token, 0) & 0x100u)) {
                reject(Error::BadImage, "Invalid inherited type or sealed parent", token);
            }
            parent = finalizer_slot(base);
        }
        auto resolved = resolve_finalizer(id, parent);
        return finalizers.emplace(id, std::move(resolved)).first->second;
    }

    const Entry& slot(TypeId id) {
        const auto existing = slots.find(id);
        if (existing != slots.end()) {
            return existing->second;
        }
        const auto& type = table.type(id);
        if (type.open_definition) {
            reject(Error::Unsupported, "Open type has no storage layout", type.definition.token);
        }
        if (type.element == 0x16) {
            // A typed reference has a managed borrow and a type identity.
            // Only the first slot participates in the stack borrow map.
            const auto word = ManagedLayout::primitive(target, StorageKind::NativeInt);
            const auto layout = ManagedLayout::aggregate(target, {&word, &word});
            return slots.try_emplace(id, layout, std::vector<FieldId>{}, true, std::vector<Id>{0}).first->second;
        }
        if (type.element == 0 && table.is_value_type(id)) {
            return aggregate(id, false);
        }
        if (type.element == 0x1b) {
            return slots.try_emplace(id, ManagedLayout::function_pointer(target),
                                     std::vector<FieldId>{}, false, std::vector<Id>{}).first->second;
        }
        const bool byref = type.element == 0x10;
        const auto kind = byref ? StorageKind::NativeInt :
                          type.element ? storage_leaf(type) : StorageKind::Reference;
        const auto leaf = ManagedLayout::primitive(target, kind);
        std::vector<Id> borrows;
        if (byref) {
            borrows.push_back(0);
        }
        return slots.try_emplace(id, leaf, std::vector<FieldId>{}, byref, std::move(borrows)).first->second;
    }

    const Entry& class_entry(TypeId id) {
        const auto existing = classes.find(id);
        return existing != classes.end() ? existing->second : aggregate(id, true);
    }

    const Entry& aggregate(TypeId id, bool object) {
        const auto& type = table.type(id);
        const auto definition = type.definition;
        const Id token = definition.token;
        const ActiveLayout guard(pending, id, token);
        if (type.open_definition || !table.scope().core_library() || !token ||
            (type.element && type.element != 0x1c && type.element != 0x0e)) {
            reject(Error::Unsupported, "Aggregate requires a bound ordinary type", token);
        }
        const auto& tables = table.scope().image(definition.image).tables();
        const auto& rows = indices.try_emplace(definition.image, tables).first->second;
        const auto spec = declaration(tables, rows, token);
        const ManagedLayout* inherited = nullptr;
        if (object) {
            // Validate finalizer inheritance and overrides before publishing any layout.
            finalizer_slot(id);
            const auto root = table.primitive(0x1c);
            if (id != root) {
                const auto base = table.base_type(id);
                if (!base || table.is_value_type(id)) {
                    reject(Error::Unsupported, "Invalid object layout", token);
                }
                if (base != root) {
                    const auto parent = table.type(base).definition;
                    if (!parent.token || (table.scope().image(parent.image).tables().column(parent.token, 0) & 0x100)) {
                        reject(Error::BadImage, "Invalid inherited type or sealed parent", token);
                    }
                    if (spec.rule == LayoutRule::Explicit) {
                        reject(Error::Unsupported, "Explicit inherited layout", token);
                    }
                    const auto& prefix = class_entry(base);
                    inherited = &prefix.layout;
                }
            }
        } else if (table.base_type(id) != table.core_type("ValueType") &&
                   table.base_type(id) != table.core_type("Enum")) {
            reject(Error::Unsupported, "Unsupported aggregate base", token);
        }
        const bool restricted = is_byref_like(table, id);
        if (restricted && object) {
            reject(Error::BadImage, "Byref-like class cannot be allocated", token);
        }
        const Id repeat = object ? 0 : inline_length(table, id, tables);
        if (spec.rule == LayoutRule::Explicit && (object || restricted || !type.arguments.empty())) {
            reject(Error::Unsupported, "Unsupported explicit type shape", token);
        }
        auto fields = table.instance_fields(id);
        bool vector = false;
        if (spec.declared_size && spec.rule != LayoutRule::Explicit) {
            vector = fixed_vector(table, id, fields, spec);
            // A closed sequential type with no instance fields can carry
            // the CLI minimum one-byte size. Type arguments and static
            // fields do not contribute instance storage or GC slots.
            const bool empty_value = fields.empty() && (type.arguments.empty() || spec.declared_size == 1);
            if (object || restricted || repeat || spec.rule != LayoutRule::Sequential ||
                (!vector && !empty_value) ||
                table.base_type(id) != table.core_type("ValueType")) {
                reject(Error::Unsupported, "Unsupported declared size on a managed aggregate", token);
            }
        }
        if (spec.declared_size && spec.rule == LayoutRule::Sequential && !vector) {
            const auto pack = spec.packing;
            if (pack > 128 || (pack && (pack & (pack - 1)))) {
                reject(Error::BadImage, "Invalid sized block packing", token);
            }
            return slots.try_emplace(id, ManagedLayout::sized_block(target, spec.declared_size),
                                     std::move(fields), false, std::vector<Id>{}).first->second;
        }
        if (!object && table.base_type(id) == table.core_type("Enum")) {
            // Keep the enum's nominal identity in its TypeId. Its storage
            // and zero-offset backing field use the exact integral leaf.
            if (fields.size() != 1 || !(tables.column(token, 0) & 0x100) ||
                !type.arguments.empty() || spec.rule != LayoutRule::Auto ||
                spec.packing || restricted || repeat) {
                reject(Error::BadImage, "Invalid enum declaration", token);
            }
            const auto& field = table.field(fields.front());
            const auto element = table.type(field.value).element;
            if ((field.flags & 0x750) != 0x600 || element < 4 || element > 0x0b) {
                reject(Error::Unsupported, "Unsupported enum backing field", field.definition.token);
            }
            rows.fields.visit(field.definition.token & row_mask, [](Id row) {
                reject(Error::BadImage, "Explicit enum field position", row);
            });
            return slots.try_emplace(id, slot(field.value).layout, std::move(fields), false,
                                     std::vector<Id>{}).first->second;
        }
        std::vector<const ManagedLayout*> members;
        std::vector<Id> borrowed;
        std::vector<std::pair<Id, const StackLayout*>> stack_fields;
        Id borrow_count = 0;
        Id direct_borrows = 0;
        std::vector<Id> offsets;
        members.reserve(fields.size());
        for (const auto field_id : fields) {
            const auto& field = table.field(field_id);
            bool found = false;
            rows.fields.visit(field.definition.token & row_mask, [&](Id row) {
                if (found || spec.rule != LayoutRule::Explicit) {
                    reject(Error::BadImage, "Unexpected or duplicate FieldLayout", row);
                }
                offsets.push_back(tables.column(row, 0));
                found = true;
            });
            if (!found && spec.rule == LayoutRule::Explicit) {
                reject(Error::BadImage, "Missing explicit field position", field.definition.token);
            }
            if (field.owner != id || (field.flags & 0x150)) {
                reject(Error::BadImage, "Invalid instance field storage", field.definition.token);
            }
            if (object && table.type(field.value).element == 0x0f && resource_word(table, field)) {
                members.push_back(&slot(table.primitive(0x18)).layout);
                continue;
            }
            const Entry& nested = slot(field.value);
            if (nested.stack_only) {
                if (!restricted || spec.packing) {
                    reject(Error::Unsupported, "Stack-only field outside an unpacked ref struct", field.definition.token);
                }
                if (table.type(field.value).element == 0x10) {
                    if (members.size() != direct_borrows) {
                        reject(Error::Unsupported, "Unsupported direct byref position", field.definition.token);
                    }
                    ++direct_borrows;
                }
                if (nested.view.borrow_offsets.size() > UINT16_MAX - borrow_count) {
                    reject(Error::LimitExceeded, "Expanded borrow map exceeds limit", token);
                }
                borrow_count += static_cast<Id>(nested.view.borrow_offsets.size());
                stack_fields.emplace_back(static_cast<Id>(members.size()), &nested.view);
            }
            members.push_back(&nested.layout);
        }
        // Keep single leading borrows with an ordinary suffix. Multiple
        // direct borrows must cover every field of a sequential ref struct.
        if (direct_borrows > 1 && (direct_borrows != members.size() || spec.rule != LayoutRule::Sequential)) {
            reject(Error::Unsupported, "Mixed or auto-layout direct borrows", token);
        }
        // Compiler-generated inline arrays can be Auto. For a single
        // managed reference field both declarations use the same offset,
        // alignment and pointer stride. No unboxed aggregate is implied.
        if (repeat && (members.size() != 1 || spec.packing || restricted ||
                       (spec.rule != LayoutRule::Sequential &&
                        (spec.rule != LayoutRule::Auto || members.front()->kind() != StorageKind::Reference)))) {
            reject(Error::Unsupported, "Unsupported inline array shape", token);
        }
        const auto kind = object ? StorageKind::ObjectData : StorageKind::Value;
        const auto layout = [&] {
            if (vector) {
                return ManagedLayout::fixed_vector(target, members, spec.declared_size);
            }
            if (repeat) {
                return ManagedLayout::inline_array(*members.front(), repeat);
            }
            if (inherited) {
                // The ordinary loader accepts only IL. A ReadyToRun framework
                // class can require a rounded prefix for version resilience
                // across modules. Only CoreLib is closed over its own bases.
                if (!members.empty() && inherited->size_bytes() % target.pointer_bytes &&
                    table.scope().is_framework(definition.image) &&
                    table.scope().core_library() != definition.image) {
                    reject(Error::Unsupported, "Unverified framework base alignment", token);
                }
                return ManagedLayout::derived_class(*inherited, members, spec.rule, spec.packing);
            }
            if (spec.rule == LayoutRule::Explicit) {
                return ManagedLayout::explicit_value(target, members, offsets, spec.packing, spec.declared_size);
            }
            return ManagedLayout::aggregate(target, members, spec.rule, spec.packing, kind);
        }();
        // A string has variable trailing characters. This descriptor covers
        // only the prefix in the authenticated implementation image.
        if (type.element == 0x0e && (fields.size() != 2 || layout.size_bytes() != 6 ||
            table.field(fields[0]).value != table.primitive(8) || table.field(fields[1]).value != table.primitive(3) ||
            layout.field_offsets()[0] != 0 || layout.field_offsets()[1] != 4)) {
            reject(Error::Unsupported, "String prefix layout mismatch", token);
        }
        borrowed.reserve(borrow_count);
        const auto& refs = layout.reference_offsets();
        for (const auto& nested : stack_fields) {
            const Id start = layout.field_offsets()[nested.first];
            if (table.type(table.field(fields[nested.first]).value).element == 0x10 &&
                start != nested.first * target.pointer_bytes) {
                reject(Error::Unsupported, "Reordered direct byref field", token);
            }
            for (const Id relative : nested.second->borrow_offsets) {
                const Id position = start + relative;
                if (position % target.pointer_bytes || position + target.pointer_bytes > layout.size_bytes() ||
                    std::binary_search(refs.begin(), refs.end(), position)) {
                    reject(Error::BadImage, "Invalid embedded borrow position", token);
                }
                borrowed.push_back(position);
            }
        }
        std::sort(borrowed.begin(), borrowed.end());
        auto& cache = object ? classes : slots;
        return cache.try_emplace(id, layout, std::move(fields), restricted, std::move(borrowed), repeat)
            .first->second;
    }

    std::uint32_t field_offset(FieldId field, bool allow_finalizable) {
        const auto& info = table.field(field);
        if (table.type(info.value).element == 0x0f) {
            reject(Error::Unsupported, "Pointer fields have no ordinary offset", info.definition.token);
        }
        if (info.flags & 0x10) {
            reject(Error::BadArgument, "Static field has no instance offset", info.definition.token);
        }
        const auto& owner = table.type(info.owner);
        if (owner.element && owner.element != 0x1c && owner.element != 0x0e) {
            // Primitive backing fields use the scalar leaf, without recursively
            // requesting the layout of a field that has its containing type.
            const auto fields = table.instance_fields(info.owner);
            if (fields.size() == 1 && fields.front() == field && info.value == info.owner &&
                slot(info.owner).layout.kind() != StorageKind::Reference && !slot(info.owner).stack_only) {
                return 0;
            }
            reject(Error::Unsupported, "Unsupported primitive field shape", info.definition.token);
        }
        const bool is_value = table.is_value_type(info.owner);
        if (!is_value && !allow_finalizable) {
            const auto& fin = finalizer_slot(info.owner);
            if (fin.override_method) {
                reject(Error::Unsupported, "Finalizable object requires lifetime services",
                       table.method(fin.override_method).definition.token);
            }
        }
        const Entry& entry = is_value ? slot(info.owner) : class_entry(info.owner);
        const auto it = std::find(entry.fields.begin(), entry.fields.end(), field);
        if (it == entry.fields.end()) {
            reject(Error::BadImage, "Field outside closed layout", info.definition.token);
        }
        if (entry.layout.field_offsets().empty()) {
            return 0;  // verified enum backing field
        }
        return entry.layout.field_offsets()[static_cast<std::size_t>(it - entry.fields.begin())];
    }
};

LayoutTable::LayoutTable(InstantiationTable& table, LayoutTarget target)
    : state_(std::make_unique<State>(table, target)) {}

LayoutTable::~LayoutTable() = default;

bool LayoutTable::belongs_to(const InstantiationTable& table) const noexcept {
    return &state_->table == &table;
}

const ManagedLayout& LayoutTable::storage(TypeId type) {
    const Entry& entry = state_->slot(type);
    if (entry.stack_only) {
        reject(Error::Unsupported, "Stack-only value has no heap storage", state_->table.type(type).definition.token);
    }
    return entry.layout;
}

std::optional<NullableLayout> LayoutTable::nullable(TypeId id) {
    auto& table = state_->table;
    const auto& type = table.type(id);
    const auto core = table.scope().core_library();
    const auto def = type.definition;
    if (!core || def.image != *core || !def.token || type.arguments.empty()) {
        return std::nullopt;
    }
    const auto hit = state_->nullables.find(id);
    if (hit != state_->nullables.end()) {
        return hit->second;
    }
    if (!(def == table.scope().find_type(*core, "System", "Nullable`1"))) {
        return std::nullopt;
    }
    if (type.arguments.size() != 1 || table.base_type(id) != table.core_type("ValueType")) {
        reject(Error::BadImage, "Invalid nullable declaration", def.token);
    }
    const auto inner = type.arguments.front();
    if (!table.is_value_type(inner) || table.type(inner).element == 1 ||
        table.type(inner).definition == def || is_byref_like(table, inner)) {
        reject(Error::BadImage, "Invalid nullable argument", def.token);
    }
    const auto& value = storage(inner);
    const auto& outer = storage(id);
    if (outer.size_bytes() > max_transfer_bytes) {
        reject(Error::LimitExceeded, "Nullable exceeds a single managed transfer", def.token);
    }
    const auto& fields = state_->slot(id).fields;
    if (fields.size() != 2 || outer.field_offsets().size() != 2) {
        reject(Error::Unsupported, "Unrecognized nullable field count", def.token);
    }
    // Match the declaration and substitution, including the generic field
    // signature when T is itself Boolean. No offsets are taken from the host.
    const auto& rows = table.scope().image(*core).tables();
    const auto& flag = table.field(fields[0]);
    const auto& payload = table.field(fields[1]);
    const auto flag_token = flag.definition.token;
    const auto payload_token = payload.definition.token;
    const auto flag_sig = rows.blob(rows.column(flag_token, 2));
    const auto payload_sig = rows.blob(rows.column(payload_token, 2));
    if (flag.owner != id || flag.flags != 0x21 || flag.value != table.primitive(0x02) ||
        rows.string(rows.column(flag_token, 1)) != "hasValue" ||
        flag_sig.size != 2 || flag_sig.data[0] != 6 || flag_sig.data[1] != 2 ||
        payload.owner != id || payload.flags != 3 || payload.value != inner ||
        rows.string(rows.column(payload_token, 1)) != "value" ||
        payload_sig.size != 3 || payload_sig.data[0] != 6 ||
        payload_sig.data[1] != 0x13 || payload_sig.data[2] != 0) {
        reject(Error::Unsupported, "Unrecognized nullable field contract", def.token);
    }
    const auto flag_at = field_offset(fields[0]);
    const auto data_at = field_offset(fields[1]);
    const auto& roots = outer.reference_offsets();
    const auto& nested = value.reference_offsets();
    if (flag_at >= data_at || data_at > outer.size_bytes() ||
        value.size_bytes() > outer.size_bytes() - data_at ||
        data_at % value.alignment_bytes() != 0 || roots.size() != nested.size()) {
        reject(Error::Unsupported, "Invalid nullable payload layout", def.token);
    }
    for (std::size_t i = 0; i < roots.size(); ++i) {
        if (roots[i] != data_at + nested[i]) {
            reject(Error::Unsupported, "Invalid nullable reference layout", def.token);
        }
    }
    const NullableLayout result{inner, flag_at, data_at};
    state_->nullables.emplace(id, result);
    return result;
}

std::uint8_t LayoutTable::integer_element(TypeId type) {
    const auto element = state_->table.type(type).element;
    if (element) {
        return (element >= 2 && element <= 0x0b) || element == 0x18 || element == 0x19 ? element : 0;
    }
    // A nominal type whose descriptor uses an integral leaf can only be a
    // verified enum. Reuse the already closed field to preserve signedness.
    const auto& entry = state_->slot(type);
    if (entry.layout.kind() == StorageKind::Value || entry.layout.kind() == StorageKind::Reference) {
        return 0;
    }
    return state_->table.type(state_->table.field(entry.fields.front()).value).element;
}

std::uint32_t LayoutTable::inline_count(TypeId buffer, TypeId element) {
    const auto& entry = state_->slot(buffer);
    if (!entry.repeat || entry.stack_only || entry.fields.size() != 1 ||
        state_->table.field(entry.fields.front()).value != element ||
        entry.layout.field_offsets().size() != 1 || entry.layout.field_offsets().front() != 0) {
        reject(Error::Unsupported, "Expected exact inline array element", state_->table.type(buffer).definition.token);
    }
    return entry.repeat;
}

const StackLayout& LayoutTable::stack(TypeId type) {
    return state_->slot(type).view;
}

InstanceShape LayoutTable::instance_shape(TypeId type) {
    const auto& entry = state_->class_entry(type);
    const auto& fin = state_->finalizer_slot(type);
    const auto def = state_->table.type(type).definition;
    const auto flags = state_->table.scope().image(def.image).tables().column(def.token, 0);
    return {entry.layout, (flags & 0x80) != 0, fin.override_method};
}

std::uint32_t LayoutTable::instance_offset(FieldId field) {
    const auto& info = state_->table.field(field);
    if (info.flags & 0x10) {
        reject(Error::BadArgument, "Static field has no instance offset", info.definition.token);
    }
    if (state_->table.type(info.value).element == 0x0f || state_->table.is_value_type(info.owner)) {
        reject(Error::Unsupported, "Expected a non-pointer class field", info.definition.token);
    }
    const auto& entry = state_->class_entry(info.owner);
    const auto it = std::find(entry.fields.begin(), entry.fields.end(), field);
    if (it == entry.fields.end()) {
        reject(Error::BadImage, "Field outside inspected class", info.definition.token);
    }
    return entry.layout.field_offsets().at(static_cast<std::size_t>(it - entry.fields.begin()));
}

MethodId LayoutTable::finalizer_method(TypeId type) {
    const auto& info = state_->table.type(type);
    if (info.open_definition) {
        reject(Error::Unsupported, "Open type has no finalizer", info.definition.token);
    }
    if (info.element) {
        if (info.element == 0x1c || info.element == 0x0e) {
            return state_->finalizer_slot(type).override_method;
        }
        if ((info.element >= 0x02 && info.element <= 0x0d) || info.element == 0x18 ||
            info.element == 0x19 || info.element == 0x1b || info.element == 0x1d) {
            return 0;
        }
        reject(Error::Unsupported, "No finalizer identity for this element type", info.definition.token);
    }
    if (!info.definition.token) {
        reject(Error::Unsupported, "Nominal type required for finalizer lookup", 0);
    }
    const auto flags = state_->table.scope().image(info.definition.image).tables().column(info.definition.token, 0);
    if (flags & 0x20u) {
        reject(Error::Unsupported, "Interface has no finalizer", info.definition.token);
    }
    if (state_->table.is_value_type(type)) {
        return 0;
    }
    return state_->finalizer_slot(type).override_method;
}

const ManagedLayout& LayoutTable::object_data(TypeId type) {
    // A concrete subclass includes storage for abstract ancestors. Field
    // access and inherited-prefix construction may use those records, but
    // the allocator must never receive an abstract type, even on a cache hit.
    const auto def = state_->table.type(type).definition;
    if (def.token && (state_->table.scope().image(def.image).tables().column(def.token, 0) & 0x80)) {
        reject(Error::Unsupported, "Abstract type cannot be allocated", def.token);
    }
    const auto& fin = state_->finalizer_slot(type);
    if (fin.override_method) {
        reject(Error::Unsupported, "Finalizable object requires lifetime services",
               state_->table.method(fin.override_method).definition.token);
    }
    return state_->class_entry(type).layout;
}

FinalizableObjectLayout LayoutTable::finalizable_object_data(TypeId type) {
    const auto def = state_->table.type(type).definition;
    if (def.token && (state_->table.scope().image(def.image).tables().column(def.token, 0) & 0x80)) {
        reject(Error::Unsupported, "Abstract type cannot be allocated", def.token);
    }
    const auto& fin = state_->finalizer_slot(type);
    const auto& entry = state_->class_entry(type);
    return {entry.layout, fin.override_method};
}

std::uint32_t LayoutTable::resource_offset(FieldId field) {
    const auto& info = state_->table.field(field);
    if (!resource_word(state_->table, info)) {
        reject(Error::Unsupported, "Expected a private resource window slot", info.definition.token);
    }
    const auto& fin = state_->finalizer_slot(info.owner);
    if (fin.override_method) {
        reject(Error::Unsupported, "Finalizable object requires lifetime services",
               state_->table.method(fin.override_method).definition.token);
    }
    const auto& entry = state_->class_entry(info.owner);
    const auto it = std::find(entry.fields.begin(), entry.fields.end(), field);
    if (it == entry.fields.end()) {
        reject(Error::BadImage, "Resource field outside closed layout", info.definition.token);
    }
    return entry.layout.field_offsets().at(static_cast<std::size_t>(it - entry.fields.begin()));
}

std::uint32_t LayoutTable::field_offset(FieldId field) {
    return state_->field_offset(field, false);
}

std::uint32_t LayoutTable::finalizable_field_offset(FieldId field) {
    return state_->field_offset(field, true);
}

}  // namespace novaclr::types
