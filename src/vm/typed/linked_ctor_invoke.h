#ifndef NOVACLR_VM_TYPED_LINKED_CTOR_INVOKE_H
#define NOVACLR_VM_TYPED_LINKED_CTOR_INVOKE_H

#include "interp/execute.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/linked_type_test.h"
#include "vm/typed/member_query.h"
#include "vm/typed/plan.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

// Executes original .NET 10.0.14 System.Private.CoreLib IL for:
//   - System.Type.GetConstructor (all 4 overloads)
//   - System.Type.GetConstructors (both overloads)
//   - System.Reflection.ConstructorInfo.Invoke (both overloads)
//   - System.Activator.CreateInstance (selected Type overloads and generic <T>())
// No raw host pointers ever enter the linked IL interpreter; host objects,
// runtime types, constructors, and value slots cross only as invocation-local
// opaque handles validated by the caller's Execution context.
class LinkedCtorInvoke final {
public:
    enum class Entry : uint8_t {
        GetConstructor1,    // Type.GetConstructor(Type[])
        GetConstructor2,    // Type.GetConstructor(BindingFlags, Type[])
        GetConstructor4,    // Type.GetConstructor(BindingFlags, Binder, Type[], ParameterModifier[])
        GetConstructor5,    // Type.GetConstructor(BindingFlags, Binder, CallingConventions, Type[], ParameterModifier[])
        GetConstructors0,   // Type.GetConstructors()
        GetConstructors1,   // Type.GetConstructors(BindingFlags)
        CtorInvoke1,        // ConstructorInfo.Invoke(object[])
        CtorInvoke4,        // ConstructorInfo.Invoke(BindingFlags, Binder, object[], CultureInfo)
        ActivatorType,      // Activator.CreateInstance(Type)
        ActivatorTypeBool,  // Activator.CreateInstance(Type, bool)
        ActivatorTypeArgs,  // Activator.CreateInstance(Type, object[])
        ActivatorType5,     // Activator.CreateInstance(Type, BindingFlags, Binder, object[], CultureInfo)
        ActivatorType6,     // Activator.CreateInstance(Type, BindingFlags, Binder, object[], CultureInfo, object[])
        ActivatorGenericT,  // Activator.CreateInstance<T>()
    };

    struct HostValue {
        uint64_t bits = 0;
        Kind kind = Kind::Null;
        uint32_t type_id = 0;  // Canonical RuntimeType handle (0 if null)
    };

    struct HostException {
        uint32_t id = 0;             // Existing Execution exception id if raised by user constructor
        std::string type_name;       // Full CLR exception type name
        std::u16string message;
        std::u16string parameter;
        uint32_t hresult = 0;
        uint32_t inner_id = 0;       // Wrapped Execution exception id (if any)
        std::string inner_type_name;
        std::u16string inner_message;
    };

    struct CtorCandidate {
        uint32_t id = 0;             // ReflectedCtor handle id (low 32 bits)
        uint32_t owner_type = 0;     // Declaring RuntimeType handle
        uint32_t binding_flags = 0;  // BindingFlags bits (Public/NonPublic | Instance/Static)
        uint32_t attributes = 0;     // MethodAttributes flags
        uint32_t calling_conv = 0;   // CallingConventions (Standard=1, HasThis=0x20)
        bool is_static = false;
        bool is_public = false;
        std::vector<uint32_t> param_types;
        std::vector<bool> param_optional;
        std::vector<bool> param_has_default;
        std::vector<bool> param_is_param_array;
        std::vector<HostValue> param_defaults;
    };

    struct ActivationSpec {
        bool supported = false;
        bool is_value_type = false;
        bool ctor_is_public = false;
        bool has_default_ctor = false;
        uint32_t default_ctor_id = 0;
        std::string error_type;
        std::u16string error_message;
    };

