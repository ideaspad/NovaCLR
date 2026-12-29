// Closed application owners have an independent scope per construction.
// The source verifier sees the original TypeDef, MethodDef, and local closed
// FieldDef key. Only the checked class and its members enter the caller plan.
namespace {

// Field keys for constructed classes and their iterators pack a TypeSpec
// and FieldDef RID. Value-layout witnesses use AssemblyRef and FieldDef.
constexpr uint32_t constructed_field_tag = 0xce000000u;
static_assert(constructed_field_tag != imported_static_value::field_tag);
static_assert((constructed_field_tag & 0xf8000000u) != multi_instance_tag);

std::vector<metadata::TypeNode> instance_argument_nodes(const Module& source, const std::vector<Type>& arguments) {
    std::vector<metadata::TypeNode> nodes;
    for (auto argument : arguments) nodes.push_back(generic_argument_node(source, argument));
    return nodes;
}

bool same_instantiation(const Module& source, const std::vector<metadata::TypeNode>& nodes,
                        const std::vector<Type>& types) {
    if (nodes.size() != types.size()) return false;
    for (size_t index = 0; index < nodes.size(); ++index) {
        if (generic_argument_type(source, nodes[index]) != types[index]) return false;
    }
    return true;
}

// A direct method address does not require a virtual slot. The declaring
// TypeSpec and the method arguments are still checked at every call or replay.
bool public_generic_instance(const Method& method, bool sealed, bool abstract_owner = false) {
    const auto flags = method.flags & ~0x80u;
    return method.calling_convention == 0x30 && method.name != ".ctor" && method.name != ".cctor" &&
           (flags == 6 || (!sealed && (flags == 0x146u || (abstract_owner && flags == 0x546u))));
}

bool imported_constructor(const Module& module, const Method& method) {
    const auto flags = method.flags & ~0x80u;
    if (!method.il_size || method.name != ".ctor" || method.calling_convention != 0x20 ||
        method.has_sections || (method.impl_flags & 0x27u)) return false;
    Shape signature(module, {method.signature_offset, method.signature_size});
    if (!module.classes.at(module.owners.at(method.token)).sealed) {
        // A protected constructor is usable only through a direct base call.
        // Keep the class variable open while checking the exact declaration.
        if ((flags != 0x1806u && flags != 0x1804u && flags != 0x1805u) || method.parameter_count > 8 ||
            !signature.take({0x20, static_cast<uint8_t>(method.parameter_count), 1})) return false;
        if (method.parameter_count == 1 && signature.end({0x1d, 0x13, 0})) return true;
        for (uint32_t i = 0; i < method.parameter_count; ++i) {
            if (!signature.take({0x13, 0}) && !signature.take({0x13, 1}) &&
                !signature.take({8}) && !signature.take({14})) return false;
        }
        return signature.end();
    }
    if (flags != 0x1806u || method.parameter_count > 2 ||
        !signature.take({0x20, static_cast<uint8_t>(method.parameter_count), 1})) return false;
    if (method.parameter_count == 1 && signature.end({0x1d, 0x13, 0})) return true;
    for (uint32_t i = 0; i < method.parameter_count; ++i) {
        if (!signature.take({0x13, 0}) && !signature.take({0x13, 1}) &&
            !signature.take({8}) && !signature.take({14})) return false;
    }
    return signature.end();
}

}  // namespace

Type imported_instance_receiver(const Module& module, uint32_t owner, const std::vector<Type>& types) {
    const auto found = module.classes.find(owner);
    if (found == module.classes.end()) return {};
    if (const auto* nested = ImportedNested::lookup(module, owner, types)) return nested->receiver;
    const auto& info = found->second;
    if (types.size() == 2) {
        // A source-local receiver never escapes its verifier. Use the same
        // ordered codes as the caller, but the source's own TypeDef RID.
        const auto code = imported_pair_code(types);
        const auto rid = owner & rid_mask;
        if (!code || !rid || rid > imported_member_mask || (owner >> 24) != 2 ||
            !info.generic || !info.extends_object || info.is_interface || info.abstract ||
            (info.attributes & 0x103fu) != 1) return {};
        return {Kind::Object, imported_instance_tag | (rid << 12) | code};
    }
    if (types.size() != 1) return {};
    const auto argument = types.front();
    if (info.sealed) return closed_instance_type(module, owner, argument);
    if (!info.generic || !info.extends_object || info.is_interface ||
        (info.attributes & 0x103fu) != 1 ||
        (argument != Type{Kind::I32} && argument != Type{Kind::String})) return {};
    const auto payload = closed_leaf(module, owner, generic_argument_node(module, argument));
    return payload ? Type{Kind::Object, closed_tag | payload} : Type{};
}

