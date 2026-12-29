#include "vm/typed/static_interface_target.h"

#include "vm/typed/generic_number.h"
#include "vm/typed/indirect.h"

#include <cstring>
#include <set>
#include <string_view>

namespace novaclr::vm::typed {
namespace {

using metadata::ClosedMethodSpec;
using metadata::ElementType;
using metadata::MethodSignatureReader;
using metadata::ParseError;
using metadata::TypeNode;
constexpr uint32_t rid_mask = 0x00ffffffu;

const Method& definition(const Module& core, uint32_t token) {
    const auto rid = token & rid_mask;
    if (token >> 24 != 6 || !rid || rid > core.image.methods.size() ||
        core.image.methods[rid - 1].token != token) {
        throw ParseError{3, core.tables.count_offset(6), "static interface: invalid MethodDef"};
    }
    return core.image.methods[rid - 1];
}

// Primitive element types have no TypeDef operand. Resolve them only inside
// the selected CoreLib, without reducing e.g. U4 to the signed stack type.
std::string_view primitive(ElementType kind) {
    switch (kind) {
    case ElementType::Char: return "Char";
    case ElementType::I1: return "SByte";
    case ElementType::U1: return "Byte";
    case ElementType::I2: return "Int16";
    case ElementType::U2: return "UInt16";
    case ElementType::I4: return "Int32";
    case ElementType::U4: return "UInt32";
    case ElementType::I8: return "Int64";
    case ElementType::U8: return "UInt64";
    case ElementType::R4: return "Single";
    case ElementType::R8: return "Double";
    case ElementType::NativeInt: return "IntPtr";
    case ElementType::NativeUInt: return "UIntPtr";
    default: return {};
    }
}

bool flat(const TypeNode& node) {
    return !node.variable && !node.rank &&
           node.sizes.empty() && node.lower_bounds.empty() && node.children.empty() &&
           !node.calling_convention && !node.required_parameter_count;
}

bool scalar(const TypeNode& node) {
    return !primitive(node.kind).empty() && !node.type_token && flat(node);
}

bool named_value(const TypeNode& node) {
    return node.kind == ElementType::ValueType && node.type_token >> 24 == 2 && flat(node);
}

bool same_number(const TypeNode& actual, const TypeNode& expected) {
    return (scalar(actual) || named_value(actual)) && actual.kind == expected.kind &&
           actual.type_token == expected.type_token;
}

uint32_t number_definition(const Module& core, std::string_view name) {
    if (name.empty()) throw ParseError{5, 0, "static interface: unsupported primitive"};
    const auto& t = core.tables;
    uint32_t result = 0;
    for (uint32_t rid = 1; rid <= t.count(2); ++rid) {
        if (t.string(t.get(2, rid, 1)) != name || t.string(t.get(2, rid, 2)) != "System") continue;
        const auto& type = core.classes.at(0x02000000u | rid);
        if (type.enclosing) continue;
        const auto base = type.base & rid_mask;
        if (result || type.generic || !type.sealed || type.abstract || (type.attributes & 7u) != 1 ||
            type.base >> 24 != 2 || t.string(t.get(2, base, 1)) != "ValueType" ||
            t.string(t.get(2, base, 2)) != "System" || core.classes.at(type.base).enclosing) {
            throw ParseError{3, t.offset(2, rid, 1), "static interface: invalid primitive owner"};
        }
        result = rid;
    }
    if (!result) throw ParseError{4, t.count_offset(2), "static interface: missing primitive owner"};
    return result;
}

uint32_t numeric_type(const Module& core, const TypeNode& type) {
    if (scalar(type)) return number_definition(core, primitive(type.kind));
    if (named_value(type)) {
        const auto rid = type.type_token & rid_mask;
        const auto& t = core.tables;
        if (!rid || rid > t.count(2)) throw ParseError{3, type.file_offset, "conversion: invalid TypeDef"};
        const auto name = t.string(t.get(2, rid, 1));
        if ((name == "Half" || name == "Decimal" || name == "Int128" || name == "UInt128") &&
            number_definition(core, name) == rid) return rid;
    }
    throw ParseError{5, type.file_offset, "static interface: expected scalar or supported CoreLib value"};
}

TypeNode element(ElementType kind) {
    TypeNode result;
    result.kind = kind;
    return result;
}

bool binary_float(const Module& core, const TypeNode& type) {
    return type.kind == ElementType::R4 || type.kind == ElementType::R8 ||
           (named_value(type) && core.tables.string(core.tables.get(2, type.type_token & rid_mask, 1)) == "Half");
}

// Boolean is admitted only as the result of the closed comparison
// contract. It is never a receiver or a numeric conversion argument.
bool plain_boolean(const TypeNode& type) {
    return type.kind == ElementType::Boolean && !type.type_token && flat(type);
}

// Return the exact TypeSpec RID recorded by InterfaceImpl. A MethodImpl
// MemberRef must name this construction, not another interface of equal arity.
uint32_t contract(const Module& core, uint32_t receiver, uint32_t face,
                  const std::vector<TypeNode>& arguments, bool comparison = false) {
    const auto& t = core.tables;
    uint32_t result = 0;
    for (uint32_t row = 1; row <= t.count(9); ++row) {
        if (t.get(9, row, 0) != receiver) continue;
        const auto coded = t.get(9, row, 1);
        if ((coded & 3u) != 2) continue;
        const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (coded >> 2));
        const auto& nodes = spec.type.children;
        if (spec.type.kind != ElementType::GenericInst || nodes.size() != arguments.size() + 1 ||
            nodes.front().kind != ElementType::Class || nodes.front().type_token != face) continue;
        bool match = true;
        for (size_t i = 0; i < arguments.size(); ++i) {
            if (comparison && i == 2 && plain_boolean(nodes[i + 1]) && plain_boolean(arguments[i])) continue;
            if (!same_number(nodes[i + 1], arguments[i])) match = false;
        }
        if (!match) continue;
        if (result) throw ParseError{3, t.offset(9, row, 1), "static interface: duplicate contract"};
        result = coded >> 2;
    }
    if (!result) throw ParseError{5, t.count_offset(9), "static interface: unimplemented contract"};
    return result;
}

// The supported generic method has one invariant parameter and one direct
// constraint I<!!0>. Compare constraint identity too, independently of the
// MethodDef signature, since generic constraints are separate metadata rows.
uint32_t unary_constraint(const Module& core, const Method& method) {
    const auto& t = core.tables;
    const auto owner = ((method.token & rid_mask) << 1) | 1u;
    uint32_t parameter = 0;
    for (uint32_t row = 1; row <= t.count(42); ++row) {
        if (t.get(42, row, 2) != owner) continue;
        if (parameter || t.get(42, row, 0) || t.get(42, row, 1))
            throw ParseError{5, t.offset(42, row, 0), "static interface: unsupported generic parameter"};
        parameter = row;
    }
    if (!parameter) throw ParseError{3, method.signature_offset, "static interface: missing generic parameter"};
    uint32_t result = 0;
    for (uint32_t row = 1; row <= t.count(44); ++row) {
        if (t.get(44, row, 0) != parameter) continue;
        const auto coded = t.get(44, row, 1);
        if (result || (coded & 3u) != 2)
            throw ParseError{5, t.offset(44, row, 1), "static interface: unsupported generic constraint"};
        const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (coded >> 2), {0, 1});
        const auto& nodes = spec.type.children;
        if (spec.type.kind != ElementType::GenericInst || nodes.size() != 2 ||
            nodes[0].kind != ElementType::Class || nodes[0].type_token >> 24 != 2 ||
            !core.classes.at(nodes[0].type_token).is_interface ||
            nodes[1].kind != ElementType::MethodVar || nodes[1].variable != 0) {
            throw ParseError{5, spec.origin.signature.offset, "static interface: expected unary self constraint"};
        }
        result = nodes.front().type_token;
    }
    if (!result) throw ParseError{5, method.signature_offset, "static interface: missing self constraint"};
    return result;
}

