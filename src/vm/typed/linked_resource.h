#ifndef NOVACLR_VM_TYPED_LINKED_RESOURCE_H
#define NOVACLR_VM_TYPED_LINKED_RESOURCE_H

#include "metadata/image.h"

#include <string>

namespace novaclr::vm::typed {

struct Module;

// Read a neutral string from the defining CoreLib or JSON assembly. The result owns its
// characters. Callers with a checked module can reuse its metadata index.
// Malformed data, unsupported resources and limits raise StorageError.
std::u16string linked_resource(const metadata::Image& image, const std::u16string& key);
std::u16string linked_resource(const Module& module, const std::u16string& key);

// ResourceManager(Type) resolves the neutral set in the declaring image.
// The linked caller checks both the image identity and the supplied TypeDef.
std::u16string linked_resource(const Module& module, uint32_t resource_type, const std::u16string& key);

}  // namespace novaclr::vm::typed

#endif
