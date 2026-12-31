#include "loader/framework_input.h"
#include "metadata/manifest_resource.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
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
    const auto offset = static_cast<U32>(payload.data - image.file().data);
    std::printf("CoreLib row %08x, file offset %u, %u matching bytes\n", entry->token(), offset, payload.size);
    check(!ManifestResource::find(image, "System.Private.CoreLib.Strings.RESOURCES"), "case changed");
}

void verify_owner(const File& file) {
    std::optional<CliImage> owner;
    owner.emplace(bytes(file));
    const auto tiny = ManifestResource::find(*owner, "Tiny").value();
    const auto empty = ManifestResource::find(*owner, "Empty").value();
    check(tiny.size() == 5 && empty.size() == 0, "wrong small entries");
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
    copy = file;
    const auto name = rows.file_offset(token, 2);
    const auto duplicate = rows.file_offset(empty.token(), 2);
    const auto width = rows.file_offset(token, 3) - name;
    std::memcpy(copy.data() + duplicate, copy.data() + name, width);
    const CliImage repeated(bytes(copy));
    reject(Error::BadImage, [&] { ManifestResource::find(repeated, "Tiny"); });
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
