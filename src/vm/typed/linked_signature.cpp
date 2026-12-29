#include "vm/typed/linked_signature.h"
#include "vm/typed/linked_composite.h"
#include "vm/typed/linked_integer_closure.h"
#include "vm/typed/interpolation_reference.h"
#include "vm/typed/struct_field_borrow.h"

#include "metadata/assembly_refs.h"
#include "metadata/member_ref.h"
#include "metadata/type_spec.h"
#include "vm/typed/indirect.h"
#include "vm/typed/custom_exception.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/linked_scalar.h"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <string_view>
#include <utility>

namespace novaclr::vm::typed {
namespace {

using Element = metadata::ElementType;
constexpr size_t max_parameters = 32;
constexpr size_t max_arguments_per_scope = 8;

bool scalar(Element element) {
    return (element >= Element::Boolean && element <= Element::R8) ||
           element == Element::NativeInt || element == Element::NativeUInt;
}

struct Arguments {
    const uint8_t* tags = nullptr;
    size_t size = 0;

    bool valid(bool pairs, bool shapes) const {
        if (size > max_arguments_per_scope) return false;
        for (size_t i = 0; i < size; ++i) {
            if (shapes && (tags[i] == linked_composite || linked_vector_kind(tags[i]) != Kind::Void)) continue;
            if (!scalar(static_cast<Element>(tags[i])) && !(pairs && linked_record_arity(tags[i]))) return false;
        }
        return true;
    }
};

Arguments arguments(const std::vector<uint8_t>& tags) {
    return {tags.data(), tags.size()};
}

struct Closure {
    Arguments declaring;
    Arguments method;
    bool pairs = false;
    // Only a checked definition in its own catalog may supply a named
    // GenericInst slot. A bare signature blob never identifies a TypeRef.
    const Module* module = nullptr;
    const LinkedModules* bindings = nullptr;
    const LinkedArguments* closed = nullptr;
    std::vector<LinkedEnumSlot>* names = nullptr;

    bool valid() const {
        const bool shapes = module && closed && bindings;
        if (!declaring.valid(pairs, shapes) || !method.valid(pairs, shapes)) return false;
        if (shapes) {
            for (size_t i = 0; i < declaring.size + method.size; ++i) {
                const auto tag = i < declaring.size ? declaring.tags[i] : method.tags[i - declaring.size];
                if (tag == linked_composite && (i >= closed->enum_types.size() ||
                    bindings->enum_storage(closed->enum_types[i]) != tag)) return false;
            }
        }
        return true;
    }

    metadata::SignatureContext context(uint32_t type_defs, uint32_t type_refs) const {
        return {type_defs, type_refs, static_cast<uint32_t>(declaring.size), static_cast<uint32_t>(method.size)};
    }

    uint8_t record(const metadata::TypeNode& node) const {
        const auto& parts = node.children;
        if (!module || !bindings || !closed || parts.size() < 2 || parts.size() > 8) return 0;
        const auto& head = parts.front();
        const auto rid = head.type_token & 0xffffffu;
        if (head.kind != Element::ValueType || head.type_token >> 24 != 1 || !head.children.empty() ||
            !rid || rid > module->tables.count(1)) return 0;
        const auto tag = bindings->enum_storage({&module->image, head.type_token});
        return metadata::record_shape::project(node, tag, [&](const metadata::TypeNode& part) -> uint8_t {
            if (part.kind != Element::Var && part.kind != Element::MethodVar)
                return static_cast<uint8_t>(part.kind);
            const auto& actual = part.kind == Element::Var ? declaring : method;
            const auto base = part.kind == Element::Var ? 0u : declaring.size;
            // A named enum never supplies a primitive, even at equal width.
            if (part.variable >= actual.size || closed->enum_token(base + part.variable)) return 0;
            return actual.tags[part.variable];
        });
    }

