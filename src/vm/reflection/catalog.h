#ifndef NOVACLR_VM_REFLECTION_CATALOG_H
#define NOVACLR_VM_REFLECTION_CATALOG_H

#include "metadata/image.h"
#include "metadata/type_spec.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::reflection {

// The member-discovery subset of System.Reflection.BindingFlags.
enum Binding : uint32_t {
    IgnoreCase = 1, DeclaredOnly = 2, Instance = 4, Static = 8,
    Public = 16, NonPublic = 32, FlattenHierarchy = 64
};

enum class Kind { Field, Method, Property };

struct Type {
    uint32_t token;
    uint32_t declaring_type;  // Enclosing TypeDef, zero for a top-level type.
    uint32_t base_token;      // May be a TypeRef or a TypeSpec outside this catalog.
    std::string full_name;
    bool visible;
};

struct Member {
    uint32_t token;
    uint32_t declaring_type;
    std::string_view name;
    std::string_view signature;  // Raw module-local #Blob payload.
    uint32_t attributes;
    uint32_t getter = 0;         // MethodDef, zero if absent on this reflected type.
    uint32_t setter = 0;
};

struct Match {
    uint32_t token = 0;  // Zero on a miss or ambiguity.
    bool ambiguous = false;
};

struct GenericParameter {
    uint32_t token;
    uint32_t attributes;
    std::string_view name;
    // Declaration tokens (TypeDef, TypeRef or TypeSpec), even after construction.
    std::vector<uint32_t> constraints;
};

struct ParameterInfo {
    uint32_t token = 0;  // Param is optional in the image.
    uint32_t attributes = 0;
    std::string_view name;
    metadata::TypeNode type;
};

struct MethodInfo {
    uint32_t token = 0;           // MethodDef, including for constructed methods.
    uint32_t declaring_type = 0;  // TypeDef in the same image.
    uint32_t attributes = 0;
    std::string_view name;
    // Declaration parameters are in GenericParameterPosition order.
    std::vector<GenericParameter> type_parameters;
    std::vector<GenericParameter> method_parameters;
    std::vector<metadata::TypeNode> type_arguments;
    std::vector<metadata::TypeNode> method_arguments;
    ParameterInfo result;
    std::vector<ParameterInfo> parameters;

    bool is_generic_definition() const {
        return !method_parameters.empty() && method_arguments.empty();
    }
    bool contains_generic_parameters() const {
        return is_generic_definition() || type_parameters.size() != type_arguments.size();
    }
};

struct AttributeRef {
    uint32_t token;
    uint32_t target;
    uint32_t constructor;  // MethodDef or MemberRef, in the original module.
};

struct AttributeValue {
    // Numeric bit pattern at the storage width, or nullable UTF-8 for
    // String and Type. Type stores the full name without assembly qualification.
    uint64_t bits = 0;
    std::optional<std::string> text;
    uint32_t type_token = 0;  // Local TypeDef (element for T[]), zero for framework or null.
};

struct AttributeArgument {
    metadata::ElementType element{};  // Class means System.Type, ValueType means enum.
    uint32_t enum_token = 0;          // Local enum TypeDef, including null arrays.
    metadata::ElementType underlying{};
    bool array = false;
    bool null_array = false;
    std::vector<AttributeValue> values;
    // Object and Object[] use boxed instead of values. One entry for a scalar.
    std::vector<AttributeArgument> boxed;
};

struct NamedArgument {
    Kind kind;
    std::string name;
    AttributeArgument argument;
};

struct AttributeData {
    AttributeRef reference;
    std::string type_name;
    std::vector<AttributeArgument> fixed;
    std::vector<NamedArgument> named;
};

// A verified, immutable leaf plan. The originating Image must outlive the
// call. Targets are bound from metadata, never from caller-edited MethodInfo.
class GenericCall {
public:
    const MethodInfo& method() const;
    int32_t invoke(const std::vector<int32_t>& values, uint64_t budget = 1'000'000) const;

private:
    friend class Catalog;
    struct Body;
    explicit GenericCall(const std::shared_ptr<const Body>& body) : body_(body) {}
    std::shared_ptr<const Body> body_;
};

// Internal view over one immutable parse_image result. The image must outlive
// this catalog and the Member values. Tokens never cross an assembly boundary.
class Catalog {
public:
    explicit Catalog(const metadata::Image& image);
    Catalog(metadata::Image&&) = delete;
    const std::vector<Type>& types() const noexcept { return types_; }
    Match find_type(std::string_view full_name, bool ignore_case = false) const;
    std::vector<Member> members(uint32_t type, Kind kind, uint32_t flags) const;
    Match find(uint32_t type, Kind kind, uint32_t flags, std::string_view name) const;
    // Exact ABI signatures only. No binder conversions or generic inference.
    Match find_scalar(uint32_t type, uint32_t flags, std::string_view name,
                      std::string_view signature) const;
    // Reject a token if its ABI spelling could select a different method.
    const metadata::Method& scalar_method(uint32_t token) const;
    // Method names and parameter names borrow this image. Construction
    // accepts only closed TypeNode arguments decoded in the same module.
    MethodInfo method_info(uint32_t method_def) const;
    MethodInfo make_method(uint32_t method_def, const std::vector<metadata::TypeNode>& declaring,
                           const std::vector<metadata::TypeNode>& arguments) const;
    // Caller context, when needed, comes from a checked closure in this module.
    MethodInfo resolve_method_spec(uint32_t method_spec,
                                   const std::vector<metadata::TypeNode>& caller_types = {},
                                   const std::vector<metadata::TypeNode>& caller_methods = {}) const;
    // MethodDef takes declaration arguments, MethodSpec takes caller context.
    // Metadata failures throw ParseError. Plan and invocation failures throw ir::Error.
    GenericCall prepare_generic_i32(uint32_t token, const std::vector<metadata::TypeNode>& types = {},
                                    const std::vector<metadata::TypeNode>& methods = {}) const;
    // Physical CustomAttribute rows only. Read values without instantiation.
    // A failed decode never publishes a partial result. AttributeData owns its values.
    std::vector<AttributeRef> attribute_rows() const;
    AttributeData attribute_data(uint32_t attribute_token) const;

private:
    const metadata::Image& image_;
    metadata::PeView pe_;
    metadata::Tables tables_;
    std::vector<Type> types_;  // TypeDef RID 2 onward. RID 1 is <Module>.
    std::vector<std::vector<Member>> declared_;  // Indexed by TypeDef RID.
};

}  // namespace novaclr::vm::reflection

#endif