void validate_argument(const Module& core, uint32_t face, const TypeNode& actual) {
    contract(core, numeric_type(core, actual), face, {actual});
    metadata::validate_generic_constraints(core.pe, core.tables, face, {actual});
}

bool unary_slot(const MethodSignatureReader& reader, const Method& slot) {
    const auto decl = reader.read(slot.token);
    const auto& nodes = decl.signature.children;
    return decl.generic_arity == 1 && decl.signature.calling_convention == 0x10 &&
           nodes.size() == 2 && nodes[0].kind == ElementType::Var && !nodes[0].variable &&
           nodes[1].kind == ElementType::MethodVar && !nodes[1].variable;
}

// A more specific interface can override or reabstract a default. Module's
// class index omits TypeSpec edges, so walk their local heads too. A competing
// same-name declaration on any reachable construction is conservatively
// unsupported. Never interpret an unresolved mapping as permission to fall back.
void check_default(const Module& core, const MethodSignatureReader& reader,
                   uint32_t receiver, const Method& slot) {
    const auto& t = core.tables;
    std::set<uint32_t> seen;
    std::vector<uint32_t> pending{0x02000000u | receiver};
    while (!pending.empty()) {
        const auto current = pending.back();
        pending.pop_back();
        if (!seen.insert(current).second) continue;
        if (seen.size() > 128)
            throw ParseError{7, slot.signature_offset, "static interface: default hierarchy limit"};
        const auto base = core.classes.at(current).base;
        if (base) {
            if (base >> 24 != 2)
                throw ParseError{5, slot.signature_offset, "static interface: external default base"};
            pending.push_back(base);
        }
        for (uint32_t row = 1; row <= t.count(9); ++row) {
            if (t.get(9, row, 0) != (current & rid_mask)) continue;
            const auto coded = t.get(9, row, 1);
            uint32_t parent = 0;
            if (!(coded & 3u)) {
                parent = 0x02000000u | (coded >> 2);
            } else if ((coded & 3u) == 2) {
                const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (coded >> 2),
                                                           {reader.type_arity(current), 0});
                const auto& args = spec.type.children;
                if (spec.type.kind == ElementType::GenericInst && !args.empty() &&
                    args.front().kind == ElementType::Class && args.front().type_token >> 24 == 2 &&
                    reader.type_arity(args.front().type_token) + 1 == args.size()) {
                    parent = args.front().type_token;
                }
            }
            if (!parent || !core.classes.at(parent).is_interface)
                throw ParseError{5, t.offset(9, row, 1), "static interface: unresolved default hierarchy"};
            pending.push_back(parent);
        }
    }
    for (uint32_t row = 1; row <= t.count(25); ++row) {
        if (!seen.count(0x02000000u | t.get(25, row, 0))) continue;
        const auto code = t.get(25, row, 2);
        const auto name = (code & 1u) ? t.get(10, code >> 1, 1) : t.get(6, code >> 1, 3);
        if (t.string(name) == slot.name)
            throw ParseError{4, t.offset(25, row, 2), "static interface: competing default mapping"};
    }
}

void check_body(const Module& core, const ClosedMethodSpec& call, const Method& slot,
                const Method& body, const MethodSignatureReader& reader) {
    const auto access = body.flags & 7u;
    if (!linked_static_body(body) || (access != 1 && access != 6))
        throw ParseError{5, body.signature_offset, "static interface: unavailable managed body"};
    const auto decl = reader.read(slot.token);
    const auto impl = reader.read(body.token);
    const auto& a = decl.signature;
    const auto& b = impl.signature;
    if (decl.generic_arity != call.arguments.size() || decl.generic_arity != impl.generic_arity ||
        a.calling_convention != b.calling_convention || a.required_parameter_count != b.required_parameter_count ||
        a.children.size() != b.children.size()) {
        throw ParseError{3, body.signature_offset, "static interface: incompatible body header"};
    }
    for (size_t i = 0; i < a.children.size(); ++i) {
        const auto& expected = a.children[i].kind == ElementType::Var
            ? call.declaring_arguments.at(a.children[i].variable) : a.children[i];
        const auto& actual = b.children[i];
        // Preserve MVAR positions even if the actual happens to equal the
        // receiver. An implementation taking a literal Int32 is not generic.
        // A numeric predicate can return Boolean. This does not grant
        // Boolean the status of a numeric receiver or generic argument.
        const bool predicate = i == 0 && expected.kind == ElementType::Boolean &&
            !expected.type_token && flat(expected) && flat(actual);
        if ((!predicate && !scalar(expected) && !named_value(expected) && expected.kind != ElementType::MethodVar) ||
            actual.kind != expected.kind || actual.variable != expected.variable ||
            actual.type_token != expected.type_token) {
            throw ParseError{5, actual.file_offset, "static interface: incompatible scalar slot"};
        }
    }
    if (!call.arguments.empty()) {
        const auto face = unary_constraint(core, body);
        if (unary_constraint(core, slot) != face)
            throw ParseError{3, body.signature_offset, "static interface: changed method constraint"};
        validate_argument(core, face, call.arguments.front());
    }
}

