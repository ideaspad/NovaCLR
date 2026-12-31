#include "assignability.h"

#include "dispatch_map.h"
#include "relation_index.h"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

namespace novaclr::types {
namespace {

using Id = std::uint32_t;
using Table = InstantiationTable;
using Types = std::vector<TypeId>;
constexpr Id rid_mask = 0x00ffffff;
constexpr Id interface_bit = 0x20;
constexpr Id max_nodes = 4096;
constexpr Id max_depth = 128;
constexpr Id max_work = 65536;

[[noreturn]] void invalid(const char* what, Id token) {
    throw Failure{Error::BadImage, what, unknown_offset, unknown_offset, token};
}

Id type_token(Id coded) {
    constexpr Id tags[] = {0x02000000, 0x01000000, 0x1b000000};
    if ((coded & 3) == 3 || !(coded >> 2)) {
        invalid("Invalid TypeDefOrRef", coded);
    }
    return tags[coded & 3] | (coded >> 2);
}

Id flags(Table& table, Definition definition) {
    return table.scope().image(definition.image).tables().column(definition.token, 0);
}

bool core_definition(const Table& table, Definition def, std::string_view ns, std::string_view name) {
    const auto core = table.scope().core_library();
    return def.token && core && def.image == *core && def == table.scope().find_type(*core, ns, name);
}

bool nullable(Table& table, TypeId type) {
    const auto& instance = table.type(type);
    return instance.arguments.size() == 1 &&
           core_definition(table, instance.definition, "System", "Nullable`1");
}

bool inaccessible_to_object(const TypeInstance& instance) {
    return instance.element == 1 || instance.element == 0x0f || instance.element == 0x10 ||
           instance.element == 0x1b;
}

template<class Visitor>
bool any_method(Table& table, Definition type, Visitor visit) {
    const auto& image = table.scope().image(type.image);
    const auto& rows = image.tables();
    const auto end = (type.token & rid_mask) == rows.rows(2) ?
                     rows.rows(6) + 1 : rows.column(type.token + 1, 5);
    for (auto i = rows.column(type.token, 5); i < end; ++i) {
        if (visit(rows, 0x06000000u | i)) {
            return true;
        }
    }
    return false;
}

bool default_constructor(Table& table, TypeId id) {
    if (table.is_value_type(id)) {
        return true;
    }
    const auto def = table.type(id).definition;
    if (!def.token || (flags(table, def) & 0x80)) {
        return false;
    }
    return any_method(table, def, [](const metadata::CliTables& rows, Id token) {
        // Public instance .ctor with specialname and rtspecialname.
        if ((rows.column(token, 2) & 0x1c17) != 0x1806 ||
            rows.string(rows.column(token, 3)) != ".ctor") {
            return false;
        }
        const auto sig = rows.blob(rows.column(token, 4));
        return sig.size == 3 && sig.data[0] == 0x20 && sig.data[1] == 0 && sig.data[2] == 1;
    });
}

// The CLR permits vector casts between corresponding signed/unsigned
// integral storage kinds, including enum backing fields. This equivalence
// is local to array compatibility. Never use it for a generic identity,
// scalar assignment, field address or writable element address.
std::uint8_t reduced_element(Table& table, TypeId id) {
    auto element = table.type(id).element;
    if (!element && table.base_type(id) == table.core_type("Enum")) {
        const auto fields = table.instance_fields(id);
        if (fields.size() != 1 || (table.field(fields.front()).flags & 0x600) != 0x600) {
            invalid("Invalid enum storage", table.type(id).definition.token);
        }
        element = table.type(table.field(fields.front()).value).element;
    }
    if ((element >= 4 && element <= 11) || element == 0x18 || element == 0x19) {
        return static_cast<std::uint8_t>(element & 0xfeu);
    }
    return 0;
}

// A successful relation must terminate at an actual declaration. An active
// pair is not evidence. The memo is local to this request and this scope.
class Relations {
public:
    explicit Relations(Table& table) : table_(table) {}

    bool matches(TypeId from, TypeId to, bool boxed, Id depth = 0) {
        const auto& source = table_.type(from);
        const auto& target = table_.type(to);
        if (from == to) {
            return true;
        }
        if (inaccessible_to_object(source) || inaccessible_to_object(target)) {
            return false;
        }
        if (depth >= max_depth || ++work_ > max_work) {
            throw Failure{Error::LimitExceeded, "Assignment relation work limit"};
        }
        const auto item = states_.try_emplace({from, to, boxed}, State::Checking);
        if (!item.second) {
            return item.first->second == State::Yes;
        }
        const auto result = compare(from, to, boxed, depth + 1);
        item.first->second = result ? State::Yes : State::No;
        return result;
    }

