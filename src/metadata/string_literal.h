#ifndef NOVACLR_METADATA_STRING_LITERAL_H
#define NOVACLR_METADATA_STRING_LITERAL_H

#include "metadata/cli_image.h"

namespace novaclr::metadata {

// The low bits are an offset within this exact image's #US stream, never
// a table row or a string identifier shared between modules. Offset zero
// is reserved. Empty literals have a real record with a trailing flag.
inline Bytes string_literal(const CliImage& image, std::uint32_t token) {
    const auto offset = token & 0x00ffffffu;
    if ((token >> 24) != 0x70 || !offset) {
        throw Failure{Error::BadImage, "Invalid user string token", unknown_offset, unknown_offset, token};
    }
    try {
        return image.tables().user_string(offset);
    } catch (Failure& failure) {
        failure.token = token;
        throw;
    }
}

}  // namespace novaclr::metadata

#endif
