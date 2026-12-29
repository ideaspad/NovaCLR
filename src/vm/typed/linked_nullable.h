#ifndef NOVACLR_VM_TYPED_LINKED_NULLABLE_H
#define NOVACLR_VM_TYPED_LINKED_NULLABLE_H

#include "vm/typed/plan.h"
#include "vm/typed/linked_type_query.h"
#include "vm/typed/value_layout.h"

#include <array>
#include <cstddef>
#include <memory>

namespace novaclr::vm::typed {

struct ClosedMethod;
class LinkedTimeDefault;

// The payload layout belongs to the caller. Field tokens and decoded code
// belong to the registered CoreLib, even for a generic caller.
class LinkedNullable final {
public:
    enum class Edge { None, Present, Payload, Child, Resource, Allocate, Override, DefaultComparer, Compare };
    struct Body {
        Function fn;
        std::vector<Edge> edges;
    };

    LinkedNullable(const Module& core, uint32_t owner, uint32_t target, const Call& call,
                   uint32_t declaration = 0, uint32_t callback = 0, const Module* payload = nullptr,
                   std::shared_ptr<const LinkedTimeDefault> enum_operation = nullptr);
    LinkedNullable(const Module& core, uint32_t owner, uint32_t target, const Call& call,
                   uint32_t comparer, std::shared_ptr<const LinkedTimeDefault> getter,
                   std::shared_ptr<const LinkedTimeDefault> operation);
    const LinkedTimeDefault* equality_default() const { return equality_default_.get(); }
    const LinkedTimeDefault* equality_operation() const { return equality_operation_.get(); }
    static Call candidate(const Module& caller, uint32_t token, const Function& scope, uint32_t constraint);

    bool matches(const Call& other) const;
    bool closed_callback() const;
    ClosedMethod close_callback(const Module& caller) const;
    bool constructor() const { return binding_.signature.result == Type{}; }
    bool dispatch() const { return declaration_ != 0; }
    const LinkedTypeQuery* inherited() const { return inherited_.get(); }
    const std::vector<ValueMember>& comparison_fields() const { return fields_; }
    uint32_t callback() const { return callback_; }
    const Call& call() const { return binding_; }
    const Module& core() const { return core_; }
    const Body& body(size_t depth) const { return bodies_.at(depth); }
    const std::u16string& key() const { return key_; }
    size_t bytes() const { return bytes_; }

private:
    bool declaration_matches(const Call& other) const;
    struct Binder;
    const Module& core_;
    Call binding_;
    uint32_t declaration_; // Object virtual slot in CoreLib
    uint32_t callback_; // Reuse-slot method in the calling image
    std::unique_ptr<LinkedTypeQuery> inherited_; // Managed ValueType slot on a boxed copy
    std::shared_ptr<const LinkedTimeDefault> equality_default_;
    std::shared_ptr<const LinkedTimeDefault> equality_operation_;
    std::vector<ValueMember> fields_; // Verified byte coverage for a bitwise ValueType.Equals
    std::array<Body, 3> bodies_;
    std::u16string key_;
    size_t bytes_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
