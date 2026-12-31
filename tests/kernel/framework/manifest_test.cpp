#include "loader/framework_input.h"
#include "types/binding.h"
#include <novaclr/api.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

namespace {

using novaclr::Bytes;
using novaclr::Error;
using novaclr::Failure;
using novaclr::loader::FrameworkInput;
using novaclr::metadata::CliImage;
using novaclr::types::BindingScope;
using Path = std::filesystem::path;
using Buffer = std::vector<std::uint8_t>;

void check(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

template<class Operation>
void reject(Error code, Operation action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == code) {
            return;
        }
        throw;
    }
    throw std::runtime_error("unexpected authorization");
}

Buffer read_image(const Path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto length = file.tellg();
    check(length > 0 && length <= UINT32_MAX, "invalid file length");
    Buffer bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(length));
    check(file.good(), "file read failed");
    return bytes;
}

Bytes view(const Buffer& bytes) {
    return {bytes.data(), static_cast<std::uint32_t>(bytes.size())};
}

void check_directory(const std::vector<Path>& files) {
    std::vector<std::unique_ptr<FrameworkInput>> storage;
    std::vector<const FrameworkInput*> grants;
    std::vector<const CliImage*> images;
    std::map<std::string_view, const FrameworkInput*> by_name;
    for (const auto& path : files) {
        auto bytes = read_image(path);
        storage.push_back(std::make_unique<FrameworkInput>(view(bytes), "win-x64"));
        const auto* item = storage.back().get();
        check(item->image().assembly_name() == path.stem().string(), "file identity differs");
        check(by_name.emplace(item->image().assembly_name(), item).second, "duplicate file");
        grants.push_back(item);
        images.push_back(&item->image());
        bytes.back() ^= 1;
        reject(Error::Unsupported, [&] { FrameworkInput altered(view(bytes), "win-x64"); });
    }
    const BindingScope scope(images, grants);
    check(scope.core_library().has_value(), "absent core");
    std::uint32_t references = 0;
    std::uint32_t missing = 0;
    std::uint32_t redirected = 0;
    std::uint32_t types = 0;
    for (std::uint32_t index = 0; index < images.size(); ++index) {
        check(scope.framework_input(index) == grants[index], "lost provenance");
        const auto& tables = scope.image(index).tables();
        for (std::uint32_t row = 1; row <= tables.rows(35); ++row) {
            const auto token = 0x23000000 | row;
            const auto name = tables.string(tables.column(token, 6));
            if (by_name.count(name) == 0) {
                reject(Error::ResolutionFailed, [&] { scope.assembly(index, token); });
                ++missing;
                continue;
            }
            const auto target = scope.assembly(index, token);
            check(scope.framework_input(target) == by_name.at(name), "wrong AssemblyRef");
            if (tables.column(token, 0) != scope.image(target).tables().column(0x20000001, 1)) {
                ++redirected;
            }
            ++references;
        }
        for (std::uint32_t row = 1; row <= tables.rows(1); ++row) {
            const auto target = scope.type(index, 0x01000000 | row);
            check(scope.is_framework(target.image) && (target.token >> 24) == 2, "wrong TypeRef");
            ++types;
        }
    }
    // Independent SRM totals over the pinned runtime section of the deps file.
    check(references == 932 && missing == 33 && redirected == 126 && types == 14449,
          "incomplete reference coverage");
    const auto* facade = by_name.at("Microsoft.VisualBasic");
    const auto* runtime = by_name.at("System.Runtime");
    check(facade->permits_redirect(0x23000001, *runtime) &&
          !facade->permits_redirect(0x23000002, *runtime) &&
          !runtime->permits_redirect(0x23000001, *facade), "unscoped redirect");
    reject(Error::ResolutionFailed, [&] {
        BindingScope({&facade->image(), &runtime->image()}, {runtime}).assembly(0, 0x23000001);
    });
    reject(Error::ResolutionFailed, [&] {
        BindingScope({&facade->image(), &runtime->image()}, {facade}).assembly(0, 0x23000001);
    });
    const auto* core = by_name.at("System.Private.CoreLib");
    const auto* memory = by_name.at("System.Memory");
    const auto* threading = by_name.at("System.Threading");
    const BindingScope prefix({&memory->image(), &threading->image()}, {threading, memory});
    check(!prefix.core_library(), "implicit CoreLib grant");
    reject(Error::ResolutionFailed, [&] { prefix.assembly(0, 0x23000001); });
    reject(Error::Unsupported, [&] {
        BindingScope({&memory->image(), &core->image()}, {memory}).assembly(0, 0x23000001);
    });
    reject(Error::BadArgument, [&] {
        const BindingScope duplicate({&memory->image()}, {memory, memory});
    });
    reject(Error::Unsupported, [&] { FrameworkInput wrong(memory->image().file(), "win-arm64"); });
    std::cout << "BindingScope assemblies=" << images.size() << " AssemblyRef=" << references
              << " redirects=" << redirected << " outside-package=" << missing
              << " TypeRef=" << types << " altered-rejected=" << images.size() << '\n';
}

