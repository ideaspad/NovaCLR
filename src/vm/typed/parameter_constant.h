#ifndef NOVACLR_VM_TYPED_PARAMETER_CONSTANT_H
#define NOVACLR_VM_TYPED_PARAMETER_CONSTANT_H

#include "bcl/net10/corelib.h"
#include "vm/typed/member_scope.h"

#include <array>

namespace novaclr::vm::typed {

// Metadata supplied to the runtime-owned ParameterInfo instance. The native
// metadata import returns raw CLI bytes. Managed IL selects the resulting box.
struct ParameterConstant {
    uint32_t token, flags, type;
    uint32_t tag = 0;
    uint64_t bits = 0;
    std::u16string text;
    uint32_t enum_token = 0; // local declaration, distinct from the CLI storage kind
    // Constructor signature and fixed arguments in metadata order. Keep these
    // separate from Constant so MdConstant can still observe ELEMENT_TYPE_VOID.
    uint8_t attribute_tag = 0;
    std::array<uint64_t, 5> arguments{};
};

namespace member_query {

// Only the two sealed, fixed-layout compiler attributes. Do not invoke a
// constructor here, synthesize a result, or coerce the .ctor argument types.
inline void read_parameter_attribute(const Image& image, const metadata::Tables& t,
                                     uint32_t row, ParameterConstant& result) {
    const auto coded = t.get(12, row, 1);
    const auto member = coded >> 3;
    if ((coded & 7u) != 3 || !member || member > t.count(10))
        throw StorageError{5, "unprojected parameter attribute constructor"};
    const auto owner = t.get(10, member, 0);
    const bool date = result.type == static_cast<uint32_t>(Kind::DateTime);
    if (result.attribute_tag || (!date && result.type != static_cast<uint32_t>(Kind::Decimal)) ||
        (owner & 7u) != 1 || !bcl::net10::is_runtime_ref(t, owner >> 3, image.bytes,
            "System.Runtime.CompilerServices", date ? "DateTimeConstantAttribute" : "DecimalConstantAttribute"))
        throw StorageError{5, "unprojected parameter attributes"};
    const auto sig = t.blob(t.get(10, member, 2));
    const auto* shape = image.bytes.data() + sig.offset;
    if (t.string(t.get(10, member, 1)) != ".ctor" || sig.size != (date ? 4u : 8u) ||
        shape[0] != 0x20 || shape[1] != (date ? 1 : 5) || shape[2] != 1 ||
        (date ? shape[3] != 10 : shape[3] != 5 || shape[4] != 5 || (shape[5] != 8 && shape[5] != 9) ||
                shape[6] != shape[5] || shape[7] != shape[5]))
        throw StorageError{3, "invalid parameter attribute signature"};
    const auto blob = t.blob(t.get(12, row, 2));
    const auto* bytes = image.bytes.data() + blob.offset;
    if (blob.size != (date ? 12u : 18u) || bytes[0] != 1 || bytes[1] ||
        bytes[blob.size - 2] || bytes[blob.size - 1])
        throw StorageError{3, "invalid parameter attribute data"};
    size_t at = 2;
    for (size_t i = 0; i < shape[1]; ++i) {
        const auto width = date ? 8u : i < 2 ? 1u : 4u;
        for (unsigned j = 0; j < width; ++j)
            result.arguments[i] |= uint64_t{bytes[at++]} << (8 * j);
    }
    result.attribute_tag = shape[sig.size - 1];
}

inline ParameterConstant read_parameter_constant(const Image& image, const metadata::Tables& tables,
                                                  uint32_t param, uint32_t flags, uint32_t declared,
                                                  size_t& remaining, bool allow_null_ref = false) {
    const auto charge = [&](size_t amount) {
        if (amount > remaining) throw StorageError{7, "parameter constant query budget"};
        remaining -= amount;
    };
    ParameterConstant result{0x08000000u | param, flags, declared, 0, 0, {}};
    const auto count = tables.count(11);
    charge(32u + size_t{count} * 4u);
    uint32_t found = 0;
    for (uint32_t i = 1; i <= count; ++i) {
        if (tables.get(11, i, 1) != ((param << 2) | 1u)) continue;
        if (!param || found) throw StorageError{3, "invalid parameter constant owner"};
        found = i;
    }
    if (((flags & 0x1000u) != 0) != (found != 0))
        throw StorageError{3, "inconsistent parameter default flag"};
    if (!found) {
        // A missing Constant row leaves the managed attribute lookup active.
        // Only a managed stfld may update m_noDefaultValue.
        const auto attributes = tables.count(12);
        charge(size_t{attributes} * 4u);
        for (uint32_t i = 1; i <= attributes; ++i) {
            if (tables.get(12, i, 0) != ((param << 5) | 4u)) continue;
            charge(64);
            read_parameter_attribute(image, tables, i, result);
        }
        return result;
    }
    const auto tag = tables.get(11, found, 0);
    const auto blob = tables.blob(tables.get(11, found, 2));
    charge(blob.size);
    const auto* data = image.bytes.data() + blob.offset;
    if (tag == 0x12) {
        const bool reference = allow_null_ref || declared == static_cast<uint32_t>(Kind::String) ||
            declared == static_cast<uint32_t>(Kind::Object);
        if (!reference || blob.size != 4 || data[0] || data[1] || data[2] || data[3])
            throw StorageError{3, "invalid null parameter constant"};
    } else {
        // An object parameter keeps System.Object as its declared type. Its
        // Constant row identifies the concrete primitive or string to return.
        if (tag < 2 || tag > 14 ||
            (declared != static_cast<uint32_t>(Kind::Object) && member_scalar(tag) != declared))
            throw StorageError{3, "incompatible parameter constant type"};
        if (tag == 14) {
            if (blob.size & 1u) throw StorageError{3, "truncated parameter text"};
            result.text.reserve(blob.size / 2);
            for (size_t i = 0; i < blob.size; i += 2)
                result.text.push_back(static_cast<char16_t>(data[i] | (data[i + 1] << 8)));
        } else {
            constexpr uint8_t widths[]{1, 2, 1, 1, 2, 2, 4, 4, 8, 8, 4, 8};
            if (blob.size != widths[tag - 2]) throw StorageError{3, "invalid parameter constant width"};
            for (size_t i = 0; i < blob.size; ++i) result.bits |= uint64_t{data[i]} << (8 * i);
        }
    }
    result.tag = tag;
    return result;
}

}  // namespace member_query
}  // namespace novaclr::vm::typed

#endif
