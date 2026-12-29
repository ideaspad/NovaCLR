#ifndef NOVACLR_VM_TYPED_MASKED_TEXT_H
#define NOVACLR_VM_TYPED_MASKED_TEXT_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

namespace novaclr::vm::typed {
class StringPool;
namespace masked_text {

enum class Op : uint32_t {
    Create, Add, Clear, Clone, AssignedFrom, AssignedRange, EditFrom, EditRange, LiteralFrom, LiteralRange,
    FreeFrom, FreeRange, Result, Insert, Available, Edit, Valid, PasswordValid, Remove, Delete, Replace,
    Set, Display, Text, VerifyChar, Escape, Verify, AllowPrompt, AsciiOnly, AssignedCount, FreeCount,
    Culture, DefaultPassword, EditCount, Positions, Literals, Prompts, InvalidIndex, IsPassword, Item,
    Last, Length, Mask, Completed, Full, PasswordChar, PromptChar, ResetPrompt, ResetSpace, SkipLiterals
};

Type reference(const Module& module, uint32_t row);
bool bind(const BindingRequest& request, Call& result);

struct Cell {
    char16_t token, value, shift;
    bool editable, assigned;
};

struct ArgumentError {
    const char* reason;
    const char16_t* name;
};

struct Outcome {
    int32_t position = 0, hint = 2;
};

struct Provider {
    uint32_t mask = 0;
    char16_t prompt = u'_', password = 0;
    bool allow_prompt = true, ascii = false, literals = true, prompts = false;
    bool reset_prompt = true, reset_space = true, skip = true;
    std::vector<Cell> cells;
    void parse(std::u16string_view pattern);
    int32_t size() const { return static_cast<int32_t>(cells.size()); }
    int32_t find(Op op, int32_t low, int32_t high, bool forward) const;
    std::u16string render(bool hide, bool include_prompt, bool include_literals, int32_t start, int32_t length) const;
    bool escape(char16_t c, const Cell& cell) const;
    int32_t test(char16_t c, const Cell& cell) const;
    Outcome change(Op op, std::u16string_view input, int32_t start, int32_t end, bool range, bool single);
};

class Providers final {
public:
    Number invoke(const Call& call, uint32_t receiver, const std::vector<uint32_t>& args,
                  StringPool& strings, Outcome& out);
    Number text(uint32_t receiver, StringPool& strings) const;
    std::vector<int32_t> positions(uint32_t receiver) const;
private:
    std::vector<Provider> items_;
    size_t units_ = 0;
    Number add(Provider provider);
    const Provider& get(uint32_t receiver) const;
};

}  // namespace masked_text
}  // namespace novaclr::vm::typed

#endif
