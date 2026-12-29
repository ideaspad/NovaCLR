#ifndef NOVACLR_VM_TYPED_LINKED_TRY_SPAN_H
#define NOVACLR_VM_TYPED_LINKED_TRY_SPAN_H

#include "vm/typed/linked_scalar.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace novaclr::metadata { struct TypeNode; }

namespace novaclr::vm::typed {

// Exact runtime type of a checked, non-null IEnumerable<T>. In
// particular, subclasses of List<T> belong to Other.
enum class SpanSource : uint8_t { Array, List, Other };

// Retain both immutable modules in the same dependency registry for the
// plan's lifetime. The caller supplies its already verified closure.
class LinkedTrySpan final {
public:
    using Borrow = std::function<void(SpanSource)>;
    using Audit = std::function<void(const Instruction&, const Method&)>;

    LinkedTrySpan(const Module& linq, const Module& core, const Method& caller,
                  uint32_t operand, const LinkedArguments& scope);
    // A parent MethodSpec can close an integer projection while also
    // supplying a non-scalar calculator. Preserve the full type trees.
    LinkedTrySpan(const Module& linq, const Module& core, const Method& caller,
                  uint32_t operand, const std::vector<metadata::TypeNode>& method_arguments);
    const Method& target() const noexcept { return *body_.method; }

    // borrow runs at the actual conversion/AsSpan call. Keep its owner
    // rooted and stage the view privately until this call returns true.
    // Audit identifies a service boundary, not execution of the service IL.
    bool run(SpanSource source, uint32_t& budget, const Borrow& borrow, const Audit& audit = {}) const;
    bool run(SpanSource source, uint64_t& budget, const Borrow& borrow, const Audit& audit = {}) const;

private:
    void initialize(const Module& linq, const Module& core, const Method& caller,
                    uint32_t operand, const Method& method, uint8_t element_tag);
    struct Verification;
    struct Edge {
        enum class Op : uint8_t {
            None, ArrayHandle, ListHandle, GetType, FromHandle, Equal,
            CastArray, CastList, BorrowArray, BorrowList, ReadOnly
        };
        Op op = Op::None;
        const Method* service = nullptr;
    };
    Function body_;
    std::vector<Edge> edges_;

    template<class Fuel>
    bool execute(SpanSource source, Fuel& budget, const Borrow& borrow, const Audit& audit,
                 Verification* verification) const;
};

}  // namespace novaclr::vm::typed

#endif
