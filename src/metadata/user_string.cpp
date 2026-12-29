#include "metadata/user_string.h"

#include "metadata/image.h"

namespace novaclr::metadata {
namespace {

// ECMA-335 II.24.2.4. This flag is not a string terminator or a UTF-8 tag.
bool marked_control(uint16_t unit) {
    return (unit >= 1 && unit <= 8) || (unit >= 0x0e && unit <= 0x1f);
}

bool needs_special_handling(uint16_t unit) {
    return unit > 0xff || marked_control(unit) || unit == 0x27 || unit == 0x2d || unit == 0x7f;
}

}  // namespace

UserStringHeap::UserStringHeap(const PeView& pe)
    : UserStringHeap(pe.bytes(), pe.stream("#US")) {}

UserStringHeap::UserStringHeap(const std::vector<uint8_t>& bytes, FileRange range)
    : reader_(bytes, range), range_(range) {
    if (range_.size && reader_.read8(range_.offset) != 0) {
        throw ParseError{3, range_.offset, "invalid #US reserved byte"};
    }
}

FileRange UserStringHeap::payload(uint32_t token, size_t operand_file_offset,
                                  size_t max_code_units) const {
    return checked_payload(token, operand_file_offset, max_code_units, FlagRule::Cli);
}

FileRange UserStringHeap::checked_payload(uint32_t token, size_t operand_file_offset,
                                          size_t max_code_units, FlagRule rule) const {
    // Offsets are relative to the heap, not RIDs. Unreachable regions need
    // not consist of consecutive blobs, so validate only the referenced item.
    const size_t index = token & 0x00ffffffu;
    if ((token >> 24) != 0x70 || !index || index >= range_.size) {
        throw ParseError{3, operand_file_offset, "invalid ldstr user string token"};
    }
    const size_t start = range_.offset + index;
    const uint8_t first = reader_.read8(start);
    const size_t prefix = first < 0x80 ? 1 : (first < 0xc0 ? 2 : 4);
    if (first >= 0xe0) {
        throw ParseError{3, start, "invalid #US length prefix"};
    }
    reader_.require(start, prefix, "truncated #US length");
    size_t length = first & (prefix == 1 ? 0x7fu : (prefix == 2 ? 0x3fu : 0x1fu));
    for (size_t i = 1; i < prefix; ++i) {
        length = (length << 8) | reader_.read8(start + i);
    }
    if ((prefix == 2 && length < 128) || (prefix == 4 && length < 16384) || !(length & 1)) {
        throw ParseError{3, start, "invalid #US payload length"};
    }
    const size_t offset = start + prefix;
    reader_.require(offset, length, "truncated #US payload");
    if (length / 2 > max_code_units) {
        throw ParseError{7, start, "#US code unit limit exceeded"};
    }
    const size_t flag = offset + length - 1;
    // Roslyn (.NET 10) marks U+0080..U+00FF too. Allow either spelling
    // only where the CLI rule and that producer differ.
    bool latin1 = false;
    bool special = false;
    for (size_t pos = offset; pos < flag; pos += 2) {
        const uint16_t unit = reader_.read16(pos);
        const bool mark = rule == FlagRule::Cli ? needs_special_handling(unit) :
                          marked_control(unit) || unit >= 0x7f;
        if (mark) {
            special = true;
            break;
        }
        latin1 = latin1 || unit >= 0x80;
    }
    const uint8_t tag = reader_.read8(flag);
    if (tag > 1 || (tag == 0 && special) || (tag == 1 && !special && !latin1)) {
        throw ParseError{3, flag, "invalid #US terminal flag"};
    }
    return {offset, length};
}

std::u16string UserStringHeap::read(uint32_t token, size_t operand_file_offset,
                                    size_t max_code_units) const {
    return copy(payload(token, operand_file_offset, max_code_units));
}

std::u16string UserStringHeap::read_with_control_flags(uint32_t token, size_t operand_file_offset,
                                                       size_t max_code_units) const {
    return copy(checked_payload(token, operand_file_offset, max_code_units, FlagRule::ControlsOrNonAscii));
}

std::u16string UserStringHeap::copy(FileRange data) const {
    std::u16string result(data.size / 2, u'\0');
    for (size_t i = 0; i < result.size(); ++i) {
        result[i] = static_cast<char16_t>(reader_.read16(data.offset + 2 * i));
    }
    return result;
}

}  // namespace novaclr::metadata
