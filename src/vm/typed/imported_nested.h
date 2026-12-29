#ifndef NOVACLR_VM_TYPED_IMPORTED_NESTED_H
#define NOVACLR_VM_TYPED_IMPORTED_NESTED_H

#include "metadata/generic_constraints.h"
#include "vm/typed/plan.h"

namespace novaclr::vm::typed {

// H<T> need not reference the image defining G<P>. Keep the actual tree
// in G's metadata scope and use the caller's exact projections in the
// foreign verification frame. No TypeDef is transplanted into H's image.
struct ImportedNested {
    const Module& owner;
    uint32_t definition;
    Type receiver;
    Type argument;
    metadata::TypeNode actual;
    metadata::generic_detail::LinkedModules input;

    void validate() const {
        metadata::generic_detail::PendingCall pending{};
        pending.head.kind = metadata::ElementType::Class;
        pending.head.type_token = definition;
        pending.call.declaring_arguments.push_back(actual);
        pending.call.arguments_from_source = true;
        metadata::generic_detail::validate_reference(owner.pe, owner.tables, pending, input);
    }

    // Local signature and field readers are shared with unrelated plans.
    // Only the matching declaring class and exact !0 can use this binding.
    static const ImportedNested* lookup(const Module& module, uint32_t declaring,
                                        const std::vector<Type>& arguments) {
        return current_ && &current_->owner == &module && current_->definition == declaring &&
               arguments.size() == 1 && arguments.front() == current_->argument ? current_ : nullptr;
    }

    static const ImportedNested* method(const Module& module, uint32_t token,
                                        const std::vector<Type>& arguments) {
        return current_ && &current_->owner == &module
            ? lookup(module, module.owners.at(token), arguments) : nullptr;
    }

    class Scope {
    public:
        explicit Scope(const ImportedNested* binding) : previous_(current_) { current_ = binding; }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;
        ~Scope() { current_ = previous_; }
    private:
        const ImportedNested* previous_;
    };

private:
    inline static thread_local const ImportedNested* current_ = nullptr;
};

}  // namespace novaclr::vm::typed

#endif
