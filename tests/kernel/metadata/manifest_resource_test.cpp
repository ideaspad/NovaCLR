#include "loader/framework_input.h"
#include "metadata/manifest_resource.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace novaclr;
using metadata::CliImage;
using metadata::ManifestResource;
using File = std::vector<std::uint8_t>;
using U32 = std::uint32_t;

void check(bool valid, const char* message) {
    if (!valid) {
        throw std::runtime_error(message);
    }
}

template<class Action>
void reject(Error error, Action action, U32 offset = unknown_offset, U32 token = 0) {
    try {
        action();
    } catch (const Failure& failure) {
        check(failure.code == error, failure.reason);
        if (token) {
            check(failure.file_offset == offset && failure.token == token, "wrong failure location");
        }
        return;
    }
    throw std::runtime_error("missing resource rejection");
}

File read_file(const char* name) {
    std::ifstream input(name, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(input.tellg());
    check(size > 0 && size <= UINT32_MAX, "file size");
    File data(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(data.data()), size);
    check(input.good(), "input read");
    return data;
}

Bytes bytes(const File& data) {
    return {data.data(), static_cast<U32>(data.size())};
}

void verify_framework(const char* path, const char* expected) {
    // Release the original file buffer immediately. Only the authenticated
    // private snapshot should remain as the source of every returned byte.
    const loader::FrameworkInput core(bytes(read_file(path)), "win-x64", loader::FrameworkRole::CoreLib);
    const auto& image = core.image();
    const auto entry = ManifestResource::find(image, "System.Private.CoreLib.Strings.resources");
    const auto oracle = read_file(expected);
    check(entry && entry->size() == 195359 && entry->size() == oracle.size(), "CoreLib resource size");
    const auto location = entry->location(image);
    check(location.assembly == "System.Private.CoreLib" && location.culture.empty() &&
          location.name == "System.Private.CoreLib.Strings.resources" && location.length == oracle.size() &&
          location.offset == image.tables().column(entry->token(), 0) + 4, "CoreLib resource identity");
    const auto payload = entry->read(image, 0, entry->size());
    check(payload.size == oracle.size() && std::memcmp(payload.data, oracle.data(), payload.size) == 0,
          "different resource bytes from the Microsoft reference");
    check(payload.size >= 4 && payload.data[0] == 0xce && payload.data[1] == 0xca &&
          payload.data[2] == 0xef && payload.data[3] == 0xbe, "CoreLib .resources magic");
    const auto names = ManifestResource::list_names(image);
    check(names.size() == 4 &&
          names[0] == "System.Private.CoreLib.Strings.resources" &&
          names[1] == "ILLink.Descriptors.xml" &&
          names[2] == "ILLink.Substitutions.xml" &&
          names[3] == "ILLink.LinkAttributes.xml",
          "CoreLib manifest resource name enumeration mismatch");
    check(ManifestResource::find(image, names[1])->size() == 53618 &&
          ManifestResource::find(image, names[2])->size() == 7395 &&
          ManifestResource::find(image, names[3])->size() == 4512,
          "CoreLib secondary manifest resource sizes mismatch");
    const auto offset = static_cast<U32>(payload.data - image.file().data);
    std::printf("CoreLib row %08x, file offset %u, %u matching bytes\n", entry->token(), offset, payload.size);
    check(!ManifestResource::find(image, "System.Private.CoreLib.Strings.RESOURCES"), "case changed");
}

struct SyntheticResourceEntry {
    std::string name;
    U32 flags;
    U32 implementation;
    std::vector<std::uint8_t> payload;
};

File build_synthetic_resource_pe(const std::vector<SyntheticResourceEntry>& entries,
                                 bool emit_resources_dir = true) {
    auto put16 = [](File& out, std::uint16_t v) {
        out.push_back(static_cast<std::uint8_t>(v & 0xffu));
        out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xffu));
    };
    auto put32 = [](File& out, U32 v) {
        for (U32 i = 0; i < 4; ++i) {
            out.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xffu));
        }
    };
    auto put64 = [](File& out, std::uint64_t v) {
        for (U32 i = 0; i < 8; ++i) {
            out.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xffu));
        }
    };

    File strings{0};
    auto add_str = [&](std::string_view s) -> std::uint16_t {
        if (s.empty()) return 0;
        const auto pos = static_cast<std::uint16_t>(strings.size());
        strings.insert(strings.end(), s.begin(), s.end());
        strings.push_back(0);
        return pos;
    };
    const auto s_mod = add_str("SyntheticRes.dll");
    const auto s_asm = add_str("SyntheticRes");
    const auto s_module_type = add_str("<Module>");
    const auto s_core = add_str("System.Private.CoreLib");

    File res_dir;
    struct Row { U32 offset; U32 flags; std::uint16_t name; std::uint16_t impl; };
    std::vector<Row> res_rows;
    for (const auto& e : entries) {
        const auto off = static_cast<U32>(res_dir.size());
        put32(res_dir, static_cast<U32>(e.payload.size()));
        res_dir.insert(res_dir.end(), e.payload.begin(), e.payload.end());
        res_rows.push_back({off, e.flags, add_str(e.name), static_cast<std::uint16_t>(e.implementation)});
    }

    File blobs{0, 8, 0x7c, 0xec, 0x85, 0xd7, 0xbe, 0xa7, 0x79, 0x8e};
    File md(28, 0);
    auto patch32 = [&](U32 pos, U32 v) {
        for (U32 i = 0; i < 4; ++i) {
            md[pos + i] = static_cast<std::uint8_t>((v >> (8 * i)) & 0xffu);
        }
    };
    auto align4 = [&] { while (md.size() % 4u != 0u) md.push_back(0); };
    patch32(0, 0x424a5342u);
    md[4] = 1;
    md[6] = 1;
    patch32(12, 8);
    md[16] = 'v'; md[17] = '4'; md[18] = '.'; md[19] = '0';
    md[26] = 5;

    auto add_hdr = [&](const char* name) {
        const auto pos = static_cast<U32>(md.size());
        md.resize(pos + 8, 0);
        while (*name) md.push_back(static_cast<std::uint8_t>(*name++));
        md.push_back(0);
        align4();
        return pos;
    };
    const auto h_til = add_hdr("#~");
    const auto h_str = add_hdr("#Strings");
    const auto h_blb = add_hdr("#Blob");
    const auto h_gid = add_hdr("#GUID");
    const auto h_us = add_hdr("#US");
    auto close_stream = [&](U32 hdr, U32 start) {
        align4();
        patch32(hdr, start);
        patch32(hdr + 4, static_cast<U32>(md.size()) - start);
    };

    const auto til_start = static_cast<U32>(md.size());
    put32(md, 0);
    put32(md, 0x01000002u);
    std::uint64_t valid = (std::uint64_t{1} << 0) | (std::uint64_t{1} << 2) |
                          (std::uint64_t{1} << 32) | (std::uint64_t{1} << 35);
    if (!res_rows.empty()) {
        valid |= (std::uint64_t{1} << 40);
    }
    put64(md, valid);
    put64(md, 0);
    put32(md, 1);  // Module
    put32(md, 1);  // TypeDef
    put32(md, 1);  // Assembly
    put32(md, 1);  // AssemblyRef
    if (!res_rows.empty()) {
        put32(md, static_cast<U32>(res_rows.size()));  // ManifestResource (0x28)
    }

    // Module
    put16(md, 0); put16(md, s_mod); put16(md, 1); put16(md, 0); put16(md, 0);
    // TypeDef (<Module>)
    put32(md, 0); put16(md, s_module_type); put16(md, 0); put16(md, 0); put16(md, 1); put16(md, 1);
    // Assembly
    put32(md, 0x8004u);
    put16(md, 1); put16(md, 0); put16(md, 0); put16(md, 0);
    put32(md, 0); put16(md, 0); put16(md, s_asm); put16(md, 0);
    // AssemblyRef
    put16(md, 10); put16(md, 0); put16(md, 0); put16(md, 0);
    put32(md, 0); put16(md, 1); put16(md, s_core); put16(md, 0); put16(md, 0);
    // ManifestResource (0x28): Offset(4), Flags(4), Name(2), Implementation(2)
    for (const auto& r : res_rows) {
        put32(md, r.offset);
        put32(md, r.flags);
        put16(md, r.name);
        put16(md, r.impl);
    }
    close_stream(h_til, til_start);

    const auto str_start = static_cast<U32>(md.size());
    md.insert(md.end(), strings.begin(), strings.end());
    close_stream(h_str, str_start);

    const auto blb_start = static_cast<U32>(md.size());
    md.insert(md.end(), blobs.begin(), blobs.end());
    close_stream(h_blb, blb_start);

    const auto gid_start = static_cast<U32>(md.size());
    for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<std::uint8_t>(0x30u + i));
    close_stream(h_gid, gid_start);

    const auto us_start = static_cast<U32>(md.size());
    md.push_back(0);
    close_stream(h_us, us_start);

    constexpr U32 kTextRva = 0x2000u;
    constexpr U32 kMdOff = 0x80u;
    const auto res_off = (kMdOff + static_cast<U32>(md.size()) + 15u) & ~15u;
    const bool has_res = emit_resources_dir && !res_dir.empty();
    const auto text_vsize = has_res ? (res_off + static_cast<U32>(res_dir.size())) : res_off;
    const auto text_raw = (text_vsize + 0x1ffu) & ~0x1ffu;
    const auto image_size = kTextRva + ((text_vsize + 0x1fffu) & ~0x1fffu);

    File pe(0x200u + text_raw, 0);
    auto w = [&](U32 off, U32 val, U32 width = 4) {
        for (U32 i = 0; i < width; ++i) {
            pe[off + i] = static_cast<std::uint8_t>((val >> (8 * i)) & 0xffu);
        }
    };
    w(0, 0x5a4du, 2);
    w(60, 0x80u, 4);
    w(0x80, 0x00004550u, 4);
    w(0x84, 0x014cu, 2);
    w(0x86, 1u, 2);
    w(0x94, 0xe0u, 2);
    w(0x96, 0x2022u, 2);
    w(0x98, 0x010bu, 2);
    w(0x9a, 0x30u, 1);
    w(0x9c, text_raw, 4);
    w(0xac, kTextRva, 4);
    w(0xb4, 0x10000000u, 4);
    w(0xb8, 0x2000u, 4);
    w(0xbc, 0x0200u, 4);
    w(0xc0, 4u, 2);
    w(0xc8, 4u, 2);
    w(0xd0, image_size, 4);
    w(0xd4, 0x200u, 4);
    w(0xdc, 3u, 2);
    w(0xde, 0x8540u, 2);
    w(0xe0, 0x100000u, 4);
    w(0xe4, 0x1000u, 4);
    w(0xe8, 0x100000u, 4);
    w(0xec, 0x1000u, 4);
    w(0xf4, 16u, 4);
    w(0x168, kTextRva, 4);
    w(0x16c, 0x48u, 4);
    std::memcpy(pe.data() + 0x178, ".text\0\0\0", 8);
    w(0x180, text_vsize, 4);
    w(0x184, kTextRva, 4);
    w(0x188, text_raw, 4);
    w(0x18c, 0x200u, 4);
    w(0x19c, 0x60000020u, 4);
    w(0x200, 0x48u, 4);
    w(0x204, 2u, 2);
    w(0x206, 5u, 2);
    w(0x208, kTextRva + kMdOff, 4);
    w(0x20c, static_cast<U32>(md.size()), 4);
    w(0x210, 1u, 4);
    if (has_res) {
        w(0x218, kTextRva + res_off, 4);
        w(0x21c, static_cast<U32>(res_dir.size()), 4);
    }
    std::memcpy(pe.data() + 0x200u + kMdOff, md.data(), md.size());
    if (has_res) {
        std::memcpy(pe.data() + 0x200u + res_off, res_dir.data(), res_dir.size());
    }
    return pe;
}

