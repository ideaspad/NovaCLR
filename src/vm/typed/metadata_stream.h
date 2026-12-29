#ifndef NOVACLR_VM_TYPED_METADATA_STREAM_H
#define NOVACLR_VM_TYPED_METADATA_STREAM_H

#include "metadata/image.h"
#include "metadata/tables.h"
#include "metadata/table_layout.h"
#include "vm/typed/table_read.h"
#include "vm/typed/portable_layout.h"
#include "vm/typed/portable_values.h"
#include "vm/typed/blob_reader.h"
#include "vm/typed/metadata_stream_bind.h"
#include "vm/typed/metadata_value.h"

#include <array>
#include <string>

namespace novaclr::vm::typed::symbols {

// MetadataReader uses only the calling frame's managed block IDs. The
// temporary table parser borrows a bounded snapshot and never outlives it.
// Heap queries read from the original checked block, as do child readers.
class Streams final {
    struct Range { uint32_t start = 0, length = 0; };
    struct Root {
        uint32_t block, start, size, options;
        Range version{};
        std::array<Range, 4> heaps{};
        bool portable = false;
        std::array<uint32_t, 56> rows{};
        std::array<metadata::TableLayout, 56> layouts{};
        std::array<uint32_t, 56> starts{};
    };
    std::vector<Root> roots_;
    PortableValues debug_;

    static void parse(const Buffer& source, Root& root) {
        const metadata::ByteReader data(source);
        if (data.read32(0) != 0x424a5342u) bad_image();
        const auto length = data.read32(12);
        data.require(16, length, "metadata version");
        uint32_t used = 0;
        while (used < length && source[16 + used]) ++used;
        root.version = {16, used};
        if (used > 4096) exhausted();
        const std::string version(source.begin() + 16, source.begin() + 16 + used);
        if (version.find("WindowsRuntime") != std::string_view::npos && (root.options & 1u))
            throw StorageError{5, "WinMD projection is not supported"};
        uint32_t at = 16 + length;
        const auto streams = data.read16(at + 2);
        at += 4;
        if (streams > 64) exhausted();
        metadata::FileRange tables{}, pdb{};
        bool optimized = true;
        for (uint32_t i = 0; i < streams; ++i) {
            const auto offset = data.read32(at), count = data.read32(at + 4);
            data.require(offset, count, "metadata stream range");
            at += 8;
            std::string name;
            while (const auto unit = data.read8(at++)) {
                if (name.size() >= 31) bad_image();
                name.push_back(static_cast<char>(unit));
            }
            at = (at + 3u) & ~3u;
            if (name == "#~" || name == "#-") {
                optimized = name == "#~";
                tables = {offset, count};
            } else if (name == "#Pdb") {
                if (pdb.size || !count) bad_image();
                pdb = {offset, count};
            } else if (name == "#JTD") {
                throw StorageError{5, "unsupported delta metadata"};
            } else if (name == "#US") root.heaps[0] = {offset, count};
            else if (name == "#Strings") root.heaps[1] = {offset, count};
            else if (name == "#Blob") root.heaps[2] = {offset, count};
            else if (name == "#GUID") root.heaps[3] = {offset, count};
        }
        if (pdb.size) {
            if (!optimized) throw StorageError{5, "unsupported uncompressed debug tables"};
            portable_layout(data, pdb, tables, root);
        } else {
            const auto stream = [&](size_t i) {
                const auto h = root.heaps[i];
                return metadata::FileRange{h.start, h.length};
            };
            const metadata::Tables info(source, tables, stream(1), stream(2), stream(3), optimized);
            for (size_t i = 0; i < 45; ++i) root.rows[i] = info.count(i);
            if (root.rows[0] != 1) bad_image();
            auto offset = static_cast<uint32_t>(info.offset(0, 1, 0));
            const auto flags = data.read8(tables.offset + 6);
            for (uint32_t t = 0; t < root.layouts.size(); ++t) {
                if (t >= 45 && t < 48) continue;
                root.starts[t] = offset;
                root.layouts[t] = metadata::table_layout(info, t, flags);
                if (t >= 45) continue;
                const auto end = offset + uint64_t{root.rows[t]} * root.layouts[t].size();
                if (end > tables.offset + tables.size) bad_image();
                offset = static_cast<uint32_t>(end);
            }
        }
        auto& strings = root.heaps[1];
        while (strings.length > 1 && source[strings.start + strings.length - 2] == 0 &&
               source[strings.start + strings.length - 1] == 0) --strings.length;
    }