// MethodImpl and MethodSpec both reference the original open declaration.
// Compare within a single image, before substituting VAR/MVAR or reducing
// signed, unsigned and native scalar parameters to evaluation stack kinds.
bool same_open_slot(const Module& core, const Method& slot, std::string_view name, size_t offset, size_t size) {
    const auto* bytes = core.image.bytes.data();
    return name == slot.name && size == slot.signature_size &&
           !std::memcmp(bytes + offset, bytes + slot.signature_offset, size);
}

bool local_reference(const Module& core, uint32_t ref, const Method& slot) {
    const auto& t = core.tables;
    const auto sig = t.blob(t.get(10, ref, 2));
    return same_open_slot(core, slot, t.string(t.get(10, ref, 1)), sig.offset, sig.size);
}

// A previously closed MethodDef token cannot disambiguate a MemberRef in
// this image. Validate its unique open identity even for default fallback.
void check_declaration(const Module& core, const Method& slot) {
    const auto& t = core.tables;
    const auto owner = core.owners.at(slot.token) & rid_mask;
    const auto end = owner == t.count(2) ? t.count(6) + 1 : t.get(2, owner + 1, 5);
    for (auto rid = t.get(2, owner, 5); rid < end; ++rid) {
        const auto& other = definition(core, 0x06000000u | rid);
        if (other.token != slot.token &&
            same_open_slot(core, slot, other.name, other.signature_offset, other.signature_size))
            throw ParseError{3, t.offset(6, rid, 3), "static interface: duplicate open declaration"};
    }
}

// Matching the MethodImpl does not grant access to its declaration. Public
// dispatch and calls inside the declaring interface have separate policies.
const Method* direct_implementation(const Module& core, uint32_t type, uint32_t parent, const Method& slot) {
    check_declaration(core, slot);
    const auto& t = core.tables;
    const Method* selected = nullptr;
    for (uint32_t row = 1; row <= t.count(25); ++row) {
        if (t.get(25, row, 0) != type) continue;
        const auto declaration = t.get(25, row, 2);
        const auto ref = declaration >> 1;
        if (!(declaration & 1u) || t.get(10, ref, 0) != ((parent << 3) | 4u) ||
            !local_reference(core, ref, slot)) continue;
        const auto body = t.get(25, row, 1);
        if (selected || (body & 1u))
            throw ParseError{3, t.offset(25, row, 1), "static interface: duplicate or indirect body"};
        selected = &definition(core, 0x06000000u | (body >> 1));
        if (core.owners.at(selected->token) != (0x02000000u | type))
            throw ParseError{3, t.offset(25, row, 1), "static interface: foreign implementation owner"};
    }
    return selected;
}

}  // namespace

void validate_static_interface_constraints(const Module& core, const Method& target, ElementType argument) {
    if (!linked_core_module(core) || &definition(core, target.token) != &target)
        throw ParseError{4, target.signature_offset, "static interface: foreign method"};
    if (!linked_static_body(target) || core.classes.at(core.owners.at(target.token)).generic ||
        MethodSignatureReader(core.pe, core.tables).read(target.token).generic_arity != 1)
        throw ParseError{5, target.signature_offset, "static interface: expected unary generic body"};
    validate_argument(core, unary_constraint(core, target), element(argument));
}

