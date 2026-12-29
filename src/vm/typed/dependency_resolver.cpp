#include "vm/typed/dependency_resolver.h"

#include "vm/typed/appdomain.h"
#include "vm/typed/strings.h"

namespace novaclr::vm::typed {
namespace {

enum class Op : uint32_t {
    Create = dependency_resolver_tag, Managed, Native
};

constexpr uint32_t first_resolver = 0x30000000u;
constexpr uint32_t max_resolvers = 65536;

bool simple_file(std::u16string_view value) {
    return value.size() <= 1024 && value != u"." && value != u".." &&
           value.find_first_of(u"/\\:") == value.npos && value.find(u'\0') == value.npos;
}

}  // namespace

bool bind_dependency_resolver(const BindingRequest& request, Call& result) {
    const auto row = request.parent >> 3;
    if ((request.parent & 7u) != 1 || request.method_arity || request.instantiated ||
        !loader_type_ref(request.module, row, "AssemblyDependencyResolver")) return false;
    const Type owner{Kind::AssemblyContext, 0x01000000u | row};
    const Type text{Kind::String};
    auto shape = request.shape;
    uint32_t name_ref = 0;
    if (request.name == ".ctor" && shape.end({0x20, 1, 1, 0x0e})) {
        result = {{{}, {text}, true}, owner, request.token, Builtin::AssemblyContextCtor,
                  static_cast<uint32_t>(Op::Create)};
    } else if (request.name == "ResolveAssemblyToPath" && shape.take({0x20, 1, 0x0e, 0x12}) &&
               shape.runtime("AssemblyName", "System.Reflection", &name_ref) && shape.end()) {
        result = {{text, {{Kind::AssemblyContext, name_ref}}, true}, owner, request.token,
                  Builtin::AssemblyContext, static_cast<uint32_t>(Op::Managed)};
    } else if (request.name == "ResolveUnmanagedDllToPath" && shape.end({0x20, 1, 0x0e, 0x0e})) {
        result = {{text, {text}, true}, owner, request.token, Builtin::AssemblyContext,
                  static_cast<uint32_t>(Op::Native)};
    } else return false;
    return true;
}

std::u16string_view DependencyResolvers::parameter(const Call& call) {
    switch (static_cast<Op>(call.id)) {
    case Op::Create: return u"componentAssemblyPath";
    case Op::Managed: return u"assemblyName";
    case Op::Native: return u"unmanagedDllName";
    }
    throw StorageError{3, "invalid dependency operation"};
}

Number DependencyResolvers::invoke(const Call& call, uint32_t receiver, uint32_t argument,
                                   StringPool& strings, const Image& image, const AssemblyContexts& contexts) {
    const auto operation = static_cast<Op>(call.id);
    if (operation == Op::Create) {
        const auto& component = strings.text(argument);
        if (!simple_file(component)) throw StorageError{5, "dependency directory unavailable"};
        if (!component_) {
            const auto name = domain_metadata_string(strings, image.module_name);
            const auto& file = strings.text(name);
            if (!simple_file(file) || file.size() <= 4 ||
                compare_char_text(std::u16string_view(file).substr(file.size() - 4), u".dll", true)) {
                throw StorageError{5, "unsupported embedded component name"};
            }
            component_ = name;
        }
        if (!component.empty() && compare_char_text(component, strings.text(component_), true)) {
            throw StorageError{6, "System.InvalidOperationException"};
        }
        if (count_ == max_resolvers) throw StorageError{7, "dependency resolver limit"};
        return {Kind::AssemblyContext, first_resolver + count_++};
    }
    if (receiver < first_resolver || receiver - first_resolver >= count_) {
        throw StorageError{3, "invalid dependency resolver"};
    }
    if (operation == Op::Native) {
        // This directory has no native assets. Do not probe external paths.
        if (!simple_file(strings.text(argument))) throw StorageError{5, "native path unavailable"};
        return {Kind::String, 0};
    }
    if (operation != Op::Managed) throw StorageError{3, "invalid dependency operation"};
    const auto name = contexts.simple_name(argument);
    if (!name) return {Kind::String, 0};
    const auto& file = strings.text(component_);
    const auto stem = std::u16string_view(file).substr(0, file.size() - 4);
    return {Kind::String, compare_char_text(stem, strings.text(name), true) == 0 ? component_ : 0};
}

}  // namespace novaclr::vm::typed
