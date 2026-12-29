#ifndef NOVACLR_VM_TYPED_FRAMEWORK_HANDLE_H
#define NOVACLR_VM_TYPED_FRAMEWORK_HANDLE_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

// Only sealed wrappers are admitted here. Their TypeRef is preserved for
// virtual dispatch; none can give a managed program access to a host handle.
enum class WrapperKind { None, File, Borrowable, AccessToken, DefaultOnly };

inline WrapperKind wrapper_kind(const Module& module, uint32_t token) {
    const auto row = token & 0xffffffu;
    if (token >> 24 != 1 || !row || row > module.tables.count(1)) return WrapperKind::None;
    constexpr auto ns = "Microsoft.Win32.SafeHandles";
    if (module.tables.string(module.tables.get(1, row, 2)) != ns) return WrapperKind::None;
    const auto name = module.tables.string(module.tables.get(1, row, 1));
    if (name == "SafeFileHandle" && runtime_type(module, row, name, ns)) return WrapperKind::File;
    if (name == "SafeWaitHandle" && runtime_type(module, row, name, ns)) return WrapperKind::Borrowable;
    const auto facade = [&](const char* assembly) {
        return assembly_type_ref(module, row, name, ns, std::string(assembly) +
            ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
    };
    if ((name == "SafePipeHandle" && facade("System.IO.Pipes")) ||
        (name == "SafeProcessHandle" && facade("System.Diagnostics.Process")) ||
        (name == "SafeRegistryHandle" && facade("Microsoft.Win32.Registry"))) return WrapperKind::Borrowable;
    if (name == "SafeAccessTokenHandle" && facade("System.Security.Principal.Windows"))
        return WrapperKind::AccessToken;
    if (((name == "SafeMemoryMappedFileHandle" || name == "SafeMemoryMappedViewHandle") &&
         facade("System.IO.MemoryMappedFiles")) ||
        ((name == "SafeNCryptKeyHandle" || name == "SafeNCryptProviderHandle" ||
          name == "SafeNCryptSecretHandle" || name == "SafeX509ChainHandle") &&
         facade("System.Security.Cryptography"))) return WrapperKind::DefaultOnly;
    return WrapperKind::None;
}

}  // namespace novaclr::vm::typed

#endif
