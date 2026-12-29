#ifndef NOVACLR_VM_TYPED_CHAR_SPAN_H
#define NOVACLR_VM_TYPED_CHAR_SPAN_H

#include "vm/typed/bind_extension.h"

#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

class StringPool;

// A span stores (owner ID, UTF-16 offset, length), never a raw data pointer.
// Owner 0 is the default span. A high-bit tag distinguishes immutable string
// storage from the fixed-length, invocation-local char[] allocations.
class Chars final {
public:
    void attach_arrays(const std::shared_ptr<ArrayStatics>& arrays) { linked_arrays_ = arrays; }
    uint32_t create(int32_t count);
    uint32_t create(std::u16string_view source);
    uint32_t size(uint32_t id) const;
    uint16_t read(uint32_t id, uint32_t index, const StringPool* strings = nullptr) const;
    void write(uint32_t id, uint32_t index, uint16_t unit);
    void copy(uint32_t dest, uint32_t index, std::u16string_view source);
    uint32_t from_string(uint32_t id) const;
    std::u16string_view array(uint32_t id) const;
    std::u16string_view view(uint32_t id, uint32_t index, uint32_t count,
                             const StringPool& strings) const;
private:
    friend class LinkedInterpolation;
    char16_t* mutable_data(uint32_t id) {
        (void)array(id);
        return arrays_[id - 1].data();
    }
    uint32_t used_ = 0;
    std::deque<std::u16string> arrays_;
    std::shared_ptr<ArrayStatics> linked_arrays_;
};

// SearchValues<string> owns a snapshot of immutable string IDs. Later
// changes to the source array must not affect any lookup.
class StringSearches final {
public:
    uint32_t create(const StringPool& strings, uint32_t owner, uint32_t index,
                    uint32_t count, uint32_t comparison);
    int32_t find(const StringPool& strings, uint32_t id, std::u16string_view input) const;
private:
    struct Search {
        std::vector<uint32_t> values;
        bool fold;
    };
    std::deque<Search> sets_;
    uint32_t used_ = 0;
};

enum class CharSpanOp : uint32_t {
    Array = 1, String, View, Length, Empty, Slice, Item, Clear, Fill, Copy, TryCopy,
    ToArray, Equal, NotEqual, Trim, TrimStart, TrimEnd, WhiteSpace,
    Upper, Lower, Compare, Equals, Starts, Ends, Find, Last, Contains,
    SearchChars, SearchStrings, ContainsAny, IndexOfAny, EmptyView, ToString
};

bool bind_char_span(const BindingRequest& request, Call& result);
bool bind_constrained_char_span(const Module& module, uint32_t token, uint32_t constraint, Call& result);
enum class TextEnumeratorOp : uint32_t {
    StringRunes, SpanRunes, Lines, Chars, Copy, Move, Current, Clone, Reset, Dispose
};

bool bind_text_dispose(const Module& module, uint32_t token, uint32_t constraint, Call& result);
void trim_char_span(CharSpanOp op, std::u16string_view source, std::u16string_view trim,
                    uint32_t& index, uint32_t& count);
uint32_t map_char_span(Chars& chars, std::u16string_view source, uint32_t dest,
                       uint32_t offset, uint32_t length, bool upper);
int32_t compare_char_span(CharSpanOp op, std::u16string_view source,
                          std::u16string_view needle, uint32_t comparison);

}  // namespace novaclr::vm::typed
#endif