    MethodId variant_slot(MethodId requested, TypeId implemented) {
        const auto& call = table_.method(requested);
        if ((call.flags & 0x10) || !(call.flags & 0x40) ||
            table_.type(implemented).definition != table_.type(call.owner).definition ||
            !(flags(table_, table_.type(implemented).definition) & interface_bit) ||
            !variant(implemented, call.owner, 0)) {
            return 0;
        }
        // Slot identity is the original MethodDef, never a name/shape
        // search across different interfaces. Keep the caller's signature
        // at the call site and prove each direction before sharing the ABI.
        const auto actual = call.arguments.empty()
            ? table_.declared_method(implemented, call.definition.token)
            : table_.bind_method_impl(implemented, call.definition.token, requested);
        const auto& slot = table_.method(actual);
        if (slot.parameters.size() != call.parameters.size() || !matches(slot.result, call.result, false)) {
            invalid("Unsafe variant interface return type", call.definition.token);
        }
        for (std::size_t i = 0; i < slot.parameters.size(); ++i) {
            if (!matches(call.parameters[i], slot.parameters[i], false)) {
                invalid("Unsafe variant interface parameter", call.definition.token);
            }
        }
        return actual;
    }

private:
    bool variant(TypeId from, TypeId to, Id depth) {
        const auto& actual = table_.type(from);
        const auto& target = table_.type(to);
        const auto def = actual.definition;
        if (!def.token || def != target.definition || actual.arguments.empty() ||
            actual.arguments.size() != target.arguments.size()) {
            return false;
        }
        if (!(flags(table_, def) & interface_bit) &&
            table_.base_type(from) != table_.core_type("MulticastDelegate")) {
            return false;
        }
        bool result = true;
        const auto& rows = table_.scope().image(def.image).tables();
        table_.relations(def.image).parameters.visit((def.token & rid_mask) << 1, [&](Id token) {
            if (!result) {
                return;
            }
            const auto number = rows.column(token, 0);
            const auto a = actual.arguments.at(number);
            const auto b = target.arguments.at(number);
            if (a == b) {
                return;
            }
            const auto variance = rows.column(token, 1) & 3u;
            if (!variance || variance == 3 || table_.is_value_type(a) || table_.is_value_type(b)) {
                result = false;
            } else {
                result = variance == 1 ? matches(a, b, false, depth) : matches(b, a, false, depth);
            }
        });
        return result;
    }

    bool array_target(TypeId to) {
        return table_.type(to).element == 0x1d || is_szarray_generic_interface(table_, to);
    }

    bool compare(TypeId from, TypeId to, bool boxed, Id depth) {
        const auto& source = table_.type(from);
        const auto& target = table_.type(to);
        if (table_.is_value_type(to) || (!boxed && table_.is_value_type(from))) {
            return false;
        }
        if (target.element == 0x1c) {
            return true;
        }
        if (source.element == 0x1d && array_target(to)) {
            const auto a = source.arguments.at(0);
            const auto b = target.arguments.at(0);
            if (a == b) {
                return true;
            }
            if (table_.is_value_type(a) || table_.is_value_type(b)) {
                const auto kind = reduced_element(table_, a);
                return kind && kind == reduced_element(table_, b);
            }
            return matches(a, b, false, depth);
        }
        if (target.element == 0x1d) {
            return false;
        }
        if (variant(from, to, depth)) {
            return true;
        }
        if (target.definition.token && (flags(table_, target.definition) & interface_bit)) {
            const auto interfaces = direct_interfaces(table_, from);
            if (std::find(interfaces.begin(), interfaces.end(), to) != interfaces.end()) {
                return true;
            }
            for (const auto other : interfaces) {
                if (matches(other, to, false, depth)) {
                    return true;
                }
            }
        }
        const auto base = table_.base_type(from);
        return base && matches(base, to, false, depth);
    }

