#ifndef NOVACLR_VM_TYPED_LINKED_LAZY_H
#define NOVACLR_VM_TYPED_LINKED_LAZY_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/plan.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

// Token convention for Kind::LazyRef:
// - Values 2..14 and 28 are ECMA-335 element tags for Lazy<T> over primitives,
//   string (14) and object (28).
// - lazy_metadata_int (0x0108) identifies Lazy<int, int> (assignable to Lazy<int>).
// - Tokens with high byte 0x02 identify a local non-generic struct or class TypeDef.
inline constexpr uint32_t lazy_metadata_int = 0x0108u;

inline bool lazy_primitive_tag(uint32_t tag) {
    return (tag >= 2u && tag <= 14u) || tag == 28u;
}

inline bool lazy_ref_valid(const Module& module, uint32_t token) {
    if (token == lazy_metadata_int || lazy_primitive_tag(token)) return true;
    if ((token >> 24) != 2u) return false;
    const auto it = module.classes.find(token);
    if (it == module.classes.end()) return false;
    const auto& cls = it->second;
    if (cls.generic || cls.is_interface || cls.delegate) return false;
    if (cls.value_type) {
        const auto row = token & 0xffffffu;
        const auto base = module.tables.get(2, row, 3);
        // Reject enums here unless handled as structs; exclude byref-like structs.
        if ((base & 3u) == 1u && runtime_type(module, base >> 2, "Enum")) return false;
    }
    return true;
}

inline bool lazy_ref_accepts(Type expected, Type actual) {
    if (expected.kind != Kind::LazyRef || actual.kind != Kind::LazyRef) return false;
    return expected.token == actual.token ||
           (expected.token == 8u && actual.token == lazy_metadata_int);
}

inline bool lazy_is_metadata(uint32_t token) {
    return token == lazy_metadata_int;
}

inline bool lazy_is_value_type(const Module& module, uint32_t token) {
    if (token == lazy_metadata_int) return true;
    if (token >= 2u && token <= 13u) return true;
    if (token == 14u || token == 28u) return false;
    const auto it = module.classes.find(token);
    return it != module.classes.end() && it->second.value_type;
}

inline uint8_t lazy_storage_tag(uint32_t token) {
    if (token == lazy_metadata_int) return 8u;
    if (token >= 2u && token <= 13u) return static_cast<uint8_t>(token);
    return 0u;
}

inline Type lazy_payload_type(const Module& module, uint32_t token) {
    if (token == lazy_metadata_int) return {Kind::I32};
    switch (token) {
    case 2u: case 3u: case 4u: case 5u: case 6u: case 7u: case 8u: case 9u:
        return {Kind::I32};
    case 10u: case 11u:
        return {Kind::I64};
    case 12u:
        return {Kind::F32};
    case 13u:
        return {Kind::F64};
    case 14u:
        return {Kind::String};
    case 28u:
        return {Kind::Object};
    default: {
        const auto it = module.classes.find(token);
        if (it == module.classes.end()) return {};
        return {it->second.value_type ? Kind::Struct : Kind::Object, token};
    }
    }
}

// Parse a closed System.Lazy`1<T> or System.Lazy`2<int,int> inside a GenericInst
// signature starting right after ELEMENT_TYPE_GENERICINST (0x15) 0x12 <LazyRef> <arity>.
inline bool lazy_parse_argument(const Module& module, uint32_t arity, Shape& shape, Type& out) {
    if (arity == 2u) {
        if (!shape.take({8u, 8u})) return false;
        out = {Kind::LazyRef, lazy_metadata_int};
        return true;
    }
    if (arity != 1u || !shape.remaining()) return false;
    {
        auto probe = shape;
        uint32_t td = 0;
        if (probe.take({0x11u})) {
            if (!probe.type_def(td) || !lazy_ref_valid(module, td) || !module.classes.at(td).value_type)
                return false;
            (void)shape.take({0x11u});
            (void)shape.type_def(td);
            out = {Kind::LazyRef, td};
            return true;
        }
    }
    {
        auto probe = shape;
        uint32_t td = 0;
        if (probe.take({0x12u})) {
            if (!probe.type_def(td) || !lazy_ref_valid(module, td) || module.classes.at(td).value_type)
                return false;
            (void)shape.take({0x12u});
            (void)shape.type_def(td);
            out = {Kind::LazyRef, td};
            return true;
        }
    }
    for (uint8_t tag : {uint8_t(2), uint8_t(3), uint8_t(4), uint8_t(5), uint8_t(6), uint8_t(7),
                        uint8_t(8), uint8_t(9), uint8_t(10), uint8_t(11), uint8_t(12), uint8_t(13),
                        uint8_t(14), uint8_t(28)}) {
        if (shape.take({tag})) {
            out = {Kind::LazyRef, tag};
            return true;
        }
    }
    return false;
}