// Only verified caller and source MethodDefs with identical open signatures
// reach this reader. Keep class (!0) and method (!!n) substitutions separate.
bool imported_instance_signature(const Module& module, const Method& method, const std::vector<Type>& types,
                                 Signature& result, const std::vector<Type>& method_arguments) {
    if (types.size() != 1 && !imported_pair_code(types)) return false;
    const auto argument = types.size() == 1 ? types.front() : Type{};
    const bool generic = !method_arguments.empty();
    const bool derived = generic && derived_type(module, module.owners.at(method.token), types) != Type{};
    // Verify cleanup clauses in the physical image before projection.
    if (method.has_sections && (generic || argument != Type{Kind::I32} || method.name == ".ctor" ||
        !module.classes.at(module.owners.at(method.token)).sealed)) return false;
    const bool base_ctor = !generic && method.name == ".ctor" &&
        !module.classes.at(module.owners.at(method.token)).sealed;
    const bool abstract_method = generic && (method.flags & 0x400u) != 0;
    if (generic) {
        const auto flags = method.flags & ~0x80u;
        const auto& owner_info = module.classes.at(module.owners.at(method.token));
        const bool sealed = owner_info.sealed;
        const bool same_owner = sealed && method_arguments.size() == 1 && method_arguments.front() == argument;
        const bool single_object = method_arguments.size() == 1 && method_arguments.front() == Type{Kind::Object};
        // The class and method closures have independent identities. Public
        // nonvirtual methods use the same ordered argument code as virtuals.
        // A private helper remains confined to its verified sealed owner.
        const bool ordinary = public_generic_instance(method, sealed, owner_info.abstract) ||
                              (sealed && flags == 1 && method_arguments.size() == 1);
        if ((!same_owner && !single_object && !method_argument_code(method_arguments)) ||
            method.calling_convention != 0x30 || method.name == ".ctor" || method.name == ".cctor" ||
            (derived ? (flags & ~0x120u) != 0x46u : !ordinary) ||
            (abstract_method && (method.rva || method.il_size)) ||
            method.parameter_count > (sealed && !derived ? 3u : 8u)) return false;
    } else {
        if (method.name == ".ctor") {
            if (!imported_constructor(module, method)) return false;
        } else {
            const auto access = method.flags & ~0x880u;
            if (access != 6 && access != 1) return false;
        }
        if (method.calling_convention != 0x20) return false;
        if (argument == Type{Kind::I32} && method.name != ".ctor" && method.name != ".cctor" &&
            module.classes.at(module.owners.at(method.token)).sealed && method.il_size &&
            !(method.impl_flags & 0x27u) && imported_list_instance(module, method.token, argument, result))
            return result.parameters.size() == method.parameter_count;
        if (!base_ctor && method.parameter_count > 2) return false;
    }
    if ((!abstract_method && !method.il_size) || (method.impl_flags & 0x27u)) return false;
    Shape shape(module, {method.signature_offset, method.signature_size});
    if (generic ? !shape.take({0x30, static_cast<uint8_t>(method_arguments.size())})
                : !shape.take({0x20})) return false;
    if (!shape.take({static_cast<uint8_t>(method.parameter_count)})) return false;
    // A pair owner can implement I<string,!0> and I<int,!1>. The
    // literal is part of the original scalar slot just like a projected !n.
    const bool fixed_scalar = generic && types.size() == 2 &&
        !module.classes.at(module.owners.at(method.token)).sealed;
    // On a unary owner a generic method can mix literal I4 or String
    // with !0 and !!n. Only a literal tag admits the corresponding slot.
    const bool ordinary_scalar = !generic || types.size() == 1;
    const auto slot = [&]() -> Type {
        const bool vector = shape.take({0x1d});
        Type type{};
        if (shape.take({0x13, 0})) type = types.front();
        else if (types.size() == 2 && shape.take({0x13, 1})) type = types[1];
        else if (generic && shape.take({0x1e})) {
            for (uint8_t i = 0; i < method_arguments.size(); ++i) {
                if (!shape.take({i})) continue;
                type = method_arguments[i];
                break;
            }
        }
        else if ((base_ctor || derived || (fixed_scalar && !vector)) && shape.take({8})) type = {Kind::I32};
        else if ((base_ctor || derived || (fixed_scalar && !vector)) && shape.take({14})) type = {Kind::String};
        else if (fixed_scalar && !vector && shape.take({0x1c})) type = {Kind::Object};
        // Ordinary methods on a closed class can mix !0 with a fixed
        // scalar. Read each slot from the definition, independently of
        // which concrete type substitutes for the class parameter.
        else if (ordinary_scalar && !base_ctor && !vector && shape.take({0x08})) type = {Kind::I32};
        else if (ordinary_scalar && !base_ctor && !vector && shape.take({0x0e})) type = {Kind::String};
        else if (!base_ctor && !vector && shape.take({0x1c})) type = {Kind::Object};
        return vector ? imported_vector(type) : type;
    };
    Signature decoded{};
    decoded.instance = true;
    if (generic && (method.flags & 0x40u) && shape.take({0x1c})) {
        decoded.result = {Kind::Object};
    } else if (!shape.take({1})) {
        decoded.result = slot();
        if (decoded.result == Type{}) return false;
    }
    for (uint32_t i = 0; i < method.parameter_count; ++i) {
        const auto parameter = slot();
        if (parameter == Type{}) return false;
        decoded.parameters.push_back(parameter);
    }
    if (!shape.end()) return false;
    result = std::move(decoded);
    return true;
}

