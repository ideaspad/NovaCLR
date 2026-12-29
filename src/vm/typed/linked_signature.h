#ifndef NOVACLR_VM_TYPED_LINKED_SIGNATURE_H
#define NOVACLR_VM_TYPED_LINKED_SIGNATURE_H

#include "metadata/record_shape.h"
#include "vm/typed/plan.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

inline constexpr std::string_view linked_core_identity =
    "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0";
bool linked_core_module(const Module& module);

// Stack types alone cannot distinguish signedness or narrow storage widths.
// Keep the closed ECMA-335 element tags for argument and return conversion.
struct LinkedSignature {
    Signature signature;
    uint8_t result = 0;
    std::vector<uint8_t> parameters;
    // Only a checked MethodDef grants direction information. Bit i refers
    // to explicit parameter i (zero based), never the result or a receiver.
    // The masks apply to both integer and floating-point borrows.
    uint32_t readonly_parameters = 0;
    uint32_t out_parameters = 0;
};

// Both elements use 32-bit storage. The default ByRef denotes I4, and the
// U4 token is retained on the address through every forwarding call.
inline constexpr Type linked_u4_address{Kind::ByRef, 0x09};
inline bool linked_wide_address(Type type) {
    return type.kind == Kind::NativeAddress && (type.token == 0x0a || type.token == 0x0b);
}
inline bool linked_integer_address(Type type) {
    return type == Type{Kind::ByRef} || type == linked_u4_address || linked_wide_address(type);
}

// These CLI tags must survive forwarding even though the frame address
// carrier is shared with I8/U8. No unmanaged pointer is projected here.
inline bool linked_float_address(Type type) {
    return type.kind == Kind::NativeAddress && (type.token == 12 || type.token == 13);
}
inline bool linked_numeric_address(Type type) {
    return linked_integer_address(type) || linked_float_address(type);
}

// Separate from ordinary scalar and private CoreLib contracts. A static
// nongeneric signature must contain at least one exact BYREF I4/U4/I8/U8/R4/R8 parameter.
// A MemberRef establishes shape only. Bind its owner and check the definition
// before use. Rejected inputs leave the previous projection unchanged.
bool linked_integer_reference(const std::vector<uint8_t>& blob, LinkedSignature& result);
bool linked_integer_definition(const Module& module, const Method& method, LinkedSignature& result);

// Recheck Param rows and direction markers for a framework method whose
// signature, including the receiver and named value slots, was bound separately.
bool linked_integer_outputs(const Module& module, const Method& method, const LinkedSignature& slots);

// Read directions for a verified local static MethodDef and its projected
// signature. Bit i is explicit argument i. Handler arguments must be
// writable, initialized borrows, even when annotated by the C# compiler.
// A missing Param row means ordinary ref. C# function pointers distinguish
// ref readonly (RequiresLocation) from in. Failure leaves all outputs intact.
bool local_reference_directions(const Module& module, const Method& method, const Signature& signature,
                                uint32_t& readonly_mask, uint32_t& out_mask, uint32_t* locations = nullptr);

// Project a checked static definition or reference into frame slots. An
// empty method list selects a nongeneric method. The resolver must check the
// owner, visibility and constraints before supplying up to eight scalar
// arguments per scope. VAR and MVAR have distinct index spaces.
// A void result never occupies a stack slot. Only internal edges may carry
// strings or objects. Rejection leaves result unchanged.
bool linked_signature(const std::vector<uint8_t>& blob, const std::vector<uint8_t>& declaring,
                      const std::vector<uint8_t>& method_arguments, bool internal, LinkedSignature& result);
bool linked_signature(const std::vector<uint8_t>& blob, const std::vector<uint8_t>& instantiations,
                      bool internal, LinkedSignature& result);
// Convenience overload for a nongeneric method (zero) or a single argument.
bool linked_signature(const std::vector<uint8_t>& blob, uint8_t instantiation, bool internal,
                      LinkedSignature& result);

// Project a validated record. Legacy flat tuples carry their arity
// and the Int32 pair keeps token zero. Mixed records retain field order.
inline constexpr uint8_t linked_int_pair = metadata::record_shape::int_pair;
inline constexpr uint8_t linked_tuple_arity(uint8_t tag) {
    return metadata::record_shape::is_pair(tag) ? 0 : metadata::record_shape::arity(tag);
}
inline constexpr uint8_t linked_record_arity(uint8_t tag) {
    return metadata::record_shape::arity(tag);
}
inline Type linked_record_type(uint8_t tag) {
    if (metadata::record_shape::is_pair(tag)) return {Kind::IntPair, tag == linked_int_pair ? 0u : tag};
    return {Kind::ValueTuple, metadata::record_shape::is_tuple(tag) ? tag : linked_tuple_arity(tag)};
}
struct LinkedArguments;
bool linked_closed_signature(const std::vector<uint8_t>& blob, const LinkedArguments& arguments,
                             LinkedSignature& result);

