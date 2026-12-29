#ifndef NOVACLR_VM_TYPED_BASIC_RUNTIME_H
#define NOVACLR_VM_TYPED_BASIC_RUNTIME_H

#include "vm/typed/late_binding.h"

namespace novaclr::vm::typed::basic_runtime {

enum class Op : uint32_t {
    Error, Line, Clear, Set, Get, Create, Raise, Number, Description, Source, Help, HelpContext, Message,
    Sync, NextFloat, NextDouble, NextDecimal, Mid, Fix, Floor, Change, Generic, Randomize, Random,
    LoopInit, LoopNext, CopyArray
};

struct ErrorState {
    uint32_t exception = 0, line = 0, number = 0, description = 0, source = 0, help = 0, context = 0;
    uint32_t pending = 0;
};

enum class CollectionOp : uint32_t {
    Create, Add, Clear, Contains, Enumerate, RemoveIndex, RemoveKey, Count, Index, Object, Key
};
bool collection_ref(const Module& module, uint32_t row);
bool error_ref(const Module& module, uint32_t row);
bool bind(const BindingRequest& request, Call& result);
Number convert(Storage& storage, StringPool& strings, Bytes& bytes, Chars& chars, DecimalValues& decimals,
               Number input, uint8_t tag, bool box);
Number decimal_operation(Op op, DecimalValues& decimals, const std::vector<Number>& args);

}  // namespace novaclr::vm::typed::basic_runtime

#endif
