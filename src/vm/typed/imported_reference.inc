// Included after the ordinary generic binder. A TypeDef argument from the
// entry image cannot be interpreted as the same-numbered row in the callee.
namespace {

constexpr uint32_t caller_class_tag = 0xf1000000u;

struct ClassArgument {
    const Module* source = nullptr;
    const Method* method = nullptr;
    Type argument{};
    uint32_t owner = 0;
    Signature signature{};
};

ClassArgument class_argument(const Module& module, const Function& caller, uint32_t token,
                             uint32_t owner, ManagedCalls& dependencies) {
    const metadata::AssemblyCatalog* catalog = nullptr;
    uint32_t definition = 0;
    const auto* source = dependencies.static_interface(module, owner, definition, catalog, false);
    if (!source || !catalog || source->classes.at(definition).generic ||
        source->classes.at(definition).initializer || source->classes.at(0x02000001u).initializer) return {};
    const auto closed = linked_method_spec(module, caller, token, *catalog);
    const auto origin = catalog->find_source(source->pe, source->tables);
    if (!origin || closed.declaring_module != *origin ||
        closed.declaring_type != definition || closed.referenced_type != definition ||
        closed.declaring_module != closed.referenced_module || !closed.declaring_arguments.empty() ||
        closed.arguments.size() != 1 || closed.arguments.front().kind != metadata::ElementType::Class ||
        (closed.method_token >> 24) != 6) return {};
    const auto& method = source->image.methods.at((closed.method_token & rid_mask) - 1);
    if (method.token != closed.method_token || source->owners.at(method.token) != definition ||
        method.calling_convention != 0x10 || (method.flags & 7u) != 6 || !linked_static_body(method) ||
        method.has_sections || method.local_signature || method.local_count) return {};
    const auto argument = generic_argument_type(module, closed.arguments.front());
    if (argument.kind != Kind::Object || !module.classes.count(argument.token) ||
        !ordinary(module.classes.at(argument.token)) || !module.classes.at(argument.token).instance_supported)
        return {};
    auto signature = static_generic_address(*source, method, argument);
    if (signature.result.kind == Kind::Object ||
        std::find(signature.parameters.begin(), signature.parameters.end(), argument) == signature.parameters.end())
        return {};
    return {source, &method, argument, definition, std::move(signature)};
}

}  // namespace

bool InstanceImports::reference_call(Plan& plan, const Function& caller, Instruction& ins, const Owner& owner) {
    if (!plan.dependencies || ins.op != 0x28 || ins.constraint || ins.tail || caller.origin) return false;
    auto& foreign = *owner.foreign;
    const auto& source = *foreign.module;
    const auto ref = foreign.types.at(owner.definition);
    const metadata::GenericScope scope{static_cast<uint32_t>(caller.declaring_arguments.size()),
                                       static_cast<uint32_t>(caller.method_arguments.size())};
    const auto spec = metadata::read_method_spec(module_.pe, module_.tables, ins.operand, scope);
    if (spec.arguments.size() != 1) return false;
    const auto& raw = spec.arguments.front();
    using E = metadata::ElementType;
    if (raw.kind != E::Class) {
        if (raw.kind != E::MethodVar && raw.kind != E::Var) return false;
        const auto& arguments = raw.kind == E::MethodVar ? caller.method_arguments : caller.declaring_arguments;
        if (arguments.at(raw.variable).kind != Kind::Object) return false;
    }
    const auto bound = class_argument(module_, caller, ins.operand, ref, *plan.dependencies);
    if (bound.source != &source || bound.owner != owner.definition) return false;

    // Validate the entire local prefix in the caller. The dependency sees
    // a private, non-allocatable reference rooted at the actual import edge.
    auto parent = bound.argument.token;
    for (size_t depth = 0; parent >> 24 == 2; ++depth) {
        if (depth >= 64) invalid("imported argument depth", 7);
        const auto& type = module_.classes.at(parent);
        if (!ordinary(type) || !type.instance_supported) return false;
        parent = type.base;
    }
    const auto found = owners_.find(parent);
    if (found == owners_.end() || found->second.foreign != &foreign) return false;
    if (bindings_.methods_.size() >= 1024) invalid("imported method limit", 7);
    const auto local = parent != bound.argument.token;
    const Type argument{Kind::Object, local ? caller_class_tag | (bound.argument.token & rid_mask)
                                           : found->second.definition};
    if (local) {
        const auto projected = bindings_.projections_[&source.image].emplace(argument.token, bound.argument.token);
        if (projected.first->second != bound.argument.token) invalid("conflicting imported argument", 3);
    }
    const auto key = ++next_call_;
    if (key >> 24 != 0xe4 || !bindings_.methods_.emplace(key,
            InstanceBindings::Definition{bound.method, &source.image}).second)
        invalid("imported method key limit", 7);
    auto& body = foreign.scope.methods[key];
    body.method = bound.method;
    body.owner = owner.definition;
    body.signature = static_generic_address(source, *bound.method, argument);
    body.method_arguments.push_back(argument);
    foreign.methods.emplace(key, key);
    queue_.emplace_back(&foreign, key);
    Call site{bound.signature, {Kind::Object, ref}, key};
    site.id = ins.operand;
    ins.operand = key;
    bindings_.specifications_.emplace(key, site);
    plan.calls.emplace(key, std::move(site));
    return true;
}

bool valid_imported_reference(const Module& module, const Function& caller, const Call& site,
                              const Function& body, ManagedCalls& dependencies) {
    if (site.owner.kind != Kind::Object || (site.owner.token >> 24) != 1 ||
        (site.id >> 24) != 43 || body.method_arguments.size() != 1 ||
        body.method_arguments.front().kind != Kind::Object || !body.declaring_arguments.empty()) return false;
    const auto bound = class_argument(module, caller, site.id, site.owner.token, dependencies);
    return bound.source && &bound.source->image == body.origin && bound.method == body.method &&
           bound.argument == body.method_arguments.front() && bound.signature.parameters == site.signature.parameters &&
           bound.signature.result == site.signature.result && !site.signature.instance;
}

const Module& InstanceImports::reference_view(const Foreign& foreign, uint32_t key,
                                              std::unique_ptr<Module>& view) const {
    const auto& source = foreign.exception_view ? *foreign.exception_view : *foreign.module;
    if (!view) view = std::make_unique<Module>(source);
    if (view->classes.count(key)) return *view;
    const auto local = bindings_.project(source.image, key);
    auto parent = module_.classes.at(local).base;
    for (size_t depth = 0; parent >> 24 == 2; ++depth) {
        if (depth >= 64) invalid("imported argument depth", 7);
        parent = module_.classes.at(parent).base;
    }
    const auto& base = owners_.at(parent);
    if (base.foreign != &foreign) invalid("wrong class argument scope", 3);
    // Only the verified inheritance edge is meaningful in this image.
    // Never copy the caller's field, enclosing-type or initializer tokens.
    Class info{};
    info.base = base.definition;
    info.abstract = true;
    info.instance_supported = true;
    view->classes.emplace(key, std::move(info));
    return *view;
}
