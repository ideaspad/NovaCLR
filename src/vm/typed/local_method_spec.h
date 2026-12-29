#ifndef NOVACLR_VM_TYPED_LOCAL_METHOD_SPEC_H
#define NOVACLR_VM_TYPED_LOCAL_METHOD_SPEC_H

#include "metadata/generic_constraints.h"
#include "vm/typed/linked_scalar.h"

#include <cstdint>
#include <vector>

namespace novaclr::vm::typed {

// Resolve one local static call. The caller and the returned definition
// borrow the module's image. Stack and IL validation belong to the caller.
inline LinkedTarget local_integer_spec(const Module& module, const Method& caller, uint32_t token,
                                       metadata::ElementType element, const LinkedArguments& caller_arguments = {},
                                       metadata::ElementType projected_source = metadata::ElementType::Void) {
    using metadata::ElementType;
    using metadata::ParseError;
    if (element != ElementType::I4 && element != ElementType::I8)
        throw ParseError{5, caller.signature_offset, "expected signed integer closure"};
    const bool projected = projected_source != ElementType::Void;
    if (projected && projected_source != ElementType::I4)
        throw ParseError{5, caller.signature_offset, "unsupported selector input"};
    const auto tag = static_cast<uint8_t>(element);
    const auto& image = module.image;
    const auto& tables = module.tables;
    const auto source = caller.token & 0xffffffu;
    if (caller.token >> 24 != 6 || !source || source > image.methods.size() ||
        &image.methods[source - 1] != &caller) {
        throw ParseError{3, 0, "expected caller in local image"};
    }
    if (token >> 24 != 43) throw ParseError{3, caller.il_offset, "expected MethodSpec"};
    // close_method_spec also accepts local MemberRefs and normalizes them
    // to MethodDefs. Require a direct MethodDef before that normalization.
    const auto row = token & 0xffffffu;
    if (tables.get(43, row, 0) & 1u) {
        throw ParseError{5, tables.offset(43, row, 0), "expected direct MethodDef parent"};
    }

    const auto scope = metadata::method_definition_scope(tables, caller.token);
    const auto& decl_tags = caller_arguments.declaring;
    const auto& tags = caller_arguments.method;
    const bool type_generic = scope.type_arity == 1 && !scope.method_arity && tags.empty() &&
                              decl_tags.size() == 1 && !projected;
    if ((!type_generic && (scope.type_arity || !decl_tags.empty() || scope.method_arity != tags.size() ||
                           tags.size() > 2 || (projected && tags.size() != 1))) ||
        !caller_arguments.enum_types.empty()) {
        throw ParseError{5, caller.signature_offset, "unsupported local caller instantiation"};
    }
    std::vector<metadata::TypeNode> declaring_args(decl_tags.size());
    for (size_t i = 0; i < decl_tags.size(); ++i) {
        if (decl_tags[i] != static_cast<uint8_t>(element))
            throw ParseError{5, caller.signature_offset, "unexpected integer caller argument"};
        declaring_args[i].kind = element;
    }
    std::vector<metadata::TypeNode> arguments(tags.size());
    for (size_t i = 0; i < tags.size(); ++i) {
        const auto expected = projected ? projected_source : element;
        if (tags[i] != static_cast<uint8_t>(expected))
            throw ParseError{5, caller.signature_offset, "unexpected integer caller argument"};
        arguments[i].kind = expected;
    }
    if (!declaring_args.empty() || !arguments.empty()) {
        metadata::validate_generic_method_constraints(module.pe, tables, caller.token, declaring_args, arguments);
    }
    const auto closed = metadata::close_method_spec(module.pe, tables, token, declaring_args, arguments);
    const auto at = closed.origin.signature.offset;
    if (!closed.declaring_arguments.empty() || closed.arguments.empty() || closed.arguments.size() > 3) {
        throw ParseError{5, at, "unsupported local MethodSpec arity"};
    }
    if (projected && closed.arguments.size() != 3)
        throw ParseError{5, at, "expected source, result and accumulator"};
    for (size_t i = 0; i < closed.arguments.size(); ++i) {
        const auto& argument = closed.arguments[i];
        const auto expected = projected && i == 0 ? projected_source : element;
        if (argument.kind != expected || argument.type_token || !argument.children.empty()) {
            throw ParseError{5, argument.file_offset, "unexpected integer method argument"};
        }
    }

    const auto& method = image.methods.at((closed.method_token & 0xffffffu) - 1);
    const auto& owner = module.classes.at(closed.declaring_type);
    const bool same_owner = module.owners.at(caller.token) == closed.declaring_type;
    if (method.token != closed.method_token || module.owners.at(method.token) != closed.declaring_type ||
        owner.generic || owner.is_interface || (!same_owner && owner.enclosing) ||
        !linked_static_body(method) || !linked_module_access(method, same_owner)) {
        throw ParseError{5, method.signature_offset, "unavailable local generic body"};
    }
    LinkedTarget target{&image, &method, {}};
    target.arguments.method.assign(closed.arguments.size(), tag);
    if (projected) target.arguments.method[0] = static_cast<uint8_t>(projected_source);
    return target;
}

inline LinkedTarget local_i4_spec(const Module& module, const Method& caller, uint32_t token,
                                  const LinkedArguments& caller_arguments = {}) {
    return local_integer_spec(module, caller, token, metadata::ElementType::I4, caller_arguments);
}

}  // namespace novaclr::vm::typed

#endif
