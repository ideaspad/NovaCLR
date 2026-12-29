#ifndef NOVACLR_VM_TYPED_LINKED_SPAN_H
#define NOVACLR_VM_TYPED_LINKED_SPAN_H

#include "vm/typed/linked_scalar.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

// Owned result of evaluating a closed, side-effect-free CoreLib byte table
// initializer. Metadata tokens are scoped to the caller's verified image.
struct LinkedByteTable {
    std::vector<uint8_t> bytes;
    uint32_t field = 0;
    uint32_t constructor = 0;
    uint32_t reference_test = 0;
    uint32_t instructions = 0;
};

bool linked_byte_table(const Module& module, const Method& getter, LinkedByteTable& result);
bool linked_byte_table_edge(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge);
bool linked_external_bytes(const Module& module, const Method& method, const LinkedModules& bindings,
                           LinkedSignature& slots);
bool linked_byte_helper_call(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge);
bool linked_byte_reference_caller(const Module& module, const Method& method);

// Validate the closed receiver, required modifier and any named element
// before following their shared System.Runtime dependency.
const LinkedSpanBorrow* linked_span_request(const Module& source, uint32_t member, uint32_t& assembly_ref,
                                           uint8_t& count);
const Method* linked_span_definition(const Module& core, uint32_t owner, std::string_view name,
                                     uint32_t modifier, uint8_t count);
const Method* linked_span_ctor(const LinkedFunction& caller, uint32_t member);
bool valid_span_ctor(const LinkedFunction& body);

// The FieldRVA creation intrinsic is available for UInt32 only with an
// explicitly selected definition. The plain Int32-only binder stays strict.
bool linked_span_data_request(const Module& source, uint32_t token, uint32_t& assembly, uint32_t& member);
const Method* linked_span_data_definition(const Module& core, uint32_t helpers, uint32_t type, uint32_t handle);

// Return the declared CLI result tag for public Unicode numeric readers.
// The full parameter list and the CoreLib owner are verified separately.
inline uint8_t linked_char_numeric_tag(std::string_view type, std::string_view name) {
    const bool info = type == "System.Globalization.CharUnicodeInfo";
    if ((info || type == "System.Char") && name == "GetNumericValue") return 0x0d;
    return info && (name == "GetDigitValue" || name == "GetDecimalDigitValue") ? 8 : 0;
}

// The only byte-table reader layouts verified by linked_span_locals.
// Preserve the CLI Char tag when an indexed predicate caches its code unit.
inline bool linked_byte_table_locals(const std::vector<Type>& locals) {
    return (locals.size() == 1 && locals[0] == linked_byte_span) ||
           (locals.size() == 2 && locals[0] == Type{Kind::I32, 3} && locals[1] == linked_byte_span);
}

inline uint32_t linked_table_element(const std::vector<Type>& locals) {
    if (linked_byte_table_locals(locals)) return 5;
    if (locals.size() == 2 && locals[1].kind == Kind::LinkedU32Span) {
        const auto element = locals[1].token;
        if ((element == 12 && locals[0] == Type{Kind::F32}) ||
            (element == 13 && locals[0] == Type{Kind::F64})) return element;
    }
    return 0; // Original untagged UInt32 table.
}

// Internal CoreLib edges only. A MemberRef closes a read-only span of
// UInt32, Byte, Char, Single or Double, or a writable Byte/Char span. Never infer
// the closure from a bare MethodDef, a receiver's evaluation-stack width
// or a method type argument.
bool linked_span_signature(const Module& module, const Method& method, LinkedSignature& slots);
const LinkedSpanBorrow* linked_rune_span_borrow(Kind kind);
const Method* linked_span_method(const Module& module, uint32_t member_ref, uint32_t element = 0,
                                 const LinkedSpanBorrow* borrow = nullptr);
bool linked_byte_reference_signature(const Module& module, const Method& method, LinkedSignature& slots);
bool linked_byte_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge);
bool linked_span_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge);
bool linked_span_service(const LinkedFunction& caller, const Method& method,
                         const std::vector<uint8_t>& arguments, LinkedEdge& edge);
bool linked_span_locals(const Module& module, const Method& method, std::vector<Type>& locals);

}  // namespace novaclr::vm::typed

#endif