    enum class State { Checking, Yes, No };
    Table& table_;
    Id work_ = 0;
    std::map<std::tuple<TypeId, TypeId, bool>, State> states_;
};

}  // namespace

std::vector<TypeId> direct_interfaces(Table& table, TypeId owner) {
    const auto def = table.type(owner).definition;
    Types result;
    if (!def.token) {
        return result;
    }
    const auto& rows = table.scope().image(def.image).tables();
    table.relations(def.image).interfaces.visit(def.token & rid_mask, [&](Id token) {
        if (result.size() >= max_nodes) {
            throw Failure{Error::LimitExceeded, "Interface count limit"};
        }
        const auto id = table.bind_type_in(owner, type_token(rows.column(token, 1)));
        const auto interface_def = table.type(id).definition;
        if (!interface_def.token || !(flags(table, interface_def) & interface_bit)) {
            invalid("InterfaceImpl target is not an interface", token);
        }
        result.push_back(id);
    });
    return result;
}

namespace {

std::vector<Id> core_attributes(const Table& table, Definition def, Id parent_tag,
                               std::string_view ns, std::string_view name) {
    std::vector<Id> result;
    if (!def.token) {
        return result;
    }
    const auto& scope = table.scope();
    const auto& image = scope.image(def.image);
    const auto& rows = image.tables();
    const auto parent = ((def.token & rid_mask) << 5) | parent_tag;
    const auto inspect = [&](Id token) {
        const auto coded = rows.column(token, 1);
        const bool direct = (coded & 7) == 2;
        const auto ctor = (direct ? 0x06000000u : 0x0a000000u) | (coded >> 3);
        Id owner = 0;
        if (direct) {
            owner = image.method(ctor).owner;
        } else {
            const auto member = rows.column(ctor, 0);
            if ((member & 7) > 1) {
                return;
            }
            owner = ((member & 7) ? 0x01000000u : 0x02000000u) | (member >> 3);
        }
        // Avoid resolving unrelated attributes from unloaded libraries.
        if (rows.string(rows.column(owner, 1)) != name || rows.string(rows.column(owner, 2)) != ns ||
            !core_definition(table, scope.type(def.image, owner), ns, name)) {
            return;
        }
        const auto method = scope.method(def.image, ctor);
        const auto target = scope.image(method.image).method(method.token);
        if (target.name != ".ctor" || (target.flags & 0x1810) != 0x1800) {
            invalid("Attribute requires an instance constructor", token);
        }
        result.push_back(token);
    };
    if (const auto* index = table.relations_if_present(def.image)) {
        index->attributes.visit(parent, inspect);
    } else {
        const Id count = rows.rows(12);
        for (Id row = 1; row <= count; ++row) {
            const Id token = 0x0c000000u | row;
            if (rows.column(token, 0) == parent) {
                inspect(token);
            }
        }
    }
    return result;
}

}  // namespace

std::vector<Id> core_type_attributes(const Table& table, TypeId type, std::string_view ns, std::string_view name) {
    return core_attributes(table, table.type(type).definition, 3, ns, name);
}

std::vector<Id> core_method_attributes(const Table& table, MethodId method, std::string_view ns, std::string_view name) {
    return core_attributes(table, table.method(method).definition, 0, ns, name);
}

std::vector<Id> core_field_attributes(const Table& table, FieldId field, std::string_view ns, std::string_view name) {
    return core_attributes(table, table.field(field).definition, 1, ns, name);
}

bool is_byref_like(const Table& table, TypeId type) {
    if (table.type(type).element == 0x16) return true;
    if (table.type(type).element) {
        return false;
    }
    const auto attrs = core_type_attributes(table, type, "System.Runtime.CompilerServices",
                                             "IsByRefLikeAttribute");
    if (attrs.empty()) {
        return false;
    }
    if (attrs.size() != 1 || !table.is_value_type(type)) {
        invalid("Invalid byref-like declaration", attrs.front());
    }
    const auto& rows = table.scope().image(table.type(type).definition.image).tables();
    const auto blob = rows.blob(rows.column(attrs.front(), 2));
    if (blob.size != 4 || blob.data[0] != 1 || blob.data[1] || blob.data[2] || blob.data[3]) {
        invalid("Invalid byref-like attribute", attrs.front());
    }
    return true;
}

std::uint8_t enum_underlying_element(const Table& table, TypeId id) {
    if (!id) {
        return 0;
    }
    const auto& info = table.type(id);
    if (info.element || !info.definition.token) {
        return 0;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core) {
        return 0;
    }
    const auto enum_def = scope.find_type(*core, "System", "Enum");
    if (info.definition == enum_def) {
        return 0;
    }
    const auto& rows = scope.image(info.definition.image).tables();
    if (rows.column(info.definition.token, 0) & interface_bit) {
        return 0;
    }
    const Id extends = rows.column(info.definition.token, 3);
    if (!extends || (extends & 3u) >= 2u) {
        return 0;
    }
    const Id base_token = ((extends & 1u) ? 0x01000000u : 0x02000000u) | (extends >> 2);
    if (scope.type(info.definition.image, base_token) != enum_def) {
        return 0;
    }
    const Id first = rows.column(info.definition.token, 4);
    const Id end = (info.definition.token & rid_mask) == rows.rows(2)
        ? rows.rows(4) + 1 : rows.column(info.definition.token + 1, 4);
    std::uint8_t found = 0;
    for (Id row = first; row < end; ++row) {
        const Id field_token = 0x04000000u | row;
        const Id field_flags = rows.column(field_token, 0);
        if (field_flags & 0x10u) {
            continue;
        }
        if (found || (field_flags & 0x140u) != 0) {
            return 0;
        }
        const auto sig = metadata::parse_signature(rows.blob(rows.column(field_token, 2)),
                                                   metadata::SignatureKind::Field);
        if (sig.kind != metadata::SignatureKind::Field || sig.return_type.pinned ||
            !sig.return_type.modifiers.empty() || !sig.return_type.children.empty()) {
            return 0;
        }
        const auto elem = sig.return_type.element;
        if (!((elem >= 0x02u && elem <= 0x0du) || elem == 0x18u || elem == 0x19u)) {
            return 0;
        }
        found = elem;
    }
    return found;
}

namespace {

bool is_finalize_signature_tree(const metadata::SignatureTree& sig) noexcept {
    return sig.calling_convention == 0x20 &&
           sig.generic_count == 0 &&
           sig.parameters.empty() &&
           sig.return_type.element == 0x01 &&
           sig.return_type.modifiers.empty() &&
           sig.return_type.children.empty();
}

Id method_impl_token(const metadata::CliTables& rows, Id coded, Id impl_row) {
    const Id rid = coded >> 1;
    const bool member_ref = (coded & 1u) != 0;
    const Id table_id = member_ref ? 10u : 6u;
    if (!rid || rid > rows.rows(table_id)) {
        invalid("Invalid MethodImpl method token", impl_row);
    }
    return (table_id << 24) | rid;
}

Definition core_primitive_def(const BindingScope& scope, Id core, std::uint8_t elem) {
    switch (elem) {
        case 0x02: return scope.find_type(core, "System", "Boolean");
        case 0x03: return scope.find_type(core, "System", "Char");
        case 0x04: return scope.find_type(core, "System", "SByte");
        case 0x05: return scope.find_type(core, "System", "Byte");
        case 0x06: return scope.find_type(core, "System", "Int16");
        case 0x07: return scope.find_type(core, "System", "UInt16");
        case 0x08: return scope.find_type(core, "System", "Int32");
        case 0x09: return scope.find_type(core, "System", "UInt32");
        case 0x0a: return scope.find_type(core, "System", "Int64");
        case 0x0b: return scope.find_type(core, "System", "UInt64");
        case 0x0c: return scope.find_type(core, "System", "Single");
        case 0x0d: return scope.find_type(core, "System", "Double");
        case 0x0e: return scope.find_type(core, "System", "String");
        case 0x16: return scope.find_type(core, "System", "TypedReference");
        case 0x18: return scope.find_type(core, "System", "IntPtr");
        case 0x19: return scope.find_type(core, "System", "UIntPtr");
        case 0x1c: return scope.find_type(core, "System", "Object");
        default: return {};
    }
}

struct ConstType {
    Definition definition{};
    std::uint8_t element = 0;
    Id var_index = 0;
    std::vector<ConstType> arguments;

    bool operator==(const ConstType& other) const noexcept {
        return definition == other.definition && element == other.element &&
               var_index == other.var_index && arguments == other.arguments;
    }
    bool operator!=(const ConstType& other) const noexcept { return !(*this == other); }
};

struct ConstMethod {
    ConstType owner;
    Definition definition{};