namespace {

uint32_t import_constructor(const Module& module, uint32_t owner, const std::vector<Type>& types,
                            size_t& budget) {
    const auto& info = module.classes.at(owner);
    if (!info.generic || !info.extends_object || info.is_interface || (info.abstract && info.sealed) ||
        info.initializer || info.enclosing || info.delegate || !info.interfaces.empty() ||
        (info.attributes & 0x103fu) != 1) return 0;
    const auto& tables = module.tables;
    charge_members(budget, 0, tables.count(15));
    charge_members(budget, 0, tables.count(16));
    for (uint32_t row = 1; row <= tables.count(15); ++row)
        if (tables.get(15, row, 2) == (owner & rid_mask)) return 0;
    for (uint32_t row = 1; row <= tables.count(16); ++row)
        if (module.owners.at(0x04000000u | tables.get(16, row, 1)) == owner) return 0;
    if (!info.sealed) {
        // prepare() binds the entire instance layout in the declaring image
        // before any object is allocated. Explicit slot mappings are separate.
        charge_members(budget, 0, tables.count(25));
        for (uint32_t row = 1; row <= tables.count(25); ++row)
            if (tables.get(25, row, 0) == (owner & rid_mask)) return 0;
    }
    const auto first = tables.get(2, owner & rid_mask, 5);
    const auto end = end_row(module, owner, 6);
    charge_members(budget, first, end);
    uint32_t constructor = 0;
    bool callable = info.sealed;
    for (auto row = first; row < end; ++row) {
        const auto& method = module.image.methods.at(row - 1);
        if (method.name == "Finalize" && (method.flags & 0x40u)) return 0;
        if (public_generic_instance(method, info.sealed, info.abstract)) callable = true;
        if (!callable && (method.flags & ~0x880u) == 6 && method.name != ".ctor" && method.name != ".cctor") {
            Signature signature{};
            callable = imported_instance_signature(module, method, types, signature);
        }
        if (!constructor && imported_constructor(module, method)) constructor = method.token;
    }
    return callable ? constructor : 0;
}

uint32_t imported_member_id(uint32_t tag, uint32_t spec, uint32_t member) {
    const auto row = member & rid_mask;
    if (!spec || spec > imported_member_mask || !row || row > imported_member_mask)
        invalid("imported constructed member RID limit", 7);
    return tag | (spec << 12) | row;
}

}  // namespace

void InstanceImports::project_instances() {
    const auto& tables = module_.tables;
    // Two equivalent TypeSpecs may occur in one caller. Use the first RID
    // independent of method discovery order or which entry owns a static root.
    const auto last = std::min(tables.count(27), imported_member_mask);
    for (uint32_t row = 1; row <= last; ++row) {
        Shape shape(module_, tables.blob(tables.get(27, row, 0)));
        if (!shape.take({0x15})) continue;
        const auto spec = imported_instance(shape);
        if (!spec.key || !shape.end()) continue;
        project_instance(spec, row, false);
    }
}