void verify_synthetic_list_names() {
    // 0-resource assembly returns an empty list cleanly.
    {
        const auto zero_pe = build_synthetic_resource_pe({});
        const CliImage zero_img(bytes(zero_pe));
        check(ManifestResource::list_names(zero_img).empty(), "0-resource assembly must yield empty list");
    }

    // Multi-resource user assembly enumerates in exact row order (public, private, UTF-8, empty).
    {
        const std::string utf8_name = "Pi.\xcf\x80.\xe4\xb8\xad";
        const auto multi_pe = build_synthetic_resource_pe({
            {"Alpha.bin", 1u, 0u, {10u, 20u, 30u}},
            {utf8_name, 2u, 0u, {0xdeu, 0xadu, 0xbeu, 0xefu}},
            {"Zero.bin", 1u, 0u, {}},
        });
        const CliImage multi_img(bytes(multi_pe));
        const auto names = ManifestResource::list_names(multi_img);
        check(names.size() == 3 && names[0] == "Alpha.bin" && names[1] == utf8_name &&
              names[2] == "Zero.bin", "multi-resource row order mismatch");
        const auto p1 = ManifestResource::find(multi_img, utf8_name)->read(multi_img, 0, 4);
        check(p1.size == 4 && p1.data[0] == 0xdeu && p1.data[3] == 0xefu, "UTF-8 resource bytes");
        check(ManifestResource::find(multi_img, "Zero.bin")->size() == 0, "Zero.bin size");

        // Corrupt UTF-8 byte in #Strings heap -> rejected with Error::BadImage.
        auto bad_utf8 = multi_pe;
        const auto* needle = reinterpret_cast<const std::uint8_t*>(utf8_name.data());
        const auto hit = std::search(bad_utf8.begin(), bad_utf8.end(), needle, needle + utf8_name.size());
        check(hit != bad_utf8.end(), "failed to locate UTF-8 resource name in synthetic PE");
        bad_utf8[static_cast<std::size_t>(hit - bad_utf8.begin()) + 3u] = 0xffu;
        reject(Error::BadImage, [&] {
            const CliImage damaged(bytes(bad_utf8));
            (void)ManifestResource::list_names(damaged);
        });
    }

    // Missing CLI Resources directory with an embedded ManifestResource row -> Error::BadImage.
    {
        const auto missing_dir = build_synthetic_resource_pe({{"Ghost.bin", 1u, 0u, {1u}}}, false);
        const CliImage img(bytes(missing_dir));
        reject(Error::BadImage, [&] { (void)ManifestResource::list_names(img); },
               img.tables().file_offset(0x28000001u), 0x28000001u);
    }

    // Invalid visibility 0 -> Error::BadImage.
    {
        const auto bad_vis = build_synthetic_resource_pe({{"Hidden.bin", 0u, 0u, {1u}}});
        const CliImage img(bytes(bad_vis));
        reject(Error::BadImage, [&] { (void)ManifestResource::list_names(img); },
               img.tables().file_offset(0x28000001u, 1), 0x28000001u);
    }

    // External Implementation != 0 (AssemblyRef 1 coded index = 5) -> Error::Unsupported.
    {
        const auto ext_pe = build_synthetic_resource_pe({{"External.bin", 1u, 5u, {1u}}});
        const CliImage img(bytes(ext_pe));
        reject(Error::Unsupported, [&] { (void)ManifestResource::list_names(img); },
               img.tables().file_offset(0x28000001u, 3), 0x28000001u);
    }

    // Duplicate resource names -> Error::BadImage at second row.
    {
        const auto dup_pe = build_synthetic_resource_pe({
            {"Dup.bin", 1u, 0u, {1u}},
            {"Dup.bin", 2u, 0u, {2u}},
        });
        const CliImage img(bytes(dup_pe));
        reject(Error::BadImage, [&] { (void)ManifestResource::list_names(img); },
               img.tables().file_offset(0x28000002u, 2), 0x28000002u);
    }
}

