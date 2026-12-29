#ifndef NOVACLR_IR_FRAME_LAYOUT_H
#define NOVACLR_IR_FRAME_LAYOUT_H

#include <cstdint>

namespace novaclr::ir {

namespace stack {
enum class Access : uint8_t { Direct, Writable, ReadOnly };
enum class Lifetime : uint8_t { None, External, Frame };
enum class Kind : uint8_t { Void, I32, I64, Float, NativeInt, Reference, Null, Value, ByRef };
enum class Root : uint8_t { None, Object, Interior, Aggregate };
}  // namespace stack

// Physical register facts at one verified program point. The binder retains
// the exact storage type. An unassigned root still needs zeroed storage.
struct FrameSlot {
    stack::Kind kind = stack::Kind::Void;
    stack::Root root = stack::Root::None;
    stack::Lifetime lifetime = stack::Lifetime::None;
    bool initialized = true;
    uint32_t root_layout = 0;
    stack::Access access = stack::Access::Direct;

    constexpr bool valid() const noexcept {
        using stack::Access;
        using stack::Kind;
        using stack::Lifetime;
        using stack::Root;
        if (kind == Kind::ByRef) {
            // A byref can point into a value containing references. Its own
            // slot is always an interior root, regardless of pointee layout.
            return root == Root::Interior && (access == Access::ReadOnly || access == Access::Writable) &&
                   (initialized ? lifetime == Lifetime::External || lifetime == Lifetime::Frame
                                : lifetime == Lifetime::None);
        }
        if (access != Access::Direct || lifetime != Lifetime::None) {
            return false;
        }
        switch (kind) {
        case Kind::Value:
            return root == (root_layout ? Root::Aggregate : Root::None);
        case Kind::Reference: case Kind::Null:
            return root == Root::Object && !root_layout && (kind != Kind::Null || initialized);
        case Kind::Void: case Kind::I32: case Kind::I64: case Kind::Float: case Kind::NativeInt:
            return root == Root::None && !root_layout && (kind != Kind::Void || initialized);
        default:
            return false;
        }
    }
};

// Receivers count as arguments. Locals follow them, then evaluation slots
// in bottom-to-top order. The return slot is a contract, not another register.
// A non-void uniform slot compresses a homogeneous register file. Mixed frames
// keep their individual active slots per program point in verifier order.
struct FrameLayout {
    uint32_t argument_count = 0;
    uint32_t local_count = 0;
    uint32_t stack_capacity = 0;
    FrameSlot result;
    FrameSlot uniform;
    bool init_locals = false;

    constexpr bool valid() const noexcept {
        return uint64_t{argument_count} + local_count + stack_capacity <= UINT32_MAX &&
               result.valid() && result.initialized && result.kind != stack::Kind::Null &&
               result.lifetime != stack::Lifetime::Frame && uniform.valid();
    }

    // Call only for a validated layout.
    constexpr bool returns_void() const noexcept { return result.kind == stack::Kind::Void; }
    constexpr uint32_t stack_begin() const noexcept { return argument_count + local_count; }
    constexpr uint32_t register_count() const noexcept { return stack_begin() + stack_capacity; }
};

}  // namespace novaclr::ir

#endif