    struct Host {
        std::function<bool()> charge_instruction;
        std::function<std::vector<CtorCandidate>(uint32_t type_id)> constructors;
        std::function<CtorCandidate(uint32_t ctor_id)> constructor_info;
        std::function<uint32_t(uint32_t type_id)> cor_element_type;
        std::function<uint32_t(uint32_t type_id)> type_attributes;
        std::function<bool(uint32_t type_id)> is_value_type;
        std::function<bool(uint32_t type_id)> is_interface;
        std::function<bool(uint32_t type_id)> is_primitive;
        std::function<bool(uint32_t type_id)> is_enum;
        std::function<bool(uint32_t type_id)> is_array;
        std::function<bool(uint32_t type_id)> is_byref;
        std::function<bool(uint32_t type_id)> is_byref_like;
        std::function<bool(uint32_t type_id)> is_nullable_of_t;
        std::function<bool(uint32_t type_id)> contains_generic_parameters;
        std::function<bool(uint32_t type_id)> is_generic_type;
        std::function<bool(uint32_t type_id)> is_generic_parameter;
        std::function<uint32_t(uint32_t type_id)> element_type;
        std::function<uint32_t(uint32_t type_id)> base_type;
        std::function<uint32_t(uint32_t type_id)> enum_underlying_type;
        std::function<bool(uint32_t target_type, uint32_t source_type)> is_assignable_from;
        std::function<std::u16string(uint32_t type_id, bool full)> type_name;
        std::function<ActivationSpec(uint32_t type_id)> activation_info;
        std::function<HostValue(uint32_t type_id)> allocate_uninitialized;
        std::function<HostValue(uint32_t type_id, const HostValue* source)> allocate_value_type;
        std::function<HostValue(uint32_t type_id)> init_default_value;
        std::function<HostValue(const HostValue& value, uint32_t target_cor_type, HostException& error)> convert_primitive;
        std::function<void(uint32_t ctor_id, HostValue& target, HostException& error)> call_default_ref_ctor;
        std::function<void(uint32_t ctor_id, HostValue& value_slot, HostException& error)> call_default_val_ctor;
        std::function<HostValue(uint32_t ctor_id, const std::vector<HostValue>& args, HostException& error)> invoke_ctor;
        std::function<void(uint32_t type_id, HostException& error)> run_cctor;
        std::function<uint32_t(uint32_t owner_type, uint32_t ctor_id)> publish_ctor;
        std::function<uint32_t()> missing_sentinel;
        std::function<uint32_t()> db_null_sentinel;
    };

    struct Request {
        uint32_t receiver_id = 0;        // RuntimeType (GetConstructor/GetConstructors) or ReflectedCtor (CtorInvoke)
        uint32_t target_type = 0;        // Type argument for Activator.CreateInstance* or generic T for CreateInstance<T>()
        uint32_t binding_flags = 0;      // BindingFlags
        uint32_t calling_convention = 0; // CallingConventions
        bool non_public = false;         // bool nonPublic for Activator.CreateInstance(Type, bool)
        bool has_binder = false;         // Non-null custom Binder passed (rejected fail-closed)
        bool has_culture = false;        // Non-null CultureInfo passed (allowed when null or ignored by DefaultBinder)
        bool has_modifiers = false;      // Non-null ParameterModifier[]
        bool has_activation_attrs = false;
        uint32_t activation_attrs_len = 0;
        bool has_type_args = false;      // Non-null Type[] passed to GetConstructor
        std::vector<uint32_t> type_args;
        bool has_obj_args = false;       // Non-null object[] passed to Invoke / Activator
        std::vector<HostValue> obj_args;
    };

    struct Result {
        interp::Result execution{};
        uint32_t ctor_id = 0;
        std::vector<uint32_t> ctors;
        HostValue value{};
        HostException thrown{};
        bool has_modified_args = false;
        std::vector<HostValue> modified_args;
    };

    using Trace = LinkedTypeTest::Trace;

    LinkedCtorInvoke(const Module& core, uint32_t declaration, Entry entry,
                     Type generic_result = {}, uint32_t generic_type_id = 0);

    Entry entry() const noexcept;
    bool instance() const noexcept { return entry_ <= Entry::CtorInvoke4; }
    const Image& image() const noexcept;
    const Method& target() const noexcept;
    size_t bytes() const noexcept;
    Type generic_result() const noexcept { return generic_result_; }
    uint32_t generic_type_id() const noexcept { return generic_type_id_; }

    bool needs_constructors() const noexcept {
        return entry() >= Entry::CtorInvoke1;
    }

    Call call(uint32_t token) const;

    [[nodiscard]] Result execute(const Request& request, const Host& host,
                                 const interp::Options& options, Trace* trace = nullptr) const;

    struct Graph;

private:
    std::shared_ptr<const Graph> graph_;
    Entry entry_;
    Type generic_result_{};
    uint32_t generic_type_id_ = 0;
};

inline bool bind_type_empty_types(const Module& module, uint32_t token, Call& result) {
    if ((token >> 24) != 10) return false;
    const auto row = token & 0xffffffu;
    const auto parent = module.tables.get(10, row, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "Type") ||
        module.tables.string(module.tables.get(10, row, 1)) != "EmptyTypes") return false;
    Shape shape(module, module.tables.blob(module.tables.get(10, row, 2)));
    if (!shape.take({6, 0x1d, 0x12}) || !shape.runtime("Type") || !shape.end()) return false;
    result = {{member_query::array(member_query::type), {}, false}, {}, token, Builtin::TypeEmptyTypes};
    return true;
}

}  // namespace novaclr::vm::typed

#endif
