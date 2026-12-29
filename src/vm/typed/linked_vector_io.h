#ifndef NOVACLR_VM_TYPED_LINKED_VECTOR_IO_H
#define NOVACLR_VM_TYPED_LINKED_VECTOR_IO_H

#include "vm/typed/blocks.h"
#include "vm/typed/geometry.h"

#include <array>
#include <functional>

namespace novaclr::vm::typed {
class VectorValues;
struct SpanView;

// These frames exchange only geometry snapshots and checked block locations.
// Unsafe intrinsics may reinterpret a location, but never expose a host address.
class LinkedVectorIO final {
public:
    enum class Mode : uint8_t { Raw, Borrow, Aligned, NonTemporal, Copy, TryCopy };
    struct Request {
        Type vector;
        uint32_t width = 0;
        bool load = false;
        uint8_t element = 0;
        Mode mode = Mode::Raw;
        bool indexed = false;
        bool copy() const { return mode == Mode::Copy || mode == Mode::TryCopy; }
        const char* vector_name() const {
            if (element) return "System.Numerics.Vector`1";
            return width == 2 ? "System.Numerics.Vector2" :
                   width == 3 ? "System.Numerics.Vector3" : "System.Numerics.Vector4";
        }
    };
    using Observer = void (*)(const Image&, const Method&, const Instruction&, const Method&, const char*);

    static bool request(const Module& source, uint32_t token, Request& req);
    LinkedVectorIO(const Module& core, uint32_t owner, uint32_t vector, Request req,
                   uint32_t register_type, uint32_t element_type, uint32_t byte_type, uint32_t span_type);
    Call call(uint32_t token) const {
        if (copy()) {
            const Type span{req_.element == 9 ? Kind::Span : Kind::NumericSpan, req_.element};
            return {{attempt() ? Type{Kind::I32} : Type{}, {span}, true}, req_.vector, token, Builtin::LinkedVectorIO};
        }
        const Type pointer{address_kind()};
        Signature sig = load() ? Signature{req_.vector, {pointer}, false}
                               : Signature{{}, {req_.vector, pointer}, false};
        if (indexed()) sig.parameters.push_back({sizeof(void*) == 8 ? Kind::I64 : Kind::I32});
        return {std::move(sig), {}, token, Builtin::LinkedVectorIO};
    }
    bool matches(const Call& bound, uint32_t token) const {
        const auto expected = call(token);
        return bound.method == token && bound.builtin == expected.builtin && bound.owner == expected.owner &&
               !bound.id && !bound.specialization && bound.signature.instance == expected.signature.instance &&
               bound.signature.result == expected.signature.result &&
               bound.signature.parameters == expected.signature.parameters;
    }
    bool load() const { return req_.load; }
    bool copy() const { return req_.copy(); }
    bool attempt() const { return req_.mode == Mode::TryCopy; }
    bool indexed() const { return req_.indexed; }
    bool portable() const { return req_.element != 0; }
    Type vector() const { return req_.vector; }
    Kind address_kind() const {
        return req_.mode != Mode::Borrow ? Kind::StackPtr :
               req_.element == 5 ? Kind::ByteAddress : req_.element == 12 ? Kind::SingleAddress : Kind::ByRef;
    }
    uint32_t element_size() const {
        if (copy() && req_.element != 9) return numeric_span_width(req_.element);
        return req_.element == 5 ? 1u : 4u;
    }
    const Image& image() const { return *nodes_[Entry].body.origin; }
    const Method& target() const { return *nodes_[Entry].body.method; }
    size_t bytes() const { return bytes_; }
    using LaneWriter = std::function<void(uint32_t, uint64_t)>;
    uint32_t execute(FrameBlocks& blocks, Geometry& geometry, uint32_t block, uint32_t offset,
                     uint32_t value, uint64_t& budget, uint32_t depth, Observer trace,
                     VectorValues& vectors, const SpanView& view, uint64_t displacement,
                     const LaneWriter& store) const;

private:
    enum Form : uint8_t { Entry, Helper, Convert, Memory, Guard, Supported, Aligned, Alignment, Count,
                          ByteGuard, ByteSupported, Violation, Length, Reference, TooShort, End };
    enum class Action : uint8_t { None, Invoke, AsRef, As, Read, Write, BitCast, Handle, Equal, Throw, Add,
                                  Message };
    struct Edge {
        Action action = Action::None;
        Form callee = End;
        uint32_t type = 0;
    };
    struct Node {
        Function body;
        std::vector<Edge> edges;
        uint8_t arity = 0;
        bool result = false;
    };
    struct Builder;
    Request req_;
    std::vector<Node> nodes_;
    size_t bytes_ = 0;
};

}  // namespace novaclr::vm::typed
#endif