    class View {
        const Root& root_;
        FrameBlocks& blocks_;
    public:
        View(const Root& root, FrameBlocks& blocks) : root_(root), blocks_(blocks) {}
        uint32_t byte(uint32_t offset) const {
            if (offset >= root_.size) bad_image();
            return low(blocks_.read(root_.block, uint64_t{root_.start} + offset, 1));
        }
        bool unpack(uint32_t& at, uint32_t end, uint32_t& value) const {
            if (at >= end) return false;
            const auto first = byte(at);
            const auto width = first < 128 ? 1u : first < 192 ? 2u : 4u;
            if (first >= 224 || width > end - at) return false;
            value = first & (width == 1 ? 127u : width == 2 ? 63u : 31u);
            for (uint32_t i = 1; i < width; ++i) value = (value << 8) | byte(at + i);
            at += width;
            return true;
        }
        Range string(uint32_t offset) const {
            const auto heap = root_.heaps[1];
            if (offset > heap.length) bad_image();
            const auto start = heap.start + offset;
            uint32_t end = start;
            while (end < heap.start + heap.length && byte(end)) ++end;
            return {start, end - start};
        }
        Range blob(uint32_t offset, bool user, bool next = false) const {
            const auto heap = root_.heaps[user ? 0 : 2];
            if (offset > heap.length) bad_image();
            uint32_t start = heap.start + offset, length = 0;
            const auto end = heap.start + heap.length;
            if (!unpack(start, end, length)) return {end, 0};
            if (length > end - start) {
                if (next) return {end, 0};
                bad_image();
            }
            return {start, length};
        }
        uint32_t decode(Range range, StringPool& strings, bool wide = false) const {
            return Readers::decode(blocks_, strings, root_.block, root_.start + range.start, range.length, wide);
        }
        uint32_t document(uint32_t offset, StringPool& strings) const {
            const auto path = blob(offset, false);
            if (!path.length) bad_image();
            const auto separator = byte(path.start);
            if (separator > 127) bad_image();
            uint32_t at = path.start + 1;
            const auto end = path.start + path.length;
            std::u16string text_value;
            bool first = true;
            while (at < end) {
                uint32_t part = 0;
                if (!unpack(at, end, part)) bad_image();
                if (!first && separator) text_value.push_back(static_cast<char16_t>(separator));
                first = false;
                const auto segment = decode(blob(part, false), strings);
                if (text_value.size() + strings.text(segment).size() > limit) exhausted();
                text_value += strings.text(segment);
            }
            return strings.create(text_value);
        }
    };

    static uint32_t token(const Root& root, StreamOp op, uint32_t input, uint64_t value_bits) {
        namespace mh = metadata_handle;
        const auto raw = low(value_bits);
        const auto kind = input == mh::entity ? raw >> 24 : high(value_bits);
        const auto tag = kind & 127u;
        if (op == StreamOp::Offset) {
            if (tag < mh::user_string) throw StorageError{6, "System.ArgumentException"};
            if (kind & 128u) throw StorageError{6, "System.NotSupportedException"};
            return raw;
        }
        if (tag > mh::user_string) throw StorageError{6, "System.ArgumentException"};
        auto row = raw & mh::row_mask;
        if (kind & 128u) {
            if (tag != 35) throw StorageError{6, "System.ArgumentException"};
            row += root.rows[35] + 1;
        }
        return op == StreamOp::Row ? row : (tag << 24) | row;
    }

public:
    uint32_t create(FrameBlocks& blocks, uint32_t block, uint32_t start, uint32_t count, uint32_t options) {
        if (!count || count > INT32_MAX) range_error();
        if (!block) null_error();
        const auto size = blocks.size(block);
        if (start > size || count > size - start) throw StorageError{3, "metadata outside frame block"};
        if (roots_.size() >= 1024 || count > limit) exhausted();
        Root root{block, start, count, options};
        Buffer data(count);
        for (uint32_t i = 0; i < count; ++i) data[i] = static_cast<uint8_t>(blocks.read(block, start + i, 1));
        try {
            parse(data, root);
        } catch (const metadata::ParseError& error) {
            if (error.status == 5) throw StorageError{5, "unsupported metadata layout"};
            bad_image();
        }
        roots_.push_back(root);
        return static_cast<uint32_t>(roots_.size());
    }

