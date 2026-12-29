#ifndef NOVACLR_VM_TYPED_CONVERT_VALUE_H
#define NOVACLR_VM_TYPED_CONVERT_VALUE_H

#include "vm/typed/binary.h"
#include "vm/typed/char_span.h"

namespace novaclr::vm::typed {

class DecimalValues;
bool bind_convert_value(const BindingRequest& request, Call& result);

struct ConvertArgument {
    Number value;
    uint32_t index;
    uint32_t count;
    uint32_t id() const { return static_cast<uint32_t>(value.bits); }
};

struct ConvertResult {
    uint64_t bits;
    uint32_t written = 0;
    uint32_t consumed = 0;
    Kind actual = Kind::Void; // ChangeType may return a managed string as Object.
};

ConvertResult convert_value(const Call& call, const ConvertArgument* args, StringPool& strings,
                            Bytes& bytes, Chars& chars, Storage& storage, DecimalValues& decimals);

}  // namespace novaclr::vm::typed
#endif
