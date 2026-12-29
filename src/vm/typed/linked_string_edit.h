#ifndef NOVACLR_VM_TYPED_LINKED_STRING_EDIT_H
#define NOVACLR_VM_TYPED_LINKED_STRING_EDIT_H

#include "vm/typed/plan.h"
#include "vm/typed/strings.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

namespace novaclr::vm::typed {

class Chars;

// Executes original .NET 10 CoreLib IL for System.String.Replace(char, char),
// Replace(string, string), Insert(int, string), and CopyTo(int, char[], int, int).
// Pending string allocations and destination array writes publish only on return.
class LinkedStringEdit final {
public:
    static bool candidate(const Call& call) {
        return call.builtin == Builtin::StringReplaceChar ||
               call.builtin == Builtin::StringReplace ||
               call.builtin == Builtin::StringInsert ||
               (call.builtin == Builtin::StringExtra &&
                static_cast<StringOp>(call.id) == StringOp::CopyArray);
    }

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        uint32_t actual = 0;
        bool has_actual = false;
        bool actual_unsigned = false;
    };

    using Trace = std::function<void(const Method&, const Instruction&, const Method&, const char*)>;
    using Resource = std::function<uint32_t(const Module&, uint32_t)>;

    LinkedStringEdit(const Module& core, uint32_t declaration);
    const Method& target() const;
    const Image& image() const;
    size_t bytes() const;
    bool copy_to_array() const;

    uint32_t execute(uint32_t receiver, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4,
                     StringPool& strings, Chars& chars, uint64_t& budget, uint32_t depth,
                     const Trace& trace, const Resource& resource) const;

private:
    struct Program;
    std::shared_ptr<const Program> program_;
};

}  // namespace novaclr::vm::typed

#endif
