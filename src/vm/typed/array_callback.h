#ifndef NOVACLR_VM_TYPED_ARRAY_CALLBACK_H
#define NOVACLR_VM_TYPED_ARRAY_CALLBACK_H

#include "vm/typed/array_bind.h"

namespace novaclr::vm::typed {

enum class ArrayCallbackOp : uint32_t {
    Exists, Find, FindAll, FindIndex, FindLast, FindLastIndex, TrueForAll,
    ForEach, ConvertAll, Sort, Resize,
    ContractAll, ContractAny, ContractDefault, ContractReturn,
};

bool bind_array_callback(const BindingRequest& request, Call& result);

// Invoke through the interpreter so calls consume normal frame and instruction
// budgets. Unary delegates ignore the second argument.
Number run_array_callback(Storage& storage, ArrayCallbackOp op, const std::vector<Number>& args,
                          uint32_t& find_all_empty, const ArrayComparison& invoke);

}  // namespace novaclr::vm::typed

#endif
