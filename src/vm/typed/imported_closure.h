#ifndef NOVACLR_VM_TYPED_IMPORTED_CLOSURE_H
#define NOVACLR_VM_TYPED_IMPORTED_CLOSURE_H

#include "metadata/generic_constraints.h"
#include "vm/typed/plan.h"

namespace novaclr::vm::typed {

// The import overlay and its resolved metadata exist only during planning.
// Deep signature readers are also used for unrelated images. Never let a
// nested plan or a second thread borrow the wrong resolver.
class ImportedClosure {
public:
    struct Element {
        const Module* module;
        uint32_t definition;
        uint32_t canonical;
    };
    using Elements = std::map<uint32_t, Element>;

    ImportedClosure(const Module& module, const metadata::generic_detail::LinkedModules& imports,
                    const Elements& elements, const Elements& delegates)
        : module_(module), imports_(imports), elements_(elements), previous_(active_), delegates_(delegates) {
        active_ = this;
    }
    ImportedClosure(const ImportedClosure&) = delete;
    ImportedClosure& operator=(const ImportedClosure&) = delete;
    ~ImportedClosure() { active_ = previous_; }

    static const metadata::generic_detail::LinkedModules* lookup(const Module& module) {
        return active_ && &active_->module_ == &module ? &active_->imports_ : nullptr;
    }

    static const Elements* array_elements(const Module& module) {
        return lookup(module) ? &active_->elements_ : nullptr;
    }

    static const Element* array_element(const Module& module, uint32_t token) {
        if (!lookup(module)) return nullptr;
        const auto item = active_->elements_.find(token);
        return item == active_->elements_.end() ? nullptr : &item->second;
    }

    static const Element* delegate(const Module& module, uint32_t token) {
        if (!lookup(module)) return nullptr;
        const auto item = active_->delegates_.find(token);
        return item == active_->delegates_.end() ? nullptr : &item->second;
    }

private:
    const Module& module_;
    const metadata::generic_detail::LinkedModules& imports_;
    const Elements& elements_;
    const ImportedClosure* previous_;
    const Elements& delegates_;
    inline static thread_local const ImportedClosure* active_ = nullptr;
};

inline bool imported_argument(const metadata::TypeNode& node) {
    return node.kind == metadata::ElementType::Class && node.type_token >> 24 == 1;
}

inline void validate_local_type(const Module& module, uint32_t owner,
                                const std::vector<metadata::TypeNode>& arguments) {
    const auto* imports = ImportedClosure::lookup(module);
    if (!imports || arguments.size() != 1 || !imported_argument(arguments.front())) {
        metadata::validate_generic_constraints(module.pe, module.tables, owner, arguments);
        return;
    }
    metadata::generic_detail::PendingCall pending{};
    pending.head.kind = metadata::ElementType::Class;
    pending.head.type_token = owner;
    pending.call.declaring_arguments = arguments;
    metadata::generic_detail::validate_reference(module.pe, module.tables, pending, *imports);
}

}  // namespace novaclr::vm::typed

#endif
