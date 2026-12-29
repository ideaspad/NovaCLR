#ifndef NOVACLR_VM_TYPED_LINKED_ARRAY_FILL_H
#define NOVACLR_VM_TYPED_LINKED_ARRAY_FILL_H

#include "interp/execute.h"
#include "vm/typed/linked_list_item.h"
#include "vm/typed/plan.h"

#include <functional>
#include <memory>
#include <string>

namespace novaclr::vm::typed {

// Closed System.Array.Fill<T>(T[], T, Int32, Int32) execution graph over
// verified original CoreLib IL. No host pointer or borrowed array survives a call.
class LinkedArrayFill final {
public:
    struct CoreGraph;

    struct Closure {
        Type array_type{};
        Type value_type{};
        bool is_value_type = false;
        bool has_references = false;
    };

    struct Target {
        uint32_t array_id = 0;
        uint32_t extent = 0;
        bool exact_array = true;
        // Invoked only for verified in-range indices from stobj or stelem.
        std::function<void(uint32_t index)> store;
    };

    struct Fault {
        const char* reason = nullptr;
        std::u16string parameter;
        std::u16string message;
        bool null_argument = false;
    };

    static std::shared_ptr<const CoreGraph> build_graph(const Module& core, const Method& method);

    LinkedArrayFill(std::shared_ptr<const CoreGraph> graph, Closure closure);

    const Image& image() const;
    const Method& target() const;
    size_t bytes() const;
    const Signature& signature() const { return signature_; }
    Type array_type() const { return closure_.array_type; }
    Type value_type() const { return closure_.value_type; }
    bool is_value_type() const { return closure_.is_value_type; }
    bool has_references() const { return closure_.has_references; }

    [[nodiscard]] interp::Result execute(const Target& target, int32_t start_index, int32_t count,
                                         const interp::Options& options, LinkedListItem::Trace* trace,
                                         Fault* fault = nullptr) const;

private:
    std::shared_ptr<const CoreGraph> graph_;
    Closure closure_;
    Signature signature_;
};

}  // namespace novaclr::vm::typed

#endif
