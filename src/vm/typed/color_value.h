#ifndef NOVACLR_VM_TYPED_COLOR_VALUE_H
#define NOVACLR_VM_TYPED_COLOR_VALUE_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

namespace novaclr::vm::typed {

inline constexpr std::string_view drawing_identity =
    "System.Drawing.Primitives, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

class StringPool;
bool equal_colors(uint64_t a, uint64_t b, StringPool& strings);
struct ColorError { const char* type; };
bool bind_color_field(const Module& module, uint32_t token, Call& result);
bool bind_constrained_color(const Module& module, uint32_t token, uint32_t constraint, Call& result);
bool bind_color(const BindingRequest& request, Call& result);
Number color_value(const Call& call, Number receiver, const Number* args, StringPool& strings,
                   bool& alternative_colors);

}  // namespace novaclr::vm::typed
#endif
