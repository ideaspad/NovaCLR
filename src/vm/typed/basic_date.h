#ifndef NOVACLR_VM_TYPED_BASIC_DATE_H
#define NOVACLR_VM_TYPED_BASIC_DATE_H

#include "vm/typed/numbers.h"

#include <string_view>

namespace novaclr::vm::typed {

// Same invariant grammar as DateValue/TimeValue, preserving both components.
Number vb_date_time(std::u16string_view input);

}  // namespace novaclr::vm::typed

#endif
