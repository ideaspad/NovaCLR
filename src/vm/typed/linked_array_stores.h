#ifndef NOVACLR_VM_TYPED_LINKED_ARRAY_STORES_H
#define NOVACLR_VM_TYPED_LINKED_ARRAY_STORES_H

#include "vm/typed/linked_list_item.h"

namespace novaclr::vm::typed {

class ArrayViews;
class Bytes;
class Chars;
class StringPool;

// Only execution needs access to the array owners. A shared plan never
// retains these references and the element kind selects exactly one store.
struct LinkedListItem::ArrayStores {
    ArrayViews& wide;
    Bytes& bytes;
    Chars& chars;
    StringPool& strings;
    const Plan* caller = nullptr;
    ArrayStatics* statics = nullptr;
};

} // namespace novaclr::vm::typed

#endif
