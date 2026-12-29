#ifndef NOVACLR_VM_TYPED_GUID_VALUE_H
#define NOVACLR_VM_TYPED_GUID_VALUE_H

#include "bcl/net10/guid.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

#include <string>
#include <vector>

namespace novaclr::vm::typed {

bool bind_guid_value(const BindingRequest& request, Call& result);
std::u16string new_guid_text();
bool bind_guid_field(const Module& module, uint32_t token, Call& result);
bool bind_constrained_guid(const Module& module, uint32_t token, uint32_t constraint, Call& result);
bool guid_constructor(const Call& call);
class StringPool;

struct GuidError { const char* type; const char16_t* parameter = nullptr; };
struct GuidInput {
    std::u16string_view source;
    std::u16string_view format;
    std::vector<uint8_t> bytes;
    uint32_t capacity = 0;
};
struct GuidResult {
    Number value{};
    uint32_t parsed = 0;
    std::u16string characters;
    std::vector<uint8_t> bytes;
};

// The zero handle represents the all-zero default value. Handles are local
// to an interpreter invocation. A box copies all sixteen bytes into the GC heap.
class GuidValues {
public:
    using Guid = bcl::net10::Guid;
    uint32_t field(uint32_t id);
    uint32_t add(Guid value);
    uint32_t restore(const Guid::Bytes& bytes);
    const Guid& get(uint32_t id) const;
    GuidResult invoke(const Call& call, uint32_t receiver, const std::vector<Number>& args,
                      const GuidInput& input, StringPool& strings);
private:
    std::vector<Guid> values_{Guid{}};
};

}  // namespace novaclr::vm::typed
#endif
