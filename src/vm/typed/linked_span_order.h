#ifndef NOVACLR_VM_TYPED_LINKED_SPAN_ORDER_H
#define NOVACLR_VM_TYPED_LINKED_SPAN_ORDER_H

#include "vm/typed/plan.h"

#include <array>
#include <functional>

namespace novaclr::vm::typed {

namespace span_order {
bool inspected(const Image& image);
}

// Addresses are relative to one argument and cannot escape this invocation.
// Identity and offset are compared by Unsafe.AreSame even for empty views.
struct SpanOrderRegion {
    uint64_t storage = 0;
    // The suspended frame identifies byte-based stack storage by bit 32.
    // Other views use a starting cell in a typed backing pool.
    uint64_t start = 0;
    uint32_t count = 0;
    std::function<uint64_t(uint32_t)> read;
    uint64_t byte_start(uint32_t width) const {
        return (storage & (uint64_t{1} << 32)) ? start : start * width;
    }
};

struct SpanOrderRequest {
    Signature signature;
    uint8_t tag = 0;
    bool pair = false;
    bool writable = false;
    std::string_view name;
    // A ranged character search has one or two additional Int32 arguments.
    // The signed values reach the original IL unchanged for validation.
    bool ranged() const {
        return signature.instance && !pair && signature.parameters.size() > 1;
    }
    // String MemberRefs use UTF-16 cells too, but they carry a nullable
    // object identity instead of a caller-owned span.
    bool strings() const {
        return signature.instance ||
               (!signature.parameters.empty() && signature.parameters.front() == Type{Kind::String});
    }
};

// Only exact public MethodSpec signatures are candidates. The registry must
// resolve both the declaration and the views to the same implementation.
bool span_order_request(const Module& source, const Function& caller, uint32_t token, SpanOrderRequest& request);

// ThrowHelper IL selects the literal and performs the throw. Keep actual
// object creation and exception dispatch on the caller's managed heap.
struct SpanOrderExceptions {
    std::function<uint32_t(const Module&, const Method&, uint32_t, const std::u16string&)> resource;
    std::function<uint32_t(const Method&, uint32_t, const char*, const std::u16string&, uint32_t)> argument;
    std::function<void(const Method&, uint32_t, uint32_t)> raise;
};

class LinkedSpanOrder final {
public:
    using Audit = void (*)(const Image&, const Method&, const Instruction&, const Method&, const char*);
    using NestedAudit = std::function<void(const Method&, const Instruction&, const Method&, const char*)>;
    struct ByteEquality {};
    LinkedSpanOrder(const Module& core, const Method& method, ByteEquality);
    int32_t equal_bytes(const std::array<SpanOrderRegion, 2>& views, uint64_t& budget,
                        uint32_t depth, const NestedAudit& audit) const;
    LinkedSpanOrder(const Module& core, const Method& method);
    LinkedSpanOrder(const Module& core, uint32_t type, const SpanOrderRequest& request);
    const SpanOrderRequest& request() const;
    const Function& root() const;
    size_t bytes() const;
    size_t frame_bytes() const;
    int32_t invoke(const std::array<SpanOrderRegion, 2>& views, uint64_t item,
                   uint64_t& budget, uint32_t depth, Audit audit,
                   const SpanOrderExceptions& exceptions = {},
                   const std::array<uint32_t, 2>& bounds = {}) const;
private:
    struct Graph;
    struct Run;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
