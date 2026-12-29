#ifndef NOVACLR_VM_TYPED_LINKED_FORMAT_H
#define NOVACLR_VM_TYPED_LINKED_FORMAT_H

#include <cstdint>
#include <string>

namespace novaclr::vm::typed {

class DecimalValues;
struct Module;

// Consult the scalar linker's existing resource-format registration. A
// closed error graph may use only an already admitted call from its guard.
bool linked_guard_format(const Module& core, uint32_t caller, uint32_t target);

// Format a boxed scalar, or two arguments with an optional leading name.
// Preserve the original element tags, including signedness and native width.
// The linker admits only Decimal for VALUETYPE. Its payload is a handle
// owned by the calling execution's DecimalValues pool.
std::u16string linked_format(const std::u16string& pattern, const std::u16string& argument);
std::u16string linked_format(const std::u16string& pattern, uint8_t tag, uint64_t bits,
                             const DecimalValues* decimals);
std::u16string linked_format(const std::u16string& pattern, uint8_t first_tag, uint64_t first_bits,
                             uint8_t second_tag, uint64_t second_bits, const DecimalValues* decimals = nullptr,
                             const std::u16string* prefix = nullptr);

// String arguments enter System.SR.Format by reference, without boxing.
std::u16string linked_format(const std::u16string& pattern, const std::u16string& first,
                             uint8_t second_tag, uint64_t second_bits, const DecimalValues* decimals,
                             const std::u16string* prefix = nullptr);

// The resource format's two object arguments may include a reflected name.
std::u16string linked_format(const std::u16string& pattern, const std::u16string& first,
                             const std::u16string& second, const std::u16string* prefix = nullptr);

}  // namespace novaclr::vm::typed

#endif
