#include "vm/typed/linked_resource.h"

#include "bcl/net10/encoding/utf8.h"
#include "metadata/assembly_refs.h"
#include "vm/loading/resource_reader.h"
#include "vm/typed/resource_manifest.h"
#include "vm/typed/storage.h"

#include <map>
#include <string_view>
#include <variant>
#include <vector>

namespace novaclr::vm::typed {
namespace {

constexpr std::string_view core_identity =
    "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0";
constexpr std::string_view json_identity =
    "System.Text.Json, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
constexpr std::string_view crypto_identity =
    "System.Security.Cryptography, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr size_t resource_limit = 8u << 20;

metadata::FileRange neutral_strings(const Module& module, uint32_t resource_type) {
    size_t remaining = resource_limit;
    std::string name;
    if (resource_type) {
        if (resource_type >> 24 != 2 || !module.classes.count(resource_type))
            throw StorageError{5, "invalid neutral resource source"};
        const RuntimeTypeDefinition source{embedded_assembly, resource_type, module.tables, module.classes};
        name = io_record::resources::type_key(source, remaining, 0) + ".resources";
    } else {
        const auto identity = metadata::token_identity(module.pe, module.tables);
        if (identity != core_identity && identity != json_identity && identity != crypto_identity)
            throw StorageError{5, "unsupported neutral resource assembly"};
        name = identity == core_identity ? "System.Private.CoreLib.Strings.resources"
             : identity == json_identity ? "FxResources.System.Text.Json.SR.resources"
             : "FxResources.System.Security.Cryptography.SR.resources";
    }
    std::map<std::string, metadata::FileRange> files;
    io_record::resources::manifest_files(module.pe, module.tables, files, remaining, 0);
    const auto file = files.find(name);
    if (file == files.end()) {
        if (resource_type) throw StorageError{6, "System.Resources.MissingManifestResourceException"};
        throw StorageError{5, "missing neutral resource set"};
    }
    if (file->second.size > resource_limit) throw StorageError{7, "neutral resource size limit"};
    return file->second;
}

}  // namespace

std::u16string linked_resource(const Module& module, const std::u16string& key) {
    return linked_resource(module, 0, key);
}

std::u16string linked_resource(const Module& module, uint32_t resource_type, const std::u16string& key) {
    namespace enc = bcl::net10::encoding;
    try {
        const auto range = neutral_strings(module, resource_type);
        const auto* begin = module.image.bytes.data() + range.offset;
        const std::vector<uint8_t> payload(begin, begin + range.size);
        const auto value = loading::detail::ResourceReader(payload).lookup(key);
        if (!value || !std::holds_alternative<std::string>(*value))
            throw StorageError{5, "missing or non-string neutral resource"};
        const auto& text = std::get<std::string>(*value);
        std::u16string result(text.size(), 0);
        const auto decoded = enc::Decoder(enc::Fallback::Strict).convert(
            reinterpret_cast<const uint8_t*>(text.data()), text.size(), result.data(), result.size(), true);
        if (!decoded.completed || decoded.status != enc::Status::Ok)
            throw StorageError{3, "invalid neutral resource text"};
        result.resize(decoded.written);
        return result;
    } catch (const metadata::ParseError& error) {
        throw StorageError{error.status, error.reason};
    } catch (const ir::Error& error) {
        throw StorageError{error.status, error.reason};
    }
}

std::u16string linked_resource(const metadata::Image& image, const std::u16string& key) {
    try {
        return linked_resource(Module(image), key);
    } catch (const metadata::ParseError& error) {
        throw StorageError{error.status, error.reason};
    }
}

}  // namespace novaclr::vm::typed

#include "vm/typed/linked_manifest.inc"
#include "vm/typed/linked_path.inc"
#include "vm/typed/linked_convert_hex.inc"
#include "vm/typed/linked_crypto.inc"
#include "vm/typed/linked_json_writer.inc"
#include "vm/typed/linked_version.inc"
#include "vm/typed/linked_sha_hash.inc"
#include "vm/typed/linked_convert_base64.inc"
#include "vm/typed/linked_hmac_hash.inc"
#include "vm/typed/linked_string_format.inc"