void verify_owner(const File& file) {
    std::optional<CliImage> owner;
    owner.emplace(bytes(file));
    const auto tiny = ManifestResource::find(*owner, "Tiny").value();
    const auto empty = ManifestResource::find(*owner, "Empty").value();
    check(tiny.size() == 5 && empty.size() == 0, "wrong small entries");
    const auto listed = ManifestResource::list_names(*owner);
    check(listed.size() == 2 && listed[0] == "Tiny" && listed[1] == "Empty",
          "ResourceReference.dll list_names order mismatch");
    const auto utf16 = [&](std::u16string_view key) {
        return ManifestResource::find_utf16(*owner, {reinterpret_cast<const std::uint8_t*>(key.data()),
                                                     static_cast<U32>(key.size() * 2)});
    };
    check(utf16(u"Tiny")->token() == tiny.token() && utf16(u"Empty")->size() == 0, "UTF-16 lookup");
    check(tiny.location(*owner).attributes == 1 && empty.location(*owner).attributes == 2,
          "metadata visibility");
    check(!utf16(u"tiny") && !utf16(u"Missing") && !utf16(u"Tiny\u3000"), "non-ordinal match");
    reject(Error::BadArgument, [&] { utf16(u""); });
    reject(Error::BadArgument, [&] { ManifestResource::find_utf16(*owner, {file.data(), 1}); });
    reject(Error::Unsupported, [&] { utf16(std::u16string_view(u"Tiny\0x", 6)); });
    reject(Error::Unsupported, [&] { utf16(u"Tiny\xd800"); });
    reject(Error::Unsupported, [&] { utf16(u"\xdc00"); });
    check(!ManifestResource::find(*owner, "Absent"), "missing resource");
    check(empty.read(*owner, 0, 0).size == 0, "empty payload");
    const auto middle = tiny.read(*owner, 1, 3);
    check(middle.size == 3 && middle.data[0] == 1 && middle.data[1] == 255 && middle.data[2] == 128,
          "read inside payload");
    check(tiny.read(*owner, 5, 0).size == 0, "empty tail");
    reject(Error::BadArgument, [&] { tiny.read(*owner, 5, 1); });
    reject(Error::BadArgument, [&] { tiny.read(*owner, 6, 0); });
    reject(Error::BadArgument, [&] { tiny.read(*owner, UINT64_MAX, 1); });
    reject(Error::BadArgument, [&] { tiny.read(*owner, 1, UINT64_MAX); });
    reject(Error::BadArgument, [&] { ManifestResource::find(*owner, ""); });
    reject(Error::BadArgument, [&] { ManifestResource::find(*owner, std::string_view("Tiny\0More", 9)); });
    const CliImage other(bytes(file));
    reject(Error::StaleHandle, [&] { tiny.read(other, 0, 1); });
    reject(Error::StaleHandle, [&] { tiny.location(other); });
    owner.reset();
    owner.emplace(bytes(file));
    reject(Error::StaleHandle, [&] { tiny.read(*owner, 0, 1); });
    reject(Error::StaleHandle, [&] { tiny.location(*owner); });
    check(ManifestResource::find(*owner, "Tiny")->read(*owner, 2, 1).data[0] == 255, "new image");
}

