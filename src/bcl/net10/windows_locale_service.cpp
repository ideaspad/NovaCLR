#include "windows_locale_service.h"

#include "pal/windows_locale.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"

#include <string_view>

namespace novaclr::bcl::net10 {
namespace {

constexpr std::uint32_t units = 530;

// Certified callers use separate out locals and a separate UTF-16 buffer.
// Compare borrowed intervals without reconstructing a native address.
bool overlaps(const vm::ManagedAddress& left, const vm::ManagedAddress& right) {
    return left.byte_offset(right) < left.size_bytes() ||
           right.byte_offset(left) < right.size_bytes();
}

vm::ManagedAddress buffer(vm::ManagedValues& values, std::uint32_t slot) {
    const auto data = values.address(slot);
    if (data.owner().address || data.size_bytes() != units * 2 || data.contains_reference()) {
        throw Failure{Error::Unsupported, "Invalid frame-local locale buffer"};
    }
    return data;
}

bool system_default(vm::ManagedHeap& heap, gc::ObjectRef name) {
    constexpr std::u16string_view expected = u"!x-sys-default-locale";
    if (heap.type_id(name) != heap.instances().primitive(14)) {
        return false;
    }
    const auto input = vm::ManagedAccess::string_units(heap.heap(), name);
    if (input.size_bytes() != expected.size() * 2) {
        return false;
    }
    for (std::uint32_t i = 0; i < expected.size(); ++i) {
        if (input.slice(i * 2, 2).load_bits() != expected[i]) {
            return false;
        }
    }
    return true;
}

}  // namespace

std::uint32_t windows_locale_name(vm::ManagedValues& values, vm::ManagedHeap& heap,
                                  std::uint32_t first) {
    const auto name = values.reference(first);
    if (values.load_bits(first + 1) != 0x5c || values.load_bits(first + 3) != units ||
        (name.address && !system_default(heap, name))) {
        throw Failure{Error::Unsupported, "Unverified locale name arguments"};
    }
    const auto data = buffer(values, first + 2);
    data.check_block_permission(true);
    const auto source = name.address ? pal::WindowsLocale::System : pal::WindowsLocale::User;
    const auto result = pal::windows_default_locale(source);
    if (result.size() > units) {
        throw Failure{Error::InternalError, "Oversized locale name"};
    }
    for (std::uint32_t i = 0; i < result.size(); ++i) {
        data.slice(i * 2, 2).store_bits(result[i]);
    }
    return static_cast<std::uint32_t>(result.size());
}

std::uint32_t windows_locale_int(vm::ManagedValues& values, vm::ManagedHeap& heap,
                                 std::uint32_t first) {
    const auto name = values.reference(first);
    const auto lctype = static_cast<std::uint32_t>(values.load_bits(first + 1));
    const auto destination = values.address(first + 2);
    if (values.load_bits(first + 3) != 4 || destination.owner().address ||
        destination.size_bytes() != 4 || destination.contains_reference()) {
        throw Failure{Error::Unsupported, "Unverified locale integer arguments"};
    }
    // Validate destination writability and copy the managed string prefix into
    // owned storage before entering Win32. No managed address escapes into PAL.
    destination.check_block_permission(true);
    std::u16string owned;
    if (name.address) {
        if (heap.type_id(name) != heap.instances().primitive(14)) {
            throw Failure{Error::Unsupported, "Locale integer query requires a string"};
        }
        const auto input = vm::ManagedAccess::string_units(heap.heap(), name);
        const auto length = input.size_bytes() / 2;
        constexpr std::uint32_t max_prefix = 85;
        const auto copy_len = length < max_prefix ? length : max_prefix;
        owned.reserve(copy_len);
        for (std::uint32_t i = 0; i < copy_len; ++i) {
            owned.push_back(static_cast<char16_t>(input.slice(i * 2, 2).load_bits()));
        }
    }
    const auto result = pal::windows_locale_int(owned, !name.address, lctype);
    if (result.length) {
        destination.store_bits(result.value);
    }
    return result.length;
}

std::u16string windows_locale_string(vm::ManagedValues& values, std::uint32_t first) {
    const auto data = buffer(values, first);
    std::u16string result;
    for (std::uint32_t i = 0; i < units; ++i) {
        const auto unit = static_cast<char16_t>(data.slice(i * 2, 2).load_bits());
        if (!unit) {
            return result;
        }
        result.push_back(unit);
    }
    throw Failure{Error::Unsupported, "Unterminated Windows locale name"};
}

bool windows_preferred_languages(vm::ManagedValues& values, std::uint32_t first, bool sizing) {
    const auto count = values.address(first + 1);
    const auto length = values.address(first + 3);
    if (values.load_bits(first) != 8 || count.size_bytes() != 4 || length.size_bytes() != 4 ||
        count.owner().address || length.owner().address || count.contains_reference() ||
        length.contains_reference() || overlaps(count, length)) {
        throw Failure{Error::Unsupported, "Invalid UI language query"};
    }
    // An invalid later out parameter must not leave a partially committed
    // earlier result. No suspension or callback is allowed during this call.
    count.check_block_permission(true);
    length.check_block_permission(true);
    const auto capacity = static_cast<std::uint32_t>(length.load_bits());
    if (sizing) {
        if (capacity || values.load_bits(first + 2)) {
            throw Failure{Error::Unsupported, "Invalid language size query"};
        }
    } else {
        const auto data = values.address(first + 2);
        if (!capacity || capacity > INT32_MAX / 2 || data.size_bytes() != capacity * 2 ||
            data.contains_reference() || overlaps(count, data) || overlaps(length, data)) {
            throw Failure{Error::Unsupported, "Invalid UI language buffer"};
        }
        data.check_block_permission(true);
    }
    const auto result = pal::windows_ui_languages(capacity);
    if (!result.success) {
        return false;
    }
    if (!sizing) {
        const auto data = values.address(first + 2);
        for (std::uint32_t i = 0; i < result.data.size(); ++i) {
            data.slice(i * 2, 2).store_bits(result.data[i]);
        }
    }
    count.store_bits(result.count);
    length.store_bits(result.units);
    return true;
}

}  // namespace novaclr::bcl::net10