// An inferred projection can use a local TypeSpec as its stable scope.
// Never register that row as a caller MemberRef to the imported class.
void InstanceImports::project_instance(const ImportedInstance& spec, uint32_t row, bool inferred) {
    const auto found = templates_.find(spec.owner);
    if (found == templates_.end()) return;
    if (instances_.count(spec.key)) {
        if (!inferred) specs_.emplace(row, spec.key);
        return;
    }
    const auto& owner = found->second;
    const auto& source = *owner.foreign->module;
    auto types = spec.arguments;
    auto& argument = types.front();
    std::optional<ImportedNested> nested;
    if ((argument.token & 0xff000000u) == imported_instance_tag) {
        // An inner construction may appear only inside the outer signature.
        // Resolve its caller TypeRef before reading the physical definition.
        const auto reference = 0x01000000u | ((argument.token >> 12) & imported_member_mask);
        const auto inner = templates_.find(reference);
        if (inner == templates_.end()) return;
        const auto& input = *inner->second.foreign->module;
        Type leaf{};
        for (const auto& item : imported_leaves) {
            if (item.code == (argument.token & imported_member_mask)) leaf = {item.kind};
        }
        const auto definition = inner->second.definition;
        if (leaf == Type{} || !input.classes.at(definition).sealed ||
            !import_constructor(input, definition, {leaf}, member_budget_)) return;
        const auto local = closed_instance_type(input, definition, leaf);
        if (local == Type{}) return;
        charge_members(member_budget_, 0, input.tables.count(42));
        charge_members(member_budget_, 0, input.tables.count(44));
        try {
            metadata::validate_generic_constraints(input.pe, input.tables, definition,
                                                   {generic_argument_node(input, leaf)});
            if (&input == &source) {
                argument = local;
            } else {
                if (!source.classes.at(owner.definition).sealed) return;
                contracts_->register_scope(source);
                nested.emplace(ImportedNested{source, owner.definition, {Kind::Object, spec.key},
                    argument, generic_argument_node(input, local), contracts_->links(input)});
            }
        } catch (const metadata::ParseError& error) {
            if (error.status == 5) return;
            throw;
        }
    } else if (argument.token) {
        const auto imported = owners_.find(argument.token);
        if (imported == owners_.end()) return;
        const auto& input = *imported->second.foreign->module;
        const auto definition = imported->second.definition;
        if (!local_reference_argument(input.classes.at(definition))) return;
        if (imported->second.foreign == owner.foreign) {
            argument.token = definition;
        } else {
            if (!source.classes.at(owner.definition).sealed) return;
            contracts_->register_scope(source);
            // Use outer_rid=0 under imported_instance_tag so the source-local
            // argument key is disjoint from source TypeDefs, TypeRefs, and instances.
            argument = {Kind::Object, imported_instance_tag | 0x800u | (argument.token & 0x7ffu)};
            nested.emplace(ImportedNested{source, owner.definition, {Kind::Object, spec.key},
                argument, generic_argument_node(input, {Kind::Object, definition}), contracts_->links(input)});
        }
    }
    const auto receiver = nested ? nested->receiver : imported_instance_receiver(source, owner.definition, types);
    if (receiver == Type{}) return;
    const auto constructor = import_constructor(source, owner.definition, types, member_budget_);
    if (!constructor) return;
    charge_members(member_budget_, 0, source.tables.count(42));
    charge_members(member_budget_, 0, source.tables.count(44));
    std::optional<metadata::generic_detail::LinkedModules> linked;
    try {
        if (nested) {
            nested->validate();
        } else if (types.size() == 2 && contracts_->implements_interfaces(source, owner.definition)) {
            linked.emplace(contracts_->links(source));
            metadata::generic_detail::PendingCall pending{};
            pending.head.kind = metadata::ElementType::Class;
            pending.head.type_token = owner.definition;
            pending.call.declaring_arguments = instance_argument_nodes(source, types);
            metadata::generic_detail::validate_reference(source.pe, source.tables, pending, *linked);
        } else {
            metadata::validate_generic_constraints(source.pe, source.tables, owner.definition,
                                                   instance_argument_nodes(source, types));
        }
    } catch (const metadata::ParseError& error) {
        if (error.status == 5) return;
        throw;
    }
    if (instances_.size() >= 256 || owners_.size() >= 1024) invalid("closed instance import limit", 7);
    auto& foreign = instances_[spec.key];
    if (linked) contracts_->linked_owners.emplace(&foreign, std::move(*linked));
    if (nested) contracts_->nested_owners.emplace(&foreign, std::move(*nested));
    foreign.module = &source;
    foreign.scope.image = &source.image;
    foreign.scope_id = row;
    foreign.closed_owner = owner.definition;
    foreign.closed_type = receiver.token;
    foreign.constructor = constructor;
    foreign.declaring = std::move(types);
    foreign.projected_argument = spec.arguments.front();
    if (nested || (foreign.projected_argument.token & 0xff000000u) == imported_instance_tag) {
        // Frame maps and call signatures use the same exact projection even
        // when the inner and outer class have the same generic definition.
        auto& slots = bindings_.projections_[&source.image];
        if (slots.emplace(foreign.single_argument().token, foreign.projected_argument.token)
                .first->second != foreign.projected_argument.token)
            invalid("ambiguous imported argument projection", 3);
    }
    foreign.types.emplace(owner.definition, spec.key);
    auto& identity = foreign.scope.closed_owners[1].identity;
    identity.push_back(owner.definition);
    for (const auto type : foreign.declaring) {
        identity.push_back((static_cast<uint64_t>(type.kind) << 32) | type.token);
    }
    auto type = source.classes.at(owner.definition);
    type.base = 0;
    type.generic = false;
    type.instance_supported = true;
    module_.classes.emplace(spec.key, std::move(type));
    if (!inferred) specs_.emplace(row, spec.key);
    owners_.emplace(spec.key, Owner{&foreign, owner.definition});
}

