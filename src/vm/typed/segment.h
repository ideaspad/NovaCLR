#ifndef NOVACLR_VM_TYPED_SEGMENT_H
#define NOVACLR_VM_TYPED_SEGMENT_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

namespace novaclr::vm::typed {

class Bytes;
bool bind_segment(const BindingRequest& request, Call& result);
bool segment_constructor(const Call& call) noexcept;

// Handles identify immutable descriptors in one execution. Copying a handle
// copies the view. Only live handles retain the backing array.
class Segments final {
public:
    explicit Segments(uint32_t& empty) noexcept : empty_(empty) {}

    Number invoke(Storage& storage, const Call& call, uint32_t receiver,
                  const std::vector<Number>& args);
    Number invoke(Bytes& bytes, const Call& call, uint32_t receiver,
                  const std::vector<Number>& args);
    Number step(Storage& storage, const Call& call, uint32_t receiver, uint32_t& position) const;

    // A zero handle is default(ArraySegment<int>), with no backing store.
    struct View {
        uint32_t array;
        int32_t offset;
        int32_t count;
    };

    View get(uint32_t handle) const;
    // The caller must supply an already bounds-checked array slice.
    Number create(View view, Kind kind);

private:
    template<class Pool>
    Number invoke_core(Pool& pool, const Call& call, uint32_t receiver, const std::vector<Number>& args);
    uint32_t& empty_;
    std::vector<View> views_;
};

}  // namespace novaclr::vm::typed

#endif
