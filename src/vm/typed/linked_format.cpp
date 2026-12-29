#include "vm/typed/linked_format.h"

#include "vm/typed/builder.h"
#include "vm/typed/composite.h"
#include "vm/typed/decimal_value.h"
#include "vm/typed/strings.h"

namespace novaclr::vm::typed {
namespace {

std::u16string resource_argument(uint8_t tag, uint64_t bits, const DecimalValues* decimals) {
    static_assert(sizeof(void*) == 4 || sizeof(void*) == 8);
    if (tag == 0x11) {
        if (!decimals) throw StorageError{5, "missing Decimal resource value pool"};
        if (bits > UINT32_MAX) throw StorageError{3, "invalid Decimal resource handle"};
        return decimals->format(static_cast<uint32_t>(bits));
    }
    if (tag == 0x18 || tag == 0x19) {
        // ELEMENT_TYPE_I/U share the invariant conversion of I4/U4 or I8/U8.
        const uint8_t signed_tag = sizeof(void*) == 8 ? 0x0a : 0x08;
        tag = static_cast<uint8_t>(signed_tag + (tag == 0x19));
    }
    if (tag < 0x02 || tag > 0x0d) {
        throw StorageError{5, "unsupported resource format argument"};
    }
    return builder_scalar(tag, bits);
}

std::u16string format_arguments(const std::u16string& pattern, const uint32_t* ids, uint32_t count,
                                StringPool& pool) {
    // StringPool formats pre-rendered values and ignores numeric specifiers.
    // A colon in literal text is valid, so inspect only actual format holes.
    if (pattern.find(u':') != pattern.npos) {
        const auto parsed = Composites::parse(pool.create(pattern), pool);
        for (const auto& item : parsed.items) {
            if (item.index != UINT32_MAX && !item.text.empty()) {
                throw StorageError{5, "unsupported resource format specifier"};
            }
        }
    }
    return pool.text(pool.format(pattern, ids, count));
}

}  // namespace

std::u16string linked_format(const std::u16string& pattern, uint8_t tag, uint64_t bits,
                             const DecimalValues* decimals) {
    return linked_format(pattern, resource_argument(tag, bits, decimals));
}

std::u16string linked_format(const std::u16string& pattern, const std::u16string& argument) {
    StringPool pool;
    const auto id = pool.create(argument);
    return format_arguments(pattern, &id, 1, pool);
}

std::u16string linked_format(const std::u16string& pattern, uint8_t first_tag, uint64_t first_bits,
                             uint8_t second_tag, uint64_t second_bits, const DecimalValues* decimals,
                             const std::u16string* prefix) {
    return linked_format(pattern, resource_argument(first_tag, first_bits, decimals),
                         second_tag, second_bits, decimals, prefix);
}

std::u16string linked_format(const std::u16string& pattern, const std::u16string& first,
                             uint8_t second_tag, uint64_t second_bits, const DecimalValues* decimals,
                             const std::u16string* prefix) {
    return linked_format(pattern, first, resource_argument(second_tag, second_bits, decimals), prefix);
}

std::u16string linked_format(const std::u16string& pattern, const std::u16string& first,
                             const std::u16string& second, const std::u16string* prefix) {
    StringPool pool;
    const uint32_t ids[] = {prefix ? pool.create(*prefix) : 0, pool.create(first), pool.create(second)};
    return format_arguments(pattern, prefix ? ids : ids + 1, prefix ? 3 : 2, pool);
}

}  // namespace novaclr::vm::typed
