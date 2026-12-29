#ifndef NOVACLR_VM_TYPED_IO_RECORD_H
#define NOVACLR_VM_TYPED_IO_RECORD_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/header_record.h"
#include "vm/typed/io_reader.h"
#include "vm/typed/io_writer.h"
#include "vm/typed/exception_catalog.h"
#include "vm/typed/strings.h"

#include "vm/typed/binary.h"

#include <algorithm>
#include <array>
#include <iterator>

namespace novaclr::vm::typed::io_record {

#include "vm/typed/io_memory29.inc"
#include "vm/typed/io_field_bind.inc"
#include "vm/typed/io_pipe_bind.inc"

#include "vm/typed/resource_bind.inc"
#include "vm/typed/io_binary_bind.inc"

// The record owns configuration data only. Construction and property access
// must not open a file, enumerate a directory, subscribe a watcher or compress.
enum Owner : uint32_t { Enumeration = 1, File, ZLib, Brotli, Change, Rename };
inline constexpr auto compression =
    "System.IO.Compression, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089, Flags=0";
inline constexpr auto brotli =
    "System.IO.Compression.Brotli, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089, Flags=0";
inline constexpr auto watcher =
    "System.IO.FileSystem.Watcher, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

#include "vm/typed/io_compression_bind.inc"
#include "vm/typed/io_archive_bind.inc"
#include "vm/typed/io_text_stream_bind.inc"
#include "vm/typed/io_buffered_bind.inc"
#include "vm/typed/io_async_bind.inc"
#include "vm/typed/io_tar_bind.inc"
#include "vm/typed/io_console_bind.inc"

inline uint32_t identity(const Module& module, uint32_t row) {
    if (const auto header = header_record::identity(module, row)) return header;
    if (assembly_type_ref(module, row, "TextFieldParser", "Microsoft.VisualBasic.FileIO",
                          exception_catalog::Scope::VisualBasic)) return field_parser.token;
    if (const auto pipe = pipe_io::owner_type(module, row)) return pipe;
    if (const auto resource = resources::identity(module, row)) return resource;
    if (const auto kind = tar::identity(module, row)) return kind;
    if (runtime_type(module, row, "BufferedStream", "System.IO")) return buffered_stream.token;
    if (runtime_type(module, row, "StreamReader", "System.IO")) return stream_reader.token;
    if (runtime_type(module, row, "StreamWriter", "System.IO")) return stream_writer.token;
    if (assembly_type_ref(module, row, "ZipArchive", "System.IO.Compression", compression)) return zip_archive.token;
    if (assembly_type_ref(module, row, "ZipArchiveEntry", "System.IO.Compression", compression)) return zip_entry.token;
    if (assembly_type_ref(module, row, "DeflateStream", "System.IO.Compression", compression)) return raw_stream.token;
    if (assembly_type_ref(module, row, "GZipStream", "System.IO.Compression", compression)) return gzip_stream.token;
    if (assembly_type_ref(module, row, "ZLibStream", "System.IO.Compression", compression)) return zlib_stream.token;
    if (runtime_type(module, row, "BinaryReader", "System.IO")) return binary_reader.token;
    if (runtime_type(module, row, "BinaryWriter", "System.IO")) return binary_writer.token;
    if (runtime_type(module, row, "Stream", "System.IO")) return stream_type.token;
    if (runtime_type(module, row, "MemoryStream", "System.IO")) return memory_stream.token;
    if (runtime_type(module, row, "TextWriter", "System.IO")) return writer.token;
    if (runtime_type(module, row, "StringWriter", "System.IO")) return string_writer.token;
    if (runtime_type(module, row, "TextReader", "System.IO")) return reader.token;
    if (runtime_type(module, row, "StringReader", "System.IO")) return string_reader.token;
    if (runtime_type(module, row, "EnumerationOptions", "System.IO")) return Enumeration;
    if (runtime_type(module, row, "FileStreamOptions", "System.IO")) return File;
    if (assembly_type_ref(module, row, "ZLibCompressionOptions", "System.IO.Compression", compression)) return ZLib;
    if (assembly_type_ref(module, row, "BrotliCompressionOptions", "System.IO.Compression", brotli)) return Brotli;
    if (assembly_type_ref(module, row, "FileSystemEventArgs", "System.IO", watcher)) return Change;
    if (assembly_type_ref(module, row, "RenamedEventArgs", "System.IO", watcher)) return Rename;
    return 0;
}

enum class Format { Integer, Boolean, Enum, Long, Text };
struct Property {
    Owner owner;
    uint32_t slot;
    std::string_view name;
    Format format;
    std::string_view enum_name = {};
};
inline constexpr Property properties[] = {
    {Enumeration, 0, "RecurseSubdirectories", Format::Boolean},
    {Enumeration, 1, "IgnoreInaccessible", Format::Boolean},
    {Enumeration, 2, "BufferSize", Format::Integer},
    {Enumeration, 3, "AttributesToSkip", Format::Enum, "FileAttributes"},
    {Enumeration, 4, "MatchType", Format::Enum, "MatchType"},
    {Enumeration, 5, "MatchCasing", Format::Enum, "MatchCasing"},
    {Enumeration, 6, "MaxRecursionDepth", Format::Integer},
    {Enumeration, 7, "ReturnSpecialDirectories", Format::Boolean},
    {File, 0, "Mode", Format::Enum, "FileMode"},
    {File, 1, "Access", Format::Enum, "FileAccess"},
    {File, 2, "Share", Format::Enum, "FileShare"},
    {File, 3, "Options", Format::Enum, "FileOptions"},
    {File, 4, "PreallocationSize", Format::Long},
    {File, 5, "BufferSize", Format::Integer},
    {ZLib, 0, "CompressionLevel", Format::Integer},
    {ZLib, 1, "CompressionStrategy", Format::Enum, "ZLibCompressionStrategy"},
    {Brotli, 0, "Quality", Format::Integer},
    {Change, 0, "ChangeType", Format::Enum, "WatcherChangeTypes"},
    {Change, 1, "Name", Format::Text},
    {Change, 2, "FullPath", Format::Text},
    {Rename, 3, "OldName", Format::Text},
    {Rename, 4, "OldFullPath", Format::Text}
};
inline constexpr uint32_t brotli_length = UINT32_MAX;

inline bool enum_type(Shape& shape, const Module& module, uint32_t owner, std::string_view name) {
    if (!shape.take({0x11})) return false;
    if (owner == Enumeration || owner == File) return shape.runtime(name, "System.IO");
    uint32_t token = 0;
    if (!shape.type_ref(token)) return false;
    if (owner == ZLib) return assembly_type_ref(module, token & 0xffffffu, name, "System.IO.Compression", compression);
    return assembly_type_ref(module, token & 0xffffffu, name, "System.IO", watcher);
}

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || (request.parent & 7u) != 1) return false;
    constexpr Type integer{Kind::I32}, text{Kind::String};
    const uint32_t row = request.parent >> 3;
    if (request.name == "GetManifestResourceStream")
        return resources::bind_manifest_stream(request, row, result);
    if (assembly_type_ref(request.module, row, "Console", "System", console_io::scope))
        return console_io::bind(request, result);
    auto shape = request.shape;
    if (request.name == "GetMaxCompressedLength" && shape.end({0, 1, 8, 8}) &&
        assembly_type_ref(request.module, row, "BrotliEncoder", "System.IO.Compression", brotli)) {
        result = {{integer, {integer}, false}, {}, request.token, Builtin::IoRecord, brotli_length};
        return true;
    }
    const auto kind = identity(request.module, row);
    if (!kind) return false;
    if (header_record::valid(kind)) return header_record::bind(request, result, kind);
    const Type owner{Kind::IoRecord, kind};
    if (owner == field_parser) return bind_field_parser(request, result);
    if (pipe_io::valid(owner)) return pipe_io::bind_pipe(request, owner, result);
    if (resources::valid(owner)) return resources::bind(request, owner, result);
    if (tar::valid(owner)) return tar::bind(request, owner, result);
    if (completion::bind(request, owner, result)) return true;
    if (owner == buffered_stream) return bind_buffered(request, result);
    if (owner == stream_reader || owner == stream_writer) return bind_text_stream(request, owner, result);
    if (owner == zip_archive || owner == zip_entry) return bind_archive(request, owner, result);
    if (compression_type(owner)) return bind_compression(request, owner, result);
    if (owner == binary_reader || owner == binary_writer) return bind_binary_io(request, owner, result);
    if (owner == stream_type || owner == memory_stream) return bind_stream(request, owner, result);
    if (owner == reader || owner == string_reader) return bind_reader(request, owner, result);
    if (owner == writer || owner == string_writer) return bind_writer(request, owner, result);
    if (request.name == ".ctor") {
        Signature sig{{}, {}, true};
        if (kind == Change || kind == Rename) {
            if (!shape.take({0x20, static_cast<uint8_t>(kind == Change ? 3 : 4), 1}) ||
                !enum_type(shape, request.module, kind, "WatcherChangeTypes") ||
                !shape.take({14, 14}) || !(kind == Change ? shape.end() : shape.end({14}))) return false;
            sig.parameters = {integer, text, text};
            if (kind == Rename) sig.parameters.push_back(text);
        } else if (!shape.end({0x20, 0, 1})) return false;
        result = {sig, owner, request.token, Builtin::IoRecord, 0};
        return true;
    }
    const bool setter = request.name.substr(0, 4) == "set_";
    if (!setter && request.name.substr(0, 4) != "get_") return false;
    if (setter && (kind == Change || kind == Rename)) return false;
    if (setter ? !shape.take({0x20, 1, 1}) : !shape.take({0x20, 0})) return false;
    for (uint32_t i = 0; i < std::size(properties); ++i) {
        const auto& p = properties[i];
        if (p.owner != kind || p.name != request.name.substr(4)) continue;
        Type type = integer;
        switch (p.format) {
        case Format::Boolean: if (!shape.end({2})) return false; break;
        case Format::Integer: if (!shape.end({8})) return false; break;
        case Format::Long:
            if (!shape.end({10})) return false;
            type = {Kind::I64};
            break;
        case Format::Text:
            if (!shape.end({14})) return false;
            type = text;
            break;
        case Format::Enum:
            if (!enum_type(shape, request.module, kind, p.enum_name) || !shape.end()) return false;
            break;
        }
        const auto sig = setter ? Signature{{}, {type}, true} : Signature{type, {}, true};
        result = {sig, owner, request.token, Builtin::IoRecord, i + 1};
        return true;
    }
    return false;
}

