#include "cli_pe.h"

#include <algorithm>

namespace novaclr::metadata {
namespace {

using std::uint8_t;
using std::uint16_t;
using std::uint32_t;

[[noreturn]] void invalid(const char* reason, uint32_t file_offset) {
    throw Failure{Error::BadImage, reason, file_offset};
}

bool fits(uint32_t offset, uint32_t size, uint32_t limit) {
    return offset <= limit && size <= limit - offset;
}

bool power_of_two(uint32_t n) {
    return n != 0 && (n & (n - 1)) == 0;
}

// Callers first bound the complete record. Fields may be unaligned.
uint16_t u16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

uint32_t u32(const uint8_t* p) {
    return u16(p) | (static_cast<uint32_t>(u16(p + 2)) << 16);
}

uint32_t offset_of(Bytes file, const uint8_t* p) {
    return static_cast<uint32_t>(p - file.data);
}

bool is_token(uint32_t token, uint32_t table) {
    return (token >> 24) == table && (token & 0x00ffffffu) != 0;
}

// ECMA-335 II.25.4.6. The table reader checks actual row counts and the
// verifier later checks instruction boundaries and legal control flow.
EhClause read_clause(const uint8_t* p, uint32_t offset, bool fat, uint32_t code_size) {
    EhClause clause{};
    clause.file_offset = offset;
    clause.flags = fat ? u32(p) : u16(p);
    clause.try_offset = fat ? u32(p + 4) : u16(p + 2);
    clause.try_length = fat ? u32(p + 8) : p[4];
    clause.handler_offset = fat ? u32(p + 12) : u16(p + 5);
    clause.handler_length = fat ? u32(p + 16) : p[7];
    const uint32_t data = fat ? u32(p + 20) : u32(p + 8);
    clause.class_token_or_filter_offset = data;

    if (!clause.try_length || !fits(clause.try_offset, clause.try_length, code_size)) {
        invalid("invalid exception try range", offset + (fat ? 4 : 2));
    }
    if (!clause.handler_length || !fits(clause.handler_offset, clause.handler_length, code_size)) {
        invalid("invalid exception handler range", offset + (fat ? 12 : 5));
    }
    const uint32_t field = offset + (fat ? 20 : 8);
    switch (clause.flags) {
        case 0:  // catch
            if (!is_token(data, 1) && !is_token(data, 2) && !is_token(data, 27)) {
                invalid("invalid exception class token", field);
            }
            break;
        case 1:  // filter
            if (data >= clause.handler_offset) {
                invalid("invalid filter offset", field);
            }
            break;
        case 2:  // finally
        case 4:  // fault
            if (data != 0) {
                invalid("unexpected exception clause data", field);
            }
            break;
        default:
            invalid("invalid exception clause flags", offset);
    }
    return clause;
}

void read_eh_sections(Bytes tail, uint32_t base, uint32_t pos, MethodBody& body) {
    constexpr uint32_t max_clauses = 4096;
    bool more = true;
    while (more) {
        // Fat methods start at a four-byte boundary. Padding belongs neither
        // to the IL nor to the section's own size.
        const uint32_t padding = (4 - pos % 4) % 4;
        if (!fits(pos, padding + 4, tail.size)) {
            invalid("missing method section", base + pos);
        }
        pos += padding;
        const auto* section = tail.data + pos;
        const bool fat = (section[0] & 0x40) != 0;
        more = (section[0] & 0x80) != 0;
        const uint32_t size = fat ? u32(section) >> 8 : section[1];
        if (size < 4 || !fits(pos, size, tail.size)) {
            invalid("truncated method section", base + pos + 1);
        }
        if ((section[0] & 0x3f) != 1) {
            invalid("invalid method section kind", base + pos);
        }
        const uint32_t width = fat ? 24 : 12;
        if (size == 4 || (size - 4) % width != 0 || (!fat && u16(section + 2) != 0)) {
            invalid("invalid exception section header", base + pos);
        }
        if ((size - 4) / width > max_clauses - body.clauses.size()) {
            throw Failure{Error::LimitExceeded, "exception clause limit", base + pos};
        }
        for (uint32_t i = 4; i < size; i += width) {
            body.clauses.push_back(read_clause(section + i, base + pos + i, fat, body.il.size));
        }
        pos += size;
    }
}

}  // namespace

CliPe::CliPe(Bytes file, PeMode mode) : file_(file) {
    if (!file.data || !file.size) {
        throw Failure{Error::BadArgument, "missing image bytes"};
    }
    if (file.size < 64 || u16(file.data) != 0x5a4d) {
        invalid("invalid DOS header", 0);
    }
    const uint32_t pe = u32(file.data + 60);
    if (pe < 64 || !fits(pe, 24, file.size)) {
        invalid("invalid PE header offset", 60);
    }
    const auto* header = file.data + pe;
    if (u32(header) != 0x4550) {
        invalid("invalid PE signature", pe);
    }
    machine_ = u16(header + 4);
    const uint32_t count = u16(header + 6);
    if (!count || count > 96) {
        invalid("invalid PE section count", pe + 6);
    }
    if ((u16(header + 22) & 2) == 0) {
        invalid("PE is not an executable image", pe + 22);
    }
    const uint32_t optional = pe + 24;
    const uint32_t size = u16(header + 20);
    if (size < 2 || !fits(optional, size, file.size)) {
        invalid("invalid PE optional header size", pe + 20);
    }
    const uint16_t magic = u16(file.data + optional);
    pe32_plus_ = magic == 0x20b;
    if (!pe32_plus_ && magic != 0x10b) {
        invalid("invalid PE optional header magic", optional);
    }
    const uint32_t directory_start = pe32_plus_ ? 112 : 96;
    if (size < directory_start) {
        invalid("truncated PE optional header", pe + 20);
    }
    const uint32_t directories = u32(file.data + optional + directory_start - 4);
    if (directories <= 14 || directories > (size - directory_start) / 8) {
        invalid("invalid PE data directory count", optional + directory_start - 4);
    }
    read_sections(optional + size, count, optional);
    read_cli(optional + directory_start + 14 * 8, mode);
}

void CliPe::read_sections(uint32_t offset, uint32_t count, uint32_t optional) {
    const auto* header = file_.data + optional;
    const uint32_t section_alignment = u32(header + 32);
    const uint32_t file_alignment = u32(header + 36);
    const uint32_t image_size = u32(header + 56);
    const uint32_t header_size = u32(header + 60);
    if (!power_of_two(section_alignment) || !power_of_two(file_alignment) ||
        file_alignment > section_alignment || file_alignment > 65536 ||
        (section_alignment >= 4096 ? file_alignment < 512 : section_alignment != file_alignment)) {
        invalid("invalid PE alignment", optional + 32);
    }
    if (image_size < header_size || image_size % section_alignment != 0) {
        invalid("invalid PE image size", optional + 56);
    }
    if (header_size > file_.size || header_size % file_alignment != 0 ||
        !fits(offset, count * 40, header_size)) {
        invalid("invalid PE header size", optional + 60);
    }

    uint32_t virtual_end = header_size;
    sections_.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t pos = offset + i * 40;
        const auto* row = file_.data + pos;
        const uint32_t rva = u32(row + 12);
        const uint32_t raw = u32(row + 16);
        const uint32_t start = u32(row + 20);
        const uint32_t extent = u32(row + 8) ? u32(row + 8) : raw;
        if (rva < virtual_end || rva % section_alignment != 0 || !fits(rva, extent, image_size)) {
            invalid("invalid PE virtual section range", pos + 12);
        }
        virtual_end = rva + extent;
        if (!raw) {
            continue;
        }
        if (start < header_size || start % file_alignment || raw % file_alignment ||
            !fits(start, raw, file_.size)) {
            invalid("invalid PE raw section range", pos + 20);
        }
        for (uint32_t prev = offset; prev < pos; prev += 40) {
            const uint32_t other_size = u32(file_.data + prev + 16);
            const uint32_t other = u32(file_.data + prev + 20);
            if (other_size && start < other + other_size && other < start + raw) {
                invalid("overlapping PE raw sections", pos + 20);
            }
        }
        // Neither on-disk alignment padding nor virtual zero fill is IL.
        sections_.push_back({rva, std::min(raw, extent), start});
    }
}