namespace {
struct CheckedBinaryOperator {
    std::string_view owner;
    std::string_view checked;
    std::string_view operation;
};

const CheckedBinaryOperator* checked_binary_operator(std::string_view name) {
    static constexpr CheckedBinaryOperator contracts[] = {
        {"IAdditionOperators`3", "op_CheckedAddition", "op_Addition"},
        {"ISubtractionOperators`3", "op_CheckedSubtraction", "op_Subtraction"},
        {"IMultiplyOperators`3", "op_CheckedMultiply", "op_Multiply"},
        {"IDivisionOperators`3", "op_CheckedDivision", "op_Division"},
    };
    for (const auto& contract : contracts)
        if (name == contract.checked) return &contract;
    return nullptr;
}

enum class OrderSlot { None, Default, Comparison, FloatingComparison, Operator };

const CheckedBinaryOperator* checked_slot(const Method& method) {
    const auto* contract = checked_binary_operator(method.name);
    constexpr std::string_view prefix = "System.Numerics.";
    const std::string_view type = method.type;
    return contract && type.substr(0, prefix.size()) == prefix && type.substr(prefix.size()) == contract->owner
        ? contract : nullptr;
}

bool order_method(const Method& method) {
    return method.type == "System.Numerics.INumber`1" &&
           (method.name == "MaxNative" || method.name == "MinNative" || method.name == "ClampNative");
}

bool integer_order_scope(const Method& method, const LinkedArguments& args) {
    const auto& types = args.declaring;
    if (types.empty() || !args.method.empty() || !args.enum_types.empty()) return false;
    const auto element = static_cast<ElementType>(types.front());
    if (!integer_order_type(element) && !(element == ElementType::Char && checked_slot(method))) return false;
    if (types.size() == 1) return order_method(method);
    return types.size() == 3 && types[0] == types[1] && types[0] == types[2] && checked_slot(method);
}

bool check_operator(const Module& core, const ClosedMethodSpec& call, const Method& slot,
                    const TypeNode& receiver) {
    using Op = generic_number::Op;
    Kind value = Kind::Void;
    if (named_value(receiver)) {
        const auto name = core.tables.string(core.tables.get(2, numeric_type(core, receiver), 1));
        if (name == "Decimal") value = Kind::Decimal;
        else if (name == "Int128") value = Kind::Int128Bits;
        else if (name == "UInt128") value = Kind::UInt128Bits;
        else throw ParseError{5, slot.signature_offset, "static arithmetic: unsupported named receiver"};
    }
    const auto* member = generic_number::integer_projection(slot.name, value);
    if (!member) throw ParseError{5, slot.signature_offset, "static arithmetic: unsupported numeric slot"};
    // Virtual numeric functions can have general defaults in the interface. This
    // path accepts only real MethodImpl bodies for them; their defaults are
    // neither executed nor interpreted as an implementation of a missing slot.
    const bool checked = member->name.substr(0, 10) == "op_Checked";
    const bool special = member->name.substr(0, 3) == "op_" || member->name.substr(0, 4) == "get_";
    const bool number = member->owner == "INumber`1";
    const bool has_default = number || checked || member->op == Op::RotateLeft || member->op == Op::RotateRight ||
        member->op == Op::AllBitsSet || member->op == Op::MultiplyAddEstimate;
    constexpr std::string_view prefix = "System.Numerics.";
    const std::string_view type = slot.type;
    const auto& args = call.declaring_arguments;
    if (type.substr(0, prefix.size()) != prefix || type.substr(prefix.size()) != member->owner ||
        !call.arguments.empty() ||
        (value == Kind::Void && !integer_order_type(receiver.kind) && (number || receiver.kind != ElementType::Char)) ||
        args.size() != metadata::numeric_interface_arity(member->owner) ||
        ((slot.flags & 0x400u) != 0) == has_default || ((slot.flags & 0x800u) != 0) != special ||
        ((!has_default || checked) && (slot.local_signature || slot.local_count || slot.has_sections)))
        throw ParseError{5, slot.signature_offset, "static arithmetic: invalid operator declaration"};
    Shape signature(core, {slot.signature_offset, slot.signature_size});
    if (!generic_number::shape_matches(signature, *member, static_cast<uint8_t>(member->signature.size() - 1)))
        throw ParseError{5, slot.signature_offset, "static arithmetic: invalid open operator signature"};
    for (unsigned i = 0; i < args.size(); ++i) {
        const auto tag = generic_number::interface_argument(*member, i, static_cast<uint8_t>(receiver.kind));
        const auto token = tag == static_cast<uint8_t>(ElementType::ValueType) ? receiver.type_token : 0u;
        if (args[i].kind != static_cast<ElementType>(tag) || args[i].type_token != token || !flat(args[i]))
            throw ParseError{5, args[i].file_offset, "static arithmetic: invalid operator argument"};
    }
    return metadata::numeric_comparison(member->owner);
}

void check_order_slot(const Module& core, const ClosedMethodSpec& call, const Method& slot,
                      const TypeNode& receiver, OrderSlot order) {
    const bool floating = order == OrderSlot::FloatingComparison;
    const bool comparison = floating || order == OrderSlot::Comparison;
    const bool permitted = floating ? receiver.kind == ElementType::R4 || receiver.kind == ElementType::R8
                                    : integer_order_type(receiver.kind);
    // Check open positions before projection. With !0 == !1 the closed
    // signature cannot detect switched variables or literal operands.
    constexpr uint8_t binary[] = {0, 2, 0x13, 0, 0x13, 0, 0x13, 0};
    constexpr uint8_t ternary[] = {0, 3, 0x13, 0, 0x13, 0, 0x13, 0, 0x13, 0};
    constexpr uint8_t predicate[] = {0, 2, 0x13, 2, 0x13, 0, 0x13, 1};
    const bool clamp = !comparison && slot.name == "ClampNative";
    const auto* shape = comparison ? predicate : clamp ? ternary : binary;
    const auto size = clamp ? sizeof(ternary) : sizeof(binary);
    const auto& args = call.declaring_arguments;
    if (!call.arguments.empty() || !permitted ||
        !same_number(args.front(), receiver) || slot.signature_size != size ||
        std::memcmp(core.image.bytes.data() + slot.signature_offset, shape, size))
        throw ParseError{5, slot.signature_offset, "static order: invalid open signature"};
    if (comparison) {
        if (args.size() != 3 || !same_number(args[1], receiver) || !plain_boolean(args[2]) ||
            slot.type != "System.Numerics.IComparisonOperators`3" || !(slot.flags & 0x400u) ||
            (slot.name != "op_GreaterThan" && slot.name != "op_LessThan"))
            throw ParseError{5, slot.signature_offset, "static order: unsupported comparison"};
    } else if (args.size() != 1 || !order_method(slot) || (slot.flags & 0x400u) ||
               slot.local_signature || slot.local_count || slot.has_sections) {
        throw ParseError{5, slot.signature_offset, "static order: unsupported interface default"};
    }
}

const Method& physical_target(const Module& core, const ClosedMethodSpec& call, const TypeNode& receiver,
                              bool allow_named, OrderSlot order = OrderSlot::None) {
    const auto at = call.origin.signature.offset;
    // A one-step path cannot erase a type on a base edge. The named
    // value may be the method argument or the exact closed self receiver.
    const bool direct_value = allow_named && call.hierarchy.size() == 1 && call.arguments.size() == 1 &&
        (named_value(call.arguments.front()) ||
         (scalar(call.arguments.front()) && named_value(receiver) && call.declaring_arguments.size() == 1 &&
          same_number(call.declaring_arguments.front(), receiver)));
    const bool named_operator = allow_named && order == OrderSlot::Operator && named_value(receiver) &&
        call.hierarchy.size() == 1 && call.arguments.empty() && !call.declaring_arguments.empty() &&
        same_number(call.declaring_arguments.front(), receiver);
    if (!linked_core_module(core) || call.target_mvid != core.image.mvid ||
        call.target_assembly != core.image.assembly_identity || call.referenced_type != call.declaring_type ||
        call.referenced_module != call.declaring_module || call.arguments_from_source ||
        !call.declaring_origins.empty() || (call.hierarchy_has_non_scalar && !direct_value && !named_operator)) {
        throw ParseError{4, at, "static interface: wrong declaration identity"};
    }
    if (!call.hierarchy.empty() &&
        (call.hierarchy.size() != 1 || call.hierarchy.front().module != call.declaring_module ||
         call.hierarchy.front().type_rid != (call.declaring_type & rid_mask))) {
        throw ParseError{4, at, "static interface: indirect declaration path"};
    }
    const auto& slot = definition(core, call.method_token);
    if (core.owners.at(slot.token) != call.declaring_type)
        throw ParseError{4, at, "static interface: wrong declaration owner"};
    const auto& owner = core.classes.at(call.declaring_type);
    const auto& t = core.tables;
    const MethodSignatureReader reader(core.pe, t);
    const auto arity = reader.type_arity(call.declaring_type);
    if (!owner.is_interface || owner.enclosing || (owner.attributes & 7u) != 1 || !arity || arity > 8 ||
        arity != call.declaring_arguments.size() || call.arguments.size() > 1 ||
        (slot.flags & ~0x0c80u) != 0x56u || (slot.impl_flags & ~0x348u) ||
        ((slot.flags & 0x400u) ? (slot.rva || slot.il_size) : (!slot.rva || !slot.il_size))) {
        throw ParseError{5, slot.signature_offset, "static interface: unsupported static virtual slot"};
    }
    bool comparison = order == OrderSlot::Comparison || order == OrderSlot::FloatingComparison;
    if (order == OrderSlot::Operator) {
        comparison = check_operator(core, call, slot, receiver);
    } else if (order != OrderSlot::None) {
        check_order_slot(core, call, slot, receiver, order);
    }
    for (const auto& arg : call.declaring_arguments) {
        if (comparison && plain_boolean(arg)) continue;
        if (!scalar(arg) && !(allow_named && named_value(arg)))
            throw ParseError{5, arg.file_offset, "static interface: unsupported declaring argument"};
    }
    if (!call.arguments.empty() && !scalar(call.arguments.front()) &&
        !(allow_named && named_value(call.arguments.front())))
        throw ParseError{5, at, "static interface: unsupported method argument"};
    const auto type = numeric_type(core, receiver);
    const auto parent = contract(core, type, call.declaring_type, call.declaring_arguments, comparison);
    metadata::validate_generic_method_constraints(core.pe, t, slot.token, call.declaring_arguments, call.arguments);

    const Method* selected = direct_implementation(core, type, parent, slot);
    if (order == OrderSlot::Default || (order == OrderSlot::Operator && !selected && checked_slot(slot))) {
        if (selected) throw ParseError{5, at, "static order: default is overridden"};
        check_default(core, reader, type, slot);
        return slot;
    }
    if (!selected) {
        if ((slot.flags & 0x400u) || arity != 1 || call.arguments.size() != 1 ||
            !same_number(call.declaring_arguments.front(), receiver) ||
            !unary_slot(reader, slot) || unary_constraint(core, slot) != call.declaring_type) {
            throw ParseError{4, at, "static interface: missing direct MethodImpl"};
        }
        check_default(core, reader, type, slot);
        validate_argument(core, call.declaring_type, call.arguments.front());
        return slot;
    }
    check_body(core, call, slot, *selected, reader);
    return *selected;
}
}  // namespace

