#ifndef NOVACLR_VM_TYPED_LINKED_STRING_CASING_H
#define NOVACLR_VM_TYPED_LINKED_STRING_CASING_H

#include "vm/typed/plan.h"
#include "vm/typed/strings.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

namespace novaclr::vm::typed {

// Executes original .NET 10 CoreLib IL for System.String invariant casing
// (ToUpperInvariant, ToLowerInvariant) and StringComparison overloads of
// Equals, Compare, StartsWith, EndsWith, Contains, IndexOf, and LastIndexOf.
// Pending string allocations publish only on normal return.
class LinkedStringCasing final {
public:
    static bool candidate(const Call& call) {
        return call.builtin == Builtin::StringToUpperInvariant ||
               call.builtin == Builtin::StringToLowerInvariant ||
               call.builtin == Builtin::StringEqualsOrdinal ||
               call.builtin == Builtin::StringCompare ||
               call.builtin == Builtin::StringStartsWith ||
               call.builtin == Builtin::StringEndsWith ||
               call.builtin == Builtin::StringContainsOrdinal ||
               call.builtin == Builtin::StringContainsCharOrdinal ||
               call.builtin == Builtin::StringIndexOfCharOrdinal ||
               call.builtin == Builtin::StringIndexOfString ||
               call.builtin == Builtin::StringLastIndexOfString;
    }

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        uint32_t actual = 0;
        bool has_actual = false;
    };

    using Trace = std::function<void(const Method&, const Instruction&, const Method&, const char*)>;
    using Resource = std::function<uint32_t(const Module&, uint32_t)>;

    LinkedStringCasing(const Module& core, uint32_t declaration);
    const Method& target() const;
    const Image& image() const;
    size_t bytes() const;
    bool returns_string() const;
    bool is_instance() const;
    uint8_t parameter_count() const;

    uint32_t execute(const std::array<uint32_t, 6>& args, StringPool& strings,
                     uint64_t& budget, uint32_t depth,
                     const Trace& trace, const Resource& resource) const;

private:
    struct Program;
    std::shared_ptr<const Program> program_;
};

}  // namespace novaclr::vm::typed

#endif