    Number invoke(const Call& call, uint64_t& self, const Number* input, FrameBlocks& blocks, Readers& readers,
                  StringPool& strings, Bytes& bytes, GuidValues& guids) {
        namespace mh = metadata_handle;
        if (call.id >= static_cast<uint32_t>(table_types::Op::DebugBlob))
            return debug_.invoke<View>(roots_, call, self, input, blocks);
        if (call.id >= static_cast<uint32_t>(table_types::Op::Row))
            return read_table<View>(roots_, call, self, input, blocks);
        const auto op = static_cast<StreamOp>(call.id);
        const auto result = call.signature.result.kind;
        const auto id = call.signature.instance ? low(self) : low(input[0].bits);
        const auto a = call.signature.instance ? low(input[0].bits) : low(input[1].bits);
        if (!id) {
            if (!call.signature.instance) null_error();
            throw StorageError{6, "System.NullReferenceException"};
        }
        const auto& root = roots_.at(id - 1);
        View view(root, blocks);
        const TableData<Root> data{root, blocks};
        switch (op) {
        case StreamOp::Length: return {result, root.size};
        case StreamOp::Version: return {result, view.decode(root.version, strings)};
        case StreamOp::Options: return {result, root.options};
        case StreamOp::KindOf: return {result, 0}; // Only ordinary ECMA-335 images reach this point.
        case StreamOp::IsAssembly: return {result, root.rows[32] == 1};
        case StreamOp::Assembly:
            if (root.rows[32] != 1) invalid();
            return {result, id};
        case StreamOp::Algorithm: return {result, data.cell(32, 1, 0)};
        case StreamOp::Flags: return {result, data.cell(32, 1, 5)};
        case StreamOp::PublicKey: return {result, data.cell(32, 1, 6)};
        case StreamOp::AssemblyName: return {result, data.cell(32, 1, 7)};
        case StreamOp::Culture: return {result, data.cell(32, 1, 8)};
        case StreamOp::Equals: case StreamOp::StartsWith: {
            if (!input[1].bits) null_error();
            const auto tag = call.signature.parameters[0].token;
            const auto decoded = tag == mh::document_name ? view.document(a, strings) :
                                 view.decode(view.string(a & mh::offset_mask), strings);
            auto left = std::u16string_view(strings.text(decoded));
            const auto right = std::u16string_view(strings.text(low(input[1].bits)));
            if (op == StreamOp::StartsWith) left = left.substr(0, right.size());
            return {result, compare_char_text(left, right, input[2].bits != 0) == 0};
        }
        case StreamOp::Module:
            if (root.portable) invalid();
            return {result, id};
        case StreamOp::Comparer: return {result, id};
        case StreamOp::Generation: return {result, data.cell(0, 1, 0)};
        case StreamOp::Name: return {result, data.cell(0, 1, 1)};
        case StreamOp::Mvid: return {result, data.cell(0, 1, 2)};
        case StreamOp::GenerationId: return {result, data.cell(0, 1, 3)};
        case StreamOp::BaseGenerationId: return {result, data.cell(0, 1, 4)};
        case StreamOp::HeapSize: case StreamOp::HeapOffset:
            if (a >= root.heaps.size()) range_error();
            return {result, op == StreamOp::HeapSize ? root.heaps[a].length : root.heaps[a].start};
        case StreamOp::Rows:
            if (a >= 64) range_error();
            return {result, a < root.rows.size() ? root.rows[a] : 0u};
        case StreamOp::Resolve: {
            const auto code = low(input[2].bits) & 255u;
            if (code != 0 && code != 17 && code != 18) range_error();
            return {result, code};
        }
        case StreamOp::Token: case StreamOp::Row: case StreamOp::Offset:
            return {result, token(root, op, call.signature.parameters[1].token, input[1].bits)};
        case StreamOp::Guid: {
            if (!a) return {result, 0};
            const auto heap = root.heaps[3];
            if (a > heap.length / 16) bad_image();
            GuidValues::Guid::Bytes guid{};
            for (uint32_t i = 0; i < 16; ++i)
                guid[i] = static_cast<uint8_t>(view.byte(heap.start + (a - 1) * 16 + i));
            std::reverse(guid.begin(), guid.begin() + 4);
            std::swap(guid[4], guid[5]);
            std::swap(guid[6], guid[7]);
            return {result, guids.restore(guid)};
        }
        case StreamOp::Next: {
            const auto tag = call.signature.result.token;
            const bool user = tag == mh::user_string, str = tag == mh::string;
            const auto heap = root.heaps[user ? 0 : str ? 1 : 2];
            const auto part = str ? view.string(a & mh::offset_mask) : view.blob(a, user, true);
            const auto next = part.start + part.length - heap.start + (str ? 1u : 0u);
            return {result, next < heap.length ? next : 0u};
        }
        case StreamOp::NameBlob: return {result, view.document(a, strings)};
        case StreamOp::String: return {result, view.decode(view.string(a & mh::offset_mask), strings)};
        case StreamOp::UserString: return {result, view.decode(view.blob(a, true), strings, true)};
        case StreamOp::BlobReader: case StreamOp::StringReader: {
            const auto part = op == StreamOp::BlobReader ? view.blob(a, false) : view.string(a & mh::offset_mask);
            return {result, readers.create(blocks, root.block, root.start + part.start, part.length)};
        }
        case StreamOp::BlobBytes: {
            const auto part = view.blob(a, false);
            const auto target = bytes.create(static_cast<int32_t>(part.length));
            for (uint32_t i = 0; i < part.length; ++i)
                bytes.write(target, i, static_cast<uint8_t>(view.byte(part.start + i)));
            return {result, target};
        }
        default: throw StorageError{3, "invalid metadata stream operation"};
        }
    }
};

}  // namespace novaclr::vm::typed::symbols
#endif
