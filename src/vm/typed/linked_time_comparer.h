#ifndef NOVACLR_VM_TYPED_LINKED_TIME_COMPARER_H
#define NOVACLR_VM_TYPED_LINKED_TIME_COMPARER_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/linked_type_test.h"
#include "vm/typed/value_comparer_type.h"

#include <array>
#include <functional>
#include <optional>
#include <string>

namespace novaclr::vm::typed {

// Slots 0 and 1 are the existing Int32 order and equality references.
// Keep each additional closed type distinct at joins, loads and calls.
inline Type time_comparer_type(Kind value, bool equality) {
    for (const auto& entry : time_comparer_identities)
        if (entry.kind == value) return {Kind::IntComparer, entry.order + (equality ? 1u : 0u)};
    return {};
}

inline Kind time_comparer_element(Type reference) {
    const auto* element = time_comparer_identity(reference);
    return element ? element->kind : Kind::Void;
}

struct TimeComparerRequest {
    static constexpr std::string_view assembly =
        "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    static constexpr std::string_view ns = "System.Collections.Generic";
    Type receiver;
    uint32_t parent = 0;
    uint32_t argument = 0;
    uint8_t enum_tag = 0;
    std::string_view name;
    // Closed framework identities for the two floating array comparers.
    // Their interface argument is a primitive tag, not a TypeDefOrRef.
    static Type floating_equality(uint8_t tag) {
        if (tag != 0x0c && tag != 0x0d) return {};
        return {Kind::IntComparer, (uint32_t{tag} << 1) | 1u};
    }
    uint8_t floating_tag() const {
        if (receiver == floating_equality(0x0c)) return 0x0c;
        if (receiver == floating_equality(0x0d)) return 0x0d;
        return 0;
    }
    // The equality singleton has the same closed element as the ordering
    // comparer. Int32 keeps slot 1 and other tags retain their signedness.
    static Type integer_equality(uint8_t tag) {
        if (tag < 8 || tag > 11) return {};
        const auto order = integer_order_type(tag);
        return {order.kind, order.token | 1u};
    }
    uint8_t equality_tag() const {
        if (!equality()) return 0;
        const auto tag = integer_order_tag({receiver.kind, receiver.token & ~1u});
        return tag >= 8 && receiver == integer_equality(tag) ? tag : 0;
    }
    uint8_t ordering_tag() const { return integer_order_tag(receiver); }
    uint8_t integer_tag() const { return ordering_tag() ? ordering_tag() : equality_tag(); }
    uint8_t nullable_tag() const { return nullable_order_tag(receiver); }
    bool scalar() const { return enum_tag || ordering_tag() || nullable_tag(); }
    bool equality() const { return (receiver.token & 1) != 0; }
    bool getter() const { return name == "get_Default"; }
    bool factory() const { return name == "Create"; }
    bool hash() const { return name == "GetHashCode"; }
    bool local() const { return local_comparer_owner(receiver) != 0; }
    static const char* integer_name(uint8_t tag) {
        static constexpr const char* names[] = {
            "System.SByte", "System.Byte", "System.Int16", "System.UInt16",
            "System.Int32", "System.UInt32", "System.Int64", "System.UInt64"
        };
        return tag >= 4 && tag <= 11 ? names[tag - 4] : nullptr;
    }
    const char* element_name() const {
        if (integer_tag()) return integer_name(integer_tag());
        if (floating_tag()) return floating_tag() == 0x0c ? "System.Single" : "System.Double";
        const auto* element = time_comparer_identity(receiver);
        return element ? element->name : "";
    }
    const char* owner() const {
        return equality() ? "System.Collections.Generic.EqualityComparer`1" : "System.Collections.Generic.Comparer`1";
    }
    const char* implementation() const {
        if (enum_tag) return equality() ? "System.Collections.Generic.EnumEqualityComparer`1" :
                                          "System.Collections.Generic.EnumComparer`1";
        return equality() ? "System.Collections.Generic.GenericEqualityComparer`1" :
                            "System.Collections.Generic.GenericComparer`1";
    }
    const char* constraint() const { return equality() ? "System.IEquatable`1" : "System.IComparable`1"; }
    bool read(const Module& module, uint32_t member);
};

// A checked projection of the base declaration, implementing override and
// constrained value slot. The comparer belongs to CoreLib. A local element,
// its closed interface and its implementation belong to argument_module.
struct TimeComparerTarget {
    uint32_t owner = 0, implementation = 0, element = 0, constraint = 0, parameter = 0;
    const Method* declaration = nullptr;
    const Method* method = nullptr;
    const Method* value = nullptr;
    const Module* argument_module = nullptr;
    uint32_t interface_spec = 0;
    uint32_t enum_base = 0;
    uint8_t enum_tag = 0;
    uint32_t element_handle() const { return element | (argument_module ? 0x80000000u : 0u); }
};
bool order_interface(const Module& module, const TimeComparerRequest& request);
uint32_t order_implementation(const Module& module, Type receiver, uint32_t owner);
void validate_order_interface(const Module& core, uint32_t face, const TimeComparerTarget& target);
struct LinkedModules;
TimeComparerTarget time_comparer_target(const Module& core, const TimeComparerRequest& request,
                                        uint32_t owner, uint32_t element);
void validate_comparer_enum_parameter(const Module& core, uint32_t owner, uint32_t enum_base);
TimeComparerTarget time_comparer_target(const Module& core, const TimeComparerRequest& request,
                                        uint32_t owner, uint32_t element, const Module* source,
                                        const LinkedModules& modules);

class LinkedTimeDefault final {
public:
    using Trace = LinkedTypeTest::Trace;
    LinkedTimeDefault(const Module& core, const TimeComparerRequest& request, const TimeComparerTarget& target);
    LinkedTimeDefault(const Module& core, const TimeComparerRequest& request, const TimeComparerTarget& target,
                      const Module& source);
    using InvokeComparison = std::function<uint32_t(uint32_t, uint32_t, uint32_t)>;
    struct NullComparison { std::u16string parameter; };
    bool factory() const;
    const Method& override_method() const;
    uint32_t create(const Plan& plan, uint32_t callback, uint64_t& budget, uint32_t depth, Trace* trace) const;
    uint32_t compare(const Plan& plan, uint32_t callback, uint32_t x, uint32_t y, const InvokeComparison& invoke,
                     uint64_t& budget, uint32_t depth, Trace* trace) const;
    const Method& getter() const;
    const Image& image() const;
    const Image& field_image() const;
    size_t bytes() const;
    Type type() const;
    std::vector<uint64_t> field_key() const;
    Call call(uint32_t token) const;
    bool scalar_operation() const;
    using OptionalValues = std::array<std::optional<uint64_t>, 2>;
    using Initialize = std::function<void(const LinkedTimeDefault&, uint32_t)>;
    uint32_t apply_nullable(const Plan& plan, const OptionalValues& arguments, const Initialize& initialize,
                            uint64_t& budget, uint32_t depth, Trace* trace) const;
    const Method& enum_slot() const;
    uint32_t apply_scalar(const Plan& plan, const std::vector<uint64_t>& arguments,
                        uint64_t& budget, uint32_t depth, Trace* trace) const;
    uint32_t enum_equals(const Plan& plan, uint64_t left_bits, uint32_t other_handle, uint64_t other_bits,
                         uint64_t& budget, uint32_t depth, Trace* trace) const;
    uint32_t enum_hash(const Plan& plan, uint64_t bits,
                       uint64_t& budget, uint32_t depth, Trace* trace) const;
    void invoke(const Plan& plan, bool initialized, uint64_t& budget, uint32_t depth, Trace* trace) const;
private:
    struct Graph;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed
#endif
