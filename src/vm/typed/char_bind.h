#ifndef NOVACLR_VM_TYPED_CHAR_BIND_H
#define NOVACLR_VM_TYPED_CHAR_BIND_H

#include "vm/typed/bind_extension.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace novaclr::vm::typed {

enum class CharOp : uint32_t {
    IsAscii = 1, IsAsciiDigit, IsAsciiHexDigit, IsAsciiHexDigitLower, IsAsciiHexDigitUpper,
    IsAsciiLetter, IsAsciiLetterLower, IsAsciiLetterOrDigit, IsAsciiLetterUpper, IsBetween,
    IsControl, IsDigit, IsHighSurrogate, IsLetter, IsLetterOrDigit, IsLowSurrogate,
    IsLower, IsNumber, IsPunctuation, IsSeparator, IsSurrogate, IsSurrogatePair,
    IsSymbol, IsUpper, IsWhiteSpace, GetUnicodeCategory, GetNumericValue,
    ConvertFromUtf32, ConvertToUtf32, Parse, ToString, ToLowerInvariant, ToUpperInvariant,
    TryParse, Compare, CompareObject, Equals, EqualsObject, Hash, TypeCode, InstanceString,
    DecimalDigit, DigitValue, CodePointCategory
};

struct CharError {
    const char* type;
};

bool bind_char(const BindingRequest& request, Call& result);
bool bind_constrained_char(const Module& module, uint32_t token, uint32_t constraint,
                           Call& result);
// Char arguments use the low UTF-16 code unit. The VM checks null strings
// before passing a view. Invalid UTF-32 conversion and range failures throw CharError.
int32_t char_value(CharOp op, int32_t x, int32_t y = 0, int32_t z = 0);
int32_t char_value(CharOp op, std::u16string_view text, int32_t index = 0);
double char_numeric(std::u16string_view text, int32_t index);
std::u16string char_string(CharOp op, int32_t x);
// Invariant simple mapping, preserving isolated UTF-16 surrogate units.
uint32_t char_case(uint32_t scalar, bool upper);

}  // namespace novaclr::vm::typed
#endif
