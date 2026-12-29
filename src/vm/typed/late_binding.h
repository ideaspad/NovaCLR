#ifndef NOVACLR_VM_TYPED_LATE_BINDING_H
#define NOVACLR_VM_TYPED_LATE_BINDING_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"
#include "vm/typed/strings.h"

namespace novaclr::vm::typed {

class Bytes;
class Chars;
class DecimalValues;

bool vb_date_argument(const Call& call);
bool bind_late_binding(const BindingRequest& request, Call& result);
Number invoke_late_binding(const Plan& plan, Storage& storage, StringPool& strings,
                           const Call& call, const std::vector<Number>& args,
                           Bytes& bytes, Chars& chars, DecimalValues& decimals);

}  // namespace novaclr::vm::typed

#endif
