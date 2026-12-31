#include "alignment_projection.h"

#include "service_catalog.h"

#include <cstring>

namespace novaclr::bcl::net10 {

bool alignment_projection(types::InstantiationTable& table, types::MethodId caller,
                          types::MethodId target, std::uint32_t il_offset,
                          const std::vector<ir::Fact>& arguments) {
    // Facts are the meet of all incoming edges of this closed method. The
    // result of (alignment - 1) must never select an address bit above bit 5.
    if (il_offset != 1 || arguments.size() != 2 || arguments[1].kind != ir::FactKind::NativeUInt32 ||
        (arguments[1].bits != 16 && arguments[1].bits != 32 && arguments[1].bits != 64)) {
        return false;
    }
    const auto& scope = table.scope();
    const auto& user = table.method(caller);
    const auto& producer = table.method(target);
    const auto source = user.definition;
    if (scope.core_library() != source.image || source.image != producer.definition.image ||
        !scope.is_framework(source.image) || user.owner != producer.owner ||
        user.arguments.size() != 1 || user.arguments.front() != table.primitive(0x05) ||
        user.arguments != producer.arguments) {
        return false;
    }
    const auto& image = scope.image(source.image);
    const auto method = image.method(source.token);
    const auto owner = scope.find_type(source.image, "System.Runtime.CompilerServices", "Unsafe");
    constexpr std::uint8_t signature[] = {0x10, 1, 2, 0x19, 0x10, 0x1e, 0, 0x19};
    if (method.owner != owner.token || method.name != "OpportunisticMisalignment" ||
        method.flags != 0x93 || method.impl_flags != 0x100 || !method.rva ||
        method.signature.size != sizeof(signature) ||
        std::memcmp(method.signature.data, signature, sizeof(signature)) != 0) {
        return false;
    }

    // The complete authenticated body must be one straight-line use.
    // ldarg.0, call AsPointer<T>, ldarg.1, ldc.i4.1, conv.i, sub, and, ret.
    // There is no second consumer, spill, branch, call or handler to which
    // either the address or the truncated representation could escape.
    const auto body = image.body(source.token);
    const auto* code = body.il.data;
    constexpr std::uint8_t tail[] = {0x03, 0x17, 0xd3, 0x59, 0x5f, 0x2a};
    if (body.has_eh || body.local_signature || body.il.size != 6 + sizeof(tail) ||
        code[0] != 0x02 || code[1] != 0x28 || std::memcmp(code + 6, tail, sizeof(tail)) != 0) {
        return false;
    }
    using U32 = std::uint32_t;
    const auto token = U32{code[2]} | U32{code[3]} << 8 | U32{code[4]} << 16 | U32{code[5]} << 24;
    return table.bind_method(caller, token) == target &&
           classify_service(scope, producer.definition, {Service::BorrowSlot}) == Service::BorrowSlot;
}

}  // namespace novaclr::bcl::net10
