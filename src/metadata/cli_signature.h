#ifndef NOVACLR_METADATA_CLI_SIGNATURE_H
#define NOVACLR_METADATA_CLI_SIGNATURE_H

#include "base/kernel.h"

#include <cstdint>
#include <vector>

namespace novaclr::metadata {

class CliTables;

struct MethodSignature {
    std::uint32_t parameter_count;
    bool is_i32;
};

enum class SignatureKind {
    MethodDef, MemberRef, Field, Property, StandAlone, Local, TypeSpec, MethodSpec
};

struct CustomModifier {
    bool required;
    std::uint32_t token;
};

// ECMA-335 II.23.2. Tokens are decoded in the originating metadata scope.
// Children are the element of a wrapped type, generic arguments, or the
// result followed by the parameters of a function pointer.
struct TypeSignature {
    std::uint8_t element = 0;
    std::uint8_t generic_kind = 0;  // CLASS or VALUETYPE for GENERICINST
    std::uint32_t token = 0;
    std::uint32_t index = 0;  // VAR or MVAR
    bool pinned = false;
    std::vector<CustomModifier> modifiers;
    std::vector<TypeSignature> children;
    std::uint32_t rank = 0;
    std::vector<std::uint32_t> sizes;
    std::vector<std::int32_t> lower_bounds;
    std::uint8_t calling_convention = 0;
    std::uint32_t generic_count = 0;
    std::uint32_t sentinel = unknown_offset;
};

struct SignatureTree {
    SignatureKind kind{};
    std::uint8_t calling_convention = 0;
    std::uint32_t generic_count = 0;
    std::uint32_t sentinel = unknown_offset;  // index of first optional argument
    TypeSignature return_type;  // also Field and TypeSpec
    std::vector<TypeSignature> parameters;  // also Local
    std::vector<TypeSignature> type_arguments;  // MethodSpec
};

// Blob inputs exclude their heap length. Results own all decoded data.
// Only the table pass validates referenced rows and reports file locations.
SignatureTree parse_signature(Bytes blob, SignatureKind kind);
MethodSignature method_signature(Bytes blob);
std::uint32_t i32_locals(Bytes blob);
void validate_signatures(const CliTables& tables, Bytes file);

}  // namespace novaclr::metadata

#endif