void verify_bad_rows(const File& file) {
    const CliImage initial(bytes(file));
    const auto& rows = initial.tables();
    const auto tiny = ManifestResource::find(initial, "Tiny").value();
    const auto empty = ManifestResource::find(initial, "Empty").value();
    const auto token = tiny.token();
    const auto payload = tiny.read(initial, 0, tiny.size());
    const auto length = static_cast<U32>(payload.data - initial.file().data) - 4;
    const auto malformed = [&](U32 offset, U32 value) {
        auto copy = file;
        for (U32 i = 0; i < 4; ++i) {
            copy.at(offset + i) = static_cast<std::uint8_t>(value >> (i * 8));
        }
        const CliImage damaged(bytes(copy));
        reject(Error::BadImage, [&] { ManifestResource::find(damaged, "Tiny"); }, offset, token);
        reject(Error::BadImage, [&] { (void)ManifestResource::list_names(damaged); }, offset, token);
    };
    malformed(rows.file_offset(token), UINT32_MAX);
    malformed(rows.file_offset(token, 1), 3);
    malformed(length, UINT32_MAX);
    auto copy = file;
    // First AssemblyRef, a valid coded index but never an embedded record.
    check(rows.rows(35) > 0, "missing assembly reference");
    copy.at(rows.file_offset(token, 3)) = 5;
    const CliImage external(bytes(copy));
    reject(Error::Unsupported, [&] { ManifestResource::find(external, "Tiny"); },
           rows.file_offset(token, 3), token);
    reject(Error::Unsupported, [&] { (void)ManifestResource::list_names(external); },
           rows.file_offset(token, 3), token);
    copy = file;
    const auto name = rows.file_offset(token, 2);
    const auto duplicate = rows.file_offset(empty.token(), 2);
    const auto width = rows.file_offset(token, 3) - name;
    std::memcpy(copy.data() + duplicate, copy.data() + name, width);
    const CliImage repeated(bytes(copy));
    reject(Error::BadImage, [&] { ManifestResource::find(repeated, "Tiny"); });
    reject(Error::BadImage, [&] { (void)ManifestResource::list_names(repeated); },
           duplicate, empty.token());
}