LinkedTarget integer_operator_target(const Module& core, const ClosedMethodSpec& call) {
    if (call.declaring_arguments.empty())
        throw ParseError{5, call.origin.signature.offset, "static arithmetic: missing receiver"};
    const auto& receiver = call.declaring_arguments.front();
    const auto kind = receiver.kind;
    const auto& method = physical_target(core, call, receiver, named_value(receiver), OrderSlot::Operator);
    LinkedTarget target{&core.image, &method, {}};
    if (method.token == call.method_token)
        target.arguments.declaring.assign(3, static_cast<uint8_t>(kind));
    return target;
}

LinkedTarget floating_order_target(const Module& core, const ClosedMethodSpec& call, ElementType receiver) {
    const auto& slot = definition(core, call.method_token);
    const auto type = element(receiver);
    if ((receiver != ElementType::R4 && receiver != ElementType::R8) || !call.arguments.empty() ||
        call.declaring_arguments.empty() || !same_number(call.declaring_arguments.front(), type))
        throw ParseError{5, slot.signature_offset, "invalid floating order receiver"};
    if (slot.name == "IsNaN") {
        constexpr uint8_t predicate[] = {0, 1, 2, 0x13, 0};
        if (slot.type != "System.Numerics.INumberBase`1" || call.declaring_arguments.size() != 1 ||
            !(slot.flags & 0x400u) || slot.signature_size != sizeof(predicate) ||
            std::memcmp(core.image.bytes.data() + slot.signature_offset, predicate, sizeof(predicate)))
            throw ParseError{5, slot.signature_offset, "invalid floating predicate"};
        return static_interface_target(core, call, receiver);
    }
    const auto& method = physical_target(core, call, type, false, OrderSlot::FloatingComparison);
    return {&core.image, &method, {}};
}

LinkedTarget native_order_target(const Module& core, const ClosedMethodSpec& call) {
    if (call.declaring_arguments.size() != 1)
        throw ParseError{5, call.origin.signature.offset, "static order: expected one declaring argument"};
    const auto receiver = call.declaring_arguments.front().kind;
    const auto& slot = physical_target(core, call, element(receiver), false, OrderSlot::Default);
    return {&core.image, &slot, {{static_cast<uint8_t>(receiver)}, {}}};
}

bool native_order_body(const Module& core, const Method& method, const LinkedArguments& arguments) {
    if (!integer_order_scope(method, arguments) ||
        !linked_core_module(core) || &definition(core, method.token) != &method) return false;
    ClosedMethodSpec call{};
    call.target_mvid = core.image.mvid;
    call.target_assembly = core.image.assembly_identity;
    call.referenced_type = call.declaring_type = core.owners.at(method.token);
    call.method_token = method.token;
    for (auto tag : arguments.declaring) call.declaring_arguments.push_back(element(static_cast<ElementType>(tag)));
    const auto target = checked_slot(method) ? integer_operator_target(core, call) : native_order_target(core, call);
    return target.method == &method && target.arguments == arguments;
}

bool native_order_frame(const LinkedFunction& body) {
    const auto& fn = body.function;
    return fn.method && integer_order_scope(*fn.method, body.arguments) && body.module &&
           fn.origin == &body.module->image && linked_core_module(*body.module);
}

namespace {
// A local call on the exceptional path specializes a generic Math method
// with the interface's !0. Never substitute a literal of the same width.
NativeOrderDependency order_throw(const Module& core, uint32_t token, const TypeNode& actual) {
    const auto spec = metadata::read_method_spec(core.pe, core.tables, token, {1, 0});
    if (spec.method_token >> 24 != 6 || spec.arguments.size() != 1 ||
        spec.arguments.front().kind != ElementType::Var || spec.arguments.front().variable)
        throw ParseError{5, spec.origin.signature.offset, "static order: invalid helper specialization"};
    const auto& method = definition(core, spec.method_token);
    constexpr uint8_t shape[] = {0x10, 1, 2, 1, 0x1e, 0, 0x1e, 0};
    if (method.type != "System.Math" || method.name != "ThrowMinMaxException" ||
        core.classes.at(core.owners.at(method.token)).generic || !linked_static_body(method) ||
        !linked_module_access(method, false) || method.signature_size != sizeof(shape) ||
        std::memcmp(core.image.bytes.data() + method.signature_offset, shape, sizeof(shape)))
        throw ParseError{5, method.signature_offset, "static order: invalid helper method"};
    check_declaration(core, method);
    metadata::validate_generic_method_constraints(core.pe, core.tables, method.token, {}, {actual});
    return {&method, {}, static_cast<uint8_t>(actual.kind)};
}
}  // namespace