inline uint32_t max_compressed_length(uint32_t length) {
    // Empty input uses a two-byte stream. Otherwise account for the
    // envelope and four bytes per complete 16 KiB block, before narrowing.
    if (!length) return 2;
    const uint64_t bound = uint64_t{length} + 6 + (length / 16384) * 4;
    if (bound > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"inputSize"};
    return static_cast<uint32_t>(bound);
}

inline bool valid(const Property& p, uint64_t bits) {
    if (p.owner == Enumeration) return p.name != "MaxRecursionDepth" || bits <= INT32_MAX;
    if (p.owner == File) {
        if (p.name == "Mode") return bits >= 1 && bits <= 6;
        if (p.name == "Access") return bits >= 1 && bits <= 3;
        if (p.name == "Share") return !(bits & ~uint64_t{0x17});
        if (p.name == "Options") return !(bits & ~uint64_t{0xfe004000});
        return bits <= (p.format == Format::Long ? uint64_t{INT64_MAX} : uint64_t{INT32_MAX});
    }
    if (p.owner == ZLib) return p.name == "CompressionLevel" ? (bits == UINT32_MAX || bits <= 9) : bits <= 4;
    return p.owner == Brotli && bits <= 11;
}

inline uint32_t event_path(StringPool& strings, uint32_t directory, uint32_t name) {
    if (!directory) throw BadArgument{"System.ArgumentNullException", u"directory"};
    auto path = strings.text(directory);
#if defined(_WIN32)
    if (path.empty() || (path.back() != '/' && path.back() != '\\')) path.push_back('\\');
#else
    if (path.empty() || path.back() != '/') path.push_back('/');
#endif
    if (name) path += strings.text(name);
    return strings.create(path);
}

