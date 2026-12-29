#include "pe.h"

#include "image.h"

#include <algorithm>

namespace novaclr::metadata {
namespace {

[[noreturn]] void invalid(size_t offset, const char* reason) {
    throw ParseError{3, offset, reason};
}

bool fits(size_t limit, size_t offset, size_t size) {
    return offset <= limit && size <= limit - offset;
}

// All ranges here already passed fits() against their containing view.
size_t end_of(FileRange range) {
    return range.offset + range.size;
}

// RVA ranges and file ranges have different coordinate systems. An error
// always identifies the file field that declared the offending extent.
struct Extent {
    size_t start;
    size_t size;
    size_t field_offset;
};

void check_disjoint(std::vector<Extent>& ranges, const char* reason) {
    std::sort(ranges.begin(), ranges.end(), [](const Extent& left, const Extent& right) {
        return left.start == right.start ? left.field_offset < right.field_offset
                                        : left.start < right.start;
    });
    size_t end = 0;
    for (const auto& range : ranges) {
        if (range.start < end) {
            invalid(range.field_offset, reason);
        }
        end = range.start + range.size;
    }
}

bool power_of_two(size_t n) {
    return n != 0 && (n & (n - 1)) == 0;
}

size_t padding(size_t offset) {
    return (4 - offset % 4) % 4;
}

}  // namespace

ByteReader::ByteReader(const std::vector<uint8_t>& bytes)
    : ByteReader(bytes, {0, bytes.size()}) {}

ByteReader::ByteReader(const std::vector<uint8_t>& bytes, FileRange range)
    : bytes_(bytes), range_(range) {
    if (!fits(bytes.size(), range.offset, range.size)) {
        invalid(range.offset, "range outside file");
    }
}

void ByteReader::require(size_t file_offset, size_t size, const char* reason) const {
    if (file_offset < range_.offset || !fits(end_of(range_), file_offset, size)) {
        invalid(file_offset, reason);
    }
}

uint8_t ByteReader::read8(size_t file_offset) const {
    require(file_offset, 1, "truncated uint8");
    return bytes_[file_offset];
}

uint16_t ByteReader::read16(size_t file_offset) const {
    require(file_offset, 2, "truncated uint16");
    return static_cast<uint16_t>(bytes_[file_offset] | (bytes_[file_offset + 1] << 8));
}

uint32_t ByteReader::read32(size_t file_offset) const {
    require(file_offset, 4, "truncated uint32");
    return static_cast<uint32_t>(bytes_[file_offset]) |
           (static_cast<uint32_t>(bytes_[file_offset + 1]) << 8) |
           (static_cast<uint32_t>(bytes_[file_offset + 2]) << 16) |
           (static_cast<uint32_t>(bytes_[file_offset + 3]) << 24);
}

uint64_t ByteReader::read64(size_t file_offset) const {
    require(file_offset, 8, "truncated uint64");
    return read32(file_offset) | (static_cast<uint64_t>(read32(file_offset + 4)) << 32);
}

PeView::PeView(const std::vector<uint8_t>& bytes) : bytes_(bytes) {
    const ByteReader file(bytes);
    file.require(0, 64, "PE truncated DOS header");
    if (file.read16(0) != 0x5a4d) {
        invalid(0, "PE invalid DOS signature");
    }
    const size_t pe = file.read32(0x3c);
    if (pe < 64 || !fits(bytes.size(), pe, 24)) {
        invalid(0x3c, "PE invalid header offset");
    }
    if (file.read32(pe) != 0x4550) {
        invalid(pe, "PE invalid signature");
    }
    const size_t count = file.read16(pe + 6);
    const size_t optional = pe + 24;
    const size_t optional_size = file.read16(pe + 20);
    if (optional_size < 2 || optional_size > bytes.size() - optional) {
        invalid(pe + 20, "PE truncated optional header");
    }
    const uint16_t magic = file.read16(optional);
    if (magic != 0x10b && magic != 0x20b) {
        invalid(optional, "PE invalid optional header");
    }
    const size_t directory_base = magic == 0x10b ? 96 : 112;
    if (optional_size < directory_base) {
        invalid(pe + 20, "PE missing directories");
    }
    const size_t directories = optional + directory_base;
    const size_t directory_count = file.read32(directories - 4);
    constexpr size_t cli_index = 14;
    if (directory_count <= cli_index || directory_count > (optional_size - directory_base) / 8) {
        invalid(directories - 4, "PE invalid directory count");
    }

    const size_t section_alignment = file.read32(optional + 32);
    const size_t file_alignment = file.read32(optional + 36);
    if (!power_of_two(section_alignment) || !power_of_two(file_alignment) ||
        section_alignment < file_alignment) {
        invalid(optional + 32, "PE invalid section alignment");
    }
    const size_t image_size = file.read32(optional + 56);
    const size_t headers = file.read32(optional + 60);
    const size_t table = optional + optional_size;
    if (headers < table || headers > bytes.size() || count == 0 || count > (headers - table) / 40) {
        invalid(pe + 6, "PE invalid section table");
    }
    std::vector<Extent> raw_ranges;
    std::vector<Extent> virtual_ranges;
    for (size_t i = 0; i < count; ++i) {
        const size_t row = table + i * 40;
        const size_t virtual_size = file.read32(row + 8);
        const uint32_t rva = file.read32(row + 12);
        const size_t raw_size = file.read32(row + 16);
        const size_t raw = file.read32(row + 20);
        const size_t extent = virtual_size == 0 ? raw_size : virtual_size;
        if (rva < headers || rva % section_alignment != 0 || !fits(image_size, rva, extent)) {
            invalid(row + 12, "PE invalid section RVA");
        }
        if (extent != 0) {
            virtual_ranges.push_back({rva, extent, row + 12});
        }
        if (raw_size != 0) {
            if (raw < headers || raw % file_alignment != 0 || !fits(bytes.size(), raw, raw_size)) {
                invalid(row + 20, "PE section outside file");
            }
            raw_ranges.push_back({raw, raw_size, row + 20});
            // Neither zero-fill nor raw file padding supplies method bytes.
            sections_.push_back({rva, {raw, std::min(extent, raw_size)}});
        }
    }
    check_disjoint(raw_ranges, "PE overlapping raw sections");
    check_disjoint(virtual_ranges, "PE overlapping virtual sections");
    std::sort(sections_.begin(), sections_.end(), [](const Section& left, const Section& right) {
        return left.rva < right.rva;
    });

    const auto directory = [&](size_t field, size_t minimum, const char* reason) {
        const auto mapped = map_rva(file.read32(field), field, reason);
        const size_t size = file.read32(field + 4);
        if (size < minimum || size > mapped.size) {
            invalid(field + 4, reason);
        }
        return FileRange{mapped.offset, size};
    };
    cli_ = directory(directories + cli_index * 8, 72, "CLI invalid directory");
    const size_t header_size = file.read32(cli_.offset);
    if (header_size < 72 || header_size > cli_.size) {
        invalid(cli_.offset, "CLI invalid header size");
    }
    metadata_ = directory(cli_.offset + 8, 20, "CLI invalid metadata directory");
    if (metadata_.offset < end_of(cli_) && cli_.offset < end_of(metadata_)) {
        invalid(cli_.offset + 8, "CLI overlapping metadata");
    }
    read_streams();
}

FileRange PeView::map_rva(uint32_t rva, size_t field_offset, const char* reason) const {
    auto section = std::upper_bound(sections_.begin(), sections_.end(), rva,
        [](uint32_t key, const Section& item) { return key < item.rva; });
    if (section == sections_.begin()) {
        invalid(field_offset, reason);
    }
    --section;
    const size_t delta = rva - section->rva;
    if (delta >= section->mapped.size) {
        invalid(field_offset, reason);
    }
    return {section->mapped.offset + delta, section->mapped.size - delta};
}

void PeView::read_streams() {
    const ByteReader root(bytes_, metadata_);
    const size_t start = metadata_.offset;
    if (root.read32(start) != 0x424a5342) {
        invalid(start, "metadata invalid signature");
    }
    const size_t length = root.read32(start + 12);
    if (length == 0 || length % 4 != 0 || length > metadata_.size - 20 ||
        root.read8(start + 16 + length - 1) != 0) {
        invalid(start + 12, "metadata invalid version length");
    }
    const size_t count = root.read16(start + 18 + length);
    size_t pos = start + 20 + length;
    std::vector<Extent> ranges;
    for (size_t i = 0; i < count; ++i) {
        root.require(pos, 12, "metadata truncated stream header");
        const size_t field = pos;
        const size_t offset = root.read32(pos);
        const size_t size = root.read32(pos + 4);
        if (offset % 4 != 0 || !fits(metadata_.size, offset, size)) {
            invalid(field, "metadata invalid stream range");
        }
        pos += 8;
        const size_t name_start = pos;
        while (pos - name_start < 32 && pos < end_of(metadata_) && bytes_[pos] != 0) {
            ++pos;
        }
        if (pos == name_start || pos == end_of(metadata_) || pos - name_start == 32) {
            invalid(name_start, "metadata invalid stream name");
        }
        const std::string_view name(reinterpret_cast<const char*>(bytes_.data() + name_start),
                                    pos - name_start);
        ++pos;
        const size_t pad = padding(pos - start);
        root.require(pos, pad, "metadata truncated name padding");
        pos += pad;
        const FileRange range{start + offset, size};
        if (!streams_.emplace(name, range).second) {
            invalid(name_start, "metadata duplicate stream");
        }
        if (size != 0) {
            ranges.push_back({range.offset, size, field});
        }
    }
    ranges.push_back({start, pos - start, start});
    check_disjoint(ranges, "metadata overlapping streams");
    if (streams_.count("#~") + streams_.count("#-") != 1 ||
        (stream("#~").size == 0 && stream("#-").size == 0)) {
        invalid(start, "metadata expected one tables stream");
    }
}

FileRange PeView::stream(std::string_view name) const {
    const auto it = streams_.find(name);
    return it == streams_.end() ? FileRange{} : it->second;
}

namespace {

// ECMA-335 II.25.4.5. Validate byte ranges here. Instruction boundaries,
// branching and stack behaviour belong to the IL verifier.
void check_clause(const ByteReader& reader, size_t at, bool fat, size_t il_size,
                  CatchTypeCounts counts) {
    const uint32_t flags = fat ? reader.read32(at) : reader.read16(at);
    const size_t try_start = fat ? reader.read32(at + 4) : reader.read16(at + 2);
    const size_t try_size = fat ? reader.read32(at + 8) : reader.read8(at + 4);
    const size_t handler_start = fat ? reader.read32(at + 12) : reader.read16(at + 5);
    const size_t handler_size = fat ? reader.read32(at + 16) : reader.read8(at + 7);
    const size_t extra_field = at + (fat ? 20 : 8);
    const uint32_t extra = reader.read32(extra_field);
    if (try_size == 0 || !fits(il_size, try_start, try_size) ||
        handler_size == 0 || !fits(il_size, handler_start, handler_size)) {
        invalid(at, "method invalid exception region");
    }
    if (flags == 0) {
        const uint32_t rid = extra & 0xffffff;
        uint32_t count = 0;
        switch (extra >> 24) {
        case 1: count = counts.type_ref; break;
        case 2: count = counts.type_def; break;
        case 0x1b: count = counts.type_spec; break;
        }
        if (rid == 0 || rid > count) {
            invalid(extra_field, "method invalid catch type");
        }
    } else if (flags == 1) {
        if (extra >= handler_start) {
            invalid(extra_field, "method invalid exception filter");
        }
    } else if (flags != 2 && flags != 4) {
        invalid(at, "method invalid exception clause");
    }
}

size_t read_sections(const ByteReader& reader, size_t pos, size_t il_size, CatchTypeCounts counts) {
    bool more;
    do {
        const size_t pad = padding(pos);
        reader.require(pos, pad + 4, "method truncated section header");
        pos += pad;
        const uint8_t flags = reader.read8(pos);
        const bool fat = (flags & 0x40) != 0;
        more = (flags & 0x80) != 0;
        const size_t size = fat ? reader.read32(pos) >> 8 : reader.read8(pos + 1);
        const size_t width = fat ? 24 : 12;
        if ((flags & 0x3f) != 1 || size <= 4 || (size - 4) % width != 0) {
            invalid(pos, "method invalid exception section");
        }
        reader.require(pos, size, "method truncated exception section");
        const size_t end = pos + size;
        for (size_t at = pos + 4; at < end; at += width) {
            check_clause(reader, at, fat, il_size, counts);
        }
        pos = end;
    } while (more);
    return pos;
}

}  // namespace

FileRange PeView::map_payload_rva(uint32_t rva, size_t field_offset, const char* reason) const {
    auto mapped = map_rva(rva, field_offset, reason);
    const size_t start = mapped.offset;
    for (const auto& reserved : {cli_, metadata_}) {
        if (start < reserved.offset) {
            mapped.size = std::min(mapped.size, reserved.offset - start);
        } else if (start < end_of(reserved)) {
            invalid(field_offset, reason);
        }
    }
    return mapped;
}

MethodBody PeView::method_body(uint32_t rva, size_t rva_field_offset, CatchTypeCounts counts) const {
    const auto mapped = map_payload_rva(rva, rva_field_offset, "method invalid RVA");
    const size_t start = mapped.offset;
    const ByteReader reader(bytes_, mapped);
    const uint8_t first = reader.read8(start);
    if ((first & 3) == 2) {
        const size_t size = first >> 2;
        if (size == 0 || size > mapped.size - 1) {
            invalid(start, "method truncated IL");
        }
        return {{start, size + 1}, {start + 1, size}, 0, 8, false, false};
    }
    if ((first & 3) != 3 || rva % 4 != 0) {
        invalid(start, "method invalid header");
    }
    reader.require(start, 12, "method truncated fat header");
    const uint16_t flags = reader.read16(start);
    if ((flags & 0xffe7) != 0x3003) {
        invalid(start, "method invalid fat flags or size");
    }
    const uint16_t max_stack = reader.read16(start + 2);
    const size_t size = reader.read32(start + 4);
    if (size == 0 || size > mapped.size - 12) {
        invalid(start + 4, "method truncated IL");
    }
    const uint32_t locals = reader.read32(start + 8);
    if (locals != 0 && ((locals >> 24) != 0x11 || (locals & 0xffffff) == 0)) {
        invalid(start + 8, "method invalid local signature");
    }
    const bool more = (flags & 8) != 0;
    const FileRange il{start + 12, size};
    const size_t end = more ? read_sections(reader, end_of(il), size, counts) : end_of(il);
    return {{start, end - start}, il, locals, max_stack, (flags & 16) != 0, more};
}

}  // namespace novaclr::metadata