Bytes CliPe::mapped_tail(uint32_t rva, uint32_t source_offset) const {
    for (const auto& s : sections_) {
        if (rva >= s.rva && rva - s.rva < s.size) {
            const uint32_t delta = rva - s.rva;
            return {file_.data + s.file_offset + delta, s.size - delta};
        }
    }
    invalid("unmapped CLI address", source_offset);
}

Bytes CliPe::at_rva(uint32_t rva, uint32_t size) const {
    const Bytes tail = mapped_tail(rva, unknown_offset);
    if (size > tail.size) {
        invalid("CLI range exceeds section", offset_of(file_, tail.data));
    }
    return {tail.data, size};
}

void CliPe::read_cli(uint32_t directory, PeMode mode) {
    // The CLI header and its directories are disjoint materialized ranges.
    const auto add_directory = [this](uint32_t field, uint32_t minimum) {
        const uint32_t rva = u32(file_.data + field);
        const uint32_t size = u32(file_.data + field + 4);
        const Bytes tail = mapped_tail(rva, field);
        if (size < minimum || size > tail.size) {
            invalid("invalid CLI directory size", field + 4);
        }
        for (const Bytes prior : directories_) {
            if (prior.data < tail.data + size && tail.data < prior.data + prior.size) {
                invalid("overlapping CLI directories", field);
            }
        }
        directories_.push_back({tail.data, size});
        return directories_.back();
    };
    const Bytes cli = add_directory(directory, 72);
    const uint32_t base = offset_of(file_, cli.data);
    const uint32_t cb = u32(cli.data);
    if (cb < 72 || cb > cli.size) {
        invalid("invalid CLI header size", base);
    }
    if (u16(cli.data + 4) == 0) {
        invalid("invalid CLI runtime version", base + 4);
    }
    flags_ = u32(cli.data + 16);
    const bool framework = mode == PeMode::FrameworkIL;
    if ((!framework && (flags_ & 1) == 0) || (flags_ & 0x10) != 0) {
        throw Failure{Error::Unsupported, "requires an IL-only image", base + 16};
    }
    if ((flags_ & ~0x3001fu) != 0) {
        invalid("invalid CLI flags", base + 16);
    }
    entry_point_offset_ = base + 20;
    entry_point_ = u32(cli.data + 20);
    if (is_token(entry_point_, 38)) {
        throw Failure{Error::Unsupported, "entry point in another file", base + 20};
    }
    if (entry_point_ && !is_token(entry_point_, 6)) {
        invalid("invalid managed entry point", base + 20);
    }
    metadata_ = add_directory(base + 8, 16);
    bool ready_to_run = false;
    for (uint32_t pos = 24; pos < 72; pos += 8) {
        if (u32(cli.data + pos) || u32(cli.data + pos + 4)) {
            const Bytes data = add_directory(base + pos, 1);
            if (pos == 24) {
                resources_ = std::make_shared<const Bytes>(data);
            }
            if (pos == 64 && framework) {
                // .NET 10 ReadyToRun v16. Bound the header and section table
                // without interpreting any native entry points or fixups.
                const uint32_t start = offset_of(file_, data.data);
                if (data.size < 16 || u32(data.data) != 0x00525452 ||
                    u32(data.data + 12) > (data.size - 16) / 12) {
                    invalid("invalid ReadyToRun header", start);
                }
                if (u16(data.data + 4) != 16 || (u32(data.data + 8) & 0x30) != 0) {
                    throw Failure{Error::Unsupported, "requires standalone .NET 10 ReadyToRun", start};
                }
                ready_to_run = true;
            } else if (pos >= 40) {
                throw Failure{Error::Unsupported, "unsupported native CLI directory", base + pos};
            }
        }
    }
    if ((flags_ & 1) == 0 && !ready_to_run) {
        throw Failure{Error::Unsupported, "missing framework IL container", base + 16};
    }
}

