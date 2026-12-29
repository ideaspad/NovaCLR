#include "vm/typed/linked_method_spec.h"

#include "metadata/linked_generic.h"
#include "vm/typed/generic.h"
#include "vm/typed/imported_closure.h"

#include <algorithm>

namespace novaclr::vm::typed {
namespace {
using metadata::ParseError;

bool scalar(metadata::ElementType kind) {
    using E = metadata::ElementType;
    return (kind >= E::Boolean && kind <= E::R8) || kind == E::NativeInt || kind == E::NativeUInt;
}

std::vector<metadata::TypeNode> caller_nodes(const Module& module, const std::vector<uint8_t>& tags,
                                             const std::vector<LinkedEnum>& names, size_t offset, size_t at) {
    using E = metadata::ElementType;
    std::vector<metadata::TypeNode> nodes(tags.size());
    for (size_t i = 0; i < tags.size(); ++i) {
        const auto kind = static_cast<E>(tags[i]);
        const auto origin = names.empty() ? LinkedEnum{} : names.at(offset + i);
        if (kind == E::ValueType && origin.image == &module.image && origin.token >> 24 == 1) {
            // Keep the source TypeRef. Resolving it as a CoreLib-local token
            // here would lose both the original assembly and its forwarders.
            const auto value = named_numeric_argument(module, origin.token);
            if (value == Type{}) throw ParseError{5, at, "invalid named numeric argument"};
            nodes[i] = generic_argument_node(module, value);
        } else if (!scalar(kind) || origin.token || origin.image) {
            throw ParseError{5, at, "expected scalar generic argument"};
        } else nodes[i].kind = kind;
        nodes[i].file_offset = at;
    }
    return nodes;
}

struct ClosedCaller {
    size_t at;
    std::vector<metadata::TypeNode> types;
    std::vector<metadata::TypeNode> methods;
};

size_t checked_reference(const Module& source, const Method& caller, uint32_t token,
                         size_t types, size_t methods) {
    const auto& image = source.image;
    const auto row = caller.token & 0xffffffu;
    if (caller.token >> 24 != 6 || !row || row > image.methods.size() || &image.methods[row - 1] != &caller) {
        throw ParseError{3, 0, "foreign generic caller"};
    }
    const auto table = token >> 24;
    if (table != 43 && table != 10) {
        throw ParseError{3, caller.il_offset, "expected MethodSpec or MemberRef"};
    }
    const auto& tables = source.tables;
    const auto at = tables.offset(table, token & 0xffffffu, 0);
    if (table == 10 && (tables.get(table, token & 0xffffffu, 0) & 7u) != 4) {
        throw ParseError{5, at, "expected constructed static member"};
    }

    // Check even unused caller slots. An enum must never decay to its
    // underlying primitive, including on a call that ignores that slot.
    const auto scope = metadata::method_definition_scope(tables, caller.token);
    if (scope.type_arity != types || scope.method_arity != methods) {
        throw ParseError{5, caller.signature_offset, "unsupported generic caller instantiation"};
    }
    if (scope.type_arity > 64 || scope.method_arity > 64) {
        throw ParseError{7, caller.signature_offset, "generic caller arity limit"};
    }
    return at;
}

ClosedCaller checked_caller(const Module& source, const Method& caller, uint32_t token,
                            const LinkedArguments& arguments, bool allow_named = false) {
    const auto at = checked_reference(source, caller, token, arguments.declaring.size(), arguments.method.size());
    const auto& tables = source.tables;
    const auto& names = arguments.enum_types;
    const bool named = allow_named && names.size() == arguments.declaring.size() + arguments.method.size() &&
                       std::any_of(names.begin(), names.end(), [](const LinkedEnum& item) { return item.token; });
    if (!names.empty() && !named)
        throw ParseError{5, caller.signature_offset, "unsupported generic caller instantiation"};
    ClosedCaller result{at, caller_nodes(source, arguments.declaring, names, 0, caller.signature_offset),
                        caller_nodes(source, arguments.method, names, arguments.declaring.size(),
                                     caller.signature_offset)};
    if (!arguments.empty()) {
        metadata::validate_generic_method_constraints(source.pe, tables, caller.token, result.types, result.methods);
    }
    return result;
}

metadata::ClosedMethodSpec resolve_linked(const Module& source, const ClosedCaller& scope, uint32_t token,
                                          const metadata::AssemblyCatalog& catalog) {
    const auto& image = source.image;
    const auto& tables = source.tables;
    const auto at = scope.at;
    const auto origin = catalog.find_source(source.pe, tables);
    if (!origin) throw ParseError{4, at, "unregistered generic source"};
    const auto path = metadata::read_linked_generic_ref(source.pe, tables, token);
    const auto owner = catalog.resolve(*origin, path.assembly_ref, path.type);
    if (owner.module == *origin) throw ParseError{5, at, "expected external generic owner"};
    const auto& target = catalog.open(owner.module);
    auto result = metadata::close_method_hierarchy(source.pe, tables, token, target.pe, target.tables,
                                                   scope.types, scope.methods, catalog);
    if (result.origin.token != token || result.origin.mvid != image.mvid ||
        result.referenced_module != owner.module || result.referenced_type != (0x02000000u | owner.type_rid) ||
        result.declaring_module == *origin) {
        throw ParseError{4, at, "wrong external generic declaration"};
    }
    return result;
}

std::vector<uint8_t> closed_tags(const std::vector<metadata::TypeNode>& nodes, size_t at) {
    if (nodes.size() > 64) throw ParseError{7, at, "local generic callee arity limit"};
    std::vector<uint8_t> result;
    result.reserve(nodes.size());
    for (const auto& node : nodes) {
        if (!scalar(node.kind) || node.type_token || !node.children.empty())
            throw ParseError{5, node.file_offset, "expected scalar generic callee argument"};
        result.push_back(static_cast<uint8_t>(node.kind));
    }
    return result;
}
}  // namespace

LinkedTarget local_scalar_spec(const Module& source, const Method& caller, uint32_t token,
                               const LinkedArguments& arguments) {
    const auto scope = checked_caller(source, caller, token, arguments);
    const auto closed = metadata::close_method_spec(source.pe, source.tables, token, scope.types, scope.methods);
    const auto& image = source.image;
    if (closed.origin.mvid != image.mvid || closed.origin.token != token ||
        closed.referenced_type != closed.declaring_type || closed.method_token >> 24 != 6)
        throw ParseError{4, scope.at, "wrong local generic declaration"};
    const auto& method = image.methods.at((closed.method_token & 0xffffffu) - 1);
    const auto& owner = source.classes.at(closed.declaring_type);
    const bool same_owner = source.owners.at(caller.token) == closed.declaring_type;
    if (method.token != closed.method_token || source.owners.at(method.token) != closed.declaring_type ||
        owner.is_interface || (!same_owner && owner.enclosing) ||
        !linked_static_body(method) || !linked_module_access(method, same_owner))
        throw ParseError{5, method.signature_offset, "unavailable local scalar generic body"};
    return {&image, &method, {closed_tags(closed.declaring_arguments, scope.at),
                              closed_tags(closed.arguments, scope.at)}};
}

metadata::ClosedMethodSpec linked_method_spec(const Module& source, const Method& caller,
                                              uint32_t token, const LinkedArguments& arguments,
                                              const metadata::AssemblyCatalog& catalog) {
    const auto scope = checked_caller(source, caller, token, arguments, true);
    return resolve_linked(source, scope, token, catalog);
}

metadata::ClosedMethodSpec linked_method_spec(const Module& source, const Function& caller,
                                              uint32_t token, const metadata::AssemblyCatalog& catalog) {
    if (!caller.method) throw ParseError{3, 0, "missing generic caller"};
    const auto at = checked_reference(source, *caller.method, token, caller.declaring_arguments.size(),
                                      caller.method_arguments.size());
    const auto project = [&](const std::vector<Type>& arguments) {
        std::vector<metadata::TypeNode> nodes;
        for (const auto type : arguments) {
            auto node = generic_argument_node(source, type);
            if (generic_argument_type(source, node) != type)
                throw ParseError{5, at, "inconsistent generic argument identity"};
            nodes.push_back(std::move(node));
        }
        return nodes;
    };
    ClosedCaller scope{at, project(caller.declaring_arguments), project(caller.method_arguments)};
    if (scope.types.empty() && scope.methods.empty()) return resolve_linked(source, scope, token, catalog);
    const auto* imports = ImportedClosure::lookup(source);
    const auto imported = [&](const auto& node) {
        if (imported_argument(node)) return ImportedClosure::array_element(source, node.type_token) != nullptr;
        if (node.kind != metadata::ElementType::Class || node.type_token >> 24 != 2) return false;
        // A local class may inherit a TypeRef. Revalidate its constraints
        // with the same resolver used to admit the caller's instantiation.
        auto type = node.type_token;
        for (size_t depth = 0; type >> 24 == 2; ++depth) {
            if (depth >= 64) throw ParseError{7, at, "generic caller hierarchy limit"};
            type = source.classes.at(type).base;
        }
        return type >> 24 == 1 && source.classes.count(type);
    };
    if (imports && (std::any_of(scope.types.begin(), scope.types.end(), imported) ||
                    std::any_of(scope.methods.begin(), scope.methods.end(), imported))) {
        metadata::generic_detail::PendingCall pending{};
        pending.call.method_token = caller.method->token;
        pending.call.declaring_arguments = scope.types;
        pending.call.arguments = scope.methods;
        metadata::generic_detail::validate_target(source.pe, source.tables, pending, imports);
    } else {
        metadata::validate_generic_method_constraints(source.pe, source.tables, caller.method->token,
                                                      scope.types, scope.methods);
    }
    return resolve_linked(source, scope, token, catalog);
}

}  // namespace novaclr::vm::typed
