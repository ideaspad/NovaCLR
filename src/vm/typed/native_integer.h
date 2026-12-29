#ifndef NOVACLR_VM_TYPED_NATIVE_INTEGER_H
#define NOVACLR_VM_TYPED_NATIVE_INTEGER_H

#include "vm/typed/numbers.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace novaclr::vm::typed {

struct BindingRequest;
class StringPool;
class Bytes;
class Chars;
struct NativeBytes {
    Bytes* pool = nullptr;
    uint32_t start = 0;
    uint32_t count = 0;
};
struct NativeChars {
    std::u16string_view input{};
    Chars* destination = nullptr;
    uint32_t start = 0;
    uint32_t count = 0;
};
bool bind_native_integer(const BindingRequest& request, Call& result);
bool bind_native_field(const Module& module, uint32_t token, Call& result);

// Text views are borrowed only for the duration of this call. BigMul, TryParse
// and TryFormat publish out values only after argument checks succeed.
[[nodiscard]] Number native_integer_call(uint32_t id, Number receiver,
                                         const Number* args, size_t count,
                                         StringPool* strings = nullptr,
                                         Number* output = nullptr,
                                         NativeBytes bytes = {}, NativeChars chars = {});

}  // namespace novaclr::vm::typed

#endif