    uint8_t resolve(const metadata::TypeNode& node, size_t position) const {
        if (node.kind == Element::SzArray && closed && !closed->empty() && node.children.size() == 1) {
            const auto& child = node.children.front();
            if (child.type_token || !child.children.empty()) return 0;
            if (child.kind != Element::Var && child.kind != Element::MethodVar)
                return linked_vector_tag(static_cast<uint8_t>(child.kind));
            const auto& actual = child.kind == Element::Var ? declaring : method;
            const auto base = child.kind == Element::Var ? 0u : declaring.size;
            if (child.variable >= actual.size || closed->enum_token(base + child.variable)) return 0;
            return linked_vector_tag(actual.tags[child.variable]);
        }
        if (node.kind == Element::ValueType) {
            if (!names || !module || !bindings || !closed || closed->empty() || !node.children.empty()) return 0;
            LinkedEnum type;
            const auto tag = bindings->enum_definition({&module->image, node.type_token}, type);
            if (!type.image || type.token >> 24 != 2 || tag < static_cast<uint8_t>(Element::I1) ||
                tag > static_cast<uint8_t>(Element::U8)) return 0;
            names->push_back({static_cast<uint32_t>(position), type});
            return tag;
        }
        if (node.kind == Element::GenericInst) return record(node);
        if (node.kind != Element::Var && node.kind != Element::MethodVar) {
            return static_cast<uint8_t>(node.kind);
        }
        const auto& actual = node.kind == Element::Var ? declaring : method;
        return node.variable < actual.size ? actual.tags[node.variable] : 0;
    }
};

bool project(uint8_t tag, bool internal, bool result, Type& type) {
    const auto element = static_cast<Element>(tag);
    if (!scalar(element) && !(result && element == Element::Void) &&
        !(internal && (element == Element::String || element == Element::Object))) {
        return false;
    }
    switch (element) {
    case Element::Char: case Element::I1: case Element::U1:
    case Element::I2: case Element::U2: case Element::U4:
        type = {Kind::I32};
        return true;
    default:
        return indirect::scalar(tag, result, type);
    }
}

// Decoding a blob establishes its shape, never the identity of a named type.
// Named operands are either rejected or returned to the owning image for
// resolution. Two nested mixed fields require up to three four-byte
// TypeRefs and four VAR/MVAR leaves with one-byte indices.
bool decode_slots(const std::vector<uint8_t>& blob, uint8_t convention, const Closure& closure,
                  metadata::TypeNode& slots) {
    constexpr size_t max_slots = max_parameters + 1;
    const size_t max_size = 3 + max_slots * (closure.bindings ? (3 * 7 + 4 * 2) : 6);
    constexpr uint32_t max_rid = 0x00ffffff;
    if (blob.size() < 3 || blob.size() > max_size || blob[0] != convention) return false;
    try {
        auto tree = metadata::decode_method_signature_tree(
            blob.data(), blob.size(), 0, closure.context(max_rid, max_rid), metadata::MethodSignatureKind::Reference);
        const auto& method = tree.signature;
        if (tree.generic_arity != closure.method.size || method.required_parameter_count > max_parameters ||
            method.children.size() != 1u + method.required_parameter_count) return false;
        slots = std::move(tree.signature);
        return true;
    } catch (const metadata::ParseError&) {
        return false;
    }
}

bool project_method(const std::vector<uint8_t>& blob, const Closure& closure, bool internal,
                    LinkedSignature& result, Type borrow = {}) {
    metadata::TypeNode method;
    if (!closure.valid() || !decode_slots(blob, closure.method.size ? 0x10 : 0, closure, method)) return false;
    const auto slot = [&](size_t index, uint8_t& tag, Type& type) {
        const auto& node = method.children[index];
        if (index && borrow != Type{} && node.kind == Element::ByRef && node.children.size() == 1) {
            const auto& element = node.children.front();
            if (element.kind != Element::MethodVar || element.variable || !element.children.empty()) return false;
            tag = static_cast<uint8_t>(Element::ByRef);
            type = borrow;
            return true;
        }
        tag = closure.resolve(node, index);
        if (const auto kind = linked_vector_kind(tag); kind != Kind::Void) {
            type = {kind};
            return true;
        }
        if (closure.pairs && linked_record_arity(tag) &&
            (node.kind == Element::Var || node.kind == Element::MethodVar || node.kind == Element::GenericInst)) {
            type = linked_record_type(tag);
            return true;
        }
        return project(tag, internal, index == 0, type);
    };
    LinkedSignature closed;
    if (!slot(0, closed.result, closed.signature.result)) return false;
    const auto count = method.required_parameter_count;
    closed.parameters.resize(count);
    closed.signature.parameters.resize(count);
    for (size_t i = 0; i < count; ++i) {
        if (!slot(i + 1, closed.parameters[i], closed.signature.parameters[i])) return false;
    }
    result = std::move(closed);
    return true;
}

enum class DecimalForm { Value, Constructor, Comparison, Receiver };

// These public static operations share two by-value parameters and call
// DecCalc.VarDecCmp. Keep the CLI return tag separate from its I4 stack slot.
uint8_t decimal_comparison_result(std::string_view name) {
    if (name == "Compare") return 8;
    if (name == "Equals" || name == "op_Equality" || name == "op_Inequality" ||
        name == "op_LessThan" || name == "op_GreaterThan" ||
        name == "op_LessThanOrEqual" || name == "op_GreaterThanOrEqual") return 2;
    return 0;
}

bool read_decimal(const std::vector<uint8_t>& blob, DecimalForm form, DecimalShape& result) {
    // Addresses appear only on the private constructor and readonly
    // comparison helpers. The implicit receiver never occupies a slot here.
    const bool constructor = form == DecimalForm::Constructor;
    metadata::TypeNode method;
    const bool receiver = form == DecimalForm::Receiver;
    if (!decode_slots(blob, (constructor || receiver) ? 0x20 : 0, {}, method)) return false;
    const auto& nodes = method.children;
    const bool integral = constructor && nodes.size() == 2 &&
        (nodes[1].kind == Element::I4 || nodes[1].kind == Element::U4 ||
         nodes[1].kind == Element::I8 || nodes[1].kind == Element::U8);
    const bool parts = constructor && nodes.size() == 6 && nodes[1].kind == Element::I4 &&
        nodes[2].kind == Element::I4 && nodes[3].kind == Element::I4 &&
        nodes[4].kind == Element::Boolean && nodes[5].kind == Element::U1;
    if (constructor && ((!integral && !parts && (nodes.size() != 3 || nodes[1].kind != Element::ByRef ||
                                      nodes[2].kind != Element::I4)) || nodes[0].kind != Element::Void))
        return false;
    DecimalShape shape;
    auto& slots = shape.slots;
    // The instance owner is bound separately. Keep these three forms closed
    // so no other external object parameter or scalar getter is admitted.
    if (receiver && nodes.size() == 2 && nodes[1].kind == Element::Object &&
        (nodes[0].kind == Element::Boolean || nodes[0].kind == Element::I4)) {
        slots = {{{Kind::I32}, {{Kind::Object}}, true}, static_cast<uint8_t>(nodes[0].kind), {0x1c}};
        result = std::move(shape);
        return true;
    }
    if (receiver && nodes.size() == 1 && nodes[0].kind == Element::U1) {
        slots = {{{Kind::I32}, {}, true}, 5, {}};
        result = std::move(shape);
        return true;
    }
    slots.signature.instance = constructor || receiver;
    const auto slot = [&](size_t index, uint8_t& tag, Type& type) {
        const auto& node = nodes[index];
        tag = static_cast<uint8_t>(node.kind);
        const bool address = node.kind == Element::ByRef;
        if (address) {
            if (form == DecimalForm::Value || receiver || !index || node.children.size() != 1 ||
                node.children[0].kind != Element::ValueType) return false;
        } else if (node.kind != Element::ValueType) {
            if (node.kind == Element::Void && !constructor) return false;
            return project(tag, constructor, index == 0, type);
        }
        shape.tokens.push_back(address ? node.children[0].type_token : node.type_token);
        type = {address ? Kind::DecimalAddress : Kind::Decimal};
        return true;
    };
    if (!slot(0, slots.result, slots.signature.result)) return false;
    slots.parameters.resize(method.required_parameter_count);
    slots.signature.parameters.resize(method.required_parameter_count);
    for (size_t i = 0; i < slots.parameters.size(); ++i) {
        if (!slot(i + 1, slots.parameters[i], slots.signature.parameters[i])) return false;
    }
    if (!integral && !parts && shape.tokens.empty()) return false;
    result = std::move(shape);
    return true;
}

// Single.IsEvenInteger examines the magnitude as UInt32. Validate that
// signedness before projection coalesces UInt32 and Int32 stack slots.
bool integrality_locals(const Module& module, const Method& method) {
    if (method.type != "System.Single" || method.name != "IsEvenInteger")
        return !method.local_count && !method.local_signature;
    const auto& tables = module.tables;
    const auto row = method.local_signature & 0xffffffu;
    if ((method.local_signature >> 24) != 17 || !row || row > tables.count(17) || !method.local_count)
        return false;
    const auto range = tables.blob(tables.get(17, row, 0));
    const auto nodes = metadata::decode_local_signature_tree(
        module.image.bytes.data() + range.offset, range.size, range.offset, {tables.count(2), tables.count(1), 0, 0});
    return nodes.size() == method.local_count && std::all_of(nodes.begin(), nodes.end(), [](const auto& node) {
        return node.kind == Element::U4 && node.children.empty();
    });
}

bool parameter_flags(const metadata::Tables& tables, const Method& method,
                     std::initializer_list<uint16_t> flags) {
    const auto row = method.token & 0xffffffu;
    auto param = tables.get(6, row, 5);
    const auto end = row == tables.count(6) ? tables.count(8) + 1 : tables.get(6, row + 1, 5);
    if (method.parameter_count != flags.size() || !param || end < param ||
        end > tables.count(8) + 1 || end - param != flags.size()) return false;
    uint32_t sequence = 1;
    for (auto expected : flags) {
        if (tables.get(8, param, 1) != sequence || tables.get(8, param, 0) != expected) return false;
        ++sequence;
        ++param;
    }
    return true;
}

// Param.In alone can describe a writable [In] ref. C# in and ref readonly
// differ at the source call site but both require a read-only borrow here.
enum class ReferenceMarker { ReadOnly, Location, Scoped };

bool reference_marker(const Module& module, uint32_t attribute, ReferenceMarker& marker) {
    constexpr std::string_view runtime =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    const auto& tables = module.tables;
    const auto coded = tables.get(12, attribute, 1);
    const auto member = coded >> 3;
    if ((coded & 7u) != 3 || !member || member > tables.count(10) ||
        tables.blob(tables.get(10, member, 2)).size != 3) return false;
    metadata::MemberIdentity ctor;
    if (metadata::read_member_identity(module.pe, tables, 0x0a000000u | member, ctor) ||
        ctor.assembly != runtime || ctor.name != ".ctor" || ctor.signature != std::vector<uint8_t>{0x20, 0, 1})
        return false;
    if (ctor.type == "System.Runtime.CompilerServices.IsReadOnlyAttribute") marker = ReferenceMarker::ReadOnly;
    else if (ctor.type == "System.Runtime.CompilerServices.RequiresLocationAttribute") marker = ReferenceMarker::Location;
    else if (ctor.type == "System.Runtime.CompilerServices.ScopedRefAttribute") marker = ReferenceMarker::Scoped;
    else return false;
    const auto value = tables.blob(tables.get(12, attribute, 2));
    return value.size == 4 && metadata::ByteReader(module.image.bytes, value).read32(value.offset) == 1;
}

// The caller has checked each Sequence and selected which parameters require
// exact attributes. A stale marker must never turn an in parameter writable.
bool direction_markers(const Module& module, uint32_t first, uint32_t end, uint32_t checked,
                       uint32_t missing, uint32_t* locations = nullptr, uint32_t scoped = 0,
                       uint32_t handlers = 0) {
    const auto& tables = module.tables;
    for (uint32_t attr = 1; attr <= tables.count(12); ++attr) {
        const auto parent = tables.get(12, attr, 0);
        const auto param = parent >> 5;
        if ((parent & 31u) != 4 || param < first || param >= end) continue;
        const auto sequence = tables.get(8, param, 1);
        if (!sequence) continue;
        const auto bit = uint32_t{1} << (sequence - 1);
        if (!(checked & bit)) continue;
        if ((handlers & bit) && interpolation_argument(module, attr)) {
            handlers &= ~bit;
            continue;
        }
        ReferenceMarker marker{};
        if (!reference_marker(module, attr, marker)) return false;
        if (marker == ReferenceMarker::Scoped) {
            if (!(scoped & bit)) return false;
            scoped &= ~bit;
            continue;
        }
        if (!(missing & bit)) return false;
        if (locations && marker == ReferenceMarker::Location) *locations |= bit;
        missing &= ~bit;
    }
    return !missing;
}

bool i4_directions(const Module& module, uint32_t row, LinkedSignature& slots) {
    const auto& tables = module.tables;
    auto first = tables.get(6, row, 5);
    const auto end = row == tables.count(6) ? tables.count(8) + 1 : tables.get(6, row + 1, 5);
    if (!first || end < first || end > tables.count(8) + 1) return false;
    // Return annotations may emit a leading Param row. It grants no access
    // to a caller's address and must not shift the argument masks.
    if (first < end && !tables.get(8, first, 1)) {
        if (tables.get(8, first, 0) || slots.signature.result.kind == Kind::Void) return false;
        ++first;
    }
    if (end - first != slots.parameters.size()) return false;
    for (uint32_t param = first; param < end; ++param) {
        const auto i = param - first;
        const auto flags = tables.get(8, param, 0);
        if (tables.get(8, param, 1) != i + 1) return false;
        if (!flags) continue;
        if (slots.parameters[i] != static_cast<uint8_t>(Element::ByRef)) return false;
        if (flags == 1) slots.readonly_parameters |= uint32_t{1} << i;
        else if (flags == 2) slots.out_parameters |= uint32_t{1} << i;
        else return false;
    }
    // External integer borrows retain the exact contract for every parameter.
    return direction_markers(module, first, end, ~uint32_t{0}, slots.readonly_parameters);
}

bool local_integer_reference(Type type) {
    if (type == Type{Kind::ByRef} || type == linked_u4_address || type == Type{Kind::CharAddress} ||
        narrow_integer_reference(type) ||
        type == Type{Kind::ByRef, static_cast<uint32_t>(Element::Boolean)}) return true;
    return tagged_reference(type);
}

// NestedClass, TypeDef layout/access and the local base are part of the
// contract. A flattened name alone cannot identify a nested helper.
bool local_type(const Module& module, uint32_t token, std::string_view name, uint32_t attributes,
                std::string_view base_name, std::string_view ns = "System", bool generic = false) {
    const auto& tables = module.tables;
    const auto rid = token & 0xffffffu;
    const auto found = module.classes.find(token);
    const bool nested = (attributes & 7u) > 1;
    if ((token >> 24) != 2 || !rid || rid > tables.count(2) || found == module.classes.end() ||
        found->second.generic != generic || (found->second.enclosing != 0) != nested ||
        tables.string(tables.get(2, rid, 1)) != name ||
        tables.string(tables.get(2, rid, 2)) != (nested ? "" : ns) ||
        (tables.get(2, rid, 0) & 0x1011bfu) != attributes) return false;
    const auto base = tables.get(2, rid, 3);
    return !(base & 3u) && (base >> 2) && (base >> 2) <= tables.count(2) &&
        tables.string(tables.get(2, base >> 2, 1)) == base_name &&
        tables.string(tables.get(2, base >> 2, 2)) == "System";
}

// An unbound MemberRef may name only scalar slots and numeric borrows.
// Named slots must be resolved in the image that owns the signature.
enum class RequiredSlot { Exception, Borrow };

bool application_signature(const Module* module, const std::vector<uint8_t>& blob,
                           RequiredSlot required, LinkedSignature& result) {
    metadata::TypeNode method;
    if (!decode_slots(blob, 0, {}, method)) return false;
    LinkedSignature slots;
    bool exception = false;
    bool borrow = false;
    for (size_t i = 0; i < method.children.size(); ++i) {
        const auto& node = method.children[i];
        const auto tag = static_cast<uint8_t>(node.kind);
        Type type{};
        if (node.kind == Element::ByRef) {
            if (!i || node.children.size() != 1 || !node.children.front().children.empty()) return false;
            const auto element = node.children.front().kind;
            if (element == Element::I4 || element == Element::U4)
                type = element == Element::U4 ? linked_u4_address : Type{Kind::ByRef};
            else if (element == Element::I8 || element == Element::U8 ||
                     element == Element::R4 || element == Element::R8)
                type = {Kind::NativeAddress, static_cast<uint8_t>(element)};
            else return false;
            borrow = true;
        } else if (node.kind == Element::Class) {
            if (!module || !node.children.empty()) return false;
            if ((node.type_token >> 24) == 1 &&
                runtime_type(*module, node.type_token & 0xffffffu, "ExceptionDispatchInfo",
                             "System.Runtime.ExceptionServices")) {
                type = {Kind::ExceptionDispatch};
            } else {
                const auto* name = framework_exception_name(*module, node.type_token);
                if (!name) return false;
                type = {Kind::Exception, node.type_token};
            }
            exception = true;
        } else if (!project(tag, false, i == 0, type)) return false;
        if (i == 0) {
            slots.result = tag;
            slots.signature.result = type;
        } else {
            slots.parameters.push_back(tag);
            slots.signature.parameters.push_back(type);
        }
    }
    if (required == RequiredSlot::Borrow ? !borrow : !exception) return false;
    result = std::move(slots);
    return true;
}

}  // namespace

bool linked_exception_signature(const Module& module, const std::vector<uint8_t>& blob,
                                LinkedSignature& result) {
    return application_signature(&module, blob, RequiredSlot::Exception, result);
}

bool linked_integer_reference(const std::vector<uint8_t>& blob, LinkedSignature& result) {
    return application_signature(nullptr, blob, RequiredSlot::Borrow, result);
}

bool linked_integer_outputs(const Module& module, const Method& method, const LinkedSignature& slots) {
    const auto row = method.token & 0xffffffu;
    if ((method.token >> 24) != 6 || !row || row > module.image.methods.size() ||
        &module.image.methods[row - 1] != &method || !slots.out_parameters || slots.readonly_parameters ||
        slots.parameters.size() > max_parameters || method.parameter_count != slots.parameters.size()) return false;
    LinkedSignature actual;
    actual.signature.result = slots.signature.result;
    actual.parameters = slots.parameters;
    return i4_directions(module, row, actual) && actual.out_parameters == slots.out_parameters &&
           !actual.readonly_parameters;
}

bool linked_integer_definition(const Module& module, const Method& method, LinkedSignature& result) {
    const auto& image = module.image;
    const auto& tables = module.tables;
    const auto row = method.token & 0xffffffu;
    if ((method.token >> 24) != 6 || !row || row > image.methods.size() || &image.methods[row - 1] != &method ||
        !method.il_size || !(method.flags & 0x10u) || method.calling_convention || !method.parameter_count ||
        method.parameter_count > max_parameters || tables.count(32) != 1 ||
        (tables.get(32, 1, 5) & 1u) || tables.blob(tables.get(32, 1, 6)).size) return false;
    const auto owner = module.owners.find(method.token);
    if (owner == module.owners.end()) return false;
    const auto type = module.classes.find(owner->second);
    if (type == module.classes.end() || type->second.generic || type->second.is_interface) return false;
    const auto range = tables.blob(tables.get(6, row, 4));
    // A class slot carries its tag and up to four compressed TypeRef bytes.
    if (range.offset != method.signature_offset || range.size != method.signature_size ||
        range.size > 3 + 5 * (max_parameters + 1) || tables.get(6, row, 2) != method.flags ||
        tables.get(6, row, 1) != method.impl_flags || tables.string(tables.get(6, row, 3)) != method.name) return false;
    metadata::ByteReader(image.bytes).require(range.offset, range.size, "invalid byref signature");
    const auto* first = image.bytes.data() + range.offset;
    LinkedSignature slots;
    if (!application_signature(&module, {first, first + range.size}, RequiredSlot::Borrow, slots) ||
        slots.parameters.size() != method.parameter_count || !i4_directions(module, row, slots)) return false;
    result = std::move(slots);
    return true;
}

bool local_reference_directions(const Module& module, const Method& method, const Signature& signature,
                                uint32_t& readonly_mask, uint32_t& out_mask, uint32_t* locations) {
    const auto row = method.token & 0xffffffu;
    const auto& methods = module.image.methods;
    const auto count = signature.parameters.size();
    const bool integer_instance = signature.instance && delegate_borrow_parameters(signature) &&
                                 integer_instance_method(module, method);
    if ((method.token >> 24) != 6 || !row || row > methods.size() || (!method.il_size && !integer_instance) ||
        !count || count > max_parameters || count != method.parameter_count) return false;
    if (signature.instance && !integer_instance) {
        if (method.calling_convention != 0x20 || (method.flags & 0x1810u) != 0x1800u ||
            method.name != ".ctor" || signature.result.kind != Kind::Void) return false;
    } else if (!signature.instance && (!(method.flags & 0x10u) ||
               (method.calling_convention && method.calling_convention != 0x10))) {
        return false;
    }
    // The verifier can use a body copy with different local initialization.
    // Its declaration must still identify the same MethodDef in this module.
    const auto& definition = methods[row - 1];
    if (&method != &definition &&
        (method.token != definition.token || method.flags != definition.flags ||
         method.impl_flags != definition.impl_flags || method.calling_convention != definition.calling_convention ||
         method.parameter_count != definition.parameter_count || method.signature_offset != definition.signature_offset ||
         method.signature_size != definition.signature_size || method.type != definition.type ||
         method.name != definition.name || !definition.il_size)) return false;
    const auto owner = module.owners.find(method.token);
    if (owner == module.owners.end()) return false;
    const auto type = module.classes.find(owner->second);
    if (type == module.classes.end() || type->second.generic || type->second.is_interface) return false;

    uint32_t references = 0;
    uint32_t handlers = 0;
    uint32_t scoped = 0;
    // A scoped numeric or reference borrow may never flow out through the result.
    // The local verifier independently rejects storing an address in a field.
    const auto result = signature.result.kind;
    const bool scalar_result = result == Kind::Void || result == Kind::I32 || result == Kind::I64 ||
                               result == Kind::F32 || result == Kind::F64;
    const bool safe_result = scalar_result || result == Kind::String || result == Kind::Object;
    for (size_t i = 0; i < count; ++i) {
        const auto parameter = signature.parameters[i];
        const bool numeric = local_integer_reference(parameter) ||
            (((!signature.instance && !method.calling_convention) || integer_instance) &&
             linked_float_address(parameter));
        if (safe_result && (numeric || struct_field_borrow::projected(parameter))) scoped |= uint32_t{1} << i;
        if (interpolation_reference(parameter)) handlers |= uint32_t{1} << i;
        if (numeric || parameter.kind == Kind::StructAddress ||
            struct_field_borrow::projected(parameter))
            references |= uint32_t{1} << i;
    }
    references |= handlers;
    if (!references) return false;
    const auto& tables = module.tables;
    const auto first = tables.get(6, row, 5);
    const auto end = row == tables.count(6) ? tables.count(8) + 1 : tables.get(6, row + 1, 5);
    if (!first || end < first || end > tables.count(8) + 1 || end - first > count + 1) return false;

    // Sequence zero belongs to the return value. Local metadata may omit rows,
    // including ordinary ref parameters, so a row offset is not a slot index.
    uint32_t previous = 0;
    uint32_t checked = 0;
    uint32_t inputs = 0;
    uint32_t outputs = 0;
    for (uint32_t param = first; param < end; ++param) {
        const auto sequence = tables.get(8, param, 1);
        if (sequence > count || (param != first && sequence <= previous)) return false;
        previous = sequence;
        if (!sequence) continue;
        const auto bit = uint32_t{1} << (sequence - 1);
        if (!(references & bit)) continue;
        checked |= bit;
        const auto flags = tables.get(8, param, 0);
        if (flags == 1) inputs |= bit;
        else if (flags == 2) outputs |= bit;
        else if (flags) return false;
    }
    uint32_t required = 0;
    // A handler is always an initialized, writable borrow. Never erase an
    // in or out contract by treating the parameter as ordinary ref.
    if (handlers & (inputs | outputs)) return false;
    if (checked && !direction_markers(module, first, end, checked, inputs, &required,
                                      (scoped & ~outputs) | handlers, handlers)) return false;
    if (locations) *locations = required;
    readonly_mask = inputs;
    out_mask = outputs;
    return true;
}

bool linked_signature(const std::vector<uint8_t>& blob, const std::vector<uint8_t>& declaring,
                      const std::vector<uint8_t>& method_arguments, bool internal, LinkedSignature& result) {
    return project_method(blob, {arguments(declaring), arguments(method_arguments)}, internal, result);
}

bool linked_signature(const std::vector<uint8_t>& blob, const std::vector<uint8_t>& instantiations,
                      bool internal, LinkedSignature& result) {
    return project_method(blob, {{}, arguments(instantiations)}, internal, result);
}

bool linked_signature(const std::vector<uint8_t>& blob, uint8_t instantiation, bool internal,
                      LinkedSignature& result) {
    return project_method(blob, {{}, {&instantiation, instantiation ? 1u : 0u}}, internal, result);
}

bool linked_integer_method(const Module& module, const Method& method, const LinkedArguments& args,
                           LinkedSignature& signature) {
    const auto address = linked_integer_closure_address(args);
    const auto rid = method.token & 0xffffffu;
    if (address == Type{} || (method.token >> 24) != 6 || !rid || rid > module.image.methods.size() ||
        &module.image.methods[rid - 1] != &method || method.calling_convention != 0x10 ||
        !linked_static_body(method) || linked_core_module(module)) return false;
    const auto range = module.tables.blob(module.tables.get(6, rid, 4));
    if (range.offset != method.signature_offset || range.size != method.signature_size) return false;
    metadata::ByteReader(module.image.bytes).require(range.offset, range.size, "invalid borrowed signature");
    const auto* first = module.image.bytes.data() + range.offset;
    LinkedSignature closed;
    if (!project_method({first, first + range.size}, {{}, arguments(args.method)}, false, closed, address) ||
        !local_reference_directions(module, method, closed.signature, closed.readonly_parameters,
                                    closed.out_parameters)) return false;
    signature = std::move(closed);
    return true;
}

bool linked_closed_signature(const std::vector<uint8_t>& blob, const LinkedArguments& closed,
                             LinkedSignature& result) {
    return project_method(blob, {arguments(closed.declaring), arguments(closed.method), true}, false, result);
}

bool linked_closed_signature(const Module& module, const LinkedModules& bindings, const std::vector<uint8_t>& blob,
                             const LinkedArguments& closed, LinkedSignature& result) {
    const Closure closure{arguments(closed.declaring), arguments(closed.method), true, &module, &bindings, &closed};
    return project_method(blob, closure, false, result);
}

bool linked_closed_signature(const Module& module, const LinkedModules& bindings, const std::vector<uint8_t>& blob,
                             const LinkedArguments& closed, LinkedSignature& result,
                             std::vector<LinkedEnumSlot>& names) {
    std::vector<LinkedEnumSlot> resolved;
    const Closure closure{arguments(closed.declaring), arguments(closed.method), true,
                          &module, &bindings, &closed, &resolved};
    if (!project_method(blob, closure, false, result)) return false;
    names = std::move(resolved);
    return true;
}

static bool project_locals(const Module& module, const Method& method, const Closure& closure,
                           std::vector<Type>& locals) {
    const auto row = method.token & 0xffffffu;
    const auto& methods = module.image.methods;
    if (!closure.valid() || (method.token >> 24) != 6 || !row || row > methods.size() ||
        &methods[row - 1] != &method || method.calling_convention != (closure.method.size ? 0x10 : 0)) {
        return false;
    }
    const auto owner = module.owners.find(method.token);
    if (owner == module.owners.end()) return false;
    const auto type = module.classes.find(owner->second);
    if (type == module.classes.end() || type->second.generic != (closure.declaring.size != 0)) return false;
    if (closure.declaring.size || closure.method.size) {
        // Check unused variables as well. The signature was projected at
        // binding, so this single definition lookup needs no full-module index.
        const auto scope = metadata::method_definition_scope(module.tables, method.token);
        if (scope.type_arity != closure.declaring.size || scope.method_arity != closure.method.size) return false;
    }
    if (!method.local_signature) {
        if (method.local_count) return false;
        locals.clear();
        return true;
    }
    const auto& tables = module.tables;
    const auto rid = method.local_signature & 0xffffffu;
    if ((method.local_signature >> 24) != 17 || !rid || rid > tables.count(17)) return false;
    const auto range = tables.blob(tables.get(17, rid, 0));
    const auto nodes = metadata::decode_local_signature_tree(
        module.image.bytes.data() + range.offset, range.size, range.offset,
        closure.context(tables.count(2), tables.count(1)));
    if (nodes.size() != method.local_count) return false;
    std::vector<Type> projected;
    projected.reserve(nodes.size());
    for (const auto& node : nodes) {
        const auto tag = closure.resolve(node, 1u + method.parameter_count + projected.size());
        Type slot;
        if (linked_record_arity(tag) &&
            (node.kind == Element::Var || node.kind == Element::MethodVar || node.kind == Element::GenericInst))
            slot = linked_record_type(tag);
        else if (const auto kind = linked_vector_kind(tag); kind != Kind::Void) slot = {kind};
        else if (!project(tag, false, false, slot)) return false;
        // Match Module::locals. Stores need the original narrow width even
        // though loads place an Int32 on the evaluation stack.
        if (tag >= 2 && tag <= 9 && tag != 8) slot.token = tag;
        projected.push_back(slot);
    }
    locals = std::move(projected);
    return true;
}

bool linked_locals(const Module& module, const Method& method, const std::vector<uint8_t>& declaring,
                   const std::vector<uint8_t>& method_arguments, std::vector<Type>& locals) {
    return project_locals(module, method, {arguments(declaring), arguments(method_arguments), true}, locals);
}

bool linked_locals(const Module& module, const Method& method, const LinkedModules& bindings,
                   const LinkedArguments& closed, std::vector<Type>& locals) {
    const Closure closure{arguments(closed.declaring), arguments(closed.method), true, &module, &bindings, &closed};
    return project_locals(module, method, closure, locals);
}

bool linked_locals(const Module& module, const Method& method, const LinkedModules& bindings,
                   const LinkedArguments& closed, std::vector<Type>& locals, std::vector<LinkedEnumSlot>& names) {
    std::vector<LinkedEnumSlot> resolved;
    const Closure closure{arguments(closed.declaring), arguments(closed.method), true,
                          &module, &bindings, &closed, &resolved};
    std::vector<Type> result;
    if (!project_locals(module, method, closure, result)) return false;
    names.insert(names.end(), resolved.begin(), resolved.end());
    locals = std::move(result);
    return true;
}

bool decimal_shape(const std::vector<uint8_t>& blob, bool constructor, DecimalShape& result) {
    if (!constructor && !blob.empty() && blob.front() == 0x20)
        return read_decimal(blob, DecimalForm::Receiver, result);
    return read_decimal(blob, constructor ? DecimalForm::Constructor : DecimalForm::Value, result);
}

bool linked_decimal_family(std::string_view type, std::string_view name, const LinkedSignature& slots) {
    if (slots.signature.instance) {
        if (type != "System.Decimal") return false;
        if (name == "get_Scale") return slots.result == 5 && slots.parameters.empty();
        return slots.parameters.size() == 1 && (slots.parameters[0] == 0x11 || slots.parameters[0] == 0x1c) &&
            ((name == "CompareTo" && slots.result == 8) || (name == "Equals" && slots.result == 2));
    }
    if (type != "System.Math" && type != "System.Decimal") return false;
    const bool decimal = type == "System.Decimal";
    if (decimal && name == "op_Implicit")
        return slots.result == 0x11 && slots.parameters.size() == 1 &&
               slots.parameters[0] >= 3 && slots.parameters[0] <= 11;
    if (name == "Sign")
        return slots.result == 8 && slots.parameters.size() == 1 && slots.parameters[0] == 0x11;
    if (decimal && (name == "IsNegative" || name == "IsPositive"))
        return slots.result == 2 && slots.parameters.size() == 1 && slots.parameters[0] == 0x11;
    const auto comparison = decimal ? decimal_comparison_result(name) : 0;
    const bool unary = name == "Abs" || (decimal && (name == "Negate" || name == "op_UnaryNegation"));
    const bool binary = comparison || name == "Max" || name == "Min" ||
        (decimal && (name == "CopySign" || name == "MaxMagnitude" || name == "MinMagnitude"));
    const size_t count = unary ? 1 : binary ? 2 : name == "Clamp" ? 3 : 0;
    return count && slots.result == (comparison ? comparison : 0x11) && slots.parameters.size() == count &&
        std::all_of(slots.parameters.begin(), slots.parameters.end(), [](uint8_t tag) { return tag == 0x11; });
}

bool linked_core_module(const Module& module) {
    return module.image.assembly_name == "System.Private.CoreLib" &&
           metadata::token_identity(module.pe, module.tables) == linked_core_identity;
}

// Keep the nominal Half parameter separate from primitive R4/R8. All
// three predicates return Boolean even though the stack uses an I4 slot.
uint8_t linked_integrality_parameter(std::string_view type, std::string_view name) {
    if (name != "IsInteger" && name != "IsOddInteger" && name != "IsEvenInteger") return 0;
    if (type == "System.Double") return 13;
    if (type == "System.Single") return 12;
    return type == "System.Half" ? 0x11 : 0;
}

uint8_t linked_wrapped_result(std::string_view type, std::string_view name) {
    const bool native = type == "System.Runtime.InteropServices.NFloat";
    if (!native && type != "System.Half") return 0;
    if (name == "Sign" || (!native && name == "ILogB")) return 8;
    if (linked_integrality_parameter(type, name)) return 2;
    if (name == "IsFinite" || name == "IsInfinity" || name == "IsNaN" || name == "IsNegative" ||
        name == "IsNegativeInfinity" || name == "IsNormal" || name == "IsPositiveInfinity" ||
        name == "IsSubnormal" || name == "IsPositive") return 2;
    return name == "IsPow2" || name == "IsRealNumber" ? 2 : 0;
}

uint32_t linked_value_parameter(const std::vector<uint8_t>& blob, uint8_t result) {
    metadata::TypeNode method;
    if (!decode_slots(blob, 0, {}, method) || method.children.size() != 2 ||
        static_cast<uint8_t>(method.children[0].kind) != result ||
        method.children[1].kind != Element::ValueType) return 0;
    const auto token = method.children[1].type_token;
    return (token >> 24) == 1 || (token >> 24) == 2 ? token : 0;
}

uint32_t linked_category_result(std::string_view type, std::string_view name, const std::vector<uint8_t>& blob) {
    const bool info = type == "System.Globalization.CharUnicodeInfo";
    if (name != "GetUnicodeCategory" || (!info && type != "System.Char")) return 0;
    metadata::TypeNode method;
    if (!decode_slots(blob, 0, {}, method)) return 0;
    const auto& nodes = method.children;
    if (nodes[0].kind != Element::ValueType) return 0;
    const bool unit = nodes.size() == 2 &&
        (nodes[1].kind == Element::Char || (info && nodes[1].kind == Element::I4));
    const bool indexed = nodes.size() == 3 && nodes[1].kind == Element::String && nodes[2].kind == Element::I4;
    return unit || indexed ? nodes[0].type_token : 0;
}

bool linked_half_operator(std::string_view type, std::string_view name) {
    return type == "System.Half" &&
        (name == "op_Explicit" || name == "op_CheckedExplicit" || name == "op_Equality" ||
         name == "op_Inequality" || name == "op_LessThan" || name == "op_GreaterThan" ||
         name == "op_LessThanOrEqual" || name == "op_GreaterThanOrEqual");
}

uint32_t linked_half_operand(std::string_view name, const std::vector<uint8_t>& blob, LinkedSignature& slots) {
    const bool cast = name == "op_Explicit" || name == "op_CheckedExplicit";
    metadata::TypeNode shape;
    if (!decode_slots(blob, 0, {}, shape) || shape.children.size() != (cast ? 2u : 3u)) return 0;
    const auto& operand = shape.children[1];
    if (operand.kind != Element::ValueType || !operand.children.empty()) return 0;
    const auto result = shape.children[0].kind;
    if (cast) {
        const bool integer = (result >= Element::Char && result <= Element::U8) ||
                             result == Element::NativeInt || result == Element::NativeUInt;
        if (!integer && !(name == "op_Explicit" && result == Element::R4)) return 0;
    } else if (result != Element::Boolean || shape.children[2].kind != Element::ValueType ||
               shape.children[2].type_token != operand.type_token || !shape.children[2].children.empty()) return 0;
    const auto tag = static_cast<uint8_t>(result);
    Type value;
    if (!project(tag, false, true, value)) return 0;
    const size_t count = shape.children.size() - 1;
    slots = {{value, std::vector<Type>(count, Type{Kind::HalfBits}), false}, tag, std::vector<uint8_t>(count, 0x11)};
    return operand.type_token;
}

uint8_t linked_half_math_arity(std::string_view name) {
    if (name == "Abs" || name == "BitIncrement" || name == "BitDecrement" ||
        name == "Round" || name == "Truncate" || name == "DegreesToRadians" || name == "RadiansToDegrees") return 1;
    if (name == "Ieee754Remainder" || name == "Min" || name == "Max" || name == "CopySign" ||
        name == "MinNative" || name == "MaxNative" ||
        name == "MinNumber" || name == "MaxNumber" || name == "MinMagnitude" || name == "MaxMagnitude" ||
        name == "MinMagnitudeNumber" || name == "MaxMagnitudeNumber") return 2;
    return name == "Clamp" ? 3 : 0;
}

uint32_t linked_half_result(std::string_view type, std::string_view name,
                            const std::vector<uint8_t>& blob, LinkedSignature& slots) {
    if (type != "System.Half") return 0;
    const bool cast = name == "op_Explicit" || name == "op_Implicit";
    const bool binary = name == "op_Addition" || name == "op_Subtraction" || name == "op_Multiply" ||
                        name == "op_Division" || name == "op_Modulus";
    const auto math = linked_half_math_arity(name);
    const bool scale = name == "ScaleB";
    if (!math && !scale && !cast && !binary && name != "op_UnaryPlus" && name != "op_UnaryNegation" &&
        name != "op_Increment" && name != "op_Decrement") return 0;
    const size_t count = math ? math : binary ? 2 : 1;
    metadata::TypeNode shape;
    if (!decode_slots(blob, 0, {}, shape)) return 0;
    const auto& result = shape.children.front();
    if (result.kind != Element::ValueType || !result.children.empty()) return 0;
    if (scale || (name == "Round" && shape.children.size() > 2)) {
        if (scale && (shape.children.size() != 3 || shape.children[2].kind != Element::I4)) return 0;
        // Keep the named mode's CLI tag distinct from an Int32 digit count.
        // The resolver will check its owner before either can reach the frame.
        const auto& value = shape.children[1];
        const auto& last = shape.children.back();
        const bool mode = last.kind == Element::ValueType;
        const bool both = shape.children.size() == 4;
        if (shape.children.size() > 4 || value.kind != Element::ValueType ||
            value.type_token != result.type_token || !value.children.empty() || !last.children.empty() ||
            (both && (!mode || shape.children[2].kind != Element::I4)) ||
            (mode ? last.type_token == result.type_token : last.kind != Element::I4)) return 0;
        slots = {{{Kind::HalfBits}, {{Kind::HalfBits}, {Kind::I32}}, false}, 0x11,
                 {0x11, static_cast<uint8_t>(shape.children[2].kind)}};
        if (both) {
            slots.signature.parameters.push_back({Kind::I32});
            slots.parameters.push_back(0x11);
        }
        return result.type_token;
    }
    if (shape.children.size() != count + 1) return 0;
    if (cast) {
        const auto input = shape.children[1].kind;
        const bool implicit = input == Element::I1 || input == Element::U1;
        const auto tag = static_cast<uint8_t>(input);
        Type parameter;
        if (implicit != (name == "op_Implicit") || !scalar(input) || input == Element::Boolean ||
            !project(tag, false, false, parameter)) return 0;
        slots = {{{Kind::HalfBits}, {parameter}, false}, 0x11, {tag}};
    } else {
        for (size_t i = 1; i < shape.children.size(); ++i) {
            const auto& node = shape.children[i];
            if (node.kind != Element::ValueType || !node.children.empty() ||
                node.type_token != result.type_token) return 0;
        }
        slots = {{{Kind::HalfBits}, std::vector<Type>(count, Type{Kind::HalfBits}), false},
                 0x11, std::vector<uint8_t>(count, 0x11)};
    }
    return result.type_token;
}

#include "vm/typed/linked_rune.inc"

Kind linked_exponent_kind(const Method& method) {
    const auto& name = method.name;
    const auto& type = method.type;
    if (name == "ILogB") {
        if (type == "System.Math") return Kind::F64;
        if (type == "System.MathF") return Kind::F32;
    } else if (name == "get_Exponent" || name == "get_BiasedExponent" || name == "get_TrailingSignificand") {
        if (type == "System.Double") return Kind::F64;
        if (type == "System.Single") return Kind::F32;
    } else return Kind::Void;
    return type == "System.Half" ? Kind::HalfBits : Kind::Void;
}

bool linked_core_candidate(const Method& method, uint8_t argument) {
    const auto& name = method.name;
    if (argument) return argument == 0x11 && method.type == "System.Math" && name == "ThrowMinMaxException";
    if (linked_integrality_parameter(method.type, name)) return true;
    if (linked_exponent_kind(method) != Kind::Void) return true;
    if ((method.type == "System.Single" || method.type == "System.Double") &&
        (name == "ILogB" || name == "ExtractBiasedExponentFromBits" ||
         name == "ExtractTrailingSignificandFromBits")) return true;
    if (linked_wrapped_result(method.type, name)) return true;
    if (method.type == "System.Half")
        return name == "IsZero" || name == "AreZero" || linked_half_operator(method.type, name) ||
               name == "ExtractBiasedExponentFromBits" || name == "ExtractTrailingSignificandFromBits";
    if (method.type == "System.BitConverter") return name == "HalfToUInt16Bits" || name == "HalfToInt16Bits";
    if (method.type == "System.Decimal")
        return name == "get_High" || name == "get_Low64" || name == "get_Scale" ||
               (method.parameter_count == 2 && decimal_comparison_result(name)) ||
               (method.parameter_count == 1 && (name == "CompareTo" || name == "Equals"));
    if (method.type == "System.Decimal+DecCalc") return name == "VarDecCmp" || name == "VarDecCmpSub";
    return method.type == "System.Math" &&
        ((name == "BigMul" && method.parameter_count == 3) || name == "<BigMul>g__SoftwareFallback|49_0");
}

bool linked_core_signature(const Module& module, const Method& method, uint8_t argument,
                           LinkedSignature& result) {
    using Bytes = std::vector<uint8_t>;
    if (!linked_core_candidate(method, argument) || !method.il_size || method.has_sections ||
        !linked_core_module(module)) return false;
    const auto row = method.token & 0xffffffu;
    if ((method.token >> 24) != 6 || !row || row > module.image.methods.size() ||
        &module.image.methods[row - 1] != &method) return false;
    const auto owner = module.owners.find(method.token);
    if (owner == module.owners.end()) return false;
    const auto cls = module.classes.find(owner->second);
    if (cls == module.classes.end() || cls->second.generic) return false;
    const auto nested = method.type == "System.Decimal+DecCalc";
    const auto decimal = nested ? cls->second.enclosing : owner->second;
    const bool half = method.type == "System.Half";
    const bool real = method.type == "System.Single" || method.type == "System.Double";
    const bool native = method.type == "System.Runtime.InteropServices.NFloat";
    const bool half_bits = method.type == "System.BitConverter" &&
        (method.name == "HalfToUInt16Bits" || method.name == "HalfToInt16Bits");
    if (half || native) {
        if (!local_type(module, owner->second, half ? "Half" : "NFloat", 0x100109, "ValueType",
                        half ? "System" : "System.Runtime.InteropServices")) return false;
    } else if (real) {
        if (cls->second.attributes != 0x102109u ||
            !local_type(module, owner->second, method.type == "System.Single" ? "Single" : "Double",
                        0x100109, "ValueType")) return false;
    } else if (method.type == "System.MathF") {
        if (!local_type(module, owner->second, "MathF", 0x100181, "Object")) return false;
    } else if (half_bits) {
        if (!local_type(module, owner->second, "BitConverter", 0x100181, "Object")) return false;
    } else if (method.type == "System.Math") {
        if (!local_type(module, owner->second, "Math", 0x100181, "Object")) return false;
    } else if (!local_type(module, decimal, "Decimal", 0x100109, "ValueType") ||
               (nested && !local_type(module, owner->second, "DecCalc", 0x100113, "ValueType"))) {
        return false;
    }
    const auto& tables = module.tables;
    const auto range = tables.blob(tables.get(6, row, 4));
    if (range.offset != method.signature_offset || range.size != method.signature_size || !range.size ||
        range.size > 16 || tables.get(6, row, 1) != method.impl_flags || tables.get(6, row, 2) != method.flags ||
        tables.string(tables.get(6, row, 3)) != method.name) return false;
    metadata::ByteReader(module.image.bytes).require(range.offset, range.size, "invalid CoreLib signature");
    const auto* data = module.image.bytes.data() + range.offset;
    const Bytes blob(data, data + range.size);
    if (method.calling_convention != blob[0]) return false;
    const auto& name = method.name;
    LinkedSignature slots;
    if (const auto parameter = linked_integrality_parameter(method.type, name)) {
        if (method.flags != 0x96 || method.impl_flags || !parameter_flags(tables, method, {0}) ||
            !integrality_locals(module, method)) return false;
        if (half ? linked_value_parameter(blob, 2) != owner->second : blob != Bytes{0, 1, 2, parameter})
            return false;
        const auto kind = half ? Kind::HalfBits : parameter == 13 ? Kind::F64 : Kind::F32;
        slots = {{{Kind::I32}, {{kind}}, false}, 2, {parameter}};
    } else if (name == "ILogB" && !half) {
        const bool wide = method.type == "System.Math" || method.type == "System.Double";
        const uint8_t tag = wide ? 13 : 12;
        if (method.flags != 0x96 || method.impl_flags || method.local_count ||
            !parameter_flags(tables, method, {0}) || blob != Bytes{0, 1, 8, tag}) return false;
        slots = {{{Kind::I32}, {{wide ? Kind::F64 : Kind::F32}}, false}, 8, {tag}};
    } else if ((half || real) && name != "ILogB" && linked_exponent_kind(method) != Kind::Void) {
        const bool wide = method.type == "System.Double";
        const uint8_t tag = name == "get_Exponent" ? (wide ? 6 : 4) :
                            name == "get_BiasedExponent" ? (wide ? 7 : 5) : (half ? 7 : wide ? 11 : 9);
        if (method.flags != 0x883 || method.impl_flags || method.local_count ||
            !parameter_flags(tables, method, {}) || blob != Bytes{0x20, 0, tag}) return false;
        slots = {{{tag == 11 ? Kind::I64 : Kind::I32}, {}, true}, tag, {}};
    } else if (half_bits) {
        const uint8_t tag = name == "HalfToInt16Bits" ? 6 : 7;
        const auto token = linked_value_parameter(blob, tag);
        if (method.flags != 0x96 || method.impl_flags != 0x100 || !parameter_flags(tables, method, {0}) ||
            !local_type(module, token, "Half", 0x100109, "ValueType")) return false;
        slots = {{{Kind::I32}, {{Kind::HalfBits}}, false}, tag, {0x11}};
    } else if (half && (linked_half_operator(method.type, name) || name == "AreZero")) {
        if (method.flags != (name == "AreZero" ? 0x91 : 0x896) || method.impl_flags ||
            linked_half_operand(name, blob, slots) != owner->second ||
            !(slots.parameters.size() == 1 ? parameter_flags(tables, method, {0}) :
                                              parameter_flags(tables, method, {0, 0}))) return false;
    } else if ((half || real) &&
               (name == "ExtractBiasedExponentFromBits" || name == "ExtractTrailingSignificandFromBits")) {
        const bool wide = method.type == "System.Double";
        const uint8_t input = half ? 7 : wide ? 11 : 9;
        const uint8_t tag = name == "ExtractBiasedExponentFromBits" ? (wide ? 7 : 5) : input;
        if (method.flags != 0x93 || method.impl_flags || method.local_count ||
            !parameter_flags(tables, method, {0}) || blob != Bytes{0, 1, tag, input}) return false;
        slots = {{{tag == 11 ? Kind::I64 : Kind::I32}, {{wide ? Kind::I64 : Kind::I32}}, false}, tag, {input}};
    } else if (half || native) {
        if (name == "ILogB" && method.local_count) return false;
        const bool zero = half && name == "IsZero";
        const uint8_t tag = zero ? 2 : linked_wrapped_result(method.type, name);
        const bool inlined = half && tag == 2 && name != "IsPositive" && name != "IsPow2" &&
                             name != "IsRealNumber";
        if (!tag || method.flags != (zero ? 0x93 : 0x96) || method.impl_flags != (inlined ? 0x100 : 0) ||
            !parameter_flags(tables, method, {0}) || linked_value_parameter(blob, tag) != owner->second)
            return false;
        slots = {{{Kind::I32}, {{half ? Kind::HalfBits : Kind::NFloatBits}}, false}, tag, {0x11}};
    } else if (argument) {
        // The MethodSpec was resolved in the caller's image before assigning
        // argument 0x11. A bare VALUETYPE tag is never an external signature.
        if (method.flags != 0x93 || method.impl_flags || !parameter_flags(tables, method, {0, 0}) ||
            blob != Bytes{0x10, 1, 2, 1, 0x1e, 0, 0x1e, 0}) return false;
        slots = {{{Kind::Void}, {{Kind::Decimal}, {Kind::Decimal}}, false}, 1, {0x11, 0x11}};
    } else if (method.type == "System.Math") {
        const bool fallback = name == "<BigMul>g__SoftwareFallback|49_0";
        const bool narrow = blob == Bytes{0, 3, 11, 11, 9, 0x10, 11};
        // The signed wrapper also writes a full 64-bit out cell. Keep its
        // signed operand tags and validate the byref element independently.
        const bool signed_pair = blob == Bytes{0, 3, 10, 10, 10, 0x10, 10};
        if ((!narrow && !signed_pair && blob != Bytes{0, 3, 11, 11, 11, 0x10, 11}) ||
            (fallback && (narrow || signed_pair)) || method.flags != (narrow || fallback ? 0x93 : 0x96) ||
            method.impl_flags != (fallback || signed_pair ? 0 : 0x100) ||
            !parameter_flags(tables, method, {0, 0, 2})) return false;
        slots = {{{Kind::I64}, {{Kind::I64}, {narrow ? Kind::I32 : Kind::I64}, {Kind::LinkedU64Address}}, false},
                 blob[2], {blob[3], blob[4], 0x10}};
    } else if (!nested && method.parameter_count == 1 && (name == "CompareTo" || name == "Equals")) {
        DecimalShape shape;
        if (method.impl_flags || !parameter_flags(tables, method, {0}) ||
            !read_decimal(blob, DecimalForm::Receiver, shape) ||
            !linked_decimal_family(method.type, name, shape.slots)) return false;
        const bool object = shape.slots.parameters.front() == 0x1c;
        if (method.flags != (object && name == "Equals" ? 0xc6 : 0x1e6) ||
            (!object && shape.tokens != std::vector<uint32_t>{decimal})) return false;
        slots = std::move(shape.slots);
    } else if (name == "get_High" || name == "get_Low64" || name == "get_Scale") {
        const uint8_t tag = name == "get_High" ? 9 : name == "get_Scale" ? 5 : 11;
        if (method.flags != (name == "get_Scale" ? 0x886 : 0x883) || method.impl_flags ||
            !parameter_flags(tables, method, {}) || blob != Bytes{0x20, 0, tag}) return false;
        slots = {{{tag == 11 ? Kind::I64 : Kind::I32}, {}, true}, tag, {}};
    } else {
        const auto flags = nested ? (name == "VarDecCmp" ? 0x93 : 0x91) :
            (name == "Compare" || name == "Equals") ? 0x96 : 0x896;
        const uint16_t direction = nested ? 1 : 0;
        if (method.flags != flags || method.impl_flags ||
            !parameter_flags(tables, method, {direction, direction})) return false;
        DecimalShape shape;
        const auto form = nested ? DecimalForm::Comparison : DecimalForm::Value;
        const uint8_t tag = nested ? 0x10 : 0x11;
        if (!read_decimal(blob, form, shape) || shape.tokens != std::vector<uint32_t>{decimal, decimal} ||
            shape.slots.parameters != Bytes{tag, tag} ||
            shape.slots.result != (nested ? 8 : decimal_comparison_result(name))) return false;
        slots = std::move(shape.slots);
    }
    result = std::move(slots);
    return true;
}

uint64_t linked_narrow(uint8_t tag, uint64_t bits) {
    const auto word = static_cast<uint32_t>(bits);
    switch (static_cast<Element>(tag)) {
    case Element::Boolean: case Element::U1: return word & 0xffu;
    case Element::Char: case Element::U2: return word & 0xffffu;
    // Signed small integers are sign-extended to I4, with no host signed cast.
    case Element::I1: return ((word & 0xffu) ^ 0x80u) - 0x80u;
    case Element::I2: return ((word & 0xffffu) ^ 0x8000u) - 0x8000u;
    case Element::I4: case Element::U4: case Element::R4: return word;
    case Element::NativeInt: case Element::NativeUInt: return static_cast<uintptr_t>(bits);
    default: return bits;
    }
}

}  // namespace novaclr::vm::typed
