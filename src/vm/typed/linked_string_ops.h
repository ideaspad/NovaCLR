#ifndef NOVACLR_VM_TYPED_LINKED_STRING_OPS_H
#define NOVACLR_VM_TYPED_LINKED_STRING_OPS_H

#include "metadata/member_ref.h"
#include "vm/typed/plan.h"
#include "vm/typed/strings.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

class Chars;

// Executes original .NET 10.0.14 System.Private.CoreLib IL for String.Split
// (all 11 overloads), String.Join (6 string-sequence overloads), and
// String.Concat (5 ReadOnlySpan<char>/string[]/ReadOnlySpan<string> overloads).
class LinkedStringOps final {
public:
    static bool candidate(const Call& call);
    static bool matches_signature(const Module& source, uint32_t token, const metadata::MemberIdentity& ref);

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        uint32_t actual = 0;
        bool has_actual = false;
    };

    struct Input {
        enum class Kind : uint8_t { Int, String, CharArray, StringArray, CharSpan, StringSpan };
        Kind kind = Kind::Int;
        uint32_t id = 0;
        uint32_t offset = 0;
        uint32_t length = 0;
        std::u16string_view chars{};
    };

    using Trace = std::function<void(const Method&, const Instruction&, const Method&, const char*)>;
    using Resource = std::function<uint32_t(const Module&, uint32_t)>;

    LinkedStringOps(const Module& core, uint32_t declaration);
    const Method& target() const;
    const Image& image() const;
    size_t bytes() const;
    bool returns_array() const;
    bool is_instance() const;
    uint32_t parameter_count() const;

    uint32_t execute(const std::vector<Input>& inputs, StringPool& strings, Chars& chars,
                     uint64_t& budget, uint32_t depth, const Trace& trace,
                     const Resource& resource) const;

private:
    struct Graph;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
