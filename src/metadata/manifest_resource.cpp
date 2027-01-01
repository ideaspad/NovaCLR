#include "manifest_resource.h"

#include "cli_image.h"

#include <unordered_set>

namespace novaclr::metadata {
namespace {

using U32 = std::uint32_t;

template<class Match>
U32 resolve(const CliImage& image, Match matches) {
    const auto& rows = image.tables();
    U32 token = 0;
    const auto count = rows.rows(0x28);
    for (U32 i = 1; i <= count; ++i) {
        const auto row = 0x28000000u | i;
        if (!matches(rows.string(rows.column(row, 2)))) {
            continue;
        }
        if (token) {
            throw Failure{Error::BadImage, "Duplicate manifest resource name", rows.file_offset(row, 2),
                          unknown_offset, row};
        }
        token = row;
    }
    return token;
}

U32 unit(Bytes text, U32 i) {
    return text.data[i] | (U32{text.data[i + 1]} << 8);
}

// #Strings has been checked for complete UTF-8 scalars by CliTables. Match
// a private UTF-16 import name without allocating, folding or normalizing.
// This comparison reads metadata only, never a .resources payload.
bool name_equal(std::string_view name, Bytes text) {
    U32 i = 0;
    while (!name.empty()) {
        if (i == text.size) return false;
        const auto lead = static_cast<unsigned char>(name.front());
        const U32 width = lead < 0x80 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
        if (width > name.size()) return false;
        U32 scalar = lead & (width == 1 ? 0x7fu : 0x7fu >> width);
        for (U32 j = 1; j < width; ++j) {
            scalar = (scalar << 6) | (static_cast<unsigned char>(name[j]) & 63u);
        }
        name.remove_prefix(width);
        if (scalar >= 0x10000) {
            scalar -= 0x10000;
            if (text.size - i < 4 || unit(text, i) != 0xd800u + (scalar >> 10)) return false;
            i += 2;
            scalar = 0xdc00u + (scalar & 1023u);
        }
        if (unit(text, i) != scalar) return false;
        i += 2;
    }
    return i == text.size;
}

bool valid_utf8(std::string_view text) noexcept {
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        if (lead == 0) {
            return false;
        }
        if (lead < 0x80) {
            ++i;
            continue;
        }
        if (lead < 0xc2 || lead > 0xf4) {
            return false;
        }
        const std::size_t width = lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
        if (width > text.size() - i) {
            return false;
        }
        const auto b1 = static_cast<unsigned char>(text[i + 1]);
        if ((lead == 0xe0 && b1 < 0xa0) || (lead == 0xed && b1 >= 0xa0) ||
            (lead == 0xf0 && b1 < 0x90) || (lead == 0xf4 && b1 >= 0x90)) {
            return false;
        }
        for (std::size_t j = 1; j < width; ++j) {
            if ((static_cast<unsigned char>(text[i + j]) & 0xc0u) != 0x80u) {
                return false;
            }
        }
        i += width;
    }
    return true;
}

}  // namespace

std::vector<std::string> ManifestResource::list_names(const CliImage& image) {
    const auto& rows = image.tables();
    const auto count = rows.rows(0x28);
    std::vector<std::string> names;
    names.reserve(count);
    std::unordered_set<std::string_view> seen;
    seen.reserve(count);
    for (U32 i = 1; i <= count; ++i) {
        const auto row = 0x28000000u | i;
        const auto name = rows.string(rows.column(row, 2));
        if (name.empty() || !valid_utf8(name)) {
            throw Failure{Error::BadImage, "Invalid manifest resource name", rows.file_offset(row, 2),
                          unknown_offset, row};
        }
        if (!seen.insert(name).second) {
            throw Failure{Error::BadImage, "Duplicate manifest resource name", rows.file_offset(row, 2),
                          unknown_offset, row};
        }
        // Validate visibility (Public | Private), embedded Implementation == 0,
        // and the 4-byte length prefix + payload bounds inside CLI Resources.
        (void)embedded(image, row);
        names.emplace_back(name);
    }
    return names;
}

std::optional<ManifestResource> ManifestResource::find(const CliImage& image, std::string_view name) {
    if (name.empty() || name.find('\0') != std::string_view::npos) {
        throw Failure{Error::BadArgument, "Expected a nonempty resource name without NUL"};
    }
    return embedded(image, resolve(image, [&](std::string_view key) { return name == key; }));
}

std::optional<ManifestResource> ManifestResource::find_utf16(const CliImage& image, Bytes name) {
    if (!name.data || !name.size || name.size % 2) {
        throw Failure{Error::BadArgument, "Expected a nonempty UTF-16 resource name"};
    }
    for (U32 i = 0; i < name.size; i += 2) {
        const auto u = unit(name, i);
        if (u >= 0xd800 && u < 0xdc00 && name.size - i >= 4 &&
            unit(name, i + 2) >= 0xdc00 && unit(name, i + 2) < 0xe000) {
            i += 2;
        } else if (!u || (u >= 0xd800 && u < 0xe000)) {
            throw Failure{Error::Unsupported, "Lossy manifest resource name"};
        }
    }
    return embedded(image, resolve(image, [&](std::string_view key) { return name_equal(key, name); }));
}

std::optional<ManifestResource> ManifestResource::embedded(const CliImage& image, U32 token) {
    const auto& rows = image.tables();
    if (!token) {
        return std::nullopt;
    }
    const auto flags = rows.column(token, 1);
    if (flags != 1 && flags != 2) {
        throw Failure{Error::BadImage, "Invalid manifest resource visibility", rows.file_offset(token, 1),
                      unknown_offset, token};
    }
    if (rows.column(token, 3) != 0) {
        throw Failure{Error::Unsupported, "External manifest resource", rows.file_offset(token, 3),
                      unknown_offset, token};
    }
    // Offset is relative to the CLI Resources directory, not an RVA. It
    // addresses a possibly unaligned little-endian DWORD before the payload.
    const auto& directory = image.pe().resources_;
    const auto offset = rows.column(token, 0);
    if (!directory || offset > directory->size || directory->size - offset < 4) {
        throw Failure{Error::BadImage, "Missing manifest resource length", rows.file_offset(token),
                      unknown_offset, token};
    }
    const auto* p = directory->data + offset;
    const auto length = U32{p[0]} | U32{p[1]} << 8 | U32{p[2]} << 16 | U32{p[3]} << 24;
    if (length > directory->size - offset - 4) {
        throw Failure{Error::BadImage, "Truncated manifest resource",
                      static_cast<U32>(p - image.file().data), unknown_offset, token};
    }
    return ManifestResource(directory, token, offset + 4, length);
}

ResourceLocation ManifestResource::location(const CliImage& image) const {
    read(image, 0, 0);
    const auto& rows = image.tables();
    return {image.assembly_name(), rows.string(rows.column(0x20000001, 8)),
            rows.string(rows.column(token_, 2)), rows.column(token_, 1), offset_, size_};
}

Bytes ManifestResource::read(const CliImage& image, std::uint64_t start, std::uint64_t count) const {
    const auto directory = directory_.lock();
    if (!directory || directory != image.pe().resources_) {
        throw Failure{Error::StaleHandle, "Manifest resource does not belong to this live image",
                      unknown_offset, unknown_offset, token_};
    }
    if (start > size_ || count > size_ - start) {
        throw Failure{Error::BadArgument, "Manifest resource read outside payload",
                      unknown_offset, unknown_offset, token_};
    }
    return {directory->data + offset_ + static_cast<std::uint32_t>(start),
            static_cast<std::uint32_t>(count)};
}

}  // namespace novaclr::metadata
