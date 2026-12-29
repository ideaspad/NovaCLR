#include "vm/typed/linked_conversion_callsite.h"

#include "metadata/method_identity.h"

namespace novaclr::vm::typed {
namespace {
using metadata::ElementType;
using metadata::ParseError;
constexpr uint32_t rid_mask = 0x00ffffffu;

// Read the actual instruction from the borrowed method. An arbitrary
// MethodSpec supplied by the caller would lose its constrained. operand.
Instruction instruction(const Module& source, const Method& caller, uint32_t il) {
    const auto rid = caller.token & rid_mask;
    if (caller.token >> 24 != 6 || !rid || rid > source.image.methods.size() ||
        &source.image.methods[rid - 1] != &caller)
        throw ParseError{3, 0, "conversion call: foreign caller"};
    Function body;
    body.method = &caller;
    decode(source, body);
    for (const auto& ins : body.code) {
        if (ins.il != il) continue;
        if (ins.op != 0x28 || ins.tail || ins.constraint >> 24 != 27 || ins.operand >> 24 != 43)
            throw ParseError{5, caller.il_offset + il, "conversion call: expected constrained MethodSpec"};
        return ins;
    }
    throw ParseError{3, caller.il_offset, "conversion call: not an instruction boundary"};
}

// A variable lives in either the method or declaring type scope. Compare
// the unprojected receiver with the self argument before closing the slot.
// Two independent parameters may happen to contain the same primitive.
metadata::ClosedMethodSpec bind(const Module& source, const Method& caller, uint32_t il,
                                const LinkedArguments& args, const metadata::AssemblyCatalog& catalog,
                                const Module& core) {
    const auto call = instruction(source, caller, il);
    const auto at = caller.il_offset + il;
    const auto& t = source.tables;
    const auto scope = metadata::method_definition_scope(t, caller.token);
    const auto constrained = metadata::read_type_spec(source.pe, t, call.constraint, scope);
    const auto& receiver = constrained.type;
    const auto spec = metadata::read_method_spec(source.pe, t, call.operand, scope);
    if ((receiver.kind != ElementType::Var && receiver.kind != ElementType::MethodVar) ||
        spec.method_token >> 24 != 10 || spec.arguments.size() != 1)
        throw ParseError{5, at, "conversion call: expected generic receiver and unary reference"};
    const auto parent = t.get(10, spec.method_token & rid_mask, 0);
    if ((parent & 7u) != 4)
        throw ParseError{5, at, "conversion call: expected constructed interface"};
    const auto face = metadata::read_type_spec(source.pe, t, 0x1b000000u | (parent >> 3), scope);
    const auto& nodes = face.type.children;
    if (face.type.kind != ElementType::GenericInst || nodes.size() != 2 ||
        nodes[0].kind != ElementType::Class || nodes[1].kind != receiver.kind ||
        nodes[1].variable != receiver.variable)
        throw ParseError{3, at, "conversion call: wrong self parameter"};

    // Validate *all* caller arguments and constraints, resolve forwarders,
    // and compare the original reference signature to the CoreLib MethodDef.
    auto slot = linked_method_spec(source, caller, call.operand, args, catalog);
    const auto owner = catalog.find(core.pe, core.tables);
    if (!owner || *owner != slot.declaring_module || !linked_core_module(core) ||
        slot.arguments.size() != 1 || slot.declaring_arguments.size() != 1)
        throw ParseError{4, at, "conversion call: wrong target module or arity"};
    const auto& variables = receiver.kind == ElementType::Var ? args.declaring : args.method;
    if (receiver.variable >= variables.size() ||
        variables[receiver.variable] != static_cast<uint8_t>(slot.declaring_arguments.front().kind))
        throw ParseError{3, at, "conversion call: invalid receiver projection"};
    return slot;
}

IntegerConversionMode conversion_mode(const Module& core, const metadata::ClosedMethodSpec& slot) {
    const auto& declaration = core.image.methods.at((slot.method_token & rid_mask) - 1);
    if (declaration.type != "System.Numerics.INumberBase`1")
        throw ParseError{5, declaration.signature_offset, "conversion call: wrong declaring interface"};
    IntegerConversionMode mode;
    if (declaration.name == "CreateChecked") mode = IntegerConversionMode::Checked;
    else if (declaration.name == "CreateSaturating") mode = IntegerConversionMode::Saturating;
    else if (declaration.name == "CreateTruncating") mode = IntegerConversionMode::Truncating;
    else throw ParseError{5, declaration.signature_offset, "conversion call: unsupported slot"};
    return mode;
}

LinkedScalarConversion plan(const Module& core, const metadata::ClosedMethodSpec& slot) {
    const auto src = slot.arguments.front().kind;
    const auto dst = slot.declaring_arguments.front().kind;
    const auto physical = static_interface_target(core, slot, dst);
    const auto& declaration = core.image.methods.at((slot.method_token & rid_mask) - 1);
    LinkedScalarConversion result(core, src, dst, conversion_mode(core, slot));
    if (physical.image != &core.image || physical.method != &result.method())
        throw ParseError{4, declaration.signature_offset, "conversion call: changed implementation"};
    return result;
}

// Exactly one side of a direct INumberBase conversion may carry the
// framework TypeRef. Only Half may be the source. Keep the other
// argument primitive and tokenless.
metadata::ClosedMethodSpec normalize_value(const Module& source, const metadata::AssemblyCatalog& catalog,
                                           metadata::ClosedMethodSpec slot, bool destination) {
    auto& arg = destination ? slot.declaring_arguments.front() : slot.arguments.front();
    const auto& scalar = destination ? slot.arguments.front() : slot.declaring_arguments.front();
    if (!slot.arguments_from_source || !slot.declaring_origins.empty() || slot.hierarchy.size() != 1 ||
        slot.referenced_type != slot.declaring_type || slot.referenced_module != slot.declaring_module ||
        arg.kind != ElementType::ValueType || arg.type_token >> 24 != 1 || !arg.children.empty() ||
        scalar.type_token || !scalar.children.empty())
        throw ParseError{5, arg.file_offset, "conversion call: expected direct value TypeRef"};
    const auto from = catalog.find(source.pe, source.tables);
    const auto path = metadata::read_reference_path(source.tables, arg.type_token);
    const bool integral_result = destination && (path.type == "System.Int128" || path.type == "System.UInt128" ||
                                                  path.type == "System.Decimal");
    if (!from || !path.assembly_ref || (!integral_result && path.type != "System.Half"))
        throw ParseError{4, arg.file_offset, "conversion call: missing value scope"};
    const auto owner = catalog.resolve(*from, path.assembly_ref, path.type);
    if (owner.module != slot.declaring_module)
        throw ParseError{4, arg.file_offset, "conversion call: wrong value module"};
    arg.type_token = 0x02000000u | owner.type_rid;
    slot.arguments_from_source = false;
    return slot;
}

LinkedHalfConversion half_plan(const Module& core, const metadata::ClosedMethodSpec& slot) {
    const auto& dst = slot.declaring_arguments.front();
    const auto& physical = numeric_interface_target(core, slot, dst);
    LinkedHalfConversion result(core, slot.arguments.front(), dst.kind, conversion_mode(core, slot));
    if (&physical != &result.method())
        throw ParseError{4, physical.signature_offset, "conversion call: inconsistent value implementation"};
    return result;
}
}  // namespace

std::shared_ptr<const LinkedScalarConversion> constrained_value_result(
    const Module& source, const Method& caller, const Instruction& call, const LinkedArguments& arguments,
    const metadata::AssemblyCatalog& catalog, const Module& core, const metadata::TypeNode& receiver,
    metadata::ElementType input, const BindOperator& bind_operator) {
    auto slot = bind(source, caller, call.il, arguments, catalog, core);
    if (slot.origin.token != call.operand || receiver.kind != ElementType::ValueType ||
        receiver.type_token != slot.declaring_arguments.front().type_token ||
        slot.arguments.front().kind != input)
        throw ParseError{5, caller.il_offset + call.il, "conversion call: wrong value result closure"};
    slot = normalize_value(source, catalog, std::move(slot), true);
    const auto& destination = slot.declaring_arguments.front();
    const auto& physical = numeric_interface_target(core, slot, destination);
    if (physical.type != metadata::read_reference_path(source.tables, receiver.type_token).type ||
        core.owners.at(physical.token) != destination.type_token)
        throw ParseError{4, physical.signature_offset, "conversion call: wrong value implementation owner"};
    auto plan = std::make_shared<LinkedScalarConversion>(core, input, destination, conversion_mode(core, slot),
                                                         bind_operator);
    if (&physical != &plan->method())
        throw ParseError{4, physical.signature_offset, "conversion call: inconsistent named result implementation"};
    return plan;
}

LinkedConversionCallsite::LinkedConversionCallsite(const Module& source, const Method& caller, uint32_t il,
                                                   const LinkedArguments& args,
                                                   const metadata::AssemblyCatalog& catalog, const Module& core)
    : declaration_(bind(source, caller, il, args, catalog, core)), plan_(plan(core, declaration_)) {}

LinkedHalfConversionCallsite::LinkedHalfConversionCallsite(const Module& source, const Method& caller, uint32_t il,
                                                           const LinkedArguments& args,
                                                           const metadata::AssemblyCatalog& catalog, const Module& core)
    : declaration_(normalize_value(source, catalog, bind(source, caller, il, args, catalog, core), false)),
      plan_(half_plan(core, declaration_)) {}

}  // namespace novaclr::vm::typed