MethodBody CliPe::body(uint32_t rva) const {
    Bytes tail = mapped_tail(rva, unknown_offset);
    const uint32_t base = offset_of(file_, tail.data);
    for (const Bytes dir : directories_) {
        if (dir.data < tail.data + tail.size && tail.data < dir.data + dir.size) {
            if (tail.data >= dir.data) {
                invalid("method starts in a CLI directory", base);
            }
            tail.size = static_cast<uint32_t>(dir.data - tail.data);
        }
    }

    MethodBody result{};
    uint32_t header_size = 1;
    uint32_t code_size = 0;
    if ((tail.data[0] & 3) == 2) {
        code_size = tail.data[0] >> 2;
        result.max_stack = 8;
    } else if ((tail.data[0] & 3) == 3) {
        if (rva % 4 != 0 || tail.size < 12) {
            invalid("misaligned or truncated fat method", base);
        }
        const uint16_t flags = u16(tail.data);
        if ((flags >> 12) != 3 || (flags & 0x0fe4) != 0) {
            invalid("invalid fat method header", base);
        }
        header_size = 12;
        result.has_eh = (flags & 8) != 0;
        result.init_locals = (flags & 0x10) != 0;
        result.max_stack = u16(tail.data + 2);
        code_size = u32(tail.data + 4);
        result.local_signature = u32(tail.data + 8);
        if (result.local_signature && !is_token(result.local_signature, 17)) {
            invalid("invalid local signature token", base + 8);
        }
    } else {
        invalid("invalid IL method format", base);
    }
    if (!code_size || !fits(header_size, code_size, tail.size)) {
        invalid("invalid IL code size", base + (header_size == 1 ? 0 : 4));
    }
    result.il = {tail.data + header_size, code_size};
    result.file_offset = base + header_size;
    if (result.has_eh) {
        read_eh_sections(tail, base, header_size + code_size, result);
    }
    return result;
}

}  // namespace novaclr::metadata