    bool operator==(const ConstMethod& other) const noexcept {
        return definition == other.definition && owner == other.owner;
    }
    bool operator!=(const ConstMethod& other) const noexcept { return !(*this == other); }
};

struct ConstFinalizerSlot {
    ConstMethod slot;
    ConstMethod override_method;
    bool implicit_hidden = false;
    std::vector<ConstMethod> lineage;
};

Id const_type_generic_arity(const Table& table, Definition def) {
    const Id owner_key = (def.token & rid_mask) << 1;
    Id count = 0;
    if (const auto* index = table.relations_if_present(def.image)) {
        index->parameters.visit(owner_key, [&](Id) { ++count; });
    } else {
        const auto& rows = table.scope().image(def.image).tables();
        const Id total = rows.rows(42);
        for (Id row = 1; row <= total; ++row) {
            if (rows.column(0x2a000000u | row, 2) == owner_key) {
                ++count;
            }
        }
    }
    return count;
}

ConstType const_type_from_id(const Table& table, TypeId id, Id depth = 0) {
    if (depth >= max_depth) {
        throw Failure{Error::LimitExceeded, "Type inspection depth limit"};
    }
    const auto& info = table.type(id);
    ConstType out;
    if (info.open_definition) {
        out.definition = info.definition;
        const Id arity = const_type_generic_arity(table, info.definition);
        out.arguments.reserve(arity);
        for (Id i = 0; i < arity; ++i) {
            ConstType var;
            var.element = 0x13u;
            var.var_index = i;
            out.arguments.push_back(std::move(var));
        }
        return out;
    }
    if (info.definition.token) {
        out.definition = info.definition;
    } else {
        out.element = info.element;
    }
    out.arguments.reserve(info.arguments.size());
    for (const TypeId arg : info.arguments) {
        out.arguments.push_back(const_type_from_id(table, arg, depth + 1));
    }
    return out;
}

ConstType const_type_from_sig(const BindingScope& scope, Id core, Id source_image,
                              const metadata::TypeSignature& sig,
                              const std::vector<ConstType>& owner_args,
                              Id token, Id depth = 0) {
    if (depth >= max_depth) {
        throw Failure{Error::LimitExceeded, "Type specification depth limit"};
    }
    if (sig.pinned || !sig.modifiers.empty()) {
        invalid("Unsupported modified type in finalizer resolution", token);
    }
    const auto elem = sig.element;
    if (elem == 0x13u) {
        if (sig.index >= owner_args.size()) {
            invalid("Unbound generic type parameter", token);
        }
        return owner_args[sig.index];
    }
    if (elem == 0x11u || elem == 0x12u || elem == 0x15u) {
        ConstType out;
        out.definition = scope.type(source_image, sig.token);
        out.arguments.reserve(sig.children.size());
        for (const auto& child : sig.children) {
            out.arguments.push_back(
                const_type_from_sig(scope, core, source_image, child, owner_args, token, depth + 1));
        }
        return out;
    }
    if (elem == 0x1du || elem == 0x0fu || elem == 0x10u) {
        if (sig.children.size() != 1) {
            invalid("Malformed structural type signature", token);
        }
        ConstType out;
        out.element = elem;
        out.arguments.push_back(
            const_type_from_sig(scope, core, source_image, sig.children[0], owner_args, token, depth + 1));
        return out;
    }
    if (elem == 0x01u) {
        ConstType out;
        out.element = 0x01u;
        return out;
    }
    const auto prim = core_primitive_def(scope, core, elem);
    if (prim.token) {
        ConstType out;
        out.definition = prim;
        return out;
    }
    invalid("Unsupported signature element in finalizer resolution", token);
}

Definition object_finalize_def(const BindingScope& scope, Id core) {
    const auto obj_def = scope.find_type(core, "System", "Object");
    const auto& image = scope.image(obj_def.image);
    const auto& rows = image.tables();
    const Id first = rows.column(obj_def.token, 5);
    const Id end = (obj_def.token & rid_mask) == rows.rows(2)
        ? rows.rows(6) + 1 : rows.column(obj_def.token + 1, 5);
    Definition found{};
    for (Id row = first; row < end; ++row) {
        const Id token = 0x06000000u | row;
        const auto info = image.method(token);
        if (info.name != "Finalize") {
            continue;
        }
        const auto sig = metadata::parse_signature(info.signature, metadata::SignatureKind::MethodDef);
        if (found.token || (info.flags & 0x2577u) != 0x0144u || !is_finalize_signature_tree(sig)) {
            invalid("Invalid System.Object::Finalize declaration", token);
        }
        found = {obj_def.image, token};
    }
    if (!found.token) {
        invalid("Missing System.Object::Finalize declaration", obj_def.token);
    }
    return found;
}

ConstMethod resolve_method_impl_member(const BindingScope& scope, Id core,
                                       const ConstType& current_owner,
                                       Id token, Id impl_row) {
    const Id source = current_owner.definition.image;
    const auto& image = scope.image(source);
    const auto& rows = image.tables();
    const Id table_id = token >> 24;
    if (table_id == 6u) {
        const Id owner_tok = image.method(token).owner;
        ConstType owner;
        if (owner_tok == current_owner.definition.token) {
            owner = current_owner;
        } else {
            owner.definition = {source, owner_tok};
        }
        return {std::move(owner), {source, token}};
    }
    if (table_id != 10u) {
        invalid("Invalid MethodImpl method token", impl_row);
    }
    const Id parent = rows.column(token, 0);
    const Id tag = parent & 7u;
    const Id rid = parent >> 3;
    ConstType owner;
    if (tag == 0u || tag == 1u) {
        if (!rid) {
            invalid("Invalid MemberRef parent token", impl_row);
        }
        const Id parent_tok = (tag == 1u ? 0x01000000u : 0x02000000u) | rid;
        const auto def = scope.type(source, parent_tok);
        if (def == current_owner.definition) {
            owner = current_owner;
        } else {
            owner.definition = def;
        }
    } else if (tag == 4u) {
        if (!rid || rid > rows.rows(27)) {
            invalid("Invalid MemberRef TypeSpec parent", impl_row);
        }
        const Id spec_tok = 0x1b000000u | rid;
        const auto spec = metadata::parse_signature(
            rows.blob(rows.column(spec_tok, 0)), metadata::SignatureKind::TypeSpec);
        owner = const_type_from_sig(scope, core, source, spec.return_type,
                                    current_owner.arguments, spec_tok);
        if (!owner.definition.token) {
            throw Failure{Error::Unsupported, "Structural type has no bound declaration",
                          unknown_offset, unknown_offset, impl_row};
        }
    } else {
        throw Failure{Error::Unsupported, "Unsupported MethodImpl MemberRef parent",
                      unknown_offset, unknown_offset, impl_row};
    }
    const Id resolved = scope.find_declaration(source, token, owner.definition, false);
    return {std::move(owner), {owner.definition.image, resolved}};
}

ConstFinalizerSlot resolve_finalizer_step(const Table& table, Id core,
                                          const ConstType& current,
                                          const ConstFinalizerSlot& parent) {
    const auto& scope = table.scope();
    const auto def = current.definition;
    const auto& image = scope.image(def.image);
    const auto& rows = image.tables();
    const bool is_abstract_type = (rows.column(def.token, 0) & 0x80u) != 0;

    ConstFinalizerSlot result = parent;
    const auto parent_method = scope.image(parent.slot.definition.image).method(parent.slot.definition.token);
    const bool parent_final = (parent_method.flags & 0x20u) != 0;

    const auto lineage_matches_name = [&](std::string_view name) {
        for (const auto& ancestor : parent.lineage) {
            if (scope.image(ancestor.definition.image).method(ancestor.definition.token).name == name) {
                return true;
            }
        }
        return false;
    };
    const auto in_lineage = [&](const ConstMethod& candidate) {
        return std::find(parent.lineage.begin(), parent.lineage.end(), candidate) != parent.lineage.end();
    };

    ConstMethod explicit_body;
    Id explicit_row = 0;
    const auto inspect_impl = [&](Id impl) {
        const Id decl_coded = rows.column(impl, 2);
        const Id decl_token = method_impl_token(rows, decl_coded, impl);
        const bool decl_ref = (decl_coded & 1u) != 0;
        const auto decl_blob = rows.blob(rows.column(decl_token, decl_ref ? 2 : 4));
        const auto decl_kind = decl_ref ? metadata::SignatureKind::MemberRef
                                        : metadata::SignatureKind::MethodDef;
        const auto decl_sig = metadata::parse_signature(decl_blob, decl_kind);
        if (decl_sig.kind == metadata::SignatureKind::Field) {
            invalid("MethodImpl declaration is a field", impl);
        }
        const auto decl_name = rows.string(rows.column(decl_token, decl_ref ? 1 : 3));
        if (!lineage_matches_name(decl_name) || !is_finalize_signature_tree(decl_sig)) {
            return;
        }
        const auto declared = resolve_method_impl_member(scope, core, current, decl_token, impl);
        if (!in_lineage(declared)) {
            return;
        }
        if (explicit_body.definition.token) {
            invalid("Duplicate finalizer MethodImpl override", impl);
        }
        if (parent_final) {
            invalid("Cannot override a final finalizer", impl);
        }
        const Id body_coded = rows.column(impl, 1);
        const Id body_token = method_impl_token(rows, body_coded, impl);
        const bool body_ref = (body_coded & 1u) != 0;
        const auto body_blob = rows.blob(rows.column(body_token, body_ref ? 2 : 4));
        const auto body_kind = body_ref ? metadata::SignatureKind::MemberRef
                                        : metadata::SignatureKind::MethodDef;
        const auto body_sig = metadata::parse_signature(body_blob, body_kind);
        if (body_sig.kind == metadata::SignatureKind::Field || !is_finalize_signature_tree(body_sig)) {
            invalid("Finalizer MethodImpl body signature mismatch", impl);
        }
        const auto body = resolve_method_impl_member(scope, core, current, body_token, impl);
        if (body.owner != current) {
            invalid("Finalizer MethodImpl body must belong to the declaring type", impl);
        }
        const auto body_info = scope.image(body.definition.image).method(body.definition.token);
        if (body_info.flags & 0x10u) {
            invalid("Finalizer MethodImpl body must be an instance method", impl);
        }
        if (!(body_info.flags & 0x40u)) {
            invalid("Finalizer MethodImpl body must be virtual", impl);
        }
        if (body_info.flags & 0x2000u) {
            invalid("Finalizer cannot be a PInvoke method", impl);
        }
        explicit_body = body;
        explicit_row = impl;
    };
    const Id impl_key = def.token & rid_mask;
    if (const auto* index = table.relations_if_present(def.image)) {
        index->implementations.visit(impl_key, inspect_impl);
    } else {
        const Id impl_count = rows.rows(25);
        for (Id row = 1; row <= impl_count; ++row) {
            const Id impl = 0x19000000u | row;
            if (rows.column(impl, 0) == impl_key) {
                inspect_impl(impl);
            }
        }
    }

    const Id first = rows.column(def.token, 5);
    const Id end = (def.token & rid_mask) == rows.rows(2)
        ? rows.rows(6) + 1 : rows.column(def.token + 1, 5);
    ConstMethod implicit_reuse;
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
        ConstMethod candidate{current, {def.image, method_token}};
        if (info.flags & 0x100u) {
            if (candidate != explicit_body) {
                if (declared_newslot_finalize || implicit_reuse.definition.token) {
                    invalid("Duplicate Finalize method declaration", method_token);
                }
                declared_newslot_finalize = true;
            }
            continue;
        }
        if (implicit_reuse.definition.token || declared_newslot_finalize) {
            invalid("Duplicate Finalize method declaration", method_token);
        }
        implicit_reuse = std::move(candidate);
    }