void verify_cultures(const File& neutral, const File& satellite) {
    const CliImage first(bytes(neutral));
    const CliImage second(bytes(satellite));
    constexpr char16_t key[] = u"Pi.\u03c0.\u4e2d.\U0001f34e.\u00e9";
    constexpr char16_t distinct[] = u"Pi.\u03c0.\u4e2d.\U0001f34e.e\u0301";
    const auto exact = [](const CliImage& image, std::u16string_view name) {
        return ManifestResource::find_utf16(image, {reinterpret_cast<const std::uint8_t*>(name.data()),
                                                     static_cast<U32>(name.size() * 2)});
    };
    const auto a = exact(first, key).value();
    const auto b = exact(second, key).value();
    const auto x = a.location(first);
    const auto y = b.location(second);
    check(a.token() == b.token() && x.assembly == y.assembly && x.name == y.name &&
          x.assembly == "ResourceCases" && x.culture.empty() && y.culture == "zh-CN",
          "assembly culture collision");
    check(x.length == 3 && y.length == 3 && a.read(first, 0, 1).data[0] == 11 &&
          b.read(second, 0, 1).data[0] == 99, "different culture payload");
    reject(Error::StaleHandle, [&] { a.read(second, 0, 0); });
    reject(Error::StaleHandle, [&] { b.location(first); });
    check(!exact(first, distinct) && !exact(second, distinct), "unexpected normalization");
    std::puts("Neutral and satellite images match the UTF-16 and ordinal reference");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 4 || argc == 6, "expected CoreLib, ResourceReference.dll, core-resource.bin and optional image pair");
        verify_framework(argv[1], argv[3]);
        verify_synthetic_list_names();
        const auto sample = read_file(argv[2]);
        verify_owner(sample);
        verify_bad_rows(sample);
        if (argc == 6) verify_cultures(read_file(argv[4]), read_file(argv[5]));
        std::puts("Manifest resource bounds, ownership and malformed records passed");
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s token=%08x file=%08x\n", error.reason, error.token, error.file_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
