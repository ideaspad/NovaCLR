#ifndef NOVACLR_VM_TYPED_FIELD_REF_H
#define NOVACLR_VM_TYPED_FIELD_REF_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

enum class FieldDetail : uint32_t { IsLiteral, IsStatic, IsInitOnly, Attributes, GetValue };

bool bind_field_ref(const BindingRequest& request, Call& result);
void prepare_field_refs(const Module& module, Plan& plan);
// Check a primitive literal in its defining image without publishing a
// reflection handle, allocating storage, or initializing the owner.
Kind primitive_literal_kind(const Module& module, uint32_t definition);
int32_t field_detail(const Plan& plan, uint32_t token, FieldDetail detail);
int32_t field_attributes(uint32_t flags, FieldDetail detail);

// An invocation-local array stores FieldDef tokens or plan-local handles
// for external literals. Zero denotes null for the array and its elements.
class FieldRefs final {
public:
    uint32_t array(int32_t count);
    int32_t length(uint32_t id) const;
    uint32_t get(uint32_t id, int32_t index) const;
    void set(uint32_t id, int32_t index, uint32_t token);
    uint32_t lookup(const Plan& plan, uint32_t type, std::u16string_view name);
    void validate(const Plan& plan, uint32_t target, uint32_t id);

private:
    const std::vector<uint32_t>& elements(uint32_t id) const;
    std::vector<std::vector<uint32_t>> arrays_;
    size_t remaining_ = 1u << 20;
    size_t work_ = 1u << 24;
};

}  // namespace novaclr::vm::typed
#endif
