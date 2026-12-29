#ifndef NOVACLR_VM_TYPED_BUILDER_H
#define NOVACLR_VM_TYPED_BUILDER_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"
#include "vm/typed/strings.h"

#include <algorithm>

namespace novaclr::vm::typed {

bool bind_builder(const BindingRequest& request, Call& result);
enum class ChunkOp : uint32_t { Create = 0x10000, Enumerate, Next, Current, LinkedAppend };
bool builder_copy(const Call& call);
bool builder_overwrites(const Call& call);
std::u16string builder_scalar(uint8_t tag, uint64_t raw);

// Builder identities are invocation-local. A copied reference aliases the
// same mutable buffer. ToString publishes an independent immutable snapshot.
class Builders final {
public:
    Number invoke(const Call& call, uint32_t receiver, const std::vector<Number>& args,
                  StringPool& strings, const std::vector<uint32_t>* objects = nullptr,
                  std::u16string_view decimal_text = {});
    std::u16string_view contents(uint32_t receiver) const;
    uint32_t to_string(uint32_t receiver, StringPool& strings) const;
    uint32_t temporary();
    void append_text(uint32_t receiver, std::u16string_view text);
    // The public receiver names the last chunk. Positions use the same
    // one-based ordinals as GetChunks, never addresses into the UTF-16 buffer.
    struct ChunkLayout {
        uint32_t offset;
        uint32_t length;
        uint32_t capacity;
        uint32_t maximum;
    };
    ChunkLayout chunk_layout(uint32_t receiver, uint32_t position) const {
        const auto units = chunk(receiver, position);
        const auto& b = buffers_[receiver - 1];
        const auto start = b.starts[position - 1];
        const auto extent = b.capacities[position - 1];
        return {static_cast<uint32_t>(start), static_cast<uint32_t>(units.size()),
                static_cast<uint32_t>(extent), static_cast<uint32_t>(b.maximum)};
    }

    void store_chunk_unit(uint32_t receiver, uint32_t position, uint32_t index, char16_t unit) {
        const auto layout = chunk_layout(receiver, position);
        if (index >= layout.length) throw StorageError{6, "System.IndexOutOfRangeException"};
        buffers_[receiver - 1].text[layout.offset + index] = unit;
    }

    // A verified graph can allocate one unexposed replacement tail. Reserve
    // its physical storage before publishing any of the managed field writes.
    void prepare_tail(uint32_t receiver, uint32_t capacity, size_t pending = 0) {
        chunk_count(receiver);
        auto& b = buffers_[receiver - 1];
        if (!capacity || b.text.size() > b.capacity || pending != b.capacity - b.text.size())
            throw StorageError{3, "invalid builder tail allocation"};
        if (capacity > remaining_) throw StorageError{7, "builder storage limit"};
        b.text.reserve(b.capacity + capacity);
        b.starts.reserve(b.starts.size() + 1);
        b.capacities.reserve(b.capacities.size() + 1);
    }

    // Publish a single staged stelem and its validated field writes together.
    // The incoming IL establishes both the new offset and the array extent.
    void publish_tail(uint32_t receiver, ChunkLayout tail, uint32_t index, char16_t unit, bool replaced) {
        const auto previous = chunk_layout(receiver, chunk_count(receiver));
        auto& b = buffers_[receiver - 1];
        if (tail.maximum != previous.maximum || index >= tail.capacity || tail.length != index + 1 ||
            static_cast<size_t>(tail.offset) + index != b.text.size())
            throw StorageError{3, "invalid builder tail write"};
        if (replaced) {
            if (index || b.text.size() != b.capacity || b.starts.size() == b.starts.capacity() ||
                b.capacities.size() == b.capacities.capacity() ||
                b.text.capacity() < b.text.size() + tail.capacity)
                throw StorageError{3, "invalid builder tail publication"};
            if (tail.capacity > remaining_) throw StorageError{7, "builder storage limit"};
            const auto total = b.text.size() + tail.capacity;
            b.starts.push_back(tail.offset);
            b.capacities.push_back(0);
            reserve(b, total);
        } else if (tail.offset != previous.offset || tail.capacity != previous.capacity) {
            throw StorageError{3, "invalid builder tail alias"};
        }
        b.text.push_back(unit);
    }

    // The staged bytes came from decoded stores or a checked Memmove. A
    // replacement is valid only after the original array has been filled.
    void publish_text(uint32_t receiver, ChunkLayout tail, std::u16string_view staged, bool replaced) {
        const auto previous = chunk_layout(receiver, chunk_count(receiver));
        auto& b = buffers_[receiver - 1];
        if (tail.maximum != previous.maximum || tail.length > tail.capacity ||
            static_cast<size_t>(tail.offset) + tail.length != b.text.size() + staged.size())
            throw StorageError{3, "invalid staged builder text"};
        if (replaced) {
            if (tail.offset != b.capacity || !tail.capacity || b.starts.size() == b.starts.capacity() ||
                b.capacities.size() == b.capacities.capacity() ||
                b.text.capacity() < b.capacity + tail.capacity)
                throw StorageError{3, "invalid staged builder replacement"};
            if (tail.capacity > remaining_) throw StorageError{7, "builder storage limit"};
            const auto total = b.capacity + tail.capacity;
            b.starts.push_back(tail.offset);
            b.capacities.push_back(0);
            reserve(b, total);
        } else if (tail.offset != previous.offset || tail.capacity != previous.capacity) {
            throw StorageError{3, "invalid staged builder alias"};
        }
        b.text.append(staged);
    }

