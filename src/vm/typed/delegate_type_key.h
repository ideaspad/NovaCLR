#ifndef NOVACLR_VM_TYPED_DELEGATE_TYPE_KEY_H
#define NOVACLR_VM_TYPED_DELEGATE_TYPE_KEY_H

#include <cstdint>

namespace novaclr::vm::typed {

// A closed delegate need not have a TypeSpec. In that case its identity
// within this image heap is backed by the first identical MethodSpec argument.
// This private key must never be used as a CLI TypeSpec or MethodSpec token.
inline constexpr uint32_t embedded_delegate_tag = 0x6d000000u;
inline constexpr bool embedded_delegate(uint32_t key) {
    return (key & 0xff000000u) == embedded_delegate_tag && (key & 0xffffffu);
}

}  // namespace novaclr::vm::typed
#endif