class Records {
    struct Record {
        uint32_t owner;
        std::array<uint64_t, 8> fields;
    };
    std::vector<Record> records_;
public:
    uint32_t create(uint32_t owner, StringPool& strings, uint32_t change, uint32_t directory,
                    uint32_t name, uint32_t old_name) {
        if (records_.size() >= 4096) throw StorageError{7, "I/O record limit"};
        Record item{owner, {}};
        switch (owner) {
        case Enumeration: item.fields = {0, 1, 0, 6, 0, 0, INT32_MAX, 0}; break;
        case File: item.fields = {3, 1, 1, 0, 0, 4096}; break;
        case ZLib: item.fields = {UINT32_MAX, 0}; break;
        case Brotli: item.fields = {4}; break;
        case Change:
        case Rename:
            item.fields = {change, name, event_path(strings, directory, name)};
            if (owner == Rename) {
                item.fields[3] = old_name;
                item.fields[4] = event_path(strings, directory, old_name);
            }
            break;
        default: throw StorageError{3, "invalid I/O record type"};
        }
        records_.push_back(item);
        return static_cast<uint32_t>(records_.size());
    }

    std::array<uint32_t, 2> compression_options(uint32_t id) const {
        if (!id || id > records_.size() || records_[id - 1].owner != ZLib)
            throw StorageError{3, "invalid compression options"};
        const auto& fields = records_[id - 1].fields;
        return {static_cast<uint32_t>(fields[0]), static_cast<uint32_t>(fields[1])};
    }

    uint64_t access(uint32_t id, uint32_t property, bool write, uint64_t input) {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > records_.size() || !property || property > std::size(properties))
            throw StorageError{3, "invalid I/O record slot"};
        const auto& p = properties[property - 1];
        auto& item = records_[id - 1];
        if (item.owner != p.owner && !(item.owner == Rename && p.owner == Change))
            throw StorageError{3, "I/O record type mismatch"};
        auto& value = item.fields[p.slot];
        if (!write) return value;
        if (!valid(p, input)) throw BadArgument{"System.ArgumentOutOfRangeException", u"value"};
        value = p.format == Format::Boolean ? (input & 0xffu) : input;
        return 0;
    }
};

}  // namespace novaclr::vm::typed::io_record

#endif
