#ifndef NOVACLR_METADATA_SIGNATURE_H
#define NOVACLR_METADATA_SIGNATURE_H

#include <cstddef>
#include <cstdint>
#include <string>

namespace novaclr::metadata {

struct SignatureContext {
    uint32_t type_defs;
    uint32_t type_refs;
    uint32_t type_arity;
    uint32_t method_arity;
};

struct MethodSignature {
    std::string text;  // Empty if the ABI has no spelling. Retain the original blob for identity.
    bool supported;
    uint8_t calling_convention;
    uint32_t parameter_count;
};

struct LocalSignature {
    uint32_t count;
    bool all_i32;  // I4 stack values: signed or unsigned 32-bit locals.
};

// Borrow a checked #Blob payload (excluding its length) for the call. Diagnostics
// use file_offset of the first payload byte, including when a nested read fails.
MethodSignature decode_method_signature(const uint8_t* data, size_t size_bytes, size_t file_offset,
                                        SignatureContext context, bool is_static);
LocalSignature decode_local_signature(const uint8_t* data, size_t size_bytes, size_t file_offset,
                                      SignatureContext context);

}  // namespace novaclr::metadata

#endif