    // The IL has selected a retained chunk and either borrowed its array
    // or copied it to an unexposed replacement. Commit only a prefix of
    // that chunk. The contiguous buffer and its starts keep their owners.
    void publish_prefix(uint32_t receiver, uint32_t position, ChunkLayout tail,
                        std::u16string_view replacement) {
        const auto old = chunk_layout(receiver, position);
        auto& b = buffers_[receiver - 1];
        // Insert can leave spare space in a non-final chunk. Its already
        // charged array may extend beyond the former tail's logical end.
        // A retained alias must match that exact extent. A new array is
        // bounded by the capacity available to the resizing IL instead.
        if (tail.offset != old.offset || tail.maximum != old.maximum || tail.length > old.length ||
            old.length > old.capacity || tail.capacity < tail.length || tail.offset > b.capacity ||
            (replacement.empty() ? tail.capacity != old.capacity :
                tail.capacity > b.capacity - tail.offset || replacement.size() != tail.capacity ||
                old.length > replacement.size()))
            throw StorageError{3, "invalid retained builder prefix"};
        if (!replacement.empty() && tail.length)
            std::copy_n(replacement.data(), tail.length, b.text.data() + tail.offset);
        b.text.resize(static_cast<size_t>(tail.offset) + tail.length);
        b.starts.resize(position);
        b.capacities.resize(position);
        b.capacities.back() = tail.capacity;
        b.capacity = static_cast<size_t>(tail.offset) + tail.capacity;
    }

    // Commit staged in-place character replacements across chunks atomically.
    struct ChunkEdit {
        uint32_t position;
        uint32_t offset;
        std::u16string units;
    };
    void publish_replace(uint32_t receiver, const std::vector<ChunkEdit>& edits) {
        const auto count = chunk_count(receiver);
        auto& b = buffers_[receiver - 1];
        for (const auto& edit : edits) {
            if (!edit.position || edit.position > count)
                throw StorageError{3, "invalid builder replace chunk"};
            const auto layout = chunk_layout(receiver, edit.position);
            if (edit.offset > layout.length || edit.units.size() > layout.length - edit.offset)
                throw StorageError{3, "invalid builder replace range"};
        }
        for (const auto& edit : edits) {
            const auto start = b.starts[edit.position - 1];
            if (!edit.units.empty())
                std::copy_n(edit.units.data(), edit.units.size(), b.text.data() + start + edit.offset);
        }
    }

    // Validate budget for an unexposed MakeRoom chunk allocation before
    // staging any writes, then commit the verified chunk chain atomically.
    void prepare_insert(uint32_t receiver, uint32_t capacity) {
        chunk_count(receiver);
        if (!capacity) throw StorageError{3, "invalid builder insert allocation"};
        if (capacity > remaining_) throw StorageError{7, "builder storage limit"};
    }
    struct InsertedChunk {
        uint32_t offset;
        uint32_t length;
        uint32_t capacity;
        std::u16string text;
    };
    void publish_insert(uint32_t receiver, const std::vector<InsertedChunk>& chunks,
                        uint32_t added_capacity, uint32_t expected_length) {
        chunk_count(receiver);
        auto& b = buffers_[receiver - 1];
        if (chunks.empty() || added_capacity > remaining_)
            throw StorageError{3, "invalid builder insert state"};
        size_t pos = 0;
        for (const auto& c : chunks) {
            if (c.offset != pos || c.length != c.text.size() || c.length > c.capacity ||
                c.length > b.maximum - pos)
                throw StorageError{3, "invalid builder insert layout"};
            pos += c.length;
        }
        if (pos != expected_length) throw StorageError{3, "invalid builder insert length"};
        std::u16string next_text;
        next_text.reserve(pos);
        std::vector<std::size_t> next_starts;
        std::vector<std::size_t> next_caps;
        next_starts.reserve(chunks.size());
        next_caps.reserve(chunks.size());
        for (const auto& c : chunks) {
            next_starts.push_back(c.offset);
            next_caps.push_back(c.capacity);
            next_text.append(c.text);
        }
        remaining_ -= added_capacity;
        b.text = std::move(next_text);
        b.starts = std::move(next_starts);
        b.capacities = std::move(next_caps);
        b.capacity = b.starts.back() + b.capacities.back();
    }

    uint32_t chunk_count(uint32_t receiver) const;
    std::u16string_view chunk(uint32_t receiver, uint32_t position) const;
    std::u16string_view copy_source(uint32_t receiver, uint32_t start, uint32_t count,
                                    uint32_t destination, uint32_t offset, uint32_t length, bool array) const;

private:
    struct Buffer {
        std::u16string text;
        std::size_t capacity;
        std::size_t maximum;
        // Managed chunk boundaries in the contiguous UTF-16 buffer. Keep the
        // first chunk even when it is empty, as GetChunks enumerates it.
        std::vector<std::size_t> starts{0};
        // Per-chunk backing array capacities, parallel to starts. Always
        // maintains starts.back() + capacities.back() == capacity.
        std::vector<std::size_t> capacities{0};
    };
    void reserve(Buffer& buffer, std::size_t size);
    void grow(Buffer& buffer, std::size_t extra);
    void make_room(Buffer& buffer, std::size_t start, std::size_t amount);
    void close_gap(Buffer& buffer, std::size_t start, std::size_t amount);
    std::vector<Buffer> buffers_;
    std::size_t remaining_ = 8 * 1024 * 1024; // UTF-16 units
};

}  // namespace novaclr::vm::typed
#endif