    if (declared_newslot_finalize) {
        result.implicit_hidden = true;
    }

    if (explicit_body.definition.token) {
        if (implicit_reuse.definition.token && implicit_reuse != explicit_body && !parent.implicit_hidden) {
            invalid("Conflicting implicit and explicit finalizer overrides", explicit_row);
        }
        result.slot = explicit_body;
        result.override_method = explicit_body;
        result.lineage.push_back(explicit_body);
    } else if (implicit_reuse.definition.token && !parent.implicit_hidden) {
        const auto imp_info = scope.image(implicit_reuse.definition.image).method(implicit_reuse.definition.token);
        const Id access = imp_info.flags & 0x07u;
        if (access == 0u || access == 1u) {
            invalid("Inaccessible implicit finalizer override", implicit_reuse.definition.token);
        }
        if (imp_info.flags & 0x2000u) {
            invalid("Finalizer cannot be a PInvoke method", implicit_reuse.definition.token);
        }
        if (parent_final) {
            invalid("Cannot override a final finalizer", implicit_reuse.definition.token);
        }
        result.slot = implicit_reuse;
        result.override_method = implicit_reuse;
        result.lineage.push_back(implicit_reuse);
    }

    const auto slot_info = scope.image(result.slot.definition.image).method(result.slot.definition.token);
    if (!is_abstract_type && (slot_info.flags & 0x400u)) {
        invalid("Concrete class has an abstract finalizer", result.slot.definition.token);
    }
    return result;
}

bool is_finalizable_class_candidate(const Table& table, Id core, TypeId id) {
    if (!id) {
        return false;
    }
    const auto& info = table.type(id);
    if (info.element && info.element != 0x1c && info.element != 0x0e) {
        return false;
    }
    if (!info.definition.token) {
        return false;
    }
    const auto& rows = table.scope().image(info.definition.image).tables();
    const Id type_flags = rows.column(info.definition.token, 0);
    if (type_flags & interface_bit) {
        return false;
    }
    if (table.is_value_type(id)) {
        return false;
    }
    if (type_flags & 0x1000u) {
        throw Failure{Error::Unsupported, "Imported class finalizer layout",
                      unknown_offset, unknown_offset, info.definition.token};
    }
    const auto obj_def = table.scope().find_type(core, "System", "Object");
    if (info.definition != obj_def && !rows.column(info.definition.token, 3) &&
        (info.definition.token & rid_mask) == 1u &&
        rows.string(rows.column(info.definition.token, 1)) == "<Module>") {
        return false;
    }
    return true;
}

ConstFinalizerSlot resolve_finalizer_chain(const Table& table, Id core, TypeId id) {
    const auto& scope = table.scope();
    const auto obj_def = scope.find_type(core, "System", "Object");
    const auto obj_fin_def = object_finalize_def(scope, core);

    std::vector<ConstType> chain;
    std::set<std::pair<Id, Id>> seen;
    ConstType current = const_type_from_id(table, id);
    for (;;) {
        if (!seen.emplace(current.definition.image, current.definition.token).second) {
            invalid("Cyclic class hierarchy in finalizer lookup", current.definition.token);
        }
        if (chain.size() >= max_depth) {
            throw Failure{Error::LimitExceeded, "Finalizer inheritance depth limit",
                          unknown_offset, unknown_offset, current.definition.token};
        }
        chain.push_back(current);
        if (current.definition == obj_def) {
            break;
        }
        const auto& rows = scope.image(current.definition.image).tables();
        const Id extends = rows.column(current.definition.token, 3);
        if (!extends || (extends & 3u) == 3u || !(extends >> 2)) {
            invalid("Invalid base type in finalizer lookup", current.definition.token);
        }
        ConstType parent;
        if ((extends & 3u) == 2u) {
            const Id spec_tok = 0x1b000000u | (extends >> 2);
            if ((extends >> 2) > rows.rows(27)) {
                invalid("Invalid base TypeSpec in finalizer lookup", current.definition.token);
            }
            const auto spec = metadata::parse_signature(
                rows.blob(rows.column(spec_tok, 0)), metadata::SignatureKind::TypeSpec);
            if (spec.return_type.element != 0x15u || spec.return_type.generic_kind != 0x12u ||
                !spec.return_type.modifiers.empty()) {
                invalid("Invalid base type specification", current.definition.token);
            }
            parent = const_type_from_sig(scope, core, current.definition.image,
                                         spec.return_type, current.arguments, spec_tok);
        } else {
            const Id base_tok = ((extends & 1u) ? 0x01000000u : 0x02000000u) | (extends >> 2);
            parent.definition = scope.type(current.definition.image, base_tok);
        }
        const Id parent_flags = scope.image(parent.definition.image).tables().column(parent.definition.token, 0);
        if ((parent_flags & 0x120u) != 0) {
            invalid("Invalid inherited type or sealed parent", current.definition.token);
        }
        current = std::move(parent);
    }

    ConstMethod obj_fin{chain.back(), obj_fin_def};
    ConstFinalizerSlot slot{obj_fin, {}, false, {obj_fin}};
    for (std::size_t i = chain.size() - 1; i > 0; --i) {
        slot = resolve_finalizer_step(table, core, chain[i - 1], slot);
    }
    return slot;
}

}  // namespace