void check_catalog(const std::vector<Path>& files, const Path& fixture, const Path& reference) {
    const NCR_Api* base = nullptr;
    check(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK, "query");
    const auto* api = reinterpret_cast<const NCR_ApiR3*>(base);
    NCR_Handle context = 0;
    check(base->create(&context) == NCR_OK, "create");
    auto load = [&](const Buffer& bytes, bool framework, NCR_Status expected) {
        const auto input = view(bytes);
        NCR_Handle image = UINT64_MAX;
        const auto call = framework ? api->load_framework : api->base.load;
        const auto status = call(context, {input.data, input.size}, &image);
        check(status == expected, "unexpected load result");
        if (expected == NCR_OK) {
            check(image && image != UINT64_MAX, "missing image handle");
            return;
        }
        NCR_FailureInfo failure{};
        std::uint32_t needed = 0;
        check(image == UINT64_MAX &&
              api->base.failure_info(NCR_FAILURE_VERSION, &failure, sizeof(failure), &needed) == NCR_OK &&
              failure.context == context && failure.stage == NCR_STAGE_LOAD && failure.status == expected &&
              failure.effects == 0 && failure.disposition == NCR_DISPOSITION_CONTINUE,
              "failed load published output or changed context health");
    };
    load(read_image(reference), true, NCR_UNSUPPORTED);
    auto file = read_image(files.front());
    file.back() ^= 1;
    load(file, true, NCR_UNSUPPORTED);
    load(read_image(files.front()), true, NCR_OK);
    load(read_image(files.front()), true, NCR_RESOLUTION_FAILED);
    // Manufacture distinct ordinary names in an unsigned metadata fixture.
    // These rows exercise admission only. They never execute.
    auto ordinary = read_image(fixture);
    const CliImage parsed(view(ordinary));
    check(parsed.assembly_name().size() >= 2, "short fixture name");
    const auto offset = reinterpret_cast<const std::uint8_t*>(parsed.assembly_name().data()) - parsed.file().data;
    for (int i = 0; i <= 64; ++i) {
        ordinary.at(offset) = static_cast<std::uint8_t>('A' + i / 10);
        ordinary.at(offset + 1) = static_cast<std::uint8_t>('0' + i % 10);
        load(ordinary, false, i == 64 ? NCR_LIMIT_EXCEEDED : NCR_OK);
    }
    for (std::size_t i = 1; i < files.size(); ++i) {
        load(read_image(files[i]), true, NCR_OK);
    }
    load(read_image(files.back()), true, NCR_LIMIT_EXCEEDED);
    check(api->base.seal(context) == NCR_OK, "full catalog seal");
    check(base->close(context) == NCR_OK, "close");
    check(base->create(&context) == NCR_OK, "recreate");
    load(read_image(files.front()), true, NCR_OK);
    load(ordinary, false, NCR_OK);
    check(base->close(context) == NCR_OK, "close next generation");
    std::cout << "Catalog ordinary=64 framework=172 full-seal rejection-recovery generation-reset OK\n";
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        check(argc == 5, "expected framework directory, manifest file list, KernelCases.dll, ref/System.Memory.dll");
        std::ifstream input{Path(argv[2])};
        std::vector<Path> files;
        for (std::string name; std::getline(input, name);) {
            files.emplace_back(Path(argv[1]) / name);
        }
        check(files.size() == 172, "invalid package inventory");
        check_directory(files);
        check_catalog(files, argv[3], argv[4]);
        return 0;
    } catch (const Failure& error) {
        std::cerr << error.reason << " offset=" << error.file_offset << " token=" << error.token << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
