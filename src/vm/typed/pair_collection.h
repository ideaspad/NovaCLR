#ifndef NOVACLR_VM_TYPED_PAIR_COLLECTION_H
#define NOVACLR_VM_TYPED_PAIR_COLLECTION_H

#include "vm/typed/int_map.h"

#include <array>

namespace novaclr::vm::typed {

// Only Dictionary<Int32,Int32> can currently supply this view. Never treat a
// key collection, boxed cursor or sorted dictionary as its storage owner.
struct PairCollection {
    static constexpr Type contract{Kind::IntMap, 28};
    static constexpr uint32_t id = 0x50430001u;
    enum Target : uint8_t {
        Entry, Key, Value, Add, DefaultComparer, Equals, IntEquals,
        TryInsert, Find, IsNull, Remove, Size
    };
    struct Body {
        Function fn;
        // The decoded instruction retains its original physical MemberRef or
        // MethodSpec. Bindings identify the corresponding target separately.
        std::vector<Target> targets;
    };
    std::array<Body, Size> methods;
    Signature signature;
    const Image* image = nullptr;
    size_t bytes = 0;
    uint32_t used_field = 0;
    uint32_t free_field = 0;
    uint32_t throw_behavior = 0;
};
}  // namespace novaclr::vm::typed

#endif