bool has_finalizer_override(const Table& table, TypeId type) {
    const auto core = table.scope().core_library();
    if (!core || !is_finalizable_class_candidate(table, *core, type)) {
        return false;
    }
    return resolve_finalizer_chain(table, *core, type).override_method.definition.token != 0;
}

bool is_finalizer_method(const Table& table, MethodId method) {
    if (!method) {
        return false;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core) {
        return false;
    }
    const auto& info = table.method(method);
    if ((info.flags & 0x10u) || !(info.flags & 0x40u) ||
        !info.arguments.empty() || !info.parameters.empty() || !info.definition.token) {
        return false;
    }
    if (table.type(info.result).element != 0x01u) {
        return false;
    }
    const auto obj_fin = object_finalize_def(scope, *core);
    if (info.definition == obj_fin) {
        return true;
    }
    if (!is_finalizable_class_candidate(table, *core, info.owner)) {
        return false;
    }
    const auto slot = resolve_finalizer_chain(table, *core, info.owner);
    const ConstMethod self{const_type_from_id(table, info.owner), info.definition};
    return std::find(slot.lineage.begin(), slot.lineage.end(), self) != slot.lineage.end();
}

bool is_szarray_generic_interface(const Table& table, TypeId type) {
    if (!type) {
        return false;
    }
    const auto& target = table.type(type);
    if (target.open_definition || target.element || target.arguments.size() != 1 || !target.definition.token) {
        return false;
    }
    for (const auto name : {"IList`1", "ICollection`1", "IEnumerable`1",
                            "IReadOnlyList`1", "IReadOnlyCollection`1"}) {
        if (core_definition(table, target.definition, "System.Collections.Generic", name)) {
            return true;
        }
    }
    return false;
}