NativeOrderDependency native_order_dependency(const LinkedFunction& body, const Instruction& ins) {
    if (!native_order_frame(body) || ins.op != 0x28)
        throw ParseError{5, 0, "static order: invalid call"};
    const auto& core = *body.module;
    const auto& t = core.tables;
    const auto actual = element(static_cast<ElementType>(body.arguments.declaring.front()));
    const bool clamp = body.function.method->name == "ClampNative";
    if (clamp && !ins.constraint && ins.operand >> 24 == 43) return order_throw(core, ins.operand, actual);
    if (ins.constraint >> 24 != 27 || ins.operand >> 24 != 10)
        throw ParseError{5, 0, "static order: invalid constrained call"};
    const auto* arithmetic = checked_slot(*body.function.method);
    const metadata::GenericScope scope{arithmetic ? 3u : 1u, 0};
    const auto receiver = metadata::read_type_spec(core.pe, t, ins.constraint, scope);
    const auto parent = t.get(10, ins.operand & rid_mask, 0);
    if (receiver.type.kind != ElementType::Var || receiver.type.variable || (parent & 7u) != 4)
        throw ParseError{5, receiver.type.file_offset, "static order: missing self variable"};
    const auto owner = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), scope);
    const auto& args = owner.type.children;
    const bool nested = clamp && args.size() == 2 && args[0].type_token == body.function.owner;
    if (owner.type.kind != ElementType::GenericInst || (!nested && args.size() != 4) ||
        args[0].kind != ElementType::Class || args[0].type_token >> 24 != 2 ||
        args[1].kind != ElementType::Var || args[1].variable)
        throw ParseError{5, owner.type.file_offset, "static order: invalid open interface owner"};
    if (arithmetic) {
        // Preserve !0, !1 and !2 even though all three project to the same CLI tag.
        if (args[0].type_token != body.function.owner || args[2].kind != ElementType::Var ||
            args[2].variable != 1 || args[3].kind != ElementType::Var || args[3].variable != 2)
            throw ParseError{5, owner.type.file_offset, "static arithmetic: invalid open operator owner"};
    } else if (!nested && (args[2].kind != ElementType::Var || args[2].variable || !plain_boolean(args[3]))) {
        throw ParseError{5, owner.type.file_offset, "static order: invalid comparison owner"};
    }

    // Local closure records only its origin. Check the local TypeDef and
    // originating image before adding the target identity used by dispatch.
    const std::vector<TypeNode> declaring(scope.type_arity, actual);
    auto slot = metadata::close_method_spec(core.pe, t, ins.operand, declaring, {});
    if (slot.origin.mvid != core.image.mvid || slot.origin.token != ins.operand ||
        slot.referenced_type != args[0].type_token || slot.declaring_type != args[0].type_token)
        throw ParseError{4, owner.type.file_offset, "static order: foreign interface declaration"};
    slot.target_mvid = core.image.mvid;
    slot.target_assembly = core.image.assembly_identity;
    if (arithmetic) {
        const auto& plain = definition(core, slot.method_token);
        if (plain.name != arithmetic->operation || plain.type != body.function.method->type)
            throw ParseError{5, plain.signature_offset, "static arithmetic: unrelated nested slot"};
        return {&physical_target(core, slot, actual, false, OrderSlot::Operator), {}};
    }
    if (!nested) return {&physical_target(core, slot, actual, false, OrderSlot::Comparison), {}};
    const auto dependency = native_order_target(core, slot);
    if (dependency.method == body.function.method || !(dependency.arguments == body.arguments))
        throw ParseError{5, owner.type.file_offset, "static order: invalid nested default"};
    return {dependency.method, dependency.arguments};
}

bool valid_native_order_call(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    const auto* target = edge.target;
    if (!target || edge.kind != LinkedKind::Call || edge.service || edge.field != LinkedField::None ||
        edge.element || edge.exception || !edge.text.empty() || !edge.data.empty() || !body.bindings ||
        target->bindings != body.bindings || target->module != body.module || target->borrow ||
        target->receiver != Type{} || !target->enum_slots.empty())
        return false;
    const auto selected = native_order_dependency(body, ins);
    const auto& core = *body.module;
    const auto& fn = target->function;
    const auto tag = body.arguments.declaring.front();
    if (fn.origin != &core.image || fn.method != selected.method || fn.owner != core.owners.at(fn.method->token) ||
        target->scope.image != &core.image || target->scope.entry != fn.method->token ||
        !(target->arguments == selected.arguments) || target->slots.parameters != std::vector<uint8_t>(2, tag))
        return false;
    if (!selected.arguments.empty())
        return target->slots.result == tag && valid_linked_closure(*target) &&
               indirect::equal(fn.signature, edge.signature);
    LinkedSignature expected;
    const auto result = checked_slot(*body.function.method) ? tag : selected.specialization ? 1 : 2;
    return body.bindings->signature(core.image, *fn.method, selected.specialization, true, expected) &&
           !expected.signature.instance && expected.result == result &&
           target->slots.result == expected.result && target->slots.parameters == expected.parameters &&
           indirect::equal(expected.signature, fn.signature) && indirect::equal(expected.signature, edge.signature) &&
           indirect::equal(expected.signature, target->slots.signature);
}

LinkedTarget static_interface_target(const Module& core, const ClosedMethodSpec& call, ElementType receiver) {
    const auto& selected = physical_target(core, call, element(receiver), false);
    LinkedTarget result{&core.image, &selected, {}};
    if (selected.token == call.method_token) result.arguments.declaring.push_back(static_cast<uint8_t>(receiver));
    for (const auto& arg : call.arguments) result.arguments.method.push_back(static_cast<uint8_t>(arg.kind));
    return result;
}

const Method& numeric_interface_target(const Module& core, const ClosedMethodSpec& declaration,
                                       const TypeNode& receiver) {
    return physical_target(core, declaration, receiver, true);
}

void validate_same_type_interface_target(const Module& core, const LinkedTarget& target,
                                         ElementType receiver, std::string_view slot_name) {
    if (!linked_core_module(core) || target.image != &core.image || !target.method || target.inherited ||
        !target.arguments.enum_types.empty() || target.arguments.method.size() != 1 ||
        target.arguments.method.front() != static_cast<uint8_t>(receiver) || primitive(receiver).empty() ||
        &definition(core, target.method->token) != target.method) {
        throw ParseError{5, 0, "static interface: invalid self conversion"};
    }
    const auto& body = *target.method;
    const MethodSignatureReader reader(core.pe, core.tables);
    if (reader.method_scope(body.token).method_arity != 1)
        throw ParseError{5, body.signature_offset, "static interface: expected a unary conversion"};
    const auto face = unary_constraint(core, body);
    const Method* slot = nullptr;
    for (const auto& candidate : core.image.methods) {
        if (candidate.name != slot_name || core.owners.at(candidate.token) != face ||
            !unary_slot(reader, candidate)) continue;
        if (slot) throw ParseError{5, candidate.signature_offset, "static interface: ambiguous conversion"};
        slot = &candidate;
    }
    if (!slot || unary_constraint(core, *slot) != face)
        throw ParseError{5, body.signature_offset, "static interface: missing self conversion slot"};
    ClosedMethodSpec call{};
    call.target_mvid = core.image.mvid;
    call.target_assembly = core.image.assembly_identity;
    call.referenced_type = call.declaring_type = face;
    call.method_token = slot->token;
    TypeNode actual;
    actual.kind = receiver;
    call.declaring_arguments = call.arguments = {actual};
    const auto expected = static_interface_target(core, call, receiver);
    if (expected.method != &body || !(expected.arguments == target.arguments))
        throw ParseError{5, body.signature_offset, "static interface: wrong self conversion target"};
}

