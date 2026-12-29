#ifndef NOVACLR_METADATA_TYPE_SPEC_H
#define NOVACLR_METADATA_TYPE_SPEC_H

#include "metadata/signature.h"
#include "metadata/tables.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace novaclr::metadata {

enum class ElementType : uint8_t {
    Void = 0x01, Boolean, Char, I1, U1, I2, U2, I4, U4, I8, U8, R4, R8, String,
    Pointer = 0x0f, ByRef, ValueType, Class, Var, Array, GenericInst, TypedByRef,
    NativeInt = 0x18, NativeUInt, FunctionPointer = 0x1b, Object, SzArray, MethodVar,
    RequiredModifier, OptionalModifier, Pinned = 0x45
};

struct TypeNode {
    ElementType kind{};
    size_t file_offset = 0;
    uint32_t type_token = 0;  // Full TypeDef/TypeRef token for named types and modifiers.
    uint32_t variable = 0;    // Var indexes the declaring type; MethodVar indexes the method.
    uint32_t rank = 0;
    std::vector<uint32_t> sizes;
    std::vector<int32_t> lower_bounds;
    uint8_t calling_convention = 0;
    uint32_t required_parameter_count = 0;
    // GenericInst: class/value type then arguments. FunctionPointer: result
    // then parameters. Modifiers and Pinned wrap their operand in wire order.
    std::vector<TypeNode> children;
};

struct GenericScope {
    uint32_t type_arity = 0;
    uint32_t method_arity = 0;
};

struct SpecOrigin {
    std::array<uint8_t, 16> mvid{};
    uint32_t token = 0;
    FileRange signature{};  // Checked #Blob payload, excluding the length prefix.
};

struct TypeSpec {
    SpecOrigin origin;
    TypeNode type;
};

struct MethodSpec {
    SpecOrigin origin;
    uint32_t method_token;  // Module-local MethodDef or MemberRef, still unresolved.
    std::vector<TypeNode> arguments;
};

enum class MethodSignatureKind { Definition, Reference, Standalone };

struct MethodSignatureTree {
    SpecOrigin origin;
    uint32_t generic_arity = 0;
    // Same layout as a function pointer: return slot first, then parameters.
    // The original convention flags and the fixed vararg prefix are retained.
    TypeNode signature;
};

struct FieldSignatureTree {
    SpecOrigin origin; // FieldDef or field MemberRef, including the FIELD header.
    TypeNode type;
};

// Decode a borrowed #Blob payload. Definition and Reference declare their own
// MVAR count in the header. Standalone inherits both caller arities. No method
// flags or GenericParam table are available at this layer. The returned origin
// has the supplied file range and no module identity or token.
MethodSignatureTree decode_method_signature_tree(const uint8_t* data, size_t size_bytes,
                                                 size_t file_offset, SignatureContext context,
                                                 MethodSignatureKind kind);
std::vector<TypeNode> decode_local_signature_tree(const uint8_t* data, size_t size_bytes,
                                                 size_t file_offset, SignatureContext context);
// FIELD followed by exactly one type, including ordered modifiers. VAR belongs
// to the declaring type. The field has no method generic parameters.
TypeNode decode_field_signature_tree(const uint8_t* data, size_t size_bytes,
                                     size_t file_offset, SignatureContext context);

// MethodDef derives both arities from local metadata and verifies Static.
// For MemberRef supply the referenced type's arity in scope.type_arity.
// StandAloneSig accepts call sites only, with the caller's generic scope.
// Field and local signatures are rejected at their first byte.
MethodSignatureTree read_method_signature(const PeView& pe, const Tables& tables, uint32_t token,
                                          GenericScope scope = {});
// The declaration scope also governs its locals and calli signatures.
GenericScope method_definition_scope(const Tables& tables, uint32_t method_def_token);

// Reuse one module's GenericParam index when inspecting many signatures.
// Both views and their immutable backing bytes must outlive the reader.
// Each returned tree owns its nodes and may outlive these views.
class MethodSignatureReader {
public:
    MethodSignatureReader(const PeView& pe, const Tables& tables);
    const PeView& pe() const noexcept { return pe_; }
    const Tables& tables() const noexcept { return tables_; }
    uint32_t type_arity(uint32_t type_def_token) const;
    GenericScope method_scope(uint32_t method_def_token) const;
    MethodSignatureTree read(uint32_t token, GenericScope scope = {}) const;
    // FieldDef derives VAR scope from its owner. For a field MemberRef the
    // caller scope applies to a TypeSpec parent, never to the field itself.
    FieldSignatureTree read_field(uint32_t token, GenericScope caller = {}) const;

private:
    const PeView& pe_;
    const Tables& tables_;
    std::map<uint32_t, uint32_t> arities_;  // TypeOrMethodDef coded index to arity.
};

// Scope is the caller's generic context, not the referenced method's arity.
// Trees own their children. Resolve their tokens only within the source module.
// Throws ParseError on malformed input (3) or a resource limit (7).
TypeSpec read_type_spec(const PeView& pe, const Tables& tables, uint32_t token,
                        GenericScope scope = {});
MethodSpec read_method_spec(const PeView& pe, const Tables& tables, uint32_t token,
                            GenericScope scope = {});

// Decode a single checked signature payload, borrowed only for this call.
TypeNode decode_type_spec(const uint8_t* data, size_t size_bytes, size_t file_offset,
                          SignatureContext context);
std::vector<TypeNode> decode_method_spec(const uint8_t* data, size_t size_bytes, size_t file_offset,
                                         SignatureContext context);

}  // namespace novaclr::metadata

#endif