inline bool lazy_parse_type(const Module& module, Shape& shape, Type& out) {
    auto probe1 = shape;
    if (probe1.take({0x15u, 0x12u}) && probe1.runtime("Lazy`1") && probe1.take({1u})) {
        if (!lazy_parse_argument(module, 1u, probe1, out)) return false;
        (void)shape.take({0x15u, 0x12u});
        (void)shape.runtime("Lazy`1");
        (void)shape.take({1u});
        return lazy_parse_argument(module, 1u, shape, out);
    }
    auto probe2 = shape;
    if (probe2.take({0x15u, 0x12u}) && probe2.runtime("Lazy`2") && probe2.take({2u})) {
        if (!lazy_parse_argument(module, 2u, probe2, out)) return false;
        (void)shape.take({0x15u, 0x12u});
        (void)shape.runtime("Lazy`2");
        (void)shape.take({2u});
        return lazy_parse_argument(module, 2u, shape, out);
    }
    return false;
}

// Verified, decoded CoreLib IL graph for System.Lazy<T> / System.Lazy<int, int>
// and System.LazyHelper. Every instruction executes directly from the registered
// System.Private.CoreLib image with zero native fallback.
class LinkedLazy final {
public:
    enum class Op : uint8_t {
        None,
        // Lazy<T> / Lazy<T, TMetadata> instance fields
        FieldState,
        FieldFactory,
        FieldValue,
        FieldMetadata,
        // LazyHelper instance & static fields
        HelperState,
        HelperDispatch,
        HelperStaticNoneCtor,
        HelperStaticNoneFactory,
        HelperStaticPubCtor,
        HelperStaticPubFactory,
        HelperStaticPubWait,
        // Calls inside this verified CoreLib graph (target index in Edge::target)
        CoreCall,
        CoreNewHelper,
        // CoreLib leaf / service boundaries
        ObjectCtor,
        SRGetResource,
        MonitorTryFast,
        MonitorExitFast,
        MonitorEnterSlow,
        MonitorExitSlow,
        MonitorThrowLock,
        InterlockedCas,
        ActivatorCreate,
        DispatchCtor,
        DispatchFieldException,
        DispatchFieldState,
        DispatchRestore,
        FactoryInvoke,
        ValueToString,
        NewArgNull,
        NewArgOutOfRange,
        NewInvalidOp,
        NewMissingMember,
        SpinWaitInit,
        SpinWaitOnce,
        UserString,
    };

    enum class LocalKind : uint8_t {
        Void, Int, Lazy, Helper, Factory, Payload, Exception, Dispatch, Object, String, SpinWait
    };

    struct Edge {
        Op op = Op::None;
        uint32_t target = 0;       // body index (CoreCall/CoreNewHelper), string index (UserString), or field/enum info
        const Method* service = nullptr; // CoreLib MethodDef for audit service/leaf events
    };

    struct LazyHandler {
        uint32_t begin = 0;
        uint32_t end = 0;
        uint32_t handler = 0;
        uint32_t handler_end = 0;
        bool is_finally = false;
        std::string catch_reason;  // e.g. "System.Exception" or "System.MissingMethodException"
    };

    struct Body {
        Function fn;
        std::vector<Edge> edges;
        std::vector<LocalKind> locals;
        std::vector<LazyHandler> handlers;
        bool needs_helper_cctor = false;
    };

    LinkedLazy(const Module& core, uint32_t lazy1_type, uint32_t lazy2_type, uint32_t helper_type,
               uint32_t entry_method, const Call& call, const Module& caller);

    static Call candidate(const Module& caller, uint32_t token);
    static Call tostring_candidate(const Module& caller, Type lazy_type, uint32_t object_tostring_member);

    bool matches(const Call& other) const;
    const Call& call() const { return binding_; }
    const Module& core() const { return core_; }
    const Image& image() const { return core_.image; }
    uint32_t entry_index() const { return entry_index_; }
    uint32_t helper_cctor_index() const { return helper_cctor_index_; }
    const Body& body(uint32_t index) const { return bodies_.at(index); }
    const std::u16string& user_string(uint32_t index) const { return user_strings_.at(index); }
    bool is_constructor() const { return is_ctor_; }
    bool is_metadata() const { return lazy_is_metadata(binding_.owner.token); }
    uint32_t payload_token() const { return binding_.owner.token; }
    Type payload_type() const { return payload_type_; }
    uint8_t storage_tag() const { return storage_tag_; }
    bool payload_is_value_type() const { return payload_value_type_; }
    uint32_t default_ctor() const { return default_ctor_; }
    const std::map<uint32_t, uint32_t>& tostring_overrides() const { return tostring_overrides_; }
    const std::map<uint32_t, std::string>& type_names() const { return type_names_; }
    size_t bytes() const { return bytes_; }

private:
    struct Binder;
    const Module& core_;
    Call binding_;
    Type payload_type_;
    uint8_t storage_tag_ = 0;
    bool payload_value_type_ = false;
    bool is_ctor_ = false;
    uint32_t entry_index_ = 0;
    uint32_t helper_cctor_index_ = 0;
    uint32_t default_ctor_ = 0;
    std::vector<Body> bodies_;
    std::vector<std::u16string> user_strings_;
    std::map<uint32_t, uint32_t> tostring_overrides_;
    std::map<uint32_t, std::string> type_names_;
    size_t bytes_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