// Use the same checked closure for the owning method's StandAloneSig.
// Project scalars and verified pair or tuple variables. Rejection leaves locals intact.
bool linked_locals(const Module& module, const Method& method, const std::vector<uint8_t>& declaring,
                   const std::vector<uint8_t>& method_arguments, std::vector<Type>& locals);

// In addition to whole VAR and MVAR slots, permit explicit constructed
// records only in the module that defined the method. Both projections
// retain the verified closure, including named arguments with scalar tags.
struct LinkedModules;
bool linked_closed_signature(const Module& module, const LinkedModules& bindings, const std::vector<uint8_t>& blob,
                             const LinkedArguments& closed, LinkedSignature& result);
bool linked_locals(const Module& module, const Method& method, const LinkedModules& bindings,
                   const LinkedArguments& closed, std::vector<Type>& locals);

// Unresolved VALUETYPE operands are local to the image containing this blob.
// The registry must verify *every* token before publishing the projected slots.
struct DecimalShape {
    LinkedSignature slots;
    std::vector<uint32_t> tokens; // full TypeDef/TypeRef tokens in signature order
};

bool decimal_shape(const std::vector<uint8_t>& blob, bool constructor, DecimalShape& result);

// The public MemberRef and resolved MethodDef must match the same shape.
// This test alone does not establish the identity of any VALUETYPE token.
bool linked_decimal_family(std::string_view type, std::string_view name, const LinkedSignature& slots);

// A Half operator consumes one or two exact Half slots. The returned
// token belongs to the signature's module and must be resolved by its owner.
bool linked_half_operator(std::string_view type, std::string_view name);
uint32_t linked_half_operand(std::string_view name, const std::vector<uint8_t>& blob, LinkedSignature& slots);

// A supported Half math helper uses exactly this many Half operands.
uint8_t linked_half_math_arity(std::string_view name);

// Verify a scalar conversion, operator or math method returning Half.
// The caller must resolve this TypeRef independently of the method owner.
uint32_t linked_half_result(std::string_view type, std::string_view name,
                            const std::vector<uint8_t>& blob, LinkedSignature& slots);

// The CLI argument tag for floating-point IsInteger, IsEvenInteger and
// IsOddInteger. A Half operand still needs a resolved TypeDef check.
uint8_t linked_integrality_parameter(std::string_view type, std::string_view name);

// A unary value parameter carries a module-local token. Only the resolver
// can prove it names the same type as the declaring Half or NFloat.
// Return the exact CLI result tag (Boolean or Int32), or zero if unsupported.
uint8_t linked_wrapped_result(std::string_view type, std::string_view name);
uint32_t linked_value_parameter(const std::vector<uint8_t>& blob, uint8_t result);
inline bool linked_wrapped_float(Kind kind) {
    return kind == Kind::HalfBits || kind == Kind::NFloatBits;
}

// Return the image-local value type token for an exact category overload.
// The binding registry compares its resolved definition with the CoreLib result.
uint32_t linked_category_result(std::string_view type, std::string_view name, const std::vector<uint8_t>& blob);

// Compare named slots in their own images. UnicodeCategory and OperationStatus
// have the same storage width but distinct definitions.
struct LinkedRuneTypes {
    uint32_t rune = 0;
    uint32_t enum_result = 0;
    uint32_t span = 0;
};
inline bool linked_rune_table_local(const Method& method) {
    return method.type == "System.Text.Rune" && (method.name == "GetUnicodeCategory" ||
           method.name == "IsLetterOrDigit" || method.name == "IsWhiteSpace");
}
bool linked_rune_shape(std::string_view name, const std::vector<uint8_t>& bytes,
                       LinkedRuneTypes& names, LinkedSignature& slots);
bool linked_rune_signature(const Module& module, const Method& method, LinkedSignature& result);

// The interface declaration and Rune's private implementation must use the
// same two span definitions and provider after resolving all TypeRefs.
struct LinkedRuneFormat {
    uint32_t destination = 0, format = 0, provider = 0;
};
bool linked_rune_format_shape(const std::vector<uint8_t>& bytes, bool utf8, LinkedRuneFormat& types);
bool linked_rune_format_slot(const Module&, const Method&, bool utf8, const LinkedRuneFormat&);
bool linked_rune_comparable_slot(const Module&, const Method&);

// These contracts are local to the verified CoreLib image. For a closed
// Decimal generic the caller must first resolve the actual MethodSpec token.
// The static Math / MathF / Half body owns the parameter. The instance
// readers borrow that private copy through a typed, read-only address.
Kind linked_exponent_kind(const Method& method);
bool linked_core_candidate(const Method& method, uint8_t argument);
bool linked_core_signature(const Module& module, const Method& method, uint8_t argument,
                           LinkedSignature& result);

// Apply the storage width of a validated tag, returning CLI stack bits.
uint64_t linked_narrow(uint8_t tag, uint64_t bits);

}  // namespace novaclr::vm::typed

#endif
