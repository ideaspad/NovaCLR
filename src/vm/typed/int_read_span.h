#ifndef NOVACLR_VM_TYPED_INT_READ_SPAN_H
#define NOVACLR_VM_TYPED_INT_READ_SPAN_H

#include "vm/typed/list_value.h"
#include "vm/typed/span_bind.h"
#include "vm/typed/storage.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace novaclr::vm::typed {

// Keep this local in the calling frame. Both stores outlive the borrow and
// nested calls return in stack order, as required by Storage::CallbackRoot.
// Pass the original runtime kind before normalizing enumerable wrappers.
class IntReadSpan final {
public:
    static constexpr bool accepts(Kind kind) noexcept {
        return kind == Kind::Array || kind == Kind::IntList;
    }

    IntReadSpan(Storage& storage, const IntLists& lists, Kind kind, uint64_t bits,
                int32_t offset = 0, std::optional<int32_t> count = std::nullopt) {
        if (!accepts(kind)) throw StorageError{5, "unsupported int span source"};
        if (!bits) throw StorageError{6, "System.ArgumentNullException"};
        if (bits > UINT32_MAX) throw StorageError{3, "invalid int span owner"};
        const auto id = static_cast<uint32_t>(bits);
        if (kind == Kind::Array) {
            // Storage::length is also defined for object arrays.
            if (!storage.is_array(id)) throw StorageError{3, "expected an i32 array"};
            const auto size = storage.length(id);
            const auto length = checked_length(size, offset, count);
            root_.emplace(storage, id);
            view_.storage = id;
            view_.byte_offset = static_cast<uint64_t>(offset) * sizeof(int32_t);
            view_.length = static_cast<uint32_t>(length);
            view_.get = [&storage, id, offset, limit = view_.length](uint32_t index) {
                if (index >= limit) throw StorageError{6, "System.IndexOutOfRangeException"};
                return storage.element(id, offset + static_cast<int32_t>(index));
            };
        } else {
            // Validate the owner before looking up Count. Never borrow spare
            // capacity or register an invocation-local list id as a GC root.
            lists.items(id);
            const auto length = checked_length(lists.length(id), offset, count);
            view_ = lists.read_span(id, offset, length);
            lists_ = &lists;
            owner_ = id;
            version_ = lists.version(id);
        }

        // All copies share a revocable getter. Clear its captures on unwind
        // before the root is popped, even if a nested call copied just get.
        reader_ = std::make_shared<Reader>(std::move(view_.get));
        view_.get = [reader = reader_](uint32_t index) {
            if (!*reader) throw StorageError{3, "expired int span"};
            return (*reader)(index);
        };
        view_.set = [](uint32_t, int32_t) { throw StorageError{3, "readonly int span"}; };
    }

    IntReadSpan(const IntReadSpan&) = delete;
    IntReadSpan& operator=(const IntReadSpan&) = delete;
    ~IntReadSpan() {
        if (owns_reader_) *reader_ = nullptr;
    }

    const SpanView& view() const & {
        if (!*reader_) throw StorageError{3, "expired int span"};
        if (lists_ && !lists_->current_span(owner_, version_, view_.storage)) {
            throw StorageError{6, "System.InvalidOperationException"};
        }
        return view_;
    }
    const SpanView& view() const && = delete;

    // Relative to the active window. A slice shares the original revocation
    // and root, independent of the lifetime of any intermediate slices.
    IntReadSpan slice(int32_t offset, std::optional<int32_t> count = std::nullopt) const {
        return IntReadSpan(*this, offset, count);
    }

private:
    IntReadSpan(const IntReadSpan& parent, int32_t offset, std::optional<int32_t> count)
        : reader_(parent.reader_), lists_(parent.lists_), owner_(parent.owner_),
          version_(parent.version_), owns_reader_(false) {
        const auto& input = parent.view();
        const auto size = checked_length(static_cast<int32_t>(input.length), offset, count);
        // Each validated range is inside the original Int32-sized source.
        // Flatten offsets instead of building a chain of getter closures.
        first_ = parent.first_ + static_cast<uint32_t>(offset);
        view_.storage = input.storage;
        view_.byte_offset = input.byte_offset + static_cast<uint64_t>(offset) * sizeof(int32_t);
        view_.length = static_cast<uint32_t>(size);
        view_.get = [reader = reader_, first = first_, limit = view_.length](uint32_t index) {
            if (!*reader) throw StorageError{3, "expired int span"};
            if (index >= limit) throw StorageError{6, "System.IndexOutOfRangeException"};
            return (*reader)(first + index);
        };
        view_.set = input.set;
    }

    static int32_t checked_length(int32_t size, int32_t offset, std::optional<int32_t> count) {
        if (offset < 0 || offset > size || (count && (*count < 0 || *count > size - offset))) {
            throw StorageError{6, "System.ArgumentOutOfRangeException"};
        }
        return count.value_or(size - offset);
    }

    using Reader = std::function<int32_t(uint32_t)>;
    std::optional<Storage::CallbackRoot> root_;
    std::shared_ptr<Reader> reader_;
    SpanView view_;
    const IntLists* lists_ = nullptr;
    uint32_t owner_ = 0;
    uint32_t version_ = 0;
    uint32_t first_ = 0;
    bool owns_reader_ = true;
};

}  // namespace novaclr::vm::typed

#endif
