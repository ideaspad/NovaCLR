#ifndef NOVACLR_VM_TYPED_STATIC_INTERFACE_TARGET_H
#define NOVACLR_VM_TYPED_STATIC_INTERFACE_TARGET_H

#include "metadata/generic_constraints.h"
#include "vm/typed/linked_scalar.h"

namespace novaclr::vm::typed {

// The caller resolves and closes the interface declaration in its load context.
// A direct CoreLib MethodImpl consumes the interface type actuals. A verified
// unary conversion using the original default body keeps both scopes.
// No execution or cross-image lookup occurs here.
// The returned pointers borrow core.image. Failure throws metadata::ParseError.
LinkedTarget static_interface_target(const Module& core, const metadata::ClosedMethodSpec& declaration,
                                     metadata::ElementType receiver);

// Order contracts use the precise CLI element, including signedness and
// the native-width distinction. Boolean and Char are not integer receivers.
constexpr bool integer_order_type(metadata::ElementType kind) {
    using E = metadata::ElementType;
    return (kind >= E::I1 && kind <= E::U8) || kind == E::NativeInt || kind == E::NativeUInt;
}

// Resolve an exact integer operator MethodImpl. Only supported checked
// binary contracts can retain the declaring scope of a default body.
LinkedTarget integer_operator_target(const Module& core, const metadata::ClosedMethodSpec& declaration);

// A direct Single or Double comparison, or the IsNaN slot on INumberBase.
LinkedTarget floating_order_target(const Module& core, const metadata::ClosedMethodSpec& declaration,
                                   metadata::ElementType receiver);

// Each ordering default retains !0. The nested defaults and direct
// comparison MethodImpls must use the same exact CLI element.
LinkedTarget native_order_target(const Module& core, const metadata::ClosedMethodSpec& declaration);
bool native_order_body(const Module& core, const Method& method, const LinkedArguments& arguments);
bool native_order_frame(const LinkedFunction& body);
// Internal scalar helpers use the existing MethodSpec specialization path.
// A nested interface default instead retains an explicit declaring scope.
struct NativeOrderDependency {
    const Method* method;
    LinkedArguments arguments;
    uint8_t specialization = 0;
};

NativeOrderDependency native_order_dependency(const LinkedFunction& body, const Instruction& instruction);
bool valid_native_order_call(const LinkedFunction& body, const Instruction& instruction, const LinkedEdge& edge);

// For a numeric closure containing CoreLib-local value types keep the
// complete signature on the declaration. Do not project to scalar tags.
const Method& numeric_interface_target(const Module& core, const metadata::ClosedMethodSpec& declaration,
                                       const metadata::TypeNode& receiver);

// Revalidate the single scalar method argument against the mapped body's
// generic parameter. This check alone does not establish dispatch identity.
void validate_static_interface_constraints(const Module& core, const Method& target,
                                           metadata::ElementType argument);

// Rebind a unary self conversion to its exact static slot. Reject a foreign
// body, mismatched slot or argument, erased enum identity or dropped VAR scope.
void validate_same_type_interface_target(const Module& core, const LinkedTarget& target,
                                         metadata::ElementType receiver, std::string_view slot_name);

// Plan the two generic calls in the original CreateChecked<TSource> body.
// Both raw MethodSpec tokens belong to entry. The selected bodies borrow
// core.image. Resolution does not imply either helper actually ran.
struct CheckedConversionTargets {
    LinkedTarget entry;
    LinkedTarget from;
    LinkedTarget to;
    uint32_t from_operand = 0;
    uint32_t to_operand = 0;
};

CheckedConversionTargets checked_conversion_targets(const Module& core, metadata::ElementType source,
                                                     metadata::ElementType destination);

// Preserve the checked API and its distinct-type contract. Saturating and
// truncating conversions also admit identity pairs. Both helper edges are
// potential calls decoded from the entry, including on the identity path.
enum class IntegerConversionMode : uint8_t { Checked, Saturating, Truncating };
using IntegerConversionTargets = CheckedConversionTargets;

IntegerConversionTargets integer_conversion_targets(const Module& core, metadata::ElementType source,
                                                    metadata::ElementType destination, IntegerConversionMode mode);

// A floating source may dispatch to an explicit implementation that calls
// a shared private helper. Preserve both physical calls and their operands.
struct ScalarConversionTargets : IntegerConversionTargets {
    LinkedTarget to_helper;
    uint32_t to_helper_operand = 0;
};

ScalarConversionTargets scalar_conversion_targets(const Module& core, metadata::ElementType source,
                                                  metadata::ElementType destination, IntegerConversionMode mode);

// Unlike LinkedArguments, these signatures may name a value type. TypeDef
// tokens belong to the exact borrowed CoreLib. Never pass an external
// TypeRef through this interface without resolving it in the caller first.
// Entry and From take <source>, To and its optional bridge take <destination>.
// The interface default entry also retains <destination> on its owner.
struct NumericConversionTargets {
    const Image* image = nullptr;
    metadata::TypeNode source, destination;
    uint32_t source_type = 0, destination_type = 0;
    const Method* entry = nullptr;
    const Method* from = nullptr;
    const Method* to = nullptr;
    const Method* to_helper = nullptr;
    uint32_t from_operand = 0, to_operand = 0, to_helper_operand = 0;
    bool default_entry = false;
};

NumericConversionTargets numeric_conversion_targets(const Module& core, const metadata::TypeNode& source,
                                                     const metadata::TypeNode& destination,
                                                     IntegerConversionMode mode);

}  // namespace novaclr::vm::typed

#endif