// A retained method only uses the canonical scope. Explicit and inferred
// scopes are disjoint because their TypeSpec heads use different tables.
InstanceImports::Foreign& InstanceImports::instance_scope(uint32_t row) {
    for (auto& entry : instances_) {
        charge_members(member_budget_, 0, 1);
        if (entry.second.scope_id == row) return entry.second;
    }
    invalid("invalid imported instance scope", 3);
}

uint32_t InstanceImports::bind_closed_field(Foreign& foreign, uint32_t token, Plan& plan) {
    const auto& source = *foreign.module;
    const Contracts::OwnerScope owner_scope(contracts_.get(), foreign);
    if (token >> 24 != 4 || source.owners.at(token) != foreign.closed_owner)
        invalid("wrong imported field definition", 3);
    const auto slot = imported_field_key(foreign.closed_type, foreign.declaring, token);
    const auto bound = foreign.fields.find(slot);
    if (bound != foreign.fields.end()) return bound->second;
    if (bindings_.fields_.size() >= 65536) invalid("imported field limit", 7);
    const auto blob = source.tables.blob(source.tables.get(4, token & rid_mask, 2));
    const bool other = foreign.declaring.size() == 2 && (Shape(source, blob).end({6, 0x13, 1}) ||
        Shape(source, blob).end({6, 0x1d, 0x13, 1}));
    const uint8_t index = other ? 1 : 0;
    const bool variable = Shape(source, blob).end({6, 0x13, index});
    const bool vector = Shape(source, blob).end({6, 0x1d, 0x13, index});
    // This projection does not carry the narrowing operation of a local
    // generic slot. Only admit fixed fields with an exact stack width.
    Shape shape(source, blob);
    uint32_t list_ref = 0;
    const bool list = foreign.single_argument() == Type{Kind::I32} && shape.take({6, 0x15, 0x12}) &&
        shape.type_ref(list_ref) && list_type_ref(source, list_ref, false) && shape.end({1, 0x13, 0});
    if (!variable && !vector && !list &&
        (!plain_field(source, token) || !plain_slot(source.image.bytes[blob.offset + 1])))
        invalid("unsupported closed imported field");
    auto field = close_instance_field(source, token, {}, foreign.declaring, foreign.constructor).field;
    if (variable && field.type != foreign.declaring[index]) invalid("wrong imported field specialization", 3);
    if (list && field.type != Type{Kind::IntList}) invalid("wrong imported list field", 3);
    if (vector && (field.type == Type{} || field.type != imported_vector(foreign.declaring[index])))
        invalid("unsupported imported array field");
    field.owner_instance = 1;
    field.definition = token;
    foreign.scope.fields.emplace(slot, field);
    field.owner_instance = 0;
    field.owner = foreign.types.at(foreign.closed_owner);
    if (variable && foreign.single_argument().token) field.type = foreign.projected_argument;
    const auto key = imported_member_id(constructed_field_tag, foreign.scope_id, token);
    bindings_.fields_.emplace(key, field);
    foreign.fields.emplace(slot, key);
    plan.fields.emplace(key, field);
    return key;
}
