namespace {
struct ConversionRequest {
    MemberIdentity member;
    metadata::TypeNode argument;
    uint32_t result_token = 0;
    uint32_t half_parameter = 0;
};

typed::Kind conversion_value(std::string_view type) {
    if (type == "System.Half") return typed::Kind::HalfBits;
    if (type == "System.Decimal") return typed::Kind::Decimal;
    if (type == "System.Int128") return typed::Kind::Int128Bits;
    if (type == "System.UInt128") return typed::Kind::UInt128Bits;
    return typed::Kind::Void;
}

bool conversion_scalar(metadata::ElementType type) {
    using E = metadata::ElementType;
    return (type >= E::Char && type <= E::R8) || type == E::NativeInt || type == E::NativeUInt;
}

bool half_argument(const metadata::Tables& tables, const metadata::TypeNode& type) {
    return type.kind == metadata::ElementType::ValueType && type.type_token >> 24 == 1 && type.children.empty() &&
           metadata::read_reference_path(tables, type.type_token).type == "System.Half";
}

metadata::TypeNode conversion_argument(const typed::Module& module, const typed::Function& caller,
                                       const metadata::TypeNode& argument) {
    using E = metadata::ElementType;
    if (argument.kind != E::Var && argument.kind != E::MethodVar) return argument;
    const auto& args = argument.kind == E::Var ? caller.declaring_arguments : caller.method_arguments;
    if (argument.variable >= args.size()) throw ParseError{3, argument.file_offset, "invalid conversion variable"};
    return typed::generic_argument_node(module, args[argument.variable]);
}

bool conversion_caller(const typed::Module& source, const typed::Function& caller, typed::LinkedArguments& actual,
                       size_t destination = SIZE_MAX) {
    const auto count = caller.declaring_arguments.size() + caller.method_arguments.size();
    size_t slot = 0;
    const auto project = [&](const std::vector<typed::Type>& values, Tags& tags) {
        for (const auto& value : values) {
            const auto type = typed::generic_argument_node(source, value);
            // Direct conversion callers retain the existing Half allowance.
            // A wider named argument is valid only as the constrained receiver.
            if (half_argument(source.tables, type) ||
                (slot == destination && type.kind == metadata::ElementType::ValueType &&
                 typed::named_numeric_argument(source, type.type_token) == value)) {
                if (actual.enum_types.empty()) actual.enum_types.resize(count);
                actual.enum_types.at(slot) = {&source.image, type.type_token};
            } else if (!conversion_scalar(type.kind)) return false;
            tags.push_back(static_cast<uint8_t>(type.kind));
            ++slot;
        }
        return true;
    };
    return project(caller.declaring_arguments, actual.declaring) && project(caller.method_arguments, actual.method);
}

void check_half_result(const Module& from, const typed::Function& caller, uint32_t token, const Module& core,
                       const Method& method, uint8_t source, const metadata::AssemblyCatalog& catalog) {
    typed::LinkedArguments actual;
    if (!conversion_caller(from.view(), caller, actual)) throw ParseError{5, 0, "invalid Half conversion caller"};
    const auto closed = typed::linked_method_spec(from.view(), *caller.method, token, actual, catalog);
    if (closed.arguments_from_source || closed.arguments.size() != 1 || !closed.declaring_arguments.empty() ||
        static_cast<uint8_t>(closed.arguments.front().kind) != source || closed.arguments.front().type_token ||
        !closed.arguments.front().children.empty() || !closed.declaring_origins.empty() || closed.hierarchy.size() != 1 ||
        closed.declaring_module != core.index || closed.referenced_module != core.index ||
        closed.referenced_type != closed.declaring_type || closed.method_token != method.token ||
        closed.declaring_type != core.view().owners.at(method.token))
        throw ParseError{5, 0, "invalid direct Half MethodSpec"};
}

// Restricted to static unary generic methods on non-generic, public
// framework value types. No signature token can be treated as portable.
std::optional<ConversionRequest> conversion_request(const Image& image, const metadata::PeView& pe,
                                                  const metadata::Tables& tables, uint32_t token,
                                                  const typed::Function& caller) {
    using E = metadata::ElementType;
    const auto ref = tables.get(43, token & 0xffffffu, 0);
    if (!(ref & 1u)) return {};
    const auto name = tables.string(tables.get(10, ref >> 1, 1));
    const bool to_integer = name == "ConvertToInteger" || name == "ConvertToIntegerNative";
    if (!to_integer && name != "CreateChecked" && name != "CreateSaturating" && name != "CreateTruncating") return {};
    if (!caller.method || caller.method->token >> 24 != 6 ||
        &image.methods.at((caller.method->token & 0xffffffu) - 1) != caller.method)
        throw ParseError{3, 0, "wrong scalar conversion caller"};
    const auto scope = metadata::method_definition_scope(tables, caller.method->token);
    const auto spec = metadata::read_method_spec(pe, tables, token, scope);
    ConversionRequest request;
    if (metadata::read_member_identity(pe, tables, spec.method_token, request.member) ||
        spec.arguments.size() != 1 || !spec.arguments.front().children.empty()) return {};
    request.argument = spec.arguments.front();
    const auto arg = request.argument.kind;
    if (arg != E::Var && arg != E::MethodVar && !conversion_scalar(arg) &&
        !half_argument(tables, request.argument)) return {};
    if (to_integer && request.member.type != "System.Half") return {};
    const auto& signature = request.member.signature;
    if (conversion_value(request.member.type) != typed::Kind::Void) {
        const bool half = request.member.type == "System.Half";
        if ((!half && (arg == E::R4 || arg == E::R8)) || signature.size() < 7 || signature.size() > 10) return {};
        const auto tree = metadata::decode_method_signature_tree(signature.data(), signature.size(), 0,
            {tables.count(2), tables.count(1), 0, 1}, metadata::MethodSignatureKind::Reference);
        const auto& nodes = tree.signature.children;
        if (tree.generic_arity != 1 || nodes.size() != 2)
            throw ParseError{5, 0, "invalid named conversion arity"};
        const auto& value = nodes[to_integer ? 1 : 0];
        const auto& variable = nodes[to_integer ? 0 : 1];
        if (value.kind != E::ValueType || variable.kind != E::MethodVar || variable.variable ||
            signature[to_integer ? 5 : 3] != 0x11)
            throw ParseError{5, 0, "invalid named conversion reference"};
        if (half && (value.type_token >> 24 != 1 || !value.children.empty()))
            throw ParseError{5, 0, "invalid Half reference"};
        if (to_integer) request.half_parameter = value.type_token;
        else request.result_token = value.type_token;
    } else if (signature.size() != 6 || !conversion_scalar(static_cast<E>(signature[3]))) return {};
    constexpr std::string_view runtime =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if ((request.member.assembly != runtime && request.member.assembly != core_identity) ||
        signature[0] != 0x10 || signature[1] != 1 || signature[2] != 1 ||
        signature[to_integer ? 3 : signature.size() - 2] != 0x1e || signature[to_integer ? 4 : signature.size() - 1] ||
        spec.origin.mvid != image.mvid || spec.origin.token != token ||
        scope.method_arity != caller.method_arguments.size() || scope.type_arity != caller.declaring_arguments.size())
        throw ParseError{5, 0, "invalid direct scalar conversion"};
    return request;
}

// Direct and constrained MethodSpecs use the same evaluation-stack
// width. Keep the exact CLI argument tag for numeric interface dispatch.
typed::LinkedSignature named_conversion_slots(std::string_view owner, metadata::ElementType source) {
    using E = metadata::ElementType;
    const auto result = conversion_value(owner);
    if (result == typed::Kind::Void || !conversion_scalar(source)) return {};
    if ((source == E::R4 || source == E::R8) && result != typed::Kind::HalfBits) return {};
    const bool native = source == E::NativeInt || source == E::NativeUInt;
    const bool wide = source == E::I8 || source == E::U8 || (native && sizeof(void*) == 8);
    const auto input = source == E::R4 ? typed::Kind::F32 : source == E::R8 ? typed::Kind::F64 :
                       wide ? typed::Kind::I64 : typed::Kind::I32;
    return {{{result}, {{input}}, false}, 0x11, {static_cast<uint8_t>(source)}};
}

typed::LinkedSignature conversion_slots(const typed::Module& module, const typed::Function& caller,
                                        const ConversionRequest& request) {
    const auto arg = conversion_argument(module, caller, request.argument);
    if (request.result_token) return named_conversion_slots(request.member.type, arg.kind);
    if (!conversion_scalar(arg.kind)) return {};
    typed::LinkedSignature result;
    if (!typed::linked_signature(request.member.signature, static_cast<uint8_t>(arg.kind), false, result))
        throw ParseError{5, 0, "invalid closed conversion signature"};
    return result;
}

// The MemberRef's return tag names a primitive. The source argument is
// different: its TypeRef is meaningful only in the caller's own image.
std::shared_ptr<const typed::LinkedHalfConversion> direct_half_conversion(
        const Module& from, const typed::Function& caller, uint32_t token, const Module& core, const Method& method,
        metadata::TypeNode argument, const MemberIdentity& request, const metadata::AssemblyCatalog& catalog) {
    typed::LinkedArguments actual;
    if (request.signature.size() != 6 || !conversion_caller(from.view(), caller, actual))
        throw ParseError{5, argument.file_offset, "invalid direct named conversion"};
    const auto closed = typed::linked_method_spec(from.view(), *caller.method, token, actual, catalog);
    if (!closed.arguments_from_source || closed.arguments.size() != 1 || !closed.declaring_arguments.empty() ||
        closed.arguments.front().kind != argument.kind || closed.arguments.front().type_token != argument.type_token ||
        !closed.arguments.front().children.empty() || !closed.declaring_origins.empty() || closed.hierarchy.size() != 1 ||
        closed.declaring_module != core.index || closed.referenced_module != core.index ||
        closed.referenced_type != closed.declaring_type || closed.method_token != method.token ||
        closed.declaring_type != core.view().owners.at(method.token))
        throw ParseError{5, argument.file_offset, "invalid direct named MethodSpec"};
    const auto path = metadata::read_reference_path(from.view().tables, argument.type_token);
    if (!path.assembly_ref) throw ParseError{4, argument.file_offset, "missing named argument scope"};
    const auto owner = catalog.resolve(from.index, path.assembly_ref, path.type);
    if (owner.module != core.index) throw ParseError{4, argument.file_offset, "invalid named argument module"};
    argument.type_token = 0x02000000u | owner.type_rid;
    const auto mode = method.name == "CreateChecked" ? typed::IntegerConversionMode::Checked :
                      method.name == "CreateTruncating" ? typed::IntegerConversionMode::Truncating :
                                                          typed::IntegerConversionMode::Saturating;
    const auto destination = static_cast<metadata::ElementType>(request.signature[3]);
    auto plan = std::make_shared<typed::LinkedHalfConversion>(core.view(), argument, destination, mode);
    if (&plan->method() != &method) throw ParseError{5, argument.file_offset, "wrong direct conversion method"};
    return plan;
}

const Method& conversion_definition(const Module& core, uint32_t rid, const MemberIdentity& request) {
    const auto& image = core.image;
    const Method* found = nullptr;
    const uint32_t end = core.first(rid + 1);
    for (uint32_t row = core.first(rid); row < end; ++row) {
        const auto& method = image.methods.at(row - 1);
        if (method.name != request.name || method.type != request.type) continue;
        if (conversion_value(request.type) != typed::Kind::Void) {
            // TypeRef in the caller and TypeDef in the implementation need
            // not use the same coded token or even the same number of bytes.
            using E = metadata::ElementType;
            const auto tree = metadata::MethodSignatureReader(core.pe, core.tables).read(method.token);
            const auto& nodes = tree.signature.children;
            if (tree.generic_arity != 1 || nodes.size() != 2) continue;
            const bool to_integer = method.name == "ConvertToInteger" || method.name == "ConvertToIntegerNative";
            const auto& value = nodes[to_integer ? 1 : 0];
            const auto& variable = nodes[to_integer ? 0 : 1];
            if (value.kind != E::ValueType || value.type_token != (0x02000000u | rid) ||
                variable.kind != E::MethodVar || variable.variable) continue;
        } else if (method.signature_size != request.signature.size() ||
                   !std::equal(request.signature.begin(), request.signature.end(),
                               image.bytes.data() + method.signature_offset)) continue;
        if (found) throw ParseError{5, 0, "ambiguous direct conversion"};
        found = &method;
    }
    if (!found || found->flags != 0x96 || !typed::linked_static_body(*found) ||
        core.view().owners.at(found->token) != (0x02000000u | rid))
        throw ParseError{5, 0, "missing direct conversion definition"};
    return *found;
}
}  // namespace