namespace {

bool integer(ElementType type) {
    return (type >= ElementType::Char && type <= ElementType::U8) ||
           type == ElementType::NativeInt || type == ElementType::NativeUInt;
}

// Equal CLI signatures do not make these three checked and unchecked
// contracts interchangeable. The entry selects both expected call names.
struct ConversionNames {
    std::string_view entry;
    std::string_view from;
    std::string_view to;
};

ConversionNames conversion_names(IntegerConversionMode mode) {
    switch (mode) {
    case IntegerConversionMode::Checked:
        return {"CreateChecked", "TryConvertFromChecked", "TryConvertToChecked"};
    case IntegerConversionMode::Saturating:
        return {"CreateSaturating", "TryConvertFromSaturating", "TryConvertToSaturating"};
    case IntegerConversionMode::Truncating:
        return {"CreateTruncating", "TryConvertFromTruncating", "TryConvertToTruncating"};
    default:
        throw ParseError{5, 0, "conversion: unsupported conversion mode"};
    }
}

const Method& conversion_slot(const Module& core, std::string_view name) {
    const Method* result = nullptr;
    for (const auto& method : core.image.methods) {
        if (method.name != name || method.type != "System.Numerics.INumberBase`1") continue;
        const auto face = core.owners.at(method.token);
        const auto rid = face & rid_mask;
        const auto& t = core.tables;
        if (result || core.classes.at(face).enclosing ||
            t.string(t.get(2, rid, 1)) != "INumberBase`1" || t.string(t.get(2, rid, 2)) != "System.Numerics")
            throw ParseError{4, method.signature_offset, "conversion: ambiguous static interface slot"};
        result = &method;
    }
    if (!result) throw ParseError{4, 0, "conversion: missing static interface slot"};
    return *result;
}

// Check the open Boolean TryConvert<X>(input, out output) signature, including
// VAR vs MVAR. Out is a Param flag, not part of the signature blob.
void check_try_method(const Module& core, const MethodSignatureReader& reader, const Method& method,
                      uint32_t face, const TypeNode& self, bool from) {
    const auto sig = reader.read(method.token);
    const auto& nodes = sig.signature.children;
    const auto input = from ? ElementType::MethodVar : self.kind;
    const auto output = from ? self.kind : ElementType::MethodVar;
    const bool declaration = self.kind == ElementType::Var;
    if ((declaration ? (method.flags != 0x04d4u || method.impl_flags || method.rva || method.il_size)
                     : (!linked_static_body(method) || method.flags != 0x0091u)) ||
        sig.generic_arity != 1 || sig.signature.calling_convention != 0x10 ||
        nodes.size() != 3 || nodes[0].kind != ElementType::Boolean ||
        nodes[1].kind != input || nodes[1].variable || nodes[1].type_token != (from ? 0 : self.type_token) ||
        nodes[2].kind != ElementType::ByRef ||
        nodes[2].children.size() != 1 || nodes[2].children.front().kind != output ||
        nodes[2].children.front().type_token != (from ? self.type_token : 0) ||
        nodes[2].children.front().variable || unary_constraint(core, method) != face) {
        throw ParseError{5, method.signature_offset, "conversion: incompatible generic helper"};
    }
    const auto& t = core.tables;
    const auto rid = method.token & rid_mask;
    const auto begin = t.get(6, rid, 5);
    const auto end = rid == t.count(6) ? t.count(8) + 1 : t.get(6, rid + 1, 5);
    if (end != begin + 2 || t.get(8, begin, 1) != 1 || t.get(8, begin, 0) ||
        t.get(8, begin + 1, 1) != 2 || t.get(8, begin + 1, 0) != 2) {
        throw ParseError{5, t.offset(6, rid, 5), "conversion: expected out second parameter"};
    }
}

const Method* conversion_edge(const Module& core, const MethodSignatureReader& reader, const Method& entry,
                               const Instruction& call, uint32_t face, const TypeNode& self,
                               const TypeNode& argument, const ConversionNames& names, bool from) {
    const auto& t = core.tables;
    const auto at = entry.il_offset + call.il;
    const auto scope = reader.method_scope(entry.token);
    const auto spec = metadata::read_method_spec(core.pe, t, call.operand, scope);
    const auto actual = from ? ElementType::MethodVar : (scope.type_arity ? ElementType::Var : argument.kind);
    if (call.tail || spec.arguments.size() != 1 || spec.arguments.front().kind != actual ||
        spec.arguments.front().variable ||
        spec.arguments.front().type_token != (from || scope.type_arity ? 0 : argument.type_token)) {
        throw ParseError{5, at, "conversion: wrong helper instantiation"};
    }
    const auto owner = numeric_type(core, self);
    const Method* body = nullptr;
    if (from && !scope.type_arity) {
        // The ordinary implementation calls its own private helper directly,
        // bypassing the explicit interface forwarding method.
        body = &definition(core, spec.method_token);
        // Decimal has a distinct checked implementation but shares its
        // unchecked helper. The binary floating types share all three.
        const bool decimal = named_value(self) && t.string(t.get(2, owner, 1)) == "Decimal";
        const bool shared = binary_float(core, self) || (decimal && names.entry != "CreateChecked");
        if (call.constraint || core.owners.at(body->token) != (0x02000000u | owner) ||
            body->name != (shared ? "TryConvertFrom" : names.from)) {
            throw ParseError{5, at, "conversion: wrong private helper"};
        }
    } else {
        const auto& slot = conversion_slot(core, from ? names.from : names.to);
        const auto variable = from ? ElementType::Var : ElementType::MethodVar;
        const auto ref = spec.method_token & rid_mask;
        if (core.owners.at(slot.token) != face || spec.method_token >> 24 != 10 ||
            !local_reference(core, ref, slot) || call.constraint >> 24 != 27)
            throw ParseError{5, at, "conversion: wrong constrained helper"};
        const auto constraint = metadata::read_type_spec(core.pe, t, call.constraint, scope);
        const auto parent = t.get(10, ref, 0);
        if (constraint.type.kind != variable || constraint.type.variable || (parent & 7u) != 4)
            throw ParseError{5, at, "conversion: wrong constrained receiver"};
        const auto spec_type = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), scope);
        const auto& nodes = spec_type.type.children;
        if (spec_type.type.kind != ElementType::GenericInst || nodes.size() != 2 ||
            nodes.front().kind != ElementType::Class || nodes.front().type_token != face ||
            nodes.back().kind != variable || nodes.back().variable)
            throw ParseError{5, at, "conversion: invalid helper parent"};
        check_try_method(core, reader, slot, face, element(ElementType::Var), from);
        const auto closed = contract(core, owner, face, {self});
        body = direct_implementation(core, owner, closed, slot);
        if (!body) throw ParseError{4, at, "conversion: missing helper MethodImpl"};
    }
    check_try_method(core, reader, *body, face, self, from);
    return body;
}

}  // namespace

