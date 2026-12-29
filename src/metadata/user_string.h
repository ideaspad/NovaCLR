#ifndef NOVACLR_METADATA_USER_STRING_H
#define NOVACLR_METADATA_USER_STRING_H

#include "metadata/pe.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace novaclr::metadata {

// The image bytes are borrowed and must remain immutable. The PeView itself
// need not outlive this object. No string is allocated until read() succeeds
// in checking the referenced payload and caller-supplied code unit budget.
class UserStringHeap {
public:
    explicit UserStringHeap(const PeView& pe);
    UserStringHeap(const std::vector<uint8_t>& bytes, FileRange range);

    // Full 0x70xxxxxx token. The operand's file offset identifies an invalid
    // token; malformed entries report their own file position in ParseError.
    // The returned range omits the length prefix but includes the flag byte.
    FileRange payload(uint32_t token, size_t operand_file_offset,
                      size_t max_code_units = 0x00ffffffu) const;

    // Return owned UTF-16 code units without the flag. Preserve embedded NUL
    // and unpaired surrogate code units, as required for System.String.
    std::u16string read(uint32_t token, size_t operand_file_offset,
                        size_t max_code_units = 0x00ffffffu) const;

    // A verified implementation image may mark only U+0001..0008,
    // U+000E..001F and U+007F or higher. Select this explicitly after
    // checking the producer above the metadata layer. Never retry malformed
    // caller input using another convention.
    std::u16string read_with_control_flags(uint32_t token, size_t operand_file_offset,
                                           size_t max_code_units) const;

private:
    enum class FlagRule { Cli, ControlsOrNonAscii };
    FileRange checked_payload(uint32_t token, size_t operand_file_offset,
                              size_t max_code_units, FlagRule rule) const;
    std::u16string copy(FileRange data) const;
    ByteReader reader_;
    FileRange range_;
};

}  // namespace novaclr::metadata

#endif