bool compatible(Table& table, TypeId actual, TypeId expected) {
    return Relations(table).matches(actual, expected, false);
}

TypeId common_reference(Table& table, TypeId left, TypeId right) {
    if (!left || !right || !table.scope().core_library()) {
        return 0;
    }
    const auto root = table.primitive(0x1c);
    const auto ancestors = [&](TypeId start) {
        Types path;
        std::set<TypeId> visited;
        for (auto current = start; current; current = table.base_type(current)) {
            const auto& item = table.type(current);
            if (path.size() >= max_depth) {
                throw Failure{Error::LimitExceeded, "Common base type depth limit"};
            }
            if (!visited.insert(current).second) {
                invalid("Cycle in common base type chain", item.definition.token);
            }
            // The verifier requests a class join. Arbitrary interfaces do
            // not form a tree. Never choose one by metadata or allocation
            // order, and never turn a boxed value into a class declaration.
            if (item.open_definition || inaccessible_to_object(item) ||
                (!item.definition.token && item.element != 0x1d) || table.is_value_type(current) ||
                (item.definition.token && (flags(table, item.definition) & interface_bit))) {
                return Types{};
            }
            path.push_back(current);
            if (current == root) {
                return path;
            }
        }
        return Types{};
    };
    auto a = ancestors(left);
    auto b = ancestors(right);
    TypeId common = 0;
    while (!a.empty() && !b.empty() && a.back() == b.back()) {
        common = a.back();
        a.pop_back();
        b.pop_back();
    }
    return common;
}

MethodId variant_interface_slot(Table& table, MethodId requested, TypeId implemented) {
    return Relations(table).variant_slot(requested, implemented);
}

bool constrained_receiver(Table& table, TypeId actual, TypeId declaration) {
    return !inaccessible_to_object(table.type(actual)) &&
           Relations(table).matches(actual, declaration, true);
}

bool can_cast(Table& table, TypeId actual, TypeId expected) {
    if (inaccessible_to_object(table.type(actual)) || is_byref_like(table, actual)) {
        return false;
    }
    if (nullable(table, expected) && table.type(expected).arguments.front() == actual) {
        return true;
    }
    return Relations(table).matches(actual, expected, true);
}

namespace {

// Inheritance and bare parameter bounds cannot cycle. Constructed bounds
// such as I<C> where C implements I<C> are handled as one pending group.
class Acyclic {
public:
    void add(Id from, Id to) { edges_[from].push_back(to); }

    void verify() {
        for (const auto& pair : edges_) {
            visit(pair.first, 0);
        }
    }

private:
    void visit(Id node, Id depth) {
        if (depth >= max_depth) {
            throw Failure{Error::LimitExceeded, "Type dependency depth limit"};
        }
        const auto edges = edges_.find(node);
        if (edges == edges_.end()) {
            return;
        }
        const auto result = finished_.emplace(node, false);
        if (!result.second) {
            if (!result.first->second) {
                throw Failure{Error::BadImage, "Circular inheritance or type parameter bound"};
            }
            return;
        }
        for (const auto target : edges->second) {
            visit(target, depth + 1);
        }
        result.first->second = true;
    }

    std::map<Id, Types> edges_;
    std::map<Id, bool> finished_;
};

class ConstraintGroup {
public:
    explicit ConstraintGroup(Table& table) : table_(table), relations_(table) {}

    void include(TypeId type) {
        if (seen_.insert(type).second) {
            if (seen_.size() > max_nodes) {
                throw Failure{Error::LimitExceeded, "Generic constraint group limit"};
            }
            pending_.push_back(type);
        }
    }

    void method(MethodId id) {
        const auto& item = table_.method(id);
        include(item.owner);
        include(item.result);
        for (const auto arg : item.parameters) {
            include(arg);
        }
        validate_arguments(item.definition, item.owner, id, item.arguments);
    }

    void finish() {
        for (std::size_t i = 0; i < pending_.size(); ++i) {
            const auto id = pending_[i];
            const auto& item = table_.type(id);
            if (item.element) {
                for (const auto arg : item.arguments) {
                    if (item.element == 0x1d && is_byref_like(table_, arg)) {
                        invalid("Array cannot contain a byref-like value", table_.type(arg).definition.token);
                    }
                    include(arg);
                }
                // Primitive leaves get their identity from the authenticated
                // package. Inspect interfaces when required by a bound.
                continue;
            }
            const auto parent = table_.base_type(id);
            if (parent) {
                const auto parent_def = table_.type(parent).definition;
                if (!parent_def.token || (flags(table_, parent_def) & 0x120) ||
                    (flags(table_, item.definition) & interface_bit)) {
                    invalid("Invalid base type", item.definition.token);
                }
                inherit(id, parent);
            }
            for (const auto interface_id : direct_interfaces(table_, id)) {
                inherit(id, interface_id);
            }
            expansion_.record(table_, id);
            validate_arguments(item.definition, id, 0, item.arguments);
        }
        inheritance_.verify();
    }

private:
    void charge() {
        if (++work_ > max_work) {
            throw Failure{Error::LimitExceeded, "Generic dependency work limit"};
        }
    }