// Only the exact framework interface is eligible for the external graph.
// User-defined numbers and unrelated generic slots retain their own binder.
std::shared_ptr<const typed::LinkedGraph> ManagedCalls::bind_conversion(
        const typed::Module& source, const typed::Function& caller, const typed::Instruction& ins) {
    if (ins.op != 0x28 || ins.tail || ins.constraint >> 24 != 27 || ins.operand >> 24 != 43 ||
        !caller.method || std::none_of(images_.begin(), images_.end(), [](const Image* m) {
            return m->assembly_name == "System.Runtime" || m->assembly_name == "System.Private.CoreLib";
        })) return {};
    const auto& tables = source.tables;
    const auto ref = tables.get(43, ins.operand & 0xffffffu, 0);
    if (!(ref & 1u) || (tables.get(10, ref >> 1, 0) & 7u) != 4) return {};
    const auto name = tables.string(tables.get(10, ref >> 1, 1));
    if (name != "CreateChecked" && name != "CreateSaturating" && name != "CreateTruncating") return {};
    const auto path = metadata::read_linked_generic_ref(source.pe, tables, ins.operand);
    if (!path.assembly_ref || path.type != "System.Numerics.INumberBase`1") return {};
    const auto identity = metadata::read_assembly_ref(source.pe, tables, path.assembly_ref);
    const auto simple = std::string_view(identity).substr(0, identity.find(','));
    if (simple != "System.Runtime" && simple != "System.Private.CoreLib") return {};

    const auto scope = metadata::method_definition_scope(tables, caller.method->token);
    const auto prefix = metadata::read_type_spec(source.pe, tables, ins.constraint, scope);
    using E = metadata::ElementType;
    const size_t destination = prefix.type.kind == E::Var ? prefix.type.variable :
        prefix.type.kind == E::MethodVar ? caller.declaring_arguments.size() + prefix.type.variable : SIZE_MAX;
    typed::LinkedArguments actual;
    if (!conversion_caller(source, caller, actual, destination)) return {};
    const auto spec = metadata::read_method_spec(source.pe, tables, ins.operand, scope);
    if (spec.arguments.size() != 1) throw ParseError{5, 0, "invalid constrained conversion arity"};
    const auto arg = conversion_argument(source, caller, spec.arguments.front());
    const bool half = half_argument(tables, arg);
    if (!half && !conversion_scalar(arg.kind)) return {};

    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto selected = index_->catalog.resolve(identity, path.type);
    const auto& core = *index_->modules.at(selected.module);
    const auto& from = *index_->by_image.at(&source.image);
    if (core.identity != core_identity || core.index == from.index)
        throw ParseError{4, 0, "invalid constrained conversion dependency"};
    if (!half) {
        const auto receiver = conversion_argument(source, caller, prefix.type);
        if (receiver.kind == E::ValueType) {
            const auto type = typed::named_numeric_argument(source, receiver.type_token);
            if (type == typed::Type{}) return {};
            if (type.kind != typed::Kind::HalfBits && (arg.kind == E::R4 || arg.kind == E::R8)) return {};
            if (type.kind == typed::Kind::Decimal) {
                typed::DecimalShape shape;
                shape.tokens.push_back(receiver.type_token);
                if (!index_->decimals(source.pe, tables, shape))
                    throw ParseError{4, 0, "invalid constrained Decimal owner"};
            }
            const auto bind = [&](const Method& op) {
                const typed::LinkedTarget leaf{&core.image, &op, {}};
                return std::shared_ptr<const typed::LinkedGraph>(
                    new typed::LinkedGraph(this, core.image, op.token, *index_, leaf, false));
            };
            auto conversion = typed::constrained_value_result(from.view(), *caller.method, ins, actual,
                index_->catalog, core.view(), receiver, arg.kind, bind);
            const auto& method = conversion->method();
            const auto& module = index_->checked(core.image, method);
            const auto slots = named_conversion_slots(method.type, arg.kind);
            if (!slots.result || slots.signature.result.kind != type.kind)
                throw ParseError{5, 0, "invalid constrained value signature"};
            const typed::LinkedTarget target{&module.image, &method, {{}, slots.parameters}};
            return std::shared_ptr<const typed::LinkedGraph>(
                new typed::LinkedGraph(this, source.image, ins.operand, module, target, slots, caller,
                                       ins.constraint, std::move(conversion)));
        }
    }
    if (half) {
        // The name above only selects a candidate. The callsite resolves
        // the original TypeRef through this catalog and verifies its actual
        // CoreLib TypeDef, field layout, closed constraints and MethodImpl.
        const auto site = std::make_shared<typed::LinkedHalfConversionCallsite>(
            from.view(), *caller.method, ins.il, actual, index_->catalog, core.view());
        const auto& closure = site->declaration();
        const auto& plan = site->conversion();
        const auto& method = plan.method();
        const auto& module = index_->checked(core.image, method);
        const auto slots = plan.slots();
        if (closure.declaring_type != (0x02000000u | selected.type_rid) ||
            closure.declaring_arguments.front().kind != static_cast<metadata::ElementType>(slots.result))
            throw ParseError{5, 0, "invalid named conversion signature"};
        typed::LinkedTarget target{&module.image, &method, {{}, slots.parameters}};
        if (closure.method_token == method.token) target.arguments.declaring.push_back(slots.result);
        auto conversion = std::shared_ptr<const typed::LinkedScalarConversion>(site, &plan.plan_);
        return std::shared_ptr<const typed::LinkedGraph>(
            new typed::LinkedGraph(this, source.image, ins.operand, module, target, slots, caller,
                                   ins.constraint, std::move(conversion)));
    }
    const auto site = std::make_shared<typed::LinkedConversionCallsite>(
        from.view(), *caller.method, ins.il, actual, index_->catalog, core.view());
    const auto& method = site->method();
    const auto& module = index_->checked(core.image, method);
    const auto target = typed::static_interface_target(module, site->declaration(), site->output());
    const auto start = core.image.bytes.data() + method.signature_offset;
    typed::LinkedSignature slots;
    if (target.method != &method || site->declaration().declaring_type != (0x02000000u | selected.type_rid) ||
        !typed::linked_signature(Tags(start, start + method.signature_size), target.arguments.declaring,
                                 target.arguments.method, false, slots) ||
        slots.parameters.size() != 1 || slots.parameters.front() != static_cast<uint8_t>(site->input()) ||
        slots.result != static_cast<uint8_t>(site->output()))
        throw ParseError{5, 0, "invalid constrained conversion signature"};
    auto conversion = std::shared_ptr<const typed::LinkedScalarConversion>(site, &site->conversion());
    return std::shared_ptr<const typed::LinkedGraph>(
        new typed::LinkedGraph(this, source.image, ins.operand, module, target, slots, caller,
                               ins.constraint, std::move(conversion)));
}

