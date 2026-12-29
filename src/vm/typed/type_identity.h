#ifndef NOVACLR_VM_TYPED_TYPE_IDENTITY_H
#define NOVACLR_VM_TYPED_TYPE_IDENTITY_H

#include "vm/typed/literal_catalog.h"

#include <string>
#include <string_view>
#include <tuple>

namespace novaclr::vm::typed {

// Only use with a name obtained from the assembly-qualified literal catalog.
inline bool literal_scalar_owner(std::string_view full) {
    return full == "System.Char" || full == "System.SByte" || full == "System.Byte" ||
           full == "System.Int16" || full == "System.UInt16" || full == "System.Int32" ||
           full == "System.UInt32" || full == "System.Int64" || full == "System.UInt64" ||
           full == "System.Single" || full == "System.Double" || full == "System.TimeSpan";
}

inline std::tuple<std::string, bool, bool> literal_type_identity(const Module& module, uint32_t token) {
    // Name resolution validates the reference assembly, namespace and all
    // nested scopes before returning a catalog name. Never trust a raw name.
    const auto full = literal_owner_name(module, token);
    if (full.empty()) return {};
    LiteralKind kind{};
    const bool enumeration = literal_enum_kind(module, token, kind);
    // Other literal-bearing structs in Microsoft.NETCore.App.Ref 10.0.14.
    // The constant's own primitive type does not imply a value-type owner.
    const bool value = enumeration || literal_scalar_owner(full) ||
        full == "System.Buffers.StandardFormat" || full == "System.Reflection.Metadata.SequencePoint" ||
        full == "System.Reflection.Metadata.SignatureHeader" ||
        full == "System.Runtime.InteropServices.ComTypes.TYPEATTR";
    return {std::string(full), enumeration, value};
}

}  // namespace novaclr::vm::typed
#endif