    void inherit(TypeId id, TypeId parent) {
        charge();
        inheritance_.add(id, parent);
        include(parent);
    }

    // A generic interface bound proves a nominal edge. For user-supplied
    // implementations also prove the static slots, including inherited ones,
    // before admitting the group. Do not recursively start a fresh proof.
    void check_witnesses(TypeId actual, TypeId bound) {
        Types pending{bound};
        while (!pending.empty()) {
            const auto owner = pending.back();
            pending.pop_back();
            charge();
            if (!witnesses_.emplace(actual, owner).second) {
                continue;
            }
            const auto def = table_.type(owner).definition;
            any_method(table_, def, [&](const metadata::CliTables& rows, Id token) {
                charge();
                const auto member = rows.column(token, 2);
                if ((member & 0x410) == 0x410 && !(member & 0x40)) {
                    invalid("Abstract static slot must be virtual", token);
                }
                if ((member & 0x50) != 0x50) {
                    return false;
                }
                const auto signature = metadata::parse_signature(rows.blob(rows.column(token, 4)),
                                                                  metadata::SignatureKind::MethodDef);
                if (signature.generic_count) {
                    verify_static_witness(table_, owner, token, actual, dispatch_work_);
                    return false;
                }
                const auto slot = table_.declared_method(owner, token);
                const auto body = resolve_static_slot(table_, slot, actual, dispatch_work_);
                method(body);
                return false;
            });
            for (const auto ancestor : direct_interfaces(table_, owner)) {
                charge();
                pending.push_back(ancestor);
            }
        }
    }

    void validate_arguments(Definition def, TypeId owner, MethodId method_id, const Types& arguments) {
        if (arguments.empty()) {
            return;
        }
        const auto& rows = table_.scope().image(def.image).tables();
        const auto& index = table_.relations(def.image);
        const auto key = ((def.token & rid_mask) << 1) | (method_id ? 1u : 0u);
        Acyclic bare;
        index.parameters.visit(key, [&](Id param) {
            charge();
            const auto n = rows.column(param, 0);
            const auto attr = rows.column(param, 1);
            const auto actual = arguments.at(n);
            include(actual);
            if ((attr & ~0x3fu) || (attr & 3) == 3 || (attr & 12) == 12 ||
                ((attr & 3) && (method_id || (!(flags(table_, def) & interface_bit) &&
                 table_.base_type(owner) != table_.core_type("MulticastDelegate"))))) {
                throw Failure{Error::BadImage, "Invalid generic parameter flags",
                              unknown_offset, unknown_offset, param, 0, def.image};
            }
            if (inaccessible_to_object(table_.type(actual)) ||
                (!(attr & 32) && is_byref_like(table_, actual)) ||
                ((attr & 4) && table_.is_value_type(actual)) ||
                ((attr & 8) && (!table_.is_value_type(actual) || nullable(table_, actual))) ||
                ((attr & 16) && !default_constructor(table_, actual))) {
                throw Failure{Error::BadImage, "Generic argument violates special constraints",
                              unknown_offset, unknown_offset, param, 0, def.image};
            }
            index.constraints.visit(param & rid_mask, [&](Id constraint) {
                charge();
                const auto token = type_token(rows.column(constraint, 1));
                TypeId expected = 0;
                if ((token >> 24) == 27) {
                    const auto bound = metadata::parse_signature(rows.blob(rows.column(token, 0)),
                                                                 metadata::SignatureKind::TypeSpec);
                    if (!bound.return_type.modifiers.empty()) {
                        if (!table_.unmanaged_constraint(def.image, attr, bound.return_type)) {
                            throw Failure{Error::Unsupported, "Unsupported generic constraint modifier",
                                          rows.file_offset(token), unknown_offset, token, 0, def.image};
                        }
                        expected = table_.core_type("ValueType");
                    } else if (bound.return_type.element == (method_id ? 0x1e : 0x13)) {
                        bare.add(n, bound.return_type.index);
                    }
                }
                if (!expected) {
                    expected = method_id ? table_.bind_type(method_id, token) : table_.bind_type_in(owner, token);
                }
                include(expected);
                if (!relations_.matches(actual, expected, true)) {
                    throw Failure{Error::BadImage, "Generic argument violates type constraint",
                                  unknown_offset, unknown_offset, constraint, 0, def.image};
                }
                const auto interface_def = table_.type(expected).definition;
                const auto argument_def = table_.type(actual).definition;
                if (interface_def.token && (flags(table_, interface_def) & interface_bit) &&
                    (!argument_def.token || !table_.scope().is_framework(argument_def.image))) {
                    check_witnesses(actual, expected);
                }
            });
        });
        bare.verify();
    }

    Table& table_;
    Relations relations_;
    std::set<TypeId> seen_;
    Types pending_;
    Acyclic inheritance_;
    GenericDependencies expansion_;
    std::set<std::pair<TypeId, TypeId>> witnesses_;
    Id dispatch_work_ = max_work;
    Id work_ = 0;
};

}  // namespace

void validate_constraints(Table& table, TypeId type) {
    ConstraintGroup group(table);
    group.include(type);
    group.finish();
}

void validate_method_constraints(Table& table, MethodId method) {
    ConstraintGroup group(table);
    group.method(method);
    group.finish();
}

}  // namespace novaclr::types
