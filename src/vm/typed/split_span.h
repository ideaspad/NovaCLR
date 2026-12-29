#ifndef NOVACLR_VM_TYPED_SPLIT_SPAN_H
#define NOVACLR_VM_TYPED_SPLIT_SPAN_H

#include "vm/typed/bind_extension.h"

#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

class Chars;
class StringPool;
bool bind_span_split(const BindingRequest& request, Call& result);
bool bind_span_split_dispose(const Module& module, uint32_t token, uint32_t constraint, Call& result);

enum class SplitOp : uint32_t {
    Unit, Sequence, Any, Strings, Copy, Current, Source, Move, FromArray, Length, Slice, Dispose, Search
};
struct SplitRange {
    uint32_t start = 0, end = 0;
};
struct SplitView {
    uint32_t owner = 0, index = 0, count = 0;
};
struct SplitSource {
    SplitOp op;
    SplitView text;
    SplitView separator; // owner is a code unit for SplitOp::Unit
};

class SplitRanges final {
public:
    uint32_t create(int32_t count);
    uint32_t size(uint32_t id) const;
    SplitRange read(uint32_t id, uint32_t index) const;
    void write(uint32_t id, uint32_t index, SplitRange value);
    uint32_t add(SplitSource source);
    const SplitSource& get(uint32_t id) const;
    uint32_t split(SplitSource source, SplitView output, uint32_t options,
                   const Chars& chars, const StringPool& strings);
private:
    std::vector<std::vector<SplitRange>> arrays_;
    std::vector<SplitSource> sources_;
    uint32_t used_ = 0;
};

SplitRange split_next(const SplitSource& source, uint32_t& next,
                      const Chars& chars, const StringPool& strings);

}  // namespace novaclr::vm::typed
#endif