CheckedConversionTargets checked_conversion_targets(const Module& core, ElementType source,
                                                     ElementType destination) {
    return integer_conversion_targets(core, source, destination, IntegerConversionMode::Checked);
}

IntegerConversionTargets integer_conversion_targets(const Module& core, ElementType source,
                                                    ElementType destination, IntegerConversionMode mode) {
    if (!linked_core_module(core) || !integer(source) || !integer(destination) ||
        (mode == IntegerConversionMode::Checked && source == destination))
        throw ParseError{5, 0, "conversion: unsupported integer conversion pair"};
    return scalar_conversion_targets(core, source, destination, mode);
}

ScalarConversionTargets scalar_conversion_targets(const Module& core, ElementType source,
                                                  ElementType destination, IntegerConversionMode mode) {
    if (primitive(source).empty() || primitive(destination).empty())
        throw ParseError{5, 0, "conversion: unsupported scalar conversion pair"};
    const auto calls = numeric_conversion_targets(core, element(source), element(destination), mode);
    const auto src = static_cast<uint8_t>(source), dst = static_cast<uint8_t>(destination);
    ScalarConversionTargets result;
    result.entry = {calls.image, calls.entry, {{}, {src}}};
    if (calls.default_entry) result.entry.arguments.declaring.push_back(dst);
    result.from = {calls.image, calls.from, {{}, {src}}};
    result.to = {calls.image, calls.to, {{}, {dst}}};
    if (calls.to_helper) result.to_helper = {calls.image, calls.to_helper, result.to.arguments};
    result.from_operand = calls.from_operand;
    result.to_operand = calls.to_operand;
    result.to_helper_operand = calls.to_helper_operand;
    return result;
}

NumericConversionTargets numeric_conversion_targets(const Module& core, const TypeNode& src,
                                                     const TypeNode& dst, IntegerConversionMode mode) {
    if (!linked_core_module(core)) throw ParseError{5, 0, "conversion: expected CoreLib"};
    const auto names = conversion_names(mode);
    NumericConversionTargets targets;
    targets.image = &core.image;
    targets.source_type = 0x02000000u | numeric_type(core, src);
    targets.destination_type = 0x02000000u | numeric_type(core, dst);
    targets.source = src;
    targets.destination = dst;
    const auto& slot = conversion_slot(core, names.entry);
    const auto face = core.owners.at(slot.token);
    const MethodSignatureReader reader(core.pe, core.tables);
    if (!unary_slot(reader, slot) || unary_constraint(core, slot) != face)
        throw ParseError{5, slot.signature_offset, "conversion: invalid integer conversion slot"};
    ClosedMethodSpec decl{};
    decl.target_mvid = core.image.mvid;
    decl.target_assembly = core.image.assembly_identity;
    decl.referenced_type = decl.declaring_type = face;
    decl.method_token = slot.token;
    decl.declaring_arguments = {dst};
    decl.arguments = {src};
    // Validates both I<TDestination> and I<TSource> before either is reused as
    // a helper constraint. The two edge instantiations reverse these roles.
    targets.entry = &physical_target(core, decl, dst, true);
    targets.default_entry = targets.entry == &slot;
    Function function;
    function.method = targets.entry;
    function.origin = &core.image;
    function.owner = core.owners.at(function.method->token);
    decode(core, function);
    for (const auto& ins : function.code) {
        if (ins.op != 0x28 || (ins.operand >> 24) != 43) continue;
        if (!targets.from_operand) {
            targets.from = conversion_edge(core, reader, *function.method, ins, face, dst, src, names, true);
            targets.from_operand = ins.operand;
        } else if (!targets.to_operand) {
            targets.to = conversion_edge(core, reader, *function.method, ins, face, src, dst, names, false);
            targets.to_operand = ins.operand;
        } else {
            throw ParseError{5, function.method->il_offset + ins.il, "conversion: extra generic call"};
        }
    }
    if (!targets.to_operand)
        throw ParseError{5, function.method->il_offset, "conversion: missing generic helper"};
    if ((binary_float(core, src) || named_value(src)) && mode != IntegerConversionMode::Checked) {
        Function bridge;
        bridge.method = targets.to;
        bridge.origin = &core.image;
        bridge.owner = core.owners.at(bridge.method->token);
        decode(core, bridge);
        const auto scope = reader.method_scope(bridge.method->token);
        for (const auto& ins : bridge.code) {
            if (ins.op != 0x28) continue;
            const auto at = bridge.method->il_offset + ins.il;
            if (ins.constraint || ins.tail || (ins.operand >> 24) != 43 || targets.to_helper_operand)
                throw ParseError{5, at, "conversion: invalid forwarding call"};
            const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, scope);
            const auto& helper = definition(core, spec.method_token);
            if (spec.arguments.size() != 1 || spec.arguments.front().kind != ElementType::MethodVar ||
                spec.arguments.front().variable || helper.name != "TryConvertTo" ||
                core.owners.at(helper.token) != bridge.owner)
                throw ParseError{5, at, "conversion: wrong forwarding helper"};
            check_try_method(core, reader, helper, face, src, false);
            targets.to_helper = &helper;
            targets.to_helper_operand = ins.operand;
        }
        if (!targets.to_helper_operand)
            throw ParseError{5, bridge.method->il_offset, "conversion: missing forwarding call"};
    }
    return targets;
}

}  // namespace novaclr::vm::typed
